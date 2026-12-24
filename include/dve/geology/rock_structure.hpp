#pragma once
// ============================================================================
// DVE-ProceduralGeology — Joint-controlled rock shapes (MIT)
//
// Turns a plain outcrop shape into rock that breaks the way real rock does:
//   Bedded    beds of varying thickness, soft partings that recess, vertical
//             joints whose spacing follows bed thickness (sandstone, limestone)
//   Massive   three joint sets, corners that round into corestones (granite)
//   Foliated  thin slabs along a dipping cleavage, in packets (slate, schist)
//   Columnar  cooling columns broken by cross-joints (basalt)
//
// Joints are closed deep inside the rock and open only near the outcrop surface,
// so the interior is solid and carving into it does not reveal ready-made gaps.
//
// `outcrop` is any callable float(Vec3): negative inside the unweathered rock,
// roughly in metres. Everything is a pure function of position and seed, so
// bricks can be filled in any order or on any thread.
// ============================================================================

#include "geology_field.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace dve::geo {

enum class RockStructureFamily : std::uint8_t { Bedded, Massive, Foliated, Columnar };

struct RockStructureStyle {
    RockStructureFamily family{RockStructureFamily::Massive};
    float layer_m{1.6f};          // mean bed / sheet / cleavage packet thickness / cross-joint spacing
    float joint_ratio{1.5f};      // joint spacing divided by layer thickness
    float min_joint_m{0.9f};      // joints never closer than this
    float soft_fraction{0.0f};    // share of each bed cycle that is a weak parting
    float corner_radius_m{0.10f}; // corner rounding at full weathering
    float relief_m{0.05f};        // small-scale surface roughness
};

[[nodiscard]] inline RockStructureStyle rock_structure_style(LithologyKind k) noexcept {
    using F = RockStructureFamily;
    switch (k) {
        case LithologyKind::RedSandstone:           return {F::Bedded, 0.95f, 2.1f, 1.20f, 0.16f, 0.12f, 0.085f};
        case LithologyKind::KarstLimestone:         return {F::Bedded, 0.75f, 1.7f, 0.90f, 0.09f, 0.20f, 0.070f};
        case LithologyKind::Dolomite:               return {F::Bedded, 0.90f, 1.5f, 0.90f, 0.07f, 0.12f, 0.060f};
        case LithologyKind::FissileShale:           return {F::Bedded, 0.22f, 2.0f, 0.45f, 0.45f, 0.03f, 0.030f};
        case LithologyKind::Slate:                  return {F::Foliated, 0.70f, 1.6f, 0.90f, 0.0f, 0.03f, 0.020f};
        case LithologyKind::Phyllite:               return {F::Foliated, 0.60f, 1.5f, 0.80f, 0.0f, 0.04f, 0.035f};
        case LithologyKind::MicaSchist:             return {F::Foliated, 0.80f, 1.6f, 0.90f, 0.0f, 0.07f, 0.050f};
        case LithologyKind::ColumnarBasalt:         return {F::Columnar, 0.95f, 1.0f, 0.50f, 0.0f, 0.05f, 0.015f};
        case LithologyKind::VesicularBasalt:        return {F::Massive, 1.10f, 1.4f, 0.90f, 0.0f, 0.18f, 0.080f};
        case LithologyKind::Gneiss:                 return {F::Massive, 1.30f, 1.7f, 1.20f, 0.0f, 0.30f, 0.060f};
        case LithologyKind::Quartzite:              return {F::Massive, 0.90f, 1.4f, 0.90f, 0.0f, 0.08f, 0.040f};
        case LithologyKind::VeinQuartz:
        case LithologyKind::PyriteOre:              return {F::Massive, 0.80f, 1.3f, 0.70f, 0.0f, 0.06f, 0.040f};
        case LithologyKind::Granite:
        case LithologyKind::Pegmatite:
        case LithologyKind::LabradoriteAnorthosite: return {F::Massive, 1.60f, 1.5f, 1.40f, 0.0f, 0.85f, 0.070f};
    }
    return {};
}

