// The Vulkan player's water against the CPU player's on the same PlayerRenderView: the ocean's surface with waves,
// wakes, surf and foam, the look through it, under it, lamps under water and spray. Set DVE_PLAYER_SURFACES_DIR to
// keep the pictures; arguments pick cases by name. No Vulkan device, or no compiled shaders -> honest skip (77).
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

struct Scene {
    PlayerRenderView& view;
    OceanField sea;
    WaterVolumeSettings volume;
    std::vector<UnderwaterLamp> lamps;
    std::vector<WaterSprayEffect> spray;
    bool body{false};
};
struct Case { const char* name; std::function<void(Scene&)> set; std::uint32_t skip; };   // skip: rows at the top left out. Near the horizon a 2x2 block of the CPU's is many metres deep

void look(Scene& s, Float3 from, Float3 at) { s.view.camera.position = from; s.view.camera.target = at; }
void waves(Scene& s, OceanPreset preset) { require(s.sea.set_preset(preset), "ocean preset"); }
void wake(Scene& s, Float2 at, Float2 way, double age) {
    WaterWakeEvent w; w.position = at; w.direction = way; w.bornSeconds = s.view.oceanTime - age; w.amplitude = 0.6F; w.wavelength = 2.5F; w.width = 1.5F; w.speed = 1.5F;
    require(s.sea.emit_wake(w), "wake");
}
void lamp(Scene& s, Float3 at, Float3 way) { UnderwaterLamp l; l.position = at; l.direction = way; l.intensity = 25.0F; s.lamps.push_back(l); }

