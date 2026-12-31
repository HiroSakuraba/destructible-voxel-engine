// Rock faces built from the blocks that they break into. Everything is laid out in the rock's own frame (a along the
// beds, s up through them, c out of the wall) and then folded, fanned and tilted into place.
#include "cliff.hpp"
#include "open_light.hpp"
#include "wall.hpp"

#include "dve/geology/layer_memory.hpp"

#include <bit>

namespace dve::vegetation {
namespace {
struct Style {
    const char* name; bool columns; float dip, face;                      // degrees that the beds (or columns) tilt; 90: seen on edge, 0: tilting towards the viewer
    float bed, softBed, soft, joint, joint2, loose, skew;                 // metres; soft: share of thin beds; loose: how unlike the blocks are
    float ragged, recess, missing, fold, foldLength, foldSharp, arc;
    float edge, rough, rust, tarnish, streaks, white, algae, fresh, rubble, grit;
    std::uint32_t hard, hard2, softer, rusty;
};
constexpr Style K[] = {
    //                 dip face   bed   soft  share joint j2    loose skew  ragged recess miss  fold len  sharp arc   edge  rough  rust tarn strk white alg  fresh rub grit
    {"flysch",   false, 58, 72, .34F, .020F, .42F, .55F, .60F, .70F, 34, .40F, .16F, .42F, .06F, 5.0F, 0, 0, .012F, .012F, .80F, .15F, .15F, .30F, .1F, .20F,  60, 0, 0x8E8573, 0x77716A, 0x4B4E54, 0xC67A24},
    {"turbidite", false, 86, 80, .26F, .018F, .50F, .42F, .50F, .65F, 24, .28F, .10F, .35F, .05F, 4.0F, 0, 0, .012F, .012F, .55F, .30F, .15F, .70F, .3F, .15F,  30, 0, 0x7F8078, 0x6A7270, 0x47565A, 0xB4701F},
    {"shale",    false,  6, 70, .10F, .024F, .72F, .34F, .30F, .75F, 10, .30F, .05F, .45F, .03F, 3.0F, 0, 0, .006F, .010F, .32F, .20F, .20F, .20F, .3F, .25F,  90, 0, 0x7A7F84, 0x8B857A, 0x596069, 0xB0683A},
    {"slate",    false, 66, 28, .16F, .035F, .30F, .60F, .75F, .55F, 22, .55F, .02F, .55F, .05F, 5.0F, 0, 0, .004F, .006F, .34F, .55F, .15F, .20F, .1F, .35F,  50, 0, 0x5A616C, 0x77746F, 0x454A52, 0xB07A3A},
    {"chevron",  false,  4, 90, .19F, .020F, .46F, .62F, .55F, .85F, 16, .45F, .10F, .45F, 1.05F, 2.3F, .90F, 0, .008F, .012F, .42F, .20F, .10F, .20F, .1F, .25F, 40, 0, 0x858A90, 0x747A82, 0x565C66, 0xC06A20},
    {"folded",   false,  8, 85, .22F, .028F, .28F, .60F, .50F, .50F,  0, .35F, .08F, .32F, .40F, 2.6F, .25F, 0, .014F, .010F, .45F, .15F, .35F, .55F, .2F, .15F, 30, 0, 0x9A9A98, 0x83868A, 0x55565A, 0xA65A22},
    {"strata",   false,  3, 90, .36F, .045F, .34F, .70F, .55F, .90F, 24, .22F, .14F, .30F, .06F, 3.0F, 0, 0, .020F, .022F, .40F, .05F, .15F, .20F, .1F, .20F, 80, 1, 0x7D8690, 0xB08A58, 0x4A4744, 0xB9602A},
    {"sandstone", false, 4, 88, .50F, .050F, .14F, .95F, .80F, .90F, 27, .40F, .12F, .28F, .04F, 6.0F, 0, 0, .035F, .014F, .45F, .00F, .45F, .20F, .1F, .10F, 40, 0, 0xC39A6A, 0xB07A4C, 0x8A6A50, 0xB0562A},
    {"limestone", false, 5, 82, .40F, .040F, .14F, .70F, .60F, .95F, 31, .35F, .12F, .32F, .05F, 5.0F, 0, 0, .020F, .012F, .22F, .00F, .60F, .45F, .3F, .15F, 40, 0, 0xB5AF9F, 0xA39C8E, 0x7E786C, 0xA9743C},
    {"undercut", false,  8, 80, .40F, .060F, .30F, .70F, .60F, .95F, 14, .60F, .30F, .45F, .16F, 2.2F, .1F, 0, .040F, .026F, .30F, .15F, .85F, .95F, .5F, .20F, 30, 0, 0x6E6F74, 0x7B6A66, 0x5F4644, 0xB57A28},
    {"schist",   false, 12, 75, .80F, .080F, .06F, 1.5F, 1.1F, .85F, 18, .90F, .05F, .42F, .22F, 2.8F, .1F, 0, .045F, .020F, .28F, .10F, .20F, .30F, .0F, .10F, 14, 0, 0x84888A, 0x9A978C, 0x626466, 0x9A6A3C},
    {"granite",  false,  6, 80, .85F, .200F, .00F, 1.05F, .90F, .95F, 34, .45F, .00F, .30F, .00F, 3.0F, 0, 0, .065F, .010F, .16F, .00F, .60F, .15F, .3F, .05F, 24, 0, 0xB5ABA2, 0xA59A92, 0x8A8078, 0xA8764C},
    {"pegmatite",  false,  6, 80, .85F, .200F, .00F, 1.05F, .90F, .95F, 34, .45F, .00F, .30F, .00F, 3.0F, 0, 0, .065F, .010F, .16F, .00F, .60F, .15F, .3F, .05F, 24, 0, 0xA8A19A, 0x97908A, 0x8A8078, 0xA8764C},
    {"columns",   true,  0, 90, .90F, .10F, 0, .42F, .42F, .55F, 0, .45F, 0, .45F, 0, 3, 0, 0,    .014F, .012F, .22F, 0, .25F, .30F, .1F, .10F, 60, 0, 0x55585C, 0x62625F, 0x4A4A4A, 0xA3673A},
    {"columns-tilted", true, 58, 90, .80F, .10F, 0, .36F, .36F, .55F, 0, .45F, 0, .45F, 0, 3, 0, 0, .012F, .012F, .30F, 0, .15F, .30F, .1F, .10F, 60, 0, 0x54575C, 0x605E5A, 0x4A4A4A, 0xA9683A},
    {"columns-lying", true, 84, 90, .85F, .10F, 0, .34F, .30F, .60F, 0, .45F, 0, .40F, 0, 3, 0, .22F, .012F, .012F, .22F, 0, .35F, .55F, .1F, .10F, 50, 0, 0x50545A, 0x5E5D5B, 0x4A4A4A, 0xB0682E},
    {"columns-fan", true, 0, 90, .85F, .10F, 0, .34F, .34F, .55F, 0, .45F, 0, .40F, 0, 3, 0, .55F, .012F, .012F, .24F, 0, .25F, .30F, .1F, .10F, 50, 0, 0x54575B, 0x615F5C, 0x4A4A4A, 0xA9683A},
};
constexpr float kTile = 1.6F, kGrey = 0.30F; // metres that one map covers; its middle brightness, which the points colour
// Broken stone: flat facets, each tilted its own way, that meet in low steps
struct Facet { float rise{}, code{}; };
Facet facet(float u, float v, int n, std::uint32_t salt) {
    const float x = u * static_cast<float>(n), y = v * static_cast<float>(n); const int cx = floor_int(x), cy = floor_int(y); float far = 9.0F; Facet f;
    for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) { const float dx = x - static_cast<float>(i) - 0.5F - 0.8F * (tile_hash(i, j, n, n, salt) - 0.5F), dy = y - static_cast<float>(j) - 0.5F - 0.8F * (tile_hash(i, j, n, n, salt + 1U) - 0.5F), d = std::abs(dx) * 0.8F + dy * dy + 0.5F * std::abs(dy); if (d < far) { far = d; f.code = tile_hash(i, j, n, n, salt + 2U); f.rise = (dx * (tile_hash(i, j, n, n, salt + 3U) - 0.5F) + dy * (tile_hash(i, j, n, n, salt + 4U) - 0.5F) + 0.35F * (f.code - 0.5F)); } }
    f.rise *= 0.16F * 1.0F; return f;
}
Float3 pale(Float3 c, float t) { const float g = 0.3F * c.x + 0.6F * c.y + 0.1F * c.z; return mix(c, {g, g, g}, t); }
} // namespace

std::vector<std::string> cliff_names() { std::vector<std::string> names; for (const Style& s : K) names.emplace_back(s.name); for (auto& w : Wall::names()) names.push_back(std::move(w)); return names; }
Cliff::Cliff() = default; Cliff::~Cliff() = default;

// ---- The frame -----------------------------------------------------------------------------------------------------
float Cliff::bend(float a) const noexcept {
    if (d_.fold <= 0.0F) return 0.0F;
    const float x = a / d_.foldLength + 0.35F * (noise3({a * 0.31F / d_.foldLength, 3.0F, 1.0F}, salt_ + 71U) - 0.5F), w = std::sin(kTurn * x), s = std::lerp(w, std::asin(w * 0.985F) * 0.6366F, d_.foldSharp); // round, or straight limbs and a tight hinge
    return d_.fold * 0.5F * s * (0.75F + 0.5F * noise3({x * 0.5F, 7.0F, 2.0F}, salt_ + 73U));
}
Float3 Cliff::wander(Float3 q) const noexcept { // no joint is straight
    const float far = d_.columns ? 0.05F : (0.13F + (d_.bed > 0.36F ? 0.10F : 0.0F)) * d_.loose, swell = d_.polished ? 0.75F * (clouds3(Float3{q.x, q.y * 1.5F, q.z} * 0.95F, salt_ + 93U) - 0.45F) : 0.0F, x = noise3(q * 1.15F, salt_ + 85U) - 0.5F + 0.4F * (noise3(q * 3.3F, salt_ + 87U) - 0.5F), y = noise3(q * 0.9F + Float3{20, 0, 0}, salt_ + 86U) - 0.5F, z = noise3(q * 1.15F + Float3{0, 20, 0}, salt_ + 88U) - 0.5F + 0.4F * (noise3(q * 3.3F + Float3{0, 20, 0}, salt_ + 89U) - 0.5F);
    return Float3{x, 0.5F * y, z} * (2.0F * far) + Float3{0.0F, 0.0F, swell};
}
Float3 Cliff::place(Float3 q) const noexcept {
    q = q + wander(q);
    q.y += bend(q.x);
    if (d_.arc > 0.0F) { const float r = d_.height / d_.arc, t = q.x / r, s = r + q.y; q.x = s * std::sin(t); q.y = s * std::cos(t) - r; }
    return A_ * q.x + N_ * q.y + C_ * q.z + Float3{0.0F, 0.45F * d_.height, 0.0F};
}
Float3 Cliff::back(Float3 p) const noexcept {
    p.y -= 0.45F * d_.height; Float3 q{dot3(p, A_), dot3(p, N_), dot3(p, C_)};
    if (d_.arc > 0.0F) { const float r = d_.height / d_.arc, y = q.y + r; q = {r * std::atan2(q.x, y), std::sqrt(q.x * q.x + y * y) - r, q.z}; }
    q.y -= bend(q.x); Float3 w = q - wander(q); for (int i = 0; i < (d_.polished ? 3 : 1); ++i) w = q - wander(w); return w;
}

