#include "LibraryBrowser.hpp"
#include <algorithm>

namespace onda {
LibraryBrowser::LibraryBrowser() {
    for (auto* button : {&up_, &home_, &refresh_, &add_}) {
        addAndMakeVisible(button);
        button->setWantsKeyboardFocus(false);
    }
    for (juce::Component* child : std::initializer_list<juce::Component*>{&list_, &path_, &hint_, &empty_}) addAndMakeVisible(child);
    list_.setRowHeight(48);
    list_.setMultipleSelectionEnabled(false);
    list_.setColour(juce::ListBox::backgroundColourId, colours::panel);
    path_.setFont(juce::FontOptions(12, juce::Font::bold));
    path_.setColour(juce::Label::textColourId, colours::text);
    hint_.setFont(juce::FontOptions(11));
    hint_.setColour(juce::Label::textColourId, colours::muted);
    hint_.setText(u8"Doble clic: abrir carpeta o escuchar", juce::dontSendNotification);
    empty_.setFont(juce::FontOptions(13));
    empty_.setColour(juce::Label::textColourId, colours::muted);
    empty_.setJustificationType(juce::Justification::centred);
    empty_.setInterceptsMouseClicks(false, false);
    up_.onClick = [this] { goUp(); };
    home_.onClick = [this] { goHome(); };
    refresh_.onClick = [this] { refresh(); };
    add_.onClick = [this] { addSelected(); };
    up_.setTooltip("Volver a la carpeta superior");
    home_.setTooltip("Volver al inicio del explorador");
    refresh_.setTooltip("Volver a leer los archivos de esta carpeta");
    add_.setTooltip(u8"Agregar el archivo seleccionado o los audios de una carpeta a la cola");
    add_.setEnabled(false);
    contents_.addChangeListener(this);
    scanThread_.startThread();
    setRoot(musicRoot());
}
LibraryBrowser::~LibraryBrowser() {
    contents_.removeChangeListener(this);
    contents_.clear();
    scanThread_.stopThread(-1);
    list_.setModel(nullptr);
}
void LibraryBrowser::setRoot(const juce::File& root) {
    root_ = root;
    navigate(root);
}
void LibraryBrowser::navigate(const juce::File& folder) {
    if (folder == juce::File()) return;
    list_.deselectAllRows();
    entries_.clear();
    folder_ = folder;
    contents_.setDirectory(folder, true, true);
    list_.updateContent();
    list_.scrollToEnsureRowIsOnscreen(0);
    up_.setEnabled(folder_.getParentDirectory() != folder_);
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const auto displayPath = folder_.isAChildOf(home) ? "~/" + folder_.getRelativePathFrom(home) : folder_.getFullPathName();
    path_.setText(displayPath, juce::dontSendNotification);
    path_.setTooltip(folder_.getFullPathName());
    updateEmptyMessage();
    repaint();
}
void LibraryBrowser::goUp() { if (folder_.getParentDirectory() != folder_) navigate(folder_.getParentDirectory()); }
void LibraryBrowser::goHome() { navigate(root_); }
void LibraryBrowser::refresh() { contents_.refresh(); updateEmptyMessage(); repaint(); }
juce::File LibraryBrowser::fileAt(int row) const {
    return row >= 0 && row < entryCount() ? folder_.getChildFile(entries_[static_cast<std::size_t>(row)].filename) : juce::File();
}
bool LibraryBrowser::contains(const juce::File& file) const {
    return file.getParentDirectory() == folder_ && std::any_of(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.filename == file.getFileName(); });
}
void LibraryBrowser::selectFile(const juce::File& file) {
    for (int row = 0; row < entryCount(); ++row) {
        if (fileAt(row) == file) { list_.selectRow(row); return; }
    }
    list_.deselectAllRows();
}
void LibraryBrowser::activateSelected() {
    const auto file = fileAt(list_.getSelectedRow());
    if (file.isDirectory()) navigate(file);
    else if (file.existsAsFile() && onPlayFile) onPlayFile(file);
}
void LibraryBrowser::addSelected() {
    const auto file = fileAt(list_.getSelectedRow());
    if (file.exists() && onAdd) onAdd(file);
}
void LibraryBrowser::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) { list_.selectRow(row); activateSelected(); }
void LibraryBrowser::returnKeyPressed(int row) { list_.selectRow(row); activateSelected(); }
void LibraryBrowser::selectedRowsChanged(int row) { add_.setEnabled(row >= 0 && row < entryCount()); }
juce::String LibraryBrowser::getNameForRow(int row) { return fileAt(row).getFileName(); }
juce::String LibraryBrowser::getTooltipForRow(int row) { return fileAt(row).getFullPathName(); }
void LibraryBrowser::changeListenerCallback(juce::ChangeBroadcaster*) {
    const auto selected = fileAt(list_.getSelectedRow());
    entries_.clear();
    for (int row = 0; row < contents_.getNumFiles(); ++row) {
        juce::DirectoryContentsList::FileInfo info;
        if (contents_.getFileInfo(row, info)) entries_.push_back(std::move(info));
    }
    std::sort(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) {
        if (a.isDirectory != b.isDirectory) return a.isDirectory;
        return a.filename.compareNatural(b.filename) < 0;
    });
    list_.updateContent();
    selectFile(selected);
    updateEmptyMessage();
    repaint();
}
juce::String LibraryBrowser::emptyMessage() const {
    if (!folder_.isDirectory()) return u8"No existe esta carpeta.\nCreala o volvé a neobox.";
    if (!folder_.hasReadAccess()) return u8"No se puede leer esta carpeta.";
    if (loading()) return u8"Leyendo carpeta…";
    return u8"No hay archivos de audio\nen esta carpeta.";
}
void LibraryBrowser::updateEmptyMessage() {
    empty_.setText(emptyMessage(), juce::dontSendNotification);
    empty_.setVisible(entries_.empty());
}
void LibraryBrowser::resized() {
    const int width = getWidth(), height = getHeight();
    up_.setBounds(0, 0, 56, 28);
    home_.setBounds(62, 0, 80, 28);
    refresh_.setBounds(width - 100, 0, 100, 28);
    path_.setBounds(0, 39, width, 25);
    list_.setBounds(0, 76, width, std::max(0, height - 144));
    empty_.setBounds(list_.getBounds().reduced(14));
    hint_.setBounds(0, height - 62, width, 20);
    add_.setBounds(0, height - 32, width, 32);
}
void LibraryBrowser::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) {
    if (row < 0 || row >= entryCount()) return;
    const auto& entry = entries_[static_cast<std::size_t>(row)];
    if (selected) {
        g.setColour(juce::Colour(0xff21394a));
        g.fillRoundedRectangle(0, 2, static_cast<float>(width), static_cast<float>(height - 4), 6);
    }
    if (entry.isDirectory) {
        g.setColour(colours::blue);
        g.fillRoundedRectangle(9, 16, 24, 18, 3);
        g.fillRoundedRectangle(9, 12, 13, 9, 2);
    } else {
        g.setColour(colours::green);
        for (int i = 0; i < 5; ++i) {
            const float bar = static_cast<float>(8 + (2 - std::abs(i - 2)) * 6);
            g.fillRoundedRectangle(10.0f + i * 4.0f, 25 - bar / 2, 2.0f, bar, 1);
        }
    }
    g.setColour(colours::text);
    g.setFont(juce::FontOptions(13, entry.isDirectory ? juce::Font::bold : juce::Font::plain));
    g.drawText(entry.filename, 43, 5, width - 50, 22, juce::Justification::centredLeft, true);
    g.setColour(colours::muted);
    g.setFont(juce::FontOptions(11));
    const auto detail = entry.isDirectory ? juce::String("Carpeta") : fileAt(row).getFileExtension().substring(1).toUpperCase() + juce::String(u8" · ") + juce::File::descriptionOfSizeInBytes(entry.fileSize);
    g.drawText(detail, 43, 27, width - 50, 16, juce::Justification::centredLeft, true);
}
}
