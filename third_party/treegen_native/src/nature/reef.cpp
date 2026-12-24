// Corals and sponges. Ported from nature/reef.js.
#include "nature/coral.hpp"
#include "nature/forms.hpp"

namespace treegen {

using std::cos, std::pow, std::sin, std::sqrt;

namespace {

// Tube and barrel sponges: hollow, with a lip.
void chimneys(Brush& b) {
  const bool is_barrel = b.form == "barrelSponge";
  const double lip = is_barrel ? 0.083 : 0.139;
  const int cols = is_barrel ? (b.close ? 128 : 84) : b.close ? 31 : 18;
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + i * golden, q = sqrt(double(i) / b.count), r = b.width * (0.83 + 0.24 * b.rng());
    const double h = (1 - 0.35 * q) * (0.68 + 0.32 * b.rng());
    const V3 root = polar(a, r * sqrt(double(i)) * 1.41), lean = polar(a, q * h * 0.47, h);
    // `inner` goes from 0 on the outside to 1 on the inside.
    const auto point = [&](double t, double u, double inner) {
      const double theta = u * tau;
      const double ripple =
          is_barrel ? 0.12 * cos(17 * theta + 2 * t) + 0.041 * sin(39 * theta + t) : 0.028 * cos(7 * theta + 2 * t);
      const double k = t * (1 + 0.027 * cos(theta * 3 + i) + 0.013 * sin(theta * 5 + b.phase));
      const double wide = r * (is_barrel ? 0.81 + 0.29 * sin(PI * t) : 0.942 + 0.13 * cos(5 * t));
      return root + lean * k + polar(theta) * (wide * (1 + ripple - inner * lip * (1 + 1.18 * (1 - t))));
    };
    for (const bool is_inside : {false, true})
      b.patch(b.close ? 24 : 16, cols, 3, [&](double u, double t) -> Brush::Dot {
        const double vein = 0.112 * cos(tau * u * 11 + 1.64 * t) + 0.067 * sin(u * tau * 15 - t);
        return {point(t, u, is_inside), b.base.lerp(b.accent, clamp(pow(t, 5) + 0.26 * t + vein)) *
                                            (is_inside ? 0.094 + 0.52 * pow(t, 6) : 0.45 + 0.65 * sqrt(t))};
      }, true);
    b.patch(
        4, cols, 3, [&](double u, double t) -> Brush::Dot { return {point(1, u, t), b.accent * (1 - 0.39 * t)}; },
        true);
    b.bead(root, r * 0.81, r * 0.071, b.base * 0.109);
  }
}

void brain(Brush& b) {
  const CoralChannels channels(b.p.seed, b.count);
  b.patch(b.close ? 168 : 96, b.close ? 352 : 220, 3, [&](double u, double t) -> Brush::Dot {
    const double a = u * tau + b.phase, latitude = t * PI * 0.582, k = channels(u, t);
    const double r =
        b.width * (1 + 0.061 * k + 0.072 * cos(5 * a) * sin(latitude) + 0.043 * cos(9 * a + 10 * t) * sin(latitude));
    return {polar(a, r * (sin(latitude) + 0.001), (0.28 + cos(latitude)) * r * 0.87),
            b.base.lerp(b.accent, k) * (0.73 + 0.29 * cos(latitude) + 0.12 * k)};
  }, true);
}

// A branch of a staghorn or table coral, which forks as often as `level` says.
void addBranch(Brush& b, const V3& from, const V3& dir, double length, double r, int level) {
  const V3 bend = polar(b.rng() * tau, length * 0.111);
  const auto path = [&](double t) { return from + dir * (t * length) + bend * sin(PI * t); };
  b.sweep(path, [&](double t) { return r * (1 - (level ? 0.38 : 0.79 * pow(t, 6)) * t); }, b.base,
          {.rows = b.close ? 9 : 6, .cols = b.close ? 9 : 6, .tile = 3,
           .paint = [&](double t, double a, const Colour& c, const V3&) {
             return c.lerp(b.accent, level ? 0.081 * t : t * t) * (0.73 + 0.41 * t + 0.093 * cos(a * 5 + t));
           }});
  if (!level) return;
  const int many = level == 2 ? 5 : 3;
  for (int j = 0; j < many; j++) {
    const double turned = j * golden + dir.x * 17 + b.random() * 0.65;
    const V3 side = polar(turned, j ? 0.934 : 0.39, (b.form == "table" ? 1.7 : 0.48) + b.rng() * 0.56);
    const double reach = length * (0.36 + 0.39 * b.rng()), thick = r * (0.54 + 0.18 * b.rng());
    addBranch(b, path(j ? 0.26 + 0.66 * j / many : 1), (side + dir * 0.46).normalized(), reach, thick, level - 1);
  }
}

void staghorn(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, k = sqrt(double(i) / b.count);
    const V3 dir = polar(a, k, 0.94 + 0.27 * b.random()).normalized();
    addBranch(b, polar(a, k * 0.29), dir, 0.41 + 0.25 * b.rng(), b.width, 2);
  }
}

