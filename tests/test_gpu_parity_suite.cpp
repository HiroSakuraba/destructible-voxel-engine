// Live Vulkan GPU parity & sync tests for:
//   1. GroundGpuTexture  (DeformableGround -> RGBA32Float GPU texture -> readback)
//   2. CarvingGpuTexture (CarvingStock -> RGBA32Float GPU texture -> readback)
//   3. nntc_decode_eval_cs.spv          (shaders/common/nntc_decode.hlsli on GPU vs CPU)
//   4. octahedral_impostor_eval_cs.spv  (shaders/common/octahedral_impostor.hlsli on GPU vs CPU)
#include "dve/deformable_ground.hpp"
#include "dve/material_carving.hpp"
#include "dve/nntc_material.hpp"
#include "dve/render/heightfield_gpu_sync.hpp"
#include "dve/render/octahedral_impostor.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <span>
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

struct alignas(16) F4 { float x{}, y{}, z{}, w{}; };

struct alignas(16) GpuNntcConstants {
    float lo0[4]{};
    float hi0[4]{1, 1, 1, 1};
    float lo1[4]{};
    float hi1[4]{1, 1, 1, 1};
    std::int32_t dims[4]{2, 2, 4, 3}; // C0=2, C1=2, nin=4 (a+b), nout=3
    std::int32_t sel[4]{3, 0, 0, 0};  // termsMask=a|b, defaultTexture=0
    float W[108][4]{};
    float bias[5][4]{};
};

} // namespace

