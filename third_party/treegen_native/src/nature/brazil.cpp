// Plants of Brazil: giant water lilies, bromeliads, begonias and those of the savanna. Ported from nature/brazil.js.
#include "nature/forms.hpp"

namespace treegen {

using std::cos, std::pow, std::sin, std::sqrt;

namespace {

// Each floating leaf has a sector of its own. Its last two rings turn upwards and back in, so that the rim also
// reads on a coarse grid.
void giantLily(Brush& b) {
  const Colour wall("#854334");
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * tau / b.count, r = b.width * (0.76 + 0.23 * b.rng());
    const double reach = b.width * (1.73 + 0.25 * b.rng());
    const V3 centre = polar(a, reach, 0.012 * b.rng());
    const Colour c = b.varied(b.base);
    b.patch(b.close ? 24 : 12, b.close ? 60 : 36, 1, [&](double u, double t) -> Brush::Dot {
      const double theta = tau * u + a, edge = clamp((t - 5.0 / 6) * 6);
      const double radius = r * (0.004 + 0.996 * clamp(t * 6 / 5) - 0.018 * edge * edge * edge);
      return {
          centre + polar(theta) * radius + upward * (r * (0.038 * t * t + 0.153 * edge + 0.01 * sin(theta * 9) * t)),
          c.lerp(wall, edge * 0.76) * (0.86 + 0.22 * t + 0.083 * cos(18 * (theta - a)))};
    }, true);
  }
  const V3 flower = upward * 0.077;
  b.stem({}, flower, 0.016, 0.011, b.base);
  b.bloom(flower, 0.277, b.accent, 17, 4, 0.66, {.point = 0.81});
  b.bead(flower + upward * 0.1, 0.044, 0.041, Colour("#f6ba61"));
}

// Arrow shaped leaves, whose two basal lobes extend behind the petiole.
void riverbank(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden;
    const V3 foot = polar(a, 0.28 * sqrt(double(i) / b.count)), top = foot + polar(a, 0.14, 0.52 + 0.3 * b.rng());
    b.stem(foot, top, 0.017, 0.012, b.base);
    for (int j = 0; j < 5; j++) {
      const double d = a + j * golden;
      const V3 from = top + upward * (-0.053 * j), petiole = from + polar(d, 0.127, 0.257 - 0.047 * j);
      b.stem(from, petiole, 0.007, 0.004, b.base.lerp(b.accent, 0.24));
      const LeafStyle lobe{.fold = 0.23, .twist = 0.21 * b.random()};
      LeafStyle leaf = lobe;
      leaf.flare = -0.72;
      leaf.power = 0.88;
      b.blade(petiole, d, 0.292, 0.116 - 0.056 * j, b.width, b.base, leaf);
      for (const int side : {-1, 1}) b.blade(petiole, d + side * 2.48, 0.128, -0.059, 0.52 * b.width, b.base, lobe);
    }
  }
}

void spiralGinger(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, l = 0.61 + 0.32 * b.rng();
    const V3 foot = polar(a, 0.211 * sqrt(double(i) / b.count));
    const auto node = [&](double t) { return foot + polar(a, 0.19 * t, l * t) + polar(a + 7 * t, 0.033); };
    for (int j = 0; j < 14; j++) {
      const V3 at = node(j / 14.0);
      b.stem(at, node((j + 1) / 14.0), 0.011, 0.011, b.base);
      if (j > 2)
        b.blade(at, a + j * 0.99, 0.245, 0.072 - j * 0.009, b.width, b.base,
                {.arch = 0.054, .twist = 0.26 * b.random(), .power = 0.67});
    }
    if (i % 3 == 2) continue;
    for (int j = 0; j < 20; j++) {
      const double r = 0.029 - 0.018 * pow(j / 20.0, 3);
      b.blade(node(1) + upward * (0.005 * j), a + j * golden, r, 0.038, 0.78 * r, b.accent,
              {.arch = 0, .fold = 0.52, .curve = 0.005});
    }
  }
}

