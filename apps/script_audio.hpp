#pragma once
// Plays what a game's scripts ask for (world.play_sound and friends, dve::ScriptSoundCommand) on the mixer.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dve/audio/mixer.hpp"
#include "dve/audio/procedural_sound.hpp"
#include "dve/content_source.hpp"
#include "dve/game_script.hpp"

namespace dve::player {

class ScriptAudioDriver {
public:
    ScriptAudioDriver(audio::AudioMixer& mixer, const ContentSource& content) : mixer_(mixer), content_(content) {}

    // Messages about sounds that cannot be played, each told once.
    [[nodiscard]] std::vector<std::string> play(const std::vector<ScriptSoundCommand>& commands) {
        std::vector<std::string> told;
        for (const ScriptSoundCommand& c : commands) {
            using Kind = ScriptSoundCommand::Kind;
            switch (c.kind) {
            case Kind::Play: {
                const audio::ProceduralPatch* patch = patch_of(c.name, told);
                if (patch == nullptr) break;
                audio::PlayProceduralDesc d; d.patch = *patch; for (const auto& [key, value] : c.dials) if (!d.patch.set(key, value)) tell("sound '" + c.name + "' has no dial '" + key + "'", told);
                d.bus = bus_of(c.bus); d.gain = c.volume.value_or(1.0F); d.pitch = c.pitch; d.velocity = c.strength; d.spatialized = c.position.has_value();
                if (c.position) d.emitter = emitter(*c.position); if (c.delay > 0.0F) d.sampleFrame = later(c.delay);
                if (const auto source = mixer_.play_procedural(d)) remember(c.sound, {source, d.patch.model});
                break;
            }
            case Kind::Tone: {
                float pitch = 1.0F; const audio::SampleId sample = tone(c, pitch); if (!sample) break;
                audio::PlaySampleDesc d; d.sample = sample; d.bus = bus_of(c.bus); d.gain = c.volume.value_or(1.0F); d.pitch = pitch * c.pitch; d.spatialized = c.position.has_value();
                if (c.position) d.emitter = emitter(*c.position); if (c.delay > 0.0F) d.sampleFrame = later(c.delay);
                if (const auto source = mixer_.play_sample(d)) remember(c.sound, {source, std::nullopt});
                break;
            }
            case Kind::Change: {
                const auto at = playing_.find(c.sound); if (at == playing_.end()) break;
                if (c.volume) (void)mixer_.set_source_gain(at->second.source, *c.volume);
                if (c.position) (void)mixer_.set_source_emitter(at->second.source, emitter(*c.position));
                if (at->second.model) for (const auto& [key, value] : c.dials) if (const auto i = audio::find_procedural_parameter(*at->second.model, key); i != audio::kProceduralNotFound) (void)mixer_.set_procedural_parameter(at->second.source, i, value);
                break;
            }
            case Kind::Strike: if (const auto at = playing_.find(c.sound); at != playing_.end()) (void)mixer_.trigger_procedural(at->second.source, c.strength); break;
            case Kind::Stop: if (const auto at = playing_.find(c.sound); at != playing_.end()) { (void)mixer_.stop(at->second.source, c.fade); playing_.erase(at); } break;
            case Kind::StopAll: for (const auto& [id, p] : playing_) (void)mixer_.stop(p.source, c.fade); playing_.clear(); break;
            case Kind::Bus: { const audio::AudioBusId bus = bus_of(c.name); auto p = mixer_.bus_parameters(bus); p.gain = c.volume.value_or(1.0F); (void)mixer_.set_bus_parameters(bus, p); break; }
            }
        }
        return told;
    }
    void listen(Float3 eye, Float3 target, Float3 up) {
        audio::AudioListenerState l; l.position = {eye.x, eye.y, eye.z}; const Float3 f{target.x - eye.x, target.y - eye.y, target.z - eye.z}; const float n = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        if (n > 1.0e-5F) l.forward = {f.x / n, f.y / n, f.z / n}; l.up = {up.x, up.y, up.z}; mixer_.set_listener(l);
    }

private:
    struct Playing { audio::AudioSourceHandle source; std::optional<audio::ProceduralModel> model; };
    struct Tone { float hertz{}, ratio{}, seconds{}, bell{}; audio::SampleId sample; };

