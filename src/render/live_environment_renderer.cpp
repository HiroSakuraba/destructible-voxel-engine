#include "dve/profiling.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/rhi/pipeline_preparation.hpp"
#include "dve/voxel_displacement.hpp"
#include "live_visibility.hpp"
#include "live_bounds.hpp"

#include <algorithm>
#include <bit>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <limits>
#include <span>
#include <unordered_set>
#include <utility>

namespace dve::render {
namespace {
constexpr std::size_t kDefaultObjectConstantCapacity = 4U * 1024U * 1024U;
constexpr std::size_t kDefaultCascadeConstantCapacity = 64U * 1024U;

void set_error(std::string* error, std::string message) {
    if (error) *error = std::move(message);
}

std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    if (alignment <= 1U) return value;
    const std::size_t remainder = value % alignment;
    return remainder == 0U ? value : value + alignment - remainder;
}

struct PreparedSubmesh {
    const LivePolygonDraw* draw{};
    const PolygonSubmesh* submesh{};
    rhi::BindGroupHandle objectGroup;
    rhi::BindGroupHandle shadowMaterialGroup;
    rhi::BindGroupHandle mainMaterialGroup;
    bool masked{};
    bool alphaTexturePresent{};
    bool baseColorTexturePresent{};
    bool opacityTexturePresent{};
    bool dashr{};
    std::uint32_t submeshIndex{};
    const MainMaterialDescriptor* mainDescriptor{};
    std::uint64_t seenBy{~std::uint64_t{0U}};
    std::uint32_t instances{1U};
    std::uint32_t indirectFirst{UINT32_MAX};
    std::uint32_t indirectCount{};
    bool clusteredIndices{};
};

struct ObjectUpload {
    GpuLiveObjectConstants object;
    std::array<std::uint32_t, 4> instanceInfo{};
    std::array<float, 4> tint{};
};
static_assert(sizeof(ObjectUpload) == 144U);

constexpr std::uint64_t kSeenByCamera = std::uint64_t{1U} << 63U;

// Batch only adjacent opaque draws. Preserve order and individual shadow
// visibility. The depth and material passes use the same instance ranges.
void batch_visible_submeshes(std::span<PreparedSubmesh> prepared, std::uint32_t maxBatch) {
    const char* flag = std::getenv("DVE_INSTANCE_MESHES");
    if (flag && std::strcmp(flag, "0") == 0) return;
    const auto eligible = [](const PreparedSubmesh& item) {
        return !item.dashr && !item.draw->shadowOnly && (item.seenBy & kSeenByCamera) &&
            item.draw->instanceCount == 1U && !item.draw->asset->deformation &&
            item.draw->asset->materials[item.submesh->materialIndex].blendMode == MaterialBlendMode::Opaque &&
            item.draw->asset->materials[item.submesh->materialIndex].transmission == 0.0F;
    };
    for (std::size_t i = 0; i < prepared.size(); ++i) {
        auto& head = prepared[i];
        if (!eligible(head)) continue;
        while (i + 1 < prepared.size() && head.instances < maxBatch) {
            auto& next = prepared[i + 1];
            if (!eligible(next) || head.draw->mirror != next.draw->mirror ||
                head.submeshIndex != next.submeshIndex || head.mainMaterialGroup != next.mainMaterialGroup) break;
            next.instances = 0;
            ++head.instances;
            ++i;
        }
    }
}


constexpr std::size_t kSurfaceFallbackBytes = 256U;

GpuLiveObjectConstants make_object_constants(const LivePolygonDraw& draw,
                                             const PolygonSubmesh& submesh) {
    GpuLiveObjectConstants result;
    result.objectToWorld = draw.objectToWorld;
    result.heatCelsius = draw.heatCelsius;
    const std::uint64_t objectId = draw.asset->objectId;
    result.objectIdLow = static_cast<std::uint32_t>(objectId & 0xFFFFFFFFULL);
    result.objectIdHigh = static_cast<std::uint32_t>(objectId >> 32U);
    result.materialIndex = submesh.materialIndex;
    const auto& material = draw.asset->materials[submesh.materialIndex];
    const auto& binding = draw.asset->materialBindings[submesh.materialIndex];
    const bool masked = material.blendMode == MaterialBlendMode::Masked;
    const bool baseColorTexture = binding.baseColor.texture.has_value();
    const bool opacityTexture = binding.opacity.texture.has_value();
    const bool alphaTexture = baseColorTexture || opacityTexture;
    if (masked) result.flags |= kLiveObjectFlagAlphaMasked;
    if (alphaTexture) result.flags |= kLiveObjectFlagAlphaTexturePresent;
    if (binding.doubleSided) result.flags |= kLiveObjectFlagDoubleSided;
    if (baseColorTexture) result.flags |= kLiveObjectFlagBaseColorTexturePresent;
    if (opacityTexture) result.flags |= kLiveObjectFlagOpacityTexturePresent;
    if (binding.mapping.mappingMode == MaterialMappingMode::UV1 || binding.baseColor.texcoord == 1U)
        result.flags |= kLiveObjectFlagMaskUsesUv1;
    result.alphaCutoff = binding.alphaCutoff;
    result.baseAlpha = material.baseColor.w;
    if (draw.firstSurfaceRecord != 0U)
        result.surfaceRecord = static_cast<float>(draw.firstSurfaceRecord + static_cast<std::uint32_t>(&submesh - draw.asset->submeshes.data()));
    return result;
}

GpuLiveCascadeConstants make_cascade_constants(const CascadedShadowPlan& plan,
                                               const CascadedShadowCascade& cascade) {
    GpuLiveCascadeConstants result;
    result.centerRadius = {cascade.snappedCenter.x, cascade.snappedCenter.y,
                           cascade.snappedCenter.z, cascade.radiusMeters};
    result.lightRight = {cascade.lightRight.x, cascade.lightRight.y, cascade.lightRight.z, 0.0F};
    result.lightUp = {cascade.lightUp.x, cascade.lightUp.y, cascade.lightUp.z, 0.0F};
    result.lightForward = {cascade.lightForward.x, cascade.lightForward.y,
                           cascade.lightForward.z, 0.0F};
    result.depthAndAtlas = {cascade.minimumLightDepth, cascade.maximumLightDepth,
                            static_cast<float>(cascade.index), cascade.lampTangent};
    const float atlasWidth = static_cast<float>(std::max(plan.atlasWidth, 1U));
    const float atlasHeight = static_cast<float>(std::max(plan.atlasHeight, 1U));
    result.atlasScaleOffset = {
        static_cast<float>(cascade.atlas.width) / atlasWidth,
        static_cast<float>(cascade.atlas.height) / atlasHeight,
        static_cast<float>(cascade.atlas.x) / atlasWidth,
        static_cast<float>(cascade.atlas.y) / atlasHeight};
    return result;
}

} // namespace

GpuLiveSunConstants make_live_sun_constants(
    const CascadedShadowPlan* plan, Float3 sunDirection, Float3 sunColor, float radianceScale,
    float shadowStrength, Float3 cameraForward) noexcept {
    GpuLiveSunConstants result;
    const float length = std::sqrt(sunDirection.x * sunDirection.x + sunDirection.y * sunDirection.y +
                                   sunDirection.z * sunDirection.z);
    // Without a sun the maps may still hold what a lamp sees
    const bool lamp = plan != nullptr && plan->lampMaps > 0U;
    if (!(length > 0.0F) || (!(radianceScale > 0.0F) && !lamp)) return result;
    result.sunDirectionIntensity = {sunDirection.x / length, sunDirection.y / length,
                                    sunDirection.z / length, std::max(radianceScale, 0.0F)};
    result.sunColorShadowStrength = {sunColor.x, sunColor.y, sunColor.z, std::clamp(shadowStrength, 0.0F, 1.0F)};
    if (plan == nullptr || plan->cascades.empty() || plan->atlasWidth == 0U || plan->atlasHeight == 0U)
        return result;
    const std::size_t count = std::min<std::size_t>(plan->cascades.size() - plan->lampMaps, 4U);
    result.cameraForwardCascadeCount = {cameraForward.x, cameraForward.y, cameraForward.z,
                                        static_cast<float>(count)};
    result.shadowAtlasTexelBias = {1.0F / static_cast<float>(plan->atlasWidth),
                                   1.0F / static_cast<float>(plan->atlasHeight),
                                   plan->settings.receiverBiasMeters, plan->settings.normalBiasMeters};
    if (count == 0U) return result;
    for (std::size_t index = 0U; index < 4U; ++index) {
        const auto& cascade = plan->cascades[std::min(index, count - 1U)];
        result.cascadeSplitFar[index] = cascade.splitFarMeters;
        if (index >= count) continue;
        const GpuLiveCascadeConstants packed = make_cascade_constants(*plan, cascade);
        result.cascadeCenterRadius[index] = packed.centerRadius;
        result.cascadeRight[index] = packed.lightRight;
        result.cascadeUp[index] = packed.lightUp;
        result.cascadeForward[index] = packed.lightForward;
        result.cascadeDepth[index] = {cascade.minimumLightDepth, cascade.maximumLightDepth, 0.0F, 0.0F};
        result.cascadeAtlasScaleOffset[index] = packed.atlasScaleOffset;
    }
    return result;
}

