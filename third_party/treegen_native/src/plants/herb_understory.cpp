// Herbs of the forest with a leafy stem of their own kind: the part of plants/herb.js for rows with `understory`.
#include "plants/herb.hpp"

namespace treegen {

using std::abs, std::min, std::pow, std::sqrt;

namespace {

enum class Kind {
  seal,
  plume,
  bell,
  trout,
  breeches,
  hepatic,
  beauty,
  foam,
  gold,
  zigzag,
  blue,
  heart,
  big,
  ladder,
  water
};

Kind kindOf(std::string_view name) {
  constexpr std::string_view names[] = {"seal", "plume", "bell", "trout", "breeches", "hepatic", "beauty", "foam",
                                        "gold", "zig",   "blue", "heart", "big",      "ladder",  "water"};
  return Kind(std::ranges::find(names, name) - std::begin(names));
}

class Understory {
 public:
  explicit Understory(Herb& herb)
      : h_(herb),
        s_(herb.s),
        draw_(herb.draw),
        random_(herb.random),
        kind_(kindOf(herb.s.understory)) {}
  void draw();

 private:
  bool is(std::initializer_list<Kind> kinds) const { return std::ranges::find(kinds, kind_) != kinds.end(); }
  void lamina(const V3& at, double angle, double scale, double rise, int lobes = 1);
  void heartLeaf(const V3& at, double angle, double length, double width, double rise);
  void compound(const V3& at, double angle, bool is_feathery);
  void bell(const V3& at, double angle, double length, double radius);
  void spray(const V3& at, int count, double reach, double rise, double size, int petals);
  void crown();
  void shoot(int index);
  void leavesAt(const V3& at, double angle, double side, double t, int j);
  void flowersAt(const V3& at, double angle, double side, double t, int j);
  void top(const V3& at, double angle);

