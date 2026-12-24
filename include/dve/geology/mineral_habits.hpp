#pragma once
// ============================================================================
// DVE-ProceduralGeology — How each mineral actually grows and colours itself (MIT)
//
// A mineral is rarely one flat colour: malachite grows as banded balls, fluorite is
// zoned, bornite is a patchwork of tarnish, pyrite has striped cube faces. Each entry
// here names a pattern, three colours and a scale; the pattern is solid, so cutting
// into the mineral shows the same bands and zones continuing inside.
//
// Colours and proportions were judged by eye from openly licensed specimen photographs
// on Wikimedia Commons. They are chosen for appearance and are not measurements.
// The HLSL mirror is EvalMineralHabit3D in shaders/common/mineral_patterns_3d.hlsli.
// ============================================================================

#include "geology_math.hpp"
#include "mineral_micro_optics.hpp"

#include <array>
#include <cmath>
#include <cstdint>

namespace dve::geo {

enum class HabitStyle : std::uint8_t {
    None = 0,
    GrowthBands,    // balls with rings: malachite, rhodochrosite, goethite, ooids
    CrystalFacets,  // interlocking crystals with flat faces, colour zones and striations
    BeddedBands,    // uneven colour layers along bedding
    Fibrous,        // silky fibres with a wavy light band
    TarnishPatches, // metal with patches of coloured oxide
    CloudVeins,     // soft clouds cut by thin veins
    Inclusions,     // threads of colour A inside a host of colours B and C
    Schiller,       // dark feldspar whose flash changes across each crystal
};

// Which flat faces a crystal shows. Used for surface detail and for whole crystal shapes.
enum class FacetSet : std::uint8_t { Cube = 0, Octahedron, Dodecahedron, Rhombohedron, QuartzPrism, Prism90, Prism56, Blade, Plate };

struct MineralHabit {
    std::uint16_t preset_id{0U};
    HabitStyle    style{HabitStyle::None};
    FacetSet      facets{FacetSet::Cube};
    float         scale_mm{10.0f};
    Vec3          a{};              // main colour (linear RGB)
    Vec3          b{};              // pale zones, bands or host
    Vec3          c{};              // dark zones, bands or veins
    float         relief{0.5f};     // how strongly faces and domes catch the light
    float         striation{0.0f};  // stripes on crystal faces
    Vec3          metallic{};       // metalness of colours a, b and c
    Vec3          mean{};           // average colour, filled in by mineral_habits()
    float         mean_metallic{0.0f};
};

// 96-byte GPU record: matches MineralHabitGPU in shaders/common/mineral_patterns_3d.hlsli
struct alignas(16) MineralHabitGPU {
    float a_style[4];
    float b_scale[4];      // w = scale in metres
    float c_relief[4];
    float mean_metal[4];
    float metal_abc_stri[4];
    float facets_pad[4];
};

// ----------------------------------------------------------------------------
// Crystal faces
// ----------------------------------------------------------------------------
[[nodiscard]] inline int facet_count(FacetSet s) noexcept {
    switch (s) {
        case FacetSet::Octahedron: return 4;
        case FacetSet::Dodecahedron: return 6;
        case FacetSet::QuartzPrism: return 9;
        case FacetSet::Plate: return 4;
        default: return 3;
    }
}

// Outward direction of face pair i; local y is the crystal's long axis.
[[nodiscard]] inline Vec3 facet_plane(FacetSet s, int i) noexcept {
    constexpr float r2 = 0.70710678f, r3 = 0.57735027f, h = 0.8660254f;
    const float sx = (i == 1 || i == 3) ? -1.0f : 1.0f;
    switch (s) {
        case FacetSet::Octahedron: return {sx * r3, r3, (i >= 2 ? -r3 : r3)};
        case FacetSet::Dodecahedron:
            if (i < 2) return {r2, sx * r2, 0.0f};
            if (i < 4) return {0.0f, r2, sx * r2};
            return {r2, 0.0f, (i == 5 ? -r2 : r2)};
        case FacetSet::Rhombohedron: {
            constexpr float sn = 0.702f, cn = 0.712f;
            return {i == 0 ? sn : -0.5f * sn, cn, i == 0 ? 0.0f : (i == 1 ? h * sn : -h * sn)};
        }
        case FacetSet::QuartzPrism: {
            const int k = i % 3;
            const Vec3 side{k == 0 ? 1.0f : (k == 1 ? 0.5f : -0.5f), 0.0f, k == 0 ? 0.0f : h};
            if (i < 3) return side;
            const float up = i < 6 ? 0.618f : -0.618f; // sloping faces that close the point
            return {side.x * 0.786f, up, side.z * 0.786f};
        }
        case FacetSet::Prism56: // the 56 / 124 degree cross-section of amphiboles
            if (i == 2) return {0.0f, 1.0f, 0.0f};
            return {0.4695f, 0.0f, i == 0 ? 0.8829f : -0.8829f};
        case FacetSet::Plate: {
            if (i == 3) return {0.0f, 1.0f, 0.0f};
            return {i == 0 ? 1.0f : (i == 1 ? 0.5f : -0.5f), 0.0f, i == 0 ? 0.0f : h};
        }
        default: return {i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f};
    }
}

struct CrystalFrame {
    Vec3 u{}, axis{}, v{};
    [[nodiscard]] Vec3 to_local(Vec3 p) const noexcept { return {dot3(p, u), dot3(p, axis), dot3(p, v)}; }
    [[nodiscard]] Vec3 to_world(Vec3 p) const noexcept { return u * p.x + axis * p.y + v * p.z; }
};

[[nodiscard]] inline CrystalFrame crystal_frame(Vec3 axis) noexcept {
    const Vec3 up = std::abs(axis.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 u = normalize3(cross3(up, axis));
    return {u, axis, cross3(axis, u)};
}

namespace habit_detail {

[[nodiscard]] inline float band_level(float r, std::uint32_t seed) noexcept {
    const float k = std::floor(r);
    const auto i = static_cast<std::int32_t>(k);
    const float lo = u32_to_unit(hash3i(i, 5, 9, seed)), hi = u32_to_unit(hash3i(i + 1, 5, 9, seed));
    return lo + (hi - lo) * smoothstep(0.7f, 1.0f, r - k);
}

struct Pattern {
    float wb{0.0f};
    float wc{0.0f};
    Vec3  tilt{};          // added to the surface normal
    float ao{1.0f};
    float height{0.5f};
    float shade{1.0f};
    float film_shift{0.0f}; // nanometres
    float film_gain{1.0f};
};

// Stripe across a face: x = level in [0, 1], used for shade and slope
[[nodiscard]] inline float stripe(float x, std::uint32_t seed) noexcept {
    return u32_to_unit(hash3i(static_cast<std::int32_t>(std::floor(x)), 3, 1, seed));
}

// Colour zones of one crystal. edge = distance to its nearest face (0 at the face, ~0.4 in the core).
inline void crystal_zones(Pattern& o, float edge, float crystal_hash, float striation, float stripe_level) noexcept {
    const float core = smoothstep(0.16f, 0.36f, edge + 0.10f * (crystal_hash - 0.5f));
    const float rim = 1.0f - smoothstep(0.015f, 0.07f, edge);
    const float dark = smoothstep(0.50f, 1.0f, crystal_hash);
    o.wb = 0.85f * core;
    o.wc = clamp01(std::max(0.55f * rim, 0.65f * dark) * (1.0f - 0.6f * core));
    o.shade = 1.0f + 0.45f * striation * (stripe_level - 0.5f);
}

[[nodiscard]] inline Pattern pattern(const MineralHabit& h, Vec3 p, Vec3 n, float bedding, std::uint32_t seed) noexcept {
    Pattern o{};
    const float inv = 1000.0f / std::max(h.scale_mm, 0.05f);
    const Vec3 q = p * inv;
    switch (h.style) {
        case HabitStyle::GrowthBands: {
            const auto g = voronoi_3d(q, 0.85f, seed ^ 0xB07U);
            const float level = band_level(g.f1 * 13.0f + 0.9f * fbm_3d(q * 2.2f, 2, seed), seed ^ 0xB1U);
            o.wb = smoothstep(0.55f, 0.85f, level);
            o.wc = 1.0f - smoothstep(0.12f, 0.40f, level);
            const Vec3 out = q - g.cell_center;
            o.tilt = (out - n * dot3(out, n)) * (1.6f * h.relief);
            const float groove = smoothstep(0.0f, 0.10f, g.edge_distance);
            o.ao = 0.55f + 0.45f * groove;
            o.height = clamp01(1.0f - g.f1);
            break;
        }
        case HabitStyle::CrystalFacets: {
            const auto g = voronoi_3d(q, 0.90f, seed ^ 0xFACEU);
            const CrystalFrame f = crystal_frame(g.cell_axis);
            const Vec3 local = f.to_local(q - g.cell_center), nl = f.to_local(n);
            int best = 0;
            float best_dot = -1.0f;
            for (int i = 0; i < facet_count(h.facets); ++i) {
                const float d = std::abs(dot3(facet_plane(h.facets, i), nl));
                if (d > best_dot) { best_dot = d; best = i; }
            }
            Vec3 face = facet_plane(h.facets, best);
            if (dot3(face, nl) < 0.0f) face = face * -1.0f;
            const float ch = u32_to_unit(g.cell_id);
            // Pyrite-style stripes turn 90 degrees from one cube face to the next
            Vec3 along{0.0f, 1.0f, 0.0f};
            if (h.facets == FacetSet::Cube) along = facet_plane(FacetSet::Cube, (best + 1) % 3);
            else if (h.facets != FacetSet::QuartzPrism) along = {0.7071f, 0.0f, 0.7071f};
            const float level = stripe(dot3(local, along) * 26.0f, g.cell_id);
            crystal_zones(o, g.edge_distance, ch, h.striation, level);
            o.tilt = (f.to_world(face) - n) * h.relief + f.to_world(along) * (0.30f * h.striation * (level - 0.5f));
            o.ao = 0.60f + 0.40f * smoothstep(0.0f, 0.05f, g.edge_distance);
            o.height = clamp01(0.35f + 0.4f * ch + 0.5f * g.edge_distance);
            break;
        }
        case HabitStyle::BeddedBands: {
            const float r = bedding * inv + 0.45f * fbm_3d(q * 0.35f, 3, seed);
            const float level = band_level(r, seed ^ 0xBEDU);
            o.wb = smoothstep(0.55f, 0.85f, level);
            o.wc = 1.0f - smoothstep(0.10f, 0.38f, level);
            o.shade = 1.0f + 0.16f * fbm_3d(q * 2.5f, 3, seed + 7U);
            o.height = 0.35f + 0.4f * level;
            break;
        }
        case HabitStyle::Fibrous: {
            // Fibres stand up; streaks are long in y and thin across it
            const float streak = fbm_3d(q * Vec3{5.0f, 0.35f, 5.0f}, 3, seed);
            const float wave = std::sin(q.y * 1.7f + 1.4f * fbm_3d(q * Vec3{0.7f, 0.2f, 0.7f}, 2, seed + 5U) + 0.8f * streak);
            o.wb = smoothstep(0.15f, 0.95f, wave + 0.5f * streak);
            o.wc = 1.0f - smoothstep(-0.95f, -0.25f, wave + 0.7f * streak);
            o.tilt = Vec3{streak, 0.0f, fbm_3d(q * Vec3{5.0f, 0.35f, 5.0f}, 2, seed + 9U)} * (0.5f * h.relief);
            o.shade = 1.0f + 0.35f * streak;
            o.height = clamp01(0.5f + 0.4f * streak);
            break;
        }
        case HabitStyle::TarnishPatches: {
            const auto g = voronoi_3d(q * 1.7f, 0.95f, seed ^ 0x7A2U);
            const float ch = u32_to_unit(g.cell_id) - 0.5f;
            o.wb = smoothstep(-0.05f, 0.22f, fbm_3d(q * 0.8f, 3, seed + 1U) + 0.25f * ch);
            o.wc = smoothstep(0.02f, 0.25f, fbm_3d(q * 1.1f, 3, seed + 2U) - 0.20f * ch);
            o.tilt = g.cell_axis * (0.45f * h.relief);
            o.film_shift = 190.0f * fbm_3d(q * 0.9f, 3, seed + 3U) + 90.0f * ch;
            o.film_gain = 0.35f + 0.65f * std::max(o.wb, o.wc);
            o.ao = 0.75f + 0.25f * smoothstep(0.0f, 0.08f, g.edge_distance);
            o.height = 0.5f + 0.6f * ch;
            break;
        }
        case HabitStyle::CloudVeins: {
            const Vec3 warp{fbm_3d(q * 0.7f, 3, seed + 1U), fbm_3d(q * 0.7f, 3, seed + 2U), fbm_3d(q * 0.7f, 3, seed + 3U)};
            const float vein = std::abs(fbm_3d(q * 0.6f + warp * 1.3f, 4, seed + 4U));
            const float where = smoothstep(-0.15f, 0.25f, fbm_3d(q * 0.35f, 2, seed + 5U));
            o.wb = smoothstep(-0.20f, 0.35f, fbm_3d(q + warp, 3, seed + 6U));
            o.wc = (1.0f - smoothstep(0.0f, 0.055f, vein)) * where;
            break;
        }
        case HabitStyle::Inclusions: {
            const Vec3 warp{fbm_3d(q, 2, seed + 1U), fbm_3d(q, 2, seed + 2U), fbm_3d(q, 2, seed + 3U)};
            const float thread = std::abs(fbm_3d(q * 0.8f + warp, 3, seed + 4U));
            const float where = smoothstep(-0.10f, 0.15f, fbm_3d(q * 0.45f, 2, seed + 5U));
            const float host = 1.0f - (1.0f - smoothstep(0.05f, 0.075f, thread)) * where;
            o.wb = host;
            o.wc = host * 0.6f * smoothstep(-0.1f, 0.4f, fbm_3d(q * 1.3f, 3, seed + 6U));
            o.tilt = warp * (0.6f * h.relief * (1.0f - host));
            o.height = 0.7f - 0.3f * host;
            break;
        }
        case HabitStyle::Schiller: {
            const auto g = voronoi_3d(q, 0.85f, seed ^ 0x1AB2U);
            const float ch = u32_to_unit(g.cell_id);
            const CrystalFrame f = crystal_frame(g.cell_axis);
            const Vec3 local = f.to_local(q - g.cell_center);
            const float twin = stripe(local.x * 22.0f, g.cell_id);
            o.wb = 0.8f * smoothstep(0.75f, 1.0f, twin);
            o.wc = 1.0f - smoothstep(0.0f, 0.03f, g.edge_distance);
            o.film_shift = 190.0f * (ch - 0.5f) + 110.0f * fbm_3d(q * 1.4f, 3, seed + 3U);
            o.film_gain = smoothstep(-0.35f, 0.10f, fbm_3d(q * 1.1f, 2, seed + 4U));
            o.tilt = g.cell_axis * (0.25f * h.relief);
            o.ao = 0.80f + 0.20f * smoothstep(0.0f, 0.04f, g.edge_distance);
            break;
        }
        case HabitStyle::None: break;
    }
    return o;
}

[[nodiscard]] inline Vec3 mix_color(const MineralHabit& h, const Pattern& o) noexcept {
    const Vec3 c = lerp3(lerp3(h.a, h.b, clamp01(o.wb)), h.c, clamp01(o.wc)) * o.shade;
    return {clamp01(c.x), clamp01(c.y), clamp01(c.z)};
}

[[nodiscard]] inline float mix_metal(const MineralHabit& h, const Pattern& o) noexcept {
    const float ab = h.metallic.x + (h.metallic.y - h.metallic.x) * clamp01(o.wb);
    return ab + (h.metallic.z - ab) * clamp01(o.wc);
}

} // namespace habit_detail

[[nodiscard]] inline const std::array<MineralHabit, 52>& mineral_habits() noexcept {
    using S = HabitStyle;
    using F = FacetSet;
    static const std::array<MineralHabit, 52> kAll = [] {
        constexpr Vec3 metal{1.0f, 1.0f, 1.0f};
        std::array<MineralHabit, 52> t = {{
            // Layered and massive rocks
            {5, S::BeddedBands, F::Cube, 14.0f, {.46f, .36f, .22f}, {.56f, .47f, .32f}, {.32f, .22f, .11f}, .2f, 0, {}},
            {6, S::BeddedBands, F::Cube, 18.0f, {.40f, .155f, .065f}, {.52f, .27f, .14f}, {.25f, .075f, .032f}, .2f, 0, {}},
            {7, S::BeddedBands, F::Cube, 20.0f, {.60f, .49f, .33f}, {.70f, .62f, .48f}, {.46f, .30f, .14f}, .2f, 0, {}},
            {11, S::CloudVeins, F::Cube, 60.0f, {.50f, .47f, .40f}, {.60f, .57f, .50f}, {.70f, .68f, .63f}, .2f, 0, {}},
            {12, S::GrowthBands, F::Cube, 0.9f, {.60f, .52f, .38f}, {.72f, .66f, .54f}, {.42f, .33f, .21f}, .5f, 0, {}},
            {13, S::CloudVeins, F::Cube, 90.0f, {.82f, .81f, .77f}, {.86f, .85f, .82f}, {.68f, .66f, .60f}, .1f, 0, {}},
            {14, S::BeddedBands, F::Cube, 9.0f, {.62f, .49f, .32f}, {.76f, .69f, .56f}, {.38f, .21f, .095f}, .3f, 0, {}},
            {15, S::CloudVeins, F::Cube, 40.0f, {.54f, .48f, .40f}, {.62f, .57f, .50f}, {.40f, .33f, .25f}, .2f, 0, {}},
            {16, S::BeddedBands, F::Cube, 12.0f, {.27f, .050f, .028f}, {.17f, .17f, .18f}, {.045f, .042f, .045f}, .2f, 0, {0.0f, 0.6f, 0.4f}},
            {17, S::CloudVeins, F::Cube, 22.0f, {.31f, .045f, .022f}, {.42f, .13f, .055f}, {.62f, .56f, .50f}, .1f, 0, {}},
            {33, S::BeddedBands, F::Cube, 7.0f, {.54f, .38f, .31f}, {.68f, .57f, .50f}, {.36f, .22f, .18f}, .2f, 0, {}},
            {34, S::BeddedBands, F::Cube, 16.0f, {.010f, .010f, .011f}, {.020f, .019f, .019f}, {.006f, .006f, .007f}, .1f, 0, {}},
            {35, S::CloudVeins, F::Cube, 26.0f, {.013f, .009f, .008f}, {.17f, .042f, .015f}, {.008f, .006f, .006f}, .1f, 0, {}},
            {42, S::CloudVeins, F::Plate, 14.0f, {.15f, .32f, .17f}, {.36f, .46f, .33f}, {.60f, .62f, .55f}, .2f, 0, {}},
            {47, S::CloudVeins, F::Cube, 110.0f, {.80f, .80f, .78f}, {.72f, .73f, .73f}, {.34f, .35f, .37f}, .1f, 0, {}},
            {48, S::CloudVeins, F::Cube, 45.0f, {.055f, .145f, .080f}, {.020f, .055f, .036f}, {.58f, .64f, .56f}, .2f, 0, {}},
            {49, S::CloudVeins, F::Cube, 50.0f, {.66f, .44f, .41f}, {.76f, .62f, .58f}, {.52f, .28f, .25f}, .1f, 0, {}},
            // Quartz family and other silicates
            {50, S::CloudVeins, F::Cube, 16.0f, {.20f, .37f, .21f}, {.34f, .48f, .33f}, {.09f, .20f, .10f}, .2f, 0, {}},
            {52, S::CloudVeins, F::QuartzPrism, 25.0f, {.80f, .79f, .76f}, {.68f, .68f, .67f}, {.58f, .50f, .38f}, .1f, 0, {}},
            {53, S::CrystalFacets, F::QuartzPrism, 16.0f, {.120f, .078f, .050f}, {.30f, .23f, .17f}, {.020f, .014f, .010f}, .45f, .35f, {}},
            {54, S::CrystalFacets, F::QuartzPrism, 14.0f, {.24f, .095f, .40f}, {.64f, .58f, .70f}, {.075f, .018f, .17f}, .45f, .30f, {}},
            {55, S::CrystalFacets, F::QuartzPrism, 14.0f, {.62f, .33f, .055f}, {.78f, .65f, .36f}, {.36f, .13f, .016f}, .45f, .30f, {}},
            {56, S::CloudVeins, F::QuartzPrism, 30.0f, {.70f, .40f, .40f}, {.80f, .60f, .58f}, {.86f, .78f, .76f}, .1f, 0, {}},
            {57, S::Fibrous, F::Blade, 7.0f, {.36f, .17f, .030f}, {.66f, .40f, .085f}, {.045f, .021f, .009f}, .5f, 0, {}},
            {58, S::CrystalFacets, F::Prism90, 22.0f, {.60f, .34f, .25f}, {.68f, .47f, .37f}, {.47f, .22f, .15f}, .40f, .45f, {}},
            {59, S::CrystalFacets, F::Prism90, 20.0f, {.085f, .37f, .33f}, {.34f, .56f, .50f}, {.045f, .24f, .23f}, .40f, .60f, {}},
            {64, S::CloudVeins, F::Plate, 15.0f, {.42f, .30f, .47f}, {.56f, .46f, .60f}, {.66f, .62f, .67f}, .2f, 0, {}},
            {65, S::CrystalFacets, F::Prism90, 7.0f, {.22f, .30f, .035f}, {.38f, .46f, .11f}, {.09f, .13f, .012f}, .45f, 0, {}},
            {25, S::Schiller, F::Prism90, 30.0f, {.060f, .066f, .074f}, {.095f, .10f, .11f}, {.030f, .032f, .035f}, .4f, 0, {}},
            {60, S::Schiller, F::Prism90, 26.0f, {.62f, .63f, .65f}, {.72f, .73f, .75f}, {.48f, .48f, .49f}, .3f, 0, {}},
            {61, S::Schiller, F::Prism90, 40.0f, {.048f, .054f, .062f}, {.080f, .086f, .096f}, {.022f, .024f, .027f}, .4f, 0, {}},
            // Accessory minerals, carbonates, halides, sulfates
            {66, S::CrystalFacets, F::Dodecahedron, 11.0f, {.155f, .011f, .012f}, {.27f, .028f, .022f}, {.036f, .004f, .005f}, .50f, .15f, {}},
            {67, S::CrystalFacets, F::Blade, 15.0f, {.10f, .20f, .46f}, {.030f, .075f, .30f}, {.44f, .54f, .62f}, .45f, .70f, {}},
            {68, S::CrystalFacets, F::Blade, 7.0f, {.120f, .155f, .016f}, {.25f, .29f, .045f}, {.022f, .032f, .006f}, .45f, .65f, {}},
            {69, S::CrystalFacets, F::Prism56, 9.0f, {.016f, .019f, .017f}, {.030f, .036f, .031f}, {.007f, .008f, .008f}, .50f, .60f, {}},
            {70, S::GrowthBands, F::Cube, 18.0f, {.016f, .165f, .080f}, {.12f, .42f, .24f}, {.005f, .042f, .022f}, .60f, 0, {}},
            {71, S::CrystalFacets, F::Prism90, 7.0f, {.007f, .020f, .155f}, {.018f, .075f, .42f}, {.004f, .006f, .028f}, .50f, .25f, {}},
            {72, S::CrystalFacets, F::Rhombohedron, 24.0f, {.78f, .76f, .69f}, {.85f, .84f, .80f}, {.64f, .59f, .48f}, .45f, .10f, {}},
            {73, S::GrowthBands, F::Rhombohedron, 24.0f, {.60f, .155f, .150f}, {.78f, .45f, .40f}, {.40f, .034f, .036f}, .50f, 0, {}},
            {74, S::Fibrous, F::Blade, 9.0f, {.76f, .75f, .71f}, {.86f, .85f, .82f}, {.56f, .54f, .49f}, .4f, 0, {}},
            {75, S::CrystalFacets, F::Octahedron, 15.0f, {.155f, .042f, .27f}, {.46f, .43f, .56f}, {.042f, .010f, .085f}, .45f, .10f, {}},
            {76, S::CrystalFacets, F::Cube, 14.0f, {.70f, .41f, .36f}, {.80f, .73f, .70f}, {.58f, .24f, .20f}, .45f, .15f, {}},
            // Ores and native metals
            {78, S::CrystalFacets, F::Cube, 12.0f, {.66f, .55f, .31f}, {.76f, .67f, .43f}, {.42f, .33f, .17f}, .50f, .80f, metal},
            {79, S::TarnishPatches, F::Cube, 16.0f, {.68f, .50f, .18f}, {.50f, .30f, .10f}, {.22f, .13f, .30f}, .45f, 0, {0.95f, 0.9f, 0.85f}},
            {80, S::TarnishPatches, F::Cube, 14.0f, {.36f, .17f, .10f}, {.12f, .075f, .33f}, {.045f, .22f, .30f}, .50f, 0, {0.9f, 0.85f, 0.85f}},
            {81, S::CrystalFacets, F::Cube, 14.0f, {.50f, .51f, .54f}, {.60f, .61f, .64f}, {.26f, .27f, .29f}, .60f, .20f, metal},
            {82, S::CrystalFacets, F::Dodecahedron, 9.0f, {.070f, .024f, .008f}, {.33f, .085f, .012f}, {.014f, .009f, .007f}, .50f, .20f, {}},
            {83, S::CrystalFacets, F::Rhombohedron, 6.0f, {.44f, .020f, .013f}, {.58f, .065f, .032f}, {.15f, .007f, .007f}, .50f, .15f, {}},
            {85, S::CrystalFacets, F::Octahedron, 8.0f, {.17f, .17f, .18f}, {.24f, .24f, .25f}, {.07f, .068f, .070f}, .55f, .20f, {.76f, .76f, .76f}},
            {86, S::GrowthBands, F::Cube, 14.0f, {.27f, .115f, .026f}, {.46f, .25f, .060f}, {.036f, .019f, .012f}, .50f, 0, {}},
            {88, S::TarnishPatches, F::Cube, 18.0f, {.86f, .50f, .36f}, {.38f, .15f, .085f}, {.075f, .28f, .21f}, .45f, 0, {1.0f, 0.8f, 0.0f}},
            {89, S::Inclusions, F::Cube, 16.0f, {.95f, .67f, .25f}, {.78f, .77f, .74f}, {.60f, .57f, .51f}, .50f, 0, {1.0f, 0.0f, 0.0f}},
        }};
        // Average colour for rock seen from far away
        for (auto& h : t) {
            constexpr int kSamples = 700;
            const float span = 0.03f * h.scale_mm;
            for (int i = 0; i < kSamples; ++i) {
                const Vec3 p = hash3f(i, 41, 7, 11U) * span;
                const auto o = habit_detail::pattern(h, p, {0.0f, 1.0f, 0.0f}, p.y, 1U);
                h.mean = h.mean + habit_detail::mix_color(h, o) * (1.0f / kSamples);
                h.mean_metallic += habit_detail::mix_metal(h, o) / static_cast<float>(kSamples);
            }
        }
        return t;
    }();
    return kAll;
}

[[nodiscard]] inline const MineralHabit* find_mineral_habit(std::uint16_t preset_id) noexcept {
    for (const auto& h : mineral_habits())
        if (h.preset_id == preset_id) return &h;
    return nullptr;
}

// Repaints a surface with the mineral's own pattern. m.normal must hold the surface direction.
inline void apply_mineral_habit(
    MineralSurfaceEval& m, const MineralHabit& h, Vec3 pos_m, float bedding_coord, std::uint32_t seed, float footprint_m) noexcept {
    const Vec3 n = m.normal;
    const auto o = habit_detail::pattern(h, pos_m, n, bedding_coord, seed);
    const float fade = smoothstep(0.15f, 0.9f, footprint_m * 1000.0f / std::max(h.scale_mm, 0.05f));
    m.base_color = lerp3(habit_detail::mix_color(h, o), h.mean, fade);
    const float metal = habit_detail::mix_metal(h, o);
    m.metallic = metal + (h.mean_metallic - metal) * fade;
    m.normal = normalize3(n + o.tilt * (1.0f - fade));
    m.micro_ao = o.ao + (1.0f - o.ao) * fade;
    m.height = o.height + (0.5f - o.height) * fade;
    if (m.thin_film_nm > 1.0f) {
        m.thin_film_nm = std::clamp(m.thin_film_nm + o.film_shift * (1.0f - fade), 180.0f, 700.0f);
        m.thin_film_weight *= o.film_gain;
    }
}

[[nodiscard]] inline MineralHabitGPU pack_habit_for_gpu(std::uint16_t preset_id) noexcept {
    MineralHabitGPU g{};
    const auto* h = find_mineral_habit(preset_id);
    if (h == nullptr) return g;
    const auto put = [](float (&dst)[4], Vec3 v, float w) { dst[0] = v.x; dst[1] = v.y; dst[2] = v.z; dst[3] = w; };
    put(g.a_style, h->a, static_cast<float>(h->style));
    put(g.b_scale, h->b, h->scale_mm * 0.001f);
    put(g.c_relief, h->c, h->relief);
    put(g.mean_metal, h->mean, h->mean_metallic);
    put(g.metal_abc_stri, h->metallic, h->striation);
    g.facets_pad[0] = static_cast<float>(h->facets);
    return g;
}

} // namespace dve::geo
