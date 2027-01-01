#pragma once
// Vulkan/RHI GPU compute executor for parallel XPBD fracture cloth simulation
// (shaders/xpbd_cloth_step_cs.hlsl).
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

struct XpbdClothGpuParams {
    float dt{1.0F / 60.0F};
    std::uint32_t solverIterations{8U};
    Float3 gravityAndWind{0.0F, -9.81F, 1.2F};
    float damping{0.02F};
    float restLength{0.1F};
    float compliance{1.0e-5F};
    float tearStretchRatio{1.65F};
    float floorY{0.0F};
};

class XpbdClothGpuExecutor {
public:
    explicit XpbdClothGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~XpbdClothGpuExecutor();
    XpbdClothGpuExecutor(const XpbdClothGpuExecutor&) = delete;
    XpbdClothGpuExecutor& operator=(const XpbdClothGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t width, std::uint32_t height,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool upload_state(std::span<const std::array<float, 4>> posInvMass,
                                    std::span<const std::array<float, 4>> velocity,
                                    std::string* error = nullptr);

    [[nodiscard]] bool step(const XpbdClothGpuParams& params,
                            std::vector<std::array<float, 4>>* outPosInvMass = nullptr,
                            std::vector<std::array<float, 4>>* outVelocityStrain = nullptr,
                            std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t width_{}, height_{};
    int curPos_{0};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_[3]{};
    rhi::BufferHandle pos_[2]{};
    rhi::BufferHandle prevPos_;
    rhi::BufferHandle velocity_;
    rhi::BindGroupHandle groups_[3][2]{}; // [passKind][curPos]
};

} // namespace dve::render
