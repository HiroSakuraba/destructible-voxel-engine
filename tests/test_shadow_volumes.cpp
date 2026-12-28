#include "dve/render/shadow_volumes.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

namespace {
using namespace dve::render; using dve::Float3;
void require(bool condition, const std::string& message) { if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); } }
void quad(ShadowShape& s, Float3 a, Float3 b, Float3 c, Float3 d) {
    const auto n = static_cast<std::uint32_t>(s.corners.size()); s.corners.insert(s.corners.end(), {a, b, c, d}); for (const std::uint32_t i : {0U, 1U, 2U, 0U, 2U, 3U}) s.indices.push_back(n + i);
    if (!s.pictures.empty()) { s.uvs.insert(s.uvs.end(), {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}); s.cut.insert(s.cut.end(), 2U, std::uint8_t{1}); }
}
ShadowShape box(Float3 h) { // corners are not shared between its sides, as in a mesh with hard edges
    ShadowShape s;
    for (int side = 0; side < 6; ++side) {
        const int a = side % 3, b = (a + 1) % 3, c = (a + 2) % 3; const float sign = side < 3 ? 1.0F : -1.0F; const float half[3]{h.x, h.y, h.z};
        const auto at = [&](float u, float v) { float p[3]; p[a] = sign * half[a]; p[b] = sign * u * half[b]; p[c] = v * half[c]; return Float3{p[0], p[1], p[2]}; };
        quad(s, at(-1, -1), at(1, -1), at(1, 1), at(-1, 1));
    }
    require(finish_shadow_shape(s), "a box"); return s;
}
void closed(const ShadowVolumes& v, const std::string& what) { // every edge runs both ways equally often
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> net;
    for (std::size_t i = 0; i < v.indices.size(); i += 3U) for (std::size_t k = 0; k < 3U; ++k) { const auto a = v.indices[i + k], b = v.indices[i + (k + 1U) % 3U]; if (a < b) ++net[{a, b}]; else --net[{b, a}]; }
    for (const auto& [edge, n] : net) require(n == 0, what + " is closed");
}
} // namespace

