#pragma once

// Penetration-free contact solver math for shells (cloth), rods (ropes/hair), and solids
// (soft bodies), adapted from ppf-contact-solver (Apache-2.0).
// See third_party/ppf_contact_solver/NOTICE.md.
//
// Provides:
//   * Cubic, quadratic, and logarithmic IPC/PPF contact barrier energy, gradient & curvature
//   * Exact closest-point & barycentric solvers for Point-Edge, Point-Triangle, and Edge-Edge
//   * Additive Continuous Collision Detection (ACCD) safe time-of-impact bounds
//   * Smooth regularized Coulomb friction (gradient + symmetric 3x3 tangent Hessian)
//   * Penetration-free contact clamping & barrier-friction impulse pass for deformable meshes

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "dve/types.hpp"

namespace dve {

enum class PpfBarrierKind : std::uint8_t {
    Cubic = 0,
    Quadratic = 1,
    Logarithm = 2,
};

struct PpfBarrierEval {
    float energy{};
    float gradient{};
    float curvature{};
};

struct PpfCcdParams {
    float lineSearchMaxT{1.0F};
    float reduction{0.1F};
    std::uint32_t maxIterations{64U};
};

struct PpfClosestResult {
    float distance{};
    float squaredDistance{};
    Float3 pointA{};
    Float3 pointB{};
    Float3 normal{0.0F, 1.0F, 0.0F}; // unit vector from B toward A (or fallback +Y if coincident)
    std::array<float, 4> weights{};  // PE: (w0,w1,0,0); PT: (w0,w1,w2,0); EE: (wa0,wa1,wb0,wb1)
};

struct PpfFrictionResponse {
    Float3 gradient{};
    std::array<float, 9> hessian{}; // row-major symmetric 3x3 tangential stiffness
    float lambda{};
    float normalForce{};
};

struct PpfContactSolverSettings {
    PpfBarrierKind barrier{PpfBarrierKind::Cubic};
    float contactGap{0.005F};      // ghat: barrier activation distance (m)
    float contactOffset{0.001F};   // thickness/offset (m)
    float stiffness{1000.0F};      // contact barrier stiffness
    float frictionMu{0.35F};       // Coulomb friction coefficient
    float frictionMinDx{1.0e-4F};  // tangent slip regularization (m)
    float ccdSafetyScale{0.8F};    // conservative scale on ACCD time-of-impact
    PpfCcdParams ccd{};
};

struct PpfContactStepStats {
    std::uint32_t activePointTriangleContacts{};
    std::uint32_t activeEdgeEdgeContacts{};
    float minTimeOfImpact{1.0F};
    float totalBarrierEnergy{};
};

[[nodiscard]] PpfBarrierEval ppf_evaluate_barrier(PpfBarrierKind kind,
                                                  float gap,
                                                  float ghat,
                                                  float offset = 0.0F) noexcept;

[[nodiscard]] PpfClosestResult ppf_point_edge_closest(const Float3& p,
                                                      const Float3& e0,
                                                      const Float3& e1) noexcept;

[[nodiscard]] PpfClosestResult ppf_point_triangle_closest(const Float3& p,
                                                          const Float3& t0,
                                                          const Float3& t1,
                                                          const Float3& t2) noexcept;

[[nodiscard]] PpfClosestResult ppf_edge_edge_closest(const Float3& ea0,
                                                     const Float3& ea1,
                                                     const Float3& eb0,
                                                     const Float3& eb1) noexcept;

// Conservative ACCD time-of-impact in (0, params.lineSearchMaxT]. Returns 0 if already at/below offset.
[[nodiscard]] float ppf_point_edge_ccd(const Float3& p0, const Float3& p1,
                                       const Float3& e00, const Float3& e01,
                                       const Float3& e10, const Float3& e11,
                                       float offset = 0.0F,
                                       const PpfCcdParams& params = {}) noexcept;

[[nodiscard]] float ppf_point_triangle_ccd(const Float3& p0, const Float3& p1,
                                           const Float3& t00, const Float3& t01, const Float3& t02,
                                           const Float3& t10, const Float3& t11, const Float3& t12,
                                           float offset = 0.0F,
                                           const PpfCcdParams& params = {}) noexcept;

[[nodiscard]] float ppf_edge_edge_ccd(const Float3& ea00, const Float3& ea01,
                                      const Float3& eb00, const Float3& eb01,
                                      const Float3& ea10, const Float3& ea11,
                                      const Float3& eb10, const Float3& eb11,
                                      float offset = 0.0F,
                                      const PpfCcdParams& params = {}) noexcept;

// Smooth regularized Coulomb friction gradient and symmetric 3x3 tangent Hessian.
[[nodiscard]] PpfFrictionResponse ppf_friction_response(const Float3& contactForce,
                                                        const Float3& relativeDisplacement,
                                                        const Float3& normal,
                                                        float mu,
                                                        float minDx = 1.0e-4F) noexcept;

// Penetration-free contact step for cloth/rope/soft-body triangles:
//   1. Clamps displacement (xNext - xPrev) using global ACCD min time-of-impact so no vertex
//      tunnels through any non-incident triangle.
//   2. Applies cubic/quadratic/log barrier repulsion + regularized Coulomb friction impulses
//      weighted by inverseMass (0 = pinned/static collider vertex).
[[nodiscard]] PpfContactStepStats ppf_resolve_mesh_contacts(
    std::span<const Float3> previousPositions,
    std::span<Float3> candidatePositions,
    std::span<const float> inverseMasses,
    std::span<const std::array<std::uint32_t, 3>> triangles,
    float deltaSeconds,
    const PpfContactSolverSettings& settings = {}) noexcept;

} // namespace dve
