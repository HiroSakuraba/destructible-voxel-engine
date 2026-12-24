// Cacti and succulents. Ported from nature/arid.js.
#include "nature/forms.hpp"

namespace treegen {

using std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

using Path = Brush::Path;

// --- Cacti ------------------------------------------------------------------

// A cushion with spines.
void addAreole(Brush& b, const V3& at, double a, double r, int spines) {
  const bool is_wool = b.form == "wool";
  const Colour straw(is_wool ? "#eeeadd" : b.form == "fishhook" ? "#9b4422" : "#eed499");
  if (b.close || spines > 3) b.bead(at, r * 0.19, r * 0.16, straw, {.rows = 3, .cols = 4});
  for (int i = 0; i < spines; i++) {
    const double x = i * golden, reach = r * (0.25 + 0.39 * b.rng());
    const V3 tip = at + polar(a) * reach + polar(a + PI / 2) * (r * sin(x) * 0.61) +
                   upward * (r * (is_wool ? -1.8 : cos(x) * 0.9));
    b.stem(at, tip, 0.069 * r, 0.003 * r, b.varied(straw), {.cols = 3});
  }
}

// A flat joint of a prickly pear, and those that grow from its rim.
void addPad(Brush& b, const V3& at, double a, double tilt, double size, int depth) {
  const bool is_woody = b.form == "galapageia", has_flowers = b.form == "beavertail", is_ears = b.form == "ears";
  const V3 axis = polar(a, sin(tilt), cos(tilt)), side = polar(a, cos(tilt), -sin(tilt)), face = polar(a + PI / 2);
  const double radius = b.width * size, h = (has_flowers ? 0.29 : 0.245) * size;
  const Colour c = b.varied(b.base);
  const V3 centre = at + axis * (h * 0.82);
  const auto surface = [&](double t, double u) {
    const double z = sin(t), r = radius * cos(t) * (1 + 0.17 * z);
    return centre + axis * (h * z) + side * (r * cos(u)) + face * (r * 0.235 * sin(u));
  };
  b.patch(b.close ? 20 : 12, b.close ? 28 : 16, 0, [&](double u, double t) -> Brush::Dot {
    return {surface((t - 0.5) * 3.135, u * tau), c * (0.74 + 0.42 * t)};
  }, true);
  for (int j = -3; j <= 3; j++)
    for (int k = 0; k < 10; k++)
      b.bead(surface(j * 0.318, (k + 0.5 * (j & 1)) * tau / 10), radius * (is_ears ? 0.05 : 0.028), radius * 0.038,
             is_ears ? b.accent : Colour("#eed499"), {.rows = 3, .cols = 4});
  if (depth) {
    for (const int sign : {-1, 1}) {
      if (depth == 1 && b.rng() < 0.3) continue;
      const V3 foot = surface(0.91 + b.rng() * 0.2, sign == 1 ? 0 : PI);
      const double facing = a + b.random() * 0.58, lean = tilt * 0.49 + sign * (0.36 + 0.34 * b.rng());
      addPad(b, foot, facing, lean, size * 0.79, depth - 1);
    }
  } else if (is_woody) {
    if (b.rng() < 0.38)
      b.bloom(surface(1.49, 0), radius * 0.384, b.accent, 9, 1, 0.617, {.axis = axis, .is_small = true});
  } else if (has_flowers) {
    b.bloom(surface(1.48, 0), radius * 0.7, b.accent, 10, 2, 0.53, {.axis = axis});
  } else if (!is_ears && b.rng() > 0.33) {
    b.bead(surface(1.48, 0), radius * 0.26, radius * 0.43, b.accent, {.axis = axis});
  }
}

void pricklyPear(Brush& b) {
  if (b.form != "galapageia") {
    const bool is_ears = b.form == "ears";
    for (int i = 0; i < (is_ears ? 1 : 3); i++)
      addPad(b, {}, b.phase + i * golden, i ? 0.76 : 0.05, 1 - i * 0.11, b.form == "beavertail" ? 1 : 2);
    return;
  }
  const Colour bark("#76513b");
  const auto trunk = [&](double t) { return polar(b.phase, 0.051 * sin(4 * t), 1.26 * t); };
  b.sweep(trunk, [](double t) { return 0.162 - 0.067 * t; }, bark,
          {.rows = 17, .cols = 23, .paint = [](double t, double a, const Colour& c, const V3&) {
             return c * (0.764 + 0.216 * sin(19 * a + 1.75 * sin(t * 9)) + 0.183 * cos(31 * t + 3 * a));
           }});
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, t = (i + 0.5) / b.count;
    const V3 at = trunk(0.631 + 0.369 * t), tip = at + polar(a, 0.353 * (1 - t), 0.194);
    b.stem(at, tip, 0.081, 0.059, bark);
    addPad(b, tip, a, 0.946 - 0.874 * t, 0.963, 2);
  }
}

