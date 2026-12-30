#include "dve/lightweight_rigid_solver.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

namespace {

bool fail(const char* msg) {
    std::cerr << "[lightweight_rigid_solver_test] FAIL: " << msg << "\n";
    return false;
}

// 1. Sphere drop & restitution bounce on static ground plane.
bool test_sphere_bounce() {
    dve::LightweightRigidWorld world{};
    dve::RigidBodyDesc ground{};
    ground.shape = dve::RigidShape::make_plane({0.0F, 1.0F, 0.0F}, 0.0F);
    ground.mass = 0.0F;
    ground.restitution = 0.6F;
    (void)world.add_body(ground);

    dve::RigidBodyDesc ball{};
    ball.shape = dve::RigidShape::make_sphere(0.5F);
    ball.position = {0.0F, 3.0F, 0.0F};
    ball.mass = 1.0F;
    ball.restitution = 0.6F;
    ball.linearDamping = 0.0F;
    const auto ballId = world.add_body(ball);

    bool hitGround = false;
    float peakAfterBounce = 0.0F;
    for (int step = 0; step < 240; ++step) {
        world.step(1.0F / 60.0F);
        const auto* b = world.body(ballId);
        if (!b || !std::isfinite(b->position.y)) return fail("non-finite sphere position");
        if (b->position.y < 0.42F) return fail("sphere tunneled deeply through plane");
        if (!hitGround && b->linearVelocity.y > 0.5F) hitGround = true;
        if (hitGround && b->position.y > peakAfterBounce) peakAfterBounce = b->position.y;
    }
    if (!hitGround) return fail("sphere never bounced off plane");
    // Starting height above rest = 2.5m; e=0.6 -> expected rebound height ~0.5 + 0.36*2.5 = 1.4m.
    if (peakAfterBounce < 1.05F || peakAfterBounce > 1.85F) {
        std::cerr << "peakAfterBounce=" << peakAfterBounce << "\n";
        return fail("sphere restitution peak outside expected range");
    }
    return true;
}

// 2. 4-box tower stays upright, warm-starts, and settles to sleep.
bool test_box_stack_stability_and_sleep() {
    dve::LightweightRigidWorld world{};
    dve::RigidBodyDesc ground{};
    ground.shape = dve::RigidShape::make_plane({0.0F, 1.0F, 0.0F}, 0.0F);
    ground.mass = 0.0F;
    ground.friction = 0.7F;
    ground.restitution = 0.0F;
    (void)world.add_body(ground);

    std::vector<std::uint32_t> boxes;
    for (int i = 0; i < 4; ++i) {
        dve::RigidBodyDesc b{};
        b.shape = dve::RigidShape::make_box({0.5F, 0.5F, 0.5F});
        b.position = {0.0F, 0.505F + static_cast<float>(i) * 1.005F, 0.0F};
        b.mass = 1.0F;
        b.friction = 0.7F;
        b.restitution = 0.0F;
        boxes.push_back(world.add_body(b));
    }

    std::uint32_t totalWarmStarts = 0;
    for (int s = 0; s < 300; ++s) {
        const auto stats = world.step(1.0F / 60.0F);
        totalWarmStarts += stats.warmStartedContacts;
    }

    if (totalWarmStarts < 100U) {
        std::cerr << "totalWarmStarts=" << totalWarmStarts << "\n";
        return fail("persistent contact manifold warm-starting did not engage");
    }

    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const auto* b = world.body(boxes[i]);
        const float expectedY = 0.5F + static_cast<float>(i) * 1.0F;
        if (std::abs(b->position.x) > 0.08F || std::abs(b->position.z) > 0.08F) {
            std::cerr << "box " << i << " drifted horizontally: (" << b->position.x << ", " << b->position.z << ")\n";
            return fail("box stack toppled or drifted");
        }
        if (std::abs(b->position.y - expectedY) > 0.06F) {
            std::cerr << "box " << i << " y=" << b->position.y << " expected=" << expectedY << "\n";
            return fail("box stack sunk or exploded vertically");
        }
        if (!b->sleeping) {
            return fail("box stack failed to settle into sleep state");
        }
    }
    return true;
}

