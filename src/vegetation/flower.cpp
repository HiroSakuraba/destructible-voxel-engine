// The parts of flowers. A petal is a curved sheet: a line that rises and bends away from the flower's axis, with an
// outline, sides that curl, ruffles, a notched or toothed end, and colours that run, streak, rim and spot.
#include "flower.hpp"

namespace dve::vegetation {
namespace {
constexpr float kPi = std::numbers::pi_v<float>;

// Half the width of a petal or a leaf along its length, 1 where it is widest
float outline(float v, float foot, float widest, float round) {
    if (v < widest) { const float t = v / std::max(widest, 1.0e-3F); return std::lerp(foot, 1.0F, std::sin(0.5F * kPi * t)); }
    const float t = std::clamp((v - widest) / std::max(1.0F - widest, 1.0e-3F), 0.0F, 1.0F);
    return std::pow(std::max(0.0F, 1.0F - std::pow(t, std::lerp(1.35F, 2.6F, round))), std::lerp(1.0F, 0.5F, round));
}
// Across a sheet that curls by `a` radians to each side: how far out, how far up
std::array<float, 2> curled(float s, float a) {
    if (std::abs(a) < 1.0e-3F) return {s, 0.5F * a * s * s};
    return {std::sin(a * s) / a, (1.0F - std::cos(a * s)) / a};
}
Float3 colour(const Tint& t, float u, float v, float seed) {
    const float s = std::abs(2.0F * u - 1.0F);
    Float3 c = v < 0.5F ? mix(t.low, t.mid, soft(0.0F, 0.5F, v)) : mix(t.mid, t.high, soft(0.5F, 1.0F, v));
    if (t.ribs > 0.0F) c = mix(c, t.rib, t.ribs * soft(t.ribWidth, 0.3F * t.ribWidth, s) * soft(1.0F, 0.75F, v));
    if (t.lines > 0.0F) {
        // Veins fork on their way out
        const float x = (2.0F * u - 1.0F) * t.lineCount * (0.75F + 0.35F * v) + 0.22F * std::sin(7.0F * v + seed), away = std::abs(x - std::round(x)), wide = 0.30F * (1.0F - 0.45F * v);
        c = mix(c, t.line, t.lines * soft(wide, 0.35F * wide, away) * soft(t.lineTo, 0.72F * t.lineTo, v) * soft(1.0F, 0.85F, s));
    }
    if (t.checks > 0.0F) { const float a = std::sin(u * 26.0F + 0.8F * std::sin(9.0F * v + seed)), q = std::sin(v * 40.0F + 0.8F * std::sin(8.0F * u + seed)); c = mix(c, t.line, t.checks * soft(-0.15F, 0.15F, a * q)); }
    if (t.edges > 0.0F) c = mix(c, t.edge, t.edges * std::max(soft(0.62F, 0.95F, s), soft(0.86F, 0.99F, v)));
    if (t.spots > 0.0F) { const Cells q = tile_cells(u / t.spotSize, v / t.spotSize * 1.6F, 64, 64, static_cast<std::uint32_t>(seed * 97.0F) + 5U, 0.7F); if (q.code < t.spots) c = mix(c, t.spot, soft(0.36F, 0.24F, q.first) * soft(t.spotTo, 0.8F * t.spotTo, v)); }
    return c;
}
} // namespace

Frame looking(Float3 at, Float3 axis, Float3 up) {
    Frame f; f.at = at; f.y = unit3(axis); Float3 x = up - f.y * dot3(up, f.y);
    if (length3(x) < 0.05F) { const Float3 other = std::abs(f.y.x) < 0.8F ? Float3{1, 0, 0} : Float3{0, 0, 1}; x = other - f.y * dot3(other, f.y); }
    f.x = unit3(x); f.z = cross3(f.x, f.y); return f;
}

int FlowerKit::cut(int fine, int least) const {
    constexpr std::array<float, 4> kGame{0.62F, 0.36F, 0.22F, 0.12F}, kFilm{1.25F, 0.62F, 0.34F, 0.18F};
    return std::max(least, static_cast<int>(static_cast<float>(fine) * (film ? kFilm : kGame)[static_cast<std::size_t>(tier)] + 0.5F));
}

Float3 FlowerKit::petal_color(Float3 usual, int which) const {
    Float3 c = d.own[static_cast<std::size_t>(which)] ? d.color[static_cast<std::size_t>(which)] : usual;
    if (which < 2) { c = mix(c, Float3{0.86F, 0.85F, 0.80F}, d.pale); c = c * (1.0F - 0.75F * d.dark); }
    return c;
}

Line FlowerKit::rod(Float3 from, Float3 up, Float3 out, float length, float bend, float late, float sway) {
    Line l; const int steps = 28; up = unit3(up); out = unit3(out - up * dot3(out, up)); const Float3 side = cross3(up, out); const float w = r(0.0F, kTurn); Float3 q = from;
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps), a = bend * std::pow(t, late); l.points.push_back(q);
        q = q + unit3(up * std::cos(a) + out * std::sin(a) + side * (sway * std::sin(w + 5.0F * t)) + out * (sway * std::cos(w + 4.0F * t))) * (length / static_cast<float>(steps));
    }
    bend_line(l.points, d.bends, limber, static_cast<std::uint32_t>(w * 1.0e6F)); return l;
}

void FlowerKit::stem(const Line& line, float r0, float r1, Float3 low, Float3 high, std::uint32_t skin, int sides) {
    b.tube(skin, [&](float t) { return line.at(t); }, r0 * wide(), r1 * wide(), cut(sides + 4, 3), cut(22, 3), phase, [&](float u, float v) { return paint(mix(low, high, v) * (0.92F + 0.16F * std::sin(kTurn * u * 3.0F + 1.0F)), 0.25F); });
    if (look && skin == kPlainSkin) { const float length = length3(line.at(1.0F) - line.at(0.0F)); if (length > 0.03F && look->down > 0.0F) fur(line, 0.9F * r0, static_cast<int>(std::min(6000.0F, 9000.0F * length * look->share) * look->down / std::max(d.hairs, 0.01F)), 0.0018F * look->hairLength, mix(high * 1.4F, Float3{0.82F, 0.84F, 0.78F}, 0.6F), 0.9F * r1); }
}

