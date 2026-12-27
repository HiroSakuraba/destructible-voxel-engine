// Ores. A broken lump of rock is partly turned into massive ore; crystals of several sizes take root on it, sunk to different
// depths; rust creeps over what is left. Each kind is one row of numbers, so that new ones need no code.
#include "ore.hpp"

#include "cutting.hpp"
#include "open_light.hpp"

#include <algorithm>
#include <optional>
#include <tuple>

namespace dve::vegetation {
struct Ore::Kind {
    const char* name; Float3 ext; float rough, holes, front, rind;  // half widths; front: where the face broke off (0: none); rind: weathered skin left round it
    float ore, patch, grain, polish, tarnish, rust; bool pearly;    // share of bare ore, patches per radius, grains across a map
    Float3 metal, metal2; std::uint32_t rock, rock2, rusty, pale;
    std::array<Group, 5> groups;
};
// Mohs hardness of the ore, by kind: docs/MINERAL_VALUES.md
[[nodiscard]] float ore_hardness(std::string_view name) {
    static constexpr std::pair<std::string_view, float> kHard[] = {{"galena", 2.5F}, {"galena_massive", 2.5F}, {"lead_zinc", 2.5F}, {"magnetite", 5.75F}, {"magnetite_striped", 5.75F}, {"sphalerite", 3.75F}, {"ilmenite", 5.25F}, {"chromite", 5.5F}, {"molybdenite", 1.0F}, {"molybdenite_books", 1.0F}, {"stibnite", 2.0F}, {"pyrite", 6.5F}, {"arsenopyrite", 5.0F}, {"gold_in_quartz", 2.75F}, {"copper_in_basalt", 2.75F}, {"silver_in_calcite", 2.75F}, {"manganese", 6.25F}, {"disseminated", 3.5F}, {"mica", 2.25F}};
    for (const auto& [n, v] : kHard) if (n == name) return v;
    return 5.0F;
}
const Ore::Kind Ore::kKinds[] = {
    {"galena", {.95F, .46F, .72F}, .9F, 0, 0, 0, .45F, 2.6F, 34, .56F, .16F, .15F, false, {0.413F, 0.421F, 0.478F}, {.60F, .61F, .63F}, 0x8E8A84, 0x4A4846, 0x7A5A34, 0xE4E0D8,
        {{{'c', 't', 'o', 2, .38F, .46F, 1, 1, .30F, .26F, 0, .80F}, {'c', 'a', 'o', 34, .11F, .22F, 1, 1, .8F, .34F, 0, .70F}, {'c', 'a', 'o', 420, .028F, .075F, 1, 1, .9F, .30F, 0, .56F}, {'c', 'a', 'o', 170, .020F, .055F, .8F, 1, .9F, .30F, 2, .56F}, {'q', 'a', 'o', 14, .028F, .055F, 3}}}},
    {"galena_massive", {1.15F, .62F, .58F}, 1.1F, 0, 0, 0, .97F, 2.0F, 30, .66F, .16F, .56F, false, {0.413F, 0.421F, 0.478F}, {.72F, .56F, .30F}, 0x64503A, 0x3C342C, 0x7C5426, 0xA08450,
        {{{'c', 'o', 'o', 260, .035F, .10F, 1, 1, 1.5F, .72F, 0, .60F}, {'g', 'r', 'o', 260, .012F, .036F, .8F, .8F, 1, .4F, 2, .7F}, {'c', 'o', 'o', 700, .014F, .036F, 1, 1, 1.5F, .60F, 0, .56F}}}},
    {"lead_zinc", {1.10F, .78F, .66F}, 1.0F, 0, 0, 0, .72F, 1.9F, 48, .62F, .10F, .22F, false, {0.413F, 0.421F, 0.478F}, {.30F, .24F, .18F}, 0x94824E, 0x6E6442, 0x8A5426, 0xD8D0BC,
        {{{'q', 'r', 'o', 12, .05F, .10F, 3.2F}, {'c', 'o', 'o', 2400, .012F, .032F, .5F, 1, 1.5F, .68F, 0, .50F}, {'g', 'r', 'o', 500, .014F, .040F, .8F, .8F, 1, .5F, 2, .6F}, {'g', 'o', 'o', 260, .012F, .030F, .8F, .8F, 1, .5F, 1, .6F}}}},
    {"magnetite", {.98F, .92F, .55F}, .8F, 0, 0, 0, .50F, 1.5F, 20, .80F, .05F, .16F, false, {0.209F, 0.203F, 0.211F}, {.34F, .20F, .10F}, 0xD6BCAC, 0xE6D8CA, 0x9A6034, 0xE8E2DA,
        {{{'o', 'o', 'o', 9, .18F, .27F, 1, 1, .5F, .30F, 0, .80F}, {'o', 'o', 'o', 70, .09F, .17F, 1, 1, .8F, .32F, 0, .66F}, {'o', 'o', 'o', 520, .028F, .080F, 1, 1, 1, .30F, 0, .56F}, {'g', 'o', 'o', 90, .010F, .022F, .8F, .8F, 1, .3F, 1, .6F}, {'g', 'o', 'o', 40, .010F, .026F, .8F, .8F, 1, .3F, 2, .6F}}}},
    {"magnetite_striped", {1.25F, .85F, .70F}, .7F, 0, 0, 0, .0F, 2.0F, 40, .84F, .06F, .04F, false, {0.209F, 0.203F, 0.211F}, {.05F, .055F, .06F}, 0xE6E4E0, 0xD6D6D4, 0xB09070, 0xF4F2EE,
        {{{'O', 't', 'o', 1, .40F, .42F, 1, 1, 1.1F, .26F, 0, .8F}, {'o', 'a', 'o', 90, .010F, .040F, 1, 1, 1, .30F, 1, .8F}, {'q', 'a', 'o', 260, .022F, .050F, 2.4F}, {'g', 'a', 'o', 1300, .022F, .060F, .8F, .9F, 1, .5F, 2, .55F}}}},
    {"sphalerite", {.72F, 1.12F, .46F}, 1.5F, 0, 0, 0, .96F, 2.0F, 50, .88F, .05F, .28F, false, {0.161F, 0.166F, 0.179F}, {.34F, .19F, .10F}, 0x5A4238, 0x3A2E2A, 0x8A4A30, 0xC8C0B8,
        {{{'o', 'o', 'o', 60, .085F, .135F, 1, 1, 1.2F, .38F, 0, .66F}, {'t', 'o', 'o', 520, .040F, .080F, 1, 1, 1.2F, .34F, 0, .58F}, {'o', 'o', 'o', 1500, .016F, .036F, 1, 1, 1.2F, .30F, 0, .52F}}}},
    {"manganese", {.92F, .90F, .55F}, .9F, .75F, 0, 0, .12F, 5.0F, 60, .88F, .10F, .16F, false, {.115F, .115F, .125F}, {.30F, .20F, .10F}, 0x48464A, 0x34323A, 0x8E6A3C, 0xE6E2DA,
        {{{'o', 'v', 'o', 1700, .014F, .042F, 1, 1, 1, .25F, 0, .55F}, {'g', 'r', 'o', 170, .008F, .030F, .8F, .8F, 1, .5F, 2, .7F}, {'g', 'v', 'o', 60, .010F, .030F, .8F, .8F, 1, .4F, 2, .7F}, {'g', 'r', 'o', 900, .005F, .012F, .8F, .8F, 1, .4F, 0, .7F}}}},
    {"ilmenite", {.80F, .84F, .26F}, 1.0F, 0, 0, 0, 1.0F, 2.0F, 24, .72F, .20F, .10F, false, {0.191F, 0.188F, 0.195F}, {.50F, .42F, .40F}, 0x4A4446, 0x3A3638, 0x7A5030, 0xC8C0B8,
        {{{'h', 't', 'p', 3, .50F, .64F, .20F, 1, .10F, .55F, 0, .55F}, {'h', 'a', 'p', 24, .16F, .34F, .22F, 1, .22F, .45F, 0, .60F}, {'h', 'a', 'p', 240, .05F, .12F, .26F, 1, .45F, .45F, 0, .58F}, {'c', 'a', 'o', 500, .015F, .035F, 1, .6F, 1.4F, .5F, 0, .6F}}}},
    {"chromite", {.92F, .82F, .66F}, .6F, 0, 0, 0, .35F, 3.0F, 60, .66F, .10F, .14F, false, {0.115F, 0.120F, 0.130F}, {.34F, .20F, .12F}, 0x3C4238, 0x5A5A4A, 0x8A5A40, 0xDCD6C6,
        {{{'g', 'a', 'o', 5200, .012F, .024F, .9F, .9F, 1, .45F, 0, .60F}, {'g', 'a', 'o', 620, .010F, .024F, .9F, .9F, 1, .4F, 2, .62F}, {'g', 'a', 'o', 260, .012F, .026F, .9F, .9F, 1, .4F, 1, .62F}}}},
    {"disseminated", {1.25F, .56F, .52F}, .9F, 0, 0, 0, .20F, 6.0F, 64, .80F, .06F, .14F, false, {.62F, .61F, .58F}, {.64F, .50F, .26F}, 0x33353A, 0x4A4A48, 0x6E5C38, 0xB4B0A8,
        {{{'c', 'a', 'o', 900, .012F, .034F, .5F, 1, 1.6F, .66F, 0, .62F}, {'g', 'a', 'o', 260, .012F, .030F, .8F, .8F, 1, .5F, 1, .62F}, {'g', 'a', 'o', 420, .010F, .028F, .8F, .8F, 1, .5F, 2, .62F}}}},
    {"molybdenite", {1.20F, .72F, .74F}, .8F, 0, .34F, .065F, .97F, 2.2F, 14, .70F, .10F, .05F, false, {0.318F, 0.334F, 0.393F}, {.66F, .62F, .50F}, 0xA08050, 0x74563A, 0x84592E, 0xD8C89A,
        {{{'h', 'f', 'o', 300, .07F, .17F, .07F, 1, .75F, .60F, 0, .46F}, {'h', 'f', 'o', 900, .025F, .06F, .10F, 1, 1.1F, .50F, 0, .50F}}}},
    {"molybdenite_books", {.76F, .84F, .55F}, 1.0F, 0, 0, 0, .68F, 1.8F, 24, .74F, .10F, .34F, false, {0.318F, 0.334F, 0.393F}, {.60F, .54F, .40F}, 0x9A9070, 0x766C50, 0x8A5028, 0xD0C8A8,
        {{{'h', 'o', 'o', 9, .24F, .36F, .50F, 1, .7F, .42F, 0, .62F}, {'h', 'o', 'o', 60, .10F, .19F, .50F, 1, 1.1F, .45F, 0, .58F}, {'h', 'o', 'o', 260, .03F, .08F, .3F, 1, 1.4F, .45F, 0, .55F}}}},
    {"stibnite", {1.25F, .84F, .50F}, .9F, 0, 0, 0, .16F, 2.2F, 22, .76F, .08F, .30F, false, {0.361F, 0.402F, 0.435F}, {.40F, .44F, .50F}, 0xDCCDAA, 0xE6DCC4, 0xC0A24C, 0xEEE6D2,
        {{{'b', 'a', 'l', 44, .060F, .105F, 5.2F, .6F, .16F, .84F, 0, 1.15F}, {'b', 'a', 'l', 190, .024F, .050F, 6.5F, .6F, .24F, .84F, 0, 1.05F}, {'b', 'a', 'l', 300, .010F, .020F, 7.0F, .6F, .5F, .78F, 0, 1.0F}}}},
    {"pyrite", {1.22F, .56F, .46F}, 1.1F, 0, 0, 0, .55F, 1.8F, 34, .72F, .14F, .06F, false, {0.559F, 0.544F, 0.436F}, {.055F, .058F, .070F}, 0x3A3836, 0x5A5248, 0x7A5A34, 0xD8D8DC,
        {{{'y', 't', 'o', 3, .32F, .44F, 1, 1, .5F, .28F, 0, .75F}, {'y', 'a', 'o', 46, .13F, .24F, 1, 1, .9F, .30F, 0, .66F}, {'y', 'a', 'o', 150, .045F, .10F, 1, 1, 1, .30F, 0, .58F}, {'n', 'a', 'o', 2600, .0045F, .008F, 14, 1, .8F, .1F, 1, 1.0F}}}},
    {"arsenopyrite", {.80F, .98F, .52F}, 1.2F, 0, 0, 0, .55F, 1.6F, 24, .74F, .14F, .10F, false, {0.509F, 0.509F, 0.507F}, {.70F, .56F, .32F}, 0xE4DED2, 0xCDC4B4, 0xB48A3C, 0xF0ECE4,
        {{{'t', 'o', 'o', 230, .10F, .17F, 1, 1, 1.0F, .36F, 0, .60F}, {'t', 'o', 'o', 420, .045F, .085F, 1, 1, 1.2F, .34F, 0, .56F}, {'g', 'r', 'o', 900, .012F, .040F, .8F, .8F, 1, .4F, 2, .58F}, {'q', 'r', 'o', 40, .025F, .045F, 3}, {'g', 'o', 'o', 60, .010F, .024F, .8F, .8F, 1, .2F, 1, .8F}}}},
    {"mica", {1.18F, .74F, .60F}, 1.1F, 0, 0, 0, .62F, 1.7F, 12, .80F, .06F, .40F, true, {.50F, .47F, .30F}, {.070F, .080F, .074F}, 0x8C8874, 0x5C5C58, 0xC07420, 0xD8D8D0,
        {{{'m', 'a', 'o', 18, .28F, .48F, .17F, 1, 1.0F, .45F, 0, .62F}, {'m', 'a', 'o', 110, .12F, .25F, .20F, 1, 1.4F, .45F, 0, .58F}, {'b', 'a', 'l', 16, .040F, .070F, 3.2F, .6F, .7F, .5F, 1, 1.0F}, {'h', 'a', 'o', 380, .03F, .07F, .25F, 1, 1.4F, .45F, 0, .55F}, {'g', 'r', 'o', 160, .015F, .040F, .8F, .8F, 1, .5F, 1, .6F}}}},
    {"gold_in_quartz", {1.05F, .72F, .58F}, 1.1F, 0, 0, 0, .24F, 3.0F, 60, .74F, .06F, .26F, false, {1.000F, 0.710F, 0.315F}, {.92F, .62F, .25F}, 0xECE8E0, 0xD2CCC2, 0x9A6034, 0xF4F2EE,
        {{{'h', 'o', 'o', 150, .030F, .085F, .10F, 1, 1.2F, .40F, 0, .46F}, {'o', 'o', 'o', 520, .014F, .042F, 1, 1, 1, .32F, 0, .50F}, {'g', 'o', 'o', 900, .010F, .026F, .8F, .8F, 1, .4F, 0, .50F}, {'q', 'r', 'o', 40, .030F, .070F, 3}, {'g', 'r', 'o', 90, .008F, .018F, .8F, .8F, 1, .5F, 0, .7F}}}},
    {"copper_in_basalt", {.95F, .80F, .60F}, .9F, 0, 0, 0, .34F, 2.6F, 50, .66F, .22F, .12F, false, {0.932F, 0.623F, 0.522F}, {.62F, .30F, .20F}, 0x58605C, 0x454A4A, 0x7A4A34, 0x4FA088,
        {{{'o', 'o', 'o', 60, .060F, .130F, .8F, 1, 1.2F, .42F, 0, .55F}, {'c', 'o', 'o', 520, .018F, .055F, 1, 1, 1.4F, .40F, 0, .50F}, {'g', 'o', 'o', 700, .012F, .030F, .8F, .8F, 1, .4F, 0, .50F}, {'g', 'a', 'o', 420, .010F, .032F, .8F, .8F, 1, .4F, 2, .6F}, {'g', 'o', 'o', 160, .010F, .024F, .8F, .8F, 1, .3F, 1, .7F}}}},
    {"silver_in_calcite", {1.0F, .74F, .60F}, 1.0F, 0, 0, 0, .30F, 2.8F, 44, .72F, .24F, .10F, false, {0.987F, 0.983F, 0.967F}, {.32F, .29F, .27F}, 0xE4DCCE, 0xCFC6B8, 0xA07850, 0xF2EEE6,
        {{{'n', 'o', 'o', 260, .010F, .020F, 9.0F, 1, 1.0F, .22F, 0, .60F}, {'o', 'o', 'o', 260, .020F, .060F, 1.4F, 1, 1.2F, .36F, 0, .50F}, {'g', 'o', 'o', 900, .010F, .030F, .8F, .8F, 1, .4F, 0, .50F}, {'g', 'r', 'o', 500, .020F, .055F, .8F, .9F, 1, .5F, 2, .58F}, {'g', 'o', 'o', 140, .010F, .022F, .8F, .8F, 1, .3F, 1, .7F}}}},
};
namespace {
constexpr std::uint32_t kStone = 0U, kMassive = 1U, kFace = 2U, kLined = 3U, kPale = 4U;
geo::Vec3 v(Float3 p) { return {p.x, p.y, p.z}; }
Float3 f(geo::Vec3 p) { return {p.x, p.y, p.z}; }
struct Lump { float first{9}, code{}, rise{}; };
Lump lumps(Float3 p, std::uint32_t salt) { // cells in space; `rise`: each is a facet that tilts its own way
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); Lump c; for (int k = cz - 1; k <= cz + 1; ++k) for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const std::uint32_t h = mix_bits(static_cast<std::uint32_t>(i) * 73856093U ^ static_cast<std::uint32_t>(j) * 19349663U ^ static_cast<std::uint32_t>(k) * 83492791U ^ salt * 2654435761U); const Float3 d{p.x - static_cast<float>(i) - chance(h), p.y - static_cast<float>(j) - chance(h + 1U), p.z - static_cast<float>(k) - chance(h + 2U)}; const float l = length3(d); if (l < c.first) { c.first = l; c.code = chance(h + 3U); c.rise = d.x * (chance(h + 4U) - 0.5F) + d.y * (chance(h + 5U) - 0.5F) + d.z * (chance(h + 6U) - 0.5F); }
    } return c;
}
} // namespace

