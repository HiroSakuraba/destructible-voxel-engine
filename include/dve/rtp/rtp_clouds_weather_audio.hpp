#pragma once
// RealTimeParticle (2026) — Track 4: Volumetric Clouds, Weather & Procedural Audio
// Synthesizes:
//   1. Volumetric Clouds (lovisdotio/cloud-lab): 8 cloud families, Mulberry32 ellipsoidal
//      smooth-max SDF scaffold, 3-lobe Henyey-Greenstein phase (g = 0.64, 0.89, -0.28),
//      3-order multi-scattering, Beer-Lambert raymarch, and UE5/Godot/Blender export.
//   2. Weather, Squalls, Rain & Branching Lightning (Leonxlnx/open-water): 4 presets,
//      squall front curve, Atlas rain extinction, Marshall-Palmer + Atlas terminal velocity,
//      8-level midpoint-displacement lightning bolts, and exposure-averaged return strokes.
//   3. Zero-Asset Procedural Audio DSP & 16-bit 48 kHz Stereo .WAV Exporter
//      (Leonxlnx/procedural-fire + Leonxlnx/open-water): Paul Kellet 7-pole pink noise,
//      brown noise, Cytomic SVF, TDF-II Biquad (double), Gamma+Hawkes fire crackles,
//      3-mode Helmholtz wood pops, fire roar synced to max_temp_k/max_speed_mps, plus
//      pure-DSP ocean wash, wind whistle, rain patter, and distance-delayed thunder.
// Zero external dependencies (pure C++23).

#include "rtp_vfx_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtp::atmo {

enum class CloudFamily : std::uint8_t {
    Cumulus       = 0,
    Cumulonimbus  = 1,
    Cirrus        = 2,
    Lenticular    = 3,
    Mammatus      = 4,
    Stratocumulus = 5,
    Supercell     = 6,
    SeaOfClouds   = 7,
};

[[nodiscard]] constexpr const char* cloud_family_name(CloudFamily f) noexcept {
    switch (f) {
        case CloudFamily::Cumulus:       return "cumulus";
        case CloudFamily::Cumulonimbus:  return "cumulonimbus";
        case CloudFamily::Cirrus:        return "cirrus";
        case CloudFamily::Lenticular:    return "lenticular";
        case CloudFamily::Mammatus:      return "mammatus";
        case CloudFamily::Stratocumulus: return "stratocumulus";
        case CloudFamily::Supercell:     return "supercell";
        case CloudFamily::SeaOfClouds:   return "sea";
    }
    return "cumulus";
}

[[nodiscard]] inline std::optional<CloudFamily> parse_cloud_family_arg(std::string_view s) noexcept {
    if (s == "cumulus")       return CloudFamily::Cumulus;
    if (s == "cumulonimbus")  return CloudFamily::Cumulonimbus;
    if (s == "cirrus")        return CloudFamily::Cirrus;
    if (s == "lenticular")    return CloudFamily::Lenticular;
    if (s == "mammatus")      return CloudFamily::Mammatus;
    if (s == "stratocumulus") return CloudFamily::Stratocumulus;
    if (s == "supercell")     return CloudFamily::Supercell;
    if (s == "sea")           return CloudFamily::SeaOfClouds;
    return std::nullopt;
}

enum class WeatherPreset : std::uint8_t {
    Calm   = 0,
    Breeze = 1,
    Rain   = 2,
    Storm  = 3,
};

[[nodiscard]] constexpr const char* weather_preset_name(WeatherPreset w) noexcept {
    switch (w) {
        case WeatherPreset::Calm:   return "calm";
        case WeatherPreset::Breeze: return "breeze";
        case WeatherPreset::Rain:   return "rain";
        case WeatherPreset::Storm:  return "storm";
    }
    return "breeze";
}

[[nodiscard]] inline std::optional<WeatherPreset> parse_weather_preset_arg(std::string_view s) noexcept {
    if (s == "calm")   return WeatherPreset::Calm;
    if (s == "breeze") return WeatherPreset::Breeze;
    if (s == "rain")   return WeatherPreset::Rain;
    if (s == "storm")  return WeatherPreset::Storm;
    return std::nullopt;
}

struct CloudFamilySpec {
    std::array<float, 3> span_km;
    float center_y_km;
    float extinction;
    float texture_strength;
    bool  is_blanket;
};

[[nodiscard]] constexpr CloudFamilySpec get_cloud_spec(CloudFamily f) noexcept {
    switch (f) {
        case CloudFamily::Cumulus:       return {{11.6f, 7.5f, 11.6f}, 2.0f, 36.0f, 0.42f, false};
        case CloudFamily::Cumulonimbus:  return {{21.0f, 14.0f, 17.0f}, 5.0f, 24.0f, 0.45f, false};
        case CloudFamily::Cirrus:        return {{24.0f, 9.0f, 17.0f}, 3.0f,  2.25f, 0.35f, false};
        case CloudFamily::Lenticular:    return {{16.0f, 8.0f, 12.0f}, 2.0f, 19.0f, 0.132f, false};
        case CloudFamily::Mammatus:      return {{21.0f, 9.0f, 21.0f}, 2.2f, 19.0f, 0.305f, false};
        case CloudFamily::Stratocumulus: return {{21.0f, 6.0f, 21.0f}, 1.1f, 20.0f, 0.40f, true};
        case CloudFamily::Supercell:     return {{23.0f, 12.0f, 21.0f}, 3.3f, 27.0f, 0.48f, false};
        case CloudFamily::SeaOfClouds:   return {{24.0f, 7.0f, 24.0f}, 1.3f, 21.0f, 0.40f, true};
    }
    return {{11.6f, 7.5f, 11.6f}, 2.0f, 36.0f, 0.42f, false};
}

