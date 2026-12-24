// Herbs of the forest floor that stand in patches: `woodland` in plants/herb.js.
#include "plants/herb.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin;

namespace {

// Leaflets around the end of a stalk.
void drawLobes(Herb& h, const V3& at, double angle, int count, double reach, double width, double rise) {
  for (int k = 0; k < count; k++) {
    const double length = reach * (0.88 + 0.2 * h.random());
    h.draw.blade(at, up, ray(angle + k * 6.283 / count), length, width, rise, 0.24 * reach,
                 h.leaf * (0.84 + h.random() * 0.32), {.serration = 0.12, .shape = 0.48, .ripple = 0.09, .rows = 14});
  }
}

// All patches look the same way, so that their flowers can be seen.
V3 commonDirection(double a) { return ray(-0.3 + 0.15 * sin(a)); }

// Two umbrellas with a single flower in the fork below them.
void drawMayapple(Herb& h, const Stalk& stem, double a) {
  if (h.p.sterile) {
    // Shoots that do not flower have one umbrella and no fork.
    h.twig(stem.start, stem.end, 0.005);
    return drawLobes(h, stem.end, a, 8, 0.175, 0.068, -0.069);
  }
  const V3 out = commonDirection(a), fork = stem.at(0.68);
  h.twig(stem.start, fork, 0.006);
  for (const double side : {-1.0, 1.0}) {
    const V3 at = stem.at(side > 0 ? 0.99 : 0.89) + out * (side * 0.125);
    h.twig(fork, at, 0.0038);
    drawLobes(h, at, a, 8, 0.152, 0.059, -0.063);
  }
  const V3 at = fork + up * -0.022 + ray(1.2) * 0.036;
  h.twig(fork, at, 0.002);
  h.flower(at, V3{0.1, -0.76, 0.64}.normalized(), 0.033, 7);
}

// The hood over the flower: one sheet that springs from the back half of the rim.
void drawHood(Herb& h, const V3& rim, const Colour& pale) {
  constexpr int rows = 24, cols = 20;
  for (int j = 0; j <= rows; j++) {
    const double t = double(j) / rows, bend = PI * 0.68 * t;
    for (int k = 0; k <= cols; k++) {
      const double x = 2.0 * k / cols - 1, arc = x * PI / 2;
      V3 at = rim;
      at.x += sin(arc) * (0.026 + 0.012 * sin(t * PI)) * (1 - 0.91 * pow(t, 5));
      at.y += 0.067 * sin(bend) - 0.075 * pow(t, 4) - 0.012 * x * x * sin(t * PI);
      at.z += -0.026 * cos(arc) * (1 - t) + 0.047 * (1 - cos(bend));
      h.sink.vertex(at * h.scale, up, 0.52 + 0.2 * k / cols, 0.52 + 0.2 * t, h.tips.lerp(pale, k % 4 ? 0.035 : 0.54));
      if (k && j) h.draw.stitch(h.sink.count - 1, cols);
    }
  }
}

void drawJack(Herb& h, const Stalk& stem, double a) {
  const V3 out = commonDirection(a), fork = stem.at(0.39);
  h.twig(stem.start, fork, 0.006);
  for (const double side : {-1.0, 1.0}) {
    const V3 at = stem.at(side > 0 ? 0.99 : 0.89) + out * (side * 0.102);
    h.twig(fork, at, 0.0038);
    for (const double angle : {-1.1, 0.0, 1.1})
      h.draw.blade(at, up, ray(-0.3 + angle + (side < 0 ? PI : 0)), 0.161, 0.051, -0.076, 0.052, h.leaf);
  }
  const V3 at = stem.at(0.56), rim = at + up * 0.085;
  h.twig(fork, at, 0.004);
  const Colour pale("#bed188");
  h.draw.tube(at, rim, 0.012, 0.026, pale, 16);
  h.draw.bead(rim, up, 0.006, 0.036, Colour("#756335"));
  for (int k = 0; k < 19; k++) {
    const V3 side = ray(k * 0.331);
    h.draw.tube(at + side * 0.012, rim + side * 0.026, 0.001, 0.003, k % 2 ? h.tips : pale, 4);
  }
  drawHood(h, rim, pale);
}

void drawStrawberry(Herb& h, const Stalk& stem, double a, int i) {
  const V3 base = stem.start, axis = (ray(a) * 0.36 + up).normalized();
  if (i) {
    // Low, reddish runners join the young plants to the first.
    const Colour runner("#994f37");
    V3 joint = base * 0.5 + ray(a + 1.57) * 0.021;
    joint.y = 0.013;
    h.twig({}, joint, 0.0018, runner);
    h.twig(joint, base, 0.0017, runner);
  }
  for (const double sign : {-1.0, 1.0}) {
    const double angle = a + sign * 1.39;
    const V3 at = stem.at(0.55 + 0.2 * h.random()) + ray(angle) * 0.054;
    h.twig(base, at, 0.0017);
    for (const double side : {-1.12, 0.0, 1.12})
      h.draw.blade(at, up, ray(angle + side), 0.049, 0.016, 0.012, 0.007, h.leaf,
                   {.serration = 0.32, .flare = 0.72, .rows = 16});
  }
  const V3 at = stem.at(0.57 + 0.09 * h.random());
  h.twig(base, at, 0.0012);
  h.flower(at, axis, 0.011, 5);
}

// Two leaves on curved stalks, and a flower that lies on the ground between them.
void drawGinger(Herb& h, const Stalk& stem, double a, int i) {
  const V3 base = stem.start, axis = (ray(a) * 0.36 + up).normalized();
  if (i) h.twig({}, base, 0.0013);
  for (const double sign : {-1.0, 1.0}) {
    const V3 out = ray(a + sign * 1.39);
    const double rise = 0.157 - 0.012 * i - 0.006 * h.random();
    V3 last = base;
    for (int k = 1; k <= 10; k++) {
      const double t = k / 10.0;
      const V3 next = base + out * (0.047 * t * t) + up * (rise * t * (1.58 - 0.58 * t));
      h.draw.tube(last, next, 0.0018, 0.0018, h.leaf, 6);
      last = next;
    }
    h.draw.fanLeaf(last, out, h.leaf * (0.82 + 0.26 * h.random()), false);
  }
  const V3 at = stem.at(0.07), lip = at + axis * 0.008;
  h.twig(base, at, 0.0012);
  h.draw.bead(at, axis, 0.009, 0.01, h.tips);
  const Frame around(axis);
  for (int k = 0; k < 3; k++) h.draw.blade(lip, axis, around(k * 2.094), 0.014, 0.006, 0.004, 0.004, h.tips);
}

void drawBloodroot(Herb& h, const Stalk& stem, double a) {
  const V3 out = ray(a), at = stem.at(0.31) + out * -0.017;
  h.twig(stem.start, stem.end, 0.002);
  h.twig(stem.start, at, 0.003);
  h.draw.fanLeaf(at, out, h.leaf, true);
  h.flower(stem.end, (out * 0.36 + up).normalized(), 0.023, 9);
}

void drawAnemone(Herb& h, const Stalk& stem, double a) {
  h.twig(stem.start, stem.end, 0.002);
  for (int j = 0; j < 3; j++) {
    const V3 at = stem.at(0.35 + 0.18 * h.random()) + ray(a + j * turn) * 0.094;
    h.twig(stem.start, at, 0.002);
    drawLobes(h, at, a, 5, 0.074, 0.019, 0.026);
  }
  drawLobes(h, stem.at(0.69), a, 6, 0.069, 0.016, 0.021);
  h.flower(stem.end, (ray(a) * 0.36 + up).normalized(), 0.023, 5);
}

}  // namespace

bool drawForestHerb(Herb& h, const V3& base, const V3& end, double a, int i) {
  const std::string_view head = h.s.head;
  const Stalk stem{base, end};
  if (head == "mayapple") drawMayapple(h, stem, a);
  else if (head == "jack") drawJack(h, stem, a);
  else if (head == "strawberry") drawStrawberry(h, stem, a, i);
  else if (head == "ginger") drawGinger(h, stem, a, i);
  else if (head == "bloodroot") drawBloodroot(h, stem, a);
  else if (head == "anemone") drawAnemone(h, stem, a);
  else return false;
  return true;
}

}  // namespace treegen
