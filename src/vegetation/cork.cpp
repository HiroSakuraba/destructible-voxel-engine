#include "cork.hpp"

#include <unordered_map>

#include "tree_skeleton.hpp"

namespace dve::vegetation {
using namespace parts;
namespace {
using parts::kPi;
constexpr float kGrey = 0.30F;                                // what the maps are on average; the points carry the colour
constexpr std::array<float, 3> kTile{0.50F, 0.44F, 0.16F};    // metres of one map: cork, inner bark, cut
constexpr float kLayer = 0.024F;                              // metres from one plate of cork to the next

struct Rough { float first{9.0F}, second{9.0F}, code{}; [[nodiscard]] float seam() const { return second - first; } };
Rough cells3(Float3 p, std::uint32_t salt) {
    const int x = floor_int(p.x), y = floor_int(p.y), z = floor_int(p.z); Rough c;
    for (int k = z - 1; k <= z + 1; ++k) for (int j = y - 1; j <= y + 1; ++j) for (int i = x - 1; i <= x + 1; ++i) {
        const std::uint32_t h = static_cast<std::uint32_t>(i) * 73856093U ^ static_cast<std::uint32_t>(j) * 19349663U ^ static_cast<std::uint32_t>(k) * 83492791U ^ salt * 2654435761U;
        const Float3 o{static_cast<float>(i) + chance(h) - p.x, static_cast<float>(j) + chance(h + 101U) - p.y, static_cast<float>(k) + chance(h + 211U) - p.z}; const float q = length3(o);
        if (q < c.first) { c.second = c.first; c.first = q; c.code = chance(h + 307U); } else c.second = std::min(c.second, q);
    }
    return c;
}
float blend(float a, float b, float k) { const float h = std::max(k - std::abs(a - b), 0.0F) / k; return std::min(a, b) - 0.25F * h * h * k; }
} // namespace

bool CorkDials::take(std::map<std::string, std::string>& settings, std::string* error) {
    struct Dial { const char* key; float* value; float low, high; };
    for (const Dial& q : {Dial{"strip", &strip, 0, 6}, {"strip_foot", &foot, 0, 2}, {"strip_age", &age, 0, 1}, {"cork", &thick, 0.005F, 0.15F}, {"trunk", &trunk, 0.06F, 1.2F}, {"furrows", &furrows, 0, 2}, {"layers", &layers, 0, 3}, {"holes", &holes, 0, 4}, {"hole_size", &holeSize, 0.3F, 3}, {"ragged", &ragged, 0, 4}, {"overhang", &overhang, -3, 3}, {"pits", &pits, 0, 2}, {"cracks", &cracks, 0, 3}, {"stains", &stains, 0, 3}, {"flakes", &flakes, 0, 3}, {"muscle", &muscle, 0, 3}, {"lichen", &lichen, 0, 2}, {"silver", &silver, 0, 1}}) if (!take_number(settings, q.key, *q.value, q.low, q.high, error)) return false;
    ownInner = settings.contains("inner_color"); return take_color(settings, "cork_color", cork, error) && take_color(settings, "cork_deep", deep, error) && take_color(settings, "cut_color", cut, error) && take_color(settings, "inner_color", inner, error) && take_color(settings, "aged_color", aged, error);
}

// ---- The solid -----------------------------------------------------------------------------------------------------
float CorkTree::thickness(float r) const noexcept { return std::min(d.thick, 0.42F * r * d.thick / 0.05F); }

void CorkTree::carve(std::vector<Wood>& wood) {
    const bool fresh = limbs_.empty(); std::vector<Wood> thin;
    for (const Wood& w : wood) {
        if (w.r0 < 1.15F * kThin || w.level > 2) { thin.push_back(w); continue; }
        const float to = w.r1 >= kThin ? 1.0F : std::clamp((w.r0 - kThin) / (w.r0 - w.r1), 0.05F, 1.0F);
        if (to < 0.98F) { Wood rest = w; rest.line.points.clear(); const float from = std::max(0.0F, to - 0.03F); for (int i = 0; i <= 24; ++i) rest.line.points.push_back(w.line.at(std::lerp(from, 1.0F, static_cast<float>(i) / 24.0F))); rest.r0 = std::lerp(w.r0, w.r1, from) + 0.75F * thickness(kThin); thin.push_back(std::move(rest)); }
        if (!fresh) continue;
        Limb l; const float length = length_of(w.line) * to; const int n = std::clamp(static_cast<int>(length / 0.07F), 3, 90); l.r0 = w.r0; l.r1 = std::lerp(w.r0, w.r1, to); l.salt = salt_ + 131U * static_cast<std::uint32_t>(limbs_.size() + 1U);
        for (int i = 0; i <= n; ++i) { l.at.push_back(w.line.at(to * static_cast<float>(i) / static_cast<float>(n))); l.s.push_back(i == 0 ? (limbs_.empty() ? l.at.front().y : 0.0F) : l.s.back() + length3(l.at.back() - l.at[l.at.size() - 2U])); }
        Float3 x{}; for (std::size_t i = 0; i < l.at.size(); ++i) { const Float3 way = unit3(l.at[std::min(i + 1U, l.at.size() - 1U)] - l.at[i == 0U ? 0U : i - 1U]); if (i == 0U) x = cross3(way, std::abs(way.y) < 0.9F ? kUp : Float3{1, 0, 0}); x = unit3(x - way * dot3(x, way)); l.x.push_back(x); l.z.push_back(cross3(way, x)); }
        l.length = l.s.back() - l.s.front(); const float middle = 0.5F * (l.r0 + l.r1); l.rounds = std::max(1.0F, std::round(kTurn * (middle + 0.7F * thickness(middle)) / kTile[0])); limbs_.push_back(std::move(l));
    }
    wood = std::move(thin); if (!fresh || limbs_.empty()) return;
    geo::build_detail::for_slices(static_cast<int>(limbs_.size()), 6U, [&](int i) { grain(limbs_[static_cast<std::size_t>(i)], i == 0); });
    // Which pieces of which limb lie near a place
    low_ = {1.0e9F, 1.0e9F, 1.0e9F}; high_ = {-1.0e9F, -1.0e9F, -1.0e9F}; for (const Limb& l : limbs_) for (const Float3& p : l.at) { low_ = {std::min(low_.x, p.x), std::min(low_.y, p.y), std::min(low_.z, p.z)}; high_ = {std::max(high_.x, p.x), std::max(high_.y, p.y), std::max(high_.z, p.z)}; }
    const float room = 1.7F * limbs_.front().r0 + 1.4F * d.thick + 0.05F; low_ = low_ - Float3{room, 0.0F, room}; low_.y = -0.05F; high_ = high_ + Float3{room, room, room}; const Float3 size = high_ - low_; nx_ = static_cast<int>(size.x / kCell) + 1; ny_ = static_cast<int>(size.y / kCell) + 1; nz_ = static_cast<int>(size.z / kCell) + 1;
    starts_.assign(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_) * static_cast<std::size_t>(nz_) + 1U, 0U);
    for (int pass = 0; pass < 2; ++pass) {
        for (std::uint32_t k = 0; k < limbs_.size(); ++k) for (std::uint32_t i = 0; i + 1U < limbs_[k].at.size(); ++i) {
            const Limb& l = limbs_[k]; const Float3 a = l.at[i], b = l.at[i + 1U]; const float r = l.r0 * (k == 0U && std::min(a.y, b.y) < 0.8F ? 1.7F : 1.0F) + 1.4F * d.thick + kFar; const auto lo = [&](float p, float q, float base) { return std::max(0, static_cast<int>((std::min(p, q) - r - base) / kCell)); }; const auto hi = [&](float p, float q, float base, int n) { return std::min(n - 1, static_cast<int>((std::max(p, q) + r - base) / kCell)); };
            for (int z = lo(a.z, b.z, low_.z); z <= hi(a.z, b.z, low_.z, nz_); ++z) for (int y = lo(a.y, b.y, low_.y); y <= hi(a.y, b.y, low_.y, ny_); ++y) for (int x = lo(a.x, b.x, low_.x); x <= hi(a.x, b.x, low_.x, nx_); ++x) {
                const Float3 m = low_ + Float3{static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F, static_cast<float>(z) + 0.5F} * kCell, ab = b - a; const float t = std::clamp(dot3(m - a, ab) / std::max(dot3(ab, ab), 1.0e-9F), 0.0F, 1.0F); if (length3(m - a - ab * t) > r + 0.87F * kCell) continue;
                const std::size_t c = static_cast<std::size_t>(x) + static_cast<std::size_t>(nx_) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny_) * static_cast<std::size_t>(z)); if (pass == 0) ++starts_[c + 1U]; else pieces_[starts_[c]++] = {k, i}; } }
        if (pass == 0) { for (std::size_t i = 1; i < starts_.size(); ++i) starts_[i] += starts_[i - 1U]; pieces_.resize(starts_.back()); } else { for (std::size_t i = starts_.size() - 1U; i > 0U; --i) starts_[i] = starts_[i - 1U]; starts_[0] = 0U; }
    }
}

