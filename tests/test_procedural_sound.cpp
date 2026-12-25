// Procedural sound: every preset behaves, nothing repeats that should not, files round-trip, and
// the mixer, destruction and vehicle integrations manage voices correctly.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "dve/audio/destruction_runtime.hpp"
#include "dve/audio/mixer.hpp"
#include "dve/audio/procedural_sound.hpp"
#include "dve/audio/vehicle_audio.hpp"

namespace {
using namespace dve::audio;

constexpr std::uint32_t kRate = 48000U;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
std::vector<float> perform(const ProceduralPatch& patch, double seconds, std::uint64_t variation = 0, std::uint32_t rate = kRate) {
    ProceduralVoice voice(patch, rate, variation);
    voice.trigger(1.0F);
    std::vector<float> samples(static_cast<std::size_t>(seconds * rate));
    voice.render(samples.data(), samples.size());
    return samples;
}
double rms(const std::vector<float>& samples, std::size_t begin = 0, std::size_t end = static_cast<std::size_t>(-1)) {
    end = std::min(end, samples.size());
    double sum{};
    for (std::size_t i = begin; i < end; ++i) sum += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1U, end - begin)));
}
double similarity(const std::vector<float>& a, const std::vector<float>& b, std::size_t frames) {
    double xy{}, xx{}, yy{};
    for (std::size_t i = 0; i < frames; ++i) {
        const double x = static_cast<double>(a[i]), y = static_cast<double>(b[i]);
        xy += x * y; xx += x * x; yy += y * y;
    }
    return xy / std::sqrt(xx * yy + 1.0e-20);
}
// Share of energy above roughly `hertz`, from a first difference pair of one-pole filters.
double brightness(const std::vector<float>& samples, double hertz) {
    const double k = 1.0 - std::exp(-6.283185307 * hertz / kRate);
    double low{}, low2{}, high{}, all{};
    for (const float s : samples) {
        const double x = static_cast<double>(s);
        low += k * (x - low); low2 += k * (low - low2);
        high += (x - low2) * (x - low2); all += x * x;
    }
    return high / (all + 1.0e-20);
}

void models() {
    std::set<std::string_view> names;
    for (std::size_t m = 0; m < kProceduralModelCount; ++m) {
        const auto model = static_cast<ProceduralModel>(m);
        require(names.insert(procedural_model_name(model)).second, "duplicate model name");
        require(find_procedural_model(procedural_model_name(model)) == model, "model name lookup");
        require(procedural_primary_parameter(model) != kProceduralNotFound, "primary parameter exists");
        std::set<std::string_view> keys;
        const auto parameters = procedural_parameters(model);
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const auto& p = parameters[i];
            const std::string where = std::string(procedural_model_name(model)) + "." + std::string(p.key);
            require(keys.insert(p.key).second, "duplicate parameter " + where);
            require(p.minimum < p.maximum && p.defaultValue >= p.minimum && p.defaultValue <= p.maximum, "range of " + where);
            require(p.curve != ProceduralCurve::Logarithmic || p.minimum > 0.0F, "log range of " + where);
            const float back = procedural_value_from_unit(p, procedural_unit_from_value(p, p.defaultValue));
            require(std::fabs(back - p.defaultValue) <= 1.0e-4F * (p.maximum - p.minimum), "slider round trip of " + where);
            if (i < 10U) require(p.key == procedural_parameters(ProceduralModel::Engine)[i].key, "common parameters share indices");
        }
    }
}

