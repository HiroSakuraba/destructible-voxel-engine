#pragma once
// snow:name: a grown snow crystal as an object in the world (dve/cryo/snowflake_grow.hpp grows it).
#include <map>
#include <string>
#include <vector>

#include "plant_builder.hpp"

namespace dve::vegetation {

[[nodiscard]] std::vector<std::string> snow_names();
// `across`: metres from tip to tip; 0 = 0.3. The same settings and seed give the same crystal.
[[nodiscard]] bool grow_snow(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float across, bool film, PlantAsset& out, std::string* error);

} // namespace dve::vegetation