std::vector<std::string> ore_names() { std::vector<std::string> out; for (const auto& k : Ore::kKinds) out.emplace_back(k.name); return out; }

bool Ore::pearly() const noexcept { return kind_->pearly; }
bool Ore::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) { if (!start(name, settings, film, seed, false, error)) return false; plant(); shade(); return true; }
bool Ore::start(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, bool face, std::string* error) {
    const auto it = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const Kind& k) { return name == k.name; });
    if (it == std::end(kKinds)) { std::string known; for (const Kind& k : kKinds) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no ore is called '" + name + "'; there are " + known); return false; }
    const Kind& k = *it; kind_ = it; film_ = film; face_ = face; salt_ = (seed * 1531U + 41U) & 0xFFFFFU; for (const char c : name) salt_ = (salt_ * 31U + static_cast<std::uint32_t>(c)) & 0xFFFFFU;
    Dials& d = d_; d.ore = k.ore; d.polish = k.polish; d.tarnish = k.tarnish; d.rust = k.rust; d.hardness = ore_hardness(k.name); d.rough = k.rough; d.holes = k.holes; d.grain = 1.0F; d.metal = k.metal; d.metal2 = k.metal2; d.rock = hex(k.rock); d.rock2 = hex(k.rock2); d.rusty = hex(k.rusty); d.pale = hex(k.pale);
    settings.try_emplace("quartz", "clear"); settings.try_emplace("clarity", "0.6"); look_.stain = 0.15F; look_.damage = 0.4F;
    if (!take_number(settings, "size", d.size, 0.02F, 3, error) || !take_number(settings, "ore", d.ore, 0, 1, error) || !take_number(settings, "polish", d.polish, 0, 1, error) || !take_number(settings, "tarnish", d.tarnish, 0, 1, error) || !take_number(settings, "rust", d.rust, 0, 1, error) || !take_number(settings, "rough", d.rough, 0, 2, error) ||
        !take_number(settings, "holes", d.holes, 0, 1, error) || !take_number(settings, "hardness", d.hardness, 1, 10, error) || !take_number(settings, "grain", d.grain, 0.3F, 3, error) || !take_number(settings, "pale", d.grains, 0, 3, error) || !take_color(settings, "metal_color", d.metal, error) || !take_color(settings, "metal_color2", d.metal2, error) || !take_color(settings, "rock_color", d.rock, error) ||
        !take_color(settings, "rock_color2", d.rock2, error) || !take_color(settings, "rust_color", d.rusty, error) || !take_color(settings, "pale_color", d.pale, error) || !take_pocket(settings, look_, error)) return false;
    amount_ = look_.crystals; scale_ = look_.crystalSize; R_ = 0.5F * d.size; Rolls r{salt_ + 1U};
    for (int i = 0; i < 20; ++i) { const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / 20.0F, a = 2.3999632F * static_cast<float>(i) + r(-0.5F, 0.5F), w = std::sqrt(1.0F - y * y); const Float3 n = unit3({w * std::cos(a), y, w * std::sin(a)}); broken_.push_back({n.x, n.y, n.z, std::sqrt(k.ext.x * k.ext.x * n.x * n.x + k.ext.y * k.ext.y * n.y * n.y + k.ext.z * k.ext.z * n.z * n.z) * r(0.86F, 1.0F)}); }
    return true;
}

