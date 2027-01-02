#pragma once
#include <cstdlib>

namespace dve::player {
enum VirtualFeature : unsigned {
    PlanarLod=1, IncrementalBlas=2, VoxelPages=4, PicturePages=8,
    RayPages=16, WeatherCache=32, SharedBudget=64
};
// Configure once before renderer creation. SharedBudget enables all pools.
inline unsigned virtual_features() {
    static const unsigned features=[] {
        const char* mode=std::getenv("DVE_VIRTUAL");
        unsigned bits=mode ? static_cast<unsigned>(std::strtoul(mode,nullptr,0)) : 0U;
        if (bits & SharedBudget) bits|=VoxelPages|PicturePages|RayPages|WeatherCache;
        return bits;
    }();
    return features;
}
}
