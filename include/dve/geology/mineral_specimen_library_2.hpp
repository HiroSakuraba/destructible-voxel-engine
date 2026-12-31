#pragma once
// ============================================================================
// DVE-ProceduralGeology — The specimens, second set (MIT)
// Included by mineral_specimens.hpp after the first set. Refractive indices and double refraction
// come from published mineral tables; Abbe numbers are estimates.
// ============================================================================

#include "mineral_specimen_metals.hpp"

namespace dve::geo {
namespace specimen_detail {

// A random point on one flat face of a crystal; false when it misses the face
inline bool on_face(const SpecimenCrystal& c, std::size_t face, Random& r, SurfacePoint& out) {
    const FacePlane& q = c.form[face];
    const CrystalFrame t = crystal_frame(q.n);
    const float reach = std::max(c.half_width, c.half_length) * 1.5f;
    const Vec3 p = q.n * q.d + t.u * r.range(-reach, reach) + t.v * r.range(-reach, reach);
    for (const auto& o : c.form)
        if (dot3(o.n, p) > o.d + 1.0e-5f) return false;
    out = {c.center + c.frame.to_world(p), c.frame.to_world(q.n)};
    return true;
}
inline void gradient_backdrop(SpecimenScene& s, float low, float high) {
    s.backdrop = Backdrop::Gradient;
    s.back_low = {low, low, low};
    s.back_high = {high, high, high};
}
inline void white_table(SpecimenScene& s, float floor, float through) {
    s.backdrop = Backdrop::WhiteTable;
    s.back_low = s.back_high = {3.2f, 3.2f, 3.2f};
    s.back_light = through;
    s.floor_y = floor;
}
} // namespace specimen_detail

namespace crystal_forms {
// Six-sided prism closed by three slanted faces at each end, as in dioptase
[[nodiscard]] inline CrystalForm rhomb_prism(float w, float l, float steep, Random& r) {
    CrystalForm f{};
    for (int i = 0; i < 6; ++i) f.push_back({around(kTau * static_cast<float>(i) / 6.0f), w * r.range(0.80f, 1.0f)});
    for (int i = 0; i < 3; ++i) {
        f.push_back({around(kTau * static_cast<float>(i) / 3.0f, steep), steep * l * r.range(0.90f, 1.0f)});
        f.push_back({around(kTau * (static_cast<float>(i) + 0.5f) / 3.0f, -steep), steep * l * r.range(0.90f, 1.0f)});
    }
    return f;
}
} // namespace crystal_forms

// Dark velvety malachite: arms of stacked lobes, each a fan of thin leaves, with mint-green beads
[[nodiscard]] inline SpecimenScene make_malachite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "malachite, leafy";
    Random r{pcg_u32(seed ^ 0x2101U)};
    auto leaf = rock_material("malachite leaves", {0.010f, 0.085f, 0.045f}, {0.022f, 0.17f, 0.092f}, 3.0f, 0.75f, 0.50f);
    leaf.ior = 1.85f;
    leaf.diffuse_rough = 1.0f;
    leaf.sparkle = 2.2f;
    leaf.sparkle_share = 0.07f;
    leaf.sparkle_freq = 130.0f;
    leaf.relief = {0.0f, 1.0f, 0.55f, 45.0f};
    auto bead = rock_material("malachite beads", {0.065f, 0.46f, 0.25f}, {0.12f, 0.60f, 0.37f}, 3.0f, 0.5f, 0.5f);
    bead.diffuse_rough = 1.0f;
    bead.relief = {0.0f, 1.0f, 0.10f, 30.0f};
    auto rust = rock_material("goethite crumbs", {0.50f, 0.17f, 0.02f}, {0.12f, 0.035f, 0.015f}, 6.0f, 0.3f, 0.6f);
    auto core = rock_material("dark goethite", {0.022f, 0.012f, 0.010f}, {0.055f, 0.022f, 0.015f}, 4.0f, 0.6f, 0.5f);
    s.materials = {leaf, bead, rust, core};
    struct Lobe { Vec3 c; float w, h; Vec3 fan; };
    const std::array<Lobe, 19> lobes{{
        {{-0.98f, 0.72f, 0.10f}, 0.27f, 0.26f, {1.0f, 0.15f, 0.2f}},   {{-0.82f, 0.38f, 0.12f}, 0.30f, 0.25f, {0.75f, 0.70f, 0.0f}},
        {{-0.64f, 0.08f, 0.14f}, 0.33f, 0.26f, {0.65f, 0.75f, 0.1f}},  {{-0.46f, -0.18f, 0.10f}, 0.34f, 0.27f, {0.45f, 0.90f, 0.0f}},
        {{-0.34f, -0.46f, 0.12f}, 0.29f, 0.24f, {0.35f, 0.95f, 0.0f}}, {{-0.08f, -0.10f, 0.26f}, 0.36f, 0.34f, {0.95f, 0.35f, 0.0f}},
        {{0.12f, 0.62f, 0.20f}, 0.37f, 0.38f, {0.25f, 1.0f, 0.1f}},    {{0.16f, 0.28f, 0.22f}, 0.32f, 0.26f, {0.10f, 1.0f, 0.0f}},
        {{0.66f, 0.42f, -0.12f}, 0.34f, 0.32f, {0.55f, 0.85f, 0.0f}},  {{0.80f, 0.14f, -0.18f}, 0.28f, 0.28f, {0.65f, 0.75f, 0.0f}},
        {{0.36f, 0.04f, 0.10f}, 0.24f, 0.19f, {0.30f, 1.0f, 0.0f}},    {{0.42f, -0.38f, 0.18f}, 0.36f, 0.34f, {0.80f, 0.60f, 0.0f}},
        {{0.72f, -0.45f, -0.05f}, 0.27f, 0.22f, {0.30f, 0.95f, 0.1f}}, {{0.52f, -0.74f, -0.02f}, 0.27f, 0.25f, {0.80f, 0.60f, 0.0f}},
        {{0.60f, 0.08f, 0.24f}, 0.14f, 0.18f, {0.20f, 1.0f, 0.0f}},    {{-0.22f, -0.88f, 0.16f}, 0.22f, 0.23f, {0.90f, 0.40f, 0.2f}},
        {{0.02f, -0.94f, 0.22f}, 0.21f, 0.25f, {0.95f, 0.25f, 0.0f}},  {{0.14f, -0.64f, 0.28f}, 0.21f, 0.18f, {0.85f, 0.45f, 0.0f}},
        {{-0.12f, -0.66f, 0.12f}, 0.19f, 0.16f, {1.0f, 0.1f, 0.0f}}}};
    std::vector<Lobe> grown(lobes.begin(), lobes.end());
    for (auto& l : grown) { l.c = l.c + r.dir() * 0.025f; l.w *= r.range(0.95f, 1.08f); }
    set_host(s, [grown](Vec3 p) {
        float d = 1.0e9f;
        for (const auto& l : grown) d = std::min(d, ellipsoid(p, l.c, {0.88f * l.w, 0.88f * l.h, 0.80f * l.w}));
        return d;
    }, {-1.5f, -1.4f, -0.7f}, {1.4f, 1.2f, 0.9f}, 0.04f, 3U);
    const auto beads_here = [](Vec3 p) {
        const float d = std::min({length3((p - Vec3{0.86f, 0.62f, -0.02f}) * Vec3{1.0f, 1.25f, 0.8f}) - 0.33f, length3((p - Vec3{0.74f, 0.26f, 0.10f}) * Vec3{1.6f, 1.0f, 0.8f}) - 0.17f, length3((p - Vec3{0.80f, -0.16f, 0.12f}) * Vec3{1.35f, 0.85f, 0.8f}) - 0.27f, length3(p - Vec3{0.06f, -0.52f, 0.30f}) - 0.10f});
        return d + 0.10f * fbm_3d(p * 5.0f, 3, 17U);
    };
    for (std::size_t k = 0; k < grown.size(); ++k) { // leaves stand on edge; their flat sides look along the fan direction
        const Lobe& l = grown[k];
        const Vec3 fan = normalize3(l.fan);
        const int count = static_cast<int>(19000.0f * l.w * l.h) + 300;
        for (int i = 0; i < count; ++i) {
            const Vec3 n0 = r.dir();
            if (n0.z < -0.45f) continue;
            const float swell = 1.0f + 0.16f * fbm_3d((l.c + n0 * l.w) * 3.2f, 3, seed + 30U);
            const Vec3 p{l.c.x + n0.x * l.w * swell, l.c.y + n0.y * l.h * swell, l.c.z + n0.z * l.w * 0.92f * swell};
            const Vec3 n = normalize3({n0.x / l.w, n0.y / l.h, n0.z / l.w});
            const float b = beads_here(p);
            if (b < 0.02f) continue;
            const Vec3 bent = fan + Vec3{fbm_3d(p * 2.3f, 2, seed + 31U), fbm_3d(p * 2.3f, 2, seed + 32U), fbm_3d(p * 2.3f, 2, seed + 33U)} * 0.95f;
            const Vec3 flat = bent - n * dot3(bent, n);
            if (length3(flat) < 0.05f) continue;
            const Vec3 z = normalize3(normalize3(flat) + n * r.range(0.20f, 0.85f)); // leaves lean over like shingles
            const float w = r.range(0.030f, 0.075f), t = r.range(0.0050f, 0.0100f), h = r.range(0.030f, 0.046f);
            const Vec3 y = normalize3(n - z * dot3(n, z)), x = cross3(y, z);
            add_crystal(s, crystal_forms::blade(w, t, h, r), p + n * (r.range(-0.020f, 0.002f) + 0.030f * fbm_3d(p * 11.0f, 2, seed + 36U)), CrystalFrame{x, y, z}, w, h, 0U, r.range(0.75f, 1.30f) * (b < 0.10f ? 1.7f : 1.0f));
        }
    }
    const SurfaceSampler at{s.host_mesh};
    Crowd crowd{0.62f};
    for (int i = 0; i < 60000; ++i) {
        const SurfacePoint q = at.pick(r);
        const float b = beads_here(q.p);
        if (b > 0.03f || q.p.z < -0.35f) continue;
        const bool ochre = fbm_3d(q.p * 6.0f, 3, 55U) > 0.30f;
        const float w = ochre ? r.range(0.008f, 0.016f) : r.size(0.012f, 0.050f, 1.5f);
        const Vec3 p = q.p + q.n * (0.05f + 0.05f * fbm_3d(q.p * 7.0f, 2, 8U) + 0.3f * w);
        if (!crowd.claim(p, w)) continue;
        add_crystal(s, ochre ? crystal_forms::grain(w, r, 10) : CrystalForm{}, p, CrystalFrame{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, w, w, ochre ? 2U : 1U, r.range(0.85f, 1.12f));
    }
    aim(s, {0.0f, 0.06f, 1.0f}, {0.02f, -0.12f, 0.0f}, 2.85f);
    studio_lights(s, 1.25f, 0.9f, 1.0f, 1.3f);
    s.floor_y = -1.19f;
    s.floor_reflect = 0.30f;
    s.exposure = 1.35f;
    return s;
}

// Pale blue aquamarines of every size among fans of silvery mica
[[nodiscard]] inline SpecimenScene make_aquamarine_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "aquamarine on muscovite";
    Random r{pcg_u32(seed ^ 0x2202U)};
    auto blue = clear_material("beryl, blue", 1.582f, {0.40f, 0.62f, 0.70f});
    blue.absorb_a = absorb({0.62f, 0.86f, 0.93f}, 0.55f);
    blue.birefringence = -0.006f;
    blue.abbe = 65.0f;
    blue.pleochroism = {1.5f, 1.1f, 0.9f};
    blue.cloud = {3.2f, 4.5f, 0.50f, 0.0f};
    blue.veils = {9.0f, 0.55f, 0.32f, 0.0f};
    blue.needles = {0.0f, 0.0f, 0.0f, 0.55f};
    blue.roughness = 0.07f;
    blue.relief = {0.0f, 1.0f, 0.05f, 6.0f};
    blue.steps = {0.05f, 1.6f, 4.0f};
    blue.line_strength = 0.02f;
    auto pale = blue;
    pale.name = "beryl, pale green-blue";
    pale.base = pale.base2 = {0.58f, 0.70f, 0.68f};
    pale.absorb_a = absorb({0.80f, 0.93f, 0.91f}, 0.60f);
    pale.cloud = {4.5f, 4.0f, 0.55f, 0.0f};
    pale.roughness = 0.12f;
    auto mica = rock_material("muscovite", {0.80f, 0.75f, 0.66f}, {0.66f, 0.60f, 0.50f}, 2.2f, 1.9f, 0.26f);
    mica.relief = {0.0f, 1.0f, 0.07f, 14.0f};
    mica.diffuse_rough = 0.3f;
    auto black = clear_material("schorl", 1.66f, {0.02f, 0.02f, 0.022f});
    black.absorb_a = absorb({0.05f, 0.04f, 0.05f}, 0.012f);
    black.roughness = 0.05f;
    black.steps = {0.06f, 3.0f, 4.0f};
    auto core = rock_material("feldspar", {0.62f, 0.58f, 0.50f}, {0.34f, 0.32f, 0.28f}, 3.0f, 0.9f, 0.4f);
    s.materials = {blue, pale, mica, black, core};
    const std::uint32_t sd = seed + 9U;
    const auto body = [sd](Vec3 p) { // a bent bar: up at the left, across to the right
        float d = ellipsoid(p, {-0.52f, 0.42f, -0.12f}, {0.42f, 0.55f, 0.34f});
        d = blend_min(d, ellipsoid(p, {-0.10f, -0.30f, -0.12f}, {0.78f, 0.48f, 0.36f}), 0.12f);
        d = blend_min(d, ellipsoid(p, {0.62f, -0.26f, -0.12f}, {0.46f, 0.36f, 0.30f}), 0.12f);
        return 0.8f * (d + 0.09f * fbm_3d(p * 3.0f, 4, sd));
    };
    set_host(s, body, {-1.3f, -1.2f, -0.8f}, {1.4f, 1.3f, 0.6f}, 0.035f, 4U);
    const auto prism = [&](Vec3 c, Vec3 axis, float turn, float w, float l, std::uint32_t mat, float bevel = 0.22f) { add_crystal(s, crystal_forms::hex_prism(w, l, bevel, r), c + r.dir() * 0.015f, spin(crystal_frame(normalize3(axis)), turn), w, l, mat); };
    prism({-0.60f, 0.42f, 0.16f}, {-0.50f, 0.62f, 0.75f}, 0.2f, 0.38f, 0.22f, 1U, 0.12f);
    prism({-0.20f, 0.36f, 0.36f}, {0.80f, 0.70f, 0.30f}, 0.3f, 0.17f, 0.42f, 0U);
    prism({-0.10f, 0.74f, -0.10f}, {0.1f, 0.3f, 1.0f}, 0.1f, 0.26f, 0.20f, 0U);
    prism({-0.86f, 0.60f, -0.10f}, {-0.6f, 0.3f, 0.7f}, 0.1f, 0.24f, 0.22f, 1U);
    prism({-0.42f, -0.14f, 0.24f}, {1.0f, -0.18f, 0.25f}, 0.2f, 0.14f, 0.36f, 0U);
    prism({0.18f, -0.08f, 0.26f}, {0.95f, 0.02f, 0.35f}, 0.5f, 0.13f, 0.27f, 0U, 0.3f);
    prism({-0.28f, -0.66f, 0.20f}, {-0.35f, 0.25f, 1.0f}, 0.4f, 0.34f, 0.24f, 0U);
    prism({0.12f, -0.90f, 0.10f}, {0.70f, -0.30f, 0.60f}, 0.4f, 0.27f, 0.40f, 0U);
    prism({0.72f, -0.22f, 0.24f}, {0.25f, 0.20f, 1.0f}, 0.1f, 0.24f, 0.20f, 1U);
    prism({0.42f, -0.34f, 0.24f}, {0.15f, 1.0f, 0.3f}, 0.3f, 0.12f, 0.24f, 1U);
    prism({0.98f, -0.14f, 0.06f}, {0.45f, 0.75f, 0.45f}, 0.3f, 0.15f, 0.22f, 3U, 0.1f);
    prism({0.90f, 0.02f, -0.02f}, {0.2f, 1.0f, 0.2f}, 0.1f, 0.12f, 0.14f, 3U, 0.1f);
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 60; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.n.z < 0.1f) continue;
        const float w = r.size(0.025f, 0.10f, 1.3f);
        prism(q.p + q.n * (0.7f * w), normalize3(q.n + r.dir() * 0.7f), r.range(0.0f, 1.0f), w, w * r.range(0.7f, 2.0f), r.unit() < 0.5f ? 0U : 1U);
    }
    const auto fan = [&](Vec3 c, Vec3 out, float w, int leaves, float open) { // a mica rose: leaves spread around one hinge line
        const CrystalFrame f = spin(crystal_frame(out), r.range(0.0f, 6.28f));
        for (int k = 0; k < leaves; ++k) {
            const float a = open * ((static_cast<float>(k) + 0.5f) / static_cast<float>(leaves) - 0.5f) + r.range(-0.05f, 0.05f);
            const Vec3 up = f.axis * std::cos(a) + f.u * std::sin(a), n = f.u * std::cos(a) - f.axis * std::sin(a);
            const float g = w * r.range(0.60f, 1.1f);
            const int sheets = 1 + static_cast<int>(r.unit() * 3.0f);
            const Vec3 tilt = normalize3(n + f.v * r.range(-0.42f, 0.42f));
            for (int j = 0; j < sheets; ++j) { // each leaf is a thin book
                const float e = g * r.range(0.92f, 1.03f), t = r.range(0.0025f, 0.0050f);
                add_crystal(s, crystal_forms::disc(e, t, 9, r), c + up * (0.72f * g) + tilt * (0.0085f * static_cast<float>(j)) + f.v * (0.02f * w * r.range(-1.0f, 1.0f)), spin(crystal_frame(normalize3(tilt + r.dir() * 0.025f)), r.range(0.0f, 1.0f)), e, t, 2U, r.range(0.85f, 1.12f));
            }
        }
    };
    const std::array<std::pair<Vec3, Vec3>, 13> roses{{{{-0.36f, 0.62f, 0.26f}, {0.3f, 0.35f, 0.9f}}, {{-0.92f, 0.16f, 0.10f}, {-0.75f, 0.2f, 0.6f}}, {{-0.92f, -0.14f, 0.02f}, {-0.8f, -0.3f, 0.5f}}, {{-0.62f, -0.46f, 0.05f}, {-0.7f, -0.55f, 0.5f}},
        {{0.04f, -0.36f, 0.32f}, {-0.1f, 0.1f, 1.0f}}, {{0.12f, 0.10f, 0.12f}, {0.2f, 0.75f, 0.6f}}, {{0.36f, 0.14f, 0.02f}, {0.2f, 0.85f, 0.5f}}, {{0.62f, 0.06f, 0.10f}, {0.1f, 0.75f, 0.7f}}, {{0.55f, -0.66f, 0.14f}, {0.4f, -0.45f, 0.8f}},
        {{0.86f, -0.52f, 0.02f}, {0.75f, -0.4f, 0.55f}}, {{-0.52f, 0.92f, -0.08f}, {-0.2f, 0.9f, 0.5f}}, {{-0.16f, 0.10f, 0.24f}, {0.5f, 0.4f, 0.8f}}, {{0.30f, -0.52f, 0.28f}, {0.2f, -0.2f, 1.0f}}}};
    for (const auto& [c, out] : roses) fan(c + r.dir() * 0.03f, normalize3(out + r.dir() * 0.15f), r.range(0.17f, 0.25f), 7 + static_cast<int>(r.unit() * 4.0f), r.range(1.3f, 2.2f));
    for (int i = 0; i < 90; ++i) {
        const SurfacePoint q = at.pick(r);
        fan(q.p, normalize3(q.n + r.dir() * 0.3f), r.range(0.05f, 0.12f), 6, 1.5f);
    }
    aim(s, {0.0f, 0.08f, 1.0f}, {0.02f, -0.14f, 0.0f}, 2.85f);
    studio_lights(s, 1.05f, 0.8f, 1.5f, 0.9f);
    s.floor_y = -1.25f;
    s.floor_reflect = 0.25f;
    return s;
}

