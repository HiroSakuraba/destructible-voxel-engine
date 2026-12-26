// flower:NAME. Each kind is grown from the parts in flower.cpp, with sizes and colours taken from photographs.
#include "flower_kinds.hpp"

namespace dve::vegetation {
using namespace flowers;
namespace {
// ---- Bulbs of spring ----------------------------------------------------------------------------------------------
void daffodil(K& k) {
    const int n = many(k, 7, k.d.stems); const Float3 leafy = green(k, 0x5C7F4E), pale = green(k, 0x7D9C5A), stem = green(k, 0x6E9440);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.075F); const float tall = 0.33F * k.d.tall * k.r(0.82F, 1.12F);
        for (int l = 0, c = many(k, 3.4F, k.d.leaves); l < c; ++l) { const Float3 o = round_(k.r(0.0F, kTurn)); k.strap(p.at + o * 0.006F, o, tall * k.r(0.75F, 1.05F), k.r(0.010F, 0.014F), 0.06F + 0.20F * p.lean, k.r(0.25F, 0.95F), leafy, pale, 0.45F, 0.0F, 0.45F, 0.6F); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.16F * p.lean), p.out, tall, 0.06F, 2.0F, 0.02F); k.stem(s, 0.0034F, 0.0028F, stem, mix(stem, pale, 0.4F));
        // The neck bends over and carries a papery sheath
        const Float3 face = round_(k.r(-0.9F, 0.9F) + 1.2F); const Line neck = k.rod(s.at(1.0F), s.way(1.0F), face, 0.026F, k.r(1.35F, 1.65F), 0.8F); k.stem(neck, 0.0027F, 0.0024F, stem, stem);
        Petal sheath; sheath.length = 0.036F; sheath.width = 0.016F; sheath.rise = 0.15F; sheath.bend = 0.6F; sheath.cup = 2.2F; sheath.cupTip = 1.2F; sheath.widest = 0.3F; sheath.round = 0.0F; sheath.foot = 0.8F; sheath.tint = Tint::plain(0x8C7A50, 0xB89B6C, 0xA68658, 0.5F); sheath.tint.line = hex(0x7A5F38); sheath.tint.lines = 0.5F;
        k.petal(looking(s.at(0.985F), s.way(1.0F), face), kPi, sheath);
        const float size = k.d.size * k.r(0.90F, 1.08F), open = k.d.open; Frame f = looking(neck.at(1.0F), neck.way(1.0F)); k.bead(looking(neck.at(0.72F), neck.way(0.9F)), 0.013F * size, 0.0042F * size, stem, pale, 0.4F);
        Bell tube; tube.length = 0.017F * size; tube.r = {0.0026F * size, 0.0028F * size, 0.0032F * size, 0.0040F * size, 0.0056F * size, 0.0082F * size}; tube.lobes = 0; tube.tint = Tint::plain(0x9CB04A, 0xD9CE52, 0xF0D84A); k.bell(f, tube);
        f.at = f.at + f.y * (0.0155F * size); Petal t; t.length = 0.037F * size; t.width = 0.023F * size; t.foot = 0.55F; t.widest = 0.42F; t.round = 0.45F; t.rise = 1.35F - 0.9F * (1.0F - std::min(open, 1.0F)); t.bend = 0.25F; t.cup = 0.30F; t.cupTip = 0.9F; t.radius = 0.0045F * size; t.ruffle = 0.12F; t.waves = 3; t.twist = 0.22F;
        t.tint = tint(k, 0xE9D23C, 0xF7E14A, 0xF9E96C); t.tint.rib = hex(0xEBCB2C); t.tint.ribs = 0.4F; k.whorl(f, 3, t, 0.0F, 0.07F); t.lift = 0.0012F * size; t.width *= 0.88F; k.whorl(f, 3, t, kPi / 3.0F, 0.07F);
        Bell cup; cup.length = 0.030F * size; cup.r = {0.0072F * size, 0.0080F * size, 0.0084F * size, 0.0090F * size, 0.0108F * size, 0.0152F * size}; cup.lobes = 6; cup.lobe = 0.10F; cup.curl = 0.16F; cup.ruffle = 0.055F; cup.detail = 1.7F; const Float3 gold = other(k, 0xF4AE08);
        cup.tint.low = mix(gold, hex(0xC9B030), 0.4F); cup.tint.mid = gold; cup.tint.high = mix(gold, hex(0xFFD040), 0.35F); cup.tint.light = 0.6F; cup.tint.line = gold * 0.7F; cup.tint.lines = 0.30F; cup.tint.lineCount = 9; cup.inner = cup.tint; cup.inner.low = gold * 0.55F; cup.lined = true; k.bell(f, cup);
        k.stamens(looking(f.at + f.y * (0.002F * size), f.y), 6, 0.016F * size, 0.10F, 0.0004F, 0.0055F * size, hex(0xE8D060), centre(k, 0xE6B422), 0.0022F * size); k.stamens(f, 1, 0.024F * size, 0.0F, 0.0006F, 0.003F, hex(0xE4D25A), hex(0xD9C64A));
    }
}
void snowdrop(K& k) {
    const int n = many(k, 11, k.d.stems); const Float3 leafy = green(k, 0x6C8C74), stem = green(k, 0x5F8A48);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.045F); const float tall = 0.125F * k.d.tall * k.r(0.8F, 1.15F);
        for (int l = 0, c = many(k, 2.2F, k.d.leaves); l < c; ++l) { const Float3 o = round_(k.r(0.0F, kTurn)); k.strap(p.at + o * 0.003F, o, tall * k.r(0.7F, 1.0F), k.r(0.0050F, 0.0068F), 0.10F + 0.25F * p.lean, k.r(0.3F, 0.9F), leafy, leafy * 1.15F, 0.30F, 0.35F, 0.5F, 0.5F, {0.55F, 0.66F, 0.52F}); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Float3 face = unit3(p.out + round_(k.r(0.0F, kTurn)) * 0.6F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.22F * p.lean), p.out, tall, 0.10F, 2.0F, 0.02F); k.stem(s, 0.0014F, 0.0011F, stem * 0.9F, stem);
        Petal spathe; spathe.length = 0.030F; spathe.width = 0.0062F; spathe.rise = 0.05F; spathe.bend = 0.95F; spathe.cup = 1.6F; spathe.cupTip = 1.4F; spathe.round = 0.0F; spathe.foot = 0.5F; spathe.widest = 0.35F; spathe.tint = Tint::plain(0x7EA06A, 0xA9BE92, 0x8FAE78, 0.6F); spathe.tint.rib = hex(0xDDE4CE); spathe.tint.ribs = 0.7F; spathe.tint.ribWidth = 0.5F; k.petal(looking(s.at(0.99F), s.way(1.0F), face), 0.0F, spathe);
        // A thread lets the flower hang and swing
        const Line hang = k.rod(s.at(1.0F), s.way(1.0F), face, 0.024F, k.r(2.75F, 3.05F), 0.75F); k.stem(hang, 0.0005F, 0.0004F, stem, stem, kPlainSkin, 5); const float size = k.d.size * k.r(0.88F, 1.10F);
        Frame f = looking(hang.at(1.0F), mix(hang.way(1.0F), Float3{0, -1, 0}, 0.6F)); k.bead(f, 0.0068F * size, 0.0026F * size, hex(0x4E7A34), hex(0x86A85C), 0.3F, kGlossSkin); f.at = f.at + f.y * (0.0060F * size);
        Petal t; t.length = 0.0215F * size; t.width = 0.0125F * size; t.foot = 0.22F; t.widest = 0.60F; t.round = 0.80F; t.rise = 0.42F + 0.55F * (k.d.open - 0.75F) + k.r(-0.12F, 0.12F); t.bend = -0.25F; t.cup = 0.95F; t.cupTip = 0.7F; t.claw = 0.2F; t.tint = tint(k, 0xEDEFE4, 0xF6F6F1, 0xF8F8F4, 0.55F); t.tint.line = hex(0xD9DCD2); t.tint.lines = 0.5F; k.whorl(f, 3, t, k.r(0.0F, kTurn), 0.05F);
        Petal in_ = t; in_.length = 0.0115F * size; in_.width = 0.0088F * size; in_.rise = 0.22F; in_.bend = 0.05F; in_.cup = 1.1F; in_.cupTip = 0.8F; in_.notch = 0.16F; in_.round = 1.0F; in_.widest = 0.72F; in_.claw = 0.0F; in_.foot = 0.45F; in_.tint.lines = 0.0F; in_.tint.edges = 0.0F; in_.tint.high = other(k, 0x3E8A2C); in_.tint.mid = hex(0xEEF2E4); k.whorl(f, 3, in_, kPi / 3.0F, 0.03F);
        k.stamens(f, 6, 0.0070F * size, 0.10F, 0.0002F, 0.0040F * size, hex(0xD8D8A0), centre(k, 0xE09A28), 0.0012F * size);
    }
}
void crocus(K& k) {
    const int n = many(k, 7, k.d.stems); const Float3 leafy = green(k, 0x3F6A30);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.060F); const float size = k.d.size * k.r(0.85F, 1.1F);
        for (int l = 0, c = many(k, 4, k.d.leaves); l < c; ++l) { const Float3 o = round_(k.r(0.0F, kTurn)); k.strap(p.at + o * 0.003F, o, k.r(0.07F, 0.12F), 0.0036F, 0.25F, k.r(0.5F, 1.5F), leafy, leafy * 1.1F, 0.35F, 0.95F, 0.4F, 0.5F, {0.72F, 0.78F, 0.70F}); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const float open = std::clamp(k.d.open * k.r(0.25F, 1.25F), 0.0F, 1.3F), tall = 0.050F * k.d.tall * k.r(0.75F, 1.1F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.25F * p.lean), p.out, tall, 0.08F); k.stem(s, 0.0026F, 0.0036F, hex(0xE9E6EC), hex(0xB9A2D6), kPetalSkin);
        Petal sheath; sheath.length = 0.034F; sheath.width = 0.013F; sheath.rise = 0.03F; sheath.cup = 2.4F; sheath.cupTip = 1.8F; sheath.round = 0.1F; sheath.foot = 0.9F; sheath.radius = 0.0030F; sheath.tint = Tint::plain(0xE6E4D8, 0xD8D8C0, 0xB8B890, 0.6F); k.petal(looking(p.at, s.way(0.1F)), k.r(0.0F, kTurn), sheath);
        const Frame f = looking(s.at(1.0F), s.way(1.0F)); Petal t; t.length = 0.042F * size; t.width = 0.022F * size; t.foot = 0.24F; t.widest = 0.60F; t.round = 0.80F; t.rise = 0.16F + 0.30F * open; t.bend = -0.18F + 0.95F * open; t.bendAt = 1.6F; t.cup = 1.05F - 0.25F * open; t.cupTip = 0.75F; t.radius = 0.0026F; t.ruffle = 0.05F;
        t.tint = tint(k, 0x6E3E98, 0x9A74CC, 0xB496E0, 0.62F); t.tint.line = hue(k, Tint::plain(0x5A2C8C, 0x5A2C8C, 0x5A2C8C)).mid; t.tint.lines = 0.75F * k.d.veins; t.tint.lineCount = 4.5F; t.tint.lineTo = 0.98F; t.detail = 1.4F; k.whorl(f, 3, t, 0.0F, 0.05F); t.width *= 0.9F; t.length *= 0.94F; t.rise *= 0.8F; k.whorl(f, 3, t, kPi / 3.0F, 0.05F);
        k.stamens(f, 3, 0.024F * size, 0.14F, 0.0005F, 0.0120F * size, hex(0xE8DCC8), hex(0xF0C020), 0.0014F); // the frilled orange style
        const Frame top = looking(f.at + f.y * (0.022F * size), f.y); k.stem(k.rod(f.at, f.y, f.x, 0.023F * size, 0.0F), 0.0005F, 0.0006F, hex(0xF0E0D0), centre(k, 0xF07A10)); Bell st; st.length = 0.0068F * size; st.r = {0.0006F, 0.0008F, 0.0011F, 0.0016F, 0.0023F, 0.0031F}; st.lobes = 3; st.lobe = 0.55F; st.ruffle = 0.25F; st.tint.low = st.tint.mid = st.tint.high = centre(k, 0xF07A10); k.bell(top, st);
    }
}
void iris(K& k, bool yellow) {
    const int n = many(k, yellow ? 5 : 8, k.d.stems); const Float3 leafy = green(k, yellow ? 0x4F7D3C : 0x55803F), stem = green(k, 0x628C46); const float tallest = yellow ? 0.85F : 0.75F;
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, yellow ? 0.10F : 0.08F); const float tall = tallest * k.d.tall * k.r(0.85F, 1.08F);
        for (int l = 0, c = many(k, yellow ? 5 : 8, k.d.leaves); l < c; ++l) { const Float3 o = unit3(p.out * 0.8F + round_(k.r(0.0F, kTurn))); k.strap(p.at + round_(k.r(0.0F, kTurn)) * 0.018F, o, tall * k.r(0.70F, 1.08F), yellow ? k.r(0.020F, 0.028F) : k.r(0.006F, 0.009F), 0.05F + 0.12F * p.lean, k.r(0.05F, yellow ? 0.55F : 0.95F), leafy, leafy * 1.12F, 0.18F, yellow ? 0.35F : 0.0F, 0.35F, 0.7F, {0.38F, 0.52F, 0.24F}); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.10F * p.lean), p.out, tall, 0.05F, 2.0F, 0.015F); k.stem(s, yellow ? 0.0050F : 0.0032F, yellow ? 0.0034F : 0.0024F, stem * 0.85F, stem); const int heads = yellow ? 3 : 2;
        for (int h = 0; h < heads; ++h) {
            const float at = h == 0 ? 1.0F : 1.0F - 0.13F * static_cast<float>(h); const Float3 side = round_(static_cast<float>(h) * 2.6F + static_cast<float>(i)); const Line twig = k.rod(s.at(at), s.way(at) + side * (h == 0 ? 0.05F : 0.45F), Float3{0, 1, 0}, h == 0 ? 0.035F : 0.085F, h == 0 ? 0.0F : 0.35F); k.stem(twig, 0.0024F, 0.0022F, stem, stem);
            Blade spathe; spathe.length = 0.062F; spathe.width = 0.018F; spathe.fold = 1.6F; spathe.foot = 0.7F; spathe.widest = 0.3F; spathe.round = 0.0F; spathe.bend = 0.15F; spathe.color = mix(leafy, hex(yellow ? 0x9DB060 : 0xA08C68), 0.45F); spathe.skin = kLineLeaf; for (int q = 0; q < 2; ++q) { const Float3 o = round_(static_cast<float>(q) * kPi + static_cast<float>(h)); Frame f = facing(twig.at(q == 0 ? 0.05F : 0.3F), twig.way(0.5F) + o * 0.12F, o * -1.0F); k.leaf(f, spathe); }
            const Frame f0 = looking(twig.at(1.0F), twig.way(1.0F), side); const float size = k.d.size * k.r(0.92F, 1.08F); const bool bud = h > 0 && k.r() < 0.45F * k.d.buds;
            if (bud) { k.bead(looking(f0.at - f0.y * 0.004F, f0.y), 0.052F * size, 0.0058F * size, hex(0x8FA850), k.petal_color(hex(yellow ? 0xEBCF20 : 0x4A3AA0)), 0.8F, kPetalSkin); continue; }
            const Frame f = looking(f0.at + f0.y * 0.012F, f0.y, side); k.bead(looking(f0.at - f0.y * 0.004F, f0.y), 0.020F, 0.0040F, stem, stem * 1.2F, 0.3F);
            Petal fall; fall.detail = 1.7F; fall.length = (yellow ? 0.082F : 0.068F) * size; fall.width = (yellow ? 0.048F : 0.033F) * size; fall.foot = 0.17F; fall.widest = 0.66F; fall.round = 0.95F; fall.claw = 0.36F; fall.rise = 0.72F; fall.bend = 2.0F * std::lerp(0.4F, 1.0F, std::min(k.d.open, 1.2F)); fall.bendAt = 0.72F; fall.cup = 0.55F; fall.cupTip = -0.35F; fall.ruffle = 0.10F; fall.radius = 0.003F;
            if (yellow) { fall.tint = tint(k, 0xD9C22C, 0xF4DC1C, 0xF6E234, 0.6F); fall.tint.line = other(k, 0x7A4A18); fall.tint.lines = 0.85F * k.d.veins; fall.tint.lineTo = 0.52F; fall.tint.lineCount = 4; }
            else { fall.tint = tint(k, 0xF0E6B4, 0x7C74D0, 0x3E34A4, 0.55F); fall.tint.line = hue(k, Tint::plain(0x2A1C78, 0x2A1C78, 0x2A1C78)).mid; fall.tint.lines = 0.95F * k.d.veins; fall.tint.lineTo = 0.95F; fall.tint.lineCount = 6; fall.tint.rib = other(k, 0xF2E8C0); fall.tint.ribs = 0.0F; }
            k.whorl(f, 3, fall, 0.0F, 0.05F);
            Petal up; up.length = (yellow ? 0.030F : 0.056F) * size; up.width = (yellow ? 0.010F : 0.020F) * size; up.foot = 0.25F; up.widest = 0.6F; up.round = 0.6F; up.rise = yellow ? 0.35F : 0.28F; up.bend = -0.15F; up.cup = 0.7F; up.ruffle = 0.12F; up.radius = 0.0025F; up.tint = yellow ? tint(k, 0xE0CC30, 0xF6E23C, 0xF6E654) : tint(k, 0x6A5EC0, 0x5A4EBE, 0x4C40B0); if (!yellow) { up.tint.line = fall.tint.line; up.tint.lines = 0.6F * k.d.veins; } k.whorl(f, 3, up, kPi / 3.0F, 0.06F);
            Petal arm; arm.length = 0.044F * size; arm.width = 0.014F * size; arm.foot = 0.5F; arm.widest = 0.7F; arm.round = 0.6F; arm.rise = 0.52F; arm.bend = 0.95F; arm.cup = -0.9F; arm.cupTip = -0.6F; arm.lift = 0.004F; arm.teeth = 0.18F; arm.toothCount = 2; arm.tint = yellow ? tint(k, 0xE8D84A, 0xF7EA6E, 0xF7EC84) : tint(k, 0x9C90DC, 0x8A7CD8, 0x7466CC); k.whorl(f, 3, arm, 0.0F, 0.03F);
        }
    }
}
// ---- Spikes ---------------------------------------------------------------------------------------------------------
void foxglove(K& k) {
    const int n = many(k, 2, k.d.stems); const Float3 leafy = green(k, 0x567B3C), back = green(k, 0x84A070), stem = green(k, 0x7C9A5C);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.09F); const float tall = 1.15F * k.d.tall * k.r(0.80F, 1.08F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.06F * p.lean), round_(k.r(0.0F, kTurn)), tall, 0.16F, 2.4F, 0.012F); k.stem(s, 0.0072F, 0.0022F, stem, mix(stem, hex(0x9C7A90), 0.35F), kPlainSkin, 10); k.fur(s, 0.005F, 2600, 0.0016F, {0.75F, 0.78F, 0.68F});
        const float from = 0.42F; const Float3 face = round_(k.r(0.9F, 2.0F));
        for (int l = 0, c = many(k, 17, k.d.leaves); l < c; ++l) { const float t = static_cast<float>(l) / static_cast<float>(c), a = static_cast<float>(l) * 2.39996F + k.r(-0.2F, 0.2F); const Float3 o = round_(a), at = s.at(t * t * from * 1.02F); Blade q; q.length = std::lerp(0.27F, 0.055F, std::pow(t, 0.7F)) * k.r(0.85F, 1.1F); q.width = 0.40F * q.length; q.foot = t < 0.5F ? 0.10F : 0.35F; q.widest = 0.45F; q.round = 0.15F; q.bend = std::lerp(1.35F, 0.8F, t); q.fold = 0.35F; q.wave = 0.16F; q.waves = 7; q.teeth = 0.07F; q.toothCount = 22; q.color = mix(leafy, back, 0.25F); q.rib = back * 1.3F; q.ribs = 0.7F; k.leaf(facing(at + o * 0.004F, o + Float3{0, std::lerp(0.55F, 0.95F, t), 0}, Float3{0, 1, 0} - o * 0.4F), q); }
        const int bells = many(k, 62, k.d.flowers); const float done = std::clamp(0.70F * k.d.open, 0.05F, 1.0F);
        for (int j = 0; j < bells; ++j) {
            const float t = static_cast<float>(j) / static_cast<float>(bells), at = std::lerp(from, 0.995F, std::pow(t, 0.86F)), age = std::clamp((done - t) / 0.42F, -1.0F, 1.0F); k.phase = static_cast<std::uint32_t>(k.r(0.0F, 254.0F));
            const float a = std::remainder(static_cast<float>(j) * 2.39996F, kTurn) * 0.66F; const Float3 side = cross3({0, 1, 0}, face), o = face * std::cos(a) + side * std::sin(a), root = s.at(at); // they all look to the light
            Blade br; br.length = std::lerp(0.024F, 0.008F, t); br.width = 0.30F * br.length; br.color = leafy * 1.15F; br.fold = 0.5F; k.leaf(facing(root, o * -0.1F + round_(a + 3.0F) * 0.0F + unit3(o + Float3{0, 0.8F, 0}), Float3{0, 1, 0} - o), br);
            const float big = std::clamp(0.24F + 0.76F * soft(-0.55F, 0.45F, age), 0.0F, 1.0F) * std::lerp(1.12F, 0.72F, t), size = k.d.size * big; const Float3 way = unit3(o + Float3{0, age > -0.25F ? k.r(-0.75F, -0.50F) : 0.35F * -age, 0}), foot = root + unit3(o + Float3{0, 0.45F, 0}) * (0.0075F * big + 0.0015F); k.stem(k.rod(root, o + Float3{0, 0.8F, 0}, way, 0.0085F * big + 0.002F, 0.7F), 0.0011F, 0.0010F, stem, stem, kPlainSkin, 5);
            const Frame f = looking(foot, way); Petal sepal; sepal.length = 0.0125F * std::max(size, 0.35F); sepal.width = 0.0072F * std::max(size, 0.35F); sepal.foot = 0.6F; sepal.widest = 0.4F; sepal.round = 0.2F; sepal.rise = 0.55F; sepal.bend = -0.25F; sepal.cup = 0.6F; sepal.detail = 0.45F; sepal.tint = Tint::plain(0x6E9448, 0x82A45C, 0x7C9C58, 0.4F); k.whorl(f, 5, sepal, 0.3F, 0.05F);
            if (age < -0.72F) { k.bead(f, 0.012F * std::max(size, 0.4F), 0.0042F * std::max(size, 0.4F), hex(0x9DB070), k.petal_color(hex(0xC8A8B0)), 0.3F, kPetalSkin); continue; }
            Bell c; c.length = 0.047F * size; const float w = size * (age < 0.0F ? 0.85F : 1.0F); c.r = {0.0036F * w, 0.0052F * w, 0.0094F * w, 0.0112F * w, 0.0120F * w, 0.0135F * w}; c.lobes = 5; c.lobe = 0.10F; c.curl = 0.14F * soft(0.0F, 0.5F, age); c.slant = 0.26F; c.flat = 0.06F; c.bend = -0.12F; const Tint out = tint(k, 0xD9A8C4, 0xC4589C, 0xCC6CAA, 0.62F); c.tint = out; if (age < 0.0F) { c.tint.mid = mix(c.tint.mid, hex(0xD8D0B8), -0.8F * age); c.tint.high = mix(c.tint.high, hex(0xD8D0B8), -0.8F * age); }
            c.inner = tint(k, 0xE8C0D8, 0xE9CFE0, 0xD488B8, 0.6F); c.inner.spot = other(k, 0x5C1238); c.inner.spots = 0.30F * k.d.veins; c.inner.spotSize = 0.060F; c.inner.spotTo = 1.15F; c.lined = true; k.bell(f, c);
        }
    }
}
// Petals of a pea: a banner that stands up, two wings, a keel between them
void pea(K& k, const Frame& f, float size, const Tint& banner, const Tint& wing, float open, float detail) {
    Petal b; b.length = 0.0150F * size; b.width = 0.0150F * size; b.foot = 0.3F; b.widest = 0.55F; b.round = 0.95F; b.rise = 0.35F; b.bend = 1.15F * open; b.bendAt = 0.8F; b.cup = -0.95F; b.cupTip = -0.6F; b.detail = detail; b.tint = banner; k.petal(f, 0.0F, b);
    Petal w; w.length = 0.0150F * size; w.width = 0.0088F * size; w.foot = 0.3F; w.widest = 0.55F; w.round = 0.8F; w.rise = 0.30F; w.bend = -0.20F; w.cup = 0.9F; w.detail = detail; w.tint = wing; for (const float a : {1.9F, -1.9F}) k.petal(f, a, w);
}
void lupine(K& k) {
    const int n = many(k, 6, k.d.stems); const Float3 leafy = green(k, 0x4C7E3C), stem = green(k, 0x6E9450);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.17F); const float tall = 0.88F * k.d.tall * k.r(0.75F, 1.08F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.22F * p.lean), p.out, tall, -0.10F * p.lean, 1.0F, 0.015F); k.stem(s, 0.0048F, 0.0018F, stem, mix(stem, hex(0x8A6C94), 0.3F));
        for (int l = 0, c = many(k, 6, k.d.leaves); l < c; ++l) {
            const float at = 0.04F + 0.50F * static_cast<float>(l) / static_cast<float>(c), a = static_cast<float>(l) * 2.39996F + static_cast<float>(i); const Float3 o = round_(a); const float reach = std::lerp(0.27F, 0.07F, at / 0.54F) * k.r(0.8F, 1.1F); const Line st = k.rod(s.at(at), o + Float3{0, 0.9F, 0}, Float3{0, -1, 0}, reach, 0.45F); k.stem(st, 0.0020F, 0.0015F, stem, stem, kPlainSkin, 5);
            const Float3 up = unit3(st.way(1.0F) + Float3{0, 1.1F, 0}), x = unit3(cross3(up, o)), z = cross3(x, up); const int fingers = 13; const float len = 0.088F * k.r(0.85F, 1.1F) * std::lerp(1.0F, 0.65F, at / 0.54F);
            for (int q = 0; q < fingers; ++q) { const float w = kTurn * (static_cast<float>(q) + 0.5F) / fingers; const Float3 d = x * std::sin(w) + z * -std::cos(w); Blade g; g.length = len * k.r(0.88F, 1.05F) * (0.85F + 0.15F * std::cos(w)); g.width = 0.19F * g.length; g.foot = 0.15F; g.widest = 0.62F; g.round = 0.25F; g.bend = 0.55F; g.fold = 0.75F; g.color = leafy; k.leaf(facing(st.at(1.0F), d + up * 0.42F, up - d * 0.3F), g); }
        }
        const int rings = many(k, 22, k.d.flowers); const float from = 0.60F;
        for (int j = 0; j < rings; ++j) {
            const float t = static_cast<float>(j) / static_cast<float>(rings), at = std::lerp(from, 1.0F, std::pow(t, 0.92F)), age = std::clamp((0.72F * k.d.open - t) / 0.45F, -1.0F, 1.0F); const Float3 root = s.at(at), up = s.way(at); const int around = t > 0.9F ? 5 : 7;
            for (int q = 0; q < around; ++q) {
                const float a = kTurn * (static_cast<float>(q) + 0.5F * static_cast<float>(j % 2)) / static_cast<float>(around) + k.r(-0.12F, 0.12F); const Float3 o = round_(a); const float late = std::clamp(age + k.r(-0.16F, 0.16F), -1.0F, 1.0F), big = std::clamp(0.26F + 0.74F * soft(-0.95F, 0.20F, late), 0.0F, 1.0F); const Float3 foot = root + unit3(o + up * k.r(0.35F, 0.75F)) * (0.0085F * big + 0.0010F) + up * k.r(-0.0022F, 0.0022F);
                k.stem(k.rod(root, o + up * 0.6F, o, 0.0095F * big, 0.3F), 0.0007F, 0.0006F, stem, stem, kPlainSkin, 4); const Frame f = looking(foot, o + up * std::lerp(1.6F, 0.25F, big), up);
                const Tint wing = tint(k, 0x7060C8, 0x5A48C0, 0x4A3AB4, 0.55F); Tint ban = tint(k, 0xD8CCF0, 0x9A88DC, 0x7462CC, 0.6F); if (k.d.own[1]) ban.low = k.d.color[1]; if (age > 0.7F) ban.low = mix(ban.low, hex(0xA04C9C), 0.6F);
                if (late < -0.40F) k.bead(f, 0.0085F * big + 0.002F, 0.0020F, stem * 1.1F, mix(stem, wing.mid, 0.55F), 0.4F, kPetalSkin); else pea(k, f, k.d.size * big * std::lerp(1.18F, 0.78F, t) * k.r(0.92F, 1.08F), ban, wing, soft(-0.4F, 0.4F, late), 0.45F);
            }
        }
    }
}
// ---- Daisies ---------------------------------------------------------------------------------------------------------
struct Daisy { float tall, rays, length, width, rise, bend, coneRadius, coneHeight; int spikes; float spike; std::uint32_t low, mid, high, coneLow, coneHigh, ground, leaf; float notch, leafLength, leafWidth, hairs; int stems; };
void daisy(K& k, const Daisy& q) {
    const int n = many(k, static_cast<float>(q.stems), k.d.stems); const Float3 leafy = green(k, q.leaf), stem = green(k, 0x6A8A48);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.10F); const float tall = q.tall * k.d.tall * k.r(0.72F, 1.10F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.30F * p.lean), p.out, tall, -0.12F * p.lean, 1.0F, 0.03F); k.stem(s, 0.0034F, 0.0026F, stem * 0.8F, mix(stem, hex(0x7A5A48), 0.25F)); k.fur(s, 0.0028F, static_cast<int>(3000.0F * q.hairs), 0.0022F, {0.80F, 0.82F, 0.72F});
        for (int l = 0, c = many(k, 9, k.d.leaves); l < c; ++l) { const float t = static_cast<float>(l) / static_cast<float>(c), a = static_cast<float>(l) * 2.39996F + static_cast<float>(i); const Float3 o = round_(a); Blade g; g.length = q.leafLength * std::lerp(1.15F, 0.35F, t) * k.r(0.8F, 1.1F); g.width = q.leafWidth * g.length; g.foot = 0.12F; g.widest = 0.35F; g.round = 0.05F; g.bend = 0.95F; g.fold = 0.35F; g.wave = 0.10F; g.teeth = 0.10F; g.toothCount = 9; g.color = leafy; const Float3 at = s.at(0.02F + 0.72F * t); const Line st = k.rod(at, o + Float3{0, 1.0F, 0}, o, 0.05F * (1.0F - t) + 0.004F, 0.3F); k.stem(st, 0.0014F, 0.0012F, stem, stem, kPlainSkin, 4); k.leaf(facing(st.at(1.0F), st.way(1.0F) + o * 0.3F, Float3{0, 1, 0} - o * 0.3F), g); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Float3 face = unit3(s.way(1.0F) + round_(k.r(0.0F, kTurn)) * k.r(0.05F, 0.35F) + Float3{0, 0, 0.18F}); Frame f = looking(s.at(1.0F), face); const float size = k.d.size * k.r(0.88F, 1.08F), rr = q.coneRadius * size;
        Petal br; br.length = 0.75F * rr + 0.004F; br.width = 0.0040F; br.foot = 0.9F; br.widest = 0.2F; br.round = 0.0F; br.rise = 1.35F; br.bend = 0.9F; br.radius = 0.5F * rr; br.lift = -0.003F; br.detail = 0.35F; br.tint = Tint::plain(0x5E8040, 0x6E9048, 0x7A984E, 0.35F); k.whorl(f, 14, br, 0.0F, 0.10F); k.bead(looking(f.at - f.y * 0.006F, f.y), 0.009F, rr * 0.85F, stem, stem, 0.1F);
        Petal ray; ray.length = q.length * size; ray.width = q.width * size; ray.foot = 0.45F; ray.widest = 0.55F; ray.round = 0.75F; ray.rise = q.rise - 1.0F * (1.0F - std::min(k.d.open, 1.0F)); ray.bend = q.bend * k.d.droop; ray.bendAt = 1.1F; ray.cup = -0.45F; ray.cupTip = 0.25F; ray.radius = 0.86F * rr; ray.notch = 0.0F; ray.teeth = q.notch; ray.toothCount = 3; ray.twist = 0.12F; ray.sway = 0.02F; ray.tint = tint(k, q.low, q.mid, q.high, 0.62F); ray.tint.line = ray.tint.low * 0.75F; ray.tint.lines = 0.35F * k.d.veins; ray.tint.lineCount = 2.2F; const int rays = static_cast<int>(q.rays * k.r(0.88F, 1.12F)); k.whorl(f, rays, ray, 0.0F, 0.09F);
        const Float3 lo = k.d.own[2] ? k.d.color[2] * 0.5F : hex(q.coneLow); k.cone(f, rr, q.coneHeight * size, q.spikes, q.spike * size, 0.00055F * size, lo, centre(k, q.coneHigh), hex(q.ground));
        if (q.spikes > 200 && k.tier < 2 && q.coneHeight > 0.012F) {} else { Rolls own = k.aside(); for (int a = 0; a < 46 && k.tier < 2; ++a) { const float w = static_cast<float>(a) * 2.39996F, m = own(0.60F, 0.95F); const float t = 0.5F * kPi * m; const Float3 o = f.x * std::cos(w) + f.z * std::sin(w), at = f.at + o * (rr * std::sin(t)) + f.y * (q.coneHeight * size * std::cos(t)); k.bead(looking(at, unit3(o * 0.4F + f.y)), 0.0022F * size, 0.0004F * size, hex(0x5A3010), hex(0xE8A818), 0.3F); } }
    }
}
void coneflower(K& k) { daisy(k, {0.78F, 16, 0.046F, 0.0125F, 1.55F, 0.75F, 0.0150F, 0.0175F, 330, 0.0068F, 0xB85A94, 0xD678AC, 0xDE8CB8, 0x5C2410, 0xE27420, 0x3A1A10, 0x3E6A34, 0.16F, 0.12F, 0.40F, 0.35F, 5}); }
void black_eyed_susan(K& k) { daisy(k, {0.62F, 14, 0.031F, 0.0098F, 1.45F, 0.35F, 0.0088F, 0.0095F, 300, 0.0030F, 0xE07C04, 0xF6AE06, 0xF8BC18, 0x1C0C0A, 0x4A2616, 0x1A0C0A, 0x5A7E40, 0.05F, 0.10F, 0.30F, 1.0F, 8}); }
void cornflower(K& k) {
    const int n = many(k, 9, k.d.stems); const Float3 leafy = green(k, 0x7C9478), stem = green(k, 0x82986E);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.08F); const float tall = 0.62F * k.d.tall * k.r(0.75F, 1.12F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.32F * p.lean), p.out, tall, 0.12F, 1.5F, 0.05F); k.stem(s, 0.0017F, 0.0012F, stem, stem, kPlainSkin, 6); k.fur(s, 0.0014F, 900, 0.0018F, {0.85F, 0.87F, 0.82F});
        for (int l = 0, c = many(k, 13, k.d.leaves); l < c; ++l) { const float t = static_cast<float>(l) / static_cast<float>(c); const Float3 o = round_(static_cast<float>(l) * 2.39996F); k.strap(s.at(0.02F + 0.85F * t), o, std::lerp(0.13F, 0.035F, t), 0.0042F, 0.45F, 0.9F, leafy, leafy * 1.1F, 0.3F, 0.4F, 0.4F, 0.7F, {0.62F, 0.68F, 0.58F}); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Float3 face = unit3(s.way(1.0F) + round_(k.r(0.0F, kTurn)) * k.r(0.05F, 0.4F) + Float3{0, 0, 0.2F}); Frame f = looking(s.at(1.0F), face); const float size = k.d.size * k.r(0.9F, 1.1F); const bool bud = k.r() < 0.18F * k.d.buds;
        // An urn of overlapping scales with brown fringes
        k.bead(f, 0.0185F * size, 0.0062F * size, stem, leafy, 0.35F); Petal sc; sc.length = 0.0080F * size; sc.width = 0.0052F * size; sc.foot = 0.9F; sc.widest = 0.4F; sc.round = 0.1F; sc.cup = 1.2F; sc.cupTip = 0.8F; sc.detail = 0.4F; sc.tint = Tint::plain(0x8FA878, 0x86A070, 0x6A4A34, 0.35F); sc.tint.edge = hex(0x5E4030); sc.tint.edges = 0.7F;
        for (int row = 0; row < 4; ++row) { const float h = 0.0015F + 0.0032F * static_cast<float>(row); sc.lift = h * size; sc.radius = (row == 0 ? 0.0040F : row == 3 ? 0.0055F : 0.0060F) * size; sc.rise = std::lerp(0.65F, 0.02F, static_cast<float>(row) / 3.0F); sc.bend = -0.25F; k.whorl(f, 8, sc, 0.39F * static_cast<float>(row % 2), 0.04F); }
        f.at = f.at + f.y * (0.0165F * size); const Tint blue = tint(k, 0x6E78E0, 0x3552DC, 0x3E62EC, 0.62F);
        if (!bud) { const int c = 10; for (int q = 0; q < c; ++q) { // each outer one is a small trumpet that splits into long teeth
            const float a = kTurn * static_cast<float>(q) / static_cast<float>(c) + k.r(-0.12F, 0.12F), rise = k.r(0.85F, 1.25F); const Float3 o = f.x * std::cos(a) + f.z * std::sin(a), way = unit3(f.y * std::cos(rise) + o * std::sin(rise)); const Line t = k.rod(f.at + o * 0.002F, mix(f.y, way, 0.6F), way, 0.0125F * size, 0.4F); k.stem(t, 0.00045F * size, 0.0011F * size, blue.low, blue.mid, kPetalSkin, 5);
            const Frame g = looking(t.at(1.0F), t.way(1.0F), f.y); Petal z; z.length = 0.0165F * size; z.width = 0.0052F * size; z.foot = 0.55F; z.widest = 0.42F; z.round = 0.05F; z.rise = 0.42F; z.bend = 0.35F; z.cup = 0.6F; z.cupTip = 0.3F; z.radius = 0.0008F; z.detail = 0.55F; z.tint = blue; k.whorl(g, 7, z, 0.2F, 0.16F); } }
        const Float3 violet = other(k, 0x5A2C9C); k.stamens(f, bud ? 9 : 26, (bud ? 0.009F : 0.0150F) * size, bud ? 0.25F : 0.75F, 0.00042F, 0.0050F * size, violet, centre(k, 0x3A1C6C), 0.0028F * size, 0.25F);
    }
}
// ---- Of the woods and wet meadows ------------------------------------------------------------------------------------
void columbine(K& k) {
    const int n = many(k, 5, k.d.stems); const Float3 leafy = green(k, 0x5C8456), stem = green(k, 0x7A7448);
    const auto three = [&](Float3 at, Float3 out, Float3 up, float size) { // a leaflet of three rounded lobes
        for (const float a : {-0.80F, 0.0F, 0.80F}) { const Float3 x = unit3(cross3(out, up)), d = out * std::cos(a) + x * std::sin(a); Blade g; g.length = size * (a == 0.0F ? 1.0F : 0.88F); g.width = 0.78F * g.length; g.foot = 0.10F; g.widest = 0.68F; g.round = 0.9F; g.bend = 0.35F; g.fold = 0.35F; g.lobes = 0.0F; g.teeth = 0.0F; g.wave = 0.12F; g.color = leafy; k.leaf(facing(at, d, up + d * 0.05F), g); } };
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.09F); const float tall = 0.55F * k.d.tall * k.r(0.75F, 1.1F);
        for (int l = 0, c = many(k, 2, k.d.leaves); l < c; ++l) { const Float3 o = round_(k.r(0.0F, kTurn)); const Line st = k.rod(p.at, o * 0.6F + Float3{0, 1, 0}, o, tall * k.r(0.28F, 0.48F), 0.6F); k.stem(st, 0.0011F, 0.0009F, stem, stem, kPlainSkin, 5); for (const float a : {-1.2F, 0.0F, 1.2F}) { const Float3 x = cross3(o, Float3{0, 1, 0}), d = unit3(o * std::cos(a) + x * std::sin(a) + Float3{0, 0.25F, 0}); const Line w = k.rod(st.at(1.0F), d, Float3{0, 1, 0}, 0.032F, -0.1F); k.stem(w, 0.0008F, 0.0006F, stem, stem, kPlainSkin, 4); three(w.at(1.0F), unit3(Float3{d.x, 0.05F, d.z}), {0, 1, 0}, 0.030F * k.r(0.85F, 1.15F)); } }
        const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.25F * p.lean), p.out, tall, 0.15F, 1.2F, 0.04F); k.stem(s, 0.0018F, 0.0010F, stem, mix(stem, hex(0x8C3A30), 0.4F), kPlainSkin, 6);
        for (int h = 0, c = many(k, 3, k.d.flowers); h < c; ++h) {
            const float at = 1.0F - 0.17F * static_cast<float>(h); const Float3 o = round_(static_cast<float>(h) * 2.4F + static_cast<float>(i) * 1.7F); if (h > 0) three(s.at(at), unit3(o + Float3{0, 0.3F, 0}), {0, 1, 0}, 0.018F);
            const Line arc = k.rod(s.at(at), s.way(at) + o * 0.35F, o, 0.085F * k.r(0.8F, 1.1F), 2.65F, 1.7F); k.stem(arc, 0.0008F, 0.0007F, stem, hex(0x8C4A3A), kPlainSkin, 5); const Frame f = looking(arc.at(1.0F), mix(arc.way(1.0F), Float3{0, -1, 0}, 0.5F)); const float size = k.d.size * k.r(0.9F, 1.1F); const Tint red = tint(k, 0xA81C22, 0xCE2C30, 0xD84038, 0.55F);
            for (int q = 0; q < 5; ++q) { // five petals run back into long spurs that hold the nectar
                const float a = kTurn * static_cast<float>(q) / 5.0F + 0.31F; const Float3 d = f.x * std::cos(a) + f.z * std::sin(a); const Frame g = looking(f.at + d * (0.0042F * size) + f.y * (0.0105F * size), f.y * -1.0F + d * 0.10F, d); Bell sp; sp.length = 0.0285F * size; sp.r = {0.0040F * size, 0.0036F * size, 0.0026F * size, 0.0017F * size, 0.0011F * size, 0.0013F * size}; sp.lobes = 0; sp.bend = -0.25F; sp.tint = red; std::swap(sp.tint.low, sp.tint.high); sp.detail = 0.6F; k.bell(g, sp); k.bead(looking(g.at + g.y * (0.0272F * size) + g.x * 0.0030F * size, g.y), 0.0032F * size, 0.0014F * size, red.low, red.low, 0.1F, kPetalSkin);
                Petal lip; lip.length = 0.0085F * size; lip.width = 0.0080F * size; lip.foot = 0.85F; lip.widest = 0.35F; lip.round = 0.9F; lip.rise = 0.12F; lip.radius = 0.0068F * size; lip.lift = 0.0090F * size; lip.cup = 1.3F; lip.cupTip = 0.7F; lip.detail = 0.6F; const Float3 y = other(k, 0xEBD24A); lip.tint.low = mix(red.mid, y, 0.5F); lip.tint.mid = y; lip.tint.high = y * 1.08F; k.petal(f, a, lip); }
            Petal sep; sep.length = 0.0175F * size; sep.width = 0.0090F * size; sep.foot = 0.45F; sep.widest = 0.4F; sep.round = 0.1F; sep.rise = 0.55F; sep.bend = 0.25F * k.d.open; sep.cup = 0.4F; sep.radius = 0.0022F * size; sep.tint = red; sep.tint.high = mix(red.high, hex(0xC8A060), 0.35F); sep.detail = 0.8F; k.whorl(f, 5, sep, 0.31F + kPi / 5.0F, 0.06F);
            k.stamens(looking(f.at + f.y * (0.004F * size), f.y), 26, 0.026F * size, 0.10F, 0.00022F, 0.0019F * size, hex(0xE8D880), centre(k, 0xE0C030), 0.0014F * size);
        }
    }
}
void trillium(K& k) {
    const int n = many(k, 5, k.d.stems); const Float3 leafy = green(k, 0x4C7A3A), stem = green(k, 0x7E9A58);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.17F); const float tall = 0.24F * k.d.tall * k.r(0.8F, 1.15F), start = k.r(0.0F, kTurn), big = k.r(0.85F, 1.1F); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * (0.18F * p.lean), p.out, tall, 0.05F); k.stem(s, 0.0030F, 0.0026F, hex(0x8C7A58), stem); const Float3 top = s.at(1.0F), up = s.way(1.0F);
        for (int l = 0; l < 3; ++l) { const Float3 o = round_(start + kTurn * static_cast<float>(l) / 3.0F); Blade g; g.length = 0.125F * big * k.r(0.94F, 1.06F); g.width = 0.76F * g.length; g.foot = 0.10F; g.widest = 0.42F; g.round = 0.18F; g.bend = 0.55F; g.fold = 0.30F; g.wave = 0.07F; g.waves = 3; g.color = leafy; k.leaf(facing(top, o + up * 0.32F, up - o * 0.2F), g); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Line neck = k.rod(top, up, round_(start + 0.5F), 0.050F, k.r(0.35F, 0.75F)); k.stem(neck, 0.0018F, 0.0016F, stem, stem); const Frame f = looking(neck.at(1.0F), unit3(neck.way(1.0F) + Float3{0, 0.1F, 0.25F})); const float size = k.d.size * big;
        Petal sep; sep.length = 0.040F * size; sep.width = 0.0135F * size; sep.foot = 0.6F; sep.widest = 0.35F; sep.round = 0.05F; sep.rise = 1.15F; sep.bend = 0.35F; sep.cup = 0.5F; sep.tint = Tint::plain(0x6E9A48, 0x7AA452, 0x6E9A48, 0.4F); k.whorl(f, 3, sep, kPi / 3.0F, 0.05F);
        Petal t; t.length = 0.058F * size; t.width = 0.041F * size; t.foot = 0.30F; t.widest = 0.55F; t.round = 0.45F; t.rise = 0.72F; t.bend = 0.95F * k.d.open; t.bendAt = 0.9F; t.cup = 0.55F; t.cupTip = -0.15F; t.ruffle = 0.20F; t.waves = 5; t.radius = 0.002F; t.detail = 1.3F; t.tint = tint(k, 0xDCE4C8, 0xF4F4EE, 0xF6F6F2, 0.55F); t.tint.line = hex(0xD6D8CC); t.tint.lines = 0.55F * k.d.veins; t.tint.lineCount = 4; k.whorl(f, 3, t, 0.0F, 0.05F);
        k.bead(f, 0.010F * size, 0.0040F * size, hex(0xD8E0B8), hex(0xE8ECCC), 0.3F); k.stamens(f, 6, 0.013F * size, 0.42F, 0.0006F, 0.0125F * size, hex(0xE8E8C0), centre(k, 0xEBB81C), 0.0035F * size);
    }
}
void lily_of_the_valley(K& k) {
    const int n = many(k, 7, k.d.stems); const Float3 leafy = green(k, 0x3E7432), stem = green(k, 0x7CA04C);
    for (int i = 0; i < n; ++i) {
        const Place p = place(k, i, n, 0.11F); const float big = k.r(0.82F, 1.12F), a0 = k.r(0.0F, kTurn);
        for (int l = 0, c = many(k, 2, k.d.leaves); l < c; ++l) { const Float3 o = round_(a0 + kPi * static_cast<float>(l) + k.r(-0.3F, 0.3F)); Blade g; g.length = 0.195F * big * k.r(0.88F, 1.08F) * k.d.tall; g.width = 0.29F * g.length; g.foot = 0.14F; g.widest = 0.48F; g.round = 0.18F; g.bend = 0.75F; g.fold = 0.75F; g.color = leafy; g.skin = kLineLeaf; const Line st = k.rod(p.at, Float3{0, 1, 0} + o * 0.10F, o, 0.035F, 0.1F); k.stem(st, 0.0022F, 0.0018F, hex(0xB0A888), stem, kPlainSkin, 6); k.leaf(facing(st.at(0.95F), Float3{0, 1, 0} + o * 0.30F, o * -1.0F + Float3{0, 0.3F, 0}), g); }
        if (static_cast<float>(i) >= static_cast<float>(n) * k.d.flowers) continue;
        const Float3 lean = round_(k.r(0.6F, 2.2F)); const Line s = k.rod(p.at, Float3{0, 1, 0} + p.out * 0.08F, lean, 0.185F * big * k.d.tall, 0.62F, 2.4F); k.stem(s, 0.0013F, 0.0006F, stem * 0.9F, stem, kPlainSkin, 6); const int c = many(k, 10, 1.0F);
        for (int h = 0; h < c; ++h) {
            const float t = static_cast<float>(h) / static_cast<float>(c), at = 0.44F + 0.56F * std::pow(t, 0.9F), size = k.d.size * std::lerp(1.05F, 0.55F, t * t); const Float3 o = unit3(lean + cross3(Float3{0, 1, 0}, lean) * (h % 2 == 0 ? 0.75F : -0.75F)); const Line hang = k.rod(s.at(at), s.way(at) + o * 0.9F, o, 0.0125F * std::max(size, 0.6F), 1.9F, 1.1F); k.stem(hang, 0.00042F, 0.00036F, stem, stem, kPlainSkin, 4);
            const Frame f = looking(hang.at(1.0F), mix(hang.way(1.0F), Float3{0, -1, 0}, 0.72F)); if (t > 0.84F) { k.bead(f, 0.0040F * size, 0.0021F * size, hex(0xC4D4A0), hex(0xE4EAD0), 0.1F, kPetalSkin); continue; }
            Bell q; q.length = 0.0068F * size; q.r = {0.0010F * size, 0.0031F * size, 0.0042F * size, 0.0044F * size, 0.0039F * size, 0.0041F * size}; q.lobes = 6; q.lobe = 0.20F; q.curl = 0.60F; q.tint = tint(k, 0xE6ECD4, 0xF5F5EE, 0xF7F7F2, 0.62F); q.inner = q.tint; q.inner.low = hex(0xD0D8B8); q.lined = true; k.bell(f, q); k.stamens(f, 6, 0.0032F * size, 0.45F, 0.00025F, 0.0014F * size, hex(0xF0F0D8), centre(k, 0xE0D080), 0.0010F * size);
        }
    }
}
} // namespace

