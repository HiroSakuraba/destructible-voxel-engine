#include "dve_test_skip.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "dve/packed_brickmap.hpp"
#include "dve/render/brickmap_rhi_mirror.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include "dve/voxel_object.hpp"

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// With overlap submit() does not wait. Every submission must still find what was written before it and nothing that was
// written after it, and what is destroyed must last until the card is done with it.
void check_overlap(dve::rhi::VulkanDevice& device) {
    using namespace dve::rhi;
    constexpr std::uint32_t kRounds = 200U, kWords = 16U; constexpr std::size_t kBytes = kWords * 4U;
    std::string error; const auto ok = [&](bool good) { require(good, error.c_str()); };
    ok(device.set_overlap(true));
    const auto make = [&](MemoryDomain memory, std::size_t bytes) { const auto b = device.create_buffer({bytes, BufferUsage::CopySource | BufferUsage::CopyDestination | BufferUsage::Storage, memory, "overlap"}, &error); ok(static_cast<bool>(b)); return b; };
    const BufferHandle upload = make(MemoryDomain::Upload, kBytes), local = make(MemoryDomain::DeviceLocal, kBytes), result = make(MemoryDomain::Readback, kBytes * 3U * kRounds);
    FenceHandle last{};
    for (std::uint32_t r = 0; r < kRounds; ++r) {
        device.begin_frame();
        std::array<std::uint32_t, kWords> words{}; const auto bytes = std::as_bytes(std::span(words));
        words.fill(1000U + r); ok(device.write_buffer(upload, 0U, bytes, &error));
        words.fill(7U); ok(device.write_buffer(local, 0U, bytes, &error));                    // written three times: the later ones win
        words.fill(2000U + r); ok(device.write_buffer(local, 0U, bytes, &error));
        words.fill(3000U + r); ok(device.write_buffer(local, 8U, bytes.first(12U), &error));
        const BufferHandle brief = make(MemoryDomain::Upload, kBytes); words.fill(4000U + r); ok(device.write_buffer(brief, 0U, bytes, &error));
        const CommandListHandle c = device.begin_commands(QueueKind::Copy, "overlap", &error); ok(static_cast<bool>(c));
        ok(device.copy_buffer(c, upload, 0U, result, kBytes * 3U * r, kBytes, &error) && device.copy_buffer(c, local, 0U, result, kBytes * (3U * r + 1U), kBytes, &error) &&
           device.copy_buffer(c, brief, 0U, result, kBytes * (3U * r + 2U), kBytes, &error));
        last = device.submit(c, &error); ok(static_cast<bool>(last)); ok(device.destroy_buffer(brief, &error));
        words.fill(9U); ok(device.write_buffer(upload, 0U, bytes, &error)); // too late for this one
    }
    ok(device.wait(last, &error)); require(device.fence_complete(last), "a fence that was waited for is complete");
    std::vector<std::uint32_t> seen(static_cast<std::size_t>(kWords) * 3U * kRounds); ok(device.read_buffer(result, 0U, std::as_writable_bytes(std::span(seen)), &error));
    for (std::uint32_t r = 0; r < kRounds; ++r) for (std::uint32_t w = 0; w < kWords; ++w) {
        const std::size_t at = static_cast<std::size_t>(kWords) * 3U * r + w;
        require(seen[at] == 1000U + r, "a submission saw another frame's words");
        require(seen[at + kWords] == (w >= 2U && w < 5U ? 3000U : 2000U) + r, "writes to one place came in the wrong order");
        require(seen[at + 2U * kWords] == 4000U + r, "a buffer was gone before the card was done with it");
    }
    std::array<std::uint32_t, 1> now{}; ok(device.read_buffer(upload, 0U, std::as_writable_bytes(std::span(now)), &error)); require(now[0] == 9U, "reading back finds the last write");
    ok(device.set_overlap(false));
    for (const BufferHandle b : {upload, local, result}) ok(device.destroy_buffer(b, &error));
}

