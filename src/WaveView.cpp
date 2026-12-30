#include "WaveView.hpp"
#include <algorithm>
#include <cmath>

namespace onda {
namespace {
constexpr int rulerHeight = 28;
constexpr float playedDim = 0.55f;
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
juce::Rectangle<int> WaveView::mainArea() const { return stripOnly_ ? juce::Rectangle<int>() : getLocalBounds().withTrimmedBottom(stripArea().getHeight() + rulerHeight); }
juce::Rectangle<int> WaveView::stripArea() const { return getLocalBounds().removeFromBottom(stripHeight()); }
void WaveView::setWave(std::shared_ptr<const Waveform> wave) {
    wave_ = std::move(wave);
    if (wave_ && wave_->points.empty()) wave_.reset();
    if (!wave_) duration_ = 0;
    position_ = wave_ ? std::clamp(position_, 0.0, total()) : 0;
    dragging_ = false;
    view_ = wave_ ? centredView(position_, std::min(8.0, 2 * total()), total()) : View{};
    status_ = {};
    overview_ = {}; detail_ = {};
    repaint();
}
void WaveView::setStatus(const juce::String& status) { status_ = status; repaint(); }
void WaveView::setDuration(double seconds, bool isFilm) {
    // For music the analysis is exact; container lengths can differ by a few milliseconds.
    const double duration = wave_ && !isFilm ? 0 : std::max(0.0, seconds);
    if (std::abs(duration - duration_) < .001) return;
    duration_ = duration;
    overview_ = {};
    repaint();
}
void WaveView::setStripOnly(bool stripOnly) {
    if (stripOnly_ == stripOnly) return;
    stripOnly_ = stripOnly;
    resized();
    repaint();
}
void WaveView::setPosition(double seconds, bool playing) {
    juce::ignoreUnused(playing);
    const double position = wave_ ? std::clamp(seconds, 0.0, total()) : std::max(0.0, seconds);
    if (position == position_) return;
    position_ = position;
    if (wave_) view_ = centredView(position_, view_.length, total());
    if (stripOnly_ || !wave_) repaint(stripArea());
    else repaint();
}
void WaveView::zoom(double factor) {
    if (!wave_) return;
    view_ = zoomCentredView(view_, factor, position_, total());
    repaint();
}
void WaveView::fit() { if (wave_) { view_ = centredView(position_, 2 * total(), total()); repaint(); } }
void WaveView::resized() { overview_ = {}; detail_ = {}; }
// Three bands on top of each other, tallest at the back, so a kick, a voice and a hi-hat stay
// readable at the same time. The tallest always reaches the true peak of the audio.
void WaveView::drawWave(juce::Image& image, View view, juce::Colour background, bool dimPlayed) const {
    image.clear(image.getBounds(), background);
    const int width = image.getWidth(), height = image.getHeight();
    if (!wave_ || wave_->points.empty() || view.length <= 0) return;
    double step = static_cast<double>(Waveform::framesPerPoint) / Waveform::rate;
    const std::vector<Point>* points = &wave_->points;
    const double secondsPerPixel = view.length / width;
    for (const auto& level : wave_->levels) {
        if (step * 2 > secondsPerPixel) break;
        points = &level;
        step *= 2;
    }
    juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readWrite);
    const int centre = height / 2, playedWidth = dimPlayed ? width / 2 : 0;
    struct Band { float level; juce::PixelARGB colour; };
    // What already played stays visible but steps back.
    const auto shade = [&](juce::Colour colour, bool played) { return (played ? colour.interpolatedWith(background, playedDim) : colour).getPixelARGB(); };
    const juce::PixelARGB inks[2][3] = {
        {shade(colours::bass, false), shade(colours::middle, false), shade(colours::treble, false)},
        {shade(colours::bass, true), shade(colours::middle, true), shade(colours::treble, true)}};
    for (int x = 0; x < width; ++x) {
        const double from = view.start + x * secondsPerPixel, to = from + secondsPerPixel;
        if (to <= 0 || from >= wave_->seconds()) continue;
        const auto first = static_cast<std::size_t>(std::max(0.0, std::floor(from / step)));
        const auto last = std::min(points->size(), std::max(first + 1, static_cast<std::size_t>(std::ceil(std::min(to, wave_->seconds()) / step))));
        float peak = 0, low = 0, mid = 0, high = 0;
        for (auto i = first; i < last; ++i) {
            const auto& p = (*points)[i];
            peak = std::max(peak, p.peak);
            low = std::max(low, p.low); mid = std::max(mid, p.mid); high = std::max(high, p.high);
        }
        // Music carries far less energy in the upper bands; the same weights as NeoBox balance them.
        const auto& ink = inks[x < playedWidth];
        Band bands[] = {{low, ink[0]}, {mid * 1.6f, ink[1]}, {high * 4.0f, ink[2]}};
        std::sort(std::begin(bands), std::end(bands), [](const Band& a, const Band& b) { return a.level > b.level; });
        const float tallest = std::max(bands[0].level, 1e-9f);
        for (const auto& band : bands) {
            const int half = static_cast<int>(std::lround(std::min(1.0f, peak) * band.level / tallest * static_cast<float>(height) * 0.46f));
            if (half == 0 && &band != &bands[0]) continue;
            const int top = std::max(0, centre - half), bottom = std::min(height - 1, centre + half);
            auto* pixel = pixels.getPixelPointer(x, top);
            for (int y = top; y <= bottom; ++y, pixel += pixels.lineStride) reinterpret_cast<juce::PixelRGB*>(pixel)->set(band.colour);
        }
    }
}
void WaveView::paint(juce::Graphics& g) {
    g.fillAll(colours::bg);
    const auto area = mainArea(), strip = stripArea();
    g.setColour(colours::panel);
    g.fillRect(strip);
    if (!wave_ && !area.isEmpty()) {
        g.setColour(colours::muted);
        g.setFont(juce::FontOptions(17));
        g.drawFittedText(status_, area.reduced(30), juce::Justification::centred, 3);
    }
    const float scale = std::clamp(g.getInternalContext().getPhysicalPixelScaleFactor(), 1.0f, 3.0f);
    const auto fits = [scale](const juce::Image& image, juce::Rectangle<int> bounds) {
        return image.isValid() && image.getWidth() == static_cast<int>(std::ceil(bounds.getWidth() * scale)) && image.getHeight() == static_cast<int>(std::ceil(bounds.getHeight() * scale));
    };
    const auto blank = [scale](juce::Rectangle<int> bounds) {
        return juce::Image(juce::Image::RGB, static_cast<int>(std::ceil(bounds.getWidth() * scale)), static_cast<int>(std::ceil(bounds.getHeight() * scale)), false, juce::SoftwareImageType());
    };
    if (wave_ && !area.isEmpty()) {
        if (!fits(detail_, area) || imageView_.start != view_.start || imageView_.length != view_.length) {
            if (!fits(detail_, area)) detail_ = blank(area);
            drawWave(detail_, view_, colours::bg, true);
            imageView_ = view_;
        }
        const int centre = area.getCentreX();
        g.drawImage(detail_, area.toFloat());
        const auto ruler = juce::Rectangle<int>(area.getX(), area.getBottom(), area.getWidth(), rulerHeight);
        const double pixelsPerSecond = area.getWidth() / view_.length;
        double grid = 3600;
        for (double step : {.01, .02, .05, .1, .2, .5, 1., 2., 5., 10., 15., 30., 60., 120., 300., 600., 1800.}) {
            if (step * pixelsPerSecond >= 80) { grid = step; break; }
        }
        g.setFont(juce::FontOptions(12));
        for (auto tick = static_cast<juce::int64>(std::ceil(std::max(0.0, view_.start) / grid)); ; ++tick) {
            const double time = static_cast<double>(tick) * grid;
            if (time > total() || time > view_.start + view_.length) break;
            const int x = area.getX() + static_cast<int>((time - view_.start) * pixelsPerSecond);
            g.setColour(colours::muted.withAlpha(0.45f));
            g.fillRect(x, ruler.getY(), 1, 5);
            g.setColour(colours::muted);
            g.drawText(tickText(time + 1e-6, grid < 1), x - 40, ruler.getY() + 6, 80, 18, juce::Justification::centred);
        }
        g.setColour(colours::playhead);
        g.fillRect(static_cast<float>(centre) - 1, static_cast<float>(area.getY()), 2.0f, static_cast<float>(area.getHeight() + 5));
    }
    if (total() <= 0) return; // Nothing to navigate.
    const auto stripX = [&](double seconds) { return static_cast<float>(strip.getX() + seconds / total() * strip.getWidth()); };
    if (wave_) {
        if (!fits(overview_, strip)) {
            overview_ = blank(strip);
            drawWave(overview_, {0, total()}, colours::panel, false);
        }
        g.drawImage(overview_, strip.toFloat());
    } else {
        // Usable as a plain progress bar until the analysis is ready, or if there is no sound.
        g.setColour(colours::muted.withAlpha(0.5f));
        g.fillRect(strip.withSizeKeepingCentre(strip.getWidth(), 3));
    }
    g.setColour(colours::panel.withAlpha(playedDim));
    g.fillRect(strip.toFloat().withRight(stripX(position_)));
    if (wave_ && !stripOnly_) {
        const float from = stripX(std::max(0.0, view_.start)), to = stripX(std::min(total(), view_.start + view_.length));
        g.setColour(colours::text.withAlpha(0.16f));
        g.fillRect(from, static_cast<float>(strip.getY()), std::max(3.0f, to - from), static_cast<float>(strip.getHeight()));
    }
    g.setColour(colours::playhead);
    g.fillRect(stripX(position_) - 1, static_cast<float>(strip.getY()), 2.0f, static_cast<float>(strip.getHeight()));
}
void WaveView::requestSeek(double seconds) {
    if (total() <= 0) return;
    const double target = std::clamp(seconds, 0.0, total());
    setPosition(target, false);
    if (onSeek) onSeek(target);
}
void WaveView::seekAt(const juce::MouseEvent& e, bool overview) {
    if (total() <= 0 || (!wave_ && !overview)) return;
    const auto area = overview ? stripArea() : mainArea();
    const double fraction = std::clamp(static_cast<double>(e.x - area.getX()) / area.getWidth(), 0.0, 1.0);
    requestSeek(overview ? fraction * total() : pressView_.start + fraction * pressView_.length);
}
void WaveView::mouseDown(const juce::MouseEvent& e) {
    dragging_ = false;
    pressedOnOverview_ = stripArea().contains(e.getPosition());
    pressPosition_ = position_;
    pressView_ = view_;
    if (pressedOnOverview_) seekAt(e, true);
}
void WaveView::mouseDrag(const juce::MouseEvent& e) {
    if (pressedOnOverview_) { seekAt(e, true); return; }
    if (!wave_) return;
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
    if (!wave_ || stripOnly_) return;
    if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY)) {
        const double delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        requestSeek(position_ - delta * view_.length);
    } else {
        zoom(std::pow(1.5, -wheel.deltaY * 4));
    }
    repaint();
}
} // namespace onda
