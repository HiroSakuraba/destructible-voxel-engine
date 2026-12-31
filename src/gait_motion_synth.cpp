#include "dve/gait_motion_synth.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {

constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] float lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }

constexpr std::array<const char*, kGaitSkeletonJointCount> kJointNames{{
    "Hips", "Spine", "Spine1", "Chest", "Neck", "Head",
    "LeftShoulder", "LeftUpperArm", "LeftForearm", "LeftHand",
    "RightShoulder", "RightUpperArm", "RightForearm", "RightHand",
    "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToe",
    "RightUpLeg", "RightLeg", "RightFoot", "RightToe",
    "LeftThumb", "LeftFingers", "RightThumb", "RightFingers", "HeadTip"
}};

constexpr std::array<int, kGaitSkeletonJointCount> kJointParents{{
    -1, 0, 1, 2, 3, 4,
    3, 6, 7, 8,
    3, 10, 11, 12,
    0, 14, 15, 16,
    0, 18, 19, 20,
    9, 9, 13, 13, 5
}};

}  // namespace

const char* gait_joint_name(GaitJointId joint) noexcept {
    const auto idx = static_cast<std::size_t>(joint);
    return idx < kJointNames.size() ? kJointNames[idx] : "Unknown";
}

int gait_joint_parent(GaitJointId joint) noexcept {
    const auto idx = static_cast<std::size_t>(joint);
    return idx < kJointParents.size() ? kJointParents[idx] : -1;
}

Float3 gait_joint_rest_offset(GaitJointId joint, float bodyHeightMeters) noexcept {
    const float s = std::clamp(finite_or(bodyHeightMeters, 1.75F), 0.5F, 3.0F) / 1.75F;
    switch (joint) {
        case GaitJointId::Hips:          return {0.0F, 0.95F * s, 0.0F};
        case GaitJointId::Spine:         return {0.0F, 0.12F * s, 0.0F};
        case GaitJointId::Spine1:        return {0.0F, 0.14F * s, 0.0F};
        case GaitJointId::Chest:         return {0.0F, 0.16F * s, 0.0F};
        case GaitJointId::Neck:          return {0.0F, 0.14F * s, 0.0F};
        case GaitJointId::Head:          return {0.0F, 0.10F * s, 0.0F};
        case GaitJointId::HeadTip:       return {0.0F, 0.14F * s, 0.0F};
        case GaitJointId::LeftShoulder:  return {0.08F * s, 0.12F * s, 0.0F};
        case GaitJointId::LeftUpperArm:  return {0.11F * s, 0.0F, 0.0F};
        case GaitJointId::LeftForearm:   return {0.28F * s, 0.0F, 0.0F};
        case GaitJointId::LeftHand:      return {0.25F * s, 0.0F, 0.0F};
        case GaitJointId::LeftThumb:     return {0.05F * s, -0.02F * s, 0.03F * s};
        case GaitJointId::LeftFingers:   return {0.09F * s, 0.0F, 0.0F};
        case GaitJointId::RightShoulder: return {-0.08F * s, 0.12F * s, 0.0F};
        case GaitJointId::RightUpperArm: return {-0.11F * s, 0.0F, 0.0F};
        case GaitJointId::RightForearm:  return {-0.28F * s, 0.0F, 0.0F};
        case GaitJointId::RightHand:     return {-0.25F * s, 0.0F, 0.0F};
        case GaitJointId::RightThumb:    return {-0.05F * s, -0.02F * s, 0.03F * s};
        case GaitJointId::RightFingers:  return {-0.09F * s, 0.0F, 0.0F};
        case GaitJointId::LeftUpLeg:     return {0.10F * s, -0.04F * s, 0.0F};
        case GaitJointId::LeftLeg:       return {0.0F, -0.44F * s, 0.0F};
        case GaitJointId::LeftFoot:      return {0.0F, -0.43F * s, 0.0F};
        case GaitJointId::LeftToe:       return {0.0F, -0.04F * s, 0.14F * s};
        case GaitJointId::RightUpLeg:    return {-0.10F * s, -0.04F * s, 0.0F};
        case GaitJointId::RightLeg:      return {0.0F, -0.44F * s, 0.0F};
        case GaitJointId::RightFoot:     return {0.0F, -0.43F * s, 0.0F};
        case GaitJointId::RightToe:      return {0.0F, -0.04F * s, 0.14F * s};
    }
    return {};
}