void FlowerKit::petal(const Frame& f, float angle, const Petal& p) {
    const float turn = p.twist * d.vary, seed = r() * 40.0F, ruffle = p.ruffle * d.ruffle, wave = r(0.0F, kTurn), length = p.length, half = 0.5F * p.width, limp = d.wilt; constexpr int kSteps = 26;
    const Float3 R = f.x * std::cos(angle) + f.z * std::sin(angle), T = f.z * std::cos(angle) - f.x * std::sin(angle);
    std::array<Float3, kSteps + 1> way{}; std::array<float, kSteps + 1> tilt{}; Float3 q = f.at + R * p.radius + f.y * p.lift;
    for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps, a = p.rise + (p.bend + 0.9F * limp) * std::pow(t, p.bendAt); way[static_cast<std::size_t>(i)] = q; tilt[static_cast<std::size_t>(i)] = a; q = q + (f.y * std::cos(a) + R * std::sin(a)) * (length / kSteps); }
    const auto along = [&](float v, Float3& at, float& a) { const float x = std::clamp(v, 0.0F, 1.0F) * kSteps; const auto i = std::min(static_cast<std::size_t>(x), static_cast<std::size_t>(kSteps - 1)); const float s = x - static_cast<float>(i); at = mix(way[i], way[i + 1U], s); a = std::lerp(tilt[i], tilt[i + 1U], s); };
    const int nu = cut(static_cast<int>(14.0F * p.detail * (p.tint.lines > 0.0F || p.tint.spots > 0.0F || p.tint.checks > 0.0F ? 1.9F : 1.0F)), tier < 2 ? 2 : 1), nv = cut(static_cast<int>(22.0F * p.detail * (p.tint.spots > 0.0F || p.tint.checks > 0.0F ? 1.7F : 1.0F)), tier < 3 ? 3 : 2);
    b.sheet(p.gloss ? kGlossSkin : kPetalSkin, nu, nv, phase, [&](float u, float v) {
        const float s = 2.0F * u - 1.0F; float end = 1.0F - p.notch * std::exp(-s * s * 14.0F); if (p.teeth > 0.0F) end -= p.teeth * (0.5F - 0.5F * std::cos(kPi * s * p.toothCount + (static_cast<int>(p.toothCount) % 2 == 0 ? kPi : 0.0F)));
        const float reach = v * std::lerp(1.0F, end, v * v); Float3 at; float a; along(reach, at, a);
        const float shape = outline(p.teeth > 0.0F ? std::min(v, 0.93F) : v, p.foot, p.widest, p.round), claw = p.claw > 0.0F ? std::lerp(p.foot, 1.0F, soft(0.55F * p.claw, p.claw * 1.25F, v)) : 1.0F, w = half * shape * claw;
        Float3 n = f.y * std::sin(a) - R * std::cos(a), x = T; if (turn != 0.0F) { const float k = turn * v * v; const Float3 y = x * std::cos(k) + n * std::sin(k); n = n * std::cos(k) - x * std::sin(k); x = y; }
        const auto c = curled(s, std::lerp(p.cup, p.cupTip, v)); const float edge = std::abs(s) * std::abs(s) * std::max(v, 0.15F);
        return at + x * (w * c[0] + p.sway * length * v * v) + n * (w * c[1] + ruffle * half * edge * std::sin(p.waves * kTurn * 0.5F * v + wave + (s > 0.0F ? 1.3F : 0.0F)) + ruffle * half * 0.5F * soft(0.8F, 1.0F, v) * std::sin(p.waves * 2.0F * s + wave));
    }, [&](float u, float v) { Float3 c = colour(p.tint, u, v, seed); if (limp > 0.0F) c = mix(c, Float3{0.30F, 0.17F, 0.07F}, limp * soft(0.9F - limp, 1.2F - limp, std::max(v, std::abs(2.0F * u - 1.0F)))); return paint(c, p.tint.light); },
    [](float u, float v) { return std::array<float, 2>{0.02F + 0.96F * u, 0.01F + 0.98F * v}; });
}

void FlowerKit::whorl(const Frame& f, int count, const Petal& p, float start, float loose) {
    for (int i = 0; i < count; ++i) {
        Petal q = p; const float l = loose * d.vary; q.length *= r(1.0F - l, 1.0F + l); q.width *= r(1.0F - l, 1.0F + l); q.rise += r(-1.6F, 1.6F) * l; q.bend += r(-2.5F, 2.5F) * l; q.twist += r(-3.0F, 3.0F) * l; q.sway += r(-0.8F, 0.8F) * l;
        const float shade = r(1.0F - 0.8F * l, 1.0F + 0.8F * l); for (Float3* c : {&q.tint.low, &q.tint.mid, &q.tint.high}) *c = *c * shade;
        petal(f, start + kTurn * static_cast<float>(i) / static_cast<float>(count) + r(-1.0F, 1.0F) * l, q);
    }
}

void FlowerKit::bell(const Frame& f, const Bell& p) {
    const float wave = r(0.0F, kTurn), seed = r() * 40.0F; const int nu = cut(static_cast<int>(static_cast<float>(std::max(20, p.lobes * (p.lobe > 0.2F ? 12 : 7))) * p.detail), 4), nv = cut(static_cast<int>(18.0F * p.detail * (p.lined && p.inner.spots > 0.0F ? 1.6F : 1.0F)), 3);
    const auto radius = [&](float v) { const float x = std::clamp(v, 0.0F, 1.0F) * 5.0F; const auto i = std::min(static_cast<std::size_t>(x), std::size_t{4}); const float t = x - static_cast<float>(i); const auto at = [&](std::size_t k) { return p.r[std::min(k, std::size_t{5})]; };
        const float a = i == 0U ? at(0) : at(i - 1U), c = at(i + 1U), e = at(i + 2U), m = at(i); return m + 0.5F * t * (c - a + t * (2.0F * a - 5.0F * m + 4.0F * c - e + t * (3.0F * (m - c) + e - a))); };
    const auto place = [&](float u, float v, float in_) {
        const float a = kTurn * u, lobe = p.lobes > 0 ? 0.5F + 0.5F * std::cos(a * static_cast<float>(p.lobes)) : 1.0F, low = 0.5F - 0.5F * std::cos(a); // low: 1 on the lower side
        const float far = v * (1.0F - p.lobe * (1.0F - lobe) * v * v) * (1.0F + p.slant * low * v * v), rim = soft(0.72F, 1.0F, v);
        const float rr = std::max(radius(v) - in_, 1.0e-5F) * (1.0F + p.curl * rim * rim * lobe) * (1.0F + p.ruffle * d.ruffle * rim * std::sin(static_cast<float>(std::max(p.lobes, 3)) * 3.0F * a + wave)), way = p.length * far - p.curl * p.r[5] * 0.55F * rim * rim * lobe;
        const float turn = p.bend * v; const Float3 x = f.x * std::cos(a) * (1.0F - p.flat) + f.z * std::sin(a);
        return f.at + f.y * (way * std::cos(turn)) - f.x * (way * std::sin(turn)) + x * rr;
    };
    const auto uv = [](float u, float v) { return std::array<float, 2>{2.0F * u, 0.01F + 0.98F * v}; }; const std::uint32_t skin = p.gloss ? kGlossSkin : kPetalSkin;
    b.sheet(skin, nu, nv, phase, [&](float u, float v) { return place(1.0F - u, v, 0.0F); }, [&](float u, float v) { return paint(colour(p.tint, u, v, seed), p.tint.light); }, uv);
    if (p.lined && tier < 3) b.sheet(skin, nu, nv, phase, [&](float u, float v) { return place(u, v, 0.012F * p.r[5] + 0.02F * radius(v)); }, [&](float u, float v) { return paint(colour(p.inner, u, v, seed), p.inner.light); }, uv);
}

