// Parsleys and their relatives with simple and compound umbels. Ported from plants/countries/uk-parsley.js.
#include "plants/flowers.hpp"

#include "plants/directions.hpp"
#include "plants/surfaces.hpp"
#include "table.hpp"

namespace treegen {
namespace {

using std::abs, std::cos, std::max, std::min, std::sin, std::sqrt;

constexpr double circle = 2 * PI;

// Project a ray onto the plane of the flower before spreading petals around it.
V3 projected(const V3& dir, const V3& normal) {
  return (dir - normal * (normal.dot(dir) / normal.lengthSq())).normalized();
}

struct Parsley {
  const Recipe& p;
  const Row& s;
  Surfaces draw;
  Random& random;
  double line;

  const Frame radial{up};
  const bool lace = p.species == "Orlaya grandiflora";
  const bool lovage = p.species == "Lovage";
  const bool pignut = p.species == "Pignut";
  const bool angelica = p.species == "Wild Angelica";
  const bool cow = p.species == "Cow Parsley";
  const bool sanicle = p.species == "Sanicle";
  const bool hogweed = p.species == "Common Hogweed";
  const bool astrantia = s.is("form", "bract");
  const bool wax = p.species == "Thorow-Wax 'Griffithii'";
  const bool pepper = p.species == "Pepper-Saxifrage";
  const bool chervil = p.species == "Rough Chervil";
  const bool hedge = p.species == "Upright Hedge-Parsley";
  const bool palmate = sanicle || astrantia, stout = lovage || angelica || hogweed;
  const bool buds = p.variant == "buds" || p.variant == "young";
  const bool fruit = p.variant == "dry" || p.variant == "ripe";
  const double fade = p.variant == "dry" ? 0.94 : p.variant == "faded" ? 0.48 : fruit ? 0.25 : 0;
  const Colour leaf = Colour(p.leaf).lerp(Colour("#ad9050"), fade);
  const Colour tips = Colour(p.tips).lerp(Colour("#e7cd9e"), fade);
  const Colour core = Colour(s.text("core")).lerp(Colour("#885832"), fade);
  const Colour stalk = leaf.lerp(Colour("#c6da86"), 0.29);
  const Colour purple = Colour("#80394e").lerp(stalk, fade);
  const Colour stem_colour = angelica ? purple : chervil ? stalk.lerp(purple, 0.41) : stalk;
  const double blade_length = s.number("bladeLength"), blade_width = s.number("bladeWidth");
  const double head_size = s.number("size");
  const int leaf_rows = (stout && !lovage) || palmate ? 14 : 8;
  const double serration = lace || pignut ? 0 : cow || chervil ? 0.46 : lovage ? 0.33 : pepper ? 0.04 : 0.17;

  double vary(double range = 0.55) { return 1 + (random() - 0.5) * p.variation * range; }

  V3 at(const V3& base, double angle, double reach, double rise) const {
    return base + radial(angle) * reach + up * rise;
  }

  void leaflet(const V3& base, double angle, double length, double rise, double width, const Colour& colour) {
    const double torsion = (random() - 0.5) * 1.52;
    draw.blade(base, up, radial(angle), length, max(width, 0.38 * line), rise, length * 0.153, colour,
               {.serration = serration,
                .shape = palmate ? 0.49 : lovage ? 1.04 : 0.71,
                .flare = palmate || lovage ? 0.13 : -0.46,
                .ripple = stout ? 0.067 : 0.03,
                .rows = leaf_rows,
                .cols = stout || palmate ? 4 : 2,
                .torsion = torsion});
  }