void presets() {
    const auto list = procedural_presets();
    require(list.size() >= 90U, "library size");
    require(list[0].name == "Cross-Plane Muscle V8" && list[33].name == "Voxel Blast Explosion" &&
                list[59].name == "Seismic / Heartbeat Sub-Pulse", "the original 60 ids are kept");
    std::set<std::string_view> names;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string name(list[i].name);
        require(names.insert(list[i].name).second, "duplicate preset " + name);
        std::string error;
        auto checked = ProceduralPatch::make_default(list[i].model);
        const bool applied = checked.apply(list[i].settings, &error);
        require(applied, name + ": " + error);
        // Values outside a slider's range would be clamped silently.
        std::string settings(list[i].settings);
        for (std::size_t at = 0; at < settings.size();) {
            const std::size_t equals = settings.find('=', at), end = std::min(settings.find(' ', at), settings.size());
            const float wanted = std::stof(settings.substr(equals + 1U, end - equals - 1U));
            require(std::fabs(checked.get(settings.substr(at, equals - at)) - wanted) < 1.0e-3F * (1.0F + std::fabs(wanted)),
                    name + ": out-of-range " + settings.substr(at, end - at));
            at = end + 1U;
        }
        const auto patch = procedural_preset_patch(i);
        const auto samples = perform(patch, 4.0, 3U);
        double peak{}, mean{};
        for (const float s : samples) {
            require(std::isfinite(s), name + " is not finite");
            peak = std::max(peak, std::fabs(static_cast<double>(s)));
            mean += static_cast<double>(s);
        }
        require(peak < 1.0, name + " exceeds full scale");
        require(peak > 0.03, name + " is inaudible");
        require(std::fabs(mean) / static_cast<double>(samples.size()) < 0.01, name + " has a DC offset");
    }
}

void variation() {
    for (const char* name : {"Fissile Shale / Slate Clink", "Granite Boulder Impact", "Crystal / Quartz Shatter", "Wood Crack & Splinter",
                             "Concrete Collapse & Rubble", "Ceramic / Brick Smash", "Voxel Blast Explosion", "Close Lightning & Thunder"}) {
        const auto patch = procedural_preset_patch(std::string_view(name));
        require(patch.has_value(), name);
        // Average over pairs: two hits may resemble each other by chance.
        double total{};
        const auto first = perform(*patch, 0.2, 1U);
        for (std::uint64_t take = 2; take < 8; ++take) total += std::fabs(similarity(first, perform(*patch, 0.2, take), 9600U));
        require(total / 6.0 < 0.75, std::string(name) + " repeats itself: " + std::to_string(total / 6.0));
        require(similarity(first, perform(*patch, 0.2, 1U), 9600U) > 0.999999, std::string(name) + " is reproducible");
    }
    ProceduralVoice voice(*procedural_preset_patch(std::string_view("Ceramic / Brick Smash")), kRate, 5U);
    std::vector<float> a(kRate * 4U), b(kRate);
    voice.trigger(); voice.render(a.data(), a.size());
    voice.trigger(); voice.render(b.data(), b.size());
    require(similarity(a, b, 9600U) < 0.9, "re-triggering one voice varies too");
}

void behaviour() {
    // Harder hits are louder and brighter.
    auto granite = *procedural_preset_patch(std::string_view("Granite Boulder Impact"));
    require(granite.apply("shards=0 crack=0 dust=0 thump=0 variation=0 gain=0"), "granite edit");
    auto soft = granite;
    require(soft.apply("strength=0.1 hardness=0.15"), "soft edit");
    const auto loud = perform(granite, 0.4), quiet = perform(soft, 0.4);
    require(rms(loud) > rms(quiet) * 1.8, "strength changes loudness");
    require(brightness(loud, 2500.0) > brightness(quiet, 2500.0) * 1.3, "hardness changes brightness");
    // Bigger is lower.
    auto small = granite, big = granite;
    require(small.apply("size=0.1") && big.apply("size=2"), "size edit");
    require(brightness(perform(small, 0.4), 2500.0) > brightness(perform(big, 0.4), 2500.0), "size changes pitch");
    // Throttle and revs are heard on a live engine.
    ProceduralVoice engine(procedural_preset_patch(0U), kRate, 1U);
    std::vector<float> samples(kRate * 2U);
    engine.set_parameter(find_procedural_parameter(ProceduralModel::Engine, "speed"), 0.0F);
    engine.set_parameter(find_procedural_parameter(ProceduralModel::Engine, "throttle"), 0.0F);
    engine.trigger();
    engine.render(samples.data(), samples.size());
    const double idle = rms(samples, kRate);
    engine.set_parameter(find_procedural_parameter(ProceduralModel::Engine, "speed"), 0.8F);
    engine.set_parameter(find_procedural_parameter(ProceduralModel::Engine, "throttle"), 1.0F);
    engine.render(samples.data(), samples.size());
    require(rms(samples, kRate) > idle * 1.5, "engine responds to throttle");
    require(engine.sustained() && !engine.finished(), "engine keeps running");
    // A one-shot ends; other sample rates and odd block sizes work.
    ProceduralVoice hit(granite, 44100U, 1U);
    require(!hit.finished(), "untriggered voice is not finished");
    hit.trigger();
    std::array<float, 77> block{};
    std::size_t blocks{};
    while (!hit.finished() && blocks < 6000U) { hit.render(block.data(), block.size()); ++blocks; }
    require(hit.finished(), "one-shot finishes");
    // Walking presets also work with animation-driven foot contacts.
    for (const std::string_view name : {"Broken Glass Footsteps", "Metal Catwalk Footsteps", "Deep Mud Footsteps", "Carpet Footsteps"}) {
        auto steps = procedural_preset_patch(name).value();
        const auto walk = perform(steps, 2.0);
        require(rms(walk, kRate) > 0.005, std::string(name) + " repeats while walking");
        require(steps.set("pace", 0.0F), std::string(name) + " supports individual steps");
        const auto single = perform(steps, 2.0);
        require(rms(single, 0, kRate / 2) > 0.005 && rms(single, kRate) < 0.001, std::string(name) + " plays once");
    }
    // Hostile values are contained.
    hit.set_parameter(9999U, 1.0F);
    hit.set_parameter(0U, std::numeric_limits<float>::quiet_NaN());
    hit.trigger(std::numeric_limits<float>::infinity());
    hit.render(block.data(), block.size());
    for (const float s : block) require(std::isfinite(s), "NaN parameter contained");
}

