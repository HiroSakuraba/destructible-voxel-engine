// Pictures of grasses that are made with strokes of a brush, for species that were never drawn in another way from
// afar. Ported from `grass`, `plume` and `panicle` in plants/paint.js and from plants/spikelets.js.
#include "plants/flowers.hpp"
#include "plants/paint.hpp"
#include "table.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin;

namespace {

// Colours are bytes here, see bytesOf. All places are shares of one quarter of the picture.
class GrassPainter {
 public:
  GrassPainter(Canvas& canvas, const Recipe& recipe, int quarter);
  void draw();

 private:
  bool is(std::initializer_list<std::string_view> forms) const {
    return std::ranges::find(forms, form_) != forms.end();
  }

  // Blades. `d` says how far to the left or right they lean, from -1 to 1, and `x` where they start.
  void blade(int i);
  void jointed(double d, double x);
  void reed(int i, double d, double x);
  void narrow(double d, double x);
  void plain(double d, double x, double bend, double y);

  // Heads. They start at the end of their stem and grow towards `direction`, which is zero for upright ones.
  struct Head {
    double x, y, direction, length;
    Colour colour;
  };
  void stalk();
  void head(const Head& h);
  void tumbleweed(const Head& h);
  void fingers(const Head& h);
  void panicle(const Head& h);
  void awns(const Head& h);
  void plume(const Head& h);
  void brush(const Head& h);

  // Heads of the species for which the number and length of the spikelets is known.
  void spikelets(double x, double y, double direction, const Colour& colour);
  void burrs(const Head& h);
  void combs(const Head& h);
  void tuft(const Head& h);
  void branches(const Head& h);
  void branch(double u, double v, double reach, double side, double sign, const Head& h, const Colour& tone);
  void thread(double x, double y, double u, double v, const Colour& colour) {
    draw_.stroke(x, y, u, v, 0.0017, 0.00072, colour * 0.65, colour);
  }

