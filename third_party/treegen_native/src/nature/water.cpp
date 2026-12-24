// Lilies, reeds and weeds of lakes and the sea, and plants that eat insects. Ported from nature/water.js.
#include "nature/forms.hpp"

namespace treegen {

using std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

// Round leaves on the water, or above it for the lotus, and one flower.
void lilies(Brush& b) {
  const std::string_view f = b.form;
  const bool is_star = f == "nouchali", is_white = f == "whiteLotus", is_duckweed = f == "duckweed",
             floats = f != "lotus";
  const double w = b.width;
  const bool is_round = is_duckweed || !floats;  // without a slit
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, r = w * (0.78 + 0.29 * b.rng());
    const V3 centre = polar(a, sqrt(double(i)) * w * (is_duckweed ? 1.21 : is_star || is_white ? 1.17 : 1.44),
                            floats ? 0.024 * b.rng() : 0.29 + 0.43 * b.rng());
    const Colour c = b.varied(b.base);
    if (!floats) b.stem({centre.x, 0, centre.z}, centre, 0.008, 0.006, b.base);
    b.patch(is_duckweed ? 4 : b.close ? 19 : 10, is_duckweed ? 12 : is_white ? 72 : b.close ? 48 : 24, 1,
            [&](double u, double t) -> Brush::Dot {
              const double theta = (is_round ? tau : tau - 0.365) * u + a;
              const double wave = 1 + 0.033 * sin(8 * theta) + (is_white ? 0.033 * sin(19 * theta) : 0);
              const double rise =
                  (floats ? 0.073 : 0.34) * t * t + (0.03 * sin(7 * theta) + 0.023 * sin(theta * 3)) * t;
              return {centre + polar(theta) * (r * (0.006 + 0.994 * t) * wave) + upward * (r * rise),
                      c * (0.87 + 0.23 * t + 0.09 * cos(18 * (theta - a)))};
            }, is_round);
    if (is_duckweed) b.bead(centre + polar(a) * (r * 0.78), r * 0.62, r * 0.12, b.accent, {.rows = 3, .cols = 6});
  }
  if (is_duckweed) return;
  const V3 at = upward * (is_star ? 0.316 : is_white ? 0.114 : floats ? 0.18 : 0.86);
  b.stem({}, at, w * 0.049, w * 0.026, b.base);
  b.bloom(at, w * 0.72, b.accent, 13, 3, 0.64, {.point = is_star ? 1.17 : is_white ? 0.64 : floats ? 0.84 : 0.57});
  b.bead(at + upward * (0.24 * w), 0.132 * w, 0.159 * w, Colour("#f9c631"));
}

// Every blade of wrack forks in two.
void addWrackFork(Brush& b, const V3& at, double dir, double h, int forks) {
  const V3 end =
      b.blade(at, dir, h * 0.51, h, b.width, b.base, {.twist = b.random() * 0.62, .power = 0.27, .ripple = 0.19});
  for (const int sign : {-1, 1})
    if (forks) addWrackFork(b, end, dir + sign * 0.88, h * 0.81, forks - 1);
  for (const int sign : {-1, 1})
    if (forks == 1) b.bead(end + polar(dir + sign * PI / 2) * 0.025, 0.029, 0.043, b.accent, {.cols = 6});
}

// Swollen stalks that float, and two spikes of flowers.
void addHyacinth(Brush& b, int i, double a) {
  const V3 end = polar(a, 0.48, 0.38 + 0.19 * b.rng());
  b.stem({}, end, 0.049, 0.025, b.base);
  b.bead(V3{}.lerp(end, 0.49), 0.079, 0.137, b.base, {.axis = end.normalized()});
  b.blade(end, a, 0.166, 0.172, 0.147, b.base, {.fold = 0.44, .power = 0.44});
  if (i >= 2) return;
  const V3 top = polar(a, 0.13, 0.98);
  b.stem({}, top, 0.017, 0.009, b.base);
  for (int k = 0; k < 13; k++)
    b.bloom(top + upward * (-k * 0.026), 0.086, b.accent, 6, 1, 0.35,
            {.axis = polar(k * golden, 0.8, 0.6), .is_small = true});
}

