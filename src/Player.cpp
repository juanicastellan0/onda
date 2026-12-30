#include "Player.hpp"
#include <algorithm>
#include <iostream>

namespace onda {
namespace {
const auto& extensions = audioFilePatterns;
void labelStyle(juce::Label& label, float size, juce::Colour colour, bool bold = false) {
    label.setFont(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
    label.setColour(juce::Label::textColourId, colour);
}
constexpr int headerHeight = 64, panelWidth = 288, queueActionWidth = 40;
constexpr std::uintmax_t cacheLimit = 512u * 1024 * 1024; // About 18 hours of music.
juce::File xdgFolder(const char* variable, const juce::String& fallback) {
    const auto value = juce::SystemStats::getEnvironmentVariable(variable, {});
    return value.isNotEmpty() ? juce::File(value) : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(fallback);
}
}
void Notice::show(const juce::String& text, bool error) {
    text_ = text;
    error_ = error;
    setVisible(true);
    toFront(false);
    repaint();
    startTimer(error ? 6000 : 2500);
}
void Notice::paint(juce::Graphics& g) {
    const juce::Font font(juce::FontOptions(14));
    const float width = std::min(static_cast<float>(getWidth()), juce::GlyphArrangement::getStringWidth(font, text_) + 32);
    const auto box = getLocalBounds().toFloat().withSizeKeepingCentre(width, static_cast<float>(getHeight()));
    g.setColour(colours::raised);
    g.fillRoundedRectangle(box, 8);
    g.setColour(error_ ? juce::Colour(0xffffb17e) : colours::text);
    g.setFont(font);
    g.drawText(text_, box.reduced(12, 0), juce::Justification::centred, true);
}
Player::Player() {
    look_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff1d2c3e));
    look_.setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    look_.setColour(juce::ComboBox::textColourId, colours::text);
    look_.setColour(juce::PopupMenu::backgroundColourId, colours::panel);
    look_.setColour(juce::PopupMenu::textColourId, colours::text);
    look_.setColour(juce::ListBox::backgroundColourId, colours::panel);
    look_.setColour(juce::Slider::thumbColourId, colours::green);
    look_.setColour(juce::Slider::trackColourId, colours::green);
    look_.setColour(juce::Slider::backgroundColourId, colours::line);
    setLookAndFeel(&look_);
    setWantsKeyboardFocus(true);
    for (auto* button : {&libraryButton_, &queueButton_, &open_, &folder_, &clear_, &zoomOut_, &zoomReset_, &zoomIn_, &shuffle_, &previous_, &play_, &next_, &repeat_}) addAndMakeVisible(button);
    for (auto* label : {&title_, &artist_, &position_, &remaining_, &volumeText_, &queueTitle_}) {
        addAndMakeVisible(label);
        label->setBorderSize({0, 0, 0, 0});
        label->setMinimumHorizontalScale(1);
    }
    for (juce::Component* c : std::initializer_list<juce::Component*>{&wave_, &output_, &volume_, &queueList_, &browser_}) addAndMakeVisible(c);
    addChildComponent(notice_);
    libraryButton_.setFillWhenOn(true);
    queueButton_.setFillWhenOn(true);
    libraryButton_.onClick = [this] { showPanel(panel_ == Panel::library ? Panel::none : Panel::library); saveSettings(); };
    queueButton_.onClick = [this] { showPanel(panel_ == Panel::queue ? Panel::none : Panel::queue); saveSettings(); };
    browser_.onPlayFile = [this](const juce::File& file) {
        const auto existing = std::find(queue_.begin(), queue_.end(), file);
        if (existing != queue_.end()) load(static_cast<int>(std::distance(queue_.begin(), existing)), true);
        else addFiles({file.getFullPathName()}, false, true);
    };
    browser_.onAdd = [this](const juce::File& file) { addFiles({file.getFullPathName()}, false, false); };
    labelStyle(title_, 17, colours::text, true);
    labelStyle(artist_, 13, colours::muted);
    labelStyle(position_, 32, colours::text, true);
    labelStyle(remaining_, 14, colours::muted);
    labelStyle(volumeText_, 13, colours::muted);
    labelStyle(queueTitle_, 14, colours::text, true);
    title_.setText("Onda", juce::dontSendNotification);
    position_.setText("0:00", juce::dontSendNotification);
    queueTitle_.setText("Cola", juce::dontSendNotification);
    title_.setJustificationType(juce::Justification::centred);
    artist_.setJustificationType(juce::Justification::centred);
    volumeText_.setJustificationType(juce::Justification::centredRight);
    queueList_.setRowHeight(54);
    queueList_.setMultipleSelectionEnabled(false);
    queueList_.setColour(juce::ListBox::outlineColourId, colours::line);
    queueList_.setOutlineThickness(0);
    open_.onClick = [this] { choose(false); };
    folder_.onClick = [this] { choose(true); };
    clear_.setLabel("Vaciar");
    clear_.onClick = [this] { clearQueue(); };
    previous_.onClick = [this] { advance(-1); };
    next_.onClick = [this] { advance(1); };
    play_.onClick = [this] { togglePlay(); };
    play_.setPrimary(true);
    for (auto* button : {&previous_, &next_}) button->setInk(colours::text);
    shuffle_.setClickingTogglesState(true);
    shuffle_.onClick = [this] { shuffleEnabled_ = shuffle_.getToggleState(); order_.reset(current_); saveSettings(); };
    repeat_.onClick = [this] {
        repeatMode_ = (repeatMode_ + 1) % 3;
        showRepeatMode();
        saveSettings();
    };
    zoomIn_.onClick = [this] { wave_.zoom(1 / 1.7); };
    zoomOut_.onClick = [this] { wave_.zoom(1.7); };
    zoomReset_.onClick = [this] { if (wave_.visibleRange().length > 0) wave_.zoom(8 / wave_.visibleRange().length); };
    zoomReset_.setInk(colours::text);
    wave_.onSeek = [this](double seconds) { seekTo(seconds); };
    volume_.setSliderStyle(juce::Slider::LinearHorizontal);
    volume_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    volume_.setTitle("Volumen");
    volume_.setRange(0, 100, 1);
    volume_.setValue(70, juce::dontSendNotification);
    volume_.onValueChange = [this] {
        audio_.setVolume(volume_.getValue() / 100);
        volumeText_.setText(juce::String(juce::roundToInt(volume_.getValue())) + "%", juce::dontSendNotification);
    };
    volume_.onDragEnd = [this] { saveSettings(); };
    output_.onChange = [this] {
        const int selected = output_.getSelectedId() - 2;
        const auto id = selected >= 0 && selected < static_cast<int>(outputs_.size()) ? outputs_[static_cast<std::size_t>(selected)].id : "";
        if (audio_.setOutput(id)) {
            preferredOutput_ = id;
            notify("Salida: " + output_.getText());
            saveSettings();
        } else notify("No se pudo abrir esa salida de audio", true);
    };
    libraryButton_.setTooltip("Biblioteca (B)");
    queueButton_.setTooltip("Cola (C)");
    open_.setTooltip("Abrir archivos (Ctrl+O)");
    folder_.setTooltip(folder_.getName());
    clear_.setTooltip(clear_.getName());
    play_.setTooltip("Reproducir / pausar (Espacio)");
    previous_.setTooltip(u8"Anterior; reiniciar si pasaron más de 3 segundos");
    next_.setTooltip(u8"Siguiente canción");
    shuffle_.setTooltip("Aleatorio");
    zoomIn_.setTooltip("Acercar la onda (+ o rueda del mouse)");
    zoomOut_.setTooltip("Alejar la onda (- o rueda del mouse)");
    zoomReset_.setTooltip(u8"Volver a 8 segundos · 0: ver la canción completa");
    volume_.setTooltip("Volumen");
    output_.setTooltip("Escuchar en: parlantes, auriculares, USB, HDMI o Bluetooth");
    output_.setTitle("Escuchar en");
    configFile_ = xdgFolder("XDG_CONFIG_HOME", ".config").getChildFile("onda/settings.json");
    lastFolder_ = musicRoot();
    refreshOutputs();
    restoreSettings();
    volume_.onValueChange();
    showRepeatMode();
    showPanel(panel_);
    setSize(1160, 760);
    startTimerHz(60);
}
Player::~Player() {
    stopTimer();
    stopWave();
    saveSettings();
    setLookAndFeel(nullptr);
}
void Player::paint(juce::Graphics& g) {
    g.fillAll(colours::bg);
    g.setColour(colours::panel);
    if (panel_ != Panel::none) g.fillRect(0, headerHeight, panelWidth, wave_.getHeight());
    g.fillRoundedRectangle(zoomOut_.getBounds().getUnion(zoomIn_.getBounds()).toFloat(), 8);
}
void Player::resized() {
    const int w = getWidth(), h = getHeight(), margin = wide() ? 24 : 16, bar = wide() ? 96 : 80, control = 44;
    libraryButton_.setLabel(wide() ? "Biblioteca" : "");
    open_.setLabel(wide() ? "Abrir" : "");
    updateQueue();
    libraryButton_.setBounds(16, 10, wide() ? 124 : control, control);
    queueButton_.setBounds(libraryButton_.getRight() + 4, 10, wide() ? 124 : control, control);
    open_.setBounds(w - 16 - (wide() ? 88 : control), 10, wide() ? 88 : control, control);
    zoomIn_.setBounds(open_.getX() - 8 - control, 10, control, control);
    zoomReset_.setBounds(zoomIn_.getX() - 60, 10, 60, control);
    zoomOut_.setBounds(zoomReset_.getX() - control, 10, control, control);
    // Centred on the window, clear of whichever side is longer.
    const int side = std::max(queueButton_.getRight(), w - zoomOut_.getX()) + 16;
    title_.setBounds(side, 11, w - 2 * side, 22);
    artist_.setBounds(side, 34, w - 2 * side, 18);

    auto body = juce::Rectangle<int>(0, headerHeight, w, h - headerHeight - bar);
    if (panel_ != Panel::none) {
        auto area = body.removeFromLeft(panelWidth).reduced(8);
        browser_.setBounds(area);
        auto top = area.removeFromTop(44);
        clear_.setBounds(top.removeFromRight(76));
        folder_.setBounds(top.removeFromRight(control));
        queueTitle_.setBounds(top.withTrimmedLeft(8));
        queueList_.setBounds(area.withTrimmedTop(4));
    }
    wave_.setBounds(body);
    notice_.setBounds(body.reduced(16).removeFromTop(40));

    const int middle = h - bar / 2, y = middle - control / 2;
    int x = (w - 272) / 2;
    for (auto* button : {&shuffle_, &previous_}) { button->setBounds(x, y, control, control); x += control + 8; }
    play_.setBounds(x, middle - 32, 64, 64);
    x += 72;
    for (auto* button : {&next_, &repeat_}) { button->setBounds(x, y, control, control); x += control + 8; }
    int right = w - margin;
    volumeText_.setVisible(wide());
    if (wide()) { volumeText_.setBounds(right - 40, y, 40, control); right -= 48; }
    const int volumeWidth = wide() ? 110 : 76, outputWidth = wide() ? 170 : 92;
    volume_.setBounds(right - volumeWidth, y, volumeWidth, control);
    output_.setBounds(volume_.getX() - 12 - outputWidth, middle - 18, outputWidth, 36);
    layoutTime();
}
void Player::layoutTime() {
    const int margin = wide() ? 24 : 16, middle = getHeight() - (wide() ? 96 : 80) / 2;
    const auto font = juce::Font(juce::FontOptions(wide() ? 32.0f : 24.0f, juce::Font::bold));
    // Sized for the widest digits, so the remaining time does not shake while playing.
    const auto widest = juce::String::repeatedString("0", position_.getText().length() - 1);
    position_.setFont(font);
    position_.setBounds(margin, middle - 22, juce::GlyphArrangement::getStringWidthInt(font, widest) + (wide() ? 16 : 12), 44);
    remaining_.setBounds(position_.getRight() + 4, middle - 20, 72, 44);
}
void Player::choose(bool folder) {
    chooser_ = std::make_unique<juce::FileChooser>(folder ? u8"Agregar carpeta de música" : u8"Abrir archivos de audio", lastFolder_, folder ? "" : extensions);
    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectMultipleItems |
        (folder ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles);
    const juce::Component::SafePointer<Player> safe(this);
    chooser_->launchAsync(flags, [safe](const juce::FileChooser& chooser) {
        if (!safe) return;
        juce::StringArray paths;
        for (const auto& file : chooser.getResults()) paths.add(file.getFullPathName());
        if (!paths.isEmpty()) {
            safe->lastFolder_ = juce::File(paths[0]).getParentDirectory();
            safe->addFiles(paths, false, safe->current_ < 0);
        }
    });
}
void Player::addFiles(const juce::StringArray& paths, bool replace, bool autoplay) {
    std::vector<juce::File> incoming;
    for (const auto& path : paths) {
        juce::File file(path);
        if (file.isDirectory()) {
            auto children = file.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, true, extensions, juce::File::FollowSymlinks::no);
            children.sort();
            for (const auto& child : children) if (incoming.size() < 10000) incoming.push_back(child);
        } else if (file.existsAsFile()) incoming.push_back(file);
    }
    if (incoming.empty()) { notify(u8"No se encontraron archivos de audio en esa selección", true); return; }
    if (replace) { queue_.clear(); current_ = -1; order_.reset(-1); }
    const int first = static_cast<int>(queue_.size());
    for (const auto& file : incoming) {
        if (queue_.size() >= 10000) break;
        queue_.push_back(file);
    }
    updateQueue();
    if (autoplay || current_ < 0) load(first, autoplay);
    else notify(incoming.size() == 1 ? juce::String("Agregado a la cola") : juce::String(static_cast<int>(incoming.size())) + " archivos agregados a la cola");
    saveSettings();
}
void Player::openPaths(const juce::StringArray& paths) {
    if (!paths.isEmpty()) addFiles(paths, true, true);
    toFront(true);
    grabKeyboardFocus();
}
void Player::filesDropped(const juce::StringArray& paths, int, int) { addFiles(paths, false, true); }
void Player::load(int index, bool autoplay) {
    if (index < 0 || index >= static_cast<int>(queue_.size())) return;
    current_ = index; atEnd_ = false;
    if (shuffleEnabled_) order_.jumped(index);
    const auto file = queue_[static_cast<std::size_t>(index)];
    title_.setText(file.getFileNameWithoutExtension(), juce::dontSendNotification);
    title_.setTooltip(file.getFullPathName());
    artistName_ = file.getParentDirectory().getFileName();
    showArtist();
    if (!file.existsAsFile()) {
        audio_.close();
        stopWave();
        wave_.setWave({});
        wave_.setStatus(u8"No se encuentra este archivo.\nSi está en un disco externo, conectalo y dale a reproducir.");
    } else {
        if (!audio_.open(file.getFullPathName().toStdString(), autoplay)) notify("No se pudo abrir " + file.getFileName(), true);
        startWave(file);
    }
    queueList_.selectRow(index);
    queueList_.repaint();
    saveSettings();
}
void Player::showArtist() {
    const auto type = current_ >= 0 ? queue_[static_cast<std::size_t>(current_)].getFileExtension().substring(1).toUpperCase() : juce::String();
    artist_.setText(artistName_ + (artistName_.isNotEmpty() && type.isNotEmpty() ? juce::String(u8" · ") : juce::String()) + type, juce::dontSendNotification);
}
void Player::seekTo(double seconds) { audio_.seek(seconds); atEnd_ = false; }
void Player::stopWave() {
    worker_.request_stop();
    worker_ = {};
    result_.reset();
}
void Player::clearQueue() {
    audio_.close();
    stopWave();
    queue_.clear(); current_ = -1; atEnd_ = false;
    order_.reset(-1);
    wave_.setWave({});
    wave_.setStatus(u8"Abrí un archivo o arrastrá tu música acá");
    title_.setText("Onda", juce::dontSendNotification);
    title_.setTooltip({});
    artistName_ = {};
    showArtist();
    updateQueue(); saveSettings();
}
void Player::startWave(const juce::File& file) {
    stopWave();
    result_ = std::make_shared<WaveResult>();
    wave_.setWave({});
    wave_.setStatus(u8"Analizando forma de onda…");
    const auto key = file.getFullPathName() + ":" + juce::String(file.getSize()) + ":" + juce::String(file.getLastModificationTime().toMilliseconds());
    const auto cache = xdgFolder("XDG_CACHE_HOME", ".cache").getChildFile("onda/waveforms").getChildFile(juce::String::toHexString(key.hashCode64()) + ".owf");
    worker_ = std::jthread([result = result_, file, cache](std::stop_token stop) {
        auto data = std::make_shared<Waveform>();
        std::string error;
        if (!readCache(cache.getFullPathName().toStdString(), *data)) {
            *data = decodeWaveform(file.getFullPathName().toStdString(), stop, error);
            if (!stop.stop_requested() && error.empty() && writeCache(cache.getFullPathName().toStdString(), *data))
                pruneCache(cache.getParentDirectory().getFullPathName().toStdString(), cacheLimit);
        }
        if (stop.stop_requested()) return;
        std::lock_guard lock(result->mutex);
        result->wave = std::move(data);
        result->error = juce::String::fromUTF8(error.c_str());
        result->ready = true;
    });
}
void Player::togglePlay() {
    if (current_ < 0) { if (!queue_.empty()) load(0, true); else choose(false); return; }
    if (!audio_.isOpen()) { load(current_, true); return; } // The file was missing; it may be back.
    if (atEnd_) seekTo(0);
    audio_.play(!audio_.playing());
}
void Player::advance(int direction, bool ended) {
    const int size = static_cast<int>(queue_.size());
    if (size == 0) return;
    if (ended && repeatMode_ == 2) { seekTo(0); audio_.play(true); return; }
    if (direction < 0 && audio_.position() > 3) { seekTo(0); return; }
    const bool wrap = !ended || repeatMode_ == 1;
    int next = current_;
    // Skip files that are not there right now, such as those on an unplugged drive.
    for (int attempt = 0; attempt < size; ++attempt) {
        if (shuffleEnabled_ && size > 1) next = direction < 0 ? order_.previous() : order_.next(size, wrap);
        else {
            next += direction;
            if (next < 0 || next >= size) next = wrap ? (next + size) % size : -1;
        }
        if (next < 0) break;
        if (queue_[static_cast<std::size_t>(next)].existsAsFile()) { load(next, true); return; }
    }
    if (ended) atEnd_ = true;
    else if (direction < 0) seekTo(0);
    else notify("No hay otro tema disponible en la cola", true);
}
void Player::refreshOutputs() {
    outputs_ = audio_.outputs();
    output_.clear(juce::dontSendNotification);
    output_.addItem("Salida del sistema", 1);
    int selected = 1;
    for (std::size_t i = 0; i < outputs_.size(); ++i) {
        output_.addItem(juce::String::fromUTF8(outputs_[i].name.c_str()), static_cast<int>(i) + 2);
        if (outputs_[i].id == audio_.outputId()) selected = static_cast<int>(i) + 2;
    }
    output_.setSelectedId(selected, juce::dontSendNotification);
}
void Player::timerCallback() {
    const auto event = audio_.poll();
    if (event.outputsChanged) {
        const bool returned = !preferredOutput_.empty() && audio_.outputId() != preferredOutput_ && audio_.setOutput(preferredOutput_);
        refreshOutputs();
        if (returned) notify(juce::String(u8"Volvió la salida: ") + output_.getText());
    }
    if (!event.error.empty()) notify(juce::String::fromUTF8(event.error.c_str()), true);
    if (!event.title.empty()) title_.setText(juce::String::fromUTF8(event.title.c_str()), juce::dontSendNotification);
    if (!event.artist.empty()) { artistName_ = juce::String::fromUTF8(event.artist.c_str()); showArtist(); }
    if (event.ended) advance(1, true);
    if (result_) {
        std::lock_guard lock(result_->mutex);
        if (result_->ready) {
            if (result_->error.isNotEmpty()) wave_.setStatus("Forma de onda no disponible: " + result_->error);
            else wave_.setWave(result_->wave);
            result_->ready = false;
        }
    }
    const double position = current_ >= 0 ? audio_.position() : 0;
    const double duration = current_ >= 0 ? audio_.duration() : 0;
    wave_.setPosition(position, audio_.playing());
    const auto now = timeText(position);
    const bool resized = now.length() != position_.getText().length();
    position_.setText(now, juce::dontSendNotification);
    if (resized) layoutTime();
    remaining_.setText(duration > 0 ? juce::String(u8"−") + timeText(duration - position) : juce::String(), juce::dontSendNotification);
    play_.setIcon(audio_.playing() ? Icon::pause : Icon::play);
    play_.setTitle(audio_.playing() ? "Pausar" : "Reproducir");
    const double visible = wave_.visibleRange().length;
    zoomReset_.setLabel(visible > 0 ? juce::String(visible, visible < 1 ? 2 : visible < 10 ? 1 : 0).replaceCharacter('.', ',') + " s" : juce::String(u8"–"));
}
void Player::updateQueue() {
    queueList_.updateContent();
    queueButton_.setLabel(wide() ? "Cola" + (queue_.empty() ? juce::String() : juce::String(u8" · ") + juce::String(static_cast<int>(queue_.size()))) : juce::String());
    repaint();
}
void Player::showPanel(Panel panel) {
    panel_ = panel;
    browser_.setVisible(panel == Panel::library);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&queueList_, &queueTitle_, &clear_, &folder_}) c->setVisible(panel == Panel::queue);
    libraryButton_.setToggleState(panel == Panel::library, juce::dontSendNotification);
    queueButton_.setToggleState(panel == Panel::queue, juce::dontSendNotification);
    resized();
    repaint();
}
void Player::showRepeatMode() {
    const juce::String name = repeatMode_ == 0 ? "Repetir: no" : repeatMode_ == 1 ? "Repetir: cola" : "Repetir: tema";
    repeat_.setIcon(repeatMode_ == 2 ? Icon::repeatOne : Icon::repeat);
    repeat_.setToggleState(repeatMode_ != 0, juce::dontSendNotification);
    repeat_.setTitle(name);
    repeat_.setTooltip(name);
}
void Player::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) {
    if (row < 0 || row >= static_cast<int>(queue_.size())) return;
    if (selected) { g.setColour(juce::Colour(0xff21394a)); g.fillRoundedRectangle(0, 2, static_cast<float>(width), static_cast<float>(height - 4), 6); }
    g.setFont(juce::FontOptions(12));
    g.setColour(row == current_ ? colours::green : colours::muted);
    g.drawText(juce::String(row + 1).paddedLeft('0', 2), 8, 0, 27, height, juce::Justification::centredLeft);
    const auto& file = queue_[static_cast<std::size_t>(row)];
    g.setFont(juce::FontOptions(14, row == current_ ? juce::Font::bold : juce::Font::plain));
    g.setColour(colours::text);
    g.drawText(file.getFileNameWithoutExtension(), 40, 6, width - 42 - queueActionWidth, 22, juce::Justification::centredLeft, true);
    g.setFont(juce::FontOptions(11));
    g.setColour(colours::muted);
    g.drawText(file.getFileExtension().substring(1).toUpperCase() + juce::String(u8"  ·  ") + file.getParentDirectory().getFileName(), 40, 28, width - 42 - queueActionWidth, 18, juce::Justification::centredLeft, true);
    drawIcon(g, Icon::remove, juce::Rectangle<float>(18, 18).withCentre({static_cast<float>(width) - queueActionWidth / 2.0f, static_cast<float>(height) / 2}), colours::muted);
}
void Player::listBoxItemClicked(int row, const juce::MouseEvent& e) {
    if (e.x < e.eventComponent->getWidth() - queueActionWidth) return;
    // Removing the row deletes the component that is delivering this click.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Player>(this), row] { if (safe) safe->deleteKeyPressed(row); });
}
void Player::listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) {
    if (e.x < e.eventComponent->getWidth() - queueActionWidth) load(row, true);
}
void Player::deleteKeyPressed(int row) {
    if (row < 0 || row >= static_cast<int>(queue_.size())) return;
    const bool wasCurrent = row == current_;
    queue_.erase(queue_.begin() + row);
    if (row < current_) --current_;
    order_.removed(row);
    updateQueue();
    if (wasCurrent) {
        if (queue_.empty()) clearQueue();
        else load(std::min(row, static_cast<int>(queue_.size()) - 1), audio_.playing());
    }
    saveSettings();
}
bool Player::keyPressed(const juce::KeyPress& key) {
    if (key.getKeyCode() == juce::KeyPress::spaceKey) { togglePlay(); return true; }
    if (key.getKeyCode() == juce::KeyPress::leftKey) { seekTo(audio_.position() - 5); return true; }
    if (key.getKeyCode() == juce::KeyPress::rightKey) { seekTo(audio_.position() + 5); return true; }
    if (key.getModifiers().isCtrlDown() && (key.getKeyCode() == 'O' || key.getTextCharacter() == 'o')) { choose(false); return true; }
    if (!key.getModifiers().isAnyModifierKeyDown() && key.getTextCharacter() == 'b') { libraryButton_.onClick(); return true; }
    if (!key.getModifiers().isAnyModifierKeyDown() && key.getTextCharacter() == 'c') { queueButton_.onClick(); return true; }
    if (key.getTextCharacter() == '+' || key.getTextCharacter() == '=') { wave_.zoom(1 / 1.7); return true; }
    if (key.getTextCharacter() == '-') { wave_.zoom(1.7); return true; }
    if (key.getTextCharacter() == '0') { wave_.fit(); return true; }
    return false;
}
void Player::saveSettings() {
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty("volume", volume_.getValue());
    object->setProperty("output", juce::String::fromUTF8(preferredOutput_.c_str()));
    object->setProperty("panel", panel_ == Panel::library ? "library" : panel_ == Panel::queue ? "queue" : "none");
    object->setProperty("shuffle", shuffleEnabled_);
    object->setProperty("repeat", repeatMode_);
    object->setProperty("current", current_);
    juce::Array<juce::var> files;
    for (const auto& file : queue_) files.add(file.getFullPathName());
    object->setProperty("queue", files);
    configFile_.getParentDirectory().createDirectory();
    configFile_.replaceWithText(juce::JSON::toString(juce::var(object.release())));
}
void Player::restoreSettings() {
    const auto data = juce::JSON::parse(configFile_);
    if (!data.isObject()) return;
    volume_.setValue(std::clamp(static_cast<double>(data.getProperty("volume", 70)), 0.0, 100.0), juce::sendNotificationSync);
    shuffleEnabled_ = static_cast<bool>(data.getProperty("shuffle", false));
    shuffle_.setToggleState(shuffleEnabled_, juce::dontSendNotification);
    repeatMode_ = std::clamp(static_cast<int>(data.getProperty("repeat", 0)), 0, 2);
    const auto panel = data.getProperty("panel", "none").toString();
    panel_ = panel == "library" ? Panel::library : panel == "queue" ? Panel::queue : Panel::none;
    preferredOutput_ = data.getProperty("output", "").toString().toStdString();
    if (!audio_.setOutput(preferredOutput_)) notify(u8"Tu salida guardada no está conectada. Usamos la del sistema.");
    refreshOutputs();
    const auto fileList = data.getProperty("queue", {});
    if (const auto* array = fileList.getArray()) {
        for (const auto& item : *array) {
            if (queue_.size() >= 10000) break;
            if (item.isString() && juce::File::isAbsolutePath(item.toString()))
                queue_.emplace_back(item.toString()); // Kept even if missing: the drive may be unplugged.
        }
    }
    if (!queue_.empty()) load(std::clamp(static_cast<int>(data.getProperty("current", 0)), 0, static_cast<int>(queue_.size()) - 1), false);
}

