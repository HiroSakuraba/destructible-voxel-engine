// Grows one plant and writes it as voxels (.dvox) or polygons (.dmesh), or lists the species.
#ifdef DVE_HAVE_SNOWFLAKE_GPU
#include "dve/cryo/snowflake_gpu.hpp"
#endif
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>

#include "dve/dvox.hpp"
#include "dve/vegetation.hpp"

namespace {
std::string json(const std::string& s) { std::string out = "\""; for (const char c : s) { if (c == '"' || c == '\\') out.push_back('\\'); if (static_cast<unsigned char>(c) >= 32U) out.push_back(c); } return out + '"'; }
std::string about(const dve::vegetation::PlantPreset& p) {
    std::string s = "{\"name\": " + json(p.name) + ", \"group\": " + json(p.group) + ", \"about\": " + json(p.about) + ", \"tags\": [";
    for (std::size_t i = 0; i < p.tags.size(); ++i) s += (i > 0U ? ", " : "") + json(p.tags[i]);
    s += "], \"species\": " + json(p.spec.species) + ", \"settings\": {"; bool first = true;
    for (const auto& [k, v] : p.spec.settings) { s += (first ? "" : ", ") + json(k) + ": " + json(v); first = false; }
    return s + "}, \"voxel_metres\": " + std::to_string(p.voxelMeters) + ", \"place_line\": " + json("place preset:" + p.name + " x=0 z=0") + "}";
}
} // namespace

