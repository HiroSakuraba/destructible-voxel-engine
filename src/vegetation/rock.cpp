#include "rock.hpp"
#include "marble.hpp"

namespace dve::vegetation {
namespace {
struct P { std::uint32_t color; float share, rough; };
struct Kind {
    const char* name; char form; float flat;  // b block, c breaks like glass, l splits in layers, r rolled round, k pieces in a cement, a angular pieces, o bands round a middle
    P p[4]; float grain, stretch, relief;       // minerals from light to dark; metres; length along the bedding; how far grains stand out, as a share of their size
    float band, every, fold;                    // how strongly they sort into bands, metres between those, how folded
    float big, bigShare; std::uint32_t bigColor; // larger crystals or pieces in the mass
    float holes, holeShare; float swirl; std::uint32_t swirlColor;
    std::uint32_t rind; float rindShare; float wear, chips, cracks, crumble; const char* vein; float veins;
};
// What only some of them have: rings of iron round a middle, clods of dried clay or knobs, cracks like the skins of an onion
struct Extra { const char* name; float rings, ringEvery; std::uint32_t ringColor; float clods, pearls; };
constexpr Extra kExtra[] = {{"ironstone", .9F, .0042F, 0x8C6C4C, 0, 0}, {"perlite", 0, 0, 0, 0, .8F}, {"bentonite", 0, 0, 0, .9F, 0}, {"thunderegg", 0, 0, 0, .55F, 0}, {"claystone", 0, 0, 0, .12F, 0}};
constexpr Kind K[] = {
    // Melted deep down
    {"granite", 'b', .78F, {{0xCFC8BE, .38F, .55F}, {0xD3A088, .28F, .5F}, {0x9C9A98, .20F, .25F}, {0x25231F, .14F, .35F}}, .0055F, 1, .22F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0x8A7A62, .12F, .25F, .15F, .1F, .15F, "quartz", 0},
    {"white-granite", 'b', .80F, {{0xE4E2DE, .55F, .5F}, {0xBDBBB8, .20F, .25F}, {0xD8CBBB, .05F, .5F}, {0x1C1C1E, .20F, .3F}}, .0062F, 1.2F, .24F, .25F, .05F, .5F, 0, 0, 0, 0, 0, 0, 0, 0x9A8A72, .12F, .15F, .1F, .05F, .15F, "quartz", 0},
    {"red-granite", 'b', .74F, {{0xD98A6A, .20F, .45F}, {0xC4583A, .42F, .45F}, {0xD8CFC6, .12F, .25F}, {0x26201F, .26F, .3F}}, .0085F, 1, .28F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0x7A5038, .15F, .15F, .15F, .1F, .1F, "quartz", 0},
    {"amazonite-granite", 'b', .82F, {{0xE6E6DE, .40F, .5F}, {0x86C9BE, .34F, .4F}, {0x9A5A48, .08F, .5F}, {0x2A2A2A, .18F, .3F}}, .0058F, 1.3F, .24F, .2F, .05F, .5F, 0, 0, 0, 0, 0, 0, 0, 0x9A7A52, .1F, .15F, .1F, .05F, .1F, "quartz", 0},
    {"pegmatite", 'b', .70F, {{0xDCCDB8, .45F, .4F}, {0xC9A58C, .28F, .4F}, {0xB6B2AE, .15F, .15F}, {0x3A332C, .12F, .2F}}, .022F, 1, .20F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0x8A7050, .25F, .1F, .2F, .15F, .1F, "quartz", 0},
    {"diorite", 'b', .84F, {{0xDAD8D4, .38F, .5F}, {0xA8A7A5, .22F, .45F}, {0x5C5D5E, .18F, .4F}, {0x222326, .22F, .35F}}, .0030F, 1, .2F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0x7A7060, .1F, .2F, .15F, .1F, .1F, "quartz", 0},
    {"gabbro", 'b', .82F, {{0xA6ABA4, .22F, .45F}, {0x70766C, .22F, .4F}, {0x3E433E, .30F, .35F}, {0x1C1F1E, .26F, .3F}}, .0045F, 1.6F, .24F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0x6A5A42, .15F, .15F, .15F, .1F, .1F, "quartz", 0},
    {"syenite", 'b', .74F, {{0xC2ACA0, .36F, .4F}, {0xA48C86, .34F, .35F}, {0x94685A, .12F, .4F}, {0x34302F, .18F, .3F}}, .0062F, 1.8F, .15F, .2F, .06F, .8F, 0, 0, 0, 0, 0, 0, 0, 0x6A5040, .1F, .3F, .1F, .05F, .05F, "quartz", 0},
    {"anorthosite", 'b', .72F, {{0xDDD8CC, .60F, .45F}, {0xC4BCA8, .25F, .4F}, {0xA39C8A, .10F, .4F}, {0x55534B, .05F, .4F}}, .0090F, 1.4F, .2F, 0, .1F, 0, 0, 0, 0, 0, 0, .15F, 0x8A8672, 0xA08A62, .15F, .15F, .2F, .15F, .05F, "quartz", 0},
    {"peridotite", 'b', .84F, {{0xA8A46A, .28F, .3F}, {0x7E8250, .36F, .32F}, {0x4A4A34, .20F, .4F}, {0x24261F, .16F, .4F}}, .0038F, 1, .30F, 0, .1F, 0, .0060F, .10F, 0x3E7A4E, 0, 0, 0, 0, 0x9A6A34, .3F, .35F, .1F, .1F, .15F, "serpentine", 0},
    // Poured out
    {"basalt", 'b', .74F, {{0x55524F, .15F, .75F}, {0x413E3D, .45F, .75F}, {0x34302F, .30F, .7F}, {0x201E1E, .10F, .6F}}, .0009F, 1, .3F, 0, .1F, 0, 0, 0, 0, .0050F, .22F, 0, 0, 0x6E5038, .26F, .1F, .25F, .15F, .15F, "calcite", 0},
    {"scoria", 'b', .82F, {{0x7A5448, .25F, .85F}, {0x5E4038, .40F, .85F}, {0x4A322C, .25F, .85F}, {0x2E2220, .10F, .85F}}, .0012F, 1, .3F, 0, .1F, 0, 0, 0, 0, .0062F, .80F, 0, 0, 0x6E4A3C, .25F, .1F, .05F, 0, .35F, "calcite", 0},
    {"pumice", 'r', .72F, {{0xD2C8BA, .45F, .9F}, {0xBBAE9E, .35F, .9F}, {0x998C7E, .15F, .9F}, {0x6A6058, .05F, .9F}}, .0010F, 1, .3F, 0, .1F, 0, 0, 0, 0, .0085F, .85F, 0, 0, 0x8A7460, .15F, .7F, 0, 0, .25F, "calcite", 0},
    {"andesite", 'b', .74F, {{0x8A8C8C, .20F, .7F}, {0x66696A, .45F, .7F}, {0x505355, .25F, .7F}, {0x303234, .10F, .6F}}, .0009F, 1, .25F, 0, .1F, 0, .0062F, .36F, 0xCBC7BC, 0, 0, 0, 0, 0x8A6844, .3F, .1F, .15F, .15F, .15F, "quartz", 0},
    {"rhyolite", 'b', .88F, {{0xDCCEC2, .30F, .7F}, {0xC0A69A, .34F, .7F}, {0x96786E, .24F, .7F}, {0x62504C, .12F, .6F}}, .0009F, 2.5F, .25F, 3.4F, .0085F, 1.3F, .0045F, .16F, 0xE8E2D8, 0, 0, 0, 0, 0x9A7A64, .10F, .15F, .15F, .15F, .15F, "quartz", 0},
    {"porphyry", 'b', .72F, {{0x9A564C, .25F, .65F}, {0x7E4038, .45F, .65F}, {0x60302C, .22F, .65F}, {0x2A1C1B, .08F, .5F}}, .0010F, 1, .25F, 0, .1F, 0, .0085F, .46F, 0xDCBCAC, 0, 0, 0, 0, 0x6A3A2A, .1F, .2F, .15F, .1F, .1F, "quartz", 0},
    {"blue-tuff", 'a', .74F, {{0x6E9AA0, .30F, .7F}, {0x4A7480, .35F, .7F}, {0x3A5668, .25F, .65F}, {0x26323E, .10F, .6F}}, .0012F, 1, .25F, 0, .1F, 0, .0130F, .50F, 0x5C9C98, 0, 0, 0, 0, 0xA08A5A, .2F, .15F, .15F, .1F, .2F, "calcite", .15F},
    {"obsidian", 'c', .84F, {{0x16161A, .50F, .05F}, {0x101014, .30F, .04F}, {0x1C1A1C, .15F, .06F}, {0x0B0B0D, .05F, .04F}}, .0040F, 3, 0, .4F, .020F, .7F, 0, 0, 0, 0, 0, 0, 0, 0x6A6258, .05F, 0, .8F, .05F, 0, "quartz", 0},
    {"snowflake-obsidian", 'c', .74F, {{0x18181B, .50F, .06F}, {0x101013, .30F, .05F}, {0x1E1C1E, .15F, .06F}, {0x0C0C0E, .05F, .05F}}, .0040F, 1, 0, 0, .1F, 0, .0130F, .32F, 0x9A9A9C, 0, 0, 0, 0, 0x5A544C, 0, .45F, .35F, 0, 0, "quartz", 0},
    // Laid down
    {"sandstone", 'l', .58F, {{0xDDC79A, .35F, .9F}, {0xCDAE7C, .35F, .9F}, {0xB58E60, .22F, .9F}, {0x8A6442, .08F, .9F}}, .0009F, 1, .50F, 1.15F, .013F, .30F, 0, 0, 0, 0, 0, 0, 0, 0xA0683A, .25F, .35F, .05F, .15F, .60F, "iron", .15F},
    {"red-sandstone", 'l', .60F, {{0xD89A70, .25F, .9F}, {0xBE7048, .40F, .9F}, {0xA4543A, .27F, .9F}, {0x7C3A2A, .08F, .9F}}, .0011F, 1, .55F, .75F, .026F, .35F, 0, 0, 0, 0, 0, 0, 0, 0x7A4030, .15F, .4F, .05F, .15F, .55F, "calcite", 0},
    {"limestone", 'b', .74F, {{0xD6CDB8, .35F, .8F}, {0xBFB49C, .38F, .8F}, {0xA1957C, .20F, .8F}, {0x766A54, .07F, .8F}}, .0018F, 1, .35F, .25F, .05F, .3F, .0075F, .20F, 0xE0D8C6, .0040F, .10F, 0, 0, 0xA07840, .35F, .3F, .1F, .2F, .35F, "calcite", .2F},
    {"shale", 'l', .56F, {{0x6A6866, .20F, .8F}, {0x4E4D4D, .40F, .8F}, {0x3C3B3D, .30F, .75F}, {0x28282B, .10F, .7F}}, .0009F, 5, .25F, .65F, .009F, .12F, 0, 0, 0, 0, 0, 0, 0, 0x8A7458, .28F, .1F, .1F, .65F, .30F, "calcite", 0},
    {"chert", 'c', .80F, {{0xA6ACB4, .30F, .25F}, {0x7C848E, .35F, .22F}, {0x545C66, .25F, .20F}, {0x343A42, .10F, .2F}}, .0060F, 2, 0, .6F, .030F, 1, 0, 0, 0, 0, 0, .2F, 0xC6CCD0, 0xB8B0A0, .18F, .05F, .65F, .05F, 0, "quartz", 0},
    {"flint", 'c', .70F, {{0x5A727C, .30F, .20F}, {0x46606A, .35F, .18F}, {0x344A54, .25F, .18F}, {0x24343C, .10F, .18F}}, .0080F, 1.5F, 0, .4F, .04F, 1, 0, 0, 0, 0, 0, 0, 0, 0xD0CABC, .22F, .05F, .55F, .02F, 0, "quartz", 0},
    {"jasper", 'c', .80F, {{0xB8694C, .25F, .35F}, {0x9A4430, .42F, .33F}, {0x7C3024, .25F, .33F}, {0xB09070, .08F, .35F}}, .0070F, 1.5F, 0, .5F, .022F, 1.1F, 0, 0, 0, 0, 0, 0, 0, 0xB08A64, .15F, .15F, .5F, .12F, .05F, "quartz", .2F},
    {"conglomerate", 'k', .72F, {{0xC4AC84, .30F, .85F}, {0x9C8460, .28F, .8F}, {0x6E6A62, .24F, .6F}, {0x5A4636, .18F, .65F}}, .0014F, 1, .5F, 0, .1F, 0, .0240F, .72F, 0, 0, 0, 0, 0, 0x9A7E5A, .07F, .25F, .05F, .05F, .45F, "calcite", 0},
    {"breccia", 'a', .74F, {{0xD2BE96, .30F, .85F}, {0xAE9468, .28F, .8F}, {0x7A6A56, .26F, .75F}, {0x504A46, .16F, .7F}}, .0014F, 1, .5F, 0, .1F, 0, .0230F, .74F, 0, 0, 0, 0, 0, 0x9A7E5A, .08F, .15F, .1F, .1F, .40F, "calcite", .1F},
    {"dolomite", 'b', .74F, {{0xD8D0C6, .40F, .35F}, {0xBDB3A8, .35F, .35F}, {0x9A9086, .18F, .4F}, {0x6C645C, .07F, .5F}}, .0068F, 1, .5F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0x8A7050, .2F, .1F, .1F, .1F, .35F, "calcite", 0},
    {"gypsum", 'b', .72F, {{0xECEAE6, .55F, .55F}, {0xDCD8D2, .28F, .5F}, {0xC4C0BA, .13F, .5F}, {0x9C968E, .04F, .6F}}, .0040F, 3, .25F, .2F, .03F, .6F, 0, 0, 0, 0, 0, 0, 0, 0xA89878, .15F, .25F, .1F, .2F, .3F, "selenite", .15F},
    // Changed by heat and pressure
    {"gneiss", 'b', .80F, {{0xDAD4CC, .36F, .5F}, {0xB6ACA4, .22F, .45F}, {0x6A6560, .16F, .45F}, {0x24231F, .26F, .4F}}, .0016F, 4.0F, .22F, 5.0F, .024F, 1.9F, 0, 0, 0, 0, 0, 0, 0, 0x8A6E50, .12F, .3F, .1F, .1F, .1F, "quartz", 0},
    {"pink-gneiss", 'b', .84F, {{0xE2D0C2, .30F, .5F}, {0xD49A84, .28F, .5F}, {0x9A7468, .20F, .5F}, {0x3A302D, .22F, .4F}}, .0016F, 4.0F, .22F, 4.2F, .030F, 1.0F, 0, 0, 0, 0, 0, 0, 0, 0x9A7450, .15F, .2F, .1F, .1F, .15F, "quartz", 0},
    {"schist", 'l', .72F, {{0xAAB09C, .16F, .16F}, {0x6E735F, .30F, .3F}, {0x4A4D40, .34F, .35F}, {0x282A24, .20F, .35F}}, .0034F, 3.4F, .55F, .5F, .016F, 1.1F, .0075F, .05F, 0x6A2430, 0, 0, 0, 0, 0x7A6440, .2F, .15F, .1F, .2F, .3F, "quartz", .25F},
    {"slate", 'l', .34F, {{0x7C828A, .20F, .55F}, {0x656B74, .42F, .55F}, {0x545A63, .30F, .5F}, {0x40454D, .08F, .5F}}, .0008F, 6, .15F, .30F, .05F, .2F, 0, 0, 0, 0, 0, 0, 0, 0x8A7050, .18F, .05F, .15F, .35F, .05F, "quartz", .1F},
    {"marble", 'b', .84F, {{0xF0EEEA, .55F, .35F}, {0xE2DFDA, .27F, .35F}, {0xCFCBC6, .14F, .35F}, {0xA8A5A2, .04F, .4F}}, .0030F, 1, .25F, .2F, .06F, 1.5F, 0, 0, 0, 0, 0, .75F, 0x7A7E84, 0xB89A6C, .07F, .15F, .15F, .1F, .1F, "iron", 0},
    {"quartzite", 'c', .76F, {{0xD8CCC6, .40F, .35F}, {0xBEAEAA, .35F, .33F}, {0xA3928F, .20F, .33F}, {0x8A6A5E, .05F, .4F}}, .0022F, 1.4F, .15F, .35F, .05F, .7F, 0, 0, 0, 0, 0, .15F, 0xEDE6E0, 0x9A6A54, .09F, .1F, .45F, .25F, .05F, "quartz", .25F},
    {"serpentinite", 'b', .74F, {{0x6E8E72, .20F, .3F}, {0x3E6450, .35F, .26F}, {0x28463A, .30F, .25F}, {0x162620, .15F, .25F}}, .0050F, 2.6F, .15F, .5F, .02F, 1.8F, 0, 0, 0, 0, 0, .55F, 0xA4BE8E, 0x6A6A48, .1F, .2F, .3F, .25F, .05F, "serpentine", .35F},
    {"soapstone", 'b', .80F, {{0xA4AAA2, .35F, .5F}, {0x868E86, .40F, .5F}, {0x6A736C, .20F, .5F}, {0x4E5650, .05F, .5F}}, .0024F, 2, .15F, .3F, .03F, 1.2F, 0, 0, 0, 0, 0, .35F, 0xC8CCC2, 0x8A7450, .1F, .4F, .1F, .1F, .1F, "calcite", .15F},
    // Ores and stones that are cut and polished
    {"hematite", 'b', .74F, {{0xB8604C, .30F, .75F}, {0x9C4636, .40F, .7F}, {0x7C3228, .24F, .65F}, {0x3E2A2A, .06F, .3F}}, .0018F, 1.5F, .4F, .35F, .025F, .7F, 0, 0, 0, 0, 0, 0, 0, 0x5A241C, .2F, .1F, .2F, .2F, .3F, "iron", .1F},
    {"limonite", 'b', .76F, {{0xE6B23A, .30F, .9F}, {0xCE9028, .34F, .9F}, {0x9A6420, .22F, .85F}, {0x4A3420, .14F, .6F}}, .0024F, 1, .5F, .8F, .03F, 1.6F, 0, 0, 0, .0090F, .30F, 0, 0, 0x5A3A20, .3F, .1F, .1F, .15F, .55F, "iron", .2F},
    {"bauxite", 'k', .74F, {{0xD6A67C, .22F, .85F}, {0xBE7444, .36F, .85F}, {0x964E2E, .28F, .8F}, {0xD8C0A0, .14F, .85F}}, .0016F, 1, .4F, 0, .1F, 0, .0150F, .60F, 0x5A2E22, 0, 0, .25F, 0xE2D2BC, 0x8A4A34, .2F, .25F, .1F, .1F, .35F, "iron", 0},
    {"agate", 'o', .70F, {{0xEEE6DA, .22F, .10F}, {0xCDB4A0, .30F, .10F}, {0xA8705A, .26F, .10F}, {0x584848, .22F, .10F}}, .0004F, 1, 0, 3.0F, .0090F, .8F, 0, 0, 0, 0, 0, 0, 0, 0x8A6A4A, .1F, .85F, .05F, .03F, 0, "quartz", .15F},
    {"rhodochrosite", 'o', .74F, {{0xF4D6DC, .28F, .22F}, {0xE8A2B4, .34F, .2F}, {0xD06E8A, .28F, .2F}, {0x5A2A34, .10F, .3F}}, .0004F, 1, 0, 2.2F, .0140F, 1.2F, 0, 0, 0, 0, 0, .45F, 0x231C20, 0x3A2A2C, .1F, .6F, .1F, .08F, .05F, "quartz", 0},
    {"malachite", 'o', .72F, {{0x7ED0A0, .25F, .18F}, {0x3E9E6E, .30F, .16F}, {0x1E7048, .28F, .15F}, {0x0C3A26, .17F, .15F}}, .0004F, 1, 0, 3.0F, .0085F, .9F, 0, 0, 0, 0, 0, 0, 0, 0x3A5A44, .05F, .65F, .1F, .05F, .05F, "copper", 0},
    {"azurite", 'b', .84F, {{0x4C7EDC, .20F, .3F}, {0x1E4CC0, .38F, .28F}, {0x12308E, .28F, .28F}, {0x0A1A50, .14F, .3F}}, .0040F, 1.5F, .35F, .3F, .03F, 1, 0, 0, 0, 0, 0, 0, 0, 0x3E8A6A, .22F, .15F, .3F, .1F, .15F, "malachite", .25F},
    {"jade", 'r', .68F, {{0x9CC29A, .25F, .16F}, {0x6E9E78, .38F, .15F}, {0x47785A, .27F, .15F}, {0x2A503E, .10F, .15F}}, .0060F, 2, 0, .5F, .03F, 1.7F, 0, 0, 0, 0, 0, .4F, 0xC6D8BC, 0x8A6A3C, .12F, .95F, 0, .04F, 0, "quartz", 0},
    {"rose-quartz", 'c', .84F, {{0xF2D6D4, .35F, .20F}, {0xEAC2C2, .35F, .18F}, {0xDFAEB0, .22F, .18F}, {0xD29C9E, .08F, .2F}}, .0140F, 1, .05F, .3F, .05F, 1, 0, 0, 0, 0, 0, .35F, 0xF8E4E4, 0xC8A088, .06F, .05F, .55F, .3F, 0, "quartz", .2F},
    {"bornite", 'b', .84F, {{0x8A7ACC, .25F, .2F}, {0x3E70B8, .28F, .2F}, {0xA84E8A, .25F, .2F}, {0xC08A3A, .22F, .22F}}, .0050F, 1, .45F, 1.1F, .02F, 2, 0, 0, 0, 0, 0, 0, 0, 0x3A3440, .15F, .1F, .15F, .1F, .2F, "gold", .1F},
    {"tuff", 'a', .84F, {{0xD6C6A6, .34F, .9F}, {0xBDA67F, .38F, .9F}, {0x947E60, .20F, .9F}, {0x5E5248, .08F, .85F}}, .0013F, 1.5F, .45F, .3F, .03F, .5F, .0150F, .34F, 0xE4DCCB, .0032F, .14F, 0, 0, 0xA0805A, .2F, .35F, .1F, .1F, .30F, "calcite", 0},
    {"dacite", 'b', .76F, {{0xD2D0CB, .17F, .55F}, {0x949494, .36F, .75F}, {0x6E7072, .32F, .75F}, {0x222326, .15F, .4F}}, .0017F, 1.3F, .40F, .10F, .03F, .5F, .0052F, .26F, 0xEDEAE2, 0, 0, 0, 0, 0x8E7A5C, .12F, .12F, .2F, .1F, .15F, "quartz", 0},
    {"perlite", 'b', .74F, {{0xC9C5C0, .30F, .45F}, {0xA9A39D, .36F, .45F}, {0x877E79, .24F, .5F}, {0x5E4E49, .10F, .5F}}, .0014F, 4, .30F, 1.9F, .0065F, .35F, 0, 0, 0, .0030F, .05F, 0, 0, 0x8E7566, .18F, .15F, .2F, .25F, .35F, "quartz", 0},
    {"thunderegg", 'r', .94F, {{0xB49C84, .26F, .8F}, {0x957A64, .40F, .8F}, {0x755C4C, .26F, .8F}, {0x4A3A32, .08F, .75F}}, .0016F, 1, .35F, .2F, .02F, .8F, .0050F, .14F, 0xD6C8B4, .0030F, .06F, 0, 0, 0x8A6A4C, .25F, .12F, .05F, .25F, .25F, "quartz", 0},
    // Mud, clay and what iron and silica make of them
    {"mudstone", 'b', .66F, {{0x9A9184, .22F, .8F}, {0x7E766C, .44F, .8F}, {0x6A635B, .28F, .8F}, {0x4C4742, .06F, .75F}}, .0006F, 3, .15F, .45F, .016F, .25F, 0, 0, 0, 0, 0, 0, 0, 0x94744E, .25F, .30F, .45F, .30F, .10F, "calcite", 0},
    {"red-mudstone", 'l', .54F, {{0x9C5A52, .24F, .7F}, {0x80423E, .44F, .65F}, {0x693430, .26F, .65F}, {0x43211F, .06F, .6F}}, .0006F, 4, .15F, .45F, .014F, .45F, 0, 0, 0, 0, 0, .35F, 0xA9B296, 0x8A5A40, .15F, .30F, .25F, .25F, .08F, "calcite", .12F},
    {"claystone", 'b', .74F, {{0xE2DDD2, .32F, .92F}, {0xCFC8BB, .40F, .92F}, {0xB7AE9F, .23F, .92F}, {0x8F8474, .05F, .9F}}, .0006F, 2, .12F, .25F, .020F, .3F, 0, 0, 0, 0, 0, 0, 0, 0xB08A54, .28F, .35F, .45F, .35F, .16F, "calcite", 0},
    {"ironstone", 'b', .62F, {{0x5E4230, .16F, .75F}, {0x452F23, .40F, .65F}, {0x33231B, .34F, .6F}, {0x211813, .10F, .5F}}, .0009F, 1.5F, .18F, .35F, .010F, .8F, 0, 0, 0, 0, 0, 0, 0, 0x7E6244, .26F, .30F, .35F, .15F, .12F, "iron", 0},
    {"bentonite", 'b', .70F, {{0xD8D6C4, .32F, .95F}, {0xC2C1AC, .40F, .95F}, {0xA6A792, .22F, .95F}, {0x868670, .06F, .95F}}, .0006F, 1, .15F, .20F, .025F, .4F, 0, 0, 0, 0, 0, 0, 0, 0xB49C72, .22F, .45F, .05F, .30F, .25F, "selenite", 0},
    {"silcrete", 'b', .72F, {{0xCBBFA8, .26F, .26F}, {0xAA9A80, .42F, .32F}, {0x877660, .24F, .32F}, {0x5A4A3B, .08F, .35F}}, .0011F, 1, .20F, .25F, .03F, .9F, .0030F, .20F, 0xDAD8D2, .0025F, .05F, 0, 0, 0x7C4E26, .40F, .25F, .75F, .15F, .04F, "quartz", 0},
    {"opalized-wood", 'b', .62F, {{0xC79A62, .26F, .5F}, {0x8E5F38, .36F, .5F}, {0x573822, .28F, .5F}, {0x2A1B13, .10F, .45F}}, .0008F, 1, .20F, 0, .01F, 0, 0, 0, 0, 0, 0, 0, 0xA8391C, 0x6A4A30, .16F, .20F, .20F, .40F, .10F, "opal", 0},
    {"chalk", 'b', .78F, {{0xF2EFE6, .45F, .92F}, {0xE6E1D4, .35F, .92F}, {0xD6CFBE, .17F, .92F}, {0xB0A890, .03F, .92F}}, .0010F, 1, .2F, 0, .1F, 0, 0, 0, 0, 0, 0, 0, 0, 0xB8A47E, .2F, .3F, .3F, .2F, .30F, "calcite", 0},
    {"coal", 'c', .72F, {{0x1C1C1F, .40F, .20F}, {0x141416, .35F, .16F}, {0x26262A, .20F, .25F}, {0x0C0C0E, .05F, .3F}}, .0060F, 4, .25F, .8F, .010F, .4F, 0, 0, 0, 0, 0, 0, 0, 0x5A4A3A, .08F, .05F, .6F, .5F, .10F, "pyrite", 0},
    {"hornfels", 'b', .72F, {{0x8E867C, .10F, .5F}, {0x5E5753, .30F, .5F}, {0x46403E, .38F, .45F}, {0x2A2727, .22F, .4F}}, .0009F, 2, .20F, 1.1F, .030F, .5F, 0, 0, 0, 0, 0, 0, 0, 0x9A7A4A, .15F, .15F, .2F, .15F, .05F, "quartz", 0},
    {"amphibolite", 'b', .80F, {{0xA4A69C, .11F, .45F}, {0x565B55, .19F, .4F}, {0x343A36, .38F, .33F}, {0x1B1F1D, .32F, .28F}}, .0024F, 4, .28F, .9F, .012F, .9F, 0, 0, 0, 0, 0, 0, 0, 0x7A6A4A, .15F, .15F, .15F, .1F, .15F, "quartz", .15F},
    {"epidote", 'b', .86F, {{0xB6B472, .30F, .4F}, {0x929248, .38F, .35F}, {0x686A34, .24F, .35F}, {0xBCB49C, .08F, .5F}}, .0024F, 1.5F, .35F, .2F, .04F, .6F, 0, 0, 0, 0, 0, 0, 0, 0x8A7A54, .15F, .1F, .15F, .1F, .15F, "quartz", .15F},
    {"sulphur", 'c', .90F, {{0xF0EC72, .35F, .35F}, {0xE4DE4E, .38F, .3F}, {0xCFC63C, .22F, .3F}, {0xF6F2B0, .05F, .45F}}, .0070F, 1, .15F, .2F, .04F, .8F, 0, 0, 0, 0, 0, 0, 0, 0xB8A050, .08F, .15F, .4F, .15F, .15F, "calcite", 0},
    {"onyx", 'c', .78F, {{0xF0E8DA, .35F, .16F}, {0xE2D2B8, .33F, .15F}, {0xC8AE88, .22F, .15F}, {0x9A7448, .10F, .16F}}, .0012F, 2, 0, 2.4F, .016F, 1.3F, 0, 0, 0, 0, 0, 0, 0, 0xB89A6C, .1F, .3F, .3F, .1F, 0, "calcite", 0},
    {"sunstone", 'r', .78F, {{0xE8A27A, .35F, .2F}, {0xD8845C, .35F, .18F}, {0xC46A44, .22F, .18F}, {0xF4DCC8, .08F, .2F}}, .0050F, 1, 0, .3F, .04F, 1, .0050F, .10F, 0xF0D0A0, 0, 0, .3F, 0xF6E4D4, 0xA87A5A, .05F, .92F, 0, .03F, 0, "quartz", 0},
    {"copper-ore", 'b', .74F, {{0x4EB0A0, .25F, .45F}, {0x2E8A94, .28F, .4F}, {0x285E9A, .22F, .35F}, {0x6A4628, .25F, .75F}}, .0036F, 1.4F, .45F, 2.0F, .030F, 1.8F, 0, 0, 0, 0, 0, 0, 0, 0x6A4A30, .3F, .2F, .15F, .15F, .35F, "malachite", .2F},
    {"meteorite", 'r', .74F, {{0x5A5654, .25F, .4F}, {0x44403E, .40F, .38F}, {0x322F2E, .28F, .38F}, {0x8A8480, .07F, .2F}}, .0018F, 1, .1F, 0, .1F, 0, 0, 0, 0, .0140F, .55F, 0, 0, 0x6A4430, .3F, .5F, 0, .03F, .05F, "iron", 0},
    {"river", 'r', .58F, {{0x9A958C, .30F, .55F}, {0x7E7B75, .38F, .55F}, {0x66645F, .24F, .55F}, {0x45443F, .08F, .5F}}, .0012F, 1.5F, .15F, .5F, .03F, .5F, 0, 0, 0, 0, 0, 0, 0, 0x8A7A60, .08F, .9F, 0, .02F, 0, "quartz", .22F}};

struct Vein { const char* name; std::uint32_t color, side; float rough; };
constexpr Vein kVeins[] = {{"quartz", 0xE9E5DE, 0xB8AEA2, .2F}, {"calcite", 0xF2EBDC, 0xC8B898, .4F}, {"iron", 0x9A5428, 0x6E3A20, .8F}, {"gold", 0xF2C24A, 0xEDE6DA, .12F}, {"copper", 0xD0784A, 0x4E9A7C, .2F}, {"malachite", 0x2E9A66, 0x1C6A48, .25F}, {"serpentine", 0xA8C08A, 0x6E9068, .25F}, {"selenite", 0xF6F2EC, 0xDDD6CC, .15F}, {"amethyst", 0x8A5AC0, 0xD8CCE4, .15F}, {"opal", 0xBFE4E0, 0x8AA6C8, .1F}, {"pyrite", 0xC8B060, 0x6A6048, .15F}};

struct Solid { float first{9.0F}, second{9.0F}, code{}, other{}; Float3 off{}; };
Solid cells3(Float3 p, std::uint32_t salt, float loose = 0.95F) noexcept {
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); Solid s; float a = 81.0F, b = 81.0F; std::uint32_t code = 0U;
    for (int k = cz - 1; k <= cz + 1; ++k) for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        std::uint32_t h = static_cast<std::uint32_t>(i) * 73856093U ^ static_cast<std::uint32_t>(j) * 19349663U ^ static_cast<std::uint32_t>(k) * 83492791U ^ salt * 2654435761U; h ^= h >> 15U; h *= 0x2C1B3C6DU; h ^= h >> 12U; h *= 0x297A2D39U; h ^= h >> 15U;
        const auto part = [&](std::uint32_t shift) { return (static_cast<float>(h >> shift & 1023U) / 1023.0F - 0.5F) * loose + 0.5F; };
        const Float3 off{p.x - static_cast<float>(i) - part(0U), p.y - static_cast<float>(j) - part(10U), p.z - static_cast<float>(k) - part(20U)}; const float d = dot3(off, off);
        if (d < a) { b = a; a = d; code = h; s.off = off; } else b = std::min(b, d);
    }
    s.first = std::sqrt(a); s.second = std::sqrt(b); s.code = chance(code * 7U + 1U); s.other = chance(code * 13U + 5U); return s;
}
// How far off a wandering sheet through space is, in the units of p
float sheet_distance(Float3 p, std::uint32_t salt) noexcept {
    const auto f = [&](Float3 q) { return noise3(q, salt) + 0.32F * noise3(q * 2.3F, salt + 1U) + 0.10F * noise3(q * 6.1F, salt + 2U) - 0.71F; }; const float e = 0.04F, v = f(p);
    const Float3 g{(f({p.x + e, p.y, p.z}) - v) / e, (f({p.x, p.y + e, p.z}) - v) / e, (f({p.x, p.y, p.z + e}) - v) / e}; return std::abs(v) / (length3(g) + 0.10F);
}
Float3 way(int side, float u, float v) noexcept { const float a = std::tan((u - 0.5F) * 1.5707963F), c = std::tan((v - 0.5F) * 1.5707963F); switch (side) { case 0: return unit3({1, c, -a}); case 1: return unit3({-1, c, a}); case 2: return unit3({a, 1, -c}); case 3: return unit3({a, -1, c}); case 4: return unit3({a, c, 1}); default: return unit3({-a, c, -1}); } }
constexpr float kInset = 0.012F; // of a face of the map, so that neighbours do not run into each other
} // namespace

