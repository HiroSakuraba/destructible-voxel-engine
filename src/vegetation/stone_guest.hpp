#pragma once
// Something that sits inside a rough stone: `inside=navel-orange` grows a rough opal round an orange, broken or sawn open so
// that it looks out. Any fruit, vegetable or nut will do. Lengths are in half widths of the stone, as in gem.cpp.
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "dve/geology/gem_cuts.hpp"
#include "dve/vegetation.hpp"

namespace dve::vegetation {
// Adds a grown thing to every level: its origin at `at`, its axes along x, y and z, `big` times as large. Tells where its materials went
std::vector<std::uint32_t> put_thing(PlantAsset& to, const PlantAsset& thing, Float3 at, Float3 x, Float3 y, Float3 z, float big);

class StoneGuest {
public:
    // Settings that are used are removed: inside and every inside_... ; those it does not know itself go to the fruit
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] bool here() const noexcept { return thing_ != nullptr; }
    [[nodiscard]] bool sawn() const noexcept { return sawn_; }
    [[nodiscard]] bool fit(const geo::CrystalForm& stone, std::string* error); // finds the roomiest place in it
    [[nodiscard]] float length_of(float longest) const noexcept { return longest / scale_; } // metres of a stone so long, with the thing inside as large as in life
    // Above 0 where the stone is gone: in the hollow, and in front of the face it was opened at
    [[nodiscard]] float hollow(geo::Vec3 q) const noexcept;
    [[nodiscard]] float opened(geo::Vec3 q) const noexcept;
    void bound(geo::CrystalForm& form) const; // planes before that face, and behind a slab
    void put_in(PlantAsset& stone, Float3 middle, float unit) const; // middle: of the stone, metres; unit: metres of a half width
private:
    std::shared_ptr<const PlantAsset> thing_; Float3 half_{}; // metres
    float size_{0.92F}, out_{0.8F}, room_{0.05F}, scale_{1}; bool sawn_{}, slab_{}; std::uint32_t salt_{};
    geo::Vec3 x_{}, y_{}, z_{}, at_{}, e_{}; float level_{}; // z_: towards the eye
};
} // namespace dve::vegetation
