#pragma once
// A slab or block cut from granite or quartz: two faces with a finish, four sides that were sawn, polished or left as they broke.
#include "granite.hpp"

namespace dve::vegetation {
class Slab {
public:
    // Settings that are used are removed. film: finer points; texels: across the map
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t texels, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials() const;
    [[nodiscard]] Float3 inside(Float3 p) const { p = back(p); p.y -= 0.5F * H_; return stone_.at(p, {0, 0, 1}).color; }
    void build(Builder& b, int level) const;
private:
    [[nodiscard]] float bite(float along, int side, float deep) const noexcept; // how far a side has broken away; side: bottom, right, top, left
    [[nodiscard]] Float3 at(float u, float v, float z) const noexcept;          // of a level through the slab
    [[nodiscard]] float rough(Float3 p) const noexcept;                         // of a face that was split
    [[nodiscard]] Float3 place(Float3 p) const noexcept; [[nodiscard]] Float3 back(Float3 p) const noexcept;
    [[nodiscard]] SurfaceTexel finish(const Granite::Look& l, Float3 p, bool cut) const noexcept;
    Granite stone_; float W_{3}, H_{1.8F}, T_{0.03F}, lean_{4}, corner_{}, lift_{}, sheen_{1}; char face_{'p'}, edge_{'r'}; bool film_{}, beams_{true}, thickMap_{}; std::uint32_t texels_{1024}, salt_{}; float strip_{}, tallMap_{};
};
} // namespace dve::vegetation
