#include "burl.hpp"

#include <atomic>
#include <thread>

#include "crystal.hpp"
#include "dve/geology/mineral_specimens.hpp"

namespace dve::vegetation {
namespace {
enum { kCrusty, kBrain, kScaly, kCracked, kSmooth, kFolded, kOpen, kBuds };
constexpr const char* kNames[]{"crusty", "brain", "scaly", "cracked", "smooth", "folded", "open", "buds"};
struct Cell { float first{9}, second{9}, code{}; Float3 to{}; }; // the nearest middle in space
Cell cells3(Float3 p, std::uint32_t salt, float loose = 0.85F) noexcept {
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); Cell c;
    for (int k = cz - 1; k <= cz + 1; ++k) for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const std::uint32_t h = static_cast<std::uint32_t>(i) * 73856093U ^ static_cast<std::uint32_t>(j) * 19349663U ^ static_cast<std::uint32_t>(k) * 83492791U ^ salt * 2654435761U;
        const Float3 to{static_cast<float>(i) + 0.5F + loose * (chance(h) - 0.5F) - p.x, static_cast<float>(j) + 0.5F + loose * (chance(h + 1U) - 0.5F) - p.y, static_cast<float>(k) + 0.5F + loose * (chance(h + 2U) - 0.5F) - p.z}; const float d = length3(to);
        if (d < c.first) { c.second = c.first; c.first = d; c.code = chance(h + 3U); c.to = to; } else c.second = std::min(c.second, d);
    }
    return c;
}
float dome(float d, float r = 0.80F) noexcept { return std::sqrt(std::max(0.0F, 1.0F - d * d / (r * r))); }
float bump(const Cell& c, float low, float more, float r = 0.80F) noexcept { return dome(c.first, r) * (low + more * c.code * soft(0.0F, 0.30F, c.second - c.first)); } // no two alike, yet no steps between them
float ridge(float n) noexcept { return 1.0F - std::abs(2.0F * n - 1.0F); }
Float3 bent(Float3 p, float by, std::uint32_t salt) noexcept;
constexpr float kLobed[]{0.85F, 0.95F, 0.35F, 0.40F, 0.40F, 1.0F, 0.60F, 0.15F}; // how much a kind is several swellings grown together
Cell lobes(Float3 d, std::uint32_t code) noexcept { return cells3(bent(d * 1.12F, 0.45F, code + 60U) + Float3{chance(code + 61U), chance(code + 62U), chance(code + 63U)}, code + 64U, 0.95F); }
Float3 bent(Float3 p, float by, std::uint32_t salt) noexcept { return p + Float3{noise3(p * 1.7F, salt) - 0.5F, noise3(p * 1.7F, salt + 1U) - 0.5F, noise3(p * 1.7F, salt + 2U) - 0.5F} * by; }
} // namespace

std::vector<std::string> Burls::names() { return {std::begin(kNames), std::end(kNames)}; }

bool BurlDials::take(std::map<std::string, std::string>& settings, const std::string& bark, std::string* error) {
    if (const auto it = settings.find("burl"); it != settings.end()) {
        kind = it->second; settings.erase(it); if (kind == "none") { kind.clear(); settings.erase("burls"); return true; }
        if (std::find(std::begin(kNames), std::end(kNames), kind) == std::end(kNames)) { std::string known; for (const char* n : kNames) known += std::string(known.empty() ? "" : ", ") + n; set_error(error, "no burl is called '" + kind + "'; there are " + known); return false; }
        count = kind == "buds" ? 36.0F : 3.0F;
    } else { // what such a tree usually has
        const auto is = [&](std::initializer_list<const char*> all) { for (const char* n : all) if (bark == n) return true; return false; };
        kind = is({"birch", "river-birch", "paperbark-maple", "aspen", "golden-birch", "yellow-birch", "paper-birch", "gray-birch", "young-aspen"}) ? "cracked" : is({"pine", "spruce", "sycamore", "aleppo-pine"}) ? "smooth" : is({"cottonwood", "redwood", "sequoia"}) ? "folded" : is({"oak", "ash", "fir", "sugar-maple"}) ? "brain" : is({"gum", "beech", "cherry"}) ? "folded" : "crusty";
    }
    if (kind == "buds") size = 0.26F;
    if (const auto it = settings.find("burl_stone"); it != settings.end()) { stone = it->second; settings.erase(it); if (stone == "none") stone.clear(); else { if (count <= 0.0F) count = 5.0F; size = 0.62F; } }
    if (const auto it = settings.find("burl_style"); it != settings.end()) { style = it->second; settings.erase(it); }
    if (!stone.empty() && stone != "ocean-jasper" && stone != "jade" && stone != "malachite" && stone != "rhodochrosite" && stone != "tigers-eye" && stone != "olivine") { set_error(error, "burl_stone is a stone that is not clear: ocean-jasper, jade, malachite, rhodochrosite, tigers-eye or olivine"); return false; }
    if (stone.empty() && !style.empty()) { set_error(error, "burl_style needs a burl_stone"); return false; }
    if (!take_number(settings, "burl_polish", polish, 0, 1, error) || !take_number(settings, "burl_grain", grain, 0.2F, 5, error) || !take_number(settings, "burl_side", side, -1, 1, error)) return false;
    return take_number(settings, "burls", count, 0, 200, error) && take_number(settings, "burl_size", size, 0.03F, 3, error) && take_number(settings, "burl_out", out, 0.1F, 1.6F, error) && take_number(settings, "burl_low", low, 0, 1, error) && take_number(settings, "burl_moss", moss, 0, 1, error) && take_number(settings, "burl_at", at, 0, 1, error) && take_color(settings, "burl_color", color, error);
}

