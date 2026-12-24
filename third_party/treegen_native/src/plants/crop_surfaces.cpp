#include "plants/crop_surfaces.hpp"

namespace treegen {

using std::abs, std::cos, std::exp, std::max, std::pow, std::sin, std::sqrt;

namespace {

const Colour pale("#dbed92"), red("#ae1934"), stripe("#132e19"), seed_colour("#f2d890");

bool isOneOf(std::string_view word, std::initializer_list<std::string_view> list) {
  return std::ranges::find(list, word) != list.end();
}

// Finds the row of a table by its first member. The last row holds what is usual.
template <typename Kind, size_t count>
const Kind& kindNamed(const Kind (&kinds)[count], std::string_view name) {
  for (const Kind& kind : kinds)
    if (kind.name == name) return kind;
  return kinds[count - 1];
}

struct FruitKind {
  std::string_view name;
  int lobes = 0;
  double depth = 0;  // of the furrows between the lobes
  double inset = 0;  // of both poles
  int columns = 20, rows = 16;
};
constexpr FruitKind fruit_kinds[] = {
    {"pumpkin", 12, 0.095, 0.19, 48}, {"tomato", 7, 0.043, 0.16}, {"pepper", 4, 0.13, 0.135, 28},
    {"squash", 9, 0.037},             {"onion", 14, 0.012},       {"berry", 6, 0.016, 0, 32},
    {"melon", 0, 0, 0, 64, 24},       {""},
};

// How wide a fruit is at the height z, from -1 to 1.
double widthAt(std::string_view kind, double z) {
  const double r = sqrt(max(0.0, 1 - z * z));
  if (kind == "berry") return pow(r, 1.18) * (1 + 0.39 * z);
  if (kind == "eggplant") return r * (0.91 - 0.34 * z + 0.13 * cos(PI * (z + 0.45)));
  if (kind == "pepper") return pow(r, 0.55) * (1 + 0.13 * z);
  if (kind == "cucumber") return pow(r, 0.57);
  if (kind == "tomato") return pow(r, 0.85);
  if (kind == "squash") return pow(r, 0.76) * (1 - 0.25 * z);
  if (kind == "onion") return r * (1 - 0.21 * z) + 0.13 * pow(max(z, 0.0), 5);
  return r;
}

struct LeafKind {
  std::string_view name;
  double crinkle = 0.052, teeth = 0.018;
  int rows = 10, columns = 6, serrations = 7;
  double tip = 0.69;     // the larger, the more pointed
  double bulge = -0.17;  // widest beyond the middle, or before it
  double cup = 0.13;
};
constexpr LeafKind leaf_kinds[] = {
    {"lettuce", 0.24, 0.09, 23, 12, 7, 0.37, 0.46, 0.25},
    {"cabbage", 0.072, 0.018, 23, 12, 7, 0.37, 0.46, 0.28},
    {"berry", 0.052, 0.112, 24, 8, 10, 0.48, 0.46},
    {"beet", 0.125, 0.018, 10, 8},
    {"tomato", 0.052, 0.14, 14, 6, 4},
    {"eggplant", 0.052, 0.071, 14, 6, 4},
    {""},
};

}  // namespace

// Leaves of squashes: how many lobes, how deep the cuts between them are, and how far they reach around the stalk.
struct CropSurfaces::Cucurbit {
  std::string_view name;
  int lobes;
  double depth, reach;
};

void CropSurfaces::corner(const V3& position, const Colour& colour, int panel, double u, double v, int column, int row,
                          int columns) {
  vertex(position, panel, u, v, colour);
  if (column && row) stitch(sink().count - 1, uint32_t(columns));
}

void CropSurfaces::fruit(const V3& centre, const V3& axis, double radius, double height, const Colour& colour,
                         std::string_view kind) {
  const Frame around(axis);
  const auto& [name, lobes, depth, inset, columns, rows] = kindNamed(fruit_kinds, kind);
  const bool is_melon = kind == "melon", is_onion = kind == "onion", is_buried = is_onion || kind == "root";
  const bool is_glossy = kind == "tomato" || kind == "pepper";
  const double start = is_buried ? std::asin((-centre.y - 0.001) / height) : -PI * 0.5;
  for (int j = 0; j <= rows; j++) {
    const double v = (j + 0.002) / (rows + 0.004), z = sin(start + (PI * 0.5 - start) * v);
    const double girth = widthAt(kind, z);
    for (int i = 0; i <= columns; i++) {
      const double u = double(i) / columns, a = u * 2 * PI;
      const double wave = cos(a * lobes + 0.13 * sin(4 * z));
      const V3 place = centre + axis * (height * z * (1 - inset * pow(z, 10) + inset * 0.42 * wave * pow(z, 4))) +
                       around(a) * (radius * girth * (1 + depth * wave));
      Colour c = colour * ((0.84 + 0.19 * z) * (1 + wave * depth * 1.58));
      if (is_buried) c *= 0.66 + 0.46 * clamp(place.y / height * 1.53) + 0.043 * sin(a * 28 + v);
      if (is_melon) {
        const double band = sin(10 * a + sin(29 * z + cos(4 * a)) * 0.68 + sin(13 * z + 3 * a) * 0.43);
        c = c.lerp(stripe, clamp(0.46 + band * 1.07) * 0.93);
      }
      if (is_glossy) c = c.lerp(pale, 0.055 * pow(max(0.0, z), 6));
      if (is_onion) c = c.lerp(pale, pow(max(0.0, z), 3) * 0.78);
      corner(place, c, 3, u, v, i, j, columns);
    }
  }
  if (kind != "berry") return;
  for (int i = 0; i < 78; i++) {
    const double z = (i + 0.5) / 78 * 1.76 - 0.88;
    const V3 place = centre + axis * (height * z) + around(i * 2.39996) * (widthAt(kind, z) * radius * 0.996);
    bead(place, axis, 0.031 * radius, 0.056 * radius, seed_colour, 4, 3);
  }
}

// The veins of squashes spread from the stalk. Each lobe is shaped around its own, so that outline and fold agree
// from both sides.
void CropSurfaces::palmate(const V3& base, const V3& direction, double length, double width, double rise, double arch,
                           const Colour& colour, const Cucurbit& kind, double phase) {
  const V3 side = direction.cross(up).normalized();
  const int columns = kind.lobes * 10;
  constexpr int rows = 9;
  for (int j = 0; j <= rows; j++) {
    const double v = (j + 0.01) / (rows + 0.01);
    for (int i = 0; i <= columns; i++) {
      const double t = double(i) / columns * 2 - 1, a = t * kind.reach;
      const double wave = 0.5 + 0.5 * cos(t * kind.lobes * PI);
      const double edge = (1 - kind.depth * pow(1 - wave, 2.26)) * (1 - 0.52 * t * t) *
                          (0.977 + 0.023 * cos(a * 41 + phase));
      const double reach = edge * v;
      V3 place = base + direction * (cos(a) * length * reach) + side * (sin(a) * width * reach * 1.26);
      const double roll = 0.113 * sin(phase + v * 2) * sin(a);
      place.y += rise * reach + arch * 3.4 * reach * (1 - reach) +
                 width * reach * (roll - 0.095 * wave + 0.041 * sin(17 * a + phase));
      const Colour shade = colour * (0.67 + 0.39 * v + 0.046 * wave);
      corner(place, shade.lerp(pale, pow(wave, 14) * (0.21 - 0.114 * v)), 0, (t + 1) * 0.5, v, i, j, columns);
    }
  }
}

void CropSurfaces::lamina(const V3& base, const V3& direction, double length, double width, double rise, double arch,
                          const Colour& colour, std::string_view kind, double phase) {
  static constexpr Cucurbit cucurbits[] = {
      {"squash", 5, 0.35, 2.65}, {"melon", 7, 0.65, 2.32}, {"cucumber", 5, 0.19, 2.65}};
  for (const Cucurbit& cucurbit : cucurbits)
    if (kind == cucurbit.name) return palmate(base, direction, length, width, rise, arch, colour, cucurbit, phase);

  const auto& [name, crinkle, teeth, rows, columns, serrations, tip, bulge, cup] = kindNamed(leaf_kinds, kind);
  const bool is_lettuce = kind == "lettuce", is_beet = kind == "beet";
  const int veins = kind == "berry" ? 8 : 5;
  const Colour& vein_colour = is_beet ? red : pale;
  const V3 across = direction.cross(up).normalized();
  for (int j = 0; j <= rows; j++) {
    const double v = double(j) / rows;
    const double edge = 0.012 + pow(max(0.0, sin(v * PI)), tip) * (1 + (v - 0.5) * bulge);
    V3 middle = base + direction * (length * v);
    middle.y += rise * v + arch * 4 * v * (1 - v);
    const double roll = sin(phase + v * 3) * 0.23;
    for (int i = 0; i <= columns; i++) {
      const double u = double(i) / columns, x = 2 * u - 1, a = abs(x);
      const double span = edge * width * (1 - a * a * square(sin(PI * serrations * v + 0.25 * x)) * teeth);
      V3 place = middle + across * (x * span);
      const double vein = cos(PI * 2 * (v * veins - a * 1.64 + x * 0.18));
      if (is_lettuce) place += direction * (crinkle * width * sin(22 * x + v * 11 + phase) * pow(v, 5));
      place.y += span * (cup * x * x + roll * x + 0.034 * vein * a);
      place.y += crinkle * width * (sin(32 * v + phase + 6 * x) + 0.52 * cos(39 * x + v * 16)) * a * a * edge;
      const Colour shade = colour * ((0.68 + 0.44 * v) * (0.96 + vein * 0.048 + sin(17 * v + phase + 7 * x) * 0.033));
      const double rib = exp(-a * 23) * (1 - v * 0.84);
      const double share = rib * (is_beet ? 0.94 : 0.29) + pow(max(0.0, vein), 12) * a * (is_beet ? 0.33 : 0.065);
      corner(place, shade.lerp(vein_colour, share), 0, u, v, i, j, columns);
    }
  }
}

void CropSurfaces::wrap(double phase, double radius, double reach, const Colour& colour) {
  const Frame around(up);
  constexpr int rows = 14, columns = 16;
  for (int j = 0; j <= rows; j++) {
    const double t = double(j) / rows;
    for (int i = 0; i <= columns; i++) {
      const double x = (i - 8) / 8.0;
      const double latitude = -0.86 + t * (2.29 + reach - 0.68 * x * x + 0.035 * cos(x * 11 + phase));
      V3 place = around(phase + x * (1.04 + 0.25 * t) + 0.4 * t) * (radius * cos(latitude));
      place.y = 0.485 + radius * sin(latitude);
      const Colour shade = colour * (0.83 + 0.24 * t);
      corner(place, shade.lerp(pale, 0.39 * exp(-abs(x) * 13)), 0, double(i) / columns, t, i, j, columns);
    }
  }
}

void paintCropSkins(Canvas& canvas, const Recipe& p, std::string_view form) {
  const Noise field(p.seed + 13);
  const int n = canvas.n, size = n / 4;
  const bool is_straight = isOneOf(
      form, {"leek", "onion", "wheat", "rice", "maize", "barley", "millet", "oats", "rye", "sorghum"});
  const bool is_waxy = isOneOf(form, {"cabbage", "canola", "leek"});
  const bool is_glossy = isOneOf(form, {"eggplant", "pepper", "strawberry", "tomato"});
  const bool is_stippled = isOneOf(form, {"cucumber", "courgette", "watermelon"});
  const bool is_mottled = form == "courgette";
  for (const bool is_skin : {false, true}) {
    const int start = is_skin ? 3 * size : 2 * size;
    for (int y = 0; y < size; y++)
      for (int x = 0; x < size; x++) {
        const double u = (x + 0.5) / size, v = (y + 0.5) / size;
        const double grain = field.noise(u, v, 161, 132) - 0.5, mottle = field.noise(u, v, 9, 12) - 0.5;
        const double detail = field.noise(u, v, 39, 44) - 0.5;
        // Height and roughness follow the same features as the colour.
        double shade, relief, roughness, yellow;
        if (is_skin) {
          const double spots = pow(clamp((detail + 0.13) * 1.85), 6), stripes = field.noise(u, v, 61, 4) - 0.5;
          const double speckle = is_stippled ? 0.17 * spots + 0.094 * stripes : 0.033 * detail;
          shade = 0.93 + 0.067 * mottle + 0.048 * grain + speckle;
          yellow = 0.02 * grain + 0.022 * detail;
          relief = 0.006 * grain + 0.005 * detail + (is_stippled ? 0.029 * spots : 0.003 * stripes);
          roughness = (is_glossy ? 0.13 : 0.29) + 0.39 * p.roughness + 0.075 * detail;
        } else {
          const double half = abs(u - 0.5) * 2, rib = exp(-half * (31 + 22 * v)) * (1 - 0.78 * v);
          const double branch =
              (is_straight ? u * 14 : 7 * (v - 0.234 * half - 0.073 * half * half)) + 0.12 * mottle;
          const double vein = pow(abs(cos(branch * PI)), 17) * (1 - 0.41 * half);
          const double net = pow(abs(cos(PI * (branch * 3.7 + half * 7 + 0.41 * detail))), 9);
          yellow = 0.025 * detail + 0.046 * mottle;
          shade = 0.857 + 0.133 * mottle + 0.065 * grain + 0.085 * detail + 0.16 * vein + 0.24 * rib +
                  (is_mottled ? 0.25 * clamp(3 * mottle + 0.37) * net : 0.022 * net);
          relief = 0.012 * grain + 0.026 * detail + 0.032 * vein + 0.087 * rib + 0.009 * net;
          roughness = (is_waxy ? 0.22 : 0.32) + 0.5 * p.roughness + 0.087 * detail;
        }
        const size_t pixel = size_t(start + y) * size_t(n) + size_t(start + x), k = pixel * 4;
        canvas.albedo[k] = toByte(255 * (shade + yellow));
        canvas.albedo[k + 1] = toByte(255 * shade);
        canvas.albedo[k + 2] = toByte(255 * (shade - yellow));
        canvas.height[pixel] = float(relief);
        canvas.orm[k + 1] = toByte(255 * roughness);
      }
  }
}

}  // namespace treegen
