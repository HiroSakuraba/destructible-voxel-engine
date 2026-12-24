// Grows one plant and writes it as voxels (.dvox) or polygons (.dmesh), or lists the species.
#include <cstdlib>
#include <fstream>
#include <iostream>

#include "dve/dvox.hpp"
#include "dve/vegetation.hpp"

int main(int argc, char** argv) {
    using namespace dve::vegetation;
    PlantSpec spec; std::string out, find, maps; float voxel = 0.1F; std::size_t level = 0; bool list = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; const auto equals = a.find('=');
        const auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--list") { list = true; if (i + 1 < argc && argv[i + 1][0] != '-') find = value(); }
        else if (a == "--species") spec.species = value();
        else if (a == "--seed") spec.seed = static_cast<std::uint32_t>(std::strtoul(value().c_str(), nullptr, 10));
        else if (a == "--height") spec.heightMeters = std::strtof(value().c_str(), nullptr);
        else if (a == "--film") spec.quality = PlantQuality::Film;
        else if (a == "--voxel") voxel = std::strtof(value().c_str(), nullptr);
        else if (a == "--level") level = std::strtoul(value().c_str(), nullptr, 10);
        else if (a == "--out") out = value();
        else if (a == "--maps") maps = value();
        else if (equals != std::string::npos && equals > 0U) spec.settings[a.substr(0, equals)] = a.substr(equals + 1U);
        else {
            std::cerr << "dve_grow_plant --list [text]\ndve_grow_plant --species \"Silver Birch\" --out birch.dvox|birch.dmesh\n"
                         "  [--seed N] [--height metres] [--voxel metres] [--level 0..] [--film] [setting=value ...]\n"
                         "  [--maps PREFIX]   write the maps of made leaves as .pam pictures\n";
            return 2;
        }
    }
    if (list) {
        for (const SpeciesInfo& s : plant_species()) if (find.empty() || s.name.find(find) != std::string::npos || s.kind.find(find) != std::string::npos) std::cout << s.name << "  (" << s.kind << ")\n";
        return 0;
    }
    PlantAsset plant; std::string error;
    if (!grow_plant(spec, plant, &error)) { std::cerr << error << '\n'; return 1; }
    std::cout << plant.species << ": " << plant.heightMeters << " m, triangles";
    for (std::size_t l = 0; l < plant.levels.size(); ++l) std::cout << ' ' << plant.triangles(l);
    std::cout << '\n';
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
        const auto voxels = voxelize_plant(plant, voxel, 1U, &error);
        if (!voxels || !dve::write_dvox(out, *voxels, {}, &error)) { std::cerr << error << '\n'; return 1; }
        std::cout << voxels->object.occupied_voxel_count() << " voxels -> " << out << '\n';
    } else if (out.ends_with(".dmesh")) {
        const auto mesh = plant_to_polygons(plant, level, 1U);
        if (const auto valid = dve::validate_polygon_asset(mesh); !valid || !dve::write_dmesh(out, mesh, &error)) { std::cerr << valid.message << error << '\n'; return 1; }
        std::cout << mesh.indices.size() / 3U << " triangles -> " << out << '\n';
    } else { std::cerr << "--out must end in .dvox or .dmesh\n"; return 2; }
    return 0;
}
