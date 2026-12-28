// The pineapple: some 120 small fruits grown together in a spiral, each with an eye on the skin, a papery bract over it that ends in a dry
// tip, and under it a pit with what is left of the flower. The cut face shows the same eyes: a pit lies where the knife met one.
#include "produce.hpp"

namespace dve::vegetation::produce {
namespace {
constexpr float kMm = 0.001F, kEyeHalf = 0.0107F; constexpr int kEyes = 120;
struct Eye { int id{}; float x{}, y{}, edge{}; }; // metres from its middle: x round the fruit, y towards the crown; edge: to the border with the next one
float eye_turn(int i) { return std::remainder(static_cast<float>(i) * 2.39996323F, kTurn); }
float eye_up(int i) { return 1.0F - (2.0F * static_cast<float>(i) + 1.0F) / static_cast<float>(kEyes); } // cosine of the angle from the crown
float half_length(float R, const Dials& d) { return R * (0.5F * 0.150F / 0.058F) * d.longer; }
Eye eye_at(float a, float up, float R, float H) {
    struct Near { float x, y, m; int id; }; std::array<Near, 96> all; std::size_t n = 0; const float n1 = static_cast<float>(kEyes); const auto wide = [&](float q) { return R * std::pow(std::max(1.0e-4F, 1.0F - q * q), 0.275F); };
    const float here = wide(up); const int mid = static_cast<int>(n1 * (1.0F - up) * 0.5F), reach = std::min(46, static_cast<int>(0.036F * n1 / (2.0F * H)) + 2); std::size_t best = 0;
    for (int i = std::max(0, mid - reach); i <= std::min(kEyes - 1, mid + reach); ++i) {
        const float q = eye_up(i), r = wide(q), dy = (up - q) * H, dr = here - r; Near e; e.id = i; e.x = std::remainder(a - eye_turn(i), kTurn) * std::sqrt(here * r); e.y = std::copysign(std::sqrt(dy * dy + dr * dr), dy); e.m = e.x * e.x + e.y * e.y; if (n > 0 && e.m < all[best].m) best = n; all[n++] = e;
    }
    Eye out; out.id = all[best].id; out.x = all[best].x; out.y = all[best].y; out.edge = 1.0F;
    for (std::size_t j = 0; j < n; ++j) if (j != best) { const float dx = all[j].x - out.x, dy = all[j].y - out.y; out.edge = std::min(out.edge, (all[j].m - all[best].m) / (2.0F * std::sqrt(std::max(1.0e-9F, dx * dx + dy * dy)))); }
    return out;
}
float gauss(float x) { return std::exp(-x * x); }
float own(int id, std::uint32_t salt) { return chance(static_cast<std::uint32_t>(id) * 7919U + salt); }
// The bract covers the lower part of its eye: two wings to the sides and a tip in the middle. Above 0: under it
float bract(const Eye& e, std::uint32_t salt) { const float u = (e.x + 0.0012F * (own(e.id, salt + 3U) - 0.5F)) / kEyeHalf, w = e.y / kEyeHalf; return 0.30F + 0.16F * (own(e.id, salt + 5U) - 0.5F) - 0.86F * std::pow(std::abs(u), 0.58F) - w; }
} // namespace

float pineapple_swell(const Spot& s) {
    const Eye e = eye_at(s.a, s.d.y, s.R, half_length(s.R, *s.dial)); const float in = std::clamp(e.edge / 0.0075F, 0.0F, 1.0F), pillow = 1.0F - std::pow(1.0F - in, 2.4F), over = soft(-0.10F, 0.14F, bract(e, s.salt));
    return s.dial->bumps * pillow * (0.0044F + over * (0.0007F + 0.0026F * gauss(e.x / (0.24F * kEyeHalf)) * soft(-1.0F, 0.30F, e.y / kEyeHalf)));
}

void pineapple_skin(const Spot& s, Look& l) {
    const Eye e = eye_at(s.a, s.d.y, s.R, half_length(s.R, *s.dial)); const std::uint32_t salt = s.salt; const float u = e.x / kEyeHalf, w = e.y / kEyeHalf, fine = noise3(s.p * 900.0F, salt + 1U), mid = noise3(s.p * 260.0F, salt + 2U), tone = own(e.id, salt + 7U);
    const float ripe = std::clamp(s.one->ripe - 0.10F + 0.50F * (s.v - 0.50F) + 0.40F * (tone - 0.5F) + 0.22F * (mid - 0.5F), 0.0F, 1.0F);
    // The eye: a flat dome, creased from its middle outwards, green in the creases long after it has turned
    const float a = std::atan2(w - 0.30F, u), r = std::hypot(u, w - 0.30F), crease = noise3({5.0F * std::cos(a), 5.0F * std::sin(a), static_cast<float>(e.id)}, salt + 9U), lines = noise3({13.0F * std::cos(a), 13.0F * std::sin(a), static_cast<float>(e.id)}, salt + 11U), fold = soft(0.42F, 0.25F, crease) * soft(0.10F, 0.45F, r);
    const float turned = soft(0.28F, 0.80F, ripe + 0.20F * (lines - 0.5F) - 0.25F * soft(0.0035F, 0.0008F, e.edge)); Float3 dome = mix(mix(hex(0x3E4A18), hex(0x6E7A26), 0.3F + 0.7F * mid), mix(hex(0xC47A1E), hex(0xDFA03A), mid), turned);
    dome = mix(dome, hex(0x7A3A1C), 0.40F * soft(0.62F, 0.85F, noise3(s.p * 420.0F, salt + 13U)) * (0.4F + 0.6F * turned)); dome = dome * (0.80F + 0.34F * lines) * (1.0F - 0.28F * fold); l.color = dome; l.rough = 0.40F + 0.12F * fine; l.height += 0.00024F * lines - 0.00038F * fold;
    const float bloom = soft(0.55F, 0.78F, noise3(s.p * 1500.0F, salt + 15U)) * soft(0.75F, 0.20F, r); l.color = mix(l.color, hex(0xD8D2C4), 0.38F * bloom * s.dial->bloom); l.rough += 0.20F * bloom;
    // The bract: dry paper, its fibres run together into the tip
    const float b = bract(e, salt), on = soft(-0.035F, 0.045F, b + 0.05F * (lines - 0.5F)); const float to = std::atan2(u, 1.25F - w), strand = noise3({to * 26.0F, w * 1.6F, static_cast<float>(e.id)}, salt + 17U), thread = noise3({to * 70.0F, w * 3.0F, static_cast<float>(e.id)}, salt + 19U);
    Float3 paper = mix(hex(0x9C6236), hex(0xD9A878), 0.25F + 0.75F * strand); paper = mix(paper, hex(0xEAD3B4), 0.55F * gauss(u / 0.17F) * soft(-0.75F, 0.15F, w)); paper = mix(paper, mix(hex(0x7C7A2C), hex(0xC8822C), turned), 0.75F * soft(-0.25F, -0.85F, w) + 0.25F * soft(0.35F, 0.85F, std::abs(u))); paper = mix(paper, hex(0x5C4036), 0.45F * soft(0.60F, 0.80F, noise3(s.p * 330.0F, salt + 21U))); paper = paper * (0.80F + 0.30F * thread);
    l.color = mix(l.color, paper, on); l.rough = std::lerp(l.rough, 0.68F, on); l.height += on * (0.00070F + 0.00018F * strand + 0.00010F * thread); l.color = l.color * (1.0F - 0.42F * soft(-0.16F, -0.02F, b) * (1.0F - on)); // it throws a little shade
    const float groove = soft(0.0016F, 0.0002F, e.edge + 0.0006F * (mid - 0.5F)); l.color = mix(l.color, mix(hex(0x2A2E12), hex(0x4A3016), turned), 0.80F * groove); l.rough = std::lerp(l.rough, 0.7F, groove); l.height -= 0.0010F * groove;
    l.color = l.color * (0.90F + 0.20F * fine);
}

void pineapple_inside(const Cut& c, Look& l) {
    const Dials& d = *c.dial; const float H = half_length(c.R, d), out = c.across ? c.r : std::abs(c.x); const std::uint32_t salt = c.salt; const std::uint32_t body = c.salt - 211U; /* as on the skin */
    const float turn = c.across ? c.a : (c.x > 0.0F ? 0.0F : kPi), up = c.across ? 0.0F : std::clamp(1.0F - 2.0F * c.y, -0.999F, 0.999F); const Eye e = eye_at(turn, up, c.R, H);
    const float lat = c.across ? e.x * std::min(1.0F, out) : e.y, off = c.across ? e.y : e.x, deep = c.rim; // beside the middle line of the small fruit; how far from its middle the knife went; metres under the skin
    // Fibres run from the core to every eye
    const auto along = [&](float n, float m, std::uint32_t k) { return c.across ? noise3({std::cos(c.a) * n, std::sin(c.a) * n, out * m}, salt + k) : noise3({(c.y * 2.0F * H / c.R + 0.30F * out) * n, c.x > 0.0F ? 0.5F : 7.5F, out * m}, salt + k); };
    const Float3 here{c.x * c.R, c.across ? c.y * c.R : c.y * 2.0F * H, 0.0F}; const float broad = along(5.0F, 2.0F, 1U), strand = along(17.0F, 3.0F, 3U), thread = along(52.0F, 6.0F, 5U), hair = along(120.0F, 9.0F, 7U), grainy = noise3(here * 900.0F, salt + 9U), cloud = clouds3(here * 60.0F, salt + 11U);
    const float edge = 0.235F + 0.030F * (noise3({std::cos(c.a) * 1.7F, c.across ? std::sin(c.a) * 1.7F : c.y * 6.0F, 0.5F}, salt + 13U) - 0.5F), core = soft(edge + 0.055F, edge - 0.035F, out), run = (1.0F - core) * soft(1.0F, 0.80F, out + 0.10F * (cloud - 0.5F)); const float fibre = 0.40F * strand + 0.35F * thread + 0.25F * hair;
    const Float3 yellow = d.ownFlesh ? d.flesh : hex(0xFCC532), pale = mix(yellow, hex(0xFFE894), 0.55F), gold = mix(yellow, hex(0xE89200), 0.80F);
    l.color = mix(yellow, pale, std::clamp(0.10F + 0.55F * soft(0.45F, 0.88F, out) + 0.9F * (fibre - 0.5F) * run + 0.35F * (broad - 0.5F), 0.0F, 1.0F)); l.color = mix(l.color, gold, 0.42F * soft(0.56F, 0.75F, broad) * run + 0.92F * core);
    l.rough = 0.24F + 0.08F * fibre; l.height = 0.00022F * run * (fibre - 0.5F);
    Float3 pass = mix(Float3{0.905F, 0.590F, 0.150F}, Float3{0.950F, 0.725F, 0.165F}, std::clamp(core + 0.9F * (fibre - 0.5F) * run + 0.35F * soft(0.55F, 0.78F, out) * soft(0.92F, 0.80F, out), 0.0F, 1.0F)); float clear = 0.90F + 0.14F * (fibre - 0.5F) * run + 0.07F * core - 0.06F * soft(0.42F, 0.30F, cloud);
    if (core > 0.0F) { const Cell3 k = cells3(here * (1.0F / (1.15F * kMm)), salt + 15U, 0.95F); const float dot = soft(0.42F, 0.15F, k.first) * core; l.color = mix(l.color, pale, 0.38F * dot); l.height += 0.00008F * dot; } // the cut ends of its strands
    // Every small fruit: three narrow chambers with a swollen seam between them, and by the skin the pit of its flower
    const float luck = own(e.id, body + 23U), luck2 = own(e.id, body + 25U), met = soft(0.0088F, 0.0060F, std::abs(off)); const float bend2 = 0.0011F * std::sin(deep * 260.0F + 6.0F * luck);
    if (met > 0.0F && out > 0.40F) {
        const float pod = gauss((lat - bend2) / 0.0030F) * soft(0.0070F, 0.0110F, deep) * soft(0.0260F, 0.0170F, deep) * met; const float lump = noise3(here * 640.0F, salt + 27U); l.color = mix(l.color, gold, pod * (0.30F + 0.45F * luck2)); l.height += 0.0005F * pod * (lump - 0.35F); l.rough -= 0.05F * pod; clear -= 0.05F * pod;
        for (int j = -1; j <= 1; ++j) { const float has = own(e.id * 3 + j + 1, body + 29U); if (has > (j == 0 ? 0.35F : 0.80F)) continue; const float middle = 0.0125F + 0.0045F * own(e.id * 3 + j + 1, body + 31U), half = 0.0038F + 0.0042F * own(e.id * 3 + j + 1, body + 33U), t = (deep - middle) / half; if (std::abs(t) >= 1.0F) continue;
            const float wide = (0.0003F + 0.0008F * own(e.id * 3 + j + 1, body + 35U)) * std::pow(1.0F - t * t, 0.7F) * (1.0F - 0.45F * t), at = std::abs(lat - bend2 - static_cast<float>(j) * (0.0036F - 0.05F * (deep - middle))), torn = at + 0.55F * wide * (noise3(here * 1500.0F, salt + 43U) - 0.5F), gap = 0.85F * soft(1.45F * wide, 0.25F * wide, torn) * met, lip = soft(3.0F * wide + 0.0004F, 1.2F * wide, at) * (1.0F - gap) * met;
            l.color = mix(l.color, pale, 0.25F * lip); l.color = mix(l.color, mix(hex(0xC8901E), hex(0x9A681C), luck), 0.70F * gap); l.height += 0.00008F * lip - 0.0011F * gap; l.rough = std::lerp(l.rough, 0.30F, gap); if (luck2 > 0.6F) { pass = mix(pass, {0.95F, 0.82F, 0.25F}, 0.6F * gap); clear = std::lerp(clear, 0.74F, gap); } else { pass = mix(pass, {0.80F, 0.50F, 0.07F}, 0.6F * gap); clear = std::lerp(clear, 0.50F, gap); }
            const Cell3 seed = cells3(here * (1.0F / (1.6F * kMm)), salt + 37U, 0.9F); if (seed.code < 0.18F) { const float s2 = soft(0.34F, 0.18F, seed.first) * std::max(gap, 0.6F * lip); l.color = mix(l.color, hex(0x6A3E18), 0.8F * s2); clear *= 1.0F - 0.5F * s2; } }
        if (std::abs(off) < 0.0050F && luck > 0.12F) { // the pit: withered stamens in a small chamber
            const float t = (deep - 0.0022F) / (0.0070F + 0.0025F * luck2), size = 1.0F - 0.45F * std::abs(off) / 0.0050F; if (t > 0.0F && t < 1.0F) {
                const float wide = 0.0042F * size * std::pow(std::sin(kPi * std::pow(t, 0.75F)), 0.75F) + 0.0003F, at = std::abs(lat + 0.0009F * (noise3({deep * 700.0F, luck * 9.0F, 0.5F}, salt + 39U) - 0.5F)), in = soft(wide, wide - 0.0007F, at), ring = soft(wide + 0.0012F, wide, at) * (1.0F - in);
                const float fan = std::atan2(lat, deep - 0.0010F), hairs = soft(0.36F, 0.58F, 0.6F * noise3({fan * 15.0F, deep * 420.0F, luck * 31.0F}, salt + 41U) + 0.4F * noise3(here * 1900.0F, salt + 45U)); l.color = mix(l.color, hex(0xC89A3A), 0.55F * ring); l.color = mix(l.color, mix(hex(0x8C5E2C), hex(0x3A1B10), hairs), 0.95F * in); l.height += (0.0012F * hairs - 0.0032F) * in; l.rough = std::lerp(l.rough, 0.75F, in);
                pass = mix(pass, mix(Float3{0.95F, 0.74F, 0.32F}, Float3{0.55F, 0.15F, 0.04F}, hairs), in); clear = std::lerp(clear, std::lerp(0.80F, 0.30F, hairs), in); pass = mix(pass, {0.85F, 0.50F, 0.07F}, 0.5F * ring); }
            const float vein = soft(0.0007F, 0.0002F, std::abs(lat)) * soft(0.0032F, 0.0022F, deep); l.color = mix(l.color, hex(0x6A3A1C), 0.8F * vein); clear *= 1.0F - 0.6F * vein; }
    }
    // The rind: thin and tough, green where two eyes meet and grows in between them
    const float seam = soft(0.0016F, 0.0003F, e.edge) * soft(0.0062F, 0.0020F, deep), rind = soft(0.0034F, 0.0010F, deep + 0.0012F * (cloud - 0.5F)), hard = soft(0.0014F, 0.0006F, deep + 0.0005F * (grainy - 0.5F)), under = soft(0.0120F, 0.0025F, deep); const Float3 green = mix(hex(0x5E7420), hex(0xA88A28), soft(0.35F, 0.95F, c.ripe));
    l.color = mix(l.color, mix(yellow, hex(0xD8C448), 0.7F), 0.40F * under); l.color = mix(l.color, green, std::max(0.55F * rind, 0.65F * seam)); l.color = mix(l.color, mix(hex(0x33401A), hex(0x5A4420), grainy), 0.85F * hard); l.rough = std::lerp(l.rough, 0.45F, rind);
    pass = mix(pass, {0.80F, 0.50F, 0.07F}, 0.45F * under); pass = mix(pass, {0.50F, 0.19F, 0.03F}, std::max(rind, 0.8F * seam)); pass = mix(pass, {0.16F, 0.05F, 0.02F}, hard); clear *= (1.0F - 0.10F * under) * (1.0F - 0.38F * std::max(rind, 0.8F * seam)) * (1.0F - 0.75F * hard); l.pass = pass; l.clear = std::clamp(clear, 0.02F, 1.0F);
}

void pineapple_trim(Kit& k, const Frame& f, int i, float s) {
    const Frame& b = k.whole; const Ware& ware = *k.ware; const auto turn = [&](Float3 t) { return b.x * t.x + b.y * t.y + b.z * t.z; }; const std::uint32_t salt = ware.one(i).salt; const bool slab = k.slice == Slice::Slice, across = k.slice == Slice::Across; const int body = k.slice == Slice::Whole ? i : 4 + i % 2;
    if (k.tier < 2) for (int n = 0; n < kEyes; ++n) { // the dry tips of the bracts
        const float a = eye_turn(n), up = eye_up(n) - 0.10F * kEyeHalf / 0.075F, v = std::acos(std::clamp(up, -0.999F, 0.999F)) / kPi; const float y = 0.5F * ware.length() * eye_up(n); if (slab && std::abs(y) > 0.5F * k.dial.thick / s + 0.0015F) continue; if (across && y < 0.002F) continue; if (k.gone(a) || (k.slice == Slice::Wedge && std::remainder(a, kTurn) > 0.0F) || (k.slice == Slice::Wedge && std::remainder(a, kTurn) < -0.36F * kPi)) continue;
        const Float3 p = ware.place(body, a, v), e = ware.place(body, a + 0.06F, v, false), e0 = ware.place(body, a - 0.06F, v, false), g = ware.place(body, a, std::max(0.0F, v - 0.02F), false), g0 = ware.place(body, a, std::min(1.0F, v + 0.02F), false); Float3 across2 = unit3(e - e0), rise = unit3(g - g0), out = unit3(cross3(across2, rise)); if (dot3(out, {std::cos(a), 0, std::sin(a)}) < 0.0F && std::abs(eye_up(n)) < 0.9F) out = out * -1.0F;
        const float big = 0.65F + 0.75F * own(n, salt + 41U), aside = 0.8F * (own(n, salt + 43U) - 0.5F); Flesh t; t.length = (slab ? 0.0058F : 0.0130F) * big * s; t.width = 0.0072F * (0.8F + 0.4F * own(n, salt + 45U)) * s; t.thick = 0.0009F * s; t.channel = 0.9F; t.bend = 0.2F + 1.1F * own(n, salt + 47U); t.taper = 1.15F; t.low = mix(hex(0xB07848), hex(0xCFA070), own(n, salt + 49U)); t.high = mix(hex(0xD8C2A0), hex(0x8A6A4C), own(n, salt + 51U)); if (slab) { t.low = t.low * 0.35F; t.high = t.high * 0.35F; } t.detail = k.tier == 0 ? 0.36F : 0.22F; t.light = 0.25F;
        const Float3 way = unit3(out * 0.62F + rise * 0.78F + across2 * aside); const float limber = k.limber; k.limber = 0.0F; flesh(k, facing(b.at + turn(p - out * 0.0007F - rise * 0.0015F) * s, turn(way), turn(unit3(out - way * dot3(out, way)))), t); k.limber = limber;
    }
    if (slab || across || k.dial.leaves <= 0.0F) return;
    // The crown: stiff channelled leaves in a spiral, short and bent back below, long in the middle, upright at the heart
    const Float3 up = f.y * -1.0F; const int n = k.tier < 2 ? 62 : k.tier == 2 ? 30 : 14;
    for (int j = 0; j < n; ++j) {
        const float t = static_cast<float>(j) / static_cast<float>(n), a = static_cast<float>(j) * 2.39996F; const Float3 o = f.x * std::cos(a) + f.z * std::sin(a); const bool half = k.slice == Slice::Half || k.slice == Slice::Wedge; if (half && std::sin(a) > 0.25F) continue; const bool scale = t < 0.16F; Flesh p;
        p.length = (scale ? 0.020F + 0.10F * t : 0.040F + 0.080F * std::sin(kPi * std::pow((t - 0.16F) / 0.84F, 0.75F) * 0.86F)) * s * k.d.leafSize * k.dial.leaves * k.r(0.88F, 1.12F); p.width = (scale ? 0.016F : 0.0255F - 0.0125F * t) * s; p.thick = (scale ? 0.0012F : 0.0026F) * s; p.channel = 0.95F; p.bend = std::lerp(1.05F, 0.05F, std::pow(t, 0.7F)); p.taper = 0.78F;
        const Float3 blue = mix(hex(0x3C5447), hex(0x56705F), k.r()); p.low = scale ? hex(0x8A7A4C) : mix(hex(0x7F8E68), blue, 0.35F); p.high = scale ? hex(0x7A5234) : mix(blue, hex(0x7C5A40), 0.30F * k.r()); p.teeth = k.tier == 0 && !scale ? 17 : 0; p.tooth = 0.0012F * s; p.toothColor = hex(0xA8744C); p.detail = k.tier == 0 ? 0.75F : 0.5F;
        const float rise = std::lerp(1.18F, 0.06F, std::pow(t, 0.62F)); const Float3 way = unit3(up * std::cos(rise) + o * std::sin(rise)); k.limber = 0.2F; flesh(k, facing(f.at + up * ((0.050F * t - 0.006F) * s) + o * (0.0165F * s * std::pow(1.0F - t, 0.8F)), way, unit3(up * std::sin(rise) - o * std::cos(rise))), p);
    }
}
} // namespace dve::vegetation::produce
