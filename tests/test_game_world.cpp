#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>

#include "dve/dvox.hpp"
#include "dve/game_world.hpp"

namespace {

int failures = 0;

#define CHECK(...)                                                                        \
    do {                                                                                  \
        if (!(__VA_ARGS__)) {                                                             \
            std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << "  " #__VA_ARGS__ "\n"; \
            ++failures;                                                                   \
        }                                                                                 \
    } while (false)

using namespace dve;

[[nodiscard]] std::unique_ptr<VoxelObject> make_solid_cube(std::uint64_t id, int size, MaterialId material) {
    auto object = std::make_unique<VoxelObject>(id);
    for (int x = 0; x < size; ++x)
        for (int y = 0; y < size; ++y)
            for (int z = 0; z < size; ++z) object->set_voxel({x, y, z}, material);
    return object;
}

void test_marker_objects() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    GameObjectDesc desc;
    desc.name = "Waypoint";
    desc.tags = {"ai", "waypoint"};
    desc.transform = make_rigid_transform({1.0F, 2.0F, 3.0F}, {});
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    CHECK(id != kInvalidGameObjectId);
    CHECK(world.has_object(id));
    CHECK(world.object_count() == 1);

    const auto pos = world.position(id);
    CHECK(pos.has_value());
    if (pos) CHECK(pos->x == 1.0F && pos->y == 2.0F && pos->z == 3.0F);

    CHECK(world.set_position(id, {5.0F, 5.0F, 5.0F}));
    const auto moved = world.position(id);
    CHECK(moved && moved->x == 5.0F);

    CHECK(world.find_by_name("Waypoint") == id);
    CHECK(!world.find_by_name("Nope").has_value());
    const auto tagged = world.find_by_tag("ai");
    CHECK(tagged.size() == 1 && tagged.front() == id);
    CHECK(world.has_tag(id, "waypoint"));
    CHECK(!world.has_tag(id, "enemy"));

    // A marker has no physics body: velocity/impulse ops are meaningless and must fail cleanly.
    CHECK(!world.linear_velocity(id).has_value());
    CHECK(!world.apply_impulse(id, {0.0F, 1.0F, 0.0F}));

    CHECK(world.destroy_object(id));
    CHECK(!world.has_object(id));
    CHECK(world.object_count() == 0);
}

void test_static_object_is_immovable() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    GameObjectDesc desc;
    desc.name = "Floor";
    desc.voxelSizeMeters = 0.5F;
    desc.dynamic = false;
    desc.voxels = make_solid_cube(1, 4, 1);
    desc.transform = make_rigid_transform({0.0F, -1.0F, 0.0F}, {});
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    CHECK(id != kInvalidGameObjectId);
    CHECK(!world.set_position(id, {10.0F, 10.0F, 10.0F}));
    const auto pos = world.position(id);
    CHECK(pos && pos->y == -1.0F);
}

void test_dynamic_object_impulse_moves_it() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    GameObjectDesc desc;
    desc.name = "Crate";
    desc.voxelSizeMeters = 0.25F;
    desc.dynamic = true;
    desc.voxels = make_solid_cube(2, 4, 1);
    desc.transform = make_rigid_transform({0.0F, 10.0F, 0.0F}, {});
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    if (id == kInvalidGameObjectId) std::cerr << "create_object failed: " << error << "\n";
    CHECK(id != kInvalidGameObjectId);

    const auto before = world.position(id);
    CHECK(before.has_value());

    // A strong sideways impulse should visibly move the object sideways within a handful of
    // ticks, with no floor involved (ReferenceRigidBodyWorld does no contact resolution, so
    // this checks the impulse -> velocity -> integration path, not collision).
    CHECK(world.apply_impulse(id, {500.0F, 0.0F, 0.0F}));
    const auto velocityAfterImpulse = world.linear_velocity(id);
    CHECK(velocityAfterImpulse && velocityAfterImpulse->x > 0.0F);

    for (int step = 0; step < 30; ++step) world.tick(1.0F / 60.0F);

    const auto after = world.position(id);
    CHECK(after.has_value());
    if (before && after) CHECK(after->x > before->x + 0.15F);

    CHECK(world.set_linear_velocity(id, {0.0F, 0.0F, 0.0F}));
    const auto stopped = world.linear_velocity(id);
    CHECK(stopped && stopped->x == 0.0F && stopped->y == 0.0F && stopped->z == 0.0F);
}

void test_damage_and_auto_destroy() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    GameObjectDesc desc;
    desc.name = "Wall";
    desc.voxelSizeMeters = 1.0F;
    desc.dynamic = false;
    desc.voxels = make_solid_cube(1, 4, 1);
    desc.transform = make_rigid_transform({0.0F, 0.0F, 0.0F}, {});
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    if (id == kInvalidGameObjectId) std::cerr << "create_object failed: " << error << "\n";
    CHECK(id != kInvalidGameObjectId);

    int damageEvents = 0;
    int destroyEvents = 0;
    world.on_damage([&](const GameDamageEvent& event) {
        ++damageEvents;
        CHECK(event.objectId == id);
        CHECK(event.removedVoxelCount > 0);
    });
    world.on_destroyed([&](GameObjectId destroyedId) {
        ++destroyEvents;
        CHECK(destroyedId == id);
    });

    // Center of the object, radius large enough to remove some but not all of a 4x4x4 block.
    const auto removedFirst = world.damage_sphere(id, {2.0F, 2.0F, 2.0F}, 1.2F);
    CHECK(removedFirst.has_value() && *removedFirst > 0);
    CHECK(world.has_object(id));
    CHECK(damageEvents == 1);
    CHECK(destroyEvents == 0);

    // A radius covering the whole remaining block empties it and auto-destroys the object.
    const auto removedSecond = world.damage_sphere(id, {2.0F, 2.0F, 2.0F}, 10.0F);
    CHECK(removedSecond.has_value() && *removedSecond > 0);
    CHECK(!world.has_object(id));
    CHECK(damageEvents == 2);
    CHECK(destroyEvents == 1);

    // Damaging a now-nonexistent object must fail cleanly, not resurrect bookkeeping.
    CHECK(!world.damage_sphere(id, {2.0F, 2.0F, 2.0F}, 1.0F).has_value());
}

