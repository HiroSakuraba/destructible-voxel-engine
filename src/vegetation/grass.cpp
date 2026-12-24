// Grasses and sedges with their heads, from tight and green in spring, through flowering, to ripe and then open and
// empty. One number, `stage`, moves a plant through the year. Phacelia and fiddleneck coil their heads and are here too.
#include "plant_builder.hpp"

namespace dve::vegetation {
namespace {
struct GrassKind {
    const char* name; char head;                    // s spike, b brome, c burs, f brush, p plume, a airy, d sedge, m mace sedge, h coils, 0 none
    float height; int blades; float blade, width, arch; int stems, nodes; // metres; arch: how far blades bow over, in radians; blades on every stalk
    float length; int count; float size; int florets; float awn, hairs;    // of the head: length, spikelets, length of one, its florets, awns, silk
    char stripe;                                     // e pale edges, m pale middle, l lines, z bands, r red tips, blank
    std::uint32_t leaf, leaf2, autumn, young, flower, ripe, late, anther; float nod, waxy;
};
constexpr GrassKind K[] = {
    {"wheat", 's', .85F, 5, .24F, .013F, 1.2F, 7, 3, .085F, 21, .0125F, 4, .065F, 0, ' ', 0x55723A, 0x7E9660, 0xC4A05A, 0x7C9450, 0x9AA866, 0xD0AC62, 0xB9A075, 0xD8C860, .25F, .45F},
    {"barley", 's', .75F, 5, .22F, .012F, 1.3F, 8, 3, .080F, 26, .0105F, 1, .115F, 0, ' ', 0x5E7F3E, 0x86A262, 0xCDAE66, 0x8FA65A, 0xA9B66C, 0xDCBC74, 0xC2AA7C, 0xD9CC6A, .95F, .40F},
    {"rescue-brome", 'b', .65F, 26, .30F, .0070F, 1.3F, 9, 2, .20F, 13, .032F, 9, .003F, 0, ' ', 0x4F7A2C, 0x7DA050, 0xBFA268, 0x5E8C34, 0x79A044, 0xC9B07A, 0xBDA988, 0xD6C870, 1.1F, .25F},
    {"oat-grass", 'b', .95F, 24, .30F, .0060F, 1.3F, 9, 2, .24F, 26, .020F, 3, .032F, 0, ' ', 0x587C34, 0x80A050, 0xC8AB6C, 0x7C9A50, 0x9CAA64, 0xDCC48A, 0xC9B58E, 0xCDBB55, .9F, .2F},
    {"sandbur", 'c', .42F, 20, .16F, .0060F, 1.3F, 8, 2, .070F, 15, .0075F, 3, 0, .4F, 'r', 0x688C3C, 0x8CA856, 0xC0A468, 0x86A04E, 0xA85A5C, 0xC9A268, 0xA58E68, 0x5C3848, .25F, .15F},
    {"foxtail", 'f', .60F, 16, .22F, .0095F, 1.4F, 8, 3, .075F, 190, .0026F, 1, .0085F, 0, ' ', 0x5B8434, 0x7FA44E, 0xC7A862, 0x86AA4C, 0x9CB45A, 0xCDAE68, 0xBCA680, 0x6A3A58, 1.0F, .15F},
    {"fountain-grass", 'f', .75F, 150, .60F, .0050F, 2.2F, 26, 0, .13F, 210, .0050F, 1, .026F, .3F, ' ', 0x5A7E3E, 0x7E9A58, 0xD0A24C, 0x8C9860, 0xC2A8A0, 0xD8C4A6, 0xCFC0A8, 0x8A4A68, .8F, .2F},
    {"white-fountain", 'f', .55F, 130, .45F, .0040F, 2.2F, 24, 0, .085F, 190, .0055F, 1, .030F, .8F, ' ', 0x668A4C, 0x8AA668, 0xD3B56A, 0xB4C096, 0xEFEADC, 0xF2EADB, 0xE2D8C4, 0xC0A060, .7F, .2F},
    {"purple-fountain", 'f', .95F, 120, .65F, .0080F, 2.1F, 18, 0, .23F, 260, .0050F, 1, .022F, .2F, ' ', 0x4E2030, 0x6E3444, 0x9A6A48, 0x7A3448, 0xB0607A, 0xC49A90, 0xBCA494, 0xE0B050, 1.1F, .4F},
    {"hare-tail", 'f', .38F, 46, .16F, .0065F, 1.3F, 14, 1, .028F, 170, .0060F, 1, .012F, 1.0F, ' ', 0x7C9A5C, 0x98B078, 0xCDB680, 0xB6C692, 0xEDE8D2, 0xF0E6CC, 0xE2D6BC, 0xD8B850, .5F, 0},
    {"maiden-grass", 'p', 1.7F, 170, 1.15F, .0095F, 1.9F, 15, 3, .27F, 16, .0052F, 1, .004F, .7F, 'm', 0x4E7434, 0xCBD6B4, 0xD29A3E, 0x9A4C48, 0xA85860, 0xD6BFA6, 0xD8CAB4, 0xB07038, .6F, .3F},
    {"variegated-maiden", 'p', 1.5F, 140, 1.0F, .0130F, 2.1F, 7, 3, .24F, 14, .0052F, 1, .004F, .7F, 'e', 0x5C8440, 0xE6E8C6, 0xDDB45E, 0xA05048, 0xAC6462, 0xD8C2A8, 0xD8CAB4, 0xB07038, .6F, .3F},
    {"morning-light", 'p', 1.4F, 240, 1.0F, .0052F, 1.7F, 8, 3, .22F, 13, .0050F, 1, .004F, .7F, 'e', 0x648656, 0xE4E8D2, 0xD8B66C, 0x9E4E50, 0xAC5E66, 0xD6C0AC, 0xD8CAB4, 0xB07038, .6F, .3F},
    {"zebra-grass", 'p', 1.6F, 130, 1.0F, .0135F, 1.1F, 13, 4, .26F, 19, .0052F, 1, .004F, .7F, 'z', 0x447430, 0xE2D878, 0xD6A648, 0xA0504A, 0xAA6060, 0xD8C0A6, 0xD8CAB4, 0xB07038, .5F, .3F},
    {"giant-maiden", 'p', 2.6F, 40, 1.0F, .0290F, 1.9F, 14, 9, .33F, 18, .0055F, 1, .004F, .7F, 'm', 0x4C7838, 0xC6D4B0, 0xCFA152, 0x9C5048, 0xAC6A62, 0xD8C4AC, 0xD8CAB4, 0xB07038, .5F, .35F},
    {"pampas", 'p', 2.3F, 260, 1.6F, .0085F, 2.3F, 11, 1, .55F, 46, .0080F, 1, .004F, 1.4F, ' ', 0x68885A, 0x8EA47A, 0xC2AC74, 0xCDBE98, 0xEFE6D0, 0xEEE2C8, 0xDDD0B6, 0xC8A860, .45F, .2F},
    {"feather-reed", 'a', 1.35F, 150, .75F, .0055F, 1.1F, 34, 2, .24F, 15, .0046F, 1, .0015F, .35F, ' ', 0x3E7A2A, 0x66993F, 0xCFA650, 0x7C6A58, 0xC29A98, 0xD2B07C, 0xC6AC82, 0x7E5470, .18F, .2F},
    {"hair-grass", 'a', .95F, 220, .45F, .0025F, 1.7F, 30, 1, .30F, 12, .0042F, 2, .001F, .1F, ' ', 0x3C6E2C, 0x5C8C44, 0xC49C50, 0x8C9A5C, 0xC8B88C, 0xDCC284, 0xCDB68C, 0x8E6A88, .45F, .2F},
    {"moor-grass", 'a', 1.7F, 170, .55F, .0060F, 1.6F, 38, 1, .32F, 13, .0055F, 2, 0, 0, ' ', 0x547C34, 0x7C9A4E, 0xDCA230, 0x5C5040, 0x8A6848, 0xC08A34, 0xB68E50, 0x6C3C5C, .3F, .25F},
    {"indian-grass", 'a', 1.5F, 60, .45F, .0085F, 1.5F, 11, 4, .24F, 14, .0070F, 1, .013F, .7F, ' ', 0x5C7E50, 0x82A070, 0xD08838, 0x9A7840, 0xB67C34, 0xAA6A38, 0xA48460, 0xE8C420, .4F, .3F},
    {"common-reed", 'a', 2.4F, 0, .42F, .0260F, 1.4F, 16, 11, .30F, 20, .0120F, 4, .001F, 1.0F, ' ', 0x5C7C4A, 0x829C68, 0xCDAE6C, 0x5E3C44, 0x7E5250, 0xA27850, 0xBCA280, 0xA88040, .7F, .25F},
    {"ribbon-grass", 'a', .85F, 0, .24F, .0145F, 1.5F, 24, 6, .11F, 9, .0050F, 1, 0, 0, 'l', 0x4E7C3C, 0xEDEEDC, 0xD4C08C, 0x9AAC78, 0xCDC0A8, 0xDAC89C, 0xCDBC98, 0xC8B860, .1F, .3F},
    {"blood-grass", '0', .45F, 85, .46F, .0105F, .75F, 0, 0, 0, 0, 0, 0, 0, 0, 'r', 0x4E7C2C, 0xA00E1C, 0xB4502C, 0, 0, 0, 0, 0, 0, .35F},
    {"hakone", '0', .32F, 260, .34F, .0110F, 2.5F, 0, 0, 0, 0, 0, 0, 0, 0, 'l', 0x7C9C22, 0xE4DC4C, 0xD8954C, 0, 0, 0, 0, 0, 0, .3F},
    {"blue-fescue", 'a', .34F, 420, .22F, .0014F, .9F, 16, 0, .065F, 9, .0034F, 2, .001F, 0, ' ', 0x6E929C, 0x90B0B6, 0xBDAF88, 0x9CA88C, 0xC0B28A, 0xD0B67A, 0xC2AE84, 0xBC9C60, .3F, .6F},
    {"sedge", 'd', .45F, 150, .42F, .0042F, 1.7F, 9, 1, .10F, 4, .0034F, 1, 0, 0, ' ', 0x4E8432, 0x78A24C, 0xC6A65C, 0x86A852, 0xA6B058, 0xB08C4C, 0x9A8058, 0xE4D88C, .5F, .3F},
    {"blue-sedge", 'd', .40F, 170, .38F, .0048F, 1.8F, 9, 1, .10F, 4, .0030F, 1, 0, 0, ' ', 0x6A9A94, 0x8CB4AC, 0xB8AC7C, 0x7C9474, 0x5C4A48, 0x5A3C30, 0x6E5644, 0xE4D88C, .5F, .7F},
    {"sallow-sedge", 'd', .70F, 60, .55F, .0100F, 1.5F, 9, 2, .11F, 4, .0088F, 1, .004F, 0, ' ', 0x6C9A30, 0x94B84C, 0xCBAA54, 0x9CBC44, 0xB0C24C, 0xC2AA58, 0xA68E60, 0xE4D88C, .5F, .35F},
    {"mace-sedge", 'm', .65F, 55, .50F, .0085F, 1.6F, 9, 2, .09F, 3, .0150F, 1, 0, 0, ' ', 0x4E7E2E, 0x78A048, 0xC2A258, 0x84A848, 0x98B454, 0xB69C58, 0x9A855C, 0xE4D88C, .2F, .35F},
    {"phacelia", 'h', .60F, 0, .10F, .012F, 1.2F, 4, 5, .085F, 8, .0068F, 1, 0, 1.0F, ' ', 0x6C8450, 0x8CA06C, 0x9C8A64, 0x8C9A78, 0x9A84C8, 0x8C7468, 0x7C6A5C, 0x5C4490, .1F, 0},
    {"fiddleneck", 'h', .45F, 0, .09F, .008F, 1.1F, 6, 7, .080F, 4, .0070F, 1, 0, 1.0F, ' ', 0x64863C, 0x88A25C, 0xB09A68, 0x86A05C, 0xF09A14, 0xB4A478, 0x9C8C6C, 0xD87A10, .15F, 0}};

struct Dials { float stage{.35F}, vary{.10F}, stems{1}, blades{1}, height{1}, width{1}, arch{1}, awn{1}, silk{1}, open{1}, flowers{1}, head{1}, brown{1}, spread{1}; };
enum : std::uint32_t { kBlade, kPlain };

PlantMaterial paint_blade(const GrassKind& k, Float3 green, Float3 pale, float brown, std::uint32_t size, std::uint32_t salt) { // u across, v from the foot to the tip
    PlantMaterial m = paint_material(size, 0.01F, [&, salt, brown](float u, float v) {
        SurfaceTexel t; const float side = std::abs(u - 0.5F) * 2.0F, vein = 0.5F + 0.5F * std::cos(u * kTurn * 15.0F), fine = tile_noise(u * 40.0F, v * 60.0F, 40, 60, salt), large = tile_clouds(u, v, 3, 9, salt + 3U);
        const float mid = soft(0.10F, 0.03F, side); t.color = green * (0.78F + 0.30F * large + 0.14F * fine - 0.12F * vein); float light = 0.35F * mid;
        switch (k.stripe) {
        case 'm': light = std::max(light, soft(0.17F, 0.12F, side)); break;
        case 'e': light = std::max(soft(0.60F, 0.68F, side), 0.8F * soft(0.09F, 0.05F, side)); break;
        case 'l': { const float x = u * 9.0F + 0.25F * tile_noise(v * 6.0F, 0.5F, 6, 1, salt + 5U); const int n = static_cast<int>(std::floor(x)); light = tile_hash(n, 3, 64, 9, salt + 7U) > 0.5F ? soft(0.02F, 0.12F, std::min(x - std::floor(x), 1.0F - x + std::floor(x)) + 0.05F) : 0.0F; break; }
        case 'z': { const float y = v * 9.0F + 0.35F * tile_noise(v * 9.0F, 0.5F, 9, 1, salt + 9U) + 0.12F * (tile_noise(u * 30.0F, v * 9.0F, 30, 9, salt + 11U) - 0.5F), f = y - std::floor(y); light = std::max(light, soft(0.66F, 0.72F, f) * soft(0.97F, 0.91F, f) * soft(0.08F, 0.2F, v)); break; }
        case 'r': light = soft(0.10F, 0.65F, v + 0.25F * (large - 0.5F)); break;
        default: break;
        }
        t.color = mix(t.color, pale * (0.86F + 0.24F * fine), light);
        // The tips and here and there an edge dry first, behind a rusty line
        const float dry = v + 0.10F * (tile_noise(u * 9.0F, v * 14.0F, 9, 14, salt + 13U) - 0.5F) + 0.06F * side, from = 1.0F - 0.16F * brown;
        t.color = mix(t.color, Float3{0.36F, 0.13F, 0.03F}, 0.75F * soft(from - 0.05F, from, dry)); t.color = mix(t.color, Float3{0.50F, 0.37F, 0.20F} * (0.7F + 0.5F * fine), soft(from, from + 0.05F, dry));
        const Cells c = tile_cells(u * 8.0F, v * 60.0F, 8, 60, salt + 15U); if (c.code > 1.0F - 0.07F * brown) t.color = mix(t.color, Float3{0.22F, 0.09F, 0.03F}, 0.7F * soft(0.35F, 0.12F, c.first));
        t.height = 0.006F * vein + 0.010F * mid; t.roughness = std::lerp(0.62F, 0.44F, k.waxy); return t;
    });
    m.leaf = true; m.ages = false; m.wax = k.waxy; return m;
}

// A line through space, made of short steps
struct Path {
    std::vector<Float3> points;
    Float3 at(float t) const { const float x = std::clamp(t, 0.0F, 1.0F) * static_cast<float>(points.size() - 1U); const auto i = std::min(static_cast<std::size_t>(x), points.size() - 2U); return mix(points[i], points[i + 1U], x - static_cast<float>(i)); }
    Float3 way(float t) const { return unit3(at(std::min(t + 0.03F, 1.0F)) - at(std::max(t - 0.03F, 0.0F))); }
};
Float3 beside(Float3 way) { return unit3(cross3(way, std::abs(way.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0})); }

class Grower {
public:
    Grower(const GrassKind& kind, const Dials& dials, std::uint32_t seed, bool film) : k(kind), d(dials), seed_(seed), film_(film) {}
    void grow(Builder& b, int level);
private:
    GrassKind k; Dials d; std::uint32_t seed_; bool film_;
    // How one level is made: sides and steps of the parts, and the share of small parts that are kept, wider for it
    int tier_{}; float share_{1}, wide_{1};
    std::uint32_t phase_{}; float stage_{}, shine_{1};
    // The year of a head
    float open() const { return d.open * between({{0.0F, 0.02F}, {0.18F, 0.06F}, {0.38F, 0.55F}, {0.60F, 0.16F}, {0.78F, 0.30F}, {1.0F, 1.0F}}, stage_); }
    float flowering() const { return d.flowers * soft(0.20F, 0.34F, stage_) * soft(0.66F, 0.50F, stage_); }
    float empty() const { return soft(0.80F, 1.0F, stage_); }
    float fluff() const { return between({{0.0F, 0.15F}, {0.35F, 0.45F}, {0.75F, 1.0F}, {1.0F, 0.7F}}, stage_); }
    Float3 tone(float v = 0.0F) const { const float s = std::clamp(stage_ + v, 0.0F, 1.0F); return (s < 0.35F ? mix(hex(k.young), hex(k.flower), soft(0.10F, 0.35F, s)) : s < 0.7F ? mix(hex(k.flower), hex(k.ripe), soft(0.42F, 0.68F, s)) : mix(hex(k.ripe), hex(k.late), soft(0.8F, 1.0F, s))) * shine_; }
    std::uint32_t paint(Float3 c, float light = 0.45F) const { return pack_color(c, light); }
    void hair(Builder& b, Float3 at, Float3 way, float length, float width, Float3 c, float turn, float light = 0.7F) const { b.hair(kPlain, at, way, length, width, paint(c, light), phase_, turn); }
    void blade(Builder& b, Float3 at, Float3 out, float length, float width, float rise, float arch, Rolls r) const;
    void scale(Builder& b, Float3 at, Float3 way, Float3 out, float length, float width, Float3 color, Float3 edge, float awn, float hollow) const;
    void feather(Builder& b, Float3 at, Float3 way, float length, Rolls r) const;
    void anther(Builder& b, Float3 at, Float3 way, float size, Rolls r) const;
    void spikelet(Builder& b, Float3 at, Float3 way, Float3 out, std::uint32_t code, float size) const;
    void head(Builder& b, const Path& top, float length, std::uint32_t code) const;
    void coil(Builder& b, Float3 at, Float3 up, Float3 out, float length, std::uint32_t code) const;
    bool kept(std::uint32_t code) const { return share_ >= 1.0F || chance(code * 7919U + 13U) < share_; }
    float thick(float pixelsSafe) const { return pixelsSafe * wide_; }
};

void Grower::blade(Builder& b, Float3 at, Float3 out, float length, float width, float rise, float arch, Rolls r) const {
    // Rises, then bows over under its own weight; a twist shows the other side
    const float bend = arch * r(0.55F, 1.2F), twist = r(-1.2F, 1.2F), sway = r(-0.25F, 0.25F), where = r(1.3F, 2.6F), fold = r(0.25F, 0.6F); const Float3 across = unit3(cross3({0, 1, 0}, out)); Path p; Float3 q = at; constexpr int kSteps = 24; const float dead = d.brown * soft(0.75F, 1.0F, stage_ + r(-0.15F, 0.15F)), kink = r() < 0.12F + 0.35F * dead ? r(0.35F, 0.75F) : 2.0F;
    std::vector<float> angles; for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps; p.points.push_back(q); const float a = std::min(rise + bend * std::pow(t, where) + (t > kink ? 1.2F : 0.0F), 2.95F); angles.push_back(a); q = q + (out * std::sin(a) + Float3{0, std::cos(a), 0} + across * (sway * t)) * (length / kSteps); if (q.y < 0.003F) q.y = 0.003F + 0.001F * r(); }
    const int nu = film_ ? (tier_ == 0 ? 4 : 2) : (tier_ <= 1 ? 2 : 1), nv = std::array<int, 4>{film_ ? 18 : 7, film_ ? 9 : 5, 4, 3}[static_cast<std::size_t>(tier_)]; const float w = width * wide_; const std::uint32_t color = paint(Float3{1, 1, 1} * (shine_ * r(0.82F, 1.14F)), 0.50F);
    b.sheet(kBlade, nu, nv, phase_, [&](float u, float v) {
        const Float3 o = p.at(v), t = p.way(v); Float3 x = unit3(across - t * dot3(across, t)); const Float3 z = cross3(x, t); const float turn = twist * v * v; x = x * std::cos(turn) + z * std::sin(turn); const Float3 n = cross3(x, t);
        const float s = 2.0F * u - 1.0F, half = 0.5F * w * between({{0.0F, 0.55F}, {0.18F, 0.92F}, {0.45F, 1.0F}, {0.75F, 0.72F}, {1.0F, 0.015F}}, v);
        return o + x * (s * half) + n * (std::abs(s) * half * fold * (1.0F - 0.5F * v));
    }, [&](float, float v) { return v < 0.12F ? paint(mix(Float3{1.25F, 1.2F, 1.1F}, Float3{1, 1, 1}, v / 0.12F) * shine_, 0.5F) : color; }, [](float u, float v) { return std::array<float, 2>{0.02F + 0.96F * u, 0.01F + 0.98F * v}; });
}

// A husk: a little boat, its keel outwards
void Grower::scale(Builder& b, Float3 at, Float3 way, Float3 out, float length, float width, Float3 color, Float3 edge, float awn, float hollow) const {
    const Float3 x = unit3(cross3(way, out)), z = cross3(x, way); const int nu = tier_ == 0 && film_ ? 6 : 2, nv = tier_ == 0 && film_ ? 6 : tier_ <= 1 ? 3 : 2; const float w = width * wide_;
    b.sheet(kPlain, nu, nv, phase_, [&](float u, float v) {
        const float a = (u - 0.5F) * 2.5F, half = 0.5F * w * std::pow(std::max(0.0F, std::sin(std::numbers::pi_v<float> * std::min(1.0F, 0.10F + 0.90F * std::pow(v, 0.75F)))), 0.8F), belly = 0.10F * length * std::sin(std::numbers::pi_v<float> * v) * hollow;
        return at + way * (length * v) + x * (half * std::sin(a) * 1.05F) + z * (half * (std::cos(a) - 0.3F) * 0.9F * hollow + belly);
    }, [&](float u, float v) {
        const float s = std::abs(u - 0.5F) * 2.0F, vein = tier_ == 0 ? 0.85F + 0.15F * std::cos(u * kTurn * 3.0F) : 1.0F; return paint(mix(color * vein, edge, std::max(0.75F * soft(0.55F, 1.0F, s), 0.55F * soft(0.75F, 1.0F, v))), 0.40F);
    });
    if (awn > 0.0F && tier_ < 3) {
        const Float3 tip = at + way * (length * 0.96F), w1 = unit3(way + z * 0.10F); const float r = std::max(0.00016F, 0.004F * awn) * wide_;
        if (tier_ == 0 && film_) {
            const float bow = 0.10F * awn; b.tube(kPlain, [&](float t) { return tip + w1 * (awn * t) + z * (bow * t * t); }, r, r * 0.25F, 3, 4, phase_, [&](float, float v) { return paint(mix(color, edge, 0.3F + 0.5F * v), 0.6F); });
            for (int i = 0; i < 12; ++i) { const float t = (static_cast<float>(i) + 0.5F) / 12.0F, a = static_cast<float>(i) * 2.4F; hair(b, tip + w1 * (awn * t) + z * (bow * t * t), unit3(w1 + (x * std::cos(a) + z * std::sin(a)) * 0.5F), 0.0011F, r * 0.8F, edge, a); } // barbs
        } else hair(b, tip, w1, awn, r * 2.6F, mix(color, edge, 0.5F), 0.4F);
    }
}
void Grower::feather(Builder& b, Float3 at, Float3 way, float length, Rolls r) const { // the part that catches pollen
    const Float3 x = beside(way), y = cross3(way, x); const Float3 white{0.80F, 0.78F, 0.72F}; const float bow = r(-0.2F, 0.3F); const auto path = [&](float t) { return at + way * (length * t) + y * (bow * length * t * t); };
    b.tube(kPlain, path, length * 0.035F, length * 0.012F, 3, 3, phase_, [&](float, float) { return paint(white, 0.8F); }); const int n = tier_ == 0 ? 46 : 14;
    for (int i = 0; i < n; ++i) { const float t = 0.22F + 0.78F * (static_cast<float>(i) + 0.5F) / static_cast<float>(n), a = static_cast<float>(i) * 2.39996F; hair(b, path(t), unit3(way * 0.7F + x * std::cos(a) + y * std::sin(a)), length * r(0.14F, 0.26F) * (1.25F - 0.7F * t), length * 0.022F * wide_, white, a, 0.9F); }
}
void Grower::anther(Builder& b, Float3 at, Float3 way, float size, Rolls r) const { // two sacs that hang on a thread
    const float spent = soft(0.42F, 0.58F, stage_); const Float3 color = mix(hex(k.anther), Float3{0.55F, 0.22F, 0.05F}, spent) * r(0.8F, 1.15F); const float drop = size * r(0.7F, 1.5F); const Float3 end = at + way * (size * 0.9F) - Float3{0, drop, 0};
    b.tube(kPlain, [&](float t) { return at + way * (size * 0.9F * (2.0F * t - t * t)) - Float3{0, drop * t * t, 0}; }, size * 0.022F * wide_, size * 0.018F * wide_, 3, tier_ == 0 ? 5 : 2, phase_, [&](float, float) { return paint({0.72F, 0.70F, 0.58F}, 0.7F); });
    const Float3 hang = unit3({r(-0.5F, 0.5F), -1.0F, r(-0.5F, 0.5F)}), x = beside(hang); const float curl = r(-0.5F, 0.5F) + 1.2F * spent;
    for (const float s : {-1.0F, 1.0F}) b.tube(kPlain, [&](float t) { const float u = t - 0.35F; return end + hang * (size * u) + x * (s * size * (0.07F + 0.22F * u * u * (1.0F + spent))) + cross3(hang, x) * (curl * size * u * u); }, size * 0.085F * wide_, size * 0.06F * wide_, tier_ == 0 && film_ ? 6 : 3, tier_ == 0 ? 5 : 2, phase_, [&](float, float v) { return paint(color * (0.8F + 0.3F * v), 0.4F); });
}

// Two glumes, and florets in two ranks above them. They gape when it flowers, close on the grain, open for good and empty.
void Grower::spikelet(Builder& b, Float3 at, Float3 way, Float3 out, std::uint32_t code, float size) const {
    if (!kept(code)) return;
    Rolls r{code}; const Float3 x = unit3(out - way * dot3(out, way)), z = cross3(way, x); const Float3 base = tone(r(-0.08F, 0.08F)) * r(0.86F, 1.14F), edge = mix(base, Float3{0.85F, 0.80F, 0.66F}, k.head == 'b' ? 0.25F : 0.5F), keel = stage_ < 0.5F ? mix(base, hex(k.young) * 0.7F, 0.3F) : base * 0.85F;
    const bool flat = k.head == 'b' || k.head == 's'; const float gape = open(), gone = empty(); const int n = tier_ >= 2 ? std::min(k.florets, 2) : k.florets; const float one = size * (n > 4 ? 0.42F : n > 1 ? 0.72F : 0.92F), width = size * (k.head == 'b' ? 0.20F : k.head == 's' ? 0.40F : 0.28F);
    if (tier_ == 3) { hair(b, at, way, size * 1.1F, width * 1.5F * wide_, base, r() * 3.0F, 0.45F); if (k.awn * d.awn > 0.004F) hair(b, at + way * size * 0.8F, way, k.awn * d.awn, 0.0004F * wide_, edge, 1.0F); return; }
    for (const float s : {-1.0F, 1.0F}) scale(b, at, unit3(way + x * (s * (0.10F + 0.75F * gape * (0.6F + 0.4F * gone)))), x * s, (k.head == 'b' ? 0.36F : 0.80F) * size, width * 0.85F, mix(keel, base, 0.4F), edge, 0.0F, 1.0F);
    for (int i = 0; i < n; ++i) {
        if (r() < gone * 0.86F) continue; // the grain has fallen
        const float s = (i & 1) != 0 ? 1.0F : -1.0F, t = n > 1 ? static_cast<float>(i) / static_cast<float>(n) : 0.0F; const Float3 from = at + way * (size * (0.05F + (n > 4 ? 0.62F : 0.34F) * t)), go = unit3(way + x * (s * (0.10F + 0.55F * gape * (1.0F - 0.4F * t) + (k.head == 's' ? 0.16F : 0.0F))) + z * r(-0.05F, 0.05F));
        scale(b, from, go, x * s, one, width, k.head == 'b' && stage_ < 0.6F ? mix(base, Float3{0.62F, 0.66F, 0.28F}, 0.30F) : base, edge, k.awn * d.awn * r(0.75F, 1.1F) * (1.0F - 0.5F * t) * soft(0.0F, 0.2F, stage_ + 0.08F), 1.0F);
        if (k.head == 's' || (!flat && tier_ == 0)) scale(b, from, unit3(way + x * (s * 0.06F)), x * -s, one * 0.88F, width * 0.8F, mix(base, edge, 0.4F), edge, 0.0F, 0.6F); // the inner husk
        if (stage_ > 0.55F && gone < 0.9F && tier_ == 0 && k.head == 's') scale(b, from + go * (one * 0.12F) + x * (s * width * 0.08F), go, x * s, one * 0.62F, width * 0.7F, {0.42F, 0.24F, 0.09F}, {0.55F, 0.34F, 0.14F}, 0.0F, 1.3F); // the grain
        const float bloom = flowering(); const float turn = k.head == 'c' ? 0.9F : 0.45F;
        if (bloom > 0.0F && r() < bloom * turn) {
            const Float3 mouth = from + go * (one * 0.45F); const float big = std::clamp(one * 0.45F, 0.0011F, 0.0042F); for (int j = 0; j < (tier_ == 0 ? 3 : 2); ++j) anther(b, mouth, unit3(x * s + z * r(-0.9F, 0.9F) + way * r(0.0F, 0.6F)), big, Rolls{code + static_cast<std::uint32_t>(i * 7 + j) * 97U});
            if (tier_ <= 1 && film_) for (const float q : {-1.0F, 1.0F}) feather(b, mouth, unit3(z * q + way * 0.45F + x * (s * 0.3F)), big * 1.25F, Rolls{code + static_cast<std::uint32_t>(i) * 131U + (q > 0.0F ? 5U : 0U)});
        }
    }
    // Silk at the foot
    if (const float silk = k.hairs * d.silk * fluff(); silk > 0.02F) {
        const int count = static_cast<int>((tier_ == 0 ? (k.head == 'p' ? 26.0F : 16.0F) : tier_ == 1 ? 9.0F : 3.0F) * std::min(1.5F, 0.5F + silk)); const float far = size * (0.7F + 0.9F * std::min(silk, 1.2F)) * (k.head == 'p' ? 1.9F : 1.0F);
        for (int i = 0; i < count; ++i) { const float a = static_cast<float>(i) * 2.39996F; hair(b, at, unit3(way + (x * std::cos(a) + z * std::sin(a)) * (0.25F + 1.0F * fluff() * r())), far * r(0.6F, 1.1F), (k.head == 'p' ? 0.00020F : 0.00011F) * wide_ * (film_ ? 1.0F : 3.0F), mix(base, Float3{0.86F, 0.82F, 0.74F}, 0.45F + 0.45F * fluff()), a, 0.95F); }
    }
}

// A one-sided coil that unrolls as it flowers; hairy cups in two rows on its outer side
void Grower::coil(Builder& b, Float3 at, Float3 up, Float3 out, float length, std::uint32_t code) const {
    Rolls r{code}; const float rolled = between({{0.0F, 3.4F}, {0.35F, 2.2F}, {0.7F, 0.9F}, {1.0F, 0.45F}}, stage_), grown = length * between({{0.0F, 0.45F}, {0.35F, 0.8F}, {0.7F, 1.0F}, {1.0F, 1.0F}}, stage_); constexpr int kSteps = 60; Path p; Float3 q = at; const Float3 across = unit3(cross3(up, out));
    for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps; p.points.push_back(q); const float a = 0.55F * std::exp(-t * 6.0F) - rolled * kTurn * 0.42F * std::pow(t, 3.2F) * 0.6F - 0.10F * t; q = q + (up * std::cos(a) + out * std::sin(a)) * (grown / kSteps * (1.0F - 0.45F * t * std::min(1.0F, rolled * 0.4F))); }
    const Float3 stalk = mix(Float3{0.28F, 0.05F, 0.08F}, tone(), k.leaf == 0x64863C ? 1.0F : 0.2F); const float thick0 = 0.0011F * wide_; b.tube(kPlain, [&](float t) { return p.at(t); }, thick0, thick0 * 0.45F, tier_ == 0 ? 8 : 4, tier_ == 0 ? 40 : tier_ == 1 ? 16 : 7, phase_, [&](float, float) { return paint(stalk, 0.2F); });
    const int n = static_cast<int>(52.0F * share_); const float bloom = flowering(), gone = empty();
    for (int i = 0; i < n; ++i) {
        const float t = 0.10F + 0.88F * (static_cast<float>(i) + 0.5F) / static_cast<float>(n), s = (i & 1) != 0 ? 1.0F : -1.0F, young = soft(0.45F, 1.0F, t) * soft(0.95F, 0.5F, stage_), size = k.size * std::lerp(1.0F, 0.42F, young) * (share_ < 1.0F ? 1.3F : 1.0F); const Float3 o = p.at(t), w = p.way(t), face = unit3(cross3(w, across)); // face: the outer side
        const Float3 go = unit3(face * -0.95F + across * (s * 0.55F) + w * 0.30F), x = beside(go), y = cross3(go, x); const float turned = soft(0.30F, 0.75F, stage_ + 0.25F * (0.5F - t)); const Float3 c = mix(hex(k.young), stage_ > 0.85F ? hex(k.late) : hex(k.ripe), turned) * (shine_ * r(0.85F, 1.12F)); const float wide = 0.22F + 0.75F * gone + 0.35F * bloom * (1.0F - young); const int lobes = tier_ <= 1 ? 5 : 3;
        for (int j = 0; j < lobes; ++j) { const float a = kTurn * static_cast<float>(j) / static_cast<float>(lobes); const Float3 to = x * std::cos(a) + y * std::sin(a); scale(b, o + go * (0.05F * size), unit3(go + to * wide), to, size, size * 0.30F, c, mix(c, Float3{0.6F, 0.6F, 0.5F}, 0.35F), 0.0F, 1.0F); }
        if (tier_ <= 1) for (int j = 0; j < (tier_ == 0 ? 46 : 12); ++j) { const float a = static_cast<float>(j) * 2.39996F, v = r(0.05F, 1.0F); const Float3 to = x * std::cos(a) + y * std::sin(a); hair(b, o + unit3(go + to * wide * 0.9F) * (size * v), unit3(to + go * 0.5F), size * r(0.25F, 0.5F), 0.00007F * wide_ * (film_ ? 1.0F : 3.0F), {0.80F, 0.80F, 0.74F}, a, 0.95F); }
        if (bloom > 0.2F && t > 0.45F && t < 0.80F && tier_ <= 2) { const Float3 mouth = o + go * (size * 0.75F), petal = hex(k.flower); for (int j = 0; j < 5; ++j) { const float a = kTurn * static_cast<float>(j) / 5.0F; const Float3 to = x * std::cos(a) + y * std::sin(a); scale(b, mouth, unit3(go * 0.75F + to), to * -1.0F, size * 0.75F, size * 0.62F, petal, petal * 1.2F, 0.0F, 0.6F); } if (tier_ == 0) for (int j = 0; j < 5; ++j) { const float a = kTurn * (static_cast<float>(j) + 0.5F) / 5.0F; const Float3 w2 = unit3(go + (x * std::cos(a) + y * std::sin(a)) * 0.35F); const float far = size * (k.anther == 0x5C4490 ? 1.5F : 0.7F); b.tube(kPlain, [&](float q2) { return mouth + w2 * (far * q2); }, 0.00012F, 0.0001F, 3, 2, phase_, [&](float, float) { return paint(petal, 0.7F); }); b.tube(kPlain, [&](float q2) { return mouth + w2 * (far + 0.0007F * q2); }, 0.0003F, 0.0002F, 4, 2, phase_, [&](float, float) { return paint(hex(k.anther) * 0.6F, 0.3F); }); } }
    }
    if (tier_ <= 1) for (int i = 0; i < 160 / (tier_ + 1); ++i) { const float t = r(), a = r() * kTurn; const Float3 w = p.way(t), x = beside(w), y = cross3(w, x), to = x * std::cos(a) + y * std::sin(a); hair(b, p.at(t) + to * thick0, unit3(to + w * 0.2F), r(0.0012F, 0.0028F), 0.00007F * wide_, {0.80F, 0.80F, 0.74F}, a, 0.95F); }
}

