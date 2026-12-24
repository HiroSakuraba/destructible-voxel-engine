// UK daisies and their relatives, from plants/countries/uk-composites.js.
#include "plants/directions.hpp"
#include "plants/flowers.hpp"
#include "plants/surfaces.hpp"
#include "table.hpp"

namespace treegen {
namespace {

using std::cos, std::max, std::min, std::pow, std::sin, std::sqrt;

struct Form {
  std::string_view name;
  int layers;  // whorls of rays
  double disc, relief, width;  // disc radius and relief, ray half-width, all as shares of head radius
  int nodes, branches;
};

constexpr Form forms[] = {
    {"calendula", 2, 0.29, 0.13, 0.116, 12, 3},
    {"chamomile", 1, 0.39, 0.38, 0.142, 10, 0},
    {"fleabane", 2, 0.48, 0.19, 0.042, 13, 3},
    {"coltsfoot", 2, 0.36, 0.16, 0.033, 13, 0},
    {"bellis", 2, 0.37, 0.19, 0.079, 9, 0},
    {"doellingeria", 1, 0.32, 0.2, 0.135, 24, 6},
    {"helenium", 1, 0.35, 0.35, 0.188, 16, 3},
    {"spartan", 5, 0.18, 0.21, 0.102, 12, 3},
    {"strawflower", 4, 0.37, 0.14, 0.145, 15, 2},
    {"zinnia", 2, 0.29, 0.18, 0.236, 9, 2},
};

struct Head {
  V3 centre, axis;
  double radius, phase;
  Frame around{axis};
};

struct Composite {
  const Recipe& p;
  const Row& s;
  Random& random;
  Surfaces draw;
  double stroke;

  const Frame radial{up};
  const Form& form = *std::ranges::find(forms, s.text("form"), &Form::name);
  const bool daisy = form.name == "bellis", colt = form.name == "coltsfoot";
  const bool chamomile = form.name == "chamomile", aster = form.name == "doellingeria";
  const bool mum = form.name == "spartan", straw = form.name == "strawflower";
  const bool zinnia = form.name == "zinnia", helenium = form.name == "helenium";
  const bool fleabane = form.name == "fleabane", calendula = form.name == "calendula";
  const bool dry = p.variant == "dry", buds = p.variant == "buds" || p.variant == "young";
  const double fade = dry ? 0.89 : p.variant == "faded" ? 0.49 : 0;
  const Colour leaf = Colour(p.leaf).lerp(Colour("#b49150"), fade);
  const Colour stalk = leaf.lerp(Colour(colt ? "#d7c7b2" : "#cdd783"), colt ? 0.72 : 0.24);
  const Colour tips = Colour(p.tips).lerp(Colour("#edbf91"), fade);
  const Colour core = Colour(s.text("core")).lerp(Colour("#7e5026"), fade);
  const Colour gold = Colour("#ffce27").lerp(Colour("#cc9053"), fade);
  const Colour scale = Colour("#a33c39").lerp(leaf, 0.17);
  const double blade_length = s.number("bladeLength"), blade_width = s.number("bladeWidth");
  const double size = s.number("size");
  const int ray_count = int(s.number("count"));
  const double girth = daisy ? 0.01 : colt ? 0.023 : aster ? 0.0021 : chamomile ? 0.0057 : 0.0046;

