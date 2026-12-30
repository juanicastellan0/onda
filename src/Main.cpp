#include "Player.hpp"
#include <iostream>
#if ONDA_GUI_TESTS
#include "../tests/WaveViewTests.hpp"
#endif

namespace onda {
class Window final : public juce::DocumentWindow {
public:
    Window() : DocumentWindow("Onda", colours::bg, allButtons) {
        setUsingNativeTitleBar(true);
        setContentOwned(new Player, true);
        setResizable(true, true);
        setResizeLimits(1040, 660, 3000, 2000);
        centreWithSize(1160, 760);
        setVisible(true);
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    Player& player() { return *static_cast<Player*>(getContentComponent()); }
};
class Application final : public juce::JUCEApplication, private juce::Timer {
public:
    const juce::String getApplicationName() override { return "Onda"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override {
        const auto args = getCommandLineParameters();
        return args.startsWith("--waveform-tests ") || args.startsWith("--browser-smoke-test ") || args.startsWith("--smoke-test ");
    }
    void initialise(const juce::String& commandLine) override {
        const auto args = juce::StringArray::fromTokens(commandLine, true);
        if (args.contains("--help")) {
            std::cout << "Onda — reproductor local\nUso: onda [archivo de audio ...]\n";
            quit(); return;
        }
#if ONDA_GUI_TESTS
        if (args.size() == 2 && args[0] == "--waveform-tests") {
            const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(args[1].unquoted());
            setApplicationReturnValue(runWaveViewTests(folder) ? 0 : 1);
            quit(); return;
        }
#endif
        try { window_ = std::make_unique<Window>(); }
        catch (const std::exception& e) { std::cerr << e.what() << std::endl; setApplicationReturnValue(1); quit(); return; }
        if (args.size() == 3 && (args[0] == "--smoke-test" || args[0] == "--browser-smoke-test")) {
            browserSmoke_ = args[0] == "--browser-smoke-test";
            smokeFile_ = juce::File(args[1].unquoted());
            screenshot_ = juce::File(args[2].unquoted());
            smokePassed_ = browserSmoke_ ? window_->player().runBrowserSmokeStep(0, smokeFile_, screenshot_)
                                       : window_->player().runSmokeStep(0, smokeFile_, screenshot_);
            startTimer(browserSmoke_ ? 1000 : 1800);
        } else window_->player().openArguments(commandLine);
    }
    void anotherInstanceStarted(const juce::String& args) override {
        if (window_) { window_->toFront(true); window_->player().openArguments(args); }
    }
    void shutdown() override { stopTimer(); window_.reset(); }
    void systemRequestedQuit() override { quit(); }
private:
    std::unique_ptr<Window> window_;
    juce::File smokeFile_, screenshot_;
    int smokeStep_{};
    bool browserSmoke_{}, smokePassed_{true};
    void timerCallback() override {
        if (browserSmoke_) {
            const bool passed = window_->player().runBrowserSmokeStep(++smokeStep_, smokeFile_, screenshot_);
            smokePassed_ = smokePassed_ && passed;
            std::cout << "Browser step " << smokeStep_ << ": " << (passed ? "PASS" : "FAIL") << std::endl;
            if (smokeStep_ >= 6) {
                std::cout << "GUI browser: " << (smokePassed_ ? "PASS" : "FAIL") << std::endl;
                setApplicationReturnValue(smokePassed_ ? 0 : 1);
                stopTimer(); quit();
            }
            return;
        }
        if (++smokeStep_ <= 2) window_->player().runSmokeStep(smokeStep_, smokeFile_, screenshot_);
        else {
            setApplicationReturnValue(window_->player().runSmokeStep(3, smokeFile_, screenshot_) ? 0 : 1);
            stopTimer(); quit();
        }
    }
};
}
START_JUCE_APPLICATION(onda::Application)