// Leaves like oars, and above every fourth a zigzag of boat shaped bracts.
void heliconia(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden;
    const V3 foot = polar(a, 0.108 * sqrt(double(i) / b.count)), at = foot + polar(a, 0.16, 0.34 + 0.16 * b.rng());
    b.stem(foot, at, 0.011, 0.007, b.base);
    const double length = 0.21 + 0.18 * b.rng(), rise = 0.24 + 0.23 * b.random();
    b.blade(at, a, length, rise, b.width, b.base,
            {.arch = 0.109, .twist = 0.42 * b.random(), .power = 0.43, .ripple = 0.086});
    if (i % 4) continue;
    const V3 tip{at.x, 0.87 + 0.136 * b.random(), at.z};
    b.stem(at, tip, 0.009, 0.005, b.base);
    for (int j = 0; j < 7; j++)
      b.blade(tip + upward * (-0.043 * j), a + j * PI, 0.048 + 0.015 * j, 0.075, 0.036, b.accent,
              {.arch = -0.018, .fold = 0.79, .flare = -0.66, .paint = [&](double t, double x, const Colour& c) {
                 return t > 0.88 ? c.lerp(b.base, 0.77) : c * (1 + 0.22 * x);
               }});
  }
}

void bromeliad(Brush& b) {
  const bool is_blushing = b.form == "carolinae", is_giant = b.form == "imperialis", is_flat = b.form == "carinata";
  const Colour gold("#f9c642");
  const double scale = is_blushing ? 1.5 : is_giant ? 0.78 : 1;
  for (int i = 0; i < b.count; i++) {
    const double t = double(i) / b.count, a = i * golden + b.phase;
    const double rise = scale * (0.05 + 0.41 * t + 0.051 * b.random());
    const double length = scale * (0.642 - 0.528 * t + 0.043 * b.random());
    const Colour c = b.base.lerp(b.accent, is_blushing ? clamp(4.6 * (t - 0.56)) : is_giant ? 0.34 * t : 0.117 * t);
    b.blade(polar(a, 0.056 * (1 - t), 0.102 * t), a, length, rise, b.width, c,
            {.arch = 0.32 * length, .fold = 0.391, .twist = 0.273 * b.random(), .power = 0.29, .flare = -0.25,
             .paint = [](double s, double x, const Colour& tint) {
               return tint * (0.97 + 0.062 * cos(13 * x) + 0.17 * (1 - s));
             }});
  }
  if (is_blushing) return;
  const V3 end = upward * (is_flat ? 0.76 : 1);
  b.stem({}, end, is_giant ? 0.026 : 0.014, 0.006, b.accent);
  for (int i = 0; is_flat && i < 11; i++)
    b.blade(end + upward * (-0.036 * i), b.phase + i * PI, 0.047 + 0.009 * i, 0.132 - 0.004 * i, 0.051, b.accent,
            {.arch = -0.028, .fold = 0.652, .power = 0.68,
             .paint = [&](double t, double, const Colour& c) { return c.lerp(gold, clamp(2.4 * t - 1.54)); }});
  if (is_flat) return;
  for (int i = 0; i < (is_giant ? 21 : 14); i++) {
    const double d = b.phase + i * golden;
    const V3 foot = end + upward * (-0.025 * i);
    const V3 tip =
        foot + polar(d, 0.064 + i * (is_giant ? 0.004 : 0.018), is_giant ? 0.117 : 0.11 + 0.092 * b.random());
    b.stem(foot, tip, is_giant ? 0.01 : 0.005, 0.003, b.accent);
    b.blade(foot, d, 0.055, 0.096, is_giant ? 0.039 : 0.02, b.accent, {.fold = 0.6});
    for (int j = 0; j < 10; j++) {
      const V3 node = foot.lerp(tip, 0.13 + j * 0.096);
      if (is_giant) b.blade(node, d + j * PI, 0.059, 0.061, 0.012, gold, {.fold = 0.332, .twist = 0.5});
      else b.bead(node, 0.009, 0.018, b.rng() < 0.76 ? b.accent : gold, {.rows = 4, .cols = 6});
    }
  }
}

