// Water and bog plants of Madagascar: the lace plant, reeds, an arum, a sundew and pitcher plants. Ported from
// nature/madagascar-water.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::max, std::pow, std::sin;

namespace {

// Cross veins and longitudinal ribs follow the same curved surface. The windows between them are empty space.
void lacePlant(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, q = double(i) / b.count;
    const V3 foot = polar(a, 0.19 * q, 0.161 + 0.127 * b.random()), side = polar(a + PI / 2);
    b.stem({}, foot, 0.011, 0.006, b.base);
    const double reach = 0.19 + 0.55 * q, rise = 0.815 - 0.71 * q + 0.124 * b.random();
    const auto surface = [&](double x, double t) {
      const double w = b.width * (0.015 + pow(max(0.0, sin(PI * t)), 0.762));
      return foot + polar(a, reach * t, rise * t + 0.201 * sin(PI * t)) + side * (x * w) +
             upward * (w * (x * x * 0.29 + 0.18 * x * sin(7 * t)));
    };
    for (int k = -5; k <= 5; k++)
      b.patch(26, 1, 1, [&](double u, double t) -> Brush::Dot {
        return {surface(0.2 * k + (k ? 0.014 : 0.039) * (2 * u - 1), t), k ? b.base : b.accent};
      });
    for (int k = 1; k < 22; k++)
      b.patch(1, 10, 1, [&](double u, double t) -> Brush::Dot {
        return {surface(2 * u - 1, k / 22.0 + 0.0047 * (t - 0.5)), b.base};
      });
  }
}

// An umbrella of leaves with small spikes between them.
void addUmbrella(Brush& b, const V3& at, double a) {
  for (int j = 0; j < 17; j++) {
    const double dir = a + golden * j, length = b.width * (0.841 + 0.2 * b.random());
    b.blade(at, dir, length, 0.038 + 0.097 * b.random(), 0.012, b.base,
            {.arch = 0.04, .power = 0.664, .flare = -0.876});
    if (j % 2) continue;
    const V3 tip = at + polar(dir, 0.059, 0.053 + 0.021 * b.random());
    b.stem(at, tip, 0.002, 0.002, b.base);
    for (int s = 0; s < 4; s++)
      b.bead(tip + polar(s * golden) * 0.008, 0.0038, 0.014, b.accent,
             {.axis = polar(s * golden, 1, 0.92).normalized(), .rows = 3, .cols = 4});
  }
}

// Leaves in two rows along the stalk of a reed, and a plume.
void dressReed(Brush& b, const V3& root, const V3& end, double a) {
  for (int j = 0; j < 9; j++) {
    const double dir = a + j * PI + 0.366 * b.random();
    b.blade(root.lerp(end, 0.152 + j * 0.084), dir, b.width * (1 - 0.041 * j), 0.018 + j * 0.014, 0.021, b.base,
            {.arch = 0.072, .twist = 0.48 * b.random(), .flare = -0.628});
  }
  const auto path = [&](double t) { return end + polar(a, t * t * 0.123, t * 0.178); };
  b.sweep(path, [](double t) { return 0.003 * (1 - t); }, b.accent, {.rows = 9, .cols = 4});
  for (int j = 0; j < 34; j++) {
    const double q = j / 34.0;
    b.blade(path(q), a + j * golden, 0.061 * (1 - 0.57 * q), 0.058, 0.009, b.accent,
            {.rows = 5, .cols = 2, .arch = 0.018, .twist = 1.71 * b.random(), .flare = 0.35});
  }
}

void riverPlants(Brush& b) {
  const bool is_reed = b.form == "mauritianus", is_sedge = b.form == "umbrellaSedge", is_arum = !is_reed && !is_sedge;
  const V3 top = upward * 0.375;
  if (is_arum)
    b.sweep([&](double t) { return top * t; }, [](double t) { return 0.101 - 0.047 * t + 0.006 * cos(76 * t); },
            Colour("#695138"), {.rows = 36});
  for (int i = 0; i < b.count; i++) {
    const double q = double(i) / b.count, a = b.phase + golden * i;
    const V3 root = is_arum ? top : polar(a, q * (is_reed ? 0.521 : 0.196));
    const double height = (is_arum ? 0.296 - 0.192 * q : 0.942 - 0.41 * q) + 0.071 * b.random();
    const V3 end = root + polar(a, q * (is_reed ? 0.152 : 0.298), height);
    b.stem(root, end, is_reed ? 0.009 : is_sedge ? 0.006 : 0.037, is_reed ? 0.005 : is_sedge ? 0.004 : 0.014, b.base);
    if (is_sedge) addUmbrella(b, end, a);
    if (is_reed) dressReed(b, root, end, a);
    if (!is_arum) continue;
    // An arrow shaped blade with two basal lobes that run back past the petiole.
    b.blade(end, a, 0.15 + 0.24 * q, 0.363 - 0.412 * q, b.width * (1 - 0.205 * q), b.base,
            {.rows = 18, .cols = 16, .arch = 0.096, .power = 0.629, .flare = -0.713,
             .edge = [](double t, double) { return 1 - 0.181 * sin(3 * PI * t); },
             .paint = [&](double, double x, const Colour& c) { return abs(x) < 0.051 ? b.accent : c; }});
    for (const int sign : {-1, 1}) b.blade(end, a + sign * 2.18, 0.176, -0.119, 0.087, b.base, {.fold = 0.316});
  }
}

