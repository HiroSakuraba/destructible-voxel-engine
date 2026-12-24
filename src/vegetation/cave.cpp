#include "cave.hpp"

#include <algorithm>
#include <memory>
#include <string_view>

#include "cutting.hpp"
#include "pocket.hpp"

#include "dve/geology/mineral_specimens.hpp"

namespace dve::vegetation {
namespace {
struct Style { // pools: only the chamber has them by itself
    const char* name; char room; float width, tall, deep, hill; // r closed room, s roof only, f floor only, b both
    float straws, icicles, stalactites, draperies, stalagmites, columns, flowstone, popcorn, shelves, blades;
    float tiers, flutes, knobs, wet, stain, white, glow; std::uint32_t calcite, calcite2, rust, rock, rock2; const char* posts; // which posts stand there
    float clouds{}, fringe{}, ridges{}, grapes{}, coat{}, crust{}, pearls{}, rafts{}, cracks{}, pools{}, depth{0.35F}, layers{}, pits{}, mud{-1};
};
constexpr Style K[] = {
    {"stalactites", 's', 3.4F, 2.4F, 2.0F, 0, 70, 240, 34, 3, 0, 0, 0, 0, 0, 0, 1, 1, .35F, .60F, .40F, .35F, .6F, 0xD9BE94, 0xEBDDC2, 0xA8662C, 0xA08460, 0x6E5A48, "t"},
    {"straws", 's', 3.4F, 2.2F, 2.2F, 0, 620, 60, 3, 0, 0, 0, 0, 500, 0, 0, 1, .5F, .3F, .50F, .55F, .60F, .8F, 0xE8DCC8, 0xF4EFE4, 0xB8703A, 0xB47E50, 0x8E4A30, "t"},
    {"draperies", 's', 3.4F, 2.3F, 2.0F, 0, 30, 90, 8, 26, 0, 0, 0, 0, 0, 0, 1, 1, .2F, .65F, .55F, .25F, .9F, 0xDCC6A2, 0xEFE4CE, 0xA4602E, 0x9A8468, 0x6A5A4C, "t"},
    {"stalagmites", 'f', 3.6F, 2.4F, 2.4F, .30F, 0, 0, 0, 0, 24, 0, 3, 0, 0, 0, 1, 1, .35F, .60F, .40F, .40F, .5F, 0xD4BC92, 0xE9DCC0, 0xA0602C, 0x8E6E48, 0x6A4E36, "tdtckd"},
    {"column", 'b', 3.0F, 3.4F, 2.2F, .22F, 60, 120, 12, 3, 9, 2, 2, 0, 0, 0, 1, 1, .35F, .55F, .45F, .30F, .5F, 0xD2B68A, 0xE8D9BC, 0xA05E2A, 0x92745A, 0x6A5444, "ttdk"},
    {"flowstone", 'f', 3.6F, 2.4F, 2.2F, .25F, 0, 0, 0, 0, 3, 0, 8, 0, 0, 0, .8F, 1.3F, .15F, .85F, .50F, .20F, .5F, 0xB88246, 0xD6B27C, 0x8E4818, 0x8A6E4E, 0x6A5442, "dt"},
    {"shelfstone", 'b', 2.6F, 1.35F, 1.9F, .04F, 200, 60, 2, 0, 3, 0, 0, 260, 6, 0, 1, .7F, .5F, .75F, .45F, .50F, .7F, 0xE2B45C, 0xF2E6C8, 0xB8782C, 0x9A7A5A, 0x6E5A48, "kd"},
    {"popcorn", 'f', 2.4F, 1.6F, 1.7F, .85F, 0, 0, 0, 0, 7, 0, 4, 15000, 0, 0, .7F, .5F, 1.1F, .20F, .40F, .45F, .4F, 0xDCC4A0, 0xEDE2CE, 0xA46A3A, 0x8A7258, 0x665444, "ck"},
    {"salt", 'b', 3.0F, 2.4F, 2.0F, .35F, 60, 0, 60, 0, 34, 0, 0, 5200, 0, 0, .5F, .1F, 1.4F, .20F, .10F, .85F, .8F, 0xE6E4E0, 0xF6F6F4, 0xC49A74, 0x8E5636, 0x4E4844, "kc"},
    {"gypsum", 's', 3.4F, 2.4F, 2.2F, 0, 20, 10, 12, 0, 0, 0, 0, 600, 0, 9, .5F, .4F, 1.1F, .20F, .10F, .80F, .8F, 0xE2DEDC, 0xF6F5F4, 0xB09070, 0x8C8078, 0x5E5450, "k"},
    {"chamber", 'r', 9.5F, 4.2F, 9.0F, .55F, 700, 1000, 100, 30, 46, 4, 11, 1400, 0, 0, 1, 1, .35F, .60F, .45F, .35F, .6F, 0xD6BC92, 0xEADCC0, 0xA05E2A, 0x94785A, 0x64503E, "tdtckt", 60, 1, 2, 2200, 0, .25F, 5, 7, .5F, 2},
    {"clouds", 's', 4.2F, 2.6F, 2.8F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, .1F, .30F, .30F, .12F, .4F, 0xB98C5E, 0xD9BC96, 0x9A5C30, 0x94704C, 0x6A4C36, "d", 210},
    {"fringe", 's', 3.4F, 2.4F, 2.0F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, .4F, .55F, .45F, .08F, .5F, 0xC07A2E, 0xDDA252, 0x8E4A18, 0x8A5C30, 0x5E3E24, "d", 0, 4},
    {"grapes", 'r', 6.4F, 2.6F, 6.0F, .16F, 40, 160, 22, 0, 30, 0, 0, 0, 0, 0, .5F, .3F, .2F, .80F, .35F, .10F, .8F, 0xC8893A, 0xE9C382, 0xA8541E, 0x7A6850, 0x5A4C3E, "kkd", 0, 0, 8, 17000, 0, 0, 0, 14, 1, 1, .15F},
    {"bottlebrush", 'r', 5.2F, 2.6F, 5.0F, .10F, 0, 60, 16, 0, 0, 0, 0, 0, 0, 0, 1, .7F, .3F, .75F, .40F, .10F, .7F, 0xC07838, 0xE6B074, 0x9C4A1C, 0x8C7862, 0x5C4A3C, "k", 0, 0, 0, 0, 1, 0, 0, 5, .3F, 1},
    {"crust", 'f', 3.2F, 1.6F, 2.6F, .10F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, .5F, .25F, .35F, .60F, .5F, 0xD8C2A0, 0xF0E8DA, 0xA4683A, 0x8E6A48, 0x644A36, "d", 0, 0, 0, 0, 0, 1, 9, 0, 0},
    {"silt", 'r', 9.0F, 2.1F, 8.0F, .35F, 30, 200, 34, 0, 26, 3, 0, 0, 0, 0, .5F, .6F, .5F, .10F, .25F, .25F, .3F, 0xC2A07A, 0xE0CDB0, 0x94603C, 0xB09474, 0x7C6450, "kcd", 0, 0, 0, 0, 0, 0, 0, 0, .15F, 0, .35F, 0, 1, 1},
    {"bedrock", 'r', 8.0F, 3.4F, 7.0F, .12F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, .1F, .12F, .30F, .10F, .3F, 0xC8AE8C, 0xE4D6BE, 0x9A5430, 0x9C7456, 0x6E6A64, "d", 0, 0, 0, 0, 0, 0, 0, 0, .10F, 0, .35F, 1, .2F, .95F},
};
constexpr std::uint32_t kRock = 0U, kFlow = 1U, kSheet = 2U, kKnob = 3U, kCrystal = 4U, kFloor = 5U, kSmooth = 6U; constexpr float kTile = 1.2F, kFlowTile = 0.5F;
bool falls_down(char form) { return form == 'h' || form == 's' || form == 'g' || form == 'm'; }
float hash(std::uint32_t a, int b) { return chance(mix_bits(a + static_cast<std::uint32_t>(b + 4096) * 2654435761U)); }
} // namespace
std::vector<std::string> cave_names() { std::vector<std::string> out; for (const Style& s : K) out.emplace_back(s.name); return out; }

bool Cave::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    const auto it = std::find_if(std::begin(K), std::end(K), [&](const Style& s) { return name == s.name; });
    if (it == std::end(K)) { std::string known; for (const Style& s : K) known += std::string(known.empty() ? "" : ", ") + s.name; set_error(error, "no cave formation is called '" + name + "'; there are " + known); return false; }
    const Style& s = *it; Dials& d = d_; room_ = s.room; film_ = film; salt_ = (seed * 877U + 31U) & 0xFFFFFU; for (const char c : name) salt_ = (salt_ * 31U + static_cast<std::uint32_t>(c)) & 0xFFFFFU;
    d.width = s.width; d.tall = s.tall; d.deep = s.deep; d.hill = s.hill; d.straws = s.straws; d.icicles = s.icicles; d.stalactites = s.stalactites; d.draperies = s.draperies; d.stalagmites = s.stalagmites; d.columns = s.columns; d.flowstone = s.flowstone; d.popcorn = s.popcorn; d.shelves = s.shelves; d.blades = s.blades;
    d.tiers = s.tiers; d.flutes = s.flutes; d.knobs = s.knobs; d.wet = s.wet; d.stain = s.stain; d.white = s.white; d.glow = s.glow; d.calcite = hex(s.calcite); d.calcite2 = hex(s.calcite2); d.rust = hex(s.rust); d.rock = hex(s.rock); d.rock2 = hex(s.rock2);
    if (!take_number(settings, "size", d.size, 0.05F, 10, error) || !take_number(settings, "width", d.width, 0.5F, 40, error) || !take_number(settings, "tall", d.tall, 0.3F, 20, error) || !take_number(settings, "deep", d.deep, 0.5F, 40, error) || !take_number(settings, "hill", d.hill, 0, 10, error) ||
        !take_number(settings, "straws", d.straws, 0, 6000, error) || !take_number(settings, "icicles", d.icicles, 0, 4000, error) || !take_number(settings, "stalactites", d.stalactites, 0, 800, error) || !take_number(settings, "draperies", d.draperies, 0, 200, error) || !take_number(settings, "stalagmites", d.stalagmites, 0, 800, error) || !take_number(settings, "columns", d.columns, 0, 60, error) || !take_number(settings, "flowstone", d.flowstone, 0, 600, error) || !take_number(settings, "popcorn", d.popcorn, 0, 40000, error) || !take_number(settings, "shelves", d.shelves, 0, 60, error) || !take_number(settings, "blades", d.blades, 0, 80, error) ||
        !take_number(settings, "wall", d.wall, 0, 1, error) || !take_number(settings, "stretch", d.length, 0.1F, 4, error) || !take_number(settings, "thick", d.thick, 0.2F, 4, error) || !take_number(settings, "tiers", d.tiers, 0, 2, error) || !take_number(settings, "flutes", d.flutes, 0, 2, error) || !take_number(settings, "knobs", d.knobs, 0, 2, error) || !take_number(settings, "rough", d.rough, 0, 2, error) || !take_number(settings, "wet", d.wet, 0, 1, error) || !take_number(settings, "stain", d.stain, 0, 1, error) || !take_number(settings, "white", d.white, 0, 1, error) || !take_number(settings, "glow", d.glow, 0, 1, error) ||
        !take_color(settings, "calcite_color", d.calcite, error) || !take_color(settings, "calcite_color2", d.calcite2, error) || !take_color(settings, "rust_color", d.rust, error) || !take_color(settings, "rock_color", d.rock, error) || !take_color(settings, "rock_color2", d.rock2, error)) return false;

    d.clouds = s.clouds; d.fringe = s.fringe; d.ridges = s.ridges; d.grapes = s.grapes; d.coat = s.coat; d.crust = s.crust; d.pearls = s.pearls; d.rafts = s.rafts; d.cracks = s.cracks; d.layers = s.layers; d.pits = s.pits; d.silt = hex(name == "silt" ? 0xB48E66U : name == "bedrock" ? 0x84573EU : 0x8C8A82U); const bool lined = settings.contains("coat_level");
    if (!take_number(settings, "clouds", d.clouds, 0, 1500, error) || !take_number(settings, "fringe", d.fringe, 0, 12, error) || !take_number(settings, "ridges", d.ridges, 0, 24, error) || !take_number(settings, "grapes", d.grapes, 0, 40000, error) || !take_number(settings, "grape_size", d.grapeSize, 0.3F, 3, error) || !take_number(settings, "coat", d.coat, 0, 1, error) || (settings.contains("coat_level") && !take_number(settings, "coat_level", d.coatLevel, 0.1F, 20, error)) || !take_number(settings, "crust", d.crust, 0, 1, error) || !take_number(settings, "pearls", d.pearls, 0, 400, error) || !take_number(settings, "rafts", d.rafts, 0, 300, error) || !take_number(settings, "cracks", d.cracks, 0, 1, error) || !take_number(settings, "scallops", d.scallops, 0, 3, error) || !take_number(settings, "layers", d.layers, 0, 1, error) || !take_number(settings, "pits", d.pits, 0, 1, error) || !take_color(settings, "silt_color", d.silt, error)) return false;
    d.mud = s.mud < 0.0F ? d.cracks : s.mud; if (!take_number(settings, "silt", d.mud, 0, 1, error)) return false;
    d.pools = s.pools; d.poolDepth = s.depth; d.water = hex(0xA6E6D2);
    if (!take_number(settings, "pools", d.pools, 0, 12, error) || !take_number(settings, "pool_size", d.poolSize, 0.2F, 2, error) || !take_number(settings, "pool_depth", d.poolDepth, 0.05F, 3, error) || !take_number(settings, "murk", d.murk, 0, 1, error) || !take_number(settings, "ripples", d.ripples, 0, 1, error) || !take_color(settings, "water_color", d.water, error)) return false;
    if (d.pools >= 1.0F && room_ == 's' && d.wall < 0.5F) { set_error(error, "pools need a floor: add wall=1"); return false; }
    if (d.wall >= 0.5F) { room_ = 'r'; if (s.room != 'r') { d.width *= 1.35F; d.deep *= 1.6F; } }

