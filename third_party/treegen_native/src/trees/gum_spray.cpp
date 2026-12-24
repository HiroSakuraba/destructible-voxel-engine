// Eucalypt shoots in the second tile of the leaf atlas. Ported from plants/gum-spray.js.
#include "pictures.hpp"

namespace treegen {

double gumSprayScale(const Recipe& p, const LeafProfile& profile) {
  // A graft borrows the blade, not the spacing of the donor's shoots.
  if (!profile.adultLength || profile.blade != p.species || p.leaf_form != "native") return 0;
  return clamp(0.29 * std::sqrt(recipeOf(p.species).height / *profile.adultLength), 1.8, 6);
}

void paintGumSpray(Canvas& canvas, const Recipe& p, const LeafProfile& profile) {
  using std::abs, std::max, std::min;
  const double scale = gumSprayScale(p, profile);
  if (!scale) return;
  Random random(p.seed + 419);
  const int n = canvas.n, side = n / 2;
  const double length = 1 / scale, width = profile.width.value_or(0);
  constexpr double span = 2 * spray_width;
  for (int row = 0; row < side; ++row)
    for (int i = row * n + side; i < (row + 1) * n; ++i) {
      canvas.albedo[4 * i + 3] = 0;
      canvas.height[i] = 0;
    }

  // Sample the first tile so the cutout, veins and wax match the individual leaves.
  const auto column = [side](double u) { return int(std::floor((0.5 + u / span) * side)); };
  const auto stamp = [&](double x, double y, double dx, double dy, bool stem = false) {
    const double len = std::hypot(dx, dy);
    if (!len) return;
    const double radius = stem ? max(0.6 / side, length * 0.018) : len * width;
    const double shade = stem ? 0.68 : 0.78 + 0.36 * random();
    const int left = max(1, column(x + min(0.0, dx) - radius));
    const int right = min(side - 2, column(x + max(0.0, dx) + radius));
    const int low = max(1, int(std::floor((y - radius) * side)));
    const int high = min(side - 2, int(std::ceil((y + dy + radius) * side)));
    for (int row = low; row <= high; ++row) {
      const double v = (row + 0.5) / side - y;
      for (int col = left; col <= right; ++col) {
        const double u = ((col + 0.5) / side - 0.5) * span - x;
        const double along = (u * dx + v * dy) / (len * len);
        const double across = 0.5 + (u * dy - v * dx) / (2 * len * radius);
        if (along < 0 || along >= 1 || across < 0 || across >= 1) continue;
        const int src = int(along * side) * n + int(across * side);
        const uint8_t alpha = stem ? 255 : canvas.albedo[4 * src + 3];
        if (!alpha) continue;
        const int dst = row * n + side + col;
        for (int c = 0; c < 3; ++c) {
          canvas.albedo[4 * dst + c] = toByte(canvas.albedo[4 * src + c] * shade);
          canvas.orm[4 * dst + c] = canvas.orm[4 * src + c];
        }
        canvas.albedo[4 * dst + 3] = alpha;
        canvas.height[dst] = stem ? 0.04f : float(canvas.height[src] * length);
      }
    }
  };

  const double tip = 1 - length, lean = (random() - 0.5) * 0.12;
  stamp(0, 0, lean, tip, true);
  stamp(lean, tip, -lean, length);
  const int ranks = int(rounded(scale * 2));
  for (int j = 0; j < ranks; ++j) {
    const double t = (j + 0.2 + 0.6 * random()) / ranks;
    const double sign = j % 2 ? 1 : -1;
    const double x = lean * t, y = tip * t;
    const double reach = (0.32 - 0.34 * length) * (1 - 0.65 * t * t);
    const double dx = sign * reach * (0.68 + random() * 0.32);
    const double dy = min(tip - y, abs(dx) * (0.5 + random()));
    stamp(x, y, dx, dy, true);
    const int count = int(std::ceil(2 + 6 * std::hypot(dx, dy) / length));
    for (int i = 0; i < count; ++i) {
      const double a = (i + 0.5) / count;
      const double angle = sign * (0.36 + (i % 2 ? 0.56 : -0.56) + 0.68 * (random() - 0.5));
      const double size = length * (0.7 + 0.32 * random());
      const double base = x + dx * a;
      const double limit = max(0.0, spray_width - abs(base) - size * width);
      const double lateral = clamp(size * std::sin(angle), -limit, limit);
      stamp(base, y + dy * a, lateral, std::sqrt(size * size - lateral * lateral));
    }
  }
}

}  // namespace treegen
