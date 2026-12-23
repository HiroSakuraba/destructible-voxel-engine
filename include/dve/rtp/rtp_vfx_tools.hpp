#pragma once
// RealTimeParticle (2026) — Interactive Authoring Tools, Force Rack, SDF Colliders,
// Color-Ramp Palettes, OpenEmber-Inspired Interactivity/SeekJob/Override Controls,
// Headless Job Manifest & 3DGS Preview Configuration
// Zero external dependencies (pure C++23).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace rtp::tools {

enum class EmitterShape : std::uint8_t {
    Sphere            = 0,
    RingTorus         = 1,
    ConeJet           = 2,
    HelixSpline       = 3,
    DualCollisionJets = 4,
};

[[nodiscard]] constexpr const char* emitter_shape_label(EmitterShape e) noexcept {
    switch (e) {
        case EmitterShape::Sphere:            return "Sphere Plume";
        case EmitterShape::RingTorus:         return "Ring / Portal Torus";
        case EmitterShape::ConeJet:           return "Cone Jet / Afterburner";
        case EmitterShape::HelixSpline:       return "Helix Spline / Tornado";
        case EmitterShape::DualCollisionJets: return "Dual Collision Jets";
    }
    return "Sphere Plume";
}

[[nodiscard]] inline std::optional<EmitterShape> parse_emitter_arg(std::string_view s) noexcept {
    if (s == "sphere") return EmitterShape::Sphere;
    if (s == "ring" || s == "torus") return EmitterShape::RingTorus;
    if (s == "cone" || s == "jet") return EmitterShape::ConeJet;
    if (s == "helix" || s == "spline") return EmitterShape::HelixSpline;
    if (s == "dual" || s == "collision") return EmitterShape::DualCollisionJets;
    return std::nullopt;
}

enum class ForceMode : std::uint8_t {
    Volume    = 0,
    Particles = 1,
    Both      = 2,
};

[[nodiscard]] constexpr const char* force_mode_label(ForceMode m) noexcept {
    switch (m) {
        case ForceMode::Volume:    return "Volume Grid Only";
        case ForceMode::Particles: return "GPU Particles Only";
        case ForceMode::Both:      return "Volume + Particles";
    }
    return "Volume + Particles";
}

[[nodiscard]] inline std::optional<ForceMode> parse_force_mode_arg(std::string_view s) noexcept {
    if (s == "volume" || s == "grid") return ForceMode::Volume;
    if (s == "particles" || s == "gpu") return ForceMode::Particles;
    if (s == "both" || s == "all") return ForceMode::Both;
    return std::nullopt;
}

enum class InteractiveScaleMode : std::uint8_t {
    Off     = 0,
    Half    = 1,
    Quarter = 2,
};

[[nodiscard]] constexpr const char* interactive_scale_label(InteractiveScaleMode m) noexcept {
    switch (m) {
        case InteractiveScaleMode::Off:     return "Off (Full Res)";
        case InteractiveScaleMode::Half:    return "Half (50% during drag)";
        case InteractiveScaleMode::Quarter: return "Quarter (25% during drag)";
    }
    return "Half (50% during drag)";
}

[[nodiscard]] constexpr float interactive_scale_factor(InteractiveScaleMode m) noexcept {
    switch (m) {
        case InteractiveScaleMode::Off:     return 1.0f;
        case InteractiveScaleMode::Half:    return 0.5f;
        case InteractiveScaleMode::Quarter: return 0.25f;
    }
    return 0.5f;
}

enum class ParamOverrideState : std::uint8_t {
    Untracked     = 0, // · default / live
    TimelineKeyed = 1, // ◆ driven by timeline morph
    Pinned        = 2, // ▮ locked against timeline/randomizer
};

[[nodiscard]] constexpr const char* override_chip_glyph(ParamOverrideState s) noexcept {
    switch (s) {
        case ParamOverrideState::Untracked:     return ".";
        case ParamOverrideState::TimelineKeyed: return "*";
        case ParamOverrideState::Pinned:        return "#";
    }
    return ".";
}

