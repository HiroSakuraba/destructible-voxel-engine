#pragma once
// How much of the light around reaches a point of an object, from a coarse grid of what is solid.
#include "plant_builder.hpp"

#include "dve/geology/shape_builders.hpp"

namespace dve::vegetation {
// Builds many small pieces side by side; `give(Builder&, index)` adds one. They are joined in their order, whatever thread made them.
template <class Give> void in_blocks(Builder& b, std::size_t count, const Give& give, std::size_t each = 256U) {
    const std::size_t blocks = (count + each - 1U) / each; std::vector<Builder> made; made.reserve(blocks); for (std::size_t i = 0; i < blocks; ++i) made.emplace_back(b.parts.size());
    geo::build_detail::for_slices(static_cast<int>(blocks), 6U, [&](int k) { const auto from = static_cast<std::size_t>(k) * each; for (std::size_t i = from; i < std::min(count, from + each); ++i) give(made[static_cast<std::size_t>(k)], i); });
    for (const Builder& m : made) for (std::size_t p = 0; p < b.parts.size(); ++p) { auto& to = b.parts[p]; const auto first = static_cast<std::uint32_t>(to.vertices.size()); to.vertices.insert(to.vertices.end(), m.parts[p].vertices.begin(), m.parts[p].vertices.end()); for (const std::uint32_t i : m.parts[p].indices) to.indices.push_back(first + i); }
}
class OpenLight {
public:
    OpenLight(Float3 low, Float3 high, float g) : low_(low), g_(g), nx_(static_cast<int>((high.x - low.x) / g) + 1), ny_(static_cast<int>((high.y - low.y) / g) + 1), nz_(static_cast<int>((high.z - low.z) / g) + 1), full_(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_) * static_cast<std::size_t>(nz_)) {}
    template <class Solid> void fill(const Solid& solid) { geo::build_detail::for_slices(nz_, 6U, [&](int z) { for (int y = 0; y < ny_; ++y) for (int x = 0; x < nx_; ++x) if (solid(low_ + Float3{static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F, static_cast<float>(z) + 0.5F} * g_)) full_[id(x, y, z)] = 2U; }); }
    // A rod from the middle to both sides; what: 1 lets most light through, 2 none
    void rod(Float3 middle, Float3 axis, float half, float wide, std::uint8_t what) {
        if (wide <= 0.3F * g_) return; const int e = static_cast<int>(wide / g_);
        for (float t = -half; t <= half; t += 0.7F * g_) { const Float3 q = (middle + axis * t - low_) * (1.0F / g_); for (int z = -e; z <= e; ++z) for (int y = -e; y <= e; ++y) for (int x = -e; x <= e; ++x) { const int X = floor_int(q.x) + x, Y = floor_int(q.y) + y, Z = floor_int(q.z) + z; if (inside(X, Y, Z) && static_cast<float>(x * x + y * y + z * z) * g_ * g_ <= wide * wide) { auto& at = full_[id(X, Y, Z)]; at = std::max(at, what); } } }
    }
    [[nodiscard]] float at(Float3 p, Float3 n, float lift = 1.3F) const {
        float open = 0.0F, all = 0.0F; for (int k = 0; k < 28; ++k) {
            const float y = 1.0F - (static_cast<float>(k) + 0.5F) / 14.0F, a = 2.3999632F * static_cast<float>(k), w = std::sqrt(std::max(0.0F, 1.0F - y * y)); const Float3 way{w * std::cos(a), y, w * std::sin(a)}; const float facing = dot3(way, n); if (facing < 0.08F) continue; const float weight = facing * (0.5F + 0.5F * std::max(way.y, 0.0F)); all += weight; float through = 1.0F;
            for (float t = 1.7F; t < 34.0F && through > 0.05F; t *= 1.22F) { const Float3 q = (p + n * (lift * g_) + way * (t * g_) - low_) * (1.0F / g_); const int X = floor_int(q.x), Y = floor_int(q.y), Z = floor_int(q.z); if (!inside(X, Y, Z)) break; const std::uint8_t in = full_[id(X, Y, Z)]; through *= in == 2U ? 0.0F : in == 1U ? 0.88F : 1.0F; }
            open += weight * through;
        }
        return all > 0.0F ? 0.06F + 0.94F * open / all : 1.0F;
    }
private:
    Float3 low_{}; float g_{1}; int nx_{}, ny_{}, nz_{}; std::vector<std::uint8_t> full_;
    [[nodiscard]] bool inside(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < nx_ && y < ny_ && z < nz_; }
    [[nodiscard]] std::size_t id(int x, int y, int z) const { return static_cast<std::size_t>(x) + static_cast<std::size_t>(nx_) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny_) * static_cast<std::size_t>(z)); }
};
} // namespace dve::vegetation
