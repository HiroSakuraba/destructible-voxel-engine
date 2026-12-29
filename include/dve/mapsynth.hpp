#pragma once

#include "dve/asset_cooker.hpp"
#include "dve/polygon_asset.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <array>
#include <functional>
#include <vector>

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

// Flora layers have roughness in albedo alpha and no displacement channel.
[[nodiscard]] std::optional<VoxelMaterialDefinition> import_mapsynth_flora(
    const std::filesystem::path& albedo, const std::filesystem::path& normal,
    float tileMeters, std::string* error = nullptr);

struct MapSynthReliefOptions {
    float depthMeters{0.02F};
    float toleranceMeters{0.0003F};
    std::filesystem::path masonryEdges;
    float edgeBandMeters{0.004F};
};

// Signed distance to a stone edge in the plane of the material, in metres.
[[nodiscard]] std::vector<float> read_mapsynth_edges(const std::filesystem::path& path,
                                                      std::uint32_t side);
// Near displaced tile, flat normal-mapped tile and a texture-free color proxy.
[[nodiscard]] std::array<CookedPolygonAsset,3> bake_mapsynth_lods(
    const VoxelMaterialDefinition& surface, const std::filesystem::path& displacement,
    const MapSynthReliefOptions& options);

// Replace one material slot using object-space metres, retaining the mesh,
// the slot's physical properties and all other material bindings.
[[nodiscard]] bool apply_mapsynth(CookedPolygonAsset& asset, std::size_t slot,
    const VoxelMaterialDefinition& surface, std::string* error = nullptr);

} // namespace dve
