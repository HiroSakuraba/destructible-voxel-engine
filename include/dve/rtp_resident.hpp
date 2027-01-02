#pragma once
#include "dve/grid_fluid.hpp"
#include <array>
#include <filesystem>
#include <vector>

namespace dve::rtp {
// Host-owned emitter and boundary inputs only. The renderer owns evolving state.
struct ResidentInputs {
    std::filesystem::path shaders;
    GridFluidSettings grid{};
    std::vector<unsigned> solid;
    std::array<unsigned,32> apron{};
    bool motion{}, liquid{}, gas{};
    unsigned mask{};
    double seconds{};
    float dt{}, radius{}, turbulence{};
};
}
