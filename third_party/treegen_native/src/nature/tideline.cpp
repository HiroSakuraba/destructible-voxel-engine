// What the sea leaves behind: shells, barnacles, driftwood and wrack. Ported from nature/tideline.js.
#include "nature/forms.hpp"

namespace treegen {

using std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

// Scallops are a single fan. Cockles and mussels have two halves that meet.
void addValves(Brush& b, const V3& foot, double angle, double size) {
  const bool is_fan = b.form == "scallop", is_mussel = b.form == "mussel";
  const double length = size * (is_fan ? 1.7 : is_mussel ? 3.45 : 1.84);
  const int ribs = is_fan ? 15 : is_mussel ? 2 : 21;
  const double rise = is_mussel ? 0.32 + 0.64 * b.rng() : 0.076;
  const V3 forward = polar(angle, cos(rise), sin(rise)), side = polar(angle + PI / 2), normal = side.cross(forward);
  const Colour tint = b.varied(b.base, 0.58);
  const double phase = b.rng() * tau;
  const bool is_flipped = is_fan && b.random() < -0.36;
  for (const int sign : {1, -1}) {
    if (is_fan && sign < 0) break;
    b.patch(b.close ? 32 : 18, b.close ? 84 : 48, 3, [&](double u, double t) -> Brush::Dot {
      const double x = 2 * u - 1, rib = 0.5 + 0.5 * cos(u * tau * ribs);
      const double ripple = (is_mussel ? 0.014 : 0.066) * (rib - 0.5);
      const double span = pow(t, is_fan ? 0.86 : 0.55), breadth = is_fan ? 0.67 : is_mussel ? 0.262 : 0.594;
      const double y = is_fan ? 0.31 * span * (1 - x * x) * (0.42 + 0.58 * cos(t * 2.1))
                              : 0.206 * sqrt(max(0.0, sin(t * PI))) * (1 - x * x);
      const double w = is_fan ? span * (1.21 - 0.23 * t) + 0.2 * max(0.0, 1 - 6 * t)
                              : pow(0.001 + sin(PI * t), 0.43) * (0.56 + t * 0.52);
      const double z = t * (1 - (is_fan ? 0.36 : 0.097) * x * x + ripple * 0.51);
      const V3 at = foot + forward * (length * z) + side * (length * breadth * x * w) +
                    normal * (length * (sign * (y + w * ripple) * (is_flipped ? -1 : 1) + (is_fan ? 0.044 : 0.164)));
      const double bands = sin(79 * t + 1.4 * sin(7 * u) + phase);
      const double mark = clamp(0.12 + 0.31 * rib + 0.13 * bands + 0.44 * pow(t, 7) + 0.08 * cos(u * 24));
      return {at, tint.lerp(b.accent, mark) * ((0.62 + 0.54 * t) * (is_mussel ? 0.87 : 1))};
    });
  }
}

// Logarithmic whorls around an inclined axis. The tube remains open at its last turn. A flared and darkened inner
// lip gives the aperture depth.
void addSpiral(Brush& b, const V3& foot, double a, double r, bool is_long) {
  const V3 side = polar(a + PI / 2);
  const double slope = is_long ? -0.219 : 0.414;
  const V3 axis = polar(a, cos(slope), sin(slope)), cross = side.cross(axis);
  const auto profile = [&](double t, double u, double inner) {
    const double growth = is_long ? 0.092 + 0.908 * t : pow(14, t - 1);
    const double theta = (is_long ? 9 : 3.45) * t * tau + (is_long ? b.phase : 1.39 - 0.45 * tau);
    const V3 out = side * cos(theta) + cross * sin(theta);
    const V3 path = foot + axis * ((is_long ? -8.72 * (0.076 * t + 0.462 * t * t) : 1.65 * (1 - growth)) * r) +
                    upward * (r * (is_long ? 0.068 : 1.04));
    const double ridge = is_long ? 0.032 * cos(14 * theta) : 0.014 * sin(41 * theta);
    const double span = (is_long ? 0.627 : 0.693) * r * growth * (1 + 0.16 * pow(t, 33) + ridge) * inner;
    return path + out * (r * growth * (0.748 + ridge) + span * cos(u)) +
           axis * (sin(u) * span * (is_long ? 0.89 : 1.059));
  };
  const int cols = b.close ? 32 : 18;
  b.patch(is_long ? (b.close ? 289 : 180) : b.close ? 146 : 94, cols, 3, [&](double u, double t) -> Brush::Dot {
    const double line = 0.5 + 0.5 * cos(tau * (6 * u + 0.12 * sin(27 * t) + 0.09 * sin(46 * t)));
    const double mark = clamp(0.24 + 0.32 * line + 0.12 * cos(t * tau * 34) + 0.35 * pow(t, 26));
    return {profile(t, u * tau, 1), b.base.lerp(b.accent, mark) * (0.66 + 0.42 * t)};
  }, true);
  b.patch(8, cols, 3, [&](double u, double t) -> Brush::Dot {
    return {profile(1 - 0.071 * t, u * tau, 1 - 0.183 * sqrt(t)), b.accent * (1 - 0.947 * pow(t, 0.56))};
  }, true);
}

// Outside and inside of a small cone of six plates.
void addBarnacle(Brush& b, const V3& at, double r, double h, double seed) {
  b.patch(b.close ? 18 : 12, b.close ? 48 : 30, 3, [&](double u, double t) -> Brush::Dot {
    const double a = u * tau, k = sin(PI * t), split = pow(0.5 + 0.5 * cos(a * 6 + seed), 8);
    const double wide = t < 0.5 ? 1 - 0.61 * t - 0.74 * t * t : 0.51 - 0.271 * (t - 0.5);
    const double rise = h * (k * (1 - 0.259 * split) + 0.099 * sin(5 * a + seed) * k);
    return {at + polar(a) * (r * wide * (1 - 0.17 * split + 0.073 * cos(a * 19))) + upward * rise,
            b.base.lerp(b.accent, t < 0.5 ? k * k : 0.22) * ((0.83 - 0.49 * split) * (t > 0.5 ? 0.19 : 1))};
  }, true);
  b.bead(at + upward * (h * 0.62), r * 0.318, h * 0.134, b.base * 0.29, {.rows = 4, .cols = 8});
}

void driftwood(Brush& b) {
  const double w = b.width;
  const auto path = [&](double t) {
    return V3{(t - 0.5) * 3.46, 0.18 + 0.189 * t + 0.089 * sin(t * 7), 0.23 * cos(t * 6 + b.phase)};
  };
  SweepStyle grain{.rows = b.close ? 40 : 22, .cols = b.close ? 44 : 24};
  grain.sculpt = [&](const V3& at, const V3& centre, double t, double a) {
    return centre.lerp(at, 1 + 0.12 * sin(11 * a + 4 * t) + 0.053 * sin(23 * a + 7 * t + b.phase));
  };
  grain.paint = [&](double t, double a, const Colour&, const V3&) {
    return b.base.lerp(b.accent, clamp(0.36 + 0.21 * sin(a * 11 + t * 4) + 0.16 * cos(a * 17 - 2 * t) + 0.44 * t));
  };
  SweepStyle fine = grain;
  fine.rows = 7;
  fine.cols = 12;
  b.sweep(path, [&](double t) { return w * (1.24 - 0.68 * t) * (1 - 0.91 * pow(t, 13)); }, b.base, grain);
  b.bead(path(0), w * 1.23, w * 0.18, b.base, {.axis = {1, 0, 0}, .rows = 6, .cols = 17});
  for (int j = 0; j < b.count; j++) {
    const V3 root = path((j + 0.23) / b.count);
    const double a = b.phase + golden * j, length = (1 + 0.52 * b.random()) * (j % 3 ? 0.553 : 1.06);
    const auto branch = [&](double t) {
      return root + polar(a + t * 0.38) * (length * t) + upward * (length * (0.46 * t + 0.136 * sin(t * 6)));
    };
    b.sweep(branch, [&](double t) { return w * (0.73 - 0.69 * t); }, b.accent, grain);
    if (j % 2) continue;
    const V3 from = branch(0.56), tip = from + polar(a - 0.67) * (length * 0.45) + upward * 0.143;
    b.sweep([&](double t) { return from.lerp(tip, t); }, [&](double t) { return w * (0.38 - 0.36 * t); }, b.accent,
            fine);
  }
}

// Three twisted ribbons of weed.
void addWrack(Brush& b, const V3& at, double dir, double r) {
  const double length = 0.52 + 0.41 * b.rng();
  for (int j = 0; j < 3; j++) {
    const double angle = dir + 0.38 * j;
    LeafStyle ribbon{.rows = b.close ? 24 : 14, .fold = 0.31, .power = 0.33, .ripple = 0.39};
    ribbon.twist = (2.31 + 3.25 * b.rng()) * (j % 2 ? -1 : 1);
    ribbon.edge = [](double t, double) { return 0.7 + 0.29 * cos(17 * t); };
    ribbon.mid = [&](double t) {
      return at + polar(angle + 0.57 * sin(t * 4)) * (length * t) + upward * (0.139 * t + 0.084 * sin(t * 9));
    };
    b.blade(at, angle, length, 0.082, r * 1.38, j ? b.base : b.accent, ribbon);
  }
}

void tideline(Brush& b) {
  if (b.form == "drift") return driftwood(b);
  const bool is_long = b.form == "turret", is_snail = b.form == "snail", is_mussel = b.form == "mussel";
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, dir = a + b.random() * 0.49, q = sqrt(double(i));
    const double r = b.width * (0.76 + 0.44 * b.rng());
    if (is_long || is_snail) {
      const double facing = is_long ? dir + PI : 2.59 + b.random() * 0.183;
      addSpiral(b, polar(a, q * 1.17 * b.width), facing, r, is_long);
    } else if (b.form == "barnacle") {
      addBarnacle(b, polar(a, q * b.width * 0.93), r, r * (1.24 + 0.93 * b.rng()), a);
    } else if (b.form == "wrackline") {
      addWrack(b, {(double(i) / b.count - 0.5) * 2.48, 0, 0.21 * b.random()}, dir, r);
    } else {
      addValves(b, polar(a, q * r * (is_mussel ? 0.679 : 1.21)), is_mussel ? dir : dir + PI * 0.36, r);
    }
  }
}

}  // namespace

Form tidelineForm(const Row& nature) { return nature.is("collection", "tideline") ? tideline : nullptr; }

}  // namespace treegen
