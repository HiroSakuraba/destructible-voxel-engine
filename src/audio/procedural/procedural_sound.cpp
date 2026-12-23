#include "dve/audio/procedural_sound.hpp"

#include <charconv>
#include <fstream>
#include <iterator>
#include <sstream>

#include "model.hpp"

namespace dve::audio {

using namespace procedural;

namespace {

const std::array<ModelEntry, kProceduralModelCount>& models() noexcept {
    // Same order as ProceduralModel.
    static const std::array<ModelEntry, kProceduralModelCount> entries{
        engine_model(), machine_model(), impact_model(), friction_model(), surface_model(), water_model(),
        wind_model(), fire_model(), blast_model(), creature_model(), signal_model()};
    return entries;
}

const ModelEntry& entry(ProceduralModel model) noexcept {
    return models()[std::min<std::size_t>(static_cast<std::size_t>(model), kProceduralModelCount - 1U)];
}

float sanitize_value(const ProceduralParameterInfo& info, float value) noexcept {
    if (!std::isfinite(value)) return info.defaultValue;
    value = std::clamp(value, info.minimum, info.maximum);
    return info.curve == ProceduralCurve::Integer ? std::round(value) : value;
}

std::string format_value(float value) {
    std::array<char, 32> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value);
    return {text.data(), result.ptr};
}

bool parse_value(std::string_view text, float& value) noexcept {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(value);
}

bool fail(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

} // namespace

std::string_view procedural_model_name(ProceduralModel model) noexcept { return entry(model).name; }

std::optional<ProceduralModel> find_procedural_model(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kProceduralModelCount; ++i)
        if (models()[i].name == name) return static_cast<ProceduralModel>(i);
    return std::nullopt;
}

std::span<const ProceduralParameterInfo> procedural_parameters(ProceduralModel model) noexcept { return entry(model).parameters; }

std::size_t find_procedural_parameter(ProceduralModel model, std::string_view key) noexcept {
    const auto parameters = procedural_parameters(model);
    for (std::size_t i = 0; i < parameters.size(); ++i) if (parameters[i].key == key) return i;
    return kProceduralNotFound;
}

std::size_t procedural_primary_parameter(ProceduralModel model) noexcept {
    return find_procedural_parameter(model, entry(model).primary);
}

float procedural_value_from_unit(const ProceduralParameterInfo& info, float unit) noexcept {
    unit = std::isfinite(unit) ? std::clamp(unit, 0.0F, 1.0F) : 0.0F;
    if (info.curve == ProceduralCurve::Logarithmic && info.minimum > 0.0F)
        return sanitize_value(info, info.minimum * std::pow(info.maximum / info.minimum, unit));
    return sanitize_value(info, info.minimum + (info.maximum - info.minimum) * unit);
}

float procedural_unit_from_value(const ProceduralParameterInfo& info, float value) noexcept {
    value = sanitize_value(info, value);
    if (info.curve == ProceduralCurve::Logarithmic && info.minimum > 0.0F)
        return std::log(value / info.minimum) / std::log(info.maximum / info.minimum);
    return (value - info.minimum) / (info.maximum - info.minimum);
}

ProceduralPatch ProceduralPatch::make_default(ProceduralModel model) {
    ProceduralPatch patch;
    patch.model = model;
    patch.name = procedural_model_name(model);
    const auto parameters = procedural_parameters(model);
    for (std::size_t i = 0; i < parameters.size(); ++i) patch.values[i] = parameters[i].defaultValue;
    return patch;
}

float ProceduralPatch::get(std::string_view key, float fallback) const noexcept {
    const std::size_t index = find_procedural_parameter(model, key);
    return index == kProceduralNotFound ? fallback : values[index];
}

bool ProceduralPatch::set(std::string_view key, float value) noexcept {
    const std::size_t index = find_procedural_parameter(model, key);
    if (index == kProceduralNotFound || !std::isfinite(value)) return false;
    values[index] = sanitize_value(procedural_parameters(model)[index], value);
    return true;
}

