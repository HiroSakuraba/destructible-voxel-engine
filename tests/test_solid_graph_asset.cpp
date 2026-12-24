// Solid node graphs as DVE assets (dve/solid_graph_asset.hpp):
//  - source strings round-trip and reject nonsense
//  - one graph gives voxels and polygons of the same size and volume, for any number of threads
//  - rock dials reach the material table; crystals keep flat faces; bad graphs fail with a reason
//  - scenes load .graph objects as either geometry; damage survives a save, which cooks the graph again
//  - the shipped example graphs cook
#include "dve/content_source.hpp"
#include "dve/dvox.hpp"
#include "dve/game_save.hpp"
#include "dve/game_scene_loader.hpp"
#include "dve/game_world.hpp"
#include "dve/geometry_build.hpp"
#include "dve/crystal_finder.hpp"
#include "dve/solid_graph_asset.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::cerr << "FAIL line " << __LINE__ << ": " #condition "\n"; ++failures; } } while (false)

using dve::SolidGraphOutput;
using dve::SolidGraphUse;

constexpr const char* kBlocks =
    "size = Dial value=0.5 low=0.1 high=2\n"
    "stone = Rock kind=granite\n"
    "chalk = Rock kind=limestone hardness=3 brittleness=0.2\n"
    "left = Block rock=@stone size=$size,0.5,0.5 round=0\n"
    "cube = Block rock=@chalk size=0.4,0.4,0.4 round=0\n"
    "right = Move in=@cube by=1,0,0\n"
    "both = Join in=@left,@right\n";

double voxel_volume(const dve::CookedVoxelAsset& a) {
    return static_cast<double>(a.object.occupied_voxel_count()) * std::pow(static_cast<double>(a.voxelSizeMeters), 3.0);
}

double polygon_volume(const dve::CookedPolygonAsset& a) { // positive when triangles face outwards
    double v = 0.0;
    for (std::size_t i = 0; i + 2U < a.indices.size(); i += 3U) {
        const dve::Float3 p = a.vertices[a.indices[i]].position, q = a.vertices[a.indices[i + 1U]].position, r = a.vertices[a.indices[i + 2U]].position;
        v += static_cast<double>(p.x * (q.y * r.z - q.z * r.y) + p.y * (q.z * r.x - q.x * r.z) + p.z * (q.x * r.y - q.y * r.x)) / 6.0;
    }
    return v;
}

const dve::VoxelMaterialDefinition* named(const std::vector<dve::VoxelMaterialDefinition>& list, std::string_view start) {
    for (const auto& m : list) if (m.name.starts_with(start)) return &m;
    return nullptr;
}

void test_sources() {
    CHECK(dve::is_solid_graph_source("a/rock.graph") && dve::is_solid_graph_source("rock.graph?as=voxel"));
    CHECK(!dve::is_solid_graph_source("rock.dvox") && !dve::is_solid_graph_source(".graph") && !dve::is_solid_graph_source("a.dvox?x=.graph"));
    dve::SolidGraphSource s{"scenes/wall.graph", SolidGraphOutput::Polygons, {"wall", 0.0125F, 2.5F, 2U, {{"age", 0.1F}, {"course", -3.0e-5F}}}, 77U};
    std::string error;
    const auto back = dve::parse_solid_graph_source(dve::format_solid_graph_source(s), &error);
    CHECK(back && *back == s);
    CHECK(dve::parse_solid_graph_source("x.graph") && dve::parse_solid_graph_source("x.graph")->output == SolidGraphOutput::Voxels);
    for (const char* bad : {"x.dvox", "x.graph?as=water", "x.graph?cell=abc", "x.graph?cell=-1", "x.graph?scale=0", "x.graph?detail=9",
                            "x.graph?speed=1", "x.graph?node=a b", "x.graph?node", "x.graph?id=0", "x.graph?dial.a=1&dial.a=2", "x.graph?cell=nan"}) {
        error.clear();
        CHECK(!dve::parse_solid_graph_source(bad, &error));
        CHECK(!error.empty());
    }
}

