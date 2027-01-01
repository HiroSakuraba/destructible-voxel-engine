#pragma once
// The last steps on the Vulkan player's finished light: the water between the camera and the scene, bloom, and the
// ocean's surface with spray over the picture (shaders/player_finish_ps.hlsl). The same terms and order as the CPU
// player's apply_underwater_volume_hdr, apply_cpu_bloom, draw_ocean_surface and draw_water_spray, and the same waves
// that move the boats (OceanField): sines, wakes and surf are evaluated at every pixel, nothing is baked.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

using FinishFloat4 = std::array<float, 4>;

// cbuffer PlayerFinishConstants in player_finish_ps.hlsl.
struct alignas(16) FinishConstants {
    std::array<float, 16> inverseViewProjection{};
    FinishFloat4 eye{}, forward{}, viewport{}, counts{};
    FinishFloat4 absorption{}, scattering{}, daylight{}, sky{};
    FinishFloat4 bloom{};
    FinishFloat4 coastPlace{}, coastWaves{}, coastTime{};
    FinishFloat4 whitewaterFx{}; // rgb = live GPU whitewater foam/glint tint, w = foam/glint boost
};
static_assert(sizeof(FinishConstants) == 64U + 13U * 16U);

struct FinishFrame {
    std::array<float, 16> inverseViewProjection{};   // of this frame's drawing, sub-pixel shift included
    Float3 eye{}, forward{0, 0, -1};
    const RenderEnvironment* light{};   // bloom's settings; null: no bloom
    bool volume{};                      // the RealTimeParticle volume was drawn
    FinishFloat4 whitewaterFx{};        // live GPU water_whitewater_fx_cs output tint & strength
    rhi::TextureHandle hdr, depth;      // rest in RenderTarget and DepthWrite
    std::array<rhi::TextureHandle, 2> shadowMaps{};  // that the composing shader looks for shelter in; rest in DepthWrite
    rhi::TextureViewHandle depthView, volumeView;
    rhi::SamplerHandle colorSampler, depthSampler;
    rhi::BufferHandle triangleIndices;
    // Draws sky, scene, air and fog as light into an RGBA16F picture: the present shader without its display curve
    rhi::GraphicsPipelineHandle compose;
    rhi::BindGroupHandle composeGroup;
};

// Waves, wakes, lamps and drops as the shader reads them, and the constants that go with them. False: nothing to do.
[[nodiscard]] bool pack_water(const PlayerRenderView& view, std::uint32_t width, std::uint32_t height, FinishConstants& constants, std::vector<FinishFloat4>& rows);
[[nodiscard]] bool bloom_wanted(const RenderEnvironment& environment) noexcept;

class FinishPass {
public:
    explicit FinishPass(rhi::IDevice& device) noexcept : device_(&device) {}
    ~FinishPass();
    FinishPass(const FinishPass&) = delete;
    FinishPass& operator=(const FinishPass&) = delete;

    void resize(std::uint32_t width, std::uint32_t height) { release_targets(); width_ = width; height_ = height; }
    void release_targets();
    [[nodiscard]] bool wanted(const PlayerRenderView& view, const RenderEnvironment* light) const noexcept;
    // Creates the pictures; view(0), view(1) and overlay() exist from then on, until release_targets()
    [[nodiscard]] bool prepare(std::string* error);
    [[nodiscard]] bool record(const PlayerRenderView& view, const FinishFrame& frame, std::string* error);
    // Afterwards: the finished light is picture(), in ShaderRead; lay overlay() over it in display colours
    [[nodiscard]] std::size_t result() const noexcept { return result_; }
    [[nodiscard]] rhi::TextureViewHandle view(std::size_t i) const noexcept { return views_[i]; }
    [[nodiscard]] rhi::TextureViewHandle overlay() const noexcept { return views_[3]; }
    [[nodiscard]] bool has_overlay() const noexcept { return overlayDrawn_; }

private:
    static constexpr std::size_t kFrames = 3U, kSteps = 4U, kConstantStride = 512U;
    struct Slot {
        rhi::BufferHandle constants, rows;
        std::size_t rowBytes{};
        rhi::TextureViewHandle boundVolumeView{};
        std::array<rhi::BindGroupHandle, 8> groups{};   // step x the picture it reads
    };
    rhi::IDevice* device_{};
    std::array<Slot, kFrames> slots_{};
    std::size_t slot_{}, result_{};
    std::array<rhi::TextureHandle, 4> textures_{};   // two of light, bloom's halfway picture, the overlay
    std::array<rhi::TextureViewHandle, 4> views_{};
    rhi::BindGroupLayoutHandle layout_{};
    rhi::GraphicsPipelineHandle pipeline_{};
    std::vector<FinishFloat4> rows_;
    std::uint32_t width_{}, height_{};
    bool overlayDrawn_{};
};

} // namespace dve::player