    // ---- What grows where ----
    Rolls r{salt_ + 5U}; const float a = 0.5F * d.width, b = 0.5F * d.deep; const bool roof = room_ != 'f', floor = room_ != 's'; Crowd up, down;
    const auto spot = [&](float inner, bool lines) { Float3 p; for (int i = 0; i < 40; ++i) { const float t = r() * kTurn, k = inner * std::sqrt(r()); p = {a * k * std::cos(t), 0, b * k * std::sin(t)}; if (room_ == 'r' && p.z > 0.45F * b) continue; if (!lines) break; // water comes along cracks in the roof
            const float c = std::abs(clouds3(p * 1.3F, salt_ + 11U) - 0.5F); if (r() < 0.10F + soft(0.09F, 0.01F, c)) break; } return p; };
    Rolls wr{salt_ + 91U}; // of their own, so that the rest stays where it was
    for (int i = 0, tries = 0; i < static_cast<int>(d.pools) && tries < 200; ++tries) {
        Pool p; const float t = wr() * kTurn, k = 0.70F * std::sqrt(wr()), s2 = d.poolSize * (i == 0 ? 1.0F : wr(0.25F, 0.50F)); p.x = i == 0 ? 0.08F * a : a * k * std::cos(t); p.z = i == 0 ? (room_ == 'r' ? 0.42F * b : 0.05F * b) : b * k * std::sin(t); p.rx = std::min(0.46F * s2, 0.60F) * a; p.rz = std::min((room_ == 'r' ? 0.27F : 0.46F) * s2, 0.55F) * b; p.code = salt_ + 93U + static_cast<std::uint32_t>(i);
        const auto held = [&] { for (int j = 0; j < 16; ++j) { const float u = kTurn * static_cast<float>(j) / 16.0F, x = (p.x + 1.3F * p.rx * std::cos(u)) / a, z = (p.z + 1.3F * p.rz * std::sin(u)) / b; if (x * x + z * z > 0.58F) return false; } return true; };
        for (int j = 0; j < 40 && !held(); ++j) { p.rx *= 0.95F; p.rz *= 0.95F; p.x *= 0.98F; p.z *= 0.98F; } // the ground holds it on all sides
        bool apart = true; for (const Pool& q : pools_) { const float dx = (p.x - q.x) / (p.rx + q.rx), dz = (p.z - q.z) / (p.rz + q.rz); apart = apart && dx * dx + dz * dz > 1.9F; } if (!apart) continue; pools_.push_back(p); ++i;
    }
    const auto code = [&] { return static_cast<std::uint32_t>(r() * 4.0e9F); };
    const auto room = [&](Float3 p) { return floor && roof ? ceiling(p.x, p.z) - ground(p.x, p.z) : d.tall; };
    const auto post = [&](Float3 p, char form, float h, float w) { Piece q; q.form = form; q.at = {p.x, ground(p.x, p.z) - 0.06F - 0.3F * w, p.z}; q.l = h + 0.06F + 0.3F * w; q.r = w; q.code = code(); q.turn = r() * kTurn; q.flutes = std::max(5, static_cast<int>(kTurn * w / (form == 'b' ? 0.085F + 0.04F * w : 0.030F + 0.07F * w) * r(0.8F, 1.2F))); // heights where the tiers begin, from the top
        const float each = form == 'k' ? 1.1F : form == 'c' ? 1.0F : form == 'b' ? 0.42F : form == 'C' ? 0.85F : 0.85F; for (float y = q.l; y > 0.0F;) { q.steps.push_back(y); y -= w * each * r(0.45F, 1.5F); } q.steps.push_back(-1.0F); pieces_.push_back(std::move(q)); };
    const auto hang = [&](Float3 p, char form, float l, float w) { Piece q; q.form = form; q.at = {p.x, ceiling(p.x, p.z) + 0.05F + (form == 's' ? 0.3F : 1.3F) * w, p.z}; q.l = l + q.at.y - ceiling(p.x, p.z); q.r = w; q.code = code(); q.turn = r() * kTurn; q.flutes = std::max(4, static_cast<int>(kTurn * w / (0.030F + 0.12F * w) * r(0.8F, 1.2F))); pieces_.push_back(std::move(q)); };
    const float grand = std::clamp(d.tall / 2.4F, 0.3F, 2.2F);
    if (roof && floor) for (int i = 0, tries = 0; i < static_cast<int>(d.columns) && tries < 400; ++tries) {
        Float3 p = spot(0.72F, false); if (wet(p.x, p.z, 1.3F)) continue; if (i == 0 && room_ == 'b') p = {-0.10F * a, 0, -0.05F * b}; const float h = room(p), w = d.thick * grand * (i == 0 ? 0.24F : r(0.09F, 0.20F)); if (h < 0.5F || !down.room(p, w, 1.1F)) continue; down.add(p, w); up.add(p, w); post(p, 'C', h + 0.12F + 1.1F * w, w); ++i;
    }
    if (floor) for (int i = 0, tries = 0; i < static_cast<int>(d.shelves) && tries < 400; ++tries) { const Float3 p = i == 0 ? Float3{0, 0, 0.1F * b} : spot(0.72F, false); const float w = d.thick * r(0.16F, 0.34F) * (i == 0 ? 1.3F : 1.0F); if (!down.room(p, w, 0.72F)) continue; down.add(p, w); post(p, 'p', 0.34F, w); pieces_.back().l = (pools_.empty() ? 0.40F : level() + 0.022F) - pieces_.back().at.y + 0.02F * r(-0.3F, 0.3F); pieces_.back().steps.clear(); ++i; } // all of them end at the old water line
    std::vector<Float3> drips;
    if (roof) {
        for (int i = 0, tries = 0; i < static_cast<int>(d.stalactites) && tries < 8000; ++tries) { const Float3 p = spot(0.86F, true); const float k = std::pow(r(), 1.8F), w = d.thick * grand * std::lerp(0.026F, 0.115F, k), l = std::min(d.length * grand * std::lerp(0.30F, 1.30F, std::sqrt(k)) * r(0.6F, 1.15F), 0.78F * room(p)); if (!up.room(p, w, 0.75F)) continue; up.add(p, 0.7F * w); mounds_.push_back({p.x, p.z, 2.4F * w, 0.8F * w}); hang(p, 'h', l, w); if (k > 0.25F) drips.push_back(p); ++i;
            for (int kids = k > 0.12F ? static_cast<int>(r(2.0F, 7.5F)) : 0; kids > 0; --kids) { const float t = r() * kTurn, far = w * r(0.7F, 1.9F), kw = w * r(0.28F, 0.62F); const Float3 at{p.x + far * std::cos(t), 0, p.z + far * std::sin(t)}; hang(at, 'h', l * r(0.25F, 0.80F), kw); up.add(at, 0.6F * kw); } }
        for (int i = 0, tries = 0; i < static_cast<int>(d.icicles) && tries < 9000; ++tries) { const Float3 p = spot(0.92F, true); const float w = d.thick * (0.009F + 0.026F * std::pow(r(), 1.7F)); if (!up.room(p, w, 0.55F)) continue; up.add(p, w); hang(p, 'h', d.length * w * r(6.0F, 15.0F), w); ++i; }
        for (int i = 0, tries = 0; i < static_cast<int>(d.straws) && tries < 20000; ++tries) { const Float3 p = spot(0.92F, true); const float w = d.thick * r(0.0030F, 0.0058F), l = d.length * grand * (0.05F + 0.75F * std::pow(r(), 2.6F)); if (!up.room(p, 3.0F * w, 0.7F)) continue; up.add(p, 3.0F * w); hang(p, 's', std::min(l, 0.8F * room(p)), w); ++i; }
        for (std::size_t i = 0, all = pieces_.size(); i < all; ++i) if (pieces_[i].form == 'p') { const Piece q = pieces_[i]; for (int n = static_cast<int>(r(4.0F, 9.0F)); n > 0; --n) { const float t = r() * kTurn, k = 0.62F * q.r * std::sqrt(r()); const Float3 p{q.at.x + k * std::cos(t), 0, q.at.z + k * std::sin(t)}; const float w = d.thick * r(0.0055F, 0.0095F); hang(p, 's', 1.0F, w); Piece& s2 = pieces_.back(); s2.l = (s2.at.y - (q.at.y + q.l)) * (r() < 0.6F ? 1.0F : r(0.6F, 0.97F)); } }
        for (int i = 0; i < static_cast<int>(d.draperies);) { // several side by side, each a little shorter than the one before
            const Float3 p = spot(0.66F, false); const float turn = 0.9F + 3.6F * (clouds3(p * 0.6F, salt_ + 13U) - 0.5F) + r(-0.35F, 0.35F), wide = grand * r(0.35F, 0.80F), drop = std::min(d.length * grand * r(0.45F, 1.05F), 0.72F * room(p)); mounds_.push_back({p.x, p.z, 0.55F * wide, 0.16F * grand});
            for (int n = static_cast<int>(r(2.0F, 6.5F)); n > 0 && i < static_cast<int>(d.draperies); --n, ++i) { Sheet q; const float off = static_cast<float>(n) * grand * r(0.07F, 0.13F); q.at = p + Float3{-std::sin(turn) * off + r(-0.12F, 0.12F), 0, std::cos(turn) * off}; q.turn = turn + r(-0.16F, 0.16F); q.wide = wide * r(0.65F, 1.15F); q.drop = drop * r(0.55F, 1.05F); q.code = code(); q.folds = q.wide / grand * r(4.5F, 9.0F); sheets_.push_back(q); }
        }
        for (int i = 0, tries = 0; i < static_cast<int>(d.blades) && tries < 400; ++tries) { // a white body that ends in a bush of flat crystals
            const Float3 p = spot(0.72F, false); const float w = grand * r(0.07F, 0.13F), l = std::min(d.length * grand * r(0.35F, 0.95F), 0.7F * room(p)); if (!up.room(p, w, 1.6F)) continue; up.add(p, 1.6F * w); hang(p, 'g', l, w); ++i; const Float3 end{p.x, ceiling(p.x, p.z) - l, p.z};
            for (int k = 0; k < 120; ++k) { const float t = r() * kTurn, out = std::sqrt(r()), y = std::pow(r(), 1.6F); const Float3 way = unit3({std::cos(t) * out * 1.1F, -0.35F - 0.9F * r(), std::sin(t) * out * 1.1F}); Blade c; c.at = end + Float3{std::cos(t) * w * 0.5F * out, y * 0.62F * l, std::sin(t) * w * 0.5F * out}; c.way = way; c.side = unit3(cross3(way, {r(-1, 1), r(-1, 1), r(-1, 1)})); c.l = l * r(0.12F, 0.42F) * (1.0F - 0.5F * y); c.w = c.l * r(0.10F, 0.17F); c.code = code(); blades_.push_back(c); }
        }
    }
    if (floor) {
        const std::string_view posts = s.posts; const auto stand = [&](Float3 p, float k) { if (wet(p.x, p.z, 1.12F) && chance(static_cast<std::uint32_t>(p.x * 9000.0F) ^ 77U) < 0.85F) return false; const char form = posts[static_cast<std::size_t>(r() * static_cast<float>(posts.size())) % posts.size()]; const float w = d.thick * grand * std::lerp(0.045F, 0.17F, k) * (form == 'k' ? 0.42F : form == 'd' ? 0.85F : 1.0F), h = std::min(d.length * w * (form == 'k' ? r(6.0F, 13.0F) : form == 'd' ? r(2.0F, 4.2F) : r(3.2F, 6.8F)), 0.72F * room(p)); if (!down.room(p, w, 0.74F)) return false; down.add(p, w); post(p, form, h, w); return true; };
        int made = 0; for (const Float3& p : drips) if (made < static_cast<int>(d.stalagmites) && stand(p, r(0.5F, 1.0F))) ++made; // under what drips
        for (int tries = 0; made < static_cast<int>(d.stalagmites) && tries < 6000; ++tries) if (stand(spot(room_ == 'r' ? 0.84F : 0.80F, false), std::pow(r(), 1.5F))) ++made;
        Crowd bells; for (int i = 0, tries = 0; i < static_cast<int>(d.flowstone) && tries < 4000; ++tries) { // broad bodies that run into each other, along the wall in a room
            Float3 p = spot(0.97F, false); if (room_ == 'r') { const float t = kTurn * (0.5F + 0.5F * r()), k = r(0.80F, 0.97F); p = {a * k * std::cos(t), 0, b * k * std::sin(t)}; } if (wet(p.x, p.z, 1.4F)) continue; const bool main = i == 0 && name == "flowstone"; if (main) p = {-0.05F * a, 0, -0.25F * b}; const float w = d.thick * grand * (main ? 0.85F : room_ == 'r' ? r(0.28F, 0.60F) : name == "flowstone" ? r(0.36F, 0.62F) : r(0.16F, 0.30F)); if (!bells.room(p, w, name == "flowstone" ? 0.27F : 0.45F)) continue; bells.add(p, w); post(p, 'b', std::min(main ? 0.92F * d.tall : w * r(1.0F, 2.6F), 0.9F * room(p)), w); ++i;
        }
    }
    if (!lined) d.coatLevel = (pools_.empty() ? 0.1F : level()) + 0.50F * d.tall; // where it usually is
    encrust();
    // Light, then popcorn on whatever faces the open
    const float cell = std::max(0.022F, std::max(d.width, d.deep) / 190.0F); auto made = std::make_shared<OpenLight>(Float3{-a * 1.1F, -0.3F, -b * 1.1F}, Float3{a * 1.1F, d.tall + 0.9F, b * 1.1F}, cell); made->fill([&](Float3 p) { return rock(p); });
    for (const Piece& p : pieces_) { const int n = std::max(1, static_cast<int>(p.l / (1.5F * cell))); for (int i = 0; i < n; ++i) { const float v = (static_cast<float>(i) + 0.5F) / static_cast<float>(n); const Float3 x = on(p, 0.0F, v), y = on(p, 0.5F, v); made->rod((x + y) * 0.5F, {0, 1, 0}, 0.0F, 0.40F * length3(x - y), 2U); } }
    for (const Sheet& q : sheets_) for (int i = 0; i <= 24; ++i) for (int j = 0; j <= 16; ++j) made->rod(fold(q, static_cast<float>(i) / 24.0F, static_cast<float>(j) / 16.0F), {0, 1, 0}, 0.0F, 0.35F * cell, 1U);
    light_ = std::move(made);
    const float every = std::max(static_cast<float>(pieces_.size()), 1.0F); for (int i = 0, tries = 0; i < static_cast<int>(d.popcorn) && tries < static_cast<int>(d.popcorn) * 14; ++tries) {
        Float3 p; const bool body = name == "salt" || name == "gypsum" ? r() < 0.62F : r() < 0.22F; if (body && !pieces_.empty()) { const Piece& q = pieces_[static_cast<std::size_t>(r() * every) % pieces_.size()]; if (q.form == 's') continue; p = on(q, r(), r(0.05F, 0.97F)); } else { p = spot(room_ == 'r' ? 0.99F : 0.96F, false); p.y = floor && (!roof || r() < 0.6F) ? ground(p.x, p.z) : ceiling(p.x, p.z); }
        if (p.y < level() && wet(p.x, p.z, 1.05F)) continue; if (clouds3(p * 2.4F, salt_ + 15U) < 0.58F - 0.16F * std::min(d.knobs, 1.2F)) continue; Knob k; k.at = p; k.r = 0.007F + 0.021F * std::pow(r(), 1.8F); k.code = code(); knobs_.push_back(k); ++i; if (r() < 0.75F) { const int more = static_cast<int>(r(1, 5)); for (int m = 0; m < more && i < static_cast<int>(d.popcorn); ++m, ++i) { Knob c = k; c.at = k.at + unit3({r(-1, 1), r(-1, 1), r(-1, 1)}) * (1.1F * k.r); c.r = k.r * r(0.5F, 0.95F); c.code = code(); knobs_.push_back(c); } }
    }
    return true;
}

