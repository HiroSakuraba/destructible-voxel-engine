#include "produce.hpp"
#include "bark.hpp"

#include <cstring>
#include <bit>

namespace dve::vegetation::produce {
namespace {
constexpr float kMargin = 0.014F; // of a place in the map: what lies beyond the seam is painted there too
float bell_of(Rolls& r) { return (r() + r() + r() + r() - 2.0F) * 0.87F; } // about -1.7 .. 1.7, mostly near 0
float smooth_through(const std::array<float, 7>& w, float v) { // Catmull-Rom
    const float x = std::clamp(v, 0.0F, 1.0F) * 6.0F; const int i = std::min(5, static_cast<int>(x)); const float t = x - static_cast<float>(i); const auto at = [&](int k) { return w[static_cast<std::size_t>(std::clamp(k, 0, 6))]; };
    const float a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2); return b + 0.5F * t * (c - a + t * (2.0F * a - 5.0F * b + 4.0F * c - d + t * (3.0F * (b - c) + d - a)));
}
float gauss(float x) { return std::exp(-x * x); }
float distance_to(const std::vector<std::array<float, 2>>& line, float x, float y) {
    float best = 1.0e9F; for (std::size_t i = 0; i < line.size(); ++i) { const auto& a = line[i]; const auto& b = line[(i + 1U) % line.size()]; const float ex = b[0] - a[0], ey = b[1] - a[1], t = std::clamp(((x - a[0]) * ex + (y - a[1]) * ey) / std::max(ex * ex + ey * ey, 1.0e-12F), 0.0F, 1.0F), dx = a[0] + t * ex - x, dy = a[1] + t * ey - y; best = std::min(best, dx * dx + dy * dy); } return std::sqrt(best);
}
} // namespace

Cell3 cells3(Float3 p, std::uint32_t salt, float loose) noexcept {
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); Cell3 s; float a = 81.0F, b = 81.0F; std::uint32_t code = 0U;
    for (int k = cz - 1; k <= cz + 1; ++k) for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const std::uint32_t h = mix_bits(static_cast<std::uint32_t>(i) * 73856093U ^ static_cast<std::uint32_t>(j) * 19349663U ^ static_cast<std::uint32_t>(k) * 83492791U ^ salt * 2654435761U);
        const auto part = [&](std::uint32_t shift) { return (static_cast<float>(h >> shift & 1023U) / 1023.0F - 0.5F) * loose + 0.5F; };
        const Float3 off{p.x - static_cast<float>(i) - part(0U), p.y - static_cast<float>(j) - part(10U), p.z - static_cast<float>(k) - part(20U)}; const float d = dot3(off, off);
        if (d < a) { b = a; a = d; code = h; s.off = off; } else b = std::min(b, d);
    }
    s.first = std::sqrt(a); s.second = std::sqrt(b); s.code = chance(code * 7U + 1U); s.other = chance(code * 13U + 5U); return s;
}

Dot spiral(Float3 d, int count) {
    const float n = static_cast<float>(count), step = std::sqrt(2.0F * kTurn / n); const int mid = static_cast<int>(n * (1.0F - d.y) * 0.5F), reach = static_cast<int>(2.3F * std::sqrt(n)) + 3; float a = 9.0F, b = 9.0F; Dot out; Float3 near{};
    for (int i = std::max(0, mid - reach); i <= std::min(count - 1, mid + reach); ++i) { const float y = 1.0F - (2.0F * static_cast<float>(i) + 1.0F) / n, r = std::sqrt(std::max(0.0F, 1.0F - y * y)), t = std::remainder(static_cast<float>(i) * 2.3999632F, kTurn); const Float3 q{r * std::cos(t), y, r * std::sin(t)}, e = d - q; const float m = dot3(e, e); if (m < a) { b = a; a = m; out.id = i; near = q; } else b = std::min(b, m); }
    out.first = std::sqrt(a) / step; out.second = std::sqrt(b) / step; const Float3 e = d - near, up = unit3(Float3{0, 1, 0} - near * near.y), side = cross3(near, up); out.to = {dot3(e, side) / step, dot3(e, up) / step, 0}; return out;
}

