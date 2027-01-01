#pragma once
#include "dve/render/live_environment_renderer.hpp"

namespace dve::player {
struct ClusterBudget {
    unsigned vertices{64}, triangles{64};
    bool operator==(const ClusterBudget&) const = default;
};
ClusterBudget cluster_budget(const CookedPolygonAsset& asset);
bool directx_clusters(const CookedPolygonAsset& asset, ClusterBudget budget, bool cones,
                      std::vector<std::vector<render::LiveMeshlet>>& parts, std::vector<std::uint32_t>& order);
}
