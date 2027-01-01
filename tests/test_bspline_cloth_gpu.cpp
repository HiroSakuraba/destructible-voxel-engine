// Live Vulkan GPU compute test for dve::render::BSplineClothGpuExecutor
// Verified directly against CPU dve::evaluate_bspline_cloth_surface() for exact parity.
#include "dve/bspline_cloth.hpp"
#include "dve/render/bspline_cloth_gpu.hpp"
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

    const char* spvPath = argc > 1 ? argv[1] : DVE_BSPLINE_CLOTH_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "bspline cloth gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "bspline cloth gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t kCtrlC = 6U, kCtrlR = 6U;
    constexpr std::uint32_t kOutC = 17U, kOutR = 17U;

    BSplineClothPatch patch{};
    patch.columns = kCtrlC;
    patch.rows = kCtrlR;
    patch.controlPoints.resize(static_cast<std::size_t>(kCtrlC) * kCtrlR);
    patch.restControlPoints.resize(patch.controlPoints.size());
    patch.inverseMasses.assign(patch.controlPoints.size(), 1.0F);
    std::vector<std::array<float, 4>> gpuCtrl(patch.controlPoints.size());

    for (std::uint32_t r = 0; r < kCtrlR; ++r) {
        for (std::uint32_t c = 0; c < kCtrlC; ++c) {
            const float x = static_cast<float>(c) * 0.25F;
            const float z = static_cast<float>(r) * 0.25F;
            const float y = 0.22F * std::sin(x * 2.4F) * std::cos(z * 2.0F) + 0.08F * (x - 0.5F) * (z - 0.5F);
            const std::size_t idx = static_cast<std::size_t>(r) * kCtrlC + c;
            patch.controlPoints[idx] = {x, y, z};
            patch.restControlPoints[idx] = {x, z};
            gpuCtrl[idx] = {x, y, z, 1.0F};
        }
    }

    std::string error;
    BSplineClothGpuExecutor exec(device);
    if (!exec.initialize(kCtrlC, kCtrlR, kOutC, kOutR, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }

    std::vector<std::array<float, 4>> outPos, outNrm;
    if (!exec.evaluate(gpuCtrl, &outPos, &outNrm, &error)) {
        std::cerr << "FAIL: evaluate failed: " << error << '\n';
        return 1;
    }

    const float domU = patch.domain_u();
    const float domV = patch.domain_v();
    float maxPosErr = 0.0F;
    float minNormalDot = 1.0F;
    for (std::uint32_t r = 0; r < kOutR; ++r) {
        const float v = (static_cast<float>(r) / static_cast<float>(kOutR - 1U)) * domV;
        for (std::uint32_t c = 0; c < kOutC; ++c) {
            const float u = (static_cast<float>(c) / static_cast<float>(kOutC - 1U)) * domU;
            const BSplineClothSurfaceSample ref = evaluate_bspline_cloth_surface(patch, u, v);
            const std::size_t idx = static_cast<std::size_t>(r) * kOutC + c;
            const float dx = outPos[idx][0] - ref.position.x;
            const float dy = outPos[idx][1] - ref.position.y;
            const float dz = outPos[idx][2] - ref.position.z;
            maxPosErr = std::max(maxPosErr, std::sqrt(dx * dx + dy * dy + dz * dz));
            const float ndot = outNrm[idx][0] * ref.normal.x +
                               outNrm[idx][1] * ref.normal.y +
                               outNrm[idx][2] * ref.normal.z;
            minNormalDot = std::min(minNormalDot, ndot);
        }
    }

    if (!(maxPosErr < 1.0e-4F && minNormalDot > 0.9995F)) {
        std::cerr << "FAIL: GPU B-spline surface diverged from CPU reference (maxPosErr="
                  << maxPosErr << ", minNormalDot=" << minNormalDot << ")\n";
        return 1;
    }

    std::cout << "BSplineClothGpuExecutor live Vulkan PASS (maxPosErr=" << maxPosErr
              << ", minNormalDot=" << minNormalDot << ")\n";
    return 0;
}
