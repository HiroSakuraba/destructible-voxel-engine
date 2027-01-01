#include "dve/player/bubble_machine.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "dve/transform.hpp"

namespace dve::player {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTwoPi = 2.0F * kPi;

Quaternion quat_from_axis_angle(Float3 axis, float rad) noexcept {
    const float half = 0.5F * rad;
    const float s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

Quaternion quat_mul(Quaternion a, Quaternion b) noexcept {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

void finalize_asset(CookedPolygonAsset& a, const VoxelMaterialDefinition& mat) {
    PolygonSubmesh s;
    s.firstIndex = 0U;
    s.indexCount = static_cast<std::uint32_t>(a.indices.size());
    s.materialIndex = 0U;
    a.submeshes = {s};
    a.materials = {mat};
    a.materialBindings.assign(1U, PolygonMaterialBinding{});
    Float3 lo{1.0e9F, 1.0e9F, 1.0e9F}, hi{-1.0e9F, -1.0e9F, -1.0e9F};
    for (const PolygonVertex& v : a.vertices) {
        lo.x = std::min(lo.x, v.position.x); lo.y = std::min(lo.y, v.position.y); lo.z = std::min(lo.z, v.position.z);
        hi.x = std::max(hi.x, v.position.x); hi.y = std::max(hi.y, v.position.y); hi.z = std::max(hi.z, v.position.z);
    }
    a.bounds.minimum = lo;
    a.bounds.maximum = hi;
    a.contentHash = polygon_asset_content_hash(a);
}

CookedPolygonAsset make_box_asset(Float3 size, const VoxelMaterialDefinition& mat) {
    CookedPolygonAsset a;
    const float hx = size.x * 0.5F, hy = size.y * 0.5F, hz = size.z * 0.5F;
    struct Face { Float3 n; Float3 v[4]; Float3 t; };
    const Face faces[6] = {
        {{0, 0, 1},  {{-hx,-hy, hz}, { hx,-hy, hz}, { hx, hy, hz}, {-hx, hy, hz}}, {1, 0, 0}},
        {{0, 0,-1},  {{ hx,-hy,-hz}, {-hx,-hy,-hz}, {-hx, hy,-hz}, { hx, hy,-hz}}, {-1, 0, 0}},
        {{1, 0, 0},  {{ hx,-hy, hz}, { hx,-hy,-hz}, { hx, hy,-hz}, { hx, hy, hz}}, {0, 0,-1}},
        {{-1,0, 0},  {{-hx,-hy,-hz}, {-hx,-hy, hz}, {-hx, hy, hz}, {-hx, hy,-hz}}, {0, 0, 1}},
        {{0, 1, 0},  {{-hx, hy, hz}, { hx, hy, hz}, { hx, hy,-hz}, {-hx, hy,-hz}}, {1, 0, 0}},
        {{0,-1, 0},  {{-hx,-hy,-hz}, { hx,-hy,-hz}, { hx,-hy, hz}, {-hx,-hy, hz}}, {1, 0, 0}},
    };
    const Float2 uvs[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int f = 0; f < 6; ++f) {
        const auto base = static_cast<std::uint32_t>(a.vertices.size());
        for (int k = 0; k < 4; ++k) {
            PolygonVertex v;
            v.position = faces[f].v[k];
            v.normal = faces[f].n;
            v.tangent = {faces[f].t.x, faces[f].t.y, faces[f].t.z, 1.0F};
            v.texcoord = uvs[k];
            a.vertices.push_back(v);
        }
        a.indices.insert(a.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    }
    finalize_asset(a, mat);
    return a;
}

CookedPolygonAsset make_cylinder_asset(float radius, float height, std::uint32_t seg, const VoxelMaterialDefinition& mat) {
    CookedPolygonAsset a;
    const float hy = height * 0.5F;
    for (std::uint32_t i = 0; i <= seg; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(seg);
        const float ang = u * kTwoPi;
        const float c = std::cos(ang), s = std::sin(ang);
        PolygonVertex v0, v1;
        v0.position = {c * radius, -hy, s * radius};
        v1.position = {c * radius,  hy, s * radius};
        v0.normal = v1.normal = {c, 0.0F, s};
        v0.tangent = v1.tangent = {-s, 0.0F, c, 1.0F};
        v0.texcoord = {u, 0.0F};
        v1.texcoord = {u, 1.0F};
        a.vertices.push_back(v0);
        a.vertices.push_back(v1);
    }
    for (std::uint32_t i = 0; i < seg; ++i) {
        const std::uint32_t o = i * 2U;
        a.indices.insert(a.indices.end(), {o, o + 1U, o + 2U, o + 1U, o + 3U, o + 2U});
    }
    // Top cap
    const auto topCenter = static_cast<std::uint32_t>(a.vertices.size());
    {
        PolygonVertex vc; vc.position = {0.0F, hy, 0.0F}; vc.normal = {0.0F, 1.0F, 0.0F}; vc.tangent = {1, 0, 0, 1};
        a.vertices.push_back(vc);
        for (std::uint32_t i = 0; i <= seg; ++i) {
            const float ang = (static_cast<float>(i) / static_cast<float>(seg)) * kTwoPi;
            PolygonVertex v; v.position = {std::cos(ang) * radius, hy, std::sin(ang) * radius}; v.normal = {0, 1, 0}; v.tangent = {1, 0, 0, 1};
            a.vertices.push_back(v);
        }
        for (std::uint32_t i = 0; i < seg; ++i)
            a.indices.insert(a.indices.end(), {topCenter, topCenter + 1U + i + 1U, topCenter + 1U + i});
    }
    // Bottom cap
    const auto botCenter = static_cast<std::uint32_t>(a.vertices.size());
    {
        PolygonVertex vc; vc.position = {0.0F, -hy, 0.0F}; vc.normal = {0.0F, -1.0F, 0.0F}; vc.tangent = {1, 0, 0, 1};
        a.vertices.push_back(vc);
        for (std::uint32_t i = 0; i <= seg; ++i) {
            const float ang = (static_cast<float>(i) / static_cast<float>(seg)) * kTwoPi;
            PolygonVertex v; v.position = {std::cos(ang) * radius, -hy, std::sin(ang) * radius}; v.normal = {0, -1, 0}; v.tangent = {1, 0, 0, 1};
            a.vertices.push_back(v);
        }
        for (std::uint32_t i = 0; i < seg; ++i)
            a.indices.insert(a.indices.end(), {botCenter, botCenter + 1U + i, botCenter + 1U + i + 1U});
    }
    finalize_asset(a, mat);
    return a;
}

CookedPolygonAsset make_torus_asset(float majorR, float minorR, std::uint32_t majSeg, std::uint32_t minSeg, const VoxelMaterialDefinition& mat) {
    CookedPolygonAsset a;
    // Lies in YZ plane (ring axis = X) matching the wand wheel & blower nozzle!
    for (std::uint32_t i = 0; i <= majSeg; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(majSeg);
        const float cu = std::cos(u * kTwoPi), su = std::sin(u * kTwoPi);
        for (std::uint32_t j = 0; j <= minSeg; ++j) {
            const float v = static_cast<float>(j) / static_cast<float>(minSeg);
            const float cv = std::cos(v * kTwoPi), sv = std::sin(v * kTwoPi);
            PolygonVertex vert;
            vert.position = {minorR * sv, (majorR + minorR * cv) * su, (majorR + minorR * cv) * cu};
            vert.normal = {sv, cv * su, cv * cu};
            vert.tangent = {0.0F, cu, -su, 1.0F};
            vert.texcoord = {u, v};
            a.vertices.push_back(vert);
        }
    }
    for (std::uint32_t i = 0; i < majSeg; ++i) {
        for (std::uint32_t j = 0; j < minSeg; ++j) {
            const std::uint32_t a0 = i * (minSeg + 1U) + j;
            const std::uint32_t b0 = a0 + minSeg + 1U;
            a.indices.insert(a.indices.end(), {a0, b0, a0 + 1U, b0, b0 + 1U, a0 + 1U});
        }
    }
    finalize_asset(a, mat);
    return a;
}

VoxelMaterialDefinition make_pbr_mat(Float3 rgb, float metallic, float roughness, Float3 emissive = {}) {
    VoxelMaterialDefinition m;
    m.baseColor = {rgb.x, rgb.y, rgb.z, 1.0F};
    m.metallic = metallic;
    m.roughness = roughness;
    m.specular = 0.5F;
    m.emissive = emissive;
    m.shadingModel = MaterialShadingModel::StandardPBR;
    m.blendMode = MaterialBlendMode::Opaque;
    return m;
}

} // namespace

BubbleMachineScene::BubbleMachineScene(BubbleMachineConfig config) : config_(config) {
    build_meshes();
    rebuild_render_lists();
}

float BubbleMachineScene::next_rand01() noexcept {
    std::uint32_t x = rngState_;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    rngState_ = x;
    return static_cast<float>(x & 0x00FFFFFFU) / static_cast<float>(0x01000000U);
}

void BubbleMachineScene::build_meshes() {
    partAssets_.clear();
    renderObjects_.clear();

    const auto teal = make_pbr_mat({0.06F, 0.42F, 0.56F}, 0.18F, 0.32F);
    const auto darkMetal = make_pbr_mat({0.07F, 0.08F, 0.10F}, 0.42F, 0.38F);
    const auto rubber = make_pbr_mat({0.04F, 0.045F, 0.05F}, 0.0F, 0.85F);
    const auto chrome = make_pbr_mat({0.84F, 0.86F, 0.90F}, 0.92F, 0.20F);
    const auto yellow = make_pbr_mat({0.92F, 0.68F, 0.06F}, 0.08F, 0.32F);
    const auto trayBlue = make_pbr_mat({0.10F, 0.45F, 0.60F}, 0.05F, 0.24F);
    auto soapLiquid = make_pbr_mat({0.58F, 0.78F, 0.92F}, 0.10F, 0.06F);
    soapLiquid.iridescence = 0.85F;
    soapLiquid.iridescenceIor = 1.333F;
    soapLiquid.iridescenceThicknessNm = 460.0F;
    auto asphalt = make_pbr_mat({0.012F, 0.013F, 0.016F}, 0.0F, 0.88F);
    asphalt.surfaceDetail.pattern = SurfacePattern::Mineral;
    asphalt.surfaceDetail.periodMeters = 0.045F;
    auto puddle = make_pbr_mat({0.015F, 0.018F, 0.026F}, 0.02F, 0.07F);
    puddle.iridescence = 0.55F;
    puddle.iridescenceIor = 1.333F;
    puddle.iridescenceThicknessNm = 380.0F;
    auto grass = make_pbr_mat({0.075F, 0.185F, 0.032F}, 0.0F, 0.90F);
    grass.surfaceDetail.pattern = SurfacePattern::Mineral;
    grass.surfaceDetail.periodMeters = 0.22F;
    const auto sidewalk = make_pbr_mat({0.36F, 0.35F, 0.32F}, 0.0F, 0.84F);
    const auto led = make_pbr_mat({0.10F, 0.95F, 0.30F}, 0.0F, 0.2F, {0.35F, 1.8F, 0.55F});

    std::uint64_t nextId = 100U;
    const auto add_part = [&](CookedPolygonAsset asset, Float3 pos, Quaternion rot = {0, 0, 0, 1}) {
        partAssets_.push_back(std::move(asset));
        GameRenderObject o;
        o.id = nextId++;
        o.kind = GameGeometryKind::Polygon;
        o.transform.position = pos;
        o.transform.rotation = rot;
        renderObjects_.push_back(o);
    };

    // Reserve enough capacity so partAssets_ pointers stay valid forever!
    partAssets_.reserve(64U);
    renderObjects_.reserve(64U);

    // Outdoor sunlit suburban driveway ground + wet puddle + grass lawn + sidewalk!
    add_part(make_box_asset({36.0F, 0.12F, 18.0F}, asphalt), {2.0F, -0.06F, 4.6F});
    add_part(make_cylinder_asset(1.05F, 0.008F, 36U, puddle), {-0.55F, 0.002F, 0.05F});
    add_part(make_box_asset({44.0F, 0.12F, 3.0F}, grass), {2.0F, -0.06F, -5.9F});
    add_part(make_box_asset({44.0F, 0.12F, 1.4F}, sidewalk), {2.0F, -0.058F, -8.1F});
    add_part(make_box_asset({44.0F, 0.12F, 12.0F}, grass), {2.0F, -0.06F, -14.8F});

    // Machine rubber feet & chassis
    const Float3 feet[4] = {{-0.28F, 0.03F, -0.20F}, {0.28F, 0.03F, -0.20F}, {-0.28F, 0.03F, 0.20F}, {0.28F, 0.03F, 0.20F}};
    for (const Float3 f : feet) add_part(make_cylinder_asset(0.05F, 0.06F, 18U, rubber), {kMachineX + f.x, f.y, f.z});
    add_part(make_box_asset({0.74F, 0.14F, 0.50F}, darkMetal), {kMachineX, 0.13F, 0.0F});
    add_part(make_box_asset({0.46F, 0.58F, 0.44F}, teal), {kMachineX - 0.12F, 0.48F, 0.0F});
    add_part(make_box_asset({0.30F, 0.04F, 0.02F}, darkMetal), {kMachineX - 0.12F, 0.56F, 0.225F});
    add_part(make_box_asset({0.30F, 0.04F, 0.02F}, darkMetal), {kMachineX - 0.12F, 0.46F, 0.225F});
    add_part(make_box_asset({0.30F, 0.04F, 0.02F}, darkMetal), {kMachineX - 0.12F, 0.56F, -0.225F});
    add_part(make_box_asset({0.30F, 0.04F, 0.02F}, darkMetal), {kMachineX - 0.12F, 0.46F, -0.225F});
    add_part(make_cylinder_asset(0.018F, 0.016F, 14U, led), {kMachineX - 0.12F, 0.72F, 0.225F}, quat_from_axis_angle({1, 0, 0}, kPi * 0.5F));

    // Brushed steel carry handle
    add_part(make_cylinder_asset(0.018F, 0.16F, 16U, chrome), {kMachineX - 0.25F, 0.84F, 0.0F});
    add_part(make_cylinder_asset(0.018F, 0.16F, 16U, chrome), {kMachineX + 0.01F, 0.84F, 0.0F});
    add_part(make_cylinder_asset(0.020F, 0.30F, 16U, chrome), {kMachineX - 0.12F, 0.92F, 0.0F}, quat_from_axis_angle({0, 0, 1}, kPi * 0.5F));

    // Soap reservoir tray & liquid surface
    add_part(make_box_asset({0.36F, 0.16F, 0.46F}, trayBlue), {kMachineX + 0.24F, 0.26F, 0.0F});
    add_part(make_box_asset({0.32F, 0.018F, 0.41F}, soapLiquid), {kMachineX + 0.24F, 0.335F, 0.0F});

    // Cylindrical blower duct, flared yellow nozzle, fan hub & axle
    const Quaternion rotZ90 = quat_from_axis_angle({0, 0, 1}, kPi * 0.5F);
    add_part(make_cylinder_asset(0.17F, 0.34F, 32U, darkMetal), {kMachineX + 0.24F, 0.88F, 0.0F}, rotZ90);
    add_part(make_torus_asset(0.17F, 0.020F, 36U, 14U, yellow), {kMachineX + 0.41F, 0.88F, 0.0F});
    add_part(make_cylinder_asset(0.034F, 0.06F, 18U, yellow), {kMachineX + 0.37F, 0.88F, 0.0F}, rotZ90);
    add_part(make_cylinder_asset(0.028F, 0.22F, 20U, chrome), {kWheelX - 0.10F, kWheelY, 0.0F}, rotZ90);
    add_part(make_torus_asset(0.30F, 0.014F, 48U, 12U, yellow), {kWheelX, kWheelY, 0.0F});

    // Animated fan blades
    fanStartIndex_ = renderObjects_.size();
    for (std::size_t i = 0; i < kFanBlades; ++i) {
        add_part(make_box_asset({0.018F, 0.13F, 0.045F}, chrome), {kMachineX + 0.36F, 0.88F, 0.0F});
    }

    // Animated wand wheel spokes + 10 yellow wand rings
    wheelStartIndex_ = renderObjects_.size();
    for (std::size_t i = 0; i < kWandCount; ++i) {
        add_part(make_cylinder_asset(0.009F, 0.28F, 12U, chrome), {kWheelX, kWheelY, 0.0F});
        add_part(make_torus_asset(0.072F, 0.0085F, 28U, 12U, yellow), {kWheelX, kWheelY, 0.0F});
    }

    for (std::size_t i = 0; i < renderObjects_.size(); ++i) {
        renderObjects_[i].polygon = &partAssets_[i];
    }
}

void BubbleMachineScene::set_wheel_angle(float radians) noexcept {
    wheelAngle_ = radians;
    rebuild_render_lists();
}

void BubbleMachineScene::clear_bubbles() {
    simBubbles_.clear();
    droplets_.clear();
    rebuild_render_lists();
}

std::optional<std::uint32_t> BubbleMachineScene::alloc_fluid_slot() const noexcept {
    bool used[kMaxFluidSlots]{};
    for (const SimBubble& b : simBubbles_) {
        if (b.fluidSlot < kMaxFluidSlots) used[b.fluidSlot] = true;
    }
    for (std::uint32_t slot = 0U; slot < kMaxFluidSlots; ++slot) {
        if (!used[slot]) return slot;
    }
    return std::nullopt;
}

void BubbleMachineScene::spawn_hero_bubble(const HeroSpawn& s) {
    const std::optional<std::uint32_t> slot = alloc_fluid_slot();
    if (!slot) return; // all 32 film slots live; a hero must not steal one
    SimBubble b;
    b.ringPos = s.ringPos;
    b.pos = {s.ringPos.x + 0.025F, s.ringPos.y, s.ringPos.z};
    b.vel = s.velocity;
    b.radius = s.startRadius;
    b.targetRadius = s.targetRadius;
    b.pinchDur = s.pinchDuration;
    b.pinchAge = -1.0F;
    b.pinched = false;
    b.phase = s.phase;
    b.thickMul = s.thicknessScale;
    b.wobble = 1.65F;
    b.maxAge = 8.0F;
    b.fluidSlot = *slot;
    b.fluidGeneration = nextFluidGeneration_++;
    simBubbles_.push_back(b);
    rebuild_render_lists();
}

void BubbleMachineScene::spawn_random_bubble() {
    const std::optional<std::uint32_t> slot = alloc_fluid_slot();
    if (!slot) return;
    const float r = (0.105F + std::pow(next_rand01(), 1.25F) * 0.20F) * config_.bubbleSize;
    const float speed = (1.10F + next_rand01() * 0.85F) * config_.blowerSpeed;
    SimBubble b;
    b.ringPos = {kWheelX, kWheelY + kWheelRadius + (next_rand01() - 0.5F) * 0.018F, (next_rand01() - 0.5F) * 0.022F};
    b.pos = {b.ringPos.x + 0.025F, b.ringPos.y, b.ringPos.z};
    b.vel = {speed, 0.18F + (next_rand01() - 0.35F) * 0.40F, (next_rand01() - 0.5F) * 0.48F};
    b.radius = 0.042F;
    b.targetRadius = r;
    b.pinchDur = (0.34F + next_rand01() * 0.16F) / std::max(0.45F, config_.blowerSpeed);
    b.pinched = false;
    b.pinchAge = -1.0F;
    b.maxAge = 6.0F + next_rand01() * 4.5F;
    b.phase = next_rand01() * kTwoPi;
    b.wobble = 1.55F + next_rand01() * 0.45F;
    b.thickMul = 0.76F + next_rand01() * 0.58F;
    b.fluidSlot = *slot;
    b.fluidGeneration = nextFluidGeneration_++;
    simBubbles_.push_back(b);
}

void BubbleMachineScene::seed_stream() {
    simBubbles_.clear();
    droplets_.clear();
    for (int i = 0; i < 20; ++i) {
        const float f = static_cast<float>(i) / 19.0F;
        const float r = (0.095F + std::pow(next_rand01(), 1.2F) * 0.22F) * config_.bubbleSize;
        SimBubble b;
        b.ringPos = {kWheelX, kWheelY + kWheelRadius, 0.0F};
        b.pos = {
            -0.12F + f * 3.0F + (next_rand01() - 0.5F) * 0.20F,
            0.88F + std::sin(f * 3.4F) * 0.24F + f * 0.42F + (next_rand01() - 0.5F) * 0.20F,
            (next_rand01() - 0.5F) * (0.24F + f * 0.75F),
        };
        b.vel = {0.65F + (1.0F - f) * 0.85F, 0.08F + (next_rand01() - 0.4F) * 0.18F, (next_rand01() - 0.5F) * 0.20F};
        b.radius = b.targetRadius = r;
        b.age = f * 4.2F;
        b.pinchDur = 0.35F;
        b.pinched = true;
        b.pinchAge = f * 4.2F;
        b.maxAge = 6.5F + next_rand01() * 4.0F;
        b.phase = next_rand01() * kTwoPi;
        b.wobble = 0.60F + (1.0F - f) * 0.65F;
        b.thickMul = 0.72F + next_rand01() * 0.64F;
        const std::optional<std::uint32_t> slot = alloc_fluid_slot();
        if (!slot) break;
        b.fluidSlot = *slot;
        b.fluidGeneration = nextFluidGeneration_++;
        simBubbles_.push_back(b);
    }
    rebuild_render_lists();
}

void BubbleMachineScene::emit_pinch_droplets(Float3 at, Float3 baseVel) {
    for (int i = 0; i < 12; ++i) {
        if (droplets_.size() >= 180U) droplets_.erase(droplets_.begin());
        const float ang = next_rand01() * kTwoPi;
        const float sp = 0.12F + next_rand01() * 0.30F;
        Droplet d;
        d.pos = {at.x + (next_rand01() - 0.5F) * 0.015F, at.y + std::cos(ang) * 0.012F, at.z + std::sin(ang) * 0.012F};
        d.vel = {baseVel.x * 0.28F + (next_rand01() - 0.3F) * 0.26F, baseVel.y * 0.28F + std::cos(ang) * sp + 0.14F, baseVel.z * 0.28F + std::sin(ang) * sp};
        d.lifetime = 0.45F + next_rand01() * 0.35F;
        d.radius = 0.005F + next_rand01() * 0.004F;
        droplets_.push_back(d);
    }
}

void BubbleMachineScene::emit_pop_droplets(const SimBubble& b) {
    for (int i = 0; i < 16; ++i) {
        if (droplets_.size() >= 180U) droplets_.erase(droplets_.begin());
        const float th = next_rand01() * kTwoPi;
        const float ph = std::acos(2.0F * next_rand01() - 1.0F);
        const Float3 dir{std::sin(ph) * std::cos(th), std::cos(ph), std::sin(ph) * std::sin(th)};
        const float sp = 0.55F + next_rand01() * 1.1F;
        Droplet d;
        d.pos = {b.pos.x + dir.x * b.radius * 0.9F, b.pos.y + dir.y * b.radius * 0.9F, b.pos.z + dir.z * b.radius * 0.9F};
        d.vel = {b.vel.x * 0.35F + dir.x * sp, b.vel.y * 0.35F + dir.y * sp + 0.25F, b.vel.z * 0.35F + dir.z * sp};
        d.lifetime = 0.50F + next_rand01() * 0.40F;
        d.radius = 0.006F + next_rand01() * 0.005F;
        droplets_.push_back(d);
    }
}

void BubbleMachineScene::step(float dt) {
    simTime_ += static_cast<double>(dt);
    fanAngle_ += dt * (14.0F * config_.blowerSpeed);
    wheelAngle_ += dt * (0.85F * config_.blowerSpeed);

    if (config_.autoSpawn) {
        spawnAccum_ += dt * (3.6F * config_.blowerSpeed);
        while (spawnAccum_ >= 1.0F) {
            spawnAccum_ -= 1.0F;
            spawn_random_bubble();
        }
    }

    for (std::size_t idx = simBubbles_.size(); idx > 0U; --idx) {
        const std::size_t i = idx - 1U;
        SimBubble& b = simBubbles_[i];
        b.age += dt;

        if (!b.pinched) {
            const float p = std::min(1.0F, b.age / std::max(0.08F, b.pinchDur));
            const float easeOut = 1.0F - std::pow(1.0F - p, 2.2F);
            b.radius = 0.042F + (b.targetRadius - 0.042F) * easeOut;
            const float ext = b.radius * (0.55F + 1.15F * std::pow(p, 1.25F));
            b.pos = {
                b.ringPos.x + ext,
                b.ringPos.y + std::sin(p * kPi) * 0.018F + p * 0.025F,
                b.ringPos.z + std::sin(p * 4.2F + b.phase) * 0.012F,
            };
            b.wobble = 0.65F + 1.05F * p;
            if (p >= 1.0F) {
                b.pinched = true;
                b.pinchAge = 0.0F;
                b.wobble = 1.85F;
                emit_pinch_droplets({b.ringPos.x + 0.055F, b.ringPos.y, b.ringPos.z}, b.vel);
            }
            continue;
        }

        b.pinchAge += dt;
        b.radius += (b.targetRadius - b.radius) * std::min(1.0F, dt * 6.0F);
        b.wobble = std::max(0.32F, b.wobble - dt * 0.55F);

        const float t = static_cast<float>(simTime_);
        const float windX = config_.windStrength * (0.42F + 0.16F * std::sin(t * 0.9F + b.pos.z));
        const float windZ = config_.windStrength * 0.24F * std::sin(t * 0.75F + b.pos.x * 0.8F + b.phase);
        const float turbY = 0.14F * std::sin(t * 1.4F + b.phase * 2.1F);
        const float drag = std::exp(-dt * 1.25F);

        b.vel.x = windX + (b.vel.x - windX) * drag;
        b.vel.y = (0.14F + turbY) + (b.vel.y - (0.14F + turbY)) * drag;
        b.vel.z = windZ + (b.vel.z - windZ) * drag;

        b.pos.x += b.vel.x * dt;
        b.pos.y += b.vel.y * dt;
        b.pos.z += b.vel.z * dt;

        for (std::size_t j = 0; j < i; ++j) {
            SimBubble& o = simBubbles_[j];
            if (!o.pinched) continue;
            const float dx = b.pos.x - o.pos.x, dy = b.pos.y - o.pos.y, dz = b.pos.z - o.pos.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float minD = (b.radius + o.radius) * 0.94F;
            if (dist > 0.001F && dist < minD) {
                const float push = (minD - dist) * 0.45F;
                const float nx = dx / dist, ny = dy / dist, nz = dz / dist;
                b.pos.x += nx * push; b.pos.y += ny * push; b.pos.z += nz * push;
                o.pos.x -= nx * push; o.pos.y -= ny * push; o.pos.z -= nz * push;
            }
        }

        if (b.age > b.maxAge || b.pos.y < b.radius * 0.85F || b.pos.x > 6.5F || std::abs(b.pos.z) > 4.5F) {
            emit_pop_droplets(b);
            simBubbles_.erase(simBubbles_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    for (std::size_t idx = droplets_.size(); idx > 0U; --idx) {
        const std::size_t i = idx - 1U;
        Droplet& d = droplets_[i];
        d.age += dt;
        d.vel.y -= 4.8F * dt;
        d.pos.x += d.vel.x * dt; d.pos.y += d.vel.y * dt; d.pos.z += d.vel.z * dt;
        if (d.age >= d.lifetime || d.pos.y < 0.01F) {
            droplets_.erase(droplets_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    rebuild_render_lists();
}

void BubbleMachineScene::rebuild_render_lists() {
    // Update animated fan blades
    for (std::size_t i = 0; i < kFanBlades; ++i) {
        const float a = fanAngle_ + (static_cast<float>(i) / static_cast<float>(kFanBlades)) * kTwoPi;
        GameRenderObject& o = renderObjects_[fanStartIndex_ + i];
        o.transform.position = {kMachineX + 0.36F, 0.88F + std::sin(a) * 0.07F, std::cos(a) * 0.07F};
        o.transform.rotation = quat_from_axis_angle({1, 0, 0}, a + 0.45F);
    }

    // Update rotating wand wheel spokes, rings, and dipped iridescent soap film discs
    gpuBubbles_.clear();
    gpuBubbles_.reserve(kWandCount + simBubbles_.size());
    for (std::size_t i = 0; i < kWandCount; ++i) {
        const float a = wheelAngle_ + (static_cast<float>(i) / static_cast<float>(kWandCount)) * kTwoPi;
        const float cy = kWheelY + std::sin(a) * kWheelRadius;
        const float cz = std::cos(a) * kWheelRadius;
        GameRenderObject& spoke = renderObjects_[wheelStartIndex_ + i * 2U];
        spoke.transform.position = {kWheelX, kWheelY + std::sin(a) * 0.16F, std::cos(a) * 0.16F};
        spoke.transform.rotation = quat_from_axis_angle({1, 0, 0}, kPi * 0.5F - a);

        GameRenderObject& ring = renderObjects_[wheelStartIndex_ + i * 2U + 1U];
        ring.transform.position = {kWheelX, cy, cz};
        ring.transform.rotation = {0, 0, 0, 1};

        if (cy >= 0.36F) {
            SoapBubbleInstance disc;
            disc.center = {kWheelX, cy, cz};
            disc.radius = 0.066F;
            disc.baseThicknessNm = config_.baseThicknessNm * 0.96F;
            disc.age01 = 0.12F;
            disc.phase = static_cast<float>(i) * 0.85F;
            disc.flatDisc = true;
            gpuBubbles_.push_back(disc);
        }
    }

    for (std::size_t idx = 0U; idx < simBubbles_.size(); ++idx) {
        const SimBubble& b = simBubbles_[idx];
        SoapBubbleInstance g;
        g.center = b.pos;
        g.radius = b.radius;
        g.velDir = b.vel;
        g.wobble = b.wobble;
        g.ringPos = b.ringPos;
        g.ringRadius = kWandRingRadius;
        g.attach = b.pinched ? 0.0F : std::max(0.08F, 1.0F - std::pow(b.age / std::max(0.08F, b.pinchDur), 2.8F) * 0.82F);
        g.pinchAge = b.pinchAge;
        g.baseThicknessNm = config_.baseThicknessNm * b.thickMul;
        g.age01 = std::clamp(b.age / std::max(b.maxAge, 0.1F), 0.0F, 1.0F);
        g.phase = b.phase;
        g.stretch = b.pinched
            ? std::max(0.0F, 0.36F - b.pinchAge * 0.45F) * 0.55F
            : 0.25F + 0.45F * std::min(1.0F, b.age / std::max(0.08F, b.pinchDur));
        g.flatDisc = false;
        g.fluidSlot = b.fluidSlot;
        g.fluidGeneration = b.fluidGeneration;

        // Detect closest touching bubble for Plateau double-bubble shared contact wall flattening
        float bestOverlap = 0.0F;
        for (std::size_t j = 0U; j < simBubbles_.size(); ++j) {
            if (j == idx) continue;
            const SimBubble& o = simBubbles_[j];
            const float dx = o.pos.x - b.pos.x, dy = o.pos.y - b.pos.y, dz = o.pos.z - b.pos.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float overlap = (b.radius + o.radius) - dist;
            if (overlap > bestOverlap) {
                bestOverlap = overlap;
                g.neighborCenter = o.pos;
                g.neighborRadius = o.radius;
            }
        }
        gpuBubbles_.push_back(g);
    }

    gpuSpray_.clear();
    gpuSpray_.reserve(droplets_.size());
    for (const Droplet& d : droplets_) {
        WaterSprayEffect s;
        s.position = d.pos;
        s.velocity = d.vel;
        s.radius = d.radius;
        s.opacity = 0.82F;
        s.age = d.age;
        s.lifetime = d.lifetime;
        gpuSpray_.push_back(s);
    }
}

void BubbleMachineScene::populate_view(PlayerRenderView& view) const {
    view.objects = renderObjects_;
    view.soapBubbles = gpuBubbles_;
    view.soapBubbleSeconds = simTime_;
    view.waterSpray = gpuSpray_;
}

} // namespace dve::player
