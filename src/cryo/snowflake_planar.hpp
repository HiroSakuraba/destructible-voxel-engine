#pragma once
// Flat snow crystals: the mesoscopic model of Gravner and Griffeath ("Modeling snow crystal growth II", 2008) on a
// honeycomb lattice. It grows the thin arms, plate tips and side branches that a phase field of this size cannot.
#include <functional>

#include "dve/cryo/snowflake_grow.hpp"

namespace dve::cryo {

// True when the dials ask for a flat crystal all the way through: needles, columns and capped columns do not.
[[nodiscard]] bool is_planar_snowflake(const SnowflakeDials& dials);
[[nodiscard]] SnowflakeField grow_planar_snowflake(const SnowflakeDials& dials, int stages, const std::function<void(const SnowflakeField&, int)>& stage);

} // namespace dve::cryo
