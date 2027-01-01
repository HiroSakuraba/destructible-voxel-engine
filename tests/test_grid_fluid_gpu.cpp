// Live Vulkan GPU compute test for dve::render::GridFluidGpuExecutor
// (3D Navier-Stokes smoke/fire advection, buoyancy, vorticity, Jacobi pressure projection).
#include "dve/render/grid_fluid_gpu.hpp"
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

    const char* spvPath = argc > 1 ? argv[1] : DVE_GRID_FLUID_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "grid fluid gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "grid fluid gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t NX = 16U, NY = 24U, NZ = 16U;
    const std::size_t cells = static_cast<std::size_t>(NX) * NY * NZ;
    std::vector<std::array<float, 4>> vel(cells, {0.0F, 0.0F, 0.0F, 0.0F});
    std::vector<std::array<float, 4>> scalars(cells, {0.0F, 293.15F, 0.0F, 0.0F});

    std::string error;
    GridFluidGpuExecutor exec(device);
    if (!exec.initialize(NX, NY, NZ, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }
    if (!exec.upload_state(vel, scalars, &error)) {
        std::cerr << "FAIL: upload_state failed: " << error << '\n';
        return 1;
    }

    GridFluidGpuParams params{};
    params.cellSize = 0.1F;
    params.dt = 1.0F / 30.0F;
    params.ambientTemperature = 293.15F;
    params.buoyancy = 0.08F;
    params.vorticity = 0.35F;
    params.sourceCell = {8.0F, 3.0F, 8.0F};
    params.sourceRadiusCells = 2.8F;
    params.sourceDensity = 4.0F;
    params.sourceTempDelta = 320.0F;
    params.sourceFuel = 2.0F;
    params.sourceUpwardVel = 4.0F;
    params.pressureIterations = 16U;

    std::vector<std::array<float, 4>> outVel, outScalars;
    if (!exec.step(params, 25U, &outVel, &outScalars, &error)) {
        std::cerr << "FAIL: step failed: " << error << '\n';
        return 1;
    }

    double upperDensity = 0.0;
    float maxUpperTemp = 0.0F;
    float maxUpVel = 0.0F;
    for (std::uint32_t z = 0; z < NZ; ++z) {
        for (std::uint32_t y = 0; y < NY; ++y) {
            for (std::uint32_t x = 0; x < NX; ++x) {
                const std::size_t idx = x + NX * (y + NY * z);
                for (int k = 0; k < 4; ++k) {
                    if (!std::isfinite(outVel[idx][k]) || !std::isfinite(outScalars[idx][k])) {
                        std::cerr << "FAIL: non-finite fluid state at cell " << idx << '\n';
                        return 1;
                    }
                }
                if (y >= 9U && y <= 18U) {
                    upperDensity += outScalars[idx][0];
                    maxUpperTemp = std::max(maxUpperTemp, outScalars[idx][1]);
                    maxUpVel = std::max(maxUpVel, outVel[idx][1]);
                }
            }
        }
    }

    if (!(upperDensity > 0.5 && maxUpperTemp > params.ambientTemperature + 20.0F && maxUpVel > 0.2F)) {
        std::cerr << "FAIL: buoyant plume did not rise on GPU (upperDensity=" << upperDensity
                  << ", maxUpperTemp=" << maxUpperTemp << ", maxUpVel=" << maxUpVel << ")\n";
        return 1;
    }

    std::cout << "GridFluidGpuExecutor live Vulkan PASS (upperDensity=" << upperDensity
              << ", maxUpperTemp=" << maxUpperTemp << " K, maxUpVel=" << maxUpVel << " m/s)\n";
    return 0;
}
