#pragma once

#include "dve/asset_cooker.hpp"
#include "dve/polygon_asset.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <array>
#include <functional>

namespace dve {

struct MapSynthPreset {
    const char* label;
    const char* generator;
    const char* stem;
    float tileMeters;
};
inline constexpr std::array<MapSynthPreset,4> mapsynth_presets{{
    {"Rock face", "rock_face", "rock_face_04", 2.0F},
    {"Willow bark", "bark", "bark_willow", 1.0F},
    {"Forest floor", "forest_floor", "forrest_ground_01", 2.0F},
    {"Mud and leaves", "mud_leaves", "brown_mud_leaves_01", 2.0F}
}};

// Run the optional offline generator into a fresh directory.
[[nodiscard]] std::filesystem::path generate_mapsynth(
    std::size_t preset, unsigned size, std::uint64_t seed, const std::filesystem::path& destination,
    const std::function<bool()>& cancelled);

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
