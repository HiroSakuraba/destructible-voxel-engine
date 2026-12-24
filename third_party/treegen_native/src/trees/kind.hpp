// What sets the growth of one species apart from that of others. Ported from the names at the top of `growBase` in
// grow.js and from its tables of crowns.
#pragma once
#include <optional>
#include <string_view>
#include <vector>

#include "../maths.hpp"
#include "../recipe.hpp"
#include "../table.hpp"

namespace treegen {

// The outline of a crown: how far branches reach at evenly spaced heights, as a share of `spread`.
struct CrownForm {
  double stem = 0;  // height of the trunk within the tree
  std::vector<double> widths;
  std::vector<double> bole;  // how thick a bottle trunk is, if it is one
  double arch = 0, fork_lift = 1, lower_drop = 0;
  int tiers = 0;
  bool has_buttress = false, is_spire = false;
};
double branchReach(const std::vector<double>& widths, double u);

// Several leaders that share the crown, as most Australian trees have.
struct LeaderForm {
  int arms = 0;
  double height = 0, reach = 0, drop = 0, bend = 0;
  bool is_basal = false;  // forks at the ground
  bool is_full = false;
  bool is_gum = false;
};
// How thick such a trunk is at `t`. Visible forks keep it thick up to the crown. Above, the leaders share its wood.
double leaderRadius(const LeaderForm& form, double start, double t);

// How the branches of a broadleaved tree differ from the usual ones.
struct BroadleafForm {
  double lower, upper, fork, tip;
};

struct Kind {
  explicit Kind(const Recipe& recipe);

  std::optional<CrownForm> crown;
  std::optional<LeaderForm> leaders;
  std::optional<BroadleafForm> broadleaf;
  const Row* bush = nullptr;     // what is known about a shrub
  const Row* feather = nullptr;  // about the fronds of a palm
  std::optional<V3> coast;       // where the wind blows to, for the Monterey cypress

  // Palms and whatever else has no branches.
  bool palm, fan_palm, date, desert_date, wax_palm, royal, acai, doum, windmill, washingtonia, wine, traveller, fern,
      silver_fern, coconut;
  // Rosettes at the ends of thick arms.
  bool joshua, cabbage, quiver, dragon;
  // Conifers.
  bool spruce, pine, larch, dawn, giant, redwood, bald, bristle, swiss, patula, jack, white_pine, black_pine, deodar,
      cedar, stone, norfolk, parana, puzzle, kauri, yellowwood, yew, cypress;
  // Broadleaved trees.
  bool oak, beech, birch, silver_birch, paper_birch, river_birch, himalayan, mountain_birch, alder, aspen, willow, ghaf,
      ginkgo, tulip, gum, snow, rainbow, olive, cork, fig, marula, floss, baobab, grandidier, banyan, poinciana, umbrella,
      kapok, tualang, brazil, guanacaste, mangrove, loop_root, grey_mangrove, redbud, chain, pohutukawa, palo, silk, fever,
      andean, quadrijuga, rhodo, sea_grape, argan, apple, orange, lenga, babul, jujube, hingot,
      tingle, boab;
  bool zigzag;   // twigs that turn at every bud
  bool layered;  // branches in flat storeys
  bool narrow;   // a column
  bool swept;    // by the wind
  bool is_grounded;  // roots run along the surface, see roots.cpp
  bool is_woody;     // has leaves of its own from plants/woody.js
  bool has_canes;    // and several canes instead of a trunk, see canes.cpp

 private:
  std::string_view name_;
  bool is(std::initializer_list<std::string_view> names) const;
};

// Whether surface roots suit a species: `supportsSurfaceRoots`.
bool hasSurfaceRoots(std::string_view species, std::string_view habit);

}  // namespace treegen
