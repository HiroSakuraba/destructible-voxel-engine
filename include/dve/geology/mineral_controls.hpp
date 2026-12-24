#pragma once
// ============================================================================
// DVE-ProceduralGeology — One set of dials for every mineral specimen (MIT)
//
//   SpecimenControls c;
//   set_control(c, "growth", "0.6");          // same names in the renderer (--set) and the node graph
//   apply_controls(scene, c);                 // any scene from all_specimens(), before drawing or building
//
// All dials left alone change nothing. The strength dials act on the shape: brittle crystals
// snap and crack, crystals with little ductile strength sag and bend, soft ones wear round and dull.
// ============================================================================

#include "mineral_specimens.hpp"

#include <cstdlib>
#include <span>
#include <string_view>

namespace dve::geo {

struct SpecimenControls {
    std::uint32_t seed{1U};          // another specimen of the same kind; used when the scene is made
    float growth{1.0f};              // 0 bare rock .. 1 full grown .. 2 twice the size; crystals start at different times
    float elongation{1.0f};          // 0.3 stubby .. 3 needle-like
    float symmetry{0.0f};            // 1 every like face equal .. 0 natural .. -1 strongly lopsided
    float twist{0.0f};               // each crystal turned at random, up to this many degrees
    Vec3  rotation{};                // whole specimen, degrees about x, y and z
    float hue{0.0f};                 // degrees round the colour wheel
    float saturation{1.0f}, brightness{1.0f};
    Vec3  tint{1.0f, 1.0f, 1.0f};
    float veining{0.0f};             // 0 none .. 1 dense: mineral veins in solid parts, healed fractures in clear ones
    Vec3  vein_color{0.78f, 0.74f, 0.66f};
    float vein_scale{3.0f};          // veins per unit
    float vein_width{0.06f};
    float translucence{0.0f};        // -1 milky .. 0 natural .. 1 clear; above 0 solid crystals let light in too
    float roughness{0.0f};           // -1 polished .. 0 natural .. 1 matt
    float emission{0.0f};            // light given off by the crystals themselves
    Vec3  emission_color{1.0f, 0.45f, 0.12f};
    float radiance{1.0f};            // strength of the lights falling on the specimen
    float brittleness{0.0f};         // 0 whole .. 1 most crystals snapped and cracked
    float ductile_strength{1.0f};    // 1 stiff .. 0 long crystals sag and curl
    float hardness{0.0f};            // Mohs 1..10; 0 = leave as made. Soft minerals wear round and dull
    float scratches{0.0f};           // 0 none .. 1 covered: fine scratches on the faces
    float fractures{0.0f};           // 0 none .. 1 many: small cracks; inside clear crystals they flash like mirrors
    float divots{0.0f};              // 0 none .. 1 many: shell-shaped pieces broken out of edges and faces
    float inclusions{0.0f};          // 0 none .. 1 full: things trapped inside clear crystals
    float inclusion_type{0.0f};      // 0 a mix, 1 bubbles, 2 needles, 3 specks
    Vec3  inclusion_color{0.42f, 0.22f, 0.08f}; // needles and specks
    float flaw_size{1.0f};           // of the cracks, divots and inclusions
};

struct ControlInfo { const char* name; float low, high; bool is_vector; const char* help; };
[[nodiscard]] inline std::span<const ControlInfo> control_list() noexcept {
    static constexpr std::array<ControlInfo, 29> all{{
        {"seed", 0.0f, 4294967040.0f, false, "another specimen of the same kind"}, {"growth", 0.0f, 3.0f, false, "0 bare rock, 1 full grown, 2 twice the size"},
        {"elongation", 0.2f, 5.0f, false, "below 1 stubby, above 1 needle-like"}, {"symmetry", -1.0f, 1.0f, false, "1 perfect, 0 natural, -1 lopsided"},
        {"twist", 0.0f, 180.0f, false, "random turn of each crystal, degrees"}, {"rotation", -360.0f, 360.0f, true, "turn the specimen, degrees x,y,z"},
        {"hue", -360.0f, 360.0f, false, "degrees round the colour wheel"}, {"saturation", 0.0f, 4.0f, false, "0 grey, 1 natural"},
        {"brightness", 0.0f, 4.0f, false, "of the mineral colours"}, {"tint", 0.0f, 4.0f, true, "colour multiplier r,g,b"},
        {"veining", 0.0f, 1.0f, false, "veins in solids, healed fractures in clear crystals"}, {"vein_color", 0.0f, 1.0f, true, "r,g,b"},
        {"vein_scale", 0.1f, 60.0f, false, "veins per unit"}, {"vein_width", 0.001f, 0.5f, false, "share of the space between veins"},
        {"translucence", -1.0f, 1.0f, false, "-1 milky, 0 natural, 1 clear"}, {"roughness", -1.0f, 1.0f, false, "-1 polished, 0 natural, 1 matt"},
        {"emission", 0.0f, 100.0f, false, "own light"}, {"emission_color", 0.0f, 1.0f, true, "r,g,b"},
        {"radiance", 0.0f, 20.0f, false, "strength of the lights"}, {"brittleness", 0.0f, 1.0f, false, "share of snapped, cracked crystals"},
        {"ductile_strength", 0.0f, 1.0f, false, "1 stiff, 0 long crystals sag and curl"}, {"hardness", 0.0f, 10.0f, false, "Mohs; soft minerals wear round and dull; 0 = as made"},
        {"scratches", 0.0f, 1.0f, false, "fine scratches on the faces"}, {"fractures", 0.0f, 1.0f, false, "small cracks, inside and at the surface"},
        {"divots", 0.0f, 1.0f, false, "pieces chipped out of edges and faces"}, {"inclusions", 0.0f, 1.0f, false, "things trapped inside clear crystals"},
        {"inclusion_type", 0.0f, 3.0f, false, "0 a mix, 1 bubbles, 2 needles, 3 specks"}, {"inclusion_color", 0.0f, 1.0f, true, "needles and specks, r,g,b"},
        {"flaw_size", 0.2f, 5.0f, false, "of the cracks, divots and inclusions"}}};
    return all;
}

// False when the name is unknown or the value is not a number (three numbers for colours and rotation) within its range
[[nodiscard]] inline bool set_control(SpecimenControls& c, std::string_view name, const std::string& value) {
    std::array<float, 3> v{};
    int count = 0;
    const char* at = value.c_str();
    while (count < 3) {
        char* end = nullptr;
        v[static_cast<std::size_t>(count)] = std::strtof(at, &end);
        if (end == at || !std::isfinite(v[static_cast<std::size_t>(count)])) return false;
        ++count;
        at = end;
        if (*at == '\0') break;
        if (*at++ != ',') return false;
    }
    if (*at != '\0') return false;
    for (const auto& k : control_list()) {
        if (name != k.name) continue;
        if (count != (k.is_vector ? 3 : 1)) return false;
        for (int i = 0; i < count; ++i) if (v[static_cast<std::size_t>(i)] < k.low || v[static_cast<std::size_t>(i)] > k.high) return false;
        const Vec3 rgb{v[0], v[1], v[2]};
        const std::string_view n = name;
        if (n == "seed") c.seed = static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
        else if (n == "growth") c.growth = v[0];
        else if (n == "elongation") c.elongation = v[0];
        else if (n == "symmetry") c.symmetry = v[0];
        else if (n == "twist") c.twist = v[0];
        else if (n == "rotation") c.rotation = rgb;
        else if (n == "hue") c.hue = v[0];
        else if (n == "saturation") c.saturation = v[0];
        else if (n == "brightness") c.brightness = v[0];
        else if (n == "tint") c.tint = rgb;
        else if (n == "veining") c.veining = v[0];
        else if (n == "vein_color") c.vein_color = rgb;
        else if (n == "vein_scale") c.vein_scale = v[0];
        else if (n == "vein_width") c.vein_width = v[0];
        else if (n == "translucence") c.translucence = v[0];
        else if (n == "roughness") c.roughness = v[0];
        else if (n == "emission") c.emission = v[0];
        else if (n == "emission_color") c.emission_color = rgb;
        else if (n == "radiance") c.radiance = v[0];
        else if (n == "brittleness") c.brittleness = v[0];
        else if (n == "ductile_strength") c.ductile_strength = v[0];
        else if (n == "hardness") c.hardness = v[0];
        else if (n == "scratches") c.scratches = v[0];
        else if (n == "fractures") c.fractures = v[0];
        else if (n == "divots") c.divots = v[0];
        else if (n == "inclusions") c.inclusions = v[0];
        else if (n == "inclusion_type") c.inclusion_type = v[0];
        else if (n == "inclusion_color") c.inclusion_color = rgb;
        else c.flaw_size = v[0];
        return true;
    }
    return false;
}

// Hue in degrees, saturation and brightness as factors
[[nodiscard]] inline Vec3 adjust_color(Vec3 c, float hue, float saturation, float brightness, Vec3 tint = {1.0f, 1.0f, 1.0f}) noexcept {
    const float hi = std::max({c.x, c.y, c.z}), lo = std::min({c.x, c.y, c.z}), d = hi - lo;
    float h = d <= 1.0e-7f ? 0.0f : (hi == c.x ? (c.y - c.z) / d : (hi == c.y ? 2.0f + (c.z - c.x) / d : 4.0f + (c.x - c.y) / d));
    h += hue / 60.0f;
    const float s = hi <= 1.0e-7f ? 0.0f : std::min(1.0f, saturation * d / hi), v = hi * brightness;
    const auto part = [&](float n) { float k = std::fmod(n + h, 6.0f); if (k < 0.0f) k += 6.0f; return v * (1.0f - s * std::clamp(std::min(k, 4.0f - k), 0.0f, 1.0f)); };
    return Vec3{part(5.0f), part(3.0f), part(1.0f)} * tint;
}

namespace control_detail {
[[nodiscard]] inline Vec3 turn(Vec3 v, Vec3 axis, float a) noexcept { // rotation about a unit axis
    return v * std::cos(a) + cross3(axis, v) * std::sin(a) + axis * (dot3(axis, v) * (1.0f - std::cos(a)));
}
[[nodiscard]] inline Vec3 turn_xyz(Vec3 p, Vec3 a) noexcept { return turn(turn(turn(p, {1, 0, 0}, a.x), {0, 1, 0}, a.y), {0, 0, 1}, a.z); }
[[nodiscard]] inline Vec3 unturn_xyz(Vec3 p, Vec3 a) noexcept { return turn(turn(turn(p, {0, 0, 1}, -a.z), {0, 1, 0}, -a.y), {1, 0, 0}, -a.x); }
inline void turn_frame(CrystalFrame& f, Vec3 axis, float a) noexcept { f = {turn(f.u, axis, a), turn(f.axis, axis, a), turn(f.v, axis, a)}; }

// Bounds of a changed crystal; false when nothing is left of it
[[nodiscard]] inline bool refit(SpecimenCrystal& c) {
    if (c.form.empty()) { const Vec3 r{c.half_width, c.half_width, c.half_width}; c.lo = c.center - r; c.hi = c.center + r; return c.half_width > 1.0e-5f; }
    specimen_detail::Bounds b{};
    for (const Vec3 p : specimen_detail::corners(c.form)) { const Vec3 q = c.center + c.frame.to_world(p); b.add(q, q); }
    c.lo = b.lo;
    c.hi = b.hi;
    return b.lo.x < b.hi.x;
}

inline void adjust_material(SpecimenMaterial& m, const SpecimenControls& c, bool on_host) {
    const auto color = [&](Vec3 v) { return adjust_color(v, c.hue, c.saturation, c.brightness, c.tint); };
    if (c.hue != 0.0f || c.saturation != 1.0f || c.brightness != 1.0f || c.tint.x != 1.0f || c.tint.y != 1.0f || c.tint.z != 1.0f) {
        m.base = color(m.base);
        m.base2 = color(m.base2);
        for (Vec3* a : {&m.absorb_a, &m.absorb_b, &m.absorb_c}) { // change the colour that light takes on after a typical path
            const float mean = (a->x + a->y + a->z) / 3.0f;
            if (mean <= 1.0e-6f) continue;
            const Vec3 t = color({std::exp(-a->x / mean), std::exp(-a->y / mean), std::exp(-a->z / mean)});
            *a = specimen_detail::absorb({std::min(t.x, 0.995f), std::min(t.y, 0.995f), std::min(t.z, 0.995f)}, 1.0f / mean);
        }
    }
    const float t = c.translucence;
    if (t > 0.0f && m.kind == OpticKind::Opaque && !on_host) {
        m.kind = OpticKind::Clear;
        const Vec3 deep{std::sqrt(clamp01(m.base.x)), std::sqrt(clamp01(m.base.y)), std::sqrt(clamp01(m.base.z))};
        m.absorb_a = m.absorb_b = m.absorb_c = specimen_detail::absorb(deep, 0.03f + 0.30f * t);
        m.cloud = {70.0f * std::pow(1.0f - t, 2.0f) + 1.0f, 3.0f, 0.95f, 0.0f};
    } else if (t > 0.0f && m.kind == OpticKind::Clear) {
        for (Vec3* a : {&m.absorb_a, &m.absorb_b, &m.absorb_c}) *a = *a * (1.0f - 0.75f * t);
        m.cloud[0] *= 1.0f - 0.95f * t;
        m.pits[3] *= 1.0f - t;
        m.stain_amount *= 1.0f - 0.8f * t;
    } else if (t < 0.0f && m.kind == OpticKind::Clear) {
        m.cloud[0] = std::max(m.cloud[0], 1.0f) + 45.0f * t * t;
        m.cloud[2] = std::max(m.cloud[2], 0.35f - 0.6f * t);
    }
    if (c.roughness < 0.0f) { m.roughness *= 1.0f + 0.95f * c.roughness; m.relief[2] *= 1.0f + c.roughness; m.pits[0] *= 1.0f + c.roughness; }
    if (c.roughness > 0.0f) m.roughness += (0.75f - std::min(m.roughness, 0.75f)) * c.roughness;
    if (c.emission > 0.0f && !on_host) m.emission = c.emission_color * c.emission;
    if (c.veining > 0.0f) {
        if (m.kind == OpticKind::Clear) {
            m.veils = {std::min(24.0f, m.veils[0] + 14.0f * c.veining), std::max(m.veils[1], 0.4f + 0.5f * c.veining), std::max(m.veils[2], 0.15f + 0.25f * c.veining), m.veils[3]};
        } else {
            m.vein_color = c.vein_color;
            m.vein = {c.veining, c.vein_scale, c.vein_width};
        }
    }
    if (c.brittleness > 0.0f) {
        m.edge_round *= 1.0f - 0.8f * c.brittleness;
        if (m.kind == OpticKind::Clear) m.veils = {std::min(24.0f, m.veils[0] + 8.0f * c.brittleness), std::max(m.veils[1], 0.8f * c.brittleness), std::max(m.veils[2], 0.25f * c.brittleness), m.veils[3]};
    }
    if (c.hardness > 0.0f) {
        const float wear = clamp01((7.0f - c.hardness) / 6.0f); // quartz dust, Mohs 7, scratches everything softer
        m.edge_round = 0.004f + 0.075f * wear;
        m.roughness = std::min(0.8f, m.roughness + 0.28f * wear);
        m.pits[3] = std::max(m.pits[3], 0.22f * wear);
        if (c.hardness >= 7.0f) m.roughness *= 0.8f;
    }
    if (c.scratches > 0.0f && !on_host) {
        m.scratches = c.scratches;
        m.roughness = std::min(0.8f, m.roughness + 0.010f * c.scratches); // the finest ones only dull the shine
    }
    m.inclusion_color = c.inclusion_color;
}

// Way from o along d to the crystal's face, in its own frame; which face goes to `face`
[[nodiscard]] inline float face_along(const CrystalForm& f, Vec3 o, Vec3 d, std::size_t& face) noexcept {
    float best = 1.0e9f;
    for (std::size_t i = 0; i < f.size(); ++i) {
        const float dn = dot3(f[i].n, d);
        if (dn < 1.0e-6f) continue;
        if (const float t = (f[i].d - dot3(f[i].n, o)) / dn; t < best) { best = t; face = i; }
    }
    return std::max(best, 0.0f);
}

// Cracks, chips and inclusions for one crystal. Every crystal gets its own, and they stay with it when it moves.
inline void add_flaws(SpecimenCrystal& k, bool clear, const SpecimenControls& c) {
    if (k.form.empty() || k.half_width < 0.012f) return;
    specimen_detail::Random r{pcg_u32(k.id ^ (c.seed * 0x2545F491U) ^ 0xF1A35U)};
    float thin = 1.0e9f; // half the thickness, so a chip never goes right through a plate
    for (const auto& f : k.form) if (!(k.slice && std::abs(f.n.y) > 0.99f)) thin = std::min(thin, f.d);
    const float w = std::clamp(2.2f * thin, 0.05f * k.half_width, k.half_width), size = c.flaw_size, l = std::max(k.half_length, 1.0e-4f);
    const auto amount = [&](float share, float most) { return static_cast<int>(share * most * r.range(0.6f, 1.0f) * std::min(1.0f, w / 0.05f) + r.unit()); };
    // A point on the long axis that lies inside
    const auto heart = [&] {
        Vec3 o{0.0f, r.range(-0.92f, 0.92f) * l, 0.0f};
        for (int i = 0; i < 8; ++i) {
            bool in = true;
            for (const auto& f : k.form) in = in && dot3(f.n, o) < f.d;
            if (in) break;
            o = o * 0.6f;
        }
        return o;
    };
    const auto end_face = [&](std::size_t i) { return k.slice && std::abs(k.form[i].n.y) > 0.99f; };
    struct Spot { Vec3 p{}, out{}; std::size_t face{0U}; bool good{false}; };
    const auto on_face = [&] {
        Spot s{};
        for (int tries = 0; tries < 6 && !s.good; ++tries) {
            const Vec3 o = heart(), d = r.dir();
            s.p = o + d * face_along(k.form, o, d, s.face);
            s.out = k.form[s.face].n;
            s.good = !end_face(s.face);
        }
        return s;
    };
    // Slide along the face to its nearest edge
    const auto on_edge = [&] {
        Spot s = on_face();
        if (!s.good) return s;
        float best = 1.0e9f;
        Vec3 way{};
        std::size_t other = s.face;
        for (std::size_t i = 0; i < k.form.size(); ++i) {
            const Vec3 u = k.form[i].n - s.out * dot3(k.form[i].n, s.out);
            const float len = length3(u);
            if (i == s.face || len < 0.05f) continue;
            const float t = (k.form[i].d - dot3(k.form[i].n, s.p)) / len; // the slope along u / len is len
            if (t < best) { best = t; way = u * (1.0f / len); other = i; }
        }
        if (other == s.face || end_face(other)) { s.good = false; return s; }
        s.p = s.p + way * std::max(best, 0.0f);
        s.out = normalize3(s.out + k.form[other].n);
        return s;
    };
    for (int i = amount(c.divots, 14.0f); i > 0; --i) {
        const bool edge = r.unit() < 0.72f;
        const Spot s = edge ? on_edge() : on_face();
        if (!s.good) continue;
        CrystalFlaw f{};
        f.r = w * size * (edge ? r.size(0.13f, 0.55f, 1.35f) : r.size(0.12f, 0.42f, 1.3f));
        f.p = s.p + (edge ? normalize3(s.out + r.dir() * 0.45f) : s.out) * (f.r * (edge ? r.range(0.35f, 0.75f) : r.range(0.70f, 0.90f)));
        f.a = normalize3(s.p - f.p + r.dir() * (0.9f * length3(s.p - f.p)));
        f.seed = r.bits();
        k.flaws.push_back(f);
    }
    for (int i = amount(c.fractures, 9.0f); i > 0; --i) {
        const bool outside = r.unit() < 0.45f; // starts at an edge and runs inward
        CrystalFlaw f{};
        f.kind = FlawKind::Crack;
        f.r = w * size * r.size(0.16f, 0.75f, 1.3f);
        if (outside) {
            const Spot s = on_edge();
            if (!s.good) continue;
            f.p = s.p - s.out * (0.45f * f.r);
        } else {
            std::size_t face = 0U;
            const Vec3 o = heart(), d = r.dir();
            f.p = o + d * (face_along(k.form, o, d, face) * r.range(0.1f, 0.85f));
        }
        f.a = r.dir();
        f.seed = r.bits();
        k.flaws.push_back(f);
    }
    if (!clear || c.inclusions <= 0.0f) return;
    const int kind = std::clamp(static_cast<int>(c.inclusion_type + 0.5f), 0, 3);
    const auto inside = [&](Vec3 p) { for (const auto& f : k.form) if (dot3(f.n, p) > f.d - 0.01f * w) return false; return true; };
    if (kind == 0 || kind == 1) { // bubbles lie in sheets, where a crack once healed
        const Vec3 mid = heart(), n = r.dir();
        const CrystalFrame sheet = crystal_frame(n);
        for (int i = amount(c.inclusions, kind == 1 ? 44.0f : 18.0f); i > 0; --i) {
            const bool stray = r.unit() < 0.3f;
            const float a = r.range(0.0f, 6.2831853f), q = w * 1.1f * std::sqrt(r.unit());
            CrystalFlaw f{};
            f.kind = FlawKind::Bubble;
            f.p = stray ? heart() + r.dir() * (w * r.range(0.0f, 0.8f)) : mid + sheet.u * (q * std::cos(a)) + sheet.v * (q * std::sin(a)) + n * (w * 0.06f * r.range(-1.0f, 1.0f));
            f.r = w * size * r.size(0.012f, 0.075f, 1.8f);
            f.seed = r.bits();
            if (inside(f.p)) k.flaws.push_back(f);
        }
    }
    if (kind == 0 || kind == 2) { // needles grow from a few places
        const std::array<Vec3, 3> root{heart(), heart(), heart()};
        for (int i = amount(c.inclusions, kind == 2 ? 34.0f : 12.0f); i > 0; --i) {
            const float half = w * size * r.range(0.25f, 0.95f);
            CrystalFlaw f{};
            f.kind = FlawKind::Needle;
            f.a = r.dir() * half;
            f.p = root[r.bits() % 3U] + r.dir() * (0.35f * w) + f.a * 0.7f;
            f.r = w * std::sqrt(size) * r.range(0.004f, 0.011f);
            f.seed = r.bits();
            if (inside(f.p)) k.flaws.push_back(f);
        }
    }
    if (kind == 0 || kind == 3) { // specks settled on the faces of a younger, smaller crystal
        const float then = r.range(0.45f, 0.8f);
        for (int i = amount(c.inclusions, kind == 3 ? 46.0f : 18.0f); i > 0; --i) {
            std::size_t face = 0U;
            const Vec3 o = heart() * then, d = r.dir();
            CrystalFlaw f{};
            f.kind = FlawKind::Speck;
            f.p = o + d * (face_along(k.form, o, d, face) * then * r.range(0.93f, 1.0f));
            f.r = w * size * r.size(0.008f, 0.040f, 2.2f);
            f.seed = r.bits();
            if (inside(f.p)) k.flaws.push_back(f);
        }
    }
}
} // namespace control_detail

inline void apply_controls(SpecimenScene& s, const SpecimenControls& c) {
    using namespace control_detail;
    std::vector<std::uint8_t> on_host(s.materials.size());
    if (s.host) {
        on_host[s.host_material] = 1U;
        if (s.host_paint) for (const Vec3 p : s.host_mesh.positions) on_host[s.host_paint(p).material] = 1U;
    }
    for (std::size_t i = 0; i < s.materials.size(); ++i) adjust_material(s.materials[i], c, on_host[i] != 0U);
    for (auto& l : s.lights) l.color = l.color * c.radiance;
    s.ambient = s.ambient * c.radiance;

    const bool reshape = c.growth != 1.0f || c.elongation != 1.0f || c.symmetry != 0.0f || c.twist != 0.0f || c.brittleness > 0.0f || c.ductile_strength < 1.0f;
    if (reshape && !s.crystals.empty()) {
        // Small crystals that sit on a large one move with it
        std::vector<std::uint32_t> order(s.crystals.size()), seat(s.crystals.size(), 0xFFFFFFFFU);
        for (std::uint32_t i = 0; i < order.size(); ++i) order[i] = i;
        const auto size = [&](std::uint32_t i) { return s.crystals[i].half_width * s.crystals[i].half_width * s.crystals[i].half_length; };
        std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return size(a) > size(b); });
        const auto root = [](const SpecimenCrystal& k) { return k.form.empty() ? k.center : k.center - k.frame.axis * k.half_length; };
        for (std::size_t i = 1; i < order.size(); ++i) {
            const SpecimenCrystal& k = s.crystals[order[i]];
            for (std::size_t j = 0; j < std::min<std::size_t>(i, 64U) && seat[order[i]] == 0xFFFFFFFFU; ++j)
                if (size(order[j]) > 20.0f * size(order[i]) && std::min(crystal_distance(s.crystals[order[j]], k.center), crystal_distance(s.crystals[order[j]], root(k))) < 0.5f * k.half_width) seat[order[i]] = order[j];
        }
        struct Change { Vec3 root{}, axis{}; float scale{1.0f}, turned{0.0f}; };
        std::vector<Change> change(s.crystals.size());
        for (std::size_t i = 0; i < s.crystals.size(); ++i) {
            const SpecimenCrystal& k = s.crystals[i];
            specimen_detail::Random r{pcg_u32(k.id ^ (c.seed * 0x9E3779B9U))};
            const float start = 0.6f * r.unit();
            change[i] = {root(k), r.dir(), c.growth >= 1.0f ? c.growth : std::max(0.0f, (c.growth - start) / (1.0f - start)), c.twist * 0.01745329f * r.range(-1.0f, 1.0f)};
        }
        std::vector<SpecimenCrystal> out;
        out.reserve(s.crystals.size());
        for (std::size_t i = 0; i < s.crystals.size(); ++i) {
            SpecimenCrystal k = s.crystals[i];
            specimen_detail::Random r{pcg_u32(k.id ^ (c.seed * 0x51ED270BU) ^ 0xC0FFEEU)};
            const Change& me = change[i];
            if (me.scale <= 0.02f) continue;
            Vec3 foot = me.root;
            const float stretch = k.form.empty() ? 1.0f : c.elongation;
            const Vec3 up = turn(k.frame.axis, me.axis, me.turned);
            Vec3 middle = foot + (k.form.empty() ? Vec3{} : up * (k.half_length * me.scale * stretch));
            turn_frame(k.frame, me.axis, me.turned);
            if (seat[i] != 0xFFFFFFFFU) {
                const Change& b = change[seat[i]];
                if (b.scale <= 0.02f) continue;
                const Vec3 moved = b.root + turn((middle - b.root) * b.scale, b.axis, b.turned);
                turn_frame(k.frame, b.axis, b.turned);
                middle = moved;
            }
            k.center = middle;
            for (auto& q : k.form) { // stretch along y: planes turn with the inverse, then keep unit length
                const Vec3 n{q.n.x, q.n.y / stretch, q.n.z};
                const float len = length3(n);
                q = {n * (1.0f / len), q.d * me.scale / len};
            }
            k.half_width *= me.scale;
            k.half_length *= me.scale * stretch;
            if (c.symmetry > 0.0f) {
                const CrystalForm was = k.form;
                for (auto& q : k.form) {
                    float sum = 0.0f, count = 0.0f;
                    for (const auto& o : was) if (std::abs(std::abs(o.n.y) - std::abs(q.n.y)) < 0.04f) { sum += o.d; count += 1.0f; }
                    q.d += (sum / count - q.d) * c.symmetry;
                }
            } else if (c.symmetry < 0.0f) {
                for (auto& q : k.form) { q.n = normalize3(q.n + r.dir() * (-0.22f * c.symmetry)); q.d *= 1.0f - c.symmetry * r.range(-0.38f, 0.22f); }
            }
            if (c.brittleness > 0.0f && !k.form.empty() && r.unit() < 0.85f * c.brittleness) {
                const Vec3 n = normalize3(Vec3{0.0f, r.unit() < 0.8f ? 1.0f : -1.0f, 0.0f} + r.dir() * 0.75f);
                float reach = 0.0f;
                for (const Vec3 p : specimen_detail::corners(k.form)) reach = std::max(reach, dot3(n, p));
                k.form.push_back({n, reach * (1.0f - c.brittleness * r.range(0.12f, 0.75f))});
            }
            const float slender = k.half_length / std::max(k.half_width, 1.0e-6f);
            if (c.ductile_strength < 1.0f && !k.form.empty() && slender > 2.0f && k.half_width > 0.012f) { // bend: short slices along an arc
                constexpr int slices = 6;
                const float total = (1.0f - c.ductile_strength) * std::min(1.5f, 0.16f * slender) * r.range(0.6f, 1.2f), step = 2.0f * k.half_length / static_cast<float>(slices);
                Vec3 sag = cross3(k.frame.axis, Vec3{0.0f, -1.0f, 0.0f}) + r.dir() * 0.25f;
                sag = normalize3(sag - k.frame.axis * dot3(sag, k.frame.axis));
                Vec3 at = k.center - k.frame.axis * k.half_length;
                CrystalFrame f = k.frame;
                for (int j = 0; j < slices; ++j) {
                    SpecimenCrystal part = k;
                    const float y0 = -k.half_length + step * static_cast<float>(j), over = k.half_width * std::abs(total) / static_cast<float>(slices) + 1.0e-4f;
                    part.frame = f;
                    part.center = at - f.axis * y0; // slices share the crystal's own coordinates, so bands run on
                    if (j > 0) part.form.push_back({{0.0f, -1.0f, 0.0f}, -(y0 - over)});
                    if (j + 1 < slices) part.form.push_back({{0.0f, 1.0f, 0.0f}, y0 + step + over});
                    part.slice = true;
                    if (refit(part)) out.push_back(std::move(part));
                    at = at + f.axis * step;
                    turn_frame(f, sag, total / static_cast<float>(slices));
                }
                continue;
            }
            if (refit(k)) out.push_back(std::move(k));
        }
        s.crystals = std::move(out);
    }
    if (c.divots > 0.0f || c.fractures > 0.0f || c.inclusions > 0.0f)
        for (auto& k : s.crystals) add_flaws(k, s.materials[k.material].kind == OpticKind::Clear, c);

    if (c.rotation.x != 0.0f || c.rotation.y != 0.0f || c.rotation.z != 0.0f) {
        const Vec3 a = c.rotation * 0.01745329f, pivot = s.target;
        const float before = specimen_bounds(s).first.y;
        for (auto& k : s.crystals) {
            k.center = pivot + turn_xyz(k.center - pivot, a);
            k.frame = {turn_xyz(k.frame.u, a), turn_xyz(k.frame.axis, a), turn_xyz(k.frame.v, a)};
            (void)refit(k);
        }
        for (auto& p : s.host_mesh.positions) p = pivot + turn_xyz(p - pivot, a);
        for (auto& n : s.host_mesh.normals) n = turn_xyz(n, a);
        const float lift = s.floor_reflect > 0.0f || s.backdrop == Backdrop::WhiteTable ? before - specimen_bounds(s).first.y : 0.0f; // stay on the table
        for (auto& k : s.crystals) { k.center.y += lift; (void)refit(k); }
        for (auto& p : s.host_mesh.positions) p.y += lift;
        const Vec3 up{0.0f, lift, 0.0f};
        if (s.host) {
            s.host = [f = std::move(s.host), a, pivot, up](Vec3 p) { return f(pivot + unturn_xyz(p - up - pivot, a)); };
            if (s.host_paint) s.host_paint = [f = std::move(s.host_paint), a, pivot, up](Vec3 p) { return f(pivot + unturn_xyz(p - up - pivot, a)); };
            specimen_detail::Bounds b{};
            for (const Vec3 p : s.host_mesh.positions) b.add(p, p);
            const Vec3 pad{s.host_cell, s.host_cell, s.host_cell};
            s.host_min = b.lo - pad;
            s.host_max = b.hi + pad;
        }
    }
}

[[nodiscard]] inline SpecimenScene make_specimen(const SpecimenMaker& m, const SpecimenControls& c) {
    SpecimenScene s = m.make(c.seed);
    apply_controls(s, c);
    return s;
}

} // namespace dve::geo
