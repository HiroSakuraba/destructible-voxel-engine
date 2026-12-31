// The Vulkan player's fog (src/player/fog_pass.cpp, shaders/player_fog_ps.hlsl) against the CPU player's, on the same
// PlayerRenderView: distance fog, height falloff, sun-lit volumetric fog with shafts, and local fog volumes. Everything
// solid is black, so that what light there is comes from the fog. Set DVE_PLAYER_FOG_DIR to keep the pictures.
// No Vulkan device, or no compiled shaders -> honest skip (77).
#include "dve_test_skip.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "../apps/prism_gallery.hpp"
#include "dve/crystal_optics.hpp"
#include "dve/gabor_volume.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/player/vulkan_player_renderer.hpp"
#include "dve/voxel_object.hpp"
#include "dve/water_volume.hpp"

namespace {
using namespace dve;
using namespace dve::player;
constexpr std::uint32_t kWidth = 192U, kHeight = 128U;

void require(bool condition, const std::string& message) { if (!condition) throw std::runtime_error(message); }

void save(const std::string& name, const Rgba8Image& image) {
    const char* folder = std::getenv("DVE_PLAYER_FOG_DIR");
    if (folder == nullptr) return;
    std::ofstream out(std::filesystem::path(folder) / (name + ".ppm"), std::ios::binary);
    out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    for (std::size_t i = 0; i < image.pixels.size(); i += 4U) out.write(reinterpret_cast<const char*>(image.pixels.data() + i), 3);
}

struct Gap { double mean{}, worst{}, cpu{}, gpu{}; };   // of 255: average and 99th percentile of the differences, average brightness
Gap gap(const Rgba8Image& a, const Rgba8Image& b) {
    Gap out;
    std::vector<int> all;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) {
        if (i % 4U == 3U) continue;
        const int d = std::abs(int(a.pixels[i]) - int(b.pixels[i]));
        all.push_back(d); out.mean += d; out.cpu += a.pixels[i]; out.gpu += b.pixels[i];
    }
    const double n = static_cast<double>(all.size());
    out.mean /= n; out.cpu /= n; out.gpu /= n;
    std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() * 99U / 100U), all.end());
    out.worst = all[all.size() * 99U / 100U];
    return out;
}

GaborVolumeAsset cloud(bool waves) {
    GaborVolumeAsset asset;
    for (int i = 0; i < 40; ++i) {   // more than one leaf of the tree
        GaborVolumePrimitive p;
        const float t = static_cast<float>(i) * 2.399F, r = 0.11F * std::sqrt(static_cast<float>(i));
        p.center = {r * std::cos(t), 0.35F * std::sin(static_cast<float>(i) * 1.7F), r * std::sin(t)};
        p.scale = {0.14F, 0.10F, 0.18F};
        p.rotation = {0.0F, std::sin(0.5F * t), 0.0F, std::cos(0.5F * t)};
        p.opacity = 0.9F; p.extent = 2.5F;
        p.frequency = waves && i % 2 == 0 ? 6.0F : 0.0F;
        asset.primitives.push_back(p);
    }
    asset.material.albedoTint = {0.9F, 0.7F, 0.5F};
    asset.material.anisotropy = 0.4F;
    asset.recompute_bounds_and_hash();
    std::string error;
    require(asset.validate(&error), "test cloud: " + error);
    return asset;
}

