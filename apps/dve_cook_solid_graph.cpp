// Turns a solid node graph (docs/SOLID_GRAPHS.md) into DVE assets.
//   dve_cook_solid_graph rock.graph --voxels rock.dvox --polygons rock.dmesh [settings]
//   dve_cook_solid_graph rock.graph --project folder [settings]    a project for dve_player, with both versions side by side
//                                                               (--replace: write over an earlier one)
//   dve_cook_solid_graph rock.graph --list                         the nodes and dials of the graph
// Settings: --node NAME  --cell METRES  --scale X  --detail 0..3  --dial NAME=VALUE (repeatable)  --id N
#ifdef DVE_HAVE_SNOWFLAKE_GPU
#include "dve/cryo/snowflake_gpu.hpp"
#endif
#include "dve/dvox.hpp"
#include "dve/geology/solid_graph.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/runtime_scene.hpp"
#include "dve/solid_graph_asset.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

constexpr const char* kUsage =
    "usage: dve_cook_solid_graph FILE.graph [--voxels OUT.dvox] [--polygons OUT.dmesh] [--project FOLDER [--replace]] [--list]\n"
    "         [--node NAME] [--cell METRES] [--scale X] [--detail 0..3] [--dial NAME=VALUE]... [--id N]\n";

template <class T>
T number(std::string_view text, const char* what) {
    T value{};
    const auto r = std::from_chars(text.data(), text.data() + text.size(), value);
    if (r.ec != std::errc{} || r.ptr != text.data() + text.size()) throw std::runtime_error(std::string(what) + " needs a number, not '" + std::string(text) + "'");
    return value;
}

void write_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    out.close();
    if (!out) throw std::runtime_error("could not write " + path.string());
}

dve::SolidGraphCookResult cook(const std::string& text, const dve::SolidGraphUse& use, dve::SolidGraphOutput output, std::uint64_t id) {
    const auto start = std::chrono::steady_clock::now();
    dve::SolidGraphCookResult r = dve::cook_solid_graph(text, use, output, id);
    if (!r) throw std::runtime_error(r.error);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (r.voxels) {
        std::cout << "voxels: " << r.voxels->object.occupied_voxel_count() << " of " << r.voxels->voxelSizeMeters << " m, "
                  << r.voxels->materials.size() - 1U << " materials, " << seconds << " s\n";
    } else {
        std::cout << "polygons: " << r.polygons->indices.size() / 3U << " triangles, " << r.polygons->materials.size() << " materials, " << seconds << " s\n";
    }
    return r;
}

// Both versions next to each other on a floor, with a camera that sees them.
void write_project(const std::filesystem::path& folder, const std::filesystem::path& source, const std::string& text, const dve::SolidGraphUse& use, bool replace) {
    if (!replace && std::filesystem::exists(folder / "game.dvegame")) throw std::runtime_error((folder / "game.dvegame").string() + " already exists; choose a new folder or add --replace");
    const dve::SolidGraphCookResult polygons = cook(text, use, dve::SolidGraphOutput::Polygons, 2U);
    const dve::PolygonBounds b = polygons.polygons->bounds;
    const float wide = b.maximum.x - b.minimum.x, tall = b.maximum.y - b.minimum.y, deep = b.maximum.z - b.minimum.z;
    const float reach = std::max({wide, tall, deep}), gap = 0.15F * wide;
    std::filesystem::create_directories(folder / "scenes");
    write_text(folder / "scenes" / source.filename(), text);
    write_text(folder / "scenes" / "_example_floor.graph", "stone = Rock kind=buff_sandstone brightness=0.4 saturation=0.3\nfloor = Block rock=@stone size=1,0.02,1 round=0\n");
    std::ostringstream scene;
    scene.precision(9);
    const auto object = [&](int index, const char* name, const std::string& file, bool polygon, const dve::SolidGraphUse& u, float x, float y, float z) {
        const std::string extensions = dve::dvoxscene_object_extensions_json(
            polygon ? dve::RuntimeSceneGeometry::Polygon : dve::RuntimeSceneGeometry::Voxel, {}, std::nullopt, u);
        scene << (index == 0 ? "" : ",") << "\n    {\"index\":" << index << ",\"id\":" << index + 1 << ",\"name\":\"" << name << "\",\"nodePath\":\"/" << name
              << "\",\"file\":\"" << file << "\",\"parent\":null,\"anchored\":true,\"structural\":true,\"generateCollision\":true,\"worldMatrix\":[1,0,0,0,0,1,0,0,0,0,1,0,"
              << x << ',' << y << ',' << z << ",1]" << (extensions.empty() ? "" : ",\"extensions\":" + extensions) << "}";
    };
    scene << "{\"format\":\"DVOXSCENE\",\"version\":1,\"name\":\"" << source.stem().string() << "\",\"objects\":[";
    const float middle = (b.minimum.x + b.maximum.x) * 0.5F, floorScale = 6.0F * reach;
    object(0, "Floor", "_example_floor.graph", true, {.cellMeters = floorScale * 0.01F, .scale = floorScale}, 0.0F, -0.0101F * floorScale, 0.0F);
    object(1, "Polygons", source.filename().string(), true, use, -0.5F * (wide + gap) - middle, -b.minimum.y, 0.0F);
    object(2, "Voxels", source.filename().string(), false, use, 0.5F * (wide + gap) - middle, -b.minimum.y, 0.0F);
    scene << "\n]}\n";
    write_text(folder / "scenes" / "main.dvoxscene.json", scene.str());
    std::ostringstream game;
    game << "DVE_GAME 1\nname=" << source.stem().string() << "\nversion=1.0\nentryScene=scenes/main.dvoxscene.json\n"
         << "camera=0," << 0.7F * tall + 0.12F * reach << ',' << b.maximum.z + std::max(0.62F * (2.0F * wide + gap), 1.2F * tall)
         << " -> 0," << 0.45F * tall << ',' << 0.5F * (b.minimum.z + b.maximum.z) << "\n";
    write_text(folder / "game.dvegame", game.str());
    std::cout << "wrote " << folder.string() << "; look at it with: dve_player \"" << folder.string() << "\"\n";
}

} // namespace

