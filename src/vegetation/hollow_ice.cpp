// Caves in glaciers and in snow: ways that meltwater cut through ice, and what the ice lets through.
//
// Hardly any light in such a place comes in by the door. It sinks through the ice, which swallows red first and blue last:
// a hand's breadth is white, two metres are turquoise, ten are nearly black. So each point of the skin knows how much ice
// lies between it and the day, and the shader makes light of that (`ShadeIce` in player_foliage_ps.hlsl).
#include "hollow_style.hpp"

namespace dve::vegetation {
using namespace hollow;
namespace {
constexpr IceStyle K[] = {
    // name | crack exit roof thin | cups cup_size flutes sag | bubbles ash cracks scratches fractures inclusions frosted | snow frozen icicles chunks | clear | colour through 3 m of it
    {"ice-tunnel", 0.0F, 0.80F, 6.5F, 0.25F, 1.0F, 1.25F, 0.15F, 0.6F, 0.35F, 0.35F, 0.35F, 0.25F, 0.35F, 0.30F, 0.20F, 0.04F, 0.9F, 0, 3, 1.0F, 0x0C86A0U},
    {"ice-vault", 0.05F, 0.62F, 6.0F, 0.45F, 1.0F, 0.75F, 0.35F, 0.8F, 0.45F, 0.65F, 0.30F, 0.25F, 0.45F, 0.45F, 0.20F, 0.0F, 0.0F, 0, 2, 1.0F, 0x0A83A8U},
    {"ice-slot", 0.92F, 0.75F, 4.2F, 0.45F, 0.85F, 1.3F, 0.10F, 1.3F, 0.50F, 0.75F, 0.55F, 0.45F, 0.55F, 0.60F, 0.30F, 0.0F, 0.0F, 0, 2, 1.0F, 0x0A7E98U},
    {"ice-keyhole", 0.35F, 0.42F, 8.0F, 0.30F, 0.8F, 0.55F, 1.0F, 0.8F, 0.25F, 0.6F, 0.25F, 0.20F, 0.30F, 0.35F, 0.15F, 0.0F, 0.0F, 0, 1, 1.0F, 0x087F88U},
    {"ice-channel", 0.12F, 0.85F, 3.6F, 0.60F, 0.55F, 1.0F, 0.25F, 1.0F, 0.75F, 0.30F, 0.85F, 0.30F, 0.40F, 0.15F, 0.55F, 0.10F, 1.0F, 0, 2, 0.9F, 0x1A90CCU},
    {"ice-pool", 0.45F, 0.80F, 4.5F, 0.85F, 0.7F, 1.1F, 0.25F, 1.2F, 0.55F, 0.55F, 0.60F, 0.40F, 0.65F, 0.35F, 0.25F, 0.0F, 0.0F, 0, 3, 1.0F, 0x1284CCU},
    {"ice-mouth", 0.05F, 1.0F, 3.0F, 0.35F, 0.9F, 1.0F, 0.20F, 0.8F, 0.45F, 0.7F, 0.45F, 0.30F, 0.40F, 0.45F, 0.35F, 0.35F, 0.4F, 26, 4, 0.9F, 0x0C86A8U},
    {"snow-tunnel", 0.0F, 0.85F, 1.1F, 0.30F, 0.9F, 0.8F, 0.0F, 0.6F, 0.30F, 0.10F, 0.0F, 0.00F, 0.00F, 0.05F, 0.00F, 1.0F, 0.0F, 14, 0, 0.12F, 0x4A9ADCU},
    {"snow-room", 0.0F, 0.55F, 1.0F, 0.55F, 0.6F, 1.1F, 0.0F, 0.9F, 0.30F, 0.15F, 0.0F, 0.00F, 0.00F, 0.05F, 0.00F, 1.0F, 0.0F, 0, 0, 0.08F, 0x5AA0DCU},
};
// The square of the distance to the nearest of a crowd of points, longer against the stream: bowls with sharp rims, steep on one side
float cups(Float3 q, std::uint32_t salt, float* rim = nullptr) noexcept { // rim: how far the second nearest is behind
    const Float3 b{q.x - 0.5F, q.y - 0.5F, q.z - 0.5F}; const int x = floor_int(b.x), y = floor_int(b.y), z = floor_int(b.z); float best = 9.0F, next = 9.0F;
    for (int k = 0; k < 8; ++k) {
        const int X = x + (k & 1), Y = y + (k >> 1 & 1), Z = z + (k >> 2); std::uint32_t h = static_cast<std::uint32_t>(X) * 73856093U ^ static_cast<std::uint32_t>(Y) * 19349663U ^ static_cast<std::uint32_t>(Z) * 83492791U ^ salt * 2654435761U; h ^= h >> 15U; h *= 0x9E3779B1U;
        const Float3 d{q.x - static_cast<float>(X) - 0.5F - 0.72F * (kNumbers[h >> 20U] - 0.5F), q.y - static_cast<float>(Y) - 0.5F - 0.72F * (kNumbers[h >> 8U & 4095U] - 0.5F), q.z - static_cast<float>(Z) - 0.5F - 0.72F * (kNumbers[(h >> 14U ^ h) & 4095U] - 0.5F)};
        const float all = d.x * d.x + d.y * d.y + d.z * d.z; const float of = all * (1.0F + 0.60F * d.z); if (of < best) { next = best; best = of; } else next = std::min(next, of);
    }
    if (rim != nullptr) *rim = std::sqrt(next) - std::sqrt(best);
    return best;
}
} // namespace
const IceStyle* ice_style(const std::string& name) { for (const IceStyle& s : K) if (name == s.name) return &s; return nullptr; }

float Hollow::front(float x, float y) const noexcept { // z of the glacier's old face; the way out is towards -z
    return -0.5F * d_.deep - 0.35F * d_.lean * y + 1.3F * d_.rough * (quick_clouds3({0.33F * x, 0.33F * y, 4.0F}, salt_ + 401U) - 0.5F);
}
float Hollow::ice_hole(Float3 p, Float3 q) const noexcept { // q: p on its bent way
    const float s = (p.z + 0.5F * d_.deep) / d_.deep, in = soft(0.0F, 0.38F, s), wander = quick3({0.24F * p.z, 2.0F, 7.0F}, salt_ + 403U) - 0.5F;
    const float half = 0.5F * d_.width * std::lerp(d_.exit, 1.0F, in) * (1.0F + 0.45F * d_.rough * wander), top = d_.tall * std::lerp(0.45F + 0.55F * d_.exit, 1.0F, in) * (1.0F + 0.35F * d_.rough * (quick3({0.21F * p.z, 6.0F, 3.0F}, salt_ + 405U) - 0.5F)), y = std::max(q.y, 0.0F);
    const float swing = d_.sag * (0.30F + 0.70F * d_.crack) * std::min(half, 0.9F) * (std::sin(1.15F * y + 5.0F * quick3({0.35F * p.z, 0.0F, 1.0F}, salt_ + 407U)) + 1.5F * (quick3({0.5F * p.z, 0.75F * y, 5.0F}, salt_ + 409U) - 0.5F));
    const float x = q.x - middle(p.z) - swing;
    // A vault is widest low down; a slot is a crack that water widened at its foot, its walls bulge over each other
    float open = 0.0F;
    if (d_.crack < 0.98F) { const float cy = 0.22F * top, ey = q.y > cy ? (q.y - cy) / (top - cy) : 0.35F * (q.y - cy) / cy, ex = x / half, k = std::sqrt(ex * ex + ey * ey), g = std::sqrt(ex * ex / (half * half) + ey * ey / ((top - cy) * (top - cy))); open = k > 1.0e-3F ? k * (k - 1.0F) / std::max(g, 1.0e-3F) : -std::min(half, top - cy); }
    float slit = open;
    if (d_.crack > 0.02F) { const float t = std::clamp(y / (1.25F * top), 0.0F, 1.0F), wide = half * (0.94F * std::pow(1.0F - t, 1.15F) + 0.05F) * (1.0F + 0.5F * (quick3({0.4F * p.z, 0.9F * y, 9.0F}, salt_ + 411U) - 0.5F)); slit = round_max((std::abs(x) - wide) * 0.85F, q.y - 1.25F * top, 0.4F); }
    float v = std::lerp(open, slit, d_.crack);
    v = round_max(v, p.z - (0.42F * d_.deep), 1.0F);
    if (d_.skylight > 0.0F) { // a shaft that a stream fell down
        const float zs = 0.02F * d_.deep, turn = std::atan2(p.z - zs, p.x - middle(zs)), wide = 0.24F * d_.width * d_.skylight * (0.75F + 0.5F * quick3({1.4F * std::cos(turn), 1.4F * std::sin(turn), 0.5F * p.y}, salt_ + 413U)), dx = p.x - middle(zs) - 0.3F * std::sin(0.7F * p.y), dz = p.z - zs; v = round_min(v, std::max(std::sqrt(dx * dx + dz * dz) - wide, 0.5F * top - p.y), 0.5F);
    }
    v = round_min(v, (p.z - front(p.x, p.y)) * 0.9F, 0.55F);
    if (style_->sill > 0.0F) v = std::min(v, (d_.hill * (1.0F - 0.25F * std::pow(2.0F * std::abs(p.x) / d_.cliff, 2.0F)) + 0.10F * (p.z + 0.5F * d_.deep) + 1.2F * (quick_clouds3({0.3F * p.x, 2.0F, 0.3F * p.z}, salt_ + 415U) - 0.5F) - p.y) * 0.9F); // seen from outside: it ends above
    return v;
}
Float3 Hollow::bent_ice(Float3 p) const noexcept { // the grain of the ice wanders, so that no two bowls are alike
    const Float3 q = p * 0.42F, m = p * 1.15F; return {p.x + 1.15F * (quick3(q, salt_ + 421U) - 0.5F) + 0.42F * (quick3(m, salt_ + 422U) - 0.5F), p.y + 1.15F * (quick3(q, salt_ + 423U) - 0.5F) + 0.42F * (quick3(m, salt_ + 424U) - 0.5F), p.z + 0.45F * p.y + 1.15F * (quick3(q, salt_ + 425U) - 0.5F) + 0.42F * (quick3(m, salt_ + 426U) - 0.5F)};
}
float Hollow::rims(Float3 p) const noexcept { // the edges between two bowls; the same places as in ice_worn
    const float size = d_.cupSize; const Float3 bent = bent_ice(p); float a = 1.0F, b = 1.0F, c = 1.0F;
    (void)cups({bent.x / (1.30F * size), bent.y / (1.05F * size), bent.z / (0.80F * size)}, salt_ + 429U, &a); (void)cups({bent.x / (0.62F * size), bent.y / (0.46F * size), bent.z / (0.33F * size)}, salt_ + 431U, &b); if (d_.ribs > 0.3F) (void)cups({bent.x / 0.60F, (p.y - 0.5F * p.z + 0.25F * (bent.z - p.z)) / 0.72F, (p.z + 0.35F * (bent.z - p.z) + 0.16F * std::sin(1.9F * p.y + 0.6F * p.z)) / 0.21F}, salt_ + 435U, &c);
    return std::max({soft(0.045F, 0.006F, a * size) * std::min(1.0F, 1.2F * d_.cups), 0.5F * soft(0.022F, 0.004F, b * 0.45F * size) * std::min(1.0F, d_.cups), soft(0.10F, 0.03F, c) * std::min(1.0F, d_.ribs)});
}
float Hollow::ice_worn(Float3 p) const noexcept {
    const float size = d_.cupSize; const Float3 bent = bent_ice(p);
    const float where = soft(0.30F, 0.60F, quick_clouds3(p * 0.33F, salt_ + 427U)), wide = cups({bent.x / (1.30F * size), bent.y / (1.05F * size), bent.z / (0.80F * size)}, salt_ + 429U), small = d_.cups > 0.0F ? cups({bent.x / (0.62F * size), bent.y / (0.46F * size), bent.z / (0.33F * size)}, salt_ + 431U) : 0.0F;
    float out = d_.cups * size * ((0.20F + 0.42F * where) * (wide - 0.22F) + (0.06F + 0.13F * soft(0.62F, 0.35F, quick_clouds3(p * 0.45F, salt_ + 433U))) * soft(2.0F, 1.1F, size) * (small - 0.22F));
    if (d_.ribs > 0.0F) { // drawn-out bowls one behind the other, thickest beside the way out
        const float by = soft(0.95F, 0.30F, (p.z + 0.5F * d_.deep) / d_.deep) * soft(0.90F * d_.tall, 0.50F * d_.tall, p.y), f = cups({bent.x / 0.60F, (p.y - 0.5F * p.z + 0.25F * (bent.z - p.z)) / 0.72F, (p.z + 0.35F * (bent.z - p.z) + 0.16F * std::sin(1.9F * p.y + 0.6F * p.z)) / 0.21F}, salt_ + 435U); out += d_.ribs * by * 0.34F * (f - 0.22F);
    }
    return out + d_.rough * (0.55F * (quick_clouds3(p * 0.42F, salt_ + 437U) - 0.5F) + 0.05F * (quick3(p * 2.3F, salt_ + 439U) - 0.5F));
}
float Hollow::frost(float x, float z) const noexcept { // where the floor is frozen meltwater
    if (d_.frozen <= 0.0F) return 0.0F; const float off = std::abs(x - middle(z) - 0.9F * (quick3({0.4F * z, 1.0F, 0.0F}, salt_ + 441U) - 0.5F)) / (0.5F * d_.width); const float all = 0.75F * std::pow(d_.frozen, 16.0F); return soft(0.30F + 0.30F * d_.frozen + all, 0.12F + 0.30F * d_.frozen + all, off + 0.35F * (quick_clouds3({0.8F * x, 1.0F, 0.8F * z}, salt_ + 443U) - 0.5F));
}
float Hollow::over(Float3 p, Float3 n) const noexcept { // metres of ice on the lightest way out
    const float thin = d_.thin * soft(0.58F - 0.16F * d_.thin, 0.74F - 0.12F * d_.thin, quick_clouds3({0.23F * p.x, 0.16F * p.y, 0.23F * p.z}, salt_ + 451U)), up = std::max(0.10F, d_.roof * (0.45F + 1.1F * quick_clouds3({0.20F * p.x, 3.0F, 0.20F * p.z}, salt_ + 453U)) * (1.0F - 0.90F * thin) + 0.55F * std::max(0.0F, d_.tall - p.y) * (1.0F - 0.5F * thin)), ahead = std::max(0.15F, 0.9F * (p.z - front(p.x, p.y)) + 0.25F);
    float far = 1.0F / (1.0F / up + 1.0F / ahead); far *= 1.0F + 0.35F * (1.0F - std::abs(n.y)) + 1.1F * std::max(0.0F, n.y); far *= 0.25F + 1.6F * (0.65F * soft(0.25F, 0.75F, quick_clouds3(p * 0.30F, salt_ + 455U)) + 0.35F * quick_clouds3(p * 0.9F, salt_ + 457U));
    const float lip = std::max(std::clamp(-air(p - n * 0.24F) / 0.24F, 0.0F, 1.0F), soft(0.40F, 0.12F, p.y - ground(p.x, p.z))); return far * std::lerp(0.30F, 1.0F, lip); // rims between two bowls are lit from both sides
}
Hollow::Paint Hollow::paint_ice(Float3 p, Float3 n, float open) const noexcept {
    const float big = quick_clouds3(p * 0.8F, salt_ + 461U), mid = quick_clouds3(p * 3.1F, salt_ + 463U), fine = quick_clouds3(p * 11.0F, salt_ + 465U), low = p.y - ground(p.x, p.z), frozen = frost(p.x, p.z), outside = soft(0.4F, -0.4F, p.z - front(p.x, p.y)); Paint o; const bool bottom = low < 0.07F && n.y > 0.45F;
    const float drift = d_.snow > 0.0F ? soft(0.52F - 0.42F * d_.snow, 0.76F - 0.42F * d_.snow, 0.55F * big + 0.45F * mid + 0.35F * std::max(outside, soft(0.35F * d_.deep, 0.0F, p.z + 0.5F * d_.deep) * 0.5F)) * soft(0.35F, 0.65F, n.y) : 0.0F; const bool all = d_.clear < 0.5F; // a cave dug in snow is snow on every side
    if (bottom && frozen < 0.5F && drift < 0.5F && !(all && d_.snow > 0.6F)) { // black sand and stones that the ice carried
        o.color = mix(d_.dirt, d_.rock2, 0.35F * mid) * (0.55F + 0.55F * mid + 0.45F * fine); if (d_.stream > 0.0F) o.color = mix(o.color, o.color * 0.5F, soft(0.12F, 0.0F, p.y)); o.part = 2U; return o;
    }
    const Float3 gone{-std::log(std::max(d_.ice.x, 0.004F)) / 3.0F, -std::log(std::max(d_.ice.y, 0.004F)) / 3.0F, -std::log(std::max(d_.ice.z, 0.004F)) / 3.0F}; float far = over(p, n), clear = d_.clear, dark = 0.0F, white = 0.0F;
    if (bottom && frozen >= 0.5F) { far = 0.35F * far + 0.9F; clear *= 0.80F - 0.35F * soft(0.35F, 0.70F, 0.6F * big + 0.4F * mid); white = 0.20F + 0.60F * soft(0.35F, 0.70F, 0.5F * big + 0.3F * mid + 0.2F * fine); }
    // Ash of old eruptions lies in the ice in sheets, bent by its flow; cracks that froze shut are white
    const float sheet = 0.55F * p.y + 0.22F * p.x - 0.16F * p.z + 1.5F * quick_clouds3(p * 0.28F, salt_ + 467U), line = sheet * 1.7F; const int bed = floor_int(line); const float at = line - static_cast<float>(bed), thick = 0.05F + 0.30F * std::pow(hash(salt_ + 469U, bed), 3.0F); if (hash(salt_ + 471U, bed) < 0.75F) dark = soft(thick, 0.3F * thick, std::abs(at - 0.5F) + 0.10F * (mid - 0.5F)) * soft(0.36F, 0.60F, 0.6F * big + 0.4F * fine);
    { const Float3 along{0.8F * p.x + 0.3F * p.y, 7.0F * sheet, 0.8F * p.z}; dark = std::max(0.85F * dark, 0.75F * soft(0.52F, 0.78F, 0.55F * quick_clouds3(along, salt_ + 473U) + 0.45F * quick_clouds3(along * 2.9F, salt_ + 474U)) * soft(0.40F, 0.62F, big)) * d_.ash; }
    const int splits = 4 + static_cast<int>(10.0F * std::max(0.0F, d_.cracks - 0.5F)), planes = 6 + static_cast<int>(10.0F * std::max(0.0F, d_.fractures - 0.5F)); if (d_.cracks > 0.0F) for (int i = 0; i < splits; ++i) { const float a = kTurn * hash(salt_ + 475U, i), tilt = hash(salt_ + 477U, i) - 0.5F; const float t = (0.42F * (std::cos(a) * p.x + std::sin(a) * p.z) + 0.55F * tilt * p.y) + 0.16F * quick3(p * 0.7F, salt_ + 479U) + 7.0F * hash(salt_ + 481U, i), off = std::abs(t - std::floor(t) - 0.5F); white = std::max(white, soft(0.004F + 0.022F * mid * mid, 0.001F, off) * (0.35F + 0.65F * fine) * soft(0.45F, 0.55F, quick_clouds3(p * 0.5F, salt_ + 483U + static_cast<std::uint32_t>(i))) * std::min(1.0F, 1.4F * d_.cracks)); }
    const float milk = d_.bubbles * soft(0.50F - 0.25F * d_.bubbles, 0.76F - 0.20F * d_.bubbles, 0.7F * quick_clouds3(p * 0.9F, salt_ + 491U) + 0.3F * mid); white = std::max(white, 0.8F * milk);
    float sheen = 0.0F, rime = 0.0F;
    if (d_.fractures > 0.0F && !all) for (int i = 0; i < planes; ++i) { // planes on which the ice once split: a bright line where they reach the skin, and a pale veil behind it on one side
        if (hash(salt_ + 511U, i) > 0.35F + 0.65F * d_.fractures) continue; const Float3 m = unit3({hash(salt_ + 513U, i) - 0.5F, 0.9F * (hash(salt_ + 515U, i) - 0.5F), hash(salt_ + 517U, i) - 0.5F}); const std::uint32_t own = salt_ + 519U + 3U * static_cast<std::uint32_t>(i);
        const float t = (0.36F + 0.3F * hash(salt_ + 521U, i)) * dot3(m, p) + 0.20F * quick3(p * 0.8F, own) + 0.05F * quick3(p * 3.7F, own + 1U), at = t - std::floor(t), on = soft(0.50F, 0.57F, quick_clouds3(p * 0.62F, own + 2U)); if (on <= 0.0F) continue;
        sheen = std::max(sheen, on * std::max(0.62F * soft(0.019F, 0.001F, std::min(at, 1.0F - at)), 0.24F * std::pow(1.0F - at, 7.0F) * (0.55F + 0.9F * mid)));
    }
    if (d_.frosted > 0.0F && !all) rime = soft(0.66F - 0.24F * d_.frosted, 0.76F - 0.20F * d_.frosted, 0.62F * quick_clouds3(p * 0.75F, salt_ + 541U) + 0.22F * mid + 0.16F * fine + 0.06F * n.y) * std::min(1.0F, 0.45F + d_.frosted); // breath and drip froze on: dull, white, no longer clear
    if (d_.inclusions > 0.0F && !all) { // stones and clods that the glacier swallowed; the small ones are in the map
        const Float3 q = p * 2.6F; const int X = floor_int(q.x), Y = floor_int(q.y), Z = floor_int(q.z); const auto cell = [&](std::uint32_t s) { return hash(s + static_cast<std::uint32_t>(X) * 7919U + static_cast<std::uint32_t>(Y) * 104729U, Z); };
        if (cell(salt_ + 543U) < 0.11F * d_.inclusions * soft(0.40F, 0.62F, big) * 2.0F) { const float R = 0.05F + 0.17F * std::pow(cell(salt_ + 545U), 3.0F); const Float3 c{static_cast<float>(X) + 0.33F + 0.34F * cell(salt_ + 547U), static_cast<float>(Y) + 0.33F + 0.34F * cell(salt_ + 549U), static_cast<float>(Z) + 0.33F + 0.34F * cell(salt_ + 551U)}; dark = std::max(dark, soft(R, 0.65F * R, length3(q - c) + 0.35F * R * (fine - 0.5F))); }
    }
    white = std::max({white, 0.85F * sheen, 0.70F * rime * (0.65F + 0.7F * fine)}); clear *= 1.0F - 0.72F * rime; const float pale = all ? 0.0F : std::min(0.9F, std::max({0.95F * rime * (0.65F + 0.6F * fine), 0.62F * milk, 0.80F * sheen})); // air scatters the light back before the ice can tint it
    const bool lies = drift > 0.5F && !all; if (lies || all) { if (lies) far = 1.5F; clear = std::min(clear, all ? d_.clear : std::lerp(clear, 0.05F, soft(0.45F, 0.85F, drift))); dark *= all ? 0.5F : 0.15F; }
    // Light sinks in from above and from the way out: a bowl is bright on the side that looks along with it
    const Float3 flow = unit3({0.0F, -1.0F, std::min(1.6F, 1.2F * d_.roof / std::max(1.0F, p.z - front(p.x, p.y)))}); const float facing = std::lerp(0.28F, 1.35F, soft(-0.75F, 1.05F, dot3(n, flow)));
    if (!lies) { const float rim = rims(p) * soft(0.46F, 0.68F, 0.75F * quick_clouds3(p * 0.9F, salt_ + 495U) + 0.25F * mid) * (0.12F + 0.88F * soft(-0.15F, 0.55F, -n.z - 0.4F * n.y)) * (1.0F - dark); far *= 1.0F - 0.75F * rim; white = std::max(white, 0.35F * rim); }
    if (!all) { const float rind = soft(0.8F, -0.3F, p.z - front(p.x, p.y)); white = std::max(white, rind * (0.55F + 0.5F * (mid - 0.5F) + 0.3F * (fine - 0.5F))); clear *= 1.0F - 0.50F * rind; dark *= 1.0F - 0.6F * rind; } // sun and rain rot the outer skin to white crumbs
    if (!all && !bottom) { const float silt = d_.ash * soft(0.30F, -0.10F, 0.20F * low + 0.7F * (0.6F * big + 0.4F * mid) - 0.36F); clear *= 1.0F - 0.40F * silt; far *= 1.0F + 0.8F * silt; dark = std::max(dark, 0.95F * silt * (0.6F + 0.6F * fine) * soft(-0.4F, 0.8F, p.z - front(p.x, p.y))); } // flour of rock frozen into the foot of the wall
    far *= 1.0F - 0.25F * white; const float whole = 0.085F * d_.glow * (0.80F + 0.40F * mid) * std::exp(-0.30F * far) * (lies ? 0.12F : 1.0F) * facing * (1.0F + 0.35F * white + 0.55F * sheen + 1.5F * pale) * (1.0F - 0.90F * dark);
    const float hue = 5.5F * (1.0F - std::exp(-far / 5.5F)) * (1.0F - 0.75F * pale); // very thick ice is dark, not ever bluer
    o.color = Float3{std::exp(-gone.x * hue), std::exp(-gone.y * hue), std::exp(-gone.z * hue)} * (whole * soft(-0.02F, 0.16F, lies || bottom ? 1.0F : low)); o.ice = std::clamp(clear * (1.0F - 0.45F * white) * (1.0F - 0.25F * dark), 0.07F, 1.0F); o.part = all || (drift > 0.80F && bottom) ? 3U : 1U; (void)open; return o;
}
std::uint32_t Hollow::ice_code(float shade, float clear, const RoomLight::Seen& s) noexcept { // light; how clear and how much sky; which way that sky is
    const Float3 to = s.part > 1.0e-3F ? unit3(s.way) : Float3{0, 0.2F, -1}; const auto four = [](float v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0F, 1.0F) * 15.0F + 0.5F); };
    return byte_of(shade) | (clear > 0.0F ? std::max(1U, four(clear)) << 4U | four(std::sqrt(s.part)) : 0U) << 8U | byte_of(0.5F + 0.5F * to.x) << 16U | byte_of(0.5F + 0.5F * to.y) << 24U;
}
} // namespace dve::vegetation
