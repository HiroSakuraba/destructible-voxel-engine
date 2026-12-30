#pragma once

// Swept-tool continuous material removal (carving / milling / excavation) adapted from
// cutrail (Apache-2.0). See third_party/cutrail/NOTICE.md.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "dve/types.hpp"

namespace dve {

enum class CarvingToolKind : std::uint8_t {
    FlatEndMill,
    BallEndMill,
    BullNoseEndMill,
};

struct CarvingTool {
    CarvingToolKind kind{CarvingToolKind::BallEndMill};
    float radius{0.5F};
    float cornerRadius{0.15F}; // BullNoseEndMill only: 0 < cornerRadius <= radius
    float fluteLength{2.0F}; // reserved: not enforced (infinite flute)

    // Lowest cut height above the tool tip at radial distance `r` from the tool axis.
    // Returns false if `r > radius`.
    [[nodiscard]] bool profile_height(float r, float& heightAboveTip) const noexcept;
};

class CarvingStock {
public:
    CarvingStock(std::uint32_t sizeX, std::uint32_t sizeZ,
                 float worldSizeX, float worldSizeZ,
                 float initialHeight = 1.0F);

    [[nodiscard]] std::uint32_t size_x() const noexcept { return sx_; }
    [[nodiscard]] std::uint32_t size_z() const noexcept { return sz_; }
    [[nodiscard]] float dx() const noexcept { return dx_; }
    [[nodiscard]] float dz() const noexcept { return dz_; }
    // Out-of-range indices clamp to the edge cell.
    [[nodiscard]] float height_at(std::uint32_t x, std::uint32_t z) const noexcept {
        const std::uint32_t cx = x < sx_ ? x : sx_ - 1U;
        const std::uint32_t cz = z < sz_ ? z : sz_ - 1U;
        return heights_[static_cast<std::size_t>(cz) * sx_ + cx];
    }
    [[nodiscard]] double removed_volume() const noexcept { return removedVolume_; }

    // Sweeps a cutter tip linearly from `start` to `end` (Y-up) and removes material below the
    // tool profile. Returns the volume removed by this pass.
    double carve_segment(const CarvingTool& tool, Float3 start, Float3 end, std::uint32_t substeps = 16U);

private:
    std::uint32_t sx_{};
    std::uint32_t sz_{};
    float x0_{};
    float z0_{};
    float dx_{1.0F};
    float dz_{1.0F};
    std::vector<float> heights_;
    double removedVolume_{};
};

} // namespace dve
