// `gem:NAME`: cut and polished stones. The cutter is dve/geology/gem_cuts.hpp; the light in them is player_gem.hlsli.
#include "crystal.hpp"
#include "plant_builder.hpp"
#include "plant_common.hpp"
#include "dve/geology/gem_cuts.hpp"
#include "dve/geology/mineral_controls.hpp"

#include <array>

namespace dve::vegetation {
namespace {
using geo::GemEffect; using geo::Vec3;
// ior, fire (difference of the index between 431 and 687 nm) and twice (between the two halves of split light) are measured: docs/MINERAL_VALUES.md.
// other: absorption of the half that swings along the stone's axis, against the first; glow: red light that chromium gives back.
// `through`: what is left of white light after three half widths of the stone.
struct Gem { const char* name; const char* cut; float ior, fire, twice; Vec3 through; float cloud, inside; GemEffect effect; float strength, scale; Vec3 tint; float more; Vec3 other{1, 1, 1}; Vec3 axis{0, 1, 0}; float glow{}; };
constexpr std::array kGems{
    Gem{"diamond", "round", 2.417F, 0.044F, 0.0F, {0.985F, 0.985F, 0.975F}, 0.0F, 0.0F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"ruby", "oval", 1.766F, 0.018F, -0.008F, {0.80F, 0.030F, 0.085F}, 0.04F, 0.12F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.35F, 0.9F, 0.75F}, {0, 1, 0}, 0.035F},
    Gem{"sapphire", "oval", 1.766F, 0.018F, -0.008F, {0.035F, 0.10F, 0.66F}, 0.03F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.25F, 0.72F, 1.5F}, {0, 1, 0}, 0.0F},
    Gem{"pink-sapphire", "pear", 1.766F, 0.018F, -0.008F, {0.92F, 0.22F, 0.55F}, 0.03F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.9F, 0.8F, 1.4F}, {0, 1, 0}, 0.025F},
    Gem{"yellow-sapphire", "oval", 1.766F, 0.018F, -0.008F, {0.94F, 0.78F, 0.10F}, 0.03F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"emerald", "emerald", 1.580F, 0.014F, -0.006F, {0.030F, 0.60F, 0.22F}, 0.045F, 0.45F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.25F, 1.2F, 0.75F}, {1, 0, 0}, 0.004F},
    Gem{"aquamarine", "emerald", 1.580F, 0.014F, -0.006F, {0.42F, 0.80F, 0.86F}, 0.02F, 0.05F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.9F, 1.1F, 0.9F}, {1, 0, 0}, 0.0F},
    Gem{"morganite", "cushion", 1.585F, 0.014F, -0.007F, {0.93F, 0.62F, 0.56F}, 0.02F, 0.05F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 0.8F, 1.3F}, {1, 0, 0}, 0.0F},
    Gem{"heliodor", "oval", 1.575F, 0.014F, -0.006F, {0.90F, 0.82F, 0.20F}, 0.02F, 0.05F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {1, 0, 0}, 0.0F},
    Gem{"amethyst", "oval", 1.550F, 0.013F, 0.009F, {0.30F, 0.055F, 0.62F}, 0.03F, 0.06F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.2F, 0.9F, 1.3F}, {0.52F, 0.80F, 0.30F}, 0.0F},
    Gem{"citrine", "cushion", 1.550F, 0.013F, 0.009F, {0.88F, 0.50F, 0.035F}, 0.02F, 0.04F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0.52F, 0.80F, 0.30F}, 0.0F},
    Gem{"smoky-quartz", "emerald", 1.550F, 0.013F, 0.009F, {0.33F, 0.19F, 0.095F}, 0.03F, 0.05F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0.52F, 0.80F, 0.30F}, 0.0F},
    Gem{"rose-quartz", "cabochon", 1.550F, 0.0F, 0.0F, {0.90F, 0.62F, 0.66F}, 0.9F, 0.10F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"garnet", "round", 1.760F, 0.024F, 0.0F, {0.46F, 0.010F, 0.020F}, 0.02F, 0.05F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"tsavorite", "oval", 1.740F, 0.028F, 0.0F, {0.050F, 0.62F, 0.11F}, 0.02F, 0.06F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"mandarin-garnet", "cushion", 1.800F, 0.027F, 0.0F, {0.94F, 0.26F, 0.010F}, 0.02F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"demantoid", "round", 1.888F, 0.057F, 0.0F, {0.34F, 0.74F, 0.09F}, 0.02F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"topaz", "emerald", 1.619F, 0.014F, 0.009F, {0.94F, 0.58F, 0.17F}, 0.01F, 0.03F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.5F, 0.85F, 0.8F}, {1, 0, 0}, 0.0F},
    Gem{"blue-topaz", "pear", 1.619F, 0.014F, 0.009F, {0.24F, 0.66F, 0.90F}, 0.01F, 0.02F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {1, 0, 0}, 0.0F},
    Gem{"peridot", "oval", 1.672F, 0.020F, 0.036F, {0.46F, 0.74F, 0.055F}, 0.02F, 0.06F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0.70F, 0.14F, 0.70F}, 0.0F},
    Gem{"rubellite", "oval", 1.635F, 0.017F, -0.020F, {0.80F, 0.045F, 0.24F}, 0.03F, 0.14F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.55F, 0.5F, 0.6F}, {1, 0, 0}, 0.0F},
    Gem{"chrome-tourmaline", "emerald", 1.635F, 0.017F, -0.020F, {0.040F, 0.46F, 0.13F}, 0.03F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.6F, 0.55F, 0.5F}, {1, 0, 0}, 0.0F},
    Gem{"indicolite", "emerald", 1.635F, 0.017F, -0.020F, {0.030F, 0.26F, 0.42F}, 0.03F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.6F, 0.5F, 0.5F}, {1, 0, 0}, 0.0F},
    Gem{"paraiba", "oval", 1.635F, 0.017F, -0.020F, {0.045F, 0.82F, 0.80F}, 0.03F, 0.12F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.8F, 0.7F, 0.7F}, {1, 0, 0}, 0.0F},
    Gem{"spinel", "cushion", 1.718F, 0.020F, 0.0F, {0.84F, 0.055F, 0.14F}, 0.02F, 0.05F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.028F},
    Gem{"tanzanite", "cushion", 1.695F, 0.030F, 0.009F, {0.16F, 0.11F, 0.76F}, 0.01F, 0.03F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.65F, 1.6F, 1.4F}, {1, 0, 0}, 0.0F},
    Gem{"zircon", "round", 1.950F, 0.039F, 0.059F, {0.30F, 0.72F, 0.88F}, 0.01F, 0.03F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {1.0F, 1.0F, 1.0F}, {0, 1, 0}, 0.0F},
    Gem{"iolite", "oval", 1.545F, 0.017F, -0.010F, {0.15F, 0.16F, 0.52F}, 0.03F, 0.08F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.35F, 0.4F, 1.7F}, {1, 0, 0}, 0.0F},
    Gem{"kunzite", "cushion", 1.668F, 0.017F, 0.015F, {0.90F, 0.60F, 0.86F}, 0.01F, 0.03F, GemEffect::None, 0, 1, {1, 1, 1}, 0, {0.5F, 0.4F, 0.5F}, {1, 0, 0}, 0.0F},
    // Play of colour, stars, eyes, glows and colour change
    Gem{"white-opal", "cabochon", 1.45F, 0.0F, 0.0F, {0.80F, 0.82F, 0.84F}, 2.0F, 0.0F, GemEffect::Opal, 2.0F, 1.0F, {1, 1, 1}, 0.35F},
    Gem{"black-opal", "cabochon", 1.45F, 0.0F, 0.0F, {0.0010F, 0.0022F, 0.0075F}, 0.16F, 0.0F, GemEffect::Opal, 1.25F, 1.0F, {1, 1, 1}, 0.45F},
    Gem{"fire-opal", "cabochon", 1.44F, 0.0F, 0.0F, {0.99F, 0.20F, 0.003F}, 0.30F, 0.0F, GemEffect::Opal, 0.50F, 1.2F, {1, 1, 1}, 0.72F},
    Gem{"boulder-opal", "freeform", 1.45F, 0.0F, 0.0F, {0.0010F, 0.0025F, 0.010F}, 0.16F, 0.0F, GemEffect::Opal, 1.35F, 1.0F, {1, 1, 1}, 0.08F},
    Gem{"crystal-opal", "cushion", 1.45F, 0.0F, 0.0F, {0.95F, 0.93F, 0.88F}, 0.10F, 0.0F, GemEffect::Opal, 1.0F, 0.8F, {1, 1, 1}, 0.45F},
    Gem{"star-sapphire", "cabochon", 1.766F, 0.0F, 0.0F, {0.0002F, 0.006F, 0.30F}, 0.45F, 0.0F, GemEffect::Star, 1.0F, 1.0F, {0.80F, 0.88F, 1.0F}, 6.0F},
    Gem{"star-ruby", "cabochon", 1.766F, 0.0F, 0.0F, {0.34F, 0.0003F, 0.012F}, 0.45F, 0.0F, GemEffect::Star, 1.0F, 1.0F, {1.0F, 0.84F, 0.86F}, 6.0F},
    Gem{"cats-eye", "cabochon", 1.746F, 0.0F, 0.0F, {0.50F, 0.20F, 0.004F}, 0.50F, 0.0F, GemEffect::CatsEye, 1.0F, 1.0F, {1.0F, 0.96F, 0.80F}, 2.0F},
    Gem{"moonstone", "cabochon", 1.52F, 0.0F, 0.0F, {0.93F, 0.94F, 0.95F}, 0.28F, 0.0F, GemEffect::Moon, 1.0F, 1.0F, {0.20F, 0.45F, 1.0F}, 0},
    Gem{"labradorite", "cabochon", 1.565F, 0.0F, 0.0F, {0.004F, 0.006F, 0.007F}, 0.22F, 0.0F, GemEffect::Labrador, 1.0F, 1.0F, {1, 1, 1}, 0},
    Gem{"alexandrite", "cushion", 1.746F, 0.015F, 0.009F, {0.055F, 0.50F, 0.30F}, 0.03F, 0.08F, GemEffect::Change, 1.0F, 1.0F, {0.58F, 0.045F, 0.20F}, -1.0F}};