std::vector<std::string> rock_names() { std::vector<std::string> n; for (const Kind& k : K) n.emplace_back(k.name); for (const auto& g : granite_names()) if (std::find(n.begin(), n.end(), g) == n.end()) n.push_back(g); return n; }

bool Rock::grow(const std::string& name, std::map<std::string, std::string>& settings, float radius, float length, float lumps, float sunk, bool film, std::uint32_t seed, std::string* error) {
    const auto known_ = granite_names(); const bool grown = std::find(known_.begin(), known_.end(), name) != known_.end(); // crystals, bands and veins from the granite maker
    auto it = std::find_if(std::begin(K), std::end(K), [&](const Kind& k) { return name == k.name; }); if (it == std::end(K) && grown) it = std::find_if(std::begin(K), std::end(K), [&](const Kind& k) { return std::string(name.ends_with("quartz") ? "rose-quartz" : Marble::base(name) != nullptr ? "marble" : "granite") == k.name; });
    if (it == std::end(K)) { std::string known; for (const auto& k : rock_names()) known += std::string(known.empty() ? "" : ", ") + k; set_error(error, "no stone is called '" + name + "'; there are " + known); return false; }
    Kind k = *it; form_ = k.form; salt_ = seed * 601U + 11U; for (const char c : name) salt_ = salt_ * 31U + static_cast<std::uint32_t>(c); salt_ &= 0xFFFFFU; Rolls roll{salt_}; R_ = radius; lumps_ = lumps;
    float ringEvery = 0.006F; for (const Extra& e : kExtra) if (name == e.name) { rings_ = e.rings; if (e.rings > 0.0F) { ringEvery = e.ringEvery; ringColor_ = hex(e.ringColor); } clods_ = e.clods; pearls_ = e.pearls; }
    if (name == "opalized-wood") { wooden_ = true; wood_.turn = roll(-0.8F, 0.8F); wood_.salt = salt_ + 301U; int from = 0; float seed_ = -1.0F, across = 0.0F; if (!take_number(settings, "heart", wood_.heart, 0, 4, error) || !take_number(settings, "heart_turn", wood_.turn, -7, 7, error) || !take_number(settings, "wood_ring", wood_.ring, 0.02F, 1, error) || !take_number(settings, "wood_wave", wood_.wave, 0, 4, error) || !take_number(settings, "wood_lift", wood_.lift, -3, 3, error) || !take_number(settings, "wood_seed", seed_, 0, 1.0e6F, error) || !take_number(settings, "streaks", streaks_, 0, 1, error) || !take_number(settings, "across", across, 0, 1, error)) return false; wood_.across = across > 0.5F; from = static_cast<int>(seed_); if (from >= 0) wood_.salt = static_cast<std::uint32_t>(from); }
    float chips = k.chips, minerals = 1, bands = 1, stain = 1, crumbs = -1, grainRelief = 1, veinWide = 1;
    for (const auto& [stone, s] : {std::pair{"marble", .35F}, {"onyx", .8F}, {"sulphur", .4F}, {"sunstone", .6F}, {"chalk", .12F}, {"perlite", .2F}, {"silcrete", .15F}, {"opalized-wood", .3F}, {"jade", .7F}, {"rose-quartz", .9F}, {"gypsum", .5F}, {"agate", .55F}, {"rhodochrosite", .4F}, {"quartzite", .25F}, {"chert", .15F}, {"flint", .1F}, {"white-granite", .12F}, {"dolomite", .2F}, {"serpentinite", .15F}}) if (name == stone) soak_ = s;
    for (const char* mass : {"obsidian", "snowflake-obsidian", "chert", "flint", "jasper", "quartzite", "sulphur", "onyx", "rose-quartz", "jade", "sunstone"}) smooth_ = smooth_ || name == mass; // no grains to be seen
    // One word for how it has fared; the numbers below still change it
    if (const auto w = settings.find("finish"); w != settings.end()) {
        const std::string f = w->second; settings.erase(w);
        if (f == "river") { k.wear = 0.95F; chips = 0.0F; k.cracks *= 0.3F; k.crumble = 0.0F; if (k.form != 'k' && k.form != 'a' && k.form != 'o') form_ = 'r'; }
        else if (f == "chipped") { k.wear = 0.0F; chips = std::max(chips, 0.8F); }
        else if (f == "cracked") { k.cracks = 0.95F; k.wear *= 0.6F; }
        else if (f == "crumbly") { k.crumble = 0.95F; k.wear = std::max(k.wear, 0.3F); chips *= 0.4F; }
        else if (f == "fresh") { k.wear = 0.0F; k.rindShare = 0.0F; k.crumble *= 0.3F; }
        else if (f == "polished") { k.wear = 0.8F; polish_ = 1.0F; k.crumble = 0.0F; chips = 0.0F; }
        else { set_error(error, "finish must be river, chipped, cracked, crumbly, fresh or polished, not '" + f + "'"); return false; }
    }
    std::string vein = k.vein; if (const auto v = settings.find("vein"); v != settings.end()) { vein = v->second; settings.erase(v); if (vein != "none" && k.veins < 0.35F) k.veins = 0.45F; if (vein == "none") { k.veins = 0.0F; vein = "quartz"; } }
    const auto found = std::find_if(std::begin(kVeins), std::end(kVeins), [&](const Vein& v) { return vein == v.name; });
    if (found == std::end(kVeins)) { std::string known; for (const Vein& v : kVeins) known += std::string(known.empty() ? "" : ", ") + v.name; set_error(error, "no vein is called '" + vein + "'; there are " + known); return false; }
    veinColor_ = hex(found->color); veinSide_ = hex(found->side); veinRough_ = found->rough; rind_ = hex(k.rind); { const float grey = 0.3F * rind_.x + 0.6F * rind_.y + 0.1F * rind_.z; rind_ = mix(rind_, {grey, grey, grey}, 0.35F); } big_ = hex(k.bigColor); swirlColor_ = hex(k.swirlColor); for (std::size_t i = 0; i < 4U; ++i) { const Float3 c = hex(k.p[i].color); const float grey = 0.3F * c.x + 0.6F * c.y + 0.1F * c.z; const bool gem = k.form == 'c' || k.form == 'o' || k.form == 'r' || name == "azurite" || name == "bornite" || name == "limonite"; phases_[i] = {mix(c, {grey, grey, grey}, gem ? 0.05F : 0.24F), k.p[i].share, k.p[i].rough}; }
    const bool light = settings.contains("rock_light"), middling = settings.contains("rock_color"), dark = settings.contains("rock_dark");
    if (!take_number(settings, "wear", k.wear, 0, 1, error) || !take_number(settings, "chips", chips, 0, 1, error) || !take_number(settings, "cracks", k.cracks, 0, 1, error) || !take_number(settings, "crumble", k.crumble, 0, 1, error) || !take_number(settings, "crumbs", crumbs, 0, 400, error) || !take_number(settings, "polish", polish_, 0, 1, error) ||
        !take_number(settings, "veins", k.veins, 0, 1, error) || !take_number(settings, "vein_width", veinWide, 0.1F, 8, error) || !take_number(settings, "mineral_size", minerals, 0.1F, 10, error) || !take_number(settings, "mineral_relief", grainRelief, 0, 5, error) || !take_number(settings, "band_strength", bands, 0, 4, error) || !take_number(settings, "band_spacing", k.every, 0.001F, 5, error) || !take_number(settings, "band_fold", k.fold, 0, 5, error) || !take_number(settings, "flat", k.flat, 0.1F, 2, error) || !take_number(settings, "stain", stain, 0, 4, error) || !take_number(settings, "holes", k.holeShare, 0, 1, error) || !take_number(settings, "soak", soak_, 0, 2, error) ||
        (wooden_ && !take_color(settings, "streak_color", swirlColor_, error)) || !take_number(settings, "rings", rings_, 0, 1, error) || !take_number(settings, "ring_spacing", ringEvery, 0.0005F, 1, error) || !take_color(settings, "ring_color", ringColor_, error) || !take_number(settings, "clods", clods_, 0, 1, error) || !take_number(settings, "pearls", pearls_, 0, 1, error) ||
        !take_color(settings, "vein_color", veinColor_, error) || !take_color(settings, "stain_color", rind_, error) || !take_color(settings, "rock_light", phases_[0].color, error) || !take_color(settings, "rock_color", phases_[1].color, error) || !take_color(settings, "rock_dark", phases_[3].color, error)) return false;
    if (grown) { // the dials that every stone has, under the names that the granite maker knows
        const auto hand = [&](const char* theirs, const std::string& value) { settings.emplace(theirs, value); }; const auto color = [](Float3 c) { char text[16]; std::snprintf(text, sizeof text, "#%02x%02x%02x", static_cast<unsigned>(byte_of(linear_to_srgb(c.x))), static_cast<unsigned>(byte_of(linear_to_srgb(c.y))), static_cast<unsigned>(byte_of(linear_to_srgb(c.z)))); return std::string(text); };
        if (minerals != 1.0F) hand("grain", std::to_string(std::clamp(minerals, 0.2F, 12.0F))); if (bands != 1.0F) hand("band_lines", std::to_string(bands)); if (k.fold != it->fold) hand("fold", std::to_string(std::min(k.fold, 3.0F))); if (k.every != it->every) hand("pattern_size", std::to_string(std::clamp(k.every / 0.03F, 0.05F, 20.0F))); if (light) hand("light_color", color(phases_[0].color)); if (middling) hand("second_color", color(phases_[1].color)); if (dark) hand("dark_color", color(phases_[3].color));
        auto made = std::make_shared<Granite>(); if (!made->grow(name, settings, 2.0F * R_, 1.5708F * R_ * 0.9F * 3.0F / (film ? 2048.0F : 1024.0F), seed, error)) return false; if (made->soak() > 0.0F) soak_ = std::max(soak_, made->soak()); granite_ = std::move(made); smooth_ = false;
    }
    // A boulder shows the same minerals as a pebble, only smaller against it; bands and cracks grow with it
    const float widen = std::sqrt(std::max(R_ / 0.07F, 0.3F)); grain_ = k.grain * minerals * std::clamp(std::pow(R_ / 0.07F, 0.35F), 0.6F, 2.2F); stretch_ = k.stretch; relief_ = k.relief * grainRelief; band_ = k.band * bands; every_ = k.every * widen; fold_ = k.fold; bigSize_ = k.big * minerals * std::pow(widen, 1.1F); bigShare_ = k.bigShare; holes_ = (k.holes > 0.0F ? k.holes : 0.005F) * widen; holeShare_ = k.holeShare; swirl_ = k.swirl; rindShare_ = std::min(1.0F, k.rindShare * stain); wear_ = k.wear; ringEvery_ = ringEvery * widen; cracks_ = k.cracks; crumble_ = k.crumble; veins_ = k.veins; veinWide_ = veinWide;
    bed_ = form_ == 'l' ? unit3({roll(-0.10F, 0.10F), 1.0F, roll(-0.10F, 0.10F)}) : unit3({roll(-0.7F, 0.7F), roll(0.4F, 1.0F), roll(-0.7F, 0.7F)});
    scale_ = {R_ * (length > 0.0F ? length / R_ * 0.5F : roll(1.05F, 1.35F)), R_ * k.flat * roll(0.90F, 1.12F), R_ * roll(0.82F, 1.05F)}; ledge_ = form_ == 'l' ? 1.0F : 0.0F;

    // Broken along planes: a rough box first, then whatever else came off
    if (form_ != 'r') {
        const float turn = roll() * kTurn; const int sides = 3 + static_cast<int>(roll() * 2.99F); for (int i = 0; i < sides; ++i) { const float a = turn + kTurn * (static_cast<float>(i) + roll(-0.28F, 0.28F)) / static_cast<float>(sides); cuts_.push_back({unit3({std::cos(a), form_ == 'l' ? roll(-0.25F, 0.25F) : roll(-0.50F, 0.50F), std::sin(a)}), roll(0.60F, 0.88F), roll() < rindShare_ * 1.6F}); }
        const float slope = form_ == 'l' ? 0.18F : 0.55F; cuts_.push_back({unit3({roll(-slope, slope), 1, roll(-slope, slope)}), roll(0.62F, 0.84F), roll() < rindShare_ * 2.2F}); cuts_.push_back({unit3({roll(-0.15F, 0.15F), -1, roll(-0.15F, 0.15F)}), 0.72F, true});
        const int more = form_ == 'l' ? 4 : 9; for (int i = 0; i < more; ++i) cuts_.push_back({unit3({roll(-1, 1), form_ == 'l' ? roll(-0.25F, 0.25F) : roll(-0.7F, 1), roll(-1, 1)}), form_ == 'l' ? roll(0.74F, 0.98F) : roll(0.68F, 0.98F), roll() < rindShare_ * 1.4F});
    } else for (int i = 0; i < 5; ++i) cuts_.push_back({unit3({roll(-1, 1), roll(-0.8F, 1), roll(-1, 1)}), roll(0.80F, 1.0F), false}); // was broken once
    // Chips fly off where the rock sticks out
    const int count = static_cast<int>(chips * (form_ == 'c' ? 34.0F : 26.0F)); for (int i = 0; i < count; ++i) {
        Float3 best{0, 1, 0}; float far = 1.0F, most = -9.0F; for (int t = 0; t < 14; ++t) { // where it sticks out and nothing has come off yet
            const Float3 d = unit3({roll(-1, 1), roll(-0.5F, 1), roll(-1, 1)}); const float r = skin(d, false).radius; float score = r; for (const Scoop& o : scoops_) { const Float3 gap = unit3(o.at) - d; score -= 0.30F * o.r * std::exp(-dot3(gap, gap) / 0.10F); } if (score > most) { most = score; far = r; best = d; } }
        const float S = (i < 8 && form_ == 'c' ? roll(0.50F, 0.95F) : roll(0.10F, 0.42F)), deep = S * roll(0.06F, 0.17F); const float askew = grown ? 0.22F : 0.5F; const Float3 tilt = unit3(best + Float3{roll(-askew, askew), roll(-askew, askew), roll(-askew, askew)}); scoops_.push_back({best * far + tilt * (S - deep), S, best * far + unit3(cross3(tilt, {0.3F, 0.5F, 0.8F})) * (S * 0.5F)});
    }
    float low = 1.0e9F; for (int i = 0; i < 200; ++i) { const Float3 d = unit3({roll(-1, 1), roll(-1, 0), roll(-1, 1)}); low = std::min(low, place(d, skin(d, false).radius).y); } up_ = -low * (1.0F - 2.0F * sunk * (film ? 1.0F : 1.0F)) ;
    constexpr int kGrid = 70; body_.resize(6U * kGrid * kGrid); // the rounded body, a little beyond the edges of every face
    for (int side = 0; side < 6; ++side) for (int j = 0; j < kGrid; ++j) for (int i = 0; i < kGrid; ++i) body_[static_cast<std::size_t>((side * kGrid + j) * kGrid + i)] = skin(way(side, (static_cast<float>(i) - 2.0F) / 65.0F, (static_cast<float>(j) - 2.0F) / 65.0F), true).radius;
    // What has crumbled off lies round it
    const int bits = crumbs >= 0.0F ? static_cast<int>(crumbs) : static_cast<int>(70.0F * std::max(0.0F, std::max(crumble_, 0.8F * cracks_) - 0.45F) * 2.0F);
    for (int i = 0; i < bits; ++i) { const float a = roll() * kTurn, q = std::pow(roll(), 1.8F), size = R_ * (0.014F + 0.10F * std::pow(roll(), 5.0F)); const Float3 d = unit3({std::cos(a), -0.35F, std::sin(a)}), foot = place(d, skin(d, true).radius); const float out = 0.92F + 0.75F * q; crumbs_.push_back({{foot.x * out, size * 0.25F, foot.z * out}, size, roll() * kTurn, static_cast<std::uint32_t>(roll() * 4.0e9F)}); }
    return true;
}

