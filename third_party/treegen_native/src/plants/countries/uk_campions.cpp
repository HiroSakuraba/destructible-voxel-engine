// Campions, stitchwort, mallows and bellflowers. Ported from plants/countries/uk-campions.js.
#include "plants/flowers.hpp"

#include "plants/directions.hpp"
#include "plants/surfaces.hpp"
#include "table.hpp"

namespace treegen {
namespace {

using std::abs, std::cos, std::max, std::pow, std::sin, std::sqrt;

struct Campions {
  const Recipe& p;
  const Row& s;
  Surfaces draw;
  Random& random;
  double line;  // Minimum radius to keep narrow pedicels connected on small atlas panels.

  const Frame radial{up};
  const std::string_view form = s.text("form");
  const bool marsh = form == "marsh", mallow = marsh || form == "mallow";
  const bool nettle = form == "nettle", cluster = form == "cluster", bell = nettle || cluster;
  const bool alba = form == "alba", bladder = form == "bladder", stitchwort = form == "stitchwort";
  const bool opposite = !mallow && !bell;
  const int lobes = int(s.number("count"));
  const double size = s.number("size");
  const bool buds = p.variant == "buds" || p.variant == "young";
  const bool dry = p.variant == "dry" || p.variant == "ripe";
  const double fade = dry ? 0.92 : p.variant == "faded" ? 0.48 : 0;
  const Colour leaf = Colour(p.leaf).lerp(Colour("#b99b5c"), fade);
  const Colour tips = Colour(p.tips).lerp(Colour("#ebc59e"), fade);
  const Colour core = Colour(s.text("core")).lerp(Colour("#845b31"), fade);
  const Colour stem = leaf.lerp(Colour("#c6c88c"), 0.28);

  double vary(double range = 0.5) { return 1 + (random() - 0.5) * p.variation * range; }

  void stalk(const V3& a, const V3& b, double radius, double end) {
    draw.tube(a, b, max(radius, line), max(end, line), stem, 5);
  }

  void stalk(const V3& a, const V3& b, double radius) { stalk(a, b, radius, radius * 0.72); }

  struct Sample {
    V3 position;
    Colour colour;
  };

  // Custom contours use slightly different insets on the opaque leaf and petal panels.
  // Stitch adjacent rows as they arrive so both are still in the rolling atlas buffer.
  void sheet(int rows, int cols, int panel, const auto& sample) {
    Sink& sink = draw.sink();
    for (int j = 0; j <= rows; ++j) {
      const double t = double(j) / rows;
      for (int i = 0; i <= cols; ++i) {
        const double u = double(i) / cols;
        const auto [position, colour] = sample(u, t, i, j);
        sink.vertex(position * p.height, up, 0.514 + 0.25 * panel + 0.222 * u, 0.514 + 0.222 * t, colour);
        if (i && j) draw.stitch(sink.count - 1, uint32_t(cols));
      }
    }
  }

  void foliage(const V3& base, double angle, double scale, double rise) {
    const V3 dir = radial(angle);
    const double length = s.number("bladeLength") * scale, width = s.number("bladeWidth") * scale;
    const Colour colour = leaf * vary(0.86);
    const double petiole = length * (mallow ? 0.72 : bell ? 0.39 * scale : 0);
    const V3 root = base + dir * petiole + up * (petiole * 0.52);
    if (petiole) stalk(base, root, 0.0017);
    if (mallow || (nettle && scale > 0.55)) {
      const V3 side = dir.cross(up);
      const double tilt = random() - 0.5;
      // Radiating nerves, a basal sinus and a toothed margin. Marsh mallow has
      // shallower lobes and a more pronounced central point.
      sheet(5, 56, 0, [&](double u, double t, int i, int) {
        const double a = (u - 0.5) * (nettle ? 4.9 : 5.52);
        const double vein = cos(a * (marsh ? 6 : 8));
        const double scallop = nettle ? 0.07 * cos(14 * a) : (marsh ? 0.14 : 0.28) * square((1 - vein) * 0.5);
        const double radius = (0.004 + t) * (1 - scallop - (i % 2) * (nettle ? 0.145 : 0.054));
        const double x = sin(a) * radius;
        const double y = radius * (cos(a) + (nettle ? 0.59 : 0.27) * x * x) *
                         (1 - 0.66 * pow(u, 8) - 0.66 * pow(1 - u, 8));
        V3 pos = root + dir * (length * y) + side * (width * x);
        pos.y += length * (rise * y + 0.19 * sin(PI * t) + 0.045 * t * vein + 1.04 * x * tilt);
        return Sample{pos, colour * (0.78 + 0.3 * t + 0.15 * vein)};
      });
    } else {
      const double torsion = (random() - 0.5) * 1.38;
      draw.blade(root, up, dir, length, width, length * rise, length * 0.17, colour,
                 {.serration = nettle ? 0.16 : cluster ? 0.073 : 0,
                  .shape = stitchwort ? 0.84 : 0.64,
                  .fold = stitchwort ? 0.55 : 0.21,
                  .flare = alba ? 0.65 : -0.59,
                  .ripple = stitchwort ? 0 : 0.073,
                  .rows = bell ? 16 : 9,
                  .torsion = torsion});
    }
  }

