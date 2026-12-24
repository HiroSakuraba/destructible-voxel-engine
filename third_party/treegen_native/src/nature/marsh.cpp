// Plants of salt marshes and wet ground: glasswort, purslane, sea holly, sea lavender, sedge, papyrus, rush and
// horsetail. Ported from nature/marsh.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// Fleshy joints that fork in pairs.
void addJoints(Brush& b, const V3& root, const V3& dir, int n, double size) {
  V3 from = root;
  for (int j = 0; j < n; j++) {
    const V3 to = from + dir * (3.28 * size);
    b.sweep([&](double t) { return from.lerp(to, t); },
            [&](double t) { return size * (0.7 + 0.37 * t + 0.156 * sin(t * PI) - 0.414 * pow(t, 7)); },
            b.base.lerp(b.accent, square(double(j) / n) * 0.98), {.rows = 5, .cols = b.close ? 9 : 6, .tile = 3});
    if (n >= 7 && j > 1 && j < n - 2 && j % 2 == 0)
      for (int k = 0; k < 2; k++) {
        const V3 side = polar(j * golden + PI * k, 0.535, 0.86);
        addJoints(b, from, (side + dir * 0.76).normalized(), n - j - 1, size * 0.714);
      }
    from = to;
  }
}

// Pairs of thick leaves along a creeping shoot, and a flower at its end.
void dressPurslane(Brush& b, const Brush::Path& path, double a) {
  for (int j = 0; j < 11; j++) {
    const V3 at = path((j + 0.6) / 11);
    for (const int side : {-1, 1}) {
      const V3 dir = polar(a + side * 1.08, 0.76, 0.65).normalized();
      BeadStyle leaf{.axis = dir, .shape = [](double z, double) { return 1 + 0.46 * z; }};
      leaf.paint = [&](double t, double, const Colour& c, const V3&) { return c.lerp(b.accent, 0.47 * pow(t, 8)); };
      b.bead(at + dir * 0.132, b.width, 0.147, b.varied(b.base), leaf);
    }
  }
  b.bloom(path(1), 0.104, b.accent, 5, 1, 0.48);
}

// A cone of florets above a ruff of spines.
void addHollyHead(Brush& b, const V3& at, double dir) {
  for (int l = 0; l < 9; l++) {
    const double rise = 0.015 + 0.041 * b.random();
    b.blade(at, dir + tau * l / 9, 0.128, rise, 0.046, b.base.lerp(b.accent, 0.48),
            {.rows = 10, .cols = 4, .fold = 0.45, .flare = -0.85,
             .edge = [](double t, double) { return 0.71 + 0.41 * pow(cos(t * 5 * PI), 6); }});
  }
  const V3 top = at + upward * 0.078;
  b.bead(top, 0.062, 0.099, b.accent);
  for (int n = 0; n < 71; n++) {
    const double y = 2.0 * n / 71 - 1;
    const V3 d = polar(golden * n, sqrt(1 - y * y), y);
    const V3 root = top + d * 0.061 + upward * (y * 0.03);
    b.stem(root, root + d * 0.022, 0.013, 0.0014, b.accent.lerp(Colour("#e3edff"), 0.4 * b.rng()), {.cols = 4});
  }
}

// Four twigs with small flowers along both sides.
void addLavenderSpray(Brush& b, const V3& at, double dir) {
  for (int m = 0; m < 4; m++) {
    const V3 tip = at + polar(dir + m * golden) * (0.052 + b.rng() * 0.034) + upward * 0.049;
    b.stem(at, tip, 0.0029, 0.0016, b.base);
    for (int n = 0; n < 6; n++)
      b.bead(at.lerp(tip, (n + 0.52) / 6) + polar(n * golden) * 0.009, 0.013, 0.022, b.varied(b.accent, 0.63),
             {.rows = 3, .cols = 5, .shape = [](double z, double) { return 1 + 0.54 * z; }});
  }
}

