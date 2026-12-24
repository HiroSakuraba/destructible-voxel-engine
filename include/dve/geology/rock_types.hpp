#pragma once
// ============================================================================
// DVE-ProceduralGeology — Rock types for sections, cores and hand samples (MIT)
//
//   rock_color(style, point)   colour of a rock at any scale. Grains, pebbles, layers and bands have
//                              real sizes in metres; what is smaller than `footprint` fades to its average.
//   metamorphosed(kind, ...)   what heat and pressure turn a rock into
//
// The colours are eyeballed for typical fresh rock. Hardness is on the Mohs scale of the main minerals.
// Tensile strengths sit inside the ranges of TU Freiberg's "Useful Numbers for Geotechnical Engineers"
// where it lists the rock; the others are estimates.
// ============================================================================

#include "geology_math.hpp"
#include "shape_builders.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dve::geo {

enum class RockKind : std::uint8_t {
    Conglomerate, RedSandstone, BuffSandstone, Siltstone, Shale, Limestone, Coal,              // sedimentary
    Granite, Pegmatite, Gabbro, Basalt, Andesite,                                              // igneous
    Slate, Schist, Gneiss, Marble, Quartzite, Hornfels,                                        // metamorphic
    FaultBreccia, VeinQuartz, Alluvium, Wood
};

struct RockInfo {
    RockKind kind;
    const char* id;
    const char* title;
    const char* family;
    float hardness;         // Mohs
    float brittleness;      // 0..1: cracks instead of bending
    float ductile_strength; // 0..1: resistance to flowing
    float tensile_mpa;
};

[[nodiscard]] inline std::span<const RockInfo> rock_list() noexcept {
    static constexpr std::array<RockInfo, 22> all{{
        {RockKind::Conglomerate, "conglomerate", "Conglomerate", "sedimentary", 6.0f, 0.5f, 0.6f, 4.0f},
        {RockKind::RedSandstone, "red_sandstone", "Red sandstone", "sedimentary", 6.0f, 0.6f, 0.65f, 6.0f},
        {RockKind::BuffSandstone, "buff_sandstone", "Buff sandstone", "sedimentary", 6.0f, 0.6f, 0.65f, 8.0f},
        {RockKind::Siltstone, "siltstone", "Siltstone", "sedimentary", 4.5f, 0.45f, 0.45f, 6.0f},
        {RockKind::Shale, "shale", "Shale", "sedimentary", 2.5f, 0.25f, 0.2f, 6.0f},
        {RockKind::Limestone, "limestone", "Limestone", "sedimentary", 3.0f, 0.55f, 0.5f, 12.0f},
        {RockKind::Coal, "coal", "Coal", "sedimentary", 2.0f, 0.8f, 0.25f, 1.5f},
        {RockKind::Granite, "granite", "Granite", "igneous", 6.5f, 0.8f, 0.9f, 10.0f},
        {RockKind::Pegmatite, "pegmatite", "Pegmatite", "igneous", 6.5f, 0.85f, 0.85f, 7.0f},
        {RockKind::Gabbro, "gabbro", "Gabbro", "igneous", 6.0f, 0.75f, 0.95f, 14.0f},
        {RockKind::Basalt, "basalt", "Basalt", "igneous", 6.0f, 0.85f, 0.95f, 18.0f},
        {RockKind::Andesite, "andesite", "Andesite porphyry", "igneous", 6.0f, 0.75f, 0.9f, 13.0f},
        {RockKind::Slate, "slate", "Slate", "metamorphic", 3.5f, 0.6f, 0.5f, 10.0f},
        {RockKind::Schist, "schist", "Garnet schist", "metamorphic", 4.0f, 0.3f, 0.4f, 6.0f},
        {RockKind::Gneiss, "gneiss", "Gneiss", "metamorphic", 6.0f, 0.65f, 0.8f, 9.0f},
        {RockKind::Marble, "marble", "Marble", "metamorphic", 3.0f, 0.45f, 0.4f, 7.0f},
        {RockKind::Quartzite, "quartzite", "Quartzite", "metamorphic", 7.0f, 0.95f, 0.95f, 17.0f},
        {RockKind::Hornfels, "hornfels", "Hornfels", "metamorphic", 6.5f, 0.85f, 0.9f, 15.0f},
        {RockKind::FaultBreccia, "fault_breccia", "Fault breccia", "fault rock", 3.0f, 0.3f, 0.2f, 1.0f},
        {RockKind::VeinQuartz, "vein_quartz", "Vein quartz", "vein", 7.0f, 0.95f, 0.95f, 10.0f},
        {RockKind::Alluvium, "alluvium", "River gravel and sand", "loose sediment", 2.0f, 0.0f, 0.05f, 0.0f},
        {RockKind::Wood, "wood", "Wood", "tray", 2.5f, 0.2f, 0.5f, 40.0f}}};
    return all;
}
[[nodiscard]] inline const RockInfo& rock_info(RockKind k) noexcept { return rock_list()[static_cast<std::size_t>(k)]; }
[[nodiscard]] inline const RockInfo* find_rock(std::string_view id) noexcept {
    for (const auto& r : rock_list()) if (id == r.id) return &r;
    return nullptr;
}