  // Five fused lobes with a pale rib and a projecting trifid stigma.
  void corolla(const V3& base, const V3& axis, const Frame& around, double r, const Colour& colour) {
    sheet(7, 40, 1, [&](double u, double t, int, int) {
      const double a = u * 2 * PI;
      const double lobe = 0.5 + 0.5 * cos(lobes * a);
      const double height = t * (1 - 0.38 * (1 - lobe) * pow(t, 3) + 0.04 * sin(3 * a) * t);
      const double width = 0.081 + (nettle ? 0.31 : 0.25) * sqrt(t) + (nettle ? 0.265 : 0.17) * lobe * pow(t, 4);
      const V3 pos = base + axis * (r * height) + around(a) * (r * width * (1 - 0.06 * cos(10 * a)));
      return Sample{pos, colour * (0.53 + 0.5 * t + 0.28 * pow(lobe, 8))};
    });
    const V3 end = base + axis * (r * 0.85);
    draw.tube(base, end, r * 0.042, r * 0.023, core, 5);
    for (int i = 0; i < 3; ++i) {
      const V3 tip = end + axis * (0.11 * r) + around(i * 2 * PI / 3) * (0.074 * r);
      draw.tube(end, tip, 0.022 * r, 0.014 * r, core, 4);
    }
  }

  V3 calyx(const V3& base, const V3& axis, const Frame& around, double r) {
    const double length = r * (bladder ? 1.55 : alba ? 0.81 : 1.03);
    const Colour colour = bladder ? stem.lerp(Colour("#eee6c4"), 0.53) : stem;
    const Colour rib = bladder ? Colour("#8b6652") : leaf * 0.46;
    sheet(8, bladder ? 60 : 30, 0, [&](double u, double t, int i, int j) {
      const double a = u * 2 * PI;
      const bool nerve = i % 3 == 0;
      const double belly = pow(sin(PI * t), 0.72);
      const double width = 0.093 + 0.132 * t + belly * (bladder ? 0.413 : alba ? 0.12 : 0.182);
      const double cross_vein = bladder && j % 2 ? 0.035 * sin(10 * a) : 0;
      V3 pos = base + axis * (length * (t + cross_vein + (j == 8 ? 0.09 * cos(5 * a) : 0)));
      pos += around(a) * (r * width * (nerve ? 1.046 : 1));
      return Sample{pos, colour.lerp(rib, nerve ? 0.72 : cross_vein ? 0.23 : 0)};
    });
    return base + axis * length;
  }