float Rock::body(int side, float u, float v) const noexcept {
    const float x = std::clamp(u * 65.0F + 2.0F, 0.0F, 68.9F), y = std::clamp(v * 65.0F + 2.0F, 0.0F, 68.9F); const auto i = static_cast<std::size_t>(x), j = static_cast<std::size_t>(y); const float a = x - static_cast<float>(i), b = y - static_cast<float>(j);
    const float* g = body_.data() + (static_cast<std::size_t>(side) * 70U + j) * 70U + i; return std::lerp(std::lerp(g[0], g[1], a), std::lerp(g[70], g[71], a), b);
}

Rock::Skin Rock::skin(Float3 d, bool smooth) const {
    Skin s; const float w = std::max(wear_, smooth ? 0.55F : 0.0F), sharp = std::lerp(70.0F, form_ == 'r' ? 3.2F : 6.5F, std::pow(w, 0.45F)); float sum = std::pow(form_ == 'r' ? 1.0F : 0.90F, sharp), rind = 0.0F, all = 1.0e-6F;
    const float rough = lumps_ * (1.0F - 0.75F * wear_); const Float3 bent = smooth ? d : unit3(d + Float3{clouds3(d * 4.2F, salt_ + 3U) - 0.5F, clouds3(d * 4.2F, salt_ + 5U) - 0.5F, clouds3(d * 4.2F, salt_ + 7U) - 0.5F} * (form_ == 'c' ? 0.05F : 0.16F * rough));
    for (const Cut& c : cuts_) { const float q = dot3(bent, c.n) / c.h; if (q <= 0.05F) continue; if (sharp < 20.0F || q > 0.75F) sum += std::pow(q, sharp); const float near_ = std::pow(q, 26.0F); all += near_; if (c.old) rind += near_; } rind /= all;
    float r = std::pow(sum, -1.0F / sharp); s.old = form_ == 'r' ? 0.5F : rind;
    if (!smooth) for (const Scoop& c : scoops_) { // seen from inside, the first wall of the bubble that took the chip away
        const float m = dot3(d, c.at), q = m * m - dot3(c.at, c.at) + c.r * c.r; if (q <= 0.0F || m <= 0.0F) continue; float t = m - std::sqrt(q); if (t >= r || t < 0.25F) continue;
        const float from = length3(d * t - c.strike) / c.r; t -= c.r * 0.0095F * std::sin(from * 34.0F + 6.0F * from * from) * soft(1.7F, 0.3F, from) * (form_ == 'c' ? 1.5F : 0.3F); if (t < r) { r = std::lerp(t, r, 0.6F * wear_); s.fresh = 1.0F - wear_; s.old = 0.0F; }
    }
    r *= 1.0F + lumps_ * (form_ == 'c' ? 0.02F : form_ == 'r' ? 0.20F : 0.11F) * (clouds3(d * (form_ == 'r' ? 1.3F : 2.2F), salt_ + 9U) - 0.5F); if (smooth) { s.radius = r; return s; }
    if (ledge_ > 0.0F) { // each layer broke off at its own place
        const Float3 p = place(d, r); const float flat = 1.0F - std::pow(std::abs(dot3(d, bed_)), 3.0F), thick = R_ * 0.085F, y = dot3(p, bed_) / thick + 0.5F * noise3(p * (1.2F / R_), salt_ + 13U); const int l = static_cast<int>(std::floor(y)); const float f = y - std::floor(y);
        const auto step = [&](int q) { const float h = chance(static_cast<std::uint32_t>(q + 4096) * 7919U + salt_); return h * h + 0.45F * (clouds3(d * 2.6F + Float3{0, static_cast<float>(q) * 7.0F, 0}, salt_ + 15U) - 0.4F); }; const float width = 0.05F + 0.30F * wear_ + 0.25F * crumble_;
        r *= 1.0F - (0.085F + 0.05F * cracks_) * flat * std::lerp(step(l - 1), step(l), soft(0.0F, width, f)) * (1.0F - 0.6F * wear_); // a ledge, then the wall of the next
    }
    if (crumble_ > 0.0F) { const float hollow = clouds3(d * 3.4F, salt_ + 17U), pock = clouds3(d * 11.0F, salt_ + 19U); r *= 1.0F - crumble_ * (0.075F * soft(0.45F, 0.72F, hollow) + 0.034F * soft(0.50F, 0.70F, pock)); }
    if (form_ != 'c' && form_ != 'r') r *= 1.0F + 0.030F * rough * (clouds3(d * 9.0F, salt_ + 21U) - 0.5F);
    s.radius = r; return s;
}

