// Every maker grows, the same seed gives the same plant, both forms (polygons, voxels) hold together, dials do
// something, and mistakes are explained.
#include "../src/vegetation/opal_host.hpp"
#include "dve/vegetation.hpp"
#include "dve/geology/gem_cuts.hpp"
#include "dve/geology/gem_cutting.hpp"
#include "dve/geology/mineral_specimens.hpp"
#include "dve/lapidary.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <span>
#include <set>
#include <sstream>
#include <string>

using namespace dve;
using namespace dve::vegetation;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) { if (!ok) { ++failures; std::cerr << "FAILED: " << what << '\n'; } }

bool sound(const PlantAsset& p, const std::string& name) {
    bool ok = !p.levels.empty() && p.heightMeters > 0.0F;
    for (const auto& level : p.levels) {
        for (const auto i : level.indices) if (i >= level.vertices.size()) { check(false, name + ": an index points past the vertices"); return false; }
        for (const auto& v : level.vertices) if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) || !std::isfinite(v.u) || !std::isfinite(v.v)) { check(false, name + ": a point is not a number"); return false; }
        for (const auto& d : level.draws) if (d.material >= p.materials.size() || d.firstIndex + d.indexCount > level.indices.size()) { check(false, name + ": a draw is out of range"); return false; }
    }
    if (ok) ok = !p.levels.front().indices.empty();
    check(ok, name + ": nothing grew"); return ok;
}
PlantAsset grow(const std::string& species, std::map<std::string, std::string> settings = {}, std::uint32_t seed = 1U) {
    PlantSpec spec; spec.species = species; spec.seed = seed; spec.settings = std::move(settings); PlantAsset out; std::string error;
    check(grow_plant(spec, out, &error), species + ": " + error); return out;
}
bool same(const PlantAsset& a, const PlantAsset& b) {
    if (a.levels.size() != b.levels.size() || a.materials.size() != b.materials.size()) return false;
    for (std::size_t l = 0; l < a.levels.size(); ++l) { const auto &x = a.levels[l].vertices, &y = b.levels[l].vertices; if (x.size() != y.size() || std::memcmp(x.data(), y.data(), x.size() * sizeof(PlantVertex)) != 0) return false; }
    for (std::size_t m = 0; m < a.materials.size(); ++m) if (a.materials[m].baseColor.texels != b.materials[m].baseColor.texels || a.materials[m].normal.texels != b.materials[m].normal.texels || a.materials[m].mask.texels != b.materials[m].mask.texels) return false;
    if ((a.crystals == nullptr) != (b.crystals == nullptr)) return false;
    if (a.crystals) {
        const auto &x = a.crystals->scene->crystals, &y = b.crystals->scene->crystals; const auto &m = a.crystals->scene->materials, &n = b.crystals->scene->materials; if (x.size() != y.size() || m.size() != n.size()) return false;
        for (std::size_t i = 0; i < x.size(); ++i) if (x[i].center.x != y[i].center.x || x[i].center.y != y[i].center.y || x[i].half_width != y[i].half_width || x[i].half_length != y[i].half_length || x[i].material != y[i].material || x[i].flaws.size() != y[i].flaws.size()) return false;
        for (std::size_t i = 0; i < m.size(); ++i) if (m[i].absorb_a.x != n[i].absorb_a.x || m[i].absorb_b.y != n[i].absorb_b.y || m[i].cloud != n[i].cloud || m[i].sparkle != n[i].sparkle) return false;
    }
    return true;
}
void refuses(const std::string& species, std::map<std::string, std::string> settings, const std::string& says) {
    PlantSpec spec; spec.species = species; spec.settings = std::move(settings); PlantAsset out; std::string error;
    check(!grow_plant(spec, out, &error), species + " accepted a mistake"); check(error.find(says) != std::string::npos, species + " explained a mistake with: " + error);
}
void both_forms(const std::string& species, float voxel, std::map<std::string, std::string> settings = {}) {
    const PlantAsset p = grow(species, std::move(settings)); if (!sound(p, species)) return; std::string error;
    const auto voxels = voxelize_plant(p, voxel, 7U, &error); check(voxels.has_value(), species + " as voxels: " + error);
    if (voxels) { PlantAsset built; check(plant_of_voxels(p, *voxels, built, &error), species + " drawn as voxels: " + error); sound(built, species + " (voxels)"); }
    const CookedPolygonAsset mesh = plant_to_polygons(p, 1U, 9U); check(!mesh.indices.empty() && mesh.indices.size() % 3U == 0U, species + " as polygons");
}
// One of `parts` shares of every made kind, so that the work can be split over several tests
void every_kind(std::size_t part, std::size_t parts) {
    std::size_t n = 0U; for (const auto& s : plant_species()) {
        bool made = false; for (const char* f : {"trunk:", "stone:", "slab:", "gem:", "cliff:", "specimen:", "metal:", "ore:", "fungus:", "moss:", "lichen:", "grass:", "flower:", "bush:", "desert:", "crop:", "sea:", "fruit:", "vegetable:", "nut:", "orchard:", "wild:", "woodland:", "cork:"}) made = made || s.name.starts_with(f);
        if (!made || n++ % parts != part) continue;
        if (s.name.starts_with("cliff:")) { sound(grow(s.name, {{"map", "128"}, {"width", "3"}, {"tall", "2"}}), s.name); continue; }
        sound(grow(s.name, s.name.starts_with("grass:") ? std::map<std::string, std::string>{} : std::map<std::string, std::string>{{"map", "128"}}), s.name);
    }
    check(n > 350U, "the list of made kinds is short");
}
void forms() {
    both_forms("stone:granite", 0.02F, {{"map", "128"}}); both_forms("stone:sandstone", 0.02F, {{"map", "128"}, {"finish", "crumbly"}});
    both_forms("cliff:flysch", 0.06F, {{"map", "128"}, {"width", "2.5"}, {"tall", "2"}}); both_forms("cliff:columns-fan", 0.06F, {{"map", "128"}, {"width", "2.5"}, {"tall", "2"}});
    both_forms("trunk:river-birch", 0.02F, {{"map", "128"}}); both_forms("stump:oak", 0.02F, {{"map", "128"}, {"fungus", "turkey-tail"}, {"moss", "cushion"}});
    both_forms("grass:fountain-grass", 0.01F); both_forms("fungus:fly-agaric", 0.004F, {{"map", "128"}}); both_forms("lichen:shield", 0.004F, {{"map", "128"}}); both_forms("leaf:white-oak", 0.004F);
    // The cushion that moss or lichen by itself grows on faces up, and so does what grows on it
    for (const char* name : {"moss:carpet", "moss:cushion", "lichen:shield"}) { const PlantAsset p = grow(name, {{"map", "128"}}); if (p.levels.empty()) continue; double up = 0.0; const auto& l = p.levels.front(); const auto& d = l.draws.front(); for (std::uint32_t i = d.firstIndex; i + 2U < d.firstIndex + d.indexCount; i += 3U) { const PlantVertex &a = l.vertices[l.indices[i]], &b = l.vertices[l.indices[i + 1U]], &c = l.vertices[l.indices[i + 2U]]; up += static_cast<double>((b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z)); } check(up > 0.01, std::string(name) + " lies upside down"); }
}
// Every face of the cubes is drawn, also in rows of more than 64, and wind leaves stones alone
void closed_and_still() {
    PlantAsset box; box.species = "stone:box"; box.autumn.still = true; box.materials.resize(1U); box.minimum = {-0.055F, 0.0F, -0.055F}; box.maximum = {0.055F, 1.0F, 0.055F}; box.heightMeters = 1.0F; PlantLevel level;
    const std::uint32_t white = 0xB4U | 0xB4U << 8U | 0xB4U << 16U;
    for (std::uint32_t k = 0; k < 8U; ++k) level.vertices.push_back({(k & 1U) != 0U ? 0.055F : -0.055F, (k & 2U) != 0U ? 1.0F : 0.0F, (k & 4U) != 0U ? 0.055F : -0.055F, 0U, 0.0F, 0.0F, white, 255U});
    level.indices = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3}; level.draws.push_back({0U, 36U, 0U}); box.levels.push_back(level);
    std::string error; const auto voxels = voxelize_plant(box, 0.01F, 7U, &error); PlantAsset built; if (!voxels || !plant_of_voxels(box, *voxels, built, &error)) { check(false, "a box of voxels: " + error); return; }
    const PlantLevel& cubes = built.levels.front(); float side = 0.0F, longest = 0.0F;
    for (std::size_t i = 0; i + 2U < cubes.indices.size(); i += 3U) {
        const PlantVertex &a = cubes.vertices[cubes.indices[i]], &b = cubes.vertices[cubes.indices[i + 1U]], &c = cubes.vertices[cubes.indices[i + 2U]]; const float n = (b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y);
        side += 0.5F * std::abs(n); longest = std::max(longest, std::abs(c.y - a.y));
    }
    const float whole = 2.0F * (built.maximum.y - built.minimum.y) * (built.maximum.z - built.minimum.z); // the two sides that face along x
    check(built.maximum.y - built.minimum.y > 0.65F, "no long row of cubes to try"); check(longest < 0.645F, "a face covers more than 64 cubes"); check(std::abs(side - whole) < 0.01F * whole, "a box of voxels has holes");
    for (const auto& v : cubes.vertices) if ((v.shade >> 16U & 255U) != 0U) { check(false, "a voxel stone sways in the wind"); break; }
}
// Below the skin of a voxel rock there is rock, and in a voxel log wood; nothing is hollow
void solids() {
    for (const auto& [species, first] : {std::pair{"stone:serpentinite", "stone "}, {"log:oak", "wood "}}) {
        const PlantAsset p = grow(species, {{"map", "128"}, {"radius", "0.15"}}); std::string error; const auto voxels = voxelize_plant(p, 0.02F, 7U, &error); check(voxels.has_value(), std::string(species) + ": " + error); if (!voxels) continue;
        const Float3 middle{0.5F * (p.minimum.x + p.maximum.x), 0.5F * (p.minimum.y + p.maximum.y), 0.5F * (p.minimum.z + p.maximum.z)}; const auto id = voxels->object.material_at({static_cast<std::int32_t>(std::floor(middle.x / 0.02F)), static_cast<std::int32_t>(std::floor(middle.y / 0.02F)), static_cast<std::int32_t>(std::floor(middle.z / 0.02F))});
        check(id != 0U && voxels->materials.at(id).name.starts_with(first), std::string(species) + " is hollow or of the wrong stuff");
    }
}
void repeats() {
    for (const char* s : {"trunk:pine", "stone:gneiss", "moss:cushion", "grass:foxtail", "fungus:fly-agaric", "cliff:columns", "specimen:seam", "metal:copper", "ore:galena"}) {
        const std::map<std::string, std::string> set = std::string(s).starts_with("grass:") ? std::map<std::string, std::string>{} : std::map<std::string, std::string>{{"map", "128"}};
        const PlantAsset a = grow(s, set, 5U), b = grow(s, set, 5U), c = grow(s, set, 6U); check(same(a, b), std::string(s) + ": one seed gave two plants"); check(!same(a, c), std::string(s) + ": two seeds gave one plant");
    }
}
void dials() {
    const std::map<std::string, std::string> plain{{"map", "128"}}; std::map<std::string, PlantAsset> grown;
    const auto changes = [&](const std::string& species, const char* dial, const char* value) { auto set = plain; if (!grown.contains(species)) grown[species] = grow(species, set); const PlantAsset& a = grown[species]; set[dial] = value; const PlantAsset b = grow(species, set); check(sound(b, species + " with " + dial + "=" + value) && !same(a, b), species + ": " + dial + " changes nothing"); };
    for (const auto& [d, v] : {std::pair{"bark_depth", "2"}, {"bark_spacing", "2"}, {"bark_shed", "2"}, {"bark_loose", "3"}, {"bark_curl", "3"}, {"bark_age", "0.2"}, {"bark_weather", "1"}, {"bark_algae", "1"}, {"bark_twist", "1"}, {"knots", "6"}, {"thorns", "12"}, {"bark_color", "#336699"}, {"bark_inner", "#aa2200"}}) changes("trunk:river-birch", d, v);
    for (const auto& [d, v] : {std::pair{"wear", "1"}, {"chips", "1"}, {"cracks", "1"}, {"crumble", "1"}, {"polish", "1"}, {"veins", "1"}, {"vein", "gold"}, {"mineral_size", "3"}, {"band_strength", "4"}, {"band_fold", "4"}, {"stain", "4"}, {"holes", "0.6"}, {"crumbs", "40"}, {"flat", "1.4"}, {"rock_color", "#3366aa"}}) changes("stone:gneiss", d, v);
    for (const char* f : {"river", "chipped", "cracked", "crumbly", "fresh", "polished"}) changes("stone:shale", "finish", f);
}
void cliffs(bool columns) { // small faces, so that every dial can be tried
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}};
    {
        const char* name = columns ? "columns" : "flysch";
        const std::string species = std::string("cliff:") + name; const PlantAsset a = grow(species, plain);
        const auto changes = [&](const char* dial, const char* value) { auto set = plain; const bool water = std::string(dial) == "white" || std::string(dial) == "algae"; if (water) set["streaks"] = "1"; const PlantAsset dry = water ? grow(species, set) : PlantAsset{}; set[dial] = value; const PlantAsset b = grow(species, set); check(sound(b, species + " with " + dial + "=" + value) && !same(water ? dry : a, b), species + ": " + dial + " changes nothing"); };
        for (const auto& [d, v] : {std::pair{"width", "3"}, {"tall", "2.5"}, {"dip", "20"}, {"bed", "0.2"}, {"blocks", "1.5"}, {"loose", "0.1"}, {"ragged", "1"}, {"missing", "1"}, {"lean", "0.5"}, {"fold", "0.6"}, {"fan", "0.5"}, {"edge", "0.05"}, {"rough", "0.04"}, {"rust", "0"}, {"tarnish", "1"}, {"streaks", "1"}, {"white", "1"}, {"algae", "1"}, {"fresh", "1"}, {"rubble", "400"}, {"rock_color", "#3366aa"}, {"rock_color2", "#3366aa"}, {"rust_color", "#33aa66"}}) changes(d, v);
        if (!columns) for (const auto& [d, v] : {std::pair{"dip_face", "20"}, {"thin_bed", "0.05"}, {"thin_share", "0.8"}, {"skew", "0"}, {"recess", "0.5"}, {"grit", "1"}, {"thin_color", "#224488"}}) changes(d, v);
    }
    if (columns) return;
    auto folds = plain; folds["fold"] = "0.6"; const PlantAsset f = grow("cliff:chevron", folds); for (const auto& [d, v] : {std::pair{"fold_length", "0.8"}, {"fold_sharp", "0"}}) { auto set = folds; set[d] = v; check(!same(f, grow("cliff:chevron", set)), std::string("cliff:chevron: ") + d + " changes nothing"); }
}
// Crystals in hand-sized rocks and in rock faces: every dial does something, and both forms come out
using Dial = std::pair<const char*, const char*>;
void changes_each(const std::string& species, const std::map<std::string, std::string>& plain, std::span<const Dial> dials) {
    const PlantAsset a = grow(species, plain); sound(a, species); for (const auto& [d, v] : dials) { auto set = plain; set[d] = v; const PlantAsset b = grow(species, set); check(sound(b, species + " with " + d + "=" + v) && !same(a, b), species + ": " + d + " changes nothing"); }
}
void changes(const std::string& species, const std::map<std::string, std::string>& plain, std::initializer_list<Dial> dials) { changes_each(species, plain, {dials.begin(), dials.size()}); }
void crystals() {
    const std::map<std::string, std::string> plain{{"map", "128"}}; const PlantAsset geode = grow("specimen:geode", plain); check(geode.crystals && geode.crystals->scene->crystals.size() > 200U, "a geode has few crystals");
    if (geode.crystals) {
        const auto mesh = crystals_to_polygons(*geode.crystals, 1U); check(mesh && !mesh->indices.empty() && mesh->crystals && !mesh->crystals->shadow, "crystals as polygons");
        // A scaled copy of a rock carries scaled crystals: geometry and optical placement together
        const auto big = scaled_crystal_polygons(mesh, 2.0F);
        const auto near = [](float a, float b) { return std::abs(a - b) < 1.0e-6F * (1.0F + std::abs(b)); };
        check(big && big != mesh && scaled_crystal_polygons(mesh, 1.0F) == mesh && big->contentHash != mesh->contentHash, "scaled crystals are their own asset");
        if (big && mesh && !mesh->vertices.empty() && mesh->crystals && big->crystals && !mesh->crystals->placements.empty()) {
            check(near(big->vertices[0].position.x, 2.0F * mesh->vertices[0].position.x) &&
                  near(big->bounds.maximum.y, 2.0F * mesh->bounds.maximum.y) &&
                  near(big->crystals->placements[0].x.x, 2.0F * mesh->crystals->placements[0].x.x) &&
                  near(big->crystals->placements[0].at.z, 2.0F * mesh->crystals->placements[0].at.z), "scaled crystals keep geometry and optics together");
        }
        const auto cubes = crystals_to_voxels(*geode.crystals, 0.003F, 2U); check(cubes && cubes->object.occupied_voxel_count() > 1000U && cubes->crystals, "crystals as voxels");
    }
    for (const char* metal : {"crystal:bismuth", "crystal:gallium", "crystal:aura_quartz"}) both_forms(metal, 0.004F, plain); // grown metals: polygons and voxels
    both_forms("specimen:dogtooth", 0.006F, plain); check(grow("specimen:geode", {{"map", "128"}, {"crystals", "0"}}).crystals == nullptr, "crystals=0 still grew some");
    changes("specimen:seam", plain, {{"size", "0.2"}, {"open", "0.5"}, {"crystal_size", "0.7"}, {"scattered", "0"}, {"rust", "1"}, {"dirt", "0"}, {"crumbly", "0"}, {"holes", "1"}, {"collar", "0"}, {"rind", "2"}, {"crystal_stain", "0"}, {"clarity", "1"}, {"crystal_damage", "0"}, {"quartz", "amethyst"}, {"rock_color", "#3366aa"}, {"rust_color", "#33aa66"}, {"crust_color", "#33aa66"}});
}
void pockets() {
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}, {"pocket", "0.6"}}; const PlantAsset a = grow("cliff:pegmatite", plain); check(sound(a, "cliff:pegmatite") && a.crystals && a.crystals->scene->crystals.size() > 60U && a.materials.size() == 6U, "a pocket has few crystals");
    check(grow("cliff:granite", {{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}).crystals == nullptr, "plain granite has crystals");
    changes("cliff:pegmatite", plain, {{"pocket", "0.4"}, {"vein_width", "0.4"}, {"vein_dip", "60"}, {"quartz_veins", "0"}, {"crystals", "0.3"}, {"crystal_size", "0.6"}, {"feldspar", "0.3"}, {"smoke", "0"}, {"clay", "0"}, {"feldspar_color", "#66aa88"}, {"lining", "quartz"}, {"scattered", "2"}});
}
void metals() {
    { // the film thickness voxels take is the one TarnishNm() in the shader works out: film_vary once, shader octaves
        geo::SpecimenMaterial m; m.film_nm = 300.0F; m.film_vary = 120.0F; m.film_freq = 3.0F; m.film_streak = {40.0F, 2.0F, 5.0F, 25.0F};
        geo::SpecimenCrystal c; c.tone = 1.2F; c.id = 7U; c.half_width = 0.1F;
        const auto shader_fbm = [](geo::Vec3 p, int octaves, std::uint32_t seed) { float sum = 0.0F, amp = 0.5F, norm = 0.0F; for (int i = 0; i < octaves; ++i) { sum += amp * (2.0F * geo::value_noise_3d(p, seed + static_cast<std::uint32_t>(i) * 1013U) - 1.0F); norm += amp; p = p * 2.03F + geo::Vec3{7.1F, 7.1F, 7.1F}; amp *= 0.5F; } return sum / norm; };
        bool differs = false;
        for (const geo::Vec3 p : {geo::Vec3{0.13F, 0.29F, 0.07F}, geo::Vec3{0.71F, 0.03F, 0.47F}, geo::Vec3{1.31F, 0.83F, 0.19F}}) {
            const float want = std::max(0.0F, m.film_nm + m.film_vary * shader_fbm(p * m.film_freq, 3, 77U) + (c.tone - 1.0F) * m.film_vary * 0.5F + geo::film_streaks(m, c, p));
            check(std::abs(geo::film_nm_at(m, &c, p) - want) < 1e-4F, "film thickness is not the shader's");
            check(std::abs(geo::film_nm_at(m, nullptr, p) - std::max(0.0F, m.film_nm + m.film_vary * shader_fbm(p * m.film_freq, 3, 77U))) < 1e-4F, "film thickness without a crystal is not the shader's");
            differs = differs || std::abs(shader_fbm(p * m.film_freq, 3, 77U) - geo::fbm_3d(p * m.film_freq, 3, 77U)) > 0.01F;
        }
        check(differs, "film octaves never differ from fbm_3d, so the check above proves nothing");
    }
    const std::map<std::string, std::string> plain{{"map", "128"}}; both_forms("metal:platinum", 0.002F, plain); both_forms("metal:osmium", 0.003F, plain); both_forms("metal:meteorite", 0.002F, plain); bool bare = false; for (const auto& m : grow("metal:gold", plain).materials) bare = bare || m.metal; check(bare, "gold is not a metal");
    changes("metal:copper", plain, {{"size", "0.3"}, {"hardness", "9"}, {"amount", "0.5"}, {"grain", "2"}, {"polish", "0"}, {"tarnish", "1"}, {"rock", "0"}, {"flat", "1"}, {"metal_color", "#33aa66"}, {"tarnish_color", "#33aa66"}, {"rock_color", "#3366aa"}}); changes("metal:gold_crystals", plain, {{"steps", "0"}}); changes("metal:platinum", plain, {{"pits", "0"}});
}
void ores() {
    const std::map<std::string, std::string> plain{{"map", "128"}}; both_forms("ore:galena", 0.004F, plain); both_forms("ore:mica", 0.004F, plain);
    const PlantAsset pyrite = grow("ore:pyrite", plain); std::string why; const auto cubes = voxelize_plant(pyrite, 0.003F, 3U, &why); check(cubes.has_value(), "ore as voxels: " + why); if (!cubes) return;
    bool bare = false; for (const auto& m : cubes->materials) bare = bare || m.metallic > 0.5F; check(bare, "voxels of pyrite are not metal"); PlantAsset built; check(plant_of_voxels(pyrite, *cubes, built, &why) && built.materials.back().metal, "drawn voxels of pyrite are not metal");
    check(grow("ore:mica", plain).crystals != nullptr, "mica has no clear sheets");
}
void ore_dials() {
    const std::map<std::string, std::string> plain{{"map", "128"}};
    changes("ore:galena", plain, {{"size", "0.3"}, {"hardness", "9"}, {"ore", "0.9"}, {"crystals", "0.4"}, {"crystal_size", "0.6"}, {"polish", "0"}, {"tarnish", "1"}, {"rust", "0.8"}, {"rough", "0"}, {"holes", "0.8"}, {"grain", "2.5"}, {"pale", "0"}, {"metal_color", "#aa8833"}, {"rock_color", "#3366aa"}, {"rust_color", "#33aa66"}, {"pale_color", "#aa3333"}, {"clarity", "1"}}); changes("ore:pyrite", plain, {{"metal_color2", "#33aa66"}});
}
// Ore veins in rock faces: metal shows, crystals stand on it, both forms know what is inside, every dial works
void lodes(bool dials) {
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}, {"ore", "galena"}};
    if (dials) { changes("cliff:shale", {{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}, {{"follow", "0"}}); changes("cliff:limestone", plain, {{"ore", "copper_in_basalt"}, {"ore_width", "0.5"}, {"ore_veins", "2"}, {"ore_dip", "10"}, {"ore_x", "0.2"}, {"ore_y", "0.7"}, {"ore_rich", "0.95"}, {"ore_hollows", "0"}, {"ore_relief", "0"}, {"ore_threads", "0"}, {"ore_scattered", "0"}, {"ore_stain", "0"}, {"ore_gangue_color", "#3366aa"}, {"ore_size", "0.6"}, {"ore_crystals", "0.3"}, {"ore_polish", "0"}, {"ore_rust", "0.9"}, {"ore_metal_color", "#aa8833"}}); return; }
    const PlantAsset bare = grow("cliff:limestone", {{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}), a = grow("cliff:limestone", plain); check(sound(a, "cliff with galena") && a.materials.size() == bare.materials.size() + 5U, "a vein brings five materials");
    std::size_t metal = 0; for (const auto& m : a.materials) metal += m.metal ? 1U : 0U; check(metal == 3U, "a vein of galena is not metal"); std::string why; const auto cubes = voxelize_plant(a, 0.02F, 3U, &why); check(cubes.has_value(), "cliff with ore as voxels: " + why); if (cubes) { bool shines = false; for (const auto& m : cubes->materials) shines = shines || m.metallic > 0.5F; check(shines, "voxels of the vein are not metal"); }
    auto both = plain; both["ore"] = "mica"; both["pocket"] = "0.5"; both["lining"] = "quartz"; const PlantAsset p = grow("cliff:granite", both); check(sound(p, "vein and pocket in one face") && p.crystals != nullptr, "vein and pocket in one face");
}
// Cave formations: every kind grows, a walled one is a room with air in it, in both forms, every dial works
void caves(bool dials) {
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "1.6"}, {"deep", "1.4"}, {"tall", "1.4"}, {"straws", "6"}, {"icicles", "6"}, {"stalactites", "4"}, {"draperies", "2"}, {"stalagmites", "4"}, {"columns", "1"}, {"flowstone", "1"}, {"popcorn", "40"}, {"shelves", "1"}, {"blades", "1"}, {"clouds", "6"}, {"fringe", "1"}, {"ridges", "2"}, {"grapes", "150"}, {"coat", "0.3"}, {"pearls", "3"}, {"rafts", "0"}};
    if (dials) { changes("cave:bedrock", {{"map", "128"}, {"width", "3"}, {"deep", "3"}, {"tall", "1.6"}}, {{"follow", "0"}}); changes("cave:chamber", plain, {{"clouds", "0"}, {"fringe", "0"}, {"ridges", "5"}, {"grapes", "40"}, {"grape_size", "2"}, {"coat", "1"}, {"coat_level", "0.6"}, {"crust", "1"}, {"pearls", "0"}, {"rafts", "9"}, {"cracks", "1"}, {"scallops", "3"}, {"scallop_size", "0.05"}, {"curtains", "12"}, {"joints", "1"}, {"layers", "1"}, {"pits", "1"}, {"silt", "0"}, {"silt_color", "#3366aa"}, {"width", "2"}, {"tall", "1.7"}, {"deep", "1.8"}, {"hill", "0.2"}, {"pools", "0"}, {"pool_size", "0.5"}, {"pool_depth", "0.2"}, {"murk", "0.6"}, {"ripples", "0.8"}, {"water_color", "#3366aa"}, {"straws", "9"}, {"icicles", "0"}, {"stalactites", "9"}, {"draperies", "5"}, {"stalagmites", "1"}, {"columns", "0"}, {"flowstone", "3"}, {"popcorn", "300"}, {"shelves", "3"}, {"blades", "3"}, {"stretch", "0.6"}, {"thick", "1.5"}, {"tiers", "0"}, {"flutes", "0"}, {"knobs", "1"}, {"rough", "0"}, {"size", "2"}, {"wet", "0"}, {"stain", "1"}, {"white", "1"}, {"glow", "0"}, {"calcite_color", "#3366aa"}, {"calcite_color2", "#3366aa"}, {"rust_color", "#3366aa"}, {"rock_color", "#3366aa"}, {"rock_color2", "#3366aa"}}); changes("cave:stalactites", plain, {{"wall", "1"}}); return; }
    for (const char* kind : {"stalactites", "straws", "draperies", "stalagmites", "column", "flowstone", "shelfstone", "popcorn", "salt", "gypsum", "clouds", "fringe", "grapes", "bottlebrush", "crust", "silt", "bedrock", "sandstone", "scalloped", "chamber"}) { const std::string name = std::string("cave:") + kind; check(sound(grow(name, plain), name), name + " is broken"); }
    const PlantAsset a = grow("cave:chamber", plain); check(a.inside && a.inside({0.0F, 5.0F, 0.0F}).stone && !a.inside({0.0F, 5.0F, 0.0F}).air, "no rock above the room"); std::size_t open = 0; for (int i = 0; i < 200; ++i) open += a.inside({-0.5F + 0.005F * static_cast<float>(i), 0.75F, 0.1F}).air ? 1U : 0U; check(open > 100U, "no air in the room");
    std::string why; const auto cubes = voxelize_plant(a, 0.03F, 5U, &why); check(cubes.has_value(), "cave as voxels: " + why);
    // Water stands in the hollow and nowhere else, in both forms
    check(a.crystals && a.crystals->keep && a.crystals->scene->crystals.size() >= 1U, "no pool in the chamber"); if (!a.crystals || !a.crystals->keep) return;
    const auto sheet = crystals_to_polygons(*a.crystals, 1U); check(sheet && !sheet->indices.empty() && sheet->crystals && !sheet->crystals->shadow, "water as polygons"); const auto pool = crystals_to_voxels(*a.crystals, 0.03F, 2U); std::size_t filled = 0, dry = 0;
    for (const auto& [key, brick] : pool->object.bricks()) { const auto& cells = brick.materials(); for (std::size_t i = 0; i < cells.size(); ++i) { if (cells[i] == kAirMaterial) continue; ++filled; const Int3 l = local_from_index_unchecked(static_cast<std::uint16_t>(i)); constexpr auto edge = static_cast<std::int32_t>(kBrickDim); const Float3 p{(static_cast<float>(key.x * edge + l.x) + 0.5F) * 0.03F, (static_cast<float>(key.y * edge + l.y) + 0.5F) * 0.03F, (static_cast<float>(key.z * edge + l.z) + 0.5F) * 0.03F}; dry += p.y > 0.46F || !a.crystals->keep(p) ? 1U : 0U; } }
    check(filled > 100U && dry == 0U, "water as voxels leaves its hollow"); check(grow("cave:straws", plain).crystals == nullptr, "straws come with a pool");
}
// Water that drips in caves: from solid tips, down to what lies there, in both forms
void drips() {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const Set plain{{"map", "128"}, {"width", "2.4"}, {"deep", "2.2"}, {"tall", "1.8"}, {"straws", "40"}, {"icicles", "40"}, {"stalactites", "8"}, {"draperies", "2"}, {"stalagmites", "6"}, {"columns", "0"}, {"flowstone", "1"}, {"popcorn", "0"}, {"grapes", "0"}, {"clouds", "0"}, {"fringe", "0"}, {"pools", "1"}, {"pool_size", "1.6"}, {"drips", "1"}};
    const PlantAsset a = grow("cave:chamber", plain); check(a.drips.size() > 40U, "only " + std::to_string(a.drips.size()) + " places drip"); std::size_t held = 0, met = 0, water = 0, stone = 0, high = 0;
    for (const PlantDrip& d : a.drips) {
        const float fall = d.tip.y - d.land; check(fall > 0.04F && fall < 3.0F && d.period > drip_seconds(fall) && d.light >= 0.0F && d.light <= 1.0F, "a drop falls " + std::to_string(fall) + " m"); held += a.inside({d.tip.x, d.tip.y + 0.02F, d.tip.z}).air ? 0U : 1U; (d.pool ? water : stone) += 1U;
        if (!d.pool) { met += a.inside({d.tip.x, d.land - 0.03F, d.tip.z}).air ? 0U : 1U; high += d.land > 0.55F ? 1U : 0U; } if (d.pool) check(std::abs(d.land - 0.45F) < 0.01F, "a drop ends beside the water: " + std::to_string(d.land));
    }
    check(held * 10U > a.drips.size() * 7U, std::to_string(held) + " of " + std::to_string(a.drips.size()) + " drops hang on something"); check(met * 10U > stone * 9U, std::to_string(met) + " of " + std::to_string(stone) + " drops land on something"); check(water > 2U && high > 1U, "none in the pool or on a stalagmite: " + std::to_string(water) + ", " + std::to_string(high));
    std::size_t wet = 0; for (const auto& v : a.levels.front().vertices) wet += v.shade >> 24U > 90U ? 1U : 0U; check(wet > 50U && wet * 2U < a.levels.front().vertices.size(), std::to_string(wet) + " of " + std::to_string(a.levels.front().vertices.size()) + " points are wet");
    // Nothing else moves with the dials of the drops
    const auto dry = grow("cave:chamber", with(plain, {{"drips", "0"}})); check(dry.drips.empty() && dry.levels.front().vertices.size() == a.levels.front().vertices.size(), "drops change the cave"); for (std::size_t i = 0; i < std::min(dry.levels.front().vertices.size(), a.levels.front().vertices.size()); ++i) { auto p = dry.levels.front().vertices[i], q = a.levels.front().vertices[i]; p.shade &= 0xFFFFFFU; q.shade &= 0xFFFFFFU; if (std::memcmp(&p, &q, sizeof(p)) != 0) { check(false, "drops move the cave"); break; } }
    const auto half = grow("cave:chamber", with(plain, {{"drips", "0.4"}})), fast = grow("cave:chamber", with(plain, {{"drip_rate", "4"}, {"drop_size", "2"}, {"splash", "0.5"}})), large = grow("cave:chamber", with(plain, {{"size", "2"}})); check(half.drips.size() * 10U < a.drips.size() * 7U && !half.drips.empty(), "`drips` does little"); check(fast.drips.size() == a.drips.size() && large.drips.size() >= a.drips.size(), "a dial changes how many drip");
    if (fast.drips.size() == a.drips.size()) { double slow = 0.0, quick = 0.0; for (std::size_t i = 0; i < a.drips.size(); ++i) { slow += static_cast<double>(a.drips[i].period); quick += static_cast<double>(fast.drips[i].period); } check(quick < 0.35 * slow && std::abs(fast.drips[0].size - 2.0F * a.drips[0].size) < 1.0e-4F && fast.drips[0].splash == 0.5F, "drip_rate, drop_size or splash does nothing"); }
    refuses("cave:chamber", {{"drips", "2"}}, "drips must be"); refuses("cave:mouth", {{"drip_rate", "0"}}, "drip_rate must be"); check(grow("cave:sandstone", {{"map", "128"}, {"width", "1.6"}, {"deep", "1.4"}}).drips.empty(), "a dry cave drips"); check(std::abs(drip_seconds(2.0F) - 0.65F) < 0.03F && drip_seconds(40.0F) > 4.0F, "drops fall at the wrong speed");
    for (const auto& d : grow("cave:stalagmites", with(plain, {{"straws", "0"}, {"icicles", "0"}, {"stalactites", "0"}, {"draperies", "0"}, {"pools", "0"}})).drips) check(d.hidden, "a drop hangs in the open air");
    // A wet cave with the drops turned off still wears its film
    { const auto soaked = grow("cave:chamber", with(plain, {{"drips", "0"}, {"wet", "1"}})); std::size_t film = 0; for (const auto& v : soaked.levels.front().vertices) film += v.shade >> 24U > 20U ? 1U : 0U; check(soaked.drips.empty() && film > 50U, "no wet film without drops: " + std::to_string(film)); }
    // Cubes: a drop leaves the lowest and lands on the highest
    std::string why; constexpr float side = 0.03F; const auto cubes = voxelize_plant(a, side, 5U, &why); PlantAsset built; check(cubes && plant_of_voxels(a, *cubes, built, &why), "a dripping cave as voxels: " + why); check(built.drips.size() * 2U > a.drips.size(), "only " + std::to_string(built.drips.size()) + " places drip as voxels"); std::size_t wrong = 0;
    if (cubes) for (const PlantDrip& d : built.drips) { const auto cell = [&](float y) { return Int3{static_cast<std::int32_t>(std::floor(d.tip.x / side)), static_cast<std::int32_t>(std::floor(y / side)), static_cast<std::int32_t>(std::floor(d.tip.z / side))}; }; const auto& o = cubes->object; wrong += !o.occupied_at(cell(d.tip.y + 0.4F * side)) || o.occupied_at(cell(d.tip.y - 0.4F * side)) || (!d.pool && !o.occupied_at(cell(d.land - 0.4F * side))) ? 1U : 0U; } check(wrong == 0U, std::to_string(wrong) + " drops leave or meet no cube");
    // A hidden drop, from above the roof, lands through it on what stands below, not on the roof
    { const PlantAsset posts = grow("cave:stalagmites", with(plain, {{"straws", "0"}, {"icicles", "0"}, {"stalactites", "0"}, {"draperies", "0"}, {"pools", "0"}})); const auto pcubes = voxelize_plant(posts, side, 5U, &why); PlantAsset pbuilt; check(pcubes && plant_of_voxels(posts, *pcubes, pbuilt, &why), "stalagmites as voxels: " + why); std::size_t through = 0;
      if (pcubes) for (const PlantDrip& d : pbuilt.drips) { const auto cell = [&](float y) { return Int3{static_cast<std::int32_t>(std::floor(d.tip.x / side)), static_cast<std::int32_t>(std::floor(y / side)), static_cast<std::int32_t>(std::floor(d.tip.z / side))}; }; through += d.hidden && pcubes->object.occupied_at(cell(d.land - 0.4F * side)) && !pcubes->object.occupied_at(cell(d.land + 0.4F * side)) ? 1U : 0U; }
      check(!posts.drips.empty() && through * 2U > posts.drips.size(), "only " + std::to_string(through) + " of " + std::to_string(posts.drips.size()) + " hidden drops land through the roof as voxels"); }
    // Places in rock and in ice
    const Set tiny{{"map", "128"}, {"detail", "0.4"}, {"width", "2.4"}, {"tall", "1.6"}, {"deep", "2.4"}, {"boulders", "4"}, {"rubble", "12"}, {"cliff", "4.6"}, {"hill", "2.8"}, {"sill", "0.2"}, {"holes", "0"}, {"clumps", "0"}, {"fringe", "8"}, {"drips", "1"}, {"stalactites", "8"}, {"stalagmites", "4"}, {"straws", "20"}}; const PlantAsset m = grow("cave:mouth", tiny); held = 0; for (const PlantDrip& d : m.drips) held += m.inside({d.tip.x, d.tip.y + 0.03F, d.tip.z}).air ? 0U : 1U; check(m.drips.size() > 12U && held * 10U > m.drips.size() * 7U, "the mouth drips at " + std::to_string(held) + " of " + std::to_string(m.drips.size()) + " tips");
    const PlantAsset ice = grow("cave:ice-mouth", {{"map", "128"}, {"detail", "0.3"}, {"drips", "1"}}); check(!ice.drips.empty(), "icicles do not drip");
}
float plant_depth(const PlantAsset& a) { return std::max(0.0F, -a.minimum.z); }
// Places in rock: mouths in a cliff, a lava tube, a hall with a stream, a room of selenite
void hollows(bool dials) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const Set tiny{{"map", "128"}, {"detail", "0.3"}, {"width", "2.4"}, {"tall", "1.6"}, {"deep", "2.4"}, {"boulders", "4"}, {"rubble", "20"}}, mouth = with(tiny, {{"cliff", "4.6"}, {"hill", "2.8"}, {"sill", "0.2"}, {"holes", "3"}, {"clumps", "20"}, {"fringe", "4"}});
    const Set tube = with(tiny, {{"deep", "8"}, {"width", "3"}, {"tall", "2"}}), hall = with(tiny, {{"width", "12"}, {"tall", "7"}, {"deep", "16"}}), room = with(tiny, {{"width", "4"}, {"tall", "2.4"}, {"deep", "4"}, {"beams", "6"}, {"blades", "20"}});
    if (dials) {
        changes("cave:mouth", mouth, {{"size", "0.5"}, {"detail", "0.25"}, {"smooth", "2"}, {"width", "2"}, {"tall", "1.3"}, {"deep", "3"}, {"cliff", "5"}, {"hill", "3.2"}, {"sill", "0.5"}, {"lean", "0.4"}, {"holes", "0"}, {"doors", "3"}, {"rift", "1"}, {"rough", "0.2"}, {"ledges", "2"}, {"pits", "0"}, {"ribs", "3"}, {"bands", "2"}, {"scallops", "3"}, {"fringe", "0"}, {"clumps", "0"}, {"clump_size", "3"}, {"boulders", "0"}, {"rubble", "0"}, {"rubble_size", "2"}, {"streaks", "0"}, {"white", "1.5"}, {"stain", "0"}, {"soot", "1"}, {"dust", "0"}, {"wet", "1"}, {"glow", "3"}, {"rock_color", "#3366aa"}, {"rock_color2", "#3366aa"}, {"inner_color", "#3366aa"}, {"inner_color2", "#3366aa"}, {"streak_color", "#3366aa"}, {"dirt_color", "#3366aa"}});
        changes("cave:lavatube", tube, {{"skylight", "0"}, {"bend", "-2"}, {"heap", "0"}, {"crusts", "0"}, {"crust_color", "#3366aa"}}); changes("cave:cavern", hall, {{"stream", "0"}, {"skylight", "0.3"}}); const auto clear_ = [&](const char* name, const Set& plain, const char* dial, const char* value) {
            const PlantAsset a = grow(name, plain), b = grow(name, with(plain, {{dial, value}})); check(a.crystals && b.crystals, std::string(name) + ": nothing clear with " + dial); if (!a.crystals || !b.crystals) return; const auto &x = *a.crystals->scene, &y = *b.crystals->scene; bool same_ = x.crystals.size() == y.crystals.size();
            for (std::size_t i = 0; same_ && i < x.crystals.size(); ++i) same_ = std::memcmp(&x.crystals[i].lo, &y.crystals[i].lo, sizeof(x.crystals[i].lo)) == 0 && std::memcmp(&x.crystals[i].hi, &y.crystals[i].hi, sizeof(x.crystals[i].hi)) == 0;
            const auto &m = x.materials.front(), &o = y.materials.front(); same_ = same_ && std::memcmp(&m.absorb_a, &o.absorb_a, sizeof(m.absorb_a)) == 0 && std::memcmp(&m.cloud, &o.cloud, sizeof(m.cloud)) == 0 && m.roughness == o.roughness && m.sparkle == o.sparkle; check(!same_, std::string(name) + ": " + dial + " changes nothing"); };
        for (const auto& [dial, value] : {std::pair{"murk", "1"}, {"ripples", "1"}, {"water_color", "#3366aa"}}) clear_("cave:cavern", hall, dial, value);
        for (const auto& [dial, value] : {std::pair{"beams", "12"}, {"beam_size", "0.4"}, {"blades", "0"}, {"blade_size", "2"}, {"milk", "1"}, {"notches", "0"}, {"spread", "0"}, {"crystal_color", "#3366aa"}}) clear_("cave:selenite", room, dial, value);
        return;
    }
    for (const char* kind : {"mouth", "niches", "overhang", "shelter", "alcove", "rift", "window"}) { const std::string name = std::string("cave:") + kind; const PlantAsset a = grow(name, mouth); check(sound(a, name) && a.materials.size() == 4U && !a.crystals, name + " is broken"); check(same(a, grow(name, mouth)), name + " comes out differently"); }
    const auto forms = [](const std::string& name, const Set& plain, float voxel) { const PlantAsset a = grow(name, plain); if (!sound(a, name)) return a; std::string why; const auto cubes = voxelize_plant(a, voxel, 7U, &why); check(cubes.has_value(), name + " as voxels: " + why); PlantAsset built; if (cubes) check(plant_of_voxels(a, *cubes, built, &why) && sound(built, name + " (voxels)") && built.materials.front().gathered, name + " drawn as voxels: " + why);
        const auto inner = [&](const PlantAsset& p) { double sum = 0.0; std::size_t n = 0; for (const auto& v : p.levels.front().vertices) if (v.z < -0.25F * plant_depth(a) && v.y > 0.1F * a.heightMeters && v.y < 0.6F * a.heightMeters) { sum += static_cast<double>(v.shade & 255U); ++n; } return n == 0U ? 0.0 : sum / static_cast<double>(n); };
        if (cubes) { const double smooth = inner(a), square = inner(built); check(square > 0.6 * smooth && square < 1.5 * smooth, name + ": light inside is " + std::to_string(smooth) + " as polygons but " + std::to_string(square) + " as voxels"); } check(!plant_to_polygons(a, 1U, 9U).indices.empty(), name + " as polygons"); return a; };
    const PlantAsset m = forms("cave:mouth", with(mouth, {{"solid", "50"}}), 0.05F); check(m.inside && m.inside({0.0F, 1.1F, -1.4F}).air && !m.inside({0.0F, 2.2F, -1.4F}).air, "the mouth is no hole in the rock"); forms("cave:lavatube", tube, 0.06F); check(!grow("cave:cavern", with(hall, {{"stream", "0"}})).crystals, "water in a dry hall");
    const PlantAsset h = forms("cave:cavern", hall, 0.12F), r = forms("cave:selenite", room, 0.06F); check(h.crystals && h.crystals->keep && h.crystals->scene->crystals.size() == 1U, "no stream in the hall"); check(r.crystals && !r.crystals->keep && r.crystals->scene->crystals.size() > 40U, "no selenite in the room"); if (!h.crystals || !r.crystals) return;
    for (const PlantAsset* p : {&h, &r}) { const auto sheet = crystals_to_polygons(*p->crystals, 1U); check(sheet && !sheet->indices.empty(), p->species + ": clear things as polygons"); const auto cubes = crystals_to_voxels(*p->crystals, 0.05F, 2U); check(cubes && cubes->object.occupied_voxel_count() > 200U, p->species + ": clear things as voxels"); }
    // The skin has no holes: an edge that only one triangle uses lies on the border of the piece
    const PlantAsset bare = grow("cave:mouth", with(mouth, {{"boulders", "0"}, {"rubble", "0"}, {"clumps", "0"}})); const auto& level = bare.levels.front(); const auto at = [&](std::uint32_t i) { const auto& v = level.vertices[i]; const auto c = [](float x) { return static_cast<std::int64_t>(std::llround(x * 20000.0F)); }; return std::array<std::int64_t, 3>{c(v.x), c(v.y), c(v.z)}; };
    std::map<std::array<std::array<std::int64_t, 3>, 2>, int> edges; for (std::size_t t = 0; t < level.indices.size(); t += 3U) for (std::size_t k = 0; k < 3U; ++k) { auto a = at(level.indices[t + k]), b = at(level.indices[t + (k + 1U) % 3U]); if (b < a) std::swap(a, b); ++edges[{a, b}]; }
    std::size_t torn = 0, border = 0; for (const auto& [e, n] : edges) if (n == 1) { const float x = static_cast<float>(e[0][0]) / 20000.0F, y = static_cast<float>(e[0][1]) / 20000.0F, z = static_cast<float>(e[0][2]) / 20000.0F, near = 0.4F; const bool edge = x < bare.minimum.x + near || x > bare.maximum.x - near || y < bare.minimum.y + near || y > bare.maximum.y - near || z < bare.minimum.z + near || z > bare.maximum.z - near; (edge ? border : torn) += 1U; }
    check(torn == 0U && border > 0U, "the rock has " + std::to_string(torn) + " torn edges");
}
// Caves in the rock of the cliffs, with ore, pockets, stones and dripstone from the other makers
void caveRocks(bool dials) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const Set tiny{{"map", "128"}, {"detail", "0.4"}, {"width", "2.4"}, {"tall", "1.6"}, {"deep", "2.4"}, {"boulders", "4"}, {"rubble", "12"}, {"cliff", "4.6"}, {"hill", "2.8"}, {"sill", "0.2"}, {"holes", "0"}, {"clumps", "0"}, {"fringe", "0"}};
    if (dials) {
        changes("cave:mouth", with(tiny, {{"rock", "shale"}}), {{"rock_bed", "0.5"}, {"rock_dip", "70"}, {"rock_dip_face", "80"}, {"rock_skew", "0"}, {"rock_blocks", "2"}, {"rock_worn", "1"}, {"rock_color", "#3366aa"}, {"rock_color2", "#3366aa"}});
        changes("cave:mouth", with(tiny, {{"stalactites", "8"}, {"stalagmites", "4"}, {"straws", "20"}, {"draperies", "2"}, {"columns", "2"}}), {{"stalactites", "0"}, {"stalagmites", "0"}, {"straws", "0"}, {"draperies", "0"}, {"columns", "0"}, {"drip_size", "0.5"}, {"drip_color", "#3366aa"}, {"drip_color2", "#3366aa"}});
        changes("cave:mouth", with(tiny, {{"ore", "galena"}}), {{"ore_x", "0.2"}, {"ore_y", "0.4"}, {"ore_width", "0.6"}, {"ore_dip", "10"}, {"ore_rich", "1"}}); return;
    }
    const auto edges = [](const PlantAsset& a, const std::string& name) { // an edge that only one triangle uses lies on the border of the piece
        const auto& l = a.levels.front(); const auto at = [&](std::uint32_t i) { const auto& v = l.vertices[i]; const auto c = [](float x) { return static_cast<std::int64_t>(std::llround(x * 20000.0F)); }; return std::array<std::int64_t, 3>{c(v.x), c(v.y), c(v.z)}; }; std::map<std::array<std::array<std::int64_t, 3>, 2>, int> all;
        for (std::size_t t = 0; t < l.indices.size(); t += 3U) for (std::size_t k = 0; k < 3U; ++k) { auto p = at(l.indices[t + k]), q = at(l.indices[t + (k + 1U) % 3U]); if (q < p) std::swap(p, q); ++all[{p, q}]; } std::size_t torn = 0;
        for (const auto& [e, n] : all) if (n == 1) { const float x = static_cast<float>(e[0][0]) / 20000.0F, y = static_cast<float>(e[0][1]) / 20000.0F, z = static_cast<float>(e[0][2]) / 20000.0F, near = 0.4F; torn += x < a.minimum.x + near || x > a.maximum.x - near || y < a.minimum.y + near || y > a.maximum.y - near || z < a.minimum.z + near || z > a.maximum.z - near ? 0U : 1U; }
        check(torn == 0U, name + " has " + std::to_string(torn) + " torn edges"); };
    const PlantAsset plain = grow("cave:mouth", tiny);
    for (const char* rock : {"flysch", "turbidite", "shale", "slate", "chevron", "folded", "strata", "sandstone", "limestone", "undercut", "schist", "granite", "columns", "columns-tilted", "columns-lying", "columns-fan"}) {
        const Set own = with(tiny, {{"rock", rock}, {"boulders", "0"}, {"rubble", "0"}}); const std::string name = std::string("cave:mouth rock=") + rock; const PlantAsset a = grow("cave:mouth", own); if (!sound(a, name)) continue; check(a.materials.size() == 5U && !same(a, plain), name + " is no rock of its own"); check(same(a, grow("cave:mouth", own)), name + " comes out differently"); edges(a, name);
        check(a.inside && a.inside({0.0F, 1.1F, -1.0F}).air && !a.inside({0.0F, 2.5F, -1.6F}).air, name + ": no hole in the rock");
        // Voxels and polygons follow one field: just outside the skin is air, just inside is rock (5 cm, less than the thinnest bed)
        std::size_t right = 0, asked = 0; const auto& l = a.levels.front(); for (std::size_t i = 0; i < l.vertices.size(); i += 37U) { const auto& v = l.vertices[i]; const auto part = [&](unsigned k) { return static_cast<float>(static_cast<std::int16_t>(static_cast<std::uint16_t>(v.normal >> (16U * k) & 0xFFFFU))) / 32767.0F; }; float a0 = part(0U), a1 = part(1U); const float a2 = 1.0F - std::abs(a0) - std::abs(a1); if (a2 < 0.0F) { const float s = a0, r = a1; a0 = (1.0F - std::abs(r)) * (s >= 0.0F ? 1.0F : -1.0F); a1 = (1.0F - std::abs(s)) * (r >= 0.0F ? 1.0F : -1.0F); } const float whole = std::sqrt(a0 * a0 + a1 * a1 + a2 * a2); const Float3 n{a0 / whole, a1 / whole, a2 / whole}, out{v.x + 0.05F * n.x, v.y + 0.05F * n.y, v.z + 0.05F * n.z}, in{v.x - 0.05F * n.x, v.y - 0.05F * n.y, v.z - 0.05F * n.z}; if (v.y < 0.6F || v.z > 0.0F) continue; ++asked; right += a.inside(out).air && !a.inside(in).air ? 1U : 0U; } check(asked > 50U && 100U * right > 80U * asked, name + ": the skin is off the rock at " + std::to_string(asked - right) + " of " + std::to_string(asked) + " points");
    }
    const auto voxels = [](const PlantAsset& a, const std::string& name) { std::string why; const auto cubes = voxelize_plant(a, 0.06F, 7U, &why); PlantAsset built; check(cubes && plant_of_voxels(a, *cubes, built, &why) && sound(built, name + " (voxels)"), name + " as voxels: " + why); check(!plant_to_polygons(a, 1U, 9U).indices.empty(), name + " as polygons"); };
    voxels(grow("cave:mouth", with(tiny, {{"rock", "shale"}})), "shale");
    const auto used = [](const PlantAsset& a, std::size_t from) { std::size_t n = 0; for (const auto& s : a.levels.front().draws) if (s.material >= from) n += s.indexCount; return n; };
    { const PlantAsset a = grow("cave:mouth", with(tiny, {{"rock", "granite"}, {"ore", "gold_in_quartz"}})); check(sound(a, "ore in a cave") && used(a, 5U) > 300U, "no ore in the cave"); voxels(a, "ore in a cave"); check(sound(grow("cave:mouth", with(tiny, {{"ore", "galena"}})), "ore in plain rock"), "no ore in plain rock"); }
    { const PlantAsset a = grow("cave:mouth", with(tiny, {{"pocket", "0.7"}, {"lining", "quartz"}, {"pocket_y", "0.5"}})); check(sound(a, "a pocket in a cave") && a.crystals && a.crystals->scene->crystals.size() > 20U, "no crystals in the pocket"); }
    { const auto quartz = [](const PlantAsset& a) { std::size_t n = 0; if (a.crystals) for (const auto& c : a.crystals->scene->crystals) if (a.crystals->scene->materials[c.material].name.find("quartz") != std::string::npos) ++n; return n; };
      const PlantAsset wet = grow("cave:cavern", with(tiny, {{"ore", "gold_in_quartz"}, {"stream", "1"}})); check(sound(wet, "ore by a stream") && quartz(wet) > 0U, "the quartz of the ore is lost by the stream");
      const PlantAsset beams = grow("cave:selenite", with(tiny, {{"ore", "gold_in_quartz"}, {"beams", "2"}, {"blades", "0"}})); check(sound(beams, "ore among beams") && quartz(beams) > 0U, "the quartz of the ore is lost among the beams"); }
    { const PlantAsset a = grow("cave:mouth", with(tiny, {{"stone", "granite"}, {"boulders", "8"}})); check(sound(a, "stones in a cave") && a.materials.size() == 7U && used(a, 4U) > 300U, "no stones of granite"); }
    { const PlantAsset a = grow("cave:mouth", with(tiny, {{"stalactites", "10"}, {"stalagmites", "4"}, {"straws", "20"}, {"draperies", "2"}, {"columns", "1"}})); check(sound(a, "dripstone in a cave") && used(a, 4U) > 1000U, "no dripstone"); voxels(a, "dripstone in a cave"); }
    refuses("cave:mouth", with(tiny, {{"rock", "cheese"}}), "cheese"); refuses("cave:mouth", with(tiny, {{"rock", "shale"}, {"rock_width", "3"}}), "rock_width"); refuses("cave:mouth", with(tiny, {{"rock", "shale"}, {"rock_bed", "99"}}), "rock_bed"); refuses("cave:mouth", with(tiny, {{"rock", "shale"}, {"rock_nonsense", "1"}}), "rock_nonsense"); refuses("cave:mouth", with(tiny, {{"ore", "cheese"}}), "cheese"); refuses("cave:mouth", with(tiny, {{"lining", "feldspar"}, {"pocket", "0.5"}}), "calcite");
}
// One of `parts` shares of the slabs: the same twice, other seeds differ, and no two stones share a map
void every_slab(std::size_t part, std::size_t parts) {
    const std::map<std::string, std::string> small{{"map", "128"}}; std::vector<std::vector<std::uint8_t>> seen; std::size_t n = 0U, mine = 0U;
    for (const auto& s : plant_species()) {
        if (!s.name.starts_with("slab:")) continue;
        const PlantAsset a = grow(s.name, small); const bool ok = sound(a, s.name); if (ok) { const auto& own = a.materials.front().baseColor.texels; check(std::find(seen.begin(), seen.end(), own) == seen.end(), s.name + " looks like another stone"); seen.push_back(own); }
        if (n++ % parts != part) continue;
        ++mine; check(ok && same(a, grow(s.name, small)), s.name + " comes out differently"); check(!same(a, grow(s.name, small, 2U)), s.name + ": another seed gives the same slab");
    }
    check(n > 25U && mine > 0U, "the list of slabs is short");
}
// Marble: broken and pressed pieces, veins that fork, nets of cracks and mist, in the same places as granite
void marbles(bool dials) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const Set small{{"map", "192"}, {"width", "1.6"}, {"tall", "0.9"}};
    if (dials) {
        changes("slab:viola-breccia", small, {{"broken", "0.2"}, {"piece_size", "0.4"}, {"paste", "3"}, {"squeeze", "4"}, {"rounded", "0"}, {"ragged", "3"}, {"halo", "0"}, {"paste_color", "#3366aa"}, {"paste_color2", "#3366aa"}, {"piece_color", "#3366aa"}, {"piece_color2", "#3366aa"}, {"pattern_size", "2"}, {"angle", "80"}});
        changes("slab:viola-breccia", {{"map", "256"}, {"width", "0.5"}, {"tall", "0.3"}, {"pattern_size", "4"}}, {{"chips", "0"}}); // crumbs are too small to see on a whole slab
        changes("slab:viola-stretched", small, {{"seams", "0"}, {"seam_color", "#aa3333"}, {"hearts", "1"}, {"vein_color", "#3366aa"}, {"lightness", "0.5"}, {"saturation", "0"}, {"contrast", "2"}});
        changes("slab:lilac-marble", small, {{"vein_amount", "0"}, {"vein_size", "3"}, {"vein_color", "#aa3333"}, {"branches", "0"}, {"haze", "0"}, {"fine_cracks", "0"}, {"mist", "0"}, {"mist_color", "#3366aa"}, {"fold", "2"}, {"swirl", "2"}, {"crackle", "1"}}); return;
    }
    both_forms("slab:viola-breccia", 0.03F, small); both_forms("slab:carrara", 0.03F, with(small, {{"thick", "0.4"}, {"finish", "split"}, {"beams", "0"}})); both_forms("stone:invisible-grey", 0.03F, {{"map", "192"}});
    const Set wall{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}; const PlantAsset plain = grow("cliff:granite", wall), white = grow("cliff:granite", with(wall, {{"marble", "carrara"}})); check(sound(white, "marble cliff") && !same(plain, white), "marble=carrara changes nothing");
    check(same(white, grow("cliff:granite", with(wall, {{"granite", "carrara"}}))), "marble= and granite= differ"); check(!same(white, grow("cliff:granite", with(wall, {{"marble", "carrara"}, {"marble_vein_size", "4"}}))), "marble_vein_size changes nothing"); both_forms("cliff:granite", 0.06F, with(wall, {{"marble", "forest-green"}}));
    { const Set tiny{{"map", "128"}, {"detail", "0.4"}}; check(sound(grow("cave:mouth", with(tiny, {{"rock", "granite"}, {"rock_marble", "plum-storm"}})), "marble cave"), "no cave in marble"); }
    refuses("cliff:granite", with(wall, {{"marble", "cheese"}}), "cheese"); refuses("cliff:granite", with(wall, {{"marble", "carrara"}, {"marble_nonsense", "1"}}), "marble_nonsense"); refuses("slab:carrara", with(small, {{"broken", "9"}}), "broken"); refuses("slab:carrara", with(small, {{"mist_color", "blueish"}}), "mist_color");
}
// Granite and quartz: slabs, boulders, cliffs and caves cut from one stone
void slabs(bool dials) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; }; const Set small{{"map", "128"}};
    if (dials) {
        changes("slab:giant-feldspar", small, {{"width", "2"}, {"tall", "1"}, {"thick", "0.2"}, {"lean", "20"}, {"corner", "0.3"}, {"shine", "0.2"}, {"beams", "0"}, {"finish", "split"}, {"edges", "sawn"}, {"pattern_size", "2"}, {"grain", "4"}, {"angle", "80"}, {"vein_amount", "0"}, {"rust", "0"}, {"blades", "0"}, {"runes", "0"}, {"needles", "0"}, {"contrast", "2"}, {"saturation", "0"}, {"lightness", "0.6"}, {"light_color", "#3366aa"}, {"dark_color", "#aa3333"}, {"rust_color", "#3366aa"}});
        changes("slab:folded-grey", small, {{"fold", "0"}, {"crumple", "0"}, {"swirl", "1"}, {"second", "0"}, {"third", "0"}, {"second_color", "#3366aa"}});
        changes("slab:cracked-white", small, {{"vein_amount", "0"}, {"vein_size", "3"}, {"vein_color", "#aa3333"}, {"splinters", "0"}, {"crackle", "1"}});
        changes("slab:gneiss", small, {{"band_lines", "0"}, {"clumps", "0"}, {"garnets", "1"}}); return;
    }
    const PlantAsset polished = grow("slab:granite", with(small, {{"thick", "0.2"}})); for (const char* f : {"honed", "leathered", "flamed", "split"}) { const PlantAsset a = grow("slab:granite", with(small, {{"thick", "0.2"}, {"finish", f}})); check(sound(a, f) && !same(a, polished), std::string("finish=") + f + " changes nothing"); }
    both_forms("slab:blue-river", 0.03F, small); both_forms("slab:gneiss", 0.03F, with(small, {{"thick", "0.4"}, {"finish", "split"}, {"beams", "0"}})); both_forms("stone:milky-quartz", 0.03F, small); both_forms("cliff:schist", 0.06F, with(small, {{"width", "2.5"}, {"tall", "2"}, {"granite", "pink-gneiss"}}));
    // The same stone in cliffs and caves
    const Set wall{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}; const PlantAsset own = grow("cliff:granite", wall); for (const char* g : {"plain", "blue-cloud", "black-vein-white", "gneiss"}) { const PlantAsset a = grow("cliff:granite", with(wall, {{"granite", g}})); check(sound(a, g) && !same(a, own), std::string("a cliff of ") + g + " looks like plain granite"); } check(same(own, grow("cliff:granite", with(wall, {{"granite", "granite"}}))), "a granite cliff is not made of granite");
    changes("cliff:granite", with(wall, {{"granite", "folded-grey"}}), {{"granite_pattern_size", "3"}, {"granite_fold", "0"}, {"granite_light_color", "#3366aa"}, {"rock_color", "#3366aa"}, {"rock_color2", "#3366aa"}});
    // A map that repeats has no seam: the last row and column go on in the first
    { const PlantAsset a = grow("cliff:granite", with(wall, {{"map", "512"}, {"granite", "granite"}})); const auto& m = a.materials.front().baseColor; const std::size_t n = 512U; const auto at = [&](std::size_t x, std::size_t y) { return static_cast<int>(m.texels[4U * (y * n + x) + 1U]); }; double edge = 0.0, inner = 0.0; for (std::size_t i = 0; i < n; ++i) { edge += std::abs(at(0U, i) - at(n - 1U, i)) + std::abs(at(i, 0U) - at(i, n - 1U)); inner += std::abs(at(200U, i) - at(201U, i)) + std::abs(at(i, 300U) - at(i, 301U)); } check(m.texels.size() >= 4U * n * n && edge < 1.6 * inner, "the map of a granite cliff has a seam: " + std::to_string(edge) + " against " + std::to_string(inner)); }
    refuses("slab:cheese", small, "cheese"); refuses("slab:granite", with(small, {{"finish", "wet"}}), "finish"); refuses("slab:granite", with(small, {{"edges", "wet"}}), "edges"); refuses("slab:granite", with(small, {{"grain", "99"}}), "grain"); refuses("slab:granite", with(small, {{"nonsense", "1"}}), "nonsense");
    refuses("cliff:granite", with(wall, {{"granite", "cheese"}}), "cheese"); refuses("cliff:granite", with(wall, {{"granite_nonsense", "1"}}), "granite_nonsense"); refuses("cliff:granite", with(wall, {{"granite_fold", "99"}}), "granite_fold");
}
// Great faces: one skin of rock with arches, corners, ribs, sheets and splinters, streaks down it and plants on it
void walls(const std::string& part) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; }; const Set small{{"map", "128"}, {"width", "5"}, {"tall", "4"}, {"detail", "0.35"}, {"plants", "0"}, {"top_plants", "0"}};
    if (part != "walls") { // a face with all of it, so that every dial has something to change
        const Set all = with(small, {{"arches", "2"}, {"arch_size", "3"}, {"pillars", "1"}, {"pillar_size", "1"}, {"ribs", "0.5"}, {"rib_size", "1"}, {"sheets", "0.5"}, {"splinters", "0.4"}, {"net", "0.5"}, {"foot", "0.4"}, {"spots", "0.5"}, {"rust", "0.5"}, {"gold", "0.5"}, {"round", "0.4"}});
        if (part == "wall-dials") changes("cliff:big-wall", all, {{"width", "6"}, {"tall", "5"}, {"deep", "4"}, {"lean", "0.6"}, {"round", "1"}, {"slope", "-1"}, {"ragged", "0.7"}, {"edge", "0.1"}, {"bays", "0"}, {"foot", "1"}, {"buttress", "0"}, {"buttress_size", "1"}, {"gullies", "2"}, {"corners", "0"}, {"corner_size", "0.6"}, {"arches", "0"}, {"arch_size", "1"}, {"shells", "1"}, {"shell_thick", "0.5"}, {"pillars", "3"}, {"pillar_size", "2"}, {"ribs", "0"}, {"rib_size", "2"}, {"rib_tops", "1"}, {"joints", "0"}, {"detail", "0.5"}});
        else changes("cliff:big-wall", all, {{"sheets", "0"}, {"sheet_size", "0.3"}, {"sheet_dip", "30"}, {"waves", "0"}, {"splinters", "0"}, {"splinter_size", "0.4"}, {"splinter_angle", "20"}, {"cracks", "1"}, {"crack_size", "0.7"}, {"net", "0"}, {"scars", "0"}, {"rough", "3"}, {"streaks", "0"}, {"streak_size", "0.9"}, {"white", "0"}, {"rust", "0"}, {"gold", "0"}, {"grey", "0"}, {"crust", "0"}, {"spots", "0"}, {"soil", "0"}, {"streak_color", "#3366aa"}, {"gold_color", "#3366aa"}, {"rust_color", "#3366aa"}, {"grey_color", "#3366aa"}, {"spot_color", "#3366aa"}, {"soil_color", "#3366aa"}, {"granite", "red-granite"}});
        return;
    }
    const std::vector<std::string> names{"big-wall", "striped-wall", "golden-wall", "sheeted-face", "ribs", "headland", "cracked-face", "shattered-ridge", "roofed-face"}; PlantAsset before; for (const std::string& n : names) { const PlantAsset a = grow("cliff:" + n, small); check(sound(a, n) && a.materials.size() == 3U && !same(a, before), n + " is like the wall before it"); check(same(a, grow("cliff:" + n, small)), n + " is not the same twice"); check(!same(a, grow("cliff:" + n, small, 5U)), n + ": another seed changes nothing"); before = a; }
    { // rock hangs over below an arch, which a height map cannot do, and it stands in the ground
        const PlantAsset a = grow("cliff:big-wall", with(small, {{"width", "12"}, {"tall", "9"}, {"arch_size", "6"}, {"shell_thick", "0.4"}, {"detail", "0.6"}})); std::size_t over = 0; float low = 9.0F; const auto& l = a.levels.front(); for (const auto& v : l.vertices) low = std::min(low, v.y); for (std::size_t i = 0; i + 2U < l.indices.size(); i += 3U) { const auto &p = l.vertices[l.indices[i]], &q = l.vertices[l.indices[i + 1U]], &s = l.vertices[l.indices[i + 2U]]; const float ax = q.x - p.x, ay = q.y - p.y, az = q.z - p.z, bx = s.x - p.x, by = s.y - p.y, bz = s.z - p.z, x = ay * bz - az * by, y = az * bx - ax * bz, z = ax * by - ay * bx; over += y < -0.35F * std::sqrt(x * x + y * y + z * z) ? 1U : 0U; } check(over > 60U, "no roofs under the arches: " + std::to_string(over)); check(low < 0.0F, "the wall floats"); }
    { // plants stand on it and bring their own materials
        const PlantAsset bare = grow("cliff:sheeted-face", small), green = grow("cliff:sheeted-face", with(small, {{"plants", "8"}, {"plant", "Blue Fescue@0.3"}, {"top_plants", "3"}, {"top_plant", "Blue Fescue@0.4"}})); check(sound(green, "a wall with grass") && green.materials.size() > bare.materials.size(), "no grass grows on the wall"); std::size_t own = 0; for (const auto& d : green.levels.front().draws) own += d.material >= 3U ? d.indexCount : 0U; check(own > 150U, "the grass has no blades: " + std::to_string(own)); check(!same(green, grow("cliff:sheeted-face", with(small, {{"plants", "16"}, {"plant", "Blue Fescue@0.3"}, {"top_plants", "3"}, {"top_plant", "Blue Fescue@0.4"}}))), "more plants change nothing"); }
    { // as voxels too the few green ones among many of stone stay green
        const PlantAsset a = grow("cliff:sheeted-face", with(small, {{"width", "8"}, {"tall", "6"}, {"top_plants", "1"}, {"top_plant", "Common Box@0.7"}, {"detail", "0.6"}})); std::string why; const auto v = voxelize_plant(a, 0.07F, 3U, &why); check(v.has_value(), "a wall with a bush as voxels: " + why); bool green = false; if (v) for (const auto& m : v->materials) green = green || (m.name.starts_with("leaf") && m.baseColor.y > 1.15F * m.baseColor.x); check(green, "the bush on a voxel wall is not green"); }
    both_forms("cliff:cracked-face", 0.08F, small); both_forms("cliff:ribs", 0.08F, small); refuses("cliff:ribs", with(small, {{"granite", "plain"}}), "needs a stone"); refuses("cliff:ribs", with(small, {{"plants", "3"}, {"plant", "Nothing At All"}}), "Nothing At All"); refuses("cliff:ribs", with(small, {{"plants", "3"}, {"plant", "cliff:ribs"}}), "cannot grow on a cliff"); refuses("cliff:ribs", with(small, {{"ribz", "1"}}), "ribz"); refuses("cliff:ribs", with(small, {{"ribs", "9"}}), "ribs must be"); refuses("cliff:ribs", with(small, {{"pocket", "0.5"}}), "pocket"); refuses("cave:mouth", {{"map", "128"}, {"rock", "big-wall"}}, "no rock is called");
}
// Quarries: a plan of blocks taken out course by course, with runs of water, loose blocks, a pool and plants
void quarries(const std::string& part) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const Set small{{"map", "128"}, {"width", "7"}, {"tall", "5"}, {"deep", "6"}, {"back", "2.5"}, {"left", "0"}, {"right", "0"}, {"block", "1.2"}, {"course", "0.9"}, {"detail", "0.4"}, {"plants", "0"}, {"top_plants", "0"}, {"heap", "6"}, {"heap_size", "0.4"}, {"blocks", "1"}};
    if (part != "quarries") { // one with all of it, so that every dial has something to change
        const Set all = with(small, {{"natural", "0.2"}, {"water", "0.3"}, {"pool", "0.6"}, {"rust", "0.5"}, {"wet", "0.3"}, {"streaks", "1"}, {"brown_streaks", "1"}, {"white", "1"}, {"streak_size", "0.25"}, {"snow", "0.3"}, {"cracks", "0.7"}, {"crack_size", "1.5"}, {"hollow", "0.05"}, {"bend", "0.3"}, {"benches", "1"}, {"bench", "1.2"}, {"broken", "0.3"}, {"soil", "0.6"}, {"grey", "0.5"}});
        if (part == "quarry-dials") changes("quarry:granite-pit", all, {{"width", "8"}, {"deep", "7"}, {"tall", "6"}, {"back", "3.5"}, {"left", "2"}, {"right", "2"}, {"natural", "0"}, {"course", "0.6"}, {"course_loose", "0.9"}, {"block", "0.8"}, {"block_loose", "0"}, {"joined", "1"}, {"shift", "0.8"}, {"setback", "0.3"}, {"uneven", "0.3"}, {"bays", "0"}, {"bay_size", "1.2"}, {"benches", "0"}, {"bench", "0.5"}, {"steps", "1"}, {"pillars", "2"}, {"niches", "1"}, {"hollow", "0"}, {"edge", "0.1"}, {"chips", "0"}, {"rough", "3"}, {"drilled", "0"}, {"broken", "1"}, {"detail", "0.6"}});
        else changes("quarry:granite-pit", all, {{"scratches", "2"}, {"stone_color", "#7389a6"}, {"cracks", "0"}, {"crack_size", "0.6"}, {"crack_angle", "-20"}, {"streaks", "0"}, {"brown_streaks", "0"}, {"white", "0"}, {"rust", "0"}, {"streak_size", "0.9"}, {"streak_long", "0.4"}, {"bend", "0"}, {"wet", "1"}, {"tones", "2"}, {"grey", "0"}, {"lips", "0"}, {"joints", "0"}, {"soil", "0"}, {"snow", "0"}, {"dust", "0"}, {"silt", "0"}, {"water", "0"}, {"pool", "1"}, {"bumps", "0.6"}, {"blocks", "0"}, {"heap", "0"}, {"heap_size", "0.8"}, {"streak_color", "#3366aa"}, {"brown_color", "#3366aa"}, {"rust_color", "#3366aa"}, {"grey_color", "#3366aa"}, {"soil_color", "#3366aa"}, {"silt_color", "#3366aa"}, {"water_color", "#3366aa"}, {"marble", "carrara"}});
        return;
    }
    PlantAsset before; std::size_t n = 0; for (const auto& s : plant_species()) if (s.name.starts_with("quarry:")) { ++n; const PlantAsset a = grow(s.name, small); check(sound(a, s.name) && a.materials.size() == 4U && !same(a, before), s.name + " is like the quarry before it"); check(same(a, grow(s.name, small)), s.name + " is not the same twice"); check(!same(a, grow(s.name, small, 5U)), s.name + ": another seed changes nothing"); before = a; } check(n == 10U, "there are not ten quarries");
    { // cut faces stand upright and lie flat, and the piece is as large as was asked
        const PlantAsset a = grow("quarry:white-marble-pool", with(small, {{"heap", "0"}, {"blocks", "0"}, {"broken", "0"}})); std::size_t square = 0, all = 0; for (const auto& d : a.levels.front().draws) if (d.material < 2U) for (std::uint32_t i = d.firstIndex; i < d.firstIndex + d.indexCount; ++i) { const auto& v = a.levels.front().vertices[a.levels.front().indices[i]]; const auto x = static_cast<float>(static_cast<std::int16_t>(v.normal & 0xFFFFU)) / 32767.0F, y = static_cast<float>(static_cast<std::int16_t>(v.normal >> 16U)) / 32767.0F; ++all; square += std::abs(y) < 0.25F && (std::abs(x) < 0.25F || std::abs(x) > 0.75F) ? 1U : 0U; } check(all > 1000U && square * 10U > all * 7U, "sawn faces are not flat: " + std::to_string(square) + " of " + std::to_string(all));
        check(std::abs(a.maximum.y - 5.0F) < 0.6F && a.maximum.x - a.minimum.x < 7.6F && a.maximum.x - a.minimum.x > 6.6F, "a quarry has the wrong size"); check(a.crystals != nullptr && a.sunk > 0.5F, "the pool is dry"); }
    check(grow("quarry:granite-pit", with(small, {{"water", "0"}})).crystals == nullptr, "a dry quarry has water");
    { const PlantAsset bare = grow("quarry:granite-pit", small), green = grow("quarry:granite-pit", with(small, {{"plants", "8"}, {"plant", "Blue Fescue@0.3"}, {"natural", "0.2"}, {"top_plants", "2"}, {"top_plant", "Blue Fescue@0.4"}})); check(sound(green, "a quarry with grass") && green.materials.size() > bare.materials.size(), "no grass grows in the quarry"); std::size_t own = 0; for (const auto& d : green.levels.front().draws) own += d.material >= 4U ? d.indexCount : 0U; check(own > 150U, "the grass has no blades"); }
    both_forms("quarry:white-marble-pool", 0.10F, small); both_forms("quarry:drilled-granite-benches", 0.10F, small); both_forms("quarry:old-granite-quarry", 0.10F, with(small, {{"natural", "0.25"}}));
    refuses("quarry:none", small, "no quarry is called"); refuses("quarry:granite-pit", with(small, {{"cours", "1"}}), "cours"); refuses("quarry:granite-pit", with(small, {{"steps", "9"}}), "steps must be"); refuses("quarry:granite-pit", with(small, {{"marble", "cheese"}}), "cheese"); refuses("quarry:granite-pit", with(small, {{"plants", "3"}, {"plant", "cliff:ribs"}}), "cannot grow in a quarry"); refuses("quarry:granite-pit", {{"map", "128"}, {"width", "120"}, {"deep", "120"}, {"tall", "90"}, {"block", "0.3"}, {"course", "0.2"}}, "too many blocks");
}
// Caves in glaciers and snow: light through the ice, a floor that is not ice, water, and the same light as voxels
void ice(bool dials) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const Set tiny{{"map", "128"}, {"detail", "0.35"}, {"width", "3"}, {"tall", "2.2"}, {"deep", "7"}, {"cliff", "6"}, {"hill", "4"}, {"boulders", "3"}, {"rubble", "12"}, {"chunks", "0"}};
    if (dials) {
        changes("cave:ice-tunnel", tiny, {{"crack", "1"}, {"exit", "0.4"}, {"roof", "1"}, {"thin", "1"}, {"cups", "0"}, {"cup_size", "3"}, {"sag", "2.5"}, {"bubbles", "1"}, {"ash", "1"}, {"cracks", "1"}, {"scratches", "1"}, {"fractures", "1"}, {"inclusions", "1"}, {"frosted", "1"}, {"snow", "1"}, {"frozen", "0"}, {"flutes", "3"}, {"clear", "0.3"}, {"ice_color", "#3366aa"}, {"glow", "0"}, {"bend", "3"}, {"skylight", "3"}, {"rock_color", "#3366aa"}, {"dirt_color", "#3366aa"}});
        changes("cave:ice-mouth", with(tiny, {{"tall", "3"}}), {{"icicles", "0"}, {"lean", "0.6"}, {"hill", "5"}}); return;
    }
    for (const char* kind : {"ice-tunnel", "ice-vault", "ice-slot", "ice-keyhole", "ice-channel", "ice-pool", "ice-mouth", "snow-tunnel", "snow-room"}) {
        const std::string name = std::string("cave:") + kind; const PlantAsset a = grow(name, tiny); check(sound(a, name) && a.materials.size() == 4U, name + " is broken"); check(same(a, grow(name, tiny)), name + " comes out differently"); if (a.levels.empty()) continue;
        std::size_t icy = 0, rest = 0; for (const auto& v : a.levels.front().vertices) ((v.shade >> 12U & 15U) != 0U ? icy : rest) += 1U; check(icy > 200U, name + " has no ice: " + std::to_string(icy));
        // The top byte of an ice vertex is which way its sky lies: neighbours agree, they are not numbered like leaves
        { const PlantLevel& level = a.levels.front(); double apart = 0.0; std::size_t pairs = 0; for (std::uint32_t t = 0; t + 2U < level.indices.size(); t += 3U) for (std::uint32_t k = 1; k < 3U; ++k) { const PlantVertex &x = level.vertices[level.indices[t]], &y = level.vertices[level.indices[t + k]]; if ((x.shade >> 12U & 15U) != 0U && (y.shade >> 12U & 15U) != 0U) { apart += std::abs(static_cast<int>(x.shade >> 24U) - static_cast<int>(y.shade >> 24U)); ++pairs; } } check(pairs > 200U && apart / static_cast<double>(pairs) < 40.0, name + ": the sky direction of the ice is scrambled: " + std::to_string(pairs ? apart / static_cast<double>(pairs) : 0.0)); } check(std::string(kind).starts_with("snow") || rest > 20U, name + " has no floor of stones");
        check((std::string(kind) == "ice-pool") == (a.crystals != nullptr), name + ": water");
        // As cubes it must glow as much: the colour of ice is that of the light in it
        std::string why; PlantAsset built; const auto cubes = voxelize_plant(a, 0.08F, 7U, &why); check(cubes && plant_of_voxels(a, *cubes, built, &why) && sound(built, name + " (voxels)"), name + " as voxels: " + why); if (!cubes || built.levels.empty()) continue; check(std::any_of(cubes->materials.begin(), cubes->materials.end(), [](const auto& m) { return m.name.starts_with("ice "); }), name + ": no voxels of ice");
        std::size_t torn = 0; for (const auto& l : built.levels) for (std::size_t i = 0; i + 3U < l.vertices.size(); i += 4U) { const auto is = [&](std::size_t k) { return (l.vertices[i + k].shade >> 8U) != 0U; }; torn += is(0) != is(1) || is(0) != is(2) || is(0) != is(3) ? 1U : 0U; } check(torn == 0U, name + ": faces of cubes that are half ice, half stone: " + std::to_string(torn));
        const auto light = [](const PlantAsset& p) { double sum = 0.0; std::size_t n = 0; for (const auto& v : p.levels.front().vertices) if ((v.shade >> 12U & 15U) != 0U && v.y > 0.8F) { sum += static_cast<double>((v.color & 255U) + (v.color >> 8U & 255U) + (v.color >> 16U & 255U)); ++n; } return n == 0U ? 0.0 : sum / static_cast<double>(n); }; const double smooth = light(a), square = light(built);
        check(smooth > 1.0 && square > 0.5 * smooth && square < 2.0 * smooth, name + " glows " + std::to_string(smooth) + " as polygons but " + std::to_string(square) + " as voxels");
    }
    // Thin ice lets more light through than thick ice, and thick ice keeps more of the blue
    const auto mean = [&](const char* roof) { std::array<double, 3> c{}; const PlantAsset a = grow("cave:ice-vault", with(tiny, {{"roof", roof}, {"thin", "0"}, {"ash", "0"}, {"bubbles", "0"}, {"frosted", "0"}, {"fractures", "0"}, {"cracks", "0"}})); std::size_t n = 0; for (const auto& v : a.levels.front().vertices) if ((v.shade >> 12U & 15U) != 0U && v.z < -2.0F) { for (std::size_t i = 0; i < 3U; ++i) c[i] += static_cast<double>(v.color >> (8U * i) & 255U); ++n; } for (double& x : c) x /= static_cast<double>(std::max<std::size_t>(n, 1U)); return c; };
    const auto thin = mean("0.4"), thick = mean("8"); check(thin[2] > 1.2 * thick[2], "thick ice is as bright as thin ice"); check(thin[0] / thin[2] > 1.1 * thick[0] / thick[2], "thick ice is not bluer than thin ice");
}
// Ground: squares that fit together, stones and twigs on them, and water that turns dust into mud
// Layered earth: a closed block whose ends fit together, with its layers in the right order all the way through
// In `of` parts that together look at every kind and every dial once
void banks(bool dials, std::size_t part, std::size_t of) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; }; const Set small{{"tall", "0.5"}, {"top", "0.2"}, {"foot", "0.2"}, {"map", "128"}, {"grass_density", "60"}, {"thatch", "0.1"}, {"roots", "0.2"}};
    if (dials) {
        const Dial all[]{{"tall", "0.7"}, {"top", "0.3"}, {"foot", "0.3"}, {"lean", "0.5"}, {"ragged", "0.4"}, {"overhang", "0.3"}, {"runnels", "1"}, {"slump", "0.5"}, {"wash", "1.2"}, {"wavy", "2"}, {"blur", "1.5"}, {"steps", "3"}, {"grass", "0"}, {"grass_height", "0.3"}, {"grass_density", "150"}, {"dry", "1"}, {"thatch", "1"}, {"thatch_length", "0.5"}, {"roots", "1"}, {"root_length", "0.4"}, {"wood", "2"}, {"wood_size", "0.02"}, {"relief", "0.3"}, {"wet", "0.6"}, {"straw_color", "#ffffff"}, {"turf", "turf:lawn"}, {"ground", "red-clay"}, {"rubble", "pebble-bed"}, {"layers", "red-clay:1|sandy-soil:1"}}; std::vector<Dial> mine; for (std::size_t i = part; i < std::size(all); i += of) mine.push_back(all[i]);
        changes_each("bank:meadow-edge", small, mine); if (part + 1U != of) return;
        changes("bank:washed-out-road", with(small, {{"runnels", "1.5"}}), {{"runnel_size", "0.12"}}); changes("bank:washed-out-road", with(small, {{"layers", "shale-bedrock:1"}}), {{"layers", "shale-bedrock:1 {laid=0}"}}); changes("bank:stony-bank", small, {{"plants", "2"}, {"plant", "White Clover@.1"}}); changes("soil:shale-bedrock", {{"size", "0.5"}, {"map", "128"}}, {{"bedrock", "0.2"}, {"slab_size", "0.1"}}); return;
    }
    std::size_t kinds = 0; for (const auto& s : plant_species()) { if (!s.name.starts_with("bank:")) continue; if (kinds++ % of != part) continue; const PlantAsset a = grow(s.name, small); check(sound(a, s.name) && a.square > 0.9F, s.name + " has no width"); } check(kinds >= 12U, "only " + std::to_string(kinds) + " banks"); if (part + 1U != of) return;
    const PlantAsset a = grow("bank:red-clay-cutting", with(small, {{"layers", "peat:0.4 | sandy-soil:0.6 {pebbles=0}"}, {"blur", "0"}, {"wavy", "0"}})); if (a.levels.empty()) return;
    check(same(a, grow("bank:red-clay-cutting", with(small, {{"layers", "peat:0.4 | sandy-soil:0.6 {pebbles=0}"}, {"blur", "0"}, {"wavy", "0"}}))), "a bank comes out differently");
    { // its face begins with the first draw: one row of points after the other, from one end to the other
        const auto& l = a.levels.front(); const auto& v = l.vertices; std::size_t g = 0; while (g < 5000U && v[g].u < 0.99999F) ++g; float worst = 0.0F, low = 9.0F, high = -9.0F; for (std::size_t j = 0; j <= g; ++j) { const auto &p = v[j * (g + 1U)], &q = v[j * (g + 1U) + g]; worst = std::max({worst, std::abs(p.y - q.y), std::abs(p.z - q.z), std::abs(q.x - p.x - a.square)}); low = std::min(low, p.y); high = std::max(high, p.y); } check(g > 50U && worst < 1.0e-4F && high - low > 0.4F, "the ends of a bank do not fit: " + std::to_string(worst) + " m apart");
    }
    if (a.inside) { const auto light = [&](float y) { const Float3 c = a.inside({0.05F, y, -0.1F}).color; return c.x + c.y + c.z; }; check(light(0.45F) < 0.4F * light(0.10F), "layers are in the wrong order"); } else check(false, "a bank is empty inside");
    refuses("bank:cheese", {}, "no bank is called"); refuses("bank:moor-bank", with(small, {{"layers", "cheese:1"}}), "no soil is called"); refuses("bank:moor-bank", with(small, {{"layers", "peat:0"}}), "thickness"); refuses("bank:moor-bank", with(small, {{"layers", "peat:1 {wett=1}"}}), "wett"); refuses("bank:moor-bank", with(small, {{"talll", "1"}}), "talll");
    both_forms("bank:buried-soils", 0.015F, small);
    std::string why; const auto field = load_vegetation("DVE_VEGETATION 1\nfield size=12 seed=1\nplace bank:chalk-down tall=0.5 top=0.2 foot=0.2 map=128 repeat=3 x=0 z=0\n", std::nullopt, &why); check(field && field->instance_count() == 3U, "banks side by side: " + why);
}
void roots() {
    using Set = std::map<std::string, std::string>; std::size_t kinds = 0;
    for (const auto& s : plant_species()) { if (!s.name.starts_with("root:")) continue; ++kinds; const PlantAsset up = grow(s.name), down = grow(s.name, s.name == "root:sprouts" ? Set{{"buried", "1"}, {"shoots", "0"}} : Set{{"buried", "1"}, {"trunk", "0"}}); const bool pit = s.name == "root:windthrow" || s.name == "root:driftwood"; /* a fallen tree lies in its pit */ check(sound(up, s.name) && (pit || up.minimum.y > -0.01F), s.name + " does not stand on the ground"); if (s.name != "root:surface" && s.name != "root:stilts") check(down.minimum.y < -0.05F && down.maximum.y < 0.03F - 0.12F * down.minimum.y, s.name + " grows out of the ground"); } check(kinds >= 20U, "only " + std::to_string(kinds) + " roots");
    changes("root:tree", {{"map", "128"}}, {{"length", "0.8"}, {"radius", "0.02"}, {"count", "4"}, {"level", "0.2"}, {"sink", "2"}, {"wander", "2"}, {"knots", "0"}, {"forks", "1"}, {"orders", "1"}, {"hair", "0"}, {"hair_length", "0.05"}, {"sinkers", "0"}, {"trunk", "0"}, {"size", "0.5"}, {"color", "#ffffff"}, {"color2", "#ffffff"}}); changes("root:mat", {{"map", "128"}}, {{"patch", "0.6"}, {"depth", "0.05"}});
    changes("root:corn", {{"map", "128"}, {"soil", "0.4"}}, {{"soil", "1.2"}, {"soil_color", "#ff0000"}, {"stalk", "0.3"}, {"stalks", "3"}, {"stalk_color", "#ff0000"}, {"stalk_base", "#0000ff"}, {"brace", "3"}, {"sick", "0.8"}, {"droop", "1"}}); changes("root:soybean", {{"map", "128"}}, {{"nodules", "0"}, {"nodule_size", "0.008"}, {"nodule_color", "#ff0000"}}); changes("root:sprouts", {{"map", "128"}}, {{"seeds", "20"}, {"shoots", "0.05"}}); changes("root:strawberry", {{"map", "128"}}, {{"crown", "0.03"}});
    changes("root:washed-out", {{"map", "128"}}, {{"trunk_length", "1"}, {"bark", "birch"}, {"broken", "0"}, {"bleach", "0"}, {"tipped", "1"}});
    for (const char* name : {"Silver Birch", "Dandelion", "turf:lawn", "grass:wheat", "Maize", "Soybean", "Garden Strawberry"}) { // nothing above the ground may change
        const PlantAsset bare = grow(name), rooted = grow(name, {{"roots", "1"}}); if (bare.levels.empty() || rooted.levels.empty()) continue; check(rooted.minimum.y < bare.minimum.y - 0.03F, std::string(name) + " has no roots"); check(std::abs(rooted.heightMeters - bare.heightMeters) < 1.0e-5F && rooted.materials.size() > bare.materials.size() && rooted.levels.front().vertices.size() > bare.levels.front().vertices.size() && std::memcmp(rooted.levels.front().vertices.data(), bare.levels.front().vertices.data(), bare.levels.front().vertices.size() * sizeof(PlantVertex)) == 0, std::string(name) + " changes above the ground when it gets roots");
    }
    refuses("root:cheese", {}, "no root is called"); refuses("Silver Birch", {{"root", "cheese"}}, "no root is called"); refuses("Silver Birch", {{"roots", "9"}}, "roots must be"); refuses("Silver Birch", {{"roots", "1"}, {"root_cheese", "9"}}, "cheese"); both_forms("root:taproot", 0.004F, Set{});
}
void soil(bool dials) {
    using Set = std::map<std::string, std::string>; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; }; const Set small{{"size", "0.5"}, {"map", "128"}};
    if (dials) {
        changes("soil:topsoil", small, {{"size", "0.7"}, {"clay", "1"}, {"sand", "1"}, {"lumps", "0"}, {"bumps", "0.4"}, {"bump_size", "0.2"}, {"crumbs", "0.1"}, {"crumb_size", "0.012"}, {"crust", "1"}, {"clods", "0.6"}, {"clod_size", "0.1"}, {"round", "0"}, {"pebbles", "0.3"}, {"pebble_size", "0.03"}, {"stones", "0.3"}, {"dust", "1"}, {"twigs", "0.8"}, {"twig_size", "0.3"}, {"straw", "0.8"}, {"straw_length", "0.2"}, {"roots", "0.9"}, {"leaves", "0.9"}, {"chips", "0.9"}, {"wet", "0.5"}, {"dried", "1"}, {"tracks", "1"}, {"footprints", "2"}, {"fingers", "2"}, {"combed", "1"}, {"mix", "0.9"}, {"mix_size", "0.1"}, {"tone", "1.5"}, {"rough", "0.5"}, {"color", "#3366aa"}, {"color2", "#3366aa"}, {"stone", "basalt"}});
        changes("soil:flinty-field", with(small, {{"leaves", "0.9"}}), {{"stone_size", "0.12"}, {"buried", "0.9"}, {"leaf_size", "0.1"}, {"leaf", "birch"}}); changes("soil:cracked-clay", small, {{"crack_size", "0.05"}}); changes("soil:woodland-floor", small, {{"twig", "birch"}, {"humus", "1"}, {"wet", "1"}}); return;
    }
    std::size_t kinds = 0; for (const auto& s : plant_species()) { if (!s.name.starts_with("soil:")) continue; ++kinds; const PlantAsset a = grow(s.name, small); check(sound(a, s.name) && std::abs(a.square - 0.5F) < 1.0e-4F, s.name + " is no square"); } check(kinds >= 20U, "only " + std::to_string(kinds) + " soils");
    check(same(grow("soil:red-clay", small), grow("soil:red-clay", small)), "soil comes out differently"); check(!same(grow("soil:red-clay", small, 1U), grow("soil:red-clay", small, 2U)), "a seed gives the same soil");
    { // what one edge does, the edge across does too
        const PlantAsset a = grow("soil:sandy-soil", with(small, {{"bumps", "0.3"}, {"bump_size", "0.25"}})); if (!a.levels.empty()) { const auto& l = a.levels.front(); const auto& d = l.draws.front(); std::map<int, float> west, east; for (std::uint32_t i = d.firstIndex; i < d.firstIndex + d.indexCount; ++i) { const auto& v = l.vertices[l.indices[i]]; const auto top = [&](std::map<int, float>& m) { const auto [it, fresh] = m.try_emplace(static_cast<int>(std::lround(v.z * 20000.0F)), v.y); it->second = std::max(it->second, v.y); }; if (v.x < -0.2499F) top(west); if (v.x > 0.2499F) top(east); }
            std::size_t met = 0; float worst = 0.0F, low = 9.0F, high = -9.0F; for (const auto& [z, y] : west) if (const auto it = east.find(z); it != east.end()) { ++met; worst = std::max(worst, std::abs(it->second - y)); low = std::min(low, y); high = std::max(high, y); } check(met > 100U && worst < 1.0e-4F && high - low > 0.01F, "edges of soil do not fit: " + std::to_string(met) + " points, " + std::to_string(worst) + " m apart"); }
    }
    // Water: darker, then glossy, then lying on top
    const auto mean = [](const PlantMap& m, std::size_t channel) { double sum = 0.0; for (std::size_t i = channel; i < m.texels.size(); i += 4U) sum += m.texels[i]; return sum / static_cast<double>(std::max<std::size_t>(m.texels.size() / 4U, 1U)); };
    const PlantAsset dry = grow("soil:red-clay", with(small, {{"wet", "0"}})), damp = grow("soil:red-clay", with(small, {{"wet", "0.5"}})), mud = grow("soil:red-clay", with(small, {{"wet", "0.9"}, {"puddles", "0"}})), pool = grow("soil:red-clay", with(small, {{"wet", "1"}}));
    if (dry.materials.empty() || damp.materials.empty() || mud.materials.empty()) return; const auto &d = dry.materials.front(), &w = damp.materials.front(), &m = mud.materials.front();
    check(mean(w.baseColor, 0U) < 0.92 * mean(d.baseColor, 0U), "damp soil is no darker"); check(mean(m.mask, 0U) < 0.75 * mean(d.mask, 0U), "mud is no glossier: " + std::to_string(mean(m.mask, 0U)) + " of " + std::to_string(mean(d.mask, 0U)));
    check(dry.crystals == nullptr && mud.crystals == nullptr && pool.crystals != nullptr, "puddles lie in the wrong places"); check(mud.levels.front().indices.size() < dry.levels.front().indices.size(), "clods do not melt into mud");
    refuses("soil:red-clay", {{"wet", "2"}}, "wet must be"); refuses("soil:cheese", {}, "no soil is called"); refuses("soil:red-clay", {{"wett", "1"}}, "wett"); refuses("soil:topsoil", {{"stone", "cheese"}}, "no stone is called");
    both_forms("soil:gravelly-soil", 0.01F, small); both_forms("soil:river-mud", 0.01F, small);
    std::string why; const auto field = load_vegetation("DVE_VEGETATION 1\nfield size=6 seed=1\nplace soil:sandy-soil size=0.5 map=128 repeat=3 x=0 z=0\n", std::nullopt, &why); check(field && field->instance_count() == 9U, "squares of soil side by side: " + why); check(load_vegetation("DVE_VEGETATION 1\nfield size=6\nplace stone:river repeat=3 map=128 x=0 z=0\n", std::nullopt, &why) == nullptr && why.find("only squares of soil") != std::string::npos, "stones repeat: " + why);
}
// Every named preset can be found, says what it is and is made of something that exists
void presets() {
    std::string problem; const auto all = plant_presets(&problem); check(problem.empty(), "presets: " + problem); check(all.size() > 400U, "only " + std::to_string(all.size()) + " presets");
    std::map<std::string, int> known; for (const auto& s : plant_species()) ++known[s.name];
    for (const auto& p : all) check(p.about.size() > 8U && !p.tags.empty() && p.voxelMeters > 0.0F && known.contains(p.spec.species), "preset " + p.name + " is not complete: " + p.spec.species);
    const auto found = find_presets("purple geode"); check(!found.empty() && found.front().name == "amethyst-geode", "a purple geode is not found"); check(find_presets("xyzzy").empty(), "nonsense is found"); check(find_presets("").size() == all.size(), "no words must give all");
    std::string why; check(!plant_preset("mossy-river-ston", &why) && why.find("mossy-river-stone") != std::string::npos, "a near name is not offered: " + why); check(plant_preset("preset:mossy-river-stone").has_value(), "preset: in front");
    refuses("preset:nothing-like-it", {}, "no preset is called"); refuses("preset:mossy-river-stone", {{"sparkle", "1"}}, "sparkle");
    // The same as writing the dials out; a dial beside the name wins, a seed gives another one
    const auto stone = plant_preset("mossy-river-stone"); if (stone) { auto s = stone->spec.settings; s["map"] = "128"; const PlantAsset plain = grow(stone->spec.species, s); check(same(plain, grow("preset:mossy-river-stone", {{"map", "128"}})), "the preset differs from its dials"); check(!same(plain, grow("preset:mossy-river-stone", {{"map", "128"}, {"moss_cover", "0.1"}})), "a dial beside a preset does nothing"); }
    for (const char* name : {"golden-topaz", "leafy-green-malachite", "silver-hematite-plates"}) { // clear, solid, metal
        const PlantAsset a = grow(std::string("preset:") + name, {}); check(sound(a, name) && a.stone, std::string(name) + " is broken"); check((std::string(name) == "golden-topaz") == (a.crystals != nullptr), std::string(name) + ": clear part"); if (a.crystals) continue; PlantAsset built; const auto cubes = voxelize_plant(a, 0.006F, 3U, &why); check(cubes && plant_of_voxels(a, *cubes, built, &why), std::string(name) + " as voxels: " + why);
    }
    { const PlantAsset a = grow("preset:snow-dendrite", {{"detail", "64"}, {"growth", "0.5"}}); check(sound(a, "snow-dendrite") && a.stone, "snow-dendrite is broken"); refuses("snow:plate", {{"humidity", "3"}}, "humidity must be"); refuses("snow:hail", {}, "no snow crystal is called"); }
    refuses("crystal:topaz", {{"growth", "9"}}, "growth must be"); refuses("crystal:glass", {}, "no crystal is called");
    // A camera that finds its own place: the thing fills the picture
    if (stone) { PlantSpec asked; asked.seed = 2U; asked.settings = {{"moss_cover", "0.1"}}; const std::string scene = preset_scene(*stone, 0.0F, false, &asked); check(scene.find("seed=2") != std::string::npos && scene.find("moss_cover=0.1") != std::string::npos, "a scene of a preset drops what was asked beside its name: " + scene); check(load_vegetation(scene, std::nullopt, &why) != nullptr, "the scene with overrides: " + why); }
    if (stone) { const auto field = load_vegetation(preset_scene(*stone, 0.01F), std::nullopt, &why); check(field && field->viewpoints.size() == 1U && field->instance_count() == 1U, "the scene of a preset: " + why); if (field) { const auto& v = field->viewpoints.front(); const float far = std::hypot(v.position.x - v.target.x, v.position.y - v.target.y, v.position.z - v.target.z), high = 2.0F * far * std::tan(0.5F * v.verticalFieldOfViewRadians), tall = field->groups.front().plant->heightMeters; check(high > tall && high < 6.0F * tall, "the camera of a preset stands " + std::to_string(far) + " m away"); } }
}
// Burls on trunks and whole trees, and the bark of a whole tree as a shape
void burls() {
    using Set = std::map<std::string, std::string>; const Set small{{"map", "128"}, {"length", "1.2"}, {"radius", "0.2"}}; const auto with = [](Set a, const Set& b) { for (const auto& [k, v] : b) a[k] = v; return a; };
    const auto far = [](const PlantAsset& p) { float w = 0.0F; for (const auto& v : p.levels.front().vertices) if (v.y > 0.4F && v.y < 1.0F) w = std::max(w, std::sqrt(v.x * v.x + v.z * v.z)); return w; };
    const PlantAsset plain = grow("trunk:oak", small);
    for (const char* kind : {"crusty", "brain", "scaly", "cracked", "smooth", "folded", "open", "buds"}) { const PlantAsset a = grow("trunk:oak", with(small, {{"burl", kind}, {"burl_at", "0.6"}})); check(sound(a, std::string("a burl, ") + kind) && far(a) > far(plain) + 0.02F, std::string("a burl does not stand out: ") + kind); }
    changes("trunk:oak", with(small, {{"burls", "3"}}), {{"burls", "6"}, {"burl_size", "1.4"}, {"burl_out", "1.2"}, {"burl_low", "1"}, {"burl_moss", "1"}, {"burl_at", "0.8"}, {"burl_color", "#884422"}, {"burl", "folded"}});
    changes("trunk:redwood", small, {{"burnt", "0.7"}, {"fluted", "0"}}); changes("trunk:pine", small, {{"bark_follow", "0.95"}}); changes("trunk:redwood", with(small, {{"burnt", "0.5"}}), {{"burnt_width", "1"}});
    for (const char* f : {"log:oak", "stump:ash"}) check(sound(grow(f, with({{"map", "128"}}, {{"burls", "3"}})), f), std::string(f) + " with burls");
}
// Stone in wood: a trunk split open on opal, and burls of ocean jasper
void stoneTrees() {
    using Set = std::map<std::string, std::string>; const Set small{{"height", "9"}, {"heart", "opal"}, {"burls", "3"}, {"burl_stone", "ocean-jasper"}}; const PlantAsset tree = grow("English Oak", small); check(sound(tree, "an oak with an opal heart"), "the oak with an opal heart is broken");
    check(tree.crystals && tree.crystals->scene->crystals.size() == 1U && tree.crystals->scene->materials.front().effect == geo::GemEffect::Opal, "no opal in the trunk"); if (!tree.crystals) return;
    check(tree.crystals->more.size() == 1U && !tree.crystals->more.front()->scene->crystals.empty() && tree.crystals->more.front()->scene->materials.front().effect == geo::GemEffect::Body, "no jasper in the burls"); if (tree.crystals->more.empty()) return;
    // Both kinds in one thing, each vertex knowing its stone
    const auto facets = crystals_to_polygons(*tree.crystals, 1U); check(facets && facets->crystals && facets->crystals->placements.size() == 2U && facets->crystals->vertexCrystal.size() == facets->vertices.size() && facets->crystals->clear.size() == facets->materials.size(), "two kinds of stone as polygons");
    if (facets && facets->crystals) { std::array<std::size_t, 2> of{}; for (const auto id : facets->crystals->vertexCrystal) if (const auto place = id >> CrystalOptics::kCrystalBits; place < 2U && (id & ((1U << CrystalOptics::kCrystalBits) - 1U)) < facets->crystals->placements[place].scene->crystals.size()) ++of[place]; check(of[0] > 1000U && of[1] > 1000U && of[0] + of[1] == facets->vertices.size(), "vertices without a stone"); for (const auto i : facets->indices) if (i >= facets->vertices.size()) { check(false, "a corner that does not exist"); break; } }
    const auto cubes = crystals_to_voxels(*tree.crystals, 0.03F, 2U); check(cubes && cubes->crystals && cubes->crystals->placements.size() == 2U && cubes->materials.size() == 1U + tree.crystals->scene->materials.size() + tree.crystals->more.front()->scene->materials.size(), "two kinds of stone as voxels");
    if (cubes) { std::vector<std::size_t> used(cubes->materials.size()); for (const auto& [key, brick] : cubes->object.bricks()) for (const auto m : brick.materials()) if (m < used.size()) ++used[m]; check(used[1] > 500U && std::accumulate(used.begin() + 2, used.end(), std::size_t{0}) > 50U, "one of the stones has no voxels"); }
    // The mesh of a stone and its distance agree, or its voxels would be another shape; and it lies inside the block light is followed through
    for (const PlantCrystals* k : {tree.crystals.get(), tree.crystals->more.front().get()}) for (const auto& c : k->scene->crystals) { float off = 0.0F, out = -1.0F; if (!c.skin) { check(false, "a stone without a surface"); continue; } for (std::size_t i = 0; i < c.skin->mesh.positions.size(); i += 37U) { const auto p = c.skin->mesh.positions[i]; off = std::max(off, std::abs(c.skin->distance(p))); for (const auto& f : c.form) out = std::max(out, geo::dot3(f.n, p) - f.d); } check(off < 0.03F * std::max(c.half_width, 0.3F) && out <= 1.0e-4F, "the surface of a stone is " + std::to_string(off) + " off, " + std::to_string(out) + " outside its block"); }
    const auto wood = [](const PlantAsset& p) { std::uint64_t h = 1469598103934665603ULL; for (const auto& v : p.levels.front().vertices) h = (h ^ static_cast<std::uint32_t>(std::lround(v.x * 1.0e4F)) ^ static_cast<std::uint64_t>(std::lround(v.z * 1.0e4F)) << 20U) * 1099511628211ULL; return h; };
    const PlantAsset closed = grow("English Oak", {{"height", "9"}}); check(!closed.crystals && wood(closed) != wood(tree), "opal is in every oak"); const Set opal{{"height", "9"}, {"heart", "opal"}}; const auto first = wood(grow("English Oak", opal)); for (const auto& [name, value] : Set{{"open", "0.3"}, {"open_width", "0.3"}, {"open_side", "0.6"}, {"splits", "0"}, {"lips", "0"}}) { auto more = opal; more[name] = value; check(wood(grow("English Oak", more)) != first, name + " changes nothing"); }
    for (const char* f : {"trunk:oak", "log:oak", "stump:ash"}) { const PlantAsset p = grow(f, {{"map", "128"}, {"burls", "2"}, {"burl_stone", "malachite"}}); check(p.crystals && !p.crystals->scene->crystals.empty(), std::string(f) + ": burls of malachite"); }
    refuses("English Oak", {{"heart", "gold"}}, "heart is wood or opal"); refuses("English Oak", {{"heart", "opal"}, {"opal_sparkle", "1"}}, "no setting called 'sparkle'"); refuses("English Oak", {{"heart", "opal"}, {"opal_kind", "ruby"}}, "one of the opals"); refuses("English Oak", {{"burl_stone", "ruby"}}, "not clear"); refuses("English Oak", {{"burl_stone", "banana"}, {"burls", "0"}}, "not clear"); refuses("English Oak", {{"heart", "opal"}, {"open", "0"}, {"splits", "0"}}, "needs an opening"); refuses("English Oak", {{"burl_style", "moss"}}, "needs a burl_stone"); refuses("English Oak", {{"open", "0.5"}}, "open");
}
// A rough stone with a fruit in it, broken or sawn open
void stoneGuests() {
    using Set = std::map<std::string, std::string>; const auto held = [](const PlantAsset& p) { std::size_t n = 0; for (const auto& d : p.levels.front().draws) if (p.materials[d.material].skin) n += d.indexCount / 3U; return n; };
    const Set whole{{"cut", "rough"}, {"inside", "navel-orange"}, {"inside_map", "128"}}; const PlantAsset opal = grow("gem:black-opal", whole); check(sound(opal, "an opal with an orange") && opal.crystals && held(opal) > 5000U, "no orange in the opal"); if (!opal.crystals) return;
    check(!opal.gem, "a stone with something inside must not go to the cutting game"); check(opal.maximum.x - opal.minimum.x > 0.10F && opal.maximum.x - opal.minimum.x < 0.30F, "the orange is not as large as in life");
    const auto& stone = opal.crystals->scene->crystals.front(); check(stone.skin != nullptr, "the hollow is no part of the stone"); if (!stone.skin) return;
    // The fruit lies in its hollow, not in the opal: nearly all of it is outside the stone
    std::size_t in = 0, all = 0; for (const auto& d : opal.levels.front().draws) if (opal.materials[d.material].skin) for (std::uint32_t i = 0; i < d.indexCount; i += 11U) { const auto& v = opal.levels.front().vertices[opal.levels.front().indices[d.firstIndex + i]]; const float k = 1.0F / opal.crystals->unit; ++all; in += geo::crystal_distance(stone, geo::Vec3{v.x, v.y, v.z} * k) < 0.0F ? 1U : 0U; }
    check(all > 100U && in * 50U < all, "opal grows through the orange: " + std::to_string(in) + " of " + std::to_string(all));
    const auto cubes = voxelize_plant(opal, 0.004F, 3U); check(cubes && cubes->materials.size() > 2U, "an orange in an opal as voxels");
    for (const auto& [name, more] : std::vector<std::pair<std::string, Set>>{{"gem:crystal-opal", {{"inside_cut", "across"}}}, {"gem:white-opal", {{"inside", "lemon"}, {"inside_cut", "half"}}}, {"gem:ocean-jasper", {{"inside", "walnut"}}}, {"gem:black-opal", {{"hold", "veins"}, {"inside", "red-grapes"}}}}) { auto set = whole; for (const auto& [k, v] : more) set[k] = v; const PlantAsset p = grow(name, set); check(sound(p, name + " with something inside") && p.crystals != nullptr, name + ": nothing inside"); }
    refuses("gem:black-opal", {{"cut", "rough"}, {"inside", "cheese"}}, "no 'cheese'"); refuses("gem:black-opal", {{"inside", "navel-orange"}}, "cut=rough"); refuses("gem:black-opal", {{"cut", "rough"}, {"inside", "navel-orange"}, {"inside_wings", "2"}}, "no setting called 'wings'"); refuses("gem:black-opal", {{"cut", "rough"}, {"inside", "navel-orange"}, {"work", "saw:0,1,0:0.2"}}, "does not go over the machines");
}
// Slices that light shines through, and bowls of crystal that hold them
void vessels() {
    using Set = std::map<std::string, std::string>; const auto lets = [](const PlantAsset& p) { return std::count_if(p.materials.begin(), p.materials.end(), [](const auto& m) { return m.skin && !m.scatter.empty(); }); };
    const PlantAsset slice = grow("fruit:navel-orange", {{"cut", "slice"}, {"count", "1"}, {"map", "128"}}), whole = grow("fruit:navel-orange", {{"count", "1"}, {"map", "128"}}), flat = grow("fruit:lime", {{"cut", "slice"}, {"count", "1"}, {"map", "128"}, {"stand", "0"}});
    check(sound(slice, "a slice of orange") && lets(slice) > 0 && lets(whole) == 0, "light passes a slice, not a whole orange"); check(slice.maximum.y - slice.minimum.y > 4.0F * (slice.maximum.z - slice.minimum.z), "the slice does not stand on its edge"); check(sound(flat, "a slice of lime") && flat.maximum.y - flat.minimum.y < 0.02F, "the slice does not lie flat");
    const Set held{{"holds", "navel-orange"}, {"holds_map", "128"}, {"size", "0.16"}}; const PlantAsset bowl = grow("vessel:crystal-bowl", held), empty = grow("vessel:glass-bowl", {});
    check(sound(bowl, "a crystal bowl") && sound(empty, "a glass bowl") && bowl.crystals && empty.crystals, "no bowl"); if (!bowl.crystals || !empty.crystals) return; check(lets(bowl) > 0, "no light passes the slice in the bowl"); check(std::abs(bowl.crystals->unit - 0.08F) < 1.0e-4F, "the bowl is not as wide as asked for");
    // The slice lies in the hollow: near the wall, never in it
    const auto& glass = bowl.crystals->scene->crystals.front(); float near = 1.0e9F; std::size_t in = 0; for (const auto& d : bowl.levels.front().draws) if (bowl.materials[d.material].skin) for (std::uint32_t i = 0; i < d.indexCount; i += 7U) { const auto& v = bowl.levels.front().vertices[bowl.levels.front().indices[d.firstIndex + i]]; const float gap = bowl.crystals->unit * geo::crystal_distance(glass, geo::Vec3{v.x, v.y, v.z} * (1.0F / bowl.crystals->unit)); near = std::min(near, gap); in += gap < 0.0F ? 1U : 0U; }
    check(in == 0U && near < 0.006F, "the slice does not rest in the bowl: " + std::to_string(in) + " points in the glass, " + std::to_string(near) + " m away"); const auto cubes = voxelize_plant(bowl, 0.004F, 3U); check(cubes && cubes->materials.size() > 2U, "a crystal bowl as voxels");
    const PlantAsset ring = grow("fruit:pineapple", {{"cut", "slice"}, {"count", "1"}, {"map", "128"}}), pine = grow("fruit:pineapple", {{"count", "1"}, {"map", "128"}}), sweep = grow("studio:sweep", {{"width", "2"}});
    check(sound(ring, "a slice of pineapple") && lets(ring) > 0 && lets(pine) == 0, "light passes a slice of pineapple, not a whole one"); check(sound(pine, "a pineapple") && pine.maximum.y > 0.22F, "the pineapple has no crown");
    const auto hairs = [](const PlantAsset& p) { return p.levels.front().indices.size(); }; const PlantAsset round = grow("fruit:kiwi", {{"cut", "slice"}, {"count", "1"}, {"map", "128"}}), bald = grow("fruit:kiwi", {{"cut", "slice"}, {"count", "1"}, {"map", "128"}, {"down", "0"}}), fuzzy = grow("fruit:kiwi", {{"count", "1"}, {"map", "128"}}), smooth = grow("fruit:kiwi", {{"count", "1"}, {"map", "128"}, {"down", "0"}}), half = grow("fruit:kiwi", {{"cut", "half"}, {"count", "1"}, {"map", "128"}});
    check(sound(round, "a slice of kiwi") && sound(fuzzy, "a kiwi") && sound(half, "half a kiwi") && lets(round) > 0 && lets(half) > 0, "light does not pass cut kiwi"); check(hairs(round) > hairs(bald) + 600U && hairs(fuzzy) > hairs(smooth) + 20000U, "a kiwi without hairs");
    for (const char* name : {"fruit:dragon-fruit", "fruit:red-dragon-fruit", "fruit:magenta-dragon-fruit", "fruit:yellow-dragon-fruit", "fruit:violet-dragon-fruit"}) {
        const PlantAsset open = grow(name, {{"cut", "half"}, {"count", "1"}, {"cut_share", "1"}, {"upright", "1"}, {"map", "128"}}), lying = grow(name, {{"count", "1"}, {"map", "128"}}), standing = grow(name, {{"count", "1"}, {"upright", "1"}, {"map", "128"}});
        check(sound(open, name) && lets(open) > 0 && lets(lying) == 0, std::string(name) + ": light passes the cut one only"); check(sound(standing, name) && standing.maximum.y > lying.maximum.y, std::string(name) + " does not stand up");
    }
    check(sound(sweep, "a paper sweep") && std::abs(sweep.maximum.x - 1.0F) < 0.01F && sweep.maximum.y > 1.4F && std::abs(sweep.minimum.y) < 0.001F, "the paper sweep does not stand on the table"); refuses("studio:cheese", {}, "there are sweep, table, window");
    refuses("vessel:cheese", {}, "no vessel is called"); refuses("vessel:crystal-bowl", {{"holds", "cheese"}}, "no 'cheese'"); refuses("vessel:crystal-bowl", {{"holds", "fruit:cheese"}}, "no 'cheese'"); refuses("vessel:crystal-bowl", {{"holds", "vegetable:kiwi"}}, "no 'kiwi'"); { const PlantAsset named = grow("vessel:crystal-bowl", {{"holds", "fruit:navel-orange"}, {"holds_map", "128"}, {"size", "0.16"}}); check(sound(named, "a bowl holding fruit:navel-orange") && lets(named) > 0, "a bowl holding fruit:navel-orange"); } { const PlantAsset thick = grow("fruit:kiwi", {{"cut", "slice"}, {"count", "1"}, {"fruit_size", "0.1"}, {"thick", "0.05"}, {"map", "128"}}); check(sound(thick, "a slice thicker than its fruit") && std::isfinite(thick.maximum.y), "a slice thicker than its fruit"); } refuses("vessel:crystal-bowl", {{"holds_lean", "3"}}, "needs something in the bowl"); refuses("vessel:crystal-bowl", {{"holds", "navel-orange"}, {"size", "0.06"}, {"holds_map", "128"}}, "too small"); refuses("vessel:crystal-bowl", {{"holds", "navel-orange"}, {"holds_cut", "half"}}, "slice or whole"); refuses("vessel:crystal-bowl", {{"wings", "2"}}, "wings");
}
void pictureGlass() {
    using Set = std::map<std::string, std::string>; const Set plain{{"cells", "128"}}; const PlantAsset disc = grow("glass:picture-disc", plain), pane = grow("glass:picture-pane", plain), bare = grow("glass:picture-disc", {{"cells", "128"}, {"stand", "no"}});
    check(sound(disc, "a picture disc") && sound(pane, "a picture pane") && disc.crystals && pane.crystals && bare.crystals, "no glass"); if (!disc.crystals || !pane.crystals || !bare.crystals) return;
    check(disc.levels.front().draws.size() > bare.levels.front().draws.size(), "the disc has no stand"); check(disc.minimum.y > -0.001F, "the stand sinks into the table");
    { const auto& glass = *disc.crystals; const auto [lo, hi] = geo::specimen_bounds(*glass.scene); const float low = lo.y * glass.unit, high = hi.y * glass.unit; check(low > 0.08F && low < 0.134F && high > 0.134F && high < 0.20F, "the disc hangs at the wrong height: from " + std::to_string(low) + " to " + std::to_string(high)); } // its middle: 0.2 m along light from 42 degrees
    for (const PlantAsset* p : {&disc, &pane}) { const auto& plate = p->crystals->scene->crystals.front(); check(plate.relief && plate.relief->corners.size() == 129U * 129U, "the glass is flat"); if (plate.relief) { float most = 0.0F; for (std::size_t i = 0; i < plate.relief->corners.size(); ++i) { const auto& c = plate.relief->corners[i]; const float x = static_cast<float>(i % 129U) / 64.0F - 1.0F, y = static_cast<float>(i / 129U) / 64.0F - 1.0F; if (p == &pane || std::hypot(x, y) < 1.0F + 1.5F / 64.0F) most = std::max(most, std::abs(c[1]) + std::abs(c[2])); } /* outside the round nothing is seen */ check(most > 0.01F && most < 1.0F, "the hills of the glass have the wrong slopes: " + std::to_string(most)); } }
    const auto cubes = voxelize_plant(disc, 0.004F, 3U); check(cubes && !cubes->materials.empty(), "the disc does not turn into cubes");
    changes("glass:picture-disc", plain, {{"size", "0.2"}, {"picture_size", "0.2"}, {"distance", "0.3"}, {"thick", "0.01"}, {"tilt", "5"}, {"sun_height", "60"}, {"sun_azimuth", "100"}, {"turn", "90"}, {"contrast", "2"}, {"darkest", "0.3"}, {"rim", "0.5"}, {"negative", "yes"}, {"picture", "snow-crystal"}, {"color", "#336699"}, {"stand", "no"}, {"cells", "256"}});
    const PlantAsset table = grow("studio:table"), window = grow("studio:window"); check(sound(table, "a table") && std::abs(table.maximum.y - 0.03F) < 0.001F && table.maximum.x > 0.7F, "the table has the wrong size"); check(sound(window, "a window") && window.maximum.y > 2.0F, "the window is too low");
    changes("studio:table", {}, {{"width", "1"}, {"deep", "1"}, {"thick", "0.05"}, {"boards", "3"}, {"polish", "1"}, {"color", "#336699"}, {"grain", "#336699"}}); changes("studio:window", {}, {{"away", "3"}, {"pane_width", "0.3"}, {"pane_height", "0.3"}, {"bar", "0.1"}, {"across", "3"}, {"up", "3"}, {"wall", "1"}, {"aside", "0.2"}, {"above", "0.2"}, {"sun_height", "30"}, {"sun_azimuth", "90"}});
    refuses("glass:cheese", {}, "no glass is called"); refuses("glass:picture-disc", {{"picture", "cheese"}}, "no picture cheese"); refuses("glass:picture-disc", {{"lens", "cheese"}}, "no file cheese"); refuses("glass:picture-disc", {{"negative", "maybe"}}, "yes or no"); refuses("glass:picture-disc", {{"sise", "1"}}, "sise");
}
void treeBark() {
    using Set = std::map<std::string, std::string>; const auto wood = [](const PlantAsset& p) { std::size_t n = 0; for (const auto& d : p.levels.front().draws) if (!p.materials[d.material].leaf) n += d.indexCount / 3U; return n; };
    const PlantAsset flat = grow("Scots Pine", {{"bark_relief", "0"}}), full = grow("Scots Pine"); check(sound(flat, "a smooth pine") && sound(full, "a pine"), "the pine is broken"); check(wood(full) > wood(flat) + 20000U, "the bark of a whole tree is no shape"); check(full.materials.size() > flat.materials.size(), "nothing hangs loose on a pine"); check(std::abs(full.heightMeters - flat.heightMeters) < 0.05F, "bark changes the height of a tree");
    // The trunk stays closed: every edge in its lower part that has one side has none because the tree's own ends there
    const auto open = [](const PlantAsset& p) { std::map<std::array<int, 6>, int> edges; const auto& l = p.levels.front(); const auto key = [&](std::uint32_t i) { const auto& v = l.vertices[i]; return std::array<int, 3>{static_cast<int>(std::lround(v.x * 5000.0F)), static_cast<int>(std::lround(v.y * 5000.0F)), static_cast<int>(std::lround(v.z * 5000.0F))}; }; for (const auto& d : l.draws) if (!p.materials[d.material].leaf) { for (std::uint32_t t = d.firstIndex; t + 2U < d.firstIndex + d.indexCount; t += 3U) for (std::uint32_t k = 0; k < 3U; ++k) { auto a = key(l.indices[t + k]), b = key(l.indices[t + (k + 1U) % 3U]); if (a == b || a[1] < 1500 || a[1] > 7500) continue; if (b < a) std::swap(a, b); ++edges[{a[0], a[1], a[2], b[0], b[1], b[2]}]; } break; } std::size_t n = 0; for (const auto& [e, c] : edges) n += c == 1; return std::pair{n, edges.size()}; };
    const auto before = open(flat), after = open(full); check(after.first <= 6U * before.first + after.second / 100U, "the bark tears the trunk open: " + std::to_string(after.first) + " of " + std::to_string(after.second) + " edges, before " + std::to_string(before.first));
    changes("Coast Redwood", {{"height", "20"}}, {{"bark_relief", "2"}, {"bark_high", "2"}, {"fluted", "2"}, {"burnt", "0.7"}, {"burls", "3"}, {"bark", "sequoia"}, {"bark_color", "#336699"}}); changes("Coast Redwood", {{"height", "20"}, {"burls", "3"}}, {{"burl_high", "0.8"}, {"burl_size", "1.5"}});
    refuses("Scots Pine", {{"burl", "cheese"}}, "no burl is called"); refuses("Scots Pine", {{"burl_sise", "1"}}, "burl_sise"); refuses("Scots Pine", {{"bark", "own"}, {"burls", "2"}}, "needs a bark"); refuses("trunk:oak", {{"burls", "900"}}, "burls must be"); refuses("trunk:oak", {{"burnt", "3"}}, "burnt must be");
}
// Flowers and bushes: as voxels and as polygons, one seed one plant, and every dial does something
void garden(bool dials, std::size_t part, std::size_t parts) {
    std::size_t turn = 0; const auto mine = [&] { return turn++ % parts == part; };
    const std::map<std::string, std::string> plain{{"map", "128"}};
    if (!dials) {
        for (const auto& [name, voxel] : {std::pair{"flower:daffodil", 0.006F}, {"flower:lotus", 0.01F}, {"flower:moth-orchid", 0.006F}, {"flower:pitcher-plant", 0.008F}, {"bush:lilac", 0.03F}, {"bush:orange", 0.04F}, {"bush:box-hedge", 0.03F}, {"bush:grapevine", 0.03F}, {"bush:cocoa", 0.04F}, {"desert:saguaro", 0.04F}, {"desert:prickly-pear", 0.02F}, {"desert:tree-aloe", 0.04F}, {"desert:artichoke-agave", 0.02F}, {"desert:harvested-agave", 0.02F}, {"desert:century-plant", 0.05F}, {"desert:dragon-fruit-plant", 0.04F}, {"crop:lettuce", 0.006F}, {"crop:cotton", 0.015F}, {"sea:staghorn-coral", 0.006F}, {"sea:barrel-sponge", 0.015F}, {"sea:kelp", 0.04F}}) if (mine()) both_forms(name, voxel, plain);
        for (const char* name : {"flower:foxglove", "flower:banana", "bush:hibiscus", "bush:wisteria"}) {
            if (!mine()) continue;
            const PlantAsset a = grow(name, plain, 5U), b = grow(name, plain, 5U), c = grow(name, plain, 6U); check(same(a, b), std::string(name) + ": one seed gave two plants"); check(!same(a, c), std::string(name) + ": two seeds gave one plant");
            for (std::size_t l = 1; l < a.levels.size(); ++l) check(a.levels[l].indices.size() < a.levels[l - 1U].indices.size(), std::string(name) + ": a far level is not lighter");
        }
        if (part != 0U) return;
        refuses("flower:cheese", {}, "no flower is called"); refuses("bush:cheese", {}, "no bush is called"); refuses("desert:cheese", {}, "no desert plant is called"); refuses("sea:cheese", {}, "no sea life is called"); refuses("crop:onion", {{"tall", "99"}}, "tall must be"); refuses("bush:lilac", {{"flowers", "99"}}, "flowers must be"); refuses("bush:lilac", {{"flwers", "1"}}, "flwers"); refuses("flower:lotus", {{"petal_color", "pink"}}, "must look like"); refuses("bush:lilac", {{"bark_dept", "1"}}, "bark_dept"); refuses("flower:lotus", {{"spots", "99"}}, "spots must be");
        return;
    }
    const auto looks = [](const PlantAsset& a, const PlantAsset& b) { for (std::size_t m = 0; m < std::min(a.materials.size(), b.materials.size()); ++m) if (a.materials[m].translucence != b.materials[m].translucence || a.materials[m].wax != b.materials[m].wax || a.materials[m].fuzz != b.materials[m].fuzz) return true; return !same(a, b); };
    const auto changes = [&](const std::string& species, std::initializer_list<std::pair<const char*, const char*>> list) { const PlantAsset a = grow(species, plain); for (const auto& [dial, value] : list) { if (!mine()) continue; auto set = plain; set[dial] = value; const PlantAsset b = grow(species, set); check(sound(b, species + " with " + dial + "=" + value) && looks(a, b), species + ": " + dial + " does nothing"); } };
    changes("flower:foxglove", {{"flowers", "2"}, {"flower_size", "1.5"}, {"stems", "2"}, {"leaf_size", "1.5"}, {"leaf_width", "1.5"}, {"tall", "1.5"}, {"spread", "2"}, {"droop", "2"}, {"vary", "2"}, {"veins", "2"}, {"hairs", "3"}, {"wilt", "1"}, {"petal_color", "#3366cc"}, {"vein_net", "2"}, {"relief", "2"}, {"mottle", "2"}, {"spots", "2"}, {"hair_length", "2"}, {"new_growth", "0"}, {"wax", "1"}, {"translucence", "2"}, {"fuzz", "1"}});
    changes("flower:daffodil", {{"ruffle", "3"}, {"open", "0.6"}, {"second_color", "#cc6633"}});
    changes("desert:saguaro", {{"branches", "2"}, {"thorns", "2"}, {"tall", "1.4"}, {"flowers", "3"}, {"leaf_color", "#557799"}}); changes("sea:staghorn-coral", {{"branches", "2"}, {"petal_color", "#8844aa"}, {"stems", "2"}}); changes("sea:kelp", {{"droop", "2"}, {"leaf_width", "2"}, {"ruffle", "2"}, {"translucence", "2"}}); changes("crop:bell-pepper", {{"fruit", "2"}, {"second_color", "#f0c020"}, {"leaves", "0.5"}});
    changes("bush:apple", {{"bark_depth", "3"}});
    changes("bush:orange", {{"fruit", "2"}, {"fruit_size", "1.5"}, {"branches", "1.5"}, {"crook", "3"}, {"leaves", "0.5"}, {"spots", "2"}, {"mottle", "2"}, {"leaf_color", "#88aa33"}});
}
// Fruit, vegetables and nuts: whole and cut, as voxels and as polygons, no two alike, and every dial does something
void produce(bool dials, std::size_t part, std::size_t parts) {
    std::size_t turn = 0; const auto mine = [&] { return turn++ % parts == part; };
    const std::map<std::string, std::string> plain{{"map", "256"}}; const auto with = [&](std::map<std::string, std::string> more) { for (const auto& [k, v] : plain) more.emplace(k, v); return more; };
    if (!dials) {
        for (const auto& [name, voxel] : {std::pair{"fruit:fuji-apple", 0.003F}, {"fruit:banana", 0.003F}, {"fruit:pineapple", 0.004F}, {"fruit:dragon-fruit", 0.003F}, {"fruit:yellow-dragon-fruit", 0.003F}, {"fruit:raspberry", 0.002F}, {"vegetable:pumpkin", 0.008F}, {"vegetable:broccoli", 0.004F}, {"vegetable:carrot", 0.003F}, {"nut:walnut", 0.002F}, {"nut:chestnut-burr", 0.002F}, {"nut:pine-cone", 0.003F}}) if (mine()) both_forms(name, voxel, plain);
        for (const char* name : {"fruit:navel-orange", "vegetable:eggplant", "nut:pecan"}) {
            if (!mine()) continue;
            const PlantAsset a = grow(name, plain, 5U), b = grow(name, plain, 5U), c = grow(name, plain, 6U); check(same(a, b), std::string(name) + ": one seed gave two fruits"); check(!same(a, c), std::string(name) + ": two seeds gave one fruit");
            for (std::size_t l = 1; l < a.levels.size(); ++l) check(a.levels[l].indices.size() < a.levels[l - 1U].indices.size(), std::string(name) + ": a far level is not lighter");
        }
        // Every body of a map is another fruit (only those that lie there are painted, so eight, none of them cut; fruit keeps two of the eight places for its cut faces): neither the colours of two nor their patterns are the same
        for (const char* name : {"fruit:mcintosh-apple", "fruit:fuji-apple", "fruit:ruby-grapefruit", "nut:hazelnut"}) {
            if (!mine()) continue;
            const PlantAsset a = grow(name, with({{"count", "8"}, {"cut", "whole"}})); if (a.materials.empty()) continue; const auto& t = a.materials.back().plain; const std::uint32_t w = t.width / 2U, h = t.height / 4U; if (t.color.size() < 4U * static_cast<std::size_t>(t.width) * t.height || h == 0U) { check(false, std::string(name) + " has no colours"); continue; } const auto at = [&](std::uint32_t body, std::uint32_t x, std::uint32_t y, std::uint32_t channel) { return static_cast<int>(t.color[4U * (((body / 2U) * h + y) * t.width + (body % 2U) * w + x) + channel]); };
            const std::uint32_t bodies = std::string_view(name).starts_with("fruit:") ? 6U : 8U; for (std::uint32_t i = 0; i < bodies; ++i) for (std::uint32_t j = i + 1U; j < bodies; ++j) { std::size_t differ = 0, all = 0; for (std::uint32_t y = h / 6U; y < 5U * h / 6U; ++y) for (std::uint32_t x = w / 8U; x < 7U * w / 8U; ++x) { ++all; int most = 0; for (std::uint32_t s = 0; s < 3U; ++s) most = std::max(most, std::abs(at(i, x, y, s) - at(j, x, y, s))); differ += most > 6 ? 1U : 0U; } check(differ * 3U > all, std::string(name) + ": fruits " + std::to_string(i) + " and " + std::to_string(j) + " look the same (" + std::to_string(100U * differ / all) + "% differs)"); }
        }
        for (const char* cut : {"half", "across", "wedge"}) for (const char* name : {"fruit:lemon", "fruit:watermelon", "vegetable:tomato"}) if (mine()) check(sound(grow(name, with({{"cut", cut}})), name) && !same(grow(name, plain), grow(name, with({{"cut", cut}}))), std::string(name) + " is not cut " + cut);
        if (part != 0U) return;
        // The far end of the skin (v=1) is painted in the margin of the map: it must keep the fruit's
        // colour, not turn pale grey (sin(pi) is a hair below 0, and a fractional power of that is NaN)
        { const PlantAsset a = grow("fruit:mcintosh-apple", plain); const auto& t = a.materials.back().plain; const auto mean = [&](std::uint32_t y, std::uint32_t channel) { double sum = 0.0; int n = 0; for (std::uint32_t x = t.width / 8U; x < 3U * t.width / 8U; ++x) { sum += t.color[4U * (static_cast<std::size_t>(y) * t.width + x) + channel]; ++n; } return sum / n; };
          for (std::uint32_t channel = 0; channel < 3U; ++channel) check(std::abs(mean(t.height / 4U - 1U, channel) - mean(t.height / 4U - 2U, channel)) < 40.0, "the end of an apple's skin turned pale in the map"); }
        refuses("fruit:cheese", {}, "no fruit is called"); refuses("nut:cheese", {}, "no nut is called"); refuses("vegetable:cheese", {}, "no vegetable is called"); refuses("fruit:lemon", {{"cut", "thrice"}}, "cut must be"); refuses("fruit:lemon", {{"count", "900"}}, "count must be"); refuses("fruit:lemon", {{"bmps", "1"}}, "bmps"); refuses("fruit:lemon", {{"skin_color", "green"}}, "must look like"); refuses("fruit:raspberry", {{"cut", "half"}}, "cannot be cut");
        return;
    }
    const auto changes = [&](const std::string& species, const std::map<std::string, std::string>& set, std::initializer_list<std::pair<const char*, const char*>> list) { const PlantAsset a = grow(species, with(set)); for (const auto& [dial, value] : list) { if (!mine()) continue; auto more = with(set); more[dial] = value; const PlantAsset b = grow(species, more); check(sound(b, species + " with " + dial + "=" + value) && !same(a, b), species + ": " + dial + " does nothing"); } };
    changes("fruit:fuji-apple", {}, {{"ripe", "0.1"}, {"blush", "2"}, {"streaks", "3"}, {"speckles", "3"}, {"russet", "3"}, {"shine", "0.2"}, {"bloom_wax", "3"}, {"marks", "5"}, {"fruit_vary", "3"}, {"longer", "1.4"}, {"soil", "1.5"}, {"skin_color", "#40a0e0"}, {"blush_color", "#40a0e0"}, {"count", "9"}, {"fruit_size", "1.5"}, {"spread", "2"}, {"stem", "2"}, {"leaves", "0"}, {"map", "512"}});
    changes("fruit:navel-orange", {{"cut", "half"}, {"count", "6"}}, {{"bumps", "3"}, {"flesh_color", "#b02040"}, {"cut_share", "0.9"}, {"heap", "0"}});
    changes("fruit:banana", {}, {{"fruit_bend", "0.2"}}); changes("vegetable:pumpkin", {}, {{"ribs", "0"}}); changes("fruit:kiwi", {}, {{"down", "0"}}); changes("nut:chestnut", {}, {{"shine", "0.2"}, {"fruit_vary", "3"}});
}
// Trees as growers train them, and the same trees left alone
void orchards(std::size_t part, std::size_t parts) {
    std::size_t turn = 0; const auto mine = [&] { return turn++ % parts == part; };
    using Set = std::map<std::string, std::string>; const Set plain{{"map", "128"}}; const auto with = [&](Set more) { for (const auto& [k, v] : plain) more.emplace(k, v); return more; }; const auto size = [](const PlantAsset& p) { float x = 0.0F; for (const auto& v : p.levels.front().vertices) x = std::max(x, std::hypot(v.x, v.z)); return std::pair{p.heightMeters, x}; };
    for (const auto& [name, voxel] : {std::pair{"orchard:fuji-apple", 0.05F}, {"wild:cherry", 0.08F}, {"orchard:walnut", 0.08F}}) if (mine()) both_forms(name, voxel, plain);
    for (const auto& [tame, wild] : {std::pair{"orchard:mcintosh-apple", "wild:apple"}, {"orchard:navel-orange", "wild:orange"}, {"orchard:pecan", "wild:pecan"}}) {
        if (!mine()) continue;
        const PlantAsset a = grow(tame, plain, 3U), b = grow(tame, plain, 3U), c = grow(tame, plain, 4U), w = grow(wild, plain, 3U); check(sound(a, tame) && sound(w, wild) && same(a, b), std::string(tame) + ": one seed gave two trees"); check(!same(a, c), std::string(tame) + ": two seeds gave one tree"); check(size(w).first > 1.2F * size(a).first && size(w).second > 1.15F * size(a).second, std::string(wild) + " is no larger than one in an orchard");
        for (std::size_t l = 1; l < a.levels.size(); ++l) check(a.levels[l].indices.size() < a.levels[l - 1U].indices.size(), std::string(tame) + ": a far level is not lighter");
    }
    const PlantAsset one = grow("orchard:fuji-apple", plain); for (const auto& [dial, value] : {std::pair{"training", "vase"}, {"training", "row"}, {"training", "globe"}, {"training", "leader"}, {"training", "bush"}, {"variety", "granny-smith-apple"}, {"fruit", "2"}, {"fruit_size", "1.4"}, {"painted", "1"}, {"fallen", "0.8"}, {"support", "0"}, {"bloom", "1"}, {"ripe", "0.1"}, {"fruit_vary", "4"}}) { if (!mine()) continue; const PlantAsset b = grow("orchard:fuji-apple", with({{dial, value}})); check(sound(b, std::string("an apple tree with ") + dial) && !same(one, b), std::string("orchard:fuji-apple: ") + dial + "=" + value + " does nothing"); }
    if (part != 0U) return;
    refuses("orchard:cheese", {}, "no orchard tree is called"); refuses("wild:cheese", {}, "no wild fruit tree is called"); refuses("orchard:fuji-apple", {{"training", "bonsai"}}, "training must be"); refuses("wild:apple", {{"training", "vase"}}, "training must be"); refuses("orchard:fuji-apple", {{"variety", "cheese"}}, "no fruit or nut is called"); refuses("orchard:fuji-apple", {{"fruit", "99"}}, "fruit must be");
}
// Cork oaks: a solid coat of cork, cut open round the trunk
void corks(std::size_t part, std::size_t parts) {
    std::size_t turn = 0; const auto mine = [&] { return turn++ % parts == part; }; using Set = std::map<std::string, std::string>; const Set plain{{"map", "128"}};
    for (const char* name : {"cork:untouched-oak", "cork:stripped-oak", "cork:weathered-oak", "cork:maroon-oak"}) { if (!mine()) continue; both_forms(name, 0.08F, plain); const PlantAsset a = grow(name, plain, 3U), b = grow(name, plain, 3U); check(sound(a, name) && same(a, b), std::string(name) + ": one seed gave two trees"); for (std::size_t l = 1; l < a.levels.size(); ++l) check(a.levels[l].indices.size() < a.levels[l - 1U].indices.size(), std::string(name) + ": a far level is not lighter"); }
    const PlantAsset one = grow("cork:stripped-oak", plain); for (const auto& [dial, value] : {std::pair{"strip", "1.2"}, {"strip_age", "1"}, {"holes", "3"}, {"layers", "2"}, {"ragged", "3"}, {"cork", "0.09"}, {"muscle", "0"}, {"inner_color", "#305080"}}) { if (!mine()) continue; Set s = plain; s[dial] = value; const PlantAsset b = grow("cork:stripped-oak", s); check(sound(b, std::string("a cork oak with ") + dial) && !same(one, b), std::string("cork:stripped-oak: ") + dial + "=" + value + " does nothing"); }
    if (part == 0U) { refuses("cork:cheese", {}, "no cork tree is called"); refuses("cork:stripped-oak", {{"strip", "99"}}, "strip must be"); }
}
// Birches and aspens: fine twigs, bark with a shape of its own on the lower trunk
void woodland(std::size_t part, std::size_t parts) {
    std::size_t turn = 0; const auto mine = [&] { return turn++ % parts == part; }; using Set = std::map<std::string, std::string>; const Set plain{{"map", "64"}}; constexpr const char* kTree = "woodland:gray-birch";
    for (const char* name : {"woodland:silver-birch", "woodland:river-birch", "woodland:quaking-aspen", "woodland:black-birch"}) { if (!mine()) continue; const PlantAsset a = grow(name, plain, 3U), b = grow(name, plain, 3U); check(sound(a, name) && same(a, b), std::string(name) + ": one seed gave two trees"); for (std::size_t l = 1; l < a.levels.size(); ++l) check(a.levels[l].indices.size() < a.levels[l - 1U].indices.size(), std::string(name) + ": a far level is not lighter"); }
    if (mine()) both_forms(kTree, 0.08F, plain); if (mine()) both_forms("woodland:young-aspen", 0.08F, plain);
    const PlantAsset one = grow(kTree, plain); for (const auto& [dial, value] : {std::pair{"droop", "2"}, {"leaves", "0.4"}, {"leaf_size", "2"}, {"branches", "2"}, {"shoots", "0.5"}, {"stems", "1.6"}, {"fruit", "0"}, {"bark", "old-aspen"}, {"bark_relief", "0"}, {"burls", "2"}}) { if (!mine()) continue; Set s = plain; s[dial] = value; const PlantAsset b = grow(kTree, s); check(sound(b, std::string("a birch with ") + dial) && !same(one, b), std::string(kTree) + ": " + dial + "=" + value + " does nothing"); }
    for (const char* bark : {"birch", "old-birch", "golden-birch", "yellow-birch", "old-yellow-birch", "black-birch", "paper-birch", "gray-birch", "river-birch", "aspen", "young-aspen", "old-aspen"}) { if (!mine()) continue; const std::string name = std::string("trunk:") + bark; const PlantAsset young = grow(name, {{"map", "128"}, {"bark_age", "0.1"}}), old = grow(name, {{"map", "128"}, {"bark_age", "1"}}); check(sound(young, name) && sound(old, name), name + " with an age"); }
    if (part == 0U) { refuses("woodland:cheese", {}, "no woodland tree is called"); refuses(kTree, {{"bark", "cheese"}}, "cheese"); refuses(kTree, {{"cheese", "1"}}, "cheese"); }
}
// Nothing grows quite straight: the dials that bend stems, on plants from every maker
void bends(std::size_t part, std::size_t parts) {
    std::size_t turn = 0; const auto mine = [&] { return turn++ % parts == part; };
    const auto spec = [](const std::string& s) { return std::map<std::string, std::string>(s.find(':') == std::string::npos || s.starts_with("grass:") ? std::map<std::string, std::string>{} : std::map<std::string, std::string>{{"map", "128"}}); };
    for (const char* species : {"Silver Birch", "desert:ocotillo", "flower:foxglove", "bush:lilac", "grass:foxtail"}) {
        auto set = spec(species); set["wander"] = "0"; set["kink"] = "0"; const PlantAsset plain = grow(species, set, 3U); sound(plain, species);
        for (const auto& [dial, value] : {std::pair{"wander", "2"}, {"gravity", "3"}, {"windswept", "1.5"}, {"rise", "4"}}) { if (!mine()) continue; auto other = set; other[dial] = value; const PlantAsset a = grow(species, other, 3U), b = grow(species, other, 3U); check(sound(a, std::string(species) + " with " + dial) && !same(a, plain), std::string(species) + ": " + dial + " does nothing"); check(same(a, b), std::string(species) + ": " + dial + " gave two plants from one seed"); }
        if (!mine()) continue;
        auto smooth = set, rough = set; smooth["wander"] = rough["wander"] = "2"; smooth["wander_color"] = "-1"; rough["wander_color"] = "1"; check(!same(grow(species, smooth, 3U), grow(species, rough, 3U)), std::string(species) + ": the colour of the noise does nothing");
    }
    if (part != 0U) return;
    // The foot stays where it is, and weight pulls the crown down
    const PlantAsset still = grow("Silver Birch", {{"wander", "0"}}, 3U), heavy = grow("Silver Birch", {{"wander", "0"}, {"gravity", "4"}}, 3U); const auto foot = [](const PlantAsset& p) { double x = 0.0, z = 0.0; int n = 0; for (const auto& v : p.levels.front().vertices) if (v.y < 0.05F && v.y > 0.0F) { x += v.x; z += v.z; ++n; } return n > 0 ? std::array<double, 2>{x / n, z / n} : std::array<double, 2>{}; };
    const auto a = foot(still), b = foot(heavy); check(std::abs(a[0] - b[0]) < 0.02 && std::abs(a[1] - b[1]) < 0.02, "the foot of a bent tree moved"); const auto mean = [](const PlantAsset& p) { double y = 0.0; for (const auto& v : p.levels.front().vertices) y += v.y; return y / static_cast<double>(p.levels.front().vertices.size()); }; check(mean(heavy) < mean(still), "weight lifts a tree");
    refuses("bush:lilac", {{"wander", "99"}}, "wander must be"); refuses("Silver Birch", {{"wander_color", "3"}}, "wander_color must be"); refuses("stone:granite", {{"gravity", "2"}}, "gravity");
}
void mistakes() {
    refuses("cave:mouth", {{"stream", "1"}}, "only the cavern and caves in ice"); refuses("cave:lavatube", {{"beams", "3"}}, "only the selenite room"); refuses("cave:mouth", {{"holes", "99"}}, "holes must be"); refuses("cave:rift", {{"wide", "2"}}, "wide"); refuses("cave:window", {{"rock_color", "grey"}}, "must look like");
    refuses("cave:ice-tunnel", {{"cups", "9"}}, "cups must be"); refuses("cave:ice-tunnel", {{"scratches", "2"}}, "scratches must be"); refuses("cave:mouth", {{"cups", "1"}}, "cups"); refuses("cave:ice-tunnel", {{"ice_color", "blue"}}, "must look like");
    refuses("cave:cheese", {}, "no cave formation is called"); refuses("cave:column", {{"tall", "900"}}, "tall must be"); refuses("cave:grapes", {{"coat", "7"}}, "coat must be"); refuses("cave:column", {{"tal", "1"}}, "tal"); refuses("cave:sandstone", {{"joints", "2"}}, "joints must be"); refuses("cave:scalloped", {{"scallop_size", "2"}}, "scallop_size must be"); refuses("cave:straws", {{"pools", "1"}}, "pools need a floor"); refuses("cave:column", {{"rust_color", "red"}}, "must look like");
    refuses("cliff:shale", {{"ore", "cheese"}}, "no ore is called"); refuses("cliff:shale", {{"ore", "galena"}, {"ore_width", "9"}}, "ore_width must be"); refuses("cliff:shale", {{"ore", "galena"}, {"ore_rust", "9"}}, "ore_rust must be"); refuses("cliff:shale", {{"ore", "galena"}, {"ore_widht", "1"}}, "ore_widht");
    refuses("ore:cheese", {}, "no ore is called"); refuses("ore:pyrite", {{"rust", "7"}}, "rust must be"); refuses("ore:pyrite", {{"russt", "1"}}, "russt");
    refuses("trunk:nothing", {}, "no bark is called"); refuses("stone:cheese", {}, "no stone is called"); refuses("stone:granite", {{"finish", "wet"}}, "finish must be"); refuses("stone:granite", {{"vein", "jam"}}, "no vein is called");
    refuses("cliff:cheese", {}, "no cliff is called"); refuses("cliff:shale", {{"dip", "120"}}, "dip must be"); refuses("cliff:shale", {{"dipp", "1"}}, "dipp");
    refuses("specimen:cheese", {}, "no specimen is called"); refuses("specimen:geode", {{"lining", "cheese"}}, "lining is"); refuses("specimen:geode", {{"open", "9"}}, "open must be"); refuses("metal:cheese", {}, "no metal is called"); refuses("metal:gold", {{"polish", "7"}}, "polish must be"); refuses("metal:gold", {{"polsh", "1"}}, "polsh");
    refuses("stone:granite", {{"wear", "7"}}, "wear must be"); refuses("trunk:oak", {{"bark_color", "green"}}, "must look like"); refuses("trunk:oak", {{"bark_dept", "1"}}, "bark_dept");
}
void scenes() {
    const std::string text = "DVE_VEGETATION 1\nfield size=6 spacing=0.5 seed=3 quality=game\nplace stone:river x=0 z=0 map=128\nplace grass:foxtail x=1 z=0\nplace grass:foxtail x=2 z=0 voxels=0.01\nview v x=0 z=3 eye=1 to_x=0 to_z=0 to_eye=0.2 fov=40\n"; std::string error;
    const auto a = load_vegetation(text, std::nullopt, &error), b = load_vegetation(text, std::nullopt, &error); check(a && b, "scene: " + error); if (!a || !b) return;
    check(a->instance_count() == b->instance_count() && a->groups.size() == 3U && !a->groups[1].voxels && a->groups[2].voxels && a->instance_count() == 3U && a->viewpoints.size() == 1U, "the same scene came out differently");
    const auto rows = load_vegetation("DVE_VEGETATION 1\nfield size=6 spacing=0.5 seed=3 quality=game\nplace grass:foxtail x=1 z=0\nplace grass:foxtail x=2 z=0 turn=90\nplace grass:foxtail x=3 z=0 seed=2\nview v x=0 z=3 eye=1 to_x=0 to_z=0 to_eye=0.2 fov=40\n", std::nullopt, &error); check(rows && rows->groups.size() == 2U && rows->instance_count() == 3U, "one plant placed twice must grow once: " + error);
    for (const char* bad : {"DVE_VEGETATION 1\nfield size=6\nplace stone:river x=0 z=0 sparkle=1\n", "DVE_VEGETATION 1\nfield size=-6\n", "nothing\n", "DVE_VEGETATION 1\nplace nothing:here x=0 z=0\n"}) { error.clear(); check(load_vegetation(bad, std::nullopt, &error) == nullptr && !error.empty(), std::string("accepted: ") + bad); }
}
// Cut stones: every cut is one closed solid of the asked size whose facets all show, at the angles they were asked for
void gemCuts() {
    for (const auto& cut : geo::kGemCuts) for (const float wobble : {0.0F, 1.0F}) {
        const std::string name = std::string("cut ") + cut.name + (wobble > 0.0F ? ", by hand" : ""); geo::GemCutDials d; d.wobble = wobble; const geo::GemCut g = geo::make_gem_cut(cut, d); check(g.form.size() < 200U, name + " has too many facets");
        geo::SpecimenScene s; s.materials.resize(1U); auto& c = geo::add_crystal(s, g.form, {}, geo::specimen_detail::frame_from({0, 1, 0}, {1, 0, 0}), 1.0F, 1.0F, 0U); c.dome = g.dome; c.dome_round = g.round; c.dome_taper = g.taper;
        const geo::PolygonMesh m = geo::specimen_facet_mesh(s); check(!m.triangles.empty(), name + " has no faces"); double volume = 0.0, tilt[3]{}; geo::Vec3 lo{9, 9, 9}, hi{-9, -9, -9}; std::set<std::array<int, 3>> faces;
        for (std::size_t i = 0; i + 2U < m.triangles.size(); i += 3U) {
            const geo::Vec3 p = m.positions[m.triangles[i]], q = m.positions[m.triangles[i + 1U]], r = m.positions[m.triangles[i + 2U]], n = geo::cross3(q - p, r - p); volume += geo::dot3(p, geo::cross3(q, r)) / 6.0; tilt[0] += n.x; tilt[1] += n.y; tilt[2] += n.z;
            const geo::Vec3 u = m.normals[m.triangles[i]]; faces.insert({static_cast<int>(std::lround(u.x * 500.0F)), static_cast<int>(std::lround(u.y * 500.0F)), static_cast<int>(std::lround(u.z * 500.0F))});
        }
        for (const geo::Vec3 p : m.positions) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
        check(std::abs(volume) > 0.4, name + " has no body: " + std::to_string(volume)); check(std::hypot(tilt[0], tilt[1], tilt[2]) < 0.02, name + " is not closed");
        const bool free = std::string_view(cut.name) == "freeform" || std::string_view(cut.name) == "rough"; // their outline is their own
        if (free) check(hi.z - lo.z > 1.5F && hi.z - lo.z < 2.5F && hi.x - lo.x > hi.z - lo.z - 0.4F, name + " has the wrong size"); else check(std::abs(hi.z - lo.z - 2.0F) < 0.18F && std::abs(hi.x - lo.x - 2.0F * g.half_length) < 0.25F, name + " has the wrong size: " + std::to_string(hi.x - lo.x) + " by " + std::to_string(hi.z - lo.z));
        if (std::string_view(cut.name) == "round" && wobble == 0.0F) { check(faces.size() == 57U + 48U - 0U, "a round brilliant has " + std::to_string(faces.size()) + " faces, not 57 and a rim of 48"); check(std::abs(hi.y - lo.y - (0.43F * std::tan(34.5F / 57.29578F) + std::tan(40.8F / 57.29578F) + 0.035F)) < 0.01F, "a round brilliant has the wrong height"); }
        if (g.dome.x <= 0.0F && wobble == 0.0F) for (const auto& f : g.form) check(std::abs(geo::length3(f.n) - 1.0F) < 1.0e-4F, name + ": a facet's direction is not of length one");
    }
    // A stone that has rolled over lies on one facet, not on an edge
    for (const char* name : {"diamond", "ruby"}) { const PlantAsset p = grow(std::string("gem:") + name); if (!p.crystals) { check(false, std::string(name) + " is not clear"); continue; } const auto& c = p.crystals->scene->crystals.front(); float down = 0.0F; for (const auto& f : c.form) down = std::min(down, c.frame.to_world(f.n).y); check(down < -0.9999F, std::string(name) + " stands on an edge"); check(std::abs(c.lo.y) < 0.02F, std::string(name) + " is not on the ground"); }
}
// Ocean jasper: every style is there, a seed always makes the same stone, another seed another one
void jaspers() {
    const auto look = [](const PlantAsset& p) { const auto& m = p.crystals->scene->materials.front(); std::vector<float> v(m.opal.begin(), m.opal.end()); v.insert(v.end(), m.opal_more.begin(), m.opal_more.end()); for (const geo::Vec3& c : {m.absorb_a, m.absorb_b, m.absorb_c, m.body_tones[0], m.body_tones[1]}) { v.push_back(c.x); v.push_back(c.y); v.push_back(c.z); } return v; };
    std::vector<std::vector<float>> seen;
    for (const char* style : {"moss", "tidepool", "leopard", "sunset", "kelp", "pearl", "harbor", "ember", "forest"}) {
        const PlantAsset p = grow("gem:ocean-jasper", {{"style", style}}); check(p.crystals != nullptr, std::string(style) + ": no stone"); if (!p.crystals) continue; const auto v = look(p);
        check(std::find(seen.begin(), seen.end(), v) == seen.end(), std::string(style) + " looks like another style"); seen.push_back(v); for (const float x : v) check(std::isfinite(x) && x >= 0.0F, std::string(style) + ": a value cannot be used");
    }
    for (const char* stone : {"gem:ocean-jasper", "gem:jade"}) { // broken pieces have a surface of their own, inside their block; it closes, and cubes fill it
        const PlantAsset p = grow(stone, {{"cut", "rough"}, {"size", "0.06"}}, 8U), next = grow(stone, {{"cut", "rough"}, {"size", "0.06"}}, 9U); const auto& c = p.crystals->scene->crystals.front(); check(c.skin != nullptr, std::string(stone) + ": a rough piece has flat faces"); if (!c.skin) continue;
        const auto& other = next.crystals->scene->crystals.front().form; float apart = 0.0F; for (std::size_t i = 0; i < std::min(c.form.size(), other.size()); ++i) apart = std::max(apart, geo::length3(c.form[i].n - other[i].n)); check(apart > 0.1F, std::string(stone) + ": two seeds, one block");
        const auto& m = c.skin->mesh; std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges; int outside = 0, scooped = 0; for (std::size_t t = 0; t + 2U < m.triangles.size(); t += 3U) for (std::size_t e = 0; e < 3U; ++e) { const std::uint32_t x = m.triangles[t + e], y = m.triangles[t + (e + 1U) % 3U]; ++edges[{x, y}]; --edges[{y, x}]; }
        for (const geo::Vec3 q : m.positions) { float e = -9.0F; for (const auto& f : c.form) e = std::max(e, geo::dot3(f.n, q) - f.d); outside += e > 0.03F ? 1 : 0; scooped += e < -0.06F ? 1 : 0; }
        check(!edges.empty() && std::all_of(edges.begin(), edges.end(), [](const auto& e) { return e.second == 0; }), std::string(stone) + ": holes in the broken surface"); check(outside == 0 && scooped * 20 > static_cast<int>(m.positions.size()), std::string(stone) + ": the breaks are not scooped out of the block");
        const auto cubes = crystals_to_voxels(*p.crystals, 0.001F, 1U); double solid = 0.0; for (std::size_t t = 0; t + 2U < m.triangles.size(); t += 3U) solid += geo::dot3(m.positions[m.triangles[t]], geo::cross3(m.positions[m.triangles[t + 1U]], m.positions[m.triangles[t + 2U]])) / 6.0; solid = std::abs(solid) * std::pow(p.crystals->unit / 0.001, 3.0);
        check(std::abs(static_cast<double>(cubes->object.occupied_voxel_count()) / solid - 1.0) < 0.06, std::string(stone) + ": cubes and polygons are not the same stone");
    }
    { // a handful: every piece has the surface of its own block, at its own size, and cubes fill all of them
        const PlantAsset p = grow("gem:jade", {{"cut", "rough"}, {"count", "3"}, {"size", "0.06"}}, 8U); const auto& all = p.crystals->scene->crystals; check(all.size() == 3U, "three rough pieces"); double solid = 0.0; std::set<const geo::CrystalSkin*> skins;
        for (std::size_t i = 0; i < all.size(); ++i) {
            const auto& c = all[i]; if (!c.skin) { check(false, "a piece of a handful has flat faces"); continue; } skins.insert(c.skin.get()); const auto& m = c.skin->mesh; float over = -9.0F, off = 0.0F; geo::Vec3 lo{9, 9, 9}, hi{-9, -9, -9}, low{9, 9, 9}, high{-9, -9, -9};
            for (const geo::Vec3 q : m.positions) { float e = -9.0F; for (const auto& f : c.form) e = std::max(e, geo::dot3(f.n, q) - f.d); over = std::max(over, e); off = std::max(off, std::abs(c.skin->distance(q))); lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)}; hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)}; }
            for (const geo::Vec3 q : geo::specimen_detail::corners(c.form)) { low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)}; high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)}; }
            check(over < 0.03F && off < 0.03F, "piece " + std::to_string(i) + " of a handful sticks out of its block by " + std::to_string(over)); check(geo::length3(hi - lo) > 0.6F * geo::length3(high - low), "piece " + std::to_string(i) + " of a handful is too small for its block");
            double part = 0.0; for (std::size_t t = 0; t + 2U < m.triangles.size(); t += 3U) part += geo::dot3(m.positions[m.triangles[t]], geo::cross3(m.positions[m.triangles[t + 1U]], m.positions[m.triangles[t + 2U]])) / 6.0; solid += std::abs(part);
        }
        check(skins.size() == 3U, "a handful shares one broken surface"); const auto cubes = crystals_to_voxels(*p.crystals, 0.001F, 1U); solid *= std::pow(p.crystals->unit / 0.001, 3.0); check(cubes && std::abs(static_cast<double>(cubes->object.occupied_voxel_count()) / solid - 1.0) < 0.06, "a handful: cubes and polygons are not the same stones");
    }
    const PlantAsset a = grow("gem:ocean-jasper", {}, 5U), b = grow("gem:ocean-jasper", {}, 5U), c = grow("gem:ocean-jasper", {}, 6U), plain = grow("gem:ocean-jasper", {{"style", "moss"}, {"variety", "0"}}, 5U), also = grow("gem:ocean-jasper", {{"style", "moss"}, {"variety", "0"}}, 6U);
    check(look(a) == look(b) && look(a) != look(c), "a seed is one stone"); check(look(plain) == look(also), "without variety only the pattern moves");
    PlantSpec wrong; wrong.species = "gem:ocean-jasper"; wrong.settings = {{"style", "plaid"}}; PlantAsset none; std::string why; check(!grow_plant(wrong, none, &why) && why.find("tidepool") != std::string::npos, "an unknown style is named, with the ones there are");
}
void gems() {
    for (const auto& s : plant_species()) if (s.name.starts_with("gem:")) { const PlantAsset p = grow(s.name); sound(p, s.name); check(p.crystals != nullptr, s.name + " lets no light through"); }
        for (const char* name : {"gem:sapphire", "gem:black-opal"}) { const PlantAsset p = grow(name); if (!p.crystals) continue; const auto cubes = crystals_to_voxels(*p.crystals, 0.001F, 2U); check(cubes && cubes->object.occupied_voxel_count() > 1000U && cubes->crystals, std::string(name) + " as voxels"); check(cubes && cubes->crystals && cubes->crystals->shadow, std::string(name) + " casts no shadow as voxels"); const auto faces = crystals_to_polygons(*p.crystals, 2U); check(faces && faces->crystals && faces->crystals->shadow, std::string(name) + " casts no shadow"); }
    { // cubes filled brick by brick are the same as when each one is asked
        const std::map<std::string, std::string> turned{{"wobble", "1"}}; const PlantAsset p = grow("gem:emerald", turned); const auto cubes = crystals_to_voxels(*p.crystals, 0.0003F, 2U); std::size_t wrong = 0U, filled = 0U;
        if (check(cubes != nullptr, "an emerald as voxels"); cubes) { const float k = cubes->voxelSizeMeters / p.crystals->unit; const auto& q = p.crystals->scene->crystals.front(); const auto cell = [&](float x) { return static_cast<std::int32_t>(std::floor(x / k)); };
            for (std::int32_t z = cell(q.lo.z) - 9; z <= cell(q.hi.z) + 9; ++z) for (std::int32_t y = cell(q.lo.y) - 9; y <= cell(q.hi.y) + 9; ++y) for (std::int32_t x = cell(q.lo.x) - 9; x <= cell(q.hi.x) + 9; ++x) {
                const float d = geo::crystal_distance(q, {(static_cast<float>(x) + 0.5F) * k, (static_cast<float>(y) + 0.5F) * k, (static_cast<float>(z) + 0.5F) * k}); const bool there = cubes->object.occupied_at({x, y, z}); filled += there ? 1U : 0U; if (std::abs(d) > 1.0e-4F * k && there != (d <= 0.0F)) ++wrong;
            }
            check(wrong == 0U && filled > 100000U && filled == cubes->object.occupied_voxel_count(), "an emerald as voxels: " + std::to_string(wrong) + " of " + std::to_string(filled) + " cubes are wrong"); }
        const auto coarse = crystals_to_voxels(*p.crystals, 1.0e-6F, 2U, 100'000U); check(coarse && coarse->voxelSizeMeters > 1.0e-5F, "a limit on faces was not kept");
    }
    { // the workbench: every machine takes off what it should and nothing else, and light can follow what is left
        geo::GemCutDials rough; rough.seed = 14U; const auto find = geo::make_gem_cut(*geo::find_gem_cut("rough"), rough).form; std::string why;
        geo::GemWorkpiece g{find}; const float top = g.reach({0, 1, 0}); const auto left = [](const geo::GemWorkpiece& w) { return w.look({}, 40).volume; }; const float all = left(g);
        check(all > 1.0F && g.cuts().empty() && g.natural_faces() == static_cast<int>(g.form().size()), "an untouched stone is all broken faces");
        check(g.saw({0, 2, 0}, 0.5F, 0.04F) && std::abs(g.reach({0, 1, 0}) - 0.48F) < 1.0e-3F && left(g) < all && g.polish() < 0.01F, "the saw takes its own width with it and leaves a dull face");
        check(!g.saw({0, 1, 0}, 5.0F) && !g.saw({0, 1, 0}, -5.0F) && std::abs(g.reach({0, 1, 0}) - 0.48F) < 1.0e-3F && top > 0.5F, "a cut that misses the stone, or would leave nothing, changes nothing");
        const auto faces = g.form().size(); check(g.grind({0, 1, 0}, 0.1F) && std::abs(g.reach({0, 1, 0}) - 0.38F) < 1.0e-3F && g.form().size() <= faces && g.cuts().size() == 1U, "grinding goes on with the same face");
        geo::GemWorkpiece turned{find}; check(turned.facet(90.0F, 24.0F, 96, 0.5F) && std::abs(turned.reach({0, 0, 1}) - 0.5F) < 1.0e-3F, "tooth 24 of 96 is a quarter turn, and 90 degrees is the rim");
        check(geo::length3(geo::GemWorkpiece::facet_way(0.0F, 7.0F, 72) - geo::Vec3{0, 1, 0}) < 1.0e-5F && geo::GemWorkpiece::facet_way(41.0F, 3.0F, 64, true).y < -0.7F, "the arm: 0 degrees is the table, below the rim it looks down");
        const geo::GemWorkpiece slab = g; check(g.saw({0, -1, 0}, 0.02F) && g.cab(1.3F, 0.10F) && g.dome().x > g.dome().z && !g.cab(1.3F, 0.10F) && !g.saw({0, 1, 0}, 0.1F) && g.natural_faces() == 0, "a cabochon is made once");
        bool inside = true; int seen = 0; for (int i = 0; i < 4000; ++i) { const float a = 0.37F * static_cast<float>(i), r = 1.5F * static_cast<float>(i) / 4000.0F, x = r * std::cos(a), z = r * std::sin(a), y = g.height(x, z); if (y < -1.0e8F) continue; ++seen; for (const auto& f : slab.form()) inside &= geo::dot3(f.n, geo::Vec3{x, y, z} + g.origin()) <= f.d + 2.0e-3F; }
        check(inside && seen > 100, "a cabochon lies wholly inside the stone it was made of");
        for (const char* outline : {"pear", "marquise"}) { geo::GemWorkpiece w{slab.form()}; check(w.saw({0, -1, 0}, 0.02F) && w.cab(1.6F, 0.08F, outline), std::string("a dome with points: ") + outline); bool in = w.look({}, 40).volume > 0.02F;
            for (int i = 0; i < 4000; ++i) { const float a = 0.37F * static_cast<float>(i), r = 1.5F * static_cast<float>(i) / 4000.0F, x = r * std::cos(a), z = r * std::sin(a), y = w.height(x, z); if (y > -1.0e8F) for (const auto& f : slab.form()) in &= geo::dot3(f.n, geo::Vec3{x, y, z} + w.origin()) <= f.d + 2.0e-3F; } check(in, std::string("it lies inside its stone: ") + outline); }
        float shine = g.polish(); bool better = true; for (const float grit : {220.0F, 600.0F, 1200.0F, 3000.0F, 14000.0F, 50000.0F}) { g.sand(grit, 5); better &= g.polish() > shine; shine = g.polish(); }
        geo::GemWorkpiece hasty{slab.form()}; hasty.sand(50000.0F, 5); check(better && shine > 0.98F && hasty.polish() < 0.05F, "polish comes from every grit in turn; the last wheel alone does nothing to saw marks");
        const float dome = g.dome().y; check(g.wear(0.02F) && std::abs(dome - 0.02F - g.dome().y) < 1.0e-5F && !g.wear(9.0F), "a dome wears down but not away");
        // Colour is where the bars are: a cut through one shows it, a cut past it has lost it
        geo::OpalSeam bar; bar.bars = 1; bar.thick = 0.2F; bar.wave = 0.0F; bar.shift = 0.2F; const auto colour = [&](float y) { geo::GemWorkpiece w{find}; check(w.saw({0, 1, 0}, y, 0.0F), "a saw cut"); return w.look(bar).colour; };
        check(colour(0.45F) < 0.35F && colour(0.21F) > 0.4F && colour(0.21F) > 1.5F * colour(0.0F), "going through the bar loses the colour");
        geo::GemWorkpiece w{find}; for (const char* bad : {"saw:0,1:0.4", "melt:1", "saw:0,0,0:1", "sand", "wear:0.1", "saw:0,1,0:9", "facet:42:8/96"}) { why.clear(); check(!geo::work_gem(w, bad, why) && !why.empty(), std::string("refused: ") + bad); }
        const auto f = load_vegetation("DVE_VEGETATION 1\nfield size=6 seed=1\nplace gem:black-opal cut=rough bars=2 seed=14 size=0.1\nplace gem:black-opal cut=rough bars=2 seed=14 size=0.1 work=saw:0,1,0:0.5\nplace gem:black-opal cut=rough bars=2 seed=14 size=0.1 voxels=0.002 work=saw:0,1,0:0.5;saw:0,-1,0:0.05;cab:1.3:0.1;sand:600x3\n", std::nullopt, &why);
        check(f != nullptr && f->instance_count() == 3U, "worked opals grow as polygons and as cubes: " + why);
        for (const char* bad : {"hold=string", "hold=veins crust=none", "opal_share=0.4", "hold=seam opal_share=7", "crust=cheese", "crust_wings=2", "bars=99", "nuts=-1"}) { why.clear(); check(!load_vegetation(std::string("DVE_VEGETATION 1\nfield size=6\nplace gem:boulder-opal cut=rough size=0.05 ") + bad + "\n", std::nullopt, &why) && !why.empty(), std::string("refused: ") + bad); }
        why.clear(); check(!load_vegetation("DVE_VEGETATION 1\nfield size=6\nplace gem:black-opal work=saw:0,1,0:0.2\n", std::nullopt, &why) && why.find("work") != std::string::npos, "work on a stone that has a dome is refused");
    }
    { // opal in its rock: every way leaves room for both, and more of `opal_share` shows more opal
        for (std::size_t h = 1; h < OpalHost::kNames.size(); ++h) {
            const std::string name = OpalHost::kNames[h]; const auto share = [&](float much) { OpalHost o; o.hold = static_cast<OpalHost::Hold>(h); o.share = much; o.salt = 40U; int in = 0, all = 0; for (float x = -0.9F; x < 0.91F; x += 0.09F) for (float y = -0.9F; y < 0.91F; y += 0.09F) for (float z = -0.9F; z < 0.91F; z += 0.09F) if (x * x + y * y + z * z < 0.81F) { ++all; in += o.opal({x, y, z}) > 0.0F ? 1 : 0; } return static_cast<float>(in) / static_cast<float>(all); };
            const float some = share(0.4F), more = share(0.8F); check(some > 0.004F && some < 0.75F && more > some, "opal held as " + name + " fills " + std::to_string(some) + ", then " + std::to_string(more));
        }
        std::string why; const auto f = load_vegetation("DVE_VEGETATION 1\nfield size=6 seed=1\nplace gem:boulder-opal cut=rough hold=veins size=0.05\nplace gem:crystal-opal cut=rough hold=egg crust=thunderegg work=saw:0,0,1:0.1 size=0.05\nplace gem:black-opal cut=rough hold=wood crust=opalized-wood voxels=0.002 size=0.05\n", std::nullopt, &why);
        check(f != nullptr && f->instance_count() == 3U, "opal in rock grows as polygons and as cubes: " + why);
    }
    { // gem_voxels: gems alone, on the field or one line
        std::string why; const auto cube = [](const VegetationField& f, std::size_t i) { return f.groups.at(i).crystalVoxels ? f.groups[i].crystalVoxels->voxelSizeMeters : 0.0F; };
        const auto f = load_vegetation("DVE_VEGETATION 1\nfield size=6 seed=1 gem_voxels=0.0004\nplace gem:ruby size=0.05\nplace gem:ruby size=0.05 gem_voxels=0\nplace gem:ruby size=0.05 voxels=0.0006\nplace gem:ruby size=0.05 gem_voxels=0.0005\nplace stone:river map=128\n", std::nullopt, &why);
        check(f != nullptr, "gem_voxels: " + why); if (f) { check(std::abs(cube(*f, 0) - 0.0004F) < 1.0e-6F && cube(*f, 1) == 0.0F && std::abs(cube(*f, 2) - 0.0006F) < 1.0e-6F && std::abs(cube(*f, 3) - 0.0005F) < 1.0e-6F, "gem_voxels gave other cubes: " + std::to_string(1000.0F * cube(*f, 0)) + ", " + std::to_string(1000.0F * cube(*f, 1)) + ", " + std::to_string(1000.0F * cube(*f, 2)) + ", " + std::to_string(1000.0F * cube(*f, 3)) + " mm"); check(!f->groups.at(4).voxels, "gem_voxels turned a stone into cubes"); }
        for (const char* bad : {"place stone:river gem_voxels=0.001", "place gem:ruby gem_voxels=2"}) { why.clear(); check(load_vegetation(std::string("DVE_VEGETATION 1\nfield size=6\n") + bad + "\n", std::nullopt, &why) == nullptr && why.find("gem_voxels") != std::string::npos, std::string("accepted: ") + bad); }
    }
    for (const bool on : {true, false}) { // shadow=0 takes the shadow away
        std::string why; const auto f = load_vegetation(std::string("DVE_VEGETATION 1\nfield size=6 seed=1\nplace gem:ruby size=0.1 shadow=") + (on ? "1" : "0") + "\n", std::nullopt, &why);
        check(f && f->groups.at(0).crystalPolygons && f->groups.at(0).crystalPolygons->crystals->shadow == on, "shadow=0 of a gem");
    }
    { const std::map<std::string, std::string> parcel{{"count", "9"}}; const PlantAsset a = grow("gem:diamond", parcel, 5U), b = grow("gem:diamond", parcel, 5U), c = grow("gem:diamond", parcel, 6U); check(a.crystals && a.crystals->scene->crystals.size() == 9U, "count=9 did not give nine stones"); check(same(a, b), "one seed gave two handfuls"); check(!same(a, c), "two seeds gave one handful"); }
    // Dials change the shape or the matter
    const auto matter = [](const PlantAsset& p) { std::vector<float> v; if (!p.crystals) return v; for (const auto& m : p.crystals->scene->materials) { const auto g = geo::pack_specimen_material(m); v.insert(v.end(), &g.v[0][0], &g.v[0][0] + sizeof(g) / sizeof(float)); } for (const auto& c : p.crystals->scene->crystals) { for (const auto& f : c.form) v.insert(v.end(), {f.n.x, f.n.y, f.n.z, f.d}); const auto u = c.frame.to_world({0, 1, 0}); v.insert(v.end(), {c.dome.x, c.dome.y, c.dome.z, c.half_width, u.x, u.y, u.z, static_cast<float>(c.flaws.size())}); } v.push_back(p.crystals->unit); return v; };
    const auto turns = [&](const std::string& species, std::initializer_list<std::pair<const char*, const char*>> dials) { const auto plain = matter(grow(species)); for (const auto& [d, v] : dials) { const PlantAsset p = grow(species, {{d, v}}); sound(p, species + " with " + d); check(matter(p) != plain, species + ": " + d + " changes nothing"); } };
    turns("gem:ruby", {{"cut", "pear"}, {"pose", "up"}, {"size", "0.05"}, {"ratio", "1.8"}, {"table", "0.7"}, {"crown", "28"}, {"pavilion", "44"}, {"girdle", "0.1"}, {"wobble", "1"}, {"reflections", "5"}, {"fire", "2"}, {"depth", "2"}, {"haze", "3"}, {"clarity", "0.2"}, {"color", "#ff8800"}, {"scratches", "0.5"}, {"fractures", "0.5"}, {"inclusions", "0.5"}});
    turns("gem:black-opal", {{"dome", "1.2"}, {"effect", "2"}, {"patch", "2"}, {"dead", "0.8"}, {"pattern", "ribbon"}, {"blue", "560"}, {"red", "600"}, {"ironstone", "0.5"}, {"mix", "1"}, {"soft", "1"}, {"honeycomb", "1"}, {"sheen", "1"}, {"cut", "freeform"}, {"effect_color", "#ffaa88"}});
    turns("gem:star-sapphire", {{"rays", "12"}, {"effect", "0.3"}}); turns("gem:alexandrite", {{"warm", "1"}}); turns("gem:labradorite", {{"patch", "2"}});
    turns("gem:peridot", {{"cutter", "0"}, {"facets", "10"}, {"star", "0.8"}, {"halves", "0.5"}, {"culet", "0.2"}, {"doubling", "0"}}); turns("gem:tanzanite", {{"two_color", "0"}}); turns("gem:spinel", {{"red_glow", "4"}});
    { // as it was found: a clear piece in solid rock, as polygons and as cubes
        const PlantAsset p = grow("gem:black-opal", {{"cut", "rough"}}); check(p.crystals != nullptr && !p.levels.empty() && p.levels.front().indices.size() > 9000U, "a rough opal has no rock round it"); both_forms("gem:black-opal", 0.004F, {{"cut", "rough"}});
        const PlantAsset bare = grow("gem:black-opal", {{"cut", "rough"}, {"rock", "0"}}), red = grow("gem:black-opal", {{"cut", "rough"}, {"rock_color", "#883322"}}); check(!same(p, bare), "rock changes nothing"); check(!same(p, red), "rock_color changes nothing"); refuses("gem:black-opal", {{"rock", "1"}}, "rock");
    }
    refuses("gem:kryptonite", {}, "no gem is called"); refuses("gem:ruby", {{"cut", "heart"}}, "cut is"); refuses("gem:ruby", {{"pose", "asleep"}}, "pose is"); refuses("gem:black-opal", {{"pattern", "plaid"}}, "pattern is"); refuses("gem:ruby", {{"rays", "6"}}, "rays");
}
// Lights, eyes and glow as a scene file writes them
void lights() {
    std::string why;
    const auto load = [&](const std::string& light, const std::string& thing) { return load_vegetation("DVE_VEGETATION 1\nfield size=6 seed=1\nlight " + light + "\nplace gem:ruby size=0.1 " + thing + "\nview far x=0 z=2 see=heat-iron kind=moonlight air=5\n", std::nullopt, &why); };
    check(!load("gem_light=9", "") && !load("gem_light_texels=20", ""), "wrong dials of the light through gems were taken");
    if (const auto f = load("kind=sunlight lamp2=candle lamp2_x=1 lamp2_height=0.5 lamp2_z=-1 lamp4=led lamp4_cone=30 lamp4_level=2 shadow_filter=pcf shadow_taps=24 contact_shadows=0.3 sun_size=2 shadow_maps=off virtual_shadows=on virtual_detail=0.5 stencil_shadows=on ray_traced_shadows=on shadow_rays=8 baked_shadows=0.03 baked_corners=0.4 field_shadows=60 field_cell=0.05 blob_shadows=0.5 planar_shadows=0.7 planar_height=0.2 gem_light=2.5 gem_light_texels=512", "")) {
        const auto& l = f->light;
        check(l.moreLamps[0].kind == RenderEnvironment::LightKind::Candle && l.moreLamps[0].lamp.place.x == 1.0F && !l.moreLamps[0].lamp.atEye && l.moreLamps[1].kind == RenderEnvironment::LightKind::Scene && l.moreLamps[2].level == 2.0F && l.moreLamps[2].lamp.coneDegrees == 30.0F, "more lamps and their dials");
        check(l.shadowFilter == RenderEnvironment::ShadowFilter::Pcf && l.shadowTaps == 24U && l.contactMeters == 0.3F && l.sunSize == 2.0F, "dials of shadows");
        check(l.virtualShadows && l.virtualDetail == 0.5F && !l.shadowMaps && l.fieldMeters == 60.0F && l.fieldCell == 0.05F && l.blobs == 0.5F && l.planar == 0.7F && l.planarHeight == 0.2F, "dials of shadows without maps");
        check(l.gemLight == 2.5F && l.gemTexels == 512.0F, "dials of the light through gems");
        check(l.stencilShadows && l.rayShadows && l.shadowRays == 8.0F && l.bakedCell == 0.03F && l.bakedCorners == 0.4F, "dials of baked, stencil and ray-traced shadows");
        const auto& v = f->viewpoints.at(0).light; check(v.stencilShadows && v.bakedCell == 0.03F && v.shadowFilter == RenderEnvironment::ShadowFilter::Pcf && !v.shadowMaps && v.fieldMeters == 60.0F && v.blobs == 0.5F, "a view keeps the shadows of the light line");
    } else check(false, "more lamps");
    if (const auto f = load("weather=cumulus weather_cover=0.5 weather_rain=0.2 cloud_steps=24", "")) {
        const auto& l = f->light; const auto& v = f->viewpoints.at(0).light;
        check(l.weather.sky == *find_weather_sky("cumulus") && l.weather.cover == 0.5F && l.weather.rain == 0.2F && l.weather.wind == 1.0F && l.cloudSteps == 24.0F && v.weather == l.weather, "weather and its dials");
    } else check(false, "weather: " + why);
    check(!load("weather=frogs", "") && !load("weather=storm weather_cover=3", "") && !load("cloud_steps=2", ""), "wrong weather was taken");
    check(!load("lamp2=moonlight", "") && !load("shadow_filter=soft", "") && !load("stencil_shadows=yes", "") && !load("baked_shadows=0.001", ""), "words that are no lamp and no filter");
    if (const auto f = load("kind=candle level=2 kelvin=1850 lamp_x=1 lamp_height=0.5 lamp_z=-1 lamp_size=0.02 uv=3 uv_cone=30 uv_short=0.5 see=night gain=2", "uv_color=willemite uv_after=4 heat=20 gives_heat=0.3 infrared=0.7")) {
        const auto& l = f->light;
        check(l.kind == RenderEnvironment::LightKind::Candle && l.level == 2.0F && l.lamp.kelvin == 1850.0F && !l.lamp.atEye && l.lamp.place.x == 1.0F && l.lamp.place.z == -1.0F && l.lamp.radiusMeters == 0.02F, "a lamp and its dials");
        check(l.uv.strength == 3.0F && l.uv.atEye && l.uv.shortwave == 0.5F && l.vision.sight == RenderEnvironment::Sight::Night && l.vision.gain == 2.0F, "black light and night vision");
        check(f->viewpoints.size() == 1U && f->viewpoints[0].light.kind == RenderEnvironment::LightKind::Moonlight && f->viewpoints[0].light.vision.sight == RenderEnvironment::Sight::HeatIron && f->viewpoints[0].light.vision.airCelsius == 5.0F, "a view has its own light and eyes");
    } else check(false, "lights: " + why);
    check(!load("kind=sunshine", "") && why.find("kind is one of") != std::string::npos && why.find("limelight") != std::string::npos, "an unknown light is named: " + why);
    check(!load("see=x-ray", "") && why.find("see is one of") != std::string::npos, "an unknown eye is named: " + why);
    check(!load("kind=led", "uv_color=cheese"), "an unknown glow");
    check(!load("night_blue=2", ""), "a dial out of range");
}
} // namespace

