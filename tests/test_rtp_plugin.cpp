// Release presets define NDEBUG; keep the assertions below active in every build type.
#undef NDEBUG

#include "dve/rtp_plugin.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

namespace {

using namespace dve;
using dve::rtp::RtpEffectKind;

float total(const std::vector<float>& values) {
    float sum = 0.0F;
    for (const float value : values) sum += value;
    return sum;
}

dve::rtp::RtpPluginConfig quick() {
    dve::rtp::RtpPluginConfig config;
    config.quality = dve::rtp::RtpVolumeQuality::Low;
    return config;
}

void test_timeline() {
    const auto blast = dve::rtp::make_effect_timeline(RtpEffectKind::Explosion);
    assert(blast.beats.size() == 3U);
    // The first hit is the hardest and the rest climb.
    for (std::size_t i = 1U; i < blast.beats.size(); ++i) {
        assert(blast.beats[i].time > blast.beats[i - 1U].time && blast.beats[i].power < blast.beats[i - 1U].power);
        assert(blast.beats[i].offset.y > blast.beats[i - 1U].offset.y);
    }
    // Stepping through time fires every beat exactly once, whatever the step.
    for (const float step : {1.0F / 240.0F, 1.0F / 60.0F, 0.1F, 1.0F}) {
        std::size_t fired = 0U;
        for (float t = 0.0F; t < 2.0F; t += step) fired += blast.beats_between(t, t + step).size();
        assert(fired == 3U);
    }
    assert(blast.feed(0.0F) == 0.0F && blast.feed(1.0F) > 0.5F && blast.feed(4.0F) == 0.0F);
    assert(blast.visibility(1.0F) == 1.0F && blast.visibility(7.0F) == 0.0F && blast.finished(7.2F));
    const auto fire = dve::rtp::make_effect_timeline(RtpEffectKind::Steady);
    assert(fire.steady() && !fire.finished(1.0e6F) && fire.feed(100.0F) == 1.0F && fire.beats.empty());
    assert(dve::rtp::effect_kind_for_preset("100_GPUP_Planet_Explosion") == RtpEffectKind::Explosion);
    assert(dve::rtp::effect_kind_for_preset("102_GPUP_Snow_Shockwave") == RtpEffectKind::Shockwave);
    assert(dve::rtp::effect_kind_for_preset("110_Campfire") == RtpEffectKind::Steady);
}

// The picture comes from dve::step_grid_fluid, burns within physical limits, and repeats exactly.
void test_solver_backed_volume() {
    dve::rtp::RtpPlugin a(quick()), b([] { auto c = quick(); c.workerSlabs = 3U; return c; }());
    for (auto* plugin : {&a, &b}) {
        assert(plugin->loadPreset("assets/rtp_presets/110_Campfire.rtpp"));
        plugin->setWorldCenter(2.0F, 1.0F, -3.0F);
        for (int i = 0; i < 20; ++i) plugin->tick(1.0F / 60.0F);
    }
    const auto& view = a.volumeView();
    assert(a.fluidTelemetry().substeps > 0U && a.fluidTelemetry().combustionCells > 0U);
    assert(a.fluidTelemetry().nonFiniteCorrections == 0U);
    assert(view.maxTempK > 1100.0F && view.maxTempK <= 2100.5F);
    assert(view.worldMin[1] == 1.0F);
    assert(view.density == b.volumeView().density && view.tempK == b.volumeView().tempK);
    // Its light sits inside the volume and is the colour of fire.
    assert(!view.lights.empty() && view.lights.size() <= dve::rtp::kMaximumFlameLights);
    for (const auto& light : view.lights) {
        for (std::size_t i = 0U; i < 3U; ++i) assert(light.position[i] > view.worldMin[i] && light.position[i] < view.worldMax[i]);
        assert(light.intensity[0] > light.intensity[1] && light.intensity[1] > light.intensity[2] && light.radius > 0.0F);
    }

    // A one-shot ends; without looping it stays ended.
    auto once = quick();
    once.loop = false;
    dve::rtp::RtpPlugin splash(once);
    assert(splash.loadPreset("assets/rtp_presets/103_GPUP_Alien_Blood.rtpp"));
    assert(splash.effectKind() == RtpEffectKind::Splash);
    for (int i = 0; i < 6; ++i) splash.tick(1.0F / 60.0F);
    assert(splash.volumeView().maxSmoke > 0.05F);
    for (int i = 0; i < 40; ++i) splash.tick(1.0F / 15.0F);
    assert(splash.volumeView().maxSmoke == 0.0F && splash.volumeView().lights.empty());
    splash.triggerImpact({0.0F, 0.6F, 0.0F}, 0.3F);
    splash.restart();
    splash.tick(1.0F / 60.0F);
    assert(splash.volumeView().maxSmoke > 0.05F);
}

void test_solids_and_shadow() {
    // A slab over the plume, first whole and then with a hole blown in it.
    const auto smoke_above = [](bool hole) {
        dve::rtp::RtpPlugin plugin(quick());
        assert(plugin.loadPreset("assets/rtp_presets/120_Billowy_Smoke.rtpp"));
        plugin.setWorldCenter(0.0F, 0.0F, 0.0F);
        plugin.setSolids([&](Float3 p) {
            return p.y > 0.7F && p.y < 0.9F && !(hole && std::abs(p.x) < 0.35F && std::abs(p.z) < 0.35F);
        });
        for (int i = 0; i < 90; ++i) plugin.tick(1.0F / 30.0F);
        const auto& v = plugin.volumeView();
        float above = 0.0F;
        const auto first = static_cast<std::size_t>(1.05F / plugin.cellSize());
        for (std::size_t z = 0U; z < v.gridZ; ++z)
            for (std::size_t y = first; y < v.gridY; ++y)
                for (std::size_t x = 6U; x + 6U < v.gridX; ++x)
                    if (z >= 6U && z + 6U < v.gridZ) above += v.density[(z * v.gridY + y) * v.gridX + x];
        return above;
    };
    const float sealed = smoke_above(false), open = smoke_above(true);
    std::cout << "smoke above the slab: whole " << sealed << ", holed " << open << '\n';
    assert(open > 10.0F && open > 5.0F * sealed);

    // Smoke shades itself: with the sun overhead the base of the plume is darker than its top.
    dve::rtp::RtpPlugin plugin(quick());
    assert(plugin.loadPreset("assets/rtp_presets/120_Billowy_Smoke.rtpp"));
    plugin.setSunDirection({0.0F, 1.0F, 0.0F});
    dve::rtp::RtpCollider ball;
    ball.center = {0.0F, 1.2F, 0.0F};
    ball.radius = 0.25F;
    plugin.setColliders({ball});
    for (int i = 0; i < 30; ++i) plugin.tick(1.0F / 30.0F);
    const auto& v = plugin.volumeView();
    const auto at = [&](const std::vector<float>& field, std::size_t y) {
        return field[(v.gridZ / 2U * v.gridY + y) * v.gridX + v.gridX / 2U];
    };
    assert(at(v.sunLight, 1U) < 0.2F && at(v.sunLight, v.gridY - 1U) > 0.5F);
    assert(at(v.density, static_cast<std::size_t>(1.2F / plugin.cellSize())) == 0.0F);   // inside the ball
    // Warm air carries it, but smoke is not fire.
    assert(!v.combustionEnabled && v.maxTempK < 400.0F && v.lights.empty() && total(v.flame) == 0.0F);
}

void test_background_step() {
    auto config = quick();
    config.asynchronous = true;
    dve::rtp::RtpPlugin plugin(config);
    assert(plugin.loadPreset("assets/rtp_presets/110_Campfire.rtpp"));
    const auto before = plugin.volumeView().revision;
    plugin.tick(1.0F / 60.0F);
    plugin.finishPendingStep();
    assert(plugin.volumeView().revision > before && plugin.volumeView().maxTempK > 900.0F);
    plugin.tick(1.0F / 60.0F);   // destroyed with a step in flight
}

} // namespace

