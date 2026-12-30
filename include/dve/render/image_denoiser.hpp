#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

#include "dve/types.hpp"

namespace dve::render {

// Removes the grain of ray-traced pictures with Open Image Denoise 3 (Apache-2.0): either Intel's
// upstream SYCL alpha or the cross-vendor oidn3-vulkan port (see docs/IMAGE_DENOISER.md).
// The library is not part of DVE and nothing links to it: it is looked up when a denoiser is
// created, first in `folder`, then in the folder named by the environment variable DVE_OIDN_DIR,
// then in "oidn" beside the program. Without it create() fails with a reason and callers go on
// without. Optional environment variables: DVE_OIDN_DEVICE (auto|vulkan|sycl|cpu|cuda|hip|metal|d3d12),
// DVE_OIDN_FAST_MODE (1 to allow Vulkan fast mode), and DVE_OIDN_FLOAT16 (1 to allow FP16 input).

// One picture, all images width x height, row by row from the top, in linear light.
struct DenoiseImages {
    std::uint32_t width{}, height{};
    std::span<const Float3> color;  // the grainy picture
    std::span<const Float3> albedo; // colour of the first surface without light on it, 0..1; 1 for glass
    std::span<const Float3> normal; // of the first surface, -1..1; zero where nothing was hit
};

// One frame of a sequence. The camera should be moved by a different fraction of a pixel each frame.
struct DenoiseFrame {
    std::uint32_t width{}, height{};             // of what was drawn
    std::uint32_t outputWidth{}, outputHeight{}; // 1 to 3 times as large, the same factor both ways
    std::span<const Float3> color;
    std::span<const Float3> diffuseAlbedo;
    std::span<const Float3> specularAlbedo;      // share of the light reflected towards the camera, by angle and roughness
    std::span<const Float3> normal;
    std::span<const float> roughness;            // 0..1, not squared
    std::span<const float> depth;                // metres along the view direction; infinity where nothing was hit
    std::span<const Float3> motion;              // pixels to where the point was in the last frame (x right, y down), and its depth then minus now
    float jitterX{}, jitterY{};                  // of this frame, in pixels, -0.5..0.5
    bool restart{};                              // forget the frames before (a cut)
};

// Opaque handles for sharing an existing Vulkan device with oidn3-vulkan (no <vulkan/vulkan.h> dependency).
struct VulkanSharedDevice {
    void* instance{};
    void* physicalDevice{};
    void* device{};
    void* internalQueue{};
    std::uint32_t queueFamilyIndex{};
    bool fastMode{};
    bool float16{};
};

// Native VkBuffer handles (created with shaderDeviceAddress + transferSrc + transferDst) for
// zero-copy GPU denoising via oidnNewSharedBufferFromVulkan + oidnExecuteVulkanFilterAsync.
struct VulkanSharedSpatialIo {
    std::uint32_t width{};
    std::uint32_t height{};
    void* colorBuffer{};
    void* albedoBuffer{};
    void* normalBuffer{};
    void* outputBuffer{};
    std::size_t bufferBytes{}; // width * height * 3 * sizeof(float)
};

class ImageDenoiser {
public:
    // Null with a reason when the library is missing, is not version 3, or has no device to run on.
    [[nodiscard]] static std::unique_ptr<ImageDenoiser> create(const std::filesystem::path& folder = {}, std::string* error = nullptr);
    // Creates a denoiser bound to an existing Vulkan 1.2+ device (with bufferDeviceAddress enabled)
    // via oidn3-vulkan's oidnNewVulkanDevice. Returns null with a reason when unsupported or missing.
    [[nodiscard]] static std::unique_ptr<ImageDenoiser> create_vulkan(
        const VulkanSharedDevice& vk, const std::filesystem::path& folder = {}, std::string* error = nullptr);
    ~ImageDenoiser();
    ImageDenoiser(const ImageDenoiser&) = delete;
    ImageDenoiser& operator=(const ImageDenoiser&) = delete;

    [[nodiscard]] const std::string& version() const noexcept;
    // `exposure` scales the picture for the network only, so that 1 is a normal bright white; 0 = found automatically.
    [[nodiscard]] bool denoise(const DenoiseImages& images, std::span<Float3> output, float exposure = 0.0F, std::string* error = nullptr);
    // Frames of one sequence in order; what earlier frames showed is kept inside.
    [[nodiscard]] bool denoise(const DenoiseFrame& frame, std::span<Float3> output, float exposure = 0.0F, std::string* error = nullptr);
    // Optional oidn3-vulkan async command-buffer execution hook (oidnExecuteVulkanFilterAsync).
    // Only valid on a create_vulkan() denoiser after a denoise() call prepared the filter;
    // the caller owns barriers around the recorded work and must finish it before releasing
    // or recommitting the filter. Returns false cleanly when unsupported.
    [[nodiscard]] bool is_shared_vulkan() const noexcept;
    [[nodiscard]] bool has_vulkan_async() const noexcept;
    [[nodiscard]] bool has_vulkan_shared_buffer() const noexcept;
    [[nodiscard]] bool execute_vulkan_async(void* vkCommandBuffer, bool temporal = false, std::string* error = nullptr);
    // Imports caller-owned Vulkan device-address buffers and commits an RTViewportSpatialDenoise
    // filter for zero-copy GPU execution via execute_vulkan_shared_async().
    [[nodiscard]] bool prepare_vulkan_shared_spatial(const VulkanSharedSpatialIo& io, float exposure = 1.0F,
                                                     std::string* error = nullptr);
    [[nodiscard]] bool execute_vulkan_shared_async(void* vkCommandBuffer, std::string* error = nullptr);
    [[nodiscard]] double last_milliseconds() const noexcept; // of the filter itself, without the copying

private:
    struct Impl;
    explicit ImageDenoiser(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace dve::render
