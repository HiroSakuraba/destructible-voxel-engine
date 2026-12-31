// Generates a visual PPM contact sheet of DVE's spectral TMM thin-film presets:
//   Row 0: Bismuth oxide (Bi2O3 / Bi) — stepped hopper-crystal terrace thickness + sphere
//   Row 1: Anodized titanium (TiO2 / Ti) — 10V..110V voltage sweep + sphere
//   Row 2: Pearl nacre — 10-bilayer aragonite/conchiolin Bragg stack + soft SSS sphere
//   Row 3: Peacock feather — melanin-rod photonic crystal stack + barbule sphere
#include "dve/render/spectral_thin_film.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <cstddef>

namespace {

using dve::Float3;

std::uint8_t linear_to_srgb8(float v) {
    v = std::clamp(v, 0.0F, 1.0F);
    const float s = v <= 0.0031308F ? v * 12.92F : 1.055F * std::pow(v, 1.0F / 2.4F) - 0.055F;
    return static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0F, 1.0F) * 255.0F));
}

void write_ppm(const std::filesystem::path& path, int w, int h, const std::vector<std::uint8_t>& rgb) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << w << ' ' << h << "\n255\n";
    out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
}

Float3 normalize3(Float3 a) {
    const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
    return l > 1.0e-8F ? Float3{a.x / l, a.y / l, a.z / l} : Float3{0.0F, 0.0F, 1.0F};
}

float dot3(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

} // namespace

int main(int argc, char** argv) {
    using namespace dve::render;
    const std::filesystem::path outPath = argc > 1 ? argv[1] : "out/thin_film_swatches/thin_film_sheet.ppm";

    constexpr int kW = 1024;
    constexpr int kRowH = 220;
    constexpr int kH = kRowH * 4;
    std::vector<std::uint8_t> image(static_cast<std::size_t>(kW) * kH * 3U, 18U);

    struct RowSpec {
        ThinFilmPreset preset;
        float minNm;
        float maxNm;
        Float3 diffuseBase;
        float diffuseWeight;
    };
    const RowSpec rows[4] = {
        {ThinFilmPreset::BismuthOxide,     40.0F, 700.0F, {0.0F, 0.0F, 0.0F},   0.0F},
        {ThinFilmPreset::AnodizedTitanium,  0.0F, 220.0F, {0.0F, 0.0F, 0.0F},   0.0F},
        {ThinFilmPreset::PearlNacre,      160.0F, 420.0F, {0.86F, 0.84F, 0.80F}, 0.55F},
        {ThinFilmPreset::PeacockFeather,  100.0F, 300.0F, {0.02F, 0.04F, 0.03F}, 0.18F},
    };

    const Float3 keyLight = normalize3({0.45F, 0.65F, 0.61F});
    const Float3 viewDir{0.0F, 0.0F, 1.0F};
    const Float3 halfVec = normalize3({keyLight.x + viewDir.x, keyLight.y + viewDir.y, keyLight.z + viewDir.z});

    for (int r = 0; r < 4; ++r) {
        const auto& spec = rows[r];
        ThinFilmLutSettings cfg;
        cfg.angleSamples = 192U;
        cfg.thicknessSamples = 256U;
        cfg.minThicknessNm = spec.minNm;
        cfg.maxThicknessNm = spec.maxNm;
        cfg.wavelengthStepNm = 5.0;
        const auto lut = bake_thin_film_lut(make_thin_film_preset(spec.preset), cfg);

        for (int py = 0; py < kRowH; ++py) {
            const float v = static_cast<float>(py) / static_cast<float>(kRowH - 1);
            const int y = r * kRowH + py;
            for (int px = 0; px < kW; ++px) {
                Float3 color{0.04F, 0.05F, 0.07F};
                if (px < 720) {
                    // Left panel: (thickness across x, viewing angle cosTheta down y)
                    const float u = static_cast<float>(px) / 719.0F;
                    const float dNm = spec.minNm + (spec.maxNm - spec.minNm) * u;
                    const float cosTheta = std::clamp(1.0F - v * 0.85F, 0.15F, 1.0F);
                    const Float3 film = lut.sample(cosTheta, dNm);
                    color = {
                        film.x + spec.diffuseBase.x * spec.diffuseWeight * 0.35F,
                        film.y + spec.diffuseBase.y * spec.diffuseWeight * 0.35F,
                        film.z + spec.diffuseBase.z * spec.diffuseWeight * 0.35F,
                    };
                } else {
                    // Right panel: shaded sphere with each material's real thickness field
                    const float sx = ((static_cast<float>(px - 720) / 303.0F) * 2.0F - 1.0F) * 1.15F;
                    const float sy = (1.0F - v * 2.0F) * 1.0F;
                    const float r2 = sx * sx + sy * sy;
                    if (r2 <= 1.0F) {
                        const float sz = std::sqrt(std::max(0.0F, 1.0F - r2));
                        const Float3 n{sx, sy, sz};
                        const float ndv = std::max(0.05F, dot3(n, viewDir));
                        const float ndl = std::max(0.0F, dot3(n, keyLight));
                        const float ndh = std::max(0.0F, dot3(n, halfVec));
                        const float su = sx * 0.5F + 0.5F;
                        const float sv = sy * 0.5F + 0.5F;
                        float dNm = 0.0F;
                        switch (spec.preset) {
                        case ThinFilmPreset::BismuthOxide:     dNm = bismuth_hopper_thickness_nm(su, sv, 9U); break;
                        case ThinFilmPreset::AnodizedTitanium: dNm = titanium_anodized_thickness_nm(su, sv, 28.0F + su * 52.0F); break;
                        case ThinFilmPreset::PearlNacre:       dNm = pearl_nacre_period_nm(su, sv); break;
                        case ThinFilmPreset::PeacockFeather:   dNm = peacock_barbule_thickness_nm(su, sv); break;
                        }
                        const Float3 film = lut.sample(ndv, dNm);
                        const float specPower = spec.preset == ThinFilmPreset::PearlNacre ? 18.0F : 48.0F;
                        const float specLobe = std::pow(ndh, specPower) * 1.15F;
                        const float envFill = 0.55F + 0.35F * ndl;
                        color = {
                            film.x * (envFill + specLobe) + spec.diffuseBase.x * spec.diffuseWeight * (0.25F + 0.75F * ndl),
                            film.y * (envFill + specLobe) + spec.diffuseBase.y * spec.diffuseWeight * (0.25F + 0.75F * ndl),
                            film.z * (envFill + specLobe) + spec.diffuseBase.z * spec.diffuseWeight * (0.25F + 0.75F * ndl),
                        };
                    }
                }
                const std::size_t idx = (static_cast<std::size_t>(y) * kW + px) * 3U;
                image[idx + 0U] = linear_to_srgb8(color.x);
                image[idx + 1U] = linear_to_srgb8(color.y);
                image[idx + 2U] = linear_to_srgb8(color.z);
            }
        }
    }

    write_ppm(outPath, kW, kH, image);
    std::printf("wrote %s (%dx%d)\n", outPath.generic_string().c_str(), kW, kH);
    return 0;
}
