#include "dve/uv_auto_pack.hpp"

#include <cmath>
#include <iostream>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

} // namespace

int main() {
    using namespace dve;

    const auto hemi = uv_fibonacci_hemisphere(24U);
    check(hemi.size() == 24U, "fibonacci hemisphere count");
    for (Float3 d : hemi) {
        const float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        check(std::abs(l - 1.0F) < 1e-4F && d.z >= 0.0F, "hemisphere direction normalized & +Z");
    }

    const float boundaryCost = compute_uv_cut_cost({1.0F, 0.0F, 1.0F, true, false, false});
    const float hiddenCrease = compute_uv_cut_cost({1.0F, 45.0F, 0.1F, false, false, false});
    const float flatExposed = compute_uv_cut_cost({1.0F, 0.0F, 1.0F, false, false, false});
    const float locked = compute_uv_cut_cost({1.0F, 45.0F, 0.0F, false, false, true});
    check(boundaryCost < hiddenCrease && hiddenCrease < flatExposed && flatExposed < locked,
          "seam cut cost ordering");

    // Pack 3 triangles / quads cleanly into [0,1]^2.
    UvIslandInput big{{{{0, 0}, {2, 0}, {2, 1}, {0, 1}}}, {0, 1, 2, 0, 2, 3}};
    UvIslandInput med{{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, {0, 1, 2, 0, 2, 3}};
    UvIslandInput tri{{{{0, 0}, {0.8F, 0}, {0.4F, 0.8F}}}, {0, 1, 2}};
    const auto pack = pack_uv_islands_bitboard({big, med, tri}, 128U, 2U, 4U);
    check(pack.allPlaced && pack.placements.size() == 3U, "all islands packed");
    check(pack.utilization > 0.25F && pack.utilization <= 1.0F, "atlas utilization sane");
    // Malformed out-of-bounds triangle indices must not crash.
    UvIslandInput bad{{{{0, 0}, {1, 0}, {0, 1}}}, {0, 1, 99}};
    const auto badPack = pack_uv_islands_bitboard({bad}, 64U, 1U, 1U);
    check(badPack.placements.size() == 1U, "bad index handled safely");
    for (const auto& p : pack.placements) {
        check(p.placed && p.offset.x >= 0.0F && p.offset.x <= 1.0F && p.offset.y >= 0.0F && p.offset.y <= 1.0F,
              "placement in [0,1]^2");
    }

    if (failures == 0) std::cout << "uv auto-pack tests passed\n";
    return failures == 0 ? 0 : 1;
}
