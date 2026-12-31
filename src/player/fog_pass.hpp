#pragma once
// The engine's fog on the graphics card: sun-lit volumetric fog, distance fog and local fog volumes in one pass
// (shaders/player_fog_ps.hlsl). Same terms and order as the CPU player's apply_volumetric_fog, apply_distance_fog and
// apply_cpu_fog. Not taken over from CpuFogSettings: resolutionDivisor, history and the caches (every pixel is
// marched in full), sceneVisibility and sceneLighting (the scene is asked through shadow maps and the voxel grid).
#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/render/cascaded_shadow_atlas.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

using FogFloat4 = std::array<float, 4>;

// cbuffer PlayerFogConstants in player_fog_ps.hlsl.
struct alignas(16) FogConstants {
    std::array<float, 16> inverseViewProjection{};
    FogFloat4 cameraPosition{}, cameraForwardFar{}, viewport{}, sunDirection{};
    FogFloat4 volumetricSun{}, volumetricAmbient{}, volumetricAlbedo{}, volumetric{};
    FogFloat4 distance{}, distanceColor{};
    FogFloat4 local{}, localOptions{}, localSky{}, localSun{};
    FogFloat4 gridOrigin{}, gridSize{};
    FogFloat4 shadowForwardCount{}, cascadeSplitFar{}, shadowAtlasTexelBias{};
    std::array<FogFloat4, 4> cascadeCenterRadius{}, cascadeRight{}, cascadeUp{}, cascadeForward{}, cascadeDepth{}, cascadeAtlasScaleOffset{};
    std::array<float, 72> lamps{};
    std::array<float, 12> blackLight{};
    FogFloat4 cloudShade{}, cloudField{};
    std::array<FogFloat4,4> projector{};
};
static_assert(sizeof(FogConstants) == 64U + 19U * 16U + 24U * 16U + 27U * 16U);

// Fog volumes as the shader reads them, in metres.
class FogVolumePacker {
public:
    // False with a reason when the CPU renderer would refuse the volumes too.
    [[nodiscard]] bool pack(std::span<const render::CpuFogVolume> volumes, const render::CpuFogSettings& settings, std::string* error);
    [[nodiscard]] const std::vector<FogFloat4>& words() const noexcept { return words_; }
    [[nodiscard]] std::uint32_t volumes() const noexcept { return volumes_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }  // changes with words()
private:
    struct Tree { std::vector<FogFloat4> nodes, primitives; std::uint64_t used{}; };
    std::map<std::uint64_t, Tree> trees_;  // by asset content
    std::vector<FogFloat4> words_, last_;
    std::uint64_t revision_{1}, call_{};
    std::uint32_t volumes_{};
};

[[nodiscard]] bool fog_wanted(const PlayerRenderView& view) noexcept;
// True when the fog asks the scene voxel grid for shadows.
[[nodiscard]] bool fog_needs_scene_grid(const PlayerRenderView& view) noexcept;

struct FogFrame {
    std::array<float, 16> inverseViewProjection{};
    Float3 cameraPosition{}, cameraForward{0, 0, -1};
    std::uint32_t seed{};
    const render::GpuLiveSunConstants* sun{};   // cascades; null: no shadows
    rhi::TextureHandle depth;                   // rests in DepthWrite
    rhi::TextureViewHandle depthView;
    rhi::SamplerHandle depthSampler;
    const render::CascadedShadowAtlasResources* atlas{};
    rhi::BufferHandle gridCells, gridPalette, triangleIndices;
    std::size_t gridCellBytes{}, gridPaletteBytes{};
    bool gridPresent{};
    FogFloat4 gridOrigin{}, gridSize{};
    std::array<float, 72> lamps{};       // GpuLiveOtherLight: lamps, blackShadow, shadowGrid
    std::array<float, 12> blackLight{};  // GpuLiveOtherLight::black
    FogFloat4 cloudShade{}, cloudField{}; // shadows of the clouds (dve/weather_light.hpp)
    float sunShare{1.0F}, skyShare{1.0F}; // what clouds leave of a physical sky's light
};

struct SlideCache {
    std::vector<std::uint64_t> key;
    std::array<FogFloat4,4> constants{};
    std::vector<Float3> pixels;
    std::vector<FogFloat4> map;
};

class FogPass {
public:
    explicit FogPass(rhi::IDevice& device) noexcept : device_(&device) {}
    ~FogPass();
    FogPass(const FogPass&) = delete;
    FogPass& operator=(const FogPass&) = delete;

    [[nodiscard]] bool resize(std::uint32_t width, std::uint32_t height, std::string* error);
    void release_targets();
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return view_; }  // light, transmittance; rests in ShaderRead
    [[nodiscard]] bool record(const PlayerRenderView& view, const FogFrame& frame, BeamFieldStats& stats, std::string* error);

private:
    static constexpr std::size_t kFrames = 3U;
    struct Slot {
        rhi::BufferHandle constants, data, fieldInput;
        rhi::BindGroupHandle fieldGroup;
        bool beams{};
        std::vector<FogFloat4> previousBeams;
        rhi::BindGroupHandle group;
        std::size_t dataBytes{}, fieldInputBytes{};
        std::uint64_t revision{};
        rhi::BufferHandle gridCells;
        std::size_t gridCellBytes{};
        rhi::TextureViewHandle atlas;
    };
    rhi::IDevice* device_{};
    std::array<Slot, kFrames> slots_{};
    std::size_t slot_{};
    FogVolumePacker packer_;
    SlideCache slideCache_;
    rhi::BufferHandle noGrid_{};   // bound when the scene grid was never built; the shader does not read it then
    rhi::BindGroupLayoutHandle layout_{}, beamLayout_{}, fieldLayout_{};
    rhi::BufferHandle field_;
    rhi::ComputePipelineHandle splat_;
    std::vector<FogFloat4> fieldKey_;
    rhi::GraphicsPipelineHandle pipeline_{}, beamPipeline_{};
    rhi::TextureHandle texture_{};
    rhi::TextureViewHandle view_{};
    std::uint32_t width_{}, height_{};
};

} // namespace dve::player
