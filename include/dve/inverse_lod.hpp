#pragma once
#include <cstdint>
#include <span>

namespace dve {
struct AlphaFit {
    double before{}, after{}; // mean squared error after bilinear reconstruction
    unsigned improvedViews{};
};
// Adjust only alpha of the supplied half-size RGBA8 level. Horizontal atlas
// views are fitted independently with clamp-to-edge sampling within each.
AlphaFit fit_lod_alpha(std::span<const std::uint8_t> fine, unsigned width, unsigned height,
                       std::span<std::uint8_t> coarse, unsigned views = 1);
}
