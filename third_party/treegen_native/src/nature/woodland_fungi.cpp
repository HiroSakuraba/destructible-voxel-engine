// Unusual fungi: cups, stars, shelves, corals and a mane of spines. Ported from nature/woodland-fungi.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// A closed section from the foot, over the rim and back to the bowl. Bird's nests hold small eggs.
void addCup(Brush& b, const V3& root, double a, double r, double h, bool is_nest) {
  const V3 at = root + upward * (h * (is_nest ? 0.046 : 0.13));
  const double wall = is_nest ? 0.13 : 0.089;
  b.stem(root, at, r * 0.25, r * 0.313, b.base);
  b.patch(b.close ? 32 : 20, b.close ? 60 : 32, 3, [&](double u, double t) -> Brush::Dot {
    const double theta = tau * u, k = 1 - abs(2 * t - 1);
    const bool is_outside = t < 0.5;
    const double ripple = is_nest ? 0.039 * cos(19 * theta) : 0.081 * cos(5 * theta + a) + 0.044 * sin(11 * theta - a);
    const double span =
        r * (0.006 + pow(k, 0.42) * (0.92 + 0.08 * k + ripple) * (is_outside ? 1 : 1 - wall * pow(1 - k, 0.3)));
    const double y = h * (0.69 * pow(k, is_nest ? 1 : 1.63) + (is_outside ? 0 : 0.14 * (1 - k)) + 0.13 * ripple);
    const Colour edge = (is_outside ? b.base : b.accent).lerp(Colour("#f4d4ad"), pow(k, 15) * 0.73);
    return {at + polar(theta) * span + upward * (y + 0.072 * span * cos(a + theta)),
            edge * (0.45 + 0.67 * k + (is_nest ? 0.12 * cos(19 * theta) : 0))};
  }, true);
  for (int j = 0; is_nest && j < 5; j++) {
    const V3 egg = at + polar(j * golden) * (r * 0.26 * sqrt(double(j))) + upward * (h * (0.35 + 0.08 * b.rng()));
    b.bead(egg, r * 0.235, h * 0.084, b.varied(Colour("#aba691")),
           {.axis = polar(j * golden, 0.37, 0.929).normalized(), .rows = 5, .cols = 9});
  }
}

// Wavy brackets on top of each other.
void addShelf(Brush& b, int j) {
  const double a = b.phase + j * golden + 0.16 * b.random(), size = b.width * (0.71 + 0.35 * b.rng());
  const V3 root = polar(a, 0.085, j * 0.052);
  b.patch(b.close ? 28 : 18, b.close ? 52 : 32, 3, [&](double u, double t) -> Brush::Dot {
    const double d = a + (u - 0.5) * 2.538, k = 1 - abs(2 * t - 1);
    const double fold = 0.16 * sin(5 * d) + 0.041 * cos(21 * d + k);
    const Colour c =
        t < 0.5 ? b.base.lerp(b.accent, clamp(0.18 + 0.12 * cos(k * 31 + fold * 3) + pow(k, 6))) : b.accent;
    return {root + polar(d) * (size * (0.009 + k * (1 + fold))) +
                upward * (size * (k * (0.19 + fold * 0.53) + 0.082 * sin(2 * PI * t))),
            c * (0.5 + k * 0.57)};
  });
}

// A ball with a mouth on a star of lobes.
void addEarthstar(Brush& b, int i, const V3& root, double a, double r) {
  const V3 middle = root + upward * (r * 0.78);
  const int lobes = 7 + i;
  for (int j = 0; j < lobes; j++)
    b.blade(middle, a + j * tau / lobes, r * 2.45, -r * 0.74, r * 0.78, b.base,
            {.rows = 14, .cols = 6, .arch = r * 0.536, .fold = 0.31, .twist = b.random() * 0.37, .ripple = 0.065,
             .edge = [](double t, double) { return 1.51 - t; },
             .paint = [&](double, double x, const Colour& c) { return c.lerp(b.accent, 0.56 * pow(x, 4)); }});
  b.bead(middle + upward * (r * 0.925), r, r * 0.898, b.accent,
         {.rows = b.close ? 21 : 14, .cols = b.close ? 28 : 18, .shape = [](double z, double) { return 1 - 0.16 * z; },
          .paint = [](double t, double x, const Colour& c,
                      const V3&) { return c * (0.71 + 0.32 * t + 0.064 * cos(x * 8)); }});
  const V3 top = middle + upward * (r * 1.77);
  b.sweep([&](double t) { return top + upward * (r * t * 0.34); }, [&](double t) { return r * (0.374 - 0.213 * t); },
          b.base, {.rows = 6, .cols = 19, .tile = 3});
  b.bead(top + upward * (r * 0.345), r * 0.142, r * 0.025, Colour("#382b23"));
}