float Ore::whole(Float3 q) const noexcept {
    float d = -9.0F; const float up = 0.93F * kind_->ext.y; for (const auto& b : broken_) d = std::max(d, q.x * b[0] + (q.y - up) * b[1] + q.z * b[2] - b[3]); if (std::abs(d) > 0.05F + 0.20F * d_.rough) return d > 0.0F ? d - 0.16F * d_.rough : d + 0.16F * d_.rough;
    const Lump a = lumps(q * 4.5F, salt_ + 23U), e = lumps(q * 13.0F, salt_ + 25U); return d + d_.rough * (0.20F * (clouds3(q * 2.1F, salt_ + 21U) - 0.45F) + 0.13F * a.rise + 0.042F * e.rise + 0.030F * (clouds3(q * 12.0F, salt_ + 27U) - 0.5F));
}
float Ore::hole(Float3 q) const noexcept { if (d_.holes <= 0.0F) return 9.0F; const Lump h = lumps(q * 2.9F, salt_ + 31U); return h.code > 0.75F * d_.holes ? 9.0F : (h.first - (0.24F + 0.26F * h.code) + 0.22F * (clouds3(q * 6.0F, salt_ + 33U) - 0.5F)) / 2.9F; }
float Ore::body(Float3 p) const noexcept {
    const Float3 q = p * (1.0F / R_); float d = whole(q); if (kind_->front > 0.0F) d = std::max(d, q.z + 0.14F * q.x * 0.5F - kind_->front + 0.10F * lumps(q * 6.0F, salt_ + 35U).rise + 0.05F * (clouds3(q * 3.0F, salt_ + 37U) - 0.5F)); if (d > -0.3F && d < 0.2F) d = std::max(d, -hole(q)); return std::max(d, -q.y) * R_ * 0.75F;
}
float Ore::ore(Float3 q) const noexcept {
    const float s = kind_->patch, fine = clouds3(q * 11.0F, salt_ + 41U) - 0.5F; float d = 0.88F - 0.88F * d_.ore - clouds3(q * s, salt_ + 43U) - 0.22F * fine; if (kind_->front > 0.0F) d = std::max(d, 3.0F * (whole(q) + kind_->rind * (0.7F + 1.2F * clouds3(q * 4.0F, salt_ + 45U))));
    return std::max(d, clouds3(q * 2.7F, salt_ + 47U) + 0.45F * fine - (1.0F - 0.68F * d_.rust)); // rust hides it
}