struct RockStyle {
    RockKind kind{RockKind::Granite};
    float grain{1.0f};                       // size of grains and layers, 1 = natural
    float hue{0.0f}, saturation{1.0f}, brightness{1.0f};
    Vec3  tint{1.0f, 1.0f, 1.0f};
    float veining{0.0f}, vein_scale{1.5f};   // veins per metre
    Vec3  vein_color{0.80f, 0.77f, 0.72f};
    float roughness{0.0f};                   // -1 polished .. 1 matt
    float hardness{6.0f}, brittleness{0.7f}, ductile_strength{0.8f}, tensile_mpa{8.0f};
    std::uint32_t seed{1U};
};
[[nodiscard]] inline RockStyle rock_style(RockKind k) noexcept {
    const RockInfo& r = rock_info(k);
    RockStyle s{};
    s.kind = k;
    s.hardness = r.hardness;
    s.brittleness = r.brittleness;
    s.ductile_strength = r.ductile_strength;
    s.tensile_mpa = r.tensile_mpa;
    return s;
}

// heat: 0..1 from a hot intrusion, without squeezing. grade: 0..1 burial, heat and pressure together
[[nodiscard]] inline RockKind metamorphosed(RockKind k, float heat, float grade) noexcept {
    const bool mud = k == RockKind::Shale || k == RockKind::Siltstone;
    const bool sand = k == RockKind::RedSandstone || k == RockKind::BuffSandstone;
    if (grade > 0.2f) {
        if (mud) return grade < 0.42f ? RockKind::Slate : (grade < 0.72f ? RockKind::Schist : RockKind::Gneiss);
        if (sand && grade > 0.35f) return RockKind::Quartzite;
        if (k == RockKind::Limestone && grade > 0.3f) return RockKind::Marble;
        if (k == RockKind::Granite && grade > 0.6f) return RockKind::Gneiss;
    }
    if (heat > 0.42f) {
        if (mud || k == RockKind::Slate) return RockKind::Hornfels;
        if (k == RockKind::Limestone) return RockKind::Marble;
        if (sand) return RockKind::Quartzite;
    }
    return k;
}