void FlowerKit::bead(const Frame& f, float length, float radius, Float3 low, Float3 high, float point, std::uint32_t skin, float light, float ridges) {
    b.sheet(skin, cut(12, 4), cut(12, 3), phase, [&](float u, float v) {
        const float a = -kTurn * u, w = std::pow(std::max(0.0F, std::sin(kPi * std::pow(v, std::lerp(1.0F, 0.72F, point)))), std::lerp(0.55F, 0.85F, point)), rr = radius * wide() * (v >= 1.0F || v <= 0.0F ? 0.0F : w) * (1.0F + ridges * std::cos(6.0F * a));
        return f.at + f.y * (length * v) + (f.x * std::cos(a) + f.z * std::sin(a)) * rr;
    }, [&](float, float v) { return paint(mix(low, high, v), light); });
}

void FlowerKit::star(const Frame& f, float radius, int lobes, float depth, float cup, const Tint& tint, float detail, float round) {
    const float seed = r() * 40.0F, start = r(0.0F, kTurn), n = static_cast<float>(lobes);
    b.sheet(kPetalSkin, std::max(lobes * 2, cut(static_cast<int>(static_cast<float>(lobes) * 9.0F * detail), lobes * 2)), cut(static_cast<int>(6.0F * detail), 1), phase, [&](float u, float v) {
        const float a = -kTurn * u + start, lobe = std::pow(std::abs(std::cos(0.5F * n * kTurn * u)), std::lerp(1.6F, 0.5F, round)), far = radius * v * (1.0F - depth * (1.0F - lobe) * soft(0.05F, 0.5F, v)), up = cup * radius * std::pow(v, 1.0F + 0.8F * std::max(0.0F, -cup)) * (1.0F - 0.35F * v);
        return f.at + (f.x * std::cos(a) + f.z * std::sin(a)) * far + f.y * up;
    }, [&](float u, float v) { const float x = n * u; return paint(colour(tint, x - std::floor(x), v, seed), tint.light); }, [&](float u, float v) { return std::array<float, 2>{n * u, 0.02F + 0.96F * v}; });
}

void FlowerKit::fruit(const Frame& f, float length, float radius, float dimple, float neck, Float3 low, Float3 high, Float3 blush, float blushes, std::uint32_t skin, float light, float detail) {
    const auto salt = static_cast<std::uint32_t>(r(0.0F, 60000.0F)); const float side = r(0.0F, kTurn), lop = r(-0.06F, 0.06F), size = 1.0F / std::max(radius, 1.0e-4F);
    b.sheet(skin, cut(static_cast<int>(26.0F * detail), 5), cut(static_cast<int>(18.0F * detail), 4), phase, [&](float u, float v) {
        const float a = -kTurn * u, t = kPi * v, s = std::sin(t), rr = radius * wide() * std::pow(std::max(s, 0.0F), 0.92F) * (1.0F - neck * soft(0.55F, 0.0F, v)) * (1.0F + lop * std::cos(a - side)), hole = dimple * (std::exp(-6.0F * v * v / 0.03F) + 0.6F * std::exp(-6.0F * (1.0F - v) * (1.0F - v) / 0.03F));
        const float y = 0.5F * length * (1.0F - std::cos(t)) + length * hole * (v < 0.5F ? 1.0F : -1.0F); return f.at + f.y * y + (f.x * std::cos(a) + f.z * std::sin(a)) * rr;
    }, [&](float u, float v) {
        const float a = -kTurn * u; const Float3 q{std::cos(a) * std::sin(kPi * v), std::cos(kPi * v), std::sin(a) * std::sin(kPi * v)}; Float3 c = mix(low, high, v) * (0.92F + 0.16F * noise3(q * 3.0F, salt)); (void)size;
        if (blushes > 0.0F) { const float sun = 0.5F + 0.5F * std::cos(a - side), streak = noise3({9.0F * std::cos(a), 1.2F * v, 9.0F * std::sin(a)}, salt + 3U); c = mix(c, blush, std::min(1.0F, blushes * soft(0.75F - 0.7F * blushes, 1.05F, 0.65F * sun + 0.45F * streak))); }
        return paint(c, light);
    }, [](float u, float v) { return std::array<float, 2>{2.0F * u, v}; });
}

void FlowerKit::lobed(const Frame& f, float size, int lobes, float depth, float teeth, float fold, Float3 color, float detail) {
    if (look) { BladeForm form; form.like = "hand"; form.fingers = lobes; form.color = color; look->take(form); Card c; c.length = 1.15F * size * d.leafSize; c.half = 0.62F * size * d.leafSize; c.fold = fold; c.bend = 0.45F; c.wave = 0.10F; c.color = color; c.detail = 0.9F * detail; (void)depth; (void)teeth; (void)card(f, c); return; }
    size *= d.leafSize; const float tone = r(0.86F, 1.14F), wave = r(0.0F, kTurn), reach = lobes > 3 ? 2.45F : 1.75F, n = static_cast<float>(lobes - 1); const int nu = cut(static_cast<int>(static_cast<float>(lobes) * 13.0F * detail), lobes * 2), nv = cut(static_cast<int>(9.0F * detail), 2); const Float3 c0 = color * tone;
    b.sheet(kNetLeaf, nu, nv, phase, [&](float u, float v) {
        const float a = reach * (2.0F * u - 1.0F), x = u * n, lobe = std::pow(std::abs(std::cos(kPi * x)), 0.8F), whole = 1.0F - 0.42F * std::pow(std::abs(2.0F * u - 1.0F), 1.5F), saw = x * 5.0F, tooth = saw - std::floor(saw), rr = size * v * whole * (1.0F - depth * (1.0F - lobe) * v) * (1.0F - teeth * tooth * v * v);
        const float px = rr * std::sin(a), py = rr * std::cos(a); return f.at + f.x * px + f.y * py + f.z * (fold * 0.55F * std::abs(px) * (0.4F + 0.6F * v) - 0.30F * rr * rr / size * d.droop + 0.05F * size * v * v * std::sin(3.0F * a + wave));
    }, [&](float u, float v) { const float x = u * n, away = std::abs(x - std::round(x)) * v; return paint(mix(c0, c0 * 1.7F + Float3{0.02F, 0.03F, 0.01F}, 0.55F * soft(0.050F, 0.015F, away) * soft(1.0F, 0.7F, v)), 0.45F); },
    [&](float u, float v) { const float a = reach * (2.0F * u - 1.0F); return std::array<float, 2>{0.5F + 0.46F * v * std::sin(a), 0.36F + 0.60F * v * std::cos(a)}; });
}