// Many uploads gathered into few trips: more than the scratch buffer holds, one piece larger than it, a texture made and
// filled inside the batch, and a buffer destroyed before the batch ends.
void check_batched_uploads(dve::rhi::VulkanDevice& device) {
    using namespace dve::rhi;
    std::string error; const auto ok = [&](bool good) { require(good, error.c_str()); };
    { // Two writes of the same bytes in one batch land in order; only end_uploads sends them
        const BufferHandle twice = device.create_buffer({4096U, BufferUsage::CopyDestination | BufferUsage::Storage, MemoryDomain::DeviceLocal, "twice", ResourceState::ShaderRead}, &error); ok(static_cast<bool>(twice));
        std::vector<std::uint8_t> first(4096U, 0x11U), second(4096U, 0x22U), back(4096U);
        device.begin_uploads();
        ok(device.write_buffer(twice, 0U, std::as_bytes(std::span(first)), &error));
        ok(device.write_buffer(twice, 0U, std::as_bytes(std::span(second)), &error));
        ok(device.end_uploads(&error));
        ok(device.read_buffer(twice, 0U, std::as_writable_bytes(std::span(back)), &error));
        require(back == second, "the second batched write did not land last");
        ok(device.destroy_buffer(twice, &error));
    }
    const std::array<std::size_t, 5> sizes{40U << 20U, 40U << 20U, 80U << 20U, 1024U, 4096U};
    std::array<BufferHandle, 5> buffers{}; std::array<std::vector<std::uint8_t>, 5> wrote{};
    device.begin_uploads(); device.begin_uploads(); // they nest
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        wrote[i].resize(sizes[i]); for (std::size_t k = 0; k < sizes[i]; ++k) wrote[i][k] = static_cast<std::uint8_t>(k * 7U + i * 31U + (k >> 13U));
        buffers[i] = device.create_buffer({sizes[i], BufferUsage::CopySource | BufferUsage::CopyDestination | BufferUsage::Storage, MemoryDomain::DeviceLocal, "batched", ResourceState::ShaderRead}, &error); ok(static_cast<bool>(buffers[i]));
        ok(device.write_buffer(buffers[i], 0U, std::as_bytes(std::span(wrote[i])), &error));
    }
    TextureDesc desc; desc.width = 8U; desc.height = 8U; desc.usage = TextureUsage::Sampled | TextureUsage::CopyDestination | TextureUsage::CopySource; desc.initialState = ResourceState::ShaderRead; desc.debugName = "batched";
    const TextureHandle texture = device.create_texture(desc, &error); ok(static_cast<bool>(texture));
    std::array<std::uint8_t, 8U * 8U * 4U> picture{}; for (std::size_t k = 0; k < picture.size(); ++k) picture[k] = static_cast<std::uint8_t>(k);
    ok(device.write_texture(texture, 0U, 0U, std::as_bytes(std::span(picture)), 32U, &error));
    const BufferHandle gone = device.create_buffer({64U, BufferUsage::CopyDestination, MemoryDomain::DeviceLocal, "gone", ResourceState::ShaderRead}, &error); ok(static_cast<bool>(gone));
    ok(device.write_buffer(gone, 0U, std::as_bytes(std::span(picture).first(64U)), &error) && device.destroy_buffer(gone, &error));
    ok(device.end_uploads(&error) && device.end_uploads(&error));
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        std::vector<std::uint8_t> back(sizes[i]); ok(device.read_buffer(buffers[i], 0U, std::as_writable_bytes(std::span(back)), &error)); require(back == wrote[i], "a batched buffer upload arrived wrong");
        ok(device.destroy_buffer(buffers[i], &error));
    }
    std::array<std::uint8_t, 8U * 8U * 4U> seen{}; ok(device.read_texture(texture, 0U, 0U, std::as_writable_bytes(std::span(seen)), 32U, &error)); require(seen == picture, "a batched texture upload arrived wrong");
    ok(device.destroy_texture(texture, &error));
}
}