// ---- The rock ------------------------------------------------------------------------------------------------------
float Cave::round(float x, float z) const noexcept { const float u = x / (0.5F * d_.width), w = z / (0.5F * d_.deep), a = std::atan2(w, u), edge = 1.0F + 0.16F * d_.rough * (noise3({std::cos(a) * 1.6F, std::sin(a) * 1.6F, 3.0F}, salt_ + 21U) - 0.5F); return std::sqrt(u * u + w * w) / edge; }
Cave::Bed Cave::bed(Float3 p) const noexcept { // sheets of uneven thickness that dip a little
    const float y = p.y + 0.10F * p.x - 0.05F * p.z + 0.10F * (noise3(p * 0.9F, salt_ + 101U) - 0.5F) + 0.02F * (noise3(p * 5.0F, salt_ + 103U) - 0.5F); const float s = 3.4F * y + 1.6F * noise3({0.0F, 1.7F * y, 0.0F}, salt_ + 105U), fine = 4.0F * s; const int i = static_cast<int>(std::floor(s)), j = static_cast<int>(std::floor(fine)); const float in = s - std::floor(s), in2 = fine - std::floor(fine), worn = 0.35F * (clouds3({p.x * 2.2F, 5.0F * s, p.z * 2.2F}, salt_ + 107U) - 0.5F);
    Bed b; b.gap = std::max(soft(0.13F, 0.0F, in) * (hash(salt_ + 109U, i) < 0.6F ? 1.0F : 0.25F), 0.45F * soft(0.25F, 0.0F, in2) * (hash(salt_ + 111U, j) < 0.5F ? 1.0F : 0.0F)); b.out = 0.42F * (hash(salt_ + 113U, i) - 0.5F) + 0.10F * (hash(salt_ + 115U, j) - 0.5F) + worn * 0.4F + 0.14F * b.gap; b.tone = 0.65F * hash(salt_ + 117U, i) + 0.35F * hash(salt_ + 119U, j); return b;
}
float Cave::bulge(Float3 p, float k, bool high) const noexcept { return soft(0.80F, 1.0F, k) * d_.rough * (0.55F * (clouds3(p * 0.9F, salt_ + 37U) - 0.5F) + 0.20F * (clouds3(p * 2.7F, salt_ + 39U) - 0.5F)) + (d_.layers > 0.0F && high ? d_.layers * soft(0.62F, 0.86F, k) * soft(1.0F, 0.985F, k) * bed(p).out : 0.0F); }
float Cave::mounds(float x, float z) const noexcept { // round lumps that melt into each other, small ones between and upon the large
    float all = 0.0F; const float wide = room_ == 'r' ? 2.2F : 1.0F; for (int pass = 0; pass < (room_ == 'r' ? 1 : 2); ++pass) {
        const float s = wide * (pass == 0 ? 0.090F : 0.034F), u = x / s, w = z / s; const int iu = static_cast<int>(std::floor(u)), iw = static_cast<int>(std::floor(w)); float sum = 0.0F;
        for (int j = iw - 1; j <= iw + 1; ++j) for (int i = iu - 1; i <= iu + 1; ++i) { const std::uint32_t c = salt_ + 131U + static_cast<std::uint32_t>(pass) + static_cast<std::uint32_t>(i + 5000) * 73856093U + static_cast<std::uint32_t>(j + 5000) * 19349663U; const float du = u - static_cast<float>(i) - 0.1F - 0.8F * chance(c + 7U), dw = w - static_cast<float>(j) - 0.1F - 0.8F * chance(c + 11U), r = std::lerp(0.38F, 0.95F, chance(c + 13U)), q = (du * du + dw * dw) / (r * r); if (q < 1.0F) { const float h = r * std::pow(1.0F - q, 0.8F); sum += h * h * h; } }
        const float coarse = clouds3({x * 1.8F, 2.0F, z * 1.8F}, salt_ + 87U); all += s * std::cbrt(sum) * (pass == 0 ? 0.34F + 0.26F * coarse : 0.75F * soft(0.35F, 0.62F, coarse));
    } return all;
}
float Cave::ceiling(float x, float z) const noexcept {
    const float k = std::min(round(x, z), 1.0F), e = std::pow(1.0F - std::pow(k, 3.0F), 0.36F); const Float3 p{x, 7.0F, z}; const float bumps = d_.rough * (0.42F * (clouds3(p * 0.8F, salt_ + 23U) - 0.5F) + 0.18F * (clouds3(p * 2.6F, salt_ + 25U) - 0.5F) + 0.05F * (clouds3(p * 9.0F, salt_ + 27U) - 0.5F));
    float low = 0.0F; for (const Mound& m : mounds_) { const float dx = x - m.x, dz = z - m.z, q = (dx * dx + dz * dz) / (m.r * m.r); if (q < 4.0F) { const float t = 1.0F - 0.25F * q; low += m.h * t * t * t; } } low = 0.6F * d_.tall * (1.0F - std::exp(-low / (0.6F * d_.tall)));
    const float eaten = d_.pits > 0.0F ? d_.pits * (0.16F * std::pow(1.0F - 2.0F * std::abs(clouds3(p * 1.9F, salt_ + 121U) - 0.5F), 4.0F) + 0.050F * std::pow(1.0F - 2.0F * std::abs(noise3(p * 6.0F, salt_ + 123U) - 0.5F), 2.0F) - 0.12F) : 0.0F; // hollows that water ate, with sharp rims between them
    return (room_ == 'r' ? d_.tall * (0.34F + 0.66F * e) + 2.0F * e * bumps - std::min(1.0F, 2.0F * e) * eaten : d_.tall + 0.20F * (1.0F - e) + 0.8F * e * bumps) - e * low;
}
float Cave::shore(const Pool& p, float x, float z) const noexcept { const float u = (x - p.x) / p.rx, w = (z - p.z) / p.rz, t = std::atan2(w, u); return std::sqrt(u * u + w * w) / (1.0F + 0.40F * (noise3({1.5F * std::cos(t), 1.5F * std::sin(t), 2.0F}, p.code) - 0.5F) + 0.07F * (noise3({7.0F * std::cos(t), 7.0F * std::sin(t), 5.0F}, p.code) - 0.5F)); }
bool Cave::wet(float x, float z, float far) const noexcept { for (const Pool& p : pools_) if (shore(p, x, z) < far) return true; return false; }
float Cave::ground(float x, float z) const noexcept {
    const float k = std::min(round(x, z), 1.0F), e = std::pow(1.0F - std::pow(k, 3.0F), 0.36F); const Float3 p{x, 1.0F, z}; const float low = clouds3(p * 0.9F, salt_ + 31U), bumps = d_.rough * (0.13F * (clouds3(p * 2.4F, salt_ + 33U) - 0.5F) + 0.030F * (clouds3(p * 9.0F, salt_ + 35U) - 0.5F));
    const float base = pools_.empty() ? 0.0F : d_.poolDepth, dome = std::pow(std::max(0.0F, 1.0F - k * k), 0.75F);
    float g = room_ == 'r' ? std::max(d_.tall * 0.34F, base) * (1.0F - e) + e * (0.10F + base + bumps + d_.hill * soft(0.35F, 0.70F, low)) : -0.06F + dome * (0.10F + d_.hill * (d_.hill > 1.0F ? 1.0F : 1.6F * low)) + std::min(1.0F, 3.0F * dome) * (bumps + base);
    for (const Pool& pool : pools_) { // a hollow with a low rim
        const float q = shore(pool, x, z), W = level(); if (q >= 1.9F) continue;
        if (q < 1.0F) g = W - d_.poolDepth * std::pow(1.0F - q * q, 0.75F) * (0.75F + 0.5F * low) + 0.6F * bumps * soft(1.0F, 0.8F, q);
        else { const float held = std::max(g, W + 0.03F), wide = 0.10F + 0.9F * std::max(0.0F, held - W) / std::min(pool.rx, pool.rz); g = std::lerp(std::lerp(W, held, soft(1.0F, 1.0F + std::min(wide, 0.6F), q)), g, soft(1.65F, 1.9F, q)); }
    }
    for (const Ridge& q : ridges_) {
        const float px = x - q.x, pz = z - q.z, along = px * q.dx + pz * q.dz, t = std::clamp(along / q.l, 0.0F, 1.0F), off = pz * q.dx - px * q.dz - 0.55F * q.l * (noise3({2.2F * t, 1.0F, 4.0F}, q.code) - noise3({0.0F, 1.0F, 4.0F}, q.code)), past = along - t * q.l;
        const float far = std::sqrt(off * off + past * past) / (q.r * (0.60F + 0.80F * noise3({q.l * t * 4.0F, 3.0F, 1.0F}, q.code))); if (far >= 1.0F) continue;
        const float top = (pools_.empty() ? g : std::max(level(), g)) + q.h * (0.5F + noise3({q.l * t * 5.0F, 7.0F, 2.0F}, q.code)); g = std::lerp(g, top, std::pow(1.0F - far * far, 0.7F));
    }
    if (d_.crust > 0.0F) if (const float thick = crusted(x, z); thick > 0.0F && !wet(x, z, 1.1F)) g += thick * mounds(x, z);
    return g;
}
float Cave::crusted(float x, float z) const noexcept { if (d_.crust <= 0.0F) return 0.0F; const Float3 p{x, 3.0F, z}; const float k = round(x, z) + 0.5F * (clouds3(p * 1.4F, salt_ + 81U) - 0.5F) + 0.10F * (clouds3(p * 9.0F, salt_ + 83U) - 0.5F); return soft(0.10F + 0.68F * d_.crust, 0.02F + 0.64F * d_.crust, k); }
Float3 Cave::up(float x, float z) const noexcept { constexpr float e = 0.012F; return unit3({ground(x - e, z) - ground(x + e, z), 2.0F * e, ground(x, z - e) - ground(x, z + e)}); }

