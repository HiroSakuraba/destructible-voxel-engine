#pragma once
// Metals as they are found: branching copper and gold, stepped gold crystals, striped osmium, worn platinum nuggets, etched meteorite.
#include "pocket.hpp"

namespace dve::vegetation {
class NativeMetal {
public:
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // metal, striped or etched metal, rock
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    struct Dials { float size{0.12F}, amount{1}, grain{1}, polish{0.7F}, tarnish{0.3F}, rock{1}, steps{1}, pits{1}, flat{0.5F}, hardness{4}; Float3 color{}, tarnished{}, stone{}; };
private:
    struct Solid { Float3 at, x, y, z, half; std::uint32_t code{}; std::uint8_t shape{}, part{}; }; // shape: b block, o octahedron, h hollow-faced octahedron, s spike, d drop, c chip of rock
    Dials d_; char form_{}; bool film_{}; std::uint32_t salt_{}; float R_{}; std::vector<Solid> solids_;
    [[nodiscard]] float stone(Float3 p) const noexcept;             // below 0 in the rock that the metal grew on
    [[nodiscard]] float nugget(Float3 p, bool worn) const noexcept; // worn: before the pits
    [[nodiscard]] Float3 metal_color(Float3 p, float open, std::uint32_t code) const;
    void branches(); void crystals(); void mass(); void drops();
    void slab(Builder& b, int level) const;
};
[[nodiscard]] std::vector<std::string> native_metal_names();
} // namespace dve::vegetation
