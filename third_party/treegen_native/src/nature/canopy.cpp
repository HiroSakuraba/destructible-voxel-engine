// Bamboo, large leaved plants of warm forests, and climbers. Ported from nature/canopy.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

// --- Bamboo -----------------------------------------------------------------

void bamboo(Brush& b) {
  const std::string_view f = b.form;
  const bool is_cane = f == "cane", is_fountain = f == "fountain", is_belly = f == "belly", is_striped = f == "striped";
  for (int j = 0; j < b.count; j++) {
    const double a = b.phase + j * golden, h = j ? 0.72 + 0.31 * b.rng() : 1, r = b.width * (0.88 + 0.21 * b.rng());
    const int n = int(rounded(h * (is_cane ? 12 : is_belly ? 11 : is_fountain ? 15 : 24)));
    const double q = sqrt(double(j) / b.count);
    const V3 start = polar(a, q * (is_fountain ? 0.11 : is_cane ? 0.16 : 0.094));
    const double arc = (is_fountain ? 0.32 : 0.095) * q * (0.5 + b.rng());
    const auto path = [&](double t) {
      return start + upward * (h * t) + polar(a) * (arc * t * t + 0.011 * sin(PI * t)) +
             polar(a + PI / 2) * (0.009 * sin(t * 5));
    };
    const Colour c = b.varied(b.base);
    const auto radius = [&](double t) { return r * (1 - 0.49 * t * t); };
    b.sweep(path, [&](double t) { return radius(t) * (is_belly ? 1 + 0.56 * square(sin(t * n * PI)) : 1); }, c,
            {.rows = n * (b.close ? 5 : 3), .cols = b.close ? 12 : 8,
             .paint = [&](double t, double x, const Colour&, const V3&) {
               return (is_striped && cos(4 * x) > 0.7 ? b.accent : c) * (0.86 + 0.15 * t + 0.09 * cos(3 * x + 2 * t));
             }});
    for (int k = 1; k < n; k++) {
      const double t = double(k) / n;
      const V3 at = path(t);
      b.stem(path(t - 0.004), path(t + 0.003), radius(t) * 1.18, radius(t) * 1.07, c.lerp(Colour("#e9d69a"), 0.43),
             {.cols = b.close ? 12 : 7});
      if (is_cane || t < (is_fountain ? 0.235 : 0.41 + 0.16 * cos(j * 7))) continue;
      const double dir = a + k * 2.96, reach = (0.116 + 0.124 * b.rng()) * (1 - 0.58 * t);
      const V3 tip = at + polar(dir) * reach + upward * (0.061 + b.random() * 0.023);
      b.stem(at, tip, b.width * 0.23, b.width * 0.063, c, {.cols = 4});
      for (int i = 0; i < 8; i++) {
        const double length = (0.061 + 0.05 * b.rng()) * (is_fountain ? 1.15 : f == "giant" ? 0.76 : 1);
        const double side = dir + (i % 2 ? -0.76 : 0.76) + 0.36 * b.random();
        b.blade(at.lerp(tip, 0.16 + i * 0.119), side, length, length * (0.51 - i * 0.15),
                length * (is_fountain ? 0.151 : 0.126), b.accent,
                {.rows = b.close ? 6 : 4, .cols = 2, .arch = length * 0.19, .fold = 0.23,
                 .curve = b.random() * length * 0.17});
      }
    }
    const int leaves = is_cane ? 15 : 7;
    for (int i = 0; i < leaves; i++) {
      const double t = double(i) / leaves, length = (0.105 + 0.054 * b.rng()) * (is_cane ? 2 : 1);
      b.blade(path(0.86 + t * 0.14), i * golden + a, length * (1 - 0.81 * t), length * (t * 1.47 - 0.46),
              is_cane ? 0.015 : 0.011, b.accent,
              {.arch = length * 0.47, .twist = 0.74 * b.random(), .power = 0.57, .flare = -0.54});
    }
  }
}

// --- Large leaves -----------------------------------------------------------

// Split the margin into individual pinnae. Connected tissue along the rib remains visible through the slits.
void addSplitLeaf(Brush& b, const V3& at, double a, double length, double rise, const Colour& colour, LeafStyle style) {
  const bool is_monstera = b.form == "monstera", is_banana = b.form == "banana";
  const int cuts = is_monstera ? 7 : is_banana ? 5 : 12;
  const V3 d = polar(a);
  const double arch = *style.arch;
  const auto path = [&](double u) { return at + d * (length * u) + upward * (rise * u + arch * 4 * u * (1 - u)); };
  style.curve = style.twist = style.flare = 0;
  style.mid = path;
  b.blade(at, d, length, rise, b.width * (is_banana ? 0.77 : 0.34), colour, style);
  for (const int sign : {-1, 1})
    for (int j = 0; j < cuts; j++) {
      const double u = (j + 0.55 + 0.15 * b.random()) / (cuts + 0.35);
      const V3 side = polar(a + sign * PI / 2), point = path(u);
      const double lobe = b.width * pow(sin(PI * u), 0.54) * (1.12 - 0.28 * u);
      const double forward = length * (is_banana ? 0.08 : 0.1 + 0.14 * u);
      const bool has_hole = is_monstera && j % 3 != 1;
      const V3 start = point + side * (lobe * (has_hole ? 0.4 : 0.12));
      LeafStyle pinna{.rows = b.close ? 9 : 5, .cols = 4, .tile = 2, .fold = 0.15, .twist = 0.16 * b.random(),
                      .power = is_banana ? 0.21 : 0.54, .ripple = 0.08};
      pinna.mid = [&](double q) {
        return start + side * (lobe * 0.81 * q) + d * (forward * q) + upward * ((0.22 * q - 0.45 * q * q) * lobe);
      };
      b.blade(start, side, lobe * 0.84, -lobe * 0.25, length / (2 * cuts) * (is_banana ? 1.55 : 1.23), colour, pinna);
      if (has_hole)
        b.stem(point + side * (lobe * 0.16), start + side * (lobe * 0.13), b.width * 0.06, b.width * 0.034, colour);
    }
}

