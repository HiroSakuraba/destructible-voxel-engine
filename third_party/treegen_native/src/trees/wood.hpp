// The wood of a tree: limbs that grow out of one another, joined where they meet. Ported from `limb` in grow.js,
// from junction.js, peeling.js and surface-roots.js.
//
// The first limb is the trunk. Every limb is a grid of corners, ring after ring, with its own texture along it.
#pragma once
#include <optional>
#include <vector>

#include "../mesh.hpp"
#include "../recipe.hpp"
#include "bark.hpp"
#include "kind.hpp"

namespace treegen {

inline V3 radial(double angle) { return {std::cos(angle), 0, std::sin(angle)}; }

// A place that something can grow from. It knows the limb that it lies on, so that the two can be joined.
struct Node : V3 {
  Node() = default;
  Node(const V3& at) : V3(at) {}  // in the open
  Node(const V3& at, int limb, double t) : V3(at), limb(limb), t(t) {}
  int limb = -1;
  double t = 0;
};

struct Limb {
  std::vector<V3> points;
  int id = 0;

  Node at(double t) const;  // from 0 at its foot to 1
  Node end() const { return {points.back(), id, 1}; }
  const V3& operator[](size_t i) const { return points[i]; }
  size_t size() const { return points.size(); }
};

class Wood {
 public:
  Wood(const Recipe& recipe, const Kind& kind, const Noise& noise);

  // Grows a limb from `origin` by `delta`. `level` is 0 for the trunk, 1 for branches, 2 for forks and 3 for
  // shoots. It arches upwards by a share of its length and is as thick at its end as `end_ratio` says.
  Limb limb(const Node& origin, const V3& delta, double radius, int segments, int sides, int level, double arch = 0,
            double end_ratio = 0, bool is_thorn = false);
  // Roots that run along the surface. Draws as many random numbers as a limb.
  void surfaceRoot(const V3& origin, const V3& delta);

  // Curling sheets of bark, after everything else has grown: `peelBark`.
  void peel();
  // Closes the cut ends of branches that do not end in a point. Returns the corners that the new ones lie on.
  std::vector<uint32_t> closeTips();

  double r() { return random() * 2 - 1; }
  Random random;
  Batch batch;

 private:
  struct Trunk {
    std::vector<V3> path;
    int sides = 0;
    double loops = 1;  // how often its picture repeats around it
  };
  struct Surface {  // a place on the trunk
    V3 position, normal, tint;
  };
  struct Junction;
  struct Tip {
    uint32_t rim;
    int sides;
    V3 direction, u, v, centre;
    double phase, tile_height;
  };
  struct Section {  // of a root
    V3 centre;
    double half_width, height;
  };

  std::vector<V3> course(const V3& origin, const V3& delta, int segments, int level, double arch, bool is_root, double& phase);
  double boleRadius(double radius, double t) const;
  std::vector<V3> resample(const std::vector<V3>& points, int segments) const;

  Surface surface(double row, double column) const;
  std::optional<Junction> junction(double t, const std::vector<V3>& points, double radius) const;
  void fit(const Junction& join, uint32_t start, int sides, const std::vector<V3>& points, double tile_height);

  double rootCollar(V3& direction) const;
  std::vector<Section> traceRoot(const V3& base, const V3& direction, double length, double width, bool is_low, double foot,
                                 bool is_fork);

  const Recipe& p_;
  const Kind& kind_;
  const Noise& noise_;
  std::optional<BarkField> relief_;  // of the trunk, for coarse bark
  bool has_bands_;                   // of paper or rings, which must not be bent
  Colour young_;                     // the colour of young bark as a factor
  Trunk trunk_;
  int limbs_ = 0;
  std::vector<Tip> tips_;
  // Roots have streams of their own, so that more or fewer of them leave the crown alone.
  Random root_random_, root_relief_, root_forks_;
  int roots_ = 0, shallow_root_ = 0;
};

// How thick a limb is at `t`, to keep what grows on it thinner than itself.
double taperRadius(double base, double t, int level, double tip);
// The thickest child that fits. Its collar makes it 1.28 times as thick at its foot.
inline double childCap(double parent, double share = 0.9) { return parent * share / 1.28; }
// The branches of eucalypts thin out faster.
double gumRadius(double radius, double t, int level, double tip, double end_ratio = 0);

}  // namespace treegen
