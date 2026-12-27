#include "dve/lapidary_facets.hpp"

#include <algorithm>
#include <cmath>

namespace dve::lapidary {
namespace {
using geo::Vec3;
constexpr float kDegrees = 0.017453293F, kRoundRoom = 1.84F; // room: what a round brilliant fills of the ball about it, over 4.19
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

// ---- cuts that are not round -----------------------------------------------------------------------
// Everything repeats `folds` times round the stone and is the same left and right of tooth 0, so a facet is worked out once,
// between tooth 0 and half a fold, and stands for all its twins. y points up; the lower edge of the rim lies at 0.
struct Plane { Vec3 n; float d; };
Vec3 way(float tooth, float angle = 90.0F) { return geo::GemWorkpiece::facet_way(std::abs(angle), tooth, kTeeth, angle < 0.0F); }
Plane plane(float tooth, float angle, Vec3 p) { const Vec3 n = way(tooth, angle); return {n, geo::dot3(n, p)}; }
Plane plane(Vec3 a, Vec3 b, Vec3 c, bool up) { Vec3 n = geo::normalize3(geo::cross3(b - a, c - a)); if ((n.y > 0.0F) != up) n = n * -1.0F; return {n, geo::dot3(n, a)}; }
Vec3 meet(const Plane& a, const Plane& b, const Plane& c) { const Vec3 ab = geo::cross3(a.n, b.n), bc = geo::cross3(b.n, c.n), ca = geo::cross3(c.n, a.n); return (bc * a.d + ca * b.d + ab * c.d) * (1.0F / geo::dot3(ab, c.n)); }

struct Folds {
    int folds; [[nodiscard]] float half() const { return 0.5F * static_cast<float>(kTeeth) / static_cast<float>(folds); }
    [[nodiscard]] Cut cut(const Plane& p) const {
        if (p.n.y > 0.99999F) return {0.0F, 0.0F, 1, 0.0F, p.d}; const float lean = std::acos(std::clamp(std::abs(p.n.y), 0.0F, 1.0F)) / kDegrees, tooth = std::abs(std::atan2(p.n.z, p.n.x)) / 6.2831853F * static_cast<float>(kTeeth), angle = p.n.y < -1.0e-4F ? -lean : lean;
        return tooth < 0.01F ? Cut{angle, 0.0F, folds, 0.0F, p.d} : tooth > half() - 0.01F ? Cut{angle, half(), folds, 0.0F, p.d} : Cut{angle, 0.0F, 2 * folds, tooth, p.d};
    }
    [[nodiscard]] std::vector<Plane> twins(const Plane& p) const { std::vector<Plane> r; for (int k = 0; k < folds; ++k) for (const float m : {1.0F, -1.0F}) { const float a = 6.2831853F * static_cast<float>(k) / static_cast<float>(folds), c = std::cos(a), s = std::sin(a); r.push_back({{c * p.n.x - s * m * p.n.z, p.n.y, s * p.n.x + c * m * p.n.z}, p.d}); } return r; }
    [[nodiscard]] std::vector<Cut> cuts(const std::vector<Plane>& all) const { std::vector<Cut> r; for (const auto& p : all) r.push_back(cut(p)); return r; }
};
struct Rim { float tooth, out; }; // a flat of the outline and its distance from the axis

// A brilliant on any outline. Each main facet starts in a corner of the rim and keeps its angle, so that light stays inside at the
// ends of a long stone too; the pavilion ends in a keel instead of a point. Breaks and stars run through the corners the mains leave
struct BrilliantAngles { float down, breaks, up, crownBreaks, table, point; }; // point: 0 all mains equally steep, 1 all run to one point; breaks: how far they reach along the edge between two mains, 0 the rim, 1 the keel or the table; table: share of the width
void brilliant(Sheet& s, int folds, const std::vector<Rim>& rim, const BrilliantAngles& a, float thick) {
    const Folds f{folds}; const std::size_t n = rim.size(); std::vector<Vec3> corner(n + 1U);
    const auto side = [&](std::size_t i, float y) { return Plane{way(rim[i].tooth), geo::dot3(way(rim[i].tooth), Vec3{0, y, 0}) + rim[i].out}; };
    corner[0] = way(0.0F) * (rim[0].out / std::cos(rim[0].tooth * 3.75F * kDegrees)); corner[n] = way(f.half()) * (rim[n - 1U].out / std::cos((f.half() - rim[n - 1U].tooth) * 3.75F * kDegrees));
    for (std::size_t i = 1; i < n; ++i) corner[i] = meet(side(i - 1U, 0.0F), side(i, 0.0F), {{0, 1, 0}, 0.0F});
    const Plane table{{0, 1, 0}, thick + (1.0F - a.table) * std::tan(a.up * kDegrees)};
    const auto half = [&](float angle, float reach, float y, std::vector<Vec3>& meets) {
        std::vector<Plane> mains, breaks; const Vec3 lift{0, y, 0}; const bool up = angle > 0.0F;
        for (std::size_t i = 0; i <= n; i += 2U) { const float tooth = i == 0U ? 0.0F : i == n ? f.half() : std::round(0.5F * (rim[i - 1U].tooth + rim[i].tooth)), far_ = geo::dot3(way(tooth), corner[i]), own = up ? angle : -std::atan(std::tan(-angle * kDegrees) * std::lerp(1.0F, 1.0F / std::max(far_, 1.0F), a.point)) / kDegrees; mains.push_back(plane(tooth, own, corner[i] + lift)); }
        std::vector<Plane> all; for (const auto& p : mains) for (const auto& q : f.twins(p)) all.push_back(q); if (up) all.push_back(table);
        for (std::size_t j = 0; j + 1U < mains.size(); ++j) {
            const std::size_t i = 2U * j; const Vec3 from = meet(mains[j], mains[j + 1U], {{0, 1, 0}, y}), way_ = meet(mains[j], mains[j + 1U], {{0, 1, 0}, y + (up ? 1.0F : -1.0F)}) - from; float end = 9.0F; // the edge between two mains, up to the next facet
            for (const auto& p : all) { const float k = geo::dot3(p.n, way_), left = p.d - geo::dot3(p.n, from); if (k > 1.0e-3F && left > 1.0e-3F) end = std::min(end, left / k); }
            const Vec3 m = from + way_ * (reach * end);
            meets.push_back(m); breaks.push_back(plane(corner[i] + lift, corner[i + 1U] + lift, m, up)); breaks.push_back(plane(corner[i + 1U] + lift, corner[i + 2U] + lift, m, up));
        }
        return std::array<std::vector<Plane>, 2>{mains, breaks};
    };
    std::vector<Vec3> low, high; const auto under = half(-a.down, a.breaks, 0.0F, low), over = half(a.up, a.crownBreaks, thick, high); std::vector<Plane> flats; for (std::size_t i = 0; i < n; ++i) flats.push_back(side(i, 0.0F));
    s.rounds.push_back({"pavilion mains", f.cuts(under[0])}); s.rounds.push_back({"rim", f.cuts(flats)}); s.rounds.push_back({"pavilion breaks", f.cuts(under[1])}); s.rounds.push_back({"crown mains", f.cuts(over[0])}); s.rounds.push_back({"crown breaks", f.cuts(over[1])});
    std::vector<Vec3> tips; std::vector<Plane> stars; // each main comes to a point at the table
    for (std::size_t i = 0; i <= n; i += 2U) { const Vec3 c = corner[i], across{-c.z, 0.0F, c.x}; tips.push_back(meet(over[0][i / 2U], table, {geo::normalize3(across), 0.0F})); }
    for (std::size_t j = 0; j + 1U < tips.size(); ++j) stars.push_back(plane(tips[j], tips[j + 1U], high[j], true));
    s.rounds.push_back({"stars", f.cuts(stars)}); s.rounds.push_back({"table", {f.cut(table)}});
}
// Rows of long facets like stairs, all as deep as each other. `sides`: the outline; rows: angle, and how far inside the rim they begin
void steps(Sheet& s, int folds, const std::vector<Rim>& sides, const std::vector<std::array<float, 2>>& below, const std::vector<std::array<float, 2>>& above, float table, float thick) {
    const Folds f{folds}; const std::array<const char*, 4> names{"first step", "second step", "third step", "fourth step"};
    const auto rows = [&](const std::vector<std::array<float, 2>>& list, const char* part, float sign, float y) { float in = 0.0F, slope = 0.0F; for (std::size_t i = 0; i < list.size(); ++i) { y += sign * slope * (list[i][1] - in); in = list[i][1]; slope = std::tan(list[i][0] * kDegrees); std::vector<Plane> all; for (const Rim& r : sides) all.push_back(plane(r.tooth, sign * list[i][0], way(r.tooth) * (r.out - in) + Vec3{0, y, 0}));
        s.rounds.push_back({std::string(part) + names[i], f.cuts(all)}); if (sign < 0.0F && i == 0U) { std::vector<Plane> flats; for (const Rim& r : sides) flats.push_back({way(r.tooth), r.out}); s.rounds.push_back({"rim", f.cuts(flats)}); } } return y + sign * slope * (1.0F - table - in); };
    (void)rows(below, "pavilion, ", -1.0F, 0.0F); const float top = rows(above, "crown, ", 1.0F, thick); s.rounds.push_back({"table", {{0.0F, 0.0F, 1, 0.0F, top}}});
}
} // namespace

Sheet make_sheet(int which, float index) {
    which = std::clamp(which, 0, kSheets - 1); const auto best = geo::gem_angles(index); const float down = best[1], up = best[0] - 4.0F, wide = 1.0F / std::cos(11.25F * kDegrees), rim = 0.07F; Sheet s{}; auto& r = s.rounds; s.name = kSheetNames[static_cast<std::size_t>(which)];
    const auto add = [&](const char* name, float angle, float start, int count, float out, float lift, bool frosted = false) { r.push_back({name, {{angle, start, count, 0.0F, through(angle, out, lift)}}, frosted}); return r.back().cuts.front().height; };
    if (which == 0) {
        s.about = "57 facets, the classic";
        add("pavilion mains", -down, 0, 8, wide, 0.0F); add("rim", 90.0F, 3, 16, 1.0F, 0.0F); add("pavilion breaks", -(down + 1.9F), 3, 16, 1.0F, 0.0F);
        const float mains = add("crown mains", up, 0, 8, wide, rim), breaks = up + 5.5F; add("crown breaks", breaks, 3, 16, 1.0F, rim);
        // The stars run from the corner where mains and breaks meet to the edge of the table
        const float table = 0.56F, high = level(up, mains, table), c1 = std::cos(11.25F * kDegrees), c2 = std::cos(22.5F * kDegrees), a = up * kDegrees, b = breaks * kDegrees;
        const float ta = std::tan(a) * c2, tb = std::tan(b) * c1, ya = mains / std::cos(a), yb = through(breaks, 1.0F, rim) / std::cos(b), out = (yb - ya) / (tb - ta), y = ya - ta * out, star = std::atan2(high - y, out - table * c2) / kDegrees;
        add("stars", star, 6, 8, table * c2, high); add("table", 0.0F, 0, 1, 0.0F, high);
    } else if (which == 1) { // after a large amethyst with frosted facets round its point and a domed crown without a table
        s.about = "ground facets round the point draw a star; no table, or it would be gone";
        const float mains = add("pavilion mains", -down, 0, 8, wide, 0.0F); add("rim", 90.0F, 3, 16, 1.0F, 0.0F); add("pavilion breaks", -(down + 1.9F), 3, 16, 1.0F, 0.0F);
        const float in = 0.34F, at = level(-down, mains, in); add("point, frosted", -(down - 9.0F), 6, 8, in * std::cos(22.5F * kDegrees), at, true);
        const float first = add("crown breaks", up + 9.0F, 3, 16, 1.0F, rim), second = add("crown mains", up - 3.0F, 0, 8, 0.80F, level(up + 9.0F, first, 0.80F)); add("crown top", 17.0F, 6, 8, 0.44F, level(up - 3.0F, second, 0.44F));
    } else if (which == 2) {
        s.about = "long steps like stairs; shows colour more than sparkle";
        float h = add("pavilion, first step", -(down + 13.0F), 0, 8, 1.0F, 0.0F); add("rim", 90.0F, 0, 8, 1.0F, 0.0F); h = add("pavilion, second step", -(down + 6.0F), 0, 8, 0.74F, level(-(down + 13.0F), h, 0.74F)); add("pavilion, third step", -down, 0, 8, 0.44F, level(-(down + 6.0F), h, 0.44F));
        h = add("crown, first step", 46.0F, 0, 8, 1.0F, rim); h = add("crown, second step", 36.0F, 0, 8, 0.88F, level(46.0F, h, 0.88F)); h = add("crown, third step", 25.0F, 0, 8, 0.73F, level(36.0F, h, 0.73F)); add("table", 0.0F, 0, 1, 0.0F, level(25.0F, h, 0.60F));
    } else if (which == 3) { // every facet but the table runs into one of the four sharp corners
        s.about = "square with sharp corners; fans of facets below"; const Folds f{4}; const Vec3 low{1, 0, 1}, high{1, rim, 1};
        // A facet through a corner is told by how fast it falls along the two sides that meet there; the more it leans over to the other side, the nearer it lies to the diagonal
        const auto round = [&](const char* name, float along, float across, float k) { const float angle = std::atan(std::hypot(along, across) * std::abs(k)) / kDegrees, tooth = std::atan2(across, along) / kDegrees / 3.75F; r.push_back({name, {f.cut(plane(tooth, k < 0.0F ? -angle : angle, k < 0.0F ? low : high))}}); };
        const float k = -std::tan((down + 0.4F) * kDegrees) / 0.94F; round("pavilion sides", 1.60F, 0.0F, k); r.push_back({"rim", {{90.0F, 0.0F, 4, 0.0F, 1.0F}}}); round("first fan", 1.35F, 0.0625F, k); round("second fan", 1.10F, 0.1875F, k); round("third fan", 0.86F, 0.3675F, k);
        round("crown sides", 0.95F, 0.0F, 1.0F); round("crown fans", 0.65F, 0.105F, 1.0F); round("crown corners", 0.34F, 0.34F, 1.0F); r.push_back({"table", {{0.0F, 0.0F, 1, 0.0F, rim + 0.26F}}});
    } else if (which == 4 || which == 5) {
        const bool square = which == 5; const float length = square ? 1.0F : 1.42F, off = square ? 0.52F : 0.48F; s.about = square ? "square step cut with wide corners, a hall of mirrors" : "long step cut with cut corners; every fault shows";
        std::vector<Rim> sides{{0.0F, length}, {12.0F, (length + 1.0F - off) * 0.70711F}}; if (!square) sides.push_back({24.0F, 1.0F});
        steps(s, square ? 4 : 2, sides, {{down + 14.0F, 0.0F}, {down + 7.0F, 0.24F}, {down + 0.5F, 0.54F}}, {{46.0F, 0.0F}, {36.0F, 0.12F}, {26.0F, 0.26F}}, square ? 0.58F : 0.60F, rim);
    } else if (which == 6) {
        s.about = "a square with round sides and corners"; const auto out = [](float t) { const float a = t * 3.75F * kDegrees; return std::pow(std::pow(std::cos(a), 1.45F) + std::pow(std::sin(a), 1.45F), 1.0F / 1.45F); };
        brilliant(s, 4, {{2.0F, out(2.0F)}, {8.0F, out(8.0F)}}, {down + 2.0F, 0.76F, up, 0.52F, 0.58F, 0.65F}, rim);
    } else if (which == 7) {
        s.about = "a brilliant drawn out to an oval"; constexpr float length = 1.35F; std::vector<Rim> list; for (const float t : {4.0F, 11.0F, 16.0F, 21.0F}) { const float a = t * 3.75F * kDegrees; list.push_back({t, std::hypot(length * std::cos(a), std::sin(a))}); }
        brilliant(s, 2, list, {down, 0.78F, up, 0.52F, 0.56F, 0.0F}, rim);
    } else if (which == 8 || which == 9) { // arcs that meet in a point; the pear is round behind
        const bool pear = which == 8; s.about = pear ? "a drop: round behind, one point in front" : "a boat with two points"; constexpr float length = 2.0F, bow = 0.5F * (length * length + 1.0F); std::vector<Rim> list;
        for (const float t : {12.0F, 15.0F, 19.0F, 22.0F}) list.push_back({t, bow - (bow - 1.0F) * std::sin(t * 3.75F * kDegrees)}); if (pear) { for (const float t : {27.0F, 33.0F, 39.0F, 45.0F}) list.push_back({t, 1.0F}); for (Rim& e : list) e.out -= 0.34F * std::cos(e.tooth * 3.75F * kDegrees); } // held nearer its middle, so that the rough is used well
        brilliant(s, pear ? 1 : 2, list, {down, 0.78F, up, 0.70F, 0.56F, 0.0F}, rim);
    } else {
        s.about = "three curved sides and three points"; constexpr float bow = 3.6F; std::vector<Rim> list; for (const float t : {1.5F, 4.5F}) list.push_back({t, bow - (bow - 1.0F) * std::cos(t * 3.75F * kDegrees)});
        brilliant(s, 3, list, {down + 2.0F, 0.76F, up, 0.70F, 0.56F, 0.0F}, rim);
    }
    s.gem = geo::GemWorkpiece{geo::CrystalForm{{{1, 0, 0}, 2.6F}, {{-1, 0, 0}, 2.6F}, {{0, 1, 0}, 2.0F}, {{0, -1, 0}, 2.0F}, {{0, 0, 1}, 2.6F}, {{0, 0, -1}, 2.6F}}};
    for (const auto& t : r) for (const auto& c : t.cuts) (void)s.gem.tier(std::abs(c.angle), c.start, kTeeth, c.count, c.height, t.frosted ? 1200.0F : 50000.0F, 1000, c.angle < 0.0F, c.fan);
    float round_ = 1.0e9F; for (float y = -0.6F; y < 0.61F; y += 0.05F) { float far_ = 0.0F; for (int i = 0; i < 400; ++i) { const float h = 1.0F - (static_cast<float>(i) + 0.5F) / 200.0F, t = 2.3999632F * static_cast<float>(i), w = std::sqrt(1.0F - h * h); const Vec3 n{w * std::cos(t), h, w * std::sin(t)}; far_ = std::max(far_, s.gem.reach(n) - y * h); } round_ = std::min(round_, far_); } // the smallest ball about it
    s.volume = volume_of(s.gem); s.room = std::min(1.0F, s.volume / (round_ * round_ * round_) / kRoundRoom); s.light = light_return(s.gem, index).back; s.ratio = (s.gem.reach({1, 0, 0}) + s.gem.reach({-1, 0, 0})) / (s.gem.reach({0, 0, 1}) + s.gem.reach({0, 0, -1})); return s;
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
