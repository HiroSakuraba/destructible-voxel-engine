#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "dve/transform.hpp"

namespace dve::rtp {

// When an effect releases fuel, smoke and pressure. A one-shot reads as beats (a hard first hit,
// smaller follow-ups a beat later and higher up), a feed that keeps the column alive, then a long
// fade; a steady effect ramps up once and holds.
//
// The explosion and impact beats follow the timing of pixelfx's "big explosion" and
// "small explosion" (MIT, see third_party/pixelfx-NOTICE.md).
enum class RtpEffectKind : std::uint8_t {
    Steady,      // a fire or a smoke column
    Explosion,   // fireball that climbs into a mushroom
    Shockwave,   // cold ring racing out along the ground
    Impact,      // small burst, also what triggerImpact sets off
    Tendrils,    // thin glowing streams winding around each other
    Splash,      // heavy crown thrown up that falls back
};

struct RtpEffectBeat {
    float time{};        // seconds from the trigger
    Float3 offset{};     // in main-blast radii from the emitter
    float radius{1.0F};  // in main-blast radii
    float power{1.0F};
};

struct RtpEffectTimeline {
    RtpEffectKind kind{RtpEffectKind::Steady};
    std::vector<RtpEffectBeat> beats;
    float pushSeconds{0.08F};     // how long each beat drives gas outwards
    float feedStart{}, feedHold{}, feedEnd{};   // full from start to hold, gone by end
    float feedLevel{1.0F};
    float fadeStart{}, fadeEnd{}; // the remaining smoke clears over this window
    float duration{};             // 0: never ends

    [[nodiscard]] bool steady() const noexcept { return duration <= 0.0F; }
    [[nodiscard]] bool finished(float seconds) const noexcept { return !steady() && seconds >= duration; }
    [[nodiscard]] float feed(float seconds) const noexcept;      // 0..feedLevel
    [[nodiscard]] float visibility(float seconds) const noexcept; // 1 .. 0 over the fade
    // Beats that start in [from, to).
    [[nodiscard]] std::span<const RtpEffectBeat> beats_between(float from, float to) const noexcept;
};

[[nodiscard]] RtpEffectTimeline make_effect_timeline(RtpEffectKind kind);
// Chosen from the preset's name and whether it burns.
[[nodiscard]] RtpEffectKind effect_kind_for_preset(std::string_view name) noexcept;

} // namespace dve::rtp