namespace {

bool create_range_group(rhi::IDevice& device, rhi::BindGroupLayoutHandle layout,
                        rhi::BufferHandle buffer, std::size_t offset, std::size_t bytes,
                        std::string debugName, rhi::BindGroupHandle& output,
                        std::string* error) {
    rhi::BindGroupDesc desc;
    desc.layout = layout;
    desc.debugName = std::move(debugName);
    desc.entries = {{0U, buffer, {}, offset, bytes, {}}};
    output = device.create_bind_group(desc, error);
    return static_cast<bool>(output);
}

bool bind_mesh(rhi::IDevice& device, rhi::CommandListHandle commands,
               const LivePolygonDraw& draw, std::string* error, bool clustered = false) {
    if (!draw.mirror || !draw.asset || draw.instanceCount == 0U ||
        !draw.mirror->vertex_buffer() || !draw.mirror->index_buffer()) {
        set_error(error, "live environment polygon draw is incomplete");
        return false;
    }
    return device.bind_vertex_buffer(commands, 0U, draw.mirror->vertex_buffer(), 0U,
                                     static_cast<std::uint32_t>(sizeof(GpuPolygonVertex)), error) &&
           device.bind_index_buffer(commands, clustered ? draw.mirror->cluster_buffer() : draw.mirror->index_buffer(), 0U,
                                    rhi::IndexFormat::Uint32, error);
}

Float3 dashr_cross(Float3 a, Float3 b) noexcept {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
float dashr_dot(Float3 a, Float3 b) noexcept { return a.x*b.x+a.y*b.y+a.z*b.z; }

bool make_dashr_shadow_draw(const PreparedSubmesh& item,
                            const CascadedShadowCascade& cascade,
                            DashrShadowDraw& out, std::string* error) {
    const auto& m = item.draw->objectToWorld;
    const Float3 x{m[0],m[1],m[2]}, y{m[4],m[5],m[6]}, z{m[8],m[9],m[10]};
    const float determinant = dashr_dot(x,dashr_cross(y,z));
    if (!std::isfinite(determinant) || std::abs(determinant) < 1.0e-8F) {
        set_error(error, "DASHR shadow object transform is singular");
        return false;
    }
    const Float3 forward = cascade.lightForward;
    out.lightRayDirectionObject = {
        dashr_dot(dashr_cross(y,z),forward)/determinant,
        dashr_dot(dashr_cross(z,x),forward)/determinant,
        dashr_dot(dashr_cross(x,y),forward)/determinant};
    const float radius = std::max(cascade.radiusMeters,1.0e-5F);
    const float depthRange = std::max(
        cascade.maximumLightDepth-cascade.minimumLightDepth,1.0e-5F);
    Matrix4 worldToClip = Matrix4::identity();
    const Float3 right = cascade.lightRight, up = cascade.lightUp;
    const Float3 center = cascade.snappedCenter;
    worldToClip.values = {
        right.x/radius,-up.x/radius,forward.x/depthRange,0,
        right.y/radius,-up.y/radius,forward.y/depthRange,0,
        right.z/radius,-up.z/radius,forward.z/depthRange,0,
        -dashr_dot(center,right)/radius,dashr_dot(center,up)/radius,
        -cascade.minimumLightDepth/depthRange,1};
    Matrix4 objectToWorld;
    objectToWorld.values = m;
    out.objectToLightClip = multiply(worldToClip,objectToWorld).values;
    out.shell = &item.draw->dashr->shell();
    out.atlas = &item.draw->dashr->atlas();
    out.shellSubmeshIndex = item.submeshIndex;
    const auto heightIndex = static_cast<std::uint32_t>(MainMaterialTextureChannel::Height);
    out.heightView = item.mainDescriptor->textureViews[heightIndex];
    out.heightSampler = item.mainDescriptor->samplers[heightIndex];
    const auto& transform = item.draw->asset->materialBindings[
        item.submesh->materialIndex].mapping.baseTransform;
    out.heightUvScale = transform.scale;
    out.heightUvOffset = transform.offset;
    out.heightUvRotationRadians = transform.rotationRadians;
    out.settings = item.draw->dashr->settings();
    return true;
}
} // namespace

bool LiveEnvironmentShaderBytecode::valid() const noexcept {
    return !skyboxVertex.empty() && !skyboxFragment.empty() &&
           !materialVertex.empty() && !materialFragment.empty() &&
           !shadowVertex.empty();
}

bool LiveEnvironmentRendererResources::valid() const noexcept {
    return frameConstants && localProbeData && objectConstants && cascadeConstants &&
           frameLayout && objectLayout && cascadeLayout && frameGroup &&
           skyboxPipeline && materialPipeline && shadowOpaquePipeline &&
           skyboxVertices && skyboxIndices && frameConstantCapacity > 0U &&
           objectConstantCapacity >= sizeof(GpuLiveObjectConstants) &&
           cascadeConstantCapacity >= sizeof(GpuLiveCascadeConstants) &&
           objectConstantStride >= sizeof(GpuLiveObjectConstants) &&
           cascadeConstantStride >= sizeof(GpuLiveCascadeConstants) &&
           materialResidency && shadowMaterials && shadowMaterials->valid() &&
           mainMaterials && mainMaterials->valid();
}

bool destroy_live_environment_renderer(rhi::IDevice& device,
                                       LiveEnvironmentRendererResources& r,
                                       std::string* error) {
    device.before_reuse();
    bool ok = true;
    std::string local;
    auto destroy = [&](bool result) {
        if (!result) {
            ok = false;
            if (error && error->empty()) *error = local;
        }
        local.clear();
    };
    for (auto& batch : r.retiredGroups)
        for (auto group : batch.groups)
            if (group) destroy(device.destroy_bind_group(group, &local));
    r.retiredGroups.clear();
    if (r.cachedMainFrameGroup) {
        destroy(device.destroy_bind_group(r.cachedMainFrameGroup, &local));
        r.cachedMainFrameGroup = {};
        r.cachedMainFrameKey = {};
    }
    for (auto group : r.objectSlotGroups)
        if (group) destroy(device.destroy_bind_group(group, &local));
    r.objectSlotGroups.clear();
    for (auto group : r.cascadeSlotGroups)
        if (group) destroy(device.destroy_bind_group(group, &local));
    r.cascadeSlotGroups.clear();
    if (r.depthPrepassPipeline) destroy(device.destroy_graphics_pipeline(r.depthPrepassPipeline, &local));
    if (r.skyboxPipeline) destroy(device.destroy_graphics_pipeline(r.skyboxPipeline, &local));
    if (r.materialPipeline) destroy(device.destroy_graphics_pipeline(r.materialPipeline, &local));
    if (r.clearGlassPipeline) destroy(device.destroy_graphics_pipeline(r.clearGlassPipeline, &local));
    r.opticalScene.reset();
    if (r.shadowOpaquePipeline) destroy(device.destroy_graphics_pipeline(r.shadowOpaquePipeline, &local));
    if (r.shadowMaskedPipeline) destroy(device.destroy_graphics_pipeline(r.shadowMaskedPipeline, &local));
    r.shadowMaterials.reset();
    r.mainMaterials.reset();
    r.materialResidency.reset();
    if (r.frameGroup) destroy(device.destroy_bind_group(r.frameGroup, &local));
    if (r.giFallbackView) destroy(device.destroy_texture_view(r.giFallbackView, &local));
    if (r.giFallback) destroy(device.destroy_texture(r.giFallback, &local));
    if (r.aoFallbackView) destroy(device.destroy_texture_view(r.aoFallbackView, &local));
    if (r.aoFallback) destroy(device.destroy_texture(r.aoFallback, &local));
    if (r.aoSampler) destroy(device.destroy_sampler(r.aoSampler, &local));
    if (r.frameLayout) destroy(device.destroy_bind_group_layout(r.frameLayout, &local));
    if (r.objectLayout) destroy(device.destroy_bind_group_layout(r.objectLayout, &local));
    if (r.cascadeLayout) destroy(device.destroy_bind_group_layout(r.cascadeLayout, &local));
    if (r.frameConstants) destroy(device.destroy_buffer(r.frameConstants, &local));
    if (r.localProbeData) destroy(device.destroy_buffer(r.localProbeData, &local));
    if (r.surfaceFallback) destroy(device.destroy_buffer(r.surfaceFallback, &local));
    if (r.objectConstants) destroy(device.destroy_buffer(r.objectConstants, &local));
    if (r.cascadeConstants) destroy(device.destroy_buffer(r.cascadeConstants, &local));
    if (r.skyboxVertices) destroy(device.destroy_buffer(r.skyboxVertices, &local));
    if (r.skyboxIndices) destroy(device.destroy_buffer(r.skyboxIndices, &local));
    if (r.timestampPool) destroy(device.destroy_timestamp_query_pool(r.timestampPool, &local));
    r = {};
    return ok;
}

bool create_live_environment_renderer(rhi::IDevice& device,
                                      const EnvironmentLightingGpuResources& lighting,
                                      const CascadedShadowAtlasResources& shadowAtlas,
                                      const LiveEnvironmentShaderBytecode& bytecode,
                                      std::size_t maximumFrameConstantBytes,
                                      rhi::TextureFormat colorFormat,
                                      LiveEnvironmentRendererResources& out,
                                      std::string* error,
                                      MaterialSamplerPolicy samplerPolicy,
                                      bool emitDebugLabels) {
    if (!lighting.valid() || !shadowAtlas.valid() || !bytecode.valid() ||
        maximumFrameConstantBytes < 96U || colorFormat == rhi::TextureFormat::D32Float) {
        set_error(error, "live environment renderer creation arguments are invalid");
        return false;
    }
    LiveEnvironmentRendererResources r;
    std::string local;
    // Exact variants use the same RHI pipeline cache from PSO-1. Stage every
    // optional shader/state permutation before the bundle can be published.
    rhi::PipelinePreparationQueue prewarm(device);
    constexpr std::uint64_t epoch=1U; // local queue, not a persisted scene ID
    auto fail = [&](std::string message) {
        // Destroy unadopted PSOs BEFORE their layouts and descriptor resources.
        prewarm.clear();
        std::string ignored;
        (void)destroy_live_environment_renderer(device, r, &ignored);
        set_error(error, std::move(message));
        return false;
    };
    r.materialResidency = std::make_unique<MaterialResourceResidency>(device, samplerPolicy);
    r.emitDebugLabels = emitDebugLabels;
    r.shadowMaterials = std::make_unique<ShadowMaterialDescriptorTable>(device, *r.materialResidency);
    if (!r.shadowMaterials->initialize(&local)) return fail(local);
    r.mainMaterials = std::make_unique<MainMaterialDescriptorTable>(device, *r.materialResidency);
    if (!r.mainMaterials->initialize(shadowAtlas.depthAtlasView,
                                     shadowAtlas.dynamicDepthAtlasView,
                                     shadowAtlas.comparisonSampler, &local)) return fail(local);
    const std::size_t uniformAlignment = std::max<std::size_t>(
        16U, device.capabilities().minUniformBufferOffsetAlignment);
    r.frameConstantCapacity = maximumFrameConstantBytes;
    r.objectConstantStride = align_up(sizeof(ObjectUpload),
        std::max<std::size_t>(uniformAlignment, device.capabilities().minStorageBufferOffsetAlignment));
    r.cascadeConstantStride = align_up(sizeof(GpuLiveCascadeConstants), uniformAlignment);
    r.objectConstantCapacity = align_up(kDefaultObjectConstantCapacity, r.objectConstantStride);
    r.cascadeConstantCapacity = align_up(std::max<std::size_t>(kDefaultCascadeConstantCapacity, kMaximumShadowMaps * r.cascadeConstantStride), r.cascadeConstantStride);

    auto create_constant_buffer = [&](std::size_t bytes, std::string name) {
        rhi::BufferDesc desc;
        desc.bytes = bytes;
        desc.usage = rhi::BufferUsage::Constant | rhi::BufferUsage::CopyDestination;
        desc.memory = rhi::MemoryDomain::Upload;
        desc.initialState = rhi::ResourceState::ShaderRead;
        desc.debugName = std::move(name);
        return device.create_buffer(desc, &local);
    };
    r.frameConstants = create_constant_buffer(r.frameConstantCapacity, "Live environment frame constants");
    if (!r.frameConstants) return fail(local);
    rhi::BufferDesc localProbes;
    localProbes.bytes=kLocalProbeGpuCapacity;
    localProbes.usage=rhi::BufferUsage::Storage|rhi::BufferUsage::CopyDestination;
    localProbes.memory=rhi::MemoryDomain::Upload;
    localProbes.initialState=rhi::ResourceState::ShaderRead;
    localProbes.debugName="Live LP-2B local irradiance and reflection probe data";
    r.localProbeData=device.create_buffer(localProbes,&local);
    if(!r.localProbeData)return fail(local);
    const std::array<ProbeFloat4,kLocalProbeHeaderWords> emptyProbeData{};
    if(!device.write_buffer(r.localProbeData,0U,
            std::as_bytes(std::span(emptyProbeData)),&local))return fail(local);
    r.objectConstants = device.create_buffer({r.objectConstantCapacity,
        rhi::BufferUsage::Constant | rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination,
        rhi::MemoryDomain::Upload, "Live environment object constants", rhi::ResourceState::ShaderRead}, &local);
    if (!r.objectConstants) return fail(local);
    r.cascadeConstants = create_constant_buffer(r.cascadeConstantCapacity, "Live environment cascade constants");
    if (!r.cascadeConstants) return fail(local);

    rhi::BindGroupLayoutDesc frameLayout;
    frameLayout.debugName = "Live environment frame layout";
    frameLayout.bindings = {{0U, rhi::BindingType::UniformBuffer,
                             rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment},
                            {1U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                            {2U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                            {3U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
                            {4U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                            {5U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                            {6U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
                            {7U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
                            {8U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
                            {9U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
                            {10U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment}};
    r.frameLayout = device.create_bind_group_layout(frameLayout, &local);
    if (!r.frameLayout) return fail(local);
    rhi::BindGroupLayoutDesc objectLayout;
    objectLayout.debugName = "Live environment object layout";
    objectLayout.bindings = {{0U, rhi::BindingType::UniformBuffer,
                              rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment},
                             {1U, rhi::BindingType::StorageBufferReadOnly,
                              rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment}};
    r.objectLayout = device.create_bind_group_layout(objectLayout, &local);
    if (!r.objectLayout) return fail(local);
    rhi::BindGroupLayoutDesc cascadeLayout;
    cascadeLayout.debugName = "Live environment cascade layout";
    cascadeLayout.bindings = {{0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Vertex}};
    r.cascadeLayout = device.create_bind_group_layout(cascadeLayout, &local);
    if (!r.cascadeLayout) return fail(local);

    {
        rhi::SamplerDesc aoSampler;
        aoSampler.minFilter = aoSampler.magFilter = rhi::FilterMode::Linear;
        aoSampler.mipmapFilter = rhi::MipmapFilterMode::Nearest;
        aoSampler.addressU = aoSampler.addressV = aoSampler.addressW = rhi::AddressMode::ClampToEdge;
        aoSampler.debugName = "Live ambient occlusion sampler";
        r.aoSampler = device.create_sampler(aoSampler, &local);
        if (!r.aoSampler) return fail(local);
        rhi::TextureDesc white;
        white.format = rhi::TextureFormat::RGBA8Unorm;
        white.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination;
        white.initialState = rhi::ResourceState::ShaderRead;
        white.debugName = "Live ambient occlusion fallback (white)";
        r.aoFallback = device.create_texture(white, &local);
        if (!r.aoFallback) return fail(local);
        const std::array<std::uint8_t, 4> pixel{255U, 255U, 255U, 255U};
        if (!device.write_texture(r.aoFallback, 0U, 0U, std::as_bytes(std::span(pixel)), 4U, &local))
            return fail(local);
        r.aoFallbackView = device.create_texture_view({r.aoFallback, 0U, 1U, 0U, 1U,
                                                       "Live ambient occlusion fallback view"}, &local);
        if (!r.aoFallbackView) return fail(local);
        rhi::TextureDesc none = white;
        none.debugName = "Live indirect light fallback (transparent)";
        r.giFallback = device.create_texture(none, &local);
        if (!r.giFallback) return fail(local);
        const std::array<std::uint8_t, 4> clear{0U, 0U, 0U, 0U};
        if (!device.write_texture(r.giFallback, 0U, 0U, std::as_bytes(std::span(clear)), 4U, &local))
            return fail(local);
        r.giFallbackView = device.create_texture_view({r.giFallback, 0U, 1U, 0U, 1U,
                                                       "Live indirect light fallback view"}, &local);
        if (!r.giFallbackView) return fail(local);
    }
    {
        rhi::BufferDesc none;
        none.bytes = kSurfaceFallbackBytes;
        none.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination;
        none.memory = rhi::MemoryDomain::DeviceLocal;
        none.initialState = rhi::ResourceState::ShaderRead;
        none.debugName = "Live surface record fallback (zeros)";
        r.surfaceFallback = device.create_buffer(none, &local);
        const std::array<std::byte, kSurfaceFallbackBytes> zeros{};
        if (!r.surfaceFallback || !device.write_buffer(r.surfaceFallback, 0U, zeros, &local)) return fail(local);
    }
    rhi::BindGroupDesc frameGroup;
    frameGroup.layout = r.frameLayout;
    frameGroup.debugName = "Live environment frame group";
    frameGroup.entries = {{0U, r.frameConstants, {}, 0U, maximumFrameConstantBytes, {}},
                          {1U, {}, r.aoFallbackView, 0U, 0U, r.aoSampler},
                          {2U, {}, r.giFallbackView, 0U, 0U, r.aoSampler},
                          {3U, r.localProbeData, {}, 0U, kLocalProbeGpuCapacity, {}},
                          {4U, {}, lighting.specularPrefilterView, 0U, 0U, lighting.sampler},
                          {5U, {}, lighting.specularPrefilterView, 0U, 0U, lighting.sampler},
                          {6U, r.surfaceFallback, {}, 0U, kSurfaceFallbackBytes, {}},
                          {7U, r.surfaceFallback, {}, 0U, kSurfaceFallbackBytes, {}},
                          {8U, r.surfaceFallback, {}, 0U, kSurfaceFallbackBytes, {}},
                          {9U, r.surfaceFallback, {}, 0U, kSurfaceFallbackBytes, {}},
                          {10U, {}, r.giFallbackView, 0U, 0U, r.aoSampler}};
    r.frameGroup = device.create_bind_group(frameGroup, &local);
    if (!r.frameGroup) return fail(local);

    rhi::BufferDesc vertices;
    vertices.bytes = 16U;
    vertices.usage = rhi::BufferUsage::Vertex;
    vertices.memory = rhi::MemoryDomain::DeviceLocal;
    vertices.initialState = rhi::ResourceState::ShaderRead;
    vertices.debugName = "Skybox procedural vertex placeholder";
    r.skyboxVertices = device.create_buffer(vertices, &local);
    if (!r.skyboxVertices) return fail(local);
    const std::array<std::uint32_t, 3> indices{0U, 1U, 2U};
    rhi::BufferDesc indexDesc;
    indexDesc.bytes = sizeof(indices);
    indexDesc.usage = rhi::BufferUsage::Index;
    indexDesc.memory = rhi::MemoryDomain::Upload;
    indexDesc.initialState = rhi::ResourceState::ShaderRead;
    indexDesc.debugName = "Skybox fullscreen triangle indices";
    r.skyboxIndices = device.create_buffer(indexDesc, &local);
    if (!r.skyboxIndices) return fail(local);
    if (!device.write_buffer(r.skyboxIndices, 0U, std::as_bytes(std::span(indices)), &local))
        return fail(local);

    auto make_pipeline = [&](std::string name, const std::vector<std::byte>& vs,
                             const std::vector<std::byte>& ps,
                             std::vector<rhi::BindGroupLayoutHandle> layouts,
                             std::optional<rhi::TextureFormat> pipelineColor,
                             bool depthTest, bool depthWrite, rhi::CullMode cull) {
        rhi::GraphicsPipelineDesc desc;
        const bool meshPipeline=name!="Live environment skybox";
        const bool shadowCasterPipeline=name.find("shadow caster")!=std::string::npos;
        desc.debugName = std::move(name);
        if(meshPipeline){
            desc.vertexBuffer=rhi::VertexBufferLayoutDesc{sizeof(GpuPolygonVertex),false};
            if(shadowCasterPipeline){
                // Shadow caster VS (live_csm_caster_vs.hlsl) omits location 2 (TANGENT).
                desc.vertexAttributes={{0U,rhi::VertexFormat::Float3,0U},{1U,rhi::VertexFormat::Float3,12U},
                    {3U,rhi::VertexFormat::Float2,40U},{4U,rhi::VertexFormat::Float4,48U},
                    {5U,rhi::VertexFormat::Float2,64U}};
            } else {
                desc.vertexAttributes={{0U,rhi::VertexFormat::Float3,0U},{1U,rhi::VertexFormat::Float3,12U},
                    {2U,rhi::VertexFormat::Float4,24U},{3U,rhi::VertexFormat::Float2,40U},
                    {4U,rhi::VertexFormat::Float4,48U},{5U,rhi::VertexFormat::Float2,64U}};
            }
        }
        desc.vertexBytecode = vs;
        desc.fragmentBytecode = ps;
        if (ps.empty()) desc.fragmentEntryPoint.clear();
        desc.bindGroupLayouts = std::move(layouts);
        desc.colorFormat = pipelineColor;
        desc.depthFormat = rhi::TextureFormat::D32Float;
        desc.depthTest = depthTest;
        desc.depthWrite = depthWrite;
        desc.depthCompare = rhi::CompareOp::LessEqual;
        desc.cullMode = cull;
        const std::string key=desc.debugName;
        return prewarm.stage_graphics(epoch,key,std::move(desc),&local);
    };
    if (!make_pipeline("Live environment skybox", bytecode.skyboxVertex,
        bytecode.skyboxFragment, {r.frameLayout, lighting.bindGroupLayout}, colorFormat,
        false, false, rhi::CullMode::Disabled)) return fail(local);
    if (!make_pipeline("Live depth prepass", bytecode.materialVertex, {},
        {r.frameLayout, r.objectLayout}, std::nullopt, true, true,
        rhi::CullMode::Disabled)) return fail(local);
    if (!make_pipeline("Live IBL material", bytecode.materialVertex,
        bytecode.materialFragment,
        {r.frameLayout, r.objectLayout, lighting.bindGroupLayout, r.mainMaterials->layout()},
        colorFormat, true, true, rhi::CullMode::Disabled)) return fail(local);
    if(!bytecode.clearGlassFragment.empty()){
        r.opticalScene=std::make_unique<LiveOpticalSceneGpu>(device);
        if(!r.opticalScene->initialize(&local))return fail(local);
        if(!make_pipeline("Live clear glass transport",bytecode.materialVertex,
            bytecode.clearGlassFragment,{r.frameLayout,r.objectLayout,lighting.bindGroupLayout,
                r.mainMaterials->layout(),r.opticalScene->layout()},colorFormat,
                true,true,rhi::CullMode::Disabled)) return fail(local);
    }
    if (!make_pipeline("Live opaque depth-only shadow caster",bytecode.shadowVertex,{},
        {r.frameLayout,r.objectLayout,r.cascadeLayout},std::nullopt,
        true,true,rhi::CullMode::Disabled)) return fail(local);
    if(!bytecode.shadowFragment.empty()){
        if(!make_pipeline("Live alpha-masked depth-only shadow caster",
            bytecode.shadowVertex,bytecode.shadowFragment,
            {r.frameLayout,r.objectLayout,r.cascadeLayout,r.shadowMaterials->layout()},
            std::nullopt,true,true,rhi::CullMode::Disabled)) return fail(local);
    }

    // The publication barrier is all-or-nothing. Vulkan pipeline creation
    // occurs on the loading/owner thread, never during frame recording.
    const auto prepared=prewarm.pump(8U,std::chrono::hours{1});
    if(prepared.failed || !prewarm.ready_to_publish(epoch)) {
        for(const auto* name : {"Live environment skybox","Live depth prepass","Live IBL material",
            "Live clear glass transport","Live opaque depth-only shadow caster",
            "Live alpha-masked depth-only shadow caster"}) {
            if(prewarm.state(epoch,name)==rhi::PipelinePreparationState::Failed)
                return fail("live pipeline prewarm "+std::string(name)+": "+
                            std::string(prewarm.failure_reason(epoch,name)));
        }
        return fail("live environment pipeline preparation incomplete");
    }
    r.skyboxPipeline=prewarm.take_graphics(epoch,"Live environment skybox");
    r.depthPrepassPipeline=prewarm.take_graphics(epoch,"Live depth prepass");
    r.materialPipeline=prewarm.take_graphics(epoch,"Live IBL material");
    if(!bytecode.clearGlassFragment.empty())
        r.clearGlassPipeline=prewarm.take_graphics(epoch,"Live clear glass transport");
    r.shadowOpaquePipeline=prewarm.take_graphics(epoch,
        "Live opaque depth-only shadow caster");
    if(!bytecode.shadowFragment.empty())
        r.shadowMaskedPipeline=prewarm.take_graphics(epoch,
            "Live alpha-masked depth-only shadow caster");
    if(!r.skyboxPipeline || !r.depthPrepassPipeline || !r.materialPipeline || !r.shadowOpaquePipeline ||
       (!bytecode.clearGlassFragment.empty() && !r.clearGlassPipeline) ||
       (!bytecode.shadowFragment.empty() && !r.shadowMaskedPipeline))
        return fail("live environment failed to adopt precompiled pipeline");
    r.preparedPipelineVariants=prepared.compiled;
    prewarm.discard_epoch(epoch);

    if (out.valid()) {
        std::string ignored;
        (void)destroy_live_environment_renderer(device, out, &ignored);
    }
    out = std::move(r);
    return true;
}

bool record_live_environment_frame(rhi::IDevice& device,
                                   const EnvironmentLightingGpuResources& lighting,
                                   const CascadedShadowPlan& shadowPlan,
                                   const CascadedShadowAtlasResources& shadowAtlas,
                                   LiveEnvironmentRendererResources& renderer,
                                   const LiveEnvironmentFrameDesc& frame,
                                   LiveEnvironmentFrameStats& stats,
                                   rhi::FenceHandle* fence,
                                   std::string* error) {
    DVE_PROFILE_ZONE_N("record_live_environment_frame");
    stats = {};
    if (!lighting.valid() || !shadowPlan.validate(error) || !shadowAtlas.valid() ||
        !renderer.valid() || (!frame.colorTarget && !frame.depthPrepassOnly && !frame.shadowMapsOnly) || !frame.depthTarget ||
        frame.width == 0U || frame.height == 0U || frame.frameConstants.empty() ||
        frame.frameConstants.size() > renderer.frameConstantCapacity) {
        set_error(error, "live environment frame description is invalid");
        return false;
    }
    if (!renderer.retiredGroups.empty()) {
        device.before_reuse();
        for (auto& batch : renderer.retiredGroups) {
            for (auto group : batch.groups) {
                if (group && !device.destroy_bind_group(group, error)) return false;
            }
        }
        renderer.retiredGroups.clear();
    }
    const bool hasGlass=frame.drawMaterials&&!frame.glassReplacedLater&&std::any_of(frame.polygonDraws.begin(),frame.polygonDraws.end(),[](const auto& draw){
        return draw.asset&&std::any_of(draw.asset->submeshes.begin(),draw.asset->submeshes.end(),[&](const auto& submesh){
            return submesh.materialIndex<draw.asset->materials.size()&&draw.asset->materials[submesh.materialIndex].transmission>0;});});
    if(hasGlass){
        if(!renderer.clearGlassPipeline||!renderer.opticalScene){
            set_error(error,"GPU transmission requires the live clear-glass shader; opaque substitution is disabled");return false;}
        if(frame.frameConstants.size()<80){set_error(error,"GPU glass requires view-projection and environment frame constants");return false;}
        std::array<float,16> projection{};std::memcpy(projection.data(),frame.frameConstants.data(),64);
        if(std::abs(projection[3])+std::abs(projection[7])+std::abs(projection[11])<1e-8F){
            set_error(error,"GPU clear glass currently requires a perspective camera");return false;}
        std::vector<LiveOpticalInstance> opticalInstances;
        for(const auto& draw:frame.polygonDraws){
            if(!draw.asset||!draw.mirror||!draw.mirror->vertex_buffer()||!draw.mirror->index_buffer()||draw.instanceCount!=1||!draw.dashrSubmeshIndices.empty()){
                set_error(error,"GPU clear glass currently requires one rigid polygon instance per draw without DASHR");return false;}
            opticalInstances.push_back({draw.asset,draw.objectToWorld});
        }
        const auto before=renderer.opticalScene->builds();
        if(!renderer.opticalScene->prepare(opticalInstances,frame.cameraWorldPosition,error))return false;
        stats.opticalSceneBuilds=renderer.opticalScene->builds()-before;
        stats.opticalSceneTriangles=renderer.opticalScene->data().triangles.size();
    }

    if (!device.write_buffer(renderer.frameConstants, 0U, frame.frameConstants, error)) return false;
    // Bytes the caller did not supply (sun/cascade block) must read as zero, not stale memory.
    if (frame.frameConstants.size() < renderer.frameConstantCapacity) {
        const std::size_t tail = std::min(renderer.frameConstantCapacity, kLiveFrameConstantBytes);
        if (frame.frameConstants.size() < tail) {
            const std::vector<std::byte> zeros(tail - frame.frameConstants.size(), std::byte{0});
            if (!device.write_buffer(renderer.frameConstants, frame.frameConstants.size(), zeros, error)) return false;
        }
    }
    const std::array<float,4> cameraPosition{frame.cameraWorldPosition.x,frame.cameraWorldPosition.y,frame.cameraWorldPosition.z,1};
    if(!device.write_buffer(renderer.frameConstants,80U,std::as_bytes(std::span(cameraPosition)),error))return false;

    std::vector<PreparedSubmesh> prepared;
    std::unordered_set<DashrLiveSurfaceInstance*> usedDashrInstances;
    std::vector<rhi::BindGroupHandle> transientGroups;
    std::vector<rhi::BindGroupHandle> dashrShadowGroups;
    std::size_t dashrShadowConstantOffset = 0U;
    std::size_t objectOffset = 0U;
    auto cleanup_groups = [&]() {
        std::string ignored;
        for (auto it = transientGroups.rbegin(); it != transientGroups.rend(); ++it)
            if (*it) (void)device.destroy_bind_group(*it, &ignored);
        transientGroups.clear();
        for (auto it = dashrShadowGroups.rbegin(); it != dashrShadowGroups.rend(); ++it)
            if (*it) (void)device.destroy_bind_group(*it, &ignored);
        dashrShadowGroups.clear();
    };
    // Debug-label bookkeeping for record: fail() closes any open label so
    // the caller's command list is never left unbalanced on an error path.
    rhi::CommandListHandle labelCommands{};
    int openLabels = 0;
    auto close_labels = [&]() {
        std::string ignored;
        while (openLabels > 0) {
            (void)device.end_debug_label(labelCommands, &ignored);
            --openLabels;
        }
    };
    auto fail = [&]() { close_labels(); cleanup_groups(); return false; };

    if (frame.dashrRenderer && !frame.dashrRenderer->retiredBindGroups.empty()) {
        device.before_reuse();
        if (!reclaim_dashr_shell_bind_groups(device,*frame.dashrRenderer,error)) return fail();
    }

    // Who sees a draw: kSeenByCamera, and bit i for shadow map i. A box counts as outside only when all of its corners lie
    // beyond the same side, so nothing is left out that the card would not have cut away itself. Depth is not looked at:
    // a caster in front of a shadow map's range still belongs in it.
    std::array<float, 16> eye{};
    std::memcpy(eye.data(), frame.frameConstants.data(), std::min(sizeof(eye), frame.frameConstants.size()));
    const bool lookForHidden = frame.skipHidden && shadowPlan.cascades.size() < 63U && frame.frameConstants.size() >= sizeof(eye);
    const auto planes = visibility::view_planes(eye);
    const auto seen_by = [&](const LivePolygonDraw& draw) -> std::uint64_t {
        if (!lookForHidden || draw.instanceCount != 1U || !draw.dashrSubmeshIndices.empty()) return ~std::uint64_t{0U};
        const visibility::Box box(draw.mirror->bounds(),draw.objectToWorld);
        std::uint64_t seen = 0U;
        if (!frame.shadowMapsOnly && !draw.shadowOnly && box.visible(planes)) seen |= kSeenByCamera;
        if (frame.drawShadowCasters && !frame.depthPrepassOnly && draw.castsShadow) {
            for (std::size_t c=0; c<shadowPlan.cascades.size(); ++c) {
                const auto& map = shadowPlan.cascades[c];
                if (map.lampTangent > 0 || box.casts(map.snappedCenter,map.lightRight,map.lightUp,map.radiusMeters))
                    seen |= std::uint64_t{1} << c;
            }
        }
        return seen;
    };

    for (const auto& draw : frame.polygonDraws) {
        if (!draw.mirror || !draw.asset || draw.instanceCount == 0U ||
            !draw.mirror->vertex_buffer() || !draw.mirror->index_buffer()) {
            set_error(error, "live environment polygon draw is incomplete");
            return fail();
        }
        if (!draw.dashrSubmeshIndices.empty()) {
            if (!draw.dashr || !frame.dashrRenderer ||
                !frame.dashrRenderer->pbr_valid() || draw.instanceCount != 1U ||
                frame.frameConstants.size() < 80U ||
                draw.dashr->asset_content_hash() != draw.asset->contentHash ||
                !usedDashrInstances.insert(draw.dashr).second ||
                std::any_of(draw.dashrSubmeshIndices.begin(), draw.dashrSubmeshIndices.end(),
                    [&](std::uint32_t index) { return index >= draw.asset->submeshes.size(); }) ||
                !draw.dashr->update_pose(draw.dashrPose, error)) {
                if (error && error->empty())
                    set_error(error, "DASHR scene draw requires one valid posed instance and renderer");
                return fail();
            }
            for (std::size_t index = 0U; index < draw.dashrSubmeshIndices.size(); ++index)
                if (std::find(draw.dashrSubmeshIndices.begin() +
                                  static_cast<std::ptrdiff_t>(index + 1U),
                              draw.dashrSubmeshIndices.end(),
                              draw.dashrSubmeshIndices[index]) !=
                    draw.dashrSubmeshIndices.end()) {
                    set_error(error, "DASHR submesh index is selected more than once");
                    return fail();
                }
        }
        // CPU metric recipes accept rigid poses. Reject unapplied instance scale/shear
        // rather than silently changing the physical grain/bump size on this GPU path.
        if(std::any_of(draw.asset->materials.begin(),draw.asset->materials.end(),[](const auto& m){return m.surfaceDetail.pattern!=SurfacePattern::NoPattern;})){
            const auto& m=draw.objectToWorld;
            const Float3 x{m[0],m[1],m[2]},y{m[4],m[5],m[6]},z{m[8],m[9],m[10]};
            const float determinant=x.x*(y.y*z.z-y.z*z.y)-y.x*(x.y*z.z-x.z*z.y)+z.x*(x.y*y.z-x.z*y.y);
            if(!std::all_of(m.begin(),m.end(),[](float v){return std::isfinite(v);})||!std::isfinite(determinant)||std::abs(m[3])+std::abs(m[7])+std::abs(m[11])+std::abs(m[15]-1)>1e-4F||std::abs(dot(x,x)-1)>1e-4F||std::abs(dot(y,y)-1)>1e-4F||
               std::abs(dot(z,z)-1)>1e-4F||std::abs(dot(x,y))>1e-4F||std::abs(dot(x,z))>1e-4F||std::abs(dot(y,z))>1e-4F||determinant<.9999F){
                set_error(error,"GPU surface detail requires a rigid pose; bake object scale into mesh positions first");
                return fail();
            }
        }
        const std::uint64_t seenBy = seen_by(draw);
        if (lookForHidden && !draw.shadowOnly && draw.instanceCount==1 && draw.dashrSubmeshIndices.empty()) {
            ++stats.cameraTests;
            if (!(seenBy & kSeenByCamera)) ++stats.cameraRejects;
            if (frame.depthPrepassOnly && !(seenBy & kSeenByCamera)) {
                stats.hiddenSubmeshes+=draw.asset->submeshes.size();
                continue;
            }
        }
        for (std::uint32_t submeshIndex = 0U; submeshIndex < draw.asset->submeshes.size();
             ++submeshIndex) {
            const auto& submesh = draw.asset->submeshes[submeshIndex];
            const bool dashr = std::find(draw.dashrSubmeshIndices.begin(),
                                         draw.dashrSubmeshIndices.end(), submeshIndex) !=
                               draw.dashrSubmeshIndices.end();
            if (dashr) {
                const auto eligibility = validate_dashr_submesh(
                    *draw.asset,submeshIndex,draw.dashr->settings(),
                    draw.dashr->atlas_resolution());
                if (!eligibility) {
                    set_error(error,eligibility.message);
                    return fail();
                }
            }
            auto constants = make_object_constants(draw, submesh);
            const Float2 flow = draw.asset->materialBindings[submesh.materialIndex].flow;
            if ((flow.x != 0.0F || flow.y != 0.0F) && std::isfinite(flow.x) && std::isfinite(flow.y) && std::isfinite(frame.flowSeconds)) { // pictures repeat, so whole turns are dropped and the shift stays exact
                constants.uvShift[0] = -static_cast<float>(std::fmod(flow.x * frame.flowSeconds, 1.0));
                constants.uvShift[1] = -static_cast<float>(std::fmod(flow.y * frame.flowSeconds, 1.0));
            }
            const bool masked = (constants.flags & kLiveObjectFlagAlphaMasked) != 0U;
            const bool alphaTexture = (constants.flags & kLiveObjectFlagAlphaTexturePresent) != 0U;
            const bool baseColorTexture = (constants.flags & kLiveObjectFlagBaseColorTexturePresent) != 0U;
            const bool opacityTexture = (constants.flags & kLiveObjectFlagOpacityTexturePresent) != 0U;
            rhi::BindGroupHandle shadowMaterialGroup = renderer.shadowMaterials->fallback_group();
            const auto mainBefore = renderer.mainMaterials->stats().descriptorCacheHits;
            const auto& materials = draw.materialAsset ? *draw.materialAsset : *draw.asset;
            if (!renderer.mainMaterials->ensure_material(materials, submesh.materialIndex, error))
                return fail();
            const auto* mainDescriptor = renderer.mainMaterials->find(
                materials.contentHash, submesh.materialIndex);
            if (!mainDescriptor || !mainDescriptor->bindGroup ||
                !mainDescriptor->materialRecordBuffer || !mainDescriptor->mappingRecordBuffer) {
                set_error(error, "main material descriptor and GPU records were not published");
                return fail();
            }
            if (renderer.mainMaterials->stats().descriptorCacheHits > mainBefore)
                ++stats.persistentMainMaterialDescriptorHits;
            if (masked) {
                const auto before = renderer.shadowMaterials->stats().descriptorCacheHits;
                if (!renderer.shadowMaterials->ensure_material(materials, submesh.materialIndex, error))
                    return fail();
                const auto* descriptor = renderer.shadowMaterials->find(
                    materials.contentHash, submesh.materialIndex);
                if (!descriptor || !descriptor->bindGroup) {
                    set_error(error, "shadow material descriptor was not published");
                    return fail();
                }
                shadowMaterialGroup = descriptor->bindGroup;
                if (renderer.shadowMaterials->stats().descriptorCacheHits > before)
                    ++stats.persistentMaterialDescriptorHits;
            }
            // Its materials are ready all the same, so turning the camera costs nothing
            if (seenBy == 0U) { ++stats.hiddenSubmeshes; continue; }
            if (objectOffset + sizeof(ObjectUpload) > renderer.objectConstantCapacity) {
                set_error(error, "live environment object constant capacity exceeded");
                return fail();
            }
            const ObjectUpload upload{constants, {draw.instanceCount == 1U ?
                static_cast<std::uint32_t>(renderer.objectConstantStride / 16U) : 0U, 0U, 0U, 0U},
                {draw.tint.x, draw.tint.y, draw.tint.z, 1.0F}};
            if (!device.write_buffer(renderer.objectConstants, objectOffset,
                                     std::as_bytes(std::span(&upload, 1U)), error)) return fail();
            const std::size_t objectSlot = objectOffset / renderer.objectConstantStride;
            if (objectSlot >= renderer.objectSlotGroups.size())
                renderer.objectSlotGroups.resize(objectSlot + 1U);
            rhi::BindGroupHandle& group = renderer.objectSlotGroups[objectSlot];
            if (!group) {
                rhi::BindGroupDesc objectGroup;
                objectGroup.layout = renderer.objectLayout;
                objectGroup.debugName = "Live object constant range";
                objectGroup.entries = {
                    {0U, renderer.objectConstants, {}, objectOffset, sizeof(upload), {}},
                    {1U, renderer.objectConstants, {}, objectOffset, renderer.objectConstantCapacity - objectOffset, {}}
                };
                group = device.create_bind_group(objectGroup, error);
                if (!group) return fail();
            }
            prepared.push_back({&draw, &submesh, group, shadowMaterialGroup,
                                mainDescriptor->bindGroup, masked, alphaTexture,
                                baseColorTexture, opacityTexture, dashr, submeshIndex,
                                mainDescriptor, seenBy});
            objectOffset += renderer.objectConstantStride;
            ++stats.objectConstantRanges;
            prepared.back().instances = draw.instanceCount;
        }
    }
    if (!hasGlass) batch_visible_submeshes(prepared, frame.cullShader.empty() ? UINT32_MAX : 64U);

    const bool keepMaps = frame.keepStillShadows && frame.drawShadowCasters && !shadowPlan.keepOtherMaps && frame.refreshStaticShadowCasters && frame.extraGeometry == nullptr &&
        frame.dirtyCascades.empty() && frame.staticDirtyCascades.empty() && frame.dynamicDirtyCascades.empty();
    std::vector<std::uint64_t> stillKeys, movingKeys, oldStill, oldMoving;
    if (keepMaps && renderer.keptShadowAtlas == shadowAtlas.depthAtlas) { oldStill = renderer.keptStaticShadows; oldMoving = renderer.keptDynamicShadows; }
    if (frame.drawShadowCasters && (keepMaps || renderer.keptShadowAtlas == shadowAtlas.depthAtlas)) { renderer.keptShadowAtlas = {}; renderer.keptStaticShadows.clear(); renderer.keptDynamicShadows.clear(); } // until these are drawn
    if (keepMaps) { stillKeys.assign(shadowPlan.cascades.size(), 0U); movingKeys = stillKeys; }
    const auto mixed = [](std::uint64_t h, std::uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; };
    std::vector<rhi::BindGroupHandle> cascadeGroups(shadowPlan.cascades.size());
    std::size_t cascadeOffset = 0U;
    for (const auto& cascade : shadowPlan.cascades) {
        if (cascadeOffset + sizeof(GpuLiveCascadeConstants) > renderer.cascadeConstantCapacity) {
            set_error(error, "live environment cascade constant capacity exceeded");
            return fail();
        }
        const auto constants = make_cascade_constants(shadowPlan, cascade);
        if (!device.write_buffer(renderer.cascadeConstants, cascadeOffset,
                                 std::as_bytes(std::span(&constants, 1U)), error)) return fail();
        const std::size_t cascadeSlot = cascadeOffset / renderer.cascadeConstantStride;
        if (cascadeSlot >= renderer.cascadeSlotGroups.size())
            renderer.cascadeSlotGroups.resize(cascadeSlot + 1U);
        rhi::BindGroupHandle& group = renderer.cascadeSlotGroups[cascadeSlot];
        if (!group) {
            if (!create_range_group(device, renderer.cascadeLayout, renderer.cascadeConstants,
                                    cascadeOffset, sizeof(constants),
                                    "Live cascade constant range", group, error)) return fail();
        }
        cascadeGroups[cascade.index] = group;
        if (keepMaps && cascade.index < stillKeys.size()) {
            std::uint64_t place = 1U; std::array<std::uint32_t, sizeof(constants) / 4U> words; std::memcpy(words.data(), &constants, sizeof(words)); for (const std::uint32_t w : words) place = mixed(place, w);
            for (const std::uint32_t w : {cascade.atlas.x, cascade.atlas.y, cascade.atlas.width, cascade.atlas.height}) place = mixed(place, w);
            std::uint64_t still = place, moving = place; bool stillKnown = true, movingKnown = true;
            for (const auto& item : prepared) {
                if (!item.draw->castsShadow || (item.seenBy != ~std::uint64_t{0U} && (item.seenBy >> cascade.index & 1U) == 0U)) continue;
                std::uint64_t& key = item.draw->staticShadowCaster ? still : moving; bool& known = item.draw->staticShadowCaster ? stillKnown : movingKnown;
                known = known && !item.dashr && !item.masked && item.draw->asset->contentHash != 0U;
                key = mixed(mixed(mixed(key, item.draw->asset->contentHash), item.draw->asset->deformation), static_cast<std::uint64_t>(item.submeshIndex) << 32U | item.draw->instanceCount);
                for (const float v : item.draw->objectToWorld) key = mixed(key, std::bit_cast<std::uint32_t>(v));
            }
            stillKeys[cascade.index] = stillKnown ? std::max<std::uint64_t>(still, 1U) : 0U; movingKeys[cascade.index] = movingKnown ? std::max<std::uint64_t>(moving, 1U) : 0U;
        }
        cascadeOffset += renderer.cascadeConstantStride;
        ++stats.cascadeConstantRanges;
    }

    auto commands = device.begin_commands(rhi::QueueKind::Graphics, "Live environment frame", error);
    if (!commands) return fail();
    labelCommands = commands;
    auto begin_label = [&](const char* name) {
        if (!renderer.emitDebugLabels) return true;
        if (!device.begin_debug_label(commands, name, error)) return false;
        ++openLabels;
        ++stats.debugLabelsEmitted;
        return true;
    };
    auto end_label = [&]() {
        if (!renderer.emitDebugLabels) return true;
        if (!device.end_debug_label(commands, error)) return false;
        --openLabels;
        return true;
    };

    auto timestamp_delta_ms = [&](std::uint64_t beginTick, std::uint64_t endTick) -> double {
        const auto caps = device.capabilities();
        const std::uint64_t mask = caps.timestampValidBits >= 64U
            ? ~std::uint64_t{0U}
            : ((std::uint64_t{1U} << caps.timestampValidBits) - 1U);
        const std::uint64_t delta = (endTick - beginTick) & mask;
        return static_cast<double>(delta) * caps.timestampPeriodNanoseconds * 1.0e-6;
    };
    const bool wantTimestamps = frame.measureGpuTimestamps && device.capabilities().timestampQueries;
    if (wantTimestamps && !renderer.timestampPool) {
        renderer.timestampPool = device.create_timestamp_query_pool(2U, "Live environment GPU timestamps", error);
        if (!renderer.timestampPool) return fail();
    }

    if (frame.depthPrepassOnly) {
        if (!begin_label("Live depth prepass")) return fail();
        if (wantTimestamps && !device.write_timestamp(commands, renderer.timestampPool, 0U, error)) return fail();
        rhi::RenderPassDesc prepass;
        prepass.debugName = "Live depth prepass";
        prepass.depth = rhi::RenderPassDepthAttachment{frame.depthTarget, true, 1.0F};
        if (!device.begin_render_pass(commands, prepass, error) ||
            !device.set_viewport(commands, {0.0F, 0.0F, static_cast<float>(frame.width),
                                            static_cast<float>(frame.height), 0.0F, 1.0F}, error) ||
            !device.set_scissor(commands, {0, 0, frame.width, frame.height}, error) ||
            !device.bind_graphics_pipeline(commands, renderer.depthPrepassPipeline, error) ||
            !device.bind_graphics_bind_group(commands, 0U, renderer.frameGroup, error)) return fail();
        for (const auto& item : prepared) {
            if (!item.instances || item.dashr || item.draw->shadowOnly || (item.seenBy & kSeenByCamera) == 0U || item.draw->asset->materials[item.submesh->materialIndex].transmission > 0) continue;
            if (!device.bind_graphics_bind_group(commands, 1U, item.objectGroup, error) ||
                !bind_mesh(device, commands, *item.draw, error) ||
                !device.draw_indexed(commands, item.submesh->indexCount, item.instances,
                                     item.submesh->firstIndex, 0, 0U, error)) return fail();
            ++stats.materialDraws;
            stats.materialTriangles += static_cast<std::uint64_t>(item.submesh->indexCount / 3U) *
                                       item.instances;
        }
        if (frame.extraGeometry != nullptr &&
            !frame.extraGeometry->record_depth(device, commands, renderer.frameGroup, error)) return fail();
        if (!device.end_render_pass(commands, error) || !end_label()) return fail();
        if (wantTimestamps && !device.write_timestamp(commands, renderer.timestampPool, 1U, error)) return fail();
        const auto prepassSubmitted = device.submit(commands, error);
        if (!prepassSubmitted) return fail();
        if (wantTimestamps && !frame.deferMainTiming) {
            std::array<std::uint64_t, 2> ticks{};
            if (!device.wait(prepassSubmitted, error) ||
                !device.resolve_timestamps(renderer.timestampPool, 0U, ticks, error)) return fail();
            stats.gpuTimestampsValid = true;
            stats.gpuDepthPrepassMilliseconds = timestamp_delta_ms(ticks[0], ticks[1]);
        }
        renderer.retiredGroups.push_back({prepassSubmitted, std::move(transientGroups)});
        if (!dashrShadowGroups.empty())
            frame.dashrRenderer->retiredBindGroups.push_back({prepassSubmitted, std::move(dashrShadowGroups)});
        if (fence) *fence = prepassSubmitted;
        return true;
    }
    if (wantTimestamps && !device.write_timestamp(commands, renderer.timestampPool, 0U, error)) return fail();

    // Shadow maps use their own per-cascade caster masks. Never apply
    // camera occlusion to them. Only rigid, solid coverage is a safe occluder.
    std::vector<LiveVisibility::Candidate> candidates;
    std::uint32_t batches = 0;
    const auto limit = std::min(64U,device.capabilities().maxIndexedIndirectCount);
    if (limit && !hasGlass && frame.drawMaterials && frame.hizSampler && lookForHidden &&
        !frame.hizBuildShader.empty() && !frame.cullShader.empty() &&
        device.capabilities().maxComputeInvocations >= 256U && prepared.size() <= 65535U) {
        for (std::size_t i=0; i<prepared.size(); ++i) {
            auto& item = prepared[i];
            const auto& draw = *item.draw;
            if (!item.instances || item.instances > limit || item.dashr || draw.shadowOnly ||
                !(item.seenBy & kSeenByCamera) || draw.instanceCount != 1 ||
                draw.asset->deformation || !draw.dashrSubmeshIndices.empty()) continue;
            const auto& m = draw.asset->materials[item.submesh->materialIndex];
            if (m.blendMode != MaterialBlendMode::Opaque || m.transmission != 0 ||
                material_has_displacement(m)) continue;
            // A batched draw uses consecutive object records. Keep the original
            // lane as firstInstance even when earlier instances were culled.
            const auto first = static_cast<std::uint32_t>(candidates.size());
            const auto* parts = item.instances == 1 && item.submeshIndex < draw.meshlets.size()
                ? &draw.meshlets[item.submeshIndex] : nullptr;
            // Reserve room for all unprocessed draws, including their instance lanes.
            if (parts && parts->size() > 1 && candidates.size() + parts->size() + prepared.size() - i <= 65535U) {
                item.clusteredIndices = draw.reorderedMeshlets;
                for (const auto& part : *parts) {
                    const auto lo = part.low, hi = part.high;
                    candidates.push_back({draw.objectToWorld, {lo.x,lo.y,lo.z,1}, {hi.x,hi.y,hi.z,0},
                                          part.indexCount,part.firstIndex,0,0,part.sphere,part.cone});
                }
            } else {
                const auto& b = draw.mirror->bounds();
                for (unsigned j=0; j<item.instances; ++j) {
                    candidates.push_back({prepared[i+j].draw->objectToWorld,
                        {b.minimum.x,b.minimum.y,b.minimum.z,0},
                        {b.maximum.x,b.maximum.y,b.maximum.z,0},
                        item.submesh->indexCount,item.submesh->firstIndex});
                }
            }
            item.indirectFirst = first;
            item.indirectCount = static_cast<std::uint32_t>(candidates.size()) - first;
            for (unsigned j=0; j<item.indirectCount; j+=limit) {
                candidates[batches].start = first+j;
                candidates[batches++].count = std::min(limit,item.indirectCount-j);
            }
        }
    }
    std::vector<GpuLiveCascadeConstants> lights;
    if (batches) {
        if (frame.drawShadowCasters && shadowPlan.cascades.size() <= 12 && !shadowPlan.keepOtherMaps) {
            for (const auto& cascade : shadowPlan.cascades)
                lights.push_back(make_cascade_constants(shadowPlan,cascade));
        }
        if (!renderer.visibility || !renderer.visibility->fits(frame,candidates.size())) {
            auto created = std::make_shared<LiveVisibility>(device);
            if (!created->init(frame,static_cast<std::uint32_t>(candidates.size()),error)) return fail();
            renderer.visibility = std::move(created);
        }
        auto& visibility = *renderer.visibility;
        if (!visibility.upload(eye,frame.cameraWorldPosition,candidates,lights,error)) return fail();
    }

    // Replay the same ordered batches for prediction, repair, shading and
    // each light. The command limit applies per indirect call, not per mesh.
    const auto drawVisible = [&](const PreparedSubmesh& item, bool material, unsigned cascade = UINT32_MAX) {
        for (unsigned j=0; j<item.indirectCount; j+=limit) {
            const auto n = std::min(limit,item.indirectCount-j);
            const auto first = item.indirectFirst+j;
            if (cascade == UINT32_MAX) {
                if (!renderer.visibility->draw(commands,first,n,material,error)) return false;
            } else if (!renderer.visibility->draw_shadow(commands,first+cascade*candidates.size(),n,error)) return false;
        }
        return true;
    };
    if (frame.drawShadowCasters) {
        if (!begin_label("Live shadow cascades")) return fail();
        const auto& staticDirty = frame.staticDirtyCascades.empty()
            ? frame.dirtyCascades : frame.staticDirtyCascades;
        const auto& dynamicDirty = frame.dynamicDirtyCascades.empty()
            ? frame.dirtyCascades : frame.dynamicDirtyCascades;

        bool shadowListsReady = false;
        auto render_shadow_layer = [&](CascadedShadowLayer layer,
                                       const std::vector<std::uint32_t>& dirty,
                                       bool renderStaticCasters) -> bool {
            std::vector<std::uint32_t> changed;
            if (keepMaps) {
                const auto &now = layer == CascadedShadowLayer::Static ? stillKeys : movingKeys, &before = layer == CascadedShadowLayer::Static ? oldStill : oldMoving;
                for (std::uint32_t i = 0; i < now.size(); ++i) if (now[i] == 0U || before.size() != now.size() || before[i] != now[i]) changed.push_back(i);
                stats.shadowMapsKept += static_cast<std::uint32_t>(now.size() - changed.size());
                if (changed.empty()) return true;
            }
            const auto shadowFrame = make_cascaded_shadow_atlas_frame_plan(
                shadowPlan, shadowAtlas, keepMaps ? changed : dirty, layer);
            if (!shadowFrame.validate(shadowPlan, error)) return false;
            if (!lights.empty() && !shadowListsReady) {
                if (!renderer.visibility->shadows(commands,batches,static_cast<std::uint32_t>(lights.size()),error))
                    return false;
                shadowListsReady = true;
            }
            if (!device.begin_render_pass(commands, shadowFrame.renderPass, error)) return false;
            if (layer == CascadedShadowLayer::Static) ++stats.staticAtlasPasses;
            else ++stats.dynamicAtlasPasses;
            for (const auto& region : shadowFrame.regions) {
                if (!region.dirty) continue;
                if (!device.set_viewport(commands, region.viewport, error) ||
                    !device.set_scissor(commands, region.scissor, error)) return false;
                if (region.clearBeforeDraw) {
                    if (!device.clear_depth_region(commands, 1.0F, region.scissor, error))
                        return false;
                    ++stats.shadowDepthRegionsCleared;
                }
                // A shadow does not care what a solid surface is made of: neighbouring parts of one object go in one draw.
                const auto solid = [](const auto& it) { return !it.dashr && !it.masked && it.draw->asset->materials[it.submesh->materialIndex].transmission <= 0; };
                for (std::size_t at = 0; at < prepared.size(); ++at) {
                    const auto& item = prepared[at];
                    if (item.dashr || item.draw->asset->materials[item.submesh->materialIndex].transmission>0) continue;
                    // Off-camera, masked and mixed shadow layers keep their own direct submissions.
                    // Eligible groups test every instance against the light, even if the first one misses.
                    bool indirect = shadowListsReady && item.indirectFirst != UINT32_MAX &&
                                    item.draw->castsShadow && item.draw->asset->submeshes.size() == 1;
                    if (indirect) for (unsigned j=1; j<item.instances; ++j) {
                        const auto& next = *prepared[at+j].draw;
                        if (!next.castsShadow || next.staticShadowCaster != item.draw->staticShadowCaster) {
                            indirect = false;
                            break;
                        }
                    }
                    if (indirect) at += item.instances - 1;
                    if (!indirect && item.seenBy != ~std::uint64_t{0U} && (item.seenBy >> region.cascadeIndex & 1U) == 0U) continue;
                    if (!item.draw->castsShadow ||
                        item.draw->staticShadowCaster != renderStaticCasters) continue;
                    std::uint32_t indexCount = item.submesh->indexCount;
                    if (!indirect && solid(item)) for (; at + 1U < prepared.size(); ++at) {
                        const auto& next = prepared[at + 1U];
                        if (next.draw != item.draw || !solid(next) || next.submesh->firstIndex != item.submesh->firstIndex + indexCount) break;
                        indexCount += next.submesh->indexCount;
                    }
                    const auto pipeline = item.masked && renderer.shadowMaskedPipeline
                        ? renderer.shadowMaskedPipeline : renderer.shadowOpaquePipeline;
                    if (!device.bind_graphics_pipeline(commands, pipeline, error) ||
                        !device.bind_graphics_bind_group(commands, 0U, renderer.frameGroup, error) ||
                        !device.bind_graphics_bind_group(commands, 1U, item.objectGroup, error) ||
                        !device.bind_graphics_bind_group(
                            commands, 2U, cascadeGroups[region.cascadeIndex], error) ||
                        (item.masked && !device.bind_graphics_bind_group(
                            commands, 3U, item.shadowMaterialGroup, error)) ||
                        !bind_mesh(device, commands, *item.draw, error, indirect && item.clusteredIndices) ||
                        !(indirect ? drawVisible(item,false,region.cascadeIndex)
                          : device.draw_indexed(commands,indexCount,item.draw->instanceCount,
                                                item.submesh->firstIndex,0,0U,error))) return false;
                    ++stats.shadowDraws;
                    stats.shadowTriangles +=
                        static_cast<std::uint64_t>(indexCount / 3U) *
                        (indirect ? item.instances : item.draw->instanceCount);
                    if (item.masked) ++stats.alphaMaskedShadowDraws;
                    if (item.masked && item.alphaTexturePresent)
                        ++stats.texturedAlphaShadowDraws;
                    if (item.masked && item.baseColorTexturePresent)
                        ++stats.baseColorAlphaShadowDraws;
                    if (item.masked && item.opacityTexturePresent)
                        ++stats.opacityTextureShadowDraws;
                    if (renderStaticCasters) ++stats.staticShadowDraws;
                    else ++stats.dynamicShadowDraws;
                }
                std::vector<DashrShadowDraw> dashrCasters;
                for (const auto& item : prepared) {
                    if (!item.dashr || !item.draw->castsShadow ||
                        item.draw->staticShadowCaster != renderStaticCasters) continue;
                    DashrShadowDraw dashrDraw;
                    if (!make_dashr_shadow_draw(item,
                            shadowPlan.cascades[region.cascadeIndex],dashrDraw,error)) return false;
                    dashrCasters.push_back(dashrDraw);
                }
                if (!dashrCasters.empty()) {
                    DashrShadowFrameStats dashrStats;
                    if (!record_dashr_shadow_draws_in_pass(device,commands,*frame.dashrRenderer,
                            dashrCasters,dashrShadowConstantOffset,dashrShadowGroups,
                            dashrStats,error)) return false;
                    dashrShadowConstantOffset += dashrStats.draws *
                        frame.dashrRenderer->constantStride;
                    stats.dashrShadowDraws += dashrStats.draws;
                    stats.shadowDraws += dashrStats.draws;
                    stats.shadowTriangles += dashrStats.shellTriangles;
                    if (renderStaticCasters) stats.staticShadowDraws += dashrStats.draws;
                    else stats.dynamicShadowDraws += dashrStats.draws;
                }
                if (!renderStaticCasters && frame.extraGeometry != nullptr &&
                    !frame.extraGeometry->record_shadow(device, commands, renderer.frameGroup,
                        cascadeGroups[region.cascadeIndex], region.cascadeIndex, error)) return false;
                ++stats.cascadesRendered;
                if (renderStaticCasters) ++stats.staticCascadesRendered;
                else ++stats.dynamicCascadesRendered;
            }
            return device.end_render_pass(commands, error);
        };

        if (frame.refreshStaticShadowCasters) {
            if (!render_shadow_layer(CascadedShadowLayer::Static, staticDirty, true)) return fail();
        } else {
            const std::uint64_t affectedCascadeCount = staticDirty.empty()
                ? shadowPlan.cascades.size() : staticDirty.size();
            for (const auto& item : prepared)
                if (item.draw->castsShadow && item.draw->staticShadowCaster)
                    stats.staticShadowDrawsSkipped += affectedCascadeCount;
        }
        // Dynamic depth is independent from static depth. Dirty regions are cleared before redraw,
        // so moved or removed dynamic casters cannot leave stale occlusion behind.
        if (!render_shadow_layer(CascadedShadowLayer::Dynamic, dynamicDirty, false)) return fail();
    }

    if (frame.drawShadowCasters && !end_label()) return fail();
    const auto maps_drawn = [&] { if (keepMaps) { renderer.keptShadowAtlas = shadowAtlas.depthAtlas; renderer.keptStaticShadows = stillKeys; renderer.keptDynamicShadows = movingKeys; } };
    if (frame.shadowMapsOnly) {
        const auto submitted = device.submit(commands, error);
        if (!submitted) return fail();
        maps_drawn();
        renderer.retiredGroups.push_back({submitted, std::move(transientGroups)});
        if (!dashrShadowGroups.empty())
            frame.dashrRenderer->retiredBindGroups.push_back({submitted, std::move(dashrShadowGroups)});
        if (fence) *fence = submitted;
        return true;
    }
    if (batches) {
        auto& visibility = *renderer.visibility;
        for (unsigned phase=0; phase<2; ++phase) {
            if (!begin_label(phase ? "Hi-Z recover" : "Hi-Z predict") ||
                !visibility.begin(commands,phase,batches,error) ||
                !device.bind_graphics_pipeline(commands,renderer.depthPrepassPipeline,error) ||
                !device.bind_graphics_bind_group(commands,0,renderer.frameGroup,error)) return fail();
            for (const auto& item : prepared) {
                if (item.indirectFirst == UINT32_MAX) continue;
                if (!device.bind_graphics_bind_group(commands,1,item.objectGroup,error) ||
                    !bind_mesh(device,commands,*item.draw,error,item.clusteredIndices) ||
                    !drawVisible(item,false)) return fail();
            }
            if (!visibility.finish(commands,error) || !end_label()) return fail();
        }
    }
    if (!begin_label("Live environment main pass")) return fail();

    // The material pass samples both depth atlases (sun visibility). Their resting state is
    // DepthWrite (caster passes); sampling needs ShaderRead (SHADER_READ_ONLY_OPTIMAL), which is
    // the layout the bind group's descriptors declare.
    const auto atlas_state = [&](rhi::ResourceState from, rhi::ResourceState to) {
        for (const rhi::TextureHandle atlas : {shadowAtlas.depthAtlas, shadowAtlas.dynamicDepthAtlas})
            if (atlas && !device.transition_texture(commands, atlas, from, to, error)) return false;
        return true;
    };
    if (!atlas_state(rhi::ResourceState::DepthWrite, rhi::ResourceState::ShaderRead)) return fail();
    // Changes are infrequent; synchronize before rewriting storage that a
    // prior submitted draw may still be sampling. Never block on unchanged
    // frames. A production multi-frame staging ring can replace this later.
    const bool newProbeData=frame.localProbeRevision!=renderer.localProbeRevision ||
                            frame.localProbeWords.empty()!=!renderer.localProbeEnabled;
    if(newProbeData) {
        if(frame.localProbeWords.size()*sizeof(ProbeFloat4)>kLocalProbeGpuCapacity) {
            set_error(error,"local light probe GPU capacity exceeded (1024 cells max)");
            return fail();
        }
        device.before_reuse();
        const std::array<ProbeFloat4,kLocalProbeHeaderWords> none{};
        const auto bytes=frame.localProbeWords.empty()
          ? std::as_bytes(std::span(none))
          : std::as_bytes(frame.localProbeWords);
        if(!device.write_buffer(renderer.localProbeData,0U,bytes,error))return fail();
        renderer.localProbeRevision=frame.localProbeRevision;
        renderer.localProbeEnabled=!frame.localProbeWords.empty();
    }
    rhi::BindGroupHandle mainFrameGroup = renderer.frameGroup;
    if (frame.ambientOcclusion || frame.indirectLight ||
        frame.localReflectionCubes[0] || frame.localReflectionCubes[1] || frame.surfaceData || frame.crystalSquares || frame.wetMap) {
        const LiveEnvironmentRendererResources::MainFrameGroupKey key{
            frame.ambientOcclusion ? frame.ambientOcclusion : renderer.aoFallbackView,
            frame.indirectLight ? frame.indirectLight : renderer.giFallbackView,
            frame.localReflectionCubes[0] ? frame.localReflectionCubes[0] : lighting.specularPrefilterView,
            frame.localReflectionCubes[1] ? frame.localReflectionCubes[1] : lighting.specularPrefilterView,
            frame.surfaceData ? frame.surfaceData : renderer.surfaceFallback,
            frame.surfaceData ? frame.surfaceDataBytes : kSurfaceFallbackBytes,
            frame.surfaceData ? frame.surfaceBulk : renderer.surfaceFallback,
            frame.surfaceData ? frame.surfaceBulkBytes : kSurfaceFallbackBytes,
            frame.crystalSquares ? frame.crystalSquares : renderer.surfaceFallback,
            frame.crystalSquares ? frame.crystalSquareBytes : kSurfaceFallbackBytes,
            frame.crystalSquares ? frame.crystalLight : renderer.surfaceFallback,
            frame.crystalSquares ? frame.crystalLightBytes : kSurfaceFallbackBytes,
            frame.wetMap ? frame.wetMap : renderer.giFallbackView,
            lighting.specularPrefilterView,
            lighting.sampler};
        if (renderer.cachedMainFrameGroup && renderer.cachedMainFrameKey == key) {
            mainFrameGroup = renderer.cachedMainFrameGroup;
        } else {
            rhi::BindGroupDesc aoGroup;
            aoGroup.layout = renderer.frameLayout;
            aoGroup.debugName = "Live environment frame group (ambient occlusion)";
            aoGroup.entries = {{0U, renderer.frameConstants, {}, 0U, renderer.frameConstantCapacity, {}},
                               {1U, {}, key.ao, 0U, 0U, renderer.aoSampler},
                               {2U, {}, key.gi, 0U, 0U, renderer.aoSampler},
                               {3U, renderer.localProbeData, {}, 0U, kLocalProbeGpuCapacity, {}},
                               {4U, {}, key.refl0, 0U, 0U, key.envSampler},
                               {5U, {}, key.refl1, 0U, 0U, key.envSampler},
                               {6U, key.surfaceData, {}, 0U, key.surfaceDataBytes, {}},
                               {7U, key.surfaceBulk, {}, 0U, key.surfaceBulkBytes, {}},
                               {8U, key.crystalSquares, {}, 0U, key.crystalSquareBytes, {}},
                               {9U, key.crystalLight, {}, 0U, key.crystalLightBytes, {}},
                               {10U, {}, key.wetMap, 0U, 0U, renderer.aoSampler}};
            rhi::BindGroupHandle created = device.create_bind_group(aoGroup, error);
            if (!created) return fail();
            if (renderer.cachedMainFrameGroup) transientGroups.push_back(renderer.cachedMainFrameGroup);
            renderer.cachedMainFrameGroup = created;
            renderer.cachedMainFrameKey = key;
            mainFrameGroup = created;
        }
    }
    if (frame.extraGeometry != nullptr && !frame.depthReady) {
        rhi::RenderPassDesc depthPass;
        depthPass.debugName = "Live extra geometry depth";
        depthPass.depth = rhi::RenderPassDepthAttachment{frame.depthTarget, true, 1.0F};
        if (!device.begin_render_pass(commands, depthPass, error) ||
            !device.set_viewport(commands, {0.0F, 0.0F, static_cast<float>(frame.width),
                                            static_cast<float>(frame.height), 0.0F, 1.0F}, error) ||
            !device.set_scissor(commands, {0, 0, frame.width, frame.height}, error) ||
            !frame.extraGeometry->record_depth(device, commands, renderer.frameGroup, error) ||
            !device.end_render_pass(commands, error)) return fail();
    }
    rhi::RenderPassDesc pass;
    pass.debugName = "Live environment main pass";
    pass.colors.push_back({frame.colorTarget, true, 0.0F, 0.0F, 0.0F, 1.0F});
    pass.depth = rhi::RenderPassDepthAttachment{frame.depthTarget, frame.extraGeometry == nullptr, 1.0F};
    if (!device.begin_render_pass(commands, pass, error) ||
        !device.set_viewport(commands, {0.0F, 0.0F, static_cast<float>(frame.width),
                                        static_cast<float>(frame.height), 0.0F, 1.0F}, error) ||
        !device.set_scissor(commands, {0, 0, frame.width, frame.height}, error)) return fail();
    if (frame.drawSkybox) {
        if (!device.bind_graphics_pipeline(commands, renderer.skyboxPipeline, error) ||
            !device.bind_graphics_bind_group(commands, 0U, mainFrameGroup, error) ||
            !device.bind_graphics_bind_group(commands, 1U, lighting.bindGroup, error) ||
            !device.bind_vertex_buffer(commands, 0U, renderer.skyboxVertices, 0U, 4U, error) ||
            !device.bind_index_buffer(commands, renderer.skyboxIndices, 0U,
                                      rhi::IndexFormat::Uint32, error) ||
            !device.draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error)) return fail();
        ++stats.skyboxDraws;
    }
    if (frame.drawMaterials && !prepared.empty()) {
        if (!device.bind_graphics_pipeline(commands, renderer.materialPipeline, error) ||
            !device.bind_graphics_bind_group(commands, 0U, mainFrameGroup, error) ||
            !device.bind_graphics_bind_group(commands, 2U, lighting.bindGroup, error)) return fail();
        auto activePipeline=renderer.materialPipeline;
        const bool cameraInMedium=hasGlass&&renderer.opticalScene&&renderer.opticalScene->data().settings.mediumCount>0;
        for (const auto& item : prepared) {
            if (!item.instances || item.dashr || item.draw->shadowOnly || (item.seenBy & kSeenByCamera) == 0U) continue;
            // A camera inside a dielectric must attenuate every primary hit, including opaque
            // receivers, so all draws then use the optical transport pipeline.
            const bool glass=!frame.glassReplacedLater&&(item.draw->asset->materials[item.submesh->materialIndex].transmission>0||cameraInMedium);
            const auto pipeline=glass?renderer.clearGlassPipeline:renderer.materialPipeline;
            if(pipeline!=activePipeline){
                if(!device.bind_graphics_pipeline(commands,pipeline,error)||
                   !device.bind_graphics_bind_group(commands,0U,mainFrameGroup,error)||
                   !device.bind_graphics_bind_group(commands,2U,lighting.bindGroup,error))return fail();
                activePipeline=pipeline;
            }
            if(glass){if(!device.bind_graphics_bind_group(commands,4U,renderer.opticalScene->group(),error))return fail();++stats.clearGlassDraws;}
            if (!device.bind_graphics_bind_group(commands, 1U, item.objectGroup, error) ||
                !device.bind_graphics_bind_group(commands, 3U, item.mainMaterialGroup, error) ||
                !bind_mesh(device, commands, *item.draw, error, item.clusteredIndices) ||
                !(item.indirectFirst != UINT32_MAX
                    ? drawVisible(item,true)
                    : device.draw_indexed(commands,item.submesh->indexCount,item.instances,
                                          item.submesh->firstIndex,0,0U,error))) return fail();
            ++stats.materialDraws;
            ++stats.mainMaterialDescriptorsBound;
            ++stats.gpuMaterialRecordsBound;
            ++stats.gpuMappingRecordsBound;
            stats.materialTriangles += static_cast<std::uint64_t>(item.submesh->indexCount / 3U) *
                                       item.instances;
        }
    }
    if (frame.extraGeometry != nullptr &&
        !frame.extraGeometry->record_main(device, commands, mainFrameGroup, lighting.bindGroup, error)) return fail();
    if (!device.end_render_pass(commands, error)) return fail();
    if (!atlas_state(rhi::ResourceState::ShaderRead, rhi::ResourceState::DepthWrite)) return fail();
    if (!end_label()) return fail();
    if (wantTimestamps && !device.write_timestamp(commands, renderer.timestampPool, 1U, error)) return fail();
    const auto submitted = device.submit(commands, error);
    if (!submitted) return fail();
    maps_drawn();
    if (batches) {
        const auto counts = renderer.visibility->submitted(eye,candidates,batches,frame.sampleRejection,stats);
        stats.hizCandidates = counts.candidates;
        stats.hizRejected = counts.rejected;
        stats.hizRecovered = counts.recovered;
    }
    if (wantTimestamps && !frame.deferMainTiming) {
        std::array<std::uint64_t, 2> ticks{};
        if (!device.wait(submitted, error) ||
            !device.resolve_timestamps(renderer.timestampPool, 0U, ticks, error)) return fail();
        stats.gpuTimestampsValid = true;
        stats.gpuMainPassMilliseconds = timestamp_delta_ms(ticks[0], ticks[1]);
    }
    renderer.retiredGroups.push_back({submitted,std::move(transientGroups)});
    if (!dashrShadowGroups.empty()) {
        frame.dashrRenderer->retiredBindGroups.push_back(
            {submitted,std::move(dashrShadowGroups)});
    }

    std::vector<DashrShellDraw> dashrDraws;
    for (const auto& item : prepared) {
        if (!item.dashr || !frame.drawMaterials) continue;
        Matrix4 viewProjection{};
        std::memcpy(viewProjection.values.data(), frame.frameConstants.data(),
                    sizeof(viewProjection.values));
        Matrix4 objectToWorld{};
        objectToWorld.values = item.draw->objectToWorld;
        const auto objectToClip = multiply(viewProjection, objectToWorld);
        const auto& transform = item.draw->asset->materialBindings[
            item.submesh->materialIndex].mapping.baseTransform;
        DashrShellDraw draw;
        draw.shell = &item.draw->dashr->shell();
        draw.atlas = &item.draw->dashr->atlas();
        draw.shellSubmeshIndex = item.submeshIndex;
        draw.objectToClip = objectToClip.values;
        draw.objectToWorld = item.draw->objectToWorld;
        draw.cameraObjectPosition = item.draw->dashrCameraObjectPosition;
        draw.cameraWorldPosition = frame.cameraWorldPosition;
        std::memcpy(draw.environmentParameters.data(), frame.frameConstants.data() + 64U,
                    sizeof(draw.environmentParameters));
        draw.heightUvScale = transform.scale;
        draw.heightUvOffset = transform.offset;
        draw.heightUvRotationRadians = transform.rotationRadians;
        draw.settings = item.draw->dashr->settings();
        draw.usePbr = true;
        draw.material = item.mainDescriptor;
        draw.lighting = &lighting;
        draw.shadows = &shadowAtlas;
        dashrDraws.push_back(draw);
    }
    if (!dashrDraws.empty()) {
        DashrShellFrameDesc dashrFrame{frame.colorTarget, frame.depthTarget,
                                      frame.width, frame.height, dashrDraws};
        DashrShellFrameStats dashrStats;
        rhi::FenceHandle dashrFence;
        if (!record_dashr_shell_frame(device, *frame.dashrRenderer, dashrFrame,
                                      dashrStats, &dashrFence, error)) return false;
        stats.dashrDraws = dashrStats.draws;
        stats.dashrTriangles = dashrStats.shellTriangles;
        if (fence) *fence = dashrFence;
    } else if (fence) {
        *fence = submitted;
    }
    return true;
}

} // namespace dve::render