// Lopsided leaves with pale dots, and clusters of small flowers.
void begonia(Brush& b) {
  const Colour dot("#dddccb");
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden;
    const V3 foot = polar(a, 0.11), top = foot + polar(a, 0.15, 0.52 + 0.48 * b.rng());
    b.stem(foot, top, 0.01, 0.005, b.base * 0.68);
    for (int j = 0; j < 8; j++) {
      const double d = a + (j % 2 ? 1 : -1) * 1.07 + 0.29 * b.random();
      const V3 node = foot.lerp(top, 0.19 + j * 0.111), at = node + polar(d, 0.083, 0.04);
      b.stem(node, at, 0.004, 0.003, b.base);
      b.blade(at, d, 0.24, -0.114 + 0.061 * b.random(), b.width, b.base,
              {.rows = b.close ? 34 : 24, .cols = b.close ? 18 : 12, .arch = 0.058, .fold = 0.29, .curve = 0.058,
               .twist = 0.21, .flare = -0.739, .edge = [](double, double x) { return 1 + 0.45 * x; },
               .paint = [&](double t, double x, const Colour& c) {
                 const double u = x * 2.1 + 0.34 * sin(t * 19), v = t * 6.21 + 0.266 * cos(x * 9);
                 return c.lerp(dot, clamp(1.3 - 27 * (square(u - rounded(u)) + square(v - rounded(v)))));
               }});
      if (j != 4 && j != 7) continue;
      const V3 cluster = node + polar(d - 0.84, 0.133, -0.118);
      b.stem(node, cluster, 0.004, 0.002, b.accent);
      for (int k = 0; k < 7; k++) {
        const V3 flower = cluster + polar(golden * k, 0.048, -0.045 * b.rng());
        b.stem(cluster, flower, 0.002, 0.001, b.accent);
        b.bloom(flower, 0.031, b.accent, 4, 1, 0.22, {.axis = polar(golden * k, 0.8, -0.6), .is_small = true});
      }
    }
  }
}

// A rosette with five bells, whose mouths have five lobes.
void gloxinia(Brush& b) {
  for (int i = 0; i < b.count; i++)
    b.blade({}, b.phase + i * golden, 0.51 - 0.026 * i, 0.086 + 0.032 * i, b.width, b.base,
            {.arch = 0.128, .fold = 0.19, .edge = [](double t, double) { return 1 + 0.024 * cos(35 * t); }});
  for (int j = 0; j < 5; j++) {
    const double a = b.phase + j * golden;
    const V3 foot = polar(a, 0.099, 0.311 + 0.128 * b.random());
    b.stem({}, foot, 0.012, 0.007, b.base);
    const V3 axis = polar(a, 0.8, 0.6), side = polar(a + PI / 2), other = side.cross(axis);
    b.patch(12, 30, 2, [&](double u, double t) -> Brush::Dot {
      const double angle = tau * u, scallop = cos(5 * angle);
      const double radius = 0.022 + 0.061 * t + 0.091 * pow(t, 5) * (1 + 0.12 * scallop);
      return {foot + axis * (0.211 * t + 0.021 * pow(t, 4) * scallop) + side * (radius * cos(angle)) +
                  other * (radius * sin(angle)),
              Colour("#ffddf5").lerp(b.accent, clamp((t - 0.29) * 2.2))};
    }, true);
  }
}

// Plants of the savanna: several fans with a star each, a ball of scapes on a stalk, or a tuft of golden ones.
void campo(Brush& b) {
  const bool is_golden = b.form == "syngonanthus", is_star = b.form == "vellozia";
  for (int i = 0; i < (is_star ? b.count : 1); i++) {
    const double d = b.phase + golden * i, l = is_star ? 0.38 : is_golden ? 0.246 : 0.337;
    const V3 top = is_star ? polar(d, 0.25, 0.19 + 0.321 * b.rng()) : V3{};
    if (is_star) b.stem(polar(d, 0.113), top, 0.038, 0.033, Colour("#675039"));
    for (int j = 0; j < (is_star ? 18 : 35); j++) {
      const double t = b.rng();
      b.blade(top, d + j * golden, l * (1 - t * 0.67), l * (t + 0.12), b.width, b.base,
              {.arch = l * 0.19, .fold = 0.43, .power = 0.53});
    }
    if (!is_star) continue;
    const V3 at = top + polar(d, 0.084, 0.391);
    b.stem(top, at, 0.009, 0.006, b.base);
    b.bloom(at, 0.132, b.accent, 6, 1, 0.2, {.axis = polar(d, 0.6, 0.8), .point = 0.931});
  }
  if (is_star) return;
  const V3 from = upward * (is_golden ? 0 : 0.524);
  if (!is_golden) b.stem({}, from, 0.019, 0.014, b.base);
  for (int i = 0; i < b.count; i++) {
    const double y = 1 - (is_golden ? 0.169 : 1.47) * (i + 0.23) / b.count;
    const V3 dir = polar(b.phase + i * golden, sqrt(1 - y * y), y);
    const V3 tip = from + dir * (is_golden ? 0.839 + 0.148 * b.random() : 0.472 + 0.039 * b.random());
    b.stem(from, tip, is_golden ? 0.0041 : 0.0028, 0.002, Colour(is_golden ? "#d39b3e" : "#b6a462"), {.cols = 4});
    b.bead(tip, 0.016, is_golden ? 0.021 : 0.014, b.accent, {.axis = dir, .rows = 5, .cols = 7});
  }
}

