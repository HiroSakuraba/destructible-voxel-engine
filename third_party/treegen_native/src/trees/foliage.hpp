// The leaves of a tree as cards: single blades, and how they sit on shoots. Ported from `blade`, `spray`, `plume`,
// `flowers`, `scales`, `rosette` and `fanBlade` in grow.js, and from shoot-layout.js and autumn.js.
#pragma once
#include <optional>

#include "kind.hpp"
#include "leaves.hpp"
#include "wood.hpp"

namespace treegen {

// How a tree answers when somebody makes it taller or smaller than usual: `heightResponse` in height.js. All are
// factors, but `buds`, which is the share of shoots that are added.
struct HeightResponse {
  double lateral = 1, blade = 1, spacing = 1, buds = 0;
};

// Turns leaves golden and red, patch by patch, from the outside in.
class AutumnColours {
 public:
  AutumnColours(const Recipe& recipe, const Noise& noise, double mix, bool is_mixed);
  void apply(const V3& base, double roll, double shade, Colour& tint) const;

 private:
  const Recipe& p_;
  const Noise& noise_;
  double mix_;
  Colour mean_, atlas_, gold_, late_;
};

class Foliage {
 public:
  // `leaf_size` is the size before the height of the tree was taken into account.
  Foliage(const Recipe& recipe, const Kind& kind, const Noise& noise, const HeightResponse& response, double leaf_size);

  // One card with a crease along its middle. Its normal leans away from `cluster`, the middle of its spray.
  // `tile` chooses between two pictures of flowers.
  void blade(const V3& base, V3 dir, V3 side, double size, const V3& cluster, double tint) {
    blade(base, dir, side, size, cluster, tint, width, false);
  }
  void blade(const V3& base, V3 dir, V3 side, double size, const V3& cluster, double tint, double half_width, bool is_blossom,
             int tile = -1);
  // The pleated leaf of a fan palm.
  void fan(const V3& base, const V3& dir, const V3& side, double size, double shade, bool is_dry = false);

  // Leaves along a shoot.
  void spray(const Limb& line, const V3& cluster, double tint, double multiplier = 1, double start = 0);
  // Long stamens at the end of a shoot.
  void plume(const V3& tip, const V3& cluster, double tint);
  // Flowers along a branch, or strings of them that hang from it.
  void flowers(const Limb& line, const V3& cluster, double tint);
  // The overlapping leaves of araucarias.
  void scales(const Limb& line, double tint);
  // Sword leaves around the end of an arm. The old ones are dry and hang.
  void rosette(const V3& origin, double tilt, double angle);

  double j() { return random() * 2 - 1; }
  Random random;
  Batch batch;
  int leaves = 0;

  const LeafProfile profile;
  double scale;                   // a tenth of the height of the tree
  double width;                   // half the width of a leaf for its length
  int rows;                       // of corners along a leaf
  const Shoot* conifer;           // nothing for broadleaved trees
  bool has_native_boughs;         // a conifer with its own needles
  bool is_mixed, is_fruit, has_plumes, has_curved_fans;
  std::string_view organ;
  int fan_ribs, fan_rows;
  std::optional<double> adult_gum_length;
  const double gum_scale;

  // How many corners the first leaf has. All leaves have as many.
  uint32_t cornersPerLeaf() const { return uint32_t(has_curved_fans ? (fan_ribs + 1) * fan_rows : 3 * rows); }

 private:
  // Needles of a conifer stand along both flanks of a shoot.
  struct Bank {
    V3 flank{}, normal{}, chord{};
    double size = 0, phase = 0;
  };
  Bank bank(const Limb& line, const V3& chord, double phase) const;
  double place(const Bank& bank, const Limb& line, size_t segment, int i, double t, V3& dir, V3& side);

  const Recipe& p_;
  const Kind& kind_;
  HeightResponse response_;
  double leaf_size_;
  bool is_detailed_;      // leaves are replaced by modelled ones up close
  bool has_own_organ_, is_bloom_, has_flower_shape_, has_organ_atlas_, is_axillary_, is_gum_, is_gum_blossom_, has_bank_;
  bool is_opposite_gum_ = false;
  Colour leaf_colour_, tip_colour_;
  std::optional<AutumnColours> autumn_;
  Random organ_random_, spray_random_;
  std::optional<double> spray_t_;  // where on a shoot the leaf stands that `spray` is placing
};

}  // namespace treegen