// Gem cutting as a game: the rules, the score, the lock on opalized wood, and progress that survives a restart
void lapidaryGame() {
    using namespace dve::lapidary; std::string error; const auto all = stones(&error); std::size_t wood = 0; for (const auto& s : all) { wood += s.wood ? 1U : 0U; check(s.make.find(" work=") == std::string::npos && s.make.find(" size=") == std::string::npos, s.name + " is still rough"); }
    check(all.size() > 40U && wood >= 10U, "a box full of roughs, wood among them: " + std::to_string(all.size()) + ", " + std::to_string(wood) + " " + error); check(!all.front().wood && all.back().wood, "wood lies at the bottom of the box");
    const auto grown = [&](const Game& g, bool draft = false) { PlantSpec spec; PlantAsset out; std::string e; const std::string make = g.make() + (draft ? " draft=1" : ""); std::istringstream in(make); in >> spec.species; for (std::string w; in >> w;) { const auto at = w.find('='); if (w.substr(0, at) == "seed") spec.seed = static_cast<std::uint32_t>(std::stoul(w.substr(at + 1U))); else spec.settings[w.substr(0, at)] = w.substr(at + 1U); }
        check(grow_plant(spec, out, &e), make + ": " + e); check(out.gem != nullptr, "the stone knows itself"); return out; };
    Rules rules; rules.unlockHours = 0.001; rules.unlockProCuts = 2; Game g(rules, all, 5U); check(!g.work(&error) && !g.ready(), "no work on an empty bench"); check(g.finish().points == 0.0F && g.finished() == 0, "nothing finished");
    const std::string first_wood = std::find_if(all.begin(), all.end(), [](const Stone& s) { return s.wood; })->name; check(!g.take(first_wood, &error) && error.find("pro cuts") != std::string::npos, "wood is locked: " + error); check(!g.take("no-such-stone", &error), "unknown stone");
    for (int i = 0; i < 60; ++i) { g.take_next(); check(g.stone() != nullptr && !g.stone()->wood, "the box gives no wood yet"); }
    g.tick(100.0); check(g.hours() == 0.0, "time does not run without a stone");

    // One stone from rough to finished: the game and the grown stone have to agree after every machine
    check(g.take("crystal-opal", &error) || g.take(all.front().name, &error), error); { auto a = grown(g); g.lay_down(a.gem); } check(g.ready(), "on the bench"); const Score rough = g.judge(); check(rough.points == 0.0F && rough.words == "still rough", "no points for doing nothing");
    g.choose(Machine::Saw); check(g.way().y == 1.0F, "the saw starts from above"); const float before = g.blade_at(); g.more(0.2F); check(g.blade_at() < before, "deeper"); check(g.work(&error), "saw: " + error); g.aim(0.0F, -180.0F); check(g.way().y == -1.0F, "from below"); g.more(-0.3F); check(g.work(&error), "back: " + error); const float sawn = g.judge().polish;
    { Game flat(rules, all, 5U); check(flat.take(g.stone()->name, &error), error); auto a = grown(flat); flat.lay_down(a.gem); flat.choose(Machine::Saw); check(flat.work(&error), error); flat.choose(Machine::Polish); for (int i = 0; i < 8; ++i) { for (int k = 0; k < 4; ++k) check(flat.work(&error), error); flat.next_grit(); } check(!flat.judge().pro, "no pro cut with one flat side: " + std::to_string(flat.judge().points)); flat.choose(Machine::Dome); check(!flat.work(&error) && error.find("flat back") != std::string::npos, "a dome needs a back: " + error); }
    g.choose(Machine::Dome); check(g.work(&error), "dome: " + error); check(g.judge().shape == 1.0F, "a dome"); const std::string held = g.steps(); g.choose(Machine::Saw); check(!g.work(&error) && g.steps() == held, "no saw on a dome, and nothing changed"); g.choose(Machine::Grinder); check(g.work(&error), "wear: " + error);
    g.choose(Machine::Polish); for (int i = 0; i < 8; ++i) { for (int k = 0; k < 4; ++k) check(g.work(&error), "sand: " + error); g.next_grit(); } const Score s = g.judge(); check(s.polish > 0.95F && sawn < 0.2F, "polished: " + std::to_string(s.polish)); check(s.points > 0.0F && s.points <= 100.0F, "points");
    { auto a = grown(g); const Game was = g; g.lay_down(a.gem); const Score again = g.judge(); check(std::abs(again.points - s.points) < 1.5F, "the grown stone is worth what the game said: " + std::to_string(again.points) + " and " + std::to_string(s.points)); check(g.steps() == was.steps(), "same steps"); }

    // While it is being cut the stone comes back coarser and far quicker, and is the same stone
    { Game live(rules, all, 5U); check(live.take("opal-boulder-seam", &error), error); std::array<double, 3> took{}; std::size_t full = 0; for (int i = 0; i < 3; ++i) {
        PlantSpec spec; std::istringstream in(live.make() + (i > 0 ? " draft=1" : "")); in >> spec.species; for (std::string w; in >> w;) { const auto at = w.find('='); if (w.substr(0, at) == "seed") spec.seed = static_cast<std::uint32_t>(std::stoul(w.substr(at + 1U))); else spec.settings[w.substr(0, at)] = w.substr(at + 1U); }
        const auto start = std::chrono::steady_clock::now(); PlantAsset out; check(grow_plant(spec, out, &error), error); took[static_cast<std::size_t>(i)] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); check(out.gem && !out.levels.empty() && !out.levels.front().indices.empty(), "a stone");
        if (i == 0) { full = out.levels.front().indices.size(); live.lay_down(out.gem); } else { check(out.levels.size() == 1U && out.levels.front().indices.size() < full, "a coarser one, for near only"); const auto a = out.gem->look(out.gem->piece), b = live.judge().words == "still rough" ? a : out.gem->look(out.gem->piece); check(a.colour == b.colour, "same colour"); check(std::abs(out.maximum.x - out.minimum.x) > 0.02F, "as large as before"); }
        if (i == 1) { live.choose(Machine::Saw); check(live.work(&error), error); } }
      std::cout << "regrowing after a cut: " << took[2] << " ms, picked up: " << took[1] << " ms, in full: " << took[0] << " ms\n"; check(took[2] < took[0], "a cut is quicker than a new stone"); }

    // Progress as text, there and back; damaged texts change nothing
    for (int i = 0; i < 3; ++i) g.tick(0.5); const std::string text = g.save(); Game h(rules, all, 1U); check(h.load(text, &error), error); check(h.save() == text && h.make() == g.make(), "the same bench after a restart, seed and all");
    for (const std::string bad : {std::string("nonsense"), std::string("dve-lapidary 1\nseed -4\n"), std::string("dve-lapidary 1\nseed 4294967296\n"), std::string("dve-lapidary 1\nseconds -4\n"), std::string("dve-lapidary 1\nseconds nan\n"), std::string("dve-lapidary 1\npro 5\nfinished 1\n"), std::string("dve-lapidary 1\nstone nothing\n"), std::string("dve-lapidary 1\nwork saw:0,1,0:1\n"), "dve-lapidary 1\nstone " + first_wood + "\n", std::string(70000U, 'x')}) { check(!h.load(bad, &error) && !error.empty(), "refused: " + bad.substr(0, 40)); check(h.save() == text, "nothing changed"); }

    // What spoils a rough: nothing without the dial, and with it every kind of flaw somewhere, colour never where rock is
    { dve::geo::OpalSeam seam; seam.phase = {1.1F, 2.3F, 4.0F}; const auto sum = [&] { std::array<float, 4> all_{}; for (int x = -20; x <= 20; ++x) for (int y = -20; y <= 20; ++y) for (int z = -20; z <= 20; ++z) { const auto s = dve::geo::opal_seam_at(seam, {static_cast<float>(x) * 0.05F, static_cast<float>(y) * 0.05F, static_cast<float>(z) * 0.05F}); all_[0] += s.colour; all_[1] += s.rock; all_[2] += s.crack; all_[3] += s.speck; check(s.colour <= 1.001F - s.rock && s.colour >= 0.0F, "no colour in rock"); } return all_; };
      const auto clean = sum(); check(clean[1] == 0.0F && clean[2] == 0.0F && clean[3] == 0.0F, "a sound stone has no flaws"); seam.tongues = 1.0F; seam.cracks = 3.0F; seam.specks = 1.0F; const auto bad = sum(); check(bad[0] < clean[0] && bad[1] > 0.0F && bad[2] > 0.0F && bad[3] > 0.0F, "rock, cracks and specks"); seam = {}; seam.phase = {1.1F, 2.3F, 4.0F}; seam.bars = 2; seam.thick = 0.3F; seam.gap = 0.6F; const float even = sum()[0]; seam.uneven = 1.0F; const float broken = sum()[0]; check(broken < 0.95F * even && broken > 0.2F * even, "bars thin out but do not vanish"); }
    // No two roughs out of the box are alike, all of them grow, and a restart brings back the very one
    { Rules open = rules; open.unlockHours = 0.0; Game box(open, all, 9U); std::set<std::string> seen; for (int i = 0; i < 4; ++i) { check(box.take(first_wood, &error), error); check(seen.insert(box.make()).second, "another piece"); check(box.size() > 0.6F * open.sizeMeters && box.size() < 1.55F * open.sizeMeters, "a likely size"); PlantSpec spec; std::istringstream in(box.make() + " draft=1"); in >> spec.species; for (std::string w; in >> w;) { const auto at = w.find('='); if (w.substr(0, at) == "seed") spec.seed = static_cast<std::uint32_t>(std::stoul(w.substr(at + 1U))); else spec.settings[w.substr(0, at)] = w.substr(at + 1U); } PlantAsset out; check(grow_plant(spec, out, &error), box.make() + ": " + error); }
      Game again(open, all, 1U); check(again.load(box.save(), &error), error); check(again.make() == box.make() && again.size() == box.size(), "the same rough after a restart: " + again.make() + " and " + box.make()); check(!again.load("dve-lapidary 1\nrare 3\npro 1\nfinished 4\n", &error), "more rare cuts than pro cuts");
      std::string old = box.save(); const auto seed_line = old.find("seed "); old.erase(seed_line, old.find('\n', seed_line) - seed_line + 1U); Game before(open, all, 9U); check(before.load(old, &error) && before.make() == box.make(), "a save written before the seed was kept still opens: " + error); }

    // Wood opens after the hours, or after the cuts
    { Game slow(rules, all, 1U); check(slow.take(all.front().name, &error), error); auto a = grown(slow); slow.lay_down(a.gem); slow.tick(3600.0); check(!slow.wood_open(), "a slept machine is not an hour of work"); for (int i = 0; i < 5; ++i) slow.tick(1.0); check(slow.wood_open() && slow.take(first_wood, &error), "opened by time: " + error); }
    { Rules easy = rules; easy.unlockHours = 1000.0; easy.proScore = 1.0F; Game quick(easy, all, 1U); const auto a = [&] { check(quick.take(all.front().name, &error), error); return grown(quick); }(); for (int i = 0; i < 2; ++i) { check(!quick.wood_open(), "still locked"); check(quick.take(all.front().name, &error), error); quick.lay_down(a.gem); quick.choose(Machine::Grinder); quick.choose(Machine::Saw); quick.aim(0.0F, -180.0F); check(quick.work(&error), error); quick.choose(Machine::Dome); check(quick.work(&error), error); check(quick.finish().pro, "a pro cut by easy rules"); } check(quick.wood_open() && quick.pro_cuts() == 2 && quick.stone() == nullptr, "opened by cuts"); }
}