void FlowerKit::stamens(const Frame& f, int count, float length, float spread, float thread, float anther, Float3 threadColor, Float3 antherColor, float radius, float curl) {
    const int n = tier < 2 ? count : std::max(3, count / 3); Rolls q = aside();
    for (int i = 0; i < n; ++i) {
        const float a = static_cast<float>(i) * 2.39996F + q(-0.2F, 0.2F), k = std::sqrt((static_cast<float>(i) + 0.5F) / static_cast<float>(n)), lean = spread * k, l = length * q(0.82F, 1.12F); const Float3 out = f.x * std::cos(a) + f.z * std::sin(a), from = f.at + out * (radius * k);
        const auto path = [&](float t) { const float g = lean + curl * t * t; return from + (f.y * std::cos(g) + out * std::sin(g)) * (l * t); };
        b.tube(kPlainSkin, path, thread * wide(), 0.7F * thread * wide(), 3, cut(6, 2), phase, [&](float, float) { return paint(threadColor, 0.4F); });
        if (anther > 0.0F) { const Float3 tip = path(1.0F), way = unit3(unit3(tip - path(0.8F)) + unit3({q(-1, 1), q(-1, 1), q(-1, 1)}) * 0.55F); const float tone = q(0.85F, 1.12F); bead(looking(tip - way * (0.5F * anther), way), anther, 0.24F * anther / (1.0F + anther / 0.006F), antherColor * (0.9F * tone), antherColor * tone, 0.2F); }
    }
}

void FlowerKit::cone(const Frame& f, float radius, float height, int count, float spike, float thick, Float3 low, Float3 high, Float3 ground) {
    const auto dome = [&](float a, float k) { const float t = 0.5F * kPi * k; return f.at + (f.x * std::cos(a) + f.z * std::sin(a)) * (radius * std::sin(t)) + f.y * (height * std::cos(t)); };
    b.sheet(kPlainSkin, cut(20, 6), cut(10, 3), phase, [&](float u, float v) { return dome(-kTurn * u, 1.0F - v); }, [&](float, float) { return paint(ground, 0.1F); });
    Rolls q = aside(); if (tier > 2) return; const int n = tier == 2 ? count / 5 : film ? count : count * 2 / 3; const float big = tier == 2 ? 2.2F : film ? 1.0F : 1.2F;
    for (int i = 0; i < n; ++i) {
        const float k = std::sqrt((static_cast<float>(i) + 0.5F) / static_cast<float>(n)), a = static_cast<float>(i) * 2.39996F, t = 0.5F * kPi * k; const Float3 at = dome(a, k), out = f.x * std::cos(a) + f.z * std::sin(a), n_ = unit3(out * (std::sin(t) / radius) + f.y * (std::cos(t) / height));
        const float l = spike * (0.55F + 0.45F * soft(0.05F, 0.45F, k)) * q(0.85F, 1.15F); const Float3 way = unit3(n_ + f.y * 0.25F); const std::uint32_t c0 = paint(low * q(0.85F, 1.1F), 0.2F), c1 = paint(high * q(0.85F, 1.15F), 0.35F);
        b.tube(kPlainSkin, [&](float s) { return at + way * (l * (s - 0.15F)); }, thick * big, thick * big * 0.15F, film && tier == 0 ? 5 : 3, 2, phase, [&](float, float v) { return v < 0.4F ? c0 : c1; });
    }
}

void LeafLook::take(const BladeForm& form) { if (blades) return; blades = std::make_shared<LeafBlades>(); color = form.color; make_leaf_blades(form, dials, seed, texels, *blades); fill_mips(blades->material.baseColor); }
bool LeafLook::read(std::map<std::string, std::string>& settings, const FlowerDials& d, float usual, std::string* error) {
    dials.veins = d.veins; dials.spots = 0.5F; if (!take_number(settings, "vein_net", dials.net, 0.2F, 3, error) || !take_number(settings, "relief", dials.relief, 0, 4, error) || !take_number(settings, "mottle", dials.mottle, 0, 3, error) || !take_number(settings, "spots", dials.spots, 0, 5, error) || !take_number(settings, "hair_length", hairLength, 0.1F, 6, error) || !take_number(settings, "new_growth", young, 0, 4, error)) return false;
    down = usual * d.hairs; dials.down = std::min(1.0F, 0.7F * down); return true;
}
void LeafLook::dress(std::vector<PlantMaterial>& skins, PlantAutumn& autumn, float wax) const {
    if (blades) { skins[kNetLeaf] = blades->material; autumn.tiles = static_cast<float>(kBladeTiles); autumn.sized = true; }
    for (const std::uint32_t m : {static_cast<std::uint32_t>(kNetLeaf), static_cast<std::uint32_t>(kLineLeaf)}) { skins[m].ages = true; skins[m].wax = wax * (1.0F - 0.5F * std::min(1.0F, 0.7F * down)); skins[m].fuzz = std::min(1.0F, 0.03F + 0.22F * down); }
    skins[kPlainSkin].fuzz = std::min(1.0F, 0.04F + 0.35F * down);
}