namespace rock_detail {
// How visible something of this size is when one sample covers `fp` metres
[[nodiscard]] inline float seen(float size, float fp) noexcept { return smoothstep(0.8f, 2.4f, size / fp); }
[[nodiscard]] inline Vec3 mix(Vec3 a, Vec3 b, float t) noexcept { return lerp3(a, b, clamp01(t)); }
[[nodiscard]] inline float unit(int i, int k, std::uint32_t seed) noexcept { return u32_to_unit(hash3i(i, k, 91, seed)); }

// Random light and dark layers along y; returns 0..1 for the layer and fades to 0.5 when too thin to see
[[nodiscard]] inline float layers(float y, float thick, float fp, std::uint32_t seed) noexcept {
    const float v = seen(thick, fp);
    if (v <= 0.0f) return 0.5f;
    const float q = y / thick;
    const int i = static_cast<int>(std::floor(q));
    const float f = q - static_cast<float>(i), w = std::min(0.5f, 0.12f + 0.5f * fp / thick);
    const float a = unit(i, 1, seed), b = unit(i + 1, 1, seed);
    return 0.5f + v * (a + (b - a) * smoothstep(1.0f - w, 1.0f, f) - 0.5f);
}
// Interlocking grains: a colour per grain, or the average when they are too small
template <std::size_t N>
[[nodiscard]] Vec3 grains(Vec3 p, float size, float fp, const std::array<std::pair<float, Vec3>, N>& kinds, std::uint32_t seed) noexcept {
    Vec3 mean{};
    for (const auto& [share, c] : kinds) mean = mean + c * share;
    const float v = seen(size, fp);
    if (v <= 0.0f) return mean;
    const auto cell = voronoi_3d(p * (1.0f / size), 0.95f, seed);
    float u = u32_to_unit(pcg_u32(cell.cell_id ^ seed));
    Vec3 c = kinds[N - 1].second;
    for (const auto& [share, col] : kinds) { if (u < share) { c = col; break; } u -= share; }
    c = c * (0.82f + 0.36f * u32_to_unit(pcg_u32(cell.cell_id + 77U)));
    return lerp3(mean, c, v);
}
// Rounded pebbles in a matrix
[[nodiscard]] inline Vec3 pebbles(Vec3 p, Vec3 matrix, float size, float fp, float share, std::uint32_t seed) noexcept {
    const std::array<Vec3, 6> kinds{Vec3{0.60f, 0.56f, 0.50f}, {0.30f, 0.29f, 0.28f}, {0.36f, 0.14f, 0.09f}, {0.48f, 0.32f, 0.26f}, {0.13f, 0.13f, 0.14f}, {0.46f, 0.36f, 0.22f}};
    const float v = seen(size, fp);
    if (v <= 0.0f) return lerp3(matrix, Vec3{0.38f, 0.30f, 0.25f}, 0.5f * share);
    const auto cell = voronoi_3d(Vec3{p.x, p.y * 1.5f, p.z} * (1.0f / size), 0.8f, seed);
    const std::uint32_t h = pcg_u32(cell.cell_id ^ seed);
    const float r = 0.30f + 0.26f * u32_to_unit(pcg_u32(h)), edge = 0.05f + 0.5f * fp / size;
    if (u32_to_unit(pcg_u32(h + 5U)) > share) return matrix;
    const float in = 1.0f - smoothstep(r - edge, r + edge, cell.f1);
    const Vec3 c = kinds[h % 6U] * (0.75f + 0.5f * u32_to_unit(pcg_u32(h + 9U)));
    return lerp3(matrix, c * (1.0f - 0.45f * smoothstep(r - 0.10f, r, cell.f1)), in * v);
}
} // namespace rock_detail

struct RockPoint {
    Vec3  p{};               // position in the rock's own frame, metres; y runs across the layers
    float footprint{0.05f};  // width of one sample
    float heat{0.0f}, grade{0.0f}, strain{0.0f}, chill{0.0f}; // baked, buried, bent, cooled quickly
};