void test_raycast_unit_correctness() {
    // The specific regression this guards against: query.cpp's raycast_voxels_transformed
    // takes objectTransform.position and the ray origin in the *same* units with no implicit
    // voxel-size scaling, exactly like build_fragment_solver_package. A non-trivial
    // voxelSizeMeters (not 1.0) and a non-zero object position together are exactly the
    // combination that silently breaks if that conversion is wrong in either direction.
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    GameObjectDesc desc;
    desc.name = "Target";
    desc.voxelSizeMeters = 0.5F; // deliberately not 1.0
    desc.dynamic = false;
    desc.voxels = make_solid_cube(2001, 4, 1); // occupies local voxel space [0,4)^3
    desc.transform = make_rigid_transform({10.0F, 0.0F, 0.0F}, {}); // deliberately offset, in meters
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    if (id == kInvalidGameObjectId) std::cerr << "create_object failed: " << error << "\n";
    CHECK(id != kInvalidGameObjectId);

    // World-space box: [10,12] x [0,2] x [0,2] meters (4 voxels * 0.5 m each along each axis).
    // Fire straight down the -X axis from well outside the box, aimed at its center height.
    const auto hit = world.raycast({20.0F, 1.0F, 1.0F}, {-1.0F, 0.0F, 0.0F}, 100.0F);
    CHECK(hit.has_value());
    if (hit) {
        CHECK(hit->objectId == id);
        // Should hit the +X face of the box at world x = 12.0 m (10.0 base + 4 voxels * 0.5 m).
        CHECK(std::fabs(hit->worldPosition.x - 12.0F) < 1.0e-3F);
        CHECK(std::fabs(hit->worldPosition.y - 1.0F) < 1.0e-3F);
        CHECK(std::fabs(hit->worldPosition.z - 1.0F) < 1.0e-3F);
        // Distance from origin (20,1,1) to the hit (12,1,1) is exactly 8 meters.
        CHECK(std::fabs(hit->distance - 8.0F) < 1.0e-3F);
        CHECK(hit->worldNormal.x > 0.5F); // outward-facing +X normal
    }

    // A ray that misses entirely must return nullopt, not a false positive.
    CHECK(!world.raycast({20.0F, 50.0F, 50.0F}, {-1.0F, 0.0F, 0.0F}, 100.0F).has_value());
}

void test_timers() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    int onceFired = 0;
    int repeatFired = 0;
    (void)world.schedule_once(0.25F, [&] { ++onceFired; });
    const GameWorld::TimerId repeating = world.schedule_repeating(0.1F, [&] { ++repeatFired; });

    constexpr float step = 1.0F / 60.0F; // ~0.0167s
    for (int i = 0; i < 15; ++i) world.tick(step); // ~0.25s elapsed
    CHECK(onceFired == 1);
    CHECK(repeatFired >= 2); // fires at ~0.1s and ~0.2s within this window

    const int repeatCountAtCancel = repeatFired;
    CHECK(world.cancel_timer(repeating));
    for (int i = 0; i < 30; ++i) world.tick(step); // another ~0.5s
    CHECK(repeatFired == repeatCountAtCancel); // no further fires after cancellation
    CHECK(onceFired == 1); // one-shot never fires again either

    CHECK(!world.cancel_timer(repeating)); // cancelling twice fails cleanly
}

void test_fragmentation_on_disconnecting_damage() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    // A "dumbbell": two 3x2x2 blocks (A at x=[0,3), B at x=[4,7)) joined by a single-voxel
    // bridge at (3,0,0), which is 6-connectivity-adjacent to both A's x=2 face and B's x=4
    // face. Damaging just the bridge should disconnect A from B.
    auto voxels = std::make_unique<VoxelObject>(9001);
    for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) voxels->set_voxel({x, y, z}, 1);
    voxels->set_voxel({3, 0, 0}, 1); // the bridge
    for (int x = 4; x < 7; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) voxels->set_voxel({x, y, z}, 1);
    CHECK(voxels->occupied_voxel_count() == 25); // 12 + 1 + 12

    GameObjectDesc desc;
    desc.name = "Dumbbell";
    desc.voxelSizeMeters = 1.0F;
    desc.dynamic = false; // deliberately static: fragments must still be created as dynamic debris
    desc.voxels = std::move(voxels);
    desc.transform = make_rigid_transform({0.0F, 0.0F, 0.0F}, {});
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    if (id == kInvalidGameObjectId) std::cerr << "create_object failed: " << error << "\n";
    CHECK(id != kInvalidGameObjectId);
    CHECK(world.object_count() == 1);

    std::vector<GameObjectId> reportedFragments;
    world.on_damage([&](const GameDamageEvent& event) { reportedFragments = event.newFragmentIds; });

    // Center of the bridge voxel, small enough radius to remove only it.
    const auto removed = world.damage_sphere(id, {3.5F, 0.5F, 0.5F}, 0.6F);
    CHECK(removed.has_value() && *removed == 1);

    CHECK(world.has_object(id)); // the larger piece keeps the original id
    CHECK(world.object_count() == 2); // exactly one new fragment
    CHECK(reportedFragments.size() == 1);

    const GameObjectId fragmentId = reportedFragments.empty() ? kInvalidGameObjectId : reportedFragments.front();
    CHECK(fragmentId != kInvalidGameObjectId);
    CHECK(world.has_object(fragmentId));
    CHECK(fragmentId != id);

    // Total remaining voxels across both pieces must equal what was there minus the one
    // removed: no voxels lost or duplicated by the split itself.
    const auto primaryCount = world.voxel_count(id);
    const auto fragmentCount = world.voxel_count(fragmentId);
    CHECK(primaryCount.has_value() && fragmentCount.has_value());
    if (primaryCount && fragmentCount) CHECK(*primaryCount + *fragmentCount == 24);

    // The fragment must be a real, independent dynamic body (falls under gravity), even
    // though the parent object was static.
    const auto fragmentVelocityBefore = world.linear_velocity(fragmentId);
    CHECK(fragmentVelocityBefore.has_value()); // has a body at all, unlike a marker
    CHECK(world.apply_impulse(fragmentId, {0.0F, 5.0F, 0.0F})); // only dynamic bodies accept impulses
}

namespace {
GameObjectId spawn_dumbbell(GameWorld& world, int seed, float originX) {
    auto voxels = std::make_unique<VoxelObject>(seed);
    for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) voxels->set_voxel({x, y, z}, 1);
    voxels->set_voxel({3, 0, 0}, 1); // the bridge
    for (int x = 4; x < 7; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) voxels->set_voxel({x, y, z}, 1);
    GameObjectDesc desc;
    desc.name = "DebrisDumbbell";
    desc.voxelSizeMeters = 1.0F;
    desc.dynamic = false;
    desc.voxels = std::move(voxels);
    desc.transform = make_rigid_transform({originX, 0.0F, 0.0F}, {});
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    CHECK(id != kInvalidGameObjectId);
    return id;
}
} // namespace

