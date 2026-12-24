// Aloes and kalanchoes of the rocks of Madagascar. Ported from nature/outcrops.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// Pendant bells are hollow at the mouth. The rim is scalloped into the separate petal tips, visible when looking up
// past the leaf rosette.
void addBell(Brush& b, const V3& at, double a, double size, const Colour& colour, double tilt, double flare) {
  const V3 dir = polar(a, cos(tilt), sin(tilt));
  SweepStyle skin{.rows = 7, .cols = 10, .tile = 2};
  skin.sculpt = [&](const V3& place, const V3&, double t, double x) {
    return place + dir * (size * 0.093 * sin(5 * x) * pow(t, 5));
  };
  skin.paint = [](double t, double x, const Colour& c, const V3&) {
    return c * (0.78 + 0.44 * t + 0.065 * cos(5 * x));
  };
  b.sweep([&](double t) { return at + dir * (t * size) + upward * (0.27 * size * sin(PI * t)); },
          [&](double t) { return size * (0.074 + 0.076 * sin(PI * t) + flare * pow(t, 5)); }, colour, skin);
}

// --- Aloes ------------------------------------------------------------------

const Colour cream("#e0dcb9"), bark("#866342");

struct Aloe {
  const std::string_view form;
  const bool is_tree = form == "vaombe", is_branched = form == "divaricata", has_head = form == "capitata";
  const bool is_bristly = form == "haworthioides", is_single = form == "macroclada", is_snowy = form == "rauhii";
  const bool is_white = form == "albiflora", is_narrow = is_white || form == "bellatula";
};

// Leaf `j` of a rosette, with teeth along both margins.
void addAloeLeaf(Brush& b, const Aloe& kind, int k, int j, int count, const V3& at) {
  const auto& [form, is_tree, is_branched, has_head, is_bristly, is_single, is_snowy, is_white, is_narrow] = kind;
  const double a = j * golden + b.phase + k * 2.41, q = (j + 0.4) / count;
  const double angle = (is_tree ? -1.32 : is_branched ? -0.865 : is_narrow ? -0.41 : -0.185) +
                       q * (is_tree ? 2.88 : is_branched ? 2.33 : 1.59);
  const double length = b.width * (1 - 0.38 * q * q * q + 0.088 * b.random()) * (is_bristly && k ? 0.66 : 1);
  const double wide = length * (is_narrow ? 0.041 : is_snowy ? 0.226 : is_tree ? 0.096 : 0.14);
  const double arch = length * (is_tree ? 0.213 : is_narrow ? 0.226 : 0.073) * (1 - q);
  const V3 foot = at - upward * ((1 - q) * (is_tree ? 0.151 : 0.045));
  const auto mid = [&](double t) {
    return foot + polar(a, length * t * cos(angle), length * t * sin(angle) + 4 * t * (1 - t) * arch);
  };
  LeafStyle leaf{.rows = is_bristly ? 10 : 22, .cols = is_bristly ? 4 : 8, .fold = 0.47, .twist = 0.21 * b.random(),
                 .power = 0.646, .flare = -1.05};
  leaf.mid = mid;
  leaf.edge = [](double t, double x) { return 1 + (abs(x) > 0.85 ? 0.059 * cos(22 * PI * t) : 0); };
  leaf.paint = [&](double t, double x, const Colour& c) {
    if (abs(x) > 0.93) return c.lerp(is_single || is_branched ? bark : cream, 0.65);
    if ((is_snowy || is_narrow || is_bristly) &&
        sin(t * 49 + x * 13.7) * cos(x * 36 + t * 71) > (is_snowy ? 0.24 : 0.67))
      return c.lerp(cream, is_snowy ? 0.87 : 0.67);
    return is_single ? c.lerp(bark, t * t * t * (1 - q)) : c;
  };
  b.blade(foot, a, length, 0, wide, is_tree && q < 0.19 ? bark : b.base, leaf);
  if (q > 0.87 || is_narrow) return;
  for (const int side : {-1, 1}) {
    const V3 dir = polar(a + side * PI / 2);
    for (int i = 2; i < 11; i++) {
      const double t = i / 11.0, w = wide * (0.012 + pow(sin(PI * t), 0.646) * (1 - 1.05 * (t - 0.5)));
      const V3 root = mid(t) + dir * (0.971 * w) + upward * (0.43 * w);
      b.stem(root,
             root + dir * (length * (is_bristly ? 0.088 : 0.023)) + upward * (length * (is_bristly ? 0.112 : 0.017)),
             length * 0.009, 0.0002, is_bristly ? cream : bark, {.cols = 3});
    }
  }
}