// ---- Skin -----------------------------------------------------------------------------------------------------------
Look coat_look(const Spot& s, const Coat& c) {
    const One& o = *s.one; const Dials& d = *s.dial; const std::uint32_t salt = s.salt; const Float3 q = s.p * (1.0F / s.R); constexpr float kMm = 0.001F; Look out; out.rough = c.rough;
    const float big = clouds3(q * 1.15F, salt + 1U), mid = clouds3(q * 3.1F, salt + 5U), fine = noise3(s.p * (1.0F / (0.7F * kMm)), salt + 9U), tiny = noise3(s.p * (1.0F / (0.22F * kMm)), salt + 10U);
    // It ripens from one side, and never everywhere at once
    const float ripe = o.ripe + 0.34F * (big - 0.5F) + 0.13F * s.sun - 0.14F * soft(0.20F, 0.03F, s.v); out.color = mix(hex(c.green), d.ownSkin ? d.skin : hex(c.ripe), soft(0.12F, 0.80F, ripe)) * o.tone;
    out.color = out.color * (1.0F + c.mottle * (0.17F * (mid - 0.5F) + 0.10F * (fine - 0.5F) + 0.05F * (tiny - 0.5F))); { const float warm = c.mottle * 0.13F * (clouds3(q * 2.2F + Float3{7, 3, 1}, salt + 13U) - 0.5F); out.color = {out.color.x * (1.0F + warm), out.color.y, out.color.z * (1.0F - 1.5F * warm)}; }
    // The blush: patches of sun, and stripes that run from the stem and break off
    if (c.cover > 0.0F) {
        const float ca = std::cos(s.a), sa = std::sin(s.a), wob = 0.5F * (mid - 0.5F); const auto run = [&](float n, float along, std::uint32_t k) { return noise3({n * ca + wob, along * s.v, n * sa + wob}, salt + k); };
        const float wide = run(3.1F, 1.0F, 21U), lines = 0.24F * run(7.5F, 1.8F, 23U) + 0.42F * run(19.0F, 3.0F, 25U) + 0.34F * run(44.0F, 5.0F, 27U), stripe = c.streak * d.streaks, cover = c.cover * d.blush * o.blush * std::lerp(0.72F, 1.12F, std::clamp(o.ripe, 0.0F, 1.0F));
        const float field = 0.50F + 0.27F * c.sunny * s.sun + 0.42F * (big - 0.5F) + 0.24F * (wide - 0.5F) + 1.05F * stripe * (lines - 0.5F) + 0.05F * (fine - 0.5F) - c.pale * soft(0.70F, 0.97F, s.v) - 0.16F * soft(0.14F, 0.02F, s.v);
        const float in = soft(0.88F - cover, 1.32F - cover, field), deep = std::clamp(0.45F + 1.5F * (stripe * (lines - 0.5F)) + 0.55F * (in - 0.6F) + 0.5F * (big - 0.5F) + 0.25F * s.sun, 0.0F, 1.0F);
        const Float3 dark = d.ownBlush ? d.blushColor : hex(c.dark), light = d.ownBlush ? mix(d.blushColor, out.color, 0.35F) : hex(c.light); out.color = mix(out.color, mix(light, dark, deep) * (o.tone * (0.94F + 0.12F * fine)), 0.97F * in);
    }
    if (c.seam > 0.0F) { const float off = std::remainder(s.a - o.lopAt, kTurn) + 0.05F * (mid - 0.5F); out.color = out.color * (1.0F - 0.20F * std::min(1.0F, 14.0F * c.seam) * gauss(off / 0.07F) * soft(0.99F, 0.9F, s.v)); }
    // Pores that breathe: pale specks, few and large by the stem, many and small at the other end
    if (c.dots > 0.0F && d.speckles > 0.0F) for (int layer = 0; layer < 2; ++layer) {
        const float every = c.dots * kMm * (layer == 0 ? 1.0F : 0.55F), where = layer == 0 ? 1.0F : soft(0.40F, 0.85F, s.v); if (where <= 0.0F) continue; const Cell3 k = cells3(s.p * (1.0F / every), salt + 31U + static_cast<std::uint32_t>(layer), 0.95F); if (k.code > c.dotShare * std::min(1.3F, d.speckles) * where) continue;
        const float size = c.dotSize * kMm * (0.45F + 0.95F * k.other) * (layer == 0 ? 1.0F : 0.7F) * std::sqrt(d.speckles) / every, on = soft(size, 0.45F * size, k.first + 0.10F * (tiny - 0.5F)); if (on <= 0.0F) { out.color = out.color * (1.0F - 0.05F * soft(2.4F * size, size, k.first)); continue; }
        out.color = mix(out.color, hex(c.dot), (0.55F + 0.35F * k.other) * on); out.rough += 0.18F * on; out.height += 0.00003F * on;
    }
    // Oil glands
    if (c.pores > 0.0F) {
        const Cell3 k = cells3(s.p * (1.0F / (c.pores * kMm)), salt + 41U, 0.85F), m = cells3(s.p * (1.9F / (c.pores * kMm)), salt + 43U, 0.9F); const float pit = soft(0.40F, 0.06F, k.first) * (0.35F + 0.9F * k.other), small = 0.45F * soft(0.36F, 0.08F, m.first) * m.other, swell = std::min(1.0F, k.second - k.first);
        out.height += c.poreDeep * kMm * d.bumps * (0.55F * swell - pit - small + 0.25F * (mid - 0.5F)); out.color = out.color * (1.0F - 0.15F * std::min(1.0F, pit + small) + 0.05F * swell); out.rough += 0.10F * (0.5F - swell) + 0.05F * (fine - 0.5F);
    }
    if (c.pebbles > 0.0F) { const Cell3 k = cells3(s.p * (1.0F / (c.pebble * kMm)) + Float3{0.3F, 0.3F, 0.3F} * mid, salt + 47U, 0.9F); const float hump = 1.0F - std::min(1.0F, k.first * k.first * 1.9F); out.height += c.pebbles * kMm * d.bumps * hump; out.color = out.color * (1.0F + std::min(1.0F, 0.8F * c.pebbles) * (0.20F * hump - 0.14F)); }
    // Cork: in the hollow of the stem, or in a net over everything
    if ((c.russet > 0.0F || c.crust > 0.0F) && d.russet > 0.0F) {
        const float rays = noise3({6.0F * std::cos(s.a), 0.7F, 6.0F * std::sin(s.a)}, salt + 51U), hollow = c.russet * soft(0.17F, 0.05F, s.v + 0.13F * (rays - 0.5F) + 0.06F * (fine - 0.5F) - 0.05F * (d.russet - 1.0F)), net = 0.55F * mid + 0.30F * noise3(s.p * (1.0F / (2.2F * kMm)), salt + 53U) + 0.15F * fine, all = soft(0.98F - c.crust * d.russet, 1.12F - c.crust * d.russet, net + 0.35F * (big - 0.5F) + 0.15F);
        const float on = std::clamp(std::max(hollow, all), 0.0F, 1.0F); out.color = mix(out.color, hex(0x9C7440) * (0.72F + 0.42F * fine + 0.25F * (mid - 0.5F)), 0.88F * on); out.rough = std::lerp(out.rough, 0.80F, on); out.height += 0.00008F * on * (0.4F + fine);
    }
    // What a season outdoors leaves behind: scabs, rubbed places, a bruise
    if (const float marks = o.marks * d.marks; marks > 0.0F) {
        const Cell3 k = cells3(q * 1.7F + Float3{0.2F, 0.2F, 0.2F} * mid, salt + 61U, 0.9F); if (k.code < 0.20F * marks) { const float size = 0.05F + 0.10F * k.other, on = soft(size, 0.4F * size, k.first + 0.07F * (noise3(q * 14.0F, salt + 63U) - 0.5F)); out.color = mix(out.color, hex(0x7A5C38) * (0.7F + 0.6F * fine), 0.8F * on); out.rough = std::lerp(out.rough, 0.8F, on); out.height -= 0.00012F * on; }
        const Cell3 m = cells3(q * 5.5F, salt + 65U, 0.95F); if (m.code < 0.09F * marks) { const float on = soft(0.10F + 0.07F * m.other, 0.03F, m.first + 0.05F * (fine - 0.5F)); out.color = mix(out.color, hex(0x4E3824), 0.75F * on); out.rough = std::lerp(out.rough, 0.75F, on); }
        const Float3 along = unit3({chance(salt + 71U) - 0.5F, 0.3F * (chance(salt + 72U) - 0.5F), chance(salt + 73U) - 0.5F}); const float rub = marks * soft(0.60F, 0.78F, clouds3(q * 1.4F, salt + 67U)) * soft(0.55F, 0.75F, noise3(cross3(q, along) * 26.0F, salt + 69U)); out.color = mix(out.color, hex(0xA8895A), 0.30F * std::min(1.0F, rub));
    }
    if (c.bloom > 0.0F && d.bloom > 0.0F) { const float wax = std::min(1.0F, c.bloom * d.bloom) * (0.40F + 0.60F * soft(0.15F, 0.85F, clouds3(s.p * (1.0F / (6.0F * kMm)), salt + 81U))) * (1.0F - 0.6F * soft(0.50F, 0.95F, clouds3(q * 2.4F, salt + 83U))); const float l = dot3(out.color, {0.3F, 0.6F, 0.1F}); out.color = mix(out.color, Float3{0.30F, 0.34F, 0.42F} + Float3{0.5F, 0.5F, 0.5F} * l, 0.42F * wax); out.rough = std::lerp(out.rough, 0.62F, wax); }
    return out;
}

// ---- One body --------------------------------------------------------------------------------------------------------
Ware::Ware(const Kind& kind, const Dials& d, std::uint32_t seed, bool faces) : kind_(&kind), dial_(d), seed_(seed), faces_(faces) {
    Rolls r{seed * 6151U + 29U}; const float v = d.vary * kind.form.vary;
    for (int i = 0; i < bodies(); ++i) { One o; o.salt = seed * 977U + static_cast<std::uint32_t>(i) * 1013U + 7U; o.size = std::exp(0.075F * v * bell_of(r)); o.longer = std::exp(0.055F * v * bell_of(r)); o.lop = 0.045F * v * bell_of(r); o.lopAt = r(0.0F, kTurn); o.sun = r(0.0F, kTurn); o.ripe = d.ripe + 0.11F * v * bell_of(r); o.blush = std::max(0.2F, 1.0F + 0.16F * v * bell_of(r)); o.bend = 1.0F + 0.35F * v * bell_of(r); const float m = r(); o.marks = 1.7F * m * m; o.lean = bell_of(r) * v; o.tone = 1.0F + 0.05F * v * bell_of(r); ones_.push_back(o); }
    if (!faces) return;
    const int steps = kind.swell != nullptr ? 144 : 48; for (int w = 0; w < 2; ++w) { const int i = 4 + w; auto& a = edge_[static_cast<std::size_t>(w)]; auto& b = edge_[static_cast<std::size_t>(2 + w)];
        for (int j = 0; j <= steps; ++j) { const float t = static_cast<float>(j) / static_cast<float>(steps); const Float3 p = place(i, 0.0F, t); a.push_back({rim(i, 0.0F, t), p.y}); } for (int j = steps; j >= 0; --j) { const float t = static_cast<float>(j) / static_cast<float>(steps); const Float3 p = place(i, kPi, t); a.push_back({-rim(i, kPi, t), p.y}); }
        for (int j = 0; j < 2 * steps; ++j) { const float t = kTurn * static_cast<float>(j) / static_cast<float>(2 * steps), x = rim(i, t, 0.5F); b.push_back({x * std::cos(t), x * std::sin(t)}); } }
}

