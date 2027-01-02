#pragma once

#include <memory>
#include <filesystem>
#include <functional>
#include <vector>
#include <cstdint>

#include "dve/rhi/device.hpp"

namespace dve::rhi {

// Vulkan 1.0 graphics/compute backend: buffer and texture transfer, color/depth targets,
// shader modules, render passes, descriptor binding, compute, timestamps, and window
// presentation (VK_KHR_swapchain on Win32, Xlib, Wayland, Metal and headless surfaces).
//
// Environment:
//   DVE_VULKAN_VALIDATION=1   enable VK_LAYER_KHRONOS_validation when installed; messages are
//                             printed to stderr and counted (validation_*_count()).
//   DVE_VULKAN_ADAPTER=text   pick the adapter whose name contains `text` (case-insensitive);
//                             otherwise discrete > integrated > virtual > CPU.
//   DVE_PSO_CACHE_FILE=path   persistent driver pipeline cache (default constructor).
// Durations measure actual vkCreate*Pipelines driver calls, not shader compilation,
// GPU execution or disk-cache hits. Cache-load success means validated seed accepted,
// not that any individual PSO was a hit.
struct VulkanPipelineCacheStats {
    bool cacheAvailable{}, diskSeedAccepted{}, diskSaveSucceeded{};
    std::uint64_t diskSeedBytes{}, diskSavedBytes{};
    std::uint64_t graphicsAttempts{}, computeAttempts{};
    std::uint64_t graphicsTotalNanoseconds{}, computeTotalNanoseconds{};
    std::uint64_t graphicsMaxNanoseconds{}, computeMaxNanoseconds{};
};

// Opaque native Vulkan handles for interop (e.g. oidn3-vulkan async denoising) without
// pulling <vulkan/vulkan.h> into public DVE headers.
struct VulkanNativeHandles {
    void* instance{};
    void* physicalDevice{};
    void* device{};
    void* queue{};
    std::uint32_t queueFamily{};
    // Optional exclusive compute queue (distinct compute family, or queue index 1 of queueFamily
    // when available). Safe to hand to oidnNewVulkanDevice as its internal queue.
    void* computeQueue{};
    std::uint32_t computeQueueFamily{};
    bool dedicatedComputeQueue{};
    std::uint32_t apiVersion{};
    bool bufferDeviceAddress{};
};

struct VulkanNativeTexture {
    void* image{};
    void* imageView{};
    int vkFormat{};
    std::uint32_t width{};
    std::uint32_t height{};
};

// Called synchronously during creation. Interop providers may request extensions
// and patch the writable VkPhysicalDeviceFeatures2 chain before vkCreateDevice.
// Extension strings and added structures must survive the constructor.
struct VulkanRequirements {
    virtual ~VulkanRequirements() = default;
    virtual bool instance_requirements(std::uint32_t& minimumApi, std::vector<const char*>& extensions,
                                       std::string& error) = 0;
    virtual bool device_requirements(void* instance, void* physicalDevice, void*& features,
                                    std::vector<const char*>& extensions, std::string& error) = 0;
};

class VulkanDevice final : public IDevice {
public:
    VulkanDevice();
    // Empty path = in-memory cache only. Nonempty path opts into validated
    // persistent cache; DVE_PSO_CACHE_FILE provides the default constructor's path.
    explicit VulkanDevice(std::filesystem::path pipelineCacheFile);
    VulkanDevice(std::filesystem::path pipelineCacheFile, VulkanRequirements& requirements);
    [[nodiscard]] VulkanNativeHandles native_handles() const noexcept;
    // Creates a buffer with VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT and memory allocated
    // with VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT for interop (e.g. oidnNewSharedBufferFromVulkan).
    [[nodiscard]] BufferHandle create_device_address_buffer(const BufferDesc&, std::string* = nullptr);
    [[nodiscard]] void* native_buffer(BufferHandle) const noexcept;
    [[nodiscard]] bool native_texture(TextureHandle, TextureViewHandle, VulkanNativeTexture& out) const noexcept;
    bool record_native_callback(CommandListHandle, std::function<void(void* vkCommandBuffer)> callback,
                                std::string* = nullptr);
    [[nodiscard]] VulkanPipelineCacheStats pipeline_cache_stats() const noexcept;
    void begin_uploads() noexcept override;
    bool end_uploads(std::string* error) override;
    [[nodiscard]] bool flush_pipeline_cache() noexcept;
    // Validation-layer messages seen since creation (0 when the layer is off).
    [[nodiscard]] bool validation_enabled() const noexcept;
    [[nodiscard]] std::uint64_t validation_warning_count() const noexcept;
    [[nodiscard]] std::uint64_t validation_error_count() const noexcept;
    ~VulkanDevice() override;
    VulkanDevice(const VulkanDevice&) = delete;
    VulkanDevice& operator=(const VulkanDevice&) = delete;

