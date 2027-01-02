#include "dve/world_tick_schedule.hpp"
#include "dve/voxel_axis_physics.hpp"
#include "dve/resumable_destruction.hpp"
#include "dve/simulation_clock.hpp"
#include "dve/game_world.hpp"
#include "dve/collision_hull.hpp"
#include "dve/collision_convex_set.hpp"
#include "dve/animation.hpp"
#include "dve/rigged_model.hpp"
#include "dve/animation_controller.hpp"
#include "dve/control_rig.hpp"
#include "dve/ragdoll_runtime.hpp"
#include "dve/gameplay_runtime.hpp"
#include "dve/camera_runtime.hpp"
#include "dve/game_ui.hpp"

#include <chrono>
#include <utility>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <type_traits>
#include <variant>

#include "dve/collision_proxy.hpp"
#include "dve/connectivity.hpp"
#include "dve/dvox.hpp"
#include "dve/polygon_collision.hpp"
#include "dve/polygon_bvh.hpp"
#include "dve/fragment.hpp"
#include "dve/query.hpp"
#include "dve/master_material.hpp"

namespace dve {
namespace {

// Every occupied voxel is treated as the same density regardless of its stored material id
// (see GameObjectDesc's comment on why). Setting every possible material id to the same
// number of density units achieves that uniformly and keeps the existing mass/inertia math
// (compute_fragment_mass_properties etc.) completely unmodified.
[[nodiscard]] MaterialMassTable build_uniform_material_table(double densityKilogramsPerCubicMeter) {
    MaterialMassTable table;
    if (!(densityKilogramsPerCubicMeter > 0.0)) return table;
    for (int material = 0; material <= 255; ++material) {
        table.set_density_units(static_cast<MaterialId>(material), kMaximumMaterialDensityUnits);
    }
    return table;
}

// Mirrors src/runtime_scene.cpp's own make_material_mass_table() exactly (material index 0
// is Air/empty and is skipped, matching that convention): builds a table with each material's
// *real* density, for a cooked asset spawned via GameWorld::spawn_asset, rather than the
// single uniform density spawn_box/spawn_box3 use.
[[nodiscard]] MaterialMassTable build_material_mass_table_from_definitions(
    const std::vector<VoxelMaterialDefinition>& materials, double* outDensityQuantum) {
    double maximumDensity = 0.0;
    for (const VoxelMaterialDefinition& material : materials) {
        maximumDensity = (std::max)(maximumDensity, static_cast<double>(material.densityKilogramsPerCubicMeter));
    }
    MaterialMassTable table;
    if (!(maximumDensity > 0.0) || !std::isfinite(maximumDensity)) {
        if (outDensityQuantum) *outDensityQuantum = 0.0;
        return table;
    }
    const double quantum = maximumDensity / static_cast<double>(kMaximumMaterialDensityUnits);
    if (outDensityQuantum) *outDensityQuantum = quantum;
    const std::size_t count = std::min<std::size_t>(materials.size(), 256U);
    for (std::size_t i = 1; i < count; ++i) {
        const double density = static_cast<double>(materials[i].densityKilogramsPerCubicMeter);
        if (!(density > 0.0)) continue;
        const long rounded = std::lround(density / quantum);
        const auto units = static_cast<std::uint16_t>(std::clamp<long>(rounded, 1L, static_cast<long>(kMaximumMaterialDensityUnits)));
        table.set_density_units(static_cast<MaterialId>(i), units);
    }
    return table;
}

[[nodiscard]] SolverBox voxel_box_to_solver_box(const VoxelBox& box, float voxelSizeMeters, Float3 axes = {1,1,1}) noexcept {
    const Float3 minimum{
        static_cast<float>(box.min.x) * voxelSizeMeters,
        static_cast<float>(box.min.y) * voxelSizeMeters,
        static_cast<float>(box.min.z) * voxelSizeMeters};
    const Float3 maximum{
        static_cast<float>(box.maxExclusive.x) * voxelSizeMeters,
        static_cast<float>(box.maxExclusive.y) * voxelSizeMeters,
        static_cast<float>(box.maxExclusive.z) * voxelSizeMeters};
    return {multiply_components(multiply(add(minimum, maximum), 0.5F),axes),
        multiply_components(multiply(subtract(maximum, minimum), 0.5F),axes)};
}


[[nodiscard]] double polygon_density(const CookedPolygonAsset& asset) noexcept {
    double weighted = 0.0;
    double weight = 0.0;
    for (const PolygonSubmesh& submesh : asset.submeshes) {
        if (submesh.materialIndex >= asset.materials.size()) continue;
        const double density = asset.materials[submesh.materialIndex].densityKilogramsPerCubicMeter;
        if (!(density > 0.0) || !std::isfinite(density)) continue;
        const double triangles = static_cast<double>(submesh.indexCount / 3U);
        weighted += density * triangles;
        weight += triangles;
    }
    return weight > 0.0 ? weighted / weight : 1000.0;
}


[[nodiscard]] Float3 cross_product(Float3 a, Float3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] Capsule move_capsule(Capsule capsule, Float3 displacement) noexcept {
    capsule.pointA = add(capsule.pointA, displacement);
    capsule.pointB = add(capsule.pointB, displacement);
    return capsule;
}

#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
struct DeformableRayHit { float distance{}; Float3 normal{}; };

std::optional<DeformableRayHit> ray_triangle_deformable(
    Float3 origin, Float3 direction, Float3 a, Float3 b, Float3 c, float maximumDistance) noexcept {
    const Float3 edgeA = subtract(b, a);
    const Float3 edgeB = subtract(c, a);
    const Float3 p = cross_product(direction, edgeB);
    const float determinant = dot(edgeA, p);
    if (std::abs(determinant) < 1.0e-8F) return std::nullopt;
    const float inverse = 1.0F / determinant;
    const Float3 offset = subtract(origin, a);
    const float u = dot(offset, p) * inverse;
    if (u < 0.0F || u > 1.0F) return std::nullopt;
    const Float3 q = cross_product(offset, edgeA);
    const float v = dot(direction, q) * inverse;
    if (v < 0.0F || u + v > 1.0F) return std::nullopt;
    const float distance = dot(edgeB, q) * inverse;
    if (distance < 0.0F || distance > maximumDistance) return std::nullopt;
    Float3 normal = normalize(cross_product(edgeA, edgeB));
    if (dot(normal, direction) > 0.0F) normal = multiply(normal, -1.0F);
    return DeformableRayHit{distance, normal};
}

std::optional<DeformableRayHit> ray_sphere_deformable(
    Float3 origin, Float3 direction, Float3 center, float radius, float maximumDistance) noexcept {
    const Float3 offset = subtract(origin, center);
    const float b = dot(offset, direction);
    const float c = dot(offset, offset) - radius * radius;
    const float discriminant = b * b - c;
    if (discriminant < 0.0F) return std::nullopt;
    float distance = -b - std::sqrt(discriminant);
    if (distance < 0.0F) distance = -b + std::sqrt(discriminant);
    if (distance < 0.0F || distance > maximumDistance) return std::nullopt;
    const Float3 position = add(origin, multiply(direction, distance));
    return DeformableRayHit{distance, normalize(subtract(position, center))};
}
#endif

[[nodiscard]] Capsule inverse_transform_capsule_exact(
    const RigidTransform& transform, const Capsule& worldCapsule) noexcept {
    return {inverse_transform_point(transform, worldCapsule.pointA),
            inverse_transform_point(transform, worldCapsule.pointB), worldCapsule.radius};
}

[[nodiscard]] std::optional<PolygonCapsuleContact> polygon_capsule_contact_world(
    const PolygonBvh& bvh, const RigidTransform& transform,
    const Capsule& worldCapsule) noexcept {
    auto contact = bvh.capsule_overlap(inverse_transform_capsule_exact(transform, worldCapsule));
    if (!contact) return std::nullopt;
    contact->capsulePoint = transform_point(transform, contact->capsulePoint);
    contact->polygonPoint = transform_point(transform, contact->polygonPoint);
    contact->normal = normalize(transform_vector(transform, contact->normal));
    return contact;
}

[[nodiscard]] bool polygon_capsule_overlap(
    const PolygonBvh& bvh, const RigidTransform& transform,
    const Capsule& capsule) noexcept {
    return polygon_capsule_contact_world(bvh, transform, capsule).has_value();
}

[[nodiscard]] std::optional<CapsuleSweepHit> sweep_polygon_capsule(
    const PolygonBvh& bvh, const RigidTransform& transform, const Capsule& capsule,
    Float3 displacement) noexcept {
    const Capsule localCapsule = inverse_transform_capsule_exact(transform, capsule);
    const Float3 localDisplacement = inverse_transform_vector(transform, displacement);
    const auto hit = bvh.sweep_capsule(localCapsule, localDisplacement);
    if (!hit) return std::nullopt;
    return CapsuleSweepHit{
        hit->time,
        transform_point(transform, hit->polygonPoint),
        normalize(transform_vector(transform, hit->normal)),
        {},
        static_cast<MaterialId>(std::min<std::uint32_t>(hit->materialIndex, 255U))};
}

[[nodiscard]] Float3 attachment_cross(Float3 a, Float3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

RigidTransform compose_game_attachment(
    const RigidTransform& parentWorld, const GameObjectAttachment& attachment) noexcept {
    RigidTransform result = attachment.localTransform;
    if (attachment.inheritPosition) {
        result.position = add(parentWorld.position,
            attachment.inheritRotation
                ? rotate(parentWorld.rotation, attachment.localTransform.position)
                : attachment.localTransform.position);
    }
    if (attachment.inheritRotation)
        result.rotation = normalize(multiply(parentWorld.rotation, attachment.localTransform.rotation));
    else
        result.rotation = normalize(attachment.localTransform.rotation);
    return result;
}

RigidTransform game_attachment_local_from_world(
    const RigidTransform& parentWorld, const RigidTransform& childWorld,
    bool inheritPosition, bool inheritRotation) noexcept {
    RigidTransform local = childWorld;
    if (inheritPosition) {
        const Float3 delta = subtract(childWorld.position, parentWorld.position);
        local.position = inheritRotation
            ? rotate(conjugate(normalize(parentWorld.rotation)), delta)
            : delta;
    }
    if (inheritRotation)
        local.rotation = normalize(multiply(conjugate(normalize(parentWorld.rotation)), childWorld.rotation));
    else
        local.rotation = normalize(childWorld.rotation);
    return local;
}

std::unique_ptr<VoxelObject> clone_game_voxels(const VoxelObject* source) {
    if (!source) return {};
    auto copy = std::make_unique<VoxelObject>(source->id());
    copy->reserve_bricks(source->brick_count());
    for (const auto& [key, brick] : source->bricks()) {
        brick.occupancy().for_each_set([&](std::uint16_t index) {
            copy->set_voxel(global_from_local(key, local_from_index_unchecked(index)), brick.material(index));
        });
    }
    return copy;
}

constexpr std::size_t kMaxFragmentsPerDamageCall = 32U;
constexpr std::size_t kMaxPendingDestruction = 64U;

// Safety cap for GameWorld::damage_sphere. build_damage_batches walks the sphere's voxel
// span (O(radiusVoxels^2) z/y rows) even where no voxels exist, so an unbounded finite
// radius (e.g. 1e30f from a script) quantizes to ~INT32_MAX subvoxel units and the batch
// loop never finishes in practice (~1e14 row iterations). 1000 m is far beyond any
// gameplay-scale explosion, and at any sane voxel size it keeps the quantized radius
// (radius / voxelSizeMeters * kDamageSubvoxelScale) and its square inside int32/int64
// range, so the int64 row arithmetic in build_damage_batches cannot overflow either.
constexpr float kMaxDamageSphereRadiusMeters = 1000.0F;

} // namespace

GameObjectDesc::GameObjectDesc(const GameObjectDesc& other)
    : name(other.name), tags(other.tags), groups(other.groups), layer(other.layer),
      components(other.components), enabled(other.enabled), transform(other.transform),
      voxelSizeMeters(other.voxelSizeMeters), voxelScale(other.voxelScale), voxels(clone_game_voxels(other.voxels.get())),
      dynamic(other.dynamic), densityKilogramsPerCubicMeter(other.densityKilogramsPerCubicMeter),
      structural(other.structural) {}

GameObjectDesc& GameObjectDesc::operator=(const GameObjectDesc& other) {
    if (this == &other) return *this;
    GameObjectDesc copy(other);
    *this = std::move(copy);
    return *this;
}

struct GameWorld::SharedPolygon {
    CookedPolygonAsset asset;
    PolygonBvh bvh;
    std::vector<CookedPolygonAsset> coarser;
    std::array<PolygonLodLevel,3> levels{};
};

struct GameWorld::Object {
    GameObjectId id{kInvalidGameObjectId};
    std::string name;
    std::vector<std::string> tags;
    std::vector<std::string> groups;
    std::uint32_t layer{};
    std::vector<Component> components;
    bool enabled{true};
    std::optional<GameObjectAttachment> attachment;
    RigidTransform authoredTransform{};
    float voxelSizeMeters{0.1F};
    Float3 voxelScale{1,1,1};
    std::unique_ptr<VoxelObject> voxels;
    std::uint64_t sharedShape{}, sharedRevision{}; // see GameRenderObject::sharedShape
    bool transientShard{}; // a flying piece of shatter(): presentation only, never saved
    float nearFadeMeters{};
    std::shared_ptr<const CookedPolygonAsset> polygon;
    std::shared_ptr<const PolygonBvh> polygonBvh;
    std::span<const PolygonLodLevel> polygonLods;
    std::unique_ptr<RigInstance> rig;   // rigged models; `polygon` is then the whole rest pose
    bool dynamic{};
    bool structural{true};
    // Set only for fragments split off by damage (the debris population the
    // debris cap governs), with a world-monotonic creation sequence used
    // for oldest-first retirement. Authored objects keep sequence 0.
    // Session state only: game saves do not persist this flag, so a debris
    // body reloaded from a save comes back as an ordinary object.
    bool debris{};
    std::uint64_t debrisSequence{};
    MaterialMassTable massTable{};
    double densityQuantumKilogramsPerCubicMeter{1.0};
    // Render-only copy of a cooked asset's material table (spawn_asset & friends). Empty for
    // create_object()/spawn_box objects, whose voxel material ids have no table of their own.
    std::vector<VoxelMaterialDefinition> materials;
    std::shared_ptr<const CrystalOptics> crystals; // voxels; polygons keep it in their asset
    bool hasBody{};
    // Visual-only voxels (spawn_visual_asset): never gets a body, ignored by collision queries.
    bool visualOnly{};
    RigidBodyHandle bodyHandle{kInvalidRigidBodyHandle};
    Float3 localCenterOfMassMeters{}; // valid only if dynamic && hasBody
    std::optional<GameObjectSource> source; // save games: the asset this geometry came from
};

// Resolve each object on demand. Destruction can replace an object during a tick.
struct GameWorld::GroundAdapter final : GroundWorld {
    const GameWorld& world;
    GameObjectId support{};
    explicit GroundAdapter(const GameWorld& owner, GameObjectId id=0) : world(owner), support(id) {}