  // The pinnae on the triangular lower leaves divide again. Upper leaves lose
  // a rank and narrow to a few linear segments in pignut and Silaum.
  void pinnate(const V3& base, double a, double length, double rise, int rank) {
    const V3 end = at(base, a, length * 0.61, rise);
    draw.tube(base, end, max(0.37 * line, length * 0.012), length * 0.004, stalk, 4);
    const int pairs = angelica && rank == 1 ? 1 : stout || hedge ? 2 : 3;
    for (int j = 0; j <= pairs; ++j) {
      const double t = double(j) / pairs;
      const V3 joint = end.lerp(base, 0.56 * t);
      // A single terminal leaflet, then paired ones down the rachis.
      const int sides = j ? 1 : 0;
      for (int side = -sides; side <= sides; side += 2) {
        const double angle = a + side * (0.68 + t * 0.59) * vary();
        const double size = length * (hedge ? 0.52 - 0.15 * t : 0.43 + 0.095 * t);
        const double lift = size * (0.64 * random() - 0.53 + 0.28 * rise / length);
        if (rank > 1) {
          pinnate(joint, angle, size, lift, rank - 1);
          continue;
        }
        const double width = min(blade_width, size * (pignut || pepper || lace ? 0.123 : stout ? 0.44 : 0.29));
        const Colour shade = leaf * vary();
        leaflet(joint, angle, size, lift, width, shade);
        if (hogweed || (lovage && !side)) {
          // Start the lobes on an actual row of the arched midrib.
          const double u = rounded(leaf_rows * 0.21) / leaf_rows;
          const V3 fork = at(joint, angle, size * u, lift * u + 0.153 * size * 4 * u * (1 - u));
          for (int sign : {-1, 1})
            leaflet(fork, angle + sign * 0.83, size * 0.61, lift * 0.54, width * 0.61, shade);
        }
      }
    }
  }

  void foliage(const V3& base, double a, double length, bool high) {
    const double lift = length * (0.35 + random() * 0.43 + (high ? 0.18 : 0));
    if (wax) {
      // One continuous perfoliate blade extends behind the stem.
      const V3 start = at(base, a, -0.25 * length, -0.185 * lift + 0.0525 * length);
      const Colour shade = leaf * vary();
      const double torsion = random() - 0.5;
      draw.blade(start, up, radial(a), length, length * blade_width / blade_length, 0.74 * lift, -0.07 * length,
                 shade, {.shape = 0.53, .fold = 0.32, .flare = -0.58, .rows = 12, .cols = 6, .torsion = torsion});
    } else if (palmate) {
      const V3 joint = at(base, a, length * 0.51, lift);
      draw.tube(base, joint, max(0.0025, line * 0.66), max(0.0015, line * 0.48), stalk, 4);
      const int lobes = high ? 1 : 2;
      for (int i = -lobes; i <= lobes; ++i) {
        const double size = length * (0.52 - 0.065 * abs(i));
        const double rise = size * (0.36 * random() - 0.57);
        const Colour shade = leaf * vary();
        leaflet(joint, a + i * 0.86, size, rise, min(blade_width, size * 0.61), shade);
      }
    } else {
      const int rank = high || hogweed || lovage || (angelica && base.y > 0.22) ? 1 : 2;
      pinnate(base, a, length, lift, rank);
    }
  }

  // The outermost flower of a peripheral umbellet can carry enlarged, deeply
  // notched petals. Its outward axis is the direction of the ray.
  void floret(const V3& point, const V3& axis, const V3& outward, double r, bool rim, bool closed) {
    if (fruit || closed) {
      const bool narrow = cow || chervil;
      const double size = r * (narrow ? 0.41 : 0.73);
      const Colour colour = closed ? stalk : core;
      draw.bead(point, axis, size, narrow && fruit ? r * 1.64 : r * 0.83, colour, 7, 4, "ribbed");
      if (fruit && hogweed)
        draw.blade(point - axis * r, outward, axis, 2 * r, r, 0, 0, colour,
                   {.shape = 0.56, .fold = 0.08, .rows = 7, .cols = 4});
      if (fruit && (sanicle || hedge || lace)) {
        const Frame around(axis);
        for (int j = 0; j < 8; ++j) {
          const V3 barb = point + around(j * turn) * (r * 1.13) + axis * (r * (j / 5.0 - 0.52));
          draw.tube(point, barb, r * 0.19, r * 0.017, colour, 3);
        }
      }
      return;
    }
    draw.bead(point, axis, 0.34 * r, 0.32 * r, core, 5, 2);
    for (int i = -2; i <= 2; ++i) {
      const V3 dir = outward.turned(axis, circle * i / 5);
      if (rim && i == 0) {
        // Separate, slightly cupped lobes leave a real cleft in the rim.
        const double size = r * (lace ? 3.88 : 1.94);
        for (int sign : {-1, 1}) {
          const V3 lobe = dir.turned(axis, sign * 0.235);
          draw.blade(point, axis, lobe, size, 0.262 * size, 0.26 * size, -0.07 * size, tips,
                     {.panel = 1, .shape = 0.43, .flare = 1.24, .ripple = 0.088, .rows = 7, .cols = 4});
        }
      } else {
        draw.blade(point, axis, dir, r, 0.432 * r, r * (lovage ? 0.58 : 0.23), -0.09 * r, wax ? core : tips,
                   {.panel = 1, .shape = 0.48, .flare = 1.04, .rows = 4, .cols = 2});
      }
    }
    if (astrantia || angelica) {
      const V3 anther = point + axis * (r * (astrantia ? 1.86 : 0.85)) + outward * (0.43 * r);
      draw.tube(point, anther, 0.095 * r, 0.068 * r, tips, 3);
      draw.bead(anther, axis, r * 0.21, r * 0.155, core, 4, 2);
    }
  }