    [[nodiscard]] const DeviceCapabilities& capabilities() const noexcept override;
    [[nodiscard]] TextureFormatCapabilities texture_format_capabilities(
        TextureFormat format) const noexcept override;
    [[nodiscard]] DeviceStatistics statistics() const noexcept override;
    [[nodiscard]] DeviceStatus status() const noexcept override;
    [[nodiscard]] std::string_view device_loss_reason() const noexcept override;

    [[nodiscard]] BufferHandle create_buffer(const BufferDesc&, std::string* = nullptr) override;
    bool destroy_buffer(BufferHandle, std::string* = nullptr) override;
    bool write_buffer(BufferHandle, std::size_t, std::span<const std::byte>, std::string* = nullptr) override;
    // Dedicated coherent output only. Caller guarantees no later writes to this buffer.
    bool read_completed_buffer(BufferHandle, FenceHandle, std::span<std::byte>);
    bool read_buffer(BufferHandle, std::size_t, std::span<std::byte>, std::string* = nullptr) override;
    bool write_texture(TextureHandle, std::uint32_t, std::uint32_t, std::span<const std::byte>,
                       std::size_t, std::string* = nullptr) override;
    bool read_texture(TextureHandle, std::uint32_t, std::uint32_t, std::span<std::byte>,
                      std::size_t, std::string* = nullptr) override;

    [[nodiscard]] TextureHandle create_texture(const TextureDesc&, std::string* = nullptr) override;
    bool destroy_texture(TextureHandle, std::string* = nullptr) override;
    [[nodiscard]] TextureViewHandle create_texture_view(const TextureViewDesc&, std::string* = nullptr) override;
    bool destroy_texture_view(TextureViewHandle, std::string* = nullptr) override;
    [[nodiscard]] SamplerHandle create_sampler(const SamplerDesc&, std::string* = nullptr) override;
    bool destroy_sampler(SamplerHandle, std::string* = nullptr) override;
    [[nodiscard]] RayStructureHandle create_ray_shape(const RayShapeDesc&, std::string* = nullptr) override;
    [[nodiscard]] RayStructureHandle create_ray_scene(std::span<const RayInstance>, std::string* = nullptr) override;
    bool destroy_ray_structure(RayStructureHandle, std::string* = nullptr) override;

    [[nodiscard]] SwapchainHandle create_swapchain(const SwapchainDesc&, std::string* = nullptr) override;
    bool destroy_swapchain(SwapchainHandle, std::string* = nullptr) override;
    bool resize_swapchain(SwapchainHandle, std::uint32_t, std::uint32_t, std::string* = nullptr) override;
    [[nodiscard]] std::uint32_t swapchain_image_count(SwapchainHandle) const noexcept override;
    [[nodiscard]] TextureFormat swapchain_format(SwapchainHandle) const noexcept override;
    [[nodiscard]] bool swapchain_size(SwapchainHandle, std::uint32_t&, std::uint32_t&) const noexcept override;
    [[nodiscard]] AcquiredSwapchainImage acquire_next_image(SwapchainHandle, std::string* = nullptr) override;
    [[nodiscard]] PresentResult present(SwapchainHandle, FenceHandle, std::string* = nullptr) override;

    [[nodiscard]] BindGroupLayoutHandle create_bind_group_layout(
        const BindGroupLayoutDesc&, std::string* = nullptr) override;
    bool destroy_bind_group_layout(BindGroupLayoutHandle, std::string* = nullptr) override;
    [[nodiscard]] BindGroupHandle create_bind_group(
        const BindGroupDesc&, std::string* = nullptr) override;
    bool destroy_bind_group(BindGroupHandle, std::string* = nullptr) override;

    [[nodiscard]] ComputePipelineHandle create_compute_pipeline(const ComputePipelineDesc&, std::string* = nullptr) override;
    bool destroy_compute_pipeline(ComputePipelineHandle, std::string* = nullptr) override;
    [[nodiscard]] GraphicsPipelineHandle create_graphics_pipeline(const GraphicsPipelineDesc&,
                                                                   std::string* = nullptr) override;
    void build_pipelines_in_background(bool on) noexcept override;
    [[nodiscard]] GraphicsPipelineHandle create_graphics_pipeline_async(const GraphicsPipelineDesc&,
                                                                         std::string* = nullptr) override;
    [[nodiscard]] PipelineBuildState graphics_pipeline_state(GraphicsPipelineHandle, std::string* = nullptr) override;
    [[nodiscard]] PipelineBuildState wait_graphics_pipeline(GraphicsPipelineHandle, std::string* = nullptr) override;
    bool destroy_graphics_pipeline(GraphicsPipelineHandle, std::string* = nullptr) override;

