#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace dve::manufacturing {

// Dense local workpiece. Coordinates are in cells, +Y is up. Zero is air.
// IDs 1..9 are stock, +9 matte, +18 polished. Finishing preserves substrate.
using Cell = std::uint8_t;
constexpr int materials = 9;
constexpr Cell bronze = 1, steel = 2, copper = 3, gold = 4, glass = 5, polymer = 6, silicon = 7, resist = 8, mold = 9;
constexpr Cell base(Cell id) {
    return id ? Cell(1 + (id - 1) % materials) : 0;
}

// Y,Z,X grid. Speed is distance per time unit, pitch is distance per cell.
// Nonzero source cells start at time 0. Zero speed blocks propagation.
// Unreachable cells (including blocked cells) retain positive infinity.
std::vector<float> arrival_times(unsigned side, std::span<const float> speed,
                                 std::span<const Cell> sources, float pitch=1.F);

struct Step {
    std::string_view process;
    unsigned layers{1};
    unsigned radius{1};    // flat end mill, cells
    Cell material{bronze}; // feedstock
    Cell target{};         // zero selects any substrate
    unsigned seed{1};
};
struct Change {
    unsigned added{}, removed{}, refinished{};
};

// The mask is a top projection in Z,X order. The workpiece uses Y,Z,X.
// Bath operations reach exterior air only. Throws on invalid inputs.
// The original volume remains intact if a step fails.
Change apply(std::vector<Cell> &volume, unsigned side, std::span<const Cell> mask, const Step &step);

} // namespace dve::manufacturing