float Ware::outline(int i, float a, float v) const {
    const Form& f = kind_->form; const One& o = one(i); const float s = std::max(0.0F, std::sin(kPi * std::clamp(v, 0.0F, 1.0F))); float r = f.radius * o.size * std::pow(s, f.round) * smooth_through(f.wide, v) * (1.0F + 1.35F * o.lop * std::cos(a - o.lopAt) + 0.022F * o.lean * std::cos(2.0F * (a - o.sun)));
    if (f.ribs > 0) { const float turn = a + 0.10F * dial_.vary * std::sin(a + o.lopAt) + 0.05F * dial_.vary * std::sin(3.0F * a + o.sun), n = 0.5F * static_cast<float>(f.ribs); r *= 1.0F - f.rib * dial_.ribs * std::pow(std::max(0.0F, 1.0F - std::abs(std::sin(n * turn))), f.ribSharp) * soft(0.0F, 0.45F, s); }
    if (kind_->coat.seam > 0.0F) { const float off = std::remainder(a - o.lopAt, kTurn); r *= 1.0F - kind_->coat.seam * gauss(off / 0.22F) * (0.4F + 0.6F * soft(0.75F, 0.15F, v)); }
    const Float3 d{std::cos(a) * s, std::cos(kPi * v), std::sin(a) * s}; return r * (1.0F + f.lumps * dial_.vary * 2.8F * (0.65F * noise3(d * 1.4F, o.salt + 91U) + 0.35F * noise3(d * 3.3F, o.salt + 93U) - 0.5F));
}

float Ware::rim(int i, float a, float v) const { float r = outline(i, a, v); if (kind_->swell != nullptr) r += kind_->swell(spot(i, a, v)) * std::sqrt(std::max(0.0F, std::sin(kPi * std::clamp(v, 0.0F, 1.0F)))); return r; }

// s is clamped where it is raised to a fractional power: at v=1 sin(pi) is a hair below 0, and that power would be NaN
Spot Ware::spot(int i, float a, float v) const {
    const Form& f = kind_->form; const One& o = one(i); const float t = kPi * std::clamp(v, 0.0F, 1.0F), s = std::sin(t); Spot q; q.d = {std::cos(a) * s, std::cos(t), std::sin(a) * s}; const float r = outline(i, a, v), length = f.length * o.size * o.longer * dial_.longer;
    q.p = {r * std::cos(a), 0.5F * length * std::cos(t), r * std::sin(a)}; q.v = v; q.a = a; q.sun = std::cos(a - o.sun) * std::pow(std::max(0.0F, s), 0.6F) + 0.25F * std::cos(t); q.R = f.radius * o.size; q.one = &o; q.dial = &dial_; q.salt = o.salt; return q;
}

Float3 Ware::place(int i, float a, float v, bool swell) const {
    const Form& f = kind_->form; const One& o = one(i); v = std::clamp(v, 0.0F, 1.0F); const float t = kPi * v, s = std::sin(t), R = f.radius * o.size, length = f.length * o.size * o.longer * dial_.longer; float r = outline(i, a, v), y = 0.5F * length * (1.0F - std::cos(t));
    if (v < 0.5F) y += f.pit * R * gauss(s / f.pitWide); else { y -= f.end * R * gauss(s / f.endWide); if (f.crown > 0.0F) y += f.crown * R * (0.6F + 0.4F * std::cos(5.0F * a + o.sun) + 0.25F * std::cos(2.0F * a + o.lopAt)) * gauss((s - 0.42F) / 0.20F); }
    y += 0.5F * o.lop * R * std::cos(a - o.lopAt + 1.0F) * s;
    if (swell && kind_->swell != nullptr) { const float out = kind_->swell(spot(i, a, v)); r += out * std::sqrt(std::max(0.0F, s)); y -= out * std::cos(t); }
    const float bend = f.bend * o.bend * dial_.bend; if (std::abs(bend) < 1.0e-3F) return {r * std::cos(a), y, r * std::sin(a)};
    const float k = bend / length, at = k * (y - 0.5F * length), from = -0.5F * bend, x = r * std::cos(a); // the middle line is part of a circle
    return {(1.0F - std::cos(at)) / k - (1.0F - std::cos(from)) / k + x * std::cos(at), (std::sin(at) - std::sin(from)) / k - x * std::sin(at), r * std::sin(a)};
}

// Pigments throw back less, and less purely, than a screen can show: a ripe tomato a third of the red and one in thirty of the green
Float3 natural(Float3 c) {
    const float most = std::max({c.x, c.y, c.z, 1.0e-4F}), least = std::min({c.x, c.y, c.z}), pure = 1.0F - least / most;
    const float cap = std::lerp(0.74F, c.x >= c.y && c.x >= c.z ? 0.30F + 0.20F * soft(0.06F, 0.35F, c.y / most) + 0.14F * c.y / most : c.y >= c.z ? 0.24F + 0.24F * c.x / most : 0.20F, pure), knee = 0.65F * cap;
    const float to = most <= knee ? most : knee + (cap - knee) * (1.0F - std::exp((knee - most) / (cap - knee))); const float s = to / most; const float veil = 0.012F + 0.016F * pure; Float3 o{0.984F * s * c.x + veil, 0.984F * s * c.y + veil, 0.984F * s * c.z + 0.8F * veil}; if (c.y > c.x && c.y > c.z) { o.x = std::max(o.x, std::lerp(0.44F, 0.70F, soft(0.10F, 0.34F, o.y)) * o.y); if (c.z < c.x) o.z = std::min(o.z, 0.62F * o.y); } return o; // leaf green always holds some red
}

Look Ware::look(int i, float a, float v) const {
    const Spot s = spot(i, a, v); Look l = coat_look(s, kind_->coat); if (kind_->skin != nullptr) kind_->skin(s, l); l.rough = std::lerp(0.9F, l.rough, std::min(1.0F, dial_.shine)) / std::max(1.0F, dial_.shine);
    { // no skin is evenly smooth: it is handled, dusty and a little uneven, and that breaks up its shine
        const Float3 q = s.p * (1.0F / s.R); const float rub = clouds3(q * 2.1F, s.salt + 101U), fine = noise3(s.p * 1300.0F, s.salt + 103U); l.rough = std::clamp(l.rough + 0.20F * (rub - 0.45F) + 0.07F * (fine - 0.5F), 0.16F, 1.0F);
        l.height += (0.00022F * noise3(q * 5.0F, s.salt + 105U) + 0.00007F * noise3(q * 13.0F, s.salt + 107U)) * std::min(1.5F, s.R / 0.036F); }
    if (dial_.soil > 0.0F) { const float on = soft(0.80F - 0.5F * dial_.soil, 0.98F - 0.5F * dial_.soil, clouds3(s.p * (1.0F / (0.45F * s.R)), s.salt + 95U) + 0.25F * noise3(s.p * 900.0F, s.salt + 97U)); l.color = mix(l.color, hex(0x5A4430) * (0.7F + 0.6F * noise3(s.p * 1700.0F, s.salt + 98U)), 0.85F * on); l.rough = std::lerp(l.rough, 0.95F, on); l.height += 0.0002F * on; }
    return l;
}

