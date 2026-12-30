#include "dve/symplectic_integrator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <cstddef>

namespace dve {
namespace {

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] float saturate(float x) noexcept { return std::clamp(finite_or(x, 0.0F), 0.0F, 1.0F); }

void drift(std::span<SymplecticParticle> p, float h) noexcept {
    for (auto& b : p) {
        if (b.invMass <= 0.0F) continue;
        b.position.x += b.velocity.x * h;
        b.position.y += b.velocity.y * h;
        b.position.z += b.velocity.z * h;
    }
}

void kick(std::span<SymplecticParticle> p, std::span<const Float3> acc, float h) noexcept {
    for (std::size_t i = 0U; i < p.size(); ++i) {
        if (p[i].invMass <= 0.0F) continue;
        p[i].velocity.x += finite_or(acc[i].x, 0.0F) * h;
        p[i].velocity.y += finite_or(acc[i].y, 0.0F) * h;
        p[i].velocity.z += finite_or(acc[i].z, 0.0F) * h;
    }
}

}  // namespace

void step_symplectic_system(
    std::span<SymplecticParticle> particles,
    float dtSeconds,
    SymplecticScheme scheme,
    const SymplecticAccelFn& computeAccelerations) {
    if (particles.empty() || !computeAccelerations) return;
    const float dt = std::clamp(finite_or(dtSeconds, 0.0F), -1.0F, 1.0F);
    if (std::abs(dt) <= 1e-9F) return;

    std::vector<Float3> acc(particles.size(), Float3{});

    if (scheme == SymplecticScheme::SymplecticEuler) {
        computeAccelerations(particles, acc);
        kick(particles, acc, dt);
        drift(particles, dt);
        return;
    }

    if (scheme == SymplecticScheme::VelocityVerlet) {
        computeAccelerations(particles, acc);
        kick(particles, acc, 0.5F * dt);
        drift(particles, dt);
        computeAccelerations(particles, acc);
        kick(particles, acc, 0.5F * dt);
        return;
    }

    // 4th-order Forest-Ruth / Yoshida symplectic composition:
    // theta = 1 / (2 - 2^(1/3)) ~= 1.3512071919596578
    constexpr double kCbrt2 = 1.2599210498948732;
    constexpr float kTheta = static_cast<float>(1.0 / (2.0 - kCbrt2));
    constexpr float kC1 = 0.5F * kTheta;
    constexpr float kC2 = 0.5F * (1.0F - kTheta);
    constexpr float kD1 = kTheta;
    constexpr float kD2 = 1.0F - 2.0F * kTheta;

    const std::array<float, 4> cCoeffs{kC1, kC2, kC2, kC1};
    const std::array<float, 3> dCoeffs{kD1, kD2, kD1};

    for (std::size_t stage = 0U; stage < 3U; ++stage) {
        drift(particles, cCoeffs[stage] * dt);
        computeAccelerations(particles, acc);
        kick(particles, acc, dCoeffs[stage] * dt);
    }
    drift(particles, cCoeffs[3] * dt);
}

Float3 evaluate_clay_diagnostic_shade(
    const Float3& worldNormal,
    float ambientOcclusion,
    const Float3& keyLightDir) noexcept {
    auto norm3 = [](const Float3& v, const Float3& fb) {
        const float l = std::sqrt(std::max(v.x * v.x + v.y * v.y + v.z * v.z, 0.0F));
        return (l > 1e-6F) ? Float3{v.x / l, v.y / l, v.z / l} : fb;
    };
    const Float3 n = norm3(worldNormal, {0.0F, 1.0F, 0.0F});
    const Float3 lKey = norm3(keyLightDir, {0.45F, 0.80F, 0.39F});
    const Float3 lFill = norm3({-lKey.x, 0.35F, -lKey.z}, {-0.5F, 0.35F, -0.5F});
    const float ao = saturate(ambientOcclusion);

    const float key = std::max(n.x * lKey.x + n.y * lKey.y + n.z * lKey.z, 0.0F);
    const float fill = std::max(n.x * lFill.x + n.y * lFill.y + n.z * lFill.z, 0.0F);
    const float hemi = 0.5F + 0.5F * n.y;

    // Warm neutral sculpting clay base (0.72, 0.69, 0.65)
    const float lit = (0.18F * hemi + 0.68F * key + 0.22F * fill) * (0.25F + 0.75F * ao);
    return {saturate(0.76F * lit), saturate(0.72F * lit), saturate(0.67F * lit)};
}

}  // namespace dve
