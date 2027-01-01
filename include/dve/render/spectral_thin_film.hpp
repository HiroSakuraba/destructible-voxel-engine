#pragma once
// Physically exact spectral thin-film & multilayer interference via the 2x2 Abeles
// Transfer-Matrix Method (TMM) over 380..780 nm with CIE 1931 2-degree integration.
//
// Supports complex refractive indices n(lambda) + i*k(lambda) for metallic substrates
// (bismuth, titanium), dielectric/organic Bragg stacks (pearl nacre, peacock feather
// melanin gratings), 2D LUT baking for GPU shaders, and procedural spatial thickness
// fields matching each real material.

#include <complex>
#include <cstdint>
#include <string>
#include <vector>

#include "dve/types.hpp"
#include <cstddef>

namespace dve::render {

// Wavelength-dependent complex refractive index N(lambda) = n + i*k.
// Cauchy dispersion: n(lambda_um) = a + b / lambda_um^2; k(lambda_um) = k0 + k1 / lambda_um^2.
struct ComplexDispersion {
    double nA{1.5};
    double nB{0.0};
    double kA{0.0};
    double kB{0.0};

    [[nodiscard]] std::complex<double> evaluate(double wavelengthNm) const noexcept;
};

struct ThinFilmLayer {
    ComplexDispersion ior{};
    double thicknessNm{0.0};   // base physical thickness in nanometres
    double scaleWithParam{1.0}; // 1.0 = scales with variable thickness parameter (t), 0.0 = fixed
};

struct ThinFilmStack {
    std::string name;
    ComplexDispersion ambient{1.0, 0.0, 0.0, 0.0};   // air (n=1)
    ComplexDispersion substrate{1.5, 0.0, 0.0, 0.0}; // base dielectric or complex metal
    std::vector<ThinFilmLayer> layers;               // ordered ambient -> substrate
};

enum class ThinFilmPreset : std::uint32_t {
    BismuthOxide = 0,     // Bi2O3 over metallic Bi (stepped hopper crystal terraces)
    AnodizedTitanium = 1, // TiO2 over metallic Ti (voltage-controlled oxide thickness)
    PearlNacre = 2,       // Alternating aragonite / conchiolin Bragg stack
    PeacockFeather = 3,   // Melanin-rod effective-medium Bragg stack under keratin
    SoapFilm = 4,         // Air / water+surfactant film (n~1.333) / Air suspended bubble membrane
};

struct ThinFilmLutSettings {
    std::uint32_t angleSamples{256U};     // cos(theta_i) in [0, 1]
    std::uint32_t thicknessSamples{512U}; // thickness parameter in [minThicknessNm, maxThicknessNm]
    double minThicknessNm{0.0};
    double maxThicknessNm{800.0};
    double wavelengthStepNm{5.0};         // 380..780 nm
};

struct ThinFilmLut {
    std::uint32_t width{};   // angleSamples (u = cosTheta)
    std::uint32_t height{};  // thicknessSamples (v = normalized thickness)
    double minThicknessNm{};
    double maxThicknessNm{};
    std::vector<Float3> rgb; // linear sRGB reflectance in [0, 1], row-major (v * width + u)

    [[nodiscard]] bool valid() const noexcept {
        return width > 0U && height > 0U && rgb.size() == static_cast<std::size_t>(width) * height;
    }
    [[nodiscard]] Float3 sample(float cosTheta, float thicknessNm) const noexcept;
};

// Analytic 2x2 Abeles transfer-matrix unpolarized power reflectance at one wavelength.
[[nodiscard]] double tmm_reflectance(const ThinFilmStack& stack,
                                     double cosThetaI,
                                     double wavelengthNm,
                                     double thicknessOverrideScale = 1.0) noexcept;

// Exact spectral reflectance integrated over 380..780 nm with CIE 1931 2-deg matching
// functions and D65 illuminant, transformed to linear sRGB (clamped to [0, 1]).
[[nodiscard]] Float3 spectral_thin_film_rgb(const ThinFilmStack& stack,
                                            double cosThetaI,
                                            double thicknessParamNm = -1.0,
                                            double wavelengthStepNm = 5.0) noexcept;

// Built-in physically grounded stacks for the four target materials.
[[nodiscard]] ThinFilmStack make_thin_film_preset(ThinFilmPreset preset);

// Anodized titanium oxide thickness (~1.8 nm per volt of anodizing potential).
[[nodiscard]] inline double titanium_voltage_to_thickness_nm(double voltage) noexcept {
    return voltage > 0.0 ? voltage * 1.8 : 0.0;
}

// Bake a 2D (cosTheta x thicknessNm) linear sRGB reflectance LUT for GPU sampling.
[[nodiscard]] ThinFilmLut bake_thin_film_lut(const ThinFilmStack& stack,
                                             const ThinFilmLutSettings& settings = {});

// Procedural spatial thickness helpers (nanometres) that sell each real material.
[[nodiscard]] float bismuth_hopper_thickness_nm(float u, float v, std::uint32_t steps = 10U) noexcept;
[[nodiscard]] float titanium_anodized_thickness_nm(float u, float v, float voltage) noexcept;
[[nodiscard]] float pearl_nacre_period_nm(float u, float v) noexcept;
[[nodiscard]] float peacock_barbule_thickness_nm(float u, float v) noexcept;

} // namespace dve::render
