// Mosses, liverworts and lichens. Ported from nature/carpets.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::max, std::pow, std::sin, std::sqrt;

// Successive forks on the two sides of the stem are offset in height and azimuth, so that the silhouette remains
// branched from more than one direction.
void addTuft(Brush& b, const V3& root, double a, double length, double r, int depth, double lean, const Colour& tint) {
  const double bend = b.random() * 0.43;
  const auto path = [&](double t) {
    return root + polar(a + bend * t) * (lean * length * t) + upward * (length * t * (1 + 0.08 * sin(t * PI)));
  };
  b.sweep(path, [&](double t) { return r * (1 - (depth ? 0.38 : 0.95 * t * t) * t); }, tint,
          {.rows = b.close ? 6 : 4, .cols = b.close ? 7 : 5, .tile = 3,
           .paint = [&](double t, double, const Colour&, const V3&) {
             return tint.lerp(b.accent, t * (depth ? 0.28 : 0.93));
           }});
  if (!depth) return;
  for (int i = 0; i < (depth == 2 ? 3 : 2); i++) {
    const double angle = a + golden * i + 0.57 * b.random();
    const V3 from = path(i ? 0.74 + 0.15 * b.rng() : 1);
    const double reach = length * (0.51 + 0.34 * b.rng()), slope = 0.41 + 0.52 * b.rng();
    addTuft(b, from, angle, reach, r * 0.68, depth - 1, slope, tint.lerp(b.accent, 0.28));
  }
}