    const Object* find(GameObjectId id) const {
        const auto it = world.objects_.find(id);
        return it != world.objects_.end() && (it->second.voxels ||
            (it->second.polygon && it->second.polygonBvh && !it->second.rig)) ? &it->second : nullptr;
    }
    // Query one 10 cm layer rather than the top of the whole AABB. Distinct
    // decks in a tunnel share a column. Palette zero is a real polygon material.
    mutable const Object* columnOwner{};
    mutable Int3 column{};
    mutable MaterialId columnMaterial{};
    MaterialId polygon_column(const Object& o, Int3 v) const {
        if (columnOwner == &o && column == v) return columnMaterial;
        columnOwner=&o;
        column=v;
        columnMaterial=kAirMaterial;
        for (bool zUp : {false,true}) {
            Float3 start{(v.x+.5F)*.1F,(v.y+.5F)*.1F,(v.z+.5F)*.1F};
            (zUp ? start.z : start.y)+=.1001F;
            const auto h=o.polygonBvh->raycast(start,zUp ? Float3{0,0,-1} : Float3{0,-1,0},.1002F);
            if (!h || h->materialIndex>=255U) continue;
            const auto n=h->normal;
            if (std::max(std::abs(n.y),std::abs(n.z))<.5F || (std::abs(n.z)>std::abs(n.y))!=zUp) continue;
            const float height=zUp ? h->position.z : h->position.y;
            if (static_cast<int>(std::floor(height*10.F+.5F))-1 != (zUp ? v.z : v.y)) continue;
            columnMaterial=static_cast<MaterialId>(h->materialIndex+1U);
            break;
        }
        return columnMaterial;
    }
    std::optional<Hit> ground_ray(Float3 origin, Float3 direction, float distance) const override {
        std::optional<GameRaycastHit> hit;
        if(support) {
            // Cast only against the controller's contact, avoiding the pawn
            // itself, carried items and unrelated overhanging platforms.
            const auto* body=find(support);
            if(!body || !body->enabled)return std::nullopt;
            const auto transform=world.resolve_transform(*body);
            if(body->voxels) {
                const auto v=raycast_voxels_scaled(*body->voxels,transform,
                    multiply(body->voxelScale,body->voxelSizeMeters),origin,direction,distance);
                if(!v)return std::nullopt;
                return Hit{support,v->objectHit.voxel,v->objectHit.normal,v->worldPosition,v->worldNormal,v->objectHit.material};
            }
            const auto h=body->polygonBvh->raycast(inverse_transform_point(transform,origin),
                normalize(inverse_transform_vector(transform,direction)),distance);
            if(!h)return std::nullopt;
            hit=GameRaycastHit{support,transform_point(transform,h->position),transform_vector(transform,h->normal),
                h->distance,static_cast<MaterialId>(std::min<unsigned>(h->materialIndex,255))};
        } else hit=world.raycast(origin,direction,distance);
        const auto* o = hit ? find(hit->objectId) : nullptr;
        if (!o) return std::nullopt;
        if (!o->voxels) {
            const auto pose=world.resolve_transform(*o);
            const auto p=multiply(inverse_transform_point(pose,hit->worldPosition),10.F);
            const auto n=inverse_transform_vector(pose,hit->worldNormal);
            if (std::max(std::abs(n.y),std::abs(n.z))<.5F ||
                std::abs(p.x)>260000 || std::abs(p.z)>260000 || std::abs(p.y)>65000) return std::nullopt;
            const bool zUp=std::abs(n.z)>std::abs(n.y);
            Int3 v{static_cast<int>(std::floor(p.x)),static_cast<int>(std::floor(p.y)),static_cast<int>(std::floor(p.z))};
            // Project onto the triangle plane at the centre, as in ApplyGround.
            const float dx=p.x-v.x-.5F;
            const float h=zUp ? p.z+(dx*n.x+(p.y-v.y-.5F)*n.y)/n.z
                              : p.y+(dx*n.x+(p.z-v.z-.5F)*n.z)/n.y;
            (zUp ? v.z : v.y)=static_cast<int>(std::floor(h-.5F));
            const auto material=polygon_column(*o,v);
            if (!material) return std::nullopt;
            auto normal=hit->worldNormal;
            if (normal.x*direction.x+normal.y*direction.y+normal.z*direction.z>0.F) normal=multiply(normal,-1.F);
            return Hit{hit->objectId,v,zUp ? Int3{0,0,1} : Int3{0,1,0},hit->worldPosition,normal,material};
        }
        if (hit->voxelNormal == Int3{}) return std::nullopt;
        return Hit{hit->objectId, hit->voxel, hit->voxelNormal, hit->worldPosition, hit->worldNormal, hit->material};
    }
    MaterialId material_at(GameObjectId id, Int3 v) const override {
        const auto* object = find(id);
        if (!object) return kAirMaterial;
        return object->voxels ? object->voxels->material_at(v) : polygon_column(*object,v);
    }
    std::uint32_t brick_stamp(GameObjectId id, BrickKey key) const override {
        const auto* object = find(id);
        if (object && !object->voxels) return 1U;
        const auto* brick = object ? object->voxels->find_brick(key) : nullptr;
        return brick ? brick->generation() + 1U : 0U;
    }
    std::optional<Float3> to_voxel_space(GameObjectId id, Float3 point) const override {
        const auto* object = find(id);
        if (!object) return std::nullopt;
        const auto p = inverse_transform_point(world.resolve_transform(*object), point);
        const auto scale = object->voxels ? multiply(object->voxelScale, object->voxelSizeMeters) : Float3{0.1F,0.1F,0.1F};
        return Float3{p.x / scale.x, p.y / scale.y, p.z / scale.z};
    }
    float voxel_meters(GameObjectId id) const override {
        const auto* object = find(id);
        return object && object->voxels ? object->voxelSizeMeters : 0.1F;
    }
    // Adapter lifetime is one world operation. Reuse classifications across its voxels.
    mutable GameObjectId cachedObject{};
    mutable std::array<const StepData*, 256> cachedSteps{};
    const StepData& step_data(GameObjectId id, MaterialId material) const override {
        if (material >= cachedSteps.size()) return classify(id, material);
        if (id != cachedObject) {
            cachedSteps.fill(nullptr);
            cachedObject = id;
        }
        auto& entry = cachedSteps[material];
        if (!entry) entry = &classify(id, material);
        return *entry;
    }
    const StepData& classify(GameObjectId id, MaterialId material) const {
        const auto* object = find(id);
        if (!object) return step_data_default(StepKind::Stone);
        const auto& materials = object->voxels ? object->materials : object->polygon->materials;
        if (!object->voxels && material) --material;
        if (material >= materials.size()) return step_data_default(StepKind::Stone);
        std::string name = materials[material].name;
        for (char& ch : name) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
        static constexpr std::pair<std::string_view, StepKind> kinds[]{
            {"snow", StepKind::Snow}, {"ice", StepKind::Ice}, {"sandstone", StepKind::Stone},
            {"sand", StepKind::Sand}, {"mud", StepKind::Mud}, {"soil", StepKind::Soil},
            {"earth", StepKind::Soil}, {"dirt", StepKind::Soil}, {"grass", StepKind::Grass},
            {"turf", StepKind::Grass}, {"gravel", StepKind::Gravel}, {"pebble", StepKind::Gravel},
            {"wood", StepKind::Wood}, {"metal", StepKind::Metal}, {"steel", StepKind::Metal},
            {"glass", StepKind::Glass}, {"leaves", StepKind::Leaves}, {"asphalt", StepKind::Asphalt},
            {"concrete", StepKind::Concrete}, {"carpet", StepKind::Carpet}, {"water", StepKind::Water}};
        for (const auto& [token, kind] : kinds)
            if (name.find(token) != std::string::npos) return step_data_default(kind);
        return step_data_default(materials[material].metallic > 0.5F ? StepKind::Metal : StepKind::Stone);
    }
    bool sheltered(GameObjectId id, Int3 v) const override {
        const auto* object = find(id);
        if (!object) return false;
        const auto scale = object->voxels ? multiply(object->voxelScale, object->voxelSizeMeters) : Float3{0.1F,0.1F,0.1F};
        const auto top = transform_point(world.resolve_transform(*object),
            {(v.x + 0.5F) * scale.x, (v.y + (object->voxels ? 1.01F : 1.6F)) * scale.y, (v.z + 0.5F) * scale.z});
        return world.raycast(top, {0,1,0}, 60.0F).has_value();
    }
};

GroundFields& GameWorld::ensure_ground_fields() {
    if (!groundFields_) groundFields_ = std::make_unique<GroundFields>();
    groundFields_->set_now(groundOffset_ + static_cast<std::uint64_t>(elapsed_seconds()));
    return *groundFields_;
}

GroundSample GameWorld::ground_at(Float3 position, float probeMeters) const {
    const GroundAdapter adapter(*this);
    return dve::ground_at(adapter, groundFields_.get(), position, {0,-1,0}, probeMeters);
}

GroundSample GameWorld::ground_step(const GroundStep& step, float probeMeters) {
    const GroundAdapter adapter(*this,step.supportObject);
    const auto sample=dve::ground_at(adapter,groundFields_.get(),step.worldPosition,step.down,probeMeters);
    if (!sample.hit) return sample;
    ensure_ground_fields().deposit_step(adapter,sample,step);
    auto result=sample;
    groundFields_->fill_sample(adapter,result,sample.position);
    if (groundSounds_.size() < 32) {
        const auto intensity = std::clamp(step.support * step.massKg / 100.0F, 0.0F, 1.0F);
        groundSounds_.push_back({result.position, step_audio_for(result, intensity, 0.6F)});
    }
    return result;
}

void GameWorld::ground_weather(GroundWeatherSegment weather, bool fromEnvironment) {
    if (fromEnvironment && (explicitGroundWeather_ || (!groundFields_ && !weather.rain && !weather.snowfall))) return;
    if (!fromEnvironment) {
        transition_ = {};
        explicitGroundWeather_ = true;
    }
    auto& fields = ensure_ground_fields();
    weather.startSecond = fields.now();
    fields.set_weather(GroundAdapter(*this), weather);
}

void GameWorld::ground_transition(GroundWeatherSegment target, float seconds) {
    auto& fields=ensure_ground_fields();
    const auto from=fields.weather();
    explicitGroundWeather_=true;
    transition_={from,target,from,0.F,std::clamp(seconds,0.F,86400.F),true};
    if (transition_.duration==0) {
        target.startSecond=fields.now();
        fields.set_weather(GroundAdapter(*this), target);
        transition_.current=target;
    }
}

void GameWorld::ground_preview(GroundWeatherSegment weather, unsigned seconds) {
    // Keep the instant preview's sky and rainfall in the same save state as fades.
    ground_transition(weather, 0.F);
    groundOffset_ += std::min(seconds, 86400U);
    ensure_ground_fields();
}

void GameWorld::ground_blend(float amount, Float3 seam) {
    groundSeam_ = seam;
    groundBlend_ = std::clamp(amount, 0.F, 1.F);
}

void GameWorld::ground_tire(Float3 from, Float3 to, float width, float load) {
    ground_drag(from,to,width,load,true);
}

void GameWorld::ground_drag(Float3 from, Float3 to, float width, float load, bool tread) {
    if (!std::isfinite(width) || !std::isfinite(load)) return;
    const float dx = to.x-from.x, dz = to.z-from.z;
    const float length = std::hypot(dx,dz);
    if (!std::isfinite(length) || length<0.001F || length>32.F) return;
    GroundStep wheel;
    wheel.tire = tread;
    wheel.drag = !tread;
    wheel.footWidth = std::clamp(width,0.05F,0.8F);
    wheel.footLength = 0.15F;
    wheel.massKg = std::clamp(load,1.F,10000.F);
    wheel.heading = {dx/length,0,dz/length};
    const int n = static_cast<int>(std::ceil(length/0.1F));
    const GroundAdapter adapter(*this);
    for (int i=0;i<=n;++i) {
        const float t = static_cast<float>(i)/n;
        wheel.worldPosition = {from.x+t*dx,from.y+(to.y-from.y)*t,from.z+t*dz};
        const auto hit = ground_at(wheel.worldPosition);
        if (hit.hit) ensure_ground_fields().deposit_step(adapter,hit,wheel);
    }
}

// Project a common grid onto the visible surfaces. Distance from a change of
// owner/material drives the same feather on either side, including curved edges.
void GameWorld::ground_area(Float3 center, float radius, float feather, float pitch) {
    pitch = std::clamp(pitch,0.025F,1.F);
    const int half = std::clamp(static_cast<int>(std::ceil(radius/pitch)),1,64);
    const int n = half*2+1;
    const GroundAdapter adapter(*this);
    std::vector<GroundSample> hits(n*n);
    std::vector<float> dist(n*n,1e6F);
    for (int z=0;z<n;++z) for (int x=0;x<n;++x) {
        const int i=z*n+x;
        auto& h=hits[i];
        h=dve::ground_at(adapter,nullptr,{center.x+(x-half+0.5F)*pitch,center.y,center.z+(z-half+0.5F)*pitch},{0,-1,0},8.F);
        if (!h.hit || h.normal.y<0.5F) { h.hit=false; continue; }
        const auto edge=[&](int j) {
            const auto& b=hits[j];
            if (b.hit && (h.cell.objectId!=b.cell.objectId || h.material!=b.material) &&
                std::abs(h.position.y-b.position.y)<2*pitch) dist[i]=dist[j]=0;
        };
        if (x) edge(i-1);
        if (z) edge(i-n);
    }
    // Separable squared Euclidean transform. With at most 129 columns,
    // exact row minima cost at most 2*129^3 comparisons per area bake.
    std::vector<float> tmp(n*n);
    for (int pass=0;pass<2;++pass) {
        for (int z=0;z<n;++z) for (int x=0;x<n;++x) {
            float best=1e6F;
            for (int j=0;j<n;++j) {
                const float delta=static_cast<float>(x-j);
                best=std::min(best,dist[z*n+j]+delta*delta);
            }
            tmp[x*n+z]=best;
        }
        dist.swap(tmp);
    }
    auto& fields=ensure_ground_fields();
    for (int i=0;i<n*n;++i) if (hits[i].hit) {
        // Relative relief from the neighbourhood mean. Favour sediment in
        // hollows and expose the original surface on ridges. Preserve joins.
        float sum=0.F;
        int samples=0;
        for (int dz=-2;dz<=2;++dz) for (int dx=-2;dx<=2;++dx) {
            const int x=i%n+dx,z=i/n+dz;
            if (x<0 || x>=n || z<0 || z>=n) continue;
            const auto& h=hits[z*n+x];
            if (!h.hit) continue;
            sum+=std::clamp((h.position.y-hits[i].position.y)/pitch,-2.F,2.F);
            ++samples;
        }
        const float relief=std::clamp(sum/std::max(1,samples),-1.F,1.F);
        const float edge=feather>0 ? std::max(0.F,1.F-std::sqrt(dist[i])*pitch/feather) : 0.F;
        const float mask=feather>0 ? std::clamp(edge+(1.F-edge)*0.72F*relief,0.F,1.F) : 0.F;
        fields.track_surface(adapter,hits[i],static_cast<int>(mask*31.F+0.5F));
    }
}

void GameWorld::ground_patch(Float3 center, int radius) {
    const GroundAdapter adapter(*this);
    const auto hit = dve::ground_at(adapter, nullptr, center);
    if (!hit.hit || hit.cell.face != 2 || hit.normal.y < 0.5F) return;
    const auto& object = objects_.at(hit.cell.objectId);
    const auto scale = object.voxels ? multiply(object.voxelScale, object.voxelSizeMeters) : Float3{0.1F,0.1F,0.1F};
    const auto frame = resolve_transform(object);
    auto& fields = ensure_ground_fields();
    radius = std::clamp(radius, 0, 32);
    const auto v = hit.cell.voxel;
    for (int z = v.z-radius; z <= v.z+radius; ++z) {
        for (int x = v.x-radius; x <= v.x+radius; ++x) {
            for (int y = v.y+4; y >= v.y-4; --y) {
                const Int3 voxel{x,y,z};
                if (!adapter.material_at(hit.cell.objectId, voxel)) continue;
                auto surface = hit;
                surface.cell.voxel = voxel;
                surface.position = transform_point(frame, {(x+0.5F)*scale.x,(y+1.F)*scale.y,(z+0.5F)*scale.z});
                fields.track_surface(adapter, surface);
                break;
            }
        }
    }
}

void GameWorld::ground_traffic(Float3 position, float amount) {
    const auto sample = ground_at(position);
    if (sample.hit) ensure_ground_fields().seed_traffic(GroundAdapter(*this), sample.cell, amount);
}

void GameWorld::ground_mirror(GroundGpuMirror& mirror) const {
    if (groundFields_) groundFields_->build_gpu_mirror(GroundAdapter(*this), mirror);
    else mirror = {};
    mirror.finish = groundFinish_;
    mirror.blend = groundBlend_;
    mirror.seam = groundSeam_;
}

namespace {
std::uint64_t timer_ticks(double seconds, float fixedDelta) noexcept {
    if (!(seconds > 0.0) || !std::isfinite(seconds)) return 0U;
    // Authored durations are floats. Cancel conversion noise at an exact tick boundary.
    const double ticks = seconds / static_cast<double>(fixedDelta);
    const double rounded = std::ceil(ticks - ticks * 2.0 * std::numeric_limits<float>::epsilon());
    return rounded >= double(std::numeric_limits<std::uint64_t>::max())
        ? std::numeric_limits<std::uint64_t>::max() : static_cast<std::uint64_t>(std::max(1.0, rounded));
}
}

namespace {
std::uint64_t authored_interval_nanoseconds(float interval) noexcept {
    double value=interval;
    const auto micros=std::round(value*1000000.0)/1000000.0;
    if (micros>0 && std::abs(micros-value)<=2.0*std::numeric_limits<float>::epsilon()*value) value=micros;
    const long double nanoseconds=std::round(static_cast<long double>(value)*1000000000.0L);
    const auto maximum=std::numeric_limits<std::uint64_t>::max();
    return nanoseconds>=static_cast<long double>(maximum) ? maximum : static_cast<std::uint64_t>(nanoseconds);
}
std::uint64_t repeating_deadline(std::uint64_t origin, std::uint64_t intervalNs,
    std::uint64_t release, float dt) noexcept {
    SimulationClock rate; rate.fixedDeltaSeconds=dt;
    const long double ticks=static_cast<long double>(intervalNs)*release/(1000000000.0L*rate.period_seconds());
    const auto maximum=std::numeric_limits<std::uint64_t>::max();
    const auto offset=ticks>=static_cast<long double>(maximum) ? maximum :
        static_cast<std::uint64_t>(std::ceil(ticks-1.0e-9L));
    return saturating_time_add(origin,offset);
}
}

struct GameWorld::PendingDestruction {
    GameWorldDestructionState state;
    std::unique_ptr<ResumableDestruction> job;
};

struct GameWorld::Timer {
    TimerId id{};
    std::uint64_t fireAtTick{};
    std::uint64_t intervalTicks{}; // 0 => one-shot
    std::uint64_t intervalNanoseconds{}, originTick{}, releaseIndex{1};
    bool cancelled{};
    std::function<void()> callback;
};

struct GameWorld::Pool {
    GameObjectPoolId id{kInvalidGameObjectPoolId};
    std::string name;
    GameObjectDesc prototype;
    std::size_t capacity{};
    std::vector<GameObjectId> freeIds;
    std::set<GameObjectId> activeIds;
};

GameWorld::GameWorld(std::unique_ptr<IRigidBodyWorld> physics)
    : physics_(std::move(physics)), cameras_(std::make_unique<camera::GameCameraRuntime>()),
      gameplay_(std::make_unique<GameplayRuntime>(*this)),
      animation_(std::make_unique<SkeletalAnimationRuntime>()),
      animationControllers_(std::make_unique<AnimationControllerRuntime>(*animation_)),
      controlRigs_(std::make_unique<ControlRigRuntime>(*animation_)),
      ragdolls_(std::make_unique<RagdollRuntime>(*animation_, *physics_)),
      uiRuntime_(std::make_unique<ui::UiRuntime>())
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
      , deformables_(std::make_unique<DeformableRuntime>())
#endif
#if defined(DVE_ENABLE_CPU_HAIR)
      , cpuHair_(std::make_unique<CpuHairRuntime>())
#endif
      {
    gameplay_->on_trigger([this](const TriggerEvent& event) {
        if (event.kind == TriggerEventKind::Enter)
            dispatch_lifecycle({GameLifecycleEventKind::OverlapBegin, event.object, event.trigger});
        else if (event.kind == TriggerEventKind::Exit)
            dispatch_lifecycle({GameLifecycleEventKind::OverlapEnd, event.object, event.trigger});
    });
}
GameWorld::~GameWorld() = default;

camera::GameCameraRuntime& GameWorld::cameras() noexcept { return *cameras_; }
const camera::GameCameraRuntime& GameWorld::cameras() const noexcept { return *cameras_; }
GameplayRuntime& GameWorld::gameplay() noexcept { return *gameplay_; }
const GameplayRuntime& GameWorld::gameplay() const noexcept { return *gameplay_; }
SkeletalAnimationRuntime& GameWorld::animation() noexcept { return *animation_; }
const SkeletalAnimationRuntime& GameWorld::animation() const noexcept { return *animation_; }
AnimationControllerRuntime& GameWorld::animation_controllers() noexcept { return *animationControllers_; }
const AnimationControllerRuntime& GameWorld::animation_controllers() const noexcept { return *animationControllers_; }
ControlRigRuntime& GameWorld::control_rigs() noexcept { return *controlRigs_; }
const ControlRigRuntime& GameWorld::control_rigs() const noexcept { return *controlRigs_; }
RagdollRuntime& GameWorld::ragdolls() noexcept { return *ragdolls_; }
const RagdollRuntime& GameWorld::ragdolls() const noexcept { return *ragdolls_; }
ui::UiRuntime& GameWorld::ui_runtime() noexcept { return *uiRuntime_; }
const ui::UiRuntime& GameWorld::ui_runtime() const noexcept { return *uiRuntime_; }
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
DeformableRuntime& GameWorld::deformables() noexcept { return *deformables_; }
const DeformableRuntime& GameWorld::deformables() const noexcept { return *deformables_; }
#endif
#if defined(DVE_ENABLE_CPU_HAIR)
CpuHairRuntime& GameWorld::cpu_hair() noexcept { return *cpuHair_; }
const CpuHairRuntime& GameWorld::cpu_hair() const noexcept { return *cpuHair_; }
#endif

void GameWorld::dispatch_lifecycle(GameLifecycleEvent event) {
    for (const LifecycleListener& listener : lifecycleListeners_) listener(event);
}

void GameWorld::synchronize_membership_component(Object& object) {
    object.tags = normalize_membership_values(object.tags);
    object.groups = normalize_membership_values(object.groups);
    object.layer = std::min<std::uint32_t>(object.layer, 63U);
    Component* membership = dve::find_component_by_type(std::span<Component>(object.components), "dve.membership");
    if (!membership && object.tags.empty() && object.groups.empty() && object.layer == 0U) return;
    if (!membership) {
        Component component;
        component.id = 1U;
        for (const Component& existing : object.components) component.id = (std::max)(component.id, existing.id + 1U);
        component.type = "dve.membership";
        object.components.push_back(std::move(component));
        membership = &object.components.back();
    }
    membership->properties["tags"] = join_membership_values(object.tags);
    membership->properties["groups"] = join_membership_values(object.groups);
    membership->properties["layer"] = static_cast<std::int64_t>(object.layer);
}

std::optional<RigidBodyCreateDesc> GameWorld::build_dynamic_body_desc(
    const VoxelObject& voxels, const RigidTransform& authoredTransform, float voxelSizeMeters,
    const MaterialMassTable& massTable, double densityQuantumKilogramsPerCubicMeter, bool structural,
    Float3* outLocalCenterOfMassMeters, std::string* error, Float3 axes) const {
    if (!(densityQuantumKilogramsPerCubicMeter > 0.0)) {
        if (error) *error = "object has no positive finite material density to build a body from";
        return std::nullopt;
    }
    // Fragment construction operates in voxel units. make_rigid_body_desc() is the single
    // authoritative conversion boundary and converts the body transform, boxes, mass, and
    // inertia to SI units.
    const RigidTransform voxelUnitTransform = make_rigid_transform(
        multiply(authoredTransform.position, 1.0F / voxelSizeMeters), authoredTransform.rotation);
    const FragmentSolverPackage package = build_fragment_solver_package(voxels, voxelUnitTransform, massTable);
    if (package.proxyOverBudget) {
        if (error) *error = "object's collision proxy exceeds the box budget";
        return std::nullopt;
    }
    const FragmentSolverScale scale{
        densityQuantumKilogramsPerCubicMeter * static_cast<double>(voxelSizeMeters) * voxelSizeMeters * voxelSizeMeters,
        voxelSizeMeters};
    std::optional<RigidBodyCreateDesc> bodyDesc = make_rigid_body_desc(package, scale);
    if (!bodyDesc) {
        if (error) *error = "could not build a rigid body for this object's voxel content";
        return std::nullopt;
    }
    const Float3 baseCenter = multiply(package.mass.centerOfMass,voxelSizeMeters);
    if (!scale_voxel_body(*bodyDesc,authoredTransform,baseCenter,axes)) {
        if (error) *error="invalid axis-scaled rigid body";
        return std::nullopt;
    }
    bodyDesc->collisionClass = structural ? RigidBodyCollisionClass::Full : RigidBodyCollisionClass::DebrisNoSelf;
    if (!validate_rigid_body_desc(*bodyDesc)) {
        if (error) *error = "constructed rigid body descriptor failed validation";
        return std::nullopt;
    }
    if (outLocalCenterOfMassMeters) *outLocalCenterOfMassMeters = multiply_components(baseCenter,axes);
    return bodyDesc;
}

GameObjectId GameWorld::create_object(GameObjectDesc desc, std::string* error) {
    return create_object_internal(std::move(desc), std::nullopt, true, error);
}

GameObjectId GameWorld::create_object_internal(
    GameObjectDesc desc, std::optional<GameObjectId> forcedId, bool dispatchSpawn, std::string* error) {
    if (desc.voxels && !geometry_kind_supported(GeometryKind::Voxel)) {
        if (error) *error = "this build profile does not enable voxel gameplay objects";
        return kInvalidGameObjectId;
    }
    Object object;
    object.name = std::move(desc.name);
    object.tags = normalize_membership_values(desc.tags);
    object.groups = normalize_membership_values(desc.groups);
    object.layer = std::min<std::uint32_t>(desc.layer, 63U);
    object.components = std::move(desc.components);
    object.enabled = desc.enabled;
    std::string componentError;
    if (!validate_components(object.components, nullptr, &componentError)) {
        if (error) *error = "invalid gameplay component set: " + componentError;
        return kInvalidGameObjectId;
    }
    object.authoredTransform = desc.transform;
    object.voxelSizeMeters = desc.voxelSizeMeters;
    object.voxelScale = desc.voxelScale;
    object.dynamic = desc.dynamic;

    if (desc.voxels && (!(desc.voxelSizeMeters > 0.0F) || !std::isfinite(desc.voxelSizeMeters) || !valid_voxel_metric(desc.voxelScale))) {
        if (error) *error = "voxelSizeMeters must be a positive, finite number of meters";
        return kInvalidGameObjectId;
    }

    if (desc.voxels && desc.voxels->occupied_voxel_count() > 0) {
        object.voxels = std::move(desc.voxels);
        object.structural = desc.structural;
        object.massTable = build_uniform_material_table(desc.densityKilogramsPerCubicMeter);
        object.densityQuantumKilogramsPerCubicMeter =
            desc.densityKilogramsPerCubicMeter / static_cast<double>(kMaximumMaterialDensityUnits);
        if (object.dynamic) {
            Float3 localComMeters{};
            const std::optional<RigidBodyCreateDesc> bodyDesc = build_dynamic_body_desc(
                *object.voxels, object.authoredTransform, object.voxelSizeMeters,
                object.massTable, object.densityQuantumKilogramsPerCubicMeter, desc.structural,
                &localComMeters, error, object.voxelScale);
            if (!bodyDesc) return kInvalidGameObjectId;
            const RigidBodyHandle handle = physics_->create_body(*bodyDesc);
            if (handle == kInvalidRigidBodyHandle) {
                if (error) *error = "physics backend rejected body creation";
                return kInvalidGameObjectId;
            }
            object.hasBody = true;
            object.bodyHandle = handle;
            object.localCenterOfMassMeters = localComMeters;
        } else {
            const std::vector<VoxelBox> boxes = build_merged_object_box_proxy(*object.voxels);
            if (boxes.empty()) {
                if (error) *error = "object has no collidable voxels";
                return kInvalidGameObjectId;
            }
            StaticRigidBodyCreateDesc staticDesc;
            staticDesc.transform = object.authoredTransform;
            staticDesc.collisionClass = RigidBodyCollisionClass::Full;
            staticDesc.boxes.reserve(boxes.size());
            for (const VoxelBox& box : boxes) staticDesc.boxes.push_back(voxel_box_to_solver_box(box, object.voxelSizeMeters,object.voxelScale));
            if (!validate_static_rigid_body_desc(staticDesc)) {
                if (error) *error = "constructed static body descriptor failed validation";
                return kInvalidGameObjectId;
            }
            const RigidBodyHandle handle = physics_->create_static_body(staticDesc);
            if (handle == kInvalidRigidBodyHandle) {
                if (error) *error = "physics backend rejected static body creation";
                return kInvalidGameObjectId;
            }
            object.hasBody = true;
            object.bodyHandle = handle;
        }
    }
    // No voxels, or voxels but empty: a marker. No physics body; authoredTransform is the
    // only source of truth and is directly settable.

    const GameObjectId id = forcedId.value_or(allocate_id());
    if (id == kInvalidGameObjectId || objects_.contains(id)) {
        if (object.hasBody) physics_->destroy_body(object.bodyHandle);
        if (error) *error = "game object id is already in use";
        return kInvalidGameObjectId;
    }
    nextId_ = (std::max)(nextId_, id + 1U);
    object.id = id;
    synchronize_membership_component(object);
    objects_.emplace(id, std::move(object));
    if (dispatchSpawn) dispatch_lifecycle({GameLifecycleEventKind::Spawn, id});
    return id;
}

GameObjectId GameWorld::spawn_asset(
    const std::filesystem::path& path, std::string name, const RigidTransform& transform,
    bool dynamic, bool structural, std::string* error) {
    const std::string extension = path.extension().string();
    if (extension == ".dmesh" || extension == ".DMESH") {
        return spawn_polygon_asset(path, std::move(name), transform, dynamic, structural, error);
    }
    if (extension == ".dverig" || extension == ".DVERIG") {
        RiggedModelReadResult rig = read_dverig(path);
        if (!rig) {
            if (error) *error = rig.error;
            return kInvalidGameObjectId;
        }
        return spawn_rigged_asset(std::make_shared<const RiggedModelAsset>(std::move(rig.asset)),
                                  name.empty() ? path.stem().string() : std::move(name), transform, dynamic, structural, false, error);
    }
    if (!geometry_kind_supported(GeometryKind::Voxel)) {
        if (error) *error = "this build profile does not enable voxel gameplay objects";
        return kInvalidGameObjectId;
    }
    DvoxReadResult result = read_dvox(path);
    if (!result.success) {
        if (error) *error = result.error.empty() ? "failed to read cooked asset" : result.error;
        return kInvalidGameObjectId;
    }
    return spawn_cooked_asset(std::move(result.asset), name.empty() ? path.stem().string() : std::move(name),
                              transform, dynamic, structural, error);
}

GameObjectId GameWorld::spawn_asset_from_bytes(
    std::span<const std::byte> bytes, std::string_view extension, std::string name,
    const RigidTransform& transform, bool dynamic, bool structural, std::string* error, bool visualOnly) {
    if (name.empty()) name = "asset";
    if (extension == ".dmesh" || extension == ".DMESH") {
        if (!geometry_kind_supported(GeometryKind::Polygon)) {
            if (error) *error = "this build profile does not enable polygon gameplay objects";
            return kInvalidGameObjectId;
        }
        const std::pair key{bytes.size(), std::hash<std::string_view>{}({reinterpret_cast<const char*>(bytes.data()), bytes.size()})};
        std::shared_ptr<const SharedPolygon> geometry;
        if (const auto kept = polygonCache_.find(key); kept != polygonCache_.end()) geometry = kept->second;
        else {
            PolygonAssetReadResult result = read_dmesh(bytes);
            if (!result) {
                if (error) *error = result.error.empty() ? "failed to read polygon asset" : result.error;
                return kInvalidGameObjectId;
            }
            geometry = prepare_polygon(std::move(result.asset), error);
            if (geometry) { if (polygonCache_.size() >= 128U) polygonCache_.clear(); polygonCache_.emplace(key, geometry); }
        }
        return spawn_shared_polygon(std::move(geometry), std::move(name), transform, dynamic, structural, visualOnly, error);
    }
    if (extension == ".dverig" || extension == ".DVERIG") {
        RiggedModelReadResult rig = read_dverig(bytes);
        if (!rig) {
            if (error) *error = rig.error;
            return kInvalidGameObjectId;
        }
        return spawn_rigged_asset(std::make_shared<const RiggedModelAsset>(std::move(rig.asset)), std::move(name),
                                  transform, dynamic, structural, visualOnly, error);
    }
    if (extension != ".dvox" && extension != ".DVOX") {
        if (error) *error = "unsupported asset extension '" + std::string(extension) + "' (expected .dvox, .dmesh or .dverig)";
        return kInvalidGameObjectId;
    }
    if (!geometry_kind_supported(GeometryKind::Voxel)) {
        if (error) *error = "this build profile does not enable voxel gameplay objects";
        return kInvalidGameObjectId;
    }
    DvoxReadResult result = read_dvox(bytes);
    if (!result.success) {
        if (error) *error = result.error.empty() ? "failed to read cooked asset" : result.error;
        return kInvalidGameObjectId;
    }
    if (visualOnly) return spawn_visual_asset(std::move(result.asset), std::move(name), transform, error);
    return spawn_cooked_asset(std::move(result.asset), std::move(name), transform, dynamic, structural, error);
}

GameObjectId GameWorld::spawn_cooked_asset(
    CookedVoxelAsset asset, std::string name, const RigidTransform& transform,
    bool dynamic, bool structural, std::string* error) {
    if (!geometry_kind_supported(GeometryKind::Voxel)) {
        if (error) *error = "this build profile does not enable voxel gameplay objects";
        return kInvalidGameObjectId;
    }
    if (asset.object.occupied_voxel_count() == 0) {
        if (error) *error = "cooked asset has no occupied voxels";
        return kInvalidGameObjectId;
    }
    if (!(asset.voxelSizeMeters > 0.0F) || !std::isfinite(asset.voxelSizeMeters) || !valid_voxel_metric(asset.voxelScale)) {
        if (error) *error = "cooked asset has an invalid voxelSizeMeters";
        return kInvalidGameObjectId;
    }

    Object object;
    object.name = name.empty() ? std::string("asset") : std::move(name);
    object.authoredTransform = transform;
    object.voxelSizeMeters = asset.voxelSizeMeters;
    object.voxelScale = asset.voxelScale;
    object.dynamic = dynamic;
    object.structural = structural;
    object.voxels = std::make_unique<VoxelObject>(std::move(asset.object));
    object.massTable = build_material_mass_table_from_definitions(
        asset.materials, &object.densityQuantumKilogramsPerCubicMeter);
    object.materials = std::move(asset.materials);
    object.crystals = std::move(asset.crystals);

    if (object.dynamic) {
        Float3 localComMeters{};
        const std::optional<RigidBodyCreateDesc> bodyDesc = build_dynamic_body_desc(
            *object.voxels, object.authoredTransform, object.voxelSizeMeters,
            object.massTable, object.densityQuantumKilogramsPerCubicMeter, object.structural,
            &localComMeters, error, object.voxelScale);
        if (!bodyDesc) return kInvalidGameObjectId;
        const RigidBodyHandle handle = physics_->create_body(*bodyDesc);
        if (handle == kInvalidRigidBodyHandle) {
            if (error) *error = "physics backend rejected body creation";
            return kInvalidGameObjectId;
        }
        object.hasBody = true;
        object.bodyHandle = handle;
        object.localCenterOfMassMeters = localComMeters;
    } else {
        const std::vector<VoxelBox> boxes = build_merged_object_box_proxy(*object.voxels);
        if (boxes.empty()) {
            if (error) *error = "asset has no collidable voxels";
            return kInvalidGameObjectId;
        }
        StaticRigidBodyCreateDesc staticDesc;
        staticDesc.transform = object.authoredTransform;
        staticDesc.collisionClass = RigidBodyCollisionClass::Full;
        staticDesc.boxes.reserve(boxes.size());
        for (const VoxelBox& box : boxes) staticDesc.boxes.push_back(voxel_box_to_solver_box(box, object.voxelSizeMeters,object.voxelScale));
        if (!validate_static_rigid_body_desc(staticDesc)) {
            if (error) *error = "constructed static body descriptor failed validation";
            return kInvalidGameObjectId;
        }
        const RigidBodyHandle handle = physics_->create_static_body(staticDesc);
        if (handle == kInvalidRigidBodyHandle) {
            if (error) *error = "physics backend rejected static body creation";
            return kInvalidGameObjectId;
        }
        object.hasBody = true;
        object.bodyHandle = handle;
    }

    const GameObjectId id = allocate_id();
    object.id = id;
    synchronize_membership_component(object);
    objects_.emplace(id, std::move(object));
    dispatch_lifecycle({GameLifecycleEventKind::Spawn, id});
    return id;
}

GameObjectId GameWorld::spawn_visual_asset(
    CookedVoxelAsset asset, std::string name, const RigidTransform& transform, std::string* error, std::uint64_t sharedShape) {
    if (!geometry_kind_supported(GeometryKind::Voxel)) {
        if (error) *error = "this build profile does not enable voxel gameplay objects";
        return kInvalidGameObjectId;
    }
    if (asset.object.occupied_voxel_count() == 0) {
        if (error) *error = "cooked asset has no occupied voxels";
        return kInvalidGameObjectId;
    }
    if (!(asset.voxelSizeMeters > 0.0F) || !std::isfinite(asset.voxelSizeMeters) || !valid_voxel_metric(asset.voxelScale)) {
        if (error) *error = "cooked asset has an invalid voxelSizeMeters";
        return kInvalidGameObjectId;
    }
    Object object;
    object.name = name.empty() ? std::string("asset") : std::move(name);
    object.authoredTransform = transform;
    object.voxelSizeMeters = asset.voxelSizeMeters;
    object.voxelScale = asset.voxelScale;
    object.dynamic = false;
    object.structural = false;
    object.visualOnly = true;
    object.voxels = std::make_unique<VoxelObject>(std::move(asset.object));
    object.massTable = build_material_mass_table_from_definitions(
        asset.materials, &object.densityQuantumKilogramsPerCubicMeter);
    object.materials = std::move(asset.materials);
    object.crystals = std::move(asset.crystals);
    object.sharedShape = sharedShape; object.sharedRevision = object.voxels->revision();
    const GameObjectId id = allocate_id();
    object.id = id;
    synchronize_membership_component(object);
    objects_.emplace(id, std::move(object));
    dispatch_lifecycle({GameLifecycleEventKind::Spawn, id});
    return id;
}

std::optional<bool> GameWorld::has_collision(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return std::nullopt;
    return !it->second.visualOnly;
}

GameObjectId GameWorld::spawn_visual_polygon_asset(
    CookedPolygonAsset asset, std::string name, const RigidTransform& transform, std::string* error) {
    return spawn_shared_polygon(prepare_polygon(std::move(asset), error), std::move(name),
                                transform, false, false, true, error);
}

GameObjectId GameWorld::spawn_rigged_asset(
    std::shared_ptr<const RiggedModelAsset> model, std::string name, const RigidTransform& transform,
    bool dynamic, bool structural, bool visualOnly, std::string* error) {
    const auto valid = model ? validate_rigged_model(*model) : AnimationValidationResult{false, "there is no rigged model"};
    if (!valid) {
        if (error) *error = valid.message;
        return kInvalidGameObjectId;
    }
    CookedPolygonAsset rest = make_rigged_rest_mesh(*model);
    return spawn_polygon_object(prepare_polygon(std::move(rest), error), std::move(model), std::move(name), transform,
                                dynamic && !visualOnly, structural && !visualOnly, visualOnly, error);
}

bool GameWorld::bind_rig_animation(GameObjectId id, const RiggedModelAsset& model, std::string* error) {
    if (animation_->has_instance(id)) return true;
    SkeletonAsset skeleton = model.skeleton;
    skeleton.contentHash = 0U;
    if (!animation_->bind_skeleton(id, std::move(skeleton), error)) return false;
    return std::all_of(model.clips.begin(), model.clips.end(),
                       [&](const RiggedClip& clip) { return animation_->add_clip(id, clip.clip, error); });
}

RigInstance* GameWorld::rig(GameObjectId id) noexcept {
    const auto it = objects_.find(id);
    return it == objects_.end() ? nullptr : it->second.rig.get();
}
const RigInstance* GameWorld::rig(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    return it == objects_.end() ? nullptr : it->second.rig.get();
}

GameObjectId GameWorld::spawn_polygon_asset(
    const std::filesystem::path& path, std::string name, const RigidTransform& transform,
    bool dynamic, bool structural, std::string* error) {
    if (!geometry_kind_supported(GeometryKind::Polygon)) {
        if (error) *error = "this build profile does not enable polygon gameplay objects";
        return kInvalidGameObjectId;
    }
    PolygonAssetReadResult result = read_dmesh(path);
    if (!result) {
        if (error) *error = result.error.empty() ? "failed to read polygon asset" : result.error;
        return kInvalidGameObjectId;
    }
    return spawn_cooked_polygon_asset(std::move(result.asset), name.empty() ? path.stem().string() : std::move(name),
                                      transform, dynamic, structural, error);
}

GameObjectId GameWorld::spawn_cooked_polygon_asset(
    CookedPolygonAsset asset, std::string name, const RigidTransform& transform,
    bool dynamic, bool structural, std::string* error) {
    return spawn_shared_polygon(prepare_polygon(std::move(asset), error), std::move(name),
                                transform, dynamic, structural, false, error);
}

std::shared_ptr<const GameWorld::SharedPolygon> GameWorld::prepare_polygon(
    CookedPolygonAsset asset, std::string* error, std::vector<CookedPolygonAsset> coarser) {
    auto geometry = std::make_shared<SharedPolygon>();
    geometry->asset = std::move(asset);
    if (!geometry->bvh.build(geometry->asset, error)) return {};
    if (!coarser.empty()) {
        if (coarser.size() != 2) {
            if (error) *error = "expected two coarser polygon levels";
            return {};
        }
        geometry->coarser = std::move(coarser);
        geometry->levels = {{{&geometry->asset, 320.0F}, {&geometry->coarser[0], 48.0F},
                             {&geometry->coarser[1], 0.0F}}};
    }
    return geometry;
}

GameObjectId GameWorld::spawn_shared_polygon(
    std::shared_ptr<const SharedPolygon> geometry, std::string name, const RigidTransform& transform,
    bool dynamic, bool structural, bool visualOnly, std::string* error) {
    return spawn_polygon_object(std::move(geometry), nullptr, std::move(name), transform,
                                dynamic && !visualOnly, structural && !visualOnly, visualOnly, error);
}

GameObjectId GameWorld::spawn_polygon_object(
    std::shared_ptr<const SharedPolygon> geometry, std::shared_ptr<const RiggedModelAsset> rig, std::string name,
    const RigidTransform& transform, bool dynamic, bool structural, bool visualOnly, std::string* error) {
    if (!geometry_kind_supported(GeometryKind::Polygon)) {
        if (error) *error = "this build profile does not enable polygon gameplay objects";
        return kInvalidGameObjectId;
    }
    Object object;
    object.name = name.empty() ? std::string("asset") : std::move(name);
    object.authoredTransform = transform;
    object.dynamic = dynamic;
    object.structural = structural;
    object.visualOnly = visualOnly;
    if (!geometry) {
        if (error && error->empty()) *error = "missing prepared polygon";
        return kInvalidGameObjectId;
    }
    object.polygon = {geometry, &geometry->asset};
    object.polygonBvh = {geometry, &geometry->bvh};
    if (!geometry->coarser.empty()) object.polygonLods = geometry->levels;
    if (visualOnly) {
        // Drawn only: no body.
    } else if (dynamic) {
        PolygonCollisionOptions options;
        options.densityKilogramsPerCubicMeter = polygon_density(*object.polygon);
        options.structural = structural;
        Float3 localCenter{};
        const auto desc = make_polygon_dynamic_body_desc(*object.polygon, transform, options, &localCenter);
        if (!desc) { if (error) *error = "could not build polygon collision proxy"; return kInvalidGameObjectId; }
        const RigidBodyHandle handle = physics_->create_body(*desc);
        if (handle == kInvalidRigidBodyHandle) { if (error) *error = "physics backend rejected polygon body"; return kInvalidGameObjectId; }
        object.hasBody = true; object.bodyHandle = handle; object.localCenterOfMassMeters = localCenter;
    } else {
        const auto desc = make_polygon_static_body_desc(*object.polygon, transform);
        if (!desc) { if (error) *error = "could not build polygon static collision proxy"; return kInvalidGameObjectId; }
        const RigidBodyHandle handle = physics_->create_static_body(*desc);
        if (handle == kInvalidRigidBodyHandle) { if (error) *error = "physics backend rejected polygon static body"; return kInvalidGameObjectId; }
        object.hasBody = true; object.bodyHandle = handle;
    }
    const GameObjectId id = allocate_id();
    object.id = id;
    if (rig) {
        if (!bind_rig_animation(id, *rig, error)) {
            if (object.hasBody) physics_->destroy_body(object.bodyHandle);
            (void)animation_->unbind(id);
            return kInvalidGameObjectId;
        }
        object.rig = std::make_unique<RigInstance>(std::move(rig));
    }
    synchronize_membership_component(object);
    objects_.emplace(id, std::move(object));
    dispatch_lifecycle({GameLifecycleEventKind::Spawn, id});
    return id;
}

bool GameWorld::rebuild_polygon_collision(Object& object,std::span<const Component> components,std::string* error) {
    auto fail=[&](std::string text){if(error)*error=std::move(text);return false;};
    std::vector<Float3> points;
    for(const auto& c:components)if(c.enabled&&c.type==kCollisionHullComponent){auto decoded=collision_hull_component_points(c);if(!decoded)return fail("Collision hull control points are invalid");points=std::move(*decoded);break;}
    std::vector<ConvexPrism> pieces;
    for(const auto& c:components)if(c.enabled&&c.type==kConvexSetComponent){auto decoded=convex_set_component_pieces(c);if(!decoded)return fail("Convex collision pieces are invalid");pieces=std::move(*decoded);break;}
    if(!object.polygon)return fail("Authored collision shapes require polygon geometry");
    if(!object.hasBody)return true; // A visual-only object must stay collision-free.
    if(inTick_)return fail("Replace collision shapes between simulation ticks");
    const auto pose=transform(object.id).value_or(object.authoredTransform);
    const auto old=physics_->state(object.bodyHandle);Float3 center{};RigidBodyHandle replacement=kInvalidRigidBodyHandle;
    if(object.dynamic){PolygonCollisionOptions options;options.hullPoints=points;options.convexPieces=pieces;options.structural=object.structural;options.densityKilogramsPerCubicMeter=polygon_density(*object.polygon);
        auto desc=make_polygon_dynamic_body_desc(*object.polygon,pose,options,&center);if(!desc)return fail("Could not build collision shape descriptor");
        if(old){desc->angularVelocity=old->angularVelocity;desc->linearVelocity=inherited_child_center_of_mass_velocity(old->linearVelocity,old->angularVelocity,old->currentTransform.position,desc->transform.position);}
        replacement=physics_->create_body(*desc);
    }else{auto desc=make_polygon_static_body_desc(*object.polygon,pose,points,pieces);if(!desc)return fail("Could not build static collision shape descriptor");replacement=physics_->create_static_body(*desc);}
    if(replacement==kInvalidRigidBodyHandle)return fail("Physics backend rejected the collision shape (Jolt supports convex hulls and convex sets; Box3D currently does not)");
    if(!physics_->destroy_body(object.bodyHandle)){(void)physics_->destroy_body(replacement);return fail("Could not replace old collision body");}
    object.bodyHandle=replacement;object.localCenterOfMassMeters=center;object.authoredTransform=pose;return true;
}

namespace {
bool shapes_collision(std::string_view type){return type==kCollisionHullComponent||type==kConvexSetComponent;}
// The object's components with one changed (replaced, added, or removed when `remove`).
std::vector<Component> with_change(const std::vector<Component>& components,const Component& changed,bool remove=false){
    std::vector<Component> out;bool found=false;
    for(const auto& c:components){if(c.id==changed.id){found=true;if(!remove)out.push_back(changed);}else out.push_back(c);}
    if(!found&&!remove)out.push_back(changed);
    return out;
}
}

std::optional<GameGeometryKind> GameWorld::geometry_kind(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return std::nullopt;
    if (it->second.voxels) return GameGeometryKind::Voxel;
    if (it->second.polygon) return GameGeometryKind::Polygon;
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (deformables_->contains(id)) return GameGeometryKind::Deformable;
#endif
    return GameGeometryKind::Marker;
}

bool GameWorld::destroy_object(GameObjectId id) {
    presentationPrevious_.erase(id);
    if (objectPools_.contains(id)) return release_to_pool(id, nullptr);
    return destroy_object_internal(id, true);
}

bool GameWorld::destroy_object_internal(GameObjectId id, bool dispatchDestroy) {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    for (auto& [childId, child] : objects_) {
        if (!child.attachment || child.attachment->parent != id) continue;
        const RigidTransform world = resolve_transform(child);
        child.attachment.reset();
        child.authoredTransform = world;
        (void)synchronize_attached_body(child);
        (void)childId;
    }
    if (dispatchDestroy) {
        dispatch_lifecycle({GameLifecycleEventKind::Destroy, id});
        for (const DestroyListener& listener : destroyListeners_) listener(id);
    }
    if (gameplay_) gameplay_->remove_character(id);
    if (animationControllers_) (void)animationControllers_->unbind(id);
    if (controlRigs_) (void)controlRigs_->unbind(id);
    if (ragdolls_) (void)ragdolls_->unbind(id);
    if (animation_) (void)animation_->unbind(id);
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (deformables_) (void)deformables_->unbind(id);
#endif
#if defined(DVE_ENABLE_CPU_HAIR)
    if (cpuHair_) (void)cpuHair_->unbind(id);
#endif
    if (it->second.hasBody) physics_->destroy_body(it->second.bodyHandle);
    surfaceMarks_.remove_object(id);
    if (groundFields_) groundFields_->remove_object(id);
    objects_.erase(it);
    return true;
}


std::vector<GameObjectId> GameWorld::object_ids() const {
    std::vector<GameObjectId> ids;
    ids.reserve(objects_.size());
    for (const auto& [id, object] : objects_) {
        (void)object;
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool GameWorld::has_object(GameObjectId id) const { return objects_.contains(id); }

std::size_t GameWorld::debris_count() const noexcept {
    std::size_t count = 0;
    for (const auto& [id, object] : objects_) {
        (void)id;
        if (object.debris) ++count;
    }
    return count;
}

bool GameWorld::retire_oldest_debris(GameObjectId keep) {
    // `keep` is the object being split right now. It may itself be debris (a fragment hit
    // again), and retiring it would destroy the object the caller is still using.
    GameObjectId oldest = kInvalidGameObjectId;
    std::uint64_t oldestSequence = std::numeric_limits<std::uint64_t>::max();
    for (const auto& [id, object] : objects_) {
        if (id != keep && object.debris && object.debrisSequence < oldestSequence) {
            oldest = id;
            oldestSequence = object.debrisSequence;
        }
    }
    if (oldest == kInvalidGameObjectId) return false;
    return destroy_object(oldest);
}

void GameWorld::set_debris_limit(std::size_t limit) {
    debrisLimit_ = limit;
    while (debris_count() > debrisLimit_ && retire_oldest_debris()) {
    }
}

std::optional<GameObjectId> GameWorld::find_by_name(std::string_view name) const {
    for (const auto& [id, object] : objects_) {
        if (object.name == name) return id;
    }
    return std::nullopt;
}

std::vector<GameObjectId> GameWorld::find_by_tag(std::string_view tag) const {
    std::vector<GameObjectId> result;
    for (const auto& [id, object] : objects_) {
        if (object.enabled && std::binary_search(object.tags.begin(), object.tags.end(), std::string(tag))) result.push_back(id);
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<GameObjectId> GameWorld::find_by_group(std::string_view group) const {
    std::vector<GameObjectId> result;
    for (const auto& [id, object] : objects_) {
        if (object.enabled && std::binary_search(object.groups.begin(), object.groups.end(), std::string(group))) result.push_back(id);
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<GameObjectId> GameWorld::find_by_layer(std::uint32_t layer) const {
    std::vector<GameObjectId> result;
    for (const auto& [id, object] : objects_) if (object.enabled && object.layer == layer) result.push_back(id);
    std::sort(result.begin(), result.end());
    return result;
}

bool GameWorld::is_enabled(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    return it != objects_.end() && it->second.enabled;
}

bool GameWorld::set_enabled(GameObjectId id, bool enabled) {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    if (it->second.enabled == enabled) return true;
    it->second.enabled = enabled;
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (deformables_->contains(id)) (void)deformables_->set_running(id, enabled);
#endif
#if defined(DVE_ENABLE_CPU_HAIR)
    if (cpuHair_->contains(id)) (void)cpuHair_->set_running(id, enabled);
#endif
    dispatch_lifecycle({enabled ? GameLifecycleEventKind::Enable : GameLifecycleEventKind::Disable, id});
    return true;
}

std::vector<GameObjectId> GameWorld::find_by_component(std::string_view type) const {
    std::vector<GameObjectId> result;
    for (const auto& [id, object] : objects_) {
        if (object.enabled && find_component_by_type(std::span<const Component>(object.components), type)) result.push_back(id);
    }
    std::sort(result.begin(), result.end());
    return result;
}

const std::vector<Component>* GameWorld::components(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    return it == objects_.end() ? nullptr : &it->second.components;
}

Component* GameWorld::add_component(GameObjectId id, Component componentValue, std::string* error) {
    const auto it = objects_.find(id);
    if (it == objects_.end()) { if (error) *error = "game object does not exist"; return nullptr; }
    Object& object = it->second;
    if (componentValue.id == kInvalidComponentId) {
        componentValue.id = 1U;
        for (const Component& existing : object.components)
            componentValue.id = (std::max)(componentValue.id, existing.id + 1U);
    }
    if (dve::find_component(std::span<const Component>(object.components), componentValue.id)) {
        if (error) *error = "component id already exists on game object";
        return nullptr;
    }
    std::string validationError;
    if (!validate_components(std::span<const Component>(&componentValue, 1U), nullptr, &validationError)) {
        if (error) *error = std::move(validationError);
        return nullptr;
    }
    if(shapes_collision(componentValue.type)){
        if(find_component_by_type(std::span<const Component>(object.components),componentValue.type)){if(error)*error=componentValue.type==kConvexSetComponent?"Object already has convex collision pieces":"Object already has an authored collision hull";return nullptr;}
        if(!rebuild_polygon_collision(object,with_change(object.components,componentValue),error))return nullptr;
    }
    object.components.push_back(std::move(componentValue));
    Component& added = object.components.back();
    if (added.type == "dve.membership") {
        if (const auto propertyIt = added.properties.find("tags"); propertyIt != added.properties.end())
            if (const auto* value = std::get_if<std::string>(&propertyIt->second)) object.tags = parse_membership_values(*value);
        if (const auto propertyIt = added.properties.find("groups"); propertyIt != added.properties.end())
            if (const auto* value = std::get_if<std::string>(&propertyIt->second)) object.groups = parse_membership_values(*value);
        if (const auto propertyIt = added.properties.find("layer"); propertyIt != added.properties.end())
            if (const auto* value = std::get_if<std::int64_t>(&propertyIt->second)) object.layer = static_cast<std::uint32_t>(std::clamp<std::int64_t>(*value, 0, 63));
        synchronize_membership_component(object);
    }
    dispatch_lifecycle({GameLifecycleEventKind::ComponentAdded, id, kInvalidGameObjectId, added.id, added.type});
    return &added;
}

bool GameWorld::remove_component(GameObjectId id, ComponentId componentId) {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    const auto found = std::find_if(it->second.components.begin(), it->second.components.end(),
                                    [componentId](const Component& component) { return component.id == componentId; });
    if (found == it->second.components.end()) return false;
    const std::string type = found->type;
    if (type == "dve.membership") return false; // first-class membership cannot disappear.
    if(shapes_collision(type) && !rebuild_polygon_collision(it->second,with_change(it->second.components,*found,true)))return false;
    it->second.components.erase(found);
    dispatch_lifecycle({GameLifecycleEventKind::ComponentRemoved, id, kInvalidGameObjectId, componentId, type});
    return true;
}

bool GameWorld::set_component_property(
    GameObjectId id, ComponentId componentId, std::string property,
    ComponentValue value, std::string* error) {
    const auto it = objects_.find(id);
    if (it == objects_.end()) { if (error) *error = "game object does not exist"; return false; }
    Component* componentValue = dve::find_component(std::span<Component>(it->second.components), componentId);
    if (!componentValue) { if (error) *error = "component does not exist"; return false; }
    if (!component_property_name_is_valid(property) || !component_value_is_finite(value)) {
        if (error) *error = "invalid component property";
        return false;
    }
    if(shapes_collision(componentValue->type)){
        Component candidate=*componentValue;candidate.properties[property]=value;
        if(candidate.type==kCollisionHullComponent&&!collision_hull_component_points(candidate)){if(error)*error="Collision hull control points are invalid";return false;}
        if(candidate.type==kConvexSetComponent&&!convex_set_component_pieces(candidate)){if(error)*error="Convex collision pieces are invalid";return false;}
        if(!rebuild_polygon_collision(it->second,with_change(it->second.components,candidate),error))return false;
    }
    const std::string propertyName = property;
    componentValue->properties[std::move(property)] = std::move(value);
    if (componentValue->type == "dve.membership") {
        if (propertyName == "tags") {
            if (const auto* typed = std::get_if<std::string>(&componentValue->properties[propertyName])) it->second.tags = parse_membership_values(*typed);
        } else if (propertyName == "groups") {
            if (const auto* typed = std::get_if<std::string>(&componentValue->properties[propertyName])) it->second.groups = parse_membership_values(*typed);
        } else if (propertyName == "layer") {
            if (const auto* typed = std::get_if<std::int64_t>(&componentValue->properties[propertyName]))
                it->second.layer = static_cast<std::uint32_t>(std::clamp<std::int64_t>(*typed, 0, 63));
        }
        synchronize_membership_component(it->second);
    }
    return true;
}

bool GameWorld::set_component_enabled(GameObjectId id, ComponentId componentId, bool enabled) {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    Component* componentValue = dve::find_component(std::span<Component>(it->second.components), componentId);
    if (!componentValue) return false;
    if (componentValue->enabled == enabled) return true;
    if(shapes_collision(componentValue->type)){Component candidate=*componentValue;candidate.enabled=enabled;if(!rebuild_polygon_collision(it->second,with_change(it->second.components,candidate)))return false;}
    componentValue->enabled = enabled;
    dispatch_lifecycle({enabled ? GameLifecycleEventKind::ComponentEnabled : GameLifecycleEventKind::ComponentDisabled,
                        id, kInvalidGameObjectId, componentId, componentValue->type});
    return true;
}

const Component* GameWorld::component(GameObjectId id, ComponentId componentId) const noexcept {
    const auto it = objects_.find(id);
    return it == objects_.end()
        ? nullptr
        : dve::find_component(std::span<const Component>(it->second.components), componentId);
}

bool GameWorld::attach_object(
    GameObjectId childId, GameObjectId parentId, bool preserveWorldTransform,
    std::string socket, bool inheritPosition, bool inheritRotation, std::string* error) {
    const auto fail = [&](std::string text) { if (error) *error = std::move(text); return false; };
    auto childIt = objects_.find(childId);
    auto parentIt = objects_.find(parentId);
    if (childIt == objects_.end() || parentIt == objects_.end() || childId == parentId)
        return fail("invalid game-object attachment endpoints");
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (deformables_->contains(childId))
        return fail("a live deformable owner cannot be attached; move its pinned vertices instead");
#endif
    if (childIt->second.hasBody && !childIt->second.dynamic)
        return fail("static collision bodies cannot be attached after creation");
    for (GameObjectId cursor = parentId; cursor != kInvalidGameObjectId;) {
        if (cursor == childId) return fail("attachment would create a cycle");
        const auto it = objects_.find(cursor);
        if (it == objects_.end() || !it->second.attachment) break;
        cursor = it->second.attachment->parent;
    }
    const RigidTransform childWorld = resolve_transform(childIt->second);
    GameObjectAttachment attachment;
    attachment.parent = parentId;
    attachment.socket = std::move(socket);
    attachment.inheritPosition = inheritPosition;
    attachment.inheritRotation = inheritRotation;
    if (!attachment.socket.empty() && animation_ && animation_->has_instance(parentId) &&
        !(parentIt->second.rig && find_bone(parentIt->second.rig->model().skeleton, attachment.socket)) &&
        !animation_->socket_world_transform(
            parentId, attachment.socket, resolve_transform(parentIt->second)))
        return fail("skeletal socket does not exist on the attached parent");
    const RigidTransform parentWorld = resolve_attachment_frame(attachment)
        .value_or(resolve_transform(parentIt->second));
    attachment.localTransform = preserveWorldTransform
        ? game_attachment_local_from_world(parentWorld, childWorld, inheritPosition, inheritRotation)
        : childIt->second.authoredTransform;
    childIt->second.attachment = std::move(attachment);
    const bool synchronized = synchronize_attached_body(childIt->second);
    update_attachment_collision_filters();
    return synchronized;
}

bool GameWorld::detach_object(GameObjectId childId, bool preserveWorldTransform, std::string* error) {
    const auto it = objects_.find(childId);
    if (it == objects_.end()) { if (error) *error = "game object does not exist"; return false; }
    if (!it->second.attachment) return true;
    const RigidTransform world = resolve_transform(it->second);
    it->second.attachment.reset();
    if (preserveWorldTransform) it->second.authoredTransform = world;
    const bool synchronized = synchronize_attached_body(it->second);
    update_attachment_collision_filters();
    return synchronized;
}

std::optional<GameObjectId> GameWorld::parent_of(GameObjectId child) const noexcept {
    const auto it = objects_.find(child);
    if (it == objects_.end() || !it->second.attachment) return std::nullopt;
    return it->second.attachment->parent;
}

std::vector<GameObjectId> GameWorld::children_of(GameObjectId parent) const {
    std::vector<GameObjectId> result;
    for (const auto& [id, object] : objects_)
        if (object.attachment && object.attachment->parent == parent) result.push_back(id);
    std::sort(result.begin(), result.end());
    return result;
}

std::optional<RigidTransform> GameWorld::local_transform(GameObjectId child) const noexcept {
    const auto it = objects_.find(child);
    if (it == objects_.end() || !it->second.attachment) return std::nullopt;
    return it->second.attachment->localTransform;
}

namespace {
const std::string kEmptyName;
}

const std::string& GameWorld::name_of(GameObjectId id) const {
    const auto it = objects_.find(id);
    return it == objects_.end() ? kEmptyName : it->second.name;
}

bool GameWorld::has_tag(GameObjectId id, std::string_view tag) const {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    return std::find(it->second.tags.begin(), it->second.tags.end(), tag) != it->second.tags.end();
}

std::optional<std::uint64_t> GameWorld::voxel_count(GameObjectId id) const {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) return std::nullopt;
    return it->second.voxels->occupied_voxel_count();
}

std::optional<GameVoxelBrickSnapshot> GameWorld::voxel_brick_snapshot(
    GameObjectId id, BrickKey brick) const {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) return std::nullopt;
    const VoxelBrickSnapshot source = it->second.voxels->snapshot_brick(brick);
    return GameVoxelBrickSnapshot{source.key, source.generation, source.materials, source.contentHash};
}

bool GameWorld::replace_voxel_brick(
    GameObjectId id, const GameVoxelBrickSnapshot& snapshot, std::string* error) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) {
        if (error != nullptr) *error = "brick repair target is not a live voxel object";
        return false;
    }
    Object& object = it->second;
    const VoxelBrickSnapshot before = object.voxels->snapshot_brick(snapshot.brick);
    const VoxelBrickSnapshot replacement{
        snapshot.brick, snapshot.revision, snapshot.materials, snapshot.contentHash};
    if (!object.voxels->replace_brick(replacement, error)) return false;
    if (object.voxels->occupied_voxel_count() == 0U) {
        (void)object.voxels->replace_brick(before);
        if (error != nullptr) *error = "brick repair cannot remove the final voxel; replicate object despawn instead";
        return false;
    }

    if (object.visualOnly) return true; // no collision to rebuild

    const RigidTransform currentTransform = resolve_transform(object);
    const std::optional<RigidBodyState> previousState =
        object.hasBody && object.dynamic ? physics_->state(object.bodyHandle) : std::nullopt;
    RigidBodyHandle replacementHandle = kInvalidRigidBodyHandle;
    Float3 replacementLocalCenterOfMass{};

    if (object.dynamic) {
        std::string buildError;
        auto bodyDesc = build_dynamic_body_desc(
            *object.voxels, currentTransform, object.voxelSizeMeters, object.massTable,
            object.densityQuantumKilogramsPerCubicMeter, object.structural,
            &replacementLocalCenterOfMass, &buildError, object.voxelScale);
        if (bodyDesc && previousState) {
            // Repair changes the center of mass. Retain the old rigid motion field:
            // v(new COM) = v(old COM) + omega x (new COM - old COM).
            // Merely copying the linear velocity makes rotating objects jump in velocity
            // when network/authoritative edits remove an off-centre voxel.
            bodyDesc->linearVelocity = inherited_child_center_of_mass_velocity(
                previousState->linearVelocity, previousState->angularVelocity,
                previousState->currentTransform.position, bodyDesc->transform.position);
            bodyDesc->angularVelocity = previousState->angularVelocity;
        }
        if (bodyDesc) replacementHandle = physics_->create_body(*bodyDesc);
        if (!bodyDesc || replacementHandle == kInvalidRigidBodyHandle) {
            (void)object.voxels->replace_brick(before);
            if (error != nullptr) *error = buildError.empty()
                ? "physics backend rejected repaired dynamic voxel collision"
                : buildError;
            return false;
        }
    } else {
        const std::vector<VoxelBox> boxes = build_merged_object_box_proxy(*object.voxels);
        StaticRigidBodyCreateDesc staticDesc;
        staticDesc.transform = currentTransform;
        staticDesc.collisionClass = RigidBodyCollisionClass::Full;
        staticDesc.boxes.reserve(boxes.size());
        for (const VoxelBox& box : boxes)
            staticDesc.boxes.push_back(voxel_box_to_solver_box(box, object.voxelSizeMeters,object.voxelScale));
        if (boxes.empty() || !validate_static_rigid_body_desc(staticDesc)) {
            (void)object.voxels->replace_brick(before);
            if (error != nullptr) *error = "repaired static voxel collision is invalid";
            return false;
        }
        replacementHandle = physics_->create_static_body(staticDesc);
        if (replacementHandle == kInvalidRigidBodyHandle) {
            (void)object.voxels->replace_brick(before);
            if (error != nullptr) *error = "physics backend rejected repaired static voxel collision";
            return false;
        }
    }

    const RigidBodyHandle oldHandle = object.bodyHandle;
    const bool hadBody = object.hasBody;
    object.authoredTransform = currentTransform;
    object.hasBody = true;
    object.bodyHandle = replacementHandle;
    object.localCenterOfMassMeters = replacementLocalCenterOfMass;
    if (hadBody) physics_->destroy_body(oldHandle);
    return true;
}

RigidTransform GameWorld::resolve_base_transform(const Object& object) const {
    if (!object.hasBody || !object.dynamic) return object.authoredTransform;
    const std::optional<RigidBodyState> state = physics_->state(object.bodyHandle);
    if (!state) return object.authoredTransform;
    const Float3 worldOffset = rotate(state->currentTransform.rotation, object.localCenterOfMassMeters);
    return make_rigid_transform(subtract(state->currentTransform.position, worldOffset), state->currentTransform.rotation);
}

std::optional<RigidTransform> GameWorld::resolve_attachment_frame(
    const GameObjectAttachment& attachment) const {
    const auto parent = objects_.find(attachment.parent);
    if (parent == objects_.end()) return std::nullopt;
    const RigidTransform parentWorld = resolve_transform(parent->second);
    if (!attachment.socket.empty() && parent->second.rig) {
        // Rigs: any bone name works as a socket, and clips, offsets and scale count.
        const SkeletonAsset& skeleton = parent->second.rig->model().skeleton;
        const auto socket = std::find_if(skeleton.sockets.begin(), skeleton.sockets.end(),
                                         [&](const SkeletalSocket& s) { return s.name == attachment.socket; });
        const auto bone = socket != skeleton.sockets.end() ? std::optional<BoneIndex>(socket->bone) : find_bone(skeleton, attachment.socket);
        if (bone) {
            AffineTransform frame = parent->second.rig->model_pose()[*bone];
            if (socket != skeleton.sockets.end()) frame = compose_affine(frame, make_affine(socket->localTransform));
            return compose_rigid_transforms(parentWorld, affine_rigid_part(frame));
        }
    }
    if (!attachment.socket.empty() && animation_) {
        if (const auto socket = animation_->socket_world_transform(
                parent->second.id, attachment.socket, parentWorld)) return socket;
    }
    return parentWorld;
}

RigidTransform GameWorld::resolve_transform(const Object& object) const {
    if (!object.attachment) return resolve_base_transform(object);
    const auto frame = resolve_attachment_frame(*object.attachment);
    if (!frame) return resolve_base_transform(object);
    return compose_game_attachment(*frame, *object.attachment);
}

GameWorld::MotionField GameWorld::motion_field(const Object& object, std::size_t depth) const {
    MotionField field;
    if (object.attachment) {
        const auto parentIt = objects_.find(object.attachment->parent);
        if (parentIt == objects_.end() || depth > objects_.size()) return field;
        const MotionField parent = motion_field(parentIt->second, depth + 1U);
        const RigidTransform parentWorld = resolve_transform(parentIt->second);
        const RigidTransform world = resolve_transform(object);
        field.origin = world.position;
        if (object.attachment->inheritRotation) field.angular = parent.angular;
        if (object.attachment->inheritPosition) {
            // position = parent.position + R_parent * local (inheritRotation) or + local.
            const Float3 point = object.attachment->inheritRotation ? world.position : parentWorld.position;
            field.linear = add(parent.linear, attachment_cross(parent.angular, subtract(point, parent.origin)));
        }
        return field;
    }
    if (!object.hasBody || !object.dynamic) return field;
    if (const auto state = physics_->state(object.bodyHandle)) {
        field.linear = state->linearVelocity;
        field.angular = state->angularVelocity;
        field.origin = state->currentTransform.position;
    }
    return field;
}

bool GameWorld::synchronize_attached_body(Object& object) {
    if (!object.hasBody || !object.dynamic) return true;
    const RigidTransform world = resolve_transform(object);
    RigidBodyState state;
    state.currentTransform = make_rigid_transform(
        add(world.position, rotate(world.rotation, object.localCenterOfMassMeters)), world.rotation);
    state.previousTransform = state.currentTransform;
    // An attached body is driven by its parent: give it the parent's rigid velocity at its
    // centre of mass instead of keeping its own. Keeping its own velocity let gravity build
    // up without bound between the per-tick teleports (the body then swept ever further
    // through the scene during each step before being snapped back), and made scripts read a
    // meaningless falling velocity for an object that visibly rides its parent.
    const MotionField field = motion_field(object);
    state.linearVelocity = add(field.linear,
                               attachment_cross(field.angular, subtract(state.currentTransform.position, field.origin)));
    state.angularVelocity = field.angular;
    if (const auto existing = physics_->state(object.bodyHandle)) state.sleeping = existing->sleeping;
    return physics_->set_state(object.bodyHandle, state);
}

void GameWorld::update_attachment_collision_filters() {
    std::set<std::pair<RigidBodyHandle, RigidBodyHandle>> wanted;
    for (const auto& [id, object] : objects_) {
        (void)id;
        if (!object.attachment || !object.hasBody) continue;
        const auto parent = objects_.find(object.attachment->parent);
        if (parent == objects_.end() || !parent->second.hasBody) continue;
        const RigidBodyHandle a = (std::min)(object.bodyHandle, parent->second.bodyHandle);
        const RigidBodyHandle b = (std::max)(object.bodyHandle, parent->second.bodyHandle);
        if (a != b) wanted.emplace(a, b);
    }
    if (wanted == attachmentCollisionFilters_) return;
    for (const auto& pair : attachmentCollisionFilters_) {
        if (!wanted.contains(pair)) (void)physics_->set_pair_collision_enabled(pair.first, pair.second, true);
    }
    for (const auto& pair : wanted) {
        if (!attachmentCollisionFilters_.contains(pair))
            (void)physics_->set_pair_collision_enabled(pair.first, pair.second, false);
    }
    attachmentCollisionFilters_ = std::move(wanted);
}

void GameWorld::synchronize_attached_bodies() {
    for (auto& [id, object] : objects_) {
        (void)id;
        if (object.attachment) (void)synchronize_attached_body(object);
    }
}

std::optional<RigidTransform> GameWorld::transform(GameObjectId id) const {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return std::nullopt;
    return resolve_transform(it->second);
}

std::vector<GameRenderObject> GameWorld::render_objects(float interpolationAlpha) const {
    std::vector<GameRenderObject> result;
    result.reserve(objects_.size());
    for (const auto& [id, object] : objects_) {
        GameRenderObject item;
        item.id = id;
        item.name = &object.name;
        item.kind = object.voxels ? GameGeometryKind::Voxel
                  : object.polygon ? GameGeometryKind::Polygon
                  : GameGeometryKind::Marker;
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
        if (item.kind == GameGeometryKind::Marker && deformables_ && deformables_->contains(id)) {
            item.kind = GameGeometryKind::Deformable;
        }
#endif
        item.voxels = object.voxels.get();
        item.polygon = object.polygon.get();
        item.polygonLods = object.polygonLods;
        item.materials = object.materials;
        item.crystals = object.voxels ? object.crystals.get() : object.polygon ? object.polygon->crystals.get() : nullptr;
        item.transform = resolve_transform(object);
        if (const auto previous = presentationPrevious_.find(id); previous != presentationPrevious_.end())
            item.transform = interpolate_rigid_transform(previous->second, item.transform,
                std::isfinite(interpolationAlpha) ? std::clamp(interpolationAlpha, 0.0F, 1.0F) : 1.0F);
        item.voxelSizeMeters = object.voxelSizeMeters;
        item.voxelScale = object.voxelScale;
        item.nearFadeMeters = object.nearFadeMeters;
        if (object.sharedShape != 0U && object.voxels && object.voxels->revision() == object.sharedRevision) item.sharedShape = object.sharedShape;
        item.enabled = object.enabled;
        item.dynamic = object.dynamic;
        item.collision = !object.visualOnly;
        if (object.rig) {
            // One entry per part, placed by its bone.
            std::vector<RigDrawItem> parts;
            object.rig->draw_items(std::isfinite(interpolationAlpha) ? interpolationAlpha : 1.0F, parts);
            const RigidTransform world = item.transform;
            item.crystals = nullptr;
            for (const RigDrawItem& part : parts) {
                item.polygon = part.mesh;
                item.rigRestMesh = part.restMesh;
                item.transform = compose_rigid_transforms(world, part.transform);
                result.push_back(item);
            }
            continue;
        }
        result.push_back(item);
    }
    std::stable_sort(result.begin(), result.end(),
              [](const GameRenderObject& a, const GameRenderObject& b) { return a.id < b.id; });
    return result;
}

std::optional<Float3> GameWorld::position(GameObjectId id) const {
    const auto value = transform(id);
    if (!value) return std::nullopt;
    return value->position;
}

bool GameWorld::set_position(GameObjectId id, Float3 worldPosition) {
    if (!inTick_) presentationPrevious_.erase(id);
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    Object& object = it->second;
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (deformables_->contains(id)) return false;
#endif
    if (object.hasBody && !object.dynamic) return false; // static body: immovable after creation
    if (object.attachment) {
        const auto parentFrame = resolve_attachment_frame(*object.attachment);
        if (!parentFrame) return false;
        RigidTransform world = resolve_transform(object);
        world.position = worldPosition;
        object.attachment->localTransform = game_attachment_local_from_world(
            *parentFrame, world,
            object.attachment->inheritPosition, object.attachment->inheritRotation);
        return synchronize_attached_body(object);
    }
    if (object.hasBody) {
        const RigidTransform current = resolve_transform(object);
        RigidBodyState state;
        state.currentTransform = make_rigid_transform(
            add(worldPosition, rotate(current.rotation, object.localCenterOfMassMeters)), current.rotation);
        state.previousTransform = state.currentTransform;
        const auto existing = physics_->state(object.bodyHandle);
        if (existing) { state.linearVelocity = existing->linearVelocity; state.angularVelocity = existing->angularVelocity; }
        return physics_->set_state(object.bodyHandle, state);
    }
    object.authoredTransform.position = worldPosition;
    return true;
}

bool GameWorld::set_rotation(GameObjectId id, Quaternion worldRotation) {
    if (!inTick_) presentationPrevious_.erase(id);
    const auto it = objects_.find(id);
    if (it == objects_.end()) return false;
    Object& object = it->second;
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (deformables_->contains(id)) return false;
#endif
    if (object.hasBody && !object.dynamic) return false;
    if (object.attachment) {
        const auto parentFrame = resolve_attachment_frame(*object.attachment);
        if (!parentFrame) return false;
        RigidTransform world = resolve_transform(object);
        world.rotation = worldRotation;
        object.attachment->localTransform = game_attachment_local_from_world(
            *parentFrame, world,
            object.attachment->inheritPosition, object.attachment->inheritRotation);
        return synchronize_attached_body(object);
    }
    if (object.hasBody) {
        const RigidTransform current = resolve_transform(object);
        RigidBodyState state;
        state.currentTransform = make_rigid_transform(
            add(current.position, rotate(worldRotation, object.localCenterOfMassMeters)), worldRotation);
        state.previousTransform = state.currentTransform;
        const auto existing = physics_->state(object.bodyHandle);
        if (existing) { state.linearVelocity = existing->linearVelocity; state.angularVelocity = existing->angularVelocity; }
        return physics_->set_state(object.bodyHandle, state);
    }
    object.authoredTransform.rotation = worldRotation;
    return true;
}

std::optional<Float3> GameWorld::linear_velocity(GameObjectId id) const {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.hasBody || !it->second.dynamic) return std::nullopt;
    const auto state = physics_->state(it->second.bodyHandle);
    if (!state) return std::nullopt;
    return state->linearVelocity;
}

bool GameWorld::set_linear_velocity(GameObjectId id, Float3 velocity) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.hasBody || !it->second.dynamic) return false;
    const auto existing = physics_->state(it->second.bodyHandle);
    if (!existing) return false;
    RigidBodyState state = *existing;
    state.linearVelocity = velocity;
    return physics_->set_state(it->second.bodyHandle, state);
}

bool GameWorld::apply_impulse(GameObjectId id, Float3 worldImpulse) {
    const auto it = objects_.find(id);
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    if (it != objects_.end() && deformables_->contains(id))
        return deformables_->apply_impulse(id, worldImpulse);
#endif
    if (it == objects_.end() || !it->second.hasBody || !it->second.dynamic || it->second.attachment) return false;
    return physics_->apply_impulse(it->second.bodyHandle, worldImpulse);
}

bool GameWorld::apply_force(GameObjectId id, Float3 worldForce) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.hasBody || !it->second.dynamic || it->second.attachment) return false;
    return physics_->apply_force(it->second.bodyHandle, worldForce);
}