Float3 Cave::skin(float t, float k, bool high) const noexcept {
    const float a = 0.5F * d_.width, w = 0.5F * d_.deep, edge = 1.0F + 0.16F * d_.rough * (noise3({std::cos(t) * 1.6F, std::sin(t) * 1.6F, 3.0F}, salt_ + 21U) - 0.5F); Float3 p{a * k * edge * std::cos(t), 0, w * k * edge * std::sin(t)}; p.y = high ? ceiling(p.x, p.z) : ground(p.x, p.z);
    if (room_ == 'r') { const float push = bulge(p, k, high); p.x += push * std::cos(t); p.z += push * std::sin(t); } return p;
}
// ---- What grows under still water ----------------------------------------------------------------------------------
void Cave::encrust() {
    const Dials& d = d_; Rolls r{salt_ + 401U}; const float a = 0.5F * d.width, b = 0.5F * d.deep, grand = std::clamp(d.tall / 2.4F, 0.3F, 2.2F); const bool roof = room_ != 'f', floor = room_ != 's'; const auto code = [&] { return static_cast<std::uint32_t>(r() * 4.0e9F); };
    const auto spot = [&](float inner) { Float3 p; for (int i = 0; i < 40; ++i) { const float t = r() * kTurn, k = inner * std::sqrt(r()); p = {a * k * std::cos(t), 0, b * k * std::sin(t)}; if (room_ != 'r' || p.z < 0.45F * b) break; } return p; };
    const auto bulb = [&](Float3 at, float l, float w) { Piece q; q.form = 'm'; q.at = at; q.l = l; q.r = w; q.code = code(); q.turn = r() * kTurn; q.flutes = 5; pieces_.push_back(std::move(q)); };
    if (roof) {
        std::vector<Mound> near; const int all = static_cast<int>(d.clouds); for (int i = 0, tries = 0; i < all && tries < all * 40; ++tries) { // the large ones first, small ones between them
            const float k = std::pow(1.0F - static_cast<float>(i) / static_cast<float>(all), 2.2F), w = d.thick * std::min(grand, 1.15F) * std::lerp(0.055F, 0.30F, k) * r(0.8F, 1.15F); const Float3 p = spot(0.90F); if (room_ == 'r' && (p.z > 0.15F * b || clouds3(p * 0.7F, salt_ + 95U) < 0.62F - 0.0012F * d.clouds)) continue; if (std::any_of(near.begin(), near.end(), [&](const Mound& m) { const float dx = m.x - p.x, dz = m.z - p.z, far = 0.62F * (m.r + w); return dx * dx + dz * dz < far * far; })) continue; near.push_back({p.x, p.z, w, 0.0F}); ++i; // together, where the roof hung deepest into the water
            const float y = ceiling(p.x, p.z), l = std::min(d.length * w * r(0.75F, 2.1F), 0.6F * (floor ? y - ground(p.x, p.z) : d.tall)); { const float root = (room_ == 'r' ? 1.3F : 0.7F) * w; bulb({p.x, y + root, p.z}, l + root, w); }
            for (int n = w > 0.09F ? static_cast<int>(r(2.0F, 6.5F)) : 0; n > 0; --n) { const float t = r() * kTurn, kid = w * r(0.30F, 0.60F), drop = l * r(0.05F, 0.75F); bulb({p.x + 0.72F * w * std::cos(t), y - drop + kid, p.z + 0.72F * w * std::sin(t)}, kid * r(1.9F, 2.7F), kid); }
        }
        for (int i = 0; i < static_cast<int>(d.fringe); ++i) { // ribs side by side, each ending in a bunch of bulbs; the rows behind reach lower
            const float across = (static_cast<float>(i) + 0.5F) / d.fringe, bend = r(-0.25F, 0.25F), full = d.length * grand * (0.95F - 0.55F * across) * r(0.9F, 1.1F), z = room_ == 'r' ? -0.55F * b : b * (1.25F * across - 0.62F); const std::uint32_t own = code() & 0xFFFFU;
            for (float x = -0.86F * a; x < 0.86F * a;) { const float w = d.thick * grand * r(0.022F, 0.056F); x += 1.0F * w; const float zz = z + r(-0.5F, 0.5F) * w + bend * b * (x / a) * (x / a) + 0.30F * (noise3({x * 1.3F, 1.0F, 2.0F}, own) - 0.5F); if (round(x, zz) > 0.93F) continue; const float y = ceiling(x, zz), l = std::min(full * (0.72F + 0.55F * noise3({x * 2.1F, 5.0F, 3.0F}, own) + 0.10F * r()), 0.8F * (floor ? y - ground(x, zz) : d.tall));
                bulb({x, y + 0.05F + 3.0F * w, zz}, l + 0.05F + 3.0F * w, w); for (int n = static_cast<int>(r(2.0F, 5.5F)); n > 0; --n) { const float t = r() * kTurn, kid = w * r(0.55F, 1.05F); bulb({x + 0.8F * w * std::cos(t), y - l + w * r(0.4F, 4.2F), zz + 0.9F * w * std::sin(t)}, 2.0F * kid, kid); } }
        }
        if (d.coat > 0.0F) { const float x = pools_.empty() ? 0.0F : pools_[0].x, z = pools_.empty() ? 0.0F : pools_[0].z, w = d.thick * grand * 0.17F, y = ceiling(x, z); mounds_.push_back({x, z, 3.0F * w, w}); Piece q; q.form = 'h'; q.at = {x, ceiling(x, z) + 0.05F + 1.3F * w, z}; q.l = q.at.y - y + 0.86F * (floor ? y - std::max(ground(x, z), pools_.empty() ? 0.0F : level()) : d.tall); q.r = w; q.code = code(); q.flutes = 9; pieces_.push_back(std::move(q)); }
    }
    Crowd packed; const auto ball = [&](Float3 at, float w, char kind, Float3 way, float l, float share) { if (!packed.room(at, w, share)) return false; packed.add(at, w); Knob k; k.at = at; k.r = w; k.code = code(); k.kind = kind; k.way = way; k.l = l; knobs_.push_back(k); for (float s = 0.0F; s <= l; s += w) balls_.add(at + way * s, w); return true; };
    if (d.coat > 0.0F) { // fat fingers on everything below the old water line
        std::vector<std::size_t> which; for (std::size_t i = 0; i < pieces_.size(); ++i) if (falls_down(pieces_[i].form) && pieces_[i].form != 's' && pieces_[i].at.y - pieces_[i].l < d.coatLevel) which.push_back(i);
        for (const std::size_t i : which) { const Piece q = pieces_[i]; const float area = kTurn * 1.9F * q.r * std::min(q.l, d.coatLevel - (q.at.y - q.l)), w0 = std::clamp(0.17F * q.r, 0.010F, 0.034F) * d.grapeSize; const int n = static_cast<int>(d.coat * 3.0F * area / (w0 * w0));
            for (int j = 0; j < n; ++j) { const float u = r(), v = r(0.05F, 0.99F); const Float3 p = on(q, u, v); if (p.y > d.coatLevel) continue; const float t = -kTurn * u, w = w0 * r(0.75F, 1.30F); const Float3 way = unit3({0.85F * std::cos(-t), -1.0F, 0.85F * std::sin(-t)}); ball(p - way * (0.5F * w), w, 'f', way, w * r(1.0F, 2.8F), 0.62F); } }
        if (floor) for (int j = 0; j < static_cast<int>(d.coat * 34000.0F * (d.width + d.deep) / 10.0F * d.tall / 2.6F); ++j) { // the walls, and what rises from the water
            const bool high = room_ == 'r' && r() < 0.5F; const float t = r() * kTurn, k = high ? std::sqrt(r(0.72F, 1.0F)) : std::sqrt(r(0.25F, 1.0F)); const Float3 p = skin(t, k, high); if (p.y > d.coatLevel - 0.10F * noise3({3.0F * std::cos(t), 3.0F * std::sin(t), 1.0F}, salt_ + 91U) || (!pools_.empty() && p.y < level() - 0.05F) || (room_ == 'r' && p.z > 0.60F * b)) continue;
            const Float3 n = unit3(cross3(skin(t, std::min(k + 0.01F, 1.0F), high) - skin(t, k - 0.01F, high), skin(t + 0.01F, k, high) - skin(t - 0.01F, k, high))), in = n * (n.x * std::cos(t) + n.z * std::sin(t) > 0.0F ? -1.0F : 1.0F); const float steep = 1.0F - std::abs(n.y), w = r(0.017F, 0.034F) * d.grapeSize; const Float3 way = unit3(in * (1.0F - 0.4F * steep) + Float3{0, -0.8F * steep, 0}); ball(p - in * (0.15F * w), w, 'f', way, w * r(0.2F, 0.6F + 2.0F * steep), 0.64F);
        }
    }
    if (!floor) return;
    for (int i = 0; i < static_cast<int>(d.ridges); ++i) { // banks that reach from the shore into the water, or lie across a dry floor
        Ridge q; const float t = kTurn * (static_cast<float>(i) + r(0.15F, 0.85F)) / d.ridges; q.code = code() & 0xFFFFU; q.r = r(0.12F, 0.26F) * std::min(1.0F, 0.3F * d.width); q.h = r(0.05F, 0.11F);
        if (pools_.empty()) { const Float3 p = spot(0.6F); q.x = p.x; q.z = p.z; q.dx = std::cos(t); q.dz = std::sin(t); q.l = r(0.3F, 0.7F) * a; }
        else { const Pool& p = pools_[0]; const float k = 1.12F; q.x = p.x + k * p.rx * std::cos(t); q.z = p.z + k * p.rz * std::sin(t); const float way = t + 0.5F * kTurn + r(-0.7F, 0.7F); q.dx = std::cos(way); q.dz = std::sin(way); q.l = r(0.45F, 1.0F) * std::min(p.rx, p.rz); if (room_ == 'r' && std::sin(t) > 0.55F) q.l *= 0.4F; }
        ridges_.push_back(q);
    }
    for (Piece& p : pieces_) if (!falls_down(p.form) && p.form != 'p') p.at.y = std::max(p.at.y, ground(p.at.x, p.at.z) - 0.06F - 0.3F * p.r); // posts stand on them
    const float dry = pools_.empty() ? -9.0F : level() - 0.004F; std::vector<Knob> under;
    for (int i = 0, tries = 0; i < static_cast<int>(d.grapes) && tries < static_cast<int>(d.grapes) * 20; ++tries) {
        Float3 p; const float pick = r(); if (pick < 0.62F && !ridges_.empty()) { const Ridge& q = ridges_[static_cast<std::size_t>(r() * static_cast<float>(ridges_.size())) % ridges_.size()]; const float s = r(-0.05F, 1.05F) * q.l, o = r(-1.0F, 1.0F) * q.r + 0.55F * q.l * (noise3({2.2F * std::clamp(s / q.l, 0.0F, 1.0F), 1.0F, 4.0F}, q.code) - noise3({0.0F, 1.0F, 4.0F}, q.code)); p = {q.x + q.dx * s - q.dz * o, 0, q.z + q.dz * s + q.dx * o}; }
        else if (!pools_.empty()) { const Pool& q = pools_[static_cast<std::size_t>(r() * static_cast<float>(pools_.size())) % pools_.size()]; const float t = r() * kTurn; if (noise3({2.2F * std::cos(t), 2.2F * std::sin(t), 8.0F}, q.code) < 0.46F) continue; const float k = r(0.98F, 1.02F + 0.26F * noise3({4.0F * std::cos(t), 4.0F * std::sin(t), 6.0F}, q.code)); Float3 way{q.rx * std::cos(t), 0, q.rz * std::sin(t)}; way = way * (1.0F / std::max(shore(q, q.x + way.x, q.z + way.z), 0.1F)); p = {q.x + k * way.x, 0, q.z + k * way.z}; }
        else p = spot(0.85F);
        if (round(p.x, p.z) > 0.97F) continue; const float y = ground(p.x, p.z), w = d.grapeSize * std::lerp(0.011F, 0.030F, std::pow(r(), 1.4F)) * (0.7F + 0.7F * clouds3(p * 2.2F, salt_ + 85U)); if (y < dry) continue; const Float3 n = up(p.x, p.z);
        if (ball(Float3{p.x, y, p.z} + n * (0.25F * w), w, 'g', n, 0.0F, 0.56F)) { ++i; if (r() < 0.45F) { const Float3 on_top = unit3(n + Float3{r(-0.8F, 0.8F), 0.2F, r(-0.8F, 0.8F)}); const float w2 = w * r(0.65F, 1.0F); if (ball(knobs_.back().at + on_top * (0.66F * (w + w2)), w2, 'g', on_top, 0.0F, 0.54F)) ++i; } }
    }
    if (d.crust > 0.0F) for (int i = 0; i < static_cast<int>(d.crust * 9000.0F * d.width * d.deep / 8.0F); ++i) { const Float3 p = spot(0.9F); const float thick = crusted(p.x, p.z); if (thick < 0.35F || wet(p.x, p.z, 1.1F)) continue; const float coarse = clouds3(p * 1.8F, salt_ + 87U), w = std::lerp(0.004F, 0.013F, std::pow(r(), 1.8F)) * (room_ == 'r' ? 1.6F : 1.0F); if (r() > 1.3F * soft(0.46F, 0.62F, coarse)) continue; ball({p.x, ground(p.x, p.z) + 0.10F * w, p.z}, w, 'c', up(p.x, p.z), 0.0F, 0.47F); }
    for (int i = 0, tries = 0; i < static_cast<int>(d.pearls) && tries < 4000; ++tries) { const Float3 p = spot(0.75F); if (wet(p.x, p.z, 1.1F) || (d.crust > 0.0F && crusted(p.x, p.z) < 0.2F)) continue; const float w = r(0.010F, 0.030F); if (ball({p.x, ground(p.x, p.z) + 0.7F * w + (d.crust > 0.0F ? 0.012F : 0.0F), p.z}, w, 'e', {0, 1, 0}, 0.0F, d.crust > 0.0F ? 0.3F : 0.9F)) ++i; }
    if (!pools_.empty()) { Crowd lie; for (int i = 0, tries = 0; i < static_cast<int>(d.rafts) && tries < 4000; ++tries) { const Pool& q = pools_[0]; const float t = r() * kTurn, k = std::sqrt(r(0.05F, 0.80F)), w = r(0.020F, 0.085F); const Float3 p{q.x + k * q.rx * std::cos(t), 0, q.z + k * q.rz * std::sin(t)}; if (shore(q, p.x, p.z) > 0.95F || ground(p.x, p.z) > level() - 0.01F || !lie.room(p, w, 1.1F)) continue; lie.add(p, w); Knob n; n.at = {p.x, level() + 0.002F, p.z}; n.r = w; n.code = code(); n.kind = 'r'; knobs_.push_back(n); ++i; } }
}
bool Cave::rock(Float3 p) const noexcept {
    float k = round(p.x, p.z); if (room_ == 'r' && k > 0.60F) { const float t = std::atan2(p.z / d_.deep, p.x / d_.width), out = bulge(p, std::min(k, 1.0F), p.y > 0.34F * d_.tall); p.x -= out * std::cos(t); p.z -= out * std::sin(t); k = round(p.x, p.z); }
    if (room_ == 'r') return p.y < ground(p.x, p.z) || (p.z < 0.62F * 0.5F * d_.deep && (k > 1.0F || p.y > ceiling(p.x, p.z))); if (k > 1.0F) return p.y < 0.0F; if (room_ != 's' && p.y < ground(p.x, p.z)) return true; return room_ != 'f' && p.y > ceiling(p.x, p.z) && p.y < d_.tall + 0.55F;
}