Rock::Look Rock::look(Float3 p, const Skin& skin) const {
    Look out; const float broken = 1.0F - 0.85F * wear_; const Float3 q = p * (1.0F / R_);
    if (granite_) { // breaks along its crystals; thin edges of them stay bright
        const Granite::Look g = granite_->at(p, unit3(p)); const float grit = noise3(p * (1.0F / 0.0016F), salt_ + 49U), hand = clouds3(p * (1.0F / (0.05F + 0.10F * R_)), salt_ + 50U), smooth = granite_->massive(); out.color = g.color * (0.95F + 0.14F * (grit - 0.5F)) + Float3{0.012F, 0.012F, 0.012F} * broken; out.rough = std::lerp(std::lerp(0.30F, 0.62F, broken * (1.0F - 0.5F * smooth)) + 0.6F * g.rough, 0.55F, 0.3F * wear_); if (form_ == 'c') out.rough = std::lerp(0.16F, 0.40F, hand) + 0.15F * (1.0F - g.clear); out.height = broken * (1.25F * g.height + 0.0007F * (grit - 0.5F) + (0.004F + 0.012F * R_) * (1.0F - 0.6F * smooth) * (hand - 0.5F));
        return weather(p, skin, out, broken, grit, grit);
    }
    if (wooden_) { // stone cell by cell: rings, fibres, rays, and the short dark cells between them
        const auto w = wood_.at({q.x, q.y, q.z}); const float id = std::floor(w.ring), f = w.ring - id, round_ = w.angle * w.radius, late = f * f * f, year = chance(static_cast<std::uint32_t>(static_cast<int>(id) + 4096) * 977U + salt_), fibre = noise3({w.x * 1.7F, w.ring * 5.0F, round_ * 21.0F}, salt_ + 201U), hair = noise3({w.x * 6.0F, w.ring * 17.0F, round_ * 64.0F}, salt_ + 203U), cell = soft(0.56F, 0.74F, noise3({w.x * 10.0F, w.ring * 4.0F, round_ * 30.0F}, salt_ + 205U)), ray = soft(0.62F, 0.80F, noise3({w.x * 3.0F, w.ring * 0.55F, w.angle * 42.0F}, salt_ + 207U)), patch = clouds3({w.x * 0.8F, w.ring * 0.25F, round_ * 1.2F}, salt_ + 209U);
        const float at = std::clamp(-0.20F + 0.42F * fibre + 0.34F * late + 0.30F * year + 0.55F * patch, 0.0F, 0.999F) * 3.0F; const auto i = std::min<std::size_t>(2U, static_cast<std::size_t>(at)); out.color = mix(phases_[i].color, phases_[i + 1U].color, soft(0.10F, 0.90F, at - static_cast<float>(i))) * (0.82F + 0.36F * hair); out.rough = phases_[i].rough;
        out.color = mix(out.color, phases_[3].color, 0.55F * cell + 0.35F * soft(0.90F, 0.99F, f)); out.color = mix(out.color, phases_[0].color, 0.30F * ray); if (streaks_ > 0.0F) out.color = mix(out.color, swirlColor_ * (0.7F + 0.6F * fibre), 0.9F * soft(1.05F - 0.75F * streaks_, 1.22F - 0.75F * streaks_, clouds3({w.x * 0.8F, w.ring * 0.7F, round_ * 2.4F}, salt_ + 211U) + 0.35F * hair));
        out.height = 0.0006F * broken * (fibre - 0.5F) + 0.0003F * broken * (hair - 0.5F) - 0.0005F * broken * cell; return weather(p, skin, out, broken, hair, noise3(p * (1.0F / 0.00045F), salt_ + 50U));
    }
    // Along the bedding, folded as it was squeezed
    Float3 bent = p; if (fold_ > 0.0F) { const Float3 w = p * (0.55F / every_ / std::max(1.0F, 1.6F * std::sqrt(fold_))); bent = bent + bed_ * (every_ * 1.7F * fold_ * (clouds3(w, salt_ + 31U) - 0.5F)); }
    float along; if (form_ == 'o') { const Solid nut = cells3(p * (0.55F / R_) + Float3{0.31F, 0.13F, 0.77F}, salt_ + 33U, 0.7F); along = nut.first * R_ / 0.55F / every_ + 1.5F * fold_ * (clouds3(p * (0.16F / every_), salt_ + 31U) - 0.5F); } else along = dot3(bent, bed_) / every_;
    const float tone = 0.58F * noise3({along, 0.5F, 7.5F}, salt_ + 35U) + 0.28F * noise3({along * 2.7F, 3.5F, 1.5F}, salt_ + 37U) + 0.14F * noise3({along * 7.3F, 9.5F, 2.5F}, salt_ + 39U) + (form_ == 'o' ? 0.16F * (noise3({along * 3.9F, 2.5F, 8.5F}, salt_ + 40U) - 0.5F) : 0.0F);
    // Grains that grew until they met; longer along the bedding
    const Float3 g = (bent - bed_ * (dot3(bent, bed_) * (1.0F - 1.0F / std::max(1.0F, 1.0F)))) * (1.0F / grain_), flat = g * (1.0F / stretch_) + bed_ * (dot3(g, bed_) * (1.0F - 1.0F / stretch_)); const Float3 wob = Float3{noise3(g * 1.7F, salt_ + 41U) - 0.5F, noise3(g * 1.7F, salt_ + 42U) - 0.5F, noise3(g * 1.7F, salt_ + 43U) - 0.5F} * 0.75F + Float3{noise3(g * 5.3F, salt_ + 44U) - 0.5F, noise3(g * 5.3F, salt_ + 48U) - 0.5F, noise3(g * 5.3F, salt_ + 46U) - 0.5F} * 0.28F;
    Solid grain = cells3(flat + wob, salt_ + 45U); if (grain.other < 0.42F) grain = cells3((flat + wob) * 2.7F, salt_ + 44U); const float patch = clouds3(p * (3.0F / R_), salt_ + 47U); float pick = std::clamp(form_ == 'o' ? 0.5F + band_ * (tone - 0.5F) : smooth_ ? 0.5F + 0.9F * band_ * (tone - 0.5F) + (form_ == 'c' && phases_[0].rough < 0.1F ? 0.35F : 1.5F) * (patch - 0.5F) + 0.12F * (grain.code - 0.5F) : grain.code + band_ * (tone - 0.5F) * 1.6F + 0.30F * (patch - 0.5F), 0.0F, 0.999F);
    const auto phase = [&](float v) { for (std::size_t i = 0; i < 3U; ++i) { if (v < phases_[i].share) return i; v -= phases_[i].share; } return static_cast<std::size_t>(3U); };
    if (form_ == 'o' || smooth_) { const float at = pick * 3.0F; const auto i = std::min<std::size_t>(2U, static_cast<std::size_t>(at)); const float f = soft(0.25F, 0.75F, at - static_cast<float>(i)); out.color = mix(phases_[i].color, phases_[i + 1U].color, f); out.rough = phases_[i].rough; }
    else { // clouded inside, with the lines of its cleavage; the edge takes some of what lies beside it
        const std::size_t at = phase(pick); const Phase& f = phases_[at]; const Float3 cut = unit3({grain.code - 0.5F, grain.other - 0.5F, 0.4F}); const float cloud = noise3(g * 2.6F, salt_ + 141U), line = noise3({dot3(g, cut) * 9.0F, grain.code * 50.0F, 0.5F}, salt_ + 143U), mix0 = soft(0.30F, 0.0F, grain.second - grain.first);
        out.color = f.color * (0.62F + 0.30F * grain.other + 0.34F * cloud + 0.20F * (line - 0.5F)); out.color = mix(out.color, phases_[at == 0U ? 1U : at - 1U].color * (0.6F + 0.5F * cloud), 0.45F * mix0 + 0.18F * soft(0.62F, 0.8F, cloud)); out.rough = f.rough * (0.7F + 0.6F * grain.other) + 0.25F * mix0;
    }
    const float seam = smooth_ ? 0.0F : soft(0.16F, 0.0F, grain.second - grain.first), fine = noise3(p * (1.0F / 0.0011F), salt_ + 49U), dust = noise3(p * (1.0F / 0.00045F), salt_ + 50U); const Float3 tilt = unit3({grain.code - 0.5F, grain.other - 0.5F, chance(static_cast<std::uint32_t>(grain.code * 1.0e6F)) - 0.5F});
    // A grain breaks along its own plane
    out.height = grain_ * relief_ * broken * (0.55F * dot3(grain.off, tilt) + 0.45F * (grain.other - 0.5F) - 0.30F * seam); out.color = out.color * (1.0F - 0.22F * seam * std::min(1.0F, relief_ * 4.0F));
    out.height += (form_ == 'c' || form_ == 'o' ? 0.00003F : 0.00026F) * (fine - 0.5F) * (0.25F + broken) + (form_ == 'c' ? 0.0F : 0.00012F * (dust - 0.5F) * broken); out.color = out.color * (0.93F + 0.14F * (form_ == 'c' ? patch : dust));
    if (ledge_ > 0.0F) out.height += every_ * 0.10F * (tone - 0.5F) * broken;

    if (form_ == 'k' || form_ == 'a') { // pebbles or shards in sand
        const Float3 b = p * (1.0F / bigSize_), warp = Float3{noise3(b * 2.0F, salt_ + 51U) - 0.5F, noise3(b * 2.0F, salt_ + 52U) - 0.5F, noise3(b * 2.0F, salt_ + 53U) - 0.5F} * (form_ == 'k' ? 0.25F : 0.10F); const Solid c = cells3(b + warp, salt_ + 55U, 0.9F), small = cells3(p * (2.6F / bigSize_) + warp, salt_ + 57U, 0.9F);
        const auto put = [&](const Solid& s, float size, float share) { if (s.code > share) return 0.0F; const float in = form_ == 'k' ? soft(0.50F, 0.43F, s.first * (0.85F + 0.4F * s.other)) * soft(0.02F, 0.08F, s.second - s.first) : soft(0.05F, 0.10F, s.second - s.first - 0.10F * s.other); if (in <= 0.0F) return 0.0F;
            const Phase& f = phases_[phase(std::fmod(s.other * 7.0F, 1.0F))]; const float stripe = noise3((p * (1.0F / size)) * 5.0F + tilt * 0.0F + Float3{s.code * 40.0F, 0, 0}, salt_ + 59U); out.color = mix(out.color * (0.75F + 0.3F * fine), (bigSize_ > 0.0F && s.other > (form_ == 'a' ? 0.7F : 0.35F) && (big_.x + big_.y + big_.z) > 0.01F ? big_ : f.color) * (0.72F + 0.40F * s.other + 0.25F * (stripe - 0.5F)), in); out.rough = std::lerp(0.92F, f.rough, in); out.height = std::lerp(out.height, size * (form_ == 'k' ? 0.38F * std::sqrt(std::max(0.0F, 1.0F - 4.0F * s.first * s.first)) : 0.07F * s.other) * (0.35F + 0.65F * broken) + 0.15F * out.height, in); return in; };
        if (put(c, bigSize_, bigShare_) < 0.5F) put(small, bigSize_ / 2.6F, bigShare_ * 0.8F);
    } else if (bigSize_ > 0.0F && bigShare_ > 0.0F) { // crystals that grew first, square-cut and set in the rest
        const Float3 b = p * (1.0F / bigSize_); const Solid c = cells3(b, salt_ + 55U, 0.9F);
        if (c.code < bigShare_) { const float a = c.other * kTurn, x = c.off.x * std::cos(a) + c.off.z * std::sin(a), z = c.off.z * std::cos(a) - c.off.x * std::sin(a), size = 0.09F + 0.33F * std::pow(std::fmod(c.other * 5.0F, 1.0F), 1.6F); const bool flake = form_ == 'c'; const float d = flake ? c.first + 0.30F * (noise3(b * 9.0F, salt_ + 56U) - 0.5F) : std::max({std::abs(x), std::abs(z) * 1.7F, std::abs(c.off.y + 0.3F * x) * 1.2F}) + 0.05F * (fine - 0.5F); const float in = soft(size, size - (flake ? 0.22F : 0.04F), d); out.color = mix(out.color, big_ * (0.75F + 0.35F * c.other + 0.15F * (dust - 0.5F)), in * (flake ? 0.8F : 1.0F)); out.rough = std::lerp(out.rough, 0.35F, in); out.height += in * bigSize_ * 0.02F * broken * (flake ? 0.0F : 1.0F); }
    }
    if (rings_ > 0.0F) { // iron that crept in from the joints, stop by stop: rings that meet at corners
        const Float3 w = q * 0.62F + Float3{clouds3(q * 1.6F, salt_ + 151U), clouds3(q * 1.6F, salt_ + 152U), clouds3(q * 1.6F, salt_ + 153U)} * 0.42F; const Solid c = cells3(w, salt_ + 155U, 0.95F); const float far = c.first * R_ / 0.62F / ringEvery_ + 0.35F * (noise3(q * 7.0F, salt_ + 157U) - 0.5F), t = 0.34F * noise3({far * 0.5F, c.code * 90.0F, 1.5F}, salt_ + 159U) + 0.26F * noise3({far * 2.3F, c.code * 70.0F, 4.5F}, salt_ + 161U) + 0.40F * (0.5F + 0.5F * std::sin(6.2831853F * far));
        const float line = soft(0.56F, 0.70F, t) * (0.62F + 0.38F * soft(0.3F, 0.6F, clouds3(q * 2.7F, salt_ + 163U))), shade = soft(0.42F, 0.22F, t); out.color = mix(out.color, ringColor_ * (0.75F + 0.4F * dust), rings_ * 0.62F * line) * (1.0F - 0.42F * rings_ * shade); out.rough = std::lerp(out.rough, 0.85F, 0.6F * rings_ * line); out.height += 0.0010F * broken * rings_ * (shade - line);
    }
    if (swirl_ > 0.0F) { const Float3 w = bent * (1.3F / R_) + Float3{clouds3(q * 2.1F, salt_ + 61U), clouds3(q * 2.1F, salt_ + 62U), clouds3(q * 2.1F, salt_ + 63U)} * 1.3F; const float d = sheet_distance(w * 1.4F, salt_ + 65U), haze = soft(0.30F, 0.0F, d) * clouds3(q * 2.7F, salt_ + 67U); const float line = soft(0.05F, 0.0F, d) * soft(0.35F, 0.6F, clouds3(q * 3.3F, salt_ + 69U)); out.color = mix(out.color, swirlColor_, std::min(1.0F, swirl_ * (0.75F * haze + 0.8F * line))); }
    return weather(p, skin, out, broken, fine, dust);
}

