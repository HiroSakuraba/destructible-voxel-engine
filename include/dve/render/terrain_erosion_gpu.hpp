#pragma once
// Vulkan/RHI GPU compute executor for parallel hydraulic & thermal terrain erosion
// (shaders/terrain_erosion_cs.hlsl).
// Executor + tests only for now: no engine/player consumer is wired to this yet.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"

namespace dve::render {

struct TerrainErosionGpuParams {
    float dt{0.05F};
    float rainRate{0.015F};
    float evaporation{0.04F};
    float erosionRate{0.35F};
    float depositionRate{0.25F};
    float capacityFactor{4.0F};
    float talusAngle{0.65F};
    float thermalRate{0.20F};
    float cellSize{1.0F};
};

class TerrainErosionGpuExecutor {
public:
    explicit TerrainErosionGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~TerrainErosionGpuExecutor();
    TerrainErosionGpuExecutor(const TerrainErosionGpuExecutor&) = delete;
    TerrainErosionGpuExecutor& operator=(const TerrainErosionGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t width, std::uint32_t height,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    // Runs `steps` ping-pong erosion iterations directly on the GPU without intermediate readbacks.
    [[nodiscard]] bool execute(std::span<const std::array<float, 4>> initialCells,
                               std::uint32_t steps,
                               const TerrainErosionGpuParams& params,
                               std::vector<std::array<float, 4>>* outCells,
                               std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t width_{}, height_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_;
    rhi::BufferHandle ping_[2]{};
    rhi::BindGroupHandle groups_[2]{};
};

} // namespace dve::render
