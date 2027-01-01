// Live Vulkan GPU compute test for dve::render::XpbdClothGpuExecutor
// (parallel XPBD fracture cloth simulation on shaders/xpbd_cloth_step_cs.hlsl).
#include "dve/render/xpbd_cloth_gpu.hpp"
#include "dve/rhi/vulkan_device.hpp"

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
    using namespace dve::rhi;
    using namespace dve::render;

    const char* spvPath = argc > 1 ? argv[1] : DVE_XPBD_CLOTH_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "xpbd cloth gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "xpbd cloth gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t W = 16U;
    constexpr std::uint32_t H = 16U;
    constexpr float kRest = 0.1F;
    const std::size_t count = static_cast<std::size_t>(W) * H;

    std::vector<std::array<float, 4>> pos(count);
    std::vector<std::array<float, 4>> vel(count, {0.0F, 0.0F, 0.0F, 0.0F});
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const float invMass = (y == 0U) ? 0.0F : 1.0F; // Top row pinned
            pos[static_cast<std::size_t>(y) * W + x] = {
                static_cast<float>(x) * kRest,
                3.0F - static_cast<float>(y) * kRest * 0.25F, // Initially angled so it swings & sags
                0.0F,
                invMass
            };
        }
    }

    std::string error;
    XpbdClothGpuExecutor exec(device);
    if (!exec.initialize(W, H, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }
    if (!exec.upload_state(pos, vel, &error)) {
        std::cerr << "FAIL: upload_state failed: " << error << '\n';
        return 1;
    }

    XpbdClothGpuParams params{};
    params.dt = 1.0F / 60.0F;
    params.solverIterations = 8U;
    params.gravityAndWind = {0.0F, -9.81F, 4.5F};
    params.damping = 0.02F;
    params.restLength = kRest;
    params.compliance = 1.0e-5F;
    params.tearStretchRatio = 1.8F;
    params.floorY = 0.0F;

    std::vector<std::array<float, 4>> outPos, outVel;
    for (int stepIdx = 0; stepIdx < 24; ++stepIdx) {
        const bool readback = (stepIdx == 23);
        if (!exec.step(params, readback ? &outPos : nullptr, readback ? &outVel : nullptr, &error)) {
            std::cerr << "FAIL: step " << stepIdx << " failed: " << error << '\n';
            return 1;
        }
    }

    for (std::size_t i = 0; i < count; ++i) {
        for (int k = 0; k < 4; ++k) {
            if (!std::isfinite(outPos[i][k]) || !std::isfinite(outVel[i][k])) {
                std::cerr << "FAIL: non-finite cloth output at vertex " << i << '\n';
                return 1;
            }
        }
    }

    // Verify top row stayed pinned
    for (std::uint32_t x = 0; x < W; ++x) {
        const float dx = std::fabs(outPos[x][0] - pos[x][0]);
        const float dy = std::fabs(outPos[x][1] - pos[x][1]);
        const float dz = std::fabs(outPos[x][2] - pos[x][2]);
        if (dx > 1.0e-5F || dy > 1.0e-5F || dz > 1.0e-5F) {
            std::cerr << "FAIL: pinned vertex " << x << " moved!\n";
            return 1;
        }
    }

    // Verify bottom-center vertex sagged under gravity and billowed in +Z wind
    const std::size_t bottomMid = static_cast<std::size_t>(H - 1U) * W + (W / 2U);
    if (!(outPos[bottomMid][1] < pos[bottomMid][1] - 0.15F)) {
        std::cerr << "FAIL: cloth bottom did not sag under gravity (y=" << outPos[bottomMid][1]
                  << ", init=" << pos[bottomMid][1] << ")\n";
        return 1;
    }
    if (!(outPos[bottomMid][2] > 0.05F)) {
        std::cerr << "FAIL: cloth bottom did not billow under +Z wind (z=" << outPos[bottomMid][2] << ")\n";
        return 1;
    }

    // Tear strain check: stretch bottom row past tearStretchRatio and run 1 step
    auto tornPos = pos;
    for (std::uint32_t x = 0; x < W; ++x) {
        tornPos[static_cast<std::size_t>(H - 1U) * W + x][1] -= 2.5F;
    }
    if (!exec.upload_state(tornPos, vel, &error) ||
        !exec.step(params, &outPos, &outVel, &error)) {
        std::cerr << "FAIL: tear step failed: " << error << '\n';
        return 1;
    }
    float maxStrain = 0.0F;
    for (const auto& v : outVel) maxStrain = std::max(maxStrain, v[3]);
    if (!(maxStrain >= params.tearStretchRatio)) {
        std::cerr << "FAIL: overstretched cloth did not register tear strain (maxStrain=" << maxStrain << ")\n";
        return 1;
    }

    std::cout << "XpbdClothGpuExecutor live Vulkan PASS (bottomY=" << outPos[bottomMid][1]
              << ", windZ=" << outPos[bottomMid][2] << ", maxTearStrain=" << maxStrain << ")\n";
    return 0;
}
