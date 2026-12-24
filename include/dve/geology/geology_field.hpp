#pragma once
// ============================================================================
// DVE-ProceduralGeology — Volumetric 3D Geological Formation Engine (MIT)
// Clean-room C++23 implementation of:
//   - Chronological 3D scalar stratigraphy (folding, faulting, unconformities)
//   - Paris et al. (2019/2020) implicit volumetric fracture blocks (tabular,
//     prismatic, polyhedral, sheared bedrock cliffs/overhangs)
//   - Columnar basalt cooling joints + transverse cross-joints + vesicles
//   - Intrusive dikes, contact aureoles, hydrothermal veins (F2 - F1), & karst
// Designed to populate DVE brickmaps and survive arbitrary voxel carving.
// ============================================================================

#include "geology_math.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace dve::geo {

enum class LithologyKind : std::uint16_t {
    FissileShale = 0,
    Slate,
    Phyllite,
    MicaSchist,
    Granite,
    Pegmatite,
    LabradoriteAnorthosite,
    ColumnarBasalt,
    VesicularBasalt,
    RedSandstone,
    KarstLimestone,
    Dolomite,
    Gneiss,
    Quartzite,
    VeinQuartz,
    PyriteOre,
};

enum class FractureStyle : std::uint8_t {
    Tabular,     // horizontal sedimentary cliff ledges (sandstone/shale/limestone)
    Prismatic,   // vertical columnar / jointed cliffs (basalt/rhyolite)
    Polyhedral,  // angular 3D exfoliation blocks (granite tors)
    Sheared,     // inclined metamorphic foliation crags (slate/schist/gneiss)
};

struct FaultPlane {
    Vec3  origin{0.0f, 0.0f, 0.0f};
    Vec3  normal{0.866f, 0.5f, 0.0f};    // unit fault-plane normal
    Vec3  slip_vector{0.0f, 4.5f, 0.0f}; // hanging-wall displacement (m); only its direction within the plane is used
    float damage_half_width_m{0.35f};    // cataclasite / breccia zone half-width
};

struct FoldLayer {
    Vec3  axis_dir{0.0f, 0.0f, 1.0f};    // fold hinge direction
    float wavelength_m{48.0f};
    float amplitude_m{6.5f};
    float phase_rad{0.0f};
};

struct IntrusiveDike {
    Vec3  origin{12.0f, 0.0f, 0.0f};
    Vec3  normal{0.96f, -0.28f, 0.0f};
    float half_thickness_m{1.1f};
    float aureole_width_m{0.6f};         // baked metamorphic contact zone
    LithologyKind fill{LithologyKind::ColumnarBasalt};
};

struct Unconformity {
    bool  enabled{false};
    float elevation_m{18.0f};            // truncates folded older sequence below this plane
    float warp_amplitude_m{1.8f};
    LithologyKind overlying_lithology{LithologyKind::RedSandstone};
};

// Deep igneous / high-grade rock that the layered sequence was laid down on.
struct BasementRock {
    bool          enabled{true};
    float         top_elevation_m{-14.0f}; // before folding
    float         relief_m{4.0f};          // buried hills on the old erosion surface
    LithologyKind lithology{LithologyKind::Granite};
};

// Body of magma that pushed up into the layers and froze (ellipsoid with an uneven edge).
struct PlutonBody {
    Vec3          center{0.0f, -12.0f, 0.0f};
    Vec3          radii_m{14.0f, 16.0f, 12.0f};
    float         aureole_width_m{2.5f};
    LithologyKind lithology{LithologyKind::Granite};
};

struct GeologyWorldConfig {
    std::uint32_t seed{1337U};
    float strata_thickness_m{3.5f};      // average; see strata_variation
    float strata_variation{0.8f};        // 0 = every layer equal, 0.8 = roughly 0.2x to 1.8x the average
    float vein_frequency_inv_m{0.35f};
    float vein_threshold{0.045f};
    float basalt_column_diameter_m{0.65f};
    float karst_intensity{0.0f};         // > 0 carves volumetric dissolution tubes in limestone
    bool  enable_hydrothermal_veins{true};
    std::vector<FaultPlane>    faults{};
    std::vector<FoldLayer>     folds{};
    std::vector<IntrusiveDike> dikes{};
    std::vector<PlutonBody>    plutons{};
    Unconformity               unconformity{};
    BasementRock               basement{};
    std::array<LithologyKind, 8> sequence{
        // Layers are sediments; igneous rock belongs in basement, plutons or dikes
        LithologyKind::RedSandstone,
        LithologyKind::FissileShale,
        LithologyKind::KarstLimestone,
        LithologyKind::FissileShale,
        LithologyKind::Dolomite,
        LithologyKind::KarstLimestone,
        LithologyKind::RedSandstone,
        LithologyKind::FissileShale,
    };
};

