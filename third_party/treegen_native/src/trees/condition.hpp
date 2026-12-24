// What befell a tree: winter, death, fire, lightning, storm, snow, moss, pruning. Ported from conditions.js.
#pragma once
#include "../mesh.hpp"
#include "../recipe.hpp"

namespace treegen {

// The recipe that this very tree grows from, with its habit and variant worked in: `specimen` in grow.js and
// `conditionShape`.
Recipe specimenOf(const Recipe& recipe);
// The same for its pictures: `conditionMaterial`.
Recipe weathered(const Recipe& recipe);

// Whether damage breaks off a branch. `u` is its height within the crown, `rank` a random number of its own.
bool isBroken(std::string_view habit, double u, double angle, double rank);

// Snow or moss on what faces up. The last corners of wood are copies of others, see `TreeWood::tip_sources`.
void deposit(const Recipe& p, Mesh& mesh, bool is_foliage, const std::vector<uint32_t>& copies = {});
// Lays an uprooted tree on its side.
void topple(const Recipe& p, Mesh& mesh);

}  // namespace treegen