void test_debris_limit_recycles_oldest() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    world.set_debris_limit(2);
    CHECK(world.debris_limit() == 2);
    CHECK(world.debris_count() == 0);

    // Break three dumbbells: the three primaries are never counted or
    // retired; the debris cap keeps only the two newest fragments.
    std::vector<GameObjectId> primaries;
    std::vector<GameObjectId> fragments;
    world.on_damage([&](const GameDamageEvent& event) {
        for (const GameObjectId fragment : event.newFragmentIds) fragments.push_back(fragment);
    });
    for (int i = 0; i < 3; ++i) {
        const float originX = 100.0F * static_cast<float>(i);
        const GameObjectId id = spawn_dumbbell(world, 9100 + i, originX);
        primaries.push_back(id);
        const auto removed = world.damage_sphere(id, {originX + 3.5F, 0.5F, 0.5F}, 0.6F);
        CHECK(removed.has_value() && *removed == 1);
    }
    CHECK(fragments.size() == 3);
    CHECK(world.debris_count() == 2);
    CHECK(!world.has_object(fragments[0])); // oldest retired to make room
    CHECK(world.has_object(fragments[1]));
    CHECK(world.has_object(fragments[2]));
    for (const GameObjectId primary : primaries) CHECK(world.has_object(primary));
    CHECK(world.object_count() == 5);

    // Lowering the cap retires the excess immediately, oldest first.
    world.set_debris_limit(1);
    CHECK(world.debris_count() == 1);
    CHECK(!world.has_object(fragments[1]));
    CHECK(world.has_object(fragments[2]));
    world.set_debris_limit(0);
    CHECK(world.debris_count() == 0);
    CHECK(!world.has_object(fragments[2]));
    for (const GameObjectId primary : primaries) CHECK(world.has_object(primary));

    // A zero cap suppresses creation: damage still carves the bridge and
    // the primary keeps a 12-voxel piece, but no fragment body appears.
    GameWorld dryWorld(std::make_unique<ReferenceRigidBodyWorld>());
    dryWorld.set_debris_limit(0);
    const GameObjectId dry = spawn_dumbbell(dryWorld, 9200, 0.0F);
    const auto dryRemoved = dryWorld.damage_sphere(dry, {3.5F, 0.5F, 0.5F}, 0.6F);
    CHECK(dryRemoved.has_value() && *dryRemoved == 1);
    CHECK(dryWorld.object_count() == 1);
    CHECK(dryWorld.debris_count() == 0);
    const auto dryVoxels = dryWorld.voxel_count(dry);
    CHECK(dryVoxels.has_value() && *dryVoxels == 12);
}

void test_spawn_asset_uses_real_per_material_density() {
    // Deliberately checks that spawn_asset's mass comes from the *asset's own* per-material
    // densities (build_material_mass_table_from_definitions), not a single uniform value the
    // way create_object/spawn_box use: half the object is a light material, half is a heavy
    // one, and the expected mass is their weighted sum, not (say) the heavy material applied
    // uniformly or an unrelated default density.
    CookedVoxelAsset asset(777);
    asset.voxelSizeMeters = 0.5F;
    VoxelMaterialDefinition air;
    air.name = "Air";
    air.densityKilogramsPerCubicMeter = 0.0F;
    asset.materials.push_back(air);
    VoxelMaterialDefinition light;
    light.name = "Light";
    light.densityKilogramsPerCubicMeter = 500.0F;
    asset.materials.push_back(light);
    VoxelMaterialDefinition heavy;
    heavy.name = "Heavy";
    heavy.densityKilogramsPerCubicMeter = 5000.0F;
    asset.materials.push_back(heavy);

    // A 4x2x2 block: x in [0,2) is Light (material 1), x in [2,4) is Heavy (material 2).
    for (int x = 0; x < 2; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) asset.object.set_voxel({x, y, z}, 1);
    for (int x = 2; x < 4; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) asset.object.set_voxel({x, y, z}, 2);
    CHECK(asset.object.occupied_voxel_count() == 16);

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "dve_game_world_test_asset.dvox";
    std::string writeError;
    CHECK(write_dvox(path, asset, {}, &writeError));

    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    std::string error;
    const GameObjectId id = world.spawn_asset(path, "MixedDensityBlock", make_rigid_transform({0.0F, 0.0F, 0.0F}, {}),
                                               /*dynamic=*/true, /*structural=*/true, &error);
    if (id == kInvalidGameObjectId) std::cerr << "spawn_asset failed: " << error << "\n";
    CHECK(id != kInvalidGameObjectId);
    CHECK(world.voxel_count(id) == 16U);

    // Expected mass: 8 voxels light + 8 voxels heavy, each voxel 0.5^3 = 0.125 m^3.
    const double expectedMass = 8.0 * 500.0 * 0.125 + 8.0 * 5000.0 * 0.125; // = 500 + 5000 = 5500 kg
    const Float3 impulse{static_cast<float>(expectedMass) * 2.0F, 0.0F, 0.0F}; // should give v = 2 m/s if mass is right
    CHECK(world.apply_impulse(id, impulse));
    const auto velocity = world.linear_velocity(id);
    CHECK(velocity.has_value());
    if (velocity) {
        std::cerr.flush();
        // Generous tolerance: density-quantization (4095 discrete steps between 0 and the
        // heaviest material present) introduces a small, expected rounding error, not a bug.
        CHECK(std::fabs(velocity->x - 2.0F) < 0.05F);
    }

    // A static spawn from the same asset must also work (no mass/velocity involved at all).
    std::string staticError;
    const GameObjectId staticId = world.spawn_asset(
        path, "StaticMixedBlock", make_rigid_transform({10.0F, 0.0F, 0.0F}, {}), /*dynamic=*/false, true, &staticError);
    if (staticId == kInvalidGameObjectId) std::cerr << "static spawn_asset failed: " << staticError << "\n";
    CHECK(staticId != kInvalidGameObjectId);
    CHECK(!world.set_position(staticId, {99.0F, 0.0F, 0.0F})); // static: immovable, same as create_object's static path

    std::filesystem::remove(path);
}

void test_on_tick_listener() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    int tickCount = 0;
    float lastDelta = 0.0F;
    world.on_tick([&](float dt) { ++tickCount; lastDelta = dt; });
    for (int i = 0; i < 5; ++i) world.tick(1.0F / 30.0F);
    CHECK(tickCount == 5);
    CHECK(std::fabs(lastDelta - 1.0F / 30.0F) < 1.0e-6F);
}

