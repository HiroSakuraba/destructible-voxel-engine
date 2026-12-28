// The kiwi: brown-green skin under curled golden hairs, a dry tuft at the flower end, and inside it a pale core with some forty narrow
// chambers round it. Each chamber is dark, clear jelly with its seeds in a row; the walls between them run on as pale rays.
#include "produce.hpp"

namespace dve::vegetation::produce {
namespace {
constexpr int kLanes = 38;
float lane_of(int id, int side, std::uint32_t salt) { return chance(static_cast<std::uint32_t>(id + 64) * 7919U + static_cast<std::uint32_t>(side) * 104729U + salt); }
} // namespace

void kiwi_skin(const Spot& s, Look& l) {
    const float mm = 1000.0F, fine = noise3(s.p * 2600.0F, s.salt + 1U), broad = clouds3(s.p * 70.0F, s.salt + 3U), r = std::sin(kPi * s.v); const float ripe = std::clamp(s.one->ripe, 0.0F, 1.2F);
    // Olive skin, browner towards the ends, with rust where every hair stands or stood
    Float3 c = mix(hex(0x75623A), hex(0x875C32), std::clamp(0.10F + 0.55F * broad + 0.45F * soft(0.75F, 0.25F, r) + 0.25F * (ripe - 0.75F), 0.0F, 1.0F)); c = c * (0.84F + 0.26F * fine);
    const Cell3 root = cells3({s.p.x * mm / 0.62F, s.p.y * mm / 0.95F, s.p.z * mm / 0.62F}, s.salt + 5U, 0.95F); const float dot = soft(0.40F, 0.18F, root.first) * soft(0.20F, 0.45F, root.code + 0.4F * broad); c = mix(c, hex(0x6E3517), 0.75F * dot);
    const float scuff = soft(0.60F, 0.82F, clouds3(s.p * 190.0F, s.salt + 7U)); c = mix(c, hex(0x8E7246), 0.35F * scuff); l.height += 0.00010F * dot + 0.00004F * fine; l.rough = 0.50F + 0.10F * fine + 0.12F * dot;
    // The two ends: a corky button where the stalk was, a dark scar under the tuft of the flower
    const bool stalk = s.v < 0.5F; const float ring = stalk ? soft(0.17F, 0.14F, r) : soft(0.15F, 0.09F, r); if (stalk) { const float round = std::clamp(0.30F + 0.25F * std::cos(r * 95.0F + 2.0F * broad) + 0.8F * (noise3(s.p * 900.0F, s.salt + 9U) - 0.5F) + 0.3F * soft(0.05F, 0.02F, r), 0.0F, 1.0F); c = mix(c, mix(hex(0x3E2A18), hex(0x8E6E42), round), 0.90F * ring); l.height += 0.0009F * ring * (0.3F + 0.7F * round); } else c = mix(c, hex(0x2E2014), 0.92F * ring);
    l.rough = std::lerp(l.rough, 0.92F, ring); l.color = c;
}

void kiwi_inside(const Cut& c, Look& l) {
    const Dials& d = *c.dial; const std::uint32_t salt = c.salt; const float mm = 1000.0F; const Float3 here{c.x * c.R, c.across ? c.y * c.R : c.y * 0.064F * d.longer, 0.0F};
    // Where on the ring of chambers: across it is an angle; along, the chambers stand in a row beside the core and turn round its ends
    float lane = 0.0F, r = c.r, wide = 0.0F, edge = 0.0F; int side = 0; const float shape = 6.2832F * chance(salt + 71U);
    if (c.across) {
        const float bent = c.a + 0.05F * std::sin(3.0F * c.a + shape); lane = (bent / kTurn + 1.0F) * static_cast<float>(kLanes); wide = kTurn * std::max(0.05F, r) * c.R / static_cast<float>(kLanes);
        edge = 0.215F + 0.040F * std::cos(2.0F * (c.a - shape)) + 0.018F * std::cos(3.0F * c.a + 1.7F * shape) + 0.010F * std::cos(5.0F * c.a + 2.9F * shape); lane = std::fmod(lane, static_cast<float>(kLanes));
    } else {
        const float y = (c.y - 0.5F) * 0.064F * d.longer / c.R, run = 0.62F * d.longer, over = std::max(0.0F, std::abs(y) - run), pitch = 0.115F; r = std::hypot(c.x, over); side = c.x > 0.0F ? 1 : 2; const float turn = std::atan2(over, std::abs(c.x)); lane = (std::copysign(std::min(std::abs(y), run) + 0.36F * turn, y)) / pitch; wide = (over > 0.0F ? std::lerp(1.0F, std::max(0.15F, r / 0.36F), std::min(1.0F, 4.0F * over)) : 1.0F) * pitch * c.R;
        edge = 0.150F + 0.020F * std::sin(y * 7.0F + shape); r *= std::lerp(1.0F, 0.88F, soft(0.0F, 0.3F, over)); }
    const int id = static_cast<int>(std::floor(lane)); const float own = lane_of(id, side, salt + 1U), t = lane - static_cast<float>(id) - 0.5F + 0.10F * (own - 0.5F), out = r - 0.85F * (edge - 0.215F), across2 = std::abs(t) * wide; // metres beside the middle of the chamber
    const float grains = noise3(here * 1500.0F, salt + 3U), cloud = clouds3(here * 130.0F, salt + 5U), streak = noise3({lane * 2.3F, out * 5.0F, 0.5F}, salt + 7U), fine = noise3({lane * 7.0F, out * 14.0F, 1.5F}, salt + 9U);
    // Flesh: bright green, grainy, darker under the skin
    const Float3 green = d.ownFlesh ? d.flesh : hex(0x8FAE22), light = mix(green, hex(0xE2EBA6), 0.55F), dark = mix(green, hex(0x2C440A), 0.72F);
    l.color = mix(green, light, std::clamp(0.10F + 0.55F * (streak - 0.35F) * soft(0.95F, 0.60F, out) + 0.30F * (cloud - 0.5F), 0.0F, 1.0F)); l.color = l.color * (0.90F + 0.18F * grains); l.color = mix(l.color, mix(green, hex(0x6E8C1E), 0.7F), 0.55F * soft(0.0032F, 0.0008F, c.rim));
    Float3 pass = mix(Float3{0.74F, 0.85F, 0.20F}, Float3{0.80F, 0.90F, 0.32F}, std::clamp(0.5F * soft(0.60F, 0.95F, out) + 0.8F * (streak - 0.4F), 0.0F, 1.0F)); float clear = 0.54F + 0.09F * (streak - 0.5F) + 0.06F * (grains - 0.5F); l.rough = 0.20F + 0.10F * fine; l.height = 0.00006F * (grains - 0.5F) + 0.00005F * fine;
    const Cell3 fleck = cells3(here * (mm / 0.95F), salt + 11U, 0.95F); const float speck = soft(0.26F, 0.12F, fleck.first) * soft(0.62F, 0.72F, fleck.code) * soft(edge + 0.10F, edge + 0.25F, r); l.color = mix(l.color, hex(0xE8EFC0), 0.45F * speck); // pale crystals in it
    // The chambers: widest where the seeds sit, running out to a point
    const float far = 0.56F + 0.16F * lane_of(id, side, salt + 13U), near = edge + 0.015F, q = std::clamp((r - near) / std::max(0.05F, far - near), 0.0F, 1.0F), fill = 0.49F * std::pow(std::max(0.0F, std::sin(kPi * std::pow(q, 0.62F))), 0.55F), in = r > near && r < far ? soft(fill + 0.03F, fill - 0.20F, std::abs(t)) : 0.0F;
    l.color = mix(l.color, mix(dark, hex(0x34460F), 0.5F * soft(0.60F, 0.35F, out)), in * std::lerp(0.98F, 0.22F, q)); pass = mix(pass, Float3{0.76F, 0.80F, 0.11F}, 0.75F * in); clear = std::lerp(clear, 0.42F, 0.8F * in * (1.0F - 0.6F * q)); l.rough -= 0.07F * in; l.height -= 0.00004F * in;
    const float wall = soft(std::min(0.40F, fill), 0.50F, std::abs(t)) * soft(edge - 0.01F, edge + 0.05F, r) * soft(0.70F, 0.42F, out); l.color = mix(l.color, hex(0xD4DE98), 0.62F * wall); pass = mix(pass, Float3{0.90F, 0.80F, 0.15F}, 0.75F * soft(0.60F, 0.36F, out) * soft(edge - 0.02F, edge + 0.04F, r)); l.height += 0.00004F * wall;
    // The core
    const float soft1 = edge + 0.030F * (fine - 0.5F) + 0.018F * (streak - 0.5F), core = soft(soft1 + 0.022F, soft1 - 0.022F, r); l.color = mix(l.color, mix(hex(0xEDEBC4), hex(0xF6F3DC), 0.6F * grains + 0.4F * soft(edge, 0.0F, r)), core); pass = mix(pass, Float3{0.86F, 0.81F, 0.27F}, core); clear = std::lerp(clear, 0.50F, core); l.rough = std::lerp(l.rough, 0.30F, core); l.height *= 1.0F - 0.7F * core;
    // Seeds: black drops that point at the core, one or two in a chamber; some lie deeper and only shimmer through
    for (int j = 0; j < 3; ++j) {
        const std::uint32_t k = salt + 17U + static_cast<std::uint32_t>(j) * 31U; if (lane_of(id, side, k) > (j == 0 ? 0.92F : j == 1 ? 0.74F : 0.42F)) continue; const float at = 0.355F + 0.062F * static_cast<float>(j) + 0.045F * lane_of(id, side, k + 1U), size = 0.88F + 0.26F * lane_of(id, side, k + 2U), lean = 0.35F * (lane_of(id, side, k + 3U) - 0.5F); const bool deep = lane_of(id, side, k + 4U) < 0.34F;
        const float a = (out - at) * c.R, b = t * wide - 0.12F * wide * (lane_of(id, side, k + 5U) - 0.5F), p = (a * std::cos(lean) + b * std::sin(lean)) / (0.00106F * size), w = (b * std::cos(lean) - a * std::sin(lean)) / (0.00060F * size); const float body = p * p + w * w * (1.0F + 0.45F * std::max(0.0F, -p)) / std::max(0.35F, 1.0F + 0.22F * p); // blunt outside, pointed inside
        if (deep) { const float ghost = soft(1.7F, 0.35F, body); l.color = mix(l.color, hex(0x3C4522), 0.62F * ghost); clear *= 1.0F - 0.62F * ghost; continue; }
        const float halo = soft(2.3F, 1.05F, body); l.color = mix(l.color, mix(dark, hex(0x2E3A12), 0.5F), 0.40F * halo); clear *= 1.0F - 0.22F * halo; const float seed = soft(1.06F, 0.90F, body); if (seed <= 0.0F) continue;
        const float pits = noise3(here * 5200.0F, k + 7U); l.color = mix(l.color, mix(hex(0x120B09), hex(0x3A1C16), 0.55F * pits + 0.35F * soft(0.6F, 0.0F, body)), seed); l.height += seed * (0.00042F * std::sqrt(std::max(0.0F, 1.0F - body)) + 0.00002F * pits); l.rough = std::lerp(l.rough, 0.16F + 0.12F * pits, seed); pass = mix(pass, Float3{0.25F, 0.08F, 0.03F}, seed); clear = std::lerp(clear, 0.03F, seed); }
    const float thread = soft(0.00016F, 0.00004F, across2) * soft(edge, edge + 0.02F, r) * soft(0.36F, 0.31F, out); l.color = mix(l.color, hex(0xC9C882), 0.55F * thread); // the stalk of the seed
    const float skin = soft(0.00055F, 0.0002F, c.rim); pass = mix(pass, Float3{0.36F, 0.24F, 0.11F}, skin); clear = std::lerp(clear, 0.12F, skin); l.pass = pass; l.clear = std::clamp(clear, 0.02F, 1.0F);
}

void kiwi_trim(Kit& k, const Frame&, int i, float s) { // what is left of the flower: dry sepals at the stalk, a dark tuft at the other end
    if (k.tier > 1 || k.slice == Slice::Slice) return; const Ware& ware = *k.ware; const int body = k.slice == Slice::Whole ? i : 4 + i % 2; const Frame& b = k.whole; const auto turn = [&](Float3 t) { return b.x * t.x + b.y * t.y + b.z * t.z; }; const std::uint32_t salt = ware.one(body).salt;
    const float limber = k.limber; k.limber = 0.0F; for (int n = 0; n < 34; ++n) {
        const bool stalk = n < 7; if (stalk == false && k.slice == Slice::Across) continue; const auto luck = [&](std::uint32_t q) { return chance(salt + 401U + static_cast<std::uint32_t>(n) * 17U + q); }; const float a = static_cast<float>(n) * 2.39996F, v = stalk ? 0.052F : 1.0F - 0.006F - 0.034F * luck(1U); if (k.gone(a) || (k.slice == Slice::Wedge && (std::remainder(a, kTurn) > 0.0F || std::remainder(a, kTurn) < -0.36F * kPi))) continue;
        const Float3 p = ware.place(body, a, v), o{std::cos(a), 0.0F, std::sin(a)}, end{0.0F, stalk ? -1.0F : 1.0F, 0.0F}; Flesh t; t.length = (stalk ? 0.0017F : 0.0034F) * (0.6F + 0.8F * luck(2U)) * s; t.width = (stalk ? 0.0013F : 0.0009F) * (0.7F + 0.6F * luck(3U)) * s; t.thick = 0.00012F * s; t.channel = 0.7F; t.bend = (stalk ? 1.6F : 2.4F) * (luck(4U) - 0.35F); t.taper = 0.9F; t.low = mix(hex(0x3A2718), hex(0x6B4A2C), luck(5U)); t.high = mix(hex(0x1E140C), hex(0x5A3E26), luck(6U)); t.detail = 0.3F; t.light = 0.2F;
        const float spread = stalk ? 0.95F : 0.25F + 1.1F * luck(7U); const Float3 way = unit3(end * std::cos(spread) + o * std::sin(spread) + Float3{luck(8U) - 0.5F, 0.0F, luck(9U) - 0.5F} * 0.5F), up = unit3(o - way * dot3(o, way)); flesh(k, facing(b.at + turn(p - end * 0.0003F) * s, turn(way), turn(up)), t); }
    k.limber = limber;
}
} // namespace dve::vegetation::produce
