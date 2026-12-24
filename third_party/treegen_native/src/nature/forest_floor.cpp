// What lies and grows on the ground of a wood: fungi, logs, stumps, litter and moss. Ported from
// nature/forest-floor.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

// --- Fungi ------------------------------------------------------------------

// A shelf on a trunk, with rings above and pale below.
void addBracket(Brush& b, int i, double a, double r, const Colour& cap) {
  const V3 centre{0.038 * b.random(), i * 0.048, 0};
  for (const int side : {-1, 1})
    b.patch(b.close ? 15 : 10, b.close ? 36 : 22, 3, [&](double u, double t) -> Brush::Dot {
      const double angle = a * 0.7 + (u - 0.5) * 2.44;
      const double flute = 1 + 0.055 * sin(17 * angle + 2 * t) + 0.031 * sin(33 * angle);
      const V3 at = centre + polar(angle) * ((0.012 + 0.96 * t) * flute * r) +
                    upward * (r * (0.18 * t + 0.071 * sin(6 * angle) * t + side * (0.08 - 0.07 * t)));
      const double x = t + 0.022 * sin(u * 21 + t);
      const double ring =
          b.form == "shelf" ? clamp(0.43 + 0.33 * cos(x * 33) + 0.17 * sin(57 * x) + pow(x, 14)) : pow(t, 6);
      return {at, (side < 0 ? b.base : cap.lerp(b.base, ring)) * (0.58 + 0.55 * t)};
    });
}

// The caps of morels, ink caps and puffballs, which are taller than wide.
void addTallCap(Brush& b, const V3& at, double h, double r, const Colour& colour) {
  const bool is_morel = b.form == "morel", is_ink = b.form == "ink", is_puff = b.form == "puff";
  const double length = is_puff ? 0.38 : 0.29;
  BeadStyle cap{.rows = b.close ? 30 : 17, .cols = b.close ? 40 : 24};
  cap.shape = [=](double z, double x) {
    return is_morel ? 1 - 0.19 * z + 0.089 * sin(13 * x + z * 5) * cos(z * 13)
           : is_ink ? 1 - 0.32 * z + 0.043 * sin(27 * x)
                    : 1 + 0.1 * z;
  };
  cap.paint = [=](double t, double, const Colour& c, const V3&) {
    return is_ink ? Colour("#2a2630").lerp(c, clamp(t * 4)) : c * (0.72 + 0.42 * t);
  };
  b.bead(at + upward * (h * length * 0.79), r, h * length, is_puff ? b.base : colour, cap);
}

// Both sides of a wide cap. Fly agarics have warts on theirs.
void addWideCap(Brush& b, int i, const V3& at, double h, double r, const Colour& colour) {
  const bool is_funnel = b.form == "chanterelle", is_bolete = b.form == "bolete";
  const auto cap = [&](double t, double a, bool is_below) {
    const double flute = 0.68 * sin(a * 6 + i) + 0.32 * cos(a * 13 - 2 * t);
    const double radius = r * (0.003 + 0.997 * t) * (1 + (is_funnel ? 0.13 : 0.035) * flute);
    const double above = is_funnel ? 0.21 * pow(t, 1.5) : (is_bolete ? 0.38 : 0.31) * sqrt(max(0.0, 1 - t * t));
    const double below = (is_funnel ? 0.33 * pow(t, 1.7) - 0.12 : -0.043 * (1 - t)) + 0.024 * sin(a * 52) * (1 - t);
    const double y = (is_below ? below : above) + (0.016 + (is_funnel ? 0.066 : 0.012) * t) * flute * t;
    return at + polar(a) * radius + upward * (h * y);
  };
  for (const bool is_below : {false, true})
    b.patch(b.close ? 19 : 12, b.close ? 64 : 32, 3, [&](double u, double t) -> Brush::Dot {
      const double a = u * tau;
      const double light = is_below ? 0.61 + 0.26 * t + 0.085 * cos(a * 37) : 1.14 - 0.27 * t + 0.06 * sin(a * 6);
      return {cap(t, a, is_below), (is_below ? b.base : colour.lerp(b.base, pow(t, 23) * 0.5)) * light};
    }, true);
  if (b.form != "agaric") return;
  for (int k = 0; k < 43; k++)
    b.bead(cap(sqrt((k + 0.28) / 44) * 0.96, golden * k, false), r * (0.038 + 0.039 * b.rng()), h * 0.022, b.base,
           {.rows = 3, .cols = 6});
}

