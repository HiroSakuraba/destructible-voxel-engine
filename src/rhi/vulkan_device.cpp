#include "dve/rhi/vulkan_device.hpp"

#include "vulkan_loader_api.hpp"
#include "vulkan_ray_api.hpp"
#include "dve/rhi/pipeline_cache_file.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// The Windows SDK aliases its DeviceCapabilities API name to a W-suffixed symbol.
// Keep the RHI type visible in this translation unit.
#ifdef DeviceCapabilities
#undef DeviceCapabilities
#endif
#else
#include <dlfcn.h>
#endif

namespace dve::rhi {
namespace {

bool environment_flag(const char* name) noexcept {
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0' && std::strcmp(value, "0") != 0;
}

std::string environment_text(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
}

// DVE_PSO_TIMES=1 prints how long the driver took to translate each shader
void note_build_time(const std::string& name, std::uint64_t nanoseconds) {
    static const bool wanted = environment_flag("DVE_PSO_TIMES");
    if (wanted) std::fprintf(stderr, "pipeline %.3f s: %s\n", static_cast<double>(nanoseconds) * 1.0e-9, name.c_str());
}

struct ValidationCounters {
    std::atomic<std::uint64_t> warnings{};
    std::atomic<std::uint64_t> errors{};
};

#if defined(_WIN32)
#define DVE_VK_CALLBACK __stdcall
#else
#define DVE_VK_CALLBACK
#endif
vk::Bool32 DVE_VK_CALLBACK validation_callback(vk::Flags severity, vk::Flags,
    const vk::DebugUtilsMessengerCallbackDataEXT* data, void* user) {
    auto* counters = static_cast<ValidationCounters*>(user);
    const bool isError = (severity & vk::DebugUtilsMessageSeverityErrorBitEXT) != 0U;
    if (counters) (isError ? counters->errors : counters->warnings).fetch_add(1U);
    std::fprintf(stderr, "[dve vulkan %s] %s\n", isError ? "error" : "warning",
                 data && data->pMessage ? data->pMessage : "(no message)");
    return 0U;
}
#undef DVE_VK_CALLBACK

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) error->assign(message.begin(), message.end());
}

std::string result_message(vk::Result result) {
    switch (result) {
    case vk::Success: return "success";
    case vk::NotReady: return "not ready";
    case vk::Timeout: return "timeout";
    case vk::ErrorOutOfHostMemory: return "out of host memory";
    case vk::ErrorOutOfDeviceMemory: return "out of device memory";
    case vk::ErrorInitializationFailed: return "initialization failed";
    case vk::ErrorDeviceLost: return "device lost";
    case vk::ErrorIncompatibleDriver: return "incompatible driver";
    default: return "Vulkan result " + std::to_string(result);
    }
}

template <class T>
T function_pointer(void* address) noexcept {
    static_assert(std::is_pointer_v<T>);
    T result{};
    static_assert(sizeof(result) == sizeof(address));
    std::memcpy(&result, &address, sizeof(result));
    return result;
}

template <class T>
T function_pointer(vk::VoidFunction address) noexcept {
    return reinterpret_cast<T>(address);
}

void* open_vulkan_loader() noexcept {
#if defined(_WIN32)
    return reinterpret_cast<void*>(LoadLibraryA("vulkan-1.dll"));
#elif defined(__APPLE__)
    if (void* loader = dlopen("libvulkan.1.dylib", RTLD_NOW | RTLD_LOCAL)) return loader;
    if (void* loader = dlopen("libMoltenVK.dylib", RTLD_NOW | RTLD_LOCAL)) return loader;
    return nullptr;
#else
    return dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
}

void close_vulkan_loader(void* loader) noexcept {
    if (!loader) return;
#if defined(_WIN32)
    FreeLibrary(reinterpret_cast<HMODULE>(loader));
#else
    dlclose(loader);
#endif
}

void* loader_symbol(void* loader, const char* name) noexcept {
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(loader), name));
#else
    return dlsym(loader, name);
#endif
}

bool range_fits(std::size_t offset, std::size_t bytes, std::size_t capacity) noexcept {
    return offset <= capacity && bytes <= capacity - offset;
}

std::vector<TextureFormat> resolved_color_formats(const GraphicsPipelineDesc& desc) {
    if (!desc.colorFormats.empty()) return desc.colorFormats;
    if (desc.colorFormat) return {*desc.colorFormat};
    return {};
}

template <class Slot>
std::uint32_t allocate_slot(std::vector<Slot>& slots) {
    for (std::uint32_t index = 0; index < slots.size(); ++index)
        if (!slots[index].alive) return index;
    slots.emplace_back();
    return static_cast<std::uint32_t>(slots.size() - 1U);
}

template <class Slot>
void retire_slot(Slot& slot) noexcept {
    slot.alive = false;
    slot.generation = slot.generation == std::numeric_limits<std::uint32_t>::max()
                          ? 1U : slot.generation + 1U;
}

vk::BufferUsageFlags vulkan_buffer_usage(BufferUsage usage) noexcept {
    vk::BufferUsageFlags result = vk::BufferUsageTransferSourceBit |
                                  vk::BufferUsageTransferDestinationBit;
    if (has_usage(usage, BufferUsage::Storage)) result |= vk::BufferUsageStorageBufferBit;
    if (has_usage(usage, BufferUsage::Constant)) result |= vk::BufferUsageUniformBufferBit;
    if (has_usage(usage, BufferUsage::Vertex)) result |= vk::BufferUsageVertexBufferBit;
    if (has_usage(usage, BufferUsage::Index)) result |= vk::BufferUsageIndexBufferBit;
    if (has_usage(usage, BufferUsage::Indirect)) result |= vk::BufferUsageIndirectBufferBit;
    return result;
}

vk::Format vulkan_format(TextureFormat format) noexcept {
    switch (format) {
    case TextureFormat::RGBA8Unorm: return vk::FormatR8G8B8A8Unorm;
    case TextureFormat::RGBA8Srgb: return vk::FormatR8G8B8A8Srgb;
    case TextureFormat::BGRA8Unorm: return vk::FormatB8G8R8A8Unorm;
    case TextureFormat::R32Uint: return vk::FormatR32Uint;
    case TextureFormat::R32Sint: return vk::FormatR32Sint;
    case TextureFormat::RGBA32Float: return vk::FormatR32G32B32A32Sfloat;
    case TextureFormat::RGBA32Sint: return vk::FormatR32G32B32A32Sint;
    case TextureFormat::RGBA16Float: return vk::FormatR16G16B16A16Sfloat;
    case TextureFormat::RG16Uint: return vk::FormatR16G16Uint;
    case TextureFormat::RG16Float: return vk::FormatR16G16Sfloat;
    case TextureFormat::BC1RGBAUnorm: return vk::FormatBc1RgbaUnormBlock;
    case TextureFormat::BC1RGBASrgb: return vk::FormatBc1RgbaSrgbBlock;
    case TextureFormat::BC3RGBAUnorm: return vk::FormatBc3UnormBlock;
    case TextureFormat::BC3RGBASrgb: return vk::FormatBc3SrgbBlock;
    case TextureFormat::BC5RGUnorm: return vk::FormatBc5UnormBlock;
    case TextureFormat::BC4RUnorm: return vk::FormatBc4UnormBlock;
    case TextureFormat::BC6HRGBUfloat: return vk::FormatBc6hUfloatBlock;
    case TextureFormat::BC6HRGBSfloat: return vk::FormatBc6hSfloatBlock;
    case TextureFormat::BC7RGBAUnorm: return vk::FormatBc7UnormBlock;
    case TextureFormat::BC7RGBASrgb: return vk::FormatBc7SrgbBlock;
    case TextureFormat::ETC2RGBUnorm: return vk::FormatEtc2R8G8B8UnormBlock;
    case TextureFormat::ETC2RGBSrgb: return vk::FormatEtc2R8G8B8SrgbBlock;
    case TextureFormat::ETC2RGBAUnorm: return vk::FormatEtc2R8G8B8A8UnormBlock;
    case TextureFormat::ETC2RGBASrgb: return vk::FormatEtc2R8G8B8A8SrgbBlock;
    case TextureFormat::EACR11Unorm: return vk::FormatEacR11UnormBlock;
    case TextureFormat::EACRG11Unorm: return vk::FormatEacR11G11UnormBlock;
    case TextureFormat::ASTC4x4RGBAUnorm: return vk::FormatAstc4x4UnormBlock;
    case TextureFormat::ASTC4x4RGBASrgb: return vk::FormatAstc4x4SrgbBlock;
    case TextureFormat::ASTC6x6RGBAUnorm: return vk::FormatAstc6x6UnormBlock;
    case TextureFormat::ASTC6x6RGBASrgb: return vk::FormatAstc6x6SrgbBlock;
    case TextureFormat::ASTC8x8RGBAUnorm: return vk::FormatAstc8x8UnormBlock;
    case TextureFormat::ASTC8x8RGBASrgb: return vk::FormatAstc8x8SrgbBlock;
    case TextureFormat::D32Float: return vk::FormatD32Sfloat;
    case TextureFormat::D32FloatS8Uint: return vk::FormatD32SfloatS8Uint;
    }
    return vk::FormatR8G8B8A8Unorm;
}

vk::Format vulkan_vertex_format(VertexFormat format) noexcept {
    switch (format) {
        case VertexFormat::Float2: return vk::FormatR32G32Sfloat;
        case VertexFormat::Float3: return vk::FormatR32G32B32Sfloat;
        case VertexFormat::Float4: return vk::FormatR32G32B32A32Sfloat;
    }
    return vk::FormatR32G32Sfloat;
}

vk::ImageUsageFlags vulkan_image_usage(TextureUsage usage) noexcept {
    vk::ImageUsageFlags result{};
    if (has_usage(usage, TextureUsage::CopySource)) result |= vk::ImageUsageTransferSourceBit;
    if (has_usage(usage, TextureUsage::CopyDestination)) result |= vk::ImageUsageTransferDestinationBit;
    if (has_usage(usage, TextureUsage::Sampled)) result |= vk::ImageUsageSampledBit;
    if (has_usage(usage, TextureUsage::Storage)) result |= vk::ImageUsageStorageBit;
    if (has_usage(usage, TextureUsage::RenderTarget) || has_usage(usage, TextureUsage::Present))
        result |= vk::ImageUsageColorAttachmentBit;
    if (has_usage(usage, TextureUsage::DepthStencil)) result |= vk::ImageUsageDepthStencilAttachmentBit;
    return result;
}

vk::ImageLayout vulkan_image_layout(ResourceState state) noexcept {
    switch (state) {
    case ResourceState::Undefined: return vk::ImageLayoutUndefined;
    case ResourceState::CopySource: return vk::ImageLayoutTransferSourceOptimal;
    case ResourceState::CopyDestination: return vk::ImageLayoutTransferDestinationOptimal;
    case ResourceState::ShaderRead: return vk::ImageLayoutShaderReadOnlyOptimal;
    case ResourceState::ShaderWrite: return vk::ImageLayoutGeneral;
    case ResourceState::RenderTarget: return vk::ImageLayoutColorAttachmentOptimal;
    case ResourceState::DepthWrite: return vk::ImageLayoutDepthStencilAttachmentOptimal;
    case ResourceState::Present: return vk::ImageLayoutPresentSource;
    }
    return vk::ImageLayoutGeneral;
}

vk::ImageAspectFlags image_aspect(TextureFormat format) noexcept {
    return is_depth_format(format) ? vk::ImageAspectDepthBit : vk::ImageAspectColorBit; // of a depth and stencil image: the depth
}

vk::ImageAspectFlags barrier_aspect(TextureFormat format) noexcept {
    return format == TextureFormat::D32FloatS8Uint ? vk::ImageAspectDepthBit | vk::ImageAspectStencilBit : image_aspect(format);
}

std::int32_t vulkan_stencil(StencilOp op) noexcept {
    switch (op) {
    case StencilOp::Keep: return 0;
    case StencilOp::Zero: return 1;
    case StencilOp::Replace: return 2;
    case StencilOp::Invert: return 5;
    case StencilOp::IncrementWrap: return 6;
    case StencilOp::DecrementWrap: return 7;
    }
    return 0;
}

std::size_t texture_pixel_bytes(TextureFormat format) noexcept {
    if (is_block_compressed(format)) return 0U;
    switch (format) {
    case TextureFormat::RGBA32Float:
    case TextureFormat::RGBA32Sint: return 16U;
    case TextureFormat::RGBA16Float: return 8U;
    case TextureFormat::RG16Float:
    case TextureFormat::RG16Uint: return 4U;
    case TextureFormat::BC1RGBAUnorm:
    case TextureFormat::BC1RGBASrgb:
    case TextureFormat::BC3RGBAUnorm:
    case TextureFormat::BC3RGBASrgb:
    case TextureFormat::BC5RGUnorm: return 0U;
    case TextureFormat::BC4RUnorm:
    case TextureFormat::BC6HRGBUfloat:
    case TextureFormat::BC6HRGBSfloat:
    case TextureFormat::BC7RGBAUnorm:
    case TextureFormat::BC7RGBASrgb:
    case TextureFormat::ETC2RGBUnorm:
    case TextureFormat::ETC2RGBSrgb:
    case TextureFormat::ETC2RGBAUnorm:
    case TextureFormat::ETC2RGBASrgb:
    case TextureFormat::EACR11Unorm:
    case TextureFormat::EACRG11Unorm:
    case TextureFormat::ASTC4x4RGBAUnorm:
    case TextureFormat::ASTC4x4RGBASrgb:
    case TextureFormat::ASTC6x6RGBAUnorm:
    case TextureFormat::ASTC6x6RGBASrgb:
    case TextureFormat::ASTC8x8RGBAUnorm:
    case TextureFormat::ASTC8x8RGBASrgb: return 0U;
    case TextureFormat::RGBA8Unorm:
    case TextureFormat::RGBA8Srgb:
    case TextureFormat::BGRA8Unorm:
    case TextureFormat::R32Uint:
    case TextureFormat::R32Sint:
    case TextureFormat::D32Float:
    case TextureFormat::D32FloatS8Uint:
        return 4U;
    }
    return 4U;
}
std::uint32_t mip_dimension(std::uint32_t value, std::uint32_t mip) noexcept {
    return std::max(1U, value >> mip);
}

struct StageAccess {
    vk::PipelineStageFlags stage{vk::PipelineStageAllCommandsBit};
    vk::AccessFlags access{vk::AccessMemoryReadBit | vk::AccessMemoryWriteBit};
};

StageAccess stage_access(ResourceState state) noexcept {
    switch (state) {
    case ResourceState::Undefined: return {vk::PipelineStageTopOfPipeBit, 0U};
    case ResourceState::CopySource: return {vk::PipelineStageTransferBit, vk::AccessTransferReadBit};
    case ResourceState::CopyDestination: return {vk::PipelineStageTransferBit, vk::AccessTransferWriteBit};
    case ResourceState::ShaderRead: return {vk::PipelineStageVertexShaderBit | vk::PipelineStageFragmentShaderBit | vk::PipelineStageComputeShaderBit, vk::AccessShaderReadBit};
    case ResourceState::ShaderWrite: return {vk::PipelineStageComputeShaderBit, vk::AccessShaderWriteBit};
    case ResourceState::RenderTarget: return {vk::PipelineStageColorAttachmentOutputBit, vk::AccessColorAttachmentWriteBit};
    case ResourceState::DepthWrite: return {vk::PipelineStageEarlyFragmentTestsBit | vk::PipelineStageLateFragmentTestsBit, vk::AccessDepthStencilAttachmentReadBit | vk::AccessDepthStencilAttachmentWriteBit};
    case ResourceState::Present: return {vk::PipelineStageBottomOfPipeBit, vk::AccessMemoryReadBit};
    }
    return {};
}

vk::CullModeFlags vulkan_cull_mode(CullMode mode) noexcept {
    switch (mode) {
    case CullMode::Disabled: return vk::CullModeNone;
    case CullMode::FrontFaces: return vk::CullModeFrontBit;
    case CullMode::BackFaces: return vk::CullModeBackBit;
    }
    return vk::CullModeBackBit;
}

vk::FrontFace vulkan_front_face(FrontFace face) noexcept {
    return face == FrontFace::Clockwise ? vk::FrontFaceClockwise : vk::FrontFaceCounterClockwise;
}

vk::CompareOp vulkan_compare(CompareOp compare) noexcept {
    switch (compare) {
    case CompareOp::NeverPass: return vk::CompareNever;
    case CompareOp::Less: return vk::CompareLess;
    case CompareOp::LessEqual: return vk::CompareLessOrEqual;
    case CompareOp::Equal: return vk::CompareEqual;
    case CompareOp::GreaterEqual: return vk::CompareGreaterOrEqual;
    case CompareOp::Greater: return vk::CompareGreater;
    case CompareOp::AlwaysPass: return vk::CompareAlways;
    }
    return vk::CompareLessOrEqual;
}

vk::IndexType vulkan_index_type(IndexFormat format) noexcept {
    return format == IndexFormat::Uint16 ? vk::IndexTypeUint16 : vk::IndexTypeUint32;
}

vk::Filter vulkan_filter(FilterMode filter) noexcept {
    return filter == FilterMode::Nearest ? vk::FilterNearest : vk::FilterLinear;
}

vk::SamplerMipmapMode vulkan_mipmap_filter(MipmapFilterMode filter) noexcept {
    return filter == MipmapFilterMode::Nearest
        ? vk::SamplerMipmapModeNearest : vk::SamplerMipmapModeLinear;
}

vk::SamplerAddressMode vulkan_address_mode(AddressMode mode) noexcept {
    switch (mode) {
    case AddressMode::Repeat: return vk::SamplerAddressModeRepeat;
    case AddressMode::MirroredRepeat: return vk::SamplerAddressModeMirroredRepeat;
    case AddressMode::ClampToEdge: return vk::SamplerAddressModeClampToEdge;
    }
    return vk::SamplerAddressModeRepeat;
}

vk::ImageViewType vulkan_view_type(const TextureDesc& texture,
                                   TextureViewDimension dimension) noexcept {
    if (dimension == TextureViewDimension::Automatic) {
        if (texture.dimension == TextureDimension::Texture3D) return vk::ImageViewType3D;
        if (texture.dimension == TextureDimension::TextureCube) return vk::ImageViewTypeCube;
        return texture.arrayLayers > 1U ? vk::ImageViewType2DArray : vk::ImageViewType2D;
    }
    switch (dimension) {
    case TextureViewDimension::Texture2D: return vk::ImageViewType2D;
    case TextureViewDimension::Texture2DArray: return vk::ImageViewType2DArray;
    case TextureViewDimension::Texture3D: return vk::ImageViewType3D;
    case TextureViewDimension::TextureCube: return vk::ImageViewTypeCube;
    case TextureViewDimension::Automatic: break;
    }
    return vk::ImageViewType2D;
}


vk::ShaderStageFlags vulkan_shader_stages(ShaderStage stages) noexcept {
    vk::ShaderStageFlags result{};
    if (has_stage(stages, ShaderStage::Compute)) result |= vk::ShaderStageComputeBit;
    if (has_stage(stages, ShaderStage::Vertex)) result |= vk::ShaderStageVertexBit;
    if (has_stage(stages, ShaderStage::Fragment)) result |= vk::ShaderStageFragmentBit;
    return result;
}

vk::DescriptorType vulkan_descriptor_type(BindingType type) noexcept {
    switch (type) {
    case BindingType::UniformBuffer: return vk::DescriptorTypeUniformBuffer;
    case BindingType::StorageBufferReadOnly:
    case BindingType::StorageBufferReadWrite: return vk::DescriptorTypeStorageBuffer;
    case BindingType::SampledTexture: return vk::DescriptorTypeCombinedImageSampler;
    case BindingType::SampledImage: return vk::DescriptorTypeSampledImage;
    case BindingType::Sampler: return vk::DescriptorTypeSampler;
    case BindingType::StorageTexture: return vk::DescriptorTypeStorageImage;
    case BindingType::RayScene: return vk::DescriptorTypeAccelerationStructure;
    }
    return vk::DescriptorTypeStorageBuffer;
}

bool valid_spirv(std::span<const std::byte> bytecode) noexcept {
    if (bytecode.size() < 20U || bytecode.size() % sizeof(std::uint32_t) != 0U) return false;
    std::uint32_t magic{};
    std::memcpy(&magic, bytecode.data(), sizeof(magic));
    return magic == 0x07230203U;
}

} // namespace

struct VulkanDevice::Impl {
    struct Functions {
        vk::GetInstanceProcAddr getInstanceProcAddr{};
        vk::GetDeviceProcAddr getDeviceProcAddr{};
        vk::PFN_CreateInstance createInstance{};
        vk::PFN_EnumerateInstanceExtensionProperties enumerateInstanceExtensionProperties{};
        vk::PFN_CmdBeginDebugUtilsLabelEXT cmdBeginDebugUtilsLabel{};
        vk::PFN_CmdEndDebugUtilsLabelEXT cmdEndDebugUtilsLabel{};
        vk::PFN_DestroyInstance destroyInstance{};
        vk::PFN_EnumeratePhysicalDevices enumeratePhysicalDevices{};
        vk::PFN_GetPhysicalDeviceProperties getPhysicalDeviceProperties{};
        vk::PFN_GetPhysicalDeviceFeatures getPhysicalDeviceFeatures{};
        vk::PFN_GetPhysicalDeviceQueueFamilyProperties getQueueFamilyProperties{};
        vk::PFN_GetPhysicalDeviceMemoryProperties getMemoryProperties{};
        vk::PFN_GetPhysicalDeviceFormatProperties getFormatProperties{};
        vk::PFN_CreateDevice createDevice{};
        vk::PFN_DestroyDevice destroyDevice{};
        vk::PFN_GetDeviceQueue getDeviceQueue{};
        vk::PFN_CreateCommandPool createCommandPool{};
        vk::PFN_DestroyCommandPool destroyCommandPool{};
        vk::PFN_CreateBuffer createBuffer{};
        vk::PFN_DestroyBuffer destroyBuffer{};
        vk::PFN_GetBufferMemoryRequirements getBufferMemoryRequirements{};
        vk::PFN_AllocateMemory allocateMemory{};
        vk::PFN_FreeMemory freeMemory{};
        vk::PFN_BindBufferMemory bindBufferMemory{};
        vk::PFN_MapMemory mapMemory{};
        vk::PFN_UnmapMemory unmapMemory{};
        vk::PFN_AllocateCommandBuffers allocateCommandBuffers{};
        vk::PFN_FreeCommandBuffers freeCommandBuffers{};
        vk::PFN_BeginCommandBuffer beginCommandBuffer{};
        vk::PFN_EndCommandBuffer endCommandBuffer{};
        vk::PFN_CmdCopyBuffer cmdCopyBuffer{};
        vk::PFN_CmdCopyBufferToImage cmdCopyBufferToImage{};
        vk::PFN_CmdCopyImageToBuffer cmdCopyImageToBuffer{};
        vk::PFN_CmdPipelineBarrier cmdPipelineBarrier{};
        vk::PFN_CreateImage createImage{};
        vk::PFN_DestroyImage destroyImage{};
        vk::PFN_GetImageMemoryRequirements getImageMemoryRequirements{};
        vk::PFN_BindImageMemory bindImageMemory{};
        vk::PFN_CreateImageView createImageView{};
        vk::PFN_DestroyImageView destroyImageView{};
        vk::PFN_CreateSampler createSampler{};
        vk::PFN_DestroySampler destroySampler{};
        vk::PFN_CreateShaderModule createShaderModule{};
        vk::PFN_DestroyShaderModule destroyShaderModule{};
        vk::PFN_CreateRenderPass createRenderPass{};
        vk::PFN_DestroyRenderPass destroyRenderPass{};
        vk::PFN_CreateFramebuffer createFramebuffer{};
        vk::PFN_DestroyFramebuffer destroyFramebuffer{};
        vk::PFN_CreateDescriptorSetLayout createDescriptorSetLayout{};
        vk::PFN_DestroyDescriptorSetLayout destroyDescriptorSetLayout{};
        vk::PFN_CreateDescriptorPool createDescriptorPool{};
        vk::PFN_DestroyDescriptorPool destroyDescriptorPool{};
        vk::PFN_AllocateDescriptorSets allocateDescriptorSets{};
        vk::PFN_FreeDescriptorSets freeDescriptorSets{};
        vk::PFN_UpdateDescriptorSets updateDescriptorSets{};
        vk::PFN_CreatePipelineLayout createPipelineLayout{};
        vk::PFN_DestroyPipelineLayout destroyPipelineLayout{};
        vk::PFN_CreatePipelineCache createPipelineCache{};
        vk::PFN_DestroyPipelineCache destroyPipelineCache{};
        vk::PFN_GetPipelineCacheData getPipelineCacheData{};
        vk::PFN_CreateGraphicsPipelines createGraphicsPipelines{};
        vk::PFN_CreateComputePipelines createComputePipelines{};
        vk::PFN_DestroyPipeline destroyPipeline{};
        vk::PFN_CmdBeginRenderPass cmdBeginRenderPass{};
        vk::PFN_CmdEndRenderPass cmdEndRenderPass{};
        vk::PFN_CmdBindPipeline cmdBindPipeline{};
        vk::PFN_CmdBindDescriptorSets cmdBindDescriptorSets{};
        vk::PFN_CmdDispatch cmdDispatch{};
        vk::PFN_CmdSetViewport cmdSetViewport{};
        vk::PFN_CmdSetScissor cmdSetScissor{};
        vk::PFN_CmdClearAttachments cmdClearAttachments{};
        vk::PFN_CmdBindVertexBuffers cmdBindVertexBuffers{};
        vk::PFN_CmdBindIndexBuffer cmdBindIndexBuffer{};
        vk::PFN_CmdDrawIndexed cmdDrawIndexed{};
        vk::PFN_CmdDrawIndexedIndirectCount cmdDrawIndexedIndirectCount{};
        vk::PFN_CreateQueryPool createQueryPool{};
        vk::PFN_DestroyQueryPool destroyQueryPool{};
        vk::PFN_CmdResetQueryPool cmdResetQueryPool{};
        vk::PFN_CmdWriteTimestamp cmdWriteTimestamp{};
        vk::PFN_GetQueryPoolResults getQueryPoolResults{};
        vk::PFN_CreateFence createFence{};
        vk::PFN_DestroyFence destroyFence{};
        vk::PFN_GetFenceStatus getFenceStatus{};
        vk::PFN_CreateSemaphore createSemaphore{};
        vk::PFN_DestroySemaphore destroySemaphore{};
        vk::PFN_QueueSubmit queueSubmit{};
        vk::PFN_WaitForFences waitForFences{};
        vk::PFN_DeviceWaitIdle deviceWaitIdle{};
        vk::PFN_ResetFences resetFences{};
        // Presentation and diagnostics: all optional, loaded only when their extension is on.
        vk::PFN_EnumerateInstanceLayerProperties enumerateInstanceLayerProperties{};
        vk::PFN_EnumerateDeviceExtensionProperties enumerateDeviceExtensionProperties{};
        vk::PFN_DestroySurfaceKHR destroySurface{};
        vk::PFN_GetPhysicalDeviceSurfaceSupportKHR getSurfaceSupport{};
        vk::PFN_GetPhysicalDeviceSurfaceCapabilitiesKHR getSurfaceCapabilities{};
        vk::PFN_GetPhysicalDeviceSurfaceFormatsKHR getSurfaceFormats{};
        vk::PFN_GetPhysicalDeviceSurfacePresentModesKHR getSurfacePresentModes{};
        vk::PFN_CreateWin32SurfaceKHR createWin32Surface{};
        vk::PFN_CreateXlibSurfaceKHR createXlibSurface{};
        vk::PFN_CreateWaylandSurfaceKHR createWaylandSurface{};
        vk::PFN_CreateMetalSurfaceEXT createMetalSurface{};
        vk::PFN_CreateHeadlessSurfaceEXT createHeadlessSurface{};
        vk::PFN_CreateSwapchainKHR createSwapchain{};
        vk::PFN_DestroySwapchainKHR destroySwapchain{};
        vk::PFN_GetSwapchainImagesKHR getSwapchainImages{};
        vk::PFN_AcquireNextImageKHR acquireNextImage{};
        vk::PFN_QueuePresentKHR queuePresent{};
        vk::PFN_CreateDebugUtilsMessengerEXT createDebugMessenger{};
        vk::PFN_DestroyDebugUtilsMessengerEXT destroyDebugMessenger{};
        vk::PFN_SetDebugUtilsObjectNameEXT setObjectName{};
    } fn;

    struct BufferSlot {
        std::uint32_t generation{1};
        bool alive{};
        BufferDesc desc;
        ResourceState state{ResourceState::Undefined};
        vk::Buffer buffer{};
        vk::DeviceMemory memory{};
        vk::DeviceSize allocationBytes{};
        vk::MemoryPropertyFlags memoryProperties{};
        std::uint64_t madeAfter{}; // the last submission when it was made
    };
    struct TextureSlot {
        std::uint32_t generation{1};
        bool alive{};
        TextureDesc desc;
        ResourceState state{ResourceState::Undefined};
        vk::Image image{};
        vk::DeviceMemory memory{};
        vk::DeviceSize allocationBytes{};
        // Image belongs to a VkSwapchainKHR: never destroyed or freed through the texture API.
        bool swapchainOwned{};
        // Cached 2D attachment view reused across render passes (destroyed on texture/swapchain teardown).
        vk::ImageView attachmentView{};
    };
    struct TextureViewSlot {
        std::uint32_t generation{1};
        bool alive{};
        TextureViewDesc desc;
        vk::ImageView view{};
    };
    struct SamplerSlot {
        std::uint32_t generation{1};
        bool alive{};
        SamplerDesc desc;
        vk::Sampler sampler{};
    };
    struct BindGroupLayoutSlot {
        std::uint32_t generation{1};
        bool alive{};
        BindGroupLayoutDesc desc;
        vk::DescriptorSetLayout layout{};
    };
    struct BindGroupSlot {
        std::uint32_t generation{1};
        bool alive{};
        BindGroupDesc desc;
        vk::DescriptorPool pool{};
        vk::DescriptorSet set{};
        bool pooled{};
    };
    struct RenderPassKey {
        std::uint32_t colorCount{};
        std::array<TextureFormat, 4> colorFormats{};
        std::array<bool, 4> clearColors{};
        bool hasDepth{};
        TextureFormat depthFormat{};
        bool clearDepth{};
        friend auto operator<=>(const RenderPassKey&, const RenderPassKey&) = default;
    };
    struct FramebufferKey {
        vk::RenderPass renderPass{};
        std::uint32_t viewCount{};
        std::array<vk::ImageView, 5> views{};
        std::uint32_t width{};
        std::uint32_t height{};
        friend auto operator<=>(const FramebufferKey&, const FramebufferKey&) = default;
    };
    struct ComputePipelineSlot {
        std::uint32_t generation{1};
        bool alive{};
        ComputePipelineDesc desc;
        vk::Pipeline pipeline{};
        vk::PipelineLayout layout{};
    };
    struct GraphicsBuildResult {
        vk::Result result{};
        vk::Pipeline pipeline{};
        std::uint64_t nanoseconds{};
    };
    struct GraphicsPipelineSlot {
        std::uint32_t generation{1};
        bool alive{};
        GraphicsPipelineDesc desc;
        vk::Pipeline pipeline{};
        vk::PipelineLayout layout{};
        vk::RenderPass compatibleRenderPass{};
        // While the driver still compiles on another thread (create_graphics_pipeline_async)
        std::future<GraphicsBuildResult> building;
        vk::ShaderModule buildingVertex{}, buildingFragment{};
        bool waitAtSubmit{}; // build_pipelines_in_background()
    };
    struct TimestampPoolSlot {
        std::uint32_t generation{1};
        bool alive{};
        std::uint32_t count{};
        std::string debugName;
        vk::QueryPool pool{};
    };
    struct CopyCommand {
        BufferHandle source;
        std::size_t sourceOffset{};
        BufferHandle destination;
        std::size_t destinationOffset{};
        std::size_t bytes{};
    };
    struct BarrierCommand {
        BufferHandle buffer;
        ResourceState before{ResourceState::Undefined};
        ResourceState after{ResourceState::Undefined};
    };
    struct TextureBarrierCommand { TextureHandle texture; ResourceState before; ResourceState after; };
    struct BeginRenderPassCommand { RenderPassDesc desc; };
    struct EndRenderPassCommand {};
    struct BindPipelineCommand { GraphicsPipelineHandle pipeline; };
    struct BindComputeGroupCommand { std::uint32_t index{}; BindGroupHandle group; };
    struct BindGraphicsGroupCommand { std::uint32_t index{}; BindGroupHandle group; };
    struct DispatchCommand { ComputePipelineHandle pipeline; std::uint32_t groupsX{}; std::uint32_t groupsY{}; std::uint32_t groupsZ{}; };
    struct ViewportCommand { Viewport viewport; };
    struct ScissorCommand { ScissorRect scissor; };
    struct ClearDepthRegionCommand { float depth{}; ScissorRect region; };
    struct VertexBufferCommand { BufferHandle buffer; std::size_t offset; };
    struct IndexBufferCommand { BufferHandle buffer; std::size_t offset; IndexFormat format; };
    struct IndirectCommand {
        BufferHandle args, count;
        std::size_t argOffset, countOffset;
        std::uint32_t limit, stride;
    };
    struct DrawIndexedCommand { std::uint32_t indexCount; std::uint32_t instanceCount; std::uint32_t firstIndex; std::int32_t vertexOffset; std::uint32_t firstInstance; };
    struct TimestampCommand { TimestampQueryPoolHandle pool; std::uint32_t index{}; };
    struct DebugLabelCommand { std::string label; bool end{}; };
    struct NativeCallbackCommand { std::function<void(void*)> callback; };
    using RecordedCommand = std::variant<CopyCommand, BarrierCommand, TextureBarrierCommand,
        BeginRenderPassCommand, EndRenderPassCommand, BindPipelineCommand, BindComputeGroupCommand,
        BindGraphicsGroupCommand, DispatchCommand, ViewportCommand, ScissorCommand,
        ClearDepthRegionCommand, VertexBufferCommand, IndexBufferCommand,
        DrawIndexedCommand, IndirectCommand, TimestampCommand, DebugLabelCommand, NativeCallbackCommand>;
    struct CommandSlot {
        std::uint32_t generation{1};
        bool alive{};
        QueueKind queue{QueueKind::Graphics};
        std::string debugName;
        std::vector<RecordedCommand> commands;
        std::uint32_t debugDepth{};
        bool renderPassOpen{};
        GraphicsPipelineHandle graphicsPipeline{};
        BufferHandle vertexBuffer{};
        std::uint32_t vertexStride{};
        BufferHandle indexBuffer{};
        IndexFormat indexFormat{IndexFormat::Uint32};
        std::size_t indexOffset{};
        bool viewportSet{};
        bool scissorSet{};
        bool activeDepthAttachment{};
        std::uint32_t activePassWidth{};
        std::uint32_t activePassHeight{};
        std::vector<TextureFormat> activeColorFormats;
        std::optional<TextureFormat> activeDepthFormat{};
        std::vector<BindGroupHandle> computeBindGroups;
        std::vector<BindGroupHandle> graphicsBindGroups;
    };
    struct SwapchainSlot {
        std::uint32_t generation{1};
        bool alive{};
        SwapchainDesc desc;
        vk::SurfaceKHR surface{};
        vk::SwapchainKHR swapchain{};
        vk::Fence acquireFence{};
        std::vector<TextureHandle> images;
        std::vector<vk::Semaphore> drawn; // one for each image, with overlap only
        TextureFormat format{TextureFormat::BGRA8Unorm};
        std::uint32_t width{};
        std::uint32_t height{};
        bool acquired{};
        std::uint32_t acquiredIndex{};
    };
    struct RawBuffer {
        vk::Buffer buffer{};
        vk::DeviceMemory memory{};
        vk::DeviceSize bytes{};
        vk::MemoryPropertyFlags properties{};
    };

