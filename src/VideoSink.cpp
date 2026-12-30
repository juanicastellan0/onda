#include "VideoSink.hpp"
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace onda {
VideoSink::VideoSink() {
    gst_init(nullptr, nullptr); // Built before the player that owns it.
    // Slow video is handled before the decoder (see catchUp), so what does get decoded is shown.
    bin_ = gst_parse_bin_from_description(
        "videoconvertscale name=scale n-threads=0 add-borders=false ! capsfilter name=size ! "
        "videoflip video-direction=auto ! appsink name=frames sync=true qos=false max-buffers=1 drop=true enable-last-sample=false",
        TRUE, nullptr);
    if (!bin_) throw std::runtime_error("Faltan los elementos de video de GStreamer");
    gst_object_ref_sink(bin_);
    filter_ = gst_bin_get_by_name(GST_BIN(bin_), "size");
    sink_ = gst_bin_get_by_name(GST_BIN(bin_), "frames");
    GstAppSinkCallbacks callbacks{};
    callbacks.new_preroll = [](GstAppSink* sink, gpointer self) { static_cast<VideoSink*>(self)->store(gst_app_sink_pull_preroll(sink)); return GST_FLOW_OK; };
    callbacks.new_sample = [](GstAppSink* sink, gpointer self) { static_cast<VideoSink*>(self)->store(gst_app_sink_pull_sample(sink)); return GST_FLOW_OK; };
    gst_app_sink_set_callbacks(GST_APP_SINK(sink_), &callbacks, this, nullptr);
    GstPad* pad = gst_element_get_static_pad(bin_, "sink");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, &VideoSink::onEvent, this, nullptr);
    gst_object_unref(pad);
    updateTarget();
}
VideoSink::~VideoSink() {
    gst_element_set_state(bin_, GST_STATE_NULL);
    if (sample_) gst_sample_unref(sample_);
    gst_object_unref(filter_);
    gst_object_unref(sink_);
    gst_object_unref(bin_);
}
namespace {
struct Lag { GstElement* pipeline; bool skipping; };
GstPadProbeReturn skipIfLate(GstPad* pad, GstPadProbeInfo* info, gpointer data) {
    auto& lag = *static_cast<Lag*>(data);
    GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    if (!GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)) { lag.skipping = false; return GST_PAD_PROBE_OK; }
    if (lag.skipping) return GST_PAD_PROBE_DROP;
    if (GST_STATE(lag.pipeline) != GST_STATE_PLAYING || GST_STATE_PENDING(lag.pipeline) != GST_STATE_VOID_PENDING || !GST_BUFFER_PTS_IS_VALID(buffer)) return GST_PAD_PROBE_OK;
    GstEvent* event = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    if (!event) return GST_PAD_PROBE_OK;
    const GstSegment* segment = nullptr;
    gst_event_parse_segment(event, &segment);
    // Frames between a key frame and an exact seek target are never due; they must be decoded.
    const auto due = gst_segment_to_running_time(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
    gst_event_unref(event);
    GstClock* clock = gst_element_get_clock(lag.pipeline);
    if (!clock) return GST_PAD_PROBE_OK;
    const auto now = gst_clock_get_time(clock), base = gst_element_get_base_time(lag.pipeline);
    gst_object_unref(clock);
    lag.skipping = GST_CLOCK_TIME_IS_VALID(due) && now > base && now - base > due + 200 * GST_MSECOND;
    return lag.skipping ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
}
}
void VideoSink::catchUp(GstElement* pipeline) {
    g_signal_connect(pipeline, "deep-element-added", G_CALLBACK(+[](GstBin* pipeline, GstBin*, GstElement* element, gpointer) {
        const char* kind = gst_element_get_metadata(element, GST_ELEMENT_METADATA_KLASS);
        if (!kind || !std::strstr(kind, "Decoder") || !std::strstr(kind, "Video") || GST_IS_BIN(element)) return;
        if (GstPad* pad = gst_element_get_static_pad(element, "sink")) {
            gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, &skipIfLate, new Lag{GST_ELEMENT(pipeline), false}, [](gpointer data) { delete static_cast<Lag*>(data); });
            gst_object_unref(pad);
        }
    }), nullptr);
}
GstPadProbeReturn VideoSink::onEvent(GstPad*, GstPadProbeInfo* info, gpointer data) {
    auto& self = *static_cast<VideoSink*>(data);
    GstEvent* event = GST_PAD_PROBE_INFO_EVENT(info);
    if (GST_EVENT_TYPE(event) == GST_EVENT_CAPS) {
        GstCaps* caps = nullptr;
        gst_event_parse_caps(event, &caps);
        GstVideoInfo video;
        if (gst_video_info_from_caps(&video, caps)) {
            {
                std::lock_guard lock(self.mutex_);
                self.coded_ = {GST_VIDEO_INFO_WIDTH(&video), GST_VIDEO_INFO_HEIGHT(&video)};
                self.pixelAspect_ = static_cast<double>(GST_VIDEO_INFO_PAR_N(&video)) / std::max(1, GST_VIDEO_INFO_PAR_D(&video));
            }
            self.updateTarget(); // Before the first frame is scaled.
        }
    } else if (GST_EVENT_TYPE(event) == GST_EVENT_TAG) {
        GstTagList* tags = nullptr;
        gst_event_parse_tag(event, &tags);
        gchar* orientation = nullptr;
        if (gst_tag_list_get_string(tags, GST_TAG_IMAGE_ORIENTATION, &orientation)) {
            const std::string value = orientation;
            g_free(orientation);
            {
                std::lock_guard lock(self.mutex_);
                self.turned_ = value.ends_with("-90") || value.ends_with("-270");
            }
            self.updateTarget();
        }
    }
    return GST_PAD_PROBE_OK;
}
VideoSize VideoSink::fit(VideoSize video, VideoSize view) {
    if (video.width <= 0 || video.height <= 0 || view.width <= 0 || view.height <= 0) return video;
    const double scale = std::min(static_cast<double>(view.width) / video.width, static_cast<double>(view.height) / video.height);
    return {std::max(2, static_cast<int>(std::lround(video.width * scale))), std::max(2, static_cast<int>(std::lround(video.height * scale)))};
}
VideoSize VideoSink::shown() const {
    const VideoSize square{static_cast<int>(std::lround(coded_.width * pixelAspect_)), coded_.height};
    return turned_ ? VideoSize{square.height, square.width} : square;
}
void VideoSink::updateTarget() {
    GstCaps* caps = nullptr;
    {
        std::lock_guard lock(mutex_);
        auto target = fit(shown(), view_);
        if (turned_) std::swap(target.width, target.height); // Scaling happens before turning.
        if (target.width > 0 && target == target_) return;
        target_ = target;
        caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGR", nullptr);
        if (target.width > 0) gst_caps_set_simple(caps, "width", G_TYPE_INT, target.width, "height", G_TYPE_INT, target.height,
            "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr);
    }
    g_object_set(filter_, "caps", caps, nullptr);
    gst_caps_unref(caps);
}
void VideoSink::setViewSize(VideoSize physicalPixels) {
    {
        std::lock_guard lock(mutex_);
        if (view_ == physicalPixels) return;
        view_ = physicalPixels;
    }
    updateTarget();
}
VideoSize VideoSink::videoSize() const {
    std::lock_guard lock(mutex_);
    return shown();
}
void VideoSink::store(GstSample* sample) {
    if (!sample) return;
    GstSample* old = nullptr;
    {
        std::lock_guard lock(mutex_);
        old = std::exchange(sample_, sample);
        fresh_ = true;
    }
    if (old) gst_sample_unref(old);
    if (onFrame_) onFrame_();
}
bool VideoSink::readFrame(const Reader& reader) {
    GstSample* sample = nullptr;
    {
        std::lock_guard lock(mutex_);
        if (!fresh_ || !sample_) return false;
        fresh_ = false;
        sample = gst_sample_ref(sample_);
    }
    GstVideoInfo info;
    GstVideoFrame frame;
    const bool ok = gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) &&
        gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ);
    if (ok) {
        reader(static_cast<const std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0)),
            {GST_VIDEO_FRAME_WIDTH(&frame), GST_VIDEO_FRAME_HEIGHT(&frame)}, GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0));
        gst_video_frame_unmap(&frame);
    }
    gst_sample_unref(sample);
    return ok;
}
double VideoSink::frameTime() const {
    std::lock_guard lock(mutex_);
    if (!sample_) return -1;
    const auto time = gst_segment_to_stream_time(gst_sample_get_segment(sample_), GST_FORMAT_TIME, GST_BUFFER_PTS(gst_sample_get_buffer(sample_)));
    return GST_CLOCK_TIME_IS_VALID(time) ? static_cast<double>(time) / GST_SECOND : -1;
}
void VideoSink::reset() {
    {
        std::lock_guard lock(mutex_);
        if (sample_) gst_sample_unref(std::exchange(sample_, nullptr));
        fresh_ = turned_ = false;
        coded_ = {};
        pixelAspect_ = 1;
    }
    updateTarget();
}
} // namespace onda