enum class ColliderShape : std::uint8_t {
    None        = 0,
    Sphere      = 1,
    Torus       = 2,
    GroundFloor = 3,
    Pillar      = 4,
};

[[nodiscard]] constexpr const char* collider_shape_label(ColliderShape c) noexcept {
    switch (c) {
        case ColliderShape::None:        return "None";
        case ColliderShape::Sphere:      return "Cut-Cell Sphere";
        case ColliderShape::Torus:       return "Cut-Cell Torus";
        case ColliderShape::GroundFloor: return "Ground Impact Plane";
        case ColliderShape::Pillar:      return "Vertical Pillar";
    }
    return "None";
}

[[nodiscard]] inline std::optional<ColliderShape> parse_collider_arg(std::string_view s) noexcept {
    if (s == "none")   return ColliderShape::None;
    if (s == "sphere") return ColliderShape::Sphere;
    if (s == "torus")  return ColliderShape::Torus;
    if (s == "floor" || s == "ground") return ColliderShape::GroundFloor;
    if (s == "pillar") return ColliderShape::Pillar;
    return std::nullopt;
}

enum class ColorPalette : std::uint8_t {
    PhysicalBlackbody = 0,
    ArcanePlasma      = 1,
    ToxicVenom        = 2,
    CryoFrost         = 3,
    CrimsonBurst      = 4,
    AshCloud          = 5,
};

[[nodiscard]] constexpr const char* color_palette_label(ColorPalette p) noexcept {
    switch (p) {
        case ColorPalette::PhysicalBlackbody: return "Physical Blackbody (Fire)";
        case ColorPalette::ArcanePlasma:      return "Arcane Plasma (Cyan-Violet)";
        case ColorPalette::ToxicVenom:        return "Toxic Venom (Acid Emerald)";
        case ColorPalette::CryoFrost:         return "Cryo Frost (Ice Blue)";
        case ColorPalette::CrimsonBurst:      return "Crimson Burst (Deep Red)";
        case ColorPalette::AshCloud:          return "Ash Cloud (Monochrome)";
    }
    return "Physical Blackbody (Fire)";
}

[[nodiscard]] inline std::optional<ColorPalette> parse_palette_arg(std::string_view s) noexcept {
    if (s == "fire" || s == "blackbody") return ColorPalette::PhysicalBlackbody;
    if (s == "plasma" || s == "arcane" || s == "magic") return ColorPalette::ArcanePlasma;
    if (s == "poison" || s == "toxic") return ColorPalette::ToxicVenom;
    if (s == "frost" || s == "cryo" || s == "ice") return ColorPalette::CryoFrost;
    if (s == "crimson" || s == "blood") return ColorPalette::CrimsonBurst;
    if (s == "ash" || s == "smoke") return ColorPalette::AshCloud;
    return std::nullopt;
}

enum class ViewportDebugMode : std::uint8_t {
    FinalShaded    = 0,
    DensityHeatmap = 1,
    TempHeatmap    = 2,
    VelocityRGB    = 3,
    NormalMap      = 4,
    BrickOccupancy = 5,
    SplatPreview   = 6,
};

[[nodiscard]] constexpr const char* debug_mode_label(ViewportDebugMode m) noexcept {
    switch (m) {
        case ViewportDebugMode::FinalShaded:    return "Final Lit + Emissive";
        case ViewportDebugMode::DensityHeatmap: return "Debug: Density Heatmap";
        case ViewportDebugMode::TempHeatmap:    return "Debug: Temperature (K)";
        case ViewportDebugMode::VelocityRGB:    return "Debug: 3D Velocity RGB";
        case ViewportDebugMode::NormalMap:      return "Debug: Gradient Normals";
        case ViewportDebugMode::BrickOccupancy: return "Debug: Sparse 8^3 Bricks";
        case ViewportDebugMode::SplatPreview:   return "3DGS Splat LOD Preview";
    }
    return "Final Lit + Emissive";
}