// Spiny rosettes of the dry north east.
void dryRosette(Brush& b) {
  const bool is_banded = b.form == "variegata";
  const V3 top = upward * (is_banded ? 0.84 : 0.646);
  for (int i = 0; i < b.count; i++) {
    const double t = double(i) / b.count, rise = 0.045 + 0.46 * t + 0.087 * b.random();
    LeafStyle leaf{.arch = 0.273 - 0.15 * t, .fold = 0.461, .twist = 0.31 * b.random(), .power = 0.457};
    leaf.edge = [](double u, double) { return 1 + 0.115 * sin(51 * u); };
    if (is_banded)
      leaf.paint = [](double u, double x, const Colour& c) { return c * (1 + 0.438 * sin(47 * u + 1.6 * x)); };
    b.blade({}, b.phase + i * golden, (is_banded ? 0.94 : 0.783) * (0.97 - 0.79 * t), rise, b.width,
            is_banded ? b.base : b.base.lerp(b.accent, clamp((t - 0.57) * 3)), leaf);
  }
  b.stem({}, top, 0.018, 0.009, b.accent);
  for (int i = 0; i < 27; i++) {
    const V3 tip = b.blade(top + upward * (-0.009 * i), b.phase + golden * i, is_banded ? 0.126 : 0.062, 0.081, b.width,
                           b.accent, {.arch = 0.002, .fold = 0.642});
    b.bead(tip, 0.015, 0.024, is_banded ? b.accent : Colour("#6b3249"), {.rows = 4, .cols = 6});
  }
}

// Flowers along the upper end of a stalk: in whorls of three, in a dense spike, or hanging in beads.
void addWetlandFlowers(Brush& b, const V3& tip, double d) {
  if (b.form == "sagittaria") {
    for (int j = 0; j < 9; j++) {
      const double a = d + j * golden;
      const V3 at = tip - upward * (j / 3 * 0.09), end = at + polar(a, 0.081, 0.033);
      b.stem(at, end, 0.003, 0.002, b.base);
      b.bloom(end, 0.061, b.accent, 3, 1, 0.21, {.axis = polar(a, 0.8, 0.6), .point = 0.39});
    }
  } else if (b.form == "pontederia") {
    for (int j = 0; j < 49; j++) {
      const double a = d + j * golden, taper = 0.51 + 0.489 * sin(PI * (j + 0.19) / 54);
      const V3 at = tip + upward * (-0.0049 * j), end = at + polar(a, 0.023 * taper, 0.014);
      b.stem(at, end, 0.006, 0.004, b.accent, {.cols = 4});
      b.bloom(end, 0.019 * taper, b.accent, 5, 1, 0.32, {.axis = polar(a, 0.8, 0.6), .is_small = true});
    }
  } else {
    for (int j = 0; j < 6; j++) {
      const double a = d + j * golden;
      const V3 at = tip + upward * (-0.013 * j), joint = at + polar(a, 0.037, 0.014),
               end = joint + polar(a, 0.055, -0.106);
      b.stem(at, joint, 0.003, 0.002, b.base);
      b.stem(joint, end, 0.003, 0.002, b.base);
      for (int k = 0; k < 6; k++)
        b.bead(joint.lerp(end, k / 5.0), 0.009, 0.016, k % 3 ? b.base : b.accent, {.rows = 4, .cols = 5});
    }
  }
}

void wetland(Brush& b) {
  const bool is_arrow = b.form == "sagittaria", is_spike = b.form == "pontederia";
  for (int i = 0; i < b.count; i++) {
    const double d = b.phase + i * golden, reach = 0.196 * b.rng();
    const V3 start = polar(d, 0.107 * sqrt(double(i) / b.count)),
             node = start + polar(d, reach, 0.247 + 0.251 * b.rng());
    b.stem(start, node, is_spike ? 0.011 : 0.007, 0.005, b.base);
    const double lift = 0.149 + 0.135 * b.random();
    b.blade(node, d, is_spike ? 0.291 : is_arrow ? 0.238 : 0.382, lift, b.width, b.base,
            {.arch = 0.066, .twist = 0.29 * b.random(), .power = is_arrow ? 0.87 : is_spike ? 0.78 : 0.611,
             .flare = is_arrow ? -1.18 : is_spike ? -0.56 : 0.12});
    for (const int side : {-1, 1})  // the basal lobes of arrow shaped leaves
      if (is_arrow || is_spike)
        b.blade(node, d + side * (is_arrow ? 2.41 : 2.03), is_arrow ? 0.11 : 0.069, is_arrow ? -0.068 : -0.011,
                b.width * 0.56, b.base, {.power = is_arrow ? 0.91 : 0.52});
    if (i % 4) continue;
    const V3 tip{node.x, 0.924 + 0.156 * b.random(), node.z};
    b.stem(node, tip, 0.006, 0.004, b.base);
    addWetlandFlowers(b, tip, d);
  }
}

