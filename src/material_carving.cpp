#include "dve/material_carving.hpp"

#include <algorithm>
#include <cmath>

namespace dve {
namespace {
int clamp_index(double value, int hi) noexcept {
    if (!(value > 0.0)) return 0;
    if (value >= static_cast<double>(hi)) return hi;
    return static_cast<int>(value);
}
float finite_or(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
} // namespace

bool CarvingTool::profile_height(float r, float& heightAboveTip) const noexcept {
    if (!(r >= 0.0F) || !(radius > 0.0F) || r > radius) return false;
    switch (kind) {
        case CarvingToolKind::FlatEndMill:
            heightAboveTip = 0.0F;
            return true;
        case CarvingToolKind::BallEndMill: {
            const double d = std::max(0.0, static_cast<double>(radius) * radius -
                                           static_cast<double>(r) * r);
            heightAboveTip = static_cast<float>(std::clamp(
                static_cast<double>(radius) - std::sqrt(d), 0.0, static_cast<double>(radius)));
            return true;
        }
        case CarvingToolKind::BullNoseEndMill: {
            const float cr = std::isfinite(cornerRadius) ? std::clamp(cornerRadius, 0.0F, radius) : 0.0F;
            const float inner = radius - cr;
            if (r <= inner || cr <= 1e-6F) {
                heightAboveTip = 0.0F;
                return true;
            }
            const double dr = static_cast<double>(r) - inner;
            const double d = std::max(0.0, static_cast<double>(cr) * cr - dr * dr);
            heightAboveTip = static_cast<float>(std::clamp(
                static_cast<double>(cr) - std::sqrt(d), 0.0, static_cast<double>(cr)));
            return true;
        }
    }
    return false;
}

CarvingStock::CarvingStock(std::uint32_t sizeX, std::uint32_t sizeZ,
                           float worldSizeX, float worldSizeZ,
                           float initialHeight)
    : sx_(std::clamp(sizeX, 2U, 4096U)),
      sz_(std::clamp(sizeZ, 2U, 4096U)),
      x0_(-std::max(finite_or(worldSizeX, 1.0F), 1e-4F) * 0.5F),
      z0_(-std::max(finite_or(worldSizeZ, 1.0F), 1e-4F) * 0.5F),
      dx_(std::max(finite_or(worldSizeX, 1.0F), 1e-4F) / static_cast<float>(sx_ - 1U)),
      dz_(std::max(finite_or(worldSizeZ, 1.0F), 1e-4F) / static_cast<float>(sz_ - 1U)),
      heights_(static_cast<std::size_t>(sx_) * sz_, finite_or(initialHeight, 0.0F)) {}

double CarvingStock::carve_segment(const CarvingTool& tool, Float3 start, Float3 end, std::uint32_t substeps) {
    if (!std::isfinite(tool.radius) || !(tool.radius > 0.0F) ||
        !std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(start.z) ||
        !std::isfinite(end.x) || !std::isfinite(end.y) || !std::isfinite(end.z)) {
        return 0.0;
    }
    const double segLen = std::hypot(static_cast<double>(end.x) - start.x,
                                     static_cast<double>(end.z) - start.z);
    const double autoStepsD = std::ceil(segLen / std::max(std::min(dx_, dz_) * 0.5F, 1e-4F));
    const std::uint32_t autoSteps = static_cast<std::uint32_t>(std::clamp(autoStepsD, 0.0, 4096.0));
    const std::uint32_t steps = std::min(std::max({substeps, autoSteps, 1U}), 4096U);
    const double cellArea = static_cast<double>(dx_) * static_cast<double>(dz_);
    double removed = 0.0;

    for (std::uint32_t s = 0; s <= steps; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(steps);
        const float cx = start.x + (end.x - start.x) * t;
        const float cy = start.y + (end.y - start.y) * t;
        const float cz = start.z + (end.z - start.z) * t;

        const int i0 = clamp_index(std::floor((static_cast<double>(cx) - tool.radius - x0_) / dx_), static_cast<int>(sx_) - 1);
        const int i1 = clamp_index(std::ceil((static_cast<double>(cx) + tool.radius - x0_) / dx_), static_cast<int>(sx_) - 1);
        const int j0 = clamp_index(std::floor((static_cast<double>(cz) - tool.radius - z0_) / dz_), static_cast<int>(sz_) - 1);
        const int j1 = clamp_index(std::ceil((static_cast<double>(cz) + tool.radius - z0_) / dz_), static_cast<int>(sz_) - 1);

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