void Ore::plant() {
    geo::ProceduralShape shape; shape.min = v(Float3{-0.12F - 1.1F * kind_->ext.x, -0.05F, -0.12F - 1.1F * kind_->ext.z} * R_); shape.max = v(Float3{0.12F + 1.1F * kind_->ext.x, 0.12F + 2.1F * kind_->ext.y, 0.12F + 1.1F * kind_->ext.z} * R_); shape.distance = [this](geo::Vec3 p) { return body(f(p)); }; shape.look = [](geo::Vec3, geo::Vec3) { return geo::SurfaceLook{}; }; shape.steady = true;
    const geo::PolygonMesh mesh = geo::build_polygons(shape, 0.036F * R_, 5U); std::vector<Spot> spots; Rolls r{salt_ + 51U};
    for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
        const Float3 a = f(mesh.positions[mesh.triangles[i]]), b = f(mesh.positions[mesh.triangles[i + 1U]]), c = f(mesh.positions[mesh.triangles[i + 2U]]), p = (a + b + c) * (1.0F / 3.0F), n = unit3(f(mesh.normals[mesh.triangles[i]]) + f(mesh.normals[mesh.triangles[i + 1U]]) + f(mesh.normals[mesh.triangles[i + 2U]])), q = p * (1.0F / R_); if (q.y < 0.04F) continue;
        spots.push_back({p, n, 0.5F * length3(cross3(b - a, c - a)), ore(q) < 0.0F ? 1.0F : 0.0F, soft(0.05F, 0.01F, hole(q)), kind_->front > 0.0F && ore(q) < 0.0F && n.z > 0.3F ? 1.0F : 0.0F});
    }
    if (spots.empty()) return; Crowd taken;
    for (std::size_t which = 0; which < kind_->groups.size(); ++which) {
        const Group& g = kind_->groups[which]; if (g.count <= 0.0F) continue; std::vector<float> sums; float sum = 0.0F; for (const Spot& s : spots) { const Float3 q = s.at * (1.0F / R_); const float w = g.where == 'o' ? s.ore : g.where == 'r' ? (1.0F - s.ore) * (1.0F - s.hole) : g.where == 'v' ? s.hole : g.where == 'f' ? s.front : g.where == 't' ? soft(0.35F, 0.8F, s.out.y + 0.5F * s.out.z) * soft(0.60F, 0.15F, std::abs(q.x + (g.count < 1.5F ? 0.15F : 0.0F)) * (g.count < 3.5F ? 1.0F : 0.6F)) : 1.0F; sum += s.area * w; sums.push_back(sum); } if (sum <= 0.0F) continue;
        const bool lone = g.count < 4.0F; const int count = static_cast<int>(g.count * (g.tint == 2 ? d_.grains : lone ? std::min(amount_ * 2.0F, 1.0F) : amount_) * (film_ && g.count > 400.0F ? 1.5F : 1.0F) + 0.5F);
        place(g, spots, sums, count, taken, r);
    }
}
void Ore::cover(const std::vector<Spot>& vein, const std::vector<Spot>& rock, float specks) {
    Crowd taken; Rolls r{salt_ + 53U}; std::optional<Group> least; const float each = 3.5F * R_ * R_, most = film_ ? 6000.0F : 1700.0F;
    for (Group g : kind_->groups) {
        g.sunk = std::max(g.sunk, std::min(0.62F, g.sunk + (g.shape == 'n' ? 0.0F : 0.14F))); // held by the vein 
        if (g.count <= 0.0F) continue; if (g.tint == 0 && g.shape != 'q' && g.shape != 'm' && (!least || g.large < least->large)) least = g;
        std::vector<float> sums; float sum = 0.0F; const bool lone = g.count < 4.0F, small = g.large < 0.09F; for (const Spot& s : vein) { // they crowd where there was room, and thin out over massive ore
            const float room = soft(0.36F, 0.62F, clouds3(s.at * 4.0F, salt_ + 55U)), w = (g.where == 'r' ? 1.0F - s.ore : g.where == 'a' ? std::max(s.ore, 0.30F) : s.ore) * std::max(s.hole, room * room * (small ? 0.7F : 0.25F)); sum += s.area * w; sums.push_back(sum); }
        if (sum <= 0.0F) continue; place(g, vein, sums, static_cast<int>(std::min(most, g.count * sum / each * (lone ? 0.5F : 1.0F) * (g.tint == 2 ? d_.grains : amount_) * (film_ && g.count > 400.0F ? 1.5F : 1.0F)) + 0.5F), taken, r);
    }
    if (!least || specks <= 0.0F || rock.empty()) return; // specks in the rock beside it
    Group g = *least; g.sunk = 0.74F; g.lean = 1.4F; g.pose = 'o'; g.small = 0.014F; g.large = 0.036F; std::vector<float> sums; float sum = 0.0F; for (const Spot& s : rock) { sum += s.area * s.ore; sums.push_back(sum); } if (sum > 0.0F) place(g, rock, sums, static_cast<int>(std::min(most, 420.0F * specks * sum * amount_) + 0.5F), taken, r);
}
void Ore::place(const Group& g, const std::vector<Spot>& spots, const std::vector<float>& sums, int count, Crowd& taken, Rolls& r) {
    const Float3 alike = unit3({0.30F, 0.12F, 1.0F}); const float sum = sums.back();
        for (int made = 0, misses = 0; made < count && misses < 400;) {
            ++misses; const Spot& s = spots[std::min<std::size_t>(static_cast<std::size_t>(std::lower_bound(sums.begin(), sums.end(), r() * sum) - sums.begin()), spots.size() - 1U)]; const float w = R_ * scale_ * g.small * std::pow(g.large / g.small, std::pow(r(), 1.5F)); if (!taken.room(s.at, w, g.room)) continue;
            const Float3 any{r(-1, 1), r(-1, 1), r(-1, 1)}; Float3 axis = g.pose == 'p' ? alike * (dot3(alike, s.out) < 0.0F ? -1.0F : 1.0F) + any * g.lean : s.out + any * g.lean; if (g.pose == 'l') { Float3 fan = Float3{0.25F, -1.3F, 0.1F} * R_; if (face_) { const int i = floor_int(s.at.x * 2.2F), j = floor_int(s.at.y * 2.2F); const std::uint32_t h = mix_bits(static_cast<std::uint32_t>(i + 64) * 7919U + static_cast<std::uint32_t>(j + 64) * 104729U + salt_); fan = {(static_cast<float>(i) + chance(h)) / 2.2F, (static_cast<float>(j) + chance(h + 1U)) / 2.2F, s.at.z}; } const Float3 way = unit3(s.at - fan) + any * g.lean; axis = way - s.out * (0.96F * dot3(way, s.out)); } axis = unit3(axis);
            if (g.shape == 'q') { if (dot3(axis, s.out) < 0.35F) continue; Prism p; p.w = w; p.l = 0.5F * w * g.tall * r(0.8F, 1.5F); p.axis = axis; p.at = s.at + axis * (0.4F * p.l); p.code = static_cast<std::uint32_t>(r() * 4.0e9F); prisms_.push_back(p); taken.add(s.at, w); ++made; misses = 0; continue; }
            if (g.shape == 'm') { // a book of clear sheets
                const Float3 x = unit3(cross3(axis, any + Float3{0.1F, 0.2F, 0.3F})), z = cross3(x, axis); const float thick = w * g.tall * r(0.8F, 1.3F), reach = std::abs(dot3(axis, s.out)) * thick + std::sqrt(std::max(0.0F, 1.0F - dot3(axis, s.out) * dot3(axis, s.out))) * w; const Float3 at = s.at + s.out * (reach * (1.0F - 2.0F * g.sunk)); if (at.y < 1.05F * (std::abs(axis.y) * thick + std::sqrt(std::max(0.0F, 1.0F - axis.y * axis.y)) * w)) continue;
                const int sheets = w > 0.2F * R_ ? 7 : 3; for (int i = 0; i < sheets; ++i) { Prism p; p.kind = 4; p.w = w * r(0.78F, 1.10F); p.l = 0.86F * thick / static_cast<float>(sheets); p.axis = axis; p.at = at + axis * (thick * ((2.0F * static_cast<float>(i) + 1.0F) / static_cast<float>(sheets) - 1.0F)) + (x * r(-1, 1) + z * r(-1, 1)) * (0.07F * w); p.code = static_cast<std::uint32_t>(r() * 4.0e9F); prisms_.push_back(p); }
                taken.add(s.at, w); ++made; misses = 0; continue;
            }
            Solid c; c.shape = g.shape; c.tint = static_cast<std::uint8_t>(g.tint); c.code = static_cast<std::uint32_t>(r() * 4.0e9F); c.y = axis; c.x = unit3(cross3(c.y, g.pose == 'l' ? s.out + any * 0.5F : Float3{r(-1, 1), r(-1, 1), r(-1, 1)})); c.z = cross3(c.x, c.y); c.half = Float3{w * r(0.9F, 1.1F), w * g.tall * r(0.85F, 1.2F), w * g.thin * r(0.9F, 1.1F)}; if (g.shape == 'h') c.half.z = c.half.x;
            const float reach = std::abs(dot3(c.x, s.out)) * c.half.x + std::abs(dot3(c.y, s.out)) * c.half.y + std::abs(dot3(c.z, s.out)) * c.half.z; c.at = s.at + s.out * (reach * (1.0F - 2.0F * g.sunk)); const auto low = [](const Solid& k) { return k.at.y - 0.92F * (std::abs(k.x.y) * k.half.x + std::abs(k.y.y) * k.half.y + std::abs(k.z.y) * k.half.z); }; if (g.pose == 'l' && !face_) for (const float e : {-0.85F, 0.85F}) for (int i = 0; i < 4 && body(c.at + c.y * (e * c.half.y)) > 0.6F * reach; ++i) c.half.y *= 0.8F; if (low(c) < 0.0F) continue; // stays in the face
            c.foot = s.at; c.out = s.out; c.light = s.light; c.large = w > 0.09F * R_; solids_.push_back(c); taken.add(s.at, w); ++made; misses = 0; if (w < 0.05F * R_ || g.shape == 'n' || g.shape == 'g') continue;
            // Large crystals are never one block: neighbours that share their axes stand out a little and make steps
            const int more = g.shape == 'h' ? 5 : g.shape == 'O' ? 9 : g.shape == 'b' ? 3 : c.large ? 4 : 1; for (int i = 0; i < more; ++i) {
                Solid k = c; k.code = static_cast<std::uint32_t>(r() * 4.0e9F); if (g.shape == 'h') { k.half = {c.half.x * r(0.72F, 1.12F), c.half.y * r(0.08F, 0.35F), 0}; k.half.z = k.half.x; const float turn = r(-0.05F, 0.05F); k.x = unit3(c.x + c.z * turn); k.z = cross3(k.x, k.y); k.at = c.at + c.y * (c.half.y * r(-1.05F, 1.05F)) + (c.x * r(-1, 1) + c.z * r(-1, 1)) * (0.12F * w); }
                else if (g.shape == 'b') { k.at = c.at + c.x * (c.half.x * r(-1.9F, 1.9F)) + c.z * (c.half.z * r(-0.5F, 0.5F)) + c.y * (c.half.y * r(-0.5F, 0.5F)); k.half = {c.half.x * r(0.3F, 0.8F), c.half.y * r(0.5F, 0.95F), c.half.z * r(0.6F, 1.0F)}; }
                else if (g.shape == 'O') { const float far = r(0.25F, 1.0F); k.at = c.at + unit3(c.x * 0.9F - c.y * 0.55F) * (far * 0.95F * w) + (c.y * r(-1, 1) + c.z * r(-1, 1)) * (0.14F * w); k.half = c.half * r(0.45F, 0.85F); }
                else { const float share = r(0.45F, 0.82F), out = 1.0F - share + r(0.02F, 0.09F); const int side = static_cast<int>(r() * 6.0F); const auto slide = [&](int a) { return side / 2 == a ? (side % 2 != 0 ? out : -out) : r(-1, 1) * (1.0F - share); }; k.half = c.half * share; k.at = c.at + c.x * (slide(0) * c.half.x) + c.y * (slide(1) * c.half.y) + c.z * (slide(2) * c.half.z); }
                if (low(k) >= 0.0F) solids_.push_back(k);
            }
        }
}