int run() {
    if (!vulkan_player_renderer_available()) return dve::testing::skip("Vulkan player renderer: built without SPIR-V shaders");
    // A floor, a wall, and a roof with a hole in it for the light to fall through
    VoxelObject floor{1}, tower{2}, roof{3};
    for (int x = -30; x < 30; ++x) for (int z = -30; z < 30; ++z) for (int y = -2; y < 0; ++y) (void)floor.set_voxel({x, y, z}, 1);
    for (int x = 0; x < 6; ++x) for (int z = 0; z < 6; ++z) for (int y = 0; y < 18; ++y) (void)tower.set_voxel({x, y, z}, 1);
    for (int x = -12; x < 12; ++x) for (int z = -12; z < 12; ++z) if (x < -4 || x >= 4 || z < -4 || z >= 4) for (int y = 0; y < 2; ++y) (void)roof.set_voxel({x, y, z}, 1);
    std::vector<VoxelMaterialDefinition> black(2);
    for (VoxelMaterialDefinition& m : black) { m.baseColor = {0, 0, 0, 1}; m.specular = 0.0F; }
    std::vector<GameRenderObject> objects(3);
    const std::array<VoxelObject*, 3> solids{&floor, &tower, &roof};
    for (std::size_t i = 0; i < 3U; ++i) {
        objects[i].id = i + 1U; objects[i].kind = GameGeometryKind::Voxel; objects[i].voxels = solids[i];
        objects[i].voxelSizeMeters = 0.1F; objects[i].materials = black;
    }
    objects[1].transform.position = {1.2F, 0.0F, -1.6F};
    objects[2].transform.position = {-0.6F, 2.2F, 0.0F};

    PlayerRenderView base;
    base.objects = objects;
    base.camera.position = {3.2F, 1.5F, 4.4F};
    base.camera.target = {0.0F, 0.9F, 0.0F};
    base.camera.verticalFieldOfViewRadians = 0.95F;
    base.camera.nearPlane = 0.05F; base.camera.farPlane = 60.0F;
    base.environment.sunDirection = {0.35F, 0.85F, 0.25F};
    base.environment.sunIntensity = 1.5F;
    base.environment.skyColor = base.environment.groundColor = {0, 0, 0};
    base.environment.ambientOcclusionSamples = 0U;
    base.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
    base.environment.fogDensityPerMeter = 0.0F;

    std::string error;
    VulkanPlayerRendererOptions options;
    options.shadowDistanceMeters = 20.0F;
    const std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    if (!gpu) {
        if (std::getenv("DVE_REQUIRE_VULKAN") != nullptr) throw std::runtime_error("Vulkan required: " + error);
        return dve::testing::skip("Vulkan player renderer: " + error);
    }
    require(gpu->resize(kWidth, kHeight, &error), error);

    const GaborVolumeAsset plain = cloud(false), waves = cloud(true);
    std::vector<render::CpuFogVolume> clouds(3);
    clouds[0].asset = &waves; clouds[0].transform.position = {0.0F, 0.9F, 0.6F}; clouds[0].scale = {1.4F, 1.0F, 1.4F};
    clouds[0].transform.rotation = {0.0F, std::sin(0.35F), 0.0F, std::cos(0.35F)};
    clouds[1].asset = &plain; clouds[1].transform.position = {0.7F, 1.2F, 0.2F}; clouds[1].scale = {1.0F, 1.6F, 1.0F};
    clouds[2].asset = &plain; clouds[2].transform.position = {-1.6F, 0.6F, -1.0F};
    const std::vector<render::CpuFogLight> lamps{{{-1.2F, 1.4F, 0.6F}, {1.0F, 0.5F, 0.2F}, 3.0F, 5.0F}};

    struct Case { const char* name; std::function<void(PlayerRenderView&)> set; double mean, worst; };
    const std::vector<Case> cases{
        {"none", [](PlayerRenderView&) {}, 0.05, 1},
        {"distance", [](PlayerRenderView& v) { v.environment.fogDensityPerMeter = 0.12F; v.environment.fogStartMeters = 2.0F; v.environment.fogColor = {0.5F, 0.6F, 0.7F}; }, 0.15, 2},
        {"height", [](PlayerRenderView& v) { v.environment.fogDensityPerMeter = 0.5F; v.environment.fogColor = {0.5F, 0.6F, 0.7F}; v.environment.fogHeightFalloffPerMeter = 2.5F; v.environment.fogBaseHeightMeters = 0.2F; }, 0.15, 2},
        {"air", [](PlayerRenderView& v) { v.environment.volumetricFogDensityPerMeter = 0.10F; v.environment.volumetricFogHeightFalloffPerMeter = 0.4F; v.environment.volumetricFogBaseHeightMeters = 0.5F;
             v.environment.volumetricFogMaxDistanceMeters = 25.0F; v.environment.shadowMode = ShadowMode::Off; }, 0.15, 2},
        {"shafts", [](PlayerRenderView& v) { v.environment.volumetricFogDensityPerMeter = 0.12F; v.environment.volumetricFogHeightFalloffPerMeter = 0.0F;
             v.environment.volumetricFogMaxDistanceMeters = 12.0F; v.environment.volumetricFogSamples = 64U; }, 0.4, 4},
        {"shafts-sky", [](PlayerRenderView& v) { v.environment.volumetricFogDensityPerMeter = 0.12F; v.environment.volumetricFogHeightFalloffPerMeter = 0.0F;
             v.environment.volumetricFogMaxDistanceMeters = 12.0F; v.environment.volumetricFogSamples = 64U; v.environment.skyColor = {0.10F, 0.16F, 0.25F}; }, 0.5, 4},
        {"clouds", [&](PlayerRenderView& v) { v.fogVolumes = clouds; v.fogSettings.stepMeters = 0.02F; v.fogSettings.maximumSteps = 512U; }, 0.2, 2},
        {"clouds-distance", [&](PlayerRenderView& v) { v.fogVolumes = clouds; v.fogSettings.stepMeters = 0.02F; v.fogSettings.maximumSteps = 512U;
             v.environment.fogDensityPerMeter = 0.15F; v.environment.fogStartMeters = 1.0F; v.environment.fogColor = {0.3F, 0.4F, 0.6F}; }, 0.2, 2},
        {"clouds-lit", [&](PlayerRenderView& v) { v.fogVolumes = clouds; v.fogSettings.stepMeters = 0.03F; v.fogSettings.maximumSteps = 256U; v.fogSettings.scattering = true;
             v.fogSettings.volumeShadows = true; v.fogSettings.lights = lamps; v.environment.sunIntensity = 4.0F; }, 0.6, 8},
    };
    bool good = true;
    for (const Case& c : cases) {
        PlayerRenderView view = base;
        c.set(view);
        CpuPlayerRendererOptions cpuOptions;
        cpuOptions.quality = CpuRenderQuality::Reference;
        const std::unique_ptr<IPlayerRenderer> cpu = make_cpu_player_renderer(nullptr, cpuOptions);   // fresh: its fog noise starts with the frame count
        require(cpu->resize(kWidth, kHeight, &error) && cpu->render(view, &error) && cpu->present(&error), std::string(c.name) + ": CPU frame failed: " + error);
        require(gpu->render(view, &error) && gpu->present(&error), std::string(c.name) + ": GPU frame failed: " + error);
        const Rgba8Image reference = *cpu->readback(), frame = *gpu->readback();
        save(std::string("cpu_") + c.name, reference); save(std::string("gpu_") + c.name, frame);
        const Gap g = gap(reference, frame);
        const bool lit = std::string(c.name) == "none" ? g.cpu < 1.0 : g.cpu > 4.0;
        std::cout << c.name << ": brightness cpu " << g.cpu << " gpu " << g.gpu << ", differs by " << g.mean << " on average, " << g.worst << " at the 99th percentile\n";
        if (!lit) { std::cout << "FAIL: " << c.name << ": the scene is not lit as the test needs it\n"; good = false; }
        if (g.mean > c.mean || g.worst > c.worst) { std::cout << "FAIL: " << c.name << ": allowed " << c.mean << " and " << c.worst << "\n"; good = false; }
    }
    // Exercise pipeline switching and reuse of the same three upload slots.
    PlayerRenderView laserView = base;
    laserView.environment.sunIntensity = 0;
    laserView.environment.volumetricFogDensityPerMeter = 0.08F;
    laserView.environment.volumetricFogMaxDistanceMeters = 12;
    laserView.environment.volumetricFogAlbedo = {1, 1, 1};
    LaserEmitter beam{{-1,1,1}, {1,0,0}, {8,0,0}, 0.04F, 3};
    auto red = [&]() {
        require(gpu->render(laserView, &error) && gpu->present(&error), "R3V frame failed " + error);
        const auto image = *gpu->readback();
        int peak = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4)
            peak = std::max(peak, int(image.pixels[i]) - int(image.pixels[i+1]));
        return peak;
    };
    const int baseline = red();
    laserView.lasers = std::span(&beam, 1);
    require(red() > baseline + 30, "R3V beam missing");
    laserView.caustics=CausticMode::Off;
    require(red()==baseline,"disabled laser still scattering");
    laserView.caustics=CausticMode::Project;
    require(red()>baseline+30,"laser failed to resume");
    beam.origin.y = 2;
    require(red() > baseline + 30, "R3V moving beam missing");
    beam.power.x = 0;
    require(red() == baseline, "R3V zero power leaked");
    laserView.lasers = {};
    require(red() == baseline, "stale R3V after disabling");
    std::array<LaserEmitter,4> batch{};
    for (unsigned i=0;i<batch.size();++i) {
        batch[i]=beam;
        batch[i].origin.y=.6F+.25F*float(i);
        batch[i].power={3,0,0};
    }
    laserView.lasers=batch;
    const int cached=red();
    require(gpu->last_stats().beams.rebuilt,"missing initial field dispatch");
    require(cached>baseline+30 && red()==cached,"cached field mismatch");
    require(gpu->last_stats().beams.reused,"unchanged beams rebuilt the field");
    batch[0].power.x=4;
    (void)red();
    require(gpu->last_stats().beams.rebuilt,"changed power reused stale field");
    for (auto& l:batch) l.power={};
    require(red()==baseline,"stale cached field after power change");
    laserView.lasers={};
    LaserEmitter point{{0,1,0},{0,-1,0},{.08F,0,0},.06F,.99F};
    laserView.lasers=std::span(&point,1);
    const int shortRay=red();
    point.range=2;
    require(red()>shortRay+15,"laser receiver missing");
    point.range=.99F;
    require(red()==shortRay,"stale laser impact");
    laserView.lasers={};
    // A clear block casts a sheet of sunlight into the fog below it.
    VoxelObject prism{4};
    for (int x=-6;x<6;++x) for (int z=-6;z<6;++z) for (int y=12;y<16;++y)
        (void)prism.set_voxel({x,y,z},1);
    auto clear=black;
    clear[1].transmission=1;
    clear[1].indexOfRefraction=1.52F;
    GameRenderObject pane=objects[0];
    pane.id=4; pane.voxels=&prism; pane.materials=clear;
    laserView.objects=std::span(&pane,1);
    laserView.environment.sunIntensity=6;
    laserView.environment.sunDirection={.25F,1,.15F};
    laserView.camera.position={0,1,4};
    laserView.camera.target={0,.7F,0};
    auto capture=[&](bool enabled,const char* name) {
        laserView.causticFog=enabled;
        require(gpu->render(laserView,&error) && gpu->present(&error),"caustic fog "+error);
        const auto frame=*gpu->readback();
        save(name,frame);
        return frame;
    };
    const auto off=capture(false,"glass_off");
    const auto on=capture(true,"glass_on");
    const auto glassGap=gap(off,on);
    std::cout<<"Glass beam mean difference "<<glassGap.mean<<'\n';
    require(glassGap.mean>.001 && glassGap.gpu>glassGap.cpu,"missing glass ribbons");
    require(gap(off,capture(false,"glass_reset")).mean==0,"stale glass ribbons");
    laserView.caustics=CausticMode::Realtime;
    const auto fast=capture(false,"glass_realtime");
    require(gap(off,fast).mean>.001,"realtime lost glass ribbons");
    const auto rgb=gpu->last_stats().beams;
    require(rgb.sunRibbons>=3,"missing RGB strip");
    laserView.caustics=CausticMode::VR;
    const auto vr=capture(false,"glass_vr");
    require(gpu->last_stats().beams.reused && gap(off,vr).mean>.001,"VR lost cached RGB ribbons");
    // The eyes straddle a rounding boundary. A monocular cache key would
    // alternate between x=0 and x=1 on every draw.
    const auto savedCamera=laserView.camera;
    laserView.voxelLodOtherEye=savedCamera;
    laserView.camera.position.x=.468F;
    laserView.voxelLodOtherEye->position.x=.532F;
    capture(false,"left_eye");
    require(gpu->last_stats().beams.rebuilt,"stereo midpoint did not move the field");
    std::swap(laserView.camera,*laserView.voxelLodOtherEye);
    capture(false,"right_eye");
    require(gpu->last_stats().beams.reused,"second eye rebuilt the field");
    laserView.camera=savedCamera;
    laserView.voxelLodOtherEye.reset();
    CrystalOptics crystal;
    crystal.clear={0,1};
    pane.crystals=&crystal;
    clear[1].transmission=0;
    capture(false,"crystal_vr");
    require(gpu->last_stats().beams.sunRibbons>=3,"clear crystal proxy lost sunlight");
    LaserEmitter white{{.03F,2.4F,.02F},{.13F,-1,0},{5,5,5},.025F,4};
    laserView.lasers=std::span(&white,1);
    capture(false,"crystal_split");
    const auto split=gpu->last_stats().beams;
    std::cout<<"VR sun ribbons "<<split.sunRibbons<<", reflected spectral paths "<<split.reflectedPaths<<'\n';
    require(split.reflectedPaths>=3 && split.segments>split.sunRibbons+1,"missing reflected white laser paths");
    laserView.lasers={};
    pane.crystals=nullptr;
    clear[1].transmission=1;
    laserView.caustics=CausticMode::Quality;
    const auto detailed=capture(false,"glass_quality");
    require(gpu->last_stats().beams.sunRibbons>rgb.sunRibbons,"missing quality strips");
    require(gap(off,detailed).mean>.001 && gap(fast,detailed).mean>0,"quality lost extra ribbons");
    laserView.caustics=CausticMode::Off;
    laserView.lasers=std::span(&beam,1);
    require(gap(off,capture(true,"glass_disabled")).mean==0,"off leaked beams");
    laserView.lasers={};
    laserView.caustics=CausticMode::Realtime;
    require(gap(fast,capture(false,"glass_resumed")).mean==0,"mode switch left a stale grid");
    laserView.caustics=CausticMode::Project;
    // Many segments: eight white emitters angled through a stack of clear slabs split into
    // six spectral traces each, with reflection branches, packing well over 409 segments.
    // The field upload buffer must grow to fit the key instead of refusing the frame.
    {
        VoxelObject slabs{5};
        for (int sx=-45;sx<=45;sx+=3)
            for (int y=-80;y<=80;++y) for (int z=-6;z<=6;++z) (void)slabs.set_voxel({sx,y,z},1);
        GameRenderObject slabObject=objects[0];
        slabObject.id=5; slabObject.voxels=&slabs; slabObject.materials=clear;
        laserView.objects=std::span(&slabObject,1);
        std::array<LaserEmitter,8> many{};
        for (unsigned i=0;i<many.size();++i)
            many[i]={{-1.05F,-1.0F+0.25F*float(i),0},{1,0.35F,0},{2,2,2},0.04F,12};
        laserView.lasers=many;
        laserView.causticFog=true;
        laserView.environment.sunIntensity=0;
        for (int frame=0;frame<4;++frame)
            require(gpu->render(laserView,&error) && gpu->present(&error),
                    "many-segment R3V frame "+std::to_string(frame)+": "+error);
        laserView.lasers={};
        laserView.causticFog=false;
        laserView.environment.sunIntensity=6;
    }
    laserView.objects={};
    OceanField sea;
    require(sea.set_preset(OceanPreset::Breeze),"ocean preset");
    WaterVolumeSettings water;
    laserView.waterVolume=&water; laserView.ocean=&sea;
    laserView.environment.sunDirection={0,.5F,1};
    laserView.camera.position={0,-1,-2};
    laserView.camera.target={0,-3,-3};
    laserView.camera.up={0,0,1};
    const auto dry=capture(false,"water_off");
    const auto wet=capture(true,"water_on");
    std::cout<<"Water beam mean difference "<<gap(dry,wet).mean<<'\n';
    require(gap(dry,wet).mean>.001,"missing underwater ribbons");
    laserView.caustics=CausticMode::Off;
    require(gap(dry,capture(true,"water_disabled")).mean==0,"off leaked water focusing");
    laserView.caustics=CausticMode::Realtime;
    require(gap(wet,capture(false,"water_resumed")).mean==0,"water focusing did not return");
    laserView.caustics=CausticMode::VR;
    const auto wetVR=capture(false,"water_vr");
    require(gap(dry,wetVR).mean>.001,"VR lost underwater focusing");
    laserView.caustics=CausticMode::Project;
    laserView.oceanTime=1.25;
    const auto moved=capture(true,"water_moved");
    require(gap(moved,wet).mean>.001,"frozen ocean lighting");
    // The mixed-material gallery has a broad floor and a prism with a
    // narrow exit aperture. Check automatic sunlight without a laser.
    PrismGallery gallery;
    gallery.apply(laserView,0,.24F);
    laserView.caustics=CausticMode::VR;
    capture(false,"gallery_sun");
    require(gpu->last_stats().beams.sunRibbons>=3,"gallery missed the refractive aperture");
    // World-space projection without fog, including changes to the same object IDs.
    laserView=base;
    laserView.environment.sunIntensity=0;
    laserView.environment.volumetricFogDensityPerMeter=0;
    laserView.caustics=CausticMode::Off;
    laserView.camera.position={0,1.6F,3.6F};
    laserView.camera.target={0,0,0};
    auto whiteSurface=black;
    whiteSurface[1].baseColor={.9F,.9F,.9F,1};
    VoxelObject shutter{91};
    for (int x=-6;x<6;++x) for (int z=-6;z<6;++z) (void)shutter.set_voxel({x,0,z},1);
    std::array<GameRenderObject,2> screens{objects[0],objects[0]};
    screens[0].materials=whiteSurface;
    screens[1].id=91; screens[1].voxels=&shutter;
    screens[1].transform.position={2,1.5F,0};
    laserView.objects=screens;
    const int dark=red();
    std::vector<Float3> slide(32*32);
    for (int x=9;x<23;++x) for (int y=9;y<23;++y) slide[y*32+x]={1,0,0};
    laserView.projector=SlideProjector{{0,3,0},{0,-1,0},{0,0,-1},45,60,8,32,slide};
    require(red()>dark+40,"missing voxel projection");
    capture(false,"voxel_slide");
    screens[1].transform.position.x=0;
    require(red()<=dark+2,"projector shone through moving blocker");
    for (int x=-4;x<4;++x) for (int z=-4;z<4;++z) (void)shutter.set_voxel({x,0,z},0);
    require(red()>dark+40,"shadow survived destruction");
    for (int x=-9;x<9;++x) for (int z=-9;z<9;++z) for (int y=-2;y<0;++y)
        (void)floor.set_voxel({x,y,z},0);
    require(red()<=dark+2,"projection remained over missing floor");
    CookedPolygonAsset screen;
    screen.materials.resize(1);
    screen.materials[0].baseColor={1,1,1,1};
    screen.materialBindings.resize(1);
    for (auto p:std::array<Float3,4>{{{-3,0,-3},{-3,0,3},{3,0,3},{3,0,-3}}})
        screen.vertices.push_back({p,{0,1,0}});
    screen.indices={0,1,2,0,2,3};
    screen.submeshes.push_back({"screen",0,6,0});
    screen.bounds={{-3,0,-3},{3,0,3}};
    screen.contentHash=polygon_asset_content_hash(screen);
    screens[0].kind=GameGeometryKind::Polygon;
    screens[0].id=92; screens[0].polygon=&screen; screens[0].voxels=nullptr;
    require(red()>dark+40,"missing polygon projection");
    capture(false,"polygon_slide");
    // A thin raised receiver should still catch light after replacing the opening.
    screens[1].materials=whiteSurface;
    screens[1].transform.position={0,.015F,0};
    for (int x=-4;x<4;++x) for (int z=-4;z<4;++z) (void)shutter.set_voxel({x,0,z},1);
    require(red()>dark+40,"missing close projector blocker");
    screens[1].transform.position={2,1.5F,0};
    laserView.projector->range=2;
    require(red()<=dark+2,"projector exceeded range");
    laserView.projector->range=8;
    laserView.objects=std::span(screens.data(),1);
    require(red()>dark+40 && red()>dark+40,"static slide disappeared");
    screens[0].transform.position.x=10;
    require(red()<=dark+2,"cached slide ignored mesh motion");
    screens[0].transform.position.x=0;
    require(red()>dark+40,"cached slide did not follow mesh");
    for (auto& pixel:slide) pixel={};
    require(red()<=dark+2,"cached slide ignored pixel edit");
    laserView.projector->up=laserView.projector->direction;
    require(!gpu->render(laserView,&error),"parallel projector axes accepted");
    // The same baked stack should shade polygon and voxel records, without a slide.
    laserView.projector.reset();
    // Dark stock leaves room for the colored reflection before tone mapping.
    screen.materials[0].baseColor={.015F,.015F,.015F,1};
    screen.materials[0].roughness=.36F;
    screen.contentHash=polygon_asset_content_hash(screen);
    laserView.environment.sunDirection={0,1,-.5F};
    laserView.environment.sunIntensity=8;
    laserView.environment.skyColor={.5F,.5F,.5F};
    auto verifyFilm=[&](std::uint64_t id) {
        laserView.structuralFilm.reset();
        const auto plain=red();
        auto& film=laserView.structuralFilm.emplace();
        film.reflection.fill({1,0,0});
        film.object=id+10000;
        require(std::abs(red()-plain)<3,"film escaped object selection");
        film.object=id;
        const int coated=red();
        std::cout<<"Film "<<id<<" red excess "<<plain<<" -> "<<coated<<'\n';
        require(coated>plain+10,"film missing from selected receiver");
        film.reflection.fill({0,1,0});
        require(red()<plain+5,"stale film table");
        film.reflection[0].x=2;
        require(!gpu->render(laserView,&error),"invalid film table accepted");
        laserView.structuralFilm.reset();
    };
    verifyFilm(92);
    screens[0]=objects[0];
    auto charcoal=black;
    charcoal[1].baseColor={.015F,.015F,.015F,1};
    charcoal[1].roughness=.36F;
    screens[0].materials=charcoal;
    verifyFilm(screens[0].id);
    // Refused like on the CPU
    std::vector<render::CpuFogVolume> many(33, clouds[1]);
    PlayerRenderView crowded = base;
    crowded.fogVolumes = many;
    require(!gpu->render(crowded, &error), "33 fog volumes were accepted");
    require(gpu->render(base, &error), "no frame after a refused one: " + error);
    // Survives a new size
    PlayerRenderView view = base;
    cases[4].set(view);
    require(gpu->resize(96U, 64U, &error) && gpu->render(view, &error) && gpu->present(&error), "fog after resize: " + error);
    require(good, "fog differs from the CPU renderer");
    std::cout << "Player fog tests passed\n";
    return dve::testing::exit_code(false);
}
} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& exception) {
        std::cerr << "dve_player_fog_tests: " << exception.what() << '\n';
        return 1;
    }
}
