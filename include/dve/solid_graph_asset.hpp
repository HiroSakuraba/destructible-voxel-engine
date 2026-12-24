#pragma once

// Solid node graphs (.graph) as DVE assets. A graph is plain text that describes a rock, a mineral
// specimen, a wall or a whole piece of ground (see dve/geology/solid_graph.hpp and
// docs/SOLID_GRAPHS.md). Every graph can become voxels or polygons:
//
//   SolidGraphUse use{.node = "wall", .cellMeters = 0.02F};
//   SolidGraphCookResult r = cook_solid_graph(text, use, SolidGraphOutput::Voxels, objectId);
//   if (r) world.spawn_cooked_asset(std::move(*r.voxels), ...);
//
// Scenes name the file directly (object.extensions.graph, see dve/runtime_scene.hpp), scripts pass
// a source string to dve.spawn_asset, and saves store the same string:
//   scenes/wall.graph?as=polygon&node=wall&cell=0.02&dial.age=0.8
// The result depends only on the text and these settings, never on the number of threads.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dve/asset_cooker.hpp"
#include "dve/polygon_asset.hpp"

namespace dve {

enum class SolidGraphOutput : std::uint8_t { Voxels, Polygons };

// Which part of a graph to use and how finely.
struct SolidGraphUse {
    std::string node;        // empty: the last node in the file
    float cellMeters{};      // voxel edge or polygon cell, after `scale`; 0 = what the node suggests, or coarser to fit
    float scale{1.0F};       // enlarges the whole solid
    std::uint32_t colorDetail{}; // polygons: 0..3, splits triangles for sharper rock patterns (x4 each)
    std::vector<std::pair<std::string, float>> dials; // new values for Dial nodes of the graph
    bool operator==(const SolidGraphUse&) const = default;
};

struct SolidGraphSource {
    std::string path; // content path of the .graph file
    SolidGraphOutput output{SolidGraphOutput::Voxels};
    SolidGraphUse use;
    std::uint64_t objectId{1}; // of the cooked asset; saves check it
    bool operator==(const SolidGraphSource&) const = default;
};

struct SolidGraphCookResult {
    std::optional<CookedVoxelAsset> voxels;
    std::optional<CookedPolygonAsset> polygons;
    std::string error;
    [[nodiscard]] explicit operator bool() const noexcept { return voxels.has_value() || polygons.has_value(); }
};

// Largest work grid: beyond it a cook fails with a message that names a cell size that would fit.
inline constexpr std::uint64_t kMaximumSolidGraphVoxelCells = 64ULL * 1024ULL * 1024ULL;
inline constexpr std::uint64_t kMaximumSolidGraphPolygonCells = 16ULL * 1024ULL * 1024ULL;
inline constexpr std::size_t kMaximumSolidGraphTextBytes = 4U * 1024U * 1024U;

// Empty when the settings are usable, otherwise what is wrong with them.
[[nodiscard]] std::string solid_graph_use_error(const SolidGraphUse& use);

// threads = 0: all but one of the processor's threads. Never throws for bad graphs; see `error`.
[[nodiscard]] SolidGraphCookResult cook_solid_graph(
    std::string_view text, const SolidGraphUse& use, SolidGraphOutput output,
    std::uint64_t objectId = 1, unsigned threads = 0);

// True for "x.graph" and "x.graph?settings".
[[nodiscard]] bool is_solid_graph_source(std::string_view source) noexcept;
[[nodiscard]] std::string format_solid_graph_source(const SolidGraphSource& source);
[[nodiscard]] std::optional<SolidGraphSource> parse_solid_graph_source(
    std::string_view source, std::string* error = nullptr);
// Hash for saves. It also changes when a new DVE version makes different shapes from the same text.
[[nodiscard]] std::uint64_t solid_graph_content_hash(std::span<const std::byte> fileBytes) noexcept;

} // namespace dve
