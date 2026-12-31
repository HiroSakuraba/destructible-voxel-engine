#pragma once
// ============================================================================
// DVE-ProceduralGeology — Grown-metal specimens (MIT)
// Included by mineral_specimen_library_2.hpp. Hopper bismuth under its oxide
// film, a gallium cluster and titanium-coated quartz. Bismuth is grown cell by
// cell; the other two are designed after photographs. docs/METAL_CRYSTALS.md
// ============================================================================

#include "dve/geology/bismuth_growth.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace dve::geo {
namespace specimen_detail {

[[nodiscard]] inline SpecimenMaterial film_metal(const char* name, Vec3 base, float nm, float ior, float vary, float freq, float rough = 0.09f) {
    SpecimenMaterial g{};
    g.name = name;
    g.kind = OpticKind::Metal;
    g.base = base;
    g.base2 = base * 0.92f;
    g.edge_color = {0.97f, 0.97f, 0.98f};
    g.roughness = rough;
    g.film_nm = nm;
    g.film_ior = ior;
    g.film_vary = vary;
    g.film_freq = freq;
    g.film_look = nm > 0.0f ? 0.85f : 0.0f;
    return g;
}

// Wide, soft lamps on a pale table: bare metal shows nothing but what it mirrors
inline void metal_lamps(SpecimenScene& s, float floor) {
    s.backdrop = Backdrop::Gradient;
    s.floor_y = floor;
    s.back_low = {0.52f, 0.505f, 0.47f};
    s.back_high = {0.22f, 0.225f, 0.23f};
    s.ambient = {0.060f, 0.065f, 0.075f};
    s.lights = {{normalize3({-0.75f, 0.75f, 0.30f}), 0.60f, 0.50f, Vec3{2.9f, 2.8f, 2.65f}, 0.55f}, {normalize3({0.95f, 0.40f, 0.20f}), 0.22f, 0.85f, Vec3{2.1f, 2.25f, 2.5f}, 0.45f},
                {normalize3({0.10f, 0.60f, -1.0f}), 1.10f, 0.34f, Vec3{2.1f, 2.1f, 2.15f}, 0.55f}, {normalize3({0.55f, 0.02f, 1.0f}), 0.36f, 0.42f, Vec3{0.80f, 0.83f, 0.90f}, 0.75f},
                {normalize3({-0.60f, -0.12f, 1.0f}), 0.32f, 0.34f, Vec3{0.62f, 0.60f, 0.58f}, 0.75f}, {normalize3({-1.0f, 0.15f, 0.20f}), 0.14f, 0.70f, Vec3{1.9f, 1.9f, 1.95f}, 0.40f}};
}

// A thin blade: flat sides, mitred where it meets the next one, worn along its upper edges
[[nodiscard]] inline CrystalForm blade_form(const BismuthBlade& b) {
    const float w = b.width, h = b.height, l = b.length, s = 1.0f;
    const auto plane = [](Vec3 n, float d) { const float k = 1.0f / length3(n); return FacePlane{n * k, d * k}; };
    CrystalForm f{plane({0, 0, -s}, w), plane({-w * b.wedge / l, 0, s}, w), plane({-h * b.slope / l, 1, s * b.roll}, h), plane({0, -1, 0}, h)};
    f.push_back(b.joint_a ? plane({-1, 0, s}, l - w) : plane({-1, 0, 0}, l));
    f.push_back(b.joint_b ? plane({1, 0, s}, l - w) : plane({1, 0, 0}, l));
    const float worn = 0.30f * std::min(w, h);
    f.push_back(plane({-(h * b.slope + w * b.wedge) / l, 1, s}, h + w - worn));
    f.push_back(plane({-h * b.slope / l, 1, -s}, h + w - worn));
    return f;
}

} // namespace specimen_detail

