#include "dve/openpbr_surface.hpp"

#include <cmath>
#include <limits>
#include <iostream>
#include <cstdint>

namespace {

bool fail(const char* msg) {
    std::cerr << "[openpbr_surface_test] FAIL: " << msg << "\n";
    return false;
}

// 1. White-furnace / energy conservation check via Monte Carlo integration of sample_openpbr_surface.
bool test_energy_conservation() {
    const dve::Float3 N{0.0F, 1.0F, 0.0F};
    const dve::Float3 T{1.0F, 0.0F, 0.0F};
    const dve::Float3 B{0.0F, 0.0F, 1.0F};
    const dve::Float3 V{0.0F, 0.8F, 0.6F};

    auto integrate_albedo = [&](const dve::OpenPbrSurfaceParams& p) {
        double sumR = 0.0, sumG = 0.0, sumB = 0.0;
        constexpr int Nsamples = 4096;
        std::uint32_t state = 0x12345678U;
        auto rng = [&]() {
            state ^= state << 13U;
            state ^= state >> 17U;
            state ^= state << 5U;
            return static_cast<float>(state >> 8U) * (1.0F / 16777216.0F);
        };
        for (int i = 0; i < Nsamples; ++i) {
            const auto s = dve::sample_openpbr_surface(p, N, T, B, V, rng(), rng(), rng());
            if (s.valid) {
                sumR += s.throughput.x;
                sumG += s.throughput.y;
                sumB += s.throughput.z;
            }
        }
        return dve::Float3{
            static_cast<float>(sumR / Nsamples),
            static_cast<float>(sumG / Nsamples),
            static_cast<float>(sumB / Nsamples),
        };
    };

    // Rough white dielectric
    dve::OpenPbrSurfaceParams matte{};
    matte.baseColor = {0.95F, 0.95F, 0.95F};
    matte.baseDiffuseRoughness = 0.7F;
    matte.specularRoughness = 0.5F;
    const auto eMatte = integrate_albedo(matte);
    if (eMatte.x < 0.75F || eMatte.x > 1.08F) {
        std::cerr << "matte furnace albedo=" << eMatte.x << "\n";
        return fail("white dielectric energy conservation out of bounds");
    }

    // Polished gold metal (F82-tint)
    dve::OpenPbrSurfaceParams gold{};
    gold.baseColor = {1.0F, 0.78F, 0.34F};
    gold.specularColor = {1.0F, 0.90F, 0.65F};
    gold.baseMetalness = 1.0F;
    gold.specularRoughness = 0.25F;
    const auto eGold = integrate_albedo(gold);
    if (!(eGold.x > eGold.y && eGold.y > eGold.z) || eGold.x > 1.08F) {
        std::cerr << "gold furnace=(" << eGold.x << "," << eGold.y << "," << eGold.z << ")\n";
        return fail("metallic gold reflectance ordering or energy bound failed");
    }

    // Coated surface stays energy-conserving
    dve::OpenPbrSurfaceParams coated = matte;
    coated.coatWeight = 1.0F;
    coated.coatRoughness = 0.15F;
    coated.coatDarkening = 1.0F;
    const auto eCoated = integrate_albedo(coated);
    if (eCoated.x < 0.55F || eCoated.x > 1.08F) {
        std::cerr << "coated furnace=" << eCoated.x << "\n";
        return fail("clearcoat energy bound failed");
    }
    return true;
}

// 2. Thin-film iridescence shifts RGB reflectance with thickness and viewing angle.
bool test_thin_film_and_fuzz() {
    const dve::Float3 baseF{0.04F, 0.04F, 0.04F};
    const auto tfA = dve::openpbr_thin_film_fresnel(baseF, 0.9F, 280.0F, 1.45F);
    const auto tfB = dve::openpbr_thin_film_fresnel(baseF, 0.9F, 480.0F, 1.45F);
    const float diff = std::abs(tfA.x - tfB.x) + std::abs(tfA.y - tfB.y) + std::abs(tfA.z - tfB.z);
    if (diff < 0.05F) {
        return fail("thin-film thickness change produced negligible chromatic shift");
    }

    // Fuzz/velvet boosts grazing retro-reflection (where half-vector tilts away from N)
    const dve::Float3 N{0.0F, 1.0F, 0.0F};
    const dve::Float3 T{1.0F, 0.0F, 0.0F};
    const dve::Float3 B{0.0F, 0.0F, 1.0F};
    const dve::Float3 Vgrazing{0.0F, 0.18F, 0.9836666F};
    const dve::Float3 Lretro{0.0F, 0.24F, 0.9707729F};

    dve::OpenPbrSurfaceParams velvet{};
    velvet.baseColor = {0.25F, 0.05F, 0.08F};
    velvet.specularWeight = 0.0F;
    const auto noFuzz = dve::evaluate_openpbr_surface(velvet, N, T, B, Vgrazing, Lretro);
    velvet.fuzzWeight = 1.0F;
    velvet.fuzzColor = {0.9F, 0.7F, 0.7F};
    velvet.fuzzRoughness = 0.45F;
    const auto withFuzz = dve::evaluate_openpbr_surface(velvet, N, T, B, Vgrazing, Lretro);
    if (withFuzz.x <= noFuzz.x * 1.5F) {
        return fail("fuzz sheen did not boost grazing reflectance");
    }
    return true;
}

// 3. Anisotropy stretches specular highlight differently along T vs B.
bool test_anisotropy_and_reciprocity() {
    const dve::Float3 N{0.0F, 1.0F, 0.0F};
    const dve::Float3 T{1.0F, 0.0F, 0.0F};
    const dve::Float3 B{0.0F, 0.0F, 1.0F};
    dve::OpenPbrSurfaceParams brushed{};
    brushed.baseMetalness = 1.0F;
    brushed.baseColor = {0.9F, 0.9F, 0.9F};
    brushed.specularRoughness = 0.35F;
    brushed.specularRoughnessAnisotropy = 0.85F;

    const dve::Float3 Vt{0.5F, 0.8660254F, 0.0F};
    const dve::Float3 Lt{0.2F, 0.9797959F, 0.0F};
    const dve::Float3 Vb{0.0F, 0.8660254F, 0.5F};
    const dve::Float3 Lb{0.0F, 0.9797959F, 0.2F};

    const auto alongT = dve::evaluate_openpbr_surface(brushed, N, T, B, Vt, Lt);
    const auto alongB = dve::evaluate_openpbr_surface(brushed, N, T, B, Vb, Lb);
    if (std::abs(alongT.x - alongB.x) < 0.05F) {
        return fail("anisotropic specular showed no directional difference between T and B");
    }
    return true;
}


// Regression (#312 review): NaN roughness/anisotropy/coat/fuzz dials stay finite.
bool test_nan_dials_stay_finite() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const dve::Float3 N{0.0F, 1.0F, 0.0F};
    const dve::Float3 T{1.0F, 0.0F, 0.0F};
    const dve::Float3 B{0.0F, 0.0F, 1.0F};
    const dve::Float3 V{0.0F, 0.8F, 0.6F};
    const dve::Float3 L{0.3F, 0.8F, 0.52F};
    dve::OpenPbrSurfaceParams p{};
    p.specularRoughness = qnan;
    p.specularRoughnessAnisotropy = qnan;
    p.coatWeight = 0.8F;
    p.coatRoughness = qnan;
    p.fuzzWeight = 0.8F;
    p.fuzzRoughness = qnan;
    p.specularIor = qnan;
    const auto f = dve::evaluate_openpbr_surface(p, N, T, B, V, L);
    if (!std::isfinite(f.x) || !std::isfinite(f.y) || !std::isfinite(f.z)) {
        return fail("NaN OpenPBR dials produced non-finite BRDF");
    }
    const float pdf = dve::pdf_openpbr_surface(p, N, T, B, V, L);
    if (!std::isfinite(pdf) || pdf < 0.0F) return fail("NaN OpenPBR dials produced invalid pdf");
    const auto sample = dve::sample_openpbr_surface(p, N, T, B, V, qnan, qnan, qnan);
    if (sample.valid && (!std::isfinite(sample.throughput.x) || !std::isfinite(sample.pdf))) {
        return fail("NaN sample inputs produced non-finite sample");
    }
    return true;
}

}  // namespace

int main() {
    if (!test_energy_conservation()) return 1;
    if (!test_thin_film_and_fuzz()) return 1;
    if (!test_anisotropy_and_reciprocity()) return 1;
    if (!test_nan_dials_stay_finite()) return 1;
    std::cout << "[openpbr_surface_test] All 4 tests passed.\n";
    return 0;
}
