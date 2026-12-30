#include "VideoView.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace onda {
VideoView::VideoView(VideoSink& source) : source_(source) {
    setOpaque(true);
    source_.setFrameHandler([this] { triggerAsyncUpdate(); });
}
void VideoView::clear() {
    cancelPendingUpdate();
    image_ = {};
    subtitle_ = {};
    repaint();
}
void VideoView::setSubtitle(const juce::String& text) {
    if (subtitle_ == text) return;
    subtitle_ = text;
    repaint();
}
void VideoView::setBottomInset(int pixels) { if (bottomInset_ != pixels) { bottomInset_ = pixels; repaint(); } }
void VideoView::handleAsyncUpdate() {
    const bool changed = source_.readFrame([this](const std::uint8_t* pixels, VideoSize size, int stride) {
        // JUCE's 24-bit images use the same byte order, so rows are copied as they are.
        if (!image_.isValid() || image_.getWidth() != size.width || image_.getHeight() != size.height)
            image_ = juce::Image(juce::Image::RGB, size.width, size.height, false, juce::SoftwareImageType());
        juce::Image::BitmapData target(image_, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < size.height; ++y) std::memcpy(target.getLinePointer(y), pixels + static_cast<std::ptrdiff_t>(y) * stride, static_cast<std::size_t>(size.width) * 3);
    });
    if (changed) repaint();
}
void VideoView::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black);
    const float scale = std::max(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const VideoSize view{static_cast<int>(std::lround(getWidth() * scale)), static_cast<int>(std::lround(getHeight() * scale))};
    if (!(view == asked_)) {
        asked_ = view;
        source_.setViewSize(view);
        if (onResizedPicture) onResizedPicture();
    }
    if (image_.isValid()) {
        // Frames normally arrive at the exact size; the fit only matters just after a resize.
        const float fit = std::min(static_cast<float>(view.width) / static_cast<float>(image_.getWidth()), static_cast<float>(view.height) / static_cast<float>(image_.getHeight()));
        const bool exact = std::abs(fit - 1) < 0.005f;
        const float width = static_cast<float>(image_.getWidth()) * (exact ? 1 : fit), height = static_cast<float>(image_.getHeight()) * (exact ? 1 : fit);
        const float x = std::floor((static_cast<float>(view.width) - width) / 2), y = std::floor((static_cast<float>(view.height) - height) / 2);
        g.drawImage(image_, juce::Rectangle<float>(x, y, width, height) / scale);
    }
    paintSubtitle(g);
}
void VideoView::paintSubtitle(juce::Graphics& g) const {
    if (subtitle_.isEmpty()) return;
    const float size = std::clamp(static_cast<float>(getHeight()) * 0.055f, 16.0f, 54.0f);
    const auto area = getLocalBounds().withTrimmedBottom(bottomInset_).toFloat().reduced(size, size * 0.6f);
    juce::GlyphArrangement glyphs;
    glyphs.addJustifiedText(juce::Font(juce::FontOptions(size, juce::Font::bold)), subtitle_, area.getX(), 0, area.getWidth(), juce::Justification::horizontallyCentred);
    juce::Path outline;
    glyphs.createPath(outline);
    const auto bounds = glyphs.getBoundingBox(0, -1, true);
    outline.applyTransform(juce::AffineTransform::translation(0, area.getBottom() - bounds.getBottom()));
    g.setColour(juce::Colours::black);
    g.strokePath(outline, juce::PathStrokeType(size * 0.16f, juce::PathStrokeType::curved));
    g.setColour(juce::Colours::white);
    g.fillPath(outline);
}
} // namespace onda