// Torch and faceting machine
void facetGame() {
    using namespace dve::lapidary; std::string error; const auto all = stones(&error); Rules rules; rules.unlockHours = 0.001; rules.unlockProCuts = 2;
    const auto grown = [&](const Game& g, bool draft = false) { PlantSpec spec; PlantAsset out; std::string e; const std::string make = g.make() + (draft ? " draft=1" : ""); std::istringstream in(make); in >> spec.species; for (std::string w; in >> w;) { const auto at = w.find('='); if (w.substr(0, at) == "seed") spec.seed = static_cast<std::uint32_t>(std::stoul(w.substr(at + 1U))); else spec.settings[w.substr(0, at)] = w.substr(at + 1U); }
        check(grow_plant(spec, out, &e), make + ": " + e); check(out.gem != nullptr, "the stone knows itself"); return out; };
    // The torch says what the stone holds: colour where the first grey cut finds it, dark rock, nothing through a crust
    { Rules open = rules; open.unlockHours = 0.0; Game look(open, all, 3U); check(look.take("opal-boulder-seam", &error), error); check(!look.shine().lit, "no stone, no light"); auto a = grown(look, true); look.lay_down(a.gem); look.choose(Machine::Saw); int blocked = 0, lit = 0; for (int i = 0; i < 24; ++i) { const auto g = look.shine(); check(!g.words.empty(), "it says something"); blocked += g.lit ? 0 : 1; look.aim(15.0F, 0.0F); }
      look.aim(0.0F, 0.0F); for (int i = 0; i < 6 && look.work(&error); ++i) { const auto g = look.shine(); lit += g.lit ? 1 : 0; if (g.lit && g.colour >= 0.0F) check(g.colour <= g.deep + 0.6F, "colour lies within the light"); } check(lit > 0, "light goes into a sawn face"); check(blocked > 0, "rock keeps it out");
      dve::geo::OpalSeam seam; seam.bars = 1; seam.thick = 0.3F; auto made = std::make_shared<GemOnBench>(*a.gem); made->seam = seam; made->opal = {}; made->crust = {}; made->precious = true; Game known(open, all, 3U); check(known.take("opal-boulder-seam", &error), error); known.lay_down(made); known.choose(Machine::Saw); const auto g = known.shine(); const auto n = known.way(), top = known.touch(); float truth = -1.0F; for (float s = 0.0F; s < open.torchReach && truth < 0.0F; s += 0.005F) if (dve::geo::opal_seam_at(seam, top - n * s + made->piece.origin()).colour > 0.35F) truth = s * 500.0F * known.size();
      check((g.colour < 0.0F) == (truth < 0.0F) && std::abs(g.colour - truth) < 2.0F, "the torch finds the bar where it is: " + std::to_string(g.colour) + " and " + std::to_string(truth)); }

    // Faceting: every sheet closes with the facets it asks for, sends light back, and a flat or glassy one does not
    for (const float index : {1.544F, 1.77F}) for (int s = 0; s < kSheets; ++s) { const Sheet sheet = make_sheet(s, index); int want = 0; for (const auto& r : sheet.rounds) want += r.count(); check(static_cast<int>(sheet.gem.form().size()) == want, std::string(sheet.name) + ": " + std::to_string(sheet.gem.form().size()) + " facets of " + std::to_string(want)); check(sheet.light > 0.35F, std::string(sheet.name) + " is bright: " + std::to_string(sheet.light)); }
    { dve::geo::GemWorkpiece deep = make_sheet(0, 1.544F).gem; dve::geo::GemWorkpiece flat = deep; for (int k = 0; k < 16; ++k) (void)flat.tier(20.0F, static_cast<float>(k) * 6.0F, 96, 1, 0.34F, 50000.0F, 1000, true); check(light_return(flat, 1.544F).leaks > light_return(deep, 1.544F).leaks + 0.1F, "a shallow pavilion is a window"); }
    { // One amethyst, cut well, and once each with one mistake
      const auto rough_one = [&] { Game q(rules, all, 1U); check(q.take("rough-amethyst", &error), error); return grown(q, true); }(); check(rough_one.gem && !rough_one.gem->opal && rough_one.gem->index > 1.5F, "a clear stone");
      const auto cut = [&](bool wax, bool put_right, bool fine, int challenge = 0) { Game q(rules, all, 1U); check(q.take("rough-amethyst", &error), error); q.lay_down(rough_one.gem); check(q.clear() && q.machine() == Machine::Facet, "ready for the lap"); q.choose(Machine::Dome); check(!q.work(&error), "no dome on a clear stone"); q.choose(Machine::Facet); check(!q.transfer(false, &error), "the pavilion comes first: " + error); for (int i = 0; i < challenge; ++i) q.next_challenge();
        const auto side_ = [&](bool crown) { for (int lap = 0; lap < static_cast<int>(kLaps.size()); ++lap) { if (!fine && (lap == 3 || lap == 4)) continue; q.next_lap(lap - q.lap()); for (int again = 0; again < 2; ++again) for (int r = 0; r < static_cast<int>(q.sheet().rounds.size()); ++r) { q.next_round(r - q.round_at()); if (q.round().below() == crown) continue; for (int k = 0; k < (lap < 2 ? 60 : lap == 5 ? 3 : 1); ++k) { if (lap < 2 && q.to_go() < kLaps[static_cast<std::size_t>(lap)].bite) break; if (!q.work(&error)) { check(lap < 2, "a fine lap always works: " + error); break; } } } } };
        side_(false); check(!q.judge().pro, "half a gem"); q.next_round(99); check(!q.work(&error) && error.find("turn the stone over") != std::string::npos, "the crown is under the stick"); check(q.transfer(wax, &error), error); check(!q.transfer(wax, &error), "only once"); q.next_round(-99); check(!q.work(&error), "the pavilion is in the glue"); if (put_right) q.cheat(-q.piece().turned()); side_(true); return q; };
      Game good = cut(false, true, true); const Score a = good.judge(); check(a.pro && a.polish > 0.95F && a.match > 0.9F && a.light > 0.85F && a.left > 0.15F && a.left < 0.45F, "a pro cut: " + good.status()); const Score b = cut(false, false, true).judge(), c = cut(false, true, false).judge(); check(b.match < a.match - 0.1F && b.points < a.points, "a turned crown shows: " + b.words); check(c.polish < 0.7F && !c.pro, "a lap left out leaves its scratches: " + c.words);
      const auto out = grown(good, true); check(out.gem && std::abs(out.gem->piece.reach({1, 0, 0}) - good.piece().reach({1, 0, 0})) < 0.002F && out.gem->piece.form().size() == good.piece().form().size(), "the grown gem is the one that was cut"); Game back(rules, all, 1U); check(back.load(good.save(), &error), error); check(back.save() == good.save() && back.make() == good.make(), "the same after a restart"); back.lay_down(out.gem); check(std::abs(back.judge().points - a.points) < 1.0F, "and worth the same: " + std::to_string(back.judge().points)); check(good.finish().pro && good.pro_cuts() == 1, "it counts towards the wood"); }
    { // The challenge: a princess passes with every facet in its place, and one mistake fails for a reason; the display case keeps both
      const auto done = [&](bool wax, bool put_right, bool fine) { Game q(rules, all, 1U); check(q.take("rough-amethyst", &error), error); q.lay_down(grown(q, true).gem); q.choose(Machine::Facet); q.next_challenge(); check(q.challenge() == 0 && q.sheet_at() == 0, "a round brilliant first"); q.next_challenge(); check(std::string(q.sheet().name) == "princess", "then a princess");
        const auto side_ = [&](bool crown) { for (int lap = 0; lap < static_cast<int>(kLaps.size()); ++lap) { if (!fine && (lap == 3 || lap == 4)) continue; q.next_lap(lap - q.lap()); for (int again = 0; again < 2; ++again) for (int r = 0; r < static_cast<int>(q.sheet().rounds.size()); ++r) { q.next_round(r - q.round_at()); if (q.round().below() == crown) continue; for (int k = 0; k < (lap < 2 ? 60 : lap == 5 ? 3 : 1); ++k) { if (lap < 2 && q.to_go() < kLaps[static_cast<std::size_t>(lap)].bite) break; if (!q.work(&error)) break; } } } };
        side_(false); check(q.transfer(wax, &error), error); q.next_round(-99); if (put_right) q.cheat(-q.piece().turned()); side_(true); return q; };
      Game good = done(false, true, true); for (const auto& c : good.check_cut()) check(c.good, std::string(c.name) + ": " + c.words); const auto before = good.piece(); const float unit = good.gem()->unit; const Score s = good.finish("2026-12-27"); check(s.stars == 3 && good.challenge_stars()[1] == 3, "three stars: " + s.words);
      check(good.shelf().size() == 1U && good.shelf().front().cut == "princess" && good.shelf().front().day == "2026-12-27" && good.shelf().front().stars == 3, "it lies in the case");
      { PlantSpec spec; PlantAsset out; std::istringstream in(good.shelf().front().make); in >> spec.species; for (std::string w; in >> w;) { const auto at = w.find('='); if (w.substr(0, at) == "seed") spec.seed = static_cast<std::uint32_t>(std::stoul(w.substr(at + 1U))); else spec.settings[w.substr(0, at)] = w.substr(at + 1U); }
        check(grow_plant(spec, out, &error) && out.gem, "the kept stone grows: " + error); if (out.gem) { check(out.gem->piece.form().size() == before.form().size() && std::abs(out.gem->unit - unit) < 1.0e-6F, "with the same facets"); for (const auto& f : before.form()) { check(std::abs(out.gem->piece.reach(f.n) - before.reach(f.n)) < 0.003F, "of the same size"); check(std::abs(dve::geo::GemWorkpiece::polish_of(std::max(out.gem->piece.scratch(f.n), 0.4F)) - dve::geo::GemWorkpiece::polish_of(std::max(before.scratch(f.n), 0.4F))) < 0.03F, "and polish"); } } }
      Game back(rules, all, 1U); check(back.load(good.save(), &error), error); check(back.save() == good.save() && back.shelf().size() == 1U && back.challenge_stars()[1] == 3, "the case after a restart");
      for (const char* bad : {"kept a b", "kept a b c 1 2 3 4 0 0 9 gem:amethyst size=0.03", "kept a b c 1 2 3 4 0 0 1 rm size=1", "stars heart 2", "stars princess 7", "trial 9 0.5", "trial 1 nan", "challenge star"}) { Game keep = back; check(!keep.load(good.save() + bad + "\n", &error) && keep.save() == back.save(), std::string("a damaged line changes nothing: ") + bad); }
      Game turned = done(false, false, true), hasty = done(false, true, false), shifted = done(true, true, true); const auto wrong = [&](Game& g, const char* what) { bool found = false; for (const auto& c : g.check_cut()) found = found || (!c.good && std::string(c.name) == what); check(found, std::string(what) + " goes wrong"); check(g.finish().stars == 0 && g.challenge_stars()[1] == 0 && g.shelf().size() == 1U, "not passed, but kept"); }; wrong(turned, "facets"); wrong(hasty, "polish"); wrong(shifted, "rim");
    }
    { // The opal trial: the same stone for everybody, and a best cut that a careful player can reach and a blind one cannot
      Game a(rules, all, 1U), b(rules, all, 99U); b.take_next(); b.take_next(); b.take_next(); check(a.next_trial(&error) && b.next_trial(&error), error); check(a.trial() == 0 && a.make() == b.make(), "the same stone"); const auto rough_ = grown(a, true); a.lay_down(rough_.gem); const auto best = best_opal(*rough_.gem, rules), again = best_opal(*rough_.gem, rules); check(best.steps == again.steps && best.points > 85.0F && best.carats > 5.0F, "the best is worth the search and always the same: " + std::to_string(best.points));
      { auto same = rough_.gem->piece; std::string why; check(dve::geo::work_gem(same, best.steps, why), "its steps can be done: " + why); const Score s = judge_opal(*rough_.gem, same, rough_.gem->look(rough_.gem->piece).volume, rules); check(std::abs(s.dollars - best.dollars) < 0.01F * best.dollars, "and give what was promised: " + std::to_string(s.dollars) + " of " + std::to_string(best.dollars)); }
      { // the scale: climbs, settles, takes the zero, shows what was ground away
        Scale scale; const auto wait = [&] { int n = 0; while (!scale.settled() && n < 300) { scale.tick(1.0 / 60.0); ++n; } return n; }; check(scale.text() == "0.00", "an empty pan shows nothing: " + scale.text());
        scale.load(4.8252); scale.tick(1.0 / 60.0); check(!scale.settled() && scale.text() != "24.13", "it takes a moment"); const int n = wait(); check(n > 15 && n < 120 && scale.text() == "24.13", "24.13 carats after " + std::to_string(n) + " pictures: " + scale.text());
        scale.next_unit(); check(scale.text() == "4.826" && std::string(scale.unit_name()) == "g", "in grams: " + scale.text()); scale.next_unit(-1); scale.zero(); check(scale.text() == "0.00" && scale.zeroed(), "set to zero");
        scale.load(3.8252); (void)wait(); check(scale.text() == "-5.00", "a gram less is five carats: " + scale.text()); scale.load(500.0); (void)wait(); check(scale.text() == "EEEE", "too heavy: " + scale.text());
        Game g({}, {}, 1U); check(g.take(kTrials[0].preset), "a stone"); g.lay_down(rough_.gem); const double was = g.grams(); check(was > 1.0 && was < 200.0, "a rough weighs something: " + std::to_string(was)); g.choose(Machine::Saw); g.more(0.3F); check(g.work(), "sawn");
        check(g.grams() < was && std::abs(g.grams() * 5.0 - static_cast<double>(g.judge().carats)) < 0.01, "less after the saw, and the same as the judge says: " + std::to_string(g.grams() * 5.0) + " and " + std::to_string(g.judge().carats)); }
      Game blind = a; blind.choose(Machine::Saw); blind.aim(0.0F, -180.0F); check(blind.work(&error), error); blind.choose(Machine::Dome); check(blind.work(&error), error); const Score s = blind.finish(); check(s.share < 0.5F && blind.trial() < 0 && blind.shelf().size() == 1U, "a blind cut wastes it: " + s.words);
      Game back(rules, all, 5U); check(back.load(a.save(), &error) && back.trial() == 0 && back.make() == a.make(), "the trial after a restart: " + error); for (int i = 0; i < static_cast<int>(kTrials.size()); ++i) { check(a.trial() == i, "one after another"); check(a.next_trial(&error), error); } check(a.trial() < 0, "then the usual box"); }
    { // Sawing one side moves a centred dome, and no other
      dve::geo::GemWorkpiece g{dve::geo::make_gem_cut(*dve::geo::find_gem_cut("rough"), {}).form}; check(g.saw({0, -1, 0}, 0.4F) && g.saw({1, 0, 0}, 0.2F), "sawn"); auto c = g; check(g.cab(1.3F, 0.12F) && c.cab(1.3F, 0.12F, "oval", true), "domed"); check(std::abs(g.origin().x) < 1.0e-6F && c.origin().x < -0.1F && c.dome().x > 1.3F * g.dome().x, "the dome finds the room that is left"); }
}

