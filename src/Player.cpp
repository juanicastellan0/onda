#include "Player.hpp"
#include "Fullscreen.hpp"
#include <algorithm>
#include <iostream>

namespace onda {
namespace {
const auto& extensions = mediaFilePatterns;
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
    addChildComponent(video_);
    addChildComponent(bar_);
    addAndMakeVisible(wave_);
    for (auto* button : {&libraryButton_, &queueButton_, &open_, &folder_, &clear_, &zoomOut_, &zoomReset_, &zoomIn_, &shuffle_, &previous_, &play_, &next_, &repeat_, &tracks_, &view_, &fullscreen_}) addAndMakeVisible(button);
    for (auto* label : {&title_, &artist_, &position_, &remaining_, &volumeText_, &queueTitle_}) {
        addAndMakeVisible(label);
        label->setBorderSize({0, 0, 0, 0});
        label->setMinimumHorizontalScale(1);
    }
    for (juce::Component* c : std::initializer_list<juce::Component*>{&output_, &volume_, &queueList_, &browser_}) addAndMakeVisible(c);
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
    tracks_.onClick = [this] { showTracksMenu(); };
    view_.onClick = [this] { preferWave(!preferWave_); };
    fullscreen_.onClick = [this] { toggleFullscreen(); };
    video_.onDoubleClick = [this] { toggleFullscreen(); };
    video_.onWheel = [this](float delta) { changeVolume(delta > 0 ? 5 : -5); };
    video_.onResizedPicture = [this] { refreshAt_ = juce::Time::getMillisecondCounter() + 150; };
    addMouseListener(this, true);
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
    tracks_.setTooltip(u8"Audio y subtítulos (S: cambiar subtítulos)");
    fullscreen_.setTooltip("Pantalla completa (F o doble clic)");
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
    audio_.close(); // Its threads deliver frames to the video view.
    stopWave();
    saveSettings();
    setLookAndFeel(nullptr);
}
void Player::paint(juce::Graphics& g) {
    g.fillAll(colours::bg);
    g.setColour(colours::panel);
    if (panel_ != Panel::none) g.fillRect(0, headerHeight, panelWidth, getHeight() - headerHeight - barHeight());
    if (zoomIn_.isVisible()) g.fillRoundedRectangle(zoomOut_.getBounds().getUnion(zoomIn_.getBounds()).toFloat(), 8);
}
void Player::resized() {
    const int w = getWidth(), h = getHeight(), margin = wide() ? 24 : 16, bar = barHeight(), control = 44;
    const bool film = showingFilm(), full = theatre(), controls = !full || controlsShown_;
    for (juce::Component* c : std::initializer_list<juce::Component*>{&libraryButton_, &queueButton_, &open_, &title_, &artist_}) c->setVisible(!full);
    for (auto* button : {&zoomOut_, &zoomReset_, &zoomIn_}) button->setVisible(!film);
    tracks_.setVisible(film_ && hasTracks_ && !full);
    view_.setVisible(film_ && !full);
    browser_.setVisible(!full && panel_ == Panel::library);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&queueList_, &queueTitle_, &clear_, &folder_}) c->setVisible(!full && panel_ == Panel::queue);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&wave_, &previous_, &play_, &next_, &position_, &remaining_, &output_, &volume_}) c->setVisible(controls);
    for (auto* button : {&shuffle_, &repeat_}) button->setVisible(controls && (!film || w >= 1000));
    video_.setVisible(film);
    fullscreen_.setVisible(film_ && controls);
    bar_.setVisible(full && controls);
    wave_.setStripOnly(film);

    libraryButton_.setLabel(wide() ? "Biblioteca" : "");
    open_.setLabel(wide() ? "Abrir" : "");
    updateQueue();
    libraryButton_.setBounds(16, 10, wide() ? 124 : control, control);
    queueButton_.setBounds(libraryButton_.getRight() + 4, 10, wide() ? 124 : control, control);
    open_.setBounds(w - 16 - (wide() ? 88 : control), 10, wide() ? 88 : control, control);
    int left = open_.getX() - 8;
    if (view_.isVisible()) { view_.setBounds(left - control, 10, control, control); left -= control + 4; }
    if (tracks_.isVisible()) { tracks_.setBounds(left - control, 10, control, control); left -= control + 4; }
    if (!film) {
        zoomIn_.setBounds(left - control, 10, control, control);
        zoomReset_.setBounds(zoomIn_.getX() - 60, 10, 60, control);
        zoomOut_.setBounds(zoomReset_.getX() - control, 10, control, control);
        left = zoomOut_.getX();
    }
    // Centred on the window while the text has room, otherwise between both groups of buttons.
    const int from = queueButton_.getRight() + 16, to = left - 16, side = std::max(from, w - to);
    const auto text = w - 2 * side >= 200 ? juce::Rectangle<int>(side, 0, w - 2 * side, 0) : juce::Rectangle<int>(from, 0, to - from, 0);
    title_.setBounds(text.withY(11).withHeight(22));
    artist_.setBounds(text.withY(34).withHeight(18));

    auto body = juce::Rectangle<int>(0, headerHeight, w, h - headerHeight - bar);
    if (panel_ != Panel::none && !full) {
        auto area = body.removeFromLeft(panelWidth).reduced(8);
        browser_.setBounds(area);
        auto top = area.removeFromTop(44);
        clear_.setBounds(top.removeFromRight(76));
        folder_.setBounds(top.removeFromRight(control));
        queueTitle_.setBounds(top.withTrimmedLeft(8));
        queueList_.setBounds(area.withTrimmedTop(4));
    }
    if (full) bar_.setBounds(0, h - bar, w, bar);
    if (film) video_.setBounds(full ? getLocalBounds() : body);
    else wave_.setBounds(body);
    video_.setBottomInset(full && controls ? bar : 0);
    notice_.setBounds((full ? getLocalBounds() : body).reduced(16).removeFromTop(40));

    const int middle = h - bar / 2, y = middle - control / 2;
    if (film) { layoutFilmBar(); repaint(); return; }
    int x = (w - 272) / 2;
    for (auto* button : {&shuffle_, &previous_}) { button->setBounds(x, y, control, control); x += control + 8; }
    play_.setBounds(x, middle - 32, 64, 64);
    x += 72;
    for (auto* button : {&next_, &repeat_}) { button->setBounds(x, y, control, control); x += control + 8; }
    // The right side shares whatever is left beside the transport buttons.
    int right = w - margin, room = right - x - 8;
    if (film_) { fullscreen_.setBounds(right - control + 8, y, control, control); right -= control; room -= control; }
    volumeText_.setVisible(controls && room >= 300);
    if (room >= 300) { volumeText_.setBounds(right - 40, y, 40, control); right -= 48; room -= 48; }
    const int volumeWidth = room >= 240 ? 110 : 70, outputWidth = std::clamp(room - volumeWidth - 12, 60, 170);
    volume_.setBounds(right - volumeWidth, y, volumeWidth, control);
    output_.setBounds(volume_.getX() - 12 - outputWidth, middle - 18, outputWidth, 36);
    layoutTime();
    repaint();
}
// Under a film everything shares one line, and the waveform takes the room that is left.
void Player::layoutFilmBar() {
    constexpr int control = 44;
    auto line = getLocalBounds().removeFromBottom(barHeight()).withSizeKeepingCentre(getWidth() - 16, control);
    for (auto* button : {&previous_, &play_, &next_}) { button->setBounds(line.removeFromLeft(control)); line.removeFromLeft(4); }
    layoutTime();
    line.setLeft(position_.getRight() + 4);
    fullscreen_.setBounds(line.removeFromRight(control));
    line.removeFromRight(4);
    const bool roomy = shuffle_.isVisible() || getWidth() >= 1000;
    volumeText_.setVisible(false);
    volume_.setBounds(line.removeFromRight(roomy ? 100 : 70));
    line.removeFromRight(8);
    output_.setBounds(line.removeFromRight(roomy ? 150 : 100).withSizeKeepingCentre(roomy ? 150 : 100, 36));
    line.removeFromRight(8);
    if (roomy) for (auto* button : {&repeat_, &shuffle_}) button->setBounds(line.removeFromRight(control));
    remaining_.setBounds(line.removeFromRight(72));
    line.removeFromRight(4);
    wave_.setBounds(line);
}
void Player::toggleFullscreen() {
    auto* peer = getPeer();
    if (!peer) return;
    showControls();
    setWindowFullscreen(peer->getNativeHandle(), !isWindowFullscreen(peer->getNativeHandle())); // resized() follows the desktop's answer.
}
void Player::preferWave(bool wave) {
    preferWave_ = wave;
    view_.setIcon(preferWave_ ? Icon::film : Icon::wave);
    view_.setTitle(preferWave_ ? "Ver el video" : "Ver la onda");
    view_.setTooltip(view_.getTitle() + " (V)");
    resized();
}
void Player::showControls() {
    lastActivity_ = juce::Time::getMillisecondCounter();
    if (controlsShown_) return;
    controlsShown_ = true;
    video_.setMouseCursor(juce::MouseCursor::NormalCursor);
    resized();
}
void Player::mouseMove(const juce::MouseEvent& e) {
    // Hiding controls makes JUCE report a move at the same spot, which must not bring them back.
    const auto position = e.getScreenPosition();
    if (position == lastMouse_) return;
    lastMouse_ = position;
    showControls();
}
void Player::changeVolume(double delta) {
    volume_.setValue(volume_.getValue() + delta, juce::sendNotificationSync);
    notify("Volumen " + volumeText_.getText());
}
void Player::setSubtitles(int index) {
    audio_.setSubtitleTrack(index);
    juce::String name = u8"Sin subtítulos";
    for (const auto& track : audio_.subtitleTracks()) if (track.index == index) name = juce::String(u8"Subtítulos: ") + juce::String::fromUTF8(track.name.c_str());
    notify(name);
}
void Player::showTracksMenu() {
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look_);
    const auto sound = audio_.audioTracks(), text = audio_.subtitleTracks();
    const juce::Component::SafePointer<Player> safe(this);
    if (sound.size() > 1) {
        menu.addSectionHeader("Audio");
        for (const auto& track : sound)
            menu.addItem(juce::String::fromUTF8(track.name.c_str()), true, track.index == audio_.audioTrack(), [safe, index = track.index] { if (safe) safe->audio_.setAudioTrack(index); });
    }
    if (!text.empty()) {
        menu.addSectionHeader(u8"Subtítulos");
        menu.addItem(u8"Sin subtítulos", true, audio_.subtitleTrack() < 0, [safe] { if (safe) safe->setSubtitles(-1); });
        for (const auto& track : text)
            menu.addItem(juce::String::fromUTF8(track.name.c_str()), true, track.index == audio_.subtitleTrack(), [safe, index = track.index] { if (safe) safe->setSubtitles(index); });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(tracks_));
}
void Player::updateFilm() {
    const auto now = juce::Time::getMillisecondCounter();
    if (film_ && audio_.loaded() && audio_.video().videoSize().width == 0) { film_ = false; resized(); } // Sound only.
    if (++ticks_ % 10 == 0) {
        auto* peer = getPeer();
        const bool full = followWindow_ ? peer && isWindowFullscreen(peer->getNativeHandle()) : fullscreenOn_;
        const bool tracks = film_ && audio_.loaded() && (audio_.audioTracks().size() > 1 || !audio_.subtitleTracks().empty());
        if (full != fullscreenOn_ || tracks != hasTracks_) {
            fullscreenOn_ = full;
            hasTracks_ = tracks;
            fullscreen_.setIcon(full ? Icon::leaveFullscreen : Icon::fullscreen);
            resized();
        }
    }
    video_.setSubtitle(showingFilm() ? juce::String::fromUTF8(audio_.subtitle().c_str()) : juce::String());
    if (refreshAt_ != 0 && now >= refreshAt_) { refreshAt_ = 0; audio_.refreshFrame(); }
    const bool busy = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown() || output_.isPopupActive();
    if (theatre() && controlsShown_ && !busy && now - lastActivity_ > 2500) {
        controlsShown_ = false;
        video_.setMouseCursor(juce::MouseCursor::NoCursor);
        resized();
    }
    idle_.set(showingFilm() && audio_.playing());
}
void Player::layoutTime() {
    const bool film = showingFilm();
    const int left = film ? next_.getRight() + 8 : wide() ? 24 : 16, middle = getHeight() - barHeight() / 2;
    const auto font = juce::Font(juce::FontOptions(film ? 18.0f : wide() ? 32.0f : 24.0f, juce::Font::bold));
    // Sized for the widest digits, so the remaining time does not shake while playing.
    const auto widest = juce::String::repeatedString("0", position_.getText().length() - 1);
    position_.setFont(font);
    position_.setBounds(left, middle - 22, juce::GlyphArrangement::getStringWidthInt(font, widest) + (wide() && !film ? 16 : 12), 44);
    if (!film) remaining_.setBounds(position_.getRight() + 4, middle - 20, 72, 44);
}
void Player::choose(bool folder) {
    chooser_ = std::make_unique<juce::FileChooser>(folder ? "Agregar carpeta" : "Abrir archivos", lastFolder_, folder ? "" : extensions);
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
    if (incoming.empty()) { notify(u8"No se encontró audio ni video en esa selección", true); return; }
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
    film_ = file.existsAsFile() && !isAudioFile(file);
    preferWave(false);
    video_.clear();
    if (!file.existsAsFile()) {
        audio_.close();
        stopWave();
        wave_.setWave({});
        wave_.setStatus(u8"No se encuentra este archivo.\nSi está en un disco externo, conectalo y dale a reproducir.");
    } else {
        if (!audio_.open(file.getFullPathName().toStdString(), autoplay, film_)) notify("No se pudo abrir " + file.getFileName(), true);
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
    film_ = false;
    video_.clear();
    resized();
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
    worker_ = std::jthread([result = result_, file, cache, film = film_](std::stop_token stop) {
        auto data = std::make_shared<Waveform>();
        std::string error;
        if (!readCache(cache.getFullPathName().toStdString(), *data)) {
            *data = decodeWaveform(file.getFullPathName().toStdString(), stop, error);
            // The sound of a long film would push dozens of songs out of the cache.
            if (!stop.stop_requested() && error.empty() && !(film && data->seconds() > 1800) && writeCache(cache.getFullPathName().toStdString(), *data))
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
    if (!event.missingDecoder.empty())
        notify("Falta un decodificador: " + juce::String::fromUTF8(event.missingDecoder.c_str()) + juce::String(u8". Instalá gstreamer1.0-plugins-bad."), true);
    else if (!event.error.empty()) notify(juce::String::fromUTF8(event.error.c_str()), true);
    // In a film, tags also name single tracks ("Stereo"); its file name says more.
    if (!event.title.empty() && !film_) title_.setText(juce::String::fromUTF8(event.title.c_str()), juce::dontSendNotification);
    if (!event.artist.empty() && !film_) { artistName_ = juce::String::fromUTF8(event.artist.c_str()); showArtist(); }
    if (event.ended) advance(1, true);
    if (result_) {
        std::lock_guard lock(result_->mutex);
        if (result_->ready) {
            if (result_->error.isNotEmpty() && film_) wave_.setStatus("Este video no tiene sonido para mostrar.");
            else if (result_->error.isNotEmpty()) wave_.setStatus("Forma de onda no disponible: " + result_->error);
            else wave_.setWave(result_->wave);
            result_->ready = false;
        }
    }
    const double position = current_ >= 0 ? audio_.position() : 0;
    const double duration = current_ >= 0 ? audio_.duration() : 0;
    updateFilm();
    wave_.setDuration(duration, film_);
    wave_.setPosition(position, audio_.playing());
    const auto now = timeText(position);
    const bool resized = now.length() != position_.getText().length();
    position_.setText(now, juce::dontSendNotification);
    if (resized) this->resized(); // Under a film the waveform moves too.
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
    showControls();
    const auto letter = key.getModifiers().isAnyModifierKeyDown() ? juce::juce_wchar() : key.getTextCharacter();
    if (letter == 'f') { toggleFullscreen(); return true; }
    if (letter == 'v' && film_) { preferWave(!preferWave_); return true; }
    if (letter == 's' && film_) {
        const int count = static_cast<int>(audio_.subtitleTracks().size()), next = audio_.subtitleTrack() + 1;
        if (count > 0) setSubtitles(next < count ? next : -1);
        else notify(u8"Este video no tiene subtítulos");
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::escapeKey && fullscreenOn_) { toggleFullscreen(); return true; }
    if (key.getKeyCode() == juce::KeyPress::upKey) { changeVolume(5); return true; }
    if (key.getKeyCode() == juce::KeyPress::downKey) { changeVolume(-5); return true; }
    if (key.getKeyCode() == juce::KeyPress::spaceKey) { togglePlay(); return true; }
    if (key.getKeyCode() == juce::KeyPress::leftKey) { seekTo(audio_.position() - 5); return true; }
    if (key.getKeyCode() == juce::KeyPress::rightKey) { seekTo(audio_.position() + 5); return true; }
    if (key.getModifiers().isCtrlDown() && (key.getKeyCode() == 'O' || key.getTextCharacter() == 'o')) { choose(false); return true; }
    if (letter == 'b') { libraryButton_.onClick(); return true; }
    if (letter == 'c') { queueButton_.onClick(); return true; }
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
bool Player::runFilmSmokeStep(int step, const juce::File& film, const juce::File& screenshot) {
    const auto capture = [&](const juce::String& suffix) {
        tooltips_.hideTip();
        juce::MemoryOutputStream bytes;
        juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), bytes);
        screenshot.getSiblingFile(screenshot.getFileNameWithoutExtension() + suffix + ".png").replaceWithData(bytes.getData(), bytes.getDataSize());
    };
    const auto everySize = [&] {
        const auto size = getBounds();
        bool sound = true;
        for (int width = 720; width <= 1600; width += 40) {
            for (const auto panel : {Panel::none, Panel::queue}) { setSize(width, 420 + (width - 720) / 2); showPanel(panel); sound = sound && layoutIsSound() && (!showingFilm() || wave_.getWidth() >= 150); }
        }
        showPanel(Panel::none);
        setBounds(size);
        return sound;
    };
    if (step == 0) {
        followWindow_ = false; // The test display has no window manager to grant full screen.
        volume_.setValue(0, juce::sendNotificationSync);
        openPaths({film.getFullPathName()});
        showPanel(Panel::none);
        return showingFilm() && video_.isVisible();
    }
    if (step == 1) {
        const bool playing = title_.getText() == film.getFileNameWithoutExtension() && audio_.playing() && audio_.position() > .1 && video_.hasPicture() && hasTracks_;
        const bool sized = audio_.video().videoSize().width > 0 && wave_.getHeight() <= 44 && wave_.getBounds().getCentreY() == play_.getBounds().getCentreY() && video_.getBottom() <= wave_.getY();
        audio_.play(false);
        wave_.onSeek(2.5);
        return playing && sized && everySize();
    }
    if (step == 2) {
        const bool sought = std::abs(audio_.position() - 2.5) < .1 && std::abs(audio_.video().frameTime() - 2.5) < .1 && audio_.subtitle().size() > 0;
        capture("");
        view_.onClick();
        const bool wave = !video_.isVisible() && wave_.getHeight() > 200 && zoomIn_.isVisible() && result_ && result_->wave && everySize();
        capture("-wave");
        view_.onClick();
        fullscreenOn_ = true;
        audio_.play(true);
        lastActivity_ = juce::Time::getMillisecondCounter() - 5000;
        resized();
        return sought && wave && video_.isVisible() && video_.getBounds() == getLocalBounds();
    }
    if (step == 3) {
        const bool hidden = !controlsShown_ && !play_.isVisible() && !bar_.isVisible();
        capture("-theatre");
        audio_.play(false);
        showControls();
        return hidden;
    }
    const bool shown = controlsShown_ && play_.isVisible() && bar_.isVisible() && getComponentAt(wave_.getBounds().getCentre()) == &wave_ && layoutIsSound();
    capture("-theatre-controls");
    fullscreenOn_ = false;
    resized();
    const bool restored = title_.isVisible() && layoutIsSound();
    clearQueue();
    return shown && restored && !video_.isVisible() && !fullscreen_.isVisible() && layoutIsSound();
}
// Every visible control fits in the window and none covers another.
bool Player::layoutIsSound() const {
    std::vector<const juce::Component*> shown;
    for (const auto* child : getChildren()) if (child->isVisible() && child != &notice_ && child != &tooltips_ && child != &bar_ && !(theatre() && child == &video_)) shown.push_back(child);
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