int main(int argc, char** argv) {
#ifdef DVE_HAVE_SNOWFLAKE_GPU
    (void)dve::cryo::use_snowflake_gpu(); // without a card the processor grows them
#endif
    using namespace dve::vegetation;
    PlantSpec spec; std::string out, find, maps, drips; float voxel = 0.0F; std::size_t level = 0; bool list = false, presets = false, asJson = false, asTable = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; const auto equals = a.find('=');
        const auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--list") { list = true; if (i + 1 < argc && argv[i + 1][0] != '-') find = value(); }
        else if (a == "--presets") { presets = true; while (i + 1 < argc && argv[i + 1][0] != '-') find += (find.empty() ? "" : " ") + value(); }
        else if (a == "--preset") { spec.species = value(); if (!spec.species.starts_with("preset:")) spec.species = "preset:" + spec.species; }
        else if (a == "--preset-folder") add_preset_folder(value());
        else if (a == "--json") asJson = true;
        else if (a == "--markdown") asTable = true;
        else if (a == "--species") spec.species = value();
        else if (a == "--seed") spec.seed = static_cast<std::uint32_t>(std::strtoul(value().c_str(), nullptr, 10));
        else if (a == "--height") spec.heightMeters = std::strtof(value().c_str(), nullptr);
        else if (a == "--film") spec.quality = PlantQuality::Film;
        else if (a == "--voxel") voxel = std::strtof(value().c_str(), nullptr);
        else if (a == "--level") level = std::strtoul(value().c_str(), nullptr, 10);
        else if (a == "--out") out = value();
        else if (a == "--maps") maps = value();
        else if (a == "--drips") drips = value();
        else if (equals != std::string::npos && equals > 0U) spec.settings[a.substr(0, equals)] = a.substr(equals + 1U);
        else {
            std::cerr << "dve_grow_plant --presets [words] [--json|--markdown]     find a ready-made thing by what it is\n"
                         "dve_grow_plant --preset mossy-river-stone --out stone.dvox|stone.dmesh|stone.veg   (.veg: a scene that shows it)\n"
                         "  [--preset-folder DIR]   .presets files of your own, before --preset or --presets\n"
                         "dve_grow_plant --list [text] [--json]\ndve_grow_plant --species \"Silver Birch\" --out birch.dvox|birch.dmesh\n"
                         "  [--seed N] [--height metres] [--voxel metres] [--level 0..] [--film] [setting=value ...]\n"
                         "  [--maps PREFIX]   write the maps of made leaves as .pam pictures\n"
                         "  [--drips FILE.csv]   write where water drips in a cave\n";
            return 2;
        }
    }
    std::string trouble; const auto known = plant_presets(&trouble); if (!trouble.empty()) std::cerr << "presets: " << trouble << '\n';
    if (presets) {
        const auto found = find_presets(find);
        if (asJson) { std::cout << "[\n"; for (std::size_t i = 0; i < found.size(); ++i) std::cout << "  " << about(found[i]) << (i + 1U < found.size() ? ",\n" : "\n"); std::cout << "]\n"; return 0; }
        std::map<std::string, std::vector<const PlantPreset*>> groups; for (const PlantPreset& p : found) groups[p.group].push_back(&p);
        if (asTable) { for (const auto& [group, all] : groups) { std::cout << "## " << group << "\n\n| Preset | What it is |\n| --- | --- |\n"; for (const PlantPreset* p : all) std::cout << "| `" << p->name << "` | " << p->about << " |\n"; std::cout << '\n'; } return 0; }
        for (const PlantPreset& p : found) std::cout << p.name << "  (" << p.group << ")  " << p.about << "\n    " << preset_line(p) << '\n';
        std::cout << found.size() << " of " << known.size() << " presets\n"; return found.empty() ? 1 : 0;
    }
    if (list && asJson) {
        bool first = true; std::cout << "[\n"; for (const SpeciesInfo& s : plant_species()) if (find.empty() || s.name.find(find) != std::string::npos || s.kind.find(find) != std::string::npos) { std::cout << (first ? "" : ",\n") << "  {\"name\": " << json(s.name) << ", \"kind\": " << json(s.kind) << '}'; first = false; }
        std::cout << "\n]\n"; return 0;
    }
    if (list) {
        for (const SpeciesInfo& s : plant_species()) if (find.empty() || s.name.find(find) != std::string::npos || s.kind.find(find) != std::string::npos) std::cout << s.name << "  (" << s.kind << ")\n";
        return 0;
    }
    PlantAsset plant; std::string error;
    if (spec.species.starts_with("preset:")) {
        const auto preset = plant_preset(spec.species, &error); if (!preset) { std::cerr << error << '\n'; return 1; }
        if (out.ends_with(".veg")) { std::ofstream to(out, std::ios::binary); to << preset_scene(*preset, voxel, spec.quality == PlantQuality::Film, &spec); std::cout << "scene -> " << out << '\n'; return to ? 0 : 1; }
        if (!(voxel > 0.0F)) voxel = preset->voxelMeters;
    }
    if (!(voxel > 0.0F)) voxel = 0.1F;
    if (!grow_plant(spec, plant, &error)) { std::cerr << error << '\n'; return 1; }
    std::cout << plant.species << ": " << plant.heightMeters << " m, triangles";
    for (std::size_t l = 0; l < plant.levels.size(); ++l) std::cout << ' ' << plant.triangles(l);
    std::cout << '\n';
    if (!drips.empty()) {
        std::ofstream to(drips, std::ios::binary); to << "x,y,z,lands_at,seconds,size,light,in_water\n"; for (const PlantDrip& d : plant.drips) to << d.tip.x << ',' << d.tip.y << ',' << d.tip.z << ',' << d.land << ',' << d.period << ',' << d.size << ',' << d.light << ',' << (d.pool ? 1 : 0) << '\n';
        std::cout << plant.drips.size() << " places drip -> " << drips << '\n'; if (!to) return 1;
    }
    if (!maps.empty()) for (std::size_t m = 0; m < plant.materials.size(); ++m) {
        const PlantMaterial& from = plant.materials[m];
        const auto write = [&](const PlantMap& map, const char* what) {
            if (map.empty() || (map.format != PlantMapFormat::Rgba8 && map.format != PlantMapFormat::Rgba8Srgb)) return;
            const std::string file = maps + "-" + std::to_string(m) + "-" + what + ".pam";
            std::ofstream to(file, std::ios::binary);
            to << "P7\nWIDTH " << map.width << "\nHEIGHT " << map.height << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
            to.write(reinterpret_cast<const char*>(map.texels.data()), static_cast<std::streamsize>(static_cast<std::size_t>(map.width) * map.height * 4U));
            std::cout << file << '\n';
        };
        write(from.baseColor, "color"); write(from.normal, "normal"); write(from.mask, "mask"); write(from.scatter, "light");
    }
    if (out.empty()) return 0;
    if (out.ends_with(".dvox")) {
        const bool gem = plant.crystals && plant.crystals->fine > 0.0F; // a cut stone is all crystal
        const auto cubes = gem ? crystals_to_voxels(*plant.crystals, std::min(voxel, plant.crystals->fine), 1U) : nullptr;
        auto grown = cubes ? std::nullopt : voxelize_plant(plant, voxel, 1U, &error); const dve::CookedVoxelAsset* voxels = cubes ? cubes.get() : grown ? &*grown : nullptr;
        if (!voxels || !dve::write_dvox(out, *voxels, {}, &error)) { std::cerr << error << '\n'; return 1; }
        std::cout << voxels->object.occupied_voxel_count() << " voxels -> " << out << '\n';
    } else if (out.ends_with(".dmesh")) {
        const auto facets = plant.crystals && plant.crystals->fine > 0.0F ? crystals_to_polygons(*plant.crystals, 1U) : nullptr;
        const auto mesh = facets ? *facets : plant_to_polygons(plant, level, 1U);
        if (const auto valid = dve::validate_polygon_asset(mesh); !valid || !dve::write_dmesh(out, mesh, &error)) { std::cerr << valid.message << error << '\n'; return 1; }
        std::cout << mesh.indices.size() / 3U << " triangles -> " << out << '\n';
    } else { std::cerr << "--out must end in .dvox or .dmesh, or .veg for a preset\n"; return 2; }
    return 0;
}