  double vary(double range) { return 1 + (random() - 0.5) * range * p.variation; }
  double radius(double t) const { return max(stroke, girth * (1 - 0.51 * t)); }
  void paintedRay(const V3& base, const V3& axis, const V3& dir, double length, double width, double rise,
                  const Colour& colour, const Colour& rim, double phase);
  void florets(const Head& h);
  void rays(const Head& h);
  void head(const V3& base, double angle, double reach, bool lateral);
  void foliage(const V3& base, double angle, double factor, double incline);
  void hoof(const V3& base, double angle);
  void branch(const V3& base, double angle, double t, double height);
  void patch();
};

// Loft the ligule across its full width at the rim for rounded, scalloped or three-lobed ends.
// These rays use the petal panel, with colours painted from the base to the edge.
void Composite::paintedRay(const V3& base, const V3& axis, const V3& dir, double length, double width, double rise,
                           const Colour& colour, const Colour& rim, double phase) {
  const V3 across = dir.cross(axis);
  const int rows = helenium || zinnia ? 7 : 6;
  const int cols = helenium || zinnia ? 8 : 4;
  Sink& sink = draw.sink();
  for (int j = 0; j <= rows; j++) {
    const double t = double(j) / rows;
    const double span = width * (0.18 + 0.86 * sin(t * (zinnia ? 2.04 : 2.57)));
    for (int i = 0; i <= cols; i++) {
      const double x = 2.0 * i / cols - 1;
      const double wave = cos(3 * PI * x);
      const double edge = helenium ? 0.26 * wave - 0.36 * x * x : -0.59 * x * x - 0.08 * wave;
      const double arch = mum ? -0.29 : 0.18;
      const double fold = (mum ? 0.53 : 0.19) * x * x + 0.043 * wave + 0.18 * x * t * sin(phase);
      const V3 pos = base + dir * (length * t + width * edge * pow(t, 4)) + across * (span * x)
                     + axis * (rise * t + length * arch * t * (1 - t) + span * fold);
      double pigment = pow(t, 5);
      if (helenium) pigment = pow(0.5 + 0.5 * cos(i * 4.3 + phase), 3) * t + 0.26 * pow(t, 4);
      if (zinnia) pigment = max(0.0, (t - 0.73 + 0.055 * wave) * 6);
      const Colour shade = colour.lerp(rim, min(1.0, pigment)) * (0.63 + 0.49 * t - 0.05 * x * x);
      sink.vertex(pos * p.height, up, 0.764 + 0.222 * i / cols, 0.514 + 0.222 * t, shade);
      if (i && j) draw.stitch(sink.count - 1, uint32_t(cols));
    }
  }
}

void Composite::florets(const Head& h) {
  const double r = h.radius;
  const bool tuft = dry && (colt || aster || fleabane);
  const Colour colour = tuft ? Colour("#e6dbc3") : core;
  const double dome = tuft ? 0.44 : form.relief;
  draw.bead(h.centre, h.axis, form.disc * r, dome * r, colour, aster ? 8 : 14, 6, chamomile ? "cone" : "");
  // A ring of pollen advances inwards from the rim along a spiral of tubular florets.
  const int count = aster ? 13 : mum ? 26 : 68;
  const double unit = r * form.disc / sqrt(count);
  for (int j = 0; j < count; j++) {
    const double t = sqrt((j + 0.5) / count);
    const V3 dir = h.around(h.phase + j * turn);
    const V3 point = h.centre + dir * (form.disc * r * t) + h.axis * (r * dome * sqrt(1 - t * t));
    if (tuft) {
      draw.blade(point, h.axis, dir, 0.23 * r, unit * 0.48, r * (0.66 - 0.42 * t), 0.08 * r, colour,
                 {.shape = 0.28, .fold = 0, .rows = 3, .cols = 1});
    } else if (r > stroke * 6) {
      const bool ring = !dry && t > 0.71 && t < 0.91;
      const Colour shade = ring ? gold : core * (0.75 + 0.46 * t);
      draw.bead(point, h.axis, unit * 0.97, unit * (ring ? 1.44 : 0.89), shade, aster ? 4 : 5, aster ? 2 : 3);
    }
  }
  // The outer Calendula fruits curl in towards the spent disc.
  if (dry && calendula) {
    for (int j = 0; j < 12; j++) {
      const V3 dir = h.around(h.phase + j * PI / 6);
      V3 prev = h.centre + dir * (0.24 * r);
      for (int k = 1; k <= 5; k++) {
        const double arc = 0.72 * k;
        const V3 next = h.centre + dir * (r * (0.24 + 0.111 * sin(arc))) + h.axis * (r * 0.134 * (1 - cos(arc)));
        draw.tube(prev, next, 0.05 * r, (0.055 - 0.008 * k) * r, stalk, 5);
        prev = next;
      }
    }
  }
}

void Composite::rays(const Head& h) {
  const double r = h.radius;
  Colour colour = tips;
  const Colour rim = zinnia && h.phase > 4.8 ? Colour("#ffefb3") : gold;
  if (zinnia) colour = colour.lerp(Colour(h.phase < 3 ? "#78132c" : "#ffa813"), 0.69);
  if (calendula || helenium) colour = colour.lerp(gold, 0.82 * pow(h.phase / (2 * PI), 3));
  const Colour pink = Colour("#dc6084").lerp(tips, 0.45 + 0.5 * square(sin(h.phase)));
  for (int k = 0; k < form.layers; k++) {
    const double tier = double(k) / form.layers;
    const int count = ray_count - (mum ? 2 * k : 0);
    const double reach = r * (1 - form.disc * 0.68 - tier * (mum ? 0.93 : straw ? 0.47 : 0.19));
    const double lift = mum ? -0.11 + tier * 0.85 : straw ? -0.18 + tier * 0.7 : chamomile ? -0.26 : 0.02;
    for (int j = 0; j < count; j++) {
      const double wave = sin(h.phase + j * turn + k);
      const double a = h.phase + (j + k * 0.48 + wave * (aster ? 0.24 : 0.04)) * 2 * PI / count;
      const V3 dir = h.around(a);
      const V3 start = h.centre + dir * (r * form.disc * 0.68) + h.axis * (r * tier * 0.126);
      const double length = reach * (1 + wave * 0.079);
      const double rise = lift + wave * 0.093 - fade * 0.32;
      Colour tint = colour * (0.95 + 0.1 * wave);
      if (straw || colt || fleabane) {
        draw.blade(start, h.axis, dir, length, r * form.width * (1 - tier * 0.35), r * rise,
                   r * (straw ? -0.032 : 0.059), tint,
                   {.panel = 1, .shape = straw ? 0.84 : 0.17, .fold = straw ? 0.55 : 0.21,
                    .flare = straw ? -0.21 : 0.58, .ripple = 0.045, .rows = 7, .cols = straw ? 4 : 2,
                    .phase = a, .torsion = 0.31 * wave});
      } else {
        if (mum) tint = tint.lerp(core, square(tier));
        const Colour edge = helenium || zinnia ? rim : daisy && !k ? pink : tint;
        const double drop = helenium ? -0.36 : zinnia ? tier * 0.29 : 0;
        paintedRay(start, h.axis, dir, length, form.width * r * (1 - 0.36 * tier), (rise + drop) * r,
                   tint, edge, h.phase + j);
      }
    }
  }
}

void Composite::head(const V3& base, double angle, double reach, bool lateral) {
  const double phase = random() * 2 * PI;
  const double tilt = (0.32 + random() * 0.76) * (chamomile || colt ? 0.61 : 1);
  const V3 axis = (up + radial(angle) * tilt).normalized();
  const double r = max(reach * vary(0.24), stroke * (aster ? 4.1 : 3.25));
  const bool closed = buds || (!dry && lateral && phase < (aster ? 0.54 : 0.97));
  const Head h{base + axis * (r * 0.23), axis, r, phase};
  const Colour cup = colt ? scale : leaf;
  draw.bead(base + axis * (r * 0.1), axis, 0.32 * r, 0.19 * r, cup, 9, 4);
  const int bracts = aster ? 6 : 10;
  for (int j = 0; j < bracts; j++) {
    draw.blade(base, axis, h.around(phase + j * PI * 2 / bracts), r * (closed ? 0.27 : form.disc + 0.14),
               r * 0.125, r * (closed ? 0.59 : 0.21), -0.084 * r, cup,
               {.shape = 0.56, .fold = 0.46, .rows = 4, .cols = 2, .tip_colour = stalk});
  }
  if (closed) {
    draw.bead(h.centre, axis, 0.296 * r, 0.42 * r, cup.lerp(tips, straw ? 0.66 : 0.23), 10, 6, "ribbed");
    return;
  }
  florets(h);
  if (!dry || straw) rays(h);
}

void Composite::foliage(const V3& base, double angle, double factor, double incline) {
  const V3 dir = radial(angle);
  const double length = blade_length * factor * vary(0.34);
  const double half = max(blade_width * factor, stroke * (chamomile ? 0.38 : 1.92));
  const Colour shade = leaf * vary(0.54);
  if (chamomile) {
    const V3 tip = base + dir * (length * 0.88) + up * (length * incline);
    draw.tube(base, tip, 0.0025, 0.0011, shade, 3);
    for (int i = 1; i <= 4; i++) {
      const V3 joint = base.lerp(tip, 0.19 * i);
      for (int side : {-1, 1}) {
        const double a = angle + side * (1.29 - i * 0.14);
        const V3 end = joint + radial(a) * (length * (0.43 - i * 0.056)) + up * (0.19 * length);
        draw.tube(joint, end, 0.0019, 0.001, shade, 3);
        for (int fork : {-1, 0, 1})
          draw.blade(joint.lerp(end, fork ? 0.54 : 1), up, radial(a + fork * 0.83), length * 0.158, half,
                     length * 0.11, length * 0.023, shade, {.shape = 0.36, .rows = 3, .cols = 2});
      }
    }
    return;
  }
  if (mum) {
    // Rounded paired lobes overlap the midrib, leaving a short bare petiole.
    const V3 joint = base + dir * (0.21 * length) + up * (incline * length * 0.35);
    draw.tube(base, joint, 0.0028, 0.002, shade, 4);
    for (int i = -2; i <= 2; i++) {
      const int t = std::abs(i);
      draw.blade(joint, up, radial(angle + i * 0.64), length * (0.8 - 0.19 * t), half * (0.48 - 0.062 * t),
                 length * incline * (0.67 - 0.16 * t), length * 0.11, shade,
                 {.serration = 0.22, .shape = 0.48, .flare = 0.57, .ripple = 0.12, .rows = 12, .cols = 4});
    }
    return;
  }
  draw.blade(base, up, dir, length, half, length * incline, length * (daisy ? 0.11 : 0.21), shade,
             {.serration = daisy || helenium ? 0.115 : 0, .shape = daisy || calendula ? 0.52 : fleabane ? 0.38 : 0.82,
              .flare = daisy ? 1.56 : calendula ? 0.91 : fleabane ? -0.98 : -0.25, .ripple = fleabane ? 0.24 : 0.067,
              .rows = 12, .cols = 4, .phase = angle, .torsion = 0.58 * sin(angle)});
}

// Coltsfoot sends up leafless scapes first. Later blades form a toothed horseshoe around the petiole.
void Composite::hoof(const V3& base, double angle) {
  const double length = blade_length * (dry ? 0.88 : 0.52) * (1 + 0.15 * sin(angle * 3));
  const V3 joint = base + radial(angle) * (length * 0.26) + up * (length * (0.56 + 0.19 * cos(angle)));
  draw.tube(base, joint, 0.015, 0.01, leaf);
  Sink& sink = draw.sink();
  for (int j = 0; j <= 6; j++) {
    const double t = j / 6.0;
    for (int i = 0; i <= 72; i++) {
      const double u = i / 36.0 - 1;
      const double lobe = cos(9 * PI * u);
      const double r = length * (0.83 - 0.4 * u * u) * t * (0.95 + 0.09 * lobe - (i % 2) * 0.054);
      const V3 pos = joint + radial(angle + u * 2.73) * r
                     + up * (r * (0.38 - 0.46 * t + 0.083 * lobe + 0.2 * sin(angle + u * 3)));
      const Colour shade = leaf * (i % 8 ? 0.91 + 0.14 * t : 1.36);
      sink.vertex(pos * p.height, up, 0.514 + 0.222 * i / 72, 0.514 + 0.222 * t, shade);
      if (i && j) draw.stitch(sink.count - 1, 72);
    }
  }
}

void Composite::branch(const V3& base, double angle, double t, double height) {
  const double reach = p.spread * (aster ? 0.35 : 0.38) * vary(0.43);
  V3 end = base + radial(angle) * reach;
  const double lift = random();
  end.y = height * (aster ? 0.985 + 0.014 * lift : t + (1 - t) * (0.58 + 0.36 * lift));
  const V3 elbow = base.lerp(end, 0.59) + radial(angle) * (0.21 * reach);
  draw.tube(base, elbow, radius(t), radius(0.9), stalk, 5);
  draw.tube(elbow, end, radius(0.9), radius(1), stalk, 5);
  foliage(elbow, angle, aster ? 0.31 : 0.57, 0.52);
  if (zinnia) foliage(elbow, angle + PI, 0.57, 0.52);
  if (!aster && t < 0.74) foliage(base.lerp(elbow, 0.53), angle + 1.7, 0.66, 0.29);
  head(end, angle, size * (aster ? 1 : 0.84), true);
  if (aster) {
    // A second order of short pedicels brings the heads to a common plane.
    for (int k = 0; k < 6; k++) {
      V3 tip = end + radial(angle + turn * k) * (0.011 * sqrt(k + 1));
      tip.y -= 0.007 * random();
      draw.tube(elbow, tip, max(stroke, 0.0007), max(stroke, 0.00042), stalk, 3);
      head(tip, angle + turn * k, size, true);
    }
  }
}

void Composite::patch() {
  const double density = p.density * (p.variant == "sparse" ? 0.5 : p.variant == "peak" ? 1.45 : 1);
  const int count = density ? max(1, int(rounded(s.number("stems") * density))) : 0;
  const double phase = 2 * PI * random();
  const double stature = s.number("stature");
  const double root = colt || daisy ? 0.32 : chamomile ? 0.17 : 0.1;
  for (int i = 0; i < count; i++) {
    const double angle = phase + i * turn + 0.22 * random();
    const V3 dir = radial(angle), side = radial(angle + PI / 2);
    const double spread = p.spread * sqrt((i + 0.25) / count);
    const double scale_height = i ? random() : 0;
    const double height = stature * (!i ? 1 : aster ? 0.925 + 0.07 * scale_height : 0.67 + 0.32 * scale_height);
    const double curve = (random() - 0.5) * 0.21 * p.spread;
    const auto stem = [&](double t) {
      const double reach = chamomile ? 0.6 * sin(t * PI * 0.5) : 0.47 * t + 0.076 * sin(t * PI);
      V3 node = dir * (spread * (root + reach)) + side * (curve * sin(t * PI));
      node.y = height * (chamomile ? pow(t, 1.7) : t);
      node.x += p.lean * node.y + (p.variant == "windswept" ? 0.125 * p.spread * t * t : 0);
      return node;
    };
    if (daisy) {
      for (int k = 0; k < 5; k++) {
        const double factor = 0.67 + random() * 0.33;
        const double incline = random() * 0.41;
        foliage(stem(0.012), angle + turn * k, factor, incline);
      }
    }
    if (colt && (dry || (fade && i % 2 == 0))) hoof(stem(0), angle);
    for (int j = 0; j < form.nodes; j++) {
      const double t = double(j) / form.nodes, next = double(j + 1) / form.nodes;
      const V3 base = stem(t);
      const double a = angle + j * (zinnia ? PI / 2 : turn);
      draw.tube(base, stem(next), radius(t), radius(next), stalk, 6);
      if (daisy) continue;
      if (colt) {
        for (double offset : {0.0, PI})
          draw.blade(base, up, radial(a + offset), 0.036, 0.026, 0.107 * (1 - 0.29 * t), -0.009, scale,
                     {.fold = 0.57, .flare = -0.57, .rows = 6, .cols = 4, .tip_colour = scale.lerp(stalk, 0.47)});
        continue;
      }
      if (j && t < (chamomile || zinnia ? 0.76 : 0.91)) {
        const double factor = aster ? 0.53 + 0.55 * sin(t * PI) : 1.11 - 0.71 * t;
        const double incline = 0.04 + t * 0.57 + 0.26 * sin(a) - 0.34 * fade;
        foliage(base, a, factor, incline);
        if (zinnia) foliage(base, a + PI, factor, incline);
      }
      // Asters branch at consecutive upper nodes. Other flowering forks are spaced down the stem.
      const int step = aster ? 1 : 2;
      const int below_top = form.nodes - 2 - j;
      if (below_top >= 0 && below_top < form.branches * step && below_top % step == 0)
        branch(base, a, t, height);
    }
    head(stem(1), angle, size, i > 0 && !form.branches);
  }
}

}  // namespace

void drawUkComposites(const Recipe& p, const Row& s, Sink& sink, Random& random, bool is_picture) {
  // Keep stems a pixel wide on balanced cards and the projections of close-ups.
  const double stroke = is_picture ? 2.48 * s.number("spread") / (p.resolution - 8) : 0;
  Composite{p, s, random, Surfaces(sink, p), stroke}.patch();
}

}  // namespace treegen
