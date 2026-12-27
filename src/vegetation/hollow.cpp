// The shape of a cave as a place, and what lies, hangs and grows in it.
#include "hollow_style.hpp"
#include "pocket.hpp"

#include "dve/geology/shape_builders.hpp"

namespace dve::vegetation {
using namespace hollow;
namespace {
constexpr HollowStyle K[] = {
    // name, form, unit | width tall deep cliff hill sill lean | holes doors rift skylight bend heap | smooth ledges pits ribs bands scallops fringe clumps boulders rubble | streaks white stain soot dust crusts wet stream beams blades | colours
    {"mouth", 'm', 1.0F, 6.2F, 4.4F, 8.0F, 16.0F, 9.5F, 0.35F, 0.16F, 5, 1, 0, 0, 0, 0, 0.35F, 0.55F, 0.8F, 0.9F, 0.2F, 0.5F, 34, 0, 9, 60, 0.75F, 0.35F, 0.5F, 0.75F, 0.5F, 0, 0.15F, 0, 0, 0, 0x8E8A82, 0xBCB7AB, 0xBE9A74, 0xDCCBB0, 0x23211F, 0x7A6650, 0xB9B4A2},
    {"niches", 'm', 1.0F, 3.4F, 3.9F, 5.0F, 17.0F, 8.5F, 0.75F, 0.10F, 13, 1, 0, 0, 0, 0, 0.55F, 0.45F, 0.6F, 0.5F, 0.35F, 0.4F, 0, 0, 7, 30, 1.0F, 0.35F, 0.35F, 0.2F, 0.25F, 0, 0.55F, 0, 0, 0, 0x64615E, 0x9C978F, 0xC9A486, 0xE2CDB4, 0x1B1A1A, 0x6C5C48, 0xB4A860},
    {"overhang", 'm', 1.1F, 11.0F, 5.2F, 5.5F, 20.0F, 9.0F, 0.55F, 0.02F, 6, 3, 0, 0, 0, 0, 0.45F, 0.30F, 0.9F, 0.4F, 0.3F, 0.5F, 6, 260, 16, 70, 0.45F, 0.2F, 0.8F, 0.55F, 0.7F, 0, 0.05F, 0, 0, 0, 0x8E8A80, 0xB4AD9E, 0xB87E50, 0xD8B48A, 0x2A211B, 0x74543C, 0xB9B4A2},
    {"shelter", 'm', 1.0F, 13.5F, 3.0F, 4.2F, 20.0F, 7.0F, 0.15F, 0.02F, 6, 3, 0, 0, 0, 0, 0.40F, 0.65F, 1.0F, 0.3F, 0.1F, 0.5F, 4, 40, 8, 420, 0.35F, 0.3F, 0.35F, 0.6F, 0.9F, 0, 0.05F, 0, 0, 0, 0x9A9790, 0xC2BEB4, 0xA68E6C, 0xCEBE9E, 0x26221D, 0x9E988E, 0xB9B4A2},
    {"alcove", 'm', 1.0F, 6.4F, 5.6F, 5.5F, 17.0F, 9.0F, 0.6F, 0.06F, 3, 1, 0, 0, 0, 0, 0.60F, 0.35F, 0.6F, 0.3F, 1.2F, 0.4F, 0, 0, 12, 160, 0.75F, 0.4F, 0.5F, 0.35F, 0.45F, 0, 0.15F, 0, 0, 0, 0x86827B, 0xB0AA9F, 0xC09A72, 0xE2D2B6, 0x201E1D, 0x7C6A54, 0xB9B4A2},
    {"rift", 'm', 1.25F, 11.0F, 6.6F, 11.0F, 21.0F, 11.0F, 0.5F, -0.05F, 5, 1, 1.0F, 0, 0, 0, 0.80F, 0.25F, 1.1F, 0.4F, 0.6F, 0.9F, 0, 30, 16, 200, 0.95F, 0.4F, 0.5F, 0.5F, 0.3F, 0, 0.12F, 0, 0, 0, 0xBAB4AA, 0xDCD6CA, 0xC69A60, 0xE4C898, 0x22211F, 0xA08E7A, 0xB9B4A2},
    {"window", 'm', 1.0F, 6.8F, 3.0F, 9.0F, 16.0F, 7.5F, 0.6F, 0.10F, 3, 0, 0, 0, 0, 0, 0.30F, 0.7F, 0.9F, 0.3F, 0.3F, 1.5F, 0, 0, 5, 40, 0.3F, 0.2F, 0.4F, 0.3F, 0.35F, 0, 0.25F, 0, 0, 0, 0x8F8A80, 0xBAB3A6, 0x6E5238, 0x9A7A56, 0x241F1B, 0x6A543C, 0xB9B4A2},
    {"cavern", 'c', 3.6F, 46.0F, 25.0F, 64.0F, 0, 0, 0, 0, 0, 0, 0, 1.5F, 0, 0.6F, 0.50F, 0.5F, 0.9F, 2.2F, 0.2F, 0.6F, 0, 0, 40, 420, 0.8F, 0.55F, 0.35F, 0, 0.4F, 0, 0.45F, 1, 0, 0, 0x77736C, 0xA59E92, 0x6C655A, 0x989082, 0x26241F, 0x5A4C3C, 0x7E8A54},
    {"lavatube", 't', 1.1F, 7.6F, 5.0F, 30.0F, 0, 0, 0, 0, 0, 0, 0, 1.25F, 1.0F, 1.15F, 0.12F, 0.7F, 0.6F, 1.0F, 0.6F, 0.5F, 0, 0, 90, 2200, 0.5F, 0.7F, 0.5F, 0, 0.2F, 0.7F, 0.15F, 0, 0, 0, 0x4A403A, 0x7A6C62, 0x3A302B, 0x665048, 0x1B1817, 0x6E5644, 0xB8671C},
    {"selenite", 's', 1.5F, 15.0F, 7.5F, 15.0F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.40F, 1.2F, 0.8F, 0.3F, 0, 0.4F, 0, 0, 0, 20, 0.2F, 0.1F, 0.45F, 0, 0.5F, 0, 0.1F, 0, 26, 420, 0x6E4A34, 0x94694A, 0x5E3A28, 0x8A5C3E, 0x2A201B, 0x7A5038, 0xD8D4CC},
    {"ice-tunnel", 'g', 1.0F, 6.4F, 4.0F, 22.0F, 14.0F, 8.0F, 0, 0.3F, 0, 0, 0, 0, 0.5F, 0, 0.3F, 0, 0, 0.15F, 0, 0, 0, 0, 26, 420, 0, 0.35F, 0, 0, 0, 0, 0.75F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"ice-vault", 'g', 1.0F, 13.0F, 4.8F, 20.0F, 14.0F, 9.0F, 0, 0.3F, 0, 0, 0, 0, 0.4F, 0, 0.3F, 0, 0, 0.35F, 0, 0, 0, 0, 30, 900, 0, 0.35F, 0, 0, 0, 0, 0.8F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"ice-slot", 'g', 1.0F, 4.6F, 6.4F, 20.0F, 14.0F, 10.0F, 0, 0.3F, 0, 0, 0, 0, 0.8F, 0, 0.3F, 0, 0, 0.1F, 0, 0, 0, 0, 10, 700, 0, 0.35F, 0, 0, 0, 0, 0.8F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"ice-keyhole", 'g', 1.0F, 6.4F, 5.6F, 20.0F, 14.0F, 9.0F, 0, 0.3F, 0, 0, 0, 0, 0.4F, 0, 0.3F, 0, 0, 1.0F, 0, 0, 0, 0, 12, 700, 0, 0.35F, 0, 0, 0, 0, 0.9F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"ice-channel", 'g', 1.0F, 6.6F, 6.0F, 19.0F, 14.0F, 9.0F, 0, 0.3F, 0, 0, 0, 0, 1.0F, 0, 0.3F, 0, 0, 0.25F, 0, 0, 0, 0, 4, 60, 0, 0.35F, 0, 0, 0, 0, 0.7F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"ice-pool", 'g', 1.0F, 9.0F, 9.0F, 18.0F, 14.0F, 12.0F, 0, 0.3F, 0, 0, 0, 0, 0.5F, 0, 0.3F, 0, 0, 0.25F, 0, 0, 0, 0, 18, 500, 0, 0.35F, 0, 0, 0, 0, 0.8F, 1.0F, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"ice-mouth", 'g', 1.0F, 6.0F, 3.8F, 14.0F, 14.0F, 8.5F, 1.0F, 0.3F, 0, 0, 0, 0, 0.6F, 0, 0.3F, 0, 0, 0.2F, 0, 0, 26, 0, 30, 900, 0, 0.35F, 0, 0, 0, 0, 0.8F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"snow-tunnel", 'g', 1.0F, 4.4F, 3.0F, 20.0F, 14.0F, 6.0F, 0, 0.3F, 0, 0, 0, 0, 0.8F, 0, 0.3F, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0.35F, 0, 0, 0, 0, 0.1F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
    {"snow-room", 'g', 1.0F, 6.0F, 3.4F, 11.0F, 14.0F, 6.0F, 0, 0.3F, 0, 0, 0, 0, 0.2F, 0, 0.3F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.35F, 0, 0, 0, 0, 0.05F, 0, 0, 0, 0x6B6D71, 0x999B9F, 0x575A5F, 0x898B8F, 0x2A2B30, 0x868582, 0x808488},
};
} // namespace
std::vector<std::string> hollow_names() { std::vector<std::string> out; for (const HollowStyle& s : K) out.emplace_back(s.name); return out; }
bool is_hollow(const std::string& name) { return std::any_of(std::begin(K), std::end(K), [&](const HollowStyle& s) { return name == s.name; }); }

bool Hollow::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    const auto it = std::find_if(std::begin(K), std::end(K), [&](const HollowStyle& s) { return name == s.name; });
    if (it == std::end(K)) { set_error(error, "no cave is called '" + name + "'"); return false; }
    const HollowStyle& s = *it; style_ = it; film_ = film; Dials& d = d_;
    salt_ = (seed * 877U + 67U) & 0xFFFFFU; for (const char c : name) salt_ = (salt_ * 31U + static_cast<std::uint32_t>(c)) & 0xFFFFFU;
    d.width = s.width; d.tall = s.tall; d.deep = s.deep; d.cliff = s.cliff; d.hill = s.hill; d.sill = s.sill; d.lean = s.lean; d.holes = s.holes; d.doors = s.doors; d.rift = s.rift; d.skylight = s.skylight; d.bend = s.bend; d.heap = s.heap;
    d.smooth = s.smooth; d.ledges = s.ledges; d.pits = s.pits; d.ribs = s.ribs; d.bands = s.bands; d.scallops = s.scallops; d.fringe = s.fringe; d.clumps = s.clumps; d.boulders = s.boulders; d.rubble = s.rubble;
    d.streaks = s.streaks; d.white = s.white; d.stain = s.stain; d.soot = s.soot; d.dust = s.dust; d.crusts = s.crusts; d.wet = s.wet; d.stream = s.stream; d.beams = s.beams; d.blades = s.blades;
    d.rock = hex(s.rock); d.rock2 = hex(s.rock2); d.inner = hex(s.inner); d.inner2 = hex(s.inner2); d.streak = hex(s.streak); d.dirt = hex(s.dirt); d.crust = hex(s.crust); d.water = hex(0xB4D8CEU); d.crystal = hex(0xF1F3F4U);
    const IceStyle* const ice = ice_style(name); if (ice != nullptr) { d.crack = ice->crack; d.exit = ice->exit; d.roof = ice->roof; d.thin = ice->thin; d.cups = ice->cups; d.cupSize = ice->cupSize; d.sag = ice->sag; d.bubbles = ice->bubbles; d.ash = ice->ash; d.cracks = ice->cracks; d.scratches = ice->scratches; d.fractures = ice->fractures; d.inclusions = ice->inclusions; d.frosted = ice->frosted; d.snow = ice->snow; d.frozen = ice->frozen; d.chunks = ice->chunks; d.clear = ice->clear; d.ice = hex(ice->color); if (s.sill > 0.0F) d.glow = 4.5F; d.water = hex(0x9FC4C8U); }
    struct Number { const char* name; float* value; float low, high; };
    const Number numbers[] = {{"size", &d.size, 0.05F, 10}, {"detail", &d.detail, 0.1F, 2}, {"width", &d.width, 1, 200}, {"tall", &d.tall, 0.6F, 100}, {"deep", &d.deep, 1, 300}, {"cliff", &d.cliff, 2, 300}, {"hill", &d.hill, 1, 150}, {"sill", &d.sill, 0, 10}, {"lean", &d.lean, -0.5F, 1},
        {"holes", &d.holes, 0, 60}, {"doors", &d.doors, 0, 12}, {"rift", &d.rift, 0, 2}, {"skylight", &d.skylight, 0, 3}, {"bend", &d.bend, -3, 3}, {"heap", &d.heap, 0, 2},
        {"rough", &d.rough, 0, 2.5F}, {"smooth", &d.smooth, 0.02F, 2}, {"ledges", &d.ledges, 0, 2}, {"pits", &d.pits, 0, 2}, {"ribs", &d.ribs, 0, 3}, {"bands", &d.bands, 0, 3}, {"scallops", &d.scallops, 0, 3},
        {"fringe", &d.fringe, 0, 200}, {"clumps", &d.clumps, 0, 4000}, {"clump_size", &d.clumpSize, 0.2F, 4}, {"boulders", &d.boulders, 0, 400}, {"rubble", &d.rubble, 0, 8000}, {"rubble_size", &d.rubbleSize, 0.2F, 4},
        {"streaks", &d.streaks, 0, 1.5F}, {"white", &d.white, 0, 1.5F}, {"stain", &d.stain, 0, 1}, {"soot", &d.soot, 0, 1}, {"dust", &d.dust, 0, 1}, {"crusts", &d.crusts, 0, 1}, {"wet", &d.wet, 0, 1}, {"glow", &d.glow, 0, 3}, {"solid", &d.solid, 0, 100},
        {"stream", &d.stream, 0, 3}, {"murk", &d.murk, 0, 1}, {"ripples", &d.ripples, 0, 1}, {"beams", &d.beams, 0, 200}, {"beam_size", &d.beamSize, 0.1F, 4}, {"blades", &d.blades, 0, 2000}, {"blade_size", &d.bladeSize, 0.1F, 4}, {"milk", &d.milk, 0, 1}, {"notches", &d.notches, 0, 1}, {"spread", &d.spread, 0, 2}};
    if (settings.contains("rock")) { d.fringe = 0.0F; d.clumps = 0.0F; d.streaks *= 0.45F; d.white *= 0.4F; } // those belong to limestone
    for (const Number& n : numbers) if (!take_number(settings, n.name, *n.value, n.low, n.high, error)) return false;
    const Number frozen[] = {{"crack", &d.crack, 0, 1}, {"exit", &d.exit, 0.1F, 1.6F}, {"roof", &d.roof, 0.1F, 60}, {"thin", &d.thin, 0, 1}, {"cups", &d.cups, 0, 2.5F}, {"cup_size", &d.cupSize, 0.25F, 5}, {"sag", &d.sag, 0, 2.5F}, {"bubbles", &d.bubbles, 0, 1}, {"ash", &d.ash, 0, 1}, {"cracks", &d.cracks, 0, 1}, {"scratches", &d.scratches, 0, 1}, {"fractures", &d.fractures, 0, 1}, {"inclusions", &d.inclusions, 0, 1}, {"frosted", &d.frosted, 0, 1}, {"snow", &d.snow, 0, 1}, {"frozen", &d.frozen, 0, 1}, {"icicles", &d.fringe, 0, 200}, {"flutes", &d.ribs, 0, 3}, {"chunks", &d.chunks, 0, 60}, {"clear", &d.clear, 0.05F, 1}};
    if (!take_drip_dials(d.drops, std::max(d.wet, 0.4F), [&](const char* n, float& v, float low, float high) { return take_number(settings, n, v, low, high, error); })) return false;
    if (ice != nullptr) for (const Number& n : frozen) if (!take_number(settings, n.name, *n.value, n.low, n.high, error)) return false;
    if (ice != nullptr && !take_color(settings, "ice_color", d.ice, error)) return false;
    struct Tint { const char* name; Float3* value; };
    std::map<std::string, std::string> theirs; for (auto q = settings.begin(); q != settings.end();) { if ((settings.contains("rock") && q->first.starts_with("rock_")) || (settings.contains("ore") && q->first.starts_with("ore_")) || (settings.contains("stone") && q->first.starts_with("stone_"))) { theirs.insert(*q); q = settings.erase(q); } else ++q; }
    const Tint tints[] = {{"rock_color", &d.rock}, {"rock_color2", &d.rock2}, {"inner_color", &d.inner}, {"inner_color2", &d.inner2}, {"streak_color", &d.streak}, {"dirt_color", &d.dirt}, {"crust_color", &d.crust}, {"water_color", &d.water}, {"crystal_color", &d.crystal}};
    for (const Tint& t : tints) if (!take_color(settings, t.name, *t.value, error)) return false;
    if (d.stream > 0.0F && s.form != 'c' && s.form != 'g') { set_error(error, "only the cavern and caves in ice have a stream"); return false; }
    if ((d.beams > 0.0F || d.blades > 0.0F) && s.form != 's') { set_error(error, "only the selenite room has beams and blades"); return false; }