// Arms from one foot, which carry a plate of small branches.
void tableCoral(Brush& b) {
  const double w = b.width;
  b.stem({}, {0, 0.49, 0}, 0.123, 0.051, b.base * 0.59, {.cols = 12});
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, span = 0.43 + 0.22 * b.rng();
    const V3 foot{0, i * 0.024, 0}, tip = foot + polar(a) * span + upward * (0.42 + 0.12 * b.rng());
    b.stem(foot, tip, 0.089, 0.059, b.base, {.cols = 9});
    for (int j = 0; j < 19; j++) {
      const double dir = a + golden * j, reach = (0.24 + 0.284 * b.rng()) * (0.76 + 0.21 * cos(dir - a));
      const V3 end = tip + polar(dir) * reach + upward * 0.056;
      b.stem(tip, end, w * 0.86, w * 0.47, b.base);
      for (int s = 1; s < 7; s++)
        addBranch(b, tip.lerp(end, s / 6.0), polar(dir, 0.31, 1), 0.061 + 0.058 * b.rng(), w * 0.469, 0);
    }
  }
}

// A flat net: rows of knots, each of which hangs on one of the row before.
void seaFan(Brush& b) {
  const double turned = -0.15 + 0.34 * sin(b.phase);
  const V3 plane = polar(turned), side = polar(turned + PI / 2), root{0, 0.122, 0};
  b.stem({}, root, 0.049, 0.033, b.base);
  std::vector<V3> last{root};
  for (int j = 1; j <= 21; j++) {
    std::vector<V3> row;
    const int n = j * 3 + 1;
    for (int i = 0; i < n; i++) {
      const double u = (i + 0.21 * b.random()) / (n - 1), a = (u - 0.5) * 2.368;
      const double h = (j + 0.38 * b.random()) / 21 * (0.975 + 0.063 * sin(17 * u + b.phase) + 0.057 * cos(23 * u));
      const V3 at =
          root + plane * (sin(a) * h * 0.773) + upward * (h * cos(a)) + side * (h * 0.081 * sin(11 * u + 3 * h));
      const Colour tint = b.base.lerp(b.accent, 0.72 * h * h + 0.19 * b.rng());
      const double r = b.width * (0.17 + 0.37 * pow(1 - h, 4)), thick = i % 7 ? r : 1.26 * r;
      b.stem(last[size_t(rounded(clamp(u) * double(last.size() - 1)))], at, thick, thick * 0.87, tint,
             {.cols = b.close ? 7 : 4});
      if (i > 0 && b.rng() > 0.31) b.stem(row.back(), at, r * 0.63, r * 0.54, tint, {.cols = 4});
      if (j == 21) b.stem(at, at + upward * (0.027 + 0.056 * b.rng()), r, r * 0.11, b.accent, {.cols = 5});
      row.push_back(at);
    }
    last = std::move(row);
  }
}

// Balls of grapes.
void bubbleCoral(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, k = sqrt(double(i) / b.count), r = b.width * (0.91 + 0.25 * b.rng());
    const V3 centre = polar(a, k * 0.467, 0.321 * (1 - k * k) + 0.148);
    b.bead(centre, r * 1.15, 0.19, b.base);
    for (int j = 0; j < 42; j++) {
      const double y = 1 - j / 42.0;
      const V3 d = polar(j * golden, sqrt(1 - y * y), y);
      const double h = r * (0.72 + 0.25 * b.random());
      b.bead(centre + d * (r * 1.14), r * 0.37, h, b.base.lerp(b.accent, 0.54 + 0.42 * b.rng()),
             {.axis = d, .rows = b.close ? 9 : 6, .cols = b.close ? 13 : 8});
    }
  }
}

// Wavy plates around a middle.
void lettuceCoral(Brush& b) {
  for (int i = 0; i < b.count; i++) {
    const double a = b.phase + golden * i, k = sqrt(double(i) / b.count), r = b.width * (0.91 + 0.25 * b.rng());
    const V3 root = polar(a, k * 0.287, k * 0.07);
    b.patch(b.close ? 21 : 14, b.close ? 48 : 29, 3, [&](double u, double t) -> Brush::Dot {
      const double ripple = 0.131 * sin(21 * u + i) + 0.062 * sin(45 * u + 3 * t);
      const double reach = r * (0.031 + t * (0.34 + 0.799 * k) + t * ripple);
      return {
          root + polar(a + (u - 0.5) * 2.136) * reach + upward * (r * (1.33 - k * 0.91 + ripple) * t * t + 0.127 * t),
          b.base.lerp(b.accent, pow(t, 7)) * (0.57 + 0.43 * t)};
    });
  }
}

}  // namespace

Form reefForm(const Row& nature) {
  if (!nature.is("collection", "reef")) return nullptr;
  const std::string_view f = nature.text("form");
  if (f == "brain") return brain;
  if (f == "fan") return seaFan;
  if (f == "tube" || f == "barrelSponge") return chimneys;
  if (f == "staghorn") return staghorn;
  if (f == "table") return tableCoral;
  return f == "bubble" ? bubbleCoral : lettuceCoral;
}

}  // namespace treegen
