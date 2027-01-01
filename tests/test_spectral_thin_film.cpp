#include "dve/render/spectral_thin_film.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <algorithm>
#include <complex>

namespace {

int gFailures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        ++gFailures;
        std::printf("FAIL: %s\n", what);
    }
}

bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}

// Closed-form exact Airy formula for a single lossless dielectric film at normal incidence.
double exact_airy_normal(double n0, double n1, double n2, double dNm, double wlNm) {
    const double r01 = (n0 - n1) / (n0 + n1);
    const double r12 = (n1 - n2) / (n1 + n2);
    const double delta = 2.0 * std::numbers::pi * n1 * dNm / wlNm;
    const double c = std::cos(2.0 * delta);
    const double num = r01 * r01 + r12 * r12 + 2.0 * r01 * r12 * c;
    const double den = 1.0 + r01 * r01 * r12 * r12 + 2.0 * r01 * r12 * c;
    return num / den;
}

double exact_metal_fresnel_normal(double n0, std::complex<double> ns) {
    const std::complex<double> r = (std::complex<double>(n0, 0.0) - ns) / (std::complex<double>(n0, 0.0) + ns);
    return std::norm(r);
}

bool rgb_in_unit_range(dve::Float3 c) {
    return std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z) &&
           c.x >= 0.0F && c.x <= 1.0F &&
           c.y >= 0.0F && c.y <= 1.0F &&
           c.z >= 0.0F && c.z <= 1.0F;
}

} // namespace