// ---- The pieces ----------------------------------------------------------------------------------------------------
float Cave::reach(const Piece& p, float turn, float y) const noexcept {
    const float L = p.l, s = std::clamp(y / L, 0.0F, 1.0F), a = turn + p.turn; const Float3 q{p.at.x + p.r * std::cos(turn), p.at.y + (falls_down(p.form) ? -y : y), p.at.z + p.r * std::sin(turn)};
    if (p.form == 's') return p.r * (1.0F + 0.35F * (noise3({y * 26.0F, 1.0F, 2.0F}, p.code & 0xFFFFU) - 0.5F)) * (s > 0.995F ? 0.35F : 1.0F) + 0.5F * p.r * std::exp(-y / (4.0F * p.r + 0.03F));
    const float lump = clouds3(q * (0.32F / (p.r + 0.02F) + 3.0F), salt_ + 41U) - 0.5F, fine = clouds3(q * 30.0F, salt_ + 43U) - 0.5F; const auto ribs = [&](float wander) { const float f = 0.5F * static_cast<float>(p.flutes) * (a + wander * (noise3({y * 1.8F, 5.0F, 1.0F}, p.code & 0xFFFFU) - 0.5F)); return std::pow(std::abs(std::sin(f)), 0.55F); };
    const auto rib_of = [&](float shift) { return static_cast<int>(std::floor(0.5F * static_cast<float>(p.flutes) * (a + shift) / (0.5F * kTurn))); };
    const auto hanging = [&](float w, float len, float yy) { // from the roof: a flare, ribs that run into each other, a long point
        const float t = std::clamp(yy / len, 0.0F, 1.0F), body = std::pow(1.0F - t, std::lerp(0.42F, 0.95F, chance(p.code + 21U))) * (0.86F + 0.14F * std::sin(3.1F * t)) * (0.10F + 0.90F * soft(0.0F, 0.13F, 1.0F - t)), up = 0.05F + 1.3F * w - yy, flare = std::min(1.6F, 1.0F * std::exp(up / (0.40F * w + 0.007F))) + 0.40F * std::min(1.5F, std::exp(up / (1.3F * w + 0.01F))); float x = w * (body + flare); const float strong = d_.flutes * soft(0.018F, 0.06F, w) * (1.0F - 0.75F * t); x *= 1.0F + 0.22F * strong * (ribs(1.6F) - 0.75F) * (0.25F + 1.1F * soft(0.35F, 0.65F, clouds3(q * 2.2F, salt_ + 44U))); return x + w * std::pow(1.0F - t, 0.6F) * (0.62F + 1.1F * d_.knobs) * lump + 0.010F * d_.knobs * fine * std::min(1.0F, w / 0.03F);
    };
    if (p.form == 'm') { // smooth and round, widest near its end
        const float cap = std::min(1.05F * p.r / L, 0.6F), x = std::max(0.0F, (s - (1.0F - cap)) / cap), slow = clouds3(q * (0.55F / p.r), salt_ + 46U) - 0.5F;
        return p.r * (0.60F + 0.40F * soft(0.0F, 0.62F, s)) * std::sqrt(std::max(0.0F, 1.0F - x * x)) * (1.0F + 0.55F * slow + 0.05F * lump) + 0.05F * p.r * std::sin(y * 2.4F / p.r + 6.0F * slow) * (1.0F - x);
    }
    float swell = 0.0F; if (d_.coat > 0.0F && p.form == 'h' && q.y < d_.coatLevel) { const float under = std::clamp((d_.coatLevel - q.y) / std::max(d_.coatLevel - (p.at.y - L), 0.01F), 0.0F, 1.0F); swell = 1.75F * d_.coat * p.r * std::pow(std::max(0.0F, std::sin(0.5F * kTurn * (0.10F + 0.90F * under))), 0.62F) * (0.8F + 0.8F * (0.5F + lump)); } // what grew on it under water
    if (p.form == 'h' || p.form == 'g') return swell + std::max(hanging(p.r * (p.form == 'g' ? 1.0F + 0.5F * s : 1.0F), L, y), 0.0036F * (s > 0.997F ? 0.3F : 1.0F));
    if (p.form == 'p') return p.r; // see on()
    // Standing: each tier is a rounded cap with drips along its lip; under it the post falls back
    const auto tiers = [&](float w, float top, float yy) {
        const float h = std::max(top - yy, 0.0F), down = h / std::max(top, 0.01F); float base = p.form == 'd' ? 0.92F + 0.14F * down : p.form == 'k' ? 0.80F + 0.28F * down : p.form == 'b' ? 0.42F + 0.64F * std::pow(down, 0.65F) : p.form == 'C' ? 0.72F + 0.38F * down : 0.40F + 0.66F * std::pow(down, 0.8F);
        const float close = p.form == 'c' || p.form == 't' ? 0.55F * w : p.form == 'b' ? 0.42F * w : 0.75F * w; const float crown = h < close ? std::sqrt(std::max(0.0F, 1.0F - (1.0F - h / close) * (1.0F - h / close))) : 1.0F; float out = 1.0F; const float amount = d_.tiers * (p.form == 'd' ? 0.12F : p.form == 'k' ? 0.75F : p.form == 'c' ? 0.50F : p.form == 'b' ? std::min(0.8F, 0.26F / w) : std::lerp(0.45F, 0.95F, chance(p.code + 23U)) * std::min(1.0F, 0.13F / w));
        if (amount > 0.0F && p.steps.size() > 1U) {
            const float turnway = p.form == 'b' ? 2.6F : 1.1F, ys = yy + (p.form == 'b' ? 0.55F : p.form == 'C' ? 0.75F : 1.0F) * w * (clouds3({turnway * std::cos(a), turnway * std::sin(a), yy / (5.0F * w)}, p.code & 0xFFFFU) - 0.5F) + 0.12F * w * (noise3({5.0F * std::cos(a), 5.0F * std::sin(a), yy / w}, (p.code & 0xFFFFU) + 3U) - 0.5F); std::size_t k = 0; while (k + 2U < p.steps.size() && ys < p.steps[k + 1U]) ++k; const float high = p.steps[k], each = std::max(high - std::max(p.steps[k + 1U], -0.2F * w), 0.05F * w), t = std::clamp((high - ys) / each, 0.0F, 1.0F);
            const float lip = 0.34F + 0.14F * hash(p.code, static_cast<int>(k)), shift = 2.0F * hash(p.code, static_cast<int>(k) + 50), drop = lip + (1.0F - lip) * (0.58F + 0.42F * hash(p.code + 7U, static_cast<int>(k) * 97 + rib_of(shift))), f = 0.5F * static_cast<float>(p.flutes) * (a + shift), rib = std::lerp(0.75F, std::pow(std::abs(std::sin(f + 1.4F * (noise3({2.0F * a, yy / (0.8F * w), 3.0F}, p.code & 0xFFFFU) - 0.5F))), 0.5F), soft(0.05F * w, (p.form == 'b' ? 0.7F : 0.5F) * w, h));
            if (t < lip) { const float x = 1.0F - t / lip; out = std::lerp(0.80F, 1.10F, std::sqrt(std::max(0.0F, 1.0F - x * x))) + 0.05F * (rib - 0.7F) * soft(0.3F, 1.0F, t / lip) * d_.flutes; }
            else out = std::lerp(0.80F, 1.10F - 0.10F * (t - lip), soft(drop + 0.15F, drop - 0.08F, t) * std::lerp(1.0F, soft(0.15F, 0.85F, rib), d_.flutes * soft(0.0F, 0.18F, t - lip)));
            out = std::lerp(1.0F, out, std::min(amount, 1.6F)); if (k == 0U) out = std::lerp(1.0F, out, soft(0.0F, 0.6F * w, h));
        }
        if (p.form == 'd') out *= 1.0F + 0.10F * d_.flutes * (ribs(0.4F) - 0.75F) * soft(0.25F, 0.7F, down);
        return w * (base * crown * out + 0.60F * std::exp(-std::max(0.0F, yy - 0.06F - 0.2F * w) / (0.28F * w + 0.01F)) * (p.form == 'b' ? 0.0F : 1.0F) + (0.34F + 0.7F * d_.knobs) * lump * crown) + 0.010F * d_.knobs * fine * crown;
    };
    if (p.form == 'C') { const float waist = L * (0.52F + 0.22F * hash(p.code, 3)); const float upper = hanging(0.62F * p.r, 1.35F * L, L - y), lower = tiers(p.r, waist, y); return std::max({upper, lower, 0.30F * p.r}) + 0.08F * p.r * soft(0.35F * p.r, 0.0F, std::abs(upper - lower)); }
    return std::max(tiers(p.r, L, y), 0.0F);
}
Float3 Cave::on(const Piece& p, float u, float v) const noexcept {
    const bool falls = falls_down(p.form); const float a = (falls ? 1.0F : -1.0F) * kTurn * u;
    if (p.form == 'p') { // a lumpy stem that widens, then a thin plate with a ragged rim
        const float plate = p.r * (1.0F + 0.22F * (noise3({2.0F * std::cos(a), 2.0F * std::sin(a), 1.0F}, p.code & 0xFFFFU) - 0.5F) + 0.10F * (noise3({9.0F * std::cos(a), 9.0F * std::sin(a), 2.0F}, p.code & 0xFFFFU) - 0.5F) + 0.05F * (noise3({26.0F * std::cos(a), 26.0F * std::sin(a), 3.0F}, p.code & 0xFFFFU) - 0.5F)), stem = 0.34F * p.r; float r, y;
        if (v < 0.5F) { const float t = v / 0.5F; y = t * (p.l - 0.055F); r = stem * (0.85F + 0.55F * t * t) * (1.0F + 0.55F * (clouds3({3.0F * std::cos(a), 3.0F * std::sin(a), y * 16.0F}, salt_ + 45U) - 0.5F)); } else if (v < 0.72F) { const float t = (v - 0.5F) / 0.22F; r = std::lerp(stem * 1.4F, plate, t); y = p.l - 0.055F + 0.038F * std::sqrt(t); } else if (v < 0.80F) { const float t = (v - 0.72F) / 0.08F; r = plate * (1.0F + 0.02F * std::sin(3.14F * t)); y = p.l - 0.017F + 0.017F * t; } else { const float t = (v - 0.80F) / 0.20F; r = plate * (1.0F - t); y = p.l - 0.012F * soft(0.0F, 0.35F, t) + 0.006F * (clouds3({r * 9.0F * std::cos(a), r * 9.0F * std::sin(a), 4.0F}, salt_ + 47U) - 0.5F); }
        return p.at + Float3{r * std::cos(a), y, r * std::sin(a)};
    }
    const float cap = std::min(1.05F * p.r / p.l, 0.6F), y = p.form != 'm' ? v * p.l : p.l * (v < 0.5F ? 2.0F * v * (1.0F - cap) : 1.0F - cap + cap * std::sin(0.25F * kTurn * (2.0F * v - 1.0F))), lean = falls ? 0.05F : 0.03F, w = p.form == 's' ? 0.8F * lean : lean; const Float3 way{(noise3({y * 1.1F, 1.0F, 1.0F}, p.code & 0xFFFFU) - 0.5F) * w * p.l, 0, (noise3({y * 1.1F, 1.0F, 9.0F}, p.code & 0xFFFFU) - 0.5F) * w * p.l}, start{(noise3({0, 1.0F, 1.0F}, p.code & 0xFFFFU) - 0.5F) * w * p.l, 0, (noise3({0, 1.0F, 9.0F}, p.code & 0xFFFFU) - 0.5F) * w * p.l};
    const float r = v >= 1.0F ? 0.0F : reach(p, a, y); Float3 out = p.at + way - start + Float3{r * std::cos(a), falls ? -y : y, r * std::sin(a)};
    if (p.form == 'h' || p.form == 'g') { const float bury = 0.05F + 1.3F * p.r, near = soft(bury + 1.4F * p.r + 0.01F, bury, y); if (near > 0.0F) out.y += near * std::clamp(ceiling(out.x, out.z) - (p.at.y - bury), -3.0F * p.r - 0.03F, 3.0F * p.r + 0.03F); } // the root follows the roof
    return out;
}
Float3 Cave::fold(const Sheet& s, float u, float v) const noexcept {
    const Float3 along{std::cos(s.turn), 0, std::sin(s.turn)}, side{-along.z, 0, along.x}; const auto wave = [&](float x, std::uint32_t k) { return noise3({x, 2.0F, 7.0F}, (s.code & 0xFFFFU) + k) - 0.5F; }; const float x = (u - 0.5F) * s.wide, root = 0.30F * s.wide * wave(u * 2.2F, 1U);
    const Float3 top = s.at + along * x + side * root; const float w = chance(s.code + 1U) < 0.5F ? u : 1.0F - u, edge = std::pow(soft(0.0F, 1.15F, w) * 1.12F, 0.70F) * std::sqrt(soft(1.0F, 0.72F, w)), teeth = 0.84F + 0.16F * std::sqrt(std::abs(std::sin(0.5F * kTurn * s.folds * 0.6F * u + 1.0F + 3.0F * wave(u * 4.0F, 9U)))) + 0.10F * wave(u * 7.0F, 3U), drop = s.drop * std::max(0.02F, edge * teeth) * soft(0.99F, 0.86F, round(top.x, top.z));
    const float swing = 0.036F * std::sqrt(s.wide) * (0.25F + 0.75F * std::pow(v, 0.7F)) * std::sin(kTurn * s.folds * u + 2.2F * wave(u * 3.0F, 5U) * 3.0F + 1.7F * v) + 0.010F * v * std::sin(kTurn * s.folds * 3.3F * u) + 0.16F * s.wide * v * (noise3({2.6F * u, 1.8F * v, 4.0F}, (s.code & 0xFFFFU) + 11U) - 0.5F); return {top.x + side.x * swing, ceiling(top.x, top.z) + 0.05F - v * (drop + 0.05F), top.z + side.z * swing};
}