void test_lifecycle_memberships_and_deterministic_pooling() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    std::vector<GameLifecycleEvent> events;
    world.on_lifecycle([&](const GameLifecycleEvent& event) { events.push_back(event); });

    GameObjectDesc member;
    member.name = "Enemy Turret";
    member.tags = {"enemy", "turret", "enemy"};
    member.groups = {"defenses"};
    member.layer = 6U;
    const GameObjectId memberId = world.create_object(std::move(member));
    CHECK(memberId != kInvalidGameObjectId);
    CHECK(world.find_by_tag("enemy") == std::vector<GameObjectId>{memberId});
    CHECK(world.find_by_group("defenses") == std::vector<GameObjectId>{memberId});
    CHECK(world.find_by_layer(6U) == std::vector<GameObjectId>{memberId});
    CHECK(!events.empty() && events.back().kind == GameLifecycleEventKind::Spawn);
    CHECK(world.set_enabled(memberId, false));
    CHECK(world.find_by_tag("enemy").empty());
    CHECK(events.back().kind == GameLifecycleEventKind::Disable);
    CHECK(world.set_enabled(memberId, true));
    CHECK(events.back().kind == GameLifecycleEventKind::Enable);

    Component lifecycleComponent;
    lifecycleComponent.type = "game.lifecycle_probe";
    lifecycleComponent.properties.emplace("active", true);
    std::string error;
    Component* added = world.add_component(memberId, std::move(lifecycleComponent), &error);
    CHECK(added != nullptr);
    const ComponentId componentId = added ? added->id : kInvalidComponentId;
    CHECK(events.back().kind == GameLifecycleEventKind::ComponentAdded);
    CHECK(world.set_component_enabled(memberId, componentId, false));
    CHECK(events.back().kind == GameLifecycleEventKind::ComponentDisabled);
    CHECK(world.remove_component(memberId, componentId));
    CHECK(events.back().kind == GameLifecycleEventKind::ComponentRemoved);

    GameObjectPoolDesc poolDesc;
    poolDesc.name = "projectiles";
    poolDesc.capacity = 2U;
    poolDesc.prototype.name = "Projectile";
    poolDesc.prototype.tags = {"projectile"};
    const GameObjectPoolId poolId = world.register_pool(std::move(poolDesc), &error);
    CHECK(poolId != kInvalidGameObjectPoolId);
    CHECK(world.pool_available(poolId) == 2U);
    const GameObjectId first = world.acquire_from_pool(poolId, make_rigid_transform({1.0F, 0.0F, 0.0F}, {}), &error);
    const GameObjectId second = world.acquire_from_pool(poolId, make_rigid_transform({2.0F, 0.0F, 0.0F}, {}), &error);
    CHECK(first != kInvalidGameObjectId && second != kInvalidGameObjectId && first < second);
    CHECK(world.pool_available(poolId) == 0U);
    CHECK(world.acquire_from_pool(poolId, {}, &error) == kInvalidGameObjectId);
    CHECK(world.release_to_pool(first, &error));
    CHECK(world.pool_available(poolId) == 1U);
    const GameObjectId recycled = world.acquire_from_pool(poolId, make_rigid_transform({3.0F, 0.0F, 0.0F}, {}), &error);
    CHECK(recycled == first);
    CHECK(world.destroy_object(second)); // pooled destroy means deterministic release.
    CHECK(world.pool_available(poolId) == 1U);
    CHECK(std::any_of(events.begin(), events.end(), [](const GameLifecycleEvent& event) {
        return event.kind == GameLifecycleEventKind::PoolAcquire && event.poolName == "projectiles";
    }));
    CHECK(std::any_of(events.begin(), events.end(), [](const GameLifecycleEvent& event) {
        return event.kind == GameLifecycleEventKind::PoolRelease && event.poolName == "projectiles";
    }));
}


} // namespace

// Regression: a dynamic object that has moved since it spawned must split where it *is*.
// fragment_after_damage used to rebuild the primary body and create the fragments at the
// spawn transform (Object::authoredTransform), teleporting both back to the spawn point.
void test_fragmentation_of_moved_dynamic_object() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    GameObjectDesc desc;
    desc.name = "Dumbbell";
    desc.voxelSizeMeters = 0.25F;
    desc.dynamic = true;
    desc.transform = make_rigid_transform({0.0F, 10.0F, 0.0F}, {});
    desc.voxels = std::make_unique<VoxelObject>(77);
    for (int x = 0; x < 3; ++x)
        for (int z = 0; z < 3; ++z) {
            for (int y = 0; y < 3; ++y) desc.voxels->set_voxel({x, y, z}, 1);
            for (int y = 5; y < 8; ++y) desc.voxels->set_voxel({x, y, z}, 1);
        }
    desc.voxels->set_voxel({1, 3, 1}, 1);
    desc.voxels->set_voxel({1, 4, 1}, 1);
    std::string error;
    const GameObjectId id = world.create_object(std::move(desc), &error);
    CHECK(id != kInvalidGameObjectId);
    CHECK(world.set_linear_velocity(id, {6.0F, 0.0F, 0.0F}));
    for (int i = 0; i < 30; ++i) world.tick(1.0F / 60.0F);
    const auto moved = world.position(id);
    CHECK(moved && moved->x > 2.0F);
    if (!moved) return;
    const std::size_t before = world.object_count();
    const Float3 neck{moved->x + 0.375F, moved->y + 1.0F, moved->z + 0.375F};
    const auto removed = world.damage_sphere(id, neck, 0.3F);
    CHECK(removed && *removed >= 2U);
    CHECK(world.object_count() == before + 1U);
    for (const GameObjectId other : world.object_ids()) {
        const auto position = world.position(other);
        CHECK(position.has_value());
        if (position) CHECK(std::fabs(position->x - moved->x) < 0.25F && std::fabs(position->y - moved->y) < 0.25F);
    }
}

void test_carved_holes_rebuild_collision() {
    for (const bool dynamic : {false, true}) {
        GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
        auto voxels = std::make_unique<VoxelObject>(100);
        const int depth = dynamic ? 8 : 2;
        for (int x = 0; x < 8; ++x)
            for (int y = 0; y < 8; ++y)
                for (int z = 0; z < depth; ++z) voxels->set_voxel({x, y, z}, 1);
        GameObjectDesc desc;
        desc.name = "Carved slab";
        desc.voxelSizeMeters = 1.0F;
        desc.dynamic = dynamic;
        desc.voxels = std::move(voxels);
        const GameObjectId id = world.create_object(std::move(desc));
        CHECK(id != kInvalidGameObjectId);
        const Float3 origin = dynamic ? Float3{0.5F, 0.5F, -5.0F} : Float3{4.0F, 4.0F, -5.0F};
        const Float3 center = dynamic ? Float3{0, 0, 0} : Float3{4, 4, 1};
        const float radius = dynamic ? 2.5F : 1.5F;
        const float distance = dynamic ? 6.0F : 10.0F;
        CHECK(!world.physics().ray_cast_all(origin, {0, 0, 1}, distance).empty());
        CHECK(world.damage_sphere(id, center, radius).value_or(0) > 0);
        CHECK(!world.raycast(origin, {0, 0, 1}, distance));
        CHECK(world.physics().ray_cast_all(origin, {0, 0, 1}, distance).empty());
    }
}

class RejectSecondBodyCreation final : public IRigidBodyWorld {
public:
    explicit RejectSecondBodyCreation(bool dynamic, bool rejectFragments = false)
        : dynamic_(dynamic), rejectFragments_(rejectFragments) {}
    RigidBodyHandle create_body(const RigidBodyCreateDesc& desc) override {
        if (rejectFragments_) return kInvalidRigidBodyHandle;
        if (dynamic_ && ++attempts_ == 2U) return kInvalidRigidBodyHandle;
        return backend_.create_body(desc);
    }
    RigidBodyHandle create_static_body(const StaticRigidBodyCreateDesc& desc) override {
        if (!dynamic_ && ++attempts_ == 2U) return kInvalidRigidBodyHandle;
        return backend_.create_static_body(desc);
    }
    bool destroy_body(RigidBodyHandle h) override { return backend_.destroy_body(h); }
    std::optional<RigidBodyState> state(RigidBodyHandle h) const override { return backend_.state(h); }
    bool set_state(RigidBodyHandle h, const RigidBodyState& v) override { return backend_.set_state(h, v); }
    bool apply_impulse(RigidBodyHandle h, Float3 v) override { return backend_.apply_impulse(h, v); }
    bool apply_force(RigidBodyHandle h, Float3 v) override { return backend_.apply_force(h, v); }
    std::vector<RigidBodyQueryHit> ray_cast_all(
        Float3 origin, Float3 direction, float maximumDistance,
        const RigidBodyQueryFilter& filter = {}) const override {
        return backend_.ray_cast_all(origin, direction, maximumDistance, filter);
    }
    void step(float dt) override { backend_.step(dt); }
    [[nodiscard]] std::size_t body_count() const noexcept { return backend_.body_count(); }
private:
    bool dynamic_{};
    bool rejectFragments_{};
    std::size_t attempts_{};
    ReferenceRigidBodyWorld backend_;
};