int main(int argc, char** argv) try {
#ifdef DVE_HAVE_SNOWFLAKE_GPU
    (void)dve::cryo::use_snowflake_gpu(); // without a card the processor grows them
#endif
    const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
    std::filesystem::path source, voxels, polygons, project;
    dve::SolidGraphUse use;
    std::uint64_t id = 1;
    bool list = false, replace = false;
    for (std::size_t i = 1; i < arguments.size(); ++i) {
        const std::string a = arguments[i];
        const auto next = [&]() -> std::string {
            if (i + 1 >= arguments.size()) throw std::runtime_error(a + " needs a value");
            return arguments[++i];
        };
        if (a == "--voxels") voxels = next();
        else if (a == "--polygons") polygons = next();
        else if (a == "--project") project = next();
        else if (a == "--list") list = true;
        else if (a == "--replace") replace = true;
        else if (a == "--node") use.node = next();
        else if (a == "--cell") use.cellMeters = number<float>(next(), "--cell");
        else if (a == "--scale") use.scale = number<float>(next(), "--scale");
        else if (a == "--detail") use.colorDetail = number<std::uint32_t>(next(), "--detail");
        else if (a == "--id") id = number<std::uint64_t>(next(), "--id");
        else if (a == "--dial") {
            const std::string d = next();
            const std::size_t e = d.find('=');
            if (e == std::string::npos) throw std::runtime_error("write --dial NAME=VALUE");
            use.dials.emplace_back(d.substr(0, e), number<float>(std::string_view(d).substr(e + 1), "--dial"));
        } else if (a.starts_with("-") || !source.empty()) { std::cerr << kUsage; return 2; }
        else source = a;
    }
    if (source.empty() || (!list && voxels.empty() && polygons.empty() && project.empty())) { std::cerr << kUsage; return 2; }
    std::ifstream in(source, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.empty()) throw std::runtime_error("could not read " + source.string());
    if (list) {
        for (const auto& n : dve::geo::SolidGraph::parse(text).nodes) {
            const std::string* value = n.find("value");
            std::cout << n.name << "  " << n.type << (n.type == "Dial" && value != nullptr ? " = " + *value : "") << "\n";
        }
    }
    if (!voxels.empty()) {
        const auto r = cook(text, use, dve::SolidGraphOutput::Voxels, id);
        std::string error;
        if (!dve::write_dvox(voxels, *r.voxels, {}, &error)) throw std::runtime_error("could not write " + voxels.string() + ": " + error);
    }
    if (!polygons.empty()) {
        const auto r = cook(text, use, dve::SolidGraphOutput::Polygons, id);
        std::string error;
        if (!dve::write_dmesh(polygons, *r.polygons, &error)) throw std::runtime_error("could not write " + polygons.string() + ": " + error);
    }
    if (!project.empty()) write_project(project, source, text, use, replace);
    return 0;
} catch (const std::exception& e) {
    std::cerr << "dve_cook_solid_graph: " << e.what() << "\n";
    return 1;
}