// Water off a table mountain, smooth and as cubes
void waterfalls() {
    const std::string land("DVE_VEGETATION 1\nfield size=300 spacing=2\nlight sky=scene\nground soil=loam hills=0\nmesa x=0 z=0 radius=30 height=40 edge=5\nlayer a density=0.0005 spacing=8\nplant flower:buttercup most=0.2\n");
    for (const std::string cubes : {"0", "1"}) {
        std::string why; const auto field = load_vegetation(land + "waterfall x=0 z=0 toward=90 width=8 voxels=" + cubes + "\n", std::nullopt, &why);
        if (!field || !field->water) { check(false, "a waterfall did not load: " + why); continue; }
        const auto& b = field->water->bounds; check(field->water->submeshes.size() == 1U && b.maximum.y > 38.0F && b.minimum.y < 5.0F && b.minimum.x > 10.0F && b.maximum.x < 100.0F, "a waterfall of " + cubes + " m cubes does not run from the top to the ground");
        check(field->water->materialBindings.back().flow.y != 0.0F && !field->water->images.empty(), "falling water that does not flow");
    }
    std::string why; check(!load_vegetation("DVE_VEGETATION 1\nfield size=300 spacing=2\nground soil=loam hills=0\nlayer a density=0.0005 spacing=8\nplant flower:buttercup\nwaterfall x=0 z=0\n", std::nullopt, &why) && why.find("does not drop") != std::string::npos, "water on flat ground: " + why);
    check(!load_vegetation(land + "waterfall x=0 z=0 toward=90 width=8 voxels=0.001\n", std::nullopt, &why) && why.find("millions") != std::string::npos, "cubes too small: " + why);
    check(!load_vegetation(land + "ground none\nwaterfall x=0 z=0 toward=90 width=8\n", std::nullopt, &why), "a waterfall without ground: " + why);
}

