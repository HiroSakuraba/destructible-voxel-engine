// Trees and shrubs, from the roots to the last leaf. Ported from `growBase` in grow.js and from height.js.
#include <algorithm>
#include <future>

#include "../bands.hpp"
#include "../plant.hpp"
#include "../plants/surfaces.hpp"
#include "branches.hpp"
#include "canopy.hpp"
#include "condition.hpp"
#include "pictures.hpp"

namespace treegen {

namespace {

// Only for trees of another height than their species has. Curves relative to the usual one.
HeightResponse heightResponse(const Recipe& p, const Recipe& asked, const Kind& kind) {
  const double ratio = asked.height_mode == "natural" ? asked.height / recipeOf(p.species).height : 1;
  if (ratio == 1) return {};
  // A palm gets a longer stem below its fronds. Shrubs fill out sideways more than trees.
  const double lateral = std::min(1.65, std::pow(ratio, (kind.palm ? 0.18 : kind.bush ? 0.75 : 0.51) - 1));
  // Leaves keep their size, but not on very small trees.
  const double blade = std::min(1 / ratio, kind.palm ? 2.5 : 5);
  if (kind.palm) return {lateral, blade, std::min(1.6, std::max(0.5, ratio * lateral)), 0};
  // Longer shoots get more leaves, and new shoots grow between them, within what can be paid for. Only what shapes
  // the wood may set this limit, or a change of density would move branches.
  const double capacity = clamp(3600 / (asked.branches * asked.forks * Branches::shootsPerFork(kind)), 1, 3.4);
  const double spacing = std::min({std::sqrt(capacity), 1.8, std::max(0.18, std::pow(ratio, 0.78))});
  return {lateral, blade, spacing, std::max(0.0, std::min({1.0, capacity / spacing - 1, std::pow(ratio, 0.6) - 1}))};
}

// How high the trunk reaches, as a share of the height of the tree.
double stemHeight(const Recipe& p, const Kind& k, const HeightResponse& response) {
  double height = k.crown ? k.crown->stem : 0.97;
  if (k.grandidier) height = 0.804;
  if (k.pohutukawa || k.silk || k.palo || k.fever) height = 0.68;
  if (k.palm) height = 0.55 + p.start * 0.31;
  if (k.wax_palm) height = 0.79 + 0.13 * p.start;
  if (k.traveller) height = 0.348;
  if (k.royal) height = 0.698 + 0.133 * p.start;
  if (k.date) height = 0.514 + 0.26 * p.start;
  if (k.washingtonia) height = 0.727 + 0.11 * p.start;
  if (k.yew) height = 0.689;
  if (k.silver_fern) height = 0.72;
  if (k.mountain_birch || k.argan || k.sea_grape || k.andean) height = 0.61;
  if (k.rhodo || k.apple || k.orange || k.ghaf) height = 0.68;
  if (k.doum) height = 0.29 + 0.22 * p.start;
  if (k.quiver) height = 0.406;
  if (k.guanacaste || p.species == "Desert Ironwood") height = 0.66;
  if (k.kauri || k.brazil || k.tualang) height = 0.84;
  if (k.cork || k.fig || k.marula) height = 0.67;
  if (k.floss || k.black_pine) height = 0.79;
  if (k.stone || k.kapok) height = 0.83;
  if (k.mangrove || k.redbud || k.chain) height = 0.74;
  if (k.joshua) height = 0.64;
  if (k.umbrella) height = 0.78;
  if (k.oak) height = 0.82;
  if (k.baobab || k.olive || k.banyan) height = 0.68;
  if (k.dragon) height = 0.53;
  if (k.poinciana) height = 0.76;
  if (k.coast) height = 0.9 - 0.29 * p.coastal_exposure.value_or(0);
  if (k.bush) height = k.bush->number("caudex", 0.028);
  if (k.leaders) height = k.leaders->height;
  if (!k.palm && p.habit == "pollarded") height = 0.51;
  if (p.habit == "charred") height *= 0.85;
  if (k.palm && response.lateral != 1) height = std::max(0.18, 1 - (1 - height) * response.lateral);
  return height;
}

class Tree {
 public:
  explicit Tree(const Recipe& recipe)
      : p(specimenOf(recipe)), kind(p), response(heightResponse(p, recipe, kind)), lateral_height(p.height * response.lateral), leaf_size(p.leaf_size), noise(p.seed + 13) {
    p.spread *= response.lateral;
    p.leaf_size *= response.blade;
    stem = stemHeight(p, kind, response);
    if (kind.palm && response.lateral != 1 && (p.shape == "frond" || kind.feather || kind.wax_palm)) p.density *= response.spacing;
  }
  Plant grow();

