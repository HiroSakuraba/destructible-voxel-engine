#pragma once

#include "dve/asset_cooker.hpp"
#include <array>

namespace dve {
inline constexpr std::array<const char*,4> scratch_styles{
    "Polishing swirls", "Brushed steel", "Cross scratches", "Heavy scuffs"
};

// A seamless, metric finish. The caller supplies the underlying material.
[[nodiscard]] VoxelMaterialDefinition make_scratch_finish(
    VoxelMaterialDefinition base, unsigned style, std::uint64_t seed, unsigned side = 1024);
} // namespace dve