// What does not change with the depth is worked out once, as a map round the limb and along it
void CorkTree::grain(Limb& l, bool trunk) const {
    const float step = film_ ? 0.0035F : 0.007F, middle = 0.5F * (l.r0 + l.r1); l.nu = std::clamp(static_cast<int>(kTurn * std::max(l.r0, middle) / step), 24, 1400); l.nv = std::clamp(static_cast<int>(l.length / step), 8, 2600); l.map.resize(static_cast<std::size_t>(l.nu) * static_cast<std::size_t>(l.nv + 1));
    const Float3 away{0.37F * static_cast<float>(l.salt % 89U), 0.0F, 0.51F * static_cast<float>(l.salt % 71U)};
    const auto row = [&](int j) { const float t = static_cast<float>(j) / static_cast<float>(l.nv), s = l.s.front() + t * l.length, r = std::lerp(l.r0, l.r1, t), T = thickness(r), f = std::clamp(T / 0.05F, 0.40F, 1.6F); for (int i = 0; i < l.nu; ++i) {
        const float a = kTurn * static_cast<float>(i) / static_cast<float>(l.nu); const Float3 on_{r * std::cos(a), s, r * std::sin(a)}, c = on_ * (1.0F / f) + away, w = c + Float3{noise3(c * 9.0F, l.salt) - 0.5F, noise3(c * 9.0F, l.salt + 1U) - 0.5F, noise3(c * 9.0F, l.salt + 2U) - 0.5F} * 0.045F; Grain g;
        // Ropes along the limb, split across into blocks; between groups of them a deep furrow, into which the plates dip
        const Rough rope = cells3({w.x / 0.12F, w.y / 0.80F, w.z / 0.12F}, l.salt + 3U), block = cells3({w.x / 0.12F, w.y / 0.105F, w.z / 0.12F}, l.salt + 4U), group = cells3({w.x / 0.27F, w.y / 1.5F, w.z / 0.27F}, l.salt + 5U); const float g1 = 1.0F - soft(0.0F, 0.34F, rope.seam()), g2 = 1.0F - soft(0.0F, 0.24F, block.seam()), g3 = 1.0F - soft(0.0F, 0.26F, group.seam()), low = clouds3(c * 5.0F, l.salt + 6U);
        g.thick = T * std::max(0.10F, 0.66F + 0.62F * low + 0.10F * (rope.code - 0.5F) - d.furrows * (0.74F * g1 + 0.30F * g2 * (1.0F - 0.6F * g1) + 0.42F * g3)); g.seam = std::max({g1, 0.7F * g2, g3});
        g.phase = (c.y + 0.055F * (1.0F - soft(0.0F, 0.8F, group.seam())) + 0.060F * (noise3({c.x * 6.0F, c.y * 2.5F, c.z * 6.0F}, l.salt + 7U) - 0.5F) + 0.040F * (noise3({c.x * 14.0F, c.y * 17.0F, c.z * 14.0F}, l.salt + 17U) - 0.5F)) / kLayer + 2.6F * noise3(c * 3.5F, l.salt + 8U);
        g.plates = f * 0.0120F * d.layers * soft(0.40F, 0.72F, noise3({c.x * 10.0F, c.y * 26.0F, c.z * 10.0F}, l.salt + 9U)) * (0.35F + 0.65F * soft(0.2F, 0.7F, noise3(c * 2.6F, l.salt + 10U)));
        if (trunk) { // the bared bark swells like muscle, with a few long cracks
            const float big = clouds3({on_.x * 4.5F, on_.y * 1.7F, on_.z * 4.5F}, l.salt + 11U) - 0.5F, mid = clouds3({on_.x * 13.0F, on_.y * 8.0F, on_.z * 13.0F}, l.salt + 12U) - 0.5F, small = noise3({on_.x * 60.0F, on_.y * 34.0F, on_.z * 60.0F}, l.salt + 13U) - 0.5F; const float rip = std::abs(noise3({on_.x * 7.0F + 0.5F * mid, on_.y * 0.55F, on_.z * 7.0F + 0.5F * mid}, l.salt + 14U) - 0.5F);
            g.crack = std::min(1.0F, d.cracks) * soft(0.016F + 0.006F * d.cracks, 0.004F, rip) * soft(0.56F - 0.10F * d.cracks, 0.66F - 0.10F * d.cracks, noise3(on_ * 2.3F, l.salt + 15U)); const Rough knob = cells3({on_.x / 0.30F, on_.y / 0.42F, on_.z / 0.30F}, l.salt + 16U); const float bump = knob.code < 0.30F ? std::exp(-knob.first * knob.first * 22.0F) : 0.0F;
            g.dent = d.muscle * (0.050F * big + 0.017F * mid + 0.0045F * small + 0.024F * bump) - 0.007F * g.crack; }
        l.map[static_cast<std::size_t>(j) * static_cast<std::size_t>(l.nu) + static_cast<std::size_t>(i)] = g; } };
    geo::build_detail::for_slices(l.nv + 1, 6U, row);
    // Hollows: lenses that lie between the plates and open to the outside, under a lip as often as not
    const float bin = l.bin = 0.10F; l.bu = std::max(1, static_cast<int>(kTurn * middle / bin)); l.bv = static_cast<int>(l.length / bin) + 1; l.bins.assign(static_cast<std::size_t>(l.bu) * static_cast<std::size_t>(l.bv), {}); Rolls q{l.salt * 31U + 7U};
    const int count = static_cast<int>(kTurn * middle * l.length / (0.058F * 0.058F) * 0.34F * d.holes);
    for (int i = 0; i < count; ++i) { Hollow h; h.a = q(0.0F, kTurn); h.s = l.s.front() + q() * l.length; const float t = (h.s - l.s.front()) / std::max(l.length, 0.01F), r = std::lerp(l.r0, l.r1, t), T = thickness(r), f = std::clamp(T / 0.05F, 0.35F, 1.6F), size = f * d.holeSize * (0.55F + 1.0F * q() * q()); h.wide = 0.034F * size; h.tall = 0.0125F * size * q(0.7F, 1.6F); h.deep = 0.030F * size * q(0.7F, 1.3F); const float top = grain_at(l, h.a, h.s).thick; h.e = std::max(0.30F * T, top - q(0.15F, 0.75F) * h.deep); h.tilt = q(-0.5F, 0.25F);
        const int u = std::min(l.bu - 1, static_cast<int>(h.a / kTurn * static_cast<float>(l.bu))), v = std::clamp(static_cast<int>((h.s - l.s.front()) / bin), 0, l.bv - 1); l.bins[static_cast<std::size_t>(v) * static_cast<std::size_t>(l.bu) + static_cast<std::size_t>(u)].push_back(h); }
    if (!trunk) return; // the line along which the cork was cut
    l.edge.resize(1024U); for (std::size_t i = 0; i < l.edge.size(); ++i) { const float a = kTurn * static_cast<float>(i) / 1024.0F, r = l.r0 + 0.5F * d.thick; const Float3 c{r * std::cos(a), 0.0F, r * std::sin(a)}; const Grain g = grain_at(l, a, d.strip); Cut& e = l.edge[i];
        e.top = d.strip + d.ragged * (0.16F * (noise3(c * 3.2F, salt_ + 21U) - 0.5F) + 0.050F * (noise3(c * 13.0F, salt_ + 22U) - 0.5F) + 0.018F * (noise3(c * 48.0F, salt_ + 23U) - 0.5F) + 0.030F * soft(0.45F, 1.0F, g.seam)); e.slope = 1.35F * d.overhang + 1.3F * (noise3(c * 9.0F, salt_ + 24U) - 0.5F); e.loose = 0.016F * soft(0.35F, 0.8F, noise3(c * 7.0F, salt_ + 25U));
        e.foot = d.foot * (0.45F + 1.2F * noise3(c * 5.0F, salt_ + 26U)) + 0.05F * d.ragged * (noise3(c * 22.0F, salt_ + 27U) - 0.5F); e.stain = noise3(c * 5.5F, salt_ + 28U) * 0.6F + 0.4F * noise3(c * 17.0F, salt_ + 29U); }
}

