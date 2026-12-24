// The shoots of pines: needles in bundles. Ported from pine.js.
#include "conifer.hpp"

namespace treegen {

using std::abs, std::cos, std::max, std::min, std::pow, std::sin;

namespace {

// The buds at the end of each year grow into stems. Bundles spiral around the new wood, and all needles of one come
// out of a single socket.
class PineGrower {
 public:
  PineGrower(const Recipe& recipe, const LeafProfile& profile, int tile)
      : recipe_(recipe), profile_(profile), kind_(*profile.pine), random_(recipe.seed + 5197 + 31583 * tile) {}
  ConiferShoot grow();

 private:
  double jitter() { return 2 * random_() - 1; }
  void branch(const V3& a, const V3& b, bool is_leader, double start, double end);
  // Makes even a very narrow picture hold it without cutting needles in half.
  void fit();

  const Recipe& recipe_;
  const LeafProfile& profile_;
  const PineShoot& kind_;
  Random random_;
  ConiferShoot shoot_;
  const double needle_ = kind_.needle;
  const bool is_short_ = needle_ < 0.07;
  const bool is_bristlecone_ = needle_ <= 0.03;
  const int tuft_ = int(profile_.tuft.value_or(1));
  double fall_ = 0;       // how far needles hang down
  double bare_base_ = 0;  // the share of the stem without needles
};

void PineGrower::branch(const V3& a, const V3& b, bool is_leader, double start, double end) {
  const double length = shoot_.length, weep = kind_.weep;
  const double radius = min(0.005, length * 0.011) * (is_leader ? 1 - 0.48 * start : 0.57);
  shoot_.stems.push_back({a, b, radius});
  const double distance = (b - a).length();
  const V3 dir = (b - a).normalized();
  if (end == 1) shoot_.buds.push_back({b, dir, radius * 1.38});
  const V3 side = dir.cross({0, 0, 1}).normalized(), front = side.cross(dir);
  const double bare = is_leader ? bare_base_ : 0.09;
  if (end <= bare) return;
  const double low = max(0.0, (bare - start) / (end - start));
  // The short needles of the two bristlecones stay for years and make a dense brush.
  const double density = (0.52 + 0.059 * profile_.pairs.value_or(7)) *
                         (is_bristlecone_ ? 5400 : is_short_ ? 970 : 630) * (profile_.tipSpray ? 1.54 : 1);
  const int sites = int(max(1.0, rounded(distance * (1 - low) * density / tuft_)));
  const double turn = random_() * 2 * PI;
  for (int i = 0; i < sites; i++) {
    const double t = low + (1 - low) * (i + 0.5 + 0.35 * jitter()) / sites;
    const V3 base = a.lerp(b, t);
    const double age = start + (end - start) * t;
    const double azimuth = turn + i * 2.39996 + 0.21 * jitter();
    const double slope =
        min(1.44, max(0.16, *profile_.rise * 0.92 + 0.31 * age + 0.44 * pow(age, 4) + 0.2 * jitter()));
    const double size = needle_ * (0.72 + 0.36 * random_()) * (1 - 0.13 * pow(age, 7));
    // The sheath holds the needles together at their base. Then they spread apart.
    const double splay = (is_bristlecone_ ? 0.31 : 0.12) + 0.19 * random_();
    for (int k = 0; k < tuft_; k++) {
      const double angle = (k + 0.25 * jitter()) * 2 * PI / tuft_;
      const double theta = azimuth + cos(angle) * splay, rise = slope + sin(angle) * splay * 0.69;
      V3 d = (side * cos(theta) + front * sin(theta)) * cos(rise) + dir * sin(rise);
      d.z -= weep * (1 - age * 0.63);
      d = d.normalized();
      ConiferShoot::Needle needle{.a = base, .b = base + d * (size * (0.92 + 0.13 * random_()))};
      needle.b.y = max(0.018 * length, needle.b.y);
      if (shoot_.has_joints) {
        // A long needle first points along the new shoot, then bends out and down.
        needle.joint = base.lerp(needle.b, 0.5) + dir * (size * fall_ * (0.55 - age * 0.22));
        needle.joint.z += size * fall_ * 0.42;
        needle.b.z -= size * fall_ * (0.52 - age * 0.26);
      }
      needle.light = 0.06 + 0.52 * age + 0.24 * d.z + 0.29 * jitter() + (is_leader ? 0.02 : 0);
      shoot_.needles.push_back(needle);
    }
  }
}

void PineGrower::fit() {
  double x = shoot_.span * 0.96, y = shoot_.length * 0.99;
  const auto cover = [&](const V3& v) {
    x = max(x, abs(v.x));
    y = max(y, v.y);
  };
  for (const auto& needle : shoot_.needles) {
    cover(needle.b);
    cover(needle.joint);
  }
  const double sx = shoot_.span * 0.96 / x, sy = shoot_.length * 0.99 / y;
  if (sx >= 1 && sy >= 1) return;
  const auto scale = [&](auto&... points) { ((points.x *= sx, points.y *= sy), ...); };
  for (auto& stem : shoot_.stems) scale(stem.a, stem.b);
  for (auto& bud : shoot_.buds) scale(bud.base);
  for (auto& needle : shoot_.needles) scale(needle.a, needle.b, needle.joint);
}

ConiferShoot PineGrower::grow() {
  const double length = shoot_.length = kind_.length;
  const double span = shoot_.span = length * *profile_.width * kind_.aspect;
  shoot_.has_joints = !is_short_;
  const double tip = length * 0.965 - needle_ * 1.07;
  const double lean = span * (profile_.bend.value_or(0) + 0.19 * jitter());
  // A long stem with short needles carries more side shoots. Radiata has a single whorl at its end, and longleaf a
  // single tuft.
  int forks = is_bristlecone_ ? 1 : int(min(7.0, max(3.0, rounded(length / (needle_ * 1.75)))));
  if (profile_.tipSpray) forks = needle_ / length > 0.2 ? 0 : 3;
  else forks += int(random_() * 3);
  if (shoot_.has_joints) fall_ = min(0.27, needle_ * 0.56 + 0.18 * kind_.weep);
  bare_base_ = is_bristlecone_ ? 0.028 : profile_.tipSpray ? 0.23 + 0.29 * random_() : is_short_ ? 0.09 : 0.19;
  const double phase = random_() * PI * 2;
  V3 origin;
  double start = 0;
  for (int i = 0; i <= forks; i++) {
    const int whorl = i / 3;
    const double t =
        i == forks ? 1
        : profile_.tipSpray
            ? 0.41 + i * 0.061 + 0.025 * jitter()
            : 0.13 + 0.54 * (whorl + 0.32 + 0.17 * (i % 3) + 0.07 * jitter()) / ((forks + 2) / 3);
    const V3 node{lean * t + 0.085 * span * sin(PI * t), tip * t, span * 0.16 * t * t};
    branch(origin, node, true, start, t);
    if (t < 1) {
      const double a = phase + i % 3 * 2 * PI / 3 + whorl * 2.4 + 0.27 * jitter();
      const double across = max(span * 0.32, span * 0.98 - needle_ * 0.63);
      V3 b;
      b.x = cos(a) * across * (0.83 + 0.16 * random_());
      b.y = tip * (t + (1 - t) * (0.32 + 0.52 * random_()));
      b.z = sin(a) * span * 0.45 + span * 0.14;
      branch(node, b, false, 0, 1);
    }
    origin = node;
    start = t;
  }
  fit();
  shoot_.thin(size_t(shoot_.has_joints ? 4200 : 12000) / size_t(tuft_), size_t(tuft_));
  shoot_.needle_scale = shootLength(recipe_.height, recipe_.leaf_size, kind_) / length;
  return std::move(shoot_);
}

}  // namespace

ConiferShoot pineShoot(const Recipe& recipe, const LeafProfile& profile, int tile) {
  return PineGrower(recipe, profile, tile).grow();
}

}  // namespace treegen
