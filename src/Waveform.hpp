#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

namespace onda {
struct Point { float peak{}, low{}, mid{}, high{}; };
struct Waveform {
    static constexpr int rate = 24000;
    static constexpr int framesPerPoint = 48; // 500 points/sec: one peak every 2 ms.
    std::uint64_t frames{};
    std::vector<Point> points;
    // Coarser levels (highest peak, average bands) keep drawing proportional to screen width.
    std::vector<std::vector<Point>> levels;
    void buildLevels();
    double seconds() const { return static_cast<double>(frames) / rate; }
};
struct View { double start{}, length{}; };
View centredView(double position, double length, double total);
View zoomCentredView(View view, double factor, double position, double total);

// Streaming adaptation of NeoBox's LR4 crossover overview (150 Hz / 2.5 kHz).
class WaveformBuilder {
public:
    WaveformBuilder();
    void append(const float* samples, std::size_t count);
    void appendStereo(const float* interleaved, std::size_t frames);
    Waveform finish();
private:
    struct Biquad {
        double b0{}, b1{}, b2{}, a1{}, a2{}, s1{}, s2{};
        Biquad(double hz, bool high);
        double process(double x);
    };
    struct Crossover {
        Biquad a, b;
        Crossover(double hz, bool high) : a(hz, high), b(hz, high) {}
        double process(double x) { return b.process(a.process(x)); }
    };
    Crossover low_, rest_, mid_, high_;
    Waveform data_;
    int count_{};
    double peak_{}, lowSum_{}, midSum_{}, highSum_{};
    void flush();
    void appendFrame(double mono, double peak);
};

Waveform decodeWaveform(const std::string& path, std::stop_token stop, std::string& error);
bool writeCache(const std::filesystem::path& path, const Waveform& wave);
bool readCache(const std::filesystem::path& path, Waveform& wave);
// Delete the least recently used waveforms until the folder fits. They can always be rebuilt.
void pruneCache(const std::filesystem::path& folder, std::uintmax_t maximumBytes);
} // namespace onda
