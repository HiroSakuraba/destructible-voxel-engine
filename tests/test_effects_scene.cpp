// The traced-light scene data for a glass voxel object with something shut inside it: the enclosed
// material has no exterior submesh, so its internal faces need a surface record of their own, and
// changing the inside without changing the outside must rebuild the ray tree.
#include "../src/player/effects_scene.hpp"
#include "../src/player/env_switch.hpp"
#include "../src/player/polygon_clusters.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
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
    materials[1].transmissionAnisotropy = .8F;
    materials[1].transmissionRotationDegrees = 67;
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
    const auto shape = scene.frame()[surfacesAt + first * kEffectsRowsPerSurface + 16U];
    check(word(shape, 0) == .8F && word(shape, 1) == 67, "glass transmission axes reach the GPU frame");
    const auto record = [&](std::uint32_t at) { return scene.frame()[surfacesAt + (first + at) * kEffectsRowsPerSurface]; };
    check(word(record(0), 0) == 1.0F, "first record is the glass");
    check(word(record(2), 0) == 0.8F && word(record(2), 1) == 0.1F, "the enclosed red keeps its own record, not the glass's");
    check(scene.light_count() > 0U, "the enclosed glowing red is a lamp");
    // Grow and shrink the light range in the retained frame buffer. Authored
    // area lights share the power distribution with voxel faces, but only
    // authored lamps belong to the intersection tree.
    {
        EffectsScene packed;
        auto settings = options;
        settings.lampTree = true;
        RenderEnvironment lit;
        SceneLight quad;
        quad.kind = SceneLightKind::Quad;
        for (unsigned count : {1U, 257U, 0U, 3U}) {
            lit.lights.assign(count, quad);
            for (unsigned i = 0; i < count; ++i) lit.lights[i].positionMeters.x = static_cast<float>(i);
            check(packed.build(view, lit, instances, settings, &error), "mixed emitter build");
            const auto& rows = packed.frame();
            const auto base = rows.at(1)[2], lamps = rows.at(1)[3];
            check(lamps == count + scene.light_count() && rows.at(3)[3] == count, "authored and voxel lamp counts");
            check(rows.at(2)[0] == base + 7U * lamps, "instances immediately follow packed lights");
            check(rows.back()[2] + count + 1U == rows.size(), "lamp tree covers only authored quads");
            float previous = 0;
            for (unsigned i = 0; i < lamps; ++i) {
                const auto at = base + 7U * i;
                if (i < count) check(word(rows.at(at), 0) == static_cast<float>(i), "authored lamp order");
                const float share = word(rows.at(at + 2U), 3);
                check(share >= previous, "lamp CDF stays ordered");
                previous = share;
            }
            check(previous == 1.0F, "lamp CDF includes the last emitter");
        }
    }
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

    // Two indexed sheets meeting along a UV seam. Compare exactly what a ray reads,
    // including material, winding and the three unpacked vertex records.
    CookedPolygonAsset sheets;
    sheets.materials.resize(2);
    sheets.materialBindings.resize(2);
    for (unsigned side = 0; side < 2; ++side) {
        const auto start = static_cast<std::uint32_t>(sheets.indices.size());
        const auto base = static_cast<std::uint32_t>(sheets.vertices.size());
        for (unsigned y = 0; y <= 12; ++y) for (unsigned x = 0; x <= 12; ++x) {
            PolygonVertex v;
            v.position = {static_cast<float>(12 * side + x), static_cast<float>(y), 0};
            v.texcoord = {static_cast<float>(x) / 12, static_cast<float>(y) / 12};
            v.normal = {0, 0, 1};
            sheets.vertices.push_back(v);
            if (x && y) {
                const auto i = base + y * 13 + x;
                for (auto id : {i - 14, i - 13, i, i, i - 1, i - 14}) sheets.indices.push_back(id);
            }
        }
        sheets.submeshes.push_back({"sheet", start, static_cast<std::uint32_t>(sheets.indices.size()) - start, side});
    }
    sheets.contentHash = polygon_asset_content_hash(sheets);