[[nodiscard]] inline std::optional<ViewportDebugMode> parse_view_mode_arg(std::string_view s) noexcept {
    if (s == "shaded" || s == "final") return ViewportDebugMode::FinalShaded;
    if (s == "density") return ViewportDebugMode::DensityHeatmap;
    if (s == "temp" || s == "temperature") return ViewportDebugMode::TempHeatmap;
    if (s == "velocity" || s == "vel") return ViewportDebugMode::VelocityRGB;
    if (s == "normals" || s == "normal") return ViewportDebugMode::NormalMap;
    if (s == "bricks" || s == "sparse") return ViewportDebugMode::BrickOccupancy;
    if (s == "splats" || s == "3dgs") return ViewportDebugMode::SplatPreview;
    return std::nullopt;
}

// Time-budgeted timeline scrub job (12 ms/frame budget, min 1 step)
struct SeekJob {
    bool          active{false};
    std::uint32_t target_frame{0};
    float         budget_ms{12.0f};
};

// Live channel preview telemetry (maxima across active 8^3 bricks)
struct ChannelPreviewStats {
    float         max_density{0.0f};
    float         max_temp_k{294.0f};
    float         max_speed{0.0f};
    std::uint32_t active_bricks{0};
    std::uint32_t splat_count{0};
};

struct StudioToolsState {
    EmitterShape         emitter_shape{EmitterShape::Sphere};
    float                emitter_radius{0.16f};
    float                emitter_weight{1.0f};     // Normalized 0..1 emitter blend weight
    float                emission_rate{1.0f};
    float                impulse_velocity{1.0f};
    ForceMode            force_mode{ForceMode::Both};

    ColliderShape        collider_shape{ColliderShape::None};
    float                collider_pos[3]{0.50f, 0.45f, 0.50f}; // Normalized domain coords [0..1]
    float                collider_radius{0.11f};

    float                point_force_strength{0.0f}; // + = radial blast, - = attractor/mana-well
    float                turbulence_freq{6.5f};
    float                turbulence_amp{1.0f};

    ColorPalette         palette{ColorPalette::PhysicalBlackbody};
    ViewportDebugMode    debug_view{ViewportDebugMode::FinalShaded};
    float                auto_turntable_dps{0.0f}; // Degrees/sec continuous orbit preview

    // OpenEmber-inspired interactivity & inspector controls
    InteractiveScaleMode interactive_scale{InteractiveScaleMode::Half};
    float                interactive_settle_ms{180.0f};
    float                interactive_cooldown_ms{0.0f};
    bool                 filter_keyed_only{false};
    ParamOverrideState   override_emission{ParamOverrideState::Untracked};
    ParamOverrideState   override_turbulence{ParamOverrideState::Untracked};
    ParamOverrideState   override_point_force{ParamOverrideState::Untracked};
    SeekJob              seek_job{};
    ChannelPreviewStats  channel_stats{};

    // 3DGS density-field splatting controls (inspired by 3merillon/mote)
    bool                 splat_atomic_opaque{false}; // True = 64-bit atomic silhouette, False = radix-sorted alpha
    float                splat_density_threshold{0.08f};
};

// Lightweight headless render-farm job manifest (--job job.json)
struct HeadlessJobSpec {
    std::string   preset;
    std::string   out_dir;
    std::string   export_target{"all"};
    std::uint32_t frames{8};
    std::uint32_t volume_frames{3};
    std::uint32_t width{1280};
    std::uint32_t height{720};
    std::uint64_t seed{1337};
    bool          export_bundle{true};
    bool          vdb_half_float{true};
    bool          export_3dgs{true};
};