// Deep blue azurite: many prisms grown in step, half hidden under a dull film, with a fibrous malachite ball
[[nodiscard]] inline SpecimenScene make_azurite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "azurite with malachite";
    Random r{pcg_u32(seed ^ 0x2303U)};
    auto m = clear_material("azurite", 1.758f, {0.030f, 0.030f, 0.42f});
    m.absorb_a = absorb({0.050f, 0.050f, 0.80f}, 0.10f);
    m.cloud = {26.0f, 6.0f, 0.60f, 0.0f};
    m.roughness = 0.20f;
    m.birefringence = 0.10f;
    m.abbe = 35.0f;
    m.line_strength = 0.16f;
    m.line_freq = 60.0f;
    m.relief = {0.07f, 6.0f, 0.24f, 10.0f};
    m.steps = {0.22f, 3.0f, 5.0f};
    m.veils = {4.0f, 0.7f, 0.35f, 0.0f};
    m.pits = {0.0f, 12.0f, 0.4f, 0.10f};
    m.stain = {0.20f, 0.21f, 0.19f};
    m.stain_amount = 1.0f;
    auto bright = m;
    bright.name = "azurite, clean faces";
    bright.stain_amount = 0.05f;
    bright.roughness = 0.07f;
    auto fibre = rock_material("malachite fibres", {0.10f, 0.48f, 0.28f}, {0.24f, 0.70f, 0.48f}, 2.5f, 1.2f, 0.35f);
    fibre.diffuse_rough = 1.0f;
    auto tuft = rock_material("malachite tufts", {0.010f, 0.14f, 0.075f}, {0.05f, 0.42f, 0.26f}, 8.0f, 0.8f, 0.4f);
    auto core = rock_material("malachite core", {0.05f, 0.32f, 0.18f}, {0.10f, 0.40f, 0.25f}, 4.0f);
    s.materials = {m, bright, fibre, tuft, core};
    const CrystalFrame main = spin(crystal_frame(normalize3({0.05f, 1.0f, 0.06f})), 0.12f);
    const auto column = [&](Vec3 c, float w, float l, std::uint32_t mat, float slope, float tone) { // vertical prism with a slanted roof
        CrystalForm f{{{0, -1, 0}, l}};
        for (int k = 0; k < 4; ++k) f.push_back({crystal_forms::around(0.62f + (k & 1 ? 1.90f : 0.0f) + (k & 2 ? 3.14159f : 0.0f)), w * r.range(0.80f, 1.0f)});
        f.push_back({{1, 0, 0}, w * 0.97f});
        f.push_back({{-1, 0, 0}, w * 0.97f});
        const Vec3 roof = normalize3({r.range(0.05f, 0.55f), slope, r.range(0.65f, 1.05f)});
        f.push_back({roof, roof.y * l + 0.25f * w});
        f.push_back({normalize3({-0.75f, 0.8f, 0.10f}), 0.70f * l + 0.45f * w});
        f.push_back({normalize3({0.70f, 0.75f, 0.10f}), 0.70f * l + 0.50f * w});
        f.push_back({{0, 1, 0}, l * r.range(0.93f, 1.0f)});
        add_crystal(s, std::move(f), c, main, w, l, mat, tone);
    };
    column({-0.12f, 0.12f, -0.22f}, 0.60f, 0.96f, 0U, 0.62f, 1.0f);
    column({0.20f, 0.10f, -0.14f}, 0.56f, 0.82f, 0U, 0.80f, 1.0f);
    column({-0.50f, -0.10f, 0.02f}, 0.36f, 0.84f, 0U, 0.70f, 1.0f);
    for (int i = 0; i < 150; ++i) { // steps on the front: tall behind, short in front
        const float x = r.range(-0.84f, 0.76f), depth = r.unit(), w = r.size(0.035f, 0.20f, 1.3f);
        const float top = std::lerp(0.42f, -0.42f, depth) + r.range(-0.18f, 0.14f) - 0.25f * std::max(0.0f, -x - 0.4f);
        const float bottom = -0.82f - 0.22f * fbm_3d({x * 2.4f, 0.0f, 3.0f}, 3, seed) - 0.12f * r.unit();
        const float l = std::max(0.06f, 0.5f * (top - bottom) * r.range(0.35f, 1.0f));
        column({x, top - l, 0.20f + 0.26f * depth + 0.02f * r.unit()}, w, l, r.unit() < 0.55f ? 1U : 0U, r.range(0.5f, 1.2f), r.range(0.8f, 1.25f));
    }
    for (int i = 0; i < 260; ++i) { // little stepped blocks along the slanted roof and the front
        const SurfacePoint q = point_on(s.crystals[static_cast<std::size_t>(r.unit() * 100.0f)], r);
        if (q.n.z < -0.2f || q.p.y < -0.9f) continue;
        const float w = r.size(0.012f, 0.055f, 1.4f);
        column(q.p - q.n * (0.5f * w), w, w * r.range(1.0f, 2.2f), 1U, 0.8f, r.range(0.8f, 1.3f));
    }
    const std::size_t blue_count = s.crystals.size();
    for (int i = 0; i < 1500; ++i) { // dark green tufts where the film is thick
        const SurfacePoint q = point_on(s.crystals[static_cast<std::size_t>(r.unit() * static_cast<float>(std::min<std::size_t>(40, blue_count)))], r);
        if (fbm_3d(q.p * 3.2f, 3, seed + 70U) < 0.26f) continue;
        const float w = r.range(0.005f, 0.011f), l = r.range(0.014f, 0.034f);
        add_crystal(s, crystal_forms::quartz(w, l, 0.1f, r), q.p + q.n * (0.6f * l), crystal_frame(normalize3(q.n + r.dir() * 0.6f)), w, l, 3U, r.range(0.7f, 1.5f));
    }
    const Vec3 ball{0.86f, -0.46f, 0.12f}, size{0.47f, 0.46f, 0.40f};
    set_host(s, [ball, size](Vec3 p) { return ellipsoid(p, ball, size * 0.94f) + 0.02f * fbm_3d(p * 3.0f, 2, 7U); }, ball - Vec3{0.6f, 0.6f, 0.6f}, ball + Vec3{0.6f, 0.6f, 0.6f}, 0.03f, 4U);
    for (int i = 0; i < 26000; ++i) { // velvet: fine needles standing outward
        const Vec3 n = r.dir();
        if (n.z < -0.4f) continue;
        const Vec3 p = ball + n * size;
        const float l = r.range(0.016f, 0.034f), w = r.range(0.0022f, 0.0042f);
        add_crystal(s, crystal_forms::quartz(w, l, 0.06f, r), p + n * (0.02f * fbm_3d(p * 4.0f, 2, 3U)), crystal_frame(normalize3(n + r.dir() * 0.35f)), w, l, 2U, r.range(0.65f, 1.30f));
    }
    aim(s, {0.0f, 0.05f, 1.0f}, {0.06f, -0.10f, 0.0f}, 2.75f);
    studio_lights(s, 1.0f, 0.9f, 1.4f, 1.5f);
    light_face(s, normalize3({0.30f, 0.62f, 0.85f}), 0.65f, 3.4f, {0.95f, 0.93f, 1.0f});
    light_face(s, normalize3({-0.05f, 0.05f, 1.0f}), 0.14f, 1.4f);
    gradient_backdrop(s, 0.42f, 0.0f);
    s.back_light = 0.4f;
    s.floor_y = -1.13f;
    s.floor_reflect = 0.30f;
    s.floor_blur = 0.05f;
    s.exposure = 1.2f;
    return s;
}

