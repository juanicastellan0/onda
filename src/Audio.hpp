#pragma once
#include <gst/gst.h>
#include <string>
#include <vector>

namespace onda {
struct Output { std::string id, name; };
struct PlaybackEvent {
    bool ended{}, outputsChanged{};
    std::string error, title, artist;
};

// All methods run on the UI thread. GStreamer owns its streaming threads.
class Audio {
public:
    explicit Audio(bool silent = false);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;
    bool open(const std::string& path, bool autoplay);
    void close();
    bool isOpen() const { return !path_.empty(); }
    void play(bool enabled);
    bool seek(double seconds);
    void setVolume(double volume);
    bool setOutput(const std::string& id);
    std::vector<Output> outputs() const;
    std::string outputId() const { return outputId_; }
    std::string currentDevice() const;
    double position() const;
    double duration() const;
    bool playing() const { return playing_; }
    PlaybackEvent poll();
private:
    GstElement* player_{};
    GstElement* sink_{}; // owned ref, independent of playbin
    GstBus* bus_{};
    GstDeviceMonitor* monitor_{};
    GstBus* deviceBus_{};
    std::vector<GstDevice*> devices_;
    std::vector<Output> outputs_;
    std::string path_, outputId_;
    bool playing_{}, silent_{};
    double pendingSeek_{-1};
    void refreshOutputs();
    GstElement* makeSink(const std::string& id) const;
};
} // namespace onda