// Spikes of bells on one stalk.
void addAloeFlowers(Brush& b, const Aloe& kind, const V3& at) {
  const auto& [form, is_tree, is_branched, has_head, is_bristly, is_single, is_snowy, is_white, is_narrow] = kind;
  const V3 top = at + upward * (is_tree ? 0.188 : is_branched ? 0.17 : 0.425);
  b.stem(at, top, 0.017, 0.012, b.base);
  const int spikes = is_tree ? 8 : is_branched ? 5 : has_head ? 3 : 1;
  const int bells = has_head ? 36 : is_single ? 62 : is_tree ? 27 : is_narrow ? 15 : 19;
  for (int i = 0; i < spikes; i++) {
    const double a = b.phase + golden * i, span = (i ? 0.246 : 0.043) * (1 + b.random() * 0.126);
    const V3 end = top + polar(a, span, is_tree || is_branched ? 0.226 - 0.018 * i : 0.414 + 0.065 * b.random());
    const auto path = [&](double t) { return top.lerp(end, t) + polar(a) * (span * 0.23 * sin(PI * t)); };
    b.sweep(path, [](double t) { return 0.012 - 0.006 * t; }, b.base, {.rows = 7, .cols = 5});
    for (int j = 0; j < bells; j++) {
      const double q = double(j) / bells;
      addBell(b, path(1 - (1 - q) * (has_head ? 0.186 : is_single ? 0.966 : 0.648)), a + golden * j,
              is_tree || is_branched ? 0.043 : is_single ? 0.064 : has_head ? 0.073 : 0.084,
              has_head ? Colour("#ffcd32").lerp(b.accent, q) : b.accent,
              is_single ? 0.37 + q * 0.86 : has_head ? -1.25 + q * 1.41 : -1.07 + q * q * q * 1.7,
              is_white ? 0.236 : is_narrow ? 0.165 : 0.081);
    }
  }
}

void aloe(Brush& b) {
  const Aloe kind{b.form};
  const bool is_tree = kind.is_tree, is_branched = kind.is_branched, is_bristly = kind.is_bristly;
  const int count = is_bristly ? int(std::ceil(b.count * 0.58)) : b.count;
  for (int k = 0; k < (is_branched ? 3 : is_bristly ? 5 : 1); k++) {
    const V3 at = polar(b.phase + k * golden, is_bristly && k ? 0.37 : is_branched ? 0.179 * k : 0.01,
                        is_tree ? 0.638 : is_branched ? 0.59 - 0.089 * k : 0.052);
    if (is_tree || is_branched)
      b.sweep([&](double t) { return at * t; },
              [&](double t) { return (is_tree ? 0.061 : 0.042) * (1 + 0.17 * cos(53 * t) - 0.26 * t); }, bark,
              {.rows = 36});
    else b.stem({}, at, 0.067, 0.049, b.base);
    for (int j = 0; j < count; j++) addAloeLeaf(b, kind, k, j, count, at);
    if (!is_bristly) addAloeFlowers(b, kind, at);
  }
}

// --- Kalanchoes -------------------------------------------------------------

struct Kalanchoe {
  const std::string_view form;
  const bool is_felt = form == "beharensis", is_panda = form == "tomentosa", is_mother = form == "daigremontiana";
  const bool has_tubes = form == "delagoensis", is_walking = form == "synsepala", is_katy = form == "blossfeldiana";
  const bool is_scalloped = form == "fedtschenkoi", is_copper = form == "orgyalis";
};