// The red bristled cephalium sits above the last green ribs.
void addCephalium(Brush& b) {
  const double w = b.width;
  b.patch(9, 24, 3, [&](double u, double t) -> Brush::Dot {
    const double radius = w * 0.508 * pow(max(0.004, sin(t * PI)), 0.69);
    return {V3{0, 0.984, 0} + polar(tau * u, radius, 0.286 * t - 0.108), b.accent * (0.54 + 0.46 * t)};
  }, true);
  for (int i = 0; i < 168; i++) {
    const double r = sqrt(i / 168.0);
    const V3 at = polar(b.phase + i * golden, r * w * 0.464, 1 + 0.141 * sqrt(1 - r * r));
    const V3 tip = at + upward * (0.028 + 0.017 * b.rng());
    b.stem(at, tip, 0.011, 0.004, b.varied(b.accent), {.rows = 2, .cols = 3});
  }
}

// One ribbed ball, with whatever flowers on its top.
void barrelCactus(Brush& b) {
  const bool is_globe = b.form == "globose";
  const int ribs = b.count;
  const double w = b.width;
  const auto surface = [&](double u, double t) {
    return polar(u * tau + 0.26 * t, w * (0.92 + 0.08 * cos(ribs * u * tau)) * pow(max(0.013, sin(PI * t)), 0.68),
                 0.5 - 0.5 * cos(t * PI));
  };
  b.patch(b.close ? 32 : 21, ribs * (b.close ? 6 : 4), 0, [&](double u, double t) -> Brush::Dot {
    return {surface(u, t), b.base * (0.73 + 0.16 * cos(ribs * u * tau) + 0.35 * t)};
  }, true);
  for (int k = 0; k < ribs; k++)
    for (int j = 2; j <= 12; j++) {
      const double t = (j + 0.35 * (k % 2)) / 14, u = double(k) / ribs;
      addAreole(b, surface(u, t), u * tau + 0.26 * t, 0.11 * w, b.close ? 6 : 3);
    }
  if (b.form == "melocactus") return addCephalium(b);
  const int flowers = is_globe ? 2 : b.form == "fishhook" ? 6 : 0;
  for (int i = 0; i < flowers; i++) {
    const double a = i * golden + b.phase;
    const V3 from = polar(a, 0.4 * w, 0.96), tip = from + polar(a) * (w * 0.36) + upward * (is_globe ? 0.37 : 0.031);
    b.stem(from, tip, 0.044, 0.032, b.base);
    b.bloom(tip, w * (is_globe ? 0.66 : 0.24), b.accent, 12, 2, 0.59);
  }
  for (int k = 0; !flowers && k < 34; k++)
    b.bead(polar(k * golden, 0.12 * sqrt(k / 34.0), 0.982), 0.029, 0.029, b.varied(b.accent), {.rows = 3, .cols = 5});
}