inline bool load_headless_job_json(const std::filesystem::path& job_path, HeadlessJobSpec& out) {
    std::ifstream ifs(job_path);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string text = ss.str();

    auto extract_str = [&](std::string_view key) -> std::optional<std::string> {
        const std::string pat = "\"" + std::string(key) + "\"";
        const auto pos = text.find(pat);
        if (pos == std::string::npos) return std::nullopt;
        const auto col = text.find(':', pos + pat.size());
        if (col == std::string::npos) return std::nullopt;
        const auto q1 = text.find('"', col + 1);
        if (q1 == std::string::npos) return std::nullopt;
        const auto q2 = text.find('"', q1 + 1);
        if (q2 == std::string::npos) return std::nullopt;
        return text.substr(q1 + 1, q2 - q1 - 1);
    };
    auto extract_u64 = [&](std::string_view key) -> std::optional<std::uint64_t> {
        const std::string pat = "\"" + std::string(key) + "\"";
        const auto pos = text.find(pat);
        if (pos == std::string::npos) return std::nullopt;
        const auto col = text.find(':', pos + pat.size());
        if (col == std::string::npos) return std::nullopt;
        try {
            return std::stoull(text.substr(col + 1));
        } catch (...) {
            return std::nullopt;
        }
    };
    auto extract_bool = [&](std::string_view key) -> std::optional<bool> {
        const std::string pat = "\"" + std::string(key) + "\"";
        const auto pos = text.find(pat);
        if (pos == std::string::npos) return std::nullopt;
        const auto col = text.find(':', pos + pat.size());
        if (col == std::string::npos) return std::nullopt;
        const auto sub = text.substr(col + 1, 16);
        if (sub.find("true") != std::string::npos) return true;
        if (sub.find("false") != std::string::npos) return false;
        return std::nullopt;
    };

    const auto base_dir = job_path.has_parent_path() ? job_path.parent_path() : std::filesystem::current_path();
    if (auto s = extract_str("preset")) {
        std::filesystem::path p(*s);
        out.preset = p.is_relative() ? (base_dir / p).string() : p.string();
    }
    if (auto s = extract_str("out")) {
        std::filesystem::path p(*s);
        out.out_dir = p.is_relative() ? (base_dir / p).string() : p.string();
    }
    if (auto s = extract_str("target"))         out.export_target = *s;
    if (auto v = extract_u64("frames"))         out.frames = static_cast<std::uint32_t>(*v);
    if (auto v = extract_u64("volume_frames"))  out.volume_frames = static_cast<std::uint32_t>(*v);
    if (auto v = extract_u64("width"))          out.width = static_cast<std::uint32_t>(*v);
    if (auto v = extract_u64("height"))         out.height = static_cast<std::uint32_t>(*v);
    if (auto v = extract_u64("seed"))           out.seed = *v;
    if (auto b = extract_bool("export_bundle")) out.export_bundle = *b;
    if (auto b = extract_bool("vdb_half_float")) out.vdb_half_float = *b;
    if (auto b = extract_bool("export_3dgs"))   out.export_3dgs = *b;
    return true;
}

// Signed distance to active cut-cell solid collider in normalized [0..1]^3 domain
[[nodiscard]] inline float eval_collider_sdf(float nx, float ny, float nz, const StudioToolsState& st) noexcept {
    const float dx = nx - st.collider_pos[0];
    const float dy = ny - st.collider_pos[1];
    const float dz = nz - st.collider_pos[2];
    switch (st.collider_shape) {
        case ColliderShape::None:
            return 1.0f;
        case ColliderShape::Sphere:
            return std::sqrt(dx * dx + dy * dy + dz * dz) - st.collider_radius;
        case ColliderShape::Torus: {
            const float qx = std::sqrt(dx * dx + dz * dz) - st.collider_radius;
            return std::sqrt(qx * qx + dy * dy) - (st.collider_radius * 0.38f);
        }
        case ColliderShape::GroundFloor:
            return ny - std::clamp(st.collider_pos[1] * 0.4f, 0.05f, 0.45f);
        case ColliderShape::Pillar:
            return std::sqrt(dx * dx + dz * dz) - (st.collider_radius * 0.75f);
    }
    return 1.0f;
}

