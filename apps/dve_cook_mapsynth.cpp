#include "dve/mapsynth.hpp"
#include "dve/editor_materials.hpp"
#include "dve/dvox.hpp"

#include <charconv>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace dve;

template<class T>
T number(std::string_view text) {
    T value{};
    const auto result = std::from_chars(text.data(), text.data()+text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data()+text.size())
        throw std::runtime_error("invalid number " + std::string(text));
    return value;
}

void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

void run(int argc, char** argv) {
    std::vector<fs::path> files;
    fs::path output, input;
    std::optional<float> tile;
    std::optional<unsigned> slot;
    for (int i=1; i<argc; ++i) {
        const std::string_view arg = argv[i];
        const auto value = [&]() {
            if (++i >= argc) throw std::runtime_error("missing value for " + std::string(arg));
            return argv[i];
        };
        if (arg == "--output") output = value();
        else if (arg == "--input") input = value();
        else if (arg == "--slot") slot = number<unsigned>(value());
        else if (arg == "--tile-m") tile = number<float>(value());
        else if (arg.starts_with("-")) throw std::runtime_error("unknown option " + std::string(arg));
        else files.emplace_back(arg);
    }
    require(!files.empty() && !output.empty(), "expected a diffuse PNG and --output");
    require(!fs::exists(output), "output already exists, choose a new path");
    require(input.empty() ? !slot.has_value() && output.extension()==".dvematerials"
                          : files.size()==1 && slot.has_value() && input.extension()==output.extension() &&
                            (input.extension()==".dmesh" || input.extension()==".dvox"),
            "use .dvematerials or provide --input and --slot for a matching .dmesh or .dvox output");
    std::string error;
    auto library = editor::EditorMaterialLibrary::make_default();
    for (const auto& diffuse : files) {
        const auto meters = tile ? tile : mapsynth_tile_meters(diffuse);
        require(meters.has_value(), "provide --tile-m for this preset");
        auto material = import_mapsynth(diffuse, *meters, &error);
        require(material.has_value(), error);
        if (input.empty()) {
            const auto id = library.next_available_id();
            require(id != kAirMaterial, "no available material slots");
            require(library.upsert({id,std::move(*material),false}, &error), error);
            std::cout << "slot " << unsigned(id) << " " << library.find(id)->definition.name << '\n';
        } else if (input.extension()==".dmesh") {
            auto mesh = read_dmesh(input);
            require(bool(mesh), mesh.error);
            require(apply_mapsynth(mesh.asset, *slot, *material, &error), error);
            require(write_dmesh(output, mesh.asset, &error), error);
        } else {
            auto voxels = read_dvox(input);
            require(voxels.success, voxels.error);
            require(*slot > 0 && *slot < voxels.asset.materials.size(), "invalid voxel material slot");
            auto& destination = voxels.asset.materials[*slot];
            destination.baseColor = {1,1,1,1};
            destination.roughness = 1;
            destination.metallic = 0;
            destination.baseColorMap = material->baseColorMap;
            destination.normalMap = material->normalMap;
            destination.ormMap = material->ormMap;
            destination.heightMap = material->heightMap;
            destination.textureTileMeters = destination.normalMapTileMeters = material->textureTileMeters;
            destination.textureSharpness = destination.normalMapSharpness = material->textureSharpness;
            destination.normalMapStrength = 1;
            destination.textureAntiTiling = 0;
            require(write_dvox(output, voxels.asset, {}, &error), error);
        }
    }
    if (input.empty()) require(library.save(output,&error), error);
    std::cout << "saved " << output.string() << '\n';
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "dve_cook_mapsynth <diffuse.png> [...] --output <library.dvematerials> [--tile-m M]\n"
                     "dve_cook_mapsynth <diffuse.png> --input <asset.dmesh|asset.dvox> --slot N --output <new asset> [--tile-m M]\n";
        return 0;
    }
    try {
        run(argc, argv);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "dve_cook_mapsynth: " << e.what() << '\n';
        return 1;
    }
}