// ---- Colour --------------------------------------------------------------------------------------------------------
Float3 Cave::paint(Float3 p, float own, float fresh) const noexcept {
    const float big = clouds3(p * 1.1F, salt_ + 51U), mid = clouds3(p * 4.5F, salt_ + 53U), run = noise3({p.x * 15.0F, p.y * 0.9F, p.z * 15.0F}, salt_ + 55U), thin = noise3({p.x * 42.0F, p.y * 1.6F, p.z * 42.0F}, salt_ + 57U);
    Float3 c = mix(d_.calcite, d_.calcite2, std::clamp(0.5F + 1.5F * (mid - 0.5F) + 0.9F * (own - 0.5F), 0.0F, 1.0F)); c = mix(c, d_.rust, std::min(0.85F, d_.stain * 1.7F * soft(0.44F, 0.72F, 0.55F * big + 0.45F * run + 0.30F * (own - 0.5F)))); c = c * (0.80F + 0.24F * run + 0.16F * thin);
    return mix(c, Float3{0.86F, 0.84F, 0.79F}, std::min(0.92F, d_.white * (1.5F * soft(0.60F, 0.78F, 0.6F * run + 0.4F * clouds3(p * 1.7F, salt_ + 59U)) + 0.9F * fresh)));
}
Float3 Cave::bare(Float3 p) const noexcept {
    float line_shade = 1.0F; if (!pools_.empty() && p.y < level() + 0.30F && wet(p.x, p.z, 1.6F)) line_shade = 1.0F + 0.45F * soft(0.045F, 0.0F, std::abs(p.y - level() - 0.012F)) - 0.12F * soft(0.0F, 0.10F, level() - p.y); // a pale crust where the water ends
    const float n = clouds3(p * 1.6F, salt_ + 61U), f = clouds3(p * 7.0F, salt_ + 67U); Float3 c = mix(d_.rock, d_.rock2, soft(0.35F, 0.65F, n + 0.4F * (f - 0.5F))) * (0.70F + 0.6F * f); c = mix(c, d_.rust, 0.75F * d_.stain * soft(0.50F, 0.68F, clouds3(p * 1.2F, salt_ + 69U))); const float skin = soft(0.42F, 0.62F, clouds3(p * 1.4F, salt_ + 71U) + 0.10F); c = mix(c, paint(p, 0.4F, 0.0F), 0.85F * skin * (1.0F - 0.75F * d_.layers)) * line_shade;
    if (d_.layers > 0.0F) { const Bed s = bed(p); const Float3 own = mix(mix(d_.rock, d_.rust, 0.75F * soft(0.35F, 0.60F, s.tone)), mix(d_.rock2, d_.calcite2, 0.55F), soft(0.62F, 0.85F, s.tone)) * (0.72F + 0.5F * f); c = mix(c, own, 0.80F * d_.layers) * (1.0F - 0.72F * d_.layers * s.gap); if (room_ == 'r') c = mix(c, d_.silt * (0.62F + 0.55F * clouds3(p * 3.0F, salt_ + 75U)), d_.mud * d_.layers * soft(0.12F, 0.06F, p.y - 0.34F * d_.tall - 0.35F * (clouds3(p * 1.5F, salt_ + 125U) - 0.45F))); } // dirt lies against the foot of the wall
    return c;
}
Float3 Cave::ground_color(Float3 p) const noexcept { // mud and silt lie flat; under water and on a dried bed there is little else
    Float3 c = bare(p); const Float3 n = up(p.x, p.z); const float flat = d_.layers > 0.0F ? 1.0F : d_.mud > d_.cracks ? soft(0.45F, 0.75F, n.y) : soft(0.80F, 0.97F, n.y), low = pools_.empty() ? 0.75F : 0.70F + 0.30F * soft(0.02F, -0.03F, p.y - level()); const Float3 mud = d_.silt * (0.62F + 0.55F * clouds3(p * 3.0F, salt_ + 75U)); c = mix(c, mud, d_.mud * flat * low * (d_.mud > d_.cracks ? 1.25F : 0.9F) > 1.0F ? 1.0F : d_.mud * flat * low * (d_.mud > d_.cracks ? 1.25F : 0.9F));
    const float white = crusted(p.x, p.z); if (white > 0.0F) c = mix(c, mix(d_.calcite, d_.calcite2, 0.6F) * (0.74F + 0.35F * clouds3(p * 11.0F, salt_ + 77U)) * (0.62F + 0.42F * soft(0.0F, room_ == 'r' ? 0.08F : 0.036F, mounds(p.x, p.z))), 0.95F * white);
    for (const Ridge& q : ridges_) { const float dx = p.x - q.x - 0.5F * q.l * q.dx, dz = p.z - q.z - 0.5F * q.l * q.dz; if (dx * dx + dz * dz < q.l * q.l) { c = mix(c, paint(p, 0.5F, 0.0F) * 0.8F, soft(level() - 0.01F, level() + 0.03F, p.y)); if (!pools_.empty()) c = mix(c, Float3{0.80F, 0.77F, 0.72F}, 0.8F * soft(0.05F, 0.01F, std::abs(p.y - level() + 0.012F))); break; } }
    return c;
}
std::shared_ptr<const PlantCrystals> Cave::water(const std::shared_ptr<const Cave>& cave) {
    const Cave& c = *cave; if (c.pools_.empty()) return nullptr; auto s = std::make_shared<geo::SpecimenScene>(); s->name = "water";
    geo::SpecimenMaterial m; m.name = "water"; m.kind = geo::OpticKind::Clear; m.ior = 1.333F; m.roughness = 0.0F; m.diffuse_rough = -1.0F; m.sparkle = c.d_.ripples; m.abbe = 0.0F; m.cloud = {3.0F * c.d_.murk * c.d_.murk, 2.0F, 1.0F, 0.0F}; // diffuse_rough -1: the player draws it as water
    const auto left = [](float v) { return -std::log(std::clamp(v, 0.004F, 0.995F)); }; m.absorb_a = m.absorb_b = m.absorb_c = {left(c.d_.water.x), left(c.d_.water.y), left(c.d_.water.z)}; m.base = m.base2 = {0.10F * c.d_.water.x, 0.16F * c.d_.water.y, 0.15F * c.d_.water.z}; s->materials.push_back(m);
    const float half = 0.5F * c.d_.poolDepth * 1.3F + 0.05F; const geo::CrystalFrame f = geo::crystal_frame({0, 1, 0});
    for (const Pool& p : c.pools_) {
        geo::CrystalForm form; form.push_back({{0, 1, 0}, half}); form.push_back({{0, -1, 0}, half});
        for (int i = 0; i < 16; ++i) { const float t = kTurn * static_cast<float>(i) / 16.0F; const Float3 n = unit3({std::cos(t) / p.rx, 0, std::sin(t) / p.rz}); float far = 0.0F; for (int j = 0; j < 128; ++j) { const float s2 = kTurn * static_cast<float>(j) / 128.0F, x = p.rx * std::cos(s2), z = p.rz * std::sin(s2), k = 1.02F / std::max(c.shore(p, p.x + x, p.z + z), 0.1F); far = std::max(far, k * (x * n.x + z * n.z)); } form.push_back({{n.x * f.u.x + n.z * f.u.z, 0, n.x * f.v.x + n.z * f.v.z}, far}); }
        geo::add_crystal(*s, std::move(form), {p.x, c.level() - half, p.z}, f, std::max(p.rx, p.rz), half, 0U);
    }
    auto out = std::make_shared<PlantCrystals>(); out->scene = s; out->unit = c.d_.size; out->keep = [cave](Float3 q) { q = q * (1.0F / cave->d_.size); return q.y > cave->ground(q.x, q.z) - 0.02F; }; return out;
}
bool Cave::grown(Float3 p) const noexcept {
    for (const Piece& q : pieces_) { const float dx = p.x - q.at.x, dz = p.z - q.at.z, y = falls_down(q.form) ? q.at.y - p.y : p.y - q.at.y, far = dx * dx + dz * dz; if (y < 0.0F || y > q.l || far > 6.0F * q.r * q.r + 0.0004F) continue; const float turn = std::atan2(dz, dx), r = q.form == 'p' ? 0.5F * q.r : reach(q, turn, y); if (far < r * r) return true; }
    return !balls_.cells.empty() && !balls_.room(p, 0.0F, 1.0F);
}
PlantInside Cave::inside(Float3 p) const { p = p * (1.0F / d_.size); if (rock(p)) return {mix(d_.rock, d_.rock2, clouds3(p * 3.0F, salt_ + 61U)) * (0.7F + 0.5F * noise3(p * 30.0F, salt_ + 63U)), true}; if (room_ == 'r' && !grown(p)) return {{}, true, false, true}; const float ring = noise3(Float3{p.x, 0.06F * p.y, p.z} * 90.0F, salt_ + 65U); return {mix(d_.calcite, d_.calcite2, ring) * (0.75F + 0.3F * ring), true}; }

