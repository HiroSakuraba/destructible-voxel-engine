// Every maker grows, the same seed gives the same plant, both forms (polygons, voxels) hold together, dials do
// something, and mistakes are explained.
#include "dve/vegetation.hpp"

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
    for (std::size_t m = 0; m < a.materials.size(); ++m) if (a.materials[m].baseColor.texels != b.materials[m].baseColor.texels || a.materials[m].normal.texels != b.materials[m].normal.texels) return false;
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
        bool made = false; for (const char* f : {"trunk:", "stone:", "cliff:", "fungus:", "moss:", "lichen:", "grass:"}) made = made || s.name.starts_with(f);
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
    check(longest > 0.65F, "no long row of cubes to try"); check(std::abs(side - whole) < 0.01F * whole, "a box of voxels has holes");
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
    for (const char* s : {"trunk:pine", "stone:gneiss", "moss:cushion", "grass:foxtail", "fungus:fly-agaric", "cliff:columns"}) {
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
void mistakes() {
    refuses("trunk:nothing", {}, "no bark is called"); refuses("stone:cheese", {}, "no stone is called"); refuses("stone:granite", {{"finish", "wet"}}, "finish must be"); refuses("stone:granite", {{"vein", "jam"}}, "no vein is called");
    refuses("cliff:cheese", {}, "no cliff is called"); refuses("cliff:shale", {{"dip", "120"}}, "dip must be"); refuses("cliff:shale", {{"dipp", "1"}}, "dipp");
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
    else if (what == "forms") { forms(); solids(); } else if (what == "closed") closed_and_still(); else if (what == "repeats") repeats(); else if (what == "dials") dials(); else if (what == "cliffs" || what == "columns") cliffs(what == "columns"); else if (what == "mistakes") mistakes(); else if (what == "scenes") scenes(); else { std::cerr << "unknown part " << what << '\n'; return 2; }
    if (failures == 0) std::cout << "vegetation tests passed: " << what << '\n';
    return failures == 0 ? 0 : 1;
}