void extremes() {
    // Every model stays finite and bounded with sliders thrown around while it plays.
    for (std::size_t m = 0; m < kProceduralModelCount; ++m) {
        const auto model = static_cast<ProceduralModel>(m);
        const auto parameters = procedural_parameters(model);
        for (std::uint64_t seed = 1; seed <= 6; ++seed) {
            auto patch = randomize_procedural_patch(ProceduralPatch::make_default(model), 1.0F, seed);
            ProceduralVoice voice(patch, seed % 2U ? 48000U : 22050U, seed);
            voice.trigger();
            std::vector<float> samples(2400);
            for (std::size_t step = 0; step < 24U; ++step) {
                const std::size_t index = (step * 7U + seed) % parameters.size();
                voice.set_parameter(index, step % 2U ? parameters[index].maximum : parameters[index].minimum);
                if (step % 9U == 8U) voice.trigger();
                voice.render(samples.data(), samples.size());
                for (const float s : samples)
                    require(std::isfinite(s) && std::fabs(s) < 1.0F, std::string(procedural_model_name(model)) + " unstable at " + std::string(parameters[index].key));
            }
        }
    }
}

void files() {
    auto patch = procedural_preset_patch(27U);
    patch.seed = 12345678901234567ULL;
    patch.name = "Plate, \"loud\"\nand odd";
    require(patch.set("size", 0.123456F), "set");
    std::string error;
    const auto parsed = parse_procedural_patch(serialize_procedural_patch(patch), &error);
    require(parsed && parsed->values == patch.values && parsed->seed == patch.seed && parsed->model == patch.model, "text round trip " + error);
    require(parsed->name == "Plate, \"loud\" and odd", "name is one line");
    for (const char* bad : {"", "DVEPROC 2\nmodel impact\nend\n", "DVEPROC 1\nmodel nope\nend\n", "DVEPROC 1\nmodel impact\nsize nan\nend\n",
                            "DVEPROC 1\nmodel impact\nwings 2\nend\n", "DVEPROC 1\nmodel impact\nsize 1\n"})
        require(!parse_procedural_patch(bad, &error) && !error.empty(), std::string("rejects: ") + bad);
    const auto partial = parse_procedural_patch("DVEPROC 1\r\nmodel fire\r\n# hotter\r\nheat 0.9\r\nend\r\n");
    require(partial && partial->get("heat") == 0.9F, "missing keys keep defaults; CRLF and comments accepted");
    require(!patch.apply("size", &error) && !patch.apply("size=big", &error) && !patch.apply("nope=1", &error), "bad assignments");
    require(patch.set("size", 1.0e9F) && patch.get("size") == 8.0F, "values clamp");

    const auto a = procedural_preset_patch(0U), b = procedural_preset_patch(3U);
    require(morph_procedural_patches(a, b, 0.0F).values == a.values && morph_procedural_patches(a, b, 1.0F).values == b.values, "morph ends");
    const float middle = morph_procedural_patches(a, b, 0.5F).get("redline_rpm");
    require(middle > 6200.0F && middle < 8200.0F, "morph middle");
    require(morph_procedural_patches(a, patch, 0.5F).model == a.model, "unlike models do not morph");
    const auto varied = randomize_procedural_patch(a, 0.1F, 9U);
    require(varied.values != a.values && varied.get("gain") == a.get("gain") && varied.get("cylinders") == 8.0F, "small randomize keeps the character");

    // Baking: loops join without a step, one-shots are trimmed, and the cooked format accepts them.
    ProceduralBakeOptions loop;
    loop.loop = true;
    loop.seconds = 1.5F;
    const auto wind = bake_procedural_sound(procedural_preset_patch(47U), loop);
    require(wind.metadata.loop.enabled && wind.samples.size() == 72000U && wind.metadata.loop.endFrame == 72000U, "loop region");
    double largest{};
    for (std::size_t i = 1; i < wind.samples.size(); ++i) largest = std::max(largest, std::fabs(static_cast<double>(wind.samples[i] - wind.samples[i - 1U])));
    require(std::fabs(static_cast<double>(wind.samples.front() - wind.samples.back())) <= largest, "loop seam");
    const auto brick = bake_procedural_sound(procedural_preset_patch(29U));
    require(brick.metadata.durationSeconds > 0.1 && brick.metadata.durationSeconds < 6.0 && std::fabs(brick.samples.back()) < 1.0e-3F, "one-shot trimmed");
    const auto path = std::filesystem::temp_directory_path() / "dve_procedural_sound_test.dvesample";
    const bool written = write_cooked_audio_asset(path, brick, &error);
    require(written, error);
    const auto read = read_cooked_audio_asset(path, &error);
    std::filesystem::remove(path);
    require(read && read->samples == brick.samples, "cooked round trip " + error);
}