// Hopper bismuth, grown layer by layer (bismuth_growth.hpp). The oxide is thickest where the surface is oldest, deep in
// the pits, and thinnest on the last rims. That order gives silver, gold, pink, violet, teal and green.
[[nodiscard]] inline SpecimenScene make_bismuth_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "hopper bismuth";
    Random r{pcg_u32(seed ^ 0xB15U)};
    BismuthDials d{};
    d.seed = seed + 23U;
    const std::vector<BismuthBlade> blades = grow_bismuth(d);
    constexpr int kSteps = 20;
    const Vec3 metal{0.36f, 0.34f, 0.33f}; // about as much light as the oxide's own surface returns: the colours stay deep
    s.materials.push_back(film_metal("bismuth, last rims", {0.72f, 0.68f, 0.67f}, 118.0f, 2.7f, 26.0f, 2.2f, 0.13f));
    const auto nm = [](float t) { return t < 0.18f ? std::lerp(122.0f, 138.0f, t / 0.18f) : t < 0.40f ? std::lerp(138.0f, 156.0f, (t - 0.18f) / 0.22f) : t < 0.50f ? std::lerp(156.0f, 178.0f, (t - 0.40f) / 0.10f) : std::lerp(178.0f, 212.0f, (t - 0.50f) / 0.50f); };
    for (int i = 0; i < kSteps; ++i) s.materials.push_back(film_metal("bismuth oxide", metal, nm(static_cast<float>(i) / static_cast<float>(kSteps - 1)), 2.7f, 24.0f, 2.6f, 0.11f));
    for (auto& m : s.materials) m.film_streak = {24.0f, 3.2f, 95.0f, 9.0f};
    s.materials.front().film_streak = {8.0f, 3.2f, 60.0f, 5.0f};
    // The corner points up, the pit looks at the camera
    const CrystalFrame main = frame_from({0.10f, 0.34f, 1.0f}, {0.72f, -0.70f, 0.16f});
    const Vec3 middle{0.0f, 0.90f, 0.0f}, from = normalize3({-0.16f, 0.42f, 1.0f}), right = normalize3(cross3({0, 1, 0}, from)), above = cross3(from, right);
    Vec3 lo{9, 9, 9}, hi{-9, -9, -9};                      // as the camera sees it
    for (const auto& b : blades) for (const float e : {-1.0f, 1.0f}) {
        const Vec3 w = main.to_world(b.at + b.frame.u * (e * b.length)), p{dot3(w, right), dot3(w, above), dot3(w, from)};
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    const Vec3 mid = (lo + hi) * 0.5f, center = right * mid.x + above * mid.y + from * mid.z;
    for (auto b : blades) {
        if (b.inner < 0.0f) b.frame.u = b.frame.u * -1.0f, b.frame.v = b.frame.v * -1.0f, b.wedge = -b.wedge, b.slope = -b.slope, std::swap(b.joint_a, b.joint_b); // the pit lies on the +v side
        const float age = std::clamp(1.0f - b.born + r.range(-0.08f, 0.08f), 0.0f, 1.0f);
        const std::uint32_t film = b.rim ? 0U : 1U + static_cast<std::uint32_t>(age * static_cast<float>(kSteps - 1) + 0.5f);
        const CrystalFrame f{main.to_world(b.frame.u), main.to_world(b.frame.axis), main.to_world(b.frame.v)};
        add_crystal(s, blade_form(b), middle + main.to_world(b.at) - center, f, b.width, b.length, film, r.range(0.9f, 1.1f));
    }
    aim(s, from, middle, 1.10f * std::max(hi.y - lo.y, (hi.x - lo.x) / 1.2f));
    metal_lamps(s, 0.0f);
    s.back_low = {0.014f, 0.013f, 0.014f};
    s.back_high = {0.005f, 0.005f, 0.006f};
    s.ambient = {0.30f, 0.30f, 0.33f};                     // the colours show in what the faces mirror, so nothing there may be bright
    s.lights[0].color = {0.95f, 0.95f, 0.95f};             // the faces towards the camera mirror this one
    s.lights[1].color = {1.15f, 1.2f, 1.25f};
    s.lights.push_back({normalize3({0.10f, -0.85f, -0.45f}), 0.50f, 0.40f, Vec3{0.45f, 0.45f, 0.45f}, 0.6f});
    s.exposure = 1.75f;
    s.aperture = 0.015f;
    return s;
}