 private:
  double r() { return wood.r(); }

  void growTrunk();
  void growUprootedPlate();
  void growRoots();
  void growStilts();
  void growStems();
  void growKnees();
  void growCrown();
  void growCannonballs();
  void shade();

  // In the order in which they depend on each other.
  Recipe p;
  Kind kind;
  HeightResponse response;
  double lateral_height, leaf_size, stem = 0;
  Noise noise;
  Wood wood{p, kind, noise};
  Foliage leaves{p, kind, noise, response, leaf_size};
  Grower grower{p, kind, wood, leaves};
  Limb trunk;
  std::vector<Limb> leaders;
};

void Tree::growTrunk() {
  const double h = p.height;
  V3 leader{h * p.lean * (kind.bush ? 0.14 : 1), h * stem, 0};
  if (kind.coast) leader += *kind.coast * (h * 0.24 * p.coastal_exposure.value_or(0));
  trunk = wood.limb(V3{}, leader, p.radius, 36, 32, 0);
  leaders = {trunk};
}

// The roots of a tree that the wind has thrown.
void Tree::growUprootedPlate() {
  Random random(p.seed + 719);
  for (int i = 0; i < 17; i++) {
    const double a = i * 2.39996, size = p.height * (0.092 + 0.092 * random());
    const V3 step = radial(a) * size + up * (-size * (0.26 + 0.51 * random()));
    const Limb root = wood.limb(trunk.at(0.019), step, p.radius * (0.19 + 0.24 * random()), 13, 9, 1, -0.04, 0.11);
    for (int q = 0; q < 5; q++) {
      const double angle = a + (q % 2 ? 1 : -1) * (0.38 + 0.91 * random());
      V3 tip = radial(angle) * (size * (0.21 + 0.45 * random()));
      tip.y = -size * random() * 0.42;
      wood.limb(root.at(0.42 + 0.13 * q), tip, p.radius * (0.084 - 0.011 * q), 6, 5, 2, -0.085);
    }
  }
}

void Tree::growRoots() {
  const int count = kind.has_canes ? 0 : kind.palm ? 5 : 9;
  for (int i = 0; i < count; i++) {
    const double d = (i + 0.16 * r()) * PI * 2 / count;
    const Node base = trunk.at((kind.wax_palm ? 0.002 : 0.015) + (kind.wax_palm ? 0.004 : 0.026) * wood.random());
    const V3 step = radial(d) * (p.radius * (1.72 + p.flare + r() * 0.48)) + up * (-p.radius * leaves.scale * 0.63);
    if (kind.is_grounded) wood.surfaceRoot(base, step);
    else wood.limb(base, step, p.radius * (0.24 + p.flare * 0.21), 8, 10, 1, -0.06);
  }
}

// Roots above the ground: breathing roots, and stilts that carry the trunk.
void Tree::growStilts() {
  const double h = p.height;
  if (kind.grey_mangrove && p.habit != "uprooted") {
    for (int ray = 0; ray < 17; ray++) {
      const double a = ray * 2.39996 + 0.17 * r(), reach = h * p.spread * (0.65 + 0.46 * wood.random());
      for (int i = 0; i < 10; i++) {
        const V3 out = radial(a + 0.105 * r());
        const V3 base = out * (p.radius * 1.4 + reach * (i + wood.random()) / 10);
        const double height = h * (0.025 + 0.054 * wood.random());
        const V3 step = V3{0.09 * r(), 1, 0.09 * r()} * height;
        wood.limb(base, step, h * (0.0021 + 0.0011 * wood.random()), 4, 5, 2, 0, 0.22);
      }
    }
  }
  if (p.species == "Walking Palm" || p.species == "Iriartea deltoidea") {
    for (int i = 0; i < 15; i++) {
      const Node from = trunk.at(0.076 + (i % 5) * 0.044);
      V3 to = radial(i * 2.4) * (h * (0.052 + 0.036 * (i % 3)));
      to.y = -0.008 * h;
      wood.limb(from, to - from, p.radius * (0.41 + 0.05 * (i % 4)), 8, 6, 1, 0.036, 0.62);
    }
  }
  if (!kind.mangrove) return;
  // They start well above the ground and divide on their way down.
  for (int i = 0; i < 11; i++) {
    const Node top = trunk.at(0.17 + 0.35 * wood.random());
    const double a = i * 2.39996 + 0.33 * r(), span = h * p.spread * (0.27 + 0.32 * wood.random());
    const Limb root = wood.limb(top, radial(a) * span + up * (-top.y - 0.04), p.radius * (0.31 + 0.15 * wood.random()), 14, 8, 1, 0.21, 0.42);
    for (const double side : {-1, 1}) {
      const Node fork = root.at(0.4 + 0.31 * wood.random());
      const V3 out = radial(a + side * (0.56 + 0.52 * wood.random()));
      V3 step = out * (span * (0.4 + 0.29 * wood.random()));
      step.y = -fork.y - 0.04;
      wood.limb(fork, step, p.radius * 0.16, 9, 6, 2, 0.12, 0.4);
    }
  }
}

// More stems from the same root, for birches, alders and clumps of palms.
void Tree::growStems() {
  const double h = p.height;
  if (kind.grey_mangrove) {
    const double angle = r() * PI;
    for (const double a : {angle, angle + 2.87}) {
      V3 step = radial(a) * (h * p.spread * 0.45);
      step.y = h * (0.52 + 0.065 * r());
      leaders.push_back(wood.limb(trunk.at(0.115), step, p.radius * 0.71, 15, 12, 1, -0.12));
    }
  }
  if (const int canes = kind.feather ? int(kind.feather->number("canes")) : 0) {
    for (int k = 1; k < canes; k++) {
      V3 step = radial(k * 2.4 + 0.2 * r());
      step *= h * p.spread * (0.29 + 0.24 * wood.random());
      step.y = h * stem * (1 - 0.53 * k / canes);
      leaders.push_back(wood.limb(trunk.at(0.01), step, p.radius * 0.84, 16, 9, 1, -0.11, 0.82));
    }
  }
  if (kind.birch || kind.alder || kind.acai || kind.andean || kind.mountain_birch) {
    for (const double a : {0.27, 3.26}) {
      if (kind.river_birch || kind.himalayan) {
        const bool is_river = kind.river_birch;
        V3 side = radial(a + (is_river ? 0.56 : 0.29) * r()) * (p.spread * h * (is_river ? 0.68 : 0.51));
        side.y = h * (0.62 + 0.19 * r());
        side.x += p.lean * h;
        leaders.push_back(wood.limb(trunk.at(is_river ? 0.04 : 0.021), side, p.radius * (is_river ? 0.69 : 0.79), 21, 14, 1, 0.082));
        continue;
      }
      V3 delta = radial(a + 0.34 * r());
      delta *= h * p.spread * (0.42 + 0.08 * r());
      delta.y = h * (kind.acai ? 0.54 + 0.1 * r() : kind.mountain_birch || kind.andean ? 0.55 + 0.12 * r() : 0.81 + 0.09 * r());
      delta.x += h * p.lean;
      if (kind.quadrijuga) {
        // Forks at different heights keep the red stems in sight below the crowns.
        delta *= 0.78 + 0.4 * wood.random();
        const Node fork = trunk.at(0.095 + 0.22 * wood.random());
        leaders.push_back(wood.limb(fork, delta, p.radius * 0.8, 22, 15, 1, -0.048));
      } else {
        leaders.push_back(wood.limb(trunk.at(0.017), delta, p.radius * 0.79, 24, 16, 1, -0.038, kind.acai ? 0.78 : 0));
      }
    }
  }
  if (kind.doum) {
    // Forks twice, and every end carries fans of its own.
    leaders.clear();
    const double angle = r() * PI;
    for (const double sign : {-1, 1}) {
      const V3 out = radial(angle) * (h * p.spread * 0.42 * sign) + up * (h * (0.22 + 0.035 * r()));
      const Limb arm = wood.limb(trunk.at(0.95), out, p.radius * 0.72, 12, 10, 1, -0.075, 0.78);
      for (const double side : {-1, 1}) {
        V3 step = radial(angle + side * 1.21) * (h * p.spread * 0.39 * sign);
        step.y = h * (0.203 + 0.073 * r());
        leaders.push_back(wood.limb(arm.at(0.97), step, p.radius * 0.53, 9, 8, 1, -0.06, 0.81));
      }
    }
  }
}

// The roots of a bald cypress send up knees in small groups.
void Tree::growKnees() {
  for (int i = 0; i < 14; i++) {
    const double a = 2 * PI * i / 14 + r() * 0.21;
    const V3 origin = radial(a) * (p.radius * (2.2 + 2.8 * wood.random()));
    const double size = p.radius * (0.57 + 1.47 * wood.random());
    const V3 step{0.08 * r(), size, 0.08 * r()};
    wood.limb(origin, step, p.radius * 0.24, 7, 8, 1);
  }
}

void Tree::growCrown() {
  Branches branches(grower, leaders, response, lateral_height);
  const auto& storeys = branches.storeys();
  if (kind.joshua) leaves.rosette(trunk.at(1), 0, 0);
  std::optional<Scaffold> scaffold;
  if (kind.leaders) scaffold.emplace(grower, trunk);
  const double offset = r() * PI;
  const int count = int(p.branches);
  for (int i = 0; i < count; i++) {
    const double rank = std::fmod(i * 0.754877666, 1);  // another order than that around the trunk
    const double u = (i + 0.5 + r() * 0.32) / p.branches;
    double a = !storeys.empty() ? storeys[size_t(i)].angle + offset + r() * 0.22 : i * 2.39996 + offset + r() * 0.44;
    if (kind.has_canes) {
      growCane(grower, trunk, i, a);
      continue;
    }
    std::optional<Scaffold::Fork> fork;
    if (scaffold) {
      fork = scaffold->branch(i, a);
      a = fork->direction;
    }
    if (!kind.bush && !kind.palm && p.habit == "pollarded") growPollard(grower, trunk, a, u);
    else if (kind.palm && ((p.habit == "pollarded" && i % 3 != 0) || (p.habit == "pruned" && u < 0.28))) continue;
    else if (!kind.bush && isBroken(p.habit, u, a, rank)) growStump(grower, trunk, a, u);
    else if (kind.bush) growShrubStem(grower, trunk, i, a);
    else if (kind.coast) growMontereyBranch(grower, trunk, a, u);
    else if (kind.quiver || kind.joshua || kind.dragon) growRosetteArm(grower, trunk, a, u);
    else if (kind.norfolk || kind.parana || kind.puzzle) growAraucaria(grower, trunk, i, offset, u);
    else if (kind.palm || kind.feather) growFrond(grower, trunk, leaders, i, a, u, lateral_height);
    else branches.grow(i, u, a, fork);
  }
}

// The fruit of the cannonball tree hang from its trunk. Their stalks stay when the leaves are thinned out.
void Tree::growCannonballs() {
  const int stalks = 30;
  for (int i = 0; i < stalks; i++) {
    const double angle = i * 2.4;
    const Node foot = trunk.at(0.15 + 0.49 * (i + 0.5) / stalks);
    V3 step = radial(angle) * (p.radius * (1.52 + 0.14 * (i % 3)));
    step.y = -p.radius * (0.71 + 0.76 * (i % 4));
    const V3 tip = wood.limb(foot, step, p.radius * 0.062, 6, 4, 1, 0.22, 0.76).end();
    if (i * 17 % stalks >= p.density * 24) continue;
    for (int plane = 0; plane < (isTreeMesh(p) ? 1 : 2); plane++)
      leaves.blade(tip, {0, -1, 0}, radial(angle + plane * PI / 2), p.radius * (0.692 + 0.118 * leaves.j()), foot, 1.1, 0.49, true);
  }
}

// Counts leaves in a coarse grid and darkens whatever lies below and inside of them.
void Tree::shade() {
  constexpr size_t N = 48, layer = N * N;
  const double h = p.height;
  std::vector<float> grid(N * N * N);
  const auto cell = [&](double v, double shift) { return size_t(clamp(std::floor((v / h + shift) * N / 1.7), 0, N - 1)); };
  const auto index = [&](const V3& at) { return cell(at.x, 0.85) + N * cell(at.z, 0.85) + layer * cell(at.y, 0.08); };
  const uint32_t stride = leaves.cornersPerLeaf();
  const double size = leaves.adult_gum_length ? *leaves.adult_gum_length / leaves.scale : p.leaf_size;
  for (uint32_t i = 0; i < leaves.batch.count; i += stride) {
    float& here = grid[index(leaves.batch.mesh.position(i))];
    here = float(here + size * size * 0.48);
  }
  for (size_t y = N - 1; y-- > 0;)
    for (size_t z = 1; z < N - 1; z++)
      for (size_t x = 1; x < N - 1; x++) {
        const size_t i = x + z * N + y * layer, above = i + layer;
        grid[i] = float(grid[i] + 0.86 * (grid[above] * 0.4 + 0.15 * (double(grid[above - 1]) + grid[above + 1] + grid[above - N] + grid[above + N])));
      }
  if (isTreeMesh(p)) modelOuterLeaves(p, leaves);
  wood.peel();
  const std::vector<uint32_t> tips = wood.closeTips();
  for (Mesh* mesh : {&wood.batch.mesh, &leaves.batch.mesh})
    for (size_t i = 0; i < mesh->corners(); i++) {
      const double open = 0.18 + 0.82 * std::exp(-grid[index(mesh->position(i))] * 1.28);
      mesh->setColour(i, mesh->colour(i) * (kind.is_woody ? 0.48 + 0.52 * open : open));
    }
  // Fresh wood shows where a branch is cut, and is not darkened.
  Mesh& mesh = wood.batch.mesh;
  for (size_t i = mesh.corners() - tips.size(); i < mesh.corners(); i++) mesh.setColour(i, mesh.colour(i) * 0.42 + V3{1.35, 1.05, 0.72} * 0.58);
  deposit(p, mesh, false, tips);
  deposit(p, leaves.batch.mesh, true);
}

Plant Tree::grow() {
  growTrunk();
  if (p.habit == "uprooted") growUprootedPlate();
  growRoots();
  growStilts();
  growStems();
  if (kind.bald) growKnees();
  growCrown();
  if (leaves.is_fruit && p.species == "Cannonball Tree") growCannonballs();
  shade();
  Plant plant(2);
  plant[0].mesh = std::move(wood.batch).geometry();
  plant[1].mesh = std::move(leaves.batch).geometry();
  plant[1].is_leaf = true;
  if (p.habit == "uprooted")
    for (Part& part : plant) topple(p, part.mesh);
  return plant;
}

}  // namespace

Plant growTree(const Recipe& recipe) {
  if (!recipe.resolution) return Tree(recipe).grow();
  auto pictures = std::async(threadsPerPlant() > 1 ? std::launch::async : std::launch::deferred, [&] { return paintTree(recipe); });
  Plant plant = Tree(recipe).grow();
  TreeMaps maps = pictures.get();
  plant[0].maps = std::move(maps.bark);
  plant[1].maps = std::move(maps.leaves);
  return plant;
}

}  // namespace treegen
