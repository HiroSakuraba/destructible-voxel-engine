// Herbs that grow in or near water: the part of plants/herb.js for rows with `wetland`.
#include "plants/herb.hpp"

namespace treegen {

namespace {

// Pads and a flower on the water. The water itself belongs to the landscape.
void drawWaterLily(Herb& h) {
  const int pads = 6 + int(h.random() * 3);
  for (int j = 0; j < pads; j++) {
    const double a = h.phase + j * turn + 0.14 * h.random(), r = 0.087 + h.random() * 0.036;
    const V3 at = beside({}, a, 0.155 + 0.024 * j, 0.004 + j * 0.001);
    const Colour colour = h.leaf * (0.74 + 0.48 * h.random());
    for (int k = 0; k < 32; k++)
      h.draw.blade(at, up, ray(a - 2.91 + k * 0.187), r, r * 0.119, 0.002, -0.002, colour,
                   {.shape = 0.08, .flare = 1.95, .rows = 5, .cols = 2});
  }
  const V3 at = beside({}, h.phase, 0.025, 0.012);
  for (int i = 0; i < 30; i++)
    h.draw.blade(at, up, ray(i * turn), 0.074 - 0.00175 * i, 0.018, 0.025 + i * 0.0017, -0.012, h.tips);
  h.draw.bead(at, up, 0.022, 0.038, h.core);
}

// The two stems of an iris or arrowhead, the second a little lower.
V3 drawWetStem(Herb& h, int j) {
  const V3 top = beside({}, h.phase + j * PI, 0.086, h.s.height - 0.06 - 0.12 * j);
  h.twig({}, top, 0.005);
  return top;
}

void drawBlueFlag(Herb& h) {
  for (int j = 0; j < 12; j++) {
    const double rise = 0.28 + 0.32 * h.random(), reach = 0.08 + h.random() * 0.23;
    h.draw.blade({}, up, ray(h.phase + j * 3.24), reach, 0.019, rise, 0.073, h.leaf, {.shape = 0.44, .flare = -0.7});
  }
  for (int j = 0; j < 2; j++) {
    const V3 top = drawWetStem(h, j);
    for (int k = 0; k < 3; k++) {
      const double a = h.phase + k * 2.094;
      h.draw.blade(top, up, ray(a), 0.063, 0.024, -0.033, 0.033, h.tips, {.flare = 0.91});
      h.draw.blade(top, up, ray(a), 0.039, 0.007, 0.002, 0.016, h.core);
      h.draw.blade(top, up, ray(a + 1), 0.026, 0.014, 0.052, 0.012, h.tips);
    }
  }
}

void drawArrowhead(Herb& h) {
  for (int j = 0; j < 12; j++) {
    const double a = h.phase + j * turn, rise = 0.28 + 0.32 * h.random();
    const V3 at = beside({}, a, 0.12 + 0.11 * h.random(), rise * 0.77);
    h.twig({}, at, 0.004);
    h.draw.blade(at, up, ray(a), 0.095, 0.069, 0.19, 0.015, h.leaf, {.flare = -1.35});
    for (const double sign : {-1.0, 1.0})
      h.draw.blade(at, up, ray(a + sign * 1.36), 0.074, 0.033, -0.094, 0.006, h.leaf);
  }
  for (int j = 0; j < 2; j++) {
    const V3 top = drawWetStem(h, j);
    for (int k = 0; k < 3; k++)
      for (int l = 0; l < 4; l++) {
        const double a = h.phase + k * 2.094 + l;
        const V3 base = top + up * (-0.042 * l), tip = beside(base, a, 0.04, 0.033);
        h.twig(base, tip, 0.0015);
        h.flower(tip, beside(up, a, 1, 0).normalized(), 0.017, 3);
      }
  }
}

// Michigan Lily with one stem, and White Turtlehead with three.
void drawLeafyStems(Herb& h, bool is_lily) {
  for (int i = 0; i < (is_lily ? 1 : 3); i++) {
    const V3 top = beside({}, h.phase + i * turn, is_lily ? 0.04 : 0.091, h.s.height - 0.05 - 0.064 * i);
    h.twig({}, top, 0.005);
    const int whorl = is_lily ? 6 : 2;
    for (int j = 1; j <= 10; j++)
      for (int k = 0; k < whorl; k++)
        h.draw.blade(V3().lerp(top, 0.08 * j), up, ray(h.phase + j * 1.57 + k * 6.283 / whorl), 0.153 - j * 0.005,
                     is_lily ? 0.011 : 0.019, 0.025, 0.032, h.leaf);
    for (int j = 0; j < (is_lily ? 5 : 10); j++) {
      const double a = h.phase + j * turn;
      const V3 base = top + up * (-j * (is_lily ? 0.049 : 0.012));
      const V3 at = beside(base, a, is_lily ? 0.142 : 0.018, is_lily ? 0.017 : 0.016);
      h.twig(base, at, 0.0027);
      if (!is_lily) {
        h.draw.bead(at, beside(up, a, 0.86, 0).normalized(), 0.013, 0.023, h.tips);
        h.draw.bead(beside(at, a, 0.006, -0.006), up, 0.011, 0.012, h.tips);
        continue;
      }
      for (int k = 0; k < 6; k++) {
        const double b = a + k * 1.047;
        const V3 anther = beside(at, b, 0.014, -0.056);
        h.draw.blade(at, up, ray(b), 0.049, 0.014, 0.039, -0.042, h.tips);
        h.twig(at, anther, 0.0012, h.core);
        h.draw.bead(anther, up, 0.003, 0.007, Colour("#70311a"));
      }
    }
  }
}

}  // namespace

void drawWetland(Herb& h) {
  const std::string_view kind = h.s.wetland;
  if (kind == "pad") drawWaterLily(h);
  else if (kind == "iris") drawBlueFlag(h);
  else if (kind == "arrow") drawArrowhead(h);
  else drawLeafyStems(h, kind == "lily");
}

}  // namespace treegen