#if defined(_WIN32) && defined(_MSC_VER)
    // Per-subset reconstruction preserves winding and cannot cross a UV seam.
    sheets.materialBindings[0].doubleSided = false;
    sheets.materialBindings[1].doubleSided = true;
    for (const ClusterBudget limits : {ClusterBudget{64,64}, ClusterBudget{64,124}, ClusterBudget{128,128}}) {
        std::vector<std::vector<render::LiveMeshlet>> groups;
        std::vector<std::uint32_t> indices;
        if (!directx_clusters(sheets,limits,true,groups,indices)) {
            check(false,"DirectXMesh sheet generation");
            continue;
        }
        for (unsigned s=0; s<2; ++s) {
            const auto& sub = sheets.submeshes[s];
            const auto sorted = [&](const auto& buffer) {
                std::vector<std::array<unsigned,3>> tris;
                for (auto i=sub.firstIndex; i<sub.firstIndex+sub.indexCount; i+=3)
                    tris.push_back({buffer[i],buffer[i+1],buffer[i+2]});
                std::sort(tris.begin(),tris.end());
                return tris;
            };
            check(sorted(indices)==sorted(sheets.indices),"DirectXMesh preserves oriented triangles per material");
            auto next = sub.firstIndex;
            for (const auto& group : groups[s]) {
                check(group.firstIndex==next && group.indexCount<=3*limits.triangles,"contiguous cluster range");
                check((group.cone[3]>=0)==(s==0),"two-sided sheet has no normal cone");
                next += group.indexCount;
                std::vector<unsigned> used;
                for (auto i=group.firstIndex; i<next; ++i) {
                    const auto v = sheets.vertices[indices[i]].position;
                    const auto& b = group.sphere;
                    const float x=v.x-b[0], y=v.y-b[1], z=v.z-b[2];
                    check(x*x+y*y+z*z<=b[3]*b[3],"sphere encloses vertex");
                    used.push_back(indices[i]);
                }
                std::sort(used.begin(),used.end());
                check(std::unique(used.begin(),used.end())-used.begin()<=limits.vertices,"cluster vertex budget");
            }
            check(next==sub.firstIndex+sub.indexCount,"all sheet faces present");
        }
    }
    sheets.contentHash = polygon_asset_content_hash(sheets);