    static audio::AudioEmitterState emitter(Float3 p) { audio::AudioEmitterState e; e.position = {p.x, p.y, p.z}; e.minDistanceMeters = 4.0F; e.maxDistanceMeters = 250.0F; return e; }
    static audio::AudioBusId bus_of(const std::string& name) {
        using B = audio::AudioBusId;
        return name == "music" ? B::Music : name == "voice" ? B::Dialogue : name == "ambience" ? B::Ambience : name == "interface" ? B::UserInterface : name == "all" ? B::Master : B::Effects;
    }
    [[nodiscard]] std::uint64_t later(float seconds) const { return mixer_.current_frame() + static_cast<std::uint64_t>(seconds * static_cast<float>(mixer_.sample_rate())); }
    void remember(std::uint64_t sound, Playing p) { if (playing_.size() > 4096U) playing_.erase(playing_.begin()); playing_.insert_or_assign(sound, p); }
    void tell(std::string message, std::vector<std::string>& told) { if (told_.size() < 64U && told_.insert(message).second) told.push_back(std::move(message)); }

    const audio::ProceduralPatch* patch_of(const std::string& name, std::vector<std::string>& told) {
        if (const auto at = patches_.find(name); at != patches_.end()) return at->second ? &*at->second : nullptr;
        std::optional<audio::ProceduralPatch> patch; std::string why = "there is no such preset";
        if (name.ends_with(".dveproc")) { ContentError e; if (const auto text = content_.read_text(name, &e, 65536U)) patch = audio::parse_procedural_patch(*text, &why); else why = e.message; }
        else patch = audio::procedural_preset_patch(std::string_view(name));
        if (!patch) tell("sound '" + name + "': " + why, told);
        const auto& kept = patches_.emplace(name, std::move(patch)).first->second; return kept ? &*kept : nullptr;
    }
    // A glide between two pitches that dies away. The mixer has room for few samples, so once half of them are taken another
    // tone of the same shape is played faster or slower.
    audio::SampleId tone(const ScriptSoundCommand& c, float& pitch) {
        const float ratio = c.toHertz / c.hertz; const Tone* closest = nullptr; float off = 1.0e9F;
        for (const Tone& t : tones_) {
            const float d = std::abs(std::log2(t.hertz / c.hertz)) + 4.0F * std::abs(std::log2(t.ratio / ratio)) + std::abs(std::log2(t.seconds / c.seconds)) + std::abs(t.bell - c.bell);
            if (d < off) { off = d; closest = &t; }
        }
        if (closest != nullptr && (off < 0.02F || tones_.size() >= audio::kMaxResidentSamples / 2U)) { pitch = c.hertz / closest->hertz; return closest->sample; }
        audio::ResidentSampleDesc desc; const auto rate = mixer_.sample_rate(); desc.name = "tone " + std::to_string(tones_.size()); desc.sampleRate = rate; desc.channels = 1;
        const auto frames = static_cast<std::size_t>(c.seconds * static_cast<float>(rate)); desc.samples.resize(std::max<std::size_t>(frames, 64U)); double phase = 0.0;
        for (std::size_t i = 0; i < desc.samples.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(rate), u = t / c.seconds;
            phase += 6.283185307179586 * static_cast<double>(c.hertz * std::pow(ratio, u)) / rate;
            const float rise = std::min(t / 0.012F, 1.0F), fall = std::pow(0.001F, u) * std::clamp((1.0F - u) * 20.0F, 0.0F, 1.0F), p = static_cast<float>(phase);
            const float over = 0.32F * std::sin(2.0F * p) * std::pow(0.001F, u) + 0.18F * std::sin(2.99F * p) * std::pow(0.001F, 2.0F * u) + 0.10F * std::sin(5.4F * p) * std::pow(0.001F, 4.0F * u);
            desc.samples[i] = 0.7F * rise * fall * (std::sin(p) + std::clamp(c.bell, 0.0F, 2.0F) * over);
        }
        std::string error; const audio::SampleId sample = mixer_.register_resident_sample(std::move(desc), &error);
        if (sample) tones_.push_back({c.hertz, ratio, c.seconds, c.bell, sample}); return sample;
    }

    audio::AudioMixer& mixer_; const ContentSource& content_;
    std::map<std::uint64_t, Playing> playing_; std::map<std::string, std::optional<audio::ProceduralPatch>> patches_; std::vector<Tone> tones_; std::set<std::string> told_;
};

} // namespace dve::player