int main() {
    using namespace dve;
    using namespace dve::rhi;
    using namespace dve::render;

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "gpu parity suite: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    std::string error;

    // 1. DeformableGround -> GPU RGBA16Float texture upload & readback.
    {
        auto half_to_float = [](std::uint16_t h) noexcept -> float {
            const std::uint32_t s = (static_cast<std::uint32_t>(h) & 0x8000U) << 16U;
            std::uint32_t e = (h >> 10U) & 0x1FU;
            std::uint32_t m = h & 0x03FFU;
            if (e == 0U) { if (m == 0U) { float f; std::memcpy(&f, &s, 4); return f; } while ((m & 0x0400U) == 0U) { m <<= 1U; --e; } ++e; m &= ~0x0400U; }
            else if (e == 31U) { const std::uint32_t inf = s | 0x7F800000U | (m << 13U); float f; std::memcpy(&f, &inf, 4); return f; }
            const std::uint32_t bits = s | ((e + 112U) << 23U) | (m << 13U);
            float f; std::memcpy(&f, &bits, 4); return f;
        };
        DeformableGround ground(16U, 16U, 8.0F, 8.0F, 0.0F, 0.0F, GroundMaterial::Snow);
        ground.stamp_footprint(0.0F, 0.0F, 0.0F, 0.6F, 0.9F, 1.0F);
        GroundGpuTexture gpuGround(device);
        if (!gpuGround.upload(ground, &error)) {
            std::cerr << "FAIL: GroundGpuTexture::upload: " << error << '\n';
            return 1;
        }
        std::vector<std::uint16_t> px(16U * 16U * 4U);
        if (!device.read_texture(gpuGround.texture(), 0U, 0U, std::as_writable_bytes(std::span(px)), 16U * 8U, &error)) {
            std::cerr << "FAIL: GroundGpuTexture readback: " << error << '\n';
            return 1;
        }
        const float centerH = half_to_float(px[(8U * 16U + 8U) * 4U + 0U]);
        const float centerRut = half_to_float(px[(8U * 16U + 8U) * 4U + 3U]);
        std::cout << "GroundGpuTexture OK: centerH=" << centerH << " centerRut=" << centerRut << '\n';
        if (!(centerH < -0.01F && centerRut > 0.1F)) {
            std::cerr << "FAIL: GroundGpuTexture values unexpected\n";
            return 1;
        }

        // 2. CarvingStock -> GPU RGBA16Float texture upload & readback.
        CarvingStock stock(16U, 16U, 8.0F, 8.0F, 2.0F);
        CarvingTool tool{CarvingToolKind::BallEndMill, 1.0F, 0.2F, 2.0F};
        (void)stock.carve_segment(tool, {-2.0F, 1.0F, 0.0F}, {2.0F, 1.0F, 0.0F}, 16U);
        CarvingGpuTexture gpuCarve(device);
        if (!gpuCarve.upload(stock, 2.0F, &error)) {
            std::cerr << "FAIL: CarvingGpuTexture::upload: " << error << '\n';
            return 1;
        }
        std::vector<std::uint16_t> cpx(16U * 16U * 4U);
        if (!device.read_texture(gpuCarve.texture(), 0U, 0U, std::as_writable_bytes(std::span(cpx)), 16U * 8U, &error)) {
            std::cerr << "FAIL: CarvingGpuTexture readback: " << error << '\n';
            return 1;
        }
        const float cH = half_to_float(cpx[(8U * 16U + 8U) * 4U + 0U]);
        const float removedDepth = half_to_float(cpx[(8U * 16U + 8U) * 4U + 3U]);
        std::cout << "CarvingGpuTexture OK: centerH=" << cH << " removedDepth=" << removedDepth << '\n';
        if (!(cH < 1.5F && removedDepth > 0.5F)) {
            std::cerr << "FAIL: CarvingGpuTexture values unexpected\n";
            return 1;
        }
    }

    // 3. NNTC decode shader parity (GPU vs CPU).
    {
        const auto spv = read_binary(DVE_NNTC_EVAL_SPV_PATH);
        if (spv.empty()) {
            std::cout << "gpu parity suite: skipped section (missing SPIR-V, no DXC: " << DVE_NNTC_EVAL_SPV_PATH << ")\n";
        } else {
        GpuNntcConstants cb{};
        // phi = [z1.x, z1.y, z0.x, z0.y]
        cb.W[0][0] = 0.5F; cb.W[0][1] = 0.0F; cb.W[0][2] = 0.5F; cb.W[0][3] = 0.0F; cb.bias[0][0] = 0.1F;
        cb.W[6][0] = 0.0F; cb.W[6][1] = 0.4F; cb.W[6][2] = 0.0F; cb.W[6][3] = 0.4F; cb.bias[0][1] = 0.05F;
        cb.W[12][0] = 0.2F; cb.W[12][1] = 0.2F; cb.W[12][2] = 0.2F; cb.W[12][3] = 0.2F; cb.bias[0][2] = 0.0F;

        const std::array<F4, 4> inputs{{
            {0.4F, 0.8F, 0.0F, 0.0F}, {0.6F, 0.2F, 0.0F, 0.0F},
            {0.2F, 0.5F, 0.0F, 0.0F}, {0.9F, 0.7F, 0.0F, 0.0F},
        }};
        const auto cbBuf = device.create_buffer({sizeof(cb), BufferUsage::Constant | BufferUsage::CopyDestination, MemoryDomain::Upload, "nntc_cb", ResourceState::ShaderRead}, &error);
        const auto inBuf = device.create_buffer({sizeof(inputs), BufferUsage::Storage | BufferUsage::CopyDestination, MemoryDomain::Upload, "nntc_in", ResourceState::ShaderRead}, &error);
        const auto outBuf = device.create_buffer({2U * sizeof(F4), BufferUsage::Storage | BufferUsage::CopySource, MemoryDomain::Readback, "nntc_out", ResourceState::ShaderWrite}, &error);
        if (!cbBuf || !inBuf || !outBuf ||
            !device.write_buffer(cbBuf, 0U, std::as_bytes(std::span(&cb, 1U)), &error) ||
            !device.write_buffer(inBuf, 0U, std::as_bytes(std::span(inputs)), &error)) {
            std::cerr << "FAIL: NNTC buffers: " << error << '\n';
            return 1;
        }
        BindGroupLayoutDesc ld{};
        ld.bindings = {
            {0U, BindingType::StorageBufferReadOnly, ShaderStage::Compute},
            {1U, BindingType::UniformBuffer, ShaderStage::Compute},
            {2U, BindingType::StorageBufferReadWrite, ShaderStage::Compute},
        };
        const auto layout = device.create_bind_group_layout(ld, &error);
        ComputePipelineDesc pd{};
        pd.debugName = "nntc_eval"; pd.entryPoint = "main";
        pd.bytecode.assign(spv.begin(), spv.end()); pd.bindGroupLayouts = {layout}; pd.threadsX = 64U;
        const auto pipe = device.create_compute_pipeline(pd, &error);
        BindGroupDesc gd{}; gd.layout = layout;
        gd.entries = {
            {0U, inBuf, {}, 0U, sizeof(inputs), {}},
            {1U, cbBuf, {}, 0U, sizeof(cb), {}},
            {2U, outBuf, {}, 0U, 2U * sizeof(F4), {}},
        };
        const auto grp = device.create_bind_group(gd, &error);
        const auto cmd = device.begin_commands(QueueKind::Compute, "nntc_eval", &error);
        const bool ok = cmd && pipe && grp &&
            device.bind_compute_bind_group(cmd, 0U, grp, &error) &&
            device.dispatch(cmd, pipe, 1U, 1U, 1U, &error);
        const auto fence = ok ? device.submit(cmd, &error) : FenceHandle{};
        if (!fence || !device.wait(fence, &error)) {
            std::cerr << "FAIL: NNTC GPU dispatch: " << error << '\n';
            return 1;
        }
        std::array<F4, 2> out{};
        if (!device.read_buffer(outBuf, 0U, std::as_writable_bytes(std::span(out)), &error)) return 1;
        // Expected [0]: r = 0.1 + 0.5*0.6 + 0.5*0.4 = 0.6, g = 0.05 + 0.4*0.2 + 0.4*0.8 = 0.45, b = 0.2*(0.6+0.2+0.4+0.8) = 0.4
        const double maxErr = std::max({std::abs(double(out[0].x) - 0.6), std::abs(double(out[0].y) - 0.45), std::abs(double(out[0].z) - 0.4)});
        std::cout << "NNTC GPU decode OK: rgb=(" << out[0].x << "," << out[0].y << "," << out[0].z << "), maxErr=" << maxErr << '\n';
        (void)device.destroy_bind_group(grp);
        (void)device.destroy_compute_pipeline(pipe);
        (void)device.destroy_bind_group_layout(layout);
        (void)device.destroy_buffer(outBuf);
        (void)device.destroy_buffer(inBuf);
        (void)device.destroy_buffer(cbBuf);
        if (maxErr > 1.0e-5) { std::cerr << "FAIL: NNTC GPU mismatch\n"; return 1; }
        }
    }

    // 4. SmartImposter hemi-octahedral shader parity (GPU vs CPU).
    {
        const auto spv = read_binary(DVE_IMPOSTOR_EVAL_SPV_PATH);
        if (spv.empty()) {
            std::cout << "gpu parity suite: skipped section (missing SPIR-V, no DXC: " << DVE_IMPOSTOR_EVAL_SPV_PATH << ")\n";
        } else {
        const std::array<F4, 4> dirs{{
            {0.0F, 1.0F, 0.0F, 8.0F},
            {0.6F, 0.8F, 0.0F, 8.0F},
            {-0.3F, 0.7F, 0.648F, 8.0F},
            {0.4F, 0.5F, -0.768F, 8.0F},
        }};
        const auto inBuf = device.create_buffer({sizeof(dirs), BufferUsage::Storage | BufferUsage::CopyDestination, MemoryDomain::Upload, "imp_in", ResourceState::ShaderRead}, &error);
        const auto outBuf = device.create_buffer({sizeof(dirs), BufferUsage::Storage | BufferUsage::CopySource, MemoryDomain::Readback, "imp_out", ResourceState::ShaderWrite}, &error);
        if (!inBuf || !outBuf || !device.write_buffer(inBuf, 0U, std::as_bytes(std::span(dirs)), &error)) return 1;
        BindGroupLayoutDesc ld{};
        ld.bindings = {
            {0U, BindingType::StorageBufferReadOnly, ShaderStage::Compute},
            {1U, BindingType::StorageBufferReadWrite, ShaderStage::Compute},
        };
        const auto layout = device.create_bind_group_layout(ld, &error);
        ComputePipelineDesc pd{};
        pd.debugName = "imp_eval"; pd.entryPoint = "main";
        pd.bytecode.assign(spv.begin(), spv.end()); pd.bindGroupLayouts = {layout}; pd.threadsX = 64U;
        const auto pipe = device.create_compute_pipeline(pd, &error);
        BindGroupDesc gd{}; gd.layout = layout;
        gd.entries = {{0U, inBuf, {}, 0U, sizeof(dirs), {}}, {1U, outBuf, {}, 0U, sizeof(dirs), {}}};
        const auto grp = device.create_bind_group(gd, &error);
        const auto cmd = device.begin_commands(QueueKind::Compute, "imp_eval", &error);
        const bool ok = cmd && pipe && grp &&
            device.bind_compute_bind_group(cmd, 0U, grp, &error) &&
            device.dispatch(cmd, pipe, 1U, 1U, 1U, &error);
        const auto fence = ok ? device.submit(cmd, &error) : FenceHandle{};
        if (!fence || !device.wait(fence, &error)) { std::cerr << "FAIL: impostor GPU dispatch: " << error << '\n'; return 1; }
        std::array<F4, 4> out{};
        if (!device.read_buffer(outBuf, 0U, std::as_writable_bytes(std::span(out)), &error)) return 1;
        double worstUvErr = 0.0, worstDot = 1.0;
        for (std::size_t i = 0; i < dirs.size(); ++i) {
            const float len = std::sqrt(dirs[i].x * dirs[i].x + dirs[i].y * dirs[i].y + dirs[i].z * dirs[i].z);
            const Float3 d{dirs[i].x / len, dirs[i].y / len, dirs[i].z / len};
            const Float2 cpuUv = hemi_oct_encode(d);
            worstUvErr = std::max(worstUvErr, std::max(std::abs(double(out[i].x) - cpuUv.x), std::abs(double(out[i].y) - cpuUv.y)));
            worstDot = std::min(worstDot, double(out[i].z));
        }
        std::cout << "OctahedralImpostor GPU OK: worstUvErr=" << worstUvErr << " worstDot=" << worstDot << '\n';
        (void)device.destroy_bind_group(grp);
        (void)device.destroy_compute_pipeline(pipe);
        (void)device.destroy_bind_group_layout(layout);
        (void)device.destroy_buffer(outBuf);
        (void)device.destroy_buffer(inBuf);
        if (worstUvErr > 1.0e-5 || worstDot < 0.9999) {
            std::cerr << "FAIL: OctahedralImpostor GPU mismatch\n";
            return 1;
        }
        }
    }

    std::cout << "gpu parity suite tests passed\n";
    return 0;
}