// ---- Beds, joints, columns -----------------------------------------------------------------------------------------
float Cliff::spacing(const Bed& b, bool second) const noexcept {
    const float base = second ? d_.joint2 : d_.joint; if (b.soft) return base * std::lerp(0.45F, 1.0F, chance(b.code + 5U)) * (second ? 0.55F : 1.9F);
    if (second) return base * std::lerp(1.0F, 0.7F + 0.7F * chance(b.mate + 7U), d_.loose);
    if (through(b)) return base * std::lerp(1.0F, 0.7F + 0.7F * chance(b.mate + 6U), d_.loose);
    return base * std::lerp(1.0F, std::clamp((b.high - b.low) / d_.bed, 0.45F, 2.2F), 0.6F) * std::lerp(1.0F, 0.7F + 0.7F * chance(b.code + 6U), d_.loose);
}
float Cliff::cut(const Bed& b, int i, bool second) const noexcept {
    const std::uint32_t own = (second && !b.soft) || through(b) ? b.mate : b.code; const float shift = chance(own + (second ? 9U : 8U)); // joints of tidy beds run on from bed to bed
    return (static_cast<float>(i) + shift + 0.75F * d_.loose * (chance(own * 31U + static_cast<std::uint32_t>(i + 512) * (second ? 7919U : 104729U)) - 0.5F)) * spacing(b, second);
}
float Cliff::open(const Bed& b, int i, bool second) const noexcept { const float c = chance(((second && !b.soft) || through(b) ? b.mate : b.code) * 57U + static_cast<std::uint32_t>(i + 512) * (second ? 31337U : 15731U)); return c < 0.55F ? 0.10F + 0.25F * c : 0.35F + 1.6F * (c - 0.55F); }
std::array<float, 2> Cliff::site(int i, int k) const noexcept {
    const Cell c{0, i, k}; const float j = 0.62F * d_.loose; return {(static_cast<float>(i) + (k & 1 ? 0.5F : 0.0F) + j * (roll(c, 1U) - 0.5F)) * d_.joint, (static_cast<float>(k) + j * (roll(c, 2U) - 0.5F)) * d_.joint2 * 0.866F};
}
float Cliff::drum(int i, int k, int l) const noexcept { const float length = d_.bed * (0.7F + 0.7F * roll({7, i, k}, 3U)); return (static_cast<float>(l) + roll({9, i, k}, 4U) + 0.6F * (roll({l, i, k}, 5U) - 0.5F)) * length; }
Cliff::Cell Cliff::cell_at(Float3 q) const noexcept {
    if (d_.columns) {
        const int ck = static_cast<int>(std::lround(q.z / (d_.joint2 * 0.866F))), ci = static_cast<int>(std::lround(q.x / d_.joint)); Cell best; float far = 1.0e9F;
        for (int k = ck - 2; k <= ck + 2; ++k) for (int i = ci - 2; i <= ci + 2; ++i) { const auto s = site(i, k); const float x = q.x - s[0], z = q.z - s[1], e = x * x + z * z; if (e < far) { far = e; best = {0, i, k}; } }
        const float length = d_.bed * (0.7F + 0.7F * roll({7, best.i, best.k}, 3U)); int l = static_cast<int>(std::floor(q.y / length - roll({9, best.i, best.k}, 4U))); while (drum(best.i, best.k, l) > q.y) --l; while (drum(best.i, best.k, l + 1) <= q.y) ++l; best.l = l; return best;
    }
    const auto it = std::upper_bound(beds_.begin(), beds_.end(), q.y, [](float v, const Bed& b) { return v < b.high; }); const int l = static_cast<int>(std::min<std::ptrdiff_t>(it - beds_.begin(), static_cast<std::ptrdiff_t>(beds_.size()) - 1)); const Bed& b = beds_[static_cast<std::size_t>(l)];
    const auto find = [&](float v, bool second) { int i = static_cast<int>(std::floor(v / spacing(b, second))); while (cut(b, i, second) > v) --i; while (cut(b, i + 1, second) <= v) ++i; return i; };
    const float t = d_.skew / 57.29578F; return {l, find(q.x * std::cos(t) + q.z * std::sin(t), false), find(q.z * std::cos(t) - q.x * std::sin(t), true)};
}
Float3 Cliff::middle(Cell c) const noexcept {
    if (d_.columns) { const auto s = site(c.i, c.k); return {s[0], 0.5F * (drum(c.i, c.k, c.l) + drum(c.i, c.k, c.l + 1)), s[1]}; }
    const Bed& b = beds_[static_cast<std::size_t>(c.l)]; const float u = 0.5F * (cut(b, c.i, false) + cut(b, c.i + 1, false)), w = 0.5F * (cut(b, c.k, true) + cut(b, c.k + 1, true)), t = d_.skew / 57.29578F;
    return {u * std::cos(t) - w * std::sin(t), 0.5F * (b.low + b.high), u * std::sin(t) + w * std::cos(t)};
}
std::vector<Cliff::Plane> Cliff::planes(Cell c) const {
    std::vector<Plane> out; const auto wobble = [&](std::uint32_t n) { return 0.16F * d_.loose * (chance(n) - 0.5F); };
    if (d_.columns) {
        const auto s = site(c.i, c.k); const Float3 at{s[0], 0.0F, s[1]};
        for (int k = c.k - 2; k <= c.k + 2; ++k) for (int i = c.i - 2; i <= c.i + 2; ++i) { if (i == c.i && k == c.k) continue; const auto o = site(i, k); const Float3 to{o[0] - s[0], 0.0F, o[1] - s[1]}; const Float3 n = unit3(to); out.push_back({n, dot3(n, at) + 0.5F * length3(to) - d_.gap, 'j'}); }
        const float low = drum(c.i, c.k, c.l), high = drum(c.i, c.k, c.l + 1); const auto lid = [&](int l) { return Float3{0.22F * (roll({l, c.i, c.k}, 11U) - 0.5F), 1.0F, 0.22F * (roll({l, c.i, c.k}, 12U) - 0.5F)}; };
        const Float3 u = unit3(lid(c.l + 1)), d = unit3(lid(c.l)) * -1.0F; out.push_back({u, dot3(u, {at.x, high, at.z}) - 0.4F * d_.gap, 'b'}); out.push_back({d, dot3(d, {at.x, low, at.z}) - 0.4F * d_.gap, 'b'}); return out;
    }
    const Bed& b = beds_[static_cast<std::size_t>(c.l)]; const float t = d_.skew / 57.29578F; const Float3 U{std::cos(t), 0, std::sin(t)}, W{-std::sin(t), 0, std::cos(t)}, m = middle(c); const float gap = b.soft ? 0.35F * d_.gap : d_.gap;
    const auto side = [&](int i, bool second, float way) { const std::uint32_t code = b.code * 13U + static_cast<std::uint32_t>(i + 512) * (second ? 92821U : 68917U); const Float3 along = second ? W : U, other = second ? U : W, n = unit3(along + Float3{0, 1.6F * wobble(code), 0} + other * (1.5F * wobble(code + 1U))) * way; const Float3 on = along * cut(b, i, second) + other * dot3(m, other) + Float3{0, m.y, 0}; const float gape = open(b, i, second); out.push_back({n, dot3(n, on) - gap * gape, 'j', gape}); };
    side(c.i, false, -1.0F); side(c.i + 1, false, 1.0F); side(c.k, true, -1.0F); side(c.k + 1, true, 1.0F);
    out.push_back({{0, 1, 0}, b.high - 0.4F * gap, 'b', 0.35F + 0.5F * chance(b.code + 41U)}); out.push_back({{0, -1, 0}, -b.low - 0.4F * gap, 'b', 0.35F + 0.5F * chance(b.code + 40U)});
    if (b.soft) { // splinters: ends cut aslant, wedges
        Plane& u = out[out.size() - 2U]; const Float3 n = unit3({0.10F * (roll(c, 71U) - 0.5F), 1.0F, 0.22F * (roll(c, 72U) - 0.5F)}); u.n = n; u.h = dot3(n, {m.x, b.high + 0.35F * (roll(c, 73U) - 0.6F) * (b.high - b.low), m.z});
        for (int e = 0; e < 2; ++e) if (roll(c, 74U + static_cast<std::uint32_t>(e)) < 0.75F) { const float way = e == 0 ? 1.0F : -1.0F; const Float3 k = unit3(U * way + W * (1.7F * roll(c, 76U + static_cast<std::uint32_t>(e)))); out.push_back({k, dot3(k, m) + 0.5F * spacing(b, false) * std::lerp(0.55F, 1.1F, roll(c, 78U + static_cast<std::uint32_t>(e))), 'j', 0.6F}); }
    }
    if (!b.soft || roll(c, 21U) < 0.6F) { // a corner or two broke off
        const int n = static_cast<int>(roll(c, 22U) * 3.4F * d_.loose + 0.2F); const Float3 half{0.5F * spacing(b, false), 0.5F * (b.high - b.low), 0.5F * spacing(b, true)};
        for (int i = 0; i < n; ++i) { const auto r = [&](std::uint32_t k) { return roll(c, 23U + k + 7U * static_cast<std::uint32_t>(i)) - 0.5F; }; const Float3 way = unit3({r(0U) > 0.0F ? 1.0F : -1.0F, 1.6F * r(1U), r(2U) > 0.0F ? 1.0F : -1.0F}), n1 = unit3({way.x / half.x, way.y / half.y, way.z / half.z}); const float reach = std::abs(n1.x) * half.x + std::abs(n1.y) * half.y + std::abs(n1.z) * half.z; out.push_back({n1, dot3(n1, m) + reach * std::lerp(0.42F, 0.90F, r(3U) + 0.5F), 'j'}); }
    }
    return out;
}

// ---- What has fallen -----------------------------------------------------------------------------------------------
float Cliff::top(float x) const noexcept { return d_.height * (0.80F + 0.36F * clouds3({x * 0.7F, 1.0F, 5.0F}, salt_ + 31U) - 0.62F * soft(0.22F, 0.60F, std::abs(x + 0.06F * d_.width) / d_.width)); }
float Cliff::front(float x, float y) const noexcept {
    const float big = clouds3({x * 0.45F, y * 0.40F, 2.0F}, salt_ + 33U) - 0.5F, mid = clouds3({x * 1.5F, y * 1.3F, 6.0F}, salt_ + 35U) - 0.5F, end = std::abs(x) / (0.5F * d_.width);
    return d_.ragged * (2.0F * big + 0.9F * mid) - d_.lean * y - 0.16F * d_.width * std::pow(std::max(end - 0.25F, 0.0F), 2.0F);
}
bool Cliff::stands(Cell c, Float3 p) const noexcept {
    if (p.y > top(p.x) || std::abs(p.x) > 0.56F * d_.width) return false;
    const float gone = clouds3({p.x * 1.1F + 9.0F, p.y * 1.1F, p.z * 0.8F}, salt_ + 37U), hole = soft(0.70F - 0.32F * d_.missing, 0.80F - 0.32F * d_.missing, gone); const bool thin = !d_.columns && beds_[static_cast<std::size_t>(c.l)].soft; const float size = d_.columns ? d_.joint : 0.5F * (d_.joint + d_.joint2);
    // Blocks behind one tight joint came off, or stayed, together
    int g = c.i; if (!d_.columns) { const Bed& b = beds_[static_cast<std::size_t>(c.l)]; for (int n = 0; n < 4 && open(b, g, false) < 0.24F; ++n) --g; c.i = g; }
    const float out = d_.columns ? 0.25F * size * (roll(c, 41U) - 0.5F) : (thin ? 0.42F * size * (roll(c, 41U) * roll(c, 45U) - 0.45F) - d_.recess * (0.4F + 1.2F * clouds3({p.x * 1.2F, static_cast<float>(c.l / 6), p.y}, salt_ + 43U)) : (roll(c, 41U) < 0.35F ? 0.5F * size * (roll(c, 44U) - 0.5F) : 0.0F) + beds_[static_cast<std::size_t>(c.l)].stick * d_.recess);
    return p.z <= front(p.x, p.y) + out - hole * (0.35F + 1.1F * size) * d_.missing * 1.4F - (roll(c, 42U) < 0.16F * d_.missing ? size : 0.0F);
}
bool Cliff::solid(Float3 p) const noexcept {
    if (pocket_ && pocket_->hollow(p) < 0.0F) return false;
    if (deep(p)) return true;
    const Float3 q = back(p); const auto it = standing_.find(key(cell_at(q))); if (it == standing_.end()) return false;
    for (const Plane& s : blocks_[it->second].sides) if (dot3(s.n, q) > s.h + 0.015F) return false; // where a corner broke off
    return true;
}