bool Player::runSmokeStep(int step, const juce::File& fixture, const juce::File& screenshot) {
    if (step == 0) {
        volume_.setValue(0, juce::sendNotificationSync);
        openPaths({fixture.getFullPathName()});
        return true;
    }
    if (step == 1) {
        play_.onClick(); // pause
        wave_.onSeek(2);
        zoomIn_.onClick();
        return true;
    }
    if (step == 2) {
        if (!outputs_.empty()) output_.setSelectedId(2, juce::sendNotificationSync);
        return true;
    }
    const bool passed = current_ == 0 && !audio_.playing() && audio_.duration() > 3 &&
        std::abs(audio_.position() - 2) < 0.3 && result_ && result_->wave && !result_->wave->points.empty();
    tooltips_.setEnabled(false);
    tooltips_.hideTip();
    juce::MemoryOutputStream imageData;
    juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), imageData);
    screenshot.replaceWithData(imageData.getData(), imageData.getDataSize());
    std::cout << "GUI smoke: " << (passed ? "PASS" : "FAIL") << " duration=" << audio_.duration() << " position=" << audio_.position()
        << " outputs=" << outputs_.size() << " device=" << audio_.currentDevice() << std::endl;
    // Queue operations exercise the same handlers as mouse / keyboard input.
    juce::StringArray extra;
    extra.add(fixture.getFullPathName());
    addFiles(extra, false, false);
    next_.onClick();
    const bool nextWorked = current_ == 1;
    load(0, true);
    const bool selectedWorked = current_ == 0;
    deleteKeyPressed(1);
    const bool removeWorked = queue_.size() == 1;
    clearQueue();
    const bool clearWorked = queue_.empty() && current_ == -1 && !audio_.playing();
    const bool queueWorked = nextWorked && selectedWorked && removeWorked && clearWorked;
    std::cout << "GUI queue: " << (queueWorked ? "PASS" : "FAIL") << std::endl;
    return passed && queueWorked;
}
bool Player::runBrowserSmokeStep(int step, const juce::File& root, const juce::File& screenshot) {
    const auto album = root.getChildFile("Album");
    const auto song = album.getChildFile(juce::String(u8"Canción de prueba.wav"));
    if (step == 0) {
        const bool initialRoot = browser_.currentFolder() == musicRoot() && panel_ == Panel::library;
        volume_.setValue(0, juce::sendNotificationSync);
        clearQueue();
        browser_.setRoot(root);
        return initialRoot;
    }
    if (step == 1) {
        const bool filtered = !browser_.loading() && browser_.entryCount() == 3 && browser_.contains(album) &&
            browser_.contains(root.getChildFile("Vista previa.wav")) && !browser_.contains(root.getChildFile("notes.txt"));
        browser_.selectFile(album);
        browser_.activateSelected();
        return filtered && browser_.currentFolder() == album;
    }
    if (step == 2) {
        const bool scanned = !browser_.loading() && browser_.contains(song) && browser_.entryCount() == 1;
        browser_.selectFile(song);
        browser_.addSelected();
        const bool addedPaused = queue_.size() == 1 && current_ == 0 && !audio_.playing();
        browser_.activateSelected();
        return scanned && addedPaused && queue_.size() == 1 && audio_.playing();
    }
    if (step == 3) {
        const bool playing = audio_.playing() && audio_.duration() > 3 && audio_.position() > .1 &&
            result_ && result_->wave && !result_->wave->points.empty();
        audio_.play(false);
        browser_.goUp();
        return playing && browser_.currentFolder() == root;
    }
    if (step == 4) {
        browser_.selectFile(root.getChildFile("Empty"));
        browser_.activateSelected();
        return browser_.currentFolder() == root.getChildFile("Empty");
    }
    if (step == 5) {
        const bool empty = !browser_.loading() && browser_.entryCount() == 0 && browser_.emptyMessage().contains("No hay");
        browser_.navigate(root.getChildFile("missing"));
        const bool missing = browser_.emptyMessage().contains("No existe");
        browser_.goHome();
        return empty && missing && browser_.currentFolder() == root;
    }
    const auto capture = [&](const juce::String& suffix) {
        tooltips_.hideTip();
        juce::MemoryOutputStream bytes;
        juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), bytes);
        screenshot.getSiblingFile(screenshot.getFileNameWithoutExtension() + suffix + ".png").replaceWithData(bytes.getData(), bytes.getDataSize());
    };
    queueButton_.onClick();
    const bool queueAccessible = panel_ == Panel::queue && queueList_.isVisible() && !browser_.isVisible() && queue_.size() == 1;
    bool sound = layoutIsSound();
    capture("-queue");
    queueButton_.onClick();
    const bool waveAlone = panel_ == Panel::none && wave_.getWidth() == getWidth() && layoutIsSound();
    capture("-wave");
    const auto size = getBounds();
    for (const auto panel : {Panel::none, Panel::library}) {
        setSize(720, 420);
        showPanel(panel);
        sound = sound && layoutIsSound();
        capture(panel == Panel::none ? "-small" : "-small-library");
    }
    setBounds(size);
    const bool explorerRestored = panel_ == Panel::library && browser_.isVisible() && browser_.currentFolder() == root && browser_.entryCount() == 3 && layoutIsSound();
    capture("");
    return queueAccessible && waveAlone && sound && explorerRestored;
}
// Every visible control fits in the window and none covers another.
bool Player::layoutIsSound() const {
    std::vector<const juce::Component*> shown;
    for (const auto* child : getChildren()) if (child->isVisible() && child != &notice_ && child != &tooltips_) shown.push_back(child);
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const auto bounds = shown[i]->getBounds();
        if (bounds.isEmpty() || !getLocalBounds().contains(bounds)) { std::cout << "Outside window: " << shown[i]->getName() << " " << bounds.toString() << std::endl; return false; }
        for (std::size_t j = i + 1; j < shown.size(); ++j) {
            if (bounds.intersects(shown[j]->getBounds())) { std::cout << "Overlap: " << bounds.toString() << " / " << shown[j]->getBounds().toString() << std::endl; return false; }
        }
    }
    return true;
}
} // namespace onda
