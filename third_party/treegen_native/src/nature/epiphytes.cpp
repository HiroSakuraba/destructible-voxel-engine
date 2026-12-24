// Orchids and air plants. Ported from nature/epiphytes.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// Orchids have bilateral flowers: the dorsal sepal, a pair of lower sepals, lateral petals, lip and column, in a
// frame that faces away from the cane.
void addOrchid(Brush& b, const V3& at, double angle, double radius) {
  const bool is_dancing = b.form == "oncidium", is_moth = b.form == "moth", is_purple = b.form == "purpurata";
  const bool is_corsage = b.form == "cattleya" || is_purple;
  const double r = radius * (1 + 0.12 * b.random());
  const V3 axis = polar(angle, 1, 0.18 + 0.16 * b.random()).normalized();
  const V3 right = polar(angle + PI / 2), top = right.cross(axis).normalized();
  const Colour lip(b.form == "coccinea" ? "#fb641c"
                   : is_purple          ? "#98215d"
                   : is_moth            ? "#ffc32c"
                   : is_dancing         ? "#ffdb28"
                                        : "#b30d69");
  const Colour throat(is_dancing ? "#a53f19" : "#f9b638");
  constexpr double angles[] = {0, -2.29, 2.29, -1.25, 1.25, PI};
  for (int j = 0; j < 6; j++) {
    const bool is_lip = j == 5, is_sepal = j < 3;
    const V3 dir = top * cos(angles[j]) + right * sin(angles[j]);
    const double size = r * (is_lip ? (is_dancing ? 1.08 : is_corsage ? 0.9 : 0.48) : is_sepal ? 0.89 : 1);
    const double wide = is_lip     ? (is_dancing ? 0.79 : 0.61)
                        : is_sepal ? (is_moth ? 0.34 : 0.234)
                                   : (is_moth ? 0.618 : is_corsage ? 0.59 : 0.38);
    LeafStyle petal{.rows = b.close ? 14 : 8, .cols = b.close ? 8 : 4, .tile = 2, .arch = (is_lip ? 0.126 : 0.066) * r,
                    .fold = is_lip ? 0.82 : 0.15, .twist = b.random() * 0.19, .power = is_lip ? 0.42 : 0.65,
                    .flare = is_lip ? 1.43 : 0.61, .ripple = is_corsage ? 0.162 : 0.052, .axis = axis};
    if (is_lip) petal.edge = [](double t, double x) { return 1 - 0.48 * sin(t * 2 * PI) * abs(x); };
    petal.paint = [&](double t, double x, const Colour& c) {
      return is_lip ? c.lerp(throat, clamp(1.35 - t * 2 - abs(x)))
                    : c * (1 - 0.39 * square(1 - t) + 0.073 * cos(16 * x));
    };
    b.blade(at + axis * (j * 0.033 * r), dir, size, (is_lip ? 0.48 : 0.17) * r, size * wide,
            is_lip ? lip : is_sepal ? b.accent * 0.84 : b.accent, petal);
  }
  b.bead(at + axis * (r * 0.238), r * 0.123, r * 0.172, throat, {.axis = axis});
  b.bead(at + axis * (r * 0.373), r * 0.086, r * 0.114, Colour("#fff3c2"), {.axis = axis, .rows = 4, .cols = 6});
}