int main() {
    const ShadowShape cube = box({0.5F, 0.5F, 0.5F}); const ShadowEdges edges = find_shadow_edges(cube);
    require(edges.corners.size() == 8U && edges.edges.size() == 18U, "corners are welded: " + std::to_string(edges.corners.size()) + ", " + std::to_string(edges.edges.size()));
    const std::array<float, 12> up{1, 0, 0, 0, 0, 1, 0, 0.5F, 0, 0, 1, 0};
    // The sun at 45 degrees from the left: a shadow one metre long on the ground
    ShadowVolumeLight sun; sun.at = {-1.0F, 1.0F, 0.0F}; sun.floor = -1.0F; ShadowVolumes v; add_shadow_volumes(cube, edges, up, sun, v); closed(v, "the body behind a box");
    require(shadow_volume_count(v, {1.0F, 0.0F, 0.1F}) == 1 && shadow_volume_count(v, {1.45F, 0.0F, 0.1F}) == 1, "dark behind it");
    for (const Float3 p : {Float3{1.55F, 0.0F, 0.1F}, {-0.6F, 0.0F, 0.1F}, {1.0F, 0.0F, 0.55F}, {-0.51F, 0.5F, 0.0F}, {0.0F, 1.01F, 0.0F}, {1.0F, -1.5F, 0.0F}}) require(shadow_volume_count(v, p) == 0, "light at " + std::to_string(p.x) + ", " + std::to_string(p.y) + ", " + std::to_string(p.z));
    // A lamp three metres up: 0.75 m from the middle
    ShadowVolumeLight lamp; lamp.far = false; lamp.at = {0.0F, 3.0F, 0.0F}; lamp.reach = 20.0F; v.clear(); add_shadow_volumes(cube, edges, up, lamp, v); closed(v, "the body behind a lamp's box");
    require(shadow_volume_count(v, {0.7F, 0.001F, 0.05F}) == 1 && shadow_volume_count(v, {0.8F, 0.001F, 0.05F}) == 0, "shadow of a lamp");
    // Mirrored and turned things
    const std::array<float, 12> mirrored{-1, 0, 0, 0, 0, 1, 0, 0.5F, 0, 0, 1, 0}; v.clear(); add_shadow_volumes(cube, edges, mirrored, sun, v); closed(v, "a mirrored box"); require(shadow_volume_count(v, {1.0F, 0.0F, 0.1F}) == 1 && shadow_volume_count(v, {-1.0F, 0.0F, 0.1F}) == 0, "a mirrored box");
    // A leaf casts from both sides; its holes count as a whole
    for (const bool over : {false, true}) {
        ShadowShape leaf; leaf.thin = true; if (over) quad(leaf, {-1, 0, -1}, {1, 0, -1}, {1, 0, 1}, {-1, 0, 1}); else quad(leaf, {-1, 0, 1}, {1, 0, 1}, {1, 0, -1}, {-1, 0, -1}); require(finish_shadow_shape(leaf), "a leaf");
        ShadowVolumeLight noon; noon.at = {0, 1, 0}; noon.floor = -3.0F; v.clear(); add_shadow_volumes(leaf, find_shadow_edges(leaf), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, noon, v); closed(v, "the body behind a leaf");
        require(shadow_volume_count(v, {0.3F, -1.0F, 0.2F}) == 1 && shadow_volume_count(v, {0.3F, 1.0F, 0.2F}) == 0 && shadow_volume_count(v, {0.3F, 0.0F, 0.2F}) == 0 && shadow_volume_count(v, {1.2F, -1.0F, 0.2F}) == 0, "shade under a leaf, none on it");
        require(v.indices.size() == 3U * (4U + 8U), "no side between its two halves");
    }
    ShadowShape holes; holes.thin = true; holes.pictures.push_back({1U, 1U, {0U}}); quad(holes, {-1, 0, 1}, {1, 0, 1}, {1, 0, -1}, {-1, 0, -1}); require(finish_shadow_shape(holes), "holes"); v.clear(); add_shadow_volumes(holes, find_shadow_edges(holes), up, sun, v); require(v.indices.empty(), "nothing but holes casts nothing");
    // A sheet of ground that faces the light casts nothing on itself
    ShadowShape ground; quad(ground, {-9, 0, 9}, {9, 0, 9}, {9, 0, -9}, {-9, 0, -9}); require(finish_shadow_shape(ground), "ground"); v.clear(); add_shadow_volumes(ground, find_shadow_edges(ground), up, sun, v); require(v.indices.empty(), "lit ground");
    // Something that bends keeps its tree and its edges, and casts what it would if both were made anew
    ShadowShape bent = box({0.5F, 0.5F, 0.5F}); require(finish_bending_shape(bent) && bent.layout != 0U, "a box that bends"); ShadowEdges kept = find_shadow_edges(bent); const std::uint64_t before = bent.stamp;
    ShadowShape anew; for (const std::uint32_t i : bent.indices) anew.indices.push_back(i);
    for (Float3& p : bent.corners) { p.x = 1.6F * p.x + 0.4F * p.y; p.y *= 1.3F; } anew.corners = bent.corners;
    require(bend_shadow_shape(bent) && bend_shadow_edges(bent, kept) && finish_shadow_shape(anew), "bending"); const ShadowEdges found = find_shadow_edges(anew);
    require(bent.stamp != before && bent.low.x == anew.low.x && bent.high.y == anew.high.y && kept.edges.size() == found.edges.size() && kept.corners.size() == 8U, "bounds and edges of the new pose");
    ShadowVolumes a, b; add_shadow_volumes(bent, kept, up, sun, a); add_shadow_volumes(anew, found, up, sun, b); closed(a, "the body behind a bent box");
    for (int i = 0; i < 4000; ++i) { const Float3 p{-1.5F + 0.0371F * static_cast<float>(i % 107), -0.2F + 0.0173F * static_cast<float>(i % 83), -0.7F + 0.0291F * static_cast<float>(i % 47)}; require(shadow_volume_count(a, p) == shadow_volume_count(b, p), "a bent box casts what a new one casts"); }
    bent.corners[0].x += 0.1F; require(bend_shadow_shape(bent) && !bend_shadow_edges(bent, kept), "corners that come apart are noticed");
    std::cout << "dve_shadow_volumes_tests PASS\n";
}