// Evaluates emission mask [0..1] for the selected interactive emitter shape
[[nodiscard]] inline float eval_emitter_mask(float nx, float ny, float nz,
                                             float t_sec, const StudioToolsState& st) noexcept {
    const float r = std::clamp(st.emitter_radius, 0.04f, 0.35f);
    const float w_scale = std::clamp(st.emitter_weight, 0.0f, 1.0f);
    if (w_scale <= 0.0f) return 0.0f;
    const float dx = nx - 0.5f, dz = nz - 0.5f;
    const float rad_xz = std::sqrt(dx * dx + dz * dz);

    switch (st.emitter_shape) {
        case EmitterShape::Sphere: {
            const float pr = r * (0.55f + 1.15f * std::clamp(ny - 0.14f, 0.0f, 0.8f));
            if (ny < 0.14f || ny > 0.86f || rad_xz >= pr) return 0.0f;
            const float c = 1.0f - rad_xz / pr;
            return w_scale * c * c * (3.0f - 2.0f * c);
        }
        case EmitterShape::RingTorus: {
            const float dy = ny - 0.32f;
            const float q = std::abs(rad_xz - r * 1.35f);
            const float d = std::sqrt(q * q + dy * dy);
            const float tube = r * 0.42f;
            if (d >= tube) return 0.0f;
            const float c = 1.0f - d / tube;
            return w_scale * c * c * (3.0f - 2.0f * c);
        }
        case EmitterShape::ConeJet: {
            if (ny < 0.15f || ny > 0.88f) return 0.0f;
            const float cone_r = 0.04f + r * 1.4f * (ny - 0.15f);
            if (rad_xz >= cone_r) return 0.0f;
            const float c = 1.0f - rad_xz / cone_r;
            return w_scale * c * c * (3.0f - 2.0f * c);
        }
        case EmitterShape::HelixSpline: {
            if (ny < 0.12f || ny > 0.88f) return 0.0f;
            const float ang = ny * 14.0f - t_sec * 4.5f;
            const float hr = r * (0.35f + 0.85f * ny);
            const float cx = 0.5f + hr * std::cos(ang);
            const float cz = 0.5f + hr * std::sin(ang);
            const float d = std::sqrt((nx - cx) * (nx - cx) + (nz - cz) * (nz - cz));
            const float w = 0.07f + 0.05f * ny;
            if (d >= w) return 0.0f;
            const float c = 1.0f - d / w;
            return w_scale * c * c * (3.0f - 2.0f * c);
        }
        case EmitterShape::DualCollisionJets: {
            const float dy = ny - 0.48f;
            const float d1 = std::sqrt((nx - 0.28f) * (nx - 0.28f) + dy * dy + dz * dz);
            const float d2 = std::sqrt((nx - 0.72f) * (nx - 0.72f) + dy * dy + dz * dz);
            const float d = std::min(d1, d2);
            if (d >= r) return 0.0f;
            const float c = 1.0f - d / r;
            return w_scale * c * c * (3.0f - 2.0f * c);
        }
    }
    return 0.0f;
}

// Evaluates emission color from selected palette + Planckian LUT fallback
[[nodiscard]] inline std::array<float, 3> eval_palette_emission(
    ColorPalette pal, float tn, const std::array<float, 4>& planck_rgb) noexcept
{
    tn = std::clamp(tn, 0.0f, 1.0f);
    switch (pal) {
        case ColorPalette::PhysicalBlackbody:
            return {planck_rgb[0], planck_rgb[1], planck_rgb[2]};
        case ColorPalette::ArcanePlasma:
            return {0.25f + 0.75f * tn * tn, 0.45f + 0.55f * tn, 1.0f};
        case ColorPalette::ToxicVenom:
            return {0.20f + 0.75f * tn * tn, 0.95f * std::sqrt(tn), 0.12f + 0.45f * tn * tn};
        case ColorPalette::CryoFrost:
            return {0.35f + 0.65f * tn, 0.72f + 0.28f * tn, 1.0f};
        case ColorPalette::CrimsonBurst:
            return {1.0f, 0.08f + 0.52f * tn * tn, 0.06f + 0.25f * tn * tn};
        case ColorPalette::AshCloud: {
            const float g = 0.25f + 0.75f * tn;
            return {g, g, g};
        }
    }
    return {planck_rgb[0], planck_rgb[1], planck_rgb[2]};
}

} // namespace rtp::tools