void test_failed_single_piece_collision_rebuild_rolls_back() {
    for (const bool dynamic : {false, true}) {
        auto physics = std::make_unique<RejectSecondBodyCreation>(dynamic);
        auto* backend = physics.get();
        GameWorld world(std::move(physics));
        GameObjectDesc desc;
        desc.name = "Rollback on rejected replacement";
        desc.dynamic = dynamic;
        desc.voxelSizeMeters = 1.0F;
        desc.voxels = make_solid_cube(dynamic ? 7801 : 7802, 4, 1);
        const GameObjectId id = world.create_object(std::move(desc));
        CHECK(id != kInvalidGameObjectId);
        if (id == kInvalidGameObjectId) continue;
        std::size_t eventCount = 0U;
        world.on_damage([&](const GameDamageEvent&) { ++eventCount; });
        const auto oldCount = world.voxel_count(id);
        const Float3 ray{1.5F, 1.5F, -2.0F};
        CHECK(world.raycast(ray, {0, 0, 1}, 6.0F).has_value());
        CHECK(!world.physics().ray_cast_all(ray, {0, 0, 1}, 6.0F).empty());
        CHECK(!world.damage_sphere(id, {1.5F, 1.5F, 1.5F}, 0.6F).has_value());
        CHECK(world.voxel_count(id) == oldCount);
        CHECK(backend->body_count() == 1U);
        CHECK(world.raycast(ray, {0, 0, 1}, 6.0F).has_value());
        CHECK(!world.physics().ray_cast_all(ray, {0, 0, 1}, 6.0F).empty());
        CHECK(eventCount == 0U);
    }
}

void test_failed_split_body_creation_is_atomic() {
    for (const bool failFragment : {true, false}) {
        // A static dumbbell: failure either in its dynamic child body or in
        // its new static primary body must leave the original world intact.
        auto physics = std::make_unique<RejectSecondBodyCreation>(false,failFragment);
        auto* backend = physics.get();
        GameWorld world(std::move(physics));
        auto voxels = std::make_unique<VoxelObject>(7911U);
        for (int x = 0; x < 3; ++x)
            for (int y = 0; y < 2; ++y)
                for (int z = 0; z < 2; ++z)
                    (void)voxels->set_voxel({x,y,z},1);
        (void)voxels->set_voxel({3,0,0},1);
        for (int x = 4; x < 7; ++x)
            for (int y = 0; y < 2; ++y)
                for (int z = 0; z < 2; ++z)
                    (void)voxels->set_voxel({x,y,z},1);
        GameObjectDesc desc;
        desc.name = "Transactional split";
        desc.dynamic = false;
        desc.voxelSizeMeters = 1.0F;
        desc.voxels = std::move(voxels);
        const GameObjectId id = world.create_object(std::move(desc));
        CHECK(id != kInvalidGameObjectId);
        if (id == kInvalidGameObjectId) continue;
        std::size_t spawned = 0, damaged = 0;
        world.on_damage([&](const GameDamageEvent&) { ++damaged; });
        const auto originalCount = world.voxel_count(id);
        const auto originalHash = world.voxel_brick_snapshot(id,{0,0,0});
        const Float3 leftRay{0.5F,0.5F,-3.0F}, rightRay{5.5F,0.5F,-3.0F};
        CHECK(!world.physics().ray_cast_all(leftRay,{0,0,1},10).empty());
        CHECK(!world.physics().ray_cast_all(rightRay,{0,0,1},10).empty());
        const auto failed = world.damage_sphere(id,{3.5F,0.5F,0.5F},0.6F);
        CHECK(!failed.has_value());
        CHECK(world.object_count() == 1U);
        CHECK(world.voxel_count(id) == originalCount);
        CHECK(backend->body_count() == 1U);
        CHECK(world.raycast(leftRay,{0,0,1},10).has_value());
        CHECK(world.raycast(rightRay,{0,0,1},10).has_value());
        CHECK(!world.physics().ray_cast_all(leftRay,{0,0,1},10).empty());
        CHECK(!world.physics().ray_cast_all(rightRay,{0,0,1},10).empty());
        const auto restored = world.voxel_brick_snapshot(id,{0,0,0});
        CHECK(originalHash && restored && originalHash->contentHash == restored->contentHash);
        CHECK(spawned == 0U && damaged == 0U);
    }
}

void test_repaired_moving_collision_preserves_velocity_field() {
    // An off-centre authoritative brick edit changes COM while the object is rotating.
    // Physical velocity at each unchanged world-space point must remain continuous.
    auto physics = std::make_unique<ReferenceRigidBodyWorld>();
    physics->set_gravity({0, 0, 0});
    GameWorld world(std::move(physics));
    GameObjectDesc desc;
    desc.name = "Rotating repair";
    desc.voxelSizeMeters = 0.5F;
    desc.voxelScale = {1.5F, 0.75F, 1.0F};
    desc.dynamic = true;
    desc.transform = make_rigid_transform({3.0F, 0.0F, 2.0F}, {});
    desc.voxels = make_solid_cube(780, 4, 1);
    const GameObjectId id = world.create_object(std::move(desc));
    CHECK(id != kInvalidGameObjectId);
    if (id == kInvalidGameObjectId) return;

    const Float3 rayOrigin{4.7F, 0.3F, 0.0F};
    const auto initialHits = world.physics().ray_cast_all(rayOrigin, {0, 0, 1}, 6.0F);
    CHECK(!initialHits.empty());
    if (initialHits.empty()) return;
    const RigidBodyHandle oldHandle = initialHits.front().body;
    auto oldState = world.physics().state(oldHandle);
    CHECK(oldState.has_value());
    if (!oldState) return;
    oldState->linearVelocity = {1.0F, -2.0F, 0.5F};
    oldState->angularVelocity = {0.0F, 0.0F, 3.0F};
    CHECK(world.physics().set_state(oldHandle, *oldState));
    const auto originalPosition = world.position(id);

    auto edit = world.voxel_brick_snapshot(id, {0, 0, 0});
    CHECK(edit.has_value());
    if (!edit) return;
    for (int y = 0; y < 4; ++y)
        for (int z = 0; z < 4; ++z)
            edit->materials[voxel_index_unchecked({0, y, z})] = kAirMaterial;
    ++edit->revision;
    edit->contentHash = VoxelObject::brick_content_hash(edit->materials);

    std::string error;
    CHECK(world.replace_voxel_brick(id, *edit, &error));
    CHECK(!world.physics().state(oldHandle).has_value());
    CHECK(world.position(id).has_value());
    if (originalPosition && world.position(id))
        CHECK(length(subtract(*world.position(id), *originalPosition)) < 1.0e-5F);

    // Compare independent physics and voxel raycasts on the removed and retained strips.
    const Float3 removedRay{3.2F, 0.3F, 0.0F};
    CHECK(!world.raycast(removedRay, {0, 0, 1}, 6.0F));
    CHECK(world.physics().ray_cast_all(removedRay, {0, 0, 1}, 6.0F).empty());
    CHECK(world.raycast(rayOrigin, {0, 0, 1}, 6.0F).has_value());
    const auto newHits = world.physics().ray_cast_all(rayOrigin, {0, 0, 1}, 6.0F);
    CHECK(!newHits.empty());
    if (newHits.empty()) return;
    const auto newState = world.physics().state(newHits.front().body);
    CHECK(newState.has_value());
    if (!newState) return;

    const Float3 expectedVelocity = inherited_child_center_of_mass_velocity(
        oldState->linearVelocity, oldState->angularVelocity,
        oldState->currentTransform.position, newState->currentTransform.position);
    CHECK(length(subtract(newState->linearVelocity, expectedVelocity)) < 1.0e-5F);
    CHECK(length(subtract(newState->angularVelocity, oldState->angularVelocity)) < 1.0e-5F);
    // Confirm the test is sensitive to the old 'copy linear velocity' bug.
    CHECK(length(subtract(expectedVelocity, oldState->linearVelocity)) > 0.1F);
}

