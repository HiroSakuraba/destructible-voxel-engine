#pragma once
// ============================================================================
// Gem cuts: exact flat facets at a cutter's angles, and smooth domes (cabochons).
//
// A stone is a CrystalForm (planes; y points up through the table) of half width 1 across its narrow side.
// Facets of a brilliant are found the way they are cut: every main facet runs through the girdle and one point on the
// axis, and the halves and stars run through the corners the mains leave. On outlines that are not round the same
// points are kept, so an oval or a pear closes up just as a round stone does.
// Every form is convex, so there is no heart: its cleft cannot be made of planes that all look outward.
// ============================================================================

#include <array>
#include <string>
#include <string_view>

#include "mineral_specimens.hpp"

namespace dve::geo {

struct GemCutDials {
    float ratio{0.0f};      // length : width; 0 = usual for the cut
    float table{0.0f};      // size of the flat top, share of the width; 0 = usual
    float crown{0.0f};      // angle of the main facets above the girdle, degrees; 0 = usual
    float pavilion{0.0f};   // and below it; 0 = usual. Too flat or too steep and light falls out of the back
    float girdle{0.035f};   // thickness of the rim, half widths
    float dome{0.0f};       // height of a cabochon, half widths; 0 = usual
    float star{0.0f}, halves{0.0f}; // how far the star facets and the lower halves reach, 0..1; 0 = usual
    int   mains{0};         // main facets round a brilliant; 0 = usual
    float culet{0.0f};      // flat at the point below, share of the width
    float index{0.0f};      // refractive index the angles are chosen for; 0 = those of a diamond
    float skill{1.0f};      // 1 angles that suit the stone .. 0 cut for weight: too flat, so that the middle turns into a window
    float wobble{0.0f};     // 0 machine cut .. 1 old hand cut: facets a little off their angle and place
    float round{0.0f};          // tumbled stones: 2 an egg, 4 nearly a box with soft corners; 0 = usual
    float uneven{0.5f};         // tumbled stones: how far they are from the same all round, 0..1
    float broken{0.0f};         // rough stones: 0 a roundish lump, 1 a splinter with a few large faces
    bool  block{false};         // rough stones: a chunk with few large faces, for BrokenStone
    std::uint32_t seed{1U};
};
// A diamond's angles leak in a stone that bends light less. These are the ones cutters use for the main facets, by index
[[nodiscard]] inline std::array<float, 2> gem_angles(float index) noexcept { // crown, pavilion
    constexpr std::array<std::array<float, 3>, 6> k{{{1.43f, 40.0f, 44.0f}, {1.55f, 40.0f, 43.2f}, {1.65f, 39.0f, 43.0f}, {1.77f, 37.0f, 42.2f}, {1.95f, 36.0f, 41.5f}, {2.417f, 34.5f, 40.8f}}};
    for (std::size_t i = 1; i < k.size(); ++i) if (index <= k[i][0]) { const float t = std::clamp((index - k[i - 1U][0]) / (k[i][0] - k[i - 1U][0]), 0.0f, 1.0f); return {std::lerp(k[i - 1U][1], k[i][1], t), std::lerp(k[i - 1U][2], k[i][2], t)}; }
    return {k.back()[1], k.back()[2]};
}
struct GemCut {
    CrystalForm form{};
    Vec3  dome{};           // half axes of the smooth dome, 0 = none; the planes then only close it below
    float half_length{1.0f};
    float round{0.0f};      // above 0: the dome goes all round, as Pebble
    Vec3  taper{};
};

namespace gem_detail {
struct RimPoint { float x, z, nx, nz; }; // on the outline, with the direction it faces

class Outline {
public:
    // t runs once round, 0..1, from the +x end
    explicit Outline(std::string_view cut, float ratio) {
        constexpr int n = 720;
        std::array<std::array<float, 2>, 720> p{};
        for (int i = 0; i < n; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(n), c = std::cos(a), s = std::sin(a);
            float x = ratio * c, z = s;
            if (cut == "cushion") { const float k = std::pow(std::pow(std::abs(c), 3.0f) + std::pow(std::abs(s), 3.0f), -1.0f / 3.0f); x = ratio * k * c; z = k * s; }
            else if (cut == "marquise") { // two arcs that meet in a point
                const float r = 0.5f * (ratio * ratio + 1.0f); x = ratio * c; z = (std::sqrt(std::max(0.0f, r * r - x * x)) - (r - 1.0f)) * (s >= 0.0f ? 1.0f : -1.0f);
            } else if (cut == "pear") { // round behind, drawn out to a point in front
                if (c > 0.0f) { const float l = 2.0f * ratio - 1.0f, r = 0.5f * (l * l + 1.0f); x = l * c; z = (std::sqrt(std::max(0.0f, r * r - x * x)) - (r - 1.0f)) * (s >= 0.0f ? 1.0f : -1.0f); x -= ratio - 1.0f; }
                else { x = c - (ratio - 1.0f); z = s; }
            } else if (cut == "trilliant") { const float k = 1.0f + 0.13f * std::cos(3.0f * a); x = k * c; z = k * s; }
            p[static_cast<std::size_t>(i)] = {x, z};
        }
        for (std::size_t i = 0; i < p.size(); ++i) {
            const auto a = p[(i + p.size() - 1U) % p.size()], b = p[(i + 1U) % p.size()];
            float nx = b[1] - a[1], nz = a[0] - b[0]; const float l = std::max(std::hypot(nx, nz), 1.0e-6f); nx /= l; nz /= l;
            points_[i] = {p[i][0], p[i][1], nx, nz};
        }
    }
    [[nodiscard]] RimPoint at(float t) const {
        const float f = (t - std::floor(t)) * static_cast<float>(points_.size());
        return points_[static_cast<std::size_t>(f + 0.5f) % points_.size()];
    }
    // How far the outline reaches in a direction: a facet at this distance never cuts into the rim
    [[nodiscard]] float reach(float nx, float nz) const { float s = 0.0f; for (const auto& p : points_) s = std::max(s, p.x * nx + p.z * nz); return s; }

private:
    std::array<RimPoint, 720> points_{};
};

struct Wobble {
    specimen_detail::Random r; float amount;
    float tilt() { return 1.0f + amount * r.range(-0.035f, 0.035f); }
    float shift() { return amount * r.range(-0.012f, 0.012f); }
};

// Facet that leaves the rim `out` from the axis in direction n at height `from`, and would meet the axis `up` above that
inline void facet(CrystalForm& f, float nx, float nz, float out, float from, float up, float side, Wobble& w) {
    const float a = up * w.tilt(), l = std::hypot(a, out);
    f.push_back({{nx * a / l, side * out / l, nz * a / l}, out * (a + from) / l + w.shift()});
}

// Crown or pavilion of a brilliant: `mains` facets, the halves beside the girdle and, for a crown, the stars round the table.
// `reach_in` is how far in the stars' or halves' inner corner lies, 0 at the girdle .. 1 at the table edge or culet
inline void brilliant(CrystalForm& f, const Outline& o, int mains, float angle, float table, float half_length, float girdle, bool crown, Wobble& w) {
    const float half = 3.14159265f / static_cast<float>(mains), up = std::tan(angle / 57.29578f), side = crown ? 1.0f : -1.0f;
    const auto ring = [&](int count, float phase, float shrink, float apex) {
        for (int i = 0; i < count; ++i) {
            const RimPoint p = o.at((static_cast<float>(i) + phase) / static_cast<float>(count));
            facet(f, p.nx, p.nz, (p.x * p.nx + p.z * p.nz) * shrink, girdle, apex, side, w);
        }
    };
    ring(mains, 0.0f, 1.0f, up);
    // The corner where two mains and two halves meet, half way between the mains
    const float inner = crown ? table * std::cos(half) : 0.0f, corner = 1.0f - half_length * (1.0f - inner), high = up * (1.0f - corner * std::cos(half));
    ring(mains * 2, 0.5f, std::cos(0.5f * half), high / (1.0f - corner));
    if (crown) { // stars: from the edge of the table down to that corner
        const float top = up * (1.0f - table), slope = (top - high) / std::max(corner - inner, 1.0e-3f), apex = top + slope * inner;
        ring(mains, 0.5f, apex / slope, apex);
    }
}
inline void rim(CrystalForm& f, const Outline& o, int count) { for (int i = 0; i < count; ++i) { const RimPoint p = o.at((static_cast<float>(i) + 0.5f) / static_cast<float>(count)); f.push_back({{p.nx, 0.0f, p.nz}, o.reach(p.nx, p.nz)}); } }

// A dome over an outline: back, a lid that is never reached and narrow upright sides. `outline`: oval, pear or marquise
inline constexpr float kDomeOver = 1.02f; // how much wider the dome is than the outline that cuts it
struct DomedOutline { CrystalForm form; Vec3 dome; };
inline DomedOutline domed_outline(std::string_view outline, float ratio, float wide, float back, float high) {
    const Outline o{outline, ratio}; float over = 1.0f; for (int i = 0; i < 72; ++i) { const RimPoint p = o.at(static_cast<float>(i) / 72.0f); over = std::max(over, std::hypot(p.x / ratio, p.z)); }
    DomedOutline out{{{{0, -1, 0}, back}, {{0, 1, 0}, high * 1.001f}}, {wide * ratio * over * kDomeOver, high, wide * over * kDomeOver}};
    for (int i = 0; i < 72; ++i) { const RimPoint p = o.at((static_cast<float>(i) + 0.5f) / 72.0f); out.form.push_back({{p.nx, 0.0f, p.nz}, wide * (p.x * p.nx + p.z * p.nz)}); }
    return out;
}

struct Side { float nx, nz, out; };
// Steps parallel to straight sides. Each step: angle in degrees and how far in it starts
inline void steps(CrystalForm& f, const std::vector<Side>& sides, const std::vector<std::array<float, 2>>& list, float girdle, float side, Wobble& w) {
    float high = girdle, in = 0.0f, slope = 0.0f;
    for (const auto& s : list) {
        high += slope * (s[1] - in); in = s[1]; slope = std::tan(s[0] / 57.29578f);
        for (const Side& k : sides) facet(f, k.nx, k.nz, k.out - in, high, slope * (k.out - in), side, w);
    }
}
} // namespace gem_detail

struct GemCutInfo { const char* name; float ratio, table, crown, pavilion; const char* about; };
inline constexpr std::array<GemCutInfo, 18> kGemCuts{{
    {"round", 1.0f, 0.57f, 34.5f, 40.8f, "round brilliant, 57 facets"}, {"oval", 1.35f, 0.57f, 34.5f, 41.0f, "oval brilliant"},
    {"cushion", 1.12f, 0.58f, 35.0f, 41.5f, "rounded square brilliant"}, {"pear", 1.45f, 0.57f, 34.5f, 41.0f, "drop with one point"},
    {"marquise", 1.95f, 0.56f, 34.5f, 41.0f, "boat with two points"}, {"trilliant", 1.0f, 0.55f, 34.0f, 41.0f, "rounded triangle"},
    {"emerald", 1.40f, 0.62f, 42.0f, 48.0f, "step cut with cut corners"}, {"asscher", 1.0f, 0.60f, 44.0f, 48.0f, "square step cut"},
    {"baguette", 2.60f, 0.66f, 40.0f, 46.0f, "long step cut, sharp corners"}, {"princess", 1.0f, 0.68f, 36.0f, 41.5f, "square with fans of facets below"},
    {"rose", 1.0f, 0.0f, 24.0f, 0.0f, "old cut: flat below, a low faceted dome above"}, {"cabochon", 1.30f, 0.0f, 0.0f, 0.0f, "smooth dome with a flat back"}, {"pear-cabochon", 1.55f, 0.0f, 0.0f, 0.0f, "smooth dome with one point"}, {"boat-cabochon", 1.75f, 0.0f, 0.0f, 0.0f, "smooth dome with two points"},
    {"tumbled", 1.30f, 0.0f, 0.0f, 0.0f, "rolled smooth in a drum, no two alike"}, {"ball", 1.0f, 0.0f, 0.0f, 0.0f, "a polished ball or egg"},
    {"freeform", 1.55f, 0.0f, 0.0f, 0.0f, "a polished slab that keeps the outline of the find"}, {"rough", 1.1f, 0.0f, 0.0f, 0.0f, "as it was found: a broken piece still in its rock"}}};

[[nodiscard]] inline const GemCutInfo* find_gem_cut(std::string_view name) noexcept { for (const auto& c : kGemCuts) if (name == c.name) return &c; return nullptr; }

[[nodiscard]] inline GemCut make_gem_cut(const GemCutInfo& c, const GemCutDials& d) {
    using namespace gem_detail;
    const std::string_view name = c.name;
    const auto pick = [](float own, float usual) { return own > 0.0f ? own : usual; };
    const float ratio = std::max(1.0f, pick(d.ratio, c.ratio)), lazy = 1.0f - std::clamp(d.skill, 0.0f, 1.0f); const bool steps_ = c.pavilion > 45.0f; const auto best = d.index > 0.0f ? gem_angles(d.index) : std::array<float, 2>{34.5f, 40.8f};
    const float table = pick(d.table, std::min(0.85f, c.table * (1.0f + 0.22f * lazy))), crown = pick(d.crown, c.crown + (steps_ ? 0.0f : best[0] - 34.5f) - 7.0f * lazy), pavilion = pick(d.pavilion, c.pavilion + (steps_ ? 0.3f : 1.0f) * (best[1] - 40.8f) - 9.0f * lazy);
    GemCut g{}; CrystalForm& f = g.form; g.half_length = ratio;
    Wobble w{{d.seed * 7919U + 77U}, std::max(d.wobble, 0.6f * lazy)};
    const float r = d.girdle * (0.5f + 1.2f * lazy);
    if (name == "cabochon") {
        const float high = pick(d.dome, 0.72f), low = 0.10f; g.dome = {ratio, high, 1.0f};
        // The box round it is never reached, it only bounds the stone
        f = {{{0, -1, 0}, low}, {{0, 1, 0}, high * 1.001f}, {{1, 0, 0}, ratio * 1.001f}, {{-1, 0, 0}, ratio * 1.001f}, {{0, 0, 1}, 1.001f}, {{0, 0, -1}, 1.001f}};
        return g;
    }
    if (name == "pear-cabochon" || name == "boat-cabochon") { auto made = domed_outline(name.front() == 'p' ? "pear" : "marquise", ratio, 1.0f, 0.10f, pick(d.dome, 0.60f)); f = std::move(made.form); g.dome = made.dome; return g; }
    if (name == "tumbled" || name == "ball") {
        const bool ball = name == "ball"; specimen_detail::Random q{d.seed * 4111U + 11U}; const float odd = ball ? 0.0f : d.uneven; Pebble p; p.axes = {ratio, pick(d.dome, ball ? 1.0f : 0.62f * q.range(0.85f, 1.2f)), 1.0f}; p.round = std::clamp(pick(d.round, ball ? 2.0f : q.range(2.3f, 3.3f)), 2.0f, 8.0f);
        const float way = q.range(0.0f, 6.2831853f), much = odd * q.range(0.15f, 0.75f); p.taper = {much * std::cos(way) / p.axes.x, odd * q.range(-0.18f, 0.18f) / p.axes.y, much * std::sin(way) / p.axes.z};
        Vec3 lo{}, hi{}; const auto measure = [&] { lo = hi = {}; for (int j = 0; j <= 48; ++j) for (int i = 0; i < 96; ++i) { const float a = 3.1415927f * (static_cast<float>(j) / 48.0f - 0.5f), b = 6.2831853f * static_cast<float>(i) / 96.0f; const Vec3 k = p.at({std::cos(a) * std::cos(b), std::sin(a), std::cos(a) * std::sin(b)}); lo = {std::min(lo.x, k.x), std::min(lo.y, k.y), std::min(lo.z, k.z)}; hi = {std::max(hi.x, k.x), std::max(hi.y, k.y), std::max(hi.z, k.z)}; } };
        measure(); const Vec3 fit{2.0f * ratio / (hi.x - lo.x), 2.0f * p.axes.y / (hi.y - lo.y), 2.0f / (hi.z - lo.z)}; p.axes = {p.axes.x * fit.x, p.axes.y * fit.y, p.axes.z * fit.z}; p.taper = {p.taper.x / fit.x, p.taper.y / fit.y, p.taper.z / fit.z}; measure();
        g.dome = p.axes; g.round = p.round; g.taper = p.taper; constexpr float k = 1.001f; // the box round it is never reached, it only bounds the stone
        f = {{{0, -1, 0}, -lo.y * k}, {{0, 1, 0}, hi.y * k}, {{1, 0, 0}, hi.x * k}, {{-1, 0, 0}, -lo.x * k}, {{0, 0, 1}, hi.z * k}, {{0, 0, -1}, -lo.z * k}};
        return g;
    }
    if (name == "freeform") { // a wavy outline under a hardly curved top; every side is one narrow plane, so it stays convex
        const float high = pick(d.dome, 0.36f); g.dome = {2.6f * ratio, high, 2.6f}; specimen_detail::Random q{d.seed * 6151U + 5U}; const float a2 = q.range(0.0f, 6.2831853f), a3 = q.range(0.0f, 6.2831853f), w3 = q.range(0.05f, 0.14f), w2 = q.range(0.02f, 0.05f);
        f.push_back({{0, -1, 0}, 0.24f}); f.push_back({{0, 1, 0}, high * 1.001f}); constexpr int n = 72;
        for (int i = 0; i < n; ++i) { const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(n), c = std::cos(a), s = std::sin(a); const Vec3 k = normalize3({c, 0.16f, s}); f.push_back({k, (std::hypot(ratio * c, s) + w3 * std::cos(3.0f * a + a3) + w2 * std::cos(2.0f * a + a2)) * std::hypot(k.x, k.z)}); }
        return g;
    }
    if (name == "rough" && d.block) { // a chunk broken out of the rock: six leaning sides and a few corners knocked off
        specimen_detail::Random q{pcg_u32(d.seed * 9173U + 3U)}; const float way = q.range(0.0f, 6.2831853f), cs = std::cos(way), sn = std::sin(way); const auto turned = [&](Vec3 n) { return Vec3{n.x * cs + n.z * sn, n.y, n.z * cs - n.x * sn}; }; const auto side = [&](Vec3 n, float out) { const Vec3 k = normalize3(n + Vec3{q.range(-0.40f, 0.40f), q.range(-0.40f, 0.40f), q.range(-0.40f, 0.40f)}); f.push_back({turned(k), out}); };
        f.push_back({{0, -1, 0}, 0.60f}); side({0, 1, 0}, q.range(0.38f, 0.80f)); side({1, 0, 0}, q.range(0.72f, 1.0f)); side({-1, 0, 0}, q.range(0.72f, 1.0f)); side({0, 0, 1}, q.range(0.55f, 0.95f)); side({0, 0, -1}, q.range(0.55f, 0.95f));
        const int more = 3 + static_cast<int>(8.0f * (1.0f - d.broken)); const CrystalForm core = f;
        for (int i = 0; i < more; ++i) {
            const float y = q.range(-0.55f, 0.95f), a = 2.3999632f * static_cast<float>(i) + q.range(-0.6f, 0.6f), r_ = std::sqrt(1.0f - y * y); const Vec3 k{r_ * std::cos(a), y, r_ * std::sin(a)}; float far_ = 0.0f;
            for (const Vec3 p : specimen_detail::corners(core)) far_ = std::max(far_, dot3(k, p)); f.push_back({k, far_ * q.range(0.58f, 0.82f)});
        }
        return g;
    }
    if (name == "rough") { // broken faces in all directions; the hollows of the breaks are flaws and the rock is the host
        specimen_detail::Random q{d.seed * 9173U + 3U}; constexpr int n = 30;
        for (int i = 0; i < n; ++i) { const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(n), a = 2.3999632f * static_cast<float>(i) + q.range(-0.4f, 0.4f), r_ = std::sqrt(1.0f - y * y); const Vec3 k = normalize3({r_ * std::cos(a), y + q.range(-0.15f, 0.15f), r_ * std::sin(a)}); f.push_back({k, std::sqrt(k.x * k.x * ratio * ratio + k.y * k.y * 0.92f + k.z * k.z) * q.range(0.86f - 0.42f * d.broken, 1.02f)}); }
        return g;
    }
    if (name == "emerald" || name == "asscher" || name == "baguette" || name == "princess") {
        std::vector<Side> sides{{1, 0, ratio}, {-1, 0, ratio}, {0, 1, 1}, {0, -1, 1}};
        const float cut = name == "emerald" ? 0.34f : name == "asscher" ? 0.50f : name == "princess" ? 0.05f : 0.0f;
        if (cut > 0.0f) for (int i = 0; i < 4; ++i) sides.push_back({(i & 1 ? -1.0f : 1.0f) * 0.70711f, (i & 2 ? -1.0f : 1.0f) * 0.70711f, (ratio + 1.0f - cut) * 0.70711f});
        const float in = 1.0f - table;
        steps(f, sides, {{{crown + 6.0f, 0.0f}, {crown, 0.30f * in}, {crown - 10.0f, 0.65f * in}}}, r, 1.0f, w);
        // The table lies where the last step has come in far enough
        const auto rise = [](float a) { return std::tan(a / 57.29578f); };
        f.push_back({{0, 1, 0}, r + in * (0.30f * rise(crown + 6.0f) + 0.35f * rise(crown) + 0.35f * rise(crown - 10.0f))});
        for (const Side& s : sides) f.push_back({{s.nx, 0.0f, s.nz}, s.out});
        if (name == "princess") { // fans of facets that open from each corner
            for (int s = 0; s < 4; ++s) for (int m = 0; m < 2; ++m) for (int j = 0; j < 3; ++j) {
                const float a = 1.5707963f * static_cast<float>(s) + (m != 0 ? -1.0f : 1.0f) * (0.20f + 0.21f * static_cast<float>(j)), nx = std::cos(a), nz = std::sin(a), out = std::abs(nx) * ratio + std::abs(nz);
                facet(f, nx, nz, out, r, out * rise(pavilion + 14.0f - 7.0f * static_cast<float>(j)), -1.0f, w);
            }
        } else steps(f, sides, {{{pavilion + 7.0f, 0.0f}, {pavilion, 0.28f}, {pavilion - 7.0f, 0.62f}}}, r, -1.0f, w);
        return g;
    }
    const Outline o{name, ratio};
    if (name == "rose") {
        f.push_back({{0, -1, 0}, 0.04f});
        for (int i = 0; i < 6; ++i) { const RimPoint p = o.at((static_cast<float>(i) + 0.5f) / 6.0f); const float a = std::tan(crown / 57.29578f) * 1.30f; facet(f, p.nx, p.nz, 1.30f, 0.0f, a, 1.0f, w); }
        for (int i = 0; i < 18; ++i) { const RimPoint p = o.at((static_cast<float>(i) + (i % 3 == 1 ? 0.5f : i % 3 == 0 ? 0.62f : 0.38f)) / 18.0f); facet(f, p.nx, p.nz, 0.99f, 0.0f, std::tan((crown + (i % 3 == 1 ? 19.0f : 23.0f)) / 57.29578f), 1.0f, w); }
        rim(f, o, 36);
        return g;
    }
    const int mains = d.mains > 0 ? std::clamp(d.mains, 5, 16) : name == "trilliant" ? 9 : 8;
    brilliant(f, o, mains, crown, table, d.star > 0.0f ? std::clamp(1.0f - d.star, 0.2f, 0.8f) : 0.52f, r, true, w);
    brilliant(f, o, mains, pavilion, 0.0f, d.halves > 0.0f ? std::clamp(d.halves, 0.4f, 0.92f) : 0.77f, r, false, w);
    if (d.culet > 0.0f) f.push_back({{0, -1, 0}, r + (1.0f - d.culet) * std::tan(pavilion / 57.29578f)});
    f.push_back({{0, 1, 0}, r + (1.0f - table) * std::tan(crown / 57.29578f)});
    rim(f, o, 48);
    return g;
}

// How a tough stone breaks. The faces of its block swell and dip, shells have flown off the faces and above all off the edges, each leaving a
// scoop with faint rings round the place that was struck, and the fresh surface is hackly. Everything lies inside the block
class BrokenStone {
public:
    BrokenStone(CrystalForm block, std::uint32_t seed, float chips, float hackly) : form_(std::move(block)), salt_(seed * 131U + 17U), hackly_(hackly) {
        specimen_detail::Random r{pcg_u32(seed * 2741U + 11U)}; const auto way = [&] { const float y = r.range(-0.9f, 1.0f), a = r.range(0.0f, 6.2831853f), s = std::sqrt(1.0f - y * y); return Vec3{s * std::cos(a), y, s * std::sin(a)}; };
        for (std::size_t i = 0; i < form_.size(); ++i) struck_.push_back(skin(way()).p);
        const int large = static_cast<int>(6.0f + 12.0f * chips), small = static_cast<int>(20.0f + 70.0f * chips);
        for (int i = 0; i < large + small; ++i) {
            Point p = skin(way()); const bool big = i < large; if (!big || r.unit() < 0.6f) if (!to_edge(p)) continue;
            const float R = big ? r.range(0.45f, 1.25f) : 0.07f * std::exp(r.range(0.0f, 1.7f)), deep = big ? r.range(0.07f, 0.24f) : R * r.range(0.12f, 0.42f); const Vec3 lean = normalize3(p.n + way() * (big ? 0.35f : 0.7f));
            scoops_.push_back({p.p + lean * (R - deep), R, p.p + way() * (0.8f * R)});
        }
    }
    // Below 0 inside; never too large
    [[nodiscard]] float distance(Vec3 q) const {
        float all = -1.0e9f; for (const auto& f : form_) all = std::max(all, dot3(f.n, q) - f.d);
        if (all > 0.25f || all < -0.42f) return 0.7f * (all > 0.0f ? all : all + 0.2f);
        float d = all; const Vec3 z = q + Vec3{fbm_3d(q * 2.2f, 3, salt_), fbm_3d(q * 2.2f, 3, salt_ + 7U), fbm_3d(q * 2.2f, 3, salt_ + 13U)} * 0.09f;
        const auto rings = [&](Vec3 from, float close_) { const float k = length3(z - from); return 0.0045f * std::sin(k * 34.0f) * std::exp(-k * close_); };
        for (std::size_t i = 0; i < form_.size(); ++i) { const float e = dot3(form_[i].n, q) - form_[i].d; if (e < all - 0.17f) continue; d = std::max(d, e + 0.015f + std::max(0.0f, 0.05f + 0.17f * fbm_3d(q * 1.25f + Vec3{7.3f * static_cast<float>(i), 0, 3.1f}, 3, salt_ + 21U)) + rings(struck_[i], 1.4f)); }
        for (const Scoop& s : scoops_) { const float e = s.r - length3(z - s.mid); if (e > d - 0.02f) d = std::max(d, e + (s.r > 0.4f ? rings(s.struck, 1.0f) : 0.0f)); }
        return 0.7f * (d + hackly_ * (0.013f * fbm_3d(q * 6.5f, 3, salt_ + 31U) + 0.007f * fbm_3d(Vec3{q.x * 17.0f, q.y * 25.0f, q.z * 17.0f}, 3, salt_ + 41U)));
    }
private:
    struct Point { Vec3 p{}, n{}; std::size_t face{0U}; }; struct Scoop { Vec3 mid{}; float r{}; Vec3 struck{}; };
    CrystalForm form_; std::uint32_t salt_; float hackly_; std::vector<Scoop> scoops_; std::vector<Vec3> struck_;
    [[nodiscard]] Point skin(Vec3 way) const { Point out; float t = 1.0e9f; for (std::size_t i = 0; i < form_.size(); ++i) if (const float k = dot3(form_[i].n, way); k > 1.0e-4f && form_[i].d / k < t) { t = form_[i].d / k; out = {{}, form_[i].n, i}; } out.p = way * t; return out; }
    // Along its face to the nearest edge
    [[nodiscard]] bool to_edge(Point& p) const {
        float best = 1.0e9f; Vec3 step{}, other{}; for (std::size_t i = 0; i < form_.size(); ++i) { if (i == p.face) continue; const Vec3 n = form_[i].n, t = n - p.n * dot3(n, p.n); const float l = length3(t); if (l < 0.05f) continue; const float way = (form_[i].d - dot3(n, p.p)) / l; if (way < best) { best = way; step = t * (way / l); other = n; } }
        if (best > 1.0e8f) return false; p.p = p.p + step; p.n = normalize3(p.n + other); return true;
    }
};
} // namespace dve::geo
