#include "dve/camera_rig_weights.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <algorithm>

namespace {

bool fail(const char* msg) {
    std::cerr << "[camera_rig_weights_test] FAIL: " << msg << "\n";
    return false;
}

bool test_footstep_coupling_and_handoff() {
    dve::WeightedCameraRig rig(dve::CameraMountKind::ShoulderRig, dve::CinemaLensPreset::Classic35mm);
    rig.reset({0.0F, 1.6F, 5.0F}, {0.0F, 1.4F, 0.0F});

    // Walk forward 2 seconds -> bob amplitude must be active; then stop -> bob must subside cleanly
    float maxBobMoving = 0.0F;
    for (int i = 0; i < 120; ++i) {
        const float z = 5.0F - static_cast<float>(i) * 0.025F;
        const auto f = rig.update(1.0F / 60.0F, {0.0F, 1.6F, z}, {0.0F, 1.4F, 0.0F});
        maxBobMoving = std::max(maxBobMoving, std::abs(f.position.y - 1.6F));
    }
    if (maxBobMoving < 0.005F) return fail("shoulder rig showed no ground-coupled footstep bob while walking");

    // Mid-shot handoff to LockedTripod over 0.5s while stationary
    rig.set_mount(dve::CameraMountKind::LockedTripod, 0.5F);
    float maxBobStopped = 0.0F;
    for (int i = 0; i < 120; ++i) {
        const auto f = rig.update(1.0F / 60.0F, {0.0F, 1.6F, 2.0F}, {0.0F, 1.4F, 0.0F});
        if (i >= 90) maxBobStopped = std::max(maxBobStopped, std::abs(f.position.y - 1.6F));
    }
    if (maxBobStopped > 0.001F) {
        std::cerr << "maxBobStopped=" << maxBobStopped << "\n";
        return fail("camera did not settle cleanly after stopping and handing off to tripod");
    }
    return true;
}

bool test_framing_solver_and_take_recording() {
    const auto lens50 = dve::cinema_lens_spec(dve::CinemaLensPreset::Standard50mm);
    const auto posClose = dve::solve_shot_framing_position(
        {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 1.8F, dve::ShotFramingSize::CloseUp, lens50);
    const auto posWide = dve::solve_shot_framing_position(
        {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 1.8F, dve::ShotFramingSize::WideEstablishing, lens50);
    if (posWide.z <= posClose.z * 4.0F) {
        return fail("wide establishing shot not meaningfully further than close-up");
    }

    dve::WeightedCameraRig crane(dve::CameraMountKind::Technocrane, dve::CinemaLensPreset::Anamorphic40mm);
    const std::vector<dve::CameraShotMark> marks = {
        {0.0F, {0.0F, 1.5F, 6.0F}, {0.0F, 1.2F, 0.0F}, 0.0F, 0.0F},
        {1.0F, {2.0F, 2.5F, 3.0F}, {0.0F, 1.2F, 0.0F}, 0.05F, 0.0F},
        {2.0F, {0.5F, 1.8F, 1.5F}, {0.0F, 1.4F, 0.0F}, 0.0F, 0.0F},
    };
    const auto take = crane.record_take(marks, 0.0F, 2.0F, 60.0F);
    if (take.size() < 120U) return fail("take recording produced too few frames");
    for (const auto& f : take) {
        if (!std::isfinite(f.position.x) || !std::isfinite(f.verticalFovRadians)) {
            return fail("take produced non-finite frame");
        }
    }

    // NaN guard test
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const auto safe = crane.update(qnan, {qnan, qnan, qnan}, {qnan, qnan, qnan}, qnan);
    if (!std::isfinite(safe.position.x) || !std::isfinite(safe.rollRadians)) {
        return fail("NaN input poisoned camera rig state");
    }
    return true;
}


// Regression (#312 review): NaN mark times and overflowing take duration.
bool test_record_take_nan_marks_and_huge_duration() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    dve::WeightedCameraRig rig(dve::CameraMountKind::ShoulderRig, dve::CinemaLensPreset::Classic35mm);
    std::vector<dve::CameraShotMark> marks;
    marks.push_back({0.0F, {0.0F, 1.6F, 5.0F}, {0.0F, 1.4F, 0.0F}, 0.0F, 0.0F});
    marks.push_back({qnan, {qnan, qnan, qnan}, {0.0F, 1.4F, 0.0F}, qnan, 0.0F});
    marks.push_back({1.0F, {0.0F, 1.6F, 4.0F}, {0.0F, 1.4F, 0.0F}, 0.0F, 0.0F});
    const auto frames = rig.record_take(marks, 0.0F, 1.0F, 30.0F);
    if (frames.empty()) return fail("record_take with a NaN mark produced no frames");
    for (const auto& f : frames) {
        if (!std::isfinite(f.position.x) || !std::isfinite(f.position.y) || !std::isfinite(f.position.z)) {
            return fail("record_take with a NaN mark produced non-finite frames");
        }
    }
    const auto huge = rig.record_take(marks, -3e38F, 3e38F, 60.0F);
    if (huge.size() > 100000U) return fail("record_take huge duration exceeded frame cap");
    return true;
}

}  // namespace

int main() {
    if (!test_footstep_coupling_and_handoff()) return 1;
    if (!test_framing_solver_and_take_recording()) return 1;
    if (!test_record_take_nan_marks_and_huge_duration()) return 1;
    std::cout << "[camera_rig_weights_test] All 3 tests passed.\n";
    return 0;
}
