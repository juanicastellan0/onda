#include "Subtitles.hpp"
#include <gst/app/gstappsink.h>
#include <stdexcept>

namespace onda {
Subtitles::Subtitles() {
    gst_init(nullptr, nullptr);
    sink_ = gst_element_factory_make("appsink", nullptr);
    if (!sink_) throw std::runtime_error("Falta GStreamer appsink");
    gst_object_ref_sink(sink_);
    GstCaps* caps = gst_caps_from_string("text/x-raw, format=(string){ pango-markup, utf8 }");
    // Cues arrive ahead of time and carry their own times, so nothing waits for this sink.
    g_object_set(sink_, "caps", caps, "sync", FALSE, "async", FALSE, "enable-last-sample", FALSE, nullptr);
    gst_caps_unref(caps);
    GstAppSinkCallbacks callbacks{};
    // While paused, only the line at the current position comes through, as a preroll.
    callbacks.new_preroll = [](GstAppSink* sink, gpointer self) { static_cast<Subtitles*>(self)->store(gst_app_sink_pull_preroll(sink)); return GST_FLOW_OK; };
    callbacks.new_sample = [](GstAppSink* sink, gpointer self) { static_cast<Subtitles*>(self)->store(gst_app_sink_pull_sample(sink)); return GST_FLOW_OK; };
    gst_app_sink_set_callbacks(GST_APP_SINK(sink_), &callbacks, this, nullptr);
}
Subtitles::~Subtitles() {
    stopReading();
    gst_element_set_state(sink_, GST_STATE_NULL);
    gst_object_unref(sink_);
}
void Subtitles::store(GstSample* sample) {
    if (!sample) return;
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstMapInfo map{};
    if (buffer && GST_BUFFER_PTS_IS_VALID(buffer) && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        std::string text(reinterpret_cast<const char*>(map.data), map.size);
        gst_buffer_unmap(buffer, &map);
        text = text.substr(0, text.find('\0'));
        const char* format = gst_structure_get_string(gst_caps_get_structure(gst_sample_get_caps(sample), 0), "format");
        if (format && std::string(format) == "pango-markup") text = plainText(text);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
        const auto start = gst_segment_to_stream_time(gst_sample_get_segment(sample), GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
        if (GST_CLOCK_TIME_IS_VALID(start)) {
            const double from = static_cast<double>(start) / GST_SECOND;
            const double length = GST_BUFFER_DURATION_IS_VALID(buffer) ? static_cast<double>(GST_BUFFER_DURATION(buffer)) / GST_SECOND : 5;
            std::lock_guard lock(mutex_);
            cues_[from] = {from + length, std::move(text)};
        }
    }
    gst_sample_unref(sample);
}
std::string Subtitles::at(double seconds) const {
    std::lock_guard lock(mutex_);
    auto cue = cues_.upper_bound(seconds);
    // The latest start wins; a few steps back also find a long cue behind a short one.
    for (int i = 0; i < 8 && cue != cues_.begin(); ++i) {
        --cue;
        if (seconds < cue->second.end) return cue->second.text;
    }
    return {};
}
void Subtitles::stopReading() {
    if (!reader_) return;
    gst_element_set_state(reader_, GST_STATE_NULL);
    gst_object_unref(reader_);
    reader_ = nullptr;
}
void Subtitles::read(const std::string& path) {
    clear();
    GstElement* source = gst_element_factory_make("uridecodebin", nullptr);
    gchar* uri = gst_filename_to_uri(path.c_str(), nullptr);
    if (!source || !uri) {
        if (source) gst_object_unref(source);
        g_free(uri);
        return;
    }
    GstCaps* caps = gst_caps_from_string("text/x-raw");
    g_object_set(source, "uri", uri, "caps", caps, nullptr);
    gst_caps_unref(caps);
    g_free(uri);
    reader_ = gst_pipeline_new(nullptr);
    gst_bin_add_many(GST_BIN(reader_), source, sink_, nullptr);
    g_signal_connect(source, "pad-added", G_CALLBACK(+[](GstElement*, GstPad* pad, gpointer sink) {
        GstPad* input = gst_element_get_static_pad(static_cast<GstElement*>(sink), "sink");
        if (!gst_pad_is_linked(input)) gst_pad_link(pad, input);
        gst_object_unref(input);
    }), sink_);
    gst_element_set_state(reader_, GST_STATE_PLAYING);
}
void Subtitles::clear() {
    stopReading();
    std::lock_guard lock(mutex_);
    cues_.clear();
}
std::string Subtitles::plainText(const std::string& markup) {
    std::string text;
    for (std::size_t i = 0; i < markup.size(); ++i) {
        if (markup[i] == '<') {
            const auto end = markup.find('>', i);
            if (end == std::string::npos) break;
            if (markup.compare(i, 3, "<br") == 0) text += '\n';
            i = end;
        } else if (markup[i] == '&') {
            const auto end = markup.find(';', i);
            const auto name = end == std::string::npos ? std::string() : markup.substr(i + 1, end - i - 1);
            const char* plain = name == "amp" ? "&" : name == "lt" ? "<" : name == "gt" ? ">" : name == "quot" ? "\"" : name == "apos" || name == "#39" ? "'" : name == "nbsp" ? " " : nullptr;
            if (plain) { text += plain; i = end; }
            else text += '&';
        } else text += markup[i];
    }
    return text;
}
} // namespace onda
