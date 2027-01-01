#include "WaveViewTests.hpp"
#include "WaveView.hpp"
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
bool isWaveColour(juce::Colour colour) {
    return colour.getGreen() > 80 && colour.getGreen() > colour.getRed() * 1.2 && colour.getBlue() > colour.getRed();
}
int wavePixels(const juce::Image& image, juce::Rectangle<int> bounds) {
    int count = 0;
    for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
        for (int x = bounds.getX(); x < bounds.getRight(); ++x)
            if (isWaveColour(image.getPixelAt(x, y))) ++count;
    return count;
}
double transientX(const juce::Image& image) {
    double sum = 0;
    int count = 0;
    for (int x = 0; x < image.getWidth(); ++x) {
        if (isWaveColour(image.getPixelAt(x, 40))) { sum += x; ++count; }
    }
    check(count > 0, "the high transient must be visible");
    return sum / count;
}
juce::MouseEvent mouse(onda::WaveView& view, juce::Point<float> point, juce::Point<float> origin,
                       juce::ModifierKeys modifiers = {}, bool dragged = false) {
    return {juce::Desktop::getInstance().getMainMouseSource(), point, modifiers,
        1, 0, 0, 0, 0, &view, &view, juce::Time::getCurrentTime(), origin,
        juce::Time::getCurrentTime(), 1, dragged};
}
void save(const juce::File& path, const juce::Image& image) {
    juce::MemoryOutputStream bytes;
    check(juce::PNGImageFormat().writeImageToStream(image, bytes), "PNG encoding");
    check(path.replaceWithData(bytes.getData(), bytes.getDataSize()), "PNG output");
}
}
bool runWaveViewTests(const juce::File& screenshots) {
    try {
        screenshots.createDirectory();
        auto wave = std::make_shared<onda::Waveform>();
        wave->frames = onda::Waveform::rate * 12;
        for (int i = 0; i < 6000; ++i) {
            const double t = i / 500.0;
            const float peak = std::abs(t - 6) < .01 ? .95f : static_cast<float>(.12 + .4 * std::pow(std::sin(2 * std::numbers::pi * t * .6), 2));
            wave->points.push_back({peak, .5f, .1f, .02f});
        }
        wave->buildLevels();
        onda::WaveView view;
        view.setSize(800, 340);
        view.setPosition(0, false);
        view.setWave(wave);
        auto snapshot = [&] { return view.createComponentSnapshot(view.getLocalBounds()); };
        const auto amber = juce::Colour(0xffffc577);
        for (double position : {0., .1, 5., 7., 11.9, 12.}) {
            view.setPosition(position, true);
            const auto range = view.visibleRange();
            check(std::abs(range.start + range.length / 2 - position) < 1e-9, "time must stay at the centre");
            const auto image = snapshot();
            for (int y : {2, 40, 100, 200, 245}) check(image.getPixelAt(400, y) == amber, "yellow marker moved away from centre");
        }
        view.setPosition(0, false);
        auto start = snapshot();
        check(wavePixels(start, {12, 35, 386, 210}) == 0, "audio must not repeat before time zero");
        check(wavePixels(start, {402, 35, 386, 210}) > 100, "future audio must be visible after time zero");
        save(screenshots.getChildFile("start.png"), start);
        view.setPosition(5, true);
        auto before = snapshot();
        save(screenshots.getChildFile("moving-5.png"), before);
        view.setPosition(7, true);
        auto after = snapshot();
        save(screenshots.getChildFile("moving-7.png"), after);
        check(std::abs((transientX(after) - transientX(before)) + 200) < 4, "the same transient must move left behind the fixed marker");
        // The bands of this wave weigh .5, .1 x 1.6 and .02 x 4: every line is that one average.
        const auto average = [](auto channel) { return (.5f * (onda::colours::bass.*channel)() + .16f * (onda::colours::middle.*channel)() + .08f * (onda::colours::treble.*channel)()) / .74f; };
        const auto mixed = juce::Colour::fromFloatRGBA(average(&juce::Colour::getFloatRed), average(&juce::Colour::getFloatGreen), average(&juce::Colour::getFloatBlue), 1.0f);
        const auto near = [](juce::Colour a, juce::Colour b) { return std::abs(a.getRed() - b.getRed()) <= 1 && std::abs(a.getGreen() - b.getGreen()) <= 1 && std::abs(a.getBlue() - b.getBlue()) <= 1; };
        for (int x : {410, 500, 650, 780}) {
            int painted = 0;
            for (int y = 0; y < 230; ++y) {
                const auto pixel = after.getPixelAt(x, y);
                if (pixel == onda::colours::bg) continue;
                check(near(pixel, mixed), "every line must have a single, averaged colour");
                ++painted;
            }
            check(painted > 10, "the line must be visible");
        }
        for (int x = 0; x < 398; ++x) for (int y = 0; y < 230; ++y) check(!near(after.getPixelAt(x, y), mixed), "played audio must be dimmed");
        view.setPosition(12, false);
        auto end = snapshot();
        check(wavePixels(end, {402, 35, 386, 210}) == 0, "audio must not repeat after the file ends");
        save(screenshots.getChildFile("end.png"), end);
        view.setPosition(6, false);
        for (int i = 0; i < 20; ++i) view.zoom(.5);
        check(view.visibleRange().length == .1, "minimum visible range must be 100 milliseconds");
        check(std::abs(view.visibleRange().start + .05 - 6) < 1e-9, "deep zoom must preserve centred time");
        save(screenshots.getChildFile("detail.png"), snapshot());
        const auto hidpi = view.createComponentSnapshot(view.getLocalBounds(), true, 2);
        check(hidpi.getWidth() == 1600 && hidpi.getPixelAt(800, 120) == amber, "HiDPI marker and native pixel rendering");
        save(screenshots.getChildFile("detail-2x.png"), hidpi);
        view.fit();
        check(view.visibleRange().start <= 0 && view.visibleRange().start + view.visibleRange().length >= 12, "fit must show the entire track with a centred marker");

        // Real mouse gestures must seek to stable times while the view recentres.
        view.setPosition(4, false);
        view.setWave(wave); // restore the default eight-second window
        double requested = -1;
        view.onSeek = [&](double seconds) { requested = seconds; };
        auto click = mouse(view, {600, 140}, {600, 140});
        view.mouseDown(click); view.mouseUp(click);
        check(std::abs(requested - 6) < 1e-9, "click-to-seek mapping");
        view.setPosition(4, false);
        auto press = mouse(view, {400, 140}, {400, 140});
        view.mouseDown(press);
        auto drag = mouse(view, {500, 140}, {400, 140}, {}, true);
        view.mouseDrag(drag); view.mouseUp(drag);
        check(std::abs(requested - 3) < 1e-9, "dragging the wave right must rewind by one second");
        auto overview = mouse(view, {200, 316}, {200, 316});
        view.mouseDown(overview);
        check(std::abs(requested - 3) < 1e-9, "overview absolute seek");
        auto overviewDrag = mouse(view, {600, 316}, {200, 316}, {}, true);
        view.mouseDrag(overviewDrag); view.mouseUp(overviewDrag);
        check(std::abs(requested - 9) < 1e-9, "overview dragging must not drift when the waveform recentres");
        view.setPosition(6, false);
        juce::MouseWheelDetails wheel{};
        wheel.deltaY = .25f;
        auto shifted = mouse(view, {400, 140}, {400, 140}, juce::ModifierKeys::shiftModifier);
        view.mouseWheelMove(shifted, wheel);
        check(std::abs(requested - 4) < 1e-9, "Shift-wheel must scrub under the fixed marker");
        const double length = view.visibleRange().length;
        auto normal = mouse(view, {400, 140}, {400, 140});
        view.mouseWheelMove(normal, wheel);
        check(view.visibleRange().length < length && std::abs(view.visibleRange().start + view.visibleRange().length / 2 - requested) < 1e-9,
            "mouse-wheel zoom must keep the current time centred");
        view.setSize(1160, 600);
        view.setPosition(0, false);
        view.setWave(wave);
        constexpr int frames = 40;
        juce::Image screen(juce::Image::RGB, 2320, 1200, true, juce::SoftwareImageType());
        const auto started = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < frames; ++i) { view.setPosition(3 + i * .017, true); juce::Graphics g(screen); g.addTransform(juce::AffineTransform::scale(2)); view.paintEntireComponent(g, false); }
        std::cout << "Full-width frame at 2x: " << (juce::Time::getMillisecondCounterHiRes() - started) / frames << " ms" << std::endl;
        std::cout << "PASS fixed marker, moving waveform, start/end padding, detail, HiDPI, click/drag/overview seeking, zoom" << std::endl;
        return true;
    } catch (const std::exception& error) {
        std::cerr << "FAIL waveform GUI: " << error.what() << std::endl;
        return false;
    }
}
