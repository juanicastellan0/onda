#pragma once
#include "Waveform.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <functional>
#include <memory>

namespace onda {
namespace colours {
inline const juce::Colour bg{0xff0b1018}, panel{0xff111a26}, line{0xff253345}, text{0xffeaf1fa}, muted{0xff9aabc0}, green{0xff62e7aa}, blue{0xff6bbffc},
    raised{0xff1d2c3e}, playhead{0xffffc577}, bass{0xff2fbe85}, middle{0xff6bbffc}, treble{0xfff4f8fd};
}
juce::String timeText(double seconds);
class WaveView final : public juce::Component {
public:
    WaveView() { setOpaque(true); }
    void setWave(std::shared_ptr<const Waveform> wave);
    void setPosition(double seconds, bool playing);
    void setStatus(const juce::String& status);
    // Length of the file, known before the analysis ends. A film can outlast its sound.
    void setDuration(double seconds, bool isFilm);
    void setStripOnly(bool stripOnly); // Only the overview, as the seek bar under a film.
    int stripHeight() const { return getHeight() < 400 && !stripOnly_ ? 48 : stripOnly_ ? getHeight() : 72; }
    void zoom(double factor);
    void fit();
    View visibleRange() const { return view_; }
    std::function<void(double)> onSeek;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    std::shared_ptr<const Waveform> wave_;
    View view_;
    double position_{}, duration_{};
    bool dragging_{}, pressedOnOverview_{}, stripOnly_{};
    double pressPosition_{};
    View pressView_;
    juce::String status_{u8"Abrí un archivo o arrastrá tu música acá"};
    juce::Image overview_, detail_;
    View imageView_{-1, -1};
    double total() const { return std::max(duration_, wave_ ? wave_->seconds() : 0.0); }
    juce::Rectangle<int> mainArea() const;
    juce::Rectangle<int> stripArea() const;
    void drawWave(juce::Image&, View, juce::Colour background, bool dimPlayed) const;
    void requestSeek(double seconds);
    void seekAt(const juce::MouseEvent&, bool overview);
};
} // namespace onda