void test_shapes_agree() {
    const SolidGraphUse use{.node = "both", .cellMeters = 0.02F};
    const auto v = dve::cook_solid_graph(kBlocks, use, SolidGraphOutput::Voxels, 5U, 1U);
    const auto p = dve::cook_solid_graph(kBlocks, use, SolidGraphOutput::Polygons, 6U, 1U);
    if (!v || !p) { std::cerr << v.error << p.error << "\n"; ++failures; return; }
    const double real = 0.5 * 0.5 * 0.5 + 0.4 * 0.4 * 0.4;
    CHECK(v.voxels->object.id() == 5U && p.polygons->objectId == 6U && v.voxels->object.validate());
    CHECK(std::abs(voxel_volume(*v.voxels) - real) < 0.02 * real);
    CHECK(std::abs(polygon_volume(*p.polygons) - real) < 0.02 * real);
    // Both lie in the same place around the object's origin
    const auto box = v.voxels->object.occupied_bounds();
    CHECK(std::abs(static_cast<float>(box.minimum.x) * 0.02F - p.polygons->bounds.minimum.x) < 0.021F);
    CHECK(std::abs(static_cast<float>(box.maximum.x + 1) * 0.02F - p.polygons->bounds.maximum.x) < 0.021F);
    CHECK(std::abs(static_cast<float>(box.minimum.y) * 0.02F - p.polygons->bounds.minimum.y) < 0.021F);
    CHECK(std::abs(p.polygons->bounds.maximum.x - 1.2F) < 0.01F && std::abs(p.polygons->bounds.minimum.x + 0.25F) < 0.01F);
    // Any number of threads gives the same result
    const auto v3 = dve::cook_solid_graph(kBlocks, use, SolidGraphOutput::Voxels, 5U, 3U);
    const auto p3 = dve::cook_solid_graph(kBlocks, use, SolidGraphOutput::Polygons, 6U, 3U);
    CHECK(v3 && v3.voxels->object.state_hash() == v.voxels->object.state_hash() && v3.voxels->materials.size() == v.voxels->materials.size());
    CHECK(p3 && p3.polygons->contentHash == p.polygons->contentHash);
    // Rocks keep their own strength: soft limestone next to granite
    for (const auto* list : {&v.voxels->materials, &p.polygons->materials}) {
        const auto* granite = named(*list, "Granite");
        const auto* chalk = named(*list, "Limestone");
        CHECK(granite && chalk);
        if (!granite || !chalk) continue;
        CHECK(granite->densityKilogramsPerCubicMeter == 2670.0F && chalk->densityKilogramsPerCubicMeter == 2600.0F);
        CHECK(std::abs(granite->structuralStrength - 1.25F) < 0.01F);
        CHECK(std::abs(chalk->fractureResistance - 0.75F) < 0.01F); // 3 / 6 * (1.7 - 0.2)
    }
    CHECK(v.voxels->materials.size() <= 256U);
    // A dial and a scale
    const auto wide = dve::cook_solid_graph(kBlocks, {.node = "left", .cellMeters = 0.05F, .scale = 2.0F, .dials = {{"size", 1.0F}}}, SolidGraphOutput::Polygons);
    CHECK(wide && std::abs(wide.polygons->bounds.maximum.x - 1.0F) < 0.01F && std::abs(wide.polygons->bounds.maximum.y - 0.5F) < 0.01F);
    // Sharper colours do not move the surface
    const auto fine = dve::cook_solid_graph(kBlocks, {.node = "both", .cellMeters = 0.05F, .colorDetail = 1U}, SolidGraphOutput::Polygons);
    const auto plain = dve::cook_solid_graph(kBlocks, {.node = "both", .cellMeters = 0.05F}, SolidGraphOutput::Polygons);
    CHECK(fine && plain && fine.polygons->indices.size() == 4U * plain.polygons->indices.size());
    CHECK(fine && plain && std::abs(polygon_volume(*fine.polygons) - polygon_volume(*plain.polygons)) < 1.0e-4);
}

