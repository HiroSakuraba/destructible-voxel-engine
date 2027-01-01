#pragma once
// Vulkan/RHI GPU compute executor for open-uniform quadratic B-spline cloth tessellation
// (shaders/bspline_cloth_eval_cs.hlsl).
// Executor + tests only for now: no engine/player consumer is wired to this yet.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"

namespace dve::render {

class BSplineClothGpuExecutor {
public:
    explicit BSplineClothGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~BSplineClothGpuExecutor();
    BSplineClothGpuExecutor(const BSplineClothGpuExecutor&) = delete;
    BSplineClothGpuExecutor& operator=(const BSplineClothGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t ctrlCols, std::uint32_t ctrlRows,
                                  std::uint32_t outCols, std::uint32_t outRows,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool evaluate(std::span<const std::array<float, 4>> controlPoints,
                                std::vector<std::array<float, 4>>* outPositions,
                                std::vector<std::array<float, 4>>* outNormals,
                                std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t ctrlCols_{}, ctrlRows_{}, outCols_{}, outRows_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_;
    rhi::BufferHandle ctrlBuffer_;
    rhi::BufferHandle outPos_;
    rhi::BufferHandle outNormal_;
    rhi::BindGroupHandle group_;
};

} // namespace dve::render