void Burls::spread(const BurlDials& dials, float around, float along, std::uint32_t seed, const std::function<float(float, float)>& taken) {
    d_ = dials; around_ = around; along_ = along; kind_ = static_cast<int>(std::find(std::begin(kNames), std::end(kNames), d_.kind) - std::begin(kNames)); spots_.clear(); Rolls r{seed * 6007U + 19U}; const float R = around / kTurn; const int n = static_cast<int>(d_.count);
    for (int i = 0; i < n; ++i) {
        Spot best; float room = -1.0e9F; const float big = i == 0 ? 1.0F : 0.32F + 0.75F * std::pow(r(), 1.6F); const float rad = R * d_.size * big;
        for (int t = 0, tries = taken ? 48 : 14; t < tries; ++t) { // near others, but not in them
            Spot q; q.radius = rad; q.code = static_cast<std::uint32_t>(r() * 4.0e9F); const float h = r(); q.v = d_.at >= 0.0F ? d_.at + 0.10F * (h - 0.5F) : i == 0 ? 0.32F + 0.4F * h : std::lerp(h, h * h * h, d_.low); q.v = std::clamp(q.v, std::min(0.45F, 0.9F * rad / along), std::max(0.55F, 1.0F - 1.4F * rad / along)); q.u = r(); if (d_.side >= -1.0F && i % 4 != 3) { q.u = d_.side + (i % 2 == 0 ? 1.0F : -1.0F) * (0.08F + 0.17F * q.u); q.u -= std::floor(q.u); }
            float near = 1.0e9F; for (const Spot& o : spots_) { const float du = (q.u - o.u - std::round(q.u - o.u)) * around, dv = (q.v - o.v) * along; near = std::min(near, std::sqrt(du * du + dv * dv) - 0.80F * (q.radius + o.radius)); }
            const float clash = taken ? std::max(0.0F, taken(q.u, q.v) + 0.95F * rad) / rad : 0.0F; const float score = -8.0F * clash + (spots_.empty() ? 1.0F : near < 0.0F ? near * 6.0F / rad : (n > 8 ? 0.25F : -0.35F) * std::min(near / R, 1.5F) + 0.8F * r()); if (score > room) { room = score; best = q; }
        }
        if (room < -2.4F) continue; spots_.push_back(best);
    }
}
void Burls::knots(Bark& bark) const { for (const Spot& s : spots_) if (s.radius > 0.03F) bark.knots.push_back({s.u * around_, s.v * along_, 0.62F * s.radius, 0.10F * s.radius, 0.0F}); }
float Burls::swell(float u, float v) const noexcept { float z = 0.0F; for (const Spot& s : spots_) { const float du = (u - s.u - std::round(u - s.u)) * around_, dv = (v - s.v) * along_, up = dv > 0.0F ? 0.62F : 1.15F, d2 = (du * du + dv * dv * up * up) / (s.radius * s.radius); if (d2 < 9.0F) z = std::max(z, (of_stone() ? 0.15F : 0.42F) * s.radius * std::exp(-0.9F * d2)); } return z; }

