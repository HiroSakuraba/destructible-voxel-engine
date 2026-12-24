// Berries and the herbs of the kitchen. Ported from nature/edible.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin, std::sqrt;

namespace {

// Teeth along the margin of a leaf.
double notch(double t, int n) { return 1 - 0.14 * square(0.5 + 0.5 * sin(n * tau * t)); }

// --- Berries ----------------------------------------------------------------

// Built around its attachment point: a core with drupelets or seeds.
void addFruit(Brush& b, const V3& at, double r) {
  const std::string_view f = b.form;
  const Colour c = b.accent.lerp(Colour("#ced475"), pow(b.rng(), 6) * 0.75);
  const bool is_raised = f == "cloudberry", is_strawberry = f == "woodberry", is_striped = f == "gooseberry";
  const bool is_compound = is_raised || f == "raspberry" || f == "blackberry";
  const double h = r * (is_strawberry ? 1.21 : f == "blackberry" ? 1.29 : is_raised ? 0.81 : 1.04);
  const int dir = is_raised ? 1 : -1;
  const V3 centre = at + upward * (h * dir);
  const auto shape = [=](double z, double) {
    return is_strawberry ? 0.95 + 0.39 * z : is_compound ? 0.92 - 0.12 * dir * z : 1;
  };
  BeadStyle core{.rows = b.close ? 9 : 6, .cols = is_striped ? (b.close ? 48 : 24) : b.close ? 14 : 9, .shape = shape};
  core.paint = [=](double t, double a, const Colour& tone, const V3&) {
    return tone * ((0.58 + 0.6 * t) * (is_striped ? 1 + 0.36 * cos(a * 12) : 1));
  };
  b.bead(centre, r * (is_compound ? 0.86 : 1), h, c, core);
  const int seeds = is_raised ? 14 : is_compound ? 30 : is_strawberry ? 37 : 0;
  for (int j = 0; j < seeds; j++) {
    const double z = (j + 0.5) * 2 / seeds - 1, size = r * (is_raised ? 0.466 : is_strawberry ? 0.058 : 0.34);
    const double reach = r * sqrt(1 - z * z) * shape(z, 0) * (is_compound ? 0.78 : 1);
    b.bead(centre + polar(j * golden + b.phase) * reach + upward * (h * z), size, size * (is_strawberry ? 1.38 : 1.08),
           is_strawberry ? Colour("#efc271") : b.varied(c, 0.64), {.rows = b.close ? 5 : 3, .cols = b.close ? 7 : 5});
  }
  if (!seeds) return b.bead(centre - upward * h, r * 0.17, r * 0.12, Colour("#593328"), {.rows = 3, .cols = 5});
  for (int j = 0; j < 5; j++)
    b.blade(at, j * tau / 5 + b.phase, 0.81 * r, dir * r * 0.32, 0.225 * r, b.base,
            {.rows = 4, .cols = 2, .arch = r * 0.19});
}

void berries(Brush& b) {
  const std::string_view f = b.form;
  const double w = b.width;
  const bool is_blackberry = f == "blackberry", is_cane = is_blackberry || f == "raspberry";
  const bool is_woodberry = f == "woodberry", is_cloudberry = f == "cloudberry", is_low = is_woodberry || is_cloudberry;
  const bool is_currant = f == "redcurrant" || f == "blackcurrant", is_cranberry = f == "cranberry";
  const bool is_lobed = is_currant || f == "gooseberry" || is_cloudberry;
  const Colour wood = b.base.lerp(Colour("#7c4932"), is_low ? 0.18 : 0.8);
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, q = sqrt((i + 0.2) / b.count), h = 0.71 + b.rng() * 0.36;
    const auto path = [&](double t) {
      const double angle = a + 0.19 * sin(t * 4 + i);
      if (is_cranberry) return polar(angle, 0.14 + 1.66 * t, 0.064 + 0.104 * sin(t * PI) + 0.036 * sin(i + t * 12));
      return polar(angle, is_low ? q * (0.49 + 0.68 * t) : 0.093 * q + q * pow(t, 1.37) * (is_blackberry ? 1.33 : 0.78),
                   h * t * (1 - (is_cane ? q * q * t * (is_blackberry ? 0.88 : 0.53) : 0.22 * q)));
    };
    b.sweep(path, [&](double t) { return (is_low ? 0.021 : is_cranberry ? 0.012 : 0.013) * (1 - 0.58 * t); }, wood,
            {.rows = b.close ? 17 : 11, .cols = 6});
    const int n = is_low ? 1 : is_cranberry ? 16 : is_cane ? 10 : 8;
    for (int j = 0; j < n; j++) {
      const double dir = a + golden * j + i * 0.74;
      const V3 from = path(is_low ? 1 : 0.085 + 0.89 * (j + 0.4) / n);
      const V3 at = from + polar(dir) * (is_low ? 0.046 : is_cranberry ? 0.017 : w * 0.83) + upward * 0.033;
      b.stem(from, at, 0.0048, 0.0036, b.base);
      const int side = is_cane || is_woodberry ? 1 : 0;  // three leaflets or one leaf
      for (int k = -side; k <= side; k++) {
        const double size = w *
                            (is_cane        ? 0.76
                             : is_cranberry ? 1.41
                                            : 1) *
                            (1 - 0.15 * abs(k)) * (0.81 + 0.33 * b.rng());
        const double rise = size * (0.42 + 0.96 * b.random());
        LeafStyle leaf{.rows = b.close ? 18 : 10, .cols = b.close ? 6 : 4, .arch = 0.44 * size, .fold = 0.21,
                       .twist = b.random() * 0.46, .power = is_lobed ? 0.49 : 0.68, .flare = is_woodberry ? 0.64 : 0,
                       .ripple = is_cranberry ? 0 : 0.06};
        if (is_lobed)
          leaf.edge = [](double t, double x) {
            return (1 + 0.21 * sin(t * 5 * PI + 0.7)) * (1 + 0.18 * abs(x)) * notch(t, 7);
          };
        else if (!is_cranberry) leaf.edge = [](double t, double) { return notch(t, 9); };
        b.blade(at, dir + k * 1.11, size * (is_lobed ? 2.03 : is_cranberry ? 3.3 : 2.45), rise, size, b.base, leaf);
      }
      if ((is_blackberry || f == "gooseberry") && j > 0)
        b.stem(from, from + polar(dir + PI) * 0.028 + upward * -0.019, 0.007, 0.0004, wood);
      if (is_low || j < 2 || (is_cranberry ? j % 5 != 0 : j % 3 != 0)) continue;
      const V3 tip = from + polar(dir + 1.8) * (is_cranberry ? 0.124 : is_cane ? 0.281 : 0.189) +
                     upward * (is_cranberry ? 0.115 : -0.047);
      b.stem(from, tip, 0.0044, 0.0027, b.base);
      if (!is_currant) {
        addFruit(b, tip, is_cranberry ? 0.077 : is_cane ? 0.058 : 0.042);
        continue;
      }
      const int many = f == "redcurrant" ? 9 : 6;
      const V3 end = tip + upward * (-0.026 * many);
      b.stem(tip, end, 0.003, 0.0015, b.base);
      for (int k = 0; k < many; k++) {
        const V3 root = tip.lerp(end, double(k) / many), hangs = root + polar(k * golden) * 0.033;
        b.stem(root, hangs, 0.0022, 0.0015, b.base);
        addFruit(b, hangs, 0.03 - 0.00076 * k);
      }
    }
    if (!is_low) continue;
    if (is_cloudberry)
      b.blade(path(0.43), a - 1.09, 0.39, 0.2, 0.205, b.base,
              {.rows = 14, .fold = 0.28, .power = 0.49,
               .edge = [](double t, double) { return 1 + 0.238 * sin(t * 5 * PI + 0.7); }});
    const V3 from = path(0.57), tip = from + polar(a + 0.87) * 0.365 + upward * (is_cloudberry ? 0.398 : 0.056);
    b.stem(from, tip, 0.016, 0.009, b.base);
    if (i % 4 == 1) b.bloom(tip, 0.156, Colour("#fff7dd"), 5, 1, 0.18);
    else addFruit(b, tip, is_cloudberry ? 0.134 : 0.127);
  }
}

