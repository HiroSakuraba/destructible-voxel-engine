#pragma once
// Polygons that follow the zero of a field: below 0 is solid.
#include <memory>

#include "plant_builder.hpp"

#include "dve/geology/shape_builders.hpp"

namespace dve::vegetation {
inline constexpr int kBlock = 4;

// The zero of a field as quads, one point in every cell that it crosses. Only blocks near it are looked at.
struct Skin { std::vector<Float3> at, n; std::vector<std::array<std::uint32_t, 4>> quads; };
template <class Field> Skin skin_of(Float3 low, Float3 high, float h, const Field& field) {
    constexpr int N = kBlock + 1; const auto blocks = [&](float a, float b) { return std::max(1, static_cast<int>(std::ceil((b - a) / (h * kBlock)))); }; const int bx = blocks(low.x, high.x), by = blocks(low.y, high.y), bz = blocks(low.z, high.z);
    struct Block { std::vector<float> d; std::vector<std::int32_t> id; std::vector<Float3> at, n; std::uint32_t first{}; }; std::vector<std::unique_ptr<Block>> all(static_cast<std::size_t>(bx) * static_cast<std::size_t>(by) * static_cast<std::size_t>(bz));
    const auto block = [&](int x, int y, int z) -> std::unique_ptr<Block>& { return all[static_cast<std::size_t>(x) + static_cast<std::size_t>(bx) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(by) * static_cast<std::size_t>(z))]; };
    const auto lattice = [](int x, int y, int z) { return static_cast<std::size_t>(x + N * (y + N * z)); }; const auto cell = [](int x, int y, int z) { return static_cast<std::size_t>(x + kBlock * (y + kBlock * z)); };
    const float side = h * kBlock, close = 1.4F * 0.5F * 1.7320508F * side + 0.04F, safe = 1.4F * 1.7320508F * side + 0.08F;
    const auto make = [&](int x, int y, int z) { // null where nothing crosses; points are reckoned from `low` in whole steps, so a point shared by blocks is the same point in each
        const Float3 corner = low + Float3{static_cast<float>(x * kBlock), static_cast<float>(y * kBlock), static_cast<float>(z * kBlock)} * h; auto b = std::make_unique<Block>(); b->d.resize(static_cast<std::size_t>(N * N * N)); bool in = false, out = false;
        for (int k = 0; k < N; ++k) for (int j = 0; j < N; ++j) for (int i = 0; i < N; ++i) { const float v = field(low + Float3{static_cast<float>(x * kBlock + i), static_cast<float>(y * kBlock + j), static_cast<float>(z * kBlock + k)} * h); b->d[lattice(i, j, k)] = v; (v < 0.0F ? in : out) = true; }
        if (!in || !out) return std::unique_ptr<Block>{}; b->id.assign(static_cast<std::size_t>(kBlock * kBlock * kBlock), -1);
        for (int k = 0; k < kBlock; ++k) for (int j = 0; j < kBlock; ++j) for (int i = 0; i < kBlock; ++i) {
            std::array<float, 8> v; int below = 0; for (int c = 0; c < 8; ++c) { v[static_cast<std::size_t>(c)] = b->d[lattice(i + (c & 1), j + (c >> 1 & 1), k + (c >> 2 & 1))]; below += v[static_cast<std::size_t>(c)] < 0.0F; } if (below == 0 || below == 8) continue;
            Float3 sum{}; float n = 0.0F; for (int c = 0; c < 8; ++c) for (int axis = 0; axis < 3; ++axis) { const int e = c | 1 << axis; if (e == c) continue; const float p = v[static_cast<std::size_t>(c)], q = v[static_cast<std::size_t>(e)]; if ((p < 0.0F) == (q < 0.0F)) continue; const float t = p / (p - q); Float3 m{static_cast<float>(c & 1), static_cast<float>(c >> 1 & 1), static_cast<float>(c >> 2 & 1)}; (axis == 0 ? m.x : axis == 1 ? m.y : m.z) = t; sum = sum + m; n += 1.0F; }
            b->id[cell(i, j, k)] = static_cast<std::int32_t>(b->at.size()); sum = sum * (1.0F / n); b->at.push_back(corner + (Float3{static_cast<float>(i), static_cast<float>(j), static_cast<float>(k)} + sum) * h);
            const auto across = [&](int axis) { const int step = 1 << axis; const std::array<float, 3> w{sum.x, sum.y, sum.z}; float d = 0.0F; for (int c = 0; c < 8; ++c) if ((c & step) == 0) { float share = 1.0F; for (int other = 0; other < 3; ++other) if (other != axis) share *= (c >> other & 1) != 0 ? w[static_cast<std::size_t>(other)] : 1.0F - w[static_cast<std::size_t>(other)]; d += share * (v[static_cast<std::size_t>(c | step)] - v[static_cast<std::size_t>(c)]); } return d; }; b->n.push_back(unit3({across(0), across(1), across(2)}));
        }
        return b; };
    std::vector<std::uint8_t> tried(all.size(), 0U); const auto index = [&](int x, int y, int z) { return static_cast<std::size_t>(x) + static_cast<std::size_t>(bx) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(by) * static_cast<std::size_t>(z)); };
    geo::build_detail::for_slices((bz + 1) / 2 * ((by + 1) / 2), 6U, [&](int row) { const int Z = row / ((by + 1) / 2) * 2, Y = row % ((by + 1) / 2) * 2; for (int X = 0; X < bx; X += 2) {
        if (std::abs(field(low + Float3{static_cast<float>(X + 1), static_cast<float>(Y + 1), static_cast<float>(Z + 1)} * side)) > safe) continue;
        for (int z = Z; z < std::min(Z + 2, bz); ++z) for (int y = Y; y < std::min(Y + 2, by); ++y) for (int x = X; x < std::min(X + 2, bx); ++x) if (std::abs(field(low + (Float3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)} + Float3{0.5F, 0.5F, 0.5F}) * side)) <= close) { block(x, y, z) = make(x, y, z); tried[index(x, y, z)] = 1U; } } });
    // Where the skin runs on into a block that was passed over, that one is needed too: every neighbour of a block
    // the skin crosses is looked at, since a cell can cross behind a face whose own points are all one side, and
    // the quads round an edge need the cells of the blocks that meet at that edge, corners included
    std::vector<std::array<int, 3>> look; for (int z = 0; z < bz; ++z) for (int y = 0; y < by; ++y) for (int x = 0; x < bx; ++x) if (block(x, y, z)) look.push_back({x, y, z});
    while (!look.empty()) {
        std::vector<std::array<int, 3>> more; for (const auto& q : look) { if (!block(q[0], q[1], q[2])) continue;
            for (int dz = -1; dz <= 1; ++dz) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) { const std::array<int, 3> to{q[0] + dx, q[1] + dy, q[2] + dz};
                if (to[0] < 0 || to[1] < 0 || to[2] < 0 || to[0] >= bx || to[1] >= by || to[2] >= bz || tried[index(to[0], to[1], to[2])] != 0U) continue;
                tried[index(to[0], to[1], to[2])] = 1U; more.push_back(to); } }
        geo::build_detail::for_slices(static_cast<int>(more.size()), more.size() > 64U ? 6U : 1U, [&](int i) { const auto& q = more[static_cast<std::size_t>(i)]; block(q[0], q[1], q[2]) = make(q[0], q[1], q[2]); }); look = std::move(more);
    }
    Skin out; for (auto& b : all) if (b) { b->first = static_cast<std::uint32_t>(out.at.size()); out.at.insert(out.at.end(), b->at.begin(), b->at.end()); out.n.insert(out.n.end(), b->n.begin(), b->n.end()); }
    const auto point = [&](int x, int y, int z) -> std::int64_t { if (x < 0 || y < 0 || z < 0) return -1; const auto& b = block(x / kBlock, y / kBlock, z / kBlock); if (!b) return -1; const std::int32_t i = b->id[cell(x % kBlock, y % kBlock, z % kBlock)]; return i < 0 ? -1 : static_cast<std::int64_t>(b->first) + i; };
    for (int z = 0; z < bz; ++z) for (int y = 0; y < by; ++y) for (int x = 0; x < bx; ++x) { const auto& b = block(x, y, z); if (!b) continue;
        for (int k = 0; k < kBlock; ++k) for (int j = 0; j < kBlock; ++j) for (int i = 0; i < kBlock; ++i) { const float here = b->d[lattice(i, j, k)]; const int X = x * kBlock + i, Y = y * kBlock + j, Z = z * kBlock + k;
            for (int axis = 0; axis < 3; ++axis) { const float there = b->d[lattice(i + (axis == 0), j + (axis == 1), k + (axis == 2))]; if ((here < 0.0F) == (there < 0.0F)) continue; const std::array<int, 3> u{axis == 1, axis == 2, axis == 0}, w{axis == 2, axis == 0, axis == 1};
                const std::array<std::int64_t, 4> q{point(X - u[0] - w[0], Y - u[1] - w[1], Z - u[2] - w[2]), point(X - w[0], Y - w[1], Z - w[2]), point(X, Y, Z), point(X - u[0], Y - u[1], Z - u[2])}; if (std::min({q[0], q[1], q[2], q[3]}) < 0) continue; std::array<std::uint32_t, 4> f{}; for (std::size_t c = 0; c < 4U; ++c) f[c] = static_cast<std::uint32_t>(q[here < 0.0F ? c : 3U - c]); out.quads.push_back(f); } } }
    return out;
}
} // namespace dve::vegetation