double run(AudioMixer& mixer, std::size_t frames, double* right = nullptr) {
    std::vector<float> out(frames * 2U);
    mixer.render(out);
    double l{}, r{};
    for (std::size_t i = 0; i < frames; ++i) {
        l += static_cast<double>(out[i * 2U]) * static_cast<double>(out[i * 2U]);
        r += static_cast<double>(out[i * 2U + 1U]) * static_cast<double>(out[i * 2U + 1U]);
    }
    if (right) *right = std::sqrt(r / static_cast<double>(frames));
    return std::sqrt(l / static_cast<double>(frames));
}

void mixer() {
    AudioMixer mix(kRate);
    PlayProceduralDesc engine;
    engine.patch = procedural_preset_patch(0U);
    engine.emitter.position = {4.0F, 0.0F, 0.0F};
    const auto source = mix.play_procedural(engine);
    require(static_cast<bool>(source), "plays");
    double right{};
    const double left = run(mix, 24000U, &right);
    require(right > left * 1.5 && right > 0.001, "is spatialized");
    require(mix.meters().proceduralVoices == 1U && mix.meters().logicalSampleVoices == 0U, "metered");
    // Moving away and occlusion apply.
    AudioEmitterState far = engine.emitter;
    far.position = {60.0F, 0.0F, 0.0F};
    require(mix.set_source_emitter(source, far), "move");
    (void)run(mix, 4096U);
    double farRight{};
    (void)run(mix, 24000U, &farRight);
    require(farRight < right * 0.3, "distance attenuates");
    far.position = {5000.0F, 0.0F, 0.0F};
    require(mix.set_source_emitter(source, far), "out of range");
    (void)run(mix, 48000U);
    require(run(mix, 4096U) < 1.0e-5, "silent out of range");
    require(mix.set_source_emitter(source, engine.emitter), "return");
    double back{};
    (void)run(mix, 24000U, &back);
    require(back > right * 0.5, "comes back");
    // Live parameter.
    require(mix.set_procedural_parameter(source, find_procedural_parameter(ProceduralModel::Engine, "gain"), -48.0F), "set parameter");
    (void)run(mix, 24000U);
    double faded{};
    (void)run(mix, 24000U, &faded);
    require(faded < right * 0.1, "parameter reaches the voice");
    require(!mix.set_procedural_parameter(source, 500U, 0.0F) && !mix.set_procedural_parameter({}, 0U, 0.0F), "bad parameter or handle");
    require(mix.stop(source, 0.01F), "stop");
    (void)run(mix, 4096U);
    (void)run(mix, 64U);
    require(mix.meters().proceduralVoices == 0U, "stopped voice is released");

    // One-shots free themselves, so far more of them than there are slots can be played.
    PlayProceduralDesc hit;
    hit.patch = *procedural_preset_patch(std::string_view("Stone Chip"));
    hit.spatialized = false;
    for (int i = 0; i < 80; ++i) {
        require(static_cast<bool>(mix.play_procedural(hit)), "slot reused");
        (void)run(mix, 12000U);
    }
    require(mix.meters().rejectedProceduralVoices == 0U, "none rejected");
    (void)run(mix, 96000U);

    // The pool is bounded and keeps room for important sounds.
    PlayProceduralDesc wind;
    wind.patch = procedural_preset_patch(46U);
    std::size_t normal{}, important{};
    while (mix.play_procedural(wind)) ++normal;
    wind.priority = AudioPriority::Important;
    while (mix.play_procedural(wind)) ++important;
    require(normal == kMaxProceduralVoices - kReservedProceduralVoices && important == kReservedProceduralVoices, "pool bounds");
    require(mix.meters().rejectedProceduralVoices == 2U, "rejections counted");
    (void)run(mix, 1024U);
    mix.all_sounds_off();
    (void)run(mix, 1024U);
    (void)run(mix, 1024U);
    require(mix.meters().proceduralVoices == 0U, "all sounds off");

    // Scheduled start inside a chunk, and unit pitch passes the voice through sample for sample.
    AudioMixer exact(kRate);
    hit.sampleFrame = 300U;
    hit.variation = 9U;
    require(static_cast<bool>(exact.play_procedural(hit)), "scheduled");
    std::vector<float> out(4096U);
    exact.render(out);
    for (std::size_t i = 0; i < 300U; ++i) require(out[i * 2U] == 0.0F, "silent before its start frame");
    ProceduralVoice direct(hit.patch, kRate, 9U);
    direct.trigger(1.0F);
    std::vector<float> dry(1700U), wet(1700U);
    direct.render(dry.data(), dry.size());
    for (std::size_t i = 0; i < 1700U; ++i) wet[i] = out[(302U + i) * 2U];   // the interpolator reads two frames behind
    require(similarity(dry, wet, 1700U) > 0.99, "mixer output is the voice");
    // Pitch doubles speed.
    AudioMixer pitched(kRate);
    PlayProceduralDesc beep;
    beep.patch = *procedural_preset_patch(std::string_view("Reversing Beeper"));
    beep.spatialized = false;
    beep.pitch = 2.0F;
    require(static_cast<bool>(pitched.play_procedural(beep)), "beeper");
    std::vector<float> tone(kRate * 2U);
    pitched.render(tone);
    double onset{};
    for (std::size_t i = 4800; i < 9600; ++i) onset += std::fabs(static_cast<double>(tone[i * 2U]));
    double gap{};
    for (std::size_t i = 14400; i < 19200; ++i) gap += std::fabs(static_cast<double>(tone[i * 2U]));
    require(onset > gap * 20.0, "a 0.5 s beep lasts 0.25 s at pitch 2");
}

