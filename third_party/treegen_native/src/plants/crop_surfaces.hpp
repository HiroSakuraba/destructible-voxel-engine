// Fruit and leaves of crops, and the skins that they are covered with. Ported from plants/crop-surfaces.js.
#pragma once
#include "pictures.hpp"
#include "plants/surfaces.hpp"

namespace treegen {

// The model and its picture are made by the same calls. Kinds of fruit and leaves go by words such as "berry".
class CropSurfaces : public Surfaces {
 public:
  using Surfaces::Surfaces;

  // Grows along `axis` to both sides of its centre. A "root" or "onion" starts at the ground.
  void fruit(const V3& centre, const V3& axis, double radius, double height, const Colour& colour,
             std::string_view kind);
  // A leaf with a midrib, side veins and a rim that may be toothed or crinkled.
  void lamina(const V3& base, const V3& direction, double length, double width, double rise, double arch,
              const Colour& colour, std::string_view kind, double phase);
  // A cupped leaf that lies close to the head of a cabbage. Its veins meet at the top.
  void wrap(double phase, double radius, double reach, const Colour& colour);

 private:
  struct Cucurbit;
  void palmate(const V3& base, const V3& direction, double length, double width, double rise, double arch,
               const Colour& colour, const Cucurbit& kind, double phase);
  // One corner of a grid, joined with those before it and below.
  void corner(const V3& position, const Colour& colour, int panel, double u, double v, int column, int row,
              int columns);
};

// Puts the veins and the skin of a crop in place of the usual leaf and pollen: `cropFinish`.
void paintCropSkins(Canvas& canvas, const Recipe& recipe, std::string_view form);

}  // namespace treegen
