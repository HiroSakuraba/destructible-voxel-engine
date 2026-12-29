#pragma once
// Runs shaders/player_effects_ps.hlsl: light that needs rays (scene lamps, soft and contact shadows, light through skin
// and wax, caustics, bounced light, glass and mirrors). It reads four pictures that the ordinary renderer draws of the
// scene first, and writes the finished one.
#include <array>
#include <cstdint>
#include <string>

#include "dve/player/player_renderer.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

// cbuffer PlayerEffectsConstants in player_effects_ps.hlsl.
struct alignas(16) EffectsConstants {
    std::array<float, 16> inverseViewProjection{};
    std::array<float, 4> eye{}, forward{}, viewport{}, sun{}, sunLight{}, shadow{}, budget{}, indirect{}, sky{}, ground{}, under{}, cloudShade{}, cloudField{};
};
static_assert(sizeof(EffectsConstants) == 64U + 13U * 16U);

struct EffectsFrame {
    EffectsConstants constants;
    rhi::TextureHandle target, depth;          // rest in RenderTarget and DepthWrite
    rhi::TextureViewHandle depthView;
    rhi::SamplerHandle sampler;                // nearest
    rhi::TextureViewHandle skyCube;
    rhi::SamplerHandle skySampler;
    rhi::BufferHandle sceneFrame, sceneBulk, triangleIndices;
    std::size_t sceneFrameBytes{}, sceneBulkBytes{};
    std::uint32_t tiles{1};                    // along each side: long frames are cut up, since a card gives a single job two seconds
    bool worn{};                               // some surface has scratches or flakes: a longer shader
};

class EffectsPass {
public:
    // Pictures: colour + roughness, normal + metallic, facing + surface, light that is there already
    static constexpr std::size_t kPictures = 4U;
    explicit EffectsPass(rhi::IDevice& device) noexcept : device_(&device) {}
    ~EffectsPass();
    EffectsPass(const EffectsPass&) = delete;
    EffectsPass& operator=(const EffectsPass&) = delete;

    [[nodiscard]] bool resize(std::uint32_t width, std::uint32_t height, std::string* error);
    void release_targets();
    [[nodiscard]] rhi::TextureHandle picture(std::size_t i) const noexcept { return pictures_[i]; }   // rests in RenderTarget
    [[nodiscard]] bool record(const EffectsFrame& frame, std::string* error);

private:
    rhi::IDevice* device_{};
    rhi::BindGroupLayoutHandle layout_{};
    std::array<rhi::GraphicsPipelineHandle, 2> pipelines_{};   // plain, worn
    rhi::BufferHandle constants_{};
    rhi::BindGroupHandle group_{};
    std::array<rhi::TextureHandle, kPictures> pictures_{};
    std::array<rhi::TextureViewHandle, kPictures> views_{};
    std::uint32_t width_{}, height_{};
};

} // namespace dve::player