Frame FlowerKit::card(const Frame& f, const Card& p) {
    const LeafBlades& all = *look->blades; Rolls own = aside(); const int pick = static_cast<int>(own() * 3.999F); const LeafBlades::Tile& t = all.tiles[static_cast<std::size_t>(pick)]; const float wave = own(0.0F, kTurn), tone = own(0.86F, 1.12F), hue = own(-1.0F, 1.0F) * std::min(d.vary, 2.0F), loose = 0.055F * std::min(d.vary, 2.0F), skew = own(-0.12F, 0.12F) * d.vary;
    constexpr int kSteps = 20; std::array<Float3, kSteps + 1> line{}; Float3 q = f.at; const float bend = p.bend * d.droop * own(0.7F, 1.35F) + 0.35F * (d.bends.gravity - 1.0F), bow = own(-0.30F, 0.30F) * d.bends.wander * limber, bow2 = own(-0.35F, 0.35F) * d.bends.wander * limber; // no two leaves lie quite the same way
    for (int i = 0; i <= kSteps; ++i) { line[static_cast<std::size_t>(i)] = q; const float a = bend * std::pow(static_cast<float>(i) / kSteps, 1.4F); const float t = static_cast<float>(i) / kSteps; q = q + unit3(f.y * std::cos(a) - f.z * std::sin(a) + f.x * (bow * t + bow2 * std::sin(6.0F * t)) + f.z * (0.5F * bow2 * std::sin(5.0F * t + 1.0F) - 0.42F * bow2)) * (p.length / kSteps); }
    // Where the leaf reaches on its tile, row by row
    std::array<float, 64> left{}, right{}; int first = 63, last = 0; for (int y = 0; y < 64; ++y) { left[static_cast<std::size_t>(y)] = 1.0F; right[static_cast<std::size_t>(y)] = 0.0F; for (int x = 0; x < 64; ++x) if (t.cover[static_cast<std::size_t>((63 - y) * 64 + x)] != 0U) { left[static_cast<std::size_t>(y)] = std::min(left[static_cast<std::size_t>(y)], static_cast<float>(x) / 64.0F); right[static_cast<std::size_t>(y)] = std::max(right[static_cast<std::size_t>(y)], static_cast<float>(x + 1) / 64.0F); first = std::min(first, y); last = std::max(last, y); } }
    const int nu = 2 * std::max(1, cut(static_cast<int>(6.0F * p.detail + 0.5F), 1)), nv = cut(static_cast<int>(15.0F * p.detail), 2); const float low = static_cast<float>(first) / 64.0F, high = static_cast<float>(last + 1) / 64.0F; std::vector<std::array<float, 2>> rows(static_cast<std::size_t>(nv) + 1U);
    for (int j = 0; j <= nv; ++j) { const float a = std::lerp(low, high, (static_cast<float>(j) - 0.7F) / static_cast<float>(nv)), b1 = std::lerp(low, high, (static_cast<float>(j) + 0.7F) / static_cast<float>(nv)); std::array<float, 2> w{1.0F, 0.0F}; for (int y = std::max(first, static_cast<int>(a * 64.0F)); y <= std::min(last, static_cast<int>(b1 * 64.0F)); ++y) { w[0] = std::min(w[0], left[static_cast<std::size_t>(y)]); w[1] = std::max(w[1], right[static_cast<std::size_t>(y)]); } rows[static_cast<std::size_t>(j)] = w; }
    // From the tile to the bent leaf
    const float widest = std::max(0.5F * (*std::max_element(right.begin(), right.end()) - *std::min_element(left.begin(), left.end())) * t.span, 1.0e-3F), across = p.half / widest;
    const auto place = [&](float tx, float ty) {
        const float X = (tx - t.baseX) * t.span, Y = (ty - t.baseY) * t.span, v = std::clamp(Y, 0.0F, 1.0F), x = v * kSteps, s = X / widest; const auto i = std::min(static_cast<std::size_t>(x), static_cast<std::size_t>(kSteps - 1)); const float a = bend * std::pow(v, 1.4F); const Float3 y = f.y * std::cos(a) - f.z * std::sin(a); Float3 z = f.z * std::cos(a) + f.y * std::sin(a), side = f.x; const Float3 at = mix(line[i], line[i + 1U], x - static_cast<float>(i)) + y * ((Y - v) * p.length);
        if (const float turn = p.twist + skew; turn != 0.0F) { const float k = turn * v * v; const Float3 m = side * std::cos(k) + z * std::sin(k); z = z * std::cos(k) - side * std::sin(k); side = m; }
        const auto c = curled(s, p.fold); const float edge = std::abs(s) * s * s; return at + side * (X * across * (s == 0.0F ? 1.0F : c[0] / s)) + z * (p.half * (c[1] + p.wave * edge * std::sin(kPi * p.waves * v + wave + (s > 0.0F ? 0.9F : 0.0F)) + loose * std::sin(7.0F * v + 2.3F * s + wave) + loose * 0.7F * std::sin(13.0F * v - 3.1F * s + 2.0F * wave)));
    };
    const auto spot = [&](float u, float v) { const float x = std::clamp(v, 0.0F, 1.0F) * static_cast<float>(nv); const auto i = std::min(static_cast<std::size_t>(x), static_cast<std::size_t>(nv - 1)); const float k = x - static_cast<float>(i); return std::array<float, 2>{std::lerp(std::lerp(rows[i][0], rows[i + 1U][0], k), std::lerp(rows[i][1], rows[i + 1U][1], k), u), std::lerp(low, high, v)}; };
    // The map holds the usual colour; a leaf only tells how it differs
    const Float3 ref = look->color; Float3 base{p.color.x * tone * (1.0F + 0.16F * hue), p.color.y * tone * (1.0F + 0.04F * hue), p.color.z * tone * (1.0F - 0.10F * hue)}; if (freshen && own() < 0.18F * look->young) base = mix(base, Float3{base.x * 1.9F + 0.015F, base.y * 1.38F, base.z * 0.9F}, 0.8F); const auto differs = [&](Float3 c) { return Float3{std::min(1.0F, 0.72F * c.x / std::max(ref.x, 0.004F)), std::min(1.0F, 0.72F * c.y / std::max(ref.y, 0.004F)), std::min(1.0F, 0.72F * c.z / std::max(ref.z, 0.004F))}; };
    const float cell = 1.0F / static_cast<float>(kBladeTiles), u0 = static_cast<float>(pick % kBladeTiles), v0 = static_cast<float>(pick / kBladeTiles); const std::size_t from = b.parts[kNetLeaf].vertices.size();
    b.sheet(kNetLeaf, nu, nv, phase, [&](float u, float v) { const auto o = spot(u, v); return place(o[0], v < 0.0F || v > 1.0F ? std::lerp(low, high, v) : o[1]); },
        [&](float u, float v) { const float s = std::abs(2.0F * u - 1.0F); Float3 c = base; if (p.ribs > 0.0F) c = mix(c, p.rib, p.ribs * soft(0.16F, 0.05F, s) * soft(1.0F, 0.8F, v)); if (p.edges > 0.0F) c = mix(c, p.edge, p.edges * soft(0.75F, 0.97F, s)); if (d.wilt > 0.0F) c = mix(c, Float3{0.35F, 0.24F, 0.09F}, 0.9F * d.wilt * soft(0.8F - d.wilt, 1.2F - d.wilt, std::max(v, s))); return paint(differs(c), p.light); },
        [&](float u, float v) { const auto o = spot(u, v); return std::array<float, 2>{(u0 + std::clamp(o[0], 0.0005F, 0.9995F)) * cell, (v0 + 1.0F - std::clamp(o[1], 0.0005F, 0.9995F)) * cell}; });
    const auto code = static_cast<std::uint32_t>(std::clamp(std::lround(255.0F + 22.0F * std::log2(std::max(p.length * t.span, 1.0e-4F))), 1L, 255L)); for (std::size_t i = from; i < b.parts[kNetLeaf].vertices.size(); ++i) b.parts[kNetLeaf].vertices[i].shade |= code << 8U; // so that it can curl in autumn
    // Real hairs: on the edge, on the veins below, thinly above
    if (tier == 0 && look->down > 0.0F) {
        const float many = (film ? 420.0F : 70.0F) * look->down * std::clamp(p.length * p.half / 0.0012F, 0.15F, 4.0F) * look->share, length = 0.0016F * look->hairLength * std::clamp(std::sqrt(p.length / 0.08F), 0.6F, 2.0F); const int n = static_cast<int>(many + own()); const Float3 pale = mix(p.color * 1.5F, Float3{0.80F, 0.82F, 0.74F}, 0.42F);
        for (int i = 0; i < n; ++i) {
            const bool rim = own() < 0.40F; float ty = own(low, high); const auto row = static_cast<std::size_t>(std::clamp(static_cast<int>(ty * 64.0F), first, last)); const float to = own() < 0.5F ? 1.0F : -1.0F; float tx = rim ? (to > 0.0F ? right[row] : left[row]) : own(left[row], right[row]); const float turn = own(0.0F, kTurn), size = own(0.45F, 1.25F); const Float3 lean{own(-1, 1), own(-1, 1), own(-1, 1)}; const bool below = own() < 0.68F;
            const auto texel = [&] { return all.material.plain.at((u0 + std::clamp(tx, 0.001F, 0.999F)) * cell, (v0 + 1.0F - std::clamp(ty, 0.001F, 0.999F)) * cell); };
            if (rim) for (int k = 0; k < 12 && texel().alpha < 0.5F; ++k) tx -= to * 0.006F; if (texel().alpha < 0.5F) continue;
            const Float3 o = place(tx, ty), nn = unit3(cross3(place(tx + 0.004F, ty) - place(tx - 0.004F, ty), place(tx, ty + 0.004F) - place(tx, ty - 0.004F))), out = rim ? unit3(place(tx, ty) - place(tx - to * 0.01F, ty)) : nn * (below ? -1.0F : 1.0F);
            b.hair(kPlainSkin, o, unit3(out + lean * (rim ? 0.45F : 0.65F)), length * size, film ? 0.000100F : 0.00015F, paint(pale, 0.8F), phase, turn);
        }
    }
    Frame tip = f; tip.at = line.back(); tip.y = f.y * std::cos(bend) - f.z * std::sin(bend); tip.z = f.z * std::cos(bend) + f.y * std::sin(bend); return tip;
}

