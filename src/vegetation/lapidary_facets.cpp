#include "dve/lapidary_facets.hpp"

#include <algorithm>
#include <cmath>

namespace dve::lapidary {
namespace {
using geo::Vec3;
constexpr float kDegrees = 0.017453293F;
// Height of a facet through the point `out` from the axis (in the facet's own direction) and `up` above the rim's lower edge
float through(float angle, float out, float up) { const float a = std::abs(angle) * kDegrees; return std::sin(a) * out + (angle < 0.0F ? -std::cos(a) : std::cos(a)) * up; }
// How high that facet lies at `out`
float level(float angle, float height, float out) { const float a = std::abs(angle) * kDegrees; return (height - std::sin(a) * out) / (angle < 0.0F ? -std::cos(a) : std::cos(a)); }
float volume_of(const geo::GemWorkpiece& g) {
    const float wide = std::max({g.reach({1, 0, 0}), g.reach({-1, 0, 0}), g.reach({0, 0, 1}), g.reach({0, 0, -1})}); constexpr int n = 56; const float step = 2.0F * wide / n; double sum = 0.0;
    for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) { float top = 1.0e9F, low = -1.0e9F; const float x = -wide + (static_cast<float>(i) + 0.5F) * step, z = -wide + (static_cast<float>(j) + 0.5F) * step; bool in = true;
        for (const auto& f : g.form()) { const float left = f.d - f.n.x * x - f.n.z * z; if (f.n.y > 1.0e-4F) top = std::min(top, left / f.n.y); else if (f.n.y < -1.0e-4F) low = std::max(low, left / f.n.y); else in = in && left >= 0.0F; } if (in && top > low) sum += static_cast<double>(top - low); }
    return static_cast<float>(sum) * step * step;
}
} // namespace

Sheet make_sheet(int which, float index) {
    const auto best = geo::gem_angles(index); const float down = best[1], up = best[0] - 4.0F, wide = 1.0F / std::cos(11.25F * kDegrees), rim = 0.07F; Sheet s{}; auto& r = s.rounds;
    const auto add = [&](const char* name, float angle, float start, int count, float out, float lift, bool frosted = false) { r.push_back({name, angle, start, count, through(angle, out, lift), frosted}); return r.back().height; };
    if (which == 0) {
        s.name = "round brilliant"; s.about = "57 facets, the classic";
        add("pavilion mains", -down, 0, 8, wide, 0.0F); add("rim", 90.0F, 3, 16, 1.0F, 0.0F); add("pavilion breaks", -(down + 1.9F), 3, 16, 1.0F, 0.0F);
        const float mains = add("crown mains", up, 0, 8, wide, rim), breaks = up + 5.5F; add("crown breaks", breaks, 3, 16, 1.0F, rim);
        // The stars run from the corner where mains and breaks meet to the edge of the table
        const float table = 0.56F, high = level(up, mains, table), c1 = std::cos(11.25F * kDegrees), c2 = std::cos(22.5F * kDegrees), a = up * kDegrees, b = breaks * kDegrees;
        const float ta = std::tan(a) * c2, tb = std::tan(b) * c1, ya = mains / std::cos(a), yb = through(breaks, 1.0F, rim) / std::cos(b), out = (yb - ya) / (tb - ta), y = ya - ta * out, star = std::atan2(high - y, out - table * c2) / kDegrees;
        add("stars", star, 6, 8, table * c2, high); add("table", 0.0F, 0, 1, 0.0F, high);
    } else if (which == 1) { // after a large amethyst with frosted facets round its point and a domed crown without a table
        s.name = "frosted star"; s.about = "ground facets round the point draw a star; no table, or it would be gone";
        const float mains = add("pavilion mains", -down, 0, 8, wide, 0.0F); add("rim", 90.0F, 3, 16, 1.0F, 0.0F); add("pavilion breaks", -(down + 1.9F), 3, 16, 1.0F, 0.0F);
        const float in = 0.34F, at = level(-down, mains, in); add("point, frosted", -(down - 9.0F), 6, 8, in * std::cos(22.5F * kDegrees), at, true);
        const float first = add("crown breaks", up + 9.0F, 3, 16, 1.0F, rim), second = add("crown mains", up - 3.0F, 0, 8, 0.80F, level(up + 9.0F, first, 0.80F)); add("crown top", 17.0F, 6, 8, 0.44F, level(up - 3.0F, second, 0.44F));
    } else {
        s.name = "eight-sided step"; s.about = "long steps like stairs; shows colour more than sparkle";
        float h = add("pavilion, first step", -(down + 13.0F), 0, 8, 1.0F, 0.0F); add("rim", 90.0F, 0, 8, 1.0F, 0.0F); h = add("pavilion, second step", -(down + 6.0F), 0, 8, 0.74F, level(-(down + 13.0F), h, 0.74F)); add("pavilion, third step", -down, 0, 8, 0.44F, level(-(down + 6.0F), h, 0.44F));
        h = add("crown, first step", 46.0F, 0, 8, 1.0F, rim); h = add("crown, second step", 36.0F, 0, 8, 0.88F, level(46.0F, h, 0.88F)); h = add("crown, third step", 25.0F, 0, 8, 0.73F, level(36.0F, h, 0.73F)); add("table", 0.0F, 0, 1, 0.0F, level(25.0F, h, 0.60F));
    }
    s.gem = geo::GemWorkpiece{geo::CrystalForm{{{1, 0, 0}, 2.0F}, {{-1, 0, 0}, 2.0F}, {{0, 1, 0}, 2.0F}, {{0, -1, 0}, 2.0F}, {{0, 0, 1}, 2.0F}, {{0, 0, -1}, 2.0F}}};
    for (const auto& t : r) (void)s.gem.tier(std::abs(t.angle), t.start, kTeeth, t.count, t.height, t.frosted ? 1200.0F : 50000.0F, 1000, t.angle < 0.0F);
    s.volume = volume_of(s.gem); s.light = light_return(s.gem, index).back; return s;
}