bool GameWorld::bind_ragdoll(
    GameObjectId id, RagdollDefinition definition, RagdollRuntimeConfig config,
    std::string* error) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        if (error) *error = "ragdoll object does not exist";
        return false;
    }
    if (found->second.hasBody || found->second.attachment) {
        if (error) *error = "ragdoll actors must be unattached marker objects without a primary rigid body";
        return false;
    }
    return ragdolls_->bind(id, std::move(definition), config, error);
}

bool GameWorld::activate_ragdoll(
    GameObjectId id, RagdollActivationOptions options, std::string* error) {
    const auto world = transform(id);
    if (!world) {
        if (error) *error = "ragdoll object does not exist";
        return false;
    }
    return ragdolls_->activate(id, *world, options, error);
}

bool GameWorld::recover_ragdoll(
    GameObjectId id, const RagdollRecoveryOptions& options, std::string* error) {
    const auto found = objects_.find(id);
    if (found == objects_.end() || found->second.hasBody || found->second.attachment) {
        if (error) *error = "ragdoll recovery requires an unattached marker object";
        return false;
    }
    const RigidTransform current = found->second.authoredTransform;
    RigidTransform aligned;
    if (!ragdolls_->begin_recovery(id, current, options, &aligned, error)) return false;
    found->second.authoredTransform = aligned;
    return true;
}

