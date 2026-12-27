#pragma once
// ============================================================================
// DVE-ProceduralGeology — The specimens (MIT)
// Included by mineral_specimens.hpp. Every generator takes a seed and gives a different
// arrangement of the same kind of specimen. Units are arbitrary; a specimen is about 2.5 across.
// ============================================================================

namespace dve::geo {
namespace specimen_detail {

inline void aim(SpecimenScene& s, Vec3 from, Vec3 target, float view_height, float distance = 9.0f) {
    s.target = target;
    s.eye = target + normalize3(from) * distance;
    s.view_height = view_height;
}

// Photographer's lights: a big soft key, a fill strip, one behind so clear crystals glow, one on top
inline void studio_lights(SpecimenScene& s, float key = 1.0f, float fill = 1.0f, float back = 1.0f, float top = 1.0f) {
    s.lights = {
        {normalize3({-0.62f, 0.62f, 0.55f}), 0.42f, 0.36f, Vec3{7.0f, 6.9f, 6.7f} * key, 0.18f},
        {normalize3({0.95f, 0.15f, 0.40f}), 0.22f, 0.70f, Vec3{4.2f, 4.3f, 4.6f} * fill, 0.25f},
        {normalize3({0.25f, 0.20f, -1.0f}), 0.80f, 0.55f, Vec3{5.0f, 5.0f, 5.0f} * back, 0.40f},
        {normalize3({0.10f, 1.0f, 0.10f}), 0.55f, 0.45f, Vec3{5.0f, 5.0f, 5.1f} * top, 0.30f},
    };
}

// A softbox placed where one flat face mirrors it into the camera, as photographers do to show a face off
inline void light_face(SpecimenScene& s, Vec3 face, float half, float strength, Vec3 tint = {1.0f, 1.0f, 1.0f}, float softness = 0.35f) {
    const Vec3 v = normalize3(s.eye - s.target), n = normalize3(face);
    const Vec3 to = n * (2.0f * dot3(n, v)) - v;
    s.lights.push_back({normalize3(to), half, half, tint * strength, softness});
}

// Many blocks grown in step on one larger block: same angles, different sizes, so faces look terraced
inline void parallel_growth(SpecimenScene& s, Random& r, Vec3 c, const CrystalFrame& f, Vec3 h, int count, float lo, float hi, float rise, std::uint32_t material, float bevel = 0.03f, float tone = 1.0f, float wobble = 0.0f) {
    add_crystal(s, crystal_forms::box(h, bevel, r), c, f, std::min({h.x, h.y, h.z}), h.y, material, tone);
    for (int i = 0; i < count; ++i) {
        Vec3 p{r.range(-1.0f, 1.0f) * h.x, r.range(-1.0f, 1.0f) * h.y, r.range(-1.0f, 1.0f) * h.z};
        const float ax = h.y * h.z, ay = h.x * h.z, az = h.x * h.y, pick = r.unit() * (ax + ay + az);
        const float side = r.unit() < 0.5f ? -1.0f : 1.0f, out = rise * r.unit();
        const Vec3 b{r.size(lo, hi, 1.6f), r.size(lo, hi, 1.6f), r.size(lo, hi, 1.6f)};
        if (pick < ax) p.x = side * (h.x + out - b.x);
        else if (pick < ax + ay) p.y = side * (h.y + out - b.y);
        else p.z = side * (h.z + out - b.z);
        const CrystalFrame g = wobble > 0.0f ? frame_from(f.axis + r.dir() * wobble, f.u + r.dir() * wobble) : f;
        add_crystal(s, crystal_forms::box(b, bevel, r), c + f.to_world(p), g, std::min({b.x, b.y, b.z}), b.y, material, tone);
    }
}

// A point on a crystal's surface
[[nodiscard]] inline SurfacePoint point_on(const SpecimenCrystal& c, Random& r) {
    const Vec3 o{0.0f, r.range(-0.9f, 0.95f) * c.half_length, 0.0f}, d = normalize3(crystal_forms::around(r.range(0.0f, 6.2831853f), r.range(-0.2f, 0.35f)));
    float t = 1.0e9f;
    Vec3 n = d;
    for (const auto& q : c.form)
        if (const float k = dot3(q.n, d); k > 1.0e-5f)
            if (const float at = (q.d - dot3(q.n, o)) / k; at < t) { t = at; n = q.n; }
    return {c.center + c.frame.to_world(o + d * std::max(t, 0.0f)), c.frame.to_world(n)};
}

// A broken piece of rock: rounded body, a few flat breaks, rough skin
struct Lump {
    Vec3 radius{1.0f, 1.0f, 1.0f};
    float roughness{0.06f}, frequency{2.5f};
    int breaks{7};
    std::uint32_t seed{1U};
    [[nodiscard]] float operator()(Vec3 p) const noexcept {
        float d = ellipsoid(p, {}, radius);
        for (int i = 0; i < breaks; ++i) {
            const Vec3 n = hash_unit_dir(hash3i(i, 7, 3, seed));
            const float reach = length3(n * radius) * (0.72f + 0.22f * u32_to_unit(hash3i(i, 1, 9, seed)));
            d = rock_detail::smooth_max(d, dot3(p, n) - reach, 0.05f);
        }
        return 0.8f * (d + roughness * fbm_3d(p * frequency, 5, seed) + 0.35f * roughness * fbm_3d(p * (frequency * 5.0f), 3, seed + 3U));
    }
};

// Places crystals from large to small so that they crowd without piling up. `gap` is the spacing in crystal widths.
class Crowd {
public:
    explicit Crowd(float gap) : gap_(gap) {}
    bool claim(Vec3 p, float r) {
        for (const auto& [q, s] : taken_) {
            const Vec3 e = p - q;
            const float need = gap_ * (r + s);
            if (dot3(e, e) < need * need) return false;
        }
        taken_.push_back({p, r});
        return true;
    }

private:
    float gap_;
    std::vector<std::pair<Vec3, float>> taken_{};
};

// Fine crumbly crust: irregular grains in two materials, heavier where the noise is high
inline void crumbs(SpecimenScene& s, const SurfaceSampler& at, Random& r, int count, float lo, float hi, std::uint32_t a, std::uint32_t b, float share_b, float patch = 0.0f, float freq = 2.2f) {
    for (int i = 0; i < count; ++i) {
        const SurfacePoint q = at.pick(r);
        const float dense = fbm_3d(q.p * freq, 3, 91U);
        if (patch > 0.0f && dense < r.range(-0.35f, 0.25f) * patch) continue;
        const float w = r.size(lo, hi, 2.2f);
        add_crystal(s, crystal_forms::grain(w, r, 13), q.p + q.n * (w * r.range(-0.1f, 1.4f)), spin(crystal_frame(r.dir()), 0.0f), w, w, r.unit() < share_b ? b : a, r.range(0.85f, 1.1f));
    }
}

[[nodiscard]] inline SpecimenMaterial rock_material(const char* name, Vec3 a, Vec3 b, float freq, float specular = 0.6f, float roughness = 0.5f) {
    SpecimenMaterial m{};
    m.name = name;
    m.base = a;
    m.base2 = b;
    m.patch_freq = freq;
    m.specular = specular;
    m.roughness = roughness;
    m.relief = {0.0f, 1.0f, 0.5f, 22.0f};
    return m;
}

[[nodiscard]] inline SpecimenMaterial clear_material(const char* name, float ior, Vec3 seen) {
    SpecimenMaterial m{};
    m.name = name;
    m.kind = OpticKind::Clear;
    m.ior = ior;
    m.base = m.base2 = seen;
    m.roughness = 0.03f;
    return m;
}

} // namespace specimen_detail

// Tall striped tourmalines on crumbly white albite and quartz
[[nodiscard]] inline SpecimenScene make_tourmaline_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "tourmaline on albite";
    Random r{pcg_u32(seed ^ 0x101U)};
    auto tall = clear_material("tourmaline, three colours", 1.635f, {0.62f, 0.16f, 0.18f});
    tall.zone = ZoneMode::AlongAxis;
    tall.absorb_a = absorb({0.80f, 0.13f, 0.42f}, 0.55f);
    tall.absorb_b = absorb({0.88f, 0.36f, 0.10f}, 0.60f);
    tall.absorb_c = absorb({0.12f, 0.05f, 0.03f}, 0.35f);
    tall.zones = {-0.02f, 0.62f, 0.10f, 0.16f};
    tall.zone_freq = 2.6f;
    tall.line_strength = 0.16f;
    tall.line_freq = 75.0f;
    tall.veils = {12.0f, 0.95f, 0.50f, 1.0f};
    tall.needles = {0.0f, 0.0f, 0.0f, 0.35f};
    tall.cloud = {7.0f, 7.0f, 0.42f, 0.0f};
    tall.pits = {0.0f, 12.0f, 0.4f, 0.10f};
    tall.relief = {0.0f, 1.0f, 0.20f, 7.0f};
    auto pink = tall;
    pink.name = "tourmaline, pink over brown";
    pink.base = {0.60f, 0.20f, 0.28f};
    pink.absorb_a = absorb({0.40f, 0.20f, 0.09f}, 0.22f);
    pink.absorb_b = absorb({0.72f, 0.30f, 0.36f}, 0.45f);
    pink.absorb_c = absorb({0.88f, 0.38f, 0.66f}, 0.45f);
    pink.zones = {-0.02f, 0.45f, 0.05f, 0.05f};
    pink.cloud = {4.0f, 3.0f, 0.6f, 0.0f};
    auto red = pink;
    red.name = "tourmaline, red";
    red.base = {0.55f, 0.08f, 0.10f};
    red.absorb_a = absorb({0.55f, 0.05f, 0.08f}, 0.22f);
    red.absorb_b = absorb({0.75f, 0.12f, 0.16f}, 0.25f);
    red.absorb_c = absorb({0.85f, 0.30f, 0.38f}, 0.30f);
    red.cloud[0] = 1.0f;
    auto albite = rock_material("albite", {0.93f, 0.90f, 0.84f}, {0.80f, 0.70f, 0.56f}, 1.6f, 1.0f, 0.35f);
    auto quartz = clear_material("milky quartz", 1.545f, {0.80f, 0.81f, 0.79f});
    quartz.absorb_a = absorb({0.90f, 0.92f, 0.86f}, 0.9f);
    quartz.cloud = {10.0f, 3.0f, 0.65f, 0.3f};
    quartz.roughness = 0.16f;
    quartz.relief = {0.10f, 9.0f, 0.10f, 9.0f};
    auto core = rock_material("feldspar", {0.70f, 0.66f, 0.56f}, {0.36f, 0.36f, 0.24f}, 1.6f);
    s.materials = {tall, pink, red, albite, quartz, core};
    const Vec3 mid{0.62f, -0.50f, -0.25f};
    const Lump lump{{1.12f, 1.12f, 0.72f}, 0.30f, 2.2f, 7, seed + 11U};
    set_host(s, [lump, mid](Vec3 p) { return lump(p - mid); }, mid - Vec3{1.5f, 1.5f, 1.2f}, mid + Vec3{1.5f, 1.5f, 1.2f}, 0.035f, 5U);
    const SurfaceSampler at{s.host_mesh};
    Crowd blocks{0.75f};
    for (int i = 0; i < 240; ++i) { // translucent blocks between the crust
        const SurfacePoint q = at.pick(r);
        const float w = r.size(0.05f, 0.24f, 1.3f);
        if (!blocks.claim(q.p, w)) continue;
        add_crystal(s, r.unit() < 0.8f ? crystal_forms::grain(w, r, 14) : crystal_forms::rhomb(w * 0.6f, 0.71f, r), q.p + q.n * (0.15f * w), spin(crystal_frame(normalize3(q.n + r.dir() * 0.7f)), r.range(0.0f, 6.0f)), w, w, 4U);
    }
    crumbs(s, at, r, 60000, 0.008f, 0.024f, 3U, 4U, 0.15f, 1.0f, 2.6f);
    const float w = r.range(0.29f, 0.33f);
    add_crystal(s, crystal_forms::tourmaline(w, 1.45f, r, false), {-0.70f, -0.45f, 0.35f}, spin(crystal_frame({-0.035f, 1.0f, 0.03f}), r.range(0.0f, 1.0f)), w, 1.45f, 0U);
    add_crystal(s, crystal_forms::tourmaline(0.215f, 0.62f, r, true), {-0.12f, 0.30f, 0.26f}, spin(crystal_frame({0.24f, 1.0f, 0.10f}), r.range(0.0f, 1.0f)), 0.215f, 0.62f, 1U);
    add_crystal(s, crystal_forms::tourmaline(0.115f, 0.26f, r, true), {0.68f, -0.18f, 0.50f}, spin(crystal_frame({-1.0f, 0.10f, 0.35f}), r.range(0.0f, 1.0f)), 0.115f, 0.26f, 2U);
    for (int i = 0; i < 5; ++i) {
        const SurfacePoint q = at.pick(r);
        const float t = r.range(0.025f, 0.05f);
        add_crystal(s, crystal_forms::tourmaline(t, t * 3.0f, r, true), q.p + q.n * (2.0f * t), crystal_frame(normalize3(q.n + r.dir() * 0.8f)), t, 3.0f * t, r.unit() < 0.5f ? 2U : 1U);
    }
    aim(s, {0.0f, 0.06f, 1.0f}, {0.12f, -0.12f, 0.0f}, 2.55f);
    studio_lights(s, 1.15f, 0.45f, 0.50f, 1.0f);
    return s;
}