// Two grown-together violet chalcedony balls with cream seams, on porous pale rock
[[nodiscard]] inline SpecimenScene make_grape_chalcedony_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "violet chalcedony balls";
    Random r{pcg_u32(seed ^ 0x2404U)};
    auto violet = rock_material("chalcedony, violet to cream", {0.082f, 0.058f, 0.29f}, {0.72f, 0.62f, 0.50f}, 1.0f, 0.75f, 0.42f);
    violet.relief = {0.0f, 1.0f, 0.025f, 120.0f};
    violet.diffuse_rough = 0.25f;
    violet.sparkle = 2.0f;
    violet.sparkle_share = 0.006f;
    violet.sparkle_freq = 110.0f;
    auto rock = rock_material("chalcedony rock", {0.66f, 0.50f, 0.36f}, {0.47f, 0.43f, 0.48f}, 1.5f, 1.4f, 0.28f);
    rock.stain = {0.26f, 0.075f, 0.018f};
    rock.stain_amount = 0.22f;
    rock.relief = {0.0f, 1.0f, 0.22f, 30.0f};
    auto olive = rock_material("olive crust", {0.22f, 0.18f, 0.075f}, {0.40f, 0.36f, 0.33f}, 9.0f, 0.8f, 0.4f);
    s.materials = {violet, rock, olive};
    const Vec3 big{0.06f, 0.48f, 0.12f}, small{-0.42f, 0.10f, 0.22f};
    const float rb = r.range(0.47f, 0.51f), rs = r.range(0.355f, 0.385f);
    const std::uint32_t sd = seed + 40U;
    const auto balls = [=](Vec3 p) { return blend_min(length3(p - big) - rb, length3((p - small) * Vec3{1.0f, 0.93f, 1.0f}) - rs, 0.035f); };
    const auto stone = [=](Vec3 p) {
        float d = dot3(p, normalize3({-0.62f, -0.78f, 0.05f})) - 0.80f; // two long lower sides meeting in a point
        d = rock_detail::smooth_max(d, dot3(p, normalize3({0.86f, -0.52f, 0.0f})) - 0.80f, 0.06f);
        d = rock_detail::smooth_max(d, dot3(p, normalize3({0.72f, 0.70f, 0.10f})) - 0.88f, 0.08f);
        d = rock_detail::smooth_max(d, dot3(p, normalize3({-0.55f, 0.83f, 0.10f})) - 0.50f, 0.10f);
        d = rock_detail::smooth_max(d, dot3(p, normalize3({-0.97f, 0.1f, 0.0f})) - 0.96f, 0.08f);
        d = rock_detail::smooth_max(d, dot3(p, normalize3({-0.20f, -0.22f, 0.95f})) - 0.26f, 0.07f);
        d = rock_detail::smooth_max(d, dot3(p, normalize3({0.42f, 0.05f, 0.90f})) - 0.36f, 0.05f);
        d = rock_detail::smooth_max(d, -p.z - 0.55f, 0.05f);
        const Vec3 q{p.x + 0.35f * p.y, 2.1f * p.y - 0.6f * p.x, p.z}; // drawn-out holes and ribs
        const float ribs = fbm_3d(q * 2.6f, 4, sd), holes = std::max(0.0f, fbm_3d(q * 6.5f, 3, sd + 1U) - 0.26f);
        return 0.62f * (d + 0.13f * ribs + 0.30f * holes + 0.016f * fbm_3d(p * 26.0f, 2, sd + 2U));
    };
    set_host(s, [=](Vec3 p) { return std::min(balls(p), stone(p)); }, {-1.35f, -1.45f, -0.75f}, {1.35f, 1.15f, 0.85f}, 0.0165f, 1U);
    s.host_paint = [=](Vec3 p) {
        if (balls(p) > stone(p) - 0.004f) return HostPaint{fbm_3d(p * 2.1f, 3, sd + 6U) + 0.5f * p.x > 0.36f ? 2U : 1U, -1.0f};
        const float a = length3(p - big) - rb, b = length3((p - small) * Vec3{1.0f, 0.93f, 1.0f}) - rs, wob = 0.045f * fbm_3d(p * 5.0f, 2, sd + 7U);
        const float seam = 1.0f - smoothstep(0.030f, 0.125f, std::max(a, b) + 0.6f * wob);           // where the two meet
        const float rim = smoothstep(0.86f, 0.97f, dot3(normalize3(p - small), normalize3({-0.93f, -0.05f, -0.18f})) + wob); // pale left edge
        const float eye = length3(p - (big + normalize3({0.80f, -0.42f, 0.55f}) * rb));
        const float ring = std::exp(-std::pow((eye - 0.115f) / 0.026f, 2.0f)) * smoothstep(0.35f, 0.62f, 0.5f - 2.0f * (p.x - big.x - 0.35f) + (p.y - 0.25f));
        const float haze = 0.10f * std::max(0.0f, fbm_3d(p * 2.6f, 3, sd + 8U)) + 0.05f * smoothstep(0.2f, 1.0f, normalize3(p - big).y);
        return HostPaint{0U, clamp01(std::max({seam, rim, 0.9f * ring}) + haze)};
    };
    aim(s, {-0.05f, 0.12f, 1.0f}, {0.0f, -0.08f, 0.0f}, 2.75f);
    studio_lights(s, 0.95f, 0.8f, 0.6f, 1.1f);
    s.lights[0].half_width = s.lights[0].half_height = 0.7f; // very soft key: satin balls show no hard window
    s.lights[0].color = s.lights[0].color * 0.45f;
    s.lights[0].softness = 0.9f;
    s.exposure = 1.25f;
    return s;
}