CorkTree::Grain CorkTree::grain_at(const Limb& l, float a, float s) const noexcept {
    const float x = a / kTurn * static_cast<float>(l.nu), y = std::clamp((s - l.s.front()) / std::max(l.length, 1.0e-4F), 0.0F, 1.0F) * static_cast<float>(l.nv); const int i = floor_int(x), j = std::min(floor_int(y), l.nv - 1); const float u = x - static_cast<float>(i), v = y - static_cast<float>(j);
    const auto at = [&](int p, int q) -> const Grain& { return l.map[static_cast<std::size_t>(q) * static_cast<std::size_t>(l.nu) + static_cast<std::size_t>((p % l.nu + l.nu) % l.nu)]; }; const Grain &A = at(i, j), &B = at(i + 1, j), &C = at(i, j + 1), &D = at(i + 1, j + 1); const auto mixed = [&](float Grain::*m) { return std::lerp(std::lerp(A.*m, B.*m, u), std::lerp(C.*m, D.*m, u), v); };
    return {mixed(&Grain::thick), mixed(&Grain::phase), mixed(&Grain::plates), mixed(&Grain::seam), mixed(&Grain::dent), mixed(&Grain::crack)};
}
CorkTree::Cut CorkTree::cut_at(float a) const noexcept {
    const auto& e = limbs_.front().edge; const float x = a / kTurn * static_cast<float>(e.size()); const int i = floor_int(x), n = static_cast<int>(e.size()); const float t = x - static_cast<float>(i); const Cut &A = e[static_cast<std::size_t>((i % n + n) % n)], &B = e[static_cast<std::size_t>(((i + 1) % n + n) % n)];
    return {std::lerp(A.top, B.top, t), std::lerp(A.slope, B.slope, t), std::lerp(A.loose, B.loose, t), std::lerp(A.foot, B.foot, t), std::lerp(A.stain, B.stain, t)};
}