// Deep red vanadinite: thick six-sided tablets of every size, crowded on a knob
[[nodiscard]] inline SpecimenScene make_vanadinite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "vanadinite";
    Random r{pcg_u32(seed ^ 0x202U)};
    auto m = clear_material("vanadinite", 2.39f, {0.52f, 0.055f, 0.02f});
    m.zone = ZoneMode::RimToCore;
    m.absorb_a = absorb({0.94f, 0.34f, 0.04f}, 0.30f); // rim
    m.absorb_b = absorb({0.88f, 0.055f, 0.014f}, 0.34f);
    m.absorb_c = absorb({0.58f, 0.022f, 0.018f}, 0.22f); // core
    m.zones = {0.10f, 0.42f, 0.10f, 0.25f};
    m.zone_freq = 6.0f;
    m.cloud = {15.0f, 7.0f, 0.60f, 0.8f};
    m.pits = {0.0f, 12.0f, 0.4f, 0.03f};
    m.roughness = 0.11f;
    m.line_strength = 0.02f;
    m.line_freq = 90.0f;
    m.relief = {0.0f, 1.0f, 0.05f, 16.0f};
    m.steps = {0.06f, 2.0f, 4.0f};
    m.veils = {2.0f, 0.5f, 0.25f, 0.0f};
    auto core = rock_material("dark goethite", {0.10f, 0.045f, 0.025f}, {0.20f, 0.10f, 0.05f}, 3.0f);
    s.materials = {m, core};
    const Lump lump{{0.92f, 1.25f, 0.85f}, 0.10f, 1.8f, 0, seed + 5U};
    const auto knob = [lump](Vec3 p) { return blend_min(lump(p - Vec3{0.05f, -0.25f, 0.0f}), 0.8f * ellipsoid(p, {-1.05f, -0.45f, -0.35f}, {0.62f, 0.70f, 0.55f}), 0.15f); };
    set_host(s, knob, {-2.0f, -1.9f, -1.3f}, {1.4f, 1.4f, 1.3f}, 0.05f, 1U);
    const SurfaceSampler at{s.host_mesh};
    Crowd crowd{0.46f};
    for (int i = 0; i < 14000; ++i) {
        const SurfacePoint q = at.pick(r);
        const float grow = static_cast<float>(i) / 14000.0f; // large ones first, small ones fill the gaps
        const float w = std::lerp(r.range(0.13f, 0.31f), r.range(0.030f, 0.10f), smoothstep(0.0f, 0.10f, grow));
        if (!crowd.claim(q.p, w)) continue;
        const float l = w * r.range(0.22f, 0.55f);
        const Vec3 axis = normalize3(q.n * r.range(0.3f, 1.1f) + r.dir() * 0.80f);
        const CrystalFrame f = spin(crystal_frame(axis), r.range(0.0f, 6.28f));
        const Vec3 c = q.p + q.n * (0.42f * w);
        const float tone = r.range(0.75f, 1.3f);
        add_crystal(s, crystal_forms::hex_prism(w, l, 0.0f, r), c, f, w, l, 0U, tone);
        for (int k = 0; k < 2; ++k) // parallel overgrowths make the stepped outlines
            if (r.unit() < 0.45f) {
                const float g = r.range(0.45f, 0.85f);
                add_crystal(s, crystal_forms::hex_prism(w * g, l * r.range(0.7f, 1.12f), 0.0f, r), c + f.u * (w * r.range(-0.6f, 0.6f)) + f.v * (w * r.range(-0.6f, 0.6f)), f, w * g, l, 0U, tone);
            }
    }
    aim(s, {-0.10f, 0.15f, 1.0f}, {-0.15f, -0.10f, 0.0f}, 2.75f);
    studio_lights(s, 0.52f, 0.6f, 1.6f, 0.6f);
    s.lights.push_back({normalize3({0.15f, 0.40f, 1.0f}), 0.30f, 0.24f, {1.9f, 1.85f, 1.85f}, 0.3f});
    s.exposure = 1.25f;
    return s;
}

// Green fluorite cubes with dark teal hearts, grown through each other, with a smoky quartz
[[nodiscard]] inline SpecimenScene make_green_fluorite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "green fluorite with smoky quartz";
    Random r{pcg_u32(seed ^ 0x303U)};
    auto m = clear_material("fluorite, green rim and teal core", 1.434f, {0.08f, 0.40f, 0.22f});
    m.zone = ZoneMode::RimToCore;
    m.absorb_a = absorb({0.36f, 0.92f, 0.40f}, 0.34f);
    m.absorb_b = absorb({0.06f, 0.48f, 0.27f}, 0.34f);
    m.absorb_c = absorb({0.010f, 0.16f, 0.17f}, 0.34f);
    m.zones = {0.13f, 0.27f, 0.08f, 0.42f};
    m.zone_freq = 2.0f;
    m.cloud = {10.0f, 2.2f, 0.42f, 0.65f};
    m.pits = {0.12f, 16.0f, 0.3f, 0.05f};
    m.roughness = 0.10f;
    m.relief = {0.022f, 9.0f, 0.05f, 9.0f};
    m.steps = {0.07f, 0.9f, 5.0f};
    m.veils = {3.0f, 0.35f, 0.25f, 0.0f};
    auto smoke = clear_material("smoky quartz", 1.545f, {0.20f, 0.14f, 0.10f});
    smoke.absorb_a = absorb({0.36f, 0.24f, 0.16f}, 0.22f);
    smoke.cloud = {2.0f, 4.0f, 0.5f, 0.0f};
    smoke.roughness = 0.14f;
    smoke.relief = {0.0f, 1.0f, 0.12f, 14.0f};
    auto grey = rock_material("silvery schist", {0.42f, 0.44f, 0.46f}, {0.16f, 0.17f, 0.19f}, 4.0f, 1.8f, 0.22f);
    s.materials = {m, smoke, grey};
    const CrystalFrame main = spin(crystal_frame(normalize3({0.10f, 1.0f, 0.42f})), 0.18f);
    add_crystal(s, crystal_forms::cube(0.62f, 0.025f, r), {0.02f, 0.10f, 0.0f}, main, 0.62f, 0.62f, 0U);
    const std::array<Vec3, 8> spots{Vec3{-0.12f, 0.66f, -0.18f}, {0.34f, 0.44f, -0.22f}, {0.36f, -0.50f, 0.20f}, {-0.10f, -0.68f, 0.16f}, {-0.45f, 0.02f, 0.05f}, {-0.22f, -0.38f, 0.10f}, {0.52f, -0.42f, -0.05f}, {0.30f, 0.12f, -0.40f}};
    const std::array<float, 8> sizes{0.33f, 0.40f, 0.42f, 0.31f, 0.30f, 0.33f, 0.28f, 0.45f};
    for (std::size_t i = 0; i < spots.size(); ++i) {
        const float w = sizes[i] * r.range(0.9f, 1.1f);
        const CrystalFrame f = r.unit() < 0.45f ? spin(main, r.range(-0.10f, 0.10f)) : spin(crystal_frame(normalize3(main.axis + r.dir() * 0.75f)), r.range(0.0f, 1.6f));
        add_crystal(s, crystal_forms::cube(w, 0.03f, r), spots[i] + r.dir() * 0.04f, f, w, w, 0U, r.range(0.85f, 1.2f));
    }
    for (int i = 0; i < 26; ++i) { // stepped corners and little cubes along the edges
        const Vec3 e{r.unit() < 0.5f ? -1.0f : 1.0f, r.unit() < 0.5f ? -1.0f : 1.0f, r.range(-1.0f, 1.0f)};
        const float w = r.size(0.03f, 0.12f);
        add_crystal(s, crystal_forms::cube(w, 0.03f, r), Vec3{0.02f, 0.10f, 0.0f} + main.to_world(e * 0.52f), spin(main, r.range(-0.03f, 0.03f)), w, w, 0U);
    }
    add_crystal(s, crystal_forms::quartz(0.215f, 0.48f, 0.0f, r), {-0.62f, 0.42f, 0.02f}, spin(crystal_frame({-0.30f, 1.0f, 0.25f}), 0.4f), 0.215f, 0.48f, 1U);
    const Lump chip{{0.16f, 0.42f, 0.20f}, 0.06f, 7.0f, 4, seed + 3U};
    set_host(s, [chip](Vec3 p) { return chip(p - Vec3{0.72f, 0.12f, -0.20f}); }, {0.40f, -0.45f, -0.55f}, {1.05f, 0.70f, 0.15f}, 0.02f, 2U);
    aim(s, {0.0f, 0.10f, 1.0f}, {0.0f, -0.18f, 0.0f}, 2.75f);
    studio_lights(s, 1.3f, 1.2f, 2.6f, 1.2f);
    light_face(s, main.v, 0.30f, 2.2f);
    s.floor_y = -1.10f;
    s.floor_reflect = 0.30f;
    return s;
}

// Black glossy prisms of every size lying in white natrolite, with blue-grey rock showing through
[[nodiscard]] inline SpecimenScene make_neptunite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "neptunite in natrolite";
    Random r{pcg_u32(seed ^ 0x404U)};
    auto black = clear_material("neptunite", 1.70f, {0.012f, 0.007f, 0.006f});
    black.absorb_a = absorb({0.20f, 0.025f, 0.012f}, 0.012f);
    black.roughness = 0.07f;
    black.line_strength = 0.035f;
    black.line_freq = 60.0f;
    black.relief = {0.0f, 1.0f, 0.06f, 18.0f};
    black.steps = {0.10f, 2.5f, 4.0f};
    auto white = rock_material("natrolite", {0.90f, 0.87f, 0.88f}, {0.84f, 0.81f, 0.83f}, 3.0f, 0.5f, 0.45f);
    white.stain = {0.24f, 0.29f, 0.38f};
    white.stain_amount = 0.70f;
    white.relief = {0.0f, 1.0f, 0.35f, 9.0f};
    s.materials = {black, white};
    const std::uint32_t sd = seed + 21U;
    const auto slab = [sd](Vec3 p) {
        const float edge = 0.10f * fbm_3d(Vec3{p.x, p.y, 0.0f} * 1.5f, 5, sd);
        float d = ellipsoid(p, {}, {1.42f, 0.95f, 0.80f}) + edge;
        for (int i = 0; i < 7; ++i) {
            const float a = 6.2831853f * (static_cast<float>(i) + 0.7f * u32_to_unit(hash3i(i, 2, 5, sd))) / 7.0f;
            d = rock_detail::smooth_max(d, p.x * std::cos(a) + p.y * std::sin(a) - length3({1.32f * std::cos(a), 0.86f * std::sin(a), 0.0f}) * (0.86f + 0.16f * u32_to_unit(hash3i(i, 8, 5, sd))) + 0.7f * edge, 0.05f);
        }
        d = rock_detail::smooth_max(d, std::abs(p.z) - 0.26f + 0.05f * fbm_3d(p * 2.2f, 4, sd + 1U), 0.05f);
        return 0.8f * (d + 0.045f * fbm_3d(p * 4.0f, 4, sd + 2U));
    };
    set_host(s, slab, {-1.65f, -1.2f, -0.6f}, {1.65f, 1.2f, 0.6f}, 0.028f, 1U);
    const SurfaceSampler at{s.host_mesh};
    Crowd crowd{0.62f};
    int placed = 0;
    for (int i = 0; i < 5000 && placed < 230; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.z < 0.02f) continue;
        const float grow = static_cast<float>(placed) / 230.0f;
        const float w = placed < 24 ? r.range(0.065f, 0.13f) : r.size(0.014f, std::lerp(0.085f, 0.030f, grow), 1.1f);
        const float l = w * (placed < 2 ? r.range(3.6f, 4.8f) : r.range(1.1f, 2.4f));
        const float claim = std::sqrt(w * l) * 1.25f;
        if (!crowd.claim(q.p, claim)) continue;
        ++placed;
        const Vec3 axis = normalize3(normalize3(cross3(q.n, r.dir())) + q.n * r.range(-0.15f, 0.65f));
        const CrystalFrame f = spin(crystal_frame(axis), r.range(0.0f, 3.1f));
        const Vec3 c = q.p + q.n * (w * r.range(-0.25f, 0.6f));
        add_crystal(s, crystal_forms::wedge_prism(w, l, r), c, f, w, l, 0U);
        if (r.unit() < 0.45f) { // a second one grown alongside
            const float g = r.range(0.4f, 0.9f);
            add_crystal(s, crystal_forms::wedge_prism(w * g, l * r.range(0.5f, 0.9f), r), c + f.axis * (l * r.range(-0.4f, 0.4f)) + f.u * (w * r.range(-0.8f, 0.8f)), f, w * g, l * g, 0U);
        }
    }
    aim(s, {0.0f, 0.12f, 1.0f}, {0.0f, 0.0f, 0.0f}, 3.05f);
    studio_lights(s, 0.75f, 0.5f, 0.4f, 0.6f);
    s.lights.push_back({normalize3({0.10f, 0.42f, 1.0f}), 0.28f, 0.20f, {5.5f, 5.5f, 5.5f}, 0.2f});
    return s;
}