void fungi(Brush& b) {
  const std::string_view f = b.form;
  const bool is_tall = f == "morel" || f == "ink" || f == "puff";
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, h = i ? 0.52 + 0.41 * b.rng() : 1, r = b.width * h;
    const V3 foot = polar(a, sqrt(double(i)) * b.width * 0.99);
    const Colour cap = b.varied(b.accent);
    if (f == "shelf" || f == "oyster") {
      addBracket(b, i, a, r, cap);
      continue;
    }
    const double shaft = f == "puff" ? 0.34 : is_tall ? 0.51 : f == "bolete" ? 0.57 : 0.76;
    const double thick = (f == "bolete" || f == "puff" ? 0.169 : f == "ink" ? 0.037 : 0.078) * h;
    const auto path = [&](double t) {
      return foot + polar(a) * (h * (0.09 * t + 0.046 * sin(t * PI))) + upward * (t * h * shaft);
    };
    b.sweep(path, [&](double t) { return thick * (1.25 - 0.58 * t + 0.16 * cos(t * 6)); }, b.base,
            {.rows = 9, .cols = b.close ? 14 : 8});
    if (f == "agaric")  // the ring around its stem
      b.sweep([&](double t) { return path(0.62 + 0.17 * t); }, [&](double t) { return thick * (2.06 - 1.22 * t); },
              b.base, {.rows = 4, .cols = 14, .sculpt = [&](const V3& at, const V3&, double t, double x) {
                         return at + upward * (0.017 * h * sin(8 * x) * (1 - t));
                       }});
    if (is_tall) addTallCap(b, path(1), h, r, cap);
    else addWideCap(b, i, path(1), h, r, cap);
  }
}

// --- Timber -----------------------------------------------------------------

