// Herbs, garden flowers, scrub, crops of warm countries, and clipped hedges and lawns. Ported from
// nature/garden.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::max, std::pow, std::sin, std::sqrt;

namespace {

// --- Herbs ------------------------------------------------------------------

struct Head {
  std::string_view form;
  double radius;
  int petals, layers;
  double cup, point, spread;
};
constexpr Head heads[] = {
    {"tulip", 0.105, 6, 2, 1.72, 0.48, 0.63},  {"rose", 0.098, 9, 4, 0.58, 0.47, 1},
    {"dahlia", 0.151, 16, 5, 0.27, 0.82, 1},   {"peony", 0.183, 13, 5, 0.65, 0.42, 1},
    {"marigold", 0.115, 11, 4, 0.42, 0.31, 1}, {"avens", 0.174, 8, 1, 0.19, 0.48, 1},
    {"saxifrage", 0.128, 5, 1, 0.31, 0.55, 1}, {"dandelion", 0.13, 27, 3, 0.16, 0.46, 1},
    {"bindweed", 0.146, 5, 1, 0.92, 0.39, 1},
};

// A trunk with a fountain of needles and one tall spike.
void grasstree(Brush& b) {
  b.sweep([](double t) { return V3{0.031 * sin(3 * t), 0.518 * t, 0}; },
          [](double t) { return 0.099 + 0.011 * sin(12 * t); }, Colour("#40332b"), {.rows = 29, .cols = 24});
  const V3 at{0, 0.51, 0};
  for (int i = 0; i < b.count; i++) {
    const double t = double(i) / b.count;
    b.blade(at, i * golden, 0.43 * (1 - 0.76 * t), 0.55 * t - 0.238, b.width, t < 0.16 ? Colour("#a48a58") : b.base,
            {.rows = 8, .cols = 2, .arch = 0.158, .curve = b.random() * 0.06});
  }
  b.stem(at, upward, 0.009, 0.007, b.base);
  b.stem(upward, {0, 1.53, 0}, 0.017, 0.014, b.accent, {.cols = 12});
}

// Three leaflets with a pale band, and now and then a ball of florets.
void addClover(Brush& b, int i, const V3& top, double a) {
  for (int j = 0; j < 3; j++)
    b.blade(top, a + j * tau / 3, 0.119, 0.025, 0.072, b.base,
            {.power = 0.49, .flare = 0.72, .paint = [](double t, double x, const Colour& c) {
               return c * (1 + 0.89 * pow(max(0.0, cos((t - 0.23 * abs(x) - 0.51) * 12)), 6));
             }});
  if (i % 3) return;
  const V3 tip = top + upward * 0.185;
  b.stem(top, tip, 0.006, 0.003, b.base);
  for (int k = 0; k < 31; k++) {
    const double y = k / 16.0 - 1;
    const V3 d = polar(k * golden, sqrt(1 - y * y), y);
    b.bead(tip + d * 0.07, 0.023, 0.044, b.accent.lerp(Colour("#ca8195"), b.rng() * 0.45),
           {.axis = d, .rows = 3, .cols = 5});
  }
}

void addHerbLeaves(Brush& b, const Brush::Path& path, double a, bool is_rosette, bool is_shrubby) {
  const std::string_view f = b.form;
  const bool is_serrated = isOneOf(f, {"thistle", "nettle", "dandelion", "rose", "marigold"});
  const bool is_upright = f == "tulip" || f == "cottonGrass", is_nettle = f == "nettle";
  const int n = is_rosette ? (f == "tulip" ? 3 : 6) : is_shrubby ? 22 : f == "lavender" ? 11 : 9;
  for (int k = 0; k < n; k++) {
    const double dir = k * golden + a;
    const double length = b.width * (is_rosette ? 4.9 : is_shrubby ? 2.47 : 3.19) * (0.78 + 0.45 * b.rng());
    const V3 at = path(is_rosette ? 0.028 * k : 0.13 + 0.852 * ((k + 0.5) / n));
    LeafStyle leaf{.rows = is_serrated ? 17 : b.close ? 9 : 5, .cols = is_shrubby ? 2 : 4, .arch = length * 0.28,
                   .fold = f == "tulip" ? 0.66 : 0.23, .twist = 0.42 * b.random(), .power = 0.66,
                   .flare = f == "dandelion" ? 0.89 : 0};
    if (is_serrated)
      leaf.edge = [=](double u, double x) {
        return 0.83 + (is_nettle || f == "rose" ? 0.12 : 0.32) * cos((is_nettle ? 46 : 29) * u + x);
      };
    if (f == "cottonGrass") {
      leaf.arch = 0.13;
      const double reach = 0.13 + 0.24 * b.rng(), rise = 0.32 + b.rng() * 0.41;
      b.blade(at, dir, reach, rise, b.width, b.base, leaf);
    } else if (f == "desertPea") {
      const V3 end = at + polar(dir) * 0.196;
      b.stem(at, end, 0.004, 0.002, b.base);
      for (int j = 0; j < 7; j++)
        b.blade(at.lerp(end, j / 7.0), dir + (j % 2 ? -1 : 1), 0.075, 0.029, 0.023, b.base, {.rows = 4, .cols = 2});
    } else {
      const double rise = is_upright ? 0.29 + b.rng() * 0.41 : length * (0.13 + 0.59 * b.random());
      b.blade(at, dir, length, rise, b.width, b.base, leaf);
    }
    if (f == "crowberry" && k % 5 == 0) b.bead(at, 0.046, 0.041, b.accent);
    if (f == "emu" && k % 5 == 1) {
      const V3 end = at + polar(dir) * 0.11;
      b.stem(at, end, 0.012, 0.024, b.accent);
      b.bloom(end, 0.038, b.accent, 5, 1, 0.51, {.axis = polar(dir), .is_small = true});
    }
  }
}

// The fluff of a dandelion goes all around, that of cotton grass upwards.
void addFluff(Brush& b, const V3& top) {
  const bool is_ball = b.form == "dandelion";
  const int n = b.close ? 90 : 47;
  b.bead(top, 0.032, 0.041, Colour("#cebd84"));
  for (int k = 0; k < n; k++) {
    const double y = is_ball ? 2 * (k + 0.5) / n - 1 : b.rng();
    const V3 d = polar(k * golden, sqrt(1 - y * y), y);
    const V3 tip = top + d * (is_ball ? 0.141 : 0.061) + upward * (is_ball ? 0 : 0.077 * b.rng());
    b.stem(top, tip, 0.0013, 0.0009, Colour("#ddcca3"), {.cols = 3});
    b.bead(tip, is_ball ? 0.011 : 0.016, is_ball ? 0.012 : 0.044, Colour("#fcf5e0"),
           {.axis = is_ball ? d : upward, .rows = 3, .cols = 4});
  }
}

void addHerbHead(Brush& b, int i, const Brush::Path& path, double a, double h) {
  const std::string_view f = b.form;
  const V3 top = path(1);
  if ((f == "dandelion" && i % 3 == 1) || f == "cottonGrass") return addFluff(b, top);
  if (const Head* head = std::ranges::find(heads, f, &Head::form); head != std::end(heads)) {
    b.bloom(top, head->radius * max(0.77, h), b.varied(b.accent), head->petals, head->layers, head->cup,
            {.axis = polar(a, 0.22, 0.975).normalized(), .point = head->point, .spread = head->spread});
  } else if (isOneOf(f, {"dock", "lavender", "nettle", "arctic"})) {
    const bool is_dock = f == "dock";
    const int n = is_dock ? 39 : f == "arctic" ? 13 : 22;
    for (int k = 0; k < n; k++) {
      const double size = (is_dock ? 0.037 : 0.021) * (1 - 0.58 * k / n);
      b.bead(path(0.72 + 0.28 * k / n) + polar(k * golden) * size, size * 0.73, size * 1.28, b.varied(b.accent),
             {.rows = 3, .cols = 5});
    }
  } else if (f == "thistle") {
    b.bead(top, 0.073, 0.092, b.base, {.shape = [](double z, double x) { return 1 + 0.12 * cos(12 * x + z * 8); }});
    for (int j = 0; j < 68; j++) {
      const V3 foot = top + polar(j * golden) * (0.066 * sqrt(j / 68.0)) + upward * 0.067;
      const V3 tip = foot + upward * (0.074 + 0.023 * b.rng());
      b.stem(foot, tip, 0.005, 0.002, b.varied(b.accent), {.cols = 3});
    }
  } else if (f == "desertPea") {
    for (int k = 0; k < 4; k++) {
      const double dir = k * PI / 2;
      const V3 tip = top + polar(dir) * 0.077;
      b.blade(tip, dir, 0.082, 0.219, 0.061, b.accent, {.arch = -0.029, .fold = 0.78});
      b.bead(tip, 0.042, 0.055, Colour("#281321"));
    }
  }
}

void herbs(Brush& b) {
  const std::string_view f = b.form;
  if (f == "grasstree") return grasstree(b);
  const bool is_shrubby = isOneOf(f, {"arctic", "saltbush", "emu", "crowberry"});
  const bool is_rosette = isOneOf(f, {"dandelion", "tulip", "dock", "cottonGrass", "saxifrage", "avens"});
  const bool is_creeping = isOneOf(f, {"arctic", "crowberry", "bindweed", "desertPea", "clover"});
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, h = (0.58 + 0.42 * b.rng()) * (is_creeping ? 0.39 : 1);
    const double r = sqrt(double(i) / b.count);
    const Brush::Path path = [&](double t) {
      return polar(a + 0.15 * sin(6 * t + i), r * (0.23 + t * (is_creeping ? 0.82 : is_shrubby ? 0.59 : 0.25)),
                   h * t + 0.037 * sin(t * PI * 2));
    };
    const V3 top = path(1);
    if (f == "cottonGrass") b.stem(polar(a, r * 0.24), top, 0.005, 0.002, b.base);
    else
      b.sweep(path, [&](double t) { return (is_shrubby ? 0.014 : 0.007) * (1.07 - 0.58 * t); },
              is_shrubby ? Colour("#765539") : b.base, {.rows = 8, .cols = 5});
    if (f == "clover") {
      addClover(b, i, top, a);
      continue;
    }
    addHerbLeaves(b, path, a, is_rosette, is_shrubby);
    addHerbHead(b, i, path, a, h);
  }
}

