#include "WaveView.hpp"
#include <algorithm>
#include <cmath>

namespace onda {
namespace {
juce::String tickText(double seconds, bool precise) {
    if (!precise) return timeText(seconds);
    const auto hundredths = static_cast<juce::int64>(std::llround(seconds * 100));
    return timeText(static_cast<double>(hundredths / 100)) + "." + juce::String(hundredths % 100).paddedLeft('0', 2);
}
}
juce::String timeText(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    if (total >= 3600) return juce::String(total / 3600) + ":" + juce::String((total / 60) % 60).paddedLeft('0', 2) + ":" + juce::String(total % 60).paddedLeft('0', 2);
    return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
}
juce::Rectangle<int> WaveView::mainArea() const { return getLocalBounds().withTrimmedTop(30).withTrimmedBottom(90).reduced(12, 0); }
juce::Rectangle<int> WaveView::stripArea() const { return getLocalBounds().removeFromBottom(60).reduced(12, 8); }
void WaveView::setWave(std::shared_ptr<const Waveform> wave) {
    wave_ = std::move(wave);
    position_ = wave_ ? std::clamp(position_, 0.0, wave_->seconds()) : 0;
    dragging_ = false;
    view_ = wave_ ? centredView(position_, std::min(8.0, 2 * wave_->seconds()), wave_->seconds()) : View{};
    status_ = {};
    overview_ = {}; detail_ = {};
    repaint();
}
void WaveView::setStatus(const juce::String& status) { status_ = status; repaint(); }
void WaveView::setPosition(double seconds, bool playing) {
    juce::ignoreUnused(playing);
    const double position = wave_ ? std::clamp(seconds, 0.0, wave_->seconds()) : std::max(0.0, seconds);
    if (position == position_) return;
    position_ = position;
    if (wave_) view_ = centredView(position_, view_.length, wave_->seconds());
    repaint();
}
void WaveView::zoom(double factor) {
    if (!wave_) return;
    view_ = zoomCentredView(view_, factor, position_, wave_->seconds());
    repaint();
}
void WaveView::fit() { if (wave_) { view_ = centredView(position_, 2 * wave_->seconds(), wave_->seconds()); repaint(); } }
void WaveView::resized() { overview_ = {}; detail_ = {}; }
void WaveView::drawWave(juce::Graphics& g, juce::Rectangle<int> area, View view) {
    if (!wave_ || wave_->points.empty() || area.isEmpty() || view.length <= 0) return;
    double step = static_cast<double>(Waveform::framesPerPoint) / Waveform::rate;
    const std::vector<Point>* points = &wave_->points;
    const double secondsPerPixel = view.length / area.getWidth();
    for (const auto& level : wave_->levels) {
        if (step * 2 > secondsPerPixel) break;
        points = &level;
        step *= 2;
    }
    const float centre = static_cast<float>(area.getCentreY()), height = area.getHeight() * 0.46f;
    for (int x = 0; x < area.getWidth(); ++x) {
        const double from = view.start + static_cast<double>(x) / area.getWidth() * view.length;
        const double to = from + view.length / area.getWidth();
        if (to <= 0 || from >= wave_->seconds()) continue;
        const auto first = static_cast<std::size_t>(std::max(0.0, std::floor(from / step)));
        const auto last = std::min(points->size(), std::max(first + 1, static_cast<std::size_t>(std::ceil(std::min(to, wave_->seconds()) / step))));
        float peak = 0, low = 0, mid = 0, high = 0;
        for (auto i = first; i < last; ++i) {
            const auto& p = (*points)[i];
            peak = std::max(peak, p.peak);
            low += p.low; mid += p.mid * 1.6f; high += p.high * 4.0f;
        }
        const float total = low + mid + high;
        const auto colour = total > 0 ? juce::Colour::fromFloatRGBA(
            (low * 0.11f + mid * 0.31f + high * 0.91f) / total,
            (low * 0.73f + mid * 0.76f + high * 0.96f) / total,
            (low * 0.33f + mid * 0.97f + high) / total, 1) : colours::muted;
        g.setColour(colour.withMultipliedBrightness(0.65f + 0.35f * std::min(peak, 1.0f)));
        const float half = std::max(0.6f, std::min(1.0f, peak) * height);
        g.drawVerticalLine(area.getX() + x, centre - half, centre + half);
    }
}
void WaveView::paint(juce::Graphics& g) {
    g.setColour(colours::panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 12);
    auto area = mainArea();
    auto strip = stripArea();
    g.setFont(juce::FontOptions(11));
    g.setColour(colours::muted);
    g.drawText(wave_ ? juce::String(u8"FORMA DE ONDA · ") + juce::String(view_.length, view_.length < 1 ? 2 : 1) + " s" : "FORMA DE ONDA", 14, 7, 230, 20, juce::Justification::centredLeft);
    g.drawText("GRAVES  /  MEDIOS  /  AGUDOS", getWidth() - 250, 7, 235, 20, juce::Justification::centredRight);
    g.setColour(colours::line.withAlpha(0.6f));
    g.drawHorizontalLine(area.getCentreY(), static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
    if (!wave_) {
        g.setColour(colours::muted);
        g.setFont(juce::FontOptions(17));
        g.drawFittedText(status_, area.reduced(30), juce::Justification::centred, 3);
        return;
    }
    const float scale = std::clamp(g.getInternalContext().getPhysicalPixelScaleFactor(), 1.0f, 3.0f);
    const int pixelWidth = std::max(1, static_cast<int>(std::ceil(area.getWidth() * scale)));
    const int pixelHeight = std::max(1, static_cast<int>(std::ceil(area.getHeight() * scale)));
    if (detail_.isNull() || detail_.getWidth() != pixelWidth || detail_.getHeight() != pixelHeight || imageView_.start != view_.start || imageView_.length != view_.length) {
        if (detail_.isNull() || detail_.getWidth() != pixelWidth || detail_.getHeight() != pixelHeight)
            detail_ = juce::Image(juce::Image::ARGB, pixelWidth, pixelHeight, true);
        else detail_.clear(detail_.getBounds());
        juce::Graphics image(detail_);
        drawWave(image, detail_.getBounds(), view_);
        imageView_ = view_;
    }
    g.drawImage(detail_, area.toFloat());
    // Readable time grid at every zoom level.
    const double raw = view_.length / 6;
    double grid = .01;
    for (double step : {.01, .02, .05, .1, .2, .5, 1., 2., 5., 10., 15., 30., 60., 120., 300., 600., 1800., 3600.}) if (step <= raw) grid = step;
    g.setFont(juce::FontOptions(11));
    for (double t = std::max(0.0, std::ceil(view_.start / grid) * grid); t <= wave_->seconds() && t < view_.start + view_.length; t += grid) {
        const int x = area.getX() + static_cast<int>((t - view_.start) / view_.length * area.getWidth());
        g.setColour(colours::line.withAlpha(0.65f));
        g.drawVerticalLine(x, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
        g.setColour(colours::muted);
        g.drawText(tickText(t, grid < 1), x + 4, area.getBottom() + 4, 70, 18, juce::Justification::centredLeft);
    }
    g.setColour(juce::Colour(0xffffc577));
    g.fillRect(static_cast<float>(area.getCentreX()) - 1, static_cast<float>(area.getY()), 2.0f, static_cast<float>(area.getHeight()));
    const int overviewWidth = std::max(1, static_cast<int>(std::ceil(strip.getWidth() * scale)));
    const int overviewHeight = std::max(1, static_cast<int>(std::ceil(strip.getHeight() * scale)));
    if (overview_.isNull() || overview_.getWidth() != overviewWidth || overview_.getHeight() != overviewHeight) {
        overview_ = juce::Image(juce::Image::ARGB, overviewWidth, overviewHeight, true);
        juce::Graphics image(overview_);
        drawWave(image, overview_.getBounds(), {0, wave_->seconds()});
    }
    g.setColour(colours::bg);
    g.fillRoundedRectangle(strip.toFloat(), 5);
    g.drawImage(overview_, strip.toFloat());
    const double visibleStart = std::max(0.0, view_.start);
    const double visibleEnd = std::min(wave_->seconds(), view_.start + view_.length);
    const auto viewport = juce::Rectangle<float>(static_cast<float>(strip.getX() + visibleStart / wave_->seconds() * strip.getWidth()),
        static_cast<float>(strip.getY()), static_cast<float>((visibleEnd - visibleStart) / wave_->seconds() * strip.getWidth()), static_cast<float>(strip.getHeight()));
    g.setColour(colours::blue.withAlpha(0.08f));
    g.fillRect(viewport);
    g.setColour(colours::blue.withAlpha(0.75f));
    g.drawRect(viewport, 1);
    g.setColour(colours::blue);
    g.drawVerticalLine(strip.getX() + static_cast<int>(position_ / wave_->seconds() * strip.getWidth()), static_cast<float>(strip.getY()), static_cast<float>(strip.getBottom()));
}
void WaveView::requestSeek(double seconds) {
    if (!wave_) return;
    const double target = std::clamp(seconds, 0.0, wave_->seconds());
    setPosition(target, false);
    if (onSeek) onSeek(target);
}
void WaveView::seekAt(const juce::MouseEvent& e, bool overview) {
    if (!wave_) return;
    const auto area = overview ? stripArea() : mainArea();
    const double fraction = std::clamp(static_cast<double>(e.x - area.getX()) / area.getWidth(), 0.0, 1.0);
    requestSeek(overview ? fraction * wave_->seconds() : pressView_.start + fraction * pressView_.length);
}
void WaveView::mouseDown(const juce::MouseEvent& e) {
    dragging_ = false;
    pressedOnOverview_ = stripArea().contains(e.getPosition());
    pressPosition_ = position_;
    pressView_ = view_;
    if (pressedOnOverview_) seekAt(e, true);
}
void WaveView::mouseDrag(const juce::MouseEvent& e) {
    if (!wave_) return;
    if (pressedOnOverview_) { seekAt(e, true); return; }
    if (!mainArea().contains(e.getMouseDownPosition())) return;
    if (e.getDistanceFromDragStart() < 3 && !dragging_) return;
    dragging_ = true;
    requestSeek(pressPosition_ - static_cast<double>(e.getDistanceFromDragStartX()) / mainArea().getWidth() * pressView_.length);
}
void WaveView::mouseUp(const juce::MouseEvent& e) {
    if (!pressedOnOverview_ && !dragging_ && mainArea().contains(e.getMouseDownPosition())) seekAt(e, false);
    dragging_ = false;
}
void WaveView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (!wave_) return;
    if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY)) {
        const double delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        requestSeek(position_ - delta * view_.length);
    } else {
        zoom(std::pow(1.5, -wheel.deltaY * 4));
    }
    repaint();
}
} // namespace onda
