#pragma once
// Native Vulkan soap-bubble thin-shell pass for dve_player (shaders/player_bubble_vs.hlsl,
// shaders/player_bubble_ps.hlsl). Bakes the exact 380-780 nm Air/Water-film/Air Abeles TMM
// LUT via dve::render::bake_thin_film_lut(ThinFilmPreset::SoapFilm) into a GPU Texture2D and
// renders deformable swirling soap bubbles directly into dve_player's linear HDR framebuffer.
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

class BubblePass {
public:
    explicit BubblePass(rhi::IDevice& device) noexcept : device_(&device) {}
    ~BubblePass();
    BubblePass(const BubblePass&) = delete;
    BubblePass& operator=(const BubblePass&) = delete;

    struct Frame {
        std::array<float, 16> viewProjection{};
        Float3 cameraPosition{};
        float simTimeSeconds{};
        Float3 sunDirection{0.4F, 0.7F, 0.5F};
        float sunIntensity{1.0F};
        Float3 sunColor{1.0F, 0.96F, 0.90F};
        float environmentIntensity{1.0F};
        float environmentRotationRadians{};
        float maxSpecularLod{4.0F};
        float exposureScale{1.0F};
        std::uint32_t width{};
        std::uint32_t height{};
        rhi::TextureHandle hdr;
        rhi::TextureHandle depth;
        rhi::TextureViewHandle skyCube;
        rhi::SamplerHandle skySampler;
    };

    [[nodiscard]] static bool supported() noexcept;
    [[nodiscard]] bool record(const Frame& frame,
                              std::span<const SoapBubbleInstance> bubbles,
                              std::string* error);
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return view_; }
    [[nodiscard]] bool drawn() const noexcept { return drawn_; }
    void clear_drawn() noexcept { drawn_ = false; }
    void release_targets() noexcept;

private:
    static constexpr std::size_t kFrames = 3U;
    struct Slot {
        rhi::BufferHandle constants;
        rhi::BufferHandle instances;
        std::size_t instanceCapacity{};
        rhi::BindGroupHandle sphereGroup;
        rhi::BindGroupHandle discGroup;
        rhi::TextureViewHandle boundSkyCube;
    };

    [[nodiscard]] bool ensure_ready(std::string* error);
    void release_slot_groups(Slot& slot) noexcept;

    rhi::IDevice* device_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::GraphicsPipelineHandle backPipeline_;
    rhi::GraphicsPipelineHandle frontPipeline_;
    rhi::GraphicsPipelineHandle discPipeline_;
    rhi::BufferHandle sphereVertices_;
    rhi::BufferHandle sphereIndices_;
    std::uint32_t sphereIndexCount_{};
    rhi::BufferHandle discVertices_;
    rhi::BufferHandle discIndices_;
    std::uint32_t discIndexCount_{};
    rhi::TextureHandle lutTexture_;
    rhi::TextureViewHandle lutView_;
    rhi::SamplerHandle lutSampler_;
    rhi::TextureHandle texture_;
    rhi::TextureViewHandle view_;
    std::uint32_t width_{}, height_{};
    bool drawn_{};
    std::array<Slot, kFrames> slots_{};
    std::size_t frameIndex_{};
};

} // namespace dve::player
