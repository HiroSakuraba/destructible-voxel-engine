// woodland:NAME, birches and aspens as they stand in a wood: one slender trunk (or a few), fine limbs, and long thin twigs that carry small leaves with air between them.
#include "bush_parts.hpp"

namespace dve::vegetation {
using namespace parts;
namespace {
struct Tree {
    const char* name; const char* bark; float height, foot;   // metres; radius of the trunk at the foot as a share of the height
    int trunks; float lean, crook, clear;                      // several trunks lean apart; the crown starts at this share of the height
    int limbs; float low, high, reach, full;                   // angle from upright of the lowest and of the highest limb; the longest as a share of the height; where in the crown it stands
    float bow, branch, twigs, twig, weep;                      // how far limbs bend over (below 0: up); side branches and twigs per metre; metres of a twig; share of the way down to hanging straight
    Blade leaf; Set set; float gap, angle, up, stalk;          // metres between leaves
    std::uint32_t young, old; float white;                     // of twigs and thin branches; limbs from this radius on wear the skin of the trunk
    float catkins; std::uint32_t catkin; std::array<float, 6> autumn; float wax, down;
};
Blade leaf_of(float length, float width, std::uint32_t color, float widest, float round, float teeth, float count, float bend = 0.35F) { Blade p = oval(length, width, hex(color), 0.34F, widest, round, 0.22F); p.fold = 0.22F; p.bend = bend; p.teeth = teeth; p.toothCount = count; p.ribPairs = 6; return p; }

const std::vector<Tree>& trees() {
    static constexpr std::array<float, 6> kGold{2.0F, 0.20F, 0, 0, 0.45F, 0.62F};
    static const std::vector<Tree> all{
        {"silver-birch", "birch", 15.0F, 0.0105F, 1, 0.03F, 0.040F, 0.17F, 54, 0.92F, 0.42F, 0.235F, 0.30F, 0.75F, 3.75F, 9.10F, 0.88F, 0.86F, leaf_of(0.058F, 0.044F, 0x4E7834, 0.30F, 0.0F, 0.12F, 14), Set::Spiral, 0.030F, 1.05F, 0.10F, 0.016F, 0x4A3029, 0x5A4238, 0.026F, 0.10F, 0x8A8A48, kGold, 0.30F, 0.05F},
        {"old-silver-birch", "old-birch", 19.0F, 0.0148F, 1, 0.05F, 0.075F, 0.20F, 57, 1.05F, 0.45F, 0.255F, 0.35F, 0.95F, 3.60F, 8.40F, 1.21F, 0.95F, leaf_of(0.060F, 0.045F, 0x4A7234, 0.30F, 0.0F, 0.12F, 14), Set::Spiral, 0.032F, 1.05F, 0.10F, 0.016F, 0x4A3029, 0x5A4238, 0.030F, 0.10F, 0x8A8A48, kGold, 0.30F, 0.0F},
        {"paper-birch", "paper-birch", 17.0F, 0.0112F, 2, 0.10F, 0.040F, 0.24F, 46, 0.85F, 0.40F, 0.215F, 0.35F, 0.30F, 3.90F, 9.80F, 0.51F, 0.42F, leaf_of(0.087F, 0.060F, 0x4F7E36, 0.36F, 0.05F, 0.11F, 16), Set::Spiral, 0.037F, 1.00F, 0.25F, 0.018F, 0x4A3228, 0x6A4636, 0.030F, 0.08F, 0x8C8448, kGold, 0.25F, 0.1F},
        {"yellow-birch", "yellow-birch", 18.0F, 0.0120F, 1, 0.03F, 0.045F, 0.26F, 43, 1.20F, 0.50F, 0.245F, 0.32F, 0.25F, 3.90F, 9.80F, 0.51F, 0.40F, leaf_of(0.103F, 0.056F, 0x4C7A34, 0.44F, 0.05F, 0.10F, 20), Set::Ranks, 0.038F, 0.95F, 0.35F, 0.010F, 0x5A4630, 0x7E6A4C, 0.030F, 0.06F, 0x8A7844, kGold, 0.20F, 0.4F},
        {"black-birch", "black-birch", 16.0F, 0.0125F, 1, 0.03F, 0.045F, 0.24F, 43, 1.15F, 0.48F, 0.240F, 0.34F, 0.25F, 3.90F, 9.80F, 0.48F, 0.38F, leaf_of(0.099F, 0.052F, 0x467434, 0.44F, 0.05F, 0.09F, 22), Set::Ranks, 0.038F, 0.95F, 0.35F, 0.010F, 0x44302A, 0x57463A, 0.030F, 0.06F, 0x7E7844, kGold, 0.30F, 0.1F},
        {"river-birch", "river-birch", 15.0F, 0.0100F, 3, 0.20F, 0.060F, 0.20F, 49, 0.95F, 0.42F, 0.225F, 0.38F, 0.55F, 3.90F, 9.52F, 0.68F, 0.66F, leaf_of(0.072F, 0.049F, 0x486E36, 0.38F, 0.0F, 0.15F, 12), Set::Spiral, 0.034F, 1.00F, 0.18F, 0.012F, 0x5A3A2C, 0x7E5A46, 0.018F, 0.05F, 0x8A8048, kGold, 0.30F, 0.3F},
        {"gray-birch", "gray-birch", 9.0F, 0.0085F, 3, 0.22F, 0.055F, 0.16F, 40, 0.95F, 0.45F, 0.200F, 0.28F, 0.45F, 4.50F, 11.20F, 0.51F, 0.62F, leaf_of(0.067F, 0.050F, 0x4E7434, 0.26F, 0.0F, 0.13F, 16), Set::Spiral, 0.034F, 1.05F, 0.12F, 0.020F, 0x4A3628, 0x5E5044, 0.018F, 0.08F, 0x86804A, kGold, 0.45F, 0.0F},
        {"quaking-aspen", "aspen", 15.0F, 0.0092F, 1, 0.02F, 0.030F, 0.40F, 46, 1.15F, 0.50F, 0.150F, 0.42F, -0.25F, 4.50F, 12.60F, 0.33F, 0.10F, leaf_of(0.053F, 0.052F, 0x6C9642, 0.46F, 0.45F, 0.05F, 22, 0.15F), Set::Spiral, 0.024F, 1.15F, 0.05F, 0.026F, 0x6A5A48, 0x8A8674, 0.012F, 0, 0, {2.4F, 0.35F, 0, 0, 0.15F, 0.45F}, 0.40F, 0.0F},
        {"young-aspen", "young-aspen", 9.0F, 0.0078F, 1, 0.02F, 0.025F, 0.36F, 38, 1.05F, 0.45F, 0.155F, 0.35F, -0.25F, 5.10F, 14.00F, 0.29F, 0.05F, leaf_of(0.055F, 0.054F, 0x739E46, 0.46F, 0.45F, 0.05F, 22, 0.15F), Set::Spiral, 0.024F, 1.15F, 0.05F, 0.026F, 0x6A5A48, 0x8A8674, 0.010F, 0, 0, {2.4F, 0.30F, 0, 0, 0.10F, 0.40F}, 0.40F, 0.0F},
        {"old-aspen", "old-aspen", 21.0F, 0.0132F, 1, 0.03F, 0.050F, 0.42F, 46, 1.20F, 0.55F, 0.175F, 0.48F, -0.10F, 3.90F, 10.50F, 0.40F, 0.15F, leaf_of(0.056F, 0.054F, 0x68923E, 0.46F, 0.45F, 0.05F, 22, 0.15F), Set::Spiral, 0.024F, 1.15F, 0.05F, 0.026F, 0x6A5A48, 0x8A8674, 0.014F, 0, 0, {2.4F, 0.40F, 0, 0, 0.2F, 0.45F}, 0.40F, 0.0F}};
    return all;
}

class Wood_ {
public:
    Wood_(BushKit& to, const Tree& tree) : k(to), t(tree), h(tree.height * to.d.tall), foot(tree.foot * h * to.d.stems) {
        k.form.height = h; k.form.reach = t.reach * h * k.d.spread; const float low = t.clear * h; middle = {0, 0.5F * (h + low), 0}; half = 0.5F * (h - low); k.coarse = 7.0F; k.simpler = k.film ? 2 : 3;
    }
    void grow() {
        for (int i = 0; i < t.trunks; ++i) stand(i);
        for (const Wood& q : k.wood) if (q.level > 0) limb(q);
        if (!(k.w.bloom >= 0.99F)) for (const Shoot& s : k.shoots) dress(s);
    }
private:
    BushKit& k; const Tree& t; float h, foot; Float3 middle; float half{1};
    [[nodiscard]] float deep(Float3 p) const { const Float3 q{(p.x - middle.x) / k.form.reach, (p.y - middle.y) / half, (p.z - middle.z) / k.form.reach}; return std::max(0.0F, 1.0F - length3(q)); }
    [[nodiscard]] float hang(Float3 way, float share) { return share * std::acos(std::clamp(-way.y, -1.0F, 1.0F)) * k.r(0.70F, 1.05F) * k.d.droop; } // radians to turn down