// Golden dog-tooth calcite on a crust of small quartz with dark sphalerite
[[nodiscard]] inline SpecimenScene make_golden_calcite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "golden calcite on quartz";
    Random r{pcg_u32(seed ^ 0x505U)};
    auto m = clear_material("calcite, amber", 1.60f, {0.68f, 0.36f, 0.10f});
    m.zone = ZoneMode::RimToCore;
    m.absorb_a = absorb({0.93f, 0.50f, 0.09f}, 0.26f);
    m.absorb_b = absorb({0.90f, 0.66f, 0.32f}, 0.70f);
    m.absorb_c = absorb({0.86f, 0.62f, 0.34f}, 0.70f);
    m.zones = {0.14f, 0.55f, 0.08f, 0.15f};
    m.cloud = {2.6f, 2.0f, 0.50f, 0.25f};
    m.roughness = 0.10f;
    m.relief = {0.0f, 1.0f, 0.06f, 5.0f};
    m.steps = {0.10f, 0.9f, 7.0f};
    m.pits = {0.55f, 11.0f, 0.55f, 0.0f};
    m.veils = {6.0f, 0.55f, 0.30f, 0.0f};
    auto druse = clear_material("quartz crust", 1.545f, {0.78f, 0.73f, 0.62f});
    druse.absorb_a = absorb({0.92f, 0.84f, 0.70f}, 0.30f);
    druse.cloud = {18.0f, 6.0f, 0.65f, 0.0f};
    druse.roughness = 0.12f;
    auto pale = rock_material("dolomite", {0.80f, 0.77f, 0.67f}, {0.62f, 0.57f, 0.46f}, 2.0f, 0.9f, 0.4f);
    auto dark = clear_material("sphalerite", 2.37f, {0.05f, 0.022f, 0.018f});
    dark.absorb_a = absorb({0.28f, 0.05f, 0.02f}, 0.02f);
    dark.roughness = 0.12f;
    dark.relief = {0.10f, 14.0f, 0.10f, 12.0f};
    auto rust = rock_material("iron oxide", {0.62f, 0.22f, 0.03f}, {0.42f, 0.12f, 0.02f}, 9.0f, 0.2f, 0.7f);
    s.materials = {m, druse, pale, dark, rust};
    const Lump lump{{1.32f, 0.62f, 0.72f}, 0.16f, 2.0f, 6, seed + 8U};
    const auto base = [lump](Vec3 p) { return blend_min(lump(p - Vec3{0.0f, -0.55f, -0.15f}), 0.8f * ellipsoid(p, {0.0f, -0.20f, -0.45f}, {0.85f, 0.72f, 0.40f}) + 0.03f * fbm_3d(p * 5.0f, 4, 5U), 0.12f); };
    set_host(s, base, {-1.7f, -1.5f, -1.2f}, {1.7f, 0.8f, 0.9f}, 0.032f, 2U);
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 15000; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.y < -0.72f + 0.16f * fbm_3d(q.p * 2.0f, 3, 3U) || q.p.z < -0.75f) continue; // the underside is broken rock
        const float w = r.size(0.012f, 0.040f), l = w * r.range(1.0f, 2.2f);
        add_crystal(s, crystal_forms::quartz(w, l, 0.05f, r), q.p + q.n * (0.5f * l), spin(crystal_frame(normalize3(q.n + r.dir() * 0.8f)), r.range(0.0f, 1.0f)), w, l, r.unit() < 0.25f ? 2U : 1U);
    }
    for (int i = 0; i < 26; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.z < -0.4f) continue;
        const float w = r.size(0.03f, 0.10f);
        for (int k = 0; k < 6; ++k) add_crystal(s, crystal_forms::octahedron(w * r.range(0.4f, 1.0f), 0.7f, r), q.p + q.n * (0.3f * w) + r.dir() * (0.8f * w), crystal_frame(r.dir()), w, w, 3U);
    }
    for (int i = 0; i < 7; ++i) {
        const SurfacePoint c = at.pick(r);
        for (int k = 0; k < 60; ++k) add_crystal(s, {}, c.p + c.n * 0.045f + r.dir() * (0.07f * r.unit()), {}, r.range(0.006f, 0.014f), 0.01f, 4U);
    }
    // The large twinned crystal, then smaller ones leaning out of the crust
    const CrystalFrame big = spin(crystal_frame(normalize3({-0.50f, 1.0f, 0.16f})), 0.35f);
    add_crystal(s, crystal_forms::scalenohedron(0.50f, 1.15f, r), {0.12f, -0.12f, 0.72f}, big, 0.50f, 1.15f, 0U);
    add_crystal(s, crystal_forms::scalenohedron(0.40f, 0.86f, r), {-0.22f, -0.16f, 0.76f}, spin(crystal_frame(normalize3({-0.42f, 1.0f, 0.05f})), 1.25f), 0.40f, 0.86f, 0U);
    add_crystal(s, crystal_forms::scalenohedron(0.24f, 0.56f, r), {0.86f, -0.48f, 0.42f}, spin(crystal_frame(normalize3({-0.62f, 1.0f, 0.2f})), 0.7f), 0.24f, 0.56f, 0U, 1.6f);
    add_crystal(s, crystal_forms::scalenohedron(0.15f, 0.50f, r), {0.66f, 0.26f, 0.15f}, spin(crystal_frame(normalize3({1.0f, 0.15f, 0.2f})), 0.2f), 0.15f, 0.50f, 0U, 1.8f);
    aim(s, {0.0f, 0.10f, 1.0f}, {0.0f, -0.12f, 0.0f}, 2.75f);
    studio_lights(s, 0.8f, 0.5f, 1.4f, 0.7f);
    for (const auto& q : s.crystals[s.crystals.size() - 4U].form) // light the face that looks most at the camera
        if (const Vec3 n = big.to_world(q.n); dot3(n, normalize3(s.eye - s.target)) > 0.72f) light_face(s, n, 0.30f, 6.0f);
    return s;
}

// Red-orange crystals built of many blocks in step, so every face is terraced
[[nodiscard]] inline SpecimenScene make_red_stepped_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "red-orange stepped crystals";
    Random r{pcg_u32(seed ^ 0x606U)};
    auto m = clear_material("red-orange crystal", 1.81f, {0.72f, 0.09f, 0.015f});
    m.zone = ZoneMode::Patches;
    m.absorb_a = absorb({0.90f, 0.07f, 0.02f}, 0.40f);
    m.absorb_b = absorb({0.93f, 0.12f, 0.02f}, 0.42f);
    m.absorb_c = absorb({0.95f, 0.30f, 0.03f}, 0.42f);
    m.zones = {-0.05f, 0.18f, 0.08f, 0.45f};
    m.zone_freq = 2.2f;
    m.cloud = {5.0f, 3.0f, 0.55f, 0.0f};
    m.roughness = 0.09f;
    m.line_strength = 0.07f;
    m.line_freq = 46.0f;
    m.relief = {0.0f, 1.0f, 0.07f, 14.0f};
    m.steps = {0.10f, 2.2f, 5.0f};
    m.veils = {3.0f, 0.4f, 0.25f, 0.0f};
    auto pink = clear_material("small pink grains", 1.55f, {0.62f, 0.25f, 0.22f});
    pink.absorb_a = absorb({0.80f, 0.42f, 0.38f}, 0.09f);
    pink.cloud = {12.0f, 6.0f, 0.6f, 0.0f};
    pink.roughness = 0.12f;
    auto black = rock_material("black sulphide", {0.035f, 0.032f, 0.03f}, {0.09f, 0.08f, 0.07f}, 9.0f, 2.0f, 0.2f);
    s.materials = {m, pink, black};
    struct Part { Vec3 at, axis, half; int blocks; };
    const std::array<Part, 9> parts{Part{{0.40f, 0.42f, 0.0f}, {-0.42f, 1.0f, 0.35f}, {0.40f, 0.50f, 0.30f}, 150},
                                    {{-0.30f, 0.30f, -0.05f}, {0.55f, 1.0f, 0.45f}, {0.40f, 0.42f, 0.30f}, 190},
                                    {{-0.28f, -0.08f, 0.10f}, {0.35f, 1.0f, 0.50f}, {0.42f, 0.30f, 0.26f}, 150},
                                    {{0.62f, -0.35f, 0.10f}, {1.0f, -0.32f, 0.25f}, {0.20f, 0.36f, 0.19f}, 40},
                                    {{0.22f, -0.28f, 0.10f}, {0.40f, 1.0f, 0.60f}, {0.26f, 0.25f, 0.22f}, 60},
                                    {{-0.62f, -0.55f, 0.05f}, {-0.35f, 1.0f, 0.30f}, {0.22f, 0.28f, 0.22f}, 30},
                                    {{-0.18f, -0.50f, 0.0f}, {0.20f, 1.0f, 0.20f}, {0.25f, 0.28f, 0.20f}, 60},
                                    {{0.05f, -0.75f, 0.05f}, {0.28f, 1.0f, 0.25f}, {0.17f, 0.24f, 0.15f}, 30},
                                    {{0.45f, -0.02f, -0.05f}, {0.10f, 1.0f, 0.25f}, {0.32f, 0.28f, 0.26f}, 60}};
    for (const Part& p : parts) {
        const CrystalFrame f = spin(crystal_frame(normalize3(p.axis + r.dir() * 0.10f)), r.range(0.0f, 1.5f));
        parallel_growth(s, r, p.at, f, p.half * r.range(0.95f, 1.08f), p.blocks, 0.030f, 0.22f, 0.045f, 0U, 0.35f, r.range(0.85f, 1.15f));
    }
    const std::size_t grown = s.crystals.size();
    for (int i = 0; i < 230; ++i) {
        const SpecimenCrystal host = s.crystals[r.bits() % grown];
        const SurfacePoint q = point_on(host, r);
        if (q.n.z < 0.0f) continue;
        const float w = r.size(0.010f, 0.050f);
        const bool dark = i % 6 == 0;
        add_crystal(s, dark ? crystal_forms::grain(w * 0.9f, r) : crystal_forms::hex_prism(w, 1.4f * w, 0.1f, r), q.p + q.n * (0.3f * w), crystal_frame(r.dir()), w, 1.4f * w, dark ? 2U : 1U);
    }
    aim(s, {0.0f, 0.10f, 1.0f}, {0.0f, -0.08f, 0.0f}, 2.75f);
    studio_lights(s, 1.0f, 0.8f, 0.55f, 0.9f);
    s.lights.push_back({normalize3({-0.10f, 0.55f, 1.0f}), 0.48f, 0.34f, {6.0f, 5.8f, 5.7f}, 0.25f});
    s.lights.push_back({normalize3({0.35f, -0.45f, 1.0f}), 0.30f, 0.20f, {3.5f, 3.4f, 3.3f}, 0.25f});
    return s;
}

// Blue-green bubbly crust over a spray of quartz crystals, some left bare
[[nodiscard]] inline SpecimenScene make_chrysocolla_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "blue-green crust on quartz";
    Random r{pcg_u32(seed ^ 0x707U)};
    auto teal = rock_material("teal crust", {0.010f, 0.17f, 0.22f}, {0.014f, 0.24f, 0.25f}, 2.5f, 0.7f, 0.45f);
    auto blue = rock_material("deep blue crust", {0.008f, 0.10f, 0.18f}, {0.010f, 0.15f, 0.22f}, 3.0f, 0.7f, 0.45f);
    auto green = rock_material("green crust", {0.020f, 0.21f, 0.18f}, {0.08f, 0.19f, 0.09f}, 3.5f, 0.6f, 0.5f);
    auto quartz = clear_material("quartz", 1.545f, {0.45f, 0.36f, 0.35f});
    quartz.absorb_a = absorb({0.72f, 0.58f, 0.56f}, 0.5f);
    quartz.cloud = {5.0f, 3.0f, 0.6f, 0.0f};
    quartz.roughness = 0.10f;
    quartz.line_strength = 0.06f;
    quartz.lines_across = true;
    quartz.veils = {4.0f, 0.5f, 0.3f, 0.0f};
    auto rock = rock_material("rusty rock", {0.16f, 0.09f, 0.045f}, {0.30f, 0.27f, 0.20f}, 4.0f);
    s.materials = {teal, blue, green, quartz, rock};
    const Lump lump{{0.72f, 0.42f, 0.42f}, 0.14f, 2.6f, 5, seed + 4U};
    set_host(s, [lump](Vec3 p) { return lump(p - Vec3{-0.02f, -0.42f, -0.12f}); }, {-1.1f, -1.2f, -0.9f}, {1.1f, 0.4f, 0.7f}, 0.03f, 4U);
    const std::array<Vec3, 9> ways{Vec3{0.10f, 1.0f, 0.10f}, {-0.10f, 1.0f, 0.35f}, {0.42f, 0.9f, 0.0f}, {-0.95f, 0.62f, 0.10f}, {1.0f, 0.36f, 0.12f}, {-0.45f, 0.75f, 0.55f}, {0.45f, 0.35f, 0.85f}, {0.0f, 0.15f, 1.0f}, {-1.0f, -0.15f, 0.40f}};
    const std::array<float, 9> reach{0.78f, 0.62f, 0.56f, 0.62f, 0.66f, 0.45f, 0.42f, 0.42f, 0.42f};
    for (std::size_t i = 0; i < ways.size(); ++i) {
        const Vec3 a = normalize3(ways[i] + r.dir() * 0.08f);
        const float l = reach[i] * r.range(0.9f, 1.1f), w = l * r.range(0.24f, 0.32f);
        add_crystal(s, crystal_forms::quartz(w, l, 0.03f, r), Vec3{0.0f, -0.32f, -0.05f} + a * (0.72f * l), spin(crystal_frame(a), r.range(0.0f, 1.0f)), w, l, 3U);
    }
    const std::size_t grown = s.crystals.size();
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 9000; ++i) {
        SurfacePoint q = i % 3 == 0 ? at.pick(r) : point_on(s.crystals[r.bits() % grown], r);
        const float cover = fbm_3d(q.p * 1.5f + Vec3{3.0f, 1.0f, 0.0f}, 3, seed);
        if (cover < -0.30f || (q.p.x < -0.38f && q.p.y < -0.10f && q.p.y > -0.50f && r.unit() < 0.93f)) continue;
        const float w = r.size(0.012f, 0.044f, 1.5f), hue = fbm_3d(q.p * 2.4f, 3, seed + 9U) + r.range(-0.05f, 0.05f);
        const std::uint32_t k = hue < -0.14f ? 1U : (hue > 0.24f || q.p.y < -0.62f ? 2U : 0U);
        const Vec3 c = q.p + q.n * (w * r.range(-0.1f, 0.5f));
        const float tone = r.range(0.85f, 1.1f);
        add_crystal(s, {}, c, {}, w, w, k, tone);
        for (int j = 0; j < 6; ++j) {
            const float g = w * r.range(0.45f, 0.9f);
            add_crystal(s, {}, c + normalize3(q.n * 0.6f + r.dir()) * (w * 0.55f), {}, g, g, k, tone * r.range(0.9f, 1.15f));
        }
    }
    aim(s, {0.0f, 0.12f, 1.0f}, {0.02f, -0.15f, 0.0f}, 2.45f);
    studio_lights(s, 1.3f, 0.7f, 0.8f, 1.2f);
    return s;
}