void Grower::head(Builder& b, const Path& top, float length, std::uint32_t code) const {
    Rolls r{code}; const float size = k.size * d.head * between({{0.0F, 0.60F}, {0.3F, 0.92F}, {0.6F, 1.0F}, {1.0F, 0.94F}}, stage_), gone = empty(), turn0 = r() * kTurn;
    const auto around = [&](float t, float a) { const Float3 w = top.way(t), x = beside(w), y = cross3(w, x); return x * std::cos(a) + y * std::sin(a); };
    const auto thread = [&](Float3 from, Float3 way, float far, float droop, float radius, int steps) { Path p; Float3 q = from; Float3 w = way; for (int i = 0; i <= 10; ++i) { p.points.push_back(q); w = unit3(w - Float3{0, droop * 0.1F, 0}); q = q + w * (far * 0.1F); } b.tube(kPlain, [&](float t) { return p.at(t); }, radius * wide_, radius * 0.6F * wide_, 3, tier_ == 0 ? steps : 2, phase_, [&](float, float) { return paint(mix(tone(), hex(k.young), stage_ < 0.6F ? 0.5F : 0.0F), 0.3F); }); return p; };
    switch (k.head) {
    case 's': // two ranks, close together
        for (int i = 0; i < k.count; ++i) { const float t = 0.02F + 0.95F * static_cast<float>(i) / static_cast<float>(k.count), s = (i & 1) != 0 ? 1.0F : -1.0F; const Float3 w = top.way(t), x = around(t, turn0); const float full = between({{0.0F, 0.72F}, {0.2F, 1.0F}, {0.8F, 1.0F}, {1.0F, 0.75F}}, t); spikelet(b, top.at(t) + x * (s * 0.0009F), unit3(w + x * (s * (0.28F + 0.25F * gone))), k.florets == 1 ? x * s : cross3(w, x), code + static_cast<std::uint32_t>(i) * 211U, size * full); }
        break;
    case 'b': // a few long flat ones that hang on threads
        for (int i = 0; i < k.count; ++i) { const float t = 0.92F * static_cast<float>(i) / static_cast<float>(k.count); const Float3 o = around(t, turn0 + static_cast<float>(i) * 2.4F); const float far = length * std::lerp(0.42F, 0.08F, t) * r(0.6F, 1.2F) * between({{0.0F, 0.4F}, {0.35F, 1.0F}, {1.0F, 1.1F}}, stage_); const Path p = thread(top.at(t), unit3(top.way(t) + o * (0.35F + 0.8F * soft(0.05F, 0.4F, stage_))), far, r(0.6F, 1.9F) * soft(0.1F, 0.6F, stage_), 0.00022F, 7); spikelet(b, p.at(1.0F), p.way(0.98F), unit3(cross3(p.way(0.98F), o)), code + static_cast<std::uint32_t>(i) * 223U, size * r(0.8F, 1.1F)); }
        break;
    case 'c': // burs
        for (int i = 0; i < k.count; ++i) {
            const std::uint32_t own = code + static_cast<std::uint32_t>(i) * 227U; if (r() < gone * 0.6F) continue; const float t = 0.02F + 0.95F * static_cast<float>(i) / static_cast<float>(k.count); const Float3 o = around(t, turn0 + static_cast<float>(i) * 2.55F), axis = unit3(o + top.way(t) * 0.75F); const float R = size * 0.42F * r(0.85F, 1.1F); const Float3 middle = top.at(t) + axis * (R * 1.5F), x = beside(axis), y = cross3(axis, x);
            const Float3 skin = tone(r(-0.1F, 0.1F)), base = mix(skin, hex(k.young) * 1.1F, 0.6F * soft(0.8F, 0.4F, stage_)), spine = mix(skin * 0.55F, tone() * 1.1F, soft(0.5F, 0.8F, stage_));
            b.sheet(kPlain, tier_ == 0 && film_ ? 24 : 7, tier_ == 0 && film_ ? 14 : 5, phase_, [&](float u, float v) { const float a = kTurn * u, q = std::numbers::pi_v<float> * v, rib = 1.0F + 0.10F * std::sin(5.0F * a) * std::sin(q); return middle + axis * (-R * 1.15F * std::cos(q)) + (x * std::cos(a) + y * std::sin(a)) * (R * std::sin(q) * rib * (v > 0.6F ? 1.0F - 0.5F * (v - 0.6F) : 1.0F)); }, [&](float, float v) { return paint(mix(base, mix(base, skin, 0.62F), soft(0.15F, 0.75F, v)), 0.35F); });
            const int spines = tier_ == 0 ? 64 : tier_ == 1 ? 24 : 10;
            for (int j = 0; j < spines; ++j) { const float v = (static_cast<float>(j) + 0.5F) / static_cast<float>(spines), a = static_cast<float>(j) * 2.39996F, q = std::numbers::pi_v<float> * (0.18F + 0.66F * v); const Float3 n = unit3((x * std::cos(a) + y * std::sin(a)) * std::sin(q) - axis * std::cos(q)); const Float3 go = unit3(n + axis * (0.35F + 0.5F * v)); const float far = R * r(0.9F, 1.9F) * (0.7F + 0.7F * v), w = R * std::lerp(0.030F, 0.095F, v * v) * wide_; b.tube(kPlain, [&](float z) { return middle + n * (R * 0.92F) + go * (far * z); }, w, w * 0.06F, tier_ == 0 ? 5 : 3, 2, phase_, [&](float, float z) { return paint(mix(skin, spine, 0.4F + 0.6F * z), 0.35F); }); }
            if (tier_ <= 1) for (int j = 0; j < (tier_ == 0 ? 150 : 20); ++j) { const float a = r() * kTurn, q = r(0.3F, 2.9F); const Float3 n = (x * std::cos(a) + y * std::sin(a)) * std::sin(q) - axis * std::cos(q); hair(b, middle + n * R, unit3(n + axis * 0.8F), R * r(0.4F, 0.9F), 0.00006F * wide_, {0.75F, 0.76F, 0.68F}, a, 0.9F); }
            // The florets look out at the end
            for (int j = 0; j < 3; ++j) { const float a = kTurn * static_cast<float>(j) / 3.0F; spikelet(b, middle + axis * (R * 0.7F), unit3(axis + (x * std::cos(a) + y * std::sin(a)) * (0.15F + 0.4F * open())), x * std::cos(a) + y * std::sin(a), own + static_cast<std::uint32_t>(j) * 17U, R * 1.5F); }
        }
        break;
    case 'f': { // a brush
        const float R = 0.0016F + 0.05F * length * 0.3F; const int n = k.count;
        for (int i = 0; i < n; ++i) {
            const std::uint32_t own = code + static_cast<std::uint32_t>(i) * 229U; if (!kept(own)) continue; Rolls q{own}; const float t = 0.01F + 0.97F * static_cast<float>(i) / static_cast<float>(n), full = between({{0.0F, 0.6F}, {0.15F, 1.0F}, {0.7F, 0.95F}, {1.0F, 0.35F}}, t); if (q() < gone * (0.35F + 0.6F * soft(0.8F, 0.2F, t))) continue; // empties from below
            const Float3 o = around(t, static_cast<float>(i) * 2.39996F), w = top.way(t), way = unit3(w * (1.05F - 0.4F * fluff()) + o), at = top.at(t) + o * (R * full * 0.4F), x = beside(way), y = cross3(way, x); Rolls own2{own + 3U}; Grower one = *this; one.share_ = 1.0F; one.spikelet(b, at, way, o, own, size * full);
            const float far = k.awn * d.awn * full * between({{0.0F, 0.45F}, {0.3F, 1.0F}, {1.0F, 1.05F}}, stage_); const int bristles = tier_ == 0 ? (film_ ? 9 : 5) : tier_ == 1 ? 4 : 2; const Float3 c = mix(tone(), Float3{0.86F, 0.83F, 0.76F}, 0.25F + 0.5F * k.hairs);
            for (int j = 0; j < bristles; ++j) { const float a = static_cast<float>(j) * 2.4F + own2() * 2.0F; hair(b, at, unit3(way + (x * std::cos(a) + y * std::sin(a)) * own2(0.05F, 0.50F)), far * own2(0.55F, 1.15F), 0.00010F * wide_ * (film_ ? 1.0F : 3.2F), c * own2(0.85F, 1.12F), a, 0.95F); }
        }
        break; }
    case 'p': { // long fingers of silky pairs
        const float wideOpen = between({{0.0F, 0.12F}, {0.35F, 0.50F}, {0.75F, 0.85F}, {1.0F, 0.95F}}, stage_); const bool dense = k.count > 30;
        for (int i = 0; i < k.count; ++i) {
            const float t = (dense ? 0.93F : 0.55F) * static_cast<float>(i) / static_cast<float>(k.count); const Float3 o = around(t, turn0 + static_cast<float>(i) * 2.39996F); const float far = length * (dense ? std::lerp(0.42F, 0.14F, t) : std::lerp(0.80F, 0.50F, t)) * r(0.8F, 1.15F); const Path p = thread(top.at(t), unit3(top.way(t) + o * (wideOpen * (dense ? 0.8F : 0.55F))), far, wideOpen * (dense ? 0.8F : 1.0F) * r(0.7F, 1.4F), 0.00028F, 9);
            const int pairs = static_cast<int>(far / (dense ? 0.0042F : 0.0036F));
            for (int j = 0; j < pairs; ++j) { const std::uint32_t own = code + static_cast<std::uint32_t>(i * 613 + j) * 233U; if (chance(own + 5U) < gone * 0.45F) continue; const float s = 0.08F + 0.92F * static_cast<float>(j) / static_cast<float>(pairs); const Float3 w = p.way(s), x = beside(w), y = cross3(w, x); const float a = static_cast<float>(j) * 2.6F; const Float3 to = x * std::cos(a) + y * std::sin(a); spikelet(b, p.at(s), unit3(w + to * (0.20F + 0.45F * wideOpen)), to, own, size); }
        }
        break; }
    case 'a': { // branches in whorls, each forked again
        const bool tight = k.nod < 0.2F; const float wideOpen = tight ? between({{0.0F, 0.06F}, {0.36F, 0.75F}, {0.62F, 0.22F}, {1.0F, 0.16F}}, stage_) : between({{0.0F, 0.08F}, {0.36F, 0.80F}, {0.7F, 0.95F}, {1.0F, 0.9F}}, stage_);
        for (int i = 0; i < k.count; ++i) {
            const float t = 0.94F * static_cast<float>(i) / static_cast<float>(k.count); const int whorl = i == 0 ? 3 : 4;
            for (int j = 0; j < whorl; ++j) {
                const Float3 o = around(t, turn0 + static_cast<float>(i) * 1.1F + kTurn * (static_cast<float>(j) + r(-0.25F, 0.25F)) / static_cast<float>(whorl)); const float far = length * std::lerp(tight ? 0.30F : 0.42F, 0.08F, t) * r(0.45F, 1.1F); const Path p = thread(top.at(t), unit3(top.way(t) + o * wideOpen), far, k.nod * r(0.2F, 1.1F) * soft(0.2F, 0.7F, stage_), 0.00016F, 5); const int subs = 2 + static_cast<int>(far / 0.011F);
                for (int m = 0; m < subs; ++m) {
                    const std::uint32_t own = code + static_cast<std::uint32_t>((i * 8 + j) * 97 + m) * 239U; const float s = std::min(1.0F, 0.28F + 0.74F * static_cast<float>(m) / static_cast<float>(subs - 1)); const Float3 w = p.way(s), x = beside(w), y = cross3(w, x); const float a = static_cast<float>(m) * 2.39996F, reach = far * 0.16F * r(0.5F, 1.2F); const Float3 to = x * std::cos(a) + y * std::sin(a), go = unit3(w + to * (0.35F + 0.7F * wideOpen)), end = p.at(s) + go * reach; if (!kept(own)) continue;
                    hair(b, end, go * -1.0F, reach, 0.00020F * wide_, tone() * 0.8F, a, 0.3F); Grower one = *this; one.share_ = 1.0F; one.spikelet(b, end, unit3(go + Float3{0, tight ? 0.4F : -0.35F * soft(0.4F, 0.8F, stage_), 0}), to, own, size * r(0.85F, 1.15F)); if (tier_ == 0) one.spikelet(b, mix(p.at(s), end, 0.45F), unit3(go + y * 0.6F), y, own + 1U, size * 0.9F);
                }
            }
        }
        break; }
    case 'd': case 'm': { // sedges: a thin spike with the pollen on top, seed spikes below
        const auto pod = [&](Float3 at, Float3 way, float big, std::uint32_t own) { // a bladder with a beak round every seed
            if (!kept(own)) return; Rolls q{own}; if (q() < gone * 0.7F) return; const Float3 x = beside(way), y = cross3(way, x); const Float3 c = tone(q(-0.08F, 0.08F)) * q(0.88F, 1.12F); const int nu = tier_ == 0 && film_ ? 12 : tier_ <= 1 ? 6 : 4, nv = tier_ == 0 && film_ ? 9 : 4;
            b.sheet(kPlain, nu, nv, phase_, [&](float u, float v) { const float a = kTurn * u, w = big * 0.27F * wide_ * between({{0.0F, 0.2F}, {0.32F, 1.0F}, {0.58F, 0.70F}, {0.80F, 0.18F}, {1.0F, 0.05F}}, v) * (1.0F + 0.05F * std::cos(8.0F * a)); return at + way * (big * v) + (x * std::cos(a) + y * std::sin(a)) * w; }, [&](float u, float v) { return paint(mix(c, c * 1.35F, 0.5F + 0.5F * std::cos(8.0F * kTurn * u)) * (0.85F + 0.25F * v), 0.45F); });
            if (tier_ == 0) for (const float s : {-1.0F, 1.0F}) hair(b, at + way * (big * 0.98F), unit3(way + x * (s * 0.35F)), big * 0.14F, big * 0.03F, c * 1.2F, 0.0F); scale(b, at, unit3(way + y * 0.4F), y, big * 0.55F, big * 0.25F, stage_ > 0.3F ? Float3{0.16F, 0.08F, 0.035F} : c * 0.7F, c, 0.0F, 1.0F);
        };
        if (k.head == 'm') { const Float3 o = top.at(0.8F), up = top.way(0.8F); const int n = 17; for (int e = 0; e < 2; ++e) for (int i = 0; i < n; ++i) { const float z = 1.0F - 1.75F * (static_cast<float>(i) + 0.5F) / static_cast<float>(n), a = static_cast<float>(i) * 2.39996F, s = std::sqrt(1.0F - z * z); const Float3 x = beside(up), y = cross3(up, x); pod(e == 0 ? o : top.at(0.45F) + around(0.45F, turn0) * (size * 0.8F), unit3(x * (std::cos(a) * s) + y * (std::sin(a) * s) + up * z), size * r(0.9F, 1.1F), code + static_cast<std::uint32_t>(e * 100 + i) * 241U); } }
        else for (int e = 0; e < k.count - 1; ++e) {
            const float t = 0.10F + 0.55F * static_cast<float>(e) / static_cast<float>(k.count - 1); const Float3 o = around(t, turn0 + static_cast<float>(e) * 2.6F); const float spike = std::max(length * 0.26F, size * 4.2F); const Path stalk = thread(top.at(t), unit3(top.way(t) + o * 0.55F), spike * 0.5F, 0.8F * soft(0.2F, 0.8F, stage_), 0.0003F, 5), p = thread(stalk.at(1.0F), stalk.way(1.0F), spike, 1.0F * soft(0.2F, 0.8F, stage_), 0.0003F, 7); const int n = static_cast<int>(spike / size * 9.0F);
            for (int i = 0; i < n; ++i) { const float s = (static_cast<float>(i) + 0.5F) / static_cast<float>(n), a = static_cast<float>(i) * 2.39996F; const Float3 w = p.way(s), x = beside(w), y = cross3(w, x); pod(p.at(s), unit3(w * 0.75F + x * std::cos(a) + y * std::sin(a)), size * between({{0.0F, 0.8F}, {0.3F, 1.0F}, {1.0F, 0.75F}}, s), code + static_cast<std::uint32_t>(e * 400 + i) * 251U); }
        }
        const int n = 60; const Float3 husk = mix(Float3{0.34F, 0.20F, 0.09F}, tone(), 0.25F);
        for (int i = 0; i < n; ++i) { const std::uint32_t own = code + static_cast<std::uint32_t>(i) * 257U + 9U; if (!kept(own)) continue; Rolls q{own}; const float t = std::lerp(k.head == 'm' ? 0.92F : 0.72F, 0.99F, static_cast<float>(i) / static_cast<float>(n)); const Float3 o = around(t, static_cast<float>(i) * 2.39996F), w = top.way(t); scale(b, top.at(t), unit3(w + o * 0.22F), o, 0.0042F, 0.0016F, husk * q(0.8F, 1.2F), husk * 1.8F, 0.0F, 1.0F); if (flowering() > 0.1F && tier_ <= 2 && q() < 0.8F * flowering()) anther(b, top.at(t) + o * 0.0012F, unit3(o + w * 0.4F), 0.0028F, q); }
        break; }
    case 'h':
        for (int i = 0; i < k.count; ++i) { const float a = turn0 + kTurn * static_cast<float>(i) / static_cast<float>(k.count), t = 0.75F + 0.25F * static_cast<float>(i & 1); const Float3 o = around(t, a); coil(b, top.at(t), unit3(top.way(t) + o * 0.18F), o, length * r(0.75F, 1.1F), code + static_cast<std::uint32_t>(i) * 263U); }
        break;
    default: break;
    }
}

