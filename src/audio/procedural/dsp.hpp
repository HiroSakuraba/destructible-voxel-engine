#pragma once

// DSP building blocks private to the procedural sound models.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace dve::audio::procedural {

inline constexpr double kPi = std::numbers::pi_v<double>;
inline constexpr double kTau = 2.0 * kPi;

[[nodiscard]] inline double clamp01(double x) noexcept { return std::clamp(x, 0.0, 1.0); }
[[nodiscard]] inline double lerp(double a, double b, double t) noexcept { return a + (b - a) * t; }
[[nodiscard]] inline double decibels(double db) noexcept { return std::pow(10.0, db * 0.05); }
[[nodiscard]] inline double smooth01(double x) noexcept { x = clamp01(x); return x * x * (3.0 - 2.0 * x); }

struct Rng {
    std::uint64_t state{0x9E3779B97F4A7C15ULL};

    void seed(std::uint64_t value) noexcept {
        // SplitMix64 finalizer: neighbouring seeds must give unrelated streams.
        value += 0x9E3779B97F4A7C15ULL;
        value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
        state = value ^ (value >> 31U);
        if (state == 0U) state = 0x9E3779B97F4A7C15ULL;
    }
    std::uint64_t next() noexcept {
        state ^= state >> 12U;
        state ^= state << 25U;
        state ^= state >> 27U;
        return state * 0x2545F4914F6CDD1DULL;
    }
    double uniform() noexcept { return static_cast<double>(next() >> 11U) * (1.0 / 9007199254740992.0); }
    double white() noexcept { return uniform() * 2.0 - 1.0; }
    double range(double low, double high) noexcept { return low + (high - low) * uniform(); }
    double gauss() noexcept { return white() + white() + white(); } // unit variance
    double exponential() noexcept { return -std::log(1.0 - uniform()); }
    // Loudness of events scattered evenly over a plane around the listener: many faint, few loud.
    double scattered() noexcept { return std::min(8.0, 1.0 / std::sqrt(uniform() + 1.0e-4)) * 0.5; }
};

struct Pink {
    double b0{}, b1{}, b2{};
    double tick(double white) noexcept {
        b0 = 0.99765 * b0 + white * 0.0990460;
        b1 = 0.96300 * b1 + white * 0.2965164;
        b2 = 0.57000 * b2 + white * 1.0526913;
        return (b0 + b1 + b2 + white * 0.1848) * 0.30;
    }
};

struct OnePole {
    double k{1.0}, y{};
    void cutoff(double hz, double rate) noexcept { k = 1.0 - std::exp(-kTau * std::clamp(hz, 0.01, rate * 0.49) / rate); }
    double low(double x) noexcept { y += k * (x - y); return y; }
    double high(double x) noexcept { return x - low(x); }
};

// Topology-preserving state-variable filter: stays stable while its cutoff is modulated.
struct Svf {
    double g{}, r{1.0}, h{1.0}, s1{}, s2{}, lowOut{}, bandOut{}, highOut{};
    void set(double hz, double q, double rate) noexcept {
        g = std::tan(kPi * std::clamp(hz, 5.0, rate * 0.45) / rate);
        r = 1.0 / std::max(0.3, q);
        h = 1.0 / (1.0 + g * (g + r));
    }
    void tick(double x) noexcept {
        highOut = (x - (r + g) * s1 - s2) * h;
        bandOut = g * highOut + s1;
        s1 = g * highOut + bandOut;
        lowOut = g * bandOut + s2;
        s2 = g * bandOut + lowOut;
    }
    double low(double x) noexcept { tick(x); return lowOut; }
    double high(double x) noexcept { tick(x); return highOut; }
    // Unity gain at the centre frequency.
    double band(double x) noexcept { tick(x); return bandOut * r; }
};

// Decaying rotation: a damped mode whose tuning may change without blowing up. An impulse of
// height 1 gives a sine that starts at zero with amplitude 1.
struct Mode {
    double re{}, im{}, c{}, s{};
    void set(double hz, double decayPerSecond, double rate) noexcept {
        const double w = kTau * hz / rate;
        const double radius = std::exp(-decayPerSecond / rate);
        c = radius * std::cos(w);
        s = radius * std::sin(w);
    }
    double tick(double x) noexcept {
        const double a = re + x;
        re = a * c - im * s;
        im = a * s + im * c;
        return im;
    }
    [[nodiscard]] double energy() const noexcept { return re * re + im * im; }
    void flush() noexcept { if (energy() < 1.0e-18) re = im = 0.0; }
};

class Delay {
public:
    void allocate(double samples) {
        std::size_t size = 16;
        while (static_cast<double>(size) < samples + 4.0) size *= 2U;
        data_.assign(size, 0.0F);
        mask_ = size - 1U;
    }
    void write(double x) noexcept { data_[position_++ & mask_] = static_cast<float>(x); }
    [[nodiscard]] double read(double delay) const noexcept {
        delay = std::clamp(delay, 1.0, static_cast<double>(mask_ - 1U));
        const auto whole = static_cast<std::size_t>(delay);
        const double fraction = delay - static_cast<double>(whole);
        const double a = static_cast<double>(data_[(position_ - whole) & mask_]);
        const double b = static_cast<double>(data_[(position_ - whole - 1U) & mask_]);
        return a + (b - a) * fraction;
    }
private:
    std::vector<float> data_;
    std::size_t mask_{};
    std::size_t position_{};
};

