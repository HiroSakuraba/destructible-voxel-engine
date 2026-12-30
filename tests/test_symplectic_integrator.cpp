#include "dve/symplectic_integrator.hpp"

#include <cmath>
#include <iostream>
#include <vector>
#include <algorithm>

namespace {

bool fail(const char* msg) {
    std::cerr << "[symplectic_integrator_test] FAIL: " << msg << "\n";
    return false;
}

// Kepler 2-body elliptical orbit: Forest-Ruth 4th-order preserves total Hamiltonian energy tightly over 2000 steps.
bool test_kepler_energy_conservation_and_reversibility() {
    auto keplerAccel = [](std::span<const dve::SymplecticParticle> p, std::span<dve::Float3> acc) {
        const auto& r = p[0].position;
        const float r2 = r.x * r.x + r.y * r.y + r.z * r.z;
        const float invR3 = 1.0F / (r2 * std::sqrt(r2));
        acc[0] = {-r.x * invR3, -r.y * invR3, -r.z * invR3};
    };
    auto energy = [](const dve::SymplecticParticle& p) {
        const float v2 = p.velocity.x * p.velocity.x + p.velocity.y * p.velocity.y + p.velocity.z * p.velocity.z;
        const float r = std::sqrt(p.position.x * p.position.x + p.position.y * p.position.y + p.position.z * p.position.z);
        return 0.5F * v2 - 1.0F / r;
    };

    // Eccentric orbit (e = 0.4)
    std::vector<dve::SymplecticParticle> fr4{{{1.0F, 0.0F, 0.0F}, {0.0F, 0.77459667F, 0.0F}, 1.0F}};
    std::vector<dve::SymplecticParticle> verlet = fr4;
    const float e0 = energy(fr4[0]);

    constexpr float dt = 0.02F;
    float maxErrFR4 = 0.0F;
    float maxErrVerlet = 0.0F;
    for (int i = 0; i < 2000; ++i) {
        dve::step_symplectic_system(fr4, dt, dve::SymplecticScheme::ForestRuth4, keplerAccel);
        dve::step_symplectic_system(verlet, dt, dve::SymplecticScheme::VelocityVerlet, keplerAccel);
        maxErrFR4 = std::max(maxErrFR4, std::abs(energy(fr4[0]) - e0));
        maxErrVerlet = std::max(maxErrVerlet, std::abs(energy(verlet[0]) - e0));
    }
    if (maxErrVerlet > 2e-3F) {
        std::cerr << "maxErrVerlet=" << maxErrVerlet << "\n";
        return fail("Velocity Verlet energy drift exceeded bound");
    }
    if (maxErrFR4 > 1e-4F || maxErrFR4 >= maxErrVerlet * 0.25F) {
        std::cerr << "maxErrFR4=" << maxErrFR4 << " maxErrVerlet=" << maxErrVerlet << "\n";
        return fail("4th-order Forest-Ruth did not conserve energy much tighter than 2nd-order Verlet");
    }

    // Time-reversibility check: step backward 200 steps from a fresh state
    std::vector<dve::SymplecticParticle> rev{{{1.0F, 0.0F, 0.0F}, {0.0F, 0.85F, 0.0F}, 1.0F}};
    for (int i = 0; i < 200; ++i) dve::step_symplectic_system(rev, dt, dve::SymplecticScheme::ForestRuth4, keplerAccel);
    for (int i = 0; i < 200; ++i) dve::step_symplectic_system(rev, -dt, dve::SymplecticScheme::ForestRuth4, keplerAccel);
    if (std::abs(rev[0].position.x - 1.0F) > 1e-3F || std::abs(rev[0].position.y) > 1e-3F) {
        return fail("Forest-Ruth integrator failed time-reversibility check");
    }

    // Clay diagnostic shade check
    const auto clayTop = dve::evaluate_clay_diagnostic_shade({0.0F, 1.0F, 0.0F}, 1.0F);
    const auto clayBot = dve::evaluate_clay_diagnostic_shade({0.0F, -1.0F, 0.0F}, 0.2F);
    if (clayTop.x <= clayBot.x * 2.0F) return fail("clay diagnostic shading lacked key-light contrast");
    return true;
}

}  // namespace

int main() {
    if (!test_kepler_energy_conservation_and_reversibility()) return 1;
    std::cout << "[symplectic_integrator_test] All 1 tests passed.\n";
    return 0;
}
