#pragma once
#include "AudioFiles.hpp"
#include "IconButton.hpp"
#include "WaveView.hpp"

namespace onda {
class LibraryBrowser final : public juce::Component, private juce::ListBoxModel,
                             private juce::ChangeListener {
public:
    LibraryBrowser();
    ~LibraryBrowser() override;
    void resized() override;
    void setRoot(const juce::File& root);
    void navigate(const juce::File& folder);
    void goUp();
    void goHome();
    void refresh();
    void selectFile(const juce::File& file);
    void activateSelected();
    void addSelected();
    const juce::File& currentFolder() const { return folder_; }
    bool contains(const juce::File& file) const;
    bool loading() const { return contents_.isStillLoading(); }
    int entryCount() const { return static_cast<int>(entries_.size()); }
    juce::String emptyMessage() const;
    std::function<void(const juce::File&)> onPlayFile, onAdd;
private:
    // The list reads metadata on a background thread; navigation never scans recursively.
    juce::TimeSliceThread scanThread_{"Onda file browser"};
    juce::WildcardFileFilter filter_{mediaFilePatterns, "*", "Audio y video"};
    juce::DirectoryContentsList contents_{&filter_, scanThread_};
    juce::ListBox list_{"Archivos", this};
    IconButton up_{"Subir a la carpeta superior", Icon::up}, home_{"Volver al inicio del explorador", Icon::home};
    IconButton refresh_{"Volver a leer la carpeta", Icon::refresh};
    juce::Label path_, empty_;
    juce::File root_, folder_;
    std::vector<juce::DirectoryContentsList::FileInfo> entries_;
    int getNumRows() override { return entryCount(); }
    juce::String getNameForRow(int row) override;
    juce::String getTooltipForRow(int row) override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked(int, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override;
    void returnKeyPressed(int) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    juce::File fileAt(int row) const;
    void updateEmptyMessage();
};
}
