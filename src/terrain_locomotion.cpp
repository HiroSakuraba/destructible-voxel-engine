#include "dve/terrain_locomotion.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace dve {
namespace {

constexpr Float3 add3(const Float3& a, const Float3& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Float3 sub3(const Float3& a, const Float3& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Float3 mul3(const Float3& v, float s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
constexpr float dot3(const Float3& a, const Float3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Float3 cross3(const Float3& a, const Float3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float len3(const Float3& v) noexcept { return std::sqrt(std::max(0.0F, dot3(v, v))); }
Float3 norm3(const Float3& v, const Float3& fallback = {0.0F, 1.0F, 0.0F}) noexcept {
    const float l = len3(v);
    if (!(l > 1.0e-6F) || !std::isfinite(l)) return fallback;
    return mul3(v, 1.0F / l);
}
Float3 lerp3(const Float3& a, const Float3& b, float t) noexcept {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}
float smoothstep01(float t) noexcept {
    const float u = std::clamp(t, 0.0F, 1.0F);
    return u * u * (3.0F - 2.0F * u);
}
float finite_or(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }
Float3 finite3_or(const Float3& v, const Float3& fallback) noexcept {
    return {finite_or(v.x, fallback.x), finite_or(v.y, fallback.y), finite_or(v.z, fallback.z)};
}

} // namespace

TwoBoneIkPose solve_two_bone_leg_ik(const Float3& hipWorld,
                                    const Float3& targetWorld,
                                    const Float3& poleWorldDir,
                                    float upperLength,
                                    float lowerLength) noexcept {
    TwoBoneIkPose out{};
    out.hipWorld = hipWorld;
    const float l1 = std::max(std::isfinite(upperLength) ? upperLength : 0.45F, 1.0e-4F);
    const float l2 = std::max(std::isfinite(lowerLength) ? lowerLength : 0.45F, 1.0e-4F);
    const Float3 delta = sub3(targetWorld, hipWorld);
    const float rawDist = len3(delta);
    const float minReach = std::abs(l1 - l2) + 1.0e-4F;
    const float maxReach = (l1 + l2) * 0.9995F;
    out.reachedTarget = (rawDist >= minReach && rawDist <= maxReach);
    const float dist = std::clamp(rawDist, minReach, maxReach);
    const Float3 axis = norm3(delta, {0.0F, -1.0F, 0.0F});

    // Project pole direction orthogonal to hip->ankle axis to define the bend plane.
    const Float3 poleProj = sub3(poleWorldDir, mul3(axis, dot3(poleWorldDir, axis)));
    Float3 bendDir = norm3(poleProj, {0.0F, 0.0F, 0.0F});
    if (len3(bendDir) < 0.5F) {
        const Float3 fallbackRef = std::abs(axis.y) < 0.9F ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F};
        bendDir = norm3(cross3(axis, fallbackRef), {0.0F, 0.0F, 1.0F});
    }

    // Law of cosines: distance along hip->ankle axis and perpendicular knee offset.
    const float cosAlpha = std::clamp((l1 * l1 + dist * dist - l2 * l2) / (2.0F * l1 * dist), -1.0F, 1.0F);
    const float sinAlpha = std::sqrt(std::max(0.0F, 1.0F - cosAlpha * cosAlpha));
    const float along = l1 * cosAlpha;
    const float outBend = l1 * sinAlpha;

    out.kneeWorld = add3(hipWorld, add3(mul3(axis, along), mul3(bendDir, outBend)));
    out.ankleWorld = add3(hipWorld, mul3(axis, dist));
    return out;
}

TerrainGroundSampler make_deformable_ground_sampler(const DeformableGround& ground) {
    return [&ground](const Float3& probeOrigin, float /*maxProbeDepth*/) -> std::optional<TerrainGroundSample> {
        GroundQueryResult q{};
        if (!ground.query(probeOrigin.x, probeOrigin.z, q)) return std::nullopt;
        TerrainGroundSample sample{};
        sample.height = q.height;
        sample.normal = norm3(q.normal, {0.0F, 1.0F, 0.0F});
        sample.walkable = sample.normal.y > 0.35F;
        return sample;
    };
}

TerrainLocomotionSolver::TerrainLocomotionSolver(std::vector<LocomotionLegSpec> legs,
                                                 TerrainLocomotionConfig config)
    : specs_(std::move(legs)), config_(config) {
    pose_.legs.resize(specs_.size());
}

TerrainLocomotionSolver TerrainLocomotionSolver::make_biped(float hipHeightMeters,
                                                            float stanceHalfWidth,
                                                            TerrainLocomotionConfig config) {
    const float h = std::max(hipHeightMeters, 0.3F);
    const float legSeg = h * 0.54F;
    std::vector<LocomotionLegSpec> legs{
        {{-stanceHalfWidth, h, 0.0F}, {-stanceHalfWidth, 0.0F, 0.0F}, legSeg, legSeg, 0.06F, 0.13F, 0.0F, {0.0F, 0.0F, 1.0F}},
        {{+stanceHalfWidth, h, 0.0F}, {+stanceHalfWidth, 0.0F, 0.0F}, legSeg, legSeg, 0.06F, 0.13F, 0.5F, {0.0F, 0.0F, 1.0F}},
    };
    return TerrainLocomotionSolver(std::move(legs), config);
}

TerrainLocomotionSolver TerrainLocomotionSolver::make_quadruped(float hipHeightMeters,
                                                                float halfWidth,
                                                                float halfLength,
                                                                TerrainLocomotionConfig config) {
    const float h = std::max(hipHeightMeters, 0.25F);
    const float legSeg = h * 0.56F;
    // Diagonal trot phasing: FL=0.0, BR=0.0, FR=0.5, BL=0.5
    std::vector<LocomotionLegSpec> legs{
        {{-halfWidth, h, +halfLength}, {-halfWidth, 0.0F, +halfLength}, legSeg, legSeg, 0.05F, 0.08F, 0.0F, {0.0F, 0.0F, -1.0F}},
        {{+halfWidth, h, +halfLength}, {+halfWidth, 0.0F, +halfLength}, legSeg, legSeg, 0.05F, 0.08F, 0.5F, {0.0F, 0.0F, -1.0F}},
        {{-halfWidth, h, -halfLength}, {-halfWidth, 0.0F, -halfLength}, legSeg, legSeg, 0.05F, 0.08F, 0.5F, {0.0F, 0.0F, +1.0F}},
        {{+halfWidth, h, -halfLength}, {+halfWidth, 0.0F, -halfLength}, legSeg, legSeg, 0.05F, 0.08F, 0.0F, {0.0F, 0.0F, +1.0F}},
    };
    return TerrainLocomotionSolver(std::move(legs), config);
}

Float3 TerrainLocomotionSolver::local_to_world(const Float3& root, float yaw, const Float3& local) const noexcept {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {
        root.x + local.x * c + local.z * s,
        root.y + local.y,
        root.z - local.x * s + local.z * c,
    };
}

Float3 TerrainLocomotionSolver::local_dir_to_world(float yaw, const Float3& localDir) const noexcept {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {
        localDir.x * c + localDir.z * s,
        localDir.y,
        -localDir.x * s + localDir.z * c,
    };
}

bool TerrainLocomotionSolver::opposite_leg_swinging(std::size_t legIndex) const noexcept {
    if (specs_.size() < 2U) return false;
    const float myPhase = specs_[legIndex].phaseOffset;
    for (std::size_t i = 0U; i < specs_.size(); ++i) {
        if (i == legIndex) continue;
        float diff = std::abs(specs_[i].phaseOffset - myPhase);
        if (diff > 0.5F) diff = 1.0F - diff;
        // Legs out of phase (opposite group) should not swing simultaneously.
        if (diff > 0.25F && pose_.legs[i].swinging) return true;
    }
    return false;
}

void TerrainLocomotionSolver::reset(const LocomotionBodyInput& bodyIn, const TerrainGroundSampler& sampler) {
    LocomotionBodyInput body = bodyIn;
    body.rootPosition = finite3_or(body.rootPosition, {});
    body.velocity = finite3_or(body.velocity, {});
    body.yawRadians = finite_or(body.yawRadians, 0.0F);
    body.yawRateRadiansPerSec = finite_or(body.yawRateRadiansPerSec, 0.0F);
    pose_.legs.resize(specs_.size());
    pose_.pelvisOffsetY = 0.0F;
    pose_.bankRollRadians = 0.0F;
    pose_.pitchSlopeRadians = 0.0F;
    pose_.gaitPhase = 0.0F;

    for (std::size_t i = 0U; i < specs_.size(); ++i) {
        const auto& spec = specs_[i];
        auto& leg = pose_.legs[i];
        Float3 worldFoot = local_to_world(body.rootPosition, body.yawRadians, spec.restFootLocal);
        Float3 normal{0.0F, 1.0F, 0.0F};
        if (sampler) {
            const Float3 probe{worldFoot.x,
                               body.rootPosition.y + spec.hipOffsetLocal.y + config_.probeStartAboveHip,
                               worldFoot.z};
            if (const auto hit = sampler(probe, config_.probeDepthMeters);
                hit && hit->walkable && std::isfinite(hit->height)) {
                worldFoot.y = hit->height;
                normal = norm3(hit->normal);
            }
        }
        leg.plantedWorld = worldFoot;
        leg.plantedNormal = normal;
        leg.swingStartWorld = worldFoot;
        leg.swingTargetWorld = worldFoot;
        leg.swingTargetNormal = normal;
        leg.footWorld = worldFoot;
        leg.footNormal = normal;
        leg.swingProgress = 1.0F;
        leg.swinging = false;
        leg.justPlanted = false;

        const Float3 hipWorld = local_to_world(body.rootPosition, body.yawRadians, spec.hipOffsetLocal);
        const Float3 poleWorld = local_dir_to_world(body.yawRadians, spec.kneePoleLocal);
        leg.ik = solve_two_bone_leg_ik(hipWorld, leg.footWorld, poleWorld,
                                       spec.upperLegLength, spec.lowerLegLength);
    }
    initialized_ = true;
}

const LocomotionPoseOutput& TerrainLocomotionSolver::update(float deltaSeconds,
                                                            const LocomotionBodyInput& bodyIn,
                                                            const TerrainGroundSampler& sampler,
                                                            DeformableGround* stampTarget) {
    if (!initialized_ || pose_.legs.size() != specs_.size()) {
        reset(bodyIn, sampler);
    }
    // Non-finite root/yaw would poison the pose permanently; hold last pose.
    if (!std::isfinite(bodyIn.rootPosition.x) || !std::isfinite(bodyIn.rootPosition.y) ||
        !std::isfinite(bodyIn.rootPosition.z) || !std::isfinite(bodyIn.yawRadians)) {
        return pose_;
    }
    LocomotionBodyInput body = bodyIn;
    body.velocity = finite3_or(body.velocity, {});
    body.yawRateRadiansPerSec = finite_or(body.yawRateRadiansPerSec, 0.0F);
    const float dt = std::isfinite(deltaSeconds) && deltaSeconds > 0.0F ? std::min(deltaSeconds, 0.1F) : 0.0F;
    const float horizSpeed = std::hypot(body.velocity.x, body.velocity.z);
    const float strideLen = std::clamp(
        finite_or(config_.baseStrideLength, 0.85F) * (0.55F + 0.35F * horizSpeed),
        0.2F, std::max(0.2F, finite_or(config_.maxStrideLength, 1.6F)));
    if (horizSpeed > config_.idleSpeedThreshold && strideLen > 1.0e-3F) {
        pose_.gaitPhase = std::fmod(pose_.gaitPhase + (horizSpeed / strideLen) * dt, 1.0F);
    }

    const float swingDuration = std::max(0.06F, config_.swingDurationSeconds / std::clamp(0.75F + 0.25F * horizSpeed, 0.75F, 2.2F));
    const float leadTime = 0.5F * swingDuration;

    float minFootDeltaY = std::numeric_limits<float>::max();
    Float3 avgNormal{0.0F, 0.0F, 0.0F};
    std::uint32_t normalCount = 0U;

    for (std::size_t i = 0U; i < specs_.size(); ++i) {
        const auto& spec = specs_[i];
        auto& leg = pose_.legs[i];
        leg.justPlanted = false;

        // Compute ideal predicted foothold under current body velocity.
        const Float3 restWorld = local_to_world(body.rootPosition, body.yawRadians, spec.restFootLocal);
        Float3 predicted{
            restWorld.x + body.velocity.x * leadTime,
            restWorld.y,
            restWorld.z + body.velocity.z * leadTime,
        };
        Float3 predictedNormal{0.0F, 1.0F, 0.0F};
        bool foundGround = false;
        if (sampler && body.grounded) {
            const Float3 probe{predicted.x,
                               body.rootPosition.y + spec.hipOffsetLocal.y + config_.probeStartAboveHip,
                               predicted.z};
            if (const auto hit = sampler(probe, config_.probeDepthMeters);
                hit && hit->walkable && std::isfinite(hit->height) &&
                norm3(hit->normal).y >= config_.maxWalkableSlopeCos) {
                const float clampedY = std::clamp(
                    hit->height,
                    body.rootPosition.y - std::max(0.0F, finite_or(config_.maxStepDownMeters, 0.75F)),
                    body.rootPosition.y + std::max(0.0F, finite_or(config_.maxStepUpMeters, 0.55F)));
                predicted.y = clampedY;
                predictedNormal = norm3(hit->normal);
                foundGround = true;
            }
        }
        if (!foundGround) {
            predicted.y = body.rootPosition.y + spec.restFootLocal.y;
        }

        if (!leg.swinging) {
            // Trigger a new step when the planted foot lags behind the desired foothold.
            const float dx = predicted.x - leg.plantedWorld.x;
            const float dz = predicted.z - leg.plantedWorld.z;
            const float dy = predicted.y - leg.plantedWorld.y;
            const float lagHoriz = std::hypot(dx, dz);
            const float trigger = horizSpeed > config_.idleSpeedThreshold
                                      ? std::min(config_.stepTriggerDistance, strideLen * 0.45F)
                                      : config_.stepTriggerDistance * 1.15F;
            const bool needStep = body.grounded &&
                                  (lagHoriz > trigger || std::abs(dy) > 0.25F) &&
                                  !opposite_leg_swinging(i);
            if (needStep) {
                leg.swinging = true;
                leg.swingProgress = 0.0F;
                leg.swingStartWorld = leg.plantedWorld;
                leg.swingTargetWorld = predicted;
                leg.swingTargetNormal = predictedNormal;
            } else {
                leg.footWorld = leg.plantedWorld;
                leg.footNormal = leg.plantedNormal;
            }
        }

        if (leg.swinging) {
            // Continuously refine landing target while in early/mid swing.
            if (leg.swingProgress < 0.75F) {
                leg.swingTargetWorld = predicted;
                leg.swingTargetNormal = predictedNormal;
            }
            leg.swingProgress = std::min(1.0F, leg.swingProgress + dt / swingDuration);
            const float t = smoothstep01(leg.swingProgress);
            Float3 pos = lerp3(leg.swingStartWorld, leg.swingTargetWorld, t);
            // Parabolic lift arc clears the higher of start/target plus terrain rise.
            const float rise = std::max(0.0F, leg.swingTargetWorld.y - leg.swingStartWorld.y);
            const float lift = std::min(config_.maxStepHeight, config_.baseStepHeight + 0.5F * rise);
            pos.y += 4.0F * leg.swingProgress * (1.0F - leg.swingProgress) * lift;
            leg.footWorld = pos;
            leg.footNormal = norm3(lerp3(leg.plantedNormal, leg.swingTargetNormal, t));

            if (leg.swingProgress >= 1.0F) {
                leg.swinging = false;
                leg.justPlanted = true;
                leg.plantedWorld = leg.swingTargetWorld;
                leg.plantedNormal = leg.swingTargetNormal;
                leg.footWorld = leg.plantedWorld;
                leg.footNormal = leg.plantedNormal;
                if (stampTarget != nullptr) {
                    const float pressure = std::clamp(0.65F + 0.12F * horizSpeed, 0.4F, 1.0F);
                    stampTarget->stamp_footprint(leg.plantedWorld.x, leg.plantedWorld.z,
                                                 body.yawRadians,
                                                 spec.footHalfWidth, spec.footHalfLength, pressure);
                }
            }
        }

        minFootDeltaY = std::min(minFootDeltaY, leg.footWorld.y - body.rootPosition.y);
        avgNormal = add3(avgNormal, leg.footNormal);
        ++normalCount;
    }

    // Smoothly lower/raise pelvis so the lowest foot stays within leg reach.
    const float desiredPelvisY =
        normalCount > 0U
            ? std::clamp(minFootDeltaY,
                         -std::max(0.0F, finite_or(config_.maxPelvisDropMeters, 0.35F)),
                         std::max(0.0F, finite_or(config_.maxStepUpMeters, 0.55F)))
            : 0.0F;
    const float smoothRate = std::max(0.0F, finite_or(config_.pelvisSmoothRate, 12.0F));
    const float alpha =
        dt > 0.0F ? std::clamp(1.0F - std::exp(-smoothRate * dt), 0.0F, 1.0F) : 0.0F;
    pose_.pelvisOffsetY += (desiredPelvisY - pose_.pelvisOffsetY) * alpha;

    // Banking lean into turns and gentle pitch along ground slope.
    const float maxBank = std::max(0.0F, finite_or(config_.maxBankRadians, 0.22F));
    const float desiredBank = std::clamp(-body.yawRateRadiansPerSec * horizSpeed * 0.06F,
                                         -maxBank, maxBank);
    pose_.bankRollRadians += (desiredBank - pose_.bankRollRadians) * alpha;
    if (normalCount > 0U) {
        const Float3 n = norm3(avgNormal);
        const Float3 fwd = local_dir_to_world(body.yawRadians, {0.0F, 0.0F, 1.0F});
        const float slopeDot = std::clamp(dot3(n, fwd), -0.7F, 0.7F);
        const float desiredPitch = -std::asin(slopeDot) * 0.35F;
        pose_.pitchSlopeRadians += (desiredPitch - pose_.pitchSlopeRadians) * alpha;
    }

    // Solve final 2-bone IK for every leg from the adjusted pelvis height.
    const Float3 adjustedRoot{body.rootPosition.x, body.rootPosition.y + pose_.pelvisOffsetY, body.rootPosition.z};
    for (std::size_t i = 0U; i < specs_.size(); ++i) {
        const auto& spec = specs_[i];
        auto& leg = pose_.legs[i];
        const Float3 hipWorld = local_to_world(adjustedRoot, body.yawRadians, spec.hipOffsetLocal);
        const Float3 poleWorld = local_dir_to_world(body.yawRadians, spec.kneePoleLocal);
        leg.ik = solve_two_bone_leg_ik(hipWorld, leg.footWorld, poleWorld,
                                       spec.upperLegLength, spec.lowerLegLength);
    }

    return pose_;
}

} // namespace dve
