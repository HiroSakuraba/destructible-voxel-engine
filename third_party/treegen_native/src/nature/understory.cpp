// Plants in the shade of the rain forest: patterned leaves, heliconias and a spiral flag. Ported from
// nature/understory.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// How much of the second colour there is at a place of a leaf.
double patternOf(std::string_view f, double t, double x) {
  const int rings = f == "albivenis" ? 6 : f == "seguine" || f == "veitchiana" ? 8 : 9;
  const double u = abs(x), rib = cos((t - 0.15 * u) * rings * 2 * PI);
  if (u < 0.04) return 0.91;
  if (f == "albivenis") return rib > 0.86 || u > 0.92 ? 0.77 : 0.005;
  if (f == "seguine") return u < 0.76 && sin(t * 80 + 17 * x) * cos(33 * x + t * 157) > 0.43 * u ? 0.885 : 0.012;
  if (f == "veitchiana") return u > 0.83 && u < 0.99 ? 0.84 : u < 0.41 + 0.227 * rib ? 0.654 : 0.019;
  if (f == "mamei") return 0.68 * square((1 - rib) * 0.5);
  return rib > 0.901 ? 0.684 * (1 - u) : 0.017;
}

// The veins are placed in leaf coordinates, so that they follow the folds and the backwards sweep of each heart lobe
// even on a drooping blade.
void patternedLeaves(Brush& b) {
  const std::string_view f = b.form;
  const bool is_heart = isOneOf(f, {"verrucosum", "mamei", "pastazanum"});
  const bool is_net = f == "albivenis", is_cane = f == "seguine", is_velvet = f == "verrucosum";
  const bool has_trunk = is_cane || is_velvet;
  const double reach = is_net ? 0.09 : is_velvet ? 0.27 : is_heart ? 0.44 : is_cane ? 0.32 : 0.55;
  const V3 trunk = polar(b.phase, 0.078, is_cane ? 0.917 : is_velvet ? 0.77 : 0.01);
  if (has_trunk) b.stem({}, trunk, is_cane ? 0.045 : 0.012, is_cane ? 0.026 : 0.01, b.base);
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase + b.random() * 0.16, t = (i + b.rng()) / b.count;
    const V3 at = has_trunk ? trunk * (0.18 + 0.8 * t) : polar(a, (is_net ? 0.471 : 0.094) * sqrt(1 - t));
    const double lift = has_trunk ? 0.124
                      : is_net    ? 0.154 + 0.323 * t + b.random() * 0.041
                                  : 0.31 + t * 0.47 + b.random() * 0.083;
    const V3 root = at + polar(a, reach * (1 - 0.71 * t), lift);
    b.stem(at, root, is_net ? 0.015 : 0.011, 0.006, b.base);
    const double scale = 0.88 + b.rng() * 0.22;
    const double length = (is_net ? 0.393 : is_heart ? 0.586 : 0.501) * scale * (1 - 0.39 * t);
    const double down = is_heart ? -0.277 + 0.21 * t : is_net ? -0.042 + 0.162 * t : -0.103 + 0.432 * t;
    LeafStyle leaf{.rows = b.close ? 40 : 24, .cols = b.close ? 20 : 12, .arch = is_heart ? 0.034 : 0.087,
                   .fold = 0.236, .twist = b.random() * 0.21, .power = is_heart ? 0.47 : 0.719,
                   .flare = is_heart ? -1.02 : -0.18, .ripple = is_heart ? 0.098 : 0.04};
    leaf.mid = [&](double s) {
      const double back = is_heart ? 0.125 * sin(2 * PI * s) * std::exp(-3 * s) : 0;
      return root + polar(a, length * s - back, down * s + 0.083 * sin(PI * s));
    };
    leaf.paint = [&](double s, double x, const Colour& c) { return c.lerp(b.accent, patternOf(f, s, x)); };
    b.blade(root, a, length, down, b.width * scale, b.base, leaf);
  }
}

