#pragma once
// Vulkan/RHI GPU compute executor for parallel XPBD strand hair simulation
// (shaders/hair_strand_step_cs.hlsl).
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

struct HairStrandGpuParams {
    float dt{1.0F / 120.0F};
    std::uint32_t solverIterations{5U};
    float stretchCompliance{2.0e-8F};
    float bendCompliance{2.0e-5F};
    float linearDamping{2.5F};
    Float3 gravity{0.0F, -9.81F, 0.0F};
    float windDrag{1.5F};
    Float3 windVelocity{0.0F, 0.0F, 0.0F};
    float pointRadius{0.003F};
    Float3 planeNormal{0.0F, 1.0F, 0.0F};
    float planeOffset{0.0F};
    bool planeEnabled{false};
    float collisionFriction{0.15F};
    float maxSpeed{35.0F};
};

class HairStrandGpuExecutor {
public:
    explicit HairStrandGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~HairStrandGpuExecutor();
    HairStrandGpuExecutor(const HairStrandGpuExecutor&) = delete;
    HairStrandGpuExecutor& operator=(const HairStrandGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t strandCount,
                                  std::uint32_t pointsPerStrand,
                                  std::uint32_t maxSphereColliders,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool upload_strands(std::span<const std::array<float, 4>> posInvMass,
                                      std::span<const std::array<float, 4>> velRestLen,
                                      std::string* error = nullptr);

    [[nodiscard]] bool step(const HairStrandGpuParams& params,
                            std::span<const std::array<float, 4>> sphereColliders,
                            std::uint32_t substeps = 1U,
                            std::vector<std::array<float, 4>>* outPosInvMass = nullptr,
                            std::vector<std::array<float, 4>>* outVelRestLen = nullptr,
                            std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t strandCount_{}, pointsPerStrand_{}, maxSpheres_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_;
    rhi::BufferHandle posInvMass_;
    rhi::BufferHandle velRestLen_;
    rhi::BufferHandle spheres_;
    rhi::BindGroupHandle group_;
};

} // namespace dve::render