// The ribbed column that all tall cacti are made of.
void addColumn(Brush& b, const Path& path, double r, int areoles, bool is_main = false) {
  const std::string_view f = b.form;
  const bool is_lava = f == "nesioticus", is_jointed = f == "thouarsii", is_wool = f == "wool";
  const bool is_deep = f == "mandacaru" || f == "pachycladus";
  const int ribs = f == "pachycladus" ? 9 : f == "mandacaru" || f == "cereus" ? 7 : f == "finger" ? 9 : 14;
  const Colour c = b.varied(is_lava ? b.base.lerp(b.accent, is_main ? 0.861 : 0.159) : b.base);
  const auto radius = [&](double t) {
    return r * (is_jointed ? 0.907 - 0.172 * cos(8 * PI * t) : 0.91 + 0.09 * sin(PI * t)) *
           sqrt(max(0.0003, 1 - square(clamp((t - 0.903) / 0.097))));
  };
  // Pack several rings onto the rounded crown rather than forming a cone.
  const auto packed = [](double t) { return t < 0.8 ? t * 0.903 / 0.8 : 0.903 + 0.097 * sin((t - 0.8) * PI * 2.5); };
  SweepStyle skin{.rows = b.close ? 46 : 29, .cols = ribs * (b.close ? 4 : 3)};
  skin.sculpt = [=](const V3& at, const V3& centre, double, double a) {
    return centre.lerp(at, (is_deep ? 0.86 : 0.938) + (is_deep ? 0.143 : 0.073) * cos(ribs * a));
  };
  skin.paint = [=](double t, double a, const Colour& tone, const V3&) {
    return tone * (0.81 + 0.24 * t + 0.15 * cos(ribs * a));
  };
  b.sweep([&](double t) { return path(packed(t)); }, [&](double t) { return radius(packed(t)); }, c, skin);
  const bool is_spiny = is_lava || is_jointed || is_wool || f == "finger" || f == "torch" || b.close;
  for (int j = 1; is_spiny && j < areoles; j++)
    for (int k = 0; k < ribs; k++) {
      const double t = (j + 0.4 * (k % 2)) / areoles, a = tau * k / ribs;
      addAreole(b, path(t) + polar(a) * radius(t), a, r * (is_wool ? 0.44 : 0.195), is_wool ? 4 : b.close ? 2 : 1);
    }
  for (int i = 0; (f == "torch" || f == "cereus") && i < 3; i++) {
    const double a = b.phase + i * golden;
    b.bead(path(0.84 + b.rng() * 0.1) + polar(a) * r, 0.38 * r, 0.8 * r, b.accent, {.axis = polar(a, 0.8, 0.6)});
  }
  for (int i = 0; f == "saguaro" && is_main && i < 3; i++)
    b.bloom(polar(i * golden, b.width * 0.36, 0.995), b.width * 0.38, b.accent, 7, 1, 0.52, {.is_small = true});
}

void lavaCactus(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, u = double(i) / b.count, reach = 0.089 + 0.608 * u;
    const double rise = (1 - 0.778 * u) * (0.83 + 0.144 * b.random());
    addColumn(b, [&](double t) { return polar(a, reach * (0.27 + 0.73 * t), rise * pow(t, 1.36)); },
              b.width * (1 + 0.169 * b.random()), 10, u < 0.418);
  }
}

// A trunk whose arms leave it sideways and turn upwards, some of them with an arm of their own.
void jointedCactus(Brush& b) {
  const double w = b.width;
  const auto main = [&](double t) { return polar(b.phase, 0.024 * sin(4 * t), t); };
  addColumn(b, main, w, 19, true);
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, t = 0.183 + 0.444 * i / b.count, h = (0.98 - t) * (0.651 + 0.214 * b.rng());
    const auto arm = [&](double s) { return main(t) + polar(a, 0.194 * (1 - pow(1 - s, 2.74)), h * s); };
    addColumn(b, arm, w * 0.712, 12);
    if (i % 2) continue;
    const V3 joint = arm(0.484);
    addColumn(
        b, [&](double s) { return joint + polar(a + 1.19, 0.099 * (1 - pow(1 - s, 3)), h * s * 0.446); }, w * 0.544, 8);
    b.bead(arm(0.814) + polar(a, w * 0.701), w * 0.272, w * 0.48, b.accent);
  }
}

