// Paints and models the shoots of conifers. Ported from conifer.js.
#include "conifer.hpp"

#include <limits>

#include "pictures.hpp"

namespace treegen {

using std::abs, std::max, std::min, std::sqrt;

ConiferShoot coniferShoot(const Recipe& recipe, const LeafProfile& profile, int tile) {
  if (profile.branchlet) return branchletShoot(recipe, profile, tile);
  return profile.pine ? pineShoot(recipe, profile, tile) : spruceShoot(recipe, profile, tile);
}

void ConiferShoot::thin(size_t count, size_t size) {
  const size_t groups = needles.size() / size;
  if (groups <= count) return;
  for (size_t i = 0; i < count; i++)
    for (size_t k = 0; k < size; k++) needles[i * size + k] = needles[i * groups / count * size + k];
  needles.resize(count * size);
}

// --- Model --------------------------------------------------------------------

void meshConifer(Surfaces& brush, const ConiferShoot& shoot, const ShootCard& card) {
  static const Colour wood("#825036"), bud_colour("#ad7244");
  const auto& [base, dir, side, axis, length, green] = card;
  const double scale = length / shoot.length;
  const auto world = [&](const V3& v) {
    return base + dir * (v.y * scale) + side * (v.x * scale) + axis * (v.z * scale);
  };
  for (const auto& [a, b, radius, is_green] : shoot.stems)
    brush.tube(world(a), world(b), radius * scale, radius * scale * 0.86, is_green ? green : wood, 4);
  for (const auto& bud : shoot.buds) {
    const V3 foot = world(bud.base), direction = (world(bud.base + bud.direction) - foot).normalized();
    const double radius = bud.radius * scale;
    brush.bead(foot + direction * radius, direction, radius, radius * 1.6, bud_colour, 4, 3);
  }
  Sink& sink = brush.sink();
  // The woody shoot may be longer or shorter than usual without each needle changing with it. Only the leaf size of
  // the recipe changes both.
  const double size = shoot.needle_scale, stretch = size / scale;
  const V3& reference = shoot.is_flat ? axis : dir;
  for (const auto& needle : shoot.needles) {
    const V3 root = world(needle.a), tip = (world(needle.b) - root) * stretch + root;
    const V3 w = (tip - root).normalized();
    const V3 u = w.cross(abs(w.dot(reference)) < 0.9 ? reference : side).normalized(), v = w.cross(u);
    const Colour tint = green * (0.58 + 0.67 * needle.light);
    // Four corners around the needle, `wide` along u and `thick` along v.
    const auto ring = [&](const V3& middle, double wide, double thick, double height) {
      sink.vertex(middle + u * (size * wide), w, 0.525, height, tint);
      sink.vertex(middle + v * (size * thick), w, 0.525 + 0.06, height, tint);
      sink.vertex(middle + u * (-size * wide), w, 0.525 + 0.06 * 2, height, tint);
      sink.vertex(middle + v * (-size * thick), w, 0.525 + 0.06 * 3, height, tint);
    };
    // It is rooted inside the wood and ends in a point.
    uint32_t first = sink.count;
    const double radius = needle.radius;
    if (!radius) ring(root, 0.00108, 0.00108, 0.535);
    else if (shoot.is_flat) ring(root, radius * 0.55, radius * 0.18, 0.535);
    else ring(root, radius, radius, 0.535);
    if (shoot.has_joints) {
      const V3 joint = (world(needle.joint) - root) * stretch + root;
      if (!radius) ring(joint, 0.00078, 0.00078, 0.635);
      else ring(joint, radius, shoot.is_flat ? radius * 0.2 : radius, 0.635);
      for (uint32_t i = 0; i < 4; i++) {
        const uint32_t j = first + (i + 1) % 4;
        sink.quad(first + i, j, j + 4, first + i + 4);
      }
      first += 4;
    }
    sink.vertex(tip, w, 0.625, 0.715, tint * 1.44);
    for (uint32_t i = 0; i < 4; i++) sink.tri(first + i, first + (i + 1) % 4, first + 4);
  }
}

// --- Picture ------------------------------------------------------------------

namespace {

// Draws the shoots into the quarters of a picture. What lies in front hides the rest. Thin tips keep a least width, so
// that small pictures show them although the shoot itself is not wider.
class ShootPainter {
 public:
  ShootPainter(Canvas& canvas, const Recipe& recipe, const LeafProfile& profile, const Colour& tint, const Colour& tip);
  void paint(const ConiferShoot& shoot, int tile);

