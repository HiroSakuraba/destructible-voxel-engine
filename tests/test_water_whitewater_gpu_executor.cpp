// Live Vulkan GPU test for dve::render::WaterWhitewaterGpuExecutor across all 3 modes:
// Whitewater+WetRock, DeformableGround-coupled Snow Sparkle Glints, and Pond Caustics.
#include "dve/render/water_whitewater_gpu_executor.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <array>
#include <cmath>
#include <cstddef>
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

    const char* spvPath = argc > 1 ? argv[1] : DVE_WHITEWATER_FX_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "water whitewater gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "water whitewater gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    std::string error;
    WaterWhitewaterGpuExecutor exec(device);
    if (!exec.initialize(256U, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }

    // Mode 0: Whitewater + Intertidal wet rock (sample 0 dry no foam, sample 1 wet rock, sample 2 heavy foam)
    std::vector<WaterFxSampleGpu> wwSamples(3U);
    for (auto& s : wwSamples) {
        s.baseColorWetness[0] = 0.5F;
        s.baseColorWetness[1] = 0.5F;
        s.baseColorWetness[2] = 0.5F;
        s.flowFoamBubble[0] = 1.0F;
    }
    wwSamples[1].baseColorWetness[3] = 1.0F;  // soaked rock
    wwSamples[2].flowFoamBubble[2] = 1.0F;    // heavy surf foam

    WaterWhitewaterGpuParams params{};
    params.mode = WaterWhitewaterGpuMode::WhitewaterAndWetRock;
    params.timeSeconds = 1.25F;
    std::vector<std::array<float, 4>> outWw;
    if (!exec.execute(wwSamples, params, &outWw, &error)) {
        std::cerr << "FAIL: whitewater mode execute failed: " << error << '\n';
        return 1;
    }
    if (outWw[1][3] >= outWw[0][3] - 0.5F || outWw[1][0] >= outWw[0][0]) {
        std::cerr << "FAIL: intertidal wet rock did not darken albedo & drop roughness on GPU\n";
        return 1;
    }
    if (outWw[2][0] <= outWw[0][0]) {
        std::cerr << "FAIL: whitewater foam did not brighten water surface on GPU\n";
        return 1;
    }

    // Mode 1: Snow sparkle coupled to DeformableGround footprints!
    DeformableGround snow(16U, 16U, 4.0F, 4.0F, 0.0F, 0.0F, GroundMaterial::Snow);
    const auto freshSamples = pack_deformable_ground_snow_samples(snow, 1U);
    // Stamp heavy tracks across entire patch and compare GPU glint energy
    for (float z = -1.8F; z <= 1.8F; z += 0.35F) {
        snow.stamp_wheel_segment(-1.8F, z, 1.8F, z, 0.45F, 1.0F);
    }
    const auto trackedSamples = pack_deformable_ground_snow_samples(snow, 1U);

    params.mode = WaterWhitewaterGpuMode::SnowSparkleGlints;
    std::vector<std::array<float, 4>> outFresh, outTracked;
    if (!exec.execute(freshSamples, params, &outFresh, &error) ||
        !exec.execute(trackedSamples, params, &outTracked, &error)) {
        std::cerr << "FAIL: snow sparkle GPU execute failed: " << error << '\n';
        return 1;
    }
    double freshGlint = 0.0, trackedGlint = 0.0;
    for (const auto& v : outFresh) freshGlint += v[3];
    for (const auto& v : outTracked) trackedGlint += v[3];
    if (freshGlint <= 0.1 || trackedGlint >= freshGlint * 0.75) {
        std::cerr << "FAIL: GPU snow glints did not attenuate under DeformableGround tracks (fresh="
                  << freshGlint << ", tracked=" << trackedGlint << ")\n";
        return 1;
    }

    // Mode 2: Stylized pond caustics (shallow > deep)
    std::vector<WaterFxSampleGpu> pondSamples(2U);
    pondSamples[0].worldPosDepth[0] = 0.35F;
    pondSamples[0].worldPosDepth[2] = 0.45F;
    pondSamples[0].worldPosDepth[3] = 0.12F;  // shallow
    pondSamples[1] = pondSamples[0];
    pondSamples[1].worldPosDepth[3] = 8.0F;   // deep
    params.mode = WaterWhitewaterGpuMode::PondCausticsAndRipples;
    std::vector<std::array<float, 4>> outPond;
    if (!exec.execute(pondSamples, params, &outPond, &error)) {
        std::cerr << "FAIL: pond caustics GPU execute failed: " << error << '\n';
        return 1;
    }
    if (outPond[0][3] <= outPond[1][3]) {
        std::cerr << "FAIL: shallow pond caustics did not exceed deep water on GPU\n";
        return 1;
    }

    std::cout << "WaterWhitewaterGpuExecutor live Vulkan PASS (freshGlint=" << freshGlint
              << ", trackedGlint=" << trackedGlint << ")\n";
    return 0;
}
