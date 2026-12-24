#include "plants/meadow.hpp"

#include "plants/directions.hpp"
#include "plants/surfaces.hpp"

namespace treegen {

using std::ceil, std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

// How a tuft grows: `tuft` in meadow.js. The length of the blades and how far the outer ones bend over have
// nothing to do with the height of the stems that carry the flowers.
struct Tuft {
  std::string_view habit, form;  // what the species looks like, and how its heads are built
  double spread, count, size, rise, arch, heads, panicle;
};

// Older species say only how many strokes of which width they were once painted with. This is what those mean for
// folded leaves: how the heads are built, then rise, arch, number of heads and their length.
struct Habit {
  std::string_view name, form;
  double rise, arch, heads, panicle;
};
constexpr Habit habits[] = {
    {"reed", "fan", 0.47, 0.1, 12, 0.24},
    {"mist", "cloud", 0.51, 0.19, 38, 0.33},
    {"plume", "fan", 0.58, 0.29, 24, 0.34},
    {"hummock", "spike", 0.78, 0.08, 7, 0.15},
    {"cascade", "silk", 0.62, 0.35, 10, 0.22},
    {"natal", "cloud", 0.52, 0.13, 25, 0.22},
    {"basket", "drooping", 0.8, 0.16, 6, 0.15},
    {"millet", "cloud", 0.62, 0.14, 11, 0.28},
    {"awn", "forked", 0.69, 0.09, 15, 0.19},
    {"rice", "cloud", 0.54, 0.18, 20, 0.21},
    {"hakone", "silk", 0.66, 0.31, 8, 0.18},
    {"weeping", "drooping", 0.63, 0.33, 17, 0.26},
    {"turkeyFoot", "digits", 0.54, 0.13, 14, 0.16},
    {"moor", "fine", 0.43, 0.18, 22, 0.22},
    {"tumble", "digits", 0.64, 0.1, 7, 0.13},
    {"paired", "bluestem", 0.66, 0.14, 15, 0.14},
    {"sasa", "fine", 0.86, 0.09, 0, 0.1},
    {"floating", "carpet", 0.5, 0.21, 9, 0.19},
    {"brush", "brush", 0.58, 0.18, 12, 0.23},
    {"spike", "spike", 0.61, 0.12, 16, 0.21},
    {"fine", "fine", 0.75, 0.06, 12, 0.16},
    {"fan", "fan", 0.72, 0.25, 15, 0.23},
    {"silk", "silk", 0.67, 0.15, 28, 0.23},
    {"oats", "pendant", 0.63, 0.21, 13, 0.26},
    {"trident", "digits", 0.71, 0.14, 17, 0.16},
    {"spray", "cloud", 0.67, 0.12, 24, 0.26},
    {"rye", "drooping", 0.68, 0.16, 14, 0.2},
    {"comb", "comb", 0.42, 0.11, 22, 0.15},
    {"pennant", "comb", 0.58, 0.16, 19, 0.29},
    {"pendant", "pendant", 0.45, 0.17, 18, 0.28},
    {"crest", "spike", 0.52, 0.1, 19, 0.14},
    {"bunny", "brush", 0.57, 0.12, 18, 0.086},
    {"feather", "featherAwn", 0.45, 0.12, 15, 0.24},
    {"flameBlade", "spike", 0.91, 0.055, 0, 0.16},
    {"tier", "fan", 0.69, 0.18, 8, 0.19},
    {"brome", "drooping", 0.62, 0.19, 11, 0.27},
    {"waterfall", "silk", 0.66, 0.32, 23, 0.25},
    {"flocks", "brush", 0.53, 0.19, 18, 0.21},
    {"whip", "drooping", 0.64, 0.22, 14, 0.21},
    {"twin", "bluestem", 0.71, 0.085, 13, 0.16},
    {"spokes", "digits", 0.48, 0.2, 10, 0.28},
    {"needleFan", "silk", 0.68, 0.13, 22, 0.19},
    {"tassel", "fine", 0.73, 0.073, 17, 0.14},
    {"buffel", "brush", 0.6, 0.12, 21, 0.18},
    {"sevan", "spike", 0.69, 0.11, 15, 0.21},
};

Tuft tuftOf(const Row& cover) {
  const std::string_view form = cover.text("form");
  const double spread = cover.number("spread"), count = cover.number("count"), size = cover.number("size");
  if (cover.has("panicle"))
    return {{},
            form,
            spread,
            count,
            size,
            cover.number("rise"),
            cover.number("arch"),
            cover.number("heads"),
            cover.number("panicle")};
  const Habit& habit = *std::ranges::find(habits, form, &Habit::name);
  return {form, habit.form, spread, count * 3, size * 0.62, habit.rise, habit.arch, habit.heads, habit.panicle};
}

// One flowering stem, from where its head begins.
struct Head {
  V3 base, axis, side;
  Frame around;
  double angle, length, radius;
  Colour seed, stem;
  V3 at(double t) const { return base + axis * (length * t); }
};

class Meadow {
 public:
  Meadow(Sink& sink, const Recipe& recipe, const Tuft& tuft, Random& random)
      : p_(recipe),
        s_(tuft),
        draw_(sink, recipe),
        random_(random) {}
  void blades();
  void heads();