void Grower::grow(Builder& b, int level) {
    // Parts per level: a crowd gets simpler ones, so that a tuft costs about the same whatever its heads are like
    const int stems = std::max(k.head == '0' ? 0 : 1, static_cast<int>(std::lround(static_cast<float>(k.stems) * d.stems))), blades = static_cast<int>(std::lround(static_cast<float>(k.blades) * d.blades));
    float each = 1.0F; switch (k.head) { case 'p': each = static_cast<float>(k.count) * (k.count > 30 ? 0.30F : 0.65F) * k.length / 0.0046F; break; case 'a': each = static_cast<float>(k.count) * 4.0F * (3.0F + k.length * 0.25F * 0.75F / 0.011F); break; case 'd': case 'm': each = 130.0F; break; case 'c': each = 120.0F; break; case 'h': each = static_cast<float>(k.count) * 52.0F; break; case 'f': each = static_cast<float>(k.count); break; default: each = static_cast<float>(std::max(k.count, 1)); }
    const float parts = std::max(1.0F, each * static_cast<float>(stems)), budget = std::array<float, 4>{film_ ? 2.4e6F : 70000.0F, film_ ? 420000.0F : 22000.0F, film_ ? 90000.0F : 7000.0F, film_ ? 18000.0F : 1800.0F}[static_cast<std::size_t>(level)], per = budget / parts;
    const float full = film_ ? 90.0F + 170.0F * static_cast<float>(k.florets) : 40.0F + 40.0F * static_cast<float>(k.florets); const float silk = k.hairs * d.silk > 0.02F ? std::min(1.5F, 0.5F + k.hairs * d.silk) : 0.0F; // hairs count too
    const float bloom = d.flowers * soft(0.20F, 0.34F, d.stage) * soft(0.66F, 0.50F, d.stage) * 0.45F * static_cast<float>(k.florets), twice = k.head == 'a' ? 1.7F : 1.0F;
    const std::array<float, 4> cost{(full + (film_ ? 620.0F : 150.0F) * bloom) * twice + 26.0F * silk + (k.head == 'f' ? 9.0F : 0.0F), 24.0F + 30.0F * static_cast<float>(k.florets) + 9.0F * silk, 16.0F + 10.0F * static_cast<float>(std::min(k.florets, 2)), 2.0F};
    int fine = level; while (fine < 3 && per < cost[static_cast<std::size_t>(fine)] * 0.4F) ++fine;
    const float headShare = std::clamp(per / cost[static_cast<std::size_t>(fine)], 0.02F, 1.0F);
    const float bladeShare = std::array<float, 4>{1.0F, 0.62F, 0.30F, 0.13F}[static_cast<std::size_t>(level)] * (film_ ? 1.0F : std::min(1.0F, 140.0F / static_cast<float>(std::max(blades, 1))));
    const float foot = 0.022F * std::sqrt(static_cast<float>(std::max(blades + stems * 3, 4)) / 40.0F) * d.spread * (k.height > 1.2F ? 1.8F : 1.0F) * (k.blades == 0 ? 3.0F : 1.0F);
    const auto place = [&](Rolls& r, Float3& at, Float3& out, float& far) { const float a = r() * kTurn; far = std::sqrt(r()); out = {std::cos(a), 0.0F, std::sin(a)}; at = out * (foot * far); const float turn = a + r(-0.9F, 0.9F); out = {std::cos(turn), 0.0F, std::sin(turn)}; };
    for (int i = 0; i < blades; ++i) {
        if (static_cast<float>(i) >= bladeShare * static_cast<float>(blades)) break; Rolls r{seed_ * 2371U + static_cast<std::uint32_t>(i) * 7541U}; Float3 at, out; float far = 0.0F; place(r, at, out, far); phase_ = static_cast<std::uint32_t>(r() * 255.9F); stage_ = d.stage; shine_ = r(0.82F, 1.12F); tier_ = level; wide_ = 1.0F / std::pow(bladeShare, 0.75F);
        blade(b, at, out, k.blade * d.height * r(0.55F, 1.12F), k.width * d.width * r(0.75F, 1.15F), 0.06F + 0.35F * far * r(0.3F, 1.2F), k.arch * d.arch, r);
    }
    for (int i = 0; i < stems; ++i) {
        Rolls r{seed_ * 4421U + static_cast<std::uint32_t>(i) * 9187U}; Float3 at, out; float far = 0.0F; place(r, at, out, far); phase_ = static_cast<std::uint32_t>(r() * 255.9F); stage_ = std::clamp(d.stage + d.vary * r(-1.0F, 1.0F), 0.0F, 1.0F); shine_ = r(0.90F, 1.08F);
        const float tall = k.height * d.height * r(0.80F, 1.08F) * between({{0.0F, 0.55F}, {0.3F, 0.95F}, {0.5F, 1.0F}, {1.0F, 1.0F}}, stage_), length = k.length * d.head * between({{0.0F, 0.72F}, {0.35F, 1.0F}, {1.0F, 1.0F}}, stage_), stalk = std::max(tall - (k.head == 'h' ? 0.0F : length), 0.3F * tall);
        // The stalk, then the head that nods as it fills
        Path stem, top; Float3 q = at; const float lean = 0.04F + 0.24F * far * r(0.3F, 1.0F) * (k.nod < 0.2F ? 0.5F : 1.0F), heavy = k.nod * between({{0.0F, 0.15F}, {0.4F, 0.6F}, {0.75F, 1.1F}, {1.0F, 0.8F}}, stage_) * r(0.6F, 1.2F); float a = lean; constexpr int kSteps = 24;
        for (int s = 0; s <= kSteps; ++s) { const float t = static_cast<float>(s) / kSteps; stem.points.push_back(q); a = lean + 0.30F * heavy * t * t * t; q = q + (out * std::sin(a) + Float3{0, std::cos(a), 0}) * (stalk / kSteps); }
        q = stem.points.back(); for (int s = 0; s <= kSteps; ++s) { const float t = static_cast<float>(s) / kSteps; top.points.push_back(q); const float b2 = a + 1.05F * heavy * t; q = q + (out * std::sin(b2) + Float3{0, std::cos(b2), 0}) * ((k.head == 'h' ? 0.012F : length) / kSteps); }
        const float thick0 = (0.0009F + 0.0013F * tall + (k.width > 0.02F ? 0.0022F : 0.0F)) * (k.head == 'h' ? 1.5F : 1.0F); const float dry = soft(0.45F, 0.85F, stage_); const Float3 green = mix(hex(k.leaf) * 1.1F, hex(k.leaf2), 0.35F), straw = mix(green, k.name == std::string_view("moor-grass") ? hex(k.autumn) : mix(hex(k.ripe), hex(k.autumn), 0.4F), dry) * shine_, red = k.name == std::string_view("phacelia") ? Float3{0.30F, 0.07F, 0.06F} : straw;
        tier_ = level; wide_ = level == 0 ? 1.0F : level == 1 ? 1.3F : level == 2 ? 2.0F : 3.0F; const int sides = std::array<int, 4>{film_ ? 9 : 5, film_ ? 6 : 4, 3, 3}[static_cast<std::size_t>(level)], steps = std::array<int, 4>{film_ ? 40 : 8, film_ ? 14 : 5, 4, 3}[static_cast<std::size_t>(level)]; const float knots = static_cast<float>(k.nodes + 1);
        b.tube(kPlain, [&](float t) { return stem.at(t); }, thick0 * wide_, thick0 * 0.5F * wide_, sides, steps, phase_, [&](float, float v) { const float f = v * knots - std::floor(v * knots); return paint(mix(red, red * 0.45F, k.nodes > 0 && level == 0 ? soft(0.06F, 0.01F, std::min(f, 1.0F - f)) : 0.0F), 0.2F); });
        b.tube(kPlain, [&](float t) { return top.at(t); }, thick0 * 0.5F * wide_, thick0 * 0.22F * wide_, sides, steps, phase_, [&](float, float) { return paint(mix(red, tone(), 0.5F), 0.25F); });
        if (k.head == 'h' && level <= 1) for (int j = 0; j < 500 / (level + 1); ++j) { const float t = r(), c = r() * kTurn; const Float3 w = stem.way(t), x = beside(w), y = cross3(w, x), to = x * std::cos(c) + y * std::sin(c); hair(b, stem.at(t) + to * (thick0 * 0.7F), to, r(0.001F, 0.003F), 0.00007F * wide_, {0.8F, 0.8F, 0.74F}, c, 0.95F); }
        for (int n = 0; n < k.nodes; ++n) { // blades from the knots, turned half round each time
            const float t = 0.10F + 0.80F * (static_cast<float>(n) + 0.6F) / knots, c = r() * 0.8F + (n & 1 ? 3.14159F : 0.0F) + static_cast<float>(i); const Float3 way{std::cos(c), 0.0F, std::sin(c)}; Rolls own{r.code + static_cast<std::uint32_t>(n) * 31U}; if (level < 3 || (n & 1) == 0) blade(b, stem.at(t), way, (k.blades > 0 && k.height > 1.0F ? 0.55F : 1.0F) * k.blade * d.height * own(0.65F, 1.1F) * std::lerp(1.0F, 0.65F, t), k.width * d.width * own(0.8F, 1.1F), 0.30F, k.arch * d.arch, own);
        }
        tier_ = fine; share_ = headShare; wide_ = (level == 0 ? 1.0F : level == 1 ? 1.4F : level == 2 ? 2.2F : 3.6F) / std::sqrt(std::max(headShare, 0.10F));
        if (k.head != '0') head(b, top, length, seed_ * 6151U + static_cast<std::uint32_t>(i) * 104729U);
        share_ = 1.0F;
    }
}
} // namespace