// Bulbs or canes with their leaves and roots, and a spike of flowers on most of them.
void orchids(Brush& b) {
  const std::string_view f = b.form;
  const double w = b.width;
  const bool is_moth = f == "moth", is_cane = f == "cooktown", is_dancing = f == "oncidium";
  const bool is_single = f == "purpurata" || f == "coccinea";  // one leaf on every bulb
  const int cluster = is_moth ? 1 : is_dancing ? 5 : b.count;
  for (int i = 0; i < cluster; i++) {
    const double a = b.phase + i * golden, r = 0.148 * sqrt(double(i) / cluster);
    const double h = is_moth ? 0.078 : is_cane ? 0.38 + 0.29 * b.rng() : is_dancing ? 0.145 : 0.273 + 0.074 * b.rng();
    const V3 foot = polar(a, r), tip = polar(a, r + h * 0.32, h);
    if (is_cane)
      b.sweep([&](double t) { return foot.lerp(tip, t); },
              [](double t) { return 0.022 * (0.75 + 0.39 * sin(PI * t) + 0.131 * cos(16 * PI * t)); }, b.varied(b.base),
              {.rows = 32, .cols = 8});
    else if (!is_moth)
      b.bead(foot.lerp(tip, 0.5), h * 0.243, h * 0.55, b.base,
             {.axis = (tip - foot).normalized(), .shape = [](double z, double) { return 1 - 0.32 * z; }});
    const int blades = is_single ? 1 : is_moth ? 7 : is_cane ? 6 : is_dancing ? 4 : 2;
    for (int j = 0; j < blades; j++) {
      const double dir = a + j * PI + 0.237 * b.random();
      const double length = (is_moth ? 0.362 : is_cane ? 0.224 : is_dancing ? 0.428 : 0.278) * (0.82 + 0.31 * b.rng());
      b.blade(foot.lerp(tip, is_cane ? 0.31 + j * 0.125 : is_moth ? 0.02 + j * 0.16 : 0.91), dir, length,
              length * (is_moth ? 0.13 * j - 0.19 : is_cane ? 0.32 : is_dancing ? 0.92 : 0.8),
              length * (is_moth ? 0.31 : is_cane ? 0.151 : is_dancing ? 0.066 : 0.244), b.base,
              {.rows = b.close ? 16 : 10, .arch = length * 0.28, .fold = 0.32, .twist = 0.38 * b.random(),
               .power = is_moth ? 0.48 : 0.67, .flare = 0.36});
    }
    for (int j = 0; j < (is_moth ? 8 : 3); j++) {
      const double dir = a + j * golden;
      b.sweep([&](double t) {
        return foot + polar(dir + sin(t * 7 + i) * 0.24) * (t * 0.236) + upward * (0.064 * t * sin(t * PI));
      }, [](double t) { return 0.012 * (1 - 0.87 * t); }, Colour("#98ad89"), {.rows = 10, .cols = 5});
    }
    const int spikes = is_moth ? b.count : i < (is_dancing || is_cane ? 4 : 3) ? 1 : 0;
    for (int j = 0; j < spikes; j++) {
      const double dir = a + PI * j + 0.31 * b.random();
      const double reach = (is_moth ? 0.53 : is_dancing ? 0.31 : is_cane ? 0.27 : 0.21) * (0.93 + 0.19 * b.random());
      const double rise = (is_moth ? 0.79 : is_dancing ? 0.86 : is_cane ? 0.38 : 0.33) * (0.94 + 0.16 * b.random());
      const auto path = [&](double t) {
        return tip + polar(dir) * (reach * pow(t, is_moth ? 2.58 : 1.66)) +
               upward * (rise * t * (1 + (is_moth ? 0.64 : 0.19) * (1 - t)));
      };
      b.sweep(path, [](double t) { return 0.0094 * (1 - 0.75 * t); }, b.base * 0.69, {.rows = 14, .cols = 6});
      const int levels = f == "coccinea" ? 2 : is_moth ? 7 : is_dancing ? 8 : is_cane ? 5 : 3;
      for (int k = 0; k < levels; k++) {
        const double t = 0.39 + 0.59 * k / (levels - 1), facing = dir + (k % 2 ? 1 : -1) * (0.93 + 0.29 * b.random());
        const double length = is_dancing ? 0.209 * (1 - 0.54 * t) : w * 0.72;
        const V3 node = path(t), end = node + polar(facing) * length + upward * (0.44 * length);
        b.stem(node, end, 0.004, 0.0023, b.base);
        if (k == levels - 1) {
          b.bead(end, w * 0.24, w * 0.37, b.base.lerp(b.accent, 0.56), {.axis = polar(facing, 0.8, 0.6)});
        } else if (!is_dancing) {
          addOrchid(b, end, facing, w * (1 - 0.23 * t));
        } else {
          for (int m = 0; m < 3; m++) {
            const double side = facing + (m % 2 ? 1 : -1) * 1.14;
            const V3 root = node.lerp(end, 0.33 + m * 0.33), at = root + polar(side) * 0.041 + upward * 0.024;
            b.stem(root, at, 0.0025, 0.001, b.base);
            addOrchid(b, at, side, w * 0.72);
          }
        }
      }
    }
  }
}