bool ProceduralPatch::apply(std::string_view assignments, std::string* error) {
    std::size_t at{};
    while (true) {
        at = assignments.find_first_not_of(" \t\r\n", at);
        if (at == std::string_view::npos) return true;
        const std::size_t end = std::min(assignments.find_first_of(" \t\r\n", at), assignments.size());
        const std::string_view item = assignments.substr(at, end - at);
        at = end;
        const std::size_t equals = item.find('=');
        float value{};
        if (equals == std::string_view::npos || !parse_value(item.substr(equals + 1U), value))
            return fail(error, "expected key=number, got '" + std::string(item) + "'");
        if (!set(item.substr(0, equals), value))
            return fail(error, "model '" + std::string(procedural_model_name(model)) + "' has no parameter '" + std::string(item.substr(0, equals)) + "'");
    }
}

void ProceduralPatch::sanitize() noexcept {
    if (static_cast<std::size_t>(model) >= kProceduralModelCount) model = ProceduralModel::Impact;
    const auto parameters = procedural_parameters(model);
    for (std::size_t i = 0; i < values.size(); ++i) values[i] = i < parameters.size() ? sanitize_value(parameters[i], values[i]) : 0.0F;
}

ProceduralPatch morph_procedural_patches(const ProceduralPatch& a, const ProceduralPatch& b, float amount) {
    if (a.model != b.model) return a;
    amount = std::isfinite(amount) ? std::clamp(amount, 0.0F, 1.0F) : 0.0F;
    ProceduralPatch result = amount < 0.5F ? a : b;
    const auto parameters = procedural_parameters(a.model);
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        if (parameters[i].curve == ProceduralCurve::Integer) continue;
        // Blending slider positions makes frequencies and sizes move by ear, not by hertz.
        const float from = procedural_unit_from_value(parameters[i], a.values[i]);
        const float to = procedural_unit_from_value(parameters[i], b.values[i]);
        result.values[i] = amount <= 0.0F ? a.values[i] : amount >= 1.0F ? b.values[i]
            : procedural_value_from_unit(parameters[i], from + (to - from) * amount);
    }
    result.name = a.name + " > " + b.name;
    return result;
}

ProceduralPatch randomize_procedural_patch(const ProceduralPatch& patch, float amount, std::uint64_t seed) {
    ProceduralPatch result = patch;
    result.sanitize();
    amount = std::isfinite(amount) ? std::clamp(amount, 0.0F, 1.0F) : 0.0F;
    Rng rng;
    rng.seed(seed);
    const auto parameters = procedural_parameters(result.model);
    for (std::size_t i = kCommonCount; i < parameters.size(); ++i) {
        const double offset = rng.white();
        const double chance = rng.uniform();
        const auto& info = parameters[i];
        // Integers and switches define what the thing is, so they only change on bold settings.
        if (info.curve == ProceduralCurve::Integer && chance > static_cast<double>(amount) * 0.5) continue;
        const float unit = procedural_unit_from_value(info, result.values[i]);
        // Zero means "this part is absent": leave it that way unless asked for something bold.
        if (result.values[i] == 0.0F && amount < 0.5F) continue;
        result.values[i] = procedural_value_from_unit(info, unit + static_cast<float>(offset) * amount);
    }
    result.seed = seed;
    return result;
}

std::string serialize_procedural_patch(const ProceduralPatch& source) {
    ProceduralPatch patch = source;
    patch.sanitize();
    std::string text = "DVEPROC 1\nmodel " + std::string(procedural_model_name(patch.model)) + "\nname ";
    for (const char c : patch.name) text += c == '\n' || c == '\r' ? ' ' : c;
    text += "\nseed " + std::to_string(patch.seed) + "\n";
    const auto parameters = procedural_parameters(patch.model);
    for (std::size_t i = 0; i < parameters.size(); ++i)
        text += std::string(parameters[i].key) + " " + format_value(patch.values[i]) + "\n";
    return text + "end\n";
}