Look Ware::face(bool across, int which, float x, float y) const { // x, y: -1..1 over the face
    const int i = 4 + which; const Form& f = kind_->form; const One& o = one(i); const float R = f.radius * o.size, length = f.length * o.size * o.longer * dial_.longer, reach = 1.10F * std::max(1.35F * R, across ? 0.0F : 0.5F * length); Cut c; c.across = across; c.R = R; c.salt = o.salt + 211U; c.ripe = o.ripe; c.dial = &dial_; const float mx = x * reach, my = across ? y * reach : y * reach + 0.5F * length;
    c.rim = distance_to(edge_[static_cast<std::size_t>((across ? 2 : 0) + which)], mx, my); c.x = mx / R; c.y = across ? my / R : my / length; c.a = across ? std::atan2(my, mx) : 0.0F; c.r = across ? std::sqrt(mx * mx + my * my) / R : std::abs(mx) / R;
    Look l; l.rim = c.rim; l.color = dial_.ownFlesh ? dial_.flesh : hex(0xF0E4BC); l.rough = 0.32F; if (kind_->inside != nullptr) kind_->inside(c, l); l.rough = 0.12F + 0.80F * l.rough; l.height += 0.00008F * noise3({c.x * c.R * 420.0F, (c.across ? c.y * c.R : c.y * length) * 420.0F, 0.5F}, c.salt + 91U) + 0.000035F * noise3({c.x * c.R * 1100.0F, (c.across ? c.y * c.R : c.y * length) * 1100.0F, 0.5F}, c.salt + 93U); // wet and uneven: the knife leaves no mirror
    const float skin = soft(0.0009F, 0.0002F, c.rim); if (skin > 0.0F) l.color = mix(l.color, look(i, across ? c.a : (x > 0.0F ? 0.0F : kPi), across ? 0.5F : std::clamp(c.y, 0.02F, 0.98F)).color, 0.9F * skin);
    // Light that crosses the flesh meets its colour many times: it comes out purer, and dark things in it stay dark
    const float most = std::max({l.color.x, l.color.y, l.color.z, 1.0e-3F}); if (l.pass.x < 0.0F) { const float lift = std::pow(most, 0.55F) / most; l.pass = {std::pow(l.color.x / most, 1.35F) * lift * most, std::pow(l.color.y / most, 1.35F) * lift * most, std::pow(l.color.z / most, 1.35F) * lift * most}; } if (l.clear < 0.0F) l.clear = std::min(0.80F, 0.12F + 0.85F * kind_->soak) * std::sqrt(most);
    const float at = across ? c.a : (x > 0.0F ? 0.0F : kPi); if (skin > 0.0F || l.glands > 0.0F) { const Float3 peel = look(i, at, across ? 0.5F : std::clamp(c.y, 0.02F, 0.98F)).color; const float p = std::max({peel.x, peel.y, peel.z, 1.0e-3F}); const Float3 lit{std::pow(peel.x / p, 1.5F), std::pow(peel.y / p, 1.5F), std::pow(peel.z / p, 1.5F)};
        if (l.glands > 0.0F) { const float round = (across ? at : c.y * length / R) * R; const Cell3 bead = cells3({round / 0.0017F, c.rim / 0.0015F + 0.15F, 0.5F}, c.salt + 71U, 0.55F); const float size2 = 0.26F + 0.20F * bead.other, on = l.glands * (0.20F * soft(0.0032F, 0.0008F, c.rim) + 0.60F * soft(size2 + 0.10F, size2 - 0.14F, bead.first) * soft(0.0030F, 0.0021F, c.rim)); l.pass = mix(l.pass, lit, std::min(1.0F, 1.6F * on)); l.clear = std::max(l.clear, on); }
        l.pass = mix(l.pass, lit, 0.9F * skin); }
    return l;
}

Float3 Ware::finish(int i, Float3 c) const { c = natural(c); const auto rank = [&](std::uint32_t n, std::uint32_t salt) { return (static_cast<float>(n % 8U) + chance(one(i).salt + salt)) / 4.0F - 1.0F; }; const std::uint32_t n = static_cast<std::uint32_t>(i); /* every fruit of a map has a step of its own */ const float tone = std::exp(0.20F * dial_.vary * rank(3U * n + seed_, 131U) - 0.05F), warm = 0.16F * dial_.vary * rank(n + seed_ / 8U, 137U); return {std::min(0.80F, c.x * tone * (1.0F + 0.4F * warm)), std::min(0.78F, c.y * tone * (1.0F - 0.6F * warm)), std::min(0.76F, c.z * tone * (1.0F - warm))}; }

PlantMaterial Ware::material(std::uint32_t texels, Slice slice, std::uint32_t used) const {
    const bool lets = slice != Slice::Whole; std::vector<std::array<std::uint8_t, 4>> passed(lets ? static_cast<std::size_t>(texels) * texels : 0U);
    const Form& f = kind_->form; const float wide = 2.0F * kTurn * f.radius, tall = 4.0F * std::max(kPi * f.radius, 1.05F * f.length * dial_.longer); 
    PlantMaterial m = paint_material(texels, 0.006F, [&](float u, float v) {
        const float x = u * 2.0F, y = v * 4.0F; const int col = std::min(1, static_cast<int>(x)), row = std::min(3, static_cast<int>(y)), i = row * 2 + col; const float s = (x - static_cast<float>(col) - kMargin) / (1.0F - 2.0F * kMargin), t = (y - static_cast<float>(row) - kMargin) / (1.0F - 2.0F * kMargin); Look l;
        if ((used >> i & 1U) == 0U || (i == 7 && (used >> (s < 0.5F ? 8 : 9) & 1U) == 0U) || (slice == Slice::Slice && i < 6 && (used >> (10 + i) & 1U) == 0U && std::abs(t - 0.5F) > 0.15F)) { SurfaceTexel none; none.color = {0.3F, 0.3F, 0.3F}; none.roughness = 0.5F; none.metal = 0.0F; return none; } // nobody sees it
        if (i < bodies()) l = look(i, -kTurn * s, std::clamp(t, 0.0F, 1.0F)); else if (faces_) { const int which = s < 0.5F ? 0 : 1; l = face(i == 7, which, (s * 2.0F - static_cast<float>(which)) * 2.0F - 1.0F, t * 2.0F - 1.0F);
            if (lets) { // how far it is to the other side
                const float px = (s * 2.0F - static_cast<float>(which)) * 2.0F - 1.0F, py = t * 2.0F - 1.0F, R = f.radius * one(i).size, L2 = 0.5F * f.length * one(i).size * one(i).longer * dial_.longer, reach = 1.10F * std::max(1.35F * R, i == 7 ? 0.0F : L2), X = std::abs(px) * reach / R, Y = py * reach / (i == 7 ? R : L2);
                float deep = slice == Slice::Slice ? dial_.thick : slice == Slice::Wedge ? 1.27F * X * R : (i == 7 ? L2 : R) * std::sqrt(std::max(0.0F, 1.0F - X * X - Y * Y)); if (kind_->swell != nullptr && slice != Slice::Slice && slice != Slice::Wedge) deep = std::max(deep, std::sqrt(l.rim * std::max(l.rim, 2.0F * R - l.rim))); /* what stands out has a body behind it too */ const float n = deep / 0.006F, way = 0.35F + 0.65F * n; const Float3 c{std::pow(std::clamp(l.pass.x, 0.001F, 1.0F), way), std::pow(std::clamp(l.pass.y, 0.001F, 1.0F), way), std::pow(std::clamp(l.pass.z, 0.001F, 1.0F), way)};
                auto& to = passed[static_cast<std::size_t>(v * static_cast<float>(texels)) * texels + static_cast<std::size_t>(u * static_cast<float>(texels))]; const auto put8 = [](float q) { return static_cast<std::uint8_t>(byte_of(std::clamp(q, 0.0F, 1.0F))); }; to = {put8(linear_to_srgb(c.x)), put8(linear_to_srgb(c.y)), put8(linear_to_srgb(c.z)), put8(std::pow(std::clamp(l.clear, 0.001F, 1.0F), n))}; } }
        if (!(i < bodies() ? dial_.ownSkin || dial_.ownBlush : dial_.ownFlesh)) { l.color = finish(i, l.color); } SurfaceTexel q; q.color = {std::clamp(l.color.x, 0.0F, 1.0F), std::clamp(l.color.y, 0.0F, 1.0F), std::clamp(l.color.z, 0.0F, 1.0F)}; q.height = l.height; q.roughness = std::clamp(l.rough, 0.06F, 1.0F); q.metal = 0.0F; return q; }, wide, tall);
    m.leaf = false; m.ages = false; m.metal = false; m.relief = 0.0F; m.soak = std::min(1.0F, kind_->soak); m.skin = true; m.wax = kind_->wax * std::min(1.0F, dial_.shine);
    if (lets) { m.scatter.width = m.scatter.height = texels; m.scatter.format = PlantMapFormat::Rgba8Srgb; m.scatter.texels.resize(passed.size() * 4U); std::memcpy(m.scatter.texels.data(), passed.data(), m.scatter.texels.size()); add_mips(m.scatter, true); m.depth = slice == Slice::Slice ? dial_.thick : f.radius; }
    return m;
}