[[nodiscard]] inline Vec3 rock_base_color(RockKind k, Vec3 p, float fp, float chill, std::uint32_t seed) noexcept {
    using namespace rock_detail;
    const auto stripe = [&](float y, float thick, std::uint32_t s) { return layers(y, thick, fp, seed + s); };
    const float cloudy = fbm_3d(p * 0.35f, 3, seed + 3U);
    switch (k) {
        case RockKind::Conglomerate: {
            Vec3 c = mix({0.30f, 0.19f, 0.125f}, {0.40f, 0.26f, 0.17f}, stripe(p.y + 0.15f * cloudy, 0.5f, 1U));
            for (const auto& [size, share] : {std::pair{0.011f, 0.72f}, {0.035f, 0.75f}, {0.11f, 0.66f}, {0.36f, 0.55f}}) c = pebbles(p, c, size, fp, share, seed + static_cast<std::uint32_t>(size * 1000.0f));
            return c;
        }
        case RockKind::RedSandstone:
        case RockKind::BuffSandstone: { // cross-bedded: sloping layers inside level sets
            const bool red = k == RockKind::RedSandstone;
            const float y = p.y + 0.10f * fbm_3d({p.x * 0.25f, 0.0f, p.z * 0.25f}, 2, seed), set = std::floor(y / 1.3f);
            const float lean = (unit(static_cast<int>(set), 4, seed) < 0.6f ? 0.45f : -0.38f) * (0.4f + unit(static_cast<int>(set), 5, seed));
            const float within = y - set * 1.3f, q = y + lean * p.x + 0.12f * within * within;
            const float t = 0.45f * stripe(q, 0.16f, 6U) + 0.35f * stripe(q, 0.035f, 7U) + 0.20f * stripe(y, 1.3f, 8U);
            Vec3 c = red ? mix({0.27f, 0.085f, 0.042f}, {0.56f, 0.27f, 0.15f}, t) : mix({0.46f, 0.31f, 0.16f}, {0.76f, 0.62f, 0.42f}, t);
            const std::array<std::pair<float, Vec3>, 4> tone{{{0.62f, {1.0f, 1.0f, 1.0f}}, {0.20f, {1.35f, 1.35f, 1.30f}}, {0.13f, {0.72f, 0.70f, 0.68f}}, {0.05f, {0.35f, 0.35f, 0.36f}}}};
            return c * grains(p, 0.0011f, fp, tone, seed + 9U);
        }
        case RockKind::Siltstone: {
            const float t = 0.5f * stripe(p.y, 0.09f, 1U) + 0.5f * stripe(p.y + 0.01f * cloudy, 0.018f, 2U);
            return mix({0.20f, 0.135f, 0.095f}, {0.42f, 0.32f, 0.23f}, t);
        }
        case RockKind::Shale: {
            const float t = 0.45f * stripe(p.y, 0.22f, 1U) + 0.35f * stripe(p.y, 0.045f, 2U) + 0.20f * stripe(p.y + 0.002f * cloudy, 0.004f, 3U);
            return mix({0.036f, 0.037f, 0.040f}, {0.155f, 0.150f, 0.140f}, t);
        }
        case RockKind::Limestone: {
            Vec3 c = mix({0.40f, 0.385f, 0.34f}, {0.63f, 0.61f, 0.55f}, 0.6f * stripe(p.y, 0.45f, 1U) + 0.4f * stripe(p.y, 0.10f, 2U));
            const float bed = 0.62f, off = std::abs(p.y / bed - std::floor(p.y / bed + 0.5f)) * bed; // thin mud partings
            c = c * (1.0f - 0.5f * (1.0f - smoothstep(0.010f, 0.030f + fp, off)) * seen(0.25f, fp));
            if (seen(0.012f, fp) > 0.0f) { // broken shells and sea-lily stems
                const auto v = voronoi_3d(p * 52.0f, 0.9f, seed + 5U);
                const float u = u32_to_unit(pcg_u32(v.cell_id)), r = 0.16f + 0.24f * u32_to_unit(pcg_u32(v.cell_id + 1U));
                if (u < 0.42f) c = mix(c, {0.80f, 0.78f, 0.72f}, (1.0f - smoothstep(0.03f, 0.07f, std::abs(v.f1 - r))) * seen(0.012f, fp));
                if (u > 0.80f) c = mix(c, {0.34f, 0.325f, 0.29f}, (1.0f - smoothstep(0.22f, 0.30f, v.f1)) * 0.7f);
                if (u < 0.12f) c = mix(c, {0.22f, 0.21f, 0.19f}, 1.0f - smoothstep(0.03f, 0.06f, v.f1));
            }
            return c;
        }
        case RockKind::Coal: return mix({0.006f, 0.006f, 0.007f}, {0.040f, 0.038f, 0.038f}, 0.5f * stripe(p.y, 0.05f, 1U) + 0.5f * stripe(p.y, 0.008f, 2U));
        case RockKind::Granite:
        case RockKind::Pegmatite: {
            const std::array<std::pair<float, Vec3>, 4> parts{{{0.34f, {0.62f, 0.36f, 0.27f}}, {0.28f, {0.66f, 0.63f, 0.57f}}, {0.27f, {0.34f, 0.33f, 0.33f}}, {0.11f, {0.030f, 0.027f, 0.025f}}}};
            const float size = k == RockKind::Pegmatite ? 0.055f : 0.0075f * (1.0f - 0.75f * chill);
            Vec3 c = grains(p + hash3f(1, 2, 3, seed) * (0.2f * cloudy), size, fp, parts, seed + 1U);
            if (k == RockKind::Granite) c = c * (1.0f + 0.10f * cloudy);
            return c;
        }
        case RockKind::Gabbro: {
            const std::array<std::pair<float, Vec3>, 4> parts{{{0.48f, {0.040f, 0.043f, 0.038f}}, {0.34f, {0.30f, 0.30f, 0.29f}}, {0.13f, {0.090f, 0.105f, 0.060f}}, {0.05f, {0.50f, 0.49f, 0.46f}}}};
            return grains({p.x, p.y * 1.6f, p.z}, 0.006f, fp, parts, seed + 1U);
        }
        case RockKind::Basalt: {
            Vec3 c = mix({0.030f, 0.031f, 0.034f}, {0.062f, 0.060f, 0.060f}, 0.5f + 0.8f * cloudy) * (1.0f - 0.5f * chill);
            const std::array<std::pair<float, Vec3>, 3> speck{{{0.86f, {1.0f, 1.0f, 1.0f}}, {0.10f, {2.6f, 2.6f, 2.5f}}, {0.04f, {1.6f, 2.1f, 0.9f}}}};
            c = c * grains(p, 0.0016f, fp, speck, seed + 2U);
            const auto col = voronoi_columns_2d({p.x / 0.55f, p.z / 0.55f}, kBasaltColumnJitter, seed + 4U); // columns stand along y
            const float gap = col.edge_distance * 1.1f;
            return mix({0.012f, 0.012f, 0.012f}, c * (0.80f + 0.4f * u32_to_unit(pcg_u32(col.cell_id))), smoothstep(0.0f, 0.02f + 1.2f * fp, gap) * 0.75f + 0.25f);
        }
        case RockKind::Andesite: {
            Vec3 c = mix({0.17f, 0.150f, 0.155f}, {0.27f, 0.235f, 0.235f}, 0.5f + cloudy);
            const float v = seen(0.008f, fp);
            if (v > 0.0f) {
                const auto g = voronoi_3d({p.x * 95.0f, p.y * 150.0f, p.z * 95.0f}, 0.95f, seed + 1U);
                const float u = u32_to_unit(pcg_u32(g.cell_id));
                if (u < 0.55f) c = lerp3(c, u < 0.42f ? Vec3{0.64f, 0.62f, 0.57f} : Vec3{0.028f, 0.028f, 0.030f}, (1.0f - smoothstep(0.30f, 0.36f, g.f1)) * v);
            }
            return lerp3(c, Vec3{0.32f, 0.29f, 0.28f}, 0.3f * (1.0f - v));
        }
        case RockKind::Slate: {
            const float t = 0.4f * stripe(p.y, 0.30f, 1U) + 0.35f * stripe(p.y, 0.012f, 2U) + 0.25f * stripe(p.y, 0.0025f, 3U);
            return mix({0.055f, 0.063f, 0.075f}, {0.175f, 0.185f, 0.195f}, t);
        }
        case RockKind::Schist: {
            const float y = p.y + 0.010f * fbm_3d(p * 11.0f, 3, seed + 1U) + 0.05f * fbm_3d(p * 1.4f, 2, seed + 2U);
            const float t = 0.30f * stripe(y, 0.34f, 3U) + 0.40f * stripe(y, 0.028f, 4U) + 0.30f * stripe(y, 0.005f, 5U);
            Vec3 c = mix({0.105f, 0.100f, 0.095f}, {0.46f, 0.44f, 0.40f}, t);
            const float v = seen(0.014f, fp);
            if (v > 0.0f) { // garnets
                const auto g = voronoi_3d(p * 34.0f, 0.8f, seed + 6U);
                if (u32_to_unit(pcg_u32(g.cell_id)) < 0.42f) c = lerp3(c, Vec3{0.17f, 0.018f, 0.024f}, (1.0f - smoothstep(0.24f, 0.29f, g.f1)) * v);
            }
            return c;
        }
        case RockKind::Gneiss: { // light and dark bands at several sizes, swirled
            const float y = p.y + 0.16f * fbm_3d(p * 0.9f, 3, seed + 1U) + 0.012f * fbm_3d(p * 14.0f, 2, seed + 2U);
            const float wide = stripe(y, 0.70f, 3U), mid = stripe(y, 0.13f, 4U), fine = stripe(y, 0.030f, 5U);
            const float t = smoothstep(0.43f, 0.57f, 0.18f * wide + 0.20f * mid + 0.62f * fine);
            const std::array<std::pair<float, Vec3>, 3> pale{{{0.45f, {0.62f, 0.46f, 0.38f}}, {0.35f, {0.62f, 0.60f, 0.55f}}, {0.20f, {0.36f, 0.35f, 0.34f}}}}, dark{{{0.62f, {0.045f, 0.042f, 0.040f}}, {0.24f, {0.24f, 0.23f, 0.21f}}, {0.14f, {0.42f, 0.38f, 0.34f}}}};
            return lerp3(grains({p.x, y * 2.2f, p.z}, 0.006f, fp, dark, seed + 6U), grains({p.x, y * 1.6f, p.z}, 0.008f, fp, pale, seed + 7U), t);
        }
        case RockKind::Marble: {
            const float swirl = fbm_3d(p * 1.3f + hash3f(3, 1, 2, seed), 4, seed + 1U), line = std::abs(fbm_3d(p * 2.6f + Vec3{swirl, swirl, swirl} * 1.6f, 4, seed + 2U));
            Vec3 c = mix({0.80f, 0.79f, 0.76f}, {0.62f, 0.61f, 0.60f}, 0.5f + 1.1f * swirl);
            c = mix(c, {0.30f, 0.31f, 0.33f}, (1.0f - smoothstep(0.0f, 0.045f + 0.6f * fp, line)) * 0.65f);
            const std::array<std::pair<float, Vec3>, 3> sugar{{{0.6f, {1.0f, 1.0f, 1.0f}}, {0.25f, {1.1f, 1.1f, 1.1f}}, {0.15f, {0.84f, 0.84f, 0.85f}}}};
            return c * grains(p, 0.0022f, fp, sugar, seed + 3U);
        }
        case RockKind::Quartzite: {
            const std::array<std::pair<float, Vec3>, 3> sugar{{{0.55f, {1.0f, 1.0f, 1.0f}}, {0.30f, {1.14f, 1.12f, 1.10f}}, {0.15f, {0.78f, 0.77f, 0.77f}}}};
            return mix({0.50f, 0.40f, 0.35f}, {0.72f, 0.65f, 0.59f}, 0.7f * stripe(p.y + 0.05f * cloudy, 0.24f, 1U) + 0.3f * stripe(p.y, 0.04f, 2U)) * grains(p, 0.0016f, fp, sugar, seed + 3U);
        }
        case RockKind::Hornfels: {
            Vec3 c = mix({0.062f, 0.055f, 0.066f}, {0.135f, 0.118f, 0.130f}, 0.5f + 0.7f * cloudy + 0.35f * (stripe(p.y, 0.16f, 1U) - 0.5f));
            const float v = seen(0.004f, fp);
            if (v > 0.0f) { const auto g = voronoi_3d(p * 190.0f, 0.9f, seed + 2U); if (u32_to_unit(pcg_u32(g.cell_id)) < 0.4f) c = lerp3(c, Vec3{0.026f, 0.024f, 0.030f}, (1.0f - smoothstep(0.26f, 0.34f, g.f1)) * v); }
            return c;
        }
        case RockKind::FaultBreccia: {
            Vec3 c = mix({0.27f, 0.155f, 0.085f}, {0.38f, 0.25f, 0.155f}, 0.5f + cloudy);
            for (const float size : {0.05f, 0.24f}) {
                const float v = seen(size, fp);
                if (v <= 0.0f) continue;
                const auto g = voronoi_3d(p * (1.0f / size), 1.0f, seed + static_cast<std::uint32_t>(size * 100.0f));
                const std::uint32_t h = pcg_u32(g.cell_id);
                const std::array<Vec3, 4> bits{Vec3{0.46f, 0.44f, 0.39f}, {0.32f, 0.13f, 0.075f}, {0.11f, 0.11f, 0.11f}, {0.50f, 0.36f, 0.21f}};
                if ((h & 7U) < 5U) c = lerp3(c, bits[(h >> 4U) & 3U], smoothstep(0.07f, 0.13f + fp / size, g.f2 - g.f1) * v);
            }
            return c;
        }
        case RockKind::VeinQuartz: return mix({0.66f, 0.64f, 0.60f}, {0.86f, 0.85f, 0.82f}, 0.5f + cloudy);
        case RockKind::Alluvium: {
            Vec3 c = mix({0.36f, 0.27f, 0.17f}, {0.54f, 0.43f, 0.29f}, 0.6f * stripe(p.y + 0.08f * cloudy, 0.18f, 1U) + 0.4f * stripe(p.y, 0.04f, 2U));
            return pebbles(p, pebbles(p, c, 0.05f, fp, 0.35f, seed + 3U), 0.22f, fp, 0.30f, seed + 4U);
        }
        case RockKind::Wood: {
            const float ring = layers(p.y + 0.010f * fbm_3d({p.x * 2.0f, p.y * 20.0f, p.z * 20.0f}, 3, seed), 0.0045f, fp, seed);
            return mix({0.30f, 0.17f, 0.075f}, {0.50f, 0.33f, 0.17f}, 0.35f * ring + 0.65f * (0.5f + 0.8f * fbm_3d({p.x * 0.8f, p.y * 9.0f, p.z * 9.0f}, 3, seed + 1U)));
        }
    }
    return {0.4f, 0.4f, 0.4f};
}