#endif
    const auto limits = cluster_budget(sheets);
    const auto decoded = [&](const EffectsScene& rays, bool packed) {
        const auto tree = rays.frame().at(rays.frame().at(2)[0] + 3U);
        const auto& data = rays.bulk();
        std::vector<std::array<EffectsRow, 6>> result;
        unsigned groups = 0, faces = 0, prev = ~0U;
        for (unsigned i = tree[1]; i < tree[2]; i += 3) {
            auto a = data.at(i + 1), b = data.at(i + 2);
            const unsigned base = a[3], ids = b[3];
            if (base != prev) { ++groups; faces = 0; prev = base; }
            check(++faces <= limits.triangles, "meshlet triangle budget");
            a[3] = b[3] = 0;
            std::array<EffectsRow, 6> face{data.at(i), a, b};
            for (unsigned k = 0; k < 3; ++k) {
                const unsigned local = (ids >> (8 * k)) & 255U;
                check(local < limits.vertices, "meshlet vertex budget");
                face[3 + k] = data.at(tree[2] + base + local);
            }
            result.push_back(face);
        }
        if (packed) check(groups > 1 && groups < result.size() / 4, "spatial clusters share vertex palettes");
        std::sort(result.begin(), result.end());
        return result;
    };
    EffectsScene clustered;
    CookedPolygonAsset sheetPose;
    EffectsInstance surface = one;
    surface.asset = &sheetPose;
    const std::vector<EffectsInstance> sheetsOnly{surface};
    for (int pass = 0; pass < 6; ++pass) {
        sheetPose = sheets;
        for (auto& v : sheetPose.vertices) {
            v.position.z = v.position.x * v.position.y * 0.01F * pass;
            v.texcoord.y += 0.1F * pass;
        }
        if (pass == 3) sheetPose.vertices[1].position = sheetPose.vertices[0].position;
        mark_polygon_asset_bent(sheets, sheetPose);
        EffectsScene plain;
        options.meshlets = false;
        check(plain.build(view, environment, sheetsOnly, options, &error), "plain sheets");
        options.meshlets = true;
        check(clustered.build(view, environment, sheetsOnly, options, &error), "clustered sheets");
        check(decoded(plain, false) == decoded(clustered, true), "meshlet refits preserve seams and geometry");
        if (pass == 0) check(clustered.bulk().size() < plain.bulk().size(), "meshlets reduce upload size");
        if (pass == 1) check(clustered.bulk_changed().size() == 1, "meshlet pose refits in place");
    }
    options.meshlets = false;

    // Eight tight islands, one in each extreme corner of the root grid.
    // The existing glass block is the low corner. Remove the opposite island
    // and check that the tree uses the new mask, even after a mode switch.
    for (int z : {0, 64}) for (int y : {0, 64}) for (int x : {0, 64})
        if (x || y || z) (void)block.set_voxel({x, y, z}, 1);
    EffectsScene sparse;
    const auto root_grid = [&](bool hybrid) {
        asset = mesh_of();
        options.hybrid = hybrid;
        check(sparse.build(view, environment, changed, options, &error), "sparse scene builds");
        const auto trees = sparse.frame().at(sparse.frame().at(2)[0] + 3U);
        const auto left = sparse.bulk().at(trees[0])[3];
        if (!hybrid) {
            check(left == 1U, "classic BVH keeps the first child index");
            return EffectsRow{};
        }
        check((left >> 31U) == 1U, "sparse root has a mask");
        return sparse.bulk().at(trees[1] - (left & 0x7FFFFFFFU));
    };
    check(root_grid(true) == EffectsRow{0x9009U, 0U, 0U, 0x9009U}, "all eight islands are present");
    (void)root_grid(false);
    (void)block.set_voxel({64, 64, 64}, kAirMaterial);
    check(root_grid(true) == EffectsRow{0x9009U, 0U, 0U, 0x1009U}, "carving removes just one cell");

    // Env switches: exactly "1" opts in, and DVE_TRANSPORT is a decimal
    // mask below the reserved direct-paths bit; anything else is unset.
    {
        const auto set_env = [](const char* name, const std::string& value) {
#ifdef _WIN32
            _putenv_s(name, value.c_str());
#else
            if (value.empty()) unsetenv(name);
            else setenv(name, value.c_str(), 1);
#endif
        };
        const auto saved = [](const char* name) {
            const char* value = std::getenv(name);
            return value ? std::string(value) : std::string();
        };
        const std::string savedTransport = saved("DVE_TRANSPORT");
        const std::string savedCull = saved("DVE_GPU_CULL");
        const std::string savedBench = saved("DVE_TRANSPORT_BENCH_DIR");
        set_env("DVE_TRANSPORT", "");
        check(!transport_env_flags(), "unset transport mask");
        for (const auto& [value, mask] : {std::pair{"0", 0U}, {"12", 12U}, {"8191", 8191U}}) {
            set_env("DVE_TRANSPORT", value);
            check(transport_env_flags() == mask, "valid transport mask");
        }
        for (const char* value : {"8192", "abc", "-1", "12x", " 12", "+12", "0x10",
                                  "99999999999999999999"}) {
            set_env("DVE_TRANSPORT", value);
            check(!transport_env_flags(), "invalid transport mask is unset");
        }
#ifndef _WIN32
        setenv("DVE_TRANSPORT", "", 1);
        check(!transport_env_flags(), "empty transport mask is unset");
        setenv("DVE_GPU_CULL", "", 1);
        check(!env_is_one("DVE_GPU_CULL"), "empty cull switch is off");
        setenv("DVE_TRANSPORT_BENCH_DIR", "", 1);
        check(!env_nonempty("DVE_TRANSPORT_BENCH_DIR"), "empty bench dir is off");
#endif
        for (const char* value : {"0", "false", "2", "yes"}) {
            set_env("DVE_GPU_CULL", value);
            check(!env_is_one("DVE_GPU_CULL"), "only 1 enables GPU culling");
        }
        set_env("DVE_GPU_CULL", "1");
        check(env_is_one("DVE_GPU_CULL"), "1 enables GPU culling");
        set_env("DVE_TRANSPORT_BENCH_DIR", "0");
        check(env_nonempty("DVE_TRANSPORT_BENCH_DIR"), "bench dir is a path, 0 counts");
        // Strict toggles: unset takes the fallback, 1/0 decide, and a typo
        // reports invalid instead of silently flipping the feature.
        set_env("DVE_GPU_CULL", "");
        bool valid = false;
        check(env_toggle("DVE_GPU_CULL", true, &valid) && valid, "unset toggle takes fallback");
        check(!env_toggle("DVE_GPU_CULL", false, &valid) && valid, "unset toggle takes off fallback");
        set_env("DVE_GPU_CULL", "1");
        check(env_toggle("DVE_GPU_CULL", false, &valid) && valid, "1 toggle is on");
        set_env("DVE_GPU_CULL", "0");
        check(!env_toggle("DVE_GPU_CULL", true, &valid) && valid, "0 toggle is off");
        for (const char* value : {"false", "off", "2", "yes"}) {
            set_env("DVE_GPU_CULL", value);
            check(env_toggle("DVE_GPU_CULL", true, &valid) && !valid, "typo toggle is invalid");
        }
        // Strict unsigned switches (DVE_VIRTUAL / caps): garbage is unset,
        // never clamped into a real value.
        for (const char* value : {"abc", "-1", "12x", "0x10", "+12", "99999999999999999999"}) {
            set_env("DVE_GPU_CULL", value);
            check(!env_unsigned("DVE_GPU_CULL"), "invalid unsigned switch is unset");
        }
        set_env("DVE_GPU_CULL", "255");
        check(env_unsigned("DVE_GPU_CULL") == 255UL, "valid unsigned switch parses");
        set_env("DVE_TRANSPORT", savedTransport);
        set_env("DVE_GPU_CULL", savedCull);
        set_env("DVE_TRANSPORT_BENCH_DIR", savedBench);
    }

    // Rigid meshlets: contiguous, budgeted, and never built for submeshes
    // GPU culling must refuse (transmissive, non-opaque, displaced).
    {
        std::vector<std::vector<render::LiveMeshlet>> parts;
        check(rigid_clusters(sheets, parts) && parts.size() == 2, "rigid clusters build");
        for (unsigned s = 0; s < 2; ++s) {
            const auto& sub = sheets.submeshes[s];
            auto next = sub.firstIndex;
            check(parts[s].size() > 1, "sheet splits into meshlets");
            for (const auto& part : parts[s]) {
                check(part.firstIndex == next && part.indexCount > 0 &&
                      part.indexCount <= 192U && part.indexCount % 3U == 0,
                      "rigid meshlet range");
                std::vector<unsigned> used(sheets.indices.begin() + part.firstIndex,
                                           sheets.indices.begin() + part.firstIndex + part.indexCount);
                std::sort(used.begin(), used.end());
                check(std::unique(used.begin(), used.end()) - used.begin() <= 64,
                      "rigid meshlet vertex budget");
                next += part.indexCount;
            }
            check(next == sub.firstIndex + sub.indexCount, "rigid meshlets cover the submesh");
        }
        auto refused = sheets;
        refused.materials[0].transmission = 0.5F;
        check(rigid_clusters(refused, parts) && parts[0].empty() && !parts[1].empty(),
              "transmissive submesh is not clustered");
        refused = sheets;
        refused.materials[1].blendMode = MaterialBlendMode::Translucent;
        check(rigid_clusters(refused, parts) && !parts[0].empty() && parts[1].empty(),
              "non-opaque submesh is not clustered");
        refused = sheets;
        refused.materials[0].heightMap = std::make_shared<const VoxelNormalMap>();
        refused.materials[0].displacementDepthMeters = 0.1F;
        check(rigid_clusters(refused, parts) && parts[0].empty(),
              "displaced submesh is not clustered");
        refused = sheets;
        refused.indices[0] = static_cast<std::uint32_t>(refused.vertices.size());
        check(!rigid_clusters(refused, parts), "out-of-range index is refused, not read");
    }

    // Header-row invariants the transport pass validates before trusting
    // scene-row offsets.
    {
        const auto& rows = sparse.frame();
        check(rows.size() >= 6, "effects frame has header rows");
        check(std::uint64_t(rows[1][2]) + 7ULL * rows[3][3] <= rows.size(),
              "authored lamp rows fit the frame");
        check(std::uint64_t(rows[2][0]) + 5ULL * rows[2][1] <= rows.size(),
              "instance rows fit the frame");
        check(rows[3][3] <= rows[1][3] && rows[2][2] <= rows.size() &&
              rows[3][2] <= rows.size(), "header offsets fit the frame");
    }

    if (problems == 0) std::cout << "effects scene tests passed\n";
    return problems == 0 ? 0 : 1;
}