bool Cliff::start(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, float& blocks, std::string* error) {
    const auto it = std::find_if(std::begin(K), std::end(K), [&](const Style& s) { return name == s.name; });
    if (it == std::end(K)) { std::string known; for (const Style& s : K) known += std::string(known.empty() ? "" : ", ") + s.name; set_error(error, "no cliff is called '" + name + "'; there are " + known); return false; }
    const Style& s = *it; Dials& d = d_; film_ = film; salt_ = seed * 733U + 19U; for (const char c : name) salt_ = salt_ * 31U + static_cast<std::uint32_t>(c); salt_ &= 0xFFFFFU;
    d.columns = s.columns; d.dip = s.dip; d.face = s.face; d.bed = s.bed; d.softBed = s.softBed; d.soft = s.soft; d.joint = s.joint; d.joint2 = s.joint2; d.loose = s.loose; d.skew = s.skew; d.ragged = s.ragged; d.recess = s.recess; d.missing = s.missing; d.fold = s.fold; d.foldLength = s.foldLength; d.foldSharp = s.foldSharp; d.arc = s.arc; d.edge = s.edge; d.rough = s.rough; d.rust = s.rust; d.tarnish = s.tarnish; d.streaks = s.streaks; d.white = s.white; d.algae = s.algae; d.fresh = s.fresh; d.rubble = s.rubble; d.grit = s.grit; d.hard = hex(s.hard); d.hard2 = hex(s.hard2); d.softer = hex(s.softer); d.rusty = hex(s.rusty); d.polished = name == "schist";
    rusted_ = settings.contains("rust"); for (std::size_t i = 0; i < 2U; ++i) if (const auto it = settings.find(i == 0U ? "rock_color" : "rock_color2"); it != settings.end()) colored_[i] = it->second;
    if (!take_number(settings, "width", d.width, 1, 60, error) || !take_number(settings, "tall", d.height, 0.5F, 40, error) || !take_number(settings, "follow", d.follow, 0, 0.95F, error) || !take_number(settings, "dip", d.dip, -90, 90, error) || !take_number(settings, "dip_face", d.face, 0, 180, error) || !take_number(settings, "bed", d.bed, 0.03F, 5, error) || !take_number(settings, "thin_bed", d.softBed, 0.01F, 1, error) || !take_number(settings, "thin_share", d.soft, 0, 0.95F, error) || !take_number(settings, "blocks", blocks, 0.2F, 5, error) || !take_number(settings, "loose", d.loose, 0, 1, error) || !take_number(settings, "skew", d.skew, -45, 45, error) ||
        !take_number(settings, "ragged", d.ragged, 0, 3, error) || !take_number(settings, "recess", d.recess, 0, 1, error) || !take_number(settings, "missing", d.missing, 0, 1, error) || !take_number(settings, "lean", d.lean, -0.4F, 1, error) || !take_number(settings, "fold", d.fold, 0, 5, error) || !take_number(settings, "fold_length", d.foldLength, 0.3F, 30, error) || !take_number(settings, "fold_sharp", d.foldSharp, 0, 1, error) || !take_number(settings, "fan", d.arc, 0, 1.2F, error) ||
        !take_number(settings, "edge", d.edge, 0, 0.5F, error) || !take_number(settings, "rough", d.rough, 0, 0.2F, error) || !take_number(settings, "rust", d.rust, 0, 1, error) || !take_number(settings, "tarnish", d.tarnish, 0, 1, error) || !take_number(settings, "streaks", d.streaks, 0, 1, error) || !take_number(settings, "white", d.white, 0, 1, error) || !take_number(settings, "algae", d.algae, 0, 1, error) || !take_number(settings, "fresh", d.fresh, 0, 1, error) || !take_number(settings, "rubble", d.rubble, 0, 2000, error) || !take_number(settings, "grit", d.grit, 0, 1, error) ||
        !take_color(settings, "rock_color", d.hard, error) || !take_color(settings, "rock_color2", d.hard2, error) || !take_color(settings, "thin_color", d.softer, error) || !take_color(settings, "rust_color", d.rusty, error)) return false;
    d.grainy = name == "granite" || name == "pegmatite"; return true;
}
void Cliff::turn_frame() {
    const Dials& d = d_; const float dip = d.dip / 57.29578F, face = d.face / 57.29578F; N_ = {std::sin(dip) * std::sin(face), std::cos(dip), std::sin(dip) * std::cos(face)}; A_ = cross3(N_, {0, 0, 1}); A_ = length3(A_) < 0.05F ? Float3{1, 0, 0} : unit3(A_); C_ = cross3(A_, N_); if (C_.z < 0.0F && std::abs(C_.z) > 0.01F) { C_ = C_ * -1.0F; }
}
void Cliff::lay_beds(Float3 low, Float3 high, Rolls& r) { // hard beds with packets of thin ones between
    const Dials& d = d_; std::uint32_t mate = salt_ + 991U; float at = low.y; geology::LayerMemory size(d.follow, -1.3F, 1.3F), shade(d.follow, 0.0F, 1.0F), out(0.6F * d.follow, -0.5F, 0.8F), thin(d.follow, 0.45F, 1.7F); // each bed takes after the one below
    while (at < high.y) {
        const float thick = d.bed * std::lerp(1.0F, std::pow(2.0F, size.next(r(-1.3F, 1.3F))), 0.35F + 0.65F * d.loose); if (r() < (d.bed > 0.36F ? 0.22F : 0.38F)) mate = static_cast<std::uint32_t>(r() * 4.0e9F); const float tint = shade.next(r()), stick = out.next(r(-0.5F, 0.8F)); beds_.push_back({at, at + thick, false, tint, stick, static_cast<std::uint32_t>(r() * 4.0e9F), mate}); at += thick;
        if (d.soft > 0.01F && r() < 0.35F + d.soft) { const float packet = thick * d.soft / (1.0F - d.soft) * r(0.5F, 1.9F); const float tone = r(); for (const float end = at + packet; at < end;) { const float t = d.softBed * thin.next(r(0.45F, 1.7F)); beds_.push_back({at, at + t, true, std::clamp(tone + r(-0.25F, 0.25F), 0.0F, 1.0F), 0.0F, static_cast<std::uint32_t>(r() * 4.0e9F), mate}); at += t; } }
    }
}
// `granite=NAME` or `marble=NAME`, with every setting that starts with `granite_` or `marble_`: the stone that this face is cut from
bool Cliff::take_stone(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float metres, Float3 middle, std::string* error) {
    std::string kind = Wall::knows(name) ? Wall::stone(name) : name == "granite" || name == "pegmatite" ? "granite" : "plain"; const std::string word = settings.contains("marble") ? "marble" : "granite", start = word + "_"; if (const auto it = settings.find(word); it != settings.end()) { kind = it->second; settings.erase(it); }
    if (kind == "plain") { if (!wall_) return true; set_error(error, "cliff:" + name + " needs a stone: granite=NAME"); return false; }
    std::map<std::string, std::string> own; for (auto it = settings.begin(); it != settings.end();) if (it->first.starts_with(start)) { own.emplace(it->first.substr(start.size()), it->second); it = settings.erase(it); } else ++it;
    if (!colored_[0].empty() && !own.contains("light_color")) own.emplace("light_color", colored_[0]); if (!colored_[1].empty() && !own.contains("second_color")) own.emplace("second_color", colored_[1]); // the colours of the face count here too
    std::string why; auto again = own; auto fine = std::make_shared<Granite>(), wide = std::make_shared<Granite>(); if (!fine->grow(kind, own, metres, kTile / 2048.0F, seed, &why) || !wide->grow(kind, again, metres, film_ ? 0.008F : 0.016F, seed, &why)) { set_error(error, why.starts_with("no granite") ? why + ", plain" : start + why); return false; }
    for (auto& [k, v] : own) settings.emplace(start + k, v); // unknown: named to the user as they wrote it
    if (kind != "granite" && !rusted_) d_.rust *= 0.45F; // or iron would hide the pattern
    grains_ = std::move(fine); stone_ = std::move(wide); stoneMiddle_ = middle; d_.grainy = false; return true;
}
bool Cliff::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    if (Wall::knows(name)) { // no blocks: one skin, with the maps and the stone of the other faces
        film_ = film; salt_ = seed * 733U + 19U; wall_ = std::make_unique<Wall>(); if (!wall_->take(name, settings, film, seed, error)) return false; const auto& w = wall_->dials(); d_.width = w.width; d_.height = w.tall; d_.rust = 0.15F; d_.polished = false;
        return take_stone(name, settings, seed, std::max(w.width, w.tall), wall_->middle(), error) && wall_->finish(stone_, error); }
    if (const auto all = cliff_names(); std::find(all.begin(), all.end(), name) == all.end()) { std::string known; for (const std::string& n : all) known += (known.empty() ? "" : ", ") + n; set_error(error, "no cliff is called '" + name + "'; there are " + known); return false; }
    float blocks = 1.0F; if (!start(name, settings, film, seed, blocks, error)) return false; Dials& d = d_; if (!take_stone(name, settings, seed, std::max(d.width, d.height), {0, 0.5F * d.height, 0}, error)) return false;
    if (settings.contains("ore")) { auto lode = std::make_unique<Lode>(); if (!lode->take(settings, film, seed, d.width, d.height, error)) return false; lode_ = std::move(lode); }
    PocketDials veins; veins.veins = 0.0F; veins.width = 0.0F; if (name == "pegmatite") { veins = PocketDials{}; veins.size = 0.95F; veins.scattered = 0.35F; }
    if (!take_pocket(settings, veins, error)) return false;
    d.joint *= blocks; d.joint2 *= blocks;
    turn_frame();

    // How far the frame must reach to fill the wall
    Float3 low{1e9F, 1e9F, 1e9F}, high{-1e9F, -1e9F, -1e9F}; const float deep = 1.6F + 2.0F * d.ragged + std::abs(d.lean) * d.height;
    for (int x = 0; x <= 12; ++x) for (int y = 0; y <= 8; ++y) for (int z = 0; z <= 4; ++z) { const Float3 q = back({(static_cast<float>(x) / 12.0F - 0.5F) * 1.2F * d.width, -0.4F + (1.25F * d.height + 0.4F) * static_cast<float>(y) / 8.0F, -deep + (deep + 0.5F + 1.5F * d.ragged) * static_cast<float>(z) / 4.0F}); low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)}; high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)}; }
    low = low - Float3{0.6F, 0.4F, 0.6F}; high = high + Float3{0.6F, 0.4F, 0.6F}; Rolls r{salt_ + 3U};
    if (!d.columns) lay_beds(low, high, r);
    // The blocks that stand, a few rows deep
    const float size = std::max(d.joint, d.joint2); keep_ = (d.columns ? 0.55F : 0.95F) * size + 0.8F * d.missing * (0.35F + 1.1F * size) + 0.35F * std::abs(C_.z < 0.7F ? d.bed : 0.0F) + 0.15F; const float t = d.skew / 57.29578F;
    const auto look = [&](Cell c) { const Float3 m = middle(c), p = place(m); if (p.y < -0.35F || !stands(c, p) || p.z < front(p.x, p.y) - (d.columns || !beds_[static_cast<std::size_t>(c.l)].soft ? keep_ : 0.7F * keep_) - d.recess) return; standing_.emplace(key(c), static_cast<std::uint32_t>(blocks_.size())); blocks_.push_back({c, m, planes(c)}); };
    if (d.columns) { for (int k = static_cast<int>(low.z / (d.joint2 * 0.866F)) - 1; static_cast<float>(k) * d.joint2 * 0.866F < high.z; ++k) for (int i = static_cast<int>(low.x / d.joint) - 1; static_cast<float>(i) * d.joint < high.x; ++i) for (int l = cell_at({site(i, k)[0], low.y, site(i, k)[1]}).l; drum(i, k, l) < high.y; ++l) look({l, i, k}); }
    else for (int l = 0; l < static_cast<int>(beds_.size()); ++l) { const Bed& b = beds_[static_cast<std::size_t>(l)]; float u0 = 1e9F, u1 = -1e9F, w0 = 1e9F, w1 = -1e9F; for (const float x : {low.x, high.x}) for (const float z : {low.z, high.z}) { const float u = x * std::cos(t) + z * std::sin(t), w = z * std::cos(t) - x * std::sin(t); u0 = std::min(u0, u); u1 = std::max(u1, u); w0 = std::min(w0, w); w1 = std::max(w1, w); }
        for (int i = static_cast<int>(std::floor(u0 / spacing(b, false))) - 1; cut(b, i, false) < u1; ++i) for (int k = static_cast<int>(std::floor(w0 / spacing(b, true))) - 1; cut(b, k, true) < w1; ++k) look({l, i, k}); }
    // What nothing holds has fallen: every block must hang together with the ground or the rock behind
    std::vector<std::uint32_t> team(blocks_.size()); for (std::uint32_t i = 0; i < team.size(); ++i) team[i] = i; std::vector<std::uint8_t> held(blocks_.size(), 0U);
    const auto head = [&](std::uint32_t i) { while (team[i] != i) i = team[i] = team[team[i]]; return i; };
    for (std::uint32_t i = 0; i < team.size(); ++i) for (int k = 0; k < 11; ++k) {
        const Block& b = blocks_[i]; const float a = kTurn * static_cast<float>(k) / 8.0F; const Float3 way = k == 8 ? Float3{0, 1, 0} : k == 9 ? Float3{0, -1, 0} : k == 10 ? Float3{0, 0, -1} : Float3{std::cos(a), 0, std::sin(a)};
        float far = 9.0F; for (const Plane& p : b.sides) if (const float f = dot3(p.n, way); f > 1.0e-3F) far = std::min(far, (p.h - dot3(p.n, b.middle)) / f);
        const Float3 q = place(b.middle + way * (far + 0.04F)); if (q.y < 0.05F || this->deep(q)) { held[head(i)] = 1U; continue; }
        if (const auto it2 = standing_.find(key(cell_at(back(q)))); it2 != standing_.end()) { const auto x = head(i), y = head(it2->second); if (x != y) { team[x] = y; held[y] = held[y] | held[x]; } }
    }
    std::vector<Block> stay; standing_.clear(); for (std::uint32_t i = 0; i < team.size(); ++i) if (held[head(i)] != 0U) { standing_.emplace(key(blocks_[i].cell), static_cast<std::uint32_t>(stay.size())); stay.push_back(std::move(blocks_[i])); } blocks_ = std::move(stay);
    if (blocks_.empty()) { set_error(error, "cliff:" + name + " has no rock left: less ragged or missing"); return false; }
    // Rubble: many small pieces and a few large ones, thickest under the wall
    for (int i = 0; i < static_cast<int>(d.rubble * d.width / 7.0F); ++i) {
        const float x = r(-0.5F, 0.5F) * d.width, big = std::min(0.5F * d.bed + 0.10F, 0.36F), sz = 0.018F + big * std::pow(r(), 3.2F), away = r() * r() * (0.9F + 0.12F * d.height); const float a = r() * kTurn, e = r(-0.7F, 0.7F); Bit bit; bit.size = sz; bit.code = static_cast<std::uint32_t>(r() * 4.0e9F); bit.soft = r() < d.soft && !d.columns;
        bit.y = unit3({std::sin(e) * std::cos(a * 3.0F), std::cos(e), std::sin(e) * std::sin(a * 3.0F)}); bit.x = unit3(cross3(bit.y, {std::cos(a), 0.1F, std::sin(a)})); bit.z = cross3(bit.x, bit.y); const float pile = 0.22F * std::max(0.0F, 0.8F - away) * std::min(1.0F, d.rubble / 80.0F); bit.at = {x, pile + sz * 0.28F, front(x, 0.0F) + 0.08F + away}; bits_.push_back(bit);
    }
    if (veins.size > 0.0F || veins.width > 0.0F || veins.veins >= 1.0F || veins.scattered > 0.0F) {
        const Pocket::Solid rock = [this](Float3 p) { return solid(p); }; auto open = std::make_unique<Pocket>(veins, d.width, d.height, salt_, rock); pocket_ = std::move(open); pocket_->fill(rock);
    }
    if (lode_) ores();
    return true;
}