int main() {
    try {
        using namespace dve;
        using namespace dve::rhi;
        VulkanDevice device;
        if (device.status() != DeviceStatus::Ready) {
            if (std::getenv("DVE_REQUIRE_VULKAN") != nullptr)
                throw std::runtime_error(std::string("required Vulkan device unavailable: ") +
                                         std::string(device.device_loss_reason()));
            return dve::testing::skip(std::string("Vulkan buffer test: ") + std::string(device.device_loss_reason()));
        }
        require(device.capabilities().backend == Backend::Vulkan, "wrong backend identity");
        // Presentation is a real capability since the swapchain work; the surface-less device
        // created here must still not own any swapchain.
        require(device.swapchain_image_count(SwapchainHandle{}) == 0U, "offscreen Vulkan device reports a swapchain");

        std::string error;
        const BufferHandle upload = device.create_buffer({
            64U, BufferUsage::CopySource | BufferUsage::Storage,
            MemoryDomain::Upload, "Vulkan upload"}, &error);
        const BufferHandle deviceLocal = device.create_buffer({
            64U, BufferUsage::CopySource | BufferUsage::CopyDestination | BufferUsage::Storage,
            MemoryDomain::DeviceLocal, "Vulkan device local"}, &error);
        const BufferHandle readback = device.create_buffer({
            64U, BufferUsage::CopyDestination | BufferUsage::Storage,
            MemoryDomain::Readback, "Vulkan readback"}, &error);
        require(static_cast<bool>(upload) && static_cast<bool>(deviceLocal) &&
                static_cast<bool>(readback), error.c_str());

        std::array<std::byte, 32> source{};
        for (std::size_t i = 0; i < source.size(); ++i)
            source[i] = static_cast<std::byte>((i * 11U + 5U) & 0xFFU);
        require(device.write_buffer(upload, 0U, source, &error), error.c_str());

        const CommandListHandle commands = device.begin_commands(QueueKind::Copy,
                                                                  "Vulkan copy contract", &error);
        require(static_cast<bool>(commands), error.c_str());
        require(device.begin_debug_label(commands, "copy", &error), error.c_str());
        require(device.copy_buffer(commands, upload, 0U, deviceLocal, 0U, source.size(), &error),
                error.c_str());
        require(device.begin_debug_label(commands, "between copies", &error), error.c_str());
        require(device.end_debug_label(commands, &error), error.c_str());
        require(device.copy_buffer(commands, deviceLocal, 0U, readback, 0U, source.size(), &error),
                error.c_str());
        require(device.end_debug_label(commands, &error), error.c_str());
        const FenceHandle fence = device.submit(commands, &error);
        require(fence && device.fence_complete(fence), error.c_str());

        std::array<std::byte, 32> destination{};
        require(device.read_buffer(readback, 0U, destination, &error), error.c_str());
        require(destination == source, "Vulkan GPU copy/readback differs from source bytes");

        require(device.destroy_buffer(upload, &error), error.c_str());
        require(device.destroy_buffer(deviceLocal, &error), error.c_str());
        require(device.destroy_buffer(readback, &error), error.c_str());

        VoxelObject object(116U);
        object.fill_brick({0, 0, 0}, 4U);
        object.set_voxel({8, 1, 0}, 9U);
        PackedBrickmapScene scene;
        scene.rebuild(object);
        require(scene.validate_against(object), "Vulkan test scene is invalid");
        {
            render::PackedBrickmapRhiMirror mirror(device);
            require(mirror.upload(scene, &error), error.c_str());
            require(mirror.readback_matches(scene, &error), error.c_str());
        }

        check_overlap(device);
        check_batched_uploads(device);
        require(!device.validation_enabled() || device.validation_error_count() == 0U, "the Vulkan validation layer reported errors");

        const DeviceStatistics stats = device.statistics();
        require(stats.buffersCreated == stats.buffersDestroyed,
                "Vulkan exposed buffer lifetime is unbalanced");
        require(stats.copiesExecuted >= 2U, "Vulkan copy commands were not executed");
        std::cout << "Vulkan buffer publication tests passed\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "Vulkan buffer publication tests failed: " << exception.what() << '\n';
        return 1;
    }
}

