#pragma once
// Ores: rock, metallic crystals, massive shining ore, rust and pale grains grown together in one hand-sized piece.
#include "pocket.hpp"

namespace dve::vegetation {
class OpenLight;
class Ore {
public:
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // rock, massive ore, crystal faces, striped faces, pale grains
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] std::shared_ptr<const PlantCrystals> crystals() const { return crystal_scene(prisms_, look_, salt_, 0.35F * R_); }
    struct Dials { float size{0.15F}, ore{0.5F}, polish{0.6F}, tarnish{0.2F}, rust{0.3F}, rough{1}, holes{0}, grain{40}, grains{1}; Float3 metal{}, metal2{}, rock{}, rock2{}, rusty{}, pale{}; };
    // One size of crystal. shape: c cube, o octahedron, y twelve five-sided faces, h six-sided plate, b blade, n needle, t wedge, g grain, q clear quartz.
    // where: a all over, o on ore, r on rock, v in holes, t on top, f on the broken front. pose: o outwards, l lying in the face and fanning out, p all alike.
    struct Group { char shape{}, where{'a'}, pose{'o'}; float count{}, small{}, large{}, tall{1}, thin{1}, lean{0.6F}, sunk{0.3F}; int tint{}; float room{0.62F}; }; // tint: 0 metal, 1 second metal, 2 pale
private:
    struct Solid { Float3 at, x, y, z, half; std::uint32_t code{}; char shape{}; std::uint8_t tint{}; bool large{}; };
    struct Kind;
    static const Kind kKinds[];
    friend std::vector<std::string> ore_names();
    Dials d_; PocketDials look_; const Kind* kind_{}; bool film_{}; std::uint32_t salt_{}; float R_{}, amount_{1}, scale_{1}; std::vector<std::array<float, 4>> broken_; std::vector<Solid> solids_; std::vector<Prism> prisms_;
    [[nodiscard]] float whole(Float3 q) const noexcept; // before the front broke off; shares of the radius
    [[nodiscard]] float hole(Float3 q) const noexcept;  // below 0 in a hole
    [[nodiscard]] float body(Float3 p) const noexcept;  // metres, below 0 in the rock
    [[nodiscard]] float ore(Float3 q) const noexcept;   // below 0 where the surface is bare ore
    std::shared_ptr<const OpenLight> light_;
    void plant();
    void shade();
};
[[nodiscard]] std::vector<std::string> ore_names();
} // namespace dve::vegetation
