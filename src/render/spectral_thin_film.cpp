#include "dve/render/spectral_thin_film.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <cstddef>
#include <cstdint>

namespace dve::render {
namespace {

using cd = std::complex<double>;
constexpr double kPi = std::numbers::pi_v<double>;

// Wyman, Sloan & Shirley (2013) multi-lobe analytic fits to CIE 1931 2-deg color matching functions.
// Wavelength in nanometres.
double cie_x(double wl) noexcept {
    const double t1 = (wl - 442.0) * (wl < 442.0 ? 0.0624 : 0.0374);
    const double t2 = (wl - 599.8) * (wl < 599.8 ? 0.0264 : 0.0323);
    const double t3 = (wl - 501.1) * (wl < 501.1 ? 0.0490 : 0.0382);
    return 0.362 * std::exp(-0.5 * t1 * t1) +
           1.056 * std::exp(-0.5 * t2 * t2) -
           0.065 * std::exp(-0.5 * t3 * t3);
}

double cie_y(double wl) noexcept {
    const double t1 = (wl - 568.8) * (wl < 568.8 ? 0.0213 : 0.0247);
    const double t2 = (wl - 530.9) * (wl < 530.9 ? 0.0613 : 0.0322);
    return 0.821 * std::exp(-0.5 * t1 * t1) +
           0.286 * std::exp(-0.5 * t2 * t2);
}

double cie_z(double wl) noexcept {
    const double t1 = (wl - 437.0) * (wl < 437.0 ? 0.0845 : 0.0278);
    const double t2 = (wl - 459.0) * (wl < 459.0 ? 0.0385 : 0.0725);
    return 1.217 * std::exp(-0.5 * t1 * t1) +
           0.681 * std::exp(-0.5 * t2 * t2);
}

// Smooth relative D65 daylight SPD approximation across 380..780 nm (exact normalization cancels scale).
double d65_spd(double wl) noexcept {
    const double t = (wl - 560.0) / 140.0;
    return std::max(0.15, 1.0 - 0.14 * t - 0.18 * t * t + 0.12 * std::exp(-0.5 * std::pow((wl - 460.0) / 48.0, 2.0)));
}

Float3 xyz_to_linear_srgb(double x, double y, double z) noexcept {
    const double r =  3.2406 * x - 1.5372 * y - 0.4986 * z;
    const double g = -0.9689 * x + 1.8758 * y + 0.0415 * z;
    const double b =  0.0557 * x - 0.2040 * y + 1.0570 * z;
    return {
        static_cast<float>(std::clamp(r, 0.0, 1.0)),
        static_cast<float>(std::clamp(g, 0.0, 1.0)),
        static_cast<float>(std::clamp(b, 0.0, 1.0)),
    };
}

// Pick the square root branch with non-negative real part (physical decaying/forward wave).
cd positive_sqrt(cd z) noexcept {
    cd r = std::sqrt(z);
    if (r.real() < 0.0 || (r.real() == 0.0 && r.imag() < 0.0)) r = -r;
    return r;
}

double tmm_reflectance_impl(const ThinFilmStack& stack,
                            double cosThetaI,
                            double wavelengthNm,
                            double thicknessParamNm,
                            bool useParam) noexcept {
    cosThetaI = std::clamp(cosThetaI, 1.0e-5, 1.0);
    if (wavelengthNm <= 0.0) return 0.0;

    const cd n0 = stack.ambient.evaluate(wavelengthNm);
    const cd ns = stack.substrate.evaluate(wavelengthNm);
    const double sinThetaI2 = std::max(0.0, 1.0 - cosThetaI * cosThetaI);
    const cd n0Sin2 = n0 * n0 * sinThetaI2;

    const cd cos0(cosThetaI, 0.0);
    const cd cosS = positive_sqrt(cd(1.0, 0.0) - n0Sin2 / (ns * ns));

    // Characteristic 2x2 matrices M = [[m00, m01], [m10, m11]] for s- and p-polarizations.
    cd ms00(1.0, 0.0), ms01(0.0, 0.0), ms10(0.0, 0.0), ms11(1.0, 0.0);
    cd mp00(1.0, 0.0), mp01(0.0, 0.0), mp10(0.0, 0.0), mp11(1.0, 0.0);

    for (const auto& layer : stack.layers) {
        const double d = (useParam && layer.scaleWithParam > 0.0)
            ? std::max(0.0, thicknessParamNm * layer.scaleWithParam)
            : std::max(0.0, layer.thicknessNm);
        if (d <= 0.0) continue;

        const cd nj = layer.ior.evaluate(wavelengthNm);
        const cd cosJ = positive_sqrt(cd(1.0, 0.0) - n0Sin2 / (nj * nj));
        const cd delta = (2.0 * kPi / wavelengthNm) * nj * d * cosJ;

        const cd c = std::cos(delta);
        const cd s = std::sin(delta);
        const cd iS(0.0, 1.0);

        const cd qs = nj * cosJ;          // TE / s-polarization admittance
        const cd qp = nj / cosJ;          // TM / p-polarization admittance (normalized)

        // Layer matrix L = [[c, -i*s/q], [-i*q*s, c]]
        const cd ls01 = (-iS * s) / qs;
        const cd ls10 = -iS * qs * s;
        const cd ns00 = ms00 * c + ms01 * ls10;
        const cd ns01 = ms00 * ls01 + ms01 * c;
        const cd ns10 = ms10 * c + ms11 * ls10;
        const cd ns11 = ms10 * ls01 + ms11 * c;
        ms00 = ns00; ms01 = ns01; ms10 = ns10; ms11 = ns11;

        const cd lp01 = (-iS * s) / qp;
        const cd lp10 = -iS * qp * s;
        const cd np00 = mp00 * c + mp01 * lp10;
        const cd np01 = mp00 * lp01 + mp01 * c;
        const cd np10 = mp10 * c + mp11 * lp10;
        const cd np11 = mp10 * lp01 + mp11 * c;
        mp00 = np00; mp01 = np01; mp10 = np10; mp11 = np11;
    }

    const cd q0s = n0 * cos0;
    const cd qss = ns * cosS;
    const cd rsNum = (ms00 + ms01 * qss) * q0s - (ms10 + ms11 * qss);
    const cd rsDen = (ms00 + ms01 * qss) * q0s + (ms10 + ms11 * qss);
    const double Rs = std::norm(rsNum / rsDen);

    const cd q0p = n0 / cos0;
    const cd qsp = ns / cosS;
    const cd rpNum = (mp00 + mp01 * qsp) * q0p - (mp10 + mp11 * qsp);
    const cd rpDen = (mp00 + mp01 * qsp) * q0p + (mp10 + mp11 * qsp);
    const double Rp = std::norm(rpNum / rpDen);

    return std::clamp(0.5 * (Rs + Rp), 0.0, 1.0);
}

float hash01(float x, float y) noexcept {
    const float s = std::sin(x * 127.1F + y * 311.7F) * 43758.5453123F;
    return s - std::floor(s);
}

} // namespace

std::complex<double> ComplexDispersion::evaluate(double wavelengthNm) const noexcept {
    const double um = std::max(wavelengthNm, 100.0) * 1.0e-3;
    const double invUm2 = 1.0 / (um * um);
    const double n = std::max(1.0e-4, nA + nB * invUm2);
    const double k = std::max(0.0, kA + kB * invUm2);
    return {n, k};
}

double tmm_reflectance(const ThinFilmStack& stack,
                       double cosThetaI,
                       double wavelengthNm,
                       double thicknessOverrideScale) noexcept {
    if (thicknessOverrideScale == 1.0) {
        return tmm_reflectance_impl(stack, cosThetaI, wavelengthNm, 0.0, false);
    }
    ThinFilmStack scaled = stack;
    for (auto& l : scaled.layers) l.thicknessNm *= thicknessOverrideScale;
    return tmm_reflectance_impl(scaled, cosThetaI, wavelengthNm, 0.0, false);
}

Float3 spectral_thin_film_rgb(const ThinFilmStack& stack,
                              double cosThetaI,
                              double thicknessParamNm,
                              double wavelengthStepNm) noexcept {
    const double step = std::clamp(wavelengthStepNm, 1.0, 20.0);
    const bool useParam = thicknessParamNm >= 0.0;

    double X = 0.0, Y = 0.0, Z = 0.0;
    double normY = 0.0;
    for (double wl = 380.0; wl <= 780.0; wl += step) {
        const double spd = d65_spd(wl);
        const double R = tmm_reflectance_impl(stack, cosThetaI, wl, thicknessParamNm, useParam);
        const double wx = cie_x(wl) * spd;
        const double wy = cie_y(wl) * spd;
        const double wz = cie_z(wl) * spd;
        X += R * wx;
        Y += R * wy;
        Z += R * wz;
        normY += wy;
    }
    if (normY <= 0.0) return {0.0F, 0.0F, 0.0F};
    return xyz_to_linear_srgb(X / normY, Y / normY, Z / normY);
}

ThinFilmStack make_thin_film_preset(ThinFilmPreset preset) {
    ThinFilmStack stack;
    stack.ambient = {1.0, 0.0, 0.0, 0.0};
    switch (preset) {
    case ThinFilmPreset::BismuthOxide:
        // Bi2O3 oxide film (high index ~2.38) over metallic bismuth (n + ik).
        stack.name = "BismuthOxide";
        stack.substrate = {1.85, 0.12, 3.35, 0.05};
        stack.layers.push_back({{2.32, 0.045, 0.0, 0.0}, 280.0, 1.0});
        break;
    case ThinFilmPreset::AnodizedTitanium:
        // TiO2 oxide film (~2.45) over metallic titanium (n + ik).
        stack.name = "AnodizedTitanium";
        stack.substrate = {2.12, 0.08, 2.95, 0.06};
        stack.layers.push_back({{2.40, 0.050, 0.0, 0.0}, 50.0, 1.0});
        break;
    case ThinFilmPreset::PearlNacre: {
        // 10-bilayer Bragg stack: aragonite platelets (~1.66) + conchiolin matrix (~1.53).
        stack.name = "PearlNacre";
        stack.substrate = {1.62, 0.008, 0.0, 0.0};
        for (int i = 0; i < 10; ++i) {
            stack.layers.push_back({{1.66, 0.010, 0.0, 0.0}, 240.0, 0.88});
            stack.layers.push_back({{1.53, 0.006, 0.0, 0.0}, 32.0, 0.12});
        }
        break;
    }
    case ThinFilmPreset::PeacockFeather: {
        // Keratin cortex over 8-period melanin-rod photonic crystal effective-medium stack.
        stack.name = "PeacockFeather";
        stack.substrate = {1.55, 0.01, 0.35, 0.02}; // absorptive melanin core
        stack.layers.push_back({{1.55, 0.012, 0.0, 0.0}, 420.0, 0.0});
        for (int i = 0; i < 8; ++i) {
            stack.layers.push_back({{1.78, 0.025, 0.12, 0.01}, 95.0, 0.55});
            stack.layers.push_back({{1.42, 0.010, 0.0, 0.0}, 78.0, 0.45});
        }
        break;
    }
    case ThinFilmPreset::SoapFilm:
        // Suspended aqueous surfactant film: Air (n=1.0) -> Water+soap (Cauchy n~1.333) -> Air (n=1.0).
        stack.name = "SoapFilm";
        stack.substrate = {1.0, 0.0, 0.0, 0.0};
        stack.layers.push_back({{1.324, 0.0038, 0.0, 0.0}, 450.0, 1.0});
        break;
    }
    return stack;
}

ThinFilmLut bake_thin_film_lut(const ThinFilmStack& stack, const ThinFilmLutSettings& settings) {
    ThinFilmLut lut;
    lut.width = std::max(2U, settings.angleSamples);
    lut.height = std::max(2U, settings.thicknessSamples);
    lut.minThicknessNm = settings.minThicknessNm;
    lut.maxThicknessNm = std::max(settings.minThicknessNm + 1.0, settings.maxThicknessNm);
    lut.rgb.resize(static_cast<std::size_t>(lut.width) * lut.height);

    const double invW = 1.0 / static_cast<double>(lut.width - 1U);
    const double invH = 1.0 / static_cast<double>(lut.height - 1U);
    for (std::uint32_t y = 0U; y < lut.height; ++y) {
        const double v = static_cast<double>(y) * invH;
        const double thicknessNm = lut.minThicknessNm + (lut.maxThicknessNm - lut.minThicknessNm) * v;
        for (std::uint32_t x = 0U; x < lut.width; ++x) {
            const double cosTheta = std::max(1.0e-4, static_cast<double>(x) * invW);
            lut.rgb[static_cast<std::size_t>(y) * lut.width + x] =
                spectral_thin_film_rgb(stack, cosTheta, thicknessNm, settings.wavelengthStepNm);
        }
    }
    return lut;
}

Float3 ThinFilmLut::sample(float cosTheta, float thicknessNm) const noexcept {
    if (!valid()) return {0.0F, 0.0F, 0.0F};
    const float u = std::clamp(cosTheta, 0.0F, 1.0F) * static_cast<float>(width - 1U);
    const float denom = static_cast<float>(std::max(1.0, maxThicknessNm - minThicknessNm));
    const float v = std::clamp((thicknessNm - static_cast<float>(minThicknessNm)) / denom, 0.0F, 1.0F) *
                    static_cast<float>(height - 1U);

    const std::uint32_t x0 = std::min(static_cast<std::uint32_t>(std::floor(u)), width - 1U);
    const std::uint32_t y0 = std::min(static_cast<std::uint32_t>(std::floor(v)), height - 1U);
    const std::uint32_t x1 = std::min(x0 + 1U, width - 1U);
    const std::uint32_t y1 = std::min(y0 + 1U, height - 1U);
    const float fx = u - static_cast<float>(x0);
    const float fy = v - static_cast<float>(y0);

    const auto at = [&](std::uint32_t x, std::uint32_t y) -> Float3 {
        return rgb[static_cast<std::size_t>(y) * width + x];
    };
    const Float3 c00 = at(x0, y0), c10 = at(x1, y0);
    const Float3 c01 = at(x0, y1), c11 = at(x1, y1);
    const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    const float topX = lerp(c00.x, c10.x, fx), topY = lerp(c00.y, c10.y, fx), topZ = lerp(c00.z, c10.z, fx);
    const float botX = lerp(c01.x, c11.x, fx), botY = lerp(c01.y, c11.y, fx), botZ = lerp(c01.z, c11.z, fx);
    return {lerp(topX, botX, fy), lerp(topY, botY, fy), lerp(topZ, botZ, fy)};
}

float bismuth_hopper_thickness_nm(float u, float v, std::uint32_t steps) noexcept {
    // Square hopper-crystal concentric stepped terraces (thicker oxide near edges/steps).
    const float dx = std::abs(u * 2.0F - 1.0F);
    const float dy = std::abs(v * 2.0F - 1.0F);
    const float ring = std::max(dx, dy);
    const float n = static_cast<float>(std::max(steps, 1U));
    const float quantized = std::floor(std::clamp(ring, 0.0F, 0.9999F) * n) / n;
    const float micro = (hash01(std::floor(u * n), std::floor(v * n)) - 0.5F) * 18.0F;
    return std::clamp(65.0F + quantized * 560.0F + micro, 40.0F, 720.0F);
}

float titanium_anodized_thickness_nm(float u, float v, float voltage) noexcept {
    const float baseNm = static_cast<float>(titanium_voltage_to_thickness_nm(voltage));
    // Subtle brushed grain and thermal-oxide drift (+/- 3%).
    const float grain = (std::sin(u * 90.0F) * 0.5F + 0.5F) * 0.03F +
                        (std::sin(v * 14.0F) * 0.5F) * 0.02F;
    return std::clamp(baseNm * (1.0F + grain), 0.0F, 260.0F);
}

float pearl_nacre_period_nm(float u, float v) noexcept {
    const float swell = 0.5F + 0.5F * std::sin(u * 6.283185F * 2.0F + std::sin(v * 9.0F));
    return 240.0F + swell * 120.0F;
}

float peacock_barbule_thickness_nm(float u, float v) noexcept {
    // Fine parallel barbule oscillation shifting blue -> emerald -> bronze across eye-spot.
    const float r = std::sqrt((u - 0.5F) * (u - 0.5F) + (v - 0.5F) * (v - 0.5F));
    const float barbule = std::sin(u * 160.0F) * 8.0F;
    return std::clamp(145.0F + r * 120.0F + barbule, 110.0F, 290.0F);
}

} // namespace dve::render