void addTropicalFlowers(Brush& b, bool is_rosette) {
  const std::string_view f = b.form;
  for (int i = 0; i < (is_rosette ? 1 : 4); i++) {
    const double a = b.phase + i * golden;
    const V3 tip = polar(a, is_rosette ? 0 : 0.14 + i * 0.042, is_rosette ? 0.58 : 0.65 + b.rng() * 0.27);
    b.stem({}, tip, is_rosette ? 0.028 : 0.009, 0.009, b.base);
    if (f == "paradise") {
      b.blade(tip, a, 0.28, 0.045, 0.036, Colour("#704a50"), {.fold = 1.5});
      for (int j = 0; j < 6; j++)
        b.blade(tip + polar(a) * (j * 0.027), a + 0.14 * b.random(), 0.035 + 0.023 * j, 0.22 - 0.024 * j, 0.024,
                j == 2 ? Colour("#473ec7") : b.accent, {.fold = 0.6});
    } else if (is_rosette || f == "ginger") {
      b.bloom(tip, f == "ginger" ? 0.13 : 0.191, b.accent, 10, 4, 0.85, {.heart = Colour("#a066da"), .point = 0.91});
    } else {
      b.blade(tip, a, 0.131, 0.19, 0.092, b.accent, {.arch = -0.013, .fold = 0.51, .flare = -0.42});
      b.stem(tip, tip + polar(a) * 0.062 + upward * 0.149, 0.015, 0.009, Colour("#efce67"), {.cols = 12});
    }
  }
}

void tropical(Brush& b) {
  const std::string_view f = b.form;
  const bool is_banana = f == "banana", is_screw = f == "pandanus", is_ti = f == "ti", is_croton = f == "croton";
  const bool is_ginger = f == "ginger", is_caladium = f == "caladium";
  const bool is_rosette = isOneOf(f, {"vase", "bromeliad", "waterLettuce"});
  const bool is_heart = isOneOf(f, {"ear", "taro", "caladium", "monstera", "anthurium"});
  const double trunk = is_banana ? 0.47 : is_screw ? 0.56 : is_ti ? 0.64 : is_croton ? 0.83 : is_ginger ? 0.21 : 0;
  if (trunk) {
    b.sweep([&](double t) { return V3{0.046 * t * t, trunk * t, 0}; },
            [&](double t) { return (is_screw ? 0.068 : is_banana ? 0.056 : 0.021) * (1.28 - 0.49 * t); },
            is_screw ? Colour("#795e42") : b.base,
            {.rows = 32, .paint = [](double t, double a, const Colour& c, const V3&) {
               return c * (0.89 + 0.138 * sin(73 * t + 3 * a) + 0.16 * sin(11 * a + t));
             }});
    for (int j = 0; is_screw && j < 11; j++) {  // roots that prop it up
      const V3 from{0, 0.11 + b.rng() * 0.18, 0};
      b.stem(from, polar(j * golden, 0.21 + b.rng() * 0.19), 0.029, 0.013, Colour("#83674d"));
    }
  }
  const double stalk = is_rosette || is_ti || is_screw ? 0
                       : is_banana                     ? 0.13
                       : is_croton                     ? 0.09
                       : is_ginger                     ? 0.66
                       : f == "paradise"               ? 0.59
                                                       : 0.42;
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, t = (i + 0.37) / b.count;
    const double l = (0.89 + b.rng() * 0.21) * (1 - 0.3 * pow(t, 5));
    const V3 d = polar(a), start{0.046 * trunk * 1.5, trunk * (is_croton ? 0.12 + 0.88 * t : 0.77 + 0.23 * t), 0};
    const V3 at = start + d * (stalk * (0.75 - 0.59 * t) * l) + upward * (stalk * (0.62 + 0.75 * t) * l);
    if (stalk) b.stem(start, at, b.width * (is_banana ? 0.13 : 0.064), b.width * 0.046, b.varied(b.base));
    const double length = l * (is_screw ? 0.59 : is_rosette ? 0.84 : is_croton ? 0.31 : is_banana ? 0.69 : 0.47);
    const double rise = length * (1.52 * t - (is_rosette ? 0.28 : is_banana || is_screw ? 0.64 : 0.48));
    const Colour c = b.varied(b.base.lerp(b.accent, is_ti || is_croton ? 0.6 * b.rng() : is_caladium ? 0.63 : 0));
    LeafStyle leaf{.rows = b.close ? 24 : 14, .cols = b.close ? 10 : 6, .fold = is_heart ? 0.21 : 0.33,
                   .power = is_heart ? 0.58 : 0.75, .flare = is_heart ? -0.84 : 0.035, .ripple = 0.074};
    leaf.arch = length * (is_screw ? 0.46 : is_rosette ? 0.31 : 0.235);
    leaf.twist = b.random() * 0.39;
    leaf.curve = b.random() * 0.082;
    if (f == "vase")
      leaf.paint = [](double u, double x, const Colour& c) {
        return c * (1 + 0.25 * pow(max(0.0, cos(59 * u + sin(x * 6))), 3));
      };
    if (f == "prayer")
      leaf.paint = [&](double u, double x, const Colour& c) {
        return c.lerp(b.accent, 0.57 * square(max(0.0, cos(44 * u - 3 * abs(x)))) * pow(abs(x), 0.4));
      };
    if (is_croton || is_caladium)
      leaf.paint = [&](double u, double x, const Colour& c) {
        return c.lerp(is_croton ? b.accent : b.base,
                      clamp(0.71 * pow(x, 4) + 0.49 * pow(max(0.0, cos(46 * u - 5 * abs(x))), 8)));
      };
    if (f == "monstera" || f == "split" || is_banana) addSplitLeaf(b, at, a, length, rise, c, leaf);
    else b.blade(at, d, length * (1 - 0.64 * t), rise, b.width * l, c, leaf);
  }
  if (isOneOf(f, {"paradise", "ginger", "bromeliad", "vase", "anthurium", "peace"})) addTropicalFlowers(b, is_rosette);
}