// The same for the cacti of Brazil, which carry large fruit or flowers.
void branchedCactus(Brush& b) {
  const bool is_blue = b.form == "pachycladus";
  const double w = b.width;
  const auto main = [](double t) { return V3{0.018 * sin(4 * t), t, 0}; };
  addColumn(b, main, w, 22, true);
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, start = 0.13 + 0.49 * i / b.count;
    const double reach = (is_blue ? 0.372 : 0.184) * (0.72 + 0.42 * b.rng());
    const double rise = (0.98 - start) * (0.53 + 0.45 * b.rng());
    const auto arm = [&](double t) {
      return main(start) + polar(a, reach * (1 - pow(1 - t, is_blue ? 2.6 : 4)), rise * pow(t, 1.46));
    };
    addColumn(b, arm, w * 0.74, 13);
    if (is_blue && i % 2 == 0) {
      const V3 joint = arm(0.48);
      addColumn(
          b, [&](double t) { return joint + polar(a + 0.96, 0.13 * (1 - pow(1 - t, 3)), rise * t * 0.42); }, w * 0.53,
          8);
    }
    if (i % 3) continue;
    if (is_blue) b.bead(arm(0.894) + polar(a, w * 0.71), w * 0.421, w * 0.61, b.accent);
    else b.bloom(arm(0.951) + polar(a, w * 0.59), w * 0.918, b.accent, 12, 2, 0.46, {.axis = polar(a, 0.8, 0.6)});
  }
}

void saguaro(Brush& b) {
  addColumn(b, [](double t) { return V3{0.013 * sin(5 * t), t, 0}; }, b.width, 28, true);
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, height = 0.26 + i * 0.105 + 0.04 * b.random(),
                 span = 0.156 + 0.089 * b.rng();
    const double length = (0.87 - height) * (0.69 + 0.35 * b.rng());
    addColumn(b, [&](double t) {
      return polar(a, span * (1 - pow(1 - t, 5)) + 0.013 * sin(5 * t) + 0.034 * t, height + length * pow(t, 1.7));
    }, b.width * (0.57 + 0.23 * b.rng()), 12);
  }
}

void cactus(Brush& b) {
  const std::string_view f = b.form;
  if (isOneOf(f, {"pear", "ears", "beavertail", "galapageia"})) return pricklyPear(b);
  if (isOneOf(f, {"barrel", "fishhook", "globose", "melocactus"})) return barrelCactus(b);
  if (f == "nesioticus") return lavaCactus(b);
  if (f == "thouarsii") return jointedCactus(b);
  if (f == "mandacaru" || f == "pachycladus") return branchedCactus(b);
  if (f == "saguaro") return saguaro(b);
  const double crowd = b.width * sqrt(double(b.count)) * 0.91;
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, r = sqrt(double(i) / b.count),
                 h = i ? 0.99 - r * 0.24 + b.random() * 0.188 : 1;
    addColumn(
        b, [&](double t) { return polar(a, r * (crowd + t * (f == "pipe" ? 0.275 : 0.128)) + 0.026 * t * t, h * t); },
        b.width * (1 + 0.17 * b.random()), f == "wool" ? 17 : 10, !i);
  }
}

// --- Succulents -------------------------------------------------------------

// Euphorbia caducifolia. Stems fork outwards at a joint and turn back towards the vertical.
void addThorArm(Brush& b, const V3& at, double a, double height, double reach, double w, int forks) {
  const V3 side = polar(a + PI / 2);
  const double bend = b.random() * 0.039;
  const auto path = [&](double t) {
    return at + polar(a, reach * (1 - pow(1 - t, 3)), height * t) + side * (bend * sin(5 * t) * t);
  };
  const int length = 4 + int(rounded(13 * height));
  const Colour tone = b.varied(b.base.lerp(b.accent, 0.08 + 0.25 * b.rng()));
  SweepStyle skin{.rows = b.close ? length * 3 : length, .cols = b.close ? 20 : 10};
  skin.sculpt = [](const V3& point, const V3& centre, double, double angle) {
    return point.lerp(centre, -0.16 * cos(5 * angle));
  };
  skin.paint = [&](double t, double angle, const Colour& c, const V3&) {
    return c.lerp(b.accent, pow(t, 5) * 0.47) * (0.79 + 0.22 * t + 0.19 * cos(5 * angle));
  };
  b.sweep(path, [&](double t) { return w * (1 - 0.19 * t) * (1 - 0.11 * cos(t * PI * length)); }, tone, skin);
  b.bead(path(1), w * 0.84, w * 0.81, tone.lerp(b.accent, 0.47), {.rows = 4, .cols = 10, .tile = 0});
  for (int k = 1; b.close && k < length; k++) {  // pairs of short spines
    const V3 ray = polar(a + k * tau / 5), joint = path(double(k) / length) + ray * (w * 0.73);
    for (const int sign : {-1, 1})
      b.stem(joint, joint + ray * (w * 0.62) + upward * (sign * w * 0.28), w * 0.068, w * 0.004, b.accent, {.cols = 3});
  }
  for (int j = 0; j < forks; j++) {
    const double t = 0.26 + 0.41 * (j + b.rng()) / forks;
    const double dir = a + (j % 2 ? -1 : 1) * (0.87 + b.rng()), h = height * (1 - t) * (0.62 + b.rng() * 0.43);
    addThorArm(b, path(t), dir, h, 0.074 + b.rng() * 0.095, w * 0.79, 0);
  }
}

