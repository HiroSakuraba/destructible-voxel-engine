// The pineapple: some 156 small fruits grown together in a spiral, each with an eye on the skin, a papery bract over it that ends in a dry
// tip, and under it a pit with what is left of the flower. The cut face shows the same eyes: a pit lies where the knife met one.
#include "produce.hpp"

namespace dve::vegetation::produce {
namespace {
constexpr float kMm = 0.001F, kEyeHalf = 0.0094F, kDome = 0.0085F, kDomeUp = 0.0017F; constexpr int kEyes = 156; // as many as let every eye touch six others
struct Eye { int id{}; float x{}, y{}, edge{}; }; // metres from its middle: x round the fruit, y towards the crown; edge: to the border with the next one
float eye_turn(int i) { return std::remainder(static_cast<float>(i) * 2.39996323F, kTurn); }
float eye_up(int i) { return 1.0F - (2.0F * static_cast<float>(i) + 1.0F) / static_cast<float>(kEyes); } // cosine of the angle from the crown
float half_length(float R, const Dials& d) { return R * (0.5F * 0.150F / 0.058F) * d.longer; }
struct Near { float x, y, m; int id; }; struct Around { std::array<Near, 96> all; std::size_t n{}, best{}; };
Around around(float a, float up, float R, float H) {
    Around o; auto& all = o.all; std::size_t n = 0; const float n1 = static_cast<float>(kEyes); const auto wide = [&](float q) { return R * std::pow(std::max(1.0e-4F, 1.0F - q * q), 0.275F); };
    const float here = wide(up); const int mid = static_cast<int>(n1 * (1.0F - up) * 0.5F), reach = std::min(46, static_cast<int>(0.036F * n1 / (2.0F * H)) + 2); std::size_t best = 0;
    for (int i = std::max(0, mid - reach); i <= std::min(kEyes - 1, mid + reach); ++i) {
        const float q = eye_up(i), r = wide(q), dy = (up - q) * H, dr = here - r; Near e; e.id = i; e.x = std::remainder(a - eye_turn(i), kTurn) * std::sqrt(here * r); e.y = std::copysign(std::sqrt(dy * dy + dr * dr), dy); e.m = e.x * e.x + e.y * e.y; if (n > 0 && e.m < all[best].m) best = n; all[n++] = e;
    }
    o.n = n; o.best = best; return o;
}
Eye eye_at(float a, float up, float R, float H) {
    const Around o = around(a, up, R, H); const auto& all = o.all; const std::size_t n = o.n, best = o.best;
    Eye out; out.id = all[best].id; out.x = all[best].x; out.y = all[best].y; out.edge = 1.0F;
    for (std::size_t j = 0; j < n; ++j) if (j != best) { const float dx = all[j].x - out.x, dy = all[j].y - out.y; out.edge = std::min(out.edge, (all[j].m - all[best].m) / (2.0F * std::sqrt(std::max(1.0e-9F, dx * dx + dy * dy)))); }
    return out;
}
float gauss(float x) { return std::exp(-x * x); }
float own(int id, std::uint32_t salt) { return chance(static_cast<std::uint32_t>(id) * 7919U + salt); }
// What lies on a point of the skin: the round dome of an eye, or a bract. The bracts fill what the domes leave free, so each gets the shape of
// a star: two horns beside its own dome, two legs between the domes below, and in the middle the foot of the dry blade.
struct Tile { int id{}; float x{}, y{}, edge{}, q{}, under{}; bool dome{}; }; // edge: metres to the border; q: 0 middle of its own dome..1 rim; under: metres that the upper line of the bract lies above
Tile tile_at(float a, float up, float R, float H, std::uint32_t salt) {
    const Around o = around(a, up, R, H); const auto dome = [&](const Near& e) { const float wide = kDome * (0.95F + 0.10F * own(e.id, salt + 3U)), x = e.x * 0.95F, y = (e.y - kDomeUp) * 1.04F, t = std::atan2(y, x); return std::hypot(x, y) / (wide * (1.0F + 0.030F * std::sin(3.0F * t + 6.0F * own(e.id, salt + 5U)) + 0.020F * std::cos(6.0F * t))); };
    const auto line = [&](const Near& e) { const float u = (e.x + 0.0016F * (own(e.id, salt + 4U) - 0.5F)) / kEyeHalf; return kEyeHalf * (-0.15F + 0.14F * (own(e.id, salt + 6U) - 0.5F) + 0.30F * gauss(u / 0.20F) + 0.46F * std::pow(std::abs(u), 1.9F)) - e.y; };
    std::size_t top = 0, foot = 0; float q = 99.0F, q2 = 99.0F, m = 1.0F, m2 = 1.0F; for (std::size_t i = 0; i < o.n; ++i) { const Near& e = o.all[i]; if (e.m > 0.0016F) continue; const float d = dome(e), s = std::hypot(e.x, e.y + 0.0058F); if (d < q) { q2 = q; q = d; top = i; } else q2 = std::min(q2, d); if (s < m) { m2 = m; m = s; foot = i; } else m2 = std::min(m2, s); }
    Tile t; const auto from = [&](std::size_t i) { const Near& e = o.all[i]; t.id = e.id; t.x = e.x; t.y = e.y; t.under = line(e); }; from(top); t.q = q; if (q < 1.0F && t.under < 0.0F) { t.dome = true; t.edge = std::min(1.0F - q, 0.5F * (q2 - q)) * kDome; return t; }
    if (q >= 1.0F) { from(foot); t.q = dome(o.all[foot]); t.edge = 0.5F * (m2 - m); } else t.edge = 1.0F; const std::size_t mine = q < 1.0F ? top : foot;
    for (std::size_t i = 0; i < o.n; ++i) if (i != mine && o.all[i].m < 0.0016F) t.edge = std::min(t.edge, std::max(0.0F, dome(o.all[i]) - 1.0F) * kDome); return t;
}
float dome_high(float q) { return 1.0F - std::pow(std::clamp(q, 0.0F, 1.0F), 2.6F); }
} // namespace

float pineapple_swell(const Spot& s) {
    const Tile e = tile_at(s.a, s.d.y, s.R, half_length(s.R, *s.dial), s.salt); const float own_dome = 0.0046F * dome_high(e.q); if (e.dome) return s.dial->bumps * own_dome;
    const float u = e.x / kEyeHalf, w = e.y / kEyeHalf, ridge = gauss(u / 0.26F) * soft(-1.15F, 0.10F, w), low = soft(0.0F, 0.0015F, e.edge); return s.dial->bumps * (std::max(own_dome, 0.0019F * low) + low * (0.0007F + 0.0024F * ridge));
}

void pineapple_skin(const Spot& s, Look& l) {
    const Tile e = tile_at(s.a, s.d.y, s.R, half_length(s.R, *s.dial), s.salt); const std::uint32_t salt = s.salt; const float u = e.x / kEyeHalf, w = e.y / kEyeHalf, fine = noise3(s.p * 900.0F, salt + 1U), mid = noise3(s.p * 260.0F, salt + 2U), tone = own(e.id, salt + 7U), key = static_cast<float>(e.id);
    const float ripe = std::clamp(s.one->ripe - 0.22F + 0.55F * (s.v - 0.50F) + 0.40F * (tone - 0.5F) + 0.22F * (mid - 0.5F), 0.0F, 1.0F);
    if (e.dome) { // creased from its middle outwards, combed towards the rim, green long after the rest has turned; wax and cork in the middle
        const float y = w - kDomeUp / kEyeHalf, a = std::atan2(y, u), ca = std::cos(a), sa = std::sin(a), r = e.q, folds = noise3({2.6F * ca, 2.6F * sa, key}, salt + 9U), lines = noise3({12.0F * ca, 12.0F * sa, key + 0.6F * r}, salt + 11U), comb = noise3({24.0F * ca, 24.0F * sa, key + r}, salt + 12U), fold = soft(0.40F, 0.28F, folds) * soft(0.08F, 0.35F, r) * soft(1.02F, 0.80F, r), rim = soft(0.55F, 0.92F, r);
        const float turned = soft(0.30F, 0.85F, ripe + 0.22F * (lines - 0.5F) - 0.16F * rim); l.color = mix(mix(hex(0x38420E), hex(0x6E6A16), 0.25F + 0.75F * mid), mix(hex(0x8C5616), hex(0xB27C26), mid), turned);
        l.color = mix(l.color, hex(0x6E3420), 0.55F * soft(0.58F, 0.80F, noise3(s.p * 210.0F, salt + 13U)) * (0.35F + 0.65F * soft(0.85F, 0.35F, r))); l.color = l.color * (0.87F + 0.16F * std::lerp(lines, comb, rim)) * (1.0F - 0.38F * fold) * (1.0F - 0.30F * soft(0.80F, 1.0F, r));
        l.rough = 0.36F + 0.14F * fine; l.height += 0.00022F * lines + 0.00036F * rim * comb - 0.00095F * fold;
        const float bloom = soft(0.92F, 0.35F, r + 0.50F * (mid - 0.5F)) * soft(0.36F, 0.66F, 0.55F * noise3(s.p * 1700.0F, salt + 15U) + 0.45F * mid); l.color = mix(l.color, mix(hex(0x86664E), hex(0xC4B096), fine), 0.82F * bloom * s.dial->bloom); l.rough = std::lerp(l.rough, 0.72F, bloom);
        const float scar = soft(0.20F, 0.06F, r + 0.10F * (comb - 0.5F)); l.color = mix(l.color, hex(0x4A2C1C), 0.80F * scar); l.height -= 0.0005F * scar;
        l.color = l.color * (1.0F - 0.50F * soft(-0.0016F, 0.0F, e.under)); // the bract throws a little shade
    } else { // dry paper over a fleshy foot; its fibres run together into the blade
        const float to = std::atan2(u, 0.45F - w), strand = noise3({to * 9.0F, w * 1.3F, key}, salt + 17U), thread = noise3({to * 30.0F, w * 2.4F, key}, salt + 19U), out = std::hypot(u, w - 0.08F), turned = soft(0.05F, 0.55F, ripe);
        Float3 paper = mix(hex(0x7A4A2C), hex(0xCB9464), 0.15F + 0.85F * (0.6F * strand + 0.4F * mid)); paper = mix(paper, mix(hex(0x767A1C), hex(0xB8801E), turned), 0.70F * soft(0.75F, 1.20F, out + 0.30F * (strand - 0.5F)));
        paper = mix(paper, hex(0xE8C9A2), 0.80F * std::max(gauss(u / 0.13F) * soft(-0.75F, 0.05F, w), soft(0.42F, 0.10F, out + 0.25F * (thread - 0.5F)))); paper = mix(paper, hex(0x7A4438), 0.42F * soft(0.58F, 0.78F, noise3(s.p * 300.0F, salt + 21U)) * soft(0.15F, 0.45F, out)); paper = mix(paper, hex(0x5E3420), 0.40F * soft(0.60F, 0.74F, noise3(s.p * 1900.0F, salt + 23U)) * soft(0.10F, 0.40F, out));
        l.color = paper * (0.66F + 0.50F * thread) * (1.0F - 0.35F * soft(0.0022F, 0.0004F, e.edge)); l.rough = 0.66F - 0.16F * soft(0.60F, 1.0F, out); l.height += 0.00055F + 0.00034F * strand + 0.00022F * thread;
    }
    const float groove = soft(0.0014F, 0.0003F, e.edge + 0.0003F * (mid - 0.5F)); l.color = mix(l.color, hex(0x2A1A0A), (e.dome ? 0.55F : 0.85F) * groove); l.rough = std::lerp(l.rough, 0.7F, groove); l.height -= 0.0009F * groove; l.color = l.color * (0.90F + 0.20F * fine);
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
        if (std::abs(off) < 0.0050F && luck > 0.32F) { // the pit: withered stamens in a small chamber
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
        const float a = eye_turn(n), up = eye_up(n) - 0.16F * kEyeHalf / 0.075F, v = std::acos(std::clamp(up, -0.999F, 0.999F)) / kPi; const float y = 0.5F * ware.length() * (slab ? up : eye_up(n)); if (slab && std::abs(y) > 0.5F * k.dial.thick / s - 0.0010F) continue; if (across && y < 0.002F) continue; if (k.gone(a) || (k.slice == Slice::Wedge && std::remainder(a, kTurn) > 0.0F) || (k.slice == Slice::Wedge && std::remainder(a, kTurn) < -0.36F * kPi)) continue;
        const Float3 p = ware.place(body, a, v), e = ware.place(body, a + 0.06F, v, false), e0 = ware.place(body, a - 0.06F, v, false), g = ware.place(body, a, std::max(0.0F, v - 0.02F), false), g0 = ware.place(body, a, std::min(1.0F, v + 0.02F), false); Float3 across2 = unit3(e - e0), rise = unit3(g - g0), out = unit3(cross3(across2, rise)); if (dot3(out, {std::cos(a), 0, std::sin(a)}) < 0.0F && std::abs(eye_up(n)) < 0.9F) out = out * -1.0F;
        const float big = 0.65F + 0.75F * own(n, salt + 41U), aside = 0.7F * (own(n, salt + 43U) - 0.5F), old = own(n, salt + 51U), half = (slab ? 0.0035F : 0.0040F) * (0.8F + 0.4F * own(n, salt + 45U)) * s, lift = slab ? 0.10F + 0.75F * own(n, salt + 47U) : 0.30F * own(n, salt + 47U) - 0.22F, back = 1.3F * (own(n, salt + 53U) - 0.42F), key = static_cast<float>(n);
        const Float3 way = unit3(out * (slab ? 0.55F : 0.34F) + rise + across2 * (0.5F * aside)), foot = p - out * (slab ? 0.0010F : 0.0015F) - rise * (slab ? 0.0015F : 0.0009F); const float shade = slab ? 0.40F : 1.0F;
        (void)strap(k, facing(b.at + turn(foot) * s, turn(way), turn(unit3(out - way * dot3(out, way)) * -1.0F)), (slab ? 0.0068F : 0.0128F) * big * s, 0.0005F * s, 0.75F, aside, 12, 14, [&](float v) { return half * (0.62F * std::pow(std::max(0.0F, 1.0F - v), 0.9F) + 0.38F * std::pow(std::max(0.0F, 1.0F - v), 2.6F)); }, [&](float v) { return lift * soft(0.25F, 0.60F, v) - back * soft(0.55F, 1.0F, v); },
            [&](float c, float v, Float3) { const float strand = noise3({4.5F * c, 1.5F * v, key}, salt + 55U); Float3 q = mix(hex(0xA66E42), hex(0xCFA87C), soft(0.05F, 0.35F, v)); q = mix(q, mix(hex(0xDDC4A0), hex(0x7E5636), soft(0.45F, 0.95F, old)), 0.85F * soft(0.35F, 1.0F, v)); return q * (shade * (0.58F + 0.72F * strand)); });
    }
    if (slab || across || k.dial.leaves <= 0.0F) return;
    // The crown: stiff channelled leaves in a spiral, short and bent back below, long in the middle, upright at the heart
    const Float3 up = f.y * -1.0F; const int n = k.tier < 2 ? 60 : k.tier == 2 ? 30 : 14; const float leaves = s * k.d.leafSize * k.dial.leaves;
    for (int j = 0; j < n; ++j) { // broad and cupped, close to the stem at first, then rolled outwards; the lowest are short and withered, the heart stands upright
        const float t = static_cast<float>(j) / static_cast<float>(n), a = static_cast<float>(j) * 2.39996F + k.r(-0.12F, 0.12F); const Float3 o = f.x * std::cos(a) + f.z * std::sin(a); const bool cut = k.slice == Slice::Half || k.slice == Slice::Wedge; if (cut && std::sin(a) > 0.25F) continue;
        const float dry = soft(0.16F, 0.0F, t), heart = soft(0.78F, 1.0F, t), length = std::lerp(0.030F, 0.102F, soft(0.0F, 0.72F, t)) * (1.0F - 0.30F * heart) * leaves * k.r(0.85F, 1.15F), half = (std::lerp(0.0112F, 0.0158F, soft(0.0F, 0.30F, t)) - 0.0058F * soft(0.55F, 1.0F, t)) * s * k.d.leafWidth * k.r(0.92F, 1.08F), taper = std::lerp(0.85F, 1.20F, t);
        const float bend = std::lerp(1.35F, 0.32F, std::pow(t, 0.8F)) * k.r(0.65F, 1.30F), curl = k.r(-0.2F, 2.2F) * (1.0F - 0.75F * heart), tip = k.r(0.84F, 0.97F), wax = k.r(0.5F, 1.0F), tone = k.r(0.86F, 1.12F), key = k.r(0.0F, 90.0F), young = k.r(), rise = std::lerp(1.00F, 0.05F, std::pow(t, 0.80F)); const auto salt2 = static_cast<std::uint32_t>(k.r(0.0F, 60000.0F));
        const auto wide = [&](float v) { return half * std::lerp(0.74F, 1.0F, soft(0.0F, 0.30F, v)) * std::pow(std::max(0.0F, 1.0F - std::pow(std::clamp((v - 0.10F) / 0.90F, 0.0F, 1.0F), 1.65F)), taper); };
        const Float3 way = unit3(up * std::cos(rise) + o * std::sin(rise)); const Frame at = facing(f.at + up * ((0.064F * t - 0.006F) * s) + o * (0.0205F * s * (1.0F - 0.80F * t)), way, unit3(up * std::sin(rise) - o * std::cos(rise)));
        const Line l = strap(k, at, length, 0.0016F * s, std::lerp(1.05F, 0.80F, t), k.r(-0.16F, 0.16F), 30, 34, wide, [&](float v) { return bend * std::pow(v, 1.7F) + curl * soft(0.80F, 1.0F, v); }, [&](float c, float v, Float3 p) {
            const float strand = noise3({9.0F * c, 1.6F * v, key}, salt2), grain = noise3(p * (420.0F / s), salt2 + 1U), patch = clouds3(p * (75.0F / s), salt2 + 2U); Float3 q = mix(mix(hex(0x505E58), hex(0x788A80), strand), hex(0x6A7F4C), 0.45F * young * soft(0.35F, 0.95F, v)); q = mix(q, hex(0xA6B8B0), 0.70F * wax * soft(0.46F, 0.66F, 0.65F * patch + 0.35F * grain) * soft(0.95F, 0.70F, v)); q = mix(q, hex(0x8E9A58), 0.45F * soft(0.22F, 0.0F, v));
            q = mix(q, hex(0x9A6A50), 0.55F * soft(0.86F, 0.99F, std::abs(c))); q = mix(q, mix(hex(0x7A5A44), hex(0xA08A5C), strand), 0.62F * dry); q = mix(q, mix(hex(0x5E4634), hex(0x9C8468), grain), 0.92F * soft(tip - 0.03F, tip + 0.03F, v + 0.05F * (strand - 0.5F))); return q * (tone * (0.84F + 0.30F * strand)); });
        if (k.tier > 0) continue; const int teeth = std::max(6, static_cast<int>(length / (0.0034F * s))); // small red-brown teeth, bent towards the tip
        for (int m = 0; m < teeth; ++m) for (const float side : {-1.0F, 1.0F}) { const float v = 0.05F + 0.86F * (static_cast<float>(m) + 0.5F) / static_cast<float>(teeth), w = wide(v), wrap = std::lerp(1.05F, 0.80F, t); const Float3 y = l.way(v), x = unit3(at.x - y * dot3(at.x, y)), z = cross3(x, y), root = l.at(v) + x * (side * w * std::sin(wrap) / wrap) + z * (w * (1.0F - std::cos(wrap)) / wrap), out = unit3(x * (side * std::cos(wrap)) + z * std::sin(wrap)); const float long_ = 0.00125F * s;
            k.b.tube(kPlainSkin, [&](float q) { return root + (out * (q - 0.2F) + y * (0.6F * q * q)) * long_; }, 0.34F * long_, 0.03F * long_, 4, 2, k.phase, [&](float, float) { return k.paint(hex(0xA4664A), 0.3F); }); }
    }
}
} // namespace dve::vegetation::produce