 private:
  void clear();
  void stroke(const V3& a, const V3& b, double radius, double light, bool is_wood, bool is_tapered);

  Canvas& canvas_;
  const Recipe& recipe_;
  const Colour tint_, tip_;
  const bool is_blunt_;
  const int side_;  // of a quarter
  // A texel covers many needles that point in different directions, so a shoot must not shine as a whole.
  const double roughness_;
  double least_width_;  // of a needle
  std::vector<float> depth_;
  // Of the quarter that is painted.
  size_t corner_ = 0;
  double across_ = 1, along_ = 1;  // texels in a metre
};

ShootPainter::ShootPainter(Canvas& canvas, const Recipe& recipe, const LeafProfile& profile, const Colour& tint,
                           const Colour& tip)
    : canvas_(canvas), recipe_(recipe), tint_(tint), tip_(tip), is_blunt_(profile.blunt), side_(canvas.n / 2),
      roughness_(sqrt(recipe.leaf_roughness.value_or(0.55))), depth_(size_t(side_) * side_) {
  // Scales lie on their twig. The edge of the fan has to be thick enough to survive in small copies of the picture,
  // which are cut out at the same alpha as single needles.
  const std::string_view layout = profile.branchlet ? profile.branchlet->layout : std::string_view();
  double width = 0.0025;
  if (layout == "trimerous") width = 0.007;
  else if (layout == "fan" || layout == "cypress" || layout == "sequoia") width = 0.0048;
  else if (layout == "alternate" || layout == "opposite") width = 0.00148;
  least_width_ = side_ * width;
}

// The colour of leaves also fills what is cut out, or small copies would show a dark seam around them.
void ShootPainter::clear() {
  const std::array<uint8_t, 4> leaf{toByte(255 * tint_.r), toByte(255 * tint_.g), toByte(255 * tint_.b), 0};
  const std::array<uint8_t, 2> surface{239, toByte(255 * roughness_)};
  for (int y = 0; y < side_; y++)
    for (size_t i = corner_ + size_t(y) * canvas_.n, end = i + size_t(side_); i < end; i++) {
      std::ranges::copy(leaf, &canvas_.albedo[i * 4]);
      std::ranges::copy(surface, &canvas_.orm[i * 4]);
      canvas_.orm[i * 4 + 3] = 255;
      canvas_.height[i] = 0.05f;
    }
  std::ranges::fill(depth_, -std::numeric_limits<float>::infinity());
}

void ShootPainter::stroke(const V3& a, const V3& b, double radius, double light, bool is_wood, bool is_tapered) {
  const double side = side_;
  const double x0 = side * 0.5 + a.x * across_ - 0.5, y0 = side * 0.005 + a.y * along_ - 0.5;
  const double dx = (b.x - a.x) * across_, dy = (b.y - a.y) * along_;
  const double inverse = 1 / max(0.00001, dx * dx + dy * dy);
  const double size = max({is_wood ? 1.26 : 0.78, radius * along_, is_wood ? side * 0.0037 : least_width_});
  const int low_x = int(max(1.0, std::ceil(x0 + min(0.0, dx) - size)));
  const int high_x = int(min(side - 2, std::floor(x0 + max(0.0, dx) + size)));
  const int low_y = int(max(1.0, std::ceil(y0 + min(0.0, dy) - size)));
  const int high_y = int(min(side - 2, std::floor(y0 + max(0.0, dy) + size)));
  const Colour colour = is_wood ? Colour(0.46, 0.3, 0.18) : tint_.lerp(tip_, clamp(light * 0.59, 0, 0.78));
  // A long needle that lies aslant covers little of the box around it. In every row this skips what is too far from its
  // line, with a little to spare for rounding.
  const bool is_steep = abs(dy) > 1e-3;
  const double lean = is_steep ? dx / dy : 0, reach = is_steep ? size * sqrt(1 + lean * lean) + 0.01 : 0;
  for (int y = low_y; y <= high_y; y++) {
    const double v = y - y0, middle = x0 + v * lean;
    const int from = is_steep ? int(max<double>(low_x, middle - reach)) : low_x;
    const int to = is_steep ? int(min<double>(high_x, middle + reach)) : high_x;
    for (int x = from; x <= to; x++) {
      const double u = x - x0;
      const double t = clamp((u * dx + v * dy) * inverse);
      const double distance = square(u - dx * t) + square(v - dy * t);
      const double w = size * (is_wood || !is_tapered ? 1 - 0.16 * t : 1 - 0.62 * square(square(t)));
      if (distance > w * w) continue;
      const double depth = a.z + (b.z - a.z) * t;
      float& nearest = depth_[size_t(y) * side_ + x];
      if (nearest > depth) continue;
      nearest = float(depth);
      const size_t i = corner_ + size_t(y) * canvas_.n + x;
      const double ridge = 1 - distance / (w * w);
      // The middle of a shoot is shaded by the younger ones beside it. The picture keeps that when its small copies
      // melt the needles together.
      const double exposure = clamp(y / side + 0.8 * abs(x / side - 0.5));
      const double value = 0.57 + 0.32 * light + 0.13 * ridge * recipe_.veins + 0.18 * t + 0.22 * exposure -
                           0.12 * recipe_.spots * (1 - light);
      uint8_t* texel = &canvas_.albedo[i * 4];
      for (int k = 0; k < 3; k++) texel[k] = toByte(255 * colour[k] * value);
      texel[3] = 255;
      canvas_.height[i] = float(0.05 + 0.086 * ridge + 0.058 * light);
      canvas_.orm[i * 4] = toByte(255 * min(1.0, 0.67 + 0.21 * light + 0.18 * exposure));
      canvas_.orm[i * 4 + 1] = toByte(255 * (is_wood ? 0.84 : roughness_ + 0.06 - 0.08 * ridge));
    }
  }
}

void ShootPainter::paint(const ConiferShoot& shoot, int tile) {
  corner_ = (size_t(tile % 2) + size_t(tile / 2) * canvas_.n) * side_;
  across_ = side_ * 0.495 / shoot.span;
  along_ = side_ * 0.99 / shoot.length;
  clear();
  for (const auto& [a, b, radius, is_green] : shoot.stems) stroke(a, b, radius, 0.38, !is_green, false);
  for (const auto& needle : shoot.needles) {
    const double radius = needle.radius ? needle.radius : 0.00083;
    if (shoot.has_joints) stroke(needle.a, needle.joint, radius, needle.light - 0.09, false, false);
    stroke(shoot.has_joints ? needle.joint : needle.a, needle.b, radius, needle.light, false, !is_blunt_);
  }
  for (const auto& [base, direction, radius] : shoot.buds)
    stroke(base, base + direction * (2.2 * radius), radius, 0.74, true, false);
}

}  // namespace

void paintConifer(Canvas& canvas, const Recipe& recipe, const LeafProfile& profile, const Colour& tint,
                  const Colour& tip, int tiles) {
  ShootPainter painter(canvas, recipe, profile, tint, tip);
  for (int tile = 0; tile < tiles; tile++) painter.paint(coniferShoot(recipe, profile, tile), tile);
}

}  // namespace treegen
