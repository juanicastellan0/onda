#pragma once
#include "Audio.hpp"
#include "LibraryBrowser.hpp"
#include "WaveView.hpp"
#include <mutex>
#include <random>
#include <thread>

namespace onda {
class Player final : public juce::Component, public juce::FileDragAndDropTarget,
                     private juce::Timer, private juce::ListBoxModel {
public:
    Player();
    ~Player() override;
    void openArguments(const juce::String& arguments);
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& paths, int, int) override;
    // Integration harness uses the actual GUI controls and captures their result.
    bool runSmokeStep(int step, const juce::File& fixture, const juce::File& screenshot);
    bool runBrowserSmokeStep(int step, const juce::File& root, const juce::File& screenshot);
private:
    struct WaveResult {
        std::mutex mutex;
        std::shared_ptr<Waveform> wave;
        juce::String error;
        bool ready{};
    };
    juce::LookAndFeel_V4 look_;
    Audio audio_;
    WaveView wave_;
    LibraryBrowser browser_;
    juce::TextButton browseTab_{"Explorar"}, queueTab_{"Cola"};
    juce::TextButton open_{"Abrir archivos"}, folder_{"Agregar carpeta"}, clear_{"Vaciar"};
    juce::TextButton previous_{"|<"}, play_{"Reproducir"}, next_{">|"};
    juce::TextButton shuffle_{"Aleatorio"}, repeat_{"Repetir: no"};
    juce::TextButton zoomIn_{"+"}, zoomOut_{"-"}, fit_{"Completa"};
    juce::ComboBox output_;
    juce::Slider volume_;
    juce::Label title_, artist_, position_, status_, queueTitle_, outputLabel_;
    juce::ListBox queueList_{u8"Cola de reproducción", this};
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::TooltipWindow tooltips_{this, 650};
    std::vector<juce::File> queue_;
    std::vector<Output> outputs_;
    std::shared_ptr<WaveResult> result_;
    std::jthread worker_;
    juce::File configFile_, lastFolder_;
    int current_{-1}, repeatMode_{};
    bool shuffleEnabled_{}, atEnd_{}, queueVisible_{};
    std::mt19937 random_{std::random_device{}()};
    void timerCallback() override;
    int getNumRows() override { return static_cast<int>(queue_.size()); }
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void deleteKeyPressed(int row) override;
    void choose(bool folder);
    void addFiles(const juce::StringArray& paths, bool replace, bool autoplay);
    void load(int index, bool autoplay);
    void startWave(const juce::File& file);
    void togglePlay();
    void advance(int direction, bool ended = false);
    void refreshOutputs();
    void updateQueue();
    void showQueue(bool visible);
    void saveSettings();
    void restoreSettings();
    void setStatus(const juce::String& text, bool error = false);
};
} // namespace onda