// Thousands of tiny yellow-green prisms coating knobs and club-shaped stems
[[nodiscard]] inline SpecimenScene make_pyromorphite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "pyromorphite";
    Random r{pcg_u32(seed ^ 0x808U)};
    auto m = clear_material("pyromorphite", 2.05f, {0.42f, 0.46f, 0.03f});
    m.absorb_a = absorb({0.90f, 0.90f, 0.10f}, 0.085f);
    m.cloud = {26.0f, 9.0f, 0.75f, 0.0f};
    m.roughness = 0.22f;
    m.line_strength = 0.05f;
    m.relief = {0.0f, 1.0f, 0.5f, 60.0f};
    auto deep = m;
    deep.name = "pyromorphite, olive";
    deep.base = {0.20f, 0.25f, 0.02f};
    deep.absorb_a = absorb({0.55f, 0.68f, 0.05f}, 0.06f);
    auto brown = m;
    brown.name = "pyromorphite, brown";
    brown.base = {0.26f, 0.15f, 0.04f};
    brown.absorb_a = absorb({0.62f, 0.40f, 0.12f}, 0.055f);
    auto rock = rock_material("grey-lilac rock", {0.20f, 0.15f, 0.14f}, {0.10f, 0.055f, 0.03f}, 3.0f);
    auto core = rock_material("olive core", {0.20f, 0.22f, 0.02f}, {0.10f, 0.08f, 0.015f}, 4.0f);
    s.materials = {m, deep, brown, rock, core};
    const std::uint32_t sd = seed + 31U;
    const auto knobs = [sd](Vec3 p) {
        float d = 0.9f * ellipsoid(p, {0.05f, 0.62f, 0.0f}, {0.42f, 0.44f, 0.38f});
        const auto add = [&](Vec3 c, float k) { d = blend_min(d, length3(p - c) - k, 0.10f); };
        add({0.18f, 0.22f, 0.02f}, 0.34f); add({0.42f, 0.05f, 0.0f}, 0.26f); add({0.55f, -0.30f, 0.05f}, 0.30f); add({0.80f, -0.45f, 0.0f}, 0.24f);
        add({0.70f, -0.80f, 0.08f}, 0.36f); add({0.35f, -1.05f, 0.10f}, 0.34f); add({1.0f, -1.05f, 0.0f}, 0.34f); add({-0.05f, -0.52f, 0.22f}, 0.22f);
        add({-0.10f, -1.15f, 0.10f}, 0.28f); add({0.62f, 0.32f, 0.0f}, 0.12f);
        return 0.85f * (d + 0.07f * fbm_3d(p * 4.0f, 4, sd));
    };
    set_host(s, knobs, {-0.7f, -1.6f, -0.7f}, {1.5f, 1.25f, 0.7f}, 0.03f, 4U);
    const SurfaceSampler at{s.host_mesh};
    const auto prism = [&](Vec3 p, Vec3 n, float w, float l) {
        const float tint = fbm_3d(p * 3.0f, 3, sd + 2U) + r.range(-0.15f, 0.15f);
        add_crystal(s, crystal_forms::hex_prism(w, l, 0.12f, r), p + n * (0.55f * l), spin(crystal_frame(n), r.range(0.0f, 1.0f)), w, l, tint > 0.42f ? 2U : (tint < -0.18f ? 1U : 0U), r.range(0.8f, 1.2f));
    };
    for (int i = 0; i < 15000; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.z < -0.35f) continue;
        const float w = r.size(0.010f, 0.034f, 1.7f);
        prism(q.p, normalize3(q.n + r.dir() * 0.42f), w, w * r.range(1.3f, 3.4f));
    }
    // Club-shaped stems at the side, each a bundle with a bristling head
    const Vec3 root{-0.72f, -0.75f, -0.15f};
    for (int i = 0; i < 80; ++i) {
        const Vec3 a = normalize3(Vec3{r.range(-0.8f, 0.6f), r.range(-0.7f, 1.0f), r.range(-0.1f, 0.9f)});
        const Vec3 foot = root + Vec3{r.range(-0.55f, 0.55f), r.range(-0.75f, 0.75f), r.range(-0.1f, 0.3f)};
        const float w = r.range(0.030f, 0.070f), l = r.range(0.13f, 0.30f);
        const std::uint32_t k = r.unit() < 0.4f ? 2U : 1U;
        for (int j = 0; j < 9; ++j) add_crystal(s, crystal_forms::hex_prism(w * 0.5f, l * r.range(0.85f, 1.05f), 0.0f, r), foot + a * l + cross3(a, r.dir()) * (w * 0.7f), spin(crystal_frame(normalize3(a + r.dir() * 0.10f)), r.unit()), w * 0.5f, l, k);
        for (int j = 0; j < 26; ++j) {
            const Vec3 out = normalize3(a * 0.7f + r.dir());
            prism(foot + a * (2.0f * l) + out * (w * 0.8f), out, r.range(0.009f, 0.020f), r.range(0.02f, 0.045f));
        }
    }
    const Lump under{{0.55f, 0.95f, 0.30f}, 0.10f, 3.0f, 4, sd};
    for (int i = 0; i < 900; ++i) {
        const Vec3 d = r.dir();
        const float w = r.size(0.015f, 0.06f);
        add_crystal(s, crystal_forms::grain(w, r, 9), root + Vec3{d.x * 0.62f, d.y * 0.95f, d.z * 0.20f - 0.18f}, crystal_frame(r.dir()), w, w, 3U);
    }
    aim(s, {0.0f, 0.08f, 1.0f}, {0.10f, -0.10f, 0.0f}, 2.45f);
    studio_lights(s, 1.35f, 1.0f, 0.8f, 1.1f);
    for (auto& l : s.lights) l.color = l.color * Vec3{1.04f, 0.98f, 0.84f};
    return s;
}

// Sherry-coloured topaz: clear blocky prisms grown through each other
[[nodiscard]] inline SpecimenScene make_topaz_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "topaz";
    Random r{pcg_u32(seed ^ 0x909U)};
    auto m = clear_material("topaz, sherry", 1.62f, {0.42f, 0.26f, 0.08f});
    m.zone = ZoneMode::Patches;
    m.absorb_a = absorb({0.82f, 0.30f, 0.05f}, 0.32f);
    m.absorb_b = absorb({0.86f, 0.55f, 0.20f}, 0.45f);
    m.absorb_c = absorb({0.90f, 0.78f, 0.50f}, 0.60f);
    m.zones = {-0.06f, 0.14f, 0.10f, 0.5f};
    m.zone_freq = 1.8f;
    m.cloud = {2.6f, 5.0f, 0.42f, 0.0f};
    m.roughness = 0.05f;
    m.line_strength = 0.02f;
    m.line_freq = 70.0f;
    m.relief = {0.0f, 1.0f, 0.09f, 7.0f};
    m.steps = {0.035f, 2.0f, 3.0f};
    m.veils = {9.0f, 0.95f, 0.36f, 0.0f};
    m.needles = {0.0f, 0.0f, 0.0f, 0.7f};
    m.pits = {0.12f, 14.0f, 0.4f, 0.03f};
    s.materials = {m};
    struct Part { Vec3 at, axis; float w, l, turn; };
    const std::array<Part, 11> parts{Part{{0.24f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.10f}, 0.40f, 0.72f, 0.35f}, {{-0.02f, 0.44f, 0.05f}, {-0.04f, 1.0f, 0.22f}, 0.22f, 0.52f, 0.15f},
                                     {{-0.30f, 0.12f, -0.02f}, {0.62f, 0.8f, 0.10f}, 0.30f, 0.42f, 0.6f}, {{-0.02f, -0.16f, 0.36f}, {-0.86f, 0.50f, 0.22f}, 0.20f, 0.40f, 0.9f},
                                     {{-0.14f, -0.44f, 0.12f}, {-0.86f, 0.46f, 0.10f}, 0.20f, 0.44f, 0.2f}, {{0.22f, -0.76f, 0.18f}, {0.95f, 0.10f, 0.15f}, 0.22f, 0.33f, 0.4f},
                                     {{0.40f, -0.06f, 0.36f}, {0.72f, 0.70f, 0.05f}, 0.065f, 0.18f, 0.2f}, {{0.18f, -0.30f, 0.38f}, {0.02f, 1.0f, 0.05f}, 0.09f, 0.26f, 0.5f},
                                     {{-0.34f, -0.36f, 0.20f}, {0.5f, 0.2f, 0.9f}, 0.07f, 0.15f, 0.5f}, {{0.02f, 0.62f, 0.0f}, {0.12f, 1.0f, 0.0f}, 0.19f, 0.36f, 0.8f}, {{0.40f, -0.72f, 0.05f}, {0.15f, 1.0f, 0.1f}, 0.17f, 0.24f, 0.1f}};
    for (const Part& p : parts) {
        const float w = p.w * r.range(0.93f, 1.07f), l = p.l * r.range(0.93f, 1.07f);
        add_crystal(s, crystal_forms::topaz(w, l, r), p.at + r.dir() * 0.02f, spin(crystal_frame(normalize3(p.axis + r.dir() * 0.05f)), p.turn + r.range(-0.1f, 0.1f)), w, l, 0U, r.range(0.8f, 1.25f));
    }
    aim(s, {0.0f, 0.10f, 1.0f}, {0.0f, -0.02f, 0.0f}, 2.70f);
    studio_lights(s, 0.8f, 0.6f, 0.38f, 0.7f);
    s.lights.push_back({normalize3({0.55f, 0.30f, 1.0f}), 0.24f, 0.34f, {4.5f, 4.4f, 4.3f}, 0.3f});
    s.lights.push_back({normalize3({-0.30f, 0.90f, 0.8f}), 0.35f, 0.25f, {4.5f, 4.4f, 4.3f}, 0.3f});
    for (auto& l : s.lights) l.color = l.color * Vec3{1.05f, 0.98f, 0.88f};
    return s;
}

// Fluorite cubes seen corner-on: dark blue-green hearts, frosted pale edges, a smoky quartz in front
[[nodiscard]] inline SpecimenScene make_corner_fluorite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s = make_green_fluorite_specimen(seed);
    s.name = "fluorite cube corner with smoky quartz";
    s.crystals.clear();
    s.host = {};
    s.host_mesh = {};
    s.floor_reflect = 0.0f;
    Random r{pcg_u32(seed ^ 0xA0AU)};
    auto& m = s.materials[0];
    m.absorb_a = absorb({0.40f, 0.84f, 0.50f}, 0.40f);
    m.absorb_b = absorb({0.18f, 0.56f, 0.36f}, 0.40f);
    m.absorb_c = absorb({0.05f, 0.18f, 0.18f}, 0.40f);
    m.cloud = {9.0f, 2.6f, 0.40f, 1.0f};
    m.roughness = 0.18f;
    m.relief = {0.03f, 14.0f, 0.08f, 12.0f};
    const Vec3 corner = normalize3({0.02f, 0.55f, 1.0f}); // the corner points up and at the camera
    const Vec3 side = normalize3(cross3(corner, {0.10f, 1.0f, 0.0f}));
    const Vec3 other = cross3(corner, side);
    const auto tri = [&](float a) { return normalize3(corner * 0.57735f + (side * std::cos(a) + other * std::sin(a)) * 0.81650f); };
    const float turn = 1.5708f;
    const CrystalFrame main = frame_from(tri(turn), tri(turn + 2.0943951f));
    add_crystal(s, crystal_forms::cube(0.60f, 0.02f, r), {0.02f, 0.02f, -0.10f}, main, 0.60f, 0.60f, 0U);
    add_crystal(s, crystal_forms::cube(0.42f, 0.02f, r), {0.06f, -0.20f, 0.10f}, main, 0.42f, 0.42f, 0U);
    const std::array<Vec3, 7> spots{Vec3{-0.62f, 0.0f, -0.20f}, {0.56f, 0.06f, -0.20f}, {0.72f, -0.30f, -0.05f}, {-0.30f, -0.26f, -0.10f}, {0.42f, -0.36f, 0.05f}, {-0.58f, -0.22f, -0.10f}, {0.05f, 0.10f, -0.45f}};
    const std::array<float, 7> sizes{0.27f, 0.25f, 0.23f, 0.26f, 0.24f, 0.22f, 0.40f};
    for (std::size_t i = 0; i < spots.size(); ++i) {
        const float w = sizes[i] * r.range(0.9f, 1.1f);
        add_crystal(s, crystal_forms::cube(w, 0.03f, r), spots[i], i % 2 == 0 ? spin(crystal_frame(normalize3({r.range(-0.2f, 0.2f), 1.0f, r.range(0.0f, 0.4f)})), r.range(-0.4f, 0.4f)) : spin(main, r.range(-0.2f, 0.2f)), w, w, 0U, r.range(0.7f, 1.0f));
    }
    for (int i = 0; i < 90; ++i) { // broken, sugary foot
        const float w = r.size(0.03f, 0.10f);
        add_crystal(s, crystal_forms::cube(w, 0.04f, r), {r.range(-0.55f, 0.62f), r.range(-0.60f, -0.38f), r.range(-0.25f, 0.30f)}, spin(main, r.range(-0.1f, 0.1f)), w, w, 0U, 0.6f);
    }
    add_crystal(s, crystal_forms::quartz(0.215f, 0.44f, 0.0f, r), {-0.45f, -0.32f, 0.36f}, spin(crystal_frame(normalize3({-0.20f, 1.0f, 0.12f})), 0.3f), 0.215f, 0.44f, 1U);
    s.materials[1].absorb_a = absorb({0.62f, 0.52f, 0.42f}, 0.26f);
    s.lights.clear();
    aim(s, {0.0f, 0.12f, 1.0f}, {0.0f, -0.05f, 0.0f}, 2.45f);
    studio_lights(s, 0.8f, 0.8f, 1.1f, 0.45f);
    s.ambient = {0.020f, 0.018f, 0.022f};
    return s;
}

