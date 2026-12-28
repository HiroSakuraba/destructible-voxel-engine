#pragma once

// Draws the clear crystals of solid graphs see-through in the Vulkan player (docs/SOLID_GRAPHS.md).
//
// split() takes a crystal object apart: what is opaque is drawn by the normal frame, the clear part there only casts
// shadows, and draw() adds it on top of the finished picture, following each view ray through the exact crystals.
// Objects without clear crystals never come here.

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "crystal_light_pass.hpp"
#include "dve/game_world.hpp"
#include "dve/render/cascaded_shadow_atlas.hpp"
#include "dve/render/environment_lighting_gpu.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/render/mesh_rhi_mirror.hpp"
#include "dve/rhi/device.hpp"

namespace dve::player {

class CrystalPass {
public:
    struct Mesh {
        CookedPolygonAsset asset;
        std::unique_ptr<render::MeshRhiMirror> mirror;
        std::vector<std::uint64_t> outdated; // content hashes this mesh had before, for the material tables
    };
    struct Split {
        Mesh opaque;                                // drawn as usual; may be empty
        Mesh caster;                                // the clear part, for shadows
        std::unique_ptr<VoxelObject> opaqueVoxels;  // voxel objects: without the clear crystals (for the light grid)
    };

    explicit CrystalPass(rhi::IDevice& device);
    // The crystal shader takes graphics drivers several seconds the first time it is used on a computer, so it is
    // compiled beside the game; until it is Ready the objects are drawn opaque. With `wait` the answer is waited
    // for here, so a driver that refuses a shader is learned of while opaque is still possible. `guide`: the
    // denoiser-guide shader is needed too.
    [[nodiscard]] rhi::PipelineBuildState prepare(bool wait, bool guide, const CrystalOptics& optics, std::string* error); // the shaders that these crystals need
    ~CrystalPass();
    CrystalPass(const CrystalPass&) = delete;
    CrystalPass& operator=(const CrystalPass&) = delete;

    void begin_frame();
    // Splits an object with see-through crystals and marks them for draw(). `cell` is its voxel edge in metres.
    [[nodiscard]] Split* split(const GameRenderObject& object, Float3 cell, const std::array<float, 16>& objectToWorld,
                               std::span<const VoxelMaterialDefinition> materials, std::string* error);
    [[nodiscard]] Split* find(GameObjectId id);
    [[nodiscard]] bool anything_to_draw() const noexcept;
    // The clear crystals of this frame that cast shadows: light goes through them
    [[nodiscard]] std::vector<CrystalLightSource> light_sources() const;

    struct Frame {
        rhi::TextureHandle color, depth;           // the finished frame: RenderTarget and DepthWrite, returned so
        rhi::TextureViewHandle colorView, depthView;
        std::uint32_t width{}, height{};
        std::span<const std::byte> liveConstants;  // LiveEnvironmentFrameConstants
        std::array<float, 16> viewProjection{}, inverseViewProjection{};
        Float3 camera{};
        float verticalFieldOfViewRadians{1.0F};
        const render::EnvironmentLightingGpuResources* lighting{};
        const render::CascadedShadowAtlasResources* shadows{};
        rhi::SamplerHandle sampler;                // nearest, clamped
        rhi::BufferHandle triangle;                // indices 0, 1, 2
        std::array<float, 4> band{}, bandMore{};   // common/other_light.hlsli
        std::array<float, 72> lamps{};
        std::array<float, 32> rings{};             // on water: FoliagePass::rings
        std::array<float, 12> blackLight{};        // common/black_light.hlsli
        bool guide{};                              // colours or directions for a denoiser instead of light
    };
    [[nodiscard]] bool draw(const Frame& frame, std::string* error);

    // Frees what was not drawn this frame; returns content hashes whose material tables can go.
    [[nodiscard]] std::vector<std::uint64_t> prune();
    void destroy_targets();
    [[nodiscard]] std::uint64_t triangles() const noexcept { return triangles_; }

private:
    struct Scene;
    struct Piece;
    struct Entry;
    struct Visible;

    [[nodiscard]] bool create(std::string* error);
    [[nodiscard]] bool ensure_targets(const Frame& frame, std::string* error);
    [[nodiscard]] std::shared_ptr<Scene> scene_for(const std::shared_ptr<const geo::SpecimenScene>& scene, std::string* error);
    [[nodiscard]] bool build_voxels(Entry& entry, const GameRenderObject& object, Float3 cell, std::span<const VoxelMaterialDefinition> materials, std::string* error);
    [[nodiscard]] bool build_polygons(Entry& entry, const CookedPolygonAsset& asset, std::string* error);
    [[nodiscard]] bool upload_pieces(Entry& entry, const CrystalOptics& optics, std::vector<std::vector<float>>& vertices, std::vector<std::vector<std::uint32_t>>& indices, std::string* error);
    [[nodiscard]] bool upload(Mesh& mesh, std::string* error);
    [[nodiscard]] rhi::BufferHandle store(const void* data, std::size_t bytes, rhi::BufferUsage usage, const char* name, std::string* error);
    void release(Entry& entry);
    void finish_last_frame();

    rhi::IDevice& device_;
    std::uint64_t frame_{};
    std::uint64_t triangles_{};
    std::unordered_map<GameObjectId, std::unique_ptr<Entry>> entries_;
    std::unordered_map<const geo::SpecimenScene*, std::weak_ptr<Scene>> scenes_;
    std::vector<Visible> visible_;
    std::vector<std::uint64_t> forgotten_;

    rhi::BindGroupLayoutHandle sceneLayout_, drawLayout_, copyLayout_;
    rhi::GraphicsPipelineHandle depthPipeline_, copyPipeline_, guidePipeline_;
    std::array<rhi::GraphicsPipelineHandle, 5> shadePipelines_; // by Shading in crystal_pass.cpp
    rhi::BufferHandle frameConstants_, drawConstants_, copyConstants_;
    rhi::TextureHandle behind_;
    rhi::TextureViewHandle behindView_;
    rhi::BindGroupHandle copyGroup_;
    std::uint32_t width_{}, height_{};
    std::vector<rhi::BindGroupHandle> transient_;
    rhi::FenceHandle fence_;
};

} // namespace dve::player
