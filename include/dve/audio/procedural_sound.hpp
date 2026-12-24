#pragma once

// Procedural sound: physically informed generators with named, live-tunable parameters.
//
// A ProceduralPatch is a model plus a value for each of that model's parameters. Patches come
// from the preset library, a .dveproc text file, or by editing/morphing/randomizing another
// patch. A ProceduralVoice renders one patch. Construction allocates; every other voice
// function is allocation-free, lock-free and safe on the audio callback.
//
// AudioMixer::play_procedural() plays patches live (3D, Doppler, buses). bake_procedural_sound()
// renders one to PCM for the resident-sample, .dvesample and event-graph paths.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "dve/audio/audio_asset.hpp"

namespace dve::audio {

inline constexpr std::size_t kMaxProceduralParameters = 56;
inline constexpr std::size_t kProceduralNotFound = static_cast<std::size_t>(-1);

enum class ProceduralModel : std::uint8_t {
    Engine,    // piston/rotary combustion with exhaust waveguides
    Machine,   // turbines, rotors, motors, jets, steam, hydraulics
    Impact,    // struck and fracturing solids
    Friction,  // scraping, squealing, creaking, ratcheting solids
    Surface,   // footsteps and moving granular material
    Water,     // bubbles, drops, rain, surf, waterfalls
    Wind,      // gusts, howl, whistle, foliage
    Fire,      // flames, crackle, hiss
    Blast,     // explosions, gunshots, thunder
    Creature,  // birds, insects, frogs, whales, growls
    Signal,    // horns, sirens, clicks, pulses
};
inline constexpr std::size_t kProceduralModelCount = 11;

enum class ProceduralCurve : std::uint8_t { Linear, Logarithmic, Integer };

struct ProceduralParameterInfo {
    std::string_view key;    // stable identifier used by files, tools and code
    std::string_view label;
    std::string_view group;
    std::string_view unit;
    float minimum{};
    float maximum{1.0F};
    float defaultValue{};
    ProceduralCurve curve{ProceduralCurve::Linear};
    std::string_view help;
};

[[nodiscard]] std::string_view procedural_model_name(ProceduralModel model) noexcept;
[[nodiscard]] std::optional<ProceduralModel> find_procedural_model(std::string_view name) noexcept;

// Parameters for a model. The first ones (gain, tone, distance, space, variation) are shared by
// every model and have the same indices everywhere.
[[nodiscard]] std::span<const ProceduralParameterInfo> procedural_parameters(ProceduralModel model) noexcept;
[[nodiscard]] std::size_t find_procedural_parameter(ProceduralModel model, std::string_view key) noexcept;
// The parameter a game normally drives (throttle, impact strength, wind speed, rain rate...).
[[nodiscard]] std::size_t procedural_primary_parameter(ProceduralModel model) noexcept;

// Slider position (0..1) <-> parameter value, honouring the parameter's curve.
[[nodiscard]] float procedural_value_from_unit(const ProceduralParameterInfo& info, float unit) noexcept;
[[nodiscard]] float procedural_unit_from_value(const ProceduralParameterInfo& info, float value) noexcept;

struct ProceduralPatch {
    ProceduralModel model{ProceduralModel::Impact};
    std::string name;
    std::uint64_t seed{1};
    std::array<float, kMaxProceduralParameters> values{};

    [[nodiscard]] static ProceduralPatch make_default(ProceduralModel model);
    [[nodiscard]] float get(std::string_view key, float fallback = 0.0F) const noexcept;
    // Clamped to the parameter's range. False when the key is unknown or the value not finite.
    bool set(std::string_view key, float value) noexcept;
    // Applies "key=value key=value ...".
    bool apply(std::string_view assignments, std::string* error = nullptr);
    void sanitize() noexcept;
};

// Same-model blend; integer parameters switch at the midpoint. Returns `a` for unlike models.
[[nodiscard]] ProceduralPatch morph_procedural_patches(const ProceduralPatch& a, const ProceduralPatch& b,
                                                       float amount);
// Moves every model parameter by up to `amount` of its range. Output-stage parameters (gain,
// tone, distance, space) keep their values, so results stay comparable by ear.
[[nodiscard]] ProceduralPatch randomize_procedural_patch(const ProceduralPatch& patch, float amount,
                                                         std::uint64_t seed);

// Deterministic, diff-friendly .dveproc text: a header, the model, then one "key value" a line.
[[nodiscard]] std::string serialize_procedural_patch(const ProceduralPatch& patch);
[[nodiscard]] std::optional<ProceduralPatch> parse_procedural_patch(std::string_view text,
                                                                    std::string* error = nullptr);
[[nodiscard]] bool write_procedural_patch(const std::filesystem::path& path, const ProceduralPatch& patch,
                                          std::string* error = nullptr);
[[nodiscard]] std::optional<ProceduralPatch> read_procedural_patch(const std::filesystem::path& path,
                                                                   std::string* error = nullptr);

struct ProceduralPresetInfo {
    std::string_view name;
    std::string_view category;
    ProceduralModel model{};
    std::string_view settings;  // assignments applied over the model's defaults
};
// Presets 0..59 keep the ids of the original DVE-ProceduralAudio library.
[[nodiscard]] std::span<const ProceduralPresetInfo> procedural_presets() noexcept;
[[nodiscard]] std::size_t find_procedural_preset(std::string_view name) noexcept;
[[nodiscard]] ProceduralPatch procedural_preset_patch(std::size_t index);
[[nodiscard]] std::optional<ProceduralPatch> procedural_preset_patch(std::string_view name);

class ProceduralVoice {
public:
    explicit ProceduralVoice(const ProceduralPatch& patch, std::uint32_t sampleRate = 48000,
                             std::uint64_t instanceSeed = 0);
    ~ProceduralVoice();
    ProceduralVoice(const ProceduralVoice&) = delete;
    ProceduralVoice& operator=(const ProceduralVoice&) = delete;

    [[nodiscard]] ProceduralModel model() const noexcept;
    // Smoothed over a few milliseconds.
    void set_parameter(std::size_t index, float value) noexcept;
    // Starts (or re-strikes) the sound. No two triggers are identical unless variation is 0.
    void trigger(float velocity = 1.0F) noexcept;
    void render(float* mono, std::size_t frames) noexcept;
    // True once a sound that ends by itself has died away. Sustained sounds never finish.
    [[nodiscard]] bool finished() const noexcept;
    [[nodiscard]] bool sustained() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct ProceduralBakeOptions {
    std::uint32_t sampleRate{48000};
    float seconds{};        // 0: until the sound ends (max 12 s), or 4 s for sustained sounds
    float velocity{1.0F};
    std::uint64_t variation{};
    bool loop{};            // cross-fade the end into the start and mark a loop region
    float loopFadeSeconds{0.25F};
};
[[nodiscard]] DecodedAudioAsset bake_procedural_sound(const ProceduralPatch& patch,
                                                      const ProceduralBakeOptions& options = {});

} // namespace dve::audio