std::optional<ProceduralPatch> parse_procedural_patch(std::string_view text, std::string* error) {
    const auto reject = [&](std::string message) { fail(error, std::move(message)); return std::nullopt; };
    ProceduralPatch patch;
    std::size_t line{}, at{};
    bool ended{};
    while (at < text.size() && !ended) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        std::string_view row = text.substr(at, end - at);
        at = end + 1U;
        ++line;
        if (!row.empty() && row.back() == '\r') row.remove_suffix(1U);
        if (line > 1U && (row.empty() || row.front() == '#')) continue;
        const std::size_t space = std::min(row.find(' '), row.size());
        const std::string_view key = row.substr(0, space);
        const std::string_view value = space < row.size() ? row.substr(space + 1U) : std::string_view{};
        if (line == 1U) {
            if (key != "DVEPROC" || value != "1") return reject("not a version 1 .dveproc patch");
        } else if (line == 2U) {
            const auto model = key == "model" ? find_procedural_model(value) : std::nullopt;
            if (!model) return reject("line 2: unknown or missing model");
            patch = ProceduralPatch::make_default(*model);
        } else if (key == "name") {
            patch.name = value;
        } else if (key == "seed") {
            const auto result = std::from_chars(value.data(), value.data() + value.size(), patch.seed);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) return reject("invalid seed");
        } else if (key == "end") {
            ended = true;
        } else {
            float number{};
            if (!parse_value(value, number) || !patch.set(key, number))
                return reject("line " + std::to_string(line) + ": unknown parameter or bad number '" + std::string(row) + "'");
        }
    }
    if (!ended) return reject("patch is truncated (missing 'end')");
    return patch;
}

bool write_procedural_patch(const std::filesystem::path& path, const ProceduralPatch& patch, std::string* error) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return fail(error, "unable to create .dveproc file");
    out << serialize_procedural_patch(patch);
    out.flush();
    return out ? true : fail(error, "failed while writing .dveproc file");
}

std::optional<ProceduralPatch> read_procedural_patch(const std::filesystem::path& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { fail(error, "unable to open .dveproc file"); return std::nullopt; }
    // A patch is under 2 KiB; refuse to slurp something that is clearly not one.
    std::string text(65536U, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(in.gcount()));
    return parse_procedural_patch(text, error);
}

struct ProceduralVoice::Impl {
    ProceduralModel kind{};
    std::span<const ProceduralParameterInfo> info;
    std::unique_ptr<Model> model;
    std::array<double, kMaxProceduralParameters> target{}, current{};
    double rate{48000.0}, smoothing{0.1};
    std::array<double, kControlFrames> block{};
    std::size_t cursor{kControlFrames};

    // Output stage.
    OnePole bass, treble, air, air2, spaceTone;
    Svf lowCut, highCut;
    Delay space;
    std::array<double, 7> tapSeconds{}, tapGain{};
    double gain{1.0}, gainNow{-1.0}, bassGain{}, trebleGain{}, dc{};
    bool lowCutOn{}, highCutOn{}, airOn{};
    double level{};
    double quietSeconds{};
    bool triggered{};

    void refresh(bool snap) noexcept {
        for (std::size_t i = 0; i < info.size(); ++i) {
            if (snap || info[i].curve == ProceduralCurve::Integer) current[i] = target[i];
            else {
                current[i] += (target[i] - current[i]) * smoothing;
                if (std::fabs(target[i] - current[i]) < 1.0e-5 * static_cast<double>(info[i].maximum - info[i].minimum)) current[i] = target[i];
            }
        }
        gain = decibels(current[Gain]);
        bassGain = decibels(current[Bass]) - 1.0;
        trebleGain = decibels(current[Treble]) - 1.0;
        lowCutOn = current[LowCut] > 10.5;
        highCutOn = current[HighCut] < 19500.0;
        if (lowCutOn) lowCut.set(current[LowCut], 0.707, rate);
        if (highCutOn) highCut.set(current[HighCut], 0.707, rate);
        // Air swallows treble roughly with the square of frequency times distance.
        airOn = current[Distance] > 1.0;
        if (airOn) {
            const double cutoff = std::min(20000.0, 90000.0 / std::sqrt(current[Distance]) / (1.0 + current[Distance] / 900.0));
            air.cutoff(cutoff, rate);
            air2.cutoff(cutoff * 1.5, rate);
        }
    }

