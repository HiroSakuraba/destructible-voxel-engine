// What the leaves and needle shoots of a tree look like: shared by its growth, its pictures and its close-up
// leaves. Ported from foliage.js, pine.js, spruce.js, branchlet.js, designer.js and autumn.js.
#pragma once
#include <array>
#include <optional>
#include <string_view>

#include "maths.hpp"
#include "recipe.hpp"

namespace treegen {

// --- Conifers -----------------------------------------------------------------

// A shoot of a conifer fills one card. Lengths are metres.
struct Shoot {
  double length;  // of the stem
  double scale;   // the same as a share of the usual `leaf_size` of the species
  double aspect;  // half the width of a card for its length
};

struct SpruceShoot : Shoot {
  double min, max;  // length of the needles in millimetres
  double sweep;     // how far side shoots lift
  double depth;     // how needles spread around the axis
};

struct PineShoot : Shoot {
  double needle;
  double weep;  // how limp the needles hang
};

// All other conifers.
struct Branchlet : Shoot {
  std::string_view layout;  // awl, lance, ranks, whorl, spur, fir, larch, coastal, opposite, alternate, sequoia, fan...
  double size, width;       // length and half the width of a blade
  int forks;                // side shoots
};

// The length of one shoot in this tree.
inline double shootLength(double height, double leaf_size, const Shoot& kind) {
  return std::min(0.14 * height, leaf_size * kind.scale);
}

// --- Outline and veins --------------------------------------------------------

// The design of a leaf, with the names of the JavaScript version. What is missing there is missing here.
struct LeafProfile {
  using Number = std::optional<double>;
  std::string_view form, oak, palm, axillary;
  std::string_view blade;  // the species whose outline is drawn
  Number width, pairs, pinnae, curve, ribs, teeth, bend, slender, terminalWidth, rise, tuft, leafletWidth, fingers,
      fingerWidth, petiolule, tooth, rows, firstPair, lastPair, depth, lobes, bloom, stagger, petiole, split,
      acuminate, bracts, secondary, sweep, spread, terminalTeeth, lengthScale, joints, bloomScale;
  std::optional<bool> terminal;
  bool divided = false, bifoliate = false, arcuate = false, compound = false, serrated = false, scales = false,
       finePinnules = false, jointed = false, alternatePinnules = false, pointedHeart = false, basalRibs = false,
       threeLobed = false, circular = false, obovate = false, tipSpray = false, blunt = false, juvenile = false,
       pointed = false, lobed = false, deepSinus = false, equalPairs = false, lobedPinnae = false, rounded = false,
       largeUpperPair = false, waist = false, butterfly = false, wedge = false, gumBlade = false;
  std::optional<std::array<double, 3>> flush;  // the colour of young leaves
  Number adultLength;                          // of the leaves of a eucalypt, in metres
  Number gumJuvenile;                          // from 0 for grown to 1 for young leaves of one
  double gumWax = 0;
  Number youth;
  std::optional<SpruceShoot> spruce;
  std::optional<PineShoot> pine;
  std::optional<Branchlet> branchlet;

  // The kind of shoot of a conifer, or nothing.
  const Shoot* conifer() const {
    if (spruce) return &*spruce;
    if (pine) return &*pine;
    return branchlet ? &*branchlet : nullptr;
  }
};

LeafProfile leafProfile(const Recipe& recipe);  // `foliageProfile`
inline constexpr double spray_width = 0.42;
double gumSprayScale(const Recipe& recipe, const LeafProfile& profile);

// Flowers, fruit or cones that somebody chose instead of those of the species.
inline bool hasOwnOrgan(const Recipe& recipe) { return recipe.organ == "flower" || recipe.organ == "fruit" || recipe.organ == "cone"; }
// The shape that decides which flowers and fruit a tree bears: `organShape`.
std::string_view organShape(const Recipe& recipe);
// A eucalypt with flowers: `gumBlossom`.
bool isGumBlossom(const Recipe& recipe);

// --- Autumn -------------------------------------------------------------------

// How much of the green has moved from the picture into the colours of the corners, from 0 to 1. A green picture
// cannot be turned into amber by multiplying it.
double autumnMix(const Recipe& recipe);
inline constexpr std::array<double, 3> parchment{0.94, 0.88, 0.69};  // what is left in the picture
Colour atlasColour(const Colour& green, double mix);

}  // namespace treegen
