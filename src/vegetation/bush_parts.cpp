#include "bush_parts.hpp"

namespace dve::vegetation::parts {
namespace {
float shape(float v, float foot, float widest, float round) {
    if (v < widest) return std::lerp(foot, 1.0F, std::sin(0.5F * kPi * v / std::max(widest, 1.0e-3F)));
    const float t = std::clamp((v - widest) / std::max(1.0F - widest, 1.0e-3F), 0.0F, 1.0F); return std::pow(std::max(0.0F, 1.0F - std::pow(t, std::lerp(1.35F, 2.6F, round))), std::lerp(1.0F, 0.5F, round));
}
} // namespace

void strand(B& k, Float3 at, Float3 way, Float3 pull, float length, float width, std::uint32_t color, Rolls& r, int steps) {
    const float turn = r(0.0F, kTurn), wave = r(0.0F, kTurn), curl = r(0.1F, 0.5F); const Float3 side = around(unit3(way), turn); Line l; Float3 q = at, w = unit3(way);
    for (int i = 0; i <= steps; ++i) { l.points.push_back(q); const float t = static_cast<float>(i) / static_cast<float>(steps); w = unit3(w + pull * (1.6F / static_cast<float>(steps)) + side * (curl * std::sin(5.0F * t + wave) / static_cast<float>(steps) * 2.0F)); q = q + w * (length / static_cast<float>(steps)); }
    k.b.sheet(kPlainSkin, 1, steps, k.phase, [&](float u, float v) { return l.at(v) + side * (width * (u - 0.5F) * (1.0F - 0.85F * v)); }, [&](float, float) { return color; });
}

void spines(B& k, Float3 at, Float3 out, const Spines& s, Rolls& r) {
    const Float3 x = around(out, 0.0F), z = cross3(out, x); if (k.tier == 0 && s.feltSize > 0.0F) k.b.sheet(kPlainSkin, 5, 1, k.phase, [&](float u, float v) { const float a = -kTurn * u; return at + (x * std::cos(a) + z * std::sin(a)) * (s.feltSize * (1.0F - v)) + out * (0.55F * s.feltSize * v); }, [&](float, float) { return k.paint(s.felt, 0.1F); });
    const int n = k.tier == 0 ? s.each : std::max(1, s.each / (k.tier == 1 ? 2 : 4)); const float wide = k.tier == 0 ? 1.0F : k.tier == 1 ? 1.6F : 3.0F, start = r(0.0F, kTurn);
    for (int i = 0; i < n; ++i) { const float a = start + kTurn * static_cast<float>(i) / static_cast<float>(n) + r(-0.25F, 0.25F), lean = i == 0 ? 0.15F : s.spread * r(0.55F, 1.1F); const Float3 way = unit3(out * std::cos(lean) + (x * std::cos(a) + z * std::sin(a)) * std::sin(lean) - kUp * s.down); const float tone = r(0.75F, 1.15F); k.b.hair(kPlainSkin, at, way, s.length * r(0.55F, 1.1F) * (i == 0 ? 1.25F : 1.0F), s.width * wide, k.paint(s.color * tone, 0.3F), k.phase, r(0.0F, kTurn)); }
}

void column(B& k, const Line& line, const Column& c) {
    const float length = length_of(line), cap = std::min(0.45F, c.radius * c.dome / std::max(length, 1.0e-4F)), kBody = 0.72F; const auto salt = static_cast<std::uint32_t>(k.r(0.0F, 60000.0F)); const float n = static_cast<float>(c.ribs);
    const Float3 first = line.way(0.0F), other = std::abs(first.x) < 0.8F ? Float3{1, 0, 0} : Float3{0, 0, 1}; const int sides = k.cut(c.ribs * 9, 7); const bool ribbed = sides >= 3 * c.ribs;
    struct Spot { float s, r, lift; }; // along the line, how wide, how far the skin looks along the line
    const auto body = [&](float v) { if (v < kBody) { const float s = v / kBody * (1.0F - cap); return Spot{s, c.radius * std::lerp(c.foot, 1.0F, soft(0.0F, 0.35F, s)) * (1.0F + 0.035F * std::sin(7.0F * s * std::max(1.0F, length) + static_cast<float>(salt % 7U))), 0.0F}; } const float t = 0.5F * kPi * (v - kBody) / (1.0F - kBody); return Spot{1.0F - cap + cap * std::sin(t), c.radius * std::max(0.0F, std::cos(t)), std::sin(t)}; };
    const auto at = [&](float a, float v) { const Spot q = body(v); const Float3 t = line.way(std::min(q.s, 0.97F)), x = unit3(other - t * dot3(other, t)), z = cross3(x, t), o = x * std::cos(a) + z * std::sin(a); const float dip = ribbed ? 1.0F - std::pow(std::abs(std::cos(0.5F * n * a)), 0.62F) : 0.45F; return std::pair{line.at(q.s) + o * (q.r * k.wide() * (1.0F - c.ridge * dip)), unit3(o * (1.0F - q.lift) + t * q.lift)}; };
    k.b.sheet(kHide, sides, k.cut(static_cast<int>(26.0F + 13.0F * length / std::max(c.radius * 3.0F, 0.02F)), 6), k.phase, [&](float u, float v) { return at(-kTurn * u, v).first; }, [&](float u, float v) {
        const float a = -kTurn * u, s = body(v).s, crest = ribbed ? std::abs(std::cos(0.5F * n * a)) : 0.6F; const Float3 p = line.at(s) + Float3{std::cos(a), 0, std::sin(a)} * c.radius; Float3 q = mix(c.low, c.high, s) * (0.78F + 0.44F * clouds3(p * (0.9F / std::max(c.radius, 0.01F)), salt)); q = mix(q * 0.72F, mix(q, c.crest, 0.35F), soft(0.0F, 0.9F, crest));
        const float old = c.cork * soft(0.50F, 0.0F, s * std::max(1.0F, 0.6F * length)) + 0.8F * (noise3(p * 9.0F, salt + 5U) - 0.45F) * (c.cork > 0.0F ? 1.0F : 0.0F) * soft(0.75F, 0.1F, s); return k.paint(mix(q, hex(0x86745A) * (0.7F + 0.5F * noise3(p * 40.0F, salt + 9U)), std::clamp(old, 0.0F, 0.92F)), 0.06F); },
        [&](float u, float v) { return std::array<float, 2>{std::round(n * 0.5F) * u, body(v).s * length / 0.16F}; });
    if (k.tier > 2) return; Rolls r = k.aside(); const float every = c.every * (k.tier == 0 ? 1.0F : k.tier == 1 ? 1.5F : 4.0F); const int rows = std::max(1, static_cast<int>(length / every)); const int step = k.tier == 2 ? 2 : 1;
    for (int i = 0; i < c.ribs; i += step) for (int j = 0; j < rows; ++j) { const float s = (static_cast<float>(j) + 0.5F + 0.5F * static_cast<float>(i % 2)) / (static_cast<float>(rows) + 0.6F), v = s < 1.0F - cap ? s / (1.0F - cap) * kBody : kBody + (1.0F - kBody) * std::asin(std::clamp((s - 1.0F + cap) / cap, 0.0F, 1.0F)) / (0.5F * kPi); const auto [p, out] = at(kTurn * static_cast<float>(i) / n, v); if (s < 0.25F && c.cork > 0.0F && r() < 0.6F * c.cork) { (void)r(); continue; } spines(k, p, out, c.spines, r); }
}

void flesh(B& k, const Frame& f, const Flesh& p) {
    const float length = p.length * k.d.leafSize, half = 0.5F * p.width * k.d.leafSize * k.d.leafWidth * k.wide(), bend = p.bend * k.r(0.85F, 1.15F), sway = k.r(-0.12F, 0.12F) * k.d.vary, tone = k.r(0.88F, 1.10F); const auto salt = static_cast<std::uint32_t>(k.r(0.0F, 60000.0F)); constexpr int kSteps = 24; Line l; Float3 q = f.at;
    for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps, a = bend * std::pow(t, 1.3F); l.points.push_back(q); q = q + (f.y * std::cos(a) - f.z * std::sin(a) + f.x * (sway * t)) * (length / kSteps); }
    bend_line(l.points, k.d.bends, 0.5F * k.limber, salt);
    const auto wide = [&](float v) { return half * std::pow(std::max(0.0F, 1.0F - v), p.taper) * (0.80F + 0.28F * std::sin(kPi * std::min(1.0F, v * 1.4F + 0.1F))); };
    const auto place = [&](float a, float v) { const Float3 t = l.way(v), x = unit3(f.x - t * dot3(f.x, t)), z = cross3(x, t); const float w = wide(v), c = std::cos(a), s = std::sin(a), deep = p.thick * k.d.leafSize * std::pow(std::max(0.0F, 1.0F - v), 0.55F); return l.at(v) + x * (w * c) + z * (s > 0.0F ? deep * 0.45F * s - p.channel * w * 0.5F * s * s : deep * 0.55F * s - p.channel * w * 0.5F * s * s); };
    k.b.sheet(kHide, k.cut(static_cast<int>(22.0F * p.detail), 5), k.cut(static_cast<int>(26.0F * p.detail), 4), k.phase, [&](float u, float v) { return place(-kTurn * u, v); }, [&](float u, float v) { const Float3 at = place(-kTurn * u, v); Float3 c = mix(p.low, p.high, v) * (tone * (0.86F + 0.28F * noise3(at * 14.0F, salt))); if (p.spots > 0.0F) c = mix(c, Float3{0.55F, 0.62F, 0.45F}, p.spots * soft(0.70F, 0.80F, noise3(at * 95.0F, salt + 3U))); const float dry = 0.05F + k.d.wilt; return k.paint(mix(c, hex(0x7A5A34), 0.85F * soft(1.0F - dry, 1.03F, v)), p.light); }, [&](float u, float v) { return std::array<float, 2>{u, v * length / 0.12F}; });
    if (k.tier > 1 || p.teeth <= 0) return; Rolls r = k.aside();
    for (int i = 0; i < p.teeth; ++i) for (const float to : {0.0F, kPi}) { const float v = 0.04F + 0.90F * (static_cast<float>(i) + 0.5F) / static_cast<float>(p.teeth); const Float3 a = place(to, v), out = unit3(a - l.at(v)), up = l.way(v); k.b.tube(kPlainSkin, [&](float s) { return a + (out * (s - 0.15F) + up * (0.55F * s * s)) * (p.tooth * (1.0F - 0.5F * v)); }, 0.30F * p.tooth, 0.03F * p.tooth, 4, 2, k.phase, [&](float, float) { return k.paint(p.toothColor, 0.3F); }); (void)r; }
}