// Magenta blades and glittering dark red druse lining a hollow in pale rock
[[nodiscard]] inline SpecimenScene make_magenta_blades_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "magenta blades in druse";
    Random r{pcg_u32(seed ^ 0xB0BU)};
    auto blade = clear_material("magenta blades", 1.72f, {0.42f, 0.02f, 0.26f});
    blade.absorb_a = absorb({0.86f, 0.07f, 0.55f}, 0.10f);
    blade.cloud = {14.0f, 5.0f, 0.65f, 0.4f};
    blade.roughness = 0.10f;
    blade.line_strength = 0.10f;
    blade.line_freq = 60.0f;
    auto etched = blade;
    etched.name = "magenta tablet, etched into cells";
    etched.relief = {0.11f, 17.0f, 0.03f, 20.0f};
    etched.line_strength = 0.0f;
    auto druse = clear_material("dark red druse", 1.72f, {0.20f, 0.012f, 0.045f});
    druse.absorb_a = absorb({0.62f, 0.05f, 0.16f}, 0.045f);
    druse.cloud = {12.0f, 9.0f, 0.5f, 0.0f};
    druse.roughness = 0.07f;
    auto rock = rock_material("pale quartzite", {0.72f, 0.67f, 0.60f}, {0.50f, 0.32f, 0.20f}, 2.6f, 0.8f, 0.4f);
    rock.stain = {0.42f, 0.04f, 0.14f};
    rock.stain_amount = 0.75f;
    auto milk = clear_material("milky quartz", 1.545f, {0.78f, 0.74f, 0.72f});
    milk.absorb_a = absorb({0.93f, 0.88f, 0.85f}, 0.5f);
    milk.cloud = {16.0f, 4.0f, 0.75f, 0.2f};
    milk.roughness = 0.2f;
    s.materials = {blade, etched, druse, rock, milk};
    const std::uint32_t sd = seed + 41U;
    const auto outline = [sd](Vec3 p) {
        float d = ellipsoid({p.x, p.y, 0.0f}, {}, {1.42f, 0.95f, 1.0f});
        for (int i = 0; i < 6; ++i) {
            const float a = 6.2831853f * (static_cast<float>(i) + 0.55f * u32_to_unit(hash3i(i, 2, 5, sd))) / 6.0f;
            d = rock_detail::smooth_max(d, p.x * std::cos(a) + p.y * std::sin(a) - length3({1.36f * std::cos(a), 0.88f * std::sin(a), 0.0f}) * (0.80f + 0.12f * u32_to_unit(hash3i(i, 8, 5, sd))), 0.06f);
        }
        return d + 0.05f * fbm_3d(p * 3.0f, 4, sd);
    };
    const auto geode = [outline, sd](Vec3 p) {
        const float o = outline(p);
        const float floor_z = std::lerp(-0.18f, 0.26f, smoothstep(-0.24f, -0.03f, o + 0.16f * fbm_3d(p * 2.6f, 3, sd + 7U))) + 0.10f * fbm_3d(Vec3{p.x, p.y, 0.0f} * 2.4f, 4, sd + 1U);
        return 0.6f * std::max({o, p.z - floor_z, -p.z - 0.45f});
    };
    set_host(s, geode, {-1.6f, -1.15f, -0.6f}, {1.6f, 1.15f, 0.55f}, 0.028f, 3U);
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 17000; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.n.z < 0.0f || outline(q.p) > -0.05f + 0.12f * fbm_3d(q.p * 3.0f, 3, sd + 6U)) continue;
        const float w = r.size(0.009f, 0.034f, 1.8f);
        add_crystal(s, crystal_forms::rhomb(w, 0.62f, r), q.p + q.n * (w * r.range(0.0f, 1.0f)), spin(crystal_frame(normalize3(q.n + r.dir() * 1.2f)), r.range(0.0f, 2.0f)), w, w, r.unit() < 0.10f ? 0U : 2U, r.range(0.7f, 1.4f));
    }
    Crowd crowd{0.55f};
    for (int i = 0, placed = 0; i < 4000 && placed < 85; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.n.z < 0.1f || outline(q.p) > -0.06f || length3(q.p - Vec3{0.10f, 0.0f, q.p.z}) < 0.40f) continue;
        const float w = placed < 14 ? r.range(0.14f, 0.24f) : r.size(0.03f, 0.12f, 1.0f);
        if (!crowd.claim(q.p, w)) continue;
        ++placed;
        const CrystalFrame f = spin(crystal_frame(normalize3(q.n * 0.8f + r.dir() * 0.9f)), r.range(0.0f, 3.1f));
        const float l = w * r.range(0.9f, 1.8f);
        for (int k = 0; k < 4; ++k) add_crystal(s, crystal_forms::blade(w * r.range(0.6f, 1.0f), w * r.range(0.06f, 0.16f), l * r.range(0.7f, 1.0f), r), q.p + q.n * (0.35f * l) + f.v * (w * r.range(-0.22f, 0.22f)), f, w, l, r.unit() < 0.3f ? 1U : 0U, r.range(0.7f, 1.2f));
    }
    const CrystalFrame big = frame_from({0.92f, 0.42f, 0.10f}, {-0.36f, 0.90f, 0.22f});
    for (int k = 0; k < 3; ++k) add_crystal(s, crystal_forms::blade(0.21f - 0.03f * static_cast<float>(k), 0.045f, 0.34f - 0.05f * static_cast<float>(k), r), Vec3{0.12f - 0.07f * static_cast<float>(k), 0.02f - 0.05f * static_cast<float>(k), 0.24f - 0.05f * static_cast<float>(k)}, big, 0.2f, 0.34f, 1U);
    for (int i = 0; i < 900; ++i) { // white blocks around the rim
        const SurfacePoint q = at.pick(r);
        if (outline(q.p) < -0.06f || fbm_3d(q.p * 2.0f, 3, sd + 8U) < 0.02f) continue;
        const float w = r.size(0.015f, 0.06f);
        add_crystal(s, crystal_forms::grain(w, r, 14), q.p, crystal_frame(r.dir()), w, w, 4U);
    }
    aim(s, {0.0f, 0.10f, 1.0f}, {0.0f, 0.0f, 0.0f}, 2.95f);
    studio_lights(s, 1.35f, 1.0f, 0.4f, 1.2f);
    light_face(s, big.v, 0.26f, 5.5f);
    if (dot3(big.v, s.eye - s.target) < 0.0f) { s.lights.pop_back(); light_face(s, big.v * -1.0f, 0.26f, 5.5f); }
    return s;
}

// A pale pink calcite made of many slightly turned rhombs, on crumbly tan matrix over grey rock
[[nodiscard]] inline SpecimenScene make_pink_calcite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "pink calcite on matrix";
    Random r{pcg_u32(seed ^ 0xC0CU)};
    auto m = clear_material("calcite, pale pink", 1.60f, {0.72f, 0.56f, 0.58f});
    m.absorb_a = absorb({0.94f, 0.78f, 0.82f}, 0.40f);
    m.cloud = {13.0f, 2.0f, 0.70f, 0.0f};
    m.roughness = 0.17f;
    m.relief = {0.03f, 9.0f, 0.55f, 9.0f};
    m.steps = {0.16f, 2.4f, 5.0f};
    auto tan = rock_material("tan dolomite", {0.56f, 0.37f, 0.17f}, {0.40f, 0.26f, 0.12f}, 2.4f, 0.5f, 0.5f);
    auto buff = rock_material("buff dolomite", {0.68f, 0.52f, 0.32f}, {0.52f, 0.36f, 0.18f}, 3.0f, 0.7f, 0.4f);
    auto grey = rock_material("grey rock", {0.30f, 0.27f, 0.28f}, {0.58f, 0.52f, 0.50f}, 2.8f, 0.6f, 0.45f);
    auto dark = rock_material("dark grains", {0.09f, 0.07f, 0.03f}, {0.18f, 0.13f, 0.06f}, 5.0f);
    s.materials = {m, tan, buff, grey, dark};
    const Lump lump{{1.36f, 0.62f, 0.85f}, 0.15f, 1.9f, 8, seed + 5U};
    const auto rock = [lump](Vec3 p) { return blend_min(lump(p - Vec3{0.0f, -0.42f, -0.10f}), lump((p - Vec3{-0.62f, 0.10f, -0.35f}) * 1.9f) / 1.9f, 0.2f); };
    set_host(s, rock, {-1.7f, -1.3f, -1.2f}, {1.7f, 0.8f, 1.0f}, 0.032f, 3U);
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 70000; ++i) {
        const SurfacePoint q = at.pick(r);
        const float skin = fbm_3d(q.p * 2.6f, 4, seed + 3U);
        if (q.n.y < -0.10f + 0.5f * skin || skin < r.range(-0.75f, -0.05f)) continue; // bare grey rock underneath
        const float w = r.size(0.006f, 0.017f, 1.8f);
        add_crystal(s, crystal_forms::rhomb(w, 0.71f, r), q.p + q.n * (w * r.range(0.0f, 1.8f)), crystal_frame(r.dir()), w, w, skin < -0.25f ? 4U : (r.unit() < 0.45f ? 2U : 1U), r.range(0.75f, 1.2f));
    }
    const Vec3 c{0.04f, 0.16f, 0.24f};
    const CrystalFrame f = spin(crystal_frame(normalize3({0.0f, 0.86f, 0.50f})), 0.52f);
    const Vec3 dome{0.64f, 0.52f, 0.44f};
    add_crystal(s, crystal_forms::rhomb(0.33f, 0.66f, r), c, f, 0.33f, 0.33f, 0U);
    for (int i = 0; i < 900; ++i) { // a dome of rhombs, each turned a little outward so whole bands catch the light together
        const Vec3 d = normalize3(r.dir() + Vec3{0.0f, 0.35f, 0.45f});
        const float w = r.size(0.035f, 0.17f, 1.3f);
        const Vec3 skin{d.x * dome.x, d.y * dome.y, d.z * dome.z};
        const Vec3 at_ = skin * (1.0f - 0.75f * w / length3(skin));
        add_crystal(s, crystal_forms::rhomb(w, 0.66f, r), c + at_, frame_from(f.axis + d * 0.38f + r.dir() * 0.05f, f.u + r.dir() * 0.05f), w, w, 0U);
    }
    aim(s, {0.0f, 0.22f, 1.0f}, {0.0f, -0.10f, 0.0f}, 2.95f);
    studio_lights(s, 0.42f, 0.25f, 0.8f, 0.45f);
    for (int i = 0; i < 3; ++i) if (const Vec3 n = f.to_world(crystal_forms::around(2.0943951f * static_cast<float>(i), 0.66f)); n.z > 0.2f) light_face(s, normalize3(n + Vec3{0.0f, 0.04f, 0.36f}), 0.34f, 6.0f, {1.0f, 0.97f, 0.96f});
    return s;
}

