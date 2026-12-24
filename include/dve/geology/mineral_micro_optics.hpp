#pragma once
// ============================================================================
// DVE-ProceduralGeology — Physically Grounded Mineral Micro-Optics (MIT)
// Implements:
//   - Belcour & Barla (2017) spectrally antialiased Airy thin-film Fresnel
//     (labradorite schiller, muscovite cleavage interference, bornite)
//   - Deliot & Belcour (2023) real-time binomial glint NDF for discrete
//     muscovite/biotite mica flakes and quartz facets (converges to smooth GGX)
//   - Anisotropic GGX microfacet sheen for fissile shale, slate & phyllite
//   - 3D solid mineral pattern evaluators extending DVE's SurfacePattern
// Zero external dependencies (pure C++23).
// ============================================================================

#include "geology_field.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace dve::geo {

enum class MineralSurfacePattern : std::uint8_t {
    FissileShale,
    MicaSchist,
    GraniteVoronoi,
    LabradoriteTwin,
    ColumnarBasalt,
    HydrothermalVein,
    CalciteCleavage,
    PyriteCubic,
};

struct MineralSurfaceEval {
    Vec3  base_color{0.35f, 0.36f, 0.38f};
    Vec3  normal{0.0f, 1.0f, 0.0f};
    Vec3  tangent{1.0f, 0.0f, 0.0f};
    float roughness{0.60f};
    float metallic{0.0f};           // strictly 0.0 for silicate/carbonate rocks; >0 only for sulfides/ores
    float anisotropy{0.0f};         // [-1, 1] GGX tangent stretch
    float glint_density{0.0f};      // 0 = off; > 0 activates Deliot-Belcour binomial glint NDF
    float glint_roughness{0.08f};   // micro-flake specular cone
    float thin_film_nm{0.0f};       // 0 = off; 280..650 nm Belcour-Barla Airy film thickness
    float thin_film_ior{1.45f};
    float thin_film_weight{0.0f};   // crystal-angle gated schiller weight [0, 1]
    float sss_distance_m{0.0f};     // maps to DVE SubsurfaceScatterDistanceMeters
    float micro_ao{1.0f};           // lamina step / cleavage crevice darkening [0, 1]
    float height{0.5f};             // [0, 1] procedural height for dve/voxel_displacement.hpp
};

// ----------------------------------------------------------------------------
// 1. Belcour & Barla (2017) — Spectrally Antialiased Airy Thin-Film Fresnel
//    Exact closed-form XYZ-Gaussian evaluation (matches glTF KHR_materials_iridescence).
// ----------------------------------------------------------------------------
[[nodiscard]] inline Vec3 eval_airy_sensitivity(float opd_nm, Vec3 phase_shift_rad) noexcept {
    // CIE XYZ Gaussian fit from Belcour & Barla (2017) Supplemental Material
    constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;
    const float opd_um = opd_nm * 1.0e-3f;
    // Center frequencies (1/um) and bandwidths (1/um)
    const Vec3 mu{1.67f, 1.85f, 2.24f};
    const Vec3 var{0.055f, 0.048f, 0.042f};
    const Vec3 atten{
        std::exp(-2.0f * std::numbers::pi_v<float> * std::numbers::pi_v<float> * var.x * opd_um * opd_um),
        std::exp(-2.0f * std::numbers::pi_v<float> * std::numbers::pi_v<float> * var.y * opd_um * opd_um),
        std::exp(-2.0f * std::numbers::pi_v<float> * std::numbers::pi_v<float> * var.z * opd_um * opd_um),
    };
    const Vec3 xyz{
        atten.x * std::cos(kTwoPi * mu.x * opd_um + phase_shift_rad.x),
        atten.y * std::cos(kTwoPi * mu.y * opd_um + phase_shift_rad.y),
        atten.z * std::cos(kTwoPi * mu.z * opd_um + phase_shift_rad.z),
    };
    // Linear XYZ -> sRGB matrix (D65)
    return {
         3.2404542f * xyz.x - 1.5371385f * xyz.y - 0.4985314f * xyz.z,
        -0.9692660f * xyz.x + 1.8760108f * xyz.y + 0.0415560f * xyz.z,
         0.0556434f * xyz.x - 0.2040259f * xyz.y + 1.0572252f * xyz.z,
    };
}

