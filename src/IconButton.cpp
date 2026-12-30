#include "IconButton.hpp"
#include "WaveView.hpp"

namespace onda {
namespace {
struct Drawing { const char* path; bool filled; };
// 20 x 20 drawings.
Drawing drawing(Icon icon) {
    switch (icon) {
    case Icon::folder: return {"M2.5 5v10.5h15V7h-8l-2-2z", false};
    case Icon::queue: return {"M3 5h14M3 10h14M3 15h8", false};
    case Icon::add: return {"M10 4v12M4 10h12", false};
    case Icon::remove: return {"M5.5 5.5l9 9M14.5 5.5l-9 9", false};
    case Icon::up: return {"M12 4l-6 6 6 6", false};
    case Icon::home: return {"M3 9.5L10 3.5l7 6M5 8.5V16h10V8.5", false};
    case Icon::refresh: return {"M15.5 7a6 6 0 1 0 .5 4M16 3.5v4h-4", false};
    case Icon::shuffle: return {"M2 5.5h3l7 9h5M2 14.5h3l2-2.6M10 8.1l2-2.6h5M15 3l2.5 2.5L15 8M15 12l2.5 2.5L15 17", false};
    case Icon::previous: return {"M4 4h2v12H4zM16 4v12l-9-6z", true};
    case Icon::play: return {"M6 3l11 7-11 7z", true};
    case Icon::pause: return {"M5 3.5h3.5v13H5zM11.5 3.5H15v13h-3.5z", true};
    case Icon::next: return {"M14 4h2v12h-2zM4 4v12l9-6z", true};
    case Icon::repeat:
    case Icon::repeatOne: return {"M3 9V7.5a2 2 0 0 1 2-2h11.5M14 3l2.5 2.5L14 8M17 11v1.5a2 2 0 0 1-2 2H3.5M6 12l-2.5 2.5L6 17", false};
    case Icon::zoomIn: return {"M10 5v10M5 10h10", false};
    case Icon::zoomOut: return {"M5 10h10", false};
    case Icon::film: return {"M3 4.5h14v11H3zM6.5 4.5v11M13.5 4.5v11M3 8.2h3.5M3 11.8h3.5M13.5 8.2H17M13.5 11.8H17", false};
    case Icon::wave: return {"M3 9v2M6.5 6v8M10 3v14M13.5 6v8M17 9v2", false};
    case Icon::tracks: return {"M3 4h14v10H9.5l-3.5 3v-3H3zM6 7.5h8M6 10.500h5", false};
    case Icon::fullscreen: return {"M3 7V3h4M13 3h4v4M17 13v4h-4M7 17H3v-4", false};
    case Icon::leaveFullscreen: return {"M7 3v4H3M17 7h-4V3M13 17v-4h4M3 13h4v4", false};
    case Icon::none: break;
    }
    return {"", false};
}
}
void drawIcon(juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour) {
    const auto [text, filled] = drawing(icon);
    const float scale = area.getWidth() / 20;
    const auto place = juce::AffineTransform::scale(scale).translated(area.getX(), area.getY());
    const auto path = juce::Drawable::parseSVGPath(text);
    g.setColour(colour);
    if (filled) g.fillPath(path, place);
    else g.strokePath(path, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
    if (icon == Icon::repeatOne) {
        g.setFont(juce::FontOptions(10 * scale, juce::Font::bold));
        g.drawText("1", area, juce::Justification::centred);
    }
}
void IconButton::paintButton(juce::Graphics& g, bool over, bool down) {
    auto bounds = getLocalBounds().toFloat();
    const bool on = getToggleState();
    auto ink = on ? colours::green : ink_;
    if (primary_) {
        g.setColour(colours::green.brighter(down ? 0.0f : over ? 0.3f : 0.0f));
        g.fillEllipse(bounds);
        ink = colours::bg;
    } else if (over || down || (on && fillWhenOn_)) {
        g.setColour(colours::raised.brighter(down ? 0.15f : over ? 0.08f : 0.0f));
        g.fillRoundedRectangle(bounds, 8);
    }
    ink = ink.withMultipliedAlpha(isEnabled() ? 1.0f : 0.35f);
    const auto square = juce::Rectangle<float>(iconSize_, iconSize_);
    if (label_.isEmpty()) { drawIcon(g, icon_, square.withCentre(bounds.getCentre()), ink); return; }
    const auto font = juce::Font(juce::FontOptions(14));
    const float text = juce::GlyphArrangement::getStringWidth(font, label_) + 2, gap = icon_ == Icon::none ? 0.0f : 8.0f;
    const float icon = icon_ == Icon::none ? 0.0f : iconSize_;
    const float x = bounds.getCentreX() - (icon + gap + text) / 2;
    if (icon_ != Icon::none) drawIcon(g, icon_, square.withPosition(x, bounds.getCentreY() - iconSize_ / 2), ink);
    g.setFont(font);
    g.setColour(ink);
    g.drawText(label_, juce::Rectangle<float>(x + icon + gap, 0, text, bounds.getHeight()), juce::Justification::centredLeft, false);
}
} // namespace onda