CorkTree::Spot CorkTree::on(std::uint32_t k, std::uint32_t i, Float3 p) const noexcept {
    const Limb& l = limbs_[k]; const Float3 a = l.at[i], ab = l.at[i + 1U] - a; const float t = std::clamp(dot3(p - a, ab) / std::max(dot3(ab, ab), 1.0e-9F), 0.0F, 1.0F); const Float3 v = p - a - ab * t; Spot q; q.limb = static_cast<int>(k); q.s = std::lerp(l.s[i], l.s[i + 1U], t); q.r = std::lerp(l.r0, l.r1, std::clamp((q.s - l.s.front()) / std::max(l.length, 1.0e-4F), 0.0F, 1.0F));
    const float x = dot3(v, mix(l.x[i], l.x[i + 1U], t)), z = dot3(v, mix(l.z[i], l.z[i + 1U], t)); q.a = std::atan2(z, x); if (q.a < 0.0F) q.a += kTurn; q.e = length3(v) - q.r; if (i + 2U == l.at.size() && t >= 1.0F) q.e += 1.6F * std::max(0.0F, dot3(v, unit3(ab))); // a blunt end, no ball
    if (k == 0U && p.y < 1.4F) { const float y = std::max(p.y, 0.0F), c = noise3({2.2F * std::cos(q.a), 0.5F, 2.2F * std::sin(q.a)}, salt_ + 31U); q.e -= q.r * (0.34F * std::exp(-y / 0.13F) + (0.10F + 0.75F * c * c) * 0.55F * std::exp(-y / 0.30F)); } // it widens to its roots
    return q;
}
CorkTree::Spot CorkTree::on_limb(std::uint32_t k, Float3 p) const noexcept { Spot best; for (std::uint32_t i = 0; i + 1U < limbs_[k].at.size(); ++i) { const Spot q = on(k, i, p); if (q.e < best.e) best = q; } return best; }

CorkTree::Layers CorkTree::layers(Float3 p, float h) const noexcept {
    Layers out; const Float3 c = (p - low_) * (1.0F / kCell); const int x = floor_int(c.x), y = std::max(0, floor_int(c.y)), z = floor_int(c.z); if (x < 0 || z < 0 || x >= nx_ || y >= ny_ || z >= nz_) { out.inner = out.cork = kFar; return out; }
    std::array<Spot, 10> near_; int n = 0; const std::size_t cell = static_cast<std::size_t>(x) + static_cast<std::size_t>(nx_) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny_) * static_cast<std::size_t>(z));
    for (std::uint32_t k = starts_[cell]; k < starts_[cell + 1U]; ++k) { const Spot q = on(pieces_[k].limb, pieces_[k].piece, p); if (n > 0 && near_[static_cast<std::size_t>(n - 1)].limb == q.limb) { if (q.e < near_[static_cast<std::size_t>(n - 1)].e) near_[static_cast<std::size_t>(n - 1)] = q; } else if (n < 10) near_[static_cast<std::size_t>(n++)] = q; }
    if (n == 0) { out.inner = out.cork = kFar; return out; }
    int best = 0; for (int i = 1; i < n; ++i) if (near_[static_cast<std::size_t>(i)].e < near_[static_cast<std::size_t>(best)].e) best = i; const Spot at = near_[static_cast<std::size_t>(best)]; float e = at.e; for (int i = 0; i < n; ++i) if (i != best) e = blend(e, near_[static_cast<std::size_t>(i)].e, std::min(0.16F, 0.9F * std::min(at.r, near_[static_cast<std::size_t>(i)].r)));
    out.at = at; out.e = e; const float T = thickness(at.r); out.usual = T; if (e > 1.7F * T + 0.02F || e < -0.075F) { out.inner = e; out.cork = e - 1.45F * T; if (e < 0.0F) out.inner = out.cork = std::min(e, out.cork); return out; }
    Grain g{}; float sum = 0.0F, hole = -1.0F; g = {}; for (int i = 0; i < n; ++i) { const Spot& q = near_[static_cast<std::size_t>(i)]; const float w = std::exp((at.e - q.e) / 0.022F); if (w < 0.05F) continue; const Limb& l = limbs_[static_cast<std::size_t>(q.limb)]; const Grain o = grain_at(l, q.a, q.s); sum += w; g.thick += w * o.thick; g.plates += w * o.plates; g.seam += w * o.seam; g.dent += w * o.dent; g.crack += w * o.crack; if (i == best) g.phase = o.phase; else if (w > 0.6F) g.plates -= w * o.plates; }
    for (float Grain::*m : {&Grain::thick, &Grain::plates, &Grain::seam, &Grain::dent, &Grain::crack}) g.*m /= sum; if (at.limb == 0 && d.strip > 0.0F) { const float to = std::abs(at.s - cut_at(at.a).top); if (to < 0.26F) g.thick = std::lerp(g.thick, std::max(g.thick, (0.80F - 0.22F * g.seam) * T), soft(0.26F, 0.07F, to)); } /* people cut where it is thick */ const Limb& l = limbs_[static_cast<std::size_t>(at.limb)]; const float f = std::clamp(T / 0.05F, 0.40F, 1.6F);
    // Plates of cork lie on each other and lean out, so that the gaps between them run in under the next
    const float ph = g.phase + 0.85F * e / (kLayer * f), fr = ph - std::floor(ph), plate = soft(0.0F, 0.30F, fr) * soft(1.0F, 0.72F, fr), fine = std::clamp((kLayer * f / h - 1.6F) / 2.0F, 0.0F, 1.0F);
    const float grit = h < 0.02F ? 0.0065F * f * (noise3(p * (62.0F / f), salt_ + 41U) - 0.5F) + 0.011F * f * (noise3(p * (27.0F / f), salt_ + 42U) - 0.5F) : 0.0F; out.outer = 0.72F * (e - g.thick + g.plates * fine * (1.0F - plate) - grit);
    const int bu = floor_int(at.a / kTurn * static_cast<float>(l.bu)), bv = floor_int((at.s - l.s.front()) / l.bin); const float bent = 0.55F * (noise3(p * (38.0F / f), salt_ + 43U) - 0.5F);
    if (e > 0.0F && h < 0.03F) for (int v = std::max(0, bv - 1); v <= std::min(l.bv - 1, bv + 1); ++v) for (int u = bu - 1; u <= bu + 1; ++u) for (const Hollow& o : l.bins[static_cast<std::size_t>(v) * static_cast<std::size_t>(l.bu) + static_cast<std::size_t>((u % l.bu + l.bu) % l.bu)]) {
        float a = at.a - o.a; a -= kTurn * std::round(a / kTurn); const float du = a * (at.r + o.e), de = e - o.e, ds = at.s - o.s - o.tilt * de; if (std::abs(du) > 1.6F * o.wide || std::abs(ds) > 1.8F * o.tall) continue; const float q = std::sqrt(du * du / (o.wide * o.wide) + ds * ds / (o.tall * o.tall) + de * de / (o.deep * o.deep)) + bent; hole = std::max(hole, (1.0F - q) * o.tall); }
    out.hole = hole; out.cork = std::max(out.outer, 0.8F * hole); out.inner = e - g.dent; out.dent = g.dent; out.crack = g.crack; out.seam = g.seam; out.thick = g.thick;
    if (at.limb == 0 && d.strip > 0.0F) {
        const Cut k = cut_at(at.a); out.edge = k; out.inner = e - std::lerp(g.dent, std::min(g.dent, 0.35F * g.thick), soft(-0.03F, 0.05F, at.s - k.top)) + 0.0018F * soft(0.02F, 0.06F, at.s - k.top); /* no swelling comes up through the cork */ const float above = (k.top + k.slope * e - at.s) / std::sqrt(1.0F + k.slope * k.slope), below = at.s - k.foot; out.cut = above; const float upper = std::max({out.cork, above, k.loose * soft(0.09F, 0.0F, at.s - k.top) - out.inner}), lower = std::max(out.cork + 0.45F * T, below); if (upper <= lower) out.cork = upper; else { out.cork = lower; out.cut = below; }
    } else out.inner = std::max(out.inner, e) + 0.0018F; // nothing of it shows
    return out;
}