void test_repeated_same_brick_cuts_update_physics_collision() {
    // A second cut inside an already modified brick must not leave a welded,
    // invisible collider. Exercise static and dynamic bodies via the same query API.
    for (const bool dynamic : {false, true}) {
        auto physics = std::make_unique<ReferenceRigidBodyWorld>();
        physics->set_gravity({0, 0, 0});
        GameWorld world(std::move(physics));
        GameObjectDesc desc;
        desc.name = "Two independent cuts";
        desc.dynamic = dynamic;
        desc.voxelSizeMeters = 1.0F;
        desc.voxels = std::make_unique<VoxelObject>(781);
        for (int x = 0; x < 8; ++x)
            for (int y = 0; y < 8; ++y)
                (void)desc.voxels->set_voxel({x, y, 0}, 1);
        const GameObjectId id = world.create_object(std::move(desc));
        CHECK(id != kInvalidGameObjectId);
        if (id == kInvalidGameObjectId) continue;

        const auto cast = [&](float x, float y) {
            const Float3 ray{x, y, -2.0F};
            const bool voxelsHit = world.raycast(ray, {0, 0, 1}, 5.0F).has_value();
            const bool physicsHit = !world.physics().ray_cast_all(ray, {0, 0, 1}, 5.0F).empty();
            CHECK(voxelsHit == physicsHit);
            return physicsHit;
        };
        CHECK(cast(2.5F, 2.5F));
        CHECK(cast(5.5F, 5.5F));
        CHECK(world.damage_sphere(id, {2.5F, 2.5F, 0.5F}, 0.8F).value_or(0) > 0);
        CHECK(!cast(2.5F, 2.5F));
        CHECK(cast(5.5F, 5.5F));
        CHECK(world.damage_sphere(id, {5.5F, 5.5F, 0.5F}, 0.8F).value_or(0) > 0);
        CHECK(!cast(2.5F, 2.5F));
        CHECK(!cast(5.5F, 5.5F));
        CHECK(cast(0.5F, 0.5F)); // unaffected island still collides
        // All 64 columns are compared with an independent occupancy oracle.
        // This catches stale physics boxes elsewhere in the same edited brick.
        for (int x = 0; x < 8; ++x)
            for (int y = 0; y < 8; ++y) {
                const bool occupied = !(x == 2 && y == 2) && !(x == 5 && y == 5);
                CHECK(cast(static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F) == occupied);
            }
    }
}

void test_fragment_cap_keeps_smallest_attached() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    auto voxels = make_solid_cube(101, 4, 1);
    for (int i = 1; i <= 33; ++i) {
        voxels->set_voxel({i * 16, 0, 0}, 1);
        if (i != 33) voxels->set_voxel({i * 16 + 1, 0, 0}, 1);
    }
    GameObjectDesc desc;
    desc.name = "Many loose pieces";
    desc.dynamic = false;
    desc.voxelSizeMeters = 1.0F;
    desc.voxels = std::move(voxels);
    const GameObjectId id = world.create_object(std::move(desc));
    CHECK(id != kInvalidGameObjectId);
    std::size_t fragments = 0;
    world.on_damage([&](const GameDamageEvent& event) { fragments = event.newFragmentIds.size(); });
    CHECK(world.damage_sphere(id, {1.5F, 1.5F, 1.5F}, 0.6F).value_or(0) == 1);
    CHECK(fragments == 32);
    CHECK(world.voxel_count(id).value_or(0) == 64);
    const auto smallest = world.raycast({528.5F, 0.5F, -5}, {0, 0, 1}, 10.0F);
    CHECK(smallest && smallest->objectId == id);
}

[[nodiscard]] GameObjectId add_voxel_object(GameWorld& world, std::unique_ptr<VoxelObject> voxels, bool dynamic, const char* name) {
    GameObjectDesc desc;
    desc.name = name;
    desc.dynamic = dynamic;
    desc.voxelSizeMeters = 1.0F;
    desc.voxels = std::move(voxels);
    return world.create_object(std::move(desc));
}

[[nodiscard]] std::unique_ptr<VoxelObject> make_slab(std::uint64_t id, int sx, int sy, int sz) {
    auto voxels = std::make_unique<VoxelObject>(id);
    for (int x = 0; x < sx; ++x)
        for (int y = 0; y < sy; ++y)
            for (int z = 0; z < sz; ++z) voxels->set_voxel({x, y, z}, 1);
    return voxels;
}

void run_destruction_queue(GameWorld& world, int maximumTicks, int* ticks = nullptr) {
    int count = 0;
    while (world.pending_destruction_count() && count < maximumTicks) {
        world.tick(1.0F / 60.0F);
        ++count;
    }
    if (ticks) *ticks = count;
}

