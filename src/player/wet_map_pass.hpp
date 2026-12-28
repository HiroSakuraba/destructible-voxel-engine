#pragma once
// How wet each place round the camera is, remembered from frame to frame (shaders/player_wet_map_ps.hlsl)
#include <array>
#include <cstdint>
#include <string>

#include "dve/rhi/device.hpp"

namespace dve::player {

struct WetMapFrame {
    std::array<float, 4> place{}, fall{};             // of the shadow map that looks down along the rain
    std::array<float, 2> grid{};                      // maps across and down the atlas
    std::uint32_t texels{512};                        // across the map: half of the shadow map, which moves by eight of its own
    rhi::TextureHandle still, moving;                 // the atlas; rests in DepthWrite
    rhi::TextureViewHandle stillView, movingView;
    rhi::SamplerHandle sampler;                       // nearest, clamped
    rhi::BufferHandle triangleIndices;
    float unseen{}, most{}, gain{}, drying{}, sheltered{}; // how wet a place is that was not seen before; how wet it can get, and the changes in this frame
};

class WetMapPass {
public:
    explicit WetMapPass(rhi::IDevice& device) : device_(&device) {}
    ~WetMapPass();
    WetMapPass(const WetMapPass&) = delete;
    WetMapPass& operator=(const WetMapPass&) = delete;
    [[nodiscard]] bool record(const WetMapFrame& frame, std::string* error);
    void forget() noexcept { ready_ = false; }        // the next frame starts anew
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return ready_ ? views_[latest_] : rhi::TextureViewHandle{}; }
    [[nodiscard]] const std::array<float, 4>& place() const noexcept { return place_; }

private:
    static constexpr std::size_t kFrames = 4U;
    void release_textures();
    struct Slot { rhi::BufferHandle constants; rhi::BindGroupHandle group; rhi::TextureViewHandle still, moving, before; };
    rhi::IDevice* device_;
    rhi::BindGroupLayoutHandle layout_; rhi::GraphicsPipelineHandle pipeline_;
    std::array<rhi::TextureHandle, 2> textures_{}; std::array<rhi::TextureViewHandle, 2> views_{};
    std::array<Slot, kFrames> slots_{}; std::size_t slot_{}, latest_{}; std::uint32_t across_{}; bool ready_{};
    std::array<float, 4> place_{}, fall_{};
};

} // namespace dve::player