void frill(B& k, const Frame& f, const Frill& p) {
    const float length = p.length, half = 0.5F * p.width * k.wide(), bend = p.bend * k.d.droop, wave = k.r(0.0F, kTurn), wave2 = k.r(0.0F, kTurn), tone = k.r(0.88F, 1.10F), sway = k.r(-0.18F, 0.18F) * k.d.vary; const auto salt = static_cast<std::uint32_t>(k.r(0.0F, 60000.0F)); constexpr int kSteps = 24; Line l; Float3 q = f.at;
    for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps, a = bend * std::pow(t, p.late); l.points.push_back(q); q = q + (f.y * std::cos(a) - f.z * std::sin(a) + f.x * (sway * t)) * (length / kSteps); }
    bend_line(l.points, k.d.bends, 0.8F * k.limber, salt);
    const float rough = 1.0F / std::max(0.22F * std::min(p.width, p.length), 1.0e-3F);
    const auto place = [&](float u, float v) { const float s = 2.0F * u - 1.0F; const Float3 t = l.way(v); Float3 x = unit3(f.x - t * dot3(f.x, t)); Float3 z = cross3(x, t); if (p.twist != 0.0F) { const float a = p.twist * v; const Float3 m = x * std::cos(a) + z * std::sin(a); z = z * std::cos(a) - x * std::sin(a); x = m; }
        const float w = half * shape(v, p.foot, p.widest, p.round), e = std::max(std::abs(s) * s * s, std::pow(v, 7.0F) * p.round), a = p.cup * s, side = p.cup == 0.0F ? s : std::sin(a) / p.cup, up = p.cup == 0.0F ? 0.0F : (1.0F - std::cos(a)) / p.cup, along = v * p.waves * kTurn, ru = p.ruffle * k.d.ruffle;
        const float edge = e * (std::sin(along + wave + (s > 0.0F ? 1.3F : 0.0F)) + 0.45F * std::sin(2.3F * along + wave2 + 3.0F * s)), lump = p.crumple * k.d.ruffle * (clouds3((l.at(v) + x * (s * half)) * rough, salt) - 0.5F) * 2.0F;
        return l.at(v) + x * (w * side * (1.0F - 0.25F * ru * e)) + z * (w * up + half * ru * edge + half * lump) + t * (half * 0.35F * ru * e * std::cos(along + wave)); };
    if (p.fan) { // round: lines run out from the foot, the ruffles along the rim
        const auto flat = [&](float u, float v) { const float a = (u - 0.5F) * kPi * 0.985F, rr = v * std::pow(std::max(0.0F, std::cos(a)), 0.85F) * (1.0F + 0.05F * std::sin(7.0F * a + wave2)); return std::array<float, 3>{2.0F * rr * std::sin(a), rr * std::cos(a), a}; };
        const auto spread = [&](float u, float v) { const auto o = flat(u, v); const float s = o[0], y = std::clamp(o[1], 0.0F, 1.0F); const Float3 t = l.way(y); Float3 x = unit3(f.x - t * dot3(f.x, t)); Float3 z = cross3(x, t); if (p.twist != 0.0F) { const float a = p.twist * y; const Float3 m = x * std::cos(a) + z * std::sin(a); z = z * std::cos(a) - x * std::sin(a); x = m; }
            const float ru = p.ruffle * k.d.ruffle, e = v * v * v * std::sqrt(std::max(0.0F, std::cos(o[2]))), c = p.cup * s, side = p.cup == 0.0F ? s : std::sin(c) / p.cup, up = p.cup == 0.0F ? 0.0F : (1.0F - std::cos(c)) / p.cup, lump = p.crumple * k.d.ruffle * 2.0F * (clouds3(Float3{s * half, o[1] * length, wave} * rough, salt) - 0.5F) * std::min(1.0F, 4.0F * v);
            const float edge = e * (std::sin(2.0F * p.waves * o[2] + wave) + 0.55F * v * v * std::sin(4.6F * p.waves * o[2] + wave2)); return l.at(y) + t * ((o[1] - y) * length + 0.25F * half * ru * e * std::cos(4.6F * p.waves * o[2] + wave)) + x * (half * side) + z * (half * (up + ru * edge + lump)); };
        k.b.sheet(kHide, k.cut(static_cast<int>(92.0F * p.detail), 10), k.cut(static_cast<int>(28.0F * p.detail), 4), k.phase, spread, [&](float u, float v) { const auto o = flat(u, v); Float3 c = mix(p.low, p.high, soft(0.0F, 0.85F, o[1])) * (tone * (0.86F + 0.28F * noise3({3.0F * o[0], 6.0F * o[1], wave}, salt))); c = mix(c, p.edge, p.edges * soft(0.55F, 1.0F, v)); const float ray = std::abs(std::remainder(o[2] + 0.12F * o[1] * (o[2] > 0.0F ? 1.0F : -1.0F), 0.34F)) * v; c = mix(c, p.rib, p.ribs * std::max(soft(p.ribWidth, 0.25F * p.ribWidth, std::abs(o[0]) * (0.7F + v)) * soft(1.0F, 0.7F, o[1]), 0.45F * soft(0.022F, 0.006F, ray))); if (k.d.wilt > 0.0F) c = mix(c, hex(0x7A5A30), 0.9F * k.d.wilt * soft(0.9F - k.d.wilt, 1.2F - k.d.wilt, v)); return k.paint(c, p.light); }, [&](float u, float v) { const auto o = flat(u, v); return std::array<float, 2>{0.5F * o[0] * p.width / p.tile + wave, o[1] * length / p.tile + wave2}; });
        return;
    }
    k.b.sheet(kHide, 2 * k.cut(static_cast<int>(10.0F * p.detail), 1), k.cut(static_cast<int>(64.0F * p.detail), 3), k.phase, place, [&](float u, float v) { const float s = std::abs(2.0F * u - 1.0F); Float3 c = mix(p.low, p.high, v) * (tone * (0.86F + 0.28F * noise3({6.0F * u, 7.0F * v, wave}, salt))); c = mix(c, p.edge, p.edges * soft(0.45F, 1.0F, std::max(s, v * v))); c = mix(c, p.rib, p.ribs * soft(p.ribWidth, 0.25F * p.ribWidth, s * (0.4F + v)) * soft(1.0F, 0.75F, v)); if (k.d.wilt > 0.0F) c = mix(c, hex(0x7A5A30), 0.9F * k.d.wilt * soft(0.9F - k.d.wilt, 1.2F - k.d.wilt, std::max(s, v))); return k.paint(c, p.light); }, [&](float u, float v) { return std::array<float, 2>{(u - 0.5F) * p.width / p.tile + wave, v * length / p.tile + wave2}; });
}
} // namespace dve::vegetation::parts