    struct RaySlot { std::uint32_t generation{1}; bool alive{}, scene{}; vk::AccelerationStructure structure{}; RawBuffer memory; vk::DeviceAddress address{}; std::size_t bytes{}; };
    struct RayFunctions {
        vk::PFN_GetBufferDeviceAddress address{}; vk::PFN_CreateAccelerationStructure create{}; vk::PFN_DestroyAccelerationStructure destroy{};
        vk::PFN_GetAccelerationStructureBuildSizes sizes{}; vk::PFN_GetAccelerationStructureDeviceAddress structureAddress{}; vk::PFN_CmdBuildAccelerationStructures build{};
    } rays;
    std::vector<RaySlot> rayStructures; vk::DeviceSize rayScratchAlignment{256U};

    void* loader{};
    vk::Instance instance{};
    vk::PhysicalDevice physicalDevice{};
    vk::Device device{};
    vk::PipelineCache pipelineCache{};
    std::filesystem::path pipelineCacheFile;
    pso::Identity cacheIdentity{};
    VulkanPipelineCacheStats cacheStats{};
    // Compiles running on other threads, which are adding to the cache meanwhile. The cache is
    // only read back for saving once none are: reading it under a compile can miss what that
    // compile made, or be refused for want of room. A save that is due waits for that moment.
    std::atomic<std::uint32_t> pipelineBuildsInFlight{};
    bool pipelineCacheSaveWanted{}; // a long compile finished since the last save
    std::size_t pipelineCacheSavedBytes{}; // what was last written, to not write it again
    std::uint64_t pipelineCacheSavedChecksum{};
    vk::Queue queue{};
    vk::Queue computeQueue{};
    vk::CommandPool commandPool{};
    std::uint32_t queueFamily{};
    std::uint32_t computeQueueFamily{};
    std::uint32_t computeQueueIndex{};
    bool hasDedicatedComputeQueue{};
    std::uint32_t timestampValidBits{};
    vk::PhysicalDeviceMemoryProperties memoryProperties{};
    DeviceCapabilities capabilities{};
    bool samplerAnisotropyEnabled{};
    bool bufferDeviceAddressEnabled{};
    bool bcCompressionEnabled{}, etcCompressionEnabled{}, astcCompressionEnabled{};
    bool debugUtilsLabels{};
    DeviceStatistics statistics{};
    const bool traceWaits = environment_flag("DVE_FRAME_TRACE");
    DeviceStatus status{DeviceStatus::Lost};
    std::string reason{"Vulkan backend has not initialized"};
    std::vector<BufferSlot> buffers;
    std::vector<TextureSlot> textures;
    std::vector<TextureViewSlot> textureViews;
    std::vector<SamplerSlot> samplers;
    std::vector<BindGroupLayoutSlot> bindGroupLayouts;
    std::vector<BindGroupSlot> bindGroups;
    std::vector<ComputePipelineSlot> computePipelines;
    std::vector<GraphicsPipelineSlot> graphicsPipelines;
    std::vector<TimestampPoolSlot> timestampPools;
    std::vector<CommandSlot> commandLists;
    std::vector<SwapchainSlot> swapchains;
    // Instance/device extensions actually enabled (each is optional).
    bool surfaceExtension{}, win32SurfaceExtension{}, xlibSurfaceExtension{},
         waylandSurfaceExtension{}, metalSurfaceExtension{}, headlessSurfaceExtension{},
         swapchainExtension{}, validationLayer{};
    vk::DebugUtilsMessengerEXT messenger{};
    ValidationCounters validationCounters;
    std::uint32_t requestedApiVersion{vk::ApiVersion10};
    std::uint64_t nextFence{1U};
    std::uint64_t completedFence{};

    explicit Impl(std::filesystem::path path, VulkanRequirements* requirements=nullptr) : pipelineCacheFile(std::move(path)) {
        capabilities.backend = Backend::Vulkan;
        capabilities.adapterName = "Vulkan 1.0 offscreen graphics device";
        capabilities.presentation = false;
        capabilities.timestampQueries = false;
        capabilities.timestampValidBits = 0U;
        initialize(requirements);
    }

    ~Impl() { shutdown(); }

    template <class T>
    bool load_global(T& destination, const char* name) {
        const vk::VoidFunction address = fn.getInstanceProcAddr(nullptr, name);
        destination = function_pointer<T>(address);
        if (!destination) reason = std::string("Vulkan loader is missing ") + name;
        return destination != nullptr;
    }

    template <class T>
    bool load_instance(T& destination, const char* name) {
        const vk::VoidFunction address = fn.getInstanceProcAddr(instance, name);
        destination = function_pointer<T>(address);
        if (!destination) reason = std::string("Vulkan instance is missing ") + name;
        return destination != nullptr;
    }

    template <class T>
    bool load_device(T& destination, const char* name) {
        const vk::VoidFunction address = fn.getDeviceProcAddr(device, name);
        destination = function_pointer<T>(address);
        if (!destination) reason = std::string("Vulkan device is missing ") + name;
        return destination != nullptr;
    }

    bool check(vk::Result result, std::string_view operation, std::string* error = nullptr) {
        if (result == vk::Success) return true;
        reason = std::string(operation) + " failed: " + result_message(result);
        if (result == vk::ErrorDeviceLost) status = DeviceStatus::Lost;
        set_error(error, reason);
        return false;
    }

