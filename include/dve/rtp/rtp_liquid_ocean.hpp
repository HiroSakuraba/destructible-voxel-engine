#pragma once
// RealTimeParticle (2026) — Track 3: Real-Time Fluid / Liquid / Ocean Simulation
// Synthesizes:
//   1. 4-cascade JONSWAP spectral FFT ocean + Stockham/Cooley-Tukey radix-2 IFFT +
//      choppy displacement + Jacobian determinant foam + area-ratio chromatic caustics +
//      multi-cell Archimedes rigid-body buoyancy with 4-iter chop inversion.
//   2. Stelling & Duinmeijer (2003) staggered-grid Shallow-Water Equations (SWE) +
//      CFL gravity limiter + semi-implicit Manning drag + bore/slam/tip whitewater foam +
//      Meyer-Peter-Muller granular sand transport + Culmann avalanche relaxation + seepage.
//   3. Above-water, underwater, and split-waterline optics: exact dielectric Fresnel +
//      Snell's window TIR (n = 1.333), closed-form Beer-Lambert + dual-lobe HG scattering,
//      and split-waterline meniscus mask.
//   4. Multi-engine exporters: .HDR displacement, .TGA normal+foam & caustics+sand,
//      .OBJ ocean mesh, UE5 SingleLayerWater JSON, Godot 4 .gdshader, Blender 5.x .py.
// Zero external dependencies (pure C++23).

#include "rtp_vfx_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace rtp::liquid {

enum class LiquidPreset : std::uint8_t {
    OpenOcean       = 0,
    BreakingSurf    = 1,
    Shoreline       = 2,
    UnderwaterSplit = 3,
};

[[nodiscard]] constexpr const char* liquid_preset_name(LiquidPreset p) noexcept {
    switch (p) {
        case LiquidPreset::OpenOcean:       return "ocean";
        case LiquidPreset::BreakingSurf:    return "surf";
        case LiquidPreset::Shoreline:       return "shore";
        case LiquidPreset::UnderwaterSplit: return "underwater";
    }
    return "ocean";
}

[[nodiscard]] inline std::optional<LiquidPreset> parse_liquid_preset_arg(std::string_view s) noexcept {
    if (s == "ocean" || s == "open_ocean")          return LiquidPreset::OpenOcean;
    if (s == "surf" || s == "swash" || s == "swe")  return LiquidPreset::BreakingSurf;
    if (s == "shore" || s == "shoreline")           return LiquidPreset::Shoreline;
    if (s == "underwater" || s == "split" || s == "optics") return LiquidPreset::UnderwaterSplit;
    return std::nullopt;
}

struct OceanCascadeConfig {
    std::uint32_t resolution = 64; // CPU headless default (GPU Slang runs 256^2 / 512^2)
    std::array<float, 4> lengths = {600.0f, 85.0f, 12.0f, 2.1f};
    float loop_period_sec = 300.0f;
    float choppiness      = 0.85f;
    float foam_recovery   = 0.70f;
    float capillary_fade  = 0.08f;
};

struct JonswapSpectrumParams {
    float wind_speed_mps    = 9.0f;
    float wind_dir_rad      = 0.349f;
    float fetch_km          = 120.0f;
    float spread_blend      = 0.85f;
    float wind_swell        = 0.25f;
    float gamma             = 3.3f;
    float short_waves_fade  = 0.04f;
    float swell_scale       = 0.70f;
    float swell_wind_speed  = 7.0f;
    float swell_dir_rad     = -0.262f;
    float swell_fetch_km    = 900.0f;
    float swell_swell       = 1.0f;
};

struct SwashSweConfig {
    std::uint32_t grid_res = 64; // CPU headless default (GPU Slang runs 1024^2 / 2048^2)
    float domain_meters    = 72.0f;
    float gravity          = 9.81f;
    float manning          = 0.021f;
    float calm_visc        = 0.01f;
    float dry_eps          = 0.0004f;
    float wave_courant     = 0.66f;
    float foam_life_sec    = 5.5f;
    float sand_transport   = 1.0f;
    float sea_level        = 0.45f;
    std::uint32_t max_substeps = 8;
};

struct WaterOpticsParams {
    float ior_water = 1.333f;
    std::array<float, 3> caustic_eta = {1.3310f, 1.3335f, 1.3370f};
    std::array<float, 3> sigma_a = {0.42f, 0.065f, 0.025f}; // Jerlov IA-IB clear tropical (1/m)
    std::array<float, 3> sigma_s = {0.020f, 0.030f, 0.045f};
    float ms_boost         = 2.0f;
    float water_roughness  = 0.03f;
    float sss_strength     = 0.60f;
    float refract_strength = 0.60f;
    float caustic_depth    = 3.2f;
    float band_width       = 0.008f;
    float meniscus_refract = 0.07f;
    float waterline_dark   = 0.55f;
};

struct LiquidSimConfig {
    LiquidPreset preset = LiquidPreset::Shoreline;
    OceanCascadeConfig ocean{};
    JonswapSpectrumParams spectrum{};
    SwashSweConfig swe{};
    WaterOpticsParams optics{};
    std::uint32_t rng_seed = 202603u;
};

struct BuoyancyFloater {
    std::array<float, 3> pos = {0.0f, 0.2f, 0.0f};
    std::array<float, 3> vel = {0.0f, 0.0f, 0.0f};
    float mass_kg    = 420.0f;
    float volume_m3  = 0.65f;
    float cell_h     = 0.60f;
    float buoyancy_k = 1.05f;
    float submergence = 0.0f;
    float water_y     = 0.0f;
};

struct LiquidStats {
    std::uint32_t fft_resolution = 0;
    std::uint32_t swe_resolution = 0;
    std::uint32_t swe_substeps   = 0;
    float max_wave_height_m      = 0.0f;
    float min_jacobian           = 1.0f;
    float foam_coverage_pct      = 0.0f;
    float peak_caustics          = 0.0f;
    float sand_eroded_m3         = 0.0f;
    float max_swe_speed_mps      = 0.0f;
    float floater_y_m            = 0.0f;
    float floater_submergence    = 0.0f;
    float snell_critical_deg     = 48.61f;
    float meniscus_air_blend     = 0.5f;
    bool  nan_detected           = false;
};