Sheet::Fit Sheet::fit(const geo::GemWorkpiece& stone) const {
    std::vector<std::array<float, 3>> rows; // a hair inside the skin of the rough, so that none of it is left
    for (const auto& f : stone.form()) rows.push_back({f.d - (stone.scratch(f.n) < 0.0F ? 0.012F : 0.0F), f.n.y, std::max(gem.reach(f.n), 1.0e-4F)});
    const auto size = [&](float lift) { float s = 1.0e9F; for (const auto& r : rows) s = std::min(s, (r[0] - r[1] * lift) / r[2]); return s; };
    float a = -1.2F, b = 1.2F; for (int i = 0; i < 60; ++i) { const float l = a + (b - a) / 3.0F, r = b - (b - a) / 3.0F; if (size(l) < size(r)) a = l; else b = r; } // one hill only: the least of straight lines
    const float lift = 0.5F * (a + b); return {std::max(size(lift), 0.0F), lift};
}

Light light_return(const geo::GemWorkpiece& stone, float index, int rays) {
    Light out; const auto& form = stone.form(); if (form.size() < 4U) return out; const float wide = std::max(stone.reach({1, 0, 0}), stone.reach({0, 0, 1})); int seen = 0; std::vector<float> ground; for (const auto& f : form) { const float um = stone.scratch(f.n); ground.push_back(um < 0.0F ? 0.9F : std::clamp(1.25F * (1.0F - geo::GemWorkpiece::polish_of(um)), 0.0F, 0.9F)); }
    const auto mirrored = [&](float c, float n1, float n2, float& c2) { const float s2 = (n1 / n2) * (n1 / n2) * (1.0F - c * c); if (s2 >= 1.0F) return 1.0F; c2 = std::sqrt(1.0F - s2); const float p = (n1 * c - n2 * c2) / (n1 * c + n2 * c2), q = (n1 * c2 - n2 * c) / (n1 * c2 + n2 * c); return 0.5F * (p * p + q * q); };
    for (int i = 0; i < rays; ++i) for (int j = 0; j < rays; ++j) for (const float lean : {0.0F, 0.14F}) {
        const float x = wide * (2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(rays) - 1.0F), z = wide * (2.0F * (static_cast<float>(j) + 0.37F) / static_cast<float>(rays) - 1.0F), y = stone.height(x, z); if (y < -1.0e8F) continue;
        Vec3 p{x, y, z}, d = geo::normalize3({lean, -1.0F, 0.6F * lean}); Vec3 n{0, 1, 0}; float near_ = 1.0e9F; for (const auto& f : form) { const float e = std::abs(f.d - geo::dot3(f.n, p)); if (e < near_) { near_ = e; n = f.n; } } if (n.y < 0.02F) continue;
        ++seen; const float c = -geo::dot3(d, n); if (c <= 0.0F) continue; float c2 = 1.0F, left = 1.0F - mirrored(c, 1.0F, index, c2); d = geo::normalize3(d * (1.0F / index) + n * (c / index - c2));
        for (int k = 0; k < 14 && left > 0.01F; ++k) {
            float t = 1.0e9F; std::size_t at = 0; for (std::size_t f = 0; f < form.size(); ++f) { const float s = geo::dot3(form[f].n, d); if (s > 1.0e-6F) { const float e = (form[f].d - geo::dot3(form[f].n, p)) / s; if (e < t) { t = e; at = f; } } }
            p = p + d * std::max(t, 0.0F); const Vec3 m = form[at].n; const float cs = geo::dot3(d, m); float co = 0.0F; const float back = mirrored(cs, index, 1.0F, co), dull = ground[at];
            out.back += left * dull * 0.40F; left *= 1.0F - dull; // a ground facet spreads light about: some of it comes up
            if (back < 1.0F) { const Vec3 w = d * index + m * (co - index * cs); (w.y > 0.25F ? out.back : out.leaks) += left * (1.0F - back); left *= back; }
            d = geo::normalize3(d - m * (2.0F * cs)); p = p - m * 1.0e-5F;
        }
    }
    if (seen > 0) { out.back /= static_cast<float>(seen); out.leaks /= static_cast<float>(seen); } return out;
}
} // namespace dve::lapidary