Frame FlowerKit::leaf(const Frame& f, const Blade& p) {
    if (look && p.skin == kNetLeaf && p.lobes <= 0.0F) {
        BladeForm form; form.width = p.width / std::max(p.length, 1.0e-4F); form.foot = p.foot; form.widest = p.widest; form.round = p.round; form.teeth = p.teeth; form.toothCount = p.toothCount; form.heart = p.heart; form.ribs = p.ribPairs; form.ribAngle = p.ribAngle; form.net = p.net; form.relief = p.quilt; form.color = p.color; look->take(form);
        Card c; c.length = p.length * d.leafSize; c.half = 0.5F * p.width * d.leafWidth * d.leafSize; c.fold = p.fold; c.bend = p.bend; c.wave = p.wave; c.waves = p.waves; c.twist = p.twist; c.light = std::min(1.0F, p.light / 0.45F); c.color = p.color; c.rib = p.rib; c.ribs = p.ribs; c.edge = p.edge; c.edges = p.edges; c.detail = p.detail; return card(f, c);
    }
    const float half = 0.5F * p.width * d.leafWidth * d.leafSize, length = p.length * d.leafSize, wave = r(0.0F, kTurn), tone = r(0.88F, 1.12F); const bool cutOut = p.lobes > 0.0F || p.teeth > 0.0F;
    const int nu = cut(static_cast<int>(12.0F * p.detail), p.detail < 0.16F ? 1 : 2), nv = cut(static_cast<int>((cutOut ? 44.0F : 22.0F) * p.detail), p.detail < 0.5F ? 2 : 3); const Float3 base = p.color * tone; constexpr int kSteps = 20; std::array<Float3, kSteps + 1> line{}; Float3 q = f.at; const float bend = p.bend * d.droop;
    for (int i = 0; i <= kSteps; ++i) { line[static_cast<std::size_t>(i)] = q; const float a = bend * std::pow(static_cast<float>(i) / kSteps, 1.4F); q = q + (f.y * std::cos(a) - f.z * std::sin(a)) * (length / kSteps); }
    b.sheet(p.skin, nu, nv, phase, [&](float u, float v) {
        const float s = 2.0F * u - 1.0F, x = v * kSteps; const auto i = std::min(static_cast<std::size_t>(x), static_cast<std::size_t>(kSteps - 1)); const Float3 at = mix(line[i], line[i + 1U], x - static_cast<float>(i)); const float a = bend * std::pow(v, 1.4F); const Float3 y = f.y * std::cos(a) - f.z * std::sin(a); Float3 z = f.z * std::cos(a) + f.y * std::sin(a), side = f.x;
        if (p.twist != 0.0F) { const float k = p.twist * v * v; const Float3 m = side * std::cos(k) + z * std::sin(k); z = z * std::cos(k) - side * std::sin(k); side = m; }
        float w = half * outline(v, p.foot, p.widest, p.round);
        if (p.lobes > 0.0F) w *= 1.0F - p.lobes * (0.5F - 0.5F * std::cos(kTurn * p.lobeCount * std::pow(v, 0.9F))) * soft(1.0F, 0.85F, v);
        if (p.teeth > 0.0F) { const float c = v * p.toothCount; w *= 1.0F - p.teeth * (c - std::floor(c)); }
        const auto c = curled(s, p.fold); const float back = p.heart * half * (1.0F - v) * (1.0F - v) * std::sin(kPi * std::min(1.0F, 1.15F * std::abs(s))) * 1.6F; // the ears of a heart
        return at + side * (w * c[0]) + z * (w * c[1] + p.wave * half * std::abs(s) * s * s * std::sin(kPi * p.waves * v + wave + (s > 0.0F ? 0.9F : 0.0F))) - y * back;
    }, [&](float u, float v) { const float s = std::abs(2.0F * u - 1.0F); Float3 c = base; if (p.ribs > 0.0F) c = mix(c, p.rib, p.ribs * soft(0.16F, 0.05F, s) * soft(1.0F, 0.8F, v)); if (p.edges > 0.0F) c = mix(c, p.edge, p.edges * soft(0.80F, 0.97F, s)); if (d.wilt > 0.0F) c = mix(c, Float3{0.35F, 0.24F, 0.09F}, 0.9F * d.wilt * soft(0.8F - d.wilt, 1.2F - d.wilt, std::max(v, s))); return paint(c, p.light); },
    [](float u, float v) { return std::array<float, 2>{0.02F + 0.96F * u, 0.01F + 0.98F * v}; });
    Frame tip = f; tip.at = line.back(); tip.y = f.y * std::cos(bend) - f.z * std::sin(bend); tip.z = f.z * std::cos(bend) + f.y * std::sin(bend); return tip;
}

