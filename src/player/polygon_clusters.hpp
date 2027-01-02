#pragma once
#include <vector>

#include "dve/render/live_environment_renderer.hpp"

namespace dve::player {
struct ClusterBudget {
    unsigned vertices{64}, triangles{64};
    bool operator==(const ClusterBudget&) const = default;
};
ClusterBudget cluster_budget(const CookedPolygonAsset& asset);
// Contiguous index ranges of at most 64 triangles / 64 source vertices, one
// list per submesh. Submeshes GPU culling can never take (non-opaque,
// transmissive, displaced) and small submeshes get an empty list. False when
// nothing clustered. Bounds are object-space, for the cull shader's box test.
bool rigid_clusters(const CookedPolygonAsset& asset,
                    std::vector<std::vector<render::LiveMeshlet>>& parts);
bool directx_clusters(const CookedPolygonAsset& asset, ClusterBudget budget, bool cones,
                      std::vector<std::vector<render::LiveMeshlet>>& parts, std::vector<std::uint32_t>& order);
}