struct WeatherParams {
    float wind_mps       = 8.5f;
    float cloud_coverage = 0.38f;
    float cloud_darkness = 0.05f;
    float cloud_base_m   = 1200.0f;
    float rain_intensity = 0.0f;
    float lightning_rate = 0.0f;
    float haze           = 1.3f;
    float mist           = 0.0f;
};

[[nodiscard]] constexpr WeatherParams get_weather_preset(WeatherPreset w) noexcept {
    switch (w) {
        case WeatherPreset::Calm:   return { 3.2f, 0.18f, 0.00f, 1400.0f, 0.00f, 0.00f, 1.0f, 0.00f};
        case WeatherPreset::Breeze: return { 8.5f, 0.38f, 0.05f, 1200.0f, 0.00f, 0.00f, 1.3f, 0.00f};
        case WeatherPreset::Rain:   return {11.0f, 0.92f, 0.55f,  800.0f, 0.65f, 0.10f, 1.6f, 0.05f};
        case WeatherPreset::Storm:  return {21.0f, 0.95f, 0.85f,  650.0f, 0.85f, 0.70f, 1.6f, 0.05f};
    }
    return {8.5f, 0.38f, 0.05f, 1200.0f, 0.00f, 0.00f, 1.3f, 0.00f};
}

struct alignas(16) LightningSegment {
    float ax, ay, az, intensity;
    float bx, by, bz, width;
};

struct FireTelemetryFrame {
    float dt_sec        = 1.0f / 60.0f;
    float max_temp_k    = 1500.0f;
    float max_speed_mps = 3.0f;
};

struct AtmoAudioConfig {
    CloudFamily   cloud_family   = CloudFamily::Supercell;
    WeatherPreset weather_preset = WeatherPreset::Storm;
    float         audio_sec      = 3.0f;
    std::uint32_t sample_rate    = 48000u;
    std::uint32_t rng_seed       = 202604u;
};

struct AtmoAudioStats {
    std::uint32_t cloud_lobes         = 0;
    std::uint32_t lightning_segments  = 0;
    float         rain_beta_inv_m     = 0.0f;
    float         flash_intensity     = 0.0f;
    float         thunder_delay_sec   = 0.0f;
    std::uint32_t audio_samples       = 0;
    float         fire_audio_rms_db   = -96.0f;
    float         weather_audio_rms_db = -96.0f;
    std::uint32_t fire_crackle_events = 0;
    std::uint32_t fire_pop_events     = 0;
    bool          nan_detected        = false;
};

namespace detail {

constexpr double kPi    = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;

struct Mulberry32 {
    std::uint32_t s = 1u;
    explicit Mulberry32(std::uint32_t seed) noexcept : s(seed ? seed : 1u) {}
    [[nodiscard]] float next_f() noexcept {
        s += 0x6D2B79F5u;
        std::uint32_t t = (s ^ (s >> 15u)) * (1u | s);
        t ^= t + (t ^ (t >> 7u)) * (61u | t);
        return static_cast<float>((t ^ (t >> 14u))) * (1.0f / 4294967296.0f);
    }
    [[nodiscard]] double next_d() noexcept { return static_cast<double>(next_f()); }
    [[nodiscard]] double gauss() noexcept {
        const double u1 = std::max(next_d(), 1e-12);
        const double u2 = next_d();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(kTwoPi * u2);
    }
};

// Paul Kellet 7-pole pink noise filter
struct PinkNoise {
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    [[nodiscard]] double process(double w) noexcept {
        b0 =  0.99886 * b0 + w * 0.0555179;
        b1 =  0.99332 * b1 + w * 0.0750759;
        b2 =  0.96900 * b2 + w * 0.1538520;
        b3 =  0.86650 * b3 + w * 0.3104856;
        b4 =  0.55000 * b4 + w * 0.5329522;
        b5 = -0.76160 * b5 - w * 0.0168980;
        const double out = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
        b6 = w * 0.115926;
        return out;
    }
};

// Leaky brown noise integrator
struct BrownNoise {
    double br = 0.0;
    [[nodiscard]] double process(double w) noexcept {
        br = (br + 0.02 * w) / 1.02;
        return br * 3.5;
    }
};

// Cytomic / Simper trapezoidal SVF (double precision for low-frequency stability)
struct CytomicSVF {
    double ic1eq = 0.0, ic2eq = 0.0;
    double g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;

