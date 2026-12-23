// Release presets define NDEBUG; keep the assertions below active in every build type.
#undef NDEBUG

#include "dve/rtp_plugin.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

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