[[nodiscard]] inline Vec3 eval_airy_thin_film_fresnel(
    float cos_theta1,
    float film_thickness_nm,
    float film_ior,
    Vec3 base_f0,
    float outside_ior = 1.0f) noexcept {
    const float c1 = clamp01(cos_theta1);
    const float eta_rel = outside_ior / std::max(film_ior, 1.01f);
    const float sin2_t2 = eta_rel * eta_rel * (1.0f - c1 * c1);
    const float c2 = std::sqrt(std::max(0.0f, 1.0f - sin2_t2));

    // Air -> film dielectric Fresnel (Schlick)
    const float f0_12_s = ((outside_ior - film_ior) / (outside_ior + film_ior));
    const float f0_12 = f0_12_s * f0_12_s;
    const float m1 = 1.0f - c1;
    const float R12 = f0_12 + (1.0f - f0_12) * (m1 * m1 * m1 * m1 * m1);
    const float T121 = 1.0f - R12;

    // Film -> base Fresnel
    const float m2 = 1.0f - c2;
    const float m2_5 = m2 * m2 * m2 * m2 * m2;
    const Vec3 R23{
        base_f0.x + (1.0f - base_f0.x) * m2_5,
        base_f0.y + (1.0f - base_f0.y) * m2_5,
        base_f0.z + (1.0f - base_f0.z) * m2_5,
    };

    // Optical path difference D = 2 * n_film * d * cos(theta2)
    const float opd_nm = 2.0f * film_ior * std::max(0.0f, film_thickness_nm) * c2;
    const float phi12 = (film_ior > outside_ior) ? std::numbers::pi_v<float> : 0.0f;
    const Vec3 phi23{
        (base_f0.x > f0_12) ? std::numbers::pi_v<float> : 0.0f,
        (base_f0.y > f0_12) ? std::numbers::pi_v<float> : 0.0f,
        (base_f0.z > f0_12) ? std::numbers::pi_v<float> : 0.0f,
    };
    const Vec3 phi = Vec3{phi12, phi12, phi12} + phi23;

    // Zero-order DC reflectance + 2-order Airy summation
    Vec3 I{};
    auto comp_dc = [&](float r23) noexcept {
        const float denom = std::max(1.0e-5f, 1.0f - R12 * r23);
        return R12 + (T121 * T121 * r23) / denom;
    };
    I = {comp_dc(R23.x), comp_dc(R23.y), comp_dc(R23.z)};

    const Vec3 sqrt_r12_r23{
        std::sqrt(std::max(0.0f, R12 * R23.x)),
        std::sqrt(std::max(0.0f, R12 * R23.y)),
        std::sqrt(std::max(0.0f, R12 * R23.z)),
    };
    const Vec3 r_amp = sqrt_r12_r23 * (T121 * T121);
    const Vec3 s1 = eval_airy_sensitivity(opd_nm, phi);
    const Vec3 s2 = eval_airy_sensitivity(2.0f * opd_nm, phi * 2.0f);
    I = I + 2.0f * (r_amp * s1 + (r_amp * sqrt_r12_r23) * s2);

    return {clamp01(I.x), clamp01(I.y), clamp01(I.z)};
}

// ----------------------------------------------------------------------------
// 2. Anisotropic GGX & Deliot-Belcour (2023) Binomial Glint NDF
// ----------------------------------------------------------------------------
[[nodiscard]] inline float distribution_ggx_aniso(
    float NdotH, float TdotH, float BdotH, float alpha_t, float alpha_b) noexcept {
    const float at = std::max(alpha_t, 1.0e-3f);
    const float ab = std::max(alpha_b, 1.0e-3f);
    const float a2 = at * ab;
    const float t_term = (TdotH * TdotH) / (at * at);
    const float b_term = (BdotH * BdotH) / (ab * ab);
    const float d = t_term + b_term + NdotH * NdotH;
    return 1.0f / std::max(std::numbers::pi_v<float> * a2 * d * d, 1.0e-9f);
}

