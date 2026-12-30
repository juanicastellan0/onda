#include "Audio.hpp"
#include "PlayOrder.hpp"
#include "SingleInstance.hpp"
#include "Waveform.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <numbers>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <unistd.h>

using namespace onda;
namespace fs = std::filesystem;
void require(bool condition, const std::string& text) { if (!condition) throw std::runtime_error(text); }
template<class Predicate> bool waitFor(Predicate test, int milliseconds = 3000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    do { if (test()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    while (std::chrono::steady_clock::now() < deadline);
    return false;
}
void render(const fs::path& file, const std::string& encoder, double hz = 440) {
    const std::string description = "audiotestsrc wave=sine freq=" + std::to_string(hz) +
        " num-buffers=400 samplesperbuffer=480 ! audio/x-raw,rate=48000,channels=2 ! audioconvert ! " + encoder + " ! filesink location=\"" + file.string() + "\"";
    GError* error = nullptr;
    auto* pipeline = gst_parse_launch(description.c_str(), &error);
    require(!error && pipeline, "fixture pipeline: " + std::string(error ? error->message : "null"));
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    auto* bus = gst_element_get_bus(pipeline);
    auto* message = gst_bus_timed_pop_filtered(bus, 10 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    const bool ok = message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS;
    if (message) gst_message_unref(message);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(bus); gst_object_unref(pipeline);
    require(ok, "fixture generation: " + file.string());
}
void waveformTests(const fs::path& directory) {
    for (const auto [hz, band] : {std::pair{60., 0}, {700., 1}, {7000., 2}}) {
        std::vector<float> samples(Waveform::rate);
        for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = static_cast<float>(0.8 * std::sin(2 * std::numbers::pi * hz * i / Waveform::rate));
        WaveformBuilder builder;
        // Deliberately irregular chunks cross point boundaries.
        builder.append(samples.data(), 137);
        builder.append(samples.data() + 137, samples.size() - 137);
        auto wave = builder.finish();
        require(wave.frames == samples.size() && wave.points.size() == 500, "500 waveform points per second with exact frame count");
        const auto& p = wave.points[250];
        const float bands[] = {p.low, p.mid, p.high};
        require(bands[band] > bands[(band + 1) % 3] * 5 && bands[band] > bands[(band + 2) % 3] * 5, "frequency-band colour at " + std::to_string(hz));
        float peak = 0;
        for (const auto& point : wave.points) peak = std::max(peak, point.peak);
        require(peak > .79f && peak < .81f, "peak preserves amplitude");
        const auto cache = directory / "wave.owf";
        require(writeCache(cache, wave), "cache write");
        Waveform reread;
        require(readCache(cache, reread) && reread.frames == wave.frames && reread.points[250].low == p.low && !reread.levels.empty(), "cache roundtrip rebuilds drawing levels");
        {
            std::fstream oldCache(cache, std::ios::in | std::ios::out | std::ios::binary);
            oldCache.write("ONDAW002", 8);
        }
        require(!readCache(cache, reread), "old low-resolution cache is regenerated");
        std::ofstream(cache, std::ios::trunc) << "broken";
        require(!readCache(cache, reread), "corrupt cache rejected");
    }
    WaveformBuilder empty;
    require(empty.finish().points.empty(), "empty waveform");
    WaveformBuilder stereo;
    const float opposite[] = {.8f, -.8f, -.8f, .8f};
    stereo.appendStereo(opposite, 2);
    const auto stereoWave = stereo.finish();
    require(stereoWave.frames == 2 && stereoWave.points[0].peak > .79f, "antiphase stereo retains its peaks");
    std::vector<float> transients(480);
    transients[96] = .9f;
    transients[288] = .7f;
    WaveformBuilder transientBuilder;
    transientBuilder.append(transients.data(), transients.size());
    const auto detailed = transientBuilder.finish();
    require(detailed.points.size() == 10 && detailed.points[2].peak == .9f && detailed.points[6].peak == .7f && detailed.points[4].peak == 0,
        "transients eight milliseconds apart remain separate");
    require(detailed.levels.back().size() == 1 && detailed.levels.back()[0].peak == .9f, "coarse overview preserves the strongest transient");
    for (double position : {0., .1, 5., 9.9, 10.}) {
        const auto view = centredView(position, 8, 10);
        require(std::abs(view.start + view.length / 2 - position) < 1e-9, "playhead stays centred at start, middle and end");
        const auto zoom = zoomCentredView(view, .5, position, 10);
        require(zoom.length == 4 && std::abs(zoom.start + zoom.length / 2 - position) < 1e-9, "zoom keeps the playhead centred");
    }
    require(centredView(0, 8, 10).start == -4, "start has empty time before the track");
    require(centredView(10, 8, 10).start + 8 == 14, "end has empty time after the track");
    require(centredView(5, .0001, 10).length == .1, "zoom reveals a tenth of a second");
}
void playbackTests(const fs::path& directory, bool real) {
    const auto fixture = directory / "fixture.wav";
    render(fixture, "wavenc");
    Audio audio(!real);
    audio.setVolume(0);
    require(audio.open(fixture.string(), false), "open paused");
    require(waitFor([&] { auto event = audio.poll(); require(event.error.empty(), event.error); return audio.duration() > 3.9; }), "duration discovered");
    require(!audio.playing() && audio.position() < .01, "paused startup");
    audio.play(true);
    require(waitFor([&] { audio.poll(); return audio.position() > .15; }), "play advances position");
    audio.play(false);
    waitFor([&] { audio.poll(); return true; });
    require(audio.seek(1.25), "seek accepted");
    require(waitFor([&] { audio.poll(); return std::abs(audio.position() - 1.25) < .1; }), "seek reaches timestamp");
    require(!audio.setOutput("nonexistent-output"), "unknown output rejected");
    for (const auto& output : audio.outputs()) {
        require(audio.setOutput(output.id), "switch output " + output.name);
        require(waitFor([&] { auto event = audio.poll(); require(event.error.empty(), event.error); return std::abs(audio.position() - 1.25) < .1; }), "output switch preserves paused position");
        require(!audio.playing(), "output switch preserves pause");
        audio.play(true);
        require(waitFor([&] { audio.poll(); return audio.position() > 1.4; }), "new output plays");
        if (real) require(!audio.currentDevice().empty(), "real output has a routed PulseAudio device");
        audio.play(false);
        audio.seek(1.25);
        waitFor([&] { audio.poll(); return std::abs(audio.position() - 1.25) < .1; });
    }
    require(audio.setOutput(""), "switch back to system output");
    require(waitFor([&] { audio.poll(); return std::abs(audio.position() - 1.25) < .1; }), "default output retains position");
    audio.seek(3.7);
    audio.play(true);
    require(waitFor([&] { auto event = audio.poll(); require(event.error.empty(), event.error); return event.ended; }), "EOS delivered");
    require(!audio.playing(), "EOS resets play state");
    require(audio.seek(1), "seek after the end");
    require(waitFor([&] { audio.poll(); return std::abs(audio.position() - 1) < .1; }), "seek after the end reaches timestamp");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    audio.poll();
    require(!audio.playing() && std::abs(audio.position() - 1) < .1, "seek after the end stays paused");
    audio.play(true);
    require(waitFor([&] { audio.poll(); return audio.position() > 1.2; }), "playback resumes after the end");
    audio.close();
    audio.play(true);
    require(!audio.isOpen() && !audio.playing() && audio.position() == 0, "closed player stays silent");
    require(audio.open((directory / "missing.mp3").string(), true) == false || waitFor([&] { return !audio.poll().error.empty(); }), "missing file yields error");
    require(audio.open(fixture.string(), false), "recover after bad file");
    require(waitFor([&] { audio.poll(); return audio.duration() > 3.9; }), "valid file recovers");
}
// Four seconds of sound with a picture that is red at first and blue after two seconds.
void renderFilm(const fs::path& file, const std::string& encoder, const std::string& muxer) {
    const std::string half = "num-buffers=50 ! video/x-raw,width=320,height=180,framerate=25/1 ! c.";
    const std::string description = "concat name=c ! videoconvert ! " + encoder + " ! queue ! m. "
        "videotestsrc pattern=red " + half + " videotestsrc pattern=blue " + half +
        " audiotestsrc num-buffers=400 samplesperbuffer=480 ! audio/x-raw,rate=48000,channels=2 ! audioconvert ! opusenc ! queue ! m. " +
        muxer + " name=m ! filesink location=\"" + file.string() + "\"";
    GError* error = nullptr;
    auto* pipeline = gst_parse_launch(description.c_str(), &error);
    require(!error && pipeline, "film pipeline: " + std::string(error ? error->message : "null"));
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    auto* bus = gst_element_get_bus(pipeline);
    auto* message = gst_bus_timed_pop_filtered(bus, 10 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    const bool ok = message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS;
    if (message) gst_message_unref(message);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(bus); gst_object_unref(pipeline);
    require(ok, "film generation: " + file.string());
}
// Writes a quarter turn into the display matrix of the first MP4 track, as phones do.
void turnFilm(const fs::path& file) {
    std::fstream film(file, std::ios::in | std::ios::out | std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(film)), {});
    using namespace std::string_literals;
    const auto one = "\0\1\0\0"s, zero = "\0\0\0\0"s, minusOne = "\xff\xff\0\0"s, last = "\x40\0\0\0"s, height = "\0\xb4\0\0"s;
    const auto matrix = bytes.find(one + zero + zero + zero + one + zero + zero + zero + last, bytes.find("tkhd"));
    require(matrix != std::string::npos, "display matrix");
    film.clear();
    film.seekp(static_cast<std::streamoff>(matrix));
    film << zero + one + zero + minusOne + zero + zero + height + zero + last;
}
void videoTests(const fs::path& directory) {
    struct Seen { VideoSize size; int blue{}, red{}; };
    Audio audio(true);
    audio.setVolume(0);
    Seen seen;
    const auto look = [&] {
        auto event = audio.poll();
        require(event.error.empty(), event.error);
        return audio.video().readFrame([&](const std::uint8_t* pixels, VideoSize size, int stride) {
            const auto* middle = pixels + stride * (size.height / 2) + 3 * (size.width / 2);
            seen = {size, middle[0], middle[2]};
        });
    };
    const auto red = [&] { return seen.red > 150 && seen.blue < 90; };
    const auto blue = [&] { return seen.blue > 150 && seen.red < 90; };
    for (const auto& [name, encoder, muxer] : {std::tuple{"film.mp4", "x264enc speed-preset=ultrafast", "mp4mux"}, {"film.webm", "vp8enc deadline=1", "webmmux"}, {"film.mkv", "x264enc speed-preset=ultrafast", "matroskamux"}}) {
        const auto film = directory / name;
        renderFilm(film, encoder, muxer);
        seen = {};
        audio.video().setViewSize({640, 640});
        require(audio.open(film.string(), false, true), std::string("open ") + name);
        require(waitFor([&] { look(); return seen.size.width > 0 && audio.loaded(); }), std::string("paused first frame ") + name);
        require(audio.video().videoSize() == VideoSize{320, 180} && seen.size == VideoSize{640, 360} && red(), std::string("scaled to the view ") + name);
        require(audio.duration() > 3.8 && audio.duration() < 4.3, std::string("film duration ") + name);
        audio.seek(1);
        for (double target = 1; target <= 3; target += .1) audio.seek(target); // Dragging.
        audio.seek(3);
        require(std::abs(audio.position() - 3) < .01, "position follows the pointer while seeking");
        require(waitFor([&] { look(); return blue() && std::abs(audio.video().frameTime() - 3) < .1; }), std::string("last seek wins ") + name);
        require(!audio.playing(), "seeking a paused film keeps it paused");
        audio.seek(.2);
        require(waitFor([&] { look(); return red(); }), std::string("seek back ") + name);
        audio.video().setViewSize({160, 160});
        audio.refreshFrame();
        require(waitFor([&] { look(); return seen.size == VideoSize{160, 90}; }), "paused frame follows the view size");
        audio.play(true);
        require(waitFor([&] { look(); return blue(); }, 6000), std::string("film plays ") + name);
        require(std::abs(audio.video().frameTime() - audio.position()) < .25, "picture and sound together");
        audio.seek(3.8);
        bool ended = false;
        require(waitFor([&] { ended = ended || audio.poll().ended; return ended; }, 4000), std::string("film ends ") + name);
        std::string error;
        require(decodeWaveform(film.string(), {}, error).seconds() > 3.8 && error.empty(), std::string("film waveform ") + name + error);
        std::cout << "PASS film " << name << std::endl;
    }
    // Phones store upright video lying down plus a rotation.
    const auto phone = directory / "phone.mp4";
    {
        const auto mute = directory / "mute.mp4";
        GstElement* render = gst_parse_launch(("videotestsrc num-buffers=50 ! x264enc speed-preset=ultrafast ! mp4mux ! filesink location=" + mute.string()).c_str(), nullptr);
        gst_element_set_state(render, GST_STATE_PLAYING);
        GstBus* bus = gst_element_get_bus(render);
        if (GstMessage* done = gst_bus_timed_pop_filtered(bus, 10 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR))) gst_message_unref(done);
        gst_object_unref(bus);
        gst_element_set_state(render, GST_STATE_NULL);
        gst_object_unref(render);
        std::string error;
        const auto start = std::chrono::steady_clock::now();
        require(decodeWaveform(mute.string(), {}, error).points.empty() && !error.empty(), "film without sound has no waveform");
        require(std::chrono::steady_clock::now() - start < std::chrono::seconds(5), "a film without sound is noticed at once");
    }
    renderFilm(phone, "x264enc speed-preset=ultrafast", "mp4mux");
    turnFilm(phone);
    seen = {};
    audio.video().setViewSize({640, 640});
    audio.open(phone.string(), false, true);
    require(waitFor([&] { look(); return seen.size == VideoSize{360, 640}; }) && audio.video().videoSize() == VideoSize{180, 320}, "rotated video stands upright");
    // Subtitles beside the film are found, and can be turned off.
    {
        std::ofstream subtitles(directory / "phone.es.srt");
        for (int i = 0; i < 4; ++i) subtitles << i + 1 << "\n00:00:0" << i << ",000 --> 00:00:0" << i << ",900\nPrimera línea de diálogo\n\n";
    }
    audio.open(phone.string(), false, true);
    require(waitFor([&] { look(); return audio.loaded() && audio.subtitleTracks().size() == 1 && audio.subtitleTrack() == 0; }), "subtitle file");
    require(waitFor([&] { audio.poll(); return audio.subtitle() == "Primera línea de diálogo"; }), "subtitle text at the start");
    audio.seek(1.95); // Between two lines.
    require(waitFor([&] { audio.poll(); return std::abs(audio.video().frameTime() - 1.95) < .05; }) && audio.subtitle().empty(), "no text between subtitles");
    audio.seek(2.5);
    require(waitFor([&] { audio.poll(); return !audio.subtitle().empty(); }), "subtitle after a seek");
    // Redrawing the paused picture right after a seek must not undo it, nor lose the text.
    for (const double target : {.5, 3.4, 1.5, 2.6, .3}) {
        audio.seek(target);
        for (int i = 0; i < 4; ++i) { audio.poll(); audio.refreshFrame(); std::this_thread::sleep_for(std::chrono::milliseconds(30)); }
        require(waitFor([&] { audio.poll(); return std::abs(audio.video().frameTime() - target) < .05; }) && std::abs(audio.position() - target) < .05 && !audio.subtitle().empty(), "seek and redraw while paused");
    }
    audio.setSubtitleTrack(-1);
    require(audio.subtitleTrack() == -1 && audio.subtitle().empty(), "subtitles off");
    audio.setSubtitleTrack(0);
    require(audio.subtitleTrack() == 0 && !audio.subtitle().empty(), "subtitles on again");
    audio.setSubtitleTrack(-1);
    require(Subtitles::plainText("<i>Tom &amp; Ana</i> &lt;3<br/>R&B") == "Tom & Ana <3\nR&B", "subtitle markup");
    // Sound files never open the picture path.
    audio.open((directory / "format.mp3").string(), false);
    require(waitFor([&] { audio.poll(); return audio.loaded(); }) && audio.video().videoSize() == VideoSize{}, "music has no picture");
}
void decodeTests(const fs::path& directory) {
    for (const auto& [extension, encoder] : {
        std::pair{"wav", "wavenc"}, {"flac", "flacenc"}, {"mp3", "lamemp3enc"},
        {"ogg", "vorbisenc ! oggmux"}, {"opus", "opusenc ! oggmux"}, {"m4a", "avenc_aac ! aacparse ! mp4mux"}}) {
        const auto path = directory / (std::string("format.") + extension);
        render(path, encoder);
        std::string error;
        auto wave = decodeWaveform(path.string(), {}, error);
        require(error.empty(), std::string("decode ") + extension + ": " + error);
        require(wave.seconds() > 3.8 && wave.seconds() < 4.2 && wave.points.size() > 240, std::string("decoded duration/peaks ") + extension);
        std::cout << "PASS format " << extension << " (" << wave.seconds() << "s)\n";
    }
    std::string error;
    auto invalid = directory / "invalid.mp3";
    std::ofstream(invalid) << "this is not audio";
    auto result = decodeWaveform(invalid.string(), {}, error);
    require(!error.empty() && result.points.empty(), "invalid audio produces actionable error");
    std::stop_source cancelled;
    cancelled.request_stop();
    error.clear();
    require(decodeWaveform((directory / "format.flac").string(), cancelled.get_token(), error).points.empty(), "cancelled waveform exits");
}
void playOrderTests() {
    PlayOrder order(1);
    order.reset(3);
    std::vector<int> heard{3};
    for (int i = 0; i < 9; ++i) heard.push_back(order.next(10, false));
    require(std::set<int>(heard.begin(), heard.end()).size() == 10, "shuffle plays every track once");
    require(order.next(10, false) == -1, "shuffle ends when everything played");
    require(order.previous() == heard[8] && order.previous() == heard[7], "previous retraces the shuffle");
    require(order.next(10, false) == heard[8], "next goes forward again after previous");
    require(order.next(10, false) == heard[9] && order.next(10, true) != heard[9], "a new round does not repeat the last track");
    order.reset(0);
    order.jumped(2);
    order.jumped(5);
    order.removed(2);
    require(order.previous() == 0 && order.previous() == -1, "removed tracks leave the trail");
    require(order.next(5, false) == 4, "rows after a removed track shift");
    order.reset(0);
    require(order.next(1, false) == -1 && order.next(1, true) == 0, "single track");
    order.removed(0);
    require(order.previous() == -1 && order.next(2, false) >= 0, "empty trail");
}
void pruneTests(const fs::path& directory) {
    const auto folder = directory / "prune";
    fs::create_directories(folder);
    const auto now = fs::file_time_type::clock::now();
    for (int i = 0; i < 4; ++i) {
        const auto path = folder / (std::to_string(i) + ".owf");
        std::ofstream(path) << std::string(100, 'x');
        fs::last_write_time(path, now - std::chrono::hours(10 - i));
    }
    std::ofstream(folder / "other.txt") << std::string(500, 'x');
    pruneCache(folder, 400);
    require(fs::exists(folder / "0.owf"), "cache within the limit is kept");
    pruneCache(folder, 250);
    require(!fs::exists(folder / "0.owf") && !fs::exists(folder / "1.owf") && fs::exists(folder / "2.owf") && fs::exists(folder / "3.owf"), "oldest waveforms go first");
    pruneCache(folder, 0);
    require(fs::exists(folder / "3.owf") && fs::exists(folder / "other.txt"), "newest waveform and unrelated files stay");
    pruneCache(directory / "missing", 0);
}
void singleInstanceTests(const fs::path& directory) {
    std::mutex mutex;
    std::vector<SingleInstance::Paths> received;
    const auto handler = [&](SingleInstance::Paths paths) { std::lock_guard lock(mutex); received.push_back(std::move(paths)); };
    const auto claim = [&](const SingleInstance::Paths& paths) { return SingleInstance(directory).claim(paths, handler); };
    using Role = SingleInstance::Role;
    // A stale socket from a crash must not block startup.
    std::ofstream(directory / "onda.sock") << "stale";
    {
        SingleInstance primary(directory);
        require(primary.claim({}, handler) == Role::primary, "first launch is the primary instance");
        const SingleInstance::Paths tricky{"/m/Canción con espacios.mp3", "/m/dos  \"comillas\"\n.wav"};
        require(claim(tricky) == Role::forwarded && claim({}) == Role::forwarded, "later launches are forwarded");
        const SingleInstance::Paths many(10000, std::string(200, 'x'));
        require(claim(many) == Role::forwarded, "large selections are forwarded");
        std::lock_guard lock(mutex);
        require(received.size() == 3 && received[0] == tricky && received[1].empty() && received[2] == many, "paths arrive intact and in order");
    }
    require(claim({"/m/a.wav"}) == Role::primary, "closing the primary releases the instance");
}
int main(int argc, char** argv) {
    gst_init(nullptr, nullptr);
    const fs::path directory = fs::temp_directory_path() / ("onda-tests-" + std::to_string(getpid()));
    fs::create_directories(directory);
    try {
        playOrderTests();
        pruneTests(directory);
        singleInstanceTests(directory);
        waveformTests(directory);
        decodeTests(directory);
        videoTests(directory);
        playbackTests(directory, argc > 1 && std::string(argv[1]) == "--real-output");
        std::cout << "PASS shuffle order, cache limit, single instance, waveform, cache, zoom, decoding, play/pause, seek, device switching, EOS, recovery, video\n";
        fs::remove_all(directory);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << " (fixtures: " << directory << ")\n";
        return 1;
    }
}