// 3. Inclined plane Coulomb friction: high-mu box sticks, low-mu box slides.
bool test_inclined_plane_friction() {
    auto run_slope = [](float mu) -> float {
        dve::LightweightRigidWorld world{};
        // 25-degree incline: tan(25 deg) ~= 0.4663
        constexpr float kAngle = 25.0F * 3.14159265F / 180.0F;
        const float s = std::sin(kAngle);
        const float c = std::cos(kAngle);
        const dve::Float3 n{s, c, 0.0F};

        dve::RigidBodyDesc ramp{};
        ramp.shape = dve::RigidShape::make_plane(n, 0.0F);
        ramp.mass = 0.0F;
        ramp.friction = mu;
        ramp.restitution = 0.0F;
        (void)world.add_body(ramp);

        dve::RigidBodyDesc box{};
        box.shape = dve::RigidShape::make_box({0.5F, 0.25F, 0.5F});
        box.position = {n.x * 0.252F, n.y * 0.252F, 0.0F};
        // Rotate box by -kAngle around Z so its bottom face sits flush on the plane.
        box.orientation = {0.0F, 0.0F, -std::sin(0.5F * kAngle), std::cos(0.5F * kAngle)};
        box.mass = 2.0F;
        box.friction = mu;
        box.restitution = 0.0F;
        box.linearDamping = 0.0F;
        box.angularDamping = 0.0F;
        const auto id = world.add_body(box);

        for (int step = 0; step < 120; ++step) {
            world.step(1.0F / 60.0F);
        }
        return world.body(id)->position.x;
    };

    const float stickX = run_slope(0.85F);  // mu=0.85 > tan(25)=0.466 -> must hold
    const float slideX = run_slope(0.15F);  // mu=0.15 < tan(25)=0.466 -> must slide down +X
    if (stickX > 0.25F) {
        std::cerr << "high-friction box slid too far: x=" << stickX << "\n";
        return fail("high-friction box failed to stick on 25-degree incline");
    }
    if (slideX < 1.5F) {
        std::cerr << "low-friction box did not slide enough: x=" << slideX << "\n";
        return fail("low-friction box failed to slide down 25-degree incline");
    }
    return true;
}

// 4. Bit-identical determinism across two independent runs.
bool test_determinism() {
    auto simulate = []() {
        dve::LightweightRigidWorld world{};
        dve::RigidBodyDesc ground{};
        ground.shape = dve::RigidShape::make_plane({0.0F, 1.0F, 0.0F}, 0.0F);
        ground.mass = 0.0F;
        (void)world.add_body(ground);

        dve::RigidBodyDesc box{};
        box.shape = dve::RigidShape::make_box({0.5F, 0.5F, 0.5F});
        box.position = {0.0F, 0.5F, 0.0F};
        box.mass = 1.0F;
        const auto boxId = world.add_body(box);

        dve::RigidBodyDesc sphere{};
        sphere.shape = dve::RigidShape::make_sphere(0.4F);
        sphere.position = {-1.8F, 0.7F, 0.1F};
        sphere.linearVelocity = {5.0F, 0.0F, 0.0F};
        sphere.mass = 1.5F;
        const auto sphereId = world.add_body(sphere);

        for (int i = 0; i < 90; ++i) {
            world.step(1.0F / 60.0F);
        }
        return std::pair<dve::Float3, dve::Float3>{
            world.body(boxId)->position,
            world.body(sphereId)->position,
        };
    };

    const auto [b1, s1] = simulate();
    const auto [b2, s2] = simulate();
    if (b1.x != b2.x || b1.y != b2.y || b1.z != b2.z ||
        s1.x != s2.x || s1.y != s2.y || s1.z != s2.z) {
        return fail("solver is non-deterministic across identical runs");
    }
    return true;
}

}  // namespace

bool test_robustness() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    dve::RigidSolverConfig cfg{};
    cfg.velocityIterations = 0xFFFFFFFFU;  // must be capped, not hang
    cfg.positionIterations = 0xFFFFFFFFU;
    cfg.gravity = {qnan, -9.81f, 0.0f};
    cfg.sleepDelaySeconds = qnan;
    dve::LightweightRigidWorld world(cfg);
    dve::RigidBodyDesc floor{};
    floor.shape = dve::RigidShape::make_plane({0.0f, 1.0f, 0.0f}, 0.0f);
    floor.mass = 0.0f;
    (void)world.add_body(floor);
    dve::RigidBodyDesc bad{};
    bad.shape.type = dve::RigidShapeType::Box;
    bad.shape.halfExtents = {-1.0f, qnan, 0.5f};  // direct shape bypasses make_box
    bad.position = {0.0f, 0.6f, 0.0f};
    bad.mass = qnan;  // must become static, not poisoned dynamic
    bad.restitution = qnan;
    bad.friction = qnan;
    const std::uint32_t badId = world.add_body(bad);
    const auto* badState = world.body(badId);
    if (badState == nullptr || !badState->is_static() ||
        !std::isfinite(badState->invMass) || badState->shape.halfExtents.x <= 0.0f ||
        !std::isfinite(badState->friction)) {
        return fail("NaN mass/shape not sanitized in add_body");
    }
    dve::RigidBodyDesc ball{};
    ball.shape = dve::RigidShape::make_sphere(0.25f);
    ball.position = {0.0f, 1.0f, 0.0f};
    ball.mass = 1.0f;
    const std::uint32_t ballId = world.add_body(ball);
    for (int i = 0; i < 30; ++i) (void)world.step(1.0f / 60.0f);
    const auto* ballState = world.body(ballId);
    if (ballState == nullptr || !std::isfinite(ballState->position.y)) {
        return fail("ball position non-finite after capped-iteration steps");
    }
    return true;
}

int main() {
    if (!test_sphere_bounce()) return 1;
    if (!test_box_stack_stability_and_sleep()) return 1;
    if (!test_inclined_plane_friction()) return 1;
    if (!test_determinism()) return 1;
    if (!test_robustness()) return 1;
    std::cout << "[lightweight_rigid_solver_test] All 4 tests passed.\n";
    return 0;
}
