// The traced-light scene data for a glass voxel object with something shut inside it: the enclosed
// material has no exterior submesh, so its internal faces need a surface record of their own, and
// changing the inside without changing the outside must rebuild the ray tree.
#include "../src/player/effects_scene.hpp"

#include <algorithm>
#include <bit>
#include <iostream>
#include <vector>

#include "dve/render/voxel_surface_mesher.hpp"
#include "dve/voxel_object.hpp"

namespace {
using namespace dve;
using namespace dve::player;
int problems = 0;
void check(bool ok, const char* what) { if (!ok) { ++problems; std::cerr << "FAIL: " << what << '\n'; } }
float word(const EffectsRow& row, std::size_t at) { return std::bit_cast<float>(row[at]); }
} // namespace

int main() {
    std::vector<VoxelMaterialDefinition> materials(4);
    materials[1].transmission = 1.0F; materials[1].roughness = 0.0F; materials[1].indexOfRefraction = 1.5F;
    materials[1].baseColor = {1, 1, 1, 1};
    materials[2].baseColor = {0.8F, 0.1F, 0.1F, 1.0F}; materials[2].emissive = {2.0F, 0.0F, 0.0F};
    materials[3].baseColor = {0.1F, 0.8F, 0.1F, 1.0F}; materials[3].emissive = {0.0F, 2.0F, 0.0F};

    VoxelObject block{42};
    for (int x = 0; x < 5; ++x) for (int y = 0; y < 5; ++y) for (int z = 0; z < 5; ++z)
        (void)block.set_voxel({x, y, z}, 1);
    (void)block.set_voxel({2, 2, 2}, 2);   // red, shut inside the glass: no exterior faces

    const auto mesh_of = [&] {
        CookedPolygonAsset asset;
        render::VoxelSurfaceMeshOptions options;
        options.cellSizeMeters = {0.1F, 0.1F, 0.1F}; options.objectId = 42;
        std::string error;
        check(render::build_voxel_surface_mesh(block, materials, options, asset, nullptr, &error), error.c_str());
        return asset;
    };
    CookedPolygonAsset asset = mesh_of();
    check(asset.submeshes.size() == 1U && asset.submeshes[0].materialIndex == 1U, "only the glass has a submesh");

    GameRenderObject object;
    object.id = 42; object.kind = GameGeometryKind::Voxel; object.voxels = &block; object.materials = materials;
    EffectsInstance instance;
    instance.asset = &asset; instance.object = &object; instance.cellMeters = {0.1F, 0.1F, 0.1F};
    instance.objectId = 42; instance.objectToWorld = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const std::vector<EffectsInstance> instances{instance};
    PlayerRenderView view;
    RenderEnvironment environment;
    EffectsSceneOptions options;
    options.rays = true;

    EffectsScene scene;
    std::string error;
    check(scene.build(view, environment, instances, options, &error), error.c_str());
    // Surface records: dummy, glass submesh, then the materials without a submesh (air, red, green)
    const std::uint32_t surfacesAt = scene.frame()[0][0], objectsAt = scene.frame()[0][1];
    check(surfacesAt == 6U && (objectsAt - surfacesAt) / kEffectsRowsPerSurface == 5U, "enclosed materials get surface records");
    const std::uint32_t first = scene.first_surface(0);
    const auto record = [&](std::uint32_t at) { return scene.frame()[surfacesAt + (first + at) * kEffectsRowsPerSurface]; };
    check(word(record(0), 0) == 1.0F, "first record is the glass");
    check(word(record(2), 0) == 0.8F && word(record(2), 1) == 0.1F, "the enclosed red keeps its own record, not the glass's");
    check(scene.light_count() > 0U, "the enclosed glowing red is a lamp");
    const std::uint64_t revision = scene.bulk_revision();
    const std::uint64_t hash = asset.contentHash;

    // Change only the inside: the exterior mesh and its hash stay the same, the tree must not.
    (void)block.set_voxel({2, 2, 2}, 3);
    asset = mesh_of();
    check(asset.contentHash == hash, "the exterior mesh really is unchanged");
    instance.asset = &asset;
    const std::vector<EffectsInstance> changed{instance};
    check(scene.build(view, environment, changed, options, &error), error.c_str());
    check(scene.bulk_revision() != revision, "an interior change rebuilds the ray tree");
    const std::uint32_t firstAfter = scene.first_surface(0);
    const std::uint32_t surfacesAfter = scene.frame()[0][0];
    const EffectsRow green = scene.frame()[surfacesAfter + (firstAfter + 3U) * kEffectsRowsPerSurface];
    check(word(green, 0) == 0.1F && word(green, 1) == 0.8F, "the enclosed green keeps its own record");

    // Something new goes after what is already there, and what was seen before costs nothing.
    std::vector<EffectsRow> before(scene.bulk().begin(), scene.bulk().end());
    CookedPolygonAsset panel = asset;
    for (PolygonVertex& v : panel.vertices) v.position.x += 1.0F;
    panel.contentHash = polygon_asset_content_hash(panel);
    EffectsInstance second;
    second.asset = &panel; second.objectId = 43; second.objectToWorld = instance.objectToWorld;
    const std::vector<EffectsInstance> both{instance, second};
    const std::uint64_t single = scene.bulk_revision();
    check(scene.build(view, environment, both, options, &error), error.c_str());
    check(scene.bulk_revision() == single + 1U && scene.bulk_first_new() == before.size() && scene.bulk().size() > before.size(), "a new object is added at the end");
    check(std::equal(before.begin(), before.end(), scene.bulk().begin()), "the rows before it stay as they were");
    check(scene.build(view, environment, changed, options, &error) && scene.build(view, environment, both, options, &error), error.c_str());
    check(scene.bulk_revision() == single + 1U, "coming and going sends nothing again");
    // A screen that never repeats itself does not grow the rows for ever.
    std::size_t largest = 0;
    for (int i = 0; i < 4000; ++i) {
        for (PolygonVertex& v : panel.vertices) v.position.x += 0.001F;
        panel.contentHash = polygon_asset_content_hash(panel);
        check(scene.build(view, environment, both, options, &error), error.c_str());
        largest = std::max(largest, scene.bulk().size());
    }
    check(largest < 80000U && scene.bulk_revision() > single + 4000U, "unwanted rows are cleared out");

    // Poses of a mesh that bends: every one lies where the last one lay, and holds what a scene made for it alone holds.
    CookedPolygonAsset rest = asset, pose = rest, other = rest;
    const auto bend = [&](CookedPolygonAsset& to, float by) { for (std::size_t i = 0; i < to.vertices.size(); ++i) to.vertices[i].position.x = rest.vertices[i].position.x + by * rest.vertices[i].position.y; mark_polygon_asset_bent(rest, to); };
    EffectsInstance one; one.asset = &pose; one.objectId = 50; one.objectToWorld = instance.objectToWorld; EffectsInstance two = one; two.asset = &other; two.objectId = 51;
    const std::vector<EffectsInstance> alone{one}, pair{one, two}; const std::size_t tail = 2U * rest.indices.size();
    const auto rows_of = [&](const EffectsScene& s) { std::vector<EffectsRow> r(s.bulk().end() - static_cast<std::ptrdiff_t>(tail), s.bulk().end()); std::sort(r.begin(), r.end()); return r; };
    EffectsScene moving; std::size_t size = 0;
    for (int i = 1; i < 30; ++i) {
        bend(pose, 0.05F * static_cast<float>(i)); check(moving.build(view, environment, alone, options, &error), error.c_str());
        if (i == 1) size = moving.bulk().size();
        check(moving.bulk().size() == size && (i == 1 || moving.bulk_first_new() == size) && moving.bulk_changed().size() == (i == 1 ? 0U : 1U), "a pose lies where the last one lay");
        EffectsScene fresh; check(fresh.build(view, environment, alone, options, &error), error.c_str());
        check(rows_of(moving) == rows_of(fresh), "and has its triangles");
    }
    // Two of them in different poses, which then change places
    for (int i = 0; i < 20; ++i) {
        bend(pose, i % 2 == 0 ? 0.3F : -0.2F); bend(other, i % 2 == 0 ? -0.2F : 0.3F); check(moving.build(view, environment, pair, options, &error), error.c_str());
        check(moving.first_surface(0) != moving.first_surface(1), "both are there");
    }
    check(moving.bulk().size() < 6U * size, "two that bend do not fill the rows");

    if (problems == 0) std::cout << "effects scene tests passed\n";
    return problems == 0 ? 0 : 1;
}
