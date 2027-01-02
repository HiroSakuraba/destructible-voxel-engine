#pragma once
#include "dve/ground_query.hpp"
// What the graphics card needs to know about the scene beyond its triangles in the raster passes: a two-level
// bounding volume tree for exact rays, every surface's material, the lamps, decals, damage marks, height maps and
// voxel occupancy (traced displacement). Read by shaders/common/effects_scene.hlsli and surface_extras.hlsli.
//
// Two buffers of 16-byte rows: `frame` is rebuilt every frame and small; `bulk` holds trees, triangles, images and
// voxel grids, and changes only when an object's shape or its pictures do. All lengths are metres.
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/polygon_asset.hpp"

namespace dve::player {

using EffectsRow = std::array<std::uint32_t, 4>;

struct EffectsInstance {
    const CookedPolygonAsset* asset{};       // what the raster passes draw (voxel objects: their surface mesh)
    std::array<float, 16> objectToWorld{};
    const GameRenderObject* object{};        // the voxel object behind a surface mesh; null for polygons and crystals
    Float3 cellMeters{};                     // voxel objects
    std::uint64_t objectId{};
    bool visible{true};
    GroundCellKey support{};                      // false: only casts a shadow
};

struct EffectsSceneOptions {
    bool rays{};                             // trees, lamps and pictures for traced light
    bool meshlets{};                         // indexed polygon clusters
    bool lampTree{};
    bool hybrid{};                           // hierarchical voxel surface masks
    bool caustics{};
    std::uint32_t causticResolution{256};
    Float3 cameraPosition{};
    float footprintPerMeter{};               // size of a pixel one metre away
};

// Pixels whose first surface is glass, water or a mirror are followed by rays from the camera.
inline constexpr std::uint32_t kEffectsRowsPerSurface = 17U;

class EffectsScene {
public:
    [[nodiscard]] bool build(const PlayerRenderView& view, const RenderEnvironment& environment, std::span<const EffectsInstance> instances,
                             const EffectsSceneOptions& options, std::string* error);
    [[nodiscard]] const std::vector<EffectsRow>& frame() const noexcept { return frame_; }
    [[nodiscard]] const std::vector<EffectsRow>& bulk() const noexcept { return bulk_; }
    [[nodiscard]] std::uint64_t bulk_revision() const noexcept { return bulkRevision_; }
    // Rows before this one are the same as in the revision before, so only the rest needs sending.
    [[nodiscard]] std::size_t bulk_first_new() const noexcept { return bulkFirstNew_; }
    // Rows before bulk_first_new() that the last build changed: first, how many. Another pose lies where the last one lay.
    [[nodiscard]] std::span<const std::pair<std::size_t, std::size_t>> bulk_changed() const noexcept { return bent_; }
    // First surface record of instance i; add the submesh index.
    [[nodiscard]] std::uint32_t first_surface(std::size_t instance) const noexcept { return firstSurface_[instance]; }
    [[nodiscard]] std::uint32_t light_count() const noexcept { return lightCount_; }
    [[nodiscard]] bool lod_only() const noexcept { return lodOnly_; }
    [[nodiscard]] bool worn() const noexcept { return worn_; }   // some surface has scratches, flakes, ...
    [[nodiscard]] std::uint32_t meshlet_count() const noexcept {
        std::uint32_t total{};
        for (const auto& [key, tree] : trees_) total += tree.meshlets;
        return total;
    }

private:
    struct Tree {
        std::vector<EffectsRow> nodes, triangles, corners;
        Float3 low{}, high{};
        std::uint64_t used{};
        // Of a mesh that bends: the first index of every triangle that is in `corners`, and of those left out for having no area
        std::vector<std::uint32_t> kept, flat, vertexSources;
        std::uint32_t meshlets{};
    };
    // The poses of a mesh that bends, one for each copy that is shown. The next one takes over a tree that is free and only moves the boxes.
    struct Pose { std::vector<std::uint64_t> trees; std::uint64_t used{}; };
    static void pack_meshlets(Tree& tree, const CookedPolygonAsset& asset, bool bends, unsigned vertexLimit, unsigned faceLimit);
    [[nodiscard]] static bool bend(Tree& tree, const CookedPolygonAsset& asset);
    struct Pictures {      // of one material binding: row offsets into its own rows, then rebased
        std::vector<EffectsRow> rows;
        std::uint64_t used{};
    };
    struct Solid {         // two bits per voxel: 0 air, 1 plain, 2 carved by its height map
        std::vector<EffectsRow> rows;
        Int3 minimum{}, size{};
        std::uint64_t used{};
    };
    [[nodiscard]] const Tree& tree(const EffectsInstance& instance, std::uint64_t& key, bool hybrid, bool meshlets, unsigned lod, const EffectsSceneOptions& options);
    std::uint32_t picture(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height, std::uint64_t key, std::uint32_t most, bool heights,
                          std::uint32_t& packedSize);

    bool worn_{}, lodOnly_{};
    std::vector<std::uint64_t> lastSources_, lastTrees_;
    std::map<std::uint64_t, Tree> trees_;
    std::map<std::uint64_t, Pose> poses_;
    std::vector<std::pair<std::size_t, std::size_t>> bent_;   // rows of bulk_ written over in this build: first, how many
    std::map<std::uint64_t, Pictures> pictures_;
    std::map<std::uint64_t, Solid> solids_;
    std::vector<EffectsRow> frame_, bulk_;
    std::vector<std::uint32_t> firstSurface_;
    std::vector<std::uint64_t> layout_, wanted_;   // what this frame wants from bulk_, in order
    std::map<std::uint64_t, std::uint32_t> placed_;
    std::uint64_t bulkRevision_{1}, call_{};
    std::size_t bulkFirstNew_{}, bulkLimit_{};   // past the limit, rows nobody wants are cleared out
    std::uint32_t lightCount_{};
    std::vector<EffectsRow> causticRows_;
    std::uint32_t causticTriangles_{};
    std::uint64_t causticKey_{};
    float causticCell_{};
};

// True when a material needs a surface record: its look has parts that the shared material tables do not carry.
[[nodiscard]] bool material_needs_surface_record(const VoxelMaterialDefinition& material) noexcept;

} // namespace dve::player