  void bracts(const V3& base, const V3& axis, double r, double phase) {
    const Frame around(axis);
    const int n = wax ? 5 : int(s.number("count"));
    const Colour paper = wax ? tips : tips.lerp(Colour("#fffef5"), 0.77);
    BladeStyle style{.shape = 0.81, .fold = 0.36, .ripple = 0.058, .rows = 9, .cols = 4};
    if (!wax) style.tip_colour = paper.lerp(stalk, 0.7);
    for (int j = 0; j < n; ++j) {
      const double angle = phase + circle * j / n;
      const double size = r * (1 + 0.084 * sin(j * turn + phase));
      draw.blade(base, axis, around(angle), size * (buds ? 0.33 : 1), size * (wax ? 0.43 : 0.17),
                 size * (buds ? 0.83 : 0.23 + 0.19 * (j % 2)), -0.12 * size, buds ? stalk : paper, style);
    }
  }

  void umbellet(const V3& joint, const V3& normal, const V3& outward, double r, double angle, bool outer) {
    const int flowers = astrantia ? 36 : sanicle || angelica ? 12 : 8;
    const double radius = r * (astrantia ? 0.54 : wax || sanicle ? 0.18 : angelica ? 0.193 : 0.23);
    for (int k = 0; k < flowers; ++k) {
      const bool rim = (lace || hogweed) && outer && k > 0;
      const double b = rim ? circle * (k - 1) / (flowers - 1) : k * turn + angle;
      const double f = rim ? 0.89 : sqrt((k + 0.26) / flowers);
      const V3 dir = outward.turned(normal, b);
      const V3 point = joint + dir * (radius * f * (buds ? 0.55 : 1)) +
                       normal * (radius * (1.24 - (sanicle ? 1.58 : 0.59) * f * f));
      const double size = max(0.65 * line, radius * (astrantia ? 0.172 : 0.401) * vary());
      draw.tube(joint, point, size * 0.17, size * 0.11, astrantia ? tips : stalk, 3);
      const V3 tilt = (normal + dir * (f * (sanicle ? 2 : rim ? 0.26 : 0.53))).normalized();
      const V3 facing = projected(dir, tilt);
      floret(point, tilt, facing, size, rim && cos(b) > 0.5, buds || (!fruit && k == 0));
    }
  }

  void head(const V3& base, double a, double r) {
    const V3 axis = (radial(a) * (0.21 * vary()) + up).normalized();
    const Frame around(axis);
    const int rays = astrantia ? 1 : int(rounded(s.number("count") * sqrt(r / head_size)));
    const int outer = int(std::ceil(rays * 0.64));
    const double dome = angelica || lovage ? 0.55 : hogweed || lace ? 0.11 : 0.27;
    for (int j = 0; j < rays; ++j) {
      const double angle = a + (j < outer ? circle * j / outer : turn * j);
      const double t = j < outer ? 1 : 0.54 * sqrt((j - outer + 0.3) / (rays - outer));
      const V3 dir = around(angle);
      const double reach = r * t * (buds ? 0.39 : wax || lace ? 0.67 : 0.82) * vary(0.31);
      V3 joint = base;
      if (!astrantia) {
        joint += dir * reach;
        joint += axis * (r * (0.81 - dome * t * t) * vary(0.28));
        draw.tube(base, joint, max(line * 0.46, r * 0.021), max(line * 0.31, r * 0.011), stalk, 4);
        if (hedge || lace || lovage)
          draw.blade(base, axis, dir, r * 0.52, r * 0.043, -r * 0.21, 0.002, leaf, {.rows = 4, .cols = 2});
      }
      const V3 normal = (axis + dir * (astrantia ? 0 : dome * t)).normalized();
      if (wax || astrantia) bracts(joint, normal, wax ? 0.46 * r : r, angle);
      umbellet(joint, normal, projected(dir, normal), r, angle, j < outer);
    }
  }