PlantInside Ore::inside(Float3 p) const { const Float3 q = p * (1.0F / R_); const float n = noise3(q * 26.0F, salt_ + 63U); if (body(p) > -0.01F * R_ || ore(q) < 0.0F) return {d_.metal * (0.75F + 0.25F * n), true, !kind_->pearly}; return {mix(d_.rock, d_.rock2, soft(0.35F, 0.65F, clouds3(q * 3.0F, salt_ + 61U))) * (0.8F + 0.4F * n), true}; }

void Ore::shade() {
    auto made = std::make_shared<OpenLight>(Float3{-1.9F, -0.05F, -1.6F} * R_, Float3{1.9F, 2.9F, 1.6F} * R_, 0.028F * R_); OpenLight& light = *made; light.fill([&](Float3 p) { return body(p) < 0.0F; });
    for (const Solid& s : solids_) { const float w = std::min({s.half.x, s.half.y, s.half.z}); if (s.shape == 'h') { for (int i = 0; i < 8; ++i) { const float a = kTurn * static_cast<float>(i) / 8.0F; light.rod(s.at + (s.x * std::cos(a) + s.z * std::sin(a)) * (0.5F * s.half.x), s.y, std::max(0.0F, s.half.y - 0.02F * R_), 0.36F * s.half.x * std::min(1.0F, 3.0F * s.half.y / s.half.x), 2U); } } else light.rod(s.at, s.y, std::max(0.0F, s.half.y - 0.6F * w), 0.8F * w, 2U); }
    for (const Prism& p : prisms_) light.rod(p.at, p.axis, p.l, p.w, 1U);
    light_ = std::move(made);
}