#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
bool GameWorld::bind_deformable(
    GameObjectId id, SoftBodyAsset asset, DeformableBindOptions options,
    std::string* error) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        if (error) *error = "deformable owner does not exist";
        return false;
    }
    if (found->second.hasBody || found->second.attachment || found->second.voxels || found->second.polygon) {
        if (error) *error = "deformable owners must be unattached marker objects without rigid geometry";
        return false;
    }
    if (!deformables_->bind(id, std::move(asset), found->second.authoredTransform, options, error)) return false;
    if (!found->second.enabled) (void)deformables_->set_running(id, false);
    return true;
}

bool GameWorld::bind_deformable_asset(
    GameObjectId id, const std::filesystem::path& path,
    DeformableBindOptions options, std::string* error) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        if (error) *error = "deformable owner does not exist";
        return false;
    }
    if (found->second.hasBody || found->second.attachment || found->second.voxels || found->second.polygon) {
        if (error) *error = "deformable owners must be unattached marker objects without rigid geometry";
        return false;
    }
    if (!deformables_->bind_asset(id, path, found->second.authoredTransform, options, error)) return false;
    if (!found->second.enabled) (void)deformables_->set_running(id, false);
    return true;
}

bool GameWorld::unbind_deformable(GameObjectId id) noexcept {
    return deformables_->unbind(id);
}

bool GameWorld::apply_deformable_impulse(GameObjectId id, Float3 impulse) noexcept {
    return deformables_->apply_impulse(id, impulse);
}

bool GameWorld::apply_deformable_radial_impulse(
    GameObjectId id, Float3 center, float radius, float strength) noexcept {
    return deformables_->apply_radial_impulse(id, center, radius, strength);
}

bool GameWorld::set_deformable_vertex_target(
    GameObjectId id, std::uint32_t vertex, Float3 position, bool clearVelocity) noexcept {
    return deformables_->set_vertex_target(id, vertex, position, clearVelocity);
}
#endif

#if defined(DVE_ENABLE_CPU_HAIR)
bool GameWorld::bind_cpu_hair(
    GameObjectId id, HairAsset asset, CpuHairBindOptions options, std::string* error) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        if (error) *error = "CPU hair owner does not exist";
        return false;
    }
    if (!cpuHair_->bind(id, std::move(asset), resolve_transform(found->second), options, error))
        return false;
    if (!found->second.enabled) (void)cpuHair_->set_running(id, false);
    return true;
}

bool GameWorld::bind_cpu_hair_asset(
    GameObjectId id, const std::filesystem::path& path,
    CpuHairBindOptions options, std::string* error) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        if (error) *error = "CPU hair owner does not exist";
        return false;
    }
    if (!cpuHair_->bind_asset(id, path, resolve_transform(found->second), options, error))
        return false;
    if (!found->second.enabled) (void)cpuHair_->set_running(id, false);
    return true;
}

bool GameWorld::unbind_cpu_hair(GameObjectId id) noexcept {
    return cpuHair_->unbind(id);
}

bool GameWorld::set_cpu_hair_root_targets(
    GameObjectId id, std::span<const HairRootTarget> targets, bool teleport) noexcept {
    return cpuHair_->set_root_targets(id, targets, teleport);
}

bool GameWorld::clear_cpu_hair_root_targets(GameObjectId id) noexcept {
    return cpuHair_->clear_root_targets(id);
}

bool GameWorld::set_cpu_hair_wind(GameObjectId id, Float3 windVelocity) noexcept {
    return cpuHair_->set_wind(id, windVelocity);
}

bool GameWorld::set_cpu_hair_collision(GameObjectId id, HairCollisionSet collision) {
    return cpuHair_->set_collision(id, std::move(collision));
}

bool GameWorld::apply_cpu_hair_impulse(GameObjectId id, Float3 impulse) noexcept {
    return cpuHair_->apply_impulse(id, impulse);
}
#endif

double GameWorld::elapsed_seconds() const noexcept {
    SimulationClock clock;
    clock.fixedDeltaSeconds = fixedDeltaSeconds_;
    return double(tickCount_) * clock.period_seconds();
}

std::size_t GameWorld::pending_destruction_count() const noexcept { return pendingDestruction_.size(); }

std::optional<std::uint64_t> GameWorld::queue_damage_sphere(GameObjectId id, Float3 worldCenter, float radius) {
    const auto found = objects_.find(id);
    if (found == objects_.end() || !found->second.voxels || found->second.visualOnly ||
        !(radius > 0.0F) || !std::isfinite(radius) || !std::isfinite(worldCenter.x) ||
        !std::isfinite(worldCenter.y) || !std::isfinite(worldCenter.z) || pendingDestruction_.size() >= kMaxPendingDestruction) return std::nullopt;
    radius = (std::min)(radius, kMaxDamageSphereRadiusMeters);
    const auto& object = found->second;
    const auto local = world_to_voxel(resolve_transform(object),multiply(object.voxelScale,object.voxelSizeMeters),worldCenter);
    const auto request = nextDestructionId_++;
    pendingDestruction_.push_back({{request, id, worldCenter, radius, local, radius/object.voxelSizeMeters, 0}, {}});
    return request;
}

