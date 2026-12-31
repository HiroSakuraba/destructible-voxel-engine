#pragma once

// Live Vulkan/RHI compute executor for shaders/water_whitewater_fx_cs.hlsl.
// Evaluates flow-stretched whitewater foam/bubbles + intertidal wet rock (Mode 0),
// snow micro-crystal sparkle glints coupled to DeformableGround tracks (Mode 1),
// and stylized pond caustics/ripples (Mode 2) on the GPU.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/deformable_ground.hpp"
#include "dve/rhi/device.hpp"
#include "dve/types.hpp"

namespace dve::render {

enum class WaterWhitewaterGpuMode : std::uint32_t {
    WhitewaterAndWetRock = 0U,
    SnowSparkleGlints = 1U,
    PondCausticsAndRipples = 2U,
};

struct alignas(16) WaterFxSampleGpu {
    float worldPosDepth[4]{};     // xyz=worldPos, w=waterDepth or snow trackDepth01
    float flowFoamBubble[4]{};    // xy=flowDir, z=foamCoverage, w=bubbleDensity
    float baseColorWetness[4]{};  // rgb=baseColor, w=wetness
};
static_assert(sizeof(WaterFxSampleGpu) == 48U);

struct WaterWhitewaterGpuParams {
    Float3 sunIrradiance{1.0F, 0.96F, 0.90F};
    float timeSeconds{0.0F};
    Float3 viewDirection{0.0F, 0.7071F, 0.7071F};
    float flowSpeed{2.0F};
    Float3 lightDirection{0.0F, 0.7071F, -0.7071F};
    float snowCrystalDensity{48.0F};
    WaterWhitewaterGpuMode mode{WaterWhitewaterGpuMode::WhitewaterAndWetRock};
    std::uint32_t seed{1337U};
    float rippleFreq{2.5F};
};

// Packs DeformableGround footprint/rut deformation directly into GPU snow-sparkle samples.
[[nodiscard]] std::vector<WaterFxSampleGpu> pack_deformable_ground_snow_samples(
    const DeformableGround& ground,
    std::uint32_t stride = 1U);

class WaterWhitewaterGpuExecutor {
public:
    explicit WaterWhitewaterGpuExecutor(rhi::IDevice& device);
    ~WaterWhitewaterGpuExecutor();
    WaterWhitewaterGpuExecutor(const WaterWhitewaterGpuExecutor&) = delete;
    WaterWhitewaterGpuExecutor& operator=(const WaterWhitewaterGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t maxSamples,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool execute(std::span<const WaterFxSampleGpu> samples,
                               const WaterWhitewaterGpuParams& params,
                               std::vector<std::array<float, 4>>* outShaded = nullptr,
                               std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t capacity_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BindGroupHandle group_;
    rhi::BufferHandle constants_;
    rhi::BufferHandle samplesIn_;
    rhi::BufferHandle shadedOut_;
};

}  // namespace dve::render
