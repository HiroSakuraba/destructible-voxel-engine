// `gem:NAME`: cut and polished stones. The cutter is dve/geology/gem_cuts.hpp; the light in them is player_gem.hlsli.
#include "crystal.hpp"
#include "dve/lapidary.hpp"
#include "opal_host.hpp"
#include "still_rock.hpp"
#include "stone_guest.hpp"
#include "plant_builder.hpp"
#include "plant_common.hpp"
#include "dve/geology/gem_cutting.hpp"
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
    Gem{"alexandrite", "cushion", 1.746F, 0.015F, 0.009F, {0.055F, 0.50F, 0.30F}, 0.03F, 0.08F, GemEffect::Change, 1.0F, 1.0F, {0.58F, 0.045F, 0.20F}, -1.0F},
    // Stones that are not clear (kBodies): here `through` is the colour of a thick piece in white light
    Gem{"jade", "cabochon", 1.66F, 0.0F, 0.0F, {0.155F, 0.32F, 0.145F}, 0.0F, 0.0F, GemEffect::Body, 1.0F, 1.0F, {1, 1, 1}, 0},
    Gem{"malachite", "cabochon", 1.85F, 0.0F, 0.0F, {0.036F, 0.26F, 0.115F}, 0.0F, 0.0F, GemEffect::Body, 1.0F, 1.0F, {1, 1, 1}, 0},
    Gem{"rhodochrosite", "cabochon", 1.75F, 0.0F, 0.0F, {0.68F, 0.26F, 0.26F}, 0.0F, 0.0F, GemEffect::Body, 1.0F, 1.0F, {1, 1, 1}, 0},
    Gem{"tigers-eye", "cabochon", 1.55F, 0.0F, 0.0F, {0.30F, 0.130F, 0.026F}, 0.0F, 0.0F, GemEffect::Body, 1.0F, 1.0F, {1, 1, 1}, 0},
    Gem{"olivine", "rough", 1.672F, 0.0F, 0.0F, {0.25F, 0.31F, 0.055F}, 0.0F, 0.0F, GemEffect::Body, 1.0F, 1.0F, {1, 1, 1}, 0},
    Gem{"ocean-jasper", "tumbled", 1.54F, 0.0F, 0.0F, {0.030F, 0.115F, 0.060F}, 0.0F, 0.0F, GemEffect::Body, 1.0F, 1.0F, {1, 1, 1}, 0}};
// What such a stone is made of (player_stone.hlsli). dense: light turned aside per half width, 2 as jelly .. 60 as paint; more: how much more the second part does
struct Body { const char* name; float mineral, dense, more, size; Vec3 second, third; float shareSecond, shareThird, veins, specks, skin, cells, silk, bend; Vec3 other; const char* crust; float broken; };
constexpr std::array kBodies{
    Body{"jade", 0, 5.0F, 1.7F, 1.0F, {0.44F, 0.55F, 0.38F}, {0.030F, 0.175F, 0.050F}, 0.30F, 0.35F, 0.10F, 0.0F, 0.0F, 0.45F, 0.0F, 1.0F, {0.27F, 0.115F, 0.038F}, "", 0.16F},
    Body{"malachite", 1, 55.0F, 1.0F, 1.0F, {0.20F, 0.55F, 0.33F}, {0.006F, 0.060F, 0.026F}, 0.32F, 0.30F, 0.05F, 0.0F, 0.0F, 1.4F, 0.6F, 1.6F, {0.10F, 0.05F, 0.02F}, "", 0.30F},
    Body{"rhodochrosite", 1, 9.0F, 3.5F, 0.8F, {0.88F, 0.66F, 0.58F}, {0.54F, 0.095F, 0.100F}, 0.34F, 0.30F, 0.0F, 0.0F, 0.0F, 1.2F, 0.15F, 1.4F, {0.10F, 0.05F, 0.03F}, "", 0.16F},
    Body{"tigers-eye", 2, 20.0F, 1.0F, 1.7F, {0.030F, 0.050F, 0.075F}, {0.050F, 0.016F, 0.006F}, 0.06F, 0.36F, 0.16F, 0.0F, 0.0F, 1.0F, 1.0F, 1.0F, {1.0F, 0.50F, 0.095F}, "", 0.25F},
    Body{"olivine", 3, 2.6F, 2.0F, 10.0F, {0.045F, 0.27F, 0.050F}, {0.012F, 0.011F, 0.011F}, 0.05F, 0.035F, 0.09F, 0.0F, 0.0F, 1.2F, 1.4F, 1.0F, {0.20F, 0.13F, 0.050F}, "basalt", 0.05F},
    Body{"ocean-jasper", 4, 15.0F, 1.0F, 1.25F, {0.74F, 0.64F, 0.53F}, {0.52F, 0.25F, 0.075F}, 0, 0, 0, 0, 0, 0, 0, 1.0F, {0.34F, 0.060F, 0.024F}, "", 0.30F}};
