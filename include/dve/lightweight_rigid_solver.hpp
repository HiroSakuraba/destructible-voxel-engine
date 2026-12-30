#pragma once

// Clean-room MIT lightweight deterministic 3D rigid-body contact solver for DVE.
// Zero third-party dependencies: supports Spheres, Oriented Boxes (SAT + face clipping),
// and Static Half-Space Planes with persistent contact manifolds, warm-starting,
// split-impulse position stabilization, isotropic Coulomb friction, and body sleeping.

#include "dve/types.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace dve {

enum class RigidShapeType : std::uint8_t {
    Sphere = 0,
    Box = 1,
    Plane = 2,
};

struct RigidShape {
    RigidShapeType type{RigidShapeType::Sphere};
    float radius{0.5F};                      // Sphere radius
    Float3 halfExtents{0.5F, 0.5F, 0.5F};    // Box half-extents
    Float3 planeNormal{0.0F, 1.0F, 0.0F};    // Plane unit normal
    float planeDistance{0.0F};               // Plane offset: dot(normal, x) <= planeDistance

    static RigidShape make_sphere(float r) noexcept {
        RigidShape s{};
        s.type = RigidShapeType::Sphere;
        s.radius = r > 1e-4F ? r : 1e-4F;
        return s;
    }

    static RigidShape make_box(Float3 half) noexcept {
        RigidShape s{};
        s.type = RigidShapeType::Box;
        s.halfExtents = {
            half.x > 1e-4F ? half.x : 1e-4F,
            half.y > 1e-4F ? half.y : 1e-4F,
            half.z > 1e-4F ? half.z : 1e-4F,
        };
        return s;
    }

    static RigidShape make_plane(Float3 normal, float distance) noexcept {
        RigidShape s{};
        s.type = RigidShapeType::Plane;
        s.planeNormal = normal;
        s.planeDistance = distance;
        return s;
    }
};

struct RigidBodyDesc {
    RigidShape shape{};
    Float3 position{};
    Quaternion orientation{0.0F, 0.0F, 0.0F, 1.0F};
    Float3 linearVelocity{};
    Float3 angularVelocity{};
    float mass{1.0F};          // <= 0 creates a static (immovable) body
    float restitution{0.15F};  // [0, 1]
    float friction{0.5F};      // Coulomb friction coefficient >= 0
    float linearDamping{0.01F};
    float angularDamping{0.02F};
    bool allowSleep{true};
};

struct RigidBodyState {
    std::uint32_t id{};
    RigidShape shape{};
    Float3 position{};
    Quaternion orientation{0.0F, 0.0F, 0.0F, 1.0F};
    Float3 linearVelocity{};
    Float3 angularVelocity{};
    Float3 forceAccum{};
    Float3 torqueAccum{};
    float invMass{};
    Float3 invInertiaLocal{};
    float restitution{0.15F};
    float friction{0.5F};
    float linearDamping{0.01F};
    float angularDamping{0.02F};
    bool allowSleep{true};
    bool sleeping{false};
    float sleepTimer{0.0F};

    [[nodiscard]] bool is_static() const noexcept { return invMass <= 0.0F; }
};

struct RigidContactPoint {
    std::uint32_t bodyA{};
    std::uint32_t bodyB{};
    Float3 worldPoint{};
    Float3 localA{};
    Float3 localB{};
    Float3 normal{0.0F, 1.0F, 0.0F};  // Unit normal pointing from A toward B
    float penetration{};
    float normalImpulse{};
    float tangentImpulse0{};
    float tangentImpulse1{};
};

struct RigidSolverConfig {
    Float3 gravity{0.0F, -9.81F, 0.0F};
    std::uint32_t velocityIterations{16U};
    std::uint32_t positionIterations{6U};
    float warmStartFactor{0.92F};
    float warmStartMatchDistance{0.045F};
    float baumgarteBeta{0.35F};
    float penetrationSlop{0.004F};
    float restitutionVelocityThreshold{1.0F};
    float sleepLinearSpeed{0.05F};
    float sleepAngularSpeed{0.08F};
    float sleepDelaySeconds{0.5F};
};

struct RigidStepStats {
    std::uint32_t activeBodies{};
    std::uint32_t sleepingBodies{};
    std::uint32_t contactCount{};
    std::uint32_t warmStartedContacts{};
};

class LightweightRigidWorld {
public:
    explicit LightweightRigidWorld(RigidSolverConfig config = {}) noexcept;

    [[nodiscard]] std::uint32_t add_body(const RigidBodyDesc& desc);
    // Mutable state access for velocities/forces. Do not mutate id, shape, or
    // invMass (step relies on id == index and add_body's sanitization), and
    // note the pointer is invalidated by the next add_body/clear.
    [[nodiscard]] RigidBodyState* body(std::uint32_t id) noexcept;
    [[nodiscard]] const RigidBodyState* body(std::uint32_t id) const noexcept;
    [[nodiscard]] std::size_t body_count() const noexcept { return bodies_.size(); }

    void apply_force(std::uint32_t id, const Float3& force) noexcept;
    void apply_impulse(std::uint32_t id, const Float3& impulse, const Float3& worldPoint) noexcept;
    void wake_body(std::uint32_t id) noexcept;

    RigidStepStats step(float dt);

    [[nodiscard]] const std::vector<RigidContactPoint>& last_contacts() const noexcept {
        return lastContacts_;
    }

    [[nodiscard]] RigidSolverConfig& config() noexcept { return config_; }
    [[nodiscard]] const RigidSolverConfig& config() const noexcept { return config_; }

    void clear() noexcept;

private:
    struct CachedContact {
        Float3 localA{};
        Float3 localB{};
        float normalImpulse{};
        float tangentImpulse0{};
        float tangentImpulse1{};
    };

    RigidSolverConfig config_{};
    std::vector<RigidBodyState> bodies_{};
    std::vector<RigidContactPoint> lastContacts_{};
    std::unordered_map<std::uint64_t, std::vector<CachedContact>> manifoldCache_{};
};

}  // namespace dve
