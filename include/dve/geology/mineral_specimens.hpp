#pragma once
// ============================================================================
// DVE-ProceduralGeology — Mineral specimens with mixed crystals, sizes and host rock (MIT)
//
// A specimen is a set of exact flat-faced crystals (and small balls) growing on an optional
// host rock. Each mineral has its own optics: colour zones, clouds, fractures, needles, surface
// films and ultraviolet glow. The same specimen can be used three ways:
//   pack_specimen()       buffers for shaders/crystal_specimen.hlsl (light really passes through)
//   specimen_shape()      a ProceduralShape for build_voxels() and build_polygons()
//   specimen_facet_mesh() every crystal as its exact flat faces, plus the host rock
// ============================================================================

#include "geology_math.hpp"
#include "mineral_habits.hpp"
#include "rock_structure.hpp"
#include "shape_builders.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace dve::geo {

struct FacePlane {
    Vec3  n{};
    float d{0.0f};
};
using CrystalForm = std::vector<FacePlane>; // local frame, y along the crystal's long axis

enum class OpticKind : std::uint8_t { Opaque = 0, Clear, Metal, MetalPlate };
enum class ZoneMode : std::uint8_t { None = 0, AlongAxis, RimToCore, Patches };

// Light effects of gems. more: Star = rays (4, 6, 12), Change = share of warm light (-1 = that of the scene), Opal = share of dead patches
inline constexpr std::array<const char*, 7> kOpalPatterns{"patchy", "pinfire", "harlequin", "flash", "ribbon", "flame", "fleck"};
enum class GemEffect : std::uint8_t { None = 0, Opal, Star, CatsEye, Moon, Labrador, Change, Body }; // Body: a stone that is not clear; light spreads about inside it (player_stone.hlsli)