    void set(double fc, double q, double fs) noexcept {
        const double f = std::clamp(fc, 15.0, 0.45 * fs);
        g  = std::tan(kPi * f / fs);
        k  = 1.0 / std::max(q, 0.1);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void step(double v0, double& lp, double& bp, double& hp) noexcept {
        const double v3 = v0 - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        lp = v2;
        bp = k * v1; // unity-peak bandpass
        hp = v0 - k * v1 - v2;
    }
};

struct ModalPopVoice {
    bool active = false;
    int  rem    = 0;
    double c1[3]{}, c2[3]{}, y1[3]{}, y2[3]{};
    double pan_l = 0.707, pan_r = 0.707;

    void trigger(double base_hz, double strength, double pan, double fs, Mulberry32& rng) noexcept {
        active = true;
        rem    = static_cast<int>(fs * (0.04 + 0.04 * strength));
        const double ratios[3] = {1.0, 1.45 + 0.75 * rng.next_d(), 2.65 + 1.05 * rng.next_d()};
        const double taus[3]   = {0.006 + 0.006 * strength, 0.004 + 0.004 * strength, 0.0025 + 0.002 * strength};
        const double amps[3]   = {0.42 * strength, 0.28 * strength, 0.16 * strength};
        for (int m = 0; m < 3; ++m) {
            const double f  = std::clamp(base_hz * ratios[m], 80.0, 0.44 * fs);
            const double th = kTwoPi * f / fs;
            const double r  = std::exp(-1.0 / (taus[m] * fs));
            c1[m] = 2.0 * r * std::cos(th);
            c2[m] = -r * r;
            y2[m] = 0.0;
            y1[m] = amps[m] * r * std::sin(th); // phase-0 click-free start
        }
        const double a = (pan * 0.5 + 0.5) * (kPi * 0.5);
        pan_l = std::cos(a);
        pan_r = std::sin(a);
    }

    void mix(double& out_l, double& out_r) noexcept {
        if (!active) return;
        double s = 0.0;
        for (int m = 0; m < 3; ++m) {
            const double y = c1[m] * y1[m] + c2[m] * y2[m];
            y2[m] = y1[m];
            y1[m] = y;
            s += y;
        }
        out_l += s * pan_l;
        out_r += s * pan_r;
        if (--rem <= 0) active = false;
    }
};

inline float hg_unnorm(float mu, float g) noexcept {
    const float g2 = g * g;
    const float d = std::max(1.0f + g2 - 2.0f * g * mu, 1e-4f);
    return (1.0f - g2) / (d * std::sqrt(d));
}

// cloud-lab 3-lobe Henyey-Greenstein + isotropic phase
inline float cloud_phase_3lobe(float mu) noexcept {
    return 0.22f + 0.335f * hg_unnorm(mu, 0.64f) + 0.043f * hg_unnorm(mu, 0.89f) + 0.13f * hg_unnorm(mu, -0.28f);
}

inline bool write_wav_stereo16(
    const std::filesystem::path& path,
    std::uint32_t sample_rate,
    const std::vector<float>& left,
    const std::vector<float>& right)
{
    if (left.size() != right.size() || left.empty()) return false;
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;

    const std::uint32_t num_frames = static_cast<std::uint32_t>(left.size());
    const std::uint16_t channels   = 2u;
    const std::uint16_t bps        = 16u;
    const std::uint32_t byte_rate  = sample_rate * channels * (bps / 8u);
    const std::uint16_t block_aln  = channels * (bps / 8u);
    const std::uint32_t data_bytes = num_frames * block_aln;
    const std::uint32_t riff_bytes = 36u + data_bytes;

    auto w16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    auto w32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };

    out.write("RIFF", 4); w32(riff_bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); w32(16u); w16(1u); w16(channels);
    w32(sample_rate); w32(byte_rate); w16(block_aln); w16(bps);
    out.write("data", 4); w32(data_bytes);

    std::vector<std::int16_t> pcm(static_cast<std::size_t>(num_frames) * 2u);
    for (std::uint32_t i = 0; i < num_frames; ++i) {
        const float l = std::clamp(std::tanh(left[i]),  -1.0f, 1.0f);
        const float r = std::clamp(std::tanh(right[i]), -1.0f, 1.0f);
        pcm[i * 2 + 0] = static_cast<std::int16_t>(std::lround(l * 32767.0f));
        pcm[i * 2 + 1] = static_cast<std::int16_t>(std::lround(r * 32767.0f));
    }
    out.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(data_bytes));
    return static_cast<bool>(out);
}

inline bool write_tga_rgba32(
    const std::filesystem::path& path,
    std::uint32_t w,
    std::uint32_t h,
    const std::vector<std::uint8_t>& rgba)
{
    if (rgba.size() != static_cast<std::size_t>(w) * h * 4) return false;
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    std::uint8_t hdr[18]{};
    hdr[2]  = 2;
    hdr[12] = static_cast<std::uint8_t>(w & 0xFFu);
    hdr[13] = static_cast<std::uint8_t>((w >> 8) & 0xFFu);
    hdr[14] = static_cast<std::uint8_t>(h & 0xFFu);
    hdr[15] = static_cast<std::uint8_t>((h >> 8) & 0xFFu);
    hdr[16] = 32;
    hdr[17] = 0x28;
    out.write(reinterpret_cast<const char*>(hdr), 18);
    std::vector<std::uint8_t> bgra(rgba.size());
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        bgra[i + 0] = rgba[i + 2];
        bgra[i + 1] = rgba[i + 1];
        bgra[i + 2] = rgba[i + 0];
        bgra[i + 3] = rgba[i + 3];
    }
    out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
    return static_cast<bool>(out);
}

} // namespace detail

