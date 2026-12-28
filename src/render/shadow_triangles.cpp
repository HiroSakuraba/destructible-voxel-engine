#include "dve/render/shadow_triangles.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>

namespace dve::render {
namespace {
using Node = ShadowShape::Node;
Float3 minus(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 crossed(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dotted(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 lower(Float3 a, Float3 b) noexcept { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
Float3 upper(Float3 a, Float3 b) noexcept { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
float part(Float3 a, std::size_t k) noexcept { return k == 0U ? a.x : k == 1U ? a.y : a.z; }
constexpr float kHuge = 1.0e30F;
struct Box { Float3 low{kHuge, kHuge, kHuge}, high{-kHuge, -kHuge, -kHuge}; void add(const Box& b) noexcept { low = lower(low, b.low); high = upper(high, b.high); }
    [[nodiscard]] float side() const noexcept { const Float3 d = minus(high, low); return d.x < 0.0F ? 0.0F : d.x * d.y + d.y * d.z + d.z * d.x; } };
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }

// Binned surface area; leaves of at most `most` boxes
void grow_tree(std::vector<Node>& nodes, std::vector<std::uint32_t>& order, const std::vector<Box>& boxes, std::uint32_t most) {
    struct Work { std::uint32_t node, first, count; }; order.resize(boxes.size()); std::iota(order.begin(), order.end(), 0U); nodes.assign(1U, {}); if (boxes.empty()) return;
    nodes.reserve(boxes.size()); std::vector<Work> stack{{0U, 0U, static_cast<std::uint32_t>(boxes.size())}}; const auto middle = [&](std::uint32_t i, std::size_t k) { return 0.5F * (part(boxes[i].low, k) + part(boxes[i].high, k)); };
    while (!stack.empty()) {
        const Work w = stack.back(); stack.pop_back(); Box all, middles; const auto begin = order.begin() + w.first, end = begin + w.count;
        for (auto i = begin; i != end; ++i) { all.add(boxes[*i]); const Float3 m{middle(*i, 0U), middle(*i, 1U), middle(*i, 2U)}; middles.add({m, m}); }
        nodes[w.node] = {all.low, w.first, all.high, w.count}; if (w.count <= most) continue;
        std::size_t bestAxis = 3U; std::uint32_t bestCut = 0U; float best = kHuge; constexpr std::uint32_t kBins = 12U;
        for (std::size_t k = 0; k < 3U; ++k) {
            const float lo = part(middles.low, k), wide = part(middles.high, k) - lo; if (!(wide > 1.0e-9F)) continue;
            std::array<Box, kBins> bins; std::array<std::uint32_t, kBins> counts{};
            for (auto i = begin; i != end; ++i) { const auto b = std::min(static_cast<std::uint32_t>((middle(*i, k) - lo) / wide * kBins), kBins - 1U); bins[b].add(boxes[*i]); ++counts[b]; }
            std::array<float, kBins> right{}; Box r; std::uint32_t n = 0U; for (std::uint32_t b = kBins - 1U; b > 0U; --b) { r.add(bins[b]); n += counts[b]; right[b] = r.side() * static_cast<float>(n); }
            Box l; n = 0U; for (std::uint32_t b = 0; b + 1U < kBins; ++b) { l.add(bins[b]); n += counts[b]; if (n == 0U || n == w.count) continue; const float cost = l.side() * static_cast<float>(n) + right[b + 1U]; if (cost < best) { best = cost; bestAxis = k; bestCut = b; } }
        }
        std::uint32_t left = w.count / 2U;
        if (bestAxis < 3U) {
            const float lo = part(middles.low, bestAxis), wide = part(middles.high, bestAxis) - lo;
            left = static_cast<std::uint32_t>(std::partition(begin, end, [&](std::uint32_t i) { return std::min(static_cast<std::uint32_t>((middle(i, bestAxis) - lo) / wide * kBins), kBins - 1U) <= bestCut; }) - begin);
        }
        if (left == 0U || left == w.count) left = w.count / 2U;
        const auto child = static_cast<std::uint32_t>(nodes.size()); nodes.resize(nodes.size() + 2U); nodes[w.node].first = child; nodes[w.node].count = 0U;
        stack.push_back({child, w.first, left}); stack.push_back({child + 1U, w.first + left, w.count - left});
    }
}
Float3 inverse_of(Float3 d) noexcept { const auto one = [](float v) { return 1.0F / (std::abs(v) < 1.0e-12F ? (v < 0.0F ? -1.0e-12F : 1.0e-12F) : v); }; return {one(d.x), one(d.y), one(d.z)}; }
float entry(const Node& n, Float3 o, Float3 inv, float limit) noexcept {
    const float ax = (n.low.x - o.x) * inv.x, bx = (n.high.x - o.x) * inv.x, ay = (n.low.y - o.y) * inv.y, by = (n.high.y - o.y) * inv.y, az = (n.low.z - o.z) * inv.z, bz = (n.high.z - o.z) * inv.z;
    const float enter = std::max(std::max(std::min(ax, bx), std::min(ay, by)), std::max(std::min(az, bz), 0.0F)), leave = std::min(std::min(std::max(ax, bx), std::max(ay, by)), std::min(std::max(az, bz), limit));
    return enter <= leave * 1.0000004F ? enter : kHuge;
}
Float3 placed(const std::array<float, 12>& m, Float3 p) noexcept { return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]}; }
Float3 turned(const std::array<float, 12>& m, Float3 p) noexcept { return {m[0] * p.x + m[1] * p.y + m[2] * p.z, m[4] * p.x + m[5] * p.y + m[6] * p.z, m[8] * p.x + m[9] * p.y + m[10] * p.z}; }
std::array<float, 12> undone(const std::array<float, 12>& m) noexcept {
    const Float3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]}, t{m[3], m[7], m[11]}; const Float3 a = crossed(y, z), b = crossed(z, x), c = crossed(x, y); const float det = dotted(x, a);
    if (!(std::abs(det) > 1.0e-30F)) return {}; const float s = 1.0F / det;
    return {a.x * s, a.y * s, a.z * s, -dotted(a, t) * s, b.x * s, b.y * s, b.z * s, -dotted(b, t) * s, c.x * s, c.y * s, c.z * s, -dotted(c, t) * s};
}
} // namespace

bool ShadowPicture::solid(float u, float v) const noexcept {
    if (cover.empty() || width == 0U || height == 0U || cover.size() < static_cast<std::size_t>(width) * height || !std::isfinite(u + v)) return true;
    const auto x = std::min(static_cast<std::uint32_t>((u - std::floor(u)) * static_cast<float>(width)), width - 1U), y = std::min(static_cast<std::uint32_t>((v - std::floor(v)) * static_cast<float>(height)), height - 1U);
    return cover[static_cast<std::size_t>(y) * width + x] >= 128U;
}

bool finish_shadow_shape(ShadowShape& s) {
    const std::size_t n = s.triangles(); s.nodes.clear(); s.sides.clear(); if (n == 0U || s.corners.empty() || s.indices.size() % 3U != 0U || (!s.cut.empty() && (s.cut.size() != n || s.uvs.size() != s.corners.size()))) return false;
    for (const auto i : s.indices) if (i >= s.corners.size()) return false;
    for (const auto c : s.cut) if (c > s.pictures.size()) return false;
    for (const auto& p : s.pictures) if (!p.cover.empty() && (p.width == 0U || p.height == 0U || p.cover.size() != static_cast<std::size_t>(p.width) * p.height)) return false;
    std::vector<Box> boxes(n); Box all; std::uint64_t stamp = mix(n, s.thin ? 1U : 0U);
    for (std::size_t t = 0; t < n; ++t) {
        for (std::size_t k = 0; k < 3U; ++k) { const Float3 p = s.corners[s.indices[3U * t + k]]; if (!std::isfinite(p.x + p.y + p.z)) return false; boxes[t].add({p, p}); stamp = mix(stamp, static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(p.x)) << 32U | std::bit_cast<std::uint32_t>(p.y)); stamp = mix(stamp, std::bit_cast<std::uint32_t>(p.z)); }
        if (!s.cut.empty()) { stamp = mix(stamp, s.cut[t]); for (std::size_t k = 0; k < 3U; ++k) { const auto& uv = s.uvs[s.indices[3U * t + k]]; stamp = mix(stamp, static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(uv[0])) << 32U | std::bit_cast<std::uint32_t>(uv[1])); } }
        all.add(boxes[t]);
    }
    for (const auto& p : s.pictures) { stamp = mix(stamp, static_cast<std::uint64_t>(p.width) << 32U | p.height); std::uint64_t word = 0U; for (std::size_t i = 0; i < p.cover.size(); ++i) { word = word << 8U | p.cover[i]; if (i % 8U == 7U) stamp = mix(stamp, word); } stamp = mix(stamp, word ^ p.cover.size()); }
    s.low = all.low; s.high = all.high; s.stamp = stamp;
    std::vector<std::uint32_t> order; grow_tree(s.nodes, order, boxes, 4U); s.sides.resize(n);
    for (std::size_t i = 0; i < n; ++i) { const std::uint32_t t = order[i]; const Float3 a = s.corners[s.indices[3U * t]]; s.sides[i] = {a, minus(s.corners[s.indices[3U * t + 1U]], a), minus(s.corners[s.indices[3U * t + 2U]], a), t}; }
    return true;
}

