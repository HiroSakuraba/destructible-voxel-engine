// Crops: cereals, pulses, vines, cabbages and roots. Lengths are shares of the height of the plant. Ported from
// plants/crop-geometry.js.
#include "plants/atlas.hpp"
#include "plants/crop_surfaces.hpp"
#include "plants/kinds.hpp"
#include "plants/paint.hpp"
#include "table.hpp"

namespace treegen {

using std::cos, std::max, std::min, std::pow, std::sin, std::sqrt;

namespace {

constexpr double turn = 2.39996323;  // from one leaf to the next
const V3 origin;
const Frame radial(up);

V3 at(const V3& point, const V3& direction, double distance, double rise = 0) {
  return point + direction * distance + up * rise;
}

// The grains of an open head hang on branches of their own.
struct Panicle {
  double spread = 0, rise = 0, slope = 0, bow = 0;  // of each branch. `slope` is its rise per spread
  int grains = 0;
  double tilt = 0, grain_width = 0, grain_length = 0;
  bool is_hanging = false;
};

struct Cereal {
  std::string_view form;
  bool is_nodding = false;  // the head hangs over
  double length = 0.126;    // of the head
  double rise = 0.94;       // of its tip, as a share of the length
  double bow = 0.003;
  int nodes = 21;
  double awn = 0;  // the hairs of a spike
  Panicle panicle{};
  double stalk = 0.0033;
  bool ripens = true;  // the stalks turn yellow
  int leaves = 6;
  bool is_broad = false;
  double leaf_length = 0.576, leaf_width = 0.009;
};
constexpr Cereal cereals[] = {
    {.form = "wheat", .awn = 0.016},
    {.form = "barley", .is_nodding = true, .length = 0.139, .rise = -0.42, .bow = 0.062, .awn = 0.106},
    {.form = "rye", .is_nodding = true, .length = 0.139, .rise = 0.42, .bow = 0.028, .awn = 0.051},
    {.form = "oats",
     .length = 0.158,
     .nodes = 9,
     .panicle = {0.133, 0.019, 0, 0.032, 3, 0.37, 0.0057, 0.016, true}},
    {.form = "rice",
     .is_nodding = true,
     .length = 0.196,
     .rise = -0.27,
     .bow = 0.093,
     .nodes = 11,
     .panicle = {0.072, -0.069, 0, 0.021, 8, 0.68, 0.0039, 0.009, true},
     .ripens = false,
     .leaves = 9,
     .leaf_length = 0.422,
     .leaf_width = 0.011},
    {.form = "sorghum",
     .length = 0.161,
     .nodes = 16,
     .panicle = {0.034, 0, 1.21, 0.002, 10, 0.5, 0.008, 0.008},
     .stalk = 0.007,
     .ripens = false,
     .leaves = 8,
     .is_broad = true,
     .leaf_length = 0.937,
     .leaf_width = 0.026},
    {.form = "maize",
     .length = 0.123,
     .nodes = 12,
     .panicle = {0.097, 0, 1.21, 0.002, 7, 0.5, 0.0039, 0.008},
     .stalk = 0.011,
     .ripens = false,
     .leaves = 14,
     .is_broad = true,
     .leaf_length = 0.937,
     .leaf_width = 0.032},
    {.form = "millet",
     .length = 0.193,
     .nodes = 96,
     .ripens = false,
     .leaves = 8,
     .is_broad = true,
     .leaf_length = 0.937,
     .leaf_width = 0.026},
};

struct Pulse {
  std::string_view form;
  int pairs;         // of leaflets
  double leaf_size;  // as a share of the spread
  bool has_terminal_leaf;
  int pods = 0;  // at each node
  double pod_length = 0, pod_radius = 0;
  bool is_hanging = false;
};
constexpr Pulse pulses[] = {
    {"peanut", 2, 0.071, false},
    {"bean", 1, 0.123, true, 3, 0.277, 0.012, true},
    {"soy", 1, 0.141, true, 3, 0.103, 0.014, true},
    {"pea", 2, 0.084, false, 2, 0.116, 0.014, true},
    {"lentil", 6, 0.035, false, 1, 0.052, 0.014},
    {"chickpea", 5, 0.046, true, 1, 0.082, 0.023},
};

template <typename Kind, size_t count>
const Kind* findForm(const Kind (&kinds)[count], std::string_view form) {
  const auto found = std::ranges::find(kinds, form, &Kind::form);
  return found == std::end(kinds) ? nullptr : found;
}

// A stalk that bows to one side between its ends.
struct Arc {
  V3 from, to, side;
  double bow;
  V3 operator()(double t) const { return from.lerp(to, t) + side * (4 * bow * t * (1 - t)); }
};

class Crop {
 public:
  Crop(CropSurfaces brush, const Recipe& recipe);
  void draw();

 private:
  // A factor around one. Draws a random number.
  double vary(double range = 0.24) { return 1 + (rng_() - 0.5) * p_.variation * range * 2; }