// Gallium grown from a melt: blocks with cut corners, terraces sunk into some faces, pits, and necks of frozen melt
[[nodiscard]] inline SpecimenScene make_gallium_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "gallium";
    Random r{pcg_u32(seed ^ 0x6AU)};
    s.materials = {film_metal("gallium", {0.76f, 0.79f, 0.83f}, 0.0f, 2.0f, 0.0f, 1.0f, 0.11f)};
    struct Plane { Vec3 n; float d; };
    struct Steps { bool on{false}; float rim{}, tread{}, rise{}, deep{}; };
    struct Block { Vec3 c, u[3]; float reach; std::vector<Plane> planes; std::array<Steps, 6> steps; };
    auto blocks = std::make_shared<std::vector<Block>>();
    const auto add = [&](Vec3 c, Vec3 h, const CrystalFrame& f, std::initializer_list<int> stepped) {
        Block b{c, {f.u, f.axis, f.v}, length3(h) + 0.12f, {}, {}};
        const float size[3]{h.x, h.y, h.z};
        for (int a = 0; a < 3; ++a)
            for (const float sign : {1.0f, -1.0f}) {
                Vec3 n{};
                (a == 0 ? n.x : a == 1 ? n.y : n.z) = sign;
                b.planes.push_back({n, size[a]});
            }
        const float least = std::min({h.x, h.y, h.z});
        for (const float sx : {1.0f, -1.0f})
            for (const float sz : {1.0f, -1.0f}) {
                b.planes.push_back({{0.0f, sx * 0.80f, sz * 0.60f}, (h.y * 0.80f + h.z * 0.60f) * r.range(0.80f, 0.97f) * 0.93f});
                b.planes.push_back({{sx * 0.64f, sz * 0.77f, 0.0f}, (h.x * 0.64f + h.y * 0.77f) * r.range(0.80f, 0.97f) * 0.90f});
            }
        for (const int k : stepped) b.steps[static_cast<std::size_t>(k)] = {true, r.range(0.06f, 0.11f) * std::min(1.0f, least * 3.5f), r.range(0.075f, 0.125f), r.range(0.04f, 0.075f), std::floor(r.range(2.0f, 4.99f))};
        blocks->push_back(std::move(b));
    };
    const auto turned = [&](Vec3 up, float a) { return spin(crystal_frame(normalize3(up)), a); };
    // position (y up), half sizes, lean, faces with terraces (0 +x, 2 +y, 4 +z)
    add({-1.05f, 0.52f, -0.05f}, {0.80f, 0.42f, 0.46f}, turned({-0.15f, 1.0f, -0.22f}, 0.35f), {4, 2});
    add({-0.10f, 0.82f, -0.12f}, {0.62f, 0.50f, 0.56f}, turned({0.40f, 1.0f, 0.38f}, -0.50f), {2});
    add({0.80f, 0.58f, 0.02f}, {0.66f, 0.46f, 0.50f}, turned({-0.30f, 1.0f, -0.20f}, 0.85f), {2, 4});
    add({-0.35f, 0.38f, 0.52f}, {0.52f, 0.34f, 0.36f}, turned({0.18f, 1.0f, 0.28f}, -0.15f), {4, 2});
    add({1.55f, 0.36f, -0.12f}, {0.46f, 0.32f, 0.34f}, turned({-0.20f, 1.0f, 0.45f}, 0.20f), {2});
    add({-1.85f, 0.34f, 0.02f}, {0.40f, 0.28f, 0.32f}, turned({0.45f, 1.0f, -0.30f}, 1.10f), {});
    add({0.38f, 0.55f, -0.62f}, {0.55f, 0.40f, 0.40f}, turned({0.10f, 1.0f, 0.12f}, 1.90f), {});
    for (int i = 0; i < 30; ++i) {
        const auto& b = (*blocks)[r.bits() % 7U];
        Vec3 d = r.dir();
        d.y = std::abs(d.y) * 0.6f - 0.1f;
        Vec3 p = b.c + Vec3{d.x * 0.62f, d.y * 0.48f, d.z * 0.50f} * r.range(0.8f, 1.05f);
        p.y = std::max(p.y, 0.12f);
        const float size = r.range(0.07f, 0.20f);
        const Vec3 h{size * r.range(0.7f, 1.4f), size * r.range(0.7f, 1.4f), size * r.range(0.7f, 1.4f)};
        const CrystalFrame f = i % 3 != 0 ? turned(r.dir(), r.range(0.0f, 6.28f)) : CrystalFrame{b.u[0], b.u[1], b.u[2]};
        if (size > 0.15f) add(p, h, f, {2}); else add(p, h, f, {});
    }
    const std::uint32_t grain = seed * 31U + 5U;
    const auto body = [blocks, grain](Vec3 p) {
        float whole = 9.0f;
        const float wav = fbm_3d(p * 6.0f, 2, grain), mid = fbm_3d(p * 19.0f, 2, grain + 1U), fine = fbm_3d(p * 55.0f, 2, grain + 2U);
        const float neck = 0.02f + 0.045f * clamp01(0.5f + 1.4f * fbm_3d(p * 4.0f, 2, grain + 3U));
        for (const Block& b : *blocks) {
            const Vec3 q = p - b.c;
            const float far = length3(q) - b.reach;
            if (far > neck && far > 0.0f) { whole = std::min(whole, far + 0.05f); continue; }
            const Vec3 l{dot3(q, b.u[0]), dot3(q, b.u[1]), dot3(q, b.u[2])};
            std::array<float, 16> face{};
            const std::size_t count = std::min(face.size(), b.planes.size());
            for (std::size_t k = 0; k < count; ++k) face[k] = dot3(l, b.planes[k].n) - b.planes[k].d;
            float d = -9.0f;
            for (std::size_t k = 0; k < count; ++k) {
                float g = face[k] + 0.004f * wav + 0.0012f * mid + 0.012f * std::max(0.0f, mid * 1.6f + fine - 1.05f);
                if (k < 6U && b.steps[k].on) {
                    const Steps& st = b.steps[k];
                    float t = 9.0f;
                    for (std::size_t j = 0; j < count; ++j)
                        if (j != k && j != (k ^ 1U)) t = std::min(t, -face[j] * (j % 3U == 0U ? 1.35f : 0.9f));
                    const float u = std::clamp((t - st.rim + 0.02f * wav) / st.tread, 0.0f, st.deep);
                    if (u > 0.0f) {
                        const float whole_steps = std::floor(u), part = u - whole_steps, a = clamp01(part / 0.16f);
                        g += st.rise * (whole_steps + a * a * (3.0f - 2.0f * a) + 0.10f * part);
                    }
                }
                d = std::max(d, g);
            }
            const float e = std::max(0.0f, neck - std::abs(whole - d)) / neck;
            whole = std::min(whole, d) - e * e * e * neck * 0.25f;
        }
        return std::max(whole, -p.y);
    };
    set_host(s, body, {-2.45f, -0.03f, -1.30f}, {2.25f, 1.62f, 1.20f}, 0.0115f, 0U);
    aim(s, {0.22f, 0.50f, 1.0f}, {-0.12f, 0.52f, 0.0f}, 3.95f);
    metal_lamps(s, -0.002f);
    s.ambient = {0.16f, 0.17f, 0.19f};
    s.exposure = 1.15f;
    s.aperture = 0.03f;
    return s;
}