[[nodiscard]] inline float distribution_ggx_iso(float NdotH, float roughness) noexcept {
    const float a = std::max(roughness * roughness, 1.0e-4f);
    const float a2 = a * a;
    const float d = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    return a2 / std::max(std::numbers::pi_v<float> * d * d, 1.0e-9f);
}

// Real-time discrete microfacet glint NDF (Deliot & Belcour 2023).
// Evaluates a stochastic binomial sample of flake counts inside the pixel footprint
// normalized by expected count, so E[D_glint] = D_smooth and lim_{N->inf} D_glint = D_smooth.
[[nodiscard]] inline float eval_binomial_glint_ndf(
    Vec3 H_local,
    float footprint_area_m2,
    float flake_density_per_m2,
    float macro_roughness,
    std::uint32_t spatial_cell_seed) noexcept {
    const float ndh = clamp01(H_local.y);
    if (ndh <= 1.0e-5f) return 0.0f;
    const float d_smooth = distribution_ggx_iso(ndh, macro_roughness);
    const float expected_n = std::max(1.0f, footprint_area_m2 * std::max(flake_density_per_m2, 1.0f));

    // When expected microfacets per pixel is huge (far LOD), converge seamlessly to smooth GGX
    if (expected_n >= 2.0e5f) return d_smooth;

    // Quantize half-vector slope into angular micro-bins for stable view-dependent flashing
    const float inv_h = 1.0f / std::max(H_local.y, 0.08f);
    const float sx = H_local.x * inv_h;
    const float sz = H_local.z * inv_h;
    const float bin_size = std::clamp(macro_roughness * 0.18f, 0.015f, 0.12f);
    const auto bx = static_cast<std::int32_t>(std::floor(sx / bin_size));
    const auto bz = static_cast<std::int32_t>(std::floor(sz / bin_size));

    const float p_hit = std::clamp(d_smooth * bin_size * bin_size, 0.0f, 1.0f);
    const float mean = expected_n * p_hit;
    if (mean <= 1.0e-7f) return 0.0f;

    const std::uint32_t h1 = hash3i(bx, bz, static_cast<std::int32_t>(spatial_cell_seed), 0x61C88647U);
    const std::uint32_t h2 = pcg_u32(h1 ^ 0x9E3779B9U);
    const float u1 = std::clamp(u32_to_unit(h1), 1.0e-6f, 1.0f - 1.0e-6f);

    float sampled_count = 0.0f;
    if (mean < 12.0f) {
        // Exact discrete Poisson inverse-CDF avoids left-tail clamping bias (preserves E[D_glint] == d_smooth)
        float p = std::exp(-mean);
        float cdf = p;
        int k = 0;
        while (u1 > cdf && k < 48) {
            ++k;
            p *= mean / static_cast<float>(k);
            cdf += p;
        }
        sampled_count = static_cast<float>(k);
    } else {
        // High-count regime (mean >= 12): Gaussian approximation to Binomial(N, p_hit) has <0.03% negative tail
        const float std_dev = std::sqrt(std::max(0.0f, mean * (1.0f - p_hit)));
        const float u2 = u32_to_unit(h2);
        const float z_norm = std::sqrt(-2.0f * std::log(u1)) * std::cos(2.0f * std::numbers::pi_v<float> * u2);
        sampled_count = std::max(0.0f, mean + std_dev * z_norm);
    }

    const float ratio = sampled_count / mean;
    return d_smooth * ratio;
}

