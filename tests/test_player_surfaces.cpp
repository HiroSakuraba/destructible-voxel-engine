// Surface effects of the Vulkan player against the CPU player's, on the same PlayerRenderView, each on a voxel object
// and on a polygon object: sheen, thin films, clear coat, leaves lit from behind, anti-tiling, relief (carved and as
// shading), decals and damage marks. Sunlight only, so that every difference is the surface's own. Set
// DVE_PLAYER_SURFACES_DIR to keep the pictures; arguments pick cases by name.
// No Vulkan device, or no compiled shaders -> honest skip (77).
#include "dve_test_skip.hpp"
#include "player_compare.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "dve/material_decal.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/player/vulkan_player_renderer.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/surface_marks.hpp"
#include "dve/voxel_object.hpp"
#include "dve/voxel_textures.hpp"

namespace {
using namespace dve;
using namespace dve::player;
using dve::testing::ball; using dve::testing::gap; using dve::testing::Gap; using dve::testing::require; using dve::testing::save;
constexpr std::uint32_t kWidth = 256U, kHeight = 160U;

int run(int argc, char** argv) {
    if (!vulkan_player_renderer_available()) return dve::testing::skip("Vulkan player renderer: built without SPIR-V shaders");
    std::string error;
    VulkanPlayerRendererOptions options;
    options.shadowDistanceMeters = 12.0F;
    const std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    if (!gpu) {
        if (std::getenv("DVE_REQUIRE_VULKAN") != nullptr) throw std::runtime_error("Vulkan required: " + error);
        return dve::testing::skip("Vulkan player renderer: " + error);
    }
    require(gpu->resize(kWidth, kHeight, &error), error);

    // Pictures for the texture cases: a bright grid with one odd dot, and its height
    std::vector<std::uint8_t> colors, heights;
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const bool line = x % 32 < 4 || y % 32 < 4, dot = (x - 45) * (x - 45) + (y - 18) * (y - 18) < 40;
        const int c = dot ? 60 : line ? 90 : 200;
        const float h = dot ? 0.4F : line ? 0.0F : 0.75F + 0.25F * std::sin(static_cast<float>(x) * 0.39F) * std::sin(static_cast<float>(y) * 0.39F);
        const auto deep = static_cast<std::uint8_t>(std::lround(h * 255.0F));
        colors.insert(colors.end(), {static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(c * 3 / 4), static_cast<std::uint8_t>(c / 2), 255U});
        heights.insert(heights.end(), {deep, deep, deep, 255U});
    }
    const auto colorMap = make_voxel_image("grid", 64U, 64U, colors, VoxelImageRole::Color, &error);
    require(colorMap != nullptr, error);
    const auto heightMap = make_voxel_image("height", 64U, 64U, heights, VoxelImageRole::Data, &error);
    require(heightMap != nullptr, error);

    // The CPU renderer lets polygons shade voxels only in scenes with lamps, so there is no floor in the ball's shadow
    VoxelObject floor{1}, block{2};
    for (int x = -30; x < 30; ++x) for (int z = -30; z < 30; ++z) for (int y = -2; y < 0; ++y)
        if (x >= 0 || z >= 9) (void)floor.set_voxel({x, y, z}, 1);
    for (int x = 0; x < 9; ++x) for (int z = 0; z < 9; ++z) for (int y = 0; y < 9; ++y)   // a stepped block: many facings
        if (x + y + z < 19 || (x < 3 && y > 6)) (void)block.set_voxel({x, y, z}, 1);