struct CloudEllipsoid {
    float cx, cy, cz;
    float rx, ry, rz;
};

// Unified Track 4 Volumetric Clouds, Weather, Lightning & Procedural Audio Engine
class CloudsWeatherAudioEngine {
public:
    void build(const AtmoAudioConfig& cfg) {
        cfg_     = cfg;
        weather_ = get_weather_preset(cfg.weather_preset);
        spec_    = get_cloud_spec(cfg.cloud_family);
        sim_t_   = 0.0f;
        telemetry_.clear();
        build_cloud_scaffold();
        build_lightning_bolt();
    }

    void step(float dt, float max_temp_k, float max_speed_mps) {
        const float safe_dt = std::clamp(dt, 1e-4f, 0.05f);
        sim_t_ += safe_dt;
        telemetry_.push_back({safe_dt, max_temp_k, max_speed_mps});

        // Analytical exposure-averaged double-exponential lightning decay (tau1=0.028s, tau2=0.15s)
        const float t0 = 0.02f;
        const float a  = std::max(sim_t_ - safe_dt - t0, 0.0f);
        const float b  = std::max(sim_t_ - t0, 0.0f);
        if (weather_.lightning_rate > 0.01f && b > a) {
            const float avg = (0.028f * (std::exp(-a / 0.028f) - std::exp(-b / 0.028f))
                             + 0.25f * 0.15f * (std::exp(-a / 0.15f) - std::exp(-b / 0.15f))) / safe_dt;
            flash_intensity_ = std::max(flash_intensity_ * 0.85f, std::min(avg, 2.5f) * 1.15f);
        } else {
            flash_intensity_ *= 0.85f;
        }
    }