// ---- As the rock of a cave -----------------------------------------------------------------------------------------
// The cave is cut out of the same beds, joints and columns: a block stays when its middle lies in the rock. What is
// left is measured as one field, so the polygons and the voxels of the cave follow the same faces.
namespace { std::size_t slot(std::uint64_t k, std::size_t mask) noexcept { k ^= k >> 31U; k *= 0x9E3779B97F4A7C15ULL; return static_cast<std::size_t>(k >> 24U) & mask; } }
bool Cliff::kept(Cell c) const noexcept { const std::uint64_t k = key(c) + 1U; const std::size_t mask = kept_.size() - 1U; for (std::size_t i = slot(k, mask);; i = (i + 1U) & mask) { if (kept_[i] == k) return true; if (kept_[i] == 0U) return false; } }
bool Cliff::fill(std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, Float3 low, Float3 high, float finest, const Walls& walls, std::string* error) {
    const std::string name = settings.at("rock"); settings.erase("rock"); std::map<std::string, std::string> own; for (auto it = settings.begin(); it != settings.end();) { if (it->first.starts_with("rock_")) { own.emplace(it->first == "rock_color" || it->first == "rock_color2" ? it->first : it->first.substr(5), it->second); it = settings.erase(it); } else ++it; }
    std::string why; float blocks = 1.0F; worn_ = -1.0F; for (const char* k : {"width", "tall", "ragged", "lean", "missing", "fan", "rubble"}) if (own.contains(k)) { set_error(error, std::string("a cave has no dial 'rock_") + k + "'"); return false; }
    if (!take_number(own, "worn", worn_, 0, 1, &why) || !start(name, own, film, seed, blocks, &why)) { set_error(error, why.starts_with("no cliff") ? "no rock is called '" + name + "'; there are" + why.substr(why.find("there are") + 9U) : "rock_" + why); return false; }
    if (!take_stone(name, own, seed, std::max({high.x - low.x, high.y - low.y, high.z - low.z}), (low + high) * 0.5F, &why)) { set_error(error, "rock_" + why); return false; }
    for (auto& [k, v] : own) settings.emplace("rock_" + k, v); // unknown: named to the user as they wrote it
    Dials& d = d_; d.arc = 0.0F; d.height = 0.0F; d.joint *= blocks; d.joint2 *= blocks; d.softBed = std::max(d.softBed, 1.5F * finest); d.bed = std::max(d.bed, 2.5F * finest); d.joint = std::max(d.joint, 4.0F * finest); d.joint2 = std::max(d.joint2, 4.0F * finest); d.edge = std::max(d.edge, 0.30F * finest);
    if (worn_ < 0.0F) worn_ = d.columns ? 0.0F : name == "sandstone" || name == "limestone" || name == "undercut" ? 0.35F : name == "granite" || name == "pegmatite" || name == "schist" ? 0.20F : 0.06F; turn_frame();
    Float3 from{1e9F, 1e9F, 1e9F}, to{-1e9F, -1e9F, -1e9F}; for (int x = 0; x <= 6; ++x) for (int y = 0; y <= 6; ++y) for (int z = 0; z <= 6; ++z) { const Float3 q = back({std::lerp(low.x, high.x, static_cast<float>(x) / 6.0F), std::lerp(low.y, high.y, static_cast<float>(y) / 6.0F), std::lerp(low.z, high.z, static_cast<float>(z) / 6.0F)}); from = {std::min(from.x, q.x), std::min(from.y, q.y), std::min(from.z, q.z)}; to = {std::max(to.x, q.x), std::max(to.y, q.y), std::max(to.z, q.z)}; }
    const Float3 more{0.8F, 0.8F + d.fold, 0.8F}; from = from - more; to = to + more; Rolls r{salt_ + 3U}; if (!d.columns) lay_beds(from, to, r);
    // Blocks near the wall are looked at one by one; farther in all is rock, farther out all is air
    float size = std::max({d.joint, d.joint2, d.columns ? 0.0F : 0.6F * d.bed}), wide = d.columns ? std::max(size, 0.7F * d.bed) : size; for (const Bed& b : beds_) wide = std::max({wide, spacing(b, false), spacing(b, true), b.high - b.low}); margin_ = 0.75F * size + d.recess + 0.10F; reach_ = std::max(0.30F, 3.0F * finest);
    const float look = margin_ + 2.0F * reach_ + 1.5F * wide + 0.2F, t = d.skew / 57.29578F;
    const auto stay = [&](Cell c, std::vector<std::uint64_t>& out) { const float w = walls(place(middle(c))); if (std::abs(w) > look) return; const bool thin = !d_.columns && beds_[static_cast<std::size_t>(c.l)].soft; const float jitter = d_.columns ? 0.30F * size * (roll(c, 41U) - 0.5F) : thin ? d_.recess * (0.35F + 0.9F * roll(c, 41U)) : d_.loose * 0.40F * size * (roll(c, 41U) - 0.5F) - beds_[static_cast<std::size_t>(c.l)].stick * d_.recess; if (w + jitter < 0.0F) out.push_back(key(c) + 1U); };
    const int first = d.columns ? static_cast<int>(from.z / (d.joint2 * 0.866F)) - 1 : 0, last = d.columns ? static_cast<int>(to.z / (d.joint2 * 0.866F)) + 1 : static_cast<int>(beds_.size()) - 1; std::vector<std::vector<std::uint64_t>> found(static_cast<std::size_t>(last - first + 1));
    geo::build_detail::for_slices(last - first + 1, 6U, [&](int n) {
        auto& out = found[static_cast<std::size_t>(n)]; if (d_.columns) { const int k = first + n; for (int i = static_cast<int>(from.x / d_.joint) - 1; static_cast<float>(i) * d_.joint < to.x; ++i) for (int l = cell_at({site(i, k)[0], from.y, site(i, k)[1]}).l; drum(i, k, l) < to.y; ++l) stay({l, i, k}, out); return; }
        const Bed& b = beds_[static_cast<std::size_t>(n)]; float u0 = 1e9F, u1 = -1e9F, w0 = 1e9F, w1 = -1e9F; for (const float x : {from.x, to.x}) for (const float z : {from.z, to.z}) { const float u = x * std::cos(t) + z * std::sin(t), w = z * std::cos(t) - x * std::sin(t); u0 = std::min(u0, u); u1 = std::max(u1, u); w0 = std::min(w0, w); w1 = std::max(w1, w); }
        for (int i = static_cast<int>(std::floor(u0 / spacing(b, false))) - 1; cut(b, i, false) < u1; ++i) for (int k = static_cast<int>(std::floor(w0 / spacing(b, true))) - 1; cut(b, k, true) < w1; ++k) stay({n, i, k}, out); });
    std::size_t count = 0; for (const auto& f : found) count += f.size(); kept_.assign(std::bit_ceil(2U * count + 16U), 0U); const std::size_t mask = kept_.size() - 1U; for (const auto& f : found) for (const std::uint64_t k : f) { std::size_t i = slot(k, mask); while (kept_[i] != 0U) i = (i + 1U) & mask; kept_[i] = k; }
    return true;
}
float Cliff::body(Float3 p, float wall) const noexcept {
    const float far = std::max(std::abs(wall) - margin_, reach_); if (std::abs(wall) > margin_ + reach_) return wall < 0.0F ? -far : far;
    const Float3 q = back(p); const Cell own = cell_at(q); const bool in = wall > margin_ ? false : wall < -margin_ || kept(own); float near = reach_, seam = 9.0F, gape = 9.0F; // to the nearest block of the other kind; to the nearest joint of its own
    const auto other = [&](Cell c, float d) { if (d < near && kept(c) != in) near = d; };
    if (d_.columns) {
        const auto s0 = site(own.i, own.k); const float x0 = q.x - s0[0], z0 = q.z - s0[1], d0 = x0 * x0 + z0 * z0, low = q.y - drum(own.i, own.k, own.l), high = drum(own.i, own.k, own.l + 1) - q.y; other({own.l - 1, own.i, own.k}, low); other({own.l + 1, own.i, own.k}, high); gape = std::min(low, high);
        for (int k = own.k - 2; k <= own.k + 2; ++k) for (int i = own.i - 2; i <= own.i + 2; ++i) {
            if (i == own.i && k == own.k) continue; const auto s = site(i, k); const float x = q.x - s[0], z = q.z - s[1], dx = s[0] - s0[0], dz = s[1] - s0[1], d = (x * x + z * z - d0) / (2.0F * std::sqrt(dx * dx + dz * dz) + 1.0e-6F); seam = std::min(seam, d); if (d >= near) continue;
            const float length = d_.bed * (0.7F + 0.7F * roll({7, i, k}, 3U)); int l = static_cast<int>(std::floor(q.y / length - roll({9, i, k}, 4U))); while (drum(i, k, l) > q.y) --l; while (drum(i, k, l + 1) <= q.y) ++l; other({l, i, k}, d); const float a = q.y - drum(i, k, l), b = drum(i, k, l + 1) - q.y; other({l - 1, i, k}, std::sqrt(d * d + a * a)); other({l + 1, i, k}, std::sqrt(d * d + b * b)); }
        const float depth = 1.6F * d_.edge * soft(2.0F * d_.edge + 0.01F, 0.0F, seam) + 1.2F * d_.edge * soft(1.6F * d_.edge + 0.008F, 0.0F, gape); return (in ? -near : near) + depth;
    }
    const float t = d_.skew / 57.29578F, u = q.x * std::cos(t) + q.z * std::sin(t), w = q.z * std::cos(t) - q.x * std::sin(t);
    const auto bed = [&](int l) { // the blocks of one bed that come near
        const Bed& b = beds_[static_cast<std::size_t>(l)]; const float dy = std::max({b.low - q.y, q.y - b.high, 0.0F}); if (dy >= near) return; const auto find = [&](float v, bool second) { int i = static_cast<int>(std::floor(v / spacing(b, second))); while (cut(b, i, second) > v) --i; while (cut(b, i + 1, second) <= v) ++i; return i; };
        const int ci = l == own.l ? own.i : find(u, false), ck = l == own.l ? own.k : find(w, true); std::array<float, 3> du{}, dw{}; du[0] = u - cut(b, ci, false); du[2] = cut(b, ci + 1, false) - u; dw[0] = w - cut(b, ck, true); dw[2] = cut(b, ck + 1, true) - w;
        if (l == own.l) { seam = std::min({du[0] / (0.4F + open(b, ci, false)), du[2] / (0.4F + open(b, ci + 1, false)), dw[0] / (0.4F + open(b, ck, true)), dw[2] / (0.4F + open(b, ck + 1, true))}); }
        for (int k = 0; k < 3; ++k) for (int i = 0; i < 3; ++i) { if (l == own.l && i == 1 && k == 1) continue; const float x = du[static_cast<std::size_t>(i)], z = dw[static_cast<std::size_t>(k)]; other({l, ci + i - 1, ck + k - 1}, std::sqrt(dy * dy + x * x + z * z)); } };
    bed(own.l); for (int l = own.l - 1; l >= 0 && q.y - beds_[static_cast<std::size_t>(l)].high < near; --l) bed(l); for (int l = own.l + 1; l < static_cast<int>(beds_.size()) && beds_[static_cast<std::size_t>(l)].low - q.y < near; ++l) bed(l);
    const Bed& b = beds_[static_cast<std::size_t>(own.l)]; gape = std::min(q.y - b.low, b.high - q.y); const float edge = b.soft ? 0.5F * d_.edge : d_.edge; return (in ? -near : near) + 1.5F * edge * soft(1.8F * edge + 0.008F, 0.0F, seam) + 1.1F * edge * soft(1.4F * edge + 0.006F, 0.0F, gape);
}
Cliff::Face Cliff::face_at(Float3 p, Float3 n) const noexcept {
    Face f; f.at = back(p); f.n = {dot3(n, A_), dot3(n, N_), dot3(n, C_)}; const Cell c = cell_at(f.at); f.thin = !d_.columns && beds_[static_cast<std::size_t>(c.l)].soft; f.bedding = std::abs(f.n.y) > 0.72F; const float tone = d_.columns ? roll(c, 61U) : beds_[static_cast<std::size_t>(c.l)].tone; float rim = 0.2F;
    if (!d_.columns) { const Bed& b = beds_[static_cast<std::size_t>(c.l)]; const float t = d_.skew / 57.29578F, u = f.at.x * std::cos(t) + f.at.z * std::sin(t), w = f.at.z * std::cos(t) - f.at.x * std::sin(t); rim = std::min({u - cut(b, c.i, false), cut(b, c.i + 1, false) - u, w - cut(b, c.k, true), cut(b, c.k + 1, true) - w}); }
    f.color = paint(p, n, c, f.bedding ? 'b' : 'j', f.thin, tone, rim); return f;
}

