#include "dve/material_carving.hpp"

#include <cmath>
#include <iostream>
#include <limits>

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

    CarvingTool ball{CarvingToolKind::BallEndMill, 0.5F, 0.0F, 1.5F};
    CarvingTool flat{CarvingToolKind::FlatEndMill, 0.5F, 0.0F, 1.5F};
    CarvingTool bull{CarvingToolKind::BullNoseEndMill, 0.5F, 0.2F, 1.5F};

    float h = 0.0F;
    check(ball.profile_height(0.0F, h) && std::abs(h) < 1e-5F, "ball tip height 0");
    check(ball.profile_height(0.5F, h) && std::abs(h - 0.5F) < 1e-4F, "ball rim height = radius");
    check(!ball.profile_height(0.6F, h), "outside tool radius rejected");
    check(flat.profile_height(0.49F, h) && std::abs(h) < 1e-5F, "flat mill constant profile");
    check(bull.profile_height(0.5F, h) && std::abs(h - 0.2F) < 1e-4F, "bull-nose rim height = cornerRadius");

    CarvingStock stock(65, 65, 4.0F, 4.0F, 1.0F);
    const double vol = stock.carve_segment(ball, {-1.0F, 0.3F, 0.0F}, {1.0F, 0.3F, 0.0F});
    check(vol > 0.2 && stock.removed_volume() == vol, "material removed and tracked");
    check(std::abs(stock.height_at(32, 32) - 0.3F) < 0.02F, "trench bottom matches cut depth");
    check(std::abs(stock.height_at(0, 0) - 1.0F) < 1e-5F, "untouched corner unchanged");
    // Non-finite segment returns 0 cleanly.
    check(stock.carve_segment(ball, {std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}) == 0.0,
          "non-finite carve segment rejected");

    // Huge tool/segment must not overflow casts or poison heights with -inf.
    CarvingTool hugeBall{CarvingToolKind::BallEndMill, 1e20F, 0.0F, 2.0F};
    const double hugeRemoved = stock.carve_segment(hugeBall, {-3e38F, 0.5F, 0.0F}, {3e38F, 0.5F, 0.0F});
    check(std::isfinite(hugeRemoved) && std::isfinite(stock.height_at(0, 0)),
          "huge carve stays finite");
    check(std::isfinite(stock.height_at(100000U, 100000U)), "height_at clamps out-of-range indices");
    if (failures == 0) std::cout << "material carving tests passed\n";
    return failures == 0 ? 0 : 1;
}
