// The spiny thicket of Madagascar: zigzag shrubs, octopus trees and bottle shaped pachypodiums. Ported from
// nature/thicket.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin;

namespace {

const Colour bone("#c2ae93");

// A zigzag has an abrupt bend at every node. The short terminal forks of the silver thicket instead taper to a point
// and carry no leaves.
void addZigzag(Brush& b, const V3& start, double a, double span, double r, int depth) {
  const bool is_silver = b.form == "stenoclada", is_comosa = b.form == "comosa";
  const double reach = span * (0.53 + 0.4 * b.random()), rise = span * ((is_comosa ? 0.41 : 0.72) + 0.31 * b.random());
  const V3 end = start + polar(a, reach, rise);
  const V3 joint = start.lerp(end, 0.52) + polar(a + PI * 0.5) * (span * (is_silver ? 0.08 : 0.283));
  b.stem(start, joint, r, 0.76 * r, b.base, {.cols = 5});
  b.stem(joint, end, 0.76 * r, depth ? 0.58 * r : 0.0005, b.base, {.cols = 5});
  if (is_comosa) {
    b.stem(joint, joint + polar(a - 1.3, 0.052, 0.025), 0.005, 0.0001, bone, {.cols = 4});
    if (!depth) b.blade(end, a, 0.032, 0.01, 0.011, b.accent, {.rows = 3, .cols = 2});
  } else if (!is_silver) {
    b.blade(joint, a + 1.5, 0.041, 0.014, 0.015, b.accent, {.rows = 4, .cols = 2, .flare = 0.7});
  } else if (depth <= 1) {
    b.stem(joint, joint + polar(a + 1.9, 0.041, 0.032), 0.007, 0.0002, b.accent, {.cols = 4});
  }
  if (!depth) return;
  addZigzag(b, end, a + 0.91 + 0.62 * b.random(), span * 0.77, 0.693 * r, depth - 1);
  addZigzag(b, joint, a - 1.54 + 0.38 * b.random(), span * 0.78, 0.652 * r, depth - 1);
}

void zigzags(Brush& b) {
  const bool is_silver = b.form == "stenoclada";
  const V3 foot = upward * (is_silver ? 0.26 : b.form == "comosa" ? 0.34 : 0.087);
  b.stem({}, foot, is_silver ? 0.084 : 0.044, 0.034, b.base * 0.62, {.cols = 10});
  for (int i = 0; i < b.count; i++)
    addZigzag(b, foot * (1 - 0.49 * i / b.count), b.phase + golden * i, b.width * (0.651 + 0.18 * b.random()),
              is_silver ? 0.035 : 0.018, b.close ? 5 : 4);
}

// Tall arms with rows of spines and tiny leaves in pairs. Those of Alluaudia dumosa bear thin whips instead.
void columns(Brush& b) {
  const std::string_view f = b.form;
  const bool is_curved = f == "procera", is_upright = f == "ascendens", is_small = f == "montagnacii";
  const bool is_whip = f == "dumosa", is_octopus = f == "didierea", is_trailing = f == "trollii";
  const V3 top = upward * (is_octopus ? 0.45 : is_upright ? 0.342 : is_curved ? 0.173 : 0.056);
  if (!is_whip) b.stem({}, top, is_octopus ? 0.076 : 0.044, 0.032, b.base, {.cols = 12});
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, q = (i + 0.18) / b.count;
    const V3 start = top * (1 - q * 0.42);
    const double height = (1 - start.y) * (1 - q * (is_trailing ? 0.98 : is_whip ? 0.56 : 0.306) + b.random() * 0.11);
    const double reach = b.width * (0.086 + pow(q, 0.54));
    const auto path = [&](double t) {
      return start + polar(a, reach * (is_curved || is_upright ? sin(1.64 * t) : t), height * t) +
             polar(a + PI / 2) * (sin(t * PI * (is_curved ? 2 : 1)) * q * (is_curved ? 0.048 : 0.087)) +
             upward * (is_trailing || is_whip ? 0.148 * sin(t * PI) * q : 0);
    };
    const double radius = is_whip ? 0.009 : is_upright ? 0.033 : is_small ? 0.025 : 0.02;
    const auto thickness = [&](double t) { return radius * (1.14 - 0.43 * t - 0.67 * pow(t, 16)); };
    b.sweep(path, thickness, b.base,
            {.rows = 18, .cols = 9, .paint = [](double t, double angle, const Colour& c, const V3&) {
               return c * (0.81 + 0.17 * cos(5 * angle + t * 12) + 0.23 * t);
             }});
    for (int j = 0; is_whip && j < 6; j++) {
      const V3 root = path(0.27 + j * 0.105);
      b.sweep([&](double t) { return root + polar(a + j * golden, 0.14 * t, 0.28 * t - 0.19 * t * t); },
              [](double t) { return 0.006 * (1 - t); }, b.base, {.rows = 5, .cols = 5});
    }
    const int n = is_whip ? 0 : b.close ? 64 : 45;
    for (int j = 0; j < n; j++) {
      const double t = 0.114 + 0.867 * j / n, angle = a + j * (is_small ? 2.76 : golden);
      const V3 root = path(t) + polar(angle) * (0.85 * thickness(t));
      const V3 point = root + polar(angle, 1, 0.274 + b.random() * 0.33) * (is_octopus ? 0.061
                                                                            : is_small ? 0.048
                                                                                       : 0.034);
      b.stem(root, point, 0.0039, 0.00023, bone, {.cols = 3});
      if (t < (is_upright ? 0.26 : is_curved ? 0.153 : 0.09)) continue;
      for (const int sign : {-1, 1}) {
        const double size = (is_octopus ? 0.089 : is_trailing ? 0.065 : is_small ? 0.031 : is_upright ? 0.042 : 0.04) *
                            (1 + 0.186 * b.random());
        b.blade(root, angle + sign * 0.48, size * 0.721, size * (is_upright ? 0.42 : 0.87),
                size * (is_octopus || is_trailing ? 0.114 : 0.386), b.accent,
                {.rows = 4, .cols = 2, .arch = size * 0.135, .twist = sign * 0.6, .power = 0.594,
                 .flare = is_upright ? 0.81 : 0.39});
      }
    }
  }
}