struct GeologySample {
    LithologyKind lithology{LithologyKind::FissileShale};
    std::uint8_t  mineral_phase{0U};       // 0=matrix, 1=quartz, 2=feldspar, 3=mica, 4=sulfide
    Vec3          cleavage_normal{0.0f, 1.0f, 0.0f};
    Vec3          crystal_axis{0.0f, 1.0f, 0.0f};
    float         bedding_coord{0.0f};     // continuous warped depositional age (m)
    float         vein_mask{0.0f};         // [0, 1] hydrothermal vein infill
    float         fault_damage{0.0f};      // [0, 1] cataclasite zone along fault planes
    float         contact_bake{0.0f};      // [0, 1] baked hornfels aureole beside dikes
    float         column_joint_mask{0.0f}; // [0, 1] hexagonal / transverse cooling joint crack
    float         karst_void{0.0f};        // [0, 1] > 0.5 indicates dissolved cave air
    float         tensile_mpa{12.0f};      // rock strength feeding DVE damage.hpp
};

[[nodiscard]] inline float default_tensile_mpa(LithologyKind k) noexcept {
    switch (k) {
        case LithologyKind::FissileShale:           return 3.5f;
        case LithologyKind::RedSandstone:           return 6.5f;
        case LithologyKind::KarstLimestone:         return 8.0f;
        case LithologyKind::Slate:                  return 9.5f;
        case LithologyKind::Phyllite:               return 8.5f;
        case LithologyKind::MicaSchist:             return 7.5f;
        case LithologyKind::Dolomite:               return 11.0f;
        case LithologyKind::VesicularBasalt:        return 10.0f;
        case LithologyKind::ColumnarBasalt:         return 16.0f;
        case LithologyKind::Granite:                return 15.0f;
        case LithologyKind::Pegmatite:              return 13.0f;
        case LithologyKind::LabradoriteAnorthosite: return 14.5f;
        case LithologyKind::Gneiss:                 return 16.5f;
        case LithologyKind::Quartzite:              return 22.0f;
        case LithologyKind::VeinQuartz:             return 19.0f;
        case LithologyKind::PyriteOre:              return 12.0f;
    }
    return 10.0f;
}

// Movement along a fault can only slide the rock, never open or overlap it, so any part of the
// requested slip that points across the plane is turned into slip within it (same distance).
[[nodiscard]] inline Vec3 fault_slip_in_plane(const FaultPlane& f) noexcept {
    const Vec3 n = normalize3(f.normal);
    const Vec3 in_plane = f.slip_vector - n * dot3(f.slip_vector, n);
    const float len = length3(in_plane);
    return (len > 1.0e-5f) ? in_plane * (length3(f.slip_vector) / len) : Vec3{};
}