// --- Climbers ---------------------------------------------------------------

void climbers(Brush& b) {
  const std::string_view f = b.form;
  const bool is_liana = f == "liana", is_wisteria = f == "wisteria", is_grape = f == "grape";
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, h = i ? 0.68 + 0.32 * b.rng() : 1;
    const auto path = [&](double t) {
      return V3{(i - (b.count - 1) * 0.5) * 0.068 + 0.077 * sin(9 * t + a) + 0.035 * cos(16 * t + 3 * a), t * h,
                0.077 * cos(7 * t + a) + 0.021 * sin(23 * t - a)};
    };
    b.sweep(path, [&](double t) { return (is_liana ? 0.014 : 0.006) * (1 - 0.73 * t); }, Colour("#735037"),
            {.rows = 38});
    for (int j = 1; j < 24; j++) {
      const double t = j / 24.0, dir = a + j * 2.93, length = b.width * (1.27 + b.rng());
      const V3 at = path(t), tip = at + polar(dir) * (length * 0.43) + upward * (length * 0.19);
      b.stem(at, tip, 0.0018, 0.001, b.base, {.cols = 4});
      if (is_wisteria || is_liana) {
        const V3 end = tip + polar(dir) * (length * 1.72) + upward * (-length * 0.37);
        b.stem(tip, end, 0.002, 0.001, b.base);
        for (int q = 0; q < 7; q++)
          b.blade(tip.lerp(end, q / 7.0), dir + (q % 2 ? -1 : 1), length * 0.66, -length * 0.23, b.width * 0.29, b.base,
                  {.rows = 5, .cols = 2});
      } else {
        LeafStyle leaf{.rows = 16, .power = 0.54, .flare = -0.54, .ripple = 0.12};
        if (f == "ivy" || is_grape) leaf.edge = [](double t, double x) { return 0.82 + 0.21 * cos(14 * t + 0.38 * x); };
        b.blade(tip, dir, length, -length * 0.84, b.width,
                f == "pothos" ? b.base.lerp(b.accent, b.rng() * 0.63) : b.base, leaf);
      }
      if (t <= 0.42 || j % 6) continue;
      if (f == "climbingRose") b.bloom(tip, 0.038, b.accent, 9, 3, 0.51, {.is_small = true});
      if (is_grape || is_wisteria) {
        const double hang = is_grape ? 0.115 : 0.241;
        b.stem(tip, tip - upward * hang, 0.0025, 0.0012, b.base);
        for (int k = 0; k < 31; k++)
          b.bead(tip + upward * (-hang * k / 31) + polar(k * golden) * (0.026 * (1 - k / 34.0)), 0.015,
                 is_grape ? 0.017 : 0.024, b.varied(b.accent), {.rows = 4, .cols = 5});
      }
    }
  }
}

}  // namespace

// Sugar cane grows like bamboo, and water lettuce like a bromeliad.
Form canopyForm(const Row& nature) {
  if (nature.is("kind", "bamboo") || nature.is("form", "cane")) return bamboo;
  if (nature.is("kind", "tropical") || nature.is("form", "waterLettuce")) return tropical;
  return nature.is("kind", "climber") ? climbers : nullptr;
}

}  // namespace treegen