// --- Kitchen ----------------------------------------------------------------

// Lace-like umbels and globe heads use separate spokes with tiny flowers.
void addUmbel(Brush& b, const V3& at, double r, bool is_ball, int n) {
  for (int k = 0; k < n; k++) {
    const double y = is_ball ? 1 - 1.82 * k / n : 0.51 - 0.21 * k / n;
    const V3 d = polar(k * golden, is_ball ? sqrt(1 - y * y) : sqrt((k + 1.0) / n), y), tip = at + d * r;
    b.stem(at, tip, 0.021 * r, 0.009 * r, b.base, {.cols = 4});
    if (is_ball)
      b.bead(tip, r * 0.154, r * 0.305, b.varied(b.accent),
             {.axis = d, .rows = 4, .cols = b.close ? 7 : 5, .shape = [](double z, double) { return 1 + 0.28 * z; }});
    for (int j = 0; !is_ball && j < 6; j++)
      b.bead(tip + polar(j * golden) * (0.036 * r * sqrt(double(j))) + upward * (r * 0.049), 0.048 * r, 0.054 * r,
             b.varied(b.accent), {.rows = 3, .cols = 4});
  }
}

// The finely cut leaves of dill, and the threefold ones of parsley and coriander.
void addCutLeaves(Brush& b, const Brush::Path& path, double a) {
  const bool is_dill = b.form == "dill";
  for (int j = 0; j < (is_dill ? 6 : 3); j++) {
    const V3 from = path(0.29 + 0.214 * j * (is_dill ? 0.56 : 1));
    const double dir = a + golden * j, length = is_dill ? 0.247 : 0.158;
    const V3 end = from + polar(dir) * length + upward * (length * 0.61);
    b.stem(from, end, 0.006, 0.0024, b.base);
    if (is_dill) {
      for (const int side : {-1, 1})
        for (int k = 0; k < 9; k++)
          b.blade(from.lerp(end, (k + 1) / 10.0), dir + side * (0.92 - k * 0.04), 0.133 - 0.006 * k, 0.065, b.width,
                  b.base, {.rows = 4, .cols = 2, .arch = 0.014, .twist = side * 0.63});
      continue;
    }
    for (int k = -1; k <= 1; k++) {
      const double size = b.width * (1 - 0.181 * abs(k));
      b.blade(end, dir + k * 1.31, 2.22 * size, 0.49 * size, size, b.base,
              {.rows = b.close ? 21 : 14, .cols = 4, .fold = 0.36, .twist = b.random() * 0.61, .power = 0.57,
               .flare = 0.51, .ripple = 0.114,
               .edge = [](double t, double) { return (0.67 + 0.39 * cos(t * 6 * PI - 1.47)) * notch(t, 8); }});
    }
  }
}

