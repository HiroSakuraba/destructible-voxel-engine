#pragma once

// Clean-room MIT real-time path tracer with:
//   - Multi-bounce OpenPBR BSDF + NEE + MIS path tracing
//   - ReSTIR DI (direct illumination temporal + spatial reservoir resampling)
//   - ReSTIR GI (indirect bounce spatio-temporal reservoir reuse with shift Jacobian)
//   - World-space distance-adaptive spatial-hash radiance cache for remembered secondary light
//   - Adaptive per-pixel SPP allocation & linear HDR OIDN3 guide buffers (beauty, albedo, normal)

#include "dve/openpbr_surface.hpp"
#include "dve/types.hpp"

#include <cstdint>
#include <vector>

namespace dve {

struct PtAreaLight {
    Float3 center{};
    Float3 tangentU{0.25F, 0.0F, 0.0F};
    Float3 tangentV{0.0F, 0.0F, 0.25F};
    Float3 normal{0.0F, -1.0F, 0.0F};
    Float3 emission{10.0F, 10.0F, 10.0F};
    float area{0.25F};
};

struct PtSphere {
    Float3 center{};
    float radius{0.5F};
    OpenPbrSurfaceParams material{};
};

struct PtTriangle {
    Float3 v0{};
    Float3 v1{};
    Float3 v2{};
    Float3 normal{0.0F, 1.0F, 0.0F};
    OpenPbrSurfaceParams material{};
};

struct PtCamera {
    Float3 position{0.0F, 1.0F, 3.0F};
    Float3 lookAt{0.0F, 1.0F, 0.0F};
    Float3 up{0.0F, 1.0F, 0.0F};
    float verticalFovRadians{0.78539816F};  // 45 deg
};

struct PtScene {
    std::vector<PtSphere> spheres{};
    std::vector<PtTriangle> triangles{};
    std::vector<PtAreaLight> lights{};
    Float3 skyZenith{0.02F, 0.03F, 0.05F};
    Float3 skyHorizon{0.05F, 0.06F, 0.08F};
};

struct ReSTIRSample {
    Float3 position{};
    Float3 normal{0.0F, 1.0F, 0.0F};
    Float3 radiance{};
    float sourcePdf{0.0F};
    std::uint32_t primitiveId{0U};
};

struct ReSTIRReservoir {
    ReSTIRSample sample{};
    float weightSum{0.0F};
    float targetPdf{0.0F};
    float W{0.0F};
    std::uint32_t M{0U};
};

class WorldRadianceHashCache {
public:
    explicit WorldRadianceHashCache(
        std::uint32_t tableSizePow2 = 16384U,
        float baseCellSize = 0.25F);

    void clear() noexcept;
    void decay(float retainFactor = 0.92F) noexcept;

    void accumulate(
        const Float3& worldPos,
        const Float3& worldNormal,
        const Float3& cameraPos,
        const Float3& radiance) noexcept;

    [[nodiscard]] bool lookup(
        const Float3& worldPos,
        const Float3& worldNormal,
        const Float3& cameraPos,
        std::uint32_t minSamples,
        Float3& outRadiance) const noexcept;

    [[nodiscard]] std::uint32_t populated_cells() const noexcept;

private:
    struct Cell {
        std::uint32_t checksum{0U};
        std::uint32_t sampleCount{0U};
        Float3 radianceSum{};
    };

    void compute_key(
        const Float3& worldPos,
        const Float3& worldNormal,
        const Float3& cameraPos,
        std::uint32_t& bucket,
        std::uint32_t& checksum) const noexcept;

    std::vector<Cell> table_{};
    std::uint32_t mask_{0U};
    float baseCellSize_{0.25F};
};

struct ReSTIRPathTracerConfig {
    std::uint32_t width{64U};
    std::uint32_t height{64U};
    std::uint32_t initialLightCandidates{8U};
    std::uint32_t spatialNeighbors{4U};
    float spatialRadiusPixels{12.0F};
    std::uint32_t maxTemporalM{20U};
    std::uint32_t maxBounces{3U};
    std::uint32_t minSpp{1U};
    std::uint32_t maxSpp{4U};
    bool enableReSTIRDI{true};
    bool enableReSTIRGI{true};
    bool enableRadianceCache{true};
    std::uint32_t cacheMinSamples{4U};
    float cacheBaseCellSize{0.25F};
    float maxReservoirW{25.0F};
    std::uint32_t seed{1337U};
};

struct ReSTIRFrameStats {
    std::uint32_t frameIndex{};
    std::uint32_t totalPrimaryRays{};
    std::uint32_t totalSecondaryRays{};
    std::uint32_t cacheHits{};
    std::uint32_t cacheMisses{};
    std::uint32_t populatedCacheCells{};
    float meanAdaptiveSpp{};
};

struct ReSTIRFrameOutput {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<Float3> beautyHdr{};    // Linear HDR radiance (ready for OIDN3 Vulkan)
    std::vector<Float3> guideAlbedo{};  // OIDN3 albedo guide [0, 1]
    std::vector<Float3> guideNormal{};  // OIDN3 world normal guide [-1, 1]
    std::vector<std::uint32_t> sppMap{};
    ReSTIRFrameStats stats{};
};

class ReSTIRPathTracer {
public:
    explicit ReSTIRPathTracer(ReSTIRPathTracerConfig config = {});

    void reset_history();
    [[nodiscard]] ReSTIRFrameOutput render_frame(const PtScene& scene, const PtCamera& camera);
    [[nodiscard]] const ReSTIRPathTracerConfig& config() const noexcept { return config_; }
    [[nodiscard]] ReSTIRPathTracerConfig& config() noexcept { return config_; }

private:
    struct GBufferPixel {
        bool hit{false};
        Float3 position{};
        Float3 normal{0.0F, 1.0F, 0.0F};
        Float3 tangent{1.0F, 0.0F, 0.0F};
        Float3 bitangent{0.0F, 0.0F, 1.0F};
        Float3 viewDir{0.0F, 0.0F, 1.0F};
        float depth{0.0F};
        OpenPbrSurfaceParams material{};
    };

    ReSTIRPathTracerConfig config_{};
    std::uint32_t frameIndex_{0U};
    WorldRadianceHashCache radianceCache_;
    std::vector<GBufferPixel> prevGBuffer_{};
    std::vector<ReSTIRReservoir> prevDiReservoirs_{};
    std::vector<ReSTIRReservoir> prevGiReservoirs_{};
    std::vector<float> prevLumaMean_{};
    std::vector<float> prevLumaM2_{};
};

}  // namespace dve