struct RockFormConfig {
    std::uint32_t seed{42U};
    float scale{1.0f};             // multiplies every block dimension
    float weathering{0.7f};        // 0 = freshly quarried, 1 = long exposed
    float weather_depth_m{1.8f};   // how far below the surface joints are open
    float joint_opening_m{0.02f};  // half-width of a fully weathered joint
    float block_loss{0.10f};       // share of face blocks that have fallen out
    float strike_rad{0.25f};       // compass direction of the main joint set
    float foliation_dip_rad{0.75f};// tilt of slate / schist cleavage from horizontal
    Vec3  column_axis{0.0f, 1.0f, 0.0f};
    float column_diameter_m{0.65f};
};

struct RockFormSample {
    float         sdf_m{1.0f};            // < 0 inside rock
    float         step_m{0.5f};           // longest ray-march step that cannot skip a block; the
                                          // distance jumps at joints, so use min(sdf_m * 0.6, step_m)
    float         joint_distance_m{1.0f}; // distance to the nearest joint or bedding plane
    float         exposure{0.0f};         // 1 at the outcrop surface, 0 below the weathered zone
    float         hardness{1.0f};         // 0 = weak parting, 1 = strong bed
    float         recess_m{0.0f};         // how far this block sits behind the outcrop surface
    std::uint32_t block_id{0U};
    bool          fallen{false};          // this block has dropped out of the face
};

namespace rock_detail {

[[nodiscard]] inline float smooth_max(float a, float b, float k) noexcept {
    if (k <= 1.0e-5f) return std::max(a, b);
    const float h = std::max(k - std::abs(a - b), 0.0f) / k;
    return std::max(a, b) + h * h * k * 0.25f;
}

struct Interval {
    std::int32_t id{0};
    float        lo{0.0f};
    float        hi{1.0f};
    [[nodiscard]] float mid() const noexcept { return 0.5f * (lo + hi); }
    [[nodiscard]] float size() const noexcept { return hi - lo; }
    [[nodiscard]] float distance(float u) const noexcept { return std::min(u - lo, hi - u); }
};

// Irregularly spaced parallel planes. irregularity < 1 keeps the planes in order.
[[nodiscard]] inline Interval interval_at(float u, float spacing, float irregularity, std::uint32_t seed) noexcept {
    const float s = std::max(spacing, 1.0e-3f);
    const float irr = std::clamp(irregularity, 0.0f, 0.95f);
    const auto plane = [&](std::int32_t k) noexcept {
        return (static_cast<float>(k) + irr * (u32_to_unit(hash3i(k, 11, 23, seed)) - 0.5f)) * s;
    };
    auto i = static_cast<std::int32_t>(std::floor(u / s));
    if (u < plane(i)) --i;
    else if (u >= plane(i + 1)) ++i;
    return {i, plane(i), plane(i + 1)};
}

[[nodiscard]] inline float hash01(std::int32_t a, std::int32_t b, std::int32_t c, std::uint32_t seed) noexcept {
    return u32_to_unit(hash3i(a, b, c, seed));
}

} // namespace rock_detail

