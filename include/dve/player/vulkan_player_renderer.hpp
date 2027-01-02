#pragma once
// GPU backend of dve_player (IPlayerRenderer on the Vulkan RHI).
//
// Frame: cascaded sun shadow maps -> HDR main pass (environment skybox, voxel objects meshed
// into per-brick greedy quads, polygon assets; live PBR shading with image-based sky light and
// shadowed direct sun) -> present pass (exposure, the environment's tonemap operator, sRGB) into
// the swapchain image, or into an offscreen image that readback() returns.
//
// Voxel meshes and polygon uploads are cached per object and rebuilt only when the object's
// VoxelObject::revision() (destruction, edits) or cell size changes. The sky light is baked from
// RenderEnvironment::skyColor/groundColor and rebaked when they change.
//
// Ambient occlusion is screen-space (shaders/player_ssao_ps.hlsl): the CPU renderer's ray
// definition marched through the depth buffer, so it only sees what is on screen.
//
// Fog (fog_pass.hpp): distance fog, sun-lit volumetric fog and local fog volumes, matched to the CPU renderer.
//
// Surfaces (shaders/common/surface_layers.hlsli): sheen, iridescence, clear coat, two-sided leaves, traced
// displacement, anti-tiling, decals and damage marks, with the CPU renderer's formulas.
//
// Light that needs rays (effects_pass.hpp): scene lights with flicker, soft and contact sun shadows, light under
// skin and wax, path-traced bounces, glass and mirrors, caustics. A scene that has none of these skips the pass.
//
// Water and bloom (finish_pass.hpp): the ocean's surface, the light under it, underwater lamps, spray, bloom.
//
// What the CPU renderer does that this one does not yet: racing effects, the prototype HUD, polygon levels of
// detail. Those are skipped, not approximated. PlayerRenderStats::skippedObjects counts objects this backend cannot
// draw. In a path's later bounces materials keep their colour, roughness and glow maps, but not procedural patterns,
// normal maps, layers, decals or marks; plants (dve/vegetation.hpp) receive lamps but are not hit by rays.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "dve/platform/application_host.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/player/stream_placements.hpp"
#include "dve/rhi/device.hpp"

namespace dve::render { class ImageDenoiser; }

