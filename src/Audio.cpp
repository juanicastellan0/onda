#include "Audio.hpp"
#include <algorithm>
#include <stdexcept>

namespace onda {
Audio::Audio(bool silent) : silent_(silent) {
    gst_init(nullptr, nullptr);
    player_ = gst_element_factory_make("playbin", "onda-player");
    if (!player_) throw std::runtime_error("Falta GStreamer playbin");
    gst_object_ref_sink(player_);
    g_object_set(player_, "flags", 18u, "volume", 0.7, nullptr); // audio + soft volume
    sink_ = makeSink("");
    if (!sink_) { gst_object_unref(player_); throw std::runtime_error("Falta GStreamer pulsesink"); }
    gst_object_ref_sink(sink_);
    g_object_set(player_, "audio-sink", sink_, nullptr);
    bus_ = gst_element_get_bus(player_);
    monitor_ = gst_device_monitor_new();
    gst_device_monitor_add_filter(monitor_, "Audio/Sink", nullptr);
    gst_device_monitor_start(monitor_);
    deviceBus_ = gst_device_monitor_get_bus(monitor_);
    refreshOutputs();
}
Audio::~Audio() {
    gst_element_set_state(player_, GST_STATE_NULL);
    gst_object_unref(bus_);
    gst_object_unref(player_);
    gst_object_unref(sink_);
    for (auto* device : devices_) gst_object_unref(device);
    gst_device_monitor_stop(monitor_);
    gst_object_unref(deviceBus_);
    gst_object_unref(monitor_);
}
GstElement* Audio::makeSink(const std::string& id) const {
    if (silent_) {
        auto* sink = gst_element_factory_make("fakesink", nullptr);
        if (sink) g_object_set(sink, "sync", TRUE, nullptr);
        return sink;
    }
    auto* sink = gst_element_factory_make("pulsesink", nullptr);
    if (sink) g_object_set(sink, "client-name", "Onda", "device", id.empty() ? nullptr : id.c_str(), nullptr);
    return sink;
}
void Audio::refreshOutputs() {
    for (auto* device : devices_) gst_object_unref(device);
    devices_.clear();
    outputs_.clear();
    GList* list = gst_device_monitor_get_devices(monitor_);
    for (GList* node = list; node; node = node->next) {
        auto* device = GST_DEVICE(node->data);
        gchar* name = gst_device_get_display_name(device);
        GstStructure* props = gst_device_get_properties(device);
        const char* key = props ? gst_structure_get_string(props, "device.name") : nullptr;
        if (!key && props) key = gst_structure_get_string(props, "node.name");
        if (!key && props) key = gst_structure_get_string(props, "device.str");
        outputs_.push_back({key ? key : name, name ? name : "Salida de audio"});
        devices_.push_back(device); // get_devices transfers these references
        if (props) gst_structure_free(props);
        g_free(name);
    }
    g_list_free(list);
}
std::vector<Output> Audio::outputs() const { return outputs_; }
bool Audio::open(const std::string& path, bool autoplay) {
    gst_element_set_state(player_, GST_STATE_NULL);
    pendingSeek_ = -1;
    path_ = path;
    GError* error = nullptr;
    gchar* uri = gst_filename_to_uri(path.c_str(), &error);
    if (!uri) {
        if (error) g_error_free(error);
        playing_ = false;
        return false;
    }
    g_object_set(player_, "uri", uri, nullptr);
    g_free(uri);
    playing_ = autoplay;
    if (gst_element_set_state(player_, autoplay ? GST_STATE_PLAYING : GST_STATE_PAUSED) == GST_STATE_CHANGE_FAILURE) {
        playing_ = false;
        return false;
    }
    return true;
}
void Audio::close() {
    gst_element_set_state(player_, GST_STATE_NULL);
    path_.clear();
    playing_ = false;
    pendingSeek_ = -1;
}
void Audio::play(bool enabled) {
    if (path_.empty()) return;
    playing_ = enabled;
    gst_element_set_state(player_, enabled ? GST_STATE_PLAYING : GST_STATE_PAUSED);
}
bool Audio::seek(double seconds) {
    const double length = duration();
    seconds = std::max(0.0, seconds);
    if (length > 0) seconds = std::min(seconds, std::max(0.0, length - 0.001)); // Unknown while loading.
    return gst_element_seek_simple(player_, GST_FORMAT_TIME,
        static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
        static_cast<gint64>(seconds * GST_SECOND));
}
void Audio::setVolume(double volume) { g_object_set(player_, "volume", std::clamp(volume, 0.0, 1.0), nullptr); }
bool Audio::setOutput(const std::string& id) {
    if (id == outputId_) return true;
    if (!id.empty() && std::none_of(outputs_.begin(), outputs_.end(), [&](const Output& o) { return o.id == id; })) return false;
    auto* next = makeSink(id);
    if (!next) return false;
    gst_object_ref_sink(next);
    const double oldPosition = pendingSeek_ >= 0 ? pendingSeek_ : position();
    gst_element_set_state(player_, GST_STATE_NULL);
    g_object_set(player_, "audio-sink", next, nullptr);
    gst_object_unref(sink_);
    sink_ = next;
    outputId_ = id;
    if (!path_.empty()) {
        // Re-preroll and restore the timestamp asynchronously, also while paused.
        pendingSeek_ = oldPosition;
        gst_element_set_state(player_, GST_STATE_PAUSED);
    }
    return true;
}
std::string Audio::currentDevice() const {
    if (!g_object_class_find_property(G_OBJECT_GET_CLASS(sink_), "current-device")) return {};
    gchar* device = nullptr;
    g_object_get(sink_, "current-device", &device, nullptr);
    std::string result = device ? device : "";
    g_free(device);
    return result;
}
double Audio::position() const {
    gint64 value = 0;
    return gst_element_query_position(player_, GST_FORMAT_TIME, &value) ? std::max(0.0, static_cast<double>(value) / GST_SECOND) : 0;
}
double Audio::duration() const {
    gint64 value = 0;
    return gst_element_query_duration(player_, GST_FORMAT_TIME, &value) ? std::max(0.0, static_cast<double>(value) / GST_SECOND) : 0;
}
PlaybackEvent Audio::poll() {
    PlaybackEvent event;
    while (auto* message = gst_bus_pop(deviceBus_)) {
        const auto type = GST_MESSAGE_TYPE(message);
        if (type == GST_MESSAGE_DEVICE_ADDED || type == GST_MESSAGE_DEVICE_REMOVED || type == GST_MESSAGE_DEVICE_CHANGED) event.outputsChanged = true;
        gst_message_unref(message);
    }
    if (event.outputsChanged) {
        refreshOutputs();
        if (!outputId_.empty() && std::none_of(outputs_.begin(), outputs_.end(), [&](const Output& o) { return o.id == outputId_; })) {
            setOutput("");
            event.error = "Se desconectó la salida. Continuamos con la salida del sistema.";
        }
    }
    while (auto* message = gst_bus_pop(bus_)) {
        switch (GST_MESSAGE_TYPE(message)) {
        case GST_MESSAGE_ERROR: {
            GError* error = nullptr;
            gst_message_parse_error(message, &error, nullptr);
            event.error = error ? error->message : "No se pudo reproducir este archivo";
            if (error) g_error_free(error);
            playing_ = false;
            pendingSeek_ = -1;
            gst_element_set_state(player_, GST_STATE_NULL);
            break;
        }
        case GST_MESSAGE_EOS:
            // Left in PLAYING, a later seek would start the sound again on its own.
            playing_ = false;
            gst_element_set_state(player_, GST_STATE_PAUSED);
            event.ended = true;
            break;
        case GST_MESSAGE_ASYNC_DONE:
            if (pendingSeek_ >= 0) {
                const double target = pendingSeek_;
                pendingSeek_ = -1;
                seek(target);
                gst_element_set_state(player_, playing_ ? GST_STATE_PLAYING : GST_STATE_PAUSED);
            }
            break;
        case GST_MESSAGE_TAG: {
            GstTagList* tags = nullptr;
            gst_message_parse_tag(message, &tags);
            gchar* value = nullptr;
            if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &value)) { event.title = value; g_free(value); }
            if (gst_tag_list_get_string(tags, GST_TAG_ARTIST, &value)) { event.artist = value; g_free(value); }
            gst_tag_list_unref(tags);
            break;
        }
        default: break;
        }
        gst_message_unref(message);
    }
    return event;
}
} // namespace onda
