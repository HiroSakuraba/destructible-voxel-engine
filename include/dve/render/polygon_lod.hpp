#pragma once

#include "dve/polygon_asset.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dve::render {

struct PolygonLodChoice {
    const CookedPolygonAsset* asset{};
    float threshold{-1.0F};
};

// The host supplies the full set of levels, including its highest detail.
// A previous choice is valid only while the same level is still available.
inline PolygonLodChoice choose_polygon_lod(const CookedPolygonAsset* base,
    std::span<const PolygonLodLevel> levels, float diameter,
    PolygonLodChoice previous = {}, float hysteresis = 0.1F) noexcept {
    PolygonLodChoice selected{base};
    PolygonLodChoice coarsest{nullptr, std::numeric_limits<float>::infinity()};
    bool previousAvailable = false;
    for (const auto& level : levels) {
        const float threshold = level.minimumProjectedDiameterPixels;
        if (!level.asset || !std::isfinite(threshold) || threshold < 0.0F) continue;
        if (threshold < coarsest.threshold) coarsest = {level.asset, threshold};
        if (diameter >= threshold && threshold >= selected.threshold) selected = {level.asset, threshold};
        if (level.asset == previous.asset && threshold == previous.threshold) previousAvailable = true;
    }
    if (selected.threshold < 0.0F && coarsest.asset) selected = coarsest;
    if (previousAvailable && previous.asset != selected.asset) {
        const bool finer = selected.threshold > previous.threshold;
        if ((finer && diameter < selected.threshold * (1.0F + hysteresis)) ||
            (!finer && diameter >= previous.threshold * (1.0F - hysteresis))) return previous;
    }
    return selected;
}
} // namespace dve::render