// Shapes one lithology. `bedding_coord` is GeologySample::bedding_coord (or just p.y),
// so folded beds give folded ledges.
template <class Outcrop>
[[nodiscard]] RockFormSample sample_rock_form(
    Vec3 p, Outcrop&& outcrop, LithologyKind lithology, float bedding_coord, const RockFormConfig& cfg) {
    using rock_detail::hash01;
    using rock_detail::interval_at;
    using rock_detail::smooth_max;

    const RockStructureStyle st = rock_structure_style(lithology);
    const float scale = std::max(cfg.scale, 0.05f);
    const float layer = st.layer_m * scale;
    const float d = outcrop(p);
    const float depth = std::max(cfg.weather_depth_m, 0.05f);
    const std::uint32_t seed = cfg.seed;

    RockFormSample out{};
    out.exposure = clamp01(1.0f + d / depth);
    if (d > 1.5f) { // well outside: no block can reach this far
        out.sdf_m = d - 1.0f;
        out.step_m = std::max(0.25f, d - 1.0f);
        return out;
    }
    const float w = clamp01(cfg.weathering) * smoothstep(0.0f, 0.6f, out.exposure);

    // Joint-set frame: strike along x-z, plus vertical
    const float cs = std::cos(cfg.strike_rad), sn = std::sin(cfg.strike_rad);
    Vec3 axis_u{cs, 0.0f, sn};
    Vec3 axis_v{-sn, 0.0f, cs};
    Vec3 axis_w{0.0f, 1.0f, 0.0f};

    // Middle of the block. Worked out from the joint planes alone, without the small wander added
    // to them, so every point of a block gets the same answer and the block stays or falls whole.
    Vec3  center = p;
    float face_d = 0.0f;    // distance to the block's nearest side, rounded at corners (< 0 inside)
    float joint = 1.0f;     // unrounded distance to the nearest joint
    float half = 0.5f;      // typical half-size of the block
    float softness_recess = 0.0f;
    float radius = st.corner_radius_m * scale * w;

    switch (st.family) {
        case RockStructureFamily::Bedded: {
            const auto cyc = interval_at(bedding_coord, layer, 0.85f, seed ^ 0xBEDU);
            const float r_bed = hash01(cyc.id, 1, 0, seed);
            const float soft = cyc.size() * std::clamp(st.soft_fraction * (0.5f + r_bed), 0.0f, 0.8f);
            const rock_detail::Interval bed{cyc.id, cyc.lo + soft, cyc.hi};
            const float spacing = std::max(st.min_joint_m * scale, st.joint_ratio * bed.size());
            const std::uint32_t bs = seed + 977U * static_cast<std::uint32_t>(cyc.id);
            const float wander = 0.16f * scale * fbm_3d(p * (0.9f / scale), 3, bs);
            const float u = dot3(p, axis_u) + wander;
            const float v = dot3(p, axis_v) - wander;
            const auto a = interval_at(u, spacing, 0.8f, bs + 1U);
            const auto b = interval_at(v, spacing * 1.15f, 0.8f, bs + 2U);
            // Master joints cut every bed at the same place
            const float um = dot3(p, axis_u) + 0.25f * fbm_3d(p * 0.3f, 2, seed + 3U);
            const auto m = interval_at(um, 6.0f * scale, 0.7f, seed + 4U);
            const float du = std::min(a.distance(u), m.distance(um));
            const float dv = b.distance(v);
            center = axis_u * a.mid() + axis_v * b.mid() + axis_w * (p.y + bed.mid() - bedding_coord);
            half = 0.5f * std::min(a.size(), b.size());
            out.block_id = hash3i(a.id, cyc.id, b.id, seed);
            if (bedding_coord < bed.lo) {
                // Weak parting: crumbles back evenly, and goes with the block it carries
                out.hardness = 0.0f;
                joint = std::min({bedding_coord - cyc.lo, bed.lo - bedding_coord, a.distance(u), dv});
                softness_recess = (0.22f + 0.22f * r_bed + 0.10f * fbm_3d(p * 0.6f, 2, seed + 5U)) * std::min(1.0f, scale);
                face_d = -1.0f;
                radius = 0.0f;
                break;
            }
            out.hardness = 0.45f + 0.55f * hash01(cyc.id, 2, 0, seed);
            const float dw = bed.distance(bedding_coord);
            joint = std::min({du, dv, dw});
            face_d = smooth_max(smooth_max(-du, -dv, radius), -dw, radius);
            softness_recess = 0.42f * (1.0f - out.hardness) * std::min(1.0f, scale);
            break;
        }
        case RockStructureFamily::Massive: {
            const Vec3 q = p + Vec3{fbm_3d(p * (0.38f / scale), 3, seed + 11U), 0.9f * fbm_3d(p * (0.30f / scale), 3, seed + 12U),
                                    fbm_3d(p * (0.38f / scale), 3, seed + 13U)} * (0.35f * scale);
            axis_w = normalize3({0.10f, 1.0f, 0.05f});
            const float s = dot3(q, axis_w);
            const auto c = interval_at(s, layer, 0.75f, seed + 14U);
            const std::uint32_t cseed = seed + 131U * static_cast<std::uint32_t>(c.id);
            const float u = dot3(q, axis_u) + 0.14f * p.y;
            const float v = dot3(q, axis_v) - 0.10f * p.y;
            const float spacing = std::max(st.min_joint_m * scale, st.joint_ratio * layer);
            const auto a = interval_at(u, spacing, 0.75f, cseed + 15U);
            const auto b = interval_at(v, spacing * 1.1f, 0.75f, cseed + 16U);
            const float du = a.distance(u), dv = b.distance(v), dw = c.distance(s);
            // Rock open to the sky rounds fastest
            const float sky = clamp01(0.5f + 0.5f * outcrop(p + Vec3{0.0f, 2.0f * scale, 0.0f}));
            radius *= 0.40f + 0.60f * sky;
            radius = std::min(radius, 0.9f * std::min({a.size(), b.size(), c.size()}) * 0.5f);
            joint = std::min({du, dv, dw});
            face_d = smooth_max(smooth_max(-du, -dw, radius), -dv, radius);
            {
                // Point where the three tilted mid-planes meet
                const float wu = dot3(axis_w, axis_u), wv = dot3(axis_w, axis_v);
                const float y = (c.mid() - wu * a.mid() - wv * b.mid()) / (axis_w.y - 0.14f * wu + 0.10f * wv);
                center = axis_u * (a.mid() - 0.14f * y) + axis_v * (b.mid() + 0.10f * y) + Vec3{0.0f, y, 0.0f};
            }
            half = 0.5f * std::min(a.size(), b.size());
            out.hardness = 0.7f + 0.3f * hash01(a.id, b.id, c.id, seed + 17U);
            out.block_id = hash3i(a.id, c.id, b.id, seed);
            break;
        }
        case RockStructureFamily::Foliated: {
            // Cleavage plane dips along axis_u
            const float cd = std::cos(cfg.foliation_dip_rad), sd = std::sin(cfg.foliation_dip_rad);
            axis_w = normalize3(axis_u * sd + Vec3{0.0f, cd, 0.0f});
            const Vec3 axis_dip = normalize3(cross3(axis_w, axis_v));
            const float s = dot3(p, axis_w) + 0.10f * scale * fbm_3d(p * (0.45f / scale), 2, seed + 21U);
            const auto pack = interval_at(s, layer, 0.8f, seed + 22U);
            const auto slab = interval_at(s, layer * 0.17f, 0.8f, seed + 23U);
            const std::uint32_t ps = seed + 389U * static_cast<std::uint32_t>(pack.id);
            const float spacing = std::max(st.min_joint_m * scale, st.joint_ratio * layer);
            const float u = dot3(p, axis_dip), v = dot3(p, axis_v);
            const auto a = interval_at(u, spacing, 0.85f, ps + 24U);
            const auto b = interval_at(v, spacing * 0.8f, 0.85f, ps + 25U);
            const float du = a.distance(u), dv = b.distance(v), dw = pack.distance(s);
            joint = std::min({du, dv, dw});
            face_d = smooth_max(smooth_max(-du, -dv, radius), -dw, radius);
            center = axis_dip * a.mid() + axis_v * b.mid() + axis_w * pack.mid();
            half = 0.5f * std::min(a.size(), b.size());
            // Slab edges step in and out like a stack of uneven tiles
            softness_recess = 0.13f * scale * hash01(slab.id, a.id, b.id, seed + 26U);
            out.hardness = 0.6f + 0.4f * hash01(pack.id, 3, 3, seed);
            out.block_id = hash3i(a.id, pack.id, b.id, seed);
            out.step_m = std::max(0.02f, slab.distance(s) + 0.01f);
            break;
        }
        case RockStructureFamily::Columnar: {
            axis_w = normalize3(cfg.column_axis);
            build_tangent_basis(axis_w, {1.0f, 0.0f, 0.0f}, axis_u, axis_v);
            const float dia = std::max(cfg.column_diameter_m * scale, 0.05f);
            const float s = dot3(p, axis_w);
            // Columns lean and wander slightly along their length
            const auto bend_at = [&](float along) { return 0.12f * dia * std::sin(along * 0.55f / scale); };
            const float bend = bend_at(s);
            const Vec2 q{(dot3(p, axis_u) + bend) / dia, dot3(p, axis_v) / dia};
            const auto col = voronoi_columns_2d(q, kBasaltColumnJitter, seed ^ 0xBA5A17U);
            const auto id = static_cast<std::int32_t>(col.cell_id & 0x7FFFFFFFU);
            const auto c = interval_at(s, layer, 0.8f, col.cell_id);
            const float ds = col.edge_distance * dia, dw = c.distance(s);
            joint = std::min(ds, dw);
            face_d = smooth_max(-ds, -dw, radius * 0.5f);
            center = axis_u * (col.center.x * dia - bend_at(c.mid())) + axis_v * (col.center.y * dia) + axis_w * c.mid();
            half = 0.5f * dia;
            out.hardness = 0.8f + 0.2f * hash01(id, 5, 5, seed);
            out.block_id = hash3i(id, c.id, 0, seed);
            break;
        }
    }

    const float r1 = u32_to_unit(pcg_u32(out.block_id ^ 0x51EDU));
    const float r2 = u32_to_unit(pcg_u32(out.block_id ^ 0xA77CU));
    float recess = w * (softness_recess + 0.30f * std::min(half, 0.8f) * r1 * r1);

    // Whole blocks stay or go: a block whose middle is outside the outcrop has already fallen,
    // and a few more are missing from the face.
    if (w > 0.0f) {
        const float center_d = outcrop(center);
        out.fallen = center_d > 0.0f || (center_d > -1.4f * half && r2 < cfg.block_loss);
        if (out.fallen) recess += w * (center_d > 0.0f ? 2.0f * half + 1.0f : 0.8f * half);
    }

    const float relief = st.relief_m * scale * w * fbm_3d(p * (1.5f / scale), 5, seed + 31U);
    const float opening = -0.03f + (0.03f + cfg.joint_opening_m) * w; // closed (negative) at depth
    out.sdf_m = smooth_max(d + recess + relief, face_d + opening, radius);
    out.recess_m = recess;
    out.joint_distance_m = std::max(0.0f, joint);
    out.step_m = std::min(out.step_m, joint + std::max(0.003f, 0.4f * opening));
    return out;
}

