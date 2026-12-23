#pragma once

// Live engine, tyre and collision sound for one vehicle, driven by gameplay state.

#include <cstdint>

#include "dve/audio/mixer.hpp"

namespace dve::audio {

struct VehicleAudioState {
    bool active{};
    float speedFraction{};    // 0..1 of top speed
    float throttle{};         // 0..1
    float skid{};             // 0..1
    float impactSpeed{};      // m/s of the latest collision
    std::uint64_t impactCount{};
    bool spatialized{};       // false: heard from the driver's seat
    AudioEmitterState emitter{};
};

struct VehicleAudioDesc {
    ProceduralPatch engine{procedural_preset_patch(0U)};   // any Engine patch
    ProceduralPatch tires;                                 // empty name: the "Tire Skid" preset
    ProceduralPatch impact;                                // empty name: a car-body crunch
    int gears{5};                                          // 1 = no gear changes
    float engineGain{0.8F};
    float tireGain{0.7F};
    float impactGain{1.0F};
};

class VehicleAudio {
public:
    explicit VehicleAudio(AudioMixer& mixer, VehicleAudioDesc desc = {});
    ~VehicleAudio();
    VehicleAudio(const VehicleAudio&) = delete;
    VehicleAudio& operator=(const VehicleAudio&) = delete;

    // Control thread, once per frame.
    void update(const VehicleAudioState& state, float deltaSeconds) noexcept;
    [[nodiscard]] int gear() const noexcept { return gear_; }             // 0-based
    [[nodiscard]] float engine_speed() const noexcept { return revs_; }   // 0 idle .. 1 redline

private:
    AudioMixer* mixer_{};
    VehicleAudioDesc desc_;
    AudioSourceHandle engine_{};
    AudioSourceHandle tires_{};
    std::size_t throttleIndex_{}, speedIndex_{}, loadIndex_{}, motionIndex_{};
    int gear_{};
    float revs_{};
    float shift_{};
    std::uint64_t lastImpact_{};
};

} // namespace dve::audio