 private:
  // How much one part differs from the next.
  double varied() { return 1 + (random_() - 0.5) * p_.variation; }
  void head(const Head& h);
  void oneSided(const Head& h);
  void fingers(const Head& h);
  void pendant(const Head& h);
  void racemes(const Head& h);
  void carpet(const Head& h);
  void featherAwns(const Head& h);
  void matRush(const Head& h);
  void bluestem(const Head& h);
  void drooping(const Head& h);
  void brush(const Head& h, bool is_plume);
  void forked(const Head& h);
  void panicle(const Head& h);

  const Recipe& p_;
  const Tuft& s_;
  Surfaces draw_;
  Random& random_;
  const bool is_lush_ = p_.variant == "lush";
  const bool is_stiff_ = s_.form == "fine" || s_.form == "spike";
  const double push_ = s_.form == "silk" ? 0.156 : s_.form == "spike" ? 0.11 : 0;  // all lean to one side
  double phase_ = 0;
  Colour leaf_{p_.leaf}, seed_{p_.tips};
};

void Meadow::blades() {
  const Colour straw("#bea061");
  if (p_.variant == "dry") {
    leaf_ = leaf_.lerp(straw, 0.84);
    seed_ = seed_.lerp(straw, 0.62);
  }
  const bool is_carpet = s_.form == "carpet";
  const bool is_jointed = s_.habit == "reed" || s_.habit == "sasa" || s_.habit == "basket" || s_.habit == "tier";
  BladeStyle style;
  style.rows = is_stiff_ ? 8 : 12;
  style.ripple = is_stiff_ ? 0.035 : 0.112;
  if (s_.habit == "flameBlade") style.tip_colour = seed_;
  style.cols = 2;
  style.fold = s_.form == "spike" ? 0.87 : 0.34;
  style.shape = 0.42;
  style.flare = -0.65;
  const int count = int(ceil(s_.count * p_.density * (is_lush_ ? 1.28 : 1)));
  phase_ = 2 * PI * random_();
  for (int i = 0; i < count; i++) {
    const double a = i * turn + phase_;
    const double outer = sqrt((i + random_()) / count);
    V3 foot = ray(a, s_.spread * outer * (0.09 + 0.14 * random_()));
    if (is_carpet) {
      // Creeping runners root at their nodes. These are as far apart however dense the turf is.
      const double bearing = i % 9 * turn;
      const int node = i / 18 % 10 + 1;
      foot = ray(bearing, node * 0.073 * s_.spread);
      if (i % 18 < 9) draw_.tube(ray(bearing, (node - 1) * 0.073 * s_.spread), foot, 0.005, 0.004, leaf_, 4);
    }
    const double age = pow(outer, is_stiff_ ? 3.1 : 2.36);
    const double reach = s_.spread * (0.04 + pow(outer, 1.7) * (0.37 + 0.42 * random_()));
    V3 direction = ray(a + 0.63 * (random_() - 0.5));
    direction.x += push_ / max(0.21, reach);
    const double rise = s_.rise * (0.72 + 0.34 * random_()) * (1 - age * (is_stiff_ ? 0.69 : 0.96));
    const double arch = s_.arch * outer * (0.54 + 0.74 * random_()) * (p_.arching ? 1.6 : 1);
    const bool is_dry = age > (is_lush_ ? 0.92 : 0.68) + random_() * 0.32;
    const double faded = is_dry ? 0.31 + 0.52 * random_() : 0.057 * random_();
    const Colour colour = leaf_.lerp(is_dry ? straw : seed_, faded) * varied();
    if (is_jointed) {
      const int node = 1 + i % 5, stem = i / 5;
      foot = ray(stem * turn + phase_, s_.spread * (0.08 + 0.23 * std::fmod(stem * 0.618, 1)));
      if (node == 1) draw_.tube(foot, foot + up * 0.65, 0.005, 0.002, colour, 6);
      foot.y = node * 0.13;
    }
    const double width = s_.size * (0.54 + 0.68 * random_());
    style.phase = a;
    style.torsion = (random_() - 0.5) * (is_stiff_ ? 0.67 : 1.71);
    draw_.blade(foot, up, direction, reach, width, is_jointed ? rise * 0.33 : rise, arch, colour, style);
  }
}

void Meadow::heads() {
  const std::string_view form = s_.form;
  const bool is_fine = form == "cloud" || form == "silk";
  const int count = int(ceil(s_.heads * p_.density * (p_.variant == "seeded" ? 1.65 : is_lush_ ? 0.34 : 1)));
  for (int i = 0; i < count; i++) {
    const double a = phase_ + turn * i;
    const V3 side = ray(a), foot = ray(a, random_() * s_.spread * 0.19);
    const double length = s_.panicle * (0.81 + 0.31 * random_());
    const double lean = (is_stiff_ ? 0.34 : 0.58) * s_.spread * (0.1 + 0.9 * sqrt((i + 0.2) / count));
    const double any = random_();
    const double tall = form == "matRush" ? 0.48 + 0.345 * any
                        : form == "silk"  ? 0.61 + 0.39 * any - lean * 0.37
                                          : 0.77 + 0.211 * any;
    const Colour seed = seed_ * varied();
    V3 neck = ray(a, lean * 0.74);
    neck.x += push_;
    neck.y = form == "drooping" ? tall - 0.07 : tall - length;
    V3 axis = side * (lean * 1.6);
    axis.x += form == "silk" ? push_ * 2.5 + lean * 0.61 : push_;
    axis.y = 1;
    axis = axis.normalized();
    const Head h{foot + neck,
                 axis,
                 side,
                 Frame(axis),
                 a,
                 length,
                 is_fine ? 0.0011 : 0.0023,
                 seed,
                 leaf_.lerp(seed, form == "cloud" ? 0.27 : 0.41)};
    draw_.tube(foot, h.base, h.radius * 1.2, h.radius, h.stem, 4);
    head(h);
  }
}

void Meadow::head(const Head& h) {
  const std::string_view form = s_.form;
  if (s_.habit == "pennant" && p_.prairie_mesh) return oneSided(h);
  if (form == "digits" || form == "comb") return fingers(h);
  if (form == "pendant") return pendant(h);
  if (form == "paspalum" || form == "inflexa") return racemes(h);
  if (form == "carpet") return carpet(h);
  if (form == "featherAwn") return featherAwns(h);
  if (form == "matRush") return matRush(h);
  if (form == "bluestem") return bluestem(h);
  if (form == "drooping") return drooping(h);
  draw_.tube(h.base, h.at(1), h.radius, h.radius * 0.36, h.seed, 4);
  if (form == "brush" || form == "spike") return brush(h, form == "brush");
  if (form == "forked") return forked(h);
  panicle(h);
}

// Sideoats Grama lets its spikelets hang from one side of the stem.
void Meadow::oneSided(const Head& h) {
  V3 previous = h.base;
  for (int j = 1; j <= 12; j++) {
    const double t = j / 12.0;
    V3 node = h.at(t) + h.side * (0.12 * t * t);
    node.y -= 0.08 * t * t * t;
    draw_.tube(previous, node, 0.002, 0.0018, h.stem, 4);
    draw_.tube(node, node + h.side * 0.029 + up * -0.051, 0.007, 0.002, h.seed, 5);
    previous = node;
  }
}

// Rays that start at one point, with spikelets along them.
void Meadow::fingers(const Head& h) {
  const bool is_comb = s_.form == "comb", is_level = s_.habit == "comb";
  const int rays = s_.habit == "tumble" ? 16 : s_.habit == "spokes" ? 7 : is_comb ? 1 : 3;
  for (int j = 0; j < rays; j++) {
    const V3 end = h.base + h.around(turn * j) * (h.length * (is_level ? 1 : 0.58)) +
                   h.axis * (h.length * (is_level ? 0.14 : 0.8));
    draw_.tube(h.base, end, 0.0027, 0.0006, h.stem, 4);
    for (int k = 0; k < 18; k++) {
      const V3 from = h.base.lerp(end, k / 18.0);
      const V3 direction = is_comb ? h.axis : h.around(j * turn + PI * (k % 2));
      draw_.tube(from, from + direction * (0.024 * varied()), 0.0039, 0.0007, h.seed, 4);
    }
  }
}

void Meadow::pendant(const Head& h) {
  draw_.tube(h.base, h.at(1), h.radius, h.radius * 0.36, h.stem, 4);
  for (int j = 0; j < 11; j++) {
    const V3 node = h.at(j / 11.0);
    const V3 end = node + h.around(turn * j) * (0.06 * varied()) + up * -0.028;
    draw_.tube(node, end, 0.0012, 0.0006, h.stem, 3);
    draw_.bead(end + up * -0.014, up, 0.009, s_.habit == "oats" ? 0.024 : 0.014, h.seed, 5, 4);
  }
}

// Rows of spikelets on racemes of their own. The short bent spike of Echinolaena has a single row of grains that
// hang down.
void Meadow::racemes(const Head& h) {
  const bool is_single = s_.form == "inflexa";
  const int count = is_single ? 1 : p_.species == "Dallisgrass" ? 5 : p_.species == "Brownseed Paspalum" ? 6 : 9;
  if (!is_single) draw_.tube(h.base, h.at(1), 0.0021, 0.0008, h.stem, 4);
  for (int k = 0; k < count; k++) {
    const V3 node = h.at(double(k) / count), direction = is_single ? h.side : h.around(k * turn);
    const V3 tip = node + direction * (h.length * (is_single ? 0.88 : 0.53 - 0.17 * k / count)) +
                   h.axis * (h.length * (is_single ? -0.23 : 0.35));
    draw_.tube(node, tip, 0.0023, 0.0007, h.stem, 4);
    for (int j = 0; j < 14; j++) {
      const V3 from = node.lerp(tip, j / 14.0);
      const V3 grain = from + direction * 0.008 + h.axis * (is_single ? -0.027 : j % 2 ? 0.012 : -0.012);
      draw_.tube(from, grain, 0.0039, 0.0017, h.seed, 4);
    }
  }
}

void Meadow::carpet(const Head& h) {
  for (const double sign : {-1.0, 1.0}) {
    const V3 tip = h.at(1) + h.side * (sign * 0.091);
    draw_.tube(h.base, tip, 0.0024, 0.00087, h.stem, 4);
    for (int j = 0; j < 15; j++) {
      const V3 node = h.base.lerp(tip, j / 15.0);
      draw_.tube(node, node + h.side * (j % 2 ? 0.008 : -0.008) + h.axis * 0.016, 0.0039, 0.0016, h.seed, 4);
    }
  }
}

// Each awn coils back towards the ripe spike, instead of sharing a flat plume with the others.
void Meadow::featherAwns(const Head& h) {
  draw_.tube(h.base, h.at(1), 0.0023, 0.0008, h.seed, 4);
  const Colour pale = h.seed.lerp(Colour("#fff7e8"), 0.64);
  for (int k = 0; k < 7; k++) {
    const V3 node = h.at(0.125 * k), out = h.around(turn * k), across = h.around(turn * k + PI / 2);
    const V3 root = node + out * 0.016 + h.axis * 0.056;
    draw_.tube(node, root, 0.0039, 0.00094, h.seed, 4);
    V3 last = root;
    for (int j = 1; j <= 15; j++) {
      const double t = j / 15.0, angle = 3 * PI * t;
      const V3 tip = root + out * (0.069 * t + 0.012 * sin(angle)) +
                     h.axis * (0.099 * t * (1 - 1.4 * t) + 0.014 * (1 - cos(angle))) + across * (0.009 * sin(angle));
      draw_.tube(last, tip, 0.00104 - 0.00058 * t, 0.00093 - 0.00058 * t, pale, 3);
      last = tip;
    }
  }
}

// Small clusters with gaps between them, each below a pointed bract.
void Meadow::matRush(const Head& h) {
  draw_.tube(h.base, h.at(1), 0.0034, 0.0012, h.stem, 5);
  for (int j = 0; j < 7; j++) {
    const V3 node = h.at(j / 7.0);
    const double bearing = j * turn + h.angle;
    draw_.tube(node, node + h.around(bearing) * 0.023 + h.axis * 0.058, 0.0047, 0.00025, h.stem, 4);
    for (int k = 0; k < 8; k++) {
      V3 end = node + h.around(bearing + k * turn) * (0.009 + 0.009 * random_());
      end += h.axis * (0.009 + 0.017 * random_());
      draw_.tube(node, end, 0.0042, 0.0029, h.seed, 5);
    }
  }
}

// Short racemes with gaps between them, along an upright stem of rust colour.
void Meadow::bluestem(const Head& h) {
  const Colour pale = h.seed.lerp(Colour("#ffefd8"), 0.62);
  draw_.tube(h.base, h.at(1), 0.0019, 0.00067, h.seed, 4);
  for (int j = 0; j < 6; j++) {
    const V3 node = h.at(0.156 * j), tip = node + h.around(turn * j) * 0.023 + h.axis * 0.081;
    draw_.tube(node, tip, 0.0022, 0.00042, h.seed, 4);
    for (int k = 0; k < 9; k++) {
      const V3 root = node.lerp(tip, k / 10.0);
      draw_.tube(root, root + h.around(k * turn) * 0.0073 + h.axis * 0.023, 0.00116, 0.00027, pale, 3);
    }
  }
}

// A panicle that bends over, with long awns that hang from every spikelet.
void Meadow::drooping(const Head& h) {
  const auto curve = [&](double t) {
    return h.base + h.side * (h.length * 0.81 * t) + up * (h.length * t * (0.72 - 1.14 * t));
  };
  for (int j = 1; j <= 10; j++) {
    const V3 node = curve(j / 10.0);
    draw_.tube(curve((j - 1) / 10.0), node, 0.002, 0.0017, h.stem, 4);
    for (int k = 0; k < 2; k++) {
      V3 drop = ray(h.angle + 1.64 * (k - 0.5), 0.019 + 0.04 * random_());
      drop.y = -0.022 - 0.062 * random_();
      const V3 end = node + drop;
      draw_.tube(node, end, 0.0017, 0.0011, h.stem, 3);
      for (int b = 0; b < 3; b++) {
        const V3 grain = end + drop * (-0.17 * b), awn = ray(h.angle + turn * b, 0.017) + drop * 0.55;
        draw_.tube(grain, grain + awn, 0.0058, 0.0011, h.seed, 4);
        draw_.tube(grain + awn, grain + awn * 2, 0.001, 0.00021, h.seed, 3);
      }
    }
  }
}

void Meadow::brush(const Head& h, bool is_plume) {
  const int count = is_plume ? 112 : 39;
  for (int j = 0; j < count; j++) {
    const double t = double(j) / count;
    const V3 start = h.at(t);
    const double width = (is_plume ? 0.023 : 0.008) * (0.56 + 0.45 * sin(PI * t)) * (1 - 0.62 * pow(t, 5));
    V3 end = start + h.around(j * turn) * (width * varied());
    end += h.axis * (0.026 * varied());
    draw_.tube(start, end, is_plume ? 0.0036 : 0.003, 0.00049, h.seed, 3);
    if (is_plume) draw_.tube(end, end.lerp(start, -0.47), 0.00093, 0.00016, h.seed, 3);
  }
}

// Sheaths of rust colour and bent dark awns, with gaps between them.
void Meadow::forked(const Head& h) {
  const Colour black = h.seed * 0.26;
  for (int k = 0; k < 6; k++) {
    const V3 node = h.at(k / 6.0), out = h.around(k * turn);
    const V3 elbow = node + out * (0.044 * varied()) + h.axis * 0.035;
    draw_.tube(node, elbow, 0.003, 0.0015, h.stem, 3);
    for (int b = 0; b < 5; b++) {
      V3 tip = elbow + h.around(b * turn) * (0.022 * varied());
      tip += h.axis * (0.049 * varied());
      draw_.tube(elbow, tip, 0.0064, 0.0009, h.seed, 4);
      const V3 knee = tip + out * 0.016 + h.axis * 0.017;
      draw_.tube(tip, knee, 0.0012, 0.00061, black, 3);
      draw_.tube(knee, knee + h.axis * 0.032, 0.00062, 0.00018, black, 3);
    }
  }
}

// Branches that grow shorter toward the tip, each with hairs or grains on it.
void Meadow::panicle(const Head& h) {
  struct Shape {
    int branches, hairs;
    double reach, rise, thick, hair_reach, hair_rise, hair_thick;
  };
  const Shape shape = s_.form == "cloud"  ? Shape{15, 4, 0.31, 0.41, 0.00119, 0.034, 0.024, 0.0015}
                      : s_.form == "fan"  ? Shape{16, 11, 0.43, 0.79, 0.0029, 0.016, 0.044, 0.0029}
                      : s_.form == "silk" ? Shape{14, 5, 0.156, 0.91, 0.00119, 0.011, 0.072, 0.00196}
                                          : Shape{9, 5, 0.124, 0.41, 0.00119, 0.011, 0.024, 0.00196};
  for (int j = 0; j < shape.branches; j++) {
    const double t = double(j) / shape.branches;
    const V3 start = h.at(t * 0.89);
    const double width = h.length * shape.reach * (1 - 0.72 * t) * varied();
    const V3 branch = h.around(turn * j) * width + h.axis * (h.length * (1 - t) * shape.rise);
    const Colour colour = h.seed * varied();
    draw_.tube(start, start + branch, shape.thick, 0.00054, colour, 3);
    for (int k = 0; k < shape.hairs; k++) {
      const V3 node = start + branch * (0.18 + 0.79 * random_());
      V3 hair = node + h.around(turn * k) * (shape.hair_reach * varied());
      hair += h.axis * (shape.hair_rise * varied());
      draw_.tube(node, hair, shape.hair_thick, 0.00022, colour, 3);
    }
  }
}

}  // namespace

void drawMeadow(const Recipe& recipe, const Row& cover, Sink& sink, Random& random) {
  const Tuft tuft = tuftOf(cover);
  Meadow meadow(sink, recipe, tuft, random);
  meadow.blades();
  meadow.heads();
}

}  // namespace treegen