// Evaluates volumetric 3D geology at any world-space point (m).
// Inverse tectonic operators run newest -> oldest so carving a voxel reveals
// continuous interior folds, fault offsets, intrusive dikes, and veins.
[[nodiscard]] inline GeologySample sample_geology_field(Vec3 world_pos, const GeologyWorldConfig& cfg) noexcept {
    GeologySample out{};

    // 1. Check intrusive dikes first (youngest cross-cutting magmatic bodies)
    bool in_dike = false;
    LithologyKind dike_lith = LithologyKind::ColumnarBasalt;
    Vec3 dike_normal{1.0f, 0.0f, 0.0f};
    for (std::size_t i = 0; i < cfg.dikes.size(); ++i) {
        const auto& d = cfg.dikes[i];
        const Vec3 n = normalize3(d.normal);
        const float warp = 0.45f * fbm_3d(world_pos * 0.12f, 3, cfg.seed + 31U * static_cast<std::uint32_t>(i));
        const float dist = std::abs(dot3(world_pos - d.origin, n) + warp);
        if (dist <= d.half_thickness_m) {
            in_dike = true;
            dike_lith = d.fill;
            dike_normal = n;
            break;
        }
        if (dist <= d.half_thickness_m + d.aureole_width_m) {
            const float t = 1.0f - (dist - d.half_thickness_m) / std::max(d.aureole_width_m, 1.0e-4f);
            out.contact_bake = std::max(out.contact_bake, t * t);
        }
    }

    // 2. Check angular unconformity (younger flat cover truncating deformed basement)
    bool above_unconformity = false;
    if (cfg.unconformity.enabled) {
        const float u_surf = cfg.unconformity.elevation_m +
                             cfg.unconformity.warp_amplitude_m * fbm_3d({world_pos.x * 0.03f, 0.0f, world_pos.z * 0.03f}, 3, cfg.seed ^ 0x71A3U);
        if (world_pos.y > u_surf) {
            above_unconformity = true;
        }
    }

    // 3. Inverse tectonic faulting & folding -> warped depositional coordinates
    Vec3 p = world_pos;
    bool in_basement = false;
    bool in_pluton = false;
    LithologyKind pluton_lith = LithologyKind::Granite;
    if (!above_unconformity) {
        for (const auto& f : cfg.faults) {
            const Vec3 fn = normalize3(f.normal);
            const float sd = dot3(p - f.origin, fn);
            const float ad = std::abs(sd);
            if (ad < f.damage_half_width_m) {
                out.fault_damage = std::max(out.fault_damage, 1.0f - ad / std::max(f.damage_half_width_m, 1.0e-4f));
            }
            if (sd >= 0.0f) {
                p = p - fault_slip_in_plane(f);
            }
        }
        for (std::size_t i = 0; i < cfg.plutons.size() && !in_pluton; ++i) {
            const auto& b = cfg.plutons[i];
            const Vec3 q = p - b.center;
            const Vec3 e{q.x / std::max(b.radii_m.x, 0.1f), q.y / std::max(b.radii_m.y, 0.1f), q.z / std::max(b.radii_m.z, 0.1f)};
            const float r_min = std::max(std::min({b.radii_m.x, b.radii_m.y, b.radii_m.z}), 0.1f);
            const float edge = (length3(e) - 1.0f + 0.18f * fbm_3d(p * (1.6f / r_min), 3, cfg.seed + 401U * static_cast<std::uint32_t>(i))) * r_min;
            if (edge <= 0.0f) {
                in_pluton = true;
                pluton_lith = b.lithology;
            } else if (edge < b.aureole_width_m) {
                const float t = 1.0f - edge / b.aureole_width_m;
                out.contact_bake = std::max(out.contact_bake, t * t);
            }
        }
        for (const auto& fold : cfg.folds) {
            const Vec3 ax = normalize3(fold.axis_dir);
            const Vec3 perp = normalize3(cross3(ax, {0.0f, 1.0f, 0.0f}));
            const float coord = dot3(p, perp);
            const float k = (2.0f * std::numbers::pi_v<float>) / std::max(fold.wavelength_m, 1.0f);
            p.y -= fold.amplitude_m * std::sin(coord * k + fold.phase_rad);
        }
        if (cfg.basement.enabled) {
            const float top = cfg.basement.top_elevation_m + cfg.basement.relief_m * fbm_3d({p.x * 0.04f, 0.0f, p.z * 0.04f}, 3, cfg.seed ^ 0xBA5EU);
            in_basement = p.y < top;
        }
    }

    // Small-scale stratigraphic undulation
    const float micro_warp = 0.65f * fbm_3d(p * 0.08f, 3, cfg.seed ^ 0x4411U);
    out.bedding_coord = p.y + micro_warp;

    // 4. Assign lithology
    if (in_dike) {
        out.lithology = dike_lith;
        out.cleavage_normal = dike_normal;
    } else if (above_unconformity) {
        out.lithology = cfg.unconformity.overlying_lithology;
        out.cleavage_normal = {0.0f, 1.0f, 0.0f};
    } else if (in_pluton) {
        out.lithology = pluton_lith;
        out.contact_bake = 0.0f;
    } else if (in_basement) {
        out.lithology = cfg.basement.lithology;
    } else {
        // Layers of uneven thickness: each boundary is shifted by its own random amount
        const float unit = std::max(cfg.strata_thickness_m, 0.25f);
        const float vary = std::clamp(cfg.strata_variation, 0.0f, 0.95f);
        const float level = out.bedding_coord / unit;
        const auto boundary = [&](std::int64_t k) noexcept {
            return static_cast<float>(k) + vary * (u32_to_unit(hash3i(static_cast<std::int32_t>(k), 0, 0, cfg.seed ^ 0x57A7U)) - 0.5f);
        };
        auto bed_idx = static_cast<std::int64_t>(std::floor(level));
        if (level < boundary(bed_idx)) --bed_idx;
        else if (level >= boundary(bed_idx + 1)) ++bed_idx;
        const std::size_t seq_i = static_cast<std::size_t>(((bed_idx % 8) + 8) % 8);
        out.lithology = cfg.sequence[seq_i];
        // Analytic local fold slope tilts the cleavage normal continuously with the beds
        Vec3 cn{0.0f, 1.0f, 0.0f};
        for (const auto& fold : cfg.folds) {
            const Vec3 ax = normalize3(fold.axis_dir);
            const Vec3 perp = normalize3(cross3(ax, {0.0f, 1.0f, 0.0f}));
            const float k = (2.0f * std::numbers::pi_v<float>) / std::max(fold.wavelength_m, 1.0f);
            const float slope = fold.amplitude_m * k * std::cos(dot3(p, perp) * k + fold.phase_rad);
            cn = cn - perp * slope;
        }
        out.cleavage_normal = normalize3(cn);
    }

    // 5. Columnar basalt joints (hexagonal Voronoi prisms + transverse cross-joints)
    if (out.lithology == LithologyKind::ColumnarBasalt) {
        const float inv_d = 1.0f / std::max(cfg.basalt_column_diameter_m, 0.1f);
        // Columns grow away from the cooling surface: across a dike, upright in a lava flow
        const Vec3 axis = in_dike ? dike_normal : Vec3{0.0f, 1.0f, 0.0f};
        Vec3 side_u{}, side_v{};
        build_tangent_basis(axis, {1.0f, 0.0f, 0.0f}, side_u, side_v);
        const float along = dot3(world_pos, axis);
        const auto hex = voronoi_columns_2d({dot3(world_pos, side_u) * inv_d, dot3(world_pos, side_v) * inv_d},
                                            kBasaltColumnJitter, cfg.seed ^ 0xBA5A17U);
        const float edge_dist = 2.0f * hex.edge_distance;
        const float prism_crack = 1.0f - smoothstep(0.02f, 0.09f, edge_dist);
        // Transverse cross-jointing offset slightly per column ID
        const float col_phase = u32_to_unit(hex.cell_id) * 0.45f;
        const float cross_y = std::abs(std::fmod(std::abs(along + col_phase), 0.85f) - 0.425f);
        const float cross_crack = 1.0f - smoothstep(0.01f, 0.035f, cross_y);
        out.column_joint_mask = std::max(prism_crack, 0.8f * cross_crack);
        out.crystal_axis = hash_unit_dir(hex.cell_id);
    } else {
        const auto vc = voronoi_3d(world_pos * 18.0f, 0.85f, cfg.seed ^ 0xC1275AU);
        out.crystal_axis = vc.cell_axis;
        // Phase assignment for multi-mineral crystalline rocks (granite / pegmatite)
        const float h = u32_to_unit(vc.cell_id);
        if (out.lithology == LithologyKind::Granite || out.lithology == LithologyKind::Pegmatite) {
            out.mineral_phase = (h < 0.35f) ? 1U : (h < 0.75f) ? 2U : (h < 0.90f) ? 0U : 3U;
        } else if (out.lithology == LithologyKind::MicaSchist) {
            out.mineral_phase = (h < 0.65f) ? 3U : 1U;
        }
    }

    // 6. Hydrothermal mineral veins (Worley F2 - F1 ridge network)
    if (cfg.enable_hydrothermal_veins && !in_dike) {
        const Vec3 vp = world_pos * cfg.vein_frequency_inv_m + Vec3{
            fbm_3d(world_pos * 0.5f, 2, cfg.seed + 7U),
            fbm_3d(world_pos * 0.5f, 2, cfg.seed + 13U),
            fbm_3d(world_pos * 0.5f, 2, cfg.seed + 19U),
        } * 0.35f;
        const auto vv = voronoi_3d(vp, 0.9f, cfg.seed ^ 0x9E12U);
        const float ridge = vv.f2 - vv.f1;
        out.vein_mask = 1.0f - smoothstep(cfg.vein_threshold * 0.35f, cfg.vein_threshold, ridge);
        if (out.vein_mask > 0.75f) {
            const float ore_hash = u32_to_unit(vv.cell_id ^ 0xBEEFU);
            out.mineral_phase = (ore_hash > 0.82f) ? 4U : 1U; // pyrite pockets inside quartz vein
        }
    }

    // 7. Karst dissolution caves in soluble carbonate rocks
    if (cfg.karst_intensity > 0.0f &&
        (out.lithology == LithologyKind::KarstLimestone || out.lithology == LithologyKind::Dolomite)) {
        const float n1 = fbm_3d(world_pos * 0.14f, 3, cfg.seed ^ 0xCA0E1U);
        const float n2 = fbm_3d((world_pos + Vec3{37.0f, 11.0f, 53.0f}) * 0.14f, 3, cfg.seed ^ 0xCA0E2U);
        const float tube = 1.0f - std::hypot(n1, n2);
        out.karst_void = clamp01((tube - (0.72f - 0.25f * cfg.karst_intensity)) * 4.5f);
    }

    out.tensile_mpa = default_tensile_mpa(out.lithology) * (1.0f - 0.55f * out.fault_damage);
    return out;
}