void destruction() {
    AudioMixer mix(kRate);
    AudioEventLibrary events;
    DestructionAudioRuntime runtime(mix, events);
    std::string error;
    require(!runtime.bind_procedural_material({7U, procedural_preset_patch(0U)}, &error) && !error.empty(), "engines are not materials");
    const bool bound = runtime.bind_procedural_material({7U, *procedural_preset_patch(std::string_view("Ceramic / Brick Smash"))}, &error);
    require(bound, error);
    std::vector<VoxelAudioEdit> edits(40, VoxelAudioEdit{{0.0F, 0.0F, -1.0F}, {}, 7U, 0.02F, 0.05F});
    runtime.submit_voxel_edits(edits, 0.0);
    require(runtime.update(1.0, true) == 1U && runtime.metrics().proceduralSounds == 1U && runtime.metrics().missingMappings == 0U, "one clustered sound");
    require(run(mix, 24000U) > 0.001, "it is heard");
    edits.front().material = 8U;
    runtime.submit_voxel_edits(std::span(edits).first(1U), 2.0);
    (void)runtime.update(3.0, true);
    require(runtime.metrics().missingMappings == 1U, "other materials still use event bindings");
    require(runtime.unbind_procedural_material(7U) && !runtime.unbind_procedural_material(7U), "unbind");

    const auto material = *procedural_preset_patch(std::string_view("Concrete Collapse & Rubble"));
    DestructionAudioEvent chip, wall, contact;
    chip.removedVolume = 0.001F; chip.stimulusCount = 1U;
    wall.removedVolume = 14.0F; wall.fragmentMass = 900.0F; wall.peakImpulse = 150.0F; wall.stimulusCount = 200U; wall.classification = DestructionClass::Collapse;
    contact.peakImpulse = 10.0F; contact.stimulusCount = 1U;
    const auto small = procedural_destruction_patch(material, chip), large = procedural_destruction_patch(material, wall), tap = procedural_destruction_patch(material, contact);
    for (const char* key : {"strength", "size", "shards", "falls", "thump", "dust", "shard_time"}) require(large.get(key) > small.get(key), std::string("scales ") + key);
    require(small.get("shard_hz") > large.get("shard_hz") && tap.get("shards") == 0.0F && tap.get("crack") == 0.0F, "small is higher, contacts shed nothing");
}

