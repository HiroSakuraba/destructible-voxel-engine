// Live Vulkan GPU test for dve::render::OpenPbrRestirGpuExecutor
// (executes shaders/openpbr_restir_shade_cs.hlsl across 2 ping-pong frames on Vulkan).
#include "dve/render/openpbr_restir_gpu_executor.hpp"
#include "dve/rhi/vulkan_device.hpp"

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

    const char* spvPath = argc > 1 ? argv[1] : DVE_OPENPBR_RESTIR_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "openpbr restir gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "openpbr restir gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    std::string error;
    OpenPbrRestirGpuExecutor exec(device);
    if (!exec.initialize(64U, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }

    // Seed 64 initial ReSTIR reservoirs
    std::vector<ReSTIRReservoirGpu> seedRes(64U);
    for (std::uint32_t i = 0U; i < 64U; ++i) {
        seedRes[i].samplePosition[0] = 0.0F;
        seedRes[i].samplePosition[1] = 4.0F;
        seedRes[i].samplePosition[2] = 0.0F;
        seedRes[i].sampleNormal[1] = -1.0F;
        seedRes[i].sampleRadiance[0] = 8.0F;
        seedRes[i].sampleRadiance[1] = 7.5F;
        seedRes[i].sampleRadiance[2] = 7.0F;
        seedRes[i].targetPdf = 2.0F;
        seedRes[i].W = 0.5F;
        seedRes[i].M = 4U;
    }
    if (!exec.seed_reservoirs(seedRes, &error)) {
        std::cerr << "FAIL: seed_reservoirs failed: " << error << '\n';
        return 1;
    }

    // Build 64 OpenPBR surface samples (even = gold metal, odd = matte dielectric)
    std::vector<OpenPbrShadeInputGpu> inputs(64U);
    for (std::uint32_t i = 0U; i < 64U; ++i) {
        auto& s = inputs[i];
        s.worldPosRoughness[0] = static_cast<float>(i % 8U) * 0.4F;
        s.worldPosRoughness[1] = 0.0F;
        s.worldPosRoughness[2] = static_cast<float>(i / 8U) * 0.4F;
        s.worldPosRoughness[3] = (i & 1U) ? 0.65F : 0.22F;
        s.normalMetalness[1] = 1.0F;
        s.normalMetalness[3] = (i & 1U) ? 0.0F : 1.0F;
        s.tangentCoat[0] = 1.0F;
        s.tangentCoat[3] = (i & 1U) ? 0.5F : 0.0F;
        s.viewFuzz[1] = 0.8F;
        s.viewFuzz[2] = 0.6F;
        s.viewFuzz[3] = (i & 1U) ? 0.35F : 0.0F;
        s.baseColorThinFilm[0] = (i & 1U) ? 0.2F : 1.0F;
        s.baseColorThinFilm[1] = (i & 1U) ? 0.5F : 0.78F;
        s.baseColorThinFilm[2] = (i & 1U) ? 0.8F : 0.34F;
        s.baseColorThinFilm[3] = 0.25F;
        s.uvFootprint[0] = static_cast<float>(i % 8U) * 0.125F;
        s.uvFootprint[1] = static_cast<float>(i / 8U) * 0.125F;
        s.uvFootprint[2] = 0.02F;
    }

    OpenPbrRestirGpuParams params{};
    params.enableFractalDither = true;
    params.sunDirection = {0.2F, 0.9F, 0.38F};
    params.sunIntensity = 4.0F;

    OpenPbrRestirGpuReadback rb1{}, rb2{};
    if (!exec.execute(inputs, params, &rb1, &error) ||
        !exec.execute(inputs, params, &rb2, &error)) {
        std::cerr << "FAIL: GPU execute failed: " << error << '\n';
        return 1;
    }

    // Verify finite positive radiance, gold R > B ordering, non-zero hash keys, and temporal reservoir carry-over
    if (!(rb1.radianceAndDither[0][0] > rb1.radianceAndDither[0][2])) {
        std::cerr << "FAIL: gold metallic GPU shade did not preserve R > B\n";
        return 1;
    }
    if (!(rb1.radianceAndDither[1][2] > rb1.radianceAndDither[1][0])) {
        std::cerr << "FAIL: blue dielectric GPU shade did not preserve B > R\n";
        return 1;
    }
    if (rb2.reservoirs[0].M == 0U || rb2.reservoirs[0].W <= 0.0F) {
        std::cerr << "FAIL: ping-pong ReSTIR reservoir did not propagate to frame 2\n";
        return 1;
    }
    if (rb2.radianceHashKeys[0][1] == 0U) {
        std::cerr << "FAIL: world-space radiance hash checksum was zero\n";
        return 1;
    }
    for (const auto& r : rb2.radianceAndDither) {
        if (!std::isfinite(r[0]) || !std::isfinite(r[1]) || !std::isfinite(r[2]) || !std::isfinite(r[3])) {
            std::cerr << "FAIL: non-finite GPU output\n";
            return 1;
        }
    }

    std::cout << "OpenPbrRestirGpuExecutor live Vulkan PASS (goldR=" << rb2.radianceAndDither[0][0]
              << ", resM=" << rb2.reservoirs[0].M << ", resW=" << rb2.reservoirs[0].W << ")\n";
    return 0;
}