    const Number drips[] = {{"straws", &d.straws, 0, 4000}, {"stalactites", &d.stalactites, 0, 1500}, {"stalagmites", &d.stalagmites, 0, 400}, {"columns", &d.columns, 0, 40}, {"draperies", &d.draperies, 0, 200}, {"drip_size", &d.dripSize, 0.2F, 4}};
    d.drip = hex(0xD4BC92U); d.drip2 = hex(0xEBDDC2U); std::map<std::string, std::string> own; if (ice == nullptr) {
        for (const Number& n : drips) if (!take_number(settings, n.name, *n.value, n.low, n.high, error)) return false;
        if (!take_color(settings, "drip_color", d.drip, error) || !take_color(settings, "drip_color2", d.drip2, error)) return false;
    }
    for (const char* k : {"rock", "ore", "stone", "pocket", "pocket_x", "pocket_y", "lining", "quartz", "crystals", "crystal_size", "smoke", "clarity", "crystal_stain", "crystal_damage", "scattered", "rind", "vein_dip"}) if (const auto q = settings.find(k); q != settings.end()) { own.insert(*q); settings.erase(q); }
    if (ice != nullptr && !own.empty()) { set_error(error, "ice has no '" + own.begin()->first + "'"); return false; }

    // From here on lengths are in units
    unit_ = s.unit; scale_ = std::pow(unit_, 0.7F); const float per = 1.0F / unit_; d.width *= per; d.tall *= per; d.deep *= per; d.cliff *= per; d.hill *= per; d.sill *= per; d.solid *= per;
    d.cliff = std::max(d.cliff, d.width + 2.0F); d.hill = std::max(d.hill, d.sill + d.tall + 0.8F);
    Rolls r{salt_ + 5U}; const float w = d.width, t = d.tall, deep = d.deep;
    switch (s.form) {
    case 'm': {
        low_ = {-0.5F * d.cliff - 0.7F, -0.5F, -(1.1F * deep + 3.4F)}; high_ = {0.5F * d.cliff + 0.7F, d.hill + 0.45F * (1.1F * deep + 3.4F) + 1.6F, 7.5F};
        const bool wide = w > 2.6F * t; voids_.push_back({{0, d.sill + 0.36F * t, -0.20F * deep}, {0.48F * w, 0.56F * t, 0.80F * deep}, 0.0F});
        for (int i = 0; i < 4; ++i) { const float side = i % 2 == 0 ? 1.0F : -1.0F, high = i < 2 ? r(0.45F, 0.66F) : r(0.22F, 0.36F), k = i < 2 ? r(0.10F, 0.24F) : r(0.28F, 0.38F); voids_.push_back({{side * k * w, d.sill + high * t, r(-0.10F, 0.10F)}, {r(0.17F, 0.27F) * w, r(0.26F, 0.42F) * t, r(0.30F, 0.60F) * deep}, r(-0.3F, 0.3F)}); }
        if (!wide) voids_.push_back({{0.10F * w, d.sill + 0.30F * t, -0.72F * deep}, {0.34F * w, 0.44F * t, 0.42F * deep}, 0.25F}); // goes on, lower
        for (int i = 0; i < static_cast<int>(d.doors); ++i) { // dark ways on in the wall at the back
            const float x = (d.doors < 1.5F ? 0.22F : -0.62F + 1.24F * (static_cast<float>(i) + 0.5F) / d.doors + r(-0.06F, 0.06F)) * 0.5F * w, back = -0.20F * deep - 0.80F * deep * std::sqrt(std::max(0.05F, 1.0F - std::pow(2.0F * x / w, 2.0F)));
            const float high = std::min(0.34F * t, 0.95F) * r(0.8F, 1.25F); voids_.push_back({{x, ground(x, back) + 0.62F * high, back - 0.55F}, {r(0.36F, 0.62F) * std::max(0.8F, high), high, 1.7F}, r(-0.25F, 0.25F)});
        }
        for (int i = 0, tries = 0; i < static_cast<int>(d.holes) && tries < 900; ++tries) { // smooth holes round the mouth, or alcoves along the foot of a shelter
            Void v; const float k = std::pow(r(), 1.7F), size = std::lerp(0.16F, 0.95F, k) * std::min(1.0F, 0.26F * t);
            if (wide) { const float x = (static_cast<float>(i) + 0.5F) / d.holes * 2.0F - 1.0F + r(-0.08F, 0.08F), back = -0.20F * deep - 0.80F * deep * std::sqrt(std::max(0.0F, 1.0F - 0.92F * x * x)); v.c = {0.5F * w * x, d.sill + r(0.45F, 0.8F), back - 0.10F}; v.r = {r(0.6F, 1.05F), r(0.7F, 1.25F), r(0.8F, 1.4F)}; }
            else {
                v.c = {r(-0.44F, 0.44F) * d.cliff, r(0.10F, 1.25F) * (d.sill + t), 0}; v.r = {size * r(0.7F, 1.15F), size * r(0.8F, 2.1F), size * r(0.9F, 1.5F)}; v.c.y = std::max(v.c.y, 0.75F * v.r.y + 0.1F);
                const float dx = std::abs(v.c.x - voids_[0].c.x) / (0.50F * w + v.r.x + 0.16F), dy = std::abs(v.c.y - voids_[0].c.y) / (0.60F * t + v.r.y + 0.16F); if (dx * dx + dy * dy < 1.0F) continue;
                bool apart = true; for (std::size_t j = voids_.size(); j-- > 5U;) { const float ax = (v.c.x - voids_[j].c.x) / (v.r.x + voids_[j].r.x + 0.10F), ay = (v.c.y - voids_[j].c.y) / (v.r.y + voids_[j].r.y + 0.10F); apart = apart && (voids_[j].c.z < -0.5F * deep || ax * ax + ay * ay > 1.0F); } if (!apart) continue;
                v.c.z = -d.lean * v.c.y - 0.25F * v.r.z;
            }
            v.turn = r(-0.35F, 0.35F); voids_.push_back(v); ++i;
        }
        break;
    }
    case 'g':
        d.cliff = s.sill > 0.0F ? d.width + 11.0F : d.width + 3.0F; low_ = {-0.5F * d.cliff - std::abs(d.bend) * 1.6F, -0.8F, -0.5F * deep - (s.sill > 0.0F ? 5.5F : 2.6F)}; high_ = {-low_.x, s.sill > 0.0F ? d.hill + 1.6F : (d.crack > 0.3F ? 1.42F : 1.22F) * t + 1.3F, 0.42F * deep + 1.0F};
        voids_.push_back({{0, 0.4F * t, 0}, {0.5F * w, 0.6F * t, 0.4F * deep}, 0.0F});
        break;
    case 't':
        low_ = {-0.5F * w - 2.6F - std::abs(d.bend) * 2.2F, -0.6F, -0.62F * deep}; high_ = {-low_.x, t + 2.2F, 0.42F * deep};
        break;
    case 'c':
        low_ = {-0.62F * w, -0.8F, -0.72F * deep}; high_ = {0.80F * w, 1.25F * t, 0.40F * deep};
        voids_.push_back({{0, 0.28F * t, -0.08F * deep}, {0.50F * w, 0.72F * t, 0.44F * deep}, 0.0F}); voids_.push_back({{-0.16F * w, 0.25F * t, -0.34F * deep}, {0.34F * w, 0.62F * t, 0.30F * deep}, 0.2F});
        if (d.skylight > 0.0F) voids_.push_back({{0.52F * w, 0.42F * t, -0.52F * deep}, {0.34F * w * d.skylight, 0.46F * t * std::sqrt(d.skylight), 0.34F * deep}, 0.75F}); // the way out, behind a corner
        break;
    default:
        low_ = {-0.62F * w, -0.8F, -0.62F * deep}; high_ = {0.62F * w, 1.2F * t, 0.40F * deep}; voids_.push_back({{0, 0.36F * t, 0}, {0.52F * w, 0.66F * t, 0.55F * deep}, 0.0F}); voids_.push_back({{0, 0.36F * t, 0.5F * deep}, {0.46F * w, 0.60F * t, 0.45F * deep}, 0.0F}); // open towards the viewer
        break;
    }
    for (auto& q : theirs) own.insert(q); if (!own.empty() && !bring(own, settings, seed, error)) return false;
    hang_fringe(r);
    const float widest = std::max({high_.x - low_.x, high_.y - low_.y, high_.z - low_.z});
    light_ = std::make_shared<RoomLight>(low_, high_, std::max(0.10F, widest / 150.0F) / std::clamp(d.detail, 0.25F, 1.0F), [&](Float3 p) { return air(p); }, d.glow * (s.form == 't' ? 3.6F : s.form == 'c' ? 1.8F : s.form == 's' ? 3.0F : 1.7F), s.form == 't' ? 0.42F : s.form == 'g' ? 0.45F : 0.66F, s.form != 'g' ? std::function<float(Float3, Float3)>{} : [&](Float3 p, Float3 n) { if (n.y > 0.5F) return 0.0F; const Paint c = paint_ice(p, n, 0.0F); return 12.0F * (0.2F * c.color.x + 0.5F * c.color.y + 0.3F * c.color.z) * soft(0.0F, 0.02F, c.ice); });
    if (lode_) find_ore();
    drop_stones(r); grow_beams(r); if (d.straws + d.stalactites + d.stalagmites + d.columns + d.draperies >= 1.0F) { Rolls wet{salt_ + 801U}; drip(wet); }
    for (int i = 0, tries = 0; i < static_cast<int>(d.clumps) && tries < static_cast<int>(d.clumps) * 12; ++tries) { // coral that spray grows on roof and walls
        const Void& v = voids_[0]; Float3 at, n; const Float3 from{v.c.x + r(-0.6F, 0.6F) * v.r.x, v.c.y, v.c.z + r(-0.4F, 0.7F) * v.r.z}; if (!throw_ray(r, from, {r(-1, 1), r(-0.1F, 1.0F), r(-1.0F, 0.5F)}, at, n) || n.y > 0.35F || quick_clouds3(at * 0.9F, salt_ + 71U) < 0.46F) continue;
        clumps_.push_back({at, n, d.clumpSize * (0.035F + 0.085F * std::pow(r(), 2.0F)), static_cast<std::uint32_t>(r() * 4.0e9F)}); ++i;
    }
    return true;
}

// ---- The field -----------------------------------------------------------------------------------------------------
bool Hollow::cliff() const noexcept { return style_->form == 'm'; }
float Hollow::middle(float z) const noexcept {
    if (style_->form == 'c') return 0.10F * d_.width + 0.9F * std::sin(0.55F * z + 0.6F) + 1.4F * (quick3({0.22F * z, 3.0F, 1.0F}, salt_ + 21U) - 0.5F) - 0.05F * z;
    if (style_->form == 'g') return d_.bend * 1.7F * (std::sin(0.26F * z + 0.4F) - std::sin(0.4F)) + 0.8F * (quick3({0.30F * z, 5.0F, 1.0F}, salt_ + 21U) - 0.5F);
    return d_.bend * (1.5F * std::sin(0.16F * z + 0.5F) - 0.72F) + 0.5F * (quick3({0.35F * z, 5.0F, 1.0F}, salt_ + 21U) - 0.5F);
}
float Hollow::ground(float x, float z) const noexcept {
    const float big = quick_clouds3({0.55F * x, 1.0F, 0.55F * z}, salt_ + 31U) - 0.5F, mid = quick_clouds3({1.9F * x, 2.0F, 1.9F * z}, salt_ + 33U) - 0.5F, fine = quick3({7.0F * x, 3.0F, 7.0F * z}, salt_ + 35U) - 0.5F;
    switch (style_->form) {
    case 'm': {
        const float apron = 1.0F + 2.4F * quick3({0.5F * x, 9.0F, 0.0F}, salt_ + 37U), inside_ = soft(0.2F + apron, 0.15F, z); // the sill runs out in front
        float g = d_.sill * inside_ + 0.05F * std::max(0.0F, -z) + d_.rough * ((0.24F + 0.45F * d_.sill) * big + 0.16F * mid + 0.025F * fine) + 0.16F;
        const float edge = std::max(soft(high_.z - 2.6F, high_.z - 0.8F, z), soft(0.5F * d_.cliff - 1.2F, 0.5F * d_.cliff + 0.4F, std::abs(x)) * soft(0.0F, 0.6F, z)); return std::lerp(g, -0.35F, edge);
    }
    case 't': {
        const float off = (x - middle(z)) / (0.5F * d_.width), zs = -0.10F * d_.deep, dx = (x - middle(zs)) / (0.62F * d_.width), dz = (z - zs) / (0.17F * d_.deep), q = std::sqrt(dx * dx + dz * dz) + 0.35F * big;
        return 0.15F + d_.rough * (0.55F * big + 0.30F * mid + 0.05F * fine) + 0.30F * off * off + (d_.skylight > 0.0F ? 0.42F * d_.heap * d_.tall * std::pow(soft(1.0F, 0.0F, q), 0.8F) : 0.0F);
    }
    case 'g': {
        const float off = std::abs(x - middle(z)), side = off / (0.5F * d_.width), bank = 0.30F * d_.width * (0.75F + 0.5F * quick3({0.45F * z, 7.0F, 2.0F}, salt_ + 39U)); float g = 0.42F + d_.rough * (0.50F * big + 0.28F * mid + 0.05F * fine) * (d_.snow > 0.9F ? 0.55F : 1.0F) + 0.45F * d_.heap * std::min(side, 2.0F) * std::min(side, 2.0F);
        if (d_.frozen > 0.0F) g = std::lerp(g, 0.34F + 0.05F * mid + 0.03F * std::sin(1.7F * z + 4.0F * mid), frost(x, z));
        return d_.stream > 0.0F ? std::lerp(g, -0.22F * d_.stream + 0.08F * mid + 0.02F * fine, soft(bank + 0.7F, bank * 0.55F, std::abs(x - middle(z) + 0.18F * d_.width))) : g;
    }
    case 'c': {
        const float off = x - middle(z), far = std::abs(off), bank = 0.55F + 1.0F * quick3({0.5F * z, 7.0F, 2.0F}, salt_ + 39U), wall = std::abs(x) / (0.5F * d_.width);
        const float bars = 0.22F * soft(0.46F, 0.62F, quick_clouds3({0.9F * x, 4.0F, 0.55F * z}, salt_ + 41U)), ripple = 0.014F * soft(0.40F, 0.65F, quick3({0.8F * x, 8.0F, 0.8F * z}, salt_ + 45U)) * std::sin(19.0F * x + 6.0F * z + 22.0F * quick_clouds3({0.7F * x, 6.0F, 0.7F * z}, salt_ + 43U));
        const float bed = -0.16F * d_.stream + bars + ripple + 0.05F * mid, land = 0.10F + 0.35F * d_.rough * (big + 0.45F * mid) + 0.03F * fine + d_.heap * (0.42F * d_.tall * std::pow(soft(0.35F, 1.05F, wall + 0.5F * big), 1.3F) + 0.10F * std::max(0.0F, far - bank));
        return std::lerp(land, bed, d_.stream > 0.0F ? soft(bank + 0.55F, bank * 0.75F, far) : 0.0F);
    }
    default: return d_.rough * (0.7F * big + 0.35F * mid + 0.05F * fine) + 0.5F * std::pow(std::abs(x) / (0.5F * d_.width), 3.0F);
    }
}
float Hollow::hole(Float3 p) const noexcept {
    const float bow = 0.85F * d_.rough; const Float3 q{p.x + bow * (quick3(p * 0.55F, salt_ + 51U) - 0.5F), p.y + 0.7F * bow * (quick3(p * 0.55F, salt_ + 53U) - 0.5F), p.z + bow * (quick3(p * 0.55F, salt_ + 55U) - 0.5F)};
    if (style_->form == 'g') return ice_hole(p, q);
    if (style_->form == 't') { // a vault along a bent line, flat below; its roof is gone in one place
        const float x = (q.x - middle(p.z)) / (0.5F * d_.width), y = (q.y - 0.36F * d_.tall) / (0.64F * d_.tall), k = std::sqrt(x * x + y * y), g = std::sqrt(4.0F * x * x / (d_.width * d_.width) + y * y / (0.41F * d_.tall * d_.tall)); float v = k > 1.0e-3F ? k * (k - 1.0F) / std::max(g, 1.0e-3F) : -0.5F * d_.tall;
        v = round_max(v, std::abs(p.z + 0.10F * d_.deep) - 0.46F * d_.deep, 1.5F);
        if (d_.skylight > 0.0F) {
            const float zs = -0.10F * d_.deep, turn = std::atan2(p.z - zs, p.x - middle(zs)), ragged = 0.75F + 0.55F * quick3({1.6F * std::cos(turn), 1.6F * std::sin(turn), 0.25F * std::floor(1.4F * p.y + 0.9F * quick3(p * 0.5F, salt_ + 58U))}, salt_ + 57U), wide = 0.40F * d_.width * d_.skylight * ragged * (1.0F + 0.10F * std::max(0.0F, p.y - d_.tall)), dx = p.x - middle(zs), dz = (p.z - zs) / 1.25F;
            v = round_min(v, std::max(std::sqrt(dx * dx + dz * dz) - wide, 0.6F * d_.tall - p.y), 0.10F);
        }
        return v;
    }
    float all = 99.0F; bool first = true;
    for (const Void& v : voids_) {
        const Float3 m = q - v.c; const float c = std::cos(v.turn), s = std::sin(v.turn), x = (c * m.x - s * m.z) / v.r.x, y = m.y / v.r.y, z = (s * m.x + c * m.z) / v.r.z, k = std::sqrt(x * x + y * y + z * z);
        const float g = std::sqrt(x * x / (v.r.x * v.r.x) + y * y / (v.r.y * v.r.y) + z * z / (v.r.z * v.r.z)), d = k > 1.0e-3F ? k * (k - 1.0F) / std::max(g, 1.0e-3F) : -std::min({v.r.x, v.r.y, v.r.z}); all = first ? d : round_min(all, d, 0.28F); first = false;
    }
    if (d_.rift > 0.0F) { // a crack that water opened in the roof, widest where it meets the room
        const Void& v = voids_[0]; const float x = p.x - 0.10F * d_.width - 0.5F * (quick3({0.5F * p.z, 0.6F * p.y, 1.0F}, salt_ + 59U) - 0.5F), up = p.y - (v.c.y + 0.55F * v.r.y), half = d_.rift * (0.42F * soft(1.9F, -0.4F, up) + 0.05F); all = round_min(all, std::max({std::abs(x) - half, up - 1.7F, -up - 1.2F, p.z + 0.4F, -p.z - 0.85F * d_.deep}) * 0.8F, 0.75F);
    }
    return all;
}
float Hollow::face(Float3 p) const noexcept {
    const float end = std::min(1.0F, 2.0F * std::abs(p.x) / d_.cliff), top = d_.hill * (1.0F - 0.50F * end * end * end) + 3.4F * (quick_clouds3({0.30F * p.x, 1.0F, 0.30F * p.z}, salt_ + 61U) - 0.5F), out = 1.5F * d_.rough * (quick_clouds3({0.26F * p.x, 0.26F * p.y, 7.0F}, salt_ + 63U) - 0.5F) - d_.lean * std::max(p.y, 0.0F);
    float f = round_max((p.z - out) / std::sqrt(1.0F + d_.lean * d_.lean), p.y - top - 0.45F * std::max(0.0F, -p.z), 2.6F); f = round_max(f, std::abs(p.x) - 0.5F * d_.cliff, 1.5F); return std::max(f, low_.z + 0.3F - p.z);
}
float Hollow::weathered(Float3 p) const noexcept {
    // Beds that stand out by different amounts, with a notch under each; runnels; hollows; and holes that go deep
    const float y = 1.25F * (p.y + 0.07F * p.x + 0.35F * (quick3(p * 0.6F, salt_ + 81U) - 0.5F)) + 0.9F * quick3({0.0F, 0.7F * p.y, 0.0F}, salt_ + 82U); const int bed = floor_int(y); const float in = y - static_cast<float>(bed), step = std::lerp(hash(salt_ + 83U, bed), hash(salt_ + 83U, bed + 1), soft(0.80F, 1.0F, in)), notch = soft(0.09F, 0.0F, std::min(in, 1.0F - in)) * (hash(salt_ + 85U, bed) < 0.6F ? 1.0F : 0.2F);
    const float worn_ = soft(0.30F, 0.62F, quick_clouds3(p * 0.7F, salt_ + 86U)); float out = d_.ledges * worn_ * (0.34F * (step - 0.5F) - 0.10F * notch);
    out += d_.rough * (0.50F * (quick_clouds3(p * 0.85F, salt_ + 87U) - 0.5F) + 0.17F * (quick_clouds3(p * 2.9F, salt_ + 89U) - 0.5F) + 0.05F * (quick3(p * 11.0F, salt_ + 90U) - 0.5F));
    out += d_.ribs * 0.13F * soft(0.45F, 0.62F, quick_clouds3({0.5F * p.x, 0.35F * p.y, 0.5F * p.z}, salt_ + 91U)) * (crest(quick3({2.6F * p.x + 0.5F * quick3(p * 1.3F, salt_ + 92U), 0.28F * p.y, 1.2F * p.z}, salt_ + 93U)) - 0.4F);
    const float pit = quick3(p * 3.4F, salt_ + 95U), deep = quick3({1.5F * p.x, 2.2F * p.y, 1.5F * p.z}, salt_ + 97U); out -= d_.pits * (0.10F * soft(0.66F, 0.80F, pit) + 0.34F * soft(0.80F, 0.88F, deep) + 0.030F * soft(0.60F, 0.78F, quick3(p * 8.0F, salt_ + 98U)));
    return out;
}
float Hollow::worn(Float3 p) const noexcept {
    if (style_->form == 'g') return ice_worn(p);
    if (style_->form == 't') { // glaze that ran down and set, benches from times when the lava stood lower, and places where the lining fell off
        const float run = crest(quick3({2.4F * p.x + 0.3F * p.y, 0.30F * p.y, 2.4F * p.z}, salt_ + 101U)), thin = crest(quick3({7.5F * p.x, 0.8F * p.y, 7.5F * p.z}, salt_ + 102U)), low = soft(0.75F * d_.tall, 0.15F * d_.tall, p.y);
        const float line = p.y * 2.1F + 0.5F * quick3(p * 0.5F, salt_ + 103U), bench = line - std::floor(line), fell = soft(0.565F, 0.590F, quick_clouds3(p * 0.85F, salt_ + 104U)), y = 1.5F * p.y + 1.6F * quick3(p * 0.6F, salt_ + 105U); const int bed = floor_int(y); const float x = 1.4F * (p.x + p.z) + 5.0F * hash(salt_ + 106U, bed) + 0.7F * quick3(p * 1.7F, salt_ + 107U), block = hash(salt_ + 108U + static_cast<std::uint32_t>(bed + 50) * 7U, floor_int(x));
        const float lining = d_.ribs * low * (0.17F * (run - 0.5F) + 0.050F * (thin - 0.5F)) + d_.bands * 0.09F * low * (soft(0.0F, 0.7F, bench) - soft(0.80F, 1.0F, bench)) * soft(0.40F, 0.60F, quick_clouds3(p * 0.4F, salt_ + 112U)), broken = -0.16F - 0.24F * (block - 0.5F) - 0.05F * soft(0.08F, 0.0F, std::min(y - static_cast<float>(bed), x - std::floor(x)));
        return d_.rough * (0.55F * (quick_clouds3(p * 0.7F, salt_ + 109U) - 0.5F) + 0.13F * (quick_clouds3(p * 3.0F, salt_ + 110U) - 0.5F) + 0.04F * (quick3(p * 12.0F, salt_ + 111U) - 0.5F)) + std::lerp(lining, broken * std::max(d_.ledges, 0.2F), fell);
    }
    const float ring = kTurn * (1.15F * p.z + 0.35F * p.y + 2.2F * quick3(p * 0.45F, salt_ + 113U)); // hollows one behind the other, as eddies cut them
    float out = d_.bands * 0.075F * (std::sin(ring) + 0.35F * std::sin(2.7F * ring + 1.0F)) * soft(0.35F, 0.65F, quick_clouds3(p * 0.6F, salt_ + 114U)) + d_.rough * (0.34F * (quick_clouds3(p * 0.9F, salt_ + 115U) - 0.5F) + 0.045F * (quick_clouds3(p * 5.0F, salt_ + 117U) - 0.5F));
    if (d_.scallops > 0.0F) out += d_.scallops * 0.085F * (crest(quick3({2.1F * p.x, 2.9F * p.y, 2.1F * p.z}, salt_ + 119U)) * 0.9F + 0.6F * crest(quick3(p * 4.7F, salt_ + 121U)) - 0.8F);
    if (d_.pits > 0.0F) out -= d_.pits * 0.22F * soft(0.78F, 0.87F, quick3(p * 1.9F, salt_ + 123U));
    if (!cliff()) { // halls keep the marks of their beds and of the water that ran down the walls
        const float y = 1.1F * (p.y + 0.12F * p.x) + 0.8F * quick3(p * 0.45F, salt_ + 125U); const int bed = floor_int(y); const float in = y - static_cast<float>(bed); out += d_.ledges * 0.55F * (std::lerp(hash(salt_ + 127U, bed), hash(salt_ + 127U, bed + 1), soft(0.86F, 1.0F, in)) - 0.5F);
        out += d_.ribs * (0.42F * (crest(quick3({1.5F * p.x + 0.35F * p.y, 0.16F * p.y, 1.5F * p.z}, salt_ + 129U)) - 0.5F) + 0.12F * (crest(quick3({5.2F * p.x, 0.5F * p.y, 5.2F * p.z}, salt_ + 131U)) - 0.5F)) * soft(0.2F, 0.6F, quick_clouds3(p * 0.35F, salt_ + 133U));
    }
    return out;
}
Hollow::Place Hollow::place(Float3 p) const noexcept {
    Place o; const float floor_ = ground(p.x, p.z); o.hole = hole(p); constexpr float kNear = 1.2F; // farther away the fine shape makes no difference
    float walls; if (rock_) { const float hole_ = o.hole; walls = rocky(p, smooth(p, hole_, o.face)); if (!cliff()) o.face = -99.0F; }
    else { if (std::abs(o.hole) < kNear) o.hole += worn(p); walls = -o.hole; }
    if (rock_) {} else if (cliff()) { o.face = face(p); if (std::abs(o.face) < kNear && o.hole > -kNear) o.face -= weathered(p) * soft(-0.7F, 2.3F, o.hole + 1.2F * (quick3(p * 0.7F, salt_ + 99U) - 0.5F)) + 0.10F * d_.ribs * soft(2.3F, 0.2F, o.hole) * (crest(quick3({1.9F * p.x + 0.7F * quick3(p * 0.8F, salt_ + 92U), 0.22F * p.y, 0.9F * p.z}, salt_ + 94U)) - 0.5F); walls = round_max(o.face, walls, d_.smooth); } else o.face = -99.0F;
    if (lode_ && std::abs(walls) < 0.4F) { const Float3 q = in_lode(p); if (const float edge = lode_->vein(q); edge < 0.0F) walls -= lode_->lift(q, edge) / scale_; }
    if (pocket_ && pocket_->open()) walls = std::max(walls, -pocket_->hollow(in_pocket(p)) / scale_);
    if (!fringe_.empty() && p.x > fringeLow_.x && p.y > fringeLow_.y && p.z > fringeLow_.z && p.x < fringeHigh_.x && p.y < fringeHigh_.y && p.z < fringeHigh_.z) for (const Finger& f : fringe_) {
        const float dx = p.x - f.at.x, dz = p.z - f.at.z, far = dx * dx + dz * dz; if (far > 0.36F) continue; const float t = std::clamp((f.at.y - p.y) / f.l, 0.0F, 1.0F), bend = 0.10F * (quick3({0.0F, 3.0F * p.y, 1.0F}, f.code & 0xFFFFU) - 0.5F), wide = f.r * std::pow(1.0F - t, 0.6F) * (0.7F + 0.6F * quick3({1.0F, 5.0F * p.y, 0.0F}, f.code & 0xFFFFU)), under = std::max(f.at.y - f.l - p.y, 0.0F), side = std::sqrt((dx + bend) * (dx + bend) + (dz * 1.5F) * (dz * 1.5F)) - wide; walls = round_min(walls, std::sqrt(std::max(side, 0.0F) * std::max(side, 0.0F) + under * under) + std::min(side, 0.0F), 0.07F);
    }
    o.air = round_min(walls, (p.y - floor_) * 0.85F, style_->form == 't' || style_->form == 'g' ? 0.12F : cliff() ? 0.35F : 0.5F); return o;
}
Float3 Hollow::slope(Float3 p, float e) const noexcept { return unit3({air({p.x + e, p.y, p.z}) - air({p.x - e, p.y, p.z}), air({p.x, p.y + e, p.z}) - air({p.x, p.y - e, p.z}), air({p.x, p.y, p.z + e}) - air({p.x, p.y, p.z - e})}); }
PlantLit Hollow::light(Float3 p, Float3 n) const {
    p = p * (1.0F / (unit_ * d_.size)); const Float3 wide = light_->slope(p); const float in = air(p); if (in < 0.03F) p = p + wide * (0.03F - in); // cubes reach a little into the smooth rock and out of it
    const RoomLight::Seen s = light_->on_wall(p, unit3(n * 0.7F + wide)); PlantLit o{s.all, soft(0.0F, 0.03F, s.open)};
    if (style_->form == 'g') { const Float3 m = unit3(n * 0.35F + slope(p, 0.06F)); const Paint c = paint_ice(p, m, s.open); if (c.ice > 0.0F) { bool stone = false; for (const Stone& q : stones_) { const Float3 off = p - q.at; stone = stone || length3(off) < 1.25F * reach(q, unit3(off)); } if (!stone) { o.ice = true; o.glow = c.color; o.code = ice_code(s.all, c.ice, s); } } if (!o.ice) o.code = byte_of(s.all); }
    return o;
}
PlantInside Hollow::inside(Float3 p) const {
    p = p * (1.0F / (unit_ * d_.size)); const Place at = place(p); const Float3 own = rock_ ? rock_->bare(p * scale_) : mix(d_.rock, d_.rock2, quick_clouds3(p * 2.0F, salt_ + 61U)) * (0.7F + 0.5F * quick3(p * 20.0F, salt_ + 63U));
    if (at.air > 0.0F && drip_ && drip_->grown(p * scale_)) return {drip_->stone(p * scale_), true};
    if (at.air <= 0.0F && lode_ && at.air > -d_.solid && p.y > ground(p.x, p.z) && lode_->vein(in_lode(p)) < 0.0F) return lode_->inside(in_lode(p));
    if (at.air > 0.0F) { for (const Stone& s : stones_) { const Float3 m = p - s.at; const float far = length3(m); if (far < 1.5F * std::max({s.r.x, s.r.y, s.r.z}) && far < reach(s, unit3(m))) return {own, true}; } return {{}, true, false, true}; }
    return at.air < -d_.solid ? PlantInside{{}, true, false, true} : icy() && p.y > ground(p.x, p.z) ? PlantInside{mix(d_.ice, {0.80F, 0.88F, 0.92F}, 0.55F), true, false, false, true} : PlantInside{own, true}; // thick rock stays hollow, to save memory
}

// ---- What other makers bring ---------------------------------------------------------------------------------------
float Hollow::smooth(Float3 p, float hole_, float& face_) const noexcept { if (!cliff()) return -hole_; face_ = face(p); return round_max(face_, -hole_, d_.smooth); }
float Hollow::rocky(Float3 p, float wall) const noexcept { // the blocks of the rock, ground smooth where water ran, rough all over
    const float worn_ = rock_->worn(), stands = rock_->body(p * scale_, wall * scale_) / scale_; if (std::abs(wall) > 1.2F && std::abs(stands) > 0.2F) return stands;
    const float polished = wall + d_.rough * (0.30F * (quick_clouds3(p * 0.9F, salt_ + 115U) - 0.5F) + 0.05F * (quick_clouds3(p * 3.0F, salt_ + 117U) - 0.5F)), rough = d_.rough * std::min(1.0F, 40.0F * rock_->dials().rough + 0.3F) * (0.050F * (quick_clouds3(p * 3.3F, salt_ + 87U) - 0.5F) + 0.022F * (quick3(p * 12.0F, salt_ + 90U) - 0.5F)); return std::lerp(stands, polished, worn_) + rough;
}
bool Hollow::bring(std::map<std::string, std::string>& own, std::map<std::string, std::string>& settings, std::uint32_t seed, std::string* error) {
    const auto pick = [&](const char* key) { std::map<std::string, std::string> out; const std::string with = std::string(key) + "_"; for (auto it = own.begin(); it != own.end();) { if (it->first == key || it->first.starts_with(with)) { out.insert(*it); it = own.erase(it); } else ++it; } return out; };
    const auto leave = [&](const std::map<std::string, std::string>& rest) { for (const auto& q : rest) settings.insert(q); }; // nobody knew them: the caller names them
    if (own.contains("rock")) {
        auto dials = pick("rock"); auto made = std::make_shared<Cliff>(); if (!made->fill(dials, film_, seed, low_ * scale_, high_ * scale_, step(0) * scale_, [this](Float3 p) { p = p * (1.0F / scale_); float f = 0.0F; return smooth(p, hole(p), f) * scale_; }, error)) return false;
        leave(dials); d_.rock = d_.inner = made->dials().hard; d_.rock2 = d_.inner2 = made->dials().hard2; rock_ = std::move(made);
    }
    // Veins and pockets come out where one looks to: in the wall behind the opening
    const float wide = d_.width * scale_, high = (d_.sill + d_.tall) * scale_; const auto seen = [&](float x, float y) { Float3 p{x * d_.width, y * (d_.sill + d_.tall), high_.z}; while (p.z > low_.z && air(p) > 0.0F) p.z -= std::max(0.02F, 0.7F * air(p)); return Float3{0, 0, p.z * scale_}; };
    if (own.contains("ore")) {
        auto dials = pick("ore"); const auto share = [&](const char* key, float usual) { const auto it = dials.find(key); return it == dials.end() ? usual : std::strtof(it->second.c_str(), nullptr); }; const float x = share("ore_x", 0.10F), y = share("ore_y", 0.55F); dials.try_emplace("ore_x", "0.10"); dials.try_emplace("ore_y", "0.55");
        auto made = std::make_shared<Lode>(); if (!made->take(dials, film_, seed, wide, high, error)) return false; leave(dials); lodeAt_ = seen(x, y); made->place([&](Float3 p) { return air((p + lodeAt_) * (1.0F / scale_)) < 0.0F; }); lode_ = std::move(made);
    }
    if (own.contains("stone")) {
        auto dials = pick("stone"); const std::string name = dials.at("stone"); dials.erase("stone"); std::map<std::string, std::string> theirs; for (const auto& [k, v] : dials) theirs.emplace(k.substr(6), v);
        for (std::uint32_t i = 0; i < 3U; ++i) { auto copy = theirs; auto made = std::make_shared<Rock>(); if (!made->grow(name, copy, kindRadius_, -1.0F, 1.0F, 0.0F, film_, seed + 101U * i, error)) return false; if (i == 0U) for (const auto& [k, v] : copy) settings.emplace("stone_" + k, v); kinds_.push_back(std::move(made)); }
    }
    if (!own.empty()) {
        PocketDials look; look.veins = 0.0F; look.width = 0.0F; look.lining = "quartz"; look.size = 0.0F; if (!take_pocket(own, look, error)) return false; if (look.lining == "feldspar") { set_error(error, "a pocket in a cave is lined with quartz or calcite"); return false; }
        look.size *= scale_ / (unit_ * d_.size); // metres of the finished cave
        if (look.size > 0.0F || look.scattered > 0.0F) {
            if (d_.stream > 0.0F || d_.beams + d_.blades > 0.0F) { set_error(error, "a cave with a stream or with beams has no pocket of crystals"); return false; }
            pocketAt_ = seen(look.x, look.y); const Pocket::Solid solid = [&](Float3 p) { return air((p + pocketAt_) * (1.0F / scale_)) < 0.0F; }; auto made = std::make_shared<Pocket>(look, wide, high, salt_, solid); pocket_ = made; made->fill(solid);
        }
    }
    return true;
}
void Hollow::drip(Rolls& r) {
    Cave::Dials k; k.calcite = d_.drip; k.calcite2 = d_.drip2; k.rust = hex(0xA8662CU); k.rock = d_.inner; k.rock2 = d_.inner2; k.stain = 0.10F + 0.12F * std::min(d_.stain, 1.5F); k.white = 0.30F; k.knobs = 0.3F; k.wet = d_.wet; drip_ = std::make_shared<Cave>(); drip_->visit(k, film_, salt_ + 811U, 0.6F * step(0) * scale_);
    const float grand = std::clamp(d_.tall * scale_ / 2.4F, 0.4F, 2.2F) * d_.dripSize, per = 1.0F / scale_; const bool deep = style_->form != 'm';
    // A place on the roof: highest where the rock is highest round it, so that no root hangs free
    struct Root { Float3 at; float room{}; }; const auto roof = [&](float wide, bool lines, Root& out) {
        for (int i = 0; i < 60; ++i) {
            Float3 from; if (style_->form == 't') { const float z = r(-0.52F, 0.30F) * d_.deep; from = {middle(z) + r(-0.36F, 0.36F) * d_.width, 0.45F * d_.tall, z}; } else { const Void& v = voids_[r() < 0.75F || voids_.size() < 2U || !deep ? 0U : 1U]; from = {v.c.x + r(-0.82F, 0.82F) * v.r.x, v.c.y, v.c.z + r(-0.88F, 0.70F) * v.r.z}; }
            if (lines && r() > 0.10F + soft(0.09F, 0.01F, std::abs(quick_clouds3({1.1F * from.x, 7.0F, 1.1F * from.z}, salt_ + 813U) - 0.5F))) continue; // water comes along cracks
            if (air(from) < 0.05F) continue; const auto up = [&](Float3 p) { while (p.y < high_.y && air(p) > 0.0F) p.y += std::max(0.01F, 0.7F * air(p)); return p.y; };
            const float y = up(from); if (y >= high_.y - 0.05F || (style_->form != 't' && y > voids_[0].c.y + 1.15F * voids_[0].r.y + 0.3F)) continue; float most = y, least = y; for (int a = 0; a < 6; ++a) { const float t = kTurn * static_cast<float>(a) / 6.0F, e = 1.6F * wide * per + 0.01F, q = up({from.x + e * std::cos(t), y - 0.25F, from.z + e * std::sin(t)}); most = std::max(most, q); least = std::min(least, q); } if (most - least > 0.22F + 2.0F * wide * per) continue;
            if (cliff() && face({from.x, y, from.z}) > -0.35F) continue; out.at = {from.x, most, from.z}; out.room = least - ground(from.x, from.z); if (out.room < 0.25F) continue; return true;
        } return false; };
    Crowd up, down; std::vector<Root> drops; Root q; const auto count = [](float n) { return static_cast<int>(n); };
    const auto post = [&](Float3 at, float room, char form, float wide, float high) { const Float3 p{at.x, ground(at.x, at.z), at.z}; if (!down.room(p * scale_, wide, 0.8F)) return false; if (air({p.x, p.y + 0.12F, p.z}) < 0.02F) return false; down.add(p * scale_, wide); drip_->stand(p * scale_, form, std::min(high, 0.72F * room * scale_), wide, r); return true; };
    for (int i = 0, tries = 0; i < count(d_.columns) && tries < 40 * count(d_.columns); ++tries) { const float w = grand * r(0.09F, 0.20F); if (!roof(w, false, q) || q.room * scale_ > 26.0F * w || !up.room(q.at * scale_, w, 1.1F)) continue; const Float3 p{q.at.x, ground(q.at.x, q.at.z), q.at.z}; up.add(q.at * scale_, w); down.add(p * scale_, w); drip_->stand(p * scale_, 'C', (q.at.y - p.y) * scale_ + 0.12F + 1.1F * w, w, r); ++i; }
    for (int i = 0, tries = 0; i < count(d_.stalactites) && tries < 30 * count(d_.stalactites); ++tries) {
        const float t = std::pow(r(), 1.8F), w = grand * std::lerp(0.020F, 0.105F, t); if (!roof(w, true, q) || !up.room(q.at * scale_, w, 0.75F)) continue; up.add(q.at * scale_, 0.7F * w); const float l = std::min(grand * std::lerp(0.22F, 1.25F, std::sqrt(t)) * r(0.6F, 1.15F), 0.75F * q.room * scale_); drip_->hang(q.at * scale_, 'h', l, w, r); if (t > 0.2F) drops.push_back(q); ++i;
        for (int kids = t > 0.12F ? static_cast<int>(r(1.0F, 6.0F)) : 0; kids > 0; --kids) { const float a = r() * kTurn, far = w * r(0.8F, 1.7F); drip_->hang(q.at * scale_ + Float3{far * std::cos(a), 0, far * std::sin(a)}, 'h', l * r(0.25F, 0.8F), w * r(0.28F, 0.6F), r); }
    }
    for (int i = 0, tries = 0; i < count(d_.straws) && tries < 12 * count(d_.straws); ++tries) { const float w = d_.dripSize * r(0.0032F, 0.0060F); if (!roof(0.02F, true, q) || !up.room(q.at * scale_, 3.0F * w, 0.7F)) continue; up.add(q.at * scale_, 3.0F * w); drip_->hang(q.at * scale_, 's', std::min(grand * (0.05F + 0.70F * std::pow(r(), 2.6F)), 0.8F * q.room * scale_), w, r); ++i; }
    for (int i = 0, tries = 0; i < count(d_.draperies) && tries < 40 * count(d_.draperies); ++tries) { const float w = grand * r(0.30F, 0.70F), turn = 0.9F + 3.6F * r(); if (!roof(0.45F * w, false, q)) continue; drip_->drape(q.at * scale_, turn, w, std::min(grand * r(0.45F, 1.2F), 0.7F * q.room * scale_), r, [&](Float3 p) { const float start = p.y; p = p * per; for (int k = 0; k < 40 && air(p) <= 0.0F; ++k) p.y -= 0.03F; for (int k = 0; k < 60 && air(p) > 0.0F; ++k) p.y += std::max(0.01F, 0.7F * air(p)); return std::clamp(p.y * scale_, start - 0.6F, start + 0.6F) + 0.02F; }); ++i; }
    int made = 0; const auto tall = [&](char form, float w) { return w * (form == 'k' ? r(6.0F, 13.0F) : form == 'd' ? r(2.0F, 4.2F) : r(3.2F, 6.8F)); }; const auto one = [&](const Root& at, float t) { const char form = "tdtckd"[static_cast<std::size_t>(r() * 5.999F)]; const float w = grand * std::lerp(0.045F, 0.17F, t) * (form == 'k' ? 0.42F : 1.0F); return post(at.at, at.room, form, w, tall(form, w)); };
    for (const Root& at : drops) if (made < count(d_.stalagmites) && one(at, r(0.4F, 1.0F))) ++made; // under what drips
    for (int tries = 0; made < count(d_.stalagmites) && tries < 30 * count(d_.stalagmites); ++tries) if (roof(0.03F, false, q) && one(q, std::pow(r(), 1.5F))) ++made;
}

// ---- What lies and hangs in it -------------------------------------------------------------------------------------
bool Hollow::throw_ray(Rolls&, Float3 from, Float3 way, Float3& hit, Float3& normal) const { way = unit3(way); if (!light_->meet(from, way, hit)) return false; for (int i = 0; i < 6; ++i) hit = hit + way * (0.7F * air(hit)); normal = slope(hit, 0.05F); return std::abs(air(hit)) < 0.05F; }
void Hollow::hang_fringe(Rolls& r) {
    if (d_.fringe < 1.0F || (!cliff() && style_->form != 'g')) return; const Void& v = voids_[0]; std::vector<Finger> made;
    if (!cliff()) for (int i = 0, tries = 0; i < static_cast<int>(d_.fringe) && tries < 2000; ++tries) { // icicles along the way out
        const float x = middle(-0.5F * d_.deep) + 0.5F * d_.width * d_.exit * r(-0.9F, 0.9F), z = front(x, 0.6F * d_.tall) + r(0.15F, 1.3F); if (quick_clouds3({0.9F * x, 1.0F, 0.9F * z}, salt_ + 141U) < 0.44F) continue; float y = 0.3F * d_.tall; while (y < high_.y && air({x, y, z}) > 0.0F) y += 0.04F; if (y >= high_.y - 0.3F || y < 0.45F * d_.tall) continue;
        const float k = std::pow(r(), 1.7F); Finger f; f.r = 0.035F + 0.055F * k; f.l = 0.20F + 1.15F * k; f.at = {x, y + 0.08F, z}; f.code = static_cast<std::uint32_t>(r() * 4.0e9F); made.push_back(f); ++i;
    }
    else
    for (int i = 0, tries = 0; i < static_cast<int>(d_.fringe) && tries < 4000; ++tries) { // from the edge above the mouth, in groups
        const float x = v.c.x + v.r.x * r(-0.85F, 0.85F); if (quick_clouds3({0.55F * x, 1.0F, 3.0F}, salt_ + 141U) < 0.47F) continue;
        // Up the front of the hole until rock begins, then to the outer skin
        const float z = face({x, v.c.y + 0.5F * v.r.y, 0.0F}) * -1.0F - r(0.05F, 0.40F); float y = v.c.y; while (y < d_.hill && air({x, y, z}) > 0.0F) y += 0.04F; if (y >= d_.hill - 0.5F) continue;
        const float k = std::pow(r(), 1.4F); Finger f; f.r = 0.035F + 0.10F * k; f.l = (0.12F + 0.95F * k) * r(0.6F, 1.1F); f.at = {x, y + 0.08F, z}; f.code = static_cast<std::uint32_t>(r() * 4.0e9F); f.l += 0.08F; made.push_back(f); ++i;
    }
    if (made.empty()) return; fringeLow_ = fringeHigh_ = made[0].at; for (const Finger& f : made) { fringeLow_ = {std::min(fringeLow_.x, f.at.x), std::min(fringeLow_.y, f.at.y - f.l), std::min(fringeLow_.z, f.at.z)}; fringeHigh_ = {std::max(fringeHigh_.x, f.at.x), std::max(fringeHigh_.y, f.at.y), std::max(fringeHigh_.z, f.at.z)}; }
    fringeLow_ = fringeLow_ - Float3{0.6F, 0.6F, 0.6F}; fringeHigh_ = fringeHigh_ + Float3{0.6F, 0.3F, 0.6F}; fringe_ = std::move(made);
}
float Hollow::reach(const Stone& s, Float3 way) const noexcept { // how far the skin lies in this direction: flat sides, edges a little worn
    const Float3 m{dot3(way, s.x) / s.r.x, dot3(way, s.y) / s.r.y, dot3(way, s.z) / s.r.z}; float sum = 0.0F; for (const auto& q : s.planes) { const float t = (m.x * q[0] + m.y * q[1] + m.z * q[2]) / q[3]; if (t > 0.0F) { const float a = t * t, b = a * a, c = b * b; sum += c * c * a; } } // to the 18th
    const float base = std::pow(std::max(sum, 1.0e-20F), -1.0F / 18.0F); const Float3 at = way * base; const float wide = std::max({s.r.x, s.r.y, s.r.z});
    return base * (1.0F + 0.10F * (quick_clouds3(at * (1.6F / wide), s.code & 0xFFFFU) - 0.5F)) + 0.07F * std::min(wide, 0.5F) * (quick_clouds3(at * (5.0F / wide), (s.code >> 8U) & 0xFFFFU) - 0.5F);
}
void Hollow::drop_stones(Rolls& r) {
    const char form = style_->form; const auto add = [&](Float3 at, float wide) {
        Stone s; s.code = static_cast<std::uint32_t>(r() * 4.0e9F); s.r = {wide, wide * r(0.50F, 0.90F), wide * r(0.65F, 1.0F)}; const float turn = kTurn * r(); const Float3 up = unit3(Float3{r(-0.45F, 0.45F), 1.0F, r(-0.45F, 0.45F)}); s.y = up; s.x = unit3(cross3(Float3{std::sin(turn), 0, std::cos(turn)}, up)); s.z = cross3(s.x, s.y);
        for (const Float3 n : {Float3{0, 1, 0}, Float3{0, -1, 0}, Float3{1, 0, 0}, Float3{-1, 0, 0}, Float3{0, 0, 1}, Float3{0, 0, -1}}) { const Float3 m = unit3(n + Float3{r(-0.28F, 0.28F), r(-0.28F, 0.28F), r(-0.28F, 0.28F)}); s.planes.push_back({m.x, m.y, m.z, r(0.62F, 1.0F)}); }
        for (int i = 0; i < 7; ++i) { const Float3 m = unit3({r(-1, 1), r(-1, 1), r(-1, 1)}); s.planes.push_back({m.x, m.y, m.z, r(0.78F, 1.15F)}); }
        s.at = {at.x, at.y + s.r.y * r(0.05F, 0.45F), at.z}; stones_.push_back(std::move(s)); };
    const float zs = -0.10F * d_.deep; const auto spot = [&](bool small) -> Float3 {
        const float t = kTurn * r(), k = std::sqrt(r());
        if (form == 't') { if (d_.skylight > 0.0F && d_.heap > 0.0F && r() < (small ? 0.72F : 0.40F)) return {middle(zs) + 0.60F * d_.width * k * std::cos(t), 0, zs + 0.19F * d_.deep * k * std::sin(t)}; const float z = r(low_.z + 1.5F, high_.z - 0.5F); return {middle(z) + r(-0.52F, 0.52F) * d_.width, 0, z}; }
        if (form == 'g') { const float z = r(low_.z + 0.6F, 0.36F * d_.deep), side = r(-1, 1); return {middle(z) + 0.52F * d_.width * (side < 0 ? -1.0F : 1.0F) * std::pow(std::abs(side), small ? 0.6F : 0.45F), 0, z}; }
        if (form == 'm') { if (r() < (small ? 0.45F : 0.30F)) return {0.5F * d_.width * r(-1, 1), 0, r(-0.7F * d_.deep, 0.0F)}; return {0.46F * d_.cliff * r(-1, 1), 0, r(0.1F, 4.8F) * (small ? 0.75F : 1.0F)}; }
        return {0.5F * d_.width * r(-0.95F, 0.95F), 0, r(low_.z + 0.8F, high_.z - 0.5F)}; };
    Crowd taken; const auto lay = [&](int count, float least, float most, float bias, bool small) { for (int i = 0, tries = 0; i < count && tries < 12 * count + 40; ++tries) {
        Float3 p = spot(small); const float wide = std::lerp(least, most, std::pow(r(), bias)) * d_.rubbleSize; if (small && form != 't' && quick_clouds3({0.7F * p.x, 5.0F, 0.7F * p.z}, salt_ + 151U) < 0.44F) continue; if (form == 'c' && d_.stream > 0.0F && std::abs(p.x - middle(p.z)) < (small ? 0.5F : 1.3F)) continue; if (form == 'g' && small && frost(p.x, p.z) > 0.4F && r() < 0.9F) continue;
        p.y = ground(p.x, p.z); if (air({p.x, p.y + 0.6F * wide + 0.05F, p.z}) < 0.15F * wide) continue; if (!taken.room(p, wide, small ? 0.35F : 0.7F)) continue; taken.add(p, wide); add(p, wide); ++i; } };
    const float big = form == 't' ? 0.75F : form == 'c' ? 0.42F : form == 'g' ? 0.55F : 0.85F; lay(static_cast<int>(d_.boulders), 0.22F, big, 1.8F, false); lay(static_cast<int>(d_.rubble), 0.035F, 0.20F, form == 't' ? 1.3F : 2.0F, true);
}
void Hollow::grow_beams(Rolls& r) {
    if (style_->form == 'g') { // lumps of clear ice that fell from the roof
        for (int i = 0, tries = 0; i < static_cast<int>(d_.chunks) && tries < 400; ++tries) { const float z = r(-0.48F, -0.16F) * d_.deep, x = middle(z) + 0.40F * d_.width * r(-1, 1), y = ground(x, z), size = r(0.14F, 0.42F); if (air({x, y + size, z}) < 0.25F * size || y < 0.02F) continue; Beam m; m.lump = true; m.axis = unit3({r(-0.5F, 0.5F), 1.0F, r(-0.5F, 0.5F)}); m.side = unit3(cross3(m.axis, {r(-1, 1), 0.1F, r(-1, 1)})); m.w = size * r(0.8F, 1.3F); m.t = size * r(0.6F, 1.0F); m.l = size * r(0.7F, 1.2F); m.at = {x, y + 0.30F * m.l, z}; m.code = static_cast<std::uint32_t>(r() * 4.0e9F); beams_.push_back(m); ++i; }
        return;
    }
    if (style_->form != 's') return; const float real = 1.0F / unit_; const Float3 heart{0, 0.42F * d_.tall, 0};
    const auto side_of = [&](Float3 axis) { return unit3(cross3(axis, unit3({r(-1, 1), r(-1, 1), r(-1, 1)}))); };
    for (int i = 0, tries = 0; i < static_cast<int>(d_.beams) && tries < 4000; ++tries) { // from wall to wall, or ending in the open
        const Float3 from{heart.x + r(-0.36F, 0.36F) * d_.width, heart.y, r(-0.42F, 0.24F) * d_.deep}; Float3 a, b, n; const float turn = kTurn * r(), rise = r(-0.75F, 0.75F) * d_.spread; const Float3 way = unit3({std::cos(turn), rise, 0.75F * std::sin(turn)});
        if (!throw_ray(r, from, way * -1.0F, a, n) || a.z > 0.36F * d_.deep) continue; if (!throw_ray(r, from, way, b, n)) b = from + way * (0.4F * d_.width); const float whole = length3(b - a), size = d_.beamSize * real * (i < 4 ? r(0.42F, 0.62F) : r(0.14F, 0.42F)), l = std::min(whole * (r() < 0.55F ? 1.05F : r(0.45F, 0.85F)), size * r(13.0F, 26.0F)); if (l < 5.0F * size) continue;
        Beam m; m.axis = way; m.at = a + way * (0.5F * l - 0.5F * size); if (m.at.z + 0.5F * l * std::abs(way.z) > 0.38F * d_.deep) continue; m.l = l + size; m.w = size; m.t = size * r(0.62F, 0.95F); m.side = side_of(way); m.code = static_cast<std::uint32_t>(r() * 4.0e9F); beams_.push_back(m); ++i;
    }
    for (int i = 0, tries = 0; i < static_cast<int>(d_.blades) && tries < 20000; ++tries) { // bushes of flat blades that share a foot
        const float down = r(); Float3 way{r(-1, 1), down < 0.52F ? -r(0.45F, 1.2F) : r(0.35F, 1.1F), r(-1.0F, 0.75F)}; Float3 at, n; if (!throw_ray(r, {heart.x + r(-0.36F, 0.36F) * d_.width, heart.y, r(-0.38F, 0.26F) * d_.deep}, way, at, n)) continue;
        const float grand = d_.bladeSize * real * (0.40F + 1.25F * std::pow(r(), 1.8F)); for (int j = 0, all = static_cast<int>(r(8.0F, 20.0F)); j < all; ++j) {
            Beam m; m.blade = true; m.axis = unit3(n * 0.75F + unit3({r(-1, 1), r(-1, 1), r(-1, 1)}) * r(0.3F, 1.0F)); m.l = grand * r(0.45F, 1.15F); m.w = m.l * r(0.26F, 0.55F); m.t = m.w * r(0.16F, 0.34F); m.side = side_of(m.axis); const Float3 foot = at + unit3(cross3(n, side_of(n))) * (grand * r(0.0F, 0.45F)); m.at = foot + m.axis * (0.36F * m.l); m.code = static_cast<std::uint32_t>(r() * 4.0e9F); beams_.push_back(m); } ++i;
    }
}
} // namespace dve::vegetation
