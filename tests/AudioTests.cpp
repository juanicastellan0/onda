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
        playbackTests(directory, argc > 1 && std::string(argv[1]) == "--real-output");
        std::cout << "PASS shuffle order, cache limit, single instance, waveform, cache, zoom, decoding, play/pause, seek, device switching, EOS, recovery\n";
        fs::remove_all(directory);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << " (fixtures: " << directory << ")\n";
        return 1;
    }
}
