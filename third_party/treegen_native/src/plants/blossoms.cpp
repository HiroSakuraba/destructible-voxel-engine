// Single flowers, and heads that are made of them. Ported from `blossom` and `cluster` in plants/flowers.js.
#include "plants/flower_parts.hpp"

namespace treegen {

using std::cos, std::sin, std::sqrt;

namespace {

// Half the width of a petal, how high its tip and its middle are, and the width of the disc, all as shares of the
// radius.
struct Petals {
  std::string_view form;
  double width, rise, arch, disc;  // without a width they fill the circle
};
constexpr Petals petals[] = {
    {"periwinkle", 0.533, 0.081, -0.02, 0.245},
    {"oxalis", 0.571, 0.241, -0.09, 0.245},
    {"whorl", 0.44, 0.26, -0.13, 0.13},
    {"bunchberry", 0.47, 0.184, -0.11, 0.245},
    {"buttercup", 0.567, 0.498, -0.145, 0.241},
    {"pasque", 0.421, 0.726, -0.22, 0.245},
    {"dahlia", 0.339, 0.017, 0.091, 0.245},
    {"dianthus", 0.516, 0.199, -0.065, 0.123},
    {"felicia", 0.134, 0.089, 0.036, 0.298},
    {"swan", 0.133, 0.13, 0.037, 0.29},
    {"rayBand", 0.173, -0.092, 0.122, 0.41},
    {"hat", 0.239, -0.91, 0.043, 0.18},
    {"flannel", 0.143, 0.01, 0.067, 0.379},
    {"goblet", 0.381, 1.19, -0.21, 0.16},
    {"chalice", 0.315, 0.88, -0.192, 0.12},
    {"tickseed", 0.29, 0.045, 0.1, 0.28},
    {"tormentil", 0.56, 0.26, -0.025, 0.19},
    {"ice", 0.042, 0.22, 0.04, 0.165},
    {"gerbera", 0.085, 0.015, 0.083, 0.3},
    {"woodPoppy", 0.66, 0.57, -0.12, 0.18},
    {"primrose", 0.49, 0.27, 0.056, 0.16},
    {"fiveSpot", 0.65, 0.89, -0.26, 0.245},
    {"anemone", 0.54, 0.35, -0.12, 0.245},
    {"cup", 0.69, 0.7, -0.14, 0.15},
    {"lily", 0.32, 0.68, -0.07, 0.15},
    {"wool", 0.205, -0.04, 0.095, 0.245},
    {"star", 0.38, 0.62, -0.22, 0.245},
    {"marsh", 0.5, 0.36, 0.095, 0.245},
    {"raceme", 0.46, -0.04, 0.095, 0.245},
    {"umbel", 0.43, -0.04, 0.095, 0.245},
    {"cone", 0, -0.43, 0.095, 0.37},
    {"daisy", 0, -0.04, 0.095, 0.31},
    {"eye", 0, -0.04, 0.095, 0.31},
};
constexpr Petals usual_petals{"", 0, -0.04, 0.095, 0.245};

const Petals& petalsOf(std::string_view form) {
  const auto found = std::ranges::find(petals, form, &Petals::form);
  return found == std::end(petals) ? usual_petals : *found;
}

// Draws one flower. Everything is measured in its radius `r_`.
class Blossom {
 public:
  Blossom(Flower& flower, const V3& base, const V3& axis, double radius, const Colour& colour, bool is_small)
      : f_(flower),
        draw_(flower.draw),
        random_(flower.random),
        form_(flower.form),
        base_(base),
        axis_(axis),
        r_(radius),
        colour_(colour),
        is_small_(is_small),
        around_(axis) {}
  void petals();
  void centre();

 private:
  struct Petal {
    double length, width, rise, arch;
  };
  Petal petal(int i, double angle, double reach) const;
  void woolly();
  void stamens(const V3& middle, double height);