void Ore::build(Builder& b, int level) const {
    const float h = R_ * (film_ ? 0.0095F : 0.018F) * static_cast<float>(1 << (level + (level > 1 ? 1 : 0))), tile = this->tile(); const Float3 reach{0.12F + 1.1F * kind_->ext.x, 0.12F + 2.1F * kind_->ext.y, 0.12F + 1.1F * kind_->ext.z}, low = Float3{-reach.x, -0.05F, -reach.z} * R_, high = reach * R_; const OpenLight& light = *light_;
    geo::ProceduralShape shape; shape.min = v(low); shape.max = v(high); shape.distance = [this](geo::Vec3 p) { return body(f(p)); }; shape.look = [](geo::Vec3, geo::Vec3) { return geo::SurfaceLook{}; }; shape.steady = level < 2; const geo::PolygonMesh mesh = geo::build_polygons(shape, h, 6U);
    std::vector<Corner> points(mesh.positions.size()); std::vector<float> bare(points.size()); geo::build_detail::for_slices(static_cast<int>((points.size() + 511U) / 512U), 6U, [&](int block) { for (std::size_t i = static_cast<std::size_t>(block) * 512U; i < std::min(points.size(), (static_cast<std::size_t>(block) + 1U) * 512U); ++i) {
        Corner& c = points[i]; c.p = f(mesh.positions[i]); c.n = f(mesh.normals[i]); c.l = light.at(c.p, c.n); const Float3 q = c.p * (1.0F / R_); const float cloud = clouds3(q * 3.0F, salt_ + 61U), fine = clouds3(q * 11.0F, salt_ + 65U), grain = noise3(q * 34.0F, salt_ + 67U); bare[i] = ore(q);
        Float3 k = mix(d_.rock, d_.rock2, soft(0.35F, 0.65F, cloud + 0.3F * (fine - 0.5F))) * (0.74F + 0.30F * fine + 0.22F * grain); const float iron = soft(0.90F - 0.55F * d_.rust, 1.02F - 0.45F * d_.rust, clouds3(q * 2.7F, salt_ + 47U) + 0.45F * (clouds3(q * 11.0F, salt_ + 41U) - 0.5F) + 0.10F * d_.rust); k = mix(k, d_.rusty * (0.45F + 0.9F * fine + 0.3F * grain), std::min(0.95F, iron)); c.c = k;
    } });
    std::vector<Gather> stone, bright; for (int i = 0; i < 3; ++i) { stone.push_back({b.parts[kStone], {}}); bright.push_back({b.parts[kMassive], {}}); }
    for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
        Three t{points[mesh.triangles[i]], points[mesh.triangles[i + 1U]], points[mesh.triangles[i + 2U]]}; const Float3 n = cross3(t[1].p - t[0].p, t[2].p - t[0].p), a{std::abs(n.x), std::abs(n.y), std::abs(n.z)}; const std::size_t way = a.x > a.y && a.x > a.z ? 0U : a.y > a.z ? 1U : 2U; for (Corner& c : t) { c.u = (way == 0U ? c.p.z : c.p.x) / tile; c.v = (way == 1U ? c.p.z : c.p.y) / tile; }
        const float x = bare[mesh.triangles[i]], y = bare[mesh.triangles[i + 1U]], z = bare[mesh.triangles[i + 2U]]; const auto give = [&](Three k, bool in) { if (!in) { stone[way].add(k, 2.0F); return; } for (Corner& c : k) c.c = shine(d_.metal, c.l, clouds3(c.p * (4.0F / R_), salt_ + 71U)); bright[way].add(k, 1.0F); };
        if (std::min({x, y, z}) > 0.12F) give(t, false); else if (std::max({x, y, z}) < -0.12F) give(t, true); else split_by(t, [&](Float3 p) { return ore(p * (1.0F / R_)); }, 1.6F * h, false, give);
    }
    add_crystals(b, level, 0U);
}

