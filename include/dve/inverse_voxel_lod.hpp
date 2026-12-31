#pragma once
#include "dve/asset_cooker.hpp"
#include <map>
#include <array>
#include <cstddef>
#include <cstdint>

namespace dve {
struct VoxelLodFit {
    CookedVoxelAsset proxy;
    std::size_t candidates{}, majority{}, bridges{}, selected{};
    std::size_t missingBefore{}, missingAfter{};
    explicit VoxelLodFit(std::uint64_t id) : proxy(id) {}
};
// A visual proxy at twice the voxel pitch. Never substitute it for the editable object.
VoxelLodFit fit_voxel_lod(const CookedVoxelAsset& source);

// Runtime variant fits a brick at a time. Cache actual materials as a deleted
// and re-created brick may have the same generation as its predecessor.
class VisualVoxelCache {
public:
    std::size_t update(const VoxelObject& source);
    const VoxelObject& proxy() const { return proxy_; }
private:
    std::uint64_t revision_{};
    std::map<BrickKey,std::array<MaterialId,kBrickVoxelCount>> snapshot_;
    VoxelObject proxy_{1};
};
}