// Mint, sage, thyme and basil: leaves in pairs, and spikes of flowers on two of three shoots.
void addPairedLeaves(Brush& b, int i, const Brush::Path& path, double a) {
  const bool is_mint = b.form == "mint", is_sage = b.form == "sage", is_thyme = b.form == "thyme";
  const bool has_spike = (is_mint || is_sage || is_thyme) && i % 3 != 2;
  const int pairs = is_thyme ? 10 : is_mint ? 8 : 6;
  for (int j = 0; j < pairs; j++) {
    const double t = (j + 0.89) / (pairs + (has_spike ? 2 : 0)), size = b.width * (0.63 + 0.54 * sin(t * PI));
    for (const double side : {0.0, PI}) {
      const double rise = size * (1.13 - t + b.random() * 0.59);
      LeafStyle leaf{.rows = b.close ? 18 : 12, .cols = 6, .arch = size * (is_sage ? 0.49 : 0.95),
                     .fold = is_mint ? 0.29 : -0.19, .twist = b.random() * 0.37, .power = is_sage ? 0.44 : 0.72,
                     .flare = is_sage ? 0.45
                            : is_mint ? -0.69
                                      : 0,
                     .ripple = is_mint ? 0.078
                             : is_sage ? 0.049
                                       : 0.033};
      if (is_mint) leaf.edge = [](double along, double) { return notch(along, 8); };
      leaf.paint = [&](double, double x, const Colour& c) {
        return c.lerp(b.base * 1.63, clamp(0.21 - 0.54 * abs(x)));
      };
      b.blade(path(t), a + side + PI * j / 2,
              size * (is_sage    ? 4.12
                      : is_thyme ? 2.53
                                 : 2.92),
              rise, size, b.base, leaf);
    }
  }
  for (int j = 0; has_spike && j < (is_thyme ? 9 : 29); j++) {
    const V3 d = polar(a + j * golden, 0.86, 0.51);
    const double size = is_sage ? 0.016 : is_thyme ? 0.014 : 0.01;
    b.bead(path(1 - (is_thyme ? 0.006 : 0.0065) * j) + d * (size * 0.79), size, size * (is_sage ? 2 : 1.26),
           b.varied(b.accent),
           {.axis = d, .rows = 4, .cols = 5, .shape = [](double z, double) { return 1 + 0.37 * z; }});
  }
}