// Smooth surface direction at p. The distance jumps where one block meets another, so ordinary
// central differences give speckled normals along joints; this only compares points in p's block.
// `sample` is any callable RockFormSample(Vec3).
template <class Sample>
[[nodiscard]] Vec3 rock_form_normal(Vec3 p, Sample&& sample, float epsilon_m = 0.006f) {
    const RockFormSample here = sample(p);
    const auto slope = [&](Vec3 axis) {
        const RockFormSample hi = sample(p + axis * epsilon_m), lo = sample(p - axis * epsilon_m);
        const bool use_hi = hi.block_id == here.block_id, use_lo = lo.block_id == here.block_id;
        if (use_hi && use_lo) return 0.5f * (hi.sdf_m - lo.sdf_m);
        if (use_hi) return hi.sdf_m - here.sdf_m;
        if (use_lo) return here.sdf_m - lo.sdf_m;
        return 0.0f;
    };
    const Vec3 g{slope({1.0f, 0.0f, 0.0f}), slope({0.0f, 1.0f, 0.0f}), slope({0.0f, 0.0f, 1.0f})};
    return length3(g) > 1.0e-7f ? normalize3(g) : Vec3{0.0f, 1.0f, 0.0f};
}

// ----------------------------------------------------------------------------
// Fallen rubble. ground(x, z) gives ground height; density(x, z) in [0, 1] says how
// much rubble lies there (high at the cliff foot, fading outwards).
// ----------------------------------------------------------------------------
struct RubbleConfig {
    std::uint32_t seed{77U};
    float spacing_m{1.15f};
    float min_size_m{0.12f};
    float max_size_m{0.55f};
    float roundness{0.25f}; // 0.2 = fresh sandstone blocks, 0.7 = granite boulders
};

