#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
#include <memory>

#include "dve/polygon_asset.hpp"
#include "dve/render/cascaded_shadow_atlas.hpp"
#include "dve/render/dashr_live_surface.hpp"
#include "dve/render/environment_lighting_gpu.hpp"
#include "dve/render/local_light_probes_gpu.hpp"
#include "dve/render/mesh_rhi_mirror.hpp"
#include "dve/render/main_material_table.hpp"
#include "dve/render/live_optical_scene.hpp"
#include "dve/render/material_resource_residency.hpp"
#include "dve/render/shadow_material_table.hpp"
#include "dve/rhi/device.hpp"

namespace dve::render {

struct LiveEnvironmentShaderBytecode {
    std::vector<std::byte> skyboxVertex;
    std::vector<std::byte> skyboxFragment;
    std::vector<std::byte> materialVertex;
    std::vector<std::byte> materialFragment;
    std::vector<std::byte> shadowVertex;
    // Optional for opaque depth-only casters, required by the alpha-masked caster pipeline.
    std::vector<std::byte> shadowFragment;
    // Optional clear-solid scene transport, required for draws with transmission > 0.
    std::vector<std::byte> clearGlassFragment;
    [[nodiscard]] bool valid() const noexcept;
};

struct alignas(16) GpuLiveObjectConstants {
    // Live shading coordinates are metres. Surface recipes require a rigid pose; bake
    // authored scale into vertex positions so physical detail remains consistent.
    std::array<float, 16> objectToWorld{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    std::uint32_t objectIdLow{};
    std::uint32_t objectIdHigh{};
    std::uint32_t materialIndex{};
    std::uint32_t flags{};
    float alphaCutoff{0.5F};
    float baseAlpha{1.0F};
    float heatCelsius{};         // warmer than the air by, for heat pictures
    float surfaceRecord{};       // LivePolygonDraw::firstSurfaceRecord + submesh; 0 = none
    float uvShift[4]{};          // how far a flowing material's pictures have slid (xy)
};
static_assert(sizeof(GpuLiveObjectConstants) == 112U);

struct alignas(16) GpuLiveCascadeConstants {
    std::array<float, 4> centerRadius{};
    std::array<float, 4> lightRight{};
    std::array<float, 4> lightUp{};
    std::array<float, 4> lightForward{};
    std::array<float, 4> depthAndAtlas{};
    std::array<float, 4> atlasScaleOffset{};
};
static_assert(sizeof(GpuLiveCascadeConstants) == 96U);

// Frame-constant layout of live_ibl_material_ps.hlsl, cbuffer LiveEnvironmentFrameConstants.
// Bytes [0,96) are the original view-projection / environment / camera block; the sun and
// cascade block follows. Renderers that only write the first 96 bytes get IBL-only shading:
// record_live_environment_frame zero-fills every byte the caller does not supply.
struct alignas(16) GpuLiveSunConstants {
    std::array<float, 4> sunDirectionIntensity{};     // xyz towards the sun, w radiance scale
    std::array<float, 4> sunColorShadowStrength{};    // rgb colour, w shadow strength 0..1
    std::array<float, 4> cameraForwardCascadeCount{}; // xyz camera forward, w cascade count
    std::array<float, 4> cascadeSplitFar{};           // metres of view depth
    std::array<float, 4> shadowAtlasTexelBias{};      // xy texel size, z receiver bias, w normal bias
    std::array<std::array<float, 4>, 4> cascadeCenterRadius{};
    std::array<std::array<float, 4>, 4> cascadeRight{};
    std::array<std::array<float, 4>, 4> cascadeUp{};
    std::array<std::array<float, 4>, 4> cascadeForward{};
    std::array<std::array<float, 4>, 4> cascadeDepth{};
    std::array<std::array<float, 4>, 4> cascadeAtlasScaleOffset{};
    std::array<float, 4> cloudShade{}, cloudField{};  // shadows of the clouds (dve/weather_light.hpp); zero: none
};
static_assert(sizeof(GpuLiveSunConstants) == 496U);
inline constexpr std::size_t kLiveSunConstantsOffset = 96U;
// Up to four unshadowed point lights after the sun block. All zero = none.
struct alignas(16) GpuLivePointLights {
    std::array<float, 4> count{};                              // x
    std::array<std::array<float, 4>, 4> positionRadius{};      // xyz metres, w source radius
    std::array<std::array<float, 4>, 4> intensity{};           // rgb radiant intensity
};
static_assert(sizeof(GpuLivePointLights) == 144U);
inline constexpr std::size_t kLivePointLightsOffset = kLiveSunConstantsOffset + sizeof(GpuLiveSunConstants);
// What else shines, and what the eye takes in. All zero = no black light, and an ordinary eye.
struct alignas(16) GpuLiveOtherLight {
    std::array<float, 12> black{};   // shaders/common/black_light.hlsli: place, way, more
    std::array<float, 4> band{};     // x 0 visible, 1 infrared, 2 heat; the rest: shaders/common/other_light.hlsli
    std::array<float, 4> bandMore{};
    std::array<float, 64> lamps{};       // four lamps: place and strength, way and cone, colour and reach, shadow maps (shaders/common/lamp_maps.hlsli)
    std::array<float, 4> blackShadow{};  // shadow maps of the black light
    std::array<float, 4> shadowGrid{};   // maps across and down the atlas, nearest metres of a lamp's maps
    std::array<float, 4> wet{}, rainPlace{}, rainFall{}, wetPlace{};  // rain on the ground: shaders/common/wet_ground.hlsli, rain_shelter.hlsli
};
static_assert(sizeof(GpuLiveOtherLight) == 432U);
inline constexpr std::size_t kLiveOtherLightOffset = kLivePointLightsOffset + sizeof(GpuLivePointLights);
inline constexpr std::size_t kLiveFrameConstantBytes = kLiveOtherLightOffset + sizeof(GpuLiveOtherLight);

struct CascadedShadowPlan;
// Fills the sun block from a shadow plan (cascade geometry, splits, atlas tiles). `radianceScale`
// is what multiplies sunColor in the BRDF (the CPU reference uses sunIntensity * pi);
// `cameraForward` must be the unit view direction used to build the plan's splits.
[[nodiscard]] GpuLiveSunConstants make_live_sun_constants(
    const CascadedShadowPlan* plan, Float3 sunDirection, Float3 sunColor, float radianceScale,
    float shadowStrength, Float3 cameraForward) noexcept;

inline constexpr std::uint32_t kLiveObjectFlagAlphaMasked = 1U << 0U;
inline constexpr std::uint32_t kLiveObjectFlagAlphaTexturePresent = 1U << 1U;
inline constexpr std::uint32_t kLiveObjectFlagDoubleSided = 1U << 2U;
inline constexpr std::uint32_t kLiveObjectFlagBaseColorTexturePresent = 1U << 3U;
inline constexpr std::uint32_t kLiveObjectFlagOpacityTexturePresent = 1U << 4U;
// Legacy base-mask UV1 hint. The live caster now selects each map through its mapping buffer.
inline constexpr std::uint32_t kLiveObjectFlagMaskUsesUv1 = 1U << 5U;

class LiveVisibility;
struct LiveEnvironmentRendererResources {
    std::shared_ptr<LiveVisibility> visibility;
    struct RetiredGroups {
        rhi::FenceHandle fence{};
        std::vector<rhi::BindGroupHandle> groups;
    };
    rhi::BufferHandle frameConstants;
    // Bind group 0, slot 3. A fixed-size storage buffer is zero-initialized
    // and remains resident across frames; only changed probe revisions upload.
    rhi::BufferHandle localProbeData;
    std::uint64_t localProbeRevision{~std::uint64_t{0}};
    bool localProbeEnabled{};
    rhi::BufferHandle objectConstants;
    rhi::BufferHandle cascadeConstants;
    rhi::BindGroupLayoutHandle frameLayout;
    rhi::BindGroupLayoutHandle objectLayout;
    rhi::BindGroupLayoutHandle cascadeLayout;
    rhi::BindGroupHandle frameGroup;
    // Frame-set binding 1: screen-space ambient occlusion (RGBA8, .r). Until a frame supplies
    // one, this 1x1 white texture makes the shader's AO factor exactly 1.
    rhi::TextureHandle aoFallback;
    rhi::TextureViewHandle aoFallbackView;
    rhi::SamplerHandle aoSampler;
    // Frame-set binding 2: traced indirect diffuse light (.rgb radiance, .a 1 = use it in place
    // of the image-based diffuse term). The 1x1 transparent fallback leaves the IBL untouched.
    rhi::TextureHandle giFallback;
    rhi::TextureViewHandle giFallbackView;
    // Frame-set bindings 6 and 7 until a frame supplies its own: zeros, which every surface reads as "nothing extra".
    rhi::BufferHandle surfaceFallback;
    rhi::GraphicsPipelineHandle depthPrepassPipeline;
    rhi::GraphicsPipelineHandle skyboxPipeline;
    rhi::GraphicsPipelineHandle materialPipeline;
    rhi::GraphicsPipelineHandle clearGlassPipeline;
    std::unique_ptr<LiveOpticalSceneGpu> opticalScene;
    rhi::GraphicsPipelineHandle shadowOpaquePipeline;
    rhi::GraphicsPipelineHandle shadowMaskedPipeline;
    // PSO-2C: actual variant count prepared before this bundle became visible.
    // This is pipeline creation during initialization, not an asynchronous host prewarm.
    std::uint32_t preparedPipelineVariants{};
    rhi::BufferHandle skyboxVertices;
    rhi::BufferHandle skyboxIndices;
    std::size_t frameConstantCapacity{};
    std::size_t objectConstantCapacity{};
    std::size_t cascadeConstantCapacity{};
    std::size_t objectConstantStride{};
    std::size_t cascadeConstantStride{};
    std::unique_ptr<MaterialResourceResidency> materialResidency;
    std::unique_ptr<ShadowMaterialDescriptorTable> shadowMaterials;
    std::unique_ptr<MainMaterialDescriptorTable> mainMaterials;
    std::vector<rhi::BindGroupHandle> objectSlotGroups;
    std::vector<rhi::BindGroupHandle> cascadeSlotGroups;
    struct MainFrameGroupKey {
        rhi::TextureViewHandle ao{};
        rhi::TextureViewHandle gi{};
        rhi::TextureViewHandle refl0{};
        rhi::TextureViewHandle refl1{};
        rhi::BufferHandle surfaceData{};
        std::size_t surfaceDataBytes{};
        rhi::BufferHandle surfaceBulk{};
        std::size_t surfaceBulkBytes{};
        rhi::BufferHandle crystalSquares{};
        std::size_t crystalSquareBytes{};
        rhi::BufferHandle crystalLight{};
        std::size_t crystalLightBytes{};
        rhi::TextureViewHandle wetMap{};
        rhi::TextureViewHandle envSpecular{};
        rhi::SamplerHandle envSampler{};
        friend bool operator==(const MainFrameGroupKey&, const MainFrameGroupKey&) = default;
    };
    MainFrameGroupKey cachedMainFrameKey{};
    rhi::BindGroupHandle cachedMainFrameGroup{};
    std::vector<RetiredGroups> retiredGroups;
    // What each shadow map was last drawn from, for keepStillShadows; 0 = draw it anew
    rhi::TextureHandle keptShadowAtlas{};
    std::vector<std::uint64_t> keptStaticShadows, keptDynamicShadows;
    // When set, frame recording wraps the shadow and main sections in
    // named RHI debug labels (the diagnostics.gpu_markers setting resolves
    // to this at creation time). Labels are balanced on every exit path.
    bool emitDebugLabels{};
    rhi::TimestampQueryPoolHandle timestampPool{};
    [[nodiscard]] bool valid() const noexcept;
};

struct LiveMeshlet {
    Float3 low, high;
    std::uint32_t firstIndex{}, indexCount{};
    std::array<float,4> sphere{}, cone{0,0,0,-1};
};

struct LivePolygonDraw {
    const MeshRhiMirror* mirror{};
    const CookedPolygonAsset* asset{};
    std::uint32_t instanceCount{1U};
    // Live shading coordinates are metres. Surface recipes require a rigid pose; bake
    // authored scale into vertex positions so physical detail remains consistent.
    std::array<float, 16> objectToWorld{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    bool castsShadow{true};
    bool staticShadowCaster{false};
    float heatCelsius{};   // warmer than the air by, for heat pictures
    // Left out of the depth prepass and the picture: something else draws it (clear crystals in dve_player).
    bool shadowOnly{false};
    // Which record in LiveEnvironmentFrameDesc::surfaceData belongs to submesh 0 (the next submesh has the next one).
    // 0 = none: the surface has nothing beyond the shared material tables.
    std::uint32_t firstSurfaceRecord{};
    // Runtime opt-in by submesh index. One atlas belongs to one pose/instance.
    DashrLiveSurfaceInstance* dashr{};
    std::span<const std::uint32_t> dashrSubmeshIndices{};
    DashrPoseInput dashrPose{};
    Float3 dashrCameraObjectPosition{};
    // Deformed vertices can share descriptors with their immutable rest asset.
    const CookedPolygonAsset* materialAsset{};
    // One list per material subset. Empty for changing poses.
    std::span<const std::vector<LiveMeshlet>> meshlets{};
    bool reorderedMeshlets{};
    Float3 tint{1, 1, 1};
};

// Geometry that another pass draws inside this frame (plants). Every function is called between
// begin_render_pass and end_render_pass, with viewport and scissor set.
class LiveExtraGeometry {
public:
    virtual ~LiveExtraGeometry() = default;
    // Depth only, as the camera sees it.
    [[nodiscard]] virtual bool record_depth(rhi::IDevice& device, rhi::CommandListHandle commands,
                                            rhi::BindGroupHandle frameGroup, std::string* error) = 0;
    [[nodiscard]] virtual bool record_shadow(rhi::IDevice& device, rhi::CommandListHandle commands,
                                             rhi::BindGroupHandle frameGroup, rhi::BindGroupHandle cascadeGroup,
                                             std::uint32_t cascade, std::string* error) = 0;
    // Colour; its own depth is already in the depth target.
    [[nodiscard]] virtual bool record_main(rhi::IDevice& device, rhi::CommandListHandle commands,
                                           rhi::BindGroupHandle frameGroup, rhi::BindGroupHandle lightingGroup,
                                           std::string* error) = 0;
};

struct LiveEnvironmentFrameDesc {
    rhi::TextureHandle colorTarget;
    rhi::TextureHandle depthTarget;
    std::uint32_t width{};
    std::uint32_t height{};
    // View-projection at byte 0; environment rotation/intensity/exposure/max-mip at 64.
    // The renderer writes cameraWorldPosition as a float4 at byte 80 (96-byte capacity).
    std::span<const std::byte> frameConstants;
    std::span<const LivePolygonDraw> polygonDraws;
    // Required when any submesh selects DASHR. The current scene integration
    // draws DASHR in a load-preserving camera pass after ordinary geometry.
    DashrShellRendererResources* dashrRenderer{};
    Float3 cameraWorldPosition{};
    double flowSeconds{}; // the clock of flowing materials (PolygonMaterialBinding::flow)
    // Legacy shared dirty set. Used for a layer when its layer-specific set is empty.
    std::vector<std::uint32_t> dirtyCascades;
    std::vector<std::uint32_t> staticDirtyCascades;
    std::vector<std::uint32_t> dynamicDirtyCascades;
    // Static depth is retained in its own atlas when false. Dynamic depth is always cleared
    // in its selected regions before dynamic casters are redrawn.
    bool refreshStaticShadowCasters{true};
    bool drawSkybox{true};
    bool drawMaterials{true};
    bool drawShadowCasters{true};
    // Opaque geometry only, depth attachment only (colorTarget may be empty): the depth that
    // screen-space passes (AO) read before the real frame. No skybox, shadows or lighting.
    bool depthPrepassOnly{false};
    // Nothing but the shadow maps of the plan (colorTarget may be empty).
    bool shadowMapsOnly{false};
    // Screen-sized RGBA8 view whose .r scales the image-based ambient light; empty = no AO.
    rhi::TextureViewHandle ambientOcclusion{};
    rhi::TextureViewHandle wetMap{};   // how wet each place is, or none: as wet as GpuLiveOtherLight::wet says
    // Screen-sized view of traced indirect diffuse light (see LiveEnvironmentRendererResources::
    // giFallback); empty = image-based ambient only.
    rhi::TextureViewHandle indirectLight{};
    // Optional LP-2B scene-owned probe payload and pre-uploaded local
    // specular cubemap views. Capture owners keep both views alive through
    // GPU submission and increment localProbeRevision whenever contents
    // change. Empty payload disables local probes with sky IBL fallback.
    std::span<const ProbeFloat4> localProbeWords{};
    std::uint64_t localProbeRevision{};
    std::array<rhi::TextureViewHandle,2> localReflectionCubes{};
    // Records of what the shared material tables lack (sheen, thin films, relief, decals, damage marks), as
    // shaders/common/surface_tables.hlsli reads them: a per-frame table and the pictures and voxel grids it points
    // into. Both or neither.
    rhi::BufferHandle surfaceData{};
    rhi::BufferHandle surfaceBulk{};
    std::size_t surfaceDataBytes{};
    std::size_t surfaceBulkBytes{};
    // Light that came through clear crystals, as shaders/common/crystal_light.hlsli reads it. Both or neither.
    rhi::BufferHandle crystalSquares{};
    rhi::BufferHandle crystalLight{};
    std::size_t crystalSquareBytes{};
    std::size_t crystalLightBytes{};
    // True when another pass replaces what lies behind glass afterwards: clear materials are then drawn like others.
    bool glassReplacedLater{false};
    bool measureGpuTimestamps{false};
    // The caller will resolve timestampPool after a later submission on the same queue.
    bool deferMainTiming{};
    bool sampleRejection{}; // sample once per indirect mode during calibration warm-up
    // Optional; null draws exactly what was drawn without it.
    LiveExtraGeometry* extraGeometry{};
    // The depth target already holds this frame's opaque depth, extra geometry included.
    bool depthReady{false};
    // Leaves out what lies wholly outside the picture, and outside a shadow map the draws that cannot reach it. The
    // picture is the same. frameConstants must begin with the view-projection matrix. Copies in one draw are never left out.
    bool skipHidden{false};
    // Leaves a shadow map as it is while its light, its place and everything that casts a shadow into it stay the same.
    // Maps with holes in their casters, with extraGeometry or DASHR are drawn anew, and so is everything when dirty sets are given.
    bool keepStillShadows{false};
    // Optional player-only kernels. Other consumers keep direct draws.
    std::span<const std::byte> hizBuildShader{}, cullShader{};
    rhi::SamplerHandle hizSampler{};
};

struct LiveEnvironmentFrameStats {
    std::uint32_t cameraTests{}, cameraRejects{}, indirectTests{}, indirectRejects{};
    std::uint64_t skyboxDraws{};
    std::uint64_t materialDraws{};
    std::uint64_t clearGlassDraws{};
    std::uint64_t opticalSceneBuilds{};
    std::uint64_t opticalSceneTriangles{};
    std::uint64_t dashrDraws{};
    std::uint64_t dashrTriangles{};
    std::uint64_t shadowDraws{};
    std::uint64_t dashrShadowDraws{};
    std::uint64_t materialTriangles{};
    std::uint64_t shadowTriangles{};
    std::uint64_t alphaMaskedShadowDraws{};
    std::uint64_t alphaTextureFallbackDraws{};
    std::uint64_t texturedAlphaShadowDraws{};
    std::uint64_t baseColorAlphaShadowDraws{};
    std::uint64_t opacityTextureShadowDraws{};
    std::uint64_t persistentMaterialDescriptorHits{};
    std::uint64_t persistentMainMaterialDescriptorHits{};
    std::uint64_t mainMaterialDescriptorsBound{};
    std::uint64_t gpuMaterialRecordsBound{};
    std::uint64_t gpuMappingRecordsBound{};
    std::uint64_t staticShadowDraws{};
    std::uint64_t dynamicShadowDraws{};
    std::uint64_t staticShadowDrawsSkipped{};
    std::uint64_t hiddenSubmeshes{};    // skipHidden: seen by neither the camera nor a shadow map
    std::uint64_t hizCandidates{}, hizRejected{}, hizRecovered{};   // GPU culling, stats env only
    std::uint32_t shadowMapsKept{};
    std::uint64_t shadowDepthRegionsCleared{};
    std::uint64_t staticAtlasPasses{};
    std::uint64_t dynamicAtlasPasses{};
    std::uint32_t staticCascadesRendered{};
    std::uint32_t dynamicCascadesRendered{};
    std::uint64_t objectConstantRanges{};
    std::uint64_t cascadeConstantRanges{};
    std::uint32_t cascadesRendered{};
    std::uint64_t debugLabelsEmitted{};
    bool gpuTimestampsValid{};
    double gpuDepthPrepassMilliseconds{};
    double gpuMainPassMilliseconds{};
};

[[nodiscard]] bool create_live_environment_renderer(
    rhi::IDevice& device,
    const EnvironmentLightingGpuResources& lighting,
    const CascadedShadowAtlasResources& shadowAtlas,
    const LiveEnvironmentShaderBytecode& bytecode,
    std::size_t maximumFrameConstantBytes,
    rhi::TextureFormat colorFormat,
    LiveEnvironmentRendererResources& resources,
    std::string* error = nullptr,
    MaterialSamplerPolicy samplerPolicy = {},
    bool emitDebugLabels = false);

[[nodiscard]] bool destroy_live_environment_renderer(
    rhi::IDevice& device,
    LiveEnvironmentRendererResources& resources,
    std::string* error = nullptr);

[[nodiscard]] bool record_live_environment_frame(
    rhi::IDevice& device,
    const EnvironmentLightingGpuResources& lighting,
    const CascadedShadowPlan& shadowPlan,
    const CascadedShadowAtlasResources& shadowAtlas,
    LiveEnvironmentRendererResources& renderer,
    const LiveEnvironmentFrameDesc& frame,
    LiveEnvironmentFrameStats& stats,
    rhi::FenceHandle* fence = nullptr,
    std::string* error = nullptr);

} // namespace dve::render