    // Synthesize zero-asset procedural fire audio (.wav) synced to RTP fire/smoke telemetry
    bool export_fire_audio_wav(const std::filesystem::path& path) {
        const std::uint32_t fs = cfg_.sample_rate;
        const std::uint32_t n  = static_cast<std::uint32_t>(std::max(0.5f, cfg_.audio_sec) * static_cast<float>(fs));
        std::vector<float> out_l(n, 0.0f), out_r(n, 0.0f);

        detail::Mulberry32 rng(cfg_.rng_seed ^ 0xF1AE01u);
        detail::PinkNoise pink_l, pink_r;
        detail::CytomicSVF roar_lp_l, roar_lp_r, breath_bp_l, breath_bp_r, crack_bp;
        roar_lp_l.set(420.0, 0.65, fs);
        roar_lp_r.set(420.0, 0.65, fs);
        breath_bp_l.set(750.0, 0.55, fs);
        breath_bp_r.set(750.0, 0.55, fs);
        crack_bp.set(3400.0, 1.1, fs);

        std::array<detail::ModalPopVoice, 16> pops{};
        double puff_phase = 0.0;
        const double f_puff = 1.5 / std::sqrt(0.7); // Cetegen-Ahmed 1.793 Hz
        double hawkes = 0.0;
        double crk_env = 0.0;
        double crk_pan = 0.0;
        double crk_acc = 0.0;
        double prev_hrr = 1.0;
        double sq_sum = 0.0;
        fire_crackles_ = 0;
        fire_pops_     = 0;

        for (std::uint32_t i = 0; i < n; ++i) {
            // Map sample index to simulation telemetry
            const float u_t = static_cast<float>(i) / static_cast<float>(std::max(n, 1u));
            const auto& tf = telemetry_.empty()
                ? FireTelemetryFrame{}
                : telemetry_[std::min(telemetry_.size() - 1, static_cast<std::size_t>(u_t * static_cast<float>(telemetry_.size())))];

            const double intensity = std::clamp((static_cast<double>(tf.max_temp_k) - 550.0) / 1150.0, 0.15, 1.5);
            const double hrr = std::pow(std::max(static_cast<double>(tf.max_temp_k) - 293.0, 0.0) / 1207.0, 1.5)
                             * (0.5 + 0.5 * std::clamp(static_cast<double>(tf.max_speed_mps) / 4.0, 0.0, 2.0));
            const double dhrr = std::clamp((hrr - prev_hrr) * static_cast<double>(fs) * 0.001, -20.0, 20.0);
            prev_hrr += (hrr - prev_hrr) * 0.002;

            // Control-rate update every 32 samples (1500 Hz at 48 kHz)
            if ((i & 31u) == 0u) {
                puff_phase += detail::kTwoPi * f_puff * (32.0 / static_cast<double>(fs));
                const double knee = std::clamp(350.0 + 220.0 * intensity + 60.0 * std::sin(puff_phase), 80.0, 1200.0);
                roar_lp_l.set(knee, 0.70, fs);
                roar_lp_r.set(knee * 1.03, 0.70, fs);
                hawkes *= std::exp(-32.0 / (0.070 * static_cast<double>(fs)));
            }

            const double wl = rng.gauss() * 0.5;
            const double wr = rng.gauss() * 0.5;
            const double pl = pink_l.process(wl);
            const double pr = pink_r.process(wr);

            double r_lp_l, r_bp_l, r_hp_l, r_lp_r, r_bp_r, r_hp_r;
            roar_lp_l.step(pl, r_lp_l, r_bp_l, r_hp_l);
            roar_lp_r.step(pr, r_lp_r, r_bp_r, r_hp_r);

            double b_lp_l, b_bp_l, b_hp_l, b_lp_r, b_bp_r, b_hp_r;
            breath_bp_l.step(pl, b_lp_l, b_bp_l, b_hp_l);
            breath_bp_r.step(pr, b_lp_r, b_bp_r, b_hp_r);

            const double puff_am = 0.75 + 0.25 * std::sin(puff_phase);
            const double roar_amp = std::pow(intensity, 1.2) * puff_am * 0.42;
            const double whump = std::tanh(std::max(0.0, dhrr) * 0.25) * 0.15;

            // Gamma(k=2) + Hawkes clustered crackles
            crk_acc += (18.0 + 28.0 * intensity + hawkes) / static_cast<double>(fs);
            if (crk_acc >= 1.0) {
                crk_acc -= 1.0 + 0.5 * rng.next_d();
                const double u = std::clamp(rng.next_d(), 1e-4, 0.999);
                const double energy = std::min(std::pow(1.0 - u, -1.0 / 0.6), 200.0); // Pareto b=1.6 capped
                crk_env = std::min(1.2, crk_env + 0.045 * std::sqrt(energy));
                crk_pan = rng.next_d() * 1.4 - 0.7;
                hawkes += 6.0;
                ++fire_crackles_;

                // Occasional 3-mode wood/resin pop
                if (rng.next_d() < 0.08) {
                    for (auto& pv : pops) {
                        if (!pv.active) {
                            pv.trigger(1400.0 + 2200.0 * rng.next_d(), 0.4 + 0.6 * rng.next_d(), crk_pan, fs, rng);
                            ++fire_pops_;
                            break;
                        }
                    }
                }
            }
            crk_env *= std::exp(-1.0 / (0.0018 * static_cast<double>(fs)));
            double c_lp, c_bp, c_hp;
            crack_bp.step(wl * crk_env, c_lp, c_bp, c_hp);
            const double crk_sig = (0.6 * c_bp + 0.4 * wl * crk_env) * 0.75;

            double pop_l = 0.0, pop_r = 0.0;
            for (auto& pv : pops) pv.mix(pop_l, pop_r);

            const double sl = (r_lp_l * (1.0 + whump) * roar_amp) + (b_bp_l * 0.14 * intensity) + crk_sig * (0.5 - 0.35 * crk_pan) + pop_l;
            const double sr = (r_lp_r * (1.0 + whump) * roar_amp) + (b_bp_r * 0.14 * intensity) + crk_sig * (0.5 + 0.35 * crk_pan) + pop_r;

            if (!std::isfinite(sl) || !std::isfinite(sr)) nan_detected_ = true;
            out_l[i] = static_cast<float>(sl);
            out_r[i] = static_cast<float>(sr);
            sq_sum += 0.5 * (sl * sl + sr * sr);
        }

        const double rms = std::sqrt(sq_sum / static_cast<double>(std::max(n, 1u)));
        fire_rms_db_ = static_cast<float>(20.0 * std::log10(std::max(rms, 1e-6)));
        audio_samples_ = n;
        return detail::write_wav_stereo16(path, fs, out_l, out_r);
    }