// Mother of thousands and its kin carry plantlets along the margin of their leaves.
void addKalanchoeLeaf(Brush& b, const Kalanchoe& kind, const V3& start, double dir, double q, double share) {
  const auto& [form, is_felt, is_panda, is_mother, has_tubes, is_walking, is_katy, is_scalloped, is_copper] = kind;
  const double size = b.width * (1 - 0.396 * q * q * q + 0.071 * b.random()) * share;
  const double wide = size * (has_tubes ? 0.053 : is_panda ? 0.223 : is_mother ? 0.238 : is_felt ? 0.463 : 0.401);
  const double rise = size * (0.012 + q * (is_panda ? 0.843 : 0.53) + 0.078 * b.random());
  const double arch = size * (is_mother ? 0.15 : has_tubes ? 0.026 : 0.093);
  const auto mid = [&](double t) { return start + polar(dir, t * size, t * rise + 4 * arch * t * (1 - t)); };
  const auto edge = [&](double t, double) {
    return 1 + (is_felt                      ? 0.15
                : is_walking || is_scalloped ? 0.089
                : is_mother                  ? 0.067
                                             : 0.039) *
                   cos((is_felt ? 9 : 16) * PI * t);
  };
  LeafStyle leaf{.rows = 24, .cols = 8, .fold = is_mother ? 0.514 : 0.243, .power = has_tubes ? 0.147 : 0.57,
                 .flare = is_mother || is_felt ? -0.714 : has_tubes ? 0 : 0.871, .ripple = is_felt ? 0.273 : 0.041,
                 .edge = edge, .mid = mid};
  leaf.paint = [&](double t, double x, const Colour& c) {
    if (has_tubes && cos(23 * t - 4 * x) * sin(35 * t + 11 * x) > 0.35) return c * 0.28;
    if (is_panda && t > 0.53 && (abs(x) > 0.91 || t > 0.91)) return c.lerp(b.accent, 0.61 + 0.33 * cos(12 * PI * t));
    if ((is_walking || is_scalloped) && abs(x) > 0.91) return c.lerp(b.accent, 0.86);
    return c;
  };
  b.blade(start, dir, size, rise, wide, is_copper ? b.base.lerp(b.accent, pow(q, 1.56)) : b.base, leaf);
  if (!is_mother && !has_tubes) return;
  const V3 side = polar(dir + PI / 2);
  for (const int sign : {-1, 1})
    for (int r = has_tubes ? 14 : 3; r < 16; r++) {
      const double t = r / 16.0;
      const double w = wide * (0.012 + pow(sin(PI * t), leaf.power) * (1 + leaf.flare * (t - 0.5))) * edge(t, 0);
      const V3 at = mid(t) + side * (sign * w) + upward * (w * leaf.fold);
      for (int z = 0; z < 3; z++)
        b.blade(at, dir + z * golden, size * 0.046, size * 0.066, size * 0.027, z ? b.base : b.accent,
                {.rows = 3, .cols = 2, .flare = 0.9});
    }
}

void kalanchoe(Brush& b) {
  const Kalanchoe kind{b.form};
  const bool is_felt = kind.is_felt, has_tubes = kind.has_tubes, is_walking = kind.is_walking, is_katy = kind.is_katy;
  const int clusters = kind.is_mother || has_tubes  ? 1
                     : is_katy || kind.is_scalloped ? 6
                     : is_walking || kind.is_copper ? 3
                                                    : 4;
  for (int k = 0; k < clusters; k++) {
    const double a = b.phase + k * golden;
    const bool is_runner = is_walking && k;
    const V3 root = is_runner ? polar(a, 0.71, 0.052) : V3{};
    if (is_runner) b.stem({}, root, 0.014, 0.008, b.base);
    const double h = (is_walking ? 0.086 : is_katy ? 0.249 : is_felt ? 0.874 : 0.594) *
                     (1 - 0.477 * k / clusters + 0.086 * b.random());
    const double spread = is_walking ? 0 : pow(double(k) / clusters, 0.66) * (is_felt ? 0.409 : 0.329);
    const V3 end = root + polar(a, spread, h);
    b.stem(root, end, is_felt ? 0.044 : 0.018, is_felt ? 0.018 : 0.009, is_felt ? Colour("#916e49") : b.base);
    for (int j = 0; j < b.count; j++) {
      const double q = (j + 0.7) / b.count;
      const V3 start = root.lerp(end, is_felt ? 0.537 + 0.463 * q : 0.082 + 0.918 * q);
      const int n = has_tubes ? 3 : 2;
      for (int i = 0; i < n; i++) {
        const double dir = a + PI * (i * 2.0 / n + j * (has_tubes ? 1.0 / 3 : 0.5)) + 0.138 * b.random();
        addKalanchoeLeaf(b, kind, start, dir, q, is_runner ? 0.46 : 1);
      }
    }
    if (!is_katy && !kind.is_scalloped) continue;
    const V3 centre = end + polar(a, 0.076, is_katy ? 0.192 : 0.244);
    b.stem(end, centre, 0.013, 0.008, b.base);
    for (int j = 0; j < (is_katy ? 19 : 11); j++) {
      const double dir = a + golden * j, r = 0.033 * sqrt(double(j));
      const V3 at = centre + polar(dir, r, 0.092 - 0.5 * r);
      b.stem(centre, at, 0.005, 0.008, b.base);
      if (is_katy)
        b.bloom(at, 0.038, b.accent, 4, 1, 0.188, {.axis = polar(dir, r * 4, 1).normalized(), .is_small = true});
      else addBell(b, at, dir, 0.078, b.accent, -1.12, 0.227);
    }
  }
}

}  // namespace

Form outcropForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (isOneOf(f,
              {"vaombe", "macroclada", "capitata", "haworthioides", "bellatula", "rauhii", "albiflora", "divaricata"}))
    return aloe;
  if (isOneOf(f, {"beharensis", "tomentosa", "daigremontiana", "delagoensis", "fedtschenkoi", "blossfeldiana",
                  "synsepala", "orgyalis"}))
    return kalanchoe;
  return nullptr;
}

}  // namespace treegen