// --- Crops ------------------------------------------------------------------

void tobacco(Brush& b) {
  b.stem({}, upward, 0.022, 0.005, b.base, {.cols = 12});
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, t = (i + 0.5) / b.count;
    b.blade(upward * (0.07 + 0.78 * t), a, 0.38 - 0.19 * t, 0.19 * t - 0.079, b.width * (1 - 0.51 * t), b.base,
            {.arch = 0.15, .twist = 0.31 * b.random(), .ripple = 0.16});
    if (i >= 9) continue;
    const V3 at = polar(a, 0.058, 1 + 0.085 * b.rng());
    b.stem(upward, at, 0.004, 0.009, b.base);
    b.bloom(at, 0.036, b.accent, 5, 1, 0.57, {.is_small = true});
  }
}

void plantations(Brush& b) {
  const std::string_view f = b.form;
  if (f == "tobacco") return tobacco(b);
  const bool is_tea = f == "tea", is_cotton = f == "cotton", is_coffee = f == "coffee", is_cocoa = f == "cocoa";
  const Colour bark("#705342");
  b.stem({}, upward, is_cocoa ? 0.043 : 0.022, 0.005, bark, {.cols = 12});
  for (int i = 0; i < b.count; i++) {
    const double a = i * golden + b.phase, t = (i + 0.5) / b.count;
    const V3 start = upward * (is_tea ? 0.031 : (is_cocoa ? 0.38 : 0.126) + t * (is_cocoa ? 0.54 : 0.722));
    const V3 end = polar(a, (is_tea ? 0.57 : is_cotton ? 0.34 : 0.486) * (1 - 0.58 * t * t * t),
                         is_tea ? 0.81 + 0.14 * b.rng() : start.y + 0.106 + 0.131 * b.rng());
    b.stem(start, end, is_tea ? 0.016 : 0.012, 0.003, bark);
    LeafStyle leaf{.rows = is_cotton ? 13 : 7, .arch = 0.082, .ripple = is_coffee ? 0.116 : 0.057};
    if (is_cotton) leaf.edge = [](double u, double) { return 0.83 + 0.17 * sin(15 * u); };
    for (int j = 1; j <= 9; j++) {
      const V3 at = start.lerp(end, j / 9.0);
      for (const int sign : {1, -1}) {
        const double dir = a + sign * (1.16 - 0.48 * j / 9), rise = is_tea ? 0.12 : -0.083 + 0.05 * b.random();
        b.blade(at, dir, b.width * (is_cotton ? 1.62 : 3.4), rise, b.width,
                is_tea ? b.base.lerp(b.accent, pow(j / 9.0, 4) * 0.67) : b.base, leaf);
        for (int k = 0; is_coffee && j < 8 && k < 3; k++) {
          const V3 berry = at + polar(dir + k) * 0.021 + upward * (0.011 * b.random());
          b.bead(berry, 0.014, 0.016, b.rng() < 0.74 ? b.accent : b.base, {.rows = 4, .cols = 6});
        }
      }
    }
    if (is_cocoa) {
      const V3 pod = polar(a, 0.074, 0.23 + i * 0.056);
      b.stem(upward * (pod.y + 0.043), pod, 0.006, 0.005, bark);
      b.bead(pod, 0.037, 0.082, b.varied(b.accent),
             {.axis = polar(a, 0.34, -0.94).normalized(), .rows = 11, .cols = 24,
              .shape = [](double z, double x) { return (1 + 0.119 * cos(10 * x)) * (1 + 0.19 * z); }});
    }
    if (is_cotton) {
      b.bloom(end, 0.084, b.base, 4, 1, 0.41, {.is_small = true});
      for (int k = 0; k < 4; k++)
        b.bead(end + polar(k * golden) * 0.039 + upward * 0.038, 0.044, 0.055, b.varied(b.accent),
               {.shape = [](double z, double x) { return 1 + 0.081 * cos(7 * x + 9 * z); }});
    }
  }
}

