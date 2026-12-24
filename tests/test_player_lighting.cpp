// Traced light of the Vulkan player against the CPU player's at Reference quality, on the same PlayerRenderView with
// voxel and polygon objects: lamps of every kind, glowing surfaces, flicker, soft, contact and hybrid sun shadows, wax,
// path-traced bounces, glass, mirrors and caustics. Set DVE_PLAYER_SURFACES_DIR to keep the pictures; arguments pick
// cases by name. No Vulkan device, or no compiled shaders -> honest skip (77).
#include "dve_test_skip.hpp"
#include "player_compare.hpp"

#include <functional>
#include <iostream>
#include <memory>

#include "dve/player/vulkan_player_renderer.hpp"
#include "dve/voxel_object.hpp"

namespace {
using namespace dve;
using namespace dve::player;
using dve::testing::ball; using dve::testing::gap; using dve::testing::Gap; using dve::testing::require; using dve::testing::save;
constexpr std::uint32_t kWidth = 256U, kHeight = 160U;

struct Scene { std::vector<VoxelMaterialDefinition> ground, block; VoxelMaterialDefinition round; RenderEnvironment& e; };
struct Case { const char* name; std::function<void(Scene&)> set; double mean, most; std::uint32_t block{4U}; };   // block: noise is averaged over so many pixels

SceneLight lamp(SceneLightKind kind, Float3 at, float intensity) {
    SceneLight l;
    l.kind = kind; l.positionMeters = at; l.intensity = intensity; l.color = {1.0F, 0.85F, 0.7F};
    l.edgeU = {0.5F, 0, 0}; l.edgeV = {0, 0, 0.5F};
    return l;
}
void glass(VoxelMaterialDefinition& m) { m.transmission = 1.0F; m.roughness = 0.0F; m.indexOfRefraction = 1.5F; m.baseColor = {1, 1, 1, 1}; m.attenuationColor = {0.5F, 0.85F, 0.7F}; m.attenuationDistanceMeters = 0.6F; }
void wax(VoxelMaterialDefinition& m) { m.shadingModel = MaterialShadingModel::Subsurface; m.subsurfaceColor = {0.9F, 0.45F, 0.25F}; m.subsurfaceScatterDistanceMeters = 0.12F; m.baseColor = {0.85F, 0.7F, 0.5F, 1.0F}; }
void lit(Scene& s) { s.e.sunIntensity = 1.0F; }
void paths(Scene& s) { s.e.pathTraceBounces = 3U; s.e.pathTraceSamples = 48U; s.e.globalIlluminationIntensity = 1.0F; s.e.globalIlluminationMode = GlobalIlluminationMode::VoxelOneBounce; s.e.localLightSamples = 2U; }

int run(int argc, char** argv) {
    if (!vulkan_player_renderer_available()) return dve::testing::skip("Vulkan player renderer: built without SPIR-V shaders");
    std::string error;
    VulkanPlayerRendererOptions options;
    options.quality = CpuRenderQuality::Reference;
    options.shadowDistanceMeters = 12.0F;
    const std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    if (!gpu) {
        if (std::getenv("DVE_REQUIRE_VULKAN") != nullptr) throw std::runtime_error("Vulkan required: " + error);
        return dve::testing::skip("Vulkan player renderer: " + error);
    }
    require(gpu->resize(kWidth, kHeight, &error), error);

    VoxelObject floor{1}, block{2};
    for (int x = -24; x < 24; ++x) for (int z = -20; z < 24; ++z) for (int y = -1; y < 0; ++y) (void)floor.set_voxel({x, y, z}, 1);
    for (int x = -24; x < 24; ++x) for (int y = 0; y < 14; ++y) (void)floor.set_voxel({x, y, -20}, 2);   // a wall at the back
    for (int x = 0; x < 7; ++x) for (int z = 0; z < 7; ++z) for (int y = 0; y < 8; ++y) if (x < 4 || y < 5) (void)block.set_voxel({x, y, z}, 1);

    const std::vector<Case> cases{
        {"point", [](Scene& s) { s.e.lights = {lamp(SceneLightKind::Point, {-0.2F, 1.4F, 1.3F}, 2.5F), lamp(SceneLightKind::Point, {1.8F, 0.6F, 1.2F}, 1.0F)}; }, 1.0, 5},
        {"spot", [](Scene& s) { SceneLight l = lamp(SceneLightKind::Spot, {0.4F, 2.2F, 1.8F}, 9.0F); l.direction = {-0.15F, -0.8F, -0.5F}; s.e.lights = {l}; }, 1.0, 5},
        {"quad", [](Scene& s) { s.e.lights = {lamp(SceneLightKind::Quad, {-0.1F, 1.9F, 0.6F}, 12.0F)}; s.e.lights[0].edgeU = {0, 0, 0.5F}; s.e.lights[0].edgeV = {0.9F, 0, 0}; s.e.lights[0].twoSided = true; }, 1.0, 5},
        {"disc", [](Scene& s) { s.e.lights = {lamp(SceneLightKind::Disc, {0.2F, 1.2F, 2.0F}, 6.0F)}; s.e.lights[0].edgeU = {0.35F, 0, 0}; s.e.lights[0].edgeV = {0, 0.35F, 0}; s.e.lights[0].twoSided = true; }, 1.0, 5},
        {"candle", [](Scene& s) { SceneLight l = lamp(SceneLightKind::Candle, {-0.1F, 0.5F, 1.4F}, 1.2F); l.flickerAmount = 0.5F; l.seed = 7U; s.e.lights = {l}; s.e.lightingTimeSeconds = 3.37; }, 1.0, 5},
        {"glow", [](Scene& s) { s.block[1].emissive = {2.5F, 1.2F, 0.4F}; s.round.emissive = {0.2F, 0.5F, 1.6F}; s.e.lights = {lamp(SceneLightKind::Point, {0, 2.0F, 3.0F}, 0.1F)}; s.e.localLightSamples = 64U; }, 1.5, 6, 16U},
        {"soft", [](Scene& s) { lit(s); s.e.shadowMode = ShadowMode::Soft; s.e.shadowSamples = 16U; s.e.shadowSoftnessRadians = 0.09F; s.e.lights = {lamp(SceneLightKind::Point, {0, 2.0F, 3.0F}, 0.01F)}; }, 1.0, 5},
        {"contact", [](Scene& s) { lit(s); s.e.shadowMode = ShadowMode::Contact; s.e.contactShadowDistanceMeters = 0.25F; s.e.lights = {lamp(SceneLightKind::Point, {0, 2.0F, 3.0F}, 0.01F)}; }, 1.0, 5},
        {"hybrid", [](Scene& s) { lit(s); s.e.shadowMode = ShadowMode::Hybrid; s.e.shadowSamples = 16U; s.e.shadowSoftnessRadians = 0.09F; s.e.contactShadowDistanceMeters = 0.25F; s.e.lights = {lamp(SceneLightKind::Point, {0, 2.0F, 3.0F}, 0.01F)}; }, 1.0, 5},
        {"bloom", [](Scene& s) { lit(s); s.block[1].emissive = {4.0F, 2.0F, 0.6F}; s.e.bloomIntensity = 0.6F; s.e.bloomRadius = 14.0F; s.e.bloomThreshold = 0.8F; s.e.lights = {lamp(SceneLightKind::Point, {-0.2F, 1.4F, 1.3F}, 2.5F)}; }, 1.5, 6, 16U},
        {"wax", [](Scene& s) { lit(s); s.e.sunDirection = {0.5F, 0.45F, -0.6F}; wax(s.block[1]); wax(s.round); s.e.lights = {lamp(SceneLightKind::Point, {0, 2.0F, 3.0F}, 0.01F)}; }, 1.2, 6},
        {"waxfront", [](Scene& s) { lit(s); wax(s.block[1]); wax(s.round); s.block[1].subsurfaceScatterDistanceMeters = s.round.subsurfaceScatterDistanceMeters = 0.05F; }, 1.2, 6},
        {"paths", [](Scene& s) { paths(s); s.ground[2].baseColor = {0.8F, 0.1F, 0.08F, 1.0F}; s.e.skyColor = {0.12F, 0.16F, 0.25F}; s.e.groundColor = {0.05F, 0.05F, 0.05F}; s.e.lights = {lamp(SceneLightKind::Quad, {0.2F, 2.0F, 0.4F}, 7.0F)}; s.e.lights[0].edgeU = {0, 0, 0.7F}; s.e.lights[0].edgeV = {0.7F, 0, 0}; s.e.lights[0].twoSided = true; lit(s); }, 1.6, 8},
        {"glass", [](Scene& s) { lit(s); s.e.pathTraceSamples = 32U; s.e.skyColor = {0.25F, 0.35F, 0.55F}; s.e.groundColor = {0.15F, 0.13F, 0.1F}; glass(s.block[1]); glass(s.round); s.ground[2].baseColor = {0.7F, 0.2F, 0.1F, 1.0F}; }, 2.0, 10},
        {"mirror", [](Scene& s) { lit(s); s.e.pathTraceSamples = 8U; s.e.skyColor = {0.25F, 0.35F, 0.55F}; s.e.groundColor = {0.15F, 0.13F, 0.1F}; s.ground[2].baseColor = {0.7F, 0.2F, 0.1F, 1.0F};
             for (auto* m : {&s.block[1], &s.round}) { m->metallic = 1.0F; m->roughness = 0.0F; m->baseColor = {0.95F, 0.9F, 0.8F, 1.0F}; } }, 1.6, 8},
    };
    bool good = true;
    for (const Case& c : cases) {
        if (argc > 1 && std::none_of(argv + 1, argv + argc, [&](const char* a) { return std::string(a) == c.name; })) continue;
        PlayerRenderView view;
        view.camera.position = {1.3F, 1.5F, 3.9F}; view.camera.target = {0.0F, 0.45F, 0.2F};
        view.camera.verticalFieldOfViewRadians = 0.7F; view.camera.nearPlane = 0.05F; view.camera.farPlane = 40.0F;
        RenderEnvironment& e = view.environment;
        e.sunDirection = {0.45F, 0.7F, 0.6F}; e.sunIntensity = 0.0F;
        e.skyColor = e.groundColor = {0, 0, 0};
        e.ambientOcclusionSamples = 0U; e.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
        e.shadowMode = ShadowMode::Hard; e.localLightSamples = 48U; e.bloomIntensity = 0.0F;
        Scene s{std::vector<VoxelMaterialDefinition>(3), std::vector<VoxelMaterialDefinition>(2), {}, e};
        s.ground[1].baseColor = {0.55F, 0.53F, 0.5F, 1.0F}; s.ground[2].baseColor = {0.3F, 0.35F, 0.5F, 1.0F};
        s.block[1].baseColor = {0.3F, 0.5F, 0.25F, 1.0F}; s.round.baseColor = {0.6F, 0.45F, 0.3F, 1.0F}; s.round.roughness = 0.35F;
        c.set(s);
        const CookedPolygonAsset round = ball(0.45F, s.round);
        std::vector<GameRenderObject> objects(3);
        objects[0].id = 1U; objects[0].voxels = &floor; objects[0].materials = s.ground;
        objects[1].id = 2U; objects[1].voxels = &block; objects[1].materials = s.block; objects[1].transform.position = {0.35F, 0.0F, 0.0F};
        objects[0].kind = objects[1].kind = GameGeometryKind::Voxel; objects[0].voxelSizeMeters = objects[1].voxelSizeMeters = 0.1F;
        objects[2].id = 3U; objects[2].kind = GameGeometryKind::Polygon; objects[2].polygon = &round; objects[2].transform.position = {-0.55F, 0.46F, 0.7F};
        view.objects = objects;
        CpuPlayerRendererOptions cpuOptions;
        cpuOptions.quality = CpuRenderQuality::Reference;
        const std::unique_ptr<IPlayerRenderer> cpu = make_cpu_player_renderer(nullptr, cpuOptions);
        require(cpu->resize(kWidth, kHeight, &error) && cpu->render(view, &error) && cpu->present(&error), std::string(c.name) + ": CPU frame failed: " + error);
        require(gpu->render(view, &error) && gpu->present(&error), std::string(c.name) + ": GPU frame failed: " + error);
        const Rgba8Image reference = *cpu->readback(), frame = *gpu->readback();
        save(std::string("cpu_") + c.name, reference); save(std::string("gpu_") + c.name, frame);
        const Gap g = gap(reference, frame, c.block);
        std::cout << c.name << ": differs by " << g.mean << " on average, " << g.most << " at the 95th percentile (of 255); CPU "
                  << cpu->last_stats().renderMilliseconds << " ms, GPU " << gpu->last_stats().renderMilliseconds << " ms" << std::endl;
        if (g.mean > c.mean || g.most > c.most) { std::cout << "FAIL: " << c.name << ": allowed " << c.mean << " and " << c.most << "\n"; good = false; }
    }
    require(good, "light differs from the CPU renderer");
    std::cout << "Player lighting tests passed\n";
    return dve::testing::exit_code(false);
}
} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& exception) {
        std::cerr << "dve_player_lighting_tests: " << exception.what() << '\n';
        return 1;
    }
}
