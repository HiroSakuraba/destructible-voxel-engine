#pragma once
// Stencil shadows: closed bodies of darkness behind the outlines of things as a light sees them. Counting them behind
// each pixel in a stencil buffer tells which pixels lie inside of one: perfectly sharp at every distance.
#include <cstdint>
#include <memory>
#include <vector>

#include "dve/render/shadow_triangles.hpp"

namespace dve::render {

// Which triangles share which edges; worked out once for a shape
struct ShadowEdges {
    struct Edge { std::uint32_t a{}, b{}; };          // corners that are welded where they touch
    std::vector<Edge> edges;
    std::vector<std::uint32_t> of;                    // three for each triangle: twice its edge, and 1 when it runs from b to a
    std::vector<Float3> corners;                      // welded
    std::vector<std::uint32_t> triangles;             // three welded corners each
    std::vector<std::uint8_t> skip;                   // leaves that are mostly holes, and triangles without area
    std::vector<std::uint32_t> welded;                // which of `corners` each corner of the shape became
};
[[nodiscard]] ShadowEdges find_shadow_edges(const ShadowShape& shape);
// The same edges in another pose of the same shape (ShadowShape::layout). False when corners that touched have come apart: then they have to be found again.
[[nodiscard]] bool bend_shadow_edges(const ShadowShape& shape, ShadowEdges& edges);

struct ShadowVolumeLight {
    bool far{true}; Float3 at{0, 1, 0};               // towards the sun, or where the lamp stands
    float floor{};                                    // sun: height at which the bodies may end
    float reach{100.0F};                              // sun: their greatest length; lamp: how far from it they end
    float gap{0.002F};                                // metres between a thing and its own body
};
struct ShadowVolumes {
    std::vector<Float3> corners; std::vector<std::uint32_t> indices;
    void clear() noexcept { corners.clear(); indices.clear(); }
};
// Adds the bodies of one thing, closed and all turned outwards. Solid things cast with the sides turned away from the
// light, which are dark already; thin ones with all of theirs.
void add_shadow_volumes(const ShadowShape& shape, const ShadowEdges& edges, const std::array<float, 12>& toWorld, const ShadowVolumeLight& light, ShadowVolumes& out);
// How many bodies hold the point, for tests and for places without a graphics card
[[nodiscard]] int shadow_volume_count(const ShadowVolumes& volumes, Float3 p) noexcept;

} // namespace dve::render
