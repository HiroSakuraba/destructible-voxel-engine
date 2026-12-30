#include "dve/material_carving.hpp"

#include <algorithm>
#include <cmath>

namespace dve {

bool CarvingTool::profile_height(float r, float& heightAboveTip) const noexcept {
    if (!(r >= 0.0F) || !(radius > 0.0F) || r > radius) return false;
    switch (kind) {
        case CarvingToolKind::FlatEndMill:
            heightAboveTip = 0.0F;
            return true;
        case CarvingToolKind::BallEndMill: {
            const float d = std::max(0.0F, radius * radius - r * r);
            heightAboveTip = radius - std::sqrt(d);
            return true;
        }
        case CarvingToolKind::BullNoseEndMill: {
            const float cr = std::clamp(cornerRadius, 0.0F, radius);
            const float inner = radius - cr;
            if (r <= inner || cr <= 1e-6F) {
                heightAboveTip = 0.0F;
                return true;
            }
            const float dr = r - inner;
            const float d = std::max(0.0F, cr * cr - dr * dr);
            heightAboveTip = cr - std::sqrt(d);
            return true;
        }
    }
    return false;
}

CarvingStock::CarvingStock(std::uint32_t sizeX, std::uint32_t sizeZ,
                           float worldSizeX, float worldSizeZ,
                           float initialHeight)
    : sx_(std::max(sizeX, 2U)),
      sz_(std::max(sizeZ, 2U)),
      x0_(-worldSizeX * 0.5F),
      z0_(-worldSizeZ * 0.5F),
      dx_(std::max(worldSizeX, 1e-4F) / static_cast<float>(sx_ - 1U)),
      dz_(std::max(worldSizeZ, 1e-4F) / static_cast<float>(sz_ - 1U)),
      heights_(static_cast<std::size_t>(sx_) * sz_, initialHeight) {}

double CarvingStock::carve_segment(const CarvingTool& tool, Float3 start, Float3 end, std::uint32_t substeps) {
    if (!std::isfinite(tool.radius) || !(tool.radius > 0.0F) ||
        !std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(start.z) ||
        !std::isfinite(end.x) || !std::isfinite(end.y) || !std::isfinite(end.z)) {
        return 0.0;
    }
    const float segLen = std::hypot(end.x - start.x, end.z - start.z);
    const std::uint32_t autoSteps = static_cast<std::uint32_t>(std::ceil(segLen / std::max(std::min(dx_, dz_) * 0.5F, 1e-4F)));
    const std::uint32_t steps = std::min(std::max({substeps, autoSteps, 1U}), 4096U);
    const double cellArea = static_cast<double>(dx_) * static_cast<double>(dz_);
    double removed = 0.0;

    for (std::uint32_t s = 0; s <= steps; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(steps);
        const float cx = start.x + (end.x - start.x) * t;
        const float cy = start.y + (end.y - start.y) * t;
        const float cz = start.z + (end.z - start.z) * t;

        const int i0 = std::max(0, static_cast<int>(std::floor((cx - tool.radius - x0_) / dx_)));
        const int i1 = std::min(static_cast<int>(sx_) - 1, static_cast<int>(std::ceil((cx + tool.radius - x0_) / dx_)));
        const int j0 = std::max(0, static_cast<int>(std::floor((cz - tool.radius - z0_) / dz_)));
        const int j1 = std::min(static_cast<int>(sz_) - 1, static_cast<int>(std::ceil((cz + tool.radius - z0_) / dz_)));

        for (int j = j0; j <= j1; ++j) {
            const float wz = z0_ + static_cast<float>(j) * dz_;
            for (int i = i0; i <= i1; ++i) {
                const float wx = x0_ + static_cast<float>(i) * dx_;
                const float r = std::hypot(wx - cx, wz - cz);
                float hOffset = 0.0F;
                if (!tool.profile_height(r, hOffset)) continue;
                const float cutY = cy + hOffset;
                float& cell = heights_[static_cast<std::size_t>(j) * sx_ + static_cast<std::uint32_t>(i)];
                if (cutY < cell) {
                    removed += static_cast<double>(cell - cutY) * cellArea;
                    cell = cutY;
                }
            }
        }
    }
    removedVolume_ += removed;
    return removed;
}

} // namespace dve