  void petals(const V3& base, const V3& axis, const Frame& around, double r, const Colour& colour, double phase) {
    const double depth = alba ? 0 : marsh ? 0.046 : mallow ? 0.158 : bladder ? 0.69 : stitchwort ? 0.51 : 0.42;
    const double half = alba ? 0.55 : mallow ? 0.5 : bladder ? 0.247 : stitchwort ? 0.314 : 0.36;
    const double lift = mallow ? 0.6 : bladder ? -0.22 : 0.19;
    for (int i = 0; i < lobes; ++i) {
      const double a = phase + i * 2 * PI / lobes;
      const V3 dir = around(a), side = around(a + PI / 2);
      const double length = r * (1 + 0.053 * sin(3 * a));
      sheet(6, mallow ? 16 : 12, 1, [&](double u, double t, int k, int) {
        const double x = 2 * u - 1;
        const double edge = 1 - 0.28 * pow(x, 4) - depth * pow(1 - abs(x), 4);
        const double span = half * (0.043 + pow(t, 0.84) * (1.48 - 0.48 * pow(t, 4)));
        V3 pos = base + dir * (length * (0.07 + t * edge)) + side * (length * x * span);
        pos += axis * (length * t * (lift + 0.135 * x * x + 0.052 * sin(x * 11 + a) - 0.16 * pow(t, 3)));
        Colour shade = colour * (0.61 + 0.41 * t + 0.073 * cos(x * 13));
        if (mallow) shade = shade.lerp(core, (1 - t * 0.43) * (k % 4 ? 0.064 : marsh ? 0.25 : 0.98));
        return Sample{pos, shade};
      });
      if (alba || form == "white")
        draw.blade(base, axis, dir, 0.23 * r, 0.079 * r, 0.26 * r, 0.046 * r, tips,
                   {.panel = 1, .rows = 4, .cols = 2});
    }
    const V3 centre = base + axis * (r * (mallow ? 0.5 : 0.07));
    if (mallow) draw.tube(base, centre, 0.116 * r, 0.087 * r, colour);
    draw.bead(centre, axis, r * 0.126, r * (mallow ? 0.16 : 0.09), stitchwort || bladder ? stem : core, 9, 4);
    if (mallow || stitchwort || bladder) {
      for (int j = 0; j < (mallow ? 15 : 10); ++j) {
        const V3 end = centre + around(j * turn) * (r * (mallow ? 0.14 : 0.23)) +
                       axis * (r * ((j % 3) * 0.068 + (bladder ? 0.61 : 0.063)));
        draw.tube(centre, end, 0.016 * r, 0.011 * r, tips, 3);
        draw.bead(end, axis, 0.043 * r, 0.032 * r, core, 5, 3);
      }
    }
  }

  void bloom(const V3& base, double angle, double rise, bool closed = false) {
    const V3 axis = (radial(angle) + up * rise).normalized();
    const Frame around(axis);
    const double r = max(size, 1.62 * line) * vary(0.31);
    const Colour colour = tips * vary(opposite ? 0.21 : 0.5);
    V3 mouth = base;
    if (opposite && !stitchwort) {
      mouth = calyx(base, axis, around, r);
    } else {
      draw.bead(base + axis * (-0.075 * r), axis, 0.149 * r, 0.119 * r, leaf, 8, 4);
      for (int i = 0; i < lobes; ++i)
        draw.blade(base, axis, around(i * 2 * PI / lobes), r * (bell ? 0.32 : 0.49), r * (bell ? 0.078 : 0.145),
                   r * (bell ? 0.31 : mallow ? -0.058 : 0.052), -0.077 * r, leaf, {.rows = 4, .cols = 2});
    }
    if (dry || buds || closed) {
      const double width = r * (mallow ? 0.46 : 0.214);
      const double height = r * (dry ? 0.19 : bell ? 0.43 : 0.32);
      const Colour bud = dry || buds ? stem : colour.lerp(stem, 0.49);
      draw.bead(mouth + axis * (height * 0.63), axis, width, height, bud, dry && mallow ? 24 : 10, 5, "ribbed");
    } else if (bell) {
      corolla(base, axis, around, r, colour);
    } else {
      petals(mouth, axis, around, r, colour, angle);
    }
  }

  // Lateral flowers sit in leaf axils. C. glomerata packs the highest bells into
  // one terminal head, with shorter groups a few nodes below.
  void spray(const V3& base, double angle, int number, bool terminal) {
    for (int k = 0; k < number; ++k) {
      const double a = angle + (terminal ? k * turn : (k % 2 ? 1 : -1) * 0.49 * k);
      const double reach = cluster ? 0.009 * sqrt(k + 0.2) : size * (nettle ? 0.89 : marsh ? 1.68 : 2.02);
      V3 end = base + radial(a) * (reach * vary());
      end.y += reach * (0.46 + random() * 0.52);
      if (cluster) end.y = base.y + 0.021 * vary() - k * 0.0019;
      stalk(base, end, 0.0017);
      const double rise = cluster ? 4.7 * vary() / (1 + k * 0.48) : (nettle ? -0.34 : 0.06) + random() * 1.49;
      bloom(end, a, rise, k > 0 && (cluster ? k % 5 == 0 : k == number - 1));
    }
  }

