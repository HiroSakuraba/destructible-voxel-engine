// The leaves of ten common wildflowers. Ported from plants/wildflowers.js.
#include "plants/flower_parts.hpp"

namespace treegen {

using std::cos, std::floor, std::pow;

const WildHabit* wildHabit(std::string_view species) {
  static constexpr WildHabit habits[] = {
      {"Oxeye Daisy", 10, 0.81, "spoon", 0.021},          {"Common Poppy", 8, 0.78, "lobed", 0.016},
      {"Black-eyed Susan", 8, 0.8, "rough", 0.036},       {"Cornflower", 10, 0.79, "lance", 0.011},
      {"Large-leaved Lupine", 4, 0.57, "palmate", 0.015}, {"California Poppy", 9, 0.73, "divided", 0.006},
      {"Royal Bluebell", 6, 0.7, "rosette", 0.019},       {"Garden Cosmos", 7, 0.82, "thread", 0.0045},
      {"Purple Coneflower", 6, 0.82, "broad", 0.048},     {"Common Yarrow", 6, 0.75, "feather", 0.0039},
  };
  const auto found = std::ranges::find(habits, species, &WildHabit::species);
  return found == std::end(habits) ? nullptr : &*found;
}

namespace {

// A leaf, from where it leaves the stem. `t` says how far up that is.
struct Leaf {
  V3 joint, out;
  double angle, length, t;
  Colour colour;
};

// Fingers around the end of a stalk.
void drawPalmate(Flower& f, const Leaf& leaf) {
  Random& random = f.random;
  const V3 tip = leaf.joint + leaf.out * (leaf.length * 0.57) + up * (0.054 + 0.051 * random());
  f.draw.tube(leaf.joint, tip, 0.0026, 0.0017, leaf.colour, 4);
  const int fingers = 8 + int(floor(random() * 4));
  for (int j = 0; j < fingers; j++) {
    const double a = leaf.angle + j * 2 * PI / fingers;
    f.draw.blade(tip, up, ray(a), leaf.length * (0.43 + 0.15 * random()), f.wild->width * (1 - 0.47 * leaf.t),
                 0.023 + 0.024 * cos(a - leaf.angle), 0.012, leaf.colour,
                 {.shape = 0.62, .fold = 0.51, .flare = 0.4, .rows = 7, .cols = 4});
  }
}

// Narrow segments in pairs along a stalk, most of which fork again.
void drawDivided(Flower& f, const Leaf& leaf) {
  const std::string_view kind = f.wild->leaf;
  const bool is_feather = kind == "feather", is_lobed = kind == "lobed";
  const double width = f.wild->width;
  const V3 end = leaf.joint + leaf.out * leaf.length + up * (0.067 + 0.052 * f.random());
  f.draw.tube(leaf.joint, end, 0.0021, 0.001, leaf.colour, 3);
  const BladeStyle style{.teeth = is_lobed ? 4.0 : 0.0,
                         .shape = is_lobed ? 0.41 : 0.66,
                         .flare = 0.37,
                         .rows = is_lobed ? 6 : 3,
                         .cols = 2};
  const int pairs = is_feather ? 12 : is_lobed ? 5 : 6;
  for (int j = 1; j <= pairs; j++) {
    const double t = double(j) / (pairs + 1);
    const V3 point = leaf.joint.lerp(end, t);
    const double reach = leaf.length * (is_feather ? 0.27 : kind == "thread" ? 0.52 : 0.4) * (1 - 0.42 * t);
    for (const double sign : {-1.0, 1.0}) {
      const double a = leaf.angle + sign * (1.36 - 0.87 * t), rise = reach * (0.16 + 0.49 * f.random());
      const V3 out = ray(a);
      f.draw.blade(point, up, out, reach, width * (1 - 0.31 * t), rise, 0, leaf.colour, style);
      if (!is_lobed && (j % 2 == 0 || kind == "divided"))
        f.draw.blade(point + out * (reach / 3) + up * (rise / 3), up, ray(a + sign * 0.77), reach * 0.51, width * 0.71,
                     rise * 0.55, 0, leaf.colour, {.rows = 3, .cols = 2});
    }
  }
}

void drawWhole(Flower& f, const Leaf& leaf) {
  const std::string_view kind = f.wild->leaf;
  const bool is_basal = kind == "rosette", is_spoon = kind == "spoon" || is_basal;
  const bool is_broad = kind == "broad" || kind == "rough";
  const double reach = leaf.length * (is_basal ? 0.82 : is_broad ? 1.08 : 0.93);
  const double rise = (is_basal ? 0.12 : kind == "lance" ? 0.78 : 0.44) * reach + 0.036 * f.random();
  BladeStyle style;
  style.rows = is_spoon || is_broad ? 17 : 8;
  style.flare = is_spoon ? 1.12 : is_broad ? -0.19 : -0.41;
  style.fold = is_broad ? 0.28 : 0.19;
  style.shape = is_spoon ? 0.49 : 0.73;
  style.teeth = is_spoon ? 7 : is_broad ? 8 : 0;
  style.ripple = 0.12;
  style.phase = leaf.angle;
  style.torsion = 0.61 * (f.random() - 0.5);
  f.draw.blade(leaf.joint, up, leaf.out, reach, f.wild->width * (1 - 0.63 * leaf.t), rise, reach * 0.18, leaf.colour,
               style);
}

}  // namespace

void drawWildLeaves(Flower& f, const Stem& stem, int index) {
  const std::string_view kind = f.wild->leaf;
  const bool is_basal = kind == "rosette", is_palmate = kind == "palmate";
  const bool is_divided = kind == "thread" || kind == "divided" || kind == "feather" || kind == "lobed";
  const int count = is_basal ? 10 : is_palmate ? 6 : kind == "broad" ? 9 : kind == "lance" ? 12 : 8;
  for (int k = 0; k < count; k++) {
    const double t = double(k) / count, a = (index + k) * turn + 0.21 * f.random();
    const V3 joint = stem(0.029 + (is_basal ? 0.39 : is_palmate ? 0.54 : 0.78) * pow(t, 1.5));
    const double length = (0.126 + 0.121 * f.random()) * (1 - 0.6 * t);
    const Leaf leaf{joint, ray(a), a, length, t, f.leaf * (0.71 + 0.46 * f.random() + 0.19 * t)};
    if (is_palmate) drawPalmate(f, leaf);
    else if (is_divided) drawDivided(f, leaf);
    else drawWhole(f, leaf);
  }
}

}  // namespace treegen
