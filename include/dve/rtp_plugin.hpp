#pragma once

// ============================================================================
// Destructible Voxel Engine (DVE) — RealTimeParticle (2026) Native Plugin
// Primary Hardware Target: Intel Arc B580 12 GB / B570 10 GB XPU (Xe2-HPG, Vulkan 1.4)
// Native integration with DVE's UX-1, LI-1/2/3, WF-1, GridFluid, RegionDirty,
// and real-time PlayerRenderView volumetric compositing.
// ============================================================================

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "dve/grid_fluid.hpp"
#include "dve/region_dirty_dispatch.hpp"
#include "dve/render/lighting_options.hpp"
#include "dve/render/regional_light_importance.hpp"
#include "dve/render/wavelet_env_sampler.hpp"
#include "dve/rtp_volume_view.hpp"

#include "dve/rtp/rtp_destruction_pbr.hpp"
#include "dve/rtp/rtp_dve_bridge.hpp"
#include "dve/rtp/rtp_preset_loader.hpp"
#include "dve/rtp/rtp_sparse_allocator.hpp"
#include "dve/rtp/rtp_streaming_compression.hpp"

namespace dve::rtp {

struct RtpPluginConfig {
    bool          preferIntelB570Xpu{true};
    std::uint32_t vramBudgetMb{12288U}; // Intel Arc B580 12 GB / B570 10 GB XPU
    float         blastRadiusMeters{2.2F};
    std::size_t   wf1FaceResolution{32U};
    std::size_t   wf1RetainedHaarCoeffs{256U};
};

struct RtpPluginSyncReport {
    std::string                          presetName{};
    dve::render::ResolvedLightingOptions resolvedUx1{};
    dve::GridFluidSettings               mappedFluidSettings{};
    std::uint32_t                        activeSparseBricks{0U};
    std::size_t                          li1LightsRegistered{0U};
    std::size_t                          li1AliasTableSize{0U};
    double                               wf1SampledLuminance{0.0};
    double                               wf1SampledPdfOmega{0.0};
    std::uint32_t                        dirtyRegionsHandled{0U};
    std::uint32_t                        fractureShards{0U};
    std::uint32_t                        pbrNanCount{0U};
    float                                peakTempK{294.0F};
    float                                maxSmoke{0.0F};
    bool                                 ok{false};
};

class RtpPlugin {
public:
    explicit RtpPlugin(RtpPluginConfig config = {});

    // 1. Resolve UX-1 lighting profile against Intel Arc Xe2 XPU (or GTX 1080 fallback)
    [[nodiscard]] dve::render::ResolvedLightingOptions resolveUx1(
        const dve::render::LightingOptions& requested) const;

    // 2. Load a binary or JSON .rtpp preset and initialize the 3D sparse/preview volume
    [[nodiscard]] bool loadPreset(const std::filesystem::path& presetPath);

    [[nodiscard]] dve::GridFluidSettings mapToDveGridFluidSettings() const;

    // 3. Re-center the world-space volume AABB (e.g. around the scene's camera target)
    void setWorldCenter(float cx, float cy, float cz, float halfExtentMeters = 1.4F) noexcept;

    // 4. Advance the real volumetric smoke/combustion solver by dtSeconds
    void tick(float dtSeconds,
              const dve::RegionDirtyDispatchStats& dirtyStats = {},
              dve::render::LightRegistry* registry = nullptr,
              dve::render::AliasTable* outAliasTable = nullptr);

    // 5. Inject glowing volumetric bricks into DVE's real LI-1 LightRegistry & build RegionalPdf + AliasTable
    [[nodiscard]] std::optional<dve::render::RegionalPdf> syncFireEmittersToLi1(
        dve::render::LightRegistry& registry,
        dve::render::AliasTable& outAliasTable,
        std::uint32_t regionId = 0U) const;

    // 6. Build DVE's real WF-1 HdrCubemap + HaarPositiveGuide WaveletEnvSampler coupled to fire temp
    [[nodiscard]] dve::render::WaveletEnvSampler buildWf1Environment(float peakFireTempK) const;

    // 7. React to DVE RegionDirtyDispatchStats (carved voxel regions -> fracture + charred PBR + LI-3)
    void onDirtyRegions(const dve::RegionDirtyDispatchStats& stats,
                        float peakFireTempK = 1400.0F);

    // Full end-to-end synchronization tick (uses real simulated peakTempK when overridePeakTempK <= 0)
    [[nodiscard]] RtpPluginSyncReport runSynchronizedTick(
        const dve::render::LightingOptions& requestedUx1,
        dve::render::LightRegistry& registry,
        dve::render::AliasTable& outAliasTable,
        const dve::RegionDirtyDispatchStats& dirtyStats,
        float overridePeakTempK = 0.0F);

    [[nodiscard]] const ::rtp::CompiledSimProfile& activeProfile() const noexcept { return profile_; }
    [[nodiscard]] const ::rtp::destruct::DestructionPbrState& destructionState() const noexcept { return destructState_; }
    [[nodiscard]] const RtpVolumeView& volumeView() const noexcept { return volumeView_; }
    [[nodiscard]] bool hasPreset() const noexcept { return hasPreset_; }

private:
    void stepVolumeOnce(float dtSeconds);

    RtpPluginConfig                      config_{};
    ::rtp::CompiledSimProfile            profile_{};
    ::rtp::SparseBrickPool               brickPool_{64U, 64U, 64U, 0.05F, 4096U};
    ::rtp::destruct::DestructionPbrState destructState_{};
    RtpVolumeView                        volumeView_{};
    std::vector<float>                   scratchDensity_{};
    std::vector<float>                   scratchTemp_{};
    float                                simTimeSeconds_{0.0F};
    bool                                 hasPreset_{false};
};

} // namespace dve::rtp