// Whatever happened to it afterwards
Rock::Look Rock::weather(Float3 p, const Skin& skin, Look out, float broken, float fine, float dust) const {
    const Float3 q = p * (1.0F / R_);
    if (pearls_ > 0.0F) { // glass that took up water and split into balls, skin round skin
        const float size = 0.016F * std::sqrt(std::max(R_ / 0.07F, 0.3F)); const Solid c = cells3(p * (1.0F / size), salt_ + 171U, 0.9F); const float ring = c.first * (5.0F + 4.0F * c.other), f = std::abs(ring - std::round(ring)), edge = soft(0.10F, 0.0F, c.second - c.first), arc = soft(0.22F, 0.06F, f) * soft(0.20F, 0.45F, noise3(p * (3.0F / size), salt_ + 173U)), has = soft(0.75F - 0.6F * pearls_, 0.95F - 0.6F * pearls_, clouds3(q * 2.2F, salt_ + 175U));
        out.color = out.color * (1.0F - 0.55F * has * std::max(edge, 0.9F * arc)); out.rough = std::lerp(out.rough, 0.22F, 0.7F * has * (1.0F - edge)); out.height += size * 0.16F * broken * has * (0.5F - c.first) - size * 0.05F * has * arc;
    }
    if (clods_ > 0.0F) { // clay that swelled in the wet and shrank again: popcorn, each lump apart from the next
        for (int o = 0; o < 2; ++o) { const float size = (o == 0 ? 0.017F : 0.0065F) * std::sqrt(std::max(R_ / 0.07F, 0.3F)); const Float3 w = p * (1.0F / size); const Solid c = cells3(w + Float3{noise3(w * 2.0F, salt_ + 181U), noise3(w * 2.0F, salt_ + 182U), noise3(w * 2.0F, salt_ + 183U)} * 0.45F, salt_ + 185U + static_cast<std::uint32_t>(o)); const float gap = c.second - c.first, up = std::sqrt(std::clamp(gap * 1.6F, 0.0F, 1.0F)), split = soft(0.10F, 0.0F, gap);
            out.height += clods_ * size * (o == 0 ? 0.42F : 0.24F) * (up - 0.8F + 0.3F * (c.code - 0.5F)); out.color = out.color * (1.0F - clods_ * (o == 0 ? 0.50F : 0.22F) * split) * (1.0F + 0.10F * clods_ * (c.other - 0.5F)); }
    }
    // Veins: cracks that filled up. Straight ones cross each other; thickness swells and pinches
    if (veins_ > 0.0F) {
        float in = 0.0F, edge = 0.0F; for (int v = 0; v < 3; ++v) { const float reach = veins_ * 3.2F - static_cast<float>(v); if (reach <= 0.0F) break; const float each = (0.80F - 0.18F * static_cast<float>(v)); const Float3 w = q * (1.0F / each) + Float3{static_cast<float>(v) * 5.3F, 1.7F, 0.4F}; const std::uint32_t own = salt_ + 71U + static_cast<std::uint32_t>(v) * 5U; const Float3 across = unit3({chance(own) - 0.5F, 0.8F * (chance(own + 1U) - 0.5F), chance(own + 2U) - 0.5F}); const float x = dot3(w, across) * 0.62F + 0.42F * clouds3(w * 0.9F, own) + 0.05F * noise3(w * 5.0F, own + 3U); float d = std::abs(x - std::round(x)) * each * R_ / 0.75F; const float wide = R_ * veinWide_ * (0.030F / static_cast<float>(v + 1)) * (0.10F + 1.5F * std::pow(noise3(q * 2.3F, salt_ + 73U + static_cast<std::uint32_t>(v)), 1.6F) + 0.25F * (noise3(q * 11.0F, own + 9U) - 0.5F)) * soft(0.20F, 0.45F, noise3(q * 1.1F + Float3{static_cast<float>(own % 997U) * 0.13F, 3.0F, 0}, own + 11U)) * std::min(1.0F, reach); if (d > 2.2F * wide) continue; { const Float3 w2 = w + across * 0.06F; const float slope = std::abs(dot3(w2, across) * 0.62F + 0.42F * clouds3(w2 * 0.9F, own) + 0.05F * noise3(w2 * 5.0F, own + 3U) - x) / 0.06F; d *= std::clamp(0.62F / std::max(slope, 0.02F), 1.0F, 12.0F); } // where the crack turns back on itself it must not open into a blot
            in = std::max(in, soft(wide, wide * 0.72F, d + 0.0008F * (fine - 0.5F))); edge = std::max(edge, soft(wide * 1.9F, wide, d)); }
        const Solid cry = cells3(p * (1.0F / (0.0030F * std::max(1.0F, veinWide_ * 0.7F))), salt_ + 79U); out.color = mix(out.color, veinSide_ * 0.9F, 0.55F * edge * (1.0F - in)); out.color = mix(out.color, veinColor_ * (0.80F + 0.28F * cry.other), in); out.rough = std::lerp(out.rough, veinRough_ * (0.6F + 0.9F * cry.code), in); out.height = std::lerp(out.height, 0.0012F * broken * (0.4F + dot3(cry.off, unit3({cry.code - 0.5F, cry.other - 0.5F, 0.3F}))) + R_ * 0.004F * broken * crumble_, in);
    }
    // Bubbles of gas, every size
    if (holeShare_ > 0.0F) for (int o = 0; o < 3; ++o) { const float size = holes_ * (o == 0 ? 2.1F : o == 1 ? 1.0F : 0.42F); const Solid c = cells3(p * (0.5F / size) + Float3{static_cast<float>(o) * 3.7F, 0, 0}, salt_ + 81U + static_cast<std::uint32_t>(o), 0.8F); if (c.code > holeShare_ * (o == 0 ? 0.55F : 1.0F)) continue; const float rad = (0.22F + 0.26F * c.other), d = c.first + 0.08F * (fine - 0.5F); if (d >= rad) continue; const float deep = std::sqrt(1.0F - d * d / (rad * rad)); out.height -= deep * rad * size * 1.7F; out.color = out.color * (1.0F - 0.62F * deep); }
    // Weather: rust and dust on faces that were open before, and wherever it is rough; new breaks are clean
    const float open = std::clamp(rindShare_ * (0.40F + 1.1F * skin.old) * (1.0F - skin.fresh), 0.0F, 1.0F); if (open > 0.0F) { const float m = clouds3(q * 2.3F, salt_ + 91U) + 0.22F * (fine - 0.5F) + 0.25F * (noise3(q * 14.0F, salt_ + 93U) - 0.5F); const float in = std::lerp(soft(0.80F - 0.5F * open, 1.08F - 0.5F * open, m), soft(0.50F - open, 0.92F - open, m), soft(0.35F, 0.95F, skin.old)); const float speck = soft(0.35F, 0.7F, noise3(q * 23.0F, salt_ + 99U)), old = granite_ ? 0.30F + 0.45F * speck : 0.55F + 0.30F * speck; const Float3 rind = rind_ * (0.62F + 0.75F * clouds3(q * 9.0F, salt_ + 95U) + 0.15F * (dust - 0.5F)); out.color = granite_ ? mix(out.color, Float3{out.color.x * (0.45F + rind.x), out.color.y * (0.45F + rind.y), out.color.z * (0.45F + rind.z)} * 0.6F + rind * 0.4F, 1.3F * old * in) : mix(out.color, Float3{out.color.x * (0.45F + rind.x), out.color.y * (0.45F + rind.y), out.color.z * (0.45F + rind.z)} * 0.55F + rind * 0.45F, old * in); out.rough = std::lerp(out.rough, 0.9F, in); out.height += R_ * 0.0025F * in * (noise3(q * 30.0F, salt_ + 97U) - 0.3F); }
    if (skin.fresh > 0.0F && form_ != 'c') out.color = out.color * 1.10F + Float3{0.012F, 0.012F, 0.012F};
    if (cracks_ > 0.0F) {
        float deep = 0.0F; const auto open2 = [&](float d, float wide, float strength) { deep = std::max(deep, strength * soft(wide, wide * 0.15F, d)); };
        const float mask = soft(0.75F - 0.7F * cracks_, 0.95F - 0.7F * cracks_, clouds3(q * 1.7F, salt_ + 101U));
        if (ledge_ > 0.0F) { // it parts between layers first, and across them in short steps
            const float thick = R_ * 0.055F, y = dot3(p, bed_) / thick + 0.8F * clouds3(q * 1.5F, salt_ + 103U), f = std::abs(y - std::round(y)) * thick; const float here = chance(static_cast<std::uint32_t>(static_cast<int>(std::round(y)) + 4096) * 131U + salt_), run = noise3({q.x * 2.2F, std::round(y) * 3.0F, q.z * 2.2F}, salt_ + 105U); open2(f, R_ * (0.004F + 0.010F * here * cracks_) * run, soft(0.85F - 0.75F * cracks_, 1.0F - 0.75F * cracks_, 0.5F * here + 0.5F * run));
            const Float3 across = p - bed_ * dot3(p, bed_); const Solid c = cells3(across * (3.2F / R_) + bed_ * (std::floor(y) * 0.45F + 0.5F), salt_ + 107U); open2((c.second - c.first) * R_ / 6.4F, R_ * 0.006F, mask * 0.8F);
        } else { open2(sheet_distance(q * 1.5F, salt_ + 109U) * R_ / 1.5F, R_ * 0.010F * (0.3F + mask), mask); open2(sheet_distance(q * 3.7F, salt_ + 113U) * R_ / 3.7F, R_ * 0.004F, 0.7F * mask * soft(0.2F, 0.6F, cracks_)); }
        out.height -= deep * R_ * (0.012F + 0.022F * cracks_) * (form_ == 'c' ? 0.15F : 1.0F); out.color = form_ == 'c' ? mix(out.color, out.color + Float3{0.10F, 0.10F, 0.105F}, 0.5F * deep) : out.color * (1.0F - 0.72F * deep); // glass shows a crack as light
    }
    if (crumble_ > 0.0F) { const float pit = noise3(p * (1.0F / (0.0045F + 0.010F * R_)), salt_ + 121U), sand = noise3(p * (1.0F / 0.0021F), salt_ + 123U); out.height += crumble_ * ((0.0030F + 0.006F * R_) * (soft(0.25F, 0.65F, pit) - 0.8F) + 0.0011F * (sand - 0.5F)); out.color = out.color * (1.0F - 0.25F * crumble_ * soft(0.4F, 0.2F, pit)); out.rough = std::lerp(out.rough, 0.95F, crumble_); }
    // Water rubs all alike and leaves small crescents where stones knocked together
    if (form_ == 'r' || wear_ > 0.6F) { const Solid knock = cells3(p * (1.0F / (0.030F + 0.05F * R_)), salt_ + 131U); if (knock.code < 0.35F * wear_ * (1.0F - polish_)) { const float d = std::abs(knock.first - 0.16F) / 0.035F; const float in = soft(1.0F, 0.0F, d) * soft(-0.05F, 0.1F, knock.off.x); out.height -= 0.0006F * in; out.color = mix(out.color, out.color * 1.25F, 0.6F * in); } }
    out.rough = std::clamp(std::lerp(out.rough, std::min(out.rough, 0.55F + 0.45F * out.rough), wear_), 0.04F, 1.0F); if (polish_ > 0.0F) { out.rough = std::lerp(out.rough, 0.07F, polish_); out.height *= 1.0F - 0.93F * polish_; out.color = mix(out.color, {out.color.x * out.color.x * 1.4F + 0.35F * out.color.x, out.color.y * out.color.y * 1.4F + 0.35F * out.color.y, out.color.z * out.color.z * 1.4F + 0.35F * out.color.z}, 0.5F * polish_); }
    return out;
}

