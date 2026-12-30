#pragma once

// Procedural terrain erosion, drainage routing, thermal slumping, and bedded-strata carving
// adapted from cliffgen (MIT). See third_party/cliffgen/NOTICE.md.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dve {

struct TerrainHeightfield {
    std::uint32_t size{}; // square grid: size x size
    float cellMeters{1.0F};
    std::vector<float> heights;

    // Indices clamp to the edge cell; the field must be non-empty.
    [[nodiscard]] float at(std::uint32_t x, std::uint32_t z) const noexcept {
        const std::uint32_t cx = x < size ? x : size - 1U;
        const std::uint32_t cz = z < size ? z : size - 1U;
        return heights[static_cast<std::size_t>(cz) * size + cx];
    }
    [[nodiscard]] float& at(std::uint32_t x, std::uint32_t z) noexcept {
        const std::uint32_t cx = x < size ? x : size - 1U;
        const std::uint32_t cz = z < size ? z : size - 1U;
        return heights[static_cast<std::size_t>(cz) * size + cx];
    }
};

struct TerrainFlowResult {
    std::vector<std::uint32_t> order;    // drainage order (outlets first)
    std::vector<std::uint32_t> receiver; // downhill receiver index per cell
    std::vector<float> distance;         // distance to receiver (meters)
    std::vector<float> area;             // accumulated drainage area (m^2)
};

struct StreamPowerParams {
    std::uint32_t iterations{6};
    float dt{1.0F};
    float areaExponent{0.5F};
    float wearRate{0.02F};
    float upliftPerIter{0.0F};
    float jitter{0.15F};
    std::uint32_t seed{42U};
};

struct DropletErosionParams {
    std::uint32_t droplets{8000};
    std::uint32_t maxLife{48};
    float inertia{0.2F};
    float capacity{4.0F};
    float erodeRate{0.3F};
    float depositRate{0.3F};
    int brushRadius{2};
    std::uint64_t seed{0xC11FF6E0ULL};
};

struct BeddedStrataParams {
    float layerThicknessMeters{2.5F};
    float terraceStrength{0.45F}; // 0 = untouched, 1 = sharp stepped shelves
    float hardnessVariation{0.35F};
};

// Priority-flood depression fill + jittered steepest-descent receiver routing (Braun & Willett).
[[nodiscard]] TerrainFlowResult compute_terrain_flow(const TerrainHeightfield& field,
                                                     float jitter = 0.15F,
                                                     std::uint32_t seed = 42U);

// Implicit Braun & Willett stream-power erosion carving river gorges and ridges.
void erode_stream_power(TerrainHeightfield& field, const StreamPowerParams& params);

// Hydraulic particle-droplet erosion with inertia, carrying capacity, bilinear deposit, and brush.
void erode_droplets(TerrainHeightfield& field, const DropletErosionParams& params);

// Angle-of-repose thermal talus slumping (tanSlope = maximum stable dh/dx).
void slump_thermal(TerrainHeightfield& field, float maxSlope, std::uint32_t iterations);

// Shapes sedimentary rock ledges/cliffs by stepping elevation according to layer thickness.
void apply_bedded_strata(TerrainHeightfield& field, const BeddedStrataParams& params);

} // namespace dve