[[nodiscard]] inline SurfaceLook rock_look(const RockStyle& s, const RockPoint& at) noexcept {
    using namespace rock_detail;
    // The change of rock is patchy, as in a real baked zone
    const float patch = 0.10f * fbm_3d(at.p * 0.8f, 3, s.seed + 40U);
    const RockKind kind = metamorphosed(s.kind, at.heat > 0.0f ? at.heat + patch : 0.0f, at.grade > 0.0f ? at.grade + 0.6f * patch : 0.0f);
    const Vec3 p = at.p * (1.0f / s.grain);
    const float fp = at.footprint / s.grain;
    Vec3 c = rock_base_color(kind, p, fp, at.chill, s.seed);
    if (kind == s.kind && at.heat > 0.05f) c = c * (1.0f - 0.30f * smoothstep(0.05f, 0.42f, at.heat)); // darkened, not yet changed
    if (s.hue != 0.0f || s.saturation != 1.0f || s.brightness != 1.0f || s.tint.x != 1.0f || s.tint.y != 1.0f || s.tint.z != 1.0f) {
        // same colour maths as the mineral dials, on grey-preserving axes
        const float grey = (c.x + c.y + c.z) / 3.0f, a = s.hue * 0.01745329f, co = std::cos(a), si = std::sin(a) * 0.57735f, k = (1.0f - co) / 3.0f;
        const Vec3 h{c.x * (co + k) + c.y * (k - si) + c.z * (k + si), c.x * (k + si) + c.y * (co + k) + c.z * (k - si), c.x * (k - si) + c.y * (k + si) + c.z * (co + k)};
        c = (Vec3{grey, grey, grey} + (h - Vec3{grey, grey, grey}) * s.saturation) * s.tint * s.brightness;
        c = {std::max(c.x, 0.0f), std::max(c.y, 0.0f), std::max(c.z, 0.0f)};
    }
    if (s.veining > 0.0f) {
        const Vec3 q = p * s.vein_scale;
        const float a = std::abs(fbm_3d(q + Vec3{value_noise_3d(q * 0.7f, 5U), value_noise_3d(q * 0.7f, 6U), value_noise_3d(q * 0.7f, 7U)}, 3, s.seed + 50U));
        const float w = 0.05f * s.veining * (1.0f + value_noise_3d(q * 0.5f, s.seed + 51U));
        c = lerp3(c, s.vein_color, 1.0f - smoothstep(0.5f * w, w + 0.4f * fp * s.vein_scale, a));
    }
    // Cracks: brittle rock breaks where it was bent
    const float crack = clamp01(s.brittleness * (0.25f + 1.5f * at.strain) - 0.10f);
    if (crack > 0.0f && kind != RockKind::Basalt && kind != RockKind::Wood) {
        const float gap = 1.6f - 0.9f * crack, x = at.p.x / gap + 0.25f * value_noise_3d(at.p * 0.6f, s.seed + 60U), bed = std::floor(at.p.y / 1.9f);
        const float f = std::abs(x + 0.5f * unit(static_cast<int>(bed), 7, s.seed) - std::floor(x + 0.5f * unit(static_cast<int>(bed), 7, s.seed) + 0.5f)) * gap;
        c = c * (1.0f - 0.55f * std::min(1.0f, 2.0f * crack) * (1.0f - smoothstep(0.0f, 0.012f + 0.8f * at.footprint, f)) * seen(0.10f, at.footprint));
    }
    float rough = kind == RockKind::Coal ? 0.25f : (kind == RockKind::Schist || kind == RockKind::Slate ? 0.42f : (kind == RockKind::Marble || kind == RockKind::Quartzite || kind == RockKind::VeinQuartz ? 0.38f : 0.62f));
    rough = s.roughness < 0.0f ? rough * (1.0f + 0.9f * s.roughness) : rough + (0.95f - rough) * s.roughness;
    return {{clamp01(c.x), clamp01(c.y), clamp01(c.z)}, rough, 0.0f};
}

} // namespace dve::geo
