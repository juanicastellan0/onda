#pragma once
#include "Audio.hpp"
#include "IconButton.hpp"
#include "IdleInhibitor.hpp"
#include "LibraryBrowser.hpp"
#include "PlayOrder.hpp"
#include "VideoView.hpp"
#include "WaveView.hpp"
#include <mutex>
#include <thread>

namespace onda {
class Look final : public juce::LookAndFeel_V4 {
public:
    // One line, shortened with an ellipsis: device names can be long.
    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::Font(juce::FontOptions(13)); }
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(box.getLocalBounds().withSizeKeepingCentre(box.getWidth(), 18).withTrimmedRight(26).withTrimmedLeft(4));
        label.setFont(getComboBoxFont(box));
        label.setMinimumHorizontalScale(1);
    }
};
// Short message over the waveform; it never takes clicks and hides itself.
class Notice final : public juce::Component, private juce::Timer {
public:
    Notice() { setInterceptsMouseClicks(false, false); setVisible(false); }
    void show(const juce::String& text, bool error);
    void paint(juce::Graphics&) override;
private:
    juce::String text_;
    bool error_{};
    void timerCallback() override { stopTimer(); setVisible(false); }
};
// Solid background for controls that sit on top of a full-screen film.
class Backdrop final : public juce::Component {
public:
    Backdrop() { setOpaque(true); }
    void paint(juce::Graphics& g) override { g.fillAll(colours::bg); }
};
class Player final : public juce::Component, public juce::FileDragAndDropTarget,
                     private juce::Timer, private juce::ListBoxModel {
public:
    Player();
    ~Player() override;
    void openPaths(const juce::StringArray& paths);
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    void mouseMove(const juce::MouseEvent&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& paths, int, int) override;
    // Integration harness uses the actual GUI controls and captures their result.
    bool runSmokeStep(int step, const juce::File& fixture, const juce::File& screenshot);
    bool runBrowserSmokeStep(int step, const juce::File& root, const juce::File& screenshot);
    bool runFilmSmokeStep(int step, const juce::File& film, const juce::File& screenshot);
private:
    enum class Panel { none, library, queue };
    struct WaveResult {
        std::mutex mutex;
        std::shared_ptr<Waveform> wave;
        juce::String error;
        bool ready{};
    };
    Look look_;
    Audio audio_;
    VideoView video_{audio_.video()};
    WaveView wave_;
    LibraryBrowser browser_;
    IconButton libraryButton_{"Biblioteca", Icon::folder}, queueButton_{"Cola", Icon::queue};
    IconButton open_{"Abrir archivos", Icon::add}, folder_{"Agregar carpeta a la cola", Icon::folder}, clear_{"Vaciar cola", Icon::none};
    IconButton zoomOut_{"Alejar", Icon::zoomOut}, zoomReset_{"Volver a 8 segundos", Icon::none}, zoomIn_{"Acercar", Icon::zoomIn};
    IconButton shuffle_{"Aleatorio", Icon::shuffle}, previous_{"Anterior", Icon::previous, 22}, play_{"Reproducir", Icon::play, 28};
    IconButton next_{"Siguiente", Icon::next, 22}, repeat_{"Repetir: no", Icon::repeat};
    IconButton tracks_{u8"Audio y subtítulos", Icon::tracks}, view_{"Ver la onda", Icon::wave}, fullscreen_{"Pantalla completa", Icon::fullscreen};
    Backdrop bar_;
    juce::ComboBox output_;
    juce::Slider volume_;
    juce::Label title_, artist_, position_, remaining_, volumeText_, queueTitle_;
    Notice notice_;
    juce::ListBox queueList_{u8"Cola de reproducción", this};
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::TooltipWindow tooltips_{this, 650};
    std::vector<juce::File> queue_;
    std::vector<Output> outputs_;
    std::shared_ptr<WaveResult> result_;
    std::jthread worker_;
    juce::File configFile_, lastFolder_;
    // The chosen output stays the preference while it is unplugged.
    std::string preferredOutput_;
    juce::String artistName_;
    PlayOrder order_;
    Panel panel_{Panel::library};
    int current_{-1}, repeatMode_{};
    bool shuffleEnabled_{}, atEnd_{};
    // A film shows its picture, or its waveform on request. In full screen the controls cover
    // the picture and leave when the mouse rests.
    bool film_{}, preferWave_{}, fullscreenOn_{}, controlsShown_{true}, followWindow_{true}, hasTracks_{};
    int ticks_{};
    juce::uint32 lastActivity_{}, refreshAt_{};
    juce::Point<int> lastMouse_;
    IdleInhibitor idle_;
    bool showingFilm() const { return film_ && !preferWave_; }
    bool theatre() const { return fullscreenOn_ && showingFilm(); }
    void toggleFullscreen();
    void preferWave(bool wave);
    void showControls();
    void updateFilm();
    void layoutFilmBar();
    void showTracksMenu();
    void setSubtitles(int index);
    void changeVolume(double delta);
    void timerCallback() override;
    int getNumRows() override { return static_cast<int>(queue_.size()); }
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void deleteKeyPressed(int row) override;
    void choose(bool folder);
    void addFiles(const juce::StringArray& paths, bool replace, bool autoplay);
    void load(int index, bool autoplay);
    void startWave(const juce::File& file);
    void stopWave();
    void clearQueue();
    void seekTo(double seconds);
    void togglePlay();
    void advance(int direction, bool ended = false);
    void refreshOutputs();
    void updateQueue();
    void showPanel(Panel panel);
    void showRepeatMode();
    void showArtist();
    void layoutTime();
    bool wide() const { return getWidth() >= 900; }
    int barHeight() const { return showingFilm() ? 60 : wide() ? 96 : 80; }
    bool layoutIsSound() const;
    void saveSettings();
    void restoreSettings();
    void notify(const juce::String& text, bool error = false) { notice_.show(text, error); }
};
} // namespace onda