void GameWorld::process_pending_destruction() {
    // FIFO commits make completion independent of presentation frequency and worker speed.
    // Budgets count logical work, never microseconds. A suspended head retains its state.
    // Units left over after a request finishes go to the next request in the same tick, so
    // several small hits no longer take one tick each. The request cap bounds the loop even
    // when listeners enqueue more work from inside a commit.
    std::uint32_t budget = destructionUnitsPerTick_;
    for (std::size_t handled = 0; budget && handled < kMaxPendingDestruction && !pendingDestruction_.empty(); ++handled) {
        auto& pending = pendingDestruction_.front();
        const auto found = objects_.find(pending.state.objectId);
        if (pending.state.stale || found == objects_.end() || !found->second.voxels) {
            ++rejectedDestruction_; pendingDestruction_.erase(pendingDestruction_.begin()); continue;
        }
        if (!pending.job) pending.job = std::make_unique<ResumableDestruction>(*found->second.voxels,
            SphereDamageCommand{pending.state.localCenterVoxels, pending.state.localRadiusVoxels, pending.state.requestId,found->second.voxelScale}, found->second.massTable);
        if (!pending.job->matches_mass_table(found->second.massTable)) {
            ++rejectedDestruction_; pendingDestruction_.erase(pendingDestruction_.begin()); continue;
        }
        const auto used = pending.job->resume(*found->second.voxels, budget);
        budget -= (std::min)(used, budget);
        pending.state.workUnits = pending.job->work_units();
        const auto phase = pending.job->phase();
        if (phase == ResumableDestruction::Phase::Ready) {
            // Remove before callbacks, which may enqueue another request or destroy the owner.
            auto ready = std::move(pending);
            pendingDestruction_.erase(pendingDestruction_.begin());
            if (!commit_prepared_destruction(ready)) ++rejectedDestruction_;
        } else if (phase == ResumableDestruction::Phase::Failed || phase == ResumableDestruction::Phase::Stale) {
            ++rejectedDestruction_; pendingDestruction_.erase(pendingDestruction_.begin());
        } else {
            break; // budget spent; the head resumes next tick
        }
    }
}

bool GameWorld::commit_prepared_destruction(PendingDestruction& pending) {
    auto found = objects_.find(pending.state.objectId);
    if (found == objects_.end() || !found->second.voxels || found->second.voxels->revision() != pending.job->source_revision()) return false;
    auto& parent = found->second;
    const auto removed = pending.job->removed_voxels();
    if (!removed) return true;
    auto& components = pending.job->components();
    if (components.empty()) {
        const GameDamageEvent event{parent.id, pending.state.worldCenter, pending.state.radius, removed, true, {}};
        if (groundFields_) groundFields_->on_damage(event.objectId, event.worldCenter, event.radius);
        for (const auto& listener : damageListeners_) listener(event);
        (void)destroy_object(pending.state.objectId);
        return true;
    }
    // Same debris policy as damage_sphere: retire the oldest debris (never the object being
    // split) to make room, and drop any new fragments that still do not fit â€” the carve
    // itself always lands, exactly as on the synchronous path. (Wholesale rejection here
    // made queued hits silently do nothing at a zero cap, or when splitting a debris body
    // at a full cap, while the same synchronous hit carved and dropped the fragment.)
    const std::size_t newDebris = components.size() - 1U;
    const std::size_t currentDebris = debris_count();
    const std::size_t retirable = currentDebris - (parent.debris ? 1U : 0U);
    const std::size_t floorDebris = currentDebris - retirable;
    const std::size_t allowance = debrisLimit_ > floorDebris ? debrisLimit_ - floorDebris : 0U;
    const std::size_t keptDebris = (std::min)(newDebris, allowance);
    std::size_t primary{};
    for (std::size_t i=1;i<components.size();++i)
        if (components[i].voxelCount > components[primary].voxelCount) primary=i;
    // Non-primary components beyond the allowance are dropped: no body is built for them
    // and they are never published, mirroring how the synchronous path discards fragments
    // once the cap is full.
    std::vector<char> dropped(components.size(), 0);
    std::size_t admitted = 0;
    for (std::size_t i = 0; i < components.size(); ++i) {
        if (i == primary) continue;
        if (admitted < keptDebris) ++admitted;
        else dropped[i] = 1;
    }
    const auto origin = resolve_transform(parent);
    const auto oldState = parent.hasBody ? physics_->state(parent.bodyHandle) : std::nullopt;
    // Where the job actually carved (queued in the object's voxel space).
    const Float3 craterMeters = multiply_components(pending.state.localCenterVoxels, multiply(parent.voxelScale, parent.voxelSizeMeters));
    std::vector<RigidBodyHandle> handles(components.size(), kInvalidRigidBodyHandle);
    std::vector<Float3> centers(components.size());
    const auto rollback = [&] { for (const auto h : handles) if (h != kInvalidRigidBodyHandle) physics_->destroy_body(h); };
    for (std::size_t i=0;i<components.size();++i) {
        auto& component = components[i];
        if (dropped[i]) continue;
        if (i == primary && !parent.hasBody) continue;
        if (i == primary && !parent.dynamic) {
            StaticRigidBodyCreateDesc desc; desc.transform=origin; desc.collisionClass=RigidBodyCollisionClass::Full;
            for (const auto& box : component.boxes) desc.boxes.push_back(voxel_box_to_solver_box(box,parent.voxelSizeMeters,parent.voxelScale));
            if (!validate_static_rigid_body_desc(desc)) { rollback(); return false; }
            handles[i]=physics_->create_static_body(desc);
        } else {
            FragmentSolverPackage package; package.mass=component.mass;
            const auto voxelPose=make_rigid_transform(multiply(origin.position,1.0F/parent.voxelSizeMeters),origin.rotation);
            package.bodyTransform=make_rigid_transform(transform_point(voxelPose,component.mass.centerOfMass),origin.rotation);
            for (const auto& box : component.boxes) {
                const Float3 min{float(box.min.x),float(box.min.y),float(box.min.z)};
                const Float3 max{float(box.maxExclusive.x),float(box.maxExclusive.y),float(box.maxExclusive.z)};
                package.boxes.push_back({subtract(multiply(add(min,max),0.5F),component.mass.centerOfMass),multiply(subtract(max,min),0.5F)});
            }
            const auto size=parent.voxelSizeMeters;
            auto desc=make_rigid_body_desc(package,{parent.densityQuantumKilogramsPerCubicMeter*double(size)*size*size,size});
            if (!desc || !scale_voxel_body(*desc,origin,multiply(component.mass.centerOfMass,size),parent.voxelScale)) { rollback(); return false; }
            desc->collisionClass = i == primary && parent.structural ? RigidBodyCollisionClass::Full : RigidBodyCollisionClass::DebrisNoSelf;
            if (oldState) {
                desc->linearVelocity=inherited_child_center_of_mass_velocity(oldState->linearVelocity,oldState->angularVelocity,
                    oldState->currentTransform.position,desc->transform.position);
                desc->angularVelocity=oldState->angularVelocity;
            }
            centers[i]=multiply_components(multiply(component.mass.centerOfMass,size),parent.voxelScale);
            handles[i]=physics_->create_body(*desc);
        }
        if (handles[i] == kInvalidRigidBodyHandle) { rollback(); return false; }
    }
    // All packages exist before replacing live geometry/bodies. No listener sees a partial
    // replacement; callbacks run only after the complete geometry/collision publication.
    while (debris_count() + keptDebris > debrisLimit_ && retire_oldest_debris(parent.id)) {
    }
    std::vector<GameObjectId> fragments;
    for (std::size_t i=0;i<components.size();++i) {
        if (i==primary || dropped[i]) continue;
        Object fragment;
        fragment.id=allocate_id(); fragment.name=parent.name+"_fragment";
        fragment.tags=parent.tags; fragment.groups=parent.groups; fragment.layer=parent.layer;
        fragment.components=parent.components; fragment.authoredTransform=origin;
        fragment.voxelSizeMeters=parent.voxelSizeMeters; fragment.voxelScale=parent.voxelScale; fragment.voxels=std::move(components[i].voxels);
        fragment.dynamic=true; fragment.structural=false; fragment.debris=true; fragment.debrisSequence=nextDebrisSequence_++;
        fragment.massTable=parent.massTable; fragment.densityQuantumKilogramsPerCubicMeter=parent.densityQuantumKilogramsPerCubicMeter;
        fragment.materials=parent.materials; fragment.crystals=parent.crystals; fragment.hasBody=true; fragment.bodyHandle=handles[i]; fragment.localCenterOfMassMeters=centers[i];
        fragment.source=parent.source; if(fragment.source) fragment.source->derived=true;
        synchronize_membership_component(fragment);
        fragments.push_back(fragment.id); objects_.emplace(fragment.id,std::move(fragment));
    }
    if (parent.hasBody) physics_->destroy_body(parent.bodyHandle);
    // The crater's mark on the parent, then copies on the pieces it reaches (they share the
    // parent's voxel space and pose).
    (void)surfaceMarks_.add_crater(parent.id, craterMeters, pending.state.radius);
    for (const auto fragmentId : fragments) copy_marks_to_fragment(parent.id, fragmentId, objects_.at(fragmentId));
    parent.voxels=std::move(components[primary].voxels); parent.authoredTransform=origin;
    parent.bodyHandle=handles[primary]; parent.hasBody=handles[primary]!=kInvalidRigidBodyHandle;
    parent.localCenterOfMassMeters=centers[primary];
    const GameDamageEvent event{parent.id,pending.state.worldCenter,pending.state.radius,removed,false,fragments};
    for (const auto id : fragments) dispatch_lifecycle({GameLifecycleEventKind::Spawn,id});
    if (groundFields_) groundFields_->on_damage(event.objectId, event.worldCenter, event.radius);
    for (const auto& listener : damageListeners_) listener(event);
    return true;
}

void GameWorld::copy_marks_to_fragment(GameObjectId parent, GameObjectId fragment, const Object& fragmentObject) {
    if (!fragmentObject.voxels) return;
    // Tight occupied bounds (brick bounds can include empty bricks inherited from the parent).
    const VoxelObject::DerivedBounds occupied = fragmentObject.voxels->occupied_bounds();
    if (!occupied.valid) return;
    const DamageClipBounds bounds{occupied.minimum, occupied.maximum};
    const Float3 cell = multiply(fragmentObject.voxelScale, fragmentObject.voxelSizeMeters);
    const Float3 lo{static_cast<float>(bounds.minVoxel.x) * cell.x, static_cast<float>(bounds.minVoxel.y) * cell.y,
                    static_cast<float>(bounds.minVoxel.z) * cell.z};
    const Float3 hi{static_cast<float>(bounds.maxVoxel.x + 1) * cell.x, static_cast<float>(bounds.maxVoxel.y + 1) * cell.y,
                    static_cast<float>(bounds.maxVoxel.z + 1) * cell.z};
    (void)surfaceMarks_.copy_marks(parent, fragment, lo, hi);
}

bool GameWorld::set_surface_mark_settings(const SurfaceMarkSettings& settings) {
    if (!surface_mark_settings_valid(settings)) return false;
    surfaceMarks_.set_settings(settings);
    return true;
}

bool GameWorld::add_surface_mark(GameObjectId id, Float3 worldCenter, float radiusMeters) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !surfaceMarks_.settings().enabled || !(radiusMeters > 0.0F) || !std::isfinite(radiusMeters)) return false;
    return surfaceMarks_.add_crater(id, inverse_transform_point(resolve_transform(it->second), worldCenter), radiusMeters);
}

namespace {
// A material table is valid for a world object: every entry passes the same range checks the
// formats apply, layers reference slots of this table, and there are no cycles.
bool world_material_valid(const VoxelMaterialDefinition& m) noexcept {
    const auto unit = [](float v) { return v >= 0.0F && v <= 1.0F; };   // false for NaN
    const auto finite3 = [](Float3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    return unit(m.baseColor.x) && unit(m.baseColor.y) && unit(m.baseColor.z) && unit(m.baseColor.w) && finite3(m.emissive) &&
           m.emissive.x >= 0.0F && m.emissive.y >= 0.0F && m.emissive.z >= 0.0F && unit(m.metallic) && unit(m.roughness) &&
           unit(m.specular) && unit(m.clearCoat) && unit(m.clearCoatRoughness) && m.layers.size() <= kMaximumVoxelMaterialLayers &&
           std::all_of(m.layers.begin(), m.layers.end(), [&](const VoxelMaterialLayer& l) {
               return unit(l.weight) && static_cast<unsigned>(l.blendMode) <= static_cast<unsigned>(MaterialLayerBlendMode::Additive);
           }) &&
           material_optics_valid(m) && material_sheen_valid(m) && material_iridescence_valid(m) && material_normal_map_valid(m) &&
           material_textures_valid(m) && material_displacement_settings_valid(m) && material_rules_valid(m) &&
           material_surface_detail_valid(m.surfaceDetail) && surface_wear_valid(m.wear);
}
bool world_material_table_valid(const std::vector<VoxelMaterialDefinition>& table, std::string* error) {
    if (table.size() > 256U) { if (error) *error = "material table exceeds 256 entries"; return false; }
    for (std::size_t i = 0; i < table.size(); ++i) {
        for (const VoxelMaterialLayer& layer : table[i].layers)
            if (layer.sourceMaterial >= table.size()) { if (error) *error = "a layer references a missing material slot"; return false; }
        if (!world_material_valid(table[i])) { if (error) *error = "slot " + std::to_string(i) + " has an out-of-range value"; return false; }
    }
    return resolve_voxel_material_layers(table, error).has_value();
}
} // namespace

VoxelMaterialDefinition default_voxel_material(MaterialId id) {
    const float hue = static_cast<float>((static_cast<unsigned>(id) * 47U) % 360U) / 60.0F;
    const float x = 1.0F - std::abs(std::fmod(hue, 2.0F) - 1.0F);
    Float3 rgb{};
    if (hue < 1) rgb = {1, x, 0};
    else if (hue < 2) rgb = {x, 1, 0};
    else if (hue < 3) rgb = {0, 1, x};
    else if (hue < 4) rgb = {0, x, 1};
    else if (hue < 5) rgb = {x, 0, 1};
    else rgb = {1, 0, x};
    VoxelMaterialDefinition m;
    m.name = "default";
    m.baseColor = {0.25F + 0.5F * rgb.x, 0.25F + 0.5F * rgb.y, 0.25F + 0.5F * rgb.z, 1.0F};
    m.roughness = 0.8F;
    return m;
}

bool GameWorld::ensure_object_material_table(GameObjectId id) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) return false;
    Object& object = it->second;
    if (!object.materials.empty()) return true;
    unsigned highest = 0;
    for (const auto& [key, brick] : object.voxels->bricks()) {
        (void)key;
        brick.occupancy().for_each_set([&](std::uint16_t at) { highest = std::max<unsigned>(highest, brick.material(at)); });
    }
    for (unsigned i = 0; i <= highest; ++i) object.materials.push_back(default_voxel_material(static_cast<MaterialId>(i)));
    return true;
}

std::span<const VoxelMaterialDefinition> GameWorld::object_materials(GameObjectId id) const {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) return {};
    return it->second.materials;
}

bool GameWorld::set_object_material(GameObjectId id, std::size_t index, VoxelMaterialDefinition material, std::string* error) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) { if (error) *error = "no voxel object with that id"; return false; }
    if (!ensure_object_material_table(id)) { if (error) *error = "no voxel object with that id"; return false; }
    Object& object = it->second;
    if (index >= object.materials.size()) { if (error) *error = "material slot out of range"; return false; }
    const VoxelMaterialDefinition& old = object.materials[index];
    material.densityKilogramsPerCubicMeter = old.densityKilogramsPerCubicMeter;
    material.structuralStrength = old.structuralStrength;
    material.fractureResistance = old.fractureResistance;
    material.flammability = old.flammability;
    material.thermalConductivity = old.thermalConductivity;
    material.structural = old.structural;
    material.transparent = old.transparent;
    std::vector<VoxelMaterialDefinition> table = object.materials;
    table[index] = std::move(material);
    if (!world_material_table_valid(table, error)) return false;
    object.materials = std::move(table); object.sharedShape = 0U;
    return true;
}

std::optional<std::size_t> GameWorld::add_object_material(GameObjectId id, VoxelMaterialDefinition material, std::string* error) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !ensure_object_material_table(id)) { if (error) *error = "no voxel object with that id"; return std::nullopt; }
    Object& object = it->second;
    std::vector<VoxelMaterialDefinition> table = object.materials;
    table.push_back(std::move(material));
    if (!world_material_table_valid(table, error)) return std::nullopt;
    object.materials = std::move(table); object.sharedShape = 0U;
    return object.materials.size() - 1U;
}

void GameWorld::clear_surface_marks(std::optional<GameObjectId> id) {
    if (id) surfaceMarks_.remove_object(*id);
    else surfaceMarks_.clear();
}

std::optional<std::uint64_t> GameWorld::damage_sphere(GameObjectId id, Float3 worldCenter, float radius) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels) return std::nullopt;
    Object& object = it->second;
    if (!(radius > 0.0F) || !std::isfinite(radius)) return std::nullopt;
    // Clamp after the NaN/non-positive guard: a huge finite radius would otherwise make
    // build_damage_batches walk ~INT32_MAX subvoxel units per axis and never return.
    radius = (std::min)(radius, kMaxDamageSphereRadiusMeters);

    const RigidTransform current = resolve_transform(object);
    const Float3 localMeters = inverse_transform_point(current, worldCenter);
    const Float3 localVoxelUnits = divide_components(localMeters,multiply(object.voxelScale,object.voxelSizeMeters));
    const float radiusVoxelUnits = radius / object.voxelSizeMeters;

    // Keep a complete pre-carve copy so a failed replacement in the common
    // non-fragmenting case does not publish collision that disagrees with art.
    std::unique_ptr<VoxelObject> originalVoxels =
        object.visualOnly ? nullptr : clone_game_voxels(object.voxels.get());
    const RigidTransform originalAuthoredTransform = object.authoredTransform;
    const GameObjectId originalNextId = nextId_;
    const SphereDamageCommand command{localVoxelUnits, radiusVoxelUnits, 0,object.voxelScale};
    const DamageApplyReport report = apply_damage_commands(*object.voxels, {command});
    if (report.removedVoxelCount == 0) return 0U;

    const bool destroyed = object.voxels->occupied_voxel_count() == 0;
    std::vector<GameObjectId> newFragmentIds;
    if (!destroyed && !object.visualOnly) {
        const ConnectivitySnapshot connectivity = build_connectivity_snapshot(*object.voxels);
        if (connectivity.components.size() == 1U) {
            // Rebuilding a one-piece collider is an all-or-nothing edit. Stage
            // the body, then publish geometry/mark/event only after success.
            std::optional<RigidBodyState> oldState;
            if (object.hasBody && object.dynamic) oldState = physics_->state(object.bodyHandle);
            if (object.hasBody && object.dynamic) object.authoredTransform = current;
            if (!rebuild_primary_body(object, oldState)) {
                object.voxels = std::move(originalVoxels);
                object.authoredTransform = originalAuthoredTransform;
                nextId_ = originalNextId;
                return std::nullopt;
            }
            (void)surfaceMarks_.add_crater(id, localMeters, radius);
        } else {
            const auto fragments = fragment_after_damage(id, object);
            if (!fragments) {
                object.voxels = std::move(originalVoxels);
                object.authoredTransform = originalAuthoredTransform;
                nextId_ = originalNextId;
                return std::nullopt;
            }
            newFragmentIds = *fragments;
            // Only after physics accepts the complete split may marks be
            // published. Fragment marks are then clipped to each live piece.
            (void)surfaceMarks_.add_crater(id, localMeters, radius);
            for (const GameObjectId fragmentId : newFragmentIds)
                if (const auto placed = objects_.find(fragmentId); placed != objects_.end())
                    copy_marks_to_fragment(id, fragmentId, placed->second);
            // Spawn callbacks must observe the committed geometry AND crater marks.
            for (const GameObjectId fragmentId : newFragmentIds)
                dispatch_lifecycle({GameLifecycleEventKind::Spawn, fragmentId});
        }
    } else if (!destroyed) {
        // Visual-only geometry never allocates a physics body.
        (void)surfaceMarks_.add_crater(id, localMeters, radius);
    }

    GameDamageEvent event{id, worldCenter, radius, report.removedVoxelCount, destroyed, std::move(newFragmentIds)};
    if (groundFields_) groundFields_->on_damage(event.objectId, event.worldCenter, event.radius);
    for (const DamageListener& listener : damageListeners_) listener(event);

    if (destroyed) (void)destroy_object(id);
    return report.removedVoxelCount;
}

std::optional<std::vector<GameObjectId>> GameWorld::fragment_after_damage(GameObjectId id, Object& object) {
    std::vector<GameObjectId> fragmentIds;
    if (!object.voxels || object.voxels->occupied_voxel_count() == 0) return fragmentIds;
    const ConnectivitySnapshot snapshot = build_connectivity_snapshot(*object.voxels);
    if (snapshot.components.empty()) return fragmentIds;

    std::size_t primaryIndex = 0;
    for (std::size_t index = 1; index < snapshot.components.size(); ++index)
        if (snapshot.components[index].voxelCount > snapshot.components[primaryIndex].voxelCount)
            primaryIndex = index;

    std::vector<std::size_t> detachedComponents;
    for (std::size_t index = 0; index < snapshot.components.size(); ++index)
        if (index != primaryIndex) detachedComponents.push_back(index);
    if (detachedComponents.size() > kMaxFragmentsPerDamageCall) {
        std::sort(detachedComponents.begin(), detachedComponents.end(), [&](std::size_t a, std::size_t b) {
            if (snapshot.components[a].voxelCount != snapshot.components[b].voxelCount)
                return snapshot.components[a].voxelCount > snapshot.components[b].voxelCount;
            return a < b;
        });
        detachedComponents.resize(kMaxFragmentsPerDamageCall);
        std::sort(detachedComponents.begin(), detachedComponents.end());
    }

    std::optional<RigidBodyState> parentState;
    if (object.hasBody && object.dynamic) parentState = physics_->state(object.bodyHandle);
    if (object.hasBody && object.dynamic) object.authoredTransform = resolve_transform(object);

    std::vector<SplitPlan> plans;
    std::vector<std::uint64_t> detachedIds;
    for (const std::size_t index : detachedComponents) {
        const auto plan = build_split_plan(*object.voxels, snapshot, index);
        if (!plan) return std::nullopt;  // stale geometry: caller restores entire edit
        plans.push_back(*plan);
        detachedIds.push_back(allocate_id());
    }
    auto detachedPieces = commit_split_plans(*object.voxels, plans, detachedIds);
    if (detachedPieces.size() != plans.size()) return std::nullopt;

    struct StagedFragment {
        std::unique_ptr<VoxelObject> voxels;
        RigidBodyHandle handle{kInvalidRigidBodyHandle};
        Float3 localCenter{};
    };
    std::vector<StagedFragment> staged;
    staged.reserve(std::min<std::size_t>(detachedPieces.size(), debrisLimit_));
    const auto rollbackBodies = [&]() {
        for (auto& entry : staged)
            if (entry.handle != kInvalidRigidBodyHandle) (void)physics_->destroy_body(entry.handle);
    };
    for (auto& piece : detachedPieces) {
        if (!piece) { rollbackBodies(); return std::nullopt; }
        // A zero debris cap deliberately discards disconnected debris, retaining
        // the same policy as the previous implementation.
        if (staged.size() >= debrisLimit_) continue;
        auto voxels = std::make_unique<VoxelObject>(std::move(*piece));
        Float3 localCenter{};
        std::string buildError;
        auto desc = build_dynamic_body_desc(
            *voxels, object.authoredTransform, object.voxelSizeMeters,
            object.massTable, object.densityQuantumKilogramsPerCubicMeter,
            false, &localCenter, &buildError, object.voxelScale);
        if (!desc) { rollbackBodies(); return std::nullopt; }
        if (parentState) {
            desc->linearVelocity = inherited_child_center_of_mass_velocity(
                parentState->linearVelocity, parentState->angularVelocity,
                parentState->currentTransform.position, desc->transform.position);
            desc->angularVelocity = parentState->angularVelocity;
        }
        const RigidBodyHandle handle = physics_->create_body(*desc);
        if (handle == kInvalidRigidBodyHandle) { rollbackBodies(); return std::nullopt; }
        staged.push_back({std::move(voxels),handle,localCenter});
    }

    // Publish the primary replacement only after ALL staged fragments exist.
    // Its helper creates the new body before destroying the old one.
    if (!rebuild_primary_body(object,parentState)) {
        rollbackBodies();
        return std::nullopt;
    }

    // At this point physics and voxels are committed. Debris retirement can now
    // occur without compromising failure atomicity on the previous body.
    for (auto& entry : staged) {
        while (debris_count() >= debrisLimit_ && retire_oldest_debris(id)) {}
        if (debris_count() >= debrisLimit_) {
            (void)physics_->destroy_body(entry.handle);
            continue;
        }
        Object fragmentObject;
        fragmentObject.name = object.name + "_fragment";
        fragmentObject.tags = object.tags;
        fragmentObject.groups = object.groups;
        fragmentObject.layer = object.layer;
        fragmentObject.components = object.components;
        fragmentObject.authoredTransform = object.authoredTransform;
        fragmentObject.voxelSizeMeters = object.voxelSizeMeters;
        fragmentObject.voxelScale = object.voxelScale;
        fragmentObject.voxels = std::move(entry.voxels);
        fragmentObject.dynamic = true;
        fragmentObject.structural = false;
        fragmentObject.debris = true;
        fragmentObject.debrisSequence = nextDebrisSequence_++;
        fragmentObject.densityQuantumKilogramsPerCubicMeter = object.densityQuantumKilogramsPerCubicMeter;
        fragmentObject.massTable = object.massTable;
        fragmentObject.materials = object.materials;
        fragmentObject.crystals = object.crystals;
        fragmentObject.hasBody = true;
        fragmentObject.bodyHandle = entry.handle;
        fragmentObject.localCenterOfMassMeters = entry.localCenter;
        fragmentObject.source = object.source;
        if (fragmentObject.source) fragmentObject.source->derived = true;

        const GameObjectId fragmentId = allocate_id();
        fragmentObject.id = fragmentId;
        synchronize_membership_component(fragmentObject);
        objects_.emplace(fragmentId, std::move(fragmentObject));
        fragmentIds.push_back(fragmentId);
    }
    return fragmentIds;
}

