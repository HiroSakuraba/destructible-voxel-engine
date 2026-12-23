#include "dve/audio/vehicle_audio.hpp"

#include <algorithm>
#include <cmath>

namespace dve::audio {
namespace {

constexpr float kShiftSeconds = 0.22F;

float unit(float value) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0F, 1.0F) : 0.0F; }

// Road speed at which a gear reaches redline. Lower gears are closer together in speed.
float gear_top(int gear, int gears) noexcept {
    return std::pow(static_cast<float>(gear + 1) / static_cast<float>(gears), 1.15F);
}

} // namespace

VehicleAudio::VehicleAudio(AudioMixer& mixer, VehicleAudioDesc desc) : mixer_(&mixer), desc_(std::move(desc)) {
    desc_.gears = std::clamp(desc_.gears, 1, 10);
    if (desc_.engine.model != ProceduralModel::Engine) desc_.engine = procedural_preset_patch(0U);
    if (desc_.tires.name.empty()) desc_.tires = procedural_preset_patch(std::string_view("Tire Skid")).value_or(ProceduralPatch::make_default(ProceduralModel::Friction));
    if (desc_.impact.name.empty()) {
        desc_.impact = procedural_preset_patch(std::string_view("Hollow Metal Barrel")).value_or(ProceduralPatch::make_default(ProceduralModel::Impact));
        // Crumpling panels rather than a ringing drum: dead metal, tearing, trim and glass flying.
        (void)desc_.impact.apply("damping=0.03 support=30 irregularity=0.12 crack=0.7 crack_time=0.12 crack_density=500 "
                                 "crack_hz=1600 shards=35 shard_hz=2400 shard_ring=0.05 shard_level=0.5 thump=1 thump_hz=75");
        desc_.impact.name = "Car body crunch";
    }
    throttleIndex_ = find_procedural_parameter(ProceduralModel::Engine, "throttle");
    speedIndex_ = find_procedural_parameter(ProceduralModel::Engine, "speed");
    loadIndex_ = find_procedural_parameter(ProceduralModel::Engine, "load");
    motionIndex_ = find_procedural_parameter(ProceduralModel::Friction, "motion");
}

VehicleAudio::~VehicleAudio() {
    if (engine_) (void)mixer_->stop(engine_, 0.1F);
    if (tires_) (void)mixer_->stop(tires_, 0.1F);
}

void VehicleAudio::update(const VehicleAudioState& state, float deltaSeconds) noexcept {
    deltaSeconds = std::isfinite(deltaSeconds) ? std::clamp(deltaSeconds, 0.0F, 0.25F) : 0.0F;
    if (!state.active) {
        if (engine_) (void)mixer_->stop(engine_, 0.25F);
        if (tires_) (void)mixer_->stop(tires_, 0.1F);
        engine_ = tires_ = {};
        gear_ = 0;
        revs_ = shift_ = 0.0F;
        lastImpact_ = state.impactCount;
        return;
    }
    const float speed = unit(state.speedFraction);
    const float throttle = unit(state.throttle);
    const float skid = unit(state.skid);
    if (!engine_) {
        PlayProceduralDesc play;
        play.patch = desc_.engine;
        (void)play.patch.set("throttle", throttle);
        (void)play.patch.set("speed", 0.0F);
        play.priority = AudioPriority::Hero;
        play.gain = desc_.engineGain;
        play.spatialized = state.spatialized;
        play.emitter = state.emitter;
        engine_ = mixer_->play_procedural(play);
        lastImpact_ = state.impactCount;
    }
    // Shift up near redline, down once the lower gear would sit comfortably below it. The gap
    // between the two stops the box hunting.
    shift_ = std::max(0.0F, shift_ - deltaSeconds);
    if (shift_ <= 0.0F) {
        if (gear_ + 1 < desc_.gears && speed > gear_top(gear_, desc_.gears) * 0.94F) { ++gear_; shift_ = kShiftSeconds; }
        else if (gear_ > 0 && speed < gear_top(gear_ - 1, desc_.gears) * 0.68F) { --gear_; shift_ = kShiftSeconds; }
    }
    // Wheelspin lets the engine run ahead of the road.
    const float road = speed / gear_top(gear_, desc_.gears) + 0.25F * skid * throttle * (1.0F - speed);
    // Pulling away, the clutch slips and the engine revs above road speed.
    const float target = unit(std::max(road, 0.22F * throttle));
    revs_ += (target - revs_) * (1.0F - std::exp(-deltaSeconds * 14.0F));
    const float pedal = shift_ > 0.0F ? throttle * 0.15F : throttle;
    (void)mixer_->set_procedural_parameter(engine_, throttleIndex_, pedal);
    (void)mixer_->set_procedural_parameter(engine_, speedIndex_, std::min(0.985F, revs_));
    (void)mixer_->set_procedural_parameter(engine_, loadIndex_, pedal * (1.0F - 0.5F * revs_));
    if (state.spatialized) {
        (void)mixer_->set_source_emitter(engine_, state.emitter);
        if (tires_) (void)mixer_->set_source_emitter(tires_, state.emitter);
    }

    if (skid > 0.04F) {
        if (!tires_) {
            PlayProceduralDesc play;
            play.patch = desc_.tires;
            play.priority = AudioPriority::Important;
            play.gain = 0.0F;
            play.spatialized = state.spatialized;
            play.emitter = state.emitter;
            tires_ = mixer_->play_procedural(play);
        }
        (void)mixer_->set_procedural_parameter(tires_, motionIndex_, 0.35F + 0.65F * std::max(skid, speed));
        (void)mixer_->set_source_gain(tires_, desc_.tireGain * std::sqrt(skid));
    } else if (tires_) {
        (void)mixer_->stop(tires_, 0.12F);
        tires_ = {};
    }

    if (state.impactCount > lastImpact_) {
        PlayProceduralDesc play;
        play.patch = desc_.impact;
        const float force = unit(state.impactSpeed / 25.0F);
        (void)play.patch.set("strength", 0.15F + 0.85F * force);
        // A bump does not tear metal or throw glass.
        (void)play.patch.set("shards", play.patch.get("shards") * force);
        (void)play.patch.set("crack", play.patch.get("crack") * force);
        play.priority = AudioPriority::Important;
        play.gain = desc_.impactGain * (0.2F + 0.8F * force);
        play.spatialized = state.spatialized;
        play.emitter = state.emitter;
        (void)mixer_->play_procedural(play);
    }
    lastImpact_ = state.impactCount;
}

} // namespace dve::audio
