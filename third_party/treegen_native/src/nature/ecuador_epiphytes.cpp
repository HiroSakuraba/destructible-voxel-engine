// Air plants, bromeliads and a cactus that live on the trees of Ecuador. Ported from nature/ecuador-epiphytes.js.
#include "nature/forms.hpp"

namespace treegen {

using std::cos, std::pow, std::sin;

namespace {

void airPlant(Brush& b) {
  const bool is_ball = b.form == "recurvata";
  for (int i = 0; i < b.count; i++) {
    const double t = (i + 0.5) / b.count, a = b.phase + golden * i;
    const double angle = (is_ball ? -1.07 : -0.53) + (is_ball ? 2.67 : 2.09) * t;
    const double length = (0.412 + 0.151 * b.random()) * (is_ball ? 1 : 0.748 + 0.39 * sin(PI * t));
    const double twist = b.random() * 0.943;
    b.blade({}, a, length * cos(angle), length * sin(angle), b.width, b.base.lerp(b.accent, b.rng() * 0.784),
            {.rows = 14, .cols = 4, .fold = 0.682, .twist = twist, .power = 0.39, .flare = -1.59, .ripple = 0.153,
             .mid = [&](double s) {
               return polar(a + twist * s, length * cos(angle) * sin(s * (is_ball ? 2.162 : 1.819)),
                            length * sin(angle) * s + 0.075 * sin(s * PI) - 0.143 * s * s * s);
             }});
  }
}

// Spikes that arch over the rim and hang, with a violet flower on every third bract.
void addPendants(Brush& b) {
  for (int i = 0; i < 10; i++) {
    const double a = b.phase + golden * i, h = 0.21 + b.random() * 0.151;
    const auto path = [&](double t) { return polar(a, 0.66 * t, h * t + 0.221 * sin(PI * t) - 0.424 * t * t); };
    b.sweep(path, 0.006, b.accent, {.rows = 10});
    for (int k = 0; k < 6; k++) {
      const V3 tip = b.blade(path(0.763 + k * 0.044), a + k * golden, 0.053, -0.063, 0.018, b.accent, {.fold = 0.92});
      if (k % 3 == 0)
        b.bloom(tip, 0.021, Colour("#ac49af"), 3, 1, 0.62, {.axis = polar(a, 1, -1).normalized(), .is_small = true});
    }
  }
}

// A cone of bracts on a leafy stalk.
void addCone(Brush& b) {
  const bool is_banded = b.form == "chantinii", is_slim = b.form == "monostachia";
  const Colour yellow("#ffc40b"), white("#fff8dc");
  const auto path = [&](double t) { return polar(b.phase, 0.053 * t, t * 0.948); };
  b.sweep(path, 0.016, b.base);
  for (int i = 0; i < 7; i++)
    b.blade(path(0.54 + 0.036 * i), b.phase + golden * i, is_slim ? 0.073 : 0.227,
            is_banded ? (i < 4 ? -0.159 : 0.079) : 0.114, 0.047, is_slim ? b.base : b.accent,
            {.fold = 0.663, .power = 0.648});
  const int bracts = is_slim ? 42 : is_banded ? 28 : 63;
  for (int j = 0; j < bracts; j++) {
    const double t = double(j) / bracts, a = b.phase + j * golden;
    const double r = (is_slim ? 0.042 : is_banded ? 0.074 : 0.133) * (1 - 0.779 * t * t * t);
    const Colour tint = is_slim ? (t < 0.572 ? b.base : b.accent) : b.accent.lerp(yellow, pow(t, 1.19));
    const V3 tip = b.blade(path(0.691 + 0.309 * t), a, r, 0.069, is_slim ? 0.022 : 0.034, tint,
                           {.rows = 6, .fold = 0.768, .power = 0.567});
    if (is_slim && t < 0.56 && j % 3 == 0) b.bead(tip, 0.011, 0.023, white);
    if (is_banded && j % 3 == 0) b.blade(tip, a, 0.029, 0.047, 0.018, yellow, {.fold = 0.93});
  }
}

void bromeliad(Brush& b) {
  const std::string_view f = b.form;
  const bool is_red = f == "sanguinea", is_banded = f == "chantinii", is_pendant = f == "complanata";
  const Colour white("#fff8dc");
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, t = double(i) / b.count;
    const double tilt = (is_red ? -0.236 : is_pendant ? -0.871 : is_banded ? 0.136 : -0.167) +
                        t * (is_red ? 1.231 : is_pendant ? 2.394 : 1.512);
    const double length = (is_red ? 0.704 - 0.459 * t : 0.676 - 0.131 * t) * (0.867 + 0.228 * b.rng());
    const bool is_inner = is_red && t > 0.484;
    LeafStyle leaf{.rows = is_banded ? 30 : 13, .cols = 6, .arch = 0.179 * (1 - 0.816 * t), .fold = 0.464,
                   .twist = b.random() * 0.267, .power = 0.433, .flare = -0.364};
    if (is_banded)
      leaf.paint = [&](double s, double x, const Colour& c) {
        return c.lerp(white, cos(44 * s + x * 0.88) > 0.498 ? 0.517 : 0.014);
      };
    if (is_red && !is_inner)
      leaf.paint = [&](double s, double, const Colour& c) { return c.lerp(b.accent, 0.735 * pow(1 - s, 3)); };
    b.blade({}, a, length * cos(tilt), length * sin(tilt), b.width, is_inner ? b.accent : b.base, leaf);
  }
  for (int i = 0; is_red && i < 9; i++)
    b.bloom(polar(b.phase + i * golden, b.rng() * 0.083, 0.283), 0.022, Colour("#ffc40b"), 4, 1, 0.684,
            {.is_small = true});
  if (is_pendant) addPendants(b);
  else if (!is_red) addCone(b);
}

// Round stems that hang and fork, with white berries.
void mistletoeCactus(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, length = 0.47 + 0.483 * b.rng();
    const auto path = [&](double t) { return polar(a, 0.283 * sin(t * 1.934), length * t * (0.57 - 1.51 * t)); };
    b.sweep(path, [&](double t) { return b.width * (1.24 - 0.36 * t); }, b.base, {.rows = 12, .cols = 6});
    for (int j = 0; j < 4; j++) {
      const double dir = a + golden * j, l = 0.139 + 0.184 * b.rng();
      const V3 at = path(0.275 + 0.155 * j);
      const auto side = [&](double t) { return at + polar(dir, 0.109 * sin(2.14 * t), -l * t); };
      b.sweep(side, 0.006, b.base, {.rows = 5, .cols = 5});
      b.blade(side(1), dir, 0.031, -0.091, 0.005, b.base, {.fold = 0.685, .curve = b.random() * 0.052});
      if (b.rng() < 0.38) b.bead(side(0.74), 0.017, 0.019, b.accent);
    }
  }
}

}  // namespace

Form ecuadorEpiphyteForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (f == "recurvata" || f == "tectorum") return airPlant;
  if (isOneOf(f, {"monostachia", "complanata", "conifera", "sanguinea", "chantinii"})) return bromeliad;
  return f == "baccifera" ? mistletoeCactus : nullptr;
}

}  // namespace treegen
