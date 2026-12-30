#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace onda {
enum class Icon { none, folder, queue, add, remove, up, home, refresh, shuffle, previous, play, pause, next, repeat, repeatOne, zoomIn, zoomOut, film, wave, tracks, fullscreen, leaveFullscreen };
void drawIcon(juce::Graphics&, Icon, juce::Rectangle<float> area, juce::Colour);

// Icon with an optional label. The name is what screen readers announce.
class IconButton final : public juce::Button {
public:
    IconButton(const juce::String& name, Icon icon, float iconSize = 20) : Button(name), icon_(icon), iconSize_(iconSize) {
        setWantsKeyboardFocus(false);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void setIcon(Icon icon) { if (icon_ != icon) { icon_ = icon; repaint(); } }
    void setLabel(const juce::String& label) { if (label_ != label) { label_ = label; repaint(); } }
    void setInk(juce::Colour ink) { ink_ = ink; repaint(); }
    void setPrimary(bool primary) { primary_ = primary; repaint(); }
    void setFillWhenOn(bool fill) { fillWhenOn_ = fill; }
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    Icon icon_;
    float iconSize_;
    juce::String label_;
    juce::Colour ink_{0xffb9c7d8};
    bool primary_{}, fillWhenOn_{};
};
} // namespace onda