// No two finds of ocean jasper look alike: kinds that turn up again and again, after photographs. A seed picks one and shifts its shares and colours a little
struct Ocean { const char* name; Vec3 moss, ring, heart, red, agate, ochre; float orbs, size, agates, jasper, hollows; };
constexpr std::array kOceans{
    Ocean{"moss", {0.022F, 0.095F, 0.055F}, {0.78F, 0.66F, 0.54F}, {0.56F, 0.27F, 0.080F}, {0.34F, 0.075F, 0.030F}, {0.82F, 0.84F, 0.85F}, {0.50F, 0.33F, 0.10F}, 0.75F, 1.00F, 0.40F, 0.0F, 0.45F},
    Ocean{"tidepool", {0.10F, 0.115F, 0.050F}, {0.50F, 0.62F, 0.76F}, {0.24F, 0.33F, 0.46F}, {0.30F, 0.09F, 0.04F}, {0.86F, 0.87F, 0.88F}, {0.36F, 0.27F, 0.11F}, 0.90F, 1.00F, 0.55F, 0.0F, 0.40F},
    Ocean{"leopard", {0.30F, 0.23F, 0.13F}, {0.76F, 0.60F, 0.46F}, {0.44F, 0.215F, 0.030F}, {0.42F, 0.13F, 0.035F}, {0.76F, 0.70F, 0.66F}, {0.52F, 0.29F, 0.045F}, 1.00F, 0.62F, 0.45F, 0.0F, 0.40F},
    Ocean{"sunset", {0.012F, 0.105F, 0.085F}, {0.70F, 0.50F, 0.44F}, {0.48F, 0.15F, 0.055F}, {0.31F, 0.055F, 0.022F}, {0.66F, 0.62F, 0.68F}, {0.52F, 0.30F, 0.050F}, 0.10F, 1.00F, 0.16F, 0.62F, 0.0F},
    Ocean{"kelp", {0.008F, 0.058F, 0.062F}, {0.22F, 0.40F, 0.40F}, {0.62F, 0.30F, 0.028F}, {0.60F, 0.27F, 0.022F}, {0.34F, 0.52F, 0.50F}, {0.64F, 0.34F, 0.030F}, 0.55F, 1.25F, 0.22F, 0.36F, 0.0F},
    Ocean{"pearl", {0.21F, 0.17F, 0.075F}, {0.76F, 0.68F, 0.70F}, {0.42F, 0.25F, 0.080F}, {0.36F, 0.10F, 0.05F}, {0.70F, 0.68F, 0.76F}, {0.48F, 0.36F, 0.16F}, 1.00F, 0.85F, 0.60F, 0.0F, 0.40F},
    Ocean{"harbor", {0.030F, 0.070F, 0.055F}, {0.74F, 0.58F, 0.50F}, {0.46F, 0.12F, 0.045F}, {0.36F, 0.070F, 0.030F}, {0.80F, 0.78F, 0.81F}, {0.46F, 0.20F, 0.05F}, 0.65F, 0.70F, 0.45F, 0.34F, 0.25F},
    Ocean{"ember", {0.030F, 0.085F, 0.060F}, {0.70F, 0.50F, 0.44F}, {0.46F, 0.14F, 0.045F}, {0.40F, 0.085F, 0.026F}, {0.74F, 0.61F, 0.67F}, {0.58F, 0.27F, 0.050F}, 0.10F, 0.60F, 0.06F, 0.95F, 0.0F},
    Ocean{"forest", {0.010F, 0.045F, 0.026F}, {0.80F, 0.70F, 0.58F}, {0.60F, 0.33F, 0.20F}, {0.34F, 0.08F, 0.03F}, {0.70F, 0.77F, 0.86F}, {0.42F, 0.34F, 0.06F}, 0.62F, 0.50F, 0.28F, 0.0F, 0.20F}};
// Light swallowed per unit so that a thick piece throws back `tone` when `aside` turns light about: of the share a that lives on at every turn, a / (1 + sqrt(3 (1 - a))) comes back
Vec3 swallowed(Vec3 tone, float aside) {
    const auto one = [&](float r) { r = std::clamp(r, 0.002F, 0.97F); float lo = 0.0F, hi = 1.0F; for (int i = 0; i < 40; ++i) { const float a = 0.5F * (lo + hi); (a / (1.0F + std::sqrt(3.0F * (1.0F - a))) < r ? lo : hi) = a; } return aside * (1.0F - lo) / std::max(lo, 1.0e-4F); };
    return {one(tone.x), one(tone.y), one(tone.z)};
}
const char* const kPoses[] = {"lying", "up", "down"};
} // namespace

std::vector<std::string> gem_names() { std::vector<std::string> out; for (const auto& g : kGems) out.emplace_back(g.name); return out; }