void Burls::taper(const std::function<float(float)>& of) { for (Spot& s : spots_) s.radius *= of(s.v); }

void Burls::seat(const std::function<Float3(float, float)>& surface, const std::function<Float3(float, float)>& outwards, const Bark& bark) {
    bodies_.clear(); outer_ = bark.outside; inner_ = bark.inside; { const float bright = dot3(outer_, {0.3F, 0.5F, 0.2F}); if (bright > 0.16F) outer_ = mix(outer_, Float3{0.115F, 0.095F, 0.075F}, std::min(0.85F, (bright - 0.16F) * 4.0F)); if (d_.color.x >= 0.0F) { outer_ = d_.color; inner_ = d_.color * 1.25F; } else if (kind_ == kCracked) inner_ = Float3{0.34F, 0.145F, 0.045F}; } wood_ = bark.wood; core_ = bark.core; deep_ = mix(bark.inside * 0.22F, Float3{0.012F, 0.009F, 0.007F}, 0.5F);
    for (const Spot& s : spots_) { Body q; q.code = s.code + 7919U * static_cast<std::uint32_t>(kind_); /* the same seed gives another kind another outline */ q.r = s.radius; q.out = d_.out * (kind_ == kBuds ? 0.95F : 1.0F); q.n = unit3(outwards(s.u, s.v)); Float3 up = surface(s.u, std::min(s.v + 0.01F, 1.0F)) - surface(s.u, std::max(s.v - 0.01F, 0.0F)); up = unit3(up - q.n * dot3(up, q.n)); q.up = up; q.across = cross3(up, q.n); q.wide = kind_ == kBuds ? 1.0F : std::lerp(0.88F, 1.30F, chance(q.code + 71U)); q.tall = kind_ == kBuds ? 1.0F : std::lerp(1.35F, 0.85F, chance(q.code + 72U)); q.lean = 0.5F * (chance(q.code + 73U) - 0.5F); q.at = surface(s.u, s.v) - q.n * (0.36F * q.r); bodies_.push_back(q); }
}