int run(int argc, char** argv) {
    if (!vulkan_player_renderer_available()) return dve::testing::skip("Vulkan player renderer: built without SPIR-V shaders");
    std::string error;
    VulkanPlayerRendererOptions options;
    const std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    if (!gpu) {
        if (std::getenv("DVE_REQUIRE_VULKAN") != nullptr) throw std::runtime_error("Vulkan required: " + error);
        return dve::testing::skip("Vulkan player renderer: " + error);
    }
    require(gpu->resize(kWidth, kHeight, &error), error);

    // z is up: the sea floor, and a post that stands in the water and out of it
    VoxelObject floor{1}, post{2};
    for (int x = -24; x < 24; ++x) for (int y = -20; y < 28; ++y) (void)floor.set_voxel({x, y, -1}, 1);
    for (int x = -1; x < 2; ++x) for (int y = -1; y < 2; ++y) for (int z = 0; z < 20; ++z) (void)post.set_voxel({x, y, z}, 1);
    const std::vector<Case> cases{
        {"calm", [](Scene&) {}, 24U},
        {"breeze", [](Scene& s) { waves(s, OceanPreset::Breeze); }, 24U},
        {"storm", [](Scene& s) { waves(s, OceanPreset::Storm); look(s, {2, -14, 7}, {0, 4, 0}); }, 60U},
        {"wakes", [](Scene& s) { waves(s, OceanPreset::Breeze); wake(s, {1, -2}, {0, 1}, 1.2); wake(s, {-3, 1}, {1, 0}, 2.0); }, 24U},
        {"surf", [](Scene& s) { WaterCoast c; c.shoreline = {0, 20}; c.halfWidth = 60; require(s.sea.set_coast(c), "coast"); }, 44U},
        {"through", [](Scene& s) { s.body = true; waves(s, OceanPreset::Breeze); }, 40U},
        {"turbid", [](Scene& s) { s.body = true; s.volume.clarity = WaterClarity::Turbid; }, 24U},
        {"under", [](Scene& s) { s.body = true; waves(s, OceanPreset::Breeze); look(s, {1.5F, -8, -3.2F}, {0, 0, -2.8F}); }, 0U},
        {"lamps", [](Scene& s) { s.body = true; s.volume.clarity = WaterClarity::Coastal; s.view.environment.skyColor = {0.02F, 0.03F, 0.05F}; s.view.environment.sunIntensity = 0.05F;
             look(s, {1.5F, -8, -3.2F}, {0, 0, -3.2F}); lamp(s, {1.0F, -7.5F, -3.4F}, {-0.1F, 1, -0.05F}); lamp(s, {-3.0F, -2.0F, -1.5F}, {0.5F, 0.4F, -0.8F}); }, 0U},
        {"spray", [](Scene& s) { for (int i = 0; i < 40; ++i) { const float t = static_cast<float>(i); WaterSprayEffect d; d.position = {std::sin(t * 2.4F) * 2.0F, std::cos(t * 1.7F) * 2.0F, 0.2F + 0.05F * t}; d.age = 0.01F * t; d.radius = 0.1F + 0.005F * t; s.spray.push_back(d); } }, 24U},
    };
    bool good = true;
    for (const Case& c : cases) {
        if (argc > 1 && std::none_of(argv + 1, argv + argc, [&](const char* a) { return std::string(a) == c.name; })) continue;
        PlayerRenderView view;
        view.camera.position = {2.0F, -9.0F, 3.2F}; view.camera.target = {0.0F, 0.0F, -0.6F}; view.camera.up = {0, 0, 1};
        view.camera.verticalFieldOfViewRadians = 0.9F; view.camera.nearPlane = 0.05F; view.camera.farPlane = 200.0F;
        view.oceanTime = 12.25;
        RenderEnvironment& e = view.environment;
        e.sunDirection = {-0.32F, -0.27F, 0.91F}; e.sunIntensity = 1.2F; e.skyColor = {0.35F, 0.5F, 0.75F};
        e.ambientOcclusionSamples = 0U; e.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere; e.shadowMode = ShadowMode::Off;
        Scene s{view, {}, {}, {}, {}};
        s.volume.floorZ = -5.0F;
        c.set(s);
        view.ocean = &s.sea; view.waterVolume = s.body ? &s.volume : nullptr; view.underwaterLamps = s.lamps; view.waterSpray = s.spray;
        std::vector<VoxelMaterialDefinition> sand(2), wood(2);
        sand[1].baseColor = {0.7F, 0.62F, 0.45F, 1.0F}; wood[1].baseColor = {0.4F, 0.25F, 0.15F, 1.0F};
        VoxelMaterialDefinition paint; paint.baseColor = {0.75F, 0.2F, 0.1F, 1.0F};
        const CookedPolygonAsset buoy = ball(0.8F, paint);
        std::vector<GameRenderObject> objects(4);
        objects[0].id = 1U; objects[0].voxels = &floor; objects[0].materials = sand; objects[0].transform.position = {0, 0, -5};
        objects[1].id = 2U; objects[1].voxels = &post; objects[1].materials = wood; objects[1].transform.position = {0, 0, -5};
        objects[0].kind = objects[1].kind = GameGeometryKind::Voxel; objects[0].voxelSizeMeters = objects[1].voxelSizeMeters = 0.35F;
        for (std::size_t i = 2; i < 4U; ++i) { objects[i].id = static_cast<GameObjectId>(i + 1U); objects[i].kind = GameGeometryKind::Polygon; objects[i].polygon = &buoy; }
        objects[2].transform.position = {-2.2F, -1.0F, 0.0F}; objects[3].transform.position = {1.8F, 0.5F, -3.4F};
        view.objects = objects;
        const std::unique_ptr<IPlayerRenderer> cpu = make_cpu_player_renderer(nullptr, {});
        require(cpu->resize(kWidth, kHeight, &error) && cpu->render(view, &error) && cpu->present(&error), std::string(c.name) + ": CPU frame failed: " + error);
        require(gpu->render(view, &error) && gpu->present(&error), std::string(c.name) + ": GPU frame failed: " + error);
        const Rgba8Image reference = *cpu->readback(), frame = *gpu->readback();
        save(std::string("cpu_") + c.name, reference); save(std::string("gpu_") + c.name, frame);
        const auto below = [&](Rgba8Image image) { image.pixels.erase(image.pixels.begin(), image.pixels.begin() + static_cast<std::ptrdiff_t>(c.skip) * kWidth * 4); image.height -= c.skip; return image; };
        const Gap g = gap(below(reference), below(frame), 4U);   // the CPU shades the surface once per 2x2 pixels
        std::cout << c.name << ": differs by " << g.mean << " on average, " << g.most << " at the 95th percentile (of 255)" << std::endl;
        if (g.mean > 0.8 || g.most > 4.0) { std::cout << "FAIL: " << c.name << ": allowed 0.8 and 4\n"; good = false; }
    }
    require(good, "water differs from the CPU renderer");
    std::cout << "Player water tests passed\n";
    return dve::testing::exit_code(false);
}
} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& exception) {
        std::cerr << "dve_player_water_tests: " << exception.what() << '\n';
        return 1;
    }
}
