#include "dve/camera_rig_weights.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {

constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] Float3 finite3(const Float3& v, const Float3& fb = {}) noexcept {
    return {finite_or(v.x, fb.x), finite_or(v.y, fb.y), finite_or(v.z, fb.z)};
}
[[nodiscard]] float lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
[[nodiscard]] Float3 add3(const Float3& a, const Float3& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] Float3 sub3(const Float3& a, const Float3& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Float3 scale3(const Float3& a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] float dot3(const Float3& a, const Float3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
[[nodiscard]] Float3 cross3(const Float3& a, const Float3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] float len3(const Float3& v) noexcept { return std::sqrt(std::max(dot3(v, v), 0.0F)); }
[[nodiscard]] Float3 normalize_or(const Float3& v, const Float3& fb) noexcept {
    const float l = len3(v);
    return (l > 1e-6F) ? scale3(v, 1.0F / l) : fb;
}

[[nodiscard]] CameraMountProfile blend_profiles(
    const CameraMountProfile& a,
    const CameraMountProfile& b,
    float t) noexcept {
    const float u = std::clamp(t, 0.0F, 1.0F);
    const float s = u * u * (3.0F - 2.0F * u);
    CameraMountProfile p = b;
    p.massKg = lerp(a.massKg, b.massKg, s);
    p.posStiffness = lerp(a.posStiffness, b.posStiffness, s);
    p.posDamping = lerp(a.posDamping, b.posDamping, s);
    p.rotStiffness = lerp(a.rotStiffness, b.rotStiffness, s);
    p.rotDamping = lerp(a.rotDamping, b.rotDamping, s);
    p.footstepAmplitudeMeters = lerp(a.footstepAmplitudeMeters, b.footstepAmplitudeMeters, s);
    p.breathAmplitudeRad = lerp(a.breathAmplitudeRad, b.breathAmplitudeRad, s);
    p.breathHz = lerp(a.breathHz, b.breathHz, s);
    p.handTremorRad = lerp(a.handTremorRad, b.handTremorRad, s);
    p.strideLengthMeters = lerp(a.strideLengthMeters, b.strideLengthMeters, s);
    p.maxAngularSpeedRadPerSec = lerp(a.maxAngularSpeedRadPerSec, b.maxAngularSpeedRadPerSec, s);
    return p;
}

[[nodiscard]] float smooth_tremor(float t, std::uint32_t seed) noexcept {
    const float p1 = static_cast<float>(seed & 255U) * 0.031F;
    const float p2 = static_cast<float>((seed >> 8U) & 255U) * 0.047F;
    return 0.55F * std::sin(t * 7.3F + p1) + 0.30F * std::sin(t * 13.7F + p2) + 0.15F * std::sin(t * 23.1F);
}

[[nodiscard]] Float3 catmull_rom(
    const Float3& p0,
    const Float3& p1,
    const Float3& p2,
    const Float3& p3,
    float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    auto eval = [&](float a, float b, float c, float d) {
        return 0.5F * ((2.0F * b) + (-a + c) * t +
                       (2.0F * a - 5.0F * b + 4.0F * c - d) * t2 +
                       (-a + 3.0F * b - 3.0F * c + d) * t3);
    };
    return {eval(p0.x, p1.x, p2.x, p3.x), eval(p0.y, p1.y, p2.y, p3.y), eval(p0.z, p1.z, p2.z, p3.z)};
}

}  // namespace

CameraMountProfile camera_mount_profile(CameraMountKind kind) noexcept {
    CameraMountProfile p{};
    p.kind = kind;
    switch (kind) {
        case CameraMountKind::LockedTripod:
            return {kind, 18.0F, 400.0F, 40.0F, 400.0F, 40.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 1.2F};
        case CameraMountKind::FluidHeadTripod:
            return {kind, 16.0F, 220.0F, 28.0F, 65.0F, 16.0F, 0.0F, 0.0F, 0.0F, 0.0002F, 1.0F, 1.8F};
        case CameraMountKind::HandheldLight:
            return {kind, 2.5F, 55.0F, 11.0F, 60.0F, 11.0F, 0.032F, 0.0065F, 0.27F, 0.0038F, 0.70F, 5.5F};
        case CameraMountKind::ShoulderRig:
            return {kind, 7.5F, 38.0F, 10.5F, 44.0F, 11.5F, 0.022F, 0.0042F, 0.24F, 0.0018F, 0.74F, 3.6F};
        case CameraMountKind::EasyRig:
            return {kind, 9.0F, 32.0F, 10.0F, 36.0F, 11.0F, 0.015F, 0.0030F, 0.23F, 0.0012F, 0.75F, 3.2F};
        case CameraMountKind::Steadicam:
            return {kind, 14.0F, 20.0F, 8.8F, 26.0F, 10.0F, 0.005F, 0.0010F, 0.20F, 0.0003F, 0.80F, 2.4F};
        case CameraMountKind::GimbalHandheld:
            return {kind, 3.2F, 46.0F, 12.5F, 85.0F, 17.0F, 0.010F, 0.0006F, 0.22F, 0.0004F, 0.72F, 4.5F};
        case CameraMountKind::SliderTrack:
            return {kind, 12.0F, 95.0F, 19.5F, 110.0F, 21.0F, 0.0F, 0.0F, 0.0F, 0.0001F, 1.0F, 2.0F};
        case CameraMountKind::DollyRails:
            return {kind, 90.0F, 28.0F, 10.5F, 48.0F, 14.0F, 0.0F, 0.0F, 0.0F, 0.0002F, 1.0F, 2.2F};
        case CameraMountKind::Technocrane:
            return {kind, 160.0F, 16.0F, 8.0F, 28.0F, 10.5F, 0.0F, 0.0F, 0.0F, 0.0003F, 1.0F, 1.6F};
        case CameraMountKind::JibArm:
            return {kind, 45.0F, 24.0F, 9.5F, 38.0F, 12.0F, 0.0F, 0.0F, 0.0F, 0.0004F, 1.0F, 2.1F};
        case CameraMountKind::RussianArmCar:
            return {kind, 120.0F, 26.0F, 9.5F, 42.0F, 12.5F, 0.004F, 0.0F, 0.0F, 0.0014F, 2.0F, 3.0F};
        case CameraMountKind::HoodMountCar:
            return {kind, 22.0F, 140.0F, 22.0F, 160.0F, 24.0F, 0.003F, 0.0F, 0.0F, 0.0022F, 1.8F, 4.0F};
        case CameraMountKind::CableCam:
            return {kind, 18.0F, 22.0F, 9.0F, 45.0F, 13.0F, 0.0F, 0.0F, 0.0F, 0.0005F, 1.0F, 2.8F};
        case CameraMountKind::FpvRacingDrone:
            return {kind, 0.9F, 95.0F, 14.0F, 110.0F, 15.0F, 0.0F, 0.0F, 0.0F, 0.0015F, 1.0F, 12.0F};
        case CameraMountKind::CinemaHeavyDrone:
            return {kind, 14.0F, 18.0F, 8.4F, 30.0F, 11.0F, 0.0F, 0.0F, 0.0F, 0.0006F, 1.0F, 2.5F};
        case CameraMountKind::UnderwaterHousing:
            return {kind, 11.0F, 12.0F, 8.5F, 16.0F, 9.5F, 0.004F, 0.0050F, 0.16F, 0.0005F, 1.2F, 1.5F};
        case CameraMountKind::SnorriCamBody:
            return {kind, 4.5F, 68.0F, 13.0F, 72.0F, 14.0F, 0.038F, 0.0080F, 0.28F, 0.0020F, 0.72F, 5.0F};
    }
    return p;
}

CinemaLensSpec cinema_lens_spec(CinemaLensPreset preset) noexcept {
    switch (preset) {
        case CinemaLensPreset::UltraWide18mm:  return {preset, 18.0F, 24.0F, 2.8F, 1.0F, 0.008F};
        case CinemaLensPreset::Wide24mm:       return {preset, 24.0F, 24.0F, 1.8F, 1.0F, 0.010F};
        case CinemaLensPreset::Classic35mm:    return {preset, 35.0F, 24.0F, 1.4F, 1.0F, 0.012F};
        case CinemaLensPreset::Standard50mm:   return {preset, 50.0F, 24.0F, 1.4F, 1.0F, 0.015F};
        case CinemaLensPreset::Portrait85mm:   return {preset, 85.0F, 24.0F, 1.4F, 1.0F, 0.018F};
        case CinemaLensPreset::Telephoto135mm: return {preset, 135.0F, 24.0F, 2.0F, 1.0F, 0.022F};
        case CinemaLensPreset::Anamorphic40mm: return {preset, 40.0F, 18.0F, 2.0F, 2.0F, 0.025F};
    }
    return {};
}

float lens_vertical_fov_radians(float focalLengthMm, float sensorHeightMm) noexcept {
    const float f = std::clamp(finite_or(focalLengthMm, 50.0F), 6.0F, 600.0F);
    const float h = std::clamp(finite_or(sensorHeightMm, 24.0F), 4.0F, 70.0F);
    return 2.0F * std::atan(h / (2.0F * f));
}

Float3 solve_shot_framing_position(
    const Float3& subjectCenter,
    const Float3& subjectForward,
    float subjectHeightMeters,
    ShotFramingSize shotSize,
    const CinemaLensSpec& lens) noexcept {
    const float h = std::clamp(finite_or(subjectHeightMeters, 1.75F), 0.1F, 50.0F);
    // Fraction of subject height visible vertically in frame
    float visibleHeightFrac = 1.0F;
    float lateralOffset = 0.0F;
    float verticalOffset = 0.0F;
    switch (shotSize) {
        case ShotFramingSize::ExtremeCloseUp:   visibleHeightFrac = 0.14F; verticalOffset = 0.35F * h; break;
        case ShotFramingSize::CloseUp:          visibleHeightFrac = 0.25F; verticalOffset = 0.32F * h; break;
        case ShotFramingSize::MediumCloseUp:    visibleHeightFrac = 0.42F; verticalOffset = 0.22F * h; break;
        case ShotFramingSize::MediumShot:       visibleHeightFrac = 0.62F; verticalOffset = 0.12F * h; break;
        case ShotFramingSize::MediumWide:       visibleHeightFrac = 0.85F; verticalOffset = 0.05F * h; break;
        case ShotFramingSize::FullBody:         visibleHeightFrac = 1.18F; break;
        case ShotFramingSize::WideEstablishing: visibleHeightFrac = 2.60F; break;
        case ShotFramingSize::OverTheShoulder:  visibleHeightFrac = 0.45F; lateralOffset = 0.38F; verticalOffset = 0.24F * h; break;
    }
    const float vfov = lens_vertical_fov_radians(lens.focalLengthMm, lens.sensorHeightMm);
    const float dist = (0.5F * h * visibleHeightFrac) / std::max(std::tan(0.5F * vfov), 1e-3F);
    const Float3 fwd = normalize_or(finite3(subjectForward, {0.0F, 0.0F, 1.0F}), {0.0F, 0.0F, 1.0F});
    const Float3 right = normalize_or(cross3({0.0F, 1.0F, 0.0F}, fwd), {1.0F, 0.0F, 0.0F});
    const Float3 center = finite3(subjectCenter);
    return add3(add3(add3(center, scale3(fwd, dist)), scale3(right, lateralOffset)), {0.0F, verticalOffset, 0.0F});
}

WeightedCameraRig::WeightedCameraRig(
    CameraMountKind mount,
    CinemaLensPreset lens,
    std::uint32_t seed) noexcept
    : currentMount_(camera_mount_profile(mount)),
      targetMount_(currentMount_),
      lens_(cinema_lens_spec(lens)),
      seed_(seed) {}

void WeightedCameraRig::set_mount(CameraMountKind kind, float handoffDurationSeconds) noexcept {
    const float dur = std::max(finite_or(handoffDurationSeconds, 0.0F), 0.0F);
    if (dur <= 1e-4F) {
        currentMount_ = camera_mount_profile(kind);
        targetMount_ = currentMount_;
        handoffDuration_ = 0.0F;
        handoffElapsed_ = 1.0F;
    } else {
        if (handoffDuration_ > 0.0F && handoffElapsed_ < handoffDuration_) {
            currentMount_ = blend_profiles(currentMount_, targetMount_, handoffElapsed_ / handoffDuration_);
        }
        targetMount_ = camera_mount_profile(kind);
        handoffDuration_ = dur;
        handoffElapsed_ = 0.0F;
    }
}

void WeightedCameraRig::set_lens(CinemaLensPreset preset) noexcept {
    lens_ = cinema_lens_spec(preset);
}

void WeightedCameraRig::reset(const Float3& position, const Float3& lookAt, float rollRadians) noexcept {
    pos_ = finite3(position);
    vel_ = {};
    lookPos_ = finite3(lookAt, {0.0F, 0.0F, -1.0F});
    lookVel_ = {};
    roll_ = finite_or(rollRadians, 0.0F);
    rollVel_ = 0.0F;
    elapsedSeconds_ = 0.0F;
    distanceTraveled_ = 0.0F;
    initialized_ = true;
}

CameraRigFrame WeightedCameraRig::update(
    float dtSeconds,
    const Float3& targetPosition,
    const Float3& targetLookAt,
    float targetRollRadians) noexcept {
    const Float3 tPos = finite3(targetPosition, pos_);
    const Float3 tLook = finite3(targetLookAt, lookPos_);
    const float tRoll = finite_or(targetRollRadians, 0.0F);

    if (!initialized_) {
        reset(tPos, tLook, tRoll);
    }

    const float dt = std::clamp(finite_or(dtSeconds, 0.0F), 0.0F, 0.05F);
    if (handoffDuration_ > 0.0F && handoffElapsed_ < handoffDuration_) {
        handoffElapsed_ = std::min(handoffElapsed_ + dt, handoffDuration_);
        if (handoffElapsed_ >= handoffDuration_) currentMount_ = targetMount_;
    }
    const CameraMountProfile prof = (handoffDuration_ > 0.0F && handoffElapsed_ < handoffDuration_)
                                        ? blend_profiles(currentMount_, targetMount_, handoffElapsed_ / handoffDuration_)
                                        : currentMount_;

    const Float3 prevPos = pos_;
    const Float3 prevDir = normalize_or(sub3(lookPos_, pos_), {0.0F, 0.0F, -1.0F});

    if (dt > 0.0F) {
        // Spring-damper physical body integration (semi-implicit Euler, unconditionally stable substeps)
        const int substeps = 4;
        const float h = dt / static_cast<float>(substeps);
        for (int s = 0; s < substeps; ++s) {
            const Float3 accP = sub3(scale3(sub3(tPos, pos_), prof.posStiffness), scale3(vel_, prof.posDamping));
            vel_ = add3(vel_, scale3(accP, h));
            pos_ = add3(pos_, scale3(vel_, h));

            const Float3 accL = sub3(scale3(sub3(tLook, lookPos_), prof.rotStiffness), scale3(lookVel_, prof.rotDamping));
            lookVel_ = add3(lookVel_, scale3(accL, h));
            lookPos_ = add3(lookPos_, scale3(lookVel_, h));

            const float accR = (tRoll - roll_) * prof.rotStiffness - rollVel_ * prof.rotDamping;
            rollVel_ += accR * h;
            roll_ += rollVel_ * h;
        }
        elapsedSeconds_ += dt;
    }

    const Float3 stepDelta = sub3(pos_, prevPos);
    const float horizStep = std::sqrt(stepDelta.x * stepDelta.x + stepDelta.z * stepDelta.z);
    distanceTraveled_ += horizStep;
    const float linearSpeed = (dt > 1e-6F) ? (len3(stepDelta) / dt) : 0.0F;

    // Ground-coupled footstep bob: amplitude fades smoothly to 0 when camera stops!
    const float walkWeight = std::clamp(linearSpeed / 0.85F, 0.0F, 1.0F);
    const float stride = std::max(prof.strideLengthMeters, 0.25F);
    const float stepPhase = (distanceTraveled_ / stride) * kTwoPi;
    const float bobY = std::abs(std::sin(stepPhase)) * prof.footstepAmplitudeMeters * walkWeight;
    const float swayX = std::sin(stepPhase * 0.5F) * prof.footstepAmplitudeMeters * 0.45F * walkWeight;

    const Float3 fwd = normalize_or(sub3(lookPos_, pos_), {0.0F, 0.0F, -1.0F});
    const Float3 right = normalize_or(cross3(fwd, {0.0F, 1.0F, 0.0F}), {1.0F, 0.0F, 0.0F});
    const Float3 up = normalize_or(cross3(right, fwd), {0.0F, 1.0F, 0.0F});
    const float focusDist = std::max(len3(sub3(lookPos_, pos_)), 0.15F);

    // Operator breathing & fine hand tremor applied to angular aim
    const float breathPitch = std::sin(elapsedSeconds_ * prof.breathHz * kTwoPi) * prof.breathAmplitudeRad;
    const float tremorYaw = smooth_tremor(elapsedSeconds_, seed_) * prof.handTremorRad;
    const float tremorPitch = smooth_tremor(elapsedSeconds_ + 3.7F, seed_ ^ 0x51a7U) * prof.handTremorRad;

    const Float3 finalPos = add3(add3(pos_, scale3(right, swayX)), {0.0F, bobY, 0.0F});
    const Float3 finalLook = add3(
        add3(lookPos_, scale3(up, (breathPitch + tremorPitch) * focusDist)),
        scale3(right, tremorYaw * focusDist));

    const Float3 newDir = normalize_or(sub3(finalLook, finalPos), fwd);
    const float cosAng = std::clamp(dot3(prevDir, newDir), -1.0F, 1.0F);
    const float angSpeed = (dt > 1e-6F) ? (std::acos(cosAng) / dt) : 0.0F;

    CameraRigFrame frame{};
    frame.timeSeconds = elapsedSeconds_;
    frame.position = finalPos;
    frame.lookAt = finalLook;
    frame.rollRadians = roll_ + swayX * 0.35F;
    frame.focalLengthMm = lens_.focalLengthMm;
    frame.verticalFovRadians = lens_vertical_fov_radians(lens_.focalLengthMm, lens_.sensorHeightMm);
    frame.focusDistanceMeters = focusDist;
    frame.fStop = lens_.tStop;
    frame.linearSpeedMetersPerSec = linearSpeed;
    frame.angularSpeedRadPerSec = angSpeed;
    frame.exceedsRigLimit = (angSpeed > prof.maxAngularSpeedRadPerSec);
    return frame;
}

std::vector<CameraRigFrame> WeightedCameraRig::record_take(
    const std::vector<CameraShotMark>& marks,
    float startSeconds,
    float endSeconds,
    float fps) {
    std::vector<CameraRigFrame> frames;
    if (marks.empty() || !std::isfinite(startSeconds) || !std::isfinite(endSeconds) || endSeconds <= startSeconds) {
        return frames;
    }
    const float safeFps = std::clamp(finite_or(fps, 60.0F), 1.0F, 240.0F);
    const float dt = 1.0F / safeFps;
    // Duration can overflow float even when both endpoints are finite; clamp
    // in double before any size_t cast.
    const double duration = static_cast<double>(endSeconds) - static_cast<double>(startSeconds);
    const std::size_t nFrames = static_cast<std::size_t>(
        std::min(std::ceil(duration * static_cast<double>(safeFps)) + 1.0, 100000.0));
    frames.reserve(nFrames);

    // A NaN mark time violates std::sort's strict weak ordering (UB); drop
    // non-finite marks and sanitize the rest.
    std::vector<CameraShotMark> sorted;
    sorted.reserve(marks.size());
    for (auto mark : marks) {
        if (!std::isfinite(mark.timeSeconds)) continue;
        mark.position = finite3(mark.position);
        mark.lookAt = finite3(mark.lookAt);
        mark.rollRadians = finite_or(mark.rollRadians, 0.0F);
        sorted.push_back(mark);
    }
    if (sorted.empty()) return frames;
    std::sort(sorted.begin(), sorted.end(), [](const CameraShotMark& a, const CameraShotMark& b) {
        return a.timeSeconds < b.timeSeconds;
    });

    auto sample_marks = [&](float t, Float3& p, Float3& look, float& r) {
        if (sorted.size() == 1U || t <= sorted.front().timeSeconds) {
            p = sorted.front().position;
            look = sorted.front().lookAt;
            r = sorted.front().rollRadians;
            return;
        }
        if (t >= sorted.back().timeSeconds) {
            p = sorted.back().position;
            look = sorted.back().lookAt;
            r = sorted.back().rollRadians;
            return;
        }
        std::size_t seg = 0U;
        for (std::size_t i = 0U; i + 1U < sorted.size(); ++i) {
            if (t >= sorted[i].timeSeconds && t <= sorted[i + 1U].timeSeconds) {
                seg = i;
                break;
            }
        }
        const std::size_t i0 = (seg > 0U) ? (seg - 1U) : seg;
        const std::size_t i1 = seg;
        const std::size_t i2 = seg + 1U;
        const std::size_t i3 = std::min(seg + 2U, sorted.size() - 1U);
        const float span = std::max(sorted[i2].timeSeconds - sorted[i1].timeSeconds, 1e-5F);
        const float u = std::clamp((t - sorted[i1].timeSeconds) / span, 0.0F, 1.0F);
        p = catmull_rom(sorted[i0].position, sorted[i1].position, sorted[i2].position, sorted[i3].position, u);
        look = catmull_rom(sorted[i0].lookAt, sorted[i1].lookAt, sorted[i2].lookAt, sorted[i3].lookAt, u);
        r = lerp(sorted[i1].rollRadians, sorted[i2].rollRadians, u);
    };

    Float3 p0{}, l0{};
    float r0 = 0.0F;
    sample_marks(startSeconds, p0, l0, r0);
    reset(p0, l0, r0);

    for (std::size_t f = 0U; f < nFrames; ++f) {
        const float t = startSeconds + static_cast<float>(f) * dt;
        Float3 tp{}, tl{};
        float tr = 0.0F;
        sample_marks(t, tp, tl, tr);
        frames.push_back(update(f == 0U ? 0.0F : dt, tp, tl, tr));
    }
    return frames;
}

}  // namespace dve
