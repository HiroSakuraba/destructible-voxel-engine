#pragma once
// Lightning of the Vulkan player (dve/lightning.hpp): which flashes there are now, the light they give, and their picture
// (shaders/player_lightning_vs.hlsl, player_lightning_ps.hlsl). docs/WEATHER_RENDERING.md, "Lightning and thunder".
// (shaders/player_hud_vs.hlsl, player_lightning_ps.hlsl). docs/WEATHER_RENDERING.md, "Lightning and thunder".
// (shaders/player_lightning_vs.hlsl, player_lightning_ps.hlsl). docs/WEATHER_RENDERING.md, "Lightning and thunder".
// (shaders/player_hud_vs.hlsl, player_hud_ps.hlsl). docs/WEATHER_RENDERING.md, "Lightning and thunder".
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/lightning.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

// Highest points of everything that is drawn: what a bolt can strike.
[[nodiscard]] LightningTargets lightning_targets(const PlayerRenderView& view);

struct LightningNow {
    float light{};                  // of all flashes on something that faces them, against a sun of strength 1
    Float3 from{0.0F, 1.0F, 0.0F};  // towards the brightest, of length 1
    float glow{}, wide{};           // how much the sky round it lights up, and how far: 1 - cosine
    float storm{-1.0F};             // which of the two storms of `anvil` it is in; below 0 none
};

class LightningPass {
public:
    explicit LightningPass(rhi::IDevice& device) : device_(&device) {}
    ~LightningPass();
    LightningPass(const LightningPass&) = delete;
    LightningPass& operator=(const LightningPass&) = delete;

    // The flashes of this moment. `storm.every` 0: none come; those that are there end by themselves.
    LightningNow follow(const LightningStorm& storm, double seconds, const PlayerRenderView& view);
    void forget() { live_.clear(); drawn_ = false; seconds_ = -1.0e30; }
    // Those that shine or whose thunder is still to come
    [[nodiscard]] std::span<const LightningFlash> flashes() const noexcept { return heard_; }

    struct Frame {
        std::array<float, 16> viewProjection{}; std::uint32_t width{}, height{}; float pixelsPerMeter{}; // of something one metre away
        rhi::TextureHandle depth; float haze{}; // light lost per kilometre
        Float3 tint{0.62F, 0.68F, 1.0F};
    };
    [[nodiscard]] bool record(const Frame& frame, std::string* error);
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return view_; }
    [[nodiscard]] bool drawn() const noexcept { return drawn_; }
    void release_targets();

private:
    static constexpr std::size_t kFrames = 4U, kDrawn = 4U; // pictures in flight; flashes that are drawn at once
    struct Live { LightningFlash flash; std::vector<LightningPiece> pieces; float base{}, meters{}; std::uint64_t begun{}; };
    struct Slot { rhi::BufferHandle constants, pieces; std::size_t bytes{}; std::uint64_t held{~0ULL}; rhi::BindGroupHandle group; };
    [[nodiscard]] bool ready(const Frame& frame, std::string* error);
    void begin(LightningFlash flash, const LightningStorm& storm, Float3 eye);
    rhi::IDevice* device_;
    std::vector<Live> live_; std::vector<LightningFlash> heard_; std::uint64_t begun_{}; double seconds_{-1.0e30}, open_{1.0 / 60.0}; std::uint32_t called_{};
    rhi::BindGroupLayoutHandle layout_; rhi::GraphicsPipelineHandle pipeline_; rhi::BufferHandle indices_; std::uint32_t indexCount_{};
    rhi::TextureHandle texture_; rhi::TextureViewHandle view_; std::uint32_t width_{}, height_{};
    std::array<std::array<Slot, kDrawn>, kFrames> slots_{}; std::size_t frame_{}; bool drawn_{};
};

} // namespace dve::player