    [[nodiscard]] CommandListHandle begin_commands(QueueKind, std::string_view, std::string* = nullptr) override;
    bool copy_buffer(CommandListHandle, BufferHandle, std::size_t, BufferHandle, std::size_t,
                     std::size_t, std::string* = nullptr) override;
    bool transition_buffer(CommandListHandle, BufferHandle, ResourceState, ResourceState,
                           std::string* = nullptr) override;
    bool transition_texture(CommandListHandle, TextureHandle, ResourceState, ResourceState,
                            std::string* = nullptr) override;
    bool dispatch(CommandListHandle, ComputePipelineHandle, std::uint32_t, std::uint32_t,
                  std::uint32_t, std::string* = nullptr) override;
    bool begin_render_pass(CommandListHandle, const RenderPassDesc&, std::string* = nullptr) override;
    bool end_render_pass(CommandListHandle, std::string* = nullptr) override;
    bool bind_graphics_pipeline(CommandListHandle, GraphicsPipelineHandle,
                                std::string* = nullptr) override;
    bool set_viewport(CommandListHandle, const Viewport&, std::string* = nullptr) override;
    bool set_scissor(CommandListHandle, const ScissorRect&, std::string* = nullptr) override;
    bool clear_depth_region(CommandListHandle, float, const ScissorRect&,
                            std::string* = nullptr) override;
    bool bind_vertex_buffer(CommandListHandle, std::uint32_t, BufferHandle, std::size_t,
                            std::uint32_t, std::string* = nullptr) override;
    bool bind_index_buffer(CommandListHandle, BufferHandle, std::size_t, IndexFormat,
                           std::string* = nullptr) override;
    bool bind_compute_bind_group(CommandListHandle, std::uint32_t, BindGroupHandle,
                                 std::string* = nullptr) override;
    bool bind_graphics_bind_group(CommandListHandle, std::uint32_t, BindGroupHandle,
                                  std::string* = nullptr) override;
    bool draw_indexed(CommandListHandle, std::uint32_t, std::uint32_t, std::uint32_t,
                      std::int32_t, std::uint32_t, std::string* = nullptr) override;
    bool draw_indexed_indirect_count(CommandListHandle, BufferHandle, std::size_t,
        BufferHandle, std::size_t, std::uint32_t, std::uint32_t, std::string* = nullptr) override;
    bool begin_debug_label(CommandListHandle, std::string_view, std::string* = nullptr) override;
    bool end_debug_label(CommandListHandle, std::string* = nullptr) override;

    [[nodiscard]] TimestampQueryPoolHandle create_timestamp_query_pool(std::uint32_t,
        std::string_view, std::string* = nullptr) override;
    bool destroy_timestamp_query_pool(TimestampQueryPoolHandle, std::string* = nullptr) override;
    bool write_timestamp(CommandListHandle, TimestampQueryPoolHandle, std::uint32_t,
                         std::string* = nullptr) override;
    bool resolve_timestamps(TimestampQueryPoolHandle, std::uint32_t, std::span<std::uint64_t>,
                            std::string* = nullptr) override;
    // Poll only after the producing fence has completed. An earlier use of a
    // recycled query slot may still appear available before the reset runs.
    bool poll_timestamps(FenceHandle producer, TimestampQueryPoolHandle pool, std::uint32_t first,
                         std::span<std::uint64_t> destination, bool& ready, std::string* error = nullptr);

    [[nodiscard]] FenceHandle submit(CommandListHandle, std::string* = nullptr) override;
    [[nodiscard]] bool fence_complete(FenceHandle) const noexcept override;
    bool wait(FenceHandle, std::string* = nullptr) override;
    void wait_idle() noexcept override;
    bool set_overlap(bool on) override;
    void begin_frame() noexcept override;
    void before_reuse() noexcept override;

private:
    struct Impl;
    [[nodiscard]] GraphicsPipelineHandle create_graphics_pipeline_impl(const GraphicsPipelineDesc&, bool async, std::string*);
    std::unique_ptr<Impl> impl_;
};

} // namespace dve::rhi
