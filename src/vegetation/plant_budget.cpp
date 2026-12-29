// Plants for games: about as many triangles as asked for (docs/VEGETATION.md, `most`).
#include "dve/vegetation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>
#include <unordered_map>

namespace dve::vegetation {
namespace {

std::uint64_t scramble(std::uint64_t h) { h ^= h >> 33U; h *= 0xFF51AFD7ED558CCDULL; h ^= h >> 33U; h *= 0xC4CEB9FE1A85EC53ULL; return h ^ (h >> 33U); }

// One thing that hangs together: a petal, a leaf, a length of a twig
struct Piece { std::vector<std::uint32_t> triangles; Float3 low{1.0e9F, 1.0e9F, 1.0e9F}, high{-1.0e9F, -1.0e9F, -1.0e9F}; };

std::vector<Piece> pieces(const PlantLevel& level, const PlantDraw& draw) {
    std::vector<std::uint32_t> parent(level.vertices.size()); std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&](std::uint32_t v) { while (parent[v] != v) { parent[v] = parent[parent[v]]; v = parent[v]; } return v; };
    const std::uint32_t* index = level.indices.data() + draw.firstIndex;
    for (std::uint32_t i = 0U; i + 2U < draw.indexCount; i += 3U) { const std::uint32_t a = root(index[i]); parent[root(index[i + 1U])] = a; parent[root(index[i + 2U])] = a; }
    std::vector<Piece> out; std::unordered_map<std::uint32_t, std::size_t> which;
    for (std::uint32_t i = 0U; i + 2U < draw.indexCount; i += 3U) {
        const auto [at, fresh] = which.try_emplace(root(index[i]), out.size()); if (fresh) out.emplace_back();
        Piece& p = out[at->second]; p.triangles.push_back(i);
        for (std::uint32_t k = 0U; k < 3U; ++k) { const PlantVertex& v = level.vertices[index[i + k]]; p.low = {std::min(p.low.x, v.x), std::min(p.low.y, v.y), std::min(p.low.z, v.z)}; p.high = {std::max(p.high.x, v.x), std::max(p.high.y, v.y), std::max(p.high.z, v.z)}; }
    }
    return out;
}

// The same level with about `most` triangles. Of leaves and petals, handfuls that lie together stay or go together, and those that
// stay grow so that the crown covers as much as before; of wood the thinnest twigs go.
PlantLevel lighter(const PlantAsset& plant, const PlantLevel& from, std::size_t most) {
    const std::size_t had = from.indices.size() / 3U; if (had <= most) return from;
    std::size_t solid = 0U; for (const PlantDraw& d : from.draws) if (!plant.materials[d.material].leaf) solid += d.indexCount / 3U;
    const std::size_t forWood = std::min(solid, std::max(most / 4U, static_cast<std::size_t>(static_cast<double>(most) * static_cast<double>(solid) / static_cast<double>(had))));
    const double leafShare = had > solid ? std::min(static_cast<double>(most - std::min(most, forWood)) / static_cast<double>(had - solid), 1.0) : 1.0, woodShare = solid > 0U ? static_cast<double>(forWood) / static_cast<double>(solid) : 1.0;
    const float grow = std::min(1.0F / std::sqrt(static_cast<float>(std::max(leafShare, 1.0e-4))), 5.0F), cell = 0.035F * std::clamp(plant.heightMeters / 4.0F, 0.25F, 2.0F);
    PlantLevel out; out.minimumPixels = from.minimumPixels; std::vector<std::uint32_t> place(from.vertices.size());
    for (const PlantDraw& draw : from.draws) {
        const auto parts = pieces(from, draw); const bool leaf = plant.materials[draw.material].leaf; std::vector<char> keep(parts.size(), 0); std::vector<Float3> middle(parts.size());
        if (leaf) {
            for (std::size_t i = 0U; i < parts.size(); ++i) {
                const Piece& p = parts[i]; const Float3 c{(p.low.x + p.high.x) * 0.5F, (p.low.y + p.high.y) * 0.5F, (p.low.z + p.high.z) * 0.5F}; std::uint64_t h = 17U;
                Float3 at{}; const float whole = std::max(cell, 0.0F);
                for (const auto& [v, to] : {std::pair{c.x, &at.x}, std::pair{c.y, &at.y}, std::pair{c.z, &at.z}}) { const float n = std::floor(v / whole); *to = (n + 0.5F) * whole; h = scramble(h * 31U + static_cast<std::uint64_t>(static_cast<std::int64_t>(n))); }
                keep[i] = static_cast<double>(h >> 11U) * 0x1.0p-53 < leafShare ? 1 : 0;
                const float widest = std::max({p.high.x - p.low.x, p.high.y - p.low.y, p.high.z - p.low.z}); middle[i] = widest > whole ? c : at; // a large leaf grows about itself, petals about their handful
            }
        } else {
            std::vector<std::size_t> order(parts.size()); std::iota(order.begin(), order.end(), std::size_t{0});
            const auto size = [&](std::size_t i) { const Piece& p = parts[i]; const float x = p.high.x - p.low.x, y = p.high.y - p.low.y, z = p.high.z - p.low.z; return x * x + y * y + z * z; };
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return size(a) > size(b); });
            std::size_t left = static_cast<std::size_t>(static_cast<double>(draw.indexCount / 3U) * woodShare);
            for (const std::size_t i : order) { const std::size_t n = parts[i].triangles.size(); if (i != order.front() && n > left) break; keep[i] = 1; left -= std::min(left, n); }
        }
        PlantDraw to; to.firstIndex = static_cast<std::uint32_t>(out.indices.size()); to.material = draw.material; std::fill(place.begin(), place.end(), std::numeric_limits<std::uint32_t>::max());
        for (std::size_t i = 0U; i < parts.size(); ++i) if (keep[i] != 0) for (const std::uint32_t t : parts[i].triangles) for (std::uint32_t k = 0U; k < 3U; ++k) {
            const std::uint32_t v = from.indices[draw.firstIndex + t + k];
            if (place[v] == std::numeric_limits<std::uint32_t>::max()) {
                place[v] = static_cast<std::uint32_t>(out.vertices.size()); PlantVertex moved = from.vertices[v];
                if (leaf) { moved.x = middle[i].x + (moved.x - middle[i].x) * grow; moved.y = middle[i].y + (moved.y - middle[i].y) * grow; moved.z = middle[i].z + (moved.z - middle[i].z) * grow; }
                out.vertices.push_back(moved);
            }
            out.indices.push_back(place[v]);
        }
        to.indexCount = static_cast<std::uint32_t>(out.indices.size()) - to.firstIndex; if (to.indexCount > 0U) out.draws.push_back(to);
    }
    return out;
}

} // namespace

void limit_plant(PlantAsset& plant, std::size_t most) {
    if (most == 0U || plant.levels.empty()) return;
    // A plant that covers fewer pixels needs fewer triangles: a third for each step away
    std::vector<PlantLevel> levels; std::size_t budget = most;
    for (std::size_t i = 0U; i < plant.levels.size(); ++i, budget = std::max<std::size_t>(budget / 3U, std::min<std::size_t>(most, 300U))) {
        std::size_t from = i; while (from + 1U < plant.levels.size() && plant.levels[from + 1U].indices.size() / 3U >= budget) ++from; // the coarsest that still has enough
        levels.push_back(lighter(plant, plant.levels[from], budget)); levels.back().minimumPixels = plant.levels[i].minimumPixels;
    }
    plant.levels = std::move(levels);
}

} // namespace dve::vegetation