Float3 Burls::point(const Body& q, Float3 d, float height) const noexcept { // d: z out of the trunk, y up it
    const float lobed = kLobed[kind_], lump = 0.36F * (clouds3(d * 1.35F, q.code) - 0.5F) + 0.75F * lobed * (dome(lobes(d, q.code).first, 1.0F) - 0.68F), k = 1.0F + lump + height; const float top = std::max(0.0F, d.y) * std::max(0.0F, 1.0F - d.z); // it runs out upwards and hangs over below
    const float x = d.x * k * q.wide, y = d.y * k * 0.92F * q.tall + 0.38F * top - 0.12F * std::max(0.0F, d.z); const Float3 p{x, y + q.lean * x, d.z * k * (q.out + 0.18F) - 0.22F * std::max(0.0F, q.wide - 1.0F) * d.x * d.x}; return q.at + (q.across * p.x + q.up * p.y + q.n * p.z) * q.r;
}
Burls::Skin Burls::skin(const Body& q, Float3 d) const noexcept {
    Skin s; const std::uint32_t c = q.code; const float metres = q.r, size = std::clamp(metres / 0.16F, 0.45F, 2.6F); // small ones have fewer lumps, not finer ones
    const Float3 p = d * size, w = bent(p, 0.75F, c + 20U); const float grit = noise3(p * 26.0F, c + 9U) - 0.5F, fine = noise3(p * 60.0F, c + 10U) - 0.5F; const auto low = [&](float f, float at) { return soft(at, 0.0F, f); };
    if (kind_ == kCrusty) {
        const Cell a = cells3(w * 1.25F, c + 1U), b = cells3(w * 2.9F, c + 2U), e = cells3(p * 7.0F, c + 3U); const float la = dome(a.first);
        s.height = (0.15F * la + 0.16F * bump(b, 0.4F, 1.2F) + 0.085F * bump(e, 0.4F, 1.3F) + 0.022F * grit + 0.008F * fine) / size; s.crevice = std::clamp(0.45F * low(b.second - b.first, 0.22F) + 0.50F * low(e.second - e.first, 0.25F) + 0.55F * low(a.second - a.first, 0.16F), 0.0F, 1.0F); s.fresh = soft(0.86F, 0.93F, e.code) * 0.8F;
    } else if (kind_ == kBrain) {
        const Cell a = cells3(w * 0.95F, c + 1U), b = cells3(bent(p, 1.1F, c + 24U) * 2.1F, c + 2U), e = cells3(w * 5.2F, c + 3U); const float fold = ridge(noise3(w * 3.4F, c + 5U));
        s.height = (0.26F * dome(a.first) + 0.19F * bump(b, 0.5F, 0.9F) + 0.05F * dome(e.first) - 0.05F * soft(0.86F, 0.99F, fold) + 0.010F * grit + 0.004F * fine) / size; s.crevice = std::clamp(0.85F * low(a.second - a.first, 0.13F) + 0.62F * low(b.second - b.first, 0.17F) + 0.25F * low(e.second - e.first, 0.2F) + 0.4F * soft(0.86F, 0.99F, fold), 0.0F, 1.0F); s.fresh = 0.5F * soft(0.75F, 0.95F, noise3(w * 2.2F, c + 7U));
    } else if (kind_ == kScaly) { // blunt cones in rows, each over the one below
        const Cell a = cells3(Float3{p.x * 4.6F, p.y * 5.4F, p.z * 4.6F} + Float3{0.25F * grit, 0, 0}, c + 1U, 0.55F), e = cells3(p * 13.0F, c + 3U); const float cone = std::max(0.0F, 1.0F - 1.25F * a.first);
        s.height = (0.17F * std::pow(cone, 0.8F) * (0.7F + 0.6F * a.code * soft(0.0F, 0.3F, a.second - a.first)) + 0.07F * a.to.y * cone * soft(0.0F, 0.2F, a.second - a.first) + 0.022F * dome(e.first) + 0.012F * grit) / size; s.crevice = std::clamp(0.9F * low(a.second - a.first, 0.20F) + 0.2F * low(e.second - e.first, 0.2F), 0.0F, 1.0F);
    } else if (kind_ == kCracked) { // grey plates that the growing wood has pulled apart
        const Cell a = cells3(Float3{w.x * 4.8F, w.y * 5.6F, w.z * 4.8F}, c + 1U, 0.95F), e = cells3(p * 11.0F, c + 3U); const float gap = a.second - a.first, wide = 0.10F + 0.22F * noise3(p * 1.3F, c + 6U), plate = soft(wide * 0.45F, wide * 1.35F, gap + 0.10F * grit), split = low(e.second - e.first, 0.16F);
        s.height = (0.045F * plate * (0.7F + 0.6F * a.code) - 0.014F * plate * split + 0.012F * grit + 0.005F * fine) / size; s.fresh = 1.0F - plate; s.crevice = 0.45F * plate * split + 0.30F * soft(0.45F, 0.1F, gap / std::max(wide, 0.01F)) * (1.0F - plate);
    } else if (kind_ == kSmooth) { // the bark of the trunk, drawn over it, with a few ledges
        const float ledge = ridge(noise3({w.x * 0.9F, w.y * 2.6F, w.z * 0.9F}, c + 5U)); const Cell e = cells3(Float3{w.x * 7.0F, w.y * 10.0F, w.z * 7.0F}, c + 3U);
        s.height = (0.07F * (clouds3(p * 2.2F, c + 7U) - 0.5F) - 0.075F * soft(0.84F, 0.99F, ledge) + 0.022F * soft(0.05F, 0.2F, e.second - e.first) + 0.010F * grit + 0.004F * fine) / size; s.crevice = std::clamp(0.9F * soft(0.86F, 0.99F, ledge) + 0.40F * low(e.second - e.first, 0.13F), 0.0F, 1.0F); s.fresh = soft(0.80F, 0.92F, e.code) * 0.7F;
    } else if (kind_ == kFolded) { // heavy folds with the grain running over them
        const Float3 v = bent(p, 1.5F, c + 28U); const Cell a = cells3(v * 0.80F, c + 1U), b = cells3(v * 1.7F, c + 2U); const float lines = 0.7F * noise3({v.x * 13.0F, v.y * 2.6F, v.z * 13.0F}, c + 8U) + 0.3F * noise3(p * 17.0F, c + 14U) - 0.5F;
        s.height = (0.40F * dome(a.first, 0.95F) + 0.24F * bump(b, 0.4F, 1.2F, 0.9F) + 0.030F * lines + 0.010F * grit) / size; s.crevice = std::clamp(0.95F * low(a.second - a.first, 0.20F) + 0.55F * low(b.second - b.first, 0.20F) + 0.35F * soft(0.05F, -0.35F, lines), 0.0F, 1.0F); s.fresh = 0.55F * soft(0.35F, 0.75F, noise3(v * 1.6F, c + 7U));
    } else if (kind_ == kOpen) { // the bark is gone from its middle: bare wood that swirls round old buds
        const Float3 v = bent(p, 1.0F, c + 28U); const Cell a = cells3(v * 0.80F, c + 1U), b = cells3(w * 2.9F, c + 2U), e = cells3(p * 7.0F, c + 3U); const float edge = 0.42F + 0.55F * (clouds3(p * 1.8F, c + 11U) - 0.5F); s.bare = soft(edge, edge + 0.07F, d.z); const float swirl = a.first * 3.6F + 2.4F * noise3(v * 1.2F, c + 12U) + 0.35F * noise3(v * 5.0F, c + 13U);
        s.ring = 0.5F + 0.5F * std::sin(kTurn * 2.4F * swirl); const float bark = 0.16F + 0.115F * dome(b.first) + 0.05F * dome(e.first) + 0.02F * grit, wood = 0.18F * dome(a.first) + 0.010F * s.ring - 0.10F * soft(0.05F, 0.0F, a.second - a.first) * soft(0.4F, 0.7F, a.code); s.height = std::lerp(bark, wood, s.bare) / size;
        s.crevice = std::lerp(std::clamp(0.45F * low(b.second - b.first, 0.22F) + 0.50F * low(e.second - e.first, 0.25F), 0.0F, 1.0F), std::clamp(0.9F * soft(0.20F, 0.05F, a.first) * a.code + 0.8F * low(a.second - a.first, 0.05F), 0.0F, 1.0F), s.bare);
    } else { // buds: smooth knobs, some of them burst
        const float slit = std::abs(d.x + 0.25F * (noise3(d * 2.0F, c + 4U) - 0.5F)), burst = chance(c + 5U) < 0.45F ? soft(0.10F, 0.0F, slit) * soft(0.25F, 0.6F, d.z) : 0.0F; const Cell e = cells3(d * 5.0F, c + 3U);
        s.height = 0.10F * (clouds3(d * 1.8F, c + 7U) - 0.5F) - 0.24F * burst + 0.012F * grit + 0.02F * soft(0.02F, 0.10F, e.second - e.first); s.crevice = std::clamp(burst + 0.35F * low(e.second - e.first, 0.05F), 0.0F, 1.0F); s.fresh = 0.35F * soft(0.4F, 0.75F, noise3(d * 2.4F, c + 6U));
    }
    const Cell big = lobes(d, c); s.crevice = std::min(1.0F, s.crevice + 0.75F * kLobed[kind_] * soft(0.16F, 0.02F, big.second - big.first)); return s;
}

