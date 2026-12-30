#pragma once
#include "VideoSink.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace onda {
class VideoView final : public juce::Component, private juce::AsyncUpdater {
public:
    explicit VideoView(VideoSink& source);
    ~VideoView() override { cancelPendingUpdate(); } // Stop the pipeline first: it calls from its threads.
    void clear();
    bool hasPicture() const { return image_.isValid(); }
    void setSubtitle(const juce::String& text);
    void setBottomInset(int pixels); // Keeps subtitles above controls that cover the picture.
    std::function<void()> onDoubleClick, onResizedPicture;
    std::function<void(float)> onWheel;
    void paint(juce::Graphics&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override { if (onWheel) onWheel(wheel.deltaY); }
private:
    VideoSink& source_;
    juce::Image image_;
    juce::String subtitle_;
    int bottomInset_{};
    VideoSize asked_;
    void handleAsyncUpdate() override;
    void paintSubtitle(juce::Graphics&) const;
};
} // namespace onda