void Ore::add_crystals(Builder& b, int level, std::uint32_t base) const {
    const float tile = this->tile(); const OpenLight* light = light_.get();
    // Crystals. Far away fewer, larger ones stand for all of them
    const std::array<float, 4> shares{1.0F, 0.80F, 0.34F, 0.12F}, grown{1.0F, 1.06F, 1.35F, 1.9F}; const auto far = static_cast<std::size_t>(std::clamp(level, 0, 3));
    in_blocks(b, solids_.size(), [&](Builder& b, std::size_t index) {
        Solid s = solids_[index]; if (!s.large) { if (chance(s.code + 11U) > shares[far]) return; s.half = s.half * grown[far]; } Rolls r{s.code}; const Float3 h2 = s.half; std::vector<std::array<float, 4>> planes; const auto side = [&](Float3 n, float d) { const Float3 m{n.x / h2.x, n.y / h2.y, n.z / h2.z}; const float l = length3(m); planes.push_back({m.x / l, m.y / l, m.z / l, d / l}); }; // `d`: where n.x = d, in shares of the half widths
        const auto sign = [](int k, int bit) { return (k & bit) != 0 ? -1.0F : 1.0F; };
        switch (s.shape) {
        case 'c': for (int k = 0; k < 6; ++k) { const float g = sign(k, 1); side(k < 2 ? Float3{g, 0, 0} : k < 4 ? Float3{0, g, 0} : Float3{0, 0, g}, 0.94F); } for (int k = 0; k < 8; ++k) if (r() < 0.35F) side({sign(k, 1), sign(k, 2), sign(k, 4)}, r(2.35F, 2.75F)); break;
        case 'o': case 'O': for (int k = 0; k < 8; ++k) side({sign(k, 1), sign(k, 2), sign(k, 4)}, r(0.90F, 1.10F)); for (int k = 0; k < 6; ++k) if (r() < 0.4F) { const float g = sign(k, 1); side(k < 2 ? Float3{g, 0, 0} : k < 4 ? Float3{0, g, 0} : Float3{0, 0, g}, r(0.82F, 1.0F)); } break;
        case 'y': for (int k = 0; k < 4; ++k) { const float a = sign(k, 1), c = sign(k, 2); side({2.0F * a, c, 0}, r(1.66F, 1.86F)); side({0, 2.0F * a, c}, r(1.66F, 1.86F)); side({c, 0, 2.0F * a}, r(1.66F, 1.86F)); } break;
        case 'h': for (int k = 0; k < 6; ++k) { const float a = kTurn * (static_cast<float>(k) + 0.5F) / 6.0F; side({std::cos(a), r(-0.02F, 0.02F), std::sin(a)}, r(0.72F, 0.90F)); } side({r(-0.02F, 0.02F), 1, 0}, 1.0F); side({r(-0.02F, 0.02F), -1, 0}, 1.0F); break;
        case 'b': for (int k = 0; k < 4; ++k) { const float g = sign(k, 1); side(k < 2 ? Float3{g, 0, 0} : Float3{0, 0, g}, 0.9F); side({sign(k, 1), 0, sign(k, 2)}, r(1.45F, 1.8F)); } side({r(-0.3F, 0.3F), 1, 0}, 0.95F); side({r(-0.3F, 0.3F), -1, 0}, 0.95F); break;
        case 'n': for (int k = 0; k < 4; ++k) side({sign(k, 1), 0.12F, sign(k, 2)}, 1.0F); side({0, 1, 0}, 1.0F); side({0, -1, 0}, 1.0F); break;
        case 't': for (int k = 0; k < 4; ++k) { side({sign(k, 1), 0, 0.72F * sign(k, 2)}, r(0.92F, 1.08F)); } side({0.12F, 1, 0.75F}, r(0.85F, 1.0F)); side({-0.12F, 1, -0.75F}, r(0.85F, 1.0F)); side({0, -1, 0.7F}, 0.95F); side({0, -1, -0.7F}, 0.95F); break;
        default: for (int k = 0; k < 10; ++k) { const float y = 1.0F - 2.0F * (static_cast<float>(k) + 0.5F) / 10.0F, a = 2.4F * static_cast<float>(k) + r(-0.4F, 0.4F), w = std::sqrt(1.0F - y * y); side({w * std::cos(a), y, w * std::sin(a)}, r(0.70F, 1.0F)); } break;
        }
        const float soil = face_ ? 0.25F * d_.rust : d_.rust * soft(0.10F, 0.0F, body(s.at) / R_ - 0.4F * std::min({h2.x, h2.y, h2.z}) / R_) * (kind_->pearly ? 0.75F : 0.35F); const Float3 own = kind_->pearly ? mix(mix({1.12F, 1.10F, 0.95F}, {0.74F, 0.60F, 0.42F}, soft(0.45F, 0.9F, chance(s.code + 21U))), {0.75F, 0.85F, 0.75F}, soft(0.7F, 0.9F, chance(s.code + 23U))) : Float3{1, 1, 1};
        for (const Face& face : faces_of(planes, 4.0F * std::max({h2.x, h2.y, h2.z}))) {
            const auto turn = [&](Float3 q) { return s.x * q.x + s.y * q.y + s.z * q.z; }; const Float3 n = turn(face.n); Float3 mid{0, 0, 0}; for (const Float3& p : face.ring) mid = mid + p; mid = s.at + turn(mid * (1.0F / static_cast<float>(face.ring.size()))); if (face_) { bool buried = true; const float deep = -0.35F * std::min({h2.x, h2.y, h2.z}) - 0.02F * R_; for (const Float3& p : face.ring) buried = buried && dot3(s.at + turn(p) - s.foot, s.out) < deep; if (buried) continue; } else if (body(mid) < -0.05F * R_) { bool buried = true; for (const Float3& p : face.ring) buried = buried && body(s.at + turn(p)) < -0.02F * R_; if (buried) continue; }
            const bool cap = std::abs(face.n.y) > 0.7F, lined = s.tint != 2U && (s.shape == 'b' || s.shape == 'n' || s.shape == 'O' || (s.shape == 'h' && !cap)); const std::uint32_t part = s.tint == 2U ? kPale : lined ? kLined : kFace; auto& to = b.parts[base + part]; const Float3 u = unit3(cross3(n, std::abs(dot3(n, s.y)) < 0.9F ? s.y : s.x)), w = cross3(n, u); const std::uint32_t code = mix_bits(s.code + static_cast<std::uint32_t>(floor_int(face.n.x * 50.0F) * 31 + floor_int(face.n.y * 50.0F) * 57 + floor_int(face.n.z * 50.0F) * 113));
            const float open = face_ ? s.light * (0.72F + 0.28F * dot3(n, unit3(s.out + Float3{0, 0.6F, 0}))) : light->at(mid, n, 1.0F), scale = 1.0F / (lined ? 0.45F * R_ : tile); Float3 color = s.tint == 2U ? d_.pale * (1.4F + 0.6F * chance(s.code + 7U)) : shine(s.tint == 1U ? d_.metal2 : d_.metal, open, chance(code + 3U)) * (0.82F + 0.28F * chance(code + 4U)); if (s.tint == 0U) color = Float3{color.x * own.x, color.y * own.y, color.z * own.z}; color = mix(color, d_.rusty, s.tint == 2U ? soil : 0.6F * soil); const bool along = s.shape == 'b' || s.shape == 'n'; const auto first = static_cast<std::uint32_t>(to.vertices.size());
            for (const Float3& q : face.ring) { const Float3 o = turn(q), p = s.at + o; const float a = dot3(o, u) * scale + chance(code), c = dot3(o, w) * scale + chance(code + 1U); to.vertices.push_back({p.x, p.y, p.z, pack_normal(n), along ? c : a, along ? a : c, pack_color(color, 0.0F), byte_of(std::clamp(face_ ? open * std::lerp(0.42F, 1.0F, soft(-0.02F * R_, 0.14F * R_, dot3(p - s.foot, s.out))) : open, 0.0F, 1.0F))}); }
            for (std::uint32_t i = 2; i < face.ring.size(); ++i) { const Float3 c = cross3(face.ring[i - 1U] - face.ring[0], face.ring[i] - face.ring[0]); if (dot3(c, face.n) > 0.0F) to.indices.insert(to.indices.end(), {first, first + i - 1U, first + i}); else to.indices.insert(to.indices.end(), {first, first + i, first + i - 1U}); }
        }
    });
}

