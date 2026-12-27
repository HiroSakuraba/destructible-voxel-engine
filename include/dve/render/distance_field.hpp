#pragma once
// Distances to the nearest surface on nested grids around the camera, for soft shadows that reach far without shadow
// maps. Polygons, voxels and plants go in alike, as points strewn over their surfaces. shaders/common/distance_field.hlsli
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "dve/types.hpp"

namespace dve::render {

struct SurfacePoint { float x{}, y{}, z{}, area{}; std::uint32_t normal{}, color{}; };  // normal: signed bytes; colour: as pack_surface_color
// Square roots of a linear colour in bytes, and 1 in the fourth for things lit from both sides, such as leaves
[[nodiscard]] std::uint32_t pack_surface_color(Float3 linear, bool thin = false) noexcept;
// Points over triangles, at most about `spacing` metres apart, each standing for its share of the surface.
[[nodiscard]] std::vector<SurfacePoint> strew_surface(std::size_t triangles, const std::function<std::array<Float3, 3>(std::size_t)>& triangle, float spacing, const std::function<std::uint32_t(std::size_t)>& color = {});

struct DistanceFieldSettings {
    std::uint32_t size{96};     // cells along each side of a grid
    std::uint32_t levels{4};    // grids, each `ratio` times as wide as the one inside it
    float cellMeters{0.1F};     // of the innermost
    float ratio{2.5F};
    float solid{0.35F};         // a cell is taken once the surface in it is this large against one of its sides
    bool surface{};             // keep colours and directions of the taken cells: for light probes
    [[nodiscard]] bool validate() const noexcept;
    [[nodiscard]] float cell(std::uint32_t level) const noexcept;
    friend bool operator==(const DistanceFieldSettings&, const DistanceFieldSettings&) = default;
};
// One thing in the scene. `points` has an entry for every level (the coarser may be sparser).
struct DistanceFieldItem {
    std::array<const std::vector<SurfacePoint>*, 8> points{};
    std::array<float, 12> toWorld{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // rows
    Float3 middle{}; float radius{};                                       // in the world
};
struct DistanceField {
    struct Level { Float3 origin{}; float cell{}; };
    static constexpr float kFarthestCells = 16.0F;  // what 255 stands for
    std::uint32_t size{};
    std::vector<Level> levels;
    std::vector<std::uint8_t> distance;             // level after level, x fastest, then y, then z
    std::vector<std::uint32_t> paint, facing;       // of the taken cells, as in SurfacePoint; empty unless asked for
    [[nodiscard]] bool empty() const noexcept { return distance.empty(); }
    struct Surface { bool found{}, thin{}; Float3 place{}, normal{0, 1, 0}, color{}; float cell{}; };
    // The first taken cell along a ray
    [[nodiscard]] Surface first_surface(Float3 from, Float3 direction, float reach) const noexcept;
    // Metres to the nearest surface by the finest grid that holds the point; a large number outside all of them.
    [[nodiscard]] float at(Float3 p) const noexcept;
    // 1 lit .. 0 dark: what a light of `spread` (tangent of its radius seen from here) sends along a ray; the twin of the shader.
    [[nodiscard]] float visibility(Float3 from, Float3 direction, float reach, float spread) const noexcept;
};
// Where the grids lie for a camera at `focus`; they move in steps, so that a small move changes nothing.
[[nodiscard]] std::vector<DistanceField::Level> place_distance_field(const DistanceFieldSettings& settings, Float3 focus);
[[nodiscard]] DistanceField build_distance_field(std::span<const DistanceFieldItem> items, const DistanceFieldSettings& settings, Float3 focus);

} // namespace dve::render
