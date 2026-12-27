#pragma once
// Bakes shadows beside the running game (dve/render/baked_shadows.hpp), keeps them on disk and on the card for the
// screen shadow pass.
#include <array>
#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <string>

#include "dve/render/baked_shadows.hpp"
#include "dve/rhi/device.hpp"
#include "shadow_scene.hpp"

namespace dve::player {

struct BakedShadowRows { std::array<float, 4> table{}, airPlace{}, airStep{}, airSize{}; }; // as shaders/common/baked_shadow.hlsli reads them

class BakedShadowPass {
public:
    explicit BakedShadowPass(rhi::IDevice& device) : device_(&device) {}
    ~BakedShadowPass();
    BakedShadowPass(const BakedShadowPass&) = delete;
    BakedShadowPass& operator=(const BakedShadowPass&) = delete;
    // Starts baking when the scene or a light is another one; what was baked before serves until then. Stills wait.
    [[nodiscard]] bool update(const PlayerRenderView& view, std::span<const render::LivePolygonDraw> draws, const render::BakedShadowLights& lights, std::string* error);
    [[nodiscard]] bool ready() const noexcept { return baked_ != nullptr; }
    [[nodiscard]] bool current() const noexcept { return baked_ != nullptr && baked_->key == wanted_; } // of the scene as it is now
    [[nodiscard]] bool still(const render::LivePolygonDraw& draw) const { return scene_.still(draw); }
    [[nodiscard]] rhi::BufferHandle cells() const noexcept { return cells_; }
    [[nodiscard]] rhi::BufferHandle air() const noexcept { return air_; }
    [[nodiscard]] std::size_t cell_bytes() const noexcept { return baked_ ? baked_->table.size() * 8U : 0U; }
    [[nodiscard]] std::size_t air_bytes() const noexcept { return baked_ ? baked_->airLight.size() * 4U : 0U; }
    [[nodiscard]] BakedShadowRows rows() const noexcept;
private:
    [[nodiscard]] bool take(render::BakedShadows baked, std::string* error);
    rhi::IDevice* device_{}; ShadowScene scene_; std::uint64_t calls_{}, wanted_{}, working_{};
    std::shared_ptr<const render::BakedShadows> baked_; std::future<render::BakedShadows> next_; std::shared_ptr<std::atomic<bool>> stop_;
    rhi::BufferHandle cells_, air_;
};

} // namespace dve::player