void test_specimen() {
    const char* text = "crystals = Mineral specimen=azurite size=0.15\n";
    const auto p = dve::cook_solid_graph(text, {}, SolidGraphOutput::Polygons);
    const auto v = dve::cook_solid_graph(text, {.cellMeters = 0.004F}, SolidGraphOutput::Voxels);
    if (!v || !p) { std::cerr << v.error << p.error << "\n"; ++failures; return; }
    CHECK(p.polygons->bounds.maximum.x - p.polygons->bounds.minimum.x < 0.3F && p.polygons->bounds.maximum.x > 0.03F);
    // Voxels fill the same box as the crystals
    const auto box = v.voxels->object.occupied_bounds();
    for (const auto& [low, high, from, to] : {std::array{static_cast<float>(box.minimum.x), static_cast<float>(box.maximum.x + 1), p.polygons->bounds.minimum.x, p.polygons->bounds.maximum.x},
                                              std::array{static_cast<float>(box.minimum.y), static_cast<float>(box.maximum.y + 1), p.polygons->bounds.minimum.y, p.polygons->bounds.maximum.y}}) {
        CHECK(std::abs(low * 0.004F - from) < 0.009F);
        CHECK(std::abs(high * 0.004F - to) < 0.009F);
    }
}

// Clear crystals carry what a renderer needs to look into them, in the place where the voxels and triangles are
void test_clear_crystals() {
    const char* text = "gem = Mineral specimen=topaz size=0.15\nstone = Rock kind=basalt\nbase = Block rock=@stone size=0.3,0.05,0.3\n"
                       "up = Move in=@gem by=0.02,0.08,0.01 turn=10,30,0 scale=1.2\nboth = Join in=@base,@up\nworn = Roughen in=@both height=0.001\n"
                       "ore = Mineral specimen=hematite_plates size=0.15\n";
    for (const char* node : {"gem", "both", "worn"}) {
        const SolidGraphUse use{.node = node, .cellMeters = 0.005F, .scale = 1.5F};
        const auto v = dve::cook_solid_graph(text, use, SolidGraphOutput::Voxels);
        const auto p = dve::cook_solid_graph(text, use, SolidGraphOutput::Polygons);
        if (!v || !p || !v.voxels->crystals || !p.polygons->crystals) { std::cerr << "FAIL: no crystals in " << node << ": " << v.error << p.error << "\n"; ++failures; continue; }
        const dve::CrystalOptics& a = *v.voxels->crystals;
        const dve::CrystalOptics& b = *p.polygons->crystals;
        CHECK(a.placements.size() == 1U && b.placements.size() == 1U && a.clear.size() == v.voxels->materials.size() && b.clear.size() == p.polygons->materials.size());
        CHECK(!a.is_clear(0U) && b.vertexCrystal.size() == p.polygons->vertices.size());
        const dve::CrystalFinder finder(a.placements);
        std::size_t clear = 0U, found = 0U;
        for (const auto& [key, brick] : v.voxels->object.bricks()) {
            const auto cells = brick.materials();
            for (std::size_t i = 0; i < cells.size(); ++i) {
                if (!a.is_clear(cells[i])) continue;
                const auto l = dve::local_from_index_unchecked(static_cast<std::uint16_t>(i));
                const float s = v.voxels->voxelSizeMeters;
                ++clear;
                found += finder.at({(static_cast<float>(key.x * 8 + l.x) + 0.5F) * s, (static_cast<float>(key.y * 8 + l.y) + 0.5F) * s, (static_cast<float>(key.z * 8 + l.z) + 0.5F) * s}) != dve::CrystalOptics::kNone ? 1U : 0U;
            }
        }
        CHECK(clear > 200U && found == clear);
        // Every corner of a clear triangle knows its crystal and lies on it
        std::size_t corners = 0U, known = 0U;
        for (const auto& s : p.polygons->submeshes)
            for (std::uint32_t i = s.firstIndex; b.is_clear(s.materialIndex) && i < s.firstIndex + s.indexCount; ++i) {
                ++corners;
                known += b.vertexCrystal[p.polygons->indices[i]] != dve::CrystalOptics::kNone ? 1U : 0U;
            }
        CHECK(corners > 100U && known * 100U >= corners * 99U);
        const bool stone = named(p.polygons->materials, "Basalt") != nullptr;
        CHECK(stone == (std::string_view(node) != "gem"));
    }
    const auto ore = dve::cook_solid_graph(text, {.node = "ore"}, SolidGraphOutput::Polygons);
    CHECK(ore && !ore.polygons->crystals); // nothing to look through
}