// Leaves like oars, and zigzags of bracts that stand or hang.
void heliconia(Brush& b) {
  const bool is_pink = b.form == "chartacea", is_thin = b.form == "hirsuta";
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, side = a + (i % 2 ? PI / 2 : -PI / 2);
    const V3 at = polar(a, b.rng() * 0.17);
    const double reach = 0.19 + 0.15 * b.rng();
    const V3 tip = polar(a, reach, 0.45 + 0.285 * b.rng());
    b.stem(at, tip, 0.015, 0.009, b.base);
    for (int k = 0; k < 3; k++) {
      const double rise = 0.103 + k * 0.11 + b.random() * 0.101;
      b.blade(at.lerp(tip, 0.51 + k * 0.231), side + k * PI, 0.396 - k * 0.061, rise, b.width, b.base,
              {.arch = 0.105, .twist = b.random() * 0.38, .power = 0.5, .flare = -0.359, .ripple = 0.083});
    }
  }
  const Colour edge(is_thin ? "#ffc52c" : is_pink ? "#e9f0c1" : "#ffdc23");
  const int bracts = is_thin ? 6 : is_pink ? 8 : 15;
  for (int i = 0; i < 3; i++) {
    const double a = b.phase + golden * i, height = 0.79 + b.random() * 0.122;
    b.sweep([&](double t) { return polar(a, 0.43 * t * t, height * t + 0.075 * sin(PI * t)); }, 0.013, b.base);
    const auto path = [&](double t) {
      return polar(a, 0.43, height) + polar(a, 0.129 * t, (is_thin ? 0.29 : is_pink ? -0.623 : -0.539) * t);
    };
    b.sweep(path, 0.008, b.accent);
    for (int k = 0; k < bracts; k++) {
      const double s = 1 - 0.29 * k / bracts;
      b.blade(path(double(k) / bracts), a + PI / 2 + PI * k + (is_pink ? k * 0.21 : 0),
              (is_thin ? 0.128 : is_pink ? 0.18 : 0.093) * s, (is_thin ? 0.099 : is_pink ? 0.026 : -0.047) * s,
              is_thin ? 0.011 : is_pink ? 0.031 : 0.043, b.accent,
              {.rows = 8, .arch = is_thin ? -0.024 : 0.012, .fold = 1.09, .twist = 0.53, .power = 0.76, .flare = -1.32,
               .paint = [&](double t, double x, const Colour& c) {
                 return c.lerp(edge, is_pink ? pow(abs(x), 3) : t > 0.68 ? 0.935 : 0.04);
               }});
    }
  }
}

void spiralFlag(Brush& b) {
  for (int j = 0; j < b.count; j++) {
    const double a = j * golden + b.phase, h = 0.83 + 0.134 * b.random();
    const auto path = [&](double t) { return polar(a + 3 * t, 0.065 + t * 0.232, t * h); };
    b.sweep(path, 0.017, b.base, {.rows = 14});
    for (int i = 0; i < 14; i++) {
      const double t = 0.23 + 0.053 * i;
      b.blade(path(t), a + i * 1.136, 0.224, 0.025 + 0.057 * t, b.width, b.base, {.arch = 0.041, .curve = 0.025});
    }
    const V3 top = path(1);
    for (int i = 0; i < 21; i++) {
      const double t = i / 21.0, r = 0.047 * (1 - t * t);
      b.bead(top + upward * (t * 0.134) + polar(a + golden * i, r * 0.6), r * 0.591, 0.041, b.accent,
             {.rows = 4, .cols = 6});
    }
    for (int i = 0; i < 3; i++)
      b.blade(top + upward * 0.097, a + i * golden, 0.049, 0.11, 0.019, Colour("#ff751a"), {.fold = 1.2});
  }
}

}  // namespace

Form understoryForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (isOneOf(f, {"seguine", "veitchiana", "mamei", "pastazanum", "verrucosum", "albivenis"})) return patternedLeaves;
  if (isOneOf(f, {"chartacea", "hirsuta", "rostrata"})) return heliconia;
  return f == "scaber" ? spiralFlag : nullptr;
}

}  // namespace treegen
