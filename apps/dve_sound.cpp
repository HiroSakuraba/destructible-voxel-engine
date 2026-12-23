// dve_sound: list, tweak, render and measure procedural sounds from the command line.
// The live version with sliders is dve_sound_lab.

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

#include "dve/audio/procedural_sound.hpp"

namespace {

using namespace dve::audio;

constexpr const char* kUsage = R"(usage: dve_sound <command> [...]

  list                         presets, with their id, category and model
  params <model|preset>        every parameter: range, value and what it does
  render <sound> <out.wav|out.dvesample> [options] [key=value ...]
  save <sound> <out.dveproc> [options] [key=value ...]
  measure [sound]              loudness, brightness, hit-to-hit difference and CPU cost
  calibrate                    gain trim each preset needs to sit at the library's loudness

<sound> is a preset name or id, or a .dveproc file.
options:
  --seconds S    length (default: until it ends; 4 s for continuous sounds)
  --velocity V   0..1 (default 1)
  --take N       another performance of the same sound (default 0)
  --rate HZ      sample rate (default 48000)
  --loop         seamless loop (continuous sounds)
  --morph SOUND AMOUNT    blend towards another sound of the same model, 0..1
  --randomize AMOUNT SEED move the settings by up to AMOUNT (0..1) of their range
)";

template <class T> bool number(std::string_view text, T& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::optional<ProceduralPatch> load(const std::string& sound, std::string& error) {
    if (sound.ends_with(".dveproc")) return read_procedural_patch(sound, &error);
    std::size_t id{};
    if (number(sound, id) && id < procedural_presets().size()) return procedural_preset_patch(id);
    auto patch = procedural_preset_patch(std::string_view(sound));
    if (!patch) error = "no preset named '" + sound + "' (see: dve_sound list)";
    return patch;
}

struct Measurement {
    double rms{}, loudest{}, peak{}, centroid{}, decay{}, hitCorrelation{}, periodicity{}, cpu{}, dc{};
};

void fft(std::vector<std::complex<double>>& a) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1U;
        for (; j & bit; bit >>= 1U) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t length = 2; length <= n; length *= 2) {
        const auto step = std::polar(1.0, -2.0 * std::numbers::pi / static_cast<double>(length));
        for (std::size_t i = 0; i < n; i += length) {
            std::complex<double> w = 1.0;
            for (std::size_t k = 0; k < length / 2; ++k, w *= step) {
                const auto u = a[i + k], v = a[i + k + length / 2] * w;
                a[i + k] = u + v;
                a[i + k + length / 2] = u - v;
            }
        }
    }
}