    struct Case { const char* name; std::function<void(VoxelMaterialDefinition&)> look; std::function<void(PlayerRenderView&)> scene; double mean, most; bool ballOnly{false}; std::uint32_t block{1U}; };   // block: fine pictures are compared as averages
    MaterialDecal decal;
    decal.id = 5U; decal.center = {0.95F, 0.45F, 0.95F}; decal.tangent = {0.7071F, 0.0F, -0.7071F}; decal.bitangent = {0, 1, 0}; decal.projectionNormal = {0.7071F, 0, 0.7071F};
    decal.halfExtents = {0.35F, 0.30F, 0.6F}; decal.edgeFeather = 0.08F; decal.normalFadeStart = 0.1F;
    decal.layer.surface.baseColor = {0.7F, 0.08F, 0.05F, 1.0F}; decal.layer.surface.roughness = 0.25F; decal.layer.surface.metallic = 0.0F; decal.layer.surface.normal = {0.3F, 0.1F, 0.95F};
    decal.layer.surface.emissive = {0.0F, 0.02F, 0.05F};
    MaterialDecal second = decal;
    second.id = 9U; second.priority = 2; second.center = {-0.2F, 0.0F, 1.3F}; second.tangent = {1, 0, 0}; second.bitangent = {0, 0, -1}; second.projectionNormal = {0, 1, 0};
    second.halfExtents = {0.6F, 0.4F, 0.2F}; second.layer.surface.baseColor = {0.1F, 0.3F, 0.8F, 1.0F}; second.layer.baseColorBlend = MaterialLayerBlendMode::Multiply;
    const std::vector<MaterialDecal> decals{second, decal};
    std::vector<SurfaceMark> marks(2);
    marks[0].objectId = 2U; marks[0].centerMeters = {0.9F, 0.45F, 0.45F}; marks[0].radiusMeters = 0.16F; marks[0].exposure = 0.9F; marks[0].scorch = 0.8F; marks[0].cracks = 1.0F; marks[0].reachScale = 2.0F; marks[0].crackReach = 3.0F; marks[0].seed = 77U;
    marks[1] = marks[0]; marks[1].objectId = 1U; marks[1].centerMeters = {0.4F, 0.0F, 1.5F}; marks[1].scorch = 0.0F; marks[1].seed = 5U;