namespace {
std::uint64_t pose_stamp(const ShadowShape& s) noexcept {
    std::uint64_t h = mix(s.layout, s.corners.size()); for (const Float3& p : s.corners) h = mix(mix(h, static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(p.x)) << 32U | std::bit_cast<std::uint32_t>(p.y)), std::bit_cast<std::uint32_t>(p.z));
    return h;
}
}

bool finish_bending_shape(ShadowShape& s) {
    if (!finish_shadow_shape(s)) return false;
    std::uint64_t h = mix(s.indices.size(), s.thin ? 3U : 2U); for (const std::uint32_t i : s.indices) h = mix(h, i);
    for (const std::uint8_t c : s.cut) h = mix(h, c);
    for (const auto& uv : s.uvs) h = mix(h, static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(uv[0])) << 32U | std::bit_cast<std::uint32_t>(uv[1]));
    for (const auto& p : s.pictures) { h = mix(h, static_cast<std::uint64_t>(p.width) << 32U | p.height); for (const std::uint8_t c : p.cover) h = mix(h, c); }
    s.layout = std::max<std::uint64_t>(h, 1U); s.stamp = pose_stamp(s); return true;
}

bool bend_shadow_shape(ShadowShape& s) {
    for (const Float3& p : s.corners) if (!std::isfinite(p.x + p.y + p.z)) return false;
    for (auto& side : s.sides) { const std::size_t t = 3U * static_cast<std::size_t>(side.which); const Float3 a = s.corners[s.indices[t]]; side.a = a; side.u = minus(s.corners[s.indices[t + 1U]], a); side.v = minus(s.corners[s.indices[t + 2U]], a); }
    for (std::size_t n = s.nodes.size(); n-- > 0U;) { // halves come after what they are halves of
        Node& node = s.nodes[n]; Box all;
        if (node.count == 0U) for (std::uint32_t k = 0; k < 2U; ++k) all.add({s.nodes[node.first + k].low, s.nodes[node.first + k].high});
        else for (std::uint32_t i = node.first; i < node.first + node.count; ++i) for (std::size_t k = 0; k < 3U; ++k) { const Float3 p = s.corners[s.indices[3U * static_cast<std::size_t>(s.sides[i].which) + k]]; all.add({p, p}); }
        node.low = all.low; node.high = all.high;
    }
    s.low = s.nodes[0].low; s.high = s.nodes[0].high; s.stamp = pose_stamp(s); return true;
}

