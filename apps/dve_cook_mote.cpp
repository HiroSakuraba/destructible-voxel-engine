#include "dve/dvox.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
bool parse(std::string_view text, auto& value) {
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}
}

int main(int argc, char** argv) {
    int side{};
    dve::CookedVoxelAsset asset;
    if (argc != 4 || !parse(argv[2], side) || side < 16 || side > 192 ||
        !parse(argv[3], asset.voxelSizeMeters) || !std::isfinite(asset.voxelSizeMeters) ||
        asset.voxelSizeMeters < 0.0625F || asset.voxelSizeMeters > 64.F) {
        std::cerr << "Use node tools/mote/generate.mjs to supply the terrain volume.\n";
        return 1;
    }
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    // 32 Mote rock slots with four tints each, air, turf, sand and snow.
    std::array<std::array<unsigned char, 3>, 132> palette{};
    std::vector<unsigned char> ids(side * side * side);
    if (!std::cin.read(reinterpret_cast<char*>(palette.data()), sizeof(palette)) ||
        !std::cin.read(reinterpret_cast<char*>(ids.data()), ids.size()) ||
        std::cin.peek() != EOF) {
        std::cerr << "Invalid Mote volume length\n";
        return 1;
    }
    auto& air = asset.materials.emplace_back();
    air.name = "Air";
    air.baseColor = {0,0,0,0};
    air.structural = false;
    air.densityKilogramsPerCubicMeter = 0;
    std::array<dve::MaterialId, 132> remap{};
    const std::array names{"Turf", "Sand", "Snow"};
    int roofs = 0;
    for (int z = 0; z < side; ++z) {
        for (int x = 0; x < side; ++x) {
            bool solid = false;
            bool gap = false;
            for (int y = 0; y < side; ++y) {
                const auto id = ids[x + side * (y + side * z)];
                if (id >= palette.size()) {
                    std::cerr << "Invalid Mote material\n";
                    return 1;
                }
                if (!id) {
                    gap = solid;
                    continue;
                }
                if (gap) {
                    ++roofs;
                    gap = false;
                }
                solid = true;
                if (!remap[id]) {
                    remap[id] = static_cast<dve::MaterialId>(asset.materials.size());
                    auto& mat = asset.materials.emplace_back();
                    mat.name = id >= 129 ? names[id-129] : "Mote rock " + std::to_string(id);
                    const auto [r,g,b] = palette[id];
                    mat.baseColor = {r/255.F, g/255.F, b/255.F, 1.F};
                    mat.roughness = 0.87F;
                    mat.densityKilogramsPerCubicMeter = id < 129 ? 2600.F : 1500.F;
                }
                asset.object.set_voxel({x-side/2, y-side/2, z-side/2}, remap[id]);
            }
        }
    }
    const auto filled = asset.object.occupied_voxel_count();
    if (!filled || filled == ids.size()) {
        std::cerr << "No surface in this volume. Adjust the vertical offset or level.\n";
        return 1;
    }
    std::string error;
    if (!dve::write_dvox(argv[1], asset, {}, &error)) {
        std::cerr << error << '\n';
        return 1;
    }
    auto check = dve::read_dvox(argv[1]);
    // Compare voxel content, not state_hash(): that hash includes each brick's
    // generation (its edit count), which a DVOX reload does not restore for a
    // uniform-solid brick, so identical terrain could fail its own check.
    bool roundTrip = check.success && check.asset.materials.size() == asset.materials.size() &&
                     check.asset.object.occupied_voxel_count() == filled;
    for (int z = 0; roundTrip && z < side; ++z)
        for (int y = 0; roundTrip && y < side; ++y)
            for (int x = 0; x < side; ++x)
                if (check.asset.object.material_at({x-side/2, y-side/2, z-side/2}) !=
                    remap[ids[x + side * (y + side * z)]]) {
                    roundTrip = false;
                    break;
                }
    if (!roundTrip) {
        std::cerr << "Terrain round trip failed " << check.error << '\n';
        return 1;
    }
    std::cout << filled << " solid voxels, " << roofs << " roof transitions\n";
}