// Red-orange fluorite octahedra with frosted faces and fine needles inside, on a black mirror
[[nodiscard]] inline SpecimenScene make_red_fluorite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "red fluorite octahedra";
    Random r{pcg_u32(seed ^ 0xD0DU)};
    auto m = clear_material("fluorite, red", 1.434f, {0.55f, 0.12f, 0.06f});
    m.zone = ZoneMode::RimToCore;
    m.absorb_a = absorb({0.92f, 0.48f, 0.32f}, 0.42f);
    m.absorb_b = absorb({0.90f, 0.22f, 0.11f}, 0.42f);
    m.absorb_c = absorb({0.82f, 0.10f, 0.05f}, 0.42f);
    m.zones = {0.18f, 0.48f, 0.14f, 0.30f};
    m.cloud = {3.6f, 3.0f, 0.50f, 0.5f};
    m.roughness = 0.24f;
    m.relief = {0.05f, 30.0f, 0.10f, 26.0f};
    m.needles = {70.0f, 0.0050f, 0.85f, 0.0f};
    m.pits = {0.25f, 20.0f, 0.3f, 0.10f};
    auto pale = m;
    pale.name = "fluorite, pale skin";
    pale.absorb_a = absorb({0.92f, 0.70f, 0.56f}, 0.42f);
    pale.absorb_b = absorb({0.90f, 0.40f, 0.26f}, 0.42f);
    pale.cloud = {5.5f, 3.0f, 0.60f, 0.7f};
    s.materials = {m, pale};
    struct Part { Vec3 at, axis; float w, turn; std::uint32_t k; };
    const std::array<Part, 9> parts{Part{{-0.78f, 0.06f, 0.05f}, {0.30f, 1.0f, 0.30f}, 0.66f, 0.45f, 1U}, {{-0.24f, 0.30f, 0.28f}, {-0.10f, 0.35f, 1.0f}, 0.40f, 0.75f, 1U},
                                    {{0.18f, 0.02f, 0.10f}, {0.18f, 1.0f, 0.45f}, 0.46f, 0.2f, 0U}, {{0.50f, 0.46f, -0.15f}, {0.75f, 0.8f, 0.35f}, 0.50f, 0.5f, 1U},
                                    {{0.70f, 0.08f, 0.32f}, {0.75f, 0.55f, 0.6f}, 0.38f, 0.1f, 1U}, {{0.74f, -0.24f, 0.05f}, {-0.30f, 1.0f, 0.25f}, 0.58f, 0.7f, 0U},
                                    {{-0.05f, 0.10f, -0.25f}, {0.3f, 1.0f, 0.1f}, 0.46f, 0.3f, 0U}, {{0.30f, 0.26f, -0.30f}, {0.1f, 0.8f, 0.4f}, 0.44f, 0.1f, 0U}, {{0.50f, -0.16f, 0.42f}, {0.2f, 0.8f, 0.7f}, 0.15f, 0.9f, 0U}};
    for (const Part& p : parts) {
        const float w = p.w * r.range(0.94f, 1.06f);
        add_crystal(s, crystal_forms::octahedron(w, 0.95f, r), p.at + r.dir() * 0.02f, spin(crystal_frame(normalize3(p.axis + r.dir() * 0.06f)), p.turn), w, w, p.k, r.range(0.8f, 1.2f));
    }
    float low = 0.0f;
    for (const auto& c : s.crystals) low = std::min(low, c.lo.y);
    s.floor_y = low - 0.005f;
    s.floor_reflect = 0.40f;
    aim(s, {0.0f, 0.10f, 1.0f}, {0.0f, -0.32f, 0.0f}, 2.75f);
    studio_lights(s, 0.9f, 0.4f, 0.75f, 0.6f);
    s.lights.push_back({normalize3({-0.35f, 0.55f, 1.0f}), 0.28f, 0.24f, {4.6f, 4.5f, 4.4f}, 0.5f});
    return s;
}

// Water-clear calcite plates with feathery stepped faces, milky zones and red-brown dusting
[[nodiscard]] inline SpecimenScene make_clear_calcite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "clear calcite";
    Random r{pcg_u32(seed ^ 0xE0EU)};
    auto m = clear_material("calcite, clear", 1.60f, {0.60f, 0.62f, 0.60f});
    m.absorb_a = absorb({0.86f, 0.91f, 0.88f}, 1.2f);
    m.cloud = {4.5f, 1.6f, 0.46f, 0.0f};
    m.roughness = 0.08f;
    m.line_strength = 0.09f;
    m.line_freq = 30.0f;
    m.steps = {0.10f, 2.6f, 4.0f};
    m.relief = {0.0f, 1.0f, 0.14f, 8.0f};
    m.pits = {0.35f, 13.0f, 0.25f, 0.04f};
    m.veils = {4.0f, 0.7f, 0.28f, 0.0f};
    m.needles = {0.0f, 0.0f, 0.0f, 0.8f};
    auto rusty = m;
    rusty.name = "calcite, dusted with hematite";
    rusty.stain = {0.34f, 0.10f, 0.06f};
    rusty.stain_amount = 0.45f;
    auto tan = clear_material("small tan crystals", 1.55f, {0.62f, 0.42f, 0.30f});
    tan.absorb_a = absorb({0.85f, 0.62f, 0.46f}, 0.08f);
    tan.cloud = {25.0f, 7.0f, 0.7f, 0.0f};
    tan.roughness = 0.15f;
    s.materials = {m, rusty, tan};
    struct Part { Vec3 at, axis, side; float w, t, l; std::uint32_t k; };
    const std::array<Part, 8> parts{Part{{-0.42f, 0.02f, -0.12f}, {0.55f, 0.85f, 0.05f}, {0.85f, -0.55f, 0.15f}, 0.56f, 0.15f, 0.72f, 1U}, {{0.28f, 0.34f, -0.16f}, {0.48f, 0.88f, 0.05f}, {0.88f, -0.48f, 0.12f}, 0.56f, 0.16f, 0.72f, 0U},
                                    {{0.62f, -0.40f, 0.12f}, {-0.70f, 0.70f, 0.18f}, {0.6f, 0.65f, 0.40f}, 0.32f, 0.20f, 0.72f, 0U}, {{0.10f, -0.52f, 0.36f}, {-0.45f, 0.90f, 0.20f}, {0.85f, 0.42f, 0.25f}, 0.34f, 0.19f, 0.56f, 0U},
                                    {{0.20f, -0.10f, 0.40f}, {-0.93f, 0.32f, 0.10f}, {0.3f, 0.9f, 0.3f}, 0.14f, 0.12f, 0.42f, 0U}, {{-0.52f, -0.66f, 0.0f}, {0.90f, -0.25f, 0.1f}, {0.2f, 0.9f, 0.4f}, 0.22f, 0.16f, 0.50f, 0U},
                                    {{0.70f, 0.0f, -0.20f}, {0.30f, 0.95f, 0.0f}, {0.95f, -0.3f, 0.2f}, 0.30f, 0.12f, 0.50f, 0U}, {{-0.16f, -0.30f, -0.22f}, {0.6f, 0.8f, 0.0f}, {0.8f, -0.6f, 0.0f}, 0.56f, 0.14f, 0.60f, 0U}};
    for (const Part& p : parts) {
        const CrystalFrame f = frame_from(p.axis + r.dir() * 0.05f, p.side + r.dir() * 0.05f);
        add_crystal(s, crystal_forms::blade(p.w, p.t, p.l, r), p.at, f, p.w, p.l, p.k);
        for (int i = 0; i < 9; ++i) { // thin plates overlapping on the broad faces
            const float g = r.range(0.25f, 0.75f);
            add_crystal(s, crystal_forms::blade(p.w * g, p.t * r.range(0.3f, 0.9f), p.l * g * r.range(0.7f, 1.2f), r), p.at + f.u * (p.w * r.range(-0.4f, 0.4f)) + f.axis * (p.l * r.range(-0.4f, 0.4f)) + f.v * (p.t * r.range(-0.55f, 0.55f)), f, p.w * g, p.l * g, p.k);
        }
    }
    const std::size_t grown = s.crystals.size();
    const std::array<Vec3, 5> nests{Vec3{-0.66f, -0.52f, 0.12f}, {0.72f, -0.06f, 0.10f}, {0.40f, 0.58f, 0.10f}, {-0.26f, 0.20f, 0.10f}, {-0.50f, -0.60f, 0.15f}};
    for (std::size_t n = 0; n < nests.size(); ++n)
        for (int i = 0; i < (n == 0 || n == 4 ? 60 : 16); ++i) {
            const float w = r.size(0.012f, 0.045f), wide = n == 0 || n == 4 ? 0.20f : 0.07f;
            add_crystal(s, crystal_forms::rhomb(w, 0.71f, r), nests[n] + Vec3{r.range(-1.0f, 1.0f) * wide, r.range(-0.5f, 0.5f) * wide, r.range(-0.4f, 0.4f) * wide}, crystal_frame(r.dir()), w, w, 2U, r.range(0.7f, 1.6f));
        }
    float low = 0.0f;
    for (std::size_t i = 0; i < grown; ++i) low = std::min(low, s.crystals[i].lo.y);
    s.floor_y = low - 0.004f;
    s.floor_reflect = 0.32f;
    aim(s, {0.0f, 0.10f, 1.0f}, {0.02f, -0.14f, 0.0f}, 2.70f);
    studio_lights(s, 0.7f, 0.5f, 0.35f, 0.5f);
    light_face(s, s.crystals[0].frame.v.z > 0.0f ? s.crystals[0].frame.v : s.crystals[0].frame.v * -1.0f, 0.20f, 5.0f, {1.0f, 0.97f, 0.99f});
    const Vec3 front = s.crystals[20].frame.v;
    light_face(s, front.z > 0.0f ? front : front * -1.0f, 0.16f, 4.5f);
    return s;
}

// Mirror-bright six-sided hematite plates stacked in terraces, with rough red-brown edges
[[nodiscard]] inline SpecimenScene make_hematite_plates_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "hematite plates";
    Random r{pcg_u32(seed ^ 0xF0FU)};
    SpecimenMaterial m{};
    m.name = "hematite";
    m.kind = OpticKind::MetalPlate;
    m.base = {0.263f, 0.287f, 0.316f}; // measured: docs/MINERAL_VALUES.md
    m.base2 = {0.50f, 0.53f, 0.55f};
    m.patch_freq = 1.6f;
    m.roughness = 0.16f;
    m.stain = {0.095f, 0.042f, 0.036f};
    m.relief = {0.018f, 3.2f, 0.05f, 9.0f};
    m.steps = {0.05f, 1.0f, 4.0f};
    s.materials = {m};
    const CrystalFrame base = spin(crystal_frame(normalize3({-0.10f, 0.10f, 1.0f})), 0.20f);
    const auto stack = [&](Vec3 at, float w, int n, float turn, Vec3 lean) {
        const CrystalFrame f = spin(frame_from(base.axis + lean, base.u), turn);
        Vec3 c = at;
        for (int i = 0; i < n; ++i) {
            const float t = r.size(0.008f, 0.050f, 1.2f), g = w * (1.0f - std::pow(static_cast<float>(i) / static_cast<float>(n), 1.4f) * 0.80f) * r.range(0.96f, 1.03f);
            c = c + f.axis * t;
            const CrystalFrame tip = frame_from(f.axis + r.dir() * 0.012f, f.u + r.dir() * 0.02f);
            CrystalForm shape = crystal_forms::hex_prism(g, t, 0.0f, r);
            for (int k = 0; k < 5; ++k) shape.push_back({crystal_forms::around(r.range(0.0f, 6.28f)), g * r.range(0.86f, 1.04f)});
            add_crystal(s, std::move(shape), c + f.u * (g * r.range(-0.05f, 0.05f)) + f.v * (g * r.range(-0.05f, 0.05f)), tip, g, t, 0U, r.range(0.80f, 1.12f));
            c = c + f.axis * (t * 0.98f);
        }
    };
    stack({-0.30f, 0.10f, -0.62f}, 1.75f, 10, 0.0f, {});
    stack({-0.05f, 0.30f, -0.30f}, 1.02f, 13, 0.03f, {0.02f, 0.0f, 0.0f});
    stack({0.16f, -0.02f, -0.02f}, 0.56f, 12, 0.06f, {0.0f, 0.03f, 0.0f});
    stack({-0.85f, -0.72f, -0.10f}, 0.72f, 14, 0.02f, {0.03f, 0.0f, 0.0f});
    stack({-1.05f, 0.42f, -0.12f}, 0.62f, 12, 0.10f, {0.03f, -0.02f, 0.0f});
    stack({0.30f, -0.92f, -0.22f}, 0.50f, 10, 0.08f, {-0.02f, 0.03f, 0.0f});
    stack({0.52f, -0.40f, -0.25f}, 0.42f, 8, 0.0f, {0.02f, 0.02f, 0.0f});
    for (int i = 0; i < 16; ++i) stack({r.range(-1.1f, 0.7f), r.range(-1.1f, 0.9f), r.range(-0.12f, 0.16f)}, r.size(0.14f, 0.42f), 4, r.range(0.0f, 0.12f), {r.range(-0.04f, 0.04f), r.range(-0.04f, 0.04f), 0.0f});
    aim(s, {0.34f, 0.16f, 1.0f}, {0.24f, 0.06f, 0.0f}, 2.40f);
    s.lights = {{normalize3({-0.60f, 0.10f, 1.0f}), 0.50f, 0.50f, {0.62f, 0.60f, 0.72f}, 0.85f}, {normalize3({-0.45f, 0.0f, 1.0f}), 0.14f, 0.22f, {0.55f, 0.55f, 0.55f}, 0.8f}, {normalize3({0.9f, 0.5f, 0.45f}), 0.35f, 0.35f, {5.0f, 4.8f, 4.6f}, 0.3f}, {normalize3({-0.3f, -0.95f, 0.4f}), 0.35f, 0.25f, {3.0f, 3.0f, 3.2f}, 0.3f}};
    return s;
}

