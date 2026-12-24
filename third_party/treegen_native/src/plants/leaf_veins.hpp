// The leaves of two herbs whose veins are drawn one by one. Ported from plants/native-leaves.js, which does the same
// for the leaves of some trees.
#pragma once
#include "mesh.hpp"
#include "pictures.hpp"
#include "recipe.hpp"

namespace treegen {

struct LeafVeins {
  bool is_palmate;  // veins and lobes spread from one point, instead of leaving a midrib in pairs
  double roughness;
};
// Null for all species but the two, and for those when they are seen from afar.
const LeafVeins* leafVeins(const Recipe& recipe);

// Draws the leaf into the panel of the picture that is kept for leaves. The strip below it stays as it is, for stalks.
void paintLeafVeins(Canvas& canvas, const LeafVeins& veins);

// A folded leaf that shows all of that panel. `axis` runs along it and `side` across.
void foldedLeaf(Sink& sink, const V3& base, const V3& axis, const V3& side, double length, double width, Colour colour,
                double scale, bool is_picture);

}  // namespace treegen
