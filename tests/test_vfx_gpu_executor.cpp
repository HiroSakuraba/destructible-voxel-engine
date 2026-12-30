// Live Vulkan GPU test for dve::render::VfxGpuExecutor (executes all 7 passes of VfxGpuFramePlan).
#include "dve/render/vfx_gpu_executor.hpp"
#include "dve/rhi/vulkan_device.hpp"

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

} // namespace

int main(int argc, char** argv) {
    using namespace dve;
    using namespace dve::rhi;
    using namespace dve::render;

    const char* spvPath = argc > 1 ? argv[1] : DVE_VFX_GPU_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "vfx gpu executor test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "vfx gpu executor test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    // Build a valid VfxGpuFramePlan covering all 7 passes (including Sort).
    VfxGpuFramePlan plan{};
    plan.enabled = true;
    plan.requiresSorting = true;
    plan.maximumParticles = 128U;
    plan.estimatedBytes = 128U * 64U;
    const std::uint32_t groups = (plan.maximumParticles + 63U) / 64U;
    plan.dispatches = {
        {VfxGpuPassKind::ResetCounters, 1U, 1U, 1U},
        {VfxGpuPassKind::Spawn, groups, 1U, 1U},
        {VfxGpuPassKind::Update, groups, 1U, 1U},
        {VfxGpuPassKind::BuildEvents, groups, 1U, 1U},
        {VfxGpuPassKind::Compact, groups, 1U, 1U},
        {VfxGpuPassKind::Sort, 1U, 1U, 1U},
        {VfxGpuPassKind::BuildIndirectDraw, 1U, 1U, 1U},
    };

    std::string error;
    VfxGpuExecutor exec(device);
    if (!exec.initialize(plan, spirv, 256U, &error)) {
        std::cerr << "FAIL: VfxGpuExecutor::initialize failed: " << error << '\n';
        return 1;
    }

    // Frame 1: spawn 24 short-lived particles and step 0.1s.
    VfxGpuStepParams params{};
    params.spawnCount = 24U;
    params.deltaSeconds = 0.1F;
    params.lifetimeSeconds = 0.25F;
    params.frameSeed = 10U;
    VfxGpuTelemetry t1{};
    if (!exec.step(params, &t1, &error)) {
        std::cerr << "FAIL: frame 1 step failed: " << error << '\n';
        return 1;
    }
    std::cout << "Frame 1: alive=" << t1.aliveCount << " compact=" << t1.compactedCount
              << " events=" << t1.eventCount << " indirect=(" << t1.indirectVertexCount
              << "x" << t1.indirectInstanceCount << ")\n";
    if (t1.aliveCount != 24U || t1.compactedCount != 24U ||
        t1.indirectVertexCount != 6U || t1.indirectInstanceCount != 24U) {
        std::cerr << "FAIL: unexpected frame 1 particle counts\n";
        return 1;
    }

    // Frame 2: advance past lifetime with 0 spawns -> all 24 die and emit death events.
    params.spawnCount = 0U;
    params.deltaSeconds = 0.5F;
    params.frameSeed = 11U;
    VfxGpuTelemetry t2{};
    if (!exec.step(params, &t2, &error)) {
        std::cerr << "FAIL: frame 2 step failed: " << error << '\n';
        return 1;
    }
    std::cout << "Frame 2: alive=" << t2.aliveCount << " compact=" << t2.compactedCount
              << " events=" << t2.eventCount << " indirect=(" << t2.indirectVertexCount
              << "x" << t2.indirectInstanceCount << ")\n";
    if (t2.aliveCount != 0U || t2.compactedCount != 0U ||
        t2.eventCount != 24U || t2.indirectInstanceCount != 0U) {
        std::cerr << "FAIL: expected 24 death events and 0 alive particles on frame 2\n";
        return 1;
    }
    const auto stats = device.statistics();
    if (stats.commandListsSubmitted != 2U) {
        std::cerr << "FAIL: expected 1 batched command-list submit per VFX step (got "
                  << stats.commandListsSubmitted << ")\n";
        return 1;
    }

    std::cout << "vfx gpu executor tests passed\n";
    return 0;
}
