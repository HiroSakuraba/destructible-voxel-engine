#pragma once
#include "dve/asset_cooker.hpp"

namespace dve {
struct VoxelLodFit {
    CookedVoxelAsset proxy;
    std::size_t candidates{}, majority{}, bridges{}, selected{};
    std::size_t missingBefore{}, missingAfter{};
    explicit VoxelLodFit(std::uint64_t id) : proxy(id) {}
};
// A visual proxy at twice the voxel pitch. Never substitute it for the editable object.
VoxelLodFit fit_voxel_lod(const CookedVoxelAsset& source);
}