void test_errors() {
    const auto fails = [](const char* text, const SolidGraphUse& use, std::string_view part) {
        for (const auto output : {SolidGraphOutput::Voxels, SolidGraphOutput::Polygons}) {
            const auto r = dve::cook_solid_graph(text, use, output);
            CHECK(!r);
            if (r.error.find(part) == std::string::npos) { std::cerr << "FAIL: expected '" << part << "', got '" << r.error << "'\n"; ++failures; }
        }
    };
    fails("", {}, "no nodes");
    fails("a = Nonsense\n", {}, "a");
    fails(kBlocks, {.node = "missing"}, "missing");
    fails(kBlocks, {.node = "both", .cellMeters = 0.0005F}, "too fine");
    fails(kBlocks, {.node = "both", .cellMeters = -1.0F}, "cell size");
    fails(kBlocks, {.node = "both", .dials = {{"stone", 1.0F}}}, "no dial");
    // Open ground is cut to a block, a lone rock becomes a hand sample
    CHECK(dve::cook_solid_graph("a = Rock kind=granite\nb = Beds rocks=@a thickness=2\n", {.cellMeters = 1.0F}, SolidGraphOutput::Voxels));
    CHECK(dve::cook_solid_graph("a = Rock kind=granite\n", {}, SolidGraphOutput::Polygons));
}

void test_scene_and_save(const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "scenes");
    std::ofstream(root / "scenes/blocks.graph", std::ios::binary) << kBlocks;
    const SolidGraphUse use{.node = "both", .cellMeters = 0.05F, .dials = {{"size", 0.8F}}};
    const auto object = [&](int i, dve::RuntimeSceneGeometry geometry) {
        return "{\"index\":" + std::to_string(i) + ",\"id\":" + std::to_string(i + 41) + ",\"name\":\"o" + std::to_string(i) + "\",\"nodePath\":\"/o" + std::to_string(i) +
               "\",\"file\":\"blocks.graph\",\"parent\":null,\"anchored\":true,\"structural\":true,\"generateCollision\":true,\"worldMatrix\":[1,0,0,0,0,1,0,0,0,0,1,0," +
               std::to_string(3 * i) + ",0,0,1],\"extensions\":" + dve::dvoxscene_object_extensions_json(geometry, {}, std::nullopt, use) + "}";
    };
    const std::string scene = "{\"format\":\"DVOXSCENE\",\"version\":1,\"name\":\"graphs\",\"objects\":[" + object(0, dve::RuntimeSceneGeometry::Voxel) + "," +
                              object(1, dve::RuntimeSceneGeometry::Polygon) + "," + object(2, dve::RuntimeSceneGeometry::Voxel) + "]}";
    std::ofstream(root / "scenes/main.dvoxscene.json", std::ios::binary) << scene;

    dve::RuntimeSceneError parseError;
    const auto manifest = dve::parse_dvoxscene_manifest(scene, {}, &parseError);
    CHECK(manifest && manifest->objects[1].graph == use && manifest->objects[1].geometry == dve::RuntimeSceneGeometry::Polygon);
    std::string wrong = scene;
    wrong.replace(wrong.find("\"node\""), 6U, "\"knot\"");
    CHECK(!dve::parse_dvoxscene_manifest(wrong, {}, &parseError));
    wrong = scene;
    wrong.replace(wrong.find("blocks.graph"), 12U, "blocks.dvox");
    CHECK(!dve::parse_dvoxscene_manifest(wrong, {}, &parseError)); // graph settings need a graph

    const auto content = dve::LooseContentSource::open(root);
    CHECK(content != nullptr);
    if (!content) return;
    dve::GameWorld world(std::make_unique<dve::ReferenceRigidBodyWorld>());
    const auto loaded = dve::load_scene_into_game_world(*content, "scenes/main.dvoxscene.json", world);
    if (!loaded) { std::cerr << loaded.error.message << "\n"; ++failures; return; }
    CHECK(loaded.objects.size() == 3U);
    const auto direct = dve::cook_solid_graph(kBlocks, use, SolidGraphOutput::Voxels, 41U);
    const auto* source = world.object_source(loaded.objects[0].gameObjectId);
    CHECK(direct && source && source->path.starts_with("scenes/blocks.graph?as=voxel&id=41&node=both"));

    // Break the wall, save, load into a new world: only the difference is stored, and the hole is back
    const auto hole = world.damage_sphere(loaded.objects[2].gameObjectId, {6.0F, 0.0F, 0.2F}, 0.2F);
    (void)hole;
    const dve::GameSaveCodec codec([&](std::string_view path, std::uint64_t most, std::string* error) {
        dve::ContentError readError;
        auto bytes = content->read(path, &readError, most);
        if (!bytes && error) *error = readError.message;
        return bytes;
    });
    dve::GameSaveData data;
    data.world = world.capture_save_state();
    dve::GameSaveStats stats;
    std::string error;
    const auto bytes = codec.encode(data, &stats, &error);
    if (!bytes) { std::cerr << error << "\n"; ++failures; return; }
    CHECK(stats.deltaObjects == 2U && stats.unchangedBricks > 0U && stats.deltaBricks > 0U);
    const auto decoded = codec.decode(*bytes, nullptr, &error);
    if (!decoded) { std::cerr << error << "\n"; ++failures; return; }
    CHECK(decoded->world.objects.size() == data.world.objects.size());
    for (std::size_t i = 0; i < std::min(decoded->world.objects.size(), data.world.objects.size()); ++i) {
        const auto& a = decoded->world.objects[i].bricks;
        const auto& b = data.world.objects[i].bricks;
        CHECK(a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), b.end(),
              [](const auto& x, const auto& y) { return x.key == y.key && x.materials == y.materials; }));
    }
    // A changed graph no longer fits the save, and says so
    std::ofstream(root / "scenes/blocks.graph", std::ios::binary) << kBlocks << "# changed\n";
    CHECK(!codec.decode(*bytes, nullptr, &error) && error.find("content changed") != std::string::npos);
}