PlantInside CorkTree::inside(Float3 p) const { const Layers l = layers(p, 0.02F); if (l.inner > 0.0F) return {d.cut * 0.9F}; const float deep = -l.e / std::max(l.at.r, 0.01F); if (l.e > -0.012F) return {mix(d.inner, hex(0x7A5236), 0.4F)}; const float ring = 0.90F + 0.14F * std::sin(deep * 90.0F + 3.0F * noise3(p * 9.0F, salt_ + 51U)); return {mix(hex(0xC9A878), hex(0x8E6A48), soft(0.35F, 0.6F, deep)) * ring}; }

// ---- Its colours ---------------------------------------------------------------------------------------------------
Float3 CorkTree::color(Float3 p, Float3 n, const Layers& l, int skin) const noexcept {
    const float s = l.at.s, mid = clouds3(p * 9.0F, salt_ + 61U), broad = clouds3(p * 2.2F, salt_ + 62U), fine = noise3(p * 90.0F, salt_ + 63U);
    if (skin == 0) { // cork: grey where the weather gets at it, red-brown where it does not
        const float high = 1.0F - std::clamp((l.thick - l.e) / std::max(l.usual, 0.005F), 0.0F, 1.2F), out = soft(0.40F, 0.86F, high + 0.30F * (mid - 0.5F)) * (1.0F - 0.60F * soft(0.45F, 1.0F, l.seam)) * soft(0.02F, 0.12F, l.e / std::max(l.usual, 0.005F)); const Float3 grey = mix(d.cork, hex(0xA6A39C), d.silver * (0.30F + 0.70F * soft(0.3F, 0.7F, broad))) * 0.68F;
        Float3 c = mix(d.deep, grey * (0.72F + 0.42F * mid + 0.22F * (fine - 0.5F)), out); if (l.hole > -0.004F) c = mix(c, d.deep * 0.75F, soft(-0.004F, 0.002F, l.hole)); c = c * (1.0F - 0.30F * soft(0.62F, 0.80F, clouds3(p * 4.6F, salt_ + 64U))); // wet black patches
        const float grow = out * soft(0.72F - 0.24F * d.lichen, 0.80F - 0.24F * d.lichen, 0.6F * clouds3(p * 7.0F, salt_ + 65U) + 0.4F * clouds3(p * 31.0F, salt_ + 66U) + 0.08F * n.y); c = mix(c, mix(hex(0xB4BAAC), hex(0x7C7850), soft(0.45F, 0.65F, noise3(p * 5.0F, salt_ + 67U))) * (0.75F + 0.5F * fine), 0.70F * grow * std::min(1.0F, 2.0F * d.lichen));
        return c;
    }
    if (skin == 2) { const float high = std::clamp(l.e / std::max(l.usual, 0.005F), 0.0F, 1.2F); Float3 c = d.cut * (0.80F + 0.40F * mid + 0.16F * (fine - 0.5F)); c = mix(c, hex(0x6A3A26), 0.55F * soft(0.75F, 1.05F, high) + 0.35F * soft(0.14F, 0.0F, high)); return mix(c, hex(0xA88A6C) * (0.7F + 0.5F * mid), 0.55F * d.age); }
    // Inner bark: orange when it is laid bare, red-brown after some seasons, nearly black where water runs down it
    const float a = d.age, lane = noise3({l.at.a * 9.0F, s * 1.3F, 3.0F}, salt_ + 68U), near_ = l.edge.top - s; Float3 c = d.inner * (0.74F + 0.36F * mid + 0.16F * broad + 0.10F * (fine - 0.5F)); c = mix(c, Float3{c.x * 0.80F, c.y * 0.60F, c.z * 0.55F}, 0.75F * soft(0.42F, 0.70F, clouds3({p.x * 6.0F, p.y * 2.4F, p.z * 6.0F}, salt_ + 69U)));
    if (!d.ownInner) c = mix(c, mix(d.aged, d.aged * 1.35F, lane) * (0.70F + 0.55F * mid), soft(0.05F, 0.95F, a) * (0.55F + 0.45F * soft(0.25F, 0.6F, mid + 0.25F * a)));
    c = mix(c, hex(0x7A2A1C) * (0.7F + 0.6F * mid), 0.60F * (1.0F - 0.5F * a) * soft(0.16F, 0.01F, near_ + 0.16F * (mid - 0.5F))); // sap-dark where the cork came off last
    const float flake = d.flakes * a * soft(0.60F, 0.72F, 0.55F * clouds3({p.x * 26.0F, p.y * 6.0F, p.z * 26.0F}, salt_ + 70U) + 0.45F * noise3({p.x * 60.0F, p.y * 22.0F, p.z * 60.0F}, salt_ + 71U) + 0.10F * broad); c = mix(c, hex(0xB4824C) * (0.75F + 0.4F * fine), 0.80F * std::min(1.0F, flake) * soft(0.30F, 0.58F, noise3({p.x * 85.0F, p.y * 9.0F, p.z * 85.0F}, salt_ + 74U)));
    const float run = d.stains * std::sqrt(a) * soft(0.60F, 0.74F, l.edge.stain + 0.16F * (lane - 0.5F) + 0.05F * (mid - 0.5F)) * soft(1.9F, 0.0F, std::max(0.0F, near_)) * (0.55F + 0.75F * noise3({p.x * 34.0F, p.y * 3.0F, p.z * 34.0F}, salt_ + 72U)); c = mix(c, hex(0x2A2224), std::min(0.85F, 1.1F * run));
    if (d.strip <= 0.0F || s > l.edge.top + 0.035F) c = mix(c, d.deep * (0.70F + 0.4F * mid), 0.82F); /* at the bottom of a hollow */ c = mix(c, hex(0x2E1612), 0.80F * l.crack); return c * (1.0F - 0.35F * soft(0.25F, 0.0F, s)); // splashed at the foot
}

