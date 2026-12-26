// Mushrooms and other fungi: caps with gills, pores or ridges, funnels, shelves on wood, and the odd ones.
#include <memory>

#include "plant_builder.hpp"

namespace dve::vegetation {
namespace {
struct FungusKind {
    const char* name; char form;        // c cap, m morel, r coral, l lion's mane, s star, k cage, f fingers, j jelly, p puffball, o rosette, n nest, v veiled, d with drops
    float size, stem, stemWidth, bulb;  // metres across the cap; in cap widths: height, thickness; swollen foot
    float dome, dip, wave, roll;        // in cap radii: height, hollow; how the rim waves and rolls in
    float run, side, thick;             // how far the gills run down; 0 round, near 1 a shelf; flesh
    char under; int gills;              // g gills, p pores, r blunt ridges, s smooth
    char mark; float marks;             // w warts, s scales, z zones, c cracks, f fibres, b bumps, blank
    std::uint32_t cap, rim, below, foot, extra;
    float wax, light; int many; float tight; bool wood, ring;
};
constexpr FungusKind K[] = {
    // Caps on stems
    {"fly-agaric", 'c', .12F, 1.05F, .16F, .75F, .62F, 0, .03F, .10F, 0, 0, .16F, 'g', 144, 'w', 1.0F, 0xA81006, 0xC02A0C, 0xF3EBD9, 0xF1EADA, 0xF4ECD6, .45F, .20F, 3, 2.2F, false, true},
    {"button", 'c', .05F, .45F, .30F, .15F, .85F, 0, .02F, .45F, 0, 0, .30F, 'g', 128, 'f', .3F, 0xEFE8DB, 0xEDE5D6, 0xB58A78, 0xEEE8DC, 0, .12F, .2F, 4, 1.3F, false, false},
    {"cremini", 'c', .05F, .45F, .32F, .15F, .85F, 0, .02F, .45F, 0, 0, .30F, 'g', 128, 'f', .8F, 0x9C6B48, 0xB58A64, 0x7A5140, 0xDCCDB6, 0, .12F, .15F, 5, 1.2F, false, false},
    {"portobello", 'c', .13F, .50F, .17F, .15F, .30F, .04F, .07F, .30F, 0, 0, .18F, 'g', 176, 'f', 1.0F, 0x7B543C, 0x94694B, 0x3C2620, 0xBFA68B, 0, .10F, .1F, 1, 1.5F, false, false},
    {"shiitake", 'c', .07F, .75F, .17F, .1F, .48F, 0, .04F, .35F, 0, .12F, .18F, 'g', 144, 's', .5F, 0x6F452D, 0x9A6E4C, 0xEADFC8, 0xCDB595, 0xD9C7A8, .15F, .2F, 5, 1.0F, true, false},
    {"porcini", 'c', .12F, .95F, .34F, .55F, .68F, 0, .05F, .25F, 0, 0, .34F, 'p', 60, 'f', .4F, 0x8A5229, 0xB07C48, 0xD9CD95, 0xD9C4A0, 0, .30F, .12F, 2, 1.5F, false, false},
    {"orange-birch-bolete", 'c', .10F, 1.4F, .22F, .35F, .80F, 0, .03F, .30F, 0, 0, .30F, 'p', 60, 'f', .4F, 0xC05A18, 0xD27B34, 0xD8D0BA, 0xD8D2C4, 0x2B2622, .15F, .12F, 2, 1.7F, false, false},
    {"violet-webcap", 'c', .08F, 1.1F, .18F, .7F, .50F, 0, .04F, .20F, 0, 0, .16F, 'g', 112, 'f', .9F, 0x4B2F78, 0x5F4190, 0x4E356F, 0x6B5098, 0, .08F, .2F, 3, 1.8F, false, false},
    {"wood-blewit", 'c', .08F, .8F, .20F, .4F, .32F, 0, .10F, .20F, .05F, 0, .14F, 'g', 144, ' ', 0, 0x8A6E86, 0x9A83A4, 0x9079B4, 0x9C88BA, 0, .30F, .25F, 4, 1.4F, false, false},
    {"amethyst-deceiver", 'c', .035F, 2.0F, .11F, .1F, .35F, .10F, .09F, .05F, .1F, 0, .10F, 'g', 48, 'f', .5F, 0x6A3F92, 0x7D55A8, 0x6A3C96, 0x70489A, 0, .10F, .35F, 7, 1.7F, false, false},
    {"saffron-milk-cap", 'c', .09F, .55F, .20F, 0, .22F, .25F, .05F, .25F, .12F, 0, .14F, 'g', 144, 'z', .5F, 0xC8682C, 0xDB8A4A, 0xD8752C, 0xD98C50, 0xA85020, .25F, .22F, 3, 1.4F, false, false},
    {"indigo-milk-cap", 'c', .10F, .45F, .20F, 0, .22F, .30F, .05F, .3F, .12F, 0, .15F, 'g', 144, 'z', .7F, 0x3E66A8, 0x7C9CC8, 0x2C56A6, 0x5578B0, 0x274683, .30F, .2F, 3, 1.4F, false, false},
    {"green-russula", 'c', .11F, .65F, .24F, 0, .22F, .18F, .06F, .10F, 0, 0, .15F, 'g', 144, 'c', 1.0F, 0x86A488, 0xC6D2B4, 0xF0E9D6, 0xF0EADC, 0, .10F, .18F, 2, 1.6F, false, false},
    {"parrot-waxcap", 'c', .035F, 1.5F, .13F, 0, .75F, 0, .05F, .05F, .05F, 0, .12F, 'g', 40, ' ', 0, 0x4F8A2C, 0xE08F1E, 0xE0B536, 0xB6B23C, 0, 1.0F, .45F, 5, 1.8F, false, false},
    {"emperor-bolete", 'c', .11F, .9F, .24F, .1F, .42F, 0, .05F, .2F, 0, 0, .28F, 'p', 60, 'c', .35F, 0x35251C, 0x503A2A, 0xCFC0A8, 0x8A7258, 0, .06F, .1F, 1, 1.5F, false, false},
    {"bonnet", 'c', .022F, 3.6F, .055F, 0, 1.05F, 0, .03F, 0, 0, 0, .08F, 'g', 32, 'f', 1.0F, 0x8B7C6C, 0xC4B8A4, 0xE4DCCC, 0x9A8C7A, 0, .15F, .6F, 14, 1.0F, true, false},
    // Tufts
    {"honey", 'c', .05F, 1.8F, .13F, .15F, .55F, 0, .06F, .12F, .05F, 0, .14F, 'g', 80, 's', .35F, 0xC98A22, 0xE3B348, 0xE8D49C, 0xD29A5C, 0x5C3312, .40F, .28F, 22, .62F, true, true},
    {"chestnut", 'c', .035F, 2.0F, .15F, .1F, .75F, 0, .03F, .20F, 0, 0, .16F, 'g', 64, 's', .55F, 0x8C4A1A, 0xC08440, 0xB8925C, 0xC8A670, 0xEBD8AC, .75F, .25F, 18, .55F, true, false},
    {"beech-mushroom", 'c', .024F, 2.4F, .26F, .15F, .75F, 0, .02F, .25F, 0, 0, .25F, 'g', 48, 'b', .25F, 0xEFE7D6, 0xF2ECDF, 0xEDE4D2, 0xF1EBDF, 0, .20F, .40F, 20, .55F, true, false},
    {"enoki", 'c', .010F, 11.0F, .24F, 0, .90F, 0, 0, .3F, 0, 0, .3F, 's', 0, ' ', 0, 0xF2E9C8, 0xF4ECD0, 0xF0E6C4, 0xF1E8C8, 0, .35F, .55F, 130, .42F, true, false},
    // Funnels
    {"chanterelle", 'c', .07F, .85F, .20F, -.2F, .05F, .45F, .30F, .15F, .70F, 0, .10F, 'r', 64, ' ', 0, 0xE39A16, 0xEDB234, 0xE6A020, 0xE9A82C, 0, .15F, .25F, 6, 1.2F, false, false},
    {"black-trumpet", 'c', .05F, 1.5F, .22F, -.4F, .0F, 1.5F, .30F, .45F, .95F, 0, .05F, 's', 0, 'f', 1.0F, 0x2B2220, 0x4A3E38, 0x5A5049, 0x3E3530, 0, .10F, .12F, 8, .7F, false, false},
    {"king-oyster", 'c', .06F, 1.7F, .46F, .15F, .20F, .10F, .06F, .20F, .30F, 0, .16F, 'g', 96, 'f', .5F, 0xA28566, 0xBFA688, 0xE6DBC6, 0xF0EADF, 0, .15F, .25F, 3, .8F, false, false},
    {"lobster", 'c', .10F, .6F, .30F, .1F, .05F, .55F, .28F, .35F, .75F, 0, .16F, 's', 0, 'b', 1.0F, 0xD2481A, 0xE4762C, 0xD9541E, 0xDD6A2A, 0, .10F, .15F, 2, 1.1F, false, false},
    {"jack-o-lantern", 'c', .11F, .9F, .17F, -.2F, .12F, .50F, .28F, .40F, .60F, .45F, .09F, 'g', 144, 'f', .5F, 0xC87A12, 0xDC9424, 0xC79338, 0xB07C30, 0, .25F, .3F, 7, .45F, true, false},
    // Shelves
    {"oyster", 'c', .09F, .35F, .22F, 0, .28F, .08F, .10F, .28F, .45F, .55F, .13F, 'g', 112, ' ', 0, 0xA99C8C, 0xCBBFAE, 0xEDE5D6, 0xEFE8DC, 0, .30F, .35F, 14, .5F, true, false},
    {"golden-oyster", 'c', .055F, .5F, .20F, 0, .18F, .30F, .10F, .15F, .55F, .40F, .10F, 'g', 96, ' ', 0, 0xE8B81C, 0xF0CB45, 0xF3E8C4, 0xF4ECD2, 0, .30F, .35F, 18, .5F, true, false},
    {"pink-oyster", 'c', .07F, .3F, .20F, 0, .16F, .10F, .24F, .15F, .5F, .60F, .08F, 'g', 96, ' ', 0, 0xE98C88, 0xF3B2AC, 0xEE9A94, 0xF2C4BC, 0, .20F, .45F, 14, .5F, true, false},
    {"little-fan", 'c', .024F, .05F, .2F, 0, .30F, 0, .06F, .25F, 0, .82F, .10F, 'g', 64, 'b', .3F, 0xF3EFE4, 0xF7F4EC, 0xC79468, 0xF2EDE2, 0, .10F, .45F, 26, .55F, true, false},
    {"turkey-tail", 'c', .06F, 0, .2F, 0, .10F, 0, .20F, .05F, 0, .85F, .035F, 'p', 160, 'z', 1.0F, 0x5E4632, 0xE6DAC2, 0xE8DFCC, 0xE0D4BE, 0x2E3B4A, .10F, .25F, 26, .45F, true, false},
    {"chicken-of-the-woods", 'c', .16F, 0, .2F, 0, .22F, 0, .16F, .15F, 0, .80F, .20F, 'p', 120, 'z', .35F, 0xE07A18, 0xF2C22E, 0xF0D050, 0xF0D468, 0xC95A14, .10F, .25F, 9, .42F, true, false},
    {"reishi", 'c', .13F, 0, .2F, 0, .25F, .05F, .05F, .15F, 0, .70F, .14F, 'p', 120, 'z', .6F, 0x5E130E, 0xD9862A, 0xE5D9C2, 0x5A1610, 0x380A08, 1.0F, .05F, 4, .9F, true, false},
    {"wood-ear", 'c', .06F, 0, .2F, 0, -.45F, .20F, .32F, .30F, 0, .60F, .035F, 's', 0, 'f', .4F, 0x3A221A, 0x54342A, 0x4A362E, 0x3A241C, 0, .85F, .50F, 13, .5F, true, false},
    // Cups and others
    {"elf-cup", 'c', .035F, .25F, .15F, 0, -.75F, 0, .06F, .05F, 0, 0, .07F, 's', 0, ' ', 0, 0xC8140C, 0xD8301C, 0xE2A596, 0xE8CFC0, 0, .45F, .35F, 6, 1.1F, true, false},
    {"birds-nest", 'n', .012F, .1F, .5F, 0, -1.2F, .10F, .04F, 0, 0, 0, .10F, 's', 0, 'f', .7F, 0x8E7C66, 0x6E5842, 0x6A523A, 0x5C4632, 0xD8D4CA, .30F, .15F, 12, 1.1F, true, false},
    {"bleeding-tooth", 'd', .06F, .35F, .4F, 0, .28F, 0, .10F, .1F, .1F, 0, .24F, 'p', 60, 'b', 1.0F, 0xE9DCD4, 0xF1E8E0, 0xC9A99A, 0xB08A78, 0xB4060C, .15F, .3F, 3, 1.1F, false, false},
    {"morel", 'm', .045F, 1.1F, .52F, .15F, 1.5F, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0x8A6236, 0xC49A62, 0x3E2716, 0xE4D6B8, 0, .06F, .25F, 3, 1.8F, false, false},
    {"veiled-lady", 'v', .045F, 3.4F, .42F, .2F, 1.4F, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0x6E6238, 0xA89A66, 0x3C341C, 0xF3EFE2, 0xF6F2E4, .15F, .40F, 1, 1.8F, false, false},
    {"coral", 'r', .11F, 0, .12F, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xE48E78, 0xF2B79C, 0, 0xF0DCC8, 0xF6C9A8, .08F, .40F, 1, 1.5F, false, false},
    {"lions-mane", 'l', .13F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xF2EBDC, 0xF7F2E6, 0, 0xEDE3CE, 0xF6F0E2, .08F, .45F, 1, 1.4F, true, false},
    {"cauliflower", 'o', .16F, 0, 0, 0, -.25F, 0, .55F, 0, 0, .62F, .05F, 's', 0, ' ', 0, 0xE8D5A8, 0xF2E6C6, 0xE0C998, 0, 0, .10F, .40F, 1, 1.5F, false, false},
    {"maitake", 'o', .22F, 0, 0, 0, .12F, .1F, .24F, .1F, 0, .74F, .06F, 'p', 90, 'z', .5F, 0x7A6248, 0xB59C7A, 0xE6DCC8, 0, 0x57432F, .08F, .25F, 1, 1.4F, true, false},
    {"earstar", 's', .09F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xC89F78, 0x8A6445, 0, 0, 0xB69474, .06F, .15F, 2, 1.5F, false, false},
    {"devils-cigar", 's', .08F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xB47A44, 0x32211A, 0, 0, 0, .06F, .12F, 1, 1.5F, true, false},
    {"basket-stinkhorn", 'k', .09F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xC8200E, 0xE04A2A, 0, 0xEFE4D6, 0x3A2A18, .35F, .35F, 1, 1.6F, false, false},
    {"dead-mans-fingers", 'f', .06F, 1.0F, .22F, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0x1E1B1C, 0x4A4648, 0, 0x171415, 0, .12F, .03F, 9, .55F, true, false},
    {"puffball", 'p', .05F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xD6C8AE, 0xBCA583, 0, 0xCFBFA2, 0xE8DECA, .05F, .20F, 5, 1.1F, false, false},
    {"witches-butter", 'j', .04F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 's', 0, ' ', 0, 0xE88A06, 0xF6B31A, 0, 0, 0, .95F, .60F, 9, .7F, true, false}};

enum : std::uint32_t { kCap, kUnder, kStem, kExtra, kFungusParts };
struct Dials { float count{-1}, size{1}, age{-1}, vary{1}, clusters{.75F}, spacing{1}, depth{1}; Float3 cap, rim, below, foot, extra; };

PlantMaterial paint_cap(const FungusKind& k, const Dials& d, std::uint32_t size, std::uint32_t salt) {
    return paint_material(size, 0.01F, [&, salt](float u, float v) {
        SurfaceTexel t; const float x = (u - 0.5F) * 2.08F, y = (v - 0.5F) * 2.08F, r = std::min(std::sqrt(x * x + y * y), 1.2F), a = std::atan2(y, x) / kTurn + 0.5F;
        const float large = tile_clouds(u, v, 5, 5, salt), fine = tile_clouds(u, v, 40, 40, salt + 3U), fibre = tile_noise(a * 220.0F, r * 9.0F, 220, 64, salt + 5U), wander = r + 0.05F * (large - 0.5F);
        t.color = mix(d.cap, d.rim, soft(0.45F, 1.02F, wander)) * (0.82F + 0.36F * large); t.height = 0.0010F * fine; t.roughness = 0.62F;
        switch (k.mark) {
        case 'f': t.color = t.color * (1.0F - 0.45F * k.marks * soft(0.45F, 0.8F, fibre) * soft(0.0F, 0.4F, r)); t.height += 0.0012F * k.marks * fibre; break;
        case 'z': {
            // Growth zones: bands of their own colours, some velvety, some bare
            const float bands = wander * 9.0F + 0.8F * tile_noise(a * 9.0F, 0.5F, 9, 1, salt + 11U), f = bands - std::floor(bands); const float code = tile_hash(static_cast<int>(bands), 1, 64, 4, salt + 12U), edge = soft(0.0F, 0.18F, f) * soft(1.0F, 0.82F, f);
            const Float3 other = code < 0.35F ? d.extra : code < 0.65F ? mix(d.cap, d.rim, 0.55F) : d.cap * 0.72F;
            t.color = mix(t.color, other * (0.85F + 0.3F * fine), k.marks * edge * soft(1.0F, 0.90F, wander)); t.color = t.color * (1.0F - 0.25F * k.marks * soft(0.4F, 0.9F, fibre)); t.height += 0.0045F * k.marks * edge * (code < 0.6F ? 1.0F : -0.5F); break; }
        case 's': {
            const Cells c = tile_cells(u * 26.0F, v * 26.0F, 26, 26, salt + 15U); const float there = soft(0.40F, 0.18F, c.first) * (c.code < 0.85F ? 1.0F : 0.0F) * (0.25F + 0.75F * soft(1.0F, 0.25F, r)) * k.marks;
            t.color = mix(t.color, d.extra, 0.75F * there); t.height += 0.004F * there; break; }
        case 'c': {
            const Cells c = tile_cells(u * 24.0F, v * 24.0F, 24, 24, salt + 17U, 1.0F); const float open = soft(0.16F, 0.04F, c.second - c.first) * k.marks * soft(0.10F, 0.45F, r);
            t.color = mix(t.color * (0.85F + 0.3F * c.code), d.rim * 1.2F, 0.8F * open); t.height -= 0.0045F * open; break; }
        case 'b': { const float bump = tile_clouds(u, v, 13, 13, salt + 19U); t.height += 0.020F * k.marks * bump; t.color = t.color * (1.0F - 0.35F * k.marks * soft(0.55F, 0.3F, bump)); break; }
        case 'w': t.color = t.color * (0.92F + 0.16F * fibre); if (r > 0.93F) t.height += 0.0010F * fibre; break;
        default: t.color = t.color * (0.95F + 0.1F * fibre); break;
        }
        // Small bruises and bites of slugs
        const Cells c = tile_cells(u * 15.0F, v * 15.0F, 15, 15, salt + 23U); if (c.code > 0.93F) { const float s = soft(0.20F, 0.05F, c.first) * 0.45F; t.color = mix(t.color, mix(d.cap, Float3{0.25F, 0.16F, 0.09F}, 0.6F) * 0.6F, s); t.height -= 0.002F * s; }
        return t;
    });
}
constexpr int kGillsOnMap = 16;
PlantMaterial paint_under(const FungusKind& k, const Dials& d, std::uint32_t size, std::uint32_t salt) {
    const Float3 deep = d.below * (k.under == 'r' ? 0.55F : 0.30F);
    return paint_material(size, 0.012F, [&, salt, deep](float u, float v) {
        SurfaceTexel t; t.roughness = 0.75F; const float large = tile_clouds(u, v, 4, 4, salt);
        if (k.under == 'g' || k.under == 'r') { // v 0 at the rim, 1 at the stem
            const float x = u * kGillsOnMap + (k.under == 'r' ? 1.1F : 0.12F) * (tile_noise(u * 8.0F, v * 5.0F, 8, 5, salt + 3U) - 0.5F); float top = 0.0F;
            for (int g = -1; g <= kGillsOnMap; ++g) {
                const int kind = ((g % 4) + 4) % 4; const float length = kind == 0 ? 1.0F : kind == 2 ? 0.62F : 0.30F + 0.12F * tile_hash(g, 1, kGillsOnMap, 2, salt + 5U);
                const float away = std::abs(x - static_cast<float>(g) - 0.5F), wide = (k.under == 'r' ? 0.44F : 0.30F) * soft(length, length - 0.10F, v); if (wide > 0.0F) top = std::max(top, soft(wide, wide * 0.35F, away));
            }
            if (k.under == 'r') top = std::max(top, 0.55F * soft(0.55F, 0.9F, tile_noise(u * 16.0F + 6.0F * v, v * 9.0F, 16, 9, salt + 9U)));
            t.height = 0.030F * top * d.depth; t.color = mix(deep, d.below, top) * (0.85F + 0.3F * large); t.occlusion = 0.35F + 0.65F * top;
            const float rim = soft(0.035F, 0.0F, v); t.color = mix(t.color, d.rim, rim); t.height = std::lerp(t.height, 0.030F * d.depth, rim); t.occlusion = std::lerp(t.occlusion, 1.0F, rim);
        } else if (k.under == 'p') {
            const Cells c = tile_cells(u * static_cast<float>(k.gills), v * static_cast<float>(k.gills), k.gills, k.gills, salt + 13U, 0.55F); const float hole = soft(0.36F, 0.22F, c.first);
            t.height = -0.35F / static_cast<float>(k.gills) * hole; t.color = mix(d.below, deep, 0.85F * hole) * (0.85F + 0.3F * large); t.occlusion = 1.0F - 0.6F * hole;
        } else { const float fine = tile_clouds(u, v, 30, 30, salt + 15U); t.color = d.below * (0.75F + 0.3F * large + 0.2F * fine); t.height = 0.004F * fine; }
        return t;
    });
}
PlantMaterial paint_stem(const FungusKind& k, const Dials& d, std::uint32_t size, std::uint32_t salt) {
    return paint_material(size, 0.01F, [&, salt](float u, float v) { // v 0 at the foot
        SurfaceTexel t; const float fibre = tile_noise(u * 60.0F, v * 5.0F, 60, 5, salt), large = tile_clouds(u, v, 3, 4, salt + 3U), fine = tile_noise(u * 140.0F, v * 40.0F, 140, 40, salt + 5U);
        t.color = d.foot * (0.72F + 0.30F * large + 0.22F * fibre); t.height = 0.005F * fibre + 0.001F * fine; t.roughness = 0.70F;
        if (k.under == 'p' && k.form == 'c' && !k.wood) {
            const Cells c = tile_cells(u * 22.0F, v * 26.0F, 22, 26, salt + 7U);
            if (k.extra != 0U) { const float scab = soft(0.34F, 0.16F, c.first) * soft(0.25F, 0.6F, c.code + 0.3F * (1.0F - v)); t.color = mix(t.color, d.extra, 0.85F * scab); t.height += 0.006F * scab; } // dark scabs
            else { const float net = soft(0.16F, 0.04F, c.second - c.first) * soft(0.25F, 0.8F, v); t.color = t.color * (1.0F + 0.30F * net); t.height += 0.004F * net; }
        }
        // Earth clings to the foot
        const float earth = soft(0.16F, 0.02F, v + 0.16F * (tile_clouds(u, v, 9, 14, salt + 9U) - 0.5F)); t.color = mix(t.color, Float3{0.075F, 0.048F, 0.030F}, 0.85F * earth); t.height += 0.008F * earth * fine;
        return t;
    });
}

// One fruit. `f.z` is up for its cap, `f.y` away from what it grows on.
struct Fruit { Seat seat; Float3 away; float size, age; std::uint32_t code; };

class Grower {
public:
    Grower(FungusKind kind, Dials dials, std::uint32_t base, bool film) : k(kind), d(dials), base_(base), film_(film) {}
    void fruit(Builder& b, const Fruit& fruit, float detail) const;
private:
    FungusKind k; Dials d; std::uint32_t base_; bool film_;
    std::uint32_t part(std::uint32_t p) const { return base_ + p; }
    std::uint32_t tone(Rolls& roll) const { const float s = roll(0.84F, 1.12F), warm = roll(-0.05F, 0.05F); return pack_color({s * (1.0F + warm), s, s * (1.0F - warm)}, k.light); }
    void cap(Builder& b, Frame f, float R, float stem, float stemRadius, float age, Rolls roll, std::uint32_t color, std::uint32_t phase, float detail) const;
    void ball(Builder& b, const Frame& f, Float3 scale, std::uint32_t p, int nu, int nv, std::uint32_t phase, const std::function<float(Float3)>& push, const std::function<std::uint32_t(Float3)>& color) const {
        b.sheet(part(p), nu, nv, phase, [&](float u, float v) { const float a = kTurn * u, w = std::numbers::pi_v<float> * (1.0F - v); const Float3 n{std::cos(a) * std::sin(w), std::sin(a) * std::sin(w), std::cos(w)}; const float r = 1.0F + push(n); return in(f, {n.x * r * scale.x, n.y * r * scale.y, n.z * r * scale.z}); },
                [&](float u, float v) { const float a = kTurn * u, w = std::numbers::pi_v<float> * (1.0F - v); return color({std::cos(a) * std::sin(w), std::sin(a) * std::sin(w), std::cos(w)}); });
    }
    void branch(Builder& b, Float3 at, Float3 way, float length, float r, int left, Rolls& roll, std::uint32_t phase, float detail) const;
};

void Grower::cap(Builder& b, Frame f, float R, float stem, float stemRadius, float age, Rolls roll, std::uint32_t color, std::uint32_t phase, float detail) const {
    const float old = age * age, dome = k.dome > 0.0F ? k.dome * std::lerp(1.45F, 0.65F, age) : k.dome * std::lerp(1.2F, 0.85F, age), dip = k.dip * std::lerp(0.25F, 1.0F, age), up = (k.dome > 0.0F && k.side < 0.5F ? 0.22F : 0.0F) * old * roll(0.0F, 1.6F);
    const float round = k.dome > 0.5F ? 0.55F : 0.75F, rolled = k.roll * std::lerp(1.2F, 0.4F, age), wave = k.wave * std::lerp(0.35F, 1.2F, age) * roll(0.6F, 1.4F);
    std::array<std::array<float, 3>, 5> waves; for (std::size_t i = 0; i < 5U; ++i) waves[i] = {static_cast<float>(2 + i * 2) + std::floor(roll() * 2.0F), roll() * kTurn, roll(0.5F, 1.0F) / (1.0F + 0.35F * static_cast<float>(i))};
    const auto ripple = [&](float u) { float s = 0.0F; for (const auto& w : waves) s += w[2] * std::sin(kTurn * u * w[0] + w[1]); return s * 0.5F; };
    const float lope = roll(0.0F, 0.12F) + 0.35F * wave, slant = roll() * kTurn;
    const auto reach = [&](float u) { return R * (1.0F + k.side * std::cos(kTurn * u)) / (1.0F + 0.55F * k.side) * (1.0F + lope * std::cos(kTurn * u + slant) + 0.22F * wave * ripple(u + 0.21F)); };
    const float inner = std::clamp(stemRadius / R, 0.02F, 0.8F), down = k.run * stem, hollow = k.dip > 0.8F ? 1.0F : 0.55F;
    const auto top = [&](float u, float t) {
        const float t2 = t * t; return R * (dome * std::pow(std::max(1.0F - t2, 0.0F), round) - dip * std::pow(1.0F - soft(0.0F, hollow, t), k.dip > 0.8F ? 1.6F : 1.0F) + up * t2 * t2 + wave * 0.55F * t2 * t * ripple(u) - rolled * 0.55F * soft(0.72F, 1.0F, t) * soft(0.0F, 1.0F, t));
    };
    const auto at = [&](float u, float t, float z) { const float r = reach(u) * t * (1.0F - 0.10F * rolled * soft(0.93F, 1.0F, t)), a = kTurn * u; return in(f, {std::sin(a) * r, std::cos(a) * r, z}); };
    const auto capAt = [&](float u, float v) { const float t = 1.0F - v; return at(u, t, top(u, t)); };
    const int nu = std::max(8, static_cast<int>((film_ ? 96.0F : 40.0F) * detail)), nv = std::max(3, static_cast<int>((film_ ? 30.0F : 13.0F) * detail));
    b.sheet(part(kCap), nu, nv, phase, capAt, [&](float, float) { return color; }, [&](float u, float v) { const float t = (1.0F - v) * 0.48F; return std::array<float, 2>{0.5F + t * std::sin(kTurn * u), 0.5F + t * std::cos(kTurn * u)}; });
    // The lower side: flesh, gills that hang from it, and how far it runs down the stem
    const int gills = k.under == 'g' || k.under == 'r' ? std::max(1, static_cast<int>(std::lround(static_cast<float>(k.gills) * std::clamp(d.vary, 0.25F, 3.0F) / kGillsOnMap))) * kGillsOnMap : 0;
    const bool carved = gills > 0 && detail >= 0.95F && film_;
    const auto under = [&](float u, float v, float lift) {
        const float t = std::lerp(1.0F, inner, v), s = 1.0F - t; float z = top(u, t) - k.thick * R * std::pow(s, 0.55F) * (k.side > 0.5F ? 0.55F + 0.9F * v : 1.0F) - 0.012F * R * soft(0.0F, 0.03F, v);
        const float steep = std::pow(v, 1.9F); z = std::lerp(z, z - down, steep); z -= lift;
        return at(u, k.run > 0.5F ? std::lerp(t, inner, 0.35F * v * (1.0F - v) * k.run) : t, z);
    };
    const int un = carved ? gills * 4 : nu, uv = std::max(3, static_cast<int>((film_ ? 26.0F : 9.0F) * detail));
    const float hang = 0.085F * R * d.depth * (k.under == 'r' ? 0.45F : 1.0F);
    const auto gill = [&](float u, float v) { // carved: every fourth point is the edge of a gill
        const float g = u * static_cast<float>(gills), n = std::floor(g), away = std::abs(g - n - 0.5F); const int kind = static_cast<int>(n) & 3; const float length = kind == 0 ? 1.0F : kind == 2 ? 0.62F : 0.34F;
        return hang * soft(0.30F, 0.02F, away) * soft(0.0F, 0.10F, v) * soft(length, length - 0.16F, v) * (1.0F - 0.4F * v);
    };
    b.sheet(part(kUnder), un, uv, phase, [&](float u, float v) { return under(-u, v, carved ? gill(u, v) : 0.0F); }, [&](float, float) { return color; }, [&](float u, float v) {
        if (gills > 0) return std::array<float, 2>{u * static_cast<float>(gills) / kGillsOnMap, 0.004F + 0.99F * v};
        const float t = std::lerp(1.0F, inner, v) * 0.5F; return std::array<float, 2>{0.5F + t * std::sin(kTurn * u), 0.5F + t * std::cos(kTurn * u)};
    }, false, carved ? 0.12F / static_cast<float>(gills) : 0.004F);
    if (k.mark == 'w' && detail > 0.2F) { // warts: what is left of the skin that the young cap broke through
        const int count = static_cast<int>(85.0F * k.marks * std::lerp(1.2F, 0.75F, age)); const int n = detail > 0.9F ? 8 : 5;
        for (int i = 0; i < count; ++i) {
            const float t = std::sqrt((static_cast<float>(i) + 0.5F) / static_cast<float>(count)) * 0.97F, u = static_cast<float>(i) * 0.618034F + roll(-0.02F, 0.02F), e = 0.01F, r = R * roll(0.045F, 0.098F) * (1.1F - 0.45F * t);
            const Float3 o = capAt(u, 1.0F - t), normal = unit3(cross3(capAt(u + e, 1.0F - t) - capAt(u - e, 1.0F - t), capAt(u, std::min(1.0F, 1.0F - t + e)) - capAt(u, std::max(0.0F, 1.0F - t - e))));
            Frame w; w.at = o; w.z = normal; w.x = unit3(cross3(f.y, normal)); w.y = cross3(normal, w.x); const auto salt = static_cast<std::uint32_t>(roll() * 1.0e6F); const float high = roll(0.35F, 0.8F);
            b.sheet(part(kExtra), n, 3, phase, [&](float a, float v) { const float x = kTurn * a, q = (1.0F - v) * r * (1.0F + 0.55F * (noise3({std::cos(x) * 1.4F, std::sin(x) * 1.4F, 0.0F}, salt) - 0.5F)); return in(w, {std::cos(x) * q, std::sin(x) * q, r * high * std::pow(v, 0.45F) * (0.8F + 0.4F * noise3({std::cos(x) * v * 2.0F, std::sin(x) * v * 2.0F, 3.0F}, salt)) - 0.1F * r}); }, [&](float, float v) { return pack_color(d.extra * (0.75F + 0.3F * v), k.light); });
        }
    }
    if (k.form == 'd') for (int i = 0; i < 24 && detail > 0.2F; ++i) { // drops of red juice
        const float t = roll(0.1F, 0.95F), u = roll(), r = R * roll(0.035F, 0.085F); Frame w = f; w.at = capAt(u, 1.0F - t);
        ball(b, w, {r, r, r * 0.85F}, kExtra, detail > 0.9F ? 14 : 7, detail > 0.9F ? 9 : 5, phase, [](Float3) { return 0.0F; }, [&](Float3) { return pack_color(d.extra, 0.8F); });
    }
    if (k.form == 'n') for (int i = 0; i < 5 && detail > 0.2F; ++i) { // eggs
        const float a = kTurn * static_cast<float>(i) / 5.0F, r = R * 0.27F, o = i == 4 ? 0.0F : 0.36F * R; Frame w = f; w.at = in(f, {std::cos(a) * o, std::sin(a) * o, top(0.0F, 0.3F) + r * 0.55F});
        ball(b, w, {r, r, r * 0.55F}, kExtra, 14, 8, phase, [](Float3) { return 0.0F; }, [&](Float3) { return pack_color(d.extra, 0.2F); });
    }
}

void Grower::branch(Builder& b, Float3 at, Float3 way, float length, float r, int left, Rolls& roll, std::uint32_t phase, float detail) const {
    const Float3 side = unit3({roll(-1, 1), roll(-0.4F, 1), roll(-1, 1)}); const float bend = roll(-0.18F, 0.18F) * length; const float t0 = static_cast<float>(left) / 6.0F, t1 = static_cast<float>(left - 1) / 6.0F;
    const auto path = [&](float t) { return at + way * (length * t) + side * (bend * std::sin(std::numbers::pi_v<float> * 0.5F * t)); }; const float end = left <= 1 ? r * 0.35F : r * 0.80F;
    const auto color = [&](float, float v) { const float t = std::lerp(t0, t1, v); return pack_color(left <= 1 ? mix(mix(d.cap, d.foot, 0.15F), d.extra, v) : mix(d.cap, d.foot, soft(0.45F, 1.0F, t)), k.light); };
    b.tube(part(kExtra), path, r, end, detail > 0.9F ? 8 : detail > 0.4F ? 5 : 3, detail > 0.9F ? 5 : 2, phase, color);
    if (left <= 1) return;
    const Float3 tip = path(1.0F), on = unit3(path(1.0F) - path(0.8F)), other = unit3(cross3(on, side)), across = cross3(on, other); const int count = roll() < 0.35F ? 3 : 2; const float turn = roll() * kTurn;
    for (int i = 0; i < count; ++i) { const float a = turn + kTurn * static_cast<float>(i) / static_cast<float>(count), open = roll(0.28F, 0.55F); branch(b, tip, unit3(on + (other * std::cos(a) + across * std::sin(a)) * open + Float3{0, 0.28F, 0}), length * roll(0.62F, 0.88F), end * 0.92F, left - 1, roll, phase, detail); }
}

void Grower::fruit(Builder& b, const Fruit& fruit, float detail) const {
    Rolls roll{fruit.code}; const float age = fruit.age, size = k.size * fruit.size, R = size * 0.5F * (k.form == 'c' && k.side < 0.5F ? std::lerp(0.45F, 1.0F, std::pow(age, 0.7F)) : std::lerp(0.6F, 1.0F, age)); const auto phase = static_cast<std::uint32_t>(roll() * 255.9F); const std::uint32_t color = tone(roll);
    const Float3 up{0, 1, 0}, n = fruit.seat.normal; const Float3 root = fruit.seat.at;
    const Float3 lean = unit3(Float3{roll(-1, 1), 0.0F, roll(-1, 1)}); // any level direction
    Frame stand; stand.z = unit3(mix(up, n, 0.25F) + lean * roll(0.0F, 0.18F)); stand.x = unit3(cross3(std::abs(stand.z.x) < 0.9F ? Float3{1, 0, 0} : Float3{0, 0, 1}, stand.z)); stand.y = cross3(stand.z, stand.x); stand.at = root;
    if (k.form == 'c' && k.side >= 0.58F) { // a shelf: level, away from the wood
        Float3 away = n - up * dot3(n, up); if (length3(away) < 0.25F) away = lean; away = unit3(unit3(away) + lean * 0.35F);
        const float tilt = roll(-0.10F, 0.28F); Frame f; f.y = unit3(away + up * tilt); f.x = unit3(cross3(f.y, up)); f.z = cross3(f.x, f.y);
        if (dot3(n, up) < -0.45F) { f.y = away; f.z = unit3(up * -1.0F + away * 0.3F); f.x = unit3(cross3(f.y, f.z)); f.z = cross3(f.x, f.y); }
        const float foot = k.stem * size; f.at = root + f.y * (foot - 0.06F * R) ;
        if (foot > 0.0F) b.tube(part(kStem), [&](float t) { return root - n * (0.05F * R) + (f.at + f.y * (0.10F * R) - f.z * (0.12F * R) - root) * t; }, k.stemWidth * R, k.stemWidth * R * 1.1F, std::max(5, static_cast<int>(16.0F * detail)), 3, phase, [&](float, float) { return color; });
        cap(b, f, R, foot, k.stemWidth * R * 0.6F, age, roll, color, phase, detail); return;
    }
    if (k.form == 'c' || k.form == 'n' || k.form == 'd') {
        const float width = std::max(k.stemWidth * R * std::lerp(1.5F, 1.0F, age), 0.0004F), tall = k.stem * size * std::lerp(0.55F, 1.0F, age) * roll(0.85F, 1.15F);
        // The stem starts away from its neighbours and turns up
        const Float3 out = fruit.away; const Float3 start = root - n * (0.25F * width), first = unit3(n * 0.5F + up * 0.5F + out * 1.1F), crook = lean * (roll(-0.10F, 0.10F) * tall);
        const auto path = [&](float t) { const float s = t * t * (3.0F - 2.0F * t); return start + mix(first * (tall * t), Float3{first.x * tall * 0.55F, 0.0F, first.z * tall * 0.55F} + up * (tall * (t + 0.0F)), s * 0.75F + 0.25F * t) + crook * std::sin(3.0F * t); };
        const float sides = std::max(5.0F, (film_ ? 28.0F : 12.0F) * detail); const Float3 a0 = unit3(cross3(path(1.0F) - path(0.0F), std::abs(first.x) < 0.9F ? Float3{1, 0, 0} : Float3{0, 0, 1}));
        const auto shape = [&](float u, float v) {
            const Float3 t = unit3(path(std::min(v + 0.02F, 1.0F)) - path(std::max(v - 0.02F, 0.0F))), x = unit3(a0 - t * dot3(a0, t)), y = cross3(t, x), o = path(v); const float a = kTurn * u;
            float r = width * (1.0F + k.bulb * std::exp(-v * v / 0.035F) - 0.12F * v + 0.10F * (noise3(Float3{std::cos(a), std::sin(a), v * 5.0F} * 1.3F, fruit.code) - 0.5F));
            if (k.mark == 'w' && k.bulb > 0.5F) r *= 1.0F + 0.10F * std::max(0.0F, std::sin(v * 95.0F)) * soft(0.26F, 0.12F, v); // rings of scales on the bulb
            return o + (x * std::cos(a) + y * std::sin(a)) * r;
        };
        b.sheet(part(kStem), static_cast<int>(sides), std::max(3, static_cast<int>((film_ ? 34.0F : 9.0F) * detail)), phase, shape, [&](float, float) { return color; });
        Frame f; f.at = path(1.0F); f.z = unit3(unit3(path(1.0F) - path(0.85F)) + up * 0.5F + lean * roll(0.0F, 0.22F)); f.y = length3(out) > 0.1F ? unit3(out - f.z * dot3(out, f.z)) : unit3(cross3(f.z, a0)); f.x = cross3(f.y, f.z);
        // The cap sits so that the flesh closes round the top of the stem
        const float inner = std::clamp(width / R, 0.02F, 0.8F), dome = k.dome > 0.0F ? k.dome * std::lerp(1.45F, 0.65F, age) : k.dome, dip = k.dip * std::lerp(0.25F, 1.0F, age);
        const float sit = R * (dome * std::pow(1.0F - inner * inner, k.dome > 0.5F ? 0.55F : 0.75F) - dip * std::pow(1.0F - soft(0.0F, k.dip > 0.8F ? 1.0F : 0.55F, inner), k.dip > 0.8F ? 1.6F : 1.0F) - k.thick * std::pow(1.0F - inner, 0.55F));
        f.at = f.at - f.z * (sit - 0.02F * R);
        cap(b, f, R, tall, width * 0.96F, age, roll, color, phase, detail);
        if (k.ring && age > 0.35F && detail > 0.2F) { // the torn veil
            const float v0 = 0.74F; const Float3 o = path(v0), t = unit3(path(v0 + 0.03F) - path(v0 - 0.03F)), x = unit3(a0 - t * dot3(a0, t)), y = cross3(t, x); const float w = width * (k.mark == 'w' ? 1.5F : 0.55F); const auto salt = fruit.code;
            b.sheet(part(kExtra), std::max(10, static_cast<int>(48.0F * detail)), std::max(2, static_cast<int>(7.0F * detail)), phase, [&](float u, float v) { const float a = kTurn * u, r = width * 0.86F + w * std::pow(v, 0.75F), fold = std::sin(a * 13.0F) * 0.05F * w * v; return o + (x * std::cos(a) + y * std::sin(a)) * (r + fold) - t * (w * 0.95F * v * v + 0.16F * w * v * noise3({std::cos(a) * 2.0F, std::sin(a) * 2.0F, 1.0F}, salt)); },
                    [&](float, float v) { return pack_color(mix(d.foot, k.mark == 'w' ? d.extra : d.below, v), 0.5F); });
        }
        return;
    }
    const auto plain = [&](Float3 c, float s = 1.0F) { return pack_color(c * s, k.light); };
    if (k.form == 'm' || k.form == 'v') {
        const float tall = k.stem * size * std::lerp(0.6F, 1.0F, age), width = k.stemWidth * R; const auto path = [&](float t) { return root + stand.z * (tall * t - 0.1F * width) + lean * (0.06F * tall * std::sin(3.0F * t)); };
        b.tube(part(kStem), path, width * 1.15F, width * 0.9F, std::max(6, static_cast<int>(30.0F * detail)), std::max(3, static_cast<int>(24.0F * detail)), phase, [&](float, float) { return color; });
        Frame f = stand; const float high = R * k.dome; f.at = path(1.0F) + f.z * (high * 0.72F); const int across = 13, along = 8; const auto salt = fruit.code;
        const auto cells = [&](Float3 q) { const float a = std::atan2(q.y, q.x) / kTurn + 0.5F, w = std::acos(std::clamp(q.z, -1.0F, 1.0F)) / std::numbers::pi_v<float>; const float bend = 0.3F * noise3(q * 3.0F, salt + 5U); return tile_cells(a * across + bend, w * along, across, 64, salt, 0.85F); };
        const auto pit = [&](Float3 q) { const Cells c = cells(q); return soft(0.05F, 0.42F, c.second - c.first); };
        ball(b, f, {R, R, high}, kExtra, std::max(10, static_cast<int>((film_ ? 200.0F : 60.0F) * detail)), std::max(6, static_cast<int>((film_ ? 150.0F : 40.0F) * detail)), phase, [&](Float3 q) { return 0.05F - 0.30F * pit(q) + 0.10F * (noise3(q * 2.0F, salt + 7U) - 0.5F) - 0.22F * soft(0.2F, 1.0F, q.z) + 0.03F * (noise3(q * 22.0F, salt + 9U) - 0.5F); },
             [&](Float3 q) { const float p = pit(q); return plain(mix(d.rim, mix(d.cap, d.below, soft(0.4F, 1.0F, p)), p), 0.85F + 0.3F * noise3(q * 9.0F, salt + 11U)); });
        if (k.form == 'v' && detail > 0.12F) { // the lace skirt
            const int lines = detail > 0.6F ? 22 : 12, rows = lines / 2; const float drop = tall * 0.68F;
            const auto lace = [&](float u, float v) { const float a = kTurn * u, r = R * (0.75F + 1.55F * std::pow(v, 0.8F)) * (1.0F + 0.06F * std::sin(5.0F * a + 1.3F)); return in(f, {std::cos(a) * r, std::sin(a) * r, -high * 0.55F - drop * v * (1.0F - 0.18F * v)}); };
            for (int i = 0; i < lines; ++i) for (int j = 0; j < rows; ++j) for (const float s : {-1.0F, 1.0F}) { // a net of meshes that open wider below
                const float u = (static_cast<float>(i) + 0.5F * static_cast<float>(j & 1)) / static_cast<float>(lines), v = static_cast<float>(j) / static_cast<float>(rows), u1 = u + s * 0.5F / static_cast<float>(lines), v1 = static_cast<float>(j + 1) / static_cast<float>(rows);
                b.tube(part(kExtra), [&](float t) { return lace(std::lerp(u, u1, soft(0.0F, 1.0F, t)), std::lerp(v, v1, t)); }, R * 0.030F, R * 0.030F, detail > 0.6F ? 5 : 3, detail > 0.6F ? 4 : 2, phase, [&](float, float) { return pack_color(d.extra, 0.6F); });
            }
        }
    } else if (k.form == 'r') {
        const int trunks = detail > 0.4F ? 7 : 4;
        for (int i = 0; i < trunks; ++i) { const float a = static_cast<float>(i) * 2.39996F, o = i == 0 ? 0.0F : 0.35F; branch(b, root + (stand.x * std::cos(a) + stand.y * std::sin(a)) * (0.12F * R * o) - stand.z * (0.08F * R), unit3(stand.z + (stand.x * std::cos(a) + stand.y * std::sin(a)) * o), R * 0.46F, R * 0.085F, detail > 0.9F ? 6 : detail > 0.4F ? 5 : 4, roll, phase, detail); }
    } else if (k.form == 'l') {
        Frame f = stand; f.at = root + n * (0.55F * R); const Float3 scale{R * 0.72F, R * 0.72F, R * 0.72F}; const auto salt = fruit.code;
        const auto bulge = [&](Float3 q) { return 0.75F * (clouds3(q * 1.5F, salt) - 0.5F) - 0.25F * soft(-0.3F, -1.0F, q.z); };
        ball(b, f, scale, kExtra, std::max(10, static_cast<int>(48.0F * detail)), std::max(6, static_cast<int>(30.0F * detail)), phase, bulge, [&](Float3) { return plain(d.foot, 0.85F); });
        const int count = static_cast<int>((film_ ? 2600.0F : 600.0F) * std::max(detail * detail, 0.12F)); const float w = R * 0.021F / std::sqrt(std::max(detail, 0.3F));
        for (int i = 0; i < count; ++i) {
            const float z = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(count), a = static_cast<float>(i) * 2.39996F, s = std::sqrt(1.0F - z * z); const Float3 q{std::cos(a) * s, std::sin(a) * s, z}; const float r = 1.0F + bulge(q); const Float3 o = in(f, {q.x * r * scale.x, q.y * r * scale.y, q.z * r * scale.z}), out = f.x * q.x + f.y * q.y + f.z * q.z;
            const float length = R * roll(0.22F, 0.46F) * std::lerp(0.5F, 1.6F, soft(0.7F, -0.7F, z)) * (0.6F + 0.8F * noise3(q * 3.0F, salt + 9U));
            b.tube(part(kExtra), [&](float t) { return o + out * (length * 0.55F * t * (1.0F - 0.45F * t)) - up * (length * 0.85F * t * t); }, w, w * 0.30F, 3, detail > 0.6F ? 4 : 2, phase, [&](float, float v) { return pack_color(mix(d.cap, d.rim, v), k.light); });
        }
    } else if (k.form == 's') {
        const int rays = 5 + static_cast<int>(roll() * 2.99F); const bool ball0 = k.extra != 0U; const float curl = std::lerp(0.4F, 1.35F, age), base0 = 0.28F * R;
        for (int i = 0; i < rays; ++i) {
            const float a = kTurn * (static_cast<float>(i) + roll(-0.12F, 0.12F)) / static_cast<float>(rays), length = R * roll(0.85F, 1.1F); const Float3 out = stand.x * std::cos(a) + stand.y * std::sin(a), side = stand.x * -std::sin(a) + stand.y * std::cos(a);
            for (const float face : {1.0F, -1.0F}) b.sheet(part(kExtra), 6, std::max(4, static_cast<int>(18.0F * detail)), phase, [&](float u, float v) {
                const float w = std::sin(std::numbers::pi_v<float> / static_cast<float>(rays)) * (base0 * 1.25F + 0.35F * length * v) * std::pow(1.0F - v, 0.62F) * 1.25F + 0.001F * R, bend = curl * v * 1.9F, x = face > 0.0F ? u : 1.0F - u;
                const float along = base0 * 0.8F + length * std::sin(bend) / std::max(curl * 1.9F, 0.1F), high = length * (1.0F - std::cos(bend)) / std::max(curl * 1.9F, 0.1F);
                return root + out * along + side * ((x - 0.5F) * 2.0F * w) + stand.z * (0.30F * R - high * 0.62F + 0.06F * R * (x - 0.5F) * (x - 0.5F) * 4.0F + (face > 0.0F ? 0.0F : -0.055F * R * (1.0F - v) * (1.0F - std::pow(2.0F * std::abs(x - 0.5F), 4.0F))));
            }, [&](float u, float v) { return plain(face > 0.0F ? d.cap : d.rim, 0.65F + 0.6F * noise3({u * 4.0F, v * 9.0F, static_cast<float>(i)}, fruit.code)); });
        }
        Frame f = stand; f.at = root + stand.z * (0.30F * R + (ball0 ? 0.24F * R : 0.0F)); const float r = R * 0.42F;
        if (ball0) ball(b, f, {r, r, r * 0.92F}, kExtra, std::max(8, static_cast<int>(40.0F * detail)), std::max(6, static_cast<int>(36.0F * detail)), phase, [&](Float3 q) { return 0.34F * std::exp(-(1.0F - q.z) / 0.03F) - 0.7F * std::exp(-(1.0F - q.z) / 0.0025F) + 0.05F * (noise3(q * 3.0F, fruit.code) - 0.5F); }, [&](Float3 q) { return plain(d.extra, (0.75F + 0.4F * noise3(q * 7.0F, 5U)) * (1.0F - 0.75F * std::exp(-(1.0F - q.z) / 0.02F))); });
        else { f.at = root + stand.z * (0.30F * R); ball(b, f, {base0 * 1.1F, base0 * 1.1F, base0 * 0.25F}, kExtra, 16, 6, phase, [](Float3) { return 0.0F; }, [&](Float3) { return plain(d.cap); }); }
    } else if (k.form == 'k') { // a dodecahedron of arms, inflated and crumpled
        const float g = 1.618034F, h = 1.0F / g; std::vector<Float3> corners; for (const float x : {-1.0F, 1.0F}) for (const float y : {-1.0F, 1.0F}) { for (const float z : {-1.0F, 1.0F}) corners.push_back({x, y, z}); corners.push_back({0.0F, x * h, y * g}); corners.push_back({x * h, y * g, 0.0F}); corners.push_back({x * g, 0.0F, y * h}); }
        for (Float3& c : corners) c = unit3(unit3(c) + Float3{roll(-1, 1), roll(-1, 1), roll(-1, 1)} * 0.10F);
        const auto place = [&](Float3 q, float r) { return root + stand.x * (q.x * r * R * 0.85F) + stand.y * (q.y * r * R * 0.85F) + stand.z * ((q.z * r + 0.86F) * R); };
        for (std::size_t i = 0; i < corners.size(); ++i) for (std::size_t j = i + 1U; j < corners.size(); ++j) {
            if (length3(corners[i] - corners[j]) > 0.93F) continue; const std::uint32_t salt = fruit.code + static_cast<std::uint32_t>(i * 31U + j);
            const auto path = [&](float t) { return unit3(mix(corners[i], corners[j], t)); }; const int sides = std::max(5, static_cast<int>(18.0F * detail)), steps = std::max(3, static_cast<int>(30.0F * detail));
            b.sheet(part(kExtra), sides, steps, phase, [&](float u, float v) { const Float3 o = path(v), t = unit3(corners[j] - corners[i]), y = unit3(cross3(t, o)); const float a = kTurn * u, r = 0.105F * (1.0F + 0.35F * std::pow(std::abs(2.0F * v - 1.0F), 3.0F)) * (1.0F + 0.55F * (noise3(Float3{std::cos(a) * 1.5F, std::sin(a) * 1.5F, v * 9.0F}, salt) - 0.5F)); return place(o + (o * std::cos(a) + y * std::sin(a)) * r, 1.0F); },
                    [&](float u, float v) { const bool inside = std::cos(kTurn * u) < -0.45F; return plain(inside ? mix(d.cap, d.extra, 0.75F) : mix(d.cap, d.rim, noise3({u * 6.0F, v * 14.0F, 1.0F}, salt))); });
        }
        Frame f = stand; f.at = root; ball(b, f, {R * 0.42F, R * 0.42F, R * 0.24F}, kExtra, 24, 10, phase, [&](Float3 q) { return 0.2F * (noise3(q * 3.0F, fruit.code) - 0.5F); }, [&](Float3) { return plain(d.foot); });
    } else if (k.form == 'f') {
        const float tall = k.stem * size * roll(0.6F, 1.3F) * std::lerp(0.5F, 1.0F, age), w = k.stemWidth * R * roll(0.8F, 1.3F); const Float3 way = unit3(up + fruit.away * 0.45F + lean * 0.2F);
        b.sheet(part(kExtra), std::max(6, static_cast<int>(28.0F * detail)), std::max(5, static_cast<int>(40.0F * detail)), phase, [&](float u, float v) { const float a = kTurn * u, r = w * between({{0.0F, 0.55F}, {0.25F, 0.7F}, {0.65F, 1.1F}, {0.88F, 0.85F}, {1.0F, 0.0F}}, v) * (1.0F + 0.4F * (clouds3(Float3{std::cos(a), std::sin(a), v * 5.0F} * 1.2F, fruit.code) - 0.5F) + 0.14F * (noise3(Float3{std::cos(a) * 5.0F, std::sin(a) * 5.0F, v * 26.0F}, fruit.code + 3U) - 0.5F)); return root + way * (tall * v) + fruit.away * (0.1F * tall * std::sin(2.5F * v)) + (stand.x * std::cos(a) + stand.y * std::sin(a)) * r; },
                [&](float u, float v) { return plain(mix(d.cap, d.rim, soft(0.80F, 1.0F, v) * 0.8F), 0.7F + 0.6F * noise3({u * 9.0F, v * 30.0F, 0.0F}, fruit.code)); });
    } else if (k.form == 'p') {
        const auto salt = fruit.code; Frame f = stand; f.at = root + stand.z * (R * 0.72F);
        ball(b, f, {R, R, R * 0.95F}, kExtra, std::max(10, static_cast<int>(60.0F * detail)), std::max(7, static_cast<int>(44.0F * detail)), phase, [&](Float3 q) { return 0.10F * (clouds3(q * 1.5F, salt) - 0.5F) - 0.38F * soft(-0.35F, -0.9F, q.z) + 0.02F * (noise3(q * 12.0F, salt) - 0.5F); }, [&](Float3 q) { return plain(mix(d.cap, d.rim, clouds3(q * 2.5F, salt + 3U))); });
        for (int i = 0; i < static_cast<int>(420.0F * detail) && detail > 0.2F; ++i) { const float z = 1.0F - 1.55F * (static_cast<float>(i) + 0.5F) / (420.0F * detail), a = static_cast<float>(i) * 2.39996F, s = std::sqrt(1.0F - z * z); const Float3 q{std::cos(a) * s, std::sin(a) * s, z}, out = f.x * q.x + f.y * q.y + f.z * q.z; const float h = R * 0.055F * roll(0.5F, 1.2F); const Float3 o = in(f, q * (R * 0.96F)); b.tube(part(kExtra), [&](float t) { return o + out * (h * t); }, h * 0.55F, h * 0.08F, 4, 1, phase, [&](float, float) { return plain(d.extra); }); }
    } else if (k.form == 'j') {
        const auto salt = fruit.code; Frame f; f.at = root; f.z = n; f.x = unit3(cross3(lean, n)); f.y = cross3(n, f.x); const auto fold = [&](Float3 q) { const float w = 5.0F * noise3(q * 2.4F, salt) + 2.6F * noise3(q * 4.6F, salt + 3U); return std::pow(std::abs(std::sin(w * 3.1F)), 0.55F); };
        ball(b, f, {R, R * roll(0.6F, 1.0F), R * 0.65F}, kExtra, std::max(12, static_cast<int>((film_ ? 110.0F : 40.0F) * detail)), std::max(8, static_cast<int>((film_ ? 80.0F : 26.0F) * detail)), phase, [&](Float3 q) { return 0.42F * fold(q) - 0.25F + 0.35F * (noise3(q * 1.7F, salt + 5U) - 0.5F); }, [&](Float3 q) { return plain(mix(d.cap * 0.8F, d.rim, fold(q))); });
    } else if (k.form == 'o') { // many small shelves on one thick, branched foot
        Frame f = stand; ball(b, f, {R * 0.45F, R * 0.45F, R * 0.5F}, kExtra, 24, 14, phase, [&](Float3 q) { return 0.3F * (noise3(q * 3.0F, fruit.code) - 0.5F); }, [&](Float3) { return plain(d.below, 0.7F); });
        const int count = static_cast<int>((detail > 0.5F ? 95.0F : detail > 0.25F ? 55.0F : 26.0F) * d.vary); const float each = 0.40F / std::sqrt(std::max(static_cast<float>(count) / 95.0F, 0.2F));
        for (int i = 0; i < count; ++i) {
            const float z = 0.97F - 0.95F * (static_cast<float>(i) + 0.5F) / static_cast<float>(count), a = static_cast<float>(i) * 2.39996F, s = std::sqrt(1.0F - z * z); const Float3 out = unit3(f.x * (std::cos(a) * s) + f.y * (std::sin(a) * s) + f.z * z);
            Frame g; g.y = unit3(out + Float3{roll(-1, 1), roll(-0.2F, 1), roll(-1, 1)} * 0.35F); Float3 hold = up * (1.25F - 0.75F * z) + lean * z + f.x * (z * std::cos(a * 1.7F)) + f.y * (z * std::sin(a * 1.7F)); g.x = unit3(cross3(g.y, hold)); g.z = cross3(g.x, g.y); g.at = root + out * (R * roll(0.48F, 0.72F));
            Rolls own{fruit.code + static_cast<std::uint32_t>(i) * 977U}; const std::uint32_t c = tone(own); cap(b, g, R * each * roll(0.75F, 1.2F), 0.0F, R * 0.03F, roll(0.3F, 1.0F), own, c, static_cast<std::uint32_t>(i * 37) & 255U, detail * 0.95F);
        }
    }
}
} // namespace

std::vector<std::string> fungus_names() { std::vector<std::string> n; for (const auto& k : K) n.emplace_back(k.name); return n; }

bool plan_fungus(const std::string& name, const GrowthContext& context, std::map<std::string, std::string>& settings, PlantAsset& out, GrowthLevel& level, std::string* error) {
    const auto found = std::find_if(std::begin(K), std::end(K), [&](const FungusKind& k) { return name == k.name; });
    if (found == std::end(K)) { std::string known; for (const auto& k : K) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no fungus is called '" + name + "'; there are " + known); return false; }
    FungusKind k = *found; Dials d;
    d.cap = hex(k.cap); d.rim = hex(k.rim); d.below = hex(k.below); d.foot = hex(k.foot); d.extra = hex(k.extra);
    float map = context.film ? 1024.0F : 256.0F, shape = 1.0F, gills = 1.0F, warts = 1.0F, tall = 1.0F, wide = 1.0F, wave = 1.0F, wax = -1.0F, light = -1.0F;
    if (!take_number(settings, "fungus_count", d.count, 1, 2000, error) || !take_number(settings, "fungus_size", d.size, 0.05F, 10, error) || !take_number(settings, "fungus_age", d.age, 0, 1, error) || !take_number(settings, "fungus_clusters", d.clusters, 0, 1, error) || !take_number(settings, "fungus_spacing", d.spacing, 0.1F, 10, error) ||
        !take_number(settings, "fungus_map", map, 64, 4096, error) || !take_number(settings, "cap_dome", shape, 0, 4, error) || !take_number(settings, "cap_wave", wave, 0, 5, error) || !take_number(settings, "cap_marks", warts, 0, 3, error) || !take_number(settings, "stem_length", tall, 0, 6, error) || !take_number(settings, "stem_width", wide, 0.1F, 5, error) ||
        !take_number(settings, "gill_count", gills, 0.25F, 3, error) || !take_number(settings, "gill_depth", d.depth, 0, 3, error) || !take_number(settings, "fungus_wax", wax, 0, 1, error) || !take_number(settings, "fungus_light", light, 0, 1, error)) return false;
    k.dome *= shape; k.wave *= wave; k.marks *= warts; k.stem *= tall; k.stemWidth *= wide; d.vary = gills; if (wax >= 0.0F) k.wax = wax; if (light >= 0.0F) k.light = light;
    for (const auto& [key, color] : {std::pair<const char*, Float3*>{"cap_color", &d.cap}, {"rim_color", &d.rim}, {"gill_color", &d.below}, {"stem_color", &d.foot}, {"mark_color", &d.extra}}) if (const auto it = settings.find(key); it != settings.end()) {
        const std::string& s = it->second; char* end = nullptr; const auto v = std::strtoul(s.c_str() + (s.starts_with("#") ? 1 : 0), &end, 16);
        if (*end != '\0' || s.size() != (s.starts_with("#") ? 7U : 6U)) { set_error(error, std::string(key) + " must look like #a04010"); return false; }
        *color = hex(static_cast<std::uint32_t>(v)); settings.erase(it);
    }
    const auto base = static_cast<std::uint32_t>(out.materials.size()), size = std::bit_floor(static_cast<std::uint32_t>(map)), salt = context.seed * 577U + 31U;
    PlantMaterial plain; plain.leaf = true; plain.ages = false; plain.roughness = 0.62F; plain.wax = k.wax;
    const bool capped = k.form == 'c' || k.form == 'n' || k.form == 'd' || k.form == 'o';
    if (capped) { out.materials.push_back(paint_cap(k, d, size, salt)); out.materials.back().wax = k.wax; out.materials.push_back(paint_under(k, d, size, salt + 100U)); out.materials.back().wax = k.under == 's' ? 0.6F * k.wax : 0.0F; }
    else { out.materials.push_back(plain); out.materials.push_back(plain); }
    if (k.stem > 0.0F && k.form != 'f') { out.materials.push_back(paint_stem(k, d, size / 2U, salt + 200U)); out.materials.back().wax = 0.4F * k.wax; } else out.materials.push_back(plain);
    if (k.form == 'd') plain.wax = 1.0F;
    out.materials.push_back(plain);

    // Where: on the host in groups, or round one spot
    auto fruits = std::make_shared<std::vector<Fruit>>(); Rolls roll{salt + 7U}; const float each = k.size * d.size;
    const auto aged = [&](float centre) { return std::clamp(d.age >= 0.0F ? d.age + roll(-0.12F, 0.12F) : 0.25F + 0.75F * std::pow(roll(), 0.7F) - 0.25F * centre, 0.0F, 1.0F); };
    const auto grown = [&](float age) { return d.size * roll(0.7F, 1.15F) * std::lerp(0.65F, 1.0F, age); };
    if (context.host == nullptr) {
        const int count = d.count > 0.0F ? static_cast<int>(d.count) : k.many; const bool shelf = k.form == 'c' && k.side >= 0.58F;
        for (int i = 0; i < count; ++i) {
            const float t = std::sqrt((static_cast<float>(i) + 0.3F) / static_cast<float>(count)), a = static_cast<float>(i) * 2.39996F + roll(-0.4F, 0.4F); const float age = aged(0.0F);
            Fruit f; f.age = age; f.size = grown(age); f.code = static_cast<std::uint32_t>(roll() * 4.0e9F); const Float3 out0{std::cos(a), 0.0F, std::sin(a)};
            if (shelf) { // a bunch of tiers round a vertical axis
                const float high = static_cast<float>(i) / static_cast<float>(count); f.seat = {Float3{0.12F * each * out0.x, each * (0.15F + 0.16F * static_cast<float>(count) * d.spacing * high), 0.12F * each * out0.z}, unit3(out0 + Float3{0, 0.25F, 0})};
            } else if (k.tight < 1.0F) { const float r = each * k.tight * d.spacing * 0.42F * std::sqrt(static_cast<float>(count)) * t; f.seat = {out0 * (r * 0.45F), {0, 1, 0}}; f.away = out0 * (0.75F * t); }
            else { const float r = count == 1 ? 0.0F : each * k.tight * d.spacing * 0.55F * std::sqrt(static_cast<float>(count)) * t; f.seat = {out0 * r, {0, 1, 0}}; }
            fruits->push_back(f);
        }
    } else {
        const int count = d.count > 0.0F ? static_cast<int>(d.count) : std::clamp(static_cast<int>(static_cast<float>(k.many) * 1.6F), 3, 300); const bool shelf = k.form == 'c' && k.side >= 0.58F, down = k.form == 'l';
        const auto fits = [&](const Seat& s) { const float y = s.normal.y; if (s.at.y < 0.25F * each) return false; return shelf || down ? y < 0.62F && y > -0.8F : k.form == 'j' ? y > -0.3F : y > 0.25F; };
        std::vector<std::uint32_t> founder; // the first fruit of the tuft that each one belongs to
        for (int tries = 0; tries < 60000 && static_cast<int>(fruits->size()) < count; ++tries) {
            Fruit f; Float3 middle{}; bool joined = false; std::uint32_t first = 0U;
            if (!fruits->empty() && roll() < d.clusters + (k.tight < 1.0F ? 0.18F : 0.0F)) { // next to one that is there
                const std::size_t pick = static_cast<std::size_t>(roll() * static_cast<float>(fruits->size()) * 0.9999F); joined = k.tight < 1.0F && !shelf;
                // A tuft grows round its first fruit, wider with every one
                first = joined ? founder[pick] : 0U; const float spread = joined ? 0.26F * std::sqrt(static_cast<float>(1 + std::count(founder.begin(), founder.end(), first))) : 1.0F;
                const Fruit& near = (*fruits)[joined ? first : pick]; const Float3 n = near.seat.normal, x = unit3(cross3(std::abs(n.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0}, n)), y = cross3(n, x); const float a = roll() * kTurn, r = each * k.tight * d.spacing * roll(0.75F, 1.25F) * spread;
                if (!context.host->meet(near.seat.at + x * (std::cos(a) * r) + y * (std::sin(a) * r) + n * (0.6F * each), n * -1.0F, 1.8F * each, f.seat)) continue;
                middle = near.seat.at;
            } else { f.seat = context.host->sample(roll); middle = f.seat.at; }
            if (!fits(f.seat)) continue;
            const float gap = each * k.tight * d.spacing * (joined ? 0.20F : 0.62F); bool apart = true; for (const Fruit& o : *fruits) apart = apart && length3(o.seat.at - f.seat.at) >= gap;
            if (!apart) continue;
            founder.push_back(joined ? first : static_cast<std::uint32_t>(fruits->size()));
            f.age = aged(0.0F); f.size = grown(f.age); f.code = static_cast<std::uint32_t>(roll() * 4.0e9F); const Float3 away = f.seat.at - middle; f.away = k.tight < 1.0F && length3(away) > 1.0e-5F ? unit3(away) * (joined ? std::min(0.9F, 1.8F * length3(away) / each) : 0.3F) : Float3{};
            fruits->push_back(f);
        }
    }
    const auto grower = std::make_shared<Grower>(k, d, base, context.film);
    level = [fruits, grower](Builder& b, int l) {
        // Many small ones need fewer points each
        const float crowd = std::clamp(std::pow(14.0F / static_cast<float>(std::max<std::size_t>(fruits->size(), 1U)), 0.35F), 0.4F, 1.0F); static constexpr std::array<float, 4> kDetail{1.0F, 0.5F, 0.27F, 0.12F};
        for (const Fruit& f : *fruits) grower->fruit(b, f, l == 0 && crowd > 0.7F ? 1.0F : kDetail[static_cast<std::size_t>(l)] * crowd);
    };
    return true;
}
} // namespace dve::vegetation
