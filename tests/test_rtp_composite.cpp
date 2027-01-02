// Release presets define NDEBUG; keep the assertions below active in every build type.
#undef NDEBUG

#include "dve/render/blackbody.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "dve/rtp_plugin.hpp"
#include "rtp_volume_pass.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {

using namespace dve;

constexpr std::uint32_t kSize = 64U;

render::PolygonCamera camera_at(float height) {
    render::PolygonCamera camera;
    camera.position = {0.0F, height, 4.5F};
    camera.target = {0.0F, height, 0.0F};
    camera.nearPlane = 0.05F;
    camera.farPlane = 100.0F;
    return camera;
}

render::PolygonRenderTarget backdrop(float depthMeters, const render::PolygonCamera& camera) {
    render::PolygonRenderTarget target;
    target.resize(kSize, kSize);
    const float depth = depthMeters > 0.0F ? (depthMeters - camera.nearPlane) / (camera.farPlane - camera.nearPlane) : 1.0F;
    target.clear({0.05F, 0.08F, 0.12F, 1.0F}, depth);
    return target;
}

float change(const render::PolygonRenderTarget& a, const render::PolygonRenderTarget& b) {
    float sum = 0.0F;
    for (std::size_t i = 0U; i < a.hdrColor.size(); ++i)
        sum += std::abs(a.hdrColor[i].x - b.hdrColor[i].x) + std::abs(a.hdrColor[i].y - b.hdrColor[i].y) +
               std::abs(a.hdrColor[i].z - b.hdrColor[i].z);
    return sum / static_cast<float>(a.hdrColor.size() * 3U);
}

dve::rtp::RtpVolumeView uniform_box(float density, float flame, float kelvin) {
    dve::rtp::RtpVolumeView view;
    view.gridX = view.gridY = view.gridZ = 8U;
    view.worldMin = {-1.0F, 0.0F, -1.0F};
    view.worldMax = {1.0F, 2.0F, 1.0F};
    view.density.assign(512U, density);
    view.flame.assign(512U, flame);
    view.tempK.assign(512U, kelvin);
    view.sunLight.assign(512U, 1.0F);
    view.skyLight.assign(512U, 1.0F);
    view.smokeExtinction = 1.0F;
    view.flameExtinction = 1.0F;
    view.emissionScale = 1.0F;
    view.combustionEnabled = true;
    return view;
}

} // namespace