// Balls of thin curved siderite blades swirling over each other, on a dark crumbly base
[[nodiscard]] inline SpecimenScene make_siderite_rosette_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "siderite rosette";
    Random r{pcg_u32(seed ^ 0x111U)};
    auto m = clear_material("siderite", 1.75f, {0.36f, 0.20f, 0.09f});
    m.absorb_a = absorb({0.78f, 0.52f, 0.28f}, 0.050f);
    m.cloud = {70.0f, 6.0f, 0.95f, 0.0f};
    m.roughness = 0.28f;
    m.relief = {0.05f, 16.0f, 0.22f, 20.0f};
    auto dark = m;
    dark.name = "siderite, dark";
    dark.base = {0.17f, 0.085f, 0.045f};
    dark.absorb_a = absorb({0.62f, 0.38f, 0.20f}, 0.045f);
    auto pearl = m;
    pearl.name = "siderite, pearly";
    pearl.base = {0.56f, 0.44f, 0.34f};
    pearl.absorb_a = absorb({0.92f, 0.82f, 0.70f}, 0.060f);
    pearl.relief = {0.09f, 13.0f, 0.10f, 20.0f};
    auto base = rock_material("dark crumbly base", {0.055f, 0.036f, 0.026f}, {0.24f, 0.13f, 0.07f}, 5.0f, 1.0f, 0.35f);
    auto black = rock_material("black grains", {0.018f, 0.017f, 0.018f}, {0.05f, 0.045f, 0.04f}, 6.0f, 2.5f, 0.15f);
    s.materials = {m, dark, pearl, base, black};
    const Lump lump{{0.92f, 0.40f, 0.42f}, 0.22f, 3.0f, 3, seed + 2U};
    set_host(s, [lump](Vec3 p) { return lump(p - Vec3{-0.05f, -1.10f, -0.05f}); }, {-1.3f, -1.75f, -0.7f}, {1.2f, -0.45f, 0.75f}, 0.035f, 3U);
    // One sheaf: a fan of discs turning a little from one to the next, edges outward
    const auto sheaf = [&](Vec3 c, float ball, Vec3 n, float size, int blades) {
        const Vec3 along = normalize3(cross3(n, r.dir()));
        const float tone = r.range(0.75f, 1.2f), curl = r.range(-0.5f, 0.5f), fan = r.range(0.7f, 1.3f);
        const std::uint32_t k = r.unit() < 0.09f ? 2U : (r.unit() < 0.25f ? 1U : 0U);
        for (int i = 0; i < blades; ++i) {
            const float t = 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(blades) - 1.0f;
            const Vec3 side = normalize3(along + n * (fan * 0.50f * t) + cross3(n, along) * (curl * t));
            const float w = size * std::sqrt(std::max(0.15f, 1.0f - 0.6f * t * t)) * r.range(0.88f, 1.06f), h = r.range(0.0045f, 0.0085f);
            const Vec3 p = c + n * (ball - 0.78f * size) + along * (t * size * 0.42f) + cross3(n, along) * (curl * 0.25f * size * t * t);
            add_crystal(s, crystal_forms::disc(w, h, 9, r), p + r.dir() * 0.004f, spin(crystal_frame(side), r.range(0.0f, 6.0f)), w, h, k, tone * r.range(0.85f, 1.15f));
        }
    };
    const auto rosette = [&](Vec3 c, float ball, int sheaves, float size) {
        add_crystal(s, {}, c, {}, ball * 0.72f, ball, 3U);
        for (int i = 0; i < sheaves; ++i) {
            const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(sheaves);
            const Vec3 n = normalize3(crystal_forms::around(2.3999632f * static_cast<float>(i), y) + r.dir() * 0.12f);
            if (n.z < -0.55f) continue;
            sheaf(c, ball * r.range(0.96f, 1.05f), n, size * r.range(0.8f, 1.25f), 30);
        }
    };
    rosette({0.02f, 0.38f, 0.0f}, 0.80f, 120, 0.33f);
    rosette({0.14f, -0.42f, 0.10f}, 0.56f, 70, 0.26f);
    const SurfaceSampler at{s.host_mesh};
    crumbs(s, at, r, 9000, 0.010f, 0.040f, 3U, 4U, 0.35f);
    for (int i = 0; i < 120; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.x < 0.1f || r.unit() < 0.35f) sheaf(q.p, 0.03f, q.n, r.range(0.05f, 0.13f), 7);
    }
    for (int i = 0; i < 4; ++i) rosette(Vec3{-0.80f + 0.10f * static_cast<float>(i), -0.66f - 0.14f * static_cast<float>(i), 0.12f}, r.range(0.12f, 0.18f), 14, 0.10f);
    aim(s, {0.0f, 0.06f, 1.0f}, {0.0f, -0.12f, 0.0f}, 2.85f);
    studio_lights(s, 1.25f, 0.9f, 0.5f, 1.0f);
    return s;
}

// A bright etched fluorite plate capping a bundle of frosted quartz that tapers downward
[[nodiscard]] inline SpecimenScene make_fluorite_on_quartz_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "fluorite on quartz";
    Random r{pcg_u32(seed ^ 0x121U)};
    auto m = clear_material("fluorite, violet", 1.434f, {0.16f, 0.09f, 0.40f});
    m.absorb_a = absorb({0.40f, 0.27f, 0.80f}, 0.16f);
    m.cloud = {6.0f, 6.0f, 0.55f, 0.6f};
    m.roughness = 0.07f;
    m.relief = {0.025f, 24.0f, 0.06f, 16.0f};
    m.steps = {0.07f, 1.0f, 6.0f};
    auto quartz = clear_material("quartz, frosted grey-mauve", 1.545f, {0.33f, 0.27f, 0.265f});
    quartz.absorb_a = absorb({0.80f, 0.70f, 0.69f}, 0.42f);
    quartz.cloud = {7.0f, 2.4f, 0.62f, 0.0f};
    quartz.roughness = 0.30f;
    quartz.relief = {0.0f, 1.0f, 0.90f, 13.0f};
    quartz.steps = {0.10f, 1.6f, 5.0f};
    auto tip = quartz;
    tip.name = "quartz, clear tip";
    tip.cloud[0] = 1.0f;
    tip.roughness = 0.05f;
    tip.relief = {};
    s.materials = {m, quartz, tip};
    struct Part { Vec3 at, axis; float w, l; };
    const std::array<Part, 6> parts{Part{{0.04f, -0.46f, 0.10f}, {0.02f, -1.0f, 0.05f}, 0.21f, 0.64f}, {{-0.20f, -0.34f, 0.02f}, {0.16f, -1.0f, 0.0f}, 0.17f, 0.56f}, {{0.28f, -0.36f, 0.0f}, {-0.20f, -1.0f, 0.0f}, 0.15f, 0.62f},
                                    {{0.10f, -0.30f, -0.14f}, {-0.02f, -1.0f, 0.0f}, 0.26f, 0.60f}, {{-0.38f, 0.10f, 0.05f}, {0.22f, -1.0f, 0.0f}, 0.11f, 0.42f}, {{0.46f, 0.02f, 0.02f}, {-0.30f, -1.0f, 0.05f}, 0.10f, 0.52f}};
    for (const Part& p : parts) add_crystal(s, crystal_forms::quartz(p.w, p.l, 0.24f, r), p.at, spin(crystal_frame(normalize3(p.axis + r.dir() * 0.03f)), r.range(0.0f, 1.0f)), p.w, p.l, 1U);
    add_crystal(s, crystal_forms::quartz(0.10f, 0.15f, 0.1f, r), {0.06f, -1.06f, 0.12f}, spin(crystal_frame({0.0f, -1.0f, 0.05f}), 0.3f), 0.10f, 0.15f, 2U);
    const CrystalFrame f = spin(crystal_frame(normalize3({0.05f, 0.62f, 0.78f})), 0.88f);
    parallel_growth(s, r, {0.02f, 0.58f, 0.02f}, f, {0.54f, 0.07f, 0.46f}, 110, 0.02f, 0.12f, 0.014f, 0U, 0.0f);
    for (int i = 0; i < 1500; ++i) { // ragged stepped rim
        const float a = r.range(-3.4f, 0.4f), w = r.size(0.012f, 0.060f, 1.5f);
        const float reach = r.range(0.42f, 0.66f);
        const Vec3 c = Vec3{0.06f, 0.44f, 0.0f} + Vec3{reach * 1.08f * std::cos(a), 0.10f * std::sin(a) - 0.12f * r.unit() * r.unit() * 3.0f, -0.62f * reach * std::sin(a) - 0.12f};
        if (c.z > 0.46f) continue;
        add_crystal(s, crystal_forms::cube(w, 0.0f, r), c, spin(f, 0.0f), w, w, 0U, r.range(0.7f, 1.2f));
    }
    aim(s, {0.0f, 0.10f, 1.0f}, {0.03f, -0.20f, 0.0f}, 2.75f);
    studio_lights(s, 0.55f, 0.6f, 0.45f, 0.3f);
    light_face(s, f.axis, 0.30f, 26.0f, {1.0f, 1.0f, 1.0f}, 0.4f);
    return s;
}

// Bronze layered pyrrhotite, chains of white calcite, and blue-green fluorite cubes. Glows in ultraviolet.
[[nodiscard]] inline SpecimenScene make_pyrrhotite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "pyrrhotite with calcite and fluorite";
    Random r{pcg_u32(seed ^ 0x131U)};
    SpecimenMaterial bronze{};
    bronze.name = "pyrrhotite";
    bronze.kind = OpticKind::MetalPlate;
    bronze.base = {0.413f, 0.372f, 0.316f}; // measured: docs/MINERAL_VALUES.md
    bronze.base2 = {0.44f, 0.34f, 0.24f};
    bronze.roughness = 0.34f;
    bronze.stain = {0.115f, 0.085f, 0.060f};
    bronze.relief = {0.05f, 16.0f, 0.22f, 26.0f};
    bronze.steps = {0.12f, 0.8f, 16.0f};
    bronze.glow = {0.010f, 0.002f, 0.030f};
    auto calcite = clear_material("calcite, white", 1.60f, {0.80f, 0.80f, 0.78f});
    calcite.absorb_a = absorb({0.94f, 0.95f, 0.93f}, 0.3f);
    calcite.cloud = {26.0f, 6.0f, 0.75f, 0.3f};
    calcite.roughness = 0.14f;
    calcite.glow = {0.95f, 0.030f, 0.26f};
    auto fluorite = clear_material("fluorite, blue-green", 1.434f, {0.16f, 0.36f, 0.31f});
    fluorite.zone = ZoneMode::RimToCore;
    fluorite.absorb_a = absorb({0.62f, 0.88f, 0.78f}, 0.40f);
    fluorite.absorb_b = absorb({0.36f, 0.68f, 0.60f}, 0.40f);
    fluorite.absorb_c = absorb({0.20f, 0.46f, 0.44f}, 0.40f);
    fluorite.zones = {0.2f, 0.5f, 0.15f, 0.35f};
    fluorite.cloud = {5.0f, 4.0f, 0.42f, 0.5f};
    fluorite.roughness = 0.08f;
    fluorite.relief = {0.03f, 16.0f, 0.04f, 12.0f};
    fluorite.veils = {3.0f, 0.5f, 0.3f, 0.0f};
    fluorite.glow = {0.15f, 0.08f, 0.52f};
    fluorite.edge_glow = 0.34f;
    auto rock = rock_material("brown rock", {0.10f, 0.075f, 0.055f}, {0.20f, 0.15f, 0.10f}, 4.0f);
    s.materials = {bronze, calcite, fluorite, rock};
    const Lump lump{{1.02f, 0.62f, 0.40f}, 0.16f, 2.4f, 6, seed + 6U};
    const auto body = [lump](Vec3 p) { return lump(p - Vec3{-0.35f, -0.05f, -0.10f}); };
    set_host(s, body, {-1.6f, -0.95f, -0.7f}, {0.9f, 0.85f, 0.55f}, 0.032f, 3U);
    const auto leaves = [&](Vec3 c, Vec3 n, float w, int count, float bow) { // curved stack of leaves
        const Vec3 lean = cross3(n, r.dir());
        for (int i = 0; i < count; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(count), h = r.range(0.006f, 0.014f), g = w * (1.0f - 0.35f * t) * r.range(0.93f, 1.05f);
            add_crystal(s, crystal_forms::disc(g, h, 11, r), c + n * (0.013f * static_cast<float>(i)) + lean * (bow * t * t * w), spin(crystal_frame(normalize3(n + lean * (bow * t) + r.dir() * 0.02f)), r.range(0.0f, 6.0f)), g, h, 0U, r.range(0.75f, 1.2f));
        }
    };
    const Vec3 disc{-0.46f, 0.20f, 0.18f};
    leaves(disc, normalize3({0.05f, 0.18f, 1.0f}), 0.45f, 14, 0.2f);
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 60; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.n.z < 0.1f || length3(q.p - disc) < 0.45f) continue;
        leaves(q.p - q.n * 0.03f, normalize3(q.n + r.dir() * 0.9f), r.range(0.16f, 0.34f), 12, r.range(0.2f, 0.7f));
    }
    // Calcite strings itself along the edges of the metal leaves
    const auto chain = [&](auto path, int count, float spread) {
        for (int i = 0; i < count; ++i) {
            Vec3 p = path(r.unit());
            p = p + Vec3{r.range(-1.0f, 1.0f), r.range(-1.0f, 1.0f), 0.0f} * spread;
            for (int k = 0; k < 60 && s.host(p) < 0.0f; ++k) p.z += 0.02f;
            const float w = r.size(0.016f, 0.050f, 1.1f);
            p.z += r.range(0.03f, 0.09f);
            add_crystal(s, crystal_forms::rhomb(w, 0.66f, r), p, spin(crystal_frame(r.dir()), r.unit()), w, w, 1U, r.range(0.8f, 1.2f));
        }
    };
    chain([&](float t) { const float a = std::lerp(1.9f, -1.9f, t); return disc + Vec3{0.47f * std::cos(a), 0.44f * std::sin(a), 0.06f}; }, 230, 0.035f);
    chain([&](float t) { return Vec3{std::lerp(-0.95f, -0.42f, t), std::lerp(-0.12f, -0.52f, t), 0.0f}; }, 75, 0.045f);
    chain([&](float t) { return Vec3{std::lerp(-1.28f, -0.98f, t), std::lerp(-0.42f, -0.60f, t), 0.0f}; }, 60, 0.05f);
    chain([&](float t) { return Vec3{std::lerp(-0.90f, 0.05f, t), -0.62f + 0.03f * std::sin(9.0f * t), 0.0f}; }, 90, 0.025f);
    chain([&](float t) { return Vec3{0.12f + 0.20f * t, 0.08f - 0.55f * t + 0.10f * std::sin(6.0f * t), 0.10f}; }, 90, 0.07f);
    chain([&](float t) { return Vec3{std::lerp(-0.92f, 0.40f, t), 0.56f - 0.22f * std::abs(t - 0.35f), 0.0f}; }, 90, 0.035f);
    for (int i = 0; i < 34; ++i) {
        const float a = r.range(0.0f, 6.28f), k = std::sqrt(r.unit());
        const Vec3 p{0.86f + 0.34f * k * std::cos(a), -0.05f + 0.46f * k * std::sin(a), 0.12f * (1.0f - k)};
        const float w = i < 7 ? r.range(0.18f, 0.25f) : r.size(0.05f, 0.16f, 1.0f);
        add_crystal(s, crystal_forms::cube(w, 0.02f, r), p, spin(crystal_frame(normalize3(Vec3{0.2f, 0.7f, 0.7f} + r.dir() * 0.9f)), r.range(0.0f, 1.5f)), w, w, 2U, r.range(0.8f, 1.2f));
    }
    aim(s, {0.0f, 0.06f, 1.0f}, {-0.05f, -0.02f, 0.0f}, 2.75f);
    studio_lights(s, 1.0f, 0.9f, 0.45f, 0.8f);
    s.lights.push_back({normalize3({0.25f, 0.55f, 1.0f}), 0.25f, 0.18f, {4.0f, 3.9f, 3.7f}, 0.4f});
    return s;
}

