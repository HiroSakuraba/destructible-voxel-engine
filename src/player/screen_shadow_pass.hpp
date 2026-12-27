#pragma once
// Shadows found for each pixel of the screen (shaders/player_screen_shadow_ps.hlsl): from distance fields, spots under
// things and flat shadows on a floor. Its picture takes the place of the ambient occlusion picture.
#include <array>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/render/distance_field.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/rhi/device.hpp"
#include "baked_shadow_pass.hpp"
#include "virtual_shadow_pass.hpp"

namespace dve::player {

struct alignas(16) ScreenShadowConstants {
    std::array<float, 4> field{};
    std::array<std::array<float, 4>, 8> fieldPlace{};
    std::array<float, 4> fieldSun{}, fieldLamps{}, blobs{}, planar{};
    std::array<float, 4> baked{}, bakedAirPlace{}, bakedAirStep{}, bakedAirSize{}, exact{};
};
static_assert(sizeof(ScreenShadowConstants) == 18U * 16U);

struct ScreenShadowFrame {
    Float3 cameraPosition{};
    std::span<const render::LivePolygonDraw> draws;   // polygons, and voxels as the polygons they are drawn with
    rhi::TextureHandle depth;                         // rests in DepthWrite
    rhi::TextureViewHandle depthView, before;         // before: ambient occlusion and contact shadows, or none
    rhi::SamplerHandle sampler;                       // nearest, clamped
    rhi::BufferHandle screenConstants, triangleIndices; std::size_t screenConstantBytes{};
    bool fieldReady{};                                // update_field has run in this frame
    bool sun{}, lamp{}, blackLight{}; float sunSpread{}, sunMapsEnd{}, lampRadius{}, blackRadius{};
    rhi::TextureHandle planar; rhi::TextureViewHandle planarView; // none: no flat shadows
    const VirtualShadowPass* virtualMaps{};            // none: no virtual shadow maps
    rhi::TextureViewHandle exact;                     // stencil or ray-traced shadows: red, green, blue for the sun, the lamp, the black light
    const BakedShadowPass* baked{};                    // none: no baked shadows
};

class ScreenShadowPass {
public:
    explicit ScreenShadowPass(rhi::IDevice& device) : device_(&device) {}
    ~ScreenShadowPass();
    ScreenShadowPass(const ScreenShadowPass&) = delete;
    ScreenShadowPass& operator=(const ScreenShadowPass&) = delete;
    [[nodiscard]] static bool wanted(const RenderEnvironment& e) noexcept;
    void release_targets();
    [[nodiscard]] bool resize(std::uint32_t width, std::uint32_t height, std::string* error);
    [[nodiscard]] bool record(const PlayerRenderView& view, const ScreenShadowFrame& frame, std::string* error);
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return view_; }
    // Brings the grids up to date; the player calls it by itself only for light probes
    void update_field(const PlayerRenderView& view, const ScreenShadowFrame& frame);
    [[nodiscard]] std::shared_ptr<const render::DistanceField> field() const noexcept { return field_; }
    [[nodiscard]] std::uint64_t field_revision() const noexcept { return revision_; }
    [[nodiscard]] std::size_t field_items() const noexcept { return items_; }

private:
    struct Strewn { std::vector<std::shared_ptr<const std::vector<render::SurfacePoint>>> levels; std::uint64_t used{}; };
    struct Scene { std::vector<render::DistanceFieldItem> items; std::vector<std::shared_ptr<const std::vector<render::SurfacePoint>>> held; std::uint64_t key{}; };
    static constexpr std::size_t kFrames = 3U;
    struct Slot { rhi::BufferHandle virtualConstants, bakedCells; rhi::TextureViewHandle virtualStill; rhi::BufferHandle constants, cells, blobs; rhi::BindGroupHandle group; std::size_t cellBytes{}, blobBytes{}; std::uint64_t revision{}; rhi::TextureViewHandle before, planar, depth, exact; };
    [[nodiscard]] Scene gather(const PlayerRenderView& view, const ScreenShadowFrame& frame, const render::DistanceFieldSettings& settings);
    [[nodiscard]] std::vector<std::array<float, 4>> gather_blobs(const PlayerRenderView& view, const ScreenShadowFrame& frame);

    rhi::IDevice* device_{};
    rhi::BindGroupLayoutHandle layout_; rhi::GraphicsPipelineHandle pipeline_;
    rhi::TextureHandle texture_, white_, noDepth_; rhi::TextureViewHandle view_, whiteView_, noDepthView_; rhi::BufferHandle none_; rhi::SamplerHandle noneSampler_;
    std::uint32_t width_{}, height_{}; std::size_t slot_{}; std::array<Slot, kFrames> slots_{};
    std::map<const void*, std::array<float, 3>> feet_; // of plants: middle and radius of what stands near the ground
    std::map<std::pair<const void*, std::uint64_t>, Strewn> strewn_; std::uint64_t frame_{};
    render::DistanceFieldSettings settings_{}; std::shared_ptr<const render::DistanceField> field_; std::future<render::DistanceField> next_;
    std::uint64_t fieldKey_{}, nextKey_{}, revision_{}; std::size_t items_{};
};

} // namespace dve::player