// Broken pieces and loaded games keep their clear crystals, still lying where the voxels are
void test_broken_crystals(const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "scenes");
    const char* text = "gem = Mineral specimen=topaz size=0.3\n";
    std::ofstream(root / "scenes/gem.graph", std::ios::binary) << text;
    const SolidGraphUse use{.node = "gem", .cellMeters = 0.01F};
    std::ofstream(root / "scenes/gem.dvoxscene.json", std::ios::binary)
        << "{\"format\":\"DVOXSCENE\",\"version\":1,\"name\":\"gem\",\"objects\":[{\"index\":0,\"id\":7,\"name\":\"gem\",\"nodePath\":\"/gem\",\"file\":\"gem.graph\","
           "\"parent\":null,\"anchored\":false,\"structural\":true,\"generateCollision\":true,\"worldMatrix\":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],\"extensions\":"
        << dve::dvoxscene_object_extensions_json(dve::RuntimeSceneGeometry::Voxel, {}, std::nullopt, use) << "}]}";
    const auto content = dve::LooseContentSource::open(root);
    CHECK(content != nullptr);
    if (!content) return;
    dve::GameWorld world(std::make_unique<dve::ReferenceRigidBodyWorld>());
    const auto loaded = dve::load_scene_into_game_world(*content, "scenes/gem.dvoxscene.json", world);
    if (!loaded) { std::cerr << loaded.error.message << "\n"; ++failures; return; }
    // Clear voxels of every object, and how many of them lie on a crystal
    const auto look = [](const dve::GameWorld& w, std::size_t& objects) {
        std::size_t clear = 0U, on = 0U;
        objects = 0U;
        for (const auto& o : w.render_objects()) {
            if (o.voxels == nullptr) continue;
            ++objects;
            CHECK(o.crystals != nullptr);
            if (o.crystals == nullptr) continue;
            std::vector<dve::geo::SpecimenField> fields;
            for (const auto& c : o.crystals->placements) fields.emplace_back(*c.scene);
            for (const auto& [key, brick] : o.voxels->bricks()) {
                const auto cells = brick.materials();
                for (std::size_t i = 0; i < cells.size(); ++i) {
                    if (!o.crystals->is_clear(cells[i])) continue;
                    ++clear;
                    const auto l = dve::local_from_index_unchecked(static_cast<std::uint16_t>(i));
                    const float s = o.voxelSizeMeters;
                    const dve::Float3 at{(static_cast<float>(key.x * 8 + l.x) + 0.5F) * s, (static_cast<float>(key.y * 8 + l.y) + 0.5F) * s, (static_cast<float>(key.z * 8 + l.z) + 0.5F) * s};
                    for (std::size_t place = 0; place < fields.size(); ++place) {
                        const auto& c = o.crystals->placements[place];
                        const float k = 1.0F / (c.x.x * c.x.x + c.x.y * c.x.y + c.x.z * c.x.z);
                        const dve::Float3 r{at.x - c.at.x, at.y - c.at.y, at.z - c.at.z};
                        const auto along = [&](dve::Float3 a) { return (r.x * a.x + r.y * a.y + r.z * a.z) * k; };
                        if (fields[place].nearest({along(c.x), along(c.y), along(c.z)}).d < s * std::sqrt(k)) { ++on; break; }
                    }
                }
            }
        }
        CHECK(clear > 500U && on == clear);
        return clear;
    };
    std::size_t objects = 0U;
    const std::size_t whole = look(world, objects);
    CHECK(objects == 1U);
    const auto id = loaded.objects[0].gameObjectId;
    for (const float x : {-0.08F, 0.0F, 0.08F}) (void)world.damage_sphere(id, {x, 0.0F, 0.0F}, 0.05F); // a cut through the middle
    std::size_t pieces = 0U;
    const std::size_t broken = look(world, pieces);
    CHECK(pieces >= 2U && broken < whole);

    const dve::GameSaveCodec codec([&](std::string_view path, std::uint64_t most, std::string* error) {
        dve::ContentError readError;
        auto bytes = content->read(path, &readError, most);
        if (!bytes && error) *error = readError.message;
        return bytes;
    });
    dve::GameSaveData data;
    data.world = world.capture_save_state();
    std::string error;
    const auto bytes = codec.encode(data, nullptr, &error);
    auto decoded = bytes ? codec.decode(*bytes, nullptr, &error) : std::nullopt;
    if (!decoded) { std::cerr << error << "\n"; ++failures; return; }
    dve::GameWorld again(std::make_unique<dve::ReferenceRigidBodyWorld>());
    if (!again.restore_save_state(decoded->world, nullptr, &error)) { std::cerr << error << "\n"; ++failures; return; }
    std::size_t restored = 0U;
    CHECK(look(again, restored) == broken && restored == pieces);
}

