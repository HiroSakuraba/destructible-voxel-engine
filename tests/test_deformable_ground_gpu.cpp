// Live Vulkan GPU compute test for dve::render::DeformableGroundGpuExecutor
// Verified directly against CPU dve::DeformableGround heightfield stamping & recovery.
#include "dve/deformable_ground.hpp"
#include "dve/render/deformable_ground_gpu.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::vector<std::byte> read_binary(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto sz = in.tellg();
    if (sz <= 0) return {};
    std::vector<std::byte> data(static_cast<std::size_t>(sz));
    in.seekg(0, std::ios::beg);
    in.read(reinterpret_cast<char*>(data.data()), sz);
    return data;
}

}  // namespace

int main(int argc, char** argv) {
    using namespace dve;
    using namespace dve::rhi;
    using namespace dve::render;

    const char* spvPath = argc > 1 ? argv[1] : DVE_DEFORMABLE_GROUND_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "deformable ground gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "deformable ground gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t kCols = 48U, kRows = 48U;
    constexpr float kSize = 6.0F;

    DeformableGround cpuGround(kCols, kRows, kSize, kSize, 0.0F, 0.0F, GroundMaterial::Snow);
    cpuGround.stamp_footprint(0.35F, -0.45F, 0.4F, 0.22F, 0.42F, 0.9F);
    cpuGround.stamp_wheel_segment(-1.8F, 0.9F, 1.8F, 0.65F, 0.45F, 1.0F);

    std::string error;
    DeformableGroundGpuExecutor exec(device);
    if (!exec.initialize(kCols, kRows, kSize, kSize, 0.0F, 0.0F, GroundMaterial::Snow, 32U, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }

    const std::array<GroundStampGpu, 2> stamps = {
        GroundStampGpu::make_footprint(0.35F, -0.45F, 0.4F, 0.22F, 0.42F, 0.9F),
        GroundStampGpu::make_wheel_segment(-1.8F, 0.9F, 1.8F, 0.65F, 0.45F, 1.0F),
    };
    std::vector<std::array<float, 4>> stateA, normals;
    if (!exec.dispatch_stamps(stamps, 0.0F, 0.0F, &stateA, &normals, &error)) {
        std::cerr << "FAIL: dispatch_stamps failed: " << error << '\n';
        return 1;
    }

    float maxHeightDiff = 0.0F;
    float minDelta = 0.0F;
    float maxDelta = 0.0F;
    float maxImprint = 0.0F;
    float minNormalY = 1.0F;
    for (std::uint32_t j = 0; j < kRows; ++j) {
        const float z = cpuGround.z0() + static_cast<float>(j) * cpuGround.dz();
        for (std::uint32_t i = 0; i < kCols; ++i) {
            const float x = cpuGround.x0() + static_cast<float>(i) * cpuGround.dx();
            GroundQueryResult q{};
            (void)cpuGround.query(x, z, q);
            const std::size_t idx = static_cast<std::size_t>(j) * kCols + i;
            const float gpuHeight = stateA[idx][0] + stateA[idx][1];
            maxHeightDiff = std::max(maxHeightDiff, std::fabs(gpuHeight - q.height));
            minDelta = std::min(minDelta, stateA[idx][1]);
            maxDelta = std::max(maxDelta, stateA[idx][1]);
            maxImprint = std::max(maxImprint, normals[idx][3]);
            minNormalY = std::min(minNormalY, normals[idx][1]);
        }
    }

    if (!(maxHeightDiff < 1.0e-4F && minDelta < -0.10F && maxDelta > 0.02F && maxImprint > 0.8F && minNormalY < 0.95F)) {
        std::cerr << "FAIL: GPU deformable ground mismatch (maxHeightDiff=" << maxHeightDiff
                  << ", minDelta=" << minDelta << ", maxDelta=" << maxDelta
                  << ", maxImprint=" << maxImprint << ", minNormalY=" << minNormalY << ")\n";
        return 1;
    }

    // Verify recovery pass decays depth cleanly
    std::vector<std::array<float, 4>> recovered;
    if (!exec.dispatch_stamps({}, 15.0F, 0.05F, &recovered, nullptr, &error)) {
        std::cerr << "FAIL: recovery dispatch failed: " << error << '\n';
        return 1;
    }
    float recMinDelta = 0.0F;
    for (const auto& s : recovered) recMinDelta = std::min(recMinDelta, s[1]);
    if (!(recMinDelta > minDelta * 0.65F)) {
        std::cerr << "FAIL: GPU weather recovery did not fill tracks (before=" << minDelta
                  << ", after=" << recMinDelta << ")\n";
        return 1;
    }

    std::cout << "DeformableGroundGpuExecutor live Vulkan PASS (maxHeightDiff=" << maxHeightDiff
              << ", trough=" << minDelta << ", rim=" << maxDelta
              << ", recoveredTrough=" << recMinDelta << ")\n";
    return 0;
}