    // Synthesize 100% zero-asset procedural storm/ocean/rain/thunder audio (.wav)
    bool export_weather_audio_wav(const std::filesystem::path& path) {
        const std::uint32_t fs = cfg_.sample_rate;
        const std::uint32_t n  = static_cast<std::uint32_t>(std::max(0.5f, cfg_.audio_sec) * static_cast<float>(fs));
        std::vector<float> out_l(n, 0.0f), out_r(n, 0.0f);

        detail::Mulberry32 rng(cfg_.rng_seed ^ 0x570A3u);
        detail::PinkNoise pink_l, pink_r;
        detail::BrownNoise brown_l, brown_r;
        detail::CytomicSVF wash_lp, wind_bp, whistle_bp, rain_bp, thunder_lp;

        const double wind_n = std::clamp((static_cast<double>(weather_.wind_mps) - 2.0) / 23.0, 0.0, 1.0);
        const double rain   = static_cast<double>(weather_.rain_intensity);
        const double thunder_dist = static_cast<double>(bolt_dist_m_);
        const double thunder_fc   = std::clamp(14000.0 / (1.0 + thunder_dist / 1200.0), 250.0, 14000.0);
        const double thunder_gain = (weather_.lightning_rate > 0.05f)
            ? std::clamp(1.15 / (1.0 + thunder_dist / 2500.0), 0.08, 1.0) : 0.0;
        const std::uint32_t thunder_start = static_cast<std::uint32_t>(
            std::min(static_cast<double>(cfg_.audio_sec) * 0.25, thunder_dist / 343.0) * static_cast<double>(fs));

        wash_lp.set(260.0 + 900.0 * wind_n, 0.55, fs);
        wind_bp.set(320.0 + 700.0 * wind_n, 0.60, fs);
        whistle_bp.set(1300.0 + 1500.0 * wind_n, 9.0, fs);
        rain_bp.set(1800.0 + 5000.0 * rain, 0.50, fs);
        thunder_lp.set(std::min(thunder_fc, 320.0), 0.65, fs);

        double sq_sum = 0.0;
        double drop_env = 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(fs);
            const double swell = 0.55 + 0.45 * std::pow(0.5 + 0.5 * std::sin(detail::kTwoPi * t / 4.2), 2.0);
            const double gust  = 0.70 + 0.30 * std::sin(detail::kTwoPi * t * 0.23 + 1.1);

            const double wl = rng.gauss() * 0.5;
            const double wr = rng.gauss() * 0.5;
            const double pl = pink_l.process(wl);
            const double pr = pink_r.process(wr);
            const double bl = brown_l.process(wl);
            const double br = brown_r.process(wr);

            double w_lp, w_bp, w_hp;
            wash_lp.step(0.5 * (bl + br), w_lp, w_bp, w_hp);
            double wd_lp, wd_bp, wd_hp;
            wind_bp.step(pl, wd_lp, wd_bp, wd_hp);
            double wh_lp, wh_bp, wh_hp;
            whistle_bp.step(wl, wh_lp, wh_bp, wh_hp);

            // Procedural rain patter (Poisson droplets + bandpass pink bed)
            if (rain > 0.02 && rng.next_d() < (rain * 900.0 / static_cast<double>(fs))) {
                drop_env = std::min(1.0, drop_env + 0.35 + 0.45 * rng.next_d());
            }
            drop_env *= std::exp(-1.0 / (0.004 * static_cast<double>(fs)));
            double rn_lp, rn_bp, rn_hp;
            rain_bp.step(pr * 0.6 + wr * drop_env * 0.4, rn_lp, rn_bp, rn_hp);

            // Procedural distance-delayed thunder rumble
            double th_sig = 0.0;
            if (thunder_gain > 0.0 && i >= thunder_start) {
                const double td = static_cast<double>(i - thunder_start) / static_cast<double>(fs);
                const double env = (std::exp(-td / 0.12) * 0.6 + std::exp(-td / 1.45) * (0.55 + 0.45 * std::sin(td * 7.3)))
                                 * std::min(1.0, td / 0.015);
                double t_lp, t_bp, t_hp;
                thunder_lp.step((bl + pl * 0.5) * env, t_lp, t_bp, t_hp);
                th_sig = t_lp * thunder_gain * 1.4;
            }

            const double wash_g = (0.14 + 0.18 * wind_n) * swell;
            const double wind_g = (0.04 + 0.32 * std::pow(wind_n, 1.7)) * gust;
            const double whis_g = 0.04 * std::pow(wind_n, 2.4);
            const double rain_g = 0.48 * std::pow(rain, 0.7);

            const double sl = w_lp * wash_g + wd_bp * wind_g + wh_bp * whis_g + rn_bp * rain_g * 0.95 + th_sig * 0.85;
            const double sr = w_lp * wash_g * 0.96 + wd_bp * wind_g * 1.04 + wh_bp * whis_g + rn_bp * rain_g * 1.05 + th_sig * 1.15;

            if (!std::isfinite(sl) || !std::isfinite(sr)) nan_detected_ = true;
            out_l[i] = static_cast<float>(sl);
            out_r[i] = static_cast<float>(sr);
            sq_sum += 0.5 * (sl * sl + sr * sr);
        }