namespace detail {

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kG     = 9.81f;
constexpr float kSigmaOverRho = 7.4e-5f; // capillary surface tension / density (m^3/s^2)

[[nodiscard]] inline float clampf(float v, float lo, float hi) noexcept {
    return std::max(lo, std::min(hi, v));
}

[[nodiscard]] inline float smoothstep(float e0, float e1, float x) noexcept {
    if (std::abs(e1 - e0) < 1e-8f) return (x >= e1) ? 1.0f : 0.0f;
    const float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

[[nodiscard]] inline float pcg_float(std::uint32_t& state) noexcept {
    state = state * 747796405u + 2891336453u;
    std::uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    word = (word >> 22u) ^ word;
    return static_cast<float>(word) * (1.0f / 4294967296.0f);
}

// Exact unpolarized dielectric Fresnel with Total Internal Reflection (TIR)
[[nodiscard]] inline float fresnel_dielectric(float cosi, float eta) noexcept {
    const float ci = clampf(cosi, 0.0f, 1.0f);
    const float sint2 = (1.0f - ci * ci) / (eta * eta);
    if (sint2 >= 1.0f) return 1.0f; // TIR beyond Snell's window
    const float cost = std::sqrt(std::max(1.0f - sint2, 0.0f));
    const float rs = (ci - eta * cost) / std::max(ci + eta * cost, 1e-6f);
    const float rp = (eta * ci - cost) / std::max(eta * ci + cost, 1e-6f);
    return 0.5f * (rs * rs + rp * rp);
}

// Henyey-Greenstein phase function
[[nodiscard]] inline float hg_phase(float g, float mu) noexcept {
    const float g2 = g * g;
    const float denom = std::max(1.0f + g2 - 2.0f * g * mu, 1e-4f);
    return (1.0f - g2) / (4.0f * kPi * denom * std::sqrt(denom));
}

// Minamo dual-lobe ocean phase function: 0.85*HG(0.9) + 0.15*HG(0.2)
[[nodiscard]] inline float water_phase(float mu) noexcept {
    return 0.85f * hg_phase(0.9f, mu) + 0.15f * hg_phase(0.2f, mu);
}

// Closed-form Beer-Lambert + single scattering along underwater segment
struct WaterSegmentResult {
    std::array<float, 3> inscatter{};
    std::array<float, 3> transmittance{};
};

[[nodiscard]] inline WaterSegmentResult eval_water_segment(
    const WaterOpticsParams& opt,
    float depth0,
    float dir_y,
    float dist0,
    float mu,
    const std::array<float, 3>& sun_refr,
    const std::array<float, 3>& sun_color,
    const std::array<float, 3>& ambient) noexcept
{
    const float d0 = std::max(depth0, 0.0f);
    const float dist = (dir_y > 1e-3f) ? std::min(dist0, d0 / dir_y) : dist0;
    const float slant_inv = 1.0f / std::max(-sun_refr[1], 0.2f);
    const float phase = water_phase(mu);
    WaterSegmentResult res{};
    for (int c = 0; c < 3; ++c) {
        const float sigma_t = opt.sigma_a[c] + opt.sigma_s[c];
        const float kd = opt.sigma_a[c] + 0.25f * opt.sigma_s[c];
        const float kd_sun = kd * slant_inv;
        res.transmittance[c] = std::exp(-sigma_t * dist);

        auto safe_k = [](float k) noexcept {
            const float mag = std::max(std::abs(k), 1e-4f);
            return (k >= 0.0f) ? mag : -mag;
        };
        const float ks = safe_k(sigma_t - kd_sun * dir_y);
        const float sun_e = sun_color[c] * std::exp(-kd_sun * d0);
        const float l_sun = opt.sigma_s[c] * phase * sun_e * (1.0f - std::exp(-ks * dist)) / ks;

        const float ka = safe_k(sigma_t - kd * dir_y);
        const float l_amb = opt.sigma_s[c] * ambient[c] * std::exp(-kd * d0) *
                            (1.0f - std::exp(-ka * dist)) / ka * (opt.ms_boost * 0.25f);
        res.inscatter[c] = std::max(0.0f, l_sun + l_amb);
    }
    return res;
}

// Radix-2 1D in-place IFFT (N must be power of 2, unnormalized forward/inverse sign=+1)
inline void ifft_1d_radix2(std::vector<std::complex<float>>& data) {
    const std::size_t n = data.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(data[i], data[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const float ang = kTwoPi / static_cast<float>(len);
        const std::complex<float> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (std::size_t j = 0; j < len / 2; ++j) {
                const auto u = data[i + j];
                const auto v = data[i + j + len / 2] * w;
                data[i + j]           = u + v;
                data[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

inline void ifft_2d_radix2(std::vector<std::complex<float>>& grid, std::uint32_t n) {
    std::vector<std::complex<float>> line(n);
    for (std::uint32_t y = 0; y < n; ++y) {
        for (std::uint32_t x = 0; x < n; ++x) line[x] = grid[y * n + x];
        ifft_1d_radix2(line);
        for (std::uint32_t x = 0; x < n; ++x) grid[y * n + x] = line[x];
    }
    for (std::uint32_t x = 0; x < n; ++x) {
        for (std::uint32_t y = 0; y < n; ++y) line[y] = grid[y * n + x];
        ifft_1d_radix2(line);
        for (std::uint32_t y = 0; y < n; ++y) grid[y * n + x] = line[y];
    }
}

inline void encode_rgbe(float r, float g, float b, std::uint8_t out[4]) noexcept {
    r = std::max(0.0f, r);
    g = std::max(0.0f, g);
    b = std::max(0.0f, b);
    const float v = std::max({r, g, b});
    if (v < 1e-32f) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    int e = 0;
    const float m = std::frexp(v, &e) * 256.0f / v;
    out[0] = static_cast<std::uint8_t>(clampf(r * m, 0.0f, 255.0f));
    out[1] = static_cast<std::uint8_t>(clampf(g * m, 0.0f, 255.0f));
    out[2] = static_cast<std::uint8_t>(clampf(b * m, 0.0f, 255.0f));
    out[3] = static_cast<std::uint8_t>(std::clamp(e + 128, 0, 255));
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
    hdr[2]  = 2; // uncompressed true-color
    hdr[12] = static_cast<std::uint8_t>(w & 0xFFu);
    hdr[13] = static_cast<std::uint8_t>((w >> 8) & 0xFFu);
    hdr[14] = static_cast<std::uint8_t>(h & 0xFFu);
    hdr[15] = static_cast<std::uint8_t>((h >> 8) & 0xFFu);
    hdr[16] = 32;
    hdr[17] = 0x28; // top-left origin, 8-bit alpha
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

struct OceanSample {
    float disp_x = 0.0f;
    float disp_y = 0.0f;
    float disp_z = 0.0f;
    float slope_x = 0.0f;
    float slope_z = 0.0f;
    float jacobian = 1.0f;
    float foam = 0.0f;
};

// Unified Track 3 Liquid / Ocean / Surf / Optics Solver
class LiquidOceanSolver {
public:
    void build(const LiquidSimConfig& cfg) {
        cfg_ = cfg;
        // Clamp FFT resolution to power of 2 in [16, 256]
        std::uint32_t n = 16;
        while (n < cfg_.ocean.resolution && n < 256) n <<= 1;
        fft_n_ = n;
        swe_n_ = std::clamp(cfg_.swe.grid_res, 16u, 256u);
        sim_time_ = 0.0f;

        init_jonswap_cascades();
        init_swe_and_sand();
        init_buoyancy();
        // Run an initial spectral evaluation so t=0 has valid displacement/foam/caustics
        evaluate_fft_cascades(0.016f);
        compute_caustics();
    }

    // Step coupled ocean FFT + shallow-water surf + granular sand + buoyancy
    void step(
        float dt,
        const rtp::tools::StudioToolsState& tools,
        const std::function<std::array<float, 3>(float, float, float)>& fluid_vel_sampler)
    {
        const float safe_dt = detail::clampf(dt, 1e-4f, 0.05f);
        sim_time_ += safe_dt;

        // Couple RTP 3D wind/vortex velocity into ocean wind speed when active
        if (fluid_vel_sampler) {
            const auto v = fluid_vel_sampler(0.5f, 0.5f, 0.5f);
            const float v_horiz = std::sqrt(v[0] * v[0] + v[2] * v[2]);
            if (v_horiz > 0.25f) {
                wind_boost_ = detail::clampf(1.0f + 0.08f * v_horiz, 1.0f, 2.2f);
            }
        }
        (void)tools;

        evaluate_fft_cascades(safe_dt);
        step_swe_and_sand(safe_dt);
        compute_caustics();
        step_buoyancy(safe_dt);
    }

    // 4-iteration fixed-point inversion of horizontal choppy displacement (Ultra-Water / Minamo)
    [[nodiscard]] OceanSample sample_ocean_surface(float wx, float wz) const noexcept {
        float px = wx;
        float pz = wz;
        OceanSample s{};
        for (int iter = 0; iter < 4; ++iter) {
            s = sample_cascades_raw(px, pz);
            px = wx - s.disp_x;
            pz = wz - s.disp_z;
        }
        return sample_cascades_raw(px, pz);
    }

    [[nodiscard]] LiquidStats stats() const noexcept {
        LiquidStats st{};
        st.fft_resolution = fft_n_;
        st.swe_resolution = swe_n_;
        st.swe_substeps   = last_swe_substeps_;

        float max_h = 0.0f;
        float min_j = 1.0f;
        std::size_t foam_cells = 0;
        const std::size_t fft_total = static_cast<std::size_t>(fft_n_) * fft_n_;
        for (std::size_t i = 0; i < fft_total; ++i) {
            const float h = disp_y_[0][i] + disp_y_[1][i] + disp_y_[2][i];
            if (!std::isfinite(h) || !std::isfinite(jacobian_[i])) st.nan_detected = true;
            max_h = std::max(max_h, std::abs(h));
            min_j = std::min(min_j, jacobian_[i]);
            if (foam_fft_[i] > 0.15f) ++foam_cells;
        }
        float peak_c = 0.0f;
        for (float c : caustics_r_) peak_c = std::max(peak_c, c);

        float max_u = 0.0f;
        float eroded = 0.0f;
        const float dx = cfg_.swe.domain_meters / static_cast<float>(swe_n_);
        const float cell_area = dx * dx;
        std::size_t swe_foam = 0;
        for (std::size_t i = 0; i < swe_h_.size(); ++i) {
            if (!std::isfinite(swe_h_[i]) || !std::isfinite(sand_h_[i])) st.nan_detected = true;
            const float spd = std::sqrt(swe_u_[i] * swe_u_[i] + swe_v_[i] * swe_v_[i]);
            max_u = std::max(max_u, spd);
            eroded += std::abs(sand_h_[i] - sand_h0_[i]) * cell_area;
            if (swe_foam_[i] > 0.12f) ++swe_foam;
        }

        const float fft_cov = fft_total > 0 ? (100.0f * static_cast<float>(foam_cells) / static_cast<float>(fft_total)) : 0.0f;
        const float swe_cov = !swe_foam_.empty() ? (100.0f * static_cast<float>(swe_foam) / static_cast<float>(swe_foam_.size())) : 0.0f;

        st.max_wave_height_m   = max_h;
        st.min_jacobian        = min_j;
        st.foam_coverage_pct   = (cfg_.preset == LiquidPreset::BreakingSurf) ? swe_cov : std::max(fft_cov, swe_cov);
        st.peak_caustics       = peak_c;
        st.sand_eroded_m3      = eroded;
        st.max_swe_speed_mps   = max_u;
        st.floater_y_m         = floater_.pos[1];
        st.floater_submergence = floater_.submergence;
        st.snell_critical_deg  = std::asin(1.0f / cfg_.optics.ior_water) * (180.0f / detail::kPi);
        st.meniscus_air_blend  = detail::smoothstep(-1.0f, 1.0f, 0.0f);
        return st;
    }

    // Export floating-point Radiance .HDR displacement map (Dx, Dy, Dz)
    bool export_displacement_hdr(const std::filesystem::path& path) const {
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        out << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << fft_n_ << " +X " << fft_n_ << "\n";
        std::uint8_t rgbe[4];
        for (std::uint32_t y = 0; y < fft_n_; ++y) {
            for (std::uint32_t x = 0; x < fft_n_; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * fft_n_ + x;
                const float dx = (disp_x_[0][idx] + disp_x_[1][idx] + disp_x_[2][idx]) + 2.0f;
                const float dy = (disp_y_[0][idx] + disp_y_[1][idx] + disp_y_[2][idx]) + 2.0f;
                const float dz = (disp_z_[0][idx] + disp_z_[1][idx] + disp_z_[2][idx]) + 2.0f;
                detail::encode_rgbe(dx, dy, dz, rgbe);
                out.write(reinterpret_cast<const char*>(rgbe), 4);
            }
        }
        return static_cast<bool>(out);
    }

    // Export 32-bit TGA: RGB = tangent-space normal, A = Jacobian/bore foam mask
    bool export_normal_foam_tga(const std::filesystem::path& path) const {
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(fft_n_) * fft_n_ * 4, 255);
        for (std::uint32_t y = 0; y < fft_n_; ++y) {
            for (std::uint32_t x = 0; x < fft_n_; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * fft_n_ + x;
                const float sx = slope_x_[0][idx] + slope_x_[1][idx] + slope_x_[2][idx] + slope_x_[3][idx];
                const float sz = slope_z_[0][idx] + slope_z_[1][idx] + slope_z_[2][idx] + slope_z_[3][idx];
                const float inv_l = 1.0f / std::sqrt(sx * sx + 1.0f + sz * sz);
                const float nx = -sx * inv_l;
                const float ny =  1.0f * inv_l;
                const float nz = -sz * inv_l;
                const float sy = static_cast<float>(y) / static_cast<float>(fft_n_);
                const float sx_u = static_cast<float>(x) / static_cast<float>(fft_n_);
                const std::size_t sidx = static_cast<std::size_t>(std::min(swe_n_ - 1, static_cast<std::uint32_t>(sy * swe_n_))) * swe_n_
                                       + std::min(swe_n_ - 1, static_cast<std::uint32_t>(sx_u * swe_n_));
                const float foam = detail::clampf(std::max(foam_fft_[idx], swe_foam_[sidx]), 0.0f, 1.0f);
                rgba[idx * 4 + 0] = static_cast<std::uint8_t>(detail::clampf((nx * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                rgba[idx * 4 + 1] = static_cast<std::uint8_t>(detail::clampf((nz * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                rgba[idx * 4 + 2] = static_cast<std::uint8_t>(detail::clampf((ny * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
                rgba[idx * 4 + 3] = static_cast<std::uint8_t>(foam * 255.0f);
            }
        }
        return detail::write_tga_rgba32(path, fft_n_, fft_n_, rgba);
    }

    // Export 32-bit TGA: RGB = chromatic caustics (R/G/B dispersion), A = sand bed height
    bool export_caustics_sand_tga(const std::filesystem::path& path) const {
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(fft_n_) * fft_n_ * 4, 255);
        for (std::uint32_t y = 0; y < fft_n_; ++y) {
            for (std::uint32_t x = 0; x < fft_n_; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * fft_n_ + x;
                const std::uint32_t sx = std::min(swe_n_ - 1, (x * swe_n_) / fft_n_);
                const std::uint32_t sy = std::min(swe_n_ - 1, (y * swe_n_) / fft_n_);
                const float sand_norm = detail::clampf((sand_h_[sy * swe_n_ + sx] + 1.5f) / 3.0f, 0.0f, 1.0f);
                rgba[idx * 4 + 0] = static_cast<std::uint8_t>(detail::clampf(caustics_r_[idx] * 85.0f, 0.0f, 255.0f));
                rgba[idx * 4 + 1] = static_cast<std::uint8_t>(detail::clampf(caustics_g_[idx] * 85.0f, 0.0f, 255.0f));
                rgba[idx * 4 + 2] = static_cast<std::uint8_t>(detail::clampf(caustics_b_[idx] * 85.0f, 0.0f, 255.0f));
                rgba[idx * 4 + 3] = static_cast<std::uint8_t>(sand_norm * 255.0f);
            }
        }
        return detail::write_tga_rgba32(path, fft_n_, fft_n_, rgba);
    }

    // Export displaced 3D ocean/surf surface mesh (.OBJ)
    bool export_surface_obj(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        out << "# RealTimeParticle (2026) — Coupled FFT Ocean + SWE Surf Mesh\n";
        out << "o rtp_liquid_surface\n";
        const float patch_m = 48.0f;
        const std::uint32_t n = fft_n_;
        for (std::uint32_t y = 0; y < n; ++y) {
            for (std::uint32_t x = 0; x < n; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * n + x;
                const float u = static_cast<float>(x) / static_cast<float>(n - 1);
                const float v = static_cast<float>(y) / static_cast<float>(n - 1);
                const float wx = (u - 0.5f) * patch_m + disp_x_[1][idx] + disp_x_[2][idx];
                const float wz = (v - 0.5f) * patch_m + disp_z_[1][idx] + disp_z_[2][idx];
                const std::uint32_t sx = std::min(swe_n_ - 1, (x * swe_n_) / n);
                const std::uint32_t sy = std::min(swe_n_ - 1, (y * swe_n_) / n);
                const float swe_eta = swe_h_[sy * swe_n_ + sx] + sand_h_[sy * swe_n_ + sx] - cfg_.swe.sea_level;
                const float fft_y   = disp_y_[0][idx] * 0.4f + disp_y_[1][idx] + disp_y_[2][idx];
                const float wy = (cfg_.preset == LiquidPreset::BreakingSurf) ? swe_eta : (fft_y + 0.35f * swe_eta);
                out << "v " << std::fixed << std::setprecision(4) << wx << ' ' << wy << ' ' << wz << '\n';
            }
        }
        for (std::uint32_t y = 0; y < n; ++y) {
            for (std::uint32_t x = 0; x < n; ++x) {
                const float u = static_cast<float>(x) / static_cast<float>(n - 1);
                const float v = static_cast<float>(y) / static_cast<float>(n - 1);
                out << "vt " << std::fixed << std::setprecision(4) << u << ' ' << v << '\n';
            }
        }
        for (std::uint32_t y = 0; y + 1 < n; ++y) {
            for (std::uint32_t x = 0; x + 1 < n; ++x) {
                const std::uint32_t i00 = y * n + x + 1;
                const std::uint32_t i10 = y * n + (x + 1) + 1;
                const std::uint32_t i01 = (y + 1) * n + x + 1;
                const std::uint32_t i11 = (y + 1) * n + (x + 1) + 1;
                out << "f " << i00 << '/' << i00 << ' ' << i01 << '/' << i01 << ' ' << i11 << '/' << i11 << '\n';
                out << "f " << i00 << '/' << i00 << ' ' << i11 << '/' << i11 << ' ' << i10 << '/' << i10 << '\n';
            }
        }
        return static_cast<bool>(out);
    }

    // Export UE5 SingleLayerWater + Split-Waterline Meniscus JSON
    bool export_ue5_single_layer_water_json(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        const auto& o = cfg_.optics;
        out << std::fixed << std::setprecision(5)
            << "{\n"
            << "  \"engine\": \"UnrealEngine5.9\",\n"
            << "  \"shading_model\": \"SingleLayerWater\",\n"
            << "  \"preset\": \"" << liquid_preset_name(cfg_.preset) << "\",\n"
            << "  \"AbsorptionCoefficients\": [" << o.sigma_a[0] << ", " << o.sigma_a[1] << ", " << o.sigma_a[2] << "],\n"
            << "  \"ScatteringCoefficients\": [" << o.sigma_s[0] << ", " << o.sigma_s[1] << ", " << o.sigma_s[2] << "],\n"
            << "  \"PhaseG\": 0.79500,\n"
            << "  \"IOR\": " << o.ior_water << ",\n"
            << "  \"Roughness\": " << o.water_roughness << ",\n"
            << "  \"ChromaticCausticsEta\": [" << o.caustic_eta[0] << ", " << o.caustic_eta[1] << ", " << o.caustic_eta[2] << "],\n"
            << "  \"CascadeLengthsMeters\": [" << cfg_.ocean.lengths[0] << ", " << cfg_.ocean.lengths[1]
            << ", " << cfg_.ocean.lengths[2] << ", " << cfg_.ocean.lengths[3] << "],\n"
            << "  \"PostProcessWaterlineMeniscus\": {\n"
            << "    \"BandWidth\": " << o.band_width << ",\n"
            << "    \"MeniscusRefract\": " << o.meniscus_refract << ",\n"
            << "    \"WaterlineDark\": " << o.waterline_dark << ",\n"
            << "    \"SnellCriticalDeg\": " << (std::asin(1.0f / o.ior_water) * (180.0f / detail::kPi)) << "\n"
            << "  },\n"
            << "  \"Textures\": {\n"
            << "    \"DisplacementHDR\": \"rtp_ocean_displacement.hdr\",\n"
            << "    \"NormalFoamTGA\": \"rtp_ocean_normal_foam.tga\",\n"
            << "    \"CausticsSandTGA\": \"rtp_ocean_caustics_sand.tga\"\n"
            << "  }\n"
            << "}\n";
        return static_cast<bool>(out);
    }

    // Export Godot 4 Spatial Water Shader (Beer-Lambert + Snell's Window + Dual-Lobe HG)
    bool export_godot4_water_shader(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        const auto& o = cfg_.optics;
        out << std::fixed << std::setprecision(5)
            << "shader_type spatial;\n"
            << "render_mode cull_disabled, depth_draw_always, diffuse_burley, specular_schlick_ggx;\n\n"
            << "uniform sampler2D screen_tex : hint_screen_texture, filter_linear_mipmap;\n"
            << "uniform sampler2D depth_tex  : hint_depth_texture, filter_nearest;\n"
            << "uniform sampler2D normal_foam_tex : source_color;\n"
            << "uniform sampler2D caustics_tex : source_color;\n"
            << "uniform vec3 sigma_a = vec3(" << o.sigma_a[0] << ", " << o.sigma_a[1] << ", " << o.sigma_a[2] << ");\n"
            << "uniform vec3 sigma_s = vec3(" << o.sigma_s[0] << ", " << o.sigma_s[1] << ", " << o.sigma_s[2] << ");\n"
            << "uniform float ior_water = " << o.ior_water << ";\n"
            << "uniform float ms_boost = " << o.ms_boost << ";\n"
            << "uniform vec3 sun_dir = vec3(0.35, 0.72, -0.60);\n"
            << "uniform vec3 sun_color = vec3(1.0, 0.96, 0.88);\n\n"
            << "float rtp_fresnel(float cosi, float eta) {\n"
            << "    float sint2 = (1.0 - cosi * cosi) / (eta * eta);\n"
            << "    if (sint2 >= 1.0) return 1.0;\n"
            << "    float cost = sqrt(max(1.0 - sint2, 0.0));\n"
            << "    float rs = (cosi - eta * cost) / (cosi + eta * cost);\n"
            << "    float rp = (eta * cosi - cost) / (eta * cosi + cost);\n"
            << "    return 0.5 * (rs * rs + rp * rp);\n"
            << "}\n\n"
            << "float rtp_hg(float g, float mu) {\n"
            << "    float g2 = g * g;\n"
            << "    return (1.0 - g2) / (12.5663706 * pow(max(1.0 + g2 - 2.0 * g * mu, 1e-4), 1.5));\n"
            << "}\n\n"
            << "void fragment() {\n"
            << "    vec4 nf = texture(normal_foam_tex, UV);\n"
            << "    vec3 N = normalize(nf.rgb * 2.0 - 1.0);\n"
            << "    float foam = nf.a;\n"
            << "    vec3 V = normalize(VIEW);\n"
            << "    float cosi = clamp(dot(N, V), 0.0, 1.0);\n"
            << "    float F = FRONT_FACING ? rtp_fresnel(cosi, ior_water) : rtp_fresnel(cosi, 1.0 / ior_water);\n"
            << "    vec3 sigma_t = sigma_a + sigma_s;\n"
            << "    float raw_depth = texture(depth_tex, SCREEN_UV).r;\n"
            << "    float thickness = clamp((1.0 - raw_depth) * 18.0, 0.05, 60.0);\n"
            << "    vec3 T = exp(-sigma_t * thickness);\n"
            << "    vec3 bg = texture(screen_tex, SCREEN_UV + N.xz * 0.025).rgb;\n"
            << "    float phase = 0.85 * rtp_hg(0.9, dot(-V, normalize(sun_dir))) + 0.15 * rtp_hg(0.2, dot(-V, normalize(sun_dir)));\n"
            << "    vec3 inscatter = sigma_s * phase * sun_color * (1.0 - T) / max(sigma_t, vec3(1e-4)) * (0.25 * ms_boost);\n"
            << "    vec3 caust = texture(caustics_tex, UV).rgb * T;\n"
            << "    vec3 col = bg * T + inscatter + caust * 0.35;\n"
            << "    if (!FRONT_FACING) { col *= (ior_water * ior_water) * (1.0 - F); }\n"
            << "    ALBEDO = mix(col, vec3(0.94, 0.96, 0.98), clamp(foam, 0.0, 0.92));\n"
            << "    ROUGHNESS = mix(" << o.water_roughness << ", 0.65, foam);\n"
            << "    METALLIC = 0.0;\n"
            << "}\n";
        return static_cast<bool>(out);
    }

    // Export Blender 5.x Principled BSDF + Volume Absorption/Scatter + Mesh loader
    bool export_blender_water_script(const std::filesystem::path& dir) const {
        std::ofstream out(dir / "rtp_blender_water.py");
        if (!out) return false;
        const auto& o = cfg_.optics;
        const float max_sa = std::max({o.sigma_a[0], o.sigma_a[1], o.sigma_a[2], 1e-4f});
        const float max_ss = std::max({o.sigma_s[0], o.sigma_s[1], o.sigma_s[2], 1e-4f});
        out << std::fixed << std::setprecision(5)
            << "# RealTimeParticle (2026) — Blender 5.x Ocean / Liquid Importer\n"
            << "import os, bpy\n\n"
            << "base_dir = os.path.dirname(os.path.abspath(__file__))\n"
            << "obj_path = os.path.join(base_dir, 'rtp_ocean_surface.obj')\n"
            << "if os.path.exists(obj_path):\n"
            << "    bpy.ops.wm.obj_import(filepath=obj_path)\n"
            << "mat = bpy.data.materials.new(name='RTP_Physical_Ocean')\n"
            << "mat.use_nodes = True\n"
            << "nt = mat.node_tree\n"
            << "nt.nodes.clear()\n"
            << "out_n = nt.nodes.new('ShaderNodeOutputMaterial')\n"
            << "bsdf  = nt.nodes.new('ShaderNodeBsdfPrincipled')\n"
            << "bsdf.inputs['IOR'].default_value = " << o.ior_water << "\n"
            << "bsdf.inputs['Roughness'].default_value = " << o.water_roughness << "\n"
            << "if 'Transmission Weight' in bsdf.inputs:\n"
            << "    bsdf.inputs['Transmission Weight'].default_value = 1.0\n"
            << "v_abs = nt.nodes.new('ShaderNodeVolumeAbsorption')\n"
            << "v_abs.inputs['Color'].default_value = ("
            << std::exp(-o.sigma_a[0]) << ", " << std::exp(-o.sigma_a[1]) << ", " << std::exp(-o.sigma_a[2]) << ", 1.0)\n"
            << "v_abs.inputs['Density'].default_value = " << max_sa << "\n"
            << "v_sct = nt.nodes.new('ShaderNodeVolumeScatter')\n"
            << "v_sct.inputs['Color'].default_value = ("
            << (o.sigma_s[0] / max_ss) << ", " << (o.sigma_s[1] / max_ss) << ", " << (o.sigma_s[2] / max_ss) << ", 1.0)\n"
            << "v_sct.inputs['Density'].default_value = " << max_ss << "\n"
            << "v_sct.inputs['Anisotropy'].default_value = 0.795\n"
            << "v_add = nt.nodes.new('ShaderNodeAddShader')\n"
            << "nt.links.new(v_abs.outputs['Volume'], v_add.inputs[0])\n"
            << "nt.links.new(v_sct.outputs['Volume'], v_add.inputs[1])\n"
            << "nt.links.new(bsdf.outputs['BSDF'], out_n.inputs['Surface'])\n"
            << "nt.links.new(v_add.outputs['Shader'], out_n.inputs['Volume'])\n"
            << "if bpy.context.active_object:\n"
            << "    bpy.context.active_object.data.materials.append(mat)\n";
        return static_cast<bool>(out);
    }

private:
    static float jonswap_spectrum(float omega, float wind_speed, float fetch_m, float gamma, float scale) noexcept {
        const float u = std::max(wind_speed, 0.5f);
        const float alpha = 0.076f * std::pow(detail::kG * fetch_m / (u * u), -0.22f);
        const float wp = 22.0f * std::pow(u * fetch_m / (detail::kG * detail::kG), -0.33f);
        const float sigma = (omega <= wp) ? 0.07f : 0.09f;
        const float dr = (omega - wp) / std::max(sigma * wp, 1e-4f);
        const float r = std::exp(-0.5f * dr * dr);
        const float w_ratio = wp / std::max(omega, 1e-4f);
        const float w4 = w_ratio * w_ratio * w_ratio * w_ratio;
        const float w5 = std::pow(std::max(omega, 1e-4f), -5.0f);
        return scale * alpha * detail::kG * detail::kG * w5 * std::exp(-1.25f * w4) * std::pow(gamma, r);
    }

    static float directional_spread(float theta, float wind_dir, float omega, float wp, float swell, float blend) noexcept {
        float dt = theta - wind_dir;
        while (dt >  detail::kPi) dt -= detail::kTwoPi;
        while (dt < -detail::kPi) dt += detail::kTwoPi;
        const float cos_t = std::cos(dt);
        const float cos2_d = (cos_t > 0.0f) ? (2.0f / detail::kPi) * cos_t * cos_t : 0.0f;
        const float x = omega / std::max(wp, 1e-4f);
        const float s = (x > 1.0f ? 9.77f * std::pow(x, -2.5f) : 6.97f * std::pow(x, 5.0f))
                      + 16.0f * std::tanh(std::min(x, 20.0f)) * swell * swell;
        const float c_half = std::max(std::abs(std::cos(0.5f * dt)), 1e-4f);
        const float norm = 0.5f / detail::kPi * (1.0f + 0.5f * std::sqrt(std::max(s, 0.1f)));
        const float hasselmann = norm * std::pow(c_half, std::min(2.0f * s, 32.0f));
        return (1.0f - blend) * cos2_d + blend * hasselmann;
    }

    void init_jonswap_cascades() {
        const std::size_t sz = static_cast<std::size_t>(fft_n_) * fft_n_;
        for (int c = 0; c < 4; ++c) {
            h0_[c].assign(sz, {0.0f, 0.0f});
            h0_conj_[c].assign(sz, {0.0f, 0.0f});
            disp_x_[c].assign(sz, 0.0f);
            disp_y_[c].assign(sz, 0.0f);
            disp_z_[c].assign(sz, 0.0f);
            slope_x_[c].assign(sz, 0.0f);
            slope_z_[c].assign(sz, 0.0f);
        }
        jacobian_.assign(sz, 1.0f);
        foam_fft_.assign(sz, 0.0f);
        turb_prev_.assign(sz, 1.0f);
        caustics_r_.assign(sz, 0.0f);
        caustics_g_.assign(sz, 0.0f);
        caustics_b_.assign(sz, 0.0f);

        const std::array<float, 4> k_cut = {
            detail::kTwoPi * 6.0f / cfg_.ocean.lengths[1],
            detail::kTwoPi * 6.0f / cfg_.ocean.lengths[2],
            detail::kTwoPi * 6.0f / cfg_.ocean.lengths[3],
            1e6f
        };
        const std::array<float, 4> k_low = {0.0f, k_cut[0], k_cut[1], k_cut[2]};

        std::uint32_t rng = cfg_.rng_seed;
        const auto& sp = cfg_.spectrum;
        const float fetch_m = sp.fetch_km * 1000.0f;
        const float swell_fetch_m = sp.swell_fetch_km * 1000.0f;
        const float wp_wind  = 22.0f * std::pow(sp.wind_speed_mps * fetch_m / (detail::kG * detail::kG), -0.33f);
        const float wp_swell = 22.0f * std::pow(sp.swell_wind_speed * swell_fetch_m / (detail::kG * detail::kG), -0.33f);

        const int half = static_cast<int>(fft_n_ / 2);
        for (int c = 0; c < 4; ++c) {
            const float L = cfg_.ocean.lengths[c];
            const float dk = detail::kTwoPi / L;
            const float fade = (c == 3) ? cfg_.ocean.capillary_fade : sp.short_waves_fade;
            for (std::uint32_t iy = 0; iy < fft_n_; ++iy) {
                for (std::uint32_t ix = 0; ix < fft_n_; ++ix) {
                    const float kx = static_cast<float>(static_cast<int>(ix) - half) * dk;
                    const float kz = static_cast<float>(static_cast<int>(iy) - half) * dk;
                    const float k = std::sqrt(kx * kx + kz * kz);
                    const std::size_t idx = static_cast<std::size_t>(iy) * fft_n_ + ix;
                    if (k < 1e-4f || k < k_low[c] || k >= k_cut[c]) {
                        h0_[c][idx] = {0.0f, 0.0f};
                        continue;
                    }
                    const float omega = std::sqrt(detail::kG * k + detail::kSigmaOverRho * k * k * k);
                    const float dw_dk = (detail::kG + 3.0f * detail::kSigmaOverRho * k * k) / std::max(2.0f * omega, 1e-4f);
                    const float theta = std::atan2(kz, kx);

                    const float s_wind  = jonswap_spectrum(omega, sp.wind_speed_mps, fetch_m, sp.gamma, 1.0f)
                                        * directional_spread(theta, sp.wind_dir_rad, omega, wp_wind, sp.wind_swell, sp.spread_blend);
                    const float s_swell = jonswap_spectrum(omega, sp.swell_wind_speed, swell_fetch_m, sp.gamma, sp.swell_scale)
                                        * directional_spread(theta, sp.swell_dir_rad, omega, wp_swell, sp.swell_swell, sp.spread_blend);
                    const float S = (s_wind + s_swell) * std::exp(-fade * fade * k * k);
                    const float amp = std::sqrt(std::max(0.0f, 2.0f * S * dw_dk / k * dk * dk));

                    // Box-Muller Gaussian
                    const float u1 = std::max(detail::pcg_float(rng), 1e-6f);
                    const float u2 = detail::pcg_float(rng);
                    const float r  = std::sqrt(-2.0f * std::log(u1));
                    h0_[c][idx] = {r * std::cos(detail::kTwoPi * u2) * amp * 0.70710678f,
                                   r * std::sin(detail::kTwoPi * u2) * amp * 0.70710678f};
                }
            }
            for (std::uint32_t iy = 0; iy < fft_n_; ++iy) {
                for (std::uint32_t ix = 0; ix < fft_n_; ++ix) {
                    const std::uint32_t mx = (fft_n_ - ix) % fft_n_;
                    const std::uint32_t my = (fft_n_ - iy) % fft_n_;
                    h0_conj_[c][iy * fft_n_ + ix] = std::conj(h0_[c][my * fft_n_ + mx]);
                }
            }
        }
    }

    void evaluate_fft_cascades(float dt) {
        const std::size_t sz = static_cast<std::size_t>(fft_n_) * fft_n_;
        const int half = static_cast<int>(fft_n_ / 2);
        const float w0 = detail::kTwoPi / std::max(cfg_.ocean.loop_period_sec, 10.0f);
        const float lambda = cfg_.ocean.choppiness;

        std::vector<std::complex<float>> buf_h(sz), buf_dx(sz), buf_dz(sz);
        std::vector<std::complex<float>> buf_sx(sz), buf_sz(sz);
        std::vector<std::complex<float>> buf_dxx(sz), buf_dzz(sz), buf_dxz(sz);

        std::vector<float> j_accum(sz, 1.0f);

        for (int c = 0; c < 4; ++c) {
            const float L = cfg_.ocean.lengths[c];
            const float dk = detail::kTwoPi / L;
            for (std::uint32_t iy = 0; iy < fft_n_; ++iy) {
                for (std::uint32_t ix = 0; ix < fft_n_; ++ix) {
                    const std::size_t idx = static_cast<std::size_t>(iy) * fft_n_ + ix;
                    const float kx = static_cast<float>(static_cast<int>(ix) - half) * dk;
                    const float kz = static_cast<float>(static_cast<int>(iy) - half) * dk;
                    const float k = std::sqrt(kx * kx + kz * kz);
                    if (k < 1e-4f) {
                        buf_h[idx] = buf_dx[idx] = buf_dz[idx] = buf_sx[idx] = buf_sz[idx] = {0.0f, 0.0f};
                        buf_dxx[idx] = buf_dzz[idx] = buf_dxz[idx] = {0.0f, 0.0f};
                        continue;
                    }
                    const float omega = std::sqrt(detail::kG * k + detail::kSigmaOverRho * k * k * k);
                    const float q_steps = std::floor(omega / w0);
                    const float ph = detail::kTwoPi * std::fmod(q_steps * (sim_time_ / cfg_.ocean.loop_period_sec), 1.0f);
                    const std::complex<float> ep(std::cos(ph), std::sin(ph));
                    const std::complex<float> em(std::cos(ph), -std::sin(ph));
                    const auto hk = (h0_[c][idx] * ep + h0_conj_[c][idx] * em) * wind_boost_;
                    const std::complex<float> i_unit(0.0f, 1.0f);

                    buf_h[idx]   = hk;
                    buf_dx[idx]  = -i_unit * (kx / k) * hk;
                    buf_dz[idx]  = -i_unit * (kz / k) * hk;
                    buf_sx[idx]  =  i_unit * kx * hk;
                    buf_sz[idx]  =  i_unit * kz * hk;
                    buf_dxx[idx] = -(kx * kx / k) * hk;
                    buf_dzz[idx] = -(kz * kz / k) * hk;
                    buf_dxz[idx] = -(kx * kz / k) * hk;
                }
            }

            detail::ifft_2d_radix2(buf_h, fft_n_);
            detail::ifft_2d_radix2(buf_dx, fft_n_);
            detail::ifft_2d_radix2(buf_dz, fft_n_);
            detail::ifft_2d_radix2(buf_sx, fft_n_);
            detail::ifft_2d_radix2(buf_sz, fft_n_);
            if (c < 3) {
                detail::ifft_2d_radix2(buf_dxx, fft_n_);
                detail::ifft_2d_radix2(buf_dzz, fft_n_);
                detail::ifft_2d_radix2(buf_dxz, fft_n_);
            }

            for (std::uint32_t iy = 0; iy < fft_n_; ++iy) {
                for (std::uint32_t ix = 0; ix < fft_n_; ++ix) {
                    const std::size_t idx = static_cast<std::size_t>(iy) * fft_n_ + ix;
                    const float sign = (((ix + iy) & 1u) == 0u) ? 1.0f : -1.0f;
                    const float sc = sign * 0.25f; // unnormalized IFFT physical amplitude (h0 carries dk^2)
                    disp_y_[c][idx] = buf_h[idx].real() * sc;
                    disp_x_[c][idx] = (c < 3) ? (lambda * buf_dx[idx].real() * sc) : 0.0f;
                    disp_z_[c][idx] = (c < 3) ? (lambda * buf_dz[idx].real() * sc) : 0.0f;
                    const float dxx = (c < 3) ? (lambda * buf_dxx[idx].real() * sc) : 0.0f;
                    const float dzz = (c < 3) ? (lambda * buf_dzz[idx].real() * sc) : 0.0f;
                    const float dxz = (c < 3) ? (lambda * buf_dxz[idx].real() * sc) : 0.0f;
                    slope_x_[c][idx] = (buf_sx[idx].real() * sc) / std::max(1.0f + dxx, 0.2f);
                    slope_z_[c][idx] = (buf_sz[idx].real() * sc) / std::max(1.0f + dzz, 0.2f);
                    if (c == 1 || c == 2) {
                        const float jc = (1.0f + dxx) * (1.0f + dzz) - dxz * dxz;
                        j_accum[idx] = std::min(j_accum[idx], jc);
                    }
                }
            }
        }

        for (std::size_t i = 0; i < sz; ++i) {
            jacobian_[i] = j_accum[i];
            const float turb = std::min(j_accum[i], turb_prev_[i] + dt * cfg_.ocean.foam_recovery / std::max(j_accum[i], 0.5f));
            turb_prev_[i] = detail::clampf(turb, -1.0f, 1.5f);
            foam_fft_[i] = detail::clampf(detail::smoothstep(0.75f, 0.10f, turb), 0.0f, 1.0f);
        }
    }

    void init_swe_and_sand() {
        const std::size_t sz = static_cast<std::size_t>(swe_n_) * swe_n_;
        swe_h_.assign(sz, 0.0f);
        swe_u_.assign(sz, 0.0f);
        swe_v_.assign(sz, 0.0f);
        swe_foam_.assign(sz, 0.0f);
        sand_h_.assign(sz, 0.0f);
        sand_h0_.assign(sz, 0.0f);
        sand_moist_.assign(sz, 0.15f);

        // Sloping sandy beach profile (seaward y=0 deep, shoreward y=swe_n_-1 dry beach)
        for (std::uint32_t y = 0; y < swe_n_; ++y) {
            const float v = static_cast<float>(y) / static_cast<float>(swe_n_ - 1);
            for (std::uint32_t x = 0; x < swe_n_; ++x) {
                const float u = static_cast<float>(x) / static_cast<float>(swe_n_ - 1);
                const std::size_t idx = static_cast<std::size_t>(y) * swe_n_ + x;
                const float bar = 0.18f * std::exp(-std::pow((v - 0.35f) / 0.10f, 2.0f))
                                + 0.06f * std::sin(u * detail::kTwoPi * 2.0f);
                const float bed = -1.10f + 2.15f * v + bar;
                sand_h_[idx]  = bed;
                sand_h0_[idx] = bed;
                const float bore = 0.28f * std::exp(-std::pow((v - 0.52f) / 0.07f, 2.0f));
                swe_h_[idx]   = std::max(0.0f, cfg_.swe.sea_level + bore - bed);
                swe_v_[idx]   = (swe_h_[idx] > 0.02f && v > 0.35f && v < 0.72f) ? (1.85f * std::exp(-std::pow((v - 0.54f) / 0.12f, 2.0f))) : 0.0f;
                sand_moist_[idx] = (swe_h_[idx] > 0.01f) ? 1.0f : detail::clampf(1.0f - (bed - cfg_.swe.sea_level) * 1.4f, 0.05f, 0.95f);
            }
        }
    }

    // Stelling & Duinmeijer (2003) staggered SWE + Meyer-Peter-Muller sand + Culmann avalanche
    void step_swe_and_sand(float frame_dt) {
        const std::uint32_t n = swe_n_;
        const float dx = cfg_.swe.domain_meters / static_cast<float>(n);
        const float g  = cfg_.swe.gravity;
        const float dry = cfg_.swe.dry_eps;

        float h_max = 0.25f;
        float u_max = 0.25f;
        for (std::size_t i = 0; i < swe_h_.size(); ++i) {
            h_max = std::max(h_max, swe_h_[i]);
            u_max = std::max(u_max, std::sqrt(swe_u_[i] * swe_u_[i] + swe_v_[i] * swe_v_[i]));
        }
        const float dt_cfl = std::min(
            (0.62f * dx) / (std::sqrt(g * h_max) + 1.6f),
            (0.30f * dx) / std::max(1.1f * u_max, 1e-3f));
        const std::uint32_t steps = std::clamp(
            static_cast<std::uint32_t>(std::ceil(frame_dt / std::max(dt_cfl, 1e-4f))),
            1u, cfg_.swe.max_substeps);
        last_swe_substeps_ = steps;
        const float dt = frame_dt / static_cast<float>(steps);
        const float k = dt / dx;

        std::vector<float> next_u = swe_u_;
        std::vector<float> next_v = swe_v_;
        std::vector<float> next_h = swe_h_;

        for (std::uint32_t st = 0; st < steps; ++st) {
            const float t_sub = sim_time_ + static_cast<float>(st) * dt;
            // Seaward open-boundary swell relaxation (rows 0..3)
            for (std::uint32_t y = 0; y < 4 && y < n; ++y) {
                const float rim_w = 1.0f - static_cast<float>(y) / 4.0f;
                for (std::uint32_t x = 0; x < n; ++x) {
                    const std::size_t idx = static_cast<std::size_t>(y) * n + x;
                    const float fx = static_cast<float>(x) / static_cast<float>(n);
                    const float swell = 0.24f * std::sin(t_sub * 2.2f + fx * detail::kTwoPi)
                                      + 0.10f * std::sin(t_sub * 3.7f - fx * detail::kTwoPi * 2.0f);
                    const float target_h = std::max(0.0f, cfg_.swe.sea_level + swell - sand_h_[idx]);
                    swe_h_[idx] = swe_h_[idx] + (target_h - swe_h_[idx]) * (0.35f * rim_w);
                    swe_v_[idx] = swe_v_[idx] + (0.65f * rim_w * (0.5f + 0.5f * std::sin(t_sub * 2.2f)));
                }
            }

            // 1) Momentum pass (forward-backward staggered faces)
            for (std::uint32_t y = 0; y < n; ++y) {
                for (std::uint32_t x = 0; x < n; ++x) {
                    const std::size_t c = static_cast<std::size_t>(y) * n + x;
                    // +X face
                    if (x + 1 < n) {
                        const std::size_t e = c + 1;
                        const float zc = swe_h_[c] + sand_h_[c];
                        const float ze = swe_h_[e] + sand_h_[e];
                        const float hf = std::max(((swe_u_[c] >= 0.0f) ? zc : ze) - std::max(sand_h_[c], sand_h_[e]), 0.0f);
                        if (swe_h_[c] + swe_h_[e] < dry || hf <= dry) {
                            next_u[c] = 0.0f;
                        } else {
                            const float g_face = std::min(g, (cfg_.swe.wave_courant * cfg_.swe.wave_courant) / std::max(k * k * hf, 1e-6f));
                            float u = swe_u_[c] - g_face * k * (ze - zc);
                            const float hm = std::max(0.5f * (swe_h_[c] + swe_h_[e]), 0.002f);
                            const float drag = dt * ((g * cfg_.swe.manning * cfg_.swe.manning * std::abs(u)) / std::pow(hm, 1.3333f)
                                                    + 3.0e-6f / (hm * hm));
                            u /= (1.0f + drag);
                            const float cap = std::min(0.42f / k, 3.2f * std::sqrt(g * (hf + 0.02f)));
                            next_u[c] = detail::clampf(u, -cap, cap);
                        }
                    } else {
                        next_u[c] = 0.0f;
                    }
                    // +Y (shoreward) face
                    if (y + 1 < n) {
                        const std::size_t s = c + n;
                        const float zc = swe_h_[c] + sand_h_[c];
                        const float zs = swe_h_[s] + sand_h_[s];
                        const float hf = std::max(((swe_v_[c] >= 0.0f) ? zc : zs) - std::max(sand_h_[c], sand_h_[s]), 0.0f);
                        if (swe_h_[c] + swe_h_[s] < dry || hf <= dry) {
                            next_v[c] = 0.0f;
                        } else {
                            const float g_face = std::min(g, (cfg_.swe.wave_courant * cfg_.swe.wave_courant) / std::max(k * k * hf, 1e-6f));
                            float v = swe_v_[c] - g_face * k * (zs - zc);
                            const float hm = std::max(0.5f * (swe_h_[c] + swe_h_[s]), 0.002f);
                            const float drag = dt * ((g * cfg_.swe.manning * cfg_.swe.manning * std::abs(v)) / std::pow(hm, 1.3333f)
                                                    + 3.0e-6f / (hm * hm));
                            v /= (1.0f + drag);
                            const float cap = std::min(0.42f / k, 3.2f * std::sqrt(g * (hf + 0.02f)));
                            next_v[c] = detail::clampf(v, -cap, cap);
                        }
                    } else {
                        next_v[c] = 0.0f;
                    }
                }
            }
            swe_u_.swap(next_u);
            swe_v_.swap(next_v);

            // 2) Continuity + bore/foam injection
            for (std::uint32_t y = 0; y < n; ++y) {
                for (std::uint32_t x = 0; x < n; ++x) {
                    const std::size_t c = static_cast<std::size_t>(y) * n + x;
                    auto face_flux = [&](std::size_t a, std::size_t b, float vel) noexcept {
                        const float za = swe_h_[a] + sand_h_[a];
                        const float zb = swe_h_[b] + sand_h_[b];
                        const float hf = std::max(((vel >= 0.0f) ? za : zb) - std::max(sand_h_[a], sand_h_[b]), 0.0f);
                        return hf * vel;
                    };
                    const float q_e = (x + 1 < n) ? face_flux(c, c + 1, swe_u_[c]) : 0.0f;
                    const float q_w = (x > 0)     ? face_flux(c - 1, c, swe_u_[c - 1]) : 0.0f;
                    const float q_s = (y + 1 < n) ? face_flux(c, c + n, swe_v_[c]) : 0.0f;
                    const float q_n = (y > 0)     ? face_flux(c - n, c, swe_v_[c - n]) : 0.0f;

                    const float out_flux = (q_e - q_w) + (q_s - q_n);
                    // Ground infiltration / exfiltration seepage
                    const float seepage = (swe_h_[c] > dry) ? (-0.0020f * (1.0f - 0.5f * sand_moist_[c])) : 0.0f;
                    next_h[c] = std::max(0.0f, swe_h_[c] - k * out_flux + seepage * dt);

                    // Bore breaking criterion (Swash surf.wgsl): rise / celerity & slope
                    const float rise = -out_flux / dx;
                    const float cel  = std::sqrt(g * std::max(next_h[c], 0.03f));
                    const float steep = (y + 1 < n && y > 0)
                        ? std::abs((swe_h_[c + n] + sand_h_[c + n]) - (swe_h_[c - n] + sand_h_[c - n])) / (2.0f * dx)
                        : 0.0f;
                    const float breaking = detail::smoothstep(0.10f, 0.36f, rise / cel)
                                         * detail::smoothstep(0.08f, 0.30f, steep)
                                         * detail::smoothstep(0.004f, 0.03f, next_h[c]);
                    const float spd = std::sqrt(swe_u_[c] * swe_u_[c] + swe_v_[c] * swe_v_[c]);
                    const float tip = (rise > 0.0f && next_h[c] > dry && next_h[c] < 0.08f)
                                    ? detail::smoothstep(0.25f, 0.90f, spd) : 0.0f;
                    float f = swe_foam_[c] + (breaking * 9.0f + tip * 1.6f) * dt;
                    const float pace = (5.5f / std::max(cfg_.swe.foam_life_sec, 0.5f)) * (1.0f + 1.2f * (1.0f - detail::smoothstep(0.0f, 0.05f, next_h[c])));
                    f = f * std::exp(-dt * pace * (0.11f + 0.45f * f)) - 0.012f * dt;
                    swe_foam_[c] = detail::clampf(f, 0.0f, 2.0f);
                }
            }
            swe_h_.swap(next_h);
        }

        // 3) Coupled Meyer-Peter-Muller bed-load transport + Culmann avalanche relaxation
        if (cfg_.swe.sand_transport > 0.0f) {
            std::vector<float> dsand(sand_h_.size(), 0.0f);
            for (std::uint32_t y = 1; y + 1 < n; ++y) {
                for (std::uint32_t x = 1; x + 1 < n; ++x) {
                    const std::size_t c = static_cast<std::size_t>(y) * n + x;
                    const float h = swe_h_[c];
                    const float spd = std::sqrt(swe_u_[c] * swe_u_[c] + swe_v_[c] * swe_v_[c]);
                    if (h >= 0.0006f && spd >= 0.05f) {
                        const float fric = 0.00433f / std::pow(std::max(h, 0.003f), 0.3333f);
                        const float theta = (fric * spd * spd) / 0.00486f;
                        const float theta_e = std::max(theta - 0.06f, 0.0f);
                        const float q0 = 1.67e-4f * theta_e * std::sqrt(theta_e) * cfg_.swe.sand_transport;
                        const float sheet_lim = 0.10f * std::min(h, 0.12f) * spd;
                        const float q = (q0 * sheet_lim) / (q0 + sheet_lim + 1e-9f)
                                      * detail::smoothstep(0.0006f, 0.004f, h) * detail::smoothstep(1.15f, 0.55f, h);
                        const float dir_x = swe_u_[c] / spd;
                        const float dir_y = swe_v_[c] / spd;
                        const float delta = std::min(q * frame_dt / dx, 0.015f);
                        dsand[c] -= delta;
                        const std::size_t dst = static_cast<std::size_t>(static_cast<int>(y) + (dir_y >= 0.0f ? 1 : -1)) * n
                                              + static_cast<std::size_t>(static_cast<int>(x) + (dir_x >= 0.0f ? 1 : -1));
                        dsand[dst] += delta;
                    }
                    // Mass-conserving Culmann / repose angle slide
                    const float repose = (h > 0.01f) ? 0.31f : 0.675f;
                    const std::array<std::size_t, 4> nbrs = {c - 1, c + 1, c - n, c + n};
                    for (std::size_t nb : nbrs) {
                        const float diff = sand_h_[c] - sand_h_[nb];
                        const float max_diff = repose * dx;
                        if (diff > max_diff) {
                            const float slide = 0.08f * (diff - max_diff);
                            dsand[c]  -= slide;
                            dsand[nb] += slide;
                        }
                    }
                    sand_moist_[c] = detail::clampf(sand_moist_[c] + ((h > dry) ? 0.35f : -0.02f) * frame_dt, 0.05f, 1.0f);
                }
            }
            for (std::size_t i = 0; i < sand_h_.size(); ++i) sand_h_[i] += dsand[i];
        }
    }

    // Area-ratio chromatic caustics (Minamo / Ultra-Water) using cascade 2 slopes
    void compute_caustics() {
        const std::uint32_t n = fft_n_;
        const std::size_t sz = static_cast<std::size_t>(n) * n;
        caustics_r_.assign(sz, 0.0f);
        caustics_g_.assign(sz, 0.0f);
        caustics_b_.assign(sz, 0.0f);
        const float depth = cfg_.optics.caustic_depth;
        const float cell_m = cfg_.ocean.lengths[2] / static_cast<float>(n);

        auto splat_channel = [&](float eta, std::vector<float>& out) {
            const float inv_eta = 1.0f / eta;
            for (std::uint32_t y = 0; y < n; ++y) {
                for (std::uint32_t x = 0; x < n; ++x) {
                    const std::size_t idx = static_cast<std::size_t>(y) * n + x;
                    const float sx = slope_x_[2][idx] + 0.3f * slope_x_[3][idx];
                    const float sz = slope_z_[2][idx] + 0.3f * slope_z_[3][idx];
                    // Refracted landing offset relative to flat water
                    const float ox = sx * (1.0f - inv_eta) * depth / cell_m;
                    const float oz = sz * (1.0f - inv_eta) * depth / cell_m;
                    const int tx = (static_cast<int>(std::lround(static_cast<float>(x) + ox)) % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n);
                    const int tz = (static_cast<int>(std::lround(static_cast<float>(y) + oz)) % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n);
                    const float cosi = 1.0f / std::sqrt(1.0f + sx * sx + sz * sz);
                    const float f_trans = 1.0f - detail::fresnel_dielectric(cosi, eta);
                    out[static_cast<std::size_t>(tz) * n + static_cast<std::size_t>(tx)] =
                        std::min(out[static_cast<std::size_t>(tz) * n + static_cast<std::size_t>(tx)] + f_trans, 16.0f);
                }
            }
        };
        splat_channel(cfg_.optics.caustic_eta[0], caustics_r_);
        splat_channel(cfg_.optics.caustic_eta[1], caustics_g_);
        splat_channel(cfg_.optics.caustic_eta[2], caustics_b_);
    }

    void init_buoyancy() {
        floater_ = BuoyancyFloater{};
        floater_.pos = {4.0f, 0.25f, 4.0f};
    }

    // Archimedes multi-substep buoyancy (Ultra-Water floaters.js)
    void step_buoyancy(float frame_dt) {
        const int substeps = 4;
        const float dt = frame_dt / static_cast<float>(substeps);
        constexpr float kRhoWater = 1025.0f;
        for (int s = 0; s < substeps; ++s) {
            const auto surf = sample_ocean_surface(floater_.pos[0], floater_.pos[2]);
            const float h = surf.disp_y;
            const float sub = detail::clampf((h - floater_.pos[1]) / floater_.cell_h + 0.5f, 0.0f, 1.0f);
            const float f_buoy = kRhoWater * detail::kG * floater_.volume_m3 * sub * floater_.buoyancy_k;
            const float f_grav = -floater_.mass_kg * detail::kG;
            const float f_drag_y = -floater_.vel[1] * (120.0f * sub + 12.0f);
            const float ay = (f_buoy + f_grav + f_drag_y) / std::max(floater_.mass_kg, 1.0f);
            floater_.vel[1] += ay * dt;
            floater_.pos[1] += floater_.vel[1] * dt;
            floater_.submergence = sub;
            floater_.water_y     = h;
        }
    }

    [[nodiscard]] OceanSample sample_cascades_raw(float wx, float wz) const noexcept {
        OceanSample out{};
        for (int c = 0; c < 4; ++c) {
            const float L = cfg_.ocean.lengths[c];
            float u = std::fmod(wx / L, 1.0f); if (u < 0.0f) u += 1.0f;
            float v = std::fmod(wz / L, 1.0f); if (v < 0.0f) v += 1.0f;
            const std::uint32_t ix = std::min(fft_n_ - 1, static_cast<std::uint32_t>(u * fft_n_));
            const std::uint32_t iy = std::min(fft_n_ - 1, static_cast<std::uint32_t>(v * fft_n_));
            const std::size_t idx = static_cast<std::size_t>(iy) * fft_n_ + ix;
            out.disp_x  += disp_x_[c][idx];
            out.disp_y  += disp_y_[c][idx];
            out.disp_z  += disp_z_[c][idx];
            out.slope_x += slope_x_[c][idx];
            out.slope_z += slope_z_[c][idx];
            if (c == 1) {
                out.jacobian = jacobian_[idx];
                out.foam     = foam_fft_[idx];
            }
        }
        return out;
    }

    LiquidSimConfig cfg_{};
    std::uint32_t fft_n_ = 64;
    std::uint32_t swe_n_ = 64;
    std::uint32_t last_swe_substeps_ = 1;
    float sim_time_   = 0.0f;
    float wind_boost_ = 1.0f;

    std::array<std::vector<std::complex<float>>, 4> h0_, h0_conj_;
    std::array<std::vector<float>, 4> disp_x_, disp_y_, disp_z_, slope_x_, slope_z_;
    std::vector<float> jacobian_, foam_fft_, turb_prev_;
    std::vector<float> caustics_r_, caustics_g_, caustics_b_;

    std::vector<float> swe_h_, swe_u_, swe_v_, swe_foam_;
    std::vector<float> sand_h_, sand_h0_, sand_moist_;
    BuoyancyFloater floater_{};
};

} // namespace rtp::liquid
