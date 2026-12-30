#pragma once

// Deformable ground heightfield for snow, mud, sand, moss, and soft earth, adapted from
// GroundsJS (Apache-2.0). See third_party/groundsjs/NOTICE.md.
//
// Tracks base height, displaced deformation delta, wetness, rut/footprint masks, ridge/shoulder
// piling, compaction density, and travel direction on a regular grid with:
//   * footprint and swept-wheel stamps (depression + displaced side/outer rim; rim volume is approximate, not mass-conserving)
//   * exact diagonal-matched height + normal query (matching mesh triangle diagonal)
//   * tent-filtered mip reduction that preserves narrow wheel ruts (0.58 * peak retention)
//   * gradual weather recovery (snow fill / mud slump)

#include <cstddef>
#include <cstdint>
#include <vector>

#include "dve/types.hpp"

namespace dve {

enum class GroundMaterial : std::uint8_t {
    Snow,
    Mud,
    Sand,
    Moss,
    Earth,
};

struct GroundMaterialProfile {
    float maxDepthMeters{0.18F};     // deepest single imprint
    float rimRatio{0.42F};           // fraction of displaced volume piled around the rim
    float rimWidthScale{1.55F};      // outer rim radius relative to imprint radius
    float compactionGain{0.35F};     // density increase per pass (reduces later sinkage)
    float wetnessGain{0.25F};        // mud/slush sheen exposed in compressed bottoms
    float relaxationRate{0.02F};     // per-second recovery rate (slump / infill)
};

struct GroundQueryResult {
    float height{};
    Float3 normal{0.0F, 1.0F, 0.0F};
    float rut{};
    float ridge{};
    float footprint{};
    float wetness{};
    float density{};
    Float2 direction{};
};

struct DeformableGroundMip {
    std::uint32_t columns{};
    std::uint32_t rows{};
    float x0{};
    float z0{};
    float dx{};
    float dz{};
    std::vector<float> height;
    std::vector<float> rut;
    std::vector<float> wetness;
};

[[nodiscard]] GroundMaterialProfile ground_material_profile(GroundMaterial material) noexcept;

class DeformableGround {
public:
    DeformableGround(std::uint32_t columns, std::uint32_t rows,
                     float sizeX, float sizeZ,
                     float centerX = 0.0F, float centerZ = 0.0F,
                     GroundMaterial material = GroundMaterial::Snow);

    [[nodiscard]] std::uint32_t columns() const noexcept { return cols_; }
    [[nodiscard]] std::uint32_t rows() const noexcept { return rows_; }
    [[nodiscard]] float dx() const noexcept { return dx_; }
    [[nodiscard]] float dz() const noexcept { return dz_; }
    [[nodiscard]] float x0() const noexcept { return x0_; }
    [[nodiscard]] float z0() const noexcept { return z0_; }
    [[nodiscard]] GroundMaterial material() const noexcept { return material_; }
    [[nodiscard]] const GroundMaterialProfile& profile() const noexcept { return profile_; }

    void set_base_height(std::uint32_t i, std::uint32_t j, float h) noexcept;
    void set_wetness(std::uint32_t i, std::uint32_t j, float w) noexcept;
    void set_material(GroundMaterial material) noexcept;

    // Stamps an oriented elliptical footprint with displaced rim piling around the edge.
    void stamp_footprint(float worldX, float worldZ, float yawRadians,
                         float halfWidth, float halfLength, float pressure01 = 1.0F);

    // Stamps a swept wheel/skid track segment from (ax, az) to (bx, bz) with shoulder ridges.
    void stamp_wheel_segment(float ax, float az, float bx, float bz,
                             float wheelWidth, float pressure01 = 1.0F);

    // Gradually relaxes deformation (e.g. falling snow or soft mud slump) and optional wetness.
    void step_recovery(float dtSeconds, float infillRate = 0.0F) noexcept;

    // Exact triangle-diagonal height & normal query matching GroundsJS's mesh layout.
    [[nodiscard]] bool query(float worldX, float worldZ, GroundQueryResult& out) const noexcept;

    // Builds a tent-filtered reduced LOD level retaining narrow wheel-rut visibility (0.58 * peak).
    [[nodiscard]] DeformableGroundMip build_reduced_mip() const;

    // Packs RGBA8 imprint texture: R=normalX, G=normalZ, B=max(rut, footprint, 0.54*density), A=wetness.
    [[nodiscard]] std::vector<std::uint8_t> pack_imprint_rgba8() const;

private:
    [[nodiscard]] std::size_t idx(std::uint32_t i, std::uint32_t j) const noexcept {
        return static_cast<std::size_t>(j) * cols_ + i;
    }

    std::uint32_t cols_{};
    std::uint32_t rows_{};
    float x0_{};
    float z0_{};
    float dx_{1.0F};
    float dz_{1.0F};
    GroundMaterial material_{GroundMaterial::Snow};
    GroundMaterialProfile profile_{};

    std::vector<float> baseHeight_;
    std::vector<float> deltaHeight_;
    std::vector<float> wetness_;
    std::vector<float> rut_;
    std::vector<float> ridge_;
    std::vector<float> footprint_;
    std::vector<float> density_;
    std::vector<float> dirX_;
    std::vector<float> dirZ_;
};

} // namespace dve
