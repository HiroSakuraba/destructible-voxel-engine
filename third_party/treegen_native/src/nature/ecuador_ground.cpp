// Ground plants of Ecuador: puyas, cushions, a beach creeper and a carpet weed. Ported from nature/ecuador-ground.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// A terrestrial bromeliad keeps a tight central spear and a skirt of curved, strongly toothed leaves when it sends up
// its flowering axis.
void puya(Brush& b) {
  const bool is_narrow = b.form == "hamata";
  const V3 root = polar(b.phase, 0.004, 0.149), top = polar(b.phase, 0.036, 1);
  const Colour dry("#977557");
  b.stem({}, root, 0.049, 0.054, dry);
  for (int i = 0; i < b.count; i++) {
    const double t = (i + 0.5) / b.count, angle = -0.47 + 1.944 * t + b.random() * 0.051;
    const double length = (is_narrow ? 0.283 : 0.383) * (0.813 + 0.188 * b.rng());
    b.blade(root, b.phase + golden * i, length * cos(angle), length * sin(angle), b.width, t < 0.22 ? dry : b.base,
            {.rows = b.close ? 38 : 19, .arch = 0.044 * (1 - t), .fold = 0.573, .power = 0.39, .flare = -1.38,
             .edge = [](double y, double) { return y < 0.83 ? 1 + 0.156 * cos(18 * PI * y) : 1; },
             .paint = [&](double y, double x, const Colour& c) {
               return abs(x) > 0.981 && cos(18 * PI * y) > 0.5 ? c.lerp(dry, 0.774) : c;
             }});
  }
  b.stem(root, top, 0.012, 0.006, dry);
  const int bracts = is_narrow ? 116 : 93;
  for (int i = 0; i < bracts; i++) {
    const double a = b.phase + i * golden, t = double(i) / bracts,
                 r = (is_narrow ? 0.032 : 0.052) * (0.93 - 0.5 * pow(t, 6));
    const V3 start = root.lerp(top, 1 - (1 - t) * (is_narrow ? 0.445 : 0.413));
    b.blade(start, a, r, r * 0.762, r * 0.263, dry, {.rows = 4, .cols = 2, .fold = 0.78});
    b.bead(start + polar(a, r * 0.76, 0.007), r * 0.247, r * 0.53, b.accent,
           {.axis = polar(a, 1, 0.5).normalized(), .rows = 4, .cols = 5});
  }
}

// A hard dome that is covered with small rosettes.
void cushion(Brush& b) {
  b.bead({}, 1.03, 0.325, Colour("#484526"), {.rows = 12, .cols = 22});
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, t = (i + 0.5) / b.count;
    const V3 at = polar(a, 1.014 * sqrt(t), 0.321 * sqrt(1 - t));
    for (int k = 0; k < 11; k++)
      b.blade(at, a + golden * k, 0.176 - k * 0.012, 0.062 + 0.008 * k + 0.029 * b.rng(), b.width * 0.546,
              b.base.lerp(b.accent, k * 0.057),
              {.rows = 4, .cols = 2, .arch = 0.012, .fold = 0.37, .power = 0.58, .flare = 0.59});
  }
}

// Runners with leaves of two halves, and flowers like trumpets.
void creeper(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, l = 0.8 + 0.28 * b.random();
    V3 at;
    for (int k = 1; k <= 6; k++) {
      const V3 next = polar(a + 0.111 * sin(k), l * k / 6, 0.018 * b.rng());
      b.stem(at, next, 0.011, 0.008, b.base);
      at = next;
      const double dir = a + (k % 2 ? 1.29 : -1.29);
      const V3 petiole = at + polar(dir, 0.064, 0.068 + 0.064 * b.rng());
      b.stem(at, petiole, 0.008, 0.005, b.base);
      for (const int side : {-1, 1})
        b.blade(petiole, dir + 0.349 * side, 0.177, 0.014, b.width * 0.449, b.base,
                {.fold = 0.07, .power = 0.459, .flare = 0.488});
      if (b.rng() >= 0.245) continue;
      const V3 tip = at + upward * (0.162 + b.rng() * 0.113);
      b.stem(at, tip, 0.006, 0.005, b.base);
      b.bloom(tip, 0.124, b.accent, 5, 1, 0.637, {.heart = Colour("#6e1965"), .point = 0.32, .spread = 1.32});
    }
  }
}

// Fleshy leaves in pairs, red on two of three shoots.
void carpetWeed(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, l = 0.29 + 0.711 * b.rng();
    const Colour tint = b.base.lerp(b.accent, i % 3 ? 0.116 : 0.845);
    V3 at;
    for (int j = 0; j < 9; j++) {
      const V3 tip = polar(a + 0.109 * sin(j), l * (j + 1) / 9, 0.021 + 0.037 * b.rng());
      b.stem(at, tip, 0.015, 0.012, tint);
      for (const int sign : {-1, 1}) {
        const V3 axis = polar(a + sign * 1.12, 1, 0.74 + 0.72 * b.rng()).normalized();
        b.bead(tip + axis * 0.057, b.width, 0.078, tint, {.axis = axis, .rows = 4, .cols = 5});
      }
      at = tip;
    }
    if (i % 7 == 0) b.bloom(at + upward * 0.058, 0.057, Colour("#fffde9"), 5, 1, 0.35, {.is_small = true});
  }
}

}  // namespace

Form ecuadorGroundForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (f == "hamata" || f == "hercules") return puya;
  if (f == "rigidaMat") return cushion;
  if (f == "pesCaprae") return creeper;
  return f == "edmonstonei" ? carpetWeed : nullptr;
}

}  // namespace treegen
