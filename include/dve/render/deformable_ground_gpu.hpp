#pragma once
// Vulkan/RHI GPU compute executor for deformable ground heightfield stamping,
// weather recovery, and surface normal reconstruction (shaders/deformable_ground_cs.hlsl).
// Executor + tests only for now: no engine/player consumer is wired to this yet.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/deformable_ground.hpp"
#include "dve/rhi/device.hpp"

namespace dve::render {

struct alignas(16) GroundStampGpu {
    std::array<std::uint32_t, 4> kindPad{}; // kindPad[0]: 0 = footprint, 1 = wheel segment
    std::array<float, 4> p0{};
    std::array<float, 4> p1{};

    static GroundStampGpu make_footprint(float worldX, float worldZ, float yawRadians,
                                         float halfWidth, float halfLength, float pressure01 = 1.0F) noexcept {
        GroundStampGpu s{};
        s.kindPad[0] = 0U;
        s.p0 = {worldX, worldZ, yawRadians, halfWidth};
        s.p1 = {halfLength, pressure01, 0.0F, 0.0F};
        return s;
    }

    static GroundStampGpu make_wheel_segment(float ax, float az, float bx, float bz,
                                             float wheelWidth, float pressure01 = 1.0F) noexcept {
        GroundStampGpu s{};
        s.kindPad[0] = 1U;
        s.p0 = {ax, az, bx, bz};
        s.p1 = {wheelWidth, pressure01, 0.0F, 0.0F};
        return s;
    }
};

class DeformableGroundGpuExecutor {
public:
    explicit DeformableGroundGpuExecutor(rhi::IDevice& device) noexcept : device_(device) {}
    ~DeformableGroundGpuExecutor();
    DeformableGroundGpuExecutor(const DeformableGroundGpuExecutor&) = delete;
    DeformableGroundGpuExecutor& operator=(const DeformableGroundGpuExecutor&) = delete;

    [[nodiscard]] bool initialize(std::uint32_t columns, std::uint32_t rows,
                                  float sizeX, float sizeZ,
                                  float centerX, float centerZ,
                                  GroundMaterial material,
                                  std::uint32_t maxStampsPerDispatch,
                                  std::span<const std::byte> shaderSpirv,
                                  std::string* error = nullptr);
    void shutdown() noexcept;
    [[nodiscard]] bool ready() const noexcept { return static_cast<bool>(pipeline_); }

    [[nodiscard]] bool reset_flat(float baseHeight = 0.0F, std::string* error = nullptr);

    [[nodiscard]] bool dispatch_stamps(std::span<const GroundStampGpu> stamps,
                                       float recoveryDtSeconds = 0.0F,
                                       float infillRate = 0.0F,
                                       std::vector<std::array<float, 4>>* outStateA = nullptr,
                                       std::vector<std::array<float, 4>>* outNormalsImprint = nullptr,
                                       std::string* error = nullptr);

private:
    rhi::IDevice& device_;
    std::uint32_t cols_{}, rows_{}, maxStamps_{};
    float x0_{}, z0_{}, dx_{}, dz_{};
    GroundMaterialProfile profile_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle constants_[2]{};
    rhi::BufferHandle stateA_;
    rhi::BufferHandle stateB_;
    rhi::BufferHandle stamps_;
    rhi::BufferHandle normalsImprint_;
    rhi::BindGroupHandle groups_[2]{};
};

} // namespace dve::render