Measurement measure(const ProceduralPatch& patch) {
    constexpr std::uint32_t kRate = 48000;
    Measurement result;
    ProceduralVoice voice(patch, kRate, 7);
    const bool sustained = voice.sustained();
    std::vector<float> samples(kRate * (sustained ? 10U : 6U)), second(4800);
    voice.trigger(1.0F);
    const auto start = std::chrono::steady_clock::now();
    voice.render(samples.data(), samples.size());
    result.cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / (static_cast<double>(samples.size()) / kRate) * 100.0;
    if (!sustained) {
        voice.trigger(1.0F);
        voice.render(second.data(), second.size());
        double xy{}, xx{}, yy{};
        for (std::size_t i = 0; i < second.size(); ++i) {
            const double x = static_cast<double>(samples[i]), y = static_cast<double>(second[i]);
            xy += x * y; xx += x * x; yy += y * y;
        }
        result.hitCorrelation = xy / std::sqrt(xx * yy + 1.0e-20);
    }
    // One-shots: measure the audible part, not the silence after it.
    std::vector<double> envelope;
    double energy{};
    for (std::size_t at = 0; at + 480 <= samples.size(); at += 480) {
        double sum{};
        for (std::size_t i = at; i < at + 480; ++i) {
            const double x = static_cast<double>(samples[i]);
            sum += x * x;
            result.dc += x;
            result.peak = std::max(result.peak, std::fabs(x));
        }
        envelope.push_back(sum / 480.0);
        energy += sum;
    }
    result.dc = std::fabs(result.dc) / static_cast<double>(samples.size());
    const double loudestFrame = *std::max_element(envelope.begin(), envelope.end());
    std::size_t last{};
    for (std::size_t i = 0; i < envelope.size(); ++i) if (envelope[i] > loudestFrame * 1.0e-4) last = i;
    result.decay = static_cast<double>(last + 1U) * 0.01;
    result.rms = std::sqrt(energy / (static_cast<double>(last + 1U) * 480.0));
    // Loudest 400 ms.
    const std::size_t window = std::min<std::size_t>(40, envelope.size());
    double running{};
    for (std::size_t i = 0; i < envelope.size(); ++i) {
        running += envelope[i];
        if (i >= window) running -= envelope[i - window];
        result.loudest = std::max(result.loudest, running / static_cast<double>(window));
    }
    result.loudest = std::sqrt(result.loudest);
    double mean{}, variance{};
    for (double& e : envelope) { e = std::sqrt(e); mean += e; }
    mean /= static_cast<double>(envelope.size());
    for (const double e : envelope) variance += (e - mean) * (e - mean);
    for (std::size_t lag = 15; lag < 400 && lag < envelope.size() / 2; ++lag) {
        double sum{};
        for (std::size_t i = 0; i + lag < envelope.size(); ++i) sum += (envelope[i] - mean) * (envelope[i + lag] - mean);
        result.periodicity = std::max(result.periodicity, sum / (variance + 1.0e-20) * static_cast<double>(envelope.size()) / static_cast<double>(envelope.size() - lag));
    }
    double weighted{}, total{};
    std::vector<std::complex<double>> spectrum(4096);
    for (std::size_t at = 0; at + 4096 <= std::min(samples.size(), (last + 1U) * 480U + 4096U); at += 4096) {
        for (std::size_t i = 0; i < 4096; ++i)
            spectrum[i] = static_cast<double>(samples[at + i]) * (0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / 4096.0));
        fft(spectrum);
        for (std::size_t i = 1; i < 2048; ++i) {
            const double power = std::norm(spectrum[i]);
            total += power;
            weighted += power * static_cast<double>(i) * kRate / 4096.0;
        }
    }
    result.centroid = weighted / (total + 1.0e-20);
    return result;
}

double db(double x) { return 20.0 * std::log10(x + 1.0e-9); }