// Spoon shaped leaves with sticky hairs along their rims.
void islandSundew(Brush& b) {
  const V3 top = upward * 0.724;
  b.stem({}, top, 0.019, 0.012, b.base);
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, q = double(i) / b.count;
    const V3 start = top * (0.105 + 0.895 * q), centre = start + polar(a, 0.291, 0.48 * q - 0.178);
    b.stem(start, centre, 0.006, 0.009, b.base);
    const V3 tip = b.blade(centre, a, 0.173, 0.146 * q, b.width, b.base, {.arch = 0.01, .flare = 0.776});
    for (int j = 0; j < 21; j++) {
      const double t = j * tau / 21;
      const V3 from = centre.lerp(tip, 0.57 + 0.38 * cos(t)) + polar(a + PI / 2) * (0.85 * b.width * sin(t));
      const V3 end = from + polar(a + t, 0.039, 0.064);
      b.stem(from, end, 0.0026, 0.0013, b.accent, {.cols = 3});
      b.bead(end, 0.0067, 0.0078, b.accent, {.rows = 3, .cols = 5});
    }
  }
}

// Leaves whose tips hang down and end in a pitcher with a slanting mouth and a lid.
void pitchers(Brush& b) {
  const bool is_red = b.form == "redPitcher";
  const Colour rim(is_red ? "#e89a55" : "#b38c28");
  const V3 top = upward * (is_red ? 0.236 : 0.468);
  b.stem({}, top, 0.024, 0.012, b.base);
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, q = double(i) / b.count;
    const V3 d = polar(a), tip = b.blade(top * (0.168 + 0.832 * q), a, 0.286 + 0.102 * b.random(), q * 0.253, 0.069,
                                         b.base, {.arch = 0.103, .fold = 0.31, .power = 0.646, .flare = 0.122});
    V3 foot = tip + d * 0.158;
    foot.y = max(0.017, tip.y - 0.229);
    b.sweep([&](double t) { return tip.lerp(foot, t) + upward * (-0.077 * sin(PI * t)); }, 0.004, b.base,
            {.rows = 10, .cols = 5});
    const double h = is_red ? 0.243 : 0.303;
    const auto mid = [&](double t) { return foot + polar(a, (is_red ? 0.055 : 0.041) * sin(t * PI * 0.5), h * t); };
    const auto radius = [&](double t) {
      return b.width * (is_red ? 0.496 + 0.63 * pow(max(0.0, sin(PI * t)), 0.71) + 0.27 * pow(t, 11)
                               : 0.276 + 0.594 * t + 0.22 * pow(t, 11));
    };
    const auto tilt = [&](const V3& at, const V3& centre, double t, double) {
      return at + upward * (-0.29 * (at - centre).dot(d) * pow(t, 4));
    };
    b.sweep(mid, radius, b.accent,
            {.rows = 18, .cols = 16, .sculpt = tilt, .paint = [&](double t, double x, const Colour& c, const V3&) {
               return c.lerp(rim, 0.29 * pow(sin(x * 11 + 21 * t), 8) + 0.44 * pow(t, 8));
             }});
    const V3 mouth = mid(1);
    const double w = radius(1);
    b.patch(8, 20, 2, [&](double u, double t) -> Brush::Dot {
      const V3 at = mouth + polar(tau * u) * (w * (1 + 0.109 * sin(t * tau))) + upward * (w * 0.126 * cos(t * tau));
      return {tilt(at, mouth, 1, 0), rim * (0.923 + 0.12 * sin(17 * tau * u))};
    }, true);
    b.blade(mouth + polar(a, -w, w * 0.29), a, 1.48 * w, 1.24 * w, 0.921 * w, b.accent,
            {.arch = w * 0.345, .fold = -0.262});
  }
}

}  // namespace

Form madagascarWaterForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (f == "lacePlant") return lacePlant;
  if (isOneOf(f, {"mauritianus", "typhonodorum", "umbrellaSedge"})) return riverPlants;
  if (f == "islandSundew") return islandSundew;
  return f == "yellowPitcher" || f == "redPitcher" ? pitchers : nullptr;
}

}  // namespace treegen