// Colour in opal lies in bars: thin, wavy sheets in dull opal ("potch"), often in brown ironstone. Shaders
// (player_gem.hlsli, OpalSeam) work it out in the same way, from sines alone so that picture and rules agree.
struct OpalSeam {
    int   bars{0};              // 0: colour everywhere, as in a finished stone
    float thick{0.10f};         // of a bar, half widths of the stone
    float gap{0.34f};           // from bar to bar
    float wave{0.06f};          // how far they swell up and down
    float dip_x{0.0f}, dip_z{0.0f}; // how steeply they lie
    float shift{0.0f};          // height of the middle one
    float rock{0.0f};           // half thickness of the opal between the ironstone; 0: no ironstone
    Vec3  phase{};              // from the seed
    float polish{1.0f};         // 0 as sawn, 1 a mirror
    int   natural{0};           // faces that are still as they broke, first in the form: glassy, not ground
    Vec3  origin{};             // where the middle of the worked stone lies in the uncut one
    // What spoils most rough opal, each from 0 (none)
    float uneven{};             // bars thin out, break off and wander
    float tongues{};            // up to three fingers of rock that reach in from the skin: how thick
    Vec3  tongue_tone{0.44f, 0.345f, 0.23f}; // their colour: sand, clay or ironstone, as the rock outside
    float cracks{};             // how many, up to 4; each runs in from one side
    int   ground{0};            // 1: the crystal tells how rough each face is
    int   dop{0};               // a stick is stuck to it: 1 with red wax, 2 with glue, on top; below 0: underneath
    float specks{};             // five dark inclusions: how big
    [[nodiscard]] bool plain() const noexcept { return bars <= 0 && tongues <= 0.0f && cracks < 0.5f && specks <= 0.0f; }
};
struct OpalSpot { float colour{1.0f}, rock{0.0f}, crack{0.0f}, speck{0.0f}; }; // 0 to 1: play of colour, ironstone, a crack, a dark inclusion
[[nodiscard]] inline OpalSpot opal_seam_at(const OpalSeam& s, Vec3 q) noexcept {
    if (s.plain()) return {};
    const auto smooth = [](float a, float b, float x) { const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    const float swell = s.wave * (std::sin(1.7f * q.x + s.phase.x) + 0.6f * std::sin(2.3f * q.z + s.phase.y) + 0.35f * std::sin(3.9f * (q.x + q.z) + s.phase.z)) + 0.07f * s.uneven * std::sin(4.6f * q.x + s.phase.y) * std::sin(5.1f * q.z + s.phase.x);
    const float y = q.y - s.shift - s.dip_x * q.x - s.dip_z * q.z - swell; OpalSpot out{s.bars > 0 ? 0.0f : 1.0f, 0.0f, 0.0f, 0.0f};
    for (int k = 0; k < s.bars; ++k) { // bars swell and pinch out, and not every one is bright
        const float n = static_cast<float>(k), middle = (n - 0.5f * static_cast<float>(s.bars - 1)) * s.gap;
        const float patch = std::sin(4.1f * q.x + s.phase.z + 1.7f * n) * std::sin(3.7f * q.z + s.phase.x + 2.9f * n) + 0.5f * std::sin(6.3f * (q.x - q.z) + s.phase.y + n);
        const float half = 0.5f * s.thick * (1.0f - s.uneven * smooth(0.0f, 0.7f, patch)) * std::max(0.0f, 0.85f + 0.55f * std::sin(1.3f * q.x + s.phase.y + 2.1f * n) + 0.40f * std::sin(1.9f * q.z + s.phase.z + 1.3f * n));
        out.colour = std::max(out.colour, (0.80f + 0.20f * std::sin(5.0f * s.phase.x + 2.4f * n)) * (1.0f - smooth(0.75f, 1.15f, std::abs(y - middle) / std::max(half, 1.0e-4f))));
    }
    if (s.rock > 0.0f) out.rock = smooth(-0.02f, 0.02f, std::abs(y) - s.rock * (1.0f + 0.25f * std::sin(2.9f * q.x + s.phase.z) * std::sin(2.2f * q.z + s.phase.x)));
    const Vec3 f = s.phase;
    if (s.tongues > 0.0f) for (int k = 0; k < 3; ++k) {
        const float n = static_cast<float>(k), a = 3.0f * f.x + 2.1f * n, b = 2.0f * f.y + 4.4f * n, c = 3.0f * f.z + 1.3f * n; const Vec3 way{std::sin(a), 0.7f * std::sin(b), std::sin(c)}, from = way * (1.15f / std::max(length3(way), 0.05f)), run = Vec3{0.35f * std::sin(b + 1.0f), 0.18f * std::sin(c + 2.0f), 0.35f * std::sin(a + 3.0f)} - from;
        const float along = std::clamp(dot3(q - from, run) / std::max(dot3(run, run), 1.0e-3f), 0.0f, 1.0f), wide = s.tongues * (0.21f - 0.15f * along) * (1.0f + 0.34f * std::sin(9.0f * q.x + f.x) * std::sin(8.0f * q.z + f.y) + 0.20f * std::sin(11.0f * q.y + f.z) + 0.24f * std::sin(17.0f * q.x - 13.0f * q.z + f.y) + 0.20f * std::sin(29.0f * q.z + 23.0f * q.x + 19.0f * q.y) + 0.22f * std::sin(47.0f * q.x + f.z) * std::sin(43.0f * q.z + f.x));
        out.rock = std::max(out.rock, 1.0f - smooth(-0.012f, 0.012f, length3(q - from - run * along) - wide));
    }
    for (int k = 0; k < static_cast<int>(s.cracks + 0.5f); ++k) {
        const float n = static_cast<float>(k); Vec3 way{std::sin(2.0f * f.y + 1.9f * n), 0.45f * std::sin(3.0f * f.z + 2.7f * n), std::sin(2.0f * f.x + 3.3f * n + 1.0f)}; way = way * (1.0f / std::max(length3(way), 0.05f));
        const float off = dot3(way, q) - 0.38f * std::sin(5.0f * f.z + 2.2f * n) + 0.035f * std::sin(5.3f * q.y + f.x + n) + 0.020f * std::sin(9.7f * (q.x + q.z) + f.y), in = way.z * q.x + 0.6f * q.y - way.x * q.z + 0.5f * std::sin(4.0f * f.x + n);
        // counted wider than it is drawn, so that no sample of the face can miss it
        out.crack = std::max(out.crack, smooth(-0.15f, 0.05f, in) * (1.0f - smooth(0.004f, 0.012f, std::abs(off))));
    }
    if (s.specks > 0.0f) for (int k = 0; k < 5; ++k) {
        const float n = static_cast<float>(k); const Vec3 at{0.75f * std::sin(5.0f * f.x + 1.7f * n), 0.45f * std::sin(4.0f * f.y + 2.3f * n), 0.75f * std::sin(5.0f * f.z + 3.1f * n)};
        out.speck = std::max(out.speck, 1.0f - smooth(-0.010f, 0.010f, length3(q - at) * (1.0f + 0.22f * std::sin(23.0f * q.x + n) * std::sin(19.0f * q.z)) - s.specks * (0.035f + 0.015f * (1.0f + std::sin(f.x + 4.0f * n)))));
    }
    out.colour *= (1.0f - out.rock) * (1.0f - out.speck); return out;
}

struct SpecimenMaterial {
    std::string name{};
    OpticKind kind{OpticKind::Opaque};
    Vec3  base{0.5f, 0.5f, 0.5f};   // surface colour; for clear crystals, the colour used by voxels and polygons
    Vec3  base2{0.5f, 0.5f, 0.5f};
    float patch_freq{2.0f};
    float ior{1.55f};
    Vec3  absorb_a{}, absorb_b{}, absorb_c{}; // per unit length: foot or rim, middle, tip or core
    ZoneMode zone{ZoneMode::None};
    float zone_freq{2.0f};
    std::array<float, 4> zones{0.0f, 0.5f, 0.15f, 0.2f}; // start of b, start of c, blend, noise
    std::array<float, 4> cloud{0.0f, 2.0f, 0.4f, 0.0f};  // scattering, frequency, coverage, extra at the rim
    float roughness{0.02f};
    float line_strength{0.0f}, line_freq{40.0f};
    bool  lines_across{false};
    float specular{1.0f};
    std::array<float, 4> relief{};                        // tile tilt, tile frequency, ripple tilt, ripple frequency
    std::array<float, 3> steps{0.0f, 3.0f, 8.0f};         // growth-step tilt, centres per unit, terraces per centre
    std::array<float, 4> pits{0.0f, 12.0f, 0.4f, 0.0f};   // density, frequency, depth, dust
    std::array<float, 4> veils{};                         // count, strength, coverage, across the axis
    std::array<float, 4> needles{};                       // count, radius, darkness, rainbow in fractures
    Vec3  stain{};
    float stain_amount{0.0f};
    Vec3  glow{};                                         // ultraviolet fluorescence
    float edge_glow{0.0f};
    float birefringence{0.0f};                            // index of the extraordinary ray minus the ordinary one
    float abbe{0.0f};                                     // Abbe number; low = strong colour fringes, 0 = none
    float grain{0.0f};                                    // -1..1: polish streaks across (+) or along (-) the long axis
    float forward_scatter{0.0f};                          // -1..1: which way clouds send light on
    float film_nm{0.0f}, film_ior{2.0f}, film_vary{0.0f}, film_freq{3.0f}; // tarnish on metal: thickness, index, variation
    std::array<float, 4> film_streak{};                   // streaks of other thickness along a crystal's x axis: nm, number per unit along and across, and nm from the middle to its +z side
    float film_look{0.0f};                                // how far voxels and polygons take the film's colour (the path tracer works it out itself)
    Vec3  pleochroism{1.0f, 1.0f, 1.0f};                  // absorption factor for light swinging along the long axis
    Vec3  edge_color{1.0f, 1.0f, 1.0f};                   // metal colour at a grazing view
    float edge_round{0.012f};                             // worn edges, in crystal widths
    float diffuse_rough{0.5f};                            // 0 = smooth paint, 1 = dry powder
    Vec3  vein_color{0.78f, 0.74f, 0.66f};
    std::array<float, 3> vein{0.0f, 3.0f, 0.06f};         // veins in solids: amount, number per unit, width
    Vec3  emission{};                                     // light given off
    bool  own_colors{false};                              // host rock brings a colour for every point (host_mesh.looks or shape)
    float sparkle{0.0f}, sparkle_share{0.0f}, sparkle_freq{60.0f}; // extra shine, share and number per unit of tiny facets
    float scratches{0.0f}, scratch_freq{9.0f};            // share of the faces with fine scratches, scratches per unit
    Vec3  inclusion_color{0.42f, 0.22f, 0.08f};           // needles and specks
    // Cut stones (gem_cuts.hpp): their light is followed through many more reflections, each colour on its own way
    float reflections{0.0f};                              // 0 = an ordinary crystal
    GemEffect effect{GemEffect::None};
    float effect_strength{0.0f}, effect_scale{1.0f}, effect_more{0.0f};
    std::array<Vec3, 2> body_tones{};                     // more colours of a stone that is not clear (GemEffect::Body), stored where opal keeps its bars
    bool broken{false};                                   // its crystals have a CrystalSkin
    std::array<float, 4> opal{0.0f, 450.0f, 700.0f, 0.0f}; // pattern (kOpalPatterns), bluest and reddest colour in nm, share of ironstone
    OpalSeam seam{}; // rough opal: where in it the colour lies, and how far it has been polished
    std::array<float, 4> opal_more{0.0f, 0.0f, 0.0f, 0.0f}; // how freely neighbours differ in colour, softness, honeycomb walls, blue scattering
    Vec3  effect_color{1.0f, 1.0f, 1.0f};                 // for Change: absorption per unit in warm light
};

// Damage and guests, in the crystal's own frame. Chips come first in SpecimenCrystal::flaws.
enum class FlawKind : std::uint8_t { Chip = 0, Crack, Bubble, Needle, Speck };
struct CrystalFlaw {
    FlawKind kind{FlawKind::Chip};
    Vec3  p{};                // chip: centre of the ball that is missing; else the middle
    float r{0.0f};            // radius; for needles, of the rod
    Vec3  a{0.0f, 1.0f, 0.0f}; // chip: where the blow fell, seen from p; crack: its normal; needle: half its length
    std::uint32_t seed{0U};
};

// The real surface of a stone that is not made of flat faces, such as a broken piece: inside `form`, in the crystal's own axes
struct CrystalSkin {
    std::function<float(Vec3)> distance{};
    std::function<bool(Vec3)>  worked{};   // sawn or polished here; empty: nowhere
    PolygonMesh                mesh{};     // roughness: code() of the place
    float                      size{1.0f}; // against a stone of the usual size: how far apart `at` looks
    struct Place { Vec3 n{}; float ridge{0.0f}; };
    // Direction of the surface near q, and how sharp it is there: 1 a ridge, 0 even, -1 a groove
    [[nodiscard]] Place at(Vec3 q, float h = 0.0f) const {
        if (h <= 0.0f) h = 0.012f * size; const auto k = [&](Vec3 p) { return distance(p); };
        const Vec3 n = normalize3(Vec3{k(q + Vec3{h, 0, 0}) - k(q - Vec3{h, 0, 0}), k(q + Vec3{0, h, 0}) - k(q - Vec3{0, h, 0}), k(q + Vec3{0, 0, h}) - k(q - Vec3{0, 0, h})} + Vec3{0, 1.0e-7f, 0});
        const Vec3 t = normalize3(cross3(n, std::abs(n.y) < 0.8f ? Vec3{0, 1, 0} : Vec3{1, 0, 0})), b = cross3(n, t); const float w = 0.05f * size, own = k(q);
        return {n, std::clamp((0.25f * (k(q + t * w) + k(q - t * w) + k(q + b * w) + k(q - b * w)) - own) * 3.2f / w, -1.0f, 1.0f)};
    }
    [[nodiscard]] float code(Vec3 q, float ridge) const { return worked && worked(q) ? 1.0f : 0.45f + 0.4f * ridge; } // what the shader is told: 0.05 groove .. 0.85 ridge, 1 worked
};

// A face that rises and falls, such as the lower side of glass that throws a picture (dve/caustic_lens.hpp): form[0] with -axis as
// its way, seen along u and v from -half to half. Rays meet its true shape.
struct CrystalRelief {
    std::uint32_t cells{0U};
    float         half{1.0f};
    std::vector<std::array<float, 4>> corners{}; // (cells + 1)^2 by v, then u: how much is missing under the plane, its slope along u and v, 0
    [[nodiscard]] std::array<float, 3> at(float u, float v) const noexcept {
        if (cells == 0U || half == 0.0f || corners.size() < static_cast<std::size_t>(cells + 1U) * (cells + 1U)) return {};
        const float n = static_cast<float>(cells), x = std::clamp((u / half * 0.5f + 0.5f) * n, 0.0f, n - 0.001f), y = std::clamp((v / half * 0.5f + 0.5f) * n, 0.0f, n - 0.001f);
        const auto i = static_cast<std::size_t>(x), j = static_cast<std::size_t>(y); const float a = x - static_cast<float>(i), b = y - static_cast<float>(j); const std::size_t row = cells + 1U, k = j * row + i; std::array<float, 3> o{};
        for (std::size_t c = 0; c < 3U; ++c) o[c] = (corners[k][c] * (1.0f - a) + corners[k + 1U][c] * a) * (1.0f - b) + (corners[k + row][c] * (1.0f - a) + corners[k + row + 1U][c] * a) * b;
        return o;
    }
};

struct SpecimenCrystal {
    Vec3         center{};
    CrystalFrame frame{};
    float        half_width{0.1f};
    float        half_length{0.1f};
    CrystalForm  form{};       // empty: a ball of radius half_width
    Vec3         dome{};       // half axes of a smooth dome that cuts the form, along u, axis and v; 0 = none
    std::uint32_t material{0U};
    std::uint32_t id{0U};
    float        tone{1.0f};   // darker or lighter than its neighbours
    Vec3         lo{}, hi{};   // bounds, filled in by add_crystal
    std::vector<CrystalFlaw> flaws{}; // chips, cracks and inclusions, see mineral_controls.hpp
    bool         slice{false}; // one piece of a bent crystal: its ends lie inside the next piece
    float        dome_round{0.0f}; // 0: the dome is an ellipsoid; above 2: rounder in the corners, like a tumbled stone
    Vec3         dome_taper{};     // makes such a stone narrower towards one side
    std::vector<float> frost{}; // for every face of `form` 0 polished to 1 as sawn; empty: as the material says
    std::shared_ptr<const CrystalSkin> skin{};
    std::shared_ptr<const CrystalRelief> relief{}; // without dome and frost
};

// A tumbled stone: the points where |x/a|^e + |y/b|^e + |z/c|^e = (1 + taper . p)^e. Straight lines meet it twice at most, so rays follow it like a dome
struct Pebble {
    Vec3 axes{1, 1, 1}; float round{2.5f}; Vec3 taper{};
    [[nodiscard]] float norm(Vec3 q) const noexcept { return std::pow(std::pow(std::abs(q.x / axes.x), round) + std::pow(std::abs(q.y / axes.y), round) + std::pow(std::abs(q.z / axes.z), round), 1.0f / round); }
    [[nodiscard]] Vec3 at(Vec3 way) const noexcept { return way * (1.0f / std::max(norm(way) - dot3(way, taper), 1.0e-4f)); } // on the skin in this direction
    [[nodiscard]] Vec3 normal(Vec3 p) const noexcept {
        const float n = std::max(norm(p), 1.0e-6f); const auto g = [&](float x, float a) { return std::pow(std::abs(x / a) / n, round - 1.0f) * (x < 0.0f ? -1.0f : 1.0f) / a; };
        return normalize3(Vec3{g(p.x, axes.x), g(p.y, axes.y), g(p.z, axes.z)} - taper);
    }
    // Never too large outside
    [[nodiscard]] float distance(Vec3 p) const noexcept { const float least = std::min({axes.x, axes.y, axes.z}); return (norm(p) - 1.0f - dot3(p, taper)) * least / (1.0f + length3(taper) * least); }
};

struct Softbox {
    Vec3  direction{0.0f, 1.0f, 0.0f};
    float half_width{0.5f}, half_height{0.5f}; // tangent of the half angle
    Vec3  color{1.0f, 1.0f, 1.0f};
    float softness{0.25f};
};

struct HostPaint { std::uint32_t material{0U}; float mix{-1.0f}; }; // mix 0..1 between the two base colours; -1 = the material's own pattern
enum class Backdrop : std::uint8_t { Black = 0, Gradient, WhiteTable };

struct SpecimenScene {
    std::string name{};
    std::vector<SpecimenMaterial> materials{};
    std::vector<SpecimenCrystal>  crystals{};
    std::function<float(Vec3)>    host{}; // host rock, negative inside; empty for none
    std::uint32_t host_material{0U};
    std::function<HostPaint(Vec3)> host_paint{}; // optional: other materials or smooth colour bands on the host
    Vec3  host_min{}, host_max{};
    float host_cell{0.03f};
    PolygonMesh host_mesh{};
    std::shared_ptr<const ProceduralShape> shape{}; // set by scene_from_shape(): the host is this shape, in its own colours
    // Photograph
    Vec3  eye{0.0f, 0.0f, 6.0f}, target{};
    float view_height{2.6f};               // units seen at the target
    std::vector<Softbox> lights{};
    Vec3  ambient{0.010f, 0.010f, 0.012f};
    float floor_y{0.0f}, floor_reflect{0.0f};
    float ultraviolet{0.0f};
    float exposure{1.0f};
    Backdrop backdrop{Backdrop::Black};
    Vec3  back_low{}, back_high{};         // behind the specimen, bottom and top of the picture
    float back_light{0.0f};                // share of the backdrop that shines through the crystals
    float floor_blur{0.0f};
    float aperture{0.0f};                  // lens radius for the film preset; 0 = everything sharp
};

// ----------------------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------------------
namespace specimen_detail {

struct Random {
    std::uint32_t state{1U};
    std::uint32_t bits() noexcept { state += 0x9E3779B9U; return pcg_u32(state); }
    float unit() noexcept { return u32_to_unit(bits()); }
    float range(float a, float b) noexcept { return a + (b - a) * unit(); }
    // Many small, few large: k > 1 makes large ones rarer
    float size(float lo, float hi, float k = 2.0f) noexcept { return lo * std::pow(hi / lo, std::pow(unit(), k)); }
    Vec3  dir() noexcept { return hash_unit_dir(bits()); }
};

// Absorption that turns white light into `color` after `distance`
[[nodiscard]] inline Vec3 absorb(Vec3 color, float distance) noexcept {
    const auto a = [distance](float c) { return -std::log(std::clamp(c, 1.0e-4f, 1.0f)) / distance; };
    return {a(color.x), a(color.y), a(color.z)};
}

[[nodiscard]] inline CrystalFrame spin(CrystalFrame f, float a) noexcept {
    const Vec3 u = f.u * std::cos(a) + f.v * std::sin(a);
    return {u, f.axis, cross3(u, f.axis)};
}
[[nodiscard]] inline CrystalFrame frame_from(Vec3 axis, Vec3 side) noexcept {
    const Vec3 y = normalize3(axis), u = normalize3(side - y * dot3(side, y));
    return {u, y, cross3(u, y)};
}

[[nodiscard]] inline Vec3 around(float azimuth, float up = 0.0f) noexcept {
    const float r = std::sqrt(std::max(0.0f, 1.0f - up * up));
    return {r * std::cos(azimuth), up, r * std::sin(azimuth)};
}

// Corners of a flat-faced solid
[[nodiscard]] inline std::vector<Vec3> corners(const CrystalForm& f) {
    std::vector<Vec3> out;
    for (std::size_t i = 0; i < f.size(); ++i)
        for (std::size_t j = i + 1; j < f.size(); ++j) {
            const Vec3 c = cross3(f[i].n, f[j].n);
            if (dot3(c, c) < 1.0e-8f) continue;
            for (std::size_t k = j + 1; k < f.size(); ++k) {
                const float det = dot3(c, f[k].n);
                if (std::abs(det) < 1.0e-5f) continue;
                const Vec3 p = (cross3(f[j].n, f[k].n) * f[i].d + cross3(f[k].n, f[i].n) * f[j].d + c * f[k].d) * (1.0f / det);
                bool in = true;
                for (const auto& q : f)
                    if (dot3(q.n, p) > q.d + 1.0e-4f * (std::abs(q.d) + 1.0e-3f)) { in = false; break; }
                if (in) out.push_back(p);
            }
        }
    return out;
}

} // namespace specimen_detail

// ----------------------------------------------------------------------------
// Crystal forms. w = half width, l = half length.
// ----------------------------------------------------------------------------
namespace crystal_forms {
using specimen_detail::around;
using specimen_detail::Random;
inline constexpr float kTau = 6.2831853f;

[[nodiscard]] inline CrystalForm hex_prism(float w, float l, float bevel, Random& r) {
    CrystalForm f{{{0, 1, 0}, l}, {{0, -1, 0}, l}};
    for (int i = 0; i < 6; ++i) {
        const float a = kTau * static_cast<float>(i) / 6.0f, d = w * r.range(0.80f, 1.0f);
        f.push_back({around(a), d});
        if (bevel > 0.0f) f.push_back({around(a, 0.70f), 0.70f * l + 0.714f * d - bevel * w});
    }
    return f;
}

[[nodiscard]] inline CrystalForm quartz(float w, float l, float taper, Random& r) {
    CrystalForm f{{{0, -1, 0}, l}};
    for (int i = 0; i < 6; ++i) {
        const float a = kTau * static_cast<float>(i) / 6.0f;
        f.push_back({around(a, taper), w * r.range(0.82f, 1.0f)});
        f.push_back({around(a, 0.618f), 0.618f * l * ((i & 1) != 0 ? r.range(0.95f, 1.0f) : r.range(1.0f, 1.10f))});
    }
    return f;
}

[[nodiscard]] inline CrystalForm tourmaline(float w, float l, Random& r, bool flat_top) {
    CrystalForm f{{{0, -1, 0}, l}, {{0, 1, 0}, flat_top ? 0.985f * l : l}};
    for (int i = 0; i < 3; ++i) {
        const float a = kTau * static_cast<float>(i) / 3.0f + 0.3f;
        f.push_back({around(a), 0.86f * w});
        f.push_back({around(a + 0.60f), w * r.range(0.93f, 0.99f)});
        f.push_back({around(a - 0.60f), w * r.range(0.93f, 0.99f)});
        f.push_back({around(a + 1.05f, 0.90f), 0.90f * l * r.range(0.99f, 1.02f) + 0.05f * w});
        f.push_back({around(a, 0.72f), 0.72f * l + 0.56f * w});
    }
    return f;
}

// Blocky prism with several slanted end faces, as in topaz
[[nodiscard]] inline CrystalForm topaz(float w, float l, Random& r) {
    CrystalForm f{{{0, -1, 0}, l}, {{0, 1, 0}, l * r.range(0.96f, 1.0f)}};
    for (int s = 0; s < 4; ++s) {
        const float a = 0.5f + (s & 1 ? 3.14159f - 1.0f : 0.0f) + (s & 2 ? 3.14159f : 0.0f);
        f.push_back({around(a), w * r.range(0.80f, 0.95f)});
        f.push_back({around(a, 0.62f), 0.62f * l + 0.785f * w * r.range(0.55f, 0.8f)});
        f.push_back({around(a, -0.62f), 0.62f * l + 0.785f * w * r.range(0.55f, 0.8f)});
    }
    for (int s = 0; s < 2; ++s) {
        const float a = 1.5708f + 3.14159f * static_cast<float>(s);
        f.push_back({around(a), 0.62f * w});
        f.push_back({around(a, 0.72f), 0.72f * l + 0.69f * 0.62f * w * r.range(0.45f, 0.75f)});
    }
    return f;
}

// Long prism with a lopsided wedge at each end, as in neptunite
[[nodiscard]] inline CrystalForm wedge_prism(float w, float l, Random& r) {
    CrystalForm f{};
    for (int s = 0; s < 4; ++s) {
        const float a = 0.70f + (s & 1 ? 3.14159f - 1.40f : 0.0f) + (s & 2 ? 3.14159f : 0.0f);
        f.push_back({around(a), w * r.range(0.72f, 0.92f)});
        const float end = (s & 2) != 0 ? -1.0f : 1.0f;
        f.push_back({around(a, 0.66f * end), 0.66f * l + 0.75f * w * r.range(0.15f, 0.5f)});
        f.push_back({around(a + 3.14159f, 0.80f * end), 0.80f * l + 0.6f * w * r.range(0.3f, 0.6f)});
    }
    f.push_back({around(0.0f), w * 0.78f});
    f.push_back({around(3.14159f), w * 0.78f});
    f.push_back({{0, 1, 0}, l * 1.02f});
    f.push_back({{0, -1, 0}, l * 1.02f});
    return f;
}

[[nodiscard]] inline CrystalForm cube(float w, float bevel, Random& r) {
    CrystalForm f{};
    const std::array<Vec3, 3> e{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
    std::array<float, 6> d{};
    for (std::size_t i = 0; i < 6; ++i) {
        d[i] = w * r.range(0.86f, 1.0f);
        f.push_back({e[i / 2] * ((i & 1U) != 0U ? -1.0f : 1.0f), d[i]});
    }
    if (bevel > 0.0f)
        for (std::size_t a = 0; a < 3; ++a)
            for (int s = 0; s < 4; ++s) {
                const std::size_t b = (a + 1) % 3, i = 2 * a + (s & 1 ? 1U : 0U), j = 2 * b + (s & 2 ? 1U : 0U);
                f.push_back({normalize3(f[i].n + f[j].n), (d[i] + d[j]) * 0.70711f - bevel * w});
            }
    return f;
}

// Block with its own size on each axis
[[nodiscard]] inline CrystalForm box(Vec3 h, float bevel, Random& r) {
    CrystalForm f{{{1, 0, 0}, h.x}, {{-1, 0, 0}, h.x}, {{0, 1, 0}, h.y}, {{0, -1, 0}, h.y}, {{0, 0, 1}, h.z}, {{0, 0, -1}, h.z}};
    if (bevel > 0.0f)
        for (int s = 0; s < 4; ++s) {
            const float sx = (s & 1) != 0 ? -1.0f : 1.0f, sy = (s & 2) != 0 ? -1.0f : 1.0f;
            f.push_back({normalize3({sx, sy, 0.0f}), (h.x + h.y) * 0.70711f - bevel * std::min(h.x, h.y) * r.range(0.5f, 1.5f)});
        }
    return f;
}

[[nodiscard]] inline CrystalForm octahedron(float w, float clip, Random& r) {
    CrystalForm f{};
    for (int s = 0; s < 8; ++s)
        f.push_back({normalize3({s & 1 ? -1.0f : 1.0f, s & 2 ? -1.0f : 1.0f, s & 4 ? -1.0f : 1.0f}), 0.57735f * w * r.range(0.88f, 1.0f)});
    for (int i = 0; i < 3; ++i) {
        const Vec3 e{i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f};
        f.push_back({e, w * clip});
        f.push_back({e * -1.0f, w * clip});
    }
    return f;
}

// steep: vertical part of the face direction. 0.71 is the calcite cleavage block, 0.9 a flat lens.
[[nodiscard]] inline CrystalForm rhomb(float w, float steep, Random& r) {
    CrystalForm f{};
    for (int i = 0; i < 3; ++i) {
        const Vec3 n = around(kTau * static_cast<float>(i) / 3.0f, steep);
        f.push_back({n, w * r.range(0.88f, 1.0f)});
        f.push_back({n * -1.0f, w * r.range(0.88f, 1.0f)});
    }
    return f;
}

// Dog-tooth calcite: six steep faces above, six below
[[nodiscard]] inline CrystalForm scalenohedron(float w, float l, Random& r) {
    CrystalForm f{};
    const float up = w / std::sqrt(w * w + l * l);
    for (int i = 0; i < 3; ++i)
        for (int s = 0; s < 2; ++s) {
            const float a = kTau * static_cast<float>(i) / 3.0f + (s != 0 ? 0.36f : -0.36f);
            f.push_back({around(a, up), up * l * r.range(0.96f, 1.03f)});
            f.push_back({around(a + 1.0471976f, -up), up * l * r.range(0.96f, 1.03f)});
        }
    for (int i = 0; i < 3; ++i) f.push_back({around(kTau * static_cast<float>(i) / 3.0f, 0.75f), 0.75f * l * 0.93f});
    f.push_back({{0, -1, 0}, 0.93f * l});
    return f;
}

[[nodiscard]] inline CrystalForm blade(float w, float t, float l, Random& r) {
    CrystalForm f{{{0, 0, 1}, t}, {{0, 0, -1}, t}, {{1, 0, 0}, w * r.range(0.85f, 1.0f)}, {{-1, 0, 0}, w * r.range(0.85f, 1.0f)}, {{0, -1, 0}, l}, {{0, 1, 0}, l}};
    for (const float s : {-1.0f, 1.0f}) {
        const float a = r.range(0.45f, 0.95f);
        f.push_back({normalize3({s * std::cos(a), std::sin(a), 0.25f}), std::sin(a) * l + std::cos(a) * w * r.range(0.1f, 0.6f)});
    }
    return f;
}

[[nodiscard]] inline CrystalForm disc(float w, float t, int sides, Random& r) {
    CrystalForm f{{{0, 1, 0}, t}, {{0, -1, 0}, t}};
    for (int i = 0; i < sides; ++i) f.push_back({around(kTau * (static_cast<float>(i) + r.range(-0.2f, 0.2f)) / static_cast<float>(sides)), w * r.range(0.9f, 1.0f)});
    return f;
}

[[nodiscard]] inline CrystalForm grain(float w, Random& r, int faces = 9) {
    CrystalForm f{};
    for (int i = 0; i < faces; ++i) {
        const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(faces), a = 2.3999632f * static_cast<float>(i);
        f.push_back({normalize3(around(a, y) + r.dir() * 0.35f), w * r.range(0.6f, 1.0f)});
    }
    return f;
}
} // namespace crystal_forms

// ----------------------------------------------------------------------------
// Building a specimen
// ----------------------------------------------------------------------------
inline SpecimenCrystal& add_crystal(SpecimenScene& s, CrystalForm form, Vec3 center, CrystalFrame frame, float w, float l, std::uint32_t material, float tone = 1.0f) {
    SpecimenCrystal c{center, frame, w, l, std::move(form), {}, material, pcg_u32(static_cast<std::uint32_t>(s.crystals.size()) * 7919U + 13U), tone, {}, {}};
    if (c.form.empty()) {
        c.lo = center - Vec3{w, w, w};
        c.hi = center + Vec3{w, w, w};
    } else {
        c.lo = {1.0e9f, 1.0e9f, 1.0e9f};
        c.hi = c.lo * -1.0f;
        for (const Vec3 p : specimen_detail::corners(c.form)) {
            const Vec3 q = center + frame.to_world(p);
            c.lo = {std::min(c.lo.x, q.x), std::min(c.lo.y, q.y), std::min(c.lo.z, q.z)};
            c.hi = {std::max(c.hi.x, q.x), std::max(c.hi.y, q.y), std::max(c.hi.z, q.z)};
        }
    }
    if (c.lo.x <= c.hi.x) s.crystals.push_back(std::move(c));
    return s.crystals.back();
}

inline void set_host(SpecimenScene& s, std::function<float(Vec3)> f, Vec3 lo, Vec3 hi, float cell, std::uint32_t material) {
    s.host = std::move(f);
    s.host_min = lo;
    s.host_max = hi;
    s.host_cell = cell;
    s.host_material = material;
    ProceduralShape shape{};
    shape.min = lo;
    shape.max = hi;
    shape.distance = s.host;
    shape.look = [](Vec3, Vec3) { return SurfaceLook{}; };
    s.host_mesh = build_polygons(shape, cell, 4U);
}

struct SurfacePoint { Vec3 p{}, n{}; };

// Evenly random points on the host rock's surface
class SurfaceSampler {
public:
    explicit SurfaceSampler(const PolygonMesh& m) : m_(m) {
        float sum = 0.0f;
        for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3) {
            const Vec3 a = m.positions[m.triangles[i]];
            sum += length3(cross3(m.positions[m.triangles[i + 1]] - a, m.positions[m.triangles[i + 2]] - a));
            sum_.push_back(sum);
        }
    }
    [[nodiscard]] SurfacePoint pick(specimen_detail::Random& r) const {
        if (sum_.empty()) return {{}, {0, 1, 0}};
        const auto it = std::lower_bound(sum_.begin(), sum_.end(), r.unit() * sum_.back());
        const std::size_t i = 3U * static_cast<std::size_t>(std::min<std::ptrdiff_t>(it - sum_.begin(), static_cast<std::ptrdiff_t>(sum_.size()) - 1));
        const std::uint32_t a = m_.triangles[i], b = m_.triangles[i + 1], c = m_.triangles[i + 2];
        float u = r.unit(), v = r.unit();
        if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
        return {m_.positions[a] * (1.0f - u - v) + m_.positions[b] * u + m_.positions[c] * v, normalize3(m_.normals[a] * (1.0f - u - v) + m_.normals[b] * u + m_.normals[c] * v)};
    }

private:
    const PolygonMesh& m_;
    std::vector<float> sum_{};
};

[[nodiscard]] inline float ellipsoid(Vec3 p, Vec3 c, Vec3 r) noexcept {
    const Vec3 q{(p.x - c.x) / r.x, (p.y - c.y) / r.y, (p.z - c.z) / r.z};
    return (length3(q) - 1.0f) * std::min({r.x, r.y, r.z});
}
[[nodiscard]] inline float blend_min(float a, float b, float k) noexcept { return -rock_detail::smooth_max(-a, -b, k); }

// ----------------------------------------------------------------------------
// The same specimen for the shader
// ----------------------------------------------------------------------------
struct SpecimenNodeGPU { float lo[3]; std::uint32_t first; float hi[3]; std::uint32_t count; };
struct SpecimenPrimGPU {
    float center[3]; float half_width;
    float u[3]; float half_length;
    float axis[3]; std::uint32_t plane_start;
    float v[3]; std::uint32_t plane_count;
    std::uint32_t material; std::uint32_t id; float tone; float pad;
    std::uint32_t flaw_start, chip_count, flaw_count; float spare; // two entries of `planes` for each flaw: place and radius, then direction and kind
};
struct SpecimenTriGPU { float v[6][4]; };
struct SpecimenMaterialGPU { float v[35][4]; };
static_assert(sizeof(SpecimenNodeGPU) == 32 && sizeof(SpecimenPrimGPU) == 96 && sizeof(SpecimenTriGPU) == 96 && sizeof(SpecimenMaterialGPU) == 560);

struct SpecimenBuffers {
    std::vector<SpecimenNodeGPU>      nodes{};
    std::vector<std::uint32_t>        refs{};
    std::vector<SpecimenPrimGPU>      prims{};
    std::vector<std::array<float, 4>> planes{};
    std::vector<SpecimenTriGPU>       tris{};
    std::vector<SpecimenMaterialGPU>  materials{};
};

[[nodiscard]] inline SpecimenMaterialGPU pack_specimen_material(const SpecimenMaterial& m) noexcept {
    SpecimenMaterialGPU g{};
    int i = 0;
    const auto put = [&](float a, float b, float c, float d) { g.v[i][0] = a; g.v[i][1] = b; g.v[i][2] = c; g.v[i][3] = d; ++i; };
    const auto put3 = [&](Vec3 c, float w) { put(c.x, c.y, c.z, w); };
    put3(m.base, static_cast<float>(m.kind));
    put3(m.base2, m.patch_freq);
    put3(m.absorb_a, m.ior);
    put3(m.absorb_b, static_cast<float>(m.zone));
    put3(m.absorb_c, m.zone_freq);
    put(m.zones[0], m.zones[1], m.zones[2], m.zones[3]);
    put(m.cloud[0], m.cloud[1], m.cloud[2], m.cloud[3]);
    put(m.roughness, m.line_strength, m.line_freq, m.specular);
    put(m.relief[0], m.relief[1], m.relief[2], m.relief[3]);
    put(m.steps[0], m.steps[1], m.steps[2], m.lines_across ? 1.0f : 0.0f);
    put(m.veils[0], m.veils[1], m.veils[2], m.veils[3]);
    put(m.needles[0], m.needles[1], m.needles[2], m.needles[3]);
    put3(m.stain, m.stain_amount);
    put3(m.glow, m.edge_glow);
    put(m.pits[0], m.pits[1], m.pits[2], m.pits[3]);
    put(m.birefringence, m.abbe, m.grain, m.forward_scatter);
    put(m.film_nm, m.film_ior, m.film_vary, m.film_freq);
    put3(m.pleochroism, m.pleochroism.x != 1.0f || m.pleochroism.y != 1.0f || m.pleochroism.z != 1.0f ? 1.0f : 0.0f);
    put3(m.edge_color, m.edge_round);
    put(m.diffuse_rough, m.sparkle, m.sparkle_share, m.sparkle_freq);
    put3(m.vein_color, m.vein[0]);
    put(m.vein[1], m.vein[2], m.own_colors ? 1.0f : 0.0f, m.film_streak[2]);
    put3(m.emission, m.film_streak[3]);
    put(m.scratches, m.scratch_freq, m.film_streak[0], m.film_streak[1]);
    put3(m.inclusion_color, 0.0f);
    put(m.reflections, static_cast<float>(m.effect), m.effect_strength, m.effect_scale);
    put3(m.effect_color, m.effect_more);
    put(m.opal[0], m.opal[1], m.opal[2], m.opal[3]);
    put(m.opal_more[0], m.opal_more[1], m.opal_more[2], m.opal_more[3]);
    if (m.effect == GemEffect::Body) { put3(m.body_tones[0], 0.0f); put3(m.body_tones[1], m.broken ? 1.0f : 0.0f); }
    else { put(static_cast<float>(m.seam.bars), m.seam.thick, m.seam.gap, m.seam.wave); put(m.seam.dip_x, m.seam.dip_z, m.seam.shift, m.seam.rock); }
    put3(m.seam.phase, m.seam.polish);
    put3(m.seam.origin, static_cast<float>(m.seam.natural));
    if (m.effect == GemEffect::Opal) put(m.seam.uneven, m.seam.tongues, m.seam.cracks, m.seam.specks); else put(static_cast<float>(m.seam.dop), 0.0f, 0.0f, 0.0f); // only opal has such flaws
    put3(m.seam.tongue_tone, static_cast<float>(m.seam.ground));
    return g;
}

namespace specimen_detail {
struct Bounds {
    Vec3 lo{1.0e9f, 1.0e9f, 1.0e9f}, hi{-1.0e9f, -1.0e9f, -1.0e9f};
    void add(Vec3 a, Vec3 b) noexcept {
        lo = {std::min(lo.x, a.x), std::min(lo.y, a.y), std::min(lo.z, a.z)};
        hi = {std::max(hi.x, b.x), std::max(hi.y, b.y), std::max(hi.z, b.z)};
    }
    [[nodiscard]] float area() const noexcept {
        const Vec3 e = hi - lo;
        return e.x < 0.0f ? 0.0f : e.x * e.y + e.y * e.z + e.z * e.x;
    }
};
[[nodiscard]] inline float axis_of(Vec3 v, int a) noexcept { return a == 0 ? v.x : (a == 1 ? v.y : v.z); }

// Bounding boxes in a tree; each step picks the cheapest of 12 cuts along each axis
struct TreeItem { Bounds b{}; std::uint32_t ref{0U}; };
inline void build_tree(std::vector<SpecimenNodeGPU>& nodes, std::vector<std::uint32_t>& refs, std::vector<TreeItem>& items) {
    struct Job { std::size_t node, first, last; int depth; };
    nodes.assign(1, {});
    std::vector<Job> jobs{{0U, 0U, items.size(), 0}};
    while (!jobs.empty()) {
        const Job j = jobs.back();
        jobs.pop_back();
        Bounds all{}, mid{};
        for (std::size_t i = j.first; i < j.last; ++i) {
            const Vec3 c = (items[i].b.lo + items[i].b.hi) * 0.5f;
            all.add(items[i].b.lo, items[i].b.hi);
            mid.add(c, c);
        }
        const std::size_t n = j.last - j.first;
        std::size_t cut = j.first;
        if (n > 2U && j.depth < 34) {
            float best = std::numeric_limits<float>::max();
            int best_axis = 0, best_bin = 0;
            for (int a = 0; a < 3; ++a) {
                const float lo = axis_of(mid.lo, a), span = axis_of(mid.hi, a) - lo;
                if (span < 1.0e-7f) continue;
                std::array<Bounds, 12> box{};
                std::array<std::size_t, 12> count{};
                for (std::size_t i = j.first; i < j.last; ++i) {
                    const auto k = static_cast<std::size_t>(std::clamp((axis_of(items[i].b.lo + items[i].b.hi, a) * 0.5f - lo) / span * 12.0f, 0.0f, 11.0f));
                    box[k].add(items[i].b.lo, items[i].b.hi);
                    ++count[k];
                }
                for (std::size_t k = 1; k < 12; ++k) {
                    Bounds l{}, r{};
                    std::size_t nl = 0, nr = 0;
                    for (std::size_t q = 0; q < 12; ++q)
                        if (count[q] != 0U) { (q < k ? l : r).add(box[q].lo, box[q].hi); (q < k ? nl : nr) += count[q]; }
                    const float cost = l.area() * static_cast<float>(nl) + r.area() * static_cast<float>(nr);
                    if (nl != 0U && nr != 0U && cost < best) { best = cost; best_axis = a; best_bin = static_cast<int>(k); }
                }
            }
            if (best < std::numeric_limits<float>::max()) {
                const float lo = axis_of(mid.lo, best_axis), span = axis_of(mid.hi, best_axis) - lo;
                const auto it = std::partition(items.begin() + static_cast<std::ptrdiff_t>(j.first), items.begin() + static_cast<std::ptrdiff_t>(j.last), [&](const TreeItem& t) {
                    return static_cast<int>(std::clamp((axis_of(t.b.lo + t.b.hi, best_axis) * 0.5f - lo) / span * 12.0f, 0.0f, 11.0f)) < best_bin;
                });
                cut = static_cast<std::size_t>(it - items.begin());
            }
        }
        SpecimenNodeGPU g{};
        const Vec3 lo = all.lo - Vec3{1e-5f, 1e-5f, 1e-5f}, hi = all.hi + Vec3{1e-5f, 1e-5f, 1e-5f};
        g.lo[0] = lo.x; g.lo[1] = lo.y; g.lo[2] = lo.z;
        g.hi[0] = hi.x; g.hi[1] = hi.y; g.hi[2] = hi.z;
        if (cut == j.first || cut == j.last) {
            g.first = static_cast<std::uint32_t>(refs.size());
            g.count = static_cast<std::uint32_t>(n);
            for (std::size_t i = j.first; i < j.last; ++i) refs.push_back(items[i].ref);
        } else {
            g.first = static_cast<std::uint32_t>(nodes.size());
            jobs.push_back({nodes.size(), j.first, cut, j.depth + 1});
            jobs.push_back({nodes.size() + 1U, cut, j.last, j.depth + 1});
            nodes.resize(nodes.size() + 2U);
        }
        nodes[j.node] = g;
    }
}
} // namespace specimen_detail

// 24-bit sRGB
[[nodiscard]] inline std::uint32_t packed_color(Vec3 c) noexcept {
    return static_cast<std::uint32_t>(build_detail::to_srgb8(c.x)) << 16U | static_cast<std::uint32_t>(build_detail::to_srgb8(c.y)) << 8U | build_detail::to_srgb8(c.z);
}

[[nodiscard]] inline SpecimenBuffers pack_specimen(const SpecimenScene& s) {
    SpecimenBuffers b{};
    const auto set = [](float (&d)[3], Vec3 v) { d[0] = v.x; d[1] = v.y; d[2] = v.z; };
    std::vector<specimen_detail::TreeItem> items;
    for (const auto& m : s.materials) b.materials.push_back(pack_specimen_material(m));
    for (const auto& c : s.crystals) {
        SpecimenPrimGPU g{};
        set(g.center, c.center);
        set(g.u, c.frame.u);
        set(g.axis, c.frame.axis);
        set(g.v, c.frame.v);
        g.half_width = c.half_width;
        g.half_length = c.half_length;
        g.plane_start = static_cast<std::uint32_t>(b.planes.size());
        g.plane_count = static_cast<std::uint32_t>(c.form.size());
        g.material = c.material;
        g.id = c.id;
        g.tone = c.tone;
        for (const auto& q : c.form) {
            const Vec3 n = c.frame.to_world(q.n);
            b.planes.push_back({n.x, n.y, n.z, q.d});
        }
        if (c.dome.x > 0.0f) { g.spare = 1.0f; b.planes.push_back({c.dome.x, c.dome.y, c.dome.z, c.dome_round}); if (c.dome_round > 0.0f) b.planes.push_back({c.dome_taper.x, c.dome_taper.y, c.dome_taper.z, 0.0f}); } // right after the faces
        if (c.relief) { g.spare = -1.0f; b.planes.push_back({static_cast<float>(c.relief->cells), c.relief->half, 0.0f, 0.0f}); b.planes.insert(b.planes.end(), c.relief->corners.begin(), c.relief->corners.end()); }
        if (!c.frost.empty()) for (std::size_t k = 0; k < c.form.size(); k += 4U) { const auto at = [&](std::size_t i) { return i < c.frost.size() ? c.frost[i] : 0.0f; }; b.planes.push_back({at(k), at(k + 1U), at(k + 2U), at(k + 3U)}); } // then how rough each face is, four to a row
        g.flaw_start = static_cast<std::uint32_t>(b.planes.size());
        g.flaw_count = static_cast<std::uint32_t>(c.flaws.size());
        for (const auto& q : c.flaws) {
            const Vec3 p = c.frame.to_world(q.p), a = c.frame.to_world(q.a);
            g.chip_count += q.kind == FlawKind::Chip ? 1U : 0U;
            b.planes.push_back({p.x, p.y, p.z, q.r});
            b.planes.push_back({a.x, a.y, a.z, std::bit_cast<float>((q.seed & 0xFFFFFU) << 3U | static_cast<std::uint32_t>(q.kind))});
        }
        items.push_back({{c.lo, c.hi}, static_cast<std::uint32_t>(b.prims.size())});
        b.prims.push_back(g);
    }
    const PolygonMesh& h = s.host_mesh;
    for (std::size_t i = 0; i + 2 < h.triangles.size(); i += 3) {
        const std::uint32_t k0 = h.triangles[i], k1 = h.triangles[i + 1], k2 = h.triangles[i + 2];
        const Vec3 p = h.positions[k0], q = h.positions[k1], r = h.positions[k2];
        if (length3(cross3(q - p, r - p)) < 1.0e-12f) continue;
        SpecimenTriGPU t{};
        const std::array<Vec3, 6> all{p, q - p, r - p, h.normals[k0], h.normals[k1], h.normals[k2]};
        for (std::size_t k = 0; k < 6; ++k) { t.v[k][0] = all[k].x; t.v[k][1] = all[k].y; t.v[k][2] = all[k].z; }
        t.v[0][3] = static_cast<float>(s.host_material);
        for (std::size_t k = 1; k < 4; ++k) t.v[k][3] = -1.0f;
        if (s.host_paint) {
            const std::array<HostPaint, 3> paint{s.host_paint(p), s.host_paint(q), s.host_paint(r)};
            const std::uint32_t mat = paint[1].material == paint[2].material ? paint[1].material : paint[0].material;
            t.v[0][3] = static_cast<float>(mat);
            for (std::size_t k = 0; k < 3; ++k) t.v[k + 1][3] = paint[k].material == mat ? paint[k].mix : -1.0f;
            float known = -1.0f; // a corner of another material takes its neighbour's mix
            for (std::size_t k = 1; k < 4; ++k) known = std::max(known, t.v[k][3]);
            for (std::size_t k = 1; k < 4; ++k) if (t.v[k][3] < 0.0f) t.v[k][3] = known;
        }
        if (s.materials[s.host_material].own_colors && h.looks.size() == h.positions.size())
            for (std::size_t k = 0; k < 3; ++k) t.v[k + 1][3] = -2.0f - static_cast<float>(packed_color(h.looks[h.triangles[i + k]].color));
        specimen_detail::Bounds box{};
        box.add(p, p);
        box.add(q, q);
        box.add(r, r);
        items.push_back({box, 0x80000000U | static_cast<std::uint32_t>(b.tris.size())});
        b.tris.push_back(t);
    }
    specimen_detail::build_tree(b.nodes, b.refs, items);
    if (b.planes.empty()) b.planes.push_back({});
    if (b.tris.empty()) b.tris.push_back({});
    return b;
}

// ----------------------------------------------------------------------------
// The same specimen as voxels and polygons
// ----------------------------------------------------------------------------

// Signed distance to one crystal: exact inside, never too large outside
[[nodiscard]] inline float crystal_distance(const SpecimenCrystal& c, Vec3 p) noexcept {
    if (c.form.empty()) return length3(p - c.center) - c.half_width;
    const Vec3 q = c.frame.to_local(p - c.center);
    float d = -1.0e9f;
    for (const auto& f : c.form) d = std::max(d, dot3(f.n, q) - f.d);
    if (c.dome_round > 0.0f) d = std::max(d, Pebble{c.dome, c.dome_round, c.dome_taper}.distance(q)); else if (c.dome.x > 0.0f) d = std::max(d, (length3({q.x / c.dome.x, q.y / c.dome.y, q.z / c.dome.z}) - 1.0f) * std::min({c.dome.x, c.dome.y, c.dome.z}));
    if (c.relief) { const auto h = c.relief->at(q.x, q.z); d = std::max(d, (h[0] - q.y - c.form.front().d) / std::sqrt(1.0f + h[1] * h[1] + h[2] * h[2])); }
    for (const auto& f : c.flaws) {
        if (f.kind != FlawKind::Chip) break;
        d = std::max(d, f.r - length3(q - f.p));
    }
    return c.skin ? std::max(d, c.skin->distance(q)) : d;
}

[[nodiscard]] inline std::pair<Vec3, Vec3> specimen_bounds(const SpecimenScene& s) noexcept {
    specimen_detail::Bounds b{};
    for (const auto& c : s.crystals) b.add(c.lo, c.hi);
    for (const Vec3 p : s.host_mesh.positions) b.add(p, p);
    return {b.lo, b.hi};
}

// The film's noise, octave for octave as Fbm() in mineral_crystal.hlsli steps it (p = p * 2.03 + 7.1), so the
// thickness the voxels and polygons take is the thickness the path tracer sees. fbm_3d() steps differently.
[[nodiscard]] inline float film_fbm(Vec3 p, int octaves, std::uint32_t seed) noexcept {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * (2.0f * value_noise_3d(p, seed + static_cast<std::uint32_t>(i) * 1013U) - 1.0f);
        norm += amp;
        p = p * 2.03f + Vec3{7.1f, 7.1f, 7.1f};
        amp *= 0.5f;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

// Streaks in a film run along the crystal. Its neighbours carry the same ones, moved a little. TarnishNm() in mineral_crystal.hlsli does the same
[[nodiscard]] inline float film_streaks(const SpecimenMaterial& m, const SpecimenCrystal& c, Vec3 p) noexcept {
    if (m.film_streak[0] == 0.0f && m.film_streak[3] == 0.0f) return 0.0f;
    const float move = u32_to_unit(c.id) - 0.5f, across = m.film_streak[2];
    Vec3 g{dot3(p, c.frame.u) * m.film_streak[1] + 0.6f * move, dot3(p, c.frame.axis) * across * 0.5f, dot3(p, c.frame.v) * across + 0.8f * move};
    const float bend = 2.0f * value_noise_3d({g.x * 1.7f, g.y * 0.12f, g.z * 0.12f}, 91U) - 1.0f;
    g.y += bend, g.z += bend;
    return 1.7f * m.film_streak[0] * film_fbm(g, 2, 83U) + m.film_streak[3] * std::clamp(dot3(p - c.center, c.frame.v) / c.half_width, -1.0f, 1.0f);
}

// Film thickness at a point, as TarnishNm() in mineral_crystal.hlsli works it out
[[nodiscard]] inline float film_nm_at(const SpecimenMaterial& m, const SpecimenCrystal* c, Vec3 p) noexcept {
    return std::max(0.0f, m.film_nm + m.film_vary * film_fbm(p * m.film_freq, 3, 77U) + (c != nullptr ? (c->tone - 1.0f) * m.film_vary * 0.5f + film_streaks(m, *c, p) : 0.0f));
}

// Colour as seen from outside, without tracing light: the crystal's own zones
[[nodiscard]] inline Vec3 specimen_color(const SpecimenMaterial& m, const SpecimenCrystal* c, Vec3 p, float mix = -1.0f) noexcept {
    const float t = mix >= 0.0f ? mix : clamp01(0.5f + 1.1f * fbm_3d(p * m.patch_freq, 4, 5U));
    Vec3 color = lerp3(m.base, m.base2, t);
    if (m.film_look > 0.0f && m.film_nm > 0.0f) { // the film's colour seen head on, for red, green and blue light
        const float nm = film_nm_at(m, c, p);
        const float top = std::pow((1.0f - m.film_ior) / (1.0f + m.film_ior), 2.0f);
        const auto seen = [&](float metal, float wave) { const float k = 2.0f * std::sqrt(top * metal) * std::cos(12.566371f * m.film_ior * nm / wave); return (top + metal + k) / (1.0f + top * metal + k); };
        color = lerp3(color, Vec3{seen(color.x, 630.0f), seen(color.y, 540.0f), seen(color.z, 460.0f)}, m.film_look);
    }
    if (m.kind == OpticKind::Clear && c != nullptr && m.zone == ZoneMode::AlongAxis) {
        const float k = dot3(p - c->center, c->frame.axis) / c->half_length;
        const auto seen = [](Vec3 a) { return Vec3{std::exp(-0.25f * a.x), std::exp(-0.25f * a.y), std::exp(-0.25f * a.z)}; };
        color = lerp3(lerp3(seen(m.absorb_a), seen(m.absorb_b), smoothstep(m.zones[0] - m.zones[2], m.zones[0] + m.zones[2], k)), seen(m.absorb_c), smoothstep(m.zones[1] - m.zones[2], m.zones[1] + m.zones[2], k)) * 0.8f;
    }
    if (c != nullptr) color = color * c->tone;
    return {clamp01(color.x), clamp01(color.y), clamp01(color.z)};
}

// Finds the crystal nearest to a point without checking them all
class SpecimenField {
public:
    explicit SpecimenField(SpecimenScene s) : s_(std::move(s)) {
        const auto [lo, hi] = specimen_bounds(s_);
        const Vec3 e = hi - lo;
        cell_ = std::max({e.x, e.y, e.z}) / 56.0f;
        lo_ = lo - Vec3{cell_, cell_, cell_};
        for (std::size_t a = 0; a < 3; ++a) n_[a] = static_cast<int>(specimen_detail::axis_of(e, static_cast<int>(a)) / cell_) + 3;
        cells_.resize(static_cast<std::size_t>(n_[0]) * static_cast<std::size_t>(n_[1]) * static_cast<std::size_t>(n_[2]));
        const float reach = 0.5f * cell_;
        for (std::size_t i = 0; i < s_.crystals.size(); ++i) {
            const auto& c = s_.crystals[i];
            const auto a = index(c.lo - Vec3{reach, reach, reach}), b = index(c.hi + Vec3{reach, reach, reach});
            for (int z = a[2]; z <= b[2]; ++z)
                for (int y = a[1]; y <= b[1]; ++y)
                    for (int x = a[0]; x <= b[0]; ++x) cells_[at(x, y, z)].push_back(static_cast<std::uint32_t>(i));
        }
    }
    struct Nearest { float d{1.0e9f}; const SpecimenCrystal* crystal{nullptr}; };
    [[nodiscard]] Nearest nearest(Vec3 p) const {
        Nearest n{0.5f * cell_, nullptr};
        const auto i = index(p);
        for (const std::uint32_t k : cells_[at(i[0], i[1], i[2])])
            if (const float d = crystal_distance(s_.crystals[k], p); d < n.d) n = {d, &s_.crystals[k]};
        if (s_.host)
            if (const float d = s_.host(p); d < n.d) n = {d, nullptr};
        return n;
    }
    [[nodiscard]] const SpecimenScene& scene() const noexcept { return s_; }

private:
    [[nodiscard]] std::array<int, 3> index(Vec3 p) const noexcept {
        const Vec3 q = (p - lo_) * (1.0f / cell_);
        return {std::clamp(static_cast<int>(q.x), 0, n_[0] - 1), std::clamp(static_cast<int>(q.y), 0, n_[1] - 1), std::clamp(static_cast<int>(q.z), 0, n_[2] - 1)};
    }
    [[nodiscard]] std::size_t at(int x, int y, int z) const noexcept { return static_cast<std::size_t>(x) + static_cast<std::size_t>(n_[0]) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(n_[1]) * static_cast<std::size_t>(z)); }
    SpecimenScene s_;
    float cell_{1.0f};
    Vec3 lo_{};
    std::array<int, 3> n_{1, 1, 1};
    std::vector<std::vector<std::uint32_t>> cells_{};
};

// For build_voxels() and build_polygons()
[[nodiscard]] inline ProceduralShape specimen_shape(SpecimenScene scene, float detail = 0.03f) {
    ProceduralShape shape{};
    shape.name = scene.name;
    const auto [lo, hi] = specimen_bounds(scene);
    const Vec3 pad{0.05f, 0.05f, 0.05f};
    shape.min = lo - pad;
    shape.max = hi + pad;
    shape.detail_m = detail;
    const auto field = std::make_shared<const SpecimenField>(std::move(scene));
    shape.distance = [field](Vec3 p) { return field->nearest(p).d; };
    shape.look = [field](Vec3 p, Vec3) {
        const auto n = field->nearest(p);
        const auto& s = field->scene();
        const HostPaint paint = n.crystal == nullptr && s.host_paint ? s.host_paint(p) : HostPaint{s.host_material};
        const SpecimenMaterial& m = s.materials[n.crystal != nullptr ? n.crystal->material : paint.material];
        return SurfaceLook{specimen_color(m, n.crystal, p, paint.mix), m.roughness, m.kind == OpticKind::Metal || m.kind == OpticKind::MetalPlate ? 1.0f : 0.0f,
                           static_cast<std::uint16_t>((n.crystal != nullptr ? n.crystal->material : paint.material) + 1U)};
    };
    return shape;
}

// How finely a specimen's missing pieces are cut into polygons. A fine hollow takes about a thousand triangles, so
// only the largest get them; the next few hundred are coarser, and the rest, too small to matter there, are left out.
struct ChipDetail { float fine{0.0f}, coarse{0.0f}; }; // smallest radius cut finely, and cut at all
[[nodiscard]] inline ChipDetail chip_detail(const SpecimenScene& s) {
    std::vector<float> sizes;
    for (const auto& c : s.crystals)
        for (const auto& f : c.flaws)
            if (f.kind == FlawKind::Chip) sizes.push_back(f.r);
    std::sort(sizes.begin(), sizes.end(), std::greater<>{});
    return {sizes.size() > 60U ? sizes[59] : 0.0f, sizes.size() > 400U ? sizes[399] : 0.0f};
}

// Presses the missing pieces of a crystal into its faces: triangles near a chip are split until they
// are small, then their corners move onto the wall of the hollow. Neighbours split alike, so no gaps open.
inline void carve_chips(PolygonMesh& m, const SpecimenCrystal& c, ChipDetail detail) {
    if (c.flaws.empty() || c.flaws.front().kind != FlawKind::Chip) return;
    struct Corner { Vec3 p{}, n{}; };
    std::vector<std::array<Corner, 3>> now, next;
    std::vector<Vec3> corners; // faces work out their corners alone, a rounding error apart: make them truly shared
    const float near_ = std::min(2.0e-4f, 2.0e-3f * c.half_width);
    for (Vec3& p : m.positions) {
        const auto it = std::find_if(corners.begin(), corners.end(), [&](Vec3 q) { return length3(q - p) < near_; });
        if (it != corners.end()) p = *it;
        else corners.push_back(p);
    }
    for (std::size_t i = 0; i + 2U < m.triangles.size(); i += 3U) {
        std::array<Corner, 3> t{};
        for (std::size_t k = 0; k < 3U; ++k) t[k] = {m.positions[m.triangles[i + k]], m.normals[m.triangles[i + k]]};
        now.push_back(t);
    }
    for (const auto& f : c.flaws) {
        if (f.kind != FlawKind::Chip) break;
        const Vec3 o = c.center + c.frame.to_world(f.p);
        if (f.r < detail.coarse) continue;
        const float fine = (f.r > 0.75f * c.half_width ? 0.040f : f.r < detail.fine ? 0.45f : 0.24f) * f.r; // the hollow of a bowl is smooth
        const auto split = [&](Vec3 a, Vec3 b) { // the same answer from both sides of an edge
            const Vec3 e = b - a;
            const float len2 = dot3(e, e);
            if (len2 <= fine * fine) return false;
            const float k = std::clamp(dot3(o - a, e) / len2, 0.0f, 1.0f);
            return length3(a + e * k - o) < 1.05f * f.r;
        };
        for (int round = 0; round < 24; ++round) {
            bool any = false;
            next.clear();
            for (const auto& t : now) {
                std::array<bool, 3> cut{};
                int cuts = 0;
                for (std::size_t k = 0; k < 3U; ++k) {
                    const Vec3 a = t[k].p, b = t[(k + 1U) % 3U].p;
                    const bool swap = std::tie(b.x, b.y, b.z) < std::tie(a.x, a.y, a.z);
                    cut[k] = swap ? split(b, a) : split(a, b);
                    cuts += cut[k] ? 1 : 0;
                }
                if (cuts == 0) { // a chip in the middle of a large face touches none of its edges
                    const Vec3 n = cross3(t[1].p - t[0].p, t[2].p - t[0].p);
                    const float twice = length3(n), high = twice > 0.0f ? dot3(o - t[0].p, n) / twice : 1.0e9f;
                    const Vec3 on = o - n * (high / std::max(twice, 1.0e-12f));
                    const float longest = std::max({length3(t[1].p - t[0].p), length3(t[2].p - t[1].p), length3(t[0].p - t[2].p)});
                    bool inside = std::abs(high) < 1.05f * f.r && longest > fine;
                    for (std::size_t k = 0; k < 3U && inside; ++k)
                        inside = dot3(cross3(t[(k + 1U) % 3U].p - t[k].p, on - t[k].p), n) > 1.0e-3f * twice * twice;
                    if (!inside) { next.push_back(t); continue; }
                    any = true;
                    const Corner mid{on, t[0].n};
                    next.insert(next.end(), {{t[0], t[1], mid}, {t[1], t[2], mid}, {t[2], t[0], mid}});
                    continue;
                }
                any = true;
                const auto half = [&](std::size_t k) { return Corner{(t[k].p + t[(k + 1U) % 3U].p) * 0.5f, t[k].n}; };
                if (cuts == 3) {
                    const Corner a = half(0), b = half(1), d = half(2);
                    next.insert(next.end(), {{t[0], a, d}, {a, t[1], b}, {d, b, t[2]}, {a, b, d}});
                } else if (cuts == 2) {
                    const std::size_t k = !cut[0] ? 1U : (!cut[1] ? 2U : 0U), k1 = (k + 1U) % 3U, k2 = (k + 2U) % 3U; // edges k and k + 1 are cut
                    const Corner a = half(k), b = half(k1);
                    next.insert(next.end(), {{t[k], a, t[k2]}, {a, t[k1], b}, {a, b, t[k2]}});
                } else {
                    const std::size_t k = cut[0] ? 0U : (cut[1] ? 1U : 2U), k1 = (k + 1U) % 3U, k2 = (k + 2U) % 3U;
                    const Corner a = half(k);
                    next.insert(next.end(), {{t[k], a, t[k2]}, {a, t[k1], t[k2]}});
                }
            }
            now.swap(next);
            if (!any) break;
        }
        for (auto& t : now) {
            const Vec3 mid = (t[0].p + t[1].p + t[2].p) * (1.0f / 3.0f);
            const bool wall = length3(mid - o) < f.r;
            for (Corner& k : t) {
                const Vec3 e = k.p - o;
                const float len = length3(e);
                if (len < f.r) k.p = o + e * (f.r / std::max(len, 1.0e-9f));
                if (wall) k.n = normalize3(o - k.p);
            }
        }
    }
    m = {};
    std::map<std::array<std::uint32_t, 6>, std::uint32_t> known;
    for (const auto& t : now) {
        const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        if (same(t[0].p, t[1].p) || same(t[1].p, t[2].p) || same(t[2].p, t[0].p)) continue;
        for (const Corner& k : t) {
            const std::array<std::uint32_t, 6> key{std::bit_cast<std::uint32_t>(k.p.x), std::bit_cast<std::uint32_t>(k.p.y), std::bit_cast<std::uint32_t>(k.p.z),
                                                   std::bit_cast<std::uint32_t>(k.n.x), std::bit_cast<std::uint32_t>(k.n.y), std::bit_cast<std::uint32_t>(k.n.z)};
            const auto [it, fresh] = known.try_emplace(key, static_cast<std::uint32_t>(m.positions.size()));
            if (fresh) { m.positions.push_back(k.p); m.normals.push_back(k.n); }
            m.triangles.push_back(it->second);
        }
    }
}

// Every crystal as its exact flat faces, plus the host rock: the sharpest polygon version. looks[i].tag is the material + 1.
[[nodiscard]] inline PolygonMesh specimen_facet_mesh(const SpecimenScene& s, std::vector<std::uint32_t>* crystal_of = nullptr, bool streaks = false) {
    PolygonMesh m = s.host_mesh;
    const ChipDetail chips = chip_detail(s);
    const auto look = [&](std::uint32_t k, const SpecimenCrystal* c, Vec3 p, float mix = -1.0f) {
        const SpecimenMaterial& q = s.materials[k];
        return SurfaceLook{specimen_color(q, c, p, mix), q.roughness, q.kind == OpticKind::Metal || q.kind == OpticKind::MetalPlate ? 1.0f : 0.0f, static_cast<std::uint16_t>(k + 1U)};
    };
    m.looks.clear();
    for (const Vec3 p : m.positions) {
        const HostPaint paint = s.host_paint ? s.host_paint(p) : HostPaint{s.host_material};
        m.looks.push_back(look(paint.material, nullptr, p, paint.mix));
    }
    if (crystal_of != nullptr) crystal_of->assign(m.positions.size(), 0xFFFFFFFFU); // host rock
    for (const auto& c : s.crystals) {
        PolygonMesh one{};
        const auto face = [&](const std::vector<Vec3>& ring, Vec3 n) {
            const auto first = static_cast<std::uint32_t>(one.positions.size());
            one.positions.insert(one.positions.end(), ring.begin(), ring.end());
            one.normals.insert(one.normals.end(), ring.size(), n);
            for (std::uint32_t i = 2; i < ring.size(); ++i) one.triangles.insert(one.triangles.end(), {first, first + i - 1U, first + i});
        };
        CrystalForm form = c.form;
        if (form.empty()) // a small ball becomes a 12-sided bead
            for (int i = 0; i < 12; ++i) {
                const float y = 1.0f - (static_cast<float>(i) + 0.5f) / 6.0f;
                form.push_back({crystal_forms::around(2.3999632f * static_cast<float>(i), y), c.half_width});
            }
        const CrystalFrame f = c.form.empty() ? CrystalFrame{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}} : c.frame;
        if (c.skin) {
            const PolygonMesh& k = c.skin->mesh; const bool mirrored = dot3(cross3(f.u, f.axis), f.v) < 0.0f; one.triangles = k.triangles; if (mirrored) for (std::size_t t = 0; t + 2 < one.triangles.size(); t += 3) std::swap(one.triangles[t + 1], one.triangles[t + 2]);
            for (const Vec3 p : k.positions) one.positions.push_back(c.center + f.to_world(p));
            for (const Vec3 n : k.normals) one.normals.push_back(f.to_world(n));
            form.clear();
        } else if (c.relief) { // spokes and rings on the uneven face, straight sides, a flat back
            const std::uint32_t rings = std::clamp(c.relief->cells / 3U, 32U, 224U), spokes = rings * 5U / 8U * 8U; const bool mirrored = dot3(cross3(f.u, f.axis), f.v) < 0.0f;
            const float low = -form.front().d; float top = 1.0e9f; for (const auto& q : form) if (q.n.y > 0.5f) top = std::min(top, q.d / q.n.y);
            const auto add = [&](Vec3 p, Vec3 n) { one.positions.push_back(c.center + f.to_world(p)); one.normals.push_back(f.to_world(normalize3(n))); return static_cast<std::uint32_t>(one.positions.size()) - 1U; };
            const auto put = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z) { if (mirrored) std::swap(y, z); one.triangles.insert(one.triangles.end(), {x, y, z}); };
            const auto under = [&](float x, float z) { const auto h = c.relief->at(x, z); return add({x, low + h[0], z}, {h[1], -1.0f, h[2]}); };
            struct Rim { float x, z; Vec3 n; }; std::vector<Rim> rim(spokes);
            for (std::uint32_t i = 0; i < spokes; ++i) { const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(spokes), x = std::cos(a), z = std::sin(a); float t = 1.0e9f; Vec3 n{}; for (const auto& q : form) if (const float k = q.n.x * x + q.n.z * z; k > 0.1f && q.d / k < t) { t = q.d / k; n = q.n; } rim[i] = {x * t, z * t, n}; }
            const std::uint32_t middle = under(0.0f, 0.0f), first = middle + 1U;
            for (std::uint32_t r = 1; r <= rings; ++r) for (const Rim& e : rim) { const float t = static_cast<float>(r) / static_cast<float>(rings); (void)under(e.x * t, e.z * t); }
            for (std::uint32_t i = 0; i < spokes; ++i) { const std::uint32_t n = (i + 1U) % spokes; put(middle, first + i, first + n); for (std::uint32_t r = 0; r + 1U < rings; ++r) { const std::uint32_t p = first + r * spokes; put(p + i, p + spokes + i, p + spokes + n); put(p + i, p + spokes + n, p + n); } }
            const std::uint32_t edge = first + rings * spokes; for (const Rim& e : rim) (void)add({e.x, low + c.relief->at(e.x, e.z)[0], e.z}, e.n); for (const Rim& e : rim) (void)add({e.x, top, e.z}, e.n); for (const Rim& e : rim) (void)add({e.x, top, e.z}, {0, 1, 0});
            const std::uint32_t back = add({0, top, 0}, {0, 1, 0}); for (std::uint32_t i = 0; i < spokes; ++i) { const std::uint32_t n = (i + 1U) % spokes; put(edge + i, edge + spokes + i, edge + spokes + n); put(edge + i, edge + spokes + n, edge + n); put(back, edge + 2U * spokes + n, edge + 2U * spokes + i); }
            form.clear();
        } else if (c.dome_round > 0.0f) { // a tumbled stone, smooth all round
            constexpr std::uint32_t kRound = 192U, kUp = 96U; const Pebble pebble{c.dome, c.dome_round, c.dome_taper}; const bool mirrored = dot3(cross3(f.u, f.axis), f.v) < 0.0f;
            const auto add = [&](Vec3 way) { const Vec3 p = pebble.at(way); one.positions.push_back(c.center + f.to_world(p)); one.normals.push_back(f.to_world(pebble.normal(p))); return static_cast<std::uint32_t>(one.positions.size()) - 1U; };
            const auto put = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z) { if (mirrored) std::swap(y, z); one.triangles.insert(one.triangles.end(), {x, y, z}); };
            const std::uint32_t foot = add({0, -1, 0}), top = add({0, 1, 0}), first = top + 1U;
            for (std::uint32_t j = 1; j < kUp; ++j) for (std::uint32_t i = 0; i < kRound; ++i) { const float a = 3.1415927f * (static_cast<float>(j) / static_cast<float>(kUp) - 0.5f), b = 6.2831853f * static_cast<float>(i) / static_cast<float>(kRound); add({std::cos(a) * std::cos(b), std::sin(a), std::cos(a) * std::sin(b)}); }
            for (std::uint32_t i = 0; i < kRound; ++i) { const std::uint32_t n = (i + 1U) % kRound, last = first + (kUp - 2U) * kRound; put(foot, first + i, first + n); put(top, last + n, last + i); for (std::uint32_t j = 0; j + 2U < kUp; ++j) { const std::uint32_t p = first + j * kRound; put(p + i, p + kRound + i, p + kRound + n); put(p + i, p + kRound + n, p + n); } }
            form.clear();
        } else if (c.dome.x > 0.0f && form.size() > 6U) { // a dome over straight sides: back, sides and top meet in sharp rims
            constexpr std::uint32_t kRound = 288U, kRings = 24U; const float low = -form.front().d; const bool mirrored = dot3(cross3(f.u, f.axis), f.v) < 0.0f;
            struct Rim { float x, z, foot, edge, y; Vec3 n; }; std::vector<Rim> rim(kRound);
            for (std::uint32_t i = 0; i < kRound; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(kRound); Rim r{std::cos(a), std::sin(a), 0.0f, 0.0f, 0.0f, {}};
                const auto reach = [&](float y) { float t = 1.0e9f; for (const auto& q : form) if (const float k = q.n.x * r.x + q.n.z * r.z; k > 0.1f) if (const float e = (q.d - q.n.y * y) / k; e < t) { t = e; r.n = q.n; } return t; };
                for (int k = 0; k < 6; ++k) { r.edge = reach(r.y); r.y = c.dome.y * std::sqrt(std::max(0.0f, 1.0f - (r.x * r.x / (c.dome.x * c.dome.x) + r.z * r.z / (c.dome.z * c.dome.z)) * r.edge * r.edge)); }
                r.foot = reach(low); rim[i] = r;
            }
            const auto add = [&](Vec3 p, Vec3 n) { one.positions.push_back(c.center + f.to_world(p)); one.normals.push_back(f.to_world(n)); return static_cast<std::uint32_t>(one.positions.size()) - 1U; };
            const auto put = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z) { if (mirrored) std::swap(y, z); one.triangles.insert(one.triangles.end(), {x, y, z}); };
            const auto ring = [&](const auto& point) { const auto first = static_cast<std::uint32_t>(one.positions.size()); for (const Rim& r : rim) point(r); return first; };
            const auto join = [&](std::uint32_t a, std::uint32_t b) { for (std::uint32_t i = 0; i < kRound; ++i) { const std::uint32_t n = (i + 1U) % kRound; put(a + i, b + i, b + n); put(a + i, b + n, a + n); } };
            const auto fan = [&](std::uint32_t middle, std::uint32_t a, bool top) { for (std::uint32_t i = 0; i < kRound; ++i) { const std::uint32_t n = (i + 1U) % kRound; if (top) put(middle, a + n, a + i); else put(middle, a + i, a + n); } };
            const std::uint32_t back = ring([&](const Rim& r) { add({r.x * r.foot, low, r.z * r.foot}, {0, -1, 0}); }); fan(add({0, low, 0}, {0, -1, 0}), back, false);
            const std::uint32_t foot = ring([&](const Rim& r) { add({r.x * r.foot, low, r.z * r.foot}, r.n); }); join(foot, ring([&](const Rim& r) { add({r.x * r.edge, r.y, r.z * r.edge}, r.n); }));
            const auto cap = [&](float t) { return ring([&](const Rim& r) { const float x = r.x * r.edge * t, z = r.z * r.edge * t, y = c.dome.y * std::sqrt(std::max(0.0f, 1.0f - x * x / (c.dome.x * c.dome.x) - z * z / (c.dome.z * c.dome.z))); add({x, y, z}, normalize3({x / (c.dome.x * c.dome.x), y / (c.dome.y * c.dome.y), z / (c.dome.z * c.dome.z)})); }); };
            std::uint32_t last = cap(1.0f); for (std::uint32_t k = 1; k < kRings; ++k) { const std::uint32_t next = cap(1.0f - static_cast<float>(k) / static_cast<float>(kRings)); join(last, next); last = next; } fan(add({0, c.dome.y, 0}, {0, 1, 0}), last, true);
            form.clear();
        } else if (c.dome.x > 0.0f) { // a smooth dome on its flat back, form[0]
            constexpr std::uint32_t kRound = 128U, kUp = 40U; const float low = -form.front().d, start = std::asin(std::clamp(low / c.dome.y, -1.0f, 1.0f));
            const bool mirrored = dot3(cross3(f.u, f.axis), f.v) < 0.0f; std::vector<Vec3> back;
            for (std::uint32_t j = 0; j <= kUp; ++j) for (std::uint32_t i = 0; i < kRound; ++i) {
                const float a = std::lerp(start, 1.5707963f, static_cast<float>(j) / static_cast<float>(kUp)), b = 6.2831853f * static_cast<float>(i) / static_cast<float>(kRound);
                const Vec3 k{std::cos(a) * std::cos(b), std::sin(a), std::cos(a) * std::sin(b)}, p{k.x * c.dome.x, k.y * c.dome.y, k.z * c.dome.z};
                one.positions.push_back(c.center + f.to_world(p)); one.normals.push_back(f.to_world(normalize3({k.x / c.dome.x, k.y / c.dome.y, k.z / c.dome.z}))); if (j == 0U) back.push_back(one.positions.back());
            }
            const auto put = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z) { if (mirrored) std::swap(y, z); one.triangles.insert(one.triangles.end(), {x, y, z}); };
            for (std::uint32_t j = 0; j < kUp; ++j) for (std::uint32_t i = 0; i < kRound; ++i) { const std::uint32_t n = (i + 1U) % kRound, p = j * kRound; put(p + i, p + kRound + i, p + kRound + n); if (j + 1U <= kUp) put(p + i, p + kRound + n, p + n); }
            const auto first = static_cast<std::uint32_t>(one.positions.size()); for (const Vec3 p : back) { one.positions.push_back(p); one.normals.push_back(f.to_world({0, -1, 0})); }
            for (std::uint32_t i = 2; i < kRound; ++i) put(first, first + i - 1U, first + i);
            form.clear();
        }
        const std::vector<Vec3> all = specimen_detail::corners(form);
        for (const auto& q : form) {
            std::vector<Vec3> ring;
            for (const Vec3 p : all)
                if (std::abs(dot3(q.n, p) - q.d) < 2.0e-4f * (std::abs(q.d) + 1.0e-3f) && std::none_of(ring.begin(), ring.end(), [&](Vec3 o) { return length3(o - p) < 1.0e-5f; })) ring.push_back(p);
            if (ring.size() < 3U) continue;
            Vec3 mid{};
            for (const Vec3 p : ring) mid = mid + p * (1.0f / static_cast<float>(ring.size()));
            const CrystalFrame t = crystal_frame(q.n);
            const float mirrored = dot3(cross3(f.u, f.axis), f.v) < 0.0f ? -1.0f : 1.0f; // crystal_frame() is left-handed, spin() is not
            const float turn = dot3(cross3(t.u, t.v), q.n) > 0.0f ? mirrored : -mirrored;
            std::sort(ring.begin(), ring.end(), [&](Vec3 a, Vec3 b) { return turn * std::atan2(dot3(a - mid, t.v), dot3(a - mid, t.u)) < turn * std::atan2(dot3(b - mid, t.v), dot3(b - mid, t.u)); });
            for (Vec3& p : ring) p = c.center + f.to_world(p);
            face(ring, f.to_world(q.n));
        }
        if (!c.skin && !c.relief) carve_chips(one, c, chips);
        if (streaks && s.materials[c.material].film_look > 0.0f && s.materials[c.material].film_streak[0] > 0.0f) { // corners carry the colour: enough of them for the streaks
            const auto& w = s.materials[c.material].film_streak;
            const auto size = [&](std::uint32_t i, std::uint32_t j) { const Vec3 e = one.positions[i] - one.positions[j]; const float u = dot3(e, c.frame.u) * w[1] * 5.0f, a = dot3(e, c.frame.axis) * w[2] * 0.7f, b = dot3(e, c.frame.v) * w[2] * 1.4f; return u * u + a * a + b * b; };
            std::vector<std::array<std::uint32_t, 3>> todo;
            for (std::size_t i = 0; i + 2U < one.triangles.size(); i += 3U) todo.push_back({one.triangles[i], one.triangles[i + 1U], one.triangles[i + 2U]});
            one.triangles.clear();
            std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> middle;
            while (!todo.empty()) { // an edge is cut because of its own length, so both sides of it agree
                const auto t = todo.back();
                todo.pop_back();
                std::size_t k = 0;
                for (std::size_t e = 1; e < 3U; ++e) if (size(t[e], t[(e + 1U) % 3U]) > size(t[k], t[(k + 1U) % 3U])) k = e;
                const std::uint32_t a = t[k], b = t[(k + 1U) % 3U], o = t[(k + 2U) % 3U];
                if (size(a, b) <= 1.0f) { one.triangles.insert(one.triangles.end(), t.begin(), t.end()); continue; }
                const auto [at, fresh] = middle.try_emplace({std::min(a, b), std::max(a, b)}, static_cast<std::uint32_t>(one.positions.size()));
                if (fresh) { const Vec3 p = (one.positions[a] + one.positions[b]) * 0.5f, n = one.normals[a]; one.positions.push_back(p); one.normals.push_back(n); }
                todo.push_back({a, at->second, o});
                todo.push_back({at->second, b, o});
            }
        }
        const auto first = static_cast<std::uint32_t>(m.positions.size());
        m.positions.insert(m.positions.end(), one.positions.begin(), one.positions.end());
        m.normals.insert(m.normals.end(), one.normals.begin(), one.normals.end());
        for (const Vec3 p : one.positions) m.looks.push_back(look(c.material, &c, p));
        if (c.skin) for (std::size_t i = 0; i < one.positions.size() && i < c.skin->mesh.looks.size(); ++i) m.looks[first + i].roughness = c.skin->mesh.looks[i].roughness;
        if (crystal_of != nullptr) crystal_of->resize(m.positions.size(), static_cast<std::uint32_t>(&c - s.crystals.data()));
        for (const std::uint32_t i : one.triangles) m.triangles.push_back(first + i);
    }
    return m;
}