    double finish(double x) noexcept {
        if (!std::isfinite(x)) x = 0.0;
        x += bass.low(x) * bassGain;
        x += (x - treble.low(x)) * trebleGain;
        if (lowCutOn) x = lowCut.high(x);
        if (highCutOn) x = highCut.low(x);
        if (airOn) x = air2.low(air.low(x));
        if (current[Drive] > 0.0) {
            const double push = 1.0 + 14.0 * current[Drive] * current[Drive];
            x = lerp(x, std::tanh(x * push) / std::tanh(push) * 0.9, std::min(1.0, current[Drive] * 3.0));
        }
        space.write(x);
        if (current[Space] > 0.0) {
            double early{};
            for (std::size_t i = 0; i < tapSeconds.size(); ++i) early += space.read(tapSeconds[i] * current[SpaceSize] * rate) * tapGain[i];
            x += spaceTone.low(early) * current[Space];
        }
        x *= gainNow;
        // Transparent below -3 dBFS, then a smooth knee that never reaches full scale.
        const double size = std::fabs(x);
        if (size > 0.7) x = std::copysign(0.7 + 0.29 * std::tanh((size - 0.7) / 0.29), x);
        return x;
    }

    void next_block() noexcept {
        refresh(false);
        model->control(current.data());
        model->render(block.data(), kControlFrames);
        const double step = gainNow < 0.0 ? 0.0 : (gain - gainNow) / static_cast<double>(kControlFrames);
        if (gainNow < 0.0) gainNow = gain;
        double peak{};
        for (double& sample : block) {
            gainNow += step;
            sample = finish(sample);
            peak = std::max(peak, std::fabs(sample));
        }
        level = peak;
        if (peak < 2.0e-4 && !model->pending()) quietSeconds += static_cast<double>(kControlFrames) / rate;
        else quietSeconds = 0.0;
        cursor = 0U;
    }
};

ProceduralVoice::ProceduralVoice(const ProceduralPatch& source, std::uint32_t sampleRate, std::uint64_t instanceSeed)
    : impl_(std::make_unique<Impl>()) {
    ProceduralPatch patch = source;
    patch.sanitize();
    Impl& s = *impl_;
    s.kind = patch.model;
    s.info = procedural_parameters(patch.model);
    s.rate = static_cast<double>(std::clamp<std::uint32_t>(sampleRate, 8000U, 384000U));
    s.smoothing = 1.0 - std::exp(-static_cast<double>(kControlFrames) / (0.012 * s.rate));
    for (std::size_t i = 0; i < s.info.size(); ++i) s.target[i] = static_cast<double>(patch.values[i]);
    Rng rng;
    rng.seed(patch.seed * 0x9E3779B97F4A7C15ULL ^ instanceSeed * 0xD6E8FEB86659FD93ULL);
    s.model = entry(patch.model).create();
    s.model->prepare(s.rate, rng.next());
    // Reflection pattern of a few nearby surfaces, in seconds per metre of space size.
    static constexpr std::array<double, 7> metres{0.31, 0.57, 0.79, 1.13, 1.49, 1.87, 2.31};
    for (std::size_t i = 0; i < metres.size(); ++i) {
        s.tapSeconds[i] = metres[i] * rng.range(0.93, 1.07) / 343.0;
        s.tapGain[i] = (rng.uniform() < 0.5 ? -0.7 : 0.7) / (1.0 + metres[i]);
    }
    s.space.allocate(2.31 * 1.07 / 343.0 * 80.0 * s.rate + 8.0);
    s.bass.cutoff(160.0, s.rate);
    s.treble.cutoff(4000.0, s.rate);
    s.spaceTone.cutoff(5500.0, s.rate);
    s.refresh(true);
    s.model->control(s.current.data());
}
ProceduralVoice::~ProceduralVoice() = default;

ProceduralModel ProceduralVoice::model() const noexcept { return impl_->kind; }

void ProceduralVoice::set_parameter(std::size_t index, float value) noexcept {
    if (index >= impl_->info.size()) return;
    impl_->target[index] = static_cast<double>(sanitize_value(impl_->info[index], value));
}

void ProceduralVoice::trigger(float velocity) noexcept {
    Impl& s = *impl_;
    // A trigger uses the parameters as they are set now, not where smoothing has got to.
    s.refresh(true);
    s.model->control(s.current.data());
    s.model->trigger(static_cast<double>(std::isfinite(velocity) ? std::clamp(velocity, 0.0F, 1.0F) : 1.0F));
    s.triggered = true;
    s.quietSeconds = 0.0;
}