void waterPoppy(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double d = b.phase + i * golden, reach = 0.116 + 0.335 * b.rng();
    const V3 at = polar(d, reach, 0.023 * b.rng());
    b.stem({}, at, 0.008, 0.007, b.base);
    b.blade(at, d, b.width, 0.018, 0.173, b.base, {.arch = 0.021, .fold = 0.078, .power = 0.459});
    if (i % 3) continue;
    const V3 top = at + upward * 0.166;
    b.stem(at, top, 0.008, 0.006, b.base);
    b.bloom(top, 0.139, b.accent, 3, 1, 0.43, {.heart = Colour("#60212b"), .point = 0.39});
  }
}

// Stalks with a ruff of leaves and a mop of thin ones.
void giantSedge(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double d = b.phase + i * golden;
    const V3 foot = polar(d, 0.168 * sqrt(double(i) / b.count)), top = polar(d, 0.319, 0.88 + 0.19 * b.random());
    b.stem(foot, top, 0.009, 0.006, b.base);
    for (int j = 0; j < 28; j++) {
      const bool is_broad = j < 9;
      const double length = b.width * (0.587 + 0.468 * b.rng());
      const double rise = length * (is_broad ? -0.572 : 0.372) + 0.124 * b.random();
      b.blade(top, d + j * golden, length, rise, is_broad ? 0.013 : 0.003, is_broad ? b.base : b.accent,
              {.arch = 0.121, .fold = 0.43, .curve = 0.068 * b.random()});
    }
  }
}

// Three wings along every stem instead of leaves.
void wingedBroom(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double d = b.phase + golden * i;
    const V3 foot = polar(d, 0.114 * b.rng());
    const double reach = 0.364 * b.rng();
    const V3 tip = polar(d, reach, 0.57 + 0.42 * b.rng());
    b.stem(foot, tip, 0.007, 0.004, b.base);
    for (int j = 0; j < 6; j++) {
      const double a = d + j * 0.15;
      const V3 start = foot.lerp(tip, j / 6.0), end = foot.lerp(tip, (j + 1) / 6.0);
      for (int k = 0; k < 3; k++) {
        const double dir = a + k * tau / 3, w = b.width * (0.92 + 0.09 * b.random());
        b.blade(start, dir, 0, end.y - start.y, w, b.base, {.fold = 0.108, .power = 0.37, .mid = [&](double t) {
                  return start.lerp(end, t) + polar(dir - PI / 2, w * pow(sin(t * PI), 0.37));
                }});
      }
      if (j > 3 && b.rng() < 0.4) b.blade(end, a, 0.027, 0.058, 0.013, b.accent, {.arch = 0});
    }
  }
}

}  // namespace

// The Queen Victoria agave bears the name of the giant water lily, and is drawn as one, as in the JavaScript version.
Form brazilForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (f == "trimera") return wingedBroom;
  if (isOneOf(f, {"sagittaria", "pontederia", "thalia"})) return wetland;
  if (f == "hydrocleys") return waterPoppy;
  if (f == "giganteus") return giantSedge;
  if (f == "laciniosa" || f == "variegata") return dryRosette;
  if (isOneOf(f, {"vellozia", "paepalanthus", "syngonanthus"})) return campo;
  if (isOneOf(f, {"carolinae", "imperialis", "carinata", "blanchetiana"})) return bromeliad;
  if (f == "sinningia") return gloxinia;
  if (f == "maculata") return begonia;
  if (f == "victoria") return giantLily;
  if (f == "montrichardia") return riverbank;
  if (f == "costus") return spiralGinger;
  return f == "stricta" ? heliconia : nullptr;
}

}  // namespace treegen