// One deep red cinnabar on a bed of cloudy yellow quartz points
[[nodiscard]] inline SpecimenScene make_cinnabar_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "cinnabar on quartz";
    Random r{pcg_u32(seed ^ 0x2505U)};
    auto red = clear_material("cinnabar", 2.905f, {0.34f, 0.010f, 0.012f});
    red.absorb_a = absorb({0.62f, 0.010f, 0.016f}, 0.30f);
    red.birefringence = 0.351f;
    red.cloud = {9.0f, 5.0f, 0.55f, 0.0f};
    red.roughness = 0.12f;
    red.line_strength = 0.13f;
    red.line_freq = 46.0f;
    red.lines_across = true;
    red.relief = {0.0f, 1.0f, 0.05f, 12.0f};
    red.veils = {4.0f, 0.55f, 0.30f, 0.0f};
    auto quartz = clear_material("quartz, pale yellow", 1.544f, {0.80f, 0.74f, 0.56f});
    quartz.absorb_a = absorb({0.95f, 0.84f, 0.46f}, 0.42f);
    quartz.birefringence = 0.009f;
    quartz.abbe = 70.0f;
    quartz.cloud = {15.0f, 3.0f, 0.62f, 0.3f};
    quartz.roughness = 0.10f;
    quartz.relief = {0.0f, 1.0f, 0.06f, 9.0f};
    quartz.stain = {0.62f, 0.42f, 0.08f};
    quartz.stain_amount = 0.10f;
    quartz.veils = {2.0f, 0.4f, 0.25f, 0.0f};
    auto water = quartz;
    water.name = "quartz, clear";
    water.absorb_a = absorb({0.92f, 0.91f, 0.86f}, 0.40f);
    water.cloud = {4.0f, 5.0f, 0.5f, 0.0f};
    water.stain_amount = 0.0f;
    auto crust = rock_material("tan crust", {0.62f, 0.49f, 0.36f}, {0.74f, 0.64f, 0.54f}, 3.0f, 1.0f, 0.35f);
    auto dark = rock_material("dark matrix", {0.20f, 0.14f, 0.08f}, {0.34f, 0.26f, 0.21f}, 5.0f, 1.0f, 0.4f);
    s.materials = {red, quartz, water, crust, dark};
    const std::uint32_t sd = seed + 13U;
    const auto bed = [sd](Vec3 p) {
        float d = ellipsoid(p, {0.0f, -0.42f, -0.10f}, {1.18f, 0.52f, 0.52f});
        d = blend_min(d, ellipsoid(p, {0.22f, 0.10f, -0.22f}, {0.58f, 0.48f, 0.36f}), 0.18f);
        d = rock_detail::smooth_max(d, dot3(p, normalize3({-0.30f, -0.95f, 0.0f})) - 0.80f, 0.08f);
        return 0.8f * (d + 0.10f * fbm_3d(p * 2.6f, 5, sd));
    };
    set_host(s, bed, {-1.45f, -1.2f, -0.85f}, {1.45f, 0.85f, 0.65f}, 0.032f, 4U);
    const SurfaceSampler at{s.host_mesh};
    const Vec3 throne{0.40f, 0.36f, 0.24f};
    Crowd points{0.80f};
    const auto point = [&](Vec3 c, Vec3 axis, float w, float l, std::uint32_t mat) {
        add_crystal(s, crystal_forms::quartz(w, l, 0.03f, r), c, spin(crystal_frame(normalize3(axis)), r.range(0.0f, 1.0f)), w, l, mat, r.range(0.8f, 1.15f));
        for (int k = 0; k < static_cast<int>(700.0f * w); ++k) { // younger points sheathing the lower half
            const float a = r.range(0.0f, 6.2831853f), g = r.size(0.008f, 0.030f), y = r.range(-0.95f, -0.10f);
            const CrystalFrame f = crystal_frame(normalize3(axis));
            const Vec3 side = f.u * std::cos(a) + f.v * std::sin(a);
            add_crystal(s, crystal_forms::quartz(g, 2.2f * g, 0.04f, r), c + f.axis * (y * l) + side * (0.95f * w), spin(crystal_frame(normalize3(f.axis + side * r.range(0.1f, 0.9f))), a), g, 2.2f * g, r.unit() < 0.5f ? 1U : 2U, r.range(0.7f, 1.2f));
        }
    };
    const struct { Vec3 c, axis; float w, l; } hero[]{{{-0.02f, -0.02f, 0.44f}, {0.25f, 0.40f, 0.85f}, 0.20f, 0.30f}, {{0.72f, -0.10f, 0.34f}, {-0.15f, 0.92f, 0.35f}, 0.20f, 0.36f}, {{-0.02f, -0.52f, 0.50f}, {0.0f, 0.85f, 0.50f}, 0.155f, 0.27f}, {{-0.56f, 0.10f, 0.26f}, {-0.45f, 0.75f, 0.45f}, 0.13f, 0.24f},
        {{-0.24f, 0.26f, 0.22f}, {0.05f, 0.90f, 0.40f}, 0.115f, 0.22f}, {{0.44f, -0.36f, 0.42f}, {0.55f, 0.35f, 0.75f}, 0.14f, 0.24f}, {{0.96f, -0.44f, 0.24f}, {0.45f, 0.80f, 0.35f}, 0.12f, 0.24f}, {{-0.42f, -0.66f, 0.38f}, {-0.30f, 0.15f, 0.90f}, 0.12f, 0.20f}, {{-0.74f, -0.40f, 0.30f}, {-0.20f, 0.90f, 0.35f}, 0.075f, 0.19f}, {{0.26f, -0.22f, 0.50f}, {0.85f, 0.25f, 0.55f}, 0.085f, 0.20f}};
    for (const auto& h : hero) { points.claim(h.c, h.w); point(h.c + r.dir() * 0.03f, h.axis + r.dir() * 0.1f, h.w * r.range(0.93f, 1.08f), h.l, 1U); }
    for (int i = 0; i < 260; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.n.z < -0.2f || length3(q.p - throne) < 0.36f) continue;
        const float w = r.size(0.032f, 0.135f, 1.2f);
        if (!points.claim(q.p, w)) continue;
        point(q.p + q.n * (0.9f * w), normalize3(q.n + Vec3{0.0f, 0.35f, 0.0f} + r.dir() * 0.45f), w, w * r.range(1.7f, 2.6f), r.unit() < 0.5f ? 1U : 2U);
    }
    for (int i = 0; i < 6000; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.y < -0.72f && r.unit() < 0.7f) continue;
        const float w = r.size(0.006f, 0.026f, 1.8f);
        add_crystal(s, crystal_forms::quartz(w, 1.8f * w, 0.05f, r), q.p + q.n * (0.8f * w), spin(crystal_frame(normalize3(q.n + r.dir() * 0.8f)), r.unit()), w, 1.8f * w, r.unit() < 0.45f ? 3U : 2U, r.range(0.75f, 1.2f));
    }
    crumbs(s, at, r, 12000, 0.005f, 0.018f, 3U, 4U, 0.35f, 1.0f, 3.0f);
    const CrystalFrame f = spin(crystal_frame(normalize3({-0.45f, 0.62f, 0.64f})), 0.55f); // two flat rhombs grown through each other
    add_crystal(s, crystal_forms::rhomb(0.250f, 0.60f, r), throne, f, 0.250f, 0.30f, 0U);
    add_crystal(s, crystal_forms::rhomb(0.215f, 0.60f, r), throne + Vec3{0.17f, -0.03f, 0.02f}, spin(f, 1.0472f), 0.215f, 0.28f, 0U, 0.85f);
    for (int i = 0; i < 40; ++i) {
        const float w = r.size(0.012f, 0.04f);
        add_crystal(s, crystal_forms::rhomb(w, 0.42f, r), throne + Vec3{r.range(-0.18f, 0.30f), -0.24f + r.range(-0.03f, 0.04f), 0.12f + r.range(-0.1f, 0.08f)}, spin(f, r.range(-0.1f, 0.1f)), w, w, 0U, 0.8f);
    }
    aim(s, {0.0f, 0.14f, 1.0f}, {0.0f, -0.12f, 0.0f}, 2.95f);
    studio_lights(s, 0.95f, 0.8f, 1.2f, 0.9f);
    light_face(s, f.axis, 0.30f, 1.5f);
    return s;
}