  void cyme(const V3& base, double angle, const V3& top) {
    for (int side : {-1, 1}) {
      const double a = angle + side * 1.52 * vary();
      const V3 start = base + radial(a) * (p.spread * 0.173 * vary());
      const double fraction = 0.36 + random() * 0.26;
      const V3 fork = start.lerp(top + radial(a) * (p.spread * 0.19), fraction);
      stalk(base, fork, 0.0024);
      for (int sign : {-1, 1}) {
        const double b = a + sign * 1.03;
        foliage(fork, b, 0.26, 0.54);
        V3 end = fork + radial(b) * (p.spread * 0.147 * vary());
        end.y += (top.y - fork.y) * (0.44 + random() * 0.65);
        stalk(fork, end, 0.0015);
        const double rise = bladder ? -0.67 * random() : 0.05 + random() * 1.26;
        bloom(end, b, rise, sign == 1 && side == 1);
      }
    }
  }

  void grow() {
    const double density = p.density * (p.variant == "sparse" ? 0.5 : p.variant == "peak" ? 1.4 : 1);
    const int count = density ? max(1, int(rounded(density * s.number("stems")))) : 0;
    const double phase = 2 * PI * random();
    const double drift = p.variant == "windswept" ? 0.19 * p.spread : 0;
    const int nodes = mallow ? 13 : bell ? 10 : 8;
    const auto girth = [&](double t) { return (stitchwort ? 0.0024 : 0.0043) * (1 - 0.59 * t); };
    for (int i = 0; i < count; ++i) {
      const double a = phase + turn * i + random() * 0.38;
      const double height = s.number("stature") * (i ? 0.66 + 0.32 * random() : 1);
      const double spread = p.spread * sqrt((i + 0.13) / count);
      const double bend = (random() - 0.5) * (stitchwort ? 0.166 : 0.073);
      const auto stemAt = [&](double t) {
        V3 point = radial(a) * (spread * (0.08 + (opposite ? 0.43 : 0.55) * t + 0.11 * sin(PI * t)));
        point += radial(a + PI / 2) * (bend * sin(PI * t));
        point.y = t * height;
        point.x += p.lean * point.y + drift * t * t;
        return point;
      };
      const V3 top = stemAt(1);
      if (alba) {
        for (int j = 0; j < 5; ++j) {
          const double scale = vary();
          const double rise = 0.23 + random() * 0.57;
          foliage(stemAt(0.031), a + j * turn, scale, rise);
        }
      }
      double t = 0;
      for (int j = 0; j < nodes; ++j) {
        const double next = j == nodes - 1 ? 1 : (j + 0.73 + random() * 0.54) / nodes;
        const V3 joint = stemAt(next);
        stalk(stemAt(t), joint, girth(t), girth(next));
        t = next;
        const double angle = a + j * (opposite ? PI / 2 : turn) + random() * 0.46;
        if (opposite && j == nodes - 1) break;
        const double scale = (1 - next * (bell ? 0.83 : 0.71)) * vary(0.34);
        const double rise = -0.14 + next * 0.49 + random() * 0.75;
        foliage(joint, angle, scale, rise);
        if (opposite) {
          foliage(joint, angle + PI, scale, rise);
          if (j == nodes - 3) cyme(joint, angle + PI / 2, top);
        } else if (cluster) {
          if (j == nodes - 1) {
            for (int k = 1; k < 5; ++k) foliage(joint, angle + k * turn, 0.235, 1.08);
            spray(joint, angle, 9, true);
          } else if (j == nodes - 3 || j == nodes - 4) {
            spray(joint, angle, 3, false);
          }
        } else if (next > 0.53) {
          const int number = nettle ? (j == nodes - 1 || j == nodes - 3 ? 2 : 1) : 2 + int(rounded(random()));
          spray(joint, angle, number, j == nodes - 1);
        } else if (form == "mallow" && j == 4) {
          V3 shoot = joint + radial(angle) * (0.094 * vary());
          shoot.y += 0.23 * vary();
          const V3 fork = joint.lerp(shoot, 0.48) + radial(angle) * 0.027;
          stalk(joint, fork, 0.0028);
          stalk(fork, shoot, 0.0021);
          foliage(fork, angle + turn, 0.58, 0.45);
          foliage(shoot, angle, 0.43, 0.35);
          spray(shoot, angle, 3, true);
        }
      }
      if (opposite) bloom(top, a, bladder ? 0.12 : 1.56);
    }
  }
};

}  // namespace

void drawUkCampions(const Recipe& p, const Row& s, Sink& sink, Random& random, bool is_picture) {
  Campions{p, s, Surfaces(sink, p), random, is_picture ? 1.52 / p.resolution : 0}.grow();
}

}  // namespace treegen
