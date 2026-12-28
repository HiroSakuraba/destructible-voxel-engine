#include "dve/render/shadow_volumes.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_map>

namespace dve::render {
namespace {
Float3 minus(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 along(Float3 a, Float3 d, float s) noexcept { return {a.x + d.x * s, a.y + d.y * s, a.z + d.z * s}; }
Float3 crossed(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dotted(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 placed(const std::array<float, 12>& m, Float3 p) noexcept { return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]}; }
struct Place { std::int64_t x, y, z; bool operator==(const Place&) const = default; };
struct Hash { std::size_t operator()(const Place& p) const noexcept { return static_cast<std::size_t>(p.x * 73856093LL ^ p.y * 19349663LL ^ p.z * 83492791LL); } };
}

ShadowEdges find_shadow_edges(const ShadowShape& s) {
    ShadowEdges e; const std::size_t n = s.triangles(); const Float3 d = minus(s.high, s.low); const float grain = std::max(std::max({d.x, d.y, d.z}) * 1.0e-6F, 1.0e-7F);
    std::unordered_map<Place, std::uint32_t, Hash> places; places.reserve(s.corners.size()); std::vector<std::uint32_t> welded(s.corners.size());
    for (std::size_t i = 0; i < s.corners.size(); ++i) {
        const Float3 p = s.corners[i]; const auto [at, fresh] = places.try_emplace(Place{std::llround(static_cast<double>(p.x) / grain), std::llround(static_cast<double>(p.y) / grain), std::llround(static_cast<double>(p.z) / grain)}, static_cast<std::uint32_t>(e.corners.size()));
        if (fresh) e.corners.push_back(p);
        welded[i] = at->second;
    }
    std::unordered_map<std::uint64_t, std::uint32_t> known; known.reserve(n * 2U); e.of.assign(3U * n, 0U); e.triangles.resize(3U * n); e.skip.assign(n, 0U);
    for (std::size_t t = 0; t < n; ++t) {
        std::array<std::uint32_t, 3> c{}; for (std::size_t k = 0; k < 3U; ++k) e.triangles[3U * t + k] = c[k] = welded[s.indices[3U * t + k]];
        if (c[0] == c[1] || c[1] == c[2] || c[2] == c[0]) { e.skip[t] = 1U; continue; }
        if (!s.cut.empty() && s.cut[t] != 0U) { // a leaf counts as whole or not at all
            const auto& picture = s.pictures[s.cut[t] - 1U]; int there = 0; const auto& a = s.uvs[s.indices[3U * t]]; const auto& b = s.uvs[s.indices[3U * t + 1U]]; const auto& f = s.uvs[s.indices[3U * t + 2U]];
            for (int y = 0; y < 5; ++y) for (int x = 0; x + y < 5; ++x) { const float u = (static_cast<float>(x) + 0.33F) / 5.0F, v = (static_cast<float>(y) + 0.33F) / 5.0F, w = 1.0F - u - v; if (picture.solid(a[0] * w + b[0] * u + f[0] * v, a[1] * w + b[1] * u + f[1] * v)) ++there; }
            if (there < 5) { e.skip[t] = 1U; continue; } // of 15
        }
        for (std::size_t k = 0; k < 3U; ++k) {
            const std::uint32_t a = c[k], b = c[(k + 1U) % 3U]; const bool back = a > b; const std::uint64_t key = static_cast<std::uint64_t>(back ? b : a) << 32U | (back ? a : b);
            const auto [at, fresh] = known.try_emplace(key, static_cast<std::uint32_t>(e.edges.size())); if (fresh) e.edges.push_back({back ? b : a, back ? a : b});
            e.of[3U * t + k] = 2U * at->second + (back ? 1U : 0U);
        }
    }
    e.welded = std::move(welded); return e;
}

bool bend_shadow_edges(const ShadowShape& s, ShadowEdges& e) {
    if (e.welded.size() != s.corners.size()) return false;
    const Float3 d = minus(s.high, s.low); const float grain = std::max(std::max({d.x, d.y, d.z}) * 2.0e-6F, 2.0e-7F); std::vector<bool> placed(e.corners.size(), false);
    for (std::size_t i = 0; i < s.corners.size(); ++i) {
        const std::uint32_t w = e.welded[i]; const Float3 p = s.corners[i]; if (!placed[w]) { placed[w] = true; e.corners[w] = p; continue; }
        const Float3 o = minus(p, e.corners[w]); if (std::max({std::abs(o.x), std::abs(o.y), std::abs(o.z)}) > grain) return false;
    }
    return true;
}

void add_shadow_volumes(const ShadowShape& shape, const ShadowEdges& e, const std::array<float, 12>& m, const ShadowVolumeLight& light, ShadowVolumes& out) {
    const std::size_t n = e.triangles.size() / 3U; std::vector<Float3> at(e.corners.size()); for (std::size_t i = 0; i < at.size(); ++i) at[i] = placed(m, e.corners[i]);
    const Float3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]}; const bool mirrored = dotted(x, crossed(y, z)) < 0.0F;
    const float l = std::sqrt(std::max(dotted(light.at, light.at), 1.0e-20F)); const Float3 away{-light.at.x / l, -light.at.y / l, -light.at.z / l}; // of sunlight
    std::vector<std::int32_t> net(e.edges.size(), 0); std::vector<std::uint32_t> named(at.size(), 0U);
    const auto corner = [&](std::uint32_t i) { // the near one; the far one follows it
        if (named[i] != 0U) return named[i] - 1U;
        const Float3 p = at[i]; Float3 d = away; float far = light.reach;
        if (light.far) { if (d.y < -1.0e-4F) far = std::clamp((p.y - light.floor) / -d.y, 4.0F * light.gap, light.reach); }
        else { d = minus(p, light.at); const float r = std::max(std::sqrt(dotted(d, d)), 1.0e-5F); d = {d.x / r, d.y / r, d.z / r}; far = std::max(light.reach - r, 4.0F * light.gap); }
        named[i] = static_cast<std::uint32_t>(out.corners.size()) + 1U; out.corners.push_back(along(p, d, light.gap)); out.corners.push_back(along(p, d, far)); return named[i] - 1U;
    };
    for (std::size_t t = 0; t < n; ++t) {
        if (e.skip[t] != 0U) continue;
        const std::uint32_t a = e.triangles[3U * t], b = e.triangles[3U * t + 1U], c = e.triangles[3U * t + 2U]; const Float3 normal = crossed(minus(at[b], at[a]), minus(at[c], at[a])); float facing = light.far ? -dotted(normal, away) : dotted(normal, minus(light.at, at[a])); if (mirrored) facing = -facing;
        if (facing == 0.0F || (facing > 0.0F && !shape.thin)) continue;
        // Its far end is turned away from the light
        const bool turn = (facing > 0.0F) != mirrored; const std::uint32_t p = corner(a), q = corner(turn ? c : b), r = corner(turn ? b : c);
        out.indices.insert(out.indices.end(), {p + 1U, q + 1U, r + 1U, p, r, q});
        for (std::size_t k = 0; k < 3U; ++k) { const std::uint32_t o = e.of[3U * t + k]; net[o >> 1U] += ((o & 1U) != 0U) != turn ? -1 : 1; }
    }
    // Between two triangles that both cast there is no side
    for (std::size_t i = 0; i < net.size(); ++i) for (std::int32_t k = std::abs(net[i]); k > 0; --k) {
        const std::uint32_t a = corner(net[i] > 0 ? e.edges[i].a : e.edges[i].b), b = corner(net[i] > 0 ? e.edges[i].b : e.edges[i].a);
        out.indices.insert(out.indices.end(), {b + 1U, a + 1U, a, b + 1U, a, b});
    }
}

int shadow_volume_count(const ShadowVolumes& v, Float3 p) noexcept {
    int count = 0; const Float3 d{0.0123F, 1.0F, 0.0217F}; // out along some way: turned towards us means out of one
    for (std::size_t i = 0; i + 2U < v.indices.size(); i += 3U) {
        const Float3 a = v.corners[v.indices[i]], e1 = minus(v.corners[v.indices[i + 1U]], a), e2 = minus(v.corners[v.indices[i + 2U]], a), h = crossed(d, e2); const float det = dotted(e1, h); if (std::abs(det) < 1.0e-20F) continue;
        const Float3 s = minus(p, a); const float u = dotted(s, h) / det; if (u < 0.0F || u >= 1.0F) continue;
        const Float3 q = crossed(s, e1); const float w = dotted(d, q) / det; if (w < 0.0F || u + w >= 1.0F || dotted(e2, q) / det <= 0.0F) continue;
        count += det < 0.0F ? 1 : -1; // det < 0: the way runs with the normal, out of it
    }
    return count;
}

} // namespace dve::render