void ProceduralVoice::render(float* mono, std::size_t frames) noexcept {
    if (mono == nullptr) return;
    Impl& s = *impl_;
    for (std::size_t i = 0; i < frames; ++i) {
        if (s.cursor == kControlFrames) s.next_block();
        mono[i] = static_cast<float>(s.block[s.cursor++]);
    }
}

bool ProceduralVoice::sustained() const noexcept { return impl_->model->sustained(); }
bool ProceduralVoice::finished() const noexcept {
    // Long enough to outlast the longest early reflection.
    return impl_->triggered && !impl_->model->sustained() && impl_->quietSeconds > 0.6;
}

DecodedAudioAsset bake_procedural_sound(const ProceduralPatch& patch, const ProceduralBakeOptions& options) {
    DecodedAudioAsset asset;
    const std::uint32_t rate = std::clamp<std::uint32_t>(options.sampleRate, 8000U, 384000U);
    ProceduralVoice voice(patch, rate, options.variation);
    voice.trigger(options.velocity);
    const bool sustained = voice.sustained();
    const bool fixed = options.seconds > 0.0F && std::isfinite(options.seconds);
    const double seconds = fixed ? std::min(600.0, static_cast<double>(options.seconds)) : sustained ? 4.0 : 12.0;
    std::size_t frames = std::max<std::size_t>(1U, static_cast<std::size_t>(seconds * rate));
    const bool loop = options.loop && sustained;
    std::size_t fade{};
    if (loop) {
        // Let resonances, spool-up and gusts settle so the loop does not contain the start-up.
        std::vector<float> settle(rate);
        voice.render(settle.data(), settle.size());
        fade = std::min(frames / 2U, static_cast<std::size_t>(static_cast<double>(std::clamp(options.loopFadeSeconds, 0.0F, 10.0F)) * rate));
    }
    std::vector<float> samples;
    samples.reserve(frames + fade);
    std::array<float, 512> chunk{};
    while (samples.size() < frames + fade) {
        const std::size_t count = std::min(chunk.size(), frames + fade - samples.size());
        voice.render(chunk.data(), count);
        samples.insert(samples.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(count));
        if (!fixed && voice.finished()) break;
    }
    if (loop) {
        // The material after the end replaces the start, so end -> start is continuous.
        for (std::size_t i = 0; i < fade; ++i) {
            const double t = (static_cast<double>(i) + 0.5) / static_cast<double>(fade) * kPi * 0.5;
            samples[i] = static_cast<float>(static_cast<double>(samples[i]) * std::sin(t) + static_cast<double>(samples[frames + i]) * std::cos(t));
        }
        samples.resize(frames);
    } else if (!fixed || !sustained) {
        while (samples.size() > 1U && std::fabs(samples.back()) < 1.0e-4F) samples.pop_back();
    }
    const std::size_t tail = loop ? 0U : std::min<std::size_t>(samples.size(), rate / 200U);
    for (std::size_t i = 0; i < tail; ++i) samples[samples.size() - 1U - i] *= static_cast<float>(i) / static_cast<float>(tail);

    auto& meta = asset.metadata;
    meta.name = patch.name;
    meta.sampleRate = rate;
    meta.channels = 1U;
    meta.frameCount = samples.size();
    meta.durationSeconds = static_cast<double>(samples.size()) / rate;
    double energy{};
    for (const float sample : samples) {
        meta.peakLinear = std::max(meta.peakLinear, std::fabs(sample));
        energy += static_cast<double>(sample) * static_cast<double>(sample);
    }
    meta.rmsLinear = static_cast<float>(std::sqrt(energy / static_cast<double>(samples.size())));
    meta.approximateLoudnessDbfs = meta.rmsLinear > 1.0e-6F ? 20.0F * std::log10(meta.rmsLinear) : -120.0F;
    if (loop) meta.loop = {0U, samples.size(), true};
    meta.contentHash = audio_content_hash(samples, meta);
    asset.samples = std::move(samples);
    return asset;
}

} // namespace dve::audio
