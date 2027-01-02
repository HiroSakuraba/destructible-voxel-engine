#pragma once
// Runs shaders/player_effects_ps.hlsl: light that needs rays (scene lamps, soft and contact shadows, light through skin
// and wax, caustics, bounced light, glass and mirrors). It reads four pictures that the ordinary renderer draws of the
// scene first, and writes the finished one.
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <map>

#include "dve/player/player_renderer.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

// cbuffer PlayerEffectsConstants in player_effects_ps.hlsl.
struct alignas(16) EffectsConstants {
    std::array<float, 16> inverseViewProjection{};
    std::array<float, 4> eye{}, forward{}, viewport{}, sun{}, sunLight{}, shadow{}, budget{}, indirect{}, sky{}, ground{}, under{}, cloudShade{}, cloudField{};
};
static_assert(sizeof(EffectsConstants) == 64U + 13U * 16U);

class EffectsScene;
struct EffectsFrame {
    const EffectsScene* scene{};
    bool directPaths{};
    bool selectiveGI{};
    EffectsConstants constants;
    std::array<float,16> viewProjection{};
    std::uint64_t frameIndex{};
    rhi::TimestampQueryPoolHandle timing{};
    rhi::FenceHandle* timingFence{}; // optional deferred timestamp collection for camera transport
    rhi::TextureHandle target, depth;          // rest in RenderTarget and DepthWrite
    rhi::TextureViewHandle depthView;
    rhi::SamplerHandle sampler;                // nearest
    rhi::TextureViewHandle skyCube;
    rhi::SamplerHandle skySampler;
    rhi::BufferHandle sceneFrame, sceneBulk, triangleIndices;
    std::size_t sceneFrameBytes{}, sceneBulkBytes{};
    std::uint32_t tiles{1};                    // along each side: long frames are cut up, since a card gives a single job two seconds
    bool hybrid{};
    bool worn{};                               // some surface has scratches or flakes: a longer shader
};

class TransportPass {
public:
    explicit TransportPass(rhi::IDevice& d) : device_(d) {}
    ~TransportPass();
    void reset();
    // The transport shader reads no guide pictures, so none are bound; that
    // is what lets camera-ray frames skip drawing them.
    bool record(const EffectsFrame&, unsigned, std::string*);
    // Feature mask actually dispatched last record (0 = raster effects).
    [[nodiscard]] unsigned last_flags() const noexcept { return lastFlags_; }
    // Reservoir samples accepted from history last record (profile bit only;
    // zero when the counters were not read back).
    [[nodiscard]] std::uint64_t reuse_accepted() const noexcept { return reuseAccepted_; }
private:
    void clear_scene();
    bool geometry(const EffectsScene&, std::string*);
    rhi::IDevice& device_;
    rhi::RayStructureHandle top_{};
    std::map<unsigned,rhi::RayStructureHandle> shapes_;
    std::vector<std::array<std::uint32_t,4>> instances_, history_;
    std::uint64_t revision_{}, historyRevision_{};
    rhi::BindGroupHandle group_{}, display_{};
    rhi::BufferHandle storage_{}, constants_{};
    std::array<rhi::ComputePipelineHandle,3> pipelines_{};
    std::array<rhi::BindGroupLayoutHandle,3> layouts_{};
    unsigned pageGeneration_{};
    std::size_t pageStart_{};
    rhi::BindGroupLayoutHandle image_{};
    rhi::GraphicsPipelineHandle present_{};
    unsigned frameNumber_{}, flags_{}, lastFlags_{};
    std::uint64_t reuseAccepted_{};
    std::size_t storageBytes_{};
    EffectsConstants last_{};
    std::array<float,16> previousView_{};
    std::array<float,4> previousEye_{}, previousForward_{};
    std::uint64_t lastFrame_{};
};

class EffectsPass {
public:
    // Pictures: colour + roughness, normal + metallic, facing + surface, light that is there already
    static constexpr std::size_t kPictures = 4U;
    explicit EffectsPass(rhi::IDevice& device) noexcept : device_(&device), transport_(device) {}
    ~EffectsPass();
    EffectsPass(const EffectsPass&) = delete;
    EffectsPass& operator=(const EffectsPass&) = delete;

    [[nodiscard]] bool resize(std::uint32_t width, std::uint32_t height, std::string* error);
    void release_targets();
    [[nodiscard]] rhi::TextureHandle picture(std::size_t i) const noexcept { return pictures_[i]; }   // rests in RenderTarget
    static bool uses_transport(bool direct, bool indirect);
    [[nodiscard]] bool record(const EffectsFrame& frame, std::string* error);
    // Transport feature mask actually dispatched last record (0 = raster
    // effects), and history reservoir samples accepted (profile bit only).
    [[nodiscard]] unsigned transport_flags() const noexcept { return lastTransportFlags_; }
    [[nodiscard]] std::uint64_t transport_reuse_accepted() const noexcept {
        return transport_.reuse_accepted();
    }

private:
    rhi::IDevice* device_{};
    TransportPass transport_;
    rhi::BindGroupLayoutHandle layout_{};
    std::array<rhi::GraphicsPipelineHandle, 4> pipelines_{};   // plain, worn
    rhi::BufferHandle constants_{};
    rhi::BindGroupHandle group_{};
    std::array<rhi::TextureHandle, kPictures> pictures_{};
    std::array<rhi::TextureViewHandle, kPictures> views_{};
    std::uint32_t width_{}, height_{};
    unsigned lastTransportFlags_{};
};

} // namespace dve::player