const char* const kPoses[] = {"lying", "up", "down"};
} // namespace

std::vector<std::string> gem_names() { std::vector<std::string> out; for (const auto& g : kGems) out.emplace_back(g.name); return out; }

bool grow_gem(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, bool film, PlantAsset& out, std::string* error) {
    const auto found = std::find_if(kGems.begin(), kGems.end(), [&](const Gem& g) { return name == g.name; });
    if (found == kGems.end()) { std::string known; for (const auto& g : kGems) known += std::string(known.empty() ? "" : ", ") + g.name; set_error(error, "no gem is called '" + name + "'; there are " + known); return false; }
    const Gem& g = *found; std::string cut = g.cut, pose = "lying";
    if (const auto it = settings.find("cut"); it != settings.end()) { cut = it->second; settings.erase(it); }
    if (const auto it = settings.find("pose"); it != settings.end()) { pose = it->second; settings.erase(it); }
    const geo::GemCutInfo* shape = geo::find_gem_cut(cut);
    if (shape == nullptr) { std::string known; for (const auto& c : geo::kGemCuts) known += std::string(known.empty() ? "" : ", ") + c.name; set_error(error, "cut is " + known); return false; }
    if (std::find(std::begin(kPoses), std::end(kPoses), pose) == std::end(kPoses)) { set_error(error, "pose is lying, up (table to the sky) or down (table on the ground)"); return false; }

    geo::GemCutDials d; float size = 0.03F, count = 1.0F, reflections = film ? 14.0F : 8.0F, fire = 1.0F, depth = 1.0F, haze = 1.0F, strength = 1.0F, patch = 1.0F, more = g.more, clarity = 1.0F, doubling = 1.0F, pleo = 1.0F, glow = 1.0F, mains = 0.0F; d.index = g.ior; Float3 tint{g.tint.x, g.tint.y, g.tint.z};
    Float3 through{g.through.x, g.through.y, g.through.z}; const bool star = g.effect == GemEffect::Star, change = g.effect == GemEffect::Change, opal = g.effect == GemEffect::Opal;
    if (!take_number(settings, "size", size, 0.002F, 10.0F, error) || !take_number(settings, "count", count, 1.0F, 40.0F, error) || !take_number(settings, "ratio", d.ratio, 1.0F, 4.0F, error) || !take_number(settings, "table", d.table, 0.2F, 0.9F, error) ||
        !take_number(settings, "crown", d.crown, 10.0F, 55.0F, error) || !take_number(settings, "pavilion", d.pavilion, 20.0F, 60.0F, error) || !take_number(settings, "girdle", d.girdle, 0.005F, 0.3F, error) || !take_number(settings, "dome", d.dome, 0.15F, 1.5F, error) ||
        !take_number(settings, "cutter", d.skill, 0.0F, 1.0F, error) || !take_number(settings, "facets", mains, 5.0F, 16.0F, error) || !take_number(settings, "star", d.star, 0.2F, 0.8F, error) || !take_number(settings, "halves", d.halves, 0.4F, 0.92F, error) || !take_number(settings, "culet", d.culet, 0.0F, 0.3F, error) ||
        !take_number(settings, "doubling", doubling, 0.0F, 3.0F, error) || !take_number(settings, "two_color", pleo, 0.0F, 1.5F, error) || !take_number(settings, "red_glow", glow, 0.0F, 15.0F, error) || !take_number(settings, "wobble", d.wobble, 0.0F, 1.0F, error) || !take_number(settings, "reflections", reflections, 2.0F, 24.0F, error) || !take_number(settings, "fire", fire, 0.0F, 4.0F, error) || !take_number(settings, "depth", depth, 0.0F, 4.0F, error) ||
        !take_number(settings, "haze", haze, 0.0F, 4.0F, error) || !take_number(settings, "clarity", clarity, 0.0F, 1.0F, error) || !take_color(settings, "color", through, error)) return false;
    if (g.effect != GemEffect::None && !change && (!take_number(settings, "effect", strength, 0.0F, 4.0F, error) || !take_number(settings, "patch", patch, 0.2F, 5.0F, error))) return false;
    if (star && !take_number(settings, "rays", more, 4.0F, 12.0F, error)) return false;
    std::array<float, 4> play{0.0F, 455.0F, 700.0F, name == "boulder-opal" ? 0.36F : 0.0F}, body{0.40F, 0.18F, 0.0F, 0.0F}; if (opal) {
        std::string pattern = name == "white-opal" ? "fleck" : name == "boulder-opal" || name == "crystal-opal" ? "pinfire" : "patchy"; if (name == "boulder-opal") { body = {0.10F, 0.8F, 0.0F, 0.15F}; play[1] = 435.0F; play[2] = 610.0F; } if (name == "crystal-opal") body = {0.35F, 0.6F, 0.0F, 1.0F}; if (name == "white-opal") body = {0.55F, 0.35F, 0.0F, 0.5F}; if (const auto it = settings.find("pattern"); it != settings.end()) { pattern = it->second; settings.erase(it); }
        const auto at = std::find_if(geo::kOpalPatterns.begin(), geo::kOpalPatterns.end(), [&](const char* p) { return pattern == p; }); if (at == geo::kOpalPatterns.end()) { std::string known; for (const char* p : geo::kOpalPatterns) known += std::string(known.empty() ? "" : ", ") + p; set_error(error, "pattern is " + known); return false; }
        play[0] = static_cast<float>(at - geo::kOpalPatterns.begin());
        if (!take_number(settings, "dead", more, 0.0F, 1.0F, error) || !take_number(settings, "blue", play[1], 400.0F, 700.0F, error) || !take_number(settings, "red", play[2], 400.0F, 760.0F, error) || !take_number(settings, "ironstone", play[3], 0.0F, 1.0F, error) ||
            !take_number(settings, "mix", body[0], 0.0F, 1.0F, error) || !take_number(settings, "soft", body[1], 0.0F, 1.0F, error) || !take_number(settings, "honeycomb", body[2], 0.0F, 1.0F, error) || !take_number(settings, "sheen", body[3], 0.0F, 3.0F, error)) return false;
        if (play[2] < play[1]) std::swap(play[1], play[2]);
    }
    if (change && !take_number(settings, "warm", more, 0.0F, 1.0F, error)) return false;
    if (g.effect != GemEffect::None && !take_color(settings, "effect_color", tint, error)) return false;

    d.mains = static_cast<int>(mains); const bool rough = cut == "rough"; Float3 rock{0.20F, 0.135F, 0.070F}; float cover = 0.45F;
    if (rough && (!take_color(settings, "rock_color", rock, error) || !take_number(settings, "rock", cover, 0.0F, 1.0F, error))) return false; if (rough) count = 1.0F;
    geo::SpecimenControls flaws; flaws.seed = seed; if (rough) { flaws.fractures = 0.2F; }
    for (const auto& info : geo::control_list()) if (const auto it = settings.find(info.name); it != settings.end() && std::string_view(info.name) != "seed" && std::string_view(info.name) != "growth" && std::string_view(info.name) != "elongation") {
        if (!geo::set_control(flaws, info.name, it->second)) { set_error(error, std::string(info.name) + " must be " + (info.is_vector ? "three numbers such as 0.8,0.4,0.2" : "a number") + " from " + std::to_string(info.low) + " to " + std::to_string(info.high) + ": " + info.help); return false; }
        settings.erase(it);
    }

    const auto gone = [&](Float3 c) { Vec3 a = geo::specimen_detail::absorb({c.x, c.y, c.z}, 3.0F); return a * depth; };
    auto made = std::make_shared<geo::SpecimenScene>(); made->name = std::string("gem ") + g.name;
    geo::SpecimenMaterial m; m.name = g.name; m.kind = geo::OpticKind::Clear; m.ior = g.ior; m.abbe = g.fire > 0.0F && fire > 0.0F ? (g.ior - 1.0F) / (0.5847F * g.fire * fire) : 0.0F; m.pleochroism = {1.0F + (g.other.x - 1.0F) * pleo, 1.0F + (g.other.y - 1.0F) * pleo, 1.0F + (g.other.z - 1.0F) * pleo}; m.zones = {g.axis.x, g.axis.y, g.axis.z, 0.0F}; m.glow = {g.glow * glow, 0.02F * g.glow * glow, 0.05F * g.glow * glow}; m.birefringence = g.twice * doubling;
    m.base = m.base2 = {std::pow(through.x, 0.4F), std::pow(through.y, 0.4F), std::pow(through.z, 0.4F)};
    m.absorb_a = m.absorb_b = m.absorb_c = gone(through); m.roughness = rough ? 0.03F : 0.008F; m.edge_round = 0.0F; m.cloud = {g.cloud * haze, 1.4F, 0.75F, 0.0F};
    // Natural stones keep healed cracks: feathery sheets that catch the light
    const float garden = std::clamp(0.35F * g.inside + (g.inside > 0.0F ? 2.0F * g.inside : 0.5F) * (1.0F - clarity), 0.0F, 1.0F);
    if (garden > 0.02F) m.veils = {1.0F + std::floor(4.0F * garden), 0.45F, 0.10F + 0.30F * garden, 0.0F};
    m.reflections = reflections; m.effect = g.effect; m.effect_strength = g.strength * strength; m.effect_scale = g.scale * patch; m.effect_more = star ? std::round(more) : more; m.effect_color = change ? gone(tint) : Vec3{tint.x, tint.y, tint.z};
    m.opal = play; m.opal_more = body; made->materials.push_back(m);

    // One stone, or a handful spilled on the table: no two of a size, a turn or a tone
    geo::specimen_detail::Random r{seed * 1664525U + 9U}; const int n = static_cast<int>(count); std::vector<std::array<float, 3>> taken;
    for (int i = 0; i < n; ++i) {
        const float w = n == 1 ? 1.0F : r.range(0.72F, 1.12F); d.seed = seed + static_cast<std::uint32_t>(i) * 31U;
        const geo::GemCut c = geo::make_gem_cut(*shape, d); geo::CrystalForm form = c.form; for (auto& f : form) f.d *= w;
        Vec3 up{0, 1, 0}, side{1, 0, 0}; const float turn = n == 1 ? 0.0F : r.range(0.0F, 6.2831853F);
        if (pose == "down") up = {0, -1, 0};
        else if (pose == "lying" && c.dome.x <= 0.0F && !rough && std::string_view(shape->name) != "rose") { // it has rolled onto its belly: one of the lowest facets lies on the ground
            Vec3 down{0, -1, 0}; float best = -1.0F; const float a = n == 1 ? 1.5707963F : r.range(0.0F, 6.2831853F); const Vec3 want{std::cos(a) * 0.65F, -0.76F, std::sin(a) * 0.65F};
            for (const auto& f : form) if (f.n.y < -0.4F && f.n.y > -0.95F && geo::dot3(f.n, want) > best) { best = geo::dot3(f.n, want); down = f.n; }
            const float l = std::sqrt(std::max(1.0e-6F, 1.0F - down.y * down.y)); const Vec3 out_{down.x / l, 0, down.z / l}; // turn about the level axis until that facet faces the ground
            // local y in the world, and local x: columns of the turn that takes `down` to (0,-1,0)
            const float cs = -down.y, sn = l; const Vec3 axis{-out_.z, 0, out_.x}; const auto turned = [&](Vec3 v) { return v * cs + geo::cross3(axis, v) * sn + axis * (geo::dot3(axis, v) * (1.0F - cs)); };
            const auto check = turned(down); const float s2 = check.y < -0.999F ? 1.0F : -1.0F; const auto turned2 = [&](Vec3 v) { return v * cs + geo::cross3(axis, v) * (sn * s2) + axis * (geo::dot3(axis, v) * (1.0F - cs)); };
            up = turned2(up); side = turned2(side);
        }
        const auto about = [&](Vec3 v) { return Vec3{v.x * std::cos(turn) + v.z * std::sin(turn), v.y, v.z * std::cos(turn) - v.x * std::sin(turn)}; };
        const geo::CrystalFrame f = geo::specimen_detail::frame_from(about(up), about(side)); const float reach = w * std::max(1.0F, c.half_length);
        float x = 0.0F, z = 0.0F; if (n > 1) for (int tries = 0; tries < 400; ++tries) { const float far_ = std::sqrt(r.unit()) * (1.2F + 0.02F * static_cast<float>(tries)) * std::sqrt(static_cast<float>(n)), a = r.range(0.0F, 6.2831853F); x = far_ * std::cos(a); z = far_ * std::sin(a); if (std::none_of(taken.begin(), taken.end(), [&](const auto& t) { return std::hypot(t[0] - x, t[1] - z) < t[2] + reach; })) break; }
        taken.push_back({x, z, reach});
        auto& k = geo::add_crystal(*made, std::move(form), {x, 0, z}, f, w, w * (c.dome.x > 0.0F ? c.dome.y : 0.8F), 0U, n == 1 ? 1.0F : r.range(0.85F, 1.18F)); k.dome = c.dome * w;
        k.id = geo::pcg_u32(seed * 7919U + static_cast<std::uint32_t>(i) * 104729U); const float lift = -k.lo.y; k.center.y += lift; k.lo.y += lift; k.hi.y += lift; // all stand on the same ground
    }
    if (rough) { // crumbly rock round the back and sides, broken away in front
        geo::SpecimenMaterial h; h.name = "host rock"; h.kind = geo::OpticKind::Opaque; h.base = {rock.x, rock.y, rock.z}; h.base2 = {rock.x * 0.42F, rock.y * 0.42F, rock.z * 0.46F}; h.roughness = 0.92F; h.patch_freq = 5.0F; made->materials.push_back(h);
        const Vec3 mid = made->crystals.front().center; const float long_ = std::max(1.0F, d.ratio > 0.0F ? d.ratio : shape->ratio), shrink = 0.62F - 0.75F * cover; const std::uint32_t s = seed * 13U + 7U;
        const auto body = [=](Vec3 p) {
            const Vec3 q = p - mid; const float l = std::max(geo::length3(q), 1.0e-4F), front = (0.18F * q.x + 0.42F * q.y + 0.89F * q.z) / l, open = std::clamp((front + 0.75F * geo::fbm_3d(q * 1.5F, 4, s) + shrink - 0.42F) * 3.2F, 0.0F, 1.0F);
            return 0.6F * (geo::length3({q.x / long_, q.y, q.z}) - 1.10F + 0.62F * open + 0.26F * geo::fbm_3d(q * 1.7F, 4, s + 1U) + 0.10F * std::abs(geo::fbm_3d(q * 5.0F, 4, s + 2U)) + 0.075F * geo::fbm_3d(q * 14.0F, 4, s + 5U));
        };
        geo::set_host(*made, body, mid - Vec3{1.5F * long_, 1.5F, 1.5F}, mid + Vec3{1.5F * long_, 1.5F, 1.5F}, film ? 0.022F : 0.035F, 1U);
        made->host_paint = [s](Vec3 p) { return geo::HostPaint{1U, std::clamp(0.30F + 1.9F * geo::fbm_3d(p * 3.2F, 5, s + 3U) + 0.8F * geo::fbm_3d(p * 17.0F, 3, s + 6U) + 0.9F * std::max(0.0F, geo::fbm_3d(p * 13.0F, 3, s + 4U) - 0.10F) * 3.0F, 0.0F, 1.0F)}; };
    }
    geo::apply_controls(*made, flaws);
    return place_specimen(std::move(made), size * 0.5F * (n > 1 ? 1.0F : 1.0F / std::max(1.0F, geo::make_gem_cut(*shape, d).half_length)), height, false, out, error);
}
} // namespace dve::vegetation