GaitFramePose evaluate_humanoid_gait_pose(float timeSeconds, const GaitSynthParams& params) noexcept {
    GaitFramePose pose{};
    const float t = std::max(finite_or(timeSeconds, 0.0F), 0.0F);
    const float speed = std::clamp(finite_or(params.speedMetersPerSec, 1.4F), 0.0F, 8.0F);
    const float height = std::clamp(finite_or(params.bodyHeightMeters, 1.75F), 0.5F, 3.0F);
    const float strideScale = std::clamp(finite_or(params.strideScale, 1.0F), 0.3F, 2.0F);
    const float armScale = std::clamp(finite_or(params.armSwingScale, 1.0F), 0.0F, 2.0F);

    // Smooth walk (<= 1.8 m/s) -> jog/run (>= 2.8 m/s) blend
    const float jogRaw = std::clamp((speed - 1.8F) / 1.0F, 0.0F, 1.0F);
    const float jog = jogRaw * jogRaw * (3.0F - 2.0F * jogRaw);
    const float moveWeight = std::clamp(speed / 0.4F, 0.0F, 1.0F);

    // Natural stride cadence scales smoothly with speed (walk ~0.95 Hz, jog ~1.45 Hz)
    const float cadenceHz = (params.cadenceHzOverride > 0.05F && std::isfinite(params.cadenceHzOverride))
                                ? std::clamp(params.cadenceHzOverride, 0.1F, 4.0F)
                                : lerp(0.85F, 1.65F, std::clamp(speed / 4.2F, 0.0F, 1.0F));
    const float phase = std::fmod(t * cadenceHz, 1.0F);
    const float thetaL = phase * kTwoPi;
    const float thetaR = (phase + 0.5F) * kTwoPi;

    pose.timeSeconds = t;
    pose.cyclePhase01 = phase;
    pose.jogBlend01 = jog;

    // Stance fraction: walk ~60% (double support), jog ~38% (flight phase!)
    const float stanceDuty = lerp(0.60F, 0.38F, jog);
    const float hipBaseY = 0.95F * (height / 1.75F);
    const float bounceAmp = lerp(0.025F, 0.065F, jog) * moveWeight;
    const float pelvisY = hipBaseY + (std::cos(2.0F * thetaL) * -bounceAmp) - 0.03F * jog * moveWeight;

    pose.rootPosition = {
        std::sin(thetaL) * 0.025F * (1.0F - 0.4F * jog) * moveWeight,
        pelvisY,
        speed * t,
    };

    // Pelvis yaw counter-rotation & forward lean during jog/run
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::Hips)] = {
        lerp(2.0F, 9.0F, jog) * moveWeight,
        std::sin(thetaL) * lerp(6.0F, 10.0F, jog) * moveWeight,
        std::cos(thetaL) * lerp(3.5F, 5.0F, jog) * moveWeight,
    };
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::Spine)] = {
        lerp(1.5F, 6.0F, jog) * moveWeight,
        -std::sin(thetaL) * lerp(4.0F, 7.0F, jog) * moveWeight,
        0.0F,
    };
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::Chest)] = {
        lerp(1.0F, 4.0F, jog) * moveWeight,
        -std::sin(thetaL) * lerp(5.0F, 9.0F, jog) * moveWeight,
        0.0F,
    };

    auto eval_leg = [&](float legPhase01, GaitJointId hipId, GaitJointId kneeId, GaitJointId ankleId, GaitJointId toeId,
                        float& outKneeDeg, bool& outGrounded, float& outFootY) {
        const float p = legPhase01 - std::floor(legPhase01);
        const float ang = p * kTwoPi;
        const float hipFlexAmp = lerp(24.0F, 46.0F, jog) * strideScale * moveWeight;
        const float hipPitch = std::sin(ang) * hipFlexAmp + lerp(4.0F, 12.0F, jog) * moveWeight;

        const bool inStance = (p < stanceDuty) || (moveWeight < 0.05F);
        float kneeFlex = 5.0F;
        float footClearance = 0.0F;
        if (inStance) {
            const float u = p / std::max(stanceDuty, 0.05F);
            // Weight-acceptance shock-absorption bend in early stance
            kneeFlex = lerp(8.0F, 26.0F, jog) * std::sin(u * 3.14159265F) * moveWeight + 4.0F;
        } else {
            const float u = (p - stanceDuty) / std::max(1.0F - stanceDuty, 0.05F);
            const float swingArc = std::sin(u * 3.14159265F);
            kneeFlex = lerp(58.0F, 96.0F, jog) * swingArc * moveWeight + 6.0F;
            footClearance = lerp(0.08F, 0.24F, jog) * swingArc * moveWeight;
        }

        const float anklePitch = inStance ? (-hipPitch * 0.45F) : (10.0F * std::sin(ang) * moveWeight);
        pose.localEulerDeg[static_cast<std::size_t>(hipId)] = {-hipPitch, 0.0F, 0.0F};
        pose.localEulerDeg[static_cast<std::size_t>(kneeId)] = {kneeFlex, 0.0F, 0.0F};
        pose.localEulerDeg[static_cast<std::size_t>(ankleId)] = {anklePitch, 0.0F, 0.0F};
        pose.localEulerDeg[static_cast<std::size_t>(toeId)] = {inStance ? -anklePitch * 0.4F : 0.0F, 0.0F, 0.0F};
        outKneeDeg = kneeFlex;
        outGrounded = inStance;
        outFootY = footClearance;
    };

    eval_leg(phase, GaitJointId::LeftUpLeg, GaitJointId::LeftLeg, GaitJointId::LeftFoot, GaitJointId::LeftToe,
             pose.leftKneeFlexDeg, pose.leftFootGrounded, pose.leftFootHeightMeters);
    eval_leg(phase + 0.5F, GaitJointId::RightUpLeg, GaitJointId::RightLeg, GaitJointId::RightFoot, GaitJointId::RightToe,
             pose.rightKneeFlexDeg, pose.rightFootGrounded, pose.rightFootHeightMeters);

    // Opposite-phase arm swing & jog elbow tuck
    const float armAmp = lerp(22.0F, 52.0F, jog) * armScale * moveWeight;
    const float elbowFlex = lerp(18.0F, 82.0F, jog) * moveWeight;
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::LeftUpperArm)] = {std::sin(thetaR) * armAmp, 0.0F, -72.0F};
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::LeftForearm)] = {-elbowFlex, 0.0F, 0.0F};
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::RightUpperArm)] = {std::sin(thetaL) * armAmp, 0.0F, 72.0F};
    pose.localEulerDeg[static_cast<std::size_t>(GaitJointId::RightForearm)] = {-elbowFlex, 0.0F, 0.0F};
    return pose;
}

