// Live Vulkan GPU compute test for dve::render::HairStrandGpuExecutor
// (parallel per-strand XPBD stretch + bending constraints, wind drag, sphere & plane colliders).
#include "dve/render/hair_strand_gpu.hpp"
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
    using namespace dve::rhi;
    using namespace dve::render;

    const char* spvPath = argc > 1 ? argv[1] : DVE_HAIR_STRAND_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "hair strand gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "hair strand gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t kStrands = 128U;
    constexpr std::uint32_t kPts = 16U;
    constexpr float kSegLen = 0.04F;
    const std::size_t total = static_cast<std::size_t>(kStrands) * kPts;

    std::vector<std::array<float, 4>> pos(total);
    std::vector<std::array<float, 4>> vel(total);
    for (std::uint32_t s = 0; s < kStrands; ++s) {
        const float angle = static_cast<float>(s) * (6.2831853F / static_cast<float>(kStrands));
        const float rx = 0.28F * std::cos(angle);
        const float rz = 0.28F * std::sin(angle);
        for (std::uint32_t i = 0; i < kPts; ++i) {
            const std::size_t idx = static_cast<std::size_t>(s) * kPts + i;
            pos[idx] = {rx + static_cast<float>(i) * kSegLen * 0.5F,
                        1.2F - static_cast<float>(i) * kSegLen * 0.1F,
                        rz,
                        i == 0U ? 0.0F : 1.0F};
            vel[idx] = {0.0F, 0.0F, 0.0F, kSegLen};
        }
    }

    std::string error;
    HairStrandGpuExecutor exec(device);
    if (!exec.initialize(kStrands, kPts, 4U, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }
    if (!exec.upload_strands(pos, vel, &error)) {
        std::cerr << "FAIL: upload_strands failed: " << error << '\n';
        return 1;
    }

    HairStrandGpuParams params{};
    params.dt = 1.0F / 120.0F;
    params.solverIterations = 8U;
    params.stretchCompliance = 1.0e-8F;
    params.bendCompliance = 2.0e-5F;
    params.linearDamping = 2.0F;
    params.gravity = {0.0F, -9.81F, 0.0F};
    params.windDrag = 3.0F;
    params.windVelocity = {0.0F, 0.0F, 4.0F};
    params.pointRadius = 0.004F;
    params.planeNormal = {0.0F, 1.0F, 0.0F};
    params.planeOffset = 0.2F;
    params.planeEnabled = true;

    const std::array<std::array<float, 4>, 1> spheres{{{0.0F, 0.95F, 0.0F, 0.24F}}};
    std::vector<std::array<float, 4>> outPos, outVel;
    if (!exec.step(params, spheres, 48U, &outPos, &outVel, &error)) {
        std::cerr << "FAIL: step failed: " << error << '\n';
        return 1;
    }

    float maxSegErr = 0.0F;
    double meanTipDrop = 0.0;
    double meanTipWindZ = 0.0;
    for (std::uint32_t s = 0; s < kStrands; ++s) {
        const std::size_t root = static_cast<std::size_t>(s) * kPts;
        if (std::fabs(outPos[root][0] - pos[root][0]) > 1e-5F ||
            std::fabs(outPos[root][1] - pos[root][1]) > 1e-5F ||
            std::fabs(outPos[root][2] - pos[root][2]) > 1e-5F) {
            std::cerr << "FAIL: anchored hair root moved!\n";
            return 1;
        }
        for (std::uint32_t i = 0; i < kPts; ++i) {
            const std::size_t idx = root + i;
            for (int k = 0; k < 4; ++k) {
                if (!std::isfinite(outPos[idx][k]) || !std::isfinite(outVel[idx][k])) {
                    std::cerr << "FAIL: non-finite hair vertex\n";
                    return 1;
                }
            }
            if (i > 0U) {
                const float dx = outPos[idx][0] - spheres[0][0];
                const float dy = outPos[idx][1] - spheres[0][1];
                const float dz = outPos[idx][2] - spheres[0][2];
                const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist < spheres[0][3] + params.pointRadius - 2e-3F) {
                    std::cerr << "FAIL: hair vertex penetrated head sphere (dist=" << dist << ")\n";
                    return 1;
                }
                if (outPos[idx][1] < params.planeOffset + params.pointRadius - 2e-3F) {
                    std::cerr << "FAIL: hair vertex penetrated floor plane\n";
                    return 1;
                }
                const float sx = outPos[idx][0] - outPos[idx - 1U][0];
                const float sy = outPos[idx][1] - outPos[idx - 1U][1];
                const float sz = outPos[idx][2] - outPos[idx - 1U][2];
                const float seg = std::sqrt(sx * sx + sy * sy + sz * sz);
                maxSegErr = std::max(maxSegErr, std::fabs(seg - kSegLen) / kSegLen);
            }
        }
        const std::size_t tip = root + (kPts - 1U);
        meanTipDrop += (pos[tip][1] - outPos[tip][1]);
        meanTipWindZ += (outPos[tip][2] - pos[tip][2]);
    }
    meanTipDrop /= static_cast<double>(kStrands);
    meanTipWindZ /= static_cast<double>(kStrands);

    if (!(meanTipDrop > 0.15 && meanTipWindZ > 0.02 && maxSegErr < 0.05F)) {
        std::cerr << "FAIL: hair dynamics/stretch out of spec (drop=" << meanTipDrop
                  << ", windZ=" << meanTipWindZ << ", maxSegErr=" << maxSegErr << ")\n";
        return 1;
    }

    std::cout << "HairStrandGpuExecutor live Vulkan PASS (128x16 strands, tipDrop=" << meanTipDrop
              << " m, windZ=" << meanTipWindZ << " m, maxSegErr=" << maxSegErr << ")\n";
    return 0;
}
