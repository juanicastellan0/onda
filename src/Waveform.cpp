#include "Waveform.hpp"
#include <gst/app/gstappsink.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <fstream>
#include <numbers>

namespace onda {
View centredView(double position, double length, double total) {
    total = std::max(0.0, total);
    position = std::clamp(position, 0.0, total);
    length = std::clamp(length, 0.1, std::max(0.1, 2 * total));
    // Padding before/after the file keeps time zero and the end under the centre marker.
    return {position - length * .5, length};
}
View zoomCentredView(View view, double factor, double position, double total) {
    return centredView(position, view.length * factor, total);
}
void Waveform::buildLevels() {
    levels.clear();
    for (std::size_t level = 0;; ++level) {
        const auto& source = level == 0 ? points : levels[level - 1];
        if (source.size() <= 1) break;
        std::vector<Point> reduced;
        reduced.reserve((source.size() + 1) / 2);
        for (std::size_t i = 0; i < source.size(); i += 2) {
            auto combined = source[i];
            if (i + 1 < source.size()) {
                const auto& next = source[i + 1];
                combined.peak = std::max(combined.peak, next.peak);
                combined.low = std::max(combined.low, next.low);
                combined.mid = std::max(combined.mid, next.mid);
                combined.high = std::max(combined.high, next.high);
            }
            reduced.push_back(combined);
        }
        levels.push_back(std::move(reduced));
    }
}
WaveformBuilder::Biquad::Biquad(double hz, bool high) {
    const double w = 2 * std::numbers::pi * hz / Waveform::rate;
    const double c = std::cos(w), alpha = std::sin(w) / std::sqrt(2.0), a0 = 1 + alpha;
    b0 = (high ? 1 + c : 1 - c) / 2 / a0;
    b1 = (high ? -(1 + c) : 1 - c) / a0;
    b2 = b0;
    a1 = -2 * c / a0;
    a2 = (1 - alpha) / a0;
}
double WaveformBuilder::Biquad::process(double x) {
    const double y = b0 * x + s1;
    s1 = b1 * x - a1 * y + s2;
    s2 = b2 * x - a2 * y;
    return y;
}
WaveformBuilder::WaveformBuilder() : low_(150, false), rest_(150, true), mid_(2500, false), high_(2500, true) {}
void WaveformBuilder::append(const float* samples, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        const double x = std::isfinite(samples[i]) ? samples[i] : 0;
        appendFrame(x, std::abs(x));
    }
}
void WaveformBuilder::appendStereo(const float* interleaved, std::size_t frames) {
    for (std::size_t i = 0; i < frames; ++i) {
        const double left = std::isfinite(interleaved[i * 2]) ? interleaved[i * 2] : 0;
        const double right = std::isfinite(interleaved[i * 2 + 1]) ? interleaved[i * 2 + 1] : 0;
        appendFrame((left + right) * .5, std::max(std::abs(left), std::abs(right)));
    }
}
void WaveformBuilder::appendFrame(double mono, double peak) {
    const double l = low_.process(mono), r = rest_.process(mono);
    const double m = mid_.process(r), h = high_.process(r);
    peak_ = std::max(peak_, peak);
    lowSum_ += l * l;
    midSum_ += m * m;
    highSum_ += h * h;
    ++data_.frames;
    if (++count_ == Waveform::framesPerPoint) flush();
}
void WaveformBuilder::flush() {
    if (count_ == 0) return;
    data_.points.push_back({static_cast<float>(peak_), static_cast<float>(std::sqrt(lowSum_ / count_)),
        static_cast<float>(std::sqrt(midSum_ / count_)), static_cast<float>(std::sqrt(highSum_ / count_))});
    count_ = 0;
    peak_ = lowSum_ = midSum_ = highSum_ = 0;
}
Waveform WaveformBuilder::finish() { flush(); data_.buildLevels(); return std::move(data_); }

