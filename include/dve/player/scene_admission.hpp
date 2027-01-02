#pragma once
#include "dve/game_ui.hpp"
#include "dve/game_world.hpp"
#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_set>

namespace dve::player {
// Admit a complete scene or report the exhausted budget before submitting uploads.
// Count each shared backing asset once, including optional LODs and RGBA8 mip chains.
 // This is authored-image bytes plus resident brick count only: voxel meshes,
 // material atlases, geometry/BLAS and render targets are budgeted elsewhere,
 // so passing admission does not bound total GPU residency.
inline bool admit_scene(std::span<const GameRenderObject> objects, const ui::GameSettings& settings,
                 std::string& error) {
    std::unordered_set<const CookedPolygonAsset*> meshes;
    std::unordered_set<const VoxelObject*> volumes;
    std::uint64_t bytes=0, bricks=0;
    const auto budget=std::uint64_t(settings.textureBudgetMiB)<<20;
    auto admit=[&](const CookedPolygonAsset* mesh) {
        if(!mesh || !meshes.insert(mesh).second) return true;
        for(const auto& image:mesh->images) {
            auto w=image.width, h=image.height;
            if(!w || !h) continue;
            for(;;) {
                if(std::uint64_t(w)*h>(budget-bytes)/4) {
                    error="scene exceeds texture budget of "+std::to_string(settings.textureBudgetMiB)
                        +" MiB at image "+image.name;
                    return false;
                }
                bytes+=std::uint64_t(w)*h*4;
                if(w==1 && h==1) break;
                w=std::max(1u,w/2); h=std::max(1u,h/2);
            }
        }
        return true;
    };
    for(const auto& object:objects) if(object.enabled) {
        if(object.voxels && volumes.insert(object.voxels).second) {
            bricks+=object.voxels->bricks().size();
            if(bricks>settings.brickBudget) {
                error="scene exceeds resident brick budget of "+std::to_string(settings.brickBudget)
                    +" at object "+std::to_string(object.id);
                return false;
            }
        }
        if(!admit(object.polygon)) return false;
        for(auto level:object.polygonLods) if(!admit(level.asset)) return false;
    }
    return true;
}

} // namespace dve::player
