#pragma once

// The thunder of dve/lightning.hpp: three seconds late for every kilometre, a crack from close by, a low roll from afar.
// The sound itself is the "blast" model of procedural_sound.hpp, where each piece of a crooked channel is a shock of its own.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dve/audio/mixer.hpp"
#include "dve/audio/procedural_sound.hpp"
#include "dve/lightning.hpp"

namespace dve::audio {

// What a flash sounds like `meters` away.
[[nodiscard]] inline ProceduralPatch thunder_patch(const LightningFlash& f, float meters) {
    ProceduralPatch p = procedural_preset_patch("Close Lightning & Thunder").value_or(ProceduralPatch::make_default(ProceduralModel::Blast));
    const float km = std::max(meters, 1.0F) * 0.001F, close = 1.0F / (1.0F + 4.0F * km * km); float length = 0.0F;
    for (const Float3& foot : f.feet) length += std::sqrt((foot.x - f.top.x) * (foot.x - f.top.x) + (foot.y - f.top.y) * (foot.y - f.top.y) + (foot.z - f.top.z) * (foot.z - f.top.z));
    const bool cloud = f.kind == LightningKind::Cloud; // the part inside the cloud is the longer one; from afar all of it is heard, one after the other
    (void)p.set("channel", std::clamp(0.0012F * length + (cloud ? 3.0F : 2.2F) + 0.9F * km, 0.5F, 8.0F)); (void)p.set("channel_near", std::clamp(km, 0.02F, 6.0F));
    (void)p.set("strokes", static_cast<float>(std::clamp<std::size_t>(f.strokes.size(), 1U, 5U))); (void)p.set("energy", std::clamp(0.75F * std::pow(f.kiloamperes / 30.0F, 0.25F), 0.4F, 1.0F));
    (void)p.set("shock_time", std::clamp(4.0F * std::sqrt(f.kiloamperes / 30.0F) * (1.0F + 0.35F * km), 2.0F, 30.0F)); (void)p.set("shock", cloud ? 0.8F : 1.2F);
    (void)p.set("boom", 0.5F * close); (void)p.set("roar", 0.35F * close + 0.05F); (void)p.set("roar_hz", 120.0F + 160.0F * close); (void)p.set("roar_time", std::min(4.0F + km, 6.0F));
    p.seed = f.id | 1U; return p;
}
[[nodiscard]] inline float thunder_level(float meters) noexcept { // the model grows quieter by itself up to six kilometres
    const float km = meters * 0.001F; return km >= kThunderMeters * 0.001F ? 0.0F : std::min(1.0F, 6.0F / std::max(km, 0.1F)) * std::clamp((kThunderMeters * 0.001F - km) / 6.0F, 0.0F, 1.0F);
}

class Thunder {
public:
    struct Due { double at{}; float meters{}; LightningFlash flash; };
    void add(const LightningFlash& f, float meters) { if (meters < kThunderMeters && waiting_.size() < 64U) waiting_.push_back({f.start + static_cast<double>(meters / kSoundMetersPerSecond), meters, f}); }
    // Plays what is due by now, from the side on which it struck.
    int update(AudioMixer& mixer, double seconds, Float3 ear, Float3 ahead, float loud) {
        int played = 0;
        std::erase_if(waiting_, [&](const Due& d) {
            if (d.at > seconds) return d.at > seconds + 60.0; // the clock was set back
            if (loud <= 0.0F || seconds - d.at > 1.0) return true;
            const float n = std::max(std::hypot(ahead.x, ahead.z), 1.0e-4F), fx = ahead.x / n, fz = ahead.z / n; const Float3& foot = d.flash.kind == LightningKind::Ground && !d.flash.feet.empty() ? d.flash.feet.front() : d.flash.top;
            const float x = foot.x - ear.x, z = foot.z - ear.z, far = std::max(std::hypot(x, z), 1.0F);
            PlayProceduralDesc play; play.patch = thunder_patch(d.flash, d.meters); play.bus = AudioBusId::Ambience; play.priority = AudioPriority::Important; play.gain = loud * thunder_level(d.meters); play.variation = d.flash.id | 1U;
            play.emitter.position = {0.8F * (z * fx - x * fz) / far, 0.3F, -0.8F * (x * fx + z * fz) / far}; play.emitter.reverbSend = 0.25F; // beside the ear: the way it has come is in its sound already
            if (mixer.play_procedural(play)) ++played;
            return true;
        });
        return played;
    }
    [[nodiscard]] std::size_t waiting() const noexcept { return waiting_.size(); }
private:
    std::vector<Due> waiting_;
};

} // namespace dve::audio