bool GameWorld::rebuild_primary_body(Object& object, const std::optional<RigidBodyState>& parentState) {
    // Do not remove the previous body until a replacement has been accepted.
    // Otherwise a backend allocation/validation failure makes the entire
    // surviving object fall through the world after one damage operation.
    if (!object.voxels || object.voxels->occupied_voxel_count() == 0) return false;
    RigidBodyHandle replacement = kInvalidRigidBodyHandle;
    Float3 replacementLocalCom = object.localCenterOfMassMeters;
    if (object.dynamic) {
        std::string buildError;
        std::optional<RigidBodyCreateDesc> desc = build_dynamic_body_desc(
            *object.voxels, object.authoredTransform, object.voxelSizeMeters,
            object.massTable, object.densityQuantumKilogramsPerCubicMeter,
            object.structural, &replacementLocalCom, &buildError, object.voxelScale);
        if (!desc) return false;
        if (parentState) {
            desc->linearVelocity = inherited_child_center_of_mass_velocity(
                parentState->linearVelocity, parentState->angularVelocity,
                parentState->currentTransform.position, desc->transform.position);
            desc->angularVelocity = parentState->angularVelocity;
        }
        replacement = physics_->create_body(*desc);
    } else {
        const std::vector<VoxelBox> boxes = build_merged_object_box_proxy(*object.voxels);
        if (boxes.empty()) return false;
        StaticRigidBodyCreateDesc desc;
        desc.transform = object.authoredTransform;
        desc.collisionClass = RigidBodyCollisionClass::Full;
        desc.boxes.reserve(boxes.size());
        for (const VoxelBox& box : boxes)
            desc.boxes.push_back(voxel_box_to_solver_box(
                box, object.voxelSizeMeters, object.voxelScale));
        if (!validate_static_rigid_body_desc(desc)) return false;
        replacement = physics_->create_static_body(desc);
    }
    if (replacement == kInvalidRigidBodyHandle) return false;
    const bool hadOld = object.hasBody;
    const RigidBodyHandle old = object.bodyHandle;
    object.hasBody = true;
    object.bodyHandle = replacement;
    object.localCenterOfMassMeters = replacementLocalCom;
    if (hadOld) (void)physics_->destroy_body(old);
    return true;
}

std::optional<GameRaycastHit> GameWorld::raycast(Float3 worldOrigin, Float3 worldDirection, float maxDistance) const {
    if (!(maxDistance > 0.0F) || !std::isfinite(maxDistance) ||
        !(length_squared(worldDirection) > 1.0e-12F)) return std::nullopt;
    std::optional<GameRaycastHit> best;
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    const Float3 normalizedDirection = normalize(worldDirection);
#endif
    for (const auto& [id, object] : objects_) {
        if (!object.enabled || object.visualOnly) continue; // disabled entities and visual-only geometry do not collide
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
        if (const DeformableCollisionProxy* proxy = deformables_->collision_proxy(id)) {
            std::optional<DeformableRayHit> deformableHit;
            for (const auto& triangle : proxy->surfaceTriangles) {
                if (triangle[0] >= proxy->particles.size() || triangle[1] >= proxy->particles.size() ||
                    triangle[2] >= proxy->particles.size()) continue;
                const auto hit = ray_triangle_deformable(
                    worldOrigin, normalizedDirection, proxy->particles[triangle[0]],
                    proxy->particles[triangle[1]], proxy->particles[triangle[2]], maxDistance);
                if (hit && (!deformableHit || hit->distance < deformableHit->distance)) deformableHit = hit;
            }
            if (proxy->surfaceTriangles.empty()) {
                for (std::size_t vertex = 0U; vertex < proxy->particles.size(); ++vertex) {
                    const float particleRadius = vertex < proxy->radii.size() ? proxy->radii[vertex] : 0.01F;
                    const auto hit = ray_sphere_deformable(
                        worldOrigin, normalizedDirection, proxy->particles[vertex], particleRadius, maxDistance);
                    if (hit && (!deformableHit || hit->distance < deformableHit->distance)) deformableHit = hit;
                }
            }
            if (deformableHit && (!best || deformableHit->distance < best->distance))
                best = GameRaycastHit{id, add(worldOrigin, multiply(normalizedDirection, deformableHit->distance)),
                                      deformableHit->normal, deformableHit->distance, 0U};
        }
#endif
        const RigidTransform current = resolve_transform(object);
        if (object.rig) {
            const auto rigHit = object.rig->raycast(inverse_transform_point(current, worldOrigin),
                                                    inverse_transform_vector(current, worldDirection), maxDistance);
            if (rigHit && (!best || rigHit->distance < best->distance)) {
                const auto& materials = object.polygon->materials;
                const auto material = std::find_if(materials.begin(), materials.end(), [&](const auto& m) { return m.name == rigHit->material; });
                best = GameRaycastHit{id, transform_point(current, rigHit->position), transform_vector(current, rigHit->normal), rigHit->distance,
                                      static_cast<MaterialId>(std::min<std::ptrdiff_t>(material - materials.begin(), 255)),
                                      object.rig->model().skeleton.bones[rigHit->bone].name};
            }
            continue;
        }
        if (object.polygon && object.polygonBvh) {
            const Float3 localOrigin = inverse_transform_point(current, worldOrigin);
            const Float3 localDirection = normalize(inverse_transform_vector(current, worldDirection));
            const auto polygonHit = object.polygonBvh->raycast(localOrigin, localDirection, maxDistance);
            if (polygonHit && (!best || polygonHit->distance < best->distance)) {
                best = GameRaycastHit{id, transform_point(current, polygonHit->position),
                                      transform_vector(current, polygonHit->normal), polygonHit->distance,
                                      static_cast<MaterialId>(std::min<std::uint32_t>(polygonHit->materialIndex, 255U))};
            }
        }
        if (!object.voxels) continue;
        const auto hit = raycast_voxels_scaled(*object.voxels,current,
            multiply(object.voxelScale,object.voxelSizeMeters),worldOrigin,worldDirection,maxDistance);
        if (!hit) continue;
        const float distanceMeters = hit->objectHit.distance;
        if (best && distanceMeters >= best->distance) continue;
        best = GameRaycastHit{
            id,
            hit->worldPosition,
            hit->worldNormal,
            distanceMeters,
            hit->objectHit.material, {}, hit->objectHit.voxel, hit->objectHit.normal};
    }
    return best;
}

std::vector<GameObjectId> GameWorld::sphere_overlap(Float3 worldCenter, float radius) const {
    std::vector<GameObjectId> result;
    if (!(radius > 0.0F) || !std::isfinite(radius)) return result;
    const float radiusSquared = radius * radius;
    for (const auto& [id, object] : objects_) {
        if (!object.enabled || object.visualOnly) continue; // disabled entities and visual-only geometry do not collide
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
        if (const DeformableCollisionProxy* proxy = deformables_->collision_proxy(id)) {
            bool overlaps{};
            for (std::size_t vertex = 0U; vertex < proxy->particles.size(); ++vertex) {
                const float particleRadius = vertex < proxy->radii.size() ? proxy->radii[vertex] : 0.01F;
                const float combined = radius + particleRadius;
                if (length_squared(subtract(proxy->particles[vertex], worldCenter)) <= combined * combined) {
                    overlaps = true; break;
                }
            }
            if (overlaps) result.push_back(id);
        }
#endif
        const RigidTransform current = resolve_transform(object);
        if (object.polygon && object.polygonBvh) {
            const Float3 localCenter = inverse_transform_point(current, worldCenter);
            if (object.polygonBvh->sphere_overlap(localCenter, radius)) result.push_back(id);
        }
        if (!object.voxels) continue;
        // Testing in the object's own local frame (sphere center transformed in, box already
        // axis-aligned there) is an exact sphere-vs-oriented-box test, not an axis-aligned-
        // world-box approximation that would over- or under-report near a rotated object.
        const Float3 localCenter = inverse_transform_point(current, worldCenter);
        bool overlaps = false;
        for (const VoxelBox& box : build_merged_object_box_proxy(*object.voxels)) {
            const SolverBox solverBox = voxel_box_to_solver_box(box, object.voxelSizeMeters,object.voxelScale);
            const Float3 boxMin = subtract(solverBox.center, solverBox.halfExtents);
            const Float3 boxMax = add(solverBox.center, solverBox.halfExtents);
            const Float3 closest{
                std::clamp(localCenter.x, boxMin.x, boxMax.x),
                std::clamp(localCenter.y, boxMin.y, boxMax.y),
                std::clamp(localCenter.z, boxMin.z, boxMax.z)};
            if (length_squared(subtract(localCenter, closest)) <= radiusSquared) { overlaps = true; break; }
        }
        if (overlaps) result.push_back(id);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}


std::optional<GameCapsuleHit> GameWorld::capsule_sweep(
    const Capsule& worldCapsule, Float3 worldDisplacement, GameObjectId ignoreObject) const {
    if (!(worldCapsule.radius > 0.0F) || !std::isfinite(worldCapsule.radius) ||
        !std::isfinite(worldDisplacement.x) || !std::isfinite(worldDisplacement.y) ||
        !std::isfinite(worldDisplacement.z)) return std::nullopt;
    std::optional<GameCapsuleHit> best;
    for (const auto& [id, object] : objects_) {
        if (!object.enabled || object.visualOnly) continue; // disabled entities and visual-only geometry do not collide
        if (id == ignoreObject || (!object.voxels && !object.polygon)) continue;
        const RigidTransform current = resolve_transform(object);
        std::optional<CapsuleSweepHit> hit;
        if (object.voxels) {
            hit = sweep_capsule_conservative(*object.voxels,current,worldCapsule,worldDisplacement,
                multiply(object.voxelScale,object.voxelSizeMeters));
        } else if (object.polygon && object.polygonBvh) {
            hit = sweep_polygon_capsule(*object.polygonBvh, current, worldCapsule, worldDisplacement);
        }
        if (!hit) continue;
        if (best && (hit->time > best->time + 1.0e-7F ||
                     (std::abs(hit->time - best->time) <= 1.0e-7F && id >= best->objectId))) continue;
        best = GameCapsuleHit{
            id, hit->time, hit->worldPosition,
            hit->worldNormal, hit->material, object.dynamic};
    }
    return best;
}

bool GameWorld::capsule_overlaps(const Capsule& worldCapsule, GameObjectId ignoreObject) const {
    for (const auto& [id, object] : objects_) {
        if (!object.enabled || object.visualOnly) continue; // disabled entities and visual-only geometry do not collide
        if (id == ignoreObject) continue;
        const RigidTransform current = resolve_transform(object);
        if (object.voxels) {
            if (capsule_overlaps_voxels(*object.voxels,current,worldCapsule,
                multiply(object.voxelScale,object.voxelSizeMeters))) return true;
        } else if (object.polygon && object.polygonBvh &&
                   polygon_capsule_overlap(*object.polygonBvh, current, worldCapsule)) return true;
    }
    return false;
}

GameCapsuleDepenetration GameWorld::depenetrate_capsule(
    Capsule& worldCapsule, GameObjectId ignoreObject, std::size_t maximumIterations,
    float skinMeters) const {
    GameCapsuleDepenetration result;
    for (std::size_t outer = 0; outer < maximumIterations; ++outer) {
        Float3 best{};
        float bestLength = std::numeric_limits<float>::infinity();
        bool found = false;
        GameObjectId bestObject = std::numeric_limits<GameObjectId>::max();
        for (const auto& [id, object] : objects_) {
            if (!object.enabled || object.visualOnly) continue; // disabled entities and visual-only geometry do not collide
            if (id == ignoreObject || (!object.voxels && !object.polygon)) continue;
            const RigidTransform current = resolve_transform(object);
            Float3 correction{};
            bool penetrated = false;
            if (object.voxels) {
                std::size_t iterations{};
                correction = depenetrate_capsule_conservative(*object.voxels,current,worldCapsule,1U,
                    (std::max)(0.0F,skinMeters),&iterations,multiply(object.voxelScale,object.voxelSizeMeters));
                penetrated = iterations > 0U;
            } else if (object.polygonBvh) {
                const auto contact = polygon_capsule_contact_world(
                    *object.polygonBvh, current, worldCapsule);
                if (contact && contact->penetration > 0.0F) {
                    correction = multiply(
                        contact->normal, contact->penetration + (std::max)(0.0F, skinMeters));
                    penetrated = true;
                }
            }
            const float correctionLength = length_squared(correction);
            if (penetrated && correctionLength > 0.0F &&
                (correctionLength < bestLength - 1.0e-10F ||
                 (std::abs(correctionLength - bestLength) <= 1.0e-10F && id < bestObject))) {
                best = correction;
                bestLength = correctionLength;
                bestObject = id;
                found = true;
            }
        }
        if (!found) break;
        worldCapsule = move_capsule(worldCapsule, best);
        result.correction = add(result.correction, best);
        ++result.iterations;
    }
    return result;
}

std::optional<MovingRigidTransform> GameWorld::moving_transform(GameObjectId id) const {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return std::nullopt;
    const Object& object = it->second;
    if (!object.hasBody || !object.dynamic) return MovingRigidTransform{object.authoredTransform, object.authoredTransform};
    const auto state = physics_->state(object.bodyHandle);
    if (!state) return std::nullopt;
    const auto toObjectFrame = [&](const RigidTransform& bodyTransform) {
        return make_rigid_transform(
            subtract(bodyTransform.position, rotate(bodyTransform.rotation, object.localCenterOfMassMeters)),
            bodyTransform.rotation);
    };
    return MovingRigidTransform{toObjectFrame(state->previousTransform), toObjectFrame(state->currentTransform)};
}

std::optional<Float3> GameWorld::velocity_at_point(GameObjectId id, Float3 worldPoint) const {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.hasBody || !it->second.dynamic) return std::nullopt;
    const auto state = physics_->state(it->second.bodyHandle);
    if (!state) return std::nullopt;
    return add(state->linearVelocity,
        cross_product(state->angularVelocity, subtract(worldPoint, state->currentTransform.position)));
}

bool GameWorld::is_dynamic(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    return it != objects_.end() && it->second.dynamic;
}

void GameWorld::set_action_pressed(const std::string& action, bool pressed) { actionStates_[action] = pressed; }
bool GameWorld::is_action_pressed(const std::string& action) const {
    const auto it = actionStates_.find(action);
    return it != actionStates_.end() && it->second;
}
void GameWorld::set_axis(const std::string& axis, float value) { axisStates_[axis] = value; }
float GameWorld::get_axis(const std::string& axis) const {
    const auto it = axisStates_.find(axis);
    return it == axisStates_.end() ? 0.0F : it->second;
}

GameWorld::TimerId GameWorld::schedule_once(float secondsFromNow, std::function<void()> callback) {
    const TimerId id = nextTimerId_++;
    timers_.push_back({id, saturating_time_add(tickCount_, timer_ticks(secondsFromNow, fixedDeltaSeconds_)), 0U, 0U, tickCount_, 1U, false, std::move(callback)});
    return id;
}

GameWorld::TimerId GameWorld::schedule_repeating(float intervalSeconds, std::function<void()> callback) {
    const TimerId id = nextTimerId_++;
    const float interval = (std::max)(1.0F / 1000.0F, intervalSeconds);
    timers_.push_back({id, saturating_time_add(tickCount_, timer_ticks(interval, fixedDeltaSeconds_)), timer_ticks(interval, fixedDeltaSeconds_), authored_interval_nanoseconds(interval), tickCount_, 1U, false, std::move(callback)});
    return id;
}

bool GameWorld::cancel_timer(TimerId id) {
    for (Timer& timer : timers_) {
        if (timer.id == id && !timer.cancelled) { timer.cancelled = true; return true; }
    }
    return false;
}

bool GameWorld::has_timer(TimerId id) const noexcept {
    for (const Timer& timer : timers_)
        if (timer.id == id && !timer.cancelled) return true;
    return false;
}

std::vector<GameWorld::TimerId> GameWorld::unbound_timer_ids() const {
    std::vector<TimerId> ids;
    for (const Timer& timer : timers_)
        if (!timer.cancelled && !timer.callback) ids.push_back(timer.id);
    return ids;
}

bool GameWorld::bind_restored_timer(TimerId id, std::function<void()> callback) {
    if (!callback) return false;
    for (Timer& timer : timers_) {
        if (timer.id != id || timer.cancelled) continue;
        if (timer.callback) return false;
        timer.callback = std::move(callback);
        return true;
    }
    return false;
}

std::size_t GameWorld::drop_unbound_timers() {
    std::size_t dropped = 0U;
    for (Timer& timer : timers_) {
        if (!timer.cancelled && !timer.callback) { timer.cancelled = true; ++dropped; }
    }
    std::erase_if(timers_, [](const Timer& timer) { return timer.cancelled; });
    return dropped;
}

GameObjectPoolId GameWorld::register_pool(GameObjectPoolDesc desc, std::string* error) {
    const auto fail = [&](std::string message) {
        if (error) *error = std::move(message);
        return kInvalidGameObjectPoolId;
    };
    if (!membership_name_is_valid(desc.name)) return fail("pool name is invalid");
    if (desc.capacity == 0U || desc.capacity > 100000U) return fail("pool capacity is out of range");
    for (const auto& [id, pool] : pools_) {
        (void)id;
        if (pool.name == desc.name) return fail("pool name is already registered");
    }
    Pool pool;
    pool.id = nextPoolId_++;
    pool.name = std::move(desc.name);
    pool.prototype = std::move(desc.prototype);
    pool.capacity = desc.capacity;
    pool.freeIds.reserve(pool.capacity);
    for (std::size_t slot = 0; slot < pool.capacity; ++slot) pool.freeIds.push_back(allocate_id());
    std::sort(pool.freeIds.begin(), pool.freeIds.end(), std::greater<>());
    const GameObjectPoolId id = pool.id;
    pools_.emplace(id, std::move(pool));
    return id;
}

GameObjectId GameWorld::acquire_from_pool(
    GameObjectPoolId poolId, const RigidTransform& transformValue, std::string* error) {
    auto poolIt = pools_.find(poolId);
    if (poolIt == pools_.end()) { if (error) *error = "object pool does not exist"; return kInvalidGameObjectId; }
    Pool& pool = poolIt->second;
    if (pool.freeIds.empty()) { if (error) *error = "object pool is exhausted"; return kInvalidGameObjectId; }
    const GameObjectId id = pool.freeIds.back();
    pool.freeIds.pop_back();
    GameObjectDesc desc = pool.prototype;
    desc.transform = transformValue;
    Component marker;
    marker.id = 1U;
    for (const Component& existing : desc.components) marker.id = (std::max)(marker.id, existing.id + 1U);
    marker.type = "dve.pool_member";
    marker.properties.emplace("pool", pool.name);
    marker.properties.emplace("slot", static_cast<std::int64_t>(id));
    desc.components.push_back(std::move(marker));
    const GameObjectId created = create_object_internal(std::move(desc), id, false, error);
    if (created == kInvalidGameObjectId) {
        pool.freeIds.push_back(id);
        std::sort(pool.freeIds.begin(), pool.freeIds.end(), std::greater<>());
        return created;
    }
    pool.activeIds.insert(id);
    objectPools_[id] = poolId;
    dispatch_lifecycle({GameLifecycleEventKind::PoolAcquire, id, kInvalidGameObjectId,
                        kInvalidComponentId, {}, pool.name});
    dispatch_lifecycle({GameLifecycleEventKind::Spawn, id});
    return id;
}

bool GameWorld::release_to_pool(GameObjectId id, std::string* error) {
    const auto owner = objectPools_.find(id);
    if (owner == objectPools_.end()) { if (error) *error = "object is not owned by a pool"; return false; }
    auto poolIt = pools_.find(owner->second);
    if (poolIt == pools_.end()) { if (error) *error = "object pool no longer exists"; return false; }
    Pool& pool = poolIt->second;
    dispatch_lifecycle({GameLifecycleEventKind::PoolRelease, id, kInvalidGameObjectId,
                        kInvalidComponentId, {}, pool.name});
    dispatch_lifecycle({GameLifecycleEventKind::Disable, id});
    if (!destroy_object_internal(id, false)) { if (error) *error = "pooled object no longer exists"; return false; }
    pool.activeIds.erase(id);
    objectPools_.erase(owner);
    pool.freeIds.push_back(id);
    std::sort(pool.freeIds.begin(), pool.freeIds.end(), std::greater<>());
    return true;
}

std::size_t GameWorld::pool_available(GameObjectPoolId poolId) const noexcept {
    const auto it = pools_.find(poolId);
    return it == pools_.end() ? 0U : it->second.freeIds.size();
}

void GameWorld::on_tick(TickListener listener) {
    if (listener) tickListeners_.push_back(std::make_shared<TickListener>(std::move(listener)));
}
void GameWorld::on_damage(DamageListener listener) { damageListeners_.push_back(std::move(listener)); }
void GameWorld::on_destroyed(DestroyListener listener) { destroyListeners_.push_back(std::move(listener)); }
void GameWorld::on_lifecycle(LifecycleListener listener) { lifecycleListeners_.push_back(std::move(listener)); }

void GameWorld::tick(float fixedDeltaSeconds) {
    if (!(fixedDeltaSeconds > 0.0F) || !std::isfinite(fixedDeltaSeconds) || inTick_) return;
    struct TickGuard { bool& flag; ~TickGuard() { flag = false; } } guard{inTick_};
    inTick_ = true;
    presentationPrevious_.clear();
    for (const auto& [id, object] : objects_) presentationPrevious_.emplace(id, resolve_transform(object));
    for (auto& [id, object] : objects_) if (object.rig) object.rig->remember_pose();
    // This compiled serial schedule owns all mutations. Lua/timer/listener callbacks stay
    // exclusive; the JobSystem handles nested work without changing this phase order.
    std::size_t slot = 0;
    for (const auto& phase : kWorldTickSchedule) {
        const auto began = std::chrono::steady_clock::now();
        switch (phase.phase) {
        case WorldTickPhase::Clock: advance_world_clock(fixedDeltaSeconds); break;
        case WorldTickPhase::Timers: dispatch_timers(); break;
        case WorldTickPhase::Destruction: process_pending_destruction(); break;
        case WorldTickPhase::Physics: step_physics(fixedDeltaSeconds); break;
        case WorldTickPhase::Animation: evaluate_animation(fixedDeltaSeconds); break;
        case WorldTickPhase::RootMotion: apply_root_motion(); break;
        case WorldTickPhase::Gameplay: step_gameplay(fixedDeltaSeconds); break;
        case WorldTickPhase::SecondaryMotion: step_secondary_motion(fixedDeltaSeconds); break;
        case WorldTickPhase::Listeners:
            cameras_->tick_sequences(fixedDeltaSeconds);
            if (!framePresentation_) update_presentation(fixedDeltaSeconds);
            dispatch_tick_listeners(fixedDeltaSeconds); break;
        }
        tickPhaseMs_[slot++] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    }
}