bool grow_gem(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, bool film, PlantAsset& out, std::string* error) {
    const auto found = std::find_if(kGems.begin(), kGems.end(), [&](const Gem& g) { return name == g.name; });
    if (found == kGems.end()) { std::string known; for (const auto& g : kGems) known += std::string(known.empty() ? "" : ", ") + g.name; set_error(error, "no gem is called '" + name + "'; there are " + known); return false; }
    const Gem& g = *found; std::string cut = g.cut, pose = "lying";
    float draft = 0.0F; if (!take_number(settings, "draft", draft, 0.0F, 1.0F, error)) return false; // 1: while it is being cut, from what is known of the stone; coarser rock, no far levels
    std::string stone_key = name + " " + std::to_string(seed); for (const auto& [key, value] : settings) if (key != "work") stone_key += " " + key + "=" + value;
    if (const auto it = settings.find("cut"); it != settings.end()) { cut = it->second; settings.erase(it); }
    if (const auto it = settings.find("pose"); it != settings.end()) { pose = it->second; settings.erase(it); }
    const geo::GemCutInfo* shape = geo::find_gem_cut(cut);
    if (shape == nullptr) { std::string known; for (const auto& c : geo::kGemCuts) known += std::string(known.empty() ? "" : ", ") + c.name; set_error(error, "cut is " + known); return false; }
    if (std::find(std::begin(kPoses), std::end(kPoses), pose) == std::end(kPoses)) { set_error(error, "pose is lying, up (table to the sky) or down (table on the ground)"); return false; }

    geo::GemCutDials d; float size = 0.03F, count = 1.0F, reflections = film ? 14.0F : 8.0F, fire = 1.0F, depth = 1.0F, haze = 1.0F, strength = 1.0F, patch = 1.0F, more = g.more, clarity = 1.0F, doubling = 1.0F, pleo = 1.0F, glow = 1.0F, mains = 0.0F; d.index = g.ior; Float3 tint{g.tint.x, g.tint.y, g.tint.z};
    Float3 through{g.through.x, g.through.y, g.through.z}; const bool star = g.effect == GemEffect::Star, change = g.effect == GemEffect::Change, opal = g.effect == GemEffect::Opal, solid = g.effect == GemEffect::Body;
    Body b{}; if (solid) b = *std::find_if(kBodies.begin(), kBodies.end(), [&](const Body& k) { return name == k.name; }); float translucence = 1.0F;
    const bool sized = settings.contains("size");
    if (!take_number(settings, "size", size, 0.002F, 10.0F, error) || !take_number(settings, "count", count, 1.0F, 40.0F, error) || !take_number(settings, "ratio", d.ratio, 1.0F, 4.0F, error) || !take_number(settings, "table", d.table, 0.2F, 0.9F, error) ||
        !take_number(settings, "crown", d.crown, 10.0F, 55.0F, error) || !take_number(settings, "pavilion", d.pavilion, 20.0F, 60.0F, error) || !take_number(settings, "girdle", d.girdle, 0.005F, 0.3F, error) || !take_number(settings, "dome", d.dome, 0.15F, 1.5F, error) ||
        !take_number(settings, "cutter", d.skill, 0.0F, 1.0F, error) || !take_number(settings, "facets", mains, 5.0F, 16.0F, error) || !take_number(settings, "star", d.star, 0.2F, 0.8F, error) || !take_number(settings, "halves", d.halves, 0.4F, 0.92F, error) || !take_number(settings, "culet", d.culet, 0.0F, 0.3F, error) ||
        !take_number(settings, "doubling", doubling, 0.0F, 3.0F, error) || !take_number(settings, "two_color", pleo, 0.0F, 1.5F, error) || !take_number(settings, "red_glow", glow, 0.0F, 15.0F, error) || !take_number(settings, "wobble", d.wobble, 0.0F, 1.0F, error) || !take_number(settings, "reflections", reflections, 2.0F, 24.0F, error) || !take_number(settings, "fire", fire, 0.0F, 4.0F, error) || !take_number(settings, "depth", depth, 0.0F, 4.0F, error) ||
        !take_number(settings, "haze", haze, 0.0F, 4.0F, error) || !take_number(settings, "clarity", clarity, 0.0F, 1.0F, error) || !take_color(settings, "color", through, error)) return false;
    Ocean sea = kOceans[0]; float rings = 1.0F, druse = 1.0F; const bool ocean = solid && b.mineral == 4.0F;
    if (ocean) {
        geo::specimen_detail::Random find{seed * 6151U + 3U}; std::size_t style = std::min<std::size_t>(kOceans.size() - 1U, static_cast<std::size_t>(find.range(0.0F, static_cast<float>(kOceans.size())))); float variety = 1.0F;
        if (const auto it = settings.find("style"); it != settings.end()) {
            const auto at = std::find_if(kOceans.begin(), kOceans.end(), [&](const Ocean& k) { return it->second == k.name; });
            if (at == kOceans.end()) { std::string known; for (const auto& k : kOceans) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "style is " + known); return false; }
            style = static_cast<std::size_t>(at - kOceans.begin()); settings.erase(it);
        }
        if (!take_number(settings, "variety", variety, 0.0F, 3.0F, error)) return false;
        sea = kOceans[style]; const auto vary = [&](float& share) { if (share > 0.0F) share = std::clamp(share * std::exp(variety * find.range(-0.35F, 0.30F)), 0.0F, 1.0F); };
        vary(sea.orbs); vary(sea.agates); vary(sea.jasper); vary(sea.hollows); sea.size *= std::exp(variety * find.range(-0.25F, 0.25F));
        for (Vec3* v : {&sea.moss, &sea.ring, &sea.heart, &sea.red, &sea.agate, &sea.ochre}) { const float light = 0.22F * variety * find.range(-1.0F, 1.0F), warm = 0.12F * variety * find.range(-1.0F, 1.0F); *v = {std::min(v->x * std::exp(light + warm), 0.9F), std::min(v->y * std::exp(light), 0.9F), std::min(v->z * std::exp(light - warm), 0.9F)}; }
        const auto tone = [&](const char* key, Vec3& v) { Float3 k{v.x, v.y, v.z}; const bool good = take_color(settings, key, k, error); v = {k.x, k.y, k.z}; return good; };
        if (const auto& given = through; given.x != g.through.x || given.y != g.through.y || given.z != g.through.z) sea.moss = {through.x, through.y, through.z}; // color= is the moss
        if (!tone("ring_color", sea.ring) || !tone("heart_color", sea.heart) || !tone("jasper_color", sea.red) || !tone("agate_color", sea.agate) || !tone("streak_color", sea.ochre) ||
            !take_number(settings, "orbs", sea.orbs, 0.0F, 1.0F, error) || !take_number(settings, "orb_size", sea.size, 0.2F, 4.0F, error) || !take_number(settings, "agate", sea.agates, 0.0F, 1.0F, error) || !take_number(settings, "jasper", sea.jasper, 0.0F, 1.0F, error) ||
            !take_number(settings, "hollows", sea.hollows, 0.0F, 1.0F, error) || !take_number(settings, "rings", rings, 0.2F, 4.0F, error) || !take_number(settings, "druse", druse, 0.2F, 5.0F, error) || !take_number(settings, "translucence", translucence, 0.1F, 10.0F, error) ||
            !take_number(settings, "patch", patch, 0.2F, 5.0F, error) || !take_number(settings, "bend", b.bend, 0.0F, 4.0F, error)) return false;
        through = {sea.moss.x, sea.moss.y, sea.moss.z};
    } else if (solid) { // what it is made of
        const auto tone = [&](const char* key, Vec3& v) { Float3 c{v.x, v.y, v.z}; const bool good = take_color(settings, key, c, error); v = {c.x, c.y, c.z}; return good; };
        if (!tone("second_color", b.second) || !tone("third_color", b.third) || !tone(b.mineral == 2.0F ? "silk_color" : b.mineral == 3.0F ? "bronze_color" : "skin_color", b.other) || !take_number(settings, "second", b.shareSecond, 0.0F, 1.0F, error) || !take_number(settings, "third", b.shareThird, 0.0F, 1.0F, error) ||
            !take_number(settings, "translucence", translucence, 0.1F, 10.0F, error) || !take_number(settings, "patch", patch, 0.2F, 5.0F, error) || !take_number(settings, "veins", b.veins, 0.0F, 1.0F, error) || !take_number(settings, "specks", b.specks, 0.0F, 1.0F, error) || !take_number(settings, "skin", b.skin, 0.0F, 1.5F, error) ||
            !take_number(settings, b.mineral == 1.0F ? "layers" : "cells", b.cells, 0.0F, 3.0F, error) || !take_number(settings, "silk", b.silk, 0.0F, 3.0F, error) || !take_number(settings, "bend", b.bend, 0.0F, 4.0F, error)) return false;
    }
    if (!take_number(settings, "roundness", d.round, 0.0F, 8.0F, error) || !take_number(settings, "uneven", d.uneven, 0.0F, 1.0F, error)) return false;
    if (g.effect != GemEffect::None && !change && !solid && (!take_number(settings, "effect", strength, 0.0F, 4.0F, error) || !take_number(settings, "patch", patch, 0.2F, 5.0F, error))) return false;
    if (star && !take_number(settings, "rays", more, 4.0F, 12.0F, error)) return false;
    std::array<float, 4> play{0.0F, 455.0F, 700.0F, name == "boulder-opal" ? 0.36F : 0.0F}, body{0.40F, 0.18F, 0.0F, 0.0F}; if (opal) {
        std::string pattern = name == "white-opal" ? "fleck" : name == "boulder-opal" || name == "crystal-opal" ? "pinfire" : "patchy"; if (name == "boulder-opal") { body = {0.10F, 0.8F, 0.0F, 0.15F}; play[1] = 435.0F; play[2] = 610.0F; } if (name == "crystal-opal") body = {0.35F, 0.6F, 0.0F, 1.0F}; if (name == "white-opal") body = {0.55F, 0.35F, 0.0F, 0.5F}; if (const auto it = settings.find("pattern"); it != settings.end()) { pattern = it->second; settings.erase(it); }
        const auto at = std::find_if(geo::kOpalPatterns.begin(), geo::kOpalPatterns.end(), [&](const char* p) { return pattern == p; }); if (at == geo::kOpalPatterns.end()) { std::string known; for (const char* p : geo::kOpalPatterns) known += std::string(known.empty() ? "" : ", ") + p; set_error(error, "pattern is " + known); return false; }
        play[0] = static_cast<float>(at - geo::kOpalPatterns.begin());
        if (!take_number(settings, "dead", more, 0.0F, 1.0F, error) || !take_number(settings, "blue", play[1], 400.0F, 700.0F, error) || !take_number(settings, "red", play[2], 400.0F, 760.0F, error) || !take_number(settings, "ironstone", play[3], 0.0F, 1.0F, error) ||
            !take_number(settings, "mix", body[0], 0.0F, 1.0F, error) || !take_number(settings, "soft", body[1], 0.0F, 1.0F, error) || !take_number(settings, "honeycomb", body[2], 0.0F, 1.0F, error) || !take_number(settings, "sheen", body[3], 0.0F, 3.0F, error)) return false;
        float nuts = 0.0F; if (!take_number(settings, "nuts", nuts, 0.0F, 3.0F, error)) return false; if (nuts > 0.0F) { body[2] = -nuts; play[3] = 0.0F; } // ironstone balls with opal between them
        if (play[2] < play[1]) std::swap(play[1], play[2]);
    }
    if (change && !take_number(settings, "warm", more, 0.0F, 1.0F, error)) return false;
    if (g.effect != GemEffect::None && !solid && !take_color(settings, "effect_color", tint, error)) return false;

    Float3 potch = name == "black-opal" ? Float3{0.070F, 0.100F, 0.150F} : name == "boulder-opal" ? Float3{0.52F, 0.36F, 0.20F} : name == "fire-opal" ? Float3{0.62F, 0.26F, 0.07F} : Float3{0.55F, 0.55F, 0.54F}; // dull opal: blue-grey, honey, orange, milk
    float held = 0.0F; if (!opal && !take_number(settings, "dop", held, -2.0F, 2.0F, error)) return false; // on a stick: 1 red wax, 2 glue; below 0: underneath
    geo::OpalSeam seam; seam.dop = static_cast<int>(held); std::string work; float wet = 0.0F; if (const auto it = settings.find("work"); it != settings.end()) { work = it->second; settings.erase(it); }
    if (opal) { // colour in bars through the stone instead of everywhere
        geo::specimen_detail::Random lie{seed * 7411U + 21U}; if (!take_color(settings, "potch", potch, error)) return false; float bars = 0.0F, dip = lie.range(0.02F, 0.22F), polish = -1.0F; const float way = lie.range(0.0F, 6.2831853F); seam.phase = {lie.range(0.0F, 6.2831853F), lie.range(0.0F, 6.2831853F), lie.range(0.0F, 6.2831853F)}; seam.shift = lie.range(-0.25F, 0.25F);
        if (!take_number(settings, "bars", bars, 0.0F, 6.0F, error) || !take_number(settings, "bar", seam.thick, 0.01F, 2.0F, error) || !take_number(settings, "bar_gap", seam.gap, 0.05F, 2.0F, error) || !take_number(settings, "bar_wave", seam.wave, 0.0F, 0.5F, error) ||
            !take_number(settings, "bar_dip", dip, 0.0F, 1.0F, error) || !take_number(settings, "bar_height", seam.shift, -1.0F, 1.0F, error) || !take_number(settings, "bar_rock", seam.rock, 0.0F, 2.0F, error) || !take_number(settings, "polish", polish, 0.0F, 1.0F, error) || !take_number(settings, "wet", wet, 0.0F, 1.0F, error)) return false;
        seam.bars = static_cast<int>(bars); seam.dip_x = dip * std::cos(way); seam.dip_z = dip * std::sin(way); seam.polish = polish;
        float flawed = 0.0F; if (!take_number(settings, "flawed", flawed, 0.0F, 1.0F, error)) return false; // most rough opal is spoilt somewhere, no two alike
        { const float u = lie.range(0.55F, 1.0F), t = lie.range(-0.35F, 1.0F), c = lie.range(0.0F, 3.6F), k = lie.range(-0.45F, 1.0F); seam.uneven = flawed * u; seam.tongues = flawed * std::max(0.0F, t); seam.cracks = std::floor(flawed * c); seam.specks = flawed * std::max(0.0F, k); }
    }
    d.mains = static_cast<int>(mains); const bool rough = cut == "rough"; if (rough && !take_number(settings, "broken", d.broken, 0.0F, 1.0F, error)) return false; d.block = rough && solid && b.mineral != 3.0F; if (d.block) d.seed = seed; Float3 rock{0.20F, 0.135F, 0.070F}; float cover = 0.45F;
    float chips = 0.5F, hackly = 1.0F; if (d.block) { if (d.broken == 0.0F) d.broken = 0.6F; if (!take_number(settings, "wet", wet, 0.0F, 1.0F, error) || !take_number(settings, "chips", chips, 0.0F, 1.0F, error) || !take_number(settings, "hackly", hackly, 0.0F, 3.0F, error)) return false; }
    StoneGuest guest; if (settings.contains("inside")) { if (!rough || (!opal && !solid)) { set_error(error, "inside is for cut=rough, of an opal or a stone that is not clear"); return false; } if (!work.empty()) { set_error(error, "a stone with something inside does not go over the machines; inside_cut=across or half saws it open"); return false; } }
    if (rough && !guest.take(settings, film, seed, error)) return false; if (guest.here()) { cover = 0.62F; count = 1.0F; }
    OpalHost lies; float bark_wide = 0.0F; Float3 bark_tone{0.62F, 0.52F, 0.38F}, bark_edge{0.50F, 0.22F, 0.05F}; std::map<std::string, std::string> stone; std::string crust = name == "boulder-opal" ? "ironstone" : name == "black-opal" ? "claystone" : name == "crystal-opal" || name == "fire-opal" ? "tuff" : opal ? "sandstone" : solid ? b.crust : ""; if (solid && crust.empty()) cover = 0.0F;
    if (rough) { // the rock it was found in: opal of Ethiopia and Mexico in volcanic tuff, that of Australia in sandstone or ironstone
        if (const auto it = settings.find("crust"); it != settings.end()) { crust = it->second == "none" ? "" : it->second; settings.erase(it); }
        for (auto it = settings.begin(); it != settings.end();) if (it->first.starts_with("crust_")) { stone.emplace(it->first.substr(6), it->second); it = settings.erase(it); } else ++it;
        // Rock beside opal is weathered: browner and duller than the kind in the hand. rock_color= gives it another tone, light and dark grains with it
        const bool own = settings.contains("rock_color"); Float3 tone = crust == "hematite" ? Float3{0.125F, 0.060F, 0.028F} : crust == "tuff" ? Float3{0.36F, 0.275F, 0.175F} : crust == "sandstone" ? Float3{0.44F, 0.345F, 0.23F} : crust == "limonite" ? Float3{0.27F, 0.150F, 0.040F} : Float3{};
        if (own) { auto copy = settings; if (!take_color(copy, "rock_color", tone, error)) return false; }
        const auto text = [](Float3 c) { char s[16]; std::snprintf(s, sizeof s, "#%02x%02x%02x", static_cast<unsigned>(byte_of(linear_to_srgb(std::min(c.x, 1.0F)))), static_cast<unsigned>(byte_of(linear_to_srgb(std::min(c.y, 1.0F)))), static_cast<unsigned>(byte_of(linear_to_srgb(std::min(c.z, 1.0F))))); return std::string(s); };
        if (!crust.empty() && tone.x > 0.0F) { stone.emplace("rock_light", text(tone * 1.45F)); stone.emplace("rock_color", text(tone)); stone.emplace("rock_dark", text(tone * 0.42F)); }
    }
    if (rough && (!take_color(settings, "rock_color", rock, error) || !take_number(settings, "rock", cover, 0.0F, 1.0F, error))) return false; if (!work.empty() || (rough && !(d.block && crust.empty() && cover <= 0.0F))) count = 1.0F; // one on the bench, one in its rock
    if (rough && opal) { // rock that reaches into the opal is of the kind outside
        const Float3 t = settings.contains("bars") || crust.empty() || crust == "tuff" ? rock : crust == "ironstone" || crust == "hematite" || crust == "opalized-wood" || crust == "limonite" ? Float3{0.20F, 0.095F, 0.040F} : crust == "basalt" || crust == "andesite" || crust == "dacite" || crust == "obsidian" || crust == "perlite" ? Float3{0.13F, 0.12F, 0.11F} : Float3{0.60F, 0.53F, 0.42F};
        seam.tongue_tone = {t.x, t.y, t.z};
    }
    if (rough && opal) { // where the rock leaves room for it
        if (const auto it = settings.find("hold"); it != settings.end()) { const auto at_ = std::find_if(OpalHost::kNames.begin(), OpalHost::kNames.end(), [&](const char* p) { return it->second == p; }); if (at_ == OpalHost::kNames.end()) { std::string known; for (const char* p : OpalHost::kNames) known += std::string(known.empty() ? "" : ", ") + p; set_error(error, "hold is " + known); return false; } lies.hold = static_cast<OpalHost::Hold>(at_ - OpalHost::kNames.begin()); settings.erase(it); }
        if (lies.hold != OpalHost::Hold::Skin && (!take_number(settings, "opal_share", lies.share, 0.0F, 1.0F, error) || !take_number(settings, "opal_size", lies.size, 0.3F, 4.0F, error) || !take_number(settings, "opal_wander", lies.wave, 0.0F, 3.0F, error) || !take_number(settings, "opal_dip", lies.dip, -2.0F, 2.0F, error) || !take_number(settings, "bark", bark_wide, 0.0F, 0.6F, error) || !take_color(settings, "bark_color", bark_tone, error) || !take_color(settings, "bark_edge", bark_edge, error))) return false;
        if (crust == "opalized-wood") { // wood and opal follow the same rings
            float across = 0.0F; geo::specimen_detail::Random tree{seed * 5303U + 9U}; lies.wood.turn = tree.range(-0.8F, 0.8F); lies.wood.salt = (seed * 31U + 7U) % 9973U;
            if (!take_number(settings, "heart", lies.wood.heart, 0.0F, 4.0F, error) || !take_number(settings, "heart_turn", lies.wood.turn, -7.0F, 7.0F, error) || !take_number(settings, "wood_ring", lies.wood.ring, 0.02F, 1.0F, error) || !take_number(settings, "wood_wave", lies.wood.wave, 0.0F, 4.0F, error) || !take_number(settings, "across", across, 0.0F, 1.0F, error)) return false; lies.wood.across = across > 0.5F;
            for (const auto& [key, value] : {std::pair{"heart", lies.wood.heart}, {"heart_turn", lies.wood.turn}, {"wood_ring", lies.wood.ring}, {"wood_wave", lies.wood.wave}, {"across", across}, {"wood_seed", static_cast<float>(lies.wood.salt)}}) stone.insert_or_assign(key, std::to_string(value));
        }
        if (lies.hold != OpalHost::Hold::Skin && crust.empty()) { set_error(error, "hold=" + std::string(OpalHost::kNames[static_cast<std::size_t>(lies.hold)]) + " needs a rock: crust=none leaves nothing to hold the opal"); return false; }
    }
    geo::SpecimenControls flaws; flaws.seed = seed; if (rough) { flaws.fractures = 0.2F; }
    for (const auto& info : geo::control_list()) if (const auto it = settings.find(info.name); it != settings.end() && std::string_view(info.name) != "seed" && std::string_view(info.name) != "growth" && std::string_view(info.name) != "elongation") {
        if (!geo::set_control(flaws, info.name, it->second)) { set_error(error, std::string(info.name) + " must be " + (info.is_vector ? "three numbers such as 0.8,0.4,0.2" : "a number") + " from " + std::to_string(info.low) + " to " + std::to_string(info.high) + ": " + info.help); return false; }
        settings.erase(it);
    }

    const auto gone = [&](Float3 c) { Vec3 a = geo::specimen_detail::absorb({c.x, c.y, c.z}, 3.0F); return a * depth; };
    auto made = std::make_shared<geo::SpecimenScene>(); made->name = std::string("gem ") + g.name;
    geo::SpecimenMaterial m; m.name = g.name; m.kind = geo::OpticKind::Clear; m.ior = g.ior; m.abbe = g.fire > 0.0F && fire > 0.0F ? (g.ior - 1.0F) / (0.5847F * g.fire * fire) : 0.0F; m.pleochroism = {1.0F + (g.other.x - 1.0F) * pleo, 1.0F + (g.other.y - 1.0F) * pleo, 1.0F + (g.other.z - 1.0F) * pleo}; m.zones = {g.axis.x, g.axis.y, g.axis.z, 0.0F}; m.glow = {g.glow * glow, 0.02F * g.glow * glow, 0.05F * g.glow * glow}; m.birefringence = g.twice * doubling;
    m.base = m.base2 = {std::pow(through.x, 0.4F), std::pow(through.y, 0.4F), std::pow(through.z, 0.4F)};
    m.absorb_a = m.absorb_b = m.absorb_c = gone(through); m.roughness = rough ? solid ? 0.16F : 0.03F : 0.008F; m.edge_round = 0.0F; m.cloud = {g.cloud * haze, 1.4F, 0.75F, 0.0F};
    if (solid) {
        const float aside = b.dense * haze / translucence; const Vec3 main{through.x, through.y, through.z}; m.base = main; m.base2 = b.second; m.cloud = {aside, b.size / patch, b.more, 0.0F}; m.roughness = rough ? d.block ? std::lerp(0.44F, 0.13F, wet) : b.broken : 0.02F;
        m.absorb_a = swallowed(main, aside) * depth; m.absorb_b = swallowed(b.second, aside * (b.mineral == 3.0F ? 1.0F : b.more)) * depth; m.absorb_c = swallowed(b.third, aside) * depth;
        if (ocean) { // for one part of light turned aside
            const auto part = [&](Vec3 v) { return swallowed(v, 1.0F) * depth; }; m.base = {0.45F * sea.moss.x + 0.35F * sea.ring.x + 0.2F * sea.agate.x, 0.45F * sea.moss.y + 0.35F * sea.ring.y + 0.2F * sea.agate.y, 0.45F * sea.moss.z + 0.35F * sea.ring.z + 0.2F * sea.agate.z}; m.base2 = sea.ring;
            m.absorb_a = part(sea.moss); m.absorb_b = part(sea.ring); m.absorb_c = part(sea.heart); m.body_tones = {part(sea.agate), part(sea.ochre)}; const Vec3 iron = part(sea.red); tint = {iron.x, iron.y, iron.z};
            play = {b.mineral, sea.orbs, sea.agates, sea.jasper}; body = {sea.size, sea.hollows, rings, druse}; more = b.bend;
        } else {
        play = {b.mineral, b.shareSecond, b.shareThird, b.veins}; body = {b.specks, b.skin, b.cells, b.silk}; more = b.bend; const Vec3 o = b.mineral == 2.0F ? b.other : swallowed(b.other, aside * (b.mineral == 0.0F ? 2.6F : 1.0F)); tint = {o.x, o.y, o.z};
        }
    }
    // Natural stones keep healed cracks: feathery sheets that catch the light
    const float garden = std::clamp(0.35F * g.inside + (g.inside > 0.0F ? 2.0F * g.inside : 0.5F) * (1.0F - clarity), 0.0F, 1.0F);
    if (garden > 0.02F) m.veils = {1.0F + std::floor(4.0F * garden), 0.45F, 0.10F + 0.30F * garden, 0.0F};
    m.reflections = reflections; m.effect = g.effect; m.effect_strength = g.strength * strength; m.effect_scale = g.scale * patch; m.effect_more = star ? std::round(more) : more; m.effect_color = change ? gone(tint) : Vec3{tint.x, tint.y, tint.z};
    m.opal = play; m.opal_more = body; if (!work.empty() && !d.block) m.roughness = 0.008F;
    const geo::CrystalForm as_found = geo::make_gem_cut(*shape, d).form; geo::GemWorkpiece bench{as_found}; // what the machines have done to it
    if (!guest.fit(as_found, error)) return false; if (guest.here() && !sized) size = 2.0F * std::max(1.0F, geo::make_gem_cut(*shape, d).half_length) * guest.length_of(1.0F);
    if (!work.empty()) { if (geo::make_gem_cut(*shape, d).dome.x > 0.0F) { set_error(error, "work starts from a stone without a dome: cut=rough or a faceted cut"); return false; } std::string why; if (!geo::work_gem(bench, work, why)) { set_error(error, "work: " + why); return false; } }
    if (seam.polish < 0.0F) seam.polish = work.empty() ? 1.0F : bench.polish(); seam.polish = std::max(seam.polish, 0.9F * wet); seam.origin = bench.origin(); seam.natural = guest.here() && opal ? -1 : rough ? bench.natural_faces() : 0; if (seam.bars > 0) m.base2 = {potch.x, potch.y, potch.z}; seam.ground = bench.faceted() ? 1 : 0; const bool rocky = rough && (opal || !crust.empty() || cover > 0.0F) && (bench.dome().x <= 0.0F || lies.hold != OpalHost::Hold::Skin); if (bench.dome().x > 0.0F && crust == "opalized-wood") stone.insert_or_assign("wood_lift", std::to_string(bench.origin().y)); m.seam = seam; made->materials.push_back(m);

    // Broken stones have a real broken surface: for the polygons, the cubes and the shadows alike
    std::shared_ptr<const geo::BrokenStone> breaks; if (d.block) breaks = std::make_shared<geo::BrokenStone>(as_found, seed, chips, hackly); // the rock round a stone follows it
    const bool broken = d.block && !bench.faceted() && bench.dome().x <= 0.0F; if (broken) made->materials.front().broken = true;
    const auto broken_skin = [&](const geo::CrystalForm& block, const geo::GemWorkpiece& piece, std::uint32_t salt, float size) { // `size`: a stone of a handful is a little larger or smaller
        const auto hits = d.block ? std::make_shared<const geo::BrokenStone>(block, salt, chips, hackly) : nullptr; const auto found_ = [hits, block, salt](Vec3 q) { if (hits) return hits->distance(q); float e = -1.0e9F; for (const auto& f : block) e = std::max(e, geo::dot3(f.n, q) - f.d); return e > 0.2F ? e : e + 0.05F * geo::fbm_3d(q * 2.6F, 3, salt + 3U) + 0.012F * geo::fbm_3d(q * 9.0F, 3, salt + 5U); }; auto skin = std::make_shared<geo::CrystalSkin>(); skin->size = size;
        const geo::CrystalForm cuts = piece.cuts(); const Vec3 from = piece.origin(); const float in = 1.0F / size; const auto sawn = [cuts, from, in](Vec3 q) { float e = -1.0e9F; for (const auto& f : cuts) e = std::max(e, geo::dot3(f.n, q * in + from) - f.d); return e; };
        skin->distance = [found_, from, sawn, size, in, guest](Vec3 q) { const Vec3 p = q * in + from; float e = std::max(found_(p), 0.7F * sawn(q)); if (guest.here()) e = std::max({e, guest.opened(p), 0.8F * guest.hollow(p)}); return size * e; }; if (guest.sawn()) skin->worked = [guest, from, in](Vec3 q) { return guest.opened(q * in + from) > -0.004F; }; if (!cuts.empty()) skin->worked = [sawn](Vec3 q) { return sawn(q) > -0.004F; };
        geo::ProceduralShape shape_{}; Vec3 lo{9, 9, 9}, hi{-9, -9, -9}; for (const Vec3 corner : geo::specimen_detail::corners(piece.form())) { const Vec3 p = corner * size; lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
        shape_.min = lo; shape_.max = hi; shape_.distance = skin->distance; const geo::CrystalSkin* k = skin.get(); shape_.look = [k](Vec3 p, Vec3) { geo::SurfaceLook l{}; l.roughness = k->code(p, k->at(p).ridge); return l; };
        skin->mesh = geo::build_polygons(shape_, size * (draft > 0.5F ? 0.045F : film ? 0.012F : 0.019F), 4U); return std::shared_ptr<const geo::CrystalSkin>(std::move(skin));
    };

    // One stone, or a handful spilled on the table: no two of a size, a turn or a tone
    geo::specimen_detail::Random r{seed * 1664525U + 9U}; const int n = static_cast<int>(count); std::vector<std::array<float, 3>> taken;
    for (int i = 0; i < n; ++i) {
        const float w = n == 1 ? 1.0F : r.range(0.72F, 1.12F); d.seed = seed + static_cast<std::uint32_t>(i) * 31U;
        geo::GemCut c = geo::make_gem_cut(*shape, d); const auto skin = !broken && !guest.here() ? std::shared_ptr<const geo::CrystalSkin>{} : work.empty() ? broken_skin(c.form, geo::GemWorkpiece{c.form}, d.seed, w) : broken_skin(as_found, bench, seed, w); if (!work.empty()) { c.form = bench.form(); c.dome = bench.dome(); } geo::CrystalForm form = c.form; std::vector<float> frost; if (bench.faceted()) for (const auto& f : form) { const float um = bench.scratch(f.n); frost.push_back(um < 0.0F ? 0.0F : 1.0F - geo::GemWorkpiece::polish_of(um)); } for (auto& f : form) f.d *= w; if (guest.here()) { if (opal) for (auto& f : form) f.d += 0.03F; guest.bound(form); }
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
        auto& k = geo::add_crystal(*made, std::move(form), {x, 0, z}, f, w, w * (c.dome.x > 0.0F ? c.dome.y : 0.8F), 0U, n == 1 ? 1.0F : r.range(0.85F, 1.18F)); k.dome = c.dome * w; k.dome_round = c.round; k.dome_taper = c.taper * (1.0F / w); k.frost = std::move(frost); k.skin = skin;
        k.id = geo::pcg_u32(seed * 7919U + static_cast<std::uint32_t>(i) * 104729U); const float lift = -k.lo.y; k.center.y += lift; k.lo.y += lift; k.hi.y += lift; // all stand on the same ground
    }
    std::shared_ptr<lapidary::GemOnBench> on_bench; if (n == 1 && !guest.here() && geo::make_gem_cut(*shape, d).dome.x <= 0.0F) { // what a game needs to know to go on working on it
        const float reach_ = std::max(1.0F, d.ratio > 0.0F ? d.ratio : shape->ratio); OpalHost in = lies; in.long_ = reach_; in.salt = seed * 977U + 5U;
        on_bench = std::make_shared<lapidary::GemOnBench>(lapidary::GemOnBench{bench, seam, in.hold == OpalHost::Hold::Skin ? std::function<float(Vec3)>{} : [in](Vec3 q) { return in.opal(q); }, opal && strength > 0.0F}); on_bench->index = g.ior; on_bench->uncut = as_found;
    }
    std::function<float(Vec3)> bark;
    if (rocky) { // crumbly rock round the back and sides, broken away in front
        geo::SpecimenMaterial h; h.name = "host rock"; h.kind = geo::OpticKind::Opaque; h.base = {rock.x, rock.y, rock.z}; h.base2 = {rock.x * 0.42F, rock.y * 0.33F, rock.z * 0.27F}; h.roughness = 0.92F; h.patch_freq = 5.0F; made->materials.push_back(h);
        const Vec3 mid = made->crystals.front().center; const float long_ = std::max(1.0F, d.ratio > 0.0F ? d.ratio : shape->ratio), shrink = 0.62F - 1.15F * cover; const std::uint32_t s = seed * 13U + 7U;
        const geo::CrystalForm cuts = bench.cuts(), worked = bench.form(); const Vec3 dome = bench.dome(), from = bench.origin(); const geo::CrystalForm whole = geo::make_gem_cut(*shape, d).form; // saw and wheels go through rock and opal alike
        lies.long_ = long_; lies.salt = seed * 977U + 5U; const bool filled = lies.hold != OpalHost::Hold::Skin, egg = lies.hold == OpalHost::Hold::Egg;
        // What no cut changes: skin and room for opal; without `hold` the thickness of the crust
        const auto still = [=](Vec3 q) -> StillRock::Two {
            if (filled) { float in = 1.0e9F; if (bark_wide > 0.0F) for (const auto& f : whole) in = std::min(in, f.d - geo::dot3(f.n, q));
                const float skin_ = std::max(0.034F + 0.045F * geo::fbm_3d(q * 2.3F, 3, s) + 0.020F * geo::fbm_3d(q * 7.0F, 3, s + 2U), bark_wide > 0.0F ? 0.022F : -1.0F); float room = lies.opal(q); if (bark_wide > 0.0F) room = std::min(room, in - bark_wide * (0.85F + 2.2F * geo::fbm_3d(q * 2.6F, 4, s + 9U))); return {skin_, room}; }
            const float l = std::max(geo::length3(q), 1.0e-4F), front = (0.18F * q.x + 0.42F * q.y + 0.89F * q.z) / l;
            const float gap = 0.45F * front + 1.15F * geo::fbm_3d(q * 1.6F, 4, s) + 0.55F * geo::fbm_3d(q * 5.5F, 3, s + 7U) + shrink - 0.22F, open = std::clamp(gap * 7.0F, 0.0F, 1.0F), lump = 0.5F + 1.2F * geo::fbm_3d(q * 2.3F, 3, s + 1U);
            return {std::lerp(0.045F + 0.08F * std::max(lump, 0.0F) + 0.035F * geo::fbm_3d(q * 7.0F, 3, s + 2U) + 0.026F * geo::fbm_3d(q * 19.0F, 3, s + 5U), -0.06F, open), 0.0F};
        };
        if (on_bench) on_bench->crust = [still](Vec3 q) { return still(q)[0]; };
        const std::shared_ptr<const StillRock> known = draft > 0.5F ? StillRock::of(stone_key, still, {1.3F * long_, 1.3F, 1.3F}, 0.022F) : nullptr;
        const auto stone_ = [=](Vec3 p, bool open_) {
            const Vec3 q = p - mid + from; float in = 1.0e9F; if (breaks) in = -1.4F * breaks->distance(q); else for (const auto& f : whole) in = std::min(in, f.d - geo::dot3(f.n, q));
            float off = -1.0e9F; for (const auto& f : cuts) off = std::max(off, geo::dot3(f.n, q) - f.d); if (guest.here()) off = std::max(off, guest.opened(q));
            if (dome.x > 0.0F) { const Vec3 t = q - from; for (const auto& f : worked) off = std::max(off, geo::dot3(f.n, t) - f.d); off = std::max(off, (geo::length3({t.x / dome.x, t.y / dome.y, t.z / dome.z}) - 1.0F) * std::min({dome.x, dome.y, dome.z})); }
            if (filled) { // rock outside and in; saw and wheels leave rock and opal flush
                if (known) { const auto k = (*known)(q); const float ball = egg ? 0.9F * (geo::length3({q.x / long_, q.y, q.z}) - 1.05F - 0.05F * geo::fbm_3d(q * 3.0F, 3, s + 8U)) : 1.0e9F, outer = std::min(0.7F * (-in - k[0]), ball); off -= 0.008F; return open_ && in <= 0.35F ? std::max({outer, off, k[1]}) : in > 0.35F && off < -0.35F ? -0.2F : open_ ? std::max({outer, off, k[1]}) : std::max(outer, off); }
                const float skin_ = std::max(0.034F + 0.045F * geo::fbm_3d(q * 2.3F, 3, s) + 0.020F * geo::fbm_3d(q * 7.0F, 3, s + 2U), bark_wide > 0.0F ? 0.022F : -1.0F), ball = egg ? 0.9F * (geo::length3({q.x / long_, q.y, q.z}) - 1.05F - 0.05F * geo::fbm_3d(q * 3.0F, 3, s + 8U)) : 1.0e9F, outer = std::min(0.7F * (-in - skin_), ball); off -= 0.008F;
                if (outer > 0.12F || off > 0.12F) return std::max(outer, off); if (in > 0.35F && off < -0.35F) return -0.2F; if (!open_) return std::max(outer, off); float room = lies.opal(q); if (bark_wide > 0.0F) room = std::min(room, in - bark_wide * (0.85F + 2.2F * geo::fbm_3d(q * 2.6F, 4, s + 9U))); return std::max({outer, off, room});
            }
            if (!cuts.empty() || guest.here()) off += 0.05F * std::clamp(in / 0.02F, 0.0F, 1.0F); // where the cut meets opal, the opal shows
            if (in > 0.30F) return std::max(-0.2F, off); if (in < -0.45F) return std::max(-0.5F * in, off);
            // A skin that follows the stone, thick in some places and gone in others, where the opal looks out
            const float thick = known ? (*known)(q)[0] : still(q)[0], own = 0.7F * (-in - thick); return std::max(own, off);
        };
        const auto body = [=](Vec3 p, bool open_) { const float own = stone_(p, open_); return guest.here() ? std::max(own, 0.7F * (guest.hollow(p - mid + from) + (filled ? 0.012F : 0.10F))) : own; };
        if (filled) bark = [body](Vec3 p) { return body(p, false); };
        geo::set_host(*made, [body](Vec3 p) { return body(p, true); }, mid - Vec3{1.5F * long_, 1.5F, 1.5F}, mid + Vec3{1.5F * long_, 1.5F, 1.5F}, draft > 0.5F ? 0.022F : film ? (filled ? 0.011F : 0.014F) : (filled ? 0.016F : 0.020F), 1U);
        made->host_paint = [s](Vec3 p) { const float grain = geo::fbm_3d(p * 27.0F, 2, s + 6U), rust = std::clamp(4.0F * (0.10F - std::abs(geo::fbm_3d(p * 1.9F, 4, s + 3U))), 0.0F, 1.0F), dirt = std::max(0.0F, geo::fbm_3d(p * 9.0F, 3, s + 4U) - 0.12F); return geo::HostPaint{1U, std::clamp(0.12F + 1.1F * grain + 0.55F * rust + 2.2F * dirt, 0.0F, 1.0F)}; }; // grains, dirt in the hollows and rusty veins
    }
    geo::apply_controls(*made, flaws); const float half = size * 0.5F / std::max(1.0F, geo::make_gem_cut(*shape, d).half_length); SpecimenCrust around;
    if (rocky && !crust.empty()) {
        auto of = std::make_shared<Rock>(); if (!of->grow(crust, stone, half, -1.0F, 1.0F, 0.0F, film, seed + 77U, error)) return false; if (!stone.empty()) { set_error(error, "the crust has no setting called '" + stone.begin()->first + "'"); return false; }
        around.rock = std::move(of); around.mid = made->crystals.front().center; { const auto& core = made->crystals.front(); const Vec3 a = core.hi - core.center, c = core.center - core.lo; around.half = Vec3{std::max(a.x, c.x), std::max(a.y, c.y), std::max(a.z, c.z)} + Vec3{0.17F, 0.17F, 0.17F}; } around.polish = seam.polish; around.skin = bark; around.texels = draft > 0.5F ? 512U : film ? 2048U : 1024U; around.near_only = draft > 0.5F;
        if (bark_wide > 0.0F) { around.tone = bark_tone; around.edge = bark_edge; around.bark = [whole = geo::make_gem_cut(*shape, d).form, mid = around.mid, from = bench.origin(), wide = bark_wide, s = seed * 13U + 7U](Vec3 p) { const Vec3 q = p - mid + from; float in = 1.0e9F; for (const auto& f : whole) in = std::min(in, f.d - geo::dot3(f.n, q)); return std::clamp(1.0F - 0.7F * in / std::max(0.01F, wide * (0.85F + 2.2F * geo::fbm_3d(q * 2.6F, 4, s + 9U))), 0.0F, 1.0F); }; }
        around.cut = [cuts = bench.cuts(), dome = bench.dome(), mid = around.mid, guest](Vec3 p) { if (dome.x > 0.0F) return true; if (guest.sawn() && guest.opened(p - mid) > -0.012F) return true; return std::any_of(cuts.begin(), cuts.end(), [&](const auto& f) { return geo::dot3(f.n, p - mid) > f.d - 0.012F; }); };
    }
    float unit_ = 0.0F; Float3 at_{};
    if (on_bench || guest.here()) { // the same steps as place_specimen()
        const auto [lo, hi] = geo::specimen_bounds(*made); const float unit = height > 0.0F ? height / (hi.y - lo.y) : size * 0.5F / std::max(1.0F, geo::make_gem_cut(*shape, d).half_length); const Vec3 at = (made->crystals.front().center - Vec3{0.5F * (lo.x + hi.x), lo.y + 0.002F * (hi.y - lo.y), 0.5F * (lo.z + hi.z)}) * unit;
        unit_ = unit; at_ = {at.x, at.y, at.z}; if (on_bench) { on_bench->unit = unit; on_bench->middle = {at.x, at.y, at.z}; }
    }
    if (!place_specimen(std::move(made), size * 0.5F * (n > 1 ? 1.0F : 1.0F / std::max(1.0F, geo::make_gem_cut(*shape, d).half_length)), height, false, out, error, around.rock ? &around : nullptr)) return false;
    guest.put_in(out, at_, unit_); out.gem = std::move(on_bench); return true;
}
} // namespace dve::vegetation
