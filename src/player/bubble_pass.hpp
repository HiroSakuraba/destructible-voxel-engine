#pragma once
// Native Vulkan soap-bubble thin-shell pass for dve_player (shaders/player_bubble_vs.hlsl,
// shaders/player_bubble_ps.hlsl, shaders/player_bubble_film_cs.hlsl).
// Runs a live GPU compute 2D incompressible vorticity-streamfunction soap-film fluid solver
// per bubble slot, bakes a full-precision RGBA16Float CIE 1931 380-780 nm spectral
// interference table, and shades bubbles with exact energy-conserving Airy/Fresnel transport.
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
    static constexpr std::uint32_t kFilmW = 128U;
    static constexpr std::uint32_t kFilmH = 64U;
    static constexpr std::uint32_t kMaxFilmSlots = 32U;

    struct Slot {
        rhi::BufferHandle constants;
        rhi::BufferHandle instances;
        std::size_t instanceCapacity{};
        rhi::BindGroupHandle sphereGroup;
        rhi::BindGroupHandle discGroup;
        rhi::TextureViewHandle boundSkyCube;
        int boundFilmIndex{-1};
    };

    [[nodiscard]] bool ensure_ready(std::string* error);
    [[nodiscard]] bool step_film_fluid(const Frame& frame,
                                       std::span<const SoapBubbleInstance> bubbles,
                                       std::string* error);
    void release_slot_groups(Slot& slot) noexcept;

    rhi::IDevice* device_{};
    rhi::BindGroupLayoutHandle layout_;
    rhi::GraphicsPipelineHandle backPipeline_;
    rhi::GraphicsPipelineHandle frontPipeline_;
    rhi::GraphicsPipelineHandle discPipeline_;

    // GPU compute 2D incompressible soap-film fluid simulation resources
    rhi::BindGroupLayoutHandle filmSimLayout_;
    rhi::ComputePipelineHandle filmSimPipeline_;
    rhi::BufferHandle filmSimConstants_[3]{};
    rhi::BufferHandle filmBuf_[2]{};
    rhi::BindGroupHandle filmSimGroups_[3][2]{};
    int curFilm_{0};
    float lastSimTime_{-1.0F};
    std::array<Float3, kMaxFilmSlots> prevSlotVel_{};
    std::array<float, kMaxFilmSlots> prevSlotSeed_{};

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