void vehicle() {
    AudioMixer mix(kRate);
    VehicleAudio car(mix);
    VehicleAudioState state;
    car.update(state, 0.016F);
    (void)run(mix, 1024U);
    require(mix.meters().proceduralVoices == 0U, "inactive is silent");
    state.active = true;
    state.throttle = 1.0F;
    int top{}, changes{}, last{};
    for (int i = 0; i < 400; ++i) {
        state.speedFraction = static_cast<float>(i) / 399.0F;
        car.update(state, 0.016F);
        require(car.engine_speed() >= 0.0F && car.engine_speed() <= 1.0F, "revs in range");
        if (car.gear() != last) { ++changes; last = car.gear(); }
        top = std::max(top, car.gear());
        (void)run(mix, 768U);
    }
    require(top == 4 && changes == 4, "shifts up once per gear while accelerating");
    require(run(mix, 9600U) > 0.01, "engine is heard");
    for (int i = 0; i < 200; ++i) { state.speedFraction = 0.5F + 0.004F * static_cast<float>(i % 2); car.update(state, 0.016F); }
    const int settled = car.gear();
    for (int i = 0; i < 200; ++i) { state.speedFraction = 0.5F + 0.004F * static_cast<float>(i % 2); car.update(state, 0.016F); require(car.gear() == settled, "no gear hunting"); }
    (void)run(mix, 1024U);
    require(mix.meters().proceduralVoices == 1U, "just the engine");
    state.skid = 0.8F; state.impactSpeed = 15.0F; state.impactCount = 1U;
    car.update(state, 0.016F);
    car.update(state, 0.016F);
    (void)run(mix, 1024U);
    require(mix.meters().proceduralVoices == 3U, "tyres and exactly one impact");
    state.active = false;
    car.update(state, 0.016F);
    (void)run(mix, kRate * 9U);
    require(mix.meters().proceduralVoices == 0U, "everything stops");
}

} // namespace

int main() {
    const std::array<std::pair<const char*, void (*)()>, 9> tests{{{"models", models}, {"presets", presets}, {"variation", variation},
        {"behaviour", behaviour}, {"extremes", extremes}, {"files", files}, {"mixer", mixer}, {"destruction", destruction}, {"vehicle", vehicle}}};
    int failures{};
    for (const auto& [name, test] : tests) {
        try { test(); std::printf("ok   %s\n", name); }
        catch (const std::exception& error) { std::printf("FAIL %s: %s\n", name, error.what()); ++failures; }
        std::fflush(stdout);
    }
    return failures == 0 ? 0 : 1;
}
