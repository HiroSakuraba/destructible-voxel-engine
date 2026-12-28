#pragma once

#include "dve/asset_cooker.hpp"
#include "dve/polygon_asset.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace dve {

// Physical tile sizes of the four built-in MapSynth generators.
[[nodiscard]] std::optional<float> mapsynth_tile_meters(const std::filesystem::path& diffuse);

// Pass the diffuse PNG so the resolution suffix and stem are unambiguous.
// The other three maps must be siblings from the same MapSynth export.
[[nodiscard]] std::optional<VoxelMaterialDefinition> import_mapsynth(
    const std::filesystem::path& diffuse, float tileMeters, std::string* error = nullptr);

// Replace one material slot using object-space metres, retaining the mesh,
// the slot's physical properties and all other material bindings.
[[nodiscard]] bool apply_mapsynth(CookedPolygonAsset& asset, std::size_t slot,
    const VoxelMaterialDefinition& surface, std::string* error = nullptr);

} // namespace dve