std::vector<GaitFramePose> generate_gait_clip(
    float durationSeconds,
    float fps,
    float startSpeedMps,
    float endSpeedMps,
    float bodyHeightMeters) {
    std::vector<GaitFramePose> frames;
    const float dur = std::clamp(finite_or(durationSeconds, 0.0F), 0.0F, 120.0F);
    const float safeFps = std::clamp(finite_or(fps, 60.0F), 1.0F, 240.0F);
    if (dur <= 0.0F) return frames;

    const std::size_t count = static_cast<std::size_t>(std::ceil(dur * safeFps)) + 1U;
    frames.reserve(count);
    const float dt = 1.0F / safeFps;
    float accumZ = 0.0F;
    for (std::size_t i = 0U; i < count; ++i) {
        const float t = static_cast<float>(i) * dt;
        const float u = std::clamp(t / std::max(dur, 1e-4F), 0.0F, 1.0F);
        GaitSynthParams p{};
        p.speedMetersPerSec = std::clamp(
            lerp(finite_or(startSpeedMps, 1.3F), finite_or(endSpeedMps, 1.3F), u), 0.0F, 30.0F);
        p.bodyHeightMeters = std::clamp(finite_or(bodyHeightMeters, 1.75F), 0.1F, 10.0F);
        auto pose = evaluate_humanoid_gait_pose(t, p);
        if (i > 0U) accumZ += p.speedMetersPerSec * dt;
        pose.rootPosition.z = accumZ;
        frames.push_back(pose);
    }
    return frames;
}

std::string export_gait_clip_to_bvh(
    const std::vector<GaitFramePose>& frames,
    float fps,
    float bodyHeightMeters) {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(4);
    ss << "HIERARCHY\n";

    // Build child adjacency lists for recursive BVH hierarchy emission
    std::array<std::vector<std::uint32_t>, kGaitSkeletonJointCount> children;
    for (std::uint32_t i = 1U; i < kGaitSkeletonJointCount; ++i) {
        const int p = kJointParents[i];
        if (p >= 0 && p < static_cast<int>(kGaitSkeletonJointCount)) {
            children[static_cast<std::size_t>(p)].push_back(i);
        }
    }

    std::vector<std::uint32_t> channelOrder;
    auto write_joint = [&](auto&& self, std::uint32_t id, int indent) -> void {
        const std::string pad(static_cast<std::size_t>(indent) * 2U, ' ');
        const auto jEnum = static_cast<GaitJointId>(id);
        const Float3 off = gait_joint_rest_offset(jEnum, bodyHeightMeters);
        ss << pad << (id == 0U ? "ROOT " : "JOINT ") << gait_joint_name(jEnum) << "\n";
        ss << pad << "{\n";
        ss << pad << "  OFFSET " << off.x << " " << off.y << " " << off.z << "\n";
        if (id == 0U) {
            ss << pad << "  CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation\n";
        } else {
            ss << pad << "  CHANNELS 3 Zrotation Xrotation Yrotation\n";
        }
        channelOrder.push_back(id);
        if (children[id].empty()) {
            ss << pad << "  End Site\n" << pad << "  {\n" << pad << "    OFFSET 0.0000 0.0500 0.0000\n" << pad << "  }\n";
        } else {
            for (std::uint32_t ch : children[id]) self(self, ch, indent + 1);
        }
        ss << pad << "}\n";
    };
    write_joint(write_joint, 0U, 0);

    const float safeFps = std::clamp(finite_or(fps, 60.0F), 1.0F, 240.0F);
    ss << "MOTION\n";
    ss << "Frames: " << frames.size() << "\n";
    ss << "Frame Time: " << (1.0F / safeFps) << "\n";
    for (const auto& f : frames) {
        ss << f.rootPosition.x << " " << f.rootPosition.y << " " << f.rootPosition.z;
        for (std::uint32_t id : channelOrder) {
            const auto& e = f.localEulerDeg[id];
            ss << " " << e.z << " " << e.x << " " << e.y;
        }
        ss << "\n";
    }
    return ss.str();
}

}  // namespace dve