void FlowerKit::paddle(const Line& rib, Float3 side, float width, float tears, float lift, float sag, Float3 color, Float3 ribColor, float ribRadius, float widest) {
    const float half = 0.5F * width * d.leafWidth, tone = r(0.90F, 1.10F); Rolls q = aside();
    for (const float to : {-1.0F, 1.0F}) {
        float from = 0.0F; while (from < 0.999F) {
            const float end = tears > 0.0F ? std::min(1.0F, from + q(0.02F, 0.16F) / tears) : 1.0F, last = end > 0.985F ? 1.0F : end, down = tears > 0.0F ? q(-0.25F, 0.75F) * std::min(tears, 1.5F) : 0.0F, gap = tears > 0.0F ? 0.10F * (last - from) : 0.0F, brown = tears > 0.0F ? q(0.0F, 0.30F) : 0.10F, a0 = from, own = q(0.94F, 1.06F);
            b.sheet(kLineLeaf, cut(8, 2), std::max(1, static_cast<int>(static_cast<float>(cut(34, 5)) * (last - a0) + 0.99F)), phase, [&](float u, float v) {
                const float x = to > 0.0F ? u : 1.0F - u, y = std::lerp(a0, last, v) + gap * x * x * (0.5F - v) * 2.0F; const Float3 c = rib.at(y), t = rib.way(y), s = unit3(side - t * dot3(side, t)), n = cross3(s, t) ; const float w = half * outline(y, 0.30F, widest, 0.45F) * x, a = lift - (sag + down) * x * 0.5F;
                return c + s * (to * w * std::cos(a)) + n * (w * std::sin(a)) + t * (0.16F * w); // the side veins lean to the tip
            }, [&](float u, float) { const float x = to > 0.0F ? u : 1.0F - u; return paint(mix(mix(ribColor, color * (tone * own), soft(0.0F, 0.10F, x)), Float3{0.30F, 0.19F, 0.07F}, brown * soft(0.90F, 1.0F, x) + d.wilt * soft(0.3F, 1.0F, x)), 0.45F); },
            [&](float u, float v) { return std::array<float, 2>{3.0F * std::lerp(a0, last, v), 0.02F + 0.9F * (to > 0.0F ? u : 1.0F - u)}; });
            from = last;
        }
    }
    b.tube(kPlainSkin, [&](float t) { return rib.at(t) - unit3(cross3(unit3(side - rib.way(t) * dot3(side, rib.way(t))), rib.way(t))) * (0.6F * ribRadius * (1.0F - t)); }, ribRadius, 0.12F * ribRadius, cut(8, 3), cut(24, 4), phase, [&](float, float) { return paint(ribColor, 0.2F); });
}

void FlowerKit::pod(const Line& line, float radius, float foot, float widest, float round, Float3 low, Float3 high, std::uint32_t skin, float light, int ridges, float ridge, float flat, int sides) {
    const Float3 first = line.way(0.0F), other = std::abs(first.x) < 0.8F ? Float3{1, 0, 0} : Float3{0, 0, 1};
    b.sheet(skin, cut(ridges > 0 ? std::max(sides, ridges * 5) : sides, ridges > 0 && tier < 2 ? ridges * 2 : 4), cut(20, 4), phase, [&](float u, float v) {
        const Float3 t = line.way(v), x = unit3(other - t * dot3(other, t)), z = cross3(x, t); const float a = -kTurn * u, crest = ridges > 0 ? std::pow(0.5F + 0.5F * std::cos(static_cast<float>(ridges) * a), 0.8F) : 1.0F, rr = radius * wide() * outline(v, foot, widest, round) * (1.0F - ridge * (1.0F - crest));
        return line.at(v) + x * (rr * std::cos(a)) + z * (rr * (1.0F - flat) * std::sin(a));
    }, [&](float u, float v) { const float crest = ridges > 0 ? 0.5F + 0.5F * std::cos(static_cast<float>(ridges) * kTurn * u) : 1.0F; return paint(mix(low, high, v) * (0.80F + 0.20F * crest), light); }, [](float u, float v) { return std::array<float, 2>{2.0F * u, 2.0F * v}; });
}

void FlowerKit::strap(Float3 at, Float3 out, float length, float width, float rise, float arch, Float3 color, Float3 tip, float fold, float mid, float widest, float point, Float3 midColor) {
    length *= d.leafSize; const float bend = arch * d.droop * r(0.7F, 1.25F), half = 0.5F * width * d.leafWidth * wide(), twist = r(-0.7F, 0.7F) * d.vary, sway = r(-0.14F, 0.14F) * d.vary, tone = r(0.86F, 1.14F), where = r(1.6F, 2.4F); const Float3 across = unit3(cross3({0, 1, 0}, out)); Line l; Float3 q = at; constexpr int kSteps = 24;
    for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps, a = std::min(rise + bend * std::pow(t, where), 2.9F); l.points.push_back(q); q = q + (out * std::sin(a) + Float3{0, std::cos(a), 0} + across * (sway * t)) * (length / kSteps); if (q.y < 0.002F && at.y >= 0.0F) q.y = 0.002F; }
    bend_line(l.points, d.bends, 0.55F * limber, static_cast<std::uint32_t>(where * 1.0e6F)); if (at.y >= 0.0F) for (Float3& o : l.points) o.y = std::max(o.y, 0.002F);
    b.sheet(kLineLeaf, cut(6, mid > 0.0F ? 2 : 1), cut(24, 4), phase, [&](float u, float v) {
        const Float3 o = l.at(v), t = l.way(v); Float3 x = unit3(across - t * dot3(across, t)); const Float3 z = cross3(x, t); const float k = twist * v * v; x = x * std::cos(k) + z * std::sin(k); const Float3 n = cross3(x, t); const float s = 2.0F * u - 1.0F, w = half * std::max(0.012F, std::pow(outline(v, 0.72F, widest, 0.25F), point));
        return o + x * (s * w) + n * (std::abs(s) * w * fold);
    }, [&](float u, float v) { const float s = std::abs(2.0F * u - 1.0F); Float3 c = mix(color, tip, v) * tone; if (v < 0.12F) c = mix(c * 1.2F + Float3{0.10F, 0.12F, 0.05F}, c, v / 0.12F); if (mid > 0.0F) c = mix(c, midColor, mid * soft(0.30F, 0.10F, s)); const float dry = 0.04F + d.wilt; return paint(mix(c, Float3{0.42F, 0.30F, 0.14F}, soft(1.0F - dry, 1.02F, v)), 0.45F); },
    [](float u, float v) { return std::array<float, 2>{0.02F + 0.96F * u, 0.01F + 0.98F * v}; });
}