// ----------------------------------------------------------------------------
// 3. 3D Solid Mineral Evaluators (drop-in companion to dve::SurfacePattern)
// ----------------------------------------------------------------------------
[[nodiscard]] inline MineralSurfaceEval eval_mineral_surface(
    MineralSurfacePattern pattern,
    Vec3 world_pos_m,
    Vec3 macro_normal,
    const GeologySample& geo,
    std::uint32_t seed = 1U) noexcept {
    MineralSurfaceEval m{};
    m.normal = normalize3(macro_normal);
    Vec3 bitangent{};
    build_tangent_basis(m.normal, cross3(geo.cleavage_normal, {0.0f, 0.0f, 1.0f}), m.tangent, bitangent);

    switch (pattern) {
        case MineralSurfacePattern::FissileShale: {
            // 2.5 mm fissile laminae with crisp quantized sawtooth steps + dark organic crevices
            const float lamina_coord = (geo.bedding_coord + 0.008f * fbm_3d(world_pos_m * 14.0f, 3, seed)) / 0.0025f;
            const float frac = lamina_coord - std::floor(lamina_coord);
            const float step_edge = smoothstep(0.0f, 0.14f, frac) * (1.0f - smoothstep(0.86f, 1.0f, frac));
            const float bed_var = u32_to_unit(pcg_u32(static_cast<std::uint32_t>(std::floor(lamina_coord)) ^ seed));
            m.base_color = lerp3({0.14f, 0.16f, 0.19f}, {0.26f, 0.28f, 0.31f}, bed_var * 0.7f + 0.3f * step_edge);
            m.roughness = 0.44f + 0.24f * (1.0f - step_edge);
            m.metallic = 0.0f;
            m.anisotropy = 0.55f; // silky directional sheen along bedding cleavage
            m.micro_ao = 0.42f + 0.58f * step_edge;
            m.height = frac;
            // Sharpen normal toward cleavage step on lamina edges
            const Vec3 step_pert = geo.cleavage_normal * ((frac - 0.5f) * 0.45f);
            m.normal = normalize3(m.normal + step_pert);
            break;
        }
        case MineralSurfacePattern::MicaSchist: {
            // Stacked muscovite/biotite platelets aligned within +-12 deg of foliation normal
            const auto flakes = voronoi_3d(world_pos_m * 140.0f, 0.90f, seed ^ 0xA1CAU);
            const float flake_h = u32_to_unit(flakes.cell_id);
            const bool is_muscovite = (flake_h > 0.35f);
            m.base_color = is_muscovite ? lerp3({0.58f, 0.54f, 0.46f}, {0.76f, 0.72f, 0.62f}, flake_h)
                                        : lerp3({0.07f, 0.07f, 0.08f}, {0.15f, 0.13f, 0.11f}, flake_h);
            m.roughness = is_muscovite ? 0.14f : 0.22f;
            m.metallic = 0.0f;
            m.anisotropy = 0.35f;
            m.glint_density = 4.5e5f; // dense visible millimeter mica flakes
            m.glint_roughness = 0.09f;
            // Subtle thin-film interference on split muscovite cleavage air-gaps
            m.thin_film_nm = is_muscovite ? (320.0f + 160.0f * flake_h) : 0.0f;
            m.thin_film_ior = 1.58f;
            m.thin_film_weight = is_muscovite ? 0.35f : 0.0f;
            m.micro_ao = 0.65f + 0.35f * smoothstep(0.02f, 0.15f, flakes.f2 - flakes.f1);
            m.height = 0.5f + 0.4f * (flake_h - 0.5f);
            // Tilt normal slightly toward per-flake orientation around foliation plane
            m.normal = normalize3(geo.cleavage_normal * 0.78f + flakes.cell_axis * 0.22f);
            break;
        }
        case MineralSurfacePattern::GraniteVoronoi: {
            // Coarse-grained 3D Voronoi interlocking crystal mosaic (6 mm grain scale)
            const auto grains = voronoi_3d(world_pos_m * 160.0f, 0.88f, seed ^ 0x62A4U);
            const float p = u32_to_unit(grains.cell_id);
            if (p < 0.35f) {
                // Smoky / milky quartz: glassy, shallow SSS
                m.base_color = {0.64f, 0.63f, 0.60f};
                m.roughness = 0.24f;
                m.glint_density = 8.0e4f;
                m.sss_distance_m = 0.008f;
            } else if (p < 0.75f) {
                // Pink orthoclase feldspar
                m.base_color = lerp3({0.62f, 0.42f, 0.38f}, {0.74f, 0.54f, 0.48f}, (p - 0.35f) / 0.40f);
                m.roughness = 0.58f;
            } else if (p < 0.90f) {
                // White plagioclase feldspar
                m.base_color = {0.72f, 0.71f, 0.68f};
                m.roughness = 0.52f;
            } else {
                // Black biotite mica inclusions: sharp dark glints
                m.base_color = {0.06f, 0.06f, 0.07f};
                m.roughness = 0.16f;
                m.glint_density = 2.5e5f;
            }
            m.metallic = 0.0f;
            m.micro_ao = 0.60f + 0.40f * smoothstep(0.01f, 0.10f, grains.f2 - grains.f1);
            m.normal = normalize3(m.normal + grains.cell_axis * 0.18f);
            m.height = clamp01(0.5f + 0.35f * (grains.f2 - grains.f1));
            break;
        }
        case MineralSurfacePattern::LabradoriteTwin: {
            // Twinned dark plagioclase feldspar with lamellar Airy schiller
            const auto cells = voronoi_3d(world_pos_m * 65.0f, 0.85f, seed ^ 0x1AB2U);
            const float ch = u32_to_unit(cells.cell_id);
            m.base_color = {0.11f, 0.12f, 0.14f};
            m.roughness = 0.18f + 0.12f * ch;
            m.metallic = 0.0f;
            m.thin_film_nm = 340.0f + 220.0f * ch; // blue-cyan-gold labradorescence band
            m.thin_film_ior = 1.56f;
            m.thin_film_weight = 0.92f;
            m.normal = normalize3(m.normal + cells.cell_axis * 0.12f);
            m.micro_ao = 0.75f + 0.25f * smoothstep(0.01f, 0.08f, cells.f2 - cells.f1);
            m.height = clamp01(0.5f + 0.2f * ch);
            break;
        }
        case MineralSurfacePattern::ColumnarBasalt: {
            // Dark charcoal basalt with subtle vesicular pores + cooling-joint edge darkening
            const auto ves = voronoi_3d(world_pos_m * 95.0f, 0.92f, seed ^ 0xBA5AU);
            const float pore = 1.0f - smoothstep(0.12f, 0.24f, ves.f1);
            m.base_color = lerp3({0.14f, 0.15f, 0.16f}, {0.06f, 0.06f, 0.07f}, std::max(pore, geo.column_joint_mask));
            m.roughness = 0.48f + 0.20f * pore;
            m.metallic = 0.0f;
            m.glint_density = 4.0e4f * (1.0f - pore); // micro-plagioclase glints on fresh fracture
            m.micro_ao = 1.0f - 0.65f * std::max(pore, geo.column_joint_mask);
            m.height = clamp01(0.65f - 0.55f * pore - 0.35f * geo.column_joint_mask);
            break;
        }
        case MineralSurfacePattern::HydrothermalVein: {
            m.base_color = {0.86f, 0.85f, 0.82f};
            m.roughness = 0.22f;
            m.metallic = 0.0f;
            m.glint_density = 1.2e5f;
            m.sss_distance_m = 0.014f; // milky quartz translucency
            m.micro_ao = 0.90f;
            m.height = 0.75f;
            break;
        }
        case MineralSurfacePattern::CalciteCleavage: {
            m.base_color = {0.88f, 0.85f, 0.79f};
            m.roughness = 0.20f;
            m.metallic = 0.0f;
            m.sss_distance_m = 0.018f;
            m.micro_ao = 0.92f;
            m.height = 0.60f;
            break;
        }
        case MineralSurfacePattern::PyriteCubic: {
            // Fool's gold: true sulfide conductor with cubic face striations
            const float stria = 0.5f + 0.5f * std::sin(world_pos_m.x * 900.0f);
            m.base_color = {0.82f, 0.74f, 0.45f};
            m.roughness = 0.22f + 0.12f * stria;
            m.metallic = 0.92f;
            m.anisotropy = 0.40f;
            m.micro_ao = 0.85f + 0.15f * stria;
            m.height = 0.80f;
            break;
        }
    }
    return m;
}