    void twig(Float3 at, Float3 way, float length, float r) {
        const Line z = k.rod(at, way, t.weep > 0.2F ? Float3{0, -1, 0} : kUp, length, t.weep > 0.2F ? hang(unit3(way), std::min(1.0F, t.weep)) : 0.35F * k.r(0.3F, 1.4F), 0.75F, 0.8F * t.crook * k.w.crook); k.wood.push_back({z, std::clamp(r, 0.0013F, 0.0030F), 0.0007F, 3, k.r()});
        const Float3 tip = z.at(1.0F); k.shoots.push_back({z, unit3(z.way(1.0F) + (tip - middle) * (0.6F / std::max(k.form.reach, 0.1F))), std::clamp(tip.y / h, 0.0F, 1.0F), deep(tip)});
    }
    void twigs(const Line& on, float length, float from, float r0, float r1) {
        const int n = std::max(1, static_cast<int>(t.twigs * k.w.shoots * length * (1.0F - from) + k.r())); for (int j = 0; j <= n; ++j) { const bool end = j == n; const float s = end ? 1.0F : std::lerp(from, 0.98F, (static_cast<float>(j) + k.r(0.1F, 0.9F)) / static_cast<float>(n)), open = k.r(0.55F, 1.05F); const Float3 way = on.way(s), o = around(way, static_cast<float>(j) * 2.39996F + k.r(-0.5F, 0.5F)); twig(on.at(s), end ? way : unit3(way * std::cos(open) + o * std::sin(open)), t.twig * k.r(0.45F, 1.35F) * (end ? 0.8F : 1.0F), 0.6F * std::lerp(r0, r1, s)); }
    }
    void branches(const Line& on, float length, float r0, float r1, float from) {
        const int n = std::max(1, static_cast<int>(t.branch * k.w.branches * length * (1.0F - from) + k.r()));
        for (int j = 0; j <= n; ++j) { const bool end = j == n; const float s = end ? 1.0F : std::lerp(from, 0.95F, (static_cast<float>(j) + k.r(0.1F, 0.9F)) / static_cast<float>(n)), open = k.r(0.55F, 0.95F), len = std::clamp(length * k.r(0.28F, 0.50F) * (1.0F - 0.50F * s), 0.22F, 0.13F * h); const Float3 way = on.way(s), o = around(way, static_cast<float>(j) * 2.39996F + k.r(-0.5F, 0.5F)), go = end ? way : unit3(way * std::cos(open) + o * std::sin(open) + kUp * 0.12F); const float q0 = std::max((end ? 1.0F : 0.55F) * std::lerp(r0, r1, s), 0.0030F), q1 = std::max(0.35F * q0, 0.0014F);
            const Line b = k.rod(on.at(s), go, t.weep > 0.2F ? Float3{0, -1, 0} : kUp, len, t.weep > 0.2F ? hang(go, 0.42F * t.weep) : 0.3F * k.r(0.4F, 1.3F), 1.2F, t.crook * k.w.crook); k.wood.push_back({b, q0, q1, 2, k.r()}); twigs(b, len, 0.10F, q0, q1); }
    }
    void stand(int which) {
        const float a0 = kTurn * static_cast<float>(which) / static_cast<float>(t.trunks) + k.r(0.0F, 0.8F), own = which == 0 ? 1.0F : k.r(0.80F, 0.95F), tall = h * own, thick = foot * (t.trunks == 1 ? 1.0F : own); const Float3 to = round_(a0); const float soft_ = k.limber;
        k.limber = 0.10F; const Line trunk = k.rod(t.trunks == 1 ? kUp * -0.12F : to * (1.05F * foot) - kUp * 0.12F, unit3(kUp + to * (t.lean * k.r(0.7F, 1.3F))), t.trunks == 1 ? to * -1.0F : kUp, 0.985F * tall + 0.12F, 0.8F * t.lean, 1.2F, t.crook * k.w.crook); k.wood.push_back({trunk, thick, 0.05F * thick, 0, k.r()});
        const auto radius = [&](float s) { return thick * (0.035F + 0.965F * std::pow(1.0F - s, 0.86F)); };
        { // the trunk, wider at the foot
            const float metres = length_of(trunk), round = std::max(1.0F, std::round(kTurn * thick / k.barkWide)), along = std::max(1.0F, std::round(metres / k.barkTall)); const Float3 ref{1, 0, 0}; const float turn = k.r(0.0F, 6.0F); k.phase = 0;
            k.b.sheet(kBark, k.cut(26, 5), k.cut(110, 8), k.phase, [&](float u, float v) { const Float3 w = trunk.way(v), x = unit3(ref - w * dot3(ref, w)), y = cross3(w, x); const float up = v * metres - 0.12F, flare = 0.42F * std::exp(-std::max(0.0F, up) / (1.8F * thick)), rr = radius(v) * (1.0F + flare * (1.0F + 0.55F * std::sin(5.0F * kTurn * u + turn) + 0.40F * std::sin(3.0F * kTurn * u + 2.0F * turn))); return trunk.at(v) + (x * std::cos(kTurn * u) + y * std::sin(kTurn * u)) * rr; },
                [&](float, float v) { return k.paint(skin(radius(v)), 0.0F); }, [&](float u, float v) { return std::array<float, 2>{round * u + 0.31F * along * v, along * v}; }); // the grain winds round it, so that no mark stands above its own copy
        }
        const int n = std::max(3, static_cast<int>(static_cast<float>(t.limbs) * (t.trunks == 1 ? 1.0F : 1.5F / static_cast<float>(t.trunks)) + 0.5F));
        for (int i = 0; i < n; ++i) {
            const float s = (static_cast<float>(i) + k.r(0.1F, 0.9F)) / static_cast<float>(n), y = std::lerp(t.clear, 0.985F, std::pow(s, 0.92F)); float a = static_cast<float>(i) * 2.39996F + k.r(-0.45F, 0.45F); if (t.trunks > 1 && std::cos(a - a0) < -0.2F) a += 0.5F * kTurn; // away from the other trunks
            const float angle = std::lerp(t.low, t.high, s) * k.r(0.82F, 1.18F), wide = s < t.full ? std::lerp(0.70F, 1.0F, s / t.full) : std::max(0.10F, std::pow(1.0F - (s - t.full) / (1.0F - t.full), 0.72F)), length = k.form.reach * wide * k.r(0.72F, 1.12F) / std::max(0.55F, std::sin(angle)) * (t.trunks == 1 ? 1.0F : 0.85F);
            const Float3 o = round_(a); k.limber = 0.45F * soft_; const float here = radius(y), r0 = std::clamp(0.34F * here + 0.0014F * length, 0.0045F, 0.70F * here + 0.001F), r1 = std::max(0.16F * r0, 0.0018F); const Line l = k.rod(trunk.at(y), unit3(kUp * std::cos(angle) + o * std::sin(angle)), t.bow > 0.0F ? o - kUp * 0.6F : kUp, length, std::abs(t.bow) * k.r(0.6F, 1.3F) * (1.0F - 0.5F * s), 1.5F, t.crook * k.w.crook);
            k.limber = 0.8F * soft_; k.wood.push_back({l, r0, r1, 1, k.r()}); branches(l, length, r0, r1, 0.20F); k.limber = soft_;
        }
        twigs(k.rod(trunk.at(0.96F), trunk.way(0.96F), kUp, 0.05F * h, 0.0F), 0.05F * h, 0.0F, 0.004F, 0.002F);
    }
    [[nodiscard]] Float3 skin(float r) const { return mix(hex(t.old) * 1.9F, Float3{1, 1, 1}, soft(0.35F * t.white, t.white, r)); } // young wood is brown, whatever the trunk looks like
    void limb(const Wood& q) {
        const bool bark = q.r0 > 0.0085F; k.phase = static_cast<std::uint32_t>(q.phase * 250.0F); const Rolls dice{static_cast<std::uint32_t>(q.phase * 16777215.0F) * 2U + 1U}; Rolls own = dice; const float left = own();
        if (q.level == 3 && ((k.tier == 2 && left > 0.5F) || (k.tier == 3 && left > 0.16F))) return;
        k.limb(q.line, q.r0, q.r1, bark ? skin(q.r0) : q.level == 3 ? mix(hex(t.old), hex(t.young), 0.7F) : hex(t.old), bark ? skin(q.r1) : hex(t.young), bark);
    }
    void dress(const Shoot& s) {
        Blade p = t.leaf; if (k.d.own[3]) p.color = k.d.color[3]; const float length = length_of(s.line); const int n = std::max(3, static_cast<int>(length / t.gap)); const float own = k.r(0.88F, 1.13F); p.color = p.color * own; k.leaves(s.line, n, t.set, p, 0.10F, t.angle, t.up, t.stalk);
        if (t.catkins > 0.0F && k.w.fruit > 0.0F) { const BushKit::Own keep(k); if (k.r() < t.catkins * k.w.fruit && k.tier < 2) { const float long_ = k.r(0.020F, 0.032F), at = k.r(0.35F, 0.95F); const Float3 from = s.line.at(at); k.new_leaf(); const Float3 color = hex(t.catkin) * k.r(0.85F, 1.15F); k.b.tube(kPlainSkin, [&](float v) { return from + Float3{0.004F * std::sin(3.0F * v), -(0.012F + long_) * v, 0.0F}; }, 0.0030F, 0.0026F, 6, 5, k.phase, [&](float, float v) { return k.paint(v < 0.25F ? color * 0.7F : color, 0.2F); }); } }
    }
};
void woodland(BushKit& k) { for (const Tree& t : trees()) if (k.kind->name == std::string_view(t.name)) { Wood_(k, t).grow(); return; } }
} // namespace

const std::vector<BushKind>& woodland_trees() {
    static const std::vector<BushKind> all = [] { std::vector<BushKind> v; for (const Tree& t : trees()) { BushKind q{t.name, t.height, t.bark, 1.0F, t.wax, t.autumn, woodland, t.down}; q.tile = std::max(0.6F, 0.05F * std::round(20.0F * kTurn * t.foot * t.height)); v.push_back(q); } return v; }(); return all;
}
} // namespace dve::vegetation