void test_examples() {
    struct Example { const char* file; const char* node; float cell; };
    for (const Example& e : {Example{"old_wall.graph", "wall", 0.03F}, Example{"crystal_in_granite.graph", "specimen", 0.01F}, Example{"earth_history.graph", "", 0.0F}}) {
        std::ifstream in(std::filesystem::path(DVE_TEST_SOURCE_DIR) / "assets/solid_graphs" / e.file, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        for (const auto output : {SolidGraphOutput::Voxels, SolidGraphOutput::Polygons}) {
            const auto r = dve::cook_solid_graph(text, {.node = e.node, .cellMeters = e.cell}, output);
            if (!r) { std::cerr << "FAIL " << e.file << ": " << r.error << "\n"; ++failures; }
        }
    }
}

} // namespace

int main() {
    if (!dve::geometry_kind_supported(dve::GeometryKind::Voxel) || !dve::geometry_kind_supported(dve::GeometryKind::Polygon)) {
        std::cout << "needs a build with voxels and polygons\n";
        return 77;
    }
    const auto temp = std::filesystem::temp_directory_path() / ("dve_solid_graph_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    test_sources();
    test_shapes_agree();
    test_specimen();
    test_clear_crystals();
    test_errors();
    test_scene_and_save(temp);
    test_broken_crystals(temp);
    test_examples();
    std::error_code ec;
    std::filesystem::remove_all(temp, ec);
    if (failures != 0) { std::cerr << failures << " solid graph check(s) failed\n"; return 1; }
    std::cout << "solid graph asset tests passed\n";
    return 0;
}
