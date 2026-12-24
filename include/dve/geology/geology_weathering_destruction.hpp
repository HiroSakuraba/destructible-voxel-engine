#pragma once
// ============================================================================
// DVE-ProceduralGeology — Non-Destructive Weathering & Cleavage Destruction (MIT)
// Clean-room C++23 bridge to DVE's material_layers.hpp & destruction_material.hpp:
//   - LITHI-style masked surface effect stack (cavity grime, edge wear, cracks,
//     lichen, moss, upward-facing snow) evaluated live in 3D without UV baking
//   - FractureExposure override: fresh blasted interiors strip biological cover
//     and sharpen mineral cleavage luster & micro-contrast
//   - Cleavage-biased voxel damage weighting along bedding/foliation planes
// ============================================================================

#include "mineral_micro_optics.hpp"

#include <algorithm>
#include <cmath>

namespace dve::geo {

struct WeatheringConfig {
    float cavity_grime{0.45f};
    float edge_wear{0.35f};
    float lichen_amount{0.25f};
    float moss_amount{0.35f};
    float snow_amount{0.0f};
    float wetness{0.0f};
};

// Where a point sits on the outcrop. The defaults give the plain noise-and-slope weathering.
struct WeatheringExposure {
    float joint_distance_m{1.0e3f}; // RockFormSample::joint_distance_m
    float dampness{0.5f};           // 0 = arid, 1 = seep / north-facing hollow
    float sun{0.0f};                // 0 = shaded, 1 = full sun; dries moss out
    float rain_streaks{0.0f};       // strength of dark run-off streaks on steep faces
    float joint_rust{0.0f};         // strength of iron staining beside joints
};

struct WeatheredMineralOutput {
    MineralSurfaceEval surface{};
    float moss_mask{0.0f};
    float lichen_mask{0.0f};
    float snow_mask{0.0f};
    float edge_wear_mask{0.0f};
    float streak_mask{0.0f};
    float rust_mask{0.0f};
};

// Composites weathering layers onto a 3D mineral sample.
// When `is_fresh_fracture` is true (DVE DestructionSurfaceKind::Fracture),
// biological cover & snow are stripped and fresh cleavage luster is exposed.
[[nodiscard]] inline WeatheredMineralOutput evaluate_weathering_layers(
    const MineralSurfaceEval& base,
    Vec3 world_pos_m,
    float voxel_ao,
    float convex_curvature,
    bool is_fresh_fracture,
    const WeatheringConfig& cfg,
    std::uint32_t seed = 17U,
    const WeatheringExposure& site = {}) noexcept {
    WeatheredMineralOutput out{};
    out.surface = base;

    if (is_fresh_fracture) {
        // Freshly broken rock: no moss/lichen/snow, crisper specular cleavage, higher micro-contrast
        out.surface.roughness = std::max(0.08f, base.roughness * 0.80f);
        out.surface.glint_density = base.glint_density * 1.35f;
        out.surface.base_color = base.base_color * 1.06f;
        return out;
    }

    const float up = clamp01(base.normal.y);
    const float cavity = clamp01(1.0f - voxel_ao);
    const float n_bio = 0.5f + 0.5f * fbm_3d(world_pos_m * 0.9f, 3, seed ^ 0xB10U);

    // 1. Cavity grime darkening + roughness boost
    if (cfg.cavity_grime > 0.0f) {
        const float g = cavity * cfg.cavity_grime;
        out.surface.base_color = lerp3(out.surface.base_color, {0.06f, 0.055f, 0.048f}, g * 0.65f);
        out.surface.roughness = std::min(0.96f, out.surface.roughness + g * 0.22f);
    }

    // 2. Exposed convex edge wear (chipped, lighter, slightly rougher)
    if (cfg.edge_wear > 0.0f) {
        out.edge_wear_mask = clamp01(convex_curvature * cfg.edge_wear);
        out.surface.base_color = lerp3(out.surface.base_color, out.surface.base_color * 1.28f + Vec3{0.05f, 0.05f, 0.05f}, out.edge_wear_mask * 0.5f);
        out.surface.roughness = std::min(0.95f, out.surface.roughness + out.edge_wear_mask * 0.10f);
    }

    // 2b. Iron staining seeps out of joints and fades within a few centimetres
    if (site.joint_rust > 0.0f) {
        const float reach = 0.05f + 0.07f * n_bio;
        out.rust_mask = clamp01(site.joint_rust) * (1.0f - smoothstep(0.0f, reach, site.joint_distance_m));
        out.surface.base_color = lerp3(out.surface.base_color, out.surface.base_color * Vec3{0.95f, 0.55f, 0.30f} + Vec3{0.05f, 0.015f, 0.0f}, out.rust_mask * 0.75f);
        out.surface.roughness = std::min(0.95f, out.surface.roughness + 0.20f * out.rust_mask);
    }

    // 2c. Dark run-off streaks: long vertically, narrow sideways, only where water runs down a face
    if (site.rain_streaks > 0.0f) {
        const float wide = fbm_3d(world_pos_m * Vec3{2.4f, 0.16f, 2.4f}, 4, seed ^ 0x57EAU);
        const float patch = fbm_3d(world_pos_m * 0.35f, 2, seed ^ 0x57EBU);
        const float steep = 1.0f - smoothstep(0.35f, 0.80f, std::abs(base.normal.y));
        out.streak_mask = clamp01(site.rain_streaks) * steep * smoothstep(0.05f, 0.40f, wide) * smoothstep(-0.30f, 0.20f, patch);
        out.surface.base_color = lerp3(out.surface.base_color, out.surface.base_color * 0.30f + Vec3{0.012f, 0.011f, 0.010f}, out.streak_mask * 0.80f);
    }

    // 3. Lichen patches (tolerates steeper slopes than moss)
    if (cfg.lichen_amount > 0.0f) {
        out.lichen_mask = smoothstep(0.58f - 0.25f * cfg.lichen_amount, 0.78f, n_bio) * smoothstep(0.15f, 0.60f, up);
        out.surface.base_color = lerp3(out.surface.base_color, {0.42f, 0.46f, 0.30f}, out.lichen_mask * 0.75f);
        out.surface.roughness = std::min(0.95f, out.surface.roughness + out.lichen_mask * 0.25f);
        out.surface.glint_density *= (1.0f - out.lichen_mask);
    }

    // 4. Moss on upward-facing humid ledges
    if (cfg.moss_amount > 0.0f) {
        out.moss_mask = smoothstep(0.55f, 0.85f, up) * smoothstep(0.48f - 0.25f * cfg.moss_amount, 0.72f, n_bio);
        out.moss_mask *= clamp01(2.0f * site.dampness * (1.0f - 0.8f * clamp01(site.sun)));
        out.surface.base_color = lerp3(out.surface.base_color, {0.14f, 0.24f, 0.09f}, out.moss_mask * 0.90f);
        out.surface.roughness = std::min(0.96f, out.surface.roughness + out.moss_mask * 0.35f);
        out.surface.glint_density *= (1.0f - out.moss_mask);
        out.surface.thin_film_weight *= (1.0f - out.moss_mask);
    }

    // 5. Snow accumulation on upward ledges
    if (cfg.snow_amount > 0.0f) {
        out.snow_mask = smoothstep(0.68f - 0.20f * cfg.snow_amount, 0.92f, up) * clamp01(cfg.snow_amount * 1.2f);
        out.surface.base_color = lerp3(out.surface.base_color, {0.90f, 0.92f, 0.96f}, out.snow_mask);
        out.surface.roughness = out.surface.roughness * (1.0f - out.snow_mask) + 0.55f * out.snow_mask;
        out.surface.thin_film_weight *= (1.0f - out.snow_mask);
    }

    // 6. Wetness darkening & roughness compression (matches DVE MaterialLayerSemantic::Wetness)
    if (cfg.wetness > 0.0f) {
        const float w = clamp01(cfg.wetness);
        out.surface.base_color = out.surface.base_color * (1.0f - 0.42f * w);
        out.surface.roughness = std::max(0.08f, out.surface.roughness * (1.0f - 0.65f * w));
    }

    return out;
}

// Returns an anisotropic damage multiplier [0.4, 2.2] for DVE voxel destruction:
// Propagation parallel to cleavage plane (perp to cleavage_normal) splits far more easily
// in fissile shale / slate / schist than cutting perpendicular to bedding.
[[nodiscard]] inline float compute_cleavage_fracture_bias(
    Vec3 propagation_dir,
    Vec3 cleavage_normal,
    float cleavage_anisotropy_strength = 0.85f) noexcept {
    const float align_normal = std::abs(dot3(normalize3(propagation_dir), normalize3(cleavage_normal)));
    // align_normal == 0 => splitting ALONG bedding/foliation plane (weakest, highest propagation)
    // align_normal == 1 => breaking ACROSS bedding plane (strongest, lowest propagation)
    const float parallel = 1.0f - align_normal;
    return 1.0f + clamp01(cleavage_anisotropy_strength) * (1.15f * parallel - 0.55f * align_normal);
}

} // namespace dve::geo
