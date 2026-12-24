#include "wood.hpp"

#include <algorithm>

#include "../plants/surfaces.hpp"
#include "junction.hpp"

namespace treegen {

namespace {

// Bark so coarse that it shows in the outline of a trunk.
bool isCoarse(std::string_view bark) {
  constexpr std::string_view types[] = {"furrowed", "plate", "ironbark", "stringybark", "box",     "block",
                                        "diamond",  "cork",  "shaggy",   "reticulate",  "fibrous", "scaly"};
  return std::ranges::find(types, bark) != std::end(types);
}

double collarOf(double t, int level) { return level && level < 3 ? 1 + 0.28 * std::exp(-t * 15) : 1; }

// The direction of `v`, or another one if it has none.
V3 direction(const V3& v, const V3& otherwise) { return v.lengthSq() < 1e-12 ? otherwise : v.normalized(); }

V3 along(const std::vector<V3>& points, double t) {
  const double x = t * double(points.size() - 1);
  const size_t i = std::min(points.size() - 2, size_t(x));
  return points[i].lerp(points[i + 1], x - double(i));
}

}  // namespace

Node Limb::at(double t) const { return {along(points, t), id, t}; }

double taperRadius(double base, double t, int level, double tip) {
  const double floor = clamp(tip);
  return base * collarOf(t, level) * (floor + (1 - floor) * std::pow(1 - t, level ? 0.86 : 0.76));
}

double gumRadius(double radius, double t, int level, double tip, double end_ratio) {
  const double floor = clamp(tip, 0.01, 0.5);
  const double taper = floor + (1 - floor) * std::pow(1 - t, level == 1 ? 1.12 : level == 2 ? 1.28 : 1.45);
  return radius * (end_ratio + (1 - end_ratio) * collarOf(t, level) * taper);
}

Wood::Wood(const Recipe& p, const Kind& kind, const Noise& noise)
    : random(p.seed),
      p_(p),
      kind_(kind),
      noise_(noise),
      has_bands_(p.bark_type == "paper" || p.bark_type == "ringed"),
      root_random_(uint32_t(int64_t(p.seed)) ^ 0x4f1bbcdd),
      root_relief_(uint32_t(int64_t(p.seed)) ^ 0x221b1097),
      root_forks_(uint32_t(int64_t(p.seed)) ^ 0x2c359b1) {
  const Recipe bark = barkSettings(p);
  if (isCoarse(p.bark_type) || tables::evergreens(bark.species).is("barkType", p.bark_type))
    relief_.emplace(p.bark_type, noise, p.scars, bark);
  const Colour young(p.young_bark), old(p.bark);
  for (int c = 0; c < 3; c++) young_[c] = std::min(5.0, young[c] / std::max(0.025, old[c]));
}

// The middle line of a limb before it is smoothed.
std::vector<V3> Wood::course(const V3& origin, const V3& delta, int segments, int level, double arch, bool is_root, double& phase) {
  const Recipe& p = p_;
  const double rough = p.twist * (level == 0 ? 0.017 : 0.075), length = delta.length();
  phase = r() * PI;
  // A stem that stands upright does not sway sideways.
  const V3 lateral = delta.cross(up).normalized();
  const double noise = p.trunk_noise * (level == 0 ? 1 : level == 1 ? 0.35 : 0);
  std::vector<V3> points;
  points.reserve(size_t(segments) + 1);
  points.push_back(origin);
  for (int i = 1; i <= segments; i++) {
    const double t = double(i) / segments;
    V3 point = origin + delta * t;
    point.y += length * arch * std::sin(t * PI);
    point += lateral * (length * rough * (std::sin(5 * t + phase) - std::sin(phase)) * 0.65);
    if (level && i < segments && kind_.zigzag)
      point += lateral * (length * rough * (i % 2 ? 1 : -1) * (level == 3 ? 0.68 : 1.2));
    if (!level) point += radial(phase + 6 * t) * (length * p.bend * 0.098 * t);
    const V3 jitter{r(), r() * 0.6, r()};  // braces draw from left to right
    point += jitter * ((level ? 1 : p.bend) * length * rough * 0.32);
    if (!level) point.x += length * (std::sin(8 * t + phase) - std::sin(phase)) * 0.022 * p.bend;
    if (noise) {
      const double crook = length * noise * 0.085, u = t * p.trunk_noise_scale;
      point += radial(phase + 11 * u) * (crook * std::sin(7 * u + phase));
      point += lateral * (crook * 0.72 * (std::sin(13 * u + phase * 1.7) - std::sin(phase * 1.7)));
      point.y += crook * 0.28 * std::sin(9 * u + phase * 0.6);
    }
    if (kind_.leaders && !is_root && level < 3) {
      // Turns between the forks, while both ends stay where they are.
      const double sway = length * kind_.leaders->bend * (level ? p.twist : p.bend) * std::sin(PI * t);
      if (!level) {
        point += radial(phase + 3.4 * t) * (sway * 0.057);
      } else {
        point += lateral * (sway * (0.067 * std::sin(8 * t + phase) + 0.055));
        point.y += sway * 0.059 * std::cos(phase + 9 * t);
      }
    }
    if (kind_.quadrijuga && level <= 1) {
      // Crooked limbs turn in more than one plane.
      const double bend = length * std::sin(PI * t) * (level ? p.twist : p.bend);
      point += radial(phase + 8 * t) * (bend * (level ? 0.102 : 0.084));
      point.y += bend * std::sin(phase + 10 * t) * 0.058;
    }
    if (kind_.coast && level <= 2) {
      // Starts upright and turns away from the wind.
      const double curve = length * p.coastal_exposure.value_or(0) * std::sin(PI * t);
      point += *kind_.coast * (-curve * (level ? 0.072 : 0.113));
      if (level) {
        point.y += curve * (0.074 * std::sin(t * 7 + phase) + 0.047 * std::cos(phase));
        point += lateral * (curve * 0.066 * std::sin(t * 8 + phase));
      }
    }
    if (level == 3 && kind_.willow) point.x += std::sin(t * 10 + phase) * length * 0.015;
    points.push_back(point);
  }
  return points;
}

// The same curve with more points, for the furrowed outline of a trunk.
std::vector<V3> Wood::resample(const std::vector<V3>& points, int segments) const {
  std::vector<V3> smooth = Curve(points).points(segments);
  if (p_.trunk_smooth >= 1) return smooth;
  // Between straight lines and the curve.
  std::vector<double> spans;
  double total = 0;
  for (size_t i = 1; i < points.size(); i++) {
    spans.push_back(points[i].distanceTo(points[i - 1]));
    total += spans.back();
  }
  for (int i = 0; i <= segments; i++) {
    const double target = total * (double(i) / segments);
    double walked = 0;
    size_t s = 0;
    while (s < spans.size() - 1 && walked + spans[s] < target) walked += spans[s++];
    const V3 straight = points[s].lerp(points[s + 1], clamp((target - walked) / (spans[s] ? spans[s] : 1e-6)));
    smooth[size_t(i)] = p_.trunk_smooth <= 0 ? straight : straight.lerp(smooth[size_t(i)], p_.trunk_smooth);
  }
  return smooth;
}

// How thick the trunk is at a height. Many species have an outline of their own.
double Wood::boleRadius(double radius, double t) const {
  const Kind& k = kind_;
  const double s = 1 - t, floor = 0.027;
  const auto pw = [](double x, double n) { return std::pow(x, n); };
  double wide = k.palm ? 0.93 - 0.29 * t + 0.13 * std::cos(t * 8) + 0.038 * std::sin(t * 80)
                       : floor + (1 - floor) * pw(s, k.oak ? 0.89 : 0.76);
  if (k.leaders) wide = leaderRadius(*k.leaders, p_.start, t);
  const double end = p_.habit == "pollarded" ? 0.62 : k.bush && k.bush->number("caudex") ? 0.42 : 0;
  if (end) wide = end + wide * (1 - end);
  if (k.date) wide = 1.07 - 0.23 * t + 0.35 * pw(t, 10) + 0.172 * pw(s, 9);
  if (k.desert_date) wide = 0.924 - 0.13 * t + 0.147 * pw(t, 8) + 0.18 * pw(s, 8);
  if (k.fern) wide = 0.91 + 0.36 * pw(s, 5) + (k.silver_fern ? 0.34 : 0.57) * pw(t, 8);
  if (k.fan_palm && !k.windmill) wide = 1.04 - 0.28 * t + 0.149 * pw(t, 7) + 0.18 * pw(s, 8);
  if (k.traveller) wide = 0.98 - 0.16 * t + 0.35 * pw(t, 5);
  if (k.coconut) wide = 0.87 - 0.22 * t + 0.36 * pw(s, 8) + 0.178 * pw(t, 9);
  if (k.wine) wide = 1.17 - 0.21 * t - 0.37 * pw(t, 5);
  if (k.wax_palm) wide = 1 - 0.34 * t + 0.14 * pw(s, 9) + 0.12 * pw(t, 12);
  if (k.bristle) wide = 1 - 0.79 * t - 0.18 * pw(t, 5);
  if (k.kauri) wide = (1.28 - 0.17 * t) * (1 - pw(t, 9));
  if (k.royal) wide = 0.83 + 0.24 * std::sin(1.23 * PI * t) + 0.21 * pw(s, 8) - 0.168 * smoothstep(t, 0.74, 0.84);
  if (k.quiver) wide = 1.18 - 0.62 * t + 0.23 * pw(s, 5);
  if (k.joshua) wide = 1.02 - 0.58 * t + 0.18 * pw(s, 5);
  if (k.yew) wide = 1.11 - 0.95 * pw(t, 0.81);
  if (k.crown && !k.crown->bole.empty()) wide = branchReach(k.crown->bole, t) * (1 - 0.98 * pw(t, 16));
  if (k.grandidier) wide = (1.58 - 0.34 * t) * (1 - 0.97 * pw(t, 18));
  if (k.windmill) wide = 0.76 + 0.29 * t + 0.04 * std::cos(76 * t);
  if (k.boab) wide = (1.24 + 0.61 * std::sin(PI * t * 1.34)) * (1 - 0.98 * pw(t, 8));
  if (k.baobab) wide = (1.75 - 0.76 * t + 0.13 * std::sin(PI * t * 1.9)) * (1 - 0.98 * pw(t, 10));
  if (k.floss) wide = (1 + 0.54 * std::sin(PI * std::min(1.0, t * 1.8))) * (1 - pw(t, 1.56));
  if (k.dragon) wide = (1 - 0.39 * t) * (1 - 0.97 * pw(t, 12));
  // Sequoias stay thick far above their lowest branches.
  if (k.giant) wide = 1 - 0.97 * pw(t, 1.9);
  if (k.redwood) wide = 1 - 0.97 * pw(t, 1.35);
  return radius * wide;
}

Limb Wood::limb(const Node& origin, const V3& delta, double radius, int segments, int sides, int level, double arch,
                double end_ratio, bool is_thorn) {
  const Recipe& p = p_;
  const Kind& kind = kind_;
  const bool is_trunk = level == 0, is_close = p.isCloseup();
  double phase;
  std::vector<V3> points = course(origin, delta, segments, level, arch, false, phase);
  // Smooths the bends without moving the ends.
  if (level < 3 && p.trunk_smooth > 0) {
    V3 previous = points[0];
    for (size_t i = 1; i < size_t(segments); i++) {
      const V3 here = points[i], smoothed = here * 0.48 + previous * 0.26 + points[i + 1] * 0.26;
      points[i] = p.trunk_smooth >= 1 ? smoothed : here.lerp(smoothed, p.trunk_smooth);
      previous = here;
    }
  }
  if (is_trunk) {
    // The foot of a shrub is less than a thirtieth of its height, so it needs few corners.
    if (kind.bush) {
      segments = is_close ? 16 : 8;
      sides = is_close ? 28 : 16;
    } else {
      segments *= is_close ? 4 : 2;
      sides = is_close ? 104 : 64;
    }
    points = resample(points, segments);
  }
  sides = std::max(3, int(rounded(sides * p.ring_res)));

  // Whatever grows on this limb holds on to its usual points, however finely it is drawn.
  Limb limb{points, limbs_++};
  if (const int samples = p.curve_res == 1 ? segments : std::max(2, int(rounded(segments * p.curve_res))); samples != segments) {
    segments = samples;
    points.resize(size_t(samples) + 1);
    for (int i = 0; i <= samples; i++) points[size_t(i)] = along(limb.points, double(i) / samples);
  }

  const double circumference = 2 * PI * radius;
  // The picture goes round a whole number of times, so that it meets at the seam.
  const double loops = std::max(1.0, rounded(circumference / (0.91 * p.bark_scale)));
  const double tile_height = p.bark_type == "ringed" ? 2.8 * p.bark_scale : std::min(1.14 * p.bark_scale, std::max(0.15, circumference * 1.6));
  if (is_trunk) trunk_ = {points, sides, loops};
  std::optional<Junction> join;
  if (level == 1 && !kind.palm && origin.limb == 0 && origin.t) join = junction(origin.t, points, radius);
  const uint32_t start = batch.count, columns = uint32_t(sides) + 1;
  const int extra = join ? 5 : 0;
  // Room for the collar, filled in once the branch is there.
  for (int j = 0; j < extra; j++)
    for (int s = 0; s <= sides; s++) {
      const uint32_t a = batch.count;
      batch.vertex(origin, up, 0, 0, {up.x, up.y, up.z});
      if (s) batch.quad(a - 1, a, a + columns, a + columns - 1);
    }

  const bool is_gum = kind.leaders && kind.leaders->is_gum;
  const bool is_gnarled = kind.olive || kind.cork || kind.bristle || kind.andean || kind.argan;
  const bool has_fins = kind.kapok || kind.fig || kind.tualang || (kind.crown && kind.crown->has_buttress);
  const bool is_fluted = kind.yew || kind.coast || kind.cypress;
  const bool is_struck = p.habit == "lightning", is_charred = p.habit == "charred", is_lying = p.habit == "uprooted";
  const double tip_floor = level ? clamp(p.tip_radius, 0.01, 0.5) : 0.027, h = p.height;
  V3 axis{1, 0, 0};  // carried along the limb, so that it does not twist
  double distance = 0;
  for (int i = 0; i <= segments; i++) {
    const double t = double(i) / segments;
    const V3& centre = points[size_t(i)];
    const V3 dir = direction(points[size_t(std::min(i + 1, segments))] - points[size_t(std::max(0, i - 1))], up);
    if (i) distance += centre.distanceTo(points[size_t(i) - 1]);
    if (std::abs(axis.dot(dir)) > 0.98) axis = up;
    axis = direction(axis + dir * -axis.dot(dir), {1, 0, 0});
    const V3 other = direction(dir.cross(axis), {0, 0, 1});
    double wide;
    if (is_trunk) {
      wide = boleRadius(radius, t);
    } else if (is_gum) {
      wide = gumRadius(radius, t, level, p.tip_radius, end_ratio);
    } else {
      wide = radius * collarOf(t, level) * (tip_floor + (1 - tip_floor) * std::pow(1 - t, 0.86));
      if (end_ratio) wide = radius * end_ratio + wide * (1 - end_ratio);
    }
    const double flare = level ? 0 : p.flare * std::exp(-t * (kind.bald ? 11 : 20));

    for (int s = 0; s <= sides; s++) {
      const double a = s * 2 * PI / sides;
      V3 n = axis * std::cos(a) + other * std::sin(a);
      const double fluting = 0.029 * std::sin(13 * a + 5 * t + phase) + 0.019 * std::sin(9 * a - 6 * t + phase);
      const double ripple = level ? 0
                                  : 0.012 * std::sin(23 * a + std::sin(9 * t + phase) * 2 + std::sin(41 * t)) +
                                        0.007 * std::sin(29 * a + t * 25 + phase) + 0.003 * std::cos(a * 44 + 12 * t);
      double k = (is_trunk && is_gnarled ? 0.16 * std::sin(6 * a + 12 * t) + 0.083 * std::cos(4 * a - 7 * t) : 0) +
                 (has_bands_ && is_trunk ? 0.31 : 1) * (ripple + fluting) + 1 + 0.056 * std::sin(5 * a + 3 * t) +
                 0.035 * std::cos(3 * a - 2 * t) + flare * (1 + (kind.is_grounded ? 0.35 : 0.56) * std::cos(9 * a + 2 * t));
      double u = double(s) / sides * loops + phase, v = distance / tile_height + phase;
      double relief = 0, stain = 0, split = 0;
      if (is_trunk) {
        if (has_fins && t < 0.29) {
          // Thin buttresses run into the trunk above its foot.
          const double ridge = std::pow(0.5 + 0.5 * std::cos(7 * a + 0.55 * std::sin(10 * t)), 12);
          k += ridge * (kind.fig ? 1.74 : 1.6 + 2.25 * p.flare) * std::pow(1 - t / 0.29, 2.6);
        }
        if (kind.tingle) {
          const double ridge = std::pow(0.5 + 0.5 * std::cos(6 * a + 0.48 * std::sin(10 * t)), 3);
          k += p.flare * (0.53 + ridge) * square(std::max(0.0, 1 - t * 3.5));
        }
        if (is_fluted) k += (kind.yew ? 0.149 : 0.064) * std::sin(8 * a + 1.57 * t + 0.31 * std::sin(13 * t)) * (1 - 0.6 * t);
        // Lets the grain drift over several tiles without opening the seam.
        const double drift = noise_.noise(double(s) / sides, t, 5, 11) - 0.5;
        u += 0.12 * drift + 0.14 * std::sin(9 * t + phase);
        v += (has_bands_ ? 0.055 : 0.78) * (0.16 * drift + 0.073 * std::cos(3 * a + 4 * t));
        if (relief_) relief = std::min(0.019 * p.bark_scale, wide * 0.065) * (*relief_)(u, v).relief;
        stain = noise_.noise(double(s) / sides, t, 8, 6) - 0.5;
        if (is_struck) {
          const double turn = a + 1.27 + 0.28 * std::sin(t * 13) + 0.13 * std::sin(t * 59);
          split = std::max(0.0, 1 - std::abs(std::atan2(std::sin(turn), std::cos(turn))) / 0.24);
        }
      }
      const double upper = p.bark_transition < 1
                               ? smoothstep(centre.y / h + 0.062 * stain, p.bark_transition - 0.052, p.bark_transition + 0.074)
                               : 0;
      const double youth = std::max(upper, std::min(1.0, (level + t) * 0.44) * p.twig_smooth);
      relief *= 1 - youth;
      V3 ring = centre + n * ((k - 0.42 * split) * wide + relief);
      if (kind.is_grounded && is_trunk && !i) ring.y = 0;
      else if (!is_lying) ring.y = std::max(0.0, ring.y);

      const double moss = p.weathering * std::max(0.0, 1 - ring.y / (h * 0.21)) * (0.6 + 0.4 * std::sin(a * 4 + phase + t * 15));
      const double open = (0.6 + 0.4 * std::min(1.0, t * 7)) * (0.68 + 0.32 * std::min(1.0, ring.y / (0.06 * h)));
      const double tint = open * (1 + stain * 0.49);
      Colour c{tint * (1 - 0.52 * moss), tint * (1 + 0.09 * moss), tint * (1 - 0.45 * moss)};
      if (youth > 0)
        for (int ch = 0; ch < 3; ch++) c[ch] *= 1 + (young_[ch] - 1) * youth * (upper > 0.001 ? 1 : 0.38);
      if (split > 0.04) c = Colour(1.64, 1.24, 0.56) * (split > 0.76 ? 0.096 : 1);
      if (is_thorn) c = Colour(8.6, 9.1, 9) * (0.56 + 0.44 * t);
      if (is_charred) c *= 0.59 + 0.31 * std::cos(a * 8 + t * 7) + 0.18 * std::sin(t * 93);
      if (kind.royal && is_trunk && t > 0.86) c *= Colour(0.37, 0.73, 0.23);

      const double slope = 0.12 * std::sin(5 * a + 3 * t) + 0.1 * std::cos(13 * a + 5 * t + phase) + flare * 0.39 * std::sin(9 * a + 2 * t);
      n += axis * (-slope * std::sin(a));
      n += other * (slope * std::cos(a));
      n += dir * (level ? 0.05 : 0.065 + flare * 0.38);
      const uint32_t b = batch.count;
      batch.vertex(ring, n.normalized(), u, v, c);
      if (i && s) batch.quad(b - columns - 1, b - columns, b, b - 1);
    }
  }
  if (level && tip_floor > 0.027) {
    const V3 dir = direction(points[size_t(segments)] - points[size_t(std::max(0, segments - 1))], up);
    V3 side = axis + dir * -axis.dot(dir);
    if (side.lengthSq() < 1e-12) side = direction(V3{1, 0, 0} + dir * -dir.x, {0, 0, 1});
    side = side.normalized();
    tips_.push_back({start + uint32_t(extra + segments) * columns, sides, dir, side, direction(dir.cross(side), up),
                     points[size_t(segments)], phase, tile_height});
  }
  if (join) fit(*join, start, sides, points, tile_height);
  return limb;
}

// The sides of a limb keep their own picture. Its cut end gets new corners with the picture laid flat on them.
std::vector<uint32_t> Wood::closeTips() {
  std::vector<uint32_t> sources;
  for (const Tip& tip : tips_) {
    const uint32_t first = batch.count;
    for (int s = 0; s <= tip.sides; s++) {
      const uint32_t source = tip.rim + uint32_t(s);
      const V3 at = batch.mesh.position(source), offset = at - tip.centre, colour = batch.mesh.colour(source);
      batch.vertex(at, tip.direction, tip.phase + offset.dot(tip.u) / tip.tile_height,
                   tip.phase + offset.dot(tip.v) / tip.tile_height, {colour.x, colour.y, colour.z});
      sources.push_back(source);
    }
    for (uint32_t s = 1; s + 1 < uint32_t(tip.sides); s++) batch.tri(first, first + s, first + s + 1);
  }
  return sources;
}

}  // namespace treegen