Waveform decodeWaveform(const std::string& path, std::stop_token stop, std::string& error) {
    GstElement* pipeline = gst_pipeline_new(nullptr);
    GstElement* source = gst_element_factory_make("uridecodebin", nullptr);
    GError* parseError = nullptr;
    GstElement* sinkBin = gst_parse_bin_from_description(
        "audioconvert ! audioresample ! audio/x-raw,format=F32LE,channels=2,rate=24000 ! "
        "appsink name=wave sync=false max-buffers=8 wait-on-eos=false", TRUE, &parseError);
    if (!source || !sinkBin || parseError) {
        error = parseError ? parseError->message : "No se pudo crear el decodificador";
        if (parseError) g_error_free(parseError);
        if (source) gst_object_unref(source);
        if (sinkBin) gst_object_unref(sinkBin);
        gst_object_unref(pipeline);
        return {};
    }
    GstElement* sink = gst_bin_get_by_name(GST_BIN(sinkBin), "wave");
    gst_bin_add_many(GST_BIN(pipeline), source, sinkBin, nullptr);
    gchar* uri = gst_filename_to_uri(path.c_str(), nullptr);
    g_object_set(source, "uri", uri, nullptr);
    g_free(uri);
    // Leave pictures compressed: decoding a film here would slow down its own playback.
    g_signal_connect(source, "autoplug-select", G_CALLBACK(+[](GstElement*, GstPad*, GstCaps*, GstElementFactory* factory, gpointer) -> int {
        constexpr int tryFactory = 0; // GstAutoplugSelectResult is not in the public headers.
        constexpr int exposePad = 1;
        return gst_element_factory_list_is_type(factory, GST_ELEMENT_FACTORY_TYPE_DECODER) &&
            gst_element_factory_list_is_type(factory, GST_ELEMENT_FACTORY_TYPE_MEDIA_VIDEO | GST_ELEMENT_FACTORY_TYPE_MEDIA_IMAGE) ? exposePad : tryFactory;
    }), nullptr);
    struct Link { GstElement* target; std::atomic<bool> silent{}; } link{sinkBin};
    g_signal_connect(source, "pad-added", G_CALLBACK(+[](GstElement*, GstPad* pad, gpointer data) {
        GstCaps* caps = gst_pad_get_current_caps(pad);
        const bool audio = caps && gst_structure_has_name(gst_caps_get_structure(caps, 0), "audio/x-raw");
        if (caps) gst_caps_unref(caps);
        GstPad* input = gst_element_get_static_pad(static_cast<Link*>(data)->target, "sink");
        if (audio && !gst_pad_is_linked(input)) gst_pad_link(pad, input);
        gst_object_unref(input);
    }), &link);
    g_signal_connect(source, "no-more-pads", G_CALLBACK(+[](GstElement*, gpointer data) {
        auto* self = static_cast<Link*>(data);
        GstPad* input = gst_element_get_static_pad(self->target, "sink");
        self->silent = !gst_pad_is_linked(input);
        gst_object_unref(input);
    }), &link);
    GstBus* bus = gst_element_get_bus(pipeline);
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    WaveformBuilder builder;
    auto lastSample = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
        GstSample* sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 100 * GST_MSECOND);
        if (sample) {
            GstBuffer* buffer = gst_sample_get_buffer(sample);
            GstMapInfo map{};
            if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
                builder.appendStereo(reinterpret_cast<const float*>(map.data), map.size / (2 * sizeof(float)));
                gst_buffer_unmap(buffer, &map);
            }
            gst_sample_unref(sample);
            lastSample = std::chrono::steady_clock::now();
        } else {
            GstMessage* message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
            if (message) {
                GError* detail = nullptr;
                gst_message_parse_error(message, &detail, nullptr);
                error = detail ? detail->message : "No se pudo leer el audio";
                if (detail) g_error_free(detail);
                gst_message_unref(message);
                break;
            }
            if (link.silent) { error = "El archivo no contiene audio"; break; }
            if (gst_app_sink_is_eos(GST_APP_SINK(sink))) break;
            if (std::chrono::steady_clock::now() - lastSample > std::chrono::seconds(15)) {
                error = "El archivo no contiene audio decodificable";
                break;
            }
        }
    }
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(sink);
    gst_object_unref(bus);
    gst_object_unref(pipeline);
    if (stop.stop_requested() || !error.empty()) return {};
    auto result = builder.finish();
    if (result.frames == 0) error = "El archivo no contiene audio";
    return result;
}

bool writeCache(const std::filesystem::path& path, const Waveform& wave) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    const std::uint64_t count = wave.points.size();
    out.write("ONDAW003", 8);
    out.write(reinterpret_cast<const char*>(&wave.frames), sizeof(wave.frames));
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));
    out.write(reinterpret_cast<const char*>(wave.points.data()), static_cast<std::streamsize>(count * sizeof(Point)));
    out.close();
    if (!out) { std::filesystem::remove(temporary, ec); return false; }
    std::filesystem::rename(temporary, path, ec);
    return !ec;
}
bool readCache(const std::filesystem::path& path, Waveform& wave) {
    std::ifstream in(path, std::ios::binary);
    char magic[8]{};
    std::uint64_t frames{}, count{};
    in.read(magic, 8);
    in.read(reinterpret_cast<char*>(&frames), sizeof(frames));
    in.read(reinterpret_cast<char*>(&count), sizeof(count));
    // The real file size bounds the allocation, so long recordings are cached too.
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (!in || ec || std::memcmp(magic, "ONDAW003", 8) || frames == 0 || size < 24 ||
        (size - 24) % sizeof(Point) != 0 || count != (size - 24) / sizeof(Point) ||
        count != frames / Waveform::framesPerPoint + (frames % Waveform::framesPerPoint != 0)) return false;
    Waveform candidate;
    candidate.frames = frames;
    candidate.points.resize(count);
    in.read(reinterpret_cast<char*>(candidate.points.data()), static_cast<std::streamsize>(count * sizeof(Point)));
    if (!in) return false;
    for (const auto& p : candidate.points) {
        for (float v : {p.peak, p.low, p.mid, p.high}) if (!std::isfinite(v) || v < 0) return false;
    }
    candidate.buildLevels();
    wave = std::move(candidate);
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), ec); // Recently used.
    return true;
}
void pruneCache(const std::filesystem::path& folder, std::uintmax_t maximumBytes) {
    struct Entry { std::filesystem::path path; std::uintmax_t size; std::filesystem::file_time_type used; };
    std::vector<Entry> entries;
    std::uintmax_t total = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code skip;
        if (it->path().extension() != ".owf" || !it->is_regular_file(skip)) continue;
        const auto size = it->file_size(skip);
        const auto used = skip ? std::filesystem::file_time_type{} : it->last_write_time(skip);
        if (skip) continue;
        total += size;
        entries.push_back({it->path(), size, used});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.used < b.used; });
    // The newest entry always stays, even if it is larger than the limit by itself.
    for (std::size_t i = 0; i + 1 < entries.size() && total > maximumBytes; ++i) {
        if (std::filesystem::remove(entries[i].path, ec)) total -= entries[i].size;
    }
}
} // namespace onda