// --- Landscaping ------------------------------------------------------------

// Mown in stripes: the blades of every other one lean the other way.
void lawn(Brush& b) {
  const int n = b.close ? 48 : 34;
  const double w = b.width;
  b.patch(n, n, 1, [&](double u, double t) -> Brush::Dot {
    return {{w * (2 * u - 1), 0, w * (2 * t - 1)}, b.base * (0.62 + 0.1 * sin(u * 6 * PI))};
  });
  for (int x = 0; x < n; x++)
    for (int y = 0; y < n; y++) {
      const bool is_light = x * 6 / n % 2;
      const double across = w * (2 * (x + b.rng()) / n - 1), along = w * (2 * (y + b.rng()) / n - 1);
      const double dir = (is_light ? PI : 0) + b.random() * 0.68, rise = 0.69 + 0.24 * b.rng();
      const Colour c = b.varied(b.base.lerp(b.accent, (is_light ? 0.31 : 0.02) + b.rng() * 0.29));
      b.blade({across, 0, along}, dir, 0.38, rise, 0.087, c, {.rows = 4, .cols = 2, .arch = 0.14});
    }
}

// Boxes with rounded edges in a row.
void addHedgeBody(Brush& b) {
  const auto square = [](double x) { return std::copysign(pow(abs(x), 0.24), x); };
  for (int k = 0; k < b.count; k++) {
    const V3 centre{b.width * (2.0 * k / (b.count - 1) - 1) * 0.79, 0.49, 0};
    b.patch(14, 28, 1, [&](double u, double t) -> Brush::Dot {
      const double r = square(sin(PI * t));
      return {
          centre + V3{0.269 * r * square(cos(tau * u)), -0.475 * square(cos(PI * t)), 0.326 * r * square(sin(tau * u))},
          b.base * (0.59 + 0.34 * t)};
    }, true);
  }
}

