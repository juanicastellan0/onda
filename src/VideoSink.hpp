#pragma once
#include <gst/gst.h>
#include <cstdint>
#include <functional>
#include <mutex>

namespace onda {
struct VideoSize { int width{}, height{}; };
inline bool operator==(VideoSize a, VideoSize b) { return a.width == b.width && a.height == b.height; }

// Video output for playbin. GStreamer decodes, scales to the visible size and applies the
// recorded rotation on its own threads; the window only copies finished pixels.
class VideoSink {
public:
    // 24-bit rows in blue, green, red order, valid only during the call.
    using Reader = std::function<void(const std::uint8_t* pixels, VideoSize size, int stride)>;

    VideoSink();
    ~VideoSink();
    VideoSink(const VideoSink&) = delete;
    VideoSink& operator=(const VideoSink&) = delete;
    GstElement* element() const { return bin_; }
    // When decoding cannot keep up, drop compressed video up to the next key frame: the picture
    // jumps ahead for a moment instead of falling further and further behind the sound.
    static void catchUp(GstElement* pipeline);
    // Runs on a streaming thread whenever a frame is due. Set it before playing.
    void setFrameHandler(std::function<void()> handler) { onFrame_ = std::move(handler); }
    void setViewSize(VideoSize physicalPixels);
    VideoSize videoSize() const; // As shown, before scaling; empty when there is no video.
    bool readFrame(const Reader& reader); // False if there is nothing newer than the last one read.
    double frameTime() const;
    void reset(); // Only while the pipeline is stopped.
private:
    GstElement* bin_{};
    GstElement* filter_{};
    GstElement* sink_{};
    std::function<void()> onFrame_;
    mutable std::mutex mutex_;
    GstSample* sample_{};
    bool fresh_{}, turned_{};
    VideoSize coded_, view_, target_;
    double pixelAspect_{1};
    static GstPadProbeReturn onEvent(GstPad*, GstPadProbeInfo* info, gpointer self);
    static VideoSize fit(VideoSize video, VideoSize view);
    void store(GstSample* sample);
    void updateTarget();
    VideoSize shown() const; // Call with the mutex held.
};
} // namespace onda
