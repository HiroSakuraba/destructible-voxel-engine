#pragma once
// A game's display (dve/game_hud.hpp) over the finished picture of the Vulkan player, at the size of the window rather than
// that of the rendered picture, so letters stay sharp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "dve/game_hud.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

class HudPass {
public:
    explicit HudPass(rhi::IDevice& device) : device_(&device) {}
    ~HudPass();
    HudPass(const HudPass&) = delete;
    HudPass& operator=(const HudPass&) = delete;

    // Before the pass begins: sends what changed. `slot` 0 or 1 for the two pictures (the window's, and the one that is kept).
    [[nodiscard]] bool prepare(ui::HudPainter& painter, const ui::HudCanvas& canvas, std::uint32_t width, std::uint32_t height, rhi::TextureFormat format, std::size_t slot, std::string* error);
    // Inside a render pass over the finished picture.
    [[nodiscard]] bool draw(rhi::CommandListHandle commands, std::size_t slot, std::string* error);

private:
    static constexpr std::size_t kFrames = 4U; // pictures in flight
    struct Buffers { rhi::BufferHandle quads, constants; std::size_t bytes{}; rhi::BindGroupHandle group; };
    struct Slot { std::array<Buffers, kFrames> frames; std::size_t frame{}; std::uint32_t count{}; rhi::GraphicsPipelineHandle pipeline; rhi::TextureFormat format{}; };
    rhi::IDevice* device_;
    std::array<Slot, 2> slots_{};
    rhi::BindGroupLayoutHandle layout_; rhi::SamplerHandle sampler_; rhi::BufferHandle indices_; std::uint32_t indexCount_{};
    rhi::TextureHandle letters_; rhi::TextureViewHandle lettersView_; std::uint64_t lettersRevision_{}; const ui::HudPainter* lettersOf_{};
};

} // namespace dve::player
