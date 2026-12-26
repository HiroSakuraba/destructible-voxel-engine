// Leaves made from their botany: an outline of lobes and teeth, a net of veins that reaches into them, and from both
// the colour, relief, thickness and edge maps that light, season and wear work with (common/leaf_season.hlsli).
#include "leaf_blade.hpp"
#include "plant_builder.hpp"

#include <array>
#include <numbers>
#include <thread>

namespace dve::vegetation {
namespace {
constexpr float kDegrees = std::numbers::pi_v<float> / 180.0F;

struct Point { float x{}, y{}; };
Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
Point operator*(Point a, float s) { return {a.x * s, a.y * s}; }
float dot2(Point a, Point b) { return a.x * b.x + a.y * b.y; }
float length2(Point a) { return std::sqrt(dot2(a, a)); }
Point way(float degrees) { return {std::sin(degrees * kDegrees), std::cos(degrees * kDegrees)}; }

float hash2(int x, int y, std::uint32_t salt) { return chance(static_cast<std::uint32_t>(x) * 73856093U ^ static_cast<std::uint32_t>(y) * 19349663U ^ salt * 83492791U); }
float noise2(Point p, std::uint32_t salt) {
    const float fx = std::floor(p.x), fy = std::floor(p.y); const int x = static_cast<int>(fx), y = static_cast<int>(fy);
    float u = p.x - fx, v = p.y - fy; u = u * u * (3.0F - 2.0F * u); v = v * v * (3.0F - 2.0F * v);
    return std::lerp(std::lerp(hash2(x, y, salt), hash2(x + 1, y, salt), u), std::lerp(hash2(x, y + 1, salt), hash2(x + 1, y + 1, salt), u), v);
}
float clouds(Point p, std::uint32_t salt) { return 0.55F * noise2(p, salt) + 0.3F * noise2(p * 2.1F, salt + 1U) + 0.15F * noise2(p * 4.3F, salt + 2U); }
float smooth(float a, float b, float v) { const float t = std::clamp((v - a) / (b - a), 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }

// A lobe lies along an axis. Its half width is t^base * (1-t)^tip, scaled so that `width` is the widest place:
// small `tip` ends round, 1 ends in a point, more ends drawn out.
struct Lobe {
    float x{}, y{}, angle{}, length{1.0F}, width{0.3F}, base{0.6F}, tip{1.0F};
    float teeth{}, depth{}, bend{};
    int ribs{};              // pairs of side veins
    float ribAngle{48.0F};
    bool cut{}, vein{true};
};
struct Shape {
    const char* name; float meters; float wax; float net; float relief; float mottle;
    Float3 color;            // linear, of the upper side
    std::array<float, 5> autumn;  // yellow, orange, red, purple, brown
    float petiole;           // of the blade's length
    std::vector<Lobe> lobes;
    // Where lobes cannot tell the shape: its right half from the tip to the stalk, drawn after real leaves. Curves run
    // through the points; the third number marks a sharp corner. The lobes then only carry veins and cuts.
    std::vector<std::array<float, 3>> half;
    Float3 through{0.27F, 0.44F, 0.022F}; // colour of the light that has crossed it
    float grain{};                        // the domes of its skin
};

// Both sides of a leaf at once
void pair(std::vector<Lobe>& to, Lobe l) { to.push_back(l); l.x = -l.x; l.angle = -l.angle; l.bend = -l.bend; to.push_back(l); }

std::vector<Lobe> palmate(float side, float sideLength, float low, float lowLength, float width, float sub, float subLength, float teeth, float depth, float tip) {
    std::vector<Lobe> l{{0, 0, 0, 1.0F, width, 0.75F, tip, teeth, depth, 0, 3, 42.0F}};
    pair(l, {0, 0, side, sideLength, width * 0.92F, 0.75F, tip, teeth, depth, 0.03F, 3, 42.0F});
    if (lowLength > 0.0F) pair(l, {0, 0, low, lowLength, width * 0.62F, 0.6F, tip, teeth, depth, 0.03F, 2, 42.0F});
    // The palm that joins the lobes
    l.push_back({0, -0.05F, 0, 0.60F, 0.23F, 0.5F, 0.5F, 0, 0, 0, 0, 0, false, false});
    if (subLength > 0.0F) {
        const auto points = [&](float angle, float length, float at) {
            const Point o = way(angle) * (length * at);
            for (const float s : {-1.0F, 1.0F}) l.push_back({o.x, o.y, angle + s * sub, subLength * length, width * 0.42F, 0.45F, tip, 0, 0, 0, 0, 0, false, true});
        };
        points(0, 1.0F, 0.50F); points(side, sideLength, 0.52F); points(-side, sideLength, 0.52F);
        if (subLength > 0.3F) { points(0, 1.0F, 0.70F); }
    }
    return l;
}
std::vector<Lobe> pinnate(float width, int pairs, float reach, float lobeWidth, float angle, float tip, float bristles) {
    std::vector<Lobe> l{{0, 0, 0, 1.0F, width, 0.7F, tip < 0.7F ? 0.5F : 0.9F, 0, 0, 0, 0, 0}};
    for (int i = 0; i < pairs; ++i) {
        const float t = 0.20F + 0.62F * static_cast<float>(i) / static_cast<float>(std::max(pairs - 1, 1)), size = std::sin((0.22F + 0.62F * t) * std::numbers::pi_v<float>);
        const float a = angle * (1.15F - 0.45F * t), length = reach * size;
        pair(l, {0, t - 0.08F, a, length, lobeWidth * (0.7F + 0.5F * size), 0.4F, tip, 0, 0, 0.0F, bristles > 0.0F ? 1 : 0, 35.0F});
        if (bristles > 0.0F) {
            const Point o = Point{0, t - 0.08F} + way(a) * (length * 0.62F);
            for (const float s : {-1.0F, 1.0F}) pair(l, {o.x, o.y, a + s * 32.0F, bristles * length, lobeWidth * 0.42F, 0.35F, 1.2F, 0, 0, 0, 0, 0, false, true});
        }
    }
    return l;
}
std::vector<Lobe> blade(float width, float base, float tip, float teeth, float depth, int ribs, float ribAngle) { return {{0, 0, 0, 1.0F, width, base, tip, teeth, depth, 0, ribs, ribAngle}}; }

// Main vein from one place to another
Lobe vein_to(Point a, Point b, int ribs = 0, float bend = 0.0F) { const Point d = b - a; return {a.x, a.y, std::atan2(d.x, d.y) / kDegrees, length2(d), 0.12F, 1, 1, 0, 0, bend, ribs, 46.0F, false, true}; }
std::vector<Lobe> veins_of(std::initializer_list<std::pair<Point, int>> mains, std::initializer_list<std::pair<Point, Point>> sides) {
    std::vector<Lobe> l;
    for (const auto& [to, ribs] : mains) if (to.x == 0.0F) l.push_back(vein_to({}, to, ribs)); else pair(l, vein_to({}, to, ribs, 0.02F));
    for (const auto& [from, to] : sides) pair(l, vein_to(from, to));
    return l;
}

std::vector<Lobe> heart() {
    std::vector<Lobe> l{{0, 0, 0, 0.99F, 0.30F, 1, 1, 0, 0, 0, 5, 64.0F}};
    pair(l, {0, 0, 157.0F, 0.52F, 0.02F, 1, 1, 0, 0, 0.05F}); pair(l, {0, 0, 124.0F, 0.56F, 0.02F, 1, 1, 0, 0, 0.05F}); pair(l, {0, 0, 89.0F, 0.52F, 0.02F, 1, 1, 0, 0, -0.05F});
    return l;
}
std::vector<Lobe> monstera() {
    std::vector<Lobe> l{{0, 0, 0, 0.98F, 0.34F, 1, 1, 0, 0, 0, 7, 68.0F}};
    pair(l, {0, 0, 128.0F, 0.40F, 0.02F, 1, 1, 0, 0, 0.05F}); pair(l, {0, 0, 96.0F, 0.46F, 0.02F, 1, 1, 0, 0, -0.03F});
    for (int i = 0; i < 6; ++i) {
        const float t = 0.12F + 0.125F * static_cast<float>(i), angle = 74.0F - 6.0F * static_cast<float>(i);
        const Point o = Point{0, t} + way(angle) * (0.17F - 0.012F * static_cast<float>(i));
        pair(l, {o.x, o.y, angle - 3.0F, 0.62F, 0.034F, 0.30F, 0.02F, 0, 0, 0, 0, 0, true, false});
        if (i % 2 == 0) pair(l, {0.035F, t + 0.05F, 64.0F, 0.085F, 0.014F, 0.5F, 0.5F, 0, 0, 0, 0, 0, true, false});
    }
    return l;
}
std::vector<Lobe> leaflets() {
    std::vector<Lobe> l{{0, 0.42F, 0, 0.62F, 0.185F, 0.7F, 1.1F, 7, 0.14F, 0, 6, 45.0F}, {0, 0, 0, 0.46F, 0.010F, 0.05F, 0.05F, 0, 0, 0, 0, 0}};
    pair(l, {0.0F, 0.12F, 62.0F, 0.56F, 0.165F, 0.7F, 1.1F, 6, 0.14F, 0.03F, 5, 45.0F});
    return l;
}

const std::vector<Shape>& shapes() {
    static const std::vector<Shape> all{
        {"elephant-ear", 0.46F, 0.82F, 0.35F, 1.0F, 0.75F, {0.050F, 0.155F, 0.022F}, {1, 0.05F, 0, 0, 1}, 1.5F, heart(),
         {{0,1,1},{.03F,.965F,0},{.10F,.925F,0},{.22F,.82F,0},{.34F,.66F,0},{.43F,.48F,0},{.495F,.28F,0},{.52F,.08F,0},{.505F,-.12F,0},{.45F,-.32F,0},{.36F,-.46F,0},{.24F,-.54F,0},{.14F,-.52F,0},{.075F,-.44F,0},{.035F,-.36F,0},{0,-.335F,1}}},
        {"monstera", 0.42F, 0.86F, 0.25F, 0.8F, 0.25F, {0.022F, 0.085F, 0.026F}, {1, 0, 0, 0, 1}, 1.2F, monstera(),
         {{0,1,1},{.04F,.955F,0},{.14F,.90F,0},{.28F,.77F,0},{.40F,.58F,0},{.47F,.36F,0},{.485F,.14F,0},{.45F,-.06F,0},{.36F,-.20F,0},{.24F,-.25F,0},{.12F,-.21F,0},{.04F,-.10F,0},{0,0,1}}},
        {"red-maple", 0.11F, 0.42F, 1.0F, 0.7F, 0.30F, {0.075F, 0.165F, 0.028F}, {0.35F, 0.7F, 1.5F, 0.55F, 0.6F}, 0.8F, palmate(43, 0.76F, 98, 0.30F, 0.185F, 36, 0.26F, 9, 0.13F, 1.0F)},
        {"sugar-maple", 0.13F, 0.40F, 0.9F, 0.7F, 0.30F, {0.070F, 0.160F, 0.030F}, {0.8F, 1.4F, 0.8F, 0.15F, 0.7F}, 0.8F, veins_of({{{0,.99F},3},{{.58F,.655F},3},{{.49F,.08F},2}}, {{{0,.56F},{.165F,.785F}},{{.245F,.29F},{.33F,.69F}},{{.30F,.35F},{.55F,.40F}},{{.10F,.02F},{.195F,-.09F}}}),
         {{0,1,1},{.045F,.88F,0},{.055F,.80F,0},{.17F,.79F,1},{.115F,.70F,0},{.10F,.62F,0},{.105F,.52F,0},{.13F,.47F,0},{.20F,.50F,0},{.30F,.58F,0},{.33F,.70F,1},{.385F,.62F,0},{.58F,.66F,1},{.50F,.54F,0},{.47F,.47F,0},{.56F,.40F,1},{.42F,.34F,0},{.32F,.27F,0},{.26F,.21F,0},{.32F,.17F,0},{.40F,.15F,0},{.50F,.08F,1},{.38F,.02F,0},{.27F,-.03F,0},{.20F,-.10F,1},{.11F,-.07F,0},{.04F,-.05F,0},{0,0,1}}},
        {"silver-maple", 0.13F, 0.35F, 0.9F, 0.8F, 0.25F, {0.080F, 0.170F, 0.050F}, {1.4F, 0.5F, 0.2F, 0, 0.8F}, 0.9F, veins_of({{{0,.99F},3},{{.575F,.735F},3},{{.51F,.10F},2}}, {{{0,.62F},{.098F,.855F}},{{0,.46F},{.165F,.715F}},{{.21F,.28F},{.25F,.65F}},{{.30F,.39F},{.36F,.68F}},{{.32F,.41F},{.61F,.56F}},{{.24F,.31F},{.51F,.42F}},{{.22F,.045F},{.415F,.205F}},{{.20F,.04F},{.41F,-.03F}}}),
         {{0,1,1},{.03F,.90F,0},{.035F,.84F,0},{.10F,.86F,1},{.055F,.76F,0},{.06F,.70F,0},{.17F,.72F,1},{.09F,.60F,0},{.055F,.48F,0},{.05F,.38F,0},{.09F,.34F,0},{.18F,.42F,0},{.25F,.51F,0},{.25F,.66F,1},{.32F,.58F,0},{.36F,.69F,1},{.42F,.62F,0},{.58F,.74F,1},{.50F,.58F,0},{.62F,.56F,1},{.46F,.46F,0},{.52F,.42F,1},{.34F,.32F,0},{.20F,.22F,0},{.17F,.17F,0},{.24F,.14F,0},{.33F,.15F,0},{.42F,.21F,1},{.42F,.13F,0},{.52F,.10F,1},{.38F,.04F,0},{.42F,-.03F,1},{.28F,-.01F,0},{.16F,-.04F,0},{.06F,-.03F,0},{0,0,1}}},
        {"norway-maple", 0.15F, 0.55F, 0.8F, 0.6F, 0.25F, {0.050F, 0.135F, 0.022F}, {1.8F, 0.4F, 0.05F, 0, 0.8F}, 0.9F, veins_of({{{0,.99F},3},{{.65F,.735F},3},{{.69F,.20F},2}}, {{{0,.56F},{.195F,.82F}},{{.265F,.31F},{.36F,.74F}},{{.32F,.36F},{.69F,.47F}},{{.20F,.06F},{.49F,-.05F}}}),
         {{0,1,1},{.03F,.90F,0},{.06F,.82F,0},{.20F,.83F,1},{.13F,.70F,0},{.14F,.58F,0},{.17F,.50F,0},{.25F,.53F,0},{.34F,.60F,0},{.36F,.75F,1},{.42F,.66F,0},{.66F,.74F,1},{.56F,.58F,0},{.55F,.50F,0},{.70F,.47F,1},{.52F,.36F,0},{.40F,.28F,0},{.45F,.24F,0},{.55F,.24F,0},{.70F,.20F,1},{.55F,.10F,0},{.50F,.04F,0},{.50F,-.06F,1},{.35F,-.05F,0},{.22F,-.07F,0},{.16F,-.14F,1},{.06F,-.05F,0},{0,0,1}}},
        {"striped-maple", 0.16F, 0.30F, 0.9F, 0.7F, 0.25F, {0.095F, 0.200F, 0.035F}, {2, 0.1F, 0, 0, 0.7F}, 0.6F, palmate(30, 0.76F, 95, 0, 0.27F, 0, 0, 22, 0.07F, 0.95F)},
        {"mountain-maple", 0.10F, 0.25F, 1.1F, 1.2F, 0.25F, {0.085F, 0.185F, 0.030F}, {0.8F, 1, 0.9F, 0, 0.7F}, 0.7F, palmate(40, 0.72F, 98, 0.32F, 0.205F, 0, 0, 13, 0.17F, 1.0F)},
        {"black-maple", 0.14F, 0.35F, 0.9F, 0.7F, 0.25F, {0.060F, 0.150F, 0.028F}, {1.4F, 0.8F, 0.1F, 0, 0.8F}, 0.8F, palmate(49, 0.80F, 104, 0.36F, 0.225F, 0, 0, 2, 0.13F, 1.2F)},
        {"box-elder", 0.16F, 0.30F, 0.9F, 0.9F, 0.25F, {0.085F, 0.195F, 0.030F}, {1.6F, 0.2F, 0, 0, 0.9F}, 0.3F, leaflets()},
        {"white-oak", 0.15F, 0.40F, 1.0F, 0.8F, 0.30F, {0.060F, 0.140F, 0.030F}, {0.2F, 0.4F, 0.9F, 0.4F, 1.6F}, 0.15F, pinnate(0.15F, 5, 0.42F, 0.070F, 58, 0.42F, 0)},
        {"red-oak", 0.17F, 0.50F, 1.0F, 0.7F, 0.30F, {0.045F, 0.125F, 0.025F}, {0.2F, 0.6F, 1.1F, 0.1F, 1.6F}, 0.25F, veins_of({{{0,.99F},2}}, {{{0,.62F},{.205F,.88F}},{{0,.66F},{.31F,.835F}},{{0,.36F},{.335F,.74F}},{{0,.40F},{.46F,.66F}},{{.10F,.46F},{.42F,.50F}},{{0,.14F},{.345F,.47F}},{{0,.18F},{.45F,.40F}},{{0,.05F},{.33F,.225F}}}),
         {{0,1,1},{.03F,.93F,0},{.11F,.95F,1},{.08F,.87F,0},{.07F,.80F,0},{.14F,.80F,0},{.21F,.89F,1},{.23F,.81F,0},{.32F,.84F,1},{.26F,.74F,0},{.16F,.66F,0},{.11F,.60F,0},{.18F,.58F,0},{.28F,.64F,0},{.34F,.75F,1},{.35F,.64F,0},{.47F,.66F,1},{.38F,.56F,0},{.43F,.50F,1},{.28F,.47F,0},{.15F,.41F,0},{.11F,.36F,0},{.18F,.35F,0},{.28F,.39F,0},{.35F,.48F,1},{.36F,.39F,0},{.46F,.40F,1},{.36F,.30F,0},{.26F,.25F,0},{.14F,.21F,0},{.18F,.18F,0},{.27F,.19F,0},{.34F,.23F,1},{.31F,.15F,0},{.18F,.10F,0},{.08F,.05F,0},{.012F,.01F,0},{0,0,1}}},
        {"beech", 0.08F, 0.50F, 0.9F, 1.2F, 0.25F, {0.050F, 0.140F, 0.022F}, {1, 0.9F, 0.05F, 0, 1.5F}, 0.15F, blade(0.29F, 0.65F, 0.85F, 9, 0.05F, 8, 45.0F)},
        {"birch", 0.06F, 0.40F, 1.0F, 0.9F, 0.20F, {0.065F, 0.160F, 0.025F}, {2, 0.2F, 0, 0, 0.7F}, 0.35F, blade(0.37F, 0.45F, 1.25F, 12, 0.16F, 7, 46.0F)},
        {"elm", 0.09F, 0.15F, 1.1F, 1.3F, 0.20F, {0.050F, 0.130F, 0.024F}, {1.8F, 0.1F, 0, 0, 0.9F}, 0.10F, blade(0.29F, 0.5F, 1.1F, 18, 0.13F, 13, 50.0F)},
        {"rose", 0.05F, 0.55F, 1.1F, 1.0F, 0.15F, {0.030F, 0.105F, 0.022F}, {1, 0.5F, 0.4F, 0, 0.8F}, 0.15F, blade(0.31F, 0.55F, 0.9F, 14, 0.10F, 7, 48.0F)},
        {"willow", 0.035F, 0.60F, 0.8F, 0.6F, 0.35F, {0.110F, 0.200F, 0.030F}, {1.6F, 0.3F, 0.3F, 0, 0.8F}, 0.12F, blade(0.31F, 0.75F, 0.62F, 0, 0, 5, 42.0F)}};
    return all;
}

// Side of the outline: positive inside. Not a distance, but its sign and zero are exact.
float side_of(const std::vector<Lobe>& lobes, Point p, float toothPhase) {
    float in = std::all_of(lobes.begin(), lobes.end(), [](const Lobe& l) { return l.cut; }) ? 1.0F : -1.0F, cut = -1.0F;
    for (const Lobe& l : lobes) {
        const Point a = way(l.angle), d = p - Point{l.x, l.y};
        const float t = dot2(d, a) / l.length; float s = d.x * a.y - d.y * a.x;
        if (t <= 0.0F || t >= 1.0F) continue;
        s -= l.bend * t * t;
        const float peak = l.base / (l.base + l.tip);
        float w = l.width * std::pow(t / peak, l.base) * std::pow((1.0F - t) / (1.0F - peak), l.tip);
        if (l.teeth > 0.0F) {
            // Teeth lean towards the tip: they rise slowly and fall at once
            const float at = t * l.teeth + toothPhase + (s > 0.0F ? 0.37F : 0.0F), f = at - std::floor(at);
            const float fine = at * 3.0F - std::floor(at * 3.0F);
            w *= 1.0F - l.depth * (1.0F - f) * (0.6F + 0.8F * hash2(static_cast<int>(std::floor(at)), s > 0.0F ? 1 : 0, 91U)) - 0.25F * l.depth * (1.0F - fine);
        }
        float& to = l.cut ? cut : in;
        to = std::max(to, w - std::abs(s));
    }
    return std::min(in, -cut);
}

// The drawn half and its mirror image as one closed line; each side wanders a little by itself.
std::vector<Point> outline_of(const Shape& shape, std::uint32_t salt) {
    std::vector<Point> line;
    for (const float side : {1.0F, -1.0F}) {
        const auto& h = shape.half; const auto n = static_cast<int>(h.size());
        std::vector<Point> p;
        for (int i = 0; i < n; ++i) {
            const auto k = static_cast<std::uint32_t>(i) * 2U + (side > 0.0F ? 500U : 900U); const float far = i == 0 || i + 1 == n ? 0.0F : 0.030F;
            p.push_back({side * (h[static_cast<std::size_t>(i)][0] + far * (chance(salt + k) - 0.5F)), h[static_cast<std::size_t>(i)][1] + far * (chance(salt + k + 1U) - 0.5F)});
        }
        std::vector<Point> half;
        for (int i = 0; i + 1 < n; ++i) {
            const auto at = [&](int j) { return p[static_cast<std::size_t>(j)]; };
            const Point a = at(i), b = at(i + 1), before = h[static_cast<std::size_t>(i)][2] > 0.5F || i == 0 ? a : at(i - 1), after = h[static_cast<std::size_t>(i + 1)][2] > 0.5F || i + 2 >= n ? b : at(i + 2);
            for (int k = 0; k < 14; ++k) {
                const float t = static_cast<float>(k) / 14.0F, t2 = t * t, t3 = t2 * t; const Point ma = (b - before) * 0.5F, mb = (after - a) * 0.5F;
                half.push_back(a * (2.0F * t3 - 3.0F * t2 + 1.0F) + ma * (t3 - 2.0F * t2 + t) + b * (3.0F * t2 - 2.0F * t3) + mb * (t3 - t2));
            }
        }
        half.push_back(p.back());
        if (side < 0.0F) std::reverse(half.begin(), half.end());
        line.insert(line.end(), half.begin(), half.end());
    }
    return line;
}
// The stretches of a row that lie inside the line
void crossings(const std::vector<Point>& line, float y, std::vector<float>& at) {
    at.clear();
    for (std::size_t i = 0, j = line.size() - 1U; i < line.size(); j = i++) {
        const Point a = line[j], b = line[i];
        if ((a.y > y) != (b.y > y)) at.push_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x));
    }
    std::sort(at.begin(), at.end());
}

struct Segment { Point a, b; float wa{}, wb{}; int order{}; };

// Exact distances to the nearest set texel (Felzenszwalb and Huttenlocher), in texels.
void distances(std::vector<float>& f, int n) {
    std::vector<float> d(static_cast<std::size_t>(n)), z(static_cast<std::size_t>(n) + 1U), line(static_cast<std::size_t>(n)); std::vector<int> v(static_cast<std::size_t>(n));
    const auto pass = [&](std::size_t from, std::size_t step) {
        for (int i = 0; i < n; ++i) line[static_cast<std::size_t>(i)] = f[from + static_cast<std::size_t>(i) * step];
        int k = 0; v[0] = 0; z[0] = -1.0e20F; z[1] = 1.0e20F;
        const auto L = [&](int i) { return line[static_cast<std::size_t>(i)] + static_cast<float>(i) * static_cast<float>(i); };
        for (int q = 1; q < n; ++q) {
            float s = (L(q) - L(v[static_cast<std::size_t>(k)])) / static_cast<float>(2 * (q - v[static_cast<std::size_t>(k)]));
            while (s <= z[static_cast<std::size_t>(k)]) { --k; s = (L(q) - L(v[static_cast<std::size_t>(k)])) / static_cast<float>(2 * (q - v[static_cast<std::size_t>(k)])); }
            ++k; v[static_cast<std::size_t>(k)] = q; z[static_cast<std::size_t>(k)] = s; z[static_cast<std::size_t>(k) + 1U] = 1.0e20F;
        }
        k = 0;
        for (int q = 0; q < n; ++q) {
            while (z[static_cast<std::size_t>(k) + 1U] < static_cast<float>(q)) ++k;
            const float off = static_cast<float>(q - v[static_cast<std::size_t>(k)]);
            d[static_cast<std::size_t>(q)] = off * off + line[static_cast<std::size_t>(v[static_cast<std::size_t>(k)])];
        }
        for (int i = 0; i < n; ++i) f[from + static_cast<std::size_t>(i) * step] = d[static_cast<std::size_t>(i)];
    };
    for (int x = 0; x < n; ++x) pass(static_cast<std::size_t>(x), static_cast<std::size_t>(n));
    for (int y = 0; y < n; ++y) pass(static_cast<std::size_t>(y) * static_cast<std::size_t>(n), 1U);
}

// Cells between the finest veins: distance to the border of the cell that p lies in, 0 on the vein.
float cell_border(Point p, std::uint32_t salt) {
    const int cx = static_cast<int>(std::floor(p.x)), cy = static_cast<int>(std::floor(p.y));
    float first = 9.0F, second = 9.0F;
    for (int y = cy - 1; y <= cy + 1; ++y) for (int x = cx - 1; x <= cx + 1; ++x) {
        const Point c{static_cast<float>(x) + 0.15F + 0.7F * hash2(x, y, salt), static_cast<float>(y) + 0.15F + 0.7F * hash2(x, y, salt + 7U)};
        const float d = length2(p - c);
        if (d < first) { second = first; first = d; } else second = std::min(second, d);
    }
    return second - first;
}

struct Texel { Float3 color{}, scatter{}; float light{}, height{}, roughness{}, occlusion{1.0F}, edge{}, alpha{}; };

} // namespace
static void build_blades(const Shape& shape, const LeafDials& dials, std::uint32_t seed, std::uint32_t size, LeafBlades& out);