int main() {
    using namespace dve::render;

    // 1. Single dielectric film matches exact Airy formula to machine precision.
    {
        ThinFilmStack s;
        s.ambient = {1.0, 0.0, 0.0, 0.0};
        s.substrate = {1.52, 0.0, 0.0, 0.0};
        s.layers.push_back({{1.38, 0.0, 0.0, 0.0}, 100.0, 1.0}); // MgF2 anti-reflection coating
        for (double wl : {420.0, 500.0, 550.0, 620.0, 700.0}) {
            const double tmm = tmm_reflectance(s, 1.0, wl);
            const double airy = exact_airy_normal(1.0, 1.38, 1.52, 100.0, wl);
            check(near(tmm, airy, 1.0e-10), "single-layer TMM matches exact Airy formula");
        }
        // Quarter-wave MgF2 at 552 nm (100 * 1.38 * 4 = 552) should strongly suppress reflection (< 1.5%).
        check(tmm_reflectance(s, 1.0, 552.0) < 0.015, "quarter-wave MgF2 acts as anti-reflection coating");
    }

    // 2. Zero-thickness oxide over complex metal matches exact bare-metal complex Fresnel.
    {
        const auto ti = make_thin_film_preset(ThinFilmPreset::AnodizedTitanium);
        const double rZero = tmm_reflectance(ti, 1.0, 550.0, 0.0);
        const double rBare = exact_metal_fresnel_normal(1.0, ti.substrate.evaluate(550.0));
        check(near(rZero, rBare, 1.0e-10), "zero-thickness TiO2 equals bare complex Ti Fresnel");

        const auto bi = make_thin_film_preset(ThinFilmPreset::BismuthOxide);
        const double rBiZero = tmm_reflectance(bi, 1.0, 550.0, 0.0);
        const double rBiBare = exact_metal_fresnel_normal(1.0, bi.substrate.evaluate(550.0));
        check(near(rBiZero, rBiBare, 1.0e-10), "zero-thickness Bi2O3 equals bare complex Bi Fresnel");
    }

    // 3. Energy conservation and finiteness across all 5 physical presets.
    for (auto preset : {ThinFilmPreset::BismuthOxide, ThinFilmPreset::AnodizedTitanium,
                        ThinFilmPreset::PearlNacre, ThinFilmPreset::PeacockFeather,
                        ThinFilmPreset::SoapFilm}) {
        const auto stack = make_thin_film_preset(preset);
        for (double cosI : {0.05, 0.25, 0.5, 0.75, 1.0}) {
            for (double wl : {380.0, 460.0, 550.0, 650.0, 780.0}) {
                const double r = tmm_reflectance(stack, cosI, wl);
                check(std::isfinite(r) && r >= 0.0 && r <= 1.0, "TMM reflectance is finite and in [0, 1]");
            }
            const auto rgb = spectral_thin_film_rgb(stack, cosI);
            check(rgb_in_unit_range(rgb), "integrated spectral RGB is finite and in [0, 1]");
        }
    }
    // 3b. SoapFilm Newton black limit (d -> 0 vanishes by destructive Air/Film/Air phase cancellation).
    {
        const auto soap = make_thin_film_preset(ThinFilmPreset::SoapFilm);
        check(tmm_reflectance(soap, 1.0, 550.0, 0.0) < 1.0e-10, "SoapFilm zero thickness cancels out (Newton black)");
        const auto c350 = spectral_thin_film_rgb(soap, 1.0, 350.0);
        const auto c550 = spectral_thin_film_rgb(soap, 1.0, 550.0);
        check((std::abs(c350.x - c550.x) + std::abs(c350.y - c550.y) + std::abs(c350.z - c550.z)) > 0.02,
              "SoapFilm shifts interference hue across thickness");
    }

    // 4. Anodized titanium voltage sweep produces distinct real hue shifts (~28V blue vs ~55V gold).
    {
        const auto ti = make_thin_film_preset(ThinFilmPreset::AnodizedTitanium);
        const auto c28 = spectral_thin_film_rgb(ti, 1.0, titanium_voltage_to_thickness_nm(28.0));
        const auto c55 = spectral_thin_film_rgb(ti, 1.0, titanium_voltage_to_thickness_nm(55.0));
        const auto c75 = spectral_thin_film_rgb(ti, 1.0, titanium_voltage_to_thickness_nm(75.0));
        const double diff = std::abs(c28.x - c55.x) + std::abs(c28.y - c55.y) + std::abs(c28.z - c55.z);
        check(diff > 0.25, "anodized titanium shifts strongly between 28V and 55V");
        check(std::abs(c55.x - c75.x) + std::abs(c55.y - c75.y) + std::abs(c55.z - c75.z) > 0.20,
              "anodized titanium shifts strongly between 55V and 75V");
        std::printf("Anodized Ti @28V=(%.3f,%.3f,%.3f) @55V=(%.3f,%.3f,%.3f) @75V=(%.3f,%.3f,%.3f)\n",
                    c28.x, c28.y, c28.z, c55.x, c55.y, c55.z, c75.x, c75.y, c75.z);
    }

    // 5. Bismuth multi-order color richness & Peacock angular shift.
    {
        const auto bi = make_thin_film_preset(ThinFilmPreset::BismuthOxide);
        const auto b1 = spectral_thin_film_rgb(bi, 1.0, 120.0);
        const auto b2 = spectral_thin_film_rgb(bi, 1.0, 320.0);
        check(std::abs(b1.x - b2.x) + std::abs(b1.y - b2.y) + std::abs(b1.z - b2.z) > 0.20,
              "bismuth oxide terraces shift strongly in color across thickness");

        const auto pk = make_thin_film_preset(ThinFilmPreset::PeacockFeather);
        const auto pNormal = spectral_thin_film_rgb(pk, 1.0, 175.0);
        const auto pGraze = spectral_thin_film_rgb(pk, 0.45, 175.0);
        check(std::abs(pNormal.x - pGraze.x) + std::abs(pNormal.y - pGraze.y) + std::abs(pNormal.z - pGraze.z) > 0.15,
              "peacock feather stack shifts hue with viewing angle");
    }

    // 6. 2D LUT bake & bilinear lookup closely matches direct TMM evaluation.
    {
        const auto bi = make_thin_film_preset(ThinFilmPreset::BismuthOxide);
        ThinFilmLutSettings cfg;
        cfg.angleSamples = 64U;
        cfg.thicknessSamples = 128U;
        cfg.minThicknessNm = 0.0;
        cfg.maxThicknessNm = 700.0;
        const auto lut = bake_thin_film_lut(bi, cfg);
        check(lut.valid(), "baked thin-film LUT is valid");

        double maxErr = 0.0;
        for (float c : {0.2F, 0.5F, 0.85F, 1.0F}) {
            for (float d : {80.0F, 210.0F, 430.0F, 610.0F}) {
                const auto l = lut.sample(c, d);
                const auto ref = spectral_thin_film_rgb(bi, c, d, cfg.wavelengthStepNm);
                maxErr = std::max(maxErr, static_cast<double>(std::abs(l.x - ref.x)));
                maxErr = std::max(maxErr, static_cast<double>(std::abs(l.y - ref.y)));
                maxErr = std::max(maxErr, static_cast<double>(std::abs(l.z - ref.z)));
            }
        }
        std::printf("Bismuth LUT max channel error vs direct TMM: %.4f\n", maxErr);
        check(maxErr < 0.05, "2D LUT lookup matches direct TMM within 0.05");
    }

    if (gFailures == 0) {
        std::printf("dve_spectral_thin_film_tests: PASS\n");
        return 0;
    }
    return 1;
}