    [[nodiscard]] GraphicsBuildResult build_graphics_pipeline(const GraphicsPipelineDesc& desc, vk::ShaderModule vertex,
        vk::ShaderModule fragment, vk::PipelineLayout layout, vk::RenderPass compatible) const;
    void count_graphics_build(std::uint64_t nanoseconds) noexcept {
        ++cacheStats.graphicsAttempts;
        cacheStats.graphicsTotalNanoseconds += nanoseconds;
        cacheStats.graphicsMaxNanoseconds = std::max(cacheStats.graphicsMaxNanoseconds, nanoseconds);
    }
    bool buildInBackground{};
    // Takes over what the other thread made, waiting for it if need be
    bool finish_build(GraphicsPipelineSlot& slot, std::string* error) {
        const GraphicsBuildResult built = slot.building.get();
        if (slot.buildingFragment) fn.destroyShaderModule(device, slot.buildingFragment, nullptr);
        if (slot.buildingVertex) fn.destroyShaderModule(device, slot.buildingVertex, nullptr);
        slot.buildingFragment = {}; slot.buildingVertex = {};
        slot.pipeline = built.pipeline;
        count_graphics_build(built.nanoseconds);
        // What took long is written down as soon as no other shader is still being made, in
        // case the game is not left in the ordinary way. Reading the cache back while another
        // thread is still adding to it can lose exactly that work.
        if (built.result == vk::Success && built.nanoseconds > 2'000'000'000U)
            pipelineCacheSaveWanted = true;
        save_pipeline_cache_when_quiet();
        return check(built.result, "vkCreateGraphicsPipelines", error);
    }

    void initialize(VulkanRequirements* requirements) {
        loader = open_vulkan_loader();
        if (!loader) { reason = "Vulkan loader was not found"; return; }
        fn.getInstanceProcAddr = function_pointer<vk::GetInstanceProcAddr>(
            loader_symbol(loader, "vkGetInstanceProcAddr"));
        if (!fn.getInstanceProcAddr) { reason = "Vulkan loader does not export vkGetInstanceProcAddr"; return; }
        if (!load_global(fn.createInstance, "vkCreateInstance")) return;

        // Every instance extension is optional. VK_EXT_debug_utils carries command labels to a
        // GPU debugger (and the validation messenger); the surface extensions are enabled for
        // every window system the loader supports so a swapchain can be created later for
        // whichever window the host hands over. Absence is normal and never fatal.
        std::vector<std::string> availableExtensions;
        if (load_global(fn.enumerateInstanceExtensionProperties,
                        "vkEnumerateInstanceExtensionProperties")) {
            std::uint32_t extensionCount = 0U;
            if (fn.enumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr) ==
                    vk::Success && extensionCount > 0U) {
                std::vector<vk::ExtensionProperties> extensions(extensionCount);
                if (fn.enumerateInstanceExtensionProperties(
                        nullptr, &extensionCount, extensions.data()) == vk::Success) {
                    for (std::uint32_t index = 0U; index < extensionCount; ++index)
                        availableExtensions.emplace_back(extensions[index].extensionName);
                }
            }
        }
        const auto has_extension = [&](std::string_view name) {
            return std::find(availableExtensions.begin(), availableExtensions.end(), name) !=
                   availableExtensions.end();
        };
        std::vector<const char*> enabledExtensions;
        const bool debugUtilsAvailable = has_extension("VK_EXT_debug_utils");
        if (debugUtilsAvailable) enabledExtensions.push_back("VK_EXT_debug_utils");
        surfaceExtension = has_extension("VK_KHR_surface");
        if (surfaceExtension) {
            enabledExtensions.push_back("VK_KHR_surface");
            win32SurfaceExtension = has_extension("VK_KHR_win32_surface");
            xlibSurfaceExtension = has_extension("VK_KHR_xlib_surface");
            waylandSurfaceExtension = has_extension("VK_KHR_wayland_surface");
            metalSurfaceExtension = has_extension("VK_EXT_metal_surface");
            headlessSurfaceExtension = has_extension("VK_EXT_headless_surface");
            if (win32SurfaceExtension) enabledExtensions.push_back("VK_KHR_win32_surface");
            if (xlibSurfaceExtension) enabledExtensions.push_back("VK_KHR_xlib_surface");
            if (waylandSurfaceExtension) enabledExtensions.push_back("VK_KHR_wayland_surface");
            if (metalSurfaceExtension) enabledExtensions.push_back("VK_EXT_metal_surface");
            if (headlessSurfaceExtension) enabledExtensions.push_back("VK_EXT_headless_surface");
        }

        // DVE_VULKAN_VALIDATION=1 enables the Khronos validation layer when it is installed
        // (Vulkan SDK, distribution package). Messages go to stderr and are counted.
        std::vector<const char*> enabledLayers;
        if (environment_flag("DVE_VULKAN_VALIDATION") &&
            load_global(fn.enumerateInstanceLayerProperties, "vkEnumerateInstanceLayerProperties")) {
            std::uint32_t layerCount = 0U;
            if (fn.enumerateInstanceLayerProperties(&layerCount, nullptr) == vk::Success && layerCount > 0U) {
                std::vector<vk::LayerProperties> layers(layerCount);
                if (fn.enumerateInstanceLayerProperties(&layerCount, layers.data()) == vk::Success) {
                    for (std::uint32_t index = 0U; index < layerCount; ++index) {
                        if (std::strcmp(layers[index].layerName, "VK_LAYER_KHRONOS_validation") == 0) {
                            validationLayer = true;
                            enabledLayers.push_back("VK_LAYER_KHRONOS_validation");
                            break;
                        }
                    }
                }
            }
            if (!validationLayer)
                std::fprintf(stderr, "[dve vulkan] DVE_VULKAN_VALIDATION is set but VK_LAYER_KHRONOS_validation is not installed\n");
        }

        // DVE's shaders are compiled for the Vulkan 1.2 environment (dxc -fspv-target-env=vulkan1.2,
        // SPIR-V 1.5), which a Vulkan 1.0 instance may not consume. Ask for 1.2 whenever the loader
        // is 1.1+ (vkEnumerateInstanceVersion exists); 1.0 loaders keep the 1.0 instance.
        std::uint32_t minimumApi = vk::ApiVersion10;
        if (requirements && !requirements->instance_requirements(minimumApi, enabledExtensions, reason)) return;
        std::uint32_t apiVersion = vk::ApiVersion10;
        if (const auto enumerateVersion = function_pointer<vk::PFN_EnumerateInstanceVersion>(
                fn.getInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"))) {
            std::uint32_t loaderVersion = vk::ApiVersion10;
            if (enumerateVersion(&loaderVersion) == vk::Success && loaderVersion >= vk::ApiVersion12)
                apiVersion = std::min(loaderVersion, std::max(minimumApi, vk::ApiVersion12));
        }
        if (apiVersion < minimumApi) {
            reason = "Vulkan loader does not meet the requested interop API version";
            return;
        }
        requestedApiVersion = apiVersion;
        const vk::ApplicationInfo application{
            vk::StructureTypeApplicationInfo, nullptr, "DVE Vulkan graphics validation", 1U,
            "Destructible Voxel Engine", 13400U, apiVersion};
        const vk::InstanceCreateInfo createInfo{
            vk::StructureTypeInstanceCreateInfo, nullptr, 0U, &application,
            static_cast<std::uint32_t>(enabledLayers.size()),
            enabledLayers.empty() ? nullptr : enabledLayers.data(),
            static_cast<std::uint32_t>(enabledExtensions.size()),
            enabledExtensions.empty() ? nullptr : enabledExtensions.data()};
        if (!check(fn.createInstance(&createInfo, nullptr, &instance), "vkCreateInstance")) return;
        if (validationLayer && debugUtilsAvailable) {
            fn.createDebugMessenger = function_pointer<vk::PFN_CreateDebugUtilsMessengerEXT>(
                fn.getInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            fn.destroyDebugMessenger = function_pointer<vk::PFN_DestroyDebugUtilsMessengerEXT>(
                fn.getInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (fn.createDebugMessenger && fn.destroyDebugMessenger) {
                const vk::DebugUtilsMessengerCreateInfoEXT messengerInfo{
                    vk::StructureTypeDebugUtilsMessengerCreateInfoEXT, nullptr, 0U,
                    vk::DebugUtilsMessageSeverityWarningBitEXT | vk::DebugUtilsMessageSeverityErrorBitEXT,
                    vk::DebugUtilsMessageTypeGeneralBitEXT | vk::DebugUtilsMessageTypeValidationBitEXT |
                        vk::DebugUtilsMessageTypePerformanceBitEXT,
                    &validation_callback, &validationCounters};
                if (fn.createDebugMessenger(instance, &messengerInfo, nullptr, &messenger) != vk::Success)
                    messenger = {};
            }
        }
        if (surfaceExtension) {
            const auto instance_function = [&](auto& destination, const char* name) {
                destination = function_pointer<std::remove_reference_t<decltype(destination)>>(
                    fn.getInstanceProcAddr(instance, name));
            };
            instance_function(fn.destroySurface, "vkDestroySurfaceKHR");
            instance_function(fn.getSurfaceSupport, "vkGetPhysicalDeviceSurfaceSupportKHR");
            instance_function(fn.getSurfaceCapabilities, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
            instance_function(fn.getSurfaceFormats, "vkGetPhysicalDeviceSurfaceFormatsKHR");
            instance_function(fn.getSurfacePresentModes, "vkGetPhysicalDeviceSurfacePresentModesKHR");
            if (win32SurfaceExtension) instance_function(fn.createWin32Surface, "vkCreateWin32SurfaceKHR");
            if (xlibSurfaceExtension) instance_function(fn.createXlibSurface, "vkCreateXlibSurfaceKHR");
            if (waylandSurfaceExtension) instance_function(fn.createWaylandSurface, "vkCreateWaylandSurfaceKHR");
            if (metalSurfaceExtension) instance_function(fn.createMetalSurface, "vkCreateMetalSurfaceEXT");
            if (headlessSurfaceExtension) instance_function(fn.createHeadlessSurface, "vkCreateHeadlessSurfaceEXT");
            if (!fn.destroySurface || !fn.getSurfaceSupport || !fn.getSurfaceCapabilities ||
                !fn.getSurfaceFormats || !fn.getSurfacePresentModes)
                surfaceExtension = false;
        }

        if (!load_instance(fn.destroyInstance, "vkDestroyInstance") ||
            !load_instance(fn.enumeratePhysicalDevices, "vkEnumeratePhysicalDevices") ||
            !load_instance(fn.getPhysicalDeviceProperties, "vkGetPhysicalDeviceProperties") ||
            !load_instance(fn.getPhysicalDeviceFeatures, "vkGetPhysicalDeviceFeatures") ||
            !load_instance(fn.getQueueFamilyProperties, "vkGetPhysicalDeviceQueueFamilyProperties") ||
            !load_instance(fn.getMemoryProperties, "vkGetPhysicalDeviceMemoryProperties") ||
            !load_instance(fn.getFormatProperties, "vkGetPhysicalDeviceFormatProperties") ||
            !load_instance(fn.createDevice, "vkCreateDevice") ||
            !load_instance(fn.getDeviceProcAddr, "vkGetDeviceProcAddr")) return;

        std::uint32_t physicalCount{};
        if (!check(fn.enumeratePhysicalDevices(instance, &physicalCount, nullptr),
                   "vkEnumeratePhysicalDevices")) return;
        if (physicalCount == 0U) { reason = "Vulkan loader found no physical device"; return; }
        std::vector<vk::PhysicalDevice> devices(physicalCount);
        if (!check(fn.enumeratePhysicalDevices(instance, &physicalCount, devices.data()),
                   "vkEnumeratePhysicalDevices")) return;

        // Adapter choice: DVE_VULKAN_ADAPTER (case-insensitive substring of the device name)
        // wins; otherwise prefer discrete > integrated > virtual > CPU, so a machine with a
        // GPU never lands on a software rasterizer (llvmpipe/SwiftShader) by enumeration order.
        const auto lowercase = [](std::string text) {
            for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        };
        const std::string adapterFilter = lowercase(environment_text("DVE_VULKAN_ADAPTER"));
        const auto adapter_rank = [](std::int32_t type) {
            switch (type) {
            case vk::PhysicalDeviceTypeDiscreteGpu: return 4;
            case vk::PhysicalDeviceTypeIntegratedGpu: return 3;
            case vk::PhysicalDeviceTypeVirtualGpu: return 2;
            case vk::PhysicalDeviceTypeCpu: return 1;
            default: return 0;
            }
        };
        bool found{};
        int bestRank = -1;
        for (vk::PhysicalDevice candidate : devices) {
            vk::PhysicalDeviceProperties candidateProperties{};
            fn.getPhysicalDeviceProperties(candidate, &candidateProperties);
            int rank = adapter_rank(candidateProperties.deviceType);
            if (!adapterFilter.empty()) {
                if (lowercase(candidateProperties.deviceName).find(adapterFilter) == std::string::npos)
                    continue;
                rank += 100;
            }
            if (rank <= bestRank) continue;
            std::uint32_t familyCount{};
            fn.getQueueFamilyProperties(candidate, &familyCount, nullptr);
            std::vector<vk::QueueFamilyProperties> families(familyCount);
            fn.getQueueFamilyProperties(candidate, &familyCount, families.data());
            for (std::uint32_t family = 0; family < familyCount; ++family) {
                const vk::QueueFlags required = vk::QueueGraphicsBit | vk::QueueComputeBit | vk::QueueTransferBit;
                if (families[family].queueCount > 0U &&
                    (families[family].queueFlags & required) == required) {
                    physicalDevice = candidate;
                    queueFamily = family;
                    timestampValidBits = families[family].timestampValidBits;
                    hasDedicatedComputeQueue = false;
                    computeQueueFamily = family;
                    computeQueueIndex = 0U;
                    // Prefer a distinct compute-only family (best for oidn3-vulkan async queues).
                    for (std::uint32_t cf = 0; cf < familyCount; ++cf) {
                        if (cf != family && families[cf].queueCount > 0U &&
                            (families[cf].queueFlags & vk::QueueComputeBit) != 0U &&
                            (families[cf].queueFlags & vk::QueueGraphicsBit) == 0U) {
                            computeQueueFamily = cf;
                            computeQueueIndex = 0U;
                            hasDedicatedComputeQueue = true;
                            break;
                        }
                    }
                    // Otherwise use a second queue in the primary family when exposed.
                    if (!hasDedicatedComputeQueue && families[family].queueCount >= 2U) {
                        computeQueueFamily = family;
                        computeQueueIndex = 1U;
                        hasDedicatedComputeQueue = true;
                    }
                    found = true;
                    bestRank = rank;
                    break;
                }
            }
        }
        if (!found && !adapterFilter.empty()) {
            reason = "no Vulkan adapter matches DVE_VULKAN_ADAPTER='" + adapterFilter + "'"; return;
        }
        if (!found) { reason = "Vulkan device has no graphics, compute, and transfer queue"; return; }
        capabilities.queueFamilyIndex = queueFamily;
        vk::PhysicalDeviceProperties physicalProperties{};
        fn.getPhysicalDeviceProperties(physicalDevice, &physicalProperties);
        capabilities.adapterName = physicalProperties.deviceName[0] != '\0'
            ? std::string(physicalProperties.deviceName)
            : std::string("Unnamed Vulkan adapter");
        capabilities.vendorId = physicalProperties.vendorID;
        capabilities.deviceId = physicalProperties.deviceID;
        capabilities.driverVersion = physicalProperties.driverVersion;
        cacheIdentity={physicalProperties.vendorID, physicalProperties.deviceID,
                       physicalProperties.driverVersion, physicalProperties.apiVersion, {}};
        std::copy(std::begin(physicalProperties.pipelineCacheUUID),
                  std::end(physicalProperties.pipelineCacheUUID),cacheIdentity.uuid.begin());
        capabilities.apiVersion = physicalProperties.apiVersion;
        capabilities.nativeLimitsQueried = true;
        capabilities.maxTextureDimension2D = physicalProperties.limits.maxImageDimension2D;
        capabilities.maxSamplerAnisotropy = physicalProperties.limits.maxSamplerAnisotropy;
        capabilities.maxComputeInvocations = physicalProperties.limits.maxComputeWorkGroupInvocations;
        capabilities.maxComputeWorkgroupSizeX = physicalProperties.limits.maxComputeWorkGroupSize[0];
        capabilities.maxComputeWorkgroupSizeY = physicalProperties.limits.maxComputeWorkGroupSize[1];
        capabilities.maxComputeWorkgroupSizeZ = physicalProperties.limits.maxComputeWorkGroupSize[2];
        capabilities.minStorageBufferOffsetAlignment = static_cast<std::uint32_t>(
            std::min<vk::DeviceSize>(physicalProperties.limits.minStorageBufferOffsetAlignment,
                                     std::numeric_limits<std::uint32_t>::max()));
        capabilities.minUniformBufferOffsetAlignment = static_cast<std::uint32_t>(
            std::min<vk::DeviceSize>(physicalProperties.limits.minUniformBufferOffsetAlignment,
                                     std::numeric_limits<std::uint32_t>::max()));
        capabilities.timestampPeriodNanoseconds =
            static_cast<double>(physicalProperties.limits.timestampPeriod);
        switch (physicalProperties.deviceType) {
        case vk::PhysicalDeviceTypeIntegratedGpu:
            capabilities.adapterClass = AdapterClass::Integrated;
            break;
        case vk::PhysicalDeviceTypeDiscreteGpu:
            capabilities.adapterClass = AdapterClass::Discrete;
            break;
        case vk::PhysicalDeviceTypeVirtualGpu:
            capabilities.adapterClass = AdapterClass::Virtual;
            break;
        case vk::PhysicalDeviceTypeCpu:
            capabilities.adapterClass = AdapterClass::Cpu;
            capabilities.softwareAdapter = true;
            break;
        default:
            capabilities.adapterClass = AdapterClass::Unknown;
            break;
        }
        fn.getMemoryProperties(physicalDevice, &memoryProperties);
        for (std::uint32_t heap = 0U; heap < memoryProperties.memoryHeapCount; ++heap) {
            if ((memoryProperties.memoryHeaps[heap].flags & vk::MemoryHeapDeviceLocalBit) != 0U)
                capabilities.dedicatedVideoMemoryBytes += memoryProperties.memoryHeaps[heap].size;
        }

        // Anisotropic filtering needs the samplerAnisotropy feature enabled at
        // device creation; request it only when the adapter reports support
        // (a limit above 1x) so device creation cannot fail over an optional
        // quality feature.
        vk::PhysicalDeviceFeatures supportedFeatures{};
        fn.getPhysicalDeviceFeatures(physicalDevice, &supportedFeatures);
        vk::PhysicalDeviceFeatures enabledFeatures{};
        samplerAnisotropyEnabled = supportedFeatures.samplerAnisotropy != 0U &&
            capabilities.maxSamplerAnisotropy > 1.0F;
        if (samplerAnisotropyEnabled) enabledFeatures.samplerAnisotropy = 1U;
        capabilities.depthClamp = supportedFeatures.depthClamp != 0U; enabledFeatures.depthClamp = capabilities.depthClamp ? 1U : 0U;
        bcCompressionEnabled = supportedFeatures.textureCompressionBC != 0U;
        etcCompressionEnabled = supportedFeatures.textureCompressionETC2 != 0U;
        astcCompressionEnabled = supportedFeatures.textureCompressionASTC_LDR != 0U;
        enabledFeatures.textureCompressionBC = bcCompressionEnabled ? 1U : 0U;
        enabledFeatures.textureCompressionETC2 = etcCompressionEnabled ? 1U : 0U;
        enabledFeatures.textureCompressionASTC_LDR = astcCompressionEnabled ? 1U : 0U;

        const float priorities[2]{1.0F, 1.0F};
        std::vector<vk::DeviceQueueCreateInfo> queueInfos;
        if (hasDedicatedComputeQueue && computeQueueFamily == queueFamily) {
            queueInfos.push_back({vk::StructureTypeDeviceQueueCreateInfo, nullptr, 0U, queueFamily, 2U, priorities});
        } else {
            queueInfos.push_back({vk::StructureTypeDeviceQueueCreateInfo, nullptr, 0U, queueFamily, 1U, priorities});
            if (hasDedicatedComputeQueue) {
                queueInfos.push_back({vk::StructureTypeDeviceQueueCreateInfo, nullptr, 0U, computeQueueFamily, 1U, priorities});
            }
        }
        // VK_KHR_swapchain only when an instance surface extension is on and the adapter has it.
        std::vector<const char*> deviceExtensions;
        if (surfaceExtension) {
            fn.enumerateDeviceExtensionProperties = function_pointer<vk::PFN_EnumerateDeviceExtensionProperties>(
                fn.getInstanceProcAddr(instance, "vkEnumerateDeviceExtensionProperties"));
            std::uint32_t count = 0U;
            if (fn.enumerateDeviceExtensionProperties &&
                fn.enumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, nullptr) == vk::Success &&
                count > 0U) {
                std::vector<vk::ExtensionProperties> extensions(count);
                if (fn.enumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, extensions.data()) ==
                    vk::Success) {
                    for (std::uint32_t index = 0U; index < count; ++index)
                        if (std::strcmp(extensions[index].extensionName, "VK_KHR_swapchain") == 0)
                            swapchainExtension = true;
                }
            }
            if (swapchainExtension) deviceExtensions.push_back("VK_KHR_swapchain");
        }
        // Enable bufferDeviceAddress whenever Vulkan 1.2+ supports it (for ray queries and
        // interop such as oidn3-vulkan). Ray queries additionally require the KHR RT extensions.
        vk::RayQueryFeatures rayFeature{vk::StructureTypeRayQueryFeatures, nullptr, 0U};
        vk::AccelerationFeatures structureFeature{vk::StructureTypeAccelerationFeatures, &rayFeature, 0U, 0U, 0U, 0U, 0U};
        vk::Vulkan12Features core12{};
        core12.sType = vk::StructureTypeVulkan12Features;
        const char* rayWish = std::getenv("DVE_RAY_QUERIES");
        if (requestedApiVersion >= vk::ApiVersion12 && capabilities.apiVersion >= vk::ApiVersion12) {
            const auto list = function_pointer<vk::PFN_EnumerateDeviceExtensionProperties>(fn.getInstanceProcAddr(instance, "vkEnumerateDeviceExtensionProperties"));
            const auto features2 = function_pointer<vk::PFN_GetPhysicalDeviceFeatures2>(fn.getInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2"));
            const auto properties2 = function_pointer<vk::PFN_GetPhysicalDeviceProperties2>(fn.getInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2"));
            constexpr std::array<const char*, 3> wants{"VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations"}; std::uint32_t count = 0U, matched = 0U;
            if (!(rayWish != nullptr && std::strcmp(rayWish, "0") == 0) &&
                list && features2 && properties2 && list(physicalDevice, nullptr, &count, nullptr) == vk::Success && count > 0U) {
                std::vector<vk::ExtensionProperties> has(count);
                if (list(physicalDevice, nullptr, &count, has.data()) == vk::Success) for (const char* want : wants) if (std::any_of(has.begin(), has.end(), [&](const vk::ExtensionProperties& e) { return std::strcmp(e.extensionName, want) == 0; })) ++matched;
            }
            if (features2) {
                const bool queryRays = matched == wants.size();
                core12.pNext = queryRays ? &structureFeature : nullptr;
                vk::PhysicalDeviceFeatures2 asked{vk::StructureTypePhysicalDeviceFeatures2, &core12, {}};
                features2(physicalDevice, &asked);
                bufferDeviceAddressEnabled = core12.bufferDeviceAddress != 0U;
                capabilities.rayQueries = queryRays && rayFeature.rayQuery != 0U && structureFeature.accelerationStructure != 0U && bufferDeviceAddressEnabled;
                const bool indirect = core12.drawIndirectCount && supportedFeatures.multiDrawIndirect &&
                                      supportedFeatures.drawIndirectFirstInstance;
                // Querying returns every supported feature. Enable only those we consume.
                capabilities.shaderFloat16 = core12.shaderFloat16 != 0U;
                core12 = {};
                core12.shaderFloat16 = capabilities.shaderFloat16;
                core12.sType = vk::StructureTypeVulkan12Features;
                core12.bufferDeviceAddress = bufferDeviceAddressEnabled;
                core12.pNext = capabilities.rayQueries ? &structureFeature : nullptr;
                if (indirect) {
                    core12.drawIndirectCount = 1U;
                    enabledFeatures.multiDrawIndirect = enabledFeatures.drawIndirectFirstInstance = 1U;
                    capabilities.maxIndexedIndirectCount = physicalProperties.limits.maxDrawIndirectCount;
                }
                if (capabilities.rayQueries) {
                    rayFeature.rayQuery = structureFeature.accelerationStructure = 1U;
                    structureFeature.captureReplay = structureFeature.indirectBuild = structureFeature.hostCommands = structureFeature.updateAfterBind = 0U;
                    deviceExtensions.insert(deviceExtensions.end(), wants.begin(), wants.end());
                    vk::AccelerationProperties limits{}; limits.sType = vk::StructureTypeAccelerationProperties;
                    vk::PhysicalDeviceProperties2 all{}; all.sType = vk::StructureTypePhysicalDeviceProperties2; all.pNext = &limits; properties2(physicalDevice, &all); rayScratchAlignment = std::max<vk::DeviceSize>(limits.scratchAlignment, 1U);
                } else {
                    core12.pNext = nullptr;
                }
            }
        }
        void* chain=(bufferDeviceAddressEnabled || capabilities.maxIndexedIndirectCount || capabilities.shaderFloat16)
                    ? &core12 : nullptr;
        vk::PhysicalDeviceFeatures2 root{vk::StructureTypePhysicalDeviceFeatures2, chain, enabledFeatures};
        if (requirements) {
            if (capabilities.apiVersion < minimumApi) {
                reason = "Vulkan adapter does not meet the requested interop API version";
                return;
            }
            chain=&root;
            if (!requirements->device_requirements(instance, physicalDevice, chain, deviceExtensions, reason)) return;
        }
        const vk::DeviceCreateInfo deviceInfo{
            vk::StructureTypeDeviceCreateInfo, chain, 0U,
            static_cast<std::uint32_t>(queueInfos.size()), queueInfos.data(),
            0U, nullptr, static_cast<std::uint32_t>(deviceExtensions.size()),
            deviceExtensions.empty() ? nullptr : deviceExtensions.data(), requirements ? nullptr : &enabledFeatures};
        if (!check(fn.createDevice(physicalDevice, &deviceInfo, nullptr, &device),
                   "vkCreateDevice")) return;

        if (capabilities.rayQueries && !(load_device(rays.address, "vkGetBufferDeviceAddress") && load_device(rays.create, "vkCreateAccelerationStructureKHR") && load_device(rays.destroy, "vkDestroyAccelerationStructureKHR") &&
            load_device(rays.sizes, "vkGetAccelerationStructureBuildSizesKHR") && load_device(rays.structureAddress, "vkGetAccelerationStructureDeviceAddressKHR") && load_device(rays.build, "vkCmdBuildAccelerationStructuresKHR"))) return;
        if (!load_device(fn.destroyDevice, "vkDestroyDevice") ||
            !load_device(fn.getDeviceQueue, "vkGetDeviceQueue") ||
            !load_device(fn.createCommandPool, "vkCreateCommandPool") ||
            !load_device(fn.destroyCommandPool, "vkDestroyCommandPool") ||
            !load_device(fn.createBuffer, "vkCreateBuffer") ||
            !load_device(fn.destroyBuffer, "vkDestroyBuffer") ||
            !load_device(fn.getBufferMemoryRequirements, "vkGetBufferMemoryRequirements") ||
            !load_device(fn.allocateMemory, "vkAllocateMemory") ||
            !load_device(fn.freeMemory, "vkFreeMemory") ||
            !load_device(fn.bindBufferMemory, "vkBindBufferMemory") ||
            !load_device(fn.mapMemory, "vkMapMemory") ||
            !load_device(fn.unmapMemory, "vkUnmapMemory") ||
            !load_device(fn.allocateCommandBuffers, "vkAllocateCommandBuffers") ||
            !load_device(fn.freeCommandBuffers, "vkFreeCommandBuffers") ||
            !load_device(fn.beginCommandBuffer, "vkBeginCommandBuffer") ||
            !load_device(fn.endCommandBuffer, "vkEndCommandBuffer") ||
            !load_device(fn.cmdCopyBuffer, "vkCmdCopyBuffer") ||
            !load_device(fn.cmdCopyBufferToImage, "vkCmdCopyBufferToImage") ||
            !load_device(fn.cmdCopyImageToBuffer, "vkCmdCopyImageToBuffer") ||
            !load_device(fn.cmdPipelineBarrier, "vkCmdPipelineBarrier") ||
            !load_device(fn.createImage, "vkCreateImage") ||
            !load_device(fn.destroyImage, "vkDestroyImage") ||
            !load_device(fn.getImageMemoryRequirements, "vkGetImageMemoryRequirements") ||
            !load_device(fn.bindImageMemory, "vkBindImageMemory") ||
            !load_device(fn.createImageView, "vkCreateImageView") ||
            !load_device(fn.destroyImageView, "vkDestroyImageView") ||
            !load_device(fn.createSampler, "vkCreateSampler") ||
            !load_device(fn.destroySampler, "vkDestroySampler") ||
            !load_device(fn.createShaderModule, "vkCreateShaderModule") ||
            !load_device(fn.destroyShaderModule, "vkDestroyShaderModule") ||
            !load_device(fn.createRenderPass, "vkCreateRenderPass") ||
            !load_device(fn.destroyRenderPass, "vkDestroyRenderPass") ||
            !load_device(fn.createFramebuffer, "vkCreateFramebuffer") ||
            !load_device(fn.destroyFramebuffer, "vkDestroyFramebuffer") ||
            !load_device(fn.createDescriptorSetLayout, "vkCreateDescriptorSetLayout") ||
            !load_device(fn.destroyDescriptorSetLayout, "vkDestroyDescriptorSetLayout") ||
            !load_device(fn.createDescriptorPool, "vkCreateDescriptorPool") ||
            !load_device(fn.destroyDescriptorPool, "vkDestroyDescriptorPool") ||
            !load_device(fn.allocateDescriptorSets, "vkAllocateDescriptorSets") ||
            !load_device(fn.freeDescriptorSets, "vkFreeDescriptorSets") ||
            !load_device(fn.updateDescriptorSets, "vkUpdateDescriptorSets") ||
            !load_device(fn.createPipelineLayout, "vkCreatePipelineLayout") ||
            !load_device(fn.destroyPipelineLayout, "vkDestroyPipelineLayout") ||
            !load_device(fn.createGraphicsPipelines, "vkCreateGraphicsPipelines") ||
            !load_device(fn.createComputePipelines, "vkCreateComputePipelines") ||
            !load_device(fn.destroyPipeline, "vkDestroyPipeline") ||
            !load_device(fn.cmdBeginRenderPass, "vkCmdBeginRenderPass") ||
            !load_device(fn.cmdEndRenderPass, "vkCmdEndRenderPass") ||
            !load_device(fn.cmdBindPipeline, "vkCmdBindPipeline") ||
            !load_device(fn.cmdBindDescriptorSets, "vkCmdBindDescriptorSets") ||
            !load_device(fn.cmdDispatch, "vkCmdDispatch") ||
            !load_device(fn.cmdSetViewport, "vkCmdSetViewport") ||
            !load_device(fn.cmdSetScissor, "vkCmdSetScissor") ||
            !load_device(fn.cmdClearAttachments, "vkCmdClearAttachments") ||
            !load_device(fn.cmdBindVertexBuffers, "vkCmdBindVertexBuffers") ||
            !load_device(fn.cmdBindIndexBuffer, "vkCmdBindIndexBuffer") ||
            !load_device(fn.cmdDrawIndexed, "vkCmdDrawIndexed") ||
            (capabilities.maxIndexedIndirectCount && !load_device(fn.cmdDrawIndexedIndirectCount, "vkCmdDrawIndexedIndirectCount")) ||
            !load_device(fn.createQueryPool, "vkCreateQueryPool") ||
            !load_device(fn.destroyQueryPool, "vkDestroyQueryPool") ||
            !load_device(fn.cmdResetQueryPool, "vkCmdResetQueryPool") ||
            !load_device(fn.cmdWriteTimestamp, "vkCmdWriteTimestamp") ||
            !load_device(fn.getQueryPoolResults, "vkGetQueryPoolResults") ||
            !load_device(fn.createFence, "vkCreateFence") ||
            !load_device(fn.destroyFence, "vkDestroyFence") ||
            !load_device(fn.getFenceStatus, "vkGetFenceStatus") ||
            !load_device(fn.createSemaphore, "vkCreateSemaphore") ||
            !load_device(fn.destroySemaphore, "vkDestroySemaphore") ||
            !load_device(fn.queueSubmit, "vkQueueSubmit") ||
            !load_device(fn.waitForFences, "vkWaitForFences") ||
            !load_device(fn.deviceWaitIdle, "vkDeviceWaitIdle") ||
            !load_device(fn.resetFences, "vkResetFences")) return;
        if (swapchainExtension) {
            fn.createSwapchain = function_pointer<vk::PFN_CreateSwapchainKHR>(fn.getDeviceProcAddr(device, "vkCreateSwapchainKHR"));
            fn.destroySwapchain = function_pointer<vk::PFN_DestroySwapchainKHR>(fn.getDeviceProcAddr(device, "vkDestroySwapchainKHR"));
            fn.getSwapchainImages = function_pointer<vk::PFN_GetSwapchainImagesKHR>(fn.getDeviceProcAddr(device, "vkGetSwapchainImagesKHR"));
            fn.acquireNextImage = function_pointer<vk::PFN_AcquireNextImageKHR>(fn.getDeviceProcAddr(device, "vkAcquireNextImageKHR"));
            fn.queuePresent = function_pointer<vk::PFN_QueuePresentKHR>(fn.getDeviceProcAddr(device, "vkQueuePresentKHR"));
            swapchainExtension = fn.createSwapchain && fn.destroySwapchain && fn.getSwapchainImages &&
                                 fn.acquireNextImage && fn.queuePresent;
        }
        capabilities.presentation = surfaceExtension && swapchainExtension;

        // Pipeline-cache failure cannot prevent startup. A driver can refuse a
        // seemingly compatible saved blob: retry with a fresh empty cache.
        fn.createPipelineCache = function_pointer<vk::PFN_CreatePipelineCache>(
            fn.getDeviceProcAddr(device,"vkCreatePipelineCache"));
        fn.destroyPipelineCache = function_pointer<vk::PFN_DestroyPipelineCache>(
            fn.getDeviceProcAddr(device,"vkDestroyPipelineCache"));
        fn.getPipelineCacheData = function_pointer<vk::PFN_GetPipelineCacheData>(
            fn.getDeviceProcAddr(device,"vkGetPipelineCacheData"));
        if(fn.createPipelineCache && fn.destroyPipelineCache && fn.getPipelineCacheData) {
            std::vector<std::byte> seed;
            bool loaded=false;
            try { loaded=pso::load(pipelineCacheFile,cacheIdentity,seed); }
            catch (...) { seed.clear(); } // optional cache must not break Vulkan startup
            const vk::PipelineCacheCreateInfo info{
                vk::StructureTypePipelineCacheCreateInfo,nullptr,0U,
                loaded ? seed.size() : 0U,loaded ? seed.data() : nullptr};
            if(fn.createPipelineCache(device,&info,nullptr,&pipelineCache)==vk::Success &&
               pipelineCache) {
                cacheStats.cacheAvailable=true;
                cacheStats.diskSeedAccepted=loaded;
                cacheStats.diskSeedBytes=loaded?seed.size():0U;
            } else {
                pipelineCache={};
                const vk::PipelineCacheCreateInfo empty{
                    vk::StructureTypePipelineCacheCreateInfo,nullptr,0U,0U,nullptr};
                if(fn.createPipelineCache(device,&empty,nullptr,&pipelineCache)==vk::Success &&
                   pipelineCache)cacheStats.cacheAvailable=true;
                else pipelineCache={};
            }
        }
        capabilities.timestampQueries = timestampValidBits != 0U;
        capabilities.timestampValidBits = timestampValidBits;
        fn.getDeviceQueue(device, queueFamily, 0U, &queue);
        if (hasDedicatedComputeQueue) {
            fn.getDeviceQueue(device, computeQueueFamily, computeQueueIndex, &computeQueue);
            if (!computeQueue) {
                hasDedicatedComputeQueue = false;
                computeQueueFamily = queueFamily;
                computeQueueIndex = 0U;
            }
        }
        // Debug-utils label commands are optional device functions; load
        // them non-fatally and only claim the capability when both the
        // instance extension and the commands are present.
        if (debugUtilsAvailable) {
            fn.cmdBeginDebugUtilsLabel = function_pointer<vk::PFN_CmdBeginDebugUtilsLabelEXT>(
                fn.getDeviceProcAddr(device, "vkCmdBeginDebugUtilsLabelEXT"));
            fn.cmdEndDebugUtilsLabel = function_pointer<vk::PFN_CmdEndDebugUtilsLabelEXT>(
                fn.getDeviceProcAddr(device, "vkCmdEndDebugUtilsLabelEXT"));
            debugUtilsLabels = fn.cmdBeginDebugUtilsLabel != nullptr &&
                               fn.cmdEndDebugUtilsLabel != nullptr;
            fn.setObjectName = function_pointer<vk::PFN_SetDebugUtilsObjectNameEXT>(
                fn.getDeviceProcAddr(device, "vkSetDebugUtilsObjectNameEXT"));
            capabilities.debugLabels = debugUtilsLabels;
        }
        if (!queue) { reason = "vkGetDeviceQueue returned a null queue"; return; }
        const vk::CommandPoolCreateInfo poolInfo{
            vk::StructureTypeCommandPoolCreateInfo, nullptr,
            vk::CommandPoolCreateTransientBit | vk::CommandPoolCreateResetCommandBufferBit,
            queueFamily};
        if (!check(fn.createCommandPool(device, &poolInfo, nullptr, &commandPool),
                   "vkCreateCommandPool")) return;

        status = DeviceStatus::Ready;
        reason.clear();
    }

    // A save that is due, once no compile is still adding to the cache
    void save_pipeline_cache_when_quiet() noexcept {
        if (pipelineCacheSaveWanted && pipelineBuildsInFlight.load() == 0U)
            (void)flush_pipeline_cache();
    }

    // False while compiles are still running: the save is remembered and happens when the
    // last of them is taken over (finish_build), or at shutdown. `force` is shutdown's, after
    // every build has been waited for.
    [[nodiscard]] bool flush_pipeline_cache(bool force = false) noexcept {
        try {
        if(!device || !pipelineCache || pipelineCacheFile.empty() ||
           !fn.getPipelineCacheData || status==DeviceStatus::Lost)return false;
        if(!force && pipelineBuildsInFlight.load() != 0U) {
            pipelineCacheSaveWanted = true;
            return false;
        }
        std::vector<std::byte> bytes;
        const auto fetch = [this](std::size_t* size, std::byte* data) {
            const vk::Result result = fn.getPipelineCacheData(device, pipelineCache, size, data);
            return result == vk::Success ? pso::CacheFetch::Success
                 : result == vk::Incomplete ? pso::CacheFetch::Incomplete
                 : pso::CacheFetch::Failed;
        };
        if(!pso::fetch_driver_cache(fetch, bytes))return false;
        const std::uint64_t checksum = pso::checksum(bytes);
        if(bytes.size() == pipelineCacheSavedBytes && checksum == pipelineCacheSavedChecksum) {
            pipelineCacheSaveWanted = false;
            return true; // already on disk, byte for byte
        }
        if(!pso::save(pipelineCacheFile,cacheIdentity,bytes))return false;
        pipelineCacheSavedBytes = bytes.size();
        pipelineCacheSavedChecksum = checksum;
        pipelineCacheSaveWanted = false;
        cacheStats.diskSaveSucceeded=true;
        cacheStats.diskSavedBytes=bytes.size();
        return true;
        } catch (...) { return false; } // I/O/allocation is best-effort only
    }

    void shutdown() noexcept {
        { std::string ignored; (void)flush_uploads(&ignored); drop_upload_arena(); }
        // Pipelines still being compiled belong in the saved cache too
        for (auto& slot : graphicsPipelines) if (slot.alive && slot.building.valid()) (void)finish_build(slot, nullptr);
        if (device && fn.deviceWaitIdle) (void)fn.deviceWaitIdle(device);
        drop_overlap();
        (void)flush_pipeline_cache(true); // every build above has been waited for
        if (device) {
            for (auto& slot : swapchains) {
                if (!slot.alive) continue;
                release_swapchain_images(slot);
                if (slot.swapchain && fn.destroySwapchain) fn.destroySwapchain(device, slot.swapchain, nullptr);
                release_shown(slot);
                if (slot.acquireFence && fn.destroyFence) fn.destroyFence(device, slot.acquireFence, nullptr);
                if (slot.surface && fn.destroySurface) fn.destroySurface(instance, slot.surface, nullptr);
                slot = {};
            }
            if (fn.destroyQueryPool) {
                for (auto& slot : timestampPools) {
                    if (slot.alive && slot.pool) fn.destroyQueryPool(device, slot.pool, nullptr);
                    slot.alive = false;
                }
            }
            if (fn.destroyPipeline && fn.destroyPipelineLayout) {
                for (auto& slot : computePipelines) {
                    if (!slot.alive) continue;
                    if (slot.pipeline) fn.destroyPipeline(device, slot.pipeline, nullptr);
                    if (slot.layout) fn.destroyPipelineLayout(device, slot.layout, nullptr);
                    slot.alive = false;
                }
            }
            if (fn.destroyDescriptorPool) {
                for (auto& slot : bindGroups) {
                    if (slot.alive && !slot.pooled && slot.pool) fn.destroyDescriptorPool(device, slot.pool, nullptr);
                    slot.alive = false;
                }
                for (vk::DescriptorPool chunk : descriptorChunks)
                    if (chunk) fn.destroyDescriptorPool(device, chunk, nullptr);
                descriptorChunks.clear();
            }
            if (fn.destroyFramebuffer) {
                for (const auto& [key, fb] : framebufferCache)
                    if (fb) fn.destroyFramebuffer(device, fb, nullptr);
                framebufferCache.clear();
            }
            if (fn.destroyRenderPass) {
                for (const auto& [key, rp] : renderPassCache)
                    if (rp) fn.destroyRenderPass(device, rp, nullptr);
                renderPassCache.clear();
            }
            if (fn.destroyFence) {
                for (vk::Fence fence : freeFences)
                    if (fence) fn.destroyFence(device, fence, nullptr);
                freeFences.clear();
            }
            if (fn.destroyDescriptorSetLayout) {
                for (auto& slot : bindGroupLayouts) {
                    if (slot.alive && slot.layout) fn.destroyDescriptorSetLayout(device, slot.layout, nullptr);
                    slot.alive = false;
                }
            }
            if (fn.destroyPipeline && fn.destroyPipelineLayout && fn.destroyRenderPass) {
                for (auto& slot : graphicsPipelines) {
                    if (!slot.alive) continue;
                    if (slot.building.valid()) (void)finish_build(slot, nullptr);
                    if (slot.pipeline) fn.destroyPipeline(device, slot.pipeline, nullptr);
                    if (slot.layout) fn.destroyPipelineLayout(device, slot.layout, nullptr);
                    if (slot.compatibleRenderPass) fn.destroyRenderPass(device, slot.compatibleRenderPass, nullptr);
                    slot.alive = false;
                }
            }
            if (fn.destroyImageView) {
                for (auto& slot : textureViews) {
                    if (slot.alive && slot.view) fn.destroyImageView(device, slot.view, nullptr);
                    slot.alive = false;
                }
            }
            for (auto& slot : rayStructures) if (slot.alive) { rays.destroy(device, slot.structure, nullptr); destroy_raw_buffer(slot.memory); slot.alive = false; }
            for (auto& room : rayRooms) destroy_raw_buffer(room.memory);
            rayRooms.clear();
            if (fn.destroySampler) {
                for (auto& slot : samplers) {
                    if (slot.alive && slot.sampler) fn.destroySampler(device, slot.sampler, nullptr);
                    slot.alive = false;
                }
            }
            if (fn.destroyImage && fn.freeMemory) {
                for (auto& slot : textures) {
                    if (!slot.alive) continue;
                    if (slot.attachmentView && fn.destroyImageView) {
                        fn.destroyImageView(device, slot.attachmentView, nullptr);
                        slot.attachmentView = {};
                    }
                    if (slot.swapchainOwned) { slot.alive = false; continue; }
                    if (slot.image) fn.destroyImage(device, slot.image, nullptr);
                    if (slot.memory) fn.freeMemory(device, slot.memory, nullptr);
                    slot.alive = false;
                }
            }
            if (fn.destroyBuffer && fn.freeMemory) {
                for (auto& slot : buffers) {
                    if (!slot.alive) continue;
                    if (slot.buffer) fn.destroyBuffer(device, slot.buffer, nullptr);
                    if (slot.memory) fn.freeMemory(device, slot.memory, nullptr);
                    slot.alive = false;
                }
            }
        }
        if(device && pipelineCache && fn.destroyPipelineCache)
            fn.destroyPipelineCache(device,pipelineCache,nullptr);
        pipelineCache={};
        if (device && commandPool && fn.destroyCommandPool)
            fn.destroyCommandPool(device, commandPool, nullptr);
        if (device && fn.destroyDevice) fn.destroyDevice(device, nullptr);
        if (instance && messenger && fn.destroyDebugMessenger)
            fn.destroyDebugMessenger(instance, messenger, nullptr);
        messenger = {};
        if (instance && fn.destroyInstance) fn.destroyInstance(instance, nullptr);
        close_vulkan_loader(loader);
        commandPool = {};
        device = nullptr;
        instance = nullptr;
        loader = nullptr;
    }

    bool ready(std::string* error) const {
        if (status == DeviceStatus::Ready) return true;
        set_error(error, reason.empty() ? "Vulkan device is unavailable" : reason);
        return false;
    }

    BufferSlot* buffer(BufferHandle handle, std::string* error) {
        if (!handle || handle.index >= buffers.size()) {
            set_error(error, "invalid Vulkan buffer handle"); return nullptr;
        }
        auto& slot = buffers[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan buffer handle"); return nullptr;
        }
        return &slot;
    }
    const BufferSlot* buffer(BufferHandle handle, std::string* error) const {
        if (!handle || handle.index >= buffers.size()) {
            set_error(error, "invalid Vulkan buffer handle"); return nullptr;
        }
        const auto& slot = buffers[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan buffer handle"); return nullptr;
        }
        return &slot;
    }
    TextureSlot* texture(TextureHandle handle, std::string* error) {
        if (!handle || handle.index >= textures.size()) {
            set_error(error, "invalid Vulkan texture handle"); return nullptr;
        }
        auto& slot = textures[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan texture handle"); return nullptr;
        }
        return &slot;
    }
    const TextureSlot* texture(TextureHandle handle, std::string* error) const {
        if (!handle || handle.index >= textures.size()) {
            set_error(error, "invalid Vulkan texture handle"); return nullptr;
        }
        const auto& slot = textures[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan texture handle"); return nullptr;
        }
        return &slot;
    }
    TextureViewSlot* texture_view(TextureViewHandle handle, std::string* error) {
        if (!handle || handle.index >= textureViews.size()) {
            set_error(error, "invalid Vulkan texture-view handle"); return nullptr;
        }
        auto& slot = textureViews[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan texture-view handle"); return nullptr;
        }
        return &slot;
    }
    SamplerSlot* sampler(SamplerHandle handle, std::string* error) {
        if (!handle || handle.index >= samplers.size()) {
            set_error(error, "invalid Vulkan sampler handle"); return nullptr;
        }
        auto& slot = samplers[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan sampler handle"); return nullptr;
        }
        return &slot;
    }
    const SamplerSlot* sampler(SamplerHandle handle, std::string* error) const {
        if (!handle || handle.index >= samplers.size()) {
            set_error(error, "invalid Vulkan sampler handle"); return nullptr;
        }
        const auto& slot = samplers[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan sampler handle"); return nullptr;
        }
        return &slot;
    }
    BindGroupLayoutSlot* bind_group_layout(BindGroupLayoutHandle handle, std::string* error) {
        if (!handle || handle.index >= bindGroupLayouts.size()) {
            set_error(error, "invalid Vulkan bind-group-layout handle"); return nullptr;
        }
        auto& slot = bindGroupLayouts[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan bind-group-layout handle"); return nullptr;
        }
        return &slot;
    }
    const BindGroupLayoutSlot* bind_group_layout(BindGroupLayoutHandle handle, std::string* error) const {
        if (!handle || handle.index >= bindGroupLayouts.size()) {
            set_error(error, "invalid Vulkan bind-group-layout handle"); return nullptr;
        }
        const auto& slot = bindGroupLayouts[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan bind-group-layout handle"); return nullptr;
        }
        return &slot;
    }
    BindGroupSlot* bind_group(BindGroupHandle handle, std::string* error) {
        if (!handle || handle.index >= bindGroups.size()) {
            set_error(error, "invalid Vulkan bind-group handle"); return nullptr;
        }
        auto& slot = bindGroups[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan bind-group handle"); return nullptr;
        }
        return &slot;
    }
    const BindGroupSlot* bind_group(BindGroupHandle handle, std::string* error) const {
        if (!handle || handle.index >= bindGroups.size()) {
            set_error(error, "invalid Vulkan bind-group handle"); return nullptr;
        }
        const auto& slot = bindGroups[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan bind-group handle"); return nullptr;
        }
        return &slot;
    }
    ComputePipelineSlot* compute_pipeline(ComputePipelineHandle handle, std::string* error) {
        if (!handle || handle.index >= computePipelines.size()) {
            set_error(error, "invalid Vulkan compute-pipeline handle"); return nullptr;
        }
        auto& slot = computePipelines[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan compute-pipeline handle"); return nullptr;
        }
        return &slot;
    }
    const ComputePipelineSlot* compute_pipeline(ComputePipelineHandle handle, std::string* error) const {
        if (!handle || handle.index >= computePipelines.size()) {
            set_error(error, "invalid Vulkan compute-pipeline handle"); return nullptr;
        }
        const auto& slot = computePipelines[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan compute-pipeline handle"); return nullptr;
        }
        return &slot;
    }
    GraphicsPipelineSlot* graphics_pipeline(GraphicsPipelineHandle handle, std::string* error) {
        if (!handle || handle.index >= graphicsPipelines.size()) {
            set_error(error, "invalid Vulkan graphics-pipeline handle"); return nullptr;
        }
        auto& slot = graphicsPipelines[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan graphics-pipeline handle"); return nullptr;
        }
        return &slot;
    }
    const GraphicsPipelineSlot* graphics_pipeline(GraphicsPipelineHandle handle, std::string* error) const {
        if (!handle || handle.index >= graphicsPipelines.size()) {
            set_error(error, "invalid Vulkan graphics-pipeline handle"); return nullptr;
        }
        const auto& slot = graphicsPipelines[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan graphics-pipeline handle"); return nullptr;
        }
        return &slot;
    }
    TimestampPoolSlot* timestamp_pool(TimestampQueryPoolHandle handle, std::string* error) {
        if (!handle || handle.index >= timestampPools.size()) {
            set_error(error, "invalid Vulkan timestamp-query-pool handle"); return nullptr;
        }
        auto& slot = timestampPools[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan timestamp-query-pool handle"); return nullptr;
        }
        return &slot;
    }
    const TimestampPoolSlot* timestamp_pool(TimestampQueryPoolHandle handle, std::string* error) const {
        if (!handle || handle.index >= timestampPools.size()) {
            set_error(error, "invalid Vulkan timestamp-query-pool handle"); return nullptr;
        }
        const auto& slot = timestampPools[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan timestamp-query-pool handle"); return nullptr;
        }
        return &slot;
    }

    CommandSlot* command(CommandListHandle handle, std::string* error) {
        if (!handle || handle.index >= commandLists.size()) {
            set_error(error, "invalid Vulkan command-list handle"); return nullptr;
        }
        auto& slot = commandLists[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan command-list handle"); return nullptr;
        }
        return &slot;
    }

    std::uint32_t find_memory_type(std::uint32_t allowed,
                                   vk::MemoryPropertyFlags required,
                                   vk::MemoryPropertyFlags preferred) const noexcept {
        std::uint32_t fallback = 0xFFFFFFFFU;
        for (std::uint32_t index = 0; index < memoryProperties.memoryTypeCount; ++index) {
            if ((allowed & (1U << index)) == 0U) continue;
            const auto flags = memoryProperties.memoryTypes[index].propertyFlags;
            if ((flags & required) != required) continue;
            if ((flags & preferred) == preferred) return index;
            if (fallback == 0xFFFFFFFFU) fallback = index;
        }
        return fallback;
    }

    bool create_raw_buffer(vk::DeviceSize bytes, vk::BufferUsageFlags usage,
                           vk::MemoryPropertyFlags required,
                           vk::MemoryPropertyFlags preferred,
                           RawBuffer& output, std::string* error, bool addressed = false) {
        const bool concurrent = addressed && hasDedicatedComputeQueue && computeQueueFamily != queueFamily;
        const std::uint32_t familyIndices[2]{queueFamily, computeQueueFamily};
        const vk::BufferCreateInfo bufferInfo{
            vk::StructureTypeBufferCreateInfo, nullptr, 0U, bytes, usage,
            concurrent ? vk::SharingModeConcurrent : vk::SharingModeExclusive,
            concurrent ? 2U : 0U, concurrent ? familyIndices : nullptr};
        if (!check(fn.createBuffer(device, &bufferInfo, nullptr, &output.buffer),
                   "vkCreateBuffer", error)) return false;
        vk::MemoryRequirements requirements{};
        fn.getBufferMemoryRequirements(device, output.buffer, &requirements);
        const std::uint32_t memoryType = find_memory_type(requirements.memoryTypeBits, required, preferred);
        if (memoryType == 0xFFFFFFFFU) {
            fn.destroyBuffer(device, output.buffer, nullptr);
            output.buffer = {};
            set_error(error, "Vulkan device has no compatible memory type");
            return false;
        }
        const vk::MemoryAllocateFlagsInfo withAddress{vk::StructureTypeMemoryAllocateFlagsInfo, nullptr, 2U, 0U};
        const vk::MemoryAllocateInfo allocation{
            vk::StructureTypeMemoryAllocateInfo, addressed ? &withAddress : nullptr, requirements.size, memoryType};
        if (!check(fn.allocateMemory(device, &allocation, nullptr, &output.memory),
                   "vkAllocateMemory", error)) {
            fn.destroyBuffer(device, output.buffer, nullptr);
            output.buffer = {};
            return false;
        }
        if (!check(fn.bindBufferMemory(device, output.buffer, output.memory, 0U),
                   "vkBindBufferMemory", error)) {
            fn.freeMemory(device, output.memory, nullptr);
            fn.destroyBuffer(device, output.buffer, nullptr);
            output = {};
            return false;
        }
        output.bytes = requirements.size;
        output.properties = memoryProperties.memoryTypes[memoryType].propertyFlags;
        return true;
    }

    void destroy_raw_buffer(RawBuffer& buffer) noexcept {
        if (buffer.buffer) fn.destroyBuffer(device, buffer.buffer, nullptr);
        if (buffer.memory) fn.freeMemory(device, buffer.memory, nullptr);
        buffer = {};
    }

    [[nodiscard]] vk::DeviceAddress address_of(const RawBuffer& buffer) const { const vk::BufferDeviceAddressInfo info{vk::StructureTypeBufferDeviceAddressInfo, nullptr, buffer.buffer}; return rays.address(device, &info); }
    // Asking the system for memory takes longer than building a small shape, and what bends is built in every frame
    struct RayRoom { vk::BufferUsageFlags usage{}; std::size_t capacity{}; RawBuffer memory; };
    std::vector<RayRoom> rayRooms;
    static constexpr std::size_t kRayRooms = 24U, kLargestRayRoom = std::size_t{16U} << 20U;
    static std::size_t ray_capacity(std::size_t bytes) noexcept { return (bytes + 65535U) / 65536U * 65536U; }
    bool ray_buffer(std::size_t bytes, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags required, vk::MemoryPropertyFlags preferred, RawBuffer& output, std::string* error) {
        const std::size_t capacity = ray_capacity(bytes);
        for (auto r = rayRooms.begin(); r != rayRooms.end(); ++r) if (r->usage == usage && r->capacity == capacity) { output = r->memory; rayRooms.erase(r); return true; }
        return create_raw_buffer(capacity, usage, required, preferred, output, error, true);
    }
    void ray_done(RawBuffer& b, std::size_t bytes, vk::BufferUsageFlags usage) noexcept {
        const std::size_t capacity = ray_capacity(bytes);
        if (!b.buffer || capacity > kLargestRayRoom) { destroy_raw_buffer(b); return; }
        if (rayRooms.size() >= kRayRooms) { destroy_raw_buffer(rayRooms.front().memory); rayRooms.erase(rayRooms.begin()); }
        rayRooms.push_back({usage, capacity, b}); b = {};
    }
    static constexpr vk::BufferUsageFlags kRayInput = vk::BufferUsageAccelerationInputBit | vk::BufferUsageDeviceAddressBit, kRayStored = vk::BufferUsageAccelerationStorageBit | vk::BufferUsageDeviceAddressBit, kRayScratch = vk::BufferUsageStorageBufferBit | vk::BufferUsageDeviceAddressBit;
    bool ray_input(std::span<const std::byte> bytes, RawBuffer& output, std::string* error) {
        constexpr auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        return ray_buffer(bytes.size(), kRayInput, host, host | vk::MemoryPropertyDeviceLocalBit, output, error) && map_copy(output.memory, 0U, bytes, error);
    }
    void let_go(RawBuffer b, std::size_t bytes, vk::BufferUsageFlags usage) { if (builds.empty()) ray_done(b, bytes, usage); else afterNext.push_back([this, b, bytes, usage]() mutable { ray_done(b, bytes, usage); }); }
    RayStructureHandle build_rays(const vk::AccelerationGeometry& geometry, std::uint32_t count, bool scene, const std::string& name, std::string* error) {
        const std::int32_t type = scene ? 0 : 1; vk::AccelerationBuild build{vk::StructureTypeAccelerationBuild, nullptr, type, 4U, 0, 0U, 0U, 1U, &geometry, nullptr, 0U}; // traced faster than built
        vk::AccelerationSizes sizes{vk::StructureTypeAccelerationSizes, nullptr, 0U, 0U, 0U}; rays.sizes(device, 1, &build, &count, &sizes);
        RaySlot made; made.scene = scene; RawBuffer scratch; constexpr auto local = vk::MemoryPropertyDeviceLocalBit;
        const auto fail = [&] { if (made.structure) rays.destroy(device, made.structure, nullptr); destroy_raw_buffer(made.memory); destroy_raw_buffer(scratch); return RayStructureHandle{}; };
        if (!ray_buffer(sizes.structure, kRayStored, local, local, made.memory, error) || !ray_buffer(sizes.buildScratch + rayScratchAlignment, kRayScratch, local, local, scratch, error)) return fail();
        made.bytes = sizes.structure;
        const vk::AccelerationCreate create{vk::StructureTypeAccelerationCreate, nullptr, 0U, made.memory.buffer, 0U, sizes.structure, type, 0U};
        if (!check(rays.create(device, &create, nullptr, &made.structure), "vkCreateAccelerationStructureKHR", error)) return fail();
        build.destination = made.structure; build.scratch = (address_of(scratch) + rayScratchAlignment - 1U) / rayScratchAlignment * rayScratchAlignment;
        const vk::AccelerationRange range{count, 0U, 0U, 0U}; const vk::AccelerationRange* ranges = &range;
        if (overlap) builds.push_back({geometry, build, range});
        else if (!record_immediate([&](vk::CommandBuffer commands) {
                rays.build(commands, 1U, &build, &ranges);
                const vk::GlobalMemoryBarrier barrier{vk::StructureTypeMemoryBarrier, nullptr, vk::AccessMemoryWriteBit, vk::AccessMemoryReadBit | vk::AccessMemoryWriteBit};
                fn.cmdPipelineBarrier(commands, vk::PipelineStageAllCommandsBit, vk::PipelineStageAllCommandsBit, 0U, 1U, &barrier, 0U, nullptr, 0U, nullptr); return true;
            }, error)) return fail();
        let_go(scratch, sizes.buildScratch + rayScratchAlignment, kRayScratch); const vk::AccelerationAddress ask{vk::StructureTypeAccelerationAddress, nullptr, made.structure}; made.address = rays.structureAddress(device, &ask);
        name_object(vk::ObjectTypeBuffer, made.memory.buffer, name); const auto index = allocate_slot(rayStructures); made.generation = rayStructures[index].generation; made.alive = true; rayStructures[index] = made; return {index, made.generation};
    }
    RaySlot* ray_structure(RayStructureHandle handle, std::string* error) {
        if (!handle || handle.index >= rayStructures.size() || !rayStructures[handle.index].alive || rayStructures[handle.index].generation != handle.generation) { set_error(error, "invalid Vulkan ray structure"); return nullptr; }
        return &rayStructures[handle.index];
    }

    bool map_copy(vk::DeviceMemory memory, vk::DeviceSize offset, std::span<const std::byte> source,
                  std::string* error) {
        void* mapped{};
        if (!check(fn.mapMemory(device, memory, offset, source.size(), 0U, &mapped),
                   "vkMapMemory", error)) return false;
        std::memcpy(mapped, source.data(), source.size());
        fn.unmapMemory(device, memory);
        return true;
    }

    bool map_read(vk::DeviceMemory memory, vk::DeviceSize offset, std::span<std::byte> destination,
                  std::string* error) {
        void* mapped{};
        if (!check(fn.mapMemory(device, memory, offset, destination.size(), 0U, &mapped),
                   "vkMapMemory", error)) return false;
        std::memcpy(destination.data(), mapped, destination.size());
        fn.unmapMemory(device, memory);
        return true;
    }

    bool immediate_copy(vk::Buffer source, vk::DeviceSize sourceOffset,
                        vk::Buffer destination, vk::DeviceSize destinationOffset,
                        vk::DeviceSize bytes, std::string* error) {
        vk::CommandBuffer commandBuffer{};
        const vk::CommandBufferAllocateInfo allocateInfo{
            vk::StructureTypeCommandBufferAllocateInfo, nullptr, commandPool,
            vk::CommandBufferLevelPrimary, 1U};
        if (!check(fn.allocateCommandBuffers(device, &allocateInfo, &commandBuffer),
                   "vkAllocateCommandBuffers", error)) return false;
        const vk::CommandBufferBeginInfo beginInfo{
            vk::StructureTypeCommandBufferBeginInfo, nullptr,
            vk::CommandBufferUsageOneTimeSubmitBit, nullptr};
        if (!check(fn.beginCommandBuffer(commandBuffer, &beginInfo),
                   "vkBeginCommandBuffer", error)) {
            fn.freeCommandBuffers(device, commandPool, 1U, &commandBuffer); return false;
        }
        const vk::BufferCopy copy{sourceOffset, destinationOffset, bytes};
        fn.cmdCopyBuffer(commandBuffer, source, destination, 1U, &copy);
        if (!check(fn.endCommandBuffer(commandBuffer), "vkEndCommandBuffer", error)) {
            fn.freeCommandBuffers(device, commandPool, 1U, &commandBuffer); return false;
        }
        const bool submitted = submit_native(commandBuffer, error);
        fn.freeCommandBuffers(device, commandPool, 1U, &commandBuffer);
        return submitted;
    }

    bool acquire_fence(vk::Fence& fence, std::string* error) {
        if (!freeFences.empty()) {
            fence = freeFences.back();
            freeFences.pop_back();
            if (check(fn.resetFences(device, 1U, &fence), "vkResetFences", error)) return true;
            fn.destroyFence(device, fence, nullptr);
            fence = {};
            return false;
        }
        const vk::FenceCreateInfo fenceInfo{vk::StructureTypeFenceCreateInfo, nullptr, 0U};
        return check(fn.createFence(device, &fenceInfo, nullptr, &fence), "vkCreateFence", error);
    }
    void recycle_fence(vk::Fence fence) noexcept {
        if (!fence) return;
        if (status != DeviceStatus::Lost && freeFences.size() < 64U) freeFences.push_back(fence);
        else fn.destroyFence(device, fence, nullptr);
    }

    bool submit_native(vk::CommandBuffer commandBuffer, std::string* error) {
        if (!flush_uploads(error)) return false;
        vk::Fence fence{};
        if (!acquire_fence(fence, error)) return false;
        const vk::SubmitInfo submitInfo{
            vk::StructureTypeSubmitInfo, nullptr, 0U, nullptr, nullptr,
            1U, &commandBuffer, 0U, nullptr};
        bool ok = check(fn.queueSubmit(queue, 1U, &submitInfo, fence), "vkQueueSubmit", error);
        if (ok) {
            ++statistics.nativeSubmissions;
            const auto start = traceWaits ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            ok = check(fn.waitForFences(device, 1U, &fence, 1U,
                                        std::numeric_limits<std::uint64_t>::max()),
                       "vkWaitForFences", error);
            if (traceWaits) statistics.nativeFenceWaitNs += static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count());
        }
        if (ok) {
            recycle_fence(fence);
            finish_flights(std::numeric_limits<std::uint64_t>::max()); // the queue works in order: all before it is done too
        } else {
            fn.destroyFence(device, fence, nullptr);
        }
        return ok;
    }

    std::vector<vk::DescriptorPool> descriptorChunks;
    std::vector<vk::Fence> freeFences;
    std::map<RenderPassKey, vk::RenderPass> renderPassCache;
    std::map<FramebufferKey, vk::Framebuffer> framebufferCache;

    std::vector<vk::Framebuffer> detach_framebuffers_for_view(vk::ImageView view) {
        std::vector<vk::Framebuffer> detached;
        if (!view) return detached;
        for (auto it = framebufferCache.begin(); it != framebufferCache.end(); ) {
            bool uses = false;
            for (std::uint32_t i = 0U; i < it->first.viewCount; ++i)
                if (it->first.views[i] == view) { uses = true; break; }
            if (uses) {
                detached.push_back(it->second);
                it = framebufferCache.erase(it);
            } else {
                ++it;
            }
        }
        return detached;
    }

    bool get_cached_render_pass(std::span<const TextureFormat> colorFormats,
                                std::optional<TextureFormat> depthFormat,
                                std::span<const bool> clearColors,
                                bool clearDepth,
                                vk::RenderPass& output, std::string* error) {
        if ((colorFormats.empty() && !depthFormat) || colorFormats.size() > 4U ||
            clearColors.size() != colorFormats.size()) {
            set_error(error, "Vulkan render pass requires at most four color attachments and at least one attachment");
            return false;
        }
        RenderPassKey key{};
        key.colorCount = static_cast<std::uint32_t>(colorFormats.size());
        for (std::size_t i = 0U; i < colorFormats.size(); ++i) {
            key.colorFormats[i] = colorFormats[i];
            key.clearColors[i] = clearColors[i];
        }
        key.hasDepth = depthFormat.has_value();
        if (depthFormat) key.depthFormat = *depthFormat;
        key.clearDepth = clearDepth;
        if (const auto it = renderPassCache.find(key); it != renderPassCache.end()) {
            output = it->second;
            return true;
        }
        if (!create_compatible_render_pass(colorFormats, depthFormat, clearColors, clearDepth, output, error))
            return false;
        renderPassCache.emplace(key, output);
        return true;
    }

    bool get_cached_framebuffer(vk::RenderPass renderPass, std::span<const vk::ImageView> views,
                                std::uint32_t width, std::uint32_t height,
                                vk::Framebuffer& output, std::string* error) {
        FramebufferKey key{};
        key.renderPass = renderPass;
        key.viewCount = static_cast<std::uint32_t>(views.size());
        for (std::size_t i = 0U; i < views.size(); ++i) key.views[i] = views[i];
        key.width = width;
        key.height = height;
        if (const auto it = framebufferCache.find(key); it != framebufferCache.end()) {
            output = it->second;
            return true;
        }
        const vk::FramebufferCreateInfo framebufferInfo{
            vk::StructureTypeFramebufferCreateInfo, nullptr, 0U, renderPass,
            static_cast<std::uint32_t>(views.size()), views.data(),
            width, height, 1U};
        if (!check(fn.createFramebuffer(device, &framebufferInfo, nullptr, &output),
                   "vkCreateFramebuffer", error)) return false;
        framebufferCache.emplace(key, output);
        return true;
    }

    bool ensure_attachment_view(TextureSlot& slot, bool depth, vk::ImageView& outView, std::string* error) {
        if (slot.attachmentView) { outView = slot.attachmentView; return true; }
        if (!create_native_view(slot, 0U, 1U, 0U, 1U, TextureViewDimension::Texture2D,
                                slot.attachmentView, error, depth)) return false;
        outView = slot.attachmentView;
        return true;
    }

    bool allocate_pooled_descriptor_set(vk::DescriptorSetLayout layout,
                                        vk::DescriptorPool& outPool,
                                        vk::DescriptorSet& outSet) {
        if (!fn.freeDescriptorSets) return false;
        for (std::size_t idx = descriptorChunks.size(); idx > 0U; --idx) {
            const vk::DescriptorPool chunk = descriptorChunks[idx - 1U];
            const vk::DescriptorSetAllocateInfo allocateInfo{
                vk::StructureTypeDescriptorSetAllocateInfo, nullptr, chunk, 1U, &layout};
            const vk::Result res = fn.allocateDescriptorSets(device, &allocateInfo, &outSet);
            if (res == vk::Success) { outPool = chunk; return true; }
            if (res != vk::ErrorOutOfPoolMemory && res != vk::ErrorFragmentedPool) return false;
        }
        static constexpr std::array<vk::DescriptorPoolSize, 6> kChunkSizes{{
            {vk::DescriptorTypeUniformBuffer, 512U},
            {vk::DescriptorTypeStorageBuffer, 512U},
            {vk::DescriptorTypeCombinedImageSampler, 512U},
            {vk::DescriptorTypeSampledImage, 1024U},
            {vk::DescriptorTypeSampler, 512U},
            {vk::DescriptorTypeStorageImage, 256U},
        }};
        const vk::DescriptorPoolCreateInfo poolInfo{
            vk::StructureTypeDescriptorPoolCreateInfo, nullptr,
            vk::DescriptorPoolCreateFreeDescriptorSetBit, 256U,
            static_cast<std::uint32_t>(kChunkSizes.size()), kChunkSizes.data()};
        vk::DescriptorPool chunk{};
        if (fn.createDescriptorPool(device, &poolInfo, nullptr, &chunk) != vk::Success) return false;
        descriptorChunks.push_back(chunk);
        const vk::DescriptorSetAllocateInfo allocateInfo{
            vk::StructureTypeDescriptorSetAllocateInfo, nullptr, chunk, 1U, &layout};
        if (fn.allocateDescriptorSets(device, &allocateInfo, &outSet) == vk::Success) {
            outPool = chunk;
            return true;
        }
        return false;
    }

    // ---- Overlap (see IDevice::set_overlap). A flight is a submission the card may still be working on.
    struct Flight { std::uint64_t value{}; vk::Fence fence{}; std::function<void()> release; };
    struct Leftover { std::uint64_t after{}; std::function<void()> release; };
    struct Shelf { RawBuffer memory; std::byte* mapped{}; std::size_t capacity{}, used{}; std::uint64_t busyUntil{}; }; // where written data waits
    struct QueuedWrite { std::size_t shelf{}; vk::DeviceSize from{}; vk::Buffer to{}; vk::DeviceSize offset{}, bytes{}; };
    bool overlap{};
    std::uint64_t lastSubmitted{}, frameMark{};
    std::deque<Flight> flights;
    std::deque<Leftover> leftovers;
    std::vector<Shelf> shelves;
    std::vector<QueuedWrite> writes;
    // Ray structures are built at the start of the next submission as well; what that needs is let go after it
    struct QueuedBuild { vk::AccelerationGeometry geometry; vk::AccelerationBuild build; vk::AccelerationRange range; };
    std::vector<QueuedBuild> builds;
    std::vector<std::function<void()>> afterNext;

    // The first flights up to `value`, which are known to be done
    void finish_flights(std::uint64_t value) noexcept {
        while (!flights.empty() && flights.front().value <= value) {
            Flight done = std::move(flights.front()); flights.pop_front();
            recycle_fence(done.fence); done.release();
        }
        completedFence = std::max(completedFence, flights.empty() ? lastSubmitted : flights.front().value - 1U);
        while (!leftovers.empty() && leftovers.front().after <= completedFence) { auto last = std::move(leftovers.front()); leftovers.pop_front(); last.release(); }
        // Evict idle staging shelves above a steady-state cap so burst uploads do not stay pinned forever.
        static constexpr std::size_t kMaxRetainedShelfBytes = std::size_t{16U} << 20U;
        std::size_t totalShelfBytes = 0U;
        for (Shelf& s : shelves) {
            if (s.busyUntil != 0U && s.busyUntil <= completedFence) { s.busyUntil = 0U; s.used = 0U; }
            totalShelfBytes += s.capacity;
        }
        if (writes.empty() && totalShelfBytes > kMaxRetainedShelfBytes) {
            std::size_t writeIdx = 0U;
            for (std::size_t i = 0U; i < shelves.size(); ++i) {
                if (shelves[i].busyUntil == 0U && shelves[i].used == 0U &&
                    totalShelfBytes > kMaxRetainedShelfBytes) {
                    totalShelfBytes -= shelves[i].capacity;
                    destroy_raw_buffer(shelves[i].memory);
                } else {
                    if (writeIdx != i) shelves[writeIdx] = shelves[i];
                    ++writeIdx;
                }
            }
            shelves.resize(writeIdx);
        }
    }
    void look_at_flights() noexcept { // without waiting
        std::uint64_t done = 0U;
        for (const Flight& f : flights) { if (fn.getFenceStatus(device, f.fence) != vk::Success) break; done = f.value; }
        if (done != 0U) finish_flights(done);
    }
    bool wait_flights(std::uint64_t value, std::string* error) {
        const Flight* last = nullptr; for (const Flight& f : flights) if (f.value <= value) last = &f;
        if (last == nullptr) return true;
        const auto start = traceWaits ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const bool ok = check(fn.waitForFences(device, 1U, &last->fence, 1U, std::numeric_limits<std::uint64_t>::max()), "vkWaitForFences", error);
        if (traceWaits) statistics.nativeFenceWaitNs += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count());
        finish_flights(last->value); // on a lost device too, or it would be waited for again
        return ok;
    }
    void when_done(std::function<void()> release) { if (!builds.empty()) afterNext.push_back(std::move(release)); else if (flights.empty()) release(); else leftovers.push_back({flights.back().value, std::move(release)}); }

    // Memory the processor cannot write itself needs a copy anyway. Of the other buffers, one made after the last
    // submission is in nobody's hands yet.
    [[nodiscard]] bool must_queue(const BufferSlot& slot) const noexcept {
        constexpr auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        return overlap && ((slot.memoryProperties & host) != host || (slot.madeAfter < lastSubmitted && (!flights.empty() || !writes.empty())));
    }
    bool queue_write(vk::Buffer to, std::size_t offset, std::span<const std::byte> bytes, std::string* error) {
        for (QueuedWrite& w : writes) if (w.to == to && w.offset == offset && w.bytes == bytes.size() && !covered_later(w)) { std::memcpy(shelves[w.shelf].mapped + w.from, bytes.data(), bytes.size()); return true; }
        const std::size_t need = (bytes.size() + 15U) / 16U * 16U;
        std::size_t waiting = need; for (const QueuedWrite& w : writes) waiting += w.bytes;
        if (waiting > (std::size_t{64U} << 20U) && !writes.empty() && !settle(error)) return false; // a scene being loaded: do not pile it all up
        std::size_t at = shelves.size();
        for (std::size_t i = 0; i < shelves.size(); ++i) {
            if (shelves[i].busyUntil != 0U && shelves[i].busyUntil <= completedFence) { shelves[i].busyUntil = 0U; shelves[i].used = 0U; }
            if (shelves[i].busyUntil == 0U && shelves[i].capacity - shelves[i].used >= need) { at = i; break; }
        }
        if (at == shelves.size()) {
            Shelf made; made.capacity = std::max<std::size_t>(need, std::size_t{4U} << 20U); const auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit; void* mapped{};
            if (!create_raw_buffer(made.capacity, vk::BufferUsageTransferSourceBit, host, host, made.memory, error)) return false;
            if (!check(fn.mapMemory(device, made.memory.memory, 0U, made.capacity, 0U, &mapped), "vkMapMemory", error)) { destroy_raw_buffer(made.memory); return false; }
            made.mapped = static_cast<std::byte*>(mapped); shelves.push_back(made);
        }
        Shelf& shelf = shelves[at]; std::memcpy(shelf.mapped + shelf.used, bytes.data(), bytes.size());
        writes.push_back({at, shelf.used, to, offset, bytes.size()}); shelf.used += need; return true;
    }
    static bool overlaps(const QueuedWrite& a, const QueuedWrite& b) noexcept { return a.to == b.to && a.offset < b.offset + b.bytes && b.offset < a.offset + a.bytes; }
    [[nodiscard]] bool covered_later(const QueuedWrite& w) const noexcept { for (const QueuedWrite* n = &w + 1; n != writes.data() + writes.size(); ++n) if (overlaps(w, *n)) return true; return false; }
    void forget_writes(vk::Buffer to) { std::erase_if(writes, [&](const QueuedWrite& w) { return w.to == to; }); }
    // At the start of a command buffer: everything before it is over, then the queued writes in their order
    void record_writes(vk::CommandBuffer commands) {
        const auto barrier = [&](vk::PipelineStageFlags from, vk::AccessFlags wrote, vk::PipelineStageFlags to, vk::AccessFlags use) {
            const vk::GlobalMemoryBarrier memory{vk::StructureTypeMemoryBarrier, nullptr, wrote, use};
            fn.cmdPipelineBarrier(commands, from, to, 0U, 1U, &memory, 0U, nullptr, 0U, nullptr);
        };
        constexpr auto everything = vk::AccessMemoryReadBit | vk::AccessMemoryWriteBit;
        barrier(vk::PipelineStageAllCommandsBit, vk::AccessMemoryWriteBit, vk::PipelineStageAllCommandsBit, everything);
        std::unordered_map<vk::Buffer, std::vector<std::size_t>> open;
        for (std::size_t i = 0; i < writes.size(); ++i) {
            const QueuedWrite& w = writes[i]; auto& earlier = open[w.to];
            if (std::any_of(earlier.begin(), earlier.end(), [&](std::size_t e) { return overlaps(writes[e], w); })) {
                barrier(vk::PipelineStageTransferBit, vk::AccessTransferWriteBit, vk::PipelineStageTransferBit, vk::AccessTransferWriteBit); open.clear(); open[w.to].push_back(i);
            } else earlier.push_back(i);
            const vk::BufferCopy copy{w.from, w.offset, w.bytes}; fn.cmdCopyBuffer(commands, shelves[w.shelf].memory.buffer, w.to, 1U, &copy);
        }
        if (!writes.empty()) barrier(vk::PipelineStageTransferBit, vk::AccessTransferWriteBit, vk::PipelineStageAllCommandsBit, everything);
        for (QueuedBuild& b : builds) { // a scene comes after its shapes
            const vk::AccelerationRange* range = &b.range; b.build.geometries = &b.geometry; rays.build(commands, 1U, &b.build, &range);
            barrier(vk::PipelineStageAllCommandsBit, vk::AccessMemoryWriteBit, vk::PipelineStageAllCommandsBit, everything);
        }
    }
    void writes_sent(std::uint64_t value) noexcept { for (Shelf& s : shelves) if (s.used != 0U && s.busyUntil == 0U) s.busyUntil = value; writes.clear(); builds.clear(); for (auto& r : afterNext) leftovers.push_back({value, std::move(r)}); afterNext.clear(); }
    // Before the processor looks at what the card made
    bool settle(std::string* error) {
        if (!overlap) return true;
        if (!writes.empty() || !builds.empty()) {
            if (!record_immediate([&](vk::CommandBuffer commands) { record_writes(commands); return true; }, error)) return false;
            for (Shelf& s : shelves) if (s.busyUntil == 0U) s.used = 0U;
            writes.clear(); builds.clear(); for (auto& r : std::exchange(afterNext, {})) r();
            return true;
        }
        return wait_flights(std::numeric_limits<std::uint64_t>::max(), error);
    }
    // `release` runs when the card is done with the commands
    bool launch(vk::CommandBuffer commands, std::uint64_t value, std::function<void()> release, std::string* error) {
        if (!flush_uploads(error)) return false;
        vk::Fence fence{};
        if (!acquire_fence(fence, error)) return false;
        const vk::SubmitInfo info{vk::StructureTypeSubmitInfo, nullptr, 0U, nullptr, nullptr, 1U, &commands, 0U, nullptr};
        if (!check(fn.queueSubmit(queue, 1U, &info, fence), "vkQueueSubmit", error)) { fn.destroyFence(device, fence, nullptr); return false; }
        writes_sent(value); lastSubmitted = value; flights.push_back({value, fence, std::move(release)}); return true;
    }
    void drop_overlap() noexcept { // the device is idle
        finish_flights(std::numeric_limits<std::uint64_t>::max());
        for (Shelf& s : shelves) destroy_raw_buffer(s.memory); // unmaps it as well
        shelves.clear(); writes.clear(); builds.clear(); for (auto& r : std::exchange(afterNext, {})) r();
    }
    void release_shown(SwapchainSlot& slot) noexcept { for (vk::Semaphore s : slot.drawn) if (s) fn.destroySemaphore(device, s, nullptr); slot.drawn.clear(); }

    // Uploads gathered between begin_uploads and end_uploads share one command buffer and one scratch buffer
    static constexpr std::size_t kBatchBytes = 64U << 20U;
    int uploadDepth{}; vk::CommandBuffer uploadCommands{}; RawBuffer uploadArena; std::byte* uploadMapped{}; std::size_t uploadUsed{};
    std::vector<RawBuffer> uploadLarge; // what did not fit the scratch buffer
    bool uploadWrote{};      // a copy is already in the gathered commands
    bool uploadArenaFailed{}; // the scratch buffer could not be had: send each upload on its own
    bool upload_commands(std::string* error) {
        if (uploadCommands) return true;
        const vk::CommandBufferAllocateInfo allocateInfo{vk::StructureTypeCommandBufferAllocateInfo, nullptr, commandPool, vk::CommandBufferLevelPrimary, 1U};
        const vk::CommandBufferBeginInfo beginInfo{vk::StructureTypeCommandBufferBeginInfo, nullptr, vk::CommandBufferUsageOneTimeSubmitBit, nullptr};
        if (!check(fn.allocateCommandBuffers(device, &allocateInfo, &uploadCommands), "vkAllocateCommandBuffers", error)) return false;
        if (!check(fn.beginCommandBuffer(uploadCommands, &beginInfo), "vkBeginCommandBuffer", error)) {
            fn.freeCommandBuffers(device, commandPool, 1U, &uploadCommands); uploadCommands = {}; return false;
        }
        return true;
    }
    // Copies in one gathered command buffer must land in the order they were asked for,
    // even where two of them write the same bytes.
    void upload_order() {
        if (!uploadWrote) return;
        const vk::GlobalMemoryBarrier memory{vk::StructureTypeMemoryBarrier, nullptr, vk::AccessTransferWriteBit, vk::AccessTransferWriteBit};
        fn.cmdPipelineBarrier(uploadCommands, vk::PipelineStageTransferBit, vk::PipelineStageTransferBit, 0U, 1U, &memory, 0U, nullptr, 0U, nullptr);
    }
    // Puts `bytes` where a copy can read them and records it: `recorder` gets the commands, the buffer and the offset
    bool upload(std::span<const std::byte> bytes, const auto& recorder, std::string* error) {
        const auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        if (uploadDepth == 0 || bytes.size() > kBatchBytes || uploadArenaFailed) {
            RawBuffer staging;
            if (!create_raw_buffer(bytes.size(), vk::BufferUsageTransferSourceBit, host, host, staging, error)) return false;
            if (!map_copy(staging.memory, 0U, bytes, error)) { destroy_raw_buffer(staging); return false; }
            if (uploadDepth == 0) {
                const bool done = record_immediate([&](vk::CommandBuffer commands) { return recorder(commands, staging.buffer, vk::DeviceSize{0U}); }, error);
                destroy_raw_buffer(staging); return done;
            }
            uploadLarge.push_back(staging);
            if (!upload_commands(error)) return false;
            upload_order(); uploadWrote = true;
            return recorder(uploadCommands, staging.buffer, vk::DeviceSize{0U}) && flush_uploads(error);
        }
        std::size_t at = (uploadUsed + 255U) & ~std::size_t{255U}; // fits every texel size and block size
        if (at + bytes.size() > kBatchBytes) { if (!flush_uploads(error)) return false; at = 0U; }
        if (!uploadArena.buffer) {
            void* mapped{};
            if (!create_raw_buffer(kBatchBytes, vk::BufferUsageTransferSourceBit, host, host, uploadArena, error) ||
                !check(fn.mapMemory(device, uploadArena.memory, 0U, kBatchBytes, 0U, &mapped), "vkMapMemory", error)) {
                destroy_raw_buffer(uploadArena); uploadArenaFailed = true; if (error) error->clear();
                return upload(bytes, recorder, error); // no scratch buffer: this one travels on its own
            }
            uploadMapped = static_cast<std::byte*>(mapped);
        }
        std::memcpy(uploadMapped + at, bytes.data(), bytes.size());
        uploadUsed = at + bytes.size();
        if (!upload_commands(error)) return false;
        upload_order(); uploadWrote = true;
        return recorder(uploadCommands, uploadArena.buffer, static_cast<vk::DeviceSize>(at));
    }
    bool flush_uploads(std::string* error) {
        if (!uploadCommands) return true;
        const vk::CommandBuffer commands = std::exchange(uploadCommands, vk::CommandBuffer{}); // submit_native comes back here
        bool ok = check(fn.endCommandBuffer(commands), "vkEndCommandBuffer", error);
        if (ok) ok = submit_native(commands, error);
        fn.freeCommandBuffers(device, commandPool, 1U, &commands);
        for (RawBuffer& b : uploadLarge) destroy_raw_buffer(b);
        uploadLarge.clear(); uploadUsed = 0U; uploadWrote = false;
        return ok;
    }
    void drop_upload_arena() noexcept { destroy_raw_buffer(uploadArena); uploadMapped = nullptr; uploadUsed = 0U; uploadArenaFailed = false; }

    bool record_immediate(const auto& recorder, std::string* error) {
        vk::CommandBuffer commandBuffer{};
        const vk::CommandBufferAllocateInfo allocateInfo{
            vk::StructureTypeCommandBufferAllocateInfo, nullptr, commandPool,
            vk::CommandBufferLevelPrimary, 1U};
        if (!check(fn.allocateCommandBuffers(device, &allocateInfo, &commandBuffer),
                   "vkAllocateCommandBuffers", error)) return false;
        const vk::CommandBufferBeginInfo beginInfo{
            vk::StructureTypeCommandBufferBeginInfo, nullptr,
            vk::CommandBufferUsageOneTimeSubmitBit, nullptr};
        bool ok = check(fn.beginCommandBuffer(commandBuffer, &beginInfo),
                        "vkBeginCommandBuffer", error);
        if (ok) ok = recorder(commandBuffer);
        if (ok) ok = check(fn.endCommandBuffer(commandBuffer), "vkEndCommandBuffer", error);
        if (ok) ok = submit_native(commandBuffer, error);
        fn.freeCommandBuffers(device, commandPool, 1U, &commandBuffer);
        return ok;
    }

    bool image_barrier(vk::CommandBuffer commandBuffer, TextureSlot& textureSlot,
                       ResourceState beforeState, ResourceState afterState,
                       std::string* error) {
        if (textureSlot.state != beforeState) {
            set_error(error, "Vulkan texture barrier before-state mismatch");
            return false;
        }
        const StageAccess before = stage_access(beforeState);
        const StageAccess after = stage_access(afterState);
        const vk::ImageMemoryBarrier barrier{
            vk::StructureTypeImageMemoryBarrier, nullptr, before.access, after.access,
            vulkan_image_layout(beforeState), vulkan_image_layout(afterState),
            vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, textureSlot.image,
            {barrier_aspect(textureSlot.desc.format), 0U, textureSlot.desc.mipLevels,
             0U, textureSlot.desc.arrayLayers}};
        fn.cmdPipelineBarrier(commandBuffer, before.stage, after.stage, 0U,
                              0U, nullptr, 0U, nullptr, 1U, &barrier);
        textureSlot.state = afterState;
        return true;
    }

    bool create_native_image(const TextureDesc& desc, vk::Image& image,
                             vk::DeviceMemory& memory, vk::DeviceSize& allocationBytes,
                             std::string* error) {
        const vk::ImageCreateInfo info{
            vk::StructureTypeImageCreateInfo, nullptr,
            desc.dimension == TextureDimension::TextureCube ? vk::ImageCreateCubeCompatibleBit : 0U,
            desc.dimension == TextureDimension::Texture3D ? vk::ImageType3D : vk::ImageType2D,
            vulkan_format(desc.format), {desc.width, desc.height, desc.depth},
            desc.mipLevels, desc.arrayLayers, vk::SampleCount1Bit, vk::ImageTilingOptimal,
            vulkan_image_usage(desc.usage), vk::SharingModeExclusive, 0U, nullptr,
            vk::ImageLayoutUndefined};
        if (!check(fn.createImage(device, &info, nullptr, &image), "vkCreateImage", error))
            return false;
        vk::MemoryRequirements requirements{};
        fn.getImageMemoryRequirements(device, image, &requirements);
        std::uint32_t memoryType = find_memory_type(requirements.memoryTypeBits,
                                                    vk::MemoryPropertyDeviceLocalBit,
                                                    vk::MemoryPropertyDeviceLocalBit);
        if (memoryType == 0xFFFFFFFFU)
            memoryType = find_memory_type(requirements.memoryTypeBits, 0U,
                                          vk::MemoryPropertyDeviceLocalBit);
        if (memoryType == 0xFFFFFFFFU) {
            fn.destroyImage(device, image, nullptr); image = {};
            set_error(error, "Vulkan texture has no compatible memory type");
            return false;
        }
        const vk::MemoryAllocateInfo allocation{
            vk::StructureTypeMemoryAllocateInfo, nullptr, requirements.size, memoryType};
        if (!check(fn.allocateMemory(device, &allocation, nullptr, &memory),
                   "vkAllocateMemory(texture)", error)) {
            fn.destroyImage(device, image, nullptr); image = {}; return false;
        }
        if (!check(fn.bindImageMemory(device, image, memory, 0U),
                   "vkBindImageMemory", error)) {
            fn.freeMemory(device, memory, nullptr); memory = {};
            fn.destroyImage(device, image, nullptr); image = {}; return false;
        }
        allocationBytes = requirements.size;
        return true;
    }

    bool create_native_view(const TextureSlot& textureSlot, std::uint32_t baseMip,
                            std::uint32_t mipCount, std::uint32_t baseLayer,
                            std::uint32_t layerCount, TextureViewDimension dimension,
                            vk::ImageView& output, std::string* error, bool attachment = false) {
        const vk::ImageViewCreateInfo info{
            vk::StructureTypeImageViewCreateInfo, nullptr, 0U, textureSlot.image,
            vulkan_view_type(textureSlot.desc, dimension),
            vulkan_format(textureSlot.desc.format),
            {vk::ComponentSwizzleIdentity, vk::ComponentSwizzleIdentity,
             vk::ComponentSwizzleIdentity, vk::ComponentSwizzleIdentity},
            {// A framebuffer attachment view of a depth-and-stencil image must carry both aspects;
             // a sampled view carries the depth alone.
             attachment ? barrier_aspect(textureSlot.desc.format) : image_aspect(textureSlot.desc.format),
             baseMip, mipCount, baseLayer, layerCount}};
        return check(fn.createImageView(device, &info, nullptr, &output),
                     "vkCreateImageView", error);
    }

    bool create_compatible_render_pass(std::span<const TextureFormat> colorFormats,
                                       std::optional<TextureFormat> depthFormat,
                                       std::span<const bool> clearColors,
                                       bool clearDepth,
                                       vk::RenderPass& output, std::string* error) {
        if ((colorFormats.empty() && !depthFormat) || colorFormats.size() > 4U ||
            clearColors.size() != colorFormats.size()) {
            set_error(error, "Vulkan render pass requires at most four color attachments and at least one attachment");
            return false;
        }
        std::array<vk::AttachmentDescription, 5> attachments{};
        std::array<vk::AttachmentReference, 4> colorReferences{};
        std::uint32_t attachmentCount = 0U;
        for (std::size_t colorIndex = 0U; colorIndex < colorFormats.size(); ++colorIndex) {
            const std::uint32_t attachmentIndex = attachmentCount++;
            attachments[attachmentIndex] = {
                0U, vulkan_format(colorFormats[colorIndex]), vk::SampleCount1Bit,
                clearColors[colorIndex] ? vk::AttachmentLoadOpClear : vk::AttachmentLoadOpLoad,
                vk::AttachmentStoreOpStore, vk::AttachmentLoadOpDontCare,
                vk::AttachmentStoreOpDontCare, vk::ImageLayoutColorAttachmentOptimal,
                vk::ImageLayoutColorAttachmentOptimal};
            colorReferences[colorIndex] = {
                attachmentIndex, vk::ImageLayoutColorAttachmentOptimal};
        }

        vk::AttachmentReference depthReference{};
        if (depthFormat) {
            const std::uint32_t index = attachmentCount++;
            attachments[index] = {0U, vulkan_format(*depthFormat), vk::SampleCount1Bit,
                                  clearDepth ? vk::AttachmentLoadOpClear : vk::AttachmentLoadOpLoad,
                                  vk::AttachmentStoreOpStore,
                                  *depthFormat != TextureFormat::D32FloatS8Uint ? vk::AttachmentLoadOpDontCare : clearDepth ? vk::AttachmentLoadOpClear : vk::AttachmentLoadOpLoad,
                                  *depthFormat != TextureFormat::D32FloatS8Uint ? vk::AttachmentStoreOpDontCare : vk::AttachmentStoreOpStore,
                                  vk::ImageLayoutDepthStencilAttachmentOptimal,
                                  vk::ImageLayoutDepthStencilAttachmentOptimal};
            depthReference = {index, vk::ImageLayoutDepthStencilAttachmentOptimal};
        }

        const vk::SubpassDescription subpass{
            0U, vk::PipelineBindPointGraphics, 0U, nullptr,
            static_cast<std::uint32_t>(colorFormats.size()),
            colorFormats.empty() ? nullptr : colorReferences.data(),
            nullptr, depthFormat ? &depthReference : nullptr, 0U, nullptr};
        vk::PipelineStageFlags stages = vk::PipelineStageEarlyFragmentTestsBit;
        vk::AccessFlags access = depthFormat ? vk::AccessDepthStencilAttachmentWriteBit : 0U;
        if (!colorFormats.empty()) {
            stages |= vk::PipelineStageColorAttachmentOutputBit;
            access |= vk::AccessColorAttachmentWriteBit;
        }
        const bool counts = depthFormat == TextureFormat::D32FloatS8Uint; // passes one after another go on counting
        const vk::SubpassDependency dependency{
            vk::SubpassExternal, 0U, counts ? stages | vk::PipelineStageLateFragmentTestsBit : stages, stages, counts ? access : 0U, counts ? access | vk::AccessDepthStencilAttachmentReadBit : access, 0U};
        const vk::RenderPassCreateInfo info{
            vk::StructureTypeRenderPassCreateInfo, nullptr, 0U, attachmentCount,
            attachments.data(), 1U, &subpass, 1U, &dependency};
        return check(fn.createRenderPass(device, &info, nullptr, &output),
                     "vkCreateRenderPass", error);
    }

    // Debugger-visible names (RenderDoc, Nsight, validation messages). Best effort.
    void name_object(vk::ObjectType type, std::uint64_t handle, const std::string& name) noexcept {
        if (!fn.setObjectName || name.empty() || handle == 0U) return;
        const vk::DebugUtilsObjectNameInfoEXT info{
            vk::StructureTypeDebugUtilsObjectNameInfoEXT, nullptr, type, handle, name.c_str()};
        (void)fn.setObjectName(device, &info);
    }

    SwapchainSlot* swapchain_slot(SwapchainHandle handle, std::string* error) {
        if (!handle || handle.index >= swapchains.size()) {
            set_error(error, "invalid Vulkan swapchain handle"); return nullptr;
        }
        auto& slot = swapchains[handle.index];
        if (!slot.alive || slot.generation != handle.generation) {
            set_error(error, "stale Vulkan swapchain handle"); return nullptr;
        }
        return &slot;
    }

    // Retire the texture slots that wrapped this swapchain's images (the images themselves
    // are owned and destroyed by the swapchain).
    void release_swapchain_images(SwapchainSlot& slot) noexcept {
        for (const TextureHandle image : slot.images) {
            if (image.index >= textures.size()) continue;
            auto& texture = textures[image.index];
            if (!texture.alive || texture.generation != image.generation) continue;
            if (texture.attachmentView) {
                auto fbs = detach_framebuffers_for_view(texture.attachmentView);
                const vk::ImageView view = texture.attachmentView;
                texture.attachmentView = {};
                when_done([i = this, fbs = std::move(fbs), view] {
                    for (vk::Framebuffer fb : fbs) if (fb) i->fn.destroyFramebuffer(i->device, fb, nullptr);
                    if (view) i->fn.destroyImageView(i->device, view, nullptr);
                });
            }
            texture.desc = {}; texture.image = {}; texture.swapchainOwned = false;
            retire_slot(texture);
        }
        slot.images.clear();
        slot.acquired = false;
    }

    bool create_surface(const platform::NativeSurfaceHandle& handle, vk::SurfaceKHR& surface,
                        std::string* error) {
        using platform::NativeSurfaceKind;
        const auto missing = [&](std::string_view extension) {
            set_error(error, std::string("Vulkan loader does not provide ") + std::string(extension) +
                             " for a " + std::string(platform::native_surface_kind_name(handle.kind)) +
                             " window");
            return false;
        };
        switch (handle.kind) {
        case NativeSurfaceKind::Win32: {
            if (!fn.createWin32Surface) return missing("VK_KHR_win32_surface");
            const vk::Win32SurfaceCreateInfoKHR info{
                vk::StructureTypeWin32SurfaceCreateInfoKHR, nullptr, 0U, handle.instance, handle.window};
            return check(fn.createWin32Surface(instance, &info, nullptr, &surface), "vkCreateWin32SurfaceKHR", error);
        }
        case NativeSurfaceKind::Xlib: {
            if (!fn.createXlibSurface) return missing("VK_KHR_xlib_surface");
            const vk::XlibSurfaceCreateInfoKHR info{
                vk::StructureTypeXlibSurfaceCreateInfoKHR, nullptr, 0U, handle.display,
                static_cast<unsigned long>(handle.xlibWindow)};
            return check(fn.createXlibSurface(instance, &info, nullptr, &surface), "vkCreateXlibSurfaceKHR", error);
        }
        case NativeSurfaceKind::Wayland: {
            if (!fn.createWaylandSurface) return missing("VK_KHR_wayland_surface");
            const vk::WaylandSurfaceCreateInfoKHR info{
                vk::StructureTypeWaylandSurfaceCreateInfoKHR, nullptr, 0U, handle.display, handle.window};
            return check(fn.createWaylandSurface(instance, &info, nullptr, &surface), "vkCreateWaylandSurfaceKHR", error);
        }
        case NativeSurfaceKind::Metal: {
            if (!fn.createMetalSurface) return missing("VK_EXT_metal_surface");
            const vk::MetalSurfaceCreateInfoEXT info{
                vk::StructureTypeMetalSurfaceCreateInfoEXT, nullptr, 0U, handle.window};
            return check(fn.createMetalSurface(instance, &info, nullptr, &surface), "vkCreateMetalSurfaceEXT", error);
        }
        case NativeSurfaceKind::Headless: {
            if (!fn.createHeadlessSurface) return missing("VK_EXT_headless_surface");
            const vk::HeadlessSurfaceCreateInfoEXT info{
                vk::StructureTypeHeadlessSurfaceCreateInfoEXT, nullptr, 0U};
            return check(fn.createHeadlessSurface(instance, &info, nullptr, &surface), "vkCreateHeadlessSurfaceEXT", error);
        }
        case NativeSurfaceKind::Unavailable: break;
        }
        set_error(error, "swapchain needs a native surface handle (SwapchainDesc::surface)");
        return false;
    }

    static std::optional<TextureFormat> texture_format_of(vk::Format format) noexcept {
        if (format == vk::FormatB8G8R8A8Unorm) return TextureFormat::BGRA8Unorm;
        if (format == vk::FormatR8G8B8A8Unorm) return TextureFormat::RGBA8Unorm;
        if (format == vk::FormatR8G8B8A8Srgb) return TextureFormat::RGBA8Srgb;
        return std::nullopt;
    }

    // (Re)build the VkSwapchainKHR for slot.surface at width x height, wrapping its images as
    // texture slots in ResourceState::Present. The previous swapchain is handed to the driver
    // as oldSwapchain and destroyed afterwards. Requires an idle queue.
    bool build_swapchain(SwapchainSlot& slot, std::uint32_t width, std::uint32_t height,
                         std::string* error) {
        vk::SurfaceCapabilitiesKHR caps{};
        if (!check(fn.getSurfaceCapabilities(physicalDevice, slot.surface, &caps),
                   "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", error)) return false;

        std::uint32_t formatCount = 0U;
        if (!check(fn.getSurfaceFormats(physicalDevice, slot.surface, &formatCount, nullptr),
                   "vkGetPhysicalDeviceSurfaceFormatsKHR", error)) return false;
        std::vector<vk::SurfaceFormatKHR> formats(formatCount);
        if (formatCount > 0U &&
            !check(fn.getSurfaceFormats(physicalDevice, slot.surface, &formatCount, formats.data()),
                   "vkGetPhysicalDeviceSurfaceFormatsKHR", error)) return false;
        // Requested format first, then the UNORM formats DVE's tonemap pass encodes for.
        const vk::Format wanted[] = {vulkan_format(slot.desc.format), vk::FormatB8G8R8A8Unorm,
                                     vk::FormatR8G8B8A8Unorm};
        std::optional<vk::SurfaceFormatKHR> chosen;
        for (const vk::Format candidate : wanted) {
            for (const auto& offered : formats) {
                if (offered.format == candidate && offered.colorSpace == vk::ColorSpaceSrgbNonlinearKHR &&
                    texture_format_of(offered.format)) { chosen = offered; break; }
            }
            if (chosen) break;
        }
        if (!chosen) { set_error(error, "Vulkan surface offers no BGRA8/RGBA8 sRGB-nonlinear format"); return false; }

        vk::Extent2D extent = caps.currentExtent;
        if (extent.width == 0xFFFFFFFFU) {
            extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
            extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
        }
        if (extent.width == 0U || extent.height == 0U) {
            set_error(error, "Vulkan surface has zero size (minimized window)"); return false;
        }

        std::uint32_t imageCount = std::max(slot.desc.imageCount, caps.minImageCount);
        if (caps.maxImageCount != 0U) imageCount = std::min(imageCount, caps.maxImageCount);

        std::uint32_t modeCount = 0U;
        std::vector<vk::PresentModeKHR> modes;
        if (fn.getSurfacePresentModes(physicalDevice, slot.surface, &modeCount, nullptr) == vk::Success &&
            modeCount > 0U) {
            modes.resize(modeCount);
            if (fn.getSurfacePresentModes(physicalDevice, slot.surface, &modeCount, modes.data()) != vk::Success)
                modes.clear();
        }
        const auto offers = [&](vk::PresentModeKHR mode) { return std::find(modes.begin(), modes.end(), mode) != modes.end(); };
        const PresentMode chosenMode = choose_present_mode(slot.desc.presentMode, offers(vk::PresentModeImmediateKHR),
                                                           offers(vk::PresentModeMailboxKHR));
        const vk::PresentModeKHR presentMode = chosenMode == PresentMode::Immediate ? vk::PresentModeImmediateKHR
            : chosenMode == PresentMode::Mailbox ? vk::PresentModeMailboxKHR : vk::PresentModeFifoKHR;

        vk::CompositeAlphaFlagBitsKHR alpha = vk::CompositeAlphaOpaqueBitKHR;
        for (const vk::CompositeAlphaFlagBitsKHR candidate :
             {vk::CompositeAlphaOpaqueBitKHR, vk::CompositeAlphaInheritBitKHR,
              vk::CompositeAlphaPreMultipliedBitKHR, vk::CompositeAlphaPostMultipliedBitKHR}) {
            if ((caps.supportedCompositeAlpha & candidate) != 0U) { alpha = candidate; break; }
        }
        vk::ImageUsageFlags usage = vk::ImageUsageColorAttachmentBit;
        TextureUsage textureUsage = TextureUsage::RenderTarget | TextureUsage::Present;
        if ((caps.supportedUsageFlags & vk::ImageUsageTransferSourceBit) != 0U) {
            usage |= vk::ImageUsageTransferSourceBit; textureUsage = textureUsage | TextureUsage::CopySource;
        }
        if ((caps.supportedUsageFlags & vk::ImageUsageTransferDestinationBit) != 0U) {
            usage |= vk::ImageUsageTransferDestinationBit; textureUsage = textureUsage | TextureUsage::CopyDestination;
        }

        const vk::SwapchainKHR previous = slot.swapchain;
        const vk::SwapchainCreateInfoKHR info{
            vk::StructureTypeSwapchainCreateInfoKHR, nullptr, 0U, slot.surface, imageCount,
            chosen->format, chosen->colorSpace, extent, 1U, usage, vk::SharingModeExclusive,
            0U, nullptr, caps.currentTransform, alpha, presentMode, 1U, previous};
        vk::SwapchainKHR created{};
        if (!check(fn.createSwapchain(device, &info, nullptr, &created), "vkCreateSwapchainKHR", error))
            return false;
        release_swapchain_images(slot);
        if (previous) fn.destroySwapchain(device, previous, nullptr);
        release_shown(slot);
        slot.swapchain = created;

        std::uint32_t count = 0U;
        if (!check(fn.getSwapchainImages(device, created, &count, nullptr), "vkGetSwapchainImagesKHR", error))
            return false;
        std::vector<vk::Image> images(count);
        if (!check(fn.getSwapchainImages(device, created, &count, images.data()), "vkGetSwapchainImagesKHR", error))
            return false;
        slot.format = *texture_format_of(chosen->format);
        slot.width = extent.width;
        slot.height = extent.height;
        for (std::uint32_t index = 0U; index < count; ++index) {
            const auto textureIndex = allocate_slot(textures);
            auto& texture = textures[textureIndex];
            texture.alive = true;
            texture.swapchainOwned = true;
            texture.desc = {};
            texture.desc.format = slot.format;
            texture.desc.width = extent.width;
            texture.desc.height = extent.height;
            texture.desc.usage = textureUsage;
            texture.desc.debugName = slot.desc.debugName + " image " + std::to_string(index);
            texture.state = ResourceState::Undefined;
            texture.image = images[index];
            texture.memory = {};
            texture.allocationBytes = 0U;
            name_object(vk::ObjectTypeImage, texture.image, texture.desc.debugName);
            slot.images.push_back({textureIndex, texture.generation});
        }
        // Present is the resting state of every image the application does not hold, but a
        // presentable image may only be touched after vkAcquireNextImageKHR returns it: each
        // image moves Undefined -> Present on its first acquire (see acquire_next_image).
        return true;
    }

    bool unsupported(std::string_view feature, std::string* error) const {
        set_error(error, std::string("Vulkan v1.34 backend does not yet implement ") +
                         std::string(feature));
        return false;
    }
};

VulkanDevice::VulkanDevice() : VulkanDevice([] {
    const char* env=std::getenv("DVE_PSO_CACHE_FILE");
    return env && *env ? std::filesystem::path(env) : std::filesystem::path{};
}()) {}
VulkanDevice::VulkanDevice(std::filesystem::path file, VulkanRequirements& requirements)
    : impl_(std::make_unique<Impl>(std::move(file), &requirements)) {}
VulkanDevice::VulkanDevice(std::filesystem::path file)
    : impl_(std::make_unique<Impl>(std::move(file))) {}
VulkanPipelineCacheStats VulkanDevice::pipeline_cache_stats() const noexcept {
    return impl_->cacheStats;
}
bool VulkanDevice::flush_pipeline_cache() noexcept { return impl_->flush_pipeline_cache(); }
VulkanDevice::~VulkanDevice() = default;
const DeviceCapabilities& VulkanDevice::capabilities() const noexcept { return impl_->capabilities; }
TextureFormatCapabilities VulkanDevice::texture_format_capabilities(TextureFormat format) const noexcept {
    if (!impl_->physicalDevice || !impl_->fn.getFormatProperties) return {};
    // Format properties alone do not enable texture compression features in Vulkan.
    if (is_block_compressed(format)) {
        const bool bc = format == TextureFormat::BC1RGBAUnorm || format == TextureFormat::BC1RGBASrgb ||
            format == TextureFormat::BC3RGBAUnorm || format == TextureFormat::BC3RGBASrgb ||
            format == TextureFormat::BC4RUnorm || format == TextureFormat::BC5RGUnorm ||
            format == TextureFormat::BC6HRGBUfloat || format == TextureFormat::BC6HRGBSfloat ||
            format == TextureFormat::BC7RGBAUnorm || format == TextureFormat::BC7RGBASrgb;
        const bool astc = format == TextureFormat::ASTC4x4RGBAUnorm || format == TextureFormat::ASTC4x4RGBASrgb ||
            format == TextureFormat::ASTC6x6RGBAUnorm || format == TextureFormat::ASTC6x6RGBASrgb ||
            format == TextureFormat::ASTC8x8RGBAUnorm || format == TextureFormat::ASTC8x8RGBASrgb;
        if (bc && !impl_->bcCompressionEnabled) return {};
        if (astc && !impl_->astcCompressionEnabled) return {};
        if (!bc && !astc && !impl_->etcCompressionEnabled) return {};
    }
    vk::FormatProperties properties{};
    impl_->fn.getFormatProperties(impl_->physicalDevice, vulkan_format(format), &properties);
    const auto features = properties.optimalTilingFeatures;
    return {
        (features & vk::FormatFeatureSampledImageBit) != 0U,
        (features & vk::FormatFeatureStorageImageBit) != 0U,
        (features & vk::FormatFeatureStorageImageAtomicBit) != 0U,
        (features & vk::FormatFeatureColorAttachmentBit) != 0U,
        (features & vk::FormatFeatureDepthStencilAttachmentBit) != 0U,
        (features & vk::FormatFeatureSampledImageFilterLinearBit) != 0U,
        (features & vk::FormatFeatureColorAttachmentBlendBit) != 0U};
}
DeviceStatistics VulkanDevice::statistics() const noexcept { return impl_->statistics; }
DeviceStatus VulkanDevice::status() const noexcept { return impl_->status; }
std::string_view VulkanDevice::device_loss_reason() const noexcept { return impl_->reason; }

BufferHandle VulkanDevice::create_buffer(const BufferDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (desc.bytes == 0U) { set_error(error, "Vulkan buffer size must be nonzero"); return {}; }
    vk::MemoryPropertyFlags required{};
    vk::MemoryPropertyFlags preferred{};
    switch (desc.memory) {
    case MemoryDomain::DeviceLocal:
        required = vk::MemoryPropertyDeviceLocalBit;
        preferred = vk::MemoryPropertyDeviceLocalBit;
        break;
    case MemoryDomain::Upload:
        required = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        preferred = required;
        break;
    case MemoryDomain::Readback:
        required = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        preferred = required | vk::MemoryPropertyHostCachedBit;
        break;
    }
    Impl::RawBuffer raw;
    if (!impl_->create_raw_buffer(desc.bytes, vulkan_buffer_usage(desc.usage), required, preferred,
                                  raw, error)) {
        if (desc.memory == MemoryDomain::DeviceLocal) {
            // Integrated and software devices may expose only host-visible memory. The Vulkan
            // specification permits this fallback; the RHI still preserves logical domains.
            if (!impl_->create_raw_buffer(desc.bytes, vulkan_buffer_usage(desc.usage), 0U,
                                          vk::MemoryPropertyDeviceLocalBit, raw, error)) return {};
        } else return {};
    }
    const auto index = allocate_slot(impl_->buffers);
    auto& slot = impl_->buffers[index];
    slot.alive = true;
    slot.desc = desc;
    slot.state = desc.initialState;
    slot.buffer = raw.buffer;
    slot.memory = raw.memory;
    slot.allocationBytes = raw.bytes;
    slot.memoryProperties = raw.properties;
    slot.madeAfter = impl_->lastSubmitted;
    impl_->name_object(vk::ObjectTypeBuffer, raw.buffer, desc.debugName);
    ++impl_->statistics.buffersCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_buffer(BufferHandle handle, std::string* error) {
    if (!impl_->flush_uploads(error)) return false;
    auto* slot = impl_->buffer(handle, error);
    if (!slot) return false;
    impl_->forget_writes(slot->buffer);
    impl_->when_done([i = impl_.get(), buffer = slot->buffer, memory = slot->memory] {
        i->fn.destroyBuffer(i->device, buffer, nullptr);
        i->fn.freeMemory(i->device, memory, nullptr);
    });
    slot->desc = {};
    slot->buffer = {};
    slot->memory = {};
    retire_slot(*slot);
    ++impl_->statistics.buffersDestroyed;
    return true;
}

bool VulkanDevice::write_buffer(BufferHandle handle, std::size_t offset,
                                std::span<const std::byte> bytes, std::string* error) {
    if (!impl_->ready(error)) return false;
    auto* slot = impl_->buffer(handle, error);
    if (!slot) return false;
    if (!range_fits(offset, bytes.size(), slot->desc.bytes)) {
        set_error(error, "Vulkan buffer upload range exceeds allocation"); return false;
    }
    if (bytes.empty()) return true;
    if (impl_->must_queue(*slot)) {
        if (!impl_->queue_write(slot->buffer, offset, bytes, error)) return false;
        impl_->statistics.uploadedBytes += bytes.size();
        return true;
    }
    if ((slot->memoryProperties & (vk::MemoryPropertyHostVisibleBit |
                                   vk::MemoryPropertyHostCoherentBit)) ==
        (vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit)) {
        if (!impl_->map_copy(slot->memory, offset, bytes, error)) return false;
    } else {
        const vk::Buffer to = slot->buffer;
        if (!impl_->upload(bytes, [&](vk::CommandBuffer commands, vk::Buffer from, vk::DeviceSize at) {
                const vk::BufferCopy copy{at, offset, bytes.size()};
                impl_->fn.cmdCopyBuffer(commands, from, to, 1U, &copy);
                return true;
            }, error)) return false;
    }
    impl_->statistics.uploadedBytes += bytes.size();
    return true;
}

bool VulkanDevice::read_completed_buffer(BufferHandle handle, FenceHandle producer, std::span<std::byte> dst) {
    if (!fence_complete(producer)) return false;
    const auto* slot = impl_->buffer(handle, nullptr);
    constexpr auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
    return slot && !dst.empty() && dst.size() <= slot->desc.bytes &&
        (slot->memoryProperties & host) == host && impl_->map_read(slot->memory, 0U, dst, nullptr);
}

bool VulkanDevice::read_buffer(BufferHandle handle, std::size_t offset,
                               std::span<std::byte> destination, std::string* error) {
    if (!impl_->ready(error)) return false;
    const auto* slot = impl_->buffer(handle, error);
    if (!slot) return false;
    if (!range_fits(offset, destination.size(), slot->desc.bytes)) {
        set_error(error, "Vulkan buffer readback range exceeds allocation"); return false;
    }
    if (destination.empty()) return true;
    if (!impl_->settle(error)) return false;
    if ((slot->memoryProperties & (vk::MemoryPropertyHostVisibleBit |
                                   vk::MemoryPropertyHostCoherentBit)) ==
        (vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit)) {
        if (!impl_->map_read(slot->memory, offset, destination, error)) return false;
    } else {
        Impl::RawBuffer staging;
        const auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        if (!impl_->create_raw_buffer(destination.size(), vk::BufferUsageTransferDestinationBit,
                                      host, host | vk::MemoryPropertyHostCachedBit,
                                      staging, error)) return false;
        const bool copied = impl_->immediate_copy(slot->buffer, offset, staging.buffer, 0U,
                                                  destination.size(), error) &&
                            impl_->map_read(staging.memory, 0U, destination, error);
        impl_->destroy_raw_buffer(staging);
        if (!copied) return false;
    }
    impl_->statistics.readbackBytes += destination.size();
    return true;
}

bool VulkanDevice::write_texture(TextureHandle handle, std::uint32_t mipLevel,
                                 std::uint32_t arrayLayer, std::span<const std::byte> bytes,
                                 std::size_t rowPitchBytes, std::string* error) {
    if (!impl_->ready(error)) return false;
    auto* slot = impl_->texture(handle, error);
    if (!slot) return false;
    if (!has_usage(slot->desc.usage, TextureUsage::CopyDestination)) {
        set_error(error, "Vulkan texture lacks CopyDestination usage"); return false;
    }
    if (mipLevel >= slot->desc.mipLevels || arrayLayer >= slot->desc.arrayLayers) {
        set_error(error, "Vulkan texture upload subresource is out of range"); return false;
    }
    const bool compressed = is_block_compressed(slot->desc.format);
    const std::size_t pixelBytes = texture_pixel_bytes(slot->desc.format);
    const std::uint32_t width = mip_dimension(slot->desc.width, mipLevel);
    const std::uint32_t height = mip_dimension(slot->desc.height, mipLevel);
    const std::size_t tightPitch = texture_row_bytes(slot->desc.format, width);
    const std::size_t rows = texture_rows(slot->desc.format, height);
    if ((compressed && rowPitchBytes != tightPitch) ||
        (!compressed && (rowPitchBytes < tightPitch || rowPitchBytes % pixelBytes != 0U)) ||
        bytes.size() < rowPitchBytes * rows) {
        set_error(error, "Vulkan texture upload row pitch or byte span is invalid"); return false;
    }
    // Of a 3D texture all slices, one after the other
    const std::uint32_t slices = slot->desc.dimension == TextureDimension::Texture3D ? mip_dimension(slot->desc.depth, mipLevel) : 1U;
    if (bytes.size() < rowPitchBytes * rows * slices) {
        set_error(error, "Vulkan 3D texture upload needs every slice"); return false;
    }
    const std::size_t stagingBytes = rowPitchBytes * rows * slices;
    const ResourceState original = slot->state;
    const bool ok = impl_->upload(bytes.first(stagingBytes), [&](vk::CommandBuffer commandBuffer, vk::Buffer source, vk::DeviceSize at) {
        if (slot->state != ResourceState::CopyDestination &&
            !impl_->image_barrier(commandBuffer, *slot, slot->state,
                                  ResourceState::CopyDestination, error)) return false;
        const vk::BufferImageCopy copy{
            at, compressed ? 0U : static_cast<std::uint32_t>(rowPitchBytes / pixelBytes),
            compressed ? 0U : height,
            {image_aspect(slot->desc.format), mipLevel, arrayLayer, 1U},
            {0, 0}, 0, {width, height, slices}};
        impl_->fn.cmdCopyBufferToImage(commandBuffer, source, slot->image,
                                      vk::ImageLayoutTransferDestinationOptimal, 1U, &copy);
        if (original != ResourceState::Undefined && original != ResourceState::CopyDestination)
            return impl_->image_barrier(commandBuffer, *slot,
                                        ResourceState::CopyDestination, original, error);
        return true;
    }, error);
    if (ok) impl_->statistics.uploadedBytes += stagingBytes;
    return ok;
}

bool VulkanDevice::read_texture(TextureHandle handle, std::uint32_t mipLevel,
                                std::uint32_t arrayLayer, std::span<std::byte> destination,
                                std::size_t rowPitchBytes, std::string* error) {
    if (!impl_->ready(error)) return false;
    auto* slot = impl_->texture(handle, error);
    if (!slot) return false;
    if (!has_usage(slot->desc.usage, TextureUsage::CopySource)) {
        set_error(error, "Vulkan texture lacks CopySource usage"); return false;
    }
    if (slot->state == ResourceState::Undefined) {
        set_error(error, "Vulkan texture cannot be read while undefined"); return false;
    }
    if (mipLevel >= slot->desc.mipLevels || arrayLayer >= slot->desc.arrayLayers) {
        set_error(error, "Vulkan texture readback subresource is out of range"); return false;
    }
    const bool compressed = is_block_compressed(slot->desc.format);
    const std::size_t pixelBytes = texture_pixel_bytes(slot->desc.format);
    const std::uint32_t width = mip_dimension(slot->desc.width, mipLevel);
    const std::uint32_t height = mip_dimension(slot->desc.height, mipLevel);
    const std::size_t tightPitch = texture_row_bytes(slot->desc.format, width);
    const std::size_t rows = texture_rows(slot->desc.format, height);
    const std::size_t stagingBytes = rowPitchBytes * rows;
    if ((compressed && rowPitchBytes != tightPitch) ||
        (!compressed && (rowPitchBytes < tightPitch || rowPitchBytes % pixelBytes != 0U)) ||
        destination.size() < stagingBytes) {
        set_error(error, "Vulkan texture readback row pitch or byte span is invalid"); return false;
    }
    Impl::RawBuffer staging;
    const auto host = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
    if (!impl_->create_raw_buffer(stagingBytes, vk::BufferUsageTransferDestinationBit,
                                  host, host | vk::MemoryPropertyHostCachedBit,
                                  staging, error)) return false;
    const ResourceState original = slot->state;
    bool ok = impl_->record_immediate([&](vk::CommandBuffer commandBuffer) {
        if (slot->state != ResourceState::CopySource &&
            !impl_->image_barrier(commandBuffer, *slot, slot->state,
                                  ResourceState::CopySource, error)) return false;
        const vk::BufferImageCopy copy{
            0U, compressed ? 0U : static_cast<std::uint32_t>(rowPitchBytes / pixelBytes),
            compressed ? 0U : height,
            {image_aspect(slot->desc.format), mipLevel, arrayLayer, 1U},
            {0, 0}, 0, {width, height, 1U}};
        impl_->fn.cmdCopyImageToBuffer(commandBuffer, slot->image,
                                      vk::ImageLayoutTransferSourceOptimal,
                                      staging.buffer, 1U, &copy);
        if (original != ResourceState::CopySource)
            return impl_->image_barrier(commandBuffer, *slot,
                                        ResourceState::CopySource, original, error);
        return true;
    }, error);
    if (ok) ok = impl_->map_read(staging.memory, 0U, destination.first(stagingBytes), error);
    impl_->destroy_raw_buffer(staging);
    if (ok) impl_->statistics.readbackBytes += stagingBytes;
    return ok;
}

TextureHandle VulkanDevice::create_texture(const TextureDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (desc.width == 0U || desc.height == 0U || desc.depth == 0U ||
        desc.mipLevels == 0U || desc.arrayLayers == 0U ||
        desc.usage == TextureUsage::NoUsage ||
        (desc.dimension == TextureDimension::Texture3D && desc.arrayLayers != 1U) ||
        (desc.dimension == TextureDimension::TextureCube &&
         (desc.width != desc.height || desc.depth != 1U || desc.arrayLayers != 6U))) {
        set_error(error, "Vulkan texture description is invalid"); return {};
    }
    vk::Image image{}; vk::DeviceMemory memory{}; vk::DeviceSize allocationBytes{};
    if (!impl_->create_native_image(desc, image, memory, allocationBytes, error)) return {};
    const auto index = allocate_slot(impl_->textures);
    auto& slot = impl_->textures[index];
    slot.alive = true; slot.desc = desc; slot.state = ResourceState::Undefined;
    slot.image = image; slot.memory = memory; slot.allocationBytes = allocationBytes;
    impl_->name_object(vk::ObjectTypeImage, image, desc.debugName);
    if (desc.initialState != ResourceState::Undefined) {
        const auto first = [&](vk::CommandBuffer commandBuffer) {
            return impl_->image_barrier(commandBuffer, slot, ResourceState::Undefined,
                                        desc.initialState, error);
        };
        if (!(impl_->uploadDepth > 0 ? impl_->upload_commands(error) && first(impl_->uploadCommands)
                                     : impl_->record_immediate(first, error))) {
            impl_->fn.destroyImage(impl_->device, slot.image, nullptr);
            impl_->fn.freeMemory(impl_->device, slot.memory, nullptr);
            retire_slot(slot); return {};
        }
    }
    ++impl_->statistics.texturesCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_texture(TextureHandle handle, std::string* error) {
    if (!impl_->flush_uploads(error)) return false;
    auto* slot = impl_->texture(handle, error); if (!slot) return false;
    if (slot->swapchainOwned) { set_error(error, "swapchain images are owned by their swapchain"); return false; }
    for (const auto& view : impl_->textureViews) {
        if (view.alive && view.desc.texture == handle) {
            set_error(error, "Vulkan texture still has a live view"); return false;
        }
    }
    auto detachedFbs = impl_->detach_framebuffers_for_view(slot->attachmentView);
    const vk::ImageView attachmentView = slot->attachmentView;
    slot->attachmentView = {};
    impl_->when_done([i = impl_.get(), fbs = std::move(detachedFbs), attachmentView,
                      image = slot->image, memory = slot->memory] {
        for (vk::Framebuffer fb : fbs) if (fb) i->fn.destroyFramebuffer(i->device, fb, nullptr);
        if (attachmentView) i->fn.destroyImageView(i->device, attachmentView, nullptr);
        i->fn.destroyImage(i->device, image, nullptr);
        i->fn.freeMemory(i->device, memory, nullptr);
    });
    slot->desc = {}; slot->image = {}; slot->memory = {}; retire_slot(*slot);
    ++impl_->statistics.texturesDestroyed;
    return true;
}

TextureViewHandle VulkanDevice::create_texture_view(const TextureViewDesc& desc,
                                                     std::string* error) {
    if (!impl_->ready(error)) return {};
    const auto* texture = impl_->texture(desc.texture, error); if (!texture) return {};
    const TextureViewDimension resolvedDimension = desc.dimension == TextureViewDimension::Automatic
        ? (texture->desc.dimension == TextureDimension::Texture3D
               ? TextureViewDimension::Texture3D
               : texture->desc.dimension == TextureDimension::TextureCube
                     ? TextureViewDimension::TextureCube
                     : texture->desc.arrayLayers > 1U
                           ? TextureViewDimension::Texture2DArray
                           : TextureViewDimension::Texture2D)
        : desc.dimension;
    const bool dimensionValid =
        (resolvedDimension == TextureViewDimension::Texture3D &&
         texture->desc.dimension == TextureDimension::Texture3D && desc.baseLayer == 0U &&
         desc.layerCount == 1U) ||
        (resolvedDimension == TextureViewDimension::TextureCube &&
         texture->desc.dimension == TextureDimension::TextureCube && desc.baseLayer == 0U &&
         desc.layerCount == 6U) ||
        (resolvedDimension == TextureViewDimension::Texture2D &&
         texture->desc.dimension == TextureDimension::Texture2D && desc.layerCount == 1U) ||
        (resolvedDimension == TextureViewDimension::Texture2DArray &&
         texture->desc.dimension == TextureDimension::Texture2D);
    if (desc.mipCount == 0U || desc.layerCount == 0U || !dimensionValid ||
        desc.baseMip >= texture->desc.mipLevels ||
        desc.mipCount > texture->desc.mipLevels - desc.baseMip ||
        desc.baseLayer >= texture->desc.arrayLayers ||
        desc.layerCount > texture->desc.arrayLayers - desc.baseLayer) {
        set_error(error, "Vulkan texture-view range is invalid"); return {};
    }
    vk::ImageView view{};
    if (!impl_->create_native_view(*texture, desc.baseMip, desc.mipCount,
                                   desc.baseLayer, desc.layerCount, resolvedDimension,
                                   view, error)) return {};
    const auto index = allocate_slot(impl_->textureViews);
    auto& slot = impl_->textureViews[index];
    slot.alive = true; slot.desc = desc; slot.view = view;
    ++impl_->statistics.textureViewsCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_texture_view(TextureViewHandle handle, std::string* error) {
    auto* slot = impl_->texture_view(handle, error); if (!slot) return false;
    impl_->when_done([i = impl_.get(), view = slot->view] { i->fn.destroyImageView(i->device, view, nullptr); });
    slot->desc = {}; slot->view = {}; retire_slot(*slot);
    ++impl_->statistics.textureViewsDestroyed;
    return true;
}

SamplerHandle VulkanDevice::create_sampler(const SamplerDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (!std::isfinite(desc.minimumLod) || !std::isfinite(desc.maximumLod) ||
        !std::isfinite(desc.mipLodBias) || !std::isfinite(desc.maximumAnisotropy) ||
        desc.minimumLod > desc.maximumLod || desc.maximumAnisotropy < 1.0F ||
        (desc.anisotropy && (!impl_->samplerAnisotropyEnabled ||
                             desc.maximumAnisotropy > impl_->capabilities.maxSamplerAnisotropy)) ||
        static_cast<std::uint8_t>(desc.comparisonOp) > static_cast<std::uint8_t>(CompareOp::AlwaysPass)) {
        set_error(error, "Vulkan sampler description is invalid or requests unsupported anisotropy");
        return {};
    }
    const vk::SamplerCreateInfo info{
        vk::StructureTypeSamplerCreateInfo, nullptr, 0U,
        vulkan_filter(desc.magFilter), vulkan_filter(desc.minFilter),
        vulkan_mipmap_filter(desc.mipmapFilter),
        vulkan_address_mode(desc.addressU), vulkan_address_mode(desc.addressV),
        vulkan_address_mode(desc.addressW), desc.mipLodBias,
        desc.anisotropy ? 1U : 0U, desc.anisotropy ? desc.maximumAnisotropy : 1.0F,
        desc.comparison ? 1U : 0U,
        desc.comparison ? vulkan_compare(desc.comparisonOp) : vk::CompareAlways,
        desc.minimumLod, desc.maximumLod, vk::BorderColorFloatTransparentBlack, 0U};
    vk::Sampler sampler{};
    if (!impl_->check(impl_->fn.createSampler(impl_->device, &info, nullptr, &sampler),
                      "vkCreateSampler", error)) return {};
    const auto index = allocate_slot(impl_->samplers);
    auto& slot = impl_->samplers[index];
    slot.alive = true; slot.desc = desc; slot.sampler = sampler;
    ++impl_->statistics.samplersCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_sampler(SamplerHandle handle, std::string* error) {
    auto* slot = impl_->sampler(handle, error); if (!slot) return false;
    for (const auto& group : impl_->bindGroups) {
        if (!group.alive) continue;
        for (const auto& entry : group.desc.entries) {
            if (entry.sampler == handle) {
                set_error(error, "Vulkan sampler is retained by a live bind group");
                return false;
            }
        }
    }
    impl_->when_done([i = impl_.get(), sampler = slot->sampler] { i->fn.destroySampler(i->device, sampler, nullptr); });
    slot->desc = {}; slot->sampler = {}; retire_slot(*slot);
    ++impl_->statistics.samplersDestroyed;
    return true;
}

SwapchainHandle VulkanDevice::create_swapchain(const SwapchainDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (!impl_->capabilities.presentation) {
        set_error(error, impl_->surfaceExtension
            ? "Vulkan adapter does not support VK_KHR_swapchain"
            : "Vulkan loader does not provide VK_KHR_surface");
        return {};
    }
    if (desc.width == 0U || desc.height == 0U || desc.imageCount < 2U || desc.imageCount > 4U) {
        set_error(error, "swapchain requires positive dimensions and two to four images"); return {};
    }
    Impl::SwapchainSlot candidate;
    candidate.desc = desc;
    if (!impl_->create_surface(desc.surface, candidate.surface, error)) return {};
    const auto discard = [&] {
        if (candidate.swapchain) impl_->fn.destroySwapchain(impl_->device, candidate.swapchain, nullptr);
        if (candidate.acquireFence) impl_->fn.destroyFence(impl_->device, candidate.acquireFence, nullptr);
        impl_->fn.destroySurface(impl_->instance, candidate.surface, nullptr);
    };
    vk::Bool32 supported = 0U;
    if (!impl_->check(impl_->fn.getSurfaceSupport(impl_->physicalDevice, impl_->queueFamily,
                                                  candidate.surface, &supported),
                      "vkGetPhysicalDeviceSurfaceSupportKHR", error)) { discard(); return {}; }
    if (supported == 0U) {
        set_error(error, "the Vulkan graphics queue cannot present to this window");
        discard(); return {};
    }
    const vk::FenceCreateInfo fenceInfo{vk::StructureTypeFenceCreateInfo, nullptr, 0U};
    if (!impl_->check(impl_->fn.createFence(impl_->device, &fenceInfo, nullptr, &candidate.acquireFence),
                      "vkCreateFence(acquire)", error)) { discard(); return {}; }
    const auto index = allocate_slot(impl_->swapchains);
    auto& slot = impl_->swapchains[index];
    const std::uint32_t generation = slot.generation;
    slot = std::move(candidate);
    slot.generation = generation;
    slot.alive = true;
    if (!impl_->build_swapchain(slot, desc.width, desc.height, error)) {
        impl_->release_swapchain_images(slot);
        if (slot.swapchain) impl_->fn.destroySwapchain(impl_->device, slot.swapchain, nullptr);
        impl_->fn.destroyFence(impl_->device, slot.acquireFence, nullptr);
        impl_->fn.destroySurface(impl_->instance, slot.surface, nullptr);
        slot.swapchain = {}; slot.acquireFence = {}; slot.surface = {}; slot.desc = {};
        retire_slot(slot);
        return {};
    }
    ++impl_->statistics.swapchainsCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_swapchain(SwapchainHandle handle, std::string* error) {
    auto* slot = impl_->swapchain_slot(handle, error); if (!slot) return false;
    for (const TextureHandle image : slot->images) {
        for (const auto& view : impl_->textureViews) {
            if (view.alive && view.desc.texture == image) {
                set_error(error, "a swapchain image still has a live view"); return false;
            }
        }
    }
    wait_idle();
    impl_->release_swapchain_images(*slot);
    if (slot->swapchain) impl_->fn.destroySwapchain(impl_->device, slot->swapchain, nullptr);
    impl_->release_shown(*slot);
    if (slot->acquireFence) impl_->fn.destroyFence(impl_->device, slot->acquireFence, nullptr);
    if (slot->surface) impl_->fn.destroySurface(impl_->instance, slot->surface, nullptr);
    slot->swapchain = {}; slot->acquireFence = {}; slot->surface = {}; slot->desc = {};
    retire_slot(*slot);
    ++impl_->statistics.swapchainsDestroyed;
    return true;
}

bool VulkanDevice::resize_swapchain(SwapchainHandle handle, std::uint32_t width, std::uint32_t height,
                                    std::string* error) {
    if (!impl_->ready(error)) return false;
    auto* slot = impl_->swapchain_slot(handle, error); if (!slot) return false;
    if (slot->acquired) { set_error(error, "cannot resize a swapchain while an image is acquired"); return false; }
    if (width == 0U || height == 0U) { set_error(error, "swapchain resize needs a nonzero size"); return false; }
    for (const TextureHandle image : slot->images) {
        for (const auto& view : impl_->textureViews) {
            if (view.alive && view.desc.texture == image) {
                set_error(error, "a swapchain image still has a live view"); return false;
            }
        }
    }
    wait_idle();
    slot->desc.width = width;
    slot->desc.height = height;
    return impl_->build_swapchain(*slot, width, height, error);
}

std::uint32_t VulkanDevice::swapchain_image_count(SwapchainHandle handle) const noexcept {
    if (!handle || handle.index >= impl_->swapchains.size()) return 0U;
    const auto& slot = impl_->swapchains[handle.index];
    return slot.alive && slot.generation == handle.generation
        ? static_cast<std::uint32_t>(slot.images.size()) : 0U;
}

TextureFormat VulkanDevice::swapchain_format(SwapchainHandle handle) const noexcept {
    if (!handle || handle.index >= impl_->swapchains.size()) return TextureFormat::BGRA8Unorm;
    const auto& slot = impl_->swapchains[handle.index];
    return slot.alive && slot.generation == handle.generation ? slot.format : TextureFormat::BGRA8Unorm;
}

bool VulkanDevice::swapchain_size(SwapchainHandle handle, std::uint32_t& width, std::uint32_t& height) const noexcept {
    width = height = 0U;
    if (!handle || handle.index >= impl_->swapchains.size()) return false;
    const auto& slot = impl_->swapchains[handle.index];
    if (!slot.alive || slot.generation != handle.generation) return false;
    width = slot.width; height = slot.height;
    return true;
}

AcquiredSwapchainImage VulkanDevice::acquire_next_image(SwapchainHandle handle, std::string* error) {
    if (!impl_->ready(error)) return {};
    auto* slot = impl_->swapchain_slot(handle, error); if (!slot) return {};
    if (slot->acquired) { set_error(error, "swapchain image already acquired"); return {}; }
    std::uint32_t index = 0U;
    // A fence (not a semaphore) because the RHI's submit() completes on the CPU timeline:
    // waiting here guarantees the presentation engine released the image before recording.
    const vk::Result result = impl_->fn.acquireNextImage(impl_->device, slot->swapchain,
        std::numeric_limits<std::uint64_t>::max(), vk::Semaphore{}, slot->acquireFence, &index);
    AcquiredSwapchainImage acquired;
    if (result == vk::ErrorOutOfDateKHR) { acquired.outOfDate = true; return acquired; }
    if (result != vk::Success && result != vk::SuboptimalKHR) {
        (void)impl_->check(result, "vkAcquireNextImageKHR", error); return {};
    }
    if (!impl_->check(impl_->fn.waitForFences(impl_->device, 1U, &slot->acquireFence, 1U,
                                              std::numeric_limits<std::uint64_t>::max()),
                      "vkWaitForFences(acquire)", error) ||
        !impl_->check(impl_->fn.resetFences(impl_->device, 1U, &slot->acquireFence),
                      "vkResetFences(acquire)", error)) return {};
    if (index >= slot->images.size()) { set_error(error, "driver returned an invalid swapchain image index"); return {}; }
    slot->acquired = true;
    slot->acquiredIndex = index;
    if (auto* image = impl_->texture(slot->images[index], error); image != nullptr &&
        image->state == ResourceState::Undefined) {
        if (!impl_->record_immediate([&](vk::CommandBuffer commandBuffer) {
                return impl_->image_barrier(commandBuffer, *image, ResourceState::Undefined,
                                            ResourceState::Present, error);
            }, error)) { slot->acquired = false; return {}; }
    }
    acquired.texture = slot->images[index];
    acquired.imageIndex = index;
    acquired.suboptimal = result == vk::SuboptimalKHR;
    return acquired;
}

PresentResult VulkanDevice::present(SwapchainHandle handle, FenceHandle waitFence, std::string* error) {
    if (!impl_->ready(error)) return PresentResult::DeviceLost;
    auto* slot = impl_->swapchain_slot(handle, error); if (!slot) return PresentResult::Error;
    if (!slot->acquired) { set_error(error, "present called without acquiring an image"); return PresentResult::Error; }
    if (waitFence && !impl_->overlap && !fence_complete(waitFence)) { set_error(error, "present wait fence is incomplete"); return PresentResult::Error; }
    const auto* image = impl_->texture(slot->images[slot->acquiredIndex], error);
    if (!image) return PresentResult::Error;
    if (image->state != ResourceState::Present) {
        set_error(error, "swapchain image is not in Present state"); return PresentResult::Error;
    }
    slot->acquired = false;
    vk::Semaphore drawn{};
    if (impl_->overlap) { // the picture is shown when the work submitted so far is done: a signal waits for all of it
        if (slot->drawn.size() < slot->images.size()) slot->drawn.resize(slot->images.size());
        vk::Semaphore& kept = slot->drawn[slot->acquiredIndex]; const vk::SemaphoreCreateInfo made{vk::StructureTypeSemaphoreCreateInfo, nullptr, 0U};
        if (!kept && !impl_->check(impl_->fn.createSemaphore(impl_->device, &made, nullptr, &kept), "vkCreateSemaphore", error)) return PresentResult::Error;
        const vk::SubmitInfo signal{vk::StructureTypeSubmitInfo, nullptr, 0U, nullptr, nullptr, 0U, nullptr, 1U, &kept};
        if (!impl_->check(impl_->fn.queueSubmit(impl_->queue, 1U, &signal, vk::Fence{}), "vkQueueSubmit(present)", error)) return PresentResult::Error;
        drawn = kept;
    }
    vk::Result presentResult = vk::Success;
    const vk::PresentInfoKHR info{vk::StructureTypePresentInfoKHR, nullptr, drawn ? 1U : 0U, drawn ? &drawn : nullptr, 1U,
                                  &slot->swapchain, &slot->acquiredIndex, &presentResult};
    const vk::Result result = impl_->fn.queuePresent(impl_->queue, &info);
    if (result == vk::Success) { ++impl_->statistics.presents; return PresentResult::Presented; }
    if (result == vk::SuboptimalKHR) { ++impl_->statistics.presents; return PresentResult::Suboptimal; }
    if (result == vk::ErrorOutOfDateKHR) return PresentResult::OutOfDate;
    (void)impl_->check(result, "vkQueuePresentKHR", error);
    return result == vk::ErrorDeviceLost ? PresentResult::DeviceLost : PresentResult::Error;
}

std::uint64_t VulkanDevice::validation_warning_count() const noexcept {
    return impl_->validationCounters.warnings.load();
}
std::uint64_t VulkanDevice::validation_error_count() const noexcept {
    return impl_->validationCounters.errors.load();
}
bool VulkanDevice::validation_enabled() const noexcept { return impl_->validationLayer; }
BindGroupLayoutHandle VulkanDevice::create_bind_group_layout(
    const BindGroupLayoutDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (desc.bindings.empty()) {
        set_error(error, "Vulkan bind-group layout must contain at least one binding"); return {};
    }
    std::vector<std::uint32_t> seen;
    std::vector<vk::DescriptorSetLayoutBinding> native;
    seen.reserve(desc.bindings.size()); native.reserve(desc.bindings.size());
    for (const auto& binding : desc.bindings) {
        if (binding.visibility == ShaderStage::NoStage ||
            std::find(seen.begin(), seen.end(), binding.binding) != seen.end()) {
            set_error(error, "Vulkan bind-group layout has empty visibility or duplicate bindings");
            return {};
        }
        seen.push_back(binding.binding);
        native.push_back({binding.binding, vulkan_descriptor_type(binding.type), 1U,
                          vulkan_shader_stages(binding.visibility), nullptr});
    }
    vk::DescriptorSetLayout layout{};
    const vk::DescriptorSetLayoutCreateInfo info{
        vk::StructureTypeDescriptorSetLayoutCreateInfo, nullptr, 0U,
        static_cast<std::uint32_t>(native.size()), native.data()};
    if (!impl_->check(impl_->fn.createDescriptorSetLayout(impl_->device, &info, nullptr, &layout),
                      "vkCreateDescriptorSetLayout", error)) return {};
    const auto index = allocate_slot(impl_->bindGroupLayouts);
    auto& slot = impl_->bindGroupLayouts[index];
    slot.alive = true; slot.desc = desc; slot.layout = layout;
    ++impl_->statistics.bindGroupLayoutsCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_bind_group_layout(BindGroupLayoutHandle handle, std::string* error) {
    auto* slot = impl_->bind_group_layout(handle, error); if (!slot) return false;
    for (const auto& group : impl_->bindGroups)
        if (group.alive && group.desc.layout == handle) {
            set_error(error, "Vulkan bind-group layout is retained by a live bind group"); return false;
        }
    for (const auto& pipeline : impl_->computePipelines)
        if (pipeline.alive && std::find(pipeline.desc.bindGroupLayouts.begin(),
                                       pipeline.desc.bindGroupLayouts.end(), handle) !=
                              pipeline.desc.bindGroupLayouts.end()) {
            set_error(error, "Vulkan bind-group layout is retained by a live compute pipeline");
            return false;
        }
    for (const auto& pipeline : impl_->graphicsPipelines)
        if (pipeline.alive && std::find(pipeline.desc.bindGroupLayouts.begin(),
                                       pipeline.desc.bindGroupLayouts.end(), handle) !=
                              pipeline.desc.bindGroupLayouts.end()) {
            set_error(error, "Vulkan bind-group layout is retained by a live graphics pipeline");
            return false;
        }
    impl_->fn.destroyDescriptorSetLayout(impl_->device, slot->layout, nullptr);
    slot->desc = {}; slot->layout = {}; retire_slot(*slot);
    ++impl_->statistics.bindGroupLayoutsDestroyed;
    return true;
}

RayStructureHandle VulkanDevice::create_ray_shape(const RayShapeDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (!impl_->capabilities.rayQueries || desc.corners.size() < 9U || desc.corners.size() % 3U != 0U || desc.indices.empty() || desc.indices.size() % 3U != 0U ||
        *std::max_element(desc.indices.begin(), desc.indices.end()) >= desc.corners.size() / 3U) { set_error(error, "Vulkan ray shape needs ray hardware and whole triangles"); return {}; }
    Impl::RawBuffer corners, indices; RayStructureHandle made;
    if (impl_->ray_input(std::as_bytes(desc.corners), corners, error) && impl_->ray_input(std::as_bytes(desc.indices), indices, error)) {
        vk::AccelerationGeometry g{vk::StructureTypeAccelerationGeometry, nullptr, 0, {}, desc.holes ? 0U : 1U};
        g.geometry.triangles = {vk::StructureTypeAccelerationTriangles, nullptr, vk::FormatR32G32B32Sfloat, impl_->address_of(corners), 12U, static_cast<std::uint32_t>(desc.corners.size() / 3U - 1U), vulkan_index_type(IndexFormat::Uint32), impl_->address_of(indices), 0U};
        made = impl_->build_rays(g, static_cast<std::uint32_t>(desc.indices.size() / 3U), false, desc.debugName, error);
    }
    impl_->let_go(corners, desc.corners.size_bytes(), Impl::kRayInput); impl_->let_go(indices, desc.indices.size_bytes(), Impl::kRayInput); return made;
}

RayStructureHandle VulkanDevice::create_ray_scene(std::span<const RayInstance> instances, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (!impl_->capabilities.rayQueries) { set_error(error, "this Vulkan device has no ray hardware"); return {}; }
    std::vector<vk::AccelerationInstance> native; native.reserve(instances.size() + 1U);
    for (const RayInstance& i : instances) {
        const auto* shape = impl_->ray_structure(i.shape, error); if (!shape) return {};
        vk::AccelerationInstance n{}; std::copy(i.rows.begin(), i.rows.end(), n.rows); n.indexAndMask = (i.index & 0xFFFFFFU) | 0xFF000000U; n.recordAndFlags = 1U << 24U; n.structure = shape->address; native.push_back(n); // seen from both sides
    }
    const auto count = static_cast<std::uint32_t>(native.size()); if (native.empty()) native.push_back({}); // an empty scene still needs an address
    Impl::RawBuffer data; RayStructureHandle made;
    if (impl_->ray_input(std::as_bytes(std::span(native)), data, error)) {
        vk::AccelerationGeometry g{vk::StructureTypeAccelerationGeometry, nullptr, 2, {}, 0U}; g.geometry.instances = {vk::StructureTypeAccelerationInstances, nullptr, 0U, impl_->address_of(data)};
        made = impl_->build_rays(g, count, true, "ray scene", error);
    }
    impl_->let_go(data, native.size() * sizeof(native[0]), Impl::kRayInput); return made;
}

bool VulkanDevice::destroy_ray_structure(RayStructureHandle handle, std::string* error) {
    auto* slot = impl_->ray_structure(handle, error); if (!slot) return false;
    impl_->when_done([i = impl_.get(), structure = slot->structure, memory = slot->memory, bytes = slot->bytes]() mutable { i->rays.destroy(i->device, structure, nullptr); i->ray_done(memory, bytes, Impl::kRayStored); });
    slot->structure = {}; slot->memory = {}; retire_slot(*slot); return true;
}

BindGroupHandle VulkanDevice::create_bind_group(const BindGroupDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    const auto* layout = impl_->bind_group_layout(desc.layout, error); if (!layout) return {};
    if (desc.entries.size() != layout->desc.bindings.size()) {
        set_error(error, "Vulkan bind group must provide exactly one entry per layout binding");
        return {};
    }
    std::vector<vk::DescriptorPoolSize> poolSizes;
    std::vector<vk::WriteDescriptorSet> writes;
    std::vector<vk::DescriptorBufferInfo> bufferInfos;
    std::vector<vk::DescriptorImageInfo> imageInfos;
    std::vector<std::uint32_t> seen;
    poolSizes.reserve(layout->desc.bindings.size()); writes.reserve(desc.entries.size());
    bufferInfos.reserve(desc.entries.size()); imageInfos.reserve(desc.entries.size());
    std::vector<vk::WriteAcceleration> rayInfos; rayInfos.reserve(desc.entries.size());
    seen.reserve(desc.entries.size());
    for (const auto& entry : desc.entries) {
        if (std::find(seen.begin(), seen.end(), entry.binding) != seen.end()) {
            set_error(error, "Vulkan bind group contains duplicate entries"); return {};
        }
        seen.push_back(entry.binding);
        const auto bindingIt = std::find_if(layout->desc.bindings.begin(), layout->desc.bindings.end(),
            [&](const BindGroupLayoutBinding& binding) { return binding.binding == entry.binding; });
        if (bindingIt == layout->desc.bindings.end()) {
            set_error(error, "Vulkan bind-group entry does not exist in its layout"); return {};
        }
        const vk::DescriptorType descriptorType = vulkan_descriptor_type(bindingIt->type);
        const auto poolIt = std::find_if(poolSizes.begin(), poolSizes.end(),
            [&](const vk::DescriptorPoolSize& size) { return size.type == descriptorType; });
        if (poolIt == poolSizes.end()) poolSizes.push_back({descriptorType, 1U});
        else ++poolIt->descriptorCount;
        if (bindingIt->type == BindingType::UniformBuffer ||
            bindingIt->type == BindingType::StorageBufferReadOnly ||
            bindingIt->type == BindingType::StorageBufferReadWrite) {
            const auto* resource = impl_->buffer(entry.buffer, error); if (!resource) return {};
            if (entry.textureView || entry.sampler) {
                set_error(error, "Vulkan buffer binding also supplied a texture view or sampler"); return {};
            }
            const std::size_t bytes = entry.bytes == 0U
                ? resource->desc.bytes - std::min(entry.offset, resource->desc.bytes) : entry.bytes;
            if (bytes == 0U || !range_fits(entry.offset, bytes, resource->desc.bytes)) {
                set_error(error, "Vulkan bind-group buffer range exceeds allocation"); return {};
            }
            const BufferUsage required = bindingIt->type == BindingType::UniformBuffer
                ? BufferUsage::Constant : BufferUsage::Storage;
            if (!has_usage(resource->desc.usage, required)) {
                set_error(error, "Vulkan bind-group buffer lacks required usage"); return {};
            }
            bufferInfos.push_back({resource->buffer, entry.offset, bytes});
            writes.push_back({vk::StructureTypeWriteDescriptorSet, nullptr, 0U, entry.binding, 0U,
                              1U, descriptorType, nullptr, &bufferInfos.back(), nullptr});
        } else if (bindingIt->type == BindingType::StorageTexture) {
            auto* view = impl_->texture_view(entry.textureView, error); if (!view) return {};
            const auto* resource = impl_->texture(view->desc.texture, error); if (!resource) return {};
            if (entry.buffer || entry.sampler || !has_usage(resource->desc.usage, TextureUsage::Storage)) {
                set_error(error, "Vulkan storage-texture binding is invalid"); return {};
            }
            imageInfos.push_back({0U, view->view, vk::ImageLayoutGeneral});
            writes.push_back({vk::StructureTypeWriteDescriptorSet, nullptr, 0U, entry.binding, 0U,
                              1U, descriptorType, &imageInfos.back(), nullptr, nullptr});
        } else if (bindingIt->type == BindingType::SampledTexture ||
                   bindingIt->type == BindingType::SampledImage) {
            auto* view = impl_->texture_view(entry.textureView, error); if (!view) return {};
            const auto* resource = impl_->texture(view->desc.texture, error); if (!resource) return {};
            if (entry.buffer || !has_usage(resource->desc.usage, TextureUsage::Sampled)) {
                set_error(error, "Vulkan sampled texture/image binding is invalid"); return {};
            }
            vk::Sampler nativeSampler{};
            if (bindingIt->type == BindingType::SampledTexture) {
                const auto* sampler = impl_->sampler(entry.sampler, error); if (!sampler) return {};
                nativeSampler = sampler->sampler;
            } else if (entry.sampler) {
                set_error(error, "Vulkan sampled-image binding cannot include a sampler"); return {};
            }
            imageInfos.push_back({nativeSampler, view->view, vk::ImageLayoutShaderReadOnlyOptimal});
            writes.push_back({vk::StructureTypeWriteDescriptorSet, nullptr, 0U, entry.binding, 0U,
                              1U, descriptorType, &imageInfos.back(), nullptr, nullptr});
        } else if (bindingIt->type == BindingType::Sampler) {
            const auto* sampler = impl_->sampler(entry.sampler, error); if (!sampler) return {};
            if (entry.buffer || entry.textureView) {
                set_error(error, "Vulkan sampler binding supplied a buffer or texture view"); return {};
            }
            imageInfos.push_back({sampler->sampler, 0U, vk::ImageLayoutUndefined});
            writes.push_back({vk::StructureTypeWriteDescriptorSet, nullptr, 0U, entry.binding, 0U,
                              1U, descriptorType, &imageInfos.back(), nullptr, nullptr});
        } else if (bindingIt->type == BindingType::RayScene) {
            const auto* scene = impl_->ray_structure(entry.rays, error); if (!scene) return {};
            if (!scene->scene || entry.buffer || entry.textureView || entry.sampler) { set_error(error, "Vulkan ray-scene binding is invalid"); return {}; }
            rayInfos.push_back({vk::StructureTypeWriteAcceleration, nullptr, 1U, &scene->structure});
            writes.push_back({vk::StructureTypeWriteDescriptorSet, &rayInfos.back(), 0U, entry.binding, 0U, 1U, descriptorType, nullptr, nullptr, nullptr});
        } else {
            set_error(error, "Vulkan bind-group binding type is unsupported"); return {};
        }
    }
    vk::DescriptorPool pool{};
    vk::DescriptorSet set{};
    bool pooled = false;
    const bool poolEligible = rayInfos.empty() && desc.entries.size() <= 64U;
    if (poolEligible && impl_->allocate_pooled_descriptor_set(layout->layout, pool, set)) {
        pooled = true;
    } else {
        const vk::DescriptorPoolCreateInfo poolInfo{
            vk::StructureTypeDescriptorPoolCreateInfo, nullptr, 0U, 1U,
            static_cast<std::uint32_t>(poolSizes.size()), poolSizes.data()};
        if (!impl_->check(impl_->fn.createDescriptorPool(impl_->device, &poolInfo, nullptr, &pool),
                          "vkCreateDescriptorPool", error)) return {};
        const vk::DescriptorSetAllocateInfo allocateInfo{
            vk::StructureTypeDescriptorSetAllocateInfo, nullptr, pool, 1U, &layout->layout};
        if (!impl_->check(impl_->fn.allocateDescriptorSets(impl_->device, &allocateInfo, &set),
                          "vkAllocateDescriptorSets", error)) {
            impl_->fn.destroyDescriptorPool(impl_->device, pool, nullptr); return {};
        }
    }
    for (auto& write : writes) write.dstSet = set;
    impl_->fn.updateDescriptorSets(impl_->device, static_cast<std::uint32_t>(writes.size()),
                                   writes.data(), 0U, nullptr);
    const auto index = allocate_slot(impl_->bindGroups);
    auto& slot = impl_->bindGroups[index];
    slot.alive = true; slot.desc = desc; slot.pool = pool; slot.set = set; slot.pooled = pooled;
    ++impl_->statistics.bindGroupsCreated;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_bind_group(BindGroupHandle handle, std::string* error) {
    auto* slot = impl_->bind_group(handle, error); if (!slot) return false;
    if (slot->pooled) {
        impl_->when_done([i = impl_.get(), pool = slot->pool, set = slot->set] {
            if (pool && set && i->fn.freeDescriptorSets)
                (void)i->fn.freeDescriptorSets(i->device, pool, 1U, &set);
        });
    } else {
        impl_->when_done([i = impl_.get(), pool = slot->pool] { i->fn.destroyDescriptorPool(i->device, pool, nullptr); });
    }
    slot->desc = {}; slot->pool = {}; slot->set = {}; slot->pooled = false; retire_slot(*slot);
    ++impl_->statistics.bindGroupsDestroyed;
    return true;
}

ComputePipelineHandle VulkanDevice::create_compute_pipeline(const ComputePipelineDesc& desc,
                                                              std::string* error) {
    if (!impl_->ready(error)) return {};
    const std::uint64_t invocations = static_cast<std::uint64_t>(desc.threadsX) *
                                      desc.threadsY * desc.threadsZ;
    if (desc.entryPoint.empty() || !valid_spirv(desc.bytecode) || desc.threadsX == 0U ||
        desc.threadsY == 0U || desc.threadsZ == 0U ||
        desc.threadsX > impl_->capabilities.maxComputeWorkgroupSizeX ||
        desc.threadsY > impl_->capabilities.maxComputeWorkgroupSizeY ||
        desc.threadsZ > impl_->capabilities.maxComputeWorkgroupSizeZ ||
        invocations > impl_->capabilities.maxComputeInvocations) {
        set_error(error, "Vulkan compute-pipeline description, SPIR-V, or workgroup size is invalid");
        return {};
    }
    std::vector<vk::DescriptorSetLayout> nativeLayouts;
    nativeLayouts.reserve(desc.bindGroupLayouts.size());
    for (const auto handle : desc.bindGroupLayouts) {
        const auto* layout = impl_->bind_group_layout(handle, error); if (!layout) return {};
        nativeLayouts.push_back(layout->layout);
    }
    std::vector<std::uint32_t> words(desc.bytecode.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), desc.bytecode.data(), desc.bytecode.size());
    vk::ShaderModule module{};
    const vk::ShaderModuleCreateInfo moduleInfo{
        vk::StructureTypeShaderModuleCreateInfo, nullptr, 0U, desc.bytecode.size(), words.data()};
    if (!impl_->check(impl_->fn.createShaderModule(impl_->device, &moduleInfo, nullptr, &module),
                      "vkCreateShaderModule(compute)", error)) return {};
    vk::PipelineLayout pipelineLayout{};
    vk::Pipeline pipeline{};
    const vk::PipelineLayoutCreateInfo layoutInfo{
        vk::StructureTypePipelineLayoutCreateInfo, nullptr, 0U,
        static_cast<std::uint32_t>(nativeLayouts.size()), nativeLayouts.data(), 0U, nullptr};
    bool ok = impl_->check(impl_->fn.createPipelineLayout(impl_->device, &layoutInfo, nullptr,
                                                          &pipelineLayout),
                           "vkCreatePipelineLayout(compute)", error);
    if (ok) {
        const vk::PipelineShaderStageCreateInfo stage{
            vk::StructureTypePipelineShaderStageCreateInfo, nullptr, 0U,
            vk::ShaderStageComputeBit, module, desc.entryPoint.c_str(), nullptr};
        const vk::ComputePipelineCreateInfo info{
            vk::StructureTypeComputePipelineCreateInfo, nullptr, 0U, stage,
            pipelineLayout, 0U, -1};
        const auto start=std::chrono::steady_clock::now();
        ++impl_->pipelineBuildsInFlight;
        const auto native=impl_->fn.createComputePipelines(impl_->device,
                                  impl_->pipelineCache,1U,&info,nullptr,&pipeline);
        --impl_->pipelineBuildsInFlight;
        const auto elapsed=static_cast<std::uint64_t>(std::chrono::duration_cast<
            std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count());
        note_build_time(desc.debugName, elapsed);
        ++impl_->cacheStats.computeAttempts;
        impl_->cacheStats.computeTotalNanoseconds+=elapsed;
        impl_->cacheStats.computeMaxNanoseconds=std::max(
            impl_->cacheStats.computeMaxNanoseconds,elapsed);
        ok = impl_->check(native,"vkCreateComputePipelines",error);
    }
    impl_->fn.destroyShaderModule(impl_->device, module, nullptr);
    if (!ok) {
        if (pipeline) impl_->fn.destroyPipeline(impl_->device, pipeline, nullptr);
        if (pipelineLayout) impl_->fn.destroyPipelineLayout(impl_->device, pipelineLayout, nullptr);
        return {};
    }
    const auto index = allocate_slot(impl_->computePipelines);
    auto& slot = impl_->computePipelines[index];
    slot.alive = true; slot.desc = desc;
    std::vector<std::byte>().swap(slot.desc.bytecode);
    slot.pipeline = pipeline; slot.layout = pipelineLayout;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_compute_pipeline(ComputePipelineHandle handle, std::string* error) {
    auto* slot = impl_->compute_pipeline(handle, error); if (!slot) return false;
    impl_->when_done([i = impl_.get(), pipeline = slot->pipeline, layout = slot->layout] {
        i->fn.destroyPipeline(i->device, pipeline, nullptr);
        i->fn.destroyPipelineLayout(i->device, layout, nullptr);
    });
    slot->desc = {}; slot->pipeline = {}; slot->layout = {}; retire_slot(*slot);
    return true;
}

// The slow part: only reads its arguments, so it may run on any thread. Vulkan synchronises the pipeline cache itself.
VulkanDevice::Impl::GraphicsBuildResult VulkanDevice::Impl::build_graphics_pipeline(
    const GraphicsPipelineDesc& desc, vk::ShaderModule vertex, vk::ShaderModule fragment,
    vk::PipelineLayout layout, vk::RenderPass compatible) const {
    const bool hasFragment = static_cast<bool>(fragment);
    const auto colorFormats = resolved_color_formats(desc);
    std::array<vk::PipelineShaderStageCreateInfo, 2> stageStorage{};
    stageStorage[0] = {vk::StructureTypePipelineShaderStageCreateInfo, nullptr, 0U,
                       vk::ShaderStageVertexBit, vertex, desc.vertexEntryPoint.c_str(), nullptr};
    std::uint32_t stageCount = 1U;
    if (hasFragment) {
        stageStorage[stageCount++] = {
            vk::StructureTypePipelineShaderStageCreateInfo, nullptr, 0U,
            vk::ShaderStageFragmentBit, fragment, desc.fragmentEntryPoint.c_str(), nullptr};
    }
    vk::VertexInputBindingDescription vertexBinding{};
    std::vector<vk::VertexInputAttributeDescription> vertexAttributes;
    if (desc.vertexBuffer) {
        vertexBinding = {0U, desc.vertexBuffer->stride,
            desc.vertexBuffer->perInstance
                ? vk::VertexInputRateInstance : vk::VertexInputRateVertex};
        vertexAttributes.reserve(desc.vertexAttributes.size());
        for (const VertexAttributeDesc& attribute : desc.vertexAttributes)
            vertexAttributes.push_back({attribute.location, 0U,
                vulkan_vertex_format(attribute.format), attribute.offset});
    }
    const vk::PipelineVertexInputStateCreateInfo vertexInput{
        vk::StructureTypePipelineVertexInputStateCreateInfo, nullptr, 0U,
        desc.vertexBuffer ? 1U : 0U, desc.vertexBuffer ? &vertexBinding : nullptr,
        static_cast<std::uint32_t>(vertexAttributes.size()), vertexAttributes.data()};
    const vk::PipelineInputAssemblyStateCreateInfo assembly{
        vk::StructureTypePipelineInputAssemblyStateCreateInfo, nullptr, 0U,
        vk::PrimitiveTopologyTriangleList, 0U};
    const vk::PipelineViewportStateCreateInfo viewportState{
        vk::StructureTypePipelineViewportStateCreateInfo, nullptr, 0U,
        1U, nullptr, 1U, nullptr};
    const vk::PipelineRasterizationStateCreateInfo raster{
        vk::StructureTypePipelineRasterizationStateCreateInfo, nullptr, 0U,
        desc.depthClamp ? 1U : 0U, 0U, vk::PolygonModeFill, vulkan_cull_mode(desc.cullMode),
        vulkan_front_face(desc.frontFace), 0U, 0.0F, 0.0F, 0.0F, 1.0F};
    const vk::PipelineMultisampleStateCreateInfo multisample{
        vk::StructureTypePipelineMultisampleStateCreateInfo, nullptr, 0U,
        vk::SampleCount1Bit, 0U, 0.0F, nullptr, 0U, 0U};
    const StencilDesc stencil = desc.stencil.value_or(StencilDesc{});
    const auto face = [&](const StencilFaceDesc& f) { return vk::StencilOpState{vulkan_stencil(f.fail), vulkan_stencil(f.pass), vulkan_stencil(f.depthFail), vulkan_compare(f.compare), stencil.readMask, stencil.writeMask, stencil.reference}; };
    const vk::PipelineDepthStencilStateCreateInfo depth{
        vk::StructureTypePipelineDepthStencilStateCreateInfo, nullptr, 0U,
        desc.depthTest ? 1U : 0U, desc.depthWrite ? 1U : 0U,
        vulkan_compare(desc.depthCompare), 0U, desc.stencil ? 1U : 0U, face(stencil.front), face(stencil.back), 0.0F, 1.0F};
    vk::PipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = vk::ColorComponentRBit | vk::ColorComponentGBit |
                           vk::ColorComponentBBit | vk::ColorComponentABit;
    if (desc.blend == BlendMode::Opaque) {
        blend.blendEnable = 0U;
        blend.srcColorBlendFactor = vk::BlendFactorOne;
        blend.dstColorBlendFactor = vk::BlendFactorZero;
        blend.srcAlphaBlendFactor = vk::BlendFactorOne;
        blend.dstAlphaBlendFactor = vk::BlendFactorZero;
    } else if (desc.blend == BlendMode::Alpha) {
        blend.blendEnable = 1U;
        blend.srcColorBlendFactor = vk::BlendFactorSrcAlpha;
        blend.dstColorBlendFactor = vk::BlendFactorOneMinusSrcAlpha;
        blend.srcAlphaBlendFactor = vk::BlendFactorOne;
        blend.dstAlphaBlendFactor = vk::BlendFactorOneMinusSrcAlpha;
    } else if (desc.blend == BlendMode::Additive) {
        blend.blendEnable = 1U;
        blend.srcColorBlendFactor = vk::BlendFactorOne;
        blend.dstColorBlendFactor = vk::BlendFactorOne;
        blend.srcAlphaBlendFactor = vk::BlendFactorOne;
        blend.dstAlphaBlendFactor = vk::BlendFactorOne;
    } else {
        blend.blendEnable = 1U;
        blend.srcColorBlendFactor = vk::BlendFactorDstColor;
        blend.dstColorBlendFactor = vk::BlendFactorZero;
        blend.srcAlphaBlendFactor = vk::BlendFactorOne;
        blend.dstAlphaBlendFactor = vk::BlendFactorZero;
    }
    blend.colorBlendOp = vk::BlendOpAdd;
    blend.alphaBlendOp = vk::BlendOpAdd;
    std::vector<vk::PipelineColorBlendAttachmentState> blendAttachments(
        colorFormats.size(), blend);
    const vk::PipelineColorBlendStateCreateInfo blendState{
        vk::StructureTypePipelineColorBlendStateCreateInfo, nullptr, 0U,
        0U, 0, static_cast<std::uint32_t>(blendAttachments.size()),
        blendAttachments.empty() ? nullptr : blendAttachments.data(),
        {0.0F, 0.0F, 0.0F, 0.0F}};
    const std::array<vk::DynamicState, 2> dynamicStates{
        vk::DynamicStateViewport, vk::DynamicStateScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic{
        vk::StructureTypePipelineDynamicStateCreateInfo, nullptr, 0U,
        static_cast<std::uint32_t>(dynamicStates.size()), dynamicStates.data()};
    const vk::GraphicsPipelineCreateInfo info{
        vk::StructureTypeGraphicsPipelineCreateInfo, nullptr, 0U,
        stageCount, stageStorage.data(),
        &vertexInput, &assembly, nullptr, &viewportState, &raster,
        &multisample, desc.depthFormat ? &depth : nullptr,
        &blendState, &dynamic, layout, compatible, 0U, 0U, -1};
    GraphicsBuildResult out;
    const auto start = std::chrono::steady_clock::now();
    out.result = fn.createGraphicsPipelines(device, pipelineCache, 1U, &info, nullptr, &out.pipeline);
    out.nanoseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - start).count());
    note_build_time(desc.debugName, out.nanoseconds);
    return out;
}

GraphicsPipelineHandle VulkanDevice::create_graphics_pipeline(const GraphicsPipelineDesc& desc,
                                                               std::string* error) {
    const auto made = create_graphics_pipeline_impl(desc, impl_->buildInBackground, error);
    if (made && impl_->buildInBackground) impl_->graphicsPipelines[made.index].waitAtSubmit = true;
    return made;
}

GraphicsPipelineHandle VulkanDevice::create_graphics_pipeline_async(const GraphicsPipelineDesc& desc,
                                                                    std::string* error) {
    return create_graphics_pipeline_impl(desc, true, error);
}

void VulkanDevice::build_pipelines_in_background(bool on) noexcept { impl_->buildInBackground = on; }

PipelineBuildState VulkanDevice::graphics_pipeline_state(GraphicsPipelineHandle handle, std::string* error) {
    auto* slot = impl_->graphics_pipeline(handle, error);
    if (!slot) return PipelineBuildState::Failed;
    if (slot->building.valid()) {
        if (slot->building.wait_for(std::chrono::seconds{0}) != std::future_status::ready) return PipelineBuildState::Building;
        if (!impl_->finish_build(*slot, error)) return PipelineBuildState::Failed;
    }
    return slot->pipeline ? PipelineBuildState::Ready : PipelineBuildState::Failed;
}

PipelineBuildState VulkanDevice::wait_graphics_pipeline(GraphicsPipelineHandle handle, std::string* error) {
    auto* slot = impl_->graphics_pipeline(handle, error);
    if (!slot) return PipelineBuildState::Failed;
    if (slot->building.valid() && !impl_->finish_build(*slot, error)) return PipelineBuildState::Failed;
    return slot->pipeline ? PipelineBuildState::Ready : PipelineBuildState::Failed;
}

GraphicsPipelineHandle VulkanDevice::create_graphics_pipeline_impl(const GraphicsPipelineDesc& desc, bool async,
                                                                    std::string* error) {
    if (!impl_->ready(error)) return {};
    if (!validate_vertex_input_layout(desc, error)) return {};
    const bool hasFragment = !desc.fragmentBytecode.empty() || !desc.fragmentEntryPoint.empty();
    const auto colorFormats = resolved_color_formats(desc);
    const bool invalidColor = colorFormats.size() > 4U ||
        std::any_of(colorFormats.begin(), colorFormats.end(),
                    [](TextureFormat format) { return is_depth_format(format); });
    if (desc.vertexEntryPoint.empty() || !valid_spirv(desc.vertexBytecode) ||
        (hasFragment && (desc.fragmentEntryPoint.empty() || !valid_spirv(desc.fragmentBytecode))) ||
        (colorFormats.empty() && !desc.depthFormat) ||
        desc.topology != PrimitiveTopology::TriangleList || desc.sampleCount != 1U ||
        invalidColor ||
        (desc.depthFormat && !is_depth_format(*desc.depthFormat)) ||
        (desc.stencil && desc.depthFormat != TextureFormat::D32FloatS8Uint) ||
        (desc.depthClamp && !impl_->capabilities.depthClamp) ||
        (!colorFormats.empty() && !hasFragment)) {
        set_error(error, "Vulkan graphics-pipeline description or SPIR-V is invalid"); return {};
    }
    std::vector<vk::DescriptorSetLayout> nativeLayouts;
    nativeLayouts.reserve(desc.bindGroupLayouts.size());
    for (const auto handle : desc.bindGroupLayouts) {
        const auto* bindLayout = impl_->bind_group_layout(handle, error);
        if (!bindLayout) return {};
        nativeLayouts.push_back(bindLayout->layout);
    }
    auto create_module = [&](std::span<const std::byte> bytes, vk::ShaderModule& module) {
        std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
        std::memcpy(words.data(), bytes.data(), bytes.size());
        const vk::ShaderModuleCreateInfo info{
            vk::StructureTypeShaderModuleCreateInfo, nullptr, 0U,
            bytes.size(), words.data()};
        return impl_->check(impl_->fn.createShaderModule(impl_->device, &info, nullptr, &module),
                            "vkCreateShaderModule", error);
    };
    vk::ShaderModule vertex{}, fragment{};
    if (!create_module(desc.vertexBytecode, vertex)) return {};
    if (hasFragment && !create_module(desc.fragmentBytecode, fragment)) {
        impl_->fn.destroyShaderModule(impl_->device, vertex, nullptr); return {};
    }
    vk::RenderPass compatible{};
    vk::PipelineLayout layout{};
    vk::Pipeline pipeline{};
    std::array<bool, 4> pipelineClears{true, true, true, true};
    bool ok = impl_->create_compatible_render_pass(
        colorFormats, desc.depthFormat,
        std::span<const bool>(pipelineClears.data(), colorFormats.size()),
        true, compatible, error);
    if (ok) {
        const vk::PipelineLayoutCreateInfo layoutInfo{
            vk::StructureTypePipelineLayoutCreateInfo, nullptr, 0U,
            static_cast<std::uint32_t>(nativeLayouts.size()), nativeLayouts.data(), 0U, nullptr};
        ok = impl_->check(impl_->fn.createPipelineLayout(impl_->device, &layoutInfo, nullptr,
                                                        &layout),
                          "vkCreatePipelineLayout", error);
    }
    if (ok && async) {
        const auto index = allocate_slot(impl_->graphicsPipelines);
        auto& slot = impl_->graphicsPipelines[index];
        slot.alive = true; slot.desc = desc;
        std::vector<std::byte>().swap(slot.desc.vertexBytecode);
        std::vector<std::byte>().swap(slot.desc.fragmentBytecode);
        slot.pipeline = {};
        slot.layout = layout; slot.compatibleRenderPass = compatible;
        slot.buildingVertex = vertex; slot.buildingFragment = fragment; slot.waitAtSubmit = false;
        ++impl_->pipelineBuildsInFlight;
        try {
            slot.building = std::async(std::launch::async, [impl = impl_.get(), desc, vertex, fragment, layout, compatible] {
                struct Done { Impl* impl; ~Done() { --impl->pipelineBuildsInFlight; } } done{impl};
                return impl->build_graphics_pipeline(desc, vertex, fragment, layout, compatible);
            });
        } catch (...) {
            --impl_->pipelineBuildsInFlight;
            if (fragment) impl_->fn.destroyShaderModule(impl_->device, fragment, nullptr);
            impl_->fn.destroyShaderModule(impl_->device, vertex, nullptr);
            impl_->fn.destroyPipelineLayout(impl_->device, layout, nullptr);
            impl_->fn.destroyRenderPass(impl_->device, compatible, nullptr);
            slot.layout = {}; slot.compatibleRenderPass = {};
            slot.buildingVertex = {}; slot.buildingFragment = {};
            retire_slot(slot);
            throw;
        }
        return {index, slot.generation};
    }
    if (ok) {
        ++impl_->pipelineBuildsInFlight;
        const auto built = impl_->build_graphics_pipeline(desc, vertex, fragment, layout, compatible);
        --impl_->pipelineBuildsInFlight;
        pipeline = built.pipeline;
        impl_->count_graphics_build(built.nanoseconds);
        if (built.result == vk::Success && built.nanoseconds > 2'000'000'000U)
            impl_->pipelineCacheSaveWanted = true;
        impl_->save_pipeline_cache_when_quiet();
        ok = impl_->check(built.result,"vkCreateGraphicsPipelines",error);
    }
    if (fragment) impl_->fn.destroyShaderModule(impl_->device, fragment, nullptr);
    impl_->fn.destroyShaderModule(impl_->device, vertex, nullptr);
    if (!ok) {
        if (pipeline) impl_->fn.destroyPipeline(impl_->device, pipeline, nullptr);
        if (layout) impl_->fn.destroyPipelineLayout(impl_->device, layout, nullptr);
        if (compatible) impl_->fn.destroyRenderPass(impl_->device, compatible, nullptr);
        return {};
    }
    const auto index = allocate_slot(impl_->graphicsPipelines);
    auto& slot = impl_->graphicsPipelines[index];
    slot.alive = true; slot.desc = desc;
    std::vector<std::byte>().swap(slot.desc.vertexBytecode);
    std::vector<std::byte>().swap(slot.desc.fragmentBytecode);
    slot.pipeline = pipeline;
    slot.layout = layout; slot.compatibleRenderPass = compatible;
    return {index, slot.generation};
}

bool VulkanDevice::destroy_graphics_pipeline(GraphicsPipelineHandle handle,
                                              std::string* error) {
    auto* slot = impl_->graphics_pipeline(handle, error); if (!slot) return false;
    if (slot->building.valid()) (void)impl_->finish_build(*slot, nullptr);
    impl_->when_done([i = impl_.get(), pipeline = slot->pipeline, layout = slot->layout, pass = slot->compatibleRenderPass] {
        if (pipeline) i->fn.destroyPipeline(i->device, pipeline, nullptr);
        i->fn.destroyPipelineLayout(i->device, layout, nullptr);
        i->fn.destroyRenderPass(i->device, pass, nullptr);
    });
    slot->desc = {}; slot->pipeline = {}; slot->layout = {};
    slot->compatibleRenderPass = {}; retire_slot(*slot);
    return true;
}


CommandListHandle VulkanDevice::begin_commands(QueueKind queue, std::string_view debugName,
                                                std::string* error) {
    if (!impl_->ready(error)) return {};
    const auto index = allocate_slot(impl_->commandLists);
    auto& slot = impl_->commandLists[index];
    slot.alive = true;
    slot.queue = queue;
    slot.debugName.assign(debugName);
    slot.commands.clear();
    slot.debugDepth = 0U;
    slot.renderPassOpen = false;
    slot.graphicsPipeline = {};
    slot.vertexBuffer = {};
    slot.vertexStride = 0U;
    slot.indexBuffer = {};
    slot.viewportSet = false;
    slot.scissorSet = false;
    slot.activeColorFormats.clear();
    slot.activeDepthFormat.reset();
    slot.computeBindGroups.clear();
    slot.graphicsBindGroups.clear();
    return {index, slot.generation};
}

bool VulkanDevice::copy_buffer(CommandListHandle commands, BufferHandle source,
                               std::size_t sourceOffset, BufferHandle destination,
                               std::size_t destinationOffset, std::size_t bytes,
                               std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* src = impl_->buffer(source, error);
    const auto* dst = impl_->buffer(destination, error);
    if (!list || !src || !dst) return false;
    if (!has_usage(src->desc.usage, BufferUsage::CopySource) ||
        !has_usage(dst->desc.usage, BufferUsage::CopyDestination)) {
        set_error(error, "Vulkan copy buffers lack source/destination usage"); return false;
    }
    if (bytes == 0U || !range_fits(sourceOffset, bytes, src->desc.bytes) ||
        !range_fits(destinationOffset, bytes, dst->desc.bytes)) {
        set_error(error, "Vulkan buffer copy range is invalid"); return false;
    }
    list->commands.emplace_back(Impl::CopyCommand{
        source, sourceOffset, destination, destinationOffset, bytes});
    return true;
}

bool VulkanDevice::transition_buffer(CommandListHandle commands, BufferHandle handle,
                                     ResourceState before, ResourceState after,
                                     std::string* error) {
    auto* list = impl_->command(commands, error);
    if (!list || !impl_->buffer(handle, error)) return false;
    if (before == after && before != ResourceState::ShaderWrite) {
        set_error(error, "Vulkan buffer barrier must change state"); return false;
    }
    list->commands.emplace_back(Impl::BarrierCommand{handle, before, after});
    return true;
}

bool VulkanDevice::transition_texture(CommandListHandle commands, TextureHandle handle,
                                      ResourceState before, ResourceState after,
                                      std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* texture = impl_->texture(handle, error);
    if (!list || !texture) return false;
    if (before == after) { set_error(error, "Vulkan texture barrier must change state"); return false; }
    if (list->renderPassOpen) { set_error(error, "Vulkan texture barriers cannot be recorded inside a render pass"); return false; }
    ResourceState recordedState = texture->state;
    for (const Impl::RecordedCommand& command : list->commands) {
        const auto* barrier = std::get_if<Impl::TextureBarrierCommand>(&command);
        if (barrier != nullptr && barrier->texture == handle) recordedState = barrier->after;
    }
    if (recordedState != before) {
        set_error(error, "Vulkan texture barrier before-state mismatch");
        return false;
    }
    list->commands.emplace_back(Impl::TextureBarrierCommand{handle, before, after});
    return true;
}

bool VulkanDevice::dispatch(CommandListHandle commands, ComputePipelineHandle handle,
                            std::uint32_t groupsX, std::uint32_t groupsY,
                            std::uint32_t groupsZ, std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* pipeline = impl_->compute_pipeline(handle, error);
    if (!list || !pipeline) return false;
    if (list->renderPassOpen || list->queue == QueueKind::Copy ||
        groupsX == 0U || groupsY == 0U || groupsZ == 0U) {
        set_error(error, "Vulkan compute dispatch requires nonzero groups outside a render pass");
        return false;
    }
    if (list->computeBindGroups.size() < pipeline->desc.bindGroupLayouts.size()) {
        set_error(error, "Vulkan compute dispatch is missing required bind groups"); return false;
    }
    for (std::size_t index = 0; index < pipeline->desc.bindGroupLayouts.size(); ++index) {
        const auto* group = impl_->bind_group(list->computeBindGroups[index], error);
        if (!group) return false;
        if (group->desc.layout != pipeline->desc.bindGroupLayouts[index]) {
            set_error(error, "Vulkan compute bind-group layout does not match pipeline layout");
            return false;
        }
    }
    list->commands.emplace_back(Impl::DispatchCommand{handle, groupsX, groupsY, groupsZ});
    return true;
}

bool VulkanDevice::begin_render_pass(CommandListHandle commands, const RenderPassDesc& desc,
                                     std::string* error) {
    auto* list = impl_->command(commands, error); if (!list) return false;
    if (list->queue != QueueKind::Graphics || list->renderPassOpen ||
        desc.colors.size() > 4U || (desc.colors.empty() && !desc.depth)) {
        set_error(error, "Vulkan render pass requires a graphics queue, at most four color targets, and at least one attachment");
        return false;
    }
    std::uint32_t width = 0U, height = 0U;
    std::vector<TextureFormat> colorFormats;
    colorFormats.reserve(desc.colors.size());
    const auto recorded_texture_state = [&](TextureHandle handle, ResourceState initial) {
        ResourceState state = initial;
        for (const Impl::RecordedCommand& command : list->commands) {
            const auto* barrier = std::get_if<Impl::TextureBarrierCommand>(&command);
            if (barrier != nullptr && barrier->texture == handle) state = barrier->after;
        }
        return state;
    };
    for (const auto& attachment : desc.colors) {
        const auto* color = impl_->texture(attachment.texture, error); if (!color) return false;
        if (!has_usage(color->desc.usage, TextureUsage::RenderTarget) ||
            is_depth_format(color->desc.format) ||
            recorded_texture_state(attachment.texture, color->state) != ResourceState::RenderTarget) {
            set_error(error, "Vulkan color attachment must be a RenderTarget texture in RenderTarget state");
            return false;
        }
        if (width == 0U) {
            width = color->desc.width;
            height = color->desc.height;
        } else if (color->desc.width != width || color->desc.height != height) {
            set_error(error, "Vulkan render-pass color attachment dimensions differ");
            return false;
        }
        colorFormats.push_back(color->desc.format);
    }
    std::optional<TextureFormat> depthFormat;
    if (desc.depth) {
        const auto* depth = impl_->texture(desc.depth->texture, error); if (!depth) return false;
        depthFormat = depth->desc.format;
        if (!has_usage(depth->desc.usage, TextureUsage::DepthStencil) ||
            !is_depth_format(depth->desc.format) ||
            recorded_texture_state(desc.depth->texture, depth->state) != ResourceState::DepthWrite ||
            (width != 0U && (depth->desc.width != width || depth->desc.height != height)) ||
            !std::isfinite(desc.depth->clearDepth) || desc.depth->clearDepth < 0.0F ||
            desc.depth->clearDepth > 1.0F) {
            set_error(error, "Vulkan depth attachment is invalid or not in DepthWrite state");
            return false;
        }
        if (width == 0U) { width = depth->desc.width; height = depth->desc.height; }
    }
    list->renderPassOpen = true; list->graphicsPipeline = {}; list->vertexBuffer = {};
    list->vertexStride = 0U;
    list->indexBuffer = {}; list->viewportSet = false; list->scissorSet = false;
    list->graphicsBindGroups.clear();
    list->activeColorFormats = std::move(colorFormats);
    list->activeDepthFormat = depthFormat;
    list->activeDepthAttachment = desc.depth.has_value();
    list->activePassWidth = width; list->activePassHeight = height;
    list->commands.emplace_back(Impl::BeginRenderPassCommand{desc});
    return true;
}

bool VulkanDevice::end_render_pass(CommandListHandle commands, std::string* error) {
    auto* list = impl_->command(commands, error); if (!list) return false;
    if (!list->renderPassOpen) { set_error(error, "no Vulkan render pass is open"); return false; }
    list->renderPassOpen = false;
    list->activeDepthAttachment = false; list->activeColorFormats.clear();
    list->activeDepthFormat.reset(); list->activePassWidth = 0U; list->activePassHeight = 0U;
    list->commands.emplace_back(Impl::EndRenderPassCommand{});
    return true;
}

bool VulkanDevice::bind_graphics_pipeline(CommandListHandle commands,
                                          GraphicsPipelineHandle handle,
                                          std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* pipeline = impl_->graphics_pipeline(handle, error);
    if (!list || !pipeline) return false;
    if (!pipeline->pipeline && !(pipeline->building.valid() && pipeline->waitAtSubmit)) { set_error(error, "Vulkan graphics pipeline is still being built"); return false; }
    if (!list->renderPassOpen ||
        resolved_color_formats(pipeline->desc) != list->activeColorFormats ||
        pipeline->desc.depthFormat != list->activeDepthFormat) {
        set_error(error, "Vulkan graphics pipeline is incompatible with the active render pass");
        return false;
    }
    list->graphicsPipeline = handle;
    list->commands.emplace_back(Impl::BindPipelineCommand{handle});
    return true;
}

bool VulkanDevice::set_viewport(CommandListHandle commands, const Viewport& viewport,
                                std::string* error) {
    auto* list = impl_->command(commands, error); if (!list) return false;
    if (!list->renderPassOpen || !std::isfinite(viewport.x) || !std::isfinite(viewport.y) ||
        !std::isfinite(viewport.width) || !std::isfinite(viewport.height) ||
        !std::isfinite(viewport.minimumDepth) || !std::isfinite(viewport.maximumDepth) ||
        viewport.width <= 0.0F || viewport.height <= 0.0F || viewport.minimumDepth < 0.0F ||
        viewport.maximumDepth > 1.0F || viewport.minimumDepth > viewport.maximumDepth) {
        set_error(error, "Vulkan viewport is invalid or outside a render pass"); return false;
    }
    list->viewportSet = true;
    list->commands.emplace_back(Impl::ViewportCommand{viewport});
    return true;
}

bool VulkanDevice::set_scissor(CommandListHandle commands, const ScissorRect& scissor,
                               std::string* error) {
    auto* list = impl_->command(commands, error); if (!list) return false;
    if (!list->renderPassOpen || scissor.width == 0U || scissor.height == 0U) {
        set_error(error, "Vulkan scissor is invalid or outside a render pass"); return false;
    }
    list->scissorSet = true;
    list->commands.emplace_back(Impl::ScissorCommand{scissor});
    return true;
}

bool VulkanDevice::clear_depth_region(CommandListHandle commands, float depthValue,
                                      const ScissorRect& region, std::string* error) {
    auto* list = impl_->command(commands, error); if (!list) return false;
    const auto right = static_cast<std::int64_t>(region.x) + region.width;
    const auto bottom = static_cast<std::int64_t>(region.y) + region.height;
    if (!list->renderPassOpen || !list->activeDepthAttachment ||
        !std::isfinite(depthValue) || depthValue < 0.0F || depthValue > 1.0F ||
        region.x < 0 || region.y < 0 || region.width == 0U || region.height == 0U ||
        right > static_cast<std::int64_t>(list->activePassWidth) ||
        bottom > static_cast<std::int64_t>(list->activePassHeight)) {
        set_error(error, "Vulkan depth clear region is invalid or the active pass has no depth attachment");
        return false;
    }
    list->commands.emplace_back(Impl::ClearDepthRegionCommand{depthValue, region});
    return true;
}

bool VulkanDevice::bind_vertex_buffer(CommandListHandle commands, std::uint32_t slotIndex,
                                      BufferHandle handle, std::size_t offset,
                                      std::uint32_t stride, std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* buffer = impl_->buffer(handle, error);
    if (!list || !buffer) return false;
    if (!list->renderPassOpen || slotIndex != 0U || stride == 0U ||
        offset >= buffer->desc.bytes || !has_usage(buffer->desc.usage, BufferUsage::Vertex)) {
        set_error(error, "Vulkan vertex-buffer binding is invalid"); return false;
    }
    list->vertexBuffer = handle;
    list->vertexStride = stride;
    list->commands.emplace_back(Impl::VertexBufferCommand{handle, offset});
    return true;
}

bool VulkanDevice::bind_index_buffer(CommandListHandle commands, BufferHandle handle,
                                     std::size_t offset, IndexFormat format,
                                     std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* buffer = impl_->buffer(handle, error);
    const std::size_t alignment = format == IndexFormat::Uint16 ? 2U : 4U;
    if (!list || !buffer) return false;
    if (!list->renderPassOpen || offset >= buffer->desc.bytes || offset % alignment != 0U ||
        !has_usage(buffer->desc.usage, BufferUsage::Index)) {
        set_error(error, "Vulkan index-buffer binding is invalid"); return false;
    }
    list->indexBuffer = handle; list->indexOffset = offset; list->indexFormat = format;
    list->commands.emplace_back(Impl::IndexBufferCommand{handle, offset, format});
    return true;
}

bool VulkanDevice::bind_compute_bind_group(CommandListHandle commands, std::uint32_t index,
                                           BindGroupHandle handle, std::string* error) {
    auto* list = impl_->command(commands, error);
    if (!list || !impl_->bind_group(handle, error)) return false;
    if (list->renderPassOpen || list->queue == QueueKind::Copy || index >= 8U) {
        set_error(error, "Vulkan compute bind-group binding is invalid"); return false;
    }
    if (list->computeBindGroups.size() <= index) list->computeBindGroups.resize(index + 1U);
    list->computeBindGroups[index] = handle;
    list->commands.emplace_back(Impl::BindComputeGroupCommand{index, handle});
    return true;
}

bool VulkanDevice::bind_graphics_bind_group(CommandListHandle commands, std::uint32_t index,
                                            BindGroupHandle handle, std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* group = impl_->bind_group(handle, error);
    if (!list || !group) return false;
    if (!list->renderPassOpen || !list->graphicsPipeline || index >= 8U) {
        set_error(error, "Vulkan graphics bind-group binding is invalid"); return false;
    }
    const auto* pipeline = impl_->graphics_pipeline(list->graphicsPipeline, error);
    if (!pipeline || index >= pipeline->desc.bindGroupLayouts.size() ||
        group->desc.layout != pipeline->desc.bindGroupLayouts[index]) {
        set_error(error, "Vulkan graphics bind group is incompatible with the bound pipeline");
        return false;
    }
    if (list->graphicsBindGroups.size() <= index) list->graphicsBindGroups.resize(index + 1U);
    list->graphicsBindGroups[index] = handle;
    list->commands.emplace_back(Impl::BindGraphicsGroupCommand{index, handle});
    return true;
}

bool VulkanDevice::draw_indexed(CommandListHandle commands, std::uint32_t indexCount,
                                std::uint32_t instanceCount, std::uint32_t firstIndex,
                                std::int32_t vertexOffset, std::uint32_t firstInstance,
                                std::string* error) {
    auto* list = impl_->command(commands, error); if (!list) return false;
    const auto* indexBuffer = impl_->buffer(list->indexBuffer, error);
    const auto* pipeline = impl_->graphics_pipeline(list->graphicsPipeline, error);
    // A vertex buffer is required only by pipelines that declare vertex input; fullscreen
    // passes generate positions from SV_VertexID.
    if (!list->renderPassOpen || !list->graphicsPipeline || !pipeline ||
        (pipeline && pipeline->desc.vertexBuffer && !list->vertexBuffer) ||
        !list->indexBuffer || !list->viewportSet || !list->scissorSet || !indexBuffer ||
        (pipeline->desc.vertexBuffer && list->vertexStride != pipeline->desc.vertexBuffer->stride) ||
        list->graphicsBindGroups.size() < pipeline->desc.bindGroupLayouts.size() ||
        indexCount == 0U || instanceCount == 0U) {
        set_error(error, "Vulkan indexed draw is missing required render state"); return false;
    }
    const std::size_t indexBytes = list->indexFormat == IndexFormat::Uint16 ? 2U : 4U;
    const std::uint64_t endIndex = static_cast<std::uint64_t>(firstIndex) + indexCount;
    const std::uint64_t endBytes = static_cast<std::uint64_t>(list->indexOffset) +
                                   endIndex * indexBytes;
    if (endBytes > indexBuffer->desc.bytes) {
        set_error(error, "Vulkan indexed draw exceeds the bound index buffer"); return false;
    }
    list->commands.emplace_back(Impl::DrawIndexedCommand{
        indexCount, instanceCount, firstIndex, vertexOffset, firstInstance});
    return true;
}

bool VulkanDevice::draw_indexed_indirect_count(CommandListHandle commands, BufferHandle args,
        std::size_t argOffset, BufferHandle count, std::size_t countOffset,
        std::uint32_t limit, std::uint32_t stride, std::string* error) {
    auto* list = impl_->command(commands, error);
    if (!list) return false;
    const auto* a = impl_->buffer(args, error);
    const auto* n = impl_->buffer(count, error);
    const auto* pipeline = impl_->graphics_pipeline(list->graphicsPipeline, error);
    if (!a || !n || !pipeline || !list->renderPassOpen || !list->viewportSet || !list->scissorSet ||
        !impl_->buffer(list->indexBuffer, error) ||
        (pipeline->desc.vertexBuffer && (!list->vertexBuffer || list->vertexStride != pipeline->desc.vertexBuffer->stride)) ||
        list->graphicsBindGroups.size() < pipeline->desc.bindGroupLayouts.size() ||
        !has_usage(a->desc.usage, BufferUsage::Indirect) || !has_usage(n->desc.usage, BufferUsage::Indirect) ||
        !limit || limit > impl_->capabilities.maxIndexedIndirectCount || stride < 20U ||
        ((argOffset | countOffset | stride) & 3U) || countOffset > n->desc.bytes ||
        n->desc.bytes - countOffset < 4U || argOffset > a->desc.bytes ||
        a->desc.bytes - argOffset < 20ULL + std::uint64_t(limit - 1U) * stride) {
        set_error(error, "Invalid Vulkan indexed indirect count draw, range or state");
        return false;
    }
    list->commands.emplace_back(Impl::IndirectCommand{args, count, argOffset, countOffset, limit, stride});
    return true;
}

bool VulkanDevice::begin_debug_label(CommandListHandle commands, std::string_view label,
                                     std::string* error) {
    auto* list = impl_->command(commands, error);
    if (!list) return false;
    if (label.empty()) { set_error(error, "Vulkan debug label cannot be empty"); return false; }
    list->commands.emplace_back(Impl::DebugLabelCommand{std::string(label), false});
    ++list->debugDepth;
    return true;
}
bool VulkanDevice::end_debug_label(CommandListHandle commands, std::string* error) {
    auto* list = impl_->command(commands, error);
    if (!list) return false;
    if (list->debugDepth == 0U) { set_error(error, "Vulkan debug-label stack underflow"); return false; }
    list->commands.emplace_back(Impl::DebugLabelCommand{{}, true});
    --list->debugDepth;
    return true;
}
TimestampQueryPoolHandle VulkanDevice::create_timestamp_query_pool(
    std::uint32_t count, std::string_view debugName, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (count == 0U) {
        set_error(error, "Vulkan timestamp query count must be nonzero");
        return {};
    }
    if (!impl_->capabilities.timestampQueries) {
        set_error(error, "selected Vulkan queue family does not expose timestamp bits");
        return {};
    }
    const auto slotIndex = allocate_slot(impl_->timestampPools);
    auto& slot = impl_->timestampPools[slotIndex];
    const vk::QueryPoolCreateInfo info{
        vk::StructureTypeQueryPoolCreateInfo, nullptr, 0U, vk::QueryTypeTimestamp, count, 0U};
    if (!impl_->check(impl_->fn.createQueryPool(impl_->device, &info, nullptr, &slot.pool),
                      "vkCreateQueryPool", error)) {
        slot.pool = {};
        return {};
    }
    slot.alive = true;
    slot.count = count;
    slot.debugName.assign(debugName);
    return {slotIndex, slot.generation};
}
bool VulkanDevice::destroy_timestamp_query_pool(TimestampQueryPoolHandle handle,
                                                 std::string* error) {
    auto* slot = impl_->timestamp_pool(handle, error);
    if (!slot) return false;
    impl_->when_done([i = impl_.get(), pool = slot->pool] { i->fn.destroyQueryPool(i->device, pool, nullptr); });
    slot->pool = {};
    slot->count = 0U;
    slot->debugName.clear();
    retire_slot(*slot);
    return true;
}
bool VulkanDevice::write_timestamp(CommandListHandle commands, TimestampQueryPoolHandle pool,
                                   std::uint32_t index, std::string* error) {
    auto* list = impl_->command(commands, error);
    const auto* query = impl_->timestamp_pool(pool, error);
    if (!list || !query) return false;
    if (index >= query->count) {
        set_error(error, "Vulkan timestamp index exceeds query pool");
        return false;
    }
    for (const auto& recorded : list->commands) {
        if (const auto* timestamp = std::get_if<Impl::TimestampCommand>(&recorded);
            timestamp && timestamp->pool == pool && timestamp->index == index) {
            set_error(error, "Vulkan timestamp index may be written only once per command list");
            return false;
        }
    }
    list->commands.emplace_back(Impl::TimestampCommand{pool, index});
    return true;
}
bool VulkanDevice::resolve_timestamps(TimestampQueryPoolHandle pool, std::uint32_t first,
                                      std::span<std::uint64_t> destination, std::string* error) {
    const auto* query = impl_->timestamp_pool(pool, error);
    if (!query) return false;
    if (first > query->count || destination.size() > query->count - first) {
        set_error(error, "Vulkan timestamp resolve range exceeds query pool");
        return false;
    }
    if (destination.empty()) return true;
    // Else the answer could be the one of the frame before: the card has not cleared it yet
    if (!impl_->wait_flights(std::numeric_limits<std::uint64_t>::max(), error)) return false;
    const auto bytes = destination.size_bytes();
    return impl_->check(impl_->fn.getQueryPoolResults(
                            impl_->device, query->pool, first,
                            static_cast<std::uint32_t>(destination.size()), bytes,
                            destination.data(), sizeof(std::uint64_t),
                            vk::QueryResult64Bit | vk::QueryResultWaitBit),
                        "vkGetQueryPoolResults", error);
}

bool VulkanDevice::poll_timestamps(FenceHandle producer, TimestampQueryPoolHandle pool, std::uint32_t first,
                                   std::span<std::uint64_t> destination, bool& ready, std::string* error) {
    ready = false;
    const auto* query = impl_->timestamp_pool(pool, error);
    if (!query) return false;
    if (!producer || first > query->count || destination.size() > query->count - first) {
        set_error(error, "invalid timestamp producer or range");
        return false;
    }
    if (!fence_complete(producer)) return true;
    if (destination.empty()) { ready = true; return true; }
    const auto result = impl_->fn.getQueryPoolResults(impl_->device, query->pool, first,
        static_cast<std::uint32_t>(destination.size()), destination.size_bytes(), destination.data(),
        sizeof(std::uint64_t), vk::QueryResult64Bit);
    if (result == vk::NotReady) return true;
    ready = impl_->check(result, "vkGetQueryPoolResults", error);
    return ready;
}

FenceHandle VulkanDevice::submit(CommandListHandle commands, std::string* error) {
    if (!impl_->ready(error)) return {};
    auto* list = impl_->command(commands, error);
    if (!list) return {};
    if (list->debugDepth != 0U || list->renderPassOpen) {
        set_error(error, "unbalanced Vulkan debug labels or render pass at submission"); return {};
    }

    vk::CommandBuffer native{};
    const vk::CommandBufferAllocateInfo allocateInfo{
        vk::StructureTypeCommandBufferAllocateInfo, nullptr, impl_->commandPool,
        vk::CommandBufferLevelPrimary, 1U};
    if (!impl_->check(impl_->fn.allocateCommandBuffers(impl_->device, &allocateInfo, &native),
                      "vkAllocateCommandBuffers", error)) return {};
    const vk::CommandBufferBeginInfo beginInfo{
        vk::StructureTypeCommandBufferBeginInfo, nullptr,
        vk::CommandBufferUsageOneTimeSubmitBit, nullptr};
    if (!impl_->check(impl_->fn.beginCommandBuffer(native, &beginInfo),
                      "vkBeginCommandBuffer", error)) {
        impl_->fn.freeCommandBuffers(impl_->device, impl_->commandPool, 1U, &native); return {};
    }

    bool nativePassOpen{};
    if (impl_->overlap) impl_->record_writes(native);
    std::vector<BindGroupHandle> activeComputeGroups;
    std::vector<BindGroupHandle> activeGraphicsGroups;
    GraphicsPipelineHandle activeGraphicsPipeline{};
    bool recorded = true;
    for (const auto& command : list->commands) {
        const auto* timestamp = std::get_if<Impl::TimestampCommand>(&command);
        if (!timestamp) continue;
        const auto* pool = impl_->timestamp_pool(timestamp->pool, error);
        if (!pool) { recorded = false; break; }
        impl_->fn.cmdResetQueryPool(native, pool->pool, timestamp->index, 1U);
    }
    // Transfer dependencies survive labels, timestamps and other intervening commands.
    bool hasPriorCopy = false;
    for (const auto& command : list->commands) {
        if (!recorded) break;
        recorded = std::visit([&](const auto& item) -> bool {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, Impl::CopyCommand>) {
                const auto* src = impl_->buffer(item.source, error);
                const auto* dst = impl_->buffer(item.destination, error);
                if (!src || !dst) return false;
                // Dependent copies may read what an earlier copy wrote (upload -> device
                // -> readback chains); transfer writes are not visible to later transfer reads
                // without this dependency. Software rasterizers hide the hazard, real GPUs do not.
                if (hasPriorCopy) {
                    const vk::GlobalMemoryBarrier memory{vk::StructureTypeMemoryBarrier, nullptr,
                                                   vk::AccessTransferWriteBit,
                                                   vk::AccessTransferReadBit | vk::AccessTransferWriteBit};
                    impl_->fn.cmdPipelineBarrier(native, vk::PipelineStageTransferBit,
                                                 vk::PipelineStageTransferBit, 0U,
                                                 1U, &memory, 0U, nullptr, 0U, nullptr);
                }
                hasPriorCopy = true;
                const vk::BufferCopy copy{item.sourceOffset, item.destinationOffset, item.bytes};
                impl_->fn.cmdCopyBuffer(native, src->buffer, dst->buffer, 1U, &copy);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::BarrierCommand>) {
                auto* resource = impl_->buffer(item.buffer, error);
                if (!resource) return false;
                if (resource->state != item.before) {
                    set_error(error, "Vulkan buffer barrier before-state mismatch"); return false;
                }
                auto access = [&](ResourceState state) {
                    auto result = stage_access(state);
                    if (state == ResourceState::ShaderRead && has_usage(resource->desc.usage, BufferUsage::Indirect)) {
                        result.stage |= vk::PipelineStageDrawIndirectBit;
                        result.access |= vk::AccessIndirectCommandReadBit;
                    }
                    return result;
                };
                const StageAccess before = access(item.before);
                const StageAccess after = access(item.after);
                const vk::AccessFlags dstAccess =
                    (item.before == ResourceState::ShaderWrite && item.after == ResourceState::ShaderWrite)
                        ? (after.access | vk::AccessShaderReadBit)
                        : after.access;
                const vk::BufferMemoryBarrier barrier{
                    vk::StructureTypeBufferMemoryBarrier, nullptr,
                    before.access, dstAccess, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored,
                    resource->buffer, 0U, vk::WholeSize};
                impl_->fn.cmdPipelineBarrier(native, before.stage, after.stage, 0U,
                                             0U, nullptr, 1U, &barrier, 0U, nullptr);
                resource->state = item.after;
                return true;
            } else if constexpr (std::is_same_v<T, Impl::TextureBarrierCommand>) {
                auto* texture = impl_->texture(item.texture, error);
                return texture && impl_->image_barrier(native, *texture, item.before, item.after, error);
            } else if constexpr (std::is_same_v<T, Impl::BeginRenderPassCommand>) {
                if (nativePassOpen || item.desc.colors.size() > 4U ||
                    (item.desc.colors.empty() && !item.desc.depth)) {
                    set_error(error, "invalid nested Vulkan render pass"); return false;
                }
                std::vector<Impl::TextureSlot*> colors;
                colors.reserve(item.desc.colors.size());
                for (const auto& attachment : item.desc.colors) {
                    auto* color = impl_->texture(attachment.texture, error);
                    if (!color || color->state != ResourceState::RenderTarget) {
                        set_error(error, "Vulkan color attachment state changed before submission");
                        return false;
                    }
                    colors.push_back(color);
                }
                Impl::TextureSlot* depth = nullptr;
                if (item.desc.depth) {
                    depth = impl_->texture(item.desc.depth->texture, error);
                    if (!depth || depth->state != ResourceState::DepthWrite) {
                        set_error(error, "Vulkan depth attachment state changed before submission");
                        return false;
                    }
                }
                const std::uint32_t width = !colors.empty() ? colors.front()->desc.width : depth->desc.width;
                const std::uint32_t height = !colors.empty() ? colors.front()->desc.height : depth->desc.height;
                std::array<vk::ImageView, 5> attachmentViews{};
                std::size_t viewCount = 0U;
                for (auto* color : colors) {
                    if (!impl_->ensure_attachment_view(*color, false, attachmentViews[viewCount++], error))
                        return false;
                }
                if (depth) {
                    if (!impl_->ensure_attachment_view(*depth, true, attachmentViews[viewCount++], error))
                        return false;
                }
                std::array<TextureFormat, 4> colorFormatStorage{};
                std::array<bool, 4> clearColorStorage{};
                for (std::size_t index = 0U; index < colors.size(); ++index) {
                    colorFormatStorage[index] = colors[index]->desc.format;
                    clearColorStorage[index] = item.desc.colors[index].clear;
                }
                const std::optional<TextureFormat> depthFormat = depth
                    ? std::optional<TextureFormat>{depth->desc.format} : std::nullopt;
                vk::RenderPass renderPass{};
                if (!impl_->get_cached_render_pass(
                        std::span<const TextureFormat>(colorFormatStorage.data(), colors.size()),
                        depthFormat,
                        std::span<const bool>(clearColorStorage.data(), colors.size()),
                        depth ? item.desc.depth->clear : false,
                        renderPass, error)) {
                    return false;
                }
                vk::Framebuffer framebuffer{};
                if (!impl_->get_cached_framebuffer(
                        renderPass,
                        std::span<const vk::ImageView>(attachmentViews.data(), viewCount),
                        width, height, framebuffer, error)) {
                    return false;
                }
                std::array<vk::ClearValue, 5> clearValues{};
                std::uint32_t clearCount = 0U;
                for (const auto& attachment : item.desc.colors) {
                    clearValues[clearCount].color.float32[0] = attachment.clearR;
                    clearValues[clearCount].color.float32[1] = attachment.clearG;
                    clearValues[clearCount].color.float32[2] = attachment.clearB;
                    clearValues[clearCount].color.float32[3] = attachment.clearA;
                    ++clearCount;
                }
                if (depth) {
                    clearValues[clearCount].depthStencil.depth = item.desc.depth->clearDepth;
                    clearValues[clearCount].depthStencil.stencil = 0U;
                    ++clearCount;
                }
                const vk::Rect2D renderArea{
                    vk::Offset2D{0, 0}, vk::Extent2D{width, height}};
                const vk::RenderPassBeginInfo passBegin{
                    vk::StructureTypeRenderPassBeginInfo, nullptr, renderPass,
                    framebuffer, renderArea, clearCount, clearValues.data()};
                impl_->fn.cmdBeginRenderPass(native, &passBegin, vk::SubpassContentsInline);
                nativePassOpen = true;
                activeGraphicsPipeline = {};
                activeGraphicsGroups.clear();
                return true;
            } else if constexpr (std::is_same_v<T, Impl::EndRenderPassCommand>) {
                if (!nativePassOpen) { set_error(error, "Vulkan render-pass end without begin"); return false; }
                impl_->fn.cmdEndRenderPass(native); nativePassOpen = false;
                activeGraphicsPipeline = {}; activeGraphicsGroups.clear(); return true;
            } else if constexpr (std::is_same_v<T, Impl::BindPipelineCommand>) {
                auto* pipeline = impl_->graphics_pipeline(item.pipeline, error);
                if (!pipeline || !nativePassOpen) return false;
                if (pipeline->building.valid() && !impl_->finish_build(*pipeline, error)) return false;
                if (!pipeline->pipeline) { set_error(error, "Vulkan graphics pipeline could not be built"); return false; }
                impl_->fn.cmdBindPipeline(native, vk::PipelineBindPointGraphics,
                                          pipeline->pipeline);
                activeGraphicsPipeline = item.pipeline;
                activeGraphicsGroups.clear();
                return true;
            } else if constexpr (std::is_same_v<T, Impl::BindComputeGroupCommand>) {
                if (nativePassOpen || !impl_->bind_group(item.group, error)) return false;
                if (activeComputeGroups.size() <= item.index)
                    activeComputeGroups.resize(item.index + 1U);
                activeComputeGroups[item.index] = item.group;
                return true;
            } else if constexpr (std::is_same_v<T, Impl::BindGraphicsGroupCommand>) {
                const auto* pipeline = impl_->graphics_pipeline(activeGraphicsPipeline, error);
                const auto* group = impl_->bind_group(item.group, error);
                if (!pipeline || !group || !nativePassOpen ||
                    item.index >= pipeline->desc.bindGroupLayouts.size() ||
                    group->desc.layout != pipeline->desc.bindGroupLayouts[item.index]) return false;
                if (activeGraphicsGroups.size() <= item.index)
                    activeGraphicsGroups.resize(item.index + 1U);
                activeGraphicsGroups[item.index] = item.group;
                impl_->fn.cmdBindDescriptorSets(native, vk::PipelineBindPointGraphics,
                                                pipeline->layout, item.index, 1U, &group->set,
                                                0U, nullptr);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::DispatchCommand>) {
                const auto* pipeline = impl_->compute_pipeline(item.pipeline, error);
                if (!pipeline || nativePassOpen ||
                    activeComputeGroups.size() < pipeline->desc.bindGroupLayouts.size()) return false;
                impl_->fn.cmdBindPipeline(native, vk::PipelineBindPointCompute, pipeline->pipeline);
                for (std::uint32_t index = 0U;
                     index < static_cast<std::uint32_t>(pipeline->desc.bindGroupLayouts.size());
                     ++index) {
                    const auto* group = impl_->bind_group(activeComputeGroups[index], error);
                    if (!group || group->desc.layout != pipeline->desc.bindGroupLayouts[index])
                        return false;
                    impl_->fn.cmdBindDescriptorSets(native, vk::PipelineBindPointCompute,
                                                    pipeline->layout, index, 1U, &group->set,
                                                    0U, nullptr);
                }
                impl_->fn.cmdDispatch(native, item.groupsX, item.groupsY, item.groupsZ);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::ViewportCommand>) {
                const vk::Viewport viewport{item.viewport.x, item.viewport.y,
                    item.viewport.width, item.viewport.height,
                    item.viewport.minimumDepth, item.viewport.maximumDepth};
                impl_->fn.cmdSetViewport(native, 0U, 1U, &viewport); return true;
            } else if constexpr (std::is_same_v<T, Impl::ScissorCommand>) {
                const vk::Rect2D scissor{{item.scissor.x, item.scissor.y},
                                         {item.scissor.width, item.scissor.height}};
                impl_->fn.cmdSetScissor(native, 0U, 1U, &scissor); return true;
            } else if constexpr (std::is_same_v<T, Impl::ClearDepthRegionCommand>) {
                if (!nativePassOpen) return false;
                vk::ClearAttachment attachment{};
                attachment.aspectMask = vk::ImageAspectDepthBit;
                attachment.clearValue.depthStencil.depth = item.depth;
                attachment.clearValue.depthStencil.stencil = 0U;
                const vk::ClearRect rect{{{item.region.x, item.region.y},
                                          {item.region.width, item.region.height}}, 0U, 1U};
                impl_->fn.cmdClearAttachments(native, 1U, &attachment, 1U, &rect);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::VertexBufferCommand>) {
                const auto* buffer = impl_->buffer(item.buffer, error); if (!buffer) return false;
                const vk::DeviceSize offset = item.offset;
                impl_->fn.cmdBindVertexBuffers(native, 0U, 1U, &buffer->buffer, &offset);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::IndexBufferCommand>) {
                const auto* buffer = impl_->buffer(item.buffer, error); if (!buffer) return false;
                impl_->fn.cmdBindIndexBuffer(native, buffer->buffer, item.offset,
                                             vulkan_index_type(item.format));
                return true;
            } else if constexpr (std::is_same_v<T, Impl::IndirectCommand>) {
                const auto* args = impl_->buffer(item.args, error);
                const auto* count = impl_->buffer(item.count, error);
                if (!nativePassOpen || !args || !count || args->state != ResourceState::ShaderRead ||
                    count->state != ResourceState::ShaderRead) return false;
                impl_->fn.cmdDrawIndexedIndirectCount(native, args->buffer, item.argOffset,
                    count->buffer, item.countOffset, item.limit, item.stride);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::DrawIndexedCommand>) {
                const auto* pipeline = impl_->graphics_pipeline(activeGraphicsPipeline, error);
                if (!pipeline || activeGraphicsGroups.size() < pipeline->desc.bindGroupLayouts.size())
                    return false;
                impl_->fn.cmdDrawIndexed(native, item.indexCount, item.instanceCount,
                                         item.firstIndex, item.vertexOffset,
                                         item.firstInstance);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::TimestampCommand>) {
                const auto* pool = impl_->timestamp_pool(item.pool, error);
                if (!pool || nativePassOpen) return false;
                impl_->fn.cmdWriteTimestamp(native, vk::PipelineStageBottomOfPipeBit,
                                            pool->pool, item.index);
                return true;
            } else if constexpr (std::is_same_v<T, Impl::DebugLabelCommand>) {
                // Labels are debugger metadata: emit only when the debug
                // utils commands are loaded, otherwise replay skips them.
                if (impl_->debugUtilsLabels) {
                    if (item.end) {
                        impl_->fn.cmdEndDebugUtilsLabel(native);
                    } else {
                        const vk::DebugUtilsLabelEXT label{
                            vk::StructureTypeDebugUtilsLabelEXT, nullptr,
                            item.label.c_str(), {0.0F, 0.0F, 0.0F, 0.0F}};
                        impl_->fn.cmdBeginDebugUtilsLabel(native, &label);
                    }
                }
                return true;
            } else if constexpr (std::is_same_v<T, Impl::NativeCallbackCommand>) {
                if (nativePassOpen) {
                    set_error(error, "native Vulkan callback cannot run inside an open render pass");
                    return false;
                }
                if (item.callback) item.callback(native);
                return true;
            }
            return false;
        }, command);
        if (!recorded) {
            // Replay rejects inconsistent command streams; say which command so callers are
            // not left with an empty error string.
            if (error && error->empty()) {
                static constexpr std::array<const char*, std::variant_size_v<Impl::RecordedCommand>> kNames{
                    "copy_buffer", "transition_buffer", "transition_texture", "begin_render_pass",
                    "end_render_pass", "bind_graphics_pipeline", "bind_compute_bind_group",
                    "bind_graphics_bind_group", "dispatch", "set_viewport", "set_scissor",
                    "clear_depth_region", "bind_vertex_buffer", "bind_index_buffer", "draw_indexed",
                    "draw_indexed_indirect_count", "write_timestamp", "debug_label", "native_callback"};
                *error = std::string("Vulkan command list '") + list->debugName + "' rejected " +
                         kNames[command.index()] + " (command " +
                         std::to_string(&command - list->commands.data()) +
                         "): bind groups or pipeline state do not match at submission";
            }
            break;
        }
    }
    if (recorded && nativePassOpen) {
        set_error(error, "Vulkan native render pass remained open"); recorded = false;
    }
    if (recorded)
        recorded = impl_->check(impl_->fn.endCommandBuffer(native), "vkEndCommandBuffer", error);
    const std::function<void()> release = [i = impl_.get(), native] {
        i->fn.freeCommandBuffers(i->device, i->commandPool, 1U, &native);
    };
    const bool launched = recorded && impl_->overlap;
    if (recorded) recorded = launched ? impl_->launch(native, impl_->nextFence, release, error) : impl_->submit_native(native, error);
    if (!launched || !recorded) release();
    if (!recorded) return {};

    for (const auto& command : list->commands) {
        if (std::holds_alternative<Impl::CopyCommand>(command)) ++impl_->statistics.copiesExecuted;
        else if (std::holds_alternative<Impl::BarrierCommand>(command) ||
                 std::holds_alternative<Impl::TextureBarrierCommand>(command))
            ++impl_->statistics.barriersExecuted;
        else if (std::holds_alternative<Impl::DispatchCommand>(command))
            ++impl_->statistics.dispatchesExecuted;
        else if (std::holds_alternative<Impl::BeginRenderPassCommand>(command))
            ++impl_->statistics.renderPassesExecuted;
        else if (std::holds_alternative<Impl::IndirectCommand>(command))
            ++impl_->statistics.indexedDrawsExecuted; // actual count stays on the GPU
        else if (const auto* draw = std::get_if<Impl::DrawIndexedCommand>(&command)) {
            ++impl_->statistics.indexedDrawsExecuted;
            impl_->statistics.indexedTrianglesSubmitted +=
                static_cast<std::uint64_t>(draw->indexCount / 3U) * draw->instanceCount;
        }
    }
    const FenceHandle fence{impl_->nextFence++};
    impl_->lastSubmitted = fence.value;
    if (!launched) impl_->completedFence = fence.value;
    ++impl_->statistics.commandListsSubmitted;
    list->commands.clear();
    retire_slot(*list);
    return fence;
}

bool VulkanDevice::fence_complete(FenceHandle fence) const noexcept {
    if (fence && fence.value > impl_->completedFence) impl_->look_at_flights();
    return fence && fence.value <= impl_->completedFence;
}
bool VulkanDevice::wait(FenceHandle fence, std::string* error) {
    if (!impl_->ready(error)) return false;
    if (!fence || fence.value >= impl_->nextFence) { set_error(error, "unknown Vulkan fence"); return false; }
    if (!impl_->wait_flights(fence.value, error)) return false;
    return fence_complete(fence);
}
bool VulkanDevice::set_overlap(bool on) {
    if (!impl_->ready(nullptr)) return false;
    if (!on && !impl_->settle(nullptr)) return false;
    impl_->overlap = on;
    return true;
}
void VulkanDevice::begin_frame() noexcept {
    if (!impl_->overlap) return;
    (void)impl_->wait_flights(impl_->frameMark, nullptr);
    impl_->look_at_flights();
    impl_->frameMark = impl_->lastSubmitted;
}
void VulkanDevice::begin_uploads() noexcept { ++impl_->uploadDepth; }
bool VulkanDevice::end_uploads(std::string* error) {
    if (impl_->uploadDepth > 0 && --impl_->uploadDepth > 0) return true;
    const bool sent = impl_->flush_uploads(error);
    impl_->drop_upload_arena();
    return sent;
}
void VulkanDevice::before_reuse() noexcept { if (!impl_->overlap) wait_idle(); }
void VulkanDevice::wait_idle() noexcept {
    if (impl_->device && impl_->fn.deviceWaitIdle) {
        const auto start = impl_->traceWaits ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const auto result = impl_->fn.deviceWaitIdle(impl_->device);
        if (impl_->traceWaits) impl_->statistics.deviceIdleWaitNs += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count());
        if (result == vk::ErrorDeviceLost) {
            impl_->status = DeviceStatus::Lost;
            impl_->reason = "vkDeviceWaitIdle reported device loss";
        }
        impl_->finish_flights(std::numeric_limits<std::uint64_t>::max());
    }
    impl_->completedFence = impl_->nextFence > 0U ? impl_->nextFence - 1U : 0U;
}

VulkanNativeHandles VulkanDevice::native_handles() const noexcept {
    VulkanNativeHandles handles{};
    if (!impl_) return handles;
    handles.instance = impl_->instance;
    handles.physicalDevice = impl_->physicalDevice;
    handles.device = impl_->device;
    handles.queue = impl_->queue;
    handles.queueFamily = impl_->queueFamily;
    handles.computeQueue = impl_->computeQueue;
    handles.computeQueueFamily = impl_->computeQueueFamily;
    handles.dedicatedComputeQueue = impl_->hasDedicatedComputeQueue;
    handles.apiVersion = std::min(impl_->requestedApiVersion, impl_->capabilities.apiVersion);
    handles.bufferDeviceAddress = impl_->bufferDeviceAddressEnabled;
    return handles;
}

BufferHandle VulkanDevice::create_device_address_buffer(const BufferDesc& desc, std::string* error) {
    if (!impl_->ready(error)) return {};
    if (!impl_->bufferDeviceAddressEnabled) {
        set_error(error, "Vulkan bufferDeviceAddress feature is not enabled on this device");
        return {};
    }
    if (desc.bytes == 0U) { set_error(error, "Vulkan buffer size must be nonzero"); return {}; }
    vk::MemoryPropertyFlags required{};
    vk::MemoryPropertyFlags preferred{};
    switch (desc.memory) {
    case MemoryDomain::DeviceLocal:
        required = vk::MemoryPropertyDeviceLocalBit;
        preferred = vk::MemoryPropertyDeviceLocalBit;
        break;
    case MemoryDomain::Upload:
        required = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        preferred = required;
        break;
    case MemoryDomain::Readback:
        required = vk::MemoryPropertyHostVisibleBit | vk::MemoryPropertyHostCoherentBit;
        preferred = required | vk::MemoryPropertyHostCachedBit;
        break;
    }
    const vk::BufferUsageFlags usage = vulkan_buffer_usage(desc.usage) | vk::BufferUsageDeviceAddressBit;
    Impl::RawBuffer raw;
    if (!impl_->create_raw_buffer(desc.bytes, usage, required, preferred, raw, error, true)) {
        if (desc.memory == MemoryDomain::DeviceLocal) {
            if (!impl_->create_raw_buffer(desc.bytes, usage, 0U, vk::MemoryPropertyDeviceLocalBit,
                                          raw, error, true)) return {};
        } else return {};
    }
    const auto index = allocate_slot(impl_->buffers);
    auto& slot = impl_->buffers[index];
    slot.alive = true;
    slot.desc = desc;
    slot.state = desc.initialState;
    slot.buffer = raw.buffer;
    slot.memory = raw.memory;
    slot.allocationBytes = raw.bytes;
    slot.memoryProperties = raw.properties;
    slot.madeAfter = impl_->lastSubmitted;
    impl_->name_object(vk::ObjectTypeBuffer, raw.buffer, desc.debugName);
    ++impl_->statistics.buffersCreated;
    return {index, slot.generation};
}

void* VulkanDevice::native_buffer(BufferHandle handle) const noexcept {
    if (!impl_) return nullptr;
    const auto* slot = impl_->buffer(handle, nullptr);
    return slot ? reinterpret_cast<void*>(static_cast<std::uintptr_t>(slot->buffer)) : nullptr;
}

bool VulkanDevice::native_texture(TextureHandle texHandle, TextureViewHandle viewHandle,
                                  VulkanNativeTexture& out) const noexcept {
    out = {};
    if (!impl_) return false;
    const auto* tex = impl_->texture(texHandle, nullptr);
    const auto* view = impl_->texture_view(viewHandle, nullptr);
    if (!tex || !view || !(view->desc.texture == texHandle)) return false;
    out.image = reinterpret_cast<void*>(static_cast<std::uintptr_t>(tex->image));
    out.imageView = reinterpret_cast<void*>(static_cast<std::uintptr_t>(view->view));
    out.vkFormat = static_cast<int>(vulkan_format(tex->desc.format));
    out.width = tex->desc.width;
    out.height = tex->desc.height;
    return true;
}

bool VulkanDevice::record_native_callback(CommandListHandle handle,
                                          std::function<void(void* vkCommandBuffer)> callback,
                                          std::string* error) {
    auto* list = impl_->command(handle, error);
    if (!list) return false;
    if (list->renderPassOpen) {
        set_error(error, "native Vulkan callback cannot be recorded inside a render pass");
        return false;
    }
    if (!callback) {
        set_error(error, "native Vulkan callback must be non-empty");
        return false;
    }
    list->commands.emplace_back(Impl::NativeCallbackCommand{std::move(callback)});
    return true;
}

} // namespace dve::rhi