// ----------------------------------------------------------------------------
// Paris, Galin, Peytavie & Dischler (2020) — Implicit Volumetric Fracture Blocks
// Generates cliff/crag block SDF & local fracture normal without UV shells.
// ----------------------------------------------------------------------------
struct ImplicitFractureSample {
    float         sdf_m{0.0f};      // < 0 inside bedrock block, > 0 in open fracture/air
    float         crack_mask{0.0f}; // [0, 1] fracture crevice intensity
    std::uint32_t block_id{0U};
    Vec3          block_normal{0.0f, 1.0f, 0.0f};
};

[[nodiscard]] inline ImplicitFractureSample evaluate_implicit_fracture_block(
    Vec3 world_pos,
    FractureStyle style,
    float block_scale_m = 2.5f,
    std::uint32_t seed = 42U,
    float joint_half_width_m = 0.015f) noexcept {
    ImplicitFractureSample r{};
    const float inv_s = 1.0f / std::max(block_scale_m, 0.25f);
    Vec3 q = world_pos * inv_s;
    // Rows of the world -> cell-space matrix, used to turn cell distances back into metres
    std::array<Vec3, 3> m{Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f}, Vec3{0.0f, 0.0f, 1.0f}};

    switch (style) {
        case FractureStyle::Tabular:
            // Stretched horizontally, tightly laminated vertically
            m = {Vec3{0.45f, 0.0f, 0.0f}, Vec3{0.0f, 2.2f, 0.0f}, Vec3{0.0f, 0.0f, 0.45f}};
            break;
        case FractureStyle::Prismatic:
            // Tall vertical fractured columns
            m = {Vec3{1.8f, 0.0f, 0.0f}, Vec3{0.0f, 0.35f, 0.0f}, Vec3{0.0f, 0.0f, 1.8f}};
            break;
        case FractureStyle::Polyhedral:
            // Isotropic 3D granite tor fracture polyhedra
            break;
        case FractureStyle::Sheared:
            // 35-degree inclined metamorphic shear planes
            m = {Vec3{1.1f, 0.7f, 0.0f}, Vec3{-0.5f, 1.6f, 0.0f}, Vec3{0.0f, 0.0f, 0.8f}};
            break;
    }

    q = {dot3(m[0], q), dot3(m[1], q), dot3(m[2], q)};
    const auto v = voronoi_3d(q, (style == FractureStyle::Tabular) ? 0.55f : 0.85f, seed);
    r.block_id = v.cell_id;
    // World-space direction and distance to the nearest joint face
    const Vec3 grad = (m[0] * v.edge_normal.x + m[1] * v.edge_normal.y + m[2] * v.edge_normal.z) * inv_s;
    const float grad_len = std::max(length3(grad), 1.0e-6f);
    const float dist_m = v.edge_distance / grad_len;
    r.block_normal = grad * (1.0f / grad_len);
    // Every block is bounded by an open joint; the width varies a little from block to block
    const float half_width = joint_half_width_m * (0.6f + 0.8f * u32_to_unit(v.cell_id));
    r.sdf_m = half_width - dist_m;
    r.crack_mask = 1.0f - smoothstep(half_width, half_width * 3.0f + 0.01f, dist_m);
    return r;
}

} // namespace dve::geo