// Dark green dioptase, stubby prisms with stepped mirror faces, photographed on white
[[nodiscard]] inline SpecimenScene make_dioptase_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "dioptase";
    Random r{pcg_u32(seed ^ 0x2606U)};
    auto m = clear_material("dioptase", 1.655f, {0.008f, 0.17f, 0.11f});
    m.absorb_a = absorb({0.006f, 0.42f, 0.27f}, 0.155f);
    m.birefringence = 0.052f;
    m.abbe = 40.0f;
    m.cloud = {7.0f, 7.0f, 0.55f, 0.0f};
    m.roughness = 0.09f;
    m.relief = {0.0f, 1.0f, 0.035f, 9.0f};
    m.steps = {0.05f, 2.4f, 4.0f};
    m.veils = {5.0f, 0.45f, 0.32f, 0.0f};
    m.pits = {0.0f, 12.0f, 0.4f, 0.03f};
    auto white = rock_material("white crumbs", {0.76f, 0.72f, 0.66f}, {0.46f, 0.36f, 0.24f}, 9.0f, 0.8f, 0.4f);
    s.materials = {m, white};
    const auto stubby = [&](Vec3 c, Vec3 axis, float turn, float w, float l, int steps) {
        const CrystalFrame f = spin(crystal_frame(normalize3(axis)), turn);
        const float tone = r.range(0.8f, 1.2f);
        add_crystal(s, crystal_forms::rhomb_prism(w, l, 0.62f, r), c, f, w, l, 0U, tone);
        for (int k = 0; k < steps; ++k) { // overgrowths in step with the big one
            const float a = r.range(0.0f, 6.2831853f), g = w * r.range(0.22f, 0.62f), h = std::min(l * r.range(0.35f, 0.96f), 2.6f * g);
            add_crystal(s, crystal_forms::rhomb_prism(g, std::max(h, g), 0.62f, r), c + f.u * (std::cos(a) * (w - 0.80f * g)) + f.v * (std::sin(a) * (w - 0.80f * g)) + f.axis * (r.range(-0.8f, 0.8f) * std::max(0.0f, l - h)), f, g, std::max(h, g), 0U, tone);
        }
    };
    const struct { Vec3 c, axis; float turn, w, l; int steps; } big[]{{{0.66f, 0.24f, 0.05f}, {-0.02f, 1.0f, 0.42f}, 0.15f, 0.30f, 0.55f, 34}, {{-0.30f, 0.36f, -0.05f}, {0.92f, -0.22f, 0.42f}, 0.3f, 0.31f, 0.50f, 26}, {{-0.48f, 0.02f, 0.24f}, {-0.25f, 0.15f, 0.95f}, 0.1f, 0.22f, 0.28f, 8},
        {{0.18f, -0.22f, 0.22f}, {-0.28f, 0.95f, 0.30f}, 0.35f, 0.21f, 0.56f, 12}, {{-0.80f, -0.26f, 0.05f}, {0.65f, 0.55f, 0.50f}, 0.2f, 0.19f, 0.32f, 8}, {{-0.32f, -0.34f, 0.26f}, {-0.2f, 0.80f, 0.55f}, 0.5f, 0.16f, 0.24f, 6}, {{0.00f, -0.36f, 0.32f}, {0.1f, 0.85f, 0.50f}, 0.0f, 0.15f, 0.26f, 6},
        {{-0.30f, -0.60f, 0.12f}, {0.95f, 0.15f, 0.30f}, 0.2f, 0.19f, 0.36f, 12}, {{-0.80f, 0.12f, 0.0f}, {-0.35f, 0.85f, 0.35f}, 0.2f, 0.17f, 0.26f, 8}, {{0.46f, -0.02f, -0.18f}, {0.5f, 0.6f, 0.4f}, 0.4f, 0.24f, 0.36f, 6}, {{0.86f, -0.24f, -0.10f}, {0.35f, 0.80f, 0.40f}, 0.1f, 0.17f, 0.26f, 10}, {{0.05f, 0.04f, -0.12f}, {0.3f, 0.5f, 0.8f}, 0.2f, 0.30f, 0.34f, 4}};
    for (const auto& b : big) stubby(b.c + r.dir() * 0.02f, b.axis + r.dir() * 0.06f, b.turn, b.w * r.range(1.22f, 1.34f), 0.92f * b.l, b.steps);
    const std::size_t count = s.crystals.size();
    for (int i = 0; i < 220; ++i) {
        const SurfacePoint q = point_on(s.crystals[static_cast<std::size_t>(r.unit() * static_cast<float>(count))], r);
        if (fbm_3d(q.p * 2.0f, 3, seed + 3U) < 0.12f) continue;
        const float w = r.size(0.014f, 0.055f);
        stubby(q.p, q.n + r.dir() * 0.6f, r.unit(), w, w * r.range(1.1f, 1.8f), 0);
    }
    for (int i = 0; i < 3000; ++i) {
        const SurfacePoint q = point_on(s.crystals[static_cast<std::size_t>(r.unit() * static_cast<float>(count))], r);
        if (q.p.x > 0.35f || fbm_3d(q.p * 2.8f, 3, seed + 8U) < 0.30f) continue;
        const float w = r.size(0.005f, 0.026f, 2.0f);
        add_crystal(s, crystal_forms::grain(w, r, 10), q.p, crystal_frame(r.dir()), w, w, 1U, r.range(0.8f, 1.2f));
    }
    aim(s, {0.0f, 0.30f, 1.0f}, {0.02f, -0.12f, 0.0f}, 2.85f);
    studio_lights(s, 1.0f, 0.9f, 0.6f, 1.1f);
    light_face(s, normalize3({0.05f, 0.35f, 1.0f}), 0.16f, 2.2f);
    white_table(s, -0.86f, 0.35f);
    return s;
}

// Pale calcite dusted with tarnished chalcopyrite: gold, green, teal and violet glitter
[[nodiscard]] inline SpecimenScene make_glitter_calcite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "calcite with tarnished chalcopyrite";
    Random r{pcg_u32(seed ^ 0x2707U)};
    auto m = clear_material("calcite, pale pink", 1.658f, {0.74f, 0.62f, 0.60f});
    m.absorb_a = absorb({0.93f, 0.84f, 0.82f}, 0.50f);
    m.birefringence = -0.172f;
    m.abbe = 49.0f;
    m.cloud = {13.0f, 2.0f, 0.75f, 0.3f};
    m.roughness = 0.10f;
    m.relief = {0.0f, 1.0f, 0.05f, 8.0f};
    m.steps = {0.04f, 2.0f, 4.0f};
    const auto metal = [](const char* name, Vec3 base, float nm, float vary) {
        SpecimenMaterial g{};
        g.name = name;
        g.kind = OpticKind::Metal;
        g.base = base;
        g.base2 = base * 0.85f;
        g.roughness = 0.12f;
        g.film_nm = nm;
        g.film_vary = vary;
        g.film_ior = 2.6f;
        g.film_freq = 5.0f;
        g.edge_color = {1.0f, 0.95f, 0.85f};
        return g;
    };
    const Vec3 brass{0.72f, 0.50f, 0.17f}, tarnished{0.42f, 0.40f, 0.34f};
    auto white = rock_material("white crust", {0.78f, 0.70f, 0.66f}, {0.68f, 0.56f, 0.52f}, 4.0f, 0.8f, 0.4f);
    s.materials = {m, metal("chalcopyrite, gold", brass, 0.0f, 0.0f), metal("chalcopyrite, green to blue", tarnished, 204.0f, 24.0f), metal("chalcopyrite, copper to violet", tarnished, 132.0f, 34.0f), white};
    const auto block = [&](Vec3 c, Vec3 axis, float turn, float w, float l, int kind) {
        add_crystal(s, kind == 0 ? crystal_forms::scalenohedron(w, l, r) : (kind == 1 ? crystal_forms::rhomb(w * 0.80f, 0.71f, r) : crystal_forms::rhomb_prism(w, l, 0.44f, r)), c + r.dir() * 0.02f, spin(crystal_frame(normalize3(axis + r.dir() * 0.06f)), turn), w, l, 0U, r.range(0.85f, 1.15f));
    };
    const struct { Vec3 c, axis; float turn, w, l; int kind; } big[]{{{0.12f, 0.72f, 0.0f}, {0.02f, 1.0f, 0.08f}, 0.3f, 0.26f, 0.62f, 0}, {{0.24f, 0.22f, 0.18f}, {0.5f, 0.35f, 0.8f}, 0.5f, 0.36f, 0.36f, 1}, {{0.46f, 0.50f, 0.02f}, {0.75f, 0.5f, 0.5f}, 0.1f, 0.24f, 0.26f, 1}, {{-0.24f, 0.36f, 0.05f}, {-0.6f, 0.4f, 0.7f}, 0.2f, 0.18f, 0.24f, 2},
        {{-0.10f, 0.10f, -0.08f}, {0.1f, 1.0f, 0.2f}, 0.3f, 0.26f, 0.36f, 2}, {{0.74f, 0.52f, -0.06f}, {0.7f, 0.5f, 0.4f}, 0.2f, 0.15f, 0.22f, 2}, {{-0.62f, 0.02f, 0.02f}, {0.42f, 0.90f, 0.10f}, 0.4f, 0.25f, 0.44f, 0}, {{-0.82f, -0.26f, 0.0f}, {-0.2f, 0.8f, 0.6f}, 0.1f, 0.24f, 0.32f, 2}, {{-0.50f, -0.36f, 0.22f}, {0.2f, 0.3f, 0.9f}, 0.6f, 0.26f, 0.28f, 1},
        {{-0.10f, -0.32f, 0.20f}, {-0.5f, 0.6f, 0.6f}, 0.3f, 0.24f, 0.26f, 1}, {{0.44f, -0.16f, 0.06f}, {0.6f, 0.8f, 0.2f}, 0.2f, 0.19f, 0.46f, 0}, {{0.30f, -0.72f, 0.16f}, {0.75f, 0.35f, 0.55f}, 0.4f, 0.40f, 0.42f, 1}, {{0.64f, -0.66f, 0.06f}, {0.85f, 0.20f, 0.4f}, 0.2f, 0.30f, 0.42f, 2}, {{-0.34f, -0.80f, 0.12f}, {0.1f, 0.6f, 0.8f}, 0.3f, 0.26f, 0.28f, 1}, {{-0.60f, -0.68f, -0.02f}, {-0.3f, 0.9f, 0.3f}, 0.1f, 0.18f, 0.34f, 2},
        {{0.10f, -0.36f, -0.10f}, {0.2f, 0.9f, 0.3f}, 0.2f, 0.34f, 0.40f, 2}, {{0.98f, -0.60f, -0.04f}, {0.9f, 0.35f, 0.2f}, 0.1f, 0.11f, 0.20f, 2}};
    for (const auto& b : big) block(b.c, b.axis, b.turn, b.w, b.l, b.kind);
    const std::size_t blocks = s.crystals.size();
    const Vec3 wind = normalize3({-0.10f, 0.72f, 0.60f}); // the grains settled from this side
    for (std::size_t i = 0; i < blocks; ++i) {
        for (std::size_t q = 0; q < s.crystals[i].form.size(); ++q) {
            const SpecimenCrystal c = s.crystals[i];
            const Vec3 n = c.frame.to_world(c.form[q].n);
            if (n.z < -0.15f) continue;
            const float dose = dot3(n, wind) > 0.52f + r.range(-0.12f, 0.12f) ? 1.0f : (r.unit() < 0.35f ? 0.25f : 0.04f);
            const float reach = std::max(c.half_width, c.half_length) * 3.0f;
            const int tries = static_cast<int>(17000.0f * reach * reach * dose);
            const bool warm = c.center.x < 0.05f && c.center.y < 0.25f;
            for (int k = 0; k < tries; ++k) {
                SurfacePoint p{};
                if (!on_face(c, q, r, p)) continue;
                const float thin = fbm_3d(p.p * 2.6f, 3, seed + 60U); // grains thin out in soft clouds
                if (dose < 1.0f ? thin < r.range(-0.4f, 0.4f) : thin < r.range(-0.75f, -0.15f)) continue;
                const float w = r.size(0.0042f, 0.0105f, 1.5f), tint = fbm_3d(p.p * 1.7f, 2, seed + 61U) + r.range(-0.18f, 0.18f);
                const std::uint32_t mat = warm ? (tint > -0.05f ? 1U : 3U) : (tint > 0.30f ? 1U : (tint < -0.42f ? 3U : 2U));
                add_crystal(s, crystal_forms::octahedron(w * 1.35f, 0.72f, r), p.p + p.n * (0.25f * w), spin(crystal_frame(r.dir()), r.unit()), w, w, mat, r.range(0.7f, 1.3f));
            }
        }
    }
    for (int i = 0; i < 700; ++i) {
        const SurfacePoint q = point_on(s.crystals[static_cast<std::size_t>(r.unit() * static_cast<float>(blocks))], r);
        if (q.n.y > -0.1f || fbm_3d(q.p * 2.5f, 2, 8U) < 0.05f) continue;
        const float w = r.size(0.010f, 0.035f);
        add_crystal(s, crystal_forms::grain(w, r, 10), q.p, crystal_frame(r.dir()), w, w, 4U);
    }
    aim(s, {0.0f, 0.08f, 1.0f}, {0.02f, 0.03f, 0.0f}, 2.85f);
    studio_lights(s, 0.75f, 0.9f, 0.9f, 0.8f);
    light_face(s, normalize3({-0.05f, 0.25f, 1.0f}), 0.12f, 2.0f);
    s.floor_y = -1.10f;
    s.floor_reflect = 0.35f;
    return s;
}