void Ware::put(Builder& b, std::uint32_t part, const Frame& f, int i, float size, int around, int along, std::uint32_t phase, Slice slice, Float3 tint) const {
    i = i % bodies(); if (slice != Slice::Whole) i = 4 + i % 2; const float turn = slice == Slice::Half ? kPi : slice == Slice::Wedge ? 0.36F * kPi : kTurn, end = slice == Slice::Across ? 0.5F : 1.0F; const std::uint32_t paint = pack_color(tint, 0.0F);
    const auto uv_at = [](int tile, float s, float t) { return std::array<float, 2>{(static_cast<float>(tile % 2) + kMargin + s * (1.0F - 2.0F * kMargin)) * 0.5F, (static_cast<float>(tile / 2) + kMargin + t * (1.0F - 2.0F * kMargin)) * 0.25F}; };
    const auto world = [&](Float3 p) { return f.at + (f.x * p.x + f.y * p.y + f.z * p.z) * size; };
    const int nu = std::max(3, static_cast<int>(static_cast<float>(around) * turn / kTurn)), nv = std::max(2, static_cast<int>(static_cast<float>(along) * end));
    if (slice == Slice::Slice) { // two faces and the peel between them
        const Form& g = kind_->form; const One& o = one(i); const float R = g.radius * o.size, length = g.length * o.size * o.longer * dial_.longer, reach = 1.10F * 1.35F * R, half = 0.5F * dial_.thick / size, which = static_cast<float>(i - 4), step = half / (0.5F * kPi * length);
        const auto edge = [&](float a, float up) { const float r = rim(i, a, 0.5F + 0.92F * up * step); return Float3{r * std::cos(a), 0.5F * length + up * half, r * std::sin(a)}; };
        b.sheet(part, nu, 4, phase, [&](float u, float v) { return world(edge(-kTurn * u, 2.0F * v - 1.0F)); }, [&](float, float) { return paint; }, [&](float u, float v) { return uv_at(i, u, 0.5F + (2.0F * v - 1.0F) * step); }, false, 0.5F / static_cast<float>(std::max(nu, 24)));
        for (const float up : {1.0F, -1.0F}) b.sheet(part, nu, 8, phase, [&](float u, float v) { const Float3 p = edge(-kTurn * u * up, up), mid{0, p.y, 0}; return world(mid + (p - mid) * (1.0F - v)); }, [&](float, float) { return paint; }, [&](float u, float v) { const float a = -kTurn * u * up, r = rim(i, a, 0.5F) * (1.0F - v); return uv_at(7, 0.5F * (which + 0.5F * (r * std::cos(a) / reach + 1.0F)), 0.5F * (r * std::sin(a) / reach + 1.0F)); });
        return;
    }
    b.sheet(part, nu, nv, phase, [&](float u, float v) { return world(place(i, -turn * u, end * v)); }, [&](float, float) { return paint; }, [&](float u, float v) { return uv_at(i, u * turn / kTurn, end * v); }, false, 0.5F / static_cast<float>(std::max(nu, 24)));
    if (slice == Slice::Whole) return;
    const Form& g = kind_->form; const One& o = one(i); const float R = g.radius * o.size, length = g.length * o.size * o.longer * dial_.longer, which = static_cast<float>(i - 4), steps = static_cast<float>(nv); (void)steps;
    if (slice == Slice::Across) {
        const float reach = 1.10F * 1.35F * R; const Float3 mid = place(i, 0.0F, 0.5F) * 0.5F + place(i, kPi, 0.5F) * 0.5F;
        b.sheet(part, nu, 8, phase, [&](float u, float v) { const Float3 end2 = place(i, -kTurn * u, 0.5F); return world(mid + (end2 - mid) * (1.0F - v)); }, [&](float, float) { return paint; }, [&](float u, float v) { const float a = -kTurn * u, r = rim(i, a, 0.5F) * (1.0F - v); return uv_at(7, 0.5F * (which + 0.5F * (r * std::cos(a) / reach + 1.0F)), 0.5F * (r * std::sin(a) / reach + 1.0F)); });
        return;
    }
    const float reach = 1.10F * std::max(1.35F * R, 0.5F * length);
    for (int side = 0; side < 2; ++side) { const float a = side == 0 ? 0.0F : -turn, sign = side == 0 ? 1.0F : -1.0F, own = side == 0 ? 0.0F : kPi; // of a wedge, the second face shows the other half of the picture
        // A hollow at an end is air: the face runs from its wall outwards, not from the middle
        const auto high = [&](float v) { return place(i, a, v).y; }; float v0 = 0.0F, v1 = 1.0F; const auto turning = [&](float from, float to, float way) { float best = from; for (int j = 0; j <= 60; ++j) { const float v = std::lerp(from, to, static_cast<float>(j) / 60.0F); if (way * high(v) < way * high(best)) best = v; } return best; };
        if (g.pit > 0.0F) v0 = turning(0.0F, 0.45F, 1.0F); if (g.end > 0.0F) v1 = turning(1.0F, 0.55F, -1.0F); const float top = high(0.0F), foot = high(1.0F);
        const auto wall = [&](float v, float& at) { const float y = high(v); float from = 0.0F, to = v0; if (v0 > 0.0F && y < top) {} else if (v1 < 1.0F && y > foot) { from = 1.0F; to = v1; } else return false; const float way = from == 0.0F ? 1.0F : -1.0F; for (int j = 0; j < 18; ++j) { const float m = 0.5F * (from + to); if (way * high(m) > way * y) from = m; else to = m; } at = 0.5F * (from + to); return true; };
        const auto down = [&](float v) { return std::lerp(v0, v1, v); };
        b.sheet(part, 10, along, phase, [&](float u, float q) { const float v = down(q), w = side == 0 ? u : 1.0F - u; const Float3 side2 = place(i, a, v); float hole = 0.0F; if (wall(v, hole)) return world(mix(place(i, a, hole), side2, w)); return world(mix(place(i, a, v) * 0.5F + place(i, a + kPi, v) * 0.5F, side2, w)); }, [&](float, float) { return paint; },
            [&](float u, float q) { const float v = down(q), w = side == 0 ? u : 1.0F - u, y = place(i, own, v).y; float hole = 0.0F; const float inner = wall(v, hole) ? outline(i, own, hole) : 0.0F, x = sign * std::lerp(inner, rim(i, own, v), w); return uv_at(6, 0.5F * (which + 0.5F * (x / reach + 1.0F)), 0.5F * ((y - 0.5F * length) / reach + 1.0F)); }); }
}

