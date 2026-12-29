// desert:dragon-fruit-plant: a climbing cactus on its post. Old stems, grey with cork, hold on to the concrete; from the top a fountain of long
// stems with three thin wings bends over and hangs down, and the fruits sit near their ends. `variety` says which dragonfruit it bears.
#include "produce.hpp"

namespace dve::vegetation {
using namespace flowers;
using namespace parts;
namespace {
using parts::kPi;
constexpr float kStep = 0.043F, kSteps = 38.0F; // from thorn to thorn along a wing; how many of them the picture is long

// The skin: four strips side by side. u runs from the hollow between two wings (0) to the edge of a wing (1), v along the stem
PlantMaterial stem_skin(std::uint32_t texels, std::uint32_t salt) {
    return paint_material(texels, 0.006F, [&](float u, float v) {
        const int strip = std::min(3, static_cast<int>(u * 4.0F)); const float e = std::clamp((u * 4.0F - static_cast<float>(strip) - 0.04F) / 0.92F, 0.0F, 1.0F), key = static_cast<float>(strip) * 9.1F; const Float3 p{e * 0.034F, v * kStep * kSteps, key}; SurfaceTexel t; t.metal = 0.85F;
        const float cloud = clouds3(p * 14.0F, salt), patch = clouds3(p * 55.0F, salt + 1U), fine = noise3(p * 1100.0F, salt + 2U), grain = noise3({p.x * 260.0F, p.y * 60.0F, key}, salt + 3U);
        if (strip == 3) { // weathered concrete: pale, with holes, sand and dark runs of water
            const Float3 q{e * 0.20F, v * 1.4F, key}; const float sand = noise3(q * 900.0F, salt + 4U), big = clouds3(q * 9.0F, salt + 5U), run = noise3({q.x * 60.0F, q.y * 3.0F, key}, salt + 6U), hole = soft(0.86F, 0.92F, noise3(q * 230.0F, salt + 7U)); t.color = mix(hex(0x8E8A80), hex(0xB9B4A8), 0.6F * big + 0.4F * sand); t.color = mix(t.color, hex(0x5E5A50), 0.5F * soft(0.55F, 0.80F, run)); t.color = mix(t.color, hex(0x7E8468), 0.35F * soft(0.55F, 0.75F, patch)); t.color = t.color * (1.0F - 0.45F * hole); t.height = 0.0012F * big + 0.0004F * sand - 0.0014F * hole; t.roughness = 0.90F; return t; }
        const float at = v * kSteps, to = std::abs(at - std::floor(at) - 0.5F) * 2.0F * 0.5F * kStep, d = std::hypot((1.0F - e) * 0.034F, 0.5F * kStep - to); // d: metres to the nearest thorn cushion
        const Float3 low = strip == 0 ? hex(0x2E5A20) : strip == 1 ? hex(0x7E9430) : hex(0x5E6A3C), high = strip == 0 ? hex(0x6C8E2A) : strip == 1 ? hex(0xC4C456) : hex(0x8C8660); t.color = mix(low, high, std::clamp(0.45F + 1.1F * (cloud - 0.5F) + 0.45F * (patch - 0.5F) + 0.30F * soft(0.55F, 1.0F, e), 0.0F, 1.0F)); t.color = mix(t.color, high * 1.25F, 0.55F * soft(0.30F, 0.02F, e)); t.color = t.color * (0.92F + 0.10F * fine + 0.08F * grain); /* the middle of the stem is pale */ t.height = 0.0007F * grain + 0.00010F * fine; t.roughness = 0.54F + 0.10F * fine;
        const float cork = strip == 2 ? soft(0.52F, 0.34F, patch) : strip == 1 ? 0.8F * soft(0.36F, 0.26F, 0.6F * cloud + 0.4F * patch) : 0.6F * soft(0.27F, 0.20F, patch), crack = noise3({p.x * 700.0F, p.y * 220.0F, key}, salt + 9U); t.color = mix(t.color, mix(hex(0x7A6448), hex(0xB8A68A), crack), cork); t.roughness = std::lerp(t.roughness, 0.88F, cork); t.height += 0.0007F * cork * crack;
        const float rim = soft(0.945F, 0.975F, e + 0.02F * (patch - 0.5F)); t.color = mix(t.color, mix(hex(0x77603C), hex(0xA99468), fine), 0.80F * rim); t.roughness = std::lerp(t.roughness, 0.8F, rim); // the hard line along the edge
        const float pale = soft(0.0100F, 0.0030F, d), cushion = soft(0.0034F, 0.0020F, d + 0.0010F * (fine - 0.5F)); t.color = mix(t.color, high * 1.12F, 0.45F * pale); t.color = mix(t.color, mix(hex(0x6A5A46), hex(0xC2B69E), fine), cushion); t.height += 0.0010F * cushion; t.roughness = std::lerp(t.roughness, 0.9F, cushion); return t; }, 4.0F * 0.034F, kStep * kSteps);
}
PlantMaterial stem_coat(std::uint32_t texels, std::uint32_t salt) { PlantMaterial m = stem_skin(texels, salt); m.leaf = false; m.ages = false; m.metal = false; return m; }

struct Vine { Line line; Float3 beside{}; float half{0.034F}, turn{}, twist{}, joint{0.55F}, length{}, shift{}; int strip{}; };
float edge_of(const Vine& q, float v) { // half width of a wing: scallops from thorn to thorn, a waist where one piece grew out of the last, a blunt end
    const float at = v * q.length + q.shift, s = at / kStep, t0 = s - std::floor(s), t = std::abs(std::pow(t0, 0.72F) - 0.5F) * 2.0F, scallop = (0.64F + 0.36F * std::sqrt(std::max(0.0F, 1.0F - std::pow(t, 2.3F)))) * (0.94F + 0.12F * chance(static_cast<std::uint32_t>(static_cast<int>(s)) * 31U + static_cast<std::uint32_t>(q.shift * 1.0e5F) + 7U)); const float j = std::remainder(v * q.length - 0.4F * q.joint, q.joint) / 0.016F, tip = std::pow(std::max(0.0F, 1.0F - std::pow(std::max(0.0F, (v - 1.0F) * q.length / 0.055F + 1.0F), 2.4F)), 0.5F);
    return q.half * scallop * (1.0F - 0.62F * std::exp(-j * j)) * std::max(0.05F, tip) * std::lerp(0.55F, 1.0F, soft(0.0F, 0.06F, v));
}
Float3 on_vine(const Vine& q, float a, float v, Float3* out = nullptr) {
    // Three thin blades that meet in a narrow middle: m runs from the hollow between two of them (0) to an edge (1)
    const Float3 y = q.line.way(v), x = unit3(q.beside - y * dot3(q.beside, y)), z = cross3(x, y); const float f = 3.0F * a / kTurn, blade = std::round(f), d = 2.0F * (f - blade), m = 1.0F - std::abs(d), w = edge_of(q, v), slim = std::min(1.0F, w / 0.016F), turn = blade * kTurn / 3.0F + q.turn + q.twist * v;
    const Float3 o = x * std::cos(turn) + z * std::sin(turn), side = z * std::cos(turn) - x * std::sin(turn); if (out != nullptr) *out = o; const float thick = (0.0052F * std::exp(-m / 0.16F) + 0.0022F * std::sqrt(std::max(0.0F, 1.0F - std::pow(m, 5.0F)))) * slim; return q.line.at(v) + o * std::lerp(0.0043F * slim, w, m) + side * std::copysign(thick, d);
}
void vine(BushKit& k, const Vine& q, Float3 tint) {
    k.new_leaf(); const int along = k.cut(std::max(12, static_cast<int>(q.length / 0.0075F)), 8), around = k.cut(36, 6);
    k.b.sheet(kHide, around, along, k.phase, [&](float u, float v) { return on_vine(q, -kTurn * u, v); }, [&](float, float v) { return k.paint(tint * std::lerp(0.80F, 1.0F, soft(0.0F, 0.25F, v)), 0.25F); }, [&](float u, float v) { const float f = 3.0F * u, m = std::abs(f - std::round(f)) * 2.0F; return std::array<float, 2>{(static_cast<float>(q.strip) + 0.04F + 0.92F * (1.0F - m)) / 4.0F, (v * q.length + q.shift) / (kStep * kSteps)}; });
    if (k.tier > 0 || k.w.thorns <= 0.0F) return; // two or three short thorns on every cushion
    for (int j = 1; static_cast<float>(j) * kStep - q.shift < q.length - 0.03F; ++j) { const float v = (static_cast<float>(j) * kStep - q.shift) / q.length; if (v < 0.02F) continue; for (int w = 0; w < 3; ++w) for (int n = 0; n < 2; ++n) { Float3 o; const Float3 p = on_vine(q, kTurn * static_cast<float>(w) / 3.0F, v, &o); const Float3 way = unit3(o + Float3{k.r(-0.8F, 0.8F), k.r(-0.8F, 0.8F), k.r(-0.8F, 0.8F)}); const float length = k.r(0.0025F, 0.0050F) * k.w.thorns; k.b.tube(kPlainSkin, [&](float t) { return p + way * (length * (t - 0.12F)); }, 0.0005F, 0.0001F, 3, 1, k.phase, [&](float, float) { return k.paint(hex(0x8A7860), 0.1F); }); } }
}
void dragon_fruit_plant(BushKit& k) {
    const float high = 1.55F * k.d.tall * k.w.support, half = 0.070F; k.limber = 0.0F;
    // The post, square with worn edges
    k.new_leaf(); const auto post = [&](float a) { const float c = std::abs(std::cos(a)), s = std::abs(std::sin(a)); return half / std::pow(std::pow(c, 14.0F) + std::pow(s, 14.0F), 1.0F / 14.0F); }; const auto paint = [&](float, float) { return k.paint({1, 1, 1}, 0.0F); };
    k.b.sheet(kHide, k.cut(48, 8), k.cut(20, 3), k.phase, [&](float u, float v) { const float a = -kTurn * u, y = std::lerp(-0.06F, high, v); return round_(a) * (post(a) * (1.0F + 0.025F * (noise3({4.0F * u, 9.0F * v, 0.5F}, 31U) - 0.5F))) + kUp * y; }, paint, [&](float u, float v) { const float f = 2.0F * u, m = std::abs(f - std::round(f)) * 2.0F; return std::array<float, 2>{(3.04F + 0.92F * m) / 4.0F, v * high / 1.4F}; });
    k.b.sheet(kHide, k.cut(48, 8), 2, k.phase, [&](float u, float v) { const float a = -kTurn * u; return round_(a) * (post(a) * (1.0F - v)) + kUp * (high - 0.0005F); }, paint, [&](float u, float v) { return std::array<float, 2>{(3.5F + 0.4F * (1.0F - v) * std::cos(kTurn * u)) / 4.0F, 0.5F + 0.05F * (1.0F - v) * std::sin(kTurn * u)}; });
    // The old stems that climb it
    const int old = 7; for (int i = 0; i < old; ++i) { const float a = kTurn * (static_cast<float>(i) + k.r(-0.25F, 0.25F)) / static_cast<float>(old); const Float3 o = round_(a), side = round_(a + 0.5F * kPi); Vine q; const float top = high * k.r(0.96F, 1.03F), sway = k.r(-0.05F, 0.05F), phase = k.r(0.0F, 6.0F); for (int j = 0; j <= 24; ++j) { const float t = static_cast<float>(j) / 24.0F; q.line.points.push_back(o * (post(a) + 0.018F + 0.022F * soft(0.10F, 0.0F, t)) + side * (sway * std::sin(3.0F * t + phase)) + kUp * (t * top - 0.03F)); } q.length = top; q.beside = side; q.half = k.r(0.022F, 0.030F); q.turn = k.r(-0.2F, 0.2F); q.twist = k.r(-0.7F, 0.7F); q.strip = 2; q.shift = 0.0F; q.joint = k.r(0.35F, 0.7F); vine(k, q, Float3{1, 1, 1} * k.r(0.65F, 0.95F)); }
    // The fountain. Inner ones fall steeply along the post, outer ones swing out first
    std::vector<Vine> all; const int n = std::max(3, static_cast<int>((k.tier < 2 ? 104.0F : k.tier == 2 ? 60.0F : 30.0F) * k.d.stems));
    const auto grow_on = [&](Vine& q, Float3 p, Float3 way, float weight, float rests) { // it keeps its way for a while, then its own weight bends it over; each has turns of its own
        constexpr int kPoints = 44; const float key = k.r(0.0F, 200.0F), wild = 1.15F * k.d.vary; way = unit3(way); for (int j = 0; j <= kPoints; ++j) { q.line.points.push_back(p); const float s = q.length * static_cast<float>(j) / kPoints; const Float3 turn{noise3({key + 3.2F * s, 0.5F, 0.5F}, 91U) - 0.5F, 0.5F * (noise3({key + 2.6F * s, 0.5F, 0.5F}, 92U) - 0.5F), noise3({key + 3.2F * s, 0.5F, 0.5F}, 93U) - 0.5F}; const float down = weight * soft(0.0F, 0.30F, s) * std::max(0.0F, way.y + rests); way = unit3(way + (turn * (3.0F * wild) - kUp * down) * (q.length / kPoints)); p = p + way * (q.length / kPoints); if (p.y < 0.05F) p.y = 0.05F; } };
    const auto looks = [&](Vine& q, float t) { q.half = k.r(0.037F, 0.050F) * k.d.leafWidth; q.turn = k.r(0.0F, kTurn); q.twist = k.r(-1.6F, 1.6F) * k.d.vary; q.strip = k.r() < 0.09F + 0.15F * t ? 1 : 0; q.joint = k.r(0.42F, 0.85F); q.shift = kStep * std::floor(k.r(0.0F, 1.0F)); };
    const auto tone = [&](float wide) { return Float3{k.r(0.86F, 1.12F), 1.0F, k.r(0.76F, 1.0F)} * (k.r(0.74F, 1.04F) * std::lerp(0.70F, 1.0F, wide)); };
    for (int i = 0; i < n; ++i) {
        const float t = (static_cast<float>(i) + 0.5F) / static_cast<float>(n), a = static_cast<float>(i) * 2.39996F + k.r(-0.35F, 0.35F), wide = std::sqrt(t); const Float3 o = round_(a); Vine q; q.length = std::min(kStep * (kSteps - 1.0F), k.r(0.95F, 1.60F) * k.d.tall); q.beside = round_(a + 0.5F * kPi); looks(q, t);
        const bool young = t > 0.55F && k.r() < 0.12F; const float first = std::lerp(0.95F, 0.50F, t) * k.r(0.70F, 1.30F); if (young) q.length *= 0.55F; // young ones still stand out into the air
        grow_on(q, o * (0.035F + 0.080F * wide) + kUp * (high - 0.02F + 0.06F * (1.0F - wide)), kUp * std::cos(first) + o * (std::sin(first) * (0.7F + 0.3F * k.d.spread)), (young ? 1.2F : std::lerp(20.0F, 7.0F, wide) * k.r(0.70F, 1.50F)) / std::max(0.4F, k.d.spread), young ? 0.25F : k.r(0.90F, 1.0F)); vine(k, q, tone(wide)); all.push_back(q); }
    const int first = static_cast<int>(all.size()), more = static_cast<int>((k.tier < 2 ? 48.0F : k.tier == 2 ? 28.0F : 12.0F) * k.d.stems); for (int i = 0; i < more; ++i) { // side stems out of a cushion of an older one
        const Vine from = all[static_cast<std::size_t>(std::lerp(0.20F, 0.999F, k.r()) * static_cast<float>(first))]; const float v = (kStep * std::floor(k.r(0.28F, 0.80F) * from.length / kStep) - from.shift) / from.length; Float3 out; const Float3 p = on_vine(from, kTurn * std::floor(k.r(0.0F, 2.99F)) / 3.0F, v, &out); if (p.y < 0.45F) continue; const Float3 away = unit3(Float3{p.x, 0.0F, p.z}); if (dot3(out, away) < -0.2F) out = out * -1.0F; Vine q; q.length = std::min(k.r(0.28F, 0.85F) * k.d.tall, 1.1F * p.y); q.beside = unit3(cross3(kUp, away)); looks(q, 0.6F); grow_on(q, p - out * 0.010F, out * 0.8F + away * 0.35F + from.line.way(v) * 0.45F + kUp * k.r(-0.1F, 0.4F), k.r(8.0F, 16.0F), k.r(0.92F, 1.0F)); vine(k, q, tone(0.9F)); all.push_back(q); }
    // The fruits: each on a cushion near the end of an outer stem, its open end away from the plant
    if (k.w.fruit <= 0.0F) return; const int crop = std::max(1, static_cast<int>(40.0F * k.w.fruit)); std::vector<Float3> hung; for (int i = 0, tries = 0; i < crop && tries < 40 * crop; ++tries) {
        const Vine& q = all[static_cast<std::size_t>(std::lerp(0.30F, 0.999F, k.r()) * static_cast<float>(all.size()))]; const int wing = static_cast<int>(k.r(0.0F, 2.99F)); const float v = (kStep * std::floor(std::lerp(0.48F, 0.98F, std::sqrt(k.r())) * q.length / kStep) - q.shift) / q.length; Float3 out; const Float3 p = on_vine(q, kTurn * static_cast<float>(wing) / 3.0F, v, &out), away = unit3(Float3{p.x, 0.0F, p.z}); if (dot3(out, away) < 0.25F || p.y < 0.25F) continue; const Float3 way = unit3(out * 0.65F + away * 0.55F + Float3{0.0F, k.r(-0.75F, 0.15F), 0.0F}); const Float3 mid = p + way * 0.06F; bool room = true; for (const Float3& h : hung) if (length3(h - mid) < 0.115F) room = false; if (!room) continue; hung.push_back(mid); ++i;
        k.new_leaf(); k.stem(k.rod(p - out * 0.006F, way, away, 0.012F, 0.1F), 0.0050F, 0.0042F, hex(0x6E7A34), hex(0x7E7A40), kPlainSkin, 6); produce::bear(k, p + way * 0.004F, way, away + kUp * 0.5F, k.r(0.3F, 0.95F), k.w.fruitSize * k.r(0.92F, 1.22F), true); }
}
} // namespace

const std::vector<BushKind>& dragon_fruit_plants() {
    static constexpr std::array<float, 6> kGreen{0, 0, 0, 0, 1, 0}; static const std::vector<BushKind> kinds = [] { BushKind q{"dragon-fruit-plant", 1.9F, "ash", 1, 0.14F, kGreen, dragon_fruit_plant, 0.0F, Hide::Waxy, true}; q.crop = "dragon-fruit"; q.coat = stem_coat; return std::vector<BushKind>{q}; }(); return kinds;
}
} // namespace dve::vegetation