// Titanium-coated ("aura") quartz: a druse of points on a mound, each mirroring the colours of a film a few hundred atoms thick
[[nodiscard]] inline SpecimenScene make_aura_quartz_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "titanium aura quartz";
    Random r{pcg_u32(seed ^ 0xA0AU)};
    const Vec3 titanium{0.30f, 0.29f, 0.30f};
    constexpr std::uint32_t kFilms = 6U;
    const float nm[kFilms]{105.0f, 122.0f, 172.0f, 190.0f, 215.0f, 62.0f};
    for (const float t : nm) s.materials.push_back(film_metal("titanium film on quartz", titanium, t, 2.4f, 55.0f, 1.6f, 0.035f));
    s.materials.push_back(film_metal("coated matrix", {0.45f, 0.33f, 0.14f}, 70.0f, 2.4f, 120.0f, 4.0f, 0.32f));
    const Vec3 mound{1.05f, 0.34f, 0.78f};
    const auto body = [mound, seed](Vec3 p) { return std::max(ellipsoid(p, {0.0f, 0.02f, 0.0f}, mound) + 0.07f * fbm_3d(p * 7.0f, 4, seed + 9U), -p.y); };
    set_host(s, body, {-1.2f, -0.02f, -0.95f}, {1.2f, 0.50f, 0.95f}, 0.022f, kFilms);
    const auto point = [&](Vec3 foot, Vec3 axis, float w, float l) {
        add_crystal(s, crystal_forms::quartz(w, l, 0.03f + 0.04f * r.unit(), r), foot + axis * (l * 0.55f), spin(crystal_frame(axis), r.range(0.0f, 6.28f)), w, l, r.bits() % kFilms, r.range(0.9f, 1.1f));
    };
    for (int i = 0; i < 13; ++i) { // the large points stand out of the middle
        const float a = static_cast<float>(i) * 2.39996f, k = std::sqrt((static_cast<float>(i) + 0.4f) / 13.0f) * 0.72f;
        const float x = k * std::cos(a), z = k * std::sin(a);
        const Vec3 foot{x * mound.x, mound.y * std::sqrt(std::max(0.0f, 1.0f - k * k)) * 0.8f, z * mound.z};
        point(foot, normalize3(Vec3{x * 0.75f, 1.0f, z * 0.7f} + r.dir() * 0.18f), r.range(0.11f, 0.20f) * (1.1f - 0.4f * k), r.range(0.24f, 0.55f) * (1.15f - 0.6f * k));
    }
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 520; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.y < 0.01f) continue;
        const float w = r.size(0.022f, 0.075f, 1.6f);
        point(q.p - q.n * 0.03f, normalize3(q.n + r.dir() * 0.55f), w, w * r.range(1.2f, 2.6f));
    }
    aim(s, {0.10f, 0.52f, 1.0f}, {0.0f, 0.48f, 0.0f}, 2.1f);
    metal_lamps(s, -0.002f);
    s.back_low = {0.55f, 0.55f, 0.56f};
    s.back_high = {0.30f, 0.30f, 0.32f};
    s.ambient = {0.46f, 0.46f, 0.50f};
    s.lights.push_back({normalize3({0.1f, 0.35f, 1.0f}), 0.9f, 0.8f, Vec3{1.3f, 1.3f, 1.3f}, 0.8f});
    s.exposure = 1.25f;
    s.aperture = 0.02f;
    return s;
}

} // namespace dve::geo