  void grow() {
    const double density = p.density * (p.variant == "sparse" ? 0.5 : p.variant == "peak" ? 1.4 : 1);
    const int count = density ? max(1, int(rounded(s.number("stems") * density))) : 0;
    const double girth = stout ? 0.0072 : pignut || hedge ? 0.0029 : 0.0042;
    const int branches = pignut ? 1 : palmate || hedge ? 2 : lace || cow ? 4 : 3;
    const double phase = random() * circle;
    const double drift = p.variant == "windswept" ? 0.19 * p.spread : 0;
    const auto radius = [&](double t) { return max(line, girth * (1 - 0.67 * t)); };
    for (int i = 0; i < count; ++i) {
      const double a = phase + turn * i + random() * 0.31;
      const double h = s.number("stature") * (i ? 0.67 + random() * 0.29 : 1);
      const double reach = p.spread * sqrt((i + 0.18) / count) * (stout ? 0.37 : 0.52);
      const double bow = (random() - 0.5) * 0.12;
      const auto stem = [&](double t) {
        const V3 bend = radial(a + PI / 2) * (bow * sin(t * PI));
        V3 joint = at(bend, a, reach * (0.18 + 0.82 * t), h * t);
        joint.x += p.lean * h * t + drift * t * t;
        return joint;
      };
      const V3 first = stem(0.04);
      draw.tube(stem(0), first, radius(0), radius(0.04), stem_colour, 6);
      if (palmate || stout || chervil) foliage(first, a - turn, blade_length * 0.86, false);
      for (int j = 0; j < 10; ++j) {
        const double t = j == 0 ? 0.04 : j / 10.0, next = (j + 1) / 10.0;
        const V3 joint = stem(t);
        const double angle = a + turn * j;
        draw.tube(joint, stem(next), radius(t), radius(next), stem_colour, stout ? 8 : 5);
        if (chervil && j) {
          draw.bead(joint, up, radius(t) * 1.48, 0.012, purple, 6, 4);
          for (int m = 1; m <= 5; ++m) {
            const V3 spot = at(stem(t - m * 0.016), angle + m * turn, radius(t), 0);
            draw.bead(spot, up, 0.0012, 0.0026, purple, 4, 2);
          }
        }
        if (j < 8 && (!palmate || j < 2 || j == 6)) {
          const double length = blade_length * (1 - t * (wax ? 0.59 : 0.92)) * vary(0.35);
          if ((angelica || hogweed) && j >= 2)
            draw.bead(at(joint, angle, 0.008, 0.016), up, 0.012, 0.029, stalk, 8, 5, "cone");
          foliage(joint, angle, length, j >= (pignut || pepper ? 3 : 5));
        }
        if (j < 8 - branches || j >= 8) continue;
        const double height = h * (1 - t) * (chervil ? 0.92 + random() * 0.14 : 0.54 + random() * 0.36);
        const double offset = p.spread * 0.21 * vary();
        const V3 elbow = at(joint, angle, offset, height * 0.39);
        const double extension = p.spread * 0.104 * vary();
        V3 tip = at(elbow, angle + 0.17, extension, height * 0.61);
        tip.x += drift * (1 - t) * 0.6;
        draw.tube(joint, elbow, radius(t) * 0.88, radius(0.8) * 0.81, stem_colour, 5);
        draw.tube(elbow, tip, radius(0.8) * 0.81, radius(1) * 0.74, stalk, 5);
        if (!palmate) foliage(elbow, angle, blade_length * 0.38, true);
        const double size = head_size * 0.754 * vary(0.29);
        head(tip, angle, size);
      }
      head(stem(1), a, head_size);
    }
  }
};

}  // namespace

void drawUkParsley(const Recipe& p, const Row& s, Sink& sink, Random& random, bool is_picture) {
  // Balanced cards and distant views of closeups both need projected rays.
  const double line = is_picture ? 2.32 * s.number("spread") / p.resolution : 0;
  Parsley{p, s, Surfaces(sink, p), random, line}.grow();
}

}  // namespace treegen
