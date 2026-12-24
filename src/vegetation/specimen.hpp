#pragma once
// Hand-sized pieces of rock with crystals growing out of them: in a hollow, along a seam, or scattered.
#include "pocket.hpp"

namespace dve::vegetation {
class Specimen {
public:
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // rock, crust of small crystals
    void build(Builder& b, int level) const;
    [[nodiscard]] Float3 inside(Float3 p) const;
    [[nodiscard]] std::shared_ptr<const PlantCrystals> crystals() const { return crystal_scene(prisms_, look_, salt_, 0.35F * R_); }
    struct Dials { float size{0.3F}, open{1}, crystals{1}, crystalSize{1}, rust{0.5F}, dirt{0.5F}, crumbly{0.5F}, collar{1}, rind{1}, scattered{0.3F}, holes{0}; Float3 rock{}, rock2{}, rusty{}, crust{}; };
private:
    struct Foot { Float3 at, axis; float w{}, l{}; };
    Dials d_; PocketDials look_; char form_{}; int mineral_{}; bool film_{}; std::uint32_t salt_{}; float R_{}; std::vector<std::array<float, 4>> broken_; std::vector<Prism> prisms_; std::vector<Foot> feet_;
    struct Grid { Float3 low{}; float h{1}; int nx{}, ny{}, nz{}; [[nodiscard]] std::size_t size() const { return static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny) * static_cast<std::size_t>(nz); } [[nodiscard]] std::size_t id(int x, int y, int z) const { return static_cast<std::size_t>(x) + static_cast<std::size_t>(nx) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny) * static_cast<std::size_t>(z)); } [[nodiscard]] Float3 at(int x, int y, int z) const { return low + Float3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)} * h; } };
    Grid nearGrid_, rockGrid_; std::vector<float> near_, rock_; // metres to the nearest crystal's foot; the rock that has grown up round the feet
    [[nodiscard]] static float read(const std::vector<float>& of, const Grid& g, Float3 p) noexcept;
    [[nodiscard]] float hollow(Float3 p) const noexcept;  // below 0 in the open
    [[nodiscard]] float body(Float3 p) const noexcept;    // the rock before anything grew
    [[nodiscard]] float foot(Float3 p) const noexcept;    // metres to the nearest crystal's foot
    [[nodiscard]] float crust(Float3 p) const noexcept;   // below 0 where small crystals cover the rock
    void plant();
    void grow_rock();
};
[[nodiscard]] std::vector<std::string> specimen_names();
} // namespace dve::vegetation