void Burls::build(Builder& b, std::uint32_t part, int level, bool film) const {
    std::size_t index = 0U; for (const Body& q : bodies_) {
        ++index; if (level > 2 && q.r < 0.05F) continue; const float edge = film ? 0.0026F : 0.0052F; const int nu = std::clamp(static_cast<int>(kTurn * q.r / edge), 20, film ? 900 : 400) >> level, nv = std::max(5, nu * 2 / 5); const auto way = [](float u, float v) { const float a = kTurn * u, e = 0.31F * kTurn * std::clamp(v, 0.0F, 1.0F); return Float3{std::sin(e) * std::cos(a), std::sin(e) * std::sin(a), std::cos(e)}; }; // from the middle to a little behind the skin of the trunk
        const float tiles = std::max(1.0F, std::round(kTurn * q.r / 0.14F));
        b.sheet(part, std::max(nu, 8), nv, 0U, [&](float u, float v) { const Float3 d = way(u, 1.0F - v); return point(q, d, skin(q, d).height); },
            [&](float u, float v) { const Float3 d = way(u, 1.0F - v); const Skin s = skin(q, d); const Float3 p = d * std::clamp(q.r / 0.16F, 0.45F, 2.6F); const float cloud = clouds3(p * 1.6F, q.code + 40U), speck = noise3(p * 22.0F, q.code + 41U); Float3 c = mix(outer_, mix(outer_, inner_, 0.45F) * 0.8F, soft(0.35F, 0.7F, cloud)) * (0.72F + 0.42F * speck);
                if (kind_ == kCrusty || kind_ == kBrain) c = c * 0.80F; if (kind_ == kFolded) c = mix(c, inner_ * (0.75F + 0.5F * speck), 0.45F); c = mix(c, inner_ * (0.85F + 0.6F * speck), 0.85F * s.fresh); if (s.bare > 0.0F) c = mix(c, mix(mix(core_, Float3{0.30F, 0.13F, 0.055F}, 0.4F), mix(wood_, Float3{0.50F, 0.34F, 0.20F}, 0.5F), 0.15F + 0.75F * s.ring) * (0.70F + 0.35F * cloud + 0.12F * speck), s.bare); c = mix(c, deep_, 0.88F * s.crevice);
                if (d_.moss > 0.0F) { const Float3 at = unit3(q.across * d.x + q.up * d.y + q.n * d.z); const float green = soft(0.72F, 1.00F, 0.75F * clouds3(p * 2.6F, q.code + 43U) + 0.25F * speck + 0.30F * at.y + 0.50F * d_.moss) * (1.0F - 0.6F * s.bare); c = mix(c, mix(Float3{0.030F, 0.040F, 0.012F}, Float3{0.085F, 0.100F, 0.026F}, speck) * (1.0F - 0.6F * s.crevice), 0.85F * green); }
                c = c * (0.55F + 0.45F * soft(1.0F, 0.72F, 1.0F - v)); return pack_color({std::max(c.x, 0.0F), std::max(c.y, 0.0F), std::max(c.z, 0.0F)}, 0.0F); },
            [&](float u, float v) { return std::array<float, 2>{u * tiles, v * std::max(1.0F, std::round(0.45F * tiles))}; }, true, 0.0022F);
    }
}
PlantMaterial Burls::material(bool film, std::uint32_t salt) const { // fine cracks and grit; the points carry the colour
    const float k0 = kind_ == kOpen ? 0.30F : kind_ == kBuds ? 0.5F : 1.0F;
    PlantMaterial m = paint_material(film ? 1024U : 512U, 0.0035F, [&](float u, float v) { SurfaceTexel t; const float bend = tile_clouds(u, v, 7, 7, salt); const Cells a = tile_cells(u * 17.0F + bend, v * 17.0F + bend, 17, 17, salt + 1U), b = tile_cells(u * 43.0F + bend, v * 43.0F, 43, 43, salt + 3U); const float crack = soft(0.13F, 0.02F, a.second - a.first), small = soft(0.16F, 0.02F, b.second - b.first), grain = tile_noise(u * 120.0F, v * 120.0F, 120, 120, salt + 5U);
        t.height = k0 * 0.0035F * (0.35F + 0.35F * a.code + 0.20F * b.code + 0.10F * grain - 0.40F * crack - 0.18F * small); const float k = (0.86F + 0.22F * (a.code - 0.5F) + 0.14F * (grain - 0.5F)) * (1.0F - 0.50F * k0 * crack) * (1.0F - 0.25F * k0 * small); t.color = {k, k, k}; t.roughness = 0.90F; t.occlusion = 1.0F - 0.5F * crack; return t; }, 0.14F, 0.14F);
    m.leaf = false; m.ages = false; m.relief = 0.0035F; return m;
}