PlantMaterial Rock::material(std::uint32_t size) const {
    // Six faces of a cube, three across and two down. Heights stand on the rounded body that the corners' normals follow
    const float face = 1.5708F * R_ * 0.9F; const auto paint = [&](float u, float v) {
        const float x = u * 3.0F, y = v * 2.0F; const int i = std::min(2, static_cast<int>(x)), j = std::min(1, static_cast<int>(y)); const auto open = [](float t) { return (t - kInset) / (1.0F - 2.0F * kInset); }; const Float3 d = way(j * 3 + i, open(x - static_cast<float>(i)), open(y - static_cast<float>(j)));
        const Skin crisp = skin(d, false); const Float3 p = place(d, crisp.radius), base = place(d, body(j * 3 + i, open(x - static_cast<float>(i)), open(y - static_cast<float>(j)))); const Look l = look(p, crisp); const Float3 n = unit3({d.x / scale_.x, d.y / scale_.y, d.z / scale_.z}); SurfaceTexel t; t.color = {std::max(l.color.x, 0.0F), std::max(l.color.y, 0.0F), std::max(l.color.z, 0.0F)}; t.height = dot3(p - base, n) + l.height; t.roughness = l.rough; return t;
    };
    PlantMaterial m = paint_material(size, 0.010F, paint, face * 3.0F, face * 2.0F); m.leaf = false; m.wax = std::max(polish_, form_ == 'c' ? 0.5F : form_ == 'o' ? 0.6F : 0.0F); m.soak = soak_; return m;
}

