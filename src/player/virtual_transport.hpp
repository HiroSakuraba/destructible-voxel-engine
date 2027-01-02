#pragma once
#include "env_switch.hpp"

namespace dve::player {
enum VirtualFeature : unsigned {
    PlanarLod=1, IncrementalBlas=2, VoxelPages=4, PicturePages=8,
    RayPages=16, WeatherCache=32, SharedBudget=64
};
// Configure once before renderer creation. SharedBudget enables all pools.
// DVE_VIRTUAL is a decimal mask of the documented bits (plus the 128 audit
// bit); malformed values or unknown bits select no features.
inline unsigned virtual_features() {
    static const unsigned features=[] {
        const auto parsed=env_unsigned("DVE_VIRTUAL");
        unsigned bits=parsed && *parsed<=255UL ? static_cast<unsigned>(*parsed) : 0U;
        if (bits & SharedBudget) bits|=VoxelPages|PicturePages|RayPages|WeatherCache;
        return bits;
    }();
    return features;
}
}