// Turbulent gusting: independent random walks at three time scales, so it never repeats.
struct Gust {
    std::array<double, 3> value{};
    // Unit-variance output; call once per control block.
    double tick(Rng& rng, double hertz, double seconds) noexcept {
        double sum{};
        double weight = 0.75, rate = hertz;
        for (double& v : value) {
            const double keep = std::exp(-kTau * rate * seconds);
            v = v * keep + rng.gauss() * std::sqrt(1.0 - keep * keep);
            sum += v * weight;
            weight *= 0.62;
            rate *= 3.7;
        }
        return sum;
    }
};

// Many tiny collisions: each grain rings one of a few resonances that keep being re-tuned, so
// dense textures stay cheap and never settle into one fixed filter colour.
struct GrainBank {
    static constexpr std::size_t kBands = 10;
    std::array<Mode, kBands> bands{};
    double centre{2000.0}, octaves{1.0}, decay{400.0}, rate{48000.0};
    std::size_t cursor{};

    void configure(double hz, double spreadOctaves, double milliseconds, double sampleRate) noexcept {
        centre = hz;
        octaves = spreadOctaves;
        decay = 6.9 / (std::max(0.05, milliseconds) * 0.001);
        rate = sampleRate;
    }
    void hit(Rng& rng, double amplitude) noexcept {
        Mode& mode = bands[cursor];
        cursor = (cursor + 1U) % kBands;
        const double hz = std::clamp(centre * std::exp2(octaves * 0.5 * rng.gauss()), 30.0, rate * 0.42);
        mode.set(hz, decay * std::sqrt(hz / centre), rate);
        mode.re += amplitude * (rng.uniform() < 0.5 ? -1.0 : 1.0);
    }
    double tick() noexcept {
        double sum{};
        for (Mode& mode : bands) sum += mode.tick(0.0);
        return sum;
    }
    void flush() noexcept { for (Mode& mode : bands) mode.flush(); }
    [[nodiscard]] double energy() const noexcept {
        double sum{};
        for (const Mode& mode : bands) sum += mode.energy();
        return sum;
    }
};

// Vibrating solid. Mode frequencies come from the shape's bending/longitudinal wave equations
// and size, thickness and speed of sound in the material; damping rises with frequency.
struct ModalBody {
    static constexpr std::size_t kModes = 32;
    struct Settings {
        int shape{};              // 0 bar, 1 plate, 2 block, 3 bell, 4 tube
        double size{0.3};         // metres
        double thickness{0.05};   // fraction of size
        double soundSpeed{4000.0};
        double damping{0.01};     // material loss factor
        double dampingTilt{};     // extra damping towards high frequencies
        double support{4.0};      // damping from whatever holds the object, 1/s
        double irregularity{0.02};
        double brightness{};      // dB per octave
        int modes{24};
        bool operator==(const Settings&) const = default;
    };
    std::array<Mode, kModes> modes{};
    std::array<double, kModes> gains{};
    std::array<double, kModes> detune{};
    std::array<double, kModes> strike{};
    Settings applied{};
    bool configured{};
    std::size_t count{};

    void roll_object(Rng& rng) noexcept {
        for (double& d : detune) d = rng.gauss();
        configured = false;
    }
    void roll_strike(Rng& rng, double position, double variation) noexcept {
        const double x = std::clamp(position + variation * 0.18 * rng.gauss(), 0.03, 0.97);
        for (std::size_t i = 0; i < kModes; ++i) {
            // Mode shapes at the contact point: a centre hit skips every other mode.
            const double shape = std::fabs(std::sin(kPi * x * static_cast<double>(i + 1U)));
            strike[i] = (0.12 + 0.88 * shape) * (1.0 + variation * 0.35 * rng.white());
        }
    }
    void configure(const Settings& settings, double rate) noexcept;
    double tick(double force) noexcept {
        double sum{};
        for (std::size_t i = 0; i < count; ++i) sum += modes[i].tick(force * strike[i]) * gains[i];
        return sum;
    }
    void flush() noexcept { for (Mode& mode : modes) mode.flush(); }
    [[nodiscard]] double energy() const noexcept {
        double sum{};
        for (std::size_t i = 0; i < count; ++i) sum += modes[i].energy();
        return sum;
    }
};

// Broken pieces that scatter, fall and bounce. Sizes follow a power law; every piece has its own
// three modes and its own bounce sequence, which is what makes debris read as separate objects.
struct ShardPool {
    static constexpr std::size_t kShards = 40;
    struct Shard {
        bool active{};
        std::array<Mode, 3> modes{};
        std::array<double, 3> gains{};
        double velocity{}, bounce{}, wait{}, gap{};
        int bouncesLeft{};
    };
    std::array<Shard, kShards> shards{};
    int remaining{};
    int total{};
    double untilNext{};
    double spread{1.0}, hz{3000.0}, sizeRange{2.0}, ring{0.05}, restitution{0.4}, level{1.0};

    void start(Rng& rng, int pieces, double delaySeconds) noexcept;
    double tick(Rng& rng, double rate) noexcept;
    void flush() noexcept;
    [[nodiscard]] bool busy() const noexcept;
private:
    void spawn(Rng& rng, double rate) noexcept;
};

} // namespace dve::audio::procedural
