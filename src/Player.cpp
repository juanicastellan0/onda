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
juce::File xdgFolder(const char* variable, const juce::String& fallback) {
    const auto value = juce::SystemStats::getEnvironmentVariable(variable, {});
    return value.isNotEmpty() ? juce::File(value) : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(fallback);
}
}
Player::Player() {
    look_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1d2c3e));
    look_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff24674c));
    look_.setColour(juce::TextButton::textColourOffId, colours::text);
    look_.setColour(juce::TextButton::textColourOnId, colours::green);
    look_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff1d2c3e));
    look_.setColour(juce::ComboBox::outlineColourId, colours::line);
    look_.setColour(juce::ComboBox::textColourId, colours::text);
    look_.setColour(juce::PopupMenu::backgroundColourId, colours::panel);
    look_.setColour(juce::PopupMenu::textColourId, colours::text);
    look_.setColour(juce::ListBox::backgroundColourId, colours::panel);
    look_.setColour(juce::Slider::thumbColourId, colours::green);
    look_.setColour(juce::Slider::trackColourId, colours::green);
    look_.setColour(juce::Slider::backgroundColourId, colours::line);
    setLookAndFeel(&look_);
    setWantsKeyboardFocus(true);
    for (auto* button : {&open_, &folder_, &clear_, &previous_, &play_, &next_, &shuffle_, &repeat_, &zoomIn_, &zoomOut_, &fit_, &browseTab_, &queueTab_}) {
        addAndMakeVisible(button);
        button->setWantsKeyboardFocus(false);
    }
    for (auto* label : {&title_, &artist_, &position_, &status_, &queueTitle_, &outputLabel_}) addAndMakeVisible(label);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&wave_, &output_, &volume_, &queueList_, &browser_}) addAndMakeVisible(c);
    browseTab_.onClick = [this] { showQueue(false); };
    queueTab_.onClick = [this] { showQueue(true); };
    browser_.onPlayFile = [this](const juce::File& file) {
        const auto existing = std::find(queue_.begin(), queue_.end(), file);
        if (existing != queue_.end()) load(static_cast<int>(std::distance(queue_.begin(), existing)), true);
        else addFiles({file.getFullPathName()}, false, true);
    };
    browser_.onAdd = [this](const juce::File& file) { addFiles({file.getFullPathName()}, false, false); };
    labelStyle(title_, 26, colours::text, true);
    labelStyle(artist_, 13, colours::muted);
    labelStyle(position_, 22, colours::text);
    labelStyle(status_, 12, colours::muted);
    labelStyle(queueTitle_, 13, colours::text, true);
    labelStyle(outputLabel_, 11, colours::muted);
    outputLabel_.setText("ESCUCHAR EN", juce::dontSendNotification);
    position_.setJustificationType(juce::Justification::centred);
    title_.setText(u8"Tu música, de cerca.", juce::dontSendNotification);
    artist_.setText(u8"Archivos locales · Forma de onda por frecuencias", juce::dontSendNotification);
    queueList_.setRowHeight(54);
    queueList_.setMultipleSelectionEnabled(false);
    queueList_.setColour(juce::ListBox::outlineColourId, colours::line);
    queueList_.setOutlineThickness(0);
    open_.onClick = [this] { choose(false); };
    folder_.onClick = [this] { choose(true); };
    clear_.onClick = [this] {
        audio_.play(false);
        worker_.request_stop();
        worker_ = {};
        result_.reset();
        queue_.clear(); current_ = -1;
        wave_.setWave({}); wave_.setStatus(u8"Abrí un archivo o arrastrá tu música acá");
        title_.setText(u8"Tu música, de cerca.", juce::dontSendNotification);
        artist_.setText({}, juce::dontSendNotification);
        updateQueue(); saveSettings();
    };
    previous_.onClick = [this] { advance(-1); };
    next_.onClick = [this] { advance(1); };
    play_.onClick = [this] { togglePlay(); };
    play_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2fbe85));
    play_.setColour(juce::TextButton::textColourOffId, colours::bg);
    shuffle_.setClickingTogglesState(true);
    shuffle_.onClick = [this] { shuffleEnabled_ = shuffle_.getToggleState(); saveSettings(); };
    repeat_.onClick = [this] {
        repeatMode_ = (repeatMode_ + 1) % 3;
        repeat_.setButtonText(repeatMode_ == 0 ? "Repetir: no" : repeatMode_ == 1 ? "Repetir: cola" : "Repetir: tema");
        repeat_.setToggleState(repeatMode_ != 0, juce::dontSendNotification);
        saveSettings();
    };
    zoomIn_.onClick = [this] { wave_.zoom(1 / 1.7); };
    zoomOut_.onClick = [this] { wave_.zoom(1.7); };
    fit_.onClick = [this] { wave_.fit(); };
    wave_.onSeek = [this](double seconds) { audio_.seek(seconds); atEnd_ = false; };
    volume_.setSliderStyle(juce::Slider::LinearHorizontal);
    volume_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 24);
    volume_.setRange(0, 100, 1);
    volume_.setTextValueSuffix("%");
    volume_.setValue(70, juce::dontSendNotification);
    volume_.onValueChange = [this] { audio_.setVolume(volume_.getValue() / 100); };
    volume_.onDragEnd = [this] { saveSettings(); };
    output_.onChange = [this] {
        const int selected = output_.getSelectedId() - 2;
        const auto id = selected >= 0 && selected < static_cast<int>(outputs_.size()) ? outputs_[static_cast<std::size_t>(selected)].id : "";
        if (audio_.setOutput(id)) {
            setStatus("Salida: " + output_.getText());
            saveSettings();
        } else setStatus("No se pudo abrir esa salida de audio", true);
    };
    play_.setTooltip("Reproducir / pausar (Espacio)");
    previous_.setTooltip(u8"Anterior; reiniciar si pasaron más de 3 segundos");
    next_.setTooltip(u8"Siguiente canción");
    zoomIn_.setTooltip("Acercar la onda (+ o rueda del mouse)");
    zoomOut_.setTooltip("Alejar la onda (- o rueda del mouse)");
    fit_.setTooltip(u8"Ver la canción completa (0)");
    output_.setTooltip("Salidas conectadas: parlantes, auriculares, USB, HDMI o Bluetooth");
    wave_.setTooltip(u8"Clic: buscar · Arrastrar: mover audio · Rueda: zoom · Shift + rueda: buscar");
    configFile_ = xdgFolder("XDG_CONFIG_HOME", ".config").getChildFile("onda/settings.json");
    lastFolder_ = musicRoot();
    refreshOutputs();
    restoreSettings();
    updateQueue();
    showQueue(false);
    setStatus(u8"Espacio: reproducir · ← / →: 5 segundos · Ctrl+O: abrir · Arrastrá archivos o carpetas");
    setSize(1160, 760);
    startTimerHz(60);
}
Player::~Player() {
    stopTimer();
    worker_.request_stop();
    worker_ = {};
    saveSettings();
    setLookAndFeel(nullptr);
}
void Player::paint(juce::Graphics& g) {
    g.fillAll(colours::bg);
    g.setColour(colours::green);
    // Native vector mark: a small wave, also used in the desktop icon.
    for (int i = 0; i < 7; ++i) {
        const float h = static_cast<float>(10 + (3 - std::abs(i - 3)) * 7);
        g.fillRoundedRectangle(26.0f + i * 5.0f, 43.0f - h / 2, 3.0f, h, 1.5f);
    }
    g.setFont(juce::FontOptions(29, juce::Font::bold));
    g.setColour(colours::text);
    g.drawText("onda", 72, 20, 130, 46, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(10));
    g.setColour(colours::muted);
    g.drawText("LOCAL AUDIO PLAYER", 185, 30, 180, 24, juce::Justification::centredLeft);
    g.setColour(colours::line);
    g.drawHorizontalLine(82, 24, static_cast<float>(getWidth() - 24));
    g.setColour(colours::panel);
    g.fillRoundedRectangle(24, 104, 300, static_cast<float>(getHeight() - 166), 12);
    g.setColour(colours::muted);
    g.setFont(juce::FontOptions(11));
    g.drawText("VOLUMEN", getWidth() - 220, getHeight() - 100, 196, 20, juce::Justification::centredLeft);
}
void Player::resized() {
    const int w = getWidth(), h = getHeight();
    const int sidebar = 24, left = sidebar + 326, right = w - 24, mainWidth = right - left;
    open_.setBounds(w - 192, 27, 168, 34);
    browseTab_.setBounds(sidebar + 12, 116, 134, 32);
    queueTab_.setBounds(sidebar + 154, 116, 134, 32);
    browser_.setBounds(sidebar + 12, 162, 276, h - 238);
    queueTitle_.setBounds(sidebar + 12, 162, 190, 28);
    clear_.setBounds(sidebar + 224, 163, 64, 26);
    folder_.setBounds(sidebar + 12, h - 112, 276, 32);
    queueList_.setBounds(sidebar + 12, 203, 276, std::max(0, h - 341));
    title_.setBounds(left, 110, mainWidth, 40);
    artist_.setBounds(left, 152, mainWidth, 26);
    wave_.setBounds(left, 198, mainWidth, h - 420);
    zoomOut_.setBounds(right - 160, h - 213, 32, 27);
    zoomIn_.setBounds(right - 122, h - 213, 32, 27);
    fit_.setBounds(right - 84, h - 213, 84, 27);
    shuffle_.setBounds(left, h - 163, 84, 34);
    previous_.setBounds(left + 96, h - 163, 42, 34);
    play_.setBounds(left + 146, h - 168, 120, 44);
    next_.setBounds(left + 274, h - 163, 42, 34);
    repeat_.setBounds(left + 328, h - 163, 116, 34);
    position_.setBounds(left + 456, h - 168, mainWidth - 456, 44);
    outputLabel_.setBounds(left, h - 101, 150, 20);
    output_.setBounds(left, h - 77, mainWidth - 224, 32);
    volume_.setBounds(right - 200, h - 77, 200, 32);
    status_.setBounds(24, h - 34, w - 48, 24);
}
void Player::setStatus(const juce::String& text, bool error) {
    status_.setColour(juce::Label::textColourId, error ? juce::Colour(0xffffb17e) : colours::muted);
    status_.setText(text, juce::dontSendNotification);
    status_.setTooltip(text);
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
    if (incoming.empty()) { setStatus(u8"No se encontraron archivos de audio en esa selección", true); return; }
    if (replace) { queue_.clear(); current_ = -1; }
    const int first = static_cast<int>(queue_.size());
    for (const auto& file : incoming) {
        if (queue_.size() >= 10000) break;
        queue_.push_back(file);
    }
    updateQueue();
    if (autoplay || current_ < 0) load(first, autoplay);
    else setStatus(juce::String(static_cast<int>(incoming.size())) + " archivos agregados a la cola");
    saveSettings();
}
void Player::openArguments(const juce::String& arguments) {
    const auto args = juce::StringArray::fromTokens(arguments, true);
    juce::StringArray paths;
    for (auto arg : args) {
        arg = arg.unquoted();
        if (arg.startsWith("file://")) arg = juce::URL(arg).getLocalFile().getFullPathName();
        if (arg.isNotEmpty() && !arg.startsWith("--")) paths.add(juce::File::getCurrentWorkingDirectory().getChildFile(arg).getFullPathName());
    }
    if (!paths.isEmpty()) addFiles(paths, true, true);
    toFront(true);
    grabKeyboardFocus();
}
void Player::filesDropped(const juce::StringArray& paths, int, int) { addFiles(paths, false, true); }
void Player::load(int index, bool autoplay) {
    if (index < 0 || index >= static_cast<int>(queue_.size())) return;
    current_ = index; atEnd_ = false;
    const auto file = queue_[static_cast<std::size_t>(index)];
    title_.setText(file.getFileNameWithoutExtension(), juce::dontSendNotification);
    artist_.setText(file.getFileExtension().substring(1).toUpperCase() + juce::String(u8"  ·  ") + file.getParentDirectory().getFileName(), juce::dontSendNotification);
    title_.setTooltip(file.getFullPathName());
    if (!audio_.open(file.getFullPathName().toStdString(), autoplay)) setStatus("No se pudo abrir " + file.getFileName(), true);
    else setStatus(file.getFullPathName());
    queueList_.selectRow(index);
    queueList_.repaint();
    startWave(file);
    saveSettings();
}
void Player::startWave(const juce::File& file) {
    worker_.request_stop();
    worker_ = {};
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
            if (!stop.stop_requested() && error.empty()) writeCache(cache.getFullPathName().toStdString(), *data);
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
    if (atEnd_) { audio_.seek(0); atEnd_ = false; }
    audio_.play(!audio_.playing());
}
void Player::advance(int direction, bool ended) {
    const int size = static_cast<int>(queue_.size());
    if (size == 0) return;
    if (ended && repeatMode_ == 2) { audio_.seek(0); audio_.play(true); return; }
    if (direction < 0 && audio_.position() > 3) { audio_.seek(0); return; }
    int next = current_ + direction;
    if (shuffleEnabled_ && size > 1) {
        std::uniform_int_distribution<int> pick(0, size - 2);
        next = pick(random_);
        if (next >= current_) ++next;
    }
    if (next >= size || next < 0) {
        if (ended && repeatMode_ == 0) { atEnd_ = true; return; }
        next = (next + size) % size;
    }
    load(next, true);
}
void Player::refreshOutputs() {
    outputs_ = audio_.outputs();
    output_.clear(juce::dontSendNotification);
    output_.addItem("Salida predeterminada del sistema", 1);
    int selected = 1;
    for (std::size_t i = 0; i < outputs_.size(); ++i) {
        output_.addItem(juce::String::fromUTF8(outputs_[i].name.c_str()), static_cast<int>(i) + 2);
        if (outputs_[i].id == audio_.outputId()) selected = static_cast<int>(i) + 2;
    }
    output_.setSelectedId(selected, juce::dontSendNotification);
}
void Player::timerCallback() {
    const auto event = audio_.poll();
    if (event.outputsChanged) refreshOutputs();
    if (!event.error.empty()) setStatus(juce::String::fromUTF8(event.error.c_str()), true);
    if (!event.title.empty()) title_.setText(juce::String::fromUTF8(event.title.c_str()), juce::dontSendNotification);
    if (!event.artist.empty()) artist_.setText(juce::String::fromUTF8(event.artist.c_str()), juce::dontSendNotification);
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
    position_.setText(timeText(position) + " / " + timeText(duration), juce::dontSendNotification);
    play_.setButtonText(audio_.playing() ? "Pausar" : "Reproducir");
}
void Player::updateQueue() {
    queueList_.updateContent();
    queueTitle_.setText("COLA  /  " + juce::String(static_cast<int>(queue_.size())), juce::dontSendNotification);
    queueTab_.setButtonText("Cola (" + juce::String(static_cast<int>(queue_.size())) + ")");
    repaint();
}
void Player::showQueue(bool visible) {
    queueVisible_ = visible;
    browser_.setVisible(!visible);
    queueList_.setVisible(visible);
    queueTitle_.setVisible(visible);
    clear_.setVisible(visible);
    folder_.setVisible(visible);
    browseTab_.setToggleState(!visible, juce::dontSendNotification);
    queueTab_.setToggleState(visible, juce::dontSendNotification);
    repaint();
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
    g.drawText(file.getFileNameWithoutExtension(), 40, 6, width - 46, 22, juce::Justification::centredLeft, true);
    g.setFont(juce::FontOptions(11));
    g.setColour(colours::muted);
    g.drawText(file.getFileExtension().substring(1).toUpperCase() + juce::String(u8"  ·  ") + file.getParentDirectory().getFileName(), 40, 28, width - 46, 18, juce::Justification::centredLeft, true);
}
void Player::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) { load(row, true); }
void Player::deleteKeyPressed(int row) {
    if (row < 0 || row >= static_cast<int>(queue_.size())) return;
    const bool wasCurrent = row == current_;
    queue_.erase(queue_.begin() + row);
    if (row < current_) --current_;
    updateQueue();
    if (wasCurrent) {
        if (queue_.empty()) clear_.onClick();
        else load(std::min(row, static_cast<int>(queue_.size()) - 1), audio_.playing());
    }
    saveSettings();
}
bool Player::keyPressed(const juce::KeyPress& key) {
    if (key.getKeyCode() == juce::KeyPress::spaceKey) { togglePlay(); return true; }
    if (key.getKeyCode() == juce::KeyPress::leftKey) { audio_.seek(audio_.position() - 5); return true; }
    if (key.getKeyCode() == juce::KeyPress::rightKey) { audio_.seek(audio_.position() + 5); return true; }
    if (key.getModifiers().isCtrlDown() && (key.getKeyCode() == 'O' || key.getTextCharacter() == 'o')) { choose(false); return true; }
    if (key.getTextCharacter() == '+' || key.getTextCharacter() == '=') { wave_.zoom(1 / 1.7); return true; }
    if (key.getTextCharacter() == '-') { wave_.zoom(1.7); return true; }
    if (key.getTextCharacter() == '0') { wave_.fit(); return true; }
    return false;
}
void Player::saveSettings() {
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty("volume", volume_.getValue());
    object->setProperty("output", juce::String::fromUTF8(audio_.outputId().c_str()));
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
    repeat_.setButtonText(repeatMode_ == 0 ? "Repetir: no" : repeatMode_ == 1 ? "Repetir: cola" : "Repetir: tema");
    repeat_.setToggleState(repeatMode_ != 0, juce::dontSendNotification);
    audio_.setOutput(data.getProperty("output", "").toString().toStdString());
    refreshOutputs();
    const auto fileList = data.getProperty("queue", {});
    if (const auto* array = fileList.getArray()) {
        for (const auto& item : *array) {
            if (queue_.size() >= 10000) break;
            if (item.isString() && juce::File::isAbsolutePath(item.toString())) {
                const juce::File file(item.toString());
                if (file.existsAsFile()) queue_.push_back(file);
            }
        }
    }
    if (!queue_.empty()) load(std::clamp(static_cast<int>(data.getProperty("current", 0)), 0, static_cast<int>(queue_.size()) - 1), false);
}

