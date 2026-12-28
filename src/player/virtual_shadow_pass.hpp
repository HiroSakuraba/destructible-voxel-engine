#pragma once
// Virtual shadow maps of the sun: asks the picture which pages it looks at (shaders/player_virtual_shadow_pages_cs.hlsl),
// draws those that are missing or have changed, and hands them to the screen shadows (shaders/common/virtual_look.hlsli).
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/render/cascaded_shadow_atlas.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/render/virtual_shadow_map.hpp"
#include "dve/rhi/device.hpp"
#include "foliage_pass.hpp"

namespace dve::player {

struct alignas(16) VirtualShadowConstants { std::array<float, 4> view{}, light{}, right{}, down{}, forward{}; std::array<std::array<float, 4>, render::kVirtualShadowLevels> place{}; };
static_assert(sizeof(VirtualShadowConstants) == 17U * 16U);

struct VirtualShadowFrame {
    Float3 cameraPosition{}; float pixelMeters{};     // that a pixel covers one metre away
    std::uint32_t width{}, height{};
    std::span<const render::LivePolygonDraw> draws; FoliagePass* plants{}; bool skipHidden{};
    rhi::TextureHandle depth; rhi::TextureViewHandle depthView; rhi::SamplerHandle sampler; // rests in DepthWrite; nearest, clamped
    rhi::BufferHandle screenConstants; std::size_t screenConstantBytes{};
    std::span<const std::byte> frameConstants;
    const render::EnvironmentLightingGpuResources* lighting{}; render::LiveEnvironmentRendererResources* live{};
};

class VirtualShadowPass {
public:
    explicit VirtualShadowPass(rhi::IDevice& device) : device_(&device) {}
    ~VirtualShadowPass();
    VirtualShadowPass(const VirtualShadowPass&) = delete;
    VirtualShadowPass& operator=(const VirtualShadowPass&) = delete;
    [[nodiscard]] bool record(const PlayerRenderView& view, const VirtualShadowFrame& frame, std::string* error);
    [[nodiscard]] const render::CascadedShadowAtlasResources& pool() const noexcept { return pool_; }
    [[nodiscard]] rhi::BufferHandle constants() const noexcept { return constants_; }
    [[nodiscard]] rhi::BufferHandle table() const noexcept { return table_; }

private:
    [[nodiscard]] bool make(std::string* error);
    [[nodiscard]] bool make_pool(std::uint32_t across, std::uint32_t down, std::string* error);
    [[nodiscard]] bool ask(const VirtualShadowFrame& frame, std::string* error);
    [[nodiscard]] bool draw(const PlayerRenderView& view, const VirtualShadowFrame& frame, std::span<const render::LivePolygonDraw> draws, std::vector<render::VirtualShadowPage> pages, bool whole, std::string* error);

    rhi::IDevice* device_{};
    rhi::BindGroupLayoutHandle layout_; rhi::ComputePipelineHandle pipeline_; rhi::BindGroupHandle group_; rhi::TextureViewHandle groupDepth_;
    rhi::BufferHandle constants_, table_, asked_;
    render::CascadedShadowAtlasResources pool_; render::VirtualShadowPages pages_; render::VirtualShadowPlace place_{};
    std::vector<std::uint32_t> bits_; std::uint32_t coarser_{};
    std::unordered_map<std::uint64_t, std::uint64_t> seen_; // things at a place, and the frame they came there
    std::uint64_t frame_{}, still_{};
};

} // namespace dve::player