  Arc stem(const V3& from, const V3& to, double radius, double tip, const Colour& colour, double bow = 0.03,
           const V3& side = up, int pieces = 5);
  void leaf(const V3& base, const V3& direction, double length, double width, double rise, double arch,
            const Colour& colour, const BladeStyle& style);
  void broad(const V3& base, const V3& direction, double length, double width, double rise, double arch,
             std::string_view kind, const Colour& colour);
  void broad(const V3& base, const V3& direction, double length, double width, double rise, double arch,
             std::string_view kind) {
    broad(base, direction, length, width, rise, arch, kind, green_);
  }
  void bud(const V3& base, const V3& axis, double size, const Colour& colour, int petals = 5);
  V3 pinnate(const V3& base, double angle, double length, int pairs, double size, bool has_terminal_leaf = true);

  void grain(const Cereal& cereal, int i);
  void cob(const V3& node);
  void grainHead(const Cereal& cereal, const V3& base, const V3& direction);
  void sunflower(int i);
  void strawberry(int i);
  void vine(int i);
  void branch(int i);
  void rapeFlowers(const V3& node, const V3& direction, double height);
  void truss(const V3& node, double angle, int i);
  void pods(const Pulse& pulse, const V3& node, double angle);
  void cabbage(int i);
  void lettuce(int i);
  void onion(int i);
  void carrot(int i);
  void rootLeaf(int i);