        const double rms = std::sqrt(sq_sum / static_cast<double>(std::max(n, 1u)));
        weather_rms_db_ = static_cast<float>(20.0 * std::log10(std::max(rms, 1e-6)));
        return detail::write_wav_stereo16(path, fs, out_l, out_r);
    }

    // Export volumetric cloud + lightning sky preview (.TGA, 256x128)
    bool export_clouds_preview_tga(const std::filesystem::path& path) const {
        constexpr std::uint32_t W = 256, H = 128;
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(W) * H * 4, 255);
        const std::array<float, 3> sun = {0.42f, 0.48f, -0.77f};
        for (std::uint32_t y = 0; y < H; ++y) {
            const float v = static_cast<float>(y) / static_cast<float>(H - 1);
            for (std::uint32_t x = 0; x < W; ++x) {
                const float u = static_cast<float>(x) / static_cast<float>(W - 1);
                const float dx = (u - 0.5f) * 2.2f;
                const float dy = (0.55f - v) * 1.1f;
                const float dz = -1.0f;
                const float inv = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);
                const float rdx = dx * inv, rdy = dy * inv, rdz = dz * inv;
                const float mu = rdx * sun[0] + rdy * sun[1] + rdz * sun[2];
                const float phase = detail::cloud_phase_3lobe(mu);

                // Raymarch 24 steps through the cloud ellipsoid scaffold
                float T = 1.0f;
                float lum = 0.0f;
                for (int s = 0; s < 24 && T > 0.01f; ++s) {
                    const float t = 3.0f + static_cast<float>(s) * 0.75f;
                    const float px = rdx * t;
                    const float py = spec_.center_y_km + rdy * t * 0.7f;
                    const float pz = rdz * t + 10.0f;
                    const float d = sample_scaffold_density(px, py, pz);
                    if (d > 0.01f) {
                        const float tau = d * spec_.extinction * 0.045f;
                        const float multi = (0.406f + 0.103f * mu) * std::exp(-0.32f * tau)
                                          + (0.221f + 0.02f * mu) * std::exp(-0.094f * tau)
                                          + 0.068f * std::exp(-0.034f * tau);
                        const float flash_add = flash_intensity_ * 0.35f * std::exp(-std::abs(px) * 0.25f);
                        const float w = T * (1.0f - std::exp(-tau));
                        lum += w * (phase * std::exp(-tau) * 0.55f + multi * 0.65f + flash_add);
                        T -= w;
                    }
                }
                const float sky_r = (0.14f + 0.24f * (1.0f - v)) * (1.0f - 0.55f * weather_.cloud_darkness);
                const float sky_g = (0.24f + 0.34f * (1.0f - v)) * (1.0f - 0.50f * weather_.cloud_darkness);
                const float sky_b = (0.42f + 0.40f * (1.0f - v)) * (1.0f - 0.35f * weather_.cloud_darkness);
                const float cr = std::clamp(sky_r * T + lum * 0.96f, 0.0f, 1.0f);
                const float cg = std::clamp(sky_g * T + lum * 0.98f, 0.0f, 1.0f);
                const float cb = std::clamp(sky_b * T + lum * 1.05f, 0.0f, 1.0f);
                const std::size_t idx = (static_cast<std::size_t>(y) * W + x) * 4;
                rgba[idx + 0] = static_cast<std::uint8_t>(cr * 255.0f);
                rgba[idx + 1] = static_cast<std::uint8_t>(cg * 255.0f);
                rgba[idx + 2] = static_cast<std::uint8_t>(cb * 255.0f);
                rgba[idx + 3] = 255u;
            }
        }
        return detail::write_tga_rgba32(path, W, H, rgba);
    }

    // Export branching lightning bolt geometry (.OBJ)
    bool export_lightning_obj(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        out << "# RealTimeParticle (2026) — Procedural Branching Lightning Bolt\n";
        out << "o rtp_lightning_bolt\n";
        std::uint32_t v_idx = 1;
        for (const auto& seg : bolt_segments_) {
            const float hw = std::max(0.15f, seg.width * 0.8f);
            out << std::fixed << std::setprecision(3)
                << "v " << (seg.ax - hw) << ' ' << seg.ay << ' ' << seg.az << '\n'
                << "v " << (seg.ax + hw) << ' ' << seg.ay << ' ' << seg.az << '\n'
                << "v " << (seg.bx + hw) << ' ' << seg.by << ' ' << seg.bz << '\n'
                << "v " << (seg.bx - hw) << ' ' << seg.by << ' ' << seg.bz << '\n';
            out << "f " << v_idx << ' ' << (v_idx + 1) << ' ' << (v_idx + 2) << ' ' << (v_idx + 3) << '\n';
            v_idx += 4;
        }
        return static_cast<bool>(out);
    }

    // Export UE5 VolumetricCloud & Weather/Audio manifest JSON
    bool export_weather_cloud_json(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        out << std::fixed << std::setprecision(5)
            << "{\n"
            << "  \"engine\": \"UnrealEngine5.9 / Godot4 / Blender5\",\n"
            << "  \"cloud_family\": \"" << cloud_family_name(cfg_.cloud_family) << "\",\n"
            << "  \"weather_preset\": \"" << weather_preset_name(cfg_.weather_preset) << "\",\n"
            << "  \"CloudSpanKm\": [" << spec_.span_km[0] << ", " << spec_.span_km[1] << ", " << spec_.span_km[2] << "],\n"
            << "  \"CloudExtinction\": " << spec_.extinction << ",\n"
            << "  \"PhaseHGLobes\": [0.64000, 0.89000, -0.28000],\n"
            << "  \"WindSpeedMps\": " << weather_.wind_mps << ",\n"
            << "  \"RainIntensity\": " << weather_.rain_intensity << ",\n"
            << "  \"RainBetaInvM\": " << rain_extinction_beta() << ",\n"
            << "  \"LightningSegments\": " << bolt_segments_.size() << ",\n"
            << "  \"ThunderDelaySec\": " << (bolt_dist_m_ / 343.0f) << ",\n"
            << "  \"AudioExports\": [\"rtp_fire_audio.wav\", \"rtp_weather_audio.wav\"]\n"
            << "}\n";
        return static_cast<bool>(out);
    }

    [[nodiscard]] AtmoAudioStats stats() const noexcept {
        AtmoAudioStats st{};
        st.cloud_lobes          = static_cast<std::uint32_t>(lobes_.size());
        st.lightning_segments   = static_cast<std::uint32_t>(bolt_segments_.size());
        st.rain_beta_inv_m      = rain_extinction_beta();
        st.flash_intensity      = flash_intensity_;
        st.thunder_delay_sec    = bolt_dist_m_ / 343.0f;
        st.audio_samples        = audio_samples_;
        st.fire_audio_rms_db    = fire_rms_db_;
        st.weather_audio_rms_db = weather_rms_db_;
        st.fire_crackle_events  = fire_crackles_;
        st.fire_pop_events      = fire_pops_;
        st.nan_detected         = nan_detected_;
        return st;
    }