const std::vector<FlowerKind>& spring_and_meadow() {
    static const std::vector<FlowerKind> kinds{
        {"daffodil", 0.38F, daffodil, 0.0F}, {"snowdrop", 0.13F, snowdrop, 0.0F}, {"crocus", 0.10F, crocus, 0.1F}, {"yellow-iris", 0.95F, [](K& k) { iris(k, true); }}, {"siberian-iris", 0.85F, [](K& k) { iris(k, false); }}, {"foxglove", 1.15F, foxglove, 1.2F}, {"lupine", 0.90F, lupine, 1.1F}, {"coneflower", 0.85F, coneflower, 1.1F}, {"black-eyed-susan", 0.65F, black_eyed_susan, 1.8F}, {"cornflower", 0.65F, cornflower, 1.0F}, {"columbine", 0.55F, columbine, 0.5F}, {"trillium", 0.30F, trillium, 0.0F}, {"lily-of-the-valley", 0.20F, lily_of_the_valley, 0.0F}};
    return kinds;
}

std::vector<std::string> flower_names() { std::vector<std::string> names; for (const auto* list : {&spring_and_meadow(), &meadow_and_tropics()}) for (const FlowerKind& q : *list) names.emplace_back(q.name); return names; }

bool grow_flower(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, const Bends& bends, std::string* error) {
    const std::string name = spec.species.substr(7U); const FlowerKind* kind = nullptr;
    for (const auto* list : {&spring_and_meadow(), &meadow_and_tropics()}) for (const FlowerKind& q : *list) if (name == q.name) kind = &q;
    if (kind == nullptr) { std::string known; for (const std::string& q : flower_names()) known += (known.empty() ? "" : ", ") + q; set_error(error, "no flower is called '" + name + "'; there are " + known); return false; }
    const bool film = spec.quality == PlantQuality::Film; FlowerDials d; d.bends = bends; float map = film ? 1024.0F : 256.0F;
    struct Dial { const char* key; float* value; float low, high; };
    for (const Dial& q : {Dial{"flowers", &d.flowers, 0, 6}, {"flower_size", &d.size, 0.1F, 6}, {"open", &d.open, 0, 1.5F}, {"stems", &d.stems, 0.1F, 12}, {"leaves", &d.leaves, 0, 6}, {"leaf_size", &d.leafSize, 0.1F, 5}, {"leaf_width", &d.leafWidth, 0.1F, 5}, {"tall", &d.tall, 0.2F, 5}, {"spread", &d.spread, 0.1F, 10}, {"droop", &d.droop, -1, 4}, {"ruffle", &d.ruffle, 0, 5}, {"buds", &d.buds, 0, 4}, {"vary", &d.vary, 0, 4}, {"veins", &d.veins, 0, 3}, {"hairs", &d.hairs, 0, 4}, {"pale", &d.pale, 0, 1}, {"dark", &d.dark, 0, 1}, {"wilt", &d.wilt, 0, 1}, {"map", &map, 64, 4096}}) if (!take_number(settings, q.key, *q.value, q.low, q.high, error)) return false;
    constexpr std::array<const char*, 4> kColors{"petal_color", "second_color", "centre_color", "leaf_color"};
    for (std::size_t i = 0; i < 4U; ++i) { d.own[i] = settings.contains(kColors[i]); if (!take_color(settings, kColors[i], d.color[i], error)) return false; }
    const auto look = std::make_shared<LeafLook>(); if (!look->read(settings, d, kind->down, error)) return false; look->seed = spec.seed * 53U + 11U; look->texels = std::max(256U, 2U * std::bit_floor(static_cast<std::uint32_t>(map)));
    out.materials = flower_skins(std::bit_floor(static_cast<std::uint32_t>(map)), spec.seed * 31U + 7U, d.veins);
    for (int l = 0; l < 4; ++l) { Builder b{kFlowerSkins}; FlowerKit k{b, spec.seed, d, l, film}; k.look = look; k.freshen = true; kind->grow(k); out.levels.push_back(b.take()); }
    look->dress(out.materials, out.autumn, 0.35F);
    if (spec.heightMeters > 0.0F) { const float s = spec.heightMeters / kind->height; for (PlantLevel& l : out.levels) for (PlantVertex& v : l.vertices) { v.x *= s; v.y *= s; v.z *= s; } }
    out.autumn.still = false; return true;
}
} // namespace dve::vegetation
