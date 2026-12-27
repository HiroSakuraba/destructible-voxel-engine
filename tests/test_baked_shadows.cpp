#include "dve/render/baked_shadows.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using namespace dve::render; using dve::Float3;
void require(bool condition, const std::string& message) { if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); } }
void quad(ShadowShape& s, Float3 a, Float3 b, Float3 c, Float3 d) { // seen from where a b c d runs counter-clockwise
    const auto n = static_cast<std::uint32_t>(s.corners.size()); s.corners.insert(s.corners.end(), {a, b, c, d}); for (const std::uint32_t i : {0U, 1U, 2U, 0U, 2U, 3U}) s.indices.push_back(n + i);
    if (!s.pictures.empty()) { s.uvs.insert(s.uvs.end(), {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}); s.cut.insert(s.cut.end(), 2U, std::uint8_t{1}); }
}
std::shared_ptr<const ShadowShape> done(ShadowShape s) { require(finish_shadow_shape(s), "a shape is taken"); return std::make_shared<const ShadowShape>(std::move(s)); }
std::shared_ptr<const ShadowShape> ground(float h) { ShadowShape s; quad(s, {-h, 0, h}, {h, 0, h}, {h, 0, -h}, {-h, 0, -h}); return done(std::move(s)); }
std::shared_ptr<const ShadowShape> box(Float3 h) {
    ShadowShape s;
    for (int side = 0; side < 6; ++side) {
        const int a = side % 3, b = (a + 1) % 3, c = (a + 2) % 3; const float sign = side < 3 ? 1.0F : -1.0F; const float half[3]{h.x, h.y, h.z};
        const auto at = [&](float u, float v) { float p[3]; p[a] = sign * half[a]; p[b] = sign * u * half[b]; p[c] = v * half[c]; return Float3{p[0], p[1], p[2]}; };
        quad(s, at(-1, -1), at(1, -1), at(1, 1), at(-1, 1));
    }
    return done(std::move(s));
}
ShadowThing put(std::shared_ptr<const ShadowShape> s, Float3 p) { ShadowThing t; t.shape = std::move(s); t.toWorld = {1, 0, 0, p.x, 0, 1, 0, p.y, 0, 0, 1, p.z}; return t; }
} // namespace

