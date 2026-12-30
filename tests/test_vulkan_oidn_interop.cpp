// Live Vulkan interop verification: checks VulkanDevice::native_handles(),
// create_device_address_buffer(), record_native_callback(), and ImageDenoiser::create_vulkan().
#include "dve/render/image_denoiser.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <cmath>
#include <iostream>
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
    return 0;
}