void GameWorld::advance_world_clock(float fixedDeltaSeconds) {
    if (fixedDeltaSeconds != fixedDeltaSeconds_) {
        // Compatibility for embedders choosing their fixed rate on the first step.
        // A rate change rebases remaining deadlines and elapsed ticks once, never each frame.
        for (auto& timer : timers_) {
            const auto remaining = timer.fireAtTick > tickCount_ ? timer.fireAtTick - tickCount_ : 0U;
            timer.fireAtTick = timer_ticks(double(remaining) * fixedDeltaSeconds_, fixedDeltaSeconds);
            if (timer.intervalTicks) timer.intervalTicks = timer_ticks(double(timer.intervalTicks) * fixedDeltaSeconds_, fixedDeltaSeconds);
            timer.originTick=timer_ticks(double(timer.originTick)*fixedDeltaSeconds_,fixedDeltaSeconds);
        }
        const auto rebased = timer_ticks(elapsed_seconds(), fixedDeltaSeconds);
        for (auto& timer : timers_) timer.fireAtTick = saturating_time_add(timer.fireAtTick, rebased);
        tickCount_ = rebased;
        fixedDeltaSeconds_ = fixedDeltaSeconds;
    }
    tickCount_ = saturating_time_add(tickCount_, 1U);
    if (groundFields_) {
        groundFields_->set_now(groundOffset_ + static_cast<std::uint64_t>(elapsed_seconds()));
        auto& tr=transition_;
        if (tr.active && tr.elapsed<tr.duration) {
            tr.elapsed=std::min(tr.duration,tr.elapsed+fixedDeltaSeconds);
            const float t=tr.elapsed/tr.duration;
            const float weight=t*t*(3.F-2.F*t);
            auto mix=[weight](auto a,auto b) {
                return static_cast<decltype(a)>(std::lround(a+(b-a)*weight));
            };
            tr.current={groundFields_->now(),mix(tr.from.rain,tr.target.rain),
                        mix(tr.from.snowfall,tr.target.snowfall),mix(tr.from.airCelsius,tr.target.airCelsius),
                        mix(tr.from.sun,tr.target.sun)};
            groundFields_->set_weather(GroundAdapter(*this), tr.current);
        }
        groundFields_->tick(GroundAdapter(*this), {});
    }

}
void GameWorld::dispatch_timers() {
    // Snapshot due timers before firing any of them: a callback firing a timer can itself
    // schedule new timers (very common: "every 2s, wait 0.5s, then..."), and those must not
    // be eligible to fire within this same tick.
    std::vector<std::function<void()>> due;
    for (Timer& timer : timers_) {
        if (timer.cancelled || !timer.callback || timer.fireAtTick > tickCount_) continue;
        due.push_back(timer.callback);
        if (timer.intervalTicks > 0U) {
            timer.releaseIndex = saturating_time_add(timer.releaseIndex,1U);
            timer.fireAtTick = repeating_deadline(timer.originTick,timer.intervalNanoseconds,timer.releaseIndex,fixedDeltaSeconds_);
        }
        else timer.cancelled = true;
    }
    std::erase_if(timers_, [](const Timer& timer) { return timer.cancelled; });
    for (const auto& callback : due) callback();

}
void GameWorld::step_physics(float fixedDeltaSeconds) {
    // Bodies can be replaced between ticks (damage, brick edits, fragments), so re-assert the
    // parent/child contact filters before stepping; this is a no-op when nothing changed.
    update_attachment_collision_filters();
    physics_->step(fixedDeltaSeconds);
#if defined(DVE_ENABLE_DEFORMABLE_RUNTIME)
    lastDeformableTelemetry_ = deformables_->tick(fixedDeltaSeconds);
#endif
}
void GameWorld::evaluate_animation(float fixedDeltaSeconds) {
    animationControllers_->tick(fixedDeltaSeconds);
    animation_->tick(fixedDeltaSeconds);
    controlRigs_->evaluate_all();
    for (const std::uint64_t objectId : ragdolls_->object_ids()) {
        const auto world = transform(objectId);
        if (world) (void)ragdolls_->tick(objectId, fixedDeltaSeconds, *world, nullptr);
    }
    for (auto& [id, object] : objects_) {
        if (!object.rig) continue;
        if (const LocalPose* pose = animation_->local_pose(id)) object.rig->set_base_pose(*pose);
        object.rig->tick(fixedDeltaSeconds, transform(id).value_or(RigidTransform{}));
    }
}
void GameWorld::apply_root_motion() {
    for (const std::uint64_t objectId : animation_->root_motion_objects()) {
        const auto delta = animation_->consume_root_motion(objectId);
        if (ragdolls_->owns_pose(objectId)) continue;
        const auto current = transform(objectId);
        if (!delta || !current) continue;
        const RigidTransform updated = compose_rigid_transforms(
            *current, make_rigid_transform(delta->translation, delta->rotation));
        if (gameplay_->has_character(objectId)) {
            (void)gameplay_->queue_root_motion(objectId, subtract(updated.position, current->position));
        } else {
            (void)set_position(objectId, updated.position);
        }
        (void)set_rotation(objectId, updated.rotation);
    }
}
void GameWorld::step_gameplay(float fixedDeltaSeconds) {
    synchronize_attached_bodies();
    gameplay_->fixed_update(fixedDeltaSeconds);
}
void GameWorld::step_secondary_motion(float fixedDeltaSeconds) {
    step_shards(fixedDeltaSeconds);
#if defined(DVE_ENABLE_CPU_HAIR)
    for (const CpuHairOwnerId owner : cpuHair_->owner_span()) {
        const auto worldTransform = transform(owner);
        if (worldTransform) (void)cpuHair_->set_root_transform(owner, *worldTransform);
    }
    lastCpuHairTelemetry_ = cpuHair_->tick(fixedDeltaSeconds);
#endif
}
void GameWorld::dispatch_tick_listeners(float fixedDeltaSeconds) {
    const auto listeners = tickListeners_; // registrations made by callbacks start next tick
    for (const auto& listener : listeners) (*listener)(fixedDeltaSeconds);
}
void GameWorld::update_presentation(float frameDeltaSeconds,float interpolationAlpha) {
    if (!(frameDeltaSeconds >= 0.0F) || !std::isfinite(frameDeltaSeconds)) return;
    cameras_->update_presentation(*this, frameDeltaSeconds,interpolationAlpha);
    uiRuntime_->rebuild();
}
std::optional<RigidTransform> GameWorld::presentation_transform(GameObjectId id,float alpha) const {
    const auto current=transform(id);
    if(!current) return std::nullopt;
    const auto previous=presentationPrevious_.find(id);
    return previous==presentationPrevious_.end() ? current : std::optional<RigidTransform>(
        interpolate_rigid_transform(previous->second,*current,std::isfinite(alpha) ? std::clamp(alpha,0.0F,1.0F) : 1.0F));
}
void GameWorld::reset_presentation_history() noexcept {
    presentationPrevious_.clear();
    for (auto& [id, object] : objects_) if (object.rig) object.rig->forget_previous_pose();
}

// --- Save games -----------------------------------------------------------------------------

namespace {

constexpr std::uint64_t kStateFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kStateFnvPrime = 1099511628211ULL;

void state_hash_bytes(std::uint64_t& hash, const void* data, std::size_t size) noexcept {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= kStateFnvPrime;
    }
}
template <class T>
void state_hash_value(std::uint64_t& hash, const T& value) noexcept {
    static_assert(std::is_trivially_copyable_v<T>);
    state_hash_bytes(hash, &value, sizeof(T));
}
void state_hash_string(std::uint64_t& hash, std::string_view text) noexcept {
    state_hash_value(hash, static_cast<std::uint64_t>(text.size()));
    state_hash_bytes(hash, text.data(), text.size());
}
void state_hash_float3(std::uint64_t& hash, Float3 value) noexcept {
    state_hash_value(hash, value.x); state_hash_value(hash, value.y); state_hash_value(hash, value.z);
}
void state_hash_transform(std::uint64_t& hash, const RigidTransform& value) noexcept {
    state_hash_float3(hash, value.position);
    state_hash_value(hash, value.rotation.x); state_hash_value(hash, value.rotation.y);
    state_hash_value(hash, value.rotation.z); state_hash_value(hash, value.rotation.w);
}
void state_hash_material(std::uint64_t& hash, const VoxelMaterialDefinition& m) noexcept {
    state_hash_string(hash, m.name);
    state_hash_value(hash, m.baseColor.x); state_hash_value(hash, m.baseColor.y);
    state_hash_value(hash, m.baseColor.z); state_hash_value(hash, m.baseColor.w);
    state_hash_float3(hash, m.emissive);
    state_hash_value(hash, m.metallic); state_hash_value(hash, m.roughness); state_hash_value(hash, m.specular);
    state_hash_value(hash, m.shadingModel); state_hash_value(hash, m.blendMode);
    state_hash_value(hash, m.subsurfaceScatterDistanceMeters); state_hash_float3(hash, m.subsurfaceColor);
    state_hash_value(hash, m.clearCoat); state_hash_value(hash, m.clearCoatRoughness);
    state_hash_float3(hash, m.foliageColor);
    state_hash_value(hash, m.foliageTransmittance); state_hash_value(hash, m.foliageWrap);
    state_hash_value(hash, static_cast<std::uint64_t>(m.layers.size()));
    for (const VoxelMaterialLayer& layer : m.layers) {
        state_hash_value(hash, layer.sourceMaterial); state_hash_value(hash, layer.weight);
        state_hash_value(hash, layer.blendMode); state_hash_value(hash, layer.enabled);
    }
    if (material_has_optics(m)) {   // only then, so older state hashes stay the same
        if (material_has_transmission_anisotropy(m)) {
            state_hash_value(hash, m.transmissionAnisotropy);
            state_hash_value(hash, m.transmissionRotationDegrees);
        }
        state_hash_value(hash, m.transmission); state_hash_value(hash, m.indexOfRefraction);
        state_hash_float3(hash, m.attenuationColor); state_hash_value(hash, m.attenuationDistanceMeters);
    }
    if (material_has_sheen(m)) {   // likewise
        state_hash_float3(hash, m.sheenColor); state_hash_value(hash, m.sheenRoughness);
    }
    if (material_has_iridescence(m)) {   // likewise
        state_hash_value(hash, m.iridescence); state_hash_value(hash, m.iridescenceIor);
        state_hash_value(hash, m.iridescenceThicknessNm);
    }
    if(material_has_normal_map(m)){state_hash_value(hash,m.normalMap->contentHash);state_hash_value(hash,m.normalMapTileMeters);state_hash_value(hash,m.normalMapStrength);state_hash_value(hash,m.normalMapSharpness);}
    if(m.surfaceDetail.pattern!=SurfacePattern::NoPattern)state_hash_value(hash,material_surface_detail_hash(m.surfaceDetail));
    // Texture sets, displacement, layer rules and anti-tiling: only when used (older hashes keep).
    if (material_has_textures(m)) {
        for (const auto* map : {m.baseColorMap.get(), m.ormMap.get(), m.heightMap.get(), m.emissiveMap.get()})
            state_hash_value(hash, map ? map->contentHash : std::uint64_t{0});
        state_hash_value(hash, m.textureTileMeters); state_hash_value(hash, m.textureSharpness);
    }
    if (material_has_displacement_settings(m)) { state_hash_value(hash, m.displacementDepthMeters); state_hash_value(hash, m.displacementMode); }
    if (material_has_rules(m)) state_hash_value(hash, material_rules_hash(m));
    if (material_has_wear(m)) state_hash_value(hash, surface_wear_hash(m.wear));
    state_hash_value(hash, m.densityKilogramsPerCubicMeter); state_hash_value(hash, m.structuralStrength);
    state_hash_value(hash, m.fractureResistance); state_hash_value(hash, m.flammability);
    state_hash_value(hash, m.thermalConductivity); state_hash_value(hash, m.transparent);
    state_hash_value(hash, m.structural);
}
void state_hash_component(std::uint64_t& hash, const Component& component) noexcept {
    state_hash_value(hash, component.id);
    state_hash_string(hash, component.type);
    state_hash_value(hash, component.enabled);
    state_hash_value(hash, static_cast<std::uint64_t>(component.properties.size()));
    for (const auto& [key, value] : component.properties) {
        state_hash_string(hash, key);
        state_hash_value(hash, static_cast<std::uint8_t>(value.index()));
        std::visit([&](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, std::string>) state_hash_string(hash, item);
            else state_hash_value(hash, item);
        }, value);
    }
}
bool finite_transform(const RigidTransform& t) noexcept {
    return std::isfinite(t.position.x) && std::isfinite(t.position.y) && std::isfinite(t.position.z) &&
           std::isfinite(t.rotation.x) && std::isfinite(t.rotation.y) && std::isfinite(t.rotation.z) &&
           std::isfinite(t.rotation.w);
}
bool finite_float3(Float3 v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

} // namespace

bool GameWorld::set_object_source(GameObjectId id, GameObjectSource source) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || (!it->second.voxels && !it->second.polygon)) return false;
    it->second.source = std::move(source);
    return true;
}

const GameObjectSource* GameWorld::object_source(GameObjectId id) const noexcept {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.source) return nullptr;
    return &*it->second.source;
}

GameWorldSaveState GameWorld::capture_save_state() const {
    GameWorldSaveState state;
    state.nextObjectId = nextId_;
    state.nextPoolId = nextPoolId_;
    state.nextTimerId = nextTimerId_;
    state.elapsedSeconds = static_cast<float>(elapsed_seconds());
    state.tickCount = tickCount_;
    state.fixedDeltaSeconds = fixedDeltaSeconds_;
    state.integerClock = true;
    state.session.emplace();
    state.session->debrisLimit = debrisLimit_;
    state.session->nextDebrisSequence = nextDebrisSequence_;
    state.session->rejectedDestruction = rejectedDestruction_;
    state.session->actions.insert(actionStates_.begin(), actionStates_.end());
    state.session->axes.insert(axisStates_.begin(), axisStates_.end());
    for (const auto& [id, object] : objects_)
        if (object.debris) state.session->debris.emplace(id, object.debrisSequence);
    if (const auto* reference = dynamic_cast<const ReferenceRigidBodyWorld*>(physics_.get())) {
        for (const auto& [id, object] : objects_) {
            if (!object.hasBody) continue;
            if (const auto loads = reference->pending_loads(object.bodyHandle);
                loads && (loads->force.x != 0 || loads->force.y != 0 || loads->force.z != 0 ||
                          loads->torque.x != 0 || loads->torque.y != 0 || loads->torque.z != 0))
                state.session->pendingLoads.emplace(id, *loads);
        }
    }
    state.nextDestructionId = nextDestructionId_;
    state.destructionUnitsPerTick = destructionUnitsPerTick_;
    for (const auto& pending : pendingDestruction_) {
        auto saved = pending.state;
        const auto owner = objects_.find(saved.objectId);
        if (pending.job && (owner == objects_.end() || !owner->second.voxels ||
            owner->second.voxels->revision() != pending.job->source_revision() ||
            !pending.job->matches_mass_table(owner->second.massTable))) saved.stale = true;
        state.pendingDestruction.push_back(saved);
    }
    const std::vector<GameObjectId> ids = object_ids();
    state.objects.reserve(ids.size());
    for (const GameObjectId id : ids) {
        const Object& object = objects_.at(id);
        if (object.transientShard) continue; // gone in seconds; a save must not freeze it
        GameWorldObjectState item;
        item.id = id;
        item.name = object.name;
        item.tags = object.tags;
        item.groups = object.groups;
        item.layer = object.layer;
        item.components = object.components;
        item.enabled = object.enabled;
        item.attachment = object.attachment;
        item.authoredTransform = object.authoredTransform;
        item.voxelSizeMeters = object.voxelSizeMeters;
        item.voxelScale = object.voxelScale;
        item.kind = object.voxels ? GameGeometryKind::Voxel : object.polygon ? GameGeometryKind::Polygon : GameGeometryKind::Marker;
        item.dynamic = object.dynamic;
        item.structural = object.structural;
        item.visualOnly = object.visualOnly;
        item.source = object.source;
        if (object.rig) {
            item.rig = object.rig->shared_model();
            item.rigState = std::make_shared<const RigSaveState>(object.rig->capture_state());
        }
        if (object.voxels) {
            item.voxelObjectId = object.voxels->id();
            item.bricks.reserve(object.voxels->brick_count());
            for (const auto& [key, brick] : object.voxels->bricks())
                item.bricks.push_back(GameWorldBrickState{key, brick.generation(), brick.materials()});
            item.materials = object.materials;
            item.crystals = object.crystals;
        }
        for (int material = 0; material < 256; ++material)
            item.densityUnits[static_cast<std::size_t>(material)] = object.massTable.density_units(static_cast<MaterialId>(material));
        item.densityQuantumKilogramsPerCubicMeter = object.densityQuantumKilogramsPerCubicMeter;
        item.hasBody = object.hasBody;
        if (object.hasBody) {
            if (const auto body = physics_->state(object.bodyHandle)) item.body = *body;
            item.localCenterOfMassMeters = object.localCenterOfMassMeters;
        }
        if (const auto pool = objectPools_.find(id); pool != objectPools_.end()) item.pool = pool->second;
        state.objects.push_back(std::move(item));
    }
    for (const Timer& timer : timers_) {
        if (!timer.cancelled) state.timers.push_back({timer.id, float(double(timer.fireAtTick) * fixedDeltaSeconds_),
            float(double(timer.intervalNanoseconds) / 1.0e9), timer.fireAtTick, timer.intervalTicks, timer.intervalNanoseconds, timer.originTick, timer.releaseIndex});
    }
    for (const auto& [id, pool] : pools_)
        state.pools.push_back({id, pool.name, static_cast<std::uint64_t>(pool.capacity), pool.freeIds});
    if (groundFields_) {
        state.ground=std::make_shared<GroundFields>(*groundFields_);
        state.transition=transition_;
        state.groundOverride=explicitGroundWeather_;
        state.groundOffset=groundOffset_;
        state.groundFinish=groundFinish_;
        state.groundBlend=groundBlend_;
        state.groundSeam=groundSeam_;
    }
    state.surfaceMarks.assign(surfaceMarks_.marks().begin(), surfaceMarks_.marks().end());
    state.surfaceMarkSettings = surfaceMarks_.settings();
    state.nextSurfaceMarkSeed = surfaceMarks_.next_seed();
    return state;
}

std::uint64_t GameWorld::state_hash() const {
    std::uint64_t hash = kStateFnvOffset;
    state_hash_value(hash, nextId_);
    state_hash_value(hash, tickCount_);
    state_hash_value(hash, fixedDeltaSeconds_);
    state_hash_value(hash, nextTimerId_);
    state_hash_value(hash, nextPoolId_);
    for (const GameObjectId id : object_ids()) {
        const Object& object = objects_.at(id);
        if (object.transientShard) continue; // as in capture_save_state
        state_hash_value(hash, id);
        state_hash_string(hash, object.name);
        state_hash_value(hash, static_cast<std::uint64_t>(object.tags.size()));
        for (const std::string& tag : object.tags) state_hash_string(hash, tag);
        state_hash_value(hash, static_cast<std::uint64_t>(object.groups.size()));
        for (const std::string& group : object.groups) state_hash_string(hash, group);
        state_hash_value(hash, object.layer);
        state_hash_value(hash, static_cast<std::uint64_t>(object.components.size()));
        for (const Component& component : object.components) state_hash_component(hash, component);
        state_hash_value(hash, object.enabled);
        state_hash_value(hash, object.attachment.has_value());
        if (object.attachment) {
            state_hash_value(hash, object.attachment->parent);
            state_hash_transform(hash, object.attachment->localTransform);
            state_hash_string(hash, object.attachment->socket);
            state_hash_value(hash, object.attachment->inheritPosition);
            state_hash_value(hash, object.attachment->inheritRotation);
        }
        state_hash_transform(hash, object.authoredTransform);
        state_hash_value(hash, object.voxelSizeMeters);
        state_hash_float3(hash,object.voxelScale);
        state_hash_value(hash, static_cast<std::uint8_t>(object.voxels ? 1 : object.polygon ? 2 : 0));
        state_hash_value(hash, object.dynamic);
        state_hash_value(hash, object.structural);
        state_hash_value(hash, object.visualOnly);
        if (object.voxels) {
            state_hash_value(hash, object.voxels->state_hash());
            state_hash_value(hash, static_cast<std::uint64_t>(object.voxels->brick_count()));
        }
        if (object.polygon) state_hash_value(hash, object.polygon->contentHash);
        if (object.rig) state_hash_value(hash, object.rig->state_hash());
        state_hash_value(hash, static_cast<std::uint64_t>(object.materials.size()));
        for (const VoxelMaterialDefinition& material : object.materials) state_hash_material(hash, material);
        for (int material = 0; material < 256; ++material)
            state_hash_value(hash, object.massTable.density_units(static_cast<MaterialId>(material)));
        state_hash_value(hash, object.densityQuantumKilogramsPerCubicMeter);
        state_hash_value(hash, object.hasBody);
        if (object.hasBody) {
            if (const auto body = physics_->state(object.bodyHandle)) {
                state_hash_transform(hash, body->previousTransform);
                state_hash_transform(hash, body->currentTransform);
                state_hash_float3(hash, body->linearVelocity);
                state_hash_float3(hash, body->angularVelocity);
                state_hash_value(hash, body->sleeping);
            }
            state_hash_float3(hash, object.localCenterOfMassMeters);
        }
        const auto pool = objectPools_.find(id);
        state_hash_value(hash, pool == objectPools_.end() ? kInvalidGameObjectPoolId : pool->second);
    }
    for (const Timer& timer : timers_) {
        if (timer.cancelled) continue;
        state_hash_value(hash, timer.id);
        state_hash_value(hash, timer.fireAtTick);
        state_hash_value(hash, timer.intervalTicks);
        state_hash_value(hash, timer.intervalNanoseconds); state_hash_value(hash,timer.originTick); state_hash_value(hash,timer.releaseIndex);
    }
    // Damage marks: hashed only once there are any (or non-default settings), so worlds that
    // never use them keep their hashes.
    if (!surfaceMarks_.marks().empty() || !(surfaceMarks_.settings() == SurfaceMarkSettings{})) {
        const SurfaceMarkSettings& settings = surfaceMarks_.settings();
        state_hash_value(hash, settings.enabled);
        for (const float v : {settings.exposure, settings.scorch, settings.cracks, settings.reachScale, settings.crackReach})
            state_hash_value(hash, v);
        state_hash_value(hash, static_cast<std::uint64_t>(settings.maximumMarks));
        state_hash_value(hash, surfaceMarks_.next_seed());
        for (const SurfaceMark& m : surfaceMarks_.marks()) {
            state_hash_value(hash, m.objectId);
            state_hash_float3(hash, m.centerMeters);
            for (const float v : {m.radiusMeters, m.exposure, m.scorch, m.cracks, m.reachScale, m.crackReach}) state_hash_value(hash, v);
            state_hash_value(hash, m.seed);
        }
    }
    return hash;
}

std::uint64_t GameWorld::runtime_state_hash() const {
    auto hash=state_hash();
    state_hash_value(hash,debrisLimit_); state_hash_value(hash,nextDebrisSequence_);
    state_hash_value(hash,nextDestructionId_); state_hash_value(hash,destructionUnitsPerTick_); state_hash_value(hash,rejectedDestruction_);
    for(const auto id:object_ids()) {
        const auto& object=objects_.at(id); state_hash_value(hash,object.debris); state_hash_value(hash,object.debrisSequence);
    }
    const std::map<std::string,bool> actions(actionStates_.begin(),actionStates_.end());
    const std::map<std::string,float> axes(axisStates_.begin(),axisStates_.end());
    for(const auto& [key,value]:actions) { state_hash_string(hash,key); state_hash_value(hash,value); }
    for(const auto& [key,value]:axes) { state_hash_string(hash,key); state_hash_value(hash,value); }
    for(const auto& pending:pendingDestruction_) {
        const auto& s=pending.state; state_hash_value(hash,s.requestId); state_hash_value(hash,s.objectId);
        state_hash_float3(hash,s.worldCenter); state_hash_value(hash,s.radius);
        state_hash_float3(hash,s.localCenterVoxels); state_hash_value(hash,s.localRadiusVoxels); state_hash_value(hash,s.workUnits); state_hash_value(hash,s.stale);
        const auto phase=pending.job ? pending.job->phase() : ResumableDestruction::Phase::Raster;
        state_hash_value(hash,phase);
    }
    return hash;
}

