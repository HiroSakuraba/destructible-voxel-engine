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
    // In a rock face: takes the dials, then grows on the places given; `light`: what reaches each of them.
    struct Spot { Float3 at, out; float area{}, ore{}, hole{}, front{}, light{1}; };
    [[nodiscard]] bool start(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, bool face, std::string* error);
    void cover(const std::vector<Spot>& vein, const std::vector<Spot>& rock, float specks);
    void add_crystals(Builder& b, int level, std::uint32_t base) const;  // to the parts from `base` on, in the order of `materials`
    [[nodiscard]] Float3 shine(Float3 metal, float open, float place) const noexcept { return mix(metal, Float3{metal.x * 0.58F, metal.y * 0.50F, metal.z * 0.44F}, std::min(0.9F, d_.tarnish * (0.4F + 1.2F * place + 0.8F * soft(0.7F, 0.15F, open)))); }
    [[nodiscard]] float tile() const noexcept { return (face_ ? 2.4F : 0.8F) * R_; } // metres that one map covers
    [[nodiscard]] bool pearly() const noexcept;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] std::shared_ptr<const PlantCrystals> crystals() const { return crystal_scene(prisms_, look_, salt_, 0.35F * R_); }
    [[nodiscard]] const std::vector<Prism>& prisms() const noexcept { return prisms_; }
    [[nodiscard]] const PocketDials& look() const noexcept { return look_; }
    struct Dials { float size{0.15F}, ore{0.5F}, polish{0.6F}, tarnish{0.2F}, rust{0.3F}, rough{1}, holes{0}, hardness{5}, grain{40}, grains{1}; Float3 metal{}, metal2{}, rock{}, rock2{}, rusty{}, pale{}; };
    [[nodiscard]] const Dials& dials() const noexcept { return d_; }
    // One size of crystal. shape: c cube, o octahedron, y twelve five-sided faces, h six-sided plate, b blade, n needle, t wedge, g grain, q clear quartz.
    // where: a all over, o on ore, r on rock, v in holes, t on top, f on the broken front. pose: o outwards, l lying in the face and fanning out, p all alike.
    struct Group { char shape{}, where{'a'}, pose{'o'}; float count{}, small{}, large{}, tall{1}, thin{1}, lean{0.6F}, sunk{0.3F}; int tint{}; float room{0.62F}; }; // tint: 0 metal, 1 second metal, 2 pale
private:
    struct Solid { Float3 at, x, y, z, half; std::uint32_t code{}; char shape{}; std::uint8_t tint{}; bool large{}; Float3 foot, out; float light{1}; };
    struct Kind;
    static const Kind kKinds[];
    friend std::vector<std::string> ore_names();
    Dials d_; PocketDials look_; const Kind* kind_{}; bool film_{}, face_{}; std::uint32_t salt_{}; float R_{}, amount_{1}, scale_{1}; std::vector<std::array<float, 4>> broken_; std::vector<Solid> solids_; std::vector<Prism> prisms_;
    [[nodiscard]] float whole(Float3 q) const noexcept; // before the front broke off; shares of the radius
    [[nodiscard]] float hole(Float3 q) const noexcept;  // below 0 in a hole
    [[nodiscard]] float body(Float3 p) const noexcept;  // metres, below 0 in the rock
    [[nodiscard]] float ore(Float3 q) const noexcept;   // below 0 where the surface is bare ore
    std::shared_ptr<const OpenLight> light_;
    void plant();
    void place(const Group& g, const std::vector<Spot>& spots, const std::vector<float>& sums, int count, Crowd& taken, Rolls& r);
    void shade();
};
[[nodiscard]] std::vector<std::string> ore_names();
} // namespace dve::vegetation