// Long soft spines that hang from a ball.
void addMane(Brush& b, const V3& centre, double r) {
  b.bead(centre, r, r * 0.82, b.base,
         {.rows = 12, .cols = 18, .shape = [](double z, double x) { return 1 + 0.068 * sin(x * 5 + z * 7); }});
  for (int j = 0; j < 142; j++) {
    const double y = 1.78 * j / 142 - 1;
    const V3 d = polar(j * golden), at = centre + d * (r * sqrt(1 - y * y) * 0.912) + upward * (0.81 * y * r);
    const double length = (0.62 + 0.36 * b.rng() - 0.32 * y) * r;
    b.sweep([&](double t) { return at + d * (length * 0.267 * sin(t * 1.74)) + upward * (-length * t); },
            [&](double t) { return r * 0.116 * (1 - 0.972 * t * t); }, b.varied(b.accent, 0.17),
            {.rows = b.close ? 7 : 4, .cols = b.close ? 7 : 4, .tile = 2});
  }
}

// A cap that is as wavy below as above.
void addWavyCap(Brush& b, int i, const V3& at, double r) {
  b.patch(b.close ? 24 : 16, b.close ? 72 : 36, 3, [&](double u, double t) -> Brush::Dot {
    const double d = u * tau, k = 1 - abs(2 * t - 1), rim = 0.097 * cos(d * 5 + i) + 0.049 * sin(d * 11);
    const double gills = t > 0.5 ? 0.054 * sin(d * 17) : 0;
    return {at + polar(d) * (r * (0.008 + k * (1 + rim))) +
                upward * (r * (0.34 * k + 0.23 * sin(t * tau) + k * rim + gills)),
            (t < 0.5 ? b.accent : b.base) * (0.91 + 0.32 * k + gills * 4)};
  }, true);
}

void woodlandFungi(Brush& b) {
  const std::string_view f = b.form;
  for (int i = 0; i < b.count; i++) {
    if (f == "sulphur") {
      addShelf(b, i);
      continue;
    }
    const double a = b.phase + golden * i, q = sqrt(double(i) / b.count);
    const double h = (1 - 0.34 * q) * (0.86 + 0.22 * b.rng()), r = b.width * h;
    if (f == "violet") addTuft(b, polar(a, 0.274 * q), a, h * 0.41, r, 4, q * 0.64, b.base);
    else if (f == "elfcup") addCup(b, polar(a, b.width * sqrt(double(i)) * 1.19), a, r, h * 0.71, false);
    else if (f == "nest") addCup(b, polar(a, b.width * sqrt(double(i)) * 1.19), a, r, h, true);
    else if (f == "earthstar") addEarthstar(b, i, polar(a, q * 1.35), a, r);
    else if (f == "mane") addMane(b, polar(a, q * 0.475, 0.73 - 0.371 * q), r);
    else if (f == "spindle") {
      const V3 root = polar(a, q * 0.31);
      const double reach = 0.29 * q + 0.18 * b.rng();
      b.sweep([&](double t) { return root + polar(a + 0.36 * sin(5 * t + i)) * (t * reach) + upward * (h * t); },
              [&](double t) { return r * (0.59 + 0.71 * sin(t * PI * 0.78)) * (1 - 0.984 * pow(t, 8)); }, b.base,
              {.rows = b.close ? 21 : 12, .cols = b.close ? 9 : 6, .tile = 3,
               .paint = [&](double t, double, const Colour& c, const V3&) { return c.lerp(b.accent, t); }});
    } else {
      const V3 root = polar(a, q * 0.71);
      const auto path = [&](double t) {
        return root + polar(a + 0.32 * sin(t * 3)) * (q * 0.26 * t) + upward * (h * 0.82 * t);
      };
      b.sweep(path, [&](double t) { return r * (0.093 + 0.046 * sin(3 * t)); }, b.base, {.rows = 9, .cols = 8});
      addWavyCap(b, i, path(1), r);
    }
  }
}

}  // namespace

Form woodlandFungusForm(const Row& nature) {
  return nature.is("collection", "woodlandFungi") ? woodlandFungi : nullptr;
}

}  // namespace treegen