bool GameWorld::restore_save_state(const GameWorldSaveState& state, GameWorldRestoreReport* report, std::string* error,
                                   GameWorldRestoreOptions options) {
    const auto fail = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    GameWorldRestoreReport local;

    // 1. Validate and stage every object without touching the world.
    struct Staged {
        Object object;
        std::optional<RigidBodyCreateDesc> dynamicDesc;
        std::optional<StaticRigidBodyCreateDesc> staticDesc;
        RigidBodyState body{};
    };
    std::vector<Staged> staged;
    staged.reserve(state.objects.size());
    std::set<GameObjectId> savedIds;
    GameObjectId previousId = kInvalidGameObjectId;
    for (const GameWorldObjectState& item : state.objects) {
        if (item.id == kInvalidGameObjectId || item.id <= previousId) return fail("save objects are not sorted by unique id");
        previousId = item.id;
        savedIds.insert(item.id);
    }
    for (const GameWorldObjectState& item : state.objects) {
        const std::string label = "object " + std::to_string(item.id) + " ('" + item.name + "')";
        if (!finite_transform(item.authoredTransform)) return fail(label + " has a non-finite transform");
        if (item.attachment && (!savedIds.contains(item.attachment->parent) || item.attachment->parent == item.id ||
                                !finite_transform(item.attachment->localTransform)))
            return fail(label + " is attached to a missing parent");
        std::string componentError;
        if (!validate_components(item.components, nullptr, &componentError))
            return fail(label + " has invalid components: " + componentError);
        Staged entry;
        Object& object = entry.object;
        object.id = item.id;
        object.name = item.name;
        object.tags = normalize_membership_values(item.tags);
        object.groups = normalize_membership_values(item.groups);
        object.layer = std::min<std::uint32_t>(item.layer, 63U);
        object.components = item.components;
        object.enabled = item.enabled;
        object.attachment = item.attachment;
        object.authoredTransform = item.authoredTransform;
        object.voxelSizeMeters = item.voxelSizeMeters;
        object.voxelScale = item.voxelScale;
        object.dynamic = item.dynamic;
        object.structural = item.structural;
        object.visualOnly = item.visualOnly;
        object.source = item.source;
        object.materials = item.materials;
        object.crystals = item.crystals;
        for (int material = 0; material < 256; ++material)
            object.massTable.set_density_units(static_cast<MaterialId>(material), item.densityUnits[static_cast<std::size_t>(material)]);
        object.densityQuantumKilogramsPerCubicMeter = item.densityQuantumKilogramsPerCubicMeter;
        object.localCenterOfMassMeters = item.localCenterOfMassMeters;
        if (item.kind == GameGeometryKind::Voxel) {
            if (!geometry_kind_supported(GeometryKind::Voxel)) return fail(label + ": this build profile does not enable voxel objects");
            if (!(item.voxelSizeMeters > 0.0F) || !std::isfinite(item.voxelSizeMeters) || !valid_voxel_metric(item.voxelScale)) return fail(label + " has an invalid voxel size");
            auto voxels = std::make_unique<VoxelObject>(item.voxelObjectId);
            voxels->reserve_bricks(item.bricks.size());
            for (const GameWorldBrickState& brick : item.bricks) {
                const VoxelBrickSnapshot snapshot{brick.key, brick.generation, brick.materials,
                                                  VoxelObject::brick_content_hash(brick.materials)};
                std::string brickError;
                if (std::as_const(*voxels).find_brick(brick.key) != nullptr) return fail(label + " repeats a brick");
                if (!voxels->replace_brick(snapshot, &brickError)) return fail(label + ": " + brickError);
            }
            if (voxels->occupied_voxel_count() == 0U) return fail(label + " has no voxels");
            object.voxels = std::move(voxels);
        } else if (item.kind == GameGeometryKind::Polygon) {
            if (!item.polygon) return fail(label + " is a polygon object without its geometry");
            std::string bvhError;
            auto geometry = prepare_polygon(*item.polygon, &bvhError);
            if (!geometry) return fail(label + ": " + bvhError);
            object.polygon = {geometry, &geometry->asset};
            object.polygonBvh = {geometry, &geometry->bvh};
            if (item.rig) {
                object.rig = std::make_unique<RigInstance>(item.rig);
                std::string rigError;
                if (item.rigState && !object.rig->restore_state(*item.rigState, &rigError)) return fail(label + ": " + rigError);
            }
        } else if (item.kind != GameGeometryKind::Marker) {
            return fail(label + " has an unsupported geometry kind");
        }
        if (item.hasBody) {
            if (object.visualOnly || (!object.voxels && !object.polygon)) return fail(label + " cannot have a physics body");
            if (!finite_transform(item.body.currentTransform) || !finite_transform(item.body.previousTransform) ||
                !finite_float3(item.body.linearVelocity) || !finite_float3(item.body.angularVelocity) ||
                !finite_float3(item.localCenterOfMassMeters))
                return fail(label + " has a non-finite body state");
            entry.body = item.body;
            if (object.dynamic) {
                // Build the body where it is now (object origin = body position - R * localCom).
                const RigidTransform& bodyTransform = item.body.currentTransform;
                const RigidTransform origin = make_rigid_transform(
                    subtract(bodyTransform.position, rotate(bodyTransform.rotation, item.localCenterOfMassMeters)),
                    bodyTransform.rotation);
                std::string buildError;
                Float3 localCom{};
                if (object.voxels) {
                    entry.dynamicDesc = build_dynamic_body_desc(
                        *object.voxels, origin, object.voxelSizeMeters, object.massTable,
                        object.densityQuantumKilogramsPerCubicMeter, object.structural, &localCom, &buildError, object.voxelScale);
                } else {
                    PolygonCollisionOptions options;
                    options.densityKilogramsPerCubicMeter = polygon_density(*object.polygon);
                    options.structural = object.structural;
                    options.hullPoints=active_collision_hull_points(object.components);
                    options.convexPieces=active_convex_set(object.components);
                    entry.dynamicDesc = make_polygon_dynamic_body_desc(*object.polygon, origin, options, &localCom);
                    if (!entry.dynamicDesc) buildError = "could not build polygon collision proxy";
                }
                if (!entry.dynamicDesc) return fail(label + ": " + buildError);
                entry.dynamicDesc->linearVelocity = item.body.linearVelocity;
                entry.dynamicDesc->angularVelocity = item.body.angularVelocity;
                object.localCenterOfMassMeters = localCom;
            } else if (object.voxels) {
                const std::vector<VoxelBox> boxes = build_merged_object_box_proxy(*object.voxels);
                StaticRigidBodyCreateDesc desc;
                desc.transform = object.authoredTransform;
                desc.collisionClass = RigidBodyCollisionClass::Full;
                for (const VoxelBox& box : boxes) desc.boxes.push_back(voxel_box_to_solver_box(box, object.voxelSizeMeters,object.voxelScale));
                if (boxes.empty() || !validate_static_rigid_body_desc(desc)) return fail(label + " has no valid static collision");
                entry.staticDesc = std::move(desc);
            } else {
                entry.staticDesc = make_polygon_static_body_desc(*object.polygon, object.authoredTransform,active_collision_hull_points(object.components),active_convex_set(object.components));
                if (!entry.staticDesc) return fail(label + ": could not build polygon static collision proxy");
            }
        }
        staged.push_back(std::move(entry));
    }
    for (const GameWorldTimerState& timer : state.timers) {
        if (!std::isfinite(timer.fireAtSeconds) || !std::isfinite(timer.intervalSeconds) || timer.intervalSeconds < 0.0F)
            return fail("save has an invalid timer");
    }
    if (state.session) {
        for (const auto& [id, sequence] : state.session->debris)
            if (!savedIds.contains(id) || sequence >= state.session->nextDebrisSequence)
                return fail("save has invalid debris bookkeeping");
        for (const auto& [name, value] : state.session->axes) {
            (void)name;
            if (!std::isfinite(value)) return fail("save has a non-finite input axis");
        }
    }
    if (state.pendingDestruction.size() > 64U) return fail("too many pending destruction requests");
    std::set<std::uint64_t> requests;
    for (const auto& pending : state.pendingDestruction) {
        if (!pending.requestId || !requests.insert(pending.requestId).second ||
            pending.requestId >= state.nextDestructionId || !finite_float3(pending.worldCenter) ||
            !finite_float3(pending.localCenterVoxels) || !(pending.radius > 0.0F) ||
            !std::isfinite(pending.radius) || !(pending.localRadiusVoxels > 0.0F) ||
            !std::isfinite(pending.localRadiusVoxels) || pending.workUnits > 100000000ULL)
            return fail("save has an invalid pending destruction request");
    }
    if (!std::isfinite(state.elapsedSeconds) || state.elapsedSeconds < 0.0F ||
        !(state.fixedDeltaSeconds > 0.0F) || !std::isfinite(state.fixedDeltaSeconds)) return fail("save has an invalid clock");

    // 2. Remove objects that are not in the save, then every body that will be rebuilt.
    for (const GameObjectId id : object_ids()) {
        if (savedIds.contains(id)) continue;
        if (const auto pool = objectPools_.find(id); pool != objectPools_.end()) {
            if (auto owner = pools_.find(pool->second); owner != pools_.end()) owner->second.activeIds.erase(id);
            objectPools_.erase(pool);
        }
        (void)destroy_object_internal(id, false);
        ++local.objectsRemoved;
    }
    for (auto& [id, object] : objects_) {
        (void)id;
        if (object.hasBody) physics_->destroy_body(object.bodyHandle);
        object.hasBody = false;
    }

    // 3. Publish in id order: bodies first (so creation order is deterministic), then objects.
    for (Staged& entry : staged) {
        Object& object = entry.object;
        if (entry.dynamicDesc) {
            const RigidBodyHandle handle = physics_->create_body(*entry.dynamicDesc);
            if (handle == kInvalidRigidBodyHandle || !physics_->set_state(handle, entry.body)) {
                if (handle != kInvalidRigidBodyHandle) physics_->destroy_body(handle);
                return fail("physics backend rejected the body of object " + std::to_string(object.id));
            }
            object.hasBody = true;
            object.bodyHandle = handle;
        } else if (entry.staticDesc) {
            const RigidBodyHandle handle = physics_->create_static_body(*entry.staticDesc);
            if (handle == kInvalidRigidBodyHandle)
                return fail("physics backend rejected the static body of object " + std::to_string(object.id));
            object.hasBody = true;
            object.bodyHandle = handle;
        }
        synchronize_membership_component(object);
        if (object.rig) {
            // Objects spawned after boot have no skeleton bound in this session yet.
            std::string rigError;
            if (!bind_rig_animation(object.id, object.rig->model(), &rigError))
                return fail("object " + std::to_string(object.id) + ": " + rigError);
            if (const LocalPose* pose = animation_->local_pose(object.id)) object.rig->set_base_pose(*pose);
        }
        objects_.insert_or_assign(object.id, std::move(object));
        ++local.objectsRestored;
    }
    if (state.session && !state.session->pendingLoads.empty()) {
        auto* reference = dynamic_cast<ReferenceRigidBodyWorld*>(physics_.get());
        if (!reference) return fail("saved reference solver loads require the reference backend");
        for (const auto& [id, loads] : state.session->pendingLoads) {
            const auto object = objects_.find(id);
            if (object == objects_.end() || !object->second.hasBody ||
                !reference->set_pending_loads(object->second.bodyHandle, loads))
                return fail("invalid pending solver loads for object " + std::to_string(id));
        }
    }

    // Every body was rebuilt above (destroying a body drops its pair filters), so apply the
    // parent/child contact filters for the restored attachments now instead of at the next tick.
    attachmentCollisionFilters_.clear();
    update_attachment_collision_filters();

    // 4. Pools: only pools the fresh world registered again (same id and name) keep their
    //    slots; the prototypes are code, not data.
    GameObjectId highestReserved = 0U;
    for (const GameWorldPoolState& saved : state.pools) {
        auto it = pools_.find(saved.id);
        if (it == pools_.end() || it->second.name != saved.name) {
            ++local.poolsDropped;
            continue;
        }
        it->second.freeIds = saved.freeIds;
        it->second.activeIds.clear();
        ++local.poolsRestored;
    }
    objectPools_.clear();
    for (const GameWorldObjectState& item : state.objects) {
        if (!item.pool) continue;
        auto it = pools_.find(*item.pool);
        if (it == pools_.end()) continue;
        it->second.activeIds.insert(item.id);
        objectPools_[item.id] = *item.pool;
    }
    for (const auto& [id, pool] : pools_) {
        (void)id;
        for (const GameObjectId reserved : pool.freeIds) highestReserved = (std::max)(highestReserved, reserved);
    }

    // 5. Timers matched by id; ids, order and the clock continue from the save. Live timers
    //    missing from the save already fired (or were cancelled) in the saved session.
    std::map<std::uint64_t, std::function<void()>> liveCallbacks;
    for (Timer& timer : timers_) {
        if (timer.cancelled) continue;
        liveCallbacks.emplace(timer.id, std::move(timer.callback));
    }
    std::vector<Timer> restoredTimers;
    restoredTimers.reserve(state.timers.size());
    std::set<std::uint64_t> seenTimers;
    for (const GameWorldTimerState& saved : state.timers) {
        if (!seenTimers.insert(saved.id).second) continue;
        auto live = liveCallbacks.find(saved.id);
        if (live != liveCallbacks.end()) {
            restoredTimers.push_back({saved.id, state.integerClock ? saved.fireAtTick : timer_ticks(saved.fireAtSeconds, state.fixedDeltaSeconds),
                state.integerClock ? saved.intervalTicks : timer_ticks(saved.intervalSeconds, state.fixedDeltaSeconds),
                state.integerClock ? saved.intervalNanoseconds : authored_interval_nanoseconds(saved.intervalSeconds),
                state.integerClock ? saved.originTick : timer_ticks(saved.fireAtSeconds-saved.intervalSeconds,state.fixedDeltaSeconds),
                state.integerClock ? saved.releaseIndex : 1U, false, std::move(live->second)});
            liveCallbacks.erase(live);
            ++local.timersRestored;
        } else if (options.keepUnboundTimers) {
            restoredTimers.push_back({saved.id, state.integerClock ? saved.fireAtTick : timer_ticks(saved.fireAtSeconds, state.fixedDeltaSeconds),
                state.integerClock ? saved.intervalTicks : timer_ticks(saved.intervalSeconds, state.fixedDeltaSeconds),
                state.integerClock ? saved.intervalNanoseconds : authored_interval_nanoseconds(saved.intervalSeconds),
                state.integerClock ? saved.originTick : timer_ticks(saved.fireAtSeconds-saved.intervalSeconds,state.fixedDeltaSeconds),
                state.integerClock ? saved.releaseIndex : 1U, false, {}});
            ++local.timersUnbound;
        } else {
            ++local.timersDropped;
        }
    }
    local.timersCancelled = liveCallbacks.size();
    timers_ = std::move(restoredTimers);
    std::uint64_t highestTimer = 0U;
    for (const Timer& timer : timers_) highestTimer = std::max<std::uint64_t>(highestTimer, timer.id);
    nextTimerId_ = std::max<std::uint64_t>(state.nextTimerId, highestTimer + 1U);
    if (surface_mark_settings_valid(state.surfaceMarkSettings)) surfaceMarks_.set_settings(state.surfaceMarkSettings);
    {
        std::vector<SurfaceMark> marks;
        for (const SurfaceMark& m : state.surfaceMarks)
            if (objects_.contains(m.objectId)) marks.push_back(m);
        surfaceMarks_.restore(std::move(marks), state.nextSurfaceMarkSeed);
    }
    pendingDestruction_.clear();
    nextDestructionId_ = state.nextDestructionId;
    destructionUnitsPerTick_ = state.destructionUnitsPerTick;
    for (const auto& saved : state.pendingDestruction) {
        const auto found = objects_.find(saved.objectId);
        PendingDestruction pending{saved,{}};
        if (saved.workUnits && !saved.stale && found != objects_.end() && found->second.voxels) {
            pending.job = std::make_unique<ResumableDestruction>(*found->second.voxels,
                SphereDamageCommand{saved.localCenterVoxels,saved.localRadiusVoxels,saved.requestId,found->second.voxelScale},found->second.massTable);
            auto remaining=saved.workUnits;
            while (remaining) {
                const auto used=pending.job->resume(*found->second.voxels,static_cast<std::uint32_t>(std::min<std::uint64_t>(remaining,65536)));
                if (!used) break;
                remaining-=used;
            }
        }
        pendingDestruction_.push_back(std::move(pending));
    }
    if (state.session) {
        debrisLimit_ = static_cast<std::size_t>(state.session->debrisLimit);
        nextDebrisSequence_ = state.session->nextDebrisSequence;
        rejectedDestruction_ = state.session->rejectedDestruction;
        actionStates_.clear(); axisStates_.clear();
        actionStates_.insert(state.session->actions.begin(), state.session->actions.end());
        axisStates_.insert(state.session->axes.begin(), state.session->axes.end());
        for (auto& [id, object] : objects_) {
            const auto found = state.session->debris.find(id);
            object.debris = found != state.session->debris.end();
            object.debrisSequence = object.debris ? found->second : 0U;
        }
    }
    presentationPrevious_.clear();
    tickCount_ = state.integerClock ? state.tickCount : timer_ticks(state.elapsedSeconds, state.fixedDeltaSeconds);
    groundFields_=state.ground ? std::make_unique<GroundFields>(*state.ground) : nullptr;
    groundSounds_.clear();
    transition_=state.transition;
    explicitGroundWeather_=state.groundOverride;
    groundOffset_=state.groundOffset;
    groundFinish_=state.groundFinish;
    groundBlend_=state.groundBlend;
    groundSeam_=state.groundSeam;
    fixedDeltaSeconds_ = state.fixedDeltaSeconds;

    GameObjectId highestObject = 0U;
    for (const auto& [id, object] : objects_) {
        (void)object;
        highestObject = (std::max)(highestObject, id);
    }
    nextId_ = (std::max)({state.nextObjectId, highestObject + 1U, highestReserved + 1U});
    GameObjectPoolId highestPool = 0U;
    for (const auto& [id, pool] : pools_) {
        (void)pool;
        highestPool = (std::max)(highestPool, id);
    }
    nextPoolId_ = (std::max)(state.nextPoolId, highestPool + 1U);
    if (report) *report = local;
    return true;
}

} // namespace dve

namespace dve {

std::optional<std::uint64_t> GameWorld::shatter(GameObjectId id, Float3 worldCenter, float radius, const ShatterSettings& given) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels || !(radius > 0.0F) || !std::isfinite(radius) ||
        !std::isfinite(worldCenter.x) || !std::isfinite(worldCenter.y) || !std::isfinite(worldCenter.z)) return std::nullopt;
    ShatterSettings settings = given; // a setting that is not finite falls back to its usual value
    const auto sane = [](float& v, float usual) { if (!std::isfinite(v)) v = usual; };
    sane(settings.speed, 7.0F); sane(settings.up, 0.6F); sane(settings.lifetime, 2.2F); sane(settings.gravity, 9.8F); sane(settings.jagged, 0.7F);
    settings.speed = std::max(settings.speed, 0.0F);
    Object& object = it->second;
    radius = std::min(radius, 16.0F);
    std::uint32_t state = settings.seed * 2654435761U + 17U;
    const auto chance = [&] { state = state * 1664525U + 1013904223U; return static_cast<float>(state >> 8U) / 16777216.0F; };
    const auto unit = [&] { Float3 v{}; float l = 0.0F; do { v = {2.0F * chance() - 1.0F, 2.0F * chance() - 1.0F, 2.0F * chance() - 1.0F}; l = v.x * v.x + v.y * v.y + v.z * v.z; } while (l < 0.01F || l > 1.0F); const float s = 1.0F / std::sqrt(l); return Float3{v.x * s, v.y * s, v.z * s}; };

    const RigidTransform place = resolve_transform(object);
    const Float3 size = multiply(object.voxelScale, object.voxelSizeMeters), local = inverse_transform_point(place, worldCenter);
    // The break: a star seen from above for pictures, the plain ball for things that collide
    std::array<float, 18> spikes{}; for (float& s : spikes) s = 1.0F + (object.visualOnly ? std::max(0.0F, settings.jagged) : 0.0F) * chance() * chance();
    const float reach = radius * (1.0F + (object.visualOnly ? std::max(0.0F, settings.jagged) : 0.0F));
    struct Cube { Int3 at; Float3 middle; MaterialId material; };
    std::vector<Cube> broken;
    for (const auto& [key, brick] : object.voxels->bricks())
        brick.occupancy().for_each_set([&](std::uint16_t index) {
            const Int3 at = global_from_local(key, local_from_index_unchecked(index));
            const Float3 middle{(static_cast<float>(at.x) + 0.5F) * size.x, (static_cast<float>(at.y) + 0.5F) * size.y, (static_cast<float>(at.z) + 0.5F) * size.z};
            const Float3 d{middle.x - local.x, middle.y - local.y, middle.z - local.z}; const float far2 = d.x * d.x + d.y * d.y + d.z * d.z;
            if (far2 > reach * reach) return;
            const float turn = (std::atan2(d.z, d.x) / 6.2831853F + 0.5F) * static_cast<float>(spikes.size());
            const auto a = static_cast<std::size_t>(turn) % spikes.size(); const float f = turn - std::floor(turn);
            const float edge = radius * (spikes[a] * (1.0F - f) + spikes[(a + 1U) % spikes.size()] * f);
            if (far2 <= edge * edge) broken.push_back({at, middle, brick.material(index)});
        });
    if (broken.empty()) return 0U;

    // Cut into pieces: every cube goes to its nearest seed, measured with one direction squeezed, so pieces come out long
    struct Piece { Float3 seed, axis; std::vector<std::size_t> cubes; };
    std::vector<Piece> pieces(std::min<std::size_t>({std::max<std::uint32_t>(1U, settings.pieces), 64U, broken.size()}));
    for (Piece& p : pieces) { p.seed = broken[static_cast<std::size_t>(chance() * static_cast<float>(broken.size())) % broken.size()].middle; p.axis = unit(); }
    for (std::size_t i = 0; i < broken.size(); ++i) {
        float best = std::numeric_limits<float>::max(); std::size_t own = 0;
        for (std::size_t k = 0; k < pieces.size(); ++k) {
            const Float3 m = broken[i].middle, s = pieces[k].seed, ax = pieces[k].axis, d{m.x - s.x, m.y - s.y, m.z - s.z};
            const float along = d.x * ax.x + d.y * ax.y + d.z * ax.z, far = d.x * d.x + d.y * d.y + d.z * d.z - 0.82F * along * along;
            if (far < best) { best = far; own = k; }
        }
        pieces[own].cubes.push_back(i);
    }

    // What the pieces are made of, taken before the object changes
    const std::vector<VoxelMaterialDefinition> materials = object.materials;
    const float cube = object.voxelSizeMeters; const Float3 scale = object.voxelScale; const bool visual = object.visualOnly;
    const auto taken = damage_sphere(id, worldCenter, radius);
    if (!taken) return std::nullopt;
    std::uint64_t removed = *taken;
    if (visual) if (const auto still = objects_.find(id); still != objects_.end() && still->second.voxels) { // the jagged rest
        for (const Cube& c : broken) if (still->second.voxels->occupied_at(c.at)) { still->second.voxels->set_voxel(c.at, kAirMaterial); ++removed; }
        if (still->second.voxels->occupied_voxel_count() == 0U) (void)destroy_object(id);
    }

    for (const Piece& p : pieces) {
        if (p.cubes.size() < 3U) continue;
        Int3 low = broken[p.cubes.front()].at; Float3 middle{};
        for (const std::size_t i : p.cubes) { const Cube& c = broken[i]; low = {std::min(low.x, c.at.x), std::min(low.y, c.at.y), std::min(low.z, c.at.z)}; middle = add(middle, c.middle); }
        middle = multiply(middle, 1.0F / static_cast<float>(p.cubes.size()));
        CookedVoxelAsset asset(1U); asset.voxelSizeMeters = cube; asset.voxelScale = scale; asset.materials = materials;
        for (const std::size_t i : p.cubes) { const Cube& c = broken[i]; asset.object.set_voxel({c.at.x - low.x, c.at.y - low.y, c.at.z - low.z}, c.material); }
        Shard shard;
        shard.middle = {middle.x - static_cast<float>(low.x) * size.x, middle.y - static_cast<float>(low.y) * size.y, middle.z - static_cast<float>(low.z) * size.z};
        shard.start = place.rotation; shard.center = add(place.position, rotate(place.rotation, middle));
        const Float3 out{shard.center.x - worldCenter.x, shard.center.y - worldCenter.y, shard.center.z - worldCenter.z};
        const float away = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z), pace = std::max(0.0F, settings.speed) * (0.45F + 0.75F * chance());
        const Float3 way = away > 1.0e-3F ? multiply(out, 1.0F / away) : unit();
        shard.velocity = {way.x * pace, way.y * pace + settings.up * settings.speed * (0.4F + chance()), way.z * pace};
        shard.axis = unit(); shard.rate = 2.0F + 9.0F * chance(); shard.life = std::max(0.1F, settings.lifetime) * (0.7F + 0.6F * chance()); shard.gravity = settings.gravity;
        const Float3 corner = rotate(shard.start, shard.middle);
        shard.id = spawn_visual_asset(std::move(asset), "shard", make_rigid_transform({shard.center.x - corner.x, shard.center.y - corner.y, shard.center.z - corner.z}, shard.start));
        if (shard.id == kInvalidGameObjectId) continue;
        if (const auto made = objects_.find(shard.id); made != objects_.end()) made->second.transientShard = true;
        (void)set_near_fade(shard.id, settings.nearFade);
        if (shards_.size() >= 192U) { (void)destroy_object(shards_.front().id); shards_.erase(shards_.begin()); }
        shards_.push_back(shard);
    }
    return removed;
}

bool GameWorld::set_near_fade(GameObjectId id, float meters) {
    const auto it = objects_.find(id);
    if (it == objects_.end() || !it->second.voxels || !(meters >= 0.0F) || !std::isfinite(meters)) return false;
    it->second.nearFadeMeters = meters;
    return true;
}

std::optional<Float3> GameWorld::local_middle(GameObjectId id) const {
    const auto it = objects_.find(id);
    if (it == objects_.end()) return std::nullopt;
    const Object& object = it->second;
    if (object.voxels) {
        const auto bounds = object.voxels->occupied_bounds();
        if (!bounds.valid) return std::nullopt;
        const Float3 half = multiply(object.voxelScale, 0.5F * object.voxelSizeMeters);
        return Float3{half.x * static_cast<float>(bounds.minimum.x + bounds.maximum.x + 1),
                      half.y * static_cast<float>(bounds.minimum.y + bounds.maximum.y + 1),
                      half.z * static_cast<float>(bounds.minimum.z + bounds.maximum.z + 1)};
    }
    if (object.polygon)
        return multiply(Float3{object.polygon->bounds.minimum.x + object.polygon->bounds.maximum.x,
                               object.polygon->bounds.minimum.y + object.polygon->bounds.maximum.y,
                               object.polygon->bounds.minimum.z + object.polygon->bounds.maximum.z}, 0.5F);
    return std::nullopt;
}

void GameWorld::step_shards(float dt) {
    for (std::size_t i = 0; i < shards_.size();) {
        Shard& s = shards_[i];
        s.age += dt;
        if (s.age >= s.life || !objects_.contains(s.id)) { (void)destroy_object(s.id); shards_.erase(shards_.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
        s.velocity.y -= s.gravity * dt;
        s.center = add(s.center, multiply(s.velocity, dt));
        const float half = 0.5F * s.rate * s.age, sine = std::sin(half);
        const Quaternion turn{s.axis.x * sine, s.axis.y * sine, s.axis.z * sine, std::cos(half)};
        const Quaternion now = compose_rigid_transforms(make_rigid_transform({}, turn), make_rigid_transform({}, s.start)).rotation;
        const Float3 corner = rotate(now, s.middle);
        (void)set_position(s.id, {s.center.x - corner.x, s.center.y - corner.y, s.center.z - corner.z});
        (void)set_rotation(s.id, now);
        ++i;
    }
}

} // namespace dve
