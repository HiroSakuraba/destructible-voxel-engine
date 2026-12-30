#pragma once

// Physically weighted cinema camera rigs for DVE (MIT, inspired by IchoTolotos/bloodgrip).
// Supports 18 physical camera mounts (handheld, shoulder, Steadicam, tripod, dolly, crane,
// car rig, drone, etc.), distance-coupled footsteps/breath/tremor dynamics, real cinema lens
// presets, shot-size framing solver, and seamless mid-shot mount handoff.

#include "dve/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dve {

enum class CameraMountKind : std::uint8_t {
    LockedTripod = 0,
    FluidHeadTripod,
    HandheldLight,
    ShoulderRig,
    EasyRig,
    Steadicam,
    GimbalHandheld,
    SliderTrack,
    DollyRails,
    Technocrane,
    JibArm,
    RussianArmCar,
    HoodMountCar,
    CableCam,
    FpvRacingDrone,
    CinemaHeavyDrone,
    UnderwaterHousing,
    SnorriCamBody,
};

enum class CinemaLensPreset : std::uint8_t {
    UltraWide18mm = 0,
    Wide24mm,
    Classic35mm,
    Standard50mm,
    Portrait85mm,
    Telephoto135mm,
    Anamorphic40mm,
};

enum class ShotFramingSize : std::uint8_t {
    ExtremeCloseUp = 0,
    CloseUp,
    MediumCloseUp,
    MediumShot,
    MediumWide,
    FullBody,
    WideEstablishing,
    OverTheShoulder,
};

struct CameraMountProfile {
    CameraMountKind kind{CameraMountKind::ShoulderRig};
    float massKg{6.5F};
    float posStiffness{36.0F};
    float posDamping{9.5F};
    float rotStiffness{42.0F};
    float rotDamping{10.5F};
    float footstepAmplitudeMeters{0.022F};
    float breathAmplitudeRad{0.004F};
    float breathHz{0.24F};
    float handTremorRad{0.0018F};
    float strideLengthMeters{0.72F};
    float maxAngularSpeedRadPerSec{4.0F};
};

struct CinemaLensSpec {
    CinemaLensPreset preset{CinemaLensPreset::Standard50mm};
    float focalLengthMm{50.0F};
    float sensorHeightMm{24.0F};
    float tStop{2.0F};
    float anamorphicSqueeze{1.0F};
    float breathingFactor{0.015F};
};

struct CameraShotMark {
    float timeSeconds{0.0F};
    Float3 position{};
    Float3 lookAt{0.0F, 0.0F, -1.0F};
    float rollRadians{0.0F};
    float focalLengthMm{0.0F};  // <= 0 keeps lens preset focal length
};

struct CameraRigFrame {
    float timeSeconds{0.0F};
    Float3 position{};
    Float3 lookAt{0.0F, 0.0F, -1.0F};
    float rollRadians{0.0F};
    float verticalFovRadians{0.46F};
    float focalLengthMm{50.0F};
    float focusDistanceMeters{3.0F};
    float fStop{2.0F};
    float linearSpeedMetersPerSec{0.0F};
    float angularSpeedRadPerSec{0.0F};
    bool exceedsRigLimit{false};
};

[[nodiscard]] CameraMountProfile camera_mount_profile(CameraMountKind kind) noexcept;
[[nodiscard]] CinemaLensSpec cinema_lens_spec(CinemaLensPreset preset) noexcept;
[[nodiscard]] float lens_vertical_fov_radians(float focalLengthMm, float sensorHeightMm = 24.0F) noexcept;

// Computes ideal camera stand-off position for a requested shot size given subject height & lens.
[[nodiscard]] Float3 solve_shot_framing_position(
    const Float3& subjectCenter,
    const Float3& subjectForward,
    float subjectHeightMeters,
    ShotFramingSize shotSize,
    const CinemaLensSpec& lens) noexcept;

class WeightedCameraRig {
public:
    explicit WeightedCameraRig(
        CameraMountKind mount = CameraMountKind::ShoulderRig,
        CinemaLensPreset lens = CinemaLensPreset::Standard50mm,
        std::uint32_t seed = 1337U) noexcept;

    void set_mount(CameraMountKind kind, float handoffDurationSeconds = 0.0F) noexcept;
    void set_lens(CinemaLensPreset preset) noexcept;
    void reset(const Float3& position, const Float3& lookAt, float rollRadians = 0.0F) noexcept;

    // Steps physical camera body toward target position/lookAt with spring-damper inertia,
    // ground-distance-coupled footsteps (stopping cleanly when camera stops), breath, and tremor.
    [[nodiscard]] CameraRigFrame update(
        float dtSeconds,
        const Float3& targetPosition,
        const Float3& targetLookAt,
        float targetRollRadians = 0.0F) noexcept;

    // Evaluates an entire keyframed shot timeline with smooth Catmull-Rom marks and rig physics.
    [[nodiscard]] std::vector<CameraRigFrame> record_take(
        const std::vector<CameraShotMark>& marks,
        float startSeconds,
        float endSeconds,
        float fps = 60.0F);

private:
    CameraMountProfile currentMount_{};
    CameraMountProfile targetMount_{};
    float handoffElapsed_{1.0F};
    float handoffDuration_{0.0F};
    CinemaLensSpec lens_{};
    std::uint32_t seed_{1337U};

    Float3 pos_{};
    Float3 vel_{};
    Float3 lookPos_{0.0F, 0.0F, -1.0F};
    Float3 lookVel_{};
    float roll_{0.0F};
    float rollVel_{0.0F};
    float elapsedSeconds_{0.0F};
    float distanceTraveled_{0.0F};
    bool initialized_{false};
};

}  // namespace dve