int main() {
    dve::rtp::RtpPluginConfig cfg{};
    cfg.preferIntelB570Xpu = true;
    cfg.vramBudgetMb = 12288U;
    dve::rtp::RtpPlugin plugin(cfg);

    // 1. Verify UX-1 Intel Arc B570 12 GB XPU capability resolution
    dve::render::LightingOptions req{};
    req.directMode = dve::render::DirectMode::RayTraced;
    req.indirectMode = dve::render::IndirectMode::DynamicGI;
    req.skySampler = dve::render::SkySampler::Cubemap;
    req.specularMode = dve::render::SpecularMode::RayTraced;
    req.lightSelector = dve::render::LightSelector::ImportanceSampled;
    req.denoiser = dve::render::Denoiser::SpatioTemporal;
    req.ao = dve::render::AO::RTAO;
    req.destructionPolicy = dve::render::DestructionPolicy::IncrementalUpdate;

    const auto b570 = plugin.resolveUx1(req);
    assert(b570.valid);
    assert(b570.options.directMode == dve::render::DirectMode::RayTraced);
    assert(b570.options.indirectMode == dve::render::IndirectMode::DynamicGI);
    assert(b570.options.ao == dve::render::AO::RTAO);

    // 2. Load bundled Planet Explosion preset and verify DVE GridFluidSettings mapping
    const std::filesystem::path presetPath = "assets/rtp_presets/100_GPUP_Planet_Explosion.rtpp";
    const bool loaded = plugin.loadPreset(presetPath);
    assert(loaded);

    assert(plugin.volumeView().valid());
    const auto fluidCfg = plugin.mapToDveGridFluidSettings();
    assert(fluidCfg.dimensions.x == 192U);
    assert(fluidCfg.dimensions.y == 192U);
    assert(fluidCfg.dimensions.z == 160U);

    // 3. Synchronized tick across UX-1, LI-1 LightRegistry/AliasTable, WF-1 Haar env, & RegionDirty -> Fracture/PBR
    dve::render::LightRegistry registry;
    dve::render::AliasTable aliasTable;
    dve::RegionDirtyDispatchStats dirtyStats{};
    dirtyStats.offered = 64U;
    dirtyStats.forwarded = 18U;
    dirtyStats.gpuTickets = 14U;

    const auto rep = plugin.runSynchronizedTick(req, registry, aliasTable, dirtyStats, 2980.0F);
    assert(rep.ok);
    assert(rep.activeSparseBricks > 0U);
    assert(rep.li1LightsRegistered >= 16U);
    assert(rep.li1AliasTableSize == rep.li1LightsRegistered);

    const auto [idx, pmf] = aliasTable.sample(0.42F);
    assert(idx < rep.li1AliasTableSize);
    assert(std::isfinite(pmf) && pmf > 0.0F);
    assert(std::isfinite(rep.wf1SampledLuminance) && rep.wf1SampledLuminance > 0.0);
    assert(std::isfinite(rep.wf1SampledPdfOmega) && rep.wf1SampledPdfOmega > 0.0);
    assert(rep.fractureShards == 20U);
    assert(rep.pbrNanCount == 0U);

    test_timeline();
    test_solver_backed_volume();
    test_solids_and_shadow();
    test_background_step();

    std::cout << "dve_rtp_plugin_tests PASS"
              << " | preset=" << rep.presetName
              << " | b570_rt=1"
              << " | bricks=" << rep.activeSparseBricks
              << " | li1_lights=" << rep.li1LightsRegistered
              << " | wf1_lum=" << rep.wf1SampledLuminance
              << " | shards=" << rep.fractureShards
              << " | nans=" << rep.pbrNanCount << '\n';
    return 0;
}