  CropSurfaces brush_;
  const Recipe& p_;
  Random rng_;
  std::string_view form_;
  double spread_, phase_;
  int count_ = 0;
  bool is_young_, is_ripe_;
  Colour green_, produce_;
};

Crop::Crop(CropSurfaces brush, const Recipe& recipe) : brush_(brush), p_(recipe), rng_(recipe.seed) {
  const Row& cover = tables::cover(recipe.species);
  const bool is_dry = recipe.variant == "dry";
  is_young_ = recipe.variant == "young";
  is_ripe_ = recipe.variant == "ripe";
  form_ = cover.text("form");
  spread_ = cover.number("spread");
  if (recipe.density != 0)
    count_ = int(max(1.0, rounded(cover.number("count") * recipe.density * (recipe.variant == "sparse" ? 0.53 : 1))));
  phase_ = rng_() * PI * 2;
  green_ = Colour(recipe.leaf).lerp(Colour("#cba052"), is_dry ? 0.83 : is_young_ ? 0.13 : is_ripe_ ? 0.26 : 0);
  produce_ = Colour(recipe.tips).lerp(green_, is_young_ ? 0.82 : 0).lerp(Colour("#d5af77"), is_dry ? 0.72 : 0);
}

void Crop::draw() {
  using Draw = void (Crop::*)(int);
  constexpr std::pair<std::string_view, Draw> forms[] = {
      {"sunflower", &Crop::sunflower}, {"strawberry", &Crop::strawberry}, {"pumpkin", &Crop::vine},
      {"watermelon", &Crop::vine},     {"cucumber", &Crop::vine},         {"courgette", &Crop::vine},
      {"cabbage", &Crop::cabbage},     {"lettuce", &Crop::lettuce},       {"onion", &Crop::onion},
      {"leek", &Crop::onion},          {"carrot", &Crop::carrot},         {"beet", &Crop::rootLeaf},
      {"radish", &Crop::rootLeaf},
  };
  Draw draw = &Crop::branch;
  for (const auto& [form, own] : forms)
    if (form == form_) draw = own;
  const Cereal* cereal = findForm(cereals, form_);
  for (int i = 0; i < count_; i++) cereal ? grain(*cereal, i) : (this->*draw)(i);
}

// --- Pieces -----------------------------------------------------------------

// Made of short straight pieces, so that branches can sit at its real nodes.
Arc Crop::stem(const V3& from, const V3& to, double radius, double tip, const Colour& colour, double bow,
               const V3& side, int pieces) {
  const Arc arc{from, to, side, bow};
  V3 last = from;
  for (int i = 1; i <= pieces; i++) {
    const V3 next = arc(double(i) / pieces);
    brush_.tube(last, next, radius + (tip - radius) * (i - 1) / pieces, radius + (tip - radius) * i / pieces, colour);
    last = next;
  }
  return arc;
}

void Crop::leaf(const V3& base, const V3& direction, double length, double width, double rise, double arch,
                const Colour& colour, const BladeStyle& style) {
  brush_.blade(base, up, direction, length, width, rise, arch, colour * vary(0.36), style);
}

void Crop::broad(const V3& base, const V3& direction, double length, double width, double rise, double arch,
                 std::string_view kind, const Colour& colour) {
  const Colour shade = colour * vary(0.32);
  brush_.lamina(base, direction, length, width, rise, arch, shade, kind, rng_() * 2 * PI);
}

void Crop::bud(const V3& base, const V3& axis, double size, const Colour& colour, int petals) {
  const Frame around(axis);
  for (int i = 0; i < petals; i++)
    brush_.blade(base, axis, around(i * 2 * PI / petals), size, size * 0.36, size * 0.16, size * 0.09, colour,
                 {.panel = 1, .shape = 0.49, .rows = 4, .cols = 2});
  brush_.bead(base, axis, size * 0.26, size * 0.22, Colour("#efb537"));
}

// Pairs of leaflets along a stalk. Returns the end of it.
V3 Crop::pinnate(const V3& base, double angle, double length, int pairs, double size, bool has_terminal_leaf) {
  const V3 direction = radial(angle), end = at(base, direction, length, 0.029 * vary());
  const Arc arc = stem(base, end, 0.004, 0.0018, green_, 0.038);
  for (int j = 0; j < pairs; j++) {
    const V3 node = arc(0.29 + 0.62 * j / pairs);
    for (const int sign : {-1, 1}) {
      const double reach = size * 2.15 * vary(), rise = 0.028 - 0.059 * rng_();
      broad(node, radial(angle + sign * (1.46 - 0.41 * j / pairs)), reach, size, rise, size * 0.56, form_);
    }
  }
  if (has_terminal_leaf) broad(end, direction, size * 2.59, size * 1.26, -size * 0.54, size * 0.67, form_);
  return end;
}

// --- Cereals ----------------------------------------------------------------

void Crop::grain(const Cereal& cereal, int i) {
  const bool is_maize = cereal.form == "maize", is_nodding = cereal.is_nodding, is_broad = cereal.is_broad;
  const double a = phase_ + i * turn, radius = spread_ * sqrt(double(i) / count_);
  const V3 out = radial(a), foot = at(origin, out, radius * 0.33), axis = radial(a + 0.48 * sin(i));
  const double height = i ? 0.72 * vary(0.14) : 0.788;
  const V3 head = at(foot, out, radius * (is_nodding ? 0.27 : 0.19), height + (is_nodding ? 0.076 : 0));
  const Colour stalk = green_.lerp(produce_, is_young_ || !cereal.ripens ? 0 : 0.42);
  const Arc arc = stem(foot, head, cereal.stalk, cereal.stalk * 0.63, stalk, -spread_ * 0.052, out, 12);
  const int n = cereal.leaves;
  for (int j = 0; j < n; j++) {
    const double t = (j + 0.48 + (rng_() - 0.5) * 0.56) / n;
    const V3 node = arc(0.042 + 0.84 * t);
    // Those of maize stand in two rows.
    const double around = (is_maize ? phase_ + 1.21 : a) + PI * j + 0.48 * sin(i * 3 + j * 1.45) + rng_() * 0.79;
    const double length = spread_ * cereal.leaf_length * vary(0.49) * (1 - 0.41 * t * t);
    const double width = cereal.leaf_width * (1 - 0.39 * t) * vary(0.27);
    // Drooping tips come to rest just above the soil.
    const double rise = max(0.006 - node.y, (is_broad ? 0.238 : 0.27) * t - 0.088 + (rng_() - 0.5) * 0.169);
    const double arch = 0.127 * vary(0.39), torsion = (rng_() - 0.5) * 3.6;
    leaf(node, radial(around), length, width, rise, arch, green_.lerp(stalk, 1 - t),
         {.shape = 0.57,
          .fold = 0.53,
          .flare = -0.56,
          .ripple = 0.21,
          .rows = 12,
          .cols = is_broad ? 4 : 2,
          .torsion = torsion});
  }
  if (is_young_) return;
  if (is_maize) cob(arc(0.475));
  grainHead(cereal, head, axis);
}

// An ear of maize in its husk, with silk at the tip.
void Crop::cob(const V3& node) {
  const V3 axis = at(up, radial(phase_ + 1.56), 0.65).normalized(), centre = at(node, axis, 0.064);
  brush_.fruit(centre, axis, 0.026, 0.073, green_ * 1.9, "cucumber");
  const Frame around(axis);
  for (int j = 0; j < 6; j++)
    brush_.blade(node, axis, around(j * turn), 0.034, 0.02, 0.14, 0.019, green_ * 1.72, {.fold = 0.62});
  const V3 silk = at(centre, axis, 0.076);
  for (int j = 0; j < 23; j++) {
    const double reach = 0.022 * vary(), rise = -0.028 * vary();
    stem(silk, at(silk, radial(j * turn), reach, rise), 0.001, 0.00035, Colour("#ecd285"), 0.018, up, 4);
  }
}

void Crop::grainHead(const Cereal& cereal, const V3& base, const V3& direction) {
  const Panicle& panicle = cereal.panicle;
  const bool is_dense = !panicle.grains && cereal.awn == 0;  // as that of millet
  const double length = cereal.length * vary(0.154);
  const V3 tip = at(base, direction, length * (cereal.is_nodding ? 0.87 : 0.16), length * cereal.rise);
  const Arc arc = stem(base, tip, is_dense ? 0.009 : 0.003, 0.001, produce_, cereal.bow, up, 9);
  for (int j = 0; j < cereal.nodes; j++) {
    const double t = double(j) / cereal.nodes;
    const V3 node = arc(t), axis = (arc(t + 0.015) - node).normalized();
    const Frame around(axis);
    const Colour colour = produce_ * vary(0.38);
    if (panicle.grains) {
      const double spread = panicle.spread * (1 - 0.78 * t) * vary();
      const double rise = (panicle.rise + panicle.slope * spread) * vary();
      const Arc fork = stem(node, at(node, around(j * turn), spread, rise), 0.0017, 0.0007, colour, panicle.bow, up, 3);
      const double size = panicle.grain_length;
      for (int k = 0; k < panicle.grains; k++) {
        const V3 pole = at(up, around(k * turn), panicle.tilt).normalized();
        const V3 centre = at(fork(0.43 + 0.56 * k / panicle.grains), pole, (panicle.is_hanging ? -1 : 1) * size * 0.88);
        brush_.bead(centre, pole, panicle.grain_width, size, colour * vary(0.21), 5, 3);
      }
      continue;
    }
    const V3 side = around(is_dense ? j * turn : j * PI + j * 0.134);
    const V3 centre = at(node, side, (is_dense ? 0.009 : 0.0047) * (0.61 + 0.39 * sin(t * PI)));
    const V3 pole = at(axis, side, 0.28).normalized();
    brush_.bead(centre, pole, is_dense ? 0.006 : 0.0057, is_dense ? 0.008 : 0.012, colour, 6, 4);
    if (is_dense) continue;
    const double awn = cereal.awn * vary();
    for (const int sign : {-1, 1}) {
      V3 end = at(at(centre, axis, awn), side, awn * 0.18);
      end.x += awn * 0.087 * sign;
      brush_.tube(centre, end, 0.00084, 0.00012, colour, 3);
    }
  }
}

// --- Flowers and berries ----------------------------------------------------

void Crop::sunflower(int i) {
  const V3 top = at(origin, radial(i * turn), i * 0.16, 0.85 * vary(0.04));
  brush_.tube(origin, top, 0.014, 0.008, green_, 9);
  for (int j = 0; j < 14; j++) {
    const V3 node = top * (0.12 + 0.059 * j), direction = radial(phase_ + j * turn);
    const V3 base = at(node, direction, 0.067, 0.05);
    brush_.tube(node, base, 0.005, 0.003, green_);
    broad(base, direction, (0.21 - 0.007 * j) * vary(), 0.098 - 0.003 * j, -0.077 + 0.007 * j, 0.058, "cucumber");
  }
  if (is_young_) return;
  const V3 axis = V3{0.65 * sin(phase_), is_ripe_ ? -0.62 : 0.31, 1}.normalized();
  const Frame around(axis);
  brush_.bead(top, axis, 0.093, 0.024, green_, 18, 6);
  const V3 face = at(top, axis, 0.018);
  for (int j = 0; j < 37; j++) {
    const V3 direction = around(j * turn);
    const double length = 0.082 * vary(), rise = vary() * 0.009;
    brush_.blade(at(face, direction, 0.069), axis, direction, length, 0.015, rise, 0.017, produce_ * vary(),
                 {.panel = 1, .fold = 0.45});
  }
  brush_.bead(face, axis, 0.081, 0.019, Colour("#532908"), 22, 8);
  const Colour outer("#ab590b"), inner("#62370f");
  for (int j = 0; j < 160; j++) {
    const double t = sqrt(j / 160.0);
    const V3 seed = at(at(face, around(j * turn), 0.077 * t), axis, 0.019 * sqrt(1 - t * t));
    brush_.bead(seed, axis, 0.005, 0.005, t > 0.81 ? outer : inner, 4, 3);
  }
}

void Crop::strawberry(int i) {
  const double a = phase_ + i * turn, t = (i + 0.4) / count_;
  const V3 out = radial(a), root = at(origin, out, 0.068, 0.012);
  if (!i) brush_.tube(origin, at(origin, up, 0.052), 0.078, 0.047, green_ * 0.73, 10);
  const double reach = (0.11 + 0.476 * t) * vary(), rise = (0.652 - 0.453 * t) * vary(0.16);
  const V3 petiole = at(root, out, reach, rise);
  stem(root, petiole, 0.012, 0.006, green_, 0.07);
  for (int k = -1; k <= 1; k++) {
    const V3 side = radial(a + 1.26 * k), base = at(petiole, side, 0.035, 0.018);
    brush_.tube(petiole, base, 0.006, 0.004, green_);
    broad(base, side, (k ? 0.304 : 0.365) * vary(), 0.16, 0.122 - 0.211 * t, 0.08, "berry");
  }
  if (is_young_ || i % 3) return;
  const V3 stalk = at(root, out, 0.35, 0.28 * vary());
  stem(root, stalk, 0.01, 0.006, green_ * 1.22, 0.11);
  for (int k = 0; k < 3; k++) {
    const V3 side = radial(a + 0.54 * (k - 1));
    const bool is_blossom = k == 2 && i % 2 == 0;
    const double r = (k == 0 ? 0.081 : k == 1 ? 0.064 : 0.046) * vary(0.18);
    V3 tip = at(stalk, side, 0.483 - 0.094 * k, is_blossom ? 0.156 : 0.01 - 0.065 * k);
    if (is_blossom) {
      stem(stalk, tip, 0.006, 0.003, green_, 0.046);
      bud(tip, at(up, out, 0.91).normalized(), 0.098, Colour("#fffefa"));
      continue;
    }
    tip.y = 2.28 * r + 0.025 + 0.048 * rng_();
    stem(stalk, tip, 0.006, 0.004, green_, 0.066);
    const V3 axis = at(up, side, -0.3).normalized();
    const Colour colour = produce_.lerp(Colour("#f0dc88"), is_ripe_ ? 0 : k == 2 ? 0.83 : k == 1 ? 0.084 : 0);
    brush_.fruit(at(tip, axis, -r * 1.056), axis, r, 1.21 * r, colour, "berry");
    const Frame around(axis);
    for (int j = 0; j < 8; j++)
      brush_.blade(tip, axis, around(j * turn), r * 0.85, 0.019, 0.008, 0.015, green_, {.rows = 4, .cols = 2});
  }
}

// --- Pumpkins and their kin -------------------------------------------------

void Crop::vine(int i) {
  const bool is_bush = form_ == "courgette", is_melon = form_ == "watermelon", is_pumpkin = form_ == "pumpkin";
  const bool is_cucumber = form_ == "cucumber";
  const std::string_view kind = is_melon ? "melon" : is_cucumber ? "cucumber" : "squash";
  const double a = phase_ + turn * i;
  const V3 out = radial(a), side = radial(a + PI / 2);
  const V3 end = at(origin, out, is_bush ? 0.087 : spread_ * 0.74 * vary(0.18), 0.028);
  const Arc runner = stem(origin, end, 0.022, 0.012, green_, is_bush ? 0.018 : 0.17, side, 10);
  const int nodes = is_bush ? 1 : is_melon ? 7 : 5;
  for (int j = 0; j < nodes; j++) {
    const V3 root = runner(double(j + 1) / nodes);
    const double angle = is_bush ? a + (rng_() - 0.5) * 0.39 : a + (j % 2 ? -1 : 1) * 1.46 + (rng_() - 0.5) * 0.68;
    const V3 direction = radial(angle);
    const double t = is_bush ? (i + 0.45) / count_ : 0.18 + 0.66 * (j + 1) / nodes;
    const double length = is_bush ? 0.442 : is_melon ? 0.269 : is_pumpkin ? 0.445 : 0.383;
    const double reach = (is_bush ? 0.57 * sqrt(t) : length * 0.73) * vary(), rise = (0.68 - 0.33 * t) * vary(0.42);
    V3 petiole = at(root, direction, reach, rise);
    if (is_bush) petiole.y += 0.11 * sin(i * 1.87);
    stem(root, petiole, is_bush ? 0.026 : 0.014, 0.008, green_, 0.057);
    broad(petiole, direction, length * vary(), length * 0.781, 0.08 - 0.213 * t, 0.125, kind);
    if (is_bush || j % 2 != 1) continue;
    V3 last = root;  // a tendril
    for (int m = 1; m <= 18; m++) {
      const V3 next = at(at(root, direction, 0.011 * m), out, 0.038 * sin(m * 0.74), 0.045 * (1 - cos(m * 0.74)));
      brush_.tube(last, next, 0.003, 0.0023, green_, 4);
      last = next;
    }
    if (j == 3) bud(last, at(up, out, 0.35).normalized(), is_melon ? 0.038 : 0.072, Colour("#ffbf0b"));
  }
  if (is_young_ || i % (is_bush ? 3 : 2)) return;
  if (is_bush || is_cucumber) {
    const V3 root = is_bush ? end : runner(0.825);
    const V3 axis = at(radial(a + (is_bush ? 0.89 : 0.37)), up, is_bush ? 0.25 : 0.04).normalized();
    const double half = (is_bush ? 0.386 : 0.227) * vary(0.18);
    const V3 centre = at(root, axis, half + 0.057, is_bush ? 0.042 : 0.059);
    stem(root, at(centre, axis, -half * 0.88), 0.022, 0.016, green_, 0.02);
    brush_.fruit(centre, axis, is_bush ? 0.092 : 0.081, half, produce_ * 1.56, is_bush ? "squash" : "cucumber");
    if (is_bush) bud(at(centre, axis, half), axis, 0.103, Colour("#ffae21"));
    return;
  }
  const V3 root = runner(0.79);
  const double r = (is_pumpkin ? 0.312 : 0.315) * vary(0.26);
  V3 centre = at(root, side, 0.314);
  centre.y = r * (is_pumpkin ? 0.869 : 0.99);
  if (is_pumpkin) {
    brush_.fruit(centre, up, r, r * 0.93, produce_, "pumpkin");
    const V3 neck = at(centre, out, 0.057, r * 1.19);
    stem(at(centre, up, r * 0.7), neck, 0.048, 0.019, Colour("#6e7836"), 0.032, out);
    stem(root, neck, 0.014, 0.011, green_, 0.04, side);
  } else {
    brush_.fruit(centre, out, r, r * 1.32, produce_, "melon");
    stem(root, at(centre, out, -r * 1.25), 0.015, 0.009, green_, 0.041);
  }
}

// --- Plants with branches ---------------------------------------------------

void Crop::branch(int i) {
  const bool is_tomato = form_ == "tomato", is_potato = form_ == "potato", is_peanut = form_ == "peanut";
  const bool is_pea = form_ == "pea", is_rape = form_ == "canola", is_aubergine = form_ == "eggplant";
  const bool is_fruiting = is_tomato || is_aubergine || form_ == "pepper";
  const bool is_bush = is_potato || is_peanut || form_ == "soy" || form_ == "bean";
  const bool has_trunk = is_fruiting || is_rape;  // which all branches share
  const Pulse* pulse = findForm(pulses, form_);
  const double a = i * turn + phase_, t = (i + 0.41) / count_, w = spread_;
  const V3 out = radial(a), root = at(origin, out, has_trunk ? 0 : 0.014);
  const V3 fork = at(root, out, has_trunk ? 0 : w * 0.079 * t, is_fruiting ? 0.114 : is_rape ? 0.21 : 0.038);
  const V3 end = at(fork, out, w * (is_bush ? 0.524 : 0.451) * sqrt(t),
                    (0.87 - fork.y - (is_bush ? 0.315 : 0.226) * t) * vary(0.136));
  if (!i || !has_trunk) stem(root, fork, 0.014, 0.011, green_, 0, out);
  const Arc arc = stem(fork, end, is_fruiting ? 0.012 : 0.007, 0.0036, green_, w * (is_bush ? 0.104 : 0.054), out, 11);
  const int n = is_rape ? 11 : is_fruiting || is_pea ? 7 : 6;
  for (int j = 0; j < n; j++) {
    const double height = double(j + 1) / n, angle = a + j * turn + rng_() * 0.97;
    const V3 direction = radial(angle), node = arc(height);
    if (is_rape) {
      rapeFlowers(node, direction, height);
      continue;
    }
    if (is_tomato || is_potato) {
      pinnate(node, angle, w * 0.374, 3, w * 0.094);
    } else if (is_fruiting) {
      const V3 tip = at(node, direction, w * 0.136, 0.045);
      brush_.tube(node, tip, 0.006, 0.003, green_);
      const double length = w * 0.431 * vary(), rise = 0.069 - 0.128 * rng_();
      broad(tip, direction, length, w * (is_aubergine ? 0.186 : 0.114), rise, 0.075, form_);
    } else {
      const V3 tip = pinnate(node, angle, w * 0.279, pulse->pairs, w * pulse->leaf_size, pulse->has_terminal_leaf);
      if (is_pea) {
        broad(node, radial(angle - 0.75), 0.081, 0.048, 0.054, 0.023, "pea");
        V3 last = tip;  // a tendril
        for (int m = 1; m <= 19; m++) {
          const V3 next = at(at(tip, direction, 0.004 * m), out, 0.023 * sin(0.66 * m),
                             m * 0.004 + 0.022 * (1 - cos(m * 0.66)));
          brush_.tube(last, next, 0.0018, 0.0013, green_, 4);
          last = next;
        }
      }
    }
    if (is_young_) continue;
    if (is_fruiting) {
      if (j == 2 || (j == 4 && i % 2 == 0)) truss(node, angle + 1.24, i + j);
      if (j == n - 1 && i % 2 == 0) bud(end, direction, 0.017, Colour(is_tomato ? "#ffcd21" : "#fff6ef"));
    } else if (is_peanut || is_potato) {
      if (j != n - 1 && j != 2) continue;
      const V3 tip = at(node, direction, 0.07, 0.055);
      brush_.tube(node, tip, 0.004, 0.002, green_);
      for (int k = 0; k < (is_peanut ? 1 : 4); k++) {
        const V3 side = radial(k * turn), point = at(tip, side, 0.04, 0.018 * k);
        brush_.tube(tip, point, 0.002, 0.001, green_);
        bud(point, at(up, side, 0.93).normalized(), 0.035, produce_);
      }
    } else if (j % 2 == 1 || (is_pea && j == 4)) {
      pods(*pulse, node, a + j * 0.752);
    }
  }
}

// Leaves below, then pods, and flowers at the top.
void Crop::rapeFlowers(const V3& node, const V3& direction, double height) {
  if (height < 0.5) return broad(node, direction, 0.187, 0.046, 0.061, 0.032, "tomato");
  const V3 tip = at(node, direction, 0.091, 0.067);
  brush_.tube(node, tip, 0.0028, 0.0017, green_);
  if (height < 0.76) return brush_.tube(tip, at(tip, direction, 0.031, 0.067), 0.003, 0.0019, green_);
  if (is_young_) return;
  for (int k = 0; k < 7; k++) {
    const V3 point = at(tip, radial(k * turn), 0.026, 0.008 * k);
    brush_.tube(tip, point, 0.0017, 0.001, green_, 4);
    bud(point, at(up, direction, 0.42).normalized(), 0.022 * vary(), produce_, 4);
  }
}

// Tomatoes, or a single pepper or aubergine, hanging from one stalk.
void Crop::truss(const V3& node, double angle, int i) {
  const bool is_tomato = form_ == "tomato", is_pepper = form_ == "pepper";
  const V3 end = at(node, radial(angle), is_tomato ? 0.18 : 0.167, -0.022);
  const Arc arc = stem(node, end, 0.008, 0.004, green_, 0.061);
  const int n = is_tomato ? 4 : 1;
  for (int k = 0; k < n; k++) {
    const V3 branch = arc(double(k + 1) / n), side = radial(angle + (k % 2 ? -1 : 1) * 1.12);
    const double r = (is_tomato ? 0.036 : is_pepper ? 0.066 : 0.061) * vary(0.186) * (1 - 0.075 * k);
    const double h = r * (is_tomato ? 0.89 : is_pepper ? 1.13 : 1.94);
    const V3 tip = at(branch, side, is_tomato ? 0.049 : 0.023, -0.038 - 0.018 * k);
    const V3 axis = at(up, side, 0.14 * vary()).normalized();
    const double unripe = is_ripe_                  ? 0
                          : is_tomato               ? (i % 3 == 1 ? 0.78 : 0.013) * k / 3
                          : is_pepper && i % 3 == 0 ? 0.98
                                                    : 0.008;
    stem(branch, tip, 0.005, 0.004, green_, 0.013);
    brush_.fruit(at(tip, axis, -h * (is_tomato ? 0.84 : is_pepper ? 0.88 : 0.97)), axis, r, h,
                 produce_.lerp(green_ * 1.26, unripe), form_);
    const Frame around(axis);
    for (int j = 0; j < 6; j++)
      brush_.blade(tip, axis, around(j * PI / 3), r * (is_pepper ? 0.48 : 0.76), r * (is_tomato ? 0.103 : 0.263),
                   -h * (is_pepper ? 0.12 : 0.24), r * 0.105, green_ * 0.86, {.rows = 5, .cols = 2});
  }
}

void Crop::pods(const Pulse& pulse, const V3& node, double angle) {
  for (int k = 0; k < pulse.pods; k++) {
    const V3 side = radial(angle + k * 0.8 - 0.92), top = at(node, side, spread_ * (0.15 + 0.071 * k), 0.018);
    stem(node, top, 0.004, 0.002, green_, 0.025);
    const double length = pulse.pod_length * vary(), r = pulse.pod_radius;
    const V3 bottom = at(top, side, length * 0.28, -min(length, top.y - 0.018));
    if (!pulse.is_hanging) {
      brush_.bead(top.lerp(bottom, 0.5), up, r, length * 0.48, produce_.lerp(green_, 0.41), 8, 6);
      continue;
    }
    const Arc arc = stem(top, bottom, r * 0.42, r * 0.31, produce_, length * 0.094, side);
    // Swells around each seed.
    const auto radius = [&](double x) {
      return r * (0.17 + 0.88 * pow(sin(PI * x), 0.35)) * (1 + 0.125 * cos(x * PI * 6));
    };
    for (int m = 0; m < 8; m++)
      brush_.tube(arc(m / 8.0), arc((m + 1) / 8.0), radius(m / 8.0), radius((m + 1) / 8.0), produce_ * 1.12, 7);
    brush_.tube(bottom, at(bottom, side, 0.018, -0.014), r * 0.33, 0.001, green_, 4);
  }
}

// --- Leaf and root crops ----------------------------------------------------

// The outer leaves are cupped. The inner ones turn over the head instead of opening into a second flat fan.
void Crop::cabbage(int i) {
  const double a = phase_ + i * turn, t = (i + 0.5) / count_;
  const V3 out = radial(a);
  if (!i) {
    brush_.tube(origin, at(origin, up, 0.19), 0.082, 0.134, green_ * 0.81, 12);
    brush_.fruit(at(origin, up, 0.485), up, 0.406, 0.414, produce_ * 0.98, "head");
  }
  if (i < int(std::ceil(count_ * 0.55))) {
    const double v = t / 0.55;
    broad(at(origin, out, 0.079, 0.135), out, 0.823 - 0.456 * v, 0.356 + 0.072 * v, 0.025 + 0.602 * v, -0.055,
          "cabbage", green_.lerp(produce_, v * 0.26));
  } else {
    const double v = (t - 0.55) / 0.45;
    brush_.wrap(a, 0.416 + 0.014 * v, 0.15 + 0.39 * v, produce_.lerp(green_, 0.34 * v));
  }
}

void Crop::lettuce(int i) {
  const double t = (i + 0.5) / count_;
  const V3 out = radial(phase_ + i * turn);
  if (!i) brush_.tube(origin, at(origin, up, 0.049), 0.04, 0.064, green_, 10);
  const double length = (0.77 - 0.7 * t) * vary(0.12), rise = (0.24 + 0.63 * sqrt(t)) * vary(0.115);
  broad(at(origin, out, 0.043, 0.019), out, length, 0.186 + 0.113 * (1 - t), rise, -0.043, "lettuce",
        green_.lerp(produce_, t * 0.74));
}

// Onions and leeks.
void Crop::onion(int i) {
  const bool is_leek = form_ == "leek";
  const double t = (i + 0.5) / count_;
  const V3 start = at(origin, up, is_leek ? 0.19 : 0.137);
  if (!i) {
    if (!is_leek) brush_.fruit(at(origin, up, 0.019), up, 0.099, 0.108, produce_, "onion");
    brush_.tube(at(origin, up, is_leek ? -0.022 : 0.098), start, is_leek ? 0.041 : 0.037, 0.033,
                is_leek ? green_.lerp(produce_, 0.43) : green_ * 1.34, 12);
  }
  // The leaves of a leek stand in two rows.
  const V3 side = radial(is_leek ? 1.43 + PI * i + sin(i) * 0.23 + cos(phase_) * 0.19 : phase_ + i * turn);
  const V3 base = at(start, side, 0.019, (is_leek ? 0.156 : 0.076) * (1 - t));
  brush_.tube(start, base, is_leek ? 0.013 : 0.012, 0.013, green_ * 1.22);
  const double reach = spread_ * t * 0.92 * vary(0.25);
  const double rise = (is_leek ? 0.628 : 0.742) * vary(0.28) - 0.571 * t * t;
  if (is_leek) {
    leaf(base, side, reach, 0.047, rise, 0.246 * t, green_,
         {.shape = 0.286, .fold = 0.63, .ripple = 0.068, .rows = 16});
  } else {
    stem(base, at(base, side, reach, rise), 0.018, 0.001, green_ * vary(0.19), 0.176 * t, up, 13);
  }
}

void Crop::carrot(int i) {
  const double a = phase_ + i * turn, t = (i + 0.5) / count_;
  const V3 base = at(origin, up, 0.021);
  if (!i) brush_.fruit(at(origin, up, -0.044), up, 0.045, 0.078, produce_, "root");
  const V3 tip = at(base, radial(a), t * spread_ * 0.96, (0.91 - 0.39 * t * t) * vary(0.2));
  const Arc arc = stem(base, tip, 0.008, 0.001, green_, 0.12);
  for (int j = 0; j < 8; j++) {
    const V3 root = arc(0.31 + 0.66 * j / 8);
    for (const int sign : {-1, 1}) {
      const double length = 0.215 * (1 - j / 10.0) * vary(0.28);
      const V3 end = at(root, radial(a + sign * 1.17), length, 0.068);
      brush_.tube(root, end, 0.003, 0.001, green_, 4);
      for (int k = 0; k < 7; k++)
        for (const int side : {-1, 1})
          leaf(root.lerp(end, k / 7.0), radial(a + sign * 1.17 + side * 0.81), 0.046 * (1 - 0.48 * k / 7), 0.006, 0.038,
               0.012, green_, {.fold = 0.24, .ripple = 0.08, .rows = 3, .cols = 2});
    }
  }
}

// Beetroots and radishes.
void Crop::rootLeaf(int i) {
  const bool is_beet = form_ == "beet";
  const double a = phase_ + i * turn, t = (i + 0.5) / count_;
  const V3 out = radial(a), base = at(origin, up, 0.068);
  if (!i) brush_.fruit(at(origin, up, -0.05), up, 0.143, 0.137, produce_, "root");
  const V3 node = at(base, out, spread_ * 0.412 * t, (0.333 - 0.204 * t) * vary());
  const Colour& vein = is_beet ? produce_ : green_;
  stem(base, node, 0.016, 0.008, vein, 0.062);
  const double length = spread_ * (0.13 + 0.449 * t), rise = 0.53 - 0.564 * t * t;
  broad(node, out, length, is_beet ? 0.145 : 0.139, rise, 0.128, is_beet ? "beet" : "eggplant");
  if (is_beet) {
    stem(node, at(node, out, length * 0.86, rise * 0.86 + 0.059), 0.008, 0.001, vein, 0.091);
    return;
  }
  for (int j = 0; j < 2; j++) {
    const double u = 0.19 * j + 0.05;
    const V3 root = at(node, out, length * u, rise * u + 0.51 * u * (1 - u));
    for (const int sign : {-1, 1}) broad(root, radial(a + sign * 1.26), 0.095, 0.051, 0.022, 0.037, "eggplant");
  }
}

// --- Both together ----------------------------------------------------------

double heightScale(const Recipe& p) { return p.variant == "young" ? 0.69 : 1; }

Mesh model(const Recipe& p) {
  Batch batch;
  Crop(CropSurfaces(batch, p), p).draw();
  Mesh mesh = std::move(batch).geometry();
  const double width = p.spread / tables::cover(p.species).number("spread");
  for (size_t i = 0; i < mesh.corners(); i++) {
    const V3 place = mesh.position(i);
    const double y = place.y * heightScale(p);
    mesh.setPosition(i, {place.x * width + p.lean * y, y, place.z * width});
  }
  mesh.computeNormals();
  return mesh;
}

Canvas paint(const Recipe& p) {
  Canvas canvas(int(p.resolution));
  if (p.density == 0) return canvas;
  const Row& cover = tables::cover(p.species);
  Recipe unit = p;
  unit.height = 1;
  ProjectedAtlas atlas(canvas, p, cover.number("spread"), viewsOf(p), nullptr, heightScale(p));
  Crop(CropSurfaces(atlas, unit), p).draw();
  padCutouts(canvas, false);
  if (!p.isCloseup()) return canvas;
  paintFlowerSurface(canvas, p, cover.text("form"));
  paintCropSkins(canvas, p, cover.text("form"));
  return canvas;
}

}  // namespace

Plant growCrop(const Recipe& recipe) {
  Mesh mesh = recipe.isCloseup() ? model(recipe) : growCards(recipe);
  Plant plant;
  plant.push_back({std::move(mesh), finishMaps(paint(recipe), Surface::leaf, false), true});
  return plant;
}

}  // namespace treegen
