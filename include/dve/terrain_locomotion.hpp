#pragma once

// Clean-room MIT 3D semi-procedural uneven-terrain locomotion & foot-planting solver for DVE.
// Supports arbitrary leg counts (biped, quadruped, hexapod), predicted foothold placement over
// slopes/stairs/cratered voxel terrain, analytic 2-bone leg IK, smooth pelvis height & banking
// adjustment, and direct footprint stamping into dve::DeformableGround.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "dve/deformable_ground.hpp"
#include "dve/types.hpp"

namespace dve {

struct TerrainGroundSample {
    float height{};
    Float3 normal{0.0F, 1.0F, 0.0F};
    bool walkable{true};
};

using TerrainGroundSampler = std::function<std::optional<TerrainGroundSample>(const Float3& probeOrigin,
                                                                              float maxProbeDepth)>;

struct LocomotionLegSpec {
    Float3 hipOffsetLocal{};      // hip socket in character-local space (X right, Y up, Z forward)
    Float3 restFootLocal{};       // nominal planted foot in character-local space (Y typically 0)
    float upperLegLength{0.45F};
    float lowerLegLength{0.45F};
    float footHalfWidth{0.06F};
    float footHalfLength{0.13F};
    float phaseOffset{0.0F};      // [0, 1) gait cycle phase offset (e.g., 0.0 / 0.5 for biped)
    Float3 kneePoleLocal{0.0F, 0.0F, 1.0F}; // preferred knee bend direction in character-local space
};

struct TerrainLocomotionConfig {
    float baseStrideLength{0.85F};
    float maxStrideLength{1.6F};
    float baseStepHeight{0.18F};
    float maxStepHeight{0.45F};
    float maxStepUpMeters{0.55F};
    float maxStepDownMeters{0.75F};
    float stepTriggerDistance{0.32F};
    float swingDurationSeconds{0.24F};
    float pelvisSmoothRate{12.0F};
    float maxPelvisDropMeters{0.35F};
    float maxBankRadians{0.22F};
    float maxWalkableSlopeCos{0.5F}; // ~60 degrees
    float probeStartAboveHip{0.35F};
    float probeDepthMeters{2.2F};
    float idleSpeedThreshold{0.08F};
};

struct LocomotionBodyInput {
    Float3 rootPosition{};
    Float3 velocity{};            // world-space horizontal + vertical velocity (m/s)
    float yawRadians{};           // heading around +Y (0 = +Z forward)
    float yawRateRadiansPerSec{}; // angular velocity for turn banking
    bool grounded{true};
};

struct TwoBoneIkPose {
    Float3 hipWorld{};
    Float3 kneeWorld{};
    Float3 ankleWorld{};
    bool reachedTarget{true};
};

struct LocomotionLegState {
    Float3 plantedWorld{};
    Float3 plantedNormal{0.0F, 1.0F, 0.0F};
    Float3 swingStartWorld{};
    Float3 swingTargetWorld{};
    Float3 swingTargetNormal{0.0F, 1.0F, 0.0F};
    Float3 footWorld{};
    Float3 footNormal{0.0F, 1.0F, 0.0F};
    TwoBoneIkPose ik{};
    float swingProgress{1.0F};    // 1.0 = planted, [0, 1) = swinging
    bool swinging{false};
    bool justPlanted{false};      // true on the exact tick the foot lands (for audio / ground stamps)
};

struct LocomotionPoseOutput {
    float pelvisOffsetY{};        // vertical offset to apply to character pelvis/hips
    float bankRollRadians{};      // lateral lean into turns
    float pitchSlopeRadians{};    // forward slope lean
    float gaitPhase{};            // normalized [0, 1) cycle phase
    std::vector<LocomotionLegState> legs;
};

// Analytic 2-bone IK solver with pole-vector plane alignment and full-extension clamp.
[[nodiscard]] TwoBoneIkPose solve_two_bone_leg_ik(const Float3& hipWorld,
                                                  const Float3& targetWorld,
                                                  const Float3& poleWorldDir,
                                                  float upperLength,
                                                  float lowerLength) noexcept;

// Wraps a DeformableGround heightfield as a TerrainGroundSampler.
// The sampler captures `ground` by reference: it must outlive the sampler.
[[nodiscard]] TerrainGroundSampler make_deformable_ground_sampler(const DeformableGround& ground);

class TerrainLocomotionSolver {
public:
    explicit TerrainLocomotionSolver(std::vector<LocomotionLegSpec> legs,
                                     TerrainLocomotionConfig config = {});

    [[nodiscard]] static TerrainLocomotionSolver make_biped(float hipHeightMeters = 0.92F,
                                                            float stanceHalfWidth = 0.14F,
                                                            TerrainLocomotionConfig config = {});
    [[nodiscard]] static TerrainLocomotionSolver make_quadruped(float hipHeightMeters = 0.72F,
                                                                float halfWidth = 0.22F,
                                                                float halfLength = 0.48F,
                                                                TerrainLocomotionConfig config = {});

    void reset(const LocomotionBodyInput& body, const TerrainGroundSampler& sampler);

    [[nodiscard]] const LocomotionPoseOutput& update(float deltaSeconds,
                                                     const LocomotionBodyInput& body,
                                                     const TerrainGroundSampler& sampler,
                                                     DeformableGround* stampTarget = nullptr);

    [[nodiscard]] const LocomotionPoseOutput& pose() const noexcept { return pose_; }
    [[nodiscard]] const TerrainLocomotionConfig& config() const noexcept { return config_; }
    void set_config(const TerrainLocomotionConfig& config) noexcept { config_ = config; }

private:
    [[nodiscard]] Float3 local_to_world(const Float3& root, float yaw, const Float3& local) const noexcept;
    [[nodiscard]] Float3 local_dir_to_world(float yaw, const Float3& localDir) const noexcept;
    [[nodiscard]] bool opposite_leg_swinging(std::size_t legIndex) const noexcept;

    std::vector<LocomotionLegSpec> specs_;
    TerrainLocomotionConfig config_{};
    LocomotionPoseOutput pose_{};
    bool initialized_{false};
};

} // namespace dve
