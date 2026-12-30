#pragma once

// Concrete RHI compute executor for dve::VfxGpuFramePlan (vfx_particle_graph.hpp).
// Runs ResetCounters, Spawn, Update, BuildEvents, Compact, Sort, and BuildIndirectDraw
// through shaders/vfx_particle_step_cs.hlsl with zero extra runtime dependencies.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"
#include "dve/types.hpp"
#include "dve/vfx_particle_graph.hpp"

namespace dve::render {

struct VfxGpuStepParams {
    std::uint32_t spawnCount{};
    float deltaSeconds{1.0F / 60.0F};
    Float3 origin{};
    float spawnRadius{0.25F};
    Float3 initialVelocity{0.0F, 2.0F, 0.0F};
    float speedSpread{0.5F};
    Float3 gravity{0.0F, -9.81F, 0.0F};
    float drag{0.0F};
    Float3 cameraPosition{0.0F, 0.0F, 5.0F};
    float lifetimeSeconds{1.5F};
    std::uint32_t frameSeed{1U};
    float particleSize{0.15F};
    std::uint32_t sortCount{128U};
};

struct VfxGpuTelemetry {
    std::uint32_t aliveCount{};
    std::uint32_t spawnedCount{};
    std::uint32_t eventCount{};
    std::uint32_t compactedCount{};
    std::uint32_t indirectVertexCount{};
    std::uint32_t indirectInstanceCount{};
};

class VfxGpuExecutor {
public:
    explicit VfxGpuExecutor(rhi::IDevice& device);
    ~VfxGpuExecutor();
    VfxGpuExecutor(const VfxGpuExecutor&) = delete;
    VfxGpuExecutor& operator=(const VfxGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(const VfxGpuFramePlan& plan,
                                  std::span<const std::byte> shaderSpirv,
                                  std::uint32_t eventCapacity = 1024U,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool step(const VfxGpuStepParams& params,
                            VfxGpuTelemetry* outTelemetry = nullptr,
                            std::string* error = nullptr);

    [[nodiscard]] rhi::BufferHandle particle_buffer() const noexcept { return particles_; }
    [[nodiscard]] rhi::BufferHandle alive_index_buffer() const noexcept { return aliveIndices_; }
    [[nodiscard]] rhi::BufferHandle indirect_args_buffer() const noexcept { return indirectArgs_; }

private:
    rhi::IDevice& device_;
    VfxGpuFramePlan plan_;
    std::uint32_t eventCapacity_{1024U};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    std::vector<rhi::BindGroupHandle> passGroups_;
    std::size_t constantStride_{256U};
    std::vector<std::byte> constantStaging_;
    rhi::BufferHandle constants_;
    rhi::BufferHandle particles_;
    rhi::BufferHandle counters_;
    rhi::BufferHandle aliveIndices_;
    rhi::BufferHandle events_;
    rhi::BufferHandle indirectArgs_;
};

} // namespace dve::render
