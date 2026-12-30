#include "dve/gait_motion_synth.hpp"

#include <cmath>
#include <iostream>
#include <algorithm>

namespace {

bool fail(const char* msg) {
    std::cerr << "[gait_motion_synth_test] FAIL: " << msg << "\n";
    return false;
}

bool test_walk_vs_jog_and_bvh_export() {
    // Walk clip (1.3 m/s) has double-support phases; jog clip (3.4 m/s) has flight phases & deeper knee flexion
    const auto walkClip = dve::generate_gait_clip(2.0F, 60.0F, 1.3F, 1.3F);
    const auto jogClip = dve::generate_gait_clip(2.0F, 60.0F, 3.4F, 3.4F);
    if (walkClip.size() < 120U || jogClip.size() < 120U) return fail("clip frame count too short");

    bool walkHadDoubleSupport = false;
    bool jogHadFlightPhase = false;
    float maxWalkKnee = 0.0F, maxJogKnee = 0.0F;
    for (const auto& f : walkClip) {
        if (f.leftFootGrounded && f.rightFootGrounded) walkHadDoubleSupport = true;
        maxWalkKnee = std::max(maxWalkKnee, f.leftKneeFlexDeg);
    }
    for (const auto& f : jogClip) {
        if (!f.leftFootGrounded && !f.rightFootGrounded) jogHadFlightPhase = true;
        maxJogKnee = std::max(maxJogKnee, f.leftKneeFlexDeg);
    }
    if (!walkHadDoubleSupport) return fail("walk gait should include double-support phase");
    if (!jogHadFlightPhase) return fail("jog gait should include airborne flight phase");
    if (maxJogKnee <= maxWalkKnee + 15.0F) return fail("jog swing knee flexion should exceed walk");

    // Verify walk -> jog transition clip exports valid 27-joint BVH text
    const auto transitionClip = dve::generate_gait_clip(1.0F, 30.0F, 1.2F, 3.2F);
    const std::string bvh = dve::export_gait_clip_to_bvh(transitionClip, 30.0F);
    if (bvh.find("ROOT Hips") == std::string::npos ||
        bvh.find("JOINT LeftLeg") == std::string::npos ||
        bvh.find("MOTION") == std::string::npos ||
        bvh.find("Frames: ") == std::string::npos) {
        return fail("exported BVH missing required hierarchy or motion sections");
    }
    return true;
}

}  // namespace

int main() {
    if (!test_walk_vs_jog_and_bvh_export()) return 1;
    std::cout << "[gait_motion_synth_test] All 1 tests passed.\n";
    return 0;
}
