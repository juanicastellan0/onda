#include "Player.hpp"
#include "SingleInstance.hpp"
#include <iostream>
#if ONDA_GUI_TESTS
#include "../tests/WaveViewTests.hpp"
#endif

namespace onda {
// Resolved by the launched process: the running window may have another working directory.
static juce::StringArray filePaths(const juce::StringArray& arguments) {
    juce::StringArray paths;
    for (const auto& arg : arguments) {
        if (arg.startsWith("file://")) paths.add(juce::URL(arg).getLocalFile().getFullPathName());
        else if (arg.isNotEmpty() && !arg.startsWith("--")) paths.add(juce::File::getCurrentWorkingDirectory().getChildFile(arg).getFullPathName());
    }
    return paths;
}
class Window final : public juce::DocumentWindow {
public:
    Window() : DocumentWindow("Onda", colours::bg, allButtons) {
        setUsingNativeTitleBar(true);
        setContentOwned(new Player, true);
        setResizable(true, true);
        setResizeLimits(720, 420, 8000, 5000);
        centreWithSize(1160, 760);
        setVisible(true);
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    // The desktop gives focus to the window; without this, keys do nothing until the first click.
    void focusGained(FocusChangeType) override { if (auto* content = getContentComponent()) content->grabKeyboardFocus(); }
    Player& player() { return *static_cast<Player*>(getContentComponent()); }
};
class Application final : public juce::JUCEApplication, private juce::Timer {
public:
    const juce::String getApplicationName() override { return "Onda"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    // JUCE would quit the second process and lose its files; SingleInstance delivers them.
    bool moreThanOneInstanceAllowed() override { return true; }
    void initialise(const juce::String&) override {
        const auto args = getCommandLineParameterArray();
        if (args.contains("--help")) {
            std::cout << "Onda — reproductor local\nUso: onda [archivo de audio o video ...]\n";
            quit(); return;
        }
#if ONDA_GUI_TESTS
        if (args.size() == 2 && args[0] == "--waveform-tests") {
            const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(args[1]);
            setApplicationReturnValue(runWaveViewTests(folder) ? 0 : 1);
            quit(); return;
        }
#endif
        const bool smokeTest = args.size() == 3 && (args[0] == "--smoke-test" || args[0] == "--browser-smoke-test" || args[0] == "--film-smoke-test");
        const auto paths = filePaths(args);
        if (!smokeTest && !claimInstance(paths)) { quit(); return; }
        try { window_ = std::make_unique<Window>(); }
        catch (const std::exception& e) { std::cerr << e.what() << std::endl; setApplicationReturnValue(1); quit(); return; }
        if (smokeTest) {
            browserSmoke_ = args[0] != "--smoke-test";
            filmSmoke_ = args[0] == "--film-smoke-test";
            smokeFile_ = juce::File(args[1]);
            screenshot_ = juce::File(args[2]);
            smokePassed_ = filmSmoke_ ? window_->player().runFilmSmokeStep(0, smokeFile_, screenshot_)
                : browserSmoke_ ? window_->player().runBrowserSmokeStep(0, smokeFile_, screenshot_)
                                       : window_->player().runSmokeStep(0, smokeFile_, screenshot_);
            startTimer(browserSmoke_ ? 1000 : 1800);
        } else window_->player().openPaths(paths);
    }
    void shutdown() override { stopTimer(); instance_.reset(); window_.reset(); }
    void systemRequestedQuit() override { quit(); }
private:
    std::unique_ptr<Window> window_;
    std::unique_ptr<SingleInstance> instance_;
    juce::File smokeFile_, screenshot_;
    int smokeStep_{};
    bool browserSmoke_{}, filmSmoke_{}, smokePassed_{true};
    // False when another window took the files, or when it could not be reached.
    bool claimInstance(const juce::StringArray& paths) {
        SingleInstance::Paths files;
        for (const auto& path : paths) files.push_back(path.toStdString());
        instance_ = std::make_unique<SingleInstance>(SingleInstance::defaultDirectory());
        const auto role = instance_->claim(files, [](SingleInstance::Paths received) {
            juce::StringArray incoming;
            for (const auto& path : received) incoming.add(juce::String::fromUTF8(path.c_str()));
            juce::MessageManager::callAsync([incoming] {
                if (auto* app = dynamic_cast<Application*>(juce::JUCEApplicationBase::getInstance())) app->openFromAnotherLaunch(incoming);
            });
        });
        if (role == SingleInstance::Role::unresponsive) {
            std::cerr << "Onda ya está abierta, pero no responde.\n";
            setApplicationReturnValue(1);
        }
        return role == SingleInstance::Role::primary;
    }
    void openFromAnotherLaunch(const juce::StringArray& paths) {
        if (!window_) return;
        if (window_->isMinimised()) window_->setMinimised(false);
        window_->toFront(true);
        window_->player().openPaths(paths);
    }
    void timerCallback() override {
        if (browserSmoke_) {
            ++smokeStep_;
            const bool passed = filmSmoke_ ? window_->player().runFilmSmokeStep(smokeStep_, smokeFile_, screenshot_)
                                           : window_->player().runBrowserSmokeStep(smokeStep_, smokeFile_, screenshot_);
            smokePassed_ = smokePassed_ && passed;
            std::cout << (filmSmoke_ ? "Film step " : "Browser step ") << smokeStep_ << ": " << (passed ? "PASS" : "FAIL") << std::endl;
            if (smokeStep_ >= (filmSmoke_ ? 4 : 6)) {
                std::cout << (filmSmoke_ ? "GUI film: " : "GUI browser: ") << (smokePassed_ ? "PASS" : "FAIL") << std::endl;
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
