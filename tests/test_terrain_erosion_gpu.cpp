// Live Vulkan GPU compute test for dve::render::TerrainErosionGpuExecutor
// (parallel hydraulic & thermal terrain erosion on shaders/terrain_erosion_cs.hlsl).
#include "dve/render/terrain_erosion_gpu.hpp"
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

    const char* spvPath = argc > 1 ? argv[1] : DVE_TERRAIN_EROSION_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "terrain erosion gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "terrain erosion gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t W = 64U;
    constexpr std::uint32_t H = 64U;
    std::vector<std::array<float, 4>> initial(static_cast<std::size_t>(W) * H, {0.0F, 0.0F, 0.0F, 0.0F});

    const float cx = 0.5F * static_cast<float>(W - 1U);
    const float cy = 0.5F * static_cast<float>(H - 1U);
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const float dx = static_cast<float>(x) - cx;
            const float dy = static_cast<float>(y) - cy;
            const float r = std::sqrt(dx * dx + dy * dy);
            // Steep volcanic cone + ridge so both hydraulic and thermal erosion activate immediately.
            const float h = std::max(0.0F, 24.0F - r * 1.15F) + 0.35F * std::sin(static_cast<float>(x) * 0.4F);
            initial[static_cast<std::size_t>(y) * W + x] = {h, 0.05F, 0.0F, 0.0F};
        }
    }

    const std::size_t peakIdx = static_cast<std::size_t>(H / 2U) * W + (W / 2U);
    const std::size_t footIdx = static_cast<std::size_t>(H / 2U) * W + (W / 2U + 22U);
    const float initialPeak = initial[peakIdx][0];
    const float initialFoot = initial[footIdx][0];

    std::string error;
    TerrainErosionGpuExecutor exec(device);
    if (!exec.initialize(W, H, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }

    TerrainErosionGpuParams params{};
    params.dt = 0.06F;
    params.rainRate = 0.03F;
    params.evaporation = 0.02F;
    params.erosionRate = 0.45F;
    params.depositionRate = 0.30F;
    params.capacityFactor = 4.5F;
    params.talusAngle = 0.55F;
    params.thermalRate = 0.25F;
    params.cellSize = 1.0F;

    std::vector<std::array<float, 4>> eroded;
    if (!exec.execute(initial, 60U, params, &eroded, &error)) {
        std::cerr << "FAIL: execute failed: " << error << '\n';
        return 1;
    }
    if (eroded.size() != initial.size()) {
        std::cerr << "FAIL: unexpected output size\n";
        return 1;
    }

    double totalSediment = 0.0;
    double totalWater = 0.0;
    for (const auto& c : eroded) {
        for (float v : c) {
            if (!std::isfinite(v)) {
                std::cerr << "FAIL: non-finite value in GPU erosion output\n";
                return 1;
            }
        }
        totalWater += c[1];
        totalSediment += c[2];
    }

    const float finalPeak = eroded[peakIdx][0];
    const float finalFoot = eroded[footIdx][0];
    if (!(finalPeak < initialPeak - 0.1F)) {
        std::cerr << "FAIL: peak did not erode on GPU (initial=" << initialPeak
                  << ", final=" << finalPeak << ")\n";
        return 1;
    }
    if (!(totalWater > 1.0 && totalSediment > 0.01)) {
        std::cerr << "FAIL: insufficient water/sediment transport on GPU (water="
                  << totalWater << ", sediment=" << totalSediment << ")\n";
        return 1;
    }

    std::cout << "TerrainErosionGpuExecutor live Vulkan PASS (peak " << initialPeak << " -> " << finalPeak
              << ", foot " << initialFoot << " -> " << finalFoot
              << ", sediment=" << totalSediment << ")\n";
    return 0;
}