// Logs lie along x and stumps stand. Of a root plate only the roots are drawn.
void timber(Brush& b) {
  const std::string_view f = b.form;
  const bool is_hollow = f == "hollow", is_mossy = f == "mossLog", is_log = f == "log" || is_hollow || is_mossy;
  const bool is_root = f == "roots", is_torn = f == "shattered";
  const V3 axis = is_log ? V3{1, 0, 0.13}.normalized() : upward;
  const V3 across = is_log ? V3{-0.13, 0, 1}.normalized() : V3{1, 0, 0};
  const V3 other = axis.cross(across);
  const double radius = is_log ? 0.43 : is_root ? 0.21 : b.width, length = is_log ? b.width : is_root ? 0.24 : 1;
  const V3 start = is_log ? V3{-b.width / 2, radius, 0} : is_root ? V3{0, 0.54, 0} : V3{};
  const auto ring = [&](double a, double t, double share = 1) {
    const double edge = radius * (1 + 0.046 * sin(7 * a + 2 * t) + 0.032 * sin(15 * a) + 0.017 * cos(41 * a + t) +
                                  (is_log ? 0 : 0.41 * pow(1 - t, 4)));
    const double tear = is_torn ? 0.37 : is_log ? 0.09 : 0.012;
    return start + axis * (length * t + tear * (sin(9 * a) + 0.48 * cos(21 * a)) * pow(t, 9) * share) +
           across * (edge * share * cos(a)) + other * (edge * share * sin(a));
  };
  if (!is_root) {
    const int cols = b.close ? 80 : 44;
    b.patch(b.close ? 30 : 17, cols, 0, [&](double u, double t) -> Brush::Dot {
      const double a = u * tau;
      return {ring(a, t), b.base * (0.93 + 0.142 * sin(19 * a + 4 * t) + 0.094 * sin(37 * a - 6 * t))};
    }, true);
    const double inner = is_hollow ? 0.656 : 0.006;
    if (is_hollow)
      b.patch(11, 36, 0, [&](double u, double t) -> Brush::Dot {
        return {ring(tau * u, t, inner), b.base * (0.34 + 0.45 * pow(2 * t - 1, 4))};
      }, true);
    const Colour wood = is_mossy ? Colour("#ab8964") : b.accent;
    for (const int end : {0, 1})
      b.patch(b.close ? 28 : 17, cols, 3, [&](double u, double y) -> Brush::Dot {
        const double r = inner + (1 - inner) * y, a = u * tau;
        return {ring(a, end, r),
                wood.lerp(b.base, pow(r, 13)) * (0.81 + 0.132 * sin(87 * r + sin(5 * a) * r) + 0.082 * sin(33 * r))};
      }, true);
  }
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, t = is_log ? 0.11 + 0.78 * b.rng() : 0.1;
    const V3 from = is_root ? start : ring(a, t, 0.66);
    V3 end;
    if (is_root) {
      const double reach = 0.53 + 0.48 * b.rng();
      end = {cos(a) * reach, 0.56 + 0.51 * sin(a), 0.5 * b.random()};
    } else if (is_log) {
      const double reach = 0.23 * b.random();
      end = from + polar(a) * reach + upward * (0.18 + 0.56 * b.rng());
    } else end = polar(a, radius * (1.55 + b.rng()), 0.02);
    const auto path = [&](double u) {
      return from.lerp(end, u) + across * (0.053 * sin(u * 8) * u) + upward * ((is_root ? 0.087 : 0.06) * sin(u * PI));
    };
    b.sweep(path, [&](double u) { return radius * (is_root ? 0.56 : 0.28) * (1.03 - 0.96 * u); }, b.varied(b.base),
            {.rows = 11});
    if (!is_root && !is_log) continue;
    for (int k = 0; k < 3; k++) {
      const V3 fork = path(0.48 + 0.17 * k);
      b.stem(fork, fork + polar(a + k * golden) * 0.23 + upward * (0.22 * b.random()), 0.031, 0.003, b.base);
    }
  }
  if (!is_mossy) return;
  for (int i = 0; i < 130; i++) {
    const double a = -PI / 2 + b.random() * 0.72;
    const V3 at = ring(a, b.rng());
    const double size = 0.073 + 0.09 * b.rng();
    b.bead(at, size, 0.046, b.varied(b.accent), {.rows = 4, .cols = 7});
  }
}

// --- Litter -----------------------------------------------------------------

// Cones, husks and acorns: something with scales around an axis.
void addCone(Brush& b, int i, const V3& at, double dir, double length) {
  const bool is_cone = b.form == "cones";
  const V3 axis = polar(dir, i % 2 ? 0.94 : 0.45, i % 2 ? 0.341 : 0.89).normalized(), tip = at + axis * length;
  b.stem(at, tip, 0.15, 0.086, b.base);
  if (b.form == "acorns") {
    b.bead(at + axis * (0.54 * length), 0.31, 0.449 * length, b.base, {.axis = axis});
    b.bead(at + axis * (0.25 * length), 0.351, 0.212 * length, b.accent,
           {.axis = axis, .shape = [](double z, double a) { return 1 + 0.028 * cos(26 * a + 54 * z); }});
    return;
  }
  const V3 side = axis.cross(upward).normalized(), other = axis.cross(side);
  const int n = is_cone ? 71 : 6;
  for (int k = 0; k < n; k++) {
    const double t = double(k) / n;
    b.blade(at.lerp(tip, is_cone ? t * 0.94 : 0.1), side * cos(k * golden) + other * sin(k * golden),
            (is_cone ? 0.244 : 0.51) * (0.54 + 0.46 * sin((t + 0.2) * PI * 0.85)), is_cone ? 0.21 : 0.63,
            is_cone ? 0.068 : 0.23, b.varied(b.base.lerp(b.accent, 0.15 + t * 0.53)),
            {.rows = 5, .cols = 4, .tile = 2, .fold = 0.57, .power = 0.5, .flare = 0.71, .axis = axis});
  }
}