// Which mineral and which crystal fills each voxel, for drawing voxels with real see-through crystals
struct SpecimenVoxels {
    std::uint32_t nx{0U}, ny{0U}, nz{0U};
    float voxel{0.0f};
    Vec3 origin{};
    std::vector<std::uint32_t> cells{}; // 0 = empty, else (material + 1) << 24 | crystal. 0xFFFFFF = host rock, 0xFFFF00 + 0..254 = host with that colour mix
};
[[nodiscard]] inline SpecimenVoxels specimen_voxels(const SpecimenScene& s, float voxel) {
    SpecimenVoxels v{};
    v.voxel = voxel;
    if (s.shape) {
        const VoxelGrid g = build_voxels(*s.shape, voxel, std::max(1U, std::thread::hardware_concurrency() / 2U));
        v.origin = g.origin;
        v.nx = static_cast<std::uint32_t>(g.nx);
        v.ny = static_cast<std::uint32_t>(g.ny);
        v.nz = static_cast<std::uint32_t>(g.nz);
        v.cells.resize(g.voxels.size());
        for (std::size_t i = 0; i < v.cells.size(); ++i)
            if (g.voxels[i].solid != 0U) v.cells[i] = (s.host_material + 1U) << 24U | static_cast<std::uint32_t>(g.voxels[i].r) << 16U | static_cast<std::uint32_t>(g.voxels[i].g) << 8U | g.voxels[i].b;
        return v;
    }
    const auto [lo, hi] = specimen_bounds(s);
    v.origin = lo;
    v.nx = static_cast<std::uint32_t>((hi.x - lo.x) / voxel) + 1U;
    v.ny = static_cast<std::uint32_t>((hi.y - lo.y) / voxel) + 1U;
    v.nz = static_cast<std::uint32_t>((hi.z - lo.z) / voxel) + 1U;
    v.cells.assign(static_cast<std::size_t>(v.nx) * v.ny * v.nz, 0U);
    const auto fill = [&](Vec3 a, Vec3 b, const auto& inside, const auto& value, bool over_crystals) {
        const auto cut = [&](float x, std::uint32_t n) { return static_cast<std::uint32_t>(std::clamp(static_cast<int>(x / voxel), 0, static_cast<int>(n) - 1)); };
        std::size_t filled = 0;
        for (std::uint32_t z = cut(a.z - lo.z, v.nz); z <= cut(b.z - lo.z, v.nz); ++z)
            for (std::uint32_t y = cut(a.y - lo.y, v.ny); y <= cut(b.y - lo.y, v.ny); ++y)
                for (std::uint32_t x = cut(a.x - lo.x, v.nx); x <= cut(b.x - lo.x, v.nx); ++x) {
                    const Vec3 p = lo + Vec3{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, static_cast<float>(z) + 0.5f} * voxel;
                    std::uint32_t& cell = v.cells[x + static_cast<std::size_t>(v.nx) * (y + static_cast<std::size_t>(v.ny) * z)];
                    if (!inside(p)) continue;
                    ++filled;
                    if (cell == 0U || (cell & 0xFFFFFFU) >= 0xFFFF00U || over_crystals) cell = value(p);
                }
        return filled;
    };
    const auto host = [&](Vec3 p) {
        const HostPaint paint = s.host_paint ? s.host_paint(p) : HostPaint{s.host_material};
        return ((paint.material + 1U) << 24U) | 0xFFFF00U | (paint.mix < 0.0f ? 255U : static_cast<std::uint32_t>(std::min(paint.mix, 1.0f) * 254.0f));
    };
    if (s.host) fill(s.host_min, s.host_max, [&](Vec3 p) { return s.host(p) < 0.0f; }, host, false);
    for (std::size_t i = 0; i < s.crystals.size(); ++i) {
        const auto& c = s.crystals[i];
        const auto value = [k = ((c.material + 1U) << 24U) | static_cast<std::uint32_t>(i)](Vec3) { return k; };
        const bool solid = s.materials[c.material].kind != OpticKind::Clear;
        if (fill(c.lo, c.hi, [&](Vec3 p) { return crystal_distance(c, p) < 0.0f; }, value, solid) == 0U) fill(c.center, c.center, [](Vec3) { return true; }, value, false);
    }
    return v;
}

} // namespace dve::geo

#include "mineral_specimen_library.hpp"
#include "mineral_specimen_library_2.hpp"
#include "specimen_presets.hpp"
