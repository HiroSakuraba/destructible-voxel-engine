#pragma once
#include <map>
#include <string>
#include <vector>

#include "dve/vegetation.hpp"

namespace dve::vegetation {
[[nodiscard]] std::vector<std::string> crystal_names();
// Takes the settings it knows out of `settings`: size and every dial of geology/mineral_controls.hpp
[[nodiscard]] bool grow_crystal(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, PlantAsset& out, std::string* error);
} // namespace dve::vegetation