bool Burls::petrify(PlantAsset& tree, float unit, bool film, std::uint32_t seed, std::string* error) const {
    if (bodies_.empty()) return true;
    static constexpr const char* kSeas[]{"leopard", "moss", "harbor", "tidepool", "sunset", "forest", "pearl", "kelp"}; auto scene = std::make_shared<geo::SpecimenScene>(); scene->name = "burls of " + d_.stone;
    const bool sea = d_.stone == "ocean-jasper", mixed = sea && (d_.style.empty() || d_.style == "mixed"); std::size_t index = 0U;
    for (const Body& q : bodies_) {
        const std::uint32_t code = q.code; std::uint32_t material = 0U;
        if (mixed ? index < std::size(kSeas) : index == 0U) { // the stone comes from the gem maker
            std::map<std::string, std::string> dials; if (mixed) dials["style"] = kSeas[(index + seed) % std::size(kSeas)]; else if (!d_.style.empty()) dials["style"] = d_.style; PlantAsset sample;
            if (!grow_gem(d_.stone, dials, seed * 13U + static_cast<std::uint32_t>(index), 0.0F, false, sample, error)) return false;
            if (!dials.empty()) { set_error(error, "burl_style is for ocean-jasper"); return false; }
            if (!sample.crystals || sample.crystals->scene->materials.empty() || sample.crystals->scene->materials.front().effect != geo::GemEffect::Body) { set_error(error, "burl_stone is a stone that is not clear: ocean-jasper, jade, malachite, rhodochrosite, tigers-eye or olivine"); return false; }
            auto m = sample.crystals->scene->materials.front(); m.broken = true; m.roughness = 0.34F; m.cloud[1] *= 1.15F / d_.grain; scene->materials.push_back(std::move(m));
        }
        material = static_cast<std::uint32_t>(mixed ? index % std::size(kSeas) : 0U); ++index;
        // The burl as a distance from its middle in every direction. Ocean jasper grows like this by itself: bubbles on bubbles
        const float size = std::clamp(q.r / 0.16F, 0.7F, 2.6F), scale = 1.0F / unit; const auto rough = [&](Float3 d) { const Float3 w = bent(d * size, 0.6F, code + 20U); const Cell a = cells3(w * 1.25F, code + 1U), b = cells3(w * 2.7F, code + 2U), e = cells3(d * size * 6.5F, code + 3U); const float grit = noise3(d * size * 24.0F, code + 9U) - 0.5F;
            const float deep = std::clamp(0.75F * soft(0.20F, 0.0F, a.second - a.first) + 0.40F * soft(0.16F, 0.0F, b.second - b.first) + 0.12F * soft(0.2F, 0.0F, e.second - e.first), 0.0F, 1.0F); return std::array<float, 2>{(0.21F * dome(a.first) + 0.060F * bump(b, 0.6F, 0.9F) + 0.004F * dome(e.first) + 0.010F * grit * deep) / size, deep}; };
        const int nu = std::clamp(static_cast<int>(kTurn * q.r / (film ? 0.0035F : 0.0065F)), 64, film ? 720 : 360), nv = nu / 2; const auto wide = static_cast<std::size_t>(nu); std::vector<float> far(wide * static_cast<std::size_t>(nv + 1)), worn(far.size());
        const auto way = [&](int i, int j) { const float a = kTurn * static_cast<float>(i) / static_cast<float>(nu), e = 0.5F * kTurn * static_cast<float>(j) / static_cast<float>(nv); return Float3{std::sin(e) * std::cos(a), std::sin(e) * std::sin(a), std::cos(e)}; };
        const auto row_of = [&](std::size_t row) { for (int i = 0; i < nu; ++i) { const int j = static_cast<int>(row); const Float3 e = way(i, j); Float3 d = e, p{}; std::array<float, 2> s{};
            for (int k = 0; k < 7; ++k) { s = rough(d); const Float3 at = point(q, d, s[0]) - q.at; p = {dot3(at, q.across), dot3(at, q.up), dot3(at, q.n)}; d = unit3(d + (e - unit3(p)) * 0.9F); }
            const std::size_t to = row * wide + static_cast<std::size_t>(i); far[to] = length3(p) * scale * (e.z < 0.0F ? 1.0F + 0.45F * std::max(e.z, -1.0F) : 1.0F); worn[to] = s[1]; } };
        { std::atomic<std::size_t> next{0}; const auto work = [&] { for (std::size_t row = next++; row <= static_cast<std::size_t>(nv); row = next++) row_of(row); }; std::vector<std::jthread> team; for (int t = 1; t < 4; ++t) team.emplace_back(work); work(); }
        for (const std::size_t row : {std::size_t{0}, static_cast<std::size_t>(nv)}) { float sum = 0.0F; for (std::size_t i = 0; i < wide; ++i) sum += far[row * wide + i]; for (std::size_t i = 0; i < wide; ++i) far[row * wide + i] = sum / static_cast<float>(nu); }
        const float r = q.r * scale; auto skin = std::make_shared<geo::CrystalSkin>(); skin->size = r; geo::PolygonMesh& mesh = skin->mesh; const float smooth = d_.polish, own = 0.45F;
        for (int j = 0; j <= nv; ++j) for (int i = 0; i < nu; ++i) { const std::size_t at = static_cast<std::size_t>(j) * wide + static_cast<std::size_t>(i); const Float3 p = way(i, j) * far[at]; mesh.positions.push_back({p.x, p.y, p.z}); geo::SurfaceLook l{}; l.roughness = std::lerp(1.0F, own - 0.35F * worn[at], soft(smooth - 0.25F, smooth + 0.25F, worn[at] + 0.001F)); if (smooth <= 0.0F) l.roughness = own; mesh.looks.push_back(l); }
        mesh.normals.assign(mesh.positions.size(), {}); const auto put = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) { const geo::Vec3 k = geo::cross3(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]); mesh.triangles.insert(mesh.triangles.end(), {a, b, c}); for (const auto i : {a, b, c}) mesh.normals[i] = mesh.normals[i] + k; };
        for (int j = 0; j < nv; ++j) for (int i = 0; i < nu; ++i) { const auto at = [&](int x, int y) { return static_cast<std::uint32_t>(y * nu + x % nu); }; if (j > 0) put(at(i, j), at(i, j + 1), at(i + 1, j)); if (j + 1 < nv) put(at(i + 1, j), at(i, j + 1), at(i + 1, j + 1)); }
        for (const int j : {0, nv}) for (int i = 0; i < nu; ++i) mesh.normals[static_cast<std::size_t>(j) * wide + static_cast<std::size_t>(i)] = {0, 0, j == 0 ? 1.0F : -1.0F};
        for (auto& k : mesh.normals) { const float l = geo::length3(k); k = l > 1.0e-12F ? k * (1.0F / l) : geo::Vec3{0, 0, 1}; }
        const auto table = std::make_shared<const std::vector<float>>(far), low = std::make_shared<const std::vector<float>>(worn);
        const auto look = [nu, nv, wide](const std::vector<float>& t, geo::Vec3 q_) { const float l = std::max(geo::length3(q_), 1.0e-6F), v = std::clamp(std::acos(std::clamp(q_.z / l, -1.0F, 1.0F)) / (0.5F * kTurn) * static_cast<float>(nv), 0.0F, static_cast<float>(nv) - 0.001F); float a = std::atan2(q_.y, q_.x) / kTurn; a = (a - std::floor(a)) * static_cast<float>(nu); const int i = static_cast<int>(a), j = static_cast<int>(v); const float g = a - static_cast<float>(i), f = v - static_cast<float>(j);
            const auto k = [&](int x, int y) { return t[static_cast<std::size_t>(y) * wide + static_cast<std::size_t>(x % nu)]; }; return std::lerp(std::lerp(k(i, j), k(i + 1, j), g), std::lerp(k(i, j + 1), k(i + 1, j + 1), g), f); };
        skin->distance = [table, look](geo::Vec3 p) { return 0.75F * (geo::length3(p) - look(*table, p)); }; skin->worked = [low, look, smooth](geo::Vec3 p) { return look(*low, p) < smooth; };
        geo::CrystalForm form; for (int i = 0; i < 40; ++i) { const float z = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / 40.0F, a = 2.3999632F * static_cast<float>(i), s = std::sqrt(1.0F - z * z); const geo::Vec3 k{s * std::cos(a), s * std::sin(a), z}; float d = 0.0F; for (const geo::Vec3 p : mesh.positions) d = std::max(d, geo::dot3(k, p)); form.push_back({k, d + 0.07F * r}); } // with room for cubes, which stand out of the surface
        const auto v = [](Float3 p) { return geo::Vec3{p.x, p.y, p.z}; }; auto& c = geo::add_crystal(*scene, std::move(form), v(q.at * scale), geo::CrystalFrame{v(q.across), v(q.up), v(q.n)}, r, r, material); c.skin = std::move(skin); c.id = geo::pcg_u32(code + 11U);
    }
    auto to = std::make_shared<PlantCrystals>(); to->scene = std::move(scene); to->unit = unit; to->share = 0.25F; to->casts = true;
    if (tree.crystals) { auto both = std::make_shared<PlantCrystals>(*tree.crystals); both->casts = true; both->more.push_back(std::move(to)); tree.crystals = std::move(both); } else tree.crystals = std::move(to);
    return true;
}
} // namespace dve::vegetation
