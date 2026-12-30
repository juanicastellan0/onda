#pragma once
#include "Subtitles.hpp"
#include "VideoSink.hpp"
#include <gst/gst.h>
#include <chrono>
#include <string>
#include <vector>

namespace onda {
struct Output { std::string id, name; };
struct PlaybackEvent {
    bool ended{}, outputsChanged{};
    std::string error, title, artist;
    std::string missingDecoder; // Name of a format this system cannot decode.
};
struct Track { int index; std::string name; };

// All methods run on the UI thread. GStreamer owns its streaming threads.
class Audio {
public:
    explicit Audio(bool silent = false);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;
    // Music is opened without video so that cover art is not shown as a still film.
    bool open(const std::string& path, bool autoplay, bool withVideo = false);
    VideoSink& video() { return video_; }
    bool loaded() const { return loaded_; } // The streams of the current file are known.
    void refreshFrame(); // Render the paused frame again, after the view changed size.
    std::vector<Track> audioTracks() const { return tracks("n-audio", "get-audio-tags"); }
    std::vector<Track> subtitleTracks() const; // Those in the film, then the file beside it.
    int audioTrack() const;
    int subtitleTrack() const; // -1 when subtitles are off.
    void setAudioTrack(int index);
    void setSubtitleTrack(int index);
    std::string subtitle() const;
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
    VideoSink video_;
    Subtitles subtitles_, fileSubtitles_;
    std::string subtitleFile_;
    int embeddedSubtitles() const;
    GstElement* player_{};
    GstElement* sink_{}; // owned ref, independent of playbin
    GstBus* bus_{};
    GstDeviceMonitor* monitor_{};
    GstBus* deviceBus_{};
    std::vector<GstDevice*> devices_;
    std::vector<Output> outputs_;
    std::string path_, outputId_;
    bool playing_{}, silent_{}, withVideo_{}, loaded_{}, subtitlesShown_{true}, useSubtitleFile_{};
    std::string missingVideo_, missingAudio_;
    double pendingSeek_{-1};
    // Exact seeks in video are slow: while one runs, only the latest request waits.
    double seekTarget_{-1}, queuedSeek_{-1}, pausedAt_{-1};
    std::chrono::steady_clock::time_point seekStarted_;
    bool seekNow(double seconds);
    std::vector<Track> tracks(const char* count, const char* tagSignal) const;
    void refreshOutputs();
    GstElement* makeSink(const std::string& id) const;
};
} // namespace onda