// A large violet fluorite cube breaking down into small stepped cubes, on ridged frosted quartz
[[nodiscard]] inline SpecimenScene make_violet_fluorite_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "violet fluorite on quartz";
    Random r{pcg_u32(seed ^ 0x141U)};
    auto m = clear_material("fluorite, deep violet", 1.434f, {0.09f, 0.045f, 0.32f});
    m.zone = ZoneMode::Patches;
    m.absorb_a = absorb({0.12f, 0.055f, 0.30f}, 0.20f);
    m.absorb_b = absorb({0.32f, 0.20f, 0.60f}, 0.24f);
    m.absorb_c = absorb({0.56f, 0.44f, 0.80f}, 0.34f);
    m.zones = {-0.10f, 0.14f, 0.12f, 0.5f};
    m.zone_freq = 1.5f;
    m.cloud = {8.0f, 3.0f, 0.55f, 0.8f};
    m.roughness = 0.12f;
    m.relief = {0.02f, 18.0f, 0.06f, 16.0f};
    m.steps = {0.10f, 1.3f, 5.0f};
    m.pits = {0.15f, 26.0f, 0.4f, 0.34f};
    auto quartz = clear_material("quartz, ridged", 1.545f, {0.36f, 0.32f, 0.34f});
    quartz.absorb_a = absorb({0.78f, 0.70f, 0.80f}, 0.5f);
    quartz.cloud = {5.0f, 1.6f, 0.60f, 0.0f};
    quartz.roughness = 0.24f;
    quartz.line_strength = 0.70f;
    quartz.line_freq = 15.0f;
    quartz.lines_across = true;
    quartz.relief = {0.0f, 1.0f, 0.85f, 11.0f};
    s.materials = {m, quartz};
    const CrystalFrame f = frame_from({0.012f, 1.0f, 0.10f}, {1.0f, -0.01f, 0.10f});
    const Vec3 c{-0.28f, 0.28f, 0.0f};
    parallel_growth(s, r, c, f, {0.72f, 0.42f, 0.34f}, 420, 0.012f, 0.055f, 0.012f, 0U, 0.0f);
    parallel_growth(s, r, {0.38f, 0.86f, -0.20f}, f, {0.44f, 0.14f, 0.22f}, 420, 0.012f, 0.06f, 0.040f, 0U, 0.0f);
    parallel_growth(s, r, {-0.62f, -0.36f, 0.02f}, f, {0.46f, 0.26f, 0.28f}, 260, 0.015f, 0.10f, 0.035f, 0U, 0.0f);
    for (int i = 0; i < 2600; ++i) { // staircase down to the quartz, following the diagonal
        const float t = r.unit(), w = r.size(0.010f, 0.055f, 1.5f);
        const Vec3 line = Vec3{std::lerp(-0.72f, 0.82f, t), std::lerp(-0.86f, 0.26f, t), 0.0f};
        const float off = r.range(-0.24f, 0.10f) * (0.4f + 0.6f * r.unit());
        const Vec3 p = line + Vec3{0.58f, -0.81f, 0.0f} * off + Vec3{0.0f, 0.0f, 0.33f - 0.75f * std::max(0.0f, off + 0.05f) - r.unit() * 0.05f};
        add_crystal(s, crystal_forms::box({w * r.range(0.7f, 1.8f), w * r.range(0.5f, 1.2f), w}, 0.0f, r), p, f, w, w, 0U, r.range(0.5f, 1.0f));
    }
    struct Part { Vec3 at, axis; float w, l; };
    for (const Part& p : {Part{{0.52f, -0.62f, -0.16f}, {-0.62f, 0.78f, 0.10f}, 0.62f, 1.10f}, {{0.98f, -0.10f, -0.42f}, {-0.45f, 0.88f, 0.0f}, 0.36f, 0.90f}, {{0.02f, -1.02f, -0.10f}, {-0.70f, 0.70f, 0.05f}, 0.38f, 0.80f}})
        add_crystal(s, crystal_forms::quartz(p.w, p.l, 0.06f, r), p.at, spin(crystal_frame(normalize3(p.axis)), 0.42f), p.w, p.l, 1U);
    aim(s, {0.0f, 0.06f, 1.0f}, {0.0f, -0.02f, 0.0f}, 2.30f);
    studio_lights(s, 0.9f, 0.8f, 0.36f, 0.16f);
    return s;
}

// Rose quartz: rounded knobs bristling with small pink points around a cloudy grey-tan heart
[[nodiscard]] inline SpecimenScene make_rose_quartz_specimen(std::uint32_t seed = 1U) {
    using namespace specimen_detail;
    SpecimenScene s{};
    s.name = "rose quartz crystals";
    Random r{pcg_u32(seed ^ 0x151U)};
    auto m = clear_material("rose quartz", 1.545f, {0.76f, 0.38f, 0.52f});
    m.absorb_a = absorb({0.96f, 0.68f, 0.79f}, 0.11f);
    m.cloud = {13.0f, 6.0f, 0.65f, 0.0f};
    m.roughness = 0.07f;
    auto lilac = m;
    lilac.name = "rose quartz, lilac";
    lilac.base = {0.64f, 0.42f, 0.60f};
    lilac.absorb_a = absorb({0.90f, 0.70f, 0.88f}, 0.10f);
    auto heart = clear_material("massive quartz", 1.545f, {0.40f, 0.33f, 0.29f});
    heart.absorb_a = absorb({0.80f, 0.69f, 0.61f}, 0.30f);
    heart.cloud = {13.0f, 2.2f, 0.70f, 0.0f};
    heart.roughness = 0.14f;
    heart.relief = {0.12f, 5.0f, 0.30f, 5.0f};
    heart.veils = {5.0f, 0.5f, 0.35f, 0.0f};
    auto shell = rock_material("layered crust", {0.70f, 0.52f, 0.50f}, {0.62f, 0.42f, 0.30f}, 3.5f, 0.8f, 0.35f);
    auto mica = rock_material("brown mica", {0.30f, 0.15f, 0.05f}, {0.14f, 0.07f, 0.03f}, 7.0f, 2.0f, 0.2f);
    auto pink = rock_material("pink body", {0.74f, 0.40f, 0.52f}, {0.70f, 0.46f, 0.56f}, 2.0f, 0.5f, 0.4f);
    s.materials = {m, lilac, heart, shell, mica, pink};
    const std::uint32_t sd = seed + 17U;
    const auto ring = [sd](Vec3 p) {
        float d = 1.0e9f;
        const auto add = [&](Vec3 c, float k) { d = blend_min(d, length3(p - c) - k, 0.12f); };
        add({-0.72f, 0.34f, 0.0f}, 0.30f); add({-0.40f, 0.44f, -0.05f}, 0.30f); add({-0.05f, 0.36f, -0.10f}, 0.24f); add({0.28f, 0.36f, -0.05f}, 0.25f); add({0.52f, 0.50f, 0.0f}, 0.28f);
        add({0.80f, 0.24f, 0.0f}, 0.32f); add({0.92f, -0.12f, 0.0f}, 0.30f); add({0.78f, -0.42f, 0.0f}, 0.26f); add({-0.82f, 0.02f, 0.0f}, 0.26f); add({-0.62f, -0.26f, 0.05f}, 0.28f); add({-0.50f, -0.52f, 0.0f}, 0.22f);
        d = blend_min(d, 0.8f * ellipsoid(p, {0.05f, -0.10f, -0.16f}, {0.85f, 0.44f, 0.24f}), 0.10f);
        return 0.85f * (d + 0.05f * fbm_3d(p * 4.0f, 4, sd));
    };
    set_host(s, ring, {-1.3f, -1.0f, -0.65f}, {1.4f, 1.0f, 0.55f}, 0.032f, 5U);
    const auto in_heart = [](Vec3 p) { return ellipsoid({p.x, p.y + 0.12f * p.x, 0.0f}, {0.02f, 0.02f, 0.0f}, {0.62f, 0.22f, 1.0f}) < 0.05f * fbm_3d(p * 6.0f, 3, 4U); };
    const SurfaceSampler at{s.host_mesh};
    for (int i = 0; i < 15000; ++i) {
        const SurfacePoint q = at.pick(r);
        if (q.p.z < -0.42f || in_heart(q.p) || (q.p.y < -0.36f && std::abs(q.p.x - 0.12f) < 0.46f)) continue;
        const float w = r.size(0.012f, 0.050f, 1.8f), l = w * r.range(1.1f, 1.9f);
        add_crystal(s, crystal_forms::quartz(w, l, 0.06f, r), q.p + q.n * (0.45f * l), spin(crystal_frame(normalize3(q.n + r.dir() * 0.48f)), r.unit()), w, l, fbm_3d(q.p * 2.0f, 3, sd + 5U) > 0.12f ? 1U : 0U, r.range(0.6f, 1.3f));
    }
    for (int i = 0; i < 70; ++i) { // cloudy heart: large broken pieces
        const float w = r.range(0.07f, 0.18f);
        const Vec3 p{r.range(-0.52f, 0.56f), r.range(-0.14f, 0.16f), 0.05f};
        if (in_heart(p)) add_crystal(s, crystal_forms::grain(w, r, 10), {p.x, p.y, p.z - 0.5f * w + 0.09f}, crystal_frame(r.dir()), w, w, 2U);
    }
    for (int k = 0; k < 7; ++k) // thin layers under the heart, like onion skins
        for (int i = 0; i < 26; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / 26.0f, x = std::lerp(-0.40f, 0.62f, t), g = 0.045f;
            const float y = -0.34f - 0.050f * static_cast<float>(k) + (0.16f - 0.012f * static_cast<float>(k)) * (1.0f - 4.0f * (t - 0.5f) * (t - 0.5f));
            add_crystal(s, crystal_forms::disc(g * 1.5f, 0.010f, 8, r), {x, y + 0.012f * r.unit() + 0.045f * fbm_3d({3.0f * x, static_cast<float>(k), 0.0f}, 3, sd), 0.10f - 0.018f * static_cast<float>(k) + 0.02f * r.unit()}, crystal_frame(normalize3({2.0f * (t - 0.5f) * 0.5f, 1.0f, 0.30f + 0.12f * r.unit()})), g * 1.5f, 0.010f, k % 3 == 0 ? 0U : 3U, r.range(0.85f, 1.1f));
        }
    for (int i = 0; i < 260; ++i) {
        const Vec3 p{-0.80f + r.range(-0.12f, 0.16f), r.range(-0.52f, -0.02f), r.range(0.0f, 0.25f)};
        if (std::abs(s.host(p)) > 0.05f) continue;
        const float w = r.size(0.012f, 0.045f);
        add_crystal(s, crystal_forms::disc(w, 0.2f * w, 6, r), p, crystal_frame(r.dir()), w, 0.2f * w, 4U);
    }
    const Vec3 big{-0.80f, 0.40f, 0.26f};
    add_crystal(s, crystal_forms::quartz(0.17f, 0.22f, 0.10f, r), big, spin(crystal_frame(normalize3({-0.25f, 0.8f, 0.65f})), 0.3f), 0.17f, 0.22f, 0U, 0.5f);
    aim(s, {0.0f, 0.10f, 1.0f}, {0.03f, -0.05f, 0.0f}, 2.80f);
    studio_lights(s, 1.25f, 0.8f, 0.9f, 1.0f);
    return s;
}

} // namespace dve::geo
