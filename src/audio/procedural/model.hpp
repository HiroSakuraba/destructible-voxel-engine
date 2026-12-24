#pragma once

#include <memory>
#include <span>

#include "dsp.hpp"
#include "dve/audio/procedural_sound.hpp"

namespace dve::audio::procedural {

inline constexpr std::size_t kControlFrames = 32;

// Output-stage parameters, first in every model's table.
#define DVE_PROC_COMMON(X) \
    X(Gain, "gain", "Gain", "Output", "dB", -48, 36, 0, Linear, "Output level") \
    X(Bass, "bass", "Bass", "Output", "dB", -18, 18, 0, Linear, "Low shelf at 160 Hz") \
    X(Treble, "treble", "Treble", "Output", "dB", -18, 18, 0, Linear, "High shelf at 4 kHz") \
    X(LowCut, "low_cut", "Low cut", "Output", "Hz", 10, 2000, 20, Logarithmic, "Removes rumble below this") \
    X(HighCut, "high_cut", "High cut", "Output", "Hz", 200, 20000, 20000, Logarithmic, "Removes hiss above this") \
    X(Drive, "drive", "Drive", "Output", "", 0, 1, 0, Linear, "Overload, like a microphone too close") \
    X(Distance, "distance", "Distance", "Space", "m", 0, 3000, 0, Linear, "Air absorption only; the mixer sets the level") \
    X(Space, "space", "Space", "Space", "", 0, 1, 0.12, Linear, "Early reflections from nearby surfaces") \
    X(SpaceSize, "space_size", "Space size", "Space", "m", 1, 80, 8, Logarithmic, "Distance to those surfaces") \
    X(Variation, "variation", "Variation", "Space", "", 0, 1, 0.5, Linear, "Difference between one trigger and the next")

#define DVE_PROC_ENUM(id, ...) id,
#define DVE_PROC_INFO(id, key, label, group, unit, low, high, value, curve, help) \
    ProceduralParameterInfo{key, label, group, unit, static_cast<float>(low), static_cast<float>(high), \
                            static_cast<float>(value), ProceduralCurve::curve, help},

enum CommonParameter : std::size_t { DVE_PROC_COMMON(DVE_PROC_ENUM) kCommonCount };

class Model {
public:
    virtual ~Model() = default;
    // Control thread; may allocate.
    virtual void prepare(double sampleRate, std::uint64_t seed) = 0;
    // Before every render() of at most kControlFrames, and before trigger().
    virtual void control(const double* p) noexcept = 0;
    virtual void trigger(double velocity) noexcept = 0;
    virtual void render(double* out, std::size_t frames) noexcept = 0;
    [[nodiscard]] virtual bool sustained() const noexcept { return true; }
    // Events are still scheduled, so silence now does not mean the sound is over.
    [[nodiscard]] virtual bool pending() const noexcept { return false; }
};

struct ModelEntry {
    std::string_view name;
    std::span<const ProceduralParameterInfo> parameters;
    std::string_view primary;
    std::unique_ptr<Model> (*create)();
};

[[nodiscard]] ModelEntry engine_model() noexcept;
[[nodiscard]] ModelEntry machine_model() noexcept;
[[nodiscard]] ModelEntry impact_model() noexcept;
[[nodiscard]] ModelEntry friction_model() noexcept;
[[nodiscard]] ModelEntry surface_model() noexcept;
[[nodiscard]] ModelEntry water_model() noexcept;
[[nodiscard]] ModelEntry wind_model() noexcept;
[[nodiscard]] ModelEntry fire_model() noexcept;
[[nodiscard]] ModelEntry blast_model() noexcept;
[[nodiscard]] ModelEntry creature_model() noexcept;
[[nodiscard]] ModelEntry signal_model() noexcept;

} // namespace dve::audio::procedural
