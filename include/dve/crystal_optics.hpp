#pragma once

// What a renderer needs to look into the clear crystals of a solid graph (see docs/SOLID_GRAPHS.md).
// cook_solid_graph() attaches it to the asset, next to the ordinary voxels or triangles. Collision, damage and
// renderers without a crystal pass (the CPU one) ignore it and use the ordinary geometry. It is not written to
// .dvox or .dmesh files: an exported crystal is opaque.

#include <cstdint>
#include <memory>
#include <vector>

#include "dve/types.hpp"

namespace dve {
namespace geo { struct SpecimenScene; }

// Point p of the specimen lies at x * p.x + y * p.y + z * p.z + at in object metres.
struct CrystalPlacement {
    std::shared_ptr<const geo::SpecimenScene> scene;
    Float3 x{1.0F, 0.0F, 0.0F}, y{0.0F, 1.0F, 0.0F}, z{0.0F, 0.0F, 1.0F}, at{};
};

struct CrystalOptics {
    static constexpr std::uint32_t kNone = 0xFFFFFFFFU;
    static constexpr std::uint32_t kCrystalBits = 20U; // a crystal id is placement << 20 | number of the crystal

    std::vector<CrystalPlacement> placements;
    std::vector<std::uint8_t> clear;          // per material of the asset: 1 = belongs to a see-through crystal
    std::vector<std::uint32_t> vertexCrystal; // polygons: per vertex the crystal id, or kNone

    [[nodiscard]] bool is_clear(std::size_t material) const noexcept { return material < clear.size() && clear[material] != 0U; }
    bool shadow{true};                       // false: sunlight passes, so that rock seen through its crystals is lit
};

} // namespace dve