// Threads that hang down, with curly leaves.
void spanishMoss(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, h = 0.46 + 0.53 * b.rng(), loops = 5 + b.rng() * 6;
    const V3 root = polar(a, sqrt(double(i) / b.count) * 0.128, 1);
    const auto path = [&](double t) {
      return root + polar(a + loops * t) * (0.088 * t + 0.029 * sin(t * 21 + i)) + upward * (-h * t);
    };
    b.sweep(path, [](double t) { return 0.0049 * (1 - 0.79 * t); }, b.varied(b.base), {.rows = 31, .cols = 4});
    for (int j = 0; j < 24; j++) {
      const V3 at = path(j / 24.0);
      const double d = a + j * golden;
      b.blade(at, d, 0.071, -0.128, b.width, j % 3 ? b.base : b.accent,
              {.rows = 8, .cols = 2, .twist = 1.53, .mid = [&](double t) {
                 return at + polar(d + t * 4) * (0.053 * sin(t * 2)) + upward * (-0.131 * t);
               }});
    }
  }
}

// A leaf of an air plant of dry places, which curls up.
void addCurl(Brush& b, double k, double a, double length, const Colour& tint) {
  const double curl = (1 - k) * 4.53 + 0.61 + 0.56 * b.random();
  b.blade({}, a, 1, 1, b.width * (1.4 - 0.65 * k), tint,
          {.rows = b.close ? 30 : 18, .fold = 0.62, .twist = curl * 0.67, .power = 0.49, .flare = -0.93,
           .edge = [](double t, double) { return 1.42 - t; },
           .paint = [&](double, double x, const Colour& c) { return c.lerp(b.accent, 0.44 * pow(abs(x), 5)); },
           .mid = [&](double t) {
             return polar(a + curl * t * t * 0.38) * (length * (0.16 * t + 0.84 * (1 - cos(curl * t)) / curl)) +
                    upward * (length * (0.09 * t + 1.22 * sin(t * curl) / curl));
           }});
}

void airPlants(Brush& b) {
  const bool is_red = b.form == "blush", is_quill = b.form == "quill";
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, k = double(i) / b.count;
    const Colour tint = is_red ? b.base.lerp(b.accent, clamp((k - 0.22) * 1.9)) : b.varied(b.base);
    const double length = (0.97 - 0.42 * k) * (0.9 + 0.19 * b.rng());
    if (!is_quill && !is_red) {
      addCurl(b, k, a, length, tint);
      continue;
    }
    LeafStyle leaf{.arch = length * (0.46 - 0.31 * k), .fold = 0.72, .power = 0.46, .flare = -1.23};
    leaf.twist = 0.58 * b.random();
    leaf.curve = 0.157 * b.random();
    b.blade({}, a, length * (1 - 0.93 * k), length * (1.33 * k + 0.25), b.width, tint, leaf);
  }
  const Colour violet("#6737ab");
  if (is_quill) {
    b.stem({}, upward, 0.02, 0.008, b.base);
    for (int j = 0; j < 23; j++) {
      const double t = j / 23.0, dir = b.phase + PI * j;
      const V3 at{0, 0.44 + t * 0.58, 0};
      b.blade(at, dir, 0.177 * (1 - 0.83 * t * t * t), 0.153, 0.086, b.accent,
              {.tile = 2, .arch = -0.042, .fold = 0.87, .twist = 0.49});
      if (j != 7 && j != 10 && j != 15) continue;
      const V3 axis = polar(dir + 0.54, 0.93, 0.367).normalized(), flower = at + axis * 0.174;
      b.stem(at, flower, 0.011, 0.007, violet);
      b.bloom(flower, 0.11, violet, 3, 1, 0.21, {.axis = axis, .heart = Colour("#ffedbf")});
    }
  }
  for (int i = 0; is_red && i < 4; i++) {
    const V3 root = polar(i * golden, 0.065, 0.57), end = root + upward * (0.33 + i * 0.042);
    b.stem(root, end, 0.047, 0.036, violet, {.rows = 6, .cols = 10});
    b.bloom(end, 0.061, violet, 3, 1, 0.23, {.is_small = true});
  }
}

}  // namespace

Form epiphyteForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (f == "coccinea" || f == "purpurata") return orchids;
  if (!nature.is("collection", "epiphytes")) return nullptr;
  return f == "spanish" ? spanishMoss : isOneOf(f, {"xeric", "blush", "quill"}) ? airPlants : orchids;
}

}  // namespace treegen