// ---- What belongs to them ---------------------------------------------------------------------------------------------
void woody_stem(Kit& k, const Frame& f, float length, float radius, Float3 low, Float3 high, float lean, float knob) {
    if (k.dial.stem <= 0.0F || k.tier > 2) return; const float a = k.r(0.0F, kTurn), l = length * k.dial.stem * k.r(0.75F, 1.2F); const Float3 out = f.x * std::cos(a) + f.z * std::sin(a); const Line s = k.rod(f.at, f.y * -1.0F, out, l, lean * k.r(0.4F, 1.4F), 1.0F, 0.02F);
    k.stem(s, radius, 0.86F * radius, low, high, kPlainSkin, 9); if (knob > 1.0F && k.tier < 2) k.bead(looking(s.at(1.0F) - s.way(1.0F) * (0.5F * radius), s.way(1.0F)), 1.5F * radius, knob * radius, high, high * 0.7F, 0.2F, kPlainSkin, 0.0F, 0.12F);
}
void small_leaf(Kit& k, const Frame& f, float length, float width, Float3 color, float teeth, float from) {
    if (k.dial.leaves <= 0.0F || k.tier > 2) return; const float a = k.r(0.0F, kTurn); const Float3 out = f.x * std::cos(a) + f.z * std::sin(a), up = f.y * -1.0F; k.new_leaf(); const Line st = k.rod(f.at + up * from, unit3(up + out * 0.7F), out, 0.16F * length, 0.4F); k.stem(st, 0.0009F, 0.0008F, color, color, kPlainSkin, 5);
    Blade q; q.length = length * k.r(0.85F, 1.15F); q.width = width * k.r(0.9F, 1.1F); q.color = color; q.foot = 0.25F; q.widest = 0.42F; q.round = 0.12F; q.teeth = teeth; q.toothCount = 26; q.fold = 0.35F; q.bend = 0.8F; q.wave = 0.10F; k.leaf(facing(st.at(1.0F), out + up * 0.35F, up), q);
}
void star_calyx(Kit& k, const Frame& f, int count, float length, float width, Float3 color, float rise, float bend, float radius) {
    if (k.dial.stem <= 0.0F) return; Petal p; p.length = length; p.width = width; p.foot = 0.85F; p.widest = 0.15F; p.round = 0.05F; p.rise = rise; p.bend = bend; p.bendAt = 1.2F; p.cup = 0.4F; p.ruffle = 0.10F; p.waves = 2; p.radius = radius; p.sway = 0.2F; p.detail = 0.7F; p.tint = Tint::plain(0, 0, 0, 0.25F); p.tint.low = color * 0.9F; p.tint.mid = color; p.tint.high = color * 1.15F;
    Frame g = f; g.y = f.y * -1.0F; g.x = f.x * -1.0F; k.whorl(g, count, p, k.r(0.0F, kTurn), 0.15F);
}

// ---- By name ------------------------------------------------------------------------------------------------------------
namespace {
struct Home { const char* prefix; const char* noun; const std::vector<Kind>* kinds; };
const std::vector<Home>& homes() { static const std::vector<Home> all{{"fruit:", "fruit", &fruits()}, {"vegetable:", "vegetable", &vegetables()}, {"nut:", "nut", &nuts()}}; return all; }
} // namespace
std::vector<std::string> names() { std::vector<std::string> all; for (const Home& h : homes()) for (const Kind& k : *h.kinds) all.push_back(std::string(h.prefix) + k.name); return all; }
bool is_produce(std::string_view species) { for (const Home& h : homes()) if (species.starts_with(h.prefix)) return true; return false; }
const Kind* find(std::string_view name, char family) { for (const Home& h : homes()) for (const Kind& k : *h.kinds) if (name == k.name && (family == 0 || family == h.prefix[0])) return &k; return nullptr; }
bool take_dials(std::map<std::string, std::string>& settings, Dials& d, std::string* error) {
    struct Dial { const char* key; float* value; float low, high; };
    for (const Dial& q : {Dial{"ripe", &d.ripe, 0, 1.3F}, {"blush", &d.blush, 0, 3}, {"streaks", &d.streaks, 0, 4}, {"speckles", &d.speckles, 0, 4}, {"russet", &d.russet, 0, 3}, {"bumps", &d.bumps, 0, 4}, {"bloom_wax", &d.bloom, 0, 3}, {"shine", &d.shine, 0, 3}, {"marks", &d.marks, 0, 6}, {"fruit_vary", &d.vary, 0, 4}, {"ribs", &d.ribs, 0, 3}, {"longer", &d.longer, 0.4F, 2.5F}, {"fruit_bend", &d.bend, -3, 3}, {"soil", &d.soil, 0, 2}, {"down", &d.down, 0, 4}}) if (!take_number(settings, q.key, *q.value, q.low, q.high, error)) return false;
    d.ownSkin = settings.contains("skin_color"); d.ownBlush = settings.contains("blush_color"); d.ownFlesh = settings.contains("flesh_color"); return take_color(settings, "skin_color", d.skin, error) && take_color(settings, "blush_color", d.blushColor, error) && take_color(settings, "flesh_color", d.flesh, error);
}