// Long striated colourless prisms with red dust, and many small glassy crystals on dark rock
[[nodiscard]] inline SpecimenScene make_dusted_prisms_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "colourless prisms with red dust";
    Random r{pcg_u32(seed ^ 0x2808U)};
    auto milk = clear_material("prisms, milky and dusted", 1.633f, {0.74f, 0.56f, 0.54f});
    milk.absorb_a = absorb({0.90f, 0.66f, 0.63f}, 0.40f);
    milk.birefringence = 0.006f;
    milk.abbe = 55.0f;
    milk.cloud = {6.0f, 2.2f, 0.50f, 0.0f};
    milk.line_strength = 0.13f;
    milk.line_freq = 85.0f;
    milk.roughness = 0.07f;
    milk.pits = {0.0f, 12.0f, 0.4f, 1.0f};
    milk.stain = {0.17f, 0.030f, 0.018f};
    milk.veils = {4.0f, 0.4f, 0.3f, 1.0f};
    auto glass = clear_material("small glassy crystals", 1.633f, {0.72f, 0.64f, 0.60f});
    glass.absorb_a = absorb({0.90f, 0.74f, 0.70f}, 0.35f);
    glass.birefringence = 0.006f;
    glass.abbe = 55.0f;
    glass.roughness = 0.025f;
    glass.pits = {0.0f, 12.0f, 0.4f, 0.30f};
    glass.stain = milk.stain;
    glass.veils = {3.0f, 0.6f, 0.3f, 0.0f};
    glass.needles = {0.0f, 0.0f, 0.0f, 0.4f};
    auto rock = rock_material("dark sparkling rock", {0.050f, 0.026f, 0.022f}, {0.13f, 0.070f, 0.060f}, 7.0f, 1.6f, 0.25f);
    rock.sparkle = 6.0f;
    rock.sparkle_share = 0.10f;
    rock.sparkle_freq = 70.0f;
    s.materials = {milk, glass, rock};
    const std::uint32_t sd = seed + 5U;
    set_host(s, [sd](Vec3 p) { return 0.8f * (ellipsoid(p, {0.0f, -0.62f, 0.0f}, {1.16f, 0.17f, 0.46f}) + 0.10f * fbm_3d(p * 4.0f, 4, sd)); }, {-1.4f, -1.0f, -0.7f}, {1.4f, -0.25f, 0.7f}, 0.026f, 2U);
    const auto prism = [&](Vec3 foot, Vec3 to, float w, std::uint32_t mat, int side) {
        const Vec3 e = to - foot;
        const float l = 0.5f * length3(e);
        const CrystalFrame f = spin(crystal_frame(normalize3(e)), r.range(0.0f, 3.0f));
        add_crystal(s, crystal_forms::topaz(w, l, r), foot + e * 0.5f, f, w, l, mat, r.range(0.85f, 1.15f));
        for (int k = 0; k < side; ++k) { // thinner rods along the big one give the ribbed outline
            const float a = r.range(0.0f, 6.28f), g = w * r.range(0.14f, 0.42f), h = l * r.range(0.45f, 0.97f);
            add_crystal(s, crystal_forms::topaz(g, h, r), foot + e * 0.5f + (f.u * std::cos(a) + f.v * std::sin(a) * 0.70f) * (0.86f * w) + f.axis * ((l - h) * r.range(-1.0f, 0.95f)), f, g, h, mat);
        }
    };
    prism({-0.93f, -0.55f, 0.10f}, {-0.46f, 0.48f, 0.10f}, 0.165f, 0U, 16);
    prism({0.62f, -0.46f, 0.12f}, {1.02f, 0.24f, 0.10f}, 0.165f, 0U, 12);
    prism({-0.16f, 0.10f, 0.12f}, {0.50f, 0.36f, 0.10f}, 0.105f, 0U, 10);
    prism({0.12f, 0.12f, -0.05f}, {0.08f, 0.62f, -0.05f}, 0.075f, 0U, 6);
    prism({0.16f, 0.16f, -0.10f}, {0.40f, 0.50f, -0.05f}, 0.085f, 0U, 6);
    prism({0.28f, -0.10f, 0.0f}, {0.62f, 0.40f, 0.0f}, 0.080f, 0U, 6);
    prism({0.02f, -0.12f, 0.20f}, {0.42f, 0.02f, 0.25f}, 0.050f, 0U, 5);
    prism({-0.02f, -0.24f, 0.30f}, {-0.28f, -0.16f, 0.42f}, 0.085f, 0U, 8);
    prism({0.70f, -0.42f, 0.0f}, {1.02f, -0.36f, 0.05f}, 0.045f, 0U, 4);
    const auto stubby = [&](Vec3 c, float w, std::uint32_t mat) {
        const float l = w * r.range(0.95f, 1.6f);
        add_crystal(s, r.unit() < 0.5f ? crystal_forms::topaz(w, l, r) : crystal_forms::grain(w * 1.12f, r, 13), c, spin(crystal_frame(r.dir()), r.unit()), w, l, mat, r.range(0.8f, 1.15f));
    };
    Crowd crowd{0.70f};
    for (int i = 0; i < 1600; ++i) { // the heap in the middle
        const float x = r.range(-0.62f, 1.05f), h = 0.52f * std::exp(-std::pow((x - 0.16f) / 0.48f, 2.0f)), z = r.range(-0.30f, 0.38f);
        const Vec3 p{x, -0.50f + h * r.unit() * (1.0f - 0.8f * std::abs(z)), z};
        const float w = r.size(0.030f, 0.105f, 1.2f);
        if (crowd.claim(p, w)) stubby(p, w, 1U);
    }
    const auto knot = [&](Vec3 c, Vec3 reach, int n) { for (int i = 0; i < n; ++i) stubby(c + r.dir() * reach * r.unit(), r.range(0.04f, 0.085f), 1U); };
    knot({-0.06f, 0.36f, 0.05f}, {0.15f, 0.12f, 0.1f}, 26);
    knot({0.70f, 0.22f, 0.10f}, {0.15f, 0.22f, 0.1f}, 34);
    knot({0.48f, 0.08f, 0.20f}, {0.10f, 0.16f, 0.1f}, 14);
    knot({0.86f, 0.02f, 0.26f}, {0.12f, 0.12f, 0.06f}, 9);
    knot({0.98f, -0.48f, 0.20f}, {0.16f, 0.10f, 0.1f}, 12);
    knot({-0.92f, -0.54f, 0.14f}, {0.14f, 0.07f, 0.1f}, 14);
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 340; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.n.y < -0.5f) continue;
        const float w = r.size(0.012f, 0.045f), l = w * r.range(1.5f, 5.0f);
        add_crystal(s, crystal_forms::topaz(w, l, r), q.p + q.n * (0.6f * l), spin(crystal_frame(normalize3(q.n + r.dir() * 0.8f)), r.unit()), w, l, r.unit() < 0.4f ? 0U : 1U);
    }
    crumbs(s, at, r, 9000, 0.004f, 0.016f, 2U, 1U, 0.12f);
    aim(s, {0.0f, 0.10f, 1.0f}, {0.02f, -0.06f, 0.0f}, 2.85f);
    studio_lights(s, 0.75f, 0.55f, 0.55f, 0.75f);
    return s;
}

