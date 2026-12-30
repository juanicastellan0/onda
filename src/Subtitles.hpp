#pragma once
#include <gst/gst.h>
#include <map>
#include <mutex>
#include <string>

namespace onda {
// Collects subtitle text from playbin. The window draws it, so it stays sharp and upright
// whatever the resolution and rotation of the video.
class Subtitles {
public:
    Subtitles();
    ~Subtitles();
    Subtitles(const Subtitles&) = delete;
    Subtitles& operator=(const Subtitles&) = delete;
    GstElement* element() const { return sink_; }
    std::string at(double seconds) const;
    void clear();
    static std::string plainText(const std::string& markup);
private:
    struct Cue { double end; std::string text; };
    GstElement* sink_{};
    mutable std::mutex mutex_;
    std::map<double, Cue> cues_;
    void store(GstSample* sample);
};
} // namespace onda
