#pragma once

// Physically based combustion & exhaust-waveguide engine synthesizer adapted from Firing Order (MIT).
// See third_party/firing_order/NOTICE.md.
//
// Runs 2x-oversampled (96 kHz internal) 1D pipe-wave, valve-flow, combustion, turbo/supercharger,
// and drivetrain simulation for 18 presets with zero external dependencies and no allocations
// during render().

#include "dve/audio/audio_asset.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

namespace dve::audio {

inline constexpr std::uint32_t kFiringOrderSampleRate = 48000U;

struct FiringOrderPresetInfo {
    std::string_view name;
    std::string_view description;
    float idleRpm{};
    float redlineRpm{};
    int cylinders{};
    int gears{};
    bool propeller{};
};

struct FiringOrderTelemetry {
    double rpm{};
    double throttle{};
    double pedal{};
    double brake{};
    double clutch{};
    double manifoldAtm{};
    double boostBar{};
    double speedKmh{};
    double powerKw{};
    double torqueNm{};
    double wheelSlip{};
    double accelG{};
    int gear{};
    bool running{false};
    bool revLimiter{false};
    bool shifting{false};
    bool launchControl{false};
    bool automatic{false};
    bool tractionControl{true};
};

enum class FiringOrderShiftResult : std::uint8_t { Ok, AtEnd, TooFast };

// List all built-in engine presets (18 presets: V8/V10/V12, flat-six, rotary, aircraft, diesel, etc.).
[[nodiscard]] std::span<const FiringOrderPresetInfo> firing_order_presets();
[[nodiscard]] std::size_t find_firing_order_preset(std::string_view name);

class FiringOrderEngine {
public:
    explicit FiringOrderEngine(std::size_t presetIndex, bool calibrate = true);
    ~FiringOrderEngine();
    FiringOrderEngine(const FiringOrderEngine&) = delete;
    FiringOrderEngine& operator=(const FiringOrderEngine&) = delete;
    FiringOrderEngine(FiringOrderEngine&&) noexcept;
    FiringOrderEngine& operator=(FiringOrderEngine&&) noexcept;

    [[nodiscard]] std::size_t preset_index() const noexcept;
    [[nodiscard]] std::string_view name() const noexcept;

    void start();
    void warm_start();
    void set_throttle(double value) noexcept; // 0..1
    void set_brake(double value) noexcept;    // 0..1
    void set_clutch(double value) noexcept;   // 0..1 (1 = depressed)
    void set_automatic(bool on) noexcept;
    void set_traction_control(bool on) noexcept;
    void set_neutral() noexcept;
    FiringOrderShiftResult shift(int direction) noexcept; // +1 up, -1 down

    // Renders stereo 48 kHz samples (2x oversampled internally). Allocation-free.
    void render(float* left, float* right, std::size_t frames) noexcept;

    [[nodiscard]] FiringOrderTelemetry telemetry() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Bakes a stereo 48 kHz AudioAsset clip from any Firing Order preset (ready for AudioMixer / .dvesample).
[[nodiscard]] DecodedAudioAsset bake_firing_order_clip(std::size_t presetIndex,
                                                       float durationSeconds,
                                                       double throttle = 0.35,
                                                       bool warmStart = true);

} // namespace dve::audio
