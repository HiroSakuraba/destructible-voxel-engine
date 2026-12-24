#pragma once
// Cuts triangles along a line where a field changes sign, so that two kinds of stone meet in a crisp edge.
#include "plant_builder.hpp"

namespace dve::vegetation {
// ---- Cutting triangles where a field changes sign -------------------------------------------------------------------
struct Corner { Float3 p, n, c; float u{}, v{}, l{}; };
inline Corner middle_of(const Corner& a, const Corner& b, float t) { const auto m = [t](float x, float y) { return x + (y - x) * t; }; return {a.p + (b.p - a.p) * t, a.n + (b.n - a.n) * t, a.c + (b.c - a.c) * t, m(a.u, b.u), m(a.v, b.v), m(a.l, b.l)}; }
using Three = std::array<Corner, 3>;
// Hands over the parts where the field is below 0 (true) and above. Large triangles are halved until they are as small as `fine`; `metres`: the field is a distance.
template <class Field, class Give> void split_by(const Three& t, const Field& field, float fine, bool metres, const Give& give, int depth = 0) {
    const std::array<float, 3> d{field(t[0].p), field(t[1].p), field(t[2].p)}; std::array<float, 3> e{}; int widest = 0; for (int i = 0; i < 3; ++i) { e[static_cast<std::size_t>(i)] = length3(t[static_cast<std::size_t>((i + 1) % 3)].p - t[static_cast<std::size_t>(i)].p); if (e[static_cast<std::size_t>(i)] > e[static_cast<std::size_t>(widest)]) widest = i; }
    const float longest = e[static_cast<std::size_t>(widest)]; const bool below = d[0] < 0.0F && d[1] < 0.0F && d[2] < 0.0F, above = d[0] >= 0.0F && d[1] >= 0.0F && d[2] >= 0.0F;
    if (metres && (below || above) && std::min({std::abs(d[0]), std::abs(d[1]), std::abs(d[2])}) > 1.1F * longest) { give(t, below); return; }
    if (longest > fine && depth < 18) { const auto i = static_cast<std::size_t>(widest), j = (i + 1U) % 3U, k = (i + 2U) % 3U; const Corner m = middle_of(t[i], t[j], 0.5F); split_by(Three{t[i], m, t[k]}, field, fine, metres, give, depth + 1); split_by(Three{m, t[j], t[k]}, field, fine, metres, give, depth + 1); return; }
    if (below || above) { give(t, below); return; }
    std::array<std::vector<Corner>, 2> side; for (std::size_t i = 0; i < 3U; ++i) {
        const Corner &a = t[i], &b = t[(i + 1U) % 3U]; const bool in = d[i] < 0.0F; side[in ? 0U : 1U].push_back(a); if (in == (d[(i + 1U) % 3U] < 0.0F)) continue;
        float low = 0.0F, high = 1.0F; for (int k = 0; k < 7; ++k) { const float m = 0.5F * (low + high); ((field(a.p + (b.p - a.p) * m) < 0.0F) == in ? low : high) = m; } const Corner m = middle_of(a, b, 0.5F * (low + high)); side[0].push_back(m); side[1].push_back(m);
    }
    for (std::size_t s = 0; s < 2U; ++s) for (std::size_t i = 2; i < side[s].size(); ++i) give(Three{side[s][0], side[s][i - 1U], side[s][i]}, s == 0U);
}
// Collects triangles for one material; corners at one place with one normal are kept once
struct Gather {
    Builder::Part& to; std::map<std::array<float, 6>, std::uint32_t> known;
    void add(const Three& t, float paint) { for (const Corner& c : t) { const Float3 n = unit3(c.n); const auto [it, fresh] = known.try_emplace({c.p.x, c.p.y, c.p.z, n.x, n.y, n.z}, static_cast<std::uint32_t>(to.vertices.size())); if (fresh) to.vertices.push_back({c.p.x, c.p.y, c.p.z, pack_normal(n), c.u, c.v, pack_color(c.c * paint, 0.0F), byte_of(std::clamp(c.l, 0.0F, 1.0F))}); to.indices.push_back(it->second); } }
};
// Flat faces of a convex solid given by planes n.x <= d
struct Face { Float3 n; std::vector<Float3> ring; };
inline std::vector<Face> faces_of(const std::vector<std::array<float, 4>>& planes, float big) {
    std::vector<Face> out; for (std::size_t i = 0; i < planes.size(); ++i) {
        const Float3 n{planes[i][0], planes[i][1], planes[i][2]}, u = unit3(cross3(n, std::abs(n.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0})), w = cross3(n, u); std::vector<Float3> ring; for (const auto& [a, b] : {std::pair{1.0F, 1.0F}, {-1.0F, 1.0F}, {-1.0F, -1.0F}, {1.0F, -1.0F}}) ring.push_back(n * planes[i][3] + u * (a * big) + w * (b * big));
        for (std::size_t j = 0; j < planes.size() && !ring.empty(); ++j) { if (i == j) continue; const Float3 m{planes[j][0], planes[j][1], planes[j][2]}; std::vector<Float3> cut; for (std::size_t k = 0; k < ring.size(); ++k) { const Float3 a = ring[k], b = ring[(k + 1U) % ring.size()]; const float da = dot3(m, a) - planes[j][3], db = dot3(m, b) - planes[j][3]; if (da <= 0.0F) cut.push_back(a); if ((da < 0.0F) != (db < 0.0F) && da != db) cut.push_back(a + (b - a) * (da / (da - db))); } ring = std::move(cut); }
        if (ring.size() >= 3U) out.push_back({n, std::move(ring)});
    }
    return out;
}
} // namespace dve::vegetation