// The skin of another shape is laid on from the six sides of its box, each face from the side that it looks to: a flat cut keeps its grain wherever it lies
int Rock::side_of(Float3 n) noexcept { const float x = std::abs(n.x), y = std::abs(n.y), z = std::abs(n.z); return x >= y && x >= z ? (n.x > 0.0F ? 0 : 1) : y >= z ? (n.y > 0.0F ? 2 : 3) : (n.z > 0.0F ? 4 : 5); }
std::array<float, 2> Rock::map_at(int side, Float3 p, Float3 half) noexcept {
    const Float3 q{p.x / half.x, p.y / half.y, p.z / half.z}; float a = 0.0F, c = 0.0F; switch (side) { case 0: a = -q.z; c = q.y; break; case 1: a = q.z; c = q.y; break; case 2: a = q.x; c = -q.z; break; case 3: a = q.x; c = q.z; break; case 4: a = q.x; c = q.y; break; default: a = -q.x; c = q.y; }
    const auto in = [](float t) { return kInset + std::clamp(0.5F + 0.5F * t, 0.0F, 1.0F) * (1.0F - 2.0F * kInset); }; return {(static_cast<float>(side % 3) + in(a)) / 3.0F, (static_cast<float>(side / 3) + in(c)) / 2.0F};
}

