#include "dve/render/distance_field.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
void require(bool condition, const std::string& message) { if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); } }
using dve::Float3;
// A box of twelve triangles around the origin
std::array<Float3, 3> box(std::size_t t, Float3 h) {
    const auto side = t / 2U; const std::size_t a = side % 3U, b = (a + 1U) % 3U, c = (a + 2U) % 3U; const float sign = side < 3U ? 1.0F : -1.0F; const float half[3]{h.x, h.y, h.z};
    const auto corner = [&](float u, float v) { float p[3]; p[a] = sign * half[a]; p[b] = u * half[b]; p[c] = v * half[c]; return Float3{p[0], p[1], p[2]}; };
    return t % 2U == 0U ? std::array<Float3, 3>{corner(-1, -1), corner(1, -1), corner(1, 1)} : std::array<Float3, 3>{corner(-1, -1), corner(1, 1), corner(-1, 1)};
}
} // namespace

int main() {
    using namespace dve::render;
    DistanceFieldSettings s; s.size = 64U; s.levels = 3U; s.cellMeters = 0.1F;
    const Float3 half{0.5F, 1.0F, 0.5F};
    std::vector<std::vector<SurfacePoint>> points;
    for (std::uint32_t l = 0; l < s.levels; ++l) points.push_back(strew_surface(12U, [&](std::size_t t) { return box(t, half); }, 0.6F * s.cell(l)));
    float area = 0.0F; for (const auto& p : points[0]) area += p.area;
    require(std::abs(area - 10.0F) < 0.01F, "the points stand for the whole surface: " + std::to_string(area));
    // Tiny triangles share points without losing surface
    const auto tiny = strew_surface(12U, [&](std::size_t t) { return box(t, {0.01F, 0.01F, 0.01F}); }, 0.05F); float small = 0.0F; for (const auto& p : tiny) small += p.area;
    require(tiny.size() < 12U && std::abs(small - 0.0024F) < 0.0005F, "small triangles");

    DistanceFieldItem item; for (std::uint32_t l = 0; l < s.levels; ++l) item.points[l] = &points[l];
    item.toWorld = {1, 0, 0, 2.0F, 0, 1, 0, 1.0F, 0, 0, 1, 0.0F}; item.middle = {2.0F, 1.0F, 0.0F}; item.radius = 1.3F;
    const auto start = std::chrono::steady_clock::now();
    const DistanceField f = build_distance_field(std::span(&item, 1U), s, {0.0F, 1.0F, 0.0F});
    std::cout << "built in " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms\n";
    require(f.levels.size() == 3U && f.distance.size() == 3U * 64U * 64U * 64U, "grids");
    // Distances from the middle of the taken cells: right to about a cell of the grid that answers
    for (float x = -1.0F; x < 1.4F; x += 0.13F) require(std::abs(f.at({x, 1.0F, 0.0F}) - std::min(1.5F - x, 1.6F)) < 0.16F, "distance at " + std::to_string(x) + ": " + std::to_string(f.at({x, 1.0F, 0.0F})));
    require(std::abs(f.at({-6.0F, 1.0F, 0.0F}) - 4.0F) < 0.7F || f.at({-6.0F, 1.0F, 0.0F}) >= 3.9F, "a wider grid answers farther out");
    require(f.at({1000.0F, 0.0F, 0.0F}) > 1.0e9F, "nothing is known far outside");
    // Shadows: behind the box, beside it, and an edge that grows softer with distance and with the size of the light
    const auto seen = [&](float z, float from, float spread) { return f.visibility({from, 1.0F, z}, {1.0F, 0.0F, 0.0F}, 50.0F, spread); };
    require(seen(0.0F, 0.0F, 0.02F) == 0.0F && seen(0.0F, -8.0F, 0.02F) == 0.0F, "dark behind the box");
    require(seen(1.5F, 0.0F, 0.02F) == 1.0F && f.visibility({0.0F, 1.0F, 0.0F}, {-1.0F, 0.0F, 0.0F}, 50.0F, 0.02F) == 1.0F, "light beside it and in front of it");
    const auto soft = [&](float from, float spread) { int n = 0; for (float z = 0.0F; z < 4.0F; z += 0.05F) { const float v = seen(z, from, spread); if (v > 0.05F && v < 0.95F) ++n; } return n; };
    require(soft(-3.0F, 0.2F) > soft(1.0F, 0.2F) && soft(-3.0F, 0.2F) > soft(-3.0F, 0.02F), "edges soften with distance and size");
    require(f.visibility({0.0F, 1.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, 0.5F, 0.02F) == 1.0F, "a lamp nearer than the box is not hidden");
    // The grids stand still while the camera moves a little
    const auto a = place_distance_field(s, {0.0F, 0.0F, 0.0F}), b = place_distance_field(s, {0.05F, 0.0F, 0.0F}), c = place_distance_field(s, {3.0F, 0.0F, 0.0F});
    require(a[0].origin.x == b[0].origin.x && a[0].origin.x != c[0].origin.x, "grids move in steps");
    DistanceFieldSettings wrong; wrong.size = 0U; require(!wrong.validate() && build_distance_field({}, wrong, {}).empty(), "settings are checked");
    const DistanceField none = build_distance_field({}, s, {}); require(none.at({0.0F, 0.0F, 0.0F}) >= 1.5F && none.visibility({}, {0.0F, 1.0F, 0.0F}, 50.0F, 0.02F) == 1.0F, "nothing casts no shadow");
    std::cout << "dve_distance_field_tests PASS\n";
}
