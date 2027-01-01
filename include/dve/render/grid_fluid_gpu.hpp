#pragma once
// Vulkan/RHI GPU compute executor for 3D Navier-Stokes smoke/fire grid fluid simulation
// (shaders/grid_fluid_step_cs.hlsl).
// Executor + tests only for now: no engine/player consumer is wired to this yet.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"
#include "dve/types.hpp"

namespace dve::render {

struct GridFluidGpuParams {
    float cellSize{0.1F};
    float dt{1.0F / 60.0F};
    float ambientTemperature{293.15F};
    float buoyancy{0.08F};
    float smokeWeight{0.02F};
    float vorticity{0.35F};
    float densityDissipation{0.08F};
    float temperatureDissipation{0.15F};
    float ignitionTemperature{450.0F};
    float burnRate{1.5F};
    float heatRelease{350.0F};
    float fuelDissipation{0.1F};
    Float3 sourceCell{8.0F, 2.0F, 8.0F};
    float sourceRadiusCells{2.5F};
    float sourceDensity{3.0F};
    float sourceTempDelta{280.0F};
    float sourceFuel{1.5F};
    float sourceUpwardVel{2.5F};
    std::uint32_t pressureIterations{16U};
};

class GridFluidGpuExecutor {
public:
    explicit GridFluidGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~GridFluidGpuExecutor();
    GridFluidGpuExecutor(const GridFluidGpuExecutor&) = delete;
    GridFluidGpuExecutor& operator=(const GridFluidGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t nx, std::uint32_t ny, std::uint32_t nz,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool upload_state(std::span<const std::array<float, 4>> velocity,
                                    std::span<const std::array<float, 4>> scalars,
                                    std::string* error = nullptr);

    [[nodiscard]] bool step(const GridFluidGpuParams& params,
                            std::uint32_t substeps = 1U,
                            std::vector<std::array<float, 4>>* outVelocity = nullptr,
                            std::vector<std::array<float, 4>>* outScalars = nullptr,
                            std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t nx_{}, ny_{}, nz_{};
    int curVel_{0}, curScalar_{0}, curPress_{0};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_[5]{};
    rhi::BufferHandle vel_[2]{};
    rhi::BufferHandle scalars_[2]{};
    rhi::BufferHandle pressure_[2]{};
    rhi::BindGroupHandle groups_[5][2][2][2]{}; // [pass][velIn][scalarIn][pressIn]
};

} // namespace dve::render