// Rusty laths of goethite that replaced an older bladed mineral
[[nodiscard]] inline SpecimenScene make_goethite_blades_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "goethite blades";
    Random r{pcg_u32(seed ^ 0x2909U)};
    auto ochre = rock_material("goethite, ochre", {0.56f, 0.29f, 0.065f}, {0.20f, 0.10f, 0.040f}, 5.0f, 0.35f, 0.55f);
    ochre.diffuse_rough = 1.0f;
    ochre.line_strength = 0.85f;
    ochre.line_freq = 85.0f;
    ochre.relief = {0.0f, 1.0f, 0.35f, 30.0f};
    ochre.stain = {0.032f, 0.026f, 0.026f};
    ochre.stain_amount = 0.85f;
    auto dull = ochre;
    dull.name = "goethite, grey-brown";
    dull.base = {0.34f, 0.22f, 0.11f};
    dull.base2 = {0.105f, 0.072f, 0.045f};
    dull.stain_amount = 0.90f;
    auto black = rock_material("black crumbs", {0.022f, 0.022f, 0.026f}, {0.060f, 0.055f, 0.055f}, 7.0f, 1.8f, 0.25f);
    auto white = rock_material("white crumbs", {0.74f, 0.65f, 0.56f}, {0.60f, 0.42f, 0.26f}, 7.0f, 0.6f, 0.5f);
    auto rust = rock_material("orange crumbs", {0.58f, 0.27f, 0.045f}, {0.42f, 0.15f, 0.025f}, 6.0f, 0.3f, 0.6f);
    s.materials = {ochre, dull, black, white, rust};
    std::vector<Vec3> joints;
    const auto lath = [&](Vec3 a, Vec3 b, float w) {
        const Vec3 e = b - a;
        const float l = 0.5f * length3(e), t = w * r.range(0.28f, 0.50f);
        const Vec3 y = normalize3(e), face = normalize3(Vec3{r.range(-0.75f, 0.75f), r.range(-0.3f, 0.3f), 1.0f});
        const Vec3 z = normalize3(face - y * dot3(face, y)), x = cross3(y, z);
        const std::uint32_t mat = r.unit() < 0.52f + 0.4f * a.x ? 0U : 1U;
        const float tone = r.range(0.75f, 1.25f);
        const auto pointed = [&](float g, float d, float h) { // a blade that narrows to a tip at its free end
            CrystalForm f = crystal_forms::blade(g, d, h, r);
            for (const float side : {-1.0f, 1.0f}) { const float a2 = r.range(0.28f, 0.42f); f.push_back({normalize3({side * std::cos(a2), std::sin(a2), 0.0f}), std::sin(a2) * h + std::cos(a2) * g * r.range(0.0f, 0.30f)}); }
            return f;
        };
        add_crystal(s, pointed(w, t, l), (a + b) * 0.5f, CrystalFrame{x, y, z}, w, l, mat, tone);
        for (int k = 0; k < 9; ++k) { // splinters: each lath is a bundle of fibres of uneven length
            const float g = w * r.range(0.10f, 0.34f), h = l * r.range(0.40f, 0.995f);
            add_crystal(s, pointed(g, t * r.range(0.7f, 1.35f), h), (a + b) * 0.5f + x * (r.range(-0.95f, 0.95f) * (w - 0.6f * g)) + y * ((l - h) * r.range(-1.0f, 0.75f)) + z * (t * r.range(-0.2f, 0.25f)), CrystalFrame{x, y, z}, g, h, mat, tone * r.range(0.70f, 1.25f));
        }
        joints.push_back(a);
    };
    const auto fan = [&](Vec3 c, float from, float to, float lmin, float lmax, int n, float depth, float wmax) {
        for (int i = 0; i < n; ++i) {
            const float a = std::lerp(from, to, (static_cast<float>(i) + r.range(0.1f, 0.9f)) / static_cast<float>(n)) * 0.0174533f, l = r.range(lmin, lmax);
            const Vec3 d = normalize3({std::cos(a), std::sin(a), r.range(-depth, depth)});
            lath(c + d * r.range(0.0f, 0.06f) + r.dir() * 0.03f, c + d * l, r.range(0.55f, 1.0f) * wmax);
        }
    };
    fan({0.12f, -1.02f, 0.02f}, 58.0f, 143.0f, 0.65f, 1.05f, 22, 0.16f, 0.080f);
    fan({0.20f, -0.95f, -0.10f}, 48.0f, 72.0f, 1.2f, 1.45f, 4, 0.12f, 0.075f);
    fan({0.50f, -0.20f, 0.05f}, 58.0f, 112.0f, 0.70f, 1.45f, 14, 0.14f, 0.070f);
    fan({0.36f, -0.32f, 0.12f}, 80.0f, 132.0f, 0.50f, 1.10f, 13, 0.18f, 0.070f);
    fan({0.62f, -0.88f, 0.10f}, 30.0f, 120.0f, 0.22f, 0.48f, 10, 0.4f, 0.060f);
    fan({0.40f, -0.34f, 0.16f}, 168.0f, 205.0f, 0.60f, 0.85f, 5, 0.15f, 0.075f);
    fan({-1.10f, 0.05f, 0.02f}, -10.0f, 20.0f, 0.70f, 1.25f, 10, 0.12f, 0.070f);
    fan({-0.55f, -0.40f, 0.06f}, 20.0f, 130.0f, 0.55f, 0.95f, 13, 0.22f, 0.060f);
    fan({-1.02f, -0.30f, 0.0f}, -40.0f, 75.0f, 0.22f, 0.50f, 12, 0.35f, 0.052f);
    for (int i = 0; i < 2600; ++i) { // crumbs collect where the laths meet
        const Vec3 c = joints[static_cast<std::size_t>(r.unit() * static_cast<float>(joints.size()))];
        const Vec3 p = c + r.dir() * (0.24f * r.unit()) * Vec3{1.3f, 0.8f, 0.5f};
        const float w = r.size(0.006f, 0.034f, 2.0f), pick = fbm_3d(p * 3.0f, 3, seed + 90U) + r.range(-0.15f, 0.15f);
        add_crystal(s, crystal_forms::grain(w, r, 9), p, crystal_frame(r.dir()), w, w, pick < -0.05f ? 2U : (pick < 0.20f ? 4U : (pick < 0.34f ? 0U : 3U)), r.range(0.75f, 1.25f));
    }
    aim(s, {0.0f, 0.06f, 1.0f}, {-0.05f, 0.03f, 0.0f}, 2.80f);
    studio_lights(s, 1.0f, 0.8f, 0.8f, 1.0f);
    s.exposure = 1.35f;
    return s;
}

// One big olivine crystal seen close: frosted roof faces and a lime-green glow inside
[[nodiscard]] inline SpecimenScene make_peridot_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "peridot";
    Random r{pcg_u32(seed ^ 0x2A0AU)};
    auto m = clear_material("peridot", 1.668f, {0.22f, 0.40f, 0.045f});
    m.absorb_a = absorb({0.32f, 0.56f, 0.010f}, 0.80f);
    m.birefringence = 0.036f;
    m.abbe = 52.0f;
    m.pleochroism = {1.25f, 0.92f, 1.0f};
    m.cloud = {2.2f, 2.0f, 0.60f, 0.0f};
    m.roughness = 0.20f;
    m.relief = {0.05f, 9.0f, 0.24f, 24.0f};
    m.steps = {0.13f, 4.0f, 6.0f};
    m.pits = {0.25f, 22.0f, 0.5f, 0.02f};
    m.veils = {5.0f, 0.8f, 0.28f, 0.0f};
    auto tan = rock_material("tan matrix", {0.52f, 0.33f, 0.19f}, {0.66f, 0.50f, 0.36f}, 3.0f, 0.7f, 0.45f);
    s.materials = {m, tan};
    using crystal_forms::around;
    CrystalForm f{{{0, -1, 0}, 1.7f}};
    const float rad = 0.0174533f;
    for (const float side : {-1.0f, 1.0f}) {
        f.push_back({around((90.0f + side * 41.0f) * rad), 0.62f * r.range(0.97f, 1.03f)});          // front faces
        f.push_back({around((270.0f + side * 41.0f) * rad), 0.60f});
        f.push_back({around(side > 0.0f ? 3.14159f : 0.0f), 0.80f * r.range(0.98f, 1.02f)});         // sides
        f.push_back({normalize3({0.50f * side, 0.86f, 0.40f}), 0.905f});                             // roof
        f.push_back({normalize3({0.50f * side, 0.86f, -0.40f}), 0.905f});
        f.push_back({normalize3({side, 0.62f, 0.0f}), 1.03f});
    }
    add_crystal(s, f, {0.0f, 0.0f, 0.0f}, frame_from({0.02f, 1.0f, 0.02f}, {1.0f, 0.0f, r.range(-0.10f, 0.02f)}), 0.8f, 1.2f, 0U);
    add_crystal(s, crystal_forms::topaz(0.30f, 0.72f, r), {-0.42f, -1.10f, 0.44f}, spin(crystal_frame(normalize3({-0.10f, 1.0f, 0.05f})), 0.9f), 0.30f, 0.72f, 0U, 1.1f);
    add_crystal(s, crystal_forms::topaz(0.24f, 0.62f, r), {0.66f, -1.25f, 0.18f}, spin(crystal_frame(normalize3({0.22f, 1.0f, 0.0f})), 0.4f), 0.24f, 0.62f, 0U, 1.4f);
    const Lump lump{{0.34f, 0.72f, 0.45f}, 0.10f, 3.0f, 6, seed + 4U};
    set_host(s, [lump](Vec3 p) { return lump(p - Vec3{-0.74f, -1.15f, 0.05f}); }, {-1.35f, -2.0f, -0.6f}, {-0.2f, -0.2f, 0.7f}, 0.022f, 1U);
    aim(s, {0.0f, 0.05f, 1.0f}, {0.02f, -0.02f, 0.0f}, 2.55f);
    studio_lights(s, 0.85f, 0.55f, 0.35f, 0.9f);
    s.lights.push_back({normalize3({0.30f, -0.30f, -1.0f}), 0.13f, 0.13f, {18.0f, 18.0f, 17.0f}, 0.4f}); // spot from behind makes the inside glow
    light_face(s, around(49.0f * rad), 0.24f, 1.7f);
    s.exposure = 1.1f;
    return s;
}

// A single tall brown tourmaline with amber light inside, on white
[[nodiscard]] inline SpecimenScene make_brown_tourmaline_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "brown tourmaline";
    Random r{pcg_u32(seed ^ 0x2B0BU)};
    auto m = clear_material("tourmaline, brown", 1.640f, {0.13f, 0.050f, 0.022f});
    m.zone = ZoneMode::AlongAxis;
    m.absorb_a = absorb({0.62f, 0.26f, 0.22f}, 0.50f);
    m.absorb_b = absorb({0.46f, 0.18f, 0.030f}, 0.42f);
    m.absorb_c = absorb({0.13f, 0.045f, 0.014f}, 0.36f);
    m.zones = {-0.62f, 0.38f, 0.28f, 0.30f};
    m.birefringence = -0.021f;
    m.abbe = 46.0f;
    m.pleochroism = {0.55f, 0.60f, 0.70f};
    m.cloud = {2.0f, 6.0f, 0.45f, 0.0f};
    m.line_strength = 0.24f;
    m.line_freq = 58.0f;
    m.roughness = 0.07f;
    m.relief = {0.0f, 1.0f, 0.12f, 10.0f};
    m.veils = {16.0f, 1.0f, 0.34f, 1.0f};
    m.needles = {0.0f, 0.0f, 0.0f, 0.7f};
    m.pits = {0.05f, 20.0f, 0.4f, 0.02f};
    s.materials = {m};
    const float w = r.range(0.47f, 0.50f);
    CrystalForm f = crystal_forms::tourmaline(w, 1.25f, r, false);
    f[0] = {normalize3({0.10f, -1.0f, 0.0f}), 1.22f};
    const CrystalFrame main = spin(crystal_frame({0.0f, 1.0f, 0.0f}), r.range(0.45f, 0.60f));
    add_crystal(s, f, {0.0f, 0.0f, 0.0f}, main, w, 1.25f, 0U);
    for (int i = 0; i < 46; ++i) { // ribs: narrow crystals in step with the main one
        const float a = r.range(0.0f, 6.2831853f), g = r.size(0.020f, 0.085f, 1.2f), h = 1.25f * r.range(0.55f, 0.965f);
        const Vec3 out = main.u * std::cos(a) + main.v * std::sin(a);
        add_crystal(s, crystal_forms::tourmaline(g, h, r, true), out * (0.875f * w - 0.72f * g) + Vec3{0.0f, -(1.25f - h) * r.unit(), 0.0f}, main, g, h, 0U);
    }
    aim(s, {0.0f, 0.13f, 1.0f}, {0.0f, 0.0f, 0.0f}, 2.80f);
    studio_lights(s, 0.55f, 0.9f, 1.0f, 0.7f);
    s.lights.push_back({normalize3({-0.75f, 0.10f, 0.75f}), 0.14f, 0.9f, {2.6f, 2.7f, 2.9f}, 0.3f}); // tall strip draws the grey streaks
    s.lights.push_back({normalize3({0.25f, 0.05f, -1.0f}), 0.10f, 0.45f, {30.0f, 29.0f, 27.0f}, 0.5f});
    white_table(s, -6.0f, 0.10f);
    return s;
}