std::vector<PlantMaterial> CorkTree::coats(const CorkDials& d, bool film, std::uint32_t texels, std::uint32_t seed) {
    std::vector<PlantMaterial> all; const std::uint32_t salt = seed * 37U + 11U; (void)film;
    { constexpr float T = kTile[0]; all.push_back(paint_material(texels, 0.006F, [=](float u, float v) { SurfaceTexel t; // thin sheets seen from their edge, corky grain, pores
        const float sway = 0.030F * (tile_clouds(u, v, 7, 5, salt) - 0.5F), a = tile_noise(u * 9.0F, (v + sway) * 64.0F, 9, 64, salt + 1U), b = tile_noise(u * 26.0F, (v + sway) * 150.0F, 26, 150, salt + 2U), grain = tile_noise(u * 260.0F, v * 260.0F, 260, 260, salt + 3U), cloud = tile_clouds(u, v, 16, 16, salt + 4U); const Cells pore = tile_cells(u * 72.0F, v * 96.0F, 72, 96, salt + 5U, 0.95F); const float hole = soft(0.30F, 0.12F, pore.first) * soft(0.45F, 0.65F, pore.code), edge = soft(0.30F, 0.62F, a), low = 1.0F - edge;
        const float shade = 0.80F + 0.26F * edge + 0.22F * (b - 0.5F) + 0.18F * (grain - 0.5F) + 0.30F * (cloud - 0.5F) - 0.16F * hole; t.color = Float3{kGrey, kGrey, kGrey} * shade; t.color = mix(t.color, Float3{t.color.x * 1.08F, t.color.y * 0.86F, t.color.z * 0.74F}, 0.65F * low); t.height = 0.0030F * edge + 0.0011F * b + 0.0004F * grain + 0.0016F * cloud - 0.0008F * hole; t.roughness = 0.92F; return t; }, T, T)); }
    { constexpr float T = kTile[1]; const float age = d.age, pits = d.pits, cracks = d.cracks; all.push_back(paint_material(texels, 0.005F, [=](float u, float v) { SurfaceTexel t; // thousands of pits, longer than wide; with age a net of cracks
        const float wu = u + 0.010F * (tile_clouds(u, v, 11, 9, salt + 21U) - 0.5F), wv = v + 0.016F * (tile_clouds(u, v, 9, 11, salt + 22U) - 0.5F); const Cells p = tile_cells(wu * 92.0F, wv * 56.0F, 92, 56, salt + 23U, 1.0F), q = tile_cells(wu * 170.0F, wv * 118.0F, 170, 118, salt + 24U, 1.0F); const float crowd = soft(0.30F, 0.60F, tile_clouds(u, v, 6, 5, salt + 25U)), pit = std::min(1.0F, pits) * soft(0.36F, 0.10F, p.first * (0.7F + 1.1F * p.code) + 0.16F * (tile_noise(u * 170.0F, v * 170.0F, 170, 170, salt + 33U) - 0.5F)) * soft(0.85F - 0.55F * crowd * pits, 0.60F - 0.55F * crowd * pits, p.code), dot = std::min(1.0F, pits) * soft(0.32F, 0.12F, q.first) * soft(0.50F, 0.35F, q.code);
        const auto split = [&](int n, int m, float wide, std::uint32_t w) { const float x = u * static_cast<float>(n) + 1.5F * (tile_noise(u * 7.0F, v * 11.0F, 7, 11, salt + w) - 0.5F) + 0.35F * (tile_noise(u * 30.0F, v * 46.0F, 30, 46, salt + w) - 0.5F), id = std::floor(x), there = tile_noise((id + 0.5F) * 1.0F, v * static_cast<float>(m), n, m, salt + w + 1U); return soft(wide * soft(0.46F, 0.66F, there) + 1.0e-4F, 0.0F, std::abs(x - id - 0.5F)); }; // upright cracks that open and close along their way
        const float line = std::min(1.0F, 0.9F * age * cracks) * split(24, 5, 0.085F, 34U) * soft(0.35F, 0.50F, tile_clouds(u, v, 13, 7, salt + 28U) + 0.25F * age), hair = 0.35F * std::min(1.0F, 1.3F * age * cracks) * split(64, 11, 0.12F, 36U);
        const float soft1 = tile_clouds(u, v, 24, 18, salt + 29U), grain = tile_noise(u * 240.0F, v * 200.0F, 240, 200, salt + 30U), scale = tile_noise(wu * 84.0F, wv * 30.0F, 84, 30, salt + 31U); const float deep = std::max(pit * (1.0F - 0.45F * age), 0.7F * dot * (1.0F - 0.4F * age));
        t.color = Float3{kGrey, kGrey, kGrey} * (1.0F + 0.26F * (soft1 - 0.5F) + 0.14F * (grain - 0.5F) + 0.20F * age * (scale - 0.5F)); t.color = mix(t.color, Float3{0.150F, 0.086F, 0.066F}, 0.52F * deep); t.color = mix(t.color, Float3{0.050F, 0.040F, 0.040F}, 0.88F * std::max(line, hair)); t.height = 0.0034F * soft1 + 0.0010F * grain + 0.0012F * age * scale - 0.0015F * deep - 0.0034F * line - 0.0012F * hair; t.roughness = 0.82F - 0.10F * age * scale; return t; }, T, T)); }
    { constexpr float T = kTile[2]; all.push_back(paint_material(std::max(256U, texels / 2U), 0.008F, [=](float u, float v) { SurfaceTexel t; // u along the edge, v through the bark: breathing channels run that way, a line for each year the other
        const float wu = u + 0.012F * (tile_clouds(u, v, 9, 7, salt + 41U) - 0.5F), wv = v + 0.018F * (tile_clouds(u, v, 7, 5, salt + 42U) - 0.5F); const Cells a = tile_cells(wu * 26.0F, wv * 6.0F, 26, 6, salt + 43U, 1.0F), b = tile_cells(wu * 60.0F, wv * 18.0F, 60, 18, salt + 44U, 1.0F); const float slot = soft(0.30F, 0.16F, a.first) * soft(0.62F, 0.52F, a.code), fleck = soft(0.30F, 0.14F, b.first) * soft(0.45F, 0.30F, b.code), year = 0.5F + 0.5F * std::cos(kTurn * (wv * 22.0F)), grain = tile_noise(u * 150.0F, v * 150.0F, 150, 150, salt + 45U), cloud = tile_clouds(u, v, 14, 12, salt + 46U);
        t.color = Float3{kGrey, kGrey, kGrey} * (1.04F - 0.16F * year * year * year + 0.16F * (grain - 0.5F) + 0.24F * (cloud - 0.5F)); t.color = mix(t.color, Float3{0.085F, 0.050F, 0.036F}, 0.85F * std::max(slot, 0.65F * fleck)); t.height = 0.0010F * cloud + 0.0005F * grain - 0.0005F * year - 0.0030F * slot - 0.0012F * fleck; t.roughness = 0.90F; return t; }, T, T)); }
    for (PlantMaterial& m : all) { m.leaf = false; m.wax = 0.0F; } return all;
}