PlantMaterial Rock::wrap(std::uint32_t size, const Wrap& w) const {
    constexpr int kGrid = 100; std::vector<Float3> skin(6U * kGrid * kGrid); // found once in a while, and looked up between
    const auto from = [&](int side, float u, float v) { const float a = 2.0F * u - 1.0F, c = 2.0F * v - 1.0F; Float3 q; switch (side) { case 0: q = {1, c, -a}; break; case 1: q = {-1, c, a}; break; case 2: q = {a, 1, -c}; break; case 3: q = {a, -1, c}; break; case 4: q = {a, c, 1}; break; default: q = {-a, c, -1}; } return Float3{q.x * w.half.x, q.y * w.half.y, q.z * w.half.z}; };
    const auto inward = [](int side) { const float s = side % 2 == 0 ? -1.0F : 1.0F; return side < 2 ? Float3{s, 0, 0} : side < 4 ? Float3{0, s, 0} : Float3{0, 0, s}; };
    { std::atomic<int> next{0}; const auto work = [&] { for (int j = next++; j < 6 * kGrid; j = next++) for (int i = 0; i < kGrid; ++i) skin[static_cast<std::size_t>(j * kGrid + i)] = w.surface(from(j / kGrid, (static_cast<float>(i) - 2.0F) / 95.0F, (static_cast<float>(j % kGrid) - 2.0F) / 95.0F), inward(j / kGrid)); };
      std::vector<std::jthread> workers; for (int i = 0; i < 5; ++i) workers.emplace_back(work); work(); }
    const auto surface = [&](int side, float u, float v) {
        const float x = std::clamp(u * 95.0F + 2.0F, 0.0F, 98.9F), y = std::clamp(v * 95.0F + 2.0F, 0.0F, 98.9F); const auto i = static_cast<std::size_t>(x), j = static_cast<std::size_t>(y); const float a = x - static_cast<float>(i), b = y - static_cast<float>(j);
        const Float3* g = skin.data() + (static_cast<std::size_t>(side) * kGrid + j) * kGrid + i; return mix(mix(g[0], g[1], a), mix(g[kGrid], g[kGrid + 1], a), b);
    };
    const float face = 0.667F * (w.half.x + w.half.y + w.half.z); const auto paint = [&](float u, float v) {
        const float x = u * 3.0F, y = v * 2.0F; const int i = std::min(2, static_cast<int>(x)), j = std::min(1, static_cast<int>(y)); const auto open = [](float t) { return (t - kInset) / (1.0F - 2.0F * kInset); };
        const Float3 p = surface(j * 3 + i, open(x - static_cast<float>(i)), open(y - static_cast<float>(j))); const bool sawn = w.cut(p); Skin s; s.old = sawn ? 0.0F : 0.8F; s.fresh = sawn ? 1.0F : 0.0F; Look l = look(p, s); if (w.bark) { const float in = w.bark(p), grit = noise3(p * (1.0F / 0.0011F), salt_ + 49U); l.color = mix(l.color, w.edge * (0.8F + 0.4F * grit), soft(0.0F, 0.12F, in) * 0.85F); l.color = mix(l.color, w.tone * (0.72F + 0.42F * grit), soft(0.25F, 0.40F, in)); l.rough = std::lerp(l.rough, 0.85F, soft(0.25F, 0.40F, in)); }
        if (sawn && w.polish > 0.0F) { const float light = 0.3F * l.color.x + 0.6F * l.color.y + 0.1F * l.color.z; l.color = l.color * std::lerp(1.0F, std::min(1.0F, 0.50F + 1.3F * light), w.polish); }
        SurfaceTexel t; t.color = {std::max(l.color.x, 0.0F), std::max(l.color.y, 0.0F), std::max(l.color.z, 0.0F)}; t.height = l.height * (sawn ? 0.12F * (1.0F - 0.9F * w.polish) : 1.0F); t.roughness = sawn ? std::lerp(std::min(l.rough, 0.7F), 0.09F, w.polish) : l.rough; return t;
    };
    PlantMaterial m = paint_material(size, 0.010F, paint, face * 3.0F, face * 2.0F); m.leaf = false; m.wax = 0.6F * w.polish; m.soak = soak_; return m;
}

void Rock::build(Builder& b, std::uint32_t part, int level, bool film) const {
    const int n = film ? std::array<int, 4>{190, 90, 34, 9}[static_cast<std::size_t>(level)] : std::array<int, 4>{44, 22, 11, 5}[static_cast<std::size_t>(level)]; const Float3 lift{0.0F, up_, 0.0F};
    const auto white = [](float, float) { return pack_color({1, 1, 1}, 0.0F); };
    for (int side = 0; side < 6; ++side) {
        const auto first = b.parts[part].vertices.size(); const auto uv = [side](float u, float v) { return std::array<float, 2>{(static_cast<float>(side % 3) + kInset + u * (1.0F - 2.0F * kInset)) / 3.0F, (static_cast<float>(side / 3) + kInset + v * (1.0F - 2.0F * kInset)) / 2.0F}; };
        b.sheet(part, n, n, 0U, [&](float u, float v) { const Float3 d = way(side, u, v); return place(d, u >= 0.0F && u <= 1.0F && v >= 0.0F && v <= 1.0F ? body(side, u, v) : skin(d, true).radius) + lift; }, [&](float u, float v) { const Float3 p = place(way(side, u, v), 1.0F); const float s = 0.62F + 0.38F * soft(-up_, -up_ + 0.55F * R_, p.y); return pack_color({s, s, s}, 0.0F); }, uv, true, 0.004F);
        // The points follow every break; the light comes from the map
        const auto row = [&](int j) { for (int i = 0; i <= n; ++i) { const Float3 d = way(side, static_cast<float>(i) / static_cast<float>(n), static_cast<float>(j) / static_cast<float>(n)); const Skin s = skin(d, false); Float3 p = place(d, s.radius); if (n > 80) p = p + unit3(p) * look(p, s).height; PlantVertex& v = b.parts[part].vertices[first + static_cast<std::size_t>(j * (n + 1) + i)]; v.x = p.x; v.y = p.y + up_; v.z = p.z; } };
        std::atomic<int> next{0}; const auto work = [&] { for (int j = next++; j <= n; j = next++) row(j); }; std::vector<std::jthread> workers; if (n > 40) for (int i = 0; i < 5; ++i) workers.emplace_back(work); work();
    }
    if (level < 3) for (std::size_t i = 0; i < crumbs_.size(); i += level == 2 ? 3U : 1U) { // chips off the same block
        const Crumb& c = crumbs_[i]; Rolls r{c.code}; std::array<Cut, 7> cut{}; for (Cut& q : cut) q = {unit3({r(-1, 1), r(-1, 1), r(-1, 1)}), r(0.55F, 0.95F), false}; const float u0 = r(0.1F, 0.8F), v0 = r(0.1F, 0.8F), face = 1.5708F * R_, tone = r(0.75F, 1.1F), flat = form_ == 'l' ? 0.35F : 0.75F; const int side = static_cast<int>(r() * 5.99F); const float sa = std::sin(c.turn), ca = std::cos(c.turn);
        b.sheet(part, level == 0 ? 14 : 7, level == 0 ? 9 : 5, 0U, [&](float u, float v) { const float a = kTurn * u, e = 3.14159F * v; const Float3 d{std::sin(e) * std::cos(a), std::cos(e), std::sin(e) * std::sin(a)}; float t = 1.0F; for (const Cut& q : cut) { const float m = dot3(d, q.n); if (m > 0.05F) t = std::min(t, q.h / m); } const Float3 p = d * (t * c.size); return Float3{p.x * ca + p.z * sa, p.y * flat, p.z * ca - p.x * sa} + c.at; }, [&](float, float) { return pack_color({tone, tone, tone}, 0.0F); }, [&](float u, float v) { return std::array<float, 2>{(static_cast<float>(side % 3) + u0 + 0.1F * 0.0F + u * std::min(0.18F, 6.0F * c.size / face)) / 3.0F, (static_cast<float>(side / 3) + v0 + v * std::min(0.18F, 3.0F * c.size / face)) / 2.0F}; });
    }
    (void)white;
}
} // namespace dve::vegetation