// A single tall pale spodumene: striated, clear above, milky and rust-stained below
[[nodiscard]] inline SpecimenScene make_spodumene_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "spodumene";
    Random r{pcg_u32(seed ^ 0x2C0CU)};
    auto m = clear_material("spodumene, clear", 1.662f, {0.66f, 0.68f, 0.50f});
    m.absorb_a = absorb({0.86f, 0.88f, 0.62f}, 1.1f);
    m.birefringence = 0.016f;
    m.abbe = 50.0f;
    m.pleochroism = {1.6f, 0.9f, 1.3f};
    m.cloud = {0.5f, 3.0f, 0.5f, 0.0f};
    m.line_strength = 0.42f;
    m.line_freq = 62.0f;
    m.roughness = 0.055f;
    m.relief = {0.0f, 1.0f, 0.06f, 8.0f};
    m.veils = {6.0f, 0.65f, 0.26f, 0.0f};
    m.needles = {0.0f, 0.0f, 0.0f, 0.2f};
    m.pits = {0.06f, 16.0f, 0.3f, 0.02f};
    auto milk = m;
    milk.name = "spodumene, milky foot";
    milk.base = milk.base2 = {0.66f, 0.62f, 0.44f};
    milk.absorb_a = absorb({0.90f, 0.86f, 0.60f}, 0.8f);
    milk.cloud = {5.0f, 1.6f, 0.95f, 0.3f};
    milk.line_strength = 0.10f;
    milk.roughness = 0.14f;
    milk.stain = {0.36f, 0.12f, 0.02f};
    milk.stain_amount = 0.05f;
    auto haze = milk;
    haze.name = "spodumene, thin haze";
    haze.cloud = {2.2f, 2.0f, 0.80f, 0.0f};
    haze.line_strength = 0.36f;
    haze.stain_amount = 0.0f;
    auto rust = rock_material("iron stain", {0.40f, 0.15f, 0.025f}, {0.15f, 0.050f, 0.012f}, 9.0f, 0.4f, 0.5f);
    s.materials = {m, milk, haze, rust};
    const CrystalFrame up = frame_from({0.0f, 1.0f, 0.03f}, {1.0f, 0.0f, r.range(-0.20f, -0.12f)});
    const auto slab = [&](float left, float right, float t) { // the shared cross-section
        CrystalForm f{{{1, 0, 0}, right}, {{-1, 0, 0}, left}, {{0, 0, 1}, t}, {{0, 0, -1}, t}};
        f.push_back({normalize3({-0.80f, 0.0f, 0.60f}), 0.80f * left + 0.60f * t - 0.10f});
        f.push_back({normalize3({0.80f, 0.0f, 0.60f}), 0.80f * right + 0.60f * t - 0.045f});
        f.push_back({normalize3({0.80f, 0.0f, -0.60f}), 0.80f * right + 0.60f * t - 0.10f});
        return f;
    };
    const auto cut = [](CrystalForm& f, Vec3 n, Vec3 through) { n = normalize3(n); f.push_back({n, dot3(n, through)}); };
    CrystalForm top = slab(0.62f, 0.64f, 0.30f);
    cut(top, {-0.74f, 0.66f, 0.10f}, {-0.02f, 1.00f, 0.0f}); // long left slope
    cut(top, {-0.60f, 0.66f, 0.50f}, {-0.16f, 0.94f, 0.14f});
    cut(top, {0.62f, 0.80f, 0.05f}, {0.16f, 1.12f, 0.0f});
    cut(top, {0.86f, 0.46f, 0.18f}, {0.50f, 0.78f, 0.1f});
    cut(top, {0.10f, 0.62f, 0.78f}, {0.16f, 0.93f, 0.16f}); // small dark front face
    cut(top, {-0.60f, -0.80f, 0.0f}, {-0.62f, -0.30f, 0.0f});
    CrystalForm mid = top;
    cut(top, {0.10f, -1.0f, 0.10f}, {0.0f, -0.18f, 0.0f});
    cut(mid, {-0.08f, 1.0f, 0.10f}, {0.0f, -0.12f, 0.0f});
    cut(mid, {0.06f, -1.0f, 0.10f}, {0.0f, -0.44f, 0.0f});
    CrystalForm low = slab(0.62f, 0.64f, 0.295f), foot = slab(0.22f, 0.61f, 0.27f);
    cut(low, {-0.60f, -0.80f, 0.0f}, {-0.62f, -0.30f, 0.0f});
    cut(low, {-0.04f, 1.0f, 0.15f}, {0.0f, -0.40f, 0.0f});
    cut(low, {0.05f, -1.0f, 0.0f}, {0.0f, -0.72f, 0.0f});
    cut(foot, {0.0f, 1.0f, 0.0f}, {0.0f, -0.60f, 0.0f});
    cut(foot, {-0.32f, -0.95f, 0.0f}, {0.0f, -1.12f, 0.0f});
    cut(foot, {0.45f, -0.90f, 0.0f}, {0.42f, -1.16f, 0.0f});
    add_crystal(s, top, {}, up, 0.62f, 1.1f, 0U);
    add_crystal(s, mid, {}, up, 0.62f, 1.1f, 2U);
    add_crystal(s, low, {}, up, 0.62f, 1.1f, 1U);
    add_crystal(s, foot, {}, up, 0.62f, 1.1f, 1U);
    for (int i = 0; i < 90; ++i) { // ribs: narrow crystals in step with the main one, so light runs in vertical streaks
        const float x = r.range(-0.42f, 0.50f), w = r.size(0.007f, 0.036f, 1.3f), roof = 0.70f - 0.75f * std::max(0.0f, -x - 0.02f) - 0.5f * std::max(0.0f, x - 0.25f);
        const float hi = roof - 0.35f * std::pow(r.unit(), 2.0f), lo = r.range(-0.42f, -0.15f), side = r.unit() < 0.7f ? 1.0f : -1.0f;
        add_crystal(s, crystal_forms::topaz(w, 0.5f * (hi - lo), r), up.to_world({x, 0.5f * (hi + lo), side * (0.300f - 0.55f * w)}), up, w, 0.5f * (hi - lo), 0U);
    }
    for (int i = 0; i < 90; ++i) { // splintery lower edge
        const float x = r.range(-0.20f, 0.58f), w = r.size(0.010f, 0.045f), h = r.range(0.06f, 0.20f);
        add_crystal(s, crystal_forms::blade(w, w * 0.7f, h, r), up.to_world({x, -1.03f - 0.12f * std::max(0.0f, x) + 0.05f * r.unit(), r.range(-0.24f, 0.24f)}), up, w, h, 1U);
    }
    for (int i = 0; i < 2600; ++i) {
        const float x = r.range(-0.20f, 0.60f), y = -1.24f + 0.34f * std::pow(r.unit(), 2.4f), w = r.size(0.0035f, 0.012f);
        if (fbm_3d({x * 9.0f, y * 2.0f, 0.0f}, 3, seed) < 0.02f) continue;
        const float edge = -1.12f + (x < 0.40f ? 0.33f * -std::max(0.0f, x) + 0.32f * std::max(0.0f, -x) : -0.13f);
        if (y < edge) continue;
        add_crystal(s, crystal_forms::blade(w, w * 0.4f, w * r.range(1.0f, 5.0f), r), up.to_world({x, y, 0.272f}), up, w, w, 3U, r.range(0.6f, 1.4f));
    }
    aim(s, {0.0f, 0.04f, 1.0f}, {0.0f, -0.07f, 0.0f}, 2.75f);
    studio_lights(s, 0.85f, 0.45f, 0.0f, 0.6f);
    s.lights[2] = {normalize3({-0.80f, 0.10f, -0.70f}), 0.16f, 0.8f, {4.2f, 4.2f, 4.0f}, 0.4f}; // side strip from behind; straight behind stays dark
    light_face(s, up.to_world(normalize3({-0.60f, 0.66f, 0.50f})), 0.30f, 1.0f, {1.0f, 0.97f, 0.93f});
    return s;
}

struct SpecimenMaker { const char* id; SpecimenScene (*make)(std::uint32_t); };
[[nodiscard]] inline std::vector<SpecimenMaker> all_specimens() {
    return {{"tourmaline", make_tourmaline_specimen}, {"red_stepped", make_red_stepped_specimen}, {"chrysocolla", make_chrysocolla_specimen}, {"vanadinite", make_vanadinite_specimen},
            {"pyromorphite", make_pyromorphite_specimen}, {"topaz", make_topaz_specimen}, {"corner_fluorite", make_corner_fluorite_specimen}, {"green_fluorite", make_green_fluorite_specimen},
            {"magenta_blades", make_magenta_blades_specimen}, {"pink_calcite", make_pink_calcite_specimen}, {"red_fluorite", make_red_fluorite_specimen}, {"clear_calcite", make_clear_calcite_specimen},
            {"hematite_plates", make_hematite_plates_specimen}, {"siderite_rosette", make_siderite_rosette_specimen}, {"fluorite_on_quartz", make_fluorite_on_quartz_specimen}, {"golden_calcite", make_golden_calcite_specimen},
            {"neptunite", make_neptunite_specimen}, {"pyrrhotite", make_pyrrhotite_specimen}, {"violet_fluorite", make_violet_fluorite_specimen}, {"rose_quartz", make_rose_quartz_specimen},
            {"malachite", make_malachite_specimen}, {"aquamarine", make_aquamarine_specimen}, {"azurite", make_azurite_specimen}, {"grape_chalcedony", make_grape_chalcedony_specimen},
            {"cinnabar", make_cinnabar_specimen}, {"dioptase", make_dioptase_specimen}, {"glitter_calcite", make_glitter_calcite_specimen}, {"dusted_prisms", make_dusted_prisms_specimen},
            {"goethite_blades", make_goethite_blades_specimen}, {"peridot", make_peridot_specimen}, {"brown_tourmaline", make_brown_tourmaline_specimen}, {"spodumene", make_spodumene_specimen},
            {"bismuth", make_bismuth_specimen}, {"gallium", make_gallium_specimen}, {"aura_quartz", make_aura_quartz_specimen}};
}

} // namespace dve::geo