// A hedge, a ball or a spiral, covered with small leaves.
void landscaping(Brush& b) {
  if (b.form == "lawn") return lawn(b);
  const bool is_hedge = b.form == "hedge", is_ball = b.form == "ball";
  const double w = b.width;
  const auto path = [&](double t) {
    return is_ball ? V3{0, 0.66, 0} : polar(b.phase + tau * 3.35 * t, w * (1 - 0.89 * t), 0.16 + 0.79 * t);
  };
  if (is_hedge) addHedgeBody(b);
  else {
    b.stem({}, upward * (is_ball ? 0.64 : 0.93), 0.036, 0.018, Colour("#654734"));
    if (is_ball) b.bead(path(0), w, w, b.base * 0.82, {.rows = 24, .cols = 36});
    else b.sweep(path, [](double t) { return 0.108 - 0.055 * t; }, b.base * 0.86, {.rows = 95, .cols = 15});
  }
  for (int j = 0; j < (b.close ? 1680 : 980); j++) {
    const double t = b.rng(), a = golden * j, y = b.random();
    V3 at;
    if (!is_hedge) at = path(t) + polar(a, sqrt(1 - y * y), y) * (is_ball ? w : 0.114 - 0.059 * t);
    else if (j % 5 == 1) at = {std::copysign(w, y), t, 0.323 * b.random()};
    else {
      const double x = w * b.random();
      if (j % 5) at = {x, t, std::copysign(0.319, y)};
      else at = {x, 0.958, 0.32 * b.random()};
    }
    const double rise = 0.036 * b.random();
    const Colour c = b.varied(b.base.lerp(b.accent, 0.43 * b.rng()));
    b.blade(at, a, is_hedge ? 0.069 : 0.036, rise, is_hedge ? 0.032 : 0.018, c, {.rows = 3, .cols = 2, .arch = 0.018});
  }
}

}  // namespace

Form gardenForm(const Row& nature) {
  const std::string_view kind = nature.text("kind");
  if (isOneOf(kind, {"herb", "ornamental", "scrub"})) return herbs;
  if (kind == "plantation") return plantations;
  if (kind == "landscaping") return landscaping;
  return nullptr;
}

}  // namespace treegen