  Herb& h_;
  const HerbRow& s_;
  Surfaces& draw_;
  Random& random_;
  const Kind kind_;
  const bool is_basal_ = s_.arrangement == "basal";  // its leaves are at the ground
  const bool is_arching_ = is({Kind::seal, Kind::plume, Kind::bell, Kind::blue, Kind::breeches});
};

// A leaf of one or more lobes.
void Understory::lamina(const V3& at, double angle, double scale, double rise, int lobes) {
  const double length = s_.length * scale, width = s_.width / 2 * scale * (is({Kind::plume, Kind::seal}) ? 1.38 : 1);
  if (kind_ == Kind::heart) return heartLeaf(at, angle, length, width, rise);
  if (is({Kind::big, Kind::gold}))
    for (const double sign : {-1.0, 1.0})
      draw_.blade(at, up, ray(angle + sign * 1.13), width, width * 0.66, rise * 0.5, length * 0.042, h_.leaf,
                  {.shape = 0.46, .rows = 8, .cols = 4});
  for (int l = 0; l < lobes; l++) {
    const double u = l - (lobes - 1) / 2.0, a = angle + u * (lobes == 3 ? 0.93 : 0.51),
                 reach = length * (1 - 0.14 * abs(u));
    draw_.blade(at, up, ray(a), reach, width * (lobes > 1 ? 0.51 : 1), rise, reach * 0.17,
                h_.leaf * (0.84 + random_() * 0.32), {.shape = 0.65, .flare = -0.38, .rows = 12, .cols = 6});
    if (!is({Kind::trout, Kind::hepatic, Kind::water})) continue;
    const Colour pigment(kind_ == Kind::water ? "#b0c68e" : "#784d32");
    for (int j = 0; j < (lobes == 1 ? 17 : 5); j++) {
      const double t = 0.16 + random_() * 0.66;
      const V3 spot = beside(at, a, reach * t, rise * t + reach * 0.68 * t * (1 - t)) +
                      ray(a + 1.57) * (width * (random_() - 0.5) * (lobes > 1 ? 0.42 : 1));
      draw_.bead(spot, up, reach * (0.024 + 0.047 * random_()), 0.001, pigment, 5, 2);
    }
  }
}

void Understory::heartLeaf(const V3& at, double angle, double length, double width, double rise) {
  const V3 joint = beside(at, angle, length * 0.73, rise + 0.033);
  h_.twig(at, joint, 0.0014);
  for (const double side : {-1.0, 1.0})
    draw_.blade(joint, up, ray(angle + side * 1.66), width, width * 0.76, -0.006, 0.006, h_.leaf,
                {.serration = 0.1, .shape = 0.42});
  draw_.blade(joint, up, ray(angle), length, width * 1.28, -rise, 0.016, h_.leaf,
              {.serration = 0.12, .shape = 0.58, .flare = -1.25, .rows = 22, .cols = 4});
}

// Leaflets in pairs, which a feathery leaf divides once more.
void Understory::compound(const V3& at, double angle, bool is_feathery) {
  const V3 end = beside(at, angle, s_.length, is_feathery ? 0.07 * (random_() - 0.5) : 0.018);
  h_.twig(at, end, 0.001);
  for (int j = 1; j <= 6; j++) {
    const V3 joint = at.lerp(end, j / 7.0);
    for (const double side : {-1.0, 1.0}) {
      const double b = angle + side * (1 + 0.41 * random_()), length = s_.width / 2 * (1.25 - 0.09 * j);
      if (!is_feathery) {
        draw_.blade(joint, up, ray(b), length, 0.007, 0.006, 0.005, h_.leaf);
        continue;
      }
      const V3 tip = beside(joint, b, length, 0.01);
      h_.twig(joint, tip, 0.0006);
      for (int k = 1; k <= 6; k++)
        draw_.blade(joint.lerp(tip, k / 6.0), up, ray(b + (k % 2 ? 0.86 : -0.86)), 0.015, 0.004, 0.006, 0.003, h_.leaf,
                    {.rows = 4, .cols = 2});
    }
  }
}

// A flower that hangs down.
void Understory::bell(const V3& at, double angle, double length, double radius) {
  draw_.tube(at, beside(at, angle, length * 0.28, -length), radius * 0.42, radius, h_.tips, 7);
  for (int j = 0; j < 6; j++)
    draw_.blade(at, -up, ray(angle + j * 1.047), radius * 1.28, radius * 0.55, length * 1.1, -0.003, h_.tips,
                {.panel = 1, .rows = 7, .cols = 3, .torsion = 1.45});
}

// Flowers on thin stalks that start at one point.
void Understory::spray(const V3& at, int count, double reach, double rise, double size, int petals) {
  for (int k = 0; k < count; k++) {
    const double a = h_.phase + k * turn, t = (k + random_()) / count;
    const V3 tip = beside(at, a, reach * sqrt(t), rise * (1 - t * 0.34 + 0.25 * random_()));
    h_.twig(at, tip, 0.00065);
    if (is({Kind::ladder, Kind::water})) {
      bell(tip, a, size * 1.26, size * 0.72);
      if (kind_ == Kind::water) h_.twig(tip, beside(tip, a, 0.004, -0.018), 0.0004, h_.tips);
      continue;
    }
    h_.flower(tip, beside(up, a, 0.65, 0).normalized(), size, petals);
    if (kind_ == Kind::beauty)
      for (int j = 0; j < 5; j++) h_.twig(tip, beside(tip, j * 1.257, 0.007, 0.002), 0.00039, Colour("#dc7092"));
  }
}

// What grows at the ground.
void Understory::crown() {
  const double phase = h_.phase;
  // In a patch of trout lilies, most plants have a single leaf and no flower.
  if (is({Kind::trout, Kind::foam}))
    for (int i = 0; i < (kind_ == Kind::trout ? 5 : 2); i++) {
      const double a = phase + turn * i;
      const V3 at = beside({}, a, s_.spread * (0.22 + 0.22 * random_()), 0.002);
      if (kind_ == Kind::foam) h_.twig({}, at, 0.0012);
      const double angle = a + random_(), scale = 0.54 + 0.39 * random_();
      lamina(at, angle, scale, 0.044, kind_ == Kind::trout ? 1 : 5);
    }
  if (kind_ == Kind::heart)
    for (int i = 0; i < 8; i++) lamina({}, phase + i * turn, 1.16, 0.04 + 0.1 * random_());
  if (!is_basal_ && kind_ != Kind::ladder) return;
  const bool is_trout = kind_ == Kind::trout;
  for (int i = 0; i < (is_trout ? 2 : kind_ == Kind::big ? 8 : 6); i++) {
    const double a = phase + i * (is_trout ? 2.95 : turn), scale = 0.72 + 0.36 * random_();
    const double high = min(kind_ == Kind::breeches ? 0.07 : 0.14, s_.height * 0.39);
    const V3 at =
        is_trout ? beside({}, a, 0.009, 0.008) : beside({}, a, s_.spread * 0.19 * scale, high * (0.5 + random_()));
    h_.twig({}, at, 0.0014);
    if (is({Kind::breeches, Kind::ladder})) compound(at, a, kind_ == Kind::breeches);
    else lamina(at, a, scale, is_trout ? 0.091 : 0.009, kind_ == Kind::hepatic ? 3 : kind_ == Kind::foam ? 5 : 1);
  }
}

void Understory::shoot(int i) {
  const double height = s_.height * (!i ? 1 : kind_ == Kind::gold ? 0.93 + 0.07 * random_() : 0.64 + 0.34 * random_());
  const double a = h_.phase + i * turn;
  const double reach = s_.spread * (kind_ == Kind::plume ? 0.62 : is_arching_ ? 0.81 : 0.13 + 0.19 * random_());
  const int nodes = kind_ == Kind::plume ? 17 : s_.nodes;
  const Colour stalk = kind_ == Kind::blue ? Colour("#604a6c") : h_.leaf;
  V3 last;
  for (int j = 1; j <= nodes; j++) {
    const double t = double(j) / nodes, side = j % 2 ? 1 : -1, b = a + side * 1.29;
    V3 at =
        beside({}, a, reach * pow(t, is_arching_ ? 1.34 : 1.72), height * (is_arching_ ? 2.18 * t - 1.31 * t * t : t));
    if (is({Kind::zigzag, Kind::plume})) at += ray(b) * (kind_ == Kind::zigzag ? 0.024 : 0.011);
    if (kind_ == Kind::big && j % 2 && t < 0.76) lamina(at, b, 0.48 * (1 - t), 0.013);
    if (kind_ == Kind::hepatic)  // hairs
      for (int k = 0; k < 9; k++) {
        const V3 root = last.lerp(at, k / 9.0);
        h_.twig(root, beside(root, k * turn, 0.0018, 0.0009), 0.00011, h_.tips);
      }
    h_.twig(last, at, kind_ == Kind::plume ? 0.0043 - 0.0017 * t : s_.height > 0.4 ? 0.0022 : 0.0011, stalk);
    last = at;
    if (t > (kind_ == Kind::heart ? 0.08 : 0.22) && !is_basal_ && kind_ != Kind::beauty) leavesAt(at, a, side, t, j);
    flowersAt(at, a, side, t, j);
  }
  top(last, a);
}

void Understory::leavesAt(const V3& at, double a, double side, double t, int j) {
  const double b = a + side * 1.29;
  if (kind_ == Kind::plume) {
    // Blades in two rows. They have no stalks, and their bases clasp the stem.
    const double angle = a + side * (1.58 - 0.56 * t), length = 0.15 - 0.028 * t * t * t,
                 width = 0.052 - 0.016 * t * t * t;
    const V3 base = at + ray(angle) * -0.009;
    const Colour colour = h_.leaf * (0.83 + 0.29 * random_());
    draw_.blade(base, up, ray(angle), length, width, 0.068, 0.021, colour,
                {.shape = 0.54, .flare = -0.57, .rows = 16, .cols = 8});
    for (const double offset : {-0.14, 0.0, 0.14})  // ribs
      draw_.blade(base, up, ray(angle + offset), length * 0.91, 0.0011, 0.069, 0.021, colour * 1.38,
                  {.rows = 16, .cols = 2});
  } else if (kind_ == Kind::ladder) {
    if (j % 3 == 0) compound(at, b, false);
  } else if (!is({Kind::gold, Kind::heart, Kind::big}) || t < 0.68) {
    const bool is_bell = kind_ == Kind::bell;
    lamina(is_bell ? at + ray(b) * -0.014 : at, b, 1.34 - 0.47 * t, is_bell ? -0.055 : 0.014,
           kind_ == Kind::water ? 5 : 1);
  }
}

void Understory::flowersAt(const V3& at, double a, double side, double t, int j) {
  const double b = a + side * 1.29;
  if (kind_ == Kind::seal && t > 0.32 && t < 0.89) {
    for (const double sign : {-1.0, 1.0}) {
      const V3 bud = beside(at, b, 0.008 * sign, -0.016);
      h_.twig(at, bud, 0.0008);
      bell(bud, b, 0.019, 0.004);
    }
  } else if (kind_ == Kind::breeches && t > 0.37) {
    const V3 lip = beside(at, b, 0.008, -0.018);
    h_.twig(at, lip, 0.0011);
    for (const double sign : {-1.0, 1.0})
      draw_.tube(lip, beside(lip, a, 0.008 * sign, 0.016), 0.005, 0.002, h_.tips, 7);
    draw_.bead(lip, up, 0.005, 0.005, h_.core);
  } else if (kind_ == Kind::foam && t > 0.55) spray(at, 3, 0.028 * (1.4 - t), 0.012, 0.005, 5);
  else if (is({Kind::blue, Kind::zigzag}) && t > 0.26) spray(at, 10, 0.022, 0.019, 0.005, 6);
  else if (kind_ == Kind::beauty && j == 3) {
    lamina(at, a, 1, 0.043);
    lamina(at, a + PI, 1, 0.035);
  } else if (kind_ == Kind::heart && t > 0.54) {
    const V3 branch = beside(at, j * turn + a, 0.27 * (1.27 - t), 0.105);
    h_.twig(at, branch, 0.0026);
    for (int k = 1; k <= 4; k++) {
      const V3 base = at.lerp(branch, k / 4.0), tip = beside(base, b + k * turn, 0.048, 0.052);
      h_.twig(base, tip, 0.0013);
      lamina(base, b, 0.29, 0.006);
      // Discs turn red with age. The last colour stays for what follows.
      h_.core = Colour(random_() < 0.38 ? "#b34737" : "#ffc12e");
      spray(tip, 5, 0.043, 0.026, 0.012, 13);
    }
  } else if (kind_ == Kind::water && j == s_.nodes - 2) spray(at, 17, 0.035, 0.052, 0.008, 5);
}

// What a stem ends in.
void Understory::top(const V3& at, double a) {
  switch (kind_) {
    case Kind::trout: {
      const V3 hub = beside(at, a, 0.026, -0.021);
      h_.twig(at, hub, 0.0013);
      for (int j = 0; j < 6; j++)
        draw_.blade(hub, up, ray(j * 1.047), 0.021, 0.006, 0.034, -0.024, h_.tips, {.panel = 1});
      return draw_.bead(hub + up * -0.012, -up, 0.004, 0.013, h_.core);
    }
    case Kind::plume: {
      V3 last = at;
      for (int j = 0; j < 9; j++) {
        const V3 hub = beside(last, a, 0.012, 0.011);
        h_.twig(last, hub, 0.0015);
        for (int k = 0; k < 3; k++) {
          const V3 branch = beside(hub, h_.phase + (3 * j + k) * turn, 0.044 - 0.004 * j, 0.021);
          h_.twig(hub, branch, 0.0014, h_.tips);
          spray(branch, 8, 0.021, 0.017, 0.007, 6);
          draw_.bead(hub.lerp(branch, 0.55), up, 0.004, 0.005, h_.tips, 5, 3);
        }
        last = hub;
      }
      return;
    }
    case Kind::bell: return bell(at, a, 0.062, 0.009);
    case Kind::hepatic: return h_.flower(at, beside(up, a, 0.56, 0).normalized(), 0.0105, 7);
    case Kind::beauty: return spray(at, 4, 0.024, 0.016, 0.009, 5);
    case Kind::gold:
    case Kind::big: return spray(at, 15, s_.spread * 0.24, 0.044, 0.012, 11);
    case Kind::ladder: return spray(at, 5, 0.041, 0.032, 0.013, 5);
    default: return;
  }
}

void Understory::draw() {
  crown();
  for (int i = 0; i < h_.count; i++) shoot(i);
}

}  // namespace

void drawUnderstory(Herb& herb) { Understory(herb).draw(); }

}  // namespace treegen
