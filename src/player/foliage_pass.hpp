#pragma once
// Draws a VegetationField with the live renderer: copies are culled and given a level of detail on the
// processor, cell by cell, and drawn instanced. Shaders: player_foliage_*.hlsl, common/foliage.hlsli.
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "dve/render/cascaded_shadow_map.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/rhi/device.hpp"
#include "dve/vegetation.hpp"

namespace dve::player {

struct FoliageView {
    Float3 position{}, forward{};
    std::array<float, 16> viewProjection{};  // column vectors one after another, depth 0..1
    float pixelsPerMeter{1.0F};              // that one metre covers at a distance of one metre
    double seconds{};
    std::uint32_t frame{};
    bool resolvedOverTime{};                 // edges may be dithered
    float wetness{}, rain{};                 // of the weather, where it is more than the field's own
};
struct FoliageStats { std::uint64_t copies{}, triangles{}, draws{}, shadowTriangles{}; double selectMilliseconds{}; };

// The levels of a plant that are drawn, finest first, and how many pixels tall it must be for each. Its far picture comes after them.
struct DrawnLevel { std::size_t level{}; float smallest{}; };
[[nodiscard]] std::vector<DrawnLevel> drawn_levels(const vegetation::PlantAsset& plant, bool film, float detail);
[[nodiscard]] float drawn_size(const vegetation::PlantAsset& plant) noexcept; // metres that those pixels are measured on

class FoliagePass final : public render::LiveExtraGeometry {
public:
    explicit FoliagePass(rhi::IDevice& device) noexcept : device_(&device) {}
    ~FoliagePass() override;
    FoliagePass(const FoliagePass&) = delete;
    FoliagePass& operator=(const FoliagePass&) = delete;

    // Uploads what is new and chooses what this frame draws. `plan` may be null (no shadows).
    [[nodiscard]] bool prepare(const vegetation::VegetationField& field, const FoliageView& view,
                               const render::CascadedShadowPlan* plan,
                               const render::LiveEnvironmentRendererResources& live,
                               const render::EnvironmentLightingGpuResources& lighting,
                               const render::CascadedShadowAtlasResources& atlas, std::string* error);

    // Shadows into other maps than those of prepare(), for record_shadow until end_pages()
    void select_pages(const vegetation::VegetationField& field, const render::CascadedShadowPlan& pages);
    void end_pages();

    [[nodiscard]] bool record_depth(rhi::IDevice&, rhi::CommandListHandle, rhi::BindGroupHandle, std::string*) override;
    [[nodiscard]] bool record_shadow(rhi::IDevice&, rhi::CommandListHandle, rhi::BindGroupHandle, rhi::BindGroupHandle,
                                     std::uint32_t, std::string*) override;
    [[nodiscard]] bool record_main(rhi::IDevice&, rhi::CommandListHandle, rhi::BindGroupHandle, rhi::BindGroupHandle,
                                   std::string*) override;
    // Rings that drops of caves make on still water just now: x, z, seconds since one fell, strength; the nearest eight, the rest zero
    [[nodiscard]] std::array<float, 32> rings(const vegetation::VegetationField& field, Float3 eye, double seconds) const;
    [[nodiscard]] const FoliageStats& stats() const noexcept { return stats_; }

private:
    struct Map { rhi::TextureHandle texture; rhi::TextureViewHandle view; };
    struct Material { std::array<Map, 4> maps; rhi::BufferHandle constants; rhi::BindGroupHandle group; };
    struct Level {
        rhi::BufferHandle vertices, indices, constants;
        std::array<rhi::BindGroupHandle, 2> groups;  // copies as stored; copies chosen this frame
        std::vector<vegetation::PlantDraw> draws;
        float smallest{}, largest{1.0e9F};           // pixels
        std::uint32_t triangles{};
        std::size_t vertexBytes{};
    };
    struct Plant {
        bool pictured{};                               // the last of the levels is the far picture
        std::vector<Level> levels;
        std::vector<Material> materials;
        std::int32_t drips{-1};                      // the level that draws falling drops
        bool always{};                               // in a cave: without rain too
        std::uint32_t firstInstance{};
        float size{1.0F}, reach{1.0F};
        std::vector<std::array<float, 2>> cellScales;  // smallest and largest copy
    };
    struct Draw { std::uint32_t plant{}, level{}, first{}, count{}; bool chosen{}; float distance{}; bool drops{}; };

    [[nodiscard]] bool upload(const vegetation::VegetationField& field, std::string* error);
    [[nodiscard]] bool make_pipelines(const render::LiveEnvironmentRendererResources& live,
                                      const render::EnvironmentLightingGpuResources& lighting,
                                      const render::CascadedShadowAtlasResources& atlas, std::string* error);
    [[nodiscard]] bool make_level_groups(std::string* error);
    [[nodiscard]] bool make_map(const vegetation::PlantMap* map, std::array<std::uint8_t, 4> plain, Map& out, std::string* error);
    [[nodiscard]] rhi::BufferHandle make_buffer(std::span<const std::byte> bytes, rhi::BufferUsage usage, const char* name, std::string* error);
    void select(const vegetation::VegetationField& field, const FoliageView& view, const render::CascadedShadowPlan* plan);
    [[nodiscard]] bool record(rhi::CommandListHandle commands, const std::vector<Draw>& draws, rhi::GraphicsPipelineHandle pipeline,
                              rhi::BindGroupHandle frameGroup, rhi::BindGroupHandle middleGroup, std::uint64_t& triangles, bool drops, std::string* error);
    void select_shadows(const vegetation::VegetationField& field, const render::CascadedShadowPlan& plan);
    void drop_pipelines() noexcept;
    void drop_field() noexcept;

    rhi::IDevice* device_;
    const vegetation::VegetationField* field_{};
    std::uint64_t revision_{};
    std::vector<Plant> plants_;
    rhi::BufferHandle instances_, chosenBuffer_, frameConstants_;
    std::size_t instanceBytes_{}, chosenCapacity_{};
    std::uint32_t chosenBase_{};
    std::vector<vegetation::PlantInstance> chosen_;
    std::vector<Draw> cameraDraws_;
    std::array<std::vector<Draw>, render::kMaximumShadowMaps> shadowDraws_, keptDraws_; bool paging_{};
    rhi::SamplerHandle sampler_, clampSampler_;
    rhi::BindGroupLayoutHandle plantLayout_, materialLayout_;
    rhi::GraphicsPipelineHandle dropPipeline_, depthPipeline_, mainPipeline_, shadowPipeline_;
    rhi::BindGroupLayoutHandle builtFrameLayout_, builtLightingLayout_;
    rhi::TextureViewHandle builtAtlas_;
    FoliageStats stats_;
};

} // namespace dve::player
