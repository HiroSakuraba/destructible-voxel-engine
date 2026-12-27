#pragma once
// Rocks as solids: grains, bands, veins and holes fill space, and the surface is wherever the rock was broken or worn.
#include "granite.hpp"
#include "wood_grain.hpp"

#include <functional>

namespace dve::vegetation {
class Rock {
public:
    // Settings that are used are removed. radius, length in metres
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, float radius, float length, float lumps, float sunk, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] PlantMaterial material(std::uint32_t size) const;
    [[nodiscard]] Float3 inside(Float3 p) const { p.y -= up_; if (granite_) return granite_->at(p, unit3(p)).color; Skin s; s.old = 0.0F; const Look l = look(p, s); return {std::max(l.color.x, 0.0F), std::max(l.color.y, 0.0F), std::max(l.color.z, 0.0F)}; }
    void build(Builder& b, std::uint32_t part, int level, bool film) const;
    // This rock as the crust of something else, metres from its middle. `surface`: where one meets the crust on the way from a point outside; `cut`: a saw has been there; `half`: half of the box round it
    struct Wrap { Float3 half{}; std::function<Float3(Float3, Float3)> surface; std::function<bool(Float3)> cut; float polish{}; std::function<float(Float3)> bark; /* 0 inside to 1 in the bark */ Float3 tone{}, edge{}; };
    [[nodiscard]] PlantMaterial wrap(std::uint32_t size, const Wrap& w) const;
    [[nodiscard]] Float3 grain_at(Float3 p) const { return inside({p.x, p.y + up_, p.z}); } // metres from the middle
    [[nodiscard]] static int side_of(Float3 normal) noexcept;
    [[nodiscard]] static std::array<float, 2> map_at(int side, Float3 p, Float3 half) noexcept; // where a point of a face that looks to a side lies on the map of wrap()
private:
    struct Phase { Float3 color; float share{}, rough{}; };
    struct Cut { Float3 n; float h{}; bool old{}; };             // a joint or a break; `old` ones have stood in the weather
    struct Scoop { Float3 at; float r{}; Float3 strike; };       // a chip that came off, its ripples round where it was struck
    struct Skin { float radius{}; float old{1.0F}; float fresh{}; };
    struct Look { Float3 color; float height{}, rough{}; }; [[nodiscard]] Look weather(Float3 p, const Skin& skin, Look out, float broken, float fine, float dust) const;
    struct Crumb { Float3 at; float size{}, turn{}; std::uint32_t code{}; };
    char form_{}; std::array<Phase, 4> phases_{}; std::vector<Cut> cuts_; std::vector<Scoop> scoops_; std::vector<Crumb> crumbs_;
    Float3 scale_{}, bed_{}, big_{}, swirlColor_{}, rind_{}, ringColor_{0.40F, 0.18F, 0.05F}, veinColor_{}, veinSide_{}; std::uint32_t salt_{};
    float R_{}, up_{}, lumps_{1}, grain_{}, stretch_{1}, relief_{}, band_{}, every_{}, fold_{}, bigSize_{}, bigShare_{}, holes_{}, holeShare_{}, swirl_{}, rindShare_{}, wear_{}, cracks_{}, crumble_{}, veins_{}, veinWide_{}, veinRough_{}, polish_{}, ledge_{}, soak_{}, rings_{}, ringEvery_{0.006F}, clods_{}, pearls_{}; bool smooth_{}, wooden_{}; float streaks_{}; WoodGrain wood_{}; std::vector<float> body_; std::shared_ptr<const Granite> granite_;
    [[nodiscard]] float body(int side, float u, float v) const noexcept;
    [[nodiscard]] Skin skin(Float3 d, bool smooth) const;
    [[nodiscard]] Float3 place(Float3 d, float r) const noexcept { return {d.x * r * scale_.x, d.y * r * scale_.y, d.z * r * scale_.z}; }
    [[nodiscard]] Look look(Float3 p, const Skin& s) const;
};
[[nodiscard]] std::vector<std::string> rock_names();
} // namespace dve::vegetation
