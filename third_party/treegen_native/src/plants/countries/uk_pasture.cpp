// Pasture grasses, their runners and flowering stems. Ported from plants/countries/uk-pasture.js.
#include "plants/directions.hpp"
#include "plants/flowers.hpp"
#include "plants/surfaces.hpp"
#include "table.hpp"

namespace treegen {
namespace {

using std::ceil, std::max, std::pow, std::sqrt;

struct Branches {
  std::string_view form;
  int tiers, rays;
  double width, lift;  // shares of panicle length
  int grains;
  double size;  // spikelet length in metres
};

constexpr Branches branches[] = {
    {"floating", 8, 1, 0.088, 0.29, 2, 0.028},
    {"reed", 8, 3, 0.39, 0.27, 6, 0.01},
    {"creeping", 6, 3, 0.205, 0.31, 4, 0.0029},
    {"cocksfoot", 6, 1, 0.39, 0.255, 21, 0.009},
    {"fog", 8, 3, 0.217, 0.38, 5, 0.006},
    {"bent", 5, 3, 0.365, 0.23, 4, 0.0027},
    {"fescue", 6, 2, 0.17, 0.28, 3, 0.016},
    {"brome", 5, 2, 0.153, 0.34, 2, 0.024},
};

struct Pasture {
  const Recipe& p;
  const Row& s;
  Random& random;
  Surfaces draw;
  double line;  // minimum radius for stems in the projected picture

  const Frame radial{up};
  const std::string_view form = s.text("form");
  const bool floating = form == "floating", creeping = form == "creeping";
  const bool reed = form == "reed", fog = form == "fog";
  const bool cocksfoot = form == "cocksfoot", brome = form == "brome";
  const bool closed = p.variant == "buds" || p.variant == "young";
  const bool windswept = p.variant == "windswept", lush = p.variant == "lush";
  const double wind = p.lean + (windswept ? 0.39 * p.spread : 0);
  const double fade = p.variant == "dry" ? 0.91 : p.variant == "faded" ? 0.45 : 0;
  const Colour straw{"#bc9755"};
  const Colour leaf = Colour(p.leaf).lerp(straw, fade);
  const Colour stalk = leaf.lerp(Colour("#c3bc71"), 0.32);
  const Colour tips = closed ? stalk : Colour(p.tips).lerp(Colour("#e2c18b"), fade);
  const double size = s.number("size"), arch = s.number("arch"), height = s.number("height");