// ---- Geometry ------------------------------------------------------------------------------------------------------
void Cave::build(Builder& b, int level) const {
    const float step = (film_ ? 0.008F : 0.018F) * std::array<float, 4>{1, 2.0F, 5.0F, 13.0F}[static_cast<std::size_t>(level)] * (room_ == 'r' ? 1.35F : 1.0F); const std::array<float, 4> shares{1, 0.75F, 0.30F, 0.08F}; const float share = shares[static_cast<std::size_t>(level)]; const OpenLight& light = *light_;
    const auto shade = [&](Builder& to, std::uint32_t part, std::size_t from, float lift) { auto& all = to.parts[part].vertices; for (std::size_t i = from; i < all.size(); ++i) { PlantVertex& v = all[i]; const float open = light.at({v.x, v.y, v.z}, unpack_normal(v.normal), lift); v.shade = (v.shade & 0xFFFFFF00U) | static_cast<std::uint32_t>(byte_of(std::clamp(open, 0.0F, 1.0F))); } };
    // Rock: floor and roof, joined where they meet in a room
    const float a = 0.5F * d_.width, w = 0.5F * d_.deep, cell = (d_.crust > 0.0F && room_ == 'f' ? 0.36F : d_.layers > 0.0F || d_.pits > 0.0F ? 0.8F : 1.6F) * step; const auto host = [&](char which, bool top_) {
        const int nu = std::clamp(static_cast<int>(3.2F * (a + w) / cell), 16, 900), nv = std::clamp(static_cast<int>((which == 'r' ? 0.9F : 0.8F) * std::max(a, w) / cell) * (which == 's' ? 2 : 1), 8, 700); const std::uint32_t kind = which == 's' || top_ ? kRock : kFloor; const std::size_t from = b.parts[kind].vertices.size(), first = b.parts[kind].indices.size();
        std::array<float, 65> way{}; { float r0 = 0.0F, y0 = 0.0F; for (int i = 0; i <= 64; ++i) { const float t = static_cast<float>(i) / 64.0F, k = which == 'r' ? std::pow(std::sin(0.25F * kTurn * t), 0.55F) : t, e = std::pow(1.0F - std::pow(std::min(k, 1.0F), 3.0F), 0.36F), y1 = which == 'r' ? d_.tall * (top_ ? 0.66F : 0.34F) * (1.0F - e) : which == 'f' ? (d_.hill > 1.0F ? d_.hill : 0.8F * d_.hill) * (1.0F - std::pow(std::max(0.0F, 1.0F - k * k), 0.75F)) : 0.0F; if (i > 0) way[static_cast<std::size_t>(i)] = way[static_cast<std::size_t>(i - 1)] + std::sqrt((k * a - r0) * (k * a - r0) + (y1 - y0) * (y1 - y0)); r0 = k * a; y0 = y1; } }
        const auto at = [&](float u, float v) { const float t = kTurn * (which != 'r' ? -u : u); float k, y; bool high; if (which == 'r') { high = top_; const float s = high ? 1.0F - v : v; k = std::pow(std::sin(0.25F * kTurn * s), 0.55F); } else if (which == 's') { high = v < 0.5F; const float s = high ? 2.0F * v : 2.0F * (1.0F - v); k = std::sin(0.25F * kTurn * s); } else { high = false; k = 1.0F - v; }
            const float edge = 1.0F + 0.16F * d_.rough * (noise3({std::cos(t) * 1.6F, std::sin(t) * 1.6F, 3.0F}, salt_ + 21U) - 0.5F); Float3 p{a * k * edge * std::cos(t), 0, w * k * edge * std::sin(t)}; if (which == 'r') y = (top_ ? v <= 0.0F : v >= 1.0F) ? std::max(0.34F * d_.tall, pools_.empty() ? 0.0F : d_.poolDepth) : high ? ceiling(p.x, p.z) : ground(p.x, p.z); else if (which == 's') { y = ceiling(p.x, p.z); if (!high) y = std::max(y, d_.tall + 0.20F + 0.35F * std::sqrt(std::max(0.0F, 1.0F - k * k)) + 0.10F * d_.rough * (clouds3(p * 2.0F, salt_ + 29U) - 0.5F) * (1.0F - k)); } else y = ground(p.x, p.z);
            p.y = y; if (which == 'r') { const float push = bulge(p, k, high); p.x += push * std::cos(t); p.z += push * std::sin(t); } return p; };
        const auto color = [&](float u, float v) { return pack_color((kind == kFloor ? ground_color(at(u, v)) : bare(at(u, v))) * 2.0F, 0.0F); };
        b.sheet(kind, nu, nv, 0U, at, color, [&](float u, float v) { const float s = which == 'r' ? (top_ ? 1.0F - v : v) : which == 's' ? 1.0F - std::abs(1.0F - 2.0F * v) : 1.0F - v, x = std::clamp(s, 0.0F, 1.0F) * 63.999F; const auto i = static_cast<std::size_t>(x); const float far = std::lerp(way[i], way[i + 1U], x - static_cast<float>(i)) / kTile, t = kTurn * (which != 'r' ? -u : u); return std::array<float, 2>{far * std::cos(t), far * std::sin(t) * w / a}; }); shade(b, kind, from, 1.6F);
        if (which == 'r') { auto& part = b.parts[kind]; std::vector<std::uint32_t> kept(part.indices.begin(), part.indices.begin() + static_cast<std::ptrdiff_t>(first)); for (std::size_t i = first; i < part.indices.size(); i += 3U) { float z = -99.0F, top = -99.0F; for (std::size_t j = 0; j < 3U; ++j) { const PlantVertex& q = part.vertices[part.indices[i + j]]; z = std::max(z, q.z); top = std::max(top, q.y); } if (!top_ || z < 0.62F * w || top < 0.55F * d_.tall * 0.62F) kept.insert(kept.end(), part.indices.begin() + static_cast<std::ptrdiff_t>(i), part.indices.begin() + static_cast<std::ptrdiff_t>(i + 3U)); } part.indices = std::move(kept); } // open towards the viewer
    };
    if (room_ == 'r') { host('r', false); host('r', true); } else { if (room_ != 'f') host('s', true); if (room_ != 's') host('f', false); }
    const auto many = [&](std::size_t count, const auto& give) { std::vector<Builder> made; for (std::size_t i = 0; i < count; ++i) made.emplace_back(b.parts.size()); geo::build_detail::for_slices(static_cast<int>(count), 6U, [&](int i) { give(made[static_cast<std::size_t>(i)], static_cast<std::size_t>(i)); });
        for (const Builder& m : made) for (std::size_t p = 0; p < b.parts.size(); ++p) { auto& to = b.parts[p]; const auto first = static_cast<std::uint32_t>(to.vertices.size()); to.vertices.insert(to.vertices.end(), m.parts[p].vertices.begin(), m.parts[p].vertices.end()); for (const std::uint32_t i : m.parts[p].indices) to.indices.push_back(first + i); } };
    many(pieces_.size(), [&](Builder& to, std::size_t i) {
        const Piece& p = pieces_[i]; const bool small = p.r < 0.03F; if (small && chance(p.code + 3U) > share) return; const float own = chance(p.code + 5U), fine = std::min(step, std::max(0.35F * p.r, 0.0025F * step / 0.018F)) * (p.form == 's' ? 2.0F : 1.0F); const int nu = std::clamp(static_cast<int>(kTurn * p.r * 1.15F / fine), level > 1 ? 4 : 6, p.form == 'b' ? 900 : 420), nv = std::clamp(static_cast<int>(p.l / (p.form == 's' ? 0.05F * step / 0.018F : small ? 1.0F * step : fine)), 4, 900); const float round_ = std::max(1.0F, std::round(kTurn * p.r / kFlowTile)), shift = chance(p.code + 9U); const std::uint32_t skin = p.form == 'm' ? kSmooth : kFlow;
        to.sheet(skin, nu, nv, 0U, [&](float u, float v) { return on(p, u, v); }, [&](float u, float v) { const Float3 q = on(p, u, v); const bool falls = p.form == 'h' || p.form == 's' || p.form == 'm'; float fresh = p.form == 'm' ? 0.0F : p.form == 's' ? 0.7F + 0.3F * v : falls ? soft(0.80F, 1.0F, v) : p.form == 'g' ? 1.0F : soft(0.86F, 1.0F, v) * 0.6F; Float3 c = paint(q, own, fresh); if (p.form == 'm') { const float tone = clouds3(q * 2.6F, salt_ + 79U); c = mix(mix(d_.calcite, d_.calcite2, std::clamp(1.8F * (tone - 0.25F) + 0.5F * (own - 0.5F), 0.0F, 1.0F)), c, 0.30F); c = mix(c, d_.rust * 0.8F, 0.55F * d_.stain * soft(0.35F, 0.0F, v)); } if (falls) { const float root = 0.05F + 1.3F * p.r; c = mix(c, bare(q), soft(root + (p.form == 'm' ? 0.8F : 2.6F) * p.r + 0.01F, root, v * p.l) * (p.form == 'm' ? 0.6F : 1.0F)); } if (p.form == 'p') { const float k = length3(Float3{q.x - p.at.x, 0, q.z - p.at.z}) / p.r; c = mix(mix(d_.rust, d_.calcite, 0.55F), d_.calcite2, soft(0.45F, 0.86F, k + 0.25F * (clouds3(q * 14.0F, salt_ + 73U) - 0.5F))) * (v < 0.7F ? 0.75F : 1.0F); } return pack_color(c * 2.0F, 0.0F); }, [&](float u, float v) { if (p.form == 'p' && v > 0.74F) { const Float3 q = on(p, u, v); return std::array<float, 2>{q.x / kFlowTile, q.z / kFlowTile}; } return std::array<float, 2>{u * round_ + shift, v * p.l / kFlowTile + shift}; }, false, std::max(0.0012F, 0.35F / static_cast<float>(std::max(nu, nv)))); shade(to, skin, 0U, 1.4F);
    });
    many(sheets_.size(), [&](Builder& to, std::size_t i) {
        const Sheet& s = sheets_[i]; const int nu = std::clamp(static_cast<int>(1.5F * s.wide / step), 10, 400), nv = std::clamp(static_cast<int>(s.drop / step), 6, 300);
        to.sheet(kSheet, nu, nv, 0U, [&](float u, float v) { return fold(s, u, v); }, [&](float u, float v) { const Float3 q = fold(s, u, v), end = fold(s, u, 1.0F); const float far = q.y - end.y, band = noise3({far * 42.0F, 1.0F, 3.0F}, s.code & 0xFFFFU) * 0.6F + 0.4F * noise3({far * 130.0F, 1.0F, 5.0F}, s.code & 0xFFFFU); Float3 c = mix(paint(q, chance(s.code), 0.0F), mix(d_.rust, d_.calcite, 0.25F), 0.85F * d_.stain * 1.5F * soft(0.50F, 0.66F, band)); c = mix(c, d_.calcite2, soft(0.02F, 0.0F, far)); return pack_color(c * 1.6F, 0.85F * d_.glow * (0.55F + 0.45F * v)); }, [&](float u, float v) { return std::array<float, 2>{u * s.wide / kFlowTile, v * s.drop / kFlowTile}; }); shade(to, kSheet, 0U, 1.8F);
    });
    in_blocks(b, knobs_.size(), [&](Builder& to, std::size_t i) {
        const Knob& k = knobs_[i];
        if (k.kind != 0) {
            if (k.r < 0.02F && chance(k.code) > std::sqrt(share)) return; const bool rough = k.kind == 'c'; const std::uint32_t part = rough ? kKnob : kSmooth; const std::size_t from = to.parts[part].vertices.size(); const float own = chance(k.code + 1U); Float3 c = mix(d_.calcite, d_.calcite2, own); c = mix(c, d_.rust, d_.stain * 1.5F * soft(0.45F, 0.70F, clouds3(k.at * 2.6F, salt_ + 89U) + 0.25F * (own - 0.5F)));
            if (rough) c = mix(d_.calcite, d_.calcite2, 0.35F + 0.5F * own + 0.5F * (clouds3(k.at * 2.0F, salt_ + 93U) - 0.5F)) * 0.92F; else if (k.kind == 'e' || k.kind == 'r') c = mix(d_.calcite2, Float3{0.88F, 0.85F, 0.79F}, 0.6F); c = c * 1.9F;
            const Float3 y = k.way, x = unit3(cross3(std::abs(y.y) > 0.9F ? Float3{1, 0, 0} : Float3{0, 1, 0}, y)), z = cross3(x, y); const float grown_ = level > 1 ? 1.25F : 1.0F, bend = rough ? 0.26F : k.kind == 'r' ? 0.45F : k.kind == 'e' ? 0.08F : 0.20F, tall_ = k.kind == 'r' ? 0.05F : k.kind == 'e' ? 0.78F : rough ? 0.62F : 1.0F; const int most = (film_ ? 20 : 11) + (rough && k.r > 0.022F ? 7 : 0), nu = level > 1 ? 6 : level == 1 ? 8 : most, nv = std::max(4, nu * (k.l > 0.5F * k.r ? 8 : 6) / 10);
            const auto at = [&](float u, float v) { const float t = kTurn * u, q = 0.5F * kTurn * v; const Float3 m{std::sin(q) * std::cos(t), std::cos(q), std::sin(q) * std::sin(t)}; const float w = grown_ * k.r * (1.0F - 0.5F * bend + bend * noise3(m * (rough ? 1.7F : 1.2F), k.code & 0xFFFFU)); return k.at + x * (w * m.x) + z * (w * m.z) + y * (w * tall_ * m.y + (m.y > 0.0F ? k.l * soft(0.0F, 0.35F, m.y) : 0.0F)); };
            to.sheet(part, nu, nv, 0U, at, [&](float, float v) { const float tip = k.kind == 'g' || k.kind == 'f' ? soft(0.6F, 0.0F, v) : 0.5F; return pack_color(c * (0.86F + 0.20F * tip), 0.0F); }, [&](float u, float v) { return std::array<float, 2>{u * 0.12F + chance(k.code), v * 0.08F + own}; }, false, 0.02F); shade(to, part, from, 1.6F);
            if (k.kind != 'r') for (std::size_t j = from; j < to.parts[part].vertices.size(); ++j) { PlantVertex& q = to.parts[part].vertices[j]; const float out = dot3(Float3{q.x, q.y, q.z} - k.at, y) / (k.r + k.l), deep = 0.22F + 0.78F * soft(-0.15F, 0.75F, out); q.shade = (q.shade & 0xFFFFFF00U) | static_cast<std::uint32_t>(static_cast<float>(q.shade & 255U) * deep); } // its neighbours stand close
            return;
        }
        if (chance(k.code) > share) return; const float grown = level > 1 ? 1.5F : 1.0F; const std::size_t from = to.parts[kKnob].vertices.size(); const Float3 c = paint(k.at, chance(k.code + 1U), 0.35F) * 2.0F; const int nu = film_ ? 12 : 7, nv = film_ ? 7 : 4;
        to.sheet(kKnob, nu, nv, 0U, [&](float u, float v) { const float t = kTurn * u, y = 0.5F * kTurn * v; const Float3 m{std::sin(y) * std::cos(t), std::cos(y), std::sin(y) * std::sin(t)}; return k.at + m * (grown * k.r * (0.85F + 0.4F * noise3(m * 1.7F, k.code & 0xFFFFU))); }, [&](float, float) { return pack_color(c, 0.0F); }, [&](float u, float v) { return std::array<float, 2>{u * 0.15F + chance(k.code), v * 0.1F}; }, false, 0.02F); shade(to, kKnob, from, 1.6F);
    });
    in_blocks(b, blades_.size(), [&](Builder& to, std::size_t i) {
        const Blade& k = blades_[i]; if (chance(k.code) > share) return; const Float3 z = cross3(k.way, k.side); std::vector<std::array<float, 4>> planes; const auto side = [&](float x, float y, float zz, float d) { const float l = std::sqrt(x * x + y * y + zz * zz); planes.push_back({x / l, y / l, zz / l, d / l}); }; const float t = 0.30F * k.w; side(0, 0, 1, t); side(0, 0, -1, t); side(1, -0.03F, 0, k.w * 0.62F); side(-1, -0.03F, 0, k.w * 0.62F); side(1, 0.62F, 0, 0.62F * k.l); side(-1, 0.55F, 0, 0.55F * k.l); side(0, -1, 0, 0.0F); side(0.8F, 0, 1, 1.35F * t); side(-0.8F, 0, 1, 1.35F * t); side(0.8F, 0, -1, 1.35F * t); side(-0.8F, 0, -1, 1.35F * t);
        for (const Face& f : faces_of(planes, 3.0F * k.l)) { const auto turn = [&](Float3 q) { return k.side * q.x + k.way * q.y + z * q.z; }; const Float3 n = turn(f.n); auto& part = to.parts[kCrystal]; const auto first = static_cast<std::uint32_t>(part.vertices.size()); Float3 mid{}; for (const Float3& q : f.ring) mid = mid + q; mid = k.at + turn(mid * (1.0F / static_cast<float>(f.ring.size()))); const float open = light.at(mid, n, 1.5F); const Float3 c = mix(d_.calcite2, Float3{0.90F, 0.91F, 0.93F}, 0.6F) * (1.7F + 0.3F * chance(k.code + 5U));
            for (const Float3& q : f.ring) { const Float3 p = k.at + turn(q); part.vertices.push_back({p.x, p.y, p.z, pack_normal(n), q.x / kFlowTile + chance(k.code), q.y / kFlowTile, pack_color(c, 0.0F), static_cast<std::uint32_t>(byte_of(std::clamp(open, 0.0F, 1.0F)))}); } for (std::uint32_t j = 2; j < f.ring.size(); ++j) { const Float3 x = cross3(f.ring[j - 1U] - f.ring[0], f.ring[j] - f.ring[0]); if (dot3(x, f.n) > 0.0F) part.indices.insert(part.indices.end(), {first, first + j - 1U, first + j}); else part.indices.insert(part.indices.end(), {first, first + j, first + j - 1U}); } }
    });
    if (d_.size != 1.0F) for (auto& part : b.parts) for (PlantVertex& v : part.vertices) { v.x *= d_.size; v.y *= d_.size; v.z *= d_.size; }
}

