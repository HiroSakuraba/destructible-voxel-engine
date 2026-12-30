// Live Vulkan interop verification: checks VulkanDevice::native_handles(),
// create_device_address_buffer(), record_native_callback(), and ImageDenoiser::create_vulkan().
#include "dve/render/image_denoiser.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <cmath>
#include <iostream>
#include <span>
#include <string>
#include <vector>

int main() {
    using namespace dve;
    using namespace dve::rhi;
    using namespace dve::render;

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "vulkan oidn interop: skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }
    const VulkanNativeHandles h = device.native_handles();
    if (!h.instance || !h.physicalDevice || !h.device || !h.queue) {
        std::cerr << "FAIL: native_handles() returned null handle\n";
        return 1;
    }
    std::cout << "VulkanDevice handles OK (api=" << (h.apiVersion >> 22U) << '.'
              << ((h.apiVersion >> 12U) & 0x3FFU) << ", queueFamily=" << h.queueFamily
              << ", dedicatedCompute=" << (h.dedicatedComputeQueue ? "yes" : "no")
              << " (family=" << h.computeQueueFamily << ")"
              << ", BDA=" << (h.bufferDeviceAddress ? "yes" : "no") << ")\n";

    std::string error;
    if (h.bufferDeviceAddress) {
        BufferDesc bd{};
        bd.bytes = 4096U;
        bd.memory = MemoryDomain::DeviceLocal;
        bd.usage = BufferUsage::Storage | BufferUsage::CopySource | BufferUsage::CopyDestination;
        bd.debugName = "oidn_interop_test_bda";
        const BufferHandle buf = device.create_device_address_buffer(bd, &error);
        if (!buf || device.native_buffer(buf) == nullptr) {
            std::cerr << "FAIL: create_device_address_buffer/native_buffer failed: " << error << '\n';
            return 1;
        }
        (void)device.destroy_buffer(buf);
    }

    bool callbackInvoked = false;
    CommandListHandle cmd = device.begin_commands(QueueKind::Graphics, "oidn_callback_test", &error);
    if (!cmd || !device.record_native_callback(cmd, [&](void* vkCmd) {
            if (vkCmd != nullptr) callbackInvoked = true;
        }, &error)) {
        std::cerr << "FAIL: record_native_callback failed: " << error << '\n';
        return 1;
    }
    FenceHandle fence = device.submit(cmd, &error);
    if (!fence || !device.wait(fence, &error) || !callbackInvoked) {
        std::cerr << "FAIL: native callback did not execute on real VkCommandBuffer: " << error << '\n';
        return 1;
    }
    std::cout << "record_native_callback executed with non-null VkCommandBuffer\n";

    if (!h.bufferDeviceAddress) {
        std::cout << "vulkan oidn interop: skipped OIDN shared device (no bufferDeviceAddress)\n";
        return 0;
    }

    device.wait_idle();
    VulkanSharedDevice shared{};
    shared.instance = h.instance;
    shared.physicalDevice = h.physicalDevice;
    shared.device = h.device;
    shared.internalQueue = h.dedicatedComputeQueue && h.computeQueue ? h.computeQueue : h.queue;
    shared.queueFamilyIndex = h.dedicatedComputeQueue && h.computeQueue ? h.computeQueueFamily : h.queueFamily;
    auto denoiser = ImageDenoiser::create_vulkan(shared, {}, &error);
    if (!denoiser) {
        std::cout << "vulkan oidn interop: skipped shared denoiser (" << error << ")\n";
        return 0;
    }
    if (!denoiser->is_shared_vulkan() || !denoiser->has_vulkan_async() || !denoiser->has_vulkan_shared_buffer()) {
        std::cerr << "FAIL: shared denoiser missing expected oidn3-vulkan flags\n";
        return 1;
    }
    std::cout << "OIDN shared Vulkan device created: " << denoiser->version() << '\n';

    const std::uint32_t w = 64U, ht = 64U;
    const std::size_t n = static_cast<std::size_t>(w) * ht;
    std::vector<Float3> color(n, {0.5F, 0.5F, 0.5F}), albedo(n, {0.5F, 0.5F, 0.5F}), normal(n, {0.0F, 0.0F, 1.0F}), out(n);
    DenoiseImages img{w, ht, color, albedo, normal};
    if (!denoiser->denoise(img, out, 1.0F, &error)) {
        std::cerr << "FAIL: shared Vulkan denoise failed: " << error << '\n';
        return 1;
    }
    device.wait_idle();
    if (!std::isfinite(out[n / 2U].x) || out[n / 2U].x <= 0.0F) {
        std::cerr << "FAIL: shared Vulkan denoise output invalid\n";
        return 1;
    }
    std::cout << "Shared Vulkan denoise OK: " << denoiser->last_milliseconds() << " ms\n";

    // Zero-copy inline async path: oidnNewSharedBufferFromVulkan + oidnExecuteVulkanFilterAsync
    // recorded directly into a real VkCommandBuffer via VulkanDevice::record_native_callback().
    BufferDesc sbd{};
    sbd.bytes = n * sizeof(Float3);
    sbd.memory = MemoryDomain::DeviceLocal;
    sbd.usage = BufferUsage::Storage | BufferUsage::CopySource | BufferUsage::CopyDestination;
    sbd.initialState = ResourceState::ShaderWrite;
    const BufferHandle cBuf = device.create_device_address_buffer(sbd, &error);
    const BufferHandle aBuf = device.create_device_address_buffer(sbd, &error);
    const BufferHandle nBuf = device.create_device_address_buffer(sbd, &error);
    const BufferHandle oBuf = device.create_device_address_buffer(sbd, &error);
    if (!cBuf || !aBuf || !nBuf || !oBuf) {
        std::cerr << "FAIL: failed to allocate shared BDA buffers: " << error << '\n';
        return 1;
    }
    std::vector<Float3> noisy(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float j = ((i * 2654435761U) & 255U) / 255.0F;
        noisy[i] = {0.2F + 0.6F * j, 0.2F + 0.6F * j, 0.2F + 0.6F * j};
    }
    if (!device.write_buffer(cBuf, 0U, std::as_bytes(std::span(noisy)), &error) ||
        !device.write_buffer(aBuf, 0U, std::as_bytes(std::span(albedo)), &error) ||
        !device.write_buffer(nBuf, 0U, std::as_bytes(std::span(normal)), &error)) {
        std::cerr << "FAIL: upload to shared BDA buffers failed: " << error << '\n';
        return 1;
    }
    VulkanSharedSpatialIo io{};
    io.width = w; io.height = ht;
    io.colorBuffer = device.native_buffer(cBuf);
    io.albedoBuffer = device.native_buffer(aBuf);
    io.normalBuffer = device.native_buffer(nBuf);
    io.outputBuffer = device.native_buffer(oBuf);
    io.bufferBytes = sbd.bytes;
    device.wait_idle();
    if (!denoiser->prepare_vulkan_shared_spatial(io, 1.0F, &error)) {
        std::cerr << "FAIL: prepare_vulkan_shared_spatial failed: " << error << '\n';
        return 1;
    }
    bool asyncOk = false;
    CommandListHandle asyncCmd = device.begin_commands(QueueKind::Graphics, "oidn_zero_copy_async", &error);
    if (!asyncCmd ||
        !device.record_native_callback(asyncCmd, [&](void* vkCmd) {
            asyncOk = denoiser->execute_vulkan_shared_async(vkCmd, &error);
        }, &error)) {
        std::cerr << "FAIL: record async OIDN callback failed: " << error << '\n';
        return 1;
    }
    FenceHandle asyncFence = device.submit(asyncCmd, &error);
    if (!asyncFence || !device.wait(asyncFence, &error) || !asyncOk) {
        std::cerr << "FAIL: zero-copy async OIDN execution failed: " << error << '\n';
        return 1;
    }
    std::vector<Float3> asyncOut(n);
    if (!device.read_buffer(oBuf, 0U, std::as_writable_bytes(std::span(asyncOut)), &error)) {
        std::cerr << "FAIL: readback from shared BDA output failed: " << error << '\n';
        return 1;
    }
    double errBefore = 0.0, errAfter = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double db = noisy[i].x - 0.5;
        const double da = asyncOut[i].x - 0.5;
        errBefore += db * db;
        errAfter += da * da;
    }
    errBefore = std::sqrt(errBefore / static_cast<double>(n));
    errAfter = std::sqrt(errAfter / static_cast<double>(n));
    std::cout << "Zero-copy async OIDN OK: error " << errBefore << " -> " << errAfter << '\n';
    (void)device.destroy_buffer(cBuf);
    (void)device.destroy_buffer(aBuf);
    (void)device.destroy_buffer(nBuf);
    (void)device.destroy_buffer(oBuf);
    if (!(errAfter < 0.3 * errBefore)) {
        std::cerr << "FAIL: zero-copy async OIDN did not denoise sufficiently\n";
        return 1;
    }
    return 0;
}