void saltmarsh(Brush& b) {
  const bool is_glasswort = b.form == "glasswort", is_purslane = b.form == "purslane", is_holly = b.form == "eryngium";
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, k = sqrt(double(i) / b.count);
    const double h = (0.74 + 0.28 * b.rng()) * (1 - 0.28 * k);
    if (is_glasswort) {
      const int joints = 9 + int(5 * b.rng());
      addJoints(b, polar(a, k * 0.193), polar(a, k * 0.91, 1).normalized(), joints, b.width);
      continue;
    }
    const Brush::Path path = [&](double t) {
      return polar(a + 0.097 * sin(i + t * 6), k * 0.193 + t * (is_purslane ? 1.09 : 0.59 * k),
                   is_purslane ? 0.032 + t * 0.148 + 0.036 * sin(9 * t) : t * h);
    };
    b.sweep(path, [&](double t) { return (is_purslane ? 0.021 : 0.014) * (1 - 0.58 * t); },
            is_purslane ? Colour("#aa4440") : b.base, {.rows = 11, .cols = 6});
    if (is_purslane) {
      dressPurslane(b, path, a);
      continue;
    }
    for (int j = 0; j < 6; j++) {
      const double t = j / 6.0, length = b.width * (is_holly ? 3.07 : 4.8) * (1.02 - 0.46 * t);
      LeafStyle leaf{.rows = b.close ? 21 : 14, .arch = length * 0.33, .fold = is_holly ? 0.47 : 0.18,
                     .flare = is_holly ? 0.14 : 0.74, .ripple = 0.067};
      if (is_holly) leaf.edge = [](double t, double) { return 0.81 + 0.58 * pow(abs(cos(t * PI * 5)), 8); };
      leaf.paint = [](double, double x, const Colour& c) { return c * (1 + 0.58 * pow(x, 6)); };
      b.blade(path(is_holly ? 0.049 + t * 0.653 : 0.033 * t), a + j * golden, length, 0.21 * length, b.width, b.base,
              leaf);
    }
    const int heads = is_holly ? 3 : 9;
    for (int j = 0; j < heads; j++) {
      const double dir = a + j * golden;
      const V3 node = path(0.59 + 0.39 * j / heads);
      const double reach = j == 0 ? 0.003 : 0.14 + 0.09 * b.rng();
      const V3 at = node + polar(dir) * reach + upward * (j == 0 ? h * 0.44 : 0.11);
      b.stem(node, at, 0.0069, 0.0043, b.base);
      if (is_holly) addHollyHead(b, at, dir);
      else addLavenderSpray(b, at, dir);
    }
  }
}

// The mop of threads on top of a papyrus, some of which fork at their ends.
void addPapyrusHead(Brush& b, const V3& at, double a) {
  for (int j = 0; j < 86; j++) {
    const double d = a + j * golden, k = j / 86.0;
    const double length = b.width * (1 - 0.65 * k) * (0.77 + 0.25 * b.rng());
    LeafStyle thread{.rows = b.close ? 12 : 8, .cols = 2};
    thread.arch = length * (0.23 + 0.21 * b.rng());
    thread.curve = 0.05 * b.random();
    const V3 end = b.blade(at, d, length, b.width * (1.19 * k - 0.54), 0.0022, j % 3 ? b.base : b.accent, thread);
    if (j % 4 == 0)
      for (int l = -1; l <= 1; l++) b.blade(end, d + 0.62 * l, 0.034, 0.026, 0.0043, b.accent, {.rows = 3, .cols = 2});
  }
  for (int j = 0; j < 4; j++) b.blade(at, a + j * 1.57, b.width, -0.25, 0.014, b.base, {.arch = 0.071, .flare = -0.56});
}