  double vary() { return 1 + (random() - 0.5) * p.variation; }
  void stem(const V3& from, const V3& to, double radius, double tip) {
    draw.tube(from, to, max(line, radius), max(line, tip), stalk, 5);
  }
  void blade(const V3& base, double angle, double length, double rise, double bend, const Colour& colour);
  void spikelet(const V3& base, const V3& axis, const V3& side, double reach, const Colour& colour);
  void panicle(const V3& base, const V3& axis, double length, double angle);
  void patch();
};

void Pasture::blade(const V3& base, double angle, double length, double rise, double bend, const Colour& colour) {
  V3 dir = radial(angle) * length;
  dir.x += wind * rise;
  const double width = max(0.84 * line, size * vary());
  const double torsion = (random() - 0.5) * 1.35;
  draw.blade(base, up, dir.normalized(), dir.length(), width, rise, bend, colour,
             {.shape = reed ? 0.23 : 0.42, .fold = cocksfoot ? 0.82 : 0.31, .flare = -0.6,
              .ripple = fog ? 0.13 : 0.071, .rows = 10, .cols = 2, .phase = angle, .torsion = torsion});
}

// Two ranks of overlapping lemmas. Only the brome extends each one into a stiff straight awn.
void Pasture::spikelet(const V3& base, const V3& axis, const V3& side, double reach, const Colour& colour) {
  const int scales = floating ? 10 : brome ? 7 : 5;
  const double length = reach * 0.41;
  for (int j = 0; j < scales; j++) {
    const V3 node = base + axis * ((reach - length) * j / (scales - 1));
    const int sign = j % 2 ? 1 : -1;
    const V3 end = node + axis * length + side * (sign * 0.0019);
    const Colour tint = colour * (0.83 + 0.35 * j / scales);
    draw.tube(node, end, max(line * 0.58, 0.0019), 0.00027, tint, 4);
    if (brome) draw.tube(end, end + axis * 0.007 + side * (sign * 0.002), 0.00042, 0.00008, tint, 3);
  }
}

void Pasture::panicle(const V3& base, const V3& axis, double length, double angle) {
  const Frame around(axis);
  const Colour colour = tips * vary();
  if (form == "foxtail") {
    const Colour glume = stalk.lerp(straw, 0.26);
    const Colour core = glume.lerp(colour, closed ? 0 : 0.45);
    const double radius = max(0.0044, 1.54 * line);
    draw.tube(base, base + axis * length, radius, radius * 0.92, core, 6);
    for (int i = 0; i < 94; i++) {
      const V3 dir = around(turn * i);
      const V3 node = base + axis * (i / 94.0 * length);
      const V3 end = node + dir * (0.006 * vary()) + axis * 0.008;
      draw.tube(node, end, 0.0026, 0.0008, i % 3 ? glume : core, 4);
      draw.tube(end, end + axis * 0.006, 0.00051, 0.00009, glume, 3);
      if (!closed && !fade && i % 3 == 0)
        draw.tube(end, end + dir * 0.0045 - axis * 0.002, 0.0012, 0.00067, colour, 4);
    }
    return;
  }

  const Branches& b = *std::ranges::find(branches, form, &Branches::form);
  const double spread = fog ? 0.42 + 0.65 * random() : 1;
  const double open = closed ? 0.18 : creeping && fade ? 0.3 : spread;
  Colour glume = stalk.lerp(colour, fog ? 0.58 : 0.33);
  if (fog) glume = glume.lerp(Colour("#f4dec6"), open * 0.39);
  draw.tube(base, base + axis * (0.93 * length), max(line, 0.0014), max(line, 0.00044), glume, 5);
  for (int j = 0; j < b.tiers; j++) {
    const double t = double(j) / b.tiers;
    const V3 node = base + axis * (0.93 * t * length);
    for (int k = 0; k < b.rays; k++) {
      const bool short_ray = form == "fescue" && k == 1;
      const double a = angle + j * turn + k * 2 * PI / b.rays + 0.6 * random();
      const V3 dir = around(a);
      const double reach = length * (short_ray ? 0.46 : 1) * vary();
      const V3 tip = node + dir * (b.width * open * (1 - 0.84 * t) * reach) + axis * (b.lift * (1 - 0.64 * t) * reach);
      draw.tube(node, tip, max(line * 0.68, cocksfoot ? 0.0012 : 0.00077), max(0.00033, line * 0.42), glume, 3);
      const int grains = short_ray ? 1 + j % 2 : b.grains;
      for (int m = 1; m <= grains; m++) {
        const V3 side = around(a + m * turn);
        // Dactylis concentrates its spikelets in one-sided terminal knots.
        const double back = 1 - double(m) / grains;
        const V3 from = node.lerp(tip, 1 - (cocksfoot ? 0.45 : 0.75) * back);
        const double branch = back * reach * open * (cocksfoot ? 0.062 : 0.119);
        const V3 start = from + side * branch + axis * (branch * 0.92);
        if (m < grains) draw.tube(from, start, 0.00053, 0.00022, glume, 3);
        const V3 along = (axis + dir * (cocksfoot ? 0.75 : 0.21 * open)
                          + side * (cocksfoot ? 0.61 : 0.24 * open)).normalized();
        Colour tint = glume.lerp(colour, random());
        tint *= vary();
        const double grain = b.size * vary() / height;
        if (brome || floating || form == "fescue") {
          spikelet(start, along, side, grain, tint);
        } else {
          const V3 mid = start + along * (grain * 0.43);
          const double width = max(line * 0.84, (cocksfoot ? 0.0024 : 0.00185) / height);
          draw.tube(start, mid, 0.00048, width, tint, 3);
          draw.tube(mid, start + along * grain, width, 0.00019, tint, 3);
        }
      }
    }
  }
}

void Pasture::patch() {
  const double density = p.density * (p.variant == "sparse" ? 0.45 : 1);
  const int count = int(ceil(s.number("count") * density * (lush ? 1.27 : 1)));
  const int heads = int(ceil(s.number("heads") * density * (lush ? 0.38 : p.variant == "seeded" ? 1.5 : 1)));
  const double phase = random() * 2 * PI;

  // Creeping bent and floating sweet-grass send up shoots along runners.
  std::vector<V3> nodes;
  if (creeping || floating) {
    for (int i = 0; i < (heads + 1) / 2; i++) {
      V3 node;
      for (int j = 0; j < 5; j++) {
        const double step = p.spread * (windswept ? 0.069 : 0.092) * vary();
        V3 end = node + radial(phase + i * turn + 0.7 * random()) * step;
        end.y = 0.007 + 0.014 * random();
        stem(node, end, 0.0035, 0.0024);
        nodes.push_back(end);
        node = end;
      }
    }
  }
  const double rise = s.number("rise");
  for (int i = 0; i < count; i++) {
    const double a = phase + i * turn;
    const double outer = sqrt((i + random()) / count);
    const V3 foot = nodes.empty() ? radial(a) * (p.spread * outer * 0.19 * random()) : nodes[i % nodes.size()];
    const bool flat = floating && i % 3 == 0;
    const double reach = p.spread * (flat ? 0.36 : 0.067 + pow(outer, 1.37) * (nodes.empty() ? 0.62 : 0.35)) * vary();
    const double lift = flat ? 0.006 : rise * (1 - pow(outer, 2.6)) * vary();
    const double tint = vary();
    Colour colour = leaf * (tint * (0.75 + random() * 0.49));
    if (outer > 0.9 && !lush) colour = colour.lerp(straw, random() * 0.48);
    const double angle = a + random() - 0.5;
    const double bend = flat ? 0.012 : arch * outer * vary();
    blade(foot, angle, reach, lift, bend, colour);
  }

  const double panicle_length = s.number("panicle");
  const double splay = brome || reed ? 0.27 : nodes.empty() ? 0.5 : 0.31;
  const double girth = reed ? 0.0048 : 0.0023;
  const int leaves = reed ? 5 : 3;
  for (int i = 0; i < heads; i++) {
    const double a = phase + i * turn;
    const V3 foot = nodes.empty() ? radial(a) * (p.spread * random() * (reed ? 0.35 : 0.13))
                                  : nodes[(i * 3) % nodes.size()];
    const double length = panicle_length * (0.82 + 0.22 * random()) * (closed ? 0.54 : 1);
    const double top = (i ? 0.72 + 0.24 * random() : 0.98) * (closed ? 0.74 : 1);
    const double lean = p.spread * splay * sqrt(double(i) / heads) * vary() * (windswept ? 0.72 : 1);
    V3 neck = foot + radial(a) * lean;
    neck.y = top - length;
    neck.x += wind * neck.y;
    // A bent internode brings reclining shoots up off their runners.
    V3 joint = foot.lerp(neck, 0.23) + radial(a + 0.77) * (p.spread * (nodes.empty() ? 0.045 : 0.13) * vary());
    if (floating) joint.y *= 0.54;
    stem(foot, joint, girth * 1.4, girth * 1.16);
    stem(joint, neck, girth * 1.16, girth * 0.71);
    for (int j = 0; j < leaves; j++) {
      const double t = 0.08 + 0.77 * (j + 0.49 * random()) / leaves;
      const V3 node = joint.lerp(neck, t);
      const double scale = (1 - 0.61 * t) * vary();
      const V3 start = joint.lerp(neck, t - 0.08);
      stem(start, node, girth * 1.6, girth * 1.45);
      if (fog && !j) {
        const Colour stripe = Colour("#884665").lerp(stalk, fade);
        const Frame around((neck - joint).normalized());
        for (int k = 0; k < 5; k++) {
          const V3 d = around(2 * PI * k / 5);
          draw.tube(start + d * (girth * 1.55), node + d * (girth * 1.41), 0.00071, 0.0004, stripe, 3);
        }
      }
      const double angle = a + PI * j + 0.78 * random();
      const double lift = (reed ? 0.24 : 0.15) * scale * vary();
      const double bend = arch * scale * vary();
      const Colour colour = leaf * vary();
      blade(node, angle, p.spread * scale * (nodes.empty() ? 0.59 : 0.4), lift, bend, colour);
    }
    V3 axis = radial(a) * (lean * (floating ? 2.3 : 1.25)) + up;
    axis.x += wind;
    panicle(neck, axis.normalized(), length, a);
  }
}

}  // namespace

void drawUkPasture(const Recipe& p, const Row& s, Sink& sink, Random& random, bool is_picture) {
  if (!p.density) return;
  // Cards already apply short stature. Give projected culms a texel of width.
  Recipe scaled = p;
  if (!is_picture && p.variant == "short") scaled.height *= 0.58;
  const double line = is_picture ? 2.22 * s.number("spread") / p.resolution : 0;
  Pasture{p, s, random, Surfaces(sink, scaled), line}.patch();
}

}  // namespace treegen