// ---- Polygons ------------------------------------------------------------------------------------------------------
void CorkTree::part(Builder& b, Float3 low, Float3 high, float h) const {
    const Skin skin = skin_of(low, high, h, [&](Float3 p) { return field(p, h); }); const std::size_t count = skin.at.size(); struct Point { Spot at; float v{}, e{}; std::uint32_t color{}, normal{}, shade{}; std::uint8_t skin{}; }; std::vector<Point> points(count);
    const auto skin_at = [](const Layers& l) { return l.inner <= l.cork ? std::uint8_t{1} : l.cut > -0.0015F && l.cut >= 0.9F * std::max(l.outer, 0.8F * l.hole) ? std::uint8_t{2} : std::uint8_t{0}; };
    geo::build_detail::for_slices(static_cast<int>((count + 255U) / 256U), 6U, [&](int k) { for (std::size_t i = static_cast<std::size_t>(k) * 256U; i < std::min(count, static_cast<std::size_t>(k + 1) * 256U); ++i) {
        const Float3 p = skin.at[i], n = skin.n[i]; const Layers l = layers(p, h); Point& o = points[i]; o.at = l.at; o.e = l.e; o.skin = skin_at(l); float open = 1.0F; for (const float far : {0.010F, 0.024F, 0.055F, 0.12F}) if (far > 0.8F * h) open *= std::lerp(1.0F, std::clamp(1.25F * field(p + n * far, std::max(h, 0.012F)) / far, 0.0F, 1.0F), 0.42F);
        o.color = pack_color(color(p, n, l, o.skin) * (1.0F / kGrey), 0.0F); o.normal = pack_normal(n); o.shade = byte_of(open); } });
    struct Key { std::uint32_t point, what; bool operator==(const Key&) const = default; }; struct Hash { std::size_t operator()(const Key& k) const { return k.point * 0x9E3779B97F4A7C15ULL ^ k.what * 0xC2B2AE3D27D4EB4FULL; } }; std::unordered_map<Key, std::uint32_t, Hash> others; std::vector<std::uint32_t> own(count, 0xFFFFFFFFU);
    for (const auto& q : skin.quads) {
        std::array<int, 3> votes{}; for (const std::uint32_t i : q) ++votes[points[i].skin]; const auto what = static_cast<std::uint8_t>(std::max_element(votes.begin(), votes.end()) - votes.begin()); const int limb = points[q[0]].at.limb; if (limb < 0) continue; const Limb& l = limbs_[static_cast<std::size_t>(limb)]; auto& to = b.parts[kCork + what]; const float first = points[q[0]].at.a; std::array<std::uint32_t, 4> f{};
        for (std::size_t c = 0; c < 4U; ++c) { const std::uint32_t i = q[c]; const Point& o = points[i]; Spot at = o.at; const bool same = at.limb == limb; if (!same) at = on_limb(static_cast<std::uint32_t>(limb), skin.at[i]); const int turns = static_cast<int>(std::lround((first - at.a) / kTurn)); const bool plain = same && turns == 0 && o.skin == what;
            std::uint32_t* id = plain ? &own[i] : &others.try_emplace(Key{i, static_cast<std::uint32_t>(limb) << 5U | static_cast<std::uint32_t>(what) << 3U | static_cast<std::uint32_t>(turns + 1)}, 0xFFFFFFFFU).first->second;
            if (*id == 0xFFFFFFFFU) { *id = static_cast<std::uint32_t>(to.vertices.size()); const Float3 p = skin.at[i]; const float u = (at.a / kTurn + static_cast<float>(turns)) * std::round(std::max(1.0F, l.rounds * kTile[0] / kTile[what])), v = what == 2U ? o.e / kTile[2] : what == 0U ? (at.s + 0.8F * o.e) / kTile[0] : at.s / kTile[1]; const std::uint32_t tone = o.skin == what ? o.color : pack_color(color(p, skin.n[i], layers(p, h), what) * (1.0F / kGrey), 0.0F); to.vertices.push_back({p.x, p.y, p.z, o.normal, u, v, tone, o.shade}); }
            f[c] = *id; }
        if (length3(skin.at[q[0]] - skin.at[q[2]]) <= length3(skin.at[q[1]] - skin.at[q[3]])) to.indices.insert(to.indices.end(), {f[0], f[1], f[2], f[0], f[2], f[3]}); else to.indices.insert(to.indices.end(), {f[0], f[1], f[3], f[1], f[2], f[3]});
    }
}
void CorkTree::build(Builder& b, int level) const {
    if (limbs_.empty()) return; const std::array<float, 4> steps = film_ ? std::array{0.0055F, 0.012F, 0.028F, 0.060F} : std::array{0.011F, 0.022F, 0.045F, 0.085F}; const float h = steps[static_cast<std::size_t>(std::clamp(level, 0, 3))];
    if (level > 1) { part(b, low_, high_, h); return; } // near by, what is at the height of the eyes is finer than the limbs above
    const Limb& t = limbs_.front(); const float top = std::min(high_.y, d.strip > 0.0F ? d.strip + 0.60F : 2.6F), room = 1.65F * t.r0 + 1.4F * d.thick; Float3 low{1.0e9F, low_.y, 1.0e9F}, high{-1.0e9F, top, -1.0e9F}; for (const Limb& l : limbs_) for (const Float3& p : l.at) if (p.y < top + room) { low.x = std::min(low.x, p.x - room); low.z = std::min(low.z, p.z - room); high.x = std::max(high.x, p.x + room); high.z = std::max(high.z, p.z + room); }
    part(b, low, high, h); Float3 above = low_; above.y = top - 1.2F * h; part(b, above, high_, 1.7F * h);
}