template <class Ground, class Density>
[[nodiscard]] float sample_rubble(Vec3 p, Ground&& ground, Density&& density, const RubbleConfig& cfg) {
    const float g = std::max(cfg.spacing_m, 2.0f * cfg.max_size_m);
    const auto cx = static_cast<std::int32_t>(std::floor(p.x / g));
    const auto cz = static_cast<std::int32_t>(std::floor(p.z / g));
    float best = 0.6f * g;
    for (std::int32_t dz = -1; dz <= 1; ++dz) {
        for (std::int32_t dx = -1; dx <= 1; ++dx) {
            const std::int32_t x = cx + dx, z = cz + dz;
            const Vec3 r = hash3f(x, 1, z, cfg.seed);
            const Vec3 t = hash3f(x, 2, z, cfg.seed);
            const float wx = (static_cast<float>(x) + 0.2f + 0.6f * r.x) * g;
            const float wz = (static_cast<float>(z) + 0.2f + 0.6f * r.y) * g;
            if (t.x >= density(wx, wz)) continue;
            // Many small stones, few large ones
            const float size = cfg.min_size_m + (cfg.max_size_m - cfg.min_size_m) * r.z * r.z;
            const Vec3 hs{size, size * (0.45f + 0.35f * t.y), size * (0.60f + 0.40f * t.z)};
            Vec3 q = p - Vec3{wx, ground(wx, wz) + 0.55f * hs.y, wz};
            const float yaw = 6.2831853f * r.x, tilt = 0.7f * (t.z - 0.5f);
            const float cy = std::cos(yaw), sy = std::sin(yaw), ct = std::cos(tilt), stl = std::sin(tilt);
            q = {cy * q.x + sy * q.z, q.y, -sy * q.x + cy * q.z};
            q = {ct * q.x + stl * q.y, -stl * q.x + ct * q.y, q.z};
            const float rad = clamp01(cfg.roundness) * std::min({hs.x, hs.y, hs.z});
            const Vec3 e{std::abs(q.x) - hs.x + rad, std::abs(q.y) - hs.y + rad, std::abs(q.z) - hs.z + rad};
            const Vec3 o{std::max(e.x, 0.0f), std::max(e.y, 0.0f), std::max(e.z, 0.0f)};
            best = std::min(best, length3(o) + std::min(std::max({e.x, e.y, e.z}), 0.0f) - rad);
        }
    }
    return best;
}