ShadowTriangles::ShadowTriangles(std::vector<ShadowThing> things) : things_(std::move(things)) {
    std::erase_if(things_, [](const ShadowThing& t) { return t.shape == nullptr || t.shape->nodes.empty(); });
    std::vector<Box> boxes; Box all;
    for (const auto& t : things_) {
        Box b; for (int c = 0; c < 8; ++c) { const Float3 p = placed(t.toWorld, {(c & 1) != 0 ? t.shape->high.x : t.shape->low.x, (c & 2) != 0 ? t.shape->high.y : t.shape->low.y, (c & 4) != 0 ? t.shape->high.z : t.shape->low.z}); b.add({p, p}); }
        boxes.push_back(b); all.add(b); inverse_.push_back(undone(t.toWorld));
    }
    if (!boxes.empty()) { low = all.low; high = all.high; grow_tree(nodes_, order_, boxes, 1U); }
}

template <bool Any> bool ShadowTriangles::trace(Float3 from, Float3 direction, float reach, ShadowHit& hit) const noexcept {
    if (nodes_.empty()) return false;
    std::array<std::uint32_t, 64> outer{}; std::size_t depth = 1U; const Float3 inv = inverse_of(direction); float limit = reach; bool found = false;
    while (depth > 0U) {
        const Node& n = nodes_[outer[--depth]]; if (entry(n, from, inv, limit) >= kHuge) continue;
        if (n.count == 0U) {
            const float a = entry(nodes_[n.first], from, inv, limit), b = entry(nodes_[n.first + 1U], from, inv, limit); const bool swap = b < a; if (depth + 2U > outer.size()) continue;
            if (std::max(a, b) < kHuge) outer[depth++] = n.first + (swap ? 0U : 1U);
            if (std::min(a, b) < kHuge) outer[depth++] = n.first + (swap ? 1U : 0U);
            continue;
        }
        for (std::uint32_t k = 0; k < n.count; ++k) {
            const std::uint32_t which = order_[n.first + k]; const ShadowShape& s = *things_[which].shape; const Float3 o = placed(inverse_[which], from), d = turned(inverse_[which], direction), i = inverse_of(d);
            std::array<std::uint32_t, 64> stack; std::size_t deep = 1U; stack[0] = 0U;
            while (deep > 0U) {
                const Node& m = s.nodes[stack[--deep]]; if (entry(m, o, i, limit) >= kHuge) continue;
                if (m.count == 0U) {
                    const float a = entry(s.nodes[m.first], o, i, limit), b = entry(s.nodes[m.first + 1U], o, i, limit); const bool swap = b < a; if (deep + 2U > stack.size()) continue;
                    if (std::max(a, b) < kHuge) stack[deep++] = m.first + (swap ? 0U : 1U);
                    if (std::min(a, b) < kHuge) stack[deep++] = m.first + (swap ? 1U : 0U);
                    continue;
                }
                for (std::uint32_t j = 0; j < m.count; ++j) {
                    const ShadowShape::Side& side = s.sides[m.first + j]; const Float3 p = crossed(d, side.v); const float det = dotted(side.u, p); if (std::abs(det) < 1.0e-20F) continue;
                    const float one = 1.0F / det; const Float3 q = minus(o, side.a); const float u = dotted(q, p) * one; if (u < 0.0F || u > 1.0F) continue;
                    const Float3 r = crossed(q, side.u); const float v = dotted(d, r) * one; if (v < 0.0F || u + v > 1.0F) continue;
                    const float t = dotted(side.v, r) * one; if (!(t > 0.0F) || t >= limit) continue;
                    if (!s.cut.empty() && s.cut[side.which] != 0U) {
                        const auto& a = s.uvs[s.indices[3U * side.which]]; const auto& b = s.uvs[s.indices[3U * side.which + 1U]]; const auto& c = s.uvs[s.indices[3U * side.which + 2U]]; const float w = 1.0F - u - v;
                        if (!s.pictures[s.cut[side.which] - 1U].solid(a[0] * w + b[0] * u + c[0] * v, a[1] * w + b[1] * u + c[1] * v)) continue;
                    }
                    if constexpr (Any) return true;
                    limit = t; found = true; hit = {t, det < 0.0F && !s.thin, which, side.which};
                }
            }
        }
    }
    return found;
}
bool ShadowTriangles::blocked(Float3 from, Float3 direction, float reach) const noexcept { ShadowHit hit; return trace<true>(from, direction, reach, hit); }
bool ShadowTriangles::first(Float3 from, Float3 direction, float reach, ShadowHit& hit) const noexcept { return trace<false>(from, direction, reach, hit); }

} // namespace dve::render