void thor(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i + b.random() * 0.18, u = sqrt(double(i) / b.count);
    const double height = 0.99 - 0.35 * u * u + b.random() * 0.13, reach = u * (0.21 + 0.18 * b.rng());
    addThorArm(b, polar(a, u * 0.24), a, height, reach, b.width * (0.94 + 0.17 * b.random()), 2 + i % 2);
  }
}

// Strings that hang over the rim of a pot.
void trailingBeads(Brush& b) {
  const bool is_pearls = b.form == "pearls";
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, l = i ? 0.54 + 0.46 * b.rng() : 1, beads = l * (is_pearls ? 18 : 61);
    const auto path = [&](double t) {
      return polar(a, 0.045 + 0.22 * sqrt(t) + 0.06 * sin(t * 6 + i) * t, 1 - l * t + 0.066 * sin(2 * PI * t));
    };
    b.sweep(path, 0.006, b.base, {.rows = 14, .cols = 5});
    for (int k = 0; k < beads; k++) {
      const V3 dir = polar(k * golden, 0.8, -0.6);
      b.bead(path(k / beads) + dir * (b.width * 0.79), b.width * 0.83, b.width * (is_pearls ? 0.92 : 1.68),
             b.varied(b.base.lerp(b.accent, b.rng() * 0.44)),
             {.axis = dir, .rows = b.close ? 6 : 4, .cols = b.close ? 9 : 5});
    }
  }
}

// Pairs of flat topped leaves that look like pebbles.
void livingStones(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden;
    const V3 at = polar(a, sqrt(double(i)) * 0.545, 0.28 + b.rng() * 0.056), across = polar(a);
    for (const int side : {-1, 1}) {
      const V3 core = at + across * (side * b.width * 0.69);
      SweepStyle skin{.rows = 18, .cols = 15};
      skin.sculpt = [&](const V3& p, const V3& centre, double, double) {
        return p + across * (-0.36 * (p - centre).dot(across));
      };
      skin.paint = [](double t, double x, const Colour& c, const V3&) {
        return c * (0.7 + 0.43 * t + 0.13 * cos(7 * x + 9 * t));
      };
      b.sweep([&](double t) { return core + upward * (t * 0.51); },
              [&](double t) { return b.width * (1 + 0.163 * sin(PI * t)) * sqrt(1 - 0.999 * pow(t, 38)); },
              b.varied(b.base), skin);
    }
    if (i == 0) b.bloom(at + upward * 0.51, 0.306, b.accent, 19, 2, 0.21);
  }
}

void addJadeBranch(Brush& b, const V3& at, double a, double h, double r, int depth) {
  const V3 tip = at + polar(a) * (h * 0.52) + upward * h;
  b.stem(at, tip, r, r * 0.56, Colour("#837858"));
  for (int j = 0; depth && j < 3; j++)
    addJadeBranch(b, at.lerp(tip, 0.6 + 0.2 * j), a + golden * j + 0.39, h * (0.62 + 0.27 * b.rng()), r * 0.57,
                  depth - 1);
  for (int i = 0; depth < 2 && i < 9; i++) {
    const V3 axis = polar(a + i * 1.62, 0.8, 0.6);
    b.bead(at.lerp(tip, 0.4 + 0.6 * i / 8) + axis * 0.046, b.width, 0.079,
           b.varied(b.base.lerp(b.accent, 0.13 * b.rng())), {.axis = axis, .depth = 0.49});
  }
}

