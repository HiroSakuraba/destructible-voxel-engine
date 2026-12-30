#pragma once
#include "dve/ground_query.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "dve/polygon_asset.hpp"
#include "dve/types.hpp"

namespace dve::player {

struct StreamPlacement {
    std::uint64_t id{};
    const CookedPolygonAsset* prototype{};
    RigidTransform transform{};
    Float3 scale{1, 1, 1};
    Float3 tint{1, 1, 1};
    GroundCellKey support{};
};

struct StreamPlacements {
    std::map<std::string, CookedPolygonAsset> prototypes;
    std::vector<StreamPlacement> instances;
    StreamPlacements() = default;
    StreamPlacements(const StreamPlacements&) = delete;
    StreamPlacements& operator=(const StreamPlacements&) = delete;
};

// Resolve each prototype relative to the sidecar once, before the first draw.
bool load_stream_placements(const std::filesystem::path& path, StreamPlacements& out, std::string* error);

} // namespace dve::player
