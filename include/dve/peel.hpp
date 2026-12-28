#pragma once

#include "dve/polygon_asset.hpp"

#include <filesystem>
#include <optional>

namespace dve {

// One Peel export, either its color PNG with four siblings or a ZIP.
// A multi-surface ZIP needs an explicit stem.
[[nodiscard]] std::optional<VoxelMaterialDefinition> import_peel(
    const std::filesystem::path& path, float tileMeters, std::string* error = nullptr,
    std::string_view stem = {}, bool flipGreen = true);

// Peel's preview reverses tangent Y. Bake the correction only into a Peel GLB.
void convert_peel_normals(CookedPolygonAsset& asset);

[[nodiscard]] bool apply_peel(CookedPolygonAsset& asset, std::size_t slot,
    const VoxelMaterialDefinition& surface, std::string* error = nullptr);

} // namespace dve