int fail(const std::string& message) { std::cerr << "dve_sound: " << message << '\n'; return 1; }

} // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty() || args[0] == "--help" || args[0] == "-h") { std::cout << kUsage; return args.empty() ? 2 : 0; }
    const std::string& command = args[0];
    std::string error;
    if (command == "list") {
        const auto presets = procedural_presets();
        for (std::size_t i = 0; i < presets.size(); ++i)
            std::printf("%3zu  %-13s %-9s %s\n", i, std::string(presets[i].category).c_str(),
                        std::string(procedural_model_name(presets[i].model)).c_str(), std::string(presets[i].name).c_str());
        return 0;
    }
    if (command == "params" && args.size() == 2U) {
        std::optional<ProceduralPatch> patch;
        if (const auto model = find_procedural_model(args[1])) patch = ProceduralPatch::make_default(*model);
        else patch = load(args[1], error);
        if (!patch) return fail(error);
        const auto parameters = procedural_parameters(patch->model);
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const auto& p = parameters[i];
            std::printf("%-18s %10g  [%g..%g] %-8s %s%s%s\n", std::string(p.key).c_str(), static_cast<double>(patch->values[i]),
                        static_cast<double>(p.minimum), static_cast<double>(p.maximum), std::string(p.unit).c_str(),
                        std::string(p.label).c_str(), p.help.empty() ? "" : " - ", std::string(p.help).c_str());
        }
        return 0;
    }
    if (command == "measure" || command == "calibrate") {
        const bool calibrate = command == "calibrate";
        if (!calibrate) std::printf("%-32s %6s %6s %6s %7s %6s %6s %6s %5s\n", "sound", "rms", "loud", "peak", "centre", "length", "repeat", "cycle", "cpu%");
        const auto row = [&](const ProceduralPatch& patch, std::size_t id) {
            const Measurement m = measure(patch);
            if (calibrate) {
                // Target -20 dBFS for the loudest 400 ms, with short clicks allowed 3 dB into the soft limiter.
                const double trim = std::min(-20.0 - db(m.loudest), 3.0 - db(m.peak));
                std::printf("%zu %.1f\n", id, static_cast<double>(patch.get("gain")) + trim);
            } else {
                std::printf("%-32s %6.1f %6.1f %6.1f %7.0f %6.2f %6.2f %6.2f %5.2f\n", patch.name.c_str(), db(m.rms), db(m.loudest), db(m.peak),
                            m.centroid, m.decay, m.hitCorrelation, m.periodicity, m.cpu);
            }
            std::fflush(stdout);
        };
        if (args.size() > 1U) {
            const auto patch = load(args[1], error);
            if (!patch) return fail(error);
            row(*patch, 0);
        } else {
            for (std::size_t i = 0; i < procedural_presets().size(); ++i) {
                ProceduralPatch patch = procedural_preset_patch(i);
                // Trims are measured well below the output limiter.
                if (calibrate) patch.set("gain", patch.get("gain") - 12.0F);
                row(patch, i);
            }
        }
        return 0;
    }
    if ((command == "render" || command == "save") && args.size() >= 3U) {
        auto patch = load(args[1], error);
        if (!patch) return fail(error);
        ProceduralBakeOptions options;
        for (std::size_t i = 3; i < args.size(); ++i) {
            const std::string& option = args[i];
            const auto next = [&](auto& value) { return ++i < args.size() && number(args[i], value); };
            bool good = true;
            if (option == "--seconds") good = next(options.seconds);
            else if (option == "--velocity") good = next(options.velocity);
            else if (option == "--take") good = next(options.variation);
            else if (option == "--rate") good = next(options.sampleRate);
            else if (option == "--loop") options.loop = true;
            else if (option == "--morph") {
                float amount{};
                const auto other = ++i < args.size() ? load(args[i], error) : std::nullopt;
                if (!other) return fail(error.empty() ? "--morph needs a sound and an amount" : error);
                if (other->model != patch->model) return fail("--morph needs two sounds of the same model");
                good = next(amount);
                if (good) *patch = morph_procedural_patches(*patch, *other, amount);
            } else if (option == "--randomize") {
                float amount{};
                std::uint64_t seed{};
                good = next(amount) && next(seed);
                if (good) *patch = randomize_procedural_patch(*patch, amount, seed);
            } else if (!patch->apply(option, &error)) return fail(error);
            if (!good) return fail("bad value for " + option);
        }
        if (command == "save") return write_procedural_patch(args[2], *patch, &error) ? 0 : fail(error);
        const auto asset = bake_procedural_sound(*patch, options);
        const bool written = args[2].ends_with(".dvesample") ? write_cooked_audio_asset(args[2], asset, &error) : write_wav_file(args[2], asset, WavSampleEncoding::Pcm16, &error);
        if (!written) return fail(error);
        std::printf("%s: %.2f s, %.1f dBFS rms, %.1f dBFS peak\n", args[2].c_str(), asset.metadata.durationSeconds,
                    static_cast<double>(asset.metadata.approximateLoudnessDbfs), db(static_cast<double>(asset.metadata.peakLinear)));
        return 0;
    }
    std::cerr << kUsage;
    return 2;
}
