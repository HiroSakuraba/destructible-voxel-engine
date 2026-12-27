#pragma once
// Ray-traced shadows (shaders/player_ray_shadow_ps.hlsl) of the sun, the first lamp and a standing black light, on cards
// with ray hardware. Its picture is read by the screen shadow pass.
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"
#include "shadow_scene.hpp"
#include "stencil_shadow_pass.hpp"

namespace dve::player {

struct RayShadowFrame {
    Float3 cameraPosition{}; float pixelsPerMeter{};   // of something one metre away
    std::span<const render::LivePolygonDraw> draws;
    rhi::TextureHandle depth; rhi::TextureViewHandle depthView; // rests in DepthWrite
    rhi::SamplerHandle sampler; rhi::BufferHandle screenConstants, triangleIndices; std::size_t screenConstantBytes{}; std::uint32_t width{}, height{}, rays{4};
    ExactShadowLights lights;
};

class RayShadowPass {
public:
    explicit RayShadowPass(rhi::IDevice& device) : device_(&device) {}
    ~RayShadowPass();
    RayShadowPass(const RayShadowPass&) = delete;
    RayShadowPass& operator=(const RayShadowPass&) = delete;
    [[nodiscard]] static bool supported(const rhi::IDevice& device);
    [[nodiscard]] bool record(const PlayerRenderView& view, const RayShadowFrame& frame, std::string* error);
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return maskView_; }
    [[nodiscard]] std::size_t things() const noexcept { return things_; }
private:
    static constexpr std::size_t kFrames = 3U;
    struct Shape { rhi::RayStructureHandle rays; std::vector<std::uint32_t> holes; std::uint64_t used{}; };  // holes: as the shader reads them, places counted from their own start
    struct Constants { std::array<float, 4> rays{}; std::array<std::array<float, 4>, 3> lights{}; };
    struct Slot { rhi::BufferHandle constants; rhi::BindGroupHandle group; rhi::TextureViewHandle depth; std::uint64_t scene{}; };
    [[nodiscard]] bool prepare(const RayShadowFrame& frame, std::string* error);
    [[nodiscard]] bool update_scene(const std::vector<render::ShadowThing>& things, std::string* error);
    void release_target(); void release_groups();
    rhi::IDevice* device_{}; ShadowScene scene_; std::uint64_t call_{}, key_{}, revision_{};
    std::map<std::uint64_t, Shape> shapes_; rhi::RayStructureHandle rays_; rhi::BufferHandle holes_; std::size_t holeBytes_{}, things_{};
    rhi::BindGroupLayoutHandle layout_; rhi::GraphicsPipelineHandle pipeline_; rhi::TextureHandle mask_; rhi::TextureViewHandle maskView_; std::uint32_t width_{}, height_{};
    std::array<Slot, kFrames> slots_{}; std::size_t slot_{};
};

} // namespace dve::player