namespace dve::player {

// What ambient-occlusion rays can hit.
enum class PlayerAmbientOcclusionMode : std::uint8_t {
    ScreenSpace,   // marches the camera depth buffer: on-screen geometry only, cheap
    VoxelTraced,   // walks the whole scene's voxel grid: off-screen occluders count, voxel objects only
};

// How indirect (bounced) diffuse light is computed. Ambient is the sky/ground hemisphere term the
// CPU player's default quality uses; the traced modes follow the CPU reference's
// GlobalIlluminationMode of the same name and need the scene voxel grid (voxel objects only).
// An environment with global illumination Off, or a Physical sky, always uses Ambient.
enum class PlayerGlobalIlluminationMode : std::uint8_t {
    Ambient,
    VoxelOneBounce,
    RadianceCascades,
    ReSTIRPathTrace,
};

struct VulkanPlayerRendererOptions {
    // Window surface to present to. NativeSurfaceKind::Unavailable renders offscreen only (tests,
    // headless --hash runs); readback() is current unless explicitly disabled.
    platform::NativeSurfaceHandle surface{};
    std::uint32_t drawableWidth{1280};
    std::uint32_t drawableHeight{720};
    rhi::PresentMode presentMode{rhi::PresentMode::Fifo};
    // Where the graphics driver's compiled shaders are kept between runs (docs/PSO1_VULKAN_PIPELINE_CACHE.md); the big ones
    // take it the better part of a minute. Empty: DVE_PSO_CACHE_FILE, or not kept.
    std::filesystem::path pipelineCacheFile{};
    // Keep readback() current while presenting (screenshots, --hash). Costs a copy per frame.
    bool captureFrames{false};
    // Timing-only headless runs still resolve and tone map to the offscreen target.
    bool skipHeadlessReadback{false};
    float exposure{1.0F};
    // Background: RenderEnvironment::skyColor as the CPU renderer's screen-space zenith gradient
    // (CpuPlayerRendererOptions::skyGradient), or flat when false.
    bool skyGradient{true};
    // Render the ray-marched sky presets at half width and height.
    bool halfResolutionClouds{false};
    // Draw a quarter of a ray-marched sky anew in every frame and find the rest in the picture before, moved with the wind
    // and the camera. Stills and averaged frames never do.
    bool reuseClouds{true};
    // Cascaded sun shadows. cascadeCount 0 disables the shadow pass (sun stays unshadowed).
    std::uint32_t shadowCascades{3};
    std::uint32_t shadowCascadeResolution{1024};
    float shadowDistanceMeters{80.0F};
    // Draw nothing that neither the camera nor a shadow map can see. The picture is the same without; for comparisons.
    float scatterRange{};
    bool scatterVr{};
    bool skipHidden{true};   // and of the shadow maps, those in which nothing has changed are kept
    // Prepare the next frame while the graphics card still draws this one. The picture is the same without.
    bool overlapFrames{true};
    bool foundryPalette{}; // only the built-in particle lab yard has a fixed opaque palette
    // Smooths edges by drawing every frame a fraction of a pixel beside the last one and resolving them over time.
    // Off by default: single frames then stay exactly repeatable.
    bool temporalAntiAliasing{false};
    // With temporalAntiAliasing: the frames are resolved by this network instead (docs/IMAGE_DENOISER.md). For stills
    // and tests: every frame is drawn three times and goes through main memory. Must outlive the renderer.
    render::ImageDenoiser* denoiser{nullptr};
    // Screen-space ambient occlusion, driven by the environment (ambientOcclusionSamples,
    // ambientOcclusionMaxDistanceMeters; off when the samples are 0 or global illumination is
    // Off). Costs a depth pre-pass and one full-screen pass. false disables it regardless.
    bool ambientOcclusion{true};
    PlayerAmbientOcclusionMode ambientOcclusionMode{PlayerAmbientOcclusionMode::ScreenSpace};
    PlayerGlobalIlluminationMode globalIllumination{PlayerGlobalIlluminationMode::Ambient};
    // Rays per traced-GI texel (one-bounce GI runs at half resolution, so this is 4x per pixel
    // averaged over a few frames of accumulation). 0 uses the environment's globalIlluminationSamples.
    std::uint32_t globalIlluminationRays{32U};
    bool meshGi{};  // Include coarse opaque polygon surfaces in the traced light grid.
    std::size_t gridUploadBytes{}; // 0: immediate grid update. Otherwise stage a whole generation.
    bool liveGpuTimings{};        // Poll finished timestamp pairs, without waiting for the GPU.
    std::span<const StreamPlacement> placements{}; // Owned by the caller for the lifetime of the renderer.
    // Experimental: asynchronously fit SHE coefficients for glossy environment
    // reflections; use split-sum until ready and for sharp specular lobes.
    bool sheGlossyReflections{};
    // VoxelTraced: grid cell size in metres (0 = the smallest voxel in the scene) and the largest
    // grid per axis; scenes beyond that keep a window around the camera.
    float tracedAoCellMeters{0.0F};
    std::uint32_t tracedAoMaximumDimension{256U};
    // What of the environment's light is traced, as for the CPU renderer (apply_cpu_render_quality): Fast has scene
    // lights and shadows from shadow maps; Balanced adds up to 2 bounces; Reference has everything as the scene asks
    // for it: soft and contact shadows, all bounces, caustics, glass and mirrors followed by rays.
    CpuRenderQuality quality{CpuRenderQuality::Fast};
    // Reference: sunlight grid cells per side of the caustic map; 0 = off. It is followed on the CPU, and only when the
    // scene or the sun moves.
    std::uint32_t causticResolution{256};
    // Maximum projected source cell size for half-resolution visual proxies. Zero disables.
    float inverseVoxelPixels{};
    // XeSS-SR treats the requested render size as the output size.
    std::string xess{"off"};
};

// True when this build has the Vulkan backend and its compiled shaders (DXC at build time).
[[nodiscard]] bool vulkan_player_renderer_available() noexcept;

// Null on failure (no Vulkan loader/device, no presentation support for the surface, shaders
// not built); `error` says why so the caller can fall back to the CPU renderer.
[[nodiscard]] std::unique_ptr<IPlayerRenderer> make_vulkan_player_renderer(
    const VulkanPlayerRendererOptions& options, std::string* error = nullptr);

} // namespace dve::player
