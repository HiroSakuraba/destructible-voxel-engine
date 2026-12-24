// Flowers of Madagascar: star orchids, the polka dot plant and crowns of thorns. Ported from
// nature/madagascar-flowers.js.
#include "nature/forms.hpp"

namespace treegen {

using std::abs, std::cos, std::pow, std::sin;

namespace {

const Colour ivory("#fffbea"), pollen("#f6b82e");

// One dorsal sepal, two lateral sepals, two petals, a lip and a column. The nectar spur originates behind the lip and
// curves down under gravity.
void addStar(Brush& b, const V3& at, double a, double r, double spur) {
  const bool is_erect = b.form == "eburneum", is_warm = b.form == "viguieri", is_small = b.form == "citrata";
  const bool is_broad = b.form == "magdalenae";
  const V3 axis = polar(a, 1, is_small ? -0.23 : 0.171).normalized(), side = polar(a + PI / 2),
           vertical = side.cross(axis);
  constexpr double angles[] = {0, -2.39, 2.39, -1.24, 1.24, PI};
  for (int i = 0; i < 6; i++) {
    const bool is_lip = i == 5, is_petal = i > 2 && !is_lip;
    const double angle = angles[i] + (is_erect ? PI : 0);
    const double wide = is_lip                  ? (is_small ? 0.35 : 0.466)
                        : is_warm               ? 0.077
                        : is_small              ? 0.304
                        : is_broad && is_petal  ? 0.418
                        : is_erect              ? 0.108
                                                : 0.149;
    const double span = is_lip && (is_erect || is_warm) ? 0.854 : i > 2 ? 0.79 : 1;
    LeafStyle petal{.tile = 2, .arch = r * (is_lip ? -0.13 : 0.11), .fold = is_lip ? 0.514 : 0.157,
                    .twist = is_lip ? 0 : 0.191 * sin(angle), .power = is_lip || is_small ? 0.582 : 1.16,
                    .flare = is_lip ? 0.71 : is_small ? 0.37 : -0.31, .axis = axis};
    if (is_lip)
      petal.paint = [&](double t, double, const Colour& c) {
        return c.lerp(is_warm ? b.accent : pollen, pow(1 - t, 5));
      };
    b.blade(at, vertical * cos(angle) + side * sin(angle), r * span,
            r * (is_lip     ? 0.483
                 : is_petal ? 0.124
                            : -0.121),
            r * wide, is_lip ? ivory : b.accent, petal);
  }
  b.bead(at + axis * (0.143 * r), 0.107 * r, 0.179 * r, ivory, {.axis = axis, .rows = 6, .cols = 8});
  b.sweep(
      [&](double t) {
        return at + axis * (-r * 0.521 * sin(PI * t)) + side * (spur * 0.139 * sin(5.92 * t)) +
               upward * (-spur * pow(t, 1.28));
      },
      [&](double t) { return r * (0.063 - 0.041 * t); }, b.accent.lerp(ivory, 0.61),
      {.rows = 16, .cols = 5, .tile = 2});
}

void starOrchids(Brush& b) {
  const std::string_view f = b.form;
  const bool is_tiny = f == "citrata", is_chain = is_tiny || f == "fastuosa" || f == "articulata",
             is_fan = f == "leonis";
  const bool is_erect = f == "eburneum", is_low = f == "magdalenae";
  const int leaves = is_fan ? 7 : is_chain ? 6 : is_erect ? 15 : 11;
  const V3 top = upward * (is_chain ? 0.101 : is_fan || is_low ? 0.22 : 0.556);
  b.stem({}, top, 0.031, 0.023, b.base);
  for (int i = 0; i < leaves; i++) {
    const double q = double(i) / leaves;
    const double dir =
        b.phase + i % 2 * PI + 0.265 * b.random() + 0.24 * sin(i * 0.7) + (is_erect || f == "articulata" ? 1.09 : 0);
    const double length = (is_chain ? 0.381 : is_fan ? 0.424 : 0.562) * (1 - 0.48 * q * q + 0.11 * b.random());
    b.blade(top * (0.126 + 0.874 * q), dir, length, length * (q * (is_fan ? 1.67 : 1.14) - (is_chain ? 0.437 : 0.235)),
            length * (is_chain ? 0.302 : is_fan ? 0.231 : 0.142), b.base,
            {.rows = 14, .arch = length * (is_fan ? 0.36 : 0.244), .fold = 0.39, .twist = 0.266 * b.random(),
             .power = is_fan ? 0.759 : 0.326, .flare = is_fan ? -0.448 : is_chain ? 0.43 : 0.107});
  }
  const V3 start = top * (is_chain ? 0.402 : 0.758);
  const double reach = is_tiny ? 0.26 : is_chain ? 0.433 : is_fan ? 0.353 : is_erect ? 0.494 : 0.479;
  const double rise = is_tiny ? -0.697 : is_chain ? -0.45 : is_low ? -0.083 : is_erect ? 0.551 : 0.19;
  const double spur = f == "sesquipedale" ? 0.578
                      : f == "articulata" ? 0.297
                      : is_tiny           ? 0.053
                      : is_fan            ? 0.296
                      : is_erect          ? 0.104
                                          : 0.214;
  for (int j = 0; j < (is_tiny ? 3 : is_chain || is_erect ? 2 : 1); j++) {
    const double a = b.phase + 1.19 + j * 2.32 + (is_low ? 1.786 : 0);
    const auto path = [&](double t) {
      return start + polar(a, reach * pow(t, 0.786) + 0.121 * sin(PI * t), rise * t + 0.181 * sin(PI * t));
    };
    b.sweep(path, [](double t) { return 0.014 - 0.008 * t; }, b.base, {.rows = 15, .cols = 6});
    for (int i = 0; i < b.count; i++) {
      const V3 at = path(1 - double(i) / b.count * (is_chain ? 0.873 : is_erect ? 0.734 : 0.486));
      const double facing = a + (i % 2 ? 1 : -1) * ((is_tiny ? 0.735 : 0.518) + 0.204 * b.random());
      const V3 centre = at + polar(facing, 0.052, 0.016);
      b.stem(at, centre, 0.006, 0.008, b.base);
      addStar(b, centre, facing, b.width * (1 + 0.072 * b.random()), spur);
    }
  }
}

// Pairs of leaves with pink spots between green veins.
void polkaDots(Brush& b) {
  for (int k = 0; k < b.count; k++) {
    const double a = b.phase + k * golden;
    const V3 end = polar(a, 0.423 * k / b.count, 0.733 - 0.42 * k / b.count);
    b.stem({}, end, 0.012, 0.007, b.base);
    for (int j = 0; j < 6; j++) {
      const double length = b.width * (1 + 0.18 * b.random());
      for (const double side : {0.0, PI})
        b.blade(end * (0.143 + 0.17 * j), a + side + j * PI / 2, length, length * (0.11 + 0.12 * j), length * 0.318,
                b.base,
                {.rows = 19, .cols = 20, .arch = 0.048, .twist = 0.37 * b.random(),
                 .paint = [&](double t, double x, const Colour& c) {
                   if (abs(x) < 0.065) return c;
                   const double spot =
                       cos(t * 33 + 5 * x + sin(x * 13)) * sin(x * 14 + t * 12) + 0.32 * sin(x * 17 + t * 7);
                   return c.lerp(b.accent, spot > 0.225 ? 0.93 : 0.06);
                 }});
    }
  }
}

// Ribbed stems, most of them with thorns, and flowers of two round bracts.
void crownOfThorns(Brush& b) {
  const bool is_jewel = b.form == "leuconeura", is_pink = b.form == "lophogona", is_spiny = b.form == "milii";
  const bool has_thorns = is_jewel || is_pink || is_spiny;
  const int stems = is_jewel ? 1 : is_pink ? 3 : b.count;
  const Colour wood(is_jewel || is_pink ? "#866950" : is_spiny ? "#725344" : "#713f2b");
  for (int i = 0; i < stems; i++) {
    const double a = b.phase + i * golden, share = double(i) / stems;
    const auto path = [&](double t) {
      return polar(a, share * (is_spiny ? 0.558 : 0.423) * t + 0.038 * sin(t * 5.64),
                   t * (0.826 - 0.29 * share + 0.061 * sin(i * 11)));
    };
    const double r = is_jewel ? 0.053 : is_pink ? 0.031 : is_spiny ? 0.021 : 0.013;
    SweepStyle skin{.rows = 21, .cols = 10};
    skin.sculpt = [](const V3& at, const V3& centre, double t, double angle) {
      return centre.lerp(at, 1 + 0.163 * cos(5 * angle + 0.89 * t) + 0.064 * sin(37 * t));
    };
    skin.paint = [](double t, double angle, const Colour& c, const V3&) {
      return c * (0.95 + 0.24 * cos(5 * angle) + 0.14 * cos(63 * t));
    };
    b.sweep(path, [&](double t) { return r * (1 - 0.61 * pow(t, 11)); }, wood, skin);
    for (int j = 0; has_thorns && j < 32; j++) {
      const V3 d = polar(a + j * golden, 1, 0.38), at = path(j / 34.0) + d * (r * 0.73);
      b.stem(at, at + d * (is_spiny ? 0.065 : 0.026), 0.006, 0.00019, wood, {.cols = 4});
    }
    const int leaves = is_jewel || is_pink ? b.count : is_spiny ? 11 : 17;
    for (int j = 0; j < leaves; j++) {
      const double t = double(j) / leaves, dir = a + (has_thorns ? j * golden : j % 2 * PI + PI * 0.5 * (j / 2));
      const double q = is_jewel ? 0.45 : is_pink ? 0.611 : is_spiny ? 0.67 : 0.29;
      const V3 root = path(q + (1 - q) * (has_thorns ? t : 2.0 * (j / 2) / leaves));
      const double length = b.width * (1 + 0.14 * b.random() - 0.33 * pow(t, 4));
      const V3 at = root + polar(dir, length * 0.239, length * (0.51 * t - 0.16));
      b.stem(root, at, 0.006, 0.004, is_jewel ? wood : b.base);
      LeafStyle leaf{.rows = is_jewel ? 22 : 10, .cols = is_jewel ? 12 : 6, .arch = 0.172 * length, .power = 0.677,
                     .flare = 0.589};
      if (is_jewel)
        leaf.paint = [&](double s, double x, const Colour& c) {
          const bool is_vein = abs(x) < 0.068 || cos((s - abs(x) * 0.186) * PI * 16) > 0.86;
          return is_vein ? c.lerp(b.accent, 0.776 - 0.5 * abs(x)) : c;
        };
      b.blade(at, dir, length, length * (t * 1.318 - 0.517),
              length * (is_jewel  ? 0.184
                        : is_pink ? 0.162
                                  : 0.296),
              b.base, leaf);
    }
    for (int j = 0; !is_jewel && j < (is_pink ? 12 : 5); j++) {
      const double dir = a + golden * j, reach = 0.065 + 0.036 * b.random();
      const V3 from = path(0.972), end = from + polar(dir, reach, 0.059 + 0.047 * b.random());
      b.stem(from, end, 0.005, 0.004, b.base);
      const V3 axis = polar(dir, 0.69, 0.738).normalized();
      for (const int sign : {-1, 1})
        b.bead(end + polar(dir + PI * 0.5) * (sign * 0.024), 0.035, 0.006, b.accent,
               {.axis = axis, .rows = 4, .cols = 10, .tile = 2});
      b.bead(end + axis * 0.006, 0.012, 0.012, pollen, {.rows = 4, .cols = 6});
    }
  }
}

}  // namespace

Form madagascarFlowerForm(const Row& nature) {
  const std::string_view f = nature.text("form");
  if (isOneOf(f, {"sesquipedale", "eburneum", "leonis", "magdalenae", "citrata", "articulata", "fastuosa", "viguieri"}))
    return starOrchids;
  if (f == "hypoestes") return polkaDots;
  return isOneOf(f, {"milii", "leuconeura", "lophogona", "geroldii"}) ? crownOfThorns : nullptr;
}

}  // namespace treegen