// ----------------------------------------------------------------------------
// Clears solid voxels with no face-connected path to the bottom layer, so nothing
// starts out hanging in the air. solid is indexed x + nx * (y + ny * z), y up.
// Returns the number cleared.
// ----------------------------------------------------------------------------
inline std::size_t remove_unsupported_voxels(std::span<std::uint8_t> solid, int nx, int ny, int nz) {
    if (nx <= 0 || ny <= 0 || nz <= 0) return 0U;
    const auto sx = static_cast<std::size_t>(nx), sy = static_cast<std::size_t>(ny), sz = static_cast<std::size_t>(nz);
    if (solid.size() != sx * sy * sz) return 0U;
    std::vector<std::uint8_t> seen(solid.size(), 0U);
    std::vector<std::size_t> stack;
    const auto push = [&](std::size_t i) {
        if (solid[i] != 0U && seen[i] == 0U) { seen[i] = 1U; stack.push_back(i); }
    };
    for (std::size_t z = 0; z < sz; ++z)
        for (std::size_t x = 0; x < sx; ++x) push(x + sx * (sy * z));
    while (!stack.empty()) {
        const std::size_t i = stack.back();
        stack.pop_back();
        const std::size_t x = i % sx, y = (i / sx) % sy, z = i / (sx * sy);
        if (x > 0) push(i - 1);
        if (x + 1 < sx) push(i + 1);
        if (y > 0) push(i - sx);
        if (y + 1 < sy) push(i + sx);
        if (z > 0) push(i - sx * sy);
        if (z + 1 < sz) push(i + sx * sy);
    }
    std::size_t removed = 0U;
    for (std::size_t i = 0; i < solid.size(); ++i)
        if (solid[i] != 0U && seen[i] == 0U) { solid[i] = 0U; ++removed; }
    return removed;
}

} // namespace dve::geo