std::vector<std::string> leaf_blades() { std::vector<std::string> names; for (const Shape& s : shapes()) names.emplace_back(s.name); return names; }

bool make_leaf_blades(const std::string& name, const LeafDials& dials, std::uint32_t seed, std::uint32_t size, LeafBlades& out, std::string* error) {
    const auto found = std::find_if(shapes().begin(), shapes().end(), [&](const Shape& s) { return name == s.name; });
    if (found == shapes().end()) {
        std::string known; for (const Shape& s : shapes()) known += std::string(known.empty() ? "" : ", ") + s.name;
        set_error(error, "no leaf is called '" + name + "'; there are " + known); return false;
    }
    build_blades(*found, dials, seed, size, out); return true;
}

void make_leaf_blades(const BladeForm& form, const LeafDials& dials, std::uint32_t seed, std::uint32_t size, LeafBlades& out) {
    Shape s{"", 0.1F, 0.4F, form.net, form.relief, form.mottle, form.color, {1, 0.3F, 0, 0, 1}, 0.2F, {}, {}, {}, 1.0F};
    if (form.like == "hand") s.lobes = form.fingers < 4 ? palmate(48, 0.80F, 98, 0, 0.27F, 0, 0, 7, 0.15F, 0.72F) : palmate(50, 0.82F, 104, 0.56F, 0.26F, 0, 0, 8, 0.16F, 0.75F);
    else {
        const float tip = std::lerp(1.05F, 0.42F, form.round), foot = std::lerp(0.95F, 0.35F, form.foot) * form.widest / 0.42F;
        s.lobes = {{0, 0, 0, 1.0F, 0.5F * form.width, foot, tip, form.teeth > 0.0F ? form.toothCount : 0.0F, std::min(1.6F * form.teeth, 0.5F), 0, form.ribs, form.ribAngle}};
        if (form.heart > 0.0F) pair(s.lobes, {0, 0.10F, 132.0F, (0.42F + 0.40F * form.heart) * form.width, 0.24F * form.width, 0.45F, 0.45F, 0, 0, 0, 0, 0, false, false});
    }
    // A thin leaf lets about as much light through as it sends back, and more of the yellow
    const float most = std::max({form.color.x, form.color.y, form.color.z, 1.0e-3F}), grey = std::min({form.color.x, form.color.y, form.color.z}) / most;
    s.through = {std::min(1.0F, 1.22F * std::sqrt(form.color.x)), std::min(1.0F, 1.18F * std::sqrt(form.color.y)), std::min(1.0F, std::lerp(0.16F, 0.85F, grey) * std::sqrt(form.color.z))};
    build_blades(s, dials, seed, size, out);
}