std::vector<PlantMaterial> Cave::materials(std::uint32_t size) const { // half as bright as they should look; the points double them
    std::vector<PlantMaterial> out; const std::uint32_t s = salt_ + 301U; const float wet = d_.wet; const auto finish = [&](PlantMaterial m, float wax, float soak) { m.leaf = false; m.wax = wax; m.soak = soak; m.ages = false; out.push_back(std::move(m)); };
    finish(paint_material(size, 0.008F, [&](float u, float v) { // rock that water has eaten: scallops, pits, mud
        SurfaceTexel t; const float a = tile_clouds(u, v, 4, 4, s), b_ = tile_clouds(u, v, 14, 14, s + 3U), c = tile_clouds(u, v, 60, 60, s + 6U), dot = tile_noise(u * 300.0F, v * 300.0F, 300, 300, s + 9U); const Cells k = tile_cells(u * 9.0F + 0.8F * (b_ - 0.5F), v * 9.0F + 0.8F * (a - 0.5F), 9, 9, s + 11U, 0.95F), g = tile_cells(u * 46.0F, v * 46.0F, 46, 46, s + 13U, 0.95F); const float bowl = std::min(k.first, 1.0F), pit = g.code < 0.18F ? soft(0.4F, 0.1F, g.first) : 0.0F;
        const float bright = 0.5F * (0.82F + 0.35F * (a - 0.5F) + 0.4F * (b_ - 0.5F) + 0.35F * (c - 0.5F) + 0.12F * (dot - 0.5F)) * (1.0F - 0.4F * pit); t.color = {bright, bright, bright}; t.height = 0.020F * d_.scallops * bowl * bowl + 0.014F * b_ + 0.006F * c + 0.0006F * dot - 0.004F * pit; t.roughness = 0.82F - 0.40F * wet * soft(0.45F, 0.70F, a + 0.3F * (b_ - 0.5F)); return t;
    }, kTile, kTile), 0.1F, 0.10F);
    const auto flow = [&](bool lumps, float rims = 1.0F) { return [&, lumps, rims](float u, float v) { // rims a few millimetres apart, where the film of water broke
        SurfaceTexel t; const std::uint32_t q = s + (lumps ? 60U : 30U); const float a = tile_clouds(u, v, 5, 5, q), b_ = tile_clouds(u, v, 22, 22, q + 3U), c = tile_clouds(u, v, 90, 90, q + 6U); const float y = v * 62.0F + 5.0F * (a - 0.5F) + 3.4F * (b_ - 0.5F), saw = y - std::floor(y), rim = std::pow(1.0F - std::abs(2.0F * saw - 1.0F), 1.6F); const Cells g = tile_cells(u * 34.0F + (b_ - 0.5F), v * 34.0F, 34, 34, q + 9U, 0.95F); const float bead = soft(0.62F, 0.0F, g.first), strong = soft(0.30F, 0.65F, b_ + 0.3F * (a - 0.5F));
        const float bright = 0.5F * (0.90F + 0.20F * (b_ - 0.5F) + 0.16F * (c - 0.5F) + 0.10F * rim * strong); t.color = {bright, bright * 0.99F, bright * 0.97F}; t.height = (lumps ? 0.004F : 0.0022F) * bead * (0.3F + a) + 0.0026F * rims * rim * strong * (lumps ? 0.2F : 1.0F) + 0.005F * b_ + 0.0008F * c; t.roughness = std::clamp(0.66F - 0.44F * wet * soft(0.30F, 0.62F, a + 0.4F * (b_ - 0.5F)) + 0.12F * (c - 0.5F), 0.10F, 0.9F); return t; }; };
    finish(paint_material(size, 0.004F, flow(false), kFlowTile, kFlowTile), 0.45F, 0.85F * d_.glow);
    { PlantMaterial m = paint_material(size, 0.003F, flow(false, 0.15F), kFlowTile, kFlowTile); m.leaf = true; m.wax = 0.45F * wet; m.translucence = 1.0F; m.ages = false; out.push_back(std::move(m)); }
    finish(paint_material(std::min(size, 1024U), 0.004F, flow(true), kFlowTile, kFlowTile), 0.2F, 0.7F * d_.glow);
    finish(paint_material(std::min(size, 1024U), 0.002F, [&](float u, float v) { SurfaceTexel t; const float a = tile_clouds(u, v, 9, 9, s + 91U), line = tile_noise(u * 120.0F, v * 5.0F, 120, 5, s + 93U), bright = 0.5F * (0.90F + 0.14F * (a - 0.5F) + 0.10F * (line - 0.5F)); t.color = {bright, bright, bright}; t.height = 0.0014F * line + 0.002F * a; t.roughness = 0.16F + 0.30F * a; return t; }, kFlowTile, kFlowTile), 0.6F, d_.glow);
    finish(paint_material(size, 0.008F, [&](float u, float v) { // mud and silt that dried and cracked, or lies under water
        SurfaceTexel t; const float a = tile_clouds(u, v, 4, 4, s + 121U), b_ = tile_clouds(u, v, 16, 16, s + 123U), c = tile_clouds(u, v, 70, 70, s + 125U), dot = tile_noise(u * 320.0F, v * 320.0F, 320, 320, s + 127U); const Cells k = tile_cells(u * 5.0F + 0.45F * (b_ - 0.5F) + 0.8F * (a - 0.5F), v * 5.0F + 0.45F * (c - 0.5F) + 0.6F * (a - 0.5F), 5, 5, s + 129U, 0.95F), g = tile_cells(u * 60.0F, v * 60.0F, 60, 60, s + 131U, 0.95F);
        const float gap = k.second - k.first, open = d_.cracks * soft(0.40F, 0.60F, b_ + 0.5F * (a - 0.5F)), line = open * soft(0.010F + 0.030F * b_, 0.0F, gap), lip = open * soft(0.16F, 0.02F, gap), grit = g.code < 0.25F ? soft(0.45F, 0.1F, g.first) : 0.0F;
        const float bright = 0.5F * (0.86F + 0.30F * (a - 0.5F) + 0.30F * (b_ - 0.5F) + 0.28F * (c - 0.5F) + 0.14F * (dot - 0.5F) + 0.10F * grit) * (1.0F - 0.62F * line); t.color = {bright, bright * 0.99F, bright * 0.97F}; t.height = 0.010F * b_ + 0.006F * c + 0.0010F * dot + 0.003F * grit - 0.012F * line - 0.004F * lip; t.roughness = 0.88F - 0.45F * wet * soft(0.45F, 0.70F, a + 0.3F * (b_ - 0.5F)); return t;
    }, kTile, kTile), 0.1F, 0.05F);
    finish(paint_material(std::min(size, 1024U), 0.002F, [&](float u, float v) { // grown under still water: smooth, with a fine grain
        SurfaceTexel t; const float a = tile_clouds(u, v, 4, 4, s + 141U), b_ = tile_clouds(u, v, 24, 24, s + 143U), c = tile_clouds(u, v, 110, 110, s + 145U); const float bright = 0.5F * (0.94F + 0.14F * (a - 0.5F) + 0.12F * (b_ - 0.5F) + 0.14F * (c - 0.5F)); t.color = {bright, bright * 0.995F, bright * 0.985F}; t.height = 0.0022F * b_ + 0.0009F * c; t.roughness = std::clamp(0.70F - 0.50F * wet * soft(0.25F, 0.60F, a + 0.3F * (b_ - 0.5F)), 0.12F, 0.9F); return t;
    }, kFlowTile, kFlowTile), 0.35F, 0.95F * d_.glow);
    return out;
}
} // namespace dve::vegetation