// ---- Ore ---
void Cliff::raise(Builder& b, const Three& t, std::uint32_t vein, float fine) const {
    // Halved until small, by the length of each edge alone, so that neighbours still meet
    std::array<float, 3> e{}; std::size_t w = 0; for (std::size_t i = 0; i < 3U; ++i) { e[i] = length3(t[(i + 1U) % 3U].p - t[i].p); if (e[i] > e[w]) w = i; }
    if (e[w] > fine) { const std::size_t j = (w + 1U) % 3U, k = (w + 2U) % 3U; const Corner m = middle_of(t[w], t[j], 0.5F); raise(b, Three{t[w], m, t[k]}, vein, fine); raise(b, Three{m, t[j], t[k]}, vein, fine); return; }
    const Float3 mid = (t[0].p + t[1].p + t[2].p) * (1.0F / 3.0F); const bool ore = lode_->ore(mid) < 0.0F; const Ore& kind = lode_->pieces(); auto& to = b.parts[vein + (ore ? 1U : 0U)];
    for (const Corner& c : t) {
        const Float3 n = unit3(c.n), x = unit3(cross3(n, std::abs(n.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0})), y = cross3(n, x); const auto up = [&](Float3 p) { return lode_->lift(p, lode_->vein(p)); }; const float h = up(c.p), s = 0.008F; const Float3 slope = x * ((up(c.p + x * s) - h) / s) + y * ((up(c.p + y * s) - h) / s), p = c.p + n * h, m = unit3(n - slope * 0.85F);
        const float room = lode_->hollow(c.p), light = c.l * (1.0F - 0.50F * room) * std::clamp(1.0F + 6.0F * h, 0.55F, 1.0F), k = clouds3(c.p * 3.0F, salt_ + 97U), scale = ore ? kTile / kind.tile() : 1.0F, iron = 0.7F * kind.dials().rust * soft(0.50F, 0.66F, clouds3(c.p * 6.0F, salt_ + 98U));
        const Float3 color = ore ? mix(kind.shine(kind.dials().metal, light, k) * (0.72F + 0.5F * k), kind.dials().rusty, 0.8F * iron) : mix(lode_->dials().gangue * (2.3F * (0.62F + 0.6F * k)), kind.dials().rusty * 1.7F, iron); to.indices.push_back(static_cast<std::uint32_t>(to.vertices.size())); to.vertices.push_back({p.x, p.y, p.z, pack_normal(m), c.u * scale, c.v * scale, pack_color(color, 0.0F), byte_of(std::clamp(light, 0.0F, 1.0F))});
    }
}
// Crystals stand on the very surface that is drawn: the blocks at the vein are made once to find it
void Cliff::ores() {
    lode_->place([this](Float3 p) { return solid(p); }); std::vector<std::size_t> hit; for (std::size_t i = 0; i < blocks_.size(); ++i) if (lode_->vein(place(blocks_[i].middle)) < Lode::kNear + 0.6F * std::max({d_.joint, d_.joint2, d_.bed})) hit.push_back(i);
    struct Found { std::vector<Ore::Spot> vein, rock; }; std::vector<Found> found(hit.size()); const std::uint32_t part = vein_part(); const float step = (film_ ? 0.06F : 0.095F) * std::sqrt(std::max(d_.width * d_.height, 14.0F) / 28.0F);
    geo::build_detail::for_slices(static_cast<int>(hit.size()), 6U, [&](int which) {
        const Block& k = blocks_[hit[static_cast<std::size_t>(which)]]; Found& f = found[static_cast<std::size_t>(which)]; Builder b{part + 5U}; const bool thin = !d_.columns && beds_[static_cast<std::size_t>(k.cell.l)].soft; mesh(b, k.sides, k.middle, thin, step * (thin ? 1.8F : 1.0F), d_.rough, static_cast<std::uint32_t>(roll(k.cell, 62U) * 4.0e9F), [&](Float3 q) { return place(q); }, [](Float3, Float3, char, float) { return Float3{}; }, true, 4, Skin{-1, -1.0F, 1.0F, false, true});
        for (std::uint32_t p = 0; p < part + 2U; ++p) { if (p >= 3U && p < part) continue; const auto& from = b.parts[p]; for (std::size_t i = 0; i + 2U < from.indices.size(); i += 3U) {
            std::array<Float3, 3> c; Float3 n{}; float light = 0.0F; for (std::size_t j = 0; j < 3U; ++j) { const PlantVertex& v = from.vertices[from.indices[i + j]]; c[j] = {v.x, v.y, v.z}; n = n + unpack_normal(v.normal); light += static_cast<float>(v.shade & 255U) / 765.0F; } n = unit3(n);
            const auto put = [&](const auto& self, Float3 x, Float3 y, Float3 z) -> void {
                const float a = length3(y - x), e = length3(z - y), g = length3(x - z); if (std::max({a, e, g}) > 0.045F) { if (a >= e && a >= g) { const Float3 m = (x + y) * 0.5F; self(self, x, m, z); self(self, m, y, z); } else if (e >= g) { const Float3 m = (y + z) * 0.5F; self(self, x, y, m); self(self, x, m, z); } else { const Float3 m = (z + x) * 0.5F; self(self, x, y, m); self(self, m, y, z); } return; }
                Ore::Spot s; s.at = (x + y + z) * (1.0F / 3.0F); s.out = n; s.area = 0.5F * length3(cross3(y - x, z - x)); s.light = light; if (s.at.y < 0.02F) return; if (p >= part) { s.ore = p == part + 1U ? 1.0F : 0.0F; s.hole = lode_->hollow(s.at); f.vein.push_back(s); } else if (const float far = lode_->vein(s.at); far > 0.0F && far < Lode::kNear) { const float w = 1.0F - far / Lode::kNear; s.ore = w * w * soft(0.42F, 0.62F, clouds3(s.at * 5.0F, salt_ + 99U)); if (s.ore > 0.0F) f.rock.push_back(s); }
            }; put(put, c[0], c[1], c[2]);
        } }
    });
    Found all; for (Found& f : found) { all.vein.insert(all.vein.end(), f.vein.begin(), f.vein.end()); all.rock.insert(all.rock.end(), f.rock.begin(), f.rock.end()); } if (!all.vein.empty()) lode_->pieces().cover(all.vein, all.rock, lode_->dials().scattered);
}
std::shared_ptr<const PlantCrystals> Cliff::crystals() const {
    std::vector<Prism> all; if (pocket_) all = pocket_->prisms(); if (lode_) { const auto& more = lode_->pieces().prisms(); all.insert(all.end(), more.begin(), more.end()); } if (all.empty()) return nullptr; return crystal_scene(all, pocket_ ? pocket_->dials() : lode_->pieces().look(), salt_ + 701U, 0.1F);
}

