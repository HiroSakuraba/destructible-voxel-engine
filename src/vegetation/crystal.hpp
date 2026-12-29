#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "dve/crystal_optics.hpp"
#include "dve/geology/geology_math.hpp"
#include "dve/vegetation.hpp"
#include "rock.hpp"

namespace dve::vegetation {
[[nodiscard]] std::vector<std::string> crystal_names();
// Takes the settings it knows out of `settings`: size and every dial of geology/mineral_controls.hpp
[[nodiscard]] bool grow_crystal(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, PlantAsset& out, std::string* error);
// `gem:NAME`: cut stones, see gem.cpp. size is their length in metres
[[nodiscard]] std::vector<std::string> gem_names();
[[nodiscard]] bool grow_gem(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, bool film, PlantAsset& out, std::string* error);
// `vessel:NAME`: bowls of crystal and glass, see vessel.cpp. size is their width in metres
[[nodiscard]] std::vector<std::string> vessel_names();
[[nodiscard]] bool grow_studio(const std::string& name, std::map<std::string, std::string>& settings, bool film, PlantAsset& out, std::string* error); // studio.cpp
[[nodiscard]] std::vector<std::string> studio_names();
[[nodiscard]] bool grow_vessel(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, bool film, PlantAsset& out, std::string* error);
// `glass:NAME`: plates that throw a picture, see caustic_plate.cpp. size is their width in metres
[[nodiscard]] std::vector<std::string> caustic_glass_names();
[[nodiscard]] bool grow_caustic_glass(const std::string& name, std::map<std::string, std::string>& settings, float height, bool film, PlantAsset& out, std::string* error);
// A finished specimen as a plant. rooted: its foot goes into the ground and `size` is its longest side; else `size` is the metres of one unit
// The host of a specimen as a real rock instead of one colour: `mid` its middle, `cut` where a saw went, both in the lengths of the specimen
struct SpecimenCrust { std::shared_ptr<const Rock> rock; geo::Vec3 mid{}, half{1.5F, 1.5F, 1.5F}; std::function<float(geo::Vec3)> skin; /* the crust before openings were left in it */ std::function<bool(geo::Vec3)> cut; std::uint32_t texels{1024U}; bool near_only{}; /* no coarser levels for far away */ float polish{}; std::function<float(geo::Vec3)> bark; Float3 tone{}, edge{}; };
[[nodiscard]] bool place_specimen(std::shared_ptr<geo::SpecimenScene> made, float size, float height, bool rooted, PlantAsset& out, std::string* error, const SpecimenCrust* crust = nullptr, bool centred = false); // centred: its own x = z = 0 stands at the origin, not its middle
} // namespace dve::vegetation