void kitchen(Brush& b) {
  const std::string_view f = b.form;
  const bool is_dill = f == "dill", is_thyme = f == "thyme", is_chives = f == "chives", is_parsley = f == "parsley";
  const bool is_coriander = f == "coriander", is_umbel = is_parsley || is_coriander;
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, q = sqrt((i + 0.1) / b.count);
    const double h = (1 - q * (is_thyme ? 0.57 : 0.38)) * (0.79 + 0.36 * b.rng());
    const double reach = q * (is_thyme ? 0.98 : is_chives ? 0.52 : is_umbel ? 0.624 : is_dill ? 0.26 : 0.5);
    const Brush::Path path = [&](double t) {
      return polar(a + 0.16 * sin(t * 5 + i), reach * (0.19 + 0.81 * pow(t, 1.56)),
                   h * t * (is_chives ? 1 - 0.42 * q * t : 1));
    };
    const double girth = is_chives ? b.width : is_umbel ? 0.009 : is_thyme ? 0.006 : 0.012;
    b.sweep(path, [&](double t) { return girth * (1 - (is_chives ? 0.995 * pow(t, 7) : 0.7 * t)); },
            is_thyme ? Colour("#8b663f") : b.varied(b.base), {.rows = b.close ? 12 : 8, .cols = is_chives ? 6 : 5});
    const V3 tip = path(1);
    if (is_parsley || (is_coriander && i % 2 == 1))
      b.blade(tip, a, 2.14 * b.width, 0.89 * b.width, b.width, b.base,
              {.rows = 14, .fold = 0.38, .power = 0.53,
               .edge = [](double t, double) { return 0.68 + 0.27 * cos(t * 6 * PI - 1.61); }});
    if (is_chives) {
      if (i % 9 == 0) addUmbel(b, tip, 0.057, true, 53);
      continue;
    }
    if (is_dill || (is_coriander && i % 2 == 0)) addUmbel(b, tip, is_dill ? 0.176 : 0.102, false, is_dill ? 20 : 11);
    if (is_dill || is_umbel) addCutLeaves(b, path, a);
    else addPairedLeaves(b, i, path, a);
  }
}

}  // namespace

Form edibleForm(const Row& nature) {
  return nature.is("collection", "berries") ? berries : nature.is("collection", "kitchen") ? kitchen : nullptr;
}

}  // namespace treegen