// ---- Colour --------------------------------------------------------------------------------------------------------
Float3 Cliff::paint(Float3 p, Float3 n, Cell c, char kind, bool soft_, float tone, float edge) const noexcept {
    const Dials& d = d_; const float big = clouds3(p * 0.75F, salt_ + 51U), mid = clouds3(p * 3.1F, salt_ + 53U), fine = clouds3(p * 11.0F, salt_ + 55U), own = roll(c, 51U), face = roll(c, kind == 'b' ? 52U : 53U);
    Float3 color = soft_ ? mix(d.softer, mix(d.softer, d.hard2, 0.5F), tone) : d.grit > 0.5F ? mix(tone < 0.45F ? d.hard : tone < 0.75F ? d.hard2 : mix(d.hard, d.rusty, 0.5F), d.hard, 0.25F * mid) : mix(d.hard, d.hard2, std::clamp(0.6F * tone + 0.8F * (mid - 0.3F), 0.0F, 1.0F));
    color = color * (soft_ ? 0.42F + 0.95F * own * own + 0.3F * (fine - 0.25F) : 0.78F + 0.26F * own + 0.36F * (fine - 0.25F)); if (soft_ && face > 0.6F) color = Float3{color.x * 0.88F, color.y * 0.98F, color.z * 1.16F}; const bool fresh = own * 0.99F < d.fresh * 0.6F && kind != 'b';
    if (stone_ && !soft_) { color = stone_->broad(p - stoneMiddle_) * (0.90F + 0.13F * own + 0.16F * (fine - 0.25F)); }
    // Weather takes old faces: iron comes out of the joints, bedding planes tarnish
    const float weather = fresh ? 0.12F : 1.0F, iron = std::clamp(d.rust * 1.25F - 0.98F + 1.35F * big + 1.15F * (face - 0.5F) + 0.75F * (mid - 0.5F) + (kind == 'j' ? 0.12F : -0.10F) + 0.35F * d.rust * soft(0.07F, 0.0F, edge) - (soft_ ? 0.42F : 0.0F), 0.0F, 1.0F) * weather;
    const Float3 rust = mix(mix(pale(d.rusty, 0.22F), hex(0x7A3A1C), soft(0.35F, 0.75F, clouds3(p * 2.2F + Float3{5, 1, 2}, salt_ + 57U))), hex(0xC79A55), 0.45F * soft(0.52F, 0.8F, clouds3(p * 4.5F, salt_ + 59U)));
    color = mix(color, rust * (0.72F + 0.5F * fine), soft(0.34F, 0.56F, iron) * 0.84F);
    if (d.tarnish > 0.0F) { const float t = clouds3(p * 1.7F + Float3{0, 0, 9}, salt_ + 61U), v = clouds3(p * 5.0F, salt_ + 63U); const Float3 sheen = t < 0.42F ? hex(0x7C86A0) : t < 0.55F ? hex(0x8A7688) : t < 0.66F ? hex(0xA98A6C) : hex(0x8FA09A); color = mix(color, sheen * (0.6F + 0.7F * v), d.tarnish * weather * (kind == 'b' ? 0.75F : 0.30F) * soft(0.28F, 0.5F, v)); }
    // Water runs down steep faces and leaves what it carried
    if (d.streaks + d.algae > 0.0F && n.y < 0.75F) {
        const float wander = 0.10F * noise3({p.x * 2.0F, p.y * 1.6F, 1.0F}, salt_ + 65U), a = noise3({(p.x + wander) * 9.0F, p.y * 0.55F, p.z * 6.0F}, salt_ + 67U), b = noise3({(p.x + wander) * 17.0F + 40.0F, p.y * 0.8F, p.z * 9.0F}, salt_ + 69U), wet = soft(0.72F - 0.45F * d.streaks, 1.05F - 0.45F * d.streaks, clouds3({p.x * 0.9F, p.y * 0.35F, 3.0F}, salt_ + 71U) + 0.25F * a) * soft(0.75F, 0.35F, n.y);
        color = color * (1.0F - 0.55F * wet * soft(0.45F, 0.75F, a)); color = mix(color, hex(0xD9D8D2), 0.75F * d.white * wet * soft(0.58F, 0.80F, b)); color = mix(color, rust, 0.7F * d.rust * wet * soft(0.62F, 0.82F, noise3({p.x * 13.0F + 7.0F, p.y * 0.7F, p.z * 7.0F}, salt_ + 73U)));
        color = mix(color, hex(0x5E6B2A), 0.7F * d.algae * soft(0.45F, 0.8F, wet + 0.35F * mid) * soft(0.4F, 0.7F, noise3({p.x * 6.0F, p.y * 0.9F, p.z * 5.0F}, salt_ + 75U)));
    }
    if (lode_) if (const float s = lode_->stain(p); s > 0.0F) color = mix(color, mix(lode_->pieces().dials().rusty, rust, 0.4F) * (0.55F + 0.8F * fine), 0.85F * s);
    if (n.y > 0.5F) color = mix(color, soft_ || d.grit > 0.5F ? hex(0x6B5A45) : pale(color, 0.4F) * 1.25F, 0.45F * soft(0.5F, 0.95F, n.y) * mid * 1.6F); // dust and soil lie on ledges
    return color;
}
PlantInside Cliff::inside(Float3 p) const { if (wall_) { if (!wall_->rock(p)) { PlantInside out; out.air = true; return out; } return {wall_->bare(p), true}; } if (lode_ && lode_->vein(p) < 0.0F) return lode_->inside(p); return {bare(p), true}; }
Float3 Cliff::bare(Float3 p) const { if (pocket_) if (const int k = pocket_->rock(p); k != 0) { const float n = noise3(p * 17.0F, salt_ + 77U); return k == 2 ? hex(0xDAD6CF) * (0.75F + 0.3F * n) : n < 0.33F ? hex(0x77736F) : n > 0.80F ? hex(0x2E2A27) : pocket_->dials().feldspar * (0.65F + 0.5F * n); } const Cell c = cell_at(back(p)); const bool thin = !d_.columns && beds_[static_cast<std::size_t>(c.l)].soft; const float tone = d_.columns ? 0.5F : beds_[static_cast<std::size_t>(c.l)].tone; if (stone_ && !thin) return stone_->broad(p - stoneMiddle_) * (0.84F + 0.32F * noise3(p * 90.0F, salt_ + 79U)); return (thin ? d_.softer : mix(d_.hard, d_.hard2, tone)) * (0.8F + 0.35F * noise3(p * 21.0F, salt_ + 79U)); }

// Share of the sky and of the light around that reaches a point
float Cliff::sky(Float3 whole, Float3 m, int rays) const {
    float open = 0.0F, all = 0.0F; const Float3 side = unit3(cross3(m, std::abs(m.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0})), up = cross3(m, side);
    for (int k = 0; k <= rays; ++k) { const float a = kTurn * static_cast<float>(k) / static_cast<float>(rays); const Float3 way = k == rays ? m : unit3(m * 0.55F + side * std::cos(a) + up * std::sin(a)); const float w = 0.45F + 0.55F * std::max(way.y, 0.0F); for (const float far : {0.05F, 0.16F, 0.42F}) { all += w; const Float3 q = whole + m * 0.015F + way * far; if (q.y > 0.0F && !solid(q)) open += w; else if (q.y > 0.0F) break; } }
    return 0.10F + 0.90F * open / all;
}

// ---- Geometry ------------------------------------------------------------------------------------------------------
template <class Place, class Tint>
void Cliff::mesh(Builder& b, const std::vector<Plane>& sides, Float3 middle, bool soft_, float step, float rough, std::uint32_t code, const Place& place, const Tint& tint, bool cull, int rays, Skin skin) const {
    const float edge = skin.edge >= 0.0F ? skin.edge : soft_ ? 0.35F * d_.edge : d_.edge, wide = std::max({3.0F * edge, 1.5F * rough, 0.004F});
    // Edges wear round and faces break uneven. The push depends only on where a point is, so faces keep meeting.
    const auto worn = [&](Float3 p) {
        const float lump = clouds3(p * (d_.polished ? 1.7F : 5.5F), code & 0xFFFFU), chip = noise3(p * 23.0F, salt_ + 81U), split = noise3({p.x * 4.0F, p.y * (soft_ ? 160.0F : 38.0F), p.z * 4.0F}, salt_ + 83U); Float3 q = p; float slab = 0.0F; if (!soft_ && !d_.polished && edge < 0.05F) { const float st = 3.2F * clouds3({p.x * 3.4F, p.y * 6.0F, p.z * 3.4F}, salt_ + 93U) * 1.6F, whole = std::floor(st); slab = (whole + soft(0.0F, 0.22F, st - whole) - 1.6F) * 0.9F * std::min(rough, 0.02F); } // the break stepped
        const float round = soft(0.04F, 0.06F, edge), spall = std::lerp(0.12F + 1.7F * soft(0.50F, 0.85F, clouds3(p * 3.4F, salt_ + 91U)), 1.0F, round); // worn round, or chipped here and there
        float most = 0.0F, next = 0.0F; if (round > 0.0F) for (const Plane& s : sides) { const float in = s.h - dot3(s.n, p); if (in >= wide) continue; const float f = 1.0F - std::max(in, 0.0F) / wide; if (f > most) { next = most; most = f; } else next = std::max(next, f); }
        for (const Plane& s : sides) { const float in = s.h - dot3(s.n, p); if (in >= wide) continue; const float f = 1.0F - std::max(in, 0.0F) / wide; if (s.kind == 'j') q = q - s.n * (slab * std::min(1.0F, 2.0F * f)); const float deep = std::lerp(s.open, 1.0F, round) * edge * std::lerp(0.35F + 1.3F * chip * chip, 0.95F, round) * spall * std::lerp(1.0F, f >= most ? next * next : most * most, round) + rough * spall * std::min(1.0F, 0.25F + s.open) * (s.kind == 'b' ? 0.35F * lump : 1.1F * lump + 0.8F * split); q = q - s.n * (deep * f * f + (s.kind == 'j' ? rough * 1.6F * (lump - 0.5F) * (1.0F - f) * f * 4.0F : 0.0F)); }
        return q;
    };
    for (std::size_t f = 0; f < sides.size(); ++f) {
        const Plane& s = sides[f]; const Float3 other = std::abs(s.n.y) < 0.85F ? Float3{0, 1, 0} : Float3{1, 0, 0}, X = unit3(cross3(other, s.n)), Y = cross3(s.n, X), on = s.n * s.h + (middle - s.n * dot3(s.n, middle));
        std::vector<Float3> ring{on - X * 9.0F - Y * 9.0F, on + X * 9.0F - Y * 9.0F, on + X * 9.0F + Y * 9.0F, on - X * 9.0F + Y * 9.0F};
        for (std::size_t g = 0; g < sides.size() && !ring.empty(); ++g) { if (g == f) continue; std::vector<Float3> next; for (std::size_t i = 0; i < ring.size(); ++i) { const Float3 a = ring[i], c = ring[(i + 1U) % ring.size()]; const float da = dot3(sides[g].n, a) - sides[g].h, dc = dot3(sides[g].n, c) - sides[g].h; if (da <= 0.0F) next.push_back(a); if ((da < 0.0F && dc > 0.0F) || (da > 0.0F && dc < 0.0F)) next.push_back(a + (c - a) * (da / (da - dc))); } ring = std::move(next); }
        if (ring.size() < 3U) continue; Float3 hub{}; float longest = 0.0F, reach = 0.0F; for (std::size_t i = 0; i < ring.size(); ++i) { hub = hub + ring[i]; longest = std::max(longest, length3(ring[(i + 1U) % ring.size()] - ring[i])); } hub = hub * (1.0F / static_cast<float>(ring.size())); for (const Float3& p : ring) reach = std::max(reach, length3(p - hub)); if (reach < 0.004F) continue;
        if (cull) { bool shown = false; for (std::size_t i = 0; i <= 3U * ring.size() && !shown; ++i) { const std::size_t e = i % ring.size(); const Float3 p = (i == 3U * ring.size() ? hub : hub + ((i < ring.size() ? ring[e] : (ring[e] + ring[(e + 1U) % ring.size()]) * 0.5F) - hub) * (i < 2U * ring.size() ? 0.88F : 0.5F)) + s.n * 0.03F; const Float3 w = place(p); shown = w.y > -0.02F && !solid(w); } if (!shown) continue; }
        const int n = std::clamp(static_cast<int>(std::ceil(std::max(reach, 0.7F * longest) / step)), 1, 40); const std::uint32_t part = skin.part >= 0 ? static_cast<std::uint32_t>(skin.part) : soft_ ? 2U : s.kind == 'b' ? 1U : 0U; auto& to = b.parts[part]; const auto first = static_cast<std::uint32_t>(to.vertices.size());
        // Rings of points from the middle out
        const auto sidesN = static_cast<int>(ring.size()); std::vector<Float3> at, normals; at.reserve(static_cast<std::size_t>(1 + sidesN * n * (n + 1) / 2)); at.push_back(hub); for (int k = 1; k <= n; ++k) { const float q = static_cast<float>(k) / static_cast<float>(n), t = n > 2 ? 1.0F - std::pow(1.0F - q, 1.35F) : q; for (int e = 0; e < sidesN; ++e) for (int j = 0; j < k; ++j) { const Float3 rim = ring[static_cast<std::size_t>(e)] * (1.0F - static_cast<float>(j) / static_cast<float>(k)) + ring[static_cast<std::size_t>((e + 1) % sidesN)] * (static_cast<float>(j) / static_cast<float>(k)); at.push_back(hub + (rim - hub) * t); } }
        std::vector<std::uint32_t> tri; const auto id = [&](int k, int e, int j) { if (k == 0) return 0; const int count = sidesN * k; return 1 + sidesN * k * (k - 1) / 2 + ((e * k + j) % count + count) % count; };
        for (int k = 1; k <= n; ++k) for (int e = 0; e < sidesN; ++e) for (int j = 0; j < k; ++j) { tri.insert(tri.end(), {static_cast<std::uint32_t>(id(k - 1, e, j)), static_cast<std::uint32_t>(id(k, e, j)), static_cast<std::uint32_t>(id(k, e, j + 1))}); if (j + 1 < k) tri.insert(tri.end(), {static_cast<std::uint32_t>(id(k - 1, e, j)), static_cast<std::uint32_t>(id(k, e, j + 1)), static_cast<std::uint32_t>(id(k - 1, e, j + 1))}); }
        std::vector<Float3> spot(at.size()); for (std::size_t i = 0; i < at.size(); ++i) spot[i] = place(worn(at[i])); normals.assign(at.size(), {});
        const Float3 outward = place(hub + s.n * 0.01F) - place(hub); for (std::size_t i = 0; i < tri.size(); i += 3U) { Float3 m = cross3(spot[tri[i + 1U]] - spot[tri[i]], spot[tri[i + 2U]] - spot[tri[i]]); if (dot3(m, outward) < 0.0F) { std::swap(tri[i + 1U], tri[i + 2U]); m = m * -1.0F; } for (std::size_t k = 0; k < 3U; ++k) normals[tri[i + k]] = normals[tri[i + k]] + m; }
        const float shiftU = chance(code + 101U) + 0.37F * static_cast<float>(f), shiftV = soft_ || d_.polished ? 0.0F : chance(code + 102U); const Float3 V = std::abs(s.n.y) < 0.85F ? Float3{0, 1, 0} : Float3{0, 0, 1}, U = unit3(cross3(V, s.n));
        for (std::size_t i = 0; i < at.size(); ++i) {
            const Float3 m = unit3(normals[i]); float rim = 9.0F; for (std::size_t g = 0; g < sides.size(); ++g) if (g != f) rim = std::min(rim, sides[g].h - dot3(sides[g].n, at[i]));
            // Light that the neighbours keep out
            const float light = cull ? sky(place(at[i]), m, rays) : skin.shade ? sky(spot[i], m, rays) : 0.85F; const Float3 color = tint(spot[i], m, s.kind, rim) * (1.0F / kGrey);
            to.vertices.push_back({spot[i].x, spot[i].y, spot[i].z, pack_normal(m), (dot3(at[i], U) / kTile + shiftU) * skin.uv, (dot3(at[i], V) / kTile + shiftV) * skin.uv, pack_color(color, 0.0F), byte_of(light)});
        }
        if (skin.cut) { // open the pocket, then give veins their own stone
            bool touched = false; for (const Float3& p : spot) touched = touched || (pocket_ && pocket_->near(p, 0.6F * step)) || (lode_ && lode_->vein(p) < 0.6F * step);
            if (touched) {
                const std::vector<PlantVertex> made(to.vertices.begin() + static_cast<std::ptrdiff_t>(first), to.vertices.end()); to.vertices.resize(first); Builder::Part none; Gather rock{b.parts[part], {}}, coarse{pocket_ ? b.parts[3] : none, {}}, thin{pocket_ ? b.parts[4] : none, {}}; const float rubbly = std::max(0.30F * step, film_ ? 0.014F : 0.028F); const float fine = std::max(0.16F * step, film_ ? 0.010F : 0.018F);
                const auto corner = [&](std::uint32_t i) { const PlantVertex& v = made[i]; return Corner{{v.x, v.y, v.z}, unpack_normal(v.normal), unpack_color(v.color), v.u, v.v, static_cast<float>(v.shade & 255U) / 255.0F}; };
                const auto stone = [&](Corner c) { const float k = 0.72F + 0.5F * clouds3(c.p * 2.6F, salt_ + 97U); c.c = Float3{k, k, k} * 1.55F; return c; };
                const auto plain = [&](const Three& t) { if (!lode_) { rock.add(t, 1.0F); return; } split_by(t, [&](Float3 p) { return lode_->vein(p); }, std::min(fine, rubbly), true, [&](const Three& q, bool in) { if (in) raise(b, q, vein_part(), rubbly); else rock.add(q, 1.0F); }); };
                for (std::size_t i = 0; i < tri.size(); i += 3U) if (!pocket_) plain(Three{corner(tri[i]), corner(tri[i + 1U]), corner(tri[i + 2U])}); else split_by(Three{corner(tri[i]), corner(tri[i + 1U]), corner(tri[i + 2U])}, [&](Float3 p) { return pocket_->hollow(p); }, fine, true, [&](const Three& t, bool in) {
                    if (!in) split_by(t, [&](Float3 p) { return pocket_->coarse(p); }, fine, true, [&](const Three& k, bool vein) {
                        if (vein) { coarse.add({stone(k[0]), stone(k[1]), stone(k[2])}, 1.0F); return; }
                        split_by(k, [&](Float3 p) { return pocket_->pale(p); }, fine, true, [&](const Three& q, bool quartz) { if (quartz) thin.add({stone(q[0]), stone(q[1]), stone(q[2])}, 1.0F); else plain(q); });
                    });
                });
                continue;
            }
        }
        for (const auto i : tri) to.indices.push_back(first + i);
    }
}