int main() {
    const auto camera = camera_at(1.0F);
    RenderEnvironment dark;
    dark.sunIntensity = 0.0F;
    dark.globalIlluminationMode = GlobalIlluminationMode::Off;
    const std::size_t centre = (kSize / 2U) * kSize + kSize / 2U;

    // Beer-Lambert through 2 m of black smoke at sigma 0.7/m.
    {
        auto view = uniform_box(0.7F, 0.0F, 293.0F);
        auto target = backdrop(0.0F, camera);
        const auto before = target;
        assert(player::composite_rtp_volume_hdr(view, camera, dark, target, 1.0F, 1U) > 0U);
        const float kept = target.hdrColor[centre].x / before.hdrColor[centre].x;
        assert(std::abs(kept - std::exp(-1.4F)) < 0.01F);
    }
    // An opaque flame shows the blackbody colour and no more, however thick it gets.
    {
        auto view = uniform_box(0.0F, 50.0F, 1800.0F);
        auto target = backdrop(0.0F, camera);
        (void)player::composite_rtp_volume_hdr(view, camera, dark, target, 1.0F, 1U);
        const Float3 body = render::blackbody_rgb(1800.0F);
        assert(std::abs(target.hdrColor[centre].x - body.x) < 0.02F * body.x);
        assert(std::abs(target.hdrColor[centre].y - body.y) < 0.02F * body.y);
    }
    // Scene depth: a surface in front hides the volume, one in the middle hides half of it, and
    // the unit of the frame does not matter.
    {
        const auto view = uniform_box(0.7F, 0.0F, 293.0F);
        auto hidden = backdrop(2.0F, camera);
        assert(player::composite_rtp_volume_hdr(view, camera, dark, hidden, 1.0F, 1U) == 0U);
        auto half = backdrop(4.5F, camera);
        const auto before = half;
        (void)player::composite_rtp_volume_hdr(view, camera, dark, half, 1.0F, 1U);
        assert(std::abs(half.hdrColor[centre].x / before.hdrColor[centre].x - std::exp(-0.7F)) < 0.01F);
        auto scaled = camera;
        for (float* v : {&scaled.position.x, &scaled.position.y, &scaled.position.z, &scaled.target.x, &scaled.target.y,
                         &scaled.target.z, &scaled.nearPlane, &scaled.farPlane}) *v *= 10.0F;
        auto units = before;
        (void)player::composite_rtp_volume_hdr(view, scaled, dark, units, 0.1F, 1U);
        assert(change(units, half) < 1.0e-5F);
    }
    // Scene lamps and particle bins must be checked in Release too.
    {
        auto plume=uniform_box(.75F,0.F,300.F);
        SceneLight spot;
        spot.kind=SceneLightKind::Spot; spot.color={1,0,0}; spot.intensity=35;
        spot.positionMeters={0,1,2}; spot.direction={0,0,-1};
        auto env=dark;
        env.lights={spot};
        auto front=backdrop(0,camera),back=front;
        (void)player::composite_rtp_volume_hdr(plume,camera,env,front,1.F,1);
        env.lights[0].direction={0,0,1};
        (void)player::composite_rtp_volume_hdr(plume,camera,env,back,1.F,1);
        if(!(front.hdrColor[centre].x > back.hdrColor[centre].x+.01F) ||
           front.hdrColor[centre].z!=back.hdrColor[centre].z) return 2;
        for(unsigned i=0;i<16;++i) env.lights.push_back(spot);
        auto constants=player::make_rtp_volume_constants(plume,env);
        if(constants.gridLights[3]!=8) return 3;
        plume.particles={{{0,0,.7F},{0,0,.7F}},{{0,0,.2F},{0,0,.2F}},{{0,0,-1.F},{0,0,-1.F}}};
        std::vector<unsigned> words;
        player::pack_rtp_volume_cells(plume,words);
        const auto old=words.size();
        player::append_rtp_particles(plume,{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1},32,32,constants,words);
        if(constants.tiles[0]!=old || constants.tiles[3]!=2 || words[old+1]!=2 ||
           std::bit_cast<float>(words[constants.tiles[2]+7])!=.2F) return 4;
    }
    // GPU packing keeps the fields.
    {
        const auto view = uniform_box(0.37F, 1.9F, 1723.0F);
        std::vector<std::uint32_t> words;
        player::pack_rtp_volume_cells(view, words);
        const auto half = [](std::uint32_t h) { return std::ldexp(1.0F + static_cast<float>(h & 1023U) / 1024.0F, static_cast<int>((h >> 10U) & 31U) - 15); };
        assert(words.size() == 1024U);
        assert(std::abs(half(words[0] & 0xFFFFU) - 0.37F) < 4.0e-4F && std::abs(half(words[0] >> 16U) - 1.9F) < 2.0e-3F);
        assert(std::abs(static_cast<float>(words[1] & 0xFFFFU) * 4096.0F / 65535.0F - 1723.0F) < 0.1F && (words[1] >> 16U) == 0xFFFFU);
    }
    // Real presets: fire glows warmer than its surroundings without the sun, smoke only shows lit.
    const RenderEnvironment day;
    dve::rtp::RtpPluginConfig config;
    config.quality = dve::rtp::RtpVolumeQuality::Low;
    float fireDelta = 0.0F, smokeDelta = 0.0F;
    {
        dve::rtp::RtpPlugin fire(config);
        assert(fire.loadPreset("assets/rtp_presets/100_GPUP_Planet_Explosion.rtpp"));
        for (int i = 0; i < 12; ++i) fire.tick(1.0F / 60.0F);
        auto target = backdrop(0.0F, camera);
        const auto before = target;
        const auto pixels = player::composite_rtp_volume_hdr(fire.volumeView(), camera, dark, target, 1.0F);
        fireDelta = change(target, before);
        assert(pixels > 100U && fireDelta > 0.02F);
        float red = 0.0F, blue = 0.0F;
        for (std::size_t i = 0U; i < target.hdrColor.size(); ++i) {
            assert(std::isfinite(target.hdrColor[i].x) && target.hdrColor[i].x >= 0.0F);
            red += target.hdrColor[i].x; blue += target.hdrColor[i].z;
        }
        assert(red > 1.5F * blue);
        std::vector<SceneLight> lights;
        player::append_flame_lights(fire.volumeView(), lights);
        assert(!lights.empty() && lights.front().validate());
    }
    {
        dve::rtp::RtpPlugin smoke(config);
        assert(smoke.loadPreset("assets/rtp_presets/120_Billowy_Smoke.rtpp"));
        for (int i = 0; i < 60; ++i) smoke.tick(1.0F / 60.0F);
        auto target = backdrop(0.0F, camera);
        const auto before = target;
        (void)player::composite_rtp_volume_hdr(smoke.volumeView(), camera, day, target, 1.0F, 1U);
        smokeDelta = change(target, before);
        auto threaded = before;
        (void)player::composite_rtp_volume_hdr(smoke.volumeView(), camera, day, threaded, 1.0F, 5U);
        assert(smokeDelta > 0.005F && change(threaded, target) == 0.0F);
    }
    std::cout << "dve_rtp_composite_tests PASS | fire_delta=" << fireDelta << " | smoke_delta=" << smokeDelta << '\n';
    return 0;
}