static void build_blades(const Shape& shape, const LeafDials& dials, std::uint32_t seed, std::uint32_t size, LeafBlades& out) {
    out = {}; out.meters = shape.meters; out.wax = shape.wax; out.petiole = shape.petiole; out.autumn = shape.autumn; out.color = shape.color;
    const int tile = static_cast<int>(size) / kBladeTiles, fine = tile * 2;
    const auto width = static_cast<std::size_t>(size);
    std::vector<Texel> texels(width * width);
    const auto make = [&](int variant) {
        const std::uint32_t salt = mix_bits(seed * 977U + static_cast<std::uint32_t>(variant) * 131U + 5U);
        std::uint32_t rolls = 0U;
        const auto roll = [&] { return chance(salt + 7919U * ++rolls); };
        std::vector<Lobe> lobes = shape.lobes;
        for (Lobe& l : lobes) { const float loose = shape.half.empty() || l.cut ? 1.0F : 0.25F; l.angle += loose * (roll() - 0.5F) * (l.angle == 0.0F ? 3.0F : 9.0F); l.length *= 1.0F + loose * (0.12F * roll() - 0.06F); l.width *= l.cut ? 0.6F + 0.8F * roll() : 0.94F + 0.12F * roll(); l.bend += (roll() - 0.5F) * 0.05F; }
        const float phase = roll();
        const auto warp = [&](Point p) { return Point{p.x + 0.030F * (noise2(p * 3.0F, salt) - 0.5F) + 0.010F * (noise2(p * 9.0F, salt + 3U) - 0.5F), p.y + 0.030F * (noise2(p * 3.0F, salt + 1U) - 0.5F) + 0.010F * (noise2(p * 9.0F, salt + 4U) - 0.5F)}; };
        // Drawn outlines are filled row by row; a coarse copy answers questions about single points
        const bool drawn = !shape.half.empty(); constexpr int kCoarse = 512; constexpr float kReach = 2.6F;
        std::vector<Point> line; std::vector<std::uint8_t> coarse; std::vector<Lobe> cuts;
        for (const Lobe& l : lobes) if (l.cut) cuts.push_back(l);
        const auto uncut = [&](Point p) { return cuts.empty() || -side_of(cuts, warp(p), phase) < 0.0F; };
        if (drawn) {
            line = outline_of(shape, salt); for (Point& p : line) p = warp(p);
            coarse.assign(static_cast<std::size_t>(kCoarse) * kCoarse, 0U); std::vector<float> at;
            for (int y = 0; y < kCoarse; ++y) {
                const float py = (static_cast<float>(y) + 0.5F) / kCoarse * kReach - 1.0F; crossings(line, py, at);
                for (std::size_t k = 0; k + 1U < at.size(); k += 2U) for (int x = std::max(0, static_cast<int>((at[k] + 1.3F) / kReach * kCoarse)); x < std::min(kCoarse, static_cast<int>((at[k + 1U] + 1.3F) / kReach * kCoarse) + 1); ++x)
                    coarse[static_cast<std::size_t>(y * kCoarse + x)] = uncut({(static_cast<float>(x) + 0.5F) / kCoarse * kReach - 1.3F, py});
            }
        }
        const auto side = [&](Point p) {
            if (!drawn) return side_of(lobes, warp(p), phase);
            const int x = static_cast<int>((p.x + 1.3F) / kReach * kCoarse), y = static_cast<int>((p.y + 1.0F) / kReach * kCoarse);
            return x >= 0 && y >= 0 && x < kCoarse && y < kCoarse && coarse[static_cast<std::size_t>(y * kCoarse + x)] != 0U ? 1.0F : -1.0F;
        };
        // Fit the leaf into its tile
        Point low{9, 9}, high{-9, -9};
        for (int y = 0; y < 160; ++y) for (int x = 0; x < 160; ++x) {
            const Point p{static_cast<float>(x) / 80.0F - 1.0F, static_cast<float>(y) / 80.0F - 0.75F};
            if (side(p) > 0.0F) { low = {std::min(low.x, p.x), std::min(low.y, p.y)}; high = {std::max(high.x, p.x), std::max(high.y, p.y)}; }
        }
        const float span = std::max(high.x - low.x, high.y - low.y) * 1.06F;
        const Point corner{(low.x + high.x - span) * 0.5F, (low.y + high.y - span) * 0.5F};
        LeafBlades::Tile& t = out.tiles[static_cast<std::size_t>(variant)];
        t.span = span; t.baseX = -corner.x / span; t.baseY = -corner.y / span;

        // Outline
        const auto n = static_cast<std::size_t>(fine);
        std::vector<float> inside(n * n), outside(n * n);
        std::vector<float> row;
        for (int y = 0; y < fine; ++y) for (int x = 0; x < fine; ++x) {
            const Point p = corner + Point{(static_cast<float>(x) + 0.5F) / static_cast<float>(fine), 1.0F - (static_cast<float>(y) + 0.5F) / static_cast<float>(fine)} * span;
            if (x == 0 && drawn) crossings(line, p.y, row);
            const bool in = drawn ? (std::upper_bound(row.begin(), row.end(), p.x) - row.begin()) % 2 == 1 && uncut(p) : side(p) > 0.0F;
            const std::size_t i = static_cast<std::size_t>(y) * n + static_cast<std::size_t>(x);
            inside[i] = in ? 1.0e12F : 0.0F; outside[i] = in ? 0.0F : 1.0e12F;
        }
        distances(inside, fine); distances(outside, fine);

        // Veins: a main one along every lobe, side veins that bend towards the tip and stop short of the edge
        std::vector<Segment> veins;
        const auto walk = [&](Point p, float angle, float turn, float reach, float w, int order, float margin) {
            const float step = 0.012F; float gone = 0.0F;
            while (gone < reach) {
                const Point q = p + way(angle) * step;
                if (side(q + way(angle) * margin) <= 0.0F) break;
                const float a = w * (1.0F - 0.75F * gone / reach), b = w * (1.0F - 0.75F * (gone + step) / reach);
                veins.push_back({p, q, a, b, order}); p = q; gone += step; angle += turn * step;
            }
        };
        for (const Lobe& l : lobes) {
            if (l.cut || !l.vein) continue;
            const Point o{l.x, l.y}, a = way(l.angle), across{a.y, -a.x};
            const bool main = l.length > 0.3F || l.ribs > 0;
            const float w = 0.0075F * std::sqrt(l.length) * (main ? 1.0F : 0.55F);
            Point before = o;
            for (int i = 1; i <= 40; ++i) {
                const float s = static_cast<float>(i) / 40.0F * 0.985F;
                const Point q = o + a * (l.length * s) + across * (l.bend * s * s);
                if (side(q) <= 0.0F && i > 3) break;
                veins.push_back({before, q, w * (1.0F - 0.85F * (s - 0.025F)), w * (1.0F - 0.85F * s), main ? 0 : 1}); before = q;
            }
            for (int r = 0; r < l.ribs; ++r) for (const float s : {-1.0F, 1.0F}) {
                const float at = 0.10F + 0.76F * (static_cast<float>(r) + 0.35F + (s > 0.0F ? 0.22F : 0.0F) + 0.18F * roll()) / static_cast<float>(l.ribs);
                walk(o + a * (l.length * at) + across * (l.bend * at * at), l.angle + s * l.ribAngle * (1.08F - 0.25F * at), -s * 34.0F, l.width * 2.4F, 0.0040F * std::sqrt(l.length), 1, 0.012F);
            }
        }
        // Thickness of each kind of vein and distance to the nearest one
        const auto tn = static_cast<std::size_t>(tile);
        std::vector<float> rib(tn * tn), sideRib(tn * tn), far(tn * tn, 0.14F);
        const float texel = span / static_cast<float>(tile);
        for (const Segment& s : veins) {
            const float reach = 0.14F;
            const auto px = [&](float v) { return (v - corner.x) / texel; }; const auto py = [&](float v) { return static_cast<float>(tile) - (v - corner.y) / texel; };
            const int x0 = std::max(0, static_cast<int>(px(std::min(s.a.x, s.b.x) - reach))), x1 = std::min(tile - 1, static_cast<int>(px(std::max(s.a.x, s.b.x) + reach)));
            const int y0 = std::max(0, static_cast<int>(py(std::max(s.a.y, s.b.y) + reach))), y1 = std::min(tile - 1, static_cast<int>(py(std::min(s.a.y, s.b.y) - reach)));
            const Point d = s.b - s.a; const float l2 = std::max(dot2(d, d), 1.0e-9F);
            for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                const Point p{corner.x + (static_cast<float>(x) + 0.5F) * texel, corner.y + (static_cast<float>(tile - y) - 0.5F) * texel};
                const float k = std::clamp(dot2(p - s.a, d) / l2, 0.0F, 1.0F), gap = length2(p - s.a - d * k), w = std::max(std::lerp(s.wa, s.wb, k), 0.0012F);
                const std::size_t i = static_cast<std::size_t>(y) * tn + static_cast<std::size_t>(x);
                far[i] = std::min(far[i], std::max(gap - w * 0.5F, 0.0F));
                if (gap < 2.5F * w) { float& to = s.order == 0 ? rib[i] : sideRib[i]; to = std::max(to, 1.0F - smooth(0.45F * w, 1.25F * w, gap)); }
            }
        }
        // Where galls sit: apart from each other, near veins, away from the edge
        if (variant < dials.galledTiles) {
            for (int tries = 0; tries < 4000 && static_cast<int>(t.galls.size()) < dials.galls; ++tries) {
                Point q{roll(), roll()};
                if (!t.galls.empty() && roll() < dials.gallClusters) { const auto& g = t.galls[static_cast<std::size_t>(roll() * static_cast<float>(t.galls.size()) * 0.999F)]; const float a = 6.2832F * roll(), r = dials.gallSpacing * (1.0F + 0.5F * roll()); q = {g[0] + r * std::cos(a), g[1] + r * std::sin(a)}; }
                if (q.x < 0.02F || q.y < 0.02F || q.x > 0.98F || q.y > 0.98F) continue;
                const std::size_t i = static_cast<std::size_t>((1.0F - q.y) * static_cast<float>(fine)) * n + static_cast<std::size_t>(q.x * static_cast<float>(fine));
                if (std::sqrt(inside[i]) / static_cast<float>(fine) < 0.012F) continue;
                bool apart = true; for (const auto& g : t.galls) apart = apart && length2(q - Point{g[0], g[1]}) >= dials.gallSpacing;
                if (apart) t.galls.push_back({q.x, q.y, 0.65F + 0.7F * roll(), roll()});
            }
        }

        std::vector<std::array<float, 4>> specks; float burn = 0.0F;
        if (dials.spots > 0.0F) { burn = roll(); const int many = static_cast<int>(dials.spots * 14.0F * roll() * roll()); for (int i = 0; i < many; ++i) for (int tries = 0; tries < 20; ++tries) { const Point q = corner + Point{roll(), roll()} * span; if (side(q) > 0.0F) { specks.push_back({q.x, q.y, 0.006F + 0.020F * std::pow(roll(), 3.0F), roll()}); break; } } }
        const float net = std::max(dials.net, 0.05F);
        const Float3 fresh = shape.color;
        for (int y = 0; y < tile; ++y) for (int x = 0; x < tile; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * tn + static_cast<std::size_t>(x), f = static_cast<std::size_t>(y * 2) * n + static_cast<std::size_t>(x * 2);
            const float in = 0.125F * (std::sqrt(inside[f]) + std::sqrt(inside[f + 1U]) + std::sqrt(inside[f + n]) + std::sqrt(inside[f + n + 1U]));
            const float off = 0.125F * (std::sqrt(outside[f]) + std::sqrt(outside[f + 1U]) + std::sqrt(outside[f + n]) + std::sqrt(outside[f + n + 1U]));
            const Point p{corner.x + (static_cast<float>(x) + 0.5F) * texel, corner.y + (static_cast<float>(tile - y) - 0.5F) * texel};
            Texel& to = texels[(static_cast<std::size_t>(variant / kBladeTiles * tile + y)) * width + static_cast<std::size_t>(variant % kBladeTiles * tile + x)];
            to.alpha = std::clamp(0.5F + in - off, 0.0F, 1.0F); to.edge = std::clamp(in / (0.25F * static_cast<float>(tile)), 0.0F, 1.0F);
            // The net bends a little with the lamina
            const Point bent = p + Point{noise2(p * 11.0F, salt + 21U), noise2(p * 11.0F, salt + 22U)} * 0.05F;
            const float coarse = 1.0F - smooth(0.02F, 0.16F, cell_border(bent * (30.0F * net), salt + 31U)), finest = 1.0F - smooth(0.02F, 0.24F, cell_border(bent * (92.0F * net), salt + 41U));
            const float v0 = rib[at], v1 = sideRib[at] * (1.0F - v0), lamina = 1.0F - std::max(v0, v1);
            const float v2 = coarse * lamina * dials.veins * shape.net, v3 = finest * lamina * dials.veins * shape.net;
            // Between two side veins the lamina bulges; the ribs lie in channels
            const float bulge = 1.0F - std::exp(-far[at] / 0.028F);
            const float ridge = 0.55F * v0 + 0.30F * v1;
            to.height = shape.relief * dials.relief * (0.0075F * bulge + 0.0050F * ridge * (0.6F + 0.4F * dials.veins) - 0.00085F * v2 - 0.00032F * v3 + 0.0040F * (clouds(p * 5.0F, salt + 51U) - 0.5F));
            const float patch = shape.mottle * dials.mottle * smooth(0.48F, 0.78F, clouds(p * 3.2F, salt + 61U)) * bulge, tone = 0.86F + 0.28F * clouds(p * 7.0F, salt + 71U);
            Float3 c = fresh * tone;
            c = c * (1.0F - patch) + Float3{fresh.x * 3.0F, fresh.y * 1.75F, fresh.z * 0.9F} * patch;
            const Float3 pale{0.10F + fresh.x * 1.8F, 0.17F + fresh.y * 1.25F, 0.035F + fresh.z * 1.6F};
            c = c * (1.0F + 0.16F * v2 + 0.07F * v3);
            const float light = std::max({v0 * 0.85F, v1 * 0.55F * std::min(dials.veins, 1.5F), 0.35F * (1.0F - smooth(0.0F, 0.022F, to.edge))});
            c = c * (1.0F - light) + pale * light;
            to.scatter = Float3{shape.through.x + 0.30F * patch, shape.through.y + 0.18F * patch, shape.through.z} * (0.88F + 0.24F * clouds(p * 7.0F, salt + 71U));
            to.light = (1.0F - 0.80F * v0) * (1.0F - 0.68F * v1) * (1.0F - 0.38F * std::min(v2, 1.0F)) * (1.0F - 0.20F * std::min(v3, 1.0F)) * (0.72F + 0.28F * bulge);
            to.roughness = 0.50F + 0.10F * (noise2(p * 60.0F, salt + 81U) - 0.5F) + 0.08F * v0; to.occlusion = 1.0F - 0.22F * v2 - 0.10F * v3 - 0.25F * (1.0F - bulge) * lamina;
            if (shape.grain > 0.0F) { const float dome = noise2(p * 170.0F, salt + 83U); to.height += 0.00045F * shape.grain * dome; to.roughness += 0.16F * (clouds(p * 9.0F, salt + 85U) - 0.5F) + 0.10F * (dome - 0.5F) - 0.05F * v1; }
            if (dials.down > 0.0F) { // hairs that lie along the leaf dull its skin
                const Point q{p.x * 150.0F + 5.0F * noise2(p * 14.0F, salt + 87U), p.y * 34.0F + 60.0F * std::abs(p.x)}; const float hair = std::min(1.0F, dials.down) * smooth(0.55F, 0.85F, noise2(q, salt + 88U));
                c = c * (1.0F - 0.07F * hair) + Float3{0.42F, 0.50F, 0.34F} * (0.07F * hair); to.height += 0.0007F * hair; to.roughness += 0.12F * std::min(1.0F, dials.down);
            }
            for (const auto& g : specks) {
                const float r = length2(p - Point{g[0], g[1]}) / g[2] * (0.75F + 0.5F * noise2(p * 60.0F, salt + 93U)); if (r > 2.6F) continue;
                const float dead = 1.0F - smooth(0.75F, 1.05F, r), halo = 0.75F * (1.0F - smooth(1.0F, 2.6F, r)); c = c * (1.0F - halo) + Float3{0.36F, 0.34F, 0.05F} * halo; const float core = 1.0F - smooth(0.0F, 0.7F, r);
                c = c * (1.0F - dead) + mix({0.10F, 0.045F, 0.018F}, {0.33F, 0.24F, 0.13F}, core * g[3]) * dead; to.scatter = mix(to.scatter, {0.25F, 0.12F, 0.03F}, dead); to.light *= 1.0F - 0.55F * dead; to.roughness += 0.18F * dead; to.height -= 0.0010F * dead;
            }
            if (dials.spots > 0.0F) { // the edge dries first, most of all near the tip
                const float dry = std::min(1.0F, 0.8F * dials.spots) * (1.0F - smooth(0.0F, 0.045F + 0.05F * burn, to.edge + 0.10F * (noise2(p * 13.0F, salt + 95U) - 0.35F))) * smooth(0.95F - 0.5F * burn, 1.05F, p.y + 0.35F * noise2(p * 4.0F, salt + 96U));
                c = c * (1.0F - dry) + Float3{0.24F, 0.13F, 0.045F} * dry; to.scatter = mix(to.scatter, {0.36F, 0.17F, 0.04F}, dry); to.roughness += 0.15F * dry;
            }
            // Around a gall the leaf turns yellow, then red against it
            for (const auto& g : t.galls) {
                const float r = length2(Point{(static_cast<float>(x) + 0.5F) / static_cast<float>(tile) - g[0], 1.0F - (static_cast<float>(y) + 0.5F) / static_cast<float>(tile) - g[1]}) / std::max(dials.gallRadius * g[2], 1.0e-4F);
                if (r > 5.0F) continue;
                const float halo = (1.0F - smooth(1.2F, 3.6F + 1.4F * noise2(p * 40.0F, salt + 91U), r)) * 0.85F, blush = 1.0F - smooth(0.9F, 1.7F, r);
                c = c * (1.0F - halo) + Float3{0.42F, 0.40F, 0.05F} * halo; c = c * (1.0F - 0.6F * blush) + Float3{0.45F, 0.09F, 0.07F} * (0.6F * blush);
                to.height += 0.004F * (1.0F - smooth(0.7F, 2.2F, r));
            }
            to.color = c;
        }
        t.cover.assign(64U * 64U, 0U);
        for (int y = 0; y < tile; ++y) for (int x = 0; x < tile; ++x)
            if (texels[(static_cast<std::size_t>(variant / kBladeTiles * tile + y)) * width + static_cast<std::size_t>(variant % kBladeTiles * tile + x)].alpha > 0.1F) t.cover[static_cast<std::size_t>(y * 64 / tile * 64 + x * 64 / tile)] = 1U;
        // The colour of the outside is that of the nearest inside, near enough: the tile's mean
    };
    {
        std::vector<std::jthread> workers;
        for (int v = 1; v < kBladeTiles * kBladeTiles; ++v) workers.emplace_back([&, v] { make(v); });
        make(0);
    }
    PlantMaterial& m = out.material;
    m.leaf = true; m.roughness = 0.5F;
    for (PlantMap* map : {&m.baseColor, &m.normal, &m.mask, &m.scatter}) { map->width = map->height = size; map->texels.resize(width * width * 4U); map->format = map == &m.baseColor || map == &m.scatter ? PlantMapFormat::Rgba8Srgb : PlantMapFormat::Rgba8; }
    Float3 mean{}; float count = 0.0F;
    for (const Texel& t : texels) if (t.alpha > 0.9F) { mean = mean + t.color; count += 1.0F; }
    mean = mean * (1.0F / std::max(count, 1.0F));
    const float relief = static_cast<float>(tile);
    for (std::size_t y = 0; y < width; ++y) for (std::size_t x = 0; x < width; ++x) {
        const std::size_t i = y * width + x; const Texel& t = texels[i];
        const auto h = [&](std::size_t a, std::size_t b) { const Texel& o = texels[std::min(b, width - 1U) * width + std::min(a, width - 1U)]; return o.alpha > 0.0F ? o.height : t.height; };
        const Float3 n = unit3({-(h(x + 1U, y) - h(x > 0U ? x - 1U : 0U, y)) * 0.5F * relief, (h(x, y + 1U) - h(x, y > 0U ? y - 1U : 0U)) * 0.5F * relief, 1.0F});
        const auto put = [&](PlantMap& map, Float3 v, float w, bool srgb) {
            const std::array<float, 4> c{v.x, v.y, v.z, w};
            for (std::size_t k = 0; k < 4U; ++k) map.texels[i * 4U + k] = static_cast<std::uint8_t>(byte_of(srgb && k < 3U ? linear_to_srgb(std::clamp(c[k], 0.0F, 1.0F)) : c[k]));
        };
        put(m.baseColor, t.alpha > 0.0F ? t.color : mean, t.alpha, true); put(m.normal, n * 0.5F + Float3{0.5F, 0.5F, 0.5F}, 1.0F, false);
        put(m.mask, {t.roughness, t.occlusion, t.edge}, std::clamp(0.5F + t.height * 40.0F, 0.0F, 1.0F), false);
        put(m.scatter, t.alpha > 0.0F ? t.scatter : shape.through, t.alpha > 0.0F ? t.light : 1.0F, true);
    }
    for (PlantMap* map : {&m.baseColor, &m.normal, &m.mask, &m.scatter}) add_mips(*map, map == &m.baseColor || map == &m.scatter);
    // What the processor samples: a level of about 512 texels
    std::size_t from = 0U; std::uint32_t w = size;
    while (w > 512U) { from += static_cast<std::size_t>(w) * w * 4U; w /= 2U; }
    const auto level = [&](const PlantMap& map) { return std::vector<std::uint8_t>(map.texels.begin() + static_cast<std::ptrdiff_t>(from), map.texels.begin() + static_cast<std::ptrdiff_t>(from + static_cast<std::size_t>(w) * w * 4U)); };
    m.plain.width = m.plain.height = w; m.plain.color = level(m.baseColor); m.plain.scatter = level(m.scatter);
}

} // namespace dve::vegetation