// ---- The tree ------------------------------------------------------------------------------------------------------
namespace {
struct Grove { const char* name; float height, strip, age, thick, trunk, lichen, silver, layers, holes, flakes, stains; std::uint32_t cork, deep, cut, inner, aged; };
constexpr std::array<Grove, 4> kGroves{{
    {"untouched-oak", 7.0F, 0.0F, 0.0F, 0.055F, 0.21F, 0.35F, 0.15F, 0.35F, 0.35F, 0.0F, 0.0F, 0xA38F83, 0x684A3C, 0xBC7A50, 0xB0775B, 0x6A3426},
    {"stripped-oak", 7.2F, 2.05F, 0.0F, 0.066F, 0.20F, 0.55F, 0.65F, 0.45F, 0.7F, 0.0F, 0.0F, 0xA09488, 0x5E3C30, 0xC0703C, 0xBC7050, 0x7A3A28},
    {"weathered-oak", 7.0F, 1.95F, 0.85F, 0.068F, 0.23F, 0.85F, 0.75F, 0.60F, 0.8F, 1.0F, 1.3F, 0x9A9084, 0x553A2E, 0xC48248, 0xB4683C, 0x80402A},
    {"maroon-oak", 7.4F, 2.10F, 1.0F, 0.070F, 0.25F, 0.60F, 0.95F, 0.95F, 1.7F, 0.10F, 0.5F, 0x9C948A, 0x4E3830, 0xBE9468, 0x622A26, 0x3A1418}}};

Line crooked(BushKit& k, Float3 from, Float3 way, float length, float crook, float rise) { // wood that has changed its mind now and then
    Line l; const int n = 34; const float step = length / static_cast<float>(n), seed = k.r(0.0F, 300.0F); way = unit3(way); Float3 p = from; const auto wild = [&](float t, std::uint32_t c) { return noise3({seed + t, 0.5F, 0.5F}, 700U + c) - 0.5F; };
    for (int i = 0; i <= n; ++i) { l.points.push_back(p); const float t = 5.0F * static_cast<float>(i) / static_cast<float>(n) * std::max(1.0F, length / 2.2F); way = unit3(way + Float3{wild(t, 0U), 0.6F * wild(t, 1U), wild(t, 2U)} * (crook * 0.34F) + kUp * (rise / static_cast<float>(n))); p = p + way * step; }
    return l;
}

void cork_oak(BushKit& k) {
    CorkDials& c = *k.w.cork; const float H = k.kind->height * k.d.tall, crook = k.w.crook, clear = std::max(0.30F * H, c.strip > 0.0F ? c.strip + 0.42F : 0.0F); k.form.old = 0x6E665A; k.form.young = 0x7C7F62; k.d.bends.gravity += 0.2F;
    Habit h; h.height = H; h.reach = 0.50F * H * k.d.spread; h.clear = clear; h.thick = c.trunk; h.crook = 0.15F; h.per = 4.2F; h.shoots = 27.0F; h.shoot = 0.26F; h.lift = 0.30F; h.mess = 0.6F; k.simpler = 1; Skeleton s(k, h);
    const Float3 lean = round_(k.r(0.0F, kTurn)); const Line trunk = crooked(k, Float3{0, -0.28F, 0} - lean * 0.05F, kUp + lean * k.r(0.04F, 0.16F), clear + 0.28F, 0.42F * crook, 0.35F); const float r1 = 0.80F * c.trunk; s.wood(trunk, c.trunk, r1, 0);
    const int n = std::max(2, static_cast<int>(3.0F * k.d.stems + 0.5F)); const float turn = k.r(0.0F, kTurn);
    for (int i = 0; i < n; ++i) { const Float3 o = round_(turn + kTurn * (static_cast<float>(i) + k.r(-0.16F, 0.16F)) / static_cast<float>(n)); const float angle = i == 0 ? k.r(0.15F, 0.40F) : k.r(0.62F, 1.05F), big = (i == 0 ? 0.86F : k.r(0.52F, 0.68F)) * r1, length = (i == 0 ? 0.92F : k.r(0.82F, 1.05F)) * 0.62F * std::hypot(H - clear, h.reach); const float at = i == 0 ? 1.0F : std::max(1.0F - 0.16F * static_cast<float>(i), c.strip > 0.0F ? 0.90F : 0.55F);
        const Line l = crooked(k, trunk.at(at), kUp * std::cos(angle) + o * std::sin(angle), length, 1.35F * crook, 0.75F); s.wood(l, big, 0.24F * big, 1); s.dress(l, big, 0.24F * big, 0.24F, 0);
        const float fork = k.r(0.36F, 0.55F); const Float3 side = unit3(l.way(fork) + around(l.way(fork), k.r(0.0F, kTurn)) * 0.95F + kUp * 0.25F); const Line m = crooked(k, l.at(fork), side, 0.58F * length, 1.5F * crook, 0.6F); const float r = 0.62F * std::lerp(big, 0.24F * big, fork); s.wood(m, r, 0.26F * r, 1); s.dress(m, r, 0.26F * r, 0.22F, 1); }
    if (!k.w.corkTree) k.w.corkTree = std::make_shared<CorkTree>(c, k.r.code, k.film); k.w.corkTree->carve(k.wood); k.w.corkTree->build(k.b, k.tier); k.draw_wood();
    Blade leaf = oval(0.060F, 0.034F, hex(0x47583A), 0.30F, 0.45F, 0.12F, 0.30F); leaf.fold = 0.30F; leaf.bend = 0.35F; leaf.teeth = 0.05F; leaf.toothCount = 10; leaf.back = hex(0x9AA08C); if (k.d.own[3]) leaf.color = k.d.color[3]; for (const Shoot& q : k.shoots) k.leaves(q.line, 13, Set::Spiral, leaf, 0.08F, 0.95F, 0.45F, 0.008F);
}
bool take_cork(const BushKind& kind, std::map<std::string, std::string>& settings, BushDials& w, std::string* error) {
    const Grove* g = nullptr; for (const Grove& q : kGroves) if (std::string_view(q.name) == kind.name) g = &q; if (g == nullptr) return false; auto c = std::make_shared<CorkDials>(); c->strip = g->strip; c->age = g->age; c->thick = g->thick; c->trunk = g->trunk; c->lichen = g->lichen; c->silver = g->silver; c->layers = g->layers; c->holes = g->holes; c->flakes = g->flakes; c->stains = g->stains; c->cork = hex(g->cork); c->deep = hex(g->deep); c->cut = hex(g->cut); c->inner = hex(g->inner); c->aged = hex(g->aged); w.cork = c; return c->take(settings, error);
}
void finish_cork(const BushDials& w, float scale, PlantAsset& out) { if (w.corkTree) out.inside = [tree = w.corkTree, scale](Float3 p) { return tree->inside(p * (1.0F / scale)); }; }
} // namespace
const std::vector<BushKind>& cork_oaks() {
    static const std::vector<BushKind> all = [] { std::vector<BushKind> v; for (const Grove& g : kGroves) { BushKind k{g.name, g.height, "cork-oak", 1.0F, 0.45F, {0, 0, 0, 0, 1, 0}, cork_oak, 0.5F}; k.take = take_cork; k.coats = [](const BushDials& w, bool film, std::uint32_t texels, std::uint32_t seed) { return CorkTree::coats(*w.cork, film, texels, seed); }; k.finish = finish_cork; v.push_back(k); } return v; }(); return all;
}
} // namespace dve::vegetation