void addTwig(Brush& b, const V3& at, double dir, double length, const Colour& colour) {
  const bool is_twig = b.form == "twigs";
  const double r = is_twig ? 0.047 : 0.012;
  const V3 tip = at + polar(dir) * (length * 2.15) + upward * (r * b.random());
  b.stem(at, tip, r, r * 0.24, colour, {.cols = 5});
  for (int j = 0; is_twig && j < 3; j++) {
    const V3 fork = at.lerp(tip, 0.31 + 0.22 * j), side = polar(dir + b.random());
    b.stem(fork, fork + side * (length * 0.73) + upward * (b.rng() * 0.31), r * 0.61, r * 0.1, b.base);
  }
}

void addDeadLeaf(Brush& b, const V3& at, double dir, double length, const Colour& colour) {
  const bool is_maple = b.form == "mapleLitter";
  b.stem(at, at + polar(dir) * -0.31, 0.018, 0.009, b.base);
  for (int k = is_maple ? -2 : 0; k <= (is_maple ? 2 : 0); k++) {
    const double rise = 0.082 * b.random();
    b.blade(at, dir + k * 0.72, length * (is_maple ? 1 - 0.13 * abs(k) : 1.57), rise, is_maple ? 0.25 : 0.49, colour,
            {.rows = b.close ? 26 : 17, .arch = 0.115, .twist = b.random() * 0.64, .ripple = 0.097,
             .edge = [=](double t, double x) { return 0.78 + 0.207 * cos((is_maple ? 28 : 33) * t + 0.86 * x); }});
  }
}

void litter(Brush& b) {
  const std::string_view f = b.form;
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, dir = b.rng() * tau;
    const double reach = (f == "cones" ? 1.27 : b.width) * sqrt(double(i) / b.count) * (0.78 + 0.22 * b.rng());
    const V3 at = polar(a, reach, b.rng() * 0.074);
    const Colour c = b.varied(b.base.lerp(b.accent, b.rng()));
    const double length = 0.65 + b.rng() * 0.44;
    if (f == "cones" || f == "husks" || f == "acorns") addCone(b, i, at, dir, length);
    else if (f == "twigs" || f == "needles") addTwig(b, at, dir, length, c);
    else if (f == "ribbons") {
      const double twist = b.random() * 4, curve = 1.2 * b.random();
      b.blade(at, dir, length * 2.8, 0.053, 0.188, c,
              {.tile = 0, .arch = 0.14, .curve = curve, .twist = twist, .power = 0.27, .ripple = 0.23});
    } else addDeadLeaf(b, at, dir, length, c);
  }
}

void moss(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double r = 0.55 + 0.44 * b.rng();
    const V3 at = polar(i * golden + b.phase, b.width * sqrt(double(i) / b.count), 0.086 * b.rng());
    b.bead(at, r, r * 0.57, b.varied(b.base),
           {.rows = 10, .cols = 14, .shape = [](double z, double a) { return 1 + 0.079 * cos(a * 9 + z * 8); }});
    for (int k = 0; k < 96; k++) {
      const double q = sqrt(k / 97.0);
      const V3 foot = at + polar(k * golden) * (r * q) + upward * (r * 0.56 * sqrt(1 - q * q));
      const double h = 0.084 + b.rng() * 0.108;
      b.blade(foot, k * golden, 0.088, h, 0.047, b.varied(b.base.lerp(b.accent, b.rng())), {.rows = 4, .cols = 2});
      if (b.form != "haircap" || k % 13) continue;
      const double lean = 0.18 * b.random();
      const V3 tip = foot + polar(k) * lean + upward * (0.51 + b.rng() * 0.42);
      b.stem(foot, tip, 0.008, 0.004, Colour("#974731"));
      b.bead(tip, 0.032, 0.061, Colour("#c58b45"), {.rows = 4, .cols = 5});
    }
  }
}

}  // namespace

Form forestFloorForm(const Row& nature) {
  if (nature.is("kind", "fungus")) return fungi;
  if (nature.is("kind", "moss")) return moss;
  if (nature.is("kind", "debris")) return nature.text("traits").starts_with("deadwood") ? timber : litter;
  return nullptr;
}

}  // namespace treegen