// Pairs of spines all around a stem.
void addPrickles(Brush& b, const Brush::Path& path, double size, int n) {
  for (int i = 0; i < n; i++) {
    const double t = 0.068 + 0.91 * i / n, angle = b.phase + i * golden;
    const V3 at = path(t) + polar(angle) * (size * (1 - 0.38 * t));
    for (const int sign : {-1, 1})
      b.stem(at, at + polar(angle + sign * 0.41, 0.024, 0.015), 0.0048, 0.00018, bone, {.cols = 4});
  }
}

// A swollen trunk with short arms, a tuft of leaves on each, and flowers on some.
void pachypodium(Brush& b) {
  const std::string_view f = b.form;
  const bool is_column = f == "geayi", is_tall = is_column || f == "lamerei" || f == "rutenbergianum";
  const bool is_flat = f == "brevicaule", is_dense = f == "densiflorum", is_red = f == "baronii";
  const Colour grey(is_flat ? "#b5b0a2" : is_column ? "#a09186" : is_red ? "#918168" : "#978d7a");
  const double height = is_column ? 0.91 : is_tall ? 0.57 : is_flat ? 0.109 : is_red ? 0.327 : 0.241;
  const double radius = is_column ? 0.057 : is_tall ? 0.076 : is_flat ? 0.391 : is_red ? 0.096 : 0.241;
  const auto axis = [&](double t) { return polar(b.phase, is_tall ? 0.025 * square(sin(PI * t)) : 0, height * t); };
  if (is_flat) {
    b.bead(axis(0.59), radius, 0.099, grey, {.rows = 10, .cols = 22, .depth = 0.96, .shape = [](double z, double a) {
                                               return 1 + 0.078 * cos(6 * a + z);
                                             }});
  } else {
    b.sweep(axis, [&](double t) { return radius * (1.1 - 0.51 * t + 0.157 * sin(t * PI) - 0.58 * pow(t, 12)); }, grey,
            {.rows = 22, .cols = 17, .sculpt = [](const V3& at, const V3& centre, double t, double a) {
               return centre.lerp(at, 1 + 0.05 * cos(6 * a + 2 * t) + 0.028 * sin(14 * a + 39 * t));
             }});
    addPrickles(b, axis, radius, is_tall ? 123 : 57);
  }
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, q = (i + 0.15) / b.count;
    const V3 start = axis(0.975 - q * 0.41);
    const double w = is_column ? 0 : is_flat ? 0.32 * (0.26 + q * 0.78) : b.width * (0.17 + 0.841 * pow(q, 0.59));
    const double h = is_column ? 0.031
                   : is_flat   ? 0.11
                               : (is_dense ? 0.534 : 0.382) * (1 - 0.67 * q + 0.22 * b.random());
    const double r = is_tall ? 0.033 : is_red ? 0.027 : 0.053;
    const auto path = [&](double t) { return start + polar(a, w * (0.72 * t + 0.28 * sin(t * PI * 0.72)), h * t); };
    if (is_flat) b.bead(path(0.83), 0.14, 0.083, grey, {.rows = 8, .cols = 12, .depth = 0.92});
    else {
      b.sweep(path, [&](double t) { return r * (1.36 - 0.84 * t + 0.046 * sin(44 * t)); }, grey,
              {.rows = 14, .cols = 8});
      addPrickles(b, path, r, is_tall ? 37 : 19);
    }
    const V3 end = is_flat ? path(0.83) + upward * 0.078 : path(1);
    const int leaves = is_column ? 48 : is_tall ? 26 : is_dense ? 7 : 11;
    for (int j = 0; j < leaves; j++) {
      const double span = (is_tall   ? 0.17
                           : is_flat ? 0.088
                                     : 0.117) *
                          (1 + 0.24 * b.random()),
                   tilt = -0.51 + 1.85 * j / leaves;
      b.blade(end, a + j * golden, span * cos(tilt), span * sin(tilt),
              span * (is_column ? 0.052 : is_tall ? 0.096 : is_red ? 0.24 : 0.179), b.base,
              {.arch = 0.19 * span, .twist = 0.331 * b.random(), .power = 0.594, .flare = is_column ? 0 : 0.59,
               .paint = [&](double, double x, const Colour& c) {
                 return abs(x) < 0.061 ? c.lerp(is_column ? Colour("#c9967d") : bone, 0.455) : c;
               }});
    }
    if (is_column || (!is_red && i % 3 == 1)) continue;
    const V3 spike = end + polar(a + 0.512, 0.069,
                                 is_tall   ? 0.076
                                 : is_flat ? 0.11
                                 : is_red  ? 0.252
                                           : 0.293 + 0.11 * b.random());
    b.stem(end, spike, 0.007, 0.004, b.base);
    for (int j = 0; j < (is_flat ? 1 : is_red ? 4 : 3); j++) {
      const V3 dir = polar(a + j * golden, 0.83, 0.66).normalized(), hub = spike + dir * 0.052;
      b.stem(spike, hub, 0.007, 0.013, b.accent);
      b.bloom(hub, is_tall ? 0.031 : is_flat ? 0.072 : 0.052, b.accent, 5, 1, 0.36,
              {.axis = dir, .heart = Colour(is_red ? "#fff4d4" : "#efaf27"), .is_small = true});
    }
  }
}

}  // namespace

Form thicketForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (isOneOf(f, {"stenoclada", "decarya", "comosa"})) return zigzags;
  if (isOneOf(f, {"procera", "ascendens", "montagnacii", "dumosa", "didierea", "trollii"})) return columns;
  if (isOneOf(
          f, {"lamerei", "geayi", "rutenbergianum", "rosulatum", "brevicaule", "densiflorum", "horombense", "baronii"}))
    return pachypodium;
  return nullptr;
}

}  // namespace treegen
