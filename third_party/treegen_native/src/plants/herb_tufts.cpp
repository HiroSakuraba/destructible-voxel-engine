// Five grasses and sedges of the prairie that are described like herbs: the second half of plants/herb.js.
#include "plants/herb.hpp"

namespace treegen {

using std::sqrt;

namespace {

// Tussock Sedge: old sheaths support a raised crown, and the outer leaves bend back to the ground.
void drawMound(Herb& h) {
  Random& random = h.random;
  const Colour straw("#88643c");
  for (int i = 0; i < h.count; i++) {
    const double a = h.phase + i * turn, layer = sqrt(random());
    const V3 out = ray(a), foot = out * ((0.095 + 0.06 * random()) * layer);
    const V3 crown = foot + up * (0.22 - 0.09 * layer + 0.07 * random()) + out * (0.03 * layer);
    if (layer > 0.78) {
      const double reach = 0.06 + 0.12 * random();
      h.draw.blade(crown, up, out, reach, 0.005, -crown.y, 0.04, straw * (0.6 + random()), {.rows = 6, .cols = 2});
    }
    h.draw.tube(foot, crown, 0.013, 0.008, straw * (0.45 + 0.65 * random()), 4);
    const double reach = 0.055 + layer * (0.19 + 0.17 * random());
    const V3 direction = ray(a + 0.42 * random());
    const double rise = 0.49 - 0.59 * layer * layer + 0.12 * (random() - 0.5);
    h.draw.blade(crown, up, direction, reach, 0.003, rise, 0.12 + 0.21 * layer, h.leaf * (0.68 + random() * 0.75),
                 {.flare = -0.6, .rows = 14, .cols = 2});
    if (i % 29) continue;
    V3 tip = crown + out * (0.19 * random());
    tip.y = h.s.height - 0.115 * random();
    h.twig(crown, tip, 0.0016);
    for (const double drop : {0.0, -0.056, -0.092})
      h.draw.bead(tip + up * drop, up, 0.0026, 0.019, h.tips * 0.56, 6, 4);
  }
}

// One shoot of a tuft.
struct Shoot {
  V3 base, end, out;
  double angle, f, spread;  // f: how far out it is, from 0 to 1
};

void drawJuneGrass(Herb& h, const Shoot& shoot, int i) {
  Random& random = h.random;
  const double reach = shoot.spread * (0.21 + random() * 0.29);
  const double rise = h.s.height * (0.45 - 0.28 * shoot.f + 0.12 * random());
  h.draw.blade(shoot.base, up, shoot.out, reach, h.s.width * 0.64, rise, h.s.height * 0.08,
               h.leaf * (0.7 + random() * 0.68), {.flare = -0.7, .rows = 13, .cols = 2});
  if (i % 9) return;
  h.twig(shoot.base, shoot.end, 0.001);
  for (int j = 0; j < 31; j++) {
    const V3 at = shoot.base.lerp(shoot.end, 0.77 + 0.23 * j / 31);
    h.draw.bead(at + ray(j * turn) * 0.003, up, 0.0034, 0.009, h.tips * (0.76 + random() * 0.45), 5, 3);
  }
}

void drawIndianGrass(Herb& h, const Shoot& shoot, int i) {
  Random& random = h.random;
  const auto& [base, end, out, a, f, spread] = shoot;
  const double rise = 0.56 + 0.51 * random();
  h.draw.blade(base, up, out, 0.085 + 0.25 * f, h.s.width / 2, rise, 0.12, h.leaf * (0.76 + random() * 0.56),
               {.shape = 0.32, .flare = -1, .rows = 11, .cols = 2});
  if (i % 13) return;
  h.twig(base, end, 0.003);
  for (int k = 1; k <= 3; k++)
    h.draw.blade(base.lerp(end, 0.18 * k), up, ray(a + k * turn), 0.24, 0.008, 0.31, 0.08, h.leaf);
  for (int j = 0; j < 31; j++) {
    const double u = j / 31.0;
    const V3 at = base.lerp(end, 0.84 + 0.16 * u);
    const V3 tip = at + ray(j * turn) * ((0.023 + 0.058 * random()) * sqrt(1 - u)) + up * (0.08 * (1 - u));
    h.twig(at, tip, 0.0008, h.tips);
    for (int k = 0; k < 4; k++) h.draw.bead(tip.lerp(at, k / 6.0), up, 0.0027, 0.008, h.tips, 5, 3);
  }
}

void drawLowSedge(Herb& h, const Shoot& shoot, int i) {
  Random& random = h.random;
  const double height = h.s.height, f = shoot.f;
  const double reach = shoot.spread * (0.41 + 0.31 * random()), rise = height * (0.86 - 0.85 * f + 0.1 * random());
  h.draw.blade(shoot.base, up, shoot.out, reach, h.s.width / 2, rise, height * (0.11 + 0.29 * f),
               (i % 19 ? h.leaf : h.tips) * (0.62 + 0.89 * random()),
               {.shape = 0.31, .flare = -1, .rows = 10, .cols = 1});
}

void drawDropseed(Herb& h, const Shoot& shoot, int i) {
  Random& random = h.random;
  const auto& [base, end, out, a, f, spread] = shoot;
  const double length = h.s.height * (0.78 + 0.21 * random()), rise = length * (0.5 - 0.45 * f * f + 0.09 * random());
  const Colour colour = (i % 12 ? h.leaf : h.tips) * (0.65 + 0.72 * random());
  h.draw.blade(base, up, out, spread * 0.47, h.s.width / 2, rise, length * (0.22 + 0.21 * f), colour,
               {.shape = 0.36, .flare = -1.2, .rows = 11, .cols = 1, .torsion = random() * 2});
  if (i % 47) return;
  // Each open panicle follows its own stem, which bends over.
  const double top = h.s.height * (0.66 + 0.34 * random()), reach = spread * (0.24 + 0.36 * random());
  const auto stem = [&](double t) { return base + out * (reach * t * t) + up * (top * t * (1.28 - 0.28 * t)); };
  for (int k = 1; k <= 9; k++) h.twig(stem((k - 1) / 9.0), stem(k / 9.0), 0.0011);
  for (int j = 0; j < 14; j++) {
    const double t = j / 14.0;
    const V3 at = stem(0.72 + 0.27 * t);
    V3 tip = at + ray(a + j * turn) * ((0.042 + 0.042 * random()) * (1 - t));
    tip += up * (0.013 + 0.053 * random()) + out * 0.026;
    h.twig(at, tip, 0.00048, h.tips);
    h.draw.bead(tip, up, 0.0016, 0.0031, h.tips, 4, 2);
  }
}

}  // namespace

void drawTuft(Herb& h) {
  const HerbRow& s = h.s;
  if (s.tuft == "mound") return drawMound(h);
  const auto draw = s.tuft == "june"      ? drawJuneGrass
                    : s.tuft == "panicle" ? drawIndianGrass
                    : s.tuft == "low"     ? drawLowSedge
                                          : drawDropseed;
  for (int i = 0; i < h.count; i++) {
    const double a = i * turn + h.phase + 0.24 * h.random(), f = sqrt(double(i) / h.count);
    const V3 out = ray(a);
    const double spread = s.height * h.p.spread * f;
    const V3 base = out * (spread * s.habit.root);
    V3 end = base + out * (spread * s.habit.splay) + up * (s.height * (0.96 - f * s.habit.variation * h.random()));
    end.x += s.height * (h.p.lean + (h.p.variant == "windswept" ? 0.18 : 0));
    draw(h, {base, end, out, a, f, spread}, i);
  }
}

}  // namespace treegen