void test_splitting_debris_at_the_cap_keeps_the_piece_being_split() {
    // Chain: cube A (x0..1) - bar (x2..3) - cube B (x4..5) - link (x6..7) - connector
    // (x8..9) - static block (x10..17). Hit 1 cuts the connector, so A..link becomes one
    // debris fragment F and the cap of 1 is full. Hit 2 cuts F's bar. F needs a debris slot
    // for cube A, and the only debris is F itself: retiring it destroyed the object being
    // split while fragment_after_damage was still using it.
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    world.set_debris_limit(1);
    auto voxels = std::make_unique<VoxelObject>(103);
    for (int x = 10; x < 18; ++x)
        for (int y = 0; y < 4; ++y)
            for (int z = 0; z < 4; ++z) voxels->set_voxel({x, y, z}, 1);
    for (int x = 0; x < 10; ++x) voxels->set_voxel({x, 0, 0}, 1);
    for (const int x0 : {0, 4})
        for (int x = x0; x < x0 + 2; ++x)
            for (int y = 0; y < 2; ++y)
                for (int z = 0; z < 2; ++z) voxels->set_voxel({x, y, z}, 1);
    const GameObjectId id = add_voxel_object(world, std::move(voxels), false, "Chain");
    CHECK(id != kInvalidGameObjectId);
    std::vector<GameObjectId> fragments;
    world.on_damage([&](const GameDamageEvent& event) { fragments = event.newFragmentIds; });
    CHECK(world.damage_sphere(id, {9.0F, 0.5F, 0.5F}, 0.9F).value_or(0) == 2);
    CHECK(fragments.size() == 1);
    if (fragments.size() != 1) return;
    const GameObjectId piece = fragments.front();
    CHECK(world.voxel_count(piece).value_or(0) == 20);
    CHECK(world.damage_sphere(piece, {3.0F, 0.5F, 0.5F}, 0.9F).value_or(0) == 2);
    CHECK(world.has_object(piece));
    CHECK(fragments.empty());                            // no slot for cube A: it is dropped
    CHECK(world.voxel_count(piece).value_or(0) == 10);  // cube B and the link remain
    CHECK(world.debris_count() == 1);
}

void test_queued_damage_on_a_large_wall_commits() {
    // 128x128x8 is 256 bricks. Unmerged per-brick collision boxes exceeded the 256-box
    // admission limit, so every queued hit on a wall this size was rejected.
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    const GameObjectId id = add_voxel_object(world, make_slab(104, 128, 128, 8), false, "Wall");
    CHECK(id != kInvalidGameObjectId);
    int events = 0;
    world.on_damage([&](const GameDamageEvent&) { ++events; });
    CHECK(world.queue_damage_sphere(id, {64.0F, 64.0F, 4.0F}, 4.5F).has_value());
    run_destruction_queue(world, 2000);
    CHECK(world.rejected_destruction_requests() == 0);
    CHECK(events == 1);
    CHECK(!world.raycast({64.0F, 64.0F, -5.0F}, {0, 0, 1}, 20.0F));
    CHECK(world.physics().ray_cast_all({64.0F, 64.0F, -5.0F}, {0, 0, 1}, 20.0F).empty());
    CHECK(!world.physics().ray_cast_all({8.0F, 8.0F, -5.0F}, {0, 0, 1}, 20.0F).empty());
}

void test_queued_damage_shares_the_tick_budget() {
    // Twelve small objects hit in the same tick. Each request needs far less than the
    // per-tick budget, so all twelve should finish in one tick rather than one per tick.
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    std::vector<GameObjectId> ids;
    for (int i = 0; i < 12; ++i) {
        GameObjectDesc desc;
        desc.name = "Crate";
        desc.dynamic = false;
        desc.voxelSizeMeters = 1.0F;
        desc.voxels = make_slab(200 + static_cast<std::uint64_t>(i), 4, 4, 4);
        desc.transform = make_rigid_transform({static_cast<float>(i) * 10.0F, 0.0F, 0.0F}, {});
        ids.push_back(world.create_object(std::move(desc)));
    }
    int events = 0;
    world.on_damage([&](const GameDamageEvent&) { ++events; });
    for (int i = 0; i < 12; ++i)
        CHECK(world.queue_damage_sphere(ids[static_cast<std::size_t>(i)], {static_cast<float>(i) * 10.0F, 0.0F, 0.0F}, 1.2F).has_value());
    int ticks = 0;
    run_destruction_queue(world, 100, &ticks);
    CHECK(events == 12);
    CHECK(ticks == 1);
    CHECK(world.rejected_destruction_requests() == 0);
}

void test_queued_damage_retires_old_debris() {
    // At the debris cap, a queued split used to be rejected outright, while damage_sphere
    // retires the oldest debris. Both now retire.
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    world.set_debris_limit(1);
    auto voxels = std::make_unique<VoxelObject>(105);
    for (int x = 0; x < 24; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z) voxels->set_voxel({x, y, z}, 1);
    const GameObjectId id = add_voxel_object(world, std::move(voxels), false, "Beam");
    std::vector<GameObjectId> fragments;
    world.on_damage([&](const GameDamageEvent& event) { fragments = event.newFragmentIds; });
    CHECK(world.damage_sphere(id, {20.0F, 1.0F, 1.0F}, 1.6F).value_or(0) > 0);   // frees x 21..23
    CHECK(fragments.size() == 1);
    const GameObjectId first = fragments.empty() ? kInvalidGameObjectId : fragments.front();
    CHECK(world.debris_count() == 1);
    CHECK(world.queue_damage_sphere(id, {4.0F, 1.0F, 1.0F}, 1.6F).has_value());   // frees x 0..2
    run_destruction_queue(world, 100);
    CHECK(world.rejected_destruction_requests() == 0);
    CHECK(fragments.size() == 1);
    CHECK(!world.has_object(first));
    CHECK(world.debris_count() == 1);
}

void test_two_fragments_sharing_a_brick() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    auto voxels = std::make_unique<VoxelObject>(770);
    for (int x = 9; x < 24; ++x)
        for (int y = 0; y < 4; ++y)
            for (int z = 0; z < 4; ++z) voxels->set_voxel({x, y, z}, 1);
    for (int x = 0; x < 7; ++x) {
        voxels->set_voxel({x, 0, 0}, 1);
        voxels->set_voxel({x, 2, 0}, 1);
    }
    for (int x = 7; x < 9; ++x)
        for (int y = 0; y < 3; ++y) voxels->set_voxel({x, y, 0}, 1);
    GameObjectDesc desc;
    desc.name = "Two prongs";
    desc.voxelSizeMeters = 1.0F;
    desc.dynamic = false;
    desc.voxels = std::move(voxels);
    const GameObjectId id = world.create_object(std::move(desc));
    CHECK(id != kInvalidGameObjectId);
    std::vector<GameObjectId> fragments;
    world.on_damage([&](const GameDamageEvent& event) { fragments = event.newFragmentIds; });
    CHECK(world.damage_sphere(id, {8.0F, 1.5F, 0.5F}, 1.2F).value_or(0) > 0);
    CHECK(fragments.size() == 2);
    const auto secondProng = world.raycast({0.5F, 2.5F, -5}, {0, 0, 1}, 10.0F);
    CHECK(secondProng && secondProng->objectId != id);
}

