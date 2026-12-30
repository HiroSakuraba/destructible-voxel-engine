#include "dve/mapsynth.hpp"
#include "dve/peel.hpp"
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
    fs::path floraNormal;
    fs::path lodDirectory;
    MapSynthReliefOptions relief;
    bool peel=false, keepGreen=false, uv0=false;
    std::string peelSet;
    unsigned columns = 1, rows = 1;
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
        else if (arg == "--flora-normal") floraNormal = value();
        else if (arg == "--lod-dir") lodDirectory = value();
        else if (arg == "--depth-m") relief.depthMeters = number<float>(value());
        else if (arg == "--tolerance-m") relief.toleranceMeters = number<float>(value());
        else if (arg == "--edge-field") relief.masonryEdges = value();
        else if (arg == "--peel") peel=true;
        else if (arg == "--peel-atlas") {
            const std::string_view grid = value();
            const auto split = grid.find('x');
            require(split != std::string_view::npos, "expected --peel-atlas COLUMNSxROWS");
            columns = number<unsigned>(grid.substr(0, split));
            rows = number<unsigned>(grid.substr(split + 1));
        }
        else if (arg == "--keep-green") keepGreen=true;
        else if (arg == "--uv0") uv0=true;
        else if (arg == "--set") peelSet=value();
        else if (arg.starts_with("-")) throw std::runtime_error("unknown option " + std::string(arg));
        else files.emplace_back(arg);
    }
    require(!files.empty(), "expected a diffuse PNG");
    const bool atlas = columns != 1 || rows != 1;
    require(!atlas || (peel && input.empty() && files.size()==1), "--peel-atlas requires one Peel set and a library output");
    require(!peel || (tile && floraNormal.empty() && lodDirectory.empty()), "Peel requires --tile-m");
    require(peel || (!keepGreen && peelSet.empty() && !uv0), "--set, --uv0 and --keep-green require --peel");
    require(!uv0 || input.extension()==".dmesh", "--uv0 requires a polygon mesh");
    if (!lodDirectory.empty()) {
        require(files.size()==1 && output.empty() && input.empty() && !slot && floraNormal.empty(),
                "use --lod-dir with a single conventional MapSynth set");
        const auto meters = tile ? tile : mapsynth_tile_meters(files.front());
        require(meters.has_value(), "provide --tile-m for this preset");
        std::string error;
        auto surface = import_mapsynth(files.front(), *meters, &error);
        require(surface.has_value(), error);
        auto filename = files.front().filename().string();
        filename.replace(filename.rfind("_diff_"),6,"_disp_");
        auto levels = bake_mapsynth_lods(*surface,files.front().parent_path()/filename,relief);
        require(fs::create_directory(lodDirectory), "choose a new LOD directory");
        for (std::size_t i=0; i<levels.size(); ++i) {
            const auto path = lodDirectory / ("tile.lod"+std::to_string(i)+".dmesh");
            require(write_dmesh(path,levels[i],&error),error);
            std::cout << path << ": " << levels[i].indices.size()/3 << " triangles\n";
        }
        return;
    }
    require(!output.empty(), "expected --output");
    require(floraNormal.empty() || (files.size() == 1 && tile.has_value()),
            "Flora requires one packed albedo PNG, --flora-normal and --tile-m");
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
        auto material = peel ? import_peel(diffuse, *meters, &error, peelSet, !keepGreen)
            : floraNormal.empty() ? import_mapsynth(diffuse, *meters, &error)
                                  : import_mapsynth_flora(diffuse, floraNormal, *meters, &error);
        require(material.has_value(), error);
        if (input.empty()) {
            std::vector<VoxelMaterialDefinition> surfaces;
            if (atlas) surfaces = split_peel_atlas(*material, columns, rows);
            else surfaces.push_back(std::move(*material));
            for (auto& surface : surfaces) {
                const auto id = library.next_available_id();
                require(id != kAirMaterial, "no available material slots");
                require(library.upsert({id,std::move(surface),false}, &error), error);
                std::cout << "slot " << unsigned(id) << " " << library.find(id)->definition.name << '\n';
            }
        } else if (input.extension()==".dmesh") {
            auto mesh = read_dmesh(input);
            require(bool(mesh), mesh.error);
            require(peel ? apply_peel(mesh.asset, *slot, *material, &error)
                         : apply_mapsynth(mesh.asset, *slot, *material, &error), error);
            if (uv0) {
                mesh.asset.materialBindings[*slot].mapping.mappingMode=MaterialMappingMode::UV0;
                mesh.asset.contentHash=polygon_asset_content_hash(mesh.asset);
            }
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
                     "dve_cook_mapsynth --peel <color.png|textures.zip> --tile-m M [--set NAME] [--keep-green] [--peel-atlas CxR] --output <library.dvematerials>\n"
                     "dve_cook_mapsynth <packed.png> --flora-normal <normal.png> --tile-m M --output <library.dvematerials>\n"
                     "dve_cook_mapsynth <diffuse.png> --lod-dir <new folder> [--tile-m M] [--depth-m M] [--tolerance-m M] [--edge-field <sdf.png>]\n"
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