std::vector<std::string> grass_names() { std::vector<std::string> n; for (const auto& k : K) n.emplace_back(k.name); return n; }

bool grow_grass(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error) {
    const std::string name = spec.species.substr(6U); const auto found = std::find_if(std::begin(K), std::end(K), [&](const GrassKind& k) { return name == k.name; });
    if (found == std::end(K)) { std::string known; for (const auto& k : K) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no grass is called '" + name + "'; there are " + known); return false; }
    GrassKind k = *found; Dials d; const bool film = spec.quality == PlantQuality::Film; float map = film ? 1024.0F : 256.0F;
    if (k.blade > 0.0F && spec.heightMeters > 0.0F) d.height = spec.heightMeters / k.height;
    if (!take_number(settings, "stage", d.stage, 0, 1, error) || !take_number(settings, "stage_spread", d.vary, 0, 1, error) || !take_number(settings, "heads", d.stems, 0, 10, error) || !take_number(settings, "blades", d.blades, 0, 6, error) || !take_number(settings, "tall", d.height, 0.05F, 10, error) || !take_number(settings, "blade_width", d.width, 0.1F, 8, error) || !take_number(settings, "arch", d.arch, 0, 3, error) ||
        !take_number(settings, "awns", d.awn, 0, 5, error) || !take_number(settings, "silk", d.silk, 0, 4, error) || !take_number(settings, "gape", d.open, 0, 3, error) || !take_number(settings, "flowers", d.flowers, 0, 2, error) || !take_number(settings, "head_size", d.head, 0.1F, 6, error) || !take_number(settings, "dry_tips", d.brown, 0, 4, error) || !take_number(settings, "spread", d.spread, 0.1F, 10, error) || !take_number(settings, "map", map, 64, 4096, error)) return false;
    // Blades turn with the heads, a little later
    const float turned = soft(0.55F, 0.95F, d.stage), pale = soft(0.90F, 1.0F, d.stage); Float3 green = hex(k.leaf), light = hex(k.leaf2); const Float3 gold = hex(k.autumn);
    if (k.stripe == 'r' && k.head == '0') light = mix(mix(green, light, soft(0.05F, 0.45F, d.stage)), light, 0.25F);
    green = mix(green, gold, 0.85F * turned); light = mix(light, mix(gold, light, 0.5F), 0.8F * turned); green = mix(green, Float3{0.52F, 0.42F, 0.27F}, 0.6F * pale);
    for (const auto& [key, color] : {std::pair<const char*, Float3*>{"blade_color", &green}, {"stripe_color", &light}}) if (const auto it = settings.find(key); it != settings.end()) {
        const std::string& s = it->second; char* end = nullptr; const auto v = std::strtoul(s.c_str() + (s.starts_with("#") ? 1 : 0), &end, 16); if (*end != '\0' || s.size() != (s.starts_with("#") ? 7U : 6U)) { set_error(error, std::string(key) + " must look like #6a8c3a"); return false; }
        *color = hex(static_cast<std::uint32_t>(v)); settings.erase(it);
    }
    if (const auto it = settings.find("head_color"); it != settings.end()) { const std::string& s = it->second; char* end = nullptr; const auto v = static_cast<std::uint32_t>(std::strtoul(s.c_str() + (s.starts_with("#") ? 1 : 0), &end, 16)); if (*end != '\0') { set_error(error, "head_color must look like #c0a060"); return false; } k.young = k.flower = k.ripe = k.late = v; settings.erase(it); }
    if (const auto it = settings.find("stripes"); it != settings.end()) { static const std::map<std::string, char> kStripes{{"none", ' '}, {"edges", 'e'}, {"middle", 'm'}, {"lines", 'l'}, {"bands", 'z'}, {"tips", 'r'}}; const auto s = kStripes.find(it->second); if (s == kStripes.end()) { set_error(error, "stripes must be none, edges, middle, lines, bands or tips"); return false; } k.stripe = s->second; settings.erase(it); }
    out.materials.push_back(paint_blade(k, green, light, d.brown * (0.35F + 1.6F * soft(0.35F, 0.95F, d.stage)), std::bit_floor(static_cast<std::uint32_t>(map)), spec.seed * 37U + 3U));
    PlantMaterial plain; plain.leaf = true; plain.ages = false; plain.roughness = 0.62F; plain.wax = 0.20F; out.materials.push_back(plain);
    Grower grower{k, d, spec.seed + 1U, film};
    for (int l = 0; l < 4; ++l) { Builder b{2U}; grower.grow(b, l); out.levels.push_back(b.take()); }
    out.autumn.still = false; return true;
}
} // namespace dve::vegetation
