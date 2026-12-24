#pragma once
// ============================================================================
// DVE-ProceduralGeology — Every generator as a solid shape (MIT)
//
//   make_mineral_specimen  any of the 90 presets: crystal clusters, botryoidal balls,
//                          columns, layered slabs or broken hand specimens
//   make_sand_grain        any of the 28 grain species, as seen under a microscope
//   make_sand_scatter      a layer of loose grains from any of the 24 sands
//   make_sand_bed          the rippled surface of any of the 24 sands
//   make_rock_outcrop      a weathered cliff in any of the 16 rock types
//   make_rubble            fallen blocks
//   make_fracture_blocks   a jointed block in any of the four fracture styles
//   make_strata_block      layers, folds, faults, dikes, veins and basement in cutaway
//
// Pass the result to build_voxels() or build_polygons() in shape_builders.hpp.
// ============================================================================

#include "geology_weathering_destruction.hpp"
#include "mineral_presets.hpp"
#include "rock_structure.hpp"
#include "sand_collections.hpp"
#include "shape_builders.hpp"

#include <memory>
#include <string>
#include <vector>

namespace dve::geo {

[[nodiscard]] inline std::uint16_t preset_for_lithology(LithologyKind k) noexcept {
    switch (k) {
        case LithologyKind::FissileShale: return 1;
        case LithologyKind::Slate: return 36;
        case LithologyKind::Phyllite: return 39;
        case LithologyKind::MicaSchist: return 40;
        case LithologyKind::Granite: return 18;
        case LithologyKind::Pegmatite: return 20;
        case LithologyKind::LabradoriteAnorthosite: return 25;
        case LithologyKind::ColumnarBasalt: return 29;
        case LithologyKind::VesicularBasalt: return 30;
        case LithologyKind::RedSandstone: return 6;
        case LithologyKind::KarstLimestone: return 11;
        case LithologyKind::Dolomite: return 15;
        case LithologyKind::Gneiss: return 45;
        case LithologyKind::Quartzite: return 49;
        case LithologyKind::VeinQuartz: return 52;
        case LithologyKind::PyriteOre: return 78;
    }
    return 18;
}

namespace shape_detail {

[[nodiscard]] inline float rnd(int i, int k, std::uint32_t seed) noexcept { return u32_to_unit(hash3i(i, k, 77, seed)); }

[[nodiscard]] inline float capsule(Vec3 p, Vec3 a, Vec3 b, float ra, float rb) noexcept {
    const Vec3 ab = b - a;
    const float t = clamp01(dot3(p - a, ab) / std::max(dot3(ab, ab), 1.0e-12f));
    return length3(p - a - ab * t) - (ra + (rb - ra) * t);
}

[[nodiscard]] inline float smooth_min(float a, float b, float k) noexcept { return -rock_detail::smooth_max(-a, -b, k); }

[[nodiscard]] inline SurfaceLook preset_look(std::uint16_t preset, Vec3 p, Vec3 n, float bedding, std::uint32_t seed, float footprint) {
    GeologySample gs{};
    gs.bedding_coord = bedding;
    const auto m = eval_mineral_preset(preset, p, n, gs, seed, footprint);
    return {m.base_color * m.micro_ao, m.roughness, m.metallic};
}

// Uneven block with flat, randomly placed faces
[[nodiscard]] inline float broken_block(Vec3 p, float radius, int faces, float rounding, std::uint32_t seed) noexcept {
    float d = -1.0e9f;
    for (int i = 0; i < faces; ++i) {
        // Evenly spread directions, then nudged, so the block is always closed
        const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(faces);
        const float a = 2.3999632f * static_cast<float>(i), r = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const Vec3 n = normalize3(Vec3{r * std::cos(a), y, r * std::sin(a)} + hash_unit_dir(hash3i(i, 1, 2, seed)) * 0.35f);
        d = rock_detail::smooth_max(d, dot3(p, n) - radius * (0.62f + 0.22f * rnd(i, 3, seed)), rounding);
    }
    return d;
}

struct Crystal {
    Vec3         base{};
    CrystalFrame frame{};
    float        width{0.01f};
    float        length{0.02f};
    float        bound{0.02f};
    std::uint32_t id{0U};
};

// Half-size of face pair i
[[nodiscard]] inline float facet_extent(FacetSet s, int i, const Crystal& c) noexcept {
    const float vary = 0.85f + 0.30f * u32_to_unit(hash3i(i, 8, 8, c.id));
    switch (s) {
        case FacetSet::QuartzPrism: return i < 3 ? c.width * vary : c.length * 0.618f * (0.94f + 0.12f * u32_to_unit(hash3i(i, 8, 9, c.id)));
        case FacetSet::Prism90: return i == 1 ? c.length : c.width * (i == 0 ? 1.0f : 0.75f);
        case FacetSet::Prism56: return i == 2 ? c.length : c.width;
        case FacetSet::Blade: return i == 1 ? c.length : (i == 0 ? c.width * 0.30f : c.width);
        case FacetSet::Plate: return i == 3 ? c.width * 0.10f : c.width;
        default: return c.width * vary;
    }
}

[[nodiscard]] inline float crystal_distance(FacetSet s, const Crystal& c, Vec3 local) noexcept {
    float d = -1.0e9f;
    for (int i = 0; i < facet_count(s); ++i) d = std::max(d, std::abs(dot3(facet_plane(s, i), local)) - facet_extent(s, i, c));
    return d;
}

[[nodiscard]] inline FacetSet facets_for_preset(const MineralPresetDesc& p) noexcept {
    if (const auto* h = find_mineral_habit(p.id); h != nullptr && h->style == HabitStyle::CrystalFacets) return h->facets;
    switch (p.morphology.habit) {
        case CrystalHabit::Cubic: return FacetSet::Cube;
        case CrystalHabit::Octahedral: return FacetSet::Octahedron;
        case CrystalHabit::Rhombohedral: return FacetSet::Rhombohedron;
        case CrystalHabit::Drusy: return FacetSet::QuartzPrism;
        case CrystalHabit::Acicular: return FacetSet::Prism56;
        default: return FacetSet::Prism90;
    }
}

[[nodiscard]] inline SurfaceLook host_rock(Vec3 p, float size, std::uint32_t seed) noexcept {
    const float t = 0.5f + 0.5f * fbm_3d(p * (22.0f / size), 4, seed ^ 0x405U);
    return {lerp3({0.20f, 0.165f, 0.13f}, {0.44f, 0.41f, 0.36f}, t), 0.85f, 0.0f};
}

} // namespace shape_detail

// ----------------------------------------------------------------------------
// Minerals and rocks as hand specimens, size_m across
// ----------------------------------------------------------------------------
[[nodiscard]] inline ProceduralShape make_mineral_specimen(std::uint16_t preset_id, float size_m = 0.10f, std::uint32_t seed = 1U) {
    using namespace shape_detail;
    const MineralPresetDesc& preset = find_mineral_preset(preset_id);
    const CrystalHabit habit = preset.morphology.habit;
    const float R = 0.5f * size_m;
    const std::uint32_t sd = seed ^ (preset.id * 7919U);
    ProceduralShape s{};
    s.name = std::string(preset.name);
    s.min = Vec3{-1.0f, -1.0f, -1.0f} * R;
    s.max = Vec3{1.0f, 1.0f, 1.0f} * R;
    s.detail_m = size_m / 72.0f;
    const float foot = 0.0f;
    const std::uint16_t id = preset.id;

    const bool crystals = habit == CrystalHabit::Cubic || habit == CrystalHabit::Octahedral || habit == CrystalHabit::Rhombohedral ||
                          habit == CrystalHabit::Prismatic || habit == CrystalHabit::Drusy || habit == CrystalHabit::Acicular;
    // Rhodochrosite is best known as balls and stalactites even though its crystals are rhombs
    if (habit == CrystalHabit::Botryoidal || id == 73) {
        auto balls = std::make_shared<std::vector<std::pair<Vec3, float>>>();
        for (int i = 0; i < 46; ++i) {
            const Vec3 dir = hash_unit_dir(hash3i(i, 4, 4, sd));
            const float up = std::max(dir.y, -0.25f);
            const Vec3 c = Vec3{dir.x * 0.62f, up * 0.42f - 0.12f, dir.z * 0.62f} * R;
            balls->push_back({c, R * (0.12f + 0.20f * rnd(i, 5, sd) * rnd(i, 6, sd) + 0.06f * rnd(i, 7, sd))});
        }
        const auto host = [R](Vec3 p) { return (length3({p.x / 0.72f, (p.y + 0.30f * R) / 0.42f, p.z / 0.72f}) - R) * 0.42f; };
        s.distance = [=](Vec3 p) {
            float d = host(p) + 0.05f * R * fbm_3d(p * (9.0f / R), 3, sd);
            for (const auto& [c, r] : *balls) d = std::min(d, length3(p - c) - r);
            return d;
        };
        s.look = [=](Vec3 p, Vec3 n) {
            float best = 1.0e9f, r = 1.0f;
            Vec3 c{};
            for (const auto& [bc, br] : *balls) {
                const float d = length3(p - bc) - br;
                if (d < best) { best = d; r = br; c = bc; }
            }
            if (best > 0.02f * R) return host_rock(p, size_m, sd);
            const auto* h = find_mineral_habit(id);
            habit_detail::Pattern o{};
            // Rings follow the ball's own surface, so cutting it open shows them edge-on
            const float depth = std::max(0.0f, -best);
            const float level = habit_detail::band_level(depth * 420.0f + 0.5f * fbm_3d(p * (14.0f / R), 2, sd), sd);
            o.wb = smoothstep(0.55f, 0.85f, level);
            o.wc = 1.0f - smoothstep(0.12f, 0.40f, level);
            const float skin = 1.0f - smoothstep(0.02f * r, 0.05f * r, depth);
            o.wb *= 1.0f - skin;
            o.wc = o.wc * (1.0f - skin) + (id == 73 ? 0.0f : 0.45f) * skin;
            o.shade = 1.0f + 0.12f * fbm_3d(normalize3(p - c) * 9.0f, 3, sd) * (0.6f + 0.4f * std::abs(n.y));
            return SurfaceLook{habit_detail::mix_color(*h, o), preset.morphology.luster == LusterKind::Earthy ? 0.55f : 0.28f, 0.0f};
        };
        return s;
    }

    if (crystals) {
        const FacetSet facets = facets_for_preset(preset);
        const bool longish = habit == CrystalHabit::Prismatic || habit == CrystalHabit::Drusy || habit == CrystalHabit::Acicular;
        const int count = habit == CrystalHabit::Drusy ? 44 : habit == CrystalHabit::Acicular ? 60 : longish ? 17 : 22;
        auto list = std::make_shared<std::vector<Crystal>>();
        for (int i = 0; i < count; ++i) {
            // Spread over the top of the host rock, largest near the middle
            const float f = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
            const float a = 2.3999632f * static_cast<float>(i) + 0.9f * rnd(i, 1, sd), rad = std::sqrt(f) * 0.68f;
            const Vec3 at{rad * std::cos(a), -0.22f + 0.14f * (1.0f - f), rad * std::sin(a)};
            const Vec3 outward = normalize3(Vec3{at.x * 1.3f, 0.9f, at.z * 1.3f} + hash_unit_dir(hash3i(i, 2, 2, sd)) * (longish ? 0.35f : 1.4f));
            Crystal c{};
            c.id = hash3i(i, 3, 3, sd);
            const float big = (0.35f + 0.65f * rnd(i, 4, sd)) * (1.0f - 0.45f * f);
            c.frame = crystal_frame(outward);
            c.base = at * R;
            if (longish) {
                const float thin = habit == CrystalHabit::Acicular ? 0.028f : habit == CrystalHabit::Drusy ? 0.12f : facets == FacetSet::QuartzPrism ? 0.17f : 0.15f;
                c.length = R * (habit == CrystalHabit::Drusy ? 0.42f : 0.86f) * big;
                c.width = R * thin * (0.45f + 0.55f * big) * (0.8f + 0.4f * rnd(i, 5, sd));
            } else {
                c.width = R * 0.33f * big;
                c.length = c.width;
                c.base = c.base + outward * (0.45f * c.width) + Vec3{0.0f, 0.10f * R, 0.0f};
            }
            c.bound = 1.8f * std::max(c.width, c.length);
            // Keep every crystal whole: slide it back if its tip would leave the box
            const float reach = longish ? c.length + 0.3f * c.width : 1.45f * c.width;
            const Vec3 tip = c.base + outward * (longish ? reach : 0.0f);
            const float limit = R - (longish ? c.width : reach) - 0.02f * R;
            c.base = c.base - Vec3{std::max(0.0f, std::abs(tip.x) - limit) * (tip.x < 0 ? -1.0f : 1.0f), std::max(0.0f, tip.y - limit),
                                   std::max(0.0f, std::abs(tip.z) - limit) * (tip.z < 0 ? -1.0f : 1.0f)};
            list->push_back(c);
        }
        const auto host = [=](Vec3 p) {
            return (length3({p.x / 0.86f, (p.y + 0.52f * R) / 0.40f, p.z / 0.86f}) - R) * 0.40f + 0.07f * R * fbm_3d(p * (5.0f / R), 4, sd);
        };
        const auto nearest = [=](Vec3 p, const Crystal** which) {
            float d = 1.0e9f;
            for (const auto& c : *list) {
                const Vec3 rel = p - c.base;
                const float far = length3(rel) - c.bound;
                if (far > d) continue;
                const float e = crystal_distance(facets, c, c.frame.to_local(rel));
                if (e < d) { d = e; if (which != nullptr) *which = &c; }
            }
            return d;
        };
        s.distance = [=](Vec3 p) { return std::min(host(p), nearest(p, nullptr)); };
        s.look = [=](Vec3 p, Vec3 n) {
            const Crystal* c = nullptr;
            const float d = nearest(p, &c);
            if (c == nullptr || (d > 0.0f && host(p) < d)) return host_rock(p, size_m, sd);
            const auto* h = find_mineral_habit(id);
            if (h == nullptr || h->style != HabitStyle::CrystalFacets) return preset_look(id, p, n, p.y, sd, foot);
            const Vec3 l = c->frame.to_local(p - c->base), nl = c->frame.to_local(n);
            int face = 0;
            float facing = -1.0f;
            for (int i = 0; i < facet_count(facets); ++i) {
                const float t = std::abs(dot3(facet_plane(facets, i), nl));
                if (t > facing) { facing = t; face = i; }
            }
            Vec3 along{0.0f, 1.0f, 0.0f};
            if (facets == FacetSet::Cube) along = facet_plane(FacetSet::Cube, (face + 1) % 3);
            else if (facets != FacetSet::QuartzPrism) along = {0.7071f, 0.0f, 0.7071f};
            habit_detail::Pattern o{};
            const float ch = u32_to_unit(c->id);
            // Solid zones: paler inside, darker skin. Quartz colours collect toward the tip.
            float edge = 0.5f * clamp01(-d / std::max(c->width, 1.0e-6f));
            const float stripe_at = facets == FacetSet::Cube ? 9.0f : 6.0f;
            habit_detail::crystal_zones(o, edge, ch, h->striation, habit_detail::stripe(dot3(l, along) * (stripe_at / c->width), c->id));
            if (facets == FacetSet::QuartzPrism) {
                const float up = clamp01(l.y / std::max(c->length, 1.0e-6f));
                o.wb = std::max(o.wb, 0.8f * (1.0f - smoothstep(0.05f, 0.55f, up)));
                o.wc = 0.75f * smoothstep(0.50f, 0.95f, up + 0.2f * (ch - 0.5f));
            } else if (edge < 0.05f) {
                o.wc *= 0.6f; // outer faces read mostly as the main colour
            }
            return SurfaceLook{habit_detail::mix_color(*h, o), preset.morphology.luster == LusterKind::Earthy ? 0.7f : 0.16f, habit_detail::mix_metal(*h, o)};
        };
        return s;
    }

    if (habit == CrystalHabit::Columnar) {
        const float dia = 0.36f * R;
        s.distance = [=](Vec3 p) {
            const auto col = voronoi_columns_2d({p.x / dia, p.z / dia}, kBasaltColumnJitter, sd);
            const float cx = col.center.x * dia, cz = col.center.y * dia;
            const float edge = 0.012f * R - col.edge_distance * dia;
            if (std::sqrt(cx * cx + cz * cz) > 0.72f * R) return std::max(0.01f * R, col.edge_distance * dia);
            const float top = R * (0.30f + 0.62f * u32_to_unit(col.cell_id));
            const float d = std::max({edge, p.y - top, -0.92f * R - p.y});
            return p.y < -0.78f * R ? std::max(-0.92f * R - p.y, -0.01f * R) : d; // shared foot
        };
        s.look = [=](Vec3 p, Vec3 n) { return preset_look(id, p, n, p.y, sd, foot); };
        return s;
    }

    const bool layered = habit == CrystalHabit::Lamellar || habit == CrystalHabit::Foliated || habit == CrystalHabit::Fibrous;
    const bool banded = habit == CrystalHabit::Banded;
    const bool glassy = habit == CrystalHabit::Conchoidal;
    const bool bubbly = habit == CrystalHabit::Vesicular;
    const float flat = layered ? 0.55f : banded ? 0.75f : 0.88f;
    s.distance = [=](Vec3 p) {
        const Vec3 q{p.x, p.y / flat, p.z};
        float d = broken_block(q, 1.12f * R, layered ? 13 : 15, glassy ? 0.0f : 0.05f * R, sd) * flat;
        if (layered) {
            // Edges step in and out from sheet to sheet
            const auto sheet = rock_detail::interval_at(p.y, 0.055f * R, 0.8f, sd);
            d += 0.11f * R * rnd(sheet.id, 9, sd) * smoothstep(0.35f, 0.75f, std::sqrt(p.x * p.x + p.z * p.z) / R);
        } else if (glassy) {
            // Shell-shaped scoops with faint ripples
            for (int i = 0; i < 9; ++i) {
                const Vec3 c = hash_unit_dir(hash3i(i, 6, 6, sd)) * (1.42f * R);
                const float r = length3(p - c);
                const float ripple = 0.006f * R * std::sin(r * 0.0f + length3(p - c * 0.62f) * (55.0f / R));
                d = std::max(d, (0.72f + 0.12f * rnd(i, 7, sd)) * R - r + ripple);
            }
        } else {
            d += 0.045f * R * fbm_3d(p * (6.0f / R), 4, sd);
        }
        if (bubbly) {
            const auto b = voronoi_3d(p * (6.5f / R), 0.9f, sd);
            const float r = (0.12f + 0.24f * u32_to_unit(b.cell_id)) * R / 6.5f;
            d = std::max(d, r - b.f1 * R / 6.5f);
        }
        return d;
    };
    s.look = [=](Vec3 p, Vec3 n) { return preset_look(id, p, n, p.y, sd, foot); };
    return s;
}

// ----------------------------------------------------------------------------
// Sand grains. Distances are for a grain about 1 unit in radius.
// ----------------------------------------------------------------------------
[[nodiscard]] inline float sand_grain_distance(SandGrainKind kind, Vec3 p, float wear, std::uint32_t id) noexcept {
    using namespace shape_detail;
    const auto& sp = find_sand_species(kind);
    const float r_xz = std::sqrt(p.x * p.x + p.z * p.z);
    const float theta = std::atan2(p.z, p.x);
    const float bumps = fbm_3d(p * 7.0f, 2, id);
    switch (sp.bio_form) {
        case BiogenicForm::StellateTest:
        case BiogenicForm::ArmedTest: {
            const bool star = sp.bio_form == BiogenicForm::StellateTest;
            const int arms = star ? 5 + static_cast<int>(id % 3U) : 6 + static_cast<int>(id % 4U);
            float d = length3({p.x, p.y / (star ? 0.72f : 0.85f), p.z}) * (star ? 0.80f : 0.90f) - (star ? 0.36f : 0.46f);
            const float reach = (star ? 0.98f : 0.95f) - (star ? 0.42f : 0.22f) * wear;
            for (int i = 0; i < arms; ++i) {
                const float a = 6.2831853f * (static_cast<float>(i) + 0.35f * (rnd(i, 1, id) - 0.5f)) / static_cast<float>(arms);
                const Vec3 dir = normalize3({std::cos(a), (star ? 0.25f : 0.7f) * (rnd(i, 2, id) - 0.5f), std::sin(a)});
                const float tip = star ? 0.035f + 0.10f * wear : 0.10f;
                d = smooth_min(d, capsule(p, dir * 0.15f, dir * (reach * (0.85f + 0.15f * rnd(i, 3, id)) - tip), star ? 0.24f : 0.15f, tip), star ? 0.16f : 0.07f);
            }
            const auto pits = voronoi_3d(p * 9.0f, 0.7f, id); // surface pores
            return d + 0.030f * (1.0f - 0.7f * wear) * (1.0f - smoothstep(0.10f, 0.40f, pits.f1));
        }
        case BiogenicForm::DiscTest: {
            const float rim = std::max(r_xz - 0.95f, std::abs(p.y) - (0.10f + 0.05f * smoothstep(0.5f, 0.95f, r_xz)));
            return rim + 0.012f * std::cos(48.0f * r_xz) * (0.5f + 0.5f * std::cos(theta * std::floor(18.0f + 40.0f * r_xz)));
        }
        case BiogenicForm::TuberculateRedTest: {
            float d = length3({p.x, p.y * 1.25f, p.z}) * 0.85f - 0.55f;
            for (int i = 0; i < 9; ++i) d = smooth_min(d, length3(p - hash_unit_dir(hash3i(i, 1, 1, id)) * Vec3{0.55f, 0.42f, 0.55f}) - 0.26f, 0.10f);
            return d + 0.05f * bumps;
        }
        case BiogenicForm::SpiralChambered: {
            float d = 1.0e9f;
            if (kind == SandGrainKind::MicroGastropod) { // tall coiled shell
                for (int i = 0; i < 26; ++i) {
                    const float t = static_cast<float>(i) / 25.0f, a = t * 21.0f, w = 1.0f - 0.92f * t;
                    d = smooth_min(d, length3(p - Vec3{0.24f * w * std::cos(a), -0.62f + 1.45f * t, 0.24f * w * std::sin(a)}) - 0.29f * w - 0.015f, 0.03f);
                }
                return d;
            }
            for (int i = 0; i < 9; ++i) { // globe-shaped chambers, each larger than the last
                const float g = std::pow(1.21f, static_cast<float>(i - 8)), a = 1.45f * static_cast<float>(i);
                d = smooth_min(d, length3(p - Vec3{0.52f * g * std::cos(a), 0.30f * (1.0f - g), 0.52f * g * std::sin(a)}) - 0.47f * g, 0.025f);
            }
            return d + 0.015f * bumps;
        }
        case BiogenicForm::PorousCorallite: {
            const float body = broken_block({p.x, p.y * 1.2f, p.z}, 1.05f, 12, 0.35f, id) * 0.83f;
            const auto pits = voronoi_3d(p * 3.6f, 0.75f, id ^ 0xC02AU);
            return std::max(body, (0.30f * (1.0f - 0.4f * wear) - pits.f1) / 3.6f);
        }
        case BiogenicForm::SegmentedAlgaeRod: {
            const float bend = 0.12f * std::sin(p.x * 2.2f), seg = std::cos(p.x * 9.5f);
            return std::max(std::sqrt((p.y - bend) * (p.y - bend) + p.z * p.z) - 0.30f - 0.05f * seg, std::abs(p.x) - 0.92f) + 0.02f * bumps;
        }
        case BiogenicForm::CurvedNacreShell: {
            const float ribs = 0.018f * (1.0f - 0.7f * wear) * std::sin(std::sqrt((p.x + 1.4f) * (p.x + 1.4f) + p.z * p.z) * 24.0f);
            const float sheet = std::abs(length3(p - Vec3{0.0f, -1.55f, 0.0f}) - 1.62f - ribs) - 0.085f;
            float outline = -1.0e9f; // broken edges
            for (int i = 0; i < 6; ++i) {
                const float a = 6.2831853f * (static_cast<float>(i) + 0.6f * rnd(i, 1, id)) / 6.0f;
                outline = std::max(outline, p.x * std::cos(a) + p.z * std::sin(a) - 0.52f - 0.36f * rnd(i, 2, id));
            }
            return rock_detail::smooth_max(sheet, outline, 0.03f + 0.10f * wear);
        }
        case BiogenicForm::FlutedUrchinSpine: {
            const float r = std::sqrt(p.y * p.y + p.z * p.z), a = std::atan2(p.z, p.y);
            return rock_detail::smooth_max((r - 0.24f + 0.04f * p.x - 0.030f * std::cos(12.0f * a)) * 0.8f, std::abs(p.x) - 0.95f, 0.03f);
        }
        case BiogenicForm::TriaxonSpicule: {
            float d = 1.0e9f;
            for (int i = 0; i < 3; ++i) {
                const float a = 2.0943951f * static_cast<float>(i);
                d = smooth_min(d, capsule(p, {}, {0.95f * std::cos(a), 0.10f, 0.95f * std::sin(a)}, 0.11f, 0.035f), 0.04f);
            }
            return d;
        }
        case BiogenicForm::RibbedBarnacle: {
            const float half = 0.62f - 0.30f * p.x;
            const float sheet = std::abs(p.y + 0.25f * p.z * p.z) - 0.13f - 0.035f * std::cos(p.z * 17.0f / std::max(half, 0.1f) * 0.6f);
            return rock_detail::smooth_max(sheet * 0.8f, std::max(std::abs(p.x) - 0.88f, (std::abs(p.z) - half) * 0.95f), 0.05f);
        }
        case BiogenicForm::FenestratedMesh: {
            const float slab = std::max({std::abs(p.y) - 0.13f, std::abs(p.x) - 0.92f, std::abs(p.z) - 0.58f});
            const float row = std::floor(p.z / 0.26f);
            const float hx = p.x / 0.26f + 0.5f * (row - 2.0f * std::floor(row * 0.5f));
            const float ox = (hx - std::floor(hx) - 0.5f) * 0.26f, oz = p.z - (row + 0.5f) * 0.26f;
            return rock_detail::smooth_max(slab, 0.085f - std::sqrt(ox * ox + oz * oz), 0.03f);
        }
        case BiogenicForm::PerforatedFrustule: {
            const float disc = std::max(r_xz - 0.92f, std::abs(p.y) - 0.16f - 0.07f * smoothstep(0.74f, 0.84f, r_xz));
            const float k = std::floor(r_xz / 0.13f), n = std::max(1.0f, 6.0f * k);
            const float a = theta / 6.2831853f * n;
            const float da = (a - std::floor(a) - 0.5f) / n * 6.2831853f * r_xz, dr = r_xz - (k + 0.5f) * 0.13f;
            const float pit = std::max(0.040f - std::sqrt(da * da + dr * dr), 0.10f - std::abs(p.y));
            return r_xz < 0.72f ? std::max(disc, pit) : disc;
        }
        case BiogenicForm::ConcentricOoid: return length3({p.x, p.y * 1.08f, p.z}) - 0.88f + 0.012f * bumps;
        case BiogenicForm::None: break;
    }

    const float round = clamp01(sp.roundness * (0.55f + 0.9f * wear));
    if (kind == SandGrainKind::MagnetiteIron || kind == SandGrainKind::AlmandineGarnet) {
        const FacetSet f = kind == SandGrainKind::MagnetiteIron ? FacetSet::Octahedron : FacetSet::Dodecahedron;
        float d = -1.0e9f;
        for (int i = 0; i < facet_count(f); ++i) d = rock_detail::smooth_max(d, std::abs(dot3(facet_plane(f, i), p)) - 0.66f, 0.5f * round);
        return d + 0.03f * bumps;
    }
    if (kind == SandGrainKind::AlkaliFeldspar || kind == SandGrainKind::GypsumEvaporite) { // breaks along flat cleavage planes
        const Vec3 half = kind == SandGrainKind::GypsumEvaporite ? Vec3{0.80f, 0.26f, 0.52f} : Vec3{0.78f, 0.50f, 0.58f};
        const float k = 0.10f + 0.35f * round;
        const float d = rock_detail::smooth_max(rock_detail::smooth_max(std::abs(p.x + 0.25f * p.z) - half.x, std::abs(p.y) - half.y, k), std::abs(p.z) - half.z, k);
        return d + 0.03f * bumps;
    }
    const float squash = 0.72f + 0.28f * sp.sphericity;
    float d = broken_block({p.x, p.y / squash, p.z * (0.9f + 0.25f * rnd(2, 2, id))}, 1.10f, 11 + static_cast<int>(id % 5U), 0.04f + 0.45f * round, id) * squash;
    d += (0.02f + 0.05f * (1.0f - round)) * bumps;
    if (kind == SandGrainKind::VesicularScoria || (kind == SandGrainKind::BlackBasalt && (id & 3U) == 0U)) {
        const auto b = voronoi_3d(p * 3.2f, 0.9f, id ^ 0xB0BU);
        d = std::max(d, (0.18f + 0.22f * u32_to_unit(b.cell_id) - b.f1) / 3.2f);
    }
    return d;
}

[[nodiscard]] inline SurfaceLook sand_grain_look_at(SandGrainKind kind, Vec3 p, float wear, std::uint32_t id) noexcept {
    const auto& sp = find_sand_species(kind);
    const auto syn = sand_species_optics(sp);
    const auto look = sand_grain_look(kind);
    const float shade = shape_detail::rnd(1, 1, id), tint_pick = shape_detail::rnd(2, 1, id);
    const Vec3 toward = tint_pick < 0.65f ? Vec3{0.74f, 0.52f, 0.34f} : Vec3{0.60f, 0.60f, 0.62f};
    Vec3 c = syn.linear_albedo * lerp3({1.0f, 1.0f, 1.0f}, toward, look.color_spread * shade * shade) * (0.88f + 0.24f * shape_detail::rnd(3, 1, id));
    c = c * (0.90f + 0.14f * fbm_3d(p * 3.0f, 2, id));
    if (look.speckle > 0.0f) {
        const auto speck = voronoi_3d(p * 6.0f, 0.9f, id ^ 0x5BECU);
        if (u32_to_unit(speck.cell_id) < look.speckle * 1.5f && speck.f1 < 0.45f) c = c.y < 0.25f ? Vec3{0.42f, 0.36f, 0.24f} : Vec3{0.05f, 0.045f, 0.04f};
    }
    if (sp.bio_form == BiogenicForm::StellateTest || sp.bio_form == BiogenicForm::ArmedTest) {
        const auto pits = voronoi_3d(p * 9.0f, 0.7f, id); // pores look dark
        c = c * (1.0f - (0.62f - 0.40f * wear) * (1.0f - smoothstep(0.16f, 0.32f, pits.f1)));
    } else if (sp.bio_form == BiogenicForm::CurvedNacreShell) {
        c = c * (1.0f + 0.16f * std::sin(std::sqrt((p.x + 1.4f) * (p.x + 1.4f) + p.z * p.z) * 12.0f)); // growth rings
    }
    return {{clamp01(c.x), clamp01(c.y), clamp01(c.z)}, sp.base_roughness, syn.metallic};
}

[[nodiscard]] inline ProceduralShape make_sand_grain(SandGrainKind kind, float wear = 0.4f, std::uint32_t seed = 1U) {
    const auto& sp = find_sand_species(kind);
    const float r = 0.0005f * sp.mean_diameter_mm;
    const std::uint32_t id = hash3i(static_cast<std::int32_t>(kind), 1, 1, seed);
    ProceduralShape s{};
    s.name = std::string(sp.name);
    s.min = Vec3{-1.15f, -1.15f, -1.15f} * r;
    s.max = Vec3{1.15f, 1.15f, 1.15f} * r;
    s.detail_m = r / 32.0f;
    s.distance = [=](Vec3 p) { return sand_grain_distance(kind, p * (1.0f / r), wear, id) * r; };
    s.look = [=](Vec3 p, Vec3) { return sand_grain_look_at(kind, p * (1.0f / r), wear, id); };
    return s;
}

// Loose grains lying on nothing in particular, the way they look on a microscope slide.
// across = how many grains wide the patch is.
[[nodiscard]] inline ProceduralShape make_sand_scatter(std::uint16_t collection_id, int across = 9, std::uint32_t seed = 1U) {
    struct Grain { Vec3 c{}; CrystalFrame f{}; float r{0.0f}; SandGrainKind kind{}; std::uint32_t id{0U}; };
    const auto& col = find_sand_collection(collection_id);
    const float pitch = 0.0013f * col.mean_grain_mm;
    const float wear = col.wear;
    auto grains = std::make_shared<std::vector<Grain>>();
    for (int z = 0; z < across; ++z)
        for (int x = 0; x < across; ++x) {
            const std::uint32_t id = hash3i(x, z, 5, seed ^ (col.id * 131U));
            Grain g{};
            g.id = id;
            float pick = u32_to_unit(id);
            g.kind = col.components[0].kind;
            for (std::uint8_t i = 0; i < col.component_count; ++i) {
                g.kind = col.components[i].kind;
                pick -= col.components[i].weight;
                if (pick < 0.0f) break;
            }
            // Sizes spread by the sand's sorting, kept small enough that neighbours do not merge
            const float u = u32_to_unit(pcg_u32(id ^ 1U)) - 0.5f;
            g.r = std::clamp(0.36f * std::exp2(2.2f * col.sorting_sigma_phi * u), 0.16f, 0.47f) * pitch;
            const float slack = 0.5f * pitch - g.r;
            const Vec3 j = hash3f(x, 9, z, id);
            g.c = {(static_cast<float>(x) + 0.5f) * pitch + (2.0f * j.x - 1.0f) * slack, 0.5f * pitch, (static_cast<float>(z) + 0.5f) * pitch + (2.0f * j.y - 1.0f) * slack};
            // Flat grains lie flat; others tumble
            const auto form = find_sand_species(g.kind).bio_form;
            const float tumble = (form == BiogenicForm::None || form == BiogenicForm::ConcentricOoid) ? 1.5f : 0.30f;
            g.f = crystal_frame(normalize3(Vec3{0.0f, 1.0f, 0.0f} + hash_unit_dir(id) * tumble));
            const float turn = 6.2831853f * j.z;
            const Vec3 u2 = g.f.u * std::cos(turn) + g.f.v * std::sin(turn);
            g.f = {u2, g.f.axis, cross3(g.f.axis, u2)};
            grains->push_back(g);
        }
    const auto pick = [=](Vec3 p) -> const Grain& {
        const auto cell = [&](float v) { return std::clamp(static_cast<int>(std::floor(v / pitch)), 0, across - 1); };
        return (*grains)[static_cast<std::size_t>(cell(p.z) * across + cell(p.x))];
    };
    ProceduralShape s{};
    s.name = std::string(col.name) + " grains";
    s.max = {static_cast<float>(across) * pitch, pitch, static_cast<float>(across) * pitch};
    s.detail_m = pitch / 26.0f;
    s.distance = [=](Vec3 p) {
        const Grain& g = pick(p);
        return sand_grain_distance(g.kind, g.f.to_local(p - g.c) * (1.0f / g.r), wear, g.id) * g.r;
    };
    s.look = [=](Vec3 p, Vec3) {
        const Grain& g = pick(p);
        return sand_grain_look_at(g.kind, g.f.to_local(p - g.c) * (1.0f / g.r), wear, g.id);
    };
    return s;
}

[[nodiscard]] inline ProceduralShape make_sand_bed(std::uint16_t collection_id, float size_m = 0.8f, float wetness = 0.0f, std::uint32_t seed = 1U) {
    const auto& col = find_sand_collection(collection_id);
    const float depth = 0.05f + 2.0f * col.ripple_amplitude_m;
    const float cell = size_m / 96.0f;
    const std::uint16_t id = col.id;
    ProceduralShape s{};
    s.name = std::string(col.name) + " bed";
    s.min = {0.0f, -depth, 0.0f};
    s.max = {size_m, 2.0f * col.ripple_amplitude_m, size_m};
    s.detail_m = cell;
    s.distance = [=](Vec3 p) {
        const auto r = eval_sand_ripples({p.x, 0.0f, p.z}, {1.0f, 0.0f, 0.3f}, col.ripple_wavelength_m, col.ripple_amplitude_m, seed);
        return (p.y - r.height_m) * 0.8f;
    };
    s.look = [=](Vec3 p, Vec3) {
        const auto e = eval_sand_surface_3d(id, p, {1.0f, 0.0f, 0.3f}, wetness, seed, 0.35f * cell);
        // Broad, faint patches remain where single grains are too small to see
        const float patch = 0.94f + 0.10f * fbm_3d(p * 9.0f, 3, seed + 5U) + 0.04f * std::clamp(e.ripple_height_m / std::max(col.ripple_amplitude_m, 1.0e-4f), -1.0f, 1.0f);
        const Vec3 c = e.surface.base_color * (e.surface.micro_ao * patch);
        return SurfaceLook{{clamp01(c.x), clamp01(c.y), clamp01(c.z)}, e.surface.roughness, e.surface.metallic};
    };
    return s;
}

// ----------------------------------------------------------------------------
// Landscape-scale shapes
// ----------------------------------------------------------------------------
[[nodiscard]] inline ProceduralShape make_rock_outcrop(LithologyKind lithology, const RockFormConfig& cfg = {}) {
    const std::uint16_t preset = preset_for_lithology(lithology);
    // Cliff with a slightly wavy face near z = 1.6 and its top near y = 6.3
    const auto cliff = [](Vec3 p) {
        const float face = 1.6f + 0.7f * fbm_3d({p.x * 0.18f, p.y * 0.10f, 0.0f}, 3, 5U) + 0.05f * p.y - p.z;
        return std::max(face, p.y - 6.3f - 0.4f * fbm_3d({p.x * 0.3f, 0.0f, p.z * 0.3f}, 3, 8U));
    };
    const auto form = [=](Vec3 p) { return sample_rock_form(p, cliff, lithology, p.y + 0.04f * p.x, cfg); };
    ProceduralShape s{};
    s.name = "Outcrop of " + std::string(find_mineral_preset(preset).name);
    s.max = {9.0f, 7.0f, 6.0f};
    s.grounded = true;
    s.detail_m = 0.1f;
    s.distance = [=](Vec3 p) { return form(p).sdf_m; };
    s.look = [=](Vec3 p, Vec3 n) {
        const RockFormSample r = form(p);
        GeologySample gs{};
        gs.bedding_coord = p.y + 0.04f * p.x;
        const auto m = eval_mineral_preset(preset, p, n, gs, 1U, 0.02f);
        WeatheringConfig wc{};
        wc.moss_amount = 0.20f;
        WeatheringExposure x{};
        x.joint_distance_m = r.joint_distance_m;
        x.dampness = 0.35f;
        x.sun = 0.6f;
        x.rain_streaks = 0.7f * cfg.weathering;
        x.joint_rust = 0.45f * cfg.weathering;
        const bool fresh = r.exposure < 0.5f; // deep rock has never seen the weather
        const auto w = evaluate_weathering_layers(m, p, 0.85f, 0.0f, fresh, wc, 17U, x);
        const float shade = 0.86f + 0.28f * u32_to_unit(pcg_u32(r.block_id));
        return SurfaceLook{w.surface.base_color * shade, w.surface.roughness, w.surface.metallic};
    };
    return s;
}

[[nodiscard]] inline ProceduralShape make_rubble(LithologyKind lithology, const RubbleConfig& cfg = {}) {
    const std::uint16_t preset = preset_for_lithology(lithology);
    ProceduralShape s{};
    s.name = "Rubble of " + std::string(find_mineral_preset(preset).name);
    s.min = {0.0f, -0.3f, 0.0f};
    s.max = {8.0f, 1.5f, 8.0f};
    s.detail_m = 0.07f;
    s.distance = [=](Vec3 p) {
        const float ground = p.y - 0.06f * fbm_3d({p.x * 1.2f, 0.0f, p.z * 1.2f}, 3, 77U);
        const float stones = sample_rubble(p, [](float, float) { return 0.0f; }, [](float, float) { return 0.8f; }, cfg);
        return std::min(ground, stones + 0.03f * fbm_3d(p * 5.0f, 3, 3U));
    };
    s.look = [=](Vec3 p, Vec3 n) {
        SurfaceLook l = shape_detail::preset_look(preset, p, n, p.y, 1U, 0.02f);
        l.color = l.color * (0.93f + 0.12f * fbm_3d(p * 3.0f, 3, 9U));
        if (p.y < 0.05f) l.color = lerp3(l.color, {0.27f, 0.22f, 0.155f}, 0.7f);
        return l;
    };
    return s;
}

[[nodiscard]] inline ProceduralShape make_fracture_blocks(FractureStyle style, LithologyKind lithology, std::uint32_t seed = 42U) {
    static constexpr std::array<const char*, 4> kNames{"Tabular", "Prismatic", "Polyhedral", "Sheared"};
    const std::uint16_t preset = preset_for_lithology(lithology);
    ProceduralShape s{};
    s.name = std::string(kNames[static_cast<std::size_t>(style)]) + " fracture blocks";
    s.max = {6.0f, 6.0f, 6.0f};
    s.detail_m = 0.08f;
    s.distance = [=](Vec3 p) { return evaluate_implicit_fracture_block(p, style, 2.5f, seed, 0.09f).sdf_m; };
    s.look = [=](Vec3 p, Vec3 n) {
        SurfaceLook l = shape_detail::preset_look(preset, p, n, p.y, 1U, 0.02f);
        l.color = l.color * (0.80f + 0.40f * u32_to_unit(pcg_u32(evaluate_implicit_fracture_block(p, style, 2.5f, seed, 0.09f).block_id)));
        return l;
    };
    return s;
}

// A world with something of everything, for make_strata_block
[[nodiscard]] inline GeologyWorldConfig showcase_geology() {
    GeologyWorldConfig g{};
    g.strata_thickness_m = 3.0f;
    g.karst_intensity = 0.35f;
    g.vein_frequency_inv_m = 0.09f;
    g.vein_threshold = 0.07f;
    g.folds.push_back({{0.0f, 0.0f, 1.0f}, 46.0f, 3.5f, 0.4f});
    g.faults.push_back({{-6.0f, 0.0f, 0.0f}, {0.90f, 0.43f, 0.0f}, {0.0f, -4.0f, 0.0f}, 0.35f});
    g.dikes.push_back({{9.0f, 0.0f, 0.0f}, {0.95f, -0.25f, 0.18f}, 0.9f, 0.6f, LithologyKind::ColumnarBasalt});
    return g;
}

[[nodiscard]] inline ProceduralShape make_strata_block(const GeologyWorldConfig& world, Vec3 min, Vec3 max, float detail_m) {
    GeologyWorldConfig w = world;
    // Veins thinner than a cell would only show up as scattered blobs
    if (w.vein_threshold < 1.5f * detail_m * w.vein_frequency_inv_m) w.enable_hydrothermal_veins = false;
    const auto cfg = std::make_shared<const GeologyWorldConfig>(w);
    ProceduralShape s{};
    s.name = "Layered ground";
    s.min = min;
    s.max = max;
    s.detail_m = detail_m;
    s.grounded = true;
    s.distance = [=](Vec3 p) {
        const float ground = p.y - (max.y - 1.8f + 1.5f * fbm_3d({p.x * 0.07f, 0.0f, p.z * 0.07f}, 4, cfg->seed));
        if (ground >= 0.0f || cfg->karst_intensity <= 0.0f) return ground;
        const float cave = sample_geology_field(p, *cfg).karst_void - 0.5f; // > 0 in open cave
        return std::max(ground, cave * detail_m);
    };
    s.look = [=](Vec3 p, Vec3 n) {
        const GeologySample g = sample_geology_field(p, *cfg);
        const auto m = eval_mineral_preset(preset_for_lithology(g.lithology), p, n, g, 1U, 0.25f * detail_m);
        Vec3 c = m.base_color;
        c = lerp3(c, {0.80f, 0.78f, 0.74f}, 0.8f * clamp01(g.vein_mask));
        c = lerp3(c, {0.30f, 0.24f, 0.20f}, 0.6f * clamp01(g.fault_damage));
        c = c * (1.0f - 0.45f * clamp01(g.contact_bake));
        return SurfaceLook{c, m.roughness, m.metallic};
    };
    return s;
}

// Everything this module can generate, ready for either output
[[nodiscard]] inline std::vector<ProceduralShape> all_procedural_shapes() {
    std::vector<ProceduralShape> v;
    for (std::size_t i = 0; i < kMineralPresetCount; ++i) v.push_back(make_mineral_specimen(static_cast<std::uint16_t>(i)));
    for (std::size_t i = 0; i < kSandGrainSpeciesCount; ++i) v.push_back(make_sand_grain(static_cast<SandGrainKind>(i)));
    for (std::size_t i = 0; i < kSandCollectionCount; ++i) {
        v.push_back(make_sand_scatter(static_cast<std::uint16_t>(i)));
        v.push_back(make_sand_bed(static_cast<std::uint16_t>(i)));
    }
    for (int i = 0; i < 16; ++i) v.push_back(make_rock_outcrop(static_cast<LithologyKind>(i)));
    v.push_back(make_rubble(LithologyKind::RedSandstone));
    RubbleConfig boulders{};
    boulders.roundness = 0.75f;
    v.push_back(make_rubble(LithologyKind::Granite, boulders));
    v.push_back(make_fracture_blocks(FractureStyle::Tabular, LithologyKind::KarstLimestone));
    v.push_back(make_fracture_blocks(FractureStyle::Prismatic, LithologyKind::ColumnarBasalt));
    v.push_back(make_fracture_blocks(FractureStyle::Polyhedral, LithologyKind::Granite));
    v.push_back(make_fracture_blocks(FractureStyle::Sheared, LithologyKind::Slate));
    v.push_back(make_strata_block(showcase_geology(), {-20.0f, -20.0f, 0.0f}, {20.0f, 10.0f, 16.0f}, 0.4f));
    return v;
}

} // namespace dve::geo
