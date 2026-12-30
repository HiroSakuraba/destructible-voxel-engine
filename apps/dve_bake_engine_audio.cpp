// Headless Firing Order CLI: lists or bakes any of the 18 engine presets to a 48 kHz stereo WAV.
#include "dve/audio/firing_order.hpp"

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    bool listOnly = false;
    std::string presetName;
    std::filesystem::path outPath;
    float seconds = 3.0F;
    double throttle = 0.45;

    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "--list") listOnly = true;
        else if (a == "--preset") { if (auto* v = next()) presetName = v; else return 2; }
        else if (a == "--out") { if (auto* v = next()) outPath = v; else return 2; }
        else if (a == "--seconds") {
            const char* v = next(); char* end = nullptr;
            if (!v) return 2;
            seconds = std::strtof(v, &end);
            if (end == v || *end != '\0' || !std::isfinite(seconds)) return 2;
        }
        else if (a == "--throttle") {
            const char* v = next(); char* end = nullptr;
            if (!v) return 2;
            throttle = std::strtod(v, &end);
            if (end == v || *end != '\0' || !std::isfinite(throttle)) return 2;
        }
        else {
            std::cerr << "usage: dve_bake_engine_audio --list | --preset <name|index> --out <file.wav> [--seconds s] [--throttle 0..1]\n";
            return 2;
        }
    }

    const auto presets = dve::audio::firing_order_presets();
    if (listOnly) {
        for (std::size_t i = 0; i < presets.size(); ++i) {
            std::cout << i << ": " << presets[i].name << " — " << presets[i].description
                      << " (" << presets[i].cylinders << " cyl, " << presets[i].redlineRpm << " rpm)\n";
        }
        return 0;
    }

    if (presetName.empty() || outPath.empty()) {
        std::cerr << "dve_bake_engine_audio: pass --preset and --out (or --list)\n";
        return 2;
    }

    std::size_t idx = dve::audio::find_firing_order_preset(presetName);
    if (idx >= presets.size()) {
        char* end = nullptr;
        const unsigned long parsed = std::strtoul(presetName.c_str(), &end, 10);
        if (end != presetName.c_str() && *end == '\0' && parsed < presets.size()) idx = parsed;
    }
    if (idx >= presets.size()) {
        std::cerr << "dve_bake_engine_audio: unknown preset '" << presetName << "' (use --list)\n";
        return 2;
    }

    const auto clip = dve::audio::bake_firing_order_clip(idx, seconds, throttle, true);
    std::string err;
    if (!dve::audio::write_wav_file(outPath, clip, dve::audio::WavSampleEncoding::Pcm16, &err)) {
        std::cerr << "dve_bake_engine_audio: write failed: " << err << '\n';
        return 1;
    }
    std::cout << "dve_bake_engine_audio: baked '" << presets[idx].name << "' ("
              << clip.metadata.durationSeconds << " s, 48 kHz stereo) -> " << outPath.string() << '\n';
    return 0;
}
