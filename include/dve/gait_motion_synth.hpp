#pragma once

// 27-joint humanoid walk/jog/run gait synthesizer with speed-blended stride transitions,
// knee-angle & foot-contact diagnostics, and BVH text exporter for DVE
// (MIT, inspired by na-bey/gait-motion).

#include "dve/types.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dve {

inline constexpr std::uint32_t kGaitSkeletonJointCount = 27U;

enum class GaitJointId : std::uint8_t {
    Hips = 0,
    Spine,
    Spine1,
    Chest,
    Neck,
    Head,
    LeftShoulder,
    LeftUpperArm,
    LeftForearm,
    LeftHand,
    RightShoulder,
    RightUpperArm,
    RightForearm,
    RightHand,
    LeftUpLeg,
    LeftLeg,
    LeftFoot,
    LeftToe,
    RightUpLeg,
    RightLeg,
    RightFoot,
    RightToe,
    LeftThumb,
    LeftFingers,
    RightThumb,
    RightFingers,
    HeadTip,
};

struct GaitSynthParams {
    float speedMetersPerSec{1.4F};   // ~1.3 walk, ~2.8 jog, ~4.8 run
    float bodyHeightMeters{1.75F};
    float strideScale{1.0F};
    float armSwingScale{1.0F};
    float cadenceHzOverride{0.0F};   // <= 0 derives natural cadence from speed
};

struct GaitFramePose {
    float timeSeconds{0.0F};
    float cyclePhase01{0.0F};
    float jogBlend01{0.0F};  // 0 = pure walk, 1 = jog/run
    Float3 rootPosition{};
    std::array<Float3, kGaitSkeletonJointCount> localEulerDeg{};  // ZXY Euler degrees per joint
    float leftKneeFlexDeg{0.0F};
    float rightKneeFlexDeg{0.0F};
    bool leftFootGrounded{true};
    bool rightFootGrounded{true};
    float leftFootHeightMeters{0.0F};
    float rightFootHeightMeters{0.0F};
};

[[nodiscard]] const char* gait_joint_name(GaitJointId joint) noexcept;
[[nodiscard]] int gait_joint_parent(GaitJointId joint) noexcept;
[[nodiscard]] Float3 gait_joint_rest_offset(GaitJointId joint, float bodyHeightMeters = 1.75F) noexcept;

// Synthesizes a single 27-joint humanoid gait pose at time t (supporting smooth walk->jog transitions).
[[nodiscard]] GaitFramePose evaluate_humanoid_gait_pose(
    float timeSeconds,
    const GaitSynthParams& params) noexcept;

// Generates a multi-frame gait clip with optional linear speed ramp (e.g. walk -> jog transition).
[[nodiscard]] std::vector<GaitFramePose> generate_gait_clip(
    float durationSeconds,
    float fps,
    float startSpeedMps,
    float endSpeedMps,
    float bodyHeightMeters = 1.75F);

// Exports a synthesized 27-joint clip to standard Biovision Hierarchy (.bvh) text format.
[[nodiscard]] std::string export_gait_clip_to_bvh(
    const std::vector<GaitFramePose>& frames,
    float fps = 60.0F,
    float bodyHeightMeters = 1.75F);

}  // namespace dve