bool Player::runSmokeStep(int step, const juce::File& fixture, const juce::File& screenshot) {
    if (step == 0) {
        volume_.setValue(0, juce::sendNotificationSync);
        openArguments(fixture.getFullPathName().quoted());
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
    clear_.onClick();
    const bool clearWorked = queue_.empty() && current_ == -1 && !audio_.playing();
    const bool queueWorked = nextWorked && selectedWorked && removeWorked && clearWorked;
    std::cout << "GUI queue: " << (queueWorked ? "PASS" : "FAIL") << std::endl;
    return passed && queueWorked;
}
bool Player::runBrowserSmokeStep(int step, const juce::File& root, const juce::File& screenshot) {
    const auto album = root.getChildFile("Album");
    const auto song = album.getChildFile(juce::String(u8"Canción de prueba.wav"));
    if (step == 0) {
        const bool initialRoot = browser_.currentFolder() == musicRoot() && !queueVisible_;
        volume_.setValue(0, juce::sendNotificationSync);
        clear_.onClick();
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
    queueTab_.onClick();
    const bool queueAccessible = queueVisible_ && queueList_.isVisible() && queue_.size() == 1;
    browseTab_.onClick();
    const bool explorerRestored = !queueVisible_ && browser_.isVisible() && browser_.currentFolder() == root && browser_.entryCount() == 3;
    tooltips_.hideTip();
    juce::MemoryOutputStream imageData;
    juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), imageData);
    screenshot.replaceWithData(imageData.getData(), imageData.getDataSize());
    return queueAccessible && explorerRestored;
}
} // namespace onda
