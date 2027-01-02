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
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dve/grid_fluid.hpp"
#include "dve/region_dirty_dispatch.hpp"
#include "dve/render/lighting_options.hpp"
#include "dve/render/regional_light_importance.hpp"
#include "dve/render/wavelet_env_sampler.hpp"
#include "dve/rtp_effect_timeline.hpp"
#include "dve/rtp_volume_view.hpp"

#include "dve/rtp/rtp_destruction_pbr.hpp"
#include "dve/rtp/rtp_dve_bridge.hpp"
#include "dve/rtp/rtp_preset_loader.hpp"
#include "dve/rtp/rtp_sparse_allocator.hpp"
#include "dve/rtp/rtp_streaming_compression.hpp"

namespace dve::rtp {

enum class RtpVolumeQuality : std::uint8_t { Low, Medium, High };

// Analytic obstacle for the smoke, in world metres. A capsule runs from center to end.
struct RtpCollider {
    enum class Shape : std::uint8_t { Sphere, Box, Capsule };
    Shape  shape{Shape::Sphere};
    Float3 center{};
    Float3 end{};
    Float3 halfExtents{0.5F, 0.5F, 0.5F};
    float  radius{0.5F};
    [[nodiscard]] bool contains(Float3 point) const noexcept;
};

struct RtpPluginConfig {
    RtpVolumeQuality quality{RtpVolumeQuality::Medium};
    // Steps the fluid on a worker thread; tick() then shows the newest finished step instead of
    // waiting for one. Off keeps every frame reproducible.
    bool          asynchronous{false};
    bool          loop{true};              // one-shot effects start over when they end
    std::uint32_t workerSlabs{0U};         // z slabs stepped in parallel, 0 = hardware threads
    bool          preferIntelB570Xpu{true};
    std::uint32_t vramBudgetMb{12288U}; // Intel Arc B580 12 GB / B570 10 GB XPU
    float         blastRadiusMeters{2.2F};
    std::size_t   wf1FaceResolution{32U};
    std::size_t   wf1RetainedHaarCoeffs{256U};
    // Optional compute backend. The caller owns its lifetime through the last pending step.
    std::function<GridFluidTelemetry(GridFluidState&,float)> gridStep;
    float         sootOpacity{1.F}; // extinction multiplier for both incident light and the camera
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
    ~RtpPlugin();
    RtpPlugin(const RtpPlugin&) = delete;
    RtpPlugin& operator=(const RtpPlugin&) = delete;

    // 1. Resolve UX-1 lighting profile against Intel Arc Xe2 XPU (or GTX 1080 fallback)
    [[nodiscard]] dve::render::ResolvedLightingOptions resolveUx1(
        const dve::render::LightingOptions& requested) const;

    // 2. Load a binary or JSON .rtpp preset and initialize the 3D sparse/preview volume
    [[nodiscard]] bool loadPreset(const std::filesystem::path& presetPath);

    [[nodiscard]] dve::GridFluidSettings mapToDveGridFluidSettings() const;

    // 3. Place the emitter: the volume stands on (cx, cy, cz) and is 2 x halfExtentMeters wide.
    //    halfExtentMeters 0 picks the effect's own size. Moving the volume restarts the effect.
    void setWorldCenter(float cx, float cy, float cz, float halfExtentMeters = 0.0F);

    // Solid geometry the smoke flows around, as a test for a world position. It is sampled over
    // the whole volume on the next tick, so call this again only when the scene changed.
    using SolidTest = std::function<bool(Float3)>;
    void setSolids(const SolidTest& solid);
    void setColliders(std::vector<RtpCollider> colliders);
    // Direction towards the sun, for the smoke's self-shadowing.
    void setSunDirection(Float3 towardsSun) noexcept { sunDirection_ = towardsSun; }
    // Sets off an impact at a world position, or the preset's own beats with restart().
    void triggerImpact(Float3 worldPosition, float radiusMeters);
    void restart();

    [[nodiscard]] float cellSize() const noexcept;
    [[nodiscard]] RtpEffectKind effectKind() const noexcept;
    [[nodiscard]] const dve::GridFluidTelemetry& fluidTelemetry() const noexcept { return telemetry_; }
    // Blocks until a step running in the background has landed in volumeView().
    void finishPendingStep();

    // 4. Advance the fluid by dtSeconds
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
    void describeResident(ResidentInputs&) const;
    [[nodiscard]] bool hasPreset() const noexcept { return hasPreset_; }

private:
    struct Simulation;
    void rebuildSimulation();
    void beginStep(float dtSeconds);
    void publishStep();

    RtpPluginConfig                      config_{};
    ::rtp::CompiledSimProfile            profile_{};
    ::rtp::SparseBrickPool               brickPool_{64U, 64U, 64U, 0.05F, 4096U};
    ::rtp::destruct::DestructionPbrState destructState_{};
    RtpVolumeView                        volumeView_{};
    dve::GridFluidTelemetry              telemetry_{};
    std::unique_ptr<Simulation>          simulation_;
    std::vector<RtpCollider>             colliders_{};
    std::vector<std::uint8_t>            sceneSolids_{};
    bool                                 maskDirty_{false};
    std::vector<std::pair<Float3, float>> pendingImpacts_{};
    Float3                               center_{0.0F, 0.0F, 0.0F};
    float                                halfExtent_{0.0F};
    Float3                               sunDirection_{0.45F, 0.80F, 0.35F};
    float                                backlogSeconds_{0.0F};
    bool                                 hasPreset_{false};
};

} // namespace dve::rtp
