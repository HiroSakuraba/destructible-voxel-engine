// Every maker grows, the same seed gives the same plant, both forms (polygons, voxels) hold together, dials do
// something, and mistakes are explained.
#include "dve/vegetation.hpp"
#include "dve/geology/mineral_specimens.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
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
        bool made = false; for (const char* f : {"trunk:", "stone:", "cliff:", "specimen:", "metal:", "ore:", "fungus:", "moss:", "lichen:", "grass:"}) made = made || s.name.starts_with(f);
        if (!made || n++ % parts != part) continue;
        if (s.name.starts_with("cliff:")) { sound(grow(s.name, {{"map", "128"}, {"width", "3"}, {"tall", "2"}}), s.name); continue; }
        sound(grow(s.name, s.name.starts_with("grass:") ? std::map<std::string, std::string>{} : std::map<std::string, std::string>{{"map", "128"}}), s.name);
    }
    check(n > 150U, "the list of made kinds is short");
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
void changes(const std::string& species, const std::map<std::string, std::string>& plain, std::initializer_list<std::pair<const char*, const char*>> dials) {
    const PlantAsset a = grow(species, plain); sound(a, species); for (const auto& [d, v] : dials) { auto set = plain; set[d] = v; const PlantAsset b = grow(species, set); check(sound(b, species + " with " + d + "=" + v) && !same(a, b), species + ": " + d + " changes nothing"); }
}
void crystals() {
    const std::map<std::string, std::string> plain{{"map", "128"}}; const PlantAsset geode = grow("specimen:geode", plain); check(geode.crystals && geode.crystals->scene->crystals.size() > 200U, "a geode has few crystals");
    if (geode.crystals) {
        const auto mesh = crystals_to_polygons(*geode.crystals, 1U); check(mesh && !mesh->indices.empty() && mesh->crystals && !mesh->crystals->shadow, "crystals as polygons");
        const auto cubes = crystals_to_voxels(*geode.crystals, 0.003F, 2U); check(cubes && cubes->object.occupied_voxel_count() > 1000U && cubes->crystals, "crystals as voxels");
    }
    both_forms("specimen:dogtooth", 0.006F, plain); check(grow("specimen:geode", {{"map", "128"}, {"crystals", "0"}}).crystals == nullptr, "crystals=0 still grew some");
    changes("specimen:seam", plain, {{"size", "0.2"}, {"open", "0.5"}, {"crystal_size", "0.7"}, {"scattered", "0"}, {"rust", "1"}, {"dirt", "0"}, {"crumbly", "0"}, {"holes", "1"}, {"collar", "0"}, {"rind", "2"}, {"crystal_stain", "0"}, {"clarity", "1"}, {"crystal_damage", "0"}, {"quartz", "amethyst"}, {"rock_color", "#3366aa"}, {"rust_color", "#33aa66"}, {"crust_color", "#33aa66"}});
}
void pockets() {
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}, {"pocket", "0.6"}}; const PlantAsset a = grow("cliff:pegmatite", plain); check(sound(a, "cliff:pegmatite") && a.crystals && a.crystals->scene->crystals.size() > 60U && a.materials.size() == 6U, "a pocket has few crystals");
    check(grow("cliff:granite", {{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}).crystals == nullptr, "plain granite has crystals");
    changes("cliff:pegmatite", plain, {{"pocket", "0.4"}, {"vein_width", "0.4"}, {"vein_dip", "60"}, {"quartz_veins", "0"}, {"crystals", "0.3"}, {"crystal_size", "0.6"}, {"feldspar", "0.3"}, {"smoke", "0"}, {"clay", "0"}, {"feldspar_color", "#66aa88"}, {"lining", "quartz"}, {"scattered", "2"}});
}
void metals() {
    const std::map<std::string, std::string> plain{{"map", "128"}}; both_forms("metal:platinum", 0.002F, plain); both_forms("metal:osmium", 0.003F, plain); both_forms("metal:meteorite", 0.002F, plain); bool bare = false; for (const auto& m : grow("metal:gold", plain).materials) bare = bare || m.metal; check(bare, "gold is not a metal");
    changes("metal:copper", plain, {{"size", "0.3"}, {"amount", "0.5"}, {"grain", "2"}, {"polish", "0"}, {"tarnish", "1"}, {"rock", "0"}, {"flat", "1"}, {"metal_color", "#33aa66"}, {"tarnish_color", "#33aa66"}, {"rock_color", "#3366aa"}}); changes("metal:gold_crystals", plain, {{"steps", "0"}}); changes("metal:platinum", plain, {{"pits", "0"}});
}
void ores() {
    const std::map<std::string, std::string> plain{{"map", "128"}}; both_forms("ore:galena", 0.004F, plain); both_forms("ore:mica", 0.004F, plain);
    const PlantAsset pyrite = grow("ore:pyrite", plain); std::string why; const auto cubes = voxelize_plant(pyrite, 0.003F, 3U, &why); check(cubes.has_value(), "ore as voxels: " + why); if (!cubes) return;
    bool bare = false; for (const auto& m : cubes->materials) bare = bare || m.metallic > 0.5F; check(bare, "voxels of pyrite are not metal"); PlantAsset built; check(plant_of_voxels(pyrite, *cubes, built, &why) && built.materials.back().metal, "drawn voxels of pyrite are not metal");
    check(grow("ore:mica", plain).crystals != nullptr, "mica has no clear sheets");
}
void ore_dials() {
    const std::map<std::string, std::string> plain{{"map", "128"}};
    changes("ore:galena", plain, {{"size", "0.3"}, {"ore", "0.9"}, {"crystals", "0.4"}, {"crystal_size", "0.6"}, {"polish", "0"}, {"tarnish", "1"}, {"rust", "0.8"}, {"rough", "0"}, {"holes", "0.8"}, {"grain", "2.5"}, {"pale", "0"}, {"metal_color", "#aa8833"}, {"rock_color", "#3366aa"}, {"rust_color", "#33aa66"}, {"pale_color", "#aa3333"}, {"clarity", "1"}}); changes("ore:pyrite", plain, {{"metal_color2", "#33aa66"}});
}
// Ore veins in rock faces: metal shows, crystals stand on it, both forms know what is inside, every dial works
void lodes(bool dials) {
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "2"}, {"tall", "1.6"}, {"ore", "galena"}};
    if (dials) { changes("cliff:limestone", plain, {{"ore", "copper_in_basalt"}, {"ore_width", "0.5"}, {"ore_veins", "2"}, {"ore_dip", "10"}, {"ore_x", "0.2"}, {"ore_y", "0.7"}, {"ore_rich", "0.95"}, {"ore_hollows", "0"}, {"ore_relief", "0"}, {"ore_threads", "0"}, {"ore_scattered", "0"}, {"ore_stain", "0"}, {"ore_gangue_color", "#3366aa"}, {"ore_size", "0.6"}, {"ore_crystals", "0.3"}, {"ore_polish", "0"}, {"ore_rust", "0.9"}, {"ore_metal_color", "#aa8833"}}); return; }
    const PlantAsset bare = grow("cliff:limestone", {{"map", "128"}, {"width", "2"}, {"tall", "1.6"}}), a = grow("cliff:limestone", plain); check(sound(a, "cliff with galena") && a.materials.size() == bare.materials.size() + 5U, "a vein brings five materials");
    std::size_t metal = 0; for (const auto& m : a.materials) metal += m.metal ? 1U : 0U; check(metal == 3U, "a vein of galena is not metal"); std::string why; const auto cubes = voxelize_plant(a, 0.02F, 3U, &why); check(cubes.has_value(), "cliff with ore as voxels: " + why); if (cubes) { bool shines = false; for (const auto& m : cubes->materials) shines = shines || m.metallic > 0.5F; check(shines, "voxels of the vein are not metal"); }
    auto both = plain; both["ore"] = "mica"; both["pocket"] = "0.5"; both["lining"] = "quartz"; const PlantAsset p = grow("cliff:granite", both); check(sound(p, "vein and pocket in one face") && p.crystals != nullptr, "vein and pocket in one face");
}
// Cave formations: every kind grows, a walled one is a room with air in it, in both forms, every dial works
void caves(bool dials) {
    const std::map<std::string, std::string> plain{{"map", "128"}, {"width", "1.6"}, {"deep", "1.4"}, {"tall", "1.4"}, {"straws", "6"}, {"icicles", "6"}, {"stalactites", "4"}, {"draperies", "2"}, {"stalagmites", "4"}, {"columns", "1"}, {"flowstone", "1"}, {"popcorn", "40"}, {"shelves", "1"}, {"blades", "1"}, {"clouds", "6"}, {"fringe", "1"}, {"ridges", "2"}, {"grapes", "150"}, {"coat", "0.3"}, {"pearls", "3"}, {"rafts", "0"}};
    if (dials) { changes("cave:chamber", plain, {{"clouds", "0"}, {"fringe", "0"}, {"ridges", "5"}, {"grapes", "40"}, {"grape_size", "2"}, {"coat", "1"}, {"coat_level", "0.6"}, {"crust", "1"}, {"pearls", "0"}, {"rafts", "9"}, {"cracks", "1"}, {"scallops", "3"}, {"scallop_size", "0.05"}, {"curtains", "12"}, {"joints", "1"}, {"layers", "1"}, {"pits", "1"}, {"silt", "0"}, {"silt_color", "#3366aa"}, {"width", "2"}, {"tall", "1.7"}, {"deep", "1.8"}, {"hill", "0.2"}, {"pools", "0"}, {"pool_size", "0.5"}, {"pool_depth", "0.2"}, {"murk", "0.6"}, {"ripples", "0.8"}, {"water_color", "#3366aa"}, {"straws", "9"}, {"icicles", "0"}, {"stalactites", "9"}, {"draperies", "5"}, {"stalagmites", "1"}, {"columns", "0"}, {"flowstone", "3"}, {"popcorn", "300"}, {"shelves", "3"}, {"blades", "3"}, {"stretch", "0.6"}, {"thick", "1.5"}, {"tiers", "0"}, {"flutes", "0"}, {"knobs", "1"}, {"rough", "0"}, {"size", "2"}, {"wet", "0"}, {"stain", "1"}, {"white", "1"}, {"glow", "0"}, {"calcite_color", "#3366aa"}, {"calcite_color2", "#3366aa"}, {"rust_color", "#3366aa"}, {"rock_color", "#3366aa"}, {"rock_color2", "#3366aa"}}); changes("cave:stalactites", plain, {{"wall", "1"}}); return; }
    for (const char* kind : {"stalactites", "straws", "draperies", "stalagmites", "column", "flowstone", "shelfstone", "popcorn", "salt", "gypsum", "clouds", "fringe", "grapes", "bottlebrush", "crust", "silt", "bedrock", "sandstone", "scalloped", "chamber"}) { const std::string name = std::string("cave:") + kind; check(sound(grow(name, plain), name), name + " is broken"); }
    const PlantAsset a = grow("cave:chamber", plain); check(a.inside && a.inside({0.0F, 5.0F, 0.0F}).stone && !a.inside({0.0F, 5.0F, 0.0F}).air, "no rock above the room"); std::size_t open = 0; for (int i = 0; i < 200; ++i) open += a.inside({-0.5F + 0.005F * static_cast<float>(i), 0.75F, 0.1F}).air ? 1U : 0U; check(open > 100U, "no air in the room");
    std::string why; const auto cubes = voxelize_plant(a, 0.03F, 5U, &why); check(cubes.has_value(), "cave as voxels: " + why);
    // Water stands in the hollow and nowhere else, in both forms
    check(a.crystals && a.crystals->keep && a.crystals->scene->crystals.size() >= 1U, "no pool in the chamber"); if (!a.crystals || !a.crystals->keep) return;
    const auto sheet = crystals_to_polygons(*a.crystals, 1U); check(sheet && !sheet->indices.empty() && sheet->crystals && !sheet->crystals->shadow, "water as polygons"); const auto pool = crystals_to_voxels(*a.crystals, 0.03F, 2U); std::size_t filled = 0, dry = 0;
    for (const auto& [key, brick] : pool->object.bricks()) { const auto& cells = brick.materials(); for (std::size_t i = 0; i < cells.size(); ++i) { if (cells[i] == kAirMaterial) continue; ++filled; const Int3 l = local_from_index_unchecked(static_cast<std::uint16_t>(i)); constexpr auto edge = static_cast<std::int32_t>(kBrickDim); const Float3 p{(static_cast<float>(key.x * edge + l.x) + 0.5F) * 0.03F, (static_cast<float>(key.y * edge + l.y) + 0.5F) * 0.03F, (static_cast<float>(key.z * edge + l.z) + 0.5F) * 0.03F}; dry += p.y > 0.46F || !a.crystals->keep(p) ? 1U : 0U; } }
    check(filled > 100U && dry == 0U, "water as voxels leaves its hollow"); check(grow("cave:straws", plain).crystals == nullptr, "straws come with a pool");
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
        std::size_t icy = 0, rest = 0; for (const auto& v : a.levels.front().vertices) ((v.shade >> 12U & 15U) != 0U ? icy : rest) += 1U; check(icy > 200U, name + " has no ice: " + std::to_string(icy)); check(std::string(kind).starts_with("snow") || rest > 20U, name + " has no floor of stones");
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
    refuses("crystal:topaz", {{"growth", "9"}}, "growth must be"); refuses("crystal:glass", {}, "no crystal is called");
    // A camera that finds its own place: the thing fills the picture
    if (stone) { const auto field = load_vegetation(preset_scene(*stone, 0.01F), std::nullopt, &why); check(field && field->viewpoints.size() == 1U && field->instance_count() == 1U, "the scene of a preset: " + why); if (field) { const auto& v = field->viewpoints.front(); const float far = std::hypot(v.position.x - v.target.x, v.position.y - v.target.y, v.position.z - v.target.z), high = 2.0F * far * std::tan(0.5F * v.verticalFieldOfViewRadians), tall = field->groups.front().plant->heightMeters; check(high > tall && high < 6.0F * tall, "the camera of a preset stands " + std::to_string(far) + " m away"); } }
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
    for (const char* bad : {"DVE_VEGETATION 1\nfield size=6\nplace stone:river x=0 z=0 sparkle=1\n", "DVE_VEGETATION 1\nfield size=-6\n", "nothing\n", "DVE_VEGETATION 1\nplace nothing:here x=0 z=0\n"}) { error.clear(); check(load_vegetation(bad, std::nullopt, &error) == nullptr && !error.empty(), std::string("accepted: ") + bad); }
}
} // namespace

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "forms";
    if (what == "kinds") every_kind(argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 0U, argc > 3 ? static_cast<std::size_t>(std::atoi(argv[3])) : 1U);
    else if (what == "forms") { forms(); solids(); } else if (what == "closed") closed_and_still(); else if (what == "repeats") repeats(); else if (what == "dials") dials(); else if (what == "caves") caves(false); else if (what == "ice") ice(false); else if (what == "ice-dials") ice(true); else if (what == "cave-dials") caves(true); else if (what == "presets") presets(); else if (what == "hollows") hollows(false); else if (what == "hollow-dials") hollows(true); else if (what == "lodes") lodes(false); else if (what == "lode-dials") lodes(true); else if (what == "crystals") crystals(); else if (what == "pockets") pockets(); else if (what == "metals") metals(); else if (what == "ores") ores(); else if (what == "ore-dials") ore_dials(); else if (what == "cliffs" || what == "columns") cliffs(what == "columns"); else if (what == "mistakes") mistakes(); else if (what == "scenes") scenes(); else { std::cerr << "unknown part " << what << '\n'; return 2; }
    if (failures == 0) std::cout << "vegetation tests passed: " << what << '\n';
    return failures == 0 ? 0 : 1;
}
