#pragma once

// Symplectic energy-conserving Hamiltonian integrators (Symplectic Euler, Velocity Verlet,
// 4th-order Forest-Ruth / Yoshida) and Clay/Beauty diagnostic render-mode utilities for DVE
// (MIT, inspired by tuzuminami/symplect3d).

#include "dve/types.hpp"

#include <cstdint>
#include <functional>
#include <span>

namespace dve {

enum class SymplecticScheme : std::uint8_t {
    SymplecticEuler = 0,  // 1st-order symplectic
    VelocityVerlet = 1,   // 2nd-order time-reversible symplectic
    ForestRuth4 = 2,      // 4th-order symplectic (Yoshida / Forest-Ruth)
};

struct SymplecticParticle {
    Float3 position{};
    Float3 velocity{};
    float invMass{1.0F};
};

// Acceleration callback: given current positions, fills per-particle accelerations.
using SymplecticAccelFn = std::function<void(std::span<const SymplecticParticle>, std::span<Float3>)>;

// Advances an N-body / spring / orbital particle system with exact symplectic phase-space volume conservation.
void step_symplectic_system(
    std::span<SymplecticParticle> particles,
    float dtSeconds,
    SymplecticScheme scheme,
    const SymplecticAccelFn& computeAccelerations);

// Clay/Beauty diagnostic viewport shader helper (matching symplect3d's dual Clay+Beauty inspection):
// evaluates matte clay studio shading from surface normal + AO so geometry can be verified independently of textures.
[[nodiscard]] Float3 evaluate_clay_diagnostic_shade(
    const Float3& worldNormal,
    float ambientOcclusion = 1.0F,
    const Float3& keyLightDir = {0.45F, 0.80F, 0.39F}) noexcept;

}  // namespace dve
