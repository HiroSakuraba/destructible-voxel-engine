#pragma once
// Stencil shadows (dve/render/shadow_volumes.hpp): perfectly sharp ones of the sun, the first lamp and a standing black
// light, cut from the triangles themselves. Its picture is read by the screen shadow pass.
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "dve/render/shadow_volumes.hpp"
#include "dve/rhi/device.hpp"
#include "shadow_scene.hpp"

namespace dve::player {

struct ExactShadowLight { bool on{}; Float3 at{}; float radius{}; };  // sun: towards it, radius the tangent of its own; lamps: where they stand, metres
struct ExactShadowLights { std::array<ExactShadowLight, 3> lights{}; }; // the sun, the first lamp, the black light

struct StencilShadowFrame {
    Float3 cameraPosition{}; float pixelsPerMeter{};   // of something one metre away
    std::span<const float> viewProjection;             // 16, by columns
    std::span<const render::LivePolygonDraw> draws;
    rhi::TextureHandle depth; rhi::TextureViewHandle depthView; // rests in DepthWrite
    rhi::SamplerHandle sampler; rhi::BufferHandle triangleIndices; std::uint32_t width{}, height{};
    ExactShadowLights lights;
};

class StencilShadowPass {
public:
    explicit StencilShadowPass(rhi::IDevice& device) : device_(&device) {}
    ~StencilShadowPass();
    StencilShadowPass(const StencilShadowPass&) = delete;
    StencilShadowPass& operator=(const StencilShadowPass&) = delete;
    [[nodiscard]] static bool supported(const rhi::IDevice& device);
    [[nodiscard]] bool record(const PlayerRenderView& view, const StencilShadowFrame& frame, std::string* error);
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return maskView_; } // red, green, blue: sun, lamp, black light
    [[nodiscard]] std::size_t triangles() const noexcept { return triangles_; }
    [[nodiscard]] std::size_t left_out() const noexcept { return leftOut_; } // things without a shadow: too many triangles nearer by
private:
    static constexpr std::size_t kFrames = 3U, kMostTriangles = 4'000'000U;
    struct Body { std::shared_ptr<const render::ShadowVolumes> volumes; std::uint64_t used{}; };
    struct Slot { rhi::BufferHandle corners, indices, constants; rhi::BindGroupHandle group; std::size_t cornerBytes{}, indexBytes{}; std::uint64_t key{}; std::array<std::array<std::uint32_t, 2>, 3> ranges{}; };
    void release_targets();
    [[nodiscard]] bool prepare(const StencilShadowFrame& frame, std::string* error);
    [[nodiscard]] std::shared_ptr<const render::ShadowEdges> edges(const std::shared_ptr<const render::ShadowShape>& shape);
    rhi::IDevice* device_{}; ShadowScene scene_; std::uint64_t call_{};
    std::map<std::uint64_t, std::pair<std::shared_ptr<render::ShadowEdges>, std::uint64_t>> bent_; // by layout: of the last pose, and its key in edges_
    std::map<std::uint64_t, std::pair<std::shared_ptr<const render::ShadowEdges>, std::uint64_t>> edges_; std::map<std::uint64_t, Body> bodies_;
    rhi::BindGroupLayoutHandle depthLayout_, volumeLayout_, markLayout_; rhi::GraphicsPipelineHandle depthPipeline_, volumePipeline_, markPipeline_;
    std::array<rhi::BufferHandle, 3> keeps_{}; std::array<rhi::BindGroupHandle, 3> marks_{}; rhi::BindGroupHandle depthGroup_; rhi::TextureViewHandle depthGroupFor_;
    rhi::TextureHandle depth_, mask_; rhi::TextureViewHandle maskView_; std::uint32_t width_{}, height_{};
    std::array<Slot, kFrames> slots_{}; std::size_t slot_{}, triangles_{}, leftOut_{};
};

} // namespace dve::player