int main() {
    // Rays: distances, insides, holes
    const auto cube = box({0.5F, 0.5F, 0.5F}); const ShadowTriangles one({put(cube, {2.0F, 0.0F, 0.0F})}); ShadowHit hit;
    require(one.first({0, 0.1F, 0.2F}, {1, 0, 0}, 10.0F, hit) && std::abs(hit.distance - 1.5F) < 1.0e-5F && !hit.inside, "the near side of a box");
    require(one.first({2, 0.1F, 0.2F}, {1, 0, 0}, 10.0F, hit) && std::abs(hit.distance - 0.5F) < 1.0e-5F && hit.inside, "from inside of it");
    require(!one.blocked({0, 0.1F, 0.2F}, {1, 0, 0}, 1.4F) && one.blocked({0, 0.1F, 0.2F}, {1, 0, 0}, 1.6F) && !one.blocked({0, 0.1F, 0.2F}, {-1, 0, 0}, 1.0e6F), "how far a ray looks");
    ShadowShape leaf; leaf.thin = true; leaf.pictures.push_back({2U, 1U, {255U, 0U}}); quad(leaf, {-1, 0, 1}, {1, 0, 1}, {1, 0, -1}, {-1, 0, -1}); const auto holed = done(leaf);
    const ShadowTriangles leaves({put(holed, {0, 1, 0})}); require(leaves.blocked({-0.5F, 0, 0}, {0, 1, 0}, 5.0F) && !leaves.blocked({0.5F, 0, 0}, {0, 1, 0}, 5.0F), "light falls through the holes of a leaf");
    ShadowShape wrong; wrong.corners = {{0, 0, 0}}; wrong.indices = {0U, 1U, 2U}; require(!finish_shadow_shape(wrong), "corners that are not there");

    // A box of one metre on the ground, the sun at 45 degrees from the left: its shadow is one metre long
    BakedShadowSettings s; s.cellMeters = 0.05F; BakedShadowLights l; l.sun = true; l.sunDirection = {-1.0F, 1.0F, 0.0F}; l.sunSpread = 0.005F; l.lamp = true; l.lampPlace = {0.0F, 3.0F, 0.0F};
    std::vector<ShadowThing> things{put(ground(4.0F), {}), put(cube, {0.0F, 0.5F, 0.0F})};
    const auto start = std::chrono::steady_clock::now(); const BakedShadows b = bake_shadows(things, l, s);
    std::cout << b.cells << " cells in " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms\n";
    require(!b.empty() && b.cell == 0.05F, "baked"); const Float3 up{0, 1, 0}; bool on = false;
    require(b.at({1.0F, 0.0F, 0.1F}, up, &on)[1] < 0.02F && on, "dark behind the box"); require(b.at({1.7F, 0.0F, 0.1F}, up)[1] > 0.98F && b.at({-1.0F, 0.0F, 0.1F}, up)[1] > 0.98F && b.at({1.0F, 0.0F, 0.7F}, up)[1] > 0.98F, "light around its shadow");
    float edge = 0.0F; for (float x = 1.2F; x < 1.8F; x += 0.005F) if (b.at({x, 0.0F, 0.1F}, up)[1] < 0.5F) edge = x; require(std::abs(edge - 1.5F) < 0.03F, "the shadow ends where it should: " + std::to_string(edge));
    require(b.at({-0.56F, 0.0F, 0.1F}, up)[1] > 0.9F, "no dark rim on the bright side: " + std::to_string(b.at({-0.56F, 0.0F, 0.1F}, up)[1]));
    require(b.at({0.0F, 1.0F, 0.0F}, up)[1] > 0.98F && b.at({0.0F, 1.0F, 0.0F}, up)[2] > 0.98F, "the top of the box is lit");
    // The lamp stands 3 m high: the shadow of the 1 m box reaches 0.75 m from the middle
    require(b.at({0.65F, 0.0F, 0.0F}, up)[2] < 0.05F && b.at({0.9F, 0.0F, 0.0F}, up)[2] > 0.95F, "shadow of the lamp"); require(b.at({1.0F, 0.0F, 0.1F}, up)[3] == 1.0F, "no black light, no shadow of it");
    require(b.at({0.55F, 0.0F, 0.0F}, up)[0] < 0.8F && b.at({3.0F, 0.0F, 3.0F}, up)[0] > 0.97F, "corners are darker than open ground");
    // What moves: neither casts nor is painted, and takes its shade from the air
    require(b.at({1.1F, 0.25F, 0.0F}, {0, 0, 1}, &on)[1] < 0.35F && !on, "shade in the air: " + std::to_string(b.at({1.1F, 0.25F, 0.0F}, {0, 0, 1})[1])); require(b.at({-2.0F, 0.6F, 0.0F}, {0, 0, 1})[1] > 0.95F && b.at({50.0F, 0.6F, 0.0F}, up)[1] == 1.0F, "light in the air and far outside");
    auto moving = things; moving[1].still = false; const BakedShadows m = bake_shadows(moving, l, s); require(m.at({1.0F, 0.0F, 0.1F}, up)[1] > 0.98F, "what moves casts nothing"); require(m.key != b.key, "and the key tells");
    auto turned = things; std::swap(turned[0], turned[1]); require(baked_shadow_key(turned, l, s) == b.key, "the order does not matter"); BakedShadowLights later = l; later.sunDirection.x = -1.01F; require(baked_shadow_key(things, later, s) != b.key, "the sun matters");
    // Every cell is found again: shader and processor use the same table
    require(bake_shadows(things, l, s).table == b.table, "the same scene bakes the same");
    BakedShadowSettings few = s; few.mostCells = 2000U; const BakedShadows coarse = bake_shadows(things, l, few); require(coarse.cell > 0.15F && coarse.cells < 3000U && coarse.at({1.0F, 0.0F, 0.1F}, up)[1] < 0.1F, "too much surface gets larger cells: " + std::to_string(coarse.cell) + ", " + std::to_string(coarse.cells));
    // Kept on disk
    const auto file = std::filesystem::temp_directory_path() / ("dve_baked_" + std::to_string(b.key)) / "scene.dvebake"; std::string error; require(b.save(file, &error), error);
    BakedShadows again; require(again.load(file, b.key) && again.table == b.table && again.airLight == b.airLight && again.cell == b.cell && again.airStep.x == b.airStep.x, "read back"); require(!again.load(file, b.key + 1U) && !again.empty(), "of another scene");
    { std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary); f.seekp(4000); f.put('x'); f.put('y'); } BakedShadows damaged; require(!damaged.load(file, b.key) && damaged.empty(), "damaged files are not used");
    std::filesystem::remove(file); std::filesystem::remove(file.parent_path()); require(!damaged.load(file, b.key), "no file");
    std::atomic<bool> stop{true}; require(bake_shadows(things, l, s, &stop).empty(), "stopped"); require(bake_shadows({}, l, s).empty(), "nothing there"); BakedShadowSettings bad; bad.cellMeters = 0.0F; require(bake_shadows(things, l, bad).empty(), "settings are checked");
    std::cout << "dve_baked_shadows_tests PASS\n";
}