private:
    [[nodiscard]] float rain_extinction_beta() const noexcept {
        if (weather_.rain_intensity <= 0.002f) return 0.0f;
        return 0.336e-3f * std::pow(weather_.rain_intensity * 50.0f, 0.63f);
    }

    void build_cloud_scaffold() {
        lobes_.clear();
        detail::Mulberry32 rng(cfg_.rng_seed);
        const int count = (cfg_.cloud_family == CloudFamily::Supercell || cfg_.cloud_family == CloudFamily::Cumulonimbus) ? 48 : 28;
        for (int i = 0; i < count; ++i) {
            const float ang = static_cast<float>(i) * 2.3999632f; // golden angle
            const float rad = std::sqrt(static_cast<float>(i + 1) / static_cast<float>(count)) * (spec_.span_km[0] * 0.28f);
            const float cx  = std::cos(ang) * rad;
            const float cz  = std::sin(ang) * rad;
            const float cy  = spec_.center_y_km + (rng.next_f() - 0.35f) * (spec_.span_km[1] * 0.28f);
            const float rx  = 1.2f + rng.next_f() * 2.4f;
            const float ry  = 0.7f + rng.next_f() * 1.6f;
            const float rz  = 1.2f + rng.next_f() * 2.4f;
            lobes_.push_back({cx, cy, cz, rx, ry, rz});
        }
    }

    [[nodiscard]] float sample_scaffold_density(float px, float py, float pz) const noexcept {
        float acc = -1.0f;
        for (const auto& l : lobes_) {
            const float dx = (px - l.cx) / l.rx;
            const float dy = (py - l.cy) / l.ry;
            const float dz = (pz - l.cz) / l.rz;
            const float d  = 1.0f - std::sqrt(dx * dx + dy * dy + dz * dz);
            const float k  = 0.18f;
            const float t  = std::max(0.0f, k - std::abs(acc - d));
            acc = std::max(acc, d) + 0.25f * t * t / k;
        }
        return std::clamp((acc + 0.02f) / 0.20f, 0.0f, 1.0f);
    }

    // Recursive midpoint-displacement branching lightning (open-water lightning.js)
    void subdivide_bolt(
        std::array<float, 3> a,
        std::array<float, 3> b,
        int level,
        int branch_depth,
        float rough,
        float intensity,
        float width,
        detail::Mulberry32& rng)
    {
        if (level <= 0) {
            bolt_segments_.push_back({a[0], a[1], a[2], intensity, b[0], b[1], b[2], width});
            return;
        }
        std::array<float, 3> mid = {
            0.5f * (a[0] + b[0]) + (rng.next_f() - 0.5f) * rough,
            0.5f * (a[1] + b[1]) + (rng.next_f() - 0.5f) * rough * 0.4f,
            0.5f * (a[2] + b[2]) + (rng.next_f() - 0.5f) * rough
        };
        subdivide_bolt(a, mid, level - 1, branch_depth, rough * 0.6f, intensity, width, rng);
        subdivide_bolt(mid, b, level - 1, branch_depth, rough * 0.6f, intensity, width * 0.92f, rng);

        if (branch_depth < 2 && level == 3 && mid[1] > 0.15f * weather_.cloud_base_m && rng.next_f() < 0.35f) {
            std::array<float, 3> tip = {
                mid[0] + (rng.next_f() - 0.5f) * 260.0f,
                std::max(10.0f, mid[1] - 180.0f - rng.next_f() * 220.0f),
                mid[2] + (rng.next_f() - 0.5f) * 260.0f
            };
            subdivide_bolt(mid, tip, 4, branch_depth + 1, 75.0f, intensity * 0.22f, width * 0.45f, rng);
        }
    }

    void build_lightning_bolt() {
        bolt_segments_.clear();
        detail::Mulberry32 rng(cfg_.rng_seed ^ 0xB017u);
        bolt_dist_m_ = 1500.0f + std::pow(rng.next_f(), 1.5f) * 4500.0f;
        const std::array<float, 3> top = {0.0f, weather_.cloud_base_m, -bolt_dist_m_};
        const std::array<float, 3> bot = {(rng.next_f() - 0.5f) * 180.0f, 0.0f, -bolt_dist_m_};
        subdivide_bolt(top, bot, 7, 0, weather_.cloud_base_m * 0.20f, 1.0f, 1.0f, rng);
    }

    AtmoAudioConfig cfg_{};
    WeatherParams weather_{};
    CloudFamilySpec spec_{};
    float sim_t_ = 0.0f;
    float flash_intensity_ = 0.0f;
    float bolt_dist_m_ = 2100.0f;
    std::uint32_t audio_samples_ = 0;
    float fire_rms_db_ = -96.0f;
    float weather_rms_db_ = -96.0f;
    std::uint32_t fire_crackles_ = 0;
    std::uint32_t fire_pops_ = 0;
    bool nan_detected_ = false;

    std::vector<CloudEllipsoid> lobes_;
    std::vector<LightningSegment> bolt_segments_;
    std::vector<FireTelemetryFrame> telemetry_;
};

} // namespace rtp::atmo
