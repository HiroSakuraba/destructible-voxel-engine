// Live Vulkan GPU compute test for dve::render::RigidDebrisGpuExecutor
// (parallel 3D rigid debris integration, ground restitution + Coulomb friction spin, pairwise collisions).
#include "dve/render/rigid_debris_gpu.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <algorithm>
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

    const char* spvPath = argc > 1 ? argv[1] : DVE_RIGID_DEBRIS_SPV_PATH;
    const auto spirv = read_binary(spvPath);
    if (spirv.empty()) {
        std::cout << "rigid debris gpu test: skipped (missing SPIR-V: " << spvPath << ")\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "rigid debris gpu test: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    constexpr std::uint32_t kBodies = 64U;
    std::vector<RigidDebrisBodyGpu> bodies(kBodies);
    // Bodies 0 & 1: head-on elastic mid-air collision test
    bodies[0].posRadius = {-0.6F, 4.0F, 0.0F, 0.25F};
    bodies[0].linVelInvMass = {3.5F, 0.0F, 0.0F, 1.0F};
    bodies[0].material = {0.85F, 0.2F, 4.0F, 1.0F};

    bodies[1].posRadius = {0.6F, 4.0F, 0.0F, 0.25F};
    bodies[1].linVelInvMass = {-3.5F, 0.0F, 0.0F, 1.0F};
    bodies[1].material = {0.85F, 0.2F, 4.0F, 1.0F};

    // Body 2: drops onto ground with horizontal sliding velocity -> friction induces rolling angular velocity
    bodies[2].posRadius = {0.0F, 0.6F, 3.0F, 0.2F};
    bodies[2].linVelInvMass = {4.0F, -2.0F, 0.0F, 1.0F};
    bodies[2].material = {0.25F, 0.8F, 6.0F, 1.0F};

    // Remaining 61 debris chunks scattered above ground
    for (std::uint32_t i = 3U; i < kBodies; ++i) {
        bodies[i].posRadius = {
            static_cast<float>(i % 8U) * 1.1F - 4.0F,
            1.0F + static_cast<float>(i / 8U) * 0.65F,
            5.0F + static_cast<float>(i / 8U) * 1.1F,
            0.18F
        };
        bodies[i].linVelInvMass = {0.5F, -1.0F, -0.3F, 1.0F};
        bodies[i].material = {0.35F, 0.55F, 5.0F, 1.0F};
    }

    std::string error;
    RigidDebrisGpuExecutor exec(device);
    if (!exec.initialize(kBodies, spirv, &error)) {
        std::cerr << "FAIL: initialize failed: " << error << '\n';
        return 1;
    }
    if (!exec.upload_bodies(bodies, &error)) {
        std::cerr << "FAIL: upload_bodies failed: " << error << '\n';
        return 1;
    }

    RigidDebrisGpuParams params{};
    params.gravity = {0.0F, -9.81F, 0.0F};
    params.dt = 1.0F / 120.0F;
    params.groundNormal = {0.0F, 1.0F, 0.0F};
    params.groundOffset = 0.0F;
    params.linearDamping = 0.02F;
    params.angularDamping = 0.02F;
    params.enablePairwiseCollisions = true;

    std::vector<RigidDebrisBodyGpu> out;
    if (!exec.step(params, 90U, &out, &error)) {
        std::cerr << "FAIL: step failed: " << error << '\n';
        return 1;
    }

    // Check head-on rebound (body 0 should now travel -X, body 1 should travel +X)
    if (!(out[0].linVelInvMass[0] < -0.5F && out[1].linVelInvMass[0] > 0.5F)) {
        std::cerr << "FAIL: head-on debris pair did not rebound on GPU (vx0="
                  << out[0].linVelInvMass[0] << ", vx1=" << out[1].linVelInvMass[0] << ")\n";
        return 1;
    }

    // Check ground friction induced spin on body 2
    const float spin2 = std::sqrt(out[2].angVelPad[0] * out[2].angVelPad[0] +
                                  out[2].angVelPad[1] * out[2].angVelPad[1] +
                                  out[2].angVelPad[2] * out[2].angVelPad[2]);
    if (!(spin2 > 0.5F)) {
        std::cerr << "FAIL: ground Coulomb friction did not generate rolling spin (spin=" << spin2 << ")\n";
        return 1;
    }

    // Check all bodies finite, above ground, unit quaternions
    float maxQuatErr = 0.0F;
    for (std::uint32_t i = 0; i < kBodies; ++i) {
        const auto& b = out[i];
        if (!std::isfinite(b.posRadius[0]) || !std::isfinite(b.posRadius[1]) || !std::isfinite(b.posRadius[2])) {
            std::cerr << "FAIL: non-finite rigid body position\n";
            return 1;
        }
        if (b.posRadius[1] < b.posRadius[3] - 2.0e-3F) {
            std::cerr << "FAIL: body " << i << " fell below ground plane (y=" << b.posRadius[1] << ")\n";
            return 1;
        }
        const float qn = std::sqrt(b.orientation[0] * b.orientation[0] +
                                   b.orientation[1] * b.orientation[1] +
                                   b.orientation[2] * b.orientation[2] +
                                   b.orientation[3] * b.orientation[3]);
        maxQuatErr = std::max(maxQuatErr, std::fabs(qn - 1.0F));
    }
    if (!(maxQuatErr < 1.0e-3F)) {
        std::cerr << "FAIL: quaternion drift too large (" << maxQuatErr << ")\n";
        return 1;
    }

    std::cout << "RigidDebrisGpuExecutor live Vulkan PASS (64 bodies, rebound vx="
              << out[0].linVelInvMass[0] << "/" << out[1].linVelInvMass[0]
              << ", groundSpin=" << spin2 << " rad/s, maxQuatErr=" << maxQuatErr << ")\n";
    return 0;
}