    const auto nothing = [](PlayerRenderView&) {};
    const auto textured = [&](VoxelMaterialDefinition& m) { m.baseColorMap = colorMap; m.textureTileMeters = 0.35F; };
    const std::vector<Case> cases{
        {"plain", [](VoxelMaterialDefinition&) {}, nothing, 0.3, 2},
        {"sheen", [](VoxelMaterialDefinition& m) { m.sheenColor = {0.9F, 0.6F, 0.9F}; m.sheenRoughness = 0.35F; m.baseColor = {0.15F, 0.03F, 0.08F, 1.0F}; }, nothing, 0.3, 2},
        {"film", [](VoxelMaterialDefinition& m) { m.metallic = 1.0F; m.roughness = 0.35F; m.iridescence = 1.0F; m.iridescenceIor = 1.45F; m.iridescenceThicknessNm = 420.0F; }, nothing, 0.3, 2},
        {"coat", [](VoxelMaterialDefinition& m) { m.shadingModel = MaterialShadingModel::ClearCoat; m.clearCoat = 1.0F; m.clearCoatRoughness = 0.25F; m.baseColor = {0.5F, 0.04F, 0.03F, 1.0F}; m.roughness = 0.7F; }, nothing, 0.3, 2},
        {"leaf", [](VoxelMaterialDefinition& m) { m.shadingModel = MaterialShadingModel::TwoSidedFoliage; m.baseColor = {0.1F, 0.3F, 0.05F, 1.0F}; m.foliageTransmittance = 0.7F; m.foliageWrap = 0.4F; },
             [](PlayerRenderView& v) { v.environment.sunDirection = {-0.5F, 0.6F, -0.7F}; v.environment.shadowMode = ShadowMode::Off; }, 0.7, 3, true},   // the CPU's voxels let no light through
        {"glow", [](VoxelMaterialDefinition& m) { m.shadingModel = MaterialShadingModel::Emissive; m.emissive = {0.1F, 0.2F, 0.05F}; }, nothing, 0.3, 2},
        {"tiles", textured, nothing, 1.0, 5, false, 4U},
        {"untiled", [&](VoxelMaterialDefinition& m) { textured(m); m.textureAntiTiling = 0.2F; }, nothing, 1.0, 5, false, 4U},
        {"parallax", [&](VoxelMaterialDefinition& m) { textured(m); m.heightMap = heightMap; m.displacementDepthMeters = 0.03F; m.displacementMode = 1U; }, nothing, 1.0, 5, false, 4U},
        {"relief", [&](VoxelMaterialDefinition& m) { textured(m); m.heightMap = heightMap; m.displacementDepthMeters = 0.03F; }, nothing, 1.0, 5, false, 4U},
        // Bare metal and layered paint, coarse enough for this distance: the shared model on both sides (surface_wear.hpp)
        {"worn", [](VoxelMaterialDefinition& m) { m.metallic = 1.0F; m.roughness = 0.35F; m.wear.amount = 0.6F; m.wear.spacing = 0.03F; m.wear.length = 0.3F; m.wear.width = 0.002F; m.wear.haze = 0.4F; m.wear.pits = 0.5F; m.wear.pitSize = 0.02F; m.wear.gouges = 0.4F; m.wear.grain = 0.3F; }, nothing, 1.0, 5, false, 4U},
        {"paint", [](VoxelMaterialDefinition& m) { m.shadingModel = MaterialShadingModel::ClearCoat; m.clearCoat = 1.0F; m.clearCoatRoughness = 0.1F; m.baseColor = {0.05F, 0.12F, 0.5F, 1.0F}; m.wear.amount = 0.4F; m.wear.spacing = 0.03F; m.wear.length = 0.3F; m.wear.width = 0.002F; m.wear.flakes = 0.8F; m.wear.flakeSize = 0.01F; m.wear.wax = 0.5F; m.wear.streaks = 1.0F; }, nothing, 1.0, 5, false, 4U},
        // The same by a scene lamp, whose light the ray pass brings
        {"worn by lamp", [](VoxelMaterialDefinition& m) { m.metallic = 1.0F; m.roughness = 0.35F; m.wear.amount = 0.6F; m.wear.spacing = 0.03F; m.wear.length = 0.3F; m.wear.width = 0.002F; m.wear.haze = 0.4F; m.wear.pits = 0.5F; m.wear.pitSize = 0.02F; m.wear.gouges = 0.4F; m.wear.grain = 0.3F; }, [](PlayerRenderView& v) { v.environment.sunIntensity = 0.0F; SceneLight lamp; lamp.positionMeters = {1.2F, 2.2F, 2.4F}; lamp.intensity = 9.0F; v.environment.lights.push_back(lamp); v.environment.localLightSamples = 1U; }, 1.0, 5, false, 4U},
        {"paint by lamp", [](VoxelMaterialDefinition& m) { m.shadingModel = MaterialShadingModel::ClearCoat; m.clearCoat = 1.0F; m.clearCoatRoughness = 0.1F; m.baseColor = {0.05F, 0.12F, 0.5F, 1.0F}; m.wear.amount = 0.4F; m.wear.spacing = 0.03F; m.wear.length = 0.3F; m.wear.width = 0.002F; m.wear.flakes = 0.8F; m.wear.flakeSize = 0.01F; m.wear.wax = 0.5F; m.wear.streaks = 1.0F; }, [](PlayerRenderView& v) { v.environment.sunIntensity = 0.0F; SceneLight lamp; lamp.positionMeters = {1.2F, 2.2F, 2.4F}; lamp.intensity = 9.0F; v.environment.lights.push_back(lamp); v.environment.localLightSamples = 1U; }, 1.0, 5, false, 4U},
        {"decals", [](VoxelMaterialDefinition&) {}, [&](PlayerRenderView& v) { v.decals = decals; }, 0.7, 3},
        {"marks", [](VoxelMaterialDefinition&) {}, [&](PlayerRenderView& v) { v.surfaceMarks = marks; }, 0.8, 4},
    };
    bool good = true;
    for (const Case& c : cases) {
        if (argc > 1 && std::none_of(argv + 1, argv + argc, [&](const char* a) { return std::string(a) == c.name; })) continue;
        std::vector<VoxelMaterialDefinition> ground(2), look(2);
        ground[1].baseColor = {0.35F, 0.34F, 0.32F, 1.0F};
        look[1].baseColor = {0.6F, 0.45F, 0.3F, 1.0F}; look[1].roughness = 0.5F;
        c.look(look[1]);
        const CookedPolygonAsset round = ball(0.45F, look[1]);
        std::vector<GameRenderObject> objects(3);
        objects[0].id = 1U; objects[0].voxels = &floor; objects[0].materials = ground;
        objects[1].id = 2U; objects[1].voxels = &block; objects[1].materials = look;
        objects[0].kind = objects[1].kind = GameGeometryKind::Voxel; objects[0].voxelSizeMeters = objects[1].voxelSizeMeters = 0.1F;
        objects[2].id = 3U; objects[2].kind = GameGeometryKind::Polygon; objects[2].polygon = &round; objects[2].transform.position = {-0.75F, 0.46F, 0.6F};
        PlayerRenderView view;
        if (c.ballOnly) objects.erase(objects.begin() + 1);
        view.objects = objects;
        view.camera.position = {1.6F, 1.5F, 3.6F}; view.camera.target = {0.1F, 0.4F, 0.4F};
        view.camera.verticalFieldOfViewRadians = 0.65F; view.camera.nearPlane = 0.05F; view.camera.farPlane = 40.0F;
        view.environment.sunDirection = {0.45F, 0.7F, 0.6F}; view.environment.sunIntensity = 1.0F;
        view.environment.skyColor = view.environment.groundColor = {0, 0, 0};
        view.environment.ambientOcclusionSamples = 0U;
        view.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
        view.environment.shadowMode = ShadowMode::Hard;
        view.environment.fogDensityPerMeter = 0.0F;
        c.scene(view);
        CpuPlayerRendererOptions cpuOptions;
        cpuOptions.quality = CpuRenderQuality::Reference;
        const std::unique_ptr<IPlayerRenderer> cpu = make_cpu_player_renderer(nullptr, cpuOptions);
        require(cpu->resize(kWidth, kHeight, &error) && cpu->render(view, &error) && cpu->present(&error), std::string(c.name) + ": CPU frame failed: " + error);
        require(gpu->render(view, &error) && gpu->present(&error), std::string(c.name) + ": GPU frame failed: " + error);
        const Rgba8Image reference = *cpu->readback(), frame = *gpu->readback();
        save(std::string("cpu_") + c.name, reference); save(std::string("gpu_") + c.name, frame);
        const Gap g = gap(reference, frame, c.block);
        std::cout << c.name << ": differs by " << g.mean << " on average, " << g.most << " at the 95th percentile (of 255)\n";
        if (g.mean > c.mean || g.most > c.most) { std::cout << "FAIL: " << c.name << ": allowed " << c.mean << " and " << c.most << "\n"; good = false; }
    }
    require(good, "surfaces differ from the CPU renderer");
    {   // Studio lamps go on and off within one run
        const CookedPolygonAsset round = ball(0.45F, VoxelMaterialDefinition{});
        std::vector<GameRenderObject> objects(1); objects[0].id = 3U; objects[0].kind = GameGeometryKind::Polygon; objects[0].polygon = &round;
        PlayerRenderView view; view.objects = objects; view.camera.position = {0.0F, 0.3F, 2.0F}; view.camera.target = {0, 0, 0};
        Rgba8Image first;
        for (int i = 0; i < 4; ++i) {
            view.environment.studioLamps = i % 2 == 1;
            require(gpu->render(view, &error) && gpu->present(&error), "studio lamps switched: " + error);
            if (i == 0) first = *gpu->readback();
            if (i == 1) require(gap(first, *gpu->readback()).mean > 0.2, "studio lamps show");
            if (i == 2) require(gap(first, *gpu->readback()).mean < 0.05, "and leave nothing behind");
        }
    }
    std::cout << "Player surface tests passed\n";
    return dve::testing::exit_code(false);
}
} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& exception) {
        std::cerr << "dve_player_surfaces_tests: " << exception.what() << '\n';
        return 1;
    }
}