// Long leaves from the foot, and catkins that hang from the bent stalk.
void dressSedge(Brush& b, const Brush::Path& path, const V3& foot, double a) {
  for (int j = 0; j < 10; j++) {
    const double k = j / 10.0;
    b.blade(foot, a + j * golden, 0.64 - 0.31 * k, 0.26 * k + 0.1, b.width, b.base,
            {.rows = b.close ? 18 : 11, .arch = 0.21 + 0.22 * k, .fold = 0.73, .twist = b.random() * 0.48});
  }
  for (int j = 0; j < 5; j++) {
    const V3 at = path(0.672 + j * 0.081), dir = polar(a + j * golden);
    b.sweep(
        [&](double t) { return at + dir * (0.103 * sin(t * 1.94)) + upward * (-0.253 * t * t); },
        [](double t) { return 0.002 + 0.012 * pow(sin(PI * t), 0.69); }, b.accent,
        {.rows = b.close ? 31 : 19, .cols = 6, .tile = 3, .paint = [](double t, double, const Colour& c, const V3&) {
           return c * (0.78 + 0.26 * cos(17 * PI * t));
         }});
  }
}

// Rings of thin spurs at every joint of a horsetail.
void addSpurs(Brush& b, const Brush::Path& path, double a) {
  const double r = b.width;
  for (int j = 1; j <= 10; j++) {
    const double t = j / 11.0;
    const V3 at = path(t);
    const int spurs = 5 + j % 4;
    b.stem(at, path(t + 0.018), r * 1.34, r * 1.21, b.accent, {.cols = 8});
    for (int k = 0; k < spurs; k++) {
      const double reach = (0.127 + 0.037 * b.random()) * (1 - 0.7 * t), rise = 0.102 + 0.072 * b.rng();
      b.stem(at, at + polar(tau * k / spurs + 0.36 * j + a) * reach + upward * rise, r * 0.35, r * 0.049, b.base,
             {.cols = 4});
    }
  }
}

void marshes(Brush& b) {
  const bool is_sedge = b.form == "pendula", is_papyrus = b.form == "papyrus", is_rush = b.form == "rush";
  if (!is_sedge && !is_papyrus && !is_rush && b.form != "horsetail") return saltmarsh(b);
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, q = sqrt((i + 0.5) / b.count);
    const double h = (0.78 + 0.28 * b.rng()) * (1 - (is_rush ? 0.35 : 0.21) * q);
    const V3 foot = polar(a, q * (is_rush ? 0.114 : is_sedge || is_papyrus ? 0.177 : 0.32));
    const Brush::Path path = [&](double t) {
      return foot + polar(a) * (q * t * t * (is_sedge ? 0.572 : is_papyrus ? 0.374 : 0.234)) +
             upward * (h * t * (1 - (is_sedge ? 0.53 : 0.092) * pow(t, 5)));
    };
    const double r = is_papyrus ? 0.0091 : is_sedge ? 0.005 : b.width;
    b.sweep(path, [&](double t) { return r * (1 - (is_rush ? 0.99 * pow(t, 5) : 0.45 * t)); }, b.varied(b.base),
            {.rows = b.close ? 19 : 12, .cols = b.close ? 8 : 5,
             .paint = [](double t, double x, const Colour& c, const V3&) {
               return c * (0.58 + t * 0.52 + 0.093 * cos(4 * x));
             }});
    if (is_papyrus) addPapyrusHead(b, path(1), a);
    else if (is_sedge) dressSedge(b, path, foot, a);
    else if (!is_rush) {
      addSpurs(b, path, a);
      if (i % 2 == 0) b.bead(path(1), 0.018, 0.047, b.accent);
    } else if (i % 3 == 0)
      for (int j = 0; j < 9; j++) {
        const V3 at = path(0.73);
        const double reach = 0.026 * b.rng() + 0.024, rise = 0.073 * b.rng();
        const V3 end = at + polar(a + golden * j) * reach + upward * rise;
        b.stem(at, end, 0.0018, 0.0011, b.base);
        b.bead(end, 0.006, 0.012, b.varied(b.accent));
      }
  }
}

}  // namespace

Form marshForm(const Row& nature) { return nature.is("collection", "marshes") ? marshes : nullptr; }

}  // namespace treegen