// The wall of the pocket, where there is rock behind it
void Cliff::line(Builder& b, float step, int rays) const {
    const PocketDials& k = pocket_->dials(); const float small = std::clamp(0.35F * step, film_ ? 0.012F : 0.022F, 0.2F); const int nu = std::clamp(static_cast<int>(3.0F * k.size / small), 12, 220), nv = std::clamp(static_cast<int>(1.7F * k.size / small), 8, 130); const std::uint32_t part = pocket_->geode() ? 4U : 3U; Gather to{b.parts[part], {}};
    std::vector<Corner> grid(static_cast<std::size_t>((nu + 1) * (nv + 1))); const float low = pocket_->floor();
    const auto row = [&](int j) { for (int i = 0; i <= nu; ++i) {
        const float u = static_cast<float>(i % nu) / static_cast<float>(nu), v = static_cast<float>(j) / static_cast<float>(nv); Corner c; c.p = pocket_->wall(u, v); const float e = 0.004F; const Float3 q = c.p; const auto h = [&](Float3 d) { return pocket_->hollow(q + d) - pocket_->hollow(q - d); }; c.n = unit3({h({e, 0, 0}), h({0, e, 0}), h({0, 0, e})}) * -1.0F;
        const float clay = k.clay * soft(low + 0.10F * k.size, low - 0.06F * k.size, c.p.y + 0.10F * (clouds3(c.p * 9.0F, salt_ + 99U) - 0.5F)) * soft(-0.1F, 0.6F, c.n.y), rust = 0.6F * k.stain * soft(0.42F, 0.62F, clouds3(c.p * 4.0F, salt_ + 98U)); c.c = mix(mix(Float3{1.15F, 1.12F, 1.08F}, hex(0xC07A40) * 1.7F, rust), hex(0x9A6A44) * 1.5F, std::min(1.0F, 1.6F * clay)) * 1.25F;
        const Float3 a = std::abs(c.n.y) < 0.7F ? Float3{q.x + q.z, q.y, 0} : Float3{q.x, q.z, 0}; c.u = a.x / Pocket::kVeinTile; c.v = a.y / Pocket::kVeinTile; c.l = sky(q, c.n, rays); grid[static_cast<std::size_t>(j * (nu + 1) + i)] = c;
    } };
    for (int j = 0; j <= nv; ++j) row(j);
    const auto backed = [&](Float3 p) { const Float3 out = unit3(p - pocket_->middle()); return solid(p + out * 0.012F) || solid(p + out * 0.03F) ? -1.0F : 1.0F; };
    const auto put = [&](Corner a, Corner c, Corner d) { const Float3 n = cross3(c.p - a.p, d.p - a.p); if (length3(n) < 1.0e-10F) return; if (dot3(n, a.n) < 0.0F) std::swap(c, d); split_by(Three{a, c, d}, backed, 0.7F * small, false, [&](const Three& t, bool in) { if (in) to.add(t, 1.0F); }); };
    for (int j = 0; j < nv; ++j) for (int i = 0; i < nu; ++i) { const auto at = [&](int x, int y) { return grid[static_cast<std::size_t>(y * (nu + 1) + x)]; }; put(at(i, j), at(i + 1, j), at(i + 1, j + 1)); put(at(i, j), at(i + 1, j + 1), at(i, j + 1)); }
}