// Agaves, aloes, houseleeks and the like: thick leaves in rosettes.
void addRosette(Brush& b, int j, const V3& at, double size) {
  const std::string_view f = b.form;
  const bool is_long = isOneOf(f, {"agave", "aloe", "blueAgave"}),
             is_wide = isOneOf(f, {"chicks", "aeonium", "echeveria"});
  for (int i = 0; i < b.count; i++) {
    const double t = double(i) / b.count, a = b.phase + i * golden + j;
    const double l = size * (1 - 0.48 * t * t * t) * (0.94 + b.rng() * 0.12);
    const double h = l * (0.09 + 1.23 * t + 0.055 * b.random()), r = l * (1 - t * 0.87);
    const Colour c = b.varied(b.base);
    const V3 out = polar(a), side = polar(a + PI / 2);
    const auto mid = [&](double u) {
      return at + out * (r * (u + 0.06 * sin(u * PI))) +
             upward * (h * u + (is_long ? 0.147 : -0.066) * l * sin(PI * u));
    };
    const auto width = [&](double u) {
      return size * b.width * (0.012 + (is_wide ? pow(max(0.0, sin(PI * u)), 0.54) * (0.65 + u)
                                                : (0.7 + 0.48 * sin(u * PI)) * pow(1 - u, 0.52)));
    };
    b.patch(b.close ? 16 : 10, b.close ? 12 : 8, 1, [&](double x, double u) -> Brush::Dot {
      const double q = cos(x * tau), y = sin(x * tau), w = width(u);
      const double amount = f == "aeonium" ? 0.63 * pow(t, 5)
                            : f == "zebra" ? 0.81 * pow(max(0.0, cos(53 * u + 5 * q)), 6)
                            : is_wide      ? clamp(pow(u, 5) + 0.39 * pow(q, 8))
                                           : 0.25 * u;
      return {mid(u) + side * (w * q) + upward * (w * (0.27 * q * q + 0.27 * y)) + out * (-w * 0.27 * y * t),
              c.lerp(b.accent, amount) * (0.62 + 0.49 * u + 0.12 * y)};
    }, true);
    for (int k = 1; is_long && b.close && k < 11; k++)
      for (const int sign : {-1, 1}) {
        const V3 from = mid(k / 12.0) + side * (width(k / 12.0) * sign);
        b.stem(from, from + side * (sign * b.width * 0.15) + out * 0.023, 0.005, 0.0003, Colour("#d6c791"),
               {.cols = 3});
      }
  }
}

void succulent(Brush& b) {
  const std::string_view f = b.form;
  if (f == "thor") return thor(b);
  if (f == "pearls" || f == "sedum") return trailingBeads(b);
  if (f == "lithops") return livingStones(b);
  if (f == "jade") return addJadeBranch(b, {}, b.phase, 0.41, 0.056, 3);
  const bool is_aeonium = f == "aeonium";
  for (int j = 0; j < (is_aeonium ? 5 : f == "chicks" ? 6 : 1); j++) {
    const V3 at = is_aeonium ? polar(j * golden, 0.32 * sqrt(double(j)), 0.76 - 0.084 * j)
                             : polar(j * golden, j ? 0.72 + 0.08 * b.rng() : 0);
    if (is_aeonium) b.stem({}, at, 0.043, 0.024, Colour("#906141"));
    addRosette(b, j, at, is_aeonium ? 0.53 : j ? 0.45 : 1);
  }
  if (f != "aloe") return;
  b.stem({}, upward * 1.44, 0.014, 0.008, b.base);
  for (int k = 0; k < 34; k++)
    b.bead(polar(k * golden, 0.037, 1 + k * 0.013), 0.021, 0.075, b.varied(b.accent),
           {.axis = polar(k * golden, 0.6, 0.8), .cols = 6});
}

}  // namespace

Form aridForm(const Row& nature) {
  return nature.is("kind", "cactus") ? cactus : nature.is("kind", "succulent") ? succulent : nullptr;
}

}  // namespace treegen
