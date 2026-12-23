#include "dve/rtp_effect_timeline.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace dve::rtp {
namespace {
float smooth(float low, float high, float value) noexcept {
    if (!(high > low)) return value >= high ? 1.0F : 0.0F;
    const float t = std::clamp((value - low) / (high - low), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}
} // namespace

float RtpEffectTimeline::feed(float seconds) const noexcept {
    if (seconds < 0.0F) return 0.0F;
    if (steady()) return feedLevel * smooth(0.0F, std::max(feedStart, 1.0e-3F), seconds);
    if (seconds < feedStart) return 0.0F;
    return feedLevel * (1.0F - smooth(feedHold, feedEnd, seconds));
}

float RtpEffectTimeline::visibility(float seconds) const noexcept {
    return steady() ? 1.0F : 1.0F - smooth(fadeStart, fadeEnd, seconds);
}

std::span<const RtpEffectBeat> RtpEffectTimeline::beats_between(float from, float to) const noexcept {
    const auto by_time = [](const RtpEffectBeat& beat, float time) { return beat.time < time; };
    const auto first = std::lower_bound(beats.begin(), beats.end(), from, by_time);
    const auto last = std::lower_bound(first, beats.end(), std::max(from, to), by_time);
    return {first, last};
}

RtpEffectTimeline make_effect_timeline(RtpEffectKind kind) {
    RtpEffectTimeline timeline;
    timeline.kind = kind;
    switch (kind) {
    case RtpEffectKind::Steady:
    case RtpEffectKind::Tendrils:
        timeline.feedStart = 0.6F;
        break;
    case RtpEffectKind::Explosion:
        // Three detonations a beat apart, climbing as they go.
        timeline.beats = {{0.0F, {0.0F, 0.3F, 0.0F}, 1.0F, 1.45F},
                          {0.13F, {-0.57F, 1.0F, 0.15F}, 0.57F, 0.9F},
                          {0.25F, {0.5F, 1.53F, -0.12F}, 0.5F, 0.8F}};
        timeline.feedStart = 0.2F; timeline.feedHold = 1.5F; timeline.feedEnd = 3.1F;
        timeline.feedLevel = 0.6F;
        timeline.fadeStart = 4.4F; timeline.fadeEnd = 6.4F; timeline.duration = 7.2F;
        break;
    case RtpEffectKind::Shockwave:
        timeline.beats = {{0.0F, {0.0F, 0.15F, 0.0F}, 1.0F, 1.6F}};
        timeline.pushSeconds = 0.55F;
        timeline.fadeStart = 1.4F; timeline.fadeEnd = 2.8F; timeline.duration = 3.2F;
        break;
    case RtpEffectKind::Splash:
        timeline.beats = {{0.0F, {0.0F, 0.2F, 0.0F}, 1.0F, 1.2F}, {0.1F, {0.25F, 0.3F, -0.2F}, 0.5F, 0.7F}};
        timeline.pushSeconds = 0.06F;
        timeline.fadeStart = 1.5F; timeline.fadeEnd = 2.4F; timeline.duration = 2.6F;
        break;
    case RtpEffectKind::Impact:
        timeline.beats = {{0.0F, {0.0F, 0.2F, 0.0F}, 0.7F, 0.8F}};
        timeline.pushSeconds = 0.05F;
        timeline.feedStart = 0.05F; timeline.feedHold = 0.15F; timeline.feedEnd = 0.45F;
        timeline.feedLevel = 0.3F;
        timeline.fadeStart = 0.9F; timeline.fadeEnd = 1.8F; timeline.duration = 2.0F;
        break;
    }
    return timeline;
}

RtpEffectKind effect_kind_for_preset(std::string_view name) noexcept {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto has = [&](const char* word) { return lower.find(word) != std::string::npos; };
    if (has("shockwave")) return RtpEffectKind::Shockwave;
    if (has("explosion") || has("blast")) return RtpEffectKind::Explosion;
    if (has("venom") || has("tendril")) return RtpEffectKind::Tendrils;
    if (has("blood") || has("splash")) return RtpEffectKind::Splash;
    if (has("impact")) return RtpEffectKind::Impact;
    return RtpEffectKind::Steady;
}

} // namespace dve::rtp
