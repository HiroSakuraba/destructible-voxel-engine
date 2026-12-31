#pragma once

// Live Vulkan/RHI compute executor for shaders/openpbr_restir_shade_cs.hlsl.
// Runs OpenPBR BSDF evaluation, zero-copy ping-pong ReSTIR reservoir temporal reuse,
// world-space spatial-hash radiance cache key generation, adaptive SPP, and optional
// surface-stable fractal dithering on the GPU, producing OIDN3-ready linear HDR buffers.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"
#include "dve/types.hpp"

namespace dve::render {

struct alignas(16) OpenPbrShadeInputGpu {
    float worldPosRoughness[4]{};   // xyz=worldPos, w=roughness
    float normalMetalness[4]{};     // xyz=normal, w=metalness
    float tangentCoat[4]{};         // xyz=tangent, w=coatWeight
    float viewFuzz[4]{};            // xyz=viewDir, w=fuzzWeight
    float baseColorThinFilm[4]{};   // rgb=baseColor, w=thinFilmWeight
    float uvFootprint[4]{};         // xy=uv, z=footprint, w=reserved
};
static_assert(sizeof(OpenPbrShadeInputGpu) == 96U);

struct alignas(16) ReSTIRReservoirGpu {
    float samplePosition[3]{};
    float sampleSourcePdf{};
    float sampleNormal[3]{};
    std::uint32_t samplePrimitiveId{};
    float sampleRadiance[3]{};
    float pad0{};
    float weightSum{};
    float targetPdf{};
    float W{};
    std::uint32_t M{};
};
static_assert(sizeof(ReSTIRReservoirGpu) == 64U);

struct OpenPbrRestirGpuParams {
    Float3 cameraPosition{0.0F, 1.5F, 4.0F};
    float radianceCacheCellSize{0.25F};
    Float3 sunDirection{0.4F, 0.85F, 0.34F};
    float sunIntensity{3.0F};
    bool enableFractalDither{false};
    std::uint32_t minSpp{1U};
    std::uint32_t maxSpp{4U};
};

struct OpenPbrRestirGpuReadback {
    std::vector<std::array<float, 4>> radianceAndDither{};
    std::vector<ReSTIRReservoirGpu> reservoirs{};
    std::vector<std::array<std::uint32_t, 2>> radianceHashKeys{};
};

class OpenPbrRestirGpuExecutor {
public:
    explicit OpenPbrRestirGpuExecutor(rhi::IDevice& device);
    ~OpenPbrRestirGpuExecutor();
    OpenPbrRestirGpuExecutor(const OpenPbrRestirGpuExecutor&) = delete;
    OpenPbrRestirGpuExecutor& operator=(const OpenPbrRestirGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t maxElements,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }
    [[nodiscard]] std::uint32_t capacity() const noexcept { return capacity_; }

    [[nodiscard]] bool seed_reservoirs(std::span<const ReSTIRReservoirGpu> initialReservoirs,
                                       std::string* error = nullptr);

    [[nodiscard]] bool execute(std::span<const OpenPbrShadeInputGpu> inputs,
                               const OpenPbrRestirGpuParams& params,
                               OpenPbrRestirGpuReadback* outReadback = nullptr,
                               std::string* error = nullptr);

    [[nodiscard]] rhi::BufferHandle radiance_buffer() const noexcept { return radianceOut_; }
    [[nodiscard]] rhi::BufferHandle active_reservoir_buffer() const noexcept {
        return reservoirs_[pingPong_ ^ 1U];
    }

private:
    rhi::IDevice& device_;
    std::uint32_t capacity_{};
    std::uint32_t pingPong_{0U};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    std::array<rhi::BindGroupHandle, 2> groups_{};
    rhi::BufferHandle constants_;
    rhi::BufferHandle surfaceInputs_;
    std::array<rhi::BufferHandle, 2> reservoirs_{};
    rhi::BufferHandle radianceOut_;
    rhi::BufferHandle hashKeysOut_;
};

}  // namespace dve::render
