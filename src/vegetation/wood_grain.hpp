#pragma once
// How a trunk is built: rings round a heart, rays from the heart outwards, fibres along it. Wood that turned to stone and
// the opal that filled its cracks both follow it, so colour lies where the living tree had its rings.
#include "dve/geology/geology_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dve::vegetation {
struct WoodGrain {
    float heart{1.6F}, turn{0.0F}, ring{0.14F}, wave{1.0F}, lift{0.0F}; bool across{}; // how far the heart lies from the middle and on which side, width of a ring, in half heights of the piece; lift: how far the middle was moved up; across: the trunk stands, a cut from above goes across its rings
    std::uint32_t salt{1U};
    struct At { float x{}, ring{}, angle{}, radius{}; }; // along the trunk, rings from the heart, way round it
    [[nodiscard]] At at(geo::Vec3 q) const noexcept { // the trunk lies along x
        q.y += lift; if (across) { const float up = q.y; q.y = -q.x; q.x = up; } const float bend = 0.10F * wave * geo::fbm_3d({q.x * 0.7F, 2.5F, 0.5F}, 2, salt + 1U), y = q.y + heart * std::cos(turn) + bend, z = q.z + heart * std::sin(turn) + 0.7F * bend;
        const float r = std::sqrt(y * y + z * z), a = std::atan2(z, y), oval = 1.0F + 0.10F * wave * geo::fbm_3d({1.6F * std::cos(a), 1.6F * std::sin(a), q.x * 0.25F}, 2, salt + 2U), own = 0.12F * wave * geo::fbm_3d({q.x * 1.1F, y * 1.9F, z * 1.9F}, 3, salt + 3U); const float far = std::max(0.0F, r * oval + own * std::min(1.0F, 2.0F * r));
        return {q.x, far / std::max(ring, 0.01F), a, r};
    }
};
} // namespace dve::vegetation