// Grown plants on disk, a budget of triangles, and land with a valley, a river and a mesa
void store() {
    const auto folder = std::filesystem::temp_directory_path() / ("dve_plants_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())); std::string error;
    PlantSpec spec; spec.species = "flower:buttercup"; PlantAsset plain, first, again; check(grow_plant(spec, plain, &error), error);
    set_plant_store({{}, folder}); check(grow_or_fetch_plant(spec, first, &error), error); const auto file = folder / plant_store_name(spec);
    check(std::filesystem::is_regular_file(file), "a grown plant is kept"); check(read_plant(write_plant(plain), again), "what is written can be read");
    check(write_plant(again) == write_plant(plain) && write_plant(first) == write_plant(plain), "a plant from disk is the plant that grew");
    PlantSpec other = spec; other.settings["autumn"] = "0.5"; check(plant_store_name(other) != plant_store_name(spec) && plant_store_name(spec, 1000U) != plant_store_name(spec), "another recipe has another name");
    { std::fstream damage(file, std::ios::in | std::ios::out | std::ios::binary); damage.seekp(200); damage.put('\x5A'); damage.put('\x5B'); } // it grows again
    again = {}; check(grow_or_fetch_plant(spec, again, &error) && write_plant(again) == write_plant(plain), "a damaged file is not used");
    auto cut = write_plant(plain); cut.resize(cut.size() / 2U); check(!read_plant(cut, again) && !read_plant(std::span<const std::byte>{}, again), "half a file is not a plant");
    PlantAsset lying = plain; lying.materials[0].plain.width = 4096U; lying.materials[0].plain.height = 4096U; // claims texels it does not hold
    check(!read_plant(write_plant(lying), again), "a plant file claiming texels it does not hold is not used");
    lying = plain; lying.heightMeters = std::numeric_limits<float>::quiet_NaN();
    check(!read_plant(write_plant(lying), again), "a plant file with no height is not used");
    std::size_t loose = 0U; for (const auto& e : std::filesystem::directory_iterator(folder)) loose += e.path().extension() == ".part" ? 1U : 0U; check(loose == 0U, "nothing half written is left");
    set_plant_store({}); std::error_code problem; std::filesystem::remove_all(folder, problem);

    PlantAsset light = plain; limit_plant(light, 200U); check(sound(light, "a light buttercup"), "a light plant holds together");
    check(light.levels.size() == plain.levels.size() && light.triangles(0) <= 320U && light.triangles(0) >= 60U && plain.triangles(0) > 400U, "the budget is kept: " + std::to_string(light.triangles(0)) + " of " + std::to_string(plain.triangles(0)));

    const std::string text("DVE_VEGETATION 1\nfield size=400 spacing=2\nlight sky=scene\nground soil=loam hills=0\nvalley width=80 slope=80 rise=30\nriver width=12 depth=2 level=-1\nmesa x=120 z=0 radius=25 height=40 edge=4\nlayer a density=0.0005 spacing=8\nplant flower:buttercup most=0.2\n");
    const auto field = load_vegetation(text, std::nullopt, &error); check(field != nullptr, error); if (!field) return;
    check(field->water != nullptr && field->ground != nullptr, "a river has water");
}

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "forms";
    if (what == "kinds") every_kind(argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U);
    else if (what == "produce" || what == "produce-dials") produce(what == "produce-dials", argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U); else if (what == "corks" || what == "woodland") (what == "corks" ? corks : woodland)(argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U);
    else if (what == "orchards") orchards(argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U); else if (what == "bends") bends(argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U); else if (what == "garden" || what == "garden-dials") garden(what == "garden-dials", argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U); else if (what == "marbles" || what == "marble-dials") marbles(what == "marble-dials");
    else if (what == "store") store(); else if (what == "waterfalls") waterfalls(); else if (what == "drips") drips(); else if (what == "lights") lights(); else if (what == "gem-cuts") gemCuts(); else if (what == "lapidary") lapidaryGame(); else if (what == "facets") facetGame(); else if (what == "gems") gems(); else if (what == "jaspers") jaspers();
    else if (what == "forms") { forms(); solids(); } else if (what == "quarries" || what == "quarry-dials" || what == "quarry-looks") quarries(what); else if (what == "banks" || what == "bank-dials") banks(what == "bank-dials", argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U); else if (what == "roots") roots(); else if (what == "burls") burls(); else if (what == "stone-trees") stoneTrees(); else if (what == "vessels") vessels(); else if (what == "picture-glass") pictureGlass(); else if (what == "stone-guests") stoneGuests(); else if (what == "tree-bark") treeBark(); else if (what == "closed") closed_and_still(); else if (what == "repeats") repeats(); else if (what == "dials") dials(); else if (what == "caves") caves(false); else if (what == "ice") ice(false); else if (what == "ice-dials") ice(true); else if (what == "soil") soil(false); else if (what == "soil-dials") soil(true); else if (what == "cave-dials") caves(true); else if (what == "presets") presets(); else if (what == "every-slab") every_slab(argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U); else if (what == "slabs") slabs(false); else if (what == "walls" || what == "wall-dials" || what == "wall-looks") walls(what); else if (what == "slab-dials") slabs(true); else if (what == "cave-rocks") caveRocks(false); else if (what == "cave-rock-dials") caveRocks(true); else if (what == "hollows") hollows(false); else if (what == "hollow-dials") hollows(true); else if (what == "lodes") lodes(false); else if (what == "lode-dials") lodes(true); else if (what == "crystals") crystals(); else if (what == "pockets") pockets(); else if (what == "metals") metals(); else if (what == "ores") ores(); else if (what == "ore-dials") ore_dials(); else if (what == "cliffs" || what == "columns") cliffs(what == "columns"); else if (what == "mistakes") mistakes(); else if (what == "scenes") scenes(); else { std::cerr << "unknown part " << what << '\n'; return 2; }
    if (failures == 0) std::cout << "vegetation tests passed: " << what << '\n';
    return failures == 0 ? 0 : 1;
}
