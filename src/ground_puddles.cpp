// src/ground_puddles.cpp
// Puddles where the voxel surface really holds water. Priority-Flood (Barnes, Lehman & Mulla 2014):
// flood inward from every drain in order of height; each column's water surface is the lowest
// level at which water could leave it. Integer heights in voxels, ties broken by column index, so
// two machines agree exactly.
#include "dve/ground_fields.hpp"

#include <algorithm>
#include <functional>
#include <queue>
#include <utility>

namespace dve {

PuddleGrid build_puddle_grid(const GroundWorld& world, std::uint64_t objectId, Int3 corner, std::int32_t width,
                             std::int32_t depth, std::int32_t yLow, std::int32_t yHigh) {
    PuddleGrid g;
    g.width = std::max(width, 1); g.depth = std::max(depth, 1);
    g.top.assign(static_cast<std::size_t>(g.width) * static_cast<std::size_t>(g.depth), kPuddleVoid);
    for (std::int32_t z = 0; z < g.depth; ++z)
        for (std::int32_t x = 0; x < g.width; ++x)
            for (std::int32_t y = yHigh; y >= yLow; --y) // the first solid voxel from above is what rain reaches:
                if (world.material_at(objectId, Int3{corner.x + x, y, corner.z + z}) != kAirMaterial) { // a cave floor under
                    g.top[static_cast<std::size_t>(z) * static_cast<std::size_t>(g.width) + static_cast<std::size_t>(x)] = y + 1; // a roof never puddles
                    break;
                }
    return g;
}

PuddleBasins find_puddle_basins(const PuddleGrid& g) {
    const auto n = static_cast<std::uint32_t>(g.top.size());
    const auto w = static_cast<std::uint32_t>(g.width), d = static_cast<std::uint32_t>(g.depth);
    std::vector<std::int32_t> water(g.top);
    std::vector<std::uint8_t> closed(n, 0U);
    using Entry = std::pair<std::int32_t, std::uint32_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint32_t x = i % w, z = i / w;
        if (x == 0U || z == 0U || x + 1U == w || z + 1U == d || g.top[i] == kPuddleVoid) { closed[i] = 1U; open.emplace(g.top[i], i); }
    }
    while (!open.empty()) {
        const auto [level, i] = open.top();
        open.pop();
        const std::uint32_t x = i % w, z = i / w;
        const std::uint32_t next[4]{x > 0U ? i - 1U : n, x + 1U < w ? i + 1U : n, z > 0U ? i - w : n, z + 1U < d ? i + w : n};
        for (const std::uint32_t j : next) {
            if (j >= n || closed[j] != 0U) continue;
            closed[j] = 1U;
            water[j] = std::max(g.top[j], level);
            open.emplace(water[j], j);
        }
    }
    PuddleBasins b;
    b.label.assign(n, 0U);
    std::vector<std::uint32_t> stack;
    for (std::uint32_t i = 0; i < n; ++i) {
        if (b.label[i] != 0U || water[i] <= g.top[i]) continue;
        PuddleBasin basin{g.top[i], water[i], 0U, i};
        const auto id = static_cast<std::uint32_t>(b.basins.size() + 1U);
        stack.assign(1U, i);
        b.label[i] = id;
        while (!stack.empty()) {
            const std::uint32_t k = stack.back();
            stack.pop_back();
            ++basin.cells;
            if (g.top[k] < basin.bottom || (g.top[k] == basin.bottom && k < basin.lowest)) { basin.bottom = g.top[k]; basin.lowest = k; }
            const std::uint32_t x = k % w, z = k / w;
            const std::uint32_t next[4]{x > 0U ? k - 1U : n, x + 1U < w ? k + 1U : n, z > 0U ? k - w : n, z + 1U < d ? k + w : n};
            for (const std::uint32_t j : next)
                if (j < n && b.label[j] == 0U && water[j] > g.top[j] && water[j] == basin.spill) { b.label[j] = id; stack.push_back(j); }
        }
        b.basins.push_back(basin);
    }
    return b;
}

float puddle_depth_voxels(const PuddleGrid& g, const PuddleBasins& b, std::uint32_t column, float fill) noexcept {
    if (column >= b.label.size() || b.label[column] == 0U) return 0.0F;
    const PuddleBasin& basin = b.basins[b.label[column] - 1U];
    const float level = static_cast<float>(basin.bottom) + std::clamp(fill, 0.0F, 1.0F) * static_cast<float>(basin.spill - basin.bottom);
    return std::max(0.0F, level - static_cast<float>(g.top[column]));
}

} // namespace dve