namespace {

// A lichen of overlapping lobes, with cups in its middle if it is a shield lichen.
void addLobes(Brush& b, const V3& foot, double a, double r, bool is_shield) {
  const int n = is_shield ? 20 : 4;
  for (int j = 0; j < n; j++) {
    const double dir = a + (is_shield ? j * golden : (j - 1.5) * 0.74);
    const double size = r * (1 + 0.18 * b.random()) * (is_shield ? 1 - 0.64 * j / n : 1.52);
    b.blade(foot, dir, size, size * (is_shield ? 0.072 + j * 0.004 : 0.16), size * (is_shield ? 0.259 : 0.44), b.base,
            {.rows = b.close ? 21 : 14, .cols = b.close ? 10 : 6, .tile = 3, .arch = size * 0.091, .fold = 0.13,
             .twist = 0.31 * b.random(), .power = 0.55, .flare = 0.63, .ripple = 0.148,
             .edge = [](double t, double x) { return 1 + 0.185 * sin(7 * PI * t + 2 * x) + 0.093 * cos(14 * PI * t); },
             .paint = [&](double t, double x, const Colour& c) {
               return c.lerp(b.accent, 0.123 + 0.72 * pow(abs(x), 3) + 0.08 * cos(14 * x + t * 13));
             }});
  }
  for (int j = 0; is_shield && j < 13; j++) {
    const V3 at = foot + polar(a + j * golden) * (sqrt(j / 13.0) * 0.47 * r) + upward * (r * 0.117);
    const double radius = r * (0.048 + 0.061 * b.rng());
    b.bead(at, radius, radius * 0.55, b.base,
           {.shape = [](double z, double) { return 1 + 0.61 * z; },
            .paint = [&](double t, double, const Colour& c, const V3&) {
              return c.lerp(b.accent, max(0.0, 1 - abs(t - 0.636) * 5));
            }});
  }
}

// Flat lobes on the ground, and an umbrella above every third of them.
void addLiverwort(Brush& b, int i, const V3& foot, double a, double r, double h, const Colour& tint) {
  for (int j = -1; j <= 1; j++)
    b.blade(foot, a + j * 1.17, r * 2.7, 0.056, r * 0.86, tint,
            {.rows = b.close ? 18 : 11, .arch = 0.07, .fold = 0.26, .power = 0.42, .flare = 0.69, .ripple = 0.13,
             .edge = [](double t, double) { return 1 + 0.21 * sin(6 * PI * t); }, .paint = [&](double, double x,
                          const Colour& c) { return c.lerp(b.accent, 0.49 * max(0.0, 1 - 4 * abs(x))); }});
  if (i % 3) return;
  const V3 top = foot + polar(a) * 0.18 + upward * h;
  b.stem(foot, top, 0.021, 0.014, b.accent);
  b.patch(7, b.close ? 64 : 40, 1, [&](double u, double t) -> Brush::Dot {
    const double d = u * tau, l = (0.012 + t) * (0.56 + 0.44 * pow(cos(4 * d), 4));
    return {top + polar(d) * (0.249 * l) + upward * (-0.126 * l * l), b.accent.lerp(tint, t * 0.78)};
  }, true);
}

// A creeping stem with side shoots like a feather.
void addFeather(Brush& b, int i, const V3& foot, double a, double h, const Colour& tint) {
  for (int j = 0; j < 9; j++)
    b.blade(foot, a + j * golden, 0.55, 0.267, 0.118, tint,
            {.rows = 5, .cols = 2, .edge = [](double t, double) { return 0.74 + 0.26 * sin(t * 7 * PI); }});
  const auto path = [&](double t) {
    return foot + polar(a + 0.33 * sin(3 * t + i)) * (1.65 * t) + upward * (h * (t + 0.25 * sin(t * PI)));
  };
  b.sweep(path, [](double t) { return 0.024 * (1 - 0.9 * t); }, tint, {.rows = 11, .cols = 5});
  for (int j = 0; j < 29; j++) {
    const double t = (j + 0.8) / 30, size = 0.36 * (1 - t * t);
    b.blade(path(t), a + (j % 2 ? 1 : -1) * 1.06, size, 0.071, 0.064 * (1 - 0.62 * t),
            tint.lerp(b.accent, 0.23 + 0.59 * t),
            {.rows = b.close ? 15 : 9, .cols = 2, .arch = size * 0.29, .fold = 0.51, .edge = [](double v, double) {
               return 0.64 + 0.37 * sin(9 * PI * v);
             }});
  }
}

// Stalks with red fruit on top.
void addSoldier(Brush& b, int i, const V3& foot, double a, double r, double h, const Colour& tint) {
  const auto path = [&](double t) {
    return foot + polar(a) * (t * (0.087 + 0.07 * sin(t * 4 + i))) + upward * (t * h);
  };
  b.sweep(path, [&](double t) { return r * (0.76 - 0.26 * sin(t * PI) + 0.41 * pow(t, 6)); }, tint,
          {.rows = 9, .cols = 8});
  for (int j = 0; j < 5; j++)
    b.bead(path(1) + polar(a + j * golden) * (r * 0.79), r * 0.594, r * (0.43 + 0.31 * b.rng()), b.accent,
           {.rows = 4, .cols = 7});
  for (int j = 0; j < 9; j++)
    b.blade(path(0.15 * b.rng()), a + j * golden, 0.256, 0.118, 0.065, tint, {.rows = 5, .cols = 2, .fold = 0.52});
}

// A shaded cushion unites the tufts. The exposed tips catch the light.
void addCushion(Brush& b, int i, const V3& foot, double a, double r, double h, const Colour& tint) {
  const bool is_silver = b.form == "bryum";
  const double height = h * (is_silver ? 0.475 : 0.71);
  const V3 top = foot + upward * height;
  b.bead(foot + upward * (height * 0.48), r * (is_silver ? 1.49 : 1.27), height * 0.56, tint,
         {.rows = 7, .cols = 9, .shape = [](double z, double) { return 1 + 0.12 * z; }});
  for (int j = 0; !is_silver && j < 7; j++) {
    const V3 end = top + polar(a + j * golden) * (r * 1.43) + upward * (-r * 0.86);
    b.stem(top, end, 0.041, 0.031, tint);
    for (int k = 0; k < 5; k++)
      b.bead(top.lerp(end, (k + 1) / 5.0), 0.061, 0.089, b.varied(tint.lerp(b.accent, 0.57)), {.rows = 3, .cols = 5});
  }
  for (int j = 0; j < (is_silver ? 18 : 13); j++) {
    const double t = j / 18.0;
    b.blade(top + upward * ((t - 0.76) * r), j * golden + a, r * (1.58 - t), r * (0.34 + t), r * 0.39,
            tint.lerp(b.accent, 0.26 + t * 0.71), {.rows = 5, .cols = 2, .arch = 0.051, .fold = 0.56});
  }
  if (!is_silver || i % 5) return;
  const V3 end = top + polar(a) * 0.143 + upward * (h * 0.79);
  b.stem(top, end, 0.012, 0.006, tint);
  b.bead(end, 0.043, 0.091, b.accent, {.axis = polar(a, 0.41, 0.912).normalized()});
}

void carpets(Brush& b) {
  const std::string_view f = b.form;
  const bool is_lobed = f == "lungwort", is_shield = f == "shield", is_feather = f == "feather",
             is_tuft = f == "reindeer";
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, q = sqrt(double(i) / b.count), r = b.width * (1 + 0.24 * b.random());
    const V3 foot = polar(a, q * (is_shield ? 1.1 : is_feather ? 0.579 : is_lobed ? 0.937 : is_tuft ? 0.72 : 1.01));
    const double h = (1 - 0.25 * q) * (0.68 + 0.32 * b.rng());
    const Colour tint = b.varied(b.base, 0.59);
    if (is_tuft) {
      addTuft(b, foot, a, h * 0.392, 0.05, 4, q * 0.66, tint);
      addTuft(b, foot, a + 2, h * 0.239, 0.041, 3, 0.94, tint);
    } else if (is_shield || is_lobed) addLobes(b, foot, a, r * (is_lobed ? 2.5 : 1), is_shield);
    else if (f == "marchantia") addLiverwort(b, i, foot, a, r, h, tint);
    else if (is_feather) addFeather(b, i, foot, a, h, tint);
    else if (f == "soldiers") addSoldier(b, i, foot, a, r, h, tint);
    else addCushion(b, i, foot, a, r, h, tint);
  }
}

}  // namespace

Form carpetForm(const Row& nature) { return nature.is("collection", "carpets") ? carpets : nullptr; }

}  // namespace treegen
