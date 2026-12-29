// Scratches, flakes, chips and wax (dve/surface_wear.hpp): the named looks, their text, their bytes and files.
#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/surface_wear.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

using namespace dve;
namespace {
void require(bool good, const std::string& what) { if (!good) throw std::runtime_error(what); }

CookedPolygonAsset triangle(const VoxelMaterialDefinition& m) {
    CookedPolygonAsset a;
    for (const Float3 p : {Float3{0, 0, 0}, Float3{1, 0, 0}, Float3{0, 1, 0}}) { PolygonVertex v; v.position = p; v.normal = {0, 0, 1}; v.tangent = {1, 0, 0, 1}; a.vertices.push_back(v); }
    a.indices = {0, 1, 2};
    PolygonSubmesh s; s.indexCount = 3U; a.submeshes.push_back(s);
    a.materials.push_back(m); a.materialBindings.emplace_back(); a.bounds.minimum = {0, 0, 0}; a.bounds.maximum = {1, 1, 0};
    a.contentHash = polygon_asset_content_hash(a);
    return a;
}

void run() {
    std::string error;
    std::set<std::string> names; std::set<std::uint64_t> settings;
    for (const SurfaceWearLook& look : surface_wear_looks()) {
        require(names.insert(look.name).second, std::string("two looks are called ") + look.name);
        SurfaceWear wear; VoxelMaterialDefinition material;
        require(parse_surface_wear(look.settings, wear, &material, &error), std::string(look.name) + ": " + error);
        require(surface_wear_valid(wear) && surface_wear_present(wear), std::string(look.name) + " shows nothing or is out of range");
        const VoxelMaterialDefinition whole = make_surface_wear_material(look);
        require(whole.wear == wear && material_has_wear(whole), std::string(look.name) + ": the material differs from its text");
        settings.insert(polygon_asset_content_hash(triangle(whole)));
        require(find_surface_wear_look(look.name) == &look, "find a look by name");
    }
    require(names.size() >= 90U && settings.size() == names.size(), "at least ninety looks, all different");
    require(find_surface_wear_look("no-such-look") == nullptr, "an unknown look is not found");

    SurfaceWear wear;
    require(!surface_wear_present(wear) && surface_wear_valid(wear), "the defaults show nothing");
    require(!parse_surface_wear("amount=.2 nonsense=1", wear, nullptr, &error) && !error.empty(), "an unknown dial is an error");
    require(!parse_surface_wear("amount=abc", wear, nullptr, &error), "a word is not a number");
    require(!parse_surface_wear("amount=7", wear, nullptr, &error), "out of range");
    wear = {}; wear.amount = NAN; require(!surface_wear_valid(wear), "not a number");
    std::size_t k = 0; auto values = surface_wear_values({});
    for (const SurfaceWearDial& d : surface_wear_dials()) values[k++] = d.minimum + 0.25F * (d.maximum - d.minimum);
    set_surface_wear_values(wear, values);
    require(surface_wear_values(wear) == values && surface_wear_valid(wear), "values in the order of the dials");

    // A material without wear keeps its old bytes; one with it comes back whole
    const auto folder = std::filesystem::temp_directory_path() / "dve_surface_wear_test";
    std::filesystem::create_directories(folder);
    VoxelMaterialDefinition plain; plain.baseColor = {0.4F, 0.1F, 0.1F, 1.0F};
    VoxelMaterialDefinition other = plain; other.wear.spacing = 0.02F;   // set, but nothing to see
    require(polygon_asset_content_hash(triangle(plain)) == polygon_asset_content_hash(triangle(other)), "dials that show nothing do not count");
    const auto plainBytes = encode_dmesh(triangle(plain), &error); require(plainBytes.has_value(), error);
    VoxelMaterialDefinition worn = plain; worn.wear = wear;
    const CookedPolygonAsset mesh = triangle(worn);
    const auto wornBytes = encode_dmesh(mesh, &error); require(wornBytes && wornBytes->size() > plainBytes->size(), "wear takes room only where there is some");
    require(write_dmesh(folder / "worn.dmesh", mesh, &error), error);
    const auto readMesh = read_dmesh(folder / "worn.dmesh");
    require(static_cast<bool>(readMesh) && readMesh.asset.materials[0].wear == wear && readMesh.asset.contentHash == mesh.contentHash, "wear in .dmesh");
    CookedVoxelAsset cubes(5U); cubes.materials = {VoxelMaterialDefinition{}, worn, plain}; (void)cubes.object.set_voxel({0, 0, 0}, 1);
    require(write_dvox(folder / "worn.dvox", cubes, {}, &error), error);
    const auto readCubes = read_dvox(folder / "worn.dvox");
    require(readCubes.success && readCubes.asset.materials[1].wear == wear && !material_has_wear(readCubes.asset.materials[2]), "wear in .dvox " + readCubes.error);
    std::cout << names.size() << " looks; surface wear tests passed\n";
}
} // namespace
int main() { try { run(); return 0; } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; } }
