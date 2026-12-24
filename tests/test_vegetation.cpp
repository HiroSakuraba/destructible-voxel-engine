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
void mistakes() {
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
    else if (what == "forms") { forms(); solids(); } else if (what == "closed") closed_and_still(); else if (what == "repeats") repeats(); else if (what == "dials") dials(); else if (what == "caves") caves(false); else if (what == "cave-dials") caves(true); else if (what == "lodes") lodes(false); else if (what == "lode-dials") lodes(true); else if (what == "crystals") crystals(); else if (what == "pockets") pockets(); else if (what == "metals") metals(); else if (what == "ores") ores(); else if (what == "ore-dials") ore_dials(); else if (what == "cliffs" || what == "columns") cliffs(what == "columns"); else if (what == "mistakes") mistakes(); else if (what == "scenes") scenes(); else { std::cerr << "unknown part " << what << '\n'; return 2; }
    if (failures == 0) std::cout << "vegetation tests passed: " << what << '\n';
    return failures == 0 ? 0 : 1;
}