bool grow(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, const Bends& bends, std::string* error, Single* single) {
    const std::string name = spec.species.substr(spec.species.find(':') + 1U); const Kind* kind = nullptr; std::string known, noun; for (const Home& h : homes()) if (spec.species.starts_with(h.prefix)) { noun = h.noun; for (const Kind& q : *h.kinds) { if (name == q.name) kind = &q; known += (known.empty() ? "" : ", ") + std::string(q.name); } }
    if (kind == nullptr) { set_error(error, "no " + noun + " is called '" + name + "'; there are " + known); return false; }
    const bool film = spec.quality == PlantQuality::Film; Dials d; FlowerDials fd; fd.bends = bends; float count = static_cast<float>(kind->count), heap = 1.0F, size = 1.0F, map = film ? 4096.0F : 2048.0F, cutShare = 0.34F, spread = 1.0F, stand = 1.0F, upright = 0.0F; Ware::Slice slice = Ware::Slice::Whole;
    if (!take_dials(settings, d, error)) return false; struct Dial { const char* key; float* value; float low, high; };
    for (const Dial& q : {Dial{"count", &count, 1, 200}, {"heap", &heap, 0, 1}, {"fruit_size", &size, 0.1F, 10}, {"spread", &spread, 0.8F, 6}, {"cut_share", &cutShare, 0, 1}, {"stem", &d.stem, 0, 4}, {"leaves", &d.leaves, 0, 4}, {"map", &map, 64, 8192}, {"thick", &d.thick, 0.0005F, 0.05F}, {"stand", &stand, 0, 1}, {"upright", &upright, 0, 1}}) if (!take_number(settings, q.key, *q.value, q.low, q.high, error)) return false;
    if (const auto it = settings.find("cut"); it != settings.end()) { if (it->second == "half") slice = Ware::Slice::Half; else if (it->second == "across") slice = Ware::Slice::Across; else if (it->second == "wedge") slice = Ware::Slice::Wedge; else if (it->second == "slice") slice = Ware::Slice::Slice; else if (it->second != "whole") { set_error(error, "cut must be whole, half, across, wedge or slice"); return false; } if (slice != Ware::Slice::Whole && kind->make != nullptr) { set_error(error, spec.species + " cannot be cut open"); return false; } settings.erase(it); }
    if (single != nullptr) { count = 1.0F; heap = 0.0F; cutShare = 1.0F; }
    if (slice == Ware::Slice::Slice) d.thick = std::min(d.thick, 0.8F * kind->form.length * d.longer * size); // no slice is thicker than the fruit
    const std::uint32_t texels = std::bit_floor(static_cast<std::uint32_t>(map)); std::uint32_t seed = spec.seed * 2654435761U; for (const char c : name) seed = (seed ^ static_cast<unsigned char>(c)) * 16777619U; seed %= 1000003U; // no two kinds have the same shapes or lie alike
    const Ware ware(*kind, d, seed, slice != Ware::Slice::Whole); out.materials = flower_skins(256U, spec.seed * 31U + 7U, 1.0F); const auto look = std::make_shared<LeafLook>(); if (!look->read(settings, fd, 0.2F, error)) return false; look->seed = spec.seed * 53U + 11U; look->texels = 512U;
    { Bark coat; std::map<std::string, std::string> dials{{"bark_spacing", "0.35"}}; if (!coat.grow("cherry", dials, 0.30F, 0.50F, film, false, 256U, spec.seed, error)) return false; out.materials.push_back(coat.material()); } out.materials.push_back(out.materials[kPlainSkin]); const std::size_t mapped = out.materials.size(); out.materials.emplace_back();

    // Where they lie: each rolls up against those that are there; the last ones on top of them
    struct Lying { Float3 at; Float3 way, side; int body; Ware::Slice slice; }; std::vector<Lying> all; Rolls r{seed * 4703U + 3U}; const int n = static_cast<int>(count + 0.5F), open = slice == Ware::Slice::Whole ? 0 : std::max(1, static_cast<int>(static_cast<float>(n) * cutShare + 0.5F)), ground = heap > 0.5F && n > 5 && kind->pose != 's' ? static_cast<int>(static_cast<float>(n) * 0.68F + 0.5F) : n;
    const float R = kind->form.radius * size * kind->reach, L = ware.length() * size, step = 2.02F * R * spread; const bool lies = kind->pose == 'l';
    const auto gap = [&](const Float3& a, const Float3& b) { const float x = (a.x - b.x), z = lies ? (a.z - b.z) * std::min(1.0F, 2.0F * R / L) : a.z - b.z; return std::sqrt(x * x + z * z); };
    for (int i = 0; i < n; ++i) {
        Lying q; q.body = i; q.slice = i < ground && i >= ground - open ? slice : Ware::Slice::Whole; if (q.slice != Ware::Slice::Whole) q.body = 4 + i % 2; Float3 best{}; float score = 1.0e9F;
        if (i >= ground) { for (int t = 0; t < 400; ++t) { const auto a = static_cast<std::size_t>(r(0.0F, static_cast<float>(ground) - 0.01F)), b = static_cast<std::size_t>(r(0.0F, static_cast<float>(ground) - 0.01F)), c = static_cast<std::size_t>(r(0.0F, static_cast<float>(ground) - 0.01F)); if (a == b || b == c || a == c) continue; const Float3 m = (all[a].at + all[b].at + all[c].at) * (1.0F / 3.0F); const float far = std::max({gap(all[a].at, m), gap(all[b].at, m), gap(all[c].at, m)}); if (far > 1.5F * R * spread) continue; bool free = true; for (std::size_t j = static_cast<std::size_t>(ground); j < all.size(); ++j) if (gap(all[j].at, m) < step) free = false; const float s = length3(m) + 0.4F * far; if (free && s < score) { score = s; best = m; best.y = std::sqrt(std::max(0.2F, 4.0F - far * far / (R * R))) * R; } } if (score > 1.0e8F) continue; }
        else if (i > 0) for (int t = 0; t < 260; ++t) { const auto& to = all[static_cast<std::size_t>(r(0.0F, static_cast<float>(i) - 0.01F))].at; const float a = r(0.0F, kTurn), out2 = step * r(1.0F, 1.10F); const Float3 m{to.x + std::cos(a) * out2, 0, to.z + std::sin(a) * out2 * (lies ? std::max(1.0F, L / (2.0F * R)) : 1.0F)}; bool free = true; for (const Lying& o : all) if (gap(o.at, m) < 0.985F * step) { free = false; break; } const float s = m.x * m.x + (lies ? 0.80F : 1.0F) * m.z * m.z + r(0.0F, 0.5F) * R * R; if (free && s < score) { score = s; best = m; } }
        q.at = best; const float a = r(0.0F, kTurn), tip = 1.35F * std::pow(r(), 1.6F); q.way = lies ? unit3(Float3{0.45F * std::min(1.0F, 2.4F * R / L) * bell_of(r), 0.0F, r() < 0.5F || kind->bunch ? 1.0F : -1.0F}) : kind->pose == 's' ? unit3(Float3{0.05F * bell_of(r), -1.0F, 0.05F * bell_of(r)}) : unit3(Float3{std::cos(a) * std::sin(tip), -std::cos(tip), std::sin(a) * std::sin(tip)});
        q.side = unit3({std::cos(a + 1.3F), lies && kind->make == nullptr ? r(-1.5F, 1.5F) : r(-0.4F, 0.4F), std::sin(a + 1.3F)}); if (lies && kind->make != nullptr) q.side = unit3({r() < 0.5F ? 1.0F : -1.0F, r(-0.12F, 0.12F), 0.0F});
        if (q.slice == Ware::Slice::Half || q.slice == Ware::Slice::Wedge) { q.way = lies ? unit3({0.35F * bell_of(r), 0, 1.0F}) : unit3({0.35F * bell_of(r), -0.25F, -1.0F}); q.side = unit3({1, 0.0F, 0}); q.at = q.at + Float3{0, 0, 0.0F}; } else if (q.slice == Ware::Slice::Across) { q.way = unit3({0.30F * bell_of(r), 0.80F, 0.62F}); q.side = {1, 0, 0}; } else if (q.slice == Ware::Slice::Slice) { const float t = 0.5F * kPi * stand; q.way = unit3({0.10F * bell_of(r) * stand, std::cos(t) + 0.05F * stand, std::sin(t)}); q.side = {std::cos(a), std::sin(a), 0}; }
        if (upright > 0.5F && kind->make == nullptr && (q.slice == Ware::Slice::Whole || q.slice == Ware::Slice::Half)) { q.way = unit3({0.05F * bell_of(r), 1.0F, 0.05F * bell_of(r)}); if (q.slice == Ware::Slice::Whole) q.side = {std::cos(a), 0.0F, std::sin(a)}; } // on the stem end
        all.push_back(q);
    }
    if (open > 0) std::stable_sort(all.begin(), all.end(), [](const Lying& a, const Lying& b) { return a.at.z < b.at.z; }); // the cut ones lie in front
    if (open > 0) { std::vector<Lying> front, back; for (const Lying& q : all) (q.slice == Ware::Slice::Whole ? back : front).push_back(q); std::vector<Float3> spots; for (const Lying& q : all) if (q.at.y <= 0.0F) spots.push_back(q.at); for (std::size_t j = 0; j < front.size() && j < spots.size(); ++j) front[j].at = spots[spots.size() - 1U - j]; std::size_t next = 0; for (Lying& q : back) if (q.at.y <= 0.0F && next + front.size() < spots.size()) q.at = spots[next++]; all = back; all.insert(all.end(), front.begin(), front.end()); }
    std::uint32_t used = ~0U; // painting is most of the work: only what is there to be seen
    if (kind->make == nullptr && !all.empty()) { used = 0U; for (const Lying& q : all) { const auto cut = static_cast<std::uint32_t>(q.body % 2); if (q.slice == Ware::Slice::Whole) used |= 1025U << static_cast<std::uint32_t>(q.body % ware.bodies()); else if (q.slice == Ware::Slice::Half || q.slice == Ware::Slice::Wedge) used |= 1U << (4U + cut) | 1U << 6U; else used |= 1U << (4U + cut) | 1U << 7U | 1U << (8U + cut); } }
    out.materials[mapped] = ware.material(texels, slice, used);

    for (int l = 0; l < 4; ++l) {
        Builder b{kBushSkins}; Kit k{b, spec.seed, fd, l, film}; k.look = look; k.freshen = true; k.ware = &ware; k.dial = d; k.unit = size; const float fewer = std::clamp(std::sqrt(9.0F / static_cast<float>(n)), 0.35F, 1.0F); const int around = std::max(8, static_cast<int>((film ? 200.0F : 128.0F) * (n == 1 ? 1.5F : 1.0F) * kind->fine * fewer * (l == 0 ? 1.0F : l == 1 ? 0.5F : l == 2 ? 0.22F : 0.10F))), along = std::max(6, around * 5 / 9);
        for (const Lying& q : all) {
            Rolls own{seed * 389U + static_cast<std::uint32_t>(q.body) * 101U + 5U}; Frame f; f.y = q.way; f.x = unit3(q.side - q.way * dot3(q.side, q.way)); f.z = cross3(f.x, f.y);
            if (q.slice == Ware::Slice::Half || q.slice == Ware::Slice::Wedge) { // the cut faces are the plane of x and y: turn it up, and towards the front
                const float up = q.slice == Ware::Slice::Half ? 0.95F : 0.75F; const Float3 n2 = upright > 0.5F && q.slice == Ware::Slice::Half ? unit3({0.15F * bell_of(own), 0.10F, 1.0F}) : unit3({0.15F * bell_of(own), up, lies ? 0.45F : 0.50F}); f.y = unit3(q.way - n2 * dot3(q.way, n2)); f.z = n2; f.x = cross3(f.y, f.z); if (q.slice == Ware::Slice::Wedge) { const float t = 0.18F * kPi; const Float3 x = f.x * std::cos(t) + f.z * std::sin(t); f.z = f.z * std::cos(t) - f.x * std::sin(t); f.x = x; } }
            if (single != nullptr) { // y runs from the stem to the other end
                const float t = kPi * single->tip, a = kTurn * single->turn, s = std::sin(a), c = std::cos(a);
                if (q.slice == Ware::Slice::Across || q.slice == Ware::Slice::Slice) { f.y = {0, 0, 1}; f.x = {c, s, 0}; f.z = cross3(f.x, f.y); } else if (q.slice != Ware::Slice::Whole) { f.y = {-s, -c, 0}; f.z = {0, 0, 1}; f.x = cross3(f.y, f.z); }
                else { f.y = Float3{s * std::sin(t), c * std::sin(t), std::cos(t)} * -1.0F; f.x = unit3(cross3(f.y, std::abs(f.y.x) < 0.8F ? Float3{1, 0, 0} : Float3{0, 1, 0})); f.z = cross3(f.x, f.y); } }
            const float w = size; float low = 1.0e9F; const bool made = kind->make != nullptr; if (!made) for (int j = 0; j <= 14; ++j) for (int i = 0; i < 24; ++i) { const float a = kTurn * static_cast<float>(i) / 24.0F, v = static_cast<float>(j) / 14.0F; if (q.slice == Ware::Slice::Half && a > 0.0F && a < kPi) continue; if (q.slice == Ware::Slice::Wedge && a < kTurn - 0.36F * kPi && a > 0.0F) continue; if (q.slice == Ware::Slice::Across && v > 0.5F) continue; Float3 p = ware.place(q.slice == Ware::Slice::Whole ? q.body : 4 + q.body % 2, a, q.slice == Ware::Slice::Slice ? 0.5F : v); if (q.slice == Ware::Slice::Slice) p.y = 0.5F * ware.length() + (static_cast<float>(j % 2) - 0.5F) * d.thick / w; low = std::min(low, (f.x * p.x + f.y * p.y + f.z * p.z).y * w); }
            const Float3 mid = f.y * (0.5F * L); f.at = q.at - mid; f.at.y = q.at.y - (made ? 0.0F : low) - 0.012F * R; if (made) f.at.y = q.at.y + (lies ? R : -std::min(0.0F, f.y.y * L));
            k.r = own; k.limber = made && lies ? 0.0F : 1.0F; k.new_leaf(); const Rolls after = own; if (made) kind->make(k, f, q.body, w); else { k.slice = q.slice; ware.put(b, kWare, f, q.body, w, around, along, k.phase, q.slice); k.r = after;
                if (l == 0 && kind->down > 0.0F && d.down > 0.0F && (q.slice != Ware::Slice::Slice || kind->curl > 0.0F)) { const bool ring = q.slice == Ware::Slice::Slice; const float band = std::min(1.0F, d.thick / (w * std::max(0.001F, ware.length()))); Rolls h{own.code ^ 0x5A5AU}; const int hairs = static_cast<int>(kind->down * d.down * (film ? 2.2F : 1.0F) * fewer * (ring ? std::min(1.0F, 1.1F * band) : 1.0F)); const std::uint32_t c = pack_color(kind->hair, 0.4F); for (int i = 0; i < hairs; ++i) { const float a = h(0.0F, kTurn), v = std::acos(ring ? band * (2.0F * h() - 1.0F) : 1.0F - 2.0F * h()) / kPi; const float part2 = q.slice == Ware::Slice::Half ? kPi : q.slice == Ware::Slice::Wedge ? 0.36F * kPi : kTurn; if (a > part2 || (q.slice == Ware::Slice::Across && v > 0.5F)) continue; const int body = q.slice == Ware::Slice::Whole ? q.body : 4 + q.body % 2; const Float3 p = ware.place(body, -a, v), e = ware.place(body, -a - 0.02F, v), g = ware.place(body, -a, std::min(1.0F, v + 0.01F)); Float3 n3 = unit3(cross3(e - p, g - p)); const Float3 out3{p.x, p.y - 0.5F * ware.length(), p.z}; if (dot3(n3, out3) < 0.0F) n3 = n3 * -1.0F; const Float3 lean{h(-0.6F, 0.6F), h(-0.6F, 0.6F), h(-0.6F, 0.6F)}; const auto turn = [&](Float3 t) { return f.x * t.x + f.y * t.y + f.z * t.z; }; if (kind->curl > 0.0F) { const Float3 over = unit3(lean - n3 * dot3(lean, n3)), way = unit3(n3 * h(0.35F, 1.1F) + over); const float thin = h(0.5F, 1.0F); b.curl(kPlainSkin, f.at + turn(p - n3 * 0.00005F) * w, turn(way), turn(unit3(cross3(unit3(cross3(way, h() < 0.7F ? n3 * -1.0F : over)), way))), kind->hairLong * w * h(0.35F, 1.35F), 0.00011F * w, pack_color(kind->hair * (0.55F + 0.75F * thin * thin), 0.4F), k.phase, kind->curl * h(0.2F, 1.9F), film ? 4 : 2); continue; }
                    b.hair(kPlainSkin, f.at + turn(p) * w, unit3(turn(n3) + lean), kind->hairLong * w * h(0.6F, 1.3F), std::min(0.00005F, 0.045F * kind->hairLong) * w, c, k.phase, h(0.0F, kTurn)); } }
                if (kind->trim != nullptr && (kind->trimsCut || (q.slice != Ware::Slice::Across && q.slice != Ware::Slice::Slice))) { const auto spot = [&](float v) { const Float3 a = ware.place(q.body, 0.0F, v), c = ware.place(q.body, kPi, v); return (a + c) * 0.5F; }; Frame g = f; const Float3 p = spot(0.0F), way = unit3(spot(kind->form.pit > 0.0F ? 0.5F : 0.06F) - p); g.at = f.at + (f.x * p.x + f.y * p.y + f.z * p.z) * w; g.y = unit3(f.x * way.x + f.y * way.y + f.z * way.z); g.x = unit3(f.x - g.y * dot3(f.x, g.y)); g.z = cross3(g.x, g.y); k.whole = f; kind->trim(k, g, q.body, w); } }
        }
        out.levels.push_back(b.take());
    }
    if (single != nullptr && !out.levels.empty()) { // its middle to the origin; a cut one with the face there
        const PlantLevel& near = out.levels.front(); Float3 lo{1e9F, 1e9F, 1e9F}, hi{-1e9F, -1e9F, -1e9F}; const bool made = kind->make != nullptr, open_ = slice != Ware::Slice::Whole;
        for (const PlantDraw& d2 : near.draws) if (made || d2.material == kWare) for (std::uint32_t i = 0; i < d2.indexCount; ++i) { const PlantVertex& v = near.vertices[near.indices[d2.firstIndex + i]]; lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)}; hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)}; }
        const Float3 mid{0.5F * (lo.x + hi.x), 0.5F * (lo.y + hi.y), open_ ? hi.z : 0.5F * (lo.z + hi.z)}; single->half = {0.5F * (hi.x - lo.x), 0.5F * (hi.y - lo.y), open_ ? hi.z - lo.z : 0.5F * (hi.z - lo.z)};
        for (PlantLevel& l : out.levels) for (PlantVertex& v : l.vertices) { v.x -= mid.x; v.y -= mid.y; v.z -= mid.z; }
    }
    look->dress(out.materials, out.autumn, 0.45F); out.autumn.season = 0.0F; out.autumn.still = true; return true;
}
} // namespace dve::vegetation::produce