  const Recipe& p_;
  const Row& cover_ = tables::cover(p_.species);
  const std::string_view form_ = cover_.text("form");
  const double size_ = cover_.number("size");
  const int spikelets_ = int(cover_.number("spikelets"));
  const double length_ = cover_.number("length"), arch_ = cover_.number("arch");  // of their heads
  const bool is_reed_ = form_ == "reed", is_basket_ = form_ == "basket", is_bamboo_ = form_ == "sasa";
  const bool is_mist_ = form_ == "mist", is_plume_ = form_ == "plume", is_millet_ = form_ == "millet";
  const bool is_seeded_ = p_.variant == "seeded", is_lush_ = p_.variant == "lush";
  const double sweep_ = p_.variant == "windswept" ? 0.2 : 0;
  Painter draw_;
  Random random_;
  Colour leaf_, tip_;
};

GrassPainter::GrassPainter(Canvas& canvas, const Recipe& recipe, int quarter)
    : p_(recipe),
      draw_(canvas, quarter, recipe.roughness),
      random_(recipe.seed + quarter * 19541) {
  const double fade = recipe.variant == "dry" ? 0.86 : 0;
  const Colour leaf = bytesOf(recipe.leaf).lerp({192, 139, 66}, fade);
  leaf_ = leaf * (1 + (random_() - 0.5) * recipe.variation * 0.42);
  tip_ = bytesOf(recipe.tips).lerp({224, 191, 136}, fade);
}

void GrassPainter::draw() {
  const int blades = int(rounded(cover_.number("count") * p_.density * (is_lush_ ? 1.4 : 1)));
  for (int i = 0; i < blades; i++) blade(i);
  // Some show their heads only when they are full of seeds, and a bamboo has none.
  if (is_bamboo_ || (!is_seeded_ && is({"flameBlade", "reed", "basket", "cascade", "hummock", "hakone"}))) return;
  const double usual = spikelets_ ? is({"comb", "spokes", "needleFan", "tier", "oats"}) ? 5
                                    : form_ == "spray"                                  ? 16
                                                                                        : 9
                       : is({"millet", "plume", "rice", "weeping", "floating", "tumble"}) ? 6
                       : is_mist_                                                         ? 27
                       : form_ == "silk"                                                  ? 23
                                                                                          : 11;
  const int stalks = int(rounded(p_.density * usual * (is_seeded_ ? 1.8 : 1) * (is_lush_ ? 0.34 : 1)));
  for (int i = 0; i < stalks; i++) stalk();
}

// --- Blades -----------------------------------------------------------------

void GrassPainter::blade(int i) {
  const double d = random_() * 2 - 1, x = 0.5 + 0.1 * d + 0.07 * (random_() - 0.5), u = abs(d);
  if (is_bamboo_ || form_ == "floating") return jointed(d, x);
  if (is_basket_ || is_reed_) return reed(i, d, x);
  if (spikelets_) return narrow(d, x);
  const double bend = d * (0.16 + 0.19 * random_()) + sweep_ * (1 - u * 0.65);
  const double y = (0.34 + 0.46 * random_()) * (1 - 0.32 * u);
  const bool is_hakone = form_ == "hakone", is_weeping = form_ == "weeping", is_hummock = form_ == "hummock";
  if (is_hakone || is_weeping || is_millet_) {
    const double run = (is_hakone ? 0.21 + 0.49 * d : d) * (0.22 + 0.17 * random_());
    const double rise = (is_millet_ ? 0.57 : 0.63) * (1 - (is_weeping ? 0.9 : 0.68) * u) * (0.45 + 0.55 * random_());
    const double bow = (is_weeping ? 0.33 : is_hakone ? 0.19 : 0.105) * u, width = size_ * (0.27 + 0.37 * random_());
    return draw_.blade(x, 0.013, run + sweep_ * 0.38, rise, bow, width, leaf_ * (0.65 + random_() * 0.75));
  }
  if (is_hummock || is({"cascade", "tumble"})) {
    const double rise = (is_hummock ? 0.57 : 0.71) * (1 - 0.76 * u * u) * (0.68 + 0.37 * random_());
    const double bow = (form_ == "cascade" ? 0.24 : 0.09) * u, width = size_ * (0.26 + 0.38 * random_());
    return draw_.blade(x, 0.01, d * 0.362 + sweep_ * 0.34, rise, bow, width, leaf_ * (0.7 + 0.7 * random_()));
  }
  plain(d, x, bend, y);
}

// A stem with leaves to both sides, of which those of a bamboo have a pale rim.
void GrassPainter::jointed(double d, double x) {
  const double u = 0.5 + (is_bamboo_ ? 0.19 : 0.3) * d + 0.26 * sweep_,
               v = (is_bamboo_ ? 0.46 : 0.21) + random_() * 0.23;
  draw_.stroke(x, 0.01, u, v, 0.006, 0.003, leaf_);
  for (int k = 0; k < 5; k++) {
    const double t = (k + 2) / 6.0, a = x + (u - x) * t, b = 0.01 + (v - 0.01) * t;
    const double dx = (k % 2 ? 1 : -1) * (0.1 + 0.1 * random_()), dy = (is_bamboo_ ? 0.11 : 0.05) + 0.07 * random_();
    const Colour shade = leaf_ * (0.7 + 0.63 * random_());
    if (is_bamboo_) draw_.blade(a, b, dx, dy, 0.05, size_, tip_ * 0.95);
    draw_.blade(a, b, dx, dy, 0.05, size_ * (is_bamboo_ ? 0.85 : 1), shade);
  }
}

void GrassPainter::reed(int i, double d, double x) {
  const double u = 0.5 + d * (is_basket_ ? 0.28 : 0.22) + sweep_ * 0.4;
  const double v = (is_basket_ ? 0.28 : 0.52) + random_() * (is_basket_ ? 0.31 : 0.22);
  draw_.stroke(x, 0.015, u, v, 0.005, 0.002, leaf_ * (0.77 + 0.35 * random_()));
  for (int k = 1; k < 6; k++) {
    const double t = k / 6.0, dx = (k % 2 ? 1 : -1) * (0.075 + 0.103 * random_()), dy = 0.03 + 0.1 * random_();
    draw_.blade(x + (u - x) * t, 0.015 + (v - 0.015) * t, dx, dy, is_reed_ ? 0.067 : 0.032, is_basket_ ? 0.027 : 0.013,
                leaf_ * (0.71 + random_() * 0.6));
  }
  if (is_reed_ && i % 3 == 0) head({u, v, d * 0.3, 0.17 + 0.047 * random_(), tip_});
}

// The blades of species with known spikelets.
void GrassPainter::narrow(double d, double x) {
  const double run = d * (0.14 + 0.28 * arch_) + sweep_ * 0.48;
  const double rise = (0.44 + 0.34 * random_()) * (1 - 0.67 * arch_ * abs(d));
  const Colour shade = leaf_ * (0.63 + 0.73 * random_());
  const double width = size_ * (0.22 + 0.35 * random_());
  if (form_ == "flameBlade") {
    const Colour middle = shade.lerp(tip_, 0.37);
    draw_.stroke(x, 0.009, x + run * 0.53, rise * 0.53, width * 0.54, width, shade, middle);
    draw_.stroke(x + run * 0.53, rise * 0.53, x + run, rise, 0.95 * width, 0.0004, middle, tip_);
  } else if (is({"oats", "tier"})) {
    const double height = rise * 0.91;
    draw_.stroke(x, 0, x + run * 0.66, height, 0.003, 0.0013, shade);
    for (int k = 1; k < 5; k++) {
      const double dx = (k % 2 ? 1 : -1) * (0.074 + 0.069 * random_());
      draw_.blade(x + run * 0.132 * k, height * k * 0.2, dx, 0.068, 0.03, width, shade);
    }
  } else draw_.blade(x, 0.008, run, rise, arch_ * (0.073 + 0.213 * abs(d)), width, shade);
}

void GrassPainter::plain(double d, double x, double bend, double y) {
  const double width = size_ * (0.55 + 0.66 * random_()) * 0.5;
  const Colour shade = leaf_ * (0.66 + random_() * 0.66), highlight = shade.lerp(tip_, random_() * 0.45);
  const double height = (is_mist_ ? 0.62 : is_plume_ ? 0.8 : 1) * y;
  const double arch = (is({"plume", "fan", "brush", "silk"}) ? 1.08 : 0.3) * abs(d);
  double a = x, b = 0.016, r = width * 0.76;
  for (int j = 1; j <= 10; j++) {
    const double t = j / 10.0, next = width * (1 - t * t);
    const double u = x + bend * t * (0.36 + 0.64 * t), v = 0.016 + height * t * (1 + arch * (0.72 - t));
    draw_.stroke(a, b, u, v, r, next, shade * (0.65 + 0.45 * t), shade.lerp(highlight, t));
    a = u;
    b = v;
    r = next;
  }
}

// --- Heads ------------------------------------------------------------------

void GrassPainter::stalk() {
  const double d = random_() * 2 - 1, direction = d * 0.7 + sweep_ + 0.31 * (random_() - 0.5);
  const double x = 0.5 + d * (form_ == "buffel" ? 0.31 : 0.23) + sweep_ * 0.55, any = random_();
  const double y = spikelets_                     ? 0.435 + 0.259 * any - 0.066 * abs(d)
                   : is_millet_ || form_ == "awn" ? 0.51 + 0.142 * any
                   : is_plume_                    ? 0.54 + 0.155 * any
                                                  : 0.39 + 0.34 * any - 0.077 * abs(d);
  const Colour colour = tip_ * (0.75 + random_() * 0.42);
  draw_.stroke(0.5 + 0.08 * d, 0.02, x, y, 0.0026, 0.0014, leaf_, colour);
  if (spikelets_) return spikelets(x, y, direction, colour);
  head({x, y, is_plume_ ? direction * 0.31 : direction, is_plume_ ? 0.21 : 0.066 + 0.132 * random_(), colour});
}

void GrassPainter::head(const Head& h) {
  if (form_ == "tumble") return tumbleweed(h);
  if (is({"turkeyFoot", "paired"})) return fingers(h);
  if (is({"rice", "millet", "weeping", "hakone", "moor", "floating"})) return panicle(h);
  if (form_ == "awn") return awns(h);
  if (is({"plume", "reed", "mist", "natal"})) return plume(h);
  brush(h);
}

// The female heads of beach spinifex are balls of bracts that the wind rolls along.
void GrassPainter::tumbleweed(const Head& h) {
  for (int k = 0; k < 27; k++) {
    const double a = k * 2.4, r = 0.056 + 0.046 * random_();
    draw_.stroke(h.x, h.y, h.x + cos(a) * r, h.y + sin(a) * r, 0.004, 0.0004, h.colour * 0.68, h.colour);
  }
}

void GrassPainter::fingers(const Head& h) {
  const bool is_paired = form_ == "paired";
  for (int finger = is_paired ? 0 : -1; finger <= 1; finger++) {
    const double dx = (h.direction + (is_paired ? finger ? 0.22 : -0.22 : finger * 0.55)) * h.length;
    const double dy = h.length * (0.83 + 0.22 * random_());
    draw_.stroke(h.x, h.y, h.x + dx, h.y + dy, 0.003, 0.001, h.colour);
    for (int k = 1; k <= 9; k++) {
      const double u = h.x + dx * k / 9, v = h.y + dy * k / 9, side = k % 2 ? 1 : -1;
      draw_.stroke(u, v, u + 0.014 * side + dx * 0.17, v + 0.029, 0.0033, 0.0007, h.colour);
      if (is_paired) draw_.stroke(u, v, u + 0.021 * side + dx * 0.22, v + 0.068, 0.0012, 0.0002, h.colour * 1.24);
    }
  }
}

// Open panicles branch from the stem. Ricegrass has a single grain on each fine stalk, the others a row of tiny flat
// seeds.
void GrassPainter::panicle(const Head& h) {
  const bool is_rice = form_ == "rice";
  const int count = is_rice ? 8 : is_millet_ ? 7 : 10;
  draw_.stroke(h.x, h.y, h.x + h.direction * h.length, h.y + h.length, 0.0019, 0.00045, h.colour);
  for (int k = 0; k < count; k++) {
    const double t = double(k) / count, u = h.x + t * h.direction * h.length, v = h.y + t * h.length;
    const double dx = (k % 2 ? 1 : -1) * (0.04 + 0.078 * random_()) * (1 - 0.64 * t);
    const double dy = (0.045 + 0.039 * random_()) * (is_millet_ ? 0.52 : 1);
    const Colour shade = h.colour * (0.73 + 0.37 * random_());
    draw_.stroke(u, v, u + dx, v + dy, 0.0013, 0.0005, shade);
    if (is_rice) {
      draw_.dot(u + dx, v + dy, 0.005, shade);
      draw_.stroke(u + dx, v + dy, u + dx + dx * 0.13, v + dy + 0.021, 0.001, 0.0003, h.colour);
      continue;
    }
    for (int j = 1; j <= 4; j++) {
      const double a = u + dx * j * 0.25, b = v + dy * j * 0.25;
      draw_.stroke(a, b, a + dx * 0.09, b + (is_millet_ ? -0.012 : 0.016), is_millet_ ? 0.0036 : 0.0024, 0.0008, shade,
                   h.colour);
    }
  }
}

void GrassPainter::awns(const Head& h) {
  draw_.stroke(h.x, h.y, h.x + h.direction * h.length, h.y + h.length, 0.004, 0.001, h.colour);
  for (int j = 0; j < 20; j++) {
    const double t = j / 20.0, u = h.x + h.direction * h.length * t, v = h.y + h.length * t;
    const double dx = h.direction * 0.05 + (j % 2 ? 1 : -1) * 0.02 * random_();
    draw_.stroke(u, v, u + dx, v + 0.054, 0.0045, 0.001, h.colour);
    draw_.stroke(u + dx, v + 0.054, u + dx * 2, v + 0.123, 0.001, 0.0001, h.colour * 1.15);
  }
}

// Hairs along the stem. That of a reed bends over.
void GrassPainter::plume(const Head& h) {
  const bool is_natal = form_ == "natal";
  const int count = is_plume_ ? 96 : is_mist_ ? 19 : 36;
  const double spread = is_plume_ ? 0.043 : is_mist_ ? 0.105 : 0.057;
  for (int k = 0; k < count; k++) {
    const double t = double(k) / count;
    const double u = h.x + h.direction * h.length * t * (is_reed_ ? 2.1 : 1),
                 v = h.y + h.length * t * (is_reed_ ? 1 - 0.55 * t : 1);
    const double dx = (k % 2 ? 1 : -1) * spread * (1 - pow(t, 1.9)) * (0.33 + 0.67 * random_());
    const double dy = (0.19 + 0.17 * random_()) * h.length * (is_reed_ ? 1 - 1.46 * t : is_natal ? 0.46 : 1);
    const Colour tone = h.colour * (0.7 + 0.43 * t + 0.32 * random_());
    draw_.stroke(u, v, u + dx, v + dy, is_plume_ ? 0.005 : 0.001, 0.0003, tone);
    if (is_natal) draw_.stroke(u + dx * 0.51, v + dy * 0.51, u + dx, v + dy, 0.006, 0.0004, tone * 0.68, tone * 1.3);
    else if (!is_plume_)
      for (int l = 1; l <= 3; l++) draw_.dot(u + dx * l / 3, v + dy * l / 3, is_mist_ ? 0.002 : 0.004, tone);
  }
}

// Short strokes to both sides.
void GrassPainter::brush(const Head& h) {
  const int count = form_ == "brush" ? 54 : form_ == "spike" ? 25 : 14;
  const double width = form_ == "brush" ? 0.45 : form_ == "spike" ? 0.17 : form_ == "fine" ? 0.33 : 1;
  const double rise = form_ == "fan" ? 0.061 : 0.03;
  for (int k = 0; k < count; k++) {
    const double t = double(k) / count, u = h.x + h.direction * h.length * t, v = h.y + h.length * t;
    const double spread = (k % 2 ? 0.055 : -0.055) * (0.35 + random_() * 0.65) * sin(PI * (0.06 + 0.88 * t));
    draw_.stroke(u, v, u + spread * width, v + rise, 0.003, 0.0006, h.colour * (0.8 + random_() * 0.38));
  }
}

// --- Spikelets --------------------------------------------------------------

void GrassPainter::spikelets(double x, double y, double direction, const Colour& colour) {
  const Head h{x, y, direction, length_, colour};
  if (is({"buffel", "sevan"})) return burrs(h);
  if (is({"comb", "spokes", "twin"})) return combs(h);
  if (is({"bunny", "flameBlade"})) return tuft(h);
  branches(h);
}

// Dhaman Grass has a brush of bristly burrs. The raceme of Sevan is slender and jointed, with its spikelets pressed
// against it.
void GrassPainter::burrs(const Head& h) {
  const bool is_bristly = form_ == "buffel";
  const Colour pale = h.colour * 1.23;
  const double step = h.length / spikelets_, height = is_bristly ? 0.013 : 0.019;
  double u = h.x, v = h.y;
  for (int i = 0; i < spikelets_; i++) {
    const double a = h.direction * 0.36 + (h.direction > 0 ? 1 : -1) * arch_ * (i + 1) / spikelets_;
    const double dx = sin(a), dy = cos(a), side = i % 2 ? -1 : 1;
    thread(u, v, u + dx * step, v + dy * step, h.colour);
    u += dx * step;
    v += dy * step;
    const double width = (is_bristly ? 0.017 : 0.005) * (0.64 + 0.5 * random_()) * side;
    draw_.stroke(u, v, u + dx * height + dy * width, v + dy * height - dx * width, 0.004, 0.0013, h.colour, pale);
    for (int j = 0; is_bristly && j < 3; j++) {
      const double angle = a + side * (0.38 + random_());
      draw_.stroke(u, v, u + sin(angle) * 0.025, v + cos(angle) * 0.025, 0.0014, 0.0003, h.colour, pale);
    }
  }
}

// Arms with spikelets along them. Those of a comb all hang on one side.
void GrassPainter::combs(const Head& h) {
  const bool is_comb = form_ == "comb", is_twin = form_ == "twin";
  const int arms = is_twin ? 2 : spikelets_;
  const double sign = h.direction > 0 ? 1 : -1;
  for (int k = 0; k < arms; k++) {
    const double a = is_comb ? sign * (1.24 + 0.59 * random_())
                             : (k / (arms - 1.0) - 0.5) * (is_twin ? 0.62 : 2.42) + h.direction * 0.39;
    double u = h.x, v = h.y + k * (is_comb ? 0.048 : 0);
    if (is_comb && k) thread(h.x, h.y, u, v, h.colour);
    for (int i = 0; i < 14; i++) {
      const double b = a + sign * (is_comb ? -0.47 : 0.3) * i / 14;
      const double dx = sin(b) * h.length / 14, dy = cos(b) * h.length / 14;
      thread(u, v, u + dx, v + dy, h.colour);
      u += dx;
      v += dy;
      const double side = is_comb ? -sign : i % 2 ? 1 : -1;
      const double reach = side * (is_comb ? 0.045 : is_twin ? 0.033 : 0.014) * (0.63 + 0.42 * random_());
      draw_.stroke(u, v, u + cos(b) * reach + dx, v - sin(b) * reach + dy, 0.0036, 0.0005, h.colour, h.colour * 1.23);
    }
  }
}

// The soft egg of Hare's-tail Grass, and the flame of Japanese Blood Grass.
void GrassPainter::tuft(const Head& h) {
  const double r = form_ == "bunny" ? h.length : h.length * 0.65;
  for (int i = 0; i < spikelets_; i++) {
    const double t = double(i) / spikelets_, y = h.y + t * 0.138, x = h.x + t * 0.138 * h.direction * 0.37;
    draw_.stroke(x, y, x + cos(i * 2.4) * r * pow(sin(PI * i / spikelets_), 0.62), y + r, 0.005, 0.001, h.colour,
                 h.colour * 1.23);
  }
}

// Branches along a stem that leans over.
void GrassPainter::branches(const Head& h) {
  const double sign = h.direction > 0 ? 1 : -1;
  double x = h.x, y = h.y;
  for (int i = 0; i < spikelets_; i++) {
    const double t = double(i + 1) / spikelets_;
    const double u = h.x + 0.165 * (h.direction * 0.38 * t + sign * arch_ * t * t);
    const double v = h.y + 0.19 * t * (1 - arch_ * t * 0.91);
    thread(x, y, u, v, h.colour);
    x = u;
    y = v;
    const Colour tone = h.colour * (0.76 + 0.41 * random_() + 0.12 * t);
    const double reach = h.length * (1 - 0.49 * t) * (0.56 + 0.53 * random_());
    branch(u, v, reach, i % 2 ? 1 : -1, sign, h, tone);
  }
}

void GrassPainter::branch(double u, double v, double reach, double side, double sign, const Head& h,
                          const Colour& tone) {
  const Colour dark = h.colour * 0.65, pale = h.colour * 1.23;
  const std::string_view form = form_;
  if (is({"oats", "pendant", "pennant"})) {
    // Flat scales overlap on both sides of the grain. The short branches of Sideoats Grama all hang on one side.
    const bool is_pennant = form == "pennant", is_oats = form == "oats";
    const double a = u + (is_pennant ? sign * 0.022 : side * reach),
                 b = v - (is_pennant ? 0.014 : 0.022 + 0.034 * random_());
    thread(u, v, a, b, h.colour);
    const double scale = is_oats ? 0.054 : is_pennant ? 0.022 : 0.032;
    for (int j = 0; j < 6; j++) {
      const double f = j / 6.0, width = scale * (is_oats ? 0.35 : is_pennant ? 0.21 : 0.52) * (1 - f);
      draw_.stroke(a, b - scale * f, a + (j % 2 ? 1 : -1) * width, b - scale * (f + 0.4), 0.005, 0.002, dark, tone);
    }
  } else if (is({"spray", "tier", "feather", "waterfall", "needleFan"})) {
    const bool is_hanging = form == "waterfall";
    const double dx = side * reach, dy = reach * (is_hanging ? -0.81 : 1);
    const double hair = is_hanging ? -0.069 : form == "needleFan" ? 0.093 : 0.053;
    thread(u, v, u + dx, v + dy, h.colour);
    for (int j = 1; j <= 4; j++) {
      const double a = u + dx * j * 0.25, b = v + dy * j * 0.25;
      if (form == "spray") draw_.dot(a, b, 0.0037, tone);
      else if (form == "tier") draw_.stroke(a, b, a + side * 0.021, b + 0.033, 0.004, 0.0007, dark, tone);
      else draw_.stroke(a, b, a + dx * 0.4, b + hair, 0.0028, 0.0003, tone, pale);
    }
  } else if (is({"trident", "rye", "whip", "brome"})) {
    const bool is_rye = form == "rye", is_whip = form == "whip";
    const double a = u + side * reach * 0.36, b = v + (is_whip ? -0.4 : is_rye ? 0.12 : 0.54) * reach;
    draw_.stroke(u, v, a, b, form == "brome" ? 0.006 : 0.003, 0.001, dark, tone);
    for (int k = 0; k < (form == "trident" ? 3 : 1); k++)
      draw_.stroke(a, b, a + (k - 1) * reach * 0.48 + side * reach * 0.7,
                   b + reach * (is_rye    ? 0.13
                                : is_whip ? -0.5
                                          : 0.81),
                   0.0014, 0.0003, pale);
  } else {
    const bool is_flock = form == "flocks";
    const double a = u + (form == "crest" ? sign : side) * reach, b = v + reach * 0.62;
    thread(u, v, a, b, h.colour);
    for (int k = 0; k < (is_flock ? 8 : 4); k++) {
      const double dx = (random_() - 0.5) * (is_flock ? 0.032 : 0.012),
                   dy = (form == "tassel" ? 0.045 : 0.019) * random_();
      draw_.stroke(a, b, a + dx, b + dy, 0.0037, 0.0006, tone, pale);
    }
  }
}

}  // namespace

void strokeGrass(const Recipe& recipe, Canvas& canvas) {
  for (int quarter = 0; quarter < 4; quarter++) GrassPainter(canvas, recipe, quarter).draw();
}

}  // namespace treegen
