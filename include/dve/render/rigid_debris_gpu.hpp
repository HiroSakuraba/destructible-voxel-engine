#pragma once
// Vulkan/RHI GPU compute executor for parallel 3D rigid-body & voxel debris simulation
// (shaders/rigid_debris_step_cs.hlsl).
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

struct alignas(16) RigidDebrisBodyGpu {
    std::array<float, 4> posRadius{};     // xyz = position, w = collision radius
    std::array<float, 4> orientation{0.0F, 0.0F, 0.0F, 1.0F}; // xyzw unit quaternion
    std::array<float, 4> linVelInvMass{}; // xyz = linear velocity, w = invMass (0 = static)
    std::array<float, 4> angVelPad{};     // xyz = angular velocity, w = reserved
    std::array<float, 4> material{0.35F, 0.55F, 2.5F, 1.0F};  // restitution, friction, invInertia, active
};

struct RigidDebrisGpuParams {
    Float3 gravity{0.0F, -9.81F, 0.0F};
    float dt{1.0F / 120.0F};
    Float3 groundNormal{0.0F, 1.0F, 0.0F};
    float groundOffset{0.0F};
    float linearDamping{0.02F};
    float angularDamping{0.04F};
    float baumgarte{0.8F};
    bool enablePairwiseCollisions{true};
};

class RigidDebrisGpuExecutor {
public:
    explicit RigidDebrisGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~RigidDebrisGpuExecutor();
    RigidDebrisGpuExecutor(const RigidDebrisGpuExecutor&) = delete;
    RigidDebrisGpuExecutor& operator=(const RigidDebrisGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t maxBodies,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool upload_bodies(std::span<const RigidDebrisBodyGpu> bodies,
                                     std::string* error = nullptr);

    [[nodiscard]] bool step(const RigidDebrisGpuParams& params,
                            std::uint32_t substeps = 1U,
                            std::vector<RigidDebrisBodyGpu>* outBodies = nullptr,
                            std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t maxBodies_{}, activeBodies_{};
    int curBuf_{0};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_;
    rhi::BufferHandle bodies_[2]{};
    rhi::BindGroupHandle groups_[2]{};
};

} // namespace dve::render