std::vector<PlantMaterial> Ore::materials(std::uint32_t size) const {
    std::vector<PlantMaterial> out; const std::uint32_t s = salt_ + 301U; const float T = tile(), dull = 1.0F - d_.polish, metal = kind_->pearly ? 0.0F : 1.0F; const auto finish = [&](PlantMaterial m, float wax, float soak, bool shiny) { m.leaf = false; m.wax = wax; m.soak = soak; m.metal = shiny && metal > 0.5F; m.ages = false; out.push_back(std::move(m)); }; const float lines = std::ranges::any_of(solids_, [](const Solid& k) { return k.tint != 2U && (k.shape == 'b' || k.shape == 'n' || k.shape == 'O' || k.shape == 'h'); }) ? 1.0F : 0.0F, gloss = kind_->pearly ? 0.8F : 0.0F, deep = kind_->pearly ? 0.35F : 0.0F;
    if (face_) out.push_back(quartz_vein_material(size, salt_)); else finish(paint_material(size, 0.02F * R_, [&](float u, float w) { // rock and rust
        SurfaceTexel t; const float a = tile_clouds(u, w, 5, 5, s), b = tile_clouds(u, w, 18, 18, s + 3U), dot = tile_noise(u * 300.0F, w * 300.0F, 300, 300, s + 6U); const Cells g = tile_cells(u * 70.0F + 1.2F * (b - 0.5F), w * 70.0F, 70, 70, s + 8U, 0.95F), k = tile_cells(u * 24.0F + (b - 0.5F), w * 24.0F + (a - 0.5F), 24, 24, s + 11U, 0.95F); const float pit = k.code < 0.20F ? soft(0.40F, 0.10F, k.first) : 0.0F, crumb = soft(0.7F, 0.1F, g.first);
        const float bright = std::max(0.04F, 0.625F * (0.78F + 0.32F * (g.code - 0.5F) + 0.50F * (b - 0.5F) + 0.22F * (a - 0.5F) + 0.18F * (dot - 0.5F) + 0.16F * crumb) * (1.0F - 0.55F * pit)); t.color = {bright, bright, bright}; t.height = R_ * (0.010F * b + 0.008F * crumb + 0.0015F * dot - 0.014F * pit); t.roughness = g.code > 0.90F ? 0.32F : 0.86F; return t;
    }, T, T), 0.0F, 0.0F, false);
    finish(paint_material(size, 0.012F * R_, [&](float u, float w) { // massive ore: grains that each broke in steps of their own direction
        SurfaceTexel t; const float bend = tile_clouds(u, w, 7, 7, s + 21U) - 0.5F; const int n = std::max(6, static_cast<int>(kind_->grain * (face_ ? 1.6F : 1.0F) / d_.grain)); const auto cell = [&](int many, std::uint32_t q) { return tile_cells(u * static_cast<float>(many) + 1.1F * bend, w * static_cast<float>(many) + 0.6F * bend, many, many, q, 0.95F); }; const Cells big = cell(n, s + 23U), small = cell(n * 7 / 4, s + 27U); const bool large = big.code > 0.42F; const Cells& k = large ? big : small; const auto c = mix_bits(static_cast<std::uint32_t>(k.code * 1.0e6F) + s); const auto many = static_cast<float>(large ? n : n * 7 / 4);
        const float a = chance(c) * kTurn, x = (u * std::cos(a) + w * std::sin(a)) * many, y = (-u * std::sin(a) + w * std::cos(a)) * many, steps = 0.7F + 1.6F * chance(c + 1U), saw = x * steps - std::floor(x * steps), lean = (chance(c + 2U) - 0.5F) * 1.9F, line = noise3({x * 9.0F, y * 0.5F, 0.0F}, c & 0xFFFFU), gap = soft(0.10F, 0.0F, k.second - k.first), dot = tile_noise(u * 380.0F, w * 380.0F, 380, 380, s + 29U);
        const float tone = (0.40F + 0.66F * chance(c + 3U) + 0.14F * (line - 0.5F) + 0.08F * (dot - 0.5F)) * (1.0F - 0.6F * gap); t.color = {tone, tone, tone}; t.height = T / many * (lean * (saw - 0.5F) / steps + 0.10F * chance(c + 4U) + 0.012F * line - 0.05F * gap) + R_ * 0.002F * bend; t.roughness = std::clamp(0.20F + 0.62F * dull + 0.22F * (chance(c + 5U) - 0.4F) + 0.08F * line + 0.3F * gap, 0.05F, 0.95F); t.metal = metal; return t;
    }, T, T), gloss, deep, true);
    finish(paint_material(size, 0.012F * R_, [&](float u, float w) { // crystal faces: patches that grew apart, faint steps, scratches
        SurfaceTexel t; const float a = tile_clouds(u, w, 5, 5, s + 41U), b = tile_clouds(u, w, 24, 24, s + 43U), dot = tile_noise(u * 340.0F, w * 340.0F, 340, 340, s + 45U); const Cells k = tile_cells(u * 7.0F + 1.4F * (a - 0.5F), w * 7.0F + 0.9F * (b - 0.5F), 7, 7, s + 47U, 0.95F), chip = tile_cells(u * 22.0F, w * 22.0F, 22, 22, s + 49U, 0.95F); const auto c = mix_bits(static_cast<std::uint32_t>(k.code * 1.0e6F) + s);
        float scratch = 0.0F; for (const auto& [i, j, q] : {std::tuple{1.0F, 0.0F, 51U}, {1.0F, 1.0F, 53U}, {-1.0F, 2.0F, 55U}}) scratch = std::max(scratch, soft(0.80F, 0.94F, tile_noise((i * u + j * w) * 150.0F, (-j * u + i * w) * 7.0F, 150, 7, s + q)));
        const float pit = chip.code < 0.035F ? soft(0.30F, 0.08F, chip.first) : 0.0F, edge = soft(0.03F, 0.0F, k.second - k.first), patch = chance(c), step = (patch - 0.5F) * 0.010F; const float tone = 0.88F + 0.14F * (patch - 0.5F) + 0.12F * (b - 0.5F) + 0.06F * (dot - 0.5F) - 0.30F * pit - 0.10F * edge + 0.05F * scratch; t.color = {tone, tone, tone}; t.height = R_ * (step + 0.0045F * a + 0.0022F * b + 0.0003F * dot - 0.0012F * scratch - 0.0010F * pit);
        t.roughness = std::clamp(0.07F + 0.60F * dull + 0.20F * (patch - 0.5F) + 0.16F * (b - 0.5F) + (0.02F + 0.20F * std::clamp((7.0F - d_.hardness) / 6.0F, 0.0F, 1.0F)) * scratch + 0.3F * pit, 0.05F, 0.95F); t.metal = metal; return t;
    }, T, T), gloss, deep, true);
    finish(paint_material(lines > 0.0F ? size : 64U, 0.006F * R_, [&](float u, float w) { // striped faces: steps and edges of sheets
        SurfaceTexel t; const float shift = tile_clouds(u, w, 4, 4, s + 61U) - 0.5F; float height = 0.0F, tone = 0.0F; for (const auto& [many, share, q] : {std::tuple{30, 0.62F, 63U}, {84, 0.38F, 65U}}) { const float p = w * static_cast<float>(many) + 0.5F * shift + (tile_noise(u * 4.0F, w * static_cast<float>(many), 4, many, s + q) - 0.5F) * 0.8F; const float saw = p - std::floor(p); const auto lane = mix_bits(static_cast<std::uint32_t>((floor_int(p) + many * 4) % many) * 577U + s + q); height += 0.45F * R_ * share * (chance(lane) - 0.5F) * 1.1F * (saw - 0.5F) / static_cast<float>(many) + 0.0012F * R_ * share * chance(lane + 2U); tone += share * (0.55F + 0.60F * chance(lane + 1U)) * (1.0F - 0.4F * soft(0.90F, 1.0F, saw)); }
        const float fine = tile_noise(u * 60.0F, w * 260.0F, 60, 260, s + 67U); tone += 0.10F * (fine - 0.5F); t.color = {tone, tone, tone}; t.height = height; t.roughness = std::clamp(0.08F + 0.58F * dull + 0.12F * fine + 0.10F * (0.8F - tone), 0.05F, 0.95F); t.metal = metal; return t;
    }, 0.45F * R_, 0.45F * R_), gloss, deep, true);
    finish(paint_material(std::min(size, 1024U), 0.01F * R_, [&](float u, float w) { // pale grains
        SurfaceTexel t; const float a = tile_clouds(u, w, 12, 12, s + 71U), b = tile_clouds(u, w, 50, 50, s + 73U), bright = 0.5F * (0.86F + 0.24F * (a - 0.5F) + 0.24F * (b - 0.5F)); t.color = {bright, bright, bright}; t.height = R_ * (0.004F * a + 0.002F * b); t.roughness = 0.22F + 0.35F * b; return t;
    }, T, T), 0.3F, 0.5F, false);
    return out;
}
} // namespace dve::vegetation
