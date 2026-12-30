#pragma once

// Automatic UV seam-cost scoring and bitboard hole-filling multi-rotation island packer
// adapted from foil (MIT). See third_party/foil/NOTICE.md.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "dve/types.hpp"

namespace dve {

struct UvEdgeCostInput {
    float length{1.0F};
    float signedDihedralDeg{0.0F}; // negative = concave crease, positive = convex
    float visibility01{1.0F};      // 0 = occluded/hidden, 1 = fully exposed
    bool isBoundary{false};
    bool isForcedSeam{false};
    bool isLockedInterior{false};
};

struct UvIslandInput {
    std::vector<Float2> uvs;
    std::vector<std::uint32_t> indices; // triangles (3 * triCount)
};

struct UvIslandPlacement {
    std::size_t islandIndex{};
    float rotationRad{};
    Float2 offset{}; // translation in [0, 1]^2 atlas space after scaling and rotation
    bool placed{false};
};

struct UvPackResult {
    std::vector<UvIslandPlacement> placements;
    float scale{1.0F};
    float utilization{}; // fraction of atlas pixels covered by packed islands
    bool allPlaced{false};
};

// Generates evenly distributed unit directions on the +Z hemisphere (golden angle spiral).
[[nodiscard]] std::vector<Float3> uv_fibonacci_hemisphere(std::uint32_t rayCount);

// Computes seam cut cost matching foil's crease + visibility weighting (lower = better cut).
[[nodiscard]] float compute_uv_cut_cost(const UvEdgeCostInput& edge) noexcept;

// Packs arbitrary polygonal/triangulated UV islands tightly into [0, 1]^2 using a 64-bit word
// bitboard rasterizer with hole-filling and multi-rotation search (1, 2, 4, or 8 angles).
[[nodiscard]] UvPackResult pack_uv_islands_bitboard(const std::vector<UvIslandInput>& islands,
                                                    std::uint32_t resolution = 256U,
                                                    std::uint32_t marginPx = 2U,
                                                    std::uint32_t rotationSteps = 4U);

} // namespace dve
