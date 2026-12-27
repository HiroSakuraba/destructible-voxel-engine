#include "dve/render/light_probe_bake.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
void require(bool condition, const std::string& message) { if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); } }
using dve::Float3;
using namespace dve::render;
// A flat piece: middle, two half sides (their cross product is the way it faces), colour
struct Piece { Float3 at, u, v, color; };
struct World {
    std::vector<std::vector<std::vector<SurfacePoint>>> points; std::vector<DistanceFieldItem> items;
    World(const std::vector<Piece>& pieces, const DistanceFieldSettings& s) {
        points.resize(pieces.size());
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const Piece& p = pieces[i]; DistanceFieldItem item; item.middle = p.at; item.radius = std::sqrt(p.u.x * p.u.x + p.u.y * p.u.y + p.u.z * p.u.z + p.v.x * p.v.x + p.v.y * p.v.y + p.v.z * p.v.z);
            const auto corner = [&](float a, float b) { return Float3{p.at.x + a * p.u.x + b * p.v.x, p.at.y + a * p.u.y + b * p.v.y, p.at.z + a * p.u.z + b * p.v.z}; };
            for (std::uint32_t l = 0; l < s.levels; ++l) points[i].push_back(strew_surface(2U, [&](std::size_t t) { return t == 0U ? std::array{corner(-1, -1), corner(1, -1), corner(1, 1)} : std::array{corner(-1, -1), corner(1, 1), corner(-1, 1)}; }, 0.6F * s.cell(l), [&](std::size_t) { return pack_surface_color(p.color); }));
            for (std::uint32_t l = 0; l < s.levels; ++l) item.points[l] = &points[i][l];
            items.push_back(item);
        }
    }
};
} // namespace

int main() {
    DistanceFieldSettings s; s.size = 64U; s.levels = 3U; s.cellMeters = 0.1F; s.surface = true;
    LightProbeSettings probes; probes.spacing = 1.0F; probes.dimensions = {8U, 6U, 8U};
    const auto sky_of = [&](Float3 c) { return std::vector<Float3>(probes.rays, c); };
    const auto look = [](const dve::IrradianceProbeGrid& g, Float3 p, Float3 n) { const auto r = dve::sample_irradiance_probe_grid(g, p, n).irradiance; return Float3{r.x / 3.14159265F, r.y / 3.14159265F, r.z / 3.14159265F}; };

    // Nothing but an even sky: every way the same, as a white surface would be drawn
    { LightProbeScene scene; scene.sky = sky_of({0.4F, 0.6F, 1.0F}); const auto g = bake_light_probes(build_distance_field({}, s, {}), scene, probes, {});
      require(g.validate() && g.probes.size() == 384U, "a grid"); for (const Float3 n : {Float3{0, 1, 0}, Float3{0, -1, 0}, Float3{1, 0, 0}}) { const Float3 c = look(g, {0.3F, 0.2F, -0.4F}, n); require(std::abs(c.x - 0.4F) < 0.02F && std::abs(c.z - 1.0F) < 0.04F, "even sky: " + std::to_string(c.x)); } }

    // A closed room in a hill, 4 x 3 x 4 metres, seen from inside: one wall red, a lamp in the middle, a bright sky outside
    const Float3 white{0.7F, 0.7F, 0.7F}, red{0.8F, 0.05F, 0.05F};
    std::vector<Piece> room{{{0, 0, 0}, {0, 0, 2}, {2, 0, 0}, white}, {{0, 3, 0}, {2, 0, 0}, {0, 0, 2}, white}, {{-2, 1.5F, 0}, {0, 1.5F, 0}, {0, 0, 2}, red}, {{2, 1.5F, 0}, {0, 0, 2}, {0, 1.5F, 0}, white}, {{0, 1.5F, -2}, {2, 0, 0}, {0, 1.5F, 0}, white}, {{0, 1.5F, 2}, {0, 1.5F, 0}, {2, 0, 0}, white}};
    { const float h = 6.0F, y = 1.5F; // the hill around it, seen from outside
      for (const Piece& p : {Piece{{0, y + h, 0}, {0, 0, h}, {h, 0, 0}, white}, Piece{{0, y - h, 0}, {h, 0, 0}, {0, 0, h}, white}, Piece{{h, y, 0}, {0, h, 0}, {0, 0, h}, white}, Piece{{-h, y, 0}, {0, 0, h}, {0, h, 0}, white}, Piece{{0, y, h}, {h, 0, 0}, {0, h, 0}, white}, Piece{{0, y, -h}, {0, h, 0}, {h, 0, 0}, white}}) room.push_back(p); }
    const World world(room, s); const Float3 eye{0.0F, 1.5F, 0.0F};
    const auto start = std::chrono::steady_clock::now(); const DistanceField field = build_distance_field(world.items, s, eye);
    const auto hit = field.first_surface(eye, {-1, 0, 0}, 50.0F); require(hit.found && !hit.thin && hit.normal.x > 0.9F && std::abs(hit.place.x + 2.0F) < 0.2F && std::abs(hit.color.x - 0.8F) < 0.03F && hit.color.y < 0.08F, "the red wall: colour and side");
    LightProbeScene dark; dark.sky = sky_of({1, 1, 1}); dark.sun = {3, 3, 3};
    const auto closed = bake_light_probes(field, dark, probes, eye); require(look(closed, eye, {0, 1, 0}).x < 0.02F, "no sky and no sun in a closed room: " + std::to_string(look(closed, eye, {0, 1, 0}).x));
    LightProbeScene lit = dark; lit.lamps.push_back({{0.0F, 2.4F, 0.0F}, {0, -1, 0}, {1, 1, 1}, 4.0F, -1.0F, 2.0F});
    const auto g = bake_light_probes(field, lit, probes, eye);
    std::cout << "field and probes in " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms\n";
    const Float3 to_red = look(g, {-0.9F, 1.5F, 0.0F}, {-1, 0, 0}), to_white = look(g, {0.9F, 1.5F, 0.0F}, {1, 0, 0});
    require(to_red.x > 0.02F && to_red.x > 1.5F * to_red.y, "a surface that faces the red wall is lit red: " + std::to_string(to_red.x) + " " + std::to_string(to_red.y));
    require(to_white.y / to_white.x > to_red.y / to_red.x + 0.15F, "one that faces a white wall less so");
    LightProbeSettings once = probes; once.bounces = 1U; const auto g1 = bake_light_probes(field, lit, once, eye);
    require(look(g, eye, {0, 1, 0}).x > 1.1F * look(g1, eye, {0, 1, 0}).x, "more bounces bring more light");
    // Probes in the ground must not darken what stands on it
    const std::vector<Piece> ground{{{0, 0, 0}, {0, 0, 30}, {30, 0, 0}, white}}; const World open(ground, s); LightProbeScene day; day.sky = sky_of({1, 1, 1});
    const auto above = bake_light_probes(build_distance_field(open.items, s, {0, 0.5F, 0}), day, probes, {0, 0.5F, 0}); const float up = look(above, {0.4F, 0.05F, 0.3F}, {0, 1, 0}).x;
    require(up > 0.9F && up < 1.1F, "open ground gets the whole sky: " + std::to_string(up));
    LightProbeSettings wrong = probes; wrong.dimensions = {64U, 64U, 64U}; require(!wrong.validate() && bake_light_probes(field, lit, wrong, eye).probes.empty(), "settings are checked");
    std::cout << "dve_light_probe_bake_tests PASS\n";
}