void FlowerKit::fur(const Line& line, float radius, int count, float length, Float3 color, float end) {
    Rolls q = aside(); if (tier > 0 || d.hairs <= 0.0F) return; const int n = static_cast<int>(static_cast<float>(film ? count : count / 3) * d.hairs);
    for (int i = 0; i < n; ++i) { const float t = q(); const Float3 at = line.at(t), way = line.way(t), side = unit3(cross3(way, unit3({q(-1, 1), q(-1, 1), q(-1, 1)}))); b.hair(kPlainSkin, at + side * (end < 0.0F ? radius : std::lerp(radius, end, t)), unit3(side + way * q(-0.3F, 0.5F)), length * q(0.6F, 1.2F), film ? 0.00011F : 0.00016F, paint(color, 0.8F), phase, q(0.0F, kTurn)); }
}

// ---- Skins -------------------------------------------------------------------------------------------------------
std::vector<PlantMaterial> flower_skins(std::uint32_t texels, std::uint32_t salt, float veins) {
    std::vector<PlantMaterial> all;
    // Petals: veins that fan out from the foot and fork, on skin of tiny domes
    PlantMaterial petal = paint_material(texels, 0.01F, [=](float u, float v) {
        SurfaceTexel t; const float bend = 0.5F * (tile_noise(u * 6.0F, v * 7.0F, 6, 7, salt) - 0.5F), x = u * 11.0F + bend, y = u * 22.0F + 0.25F + 1.4F * bend, far = 1.0F - v;
        const float first = std::abs(x - std::floor(x) - 0.5F), second = std::abs(y - std::floor(y) - 0.5F), vein = std::max(soft(0.13F, 0.02F, first), 0.6F * soft(0.14F, 0.03F, second) * soft(0.35F, 0.6F, far)), dome = tile_noise(u * 160.0F, v * 160.0F, 160, 160, salt + 5U), cloud = tile_clouds(u, v, 5, 6, salt + 9U);
        t.color = Float3{1, 1, 1} * (0.94F + 0.10F * (cloud - 0.5F) + 0.05F * (dome - 0.5F) - 0.045F * veins * vein); t.height = -0.0022F * veins * vein + 0.0007F * dome + 0.004F * cloud; t.roughness = 0.62F + 0.08F * dome; t.metal = std::min(0.75F, 0.16F * std::min(veins, 1.5F) * vein + 0.35F * soft(0.30F, 0.0F, v) + 0.16F * (cloud - 0.3F)); return t; });
    petal.wax = 0.08F; petal.fuzz = 0.28F; petal.thin = 1.0F; petal.translucence = 1.35F; all.push_back(petal);
    // Broad leaves: a midrib, side veins that bow to the tip, a net between them
    PlantMaterial net = paint_material(texels, 0.012F, [=](float u, float v) {
        SurfaceTexel t; const float s = 2.0F * u - 1.0F, a = std::abs(s), k = v * 9.0F - 2.3F * std::pow(a, 0.85F) + (s > 0.0F ? 0.45F : 0.0F), away = std::abs(k - std::floor(k) - 0.5F), side = soft(0.085F, 0.015F, away) * soft(1.0F, 0.75F, a), mid = soft(0.045F, 0.012F, a);
        const Cells c = tile_cells(u * 34.0F, v * 50.0F, 34, 50, salt + 21U, 0.9F); const float mesh = soft(0.10F, 0.02F, c.second - c.first), cloud = tile_clouds(u, v, 6, 8, salt + 23U), puff = std::pow(std::min(1.0F, 2.0F * away), 0.7F);
        t.color = mix(Float3{0.90F, 0.92F, 0.90F} * (0.86F + 0.28F * cloud - 0.10F * mesh), Float3{1.55F, 1.45F, 1.35F}, std::min(1.0F, veins) * std::max(0.75F * mid, 0.38F * side)); t.color = {std::min(t.color.x, 1.0F), std::min(t.color.y, 1.0F), std::min(t.color.z, 1.0F)};
        t.height = veins * (-0.010F * side - 0.012F * mid - 0.0018F * mesh) + 0.006F * (1.0F - puff) + 0.003F * cloud; t.roughness = 0.52F + 0.12F * cloud; return t; });
    net.wax = 0.35F; net.thin = 1.0F; all.push_back(net);
    // Long leaves: lines side by side
    PlantMaterial line = paint_material(texels, 0.008F, [=](float u, float v) {
        SurfaceTexel t; const float x = u * 17.0F, vein = 0.5F + 0.5F * std::cos(kTurn * x), fine = tile_noise(u * 90.0F, v * 40.0F, 90, 40, salt + 31U), cloud = tile_clouds(u, v, 3, 9, salt + 33U), mid = soft(0.05F, 0.01F, std::abs(u - 0.5F));
        const float streak = tile_noise(u * 34.0F, v * 5.0F, 34, 5, salt + 35U), old = tile_clouds(u, v, 7, 4, salt + 37U), cross = tile_noise(u * 60.0F, v * 90.0F, 60, 90, salt + 39U);
        t.color = Float3{0.80F, 0.82F, 0.76F} * (1.0F + 0.34F * (cloud - 0.5F) + 0.22F * (streak - 0.5F) + 0.10F * (fine - 0.5F) - 0.09F * veins * vein + 0.16F * mid); const float pale = soft(0.60F, 0.85F, old); t.color = mix(t.color, {0.98F, 0.92F, 0.62F}, 0.30F * pale); // uneven, as leaves are that have stood in wind and sun
        t.height = veins * 0.0040F * vein - 0.006F * mid + 0.0014F * fine + 0.0009F * cross + 0.012F * cloud; t.roughness = 0.46F + 0.10F * fine + 0.22F * cloud; return t; });
    line.wax = 0.38F; line.thin = 1.0F; line.translucence = 1.2F; all.push_back(line);
    PlantMaterial plain; plain.leaf = true; plain.ages = false; plain.roughness = 0.60F; plain.wax = 0.12F; plain.thin = 0.8F; all.push_back(plain);
    PlantMaterial gloss = paint_material(texels, 0.01F, [=](float u, float v) { // the peel of fruit: pores, and a bloom of wax that is worn off in places
        SurfaceTexel t; const Cells c = tile_cells(u * 52.0F, v * 34.0F, 52, 34, salt + 41U, 0.85F); const float pore = soft(0.30F, 0.08F, c.first), cloud = tile_clouds(u, v, 6, 5, salt + 43U); t.color = Float3{1, 1, 1} * (0.95F + 0.08F * (cloud - 0.5F) - 0.05F * pore); t.height = -0.0011F * pore + 0.0012F * cloud; t.roughness = 0.42F + 0.20F * cloud; t.metal = 0.0F; return t; });
    gloss.wax = 0.45F; gloss.fuzz = 0.0F; gloss.thin = 0.3F; gloss.translucence = 1.0F; all.push_back(gloss);
    return all;
}
} // namespace dve::vegetation