void Cliff::build(Builder& b, int level) const {
    if (wall_) { wall_->build(b, level); return; }
    const auto l = static_cast<std::size_t>(level); const float step = (!stone_ ? 1.0F : stone_->plain() ? 0.6F : film_ ? 0.55F : 0.28F) * (film_ ? std::array<float, 4>{0.035F, 0.08F, 0.2F, 0.6F}[l] : std::array<float, 4>{0.095F, 0.22F, 0.6F, 2.0F}[l]), scale = std::sqrt(std::max(d_.width * d_.height, 14.0F) / 28.0F), rough = level > 1 ? 0.3F * d_.rough : d_.rough;
    const std::size_t kinds = lode_ ? vein_part() + 5U : pocket_ ? 6U : 3U; constexpr std::size_t kTeams = 6U; std::vector<Builder> teams(kTeams, Builder{kinds}); const auto work = [&](std::size_t team) {
        const std::size_t from = blocks_.size() * team / kTeams, to = blocks_.size() * (team + 1U) / kTeams;
        for (std::size_t i = from; i < to; ++i) { const Block& k = blocks_[i]; const bool thin = !d_.columns && beds_[static_cast<std::size_t>(k.cell.l)].soft; const float tone = d_.columns ? roll(k.cell, 61U) : beds_[static_cast<std::size_t>(k.cell.l)].tone; const auto code = static_cast<std::uint32_t>(roll(k.cell, 62U) * 4.0e9F);
            mesh(teams[team], k.sides, k.middle, thin, step * scale * (thin ? 1.8F : 1.0F), rough, code, [&](Float3 q) { return place(q); }, [&](Float3 p, Float3 n, char kind, float rim) { return paint(p, n, k.cell, kind, thin, tone, rim); }, true, film_ ? 6 : level == 0 ? 4 : 3, Skin{-1, -1.0F, 1.0F, false, pocket_ || lode_}); }
        for (std::size_t i = team; i < bits_.size(); i += kTeams) { const Bit& t = bits_[i]; if (t.size * 10.0F < step * scale) continue; Rolls r{t.code}; std::vector<Plane> sides; const Float3 half = t.soft ? Float3{1.0F, 0.22F, 0.75F} : Float3{r(0.7F, 1.0F), r(0.4F, 0.8F), r(0.5F, 0.9F)};
            for (const Float3 n : {Float3{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}) { const Float3 m = unit3(n + Float3{r(-0.25F, 0.25F), r(-0.2F, 0.2F), r(-0.25F, 0.25F)}); sides.push_back({m, t.size * std::abs(n.x * half.x + n.y * half.y + n.z * half.z), n.y != 0.0F ? 'b' : 'j'}); } for (int k = 0; k < 3; ++k) { const Float3 m = unit3({r(-1, 1), r(-0.7F, 0.7F), r(-1, 1)}); sides.push_back({m, t.size * r(0.62F, 0.9F), 'j'}); }
            const Cell c{static_cast<int>(i), 77, 5}; const float tone = r(); mesh(teams[team], sides, {}, t.soft, std::max(step * scale * 0.7F, t.size * 0.5F), std::min(rough, 0.12F * t.size), t.code, [&](Float3 q) { return t.at + t.x * q.x + t.y * q.y + t.z * q.z; }, [&](Float3 p, Float3 n, char kind, float rim) { return paint(p, n, c, kind, t.soft, tone, rim); }, false, 1); }
        if (!pocket_) return;
        const auto& grown = pocket_->blocks(); const Float3 body = pocket_->dials().feldspar; const float low = pocket_->floor(), clay = pocket_->dials().clay;
        for (std::size_t i = team; i < grown.size(); i += kTeams) { // feldspar: a prism with slanting ends
            const Pocket::Block& t = grown[i]; if (t.w * 9.0F < step * scale) continue; Rolls r{t.code}; std::vector<Plane> sides; const auto side = [&](Float3 n, float h) { sides.push_back({unit3(n), h, 'j', 1.0F}); };
            side({0, 0, 1}, 0.78F * t.t); side({0, 0, -1}, 0.78F * t.t); for (const float x : {1.0F, -1.0F}) for (const float z : {0.56F, -0.56F}) side({x, 0, z}, 0.86F * t.w * r(0.92F, 1.06F)); side({-0.44F, 0.9F, 0}, 0.86F * t.l); side({0.44F, -0.9F, 0}, 0.86F * t.l); if (r() < 0.7F) side({0.64F, 0.77F, 0}, t.l * r(0.86F, 1.08F)); if (r() < 0.25F) side({r(-0.6F, 0.6F), 1.0F, r(-0.6F, 0.6F)}, t.l * r(0.35F, 0.8F));
            const float tone = r(0.86F, 1.10F), warm = r(), fine = std::max(t.w * (film_ ? 0.22F : 0.6F), 0.25F * step * scale * (film_ ? 0.4F : 1.0F));
            mesh(teams[team], sides, {}, false, fine, 0.035F * t.w, t.code, [&](Float3 q) { return t.at + t.x * q.x + t.y * q.y + t.z * q.z; }, [&](Float3 p, Float3 n, char, float rim) {
                Float3 c = mix(body, mix(body, hex(0xDDB29C), 0.55F), warm) * tone * (1.0F + 0.10F * soft(0.10F, 0.0F, rim / t.w)); const float dirt = t.fallen ? 0.25F : std::clamp(clay * soft(low + 0.16F, low - 0.02F, p.y) * soft(-0.3F, 0.7F, n.y) * 1.1F + 0.45F * clay * soft(0.58F, 0.76F, clouds3(p * 7.0F, salt_ + 95U)), 0.0F, 0.8F); c = mix(c, hex(0x9A6038), dirt); return c * (2.0F * 0.92F * kGrey); // its map is half as bright
            }, false, 4, Skin{5, 0.030F * t.w, kTile / Pocket::kSkinTile, true, false});
        }
    };
    { std::vector<std::jthread> workers; for (std::size_t i = 1; i < kTeams; ++i) workers.emplace_back(work, i); work(0U); }
    for (const Builder& t : teams) for (std::size_t p = 0; p < kinds; ++p) { auto& to = b.parts[p]; const auto first = static_cast<std::uint32_t>(to.vertices.size()); to.vertices.insert(to.vertices.end(), t.parts[p].vertices.begin(), t.parts[p].vertices.end()); for (const auto i : t.parts[p].indices) to.indices.push_back(first + i); }
    if (lode_) lode_->pieces().add_crystals(b, level, vein_part());
    if (pocket_ && pocket_->open()) line(b, step * scale, film_ ? 6 : 4);
    // Behind the blocks: dark rock, over the top and down to the ground
    const int nx = std::max(6, static_cast<int>(d_.width / (0.25F * static_cast<float>(1 + level)))), ny = std::max(8, static_cast<int>(d_.height / (0.12F * static_cast<float>(1 + level)))); const float hill = 0.9F + 0.35F * d_.height;
    b.sheet(0U, nx, ny, 0U, [&](float u, float v) { const float x = (u - 0.5F) * 1.10F * d_.width, up = top(x) - 0.12F, h = -0.3F, z0 = front(x, std::max(0.0F, up)) - 0.55F * keep_ - 0.1F; if (v < 0.6F) { const float y = std::lerp(h, up, v / 0.6F); return Float3{x, y, front(x, y) - 0.85F * keep_ - d_.recess}; } const float t = (v - 0.6F) / 0.4F; return Float3{x, std::lerp(up, h, t * t), z0 - 0.3F * keep_ - hill * t}; },
        [&](float, float v) { return pack_color(v < 0.58F ? d_.softer * (0.35F / kGrey) : hex(0x5A4E3C) * (1.0F / kGrey), 0.0F); }, [&](float u, float v) { return std::array<float, 2>{u * d_.width / kTile, -v * d_.height * 1.6F / kTile}; });
}

// ---- Maps: grey, coloured by the points ----------------------------------------------------------------------------
std::vector<PlantMaterial> Cliff::materials(std::uint32_t size) const {
    std::vector<PlantMaterial> out; const auto count = [](float metres) { return std::max(2, static_cast<int>(std::lround(kTile / metres))); }; const int big = count(0.45F), hand = count(0.12F), thumb = count(0.03F), crumb = count(0.009F), dotN = static_cast<int>(size / 3U); const Dials& d = d_;
    for (int which = 0; which < 3; ++which) {
        const std::uint32_t salt = salt_ + 200U * static_cast<std::uint32_t>(which); const float grain = d.polished ? 0.35F : 1.0F;
        PlantMaterial m = paint_material(size, 0.006F, [&, which](float u, float v) {
            SurfaceTexel t; const float a = tile_clouds(u, v, big, big, salt + 1U), h = tile_clouds(u, v, hand, hand, salt + 3U), f = tile_clouds(u, v, thumb, thumb, salt + 5U), c = tile_clouds(u, v, crumb, crumb, salt + 7U), dot = tile_noise(u * static_cast<float>(dotN), v * static_cast<float>(dotN), dotN, dotN, salt + 9U);
            float bright = 0.78F + 0.40F * (a - 0.5F) + 0.55F * (f - 0.5F) + 0.36F * (c - 0.5F) + 0.16F * (dot - 0.5F); t.height = (0.006F * h + 0.0024F * f + 0.0016F * c + 0.0005F * dot) * grain; t.roughness = d.polished ? 0.52F : 0.84F;
            if (d.polished && which < 2) { const float y = v + 0.05F * (a - 0.5F) + 0.02F * (h - 0.5F), line = tile_noise(u * 3.0F, y * static_cast<float>(count(0.055F)), 3, count(0.055F), salt + 31U), thin = tile_noise(u * 4.0F, y * static_cast<float>(count(0.014F)), 4, count(0.014F), salt + 33U); bright = 0.70F + 0.35F * (bright - 0.78F) + 0.30F * (thin - 0.5F) + 0.55F * soft(0.66F, 0.80F, line) - 0.18F * soft(0.35F, 0.2F, line); }
            if (which == 0) { // broken across: steps where the break jumped, faint beds, hair cracks
                const float ledge = v * static_cast<float>(count(0.10F)) + 2.6F * h + 2.2F * a + 0.5F * f, w = ledge - std::floor(ledge); if (!d.columns) { t.height += 0.0040F * soft(0.0F, 0.8F, w) * soft(1.0F, 0.94F, w) * grain; bright *= 0.90F + 0.16F * tile_hash(static_cast<int>(std::floor(ledge)), 3, count(0.10F), 1, salt + 11U); }
                const Facet p = facet(u, v, count(0.16F), salt + 13U), q = facet(u + 0.01F * h, v, count(0.055F), salt + 14U); t.height += (0.055F * p.rise * kTile / 1.6F + 0.022F * q.rise) * grain * 0.55F; bright *= 0.92F + 0.10F * p.code + 0.06F * q.code;
            } else if (which == 1) { // bedding or cleavage: thin sheets that ended here
                for (int k = 0; k < 3; ++k) { const int n = count(0.42F / static_cast<float>(k + 1)); const float s = tile_clouds(u + 0.01F * f, v, n, n, salt + 15U + 5U * static_cast<std::uint32_t>(k)), e = 0.40F + 0.09F * static_cast<float>(k); t.height += 0.0028F * soft(e - 0.008F, e + 0.008F, s); bright *= 1.0F + 0.10F * soft(e - 0.01F, e + 0.01F, s) - 0.22F * soft(0.012F, 0.0F, std::abs(s - e)); } t.roughness -= 0.10F;
            } else { // thin beds on edge: leaves of rock, some sticking out, dark between them
                const int n = count(0.0095F); const float y = v * static_cast<float>(n) + 1.4F * h + 0.7F * f, w = y - std::floor(y); const int row = floor_int(y); const float out_ = tile_noise(u * static_cast<float>(count(0.11F)) + 0.37F * static_cast<float>(row % 7), static_cast<float>(row), count(0.11F), n, salt + 17U), gap = soft(0.16F, 0.0F, std::min(w, 1.0F - w));
                t.height += 0.0085F * out_ - 0.0050F * gap; bright *= (0.70F + 0.50F * out_) * (1.0F - 0.55F * gap); t.roughness = 0.78F;
            }
            // Hair cracks run straight and meet at corners; most of them fade out
            const auto net = [&](float metres, std::uint32_t k) { const int n = count(metres); const Cells w = tile_cells(u * static_cast<float>(n) + 0.10F * (h - 0.5F) + 0.05F * (f - 0.5F), v * static_cast<float>(n) + 0.10F * (a - 0.5F) + 0.05F * (c - 0.5F), n, n, salt + k, 0.95F); return soft(0.0034F / metres, 0.0F, w.second - w.first); };
            const float crack = std::max(net(0.40F, 25U) * soft(0.40F, 0.52F, a), 0.75F * net(0.13F, 29U) * soft(0.54F, 0.66F, tile_clouds(u, v, count(0.3F), count(0.3F), salt + 27U))); const float shown = d.grainy ? 0.30F : 1.0F; t.height -= 0.006F * crack * shown; bright *= 1.0F - 0.6F * crack * shown;
            Float3 grain_{1, 1, 1}; if (d.grainy) { // feldspar, grey quartz and black mica, grown into each other
                const int n = count(0.011F); const Cells g = tile_cells(u * static_cast<float>(n) + 0.7F * (c - 0.5F), v * static_cast<float>(n) + 0.7F * (f - 0.5F), n, n, salt + 41U, 0.95F); const bool mica = g.code > 0.90F && g.first < 0.42F, quartz = !mica && g.code < 0.30F; const float weather = 0.55F + 0.45F * soft(0.35F, 0.6F, h);
                const Float3 k = mica ? Float3{0.20F, 0.19F, 0.18F} : quartz ? Float3{0.66F, 0.67F, 0.68F} : g.code < 0.62F ? Float3{1.22F, 1.17F, 1.10F} : Float3{1.17F, 1.02F, 0.90F}; grain_ = mix({1, 1, 1}, k, weather); t.roughness = quartz || mica ? 0.42F : t.roughness; t.height += 0.0010F * g.code * grain; bright = 1.0F + 0.55F * (bright - 0.78F); bright *= 0.80F;
            }
            if (grains_) { // the crystals of the stone; where the map meets itself it is torn along a ragged line
                const auto torn = [&](float w, float n) { return w > 0.86F && (w - 0.86F) / 0.14F > 0.12F + 0.76F * n ? w - 1.0F : w; }; const float n = std::clamp(0.5F + 1.7F * (tile_clouds(u, v, count(0.05F), count(0.05F), salt + 43U) - 0.5F), 0.0F, 1.0F);
                const Granite::Look g = grains_->grains({torn(u, n) * kTile, torn(v, n) * kTile, 7.0F * static_cast<float>(which) + 3.0F}); const Float3 m = grains_->mean(); const auto over = [](float a, float b) { return std::clamp(a / std::max(b, 0.02F), 0.0F, 3.0F); };
                grain_ = {over(g.color.x, m.x), over(g.color.y, m.y), over(g.color.z, m.z)}; bright = (0.86F + 0.42F * (bright - 0.78F)); t.height = 0.8F * t.height + 1.3F * g.height; t.roughness = std::clamp(0.42F + 0.9F * g.rough, 0.3F, 0.85F);
            }
            const float warm = (grains_ ? 0.45F : 1.0F) * (0.30F + 0.9F * d.rust) * (0.9F * (tile_clouds(u, v, count(0.22F), count(0.22F), salt + 21U) - 0.5F) + 0.9F * (tile_clouds(u, v, count(0.05F), count(0.05F), salt + 23U) - 0.5F) + 0.4F * (c - 0.5F)); bright = std::max(bright, 0.12F) * kGrey * 1.28F; t.color = {bright * (1.0F + 0.55F * warm) * grain_.x, bright * grain_.y, bright * (1.0F - 0.75F * warm) * grain_.z}; return t;
        }, kTile, kTile);
        m.leaf = false; m.wax = d.polished ? 0.35F : which == 1 ? 0.12F + 0.25F * d.tarnish : 0.0F; out.push_back(std::move(m));
    }
    if (wall_) for (PlantMaterial& m : wall_->guests()) out.push_back(std::move(m));
    if (pocket_) for (PlantMaterial& m : pocket_->materials(size)) out.push_back(std::move(m));
    if (lode_) for (PlantMaterial& m : lode_->pieces().materials(size)) out.push_back(std::move(m));
    return out;
}
} // namespace dve::vegetation