static void test_ground_relief() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    CookedVoxelAsset slab;
    slab.voxelSizeMeters=0.1F;
    slab.materials.resize(2);
    slab.materials[1].name="Soil";
    for (int z=-5;z<=5;++z) for (int x=-5;x<=5;++x)
        slab.object.set_voxel({x,x==0 && z==0 ? -1 : 0,z},1);
    CHECK(world.spawn_cooked_asset(std::move(slab),"Hollow",make_rigid_transform({},{}),false)!=kInvalidGameObjectId);
    GroundGpuMirror mirror;
    world.ground_area({0,0.1F,0},0.5F,0.4F,0.1F);
    world.ground_mirror(mirror);
    int deposits=0;
    for (const auto& cell : mirror.cells) if ((cell[2]>>19U)&31U) ++deposits;
    CHECK(deposits==1); // one hollow, no material or owner boundary
}

static void test_ground_edges_and_tread() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    CookedVoxelAsset slab;
    slab.voxelSizeMeters=0.1F;
    slab.materials.resize(3);
    slab.materials[1].name="Soil";
    slab.materials[2].name="Sand";
    for (int z=-15;z<15;++z) for (int x=-15;x<15;++x)
        slab.object.set_voxel({x,0,z},x*x+z*z<36 ? 2 : 1);
    const auto id=world.spawn_cooked_asset(std::move(slab),"Ring",make_rigid_transform({},{}),false);
    CHECK(id!=kInvalidGameObjectId);
    world.ground_area({0,0.1F,0},1.5F,0.4F,0.1F);
    GroundGpuMirror mirror;
    world.ground_mirror(mirror);
    CHECK(mirror.cells.size()==900);
    std::size_t join=0, fade=0;
    for (const auto& cell : mirror.cells) {
        const auto weight=(cell[2]>>19U)&31U;
        if (weight==31) ++join;
        if (weight>0 && weight<31) ++fade;
    }
    CHECK(join>=40 && join<100 && fade>join);
    world.ground_tire({0,0.1F,-1},{0,0.1F,1},0.24F,420);
    world.ground_mirror(mirror);
    CHECK(!mirror.tiles.empty() && mirror.tiles.size()%8==0);
    int imprinted=0;
    for (int i=-70;i<70;++i)
        if (world.ground_at({0.04F,0.1F,i*0.0125F}).sinkMeters>0) ++imprinted;
    CHECK(imprinted>45 && imprinted<135);
    world.ground_drag({.85F,.1F,-1},{.85F,.1F,1},.16F,420);
    for(int i=-20;i<=20;++i) CHECK(world.ground_at({.85F,.1F,i*.04F}).sinkMeters>0);
    CHECK(world.ground_sounds().empty());
}

static void test_stacked_ground_contacts() {
    for(bool zUp:{false,true}) {
        GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
        CookedPolygonAsset mesh;
        mesh.materials.resize(2);
        mesh.materials[0].name="Sand";
        mesh.materials[1].name="Metal";
        mesh.materialBindings.resize(2);
        const auto point=[&](float u,float h,float v){return zUp ? Float3{u,v,h} : Float3{u,h,v};};
        mesh.bounds={point(-1,0,-1),point(1,1,1)};
        for(unsigned level=0;level<2;++level) {
            const auto base=level*4;
            for(auto p:{point(-1,float(level),-1),point(-1,float(level),1),
                        point(1,float(level),1),point(1,float(level),-1)})
                mesh.vertices.push_back({p,point(0,1,0)});
            mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
            mesh.submeshes.push_back({"deck",level*6,6,level});
        }
        const auto id=world.spawn_cooked_polygon_asset(std::move(mesh),"Decks",make_rigid_transform({},{}),false);
        CHECK(id!=kInvalidGameObjectId);
        GroundStep step;
        step.supportObject=id;
        step.down=point(0,-1,0);
        step.heading=point(1,0,0);
        step.worldPosition=point(.14F,.02F,.05F);
        const auto lower=world.ground_step(step,.45F);
        CHECK(lower.hit && lower.step.kind==StepKind::Sand);
        step.worldPosition=point(.14F,1.02F,.05F);
        const auto upper=world.ground_step(step,.45F);
        CHECK(upper.hit && upper.step.kind==StepKind::Metal);
        CHECK(!(upper.cell.voxel==lower.cell.voxel));
    }
}

static void test_ground_contacts() {
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    CookedVoxelAsset slab;
    slab.voxelSizeMeters = 0.1F;
    slab.materials.resize(2);
    slab.materials[0].name = "Air";
    slab.materials[1].name = "Garden soil";
    for (int z = -6; z <= 6; ++z)
        for (int x = -6; x <= 6; ++x)
            slab.object.set_voxel({x, 0, z}, 1);
    const auto id = world.spawn_cooked_asset(std::move(slab), "Soil", make_rigid_transform({2,0,3}, {}), false);
    CHECK(id != kInvalidGameObjectId);
    GroundStep step;
    step.worldPosition = {1.95F, 0.1F, 3.05F};
    const auto hit = world.ground_step(step);
    CHECK(hit.hit && hit.cell.objectId == id && hit.cell.voxel.x == -1 && hit.cell.face == 2);
    CHECK(hit.step.kind == StepKind::Soil && hit.traffic > 0 && hit.sinkMeters > 0);
    CHECK(world.ground_sounds().size() == 1);
    world.ground_weather({0, 255, 0, 8, 0});
    for (int i = 0; i < 120; ++i) world.tick(1.0F / 60);
    CHECK(world.ground_at(step.worldPosition).film > 0);
    CHECK(world.ground_at({2.45F,0.1F,3.45F}).film > 0);
    GroundGpuMirror mirror;
    world.ground_mirror(mirror);
    CHECK(!mirror.cells.empty() && !mirror.tiles.empty());
    CHECK(world.destroy_object(id));
    world.ground_mirror(mirror);
    CHECK(mirror.cells.empty() && !world.ground_at(step.worldPosition).hit);
}

int main() {
    test_ground_relief();
    test_ground_edges_and_tread();
    test_stacked_ground_contacts();
    test_ground_contacts();
    test_marker_objects();
    test_static_object_is_immovable();
    test_dynamic_object_impulse_moves_it();
    test_damage_and_auto_destroy();
    test_fragmentation_on_disconnecting_damage();
    test_debris_limit_recycles_oldest();
    test_fragmentation_of_moved_dynamic_object();
    test_carved_holes_rebuild_collision();
    test_repaired_moving_collision_preserves_velocity_field();
    test_failed_single_piece_collision_rebuild_rolls_back();
    test_failed_split_body_creation_is_atomic();
    test_repeated_same_brick_cuts_update_physics_collision();
    test_fragment_cap_keeps_smallest_attached();
    test_splitting_debris_at_the_cap_keeps_the_piece_being_split();
    test_queued_damage_on_a_large_wall_commits();
    test_queued_damage_shares_the_tick_budget();
    test_queued_damage_retires_old_debris();
    test_two_fragments_sharing_a_brick();
    test_spawn_asset_uses_real_per_material_density();
    test_raycast_unit_correctness();
    test_timers();
    test_on_tick_listener();
    test_lifecycle_memberships_and_deterministic_pooling();

    if (failures == 0) {
        std::cout << "dve_game_world_tests: PASS\n";
        return 0;
    }
    std::cerr << "dve_game_world_tests: " << failures << " FAILURE(S)\n";
    return 1;
}
