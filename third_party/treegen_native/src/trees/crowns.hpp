// The ways in which a crown can be built. Each function grows one branch with all that is on it.
#pragma once
#include <optional>

#include "foliage.hpp"
#include "wood.hpp"

namespace treegen {

// What a branch needs to grow.
struct Grower {
  const Recipe& p;
  const Kind& kind;
  Wood& wood;
  Foliage& leaves;

  double r() { return wood.r(); }
  double j() { return leaves.j(); }
};

// --- Scaffolds: several leaders that share a crown (scaffold.cpp) ---------------

class Scaffold {
 public:
  Scaffold(Grower& grow, const Limb& trunk);

  struct Fork {
    Node base;
    double direction, reach, rise;
    double edge;    // how far out it begins, from 0 to 1
    double radius;  // as a share of that of the trunk
    bool is_gum;
  };
  // Where branch `i` leaves its leader. Draws random numbers, so call it once per branch and in order.
  Fork branch(int i, double angle);

 private:
  struct Leader {
    Limb path;
    double angle, radius, end_ratio = 0, weight = 0;
  };
  void growGum(const Limb& trunk);
  void growWoodland(const Limb& trunk);
  double r() { return 2 * random_() - 1; }  // for eucalypts, apart from the rest of the tree

  Grower& grow_;
  const LeaderForm& form_;
  Random random_;
  std::vector<Leader> leaders_;
  double phase_ = 0, gap_ = 0, split_;
  struct Slot {
    int leader, order;
  };
  std::vector<Slot> slots_;
  std::vector<int> counts_;
};

// --- Branch `i` of a crown, in the direction `a`. `u` is how far up it is --------

void growShrubStem(Grower& grow, const Limb& trunk, int i, double a);                // shrubs.cpp
void growCane(Grower& grow, const Limb& trunk, int i, double a);                     // canes.cpp
void growMontereyBranch(Grower& grow, const Limb& trunk, double a, double u);        // coast.cpp
void growPollard(Grower& grow, const Limb& trunk, double a, double u);               // coast.cpp
void growStump(Grower& grow, const Limb& trunk, double a, double u);                 // coast.cpp
// The frond or fan of a palm. `lateral_height` is the height that its fronds are made for.
void growFrond(Grower& grow, const Limb& trunk, const std::vector<Limb>& leaders, int i, double a, double u, double lateral_height);  // palms.cpp
void growAraucaria(Grower& grow, const Limb& trunk, int i, double offset, double u);  // rosettes.cpp
void growRosetteArm(Grower& grow, const Limb& trunk, double a, double u);             // rosettes.cpp

}  // namespace treegen