// Direct mineral BRDF combining DVE's Smith-GGX visibility with anisotropic sheen,
// Deliot-Belcour glint NDF, and Belcour-Barla Airy thin-film Fresnel.
[[nodiscard]] inline Vec3 shade_mineral_direct(
    const MineralSurfaceEval& m,
    Vec3 L_to_light,
    Vec3 V_to_eye,
    Vec3 light_radiance,
    Vec3 crystal_axis,
    float pixel_footprint_m2 = 1.0e-5f,
    std::uint32_t cell_seed = 1U) noexcept {
    const Vec3 N = normalize3(m.normal);
    const Vec3 L = normalize3(L_to_light);
    const Vec3 V = normalize3(V_to_eye);
    const float NdotL = clamp01(dot3(N, L));
    const float NdotV = std::max(dot3(N, V), 1.0e-4f);
    if (NdotL <= 0.0f) return {0.0f, 0.0f, 0.0f};

    const Vec3 H = normalize3(L + V);
    const float NdotH = clamp01(dot3(N, H));
    const float VdotH = clamp01(dot3(V, H));

    Vec3 T{}, B{};
    build_tangent_basis(N, m.tangent, T, B);
    const float TdotH = dot3(T, H);
    const float BdotH = dot3(B, H);

    const float r2 = std::max(m.roughness * m.roughness, 1.0e-3f);
    const float aspect = std::sqrt(std::max(0.1f, 1.0f - 0.9f * std::abs(m.anisotropy)));
    const float alpha_t = (m.anisotropy >= 0.0f) ? (r2 / aspect) : (r2 * aspect);
    const float alpha_b = (m.anisotropy >= 0.0f) ? (r2 * aspect) : (r2 / aspect);

    float D = distribution_ggx_aniso(NdotH, TdotH, BdotH, alpha_t, alpha_b);
    if (m.glint_density > 0.0f) {
        const Vec3 H_local{TdotH, NdotH, BdotH};
        const float D_glint = eval_binomial_glint_ndf(H_local, pixel_footprint_m2, m.glint_density, m.glint_roughness, cell_seed);
        D = 0.45f * D + 0.55f * D_glint;
    }

    // Height-correlated Smith visibility (matches DVE pbr_lighting.hlsli)
    const float a2 = r2 * r2;
    const float lambda_v = NdotL * std::sqrt(NdotV * NdotV * (1.0f - a2) + a2);
    const float lambda_l = NdotV * std::sqrt(NdotL * NdotL * (1.0f - a2) + a2);
    const float Vis = 0.5f / std::max(lambda_v + lambda_l, 1.0e-9f);

    // Base F0 (dielectric 0.045 for silicate IOR ~1.55, tinted by base_color if metallic)
    const Vec3 f0 = lerp3({0.045f, 0.045f, 0.045f}, m.base_color, m.metallic);
    const float om = 1.0f - VdotH;
    const float om5 = om * om * om * om * om;
    Vec3 F = f0 + (Vec3{1.0f, 1.0f, 1.0f} - f0) * om5;

    if (m.thin_film_nm > 1.0f && m.thin_film_weight > 0.0f) {
        const float axis_gate = std::pow(clamp01(std::abs(dot3(normalize3(crystal_axis), H))), 6.0f);
        const Vec3 F_airy = eval_airy_thin_film_fresnel(VdotH, m.thin_film_nm, m.thin_film_ior, f0);
        F = lerp3(F, F_airy, m.thin_film_weight * (0.25f + 0.75f * axis_gate));
    }

    const Vec3 spec = F * (D * Vis);
    const Vec3 kD = (Vec3{1.0f, 1.0f, 1.0f} - F) * (1.0f - m.metallic);
    const Vec3 diff = (kD * m.base_color) * (m.micro_ao / std::numbers::pi_v<float>);
    return (diff + spec) * light_radiance * NdotL;
}

} // namespace dve::geo