void water(Brush& b) {
  const std::string_view f = b.form;
  if (isOneOf(f, {"nouchali", "whiteLotus", "lily", "lotus", "duckweed"})) return lilies(b);
  const bool is_kelp = f == "kelp", is_lettuce = f == "lettuce";
  const double w = b.width;
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, l = 0.66 + 0.34 * b.rng();
    const V3 foot = polar(a, sqrt(double(i) / b.count) * (is_kelp ? 0.092 : 0.31));
    const auto path = [&](double t) {
      return foot + upward * (l * t) + polar(a) * (0.21 * t * t) + polar(b.phase) * (0.063 * sin(t * 7 + i) * t);
    };
    if (is_lettuce || f == "eelgrass") {
      b.blade(foot, a, 0.28, l, w, b.base,
              {.rows = b.close ? 24 : 16, .cols = is_lettuce ? 10 : 2, .fold = 0.26, .twist = b.random() * 2.74,
               .power = 0.32, .flare = is_lettuce ? 1.06 : 0, .ripple = is_lettuce ? 0.51 : 0.1, .mid = path});
    } else if (is_kelp || f == "hornwort") {
      b.sweep(path, 0.004, b.base, {.rows = 19});
      for (int j = 1; j <= 22; j++) {
        const V3 tip = path(j / 22.0);
        if (is_kelp) b.bead(tip, 0.011, 0.023, b.accent, {.rows = 4, .cols = 6});
        for (int k = 0; k < (is_kelp ? 1 : 6); k++) {
          const double rise = is_kelp ? 0.1 * b.random() : 0.043;
          const Colour c = b.varied(b.base);
          b.blade(tip, a + j * golden + k * tau / 6, is_kelp ? 0.16 : 0.081, rise, is_kelp ? w : 0.006, c,
                  {.rows = is_kelp ? 11 : 4, .cols = is_kelp ? 4 : 2, .arch = is_kelp ? 0.068 : 0.021,
                   .twist = b.random(), .ripple = 0.341});
        }
      }
    } else if (f == "wrack") {
      addWrackFork(b, foot, a, l * 0.38, 3);
    } else if (f == "hyacinth") {
      addHyacinth(b, i, a);
    } else {
      b.sweep(path, [&](double t) { return w * (0.83 - 0.4 * t); }, b.base, {.rows = 9, .cols = 6});
      if (f == "cattail") {
        b.stem(path(0.81), path(0.984), 0.019, 0.017, b.accent, {.cols = 10});
        b.bead(path(0.98), 0.017, 0.019, b.accent);
      }
      for (int k = 0; k < 4; k++) {
        if (f == "cattail") {
          const double rise = 0.51 + 0.37 * b.rng();
          b.blade(foot, a + k * golden, 0.33, rise, 0.021, b.base, {.arch = 0.14, .twist = b.random(), .power = 0.49});
          continue;
        }
        const V3 at = path(0.91) + polar(k * golden) * 0.028;
        b.stem(path(0.88), at, 0.002, 0.001, b.base);
        b.bead(at, 0.011, 0.021, b.accent, {.rows = 3, .cols = 5});
      }
    }
  }
}

// --- Plants that eat insects ------------------------------------------------

// A tube with a dark inside, a rolled rim and a lid.
void addPitcher(Brush& b, int i, double a, double l) {
  const double w = b.width;
  const auto path = [&](double t) { return polar(a, (0.05 + 0.33 * i / b.count) * t, l * t); };
  const auto radius = [&](double t) { return w * (0.22 + 0.62 * t + 0.22 * pow(t, 14)); };
  b.sweep(path, radius, b.base,
          {.rows = 18, .cols = b.close ? 24 : 12, .paint = [&](double t, double q, const Colour&, const V3&) {
             return b.base.lerp(b.accent, 0.51 * pow(max(0.0, sin(q * 13 + sin(33 * t))), 8) * t + 0.31 * pow(t, 9));
           }});
  b.sweep([&](double t) { return path(0.79 + 0.21 * t); }, [&](double t) { return 0.89 * radius(0.79 + 0.21 * t); },
          b.accent * 0.28, {.rows = 6, .cols = 12});
  const V3 top = path(1), d = polar(a);
  b.patch(7, 18, 2, [&](double u, double t) -> Brush::Dot {
    return {top + polar(u * tau) * (w * (1 + 0.13 * cos(t * tau))) + upward * (w * 0.13 * sin(t * tau)), b.accent};
  }, true);
  b.blade(top - d * w, d, w * 1.91, w * 0.66, w * 1.19, b.base, {.arch = w * 0.65, .fold = -0.26, .ripple = 0.12});
}

// Sticky drops on stalks.
void addSundewPad(Brush& b, const V3& at) {
  const double w = b.width;
  b.bead(at, w * 1.28, w * 0.36, b.base);
  for (int j = 0; j < 35; j++) {
    const V3 d = polar(golden * j), from = at + d * (w * sqrt(j / 35.0));
    const V3 end = from + d * (w * 0.49) + upward * (w * (0.73 + 0.29 * b.rng()));
    b.stem(from, end, w * 0.047, w * 0.029, b.accent, {.cols = 3});
    b.bead(end, w * 0.105, w * 0.128, Colour("#f07357"), {.rows = 3, .cols = 5});
  }
}

// Two halves with teeth along their rims.
void addTrap(Brush& b, const V3& at, double a) {
  const double w = b.width, angle = 0.29 + b.rng() * 0.94;
  const V3 d = polar(a), side = polar(a + PI / 2);
  for (const int sign : {-1, 1}) {
    const auto half = [&](double u, double t) {
      return at + d * (w * (1.89 - 1.87 * cos(PI * u))) + side * (sign * 1.55 * w * sin(PI * u) * t * cos(angle)) +
             upward * (1.55 * w * t * sin(PI * u) * sin(angle));
    };
    b.patch(6, b.close ? 20 : 12, 2, [&](double u, double t) -> Brush::Dot {
      return {half(u, t), b.accent.lerp(b.base, pow(t, 4))};
    });
    for (int j = 1; j < 14; j++) {
      const V3 from = half(j / 14.0, 1), to = from + upward * (w * 0.55) - side * (sign * w * 0.21 * sin(angle));
      b.stem(from, to, w * 0.048, w * 0.001, b.base, {.cols = 3});
    }
  }
}

void carnivores(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, l = 0.65 + 0.35 * b.rng();
    if (b.form == "pitcher") {
      addPitcher(b, i, a, l);
      continue;
    }
    const V3 tip =
        b.blade({}, a, l, l * (0.39 + 0.63 * b.random()), b.width * 0.87, b.base, {.arch = 0.14, .fold = 0.24});
    if (b.form == "sundew") addSundewPad(b, tip);
    else addTrap(b, tip, a);
  }
}

}  // namespace

Form waterForm(const Row& nature) {
  if (nature.is("kind", "marine") || nature.is("kind", "aquatic")) return water;
  return nature.is("kind", "carnivorous") ? carnivores : nullptr;
}

}  // namespace treegen