  Flower& f_;
  Surfaces& draw_;
  Random& random_;
  const std::string_view form_;
  const V3 base_, axis_;
  const double r_;
  const Colour colour_;
  const bool is_small_;
  const Frame around_;
  const Petals& shape_ = petalsOf(form_);
  const bool is_cup_ = form_ == "cup", is_cone_ = form_ == "cone", is_lily_ = form_ == "lily",
             is_iris_ = form_ == "iris";
  const bool is_spire_ = form_ == "spire", is_star_ = form_ == "star", is_ice_ = form_ == "ice";
  const bool is_susan_ = f_.p.species == "Black-eyed Susan", is_poppy_ = f_.p.species == "Common Poppy";
  const bool is_layered_ = is_ice_ || form_ == "gerbera";
  const int count_ = is_spire_ ? 3 : form_ == "umbel" ? 5 : f_.s.count;
};

// The falls of an iris and the florets of a lupine differ within a single whorl.
Blossom::Petal Blossom::petal(int i, double angle, double reach) const {
  const bool is_inner = i % 2 == 1;
  Petal petal{reach, r_ * (shape_.width ? shape_.width : 2.3 / count_), r_ * shape_.rise, r_ * shape_.arch};
  if (f_.wild && !is_small_) {
    if (is_cup_) {
      petal.width = r_ * (is_poppy_ ? 0.82 : 0.67);
      petal.rise = r_ * (is_poppy_ ? 0.29 : 0.84) * (is_inner ? 1.16 : 0.89);
      petal.arch = r_ * (is_poppy_ ? -0.035 : -0.18);
      petal.length *= is_inner ? 0.89 : 1.02;
    } else if (form_ == "daisy" || is_cone_) {
      petal.width *= is_susan_ ? 1.21 : is_cone_ ? 0.91 : 1.12;
      petal.rise = r_ * (is_cone_ ? -0.39 : is_susan_ ? -0.12 : 0.018) + r_ * 0.18 * sin(angle * 2);
      petal.arch = r_ * (is_susan_ ? 0.18 : 0.093);
    } else if (is_star_) {
      petal.length *= 0.92;
      petal.width *= 1.18;
      petal.rise = r_ * 0.46;
    } else if (form_ == "fringe") {
      petal.rise = r_ * (is_inner ? 0.59 : 0.31);
      petal.width *= 0.84;
      petal.arch = -0.08 * r_;
    }
  }
  if (is_layered_) {
    const int tier = i % 3;
    petal.length *= 1 - tier * 0.17;
    petal.rise += r_ * tier * (is_ice_ ? 0.17 : 0.081);
  }
  if (is_iris_) {
    if (is_inner) return {reach * 0.37, r_ * 0.135, r_ * 0.86, r_ * -0.1};
    return {reach, r_ * 0.385, r_ * -0.54, r_ * 0.44};
  }
  if (is_spire_) {
    if (i == 0) return {r_ * 0.58, r_ * 0.63, r_ * 0.88, petal.arch};
    return {r_ * 0.71, r_ * 0.36, r_ * 0.41, petal.arch};
  }
  return petal;
}

void Blossom::petals() {
  const bool is_wild_star = f_.wild && is_star_, is_fringe = form_ == "fringe";
  const bool is_marked = form_ == "fiveSpot" || form_ == "eye";
  BladeStyle style;
  style.shape = is_wild_star ? 1.15 : form_ == "wool" || form_ == "eye" ? 0.86 : is_cup_ ? 0.5 : 0.62;
  style.flare = is_wild_star ? 0.29 : is_cup_ ? 0.58 : 0.82;
  style.fold = is_cup_ ? 0.51 : 0.21;
  style.ripple = is_poppy_ ? 0.25 : f_.wild && is_cup_ ? 0.087 : is_cup_ ? 0.21 : 0.095;
  style.notch = f_.wild && (form_ == "daisy" || is_cone_) ? 0.081 : 0;
  style.rows = is_small_ || is_layered_ ? 5 : 12;
  style.cols = form_ == "dianthus" ? 16 : is_layered_ ? 3 : is_small_ ? 4 : 8;
  const double phase = random_() * PI;
  draw_.bead(base_ + axis_ * (-0.08 * r_), axis_, 0.21 * r_, 0.16 * r_, f_.leaf, 6, 3);
  for (int i = 0; i < count_; i++) {
    const double a = phase + 2 * PI * (i + 0.09 * sin(13 * i + phase)) / count_;
    const bool is_inner = i % 2 == 1;
    const V3 direction = around_(a);
    const double reach = r_ * (0.88 + 0.21 * random_());
    const Petal p = petal(i, a, reach);
    Colour shade = colour_ * (0.9 + random_() * 0.25);
    if (is_spire_ && i == 0) shade = shade.lerp(f_.core, 0.49);
    style.panel = is_marked || ((is_poppy_ || is_lily_) && is_inner) || (is_iris_ && !is_inner) ? 2 : 1;
    style.phase = a;
    const double rise = p.rise + (0.13 * random_() - 0.06) * r_;
    draw_.blade(base_, axis_, direction, p.length, p.width, rise, p.arch, shade, style);
    if (!is_fringe) continue;
    BladeStyle thin = style;
    thin.rows = 5;
    thin.cols = 2;
    for (const double tilt : {-0.12, 0.12})
      draw_.blade(base_, axis_, around_(a + tilt), reach * 1.14, p.width * 0.41, 0.18 * r_, 0, shade, thin);
  }
}

// The heads of Edelweiss: seven buttons among felt.
void Blossom::woolly() {
  for (int i = 0; i < 7; i++) {
    const V3 middle = base_ + around_(i * PI / 3) * (i == 6 ? 0 : 0.205 * r_) + axis_ * (r_ * 0.12);
    draw_.bead(middle, axis_, r_ * 0.113, r_ * 0.125, f_.core * 0.9, 8);
    for (int k = 0; k < 5; k++)
      draw_.bead(middle + around_(k * turn) * (r_ * 0.069) + axis_ * (0.106 * r_), axis_, 0.029 * r_, 0.052 * r_,
                 Colour("#dbad36"), 4, 2);
  }
}

void Blossom::centre() {
  if (is_iris_) return;
  if (form_ == "wool") return woolly();
  if (is_star_) {
    const V3 tip = base_ + axis_ * (0.59 * r_);
    draw_.tube(base_, tip, 0.052 * r_, 0.034 * r_, f_.core);
    draw_.bead(tip, axis_, 0.07 * r_, 0.13 * r_, colour_ * 0.71);
    return;
  }
  const bool is_hat = form_ == "hat";
  const double height = r_ * (is_hat ? 0.67 : is_cone_ ? 0.37 : is_susan_ ? 0.24 : 0.14);
  const double disc = is_susan_ ? 0.335 : shape_.disc;
  const V3 middle = base_ + axis_ * (r_ * (is_hat ? 0.59 : 0.074));
  draw_.bead(middle, axis_, r_ * disc, height, is_poppy_ ? Colour("#a2973d") : f_.core, is_small_ ? 6 : 16,
             is_small_ ? 3 : 7);
  if (is_poppy_)
    for (int k = 0; k < 10; k++)
      draw_.tube(middle + axis_ * (height * 1.04), middle + around_(k * PI / 5) * (r_ * disc) + axis_ * (0.041 * r_),
                 0.013 * r_, 0.006 * r_, Colour("#ded790"), 4);
  if (is_small_) return;
  if (form_ == "whorl" || form_ == "goblet" || form_ == "chalice") {
    for (int i = 0; i < 6; i++) {
      const V3 tip = base_ + axis_ * (r_ * (form_ == "whorl" ? 0.24 : 0.64)) + around_(i * PI / 3) * (0.11 * r_);
      draw_.tube(base_, tip, 0.015 * r_, 0.012 * r_, f_.core, 5);
      draw_.bead(tip, axis_, 0.033 * r_, 0.11 * r_, f_.core);
    }
    return;
  }
  stamens(middle, height);
}

// What stands on the disc: stamens on threads, the spines of a coneflower, or simply pollen.
void Blossom::stamens(const V3& middle, double height) {
  const double disc = is_susan_ ? 0.335 : shape_.disc;
  const bool is_spiny = is_cone_ || form_ == "fringe";
  const bool has_threads =
      is_lily_ || is_cup_ || isOneOf(form_, {"marsh", "pasque", "anemone", "fiveSpot", "buttercup"});
  const int count = is_lily_ ? 6 : has_threads ? 27 : is_cone_ || is_susan_ ? 117 : 94;
  for (int k = 0; k < count; k++) {
    const V3 direction = around_(k * turn + 0.075 * sin(k * 7.3));
    const double t = is_poppy_ ? 0.88 + 0.11 * random_() : sqrt((k + 0.5 + 0.23 * sin(k * 2.88)) / count);
    V3 at = middle + direction * (r_ * disc * t) + axis_ * (height * sqrt(1 - t * t));
    if (is_spiny) {
      const V3 out = (axis_ + direction * t).normalized();
      const V3 end = at + out * (r_ * (is_cone_ ? 0.115 : 0.29) * (0.63 + 0.57 * random_()));
      draw_.tube(at, end, 0.034 * r_, 0.008 * r_, f_.core, 4);
      draw_.bead(end, out, 0.015 * r_, 0.034 * r_, Colour(is_cone_ ? "#f08b19" : "#dcd3fc"), 4, 2);
      continue;
    }
    if (has_threads) {
      const V3 end = at + axis_ * (r_ * (is_lily_ ? 0.59 : 0.14) * (0.72 + random_() * 0.42)) +
                     direction * (r_ * (is_lily_ ? 0.2 : 0.092));
      draw_.tube(at, end, 0.009 * r_, 0.007 * r_, is_lily_ ? colour_ : f_.core, 4);
      at = end;
    }
    draw_.bead(at, axis_, r_ * (0.023 + 0.009 * sin(k * 1.81)), r_ * (is_lily_ ? 0.069 : 0.041),
               f_.core * (0.88 + random_() * 0.5), 5, 3);
  }
}

// The axis of a head that leans a little to some side.
V3 leaningAxis(Random& random) {
  const V3 side = ray(random() * PI * 2);
  return (side * (0.08 + 0.2 * random()) + up).normalized();
}

// Heliconia: bracts in two rows, with a flower in each.
void drawBracts(Flower& f, const V3& base, const V3&, double, const Colour& colour) {
  constexpr double height = 0.22;
  const V3 axis = leaningAxis(f.random);
  const Frame around(axis);
  f.draw.tube(base, base + axis * height, 0.004, 0.0015, colour);
  for (int k = 0; k < 5; k++) {
    const double t = (k + 0.5) / 5;
    const V3 side = around(k * PI), origin = base + axis * (t * height);
    f.draw.blade(origin, axis, side, 0.098 * (1 - 0.31 * t), 0.021, 0.165, 0.005, colour,
                 {.panel = 1, .shape = 1.24, .fold = 0.78, .flare = -0.53, .rows = 11});
    f.draw.blade(origin, axis, side, 0.094 * (1 - 0.31 * t), 0.012, 0.157, 0.005, colour * 0.82,
                 {.panel = 1, .shape = 1.2, .fold = -0.25, .flare = -0.53});
    const V3 tip = origin + axis * 0.15 + side * 0.024;
    f.draw.tube(origin, tip, 0.009, 0.005, f.core);
    f.draw.bead(tip, axis, 0.005, 0.009, Colour("#49283a"));
    f.draw.bead(tip + axis * 0.009, axis, 0.004, 0.003, Colour("#ffe394"));
  }
}

// Common Yarrow: small groups of flowers at different heights make up one flat head.
void drawCorymb(Flower& f, const V3& base, const V3&, double r, const Colour& colour) {
  const V3 axis = leaningAxis(f.random);
  const Frame around(axis);
  for (int group = 0; group < 7; group++) {
    const V3 fork = base + axis * (0.006 * group);
    const V3 middle = fork + around(group * turn) * (group == 6 ? 0 : r * (1.26 - 0.057 * group)) +
                      axis * (0.042 - 0.003 * group + 0.008 * sin(group * turn));
    f.draw.tube(fork, middle, 0.0023, 0.0014, f.leaf, 4);
    if (!group) f.draw.tube(base, base + axis * 0.036, 0.003, 0.0017, f.leaf, 5);
    for (int k = 0; k < 5; k++) {
      const V3 joint = middle + around(k * PI / 2 + group) * (k == 4 ? 0 : r * 0.35) + axis * (k == 4 ? 0.029 : 0.022);
      f.draw.tube(middle, joint, 0.0014, 0.00084, f.leaf, 4);
      drawBlossom(f, joint, axis, r * 0.29, colour, true);
    }
  }
}

// Three lilies, or a spike whose flowers open from below.
void drawSpike(Flower& f, const V3& base, const V3&, double r, const Colour& colour) {
  const bool is_lily = f.form == "lily";
  const int count = is_lily ? 3 : f.form == "spire" ? 46 : 20;
  const double height = is_lily ? 0 : 0.31;
  const V3 axis = leaningAxis(f.random);
  const Frame around(axis);
  if (height) f.draw.tube(base, base + axis * height, 0.004, 0.0015, f.leaf);
  for (int k = 0; k < count; k++) {
    const double t = (k + 0.5) / count;
    const V3 side = around(k * turn), origin = base + axis * (t * height);
    const V3 joint = origin + side * (is_lily ? 0.068 : 0.041 * (1 - 0.76 * t)) +
                     axis * (is_lily ? 0.083 + 0.043 * f.random() : 0.02);
    const V3 outward = (side + axis * (is_lily ? 0.79 : 0.31 + t)).normalized();
    f.draw.tube(origin, joint, 0.0023, 0.0011, f.leaf, 5);
    if (height && t > 0.76) f.draw.bead(joint, outward, 0.006, 0.013, colour * 0.82);
    else drawBlossom(f, joint, outward, r * (is_lily ? 0.78 : 1 - 0.5 * t), colour, !is_lily);
  }
}

}  // namespace

void drawBlossom(Flower& flower, const V3& base, const V3& axis, double radius, const Colour& colour, bool is_small) {
  Blossom blossom(flower, base, axis, radius, colour, is_small);
  blossom.petals();
  blossom.centre();
}

HeadDrawer clusteredHead(std::string_view form) {
  if (form == "bract") return drawBracts;
  if (form == "umbel") return drawCorymb;
  return form == "lily" || form == "raceme" || form == "spire" ? drawSpike : nullptr;
}

}  // namespace treegen
