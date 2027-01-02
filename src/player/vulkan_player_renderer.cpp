#include "lamp_rows.hpp"
#include "xess.hpp"
#include "dve/hdri.hpp"
#include "dve/profiling.hpp"
#include "dve/inverse_voxel_lod.hpp"
#include "dve/weather_light.hpp"
#include "dve/render/light_kinds.hpp"
#include "dve/render/image_denoiser.hpp"
#include "dve/render/scene_lighting.hpp"
#include "dve/render/polygon_lod.hpp"
#include "dve/player/vulkan_player_renderer.hpp"
#include "effects_scene.hpp"
#include "virtual_transport.hpp"
#include "env_switch.hpp"
#include "effects_pass.hpp"
#include "finish_pass.hpp"
#include "cloud_formation.hpp"
#include "fog_pass.hpp"
#include "screen_shadow_pass.hpp"
#include "stencil_shadow_pass.hpp"
#include "ray_shadow_pass.hpp"
#include "dve/render/light_probe_bake.hpp"
#include "foliage_pass.hpp"
#include "motion_pass.hpp"
#include "visibility_selector.hpp"
#include "gi_selector.hpp"
#include "grid_stream.hpp"
#include "sparse_light_grid.hpp"
#include "rtp_volume_pass.hpp"
#include "resident_foundry.hpp"
#include "dve/player/split_rc_probe_layout.hpp"
#include "dve/player/indirect_lighting_ownership.hpp"

#include <limits>
#include <bit>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <cstring>
#include <future>
#include <iterator>
#include <map>
#include <optional>
#include <tuple>
#include <numbers>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "dve/environment_lighting.hpp"
#include "dve/game_world.hpp"
#include "dve/gpu_render_environment.hpp"
#include "dve/render/atmosphere.hpp"
#include "dve/render/cascaded_shadow_atlas.hpp"
#include "dve/render/cascaded_shadow_map.hpp"
#include "dve/render/environment_lighting_gpu.hpp"
#include "dve/render/local_light_probes_gpu.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/render/openpbr_restir_gpu_executor.hpp"
#include "dve/render/water_whitewater_gpu_executor.hpp"
#include "bubble_pass.hpp"
#include "dve/render/mesh_rhi_mirror.hpp"
#include "polygon_clusters.hpp"
#include "dve/render/scene_voxel_grid.hpp"
#include "dve/render/voxel_surface_mesher.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include "dve/transform.hpp"
#include "crystal_pass.hpp"
#include "wet_map_pass.hpp"
#include "hud_pass.hpp"
#include "lightning_pass.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {

using Clock = std::chrono::steady_clock;
constexpr float kLampNearest = 0.03F;
constexpr float kAroundDegrees = 72.0F; // a wider lamp takes four maps that see everything
// The atlas with room for `maps` of them
struct ShadowGrid { std::uint32_t across{1U}, down{1U}; };
ShadowGrid shadow_grid(std::uint32_t maps) noexcept { const std::uint32_t across = maps <= 1U ? 1U : maps <= 4U ? 2U : maps <= 9U ? 3U : 4U; return {across, std::max(1U, (maps + across - 1U) / across)}; }
// Adds the maps of a lamp behind those that are there: one along its cone, or four along the corners of a tetrahedron. Returns the row for
// shaders/common/lamp_maps.hlsli; its axes must be found there the same way.
std::array<float, 4> aim_lamp_maps(render::CascadedShadowPlan& plan, Float3 at, Float3 way, float coneDegrees, float farthest, float radius) {
    const bool around = coneDegrees > kAroundDegrees; const std::uint32_t count = around ? 4U : 1U, first = static_cast<std::uint32_t>(plan.cascades.size()); if (first + count > render::kMaximumShadowMaps) return {};
    const float wide = around ? 2.9F : std::tan(std::min(coneDegrees + 1.5F, 74.0F) * 0.017453293F), k = 0.57735027F;
    const std::array<Float3, 4> corners{{{k, k, k}, {k, -k, -k}, {-k, k, -k}, {-k, -k, k}}};
    for (std::uint32_t i = 0; i < count; ++i) {
        render::CascadedShadowCascade c; const Float3 f = around ? corners[i] : way, side = std::abs(f.y) > 0.98F ? Float3{1.0F, 0.0F, 0.0F} : Float3{0.0F, 1.0F, 0.0F};
        Float3 r{f.y * side.z - f.z * side.y, f.z * side.x - f.x * side.z, f.x * side.y - f.y * side.x}; const float l = 1.0F / std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z); r = {r.x * l, r.y * l, r.z * l};
        c.center = c.snappedCenter = at; c.lightForward = f; c.lightRight = r; c.lightUp = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
        c.radiusMeters = farthest; c.minimumLightDepth = kLampNearest; c.maximumLightDepth = farthest; c.lampTangent = wide; c.splitFarMeters = farthest; c.index = first + i;
        c.texelSizeMeters = 2.0F * wide * 2.0F / static_cast<float>(std::max(plan.settings.cascadeResolution, 1U)); // at two metres
        plan.cascades.push_back(c); ++plan.lampMaps;
    }
    return {around ? -static_cast<float>(first + 1U) : static_cast<float>(first + 1U), wide, farthest, radius};
}
// Adds a map behind all others that looks down along the rain, for shaders/common/rain_shelter.hlsli, whose axes these are.
// Returns the two rows it needs. `wide`: metres from the middle to the sides.
std::pair<std::array<float, 4>, std::array<float, 4>> aim_rain_map(render::CascadedShadowPlan& plan, Float3 eye, float slantX, float slantZ, float wide) {
    constexpr float kReach = 80.0F; const auto index = static_cast<std::uint32_t>(plan.cascades.size());
    if (index >= render::kMaximumShadowMaps) return {};
    const auto dot = [](Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }; const auto one = [&](Float3 v) { const float l = 1.0F / std::sqrt(dot(v, v)); return Float3{v.x * l, v.y * l, v.z * l}; };
    const Float3 f = one({slantX, -1.0F, slantZ}), r = one({f.y, -f.x, 0.0F}), u{r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
    render::CascadedShadowCascade c; c.texelSizeMeters = 2.0F * wide / static_cast<float>(std::max(plan.settings.cascadeResolution, 1U));
    // The map moves by whole texels, so that the edge of a dry patch does not crawl
    const float step = 8.0F * c.texelSizeMeters, a = std::round(dot(eye, r) / step) * step, b = std::round(dot(eye, u) / step) * step, d = std::round(dot(eye, f));
    c.center = c.snappedCenter = {r.x * a + u.x * b + f.x * d, r.y * a + u.y * b + f.y * d, r.z * a + u.z * b + f.z * d};
    c.lightForward = f; c.lightRight = r; c.lightUp = u; c.radiusMeters = wide; c.index = index; c.splitFarMeters = wide;
    c.minimumLightDepth = dot(c.center, f) - kReach; c.maximumLightDepth = dot(c.center, f) + kReach;
    plan.cascades.push_back(c); ++plan.lampMaps;
    return {{c.center.x, c.center.y, c.center.z, wide}, {slantX, slantZ, static_cast<float>(index), 0.0F}};
}
// The black light as shaders/common/black_light.hlsli reads it.
std::array<float, 12> black_light_rows(const RenderEnvironment::BlackLight& b, Float3 eye, Float3 forward) noexcept {
    const float d = 0.017453293F, flat = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    // Held: turn and tilt are away from where the eye looks. Standing: they are its own, and
    // turning the camera must not swing a fixture that has not moved.
    const float yaw = (b.atEye && flat > 1.0e-5F ? std::atan2(forward.x, -forward.z) : 0.0F) + b.turnDegrees * d;
    const float pitch = std::clamp((b.atEye ? std::atan2(forward.y, flat) : 0.0F) + b.tiltDegrees * d, -1.5707F, 1.5707F); const Float3 at = b.atEye ? eye : b.place;
    return {at.x, at.y, at.z, b.strength, std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch), b.coneDegrees >= 179.0F ? -1.0F : std::cos(b.coneDegrees * d), b.violet, b.shortwave, b.offSeconds, b.reachMeters};
}
using rhi::ResourceState;

double milliseconds_since(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

void set_error(std::string* error, std::string message) {
    if (error) *error = std::move(message);
}

std::vector<std::byte> copy_bytes(std::span<const std::byte> bytes) {
    return {bytes.begin(), bytes.end()};
}

Float3 vsub(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float vdot(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 vcross(Float3 a, Float3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Float3 unit(Float3 v, Float3 fallback) noexcept {
    const float length = std::sqrt(vdot(v, v));
    return length > 1.0e-20F ? Float3{v.x / length, v.y / length, v.z / length} : fallback;
}

// Column-major 4x4 (element [column * 4 + row]), the layout HLSL float4x4 reads with mul(M, v).
using Matrix = std::array<float, 16>;

Matrix multiply(const Matrix& a, const Matrix& b) noexcept {
    Matrix result{};
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0F;
            for (int k = 0; k < 4; ++k) sum += a[static_cast<std::size_t>(k * 4 + row)] * b[static_cast<std::size_t>(column * 4 + k)];
            result[static_cast<std::size_t>(column * 4 + row)] = sum;
        }
    return result;
}

// The same view for places that are given from `eye` on. Inverted, it stays exact however far from the origin the camera is.
Matrix seen_from(Matrix view, Float3 eye) noexcept {
    for (std::size_t row = 0; row < 4U; ++row)
        view[12U + row] = static_cast<float>(static_cast<double>(view[row]) * eye.x + static_cast<double>(view[4U + row]) * eye.y + static_cast<double>(view[8U + row]) * eye.z + view[12U + row]);
    return view;
}

float half_to_float(std::uint16_t h) noexcept {
    const std::uint32_t sign = (h & 0x8000U) << 16U, exponent = (h >> 10U) & 31U, mantissa = h & 1023U;
    if (exponent == 0U) { const float f = std::ldexp(static_cast<float>(mantissa), -24); return sign != 0U ? -f : f; }
    return std::bit_cast<float>(sign | ((exponent == 31U ? 255U : exponent + 112U) << 23U) | (mantissa << 13U));
}
// General 4x4 inverse (column-major). A singular matrix returns identity; callers only invert
// view-projection matrices built from a valid camera.
Matrix invert(const Matrix& m) noexcept {
    Matrix inv{};
    inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
    const float determinant = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
    if (std::abs(determinant) < 1.0e-20F)
        return {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const float scale = 1.0F / determinant;
    for (float& value : inv) value *= scale;
    return inv;
}

struct CameraFrame {
    Matrix viewProjection{};
    Float3 position{};
    Float3 forward{0.0F, 0.0F, -1.0F};
    float nearPlane{}, farPlane{};
};

// Right-handed view looking down -Z; Vulkan clip space: depth 0 (near) .. 1 (far) and NDC +Y
// pointing down, so the projection negates Y (positive-height viewports throughout).
CameraFrame camera_frame(const render::PolygonCamera& camera, float aspect) noexcept {
    CameraFrame frame;
    frame.position = camera.position;
    const Float3 forward = unit(vsub(camera.target, camera.position), {0.0F, 0.0F, -1.0F});
    const Float3 right = unit(vcross(forward, camera.up), {1.0F, 0.0F, 0.0F});
    const Float3 up = vcross(right, forward);
    frame.forward = forward;
    const Matrix view{
        right.x, up.x, -forward.x, 0.0F,
        right.y, up.y, -forward.y, 0.0F,
        right.z, up.z, -forward.z, 0.0F,
        -vdot(right, camera.position), -vdot(up, camera.position), vdot(forward, camera.position), 1.0F};
    const float nearPlane = std::max(camera.nearPlane, 1.0e-4F);
    const float farPlane = std::max(camera.farPlane, nearPlane * 1.001F);
    frame.nearPlane = nearPlane; frame.farPlane = farPlane;
    const float f = 1.0F / std::tan(std::clamp(camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F);
    Matrix projection{};
    projection[0] = f / std::max(aspect, 1.0e-6F);
    projection[5] = -f;
    projection[10] = farPlane / (nearPlane - farPlane);
    projection[11] = -1.0F;
    projection[14] = nearPlane * farPlane / (nearPlane - farPlane);
    frame.viewProjection = multiply(projection, view);
    return frame;
}

std::array<float, 16> rigid_matrix(const RigidTransform& transform) noexcept {
    const Float3 x = transform_vector(transform, {1.0F, 0.0F, 0.0F});
    const Float3 y = transform_vector(transform, {0.0F, 1.0F, 0.0F});
    const Float3 z = transform_vector(transform, {0.0F, 0.0F, 1.0F});
    return {x.x, x.y, x.z, 0.0F, y.x, y.y, y.z, 0.0F, z.x, z.y, z.z, 0.0F,
            transform.position.x, transform.position.y, transform.position.z, 1.0F};
}

// Sky light from the environment's sky/ground colours: the same hemisphere the CPU renderer
// uses for ambient (ShadeAmbient), as a small cube the IBL baker integrates.
// The environment's sky model. Physical sky: built for the sun at azimuth 0 and an elevation
// rounded to whole degrees, and queried with directions rotated by the sun's real azimuth, so
// turning the sun costs no new atmosphere tables (a new elevation builds them, ~0.2 s).
// What a light is to a camera for infrared. A light that is redder than white has more infrared than red, a blue sky next to none.
Float3 infrared_light(Float3 c, RenderEnvironment::Sight sight) noexcept {
    const float infrared = c.x * std::pow(std::clamp(c.x / std::max(c.y, 1.0e-5F), 0.25F, 2.2F), 1.6F);
    if (sight == RenderEnvironment::Sight::Aerochrome) return {infrared, c.x, c.y};
    if (sight == RenderEnvironment::Sight::FalseColor) return {infrared, 0.55F * infrared + 0.45F * c.x, 0.15F * infrared + 0.85F * c.x};
    return {infrared, infrared, infrared};
}
struct SkySampler {
    RenderEnvironment environment;
    bool physical{};
    float cosAzimuth{1.0F}, sinAzimuth{};

    [[nodiscard]] Float3 canonical(Float3 d) const noexcept {
        return {d.x * cosAzimuth + d.z * sinAzimuth, d.y, -d.x * sinAzimuth + d.z * cosAzimuth};
    }
    float sunShare{1.0F}, skyShare{1.0F}; // what clouds leave of a physical sky's light; elsewhere the scene's colours hold it already
    [[nodiscard]] Float3 radiance(Float3 d) const { return clouded(seen(render::sky_radiance(environment, physical ? canonical(d) : d)), skyShare); }
    [[nodiscard]] Float3 irradiance(Float3 d) const { return clouded(seen(render::sky_irradiance(environment, physical ? canonical(d) : d)), skyShare); }
    [[nodiscard]] Float3 clouded(Float3 c, float share) const noexcept { return physical ? Float3{c.x * share, c.y * share, c.z * share} : c; }
    // In a physical sky the light turns infrared here, elsewhere the scene's colours have done so already (render)
    [[nodiscard]] Float3 seen(Float3 c) const noexcept { return physical && environment.vision.infrared() ? infrared_light(c, environment.vision.sight) : c; }
    // Colour x intensity x transmittance at the observer (colour x intensity in Colours mode).
    [[nodiscard]] Float3 sun_light() const {
        if (physical) return clouded(seen(render::sun_irradiance(environment)), sunShare);
        return {environment.sunColor.x * environment.sunIntensity, environment.sunColor.y * environment.sunIntensity,
                environment.sunColor.z * environment.sunIntensity};
    }
};

EnvironmentLightingAsset sky_environment_asset(const SkySampler& sky, bool studio) {
    const bool physical = sky.physical || sky.environment.hdri;
    const std::uint32_t kResolution = studio ? 64U : physical ? 32U : 16U;
    EnvironmentLightingAsset asset;
    asset.name = "Player sky";
    asset.sourceRadiance.resolution = kResolution;
    asset.sourceRadiance.texels.resize(6ULL * kResolution * kResolution);
    for (std::uint32_t face = 0; face < 6U; ++face)
        for (std::uint32_t y = 0; y < kResolution; ++y)
            for (std::uint32_t x = 0; x < kResolution; ++x) {
                const Float3 d = cube_lookup_to_direction(static_cast<CubeFace>(face),
                    {(static_cast<float>(x) + 0.5F) / kResolution, (static_cast<float>(y) + 0.5F) / kResolution});
                // Colours mode: the sky/ground blend; Physical: the atmosphere (same convention).
                asset.sourceRadiance.texels[asset.sourceRadiance.face_offset(static_cast<CubeFace>(face)) +
                                            static_cast<std::size_t>(y) * kResolution + x] =
                    sky.environment.hdri ? sky.environment.hdri->filtered(d) : sky.radiance(d);
            }
    IblBakeSettings settings;
    settings.irradianceResolution = 8U;
    settings.specularResolution = studio ? 64U : 16U; // lamps have edges
    settings.specularMipLevels = 5U;
    settings.sampleCount = 64U;
    settings.brdfResolution = 32U;
    asset.baked = bake_image_based_lighting(asset.sourceRadiance, settings);
    asset.recompute_content_hash();
    return asset;
}

std::uint16_t float_to_half(float value) noexcept {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    const std::uint32_t sign = (bits >> 16U) & 0x8000U;
    const std::int32_t exponent = static_cast<std::int32_t>((bits >> 23U) & 0xFFU) - 127 + 15;
    std::uint32_t mantissa = bits & 0x7FFFFFU;
    if (exponent >= 31) return static_cast<std::uint16_t>(sign | 0x7BFFU);   // clamp to the largest finite half
    if (exponent <= 0) {
        if (exponent < -10) return static_cast<std::uint16_t>(sign);
        mantissa = (mantissa | 0x800000U) >> static_cast<std::uint32_t>(1 - exponent);
        return static_cast<std::uint16_t>(sign | ((mantissa + 0x1000U) >> 13U));
    }
    return static_cast<std::uint16_t>(sign | (static_cast<std::uint32_t>(exponent) << 10U) | ((mantissa + 0x1000U) >> 13U));
}

const std::array<VoxelMaterialDefinition, 256>& default_palette() {
    static const std::array<VoxelMaterialDefinition, 256> palette = [] {
        std::array<VoxelMaterialDefinition, 256> result{};
        for (std::size_t id = 0; id < result.size(); ++id) result[id] = default_voxel_material(static_cast<MaterialId>(id));
        return result;
    }();
    return palette;
}

// Cache prototype order and bounds across frames. Compute produces one bit per
// placement. A dedicated coherent buffer is polled only after its producer finishes.
struct ScatterStream {
    using Row = std::array<float, 4>;
    std::vector<const StreamPlacement*> order;
    std::vector<Row> rows;
    std::vector<std::uint32_t> mask;
    std::uint64_t revision{};
    const StreamPlacement* source{};
    rhi::BufferHandle input{}, output{};
    rhi::BindGroupLayoutHandle layout{};
    rhi::BindGroupHandle group{};
    rhi::ComputePipelineHandle pipeline{};
    rhi::FenceHandle pending{};
    bool valid{}, dirty{true}, disabled{};
    std::size_t capacity{};
    Float3 anchor{}, heading{};

    void release(rhi::VulkanDevice& device) {
        if (pending) (void)device.wait(pending, nullptr);
        if (group) (void)device.destroy_bind_group(group, nullptr);
        if (input) (void)device.destroy_buffer(input, nullptr);
        if (output) (void)device.destroy_buffer(output, nullptr);
        if (pipeline) (void)device.destroy_compute_pipeline(pipeline, nullptr);
        if (layout) (void)device.destroy_bind_group_layout(layout, nullptr);
        group = {}; input = {}; output = {}; pipeline = {}; layout = {}; pending = {};
        capacity = 0;
    }

    bool allocate(rhi::VulkanDevice& device) {
        if (capacity >= rows.size()) return true;
        release(device);
        rhi::BindGroupLayoutDesc ld;
        ld.bindings = {{0U,rhi::BindingType::StorageBufferReadOnly,rhi::ShaderStage::Compute},
                       {1U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute}};
        layout = device.create_bind_group_layout(ld, nullptr);
        if (!layout) return false;
        rhi::ComputePipelineDesc pd;
        pd.debugName = "scatter residency";
        pd.bytecode = copy_bytes(shader_blobs::player_scatter_cs());
        pd.bindGroupLayouts = {layout};
        pipeline = device.create_compute_pipeline(pd, nullptr);
        if (!pipeline) return false;
        capacity = std::bit_ceil(rows.size());
        const auto bytes = capacity * sizeof(Row);
        const auto words = (capacity / 32) * sizeof(std::uint32_t);
        input = device.create_buffer({bytes,rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination,
            rhi::MemoryDomain::Upload,"scatter bounds",ResourceState::ShaderRead}, nullptr);
        output = device.create_buffer({words,rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource,
            rhi::MemoryDomain::Readback,"scatter visibility",ResourceState::ShaderRead}, nullptr);
        if (!input || !output) return false;
        rhi::BindGroupDesc gd;
        gd.layout = layout;
        gd.entries = {{0U,input,{},0U,bytes,{}},{1U,output,{},0U,words,{}}};
        group = device.create_bind_group(gd, nullptr);
        return static_cast<bool>(group);
    }

    bool dispatch(rhi::VulkanDevice& device) {
        if (!allocate(device)) return false;
        const auto upload = std::span(rows).first(dirty ? rows.size() : 2U);
        if (!device.write_buffer(input, 0, std::as_bytes(upload), nullptr)) return false;
        const auto cmd = device.begin_commands(rhi::QueueKind::Compute,"scatter visibility", nullptr);
        if (!cmd || !device.bind_compute_bind_group(cmd,0U,group,nullptr) ||
            !device.dispatch(cmd,pipeline,static_cast<std::uint32_t>(mask.size()),1U,1U,nullptr)) return false;
        pending = device.submit(cmd, nullptr);
        return static_cast<bool>(pending);
    }

    void prepare(rhi::VulkanDevice& device, const PlayerRenderView& view,
                 const VulkanPlayerRendererOptions& options, const CameraFrame& camera,
                 PlayerRenderStats& stats) {
        const auto ground = view.groundInstances;
        const auto count = ground.size() + options.placements.size();
        stats.scatterTotal = count;
        const bool changed = order.size() != count || source != ground.data() ||
            revision != view.groundRevision || (!ground.empty() && !view.groundRevision);
        if (changed) {
            source = ground.data();
            revision = view.groundRevision;
            order.clear();
            for (const auto& e : options.placements) order.push_back(&e);
            for (const auto& e : ground) order.push_back(&e);
            std::stable_sort(order.begin() + options.placements.size(),order.end(),[](auto a,auto b) {
                return a->prototype->contentHash < b->prototype->contentHash;
            });
            dirty = true;
            valid = false;
            mask.clear();
            if (options.scatterRange > 0 && options.skipHidden && count) {
                mask.resize((count + 31) / 32);
                rows.assign(mask.size()*32 + 2, Row{0,0,0,-1});
                for (std::size_t i = 0; i < count; ++i) {
                    const auto& e = *order[i];
                    const auto& b = e.prototype->bounds;
                    const auto p = e.transform.position;
                    auto extent = [](float a, float b, float scale) {
                        return std::max(std::abs(a),std::abs(b))*scale;
                    };
                    const Float3 r{extent(b.minimum.x,b.maximum.x,e.scale.x),
                        extent(b.minimum.y,b.maximum.y,e.scale.y),extent(b.minimum.z,b.maximum.z,e.scale.z)};
                    rows[i+2] = {p.x,p.y,p.z,std::sqrt(vdot(r,r))};
                }
            }
        }
        if (mask.empty()) return;
        if (pending && device.fence_complete(pending)) {
            if (!dirty) {
                valid = device.read_completed_buffer(output,pending,std::as_writable_bytes(std::span(mask)));
                if (!valid) disabled = true;
            }
            pending = {};
        }
        const float guard = std::clamp(options.scatterRange * .05F, .25F, 4.F);
        const Float3 dir = options.scatterVr ? Float3{} : camera.forward;
        const auto d = vsub(camera.position,anchor);
        const auto turn = vsub(dir,heading);
        if (valid && vdot(d,d) <= guard*guard && vdot(turn,turn) <= .0025F) {
            stats.scatterGpu = true;
            return;
        }
        valid = false;
        const float reach = options.scatterRange + guard;
        const float rear = options.scatterRange * .25F + guard;
        if (!pending && !disabled && mask.size() <= 65535) {
            anchor = camera.position;
            heading = dir;
            rows[0] = {anchor.x,anchor.y,anchor.z,reach};
            rows[1] = {dir.x,dir.y,dir.z,rear};
            disabled = !dispatch(device);
            dirty = false;
        }
        // First frame, teleport, changed population or unavailable compute.
        std::fill(mask.begin(),mask.end(),0U);
        for (std::size_t i = 0; i < count; ++i) {
            const auto& b = rows[i+2];
            auto delta = vsub(Float3{b[0],b[1],b[2]},camera.position);
            if (vdot(delta,delta) <= (reach+b[3])*(reach+b[3]) && vdot(delta,dir) >= -rear-b[3])
                mask[i/32] |= 1U << (i%32);
        }
    }
};

// Precision choices are immutable for the lifetime of a renderer so that
// render pass formats and cached pipelines always match their attachments.
struct Precision {
    using Format = rhi::TextureFormat;
    Format hdr = Format::RGBA16Float, raw = hdr, history = hdr, taa = hdr, clouds = hdr, sky = hdr;
    bool halfMath = false;
    bool parse(std::string* error) {
        const char* requested = std::getenv("DVE_FP32");
        std::string_view list = requested ? requested : "";
        if (list == "none") list = {};
        while (!list.empty()) {
            const auto end = list.find(',');
            const auto token = list.substr(0, end);
            if (token == "all") hdr = raw = history = taa = clouds = sky = Format::RGBA32Float;
            else if (token == "hdr") hdr = Format::RGBA32Float;
            else if (token == "raw") raw = Format::RGBA32Float;
            else if (token == "history") history = Format::RGBA32Float;
            else if (token == "taa") taa = Format::RGBA32Float;
            else if (token == "clouds") clouds = Format::RGBA32Float;
            else if (token == "sky") sky = Format::RGBA32Float;
            else {
                set_error(error, "DVE_FP32 expects all, none or a list of hdr,raw,history,taa,clouds,sky");
                return false;
            }
            if (end == std::string_view::npos) break;
            list.remove_prefix(end+1);
            if (list.empty()) {
                set_error(error, "DVE_FP32 expects all, none or a list of hdr,raw,history,taa,clouds,sky");
                return false;
            }
        }
        bool valid = true;
        halfMath = env_toggle("DVE_FP16_MATH", false, &valid);
        if (!valid) {
            set_error(error, "DVE_FP16_MATH expects 1 or 0");
            return false;
        }
        return true;
    }
    static unsigned bits(Format f) { return f==Format::RGBA32Float ? 32U : 16U; }
};

// Store only the selected representation, including the two cached cloud slots.
class RadiancePixels {
    std::vector<std::uint16_t> half_;
    std::vector<float> full_;
public:
    void resize(std::size_t size, rhi::TextureFormat format) {
        if (format == rhi::TextureFormat::RGBA32Float) full_.resize(size);
        else half_.resize(size);
    }
    void write(std::size_t i, float value) {
        if (full_.empty()) half_[i] = float_to_half(value);
        else full_[i] = value;
    }
    void rgb(std::size_t i, Float3 value) {
        write(i,value.x); write(i+1,value.y); write(i+2,value.z); write(i+3,1.F);
    }
    std::span<const std::byte> bytes() const {
        return full_.empty() ? std::as_bytes(std::span(half_)) : std::as_bytes(std::span(full_));
    }
    std::size_t pitch(std::size_t width) const { return width * (full_.empty() ? 8U : 16U); }
};

class VulkanPlayerRenderer final : public IPlayerRenderer {
    Precision precision_;
    bool precisionLogged_{};

public:
    explicit VulkanPlayerRenderer(VulkanPlayerRendererOptions options) : options_(std::move(options)) {}

    ~VulkanPlayerRenderer() override {
        if (!device_) return;
        // The SDK owns resources referenced by the in-flight command buffers.
        if (xess_) device_->wait_idle();
        else device_->before_reuse();
        std::string ignored;
        resident_.release();
        crystals_.reset(); crystalLight_.reset();
        motion_.reset();
        voxelMeshes_.clear(); sharedVoxelMeshes_.clear(); visualLods_.clear();
        polygonMeshes_.clear();
        foliage_.reset();
        restirExecutor_.reset();
        whitewaterExecutor_.reset();
        bubbles_.reset();
        fog_.reset(); wetMap_.reset(); lightning_.reset(); hudPass_.reset(); screenShadows_.reset(); virtualShadows_.reset(); bakedShadows_.reset(); stencilShadows_.reset(); rayShadows_.reset(); effects_.reset(); finish_.reset();
        destroy_targets();
        xess_.reset();
        if (linearConstants_) (void)device_->destroy_buffer(linearConstants_, &ignored);
        for (auto p : {aaPipeline_, aaCopyOffscreen_, aaCopySwapchain_, velocityPipeline_}) if (p) (void)device_->destroy_graphics_pipeline(p, &ignored);
        for (auto b : aaConstants_) if (b) (void)device_->destroy_buffer(b, &ignored);
        if (aaLayout_) (void)device_->destroy_bind_group_layout(aaLayout_, &ignored);
        if (presentPipelineSwapchain_) (void)device_->destroy_graphics_pipeline(presentPipelineSwapchain_, &ignored);
        if (presentPipelineOffscreen_) (void)device_->destroy_graphics_pipeline(presentPipelineOffscreen_, &ignored);
        drop_shapes(); if (shapesSampler_) (void)device_->destroy_sampler(shapesSampler_, &ignored);
        for (const auto p : {cloudPipeline_, cloudOverPipeline_}) if (p) (void)device_->destroy_graphics_pipeline(p, &ignored);
        for (const auto b : cloudConstants_) if (b) (void)device_->destroy_buffer(b, &ignored);
        if (presentLayout_) (void)device_->destroy_bind_group_layout(presentLayout_, &ignored);
        if (presentSampler_) (void)device_->destroy_sampler(presentSampler_, &ignored);
        if (depthSampler_) (void)device_->destroy_sampler(depthSampler_, &ignored);
        for(const auto& entry:splitBufferCache_)if(entry.second.buffer)(void)device_->destroy_buffer(entry.second.buffer,&ignored);
        for(const auto& entry:splitStageCache_){if(entry.second.pipeline)(void)device_->destroy_compute_pipeline(entry.second.pipeline,&ignored);if(entry.second.layout)(void)device_->destroy_bind_group_layout(entry.second.layout,&ignored);}
        scatter_.release(*device_);
        if (splitProbePipeline_) (void)device_->destroy_compute_pipeline(splitProbePipeline_, &ignored);
        if (splitProbeLayout_) (void)device_->destroy_bind_group_layout(splitProbeLayout_, &ignored);
        if (splitTracePipeline_) (void)device_->destroy_compute_pipeline(splitTracePipeline_, &ignored);
        if (splitTraceLayout_) (void)device_->destroy_bind_group_layout(splitTraceLayout_, &ignored);
        if (splitSurfacePipeline_) (void)device_->destroy_compute_pipeline(splitSurfacePipeline_, &ignored);
        if (splitSurfaceLayout_) (void)device_->destroy_bind_group_layout(splitSurfaceLayout_, &ignored);
        if (giPipeline_) (void)device_->destroy_graphics_pipeline(giPipeline_, &ignored);
        if (restirGiPipeline_) (void)device_->destroy_graphics_pipeline(restirGiPipeline_, &ignored);
        if (giTemporalPipeline_) (void)device_->destroy_graphics_pipeline(giTemporalPipeline_, &ignored);
        if (giUpsamplePipeline_) (void)device_->destroy_graphics_pipeline(giUpsamplePipeline_, &ignored);
        if (rcCascadePipeline_) (void)device_->destroy_graphics_pipeline(rcCascadePipeline_, &ignored);
        if (rcGatherPipeline_) (void)device_->destroy_graphics_pipeline(rcGatherPipeline_, &ignored);
        for (rhi::BufferHandle& buffer : rcConstants_)
            if (buffer) { (void)device_->destroy_buffer(buffer, &ignored); buffer = {}; }
        if (aerialTransmittanceView_) (void)device_->destroy_texture_view(aerialTransmittanceView_, &ignored);
        if (aerialInscatterView_) (void)device_->destroy_texture_view(aerialInscatterView_, &ignored);
        if (aerialTransmittance_) (void)device_->destroy_texture(aerialTransmittance_, &ignored);
        if (aerialInscatter_) (void)device_->destroy_texture(aerialInscatter_, &ignored);
        if (aerialSampler_) (void)device_->destroy_sampler(aerialSampler_, &ignored);
        drop_world();
        if (skyRadianceView_) (void)device_->destroy_texture_view(skyRadianceView_, &ignored);
        if (skyIrradianceView_) (void)device_->destroy_texture_view(skyIrradianceView_, &ignored);
        if (skyRadianceTexture_) (void)device_->destroy_texture(skyRadianceTexture_, &ignored);
        if (skyIrradianceTexture_) (void)device_->destroy_texture(skyIrradianceTexture_, &ignored);
        if (skySampler_) (void)device_->destroy_sampler(skySampler_, &ignored);
        if (rcDummyView_) (void)device_->destroy_texture_view(rcDummyView_, &ignored);
        if (rcDummy_) (void)device_->destroy_texture(rcDummy_, &ignored);
        for (RtpFrame& frame : rtpFrames_) {
            if (frame.photonGroup) (void)device_->destroy_bind_group(frame.photonGroup,&ignored);
            if (frame.cells) (void)device_->destroy_buffer(frame.cells, &ignored);
            if (frame.constants) (void)device_->destroy_buffer(frame.constants, &ignored);
        }
        for(auto p:{photonClear_,photonTrace_,photonResolve_}) if(p) (void)device_->destroy_compute_pipeline(p,&ignored);
        if(photonLayout_) (void)device_->destroy_bind_group_layout(photonLayout_,&ignored);
        if(photonMap_) (void)device_->destroy_buffer(photonMap_,&ignored);
        if (rtpPipeline_) (void)device_->destroy_graphics_pipeline(rtpPipeline_, &ignored);
        if (rtpLayout_) (void)device_->destroy_bind_group_layout(rtpLayout_, &ignored);
        if (gridPalette_) (void)device_->destroy_buffer(gridPalette_, &ignored);
        if (tracedAoPipeline_) (void)device_->destroy_graphics_pipeline(tracedAoPipeline_, &ignored);
        if (aoPipeline_) (void)device_->destroy_graphics_pipeline(aoPipeline_, &ignored);
        if (aoLayout_) (void)device_->destroy_bind_group_layout(aoLayout_, &ignored);
        if (gridBuffer_) (void)device_->destroy_buffer(gridBuffer_, &ignored);
        if (stagedBuffer_) (void)device_->destroy_buffer(stagedBuffer_, &ignored);
        if (stagedPalette_) (void)device_->destroy_buffer(stagedPalette_, &ignored);
        if (effectsFrame_) (void)device_->destroy_buffer(effectsFrame_, &ignored);
        if (effectsBulk_) (void)device_->destroy_buffer(effectsBulk_, &ignored);
        if (aoConstants_) (void)device_->destroy_buffer(aoConstants_, &ignored);
        if (presentConstants_) (void)device_->destroy_buffer(presentConstants_, &ignored);
        if (composeConstants_) (void)device_->destroy_buffer(composeConstants_, &ignored);
        if (composePipeline_) (void)device_->destroy_graphics_pipeline(composePipeline_, &ignored);
        if (triangleIndices_) (void)device_->destroy_buffer(triangleIndices_, &ignored);
        if (live_.valid()) (void)render::destroy_live_environment_renderer(*device_, live_, &ignored);
        for (auto& capture : localReflectionGpu_)
            if(capture.texture)(void)render::destroy_local_reflection_capture(
                *device_,capture,&ignored);
        for (auto* lighting : {&lighting_, &otherLighting_}) if (lighting->valid()) (void)render::destroy_environment_lighting(*device_, *lighting, &ignored);
        if (atlas_.valid()) (void)render::destroy_cascaded_shadow_atlas(*device_, atlas_, &ignored);
        if (swapchain_) (void)device_->destroy_swapchain(swapchain_, &ignored);
        if (gpuTimestamps_) (void)device_->destroy_timestamp_query_pool(gpuTimestamps_, &ignored);
        if (liveClock_) (void)device_->destroy_timestamp_query_pool(liveClock_, &ignored);
    }

    bool initialize(std::string* error) {
        if (!shader_blobs::available()) {
            set_error(error, "this build has no compiled Vulkan player shaders (DXC with SPIR-V output was not found at configure time)");
            return false;
        }
        if (options_.xess!="off") {
            if (options_.denoiser) {set_error(error,"XeSS and network denoising cannot run together"); return false;}
            options_.temporalAntiAliasing=true;
            std::string why;
            xess_=load_xess(options_.xess,why);
            if (!xess_) {set_error(error,why); return false;}
            auto cache=options_.pipelineCacheFile;
            if (const char* file=std::getenv("DVE_PSO_CACHE_FILE"); cache.empty() && file && *file) cache=file;
            device_=std::make_unique<rhi::VulkanDevice>(std::move(cache),*xess_);
        } else device_ = options_.pipelineCacheFile.empty() ? std::make_unique<rhi::VulkanDevice>() : std::make_unique<rhi::VulkanDevice>(options_.pipelineCacheFile);
        device_->build_pipelines_in_background(true); // the first start of a game waits for the slowest shader, not for all of them in turn
        if (device_->status() != rhi::DeviceStatus::Ready) {
            set_error(error, "Vulkan device unavailable: " + std::string(device_->device_loss_reason()));
            return false;
        }
        if (!precision_.parse(error)) return false;
        const auto& caps = device_->capabilities();
        if (precision_.halfMath && (!caps.shaderFloat16 || shader_blobs::player_gi_half_ps().empty())) {
            set_error(error, "Native FP16 GI filter unavailable on this Vulkan device or build");
            return false;
        }
        // A non-empty override is a complete selection, even at reference quality.
        // FP32 clouds/TAA are sampled with the default linear sampler and the
        // fading-cloud pass blends into the clouds target; linear filtering and
        // colour-attachment blending are optional Vulkan format features for
        // RGBA32Float, so both belong in the capability gate.
        const char* list = std::getenv("DVE_FP32");
        if ((!list || !*list) && options_.quality == CpuRenderQuality::Reference) {
            const auto features = device_->texture_format_capabilities(rhi::TextureFormat::RGBA32Float);
            if (features.sampled && features.renderTarget && features.linearFilter && features.blend) {
                precision_.clouds = rhi::TextureFormat::RGBA32Float;
                // External denoisers upload an already packed FP16 history.
                if (!options_.denoiser) precision_.taa = rhi::TextureFormat::RGBA32Float;
            } else if (env_is_one("DVE_RENDER_AUDIT")) {
                std::fprintf(stderr, "Detail unavailable on this device, keeping FP16 storage\n");
            }
        } else if (list && *list && std::strcmp(list,"none") != 0) {
            const auto features = device_->texture_format_capabilities(rhi::TextureFormat::RGBA32Float);
            if (!features.sampled || !features.renderTarget || !features.linearFilter ||
                (precision_.clouds == rhi::TextureFormat::RGBA32Float && !features.blend) ||
                (precision_.hdr == rhi::TextureFormat::RGBA32Float && !features.storage)) {
                set_error(error, "Device lacks the selected FP32 reference texture capabilities");
                return false;
            }
        }
        if (options_.denoiser && precision_.taa == rhi::TextureFormat::RGBA32Float) {
            set_error(error, "External denoising requires the FP16 history upload format");
            return false;
        }
        if (precision_.hdr == rhi::TextureFormat::RGBA32Float) {
            const char* split = std::getenv("DVE_SPLIT_RC_EXPERIMENT");
            if (split && std::strcmp(split, "0") != 0) {
                set_error(error, "Split RC uses a fixed FP16 storage image");
                return false;
            }
        }
        if (env_is_one("DVE_RENDER_AUDIT")) {
            const auto& p = precision_;
            std::fprintf(stderr, "precision device=%s hdr=%u raw=%u history=%u taa=%u clouds=%u sky=%u math=%u\n",
                caps.adapterName.c_str(), p.bits(p.hdr), p.bits(p.raw), p.bits(p.history),
                p.bits(p.taa), p.bits(p.clouds), p.bits(p.sky), p.halfMath ? 16U : 32U);
        }
        if (options_.overlapFrames) (void)device_->set_overlap(true);
        if (options_.surface.kind != platform::NativeSurfaceKind::Unavailable) {
            rhi::SwapchainDesc desc;
            desc.surface = options_.surface;
            desc.width = std::max(options_.drawableWidth, 1U);
            desc.height = std::max(options_.drawableHeight, 1U);
            desc.imageCount = 3U;
            desc.presentMode = options_.presentMode;
            desc.debugName = "dve_player swapchain";
            swapchain_ = device_->create_swapchain(desc, error);
            if (!swapchain_) return false;
            swapchainFormat_ = device_->swapchain_format(swapchain_);
        }

        rhi::BufferDesc indices{3U * sizeof(std::uint32_t), rhi::BufferUsage::Index, rhi::MemoryDomain::Upload,
                                "player fullscreen triangle", ResourceState::ShaderRead};
        triangleIndices_ = device_->create_buffer(indices, error);
        if (!triangleIndices_) return false;
        const std::array<std::uint32_t, 3> triangle{0U, 1U, 2U};
        if (!device_->write_buffer(triangleIndices_, 0U, std::as_bytes(std::span(triangle)), error)) return false;
        presentConstants_ = device_->create_buffer({kPresentBytes, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
                                                    "player present constants", ResourceState::ShaderRead}, error);
        if (!presentConstants_) return false;
        composeConstants_ = device_->create_buffer({kPresentBytes, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
                                                    "player compose constants", ResourceState::ShaderRead}, error);
        if (!composeConstants_) return false;
        for (rhi::BufferHandle& constants : cloudConstants_) {
            constants = device_->create_buffer({kPresentBytes, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
                                                "player cloud constants", ResourceState::ShaderRead}, error);
            if (!constants) return false;
        }
        rhi::SamplerDesc sampler;
        sampler.addressU = sampler.addressV = sampler.addressW = rhi::AddressMode::ClampToEdge;
        sampler.mipmapFilter = rhi::MipmapFilterMode::Nearest;
        sampler.debugName = "player present sampler";
        presentSampler_ = device_->create_sampler(sampler, error);
        if (!presentSampler_) return false;
        sampler.minFilter = sampler.magFilter = rhi::FilterMode::Nearest;
        sampler.debugName = "player depth sampler";
        depthSampler_ = device_->create_sampler(sampler, error);
        if (!depthSampler_) return false;
        {
            rhi::SamplerDesc skySampler;
            skySampler.addressU = rhi::AddressMode::Repeat;
            skySampler.addressV = skySampler.addressW = rhi::AddressMode::ClampToEdge;
            skySampler.mipmapFilter = rhi::MipmapFilterMode::Nearest;
            skySampler.debugName = "player sky sampler";
            skySampler_ = device_->create_sampler(skySampler, error);
            if (!skySampler_) return false;
            const auto sky_texture = [&](std::uint32_t w, std::uint32_t h, const char* name, rhi::TextureHandle& texture,
                                         rhi::TextureViewHandle& viewHandle) {
                rhi::TextureDesc desc;
                desc.format = precision_.sky;
                desc.width = w; desc.height = h;
                desc.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination;
                desc.initialState = ResourceState::ShaderRead;
                desc.debugName = name;
                texture = device_->create_texture(desc, error);
                if (!texture) return false;
                viewHandle = device_->create_texture_view({texture, 0U, 1U, 0U, 1U, name}, error);
                if (!viewHandle) return false;
                RadiancePixels zeros; zeros.resize(std::size_t(w) * h * 4U, precision_.sky);
                return device_->write_texture(texture, 0U, 0U, zeros.bytes(),
                                              zeros.pitch(w), error);
            };
            rhi::SamplerDesc aerialSampler;
            aerialSampler.addressU = aerialSampler.addressV = aerialSampler.addressW = rhi::AddressMode::ClampToEdge;
            aerialSampler.mipmapFilter = rhi::MipmapFilterMode::Nearest;
            aerialSampler.debugName = "player aerial perspective sampler";
            aerialSampler_ = device_->create_sampler(aerialSampler, error);
            if (!aerialSampler_) return false;
            if (!sky_texture(kAerialSlices * kAerialHeights, kAerialDistances, "player aerial transmittance",
                             aerialTransmittance_, aerialTransmittanceView_) ||
                !sky_texture(kAerialSlices * kAerialHeights, kAerialDistances, "player aerial in-scatter",
                             aerialInscatter_, aerialInscatterView_)) return false;
            if (!sky_texture(kSkyWidth, kSkyHeight, "player sky radiance", skyRadianceTexture_, skyRadianceView_) ||
                !sky_texture(kSkyIrradianceWidth, kSkyIrradianceHeight, "player sky irradiance", skyIrradianceTexture_,
                             skyIrradianceView_)) return false;
        }
        rhi::BindGroupLayoutDesc layout;
        layout.debugName = "player present layout";
        layout.bindings = {{0U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {1U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Fragment},
                           {2U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {3U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {4U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {5U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {6U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {7U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {8U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {9U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {10U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {11U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {12U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {13U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {14U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {15U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment}};
        presentLayout_ = device_->create_bind_group_layout(layout, error);
        if (!presentLayout_) return false;
        aoConstants_ = device_->create_buffer({512U, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
                                               "player SSAO constants", ResourceState::ShaderRead}, error);
        if (!aoConstants_) return false;
        for (rhi::BufferHandle& buffer : rcConstants_) {
            buffer = device_->create_buffer({512U, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
                                             "player radiance cascade constants", ResourceState::ShaderRead}, error);
            if (!buffer) return false;
        }
        {
            rhi::TextureDesc dummy;
            dummy.format = rhi::TextureFormat::RGBA16Float;
            dummy.width = 1U; dummy.height = 1U;
            dummy.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
            dummy.initialState = ResourceState::ShaderRead;
            dummy.debugName = "player radiance cascade placeholder";
            rcDummy_ = device_->create_texture(dummy, error);
            if (!rcDummy_) return false;
            rcDummyView_ = device_->create_texture_view({rcDummy_, 0U, 1U, 0U, 1U, "player rc placeholder view"}, error);
            if (!rcDummyView_) return false;
        }
        // Scene voxel grid for traced AO; a 16-byte placeholder keeps the layout valid otherwise.
        gridPalette_ = device_->create_buffer(
            {256U * sizeof(render::SceneGridMaterial), rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload,
             "player scene voxel palette", ResourceState::ShaderRead}, error);
        if (!gridPalette_) return false;
        if (!ensure_grid_buffer(16U, error)) return false;
        rhi::BindGroupLayoutDesc aoLayout;
        aoLayout.debugName = "player SSAO layout";
        aoLayout.bindings = {{0U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {1U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {2U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {3U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {4U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {5U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {6U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {7U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute},
                             {8U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment | rhi::ShaderStage::Compute}};
        aoLayout_ = device_->create_bind_group_layout(aoLayout, error);
        if (!aoLayout_) return false;
        {
            rhi::GraphicsPipelineDesc desc;
            desc.debugName = "player SSAO";
            desc.vertexBytecode = copy_bytes(shader_blobs::player_present_vs());
            desc.fragmentBytecode = copy_bytes(shader_blobs::player_ssao_ps());
            desc.bindGroupLayouts = {aoLayout_};
            desc.colorFormat = rhi::TextureFormat::RGBA8Unorm;
            desc.depthFormat = std::nullopt;
            desc.cullMode = rhi::CullMode::Disabled;
            desc.depthTest = false;
            desc.depthWrite = false;
            aoPipeline_ = device_->create_graphics_pipeline(desc, error);
            if (!aoPipeline_) return false;
            desc.debugName = "player traced AO";
            desc.fragmentBytecode = copy_bytes(shader_blobs::player_traced_ao_ps());
            tracedAoPipeline_ = device_->create_graphics_pipeline(desc, error);
            if (!tracedAoPipeline_) return false;
            desc.debugName = "player traced GI";
            desc.fragmentBytecode = copy_bytes(shader_blobs::player_traced_gi_ps());
            desc.colorFormat = precision_.raw;
            giPipeline_ = device_->create_graphics_pipeline(desc, error);
            if (!giPipeline_) return false;
            if (!shader_blobs::player_restir_gi_ps().empty()) {
                desc.debugName = "player screen-space ReSTIR GI";
                desc.fragmentBytecode = copy_bytes(shader_blobs::player_restir_gi_ps());
                restirGiPipeline_ = device_->create_graphics_pipeline(desc, error);
                if (!restirGiPipeline_) return false;
            }
            if (shader_blobs::player_gi_temporal_ps().size() > 0U && shader_blobs::player_gi_upsample_ps().size() > 0U) {
                desc.colorFormat = precision_.history;
                desc.debugName = "player GI temporal";
                desc.fragmentBytecode = copy_bytes(shader_blobs::player_gi_temporal_ps());
                giTemporalPipeline_ = device_->create_graphics_pipeline(desc, error);
                if (!giTemporalPipeline_) return false;
                desc.debugName = "player GI upsample";
                desc.colorFormat = precision_.hdr;
                desc.fragmentBytecode = copy_bytes(precision_.halfMath ? shader_blobs::player_gi_half_ps() :
                                                  shader_blobs::player_gi_upsample_ps());
                giUpsamplePipeline_ = device_->create_graphics_pipeline(desc, error);
                if (!giUpsamplePipeline_) return false;
            }
            if (shader_blobs::player_rc_cascade_ps().size() > 0U && shader_blobs::player_rc_gather_ps().size() > 0U) {
                desc.colorFormat = rhi::TextureFormat::RGBA16Float;
                desc.debugName = "player radiance cascade";
                desc.fragmentBytecode = copy_bytes(shader_blobs::player_rc_cascade_ps());
                rcCascadePipeline_ = device_->create_graphics_pipeline(desc, error);
                if (!rcCascadePipeline_) return false;
                desc.colorFormat = precision_.hdr;
                desc.debugName = "player radiance cascade gather";
                desc.fragmentBytecode = copy_bytes(shader_blobs::player_rc_gather_ps());
                rcGatherPipeline_ = device_->create_graphics_pipeline(desc, error);
                if (!rcGatherPipeline_) return false;
            }
        }
        const auto present_pipeline = [&](rhi::TextureFormat format, const char* name) { return screen_pipeline(format, name, shader_blobs::player_present_ps(), error); };
        presentPipelineOffscreen_ = present_pipeline(rhi::TextureFormat::RGBA8Unorm, "player present (offscreen)");
        if (!presentPipelineOffscreen_) return false;
        composePipeline_ = present_pipeline(rhi::TextureFormat::RGBA16Float, "player compose");
        if (!composePipeline_) return false;
        if (swapchain_) {
            presentPipelineSwapchain_ = present_pipeline(swapchainFormat_, "player present (swapchain)");
            if (!presentPipelineSwapchain_) return false;
        }
        return true;
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "vulkan"; }
    PlayerBenchmarkInfo benchmark_info() const override {
        PlayerBenchmarkInfo info;
        info.adapter = device_->capabilities().adapterName;
        info.paths = traced_.on;
        info.rayShadows = usedRayShadows_;
        info.hiz = usedHiZ_;
        info.directXMesh = usedDirectXMesh_;
        // Clusters actually built, not merely requested: polygon meshlets
        // for the raster presets, effects-scene meshlets for traced ones.
        info.clusters = effectsScene_.meshlet_count() > 0U ||
            std::any_of(polygonMeshes_.begin(), polygonMeshes_.end(),
                        [](const auto& entry) {
                            return std::any_of(entry.second.meshlets.begin(),
                                               entry.second.meshlets.end(),
                                               [](const auto& part) { return !part.empty(); });
                        });
        info.transport = stats_.transportFlags;
        info.bounces = stats_.transportBounces;
        info.autoCulling = autoCullingDecided_;
        info.autoGi = autoGiDecided_;
        return info;
    }
    void set_trace(bool on) override { traceFrames_ = traceFrames_ || on; }

    bool resize(std::uint32_t width, std::uint32_t height, std::string* error) override {
        if (width == 0U || height == 0U || width > 8192U || height > 8192U) {
            set_error(error, "Vulkan render size must be between 1x1 and 8192x8192");
            return false;
        }
        if (width == frame_.width && height == frame_.height && hdr_) return true;
        if (xess_) device_->wait_idle();
        else device_->before_reuse();
        destroy_targets();
        frame_.width=width;
        frame_.height=height;
        if (xess_) {
            std::string why;
            if (!xess_->resize(device_->native_handles(),frame_.width,frame_.height,width,height,why)) {
                set_error(error,why); return false;
            }
            jitterPeriod_=static_cast<unsigned>(std::ceil(16.0*frame_.width*frame_.height/(double(width)*height)));
            std::fprintf(stderr,"XeSS-SR mode=%s input=%ux%u output=%ux%u\n",
                         options_.xess.c_str(),width,height,frame_.width,frame_.height);
        }
        width_ = width;
        height_ = height;
        rhi::TextureDesc color;
        color.format = rhi::TextureFormat::RGBA16Float;
        color.width = width; color.height = height;
        color.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        if (options_.denoiser != nullptr) color.usage = color.usage | rhi::TextureUsage::CopySource | rhi::TextureUsage::CopyDestination;
        color.initialState = ResourceState::RenderTarget;
        color.debugName = "player HDR scene colour";
        hdr_ = device_->create_texture(color, error);
        if (!hdr_) return false;
        hdrView_ = device_->create_texture_view({hdr_, 0U, 1U, 0U, 1U, "player HDR view"}, error);
        if (!hdrView_) return false;
        rhi::TextureDesc depth;
        depth.format = rhi::TextureFormat::D32Float;
        depth.width = width; depth.height = height;
        depth.usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled;
        if (options_.denoiser != nullptr) depth.usage = depth.usage | rhi::TextureUsage::CopySource;
        depth.initialState = ResourceState::DepthWrite;
        depth.debugName = "player depth";
        depth_ = device_->create_texture(depth, error);
        if (!depth_) return false;
        depthView_ = device_->create_texture_view({depth_, 0U, 1U, 0U, 1U, "player depth view"}, error);
        if (!depthView_) return false;
        if (!fog_) fog_ = std::make_unique<FogPass>(*device_);
        if (!fog_->resize(width, height, error)) return false;
        if (screenShadows_ && !screenShadows_->resize(width, height, error)) return false;
        if (!make_present_groups(error)) return false;
        if (!finish_) finish_ = std::make_unique<FinishPass>(*device_);
        finish_->resize(width, height);
        historyValid_ = false;
        if (!rebuild_ao_group(error)) return false;
        if (options_.temporalAntiAliasing && !create_aa_targets(error)) return false;
        frame_.pixels.clear();
        rendered_ = captured_ = unread_ = false;
        return true;
    }

    bool ensure_rtp_target(std::string* error) {
        if (rtpTexture_ && rtpView_ && rtpPresentGroupsReady_) return true;
        rhi::TextureDesc volume;
        volume.format = rhi::TextureFormat::RGBA16Float;
        volume.width = width_; volume.height = height_;
        volume.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        volume.initialState = ResourceState::ShaderRead;
        volume.debugName = "player RTP volume";
        if (!rtpTexture_) rtpTexture_ = device_->create_texture(volume, error);
        if (!rtpTexture_) return false;
        if (!rtpView_) rtpView_ = device_->create_texture_view({rtpTexture_, 0U, 1U, 0U, 1U, "player RTP volume view"}, error);
        if (!rtpView_) return false;
        if (!make_present_groups(error)) return false;
        rtpPresentGroupsReady_ = true;
        return true;
    }

    bool ensure_capture_target(std::string* error) {
        if (capture_) return true;
        rhi::TextureDesc ldr;
        ldr.format = rhi::TextureFormat::RGBA8Unorm;
        ldr.width = frame_.width; ldr.height = frame_.height;
        ldr.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySource;
        ldr.initialState = ResourceState::RenderTarget;
        ldr.debugName = "player capture";
        capture_ = device_->create_texture(ldr, error);
        return static_cast<bool>(capture_);
    }

    bool ensure_ao_target(std::string* error) {
        if (aoTexture_ && aoView_) return true;
        rhi::TextureDesc ao;
        ao.format = rhi::TextureFormat::RGBA8Unorm;
        ao.width = width_; ao.height = height_;
        ao.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        ao.initialState = ResourceState::ShaderRead;
        ao.debugName = "player ambient occlusion";
        if (!aoTexture_) aoTexture_ = device_->create_texture(ao, error);
        if (!aoTexture_) return false;
        aoView_ = device_->create_texture_view({aoTexture_, 0U, 1U, 0U, 1U, "player AO view"}, error);
        return static_cast<bool>(aoView_);
    }

    bool ensure_gi_target(std::string* error) {
        if (giTexture_ && giView_) return true;
        rhi::TextureDesc gi;
        gi.format = precision_.hdr;
        gi.width = width_; gi.height = height_;
        gi.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled |
                   rhi::TextureUsage::CopyDestination | rhi::TextureUsage::Storage;
        gi.initialState = ResourceState::ShaderRead;
        gi.debugName = "player indirect light";
        if (!giTexture_) giTexture_ = device_->create_texture(gi, error);
        if (!giTexture_) return false;
        giView_ = device_->create_texture_view({giTexture_, 0U, 1U, 0U, 1U, "player indirect light view"}, error);
        return static_cast<bool>(giView_);
    }

    bool ensure_gi_traced_targets(std::string* error) {
        if (giRaw_ && giRawView_ && giHistory_[0] && giHistory_[1] &&
            giHistoryViews_[0] && giHistoryViews_[1]) return true;
        rhi::TextureDesc half;
        half.format = precision_.raw;
        half.width = halfWidth(); half.height = halfHeight();
        half.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        half.initialState = ResourceState::ShaderRead;
        half.debugName = "player GI raw";
        if (!giRaw_) giRaw_ = device_->create_texture(half, error);
        if (!giRaw_) return false;
        if (!giRawView_) giRawView_ = device_->create_texture_view({giRaw_, 0U, 1U, 0U, 1U, "player GI raw view"}, error);
        if (!giRawView_) return false;
        for (std::size_t i = 0; i < 2U; ++i) {
            half.format = precision_.history;
            half.debugName = "player GI history";
            if (!giHistory_[i]) giHistory_[i] = device_->create_texture(half, error);
            if (!giHistory_[i]) return false;
            if (!giHistoryViews_[i]) giHistoryViews_[i] = device_->create_texture_view({giHistory_[i], 0U, 1U, 0U, 1U, "player GI history view"}, error);
            if (!giHistoryViews_[i]) return false;
        }
        historyValid_ = false;
        return rebuild_ao_group(error);
    }

    bool ensure_rc_targets(std::string* error) {
        bool complete = true;
        for (std::size_t level = 0; level < kRcLevels; ++level)
            complete = complete && rcTextures_[level] && rcViews_[level];
        if (complete) return true;
        for (std::size_t level = 0; level < kRcLevels; ++level) {
            const std::uint32_t spacing = kRcBaseSpacing << level;
            const std::uint32_t dirRes = kRcBaseDirections << level;
            rhi::TextureDesc rc;
            rc.format = rhi::TextureFormat::RGBA16Float;
            rc.width = ((width_ + spacing - 1U) / spacing) * dirRes;
            rc.height = ((height_ + spacing - 1U) / spacing) * dirRes;
            rc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
            rc.initialState = ResourceState::ShaderRead;
            rc.debugName = "player radiance cascade";
            if (!rcTextures_[level]) rcTextures_[level] = device_->create_texture(rc, error);
            if (!rcTextures_[level]) return false;
            if (!rcViews_[level]) rcViews_[level] = device_->create_texture_view({rcTextures_[level], 0U, 1U, 0U, 1U, "player rc view"}, error);
            if (!rcViews_[level]) return false;
        }
        return rebuild_ao_group(error);
    }

    void window_resized(std::uint32_t drawableWidth, std::uint32_t drawableHeight) override {
        options_.drawableWidth = drawableWidth;
        options_.drawableHeight = drawableHeight;
        swapchainStale_ = true;
    }

    bool render(const PlayerRenderView& view, std::string* error) override {
        DVE_PROFILE_ZONE_N("VulkanPlayerRenderer::render");
        if (traceFrames_) traceStart_ = device_->statistics();
        // Foundry reuses simulation and render targets every frame. Pace the
        // host once at the last graphics submission, keeping all of the
        // current frame's passes asynchronous and the simulation on-device.
        if (options_.overlapFrames && rendered_ && lastFence_ && view.rtpVolume &&
            view.rtpVolume->quality!=rtp::LabQuality::Legacy &&
            !device_->wait(lastFence_,error)) return false;
        device_->begin_frame();
        hud_ = view.hudPainter != nullptr ? view.hud : nullptr; hudPainter_ = view.hudPainter; // until present()
        pass_weather(view); follow_lightning(view); skySun_.reset();
        if (!bolts_ && view.environment.lightKind == RenderEnvironment::LightKind::Scene && view.environment.more_lamps() == 0U && view.environment.vision.sight == RenderEnvironment::Sight::Visible && !view.weather && skyMix_ >= 1.0F && wet_ <= 0.0F) { weather_ = {}; flash_ = 0.0F; return render_seen(view, error); }
        PlayerRenderView other = view; RenderEnvironment& e = other.environment;
        render::use_light(e);
        light_by_weather(view, e); light_by_lightning(e);
        const auto sees = e.vision;
        if (sees.sight == RenderEnvironment::Sight::Visible) return render_seen(other, error);
        if (sees.infrared()) {
            const auto turn = [&](Float3& c) { c = infrared_light(c, sees.sight); };
            if (e.skyMode != SkyMode::Physical) turn(e.sunColor);
            const auto turnLamp = [&](RenderEnvironment::Lamp& l) { const Float3 seen = l.color; turn(l.color); if (l.infrared >= 0.0F) l.color = sees.sight == RenderEnvironment::Sight::Aerochrome ? Float3{l.infrared, seen.x, seen.y} : Float3{l.infrared, l.infrared, l.infrared}; };
            turnLamp(e.lamp); for (auto& m : e.moreLamps) turnLamp(m.lamp);
            turn(e.skyColor); turn(e.groundColor); turn(e.fogColor); for (SceneLight& l : e.lights) turn(l.color);
            e.aerialPerspectiveScale *= 0.35F; // haze scatters infrared far less
            if (sees.sight == RenderEnvironment::Sight::Night || sees.sight == RenderEnvironment::Sight::NightWhite) { // a tube turns itself up until it sees enough; the less light, the more it swarms
                const auto bright = [](Float3 c) { return (c.x + c.y + c.z) / 3.0F; };
                float lamps = e.lamp.strength * bright(e.lamp.color); for (const auto& m : e.moreLamps) lamps += m.lamp.strength * bright(m.lamp.color);
                const float light = 0.22F * e.sunIntensity * bright(e.sunColor) + (e.skyMode == SkyMode::Physical ? 0.10F * e.sunIntensity * weather_.sky : 0.40F * bright(e.skyColor)) + 0.10F * lamps + 0.12F * sees.lamp;
                e.vision.gain *= std::clamp(0.45F / std::max(light * options_.exposure * e.exposure, 1.0e-7F), 0.05F, 50000.0F); e.vision.grain *= std::clamp(std::pow(0.02F / std::max(light, 1.0e-7F), 0.25F), 0.5F, 2.5F);
            }
        } else { e.bloomIntensity = 0.0F; e.lights.clear(); e.pathTraceBounces = 0U; e.fogDensityPerMeter = 0.0F; e.volumetricFogDensityPerMeter = 0.0F; other.weather.reset(); }
        return render_seen(other, error);
    }

    struct PresentSky {
        std::uint32_t background{};          // 0 follow the options, 3 physical sky
        Matrix inverseViewProjection{};
        std::array<float, 4> cameraPosition{};
        std::array<float, 4> sunDirection{0.0F, 1.0F, 0.0F, 2.0F};   // w: cos of the disc radius (2: no disc)
        std::array<float, 4> sunDisc{};
        std::array<float, 4> aerial{};      // x 1: on, y table range m, z distance scale, w sun-azimuth cos
        std::array<float, 4> aerialSun{};   // rgb sun top-of-atmosphere light x pi, w sun-azimuth sin
        std::array<float, 4> waterLoss{};   // rgb per metre, w 1: on
        std::array<float, 4> weather{};
        std::array<float, 4> rain{};
        std::array<float, 4> waterGlow{};
        std::array<float, 4> clouds{0.0F, 0.0F, 1.0F, 1.0F};  // steps, 0: as many as each sky was drawn for; dials of cover, density and brightness
        std::array<float, 4> cloudPlace{0.0F, 1.0F};          // metres the wind has carried them, height, more haze
        std::array<float, 4> high{};                          // high_clouds()
        std::array<float, 2> shapes{};                        // where the fields of the clouds lie (slot_of), whether they can stand before the scene
        std::array<float, 4> grow{};                          // seconds of changing shape, how much, metres that the seed has moved the clouds
        std::array<float, 4> storms{};                        // cloud_storms()
        std::array<float, 4> above{9000.0F, 5200.0F, 0.0F, 0.0F}; // metres at which the ice clouds stand, and the cloudlets
    };
    struct Sky { std::optional<::rtp::atmo::WeatherPreset> preset{}; WeatherSettings dials{}; float wind{}; double windOffset{}; float change{1.0F}; double changeOffset{}; };
    [[nodiscard]] bool turning() const noexcept { return skyMix_ < 1.0F; }
    [[nodiscard]] float sky_turned() const noexcept { return skyMix_ * skyMix_ * (3.0F - 2.0F * skyMix_); }
    [[nodiscard]] static double drift(const Sky& s, double seconds) noexcept { return seconds * s.wind + s.windOffset + seed_way(s); } // metres
    // Fields grow anew for each seed, and stay where they are; what is made of noise shows another part of itself
    [[nodiscard]] static double seed_way(const Sky& s) noexcept { return !s.preset || fields_of(*s.preset, s.dials) ? 0.0 : weather_seed_meters(s.dials); }
    [[nodiscard]] static float rain_of(const Sky& s) noexcept { return !s.preset ? 0.0F : s.dials.rain < 0.0F ? ::rtp::atmo::get_weather_preset(*s.preset).rain_intensity : s.dials.rain; }

    // One sky turns into the next, and the ground grows wet and dries, by the clock of the weather. Where that clock stands
    // still or jumps, as in stills, everything is at once as it will be.
    void pass_weather(const PlayerRenderView& view) {
        const WeatherSettings& dials = view.environment.weather; const Float3 loss = view.environment.waterExtinction;
        const double dt = skyStarted_ ? view.weatherSeconds - skySeconds_ : 0.0; const bool goesOn = skyStarted_ && dt > 0.0 && !view.averageFrames;
        const float wind = view.weather ? ::rtp::atmo::get_weather_preset(*view.weather).wind_mps * dials.wind : 0.0F;
        if (!skyStarted_ || sky_now_.preset != view.weather || weather_seed(sky_now_.dials) != weather_seed(dials)) {
            const bool gently = goesOn && dt < dials.fade && !view.environment.vision.heat() && !(loss.x > 0.0F || loss.y > 0.0F || loss.z > 0.0F) && !shader_blobs::player_cloud_ps().empty();
            if (gently && skyMix_ >= 0.5F) sky_past_ = sky_now_; // else the one before still stands
            skyMix_ = gently ? 0.0F : 1.0F;
            sky_now_ = {view.weather, dials, wind, 0.0, dials.change, 0.0};
        } else { // clouds stay where they are when the wind changes
            sky_now_.windOffset += view.weatherSeconds * (static_cast<double>(sky_now_.wind) - wind);
            sky_now_.changeOffset += view.weatherSeconds * (static_cast<double>(sky_now_.change) - dials.change); // nor does their shape jump
            sky_now_.wind = wind; sky_now_.change = dials.change; sky_now_.dials = dials;
        }
        if (dt < 0.0 || view.averageFrames || view.environment.vision.heat()) skyMix_ = 1.0F;
        if (turning()) skyMix_ = std::min(1.0F, skyMix_ + static_cast<float>(dt / std::max(dials.fade, 1.0e-3F)));
        rainNow_ = turning() ? std::lerp(rain_of(sky_past_), rain_of(sky_now_), sky_turned()) : rain_of(sky_now_);
        const float wanted = dials.wet >= 0.0F ? dials.wet : std::min(2.2F * rainNow_, 1.0F);
        wetPassed_ = dials.wet < 0.0F && goesOn && dt < 20.0 ? static_cast<float>(dt) : skyStarted_ && dt == 0.0 && dials.wet < 0.0F ? 0.0F : -1.0F;
        if (dials.wet >= 0.0F || !goesOn || dt > 20.0) { if (dials.wet >= 0.0F || !skyStarted_ || dt != 0.0 || wanted != wetWanted_ || view.averageFrames) wet_ = wanted; }
        else wet_ += std::clamp(wanted - wet_, static_cast<float>(-dt / 60.0), static_cast<float>(dt / 12.0)); // it dries slowly
        wetWanted_ = wanted; skySeconds_ = view.weatherSeconds; skyStarted_ = true;
    }

    // What the sky's shader wants to know of a sky.
    void sky_rows(PresentSky& to, const Sky& sky, const PlayerRenderView& view) const {
        if (!sky.preset) { to.cameraPosition[3] = 0.0F; to.weather = {}; to.rain = {}; to.high = {}; to.shapes = {}; to.grow = {}; to.storms = {}; to.clouds = {0.0F, 0.0F, 1.0F, 1.0F}; to.cloudPlace = {0.0F, 1.0F, 0.0F, 1.0F / weather_.sky}; return; }
        const auto w = ::rtp::atmo::get_weather_preset(*sky.preset); const WeatherSettings& dials = sky.dials; const double carried = drift(sky, view.weatherSeconds);
        to.cameraPosition[3] = static_cast<float>(*sky.preset);
        to.weather = {static_cast<float>(view.weatherSeconds), sky.wind, w.cloud_coverage, w.cloud_darkness};
        to.rain = {w.cloud_base_m * dials.height, rain_of(sky), w.rain_intensity > 0.0F ? w.mist : 0.05F, w.haze * std::min(dials.haze, 1.0F)};
        to.clouds = {std::round(view.environment.cloudSteps), dials.cover - 1.0F, dials.density, std::exp2(1.0F - dials.darkness)};
        to.cloudPlace = {static_cast<float>(carried), dials.height, std::max(dials.haze - 1.0F, 0.0F), 1.0F / weather_.sky};
        to.high = high_clouds(*sky.preset, dials, carried + weather_seed_meters(dials) - seed_way(sky));
        const bool sea = *sky.preset == ::rtp::atmo::WeatherPreset::CloudSea || *sky.preset == ::rtp::atmo::WeatherPreset::GoldenCloudSea;
        const float slot = slot_of(sky, view.camera.position.y);
        to.shapes = {slot, (slot > 0.0F && sea) || view.camera.position.y > to.rain[0] - 300.0F ? 1.0F : 0.0F};
        to.grow = {static_cast<float>(view.weatherSeconds * sky.change + sky.changeOffset), std::min(dials.change, 1.0F), static_cast<float>(seed_way(sky)), std::max(strike_.storm, 0.0F)}; to.storms = cloud_storms(weather_seed(dials)); to.above = {1000.0F * dials.high_at, 1000.0F * dials.middle_at, strike_.storm >= 0.0F && *sky.preset == ::rtp::atmo::WeatherPreset::Anvil ? strike_.glow : 0.0F, 0.0F};
    }

    // Clouds take light from everything below them (dve/weather_light.hpp). A physical sky takes its share in SkySampler.
    void light_by_weather(const PlayerRenderView& view, RenderEnvironment& e) {
        weather_ = {}; flash_ = 0.0F; drawnSky_ = e.skyColor;
        if (!sky_now_.preset && !turning()) return;
        const Float3 toSun = unit(e.sunDirection, {0.0F, 1.0F, 0.0F});
        const auto light = [&](const Sky& s) { return s.preset ? weather_light(*s.preset, s.dials, toSun, drift(s, view.weatherSeconds)) : WeatherLight{}; };
        weather_ = light(sky_now_);
        if (turning()) { const float t = sky_turned(); weather_ = between(light(sky_past_), weather_, t); }
        const auto dim = [&](Float3 c, float share) { const float level = 0.21F * c.x + 0.72F * c.y + 0.07F * c.z; const auto one = [&](float v, float tint) { return share * std::lerp(v, level * tint, weather_.grey); }; return Float3{one(c.x, 0.96F), one(c.y, 1.0F), one(c.z, 1.07F)}; };
        const float all = 0.5F * (weather_.sun + weather_.sky);
        e.fogColor = dim(e.fogColor, all);
        if (e.skyMode == SkyMode::Physical) return;
        e.sunIntensity *= weather_.sun;
        if (lamplight(e)) return; // the colours stand for what the lamp lights
        e.skyColor = dim(e.skyColor, weather_.sky); e.groundColor = dim(e.groundColor, all);
    }

    // Where the storm is and how often it strikes. The two clouds of `anvil` stand somewhere, the others are all around.
    [[nodiscard]] static LightningStorm storm_of(const Sky& sky, Float3 eye, double seconds) {
        if (!sky.preset) return {};
        LightningStorm storm = lightning_storm(*sky.preset, sky.dials);
        if (*sky.preset == ::rtp::atmo::WeatherPreset::Anvil && fields_of(*sky.preset, sky.dials)) { // as in NearestStorm of sky_shapes.hlsli
            const auto at = cloud_storms(weather_seed(sky.dials)); const double carried = drift(sky, seconds); std::array<float, 4> places{};
            for (std::size_t i = 0; i < 4U; i += 2U) { const double x = at[i] * 1000.0 - (eye.x - carried), z = at[i + 1U] * 1000.0 - (eye.z - 0.32 * carried); places[i] = static_cast<float>(x - 24000.0 * std::round(x / 24000.0)); places[i + 1U] = static_cast<float>(z - 24000.0 * std::round(z / 24000.0)); }
            storm.places = places;
        }
        return storm;
    }
    void follow_lightning(const PlayerRenderView& view) {
        const Float3 loss = view.environment.waterExtinction; bolts_ = false; strike_ = {};
        const bool hidden = view.environment.vision.heat() || loss.x > 0.0F || loss.y > 0.0F || loss.z > 0.0F; const LightningStorm storm = hidden ? LightningStorm{} : storm_of(sky_now_, view.camera.position, view.weatherSeconds);
        if (!lightning_) { if (storm.every <= 0.0F && view.environment.calledLightning.count == 0U) return; lightning_ = std::make_unique<LightningPass>(*device_); }
        strike_ = lightning_->follow(storm, view.weatherSeconds, view); if (hidden) { lightning_->forget(); strike_ = {}; }
        bolts_ = !lightning_->flashes().empty();
    }
    // For the moment of a stroke the light comes from the bolt, with the shadows that the sun has otherwise. What was baked for the sun stays.
    void light_by_lightning(RenderEnvironment& e) {
        const float light = strike_.light * e.weather.ground; if (light <= 0.002F) return;
        flash_ = std::min(0.35F * light, 2.5F); if (e.skyMode == SkyMode::Physical || e.lightProbeMeters > 0.0F || e.bakedShadowMeters > 0.0F) return;
        const float sun = e.sunIntensity * (0.21F * e.sunColor.x + 0.72F * e.sunColor.y + 0.07F * e.sunColor.z); if (light <= sun || strike_.from.y < 0.02F) return;
        skySun_ = e.sunDirection; e.sunDirection = strike_.from; e.sunIntensity = light; e.sunColor = {0.86F, 0.90F, 1.0F}; weather_.shade[3] = 0.0F;
    }
    [[nodiscard]] Float3 sky_sun(const RenderEnvironment& e) const noexcept { return unit(skySun_.value_or(e.sunDirection), {0.0F, 1.0F, 0.0F}); } // the one the sky is drawn with
    std::span<const LightningFlash> lightning() const noexcept override { return lightning_ ? lightning_->flashes() : std::span<const LightningFlash>{}; }
    double lightning_moment(const PlayerRenderView& view, double seconds) const override {
        if (!view.weather) return seconds;
        const Sky sky{view.weather, view.environment.weather, ::rtp::atmo::get_weather_preset(*view.weather).wind_mps * view.environment.weather.wind, 0.0, view.environment.weather.change, 0.0};
        const Float3 eye = view.camera.position, ahead = unit(vsub(view.camera.target, eye), {0.0F, 0.0F, -1.0F}); const float every = storm_of(sky, eye, seconds).every; if (every <= 0.0F) return seconds;
        const float across = std::hypot(ahead.x, ahead.z), half = 0.5F * view.camera.verticalFieldOfViewRadians;
        for (const bool any : {false, true}) for (std::int64_t k = static_cast<std::int64_t>(std::floor(seconds / every)), end = k + 4000; k < end; ++k) for (std::uint32_t which = 0; which < 2U; ++which) {
            const auto f = lightning_flash(storm_of(sky, eye, (static_cast<double>(k) + 0.5) * every), k, which, eye); if (!f || f->start < seconds || f->kind != LightningKind::Ground) continue;
            const float x = 0.5F * (f->top.x + f->feet[0].x) - eye.x, z = 0.5F * (f->top.z + f->feet[0].z) - eye.z, far = std::hypot(x, z);
            if (!any && (far < 0.2F * (f->top.y - eye.y) || across < 0.05F || (x * ahead.x + z * ahead.z) / std::max(far * across, 1.0e-3F) < std::cos(half))) continue;
            return f->start + 1.0 / 60.0;
        }
        return seconds;
    }

    static constexpr std::size_t kPresentBytes = 1024U; // of a buffer of PresentConstants
    static bool night(const RenderEnvironment& e) noexcept { return e.lightKind == RenderEnvironment::LightKind::Moonlight || e.lightKind == RenderEnvironment::LightKind::Starlight; }

    static bool lamplight(const RenderEnvironment& e) noexcept { return e.lightKind >= RenderEnvironment::LightKind::Led && e.lightKind <= RenderEnvironment::LightKind::Candle; }

    bool render_seen(const PlayerRenderView& view, std::string* error) {
        if (!hdr_) { set_error(error, "renderer has no size; call resize() first"); return false; }
        const auto start = Clock::now();
        stats_ = {};
        rtpGpuMs_=0.;
        const bool audit=traceFrames_ && env_is_one("DVE_CPU_PROFILE");
        const auto sample=[&](){ return audit ? milliseconds_since(start) : 0.; };
        const std::uint64_t uploadedBefore = device_->statistics().uploadedBytes, submittedBefore = device_->statistics().commandListsSubmitted;
        ++frameIndex_;
        if (options_.liveGpuTimings && !begin_live_timing(error)) return false;
        const RenderEnvironment& environment = view.environment;
        if (!environment.validate(error)) return false;
        if (!ensure_environment(environment, error)) return false;
        // Same display transform as the CPU resolve (resolve_polygon_render_rgba8).
        cameraResponse_ = view.cameraResponse;
        exposure_ = options_.exposure * (environment.exposure > 0.0F ? environment.exposure : 1.0F);
        tonemapOperator_ = static_cast<std::uint32_t>(environment.tonemapOperator);
        const bool skies = !environment.vision.heat() && (view.weather || turning());
        skyColor_ = skies ? drawnSky_ : environment.skyColor; // the clouds are drawn over the sky as it is without them
        if (environment.studioLamps && environment.lightBox) skyColor_ = {1.6F * environment.studioLevel, 1.6F * environment.studioLevel, 1.58F * environment.studioLevel}; // the panel itself
        if (night(environment)) skyColor_ = {0.16F * skyColor_.x, 0.18F * skyColor_.y, 0.22F * skyColor_.z}; // eyes used to the dark see things better than a camera set for the sky
        if (lamplight(environment)) skyColor_ = {0.0035F, 0.0045F, 0.0075F}; // the sky colour stands for what a lamp lights all around; the sky itself is night
        presentSky_ = {};
        vision_ = environment.vision;
        night_ = {};
        if (night(environment) || lamplight(environment)) {
            night_[3] = environment.starLight * (environment.lightKind == RenderEnvironment::LightKind::Starlight ? 1.0F : lamplight(environment) ? 0.5F : 0.35F); // the moon outshines most of them
            if (environment.lightKind == RenderEnvironment::LightKind::Moonlight) { const Float3 m = sky_sun(environment); night_[0] = m.x; night_[1] = m.y; night_[2] = m.z; }
        }

        // SDK rounding of the internal pixel grid must not change the lens.
        const float aspect = static_cast<float>(frame_.width) / static_cast<float>(frame_.height);
        CameraFrame camera = camera_frame(view.camera, aspect);
        if (xess_) {
            // Do not carry the previous view through a teleport or a sharp cut.
            const auto delta=vsub(camera.position,aaEye_);
            if (vdot(delta,delta)>400.f || vdot(camera.forward,previousForward_)<.5f ||
                std::abs(previousFov_-view.camera.verticalFieldOfViewRadians)>.35f) aaHasHistory_=false;
            previousForward_=camera.forward;
            previousFov_=view.camera.verticalFieldOfViewRadians;
        }
        // Edges resolved over time: every frame lies a fraction of a pixel beside the last one
        aaSteady_ = camera.viewProjection; aaEye_ = camera.position;
        if (options_.temporalAntiAliasing) {
            aaAveraged_ = view.averageFrames ? aaAveraged_ + 1U : 0U;
            const auto halton = [](std::uint32_t i, std::uint32_t base) { float f = 1.0F, r = 0.0F; for (; i > 0U; i /= base) { f /= static_cast<float>(base); r += f * static_cast<float>(i % base); } return r; };
            const std::uint32_t step = view.averageFrames ? aaAveraged_ : static_cast<std::uint32_t>(frameIndex_ % jitterPeriod_) + 1U;
            const float jx = (halton(step, 2U) - 0.5F) * 2.0F / static_cast<float>(width_), jy = (halton(step, 3U) - 0.5F) * 2.0F / static_cast<float>(height_);
            aaJitter_ = {0.5F * jx * static_cast<float>(width_), 0.5F * jy * static_cast<float>(height_)};
            for (std::size_t c = 0; c < 4U; ++c) { camera.viewProjection[c * 4U] += jx * camera.viewProjection[c * 4U + 3U]; camera.viewProjection[c * 4U + 1U] += jy * camera.viewProjection[c * 4U + 3U]; }
            aaJittered_ = camera.viewProjection;
        }
        const Float3 loss = environment.waterExtinction;
        const bool submerged = loss.x > 0.0F || loss.y > 0.0F || loss.z > 0.0F;
        if (skies || submerged || environment.hdri || environment.skyMode == SkyMode::Physical || environment.vision.heat() || night(environment) || lamplight(environment)) { // lamplight too: its stars are drawn from these
            presentSky_.inverseViewProjection = invert(seen_from(camera.viewProjection, camera.position));
            presentSky_.cameraPosition = {camera.position.x, camera.position.y, camera.position.z, 0.0F};
        }
        if (environment.vision.heat()) presentSky_.cameraPosition[3] = environment.vision.skyCelsius;
        if (submerged) {
            presentSky_.waterLoss = {loss.x, loss.y, loss.z, 1.0F};
            presentSky_.waterGlow = {environment.waterGlow.x, environment.waterGlow.y, environment.waterGlow.z, 0.0F};
        } else if (skies) {
            if (!ensure_shapes(sky_sun(environment), camera.position.y, error)) return stage_failed("cloud fields", error);
            sky_rows(presentSky_, sky_now_, view);
        }
        if (skies || environment.hdri || environment.skyMode == SkyMode::Physical) {
            const Float3 sun = sky_sun(environment);
            presentSky_.sunDirection = {sun.x, sun.y, sun.z, 2.0F};
        }
        if (environment.hdri) {
            presentSky_.background = 3U;
        } else if (environment.skyMode == SkyMode::Physical) {
            presentSky_.background = 3U;
            presentSky_.sunDirection[3] = std::cos(render::kSunAngularRadius);
            if (!update_aerial(view, environment, error)) return false;
            if (environment.sunDisc > 0.0F) {
                // The disc's radiance: sun irradiance over its solid angle, drawn as pi x radiance (CPU background_radiance).
                const double solidAngle = 2.0 * std::numbers::pi * (1.0 - std::cos(static_cast<double>(render::kSunAngularRadius)));
                const Float3 irradiance = sky_.sun_light();
                const float scale = static_cast<float>(std::numbers::pi / solidAngle) * environment.sunDisc / std::max(sky_.sunShare, 1.0e-6F);
                presentSky_.sunDisc = {irradiance.x * scale, irradiance.y * scale, irradiance.z * scale, 0.0F};
            } else {
                presentSky_.sunDirection[3] = 2.0F;
            }
        }

        // Geometry: voxel objects -> cached greedy meshes, polygons -> cached uploads.
        draws_.clear(); sceneInstances_.clear();
        if (crystals_) crystals_->begin_frame();
        // An explicitly named voxel object can supply the experimental tracer's
        // coarse geometry while a separate polygon object supplies visible detail.
        // Keep it in view.objects so update_scene_grid still sees it.
        std::optional<CameraFrame> secondEye;
        if (options_.inverseVoxelPixels>0 && view.voxelLodOtherEye)
            secondEye=camera_frame(*view.voxelLodOtherEye,aspect);
        const char* splitFlag=std::getenv("DVE_SPLIT_RC_EXPERIMENT");
        const char* proxyName=std::getenv("DVE_SPLIT_RC_PROXY_NAME");
        for (const GameRenderObject& object : view.objects) {
            if (!object.enabled) continue;
            if(splitFlag && std::strcmp(splitFlag,"0")!=0 && proxyName && *proxyName &&
               object.kind==GameGeometryKind::Voxel && object.name && *object.name==proxyName) continue;
            if (object.kind == GameGeometryKind::Voxel && object.voxels != nullptr) {
                const float voxelSize = object.voxelSizeMeters > 0.0F ? object.voxelSizeMeters : kDefaultMetersPerVoxel;
                const Float3 cell{object.voxelScale.x * voxelSize, object.voxelScale.y * voxelSize,
                                  object.voxelScale.z * voxelSize};
                if (add_crystal_object(object, cell, object.materials)) { ++stats_.voxelInstances; continue; }
                const auto& visual = select_voxel(object, cell, camera, view.camera.verticalFieldOfViewRadians,
                    secondEye, secondEye ? view.voxelLodOtherEye->verticalFieldOfViewRadians : 0.F);
                const Float3 pitch = &visual==&object ? cell : Float3{cell.x*2,cell.y*2,cell.z*2};
                auto* mesh = voxel_mesh(visual, pitch, error);
                if (mesh == nullptr) return false;
                ++stats_.voxelInstances;
                if (mesh->asset.vertices.empty()) continue;
                render::LivePolygonDraw draw{mesh->mirror.get(), &mesh->asset, 1U};
                draw.objectToWorld = rigid_matrix(object.transform); draw.heatCelsius = object.heatCelsius;
                draw.castsShadow = true;
                draws_.push_back(draw);
                sceneInstances_.push_back({&mesh->asset, draw.objectToWorld, &visual, pitch, object.id, true});
            } else if (object.kind == GameGeometryKind::Polygon && object.polygon != nullptr) {
                if (add_crystal_object(object, {}, {})) { ++stats_.polygonInstances; continue; }
                const auto* selected = select_polygon(object, camera, view.camera.verticalFieldOfViewRadians);
                if (selected != object.polygon) ++stats_.polygons.lodSelections;
                auto* mesh = polygon_mesh(*selected, error);
                if (mesh == nullptr) return false;
                ++stats_.polygonInstances;
                const CookedPolygonAsset* asset = mesh->bound ? mesh->bound.get() : selected;
                render::LivePolygonDraw draw{mesh->mirror.get(), asset, 1U};
                draw.meshlets = mesh->meshlets;
                draw.reorderedMeshlets = mesh->reordered;
                if (!mesh->bound && selected->deformation != 0U) draw.materialAsset = object.rigRestMesh;
                draw.objectToWorld = rigid_matrix(object.transform); draw.heatCelsius = object.heatCelsius;
                draw.castsShadow = object.castsShadow;
                draws_.push_back(draw);
                sceneInstances_.push_back({asset, draw.objectToWorld, nullptr, {}, object.id, true});
            } else if (object.kind == GameGeometryKind::Voxel || object.kind == GameGeometryKind::Polygon) {
                ++stats_.skippedObjects;
            }
        }
        // Keep equal prototypes adjacent for the shared depth/material instancing pass.
        const auto appendPlacement = [&](const StreamPlacement& entry) {
            auto* mesh = polygon_mesh(*entry.prototype, error);
            if (!mesh) return false;
            const auto* asset = mesh->bound ? mesh->bound.get() : entry.prototype;
            render::LivePolygonDraw draw{mesh->mirror.get(), asset, 1U};
            draw.meshlets = mesh->meshlets;
            draw.reorderedMeshlets = mesh->reordered;
            draw.objectToWorld = rigid_matrix(entry.transform);
            for (std::size_t i = 0; i < 3; ++i) {
                draw.objectToWorld[i] *= entry.scale.x;
                draw.objectToWorld[i + 4] *= entry.scale.y;
                draw.objectToWorld[i + 8] *= entry.scale.z;
            }
            draw.tint = entry.tint;
            draws_.push_back(draw);
            // Keep sidecar identities separate from the game's own objects.
            sceneInstances_.push_back({asset, draw.objectToWorld, nullptr, {}, entry.id | (1ULL << 63U), true, entry.support});
            ++stats_.polygonInstances;
            return true;
        };
        scatter_.prepare(*device_,view,options_,camera,stats_);
        if (scatter_.mask.empty()) {
            for (auto* entry : scatter_.order) if (!appendPlacement(*entry)) return false;
            stats_.scatterResident = scatter_.order.size();
        } else {
            for (std::size_t i = 0; i < scatter_.mask.size(); ++i) {
                for (auto bits = scatter_.mask[i]; bits; bits &= bits-1) {
                    const auto index = i*32 + std::countr_zero(bits);
                    if (index >= scatter_.order.size()) continue;
                    if (!appendPlacement(*scatter_.order[index])) return false;
                    ++stats_.scatterResident;
                }
            }
        }
        prune_caches();
        const double preparedAt=sample();
        plan_traced_light(view);
        if (!update_surface_records(view, environment, camera, error)) return stage_failed("surface records", error);
        const double surfacesAt=sample();

        // Sun shadows follow the camera; atlas size is fixed by the settings.
        render::CascadedShadowPlan plan;
        const bool sunOn = environment.sunIntensity > 0.0F;
        const std::array<float, 12> lampRows = lamp_rows(environment.lamp, camera.position, camera.forward), uvRows = black_light_rows(environment.blackLight, camera.position, camera.forward);
        const std::array<const RenderEnvironment::Lamp*, 4> lamps{&environment.lamp, &environment.moreLamps[0].lamp, &environment.moreLamps[1].lamp, &environment.moreLamps[2].lamp};
        const bool blackStands = environment.blackLight.strength > 0.0F && !environment.blackLight.atEye && !environment.vision.infrared();
        std::uint32_t mapsWanted = 0U; // of the lamps; the black light's come second, so that it keeps them when there are many lamps
        const auto maps_of = [](float cone) { return cone > kAroundDegrees ? 4U : 1U; };
        if (!environment.vision.heat()) { for (const auto* l : lamps) if (l->strength > 0.0F) mapsWanted += maps_of(l->coneDegrees); if (blackStands) mapsWanted += maps_of(environment.blackLight.coneDegrees); }
        const bool falls = wet_ > 0.0F && !environment.vision.heat(); // one map more, that looks down along the rain
        if (falls) ++mapsWanted;
        // A card that can cast none of the exact shadows a scene asks for gets the maps, even where the scene leaves them out
        const bool mapsStandIn = (environment.rayTracedShadows || environment.stencilShadows) && !(environment.rayTracedShadows && RayShadowPass::supported(*device_)) && !(environment.stencilShadows && StencilShadowPass::supported(*device_));
        const bool shadowsOn = (sunOn || mapsWanted > 0U) && options_.shadowCascades > 0U && (environment.shadowMaps || mapsStandIn) && environment.shadowMode != ShadowMode::Off &&
                               environment.shadowStrength > 0.0F;
        camera::CameraPose pose;
        pose.position = view.camera.position;
        pose.target = view.camera.target;
        pose.worldUp = view.camera.up;
        pose.lens.verticalFieldOfViewRadians = view.camera.verticalFieldOfViewRadians;
        pose.lens.nearPlaneMeters = std::max(view.camera.nearPlane, 1.0e-3F);
        pose.lens.farPlaneMeters = std::max(view.camera.farPlane, pose.lens.nearPlaneMeters * 2.0F);
        pose.lens.aspectRatio = aspect;
        render::CascadedShadowSettings shadowSettings;
        shadowSettings.cascadeCount = std::clamp(options_.shadowCascades, 1U, 4U);
        // The atlas grows when more lights shine and stays that large; very many maps get fewer texels each
        mapsHeld_ = std::max(mapsHeld_, std::min((sunOn ? shadowSettings.cascadeCount : 0U) + (shadowsOn ? mapsWanted : 0U), render::kMaximumShadowMaps)); if (mapsHeld_ == 0U) mapsHeld_ = shadowSettings.cascadeCount;
        const ShadowGrid grid = shadow_grid(mapsHeld_); mapsHeld_ = grid.across * grid.down;
        shadowSettings.cascadeResolution = mapsHeld_ > 9U ? std::min(options_.shadowCascadeResolution, 3072U) : options_.shadowCascadeResolution;
        shadowSettings.maximumDistanceMeters = std::min(options_.shadowDistanceMeters, pose.lens.farPlaneMeters);
        if (view.vegetation != nullptr && shadowSettings.maximumDistanceMeters < 60.0F) {
            // Leaves seen closely shade each other from a few millimetres away; the shader adds a texel to this
            const float fine = std::clamp(shadowSettings.maximumDistanceMeters / 120.0F, 0.02F, 1.0F);
            shadowSettings.receiverBiasMeters *= fine; shadowSettings.normalBiasMeters *= fine;
        }
        plan = render::make_cascaded_shadow_plan(pose, environment.sunDirection, shadowSettings);
        std::array<std::array<float, 4>, 4> lampMaps{}; std::array<float, 4> blackMaps{}; rainPlace_ = {}; rainFall_ = {};
        if (shadowsOn && mapsWanted > 0U) {
            if (!sunOn) plan.cascades.clear();
            const auto aim = [&](const std::array<float, 12>& r, float cone, float reach, float radius) { return aim_lamp_maps(plan, {r[0], r[1], r[2]}, {r[4], r[5], r[6]}, cone, std::clamp(reach * 12.0F, 6.0F, 120.0F), radius); };
            for (std::size_t i = 0; i < lamps.size(); ++i) {
                if (lamps[i]->strength > 0.0F) lampMaps[i] = aim(lamp_rows(*lamps[i], camera.position, camera.forward), lamps[i]->coneDegrees, lamps[i]->reachMeters, lamps[i]->radiusMeters);
                if (i == 0U && blackStands) blackMaps = aim(uvRows, environment.blackLight.coneDegrees, environment.blackLight.reachMeters, 0.02F);
            }
            if (falls) { // as slanted as the streaks of common/player_weather.hlsli
                const float slant = std::min((turning() ? std::lerp(sky_past_.wind, sky_now_.wind, sky_turned()) : sky_now_.wind) * 0.28F / 5.2F, 2.0F);
                std::tie(rainPlace_, rainFall_) = aim_rain_map(plan, camera.position, slant, 0.32F * slant, 32.0F);
            }
        }
        {
            const std::uint32_t size = plan.settings.cascadeResolution; plan.atlasWidth = grid.across * size; plan.atlasHeight = grid.down * size;
            for (auto& c : plan.cascades) c.atlas = {(c.index % grid.across) * size, (c.index / grid.across) * size, size, size};
        }
        if (!atlas_.valid() || atlas_.width != plan.atlasWidth || atlas_.height != plan.atlasHeight) {
            if (atlas_.valid()) { // its bind groups go with it
                device_->before_reuse();
                if (live_.valid() && !render::destroy_live_environment_renderer(*device_, live_, error)) return stage_failed("live renderer", error);
            }
            if (!render::create_cascaded_shadow_atlas(*device_, plan, atlas_, error) || !make_present_groups(error)) return stage_failed("shadow atlas creation", error);
        }
        // F6 swaps Realtime/Movie live: the palette material shader is
        // Realtime-only, so a quality flip rebuilds the live renderer.
        const bool paletteWanted=options_.foundryPalette && view.rtpVolume &&
            view.rtpVolume->quality==rtp::LabQuality::Realtime && labSetting("DVE_LAB_PALETTE",true);
        if (live_.valid() && paletteWanted!=livePalette_) {
            device_->before_reuse();
            if (!render::destroy_live_environment_renderer(*device_, live_, error)) return stage_failed("live renderer", error);
        }
        if (!live_.valid() && !create_live(paletteWanted,error)) return stage_failed("live renderer creation", error);
        if (!live_.materialResidency->set_image_budget(std::uint64_t(view.textureBudgetMiB)<<20)) {
            if(error) *error="resident material textures exceed the current texture budget";
            return false;
        }

        std::array<std::byte, render::kLiveFrameConstantBytes> constants{};
        std::array<float, 24> head{};
        std::copy(camera.viewProjection.begin(), camera.viewProjection.end(), head.begin());
        head[16] = 0.0F;                                         // environment rotation
        // Ambient (image-based) light strength: the CPU scales its sky/ground ambient by
        // globalIlluminationIntensity, and has none with global illumination off.
        head[17] = environment.globalIlluminationMode == GlobalIlluminationMode::Off
                       ? 0.0F : environment.globalIlluminationIntensity * (1.0F + flash_);   // a bolt lights up the sky
        head[18] = 0.0F;                                         // exposure EV (applied at present)
        head[19] = static_cast<float>(std::max(lighting_.specularMipLevels, 1U) - 1U);
        head[20] = camera.position.x; head[21] = camera.position.y; head[22] = camera.position.z; head[23] = 1.0F;
        std::memcpy(constants.data(), head.data(), sizeof(head));
        // Physical sky: the sun's colour is what reaches the ground (transmittance applied).
        const Float3 sunLight = sky_.sun_light();
        render::GpuLiveSunConstants sun = render::make_live_sun_constants(
            shadowsOn ? &plan : nullptr, environment.sunDirection, sunLight,
            sunOn ? std::numbers::pi_v<float> : 0.0F,
            environment.shadowStrength, camera.forward);
        if (environment.shadowFilter == RenderEnvironment::ShadowFilter::Pcss) { sun.cascadeDepth[0][2] = std::max(std::tan(environment.shadowSoftnessRadians), 1.0e-5F); sun.cascadeDepth[0][3] = static_cast<float>(environment.shadowTaps); }
        const bool virtualOn = environment.virtualShadows && sunOn && ScreenShadowPass::wanted(environment) && environment.shadowStrength > 0.0F && !draws_.empty() && !shader_blobs::player_virtual_shadow_pages_cs().empty();
        // Exact shadows, worked out for each pixel: the materials then leave the maps of these lights to fog
        const bool exactly = ScreenShadowPass::wanted(environment) && environment.shadowStrength > 0.0F && !draws_.empty(), rayShadowsOn = exactly && environment.rayTracedShadows && RayShadowPass::supported(*device_);
        const bool stencilOn = exactly && !rayShadowsOn && environment.stencilShadows && StencilShadowPass::supported(*device_), exactOn = stencilOn || rayShadowsOn;
        ExactShadowLights exactLights;
        if (exactOn) {
            const bool lampStands = environment.lamp.strength > 0.0F && !environment.lamp.atEye; const std::array<float, 12> l = lamp_rows(environment.lamp, camera.position, camera.forward);
            exactLights.lights = {ExactShadowLight{sunOn, unit(environment.sunDirection, {0.0F, 1.0F, 0.0F}), std::tan(environment.shadowSoftnessRadians)}, ExactShadowLight{lampStands, {l[0], l[1], l[2]}, environment.lamp.radiusMeters}, ExactShadowLight{blackStands, {uvRows[0], uvRows[1], uvRows[2]}, 0.02F}};
        }
        if (virtualOn || (exactOn && sunOn)) sun.cascadeDepth[1][2] = 1.0F; // the ordinary maps are left to fog
        if (sunOn) { sun.cloudShade = weather_.shade; sun.cloudField = weather_.field; }
        std::memcpy(constants.data() + render::kLiveSunConstantsOffset, &sun, sizeof(sun));

        if (view.rtpVolume != nullptr && !traced_.lamps) {   // the tracing pass has them among the scene's lights
            render::GpuLivePointLights lamps;
            const auto& sources=view.rtpVolume->lights;
            // Authored fixtures are shaded by the GPU emitter loop from the
            // packed scene lights; adding them here too would double them.
            const std::size_t lampCount=std::min(sources.size(),lamps.intensity.size());
            lamps.count[0] = static_cast<float>(lampCount);
            for (std::size_t i = 0; i < lampCount; ++i) {
                const rtp::RtpFlameLight& lamp = view.rtpVolume->lights[i];
                lamps.positionRadius[i] = {lamp.position[0], lamp.position[1], lamp.position[2], lamp.radius};
                lamps.intensity[i] = {lamp.intensity[0], lamp.intensity[1], lamp.intensity[2], 0.0F};
            }
            // Fold the dimmer ember/spark clusters into the closest retained
            // flame for surface shading. Volume scattering keeps every light.
            for(std::size_t i=lampCount;lampCount && i<sources.size();++i) {
                std::size_t nearest=0;
                float best=std::numeric_limits<float>::max();
                for(std::size_t j=0;j<lampCount;++j) {
                    float d=0;
                    for(int k=0;k<3;++k) {
                        float dx=sources[i].position[k]-lamps.positionRadius[j][k];
                        d+=dx*dx;
                    }
                    if(d<best){nearest=j;best=d;}
                }
                for(int k=0;k<3;++k)lamps.intensity[nearest][k]+=sources[i].intensity[k];
            }
            lamps.count[0]=float(lampCount);
            std::memcpy(constants.data() + render::kLivePointLightsOffset, &lamps, sizeof(lamps));
        }

        {
            render::GpuLiveOtherLight other;
            other.black = uvRows;
            for (std::size_t i = 0; i < lamps.size(); ++i) {
                const std::array<float, 12> row = lamp_rows(*lamps[i], camera.position, camera.forward);
                std::copy(row.begin(), row.end(), other.lamps.begin() + static_cast<std::ptrdiff_t>(16U * i)); std::copy(lampMaps[i].begin(), lampMaps[i].end(), other.lamps.begin() + static_cast<std::ptrdiff_t>(16U * i + 12U));
            }
            other.blackShadow = blackMaps; other.shadowGrid = {static_cast<float>(grid.across), static_cast<float>(grid.down), kLampNearest, 0.0F};
            rainGrid_ = {static_cast<float>(grid.across), static_cast<float>(grid.down), 0.0F, 0.0F}; rainFall_[3] = weather_.grey;
            if (!environment.vision.heat()) other.wet = {wet_, environment.weather.puddles, rainNow_, static_cast<float>(std::fmod(view.weatherSeconds, 3600.0))};
            other.rainPlace = rainPlace_; other.rainFall = rainFall_;
            if (wetMap_ && (wetPassed_ < 0.0F || wet_ <= 0.0F || rainPlace_[3] <= 0.0F || view.averageFrames)) wetMap_->forget();
            if (wetMap_ && wetMap_->view()) other.wetPlace = wetMap_->place();
            std::copy(other.lamps.begin(), other.lamps.end(), lamps_.begin()); std::copy(other.blackShadow.begin(), other.blackShadow.end(), lamps_.begin() + 64); std::copy(other.shadowGrid.begin(), other.shadowGrid.end(), lamps_.begin() + 68);
            if (exactLights.lights[1].on) std::fill_n(other.lamps.begin() + 12, 4, 0.0F);
            if (exactLights.lights[2].on) other.blackShadow = {};
            if (const auto& v = environment.vision; v.sight != RenderEnvironment::Sight::Visible) {
                other.band = {v.heat() ? 2.0F : 1.0F, v.sight == RenderEnvironment::Sight::Aerochrome ? 2.0F : v.sight == RenderEnvironment::Sight::FalseColor ? 3.0F : 1.0F, v.heat() ? 0.0F : v.lamp, std::cos(v.lampConeDegrees * 0.017453293F)};
                const float shine = std::clamp((sunLight.x + sunLight.y + sunLight.z) / 3.0F * (sunOn ? 1.0F : 0.0F), 0.0F, 1.2F);
                other.bandMore = {v.lampReachMeters, v.airCelsius, v.sunCelsius * shine, v.skyCelsius};
            }
            band_ = other.band; bandMore_ = other.bandMore;
            std::memcpy(constants.data() + render::kLiveOtherLightOffset, &other, sizeof(other));
        }

        // Baked shadows. The maps then hold only what moves, unless fog or lamps without baked shadows need the rest too.
        const bool bakedOn = environment.bakedShadowMeters > 0.0F && ScreenShadowPass::wanted(environment) && environment.shadowStrength > 0.0F && !shader_blobs::player_screen_shadow_ps().empty();
        bool onlyMoving = false; movingDraws_.clear();
        if (bakedOn) {
            if (!bakedShadows_) bakedShadows_ = std::make_unique<BakedShadowPass>(*device_);
            render::BakedShadowLights lights; lights.sun = sunOn; lights.sunDirection = environment.sunDirection; lights.sunSpread = std::tan(environment.shadowSoftnessRadians);
            lights.lamp = environment.lamp.strength > 0.0F && !environment.lamp.atEye; lights.lampPlace = {lampRows[0], lampRows[1], lampRows[2]}; lights.lampRadius = environment.lamp.radiusMeters;
            lights.black = blackStands; lights.blackPlace = {uvRows[0], uvRows[1], uvRows[2]};
            if (!bakedShadows_->update(view, draws_, lights, error)) return stage_failed("baked shadows", error);
            onlyMoving = shadowsOn && bakedShadows_->current() && environment.more_lamps() == 0U && !(environment.lamp.strength > 0.0F && environment.lamp.atEye) && !fog_wanted(view) && !falls;
            if (onlyMoving) { movingDraws_ = draws_; for (auto& d : movingDraws_) if (bakedShadows_->still(d)) d.castsShadow = false; }
        } else bakedShadows_.reset();
        // Plants
        foliageDrawn_ = false;
        if (view.vegetation != nullptr && !shader_blobs::player_foliage_vs().empty()) {
            if (!foliage_) foliage_ = std::make_unique<FoliagePass>(*device_);
            FoliageView plants;
            plants.position = camera.position; plants.forward = camera.forward; plants.viewProjection = camera.viewProjection;
            plants.pixelsPerMeter = 0.5F * static_cast<float>(height_) / std::tan(std::clamp(view.camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F);
            plants.wetness = 0.55F * wet_; plants.rain = rainNow_; // drops run off leaves, a film stays on some
            plants.seconds = view.vegetationSeconds; plants.frame = static_cast<std::uint32_t>(frameIndex_); plants.resolvedOverTime = options_.temporalAntiAliasing;
            if (!foliage_->prepare(*view.vegetation, plants, shadowsOn && !onlyMoving ? &plan : nullptr, live_, lighting_, atlas_, error))
                return stage_failed("plants", error);
            foliageDrawn_ = true;
        }

        // Screen-space ambient occlusion: depth pre-pass -> AO image the main pass samples.
        const bool aoOn = options_.ambientOcclusion && environment.ambientOcclusionSamples > 0U &&
                          environment.ambientOcclusionMaxDistanceMeters > 0.0F &&
                          environment.globalIlluminationMode != GlobalIlluminationMode::Off && !draws_.empty();
        const bool aoTraced = aoOn && options_.ambientOcclusionMode == PlayerAmbientOcclusionMode::VoxelTraced &&
                              shader_blobs::player_traced_ao_ps().size() > 0U;
        // Traced indirect light; sky misses read the sky tables in Physical mode.
        const bool giTraced = options_.globalIllumination != PlayerGlobalIlluminationMode::Ambient &&
                              environment.globalIlluminationMode != GlobalIlluminationMode::Off &&
                              environment.globalIlluminationIntensity > 0.0F &&
                              !draws_.empty() && shader_blobs::player_traced_gi_ps().size() > 0U;
        const char* experiment=std::getenv("DVE_SPLIT_RC_EXPERIMENT");
        const bool requestSplit=experiment && std::strcmp(experiment,"0")!=0;
        const auto owner=choose_indirect_diffuse_owner(
            giTraced,options_.globalIllumination==PlayerGlobalIlluminationMode::RadianceCascades,
            rcCascadePipeline_ && rcGatherPipeline_,requestSplit);
        const bool giCascades=uses_screen_cascades(owner) || uses_split_cascades(owner);
        // Switching GI owners must never reuse the previous split RC texture.
        if(!giCascades)splitStaticFrameValid_=false;
        const bool fogOn = fog_wanted(view) && !shader_blobs::player_fog_ps().empty();
        if ((aoTraced || giTraced || (fogOn && fog_needs_scene_grid(view))) &&
            !update_scene_grid(view, view.camera.position, giTraced && options_.meshGi, error))
            return stage_failed("scene voxel grid", error);
        contact_ = {};
        const bool screenShadowsOn = ScreenShadowPass::wanted(environment) && !draws_.empty() && !shader_blobs::player_screen_shadow_ps().empty();
        if ((environment.screenShadowMeters > 0.0F || screenShadowsOn) && environment.shadowMode != ShadowMode::Off && !environment.vision.heat() && !draws_.empty()) {
            const bool black = environment.blackLight.strength > 0.0F && !environment.blackLight.atEye;
            contact_ = {environment.screenShadowMeters, 16.0F, sunOn ? 1.0F : 0.0F, 0.0F, lampRows[0], lampRows[1], lampRows[2], environment.lamp.strength > 0.0F ? 1.0F : 0.0F, uvRows[0], uvRows[1], uvRows[2], black ? 1.0F : 0.0F};
            if (!sunOn && contact_[7] < 0.5F && !black) contact_ = {};
        }
        const bool contactOn = contact_[0] > 0.0F;
        if ((aoOn || giTraced || contactOn || screenShadowsOn) &&
            !record_screen_passes(environment, camera, constants, plan, aoOn, aoTraced, giTraced, giCascades, error))
            return stage_failed("ambient occlusion / indirect light", error);
        // Full screen-space zero-readback GPU ReSTIR GI runs inside record_screen_passes via restirGiPipeline_.
        // Keep the legacy probe fallback only if player_restir_gi_ps was unavailable.
        if (options_.globalIllumination == PlayerGlobalIlluminationMode::ReSTIRPathTrace &&
            !restirGiPipeline_ &&
            environment.globalIlluminationMode != GlobalIlluminationMode::Off &&
            environment.globalIlluminationIntensity > 0.0F &&
            !record_restir_pass(view, environment, camera, constants, error))
            return stage_failed("ReSTIR path trace GI", error);
        // Whitewater stays opt-in: the executor fence-waits every frame and its
        // output is only averaged into a global finish-pass tint, not composited
        // per-pixel. DVE_WHITEWATER_FX enables that diagnostic path.
        whitewaterFx_ = {};
        const char* whitewaterFx = std::getenv("DVE_WHITEWATER_FX");
        const bool whitewaterEnabled = whitewaterFx != nullptr && std::strcmp(whitewaterFx, "0") != 0 &&
            ((view.ocean != nullptr) || (view.ground != nullptr));
        if (whitewaterEnabled &&
            !shader_blobs::water_whitewater_fx_cs().empty() &&
            !record_whitewater_pass(view, environment, camera, error))
            return stage_failed("Water/snow whitewater FX", error);
        const bool fieldFresh = screenShadowsOn && environment.fieldShadowMeters > 0.0F;
        if (screenShadowsOn) {
            if (!screenShadows_) { screenShadows_ = std::make_unique<ScreenShadowPass>(*device_); }
            if (!screenShadows_->resize(width_, height_, error)) return stage_failed("screen shadows", error);
            ScreenShadowFrame f; f.cameraPosition = camera.position; f.draws = draws_; f.depth = depth_; f.depthView = depthView_; f.sampler = depthSampler_;
            f.before = aoOn || contactOn ? aoView_ : rhi::TextureViewHandle{}; f.screenConstants = aoConstants_; f.screenConstantBytes = 512U; f.triangleIndices = triangleIndices_;
            // Where there are maps, only the sun's end somewhere
            f.sun = sunOn; f.sunSpread = std::tan(environment.shadowSoftnessRadians); f.sunMapsEnd = shadowsOn && sunOn && !plan.cascades.empty() ? shadowSettings.maximumDistanceMeters : 0.0F;
            f.lamp = !shadowsOn && environment.lamp.strength > 0.0F; f.blackLight = !shadowsOn && blackStands; f.lampRadius = environment.lamp.radiusMeters; f.blackRadius = 0.02F;
            if (environment.planarShadows > 0.0F && sunOn && environment.sunDirection.y > 0.02F) {
                if (!record_planar(environment, camera, constants, plan, error)) return stage_failed("planar shadows", error);
                f.planar = planarDepth_; f.planarView = planarView_;
            }
            if (bakedOn) f.baked = bakedShadows_.get();
            if (virtualOn) {
                if (!virtualShadows_) virtualShadows_ = std::make_unique<VirtualShadowPass>(*device_);
                VirtualShadowFrame v; v.skipHidden = options_.skipHidden; v.cameraPosition = camera.position; v.pixelMeters = 2.0F * std::tan(std::clamp(view.camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F) / static_cast<float>(height_); v.width = width_; v.height = height_;
                v.draws = draws_; v.plants = foliageDrawn_ ? foliage_.get() : nullptr; v.depth = depth_; v.depthView = depthView_; v.sampler = depthSampler_; v.screenConstants = aoConstants_; v.screenConstantBytes = 512U;
                v.frameConstants = constants; v.lighting = &lighting_; v.live = &live_;
                if (!virtualShadows_->record(view, v, error)) return stage_failed("virtual shadow maps", error);
                f.virtualMaps = virtualShadows_.get(); f.sunMapsEnd = 1.0e9F; // they end nowhere
            }
            if (stencilOn) {
                if (!stencilShadows_) stencilShadows_ = std::make_unique<StencilShadowPass>(*device_);
                StencilShadowFrame s; s.cameraPosition = camera.position; s.pixelsPerMeter = 0.5F * static_cast<float>(height_) / std::tan(std::clamp(view.camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F);
                s.viewProjection = camera.viewProjection; s.draws = draws_; s.depth = depth_; s.depthView = depthView_; s.sampler = depthSampler_; s.triangleIndices = triangleIndices_; s.width = width_; s.height = height_; s.lights = exactLights;
                if (!stencilShadows_->record(view, s, error)) return stage_failed("stencil shadows", error);
                f.exact = stencilShadows_->view();
            } else stencilShadows_.reset();
            if (rayShadowsOn) {
                if (!rayShadows_) rayShadows_ = std::make_unique<RayShadowPass>(*device_);
                RayShadowFrame s; s.cameraPosition = camera.position; s.pixelsPerMeter = 0.5F * static_cast<float>(height_) / std::tan(std::clamp(view.camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F);
                s.draws = draws_; s.depth = depth_; s.depthView = depthView_; s.sampler = depthSampler_; s.screenConstants = aoConstants_; s.screenConstantBytes = 512U; s.triangleIndices = triangleIndices_; s.width = width_; s.height = height_; s.rays = environment.shadowRays; s.lights = exactLights;
                if (!rayShadows_->record(view, s, error)) return stage_failed("ray-traced shadows", error);
                usedRayShadows_ = true;
                f.exact = rayShadows_->view();
                if (frameIndex_==1 && env_is_one("DVE_RENDER_AUDIT"))
                    std::fprintf(stderr,"vulkan ray shadow pass active on %s\n",device_->capabilities().adapterName.c_str());
            } else rayShadows_.reset();
            if (!screenShadows_->record(view, f, error)) return stage_failed("screen shadows", error);
        }

        render::LiveEnvironmentFrameDesc frame;
        frame.flowSeconds = view.vegetationSeconds;
        const bool bakes = environment.lightProbeMeters > 0.0F && view.localIrradianceGrid == nullptr && environment.globalIlluminationMode != GlobalIlluminationMode::Off && !environment.vision.heat() && !draws_.empty();
        if (bakes) {
            if (!screenShadows_) screenShadows_ = std::make_unique<ScreenShadowPass>(*device_);
            if (!fieldFresh) { ScreenShadowFrame f; f.cameraPosition = camera.position; f.draws = draws_; screenShadows_->update_field(view, f); }
            update_light_probes(view, sunOn ? sunLight : Float3{}, lamps, camera);
        }
        if (!bakes && bakedProbes_) { if (nextProbes_.valid()) nextProbes_.wait(), nextProbes_ = {}; bakedProbes_.reset(); probeKey_.clear(); ++bakedRevision_; }
        if(!update_local_probe_resources(view,error))
            return stage_failed("local probe upload",error);
        if (wetMap_) frame.wetMap = wetMap_->view();
        frame.ambientOcclusion = screenShadowsOn ? screenShadows_->view() : aoOn || contactOn ? aoView_ : rhi::TextureViewHandle{};
        frame.indirectLight = giTraced ? giView_ : rhi::TextureViewHandle{};
        if (surfaceRecords_) {
            frame.surfaceData = effectsFrame_; frame.surfaceDataBytes = effectsFrameBytes_;
            frame.surfaceBulk = effectsBulk_; frame.surfaceBulkBytes = effectsBulkBytes_;
        }
        // Light through gems and other clear crystals that cast shadows
        if (crystals_ && environment.gemLight > 0.0F && shadowsOn && !environment.vision.heat() && CrystalLightPass::supported()) {
            const std::vector<CrystalLightSource> sources = crystals_->light_sources();
            if (!sources.empty()) {
                if (!crystalLight_) crystalLight_ = std::make_unique<CrystalLightPass>(*device_);
                CrystalLightFrame c; c.sources = sources; c.camera = camera.position; c.strength = environment.gemLight;
                c.texels = environment.gemLightTexels > 0U ? environment.gemLightTexels : options_.quality == CpuRenderQuality::Reference ? 768U : 512U;
                c.lights[0] = {sunOn, unit(environment.sunDirection, {0.0F, 1.0F, 0.0F}), std::tan(std::min(environment.shadowSoftnessRadians, 0.0047F))}; // never larger than the real sun, or the flecks wash out
                for (std::size_t i = 0; i < lamps.size(); ++i) { const std::array<float, 12> row = lamp_rows(*lamps[i], camera.position, camera.forward); c.lights[i + 1U] = {lamps[i]->strength > 0.0F, {row[0], row[1], row[2]}, lamps[i]->radiusMeters}; }
                if (!crystalLight_->record(c, error)) return stage_failed("light through crystals", error);
                if (crystalLight_->lit() > 0U) {
                    frame.crystalSquares = crystalLight_->squares(); frame.crystalSquareBytes = CrystalLightPass::kTableBytes;
                    frame.crystalLight = crystalLight_->light(); frame.crystalLightBytes = crystalLight_->light_bytes();
                }
            }
        }
        frame.localProbeWords = localProbeWords_;
        frame.localProbeRevision = localProbeGeneration_;
        for(std::size_t p=0;p<2;++p)
            frame.localReflectionCubes[p]=localReflectionGpu_[p].view;
        frame.colorTarget = hdr_;
        frame.depthTarget = depth_;
        frame.width = width_;
        frame.height = height_;
        frame.frameConstants = constants;
        frame.polygonDraws = onlyMoving ? std::span<const render::LivePolygonDraw>(movingDraws_) : std::span<const render::LivePolygonDraw>(draws_);
        frame.cameraWorldPosition = camera.position;
        // The background is drawn by the present pass (CPU-matching sky, see player_present_ps).
        frame.drawSkybox = false;
        frame.drawMaterials = true;
        frame.drawShadowCasters = shadowsOn;
        frame.refreshStaticShadowCasters = true;
        frame.skipHidden = frame.keepStillShadows = options_.skipHidden;
        if (foliageDrawn_) {
            frame.extraGeometry = foliage_.get();
            // The pre-pass has the same depth, unless something in it was drawn without its holes
            frame.depthReady = (aoOn || giTraced || contactOn || screenShadowsOn) && std::all_of(draws_.begin(), draws_.end(), [](const render::LivePolygonDraw& d) {
                return std::all_of(d.asset->materials.begin(), d.asset->materials.end(), [](const VoxelMaterialDefinition& m) { return m.blendMode == MaterialBlendMode::Opaque && !(m.transmission > 0.0F); });
            });
        }
        if (traced_.on) {
            frame.glassReplacedLater = traced_.cameraBounces > 0U;
            if (!record_effect_pictures(frame, constants, plan, error)) return stage_failed("pictures for traced light", error);
            if (!camera_transport()) frame.colorTarget = effects_->picture(3U);
            // On opaque camera-ray scenes the ray shader supplies all light,
            // including shadows. Only raster depth is needed for composition.
            // Retain full coverage and shadow maps for their other consumers.
            else if (!onlyMoving && !fogOn && !foliageDrawn_ && !falls && !options_.denoiser &&
                     !view.ocean && !view.rtpVolume && view.soapBubbles.empty() &&
                     !(crystals_ && crystals_->anything_to_draw()) &&
                     std::all_of(draws_.begin(),draws_.end(),[](const auto& draw) {
                         return draw.dashrSubmeshIndices.empty() && !draw.asset->deformation &&
                             std::all_of(draw.asset->materials.begin(),draw.asset->materials.end(),[](const auto& m) {
                                 return m.blendMode==MaterialBlendMode::Opaque && m.transmission==0 &&
                                     !material_has_displacement_settings(m);
                             });
                     })) {
                frame.depthPrepassOnly=true;
                frame.drawShadowCasters=frame.drawMaterials=frame.drawSkybox=false;
            }
        }
        const bool gpuTs = gpu_timestamps_enabled();
        const bool automatic=automaticVisibility() && options_.skipHidden && !traced_.on;
        bool hizWanted=env_is_one("DVE_GPU_CULL");
        if (automatic) {
            const auto& caps=device_->capabilities();
            const auto mode=visibilitySelector_.select(width_,height_,frame.polygonDraws.size(),
                caps.maxIndexedIndirectCount && caps.maxComputeInvocations>=256U &&
                !shader_blobs::player_hiz_build_cs().empty() &&
                !shader_blobs::player_cull_indirect_cs().empty(),
                std::any_of(frame.polygonDraws.begin(),frame.polygonDraws.end(),
                    [](const auto& d){return !d.meshlets.empty();}));
            frame.skipHidden=mode!=VisibilitySelector::Direct;
            hizWanted=mode>=VisibilitySelector::HiZ;
            if (mode==VisibilitySelector::HiZ) {
                // Per-frame draw copies only; the cached meshlets stay for
                // the Meshlets trial and a Meshlets winner.
                auto& items=onlyMoving ? movingDraws_ : draws_;
                for (auto& draw : items) { draw.meshlets={}; draw.reorderedMeshlets=false; }
            }
            frame.sampleRejection=visibilitySelector_.sampleIndirect();
        }
        frame.measureGpuTimestamps = gpuTs || (automatic && visibilitySelector_.probing());
        // The final timestamped command on this graphics queue covers the
        // preceding scene, transport and cloud submissions. Keep the timing
        // slots distinct so the CPU can record ahead of the GPU. A GI probe
        // (transport bit 65536) defers the same way even without the GPU
        // timestamp display, so probing does not fence-wait every frame;
        // record_effects still decides whether the probe actually runs.
        const bool giProbe=(transport_env_flags().value_or(0U)&65536U)!=0U;
        frame.deferMainTiming = (gpuTs || giProbe) && traced_.on && camera_transport() && device_->capabilities().timestampQueries;
        rhi::FenceHandle transportDone{};
        deferTimingResolve_=frame.deferMainTiming;
        if (frame.skipHidden && !traced_.on && hizWanted &&
            device_->capabilities().maxIndexedIndirectCount &&
            device_->capabilities().maxComputeInvocations >= 256U &&
            !shader_blobs::player_hiz_build_cs().empty() &&
            !shader_blobs::player_cull_indirect_cs().empty()) {
            frame.hizBuildShader = shader_blobs::player_hiz_build_cs();
            frame.cullShader = shader_blobs::player_cull_indirect_cs();
            frame.hizSampler = depthSampler_;
            usedHiZ_ = true;
        }
        render::LiveEnvironmentFrameStats liveStats;
        rhi::FenceHandle fence;
        const double drawAt=sample();
        const auto drawStart=std::chrono::steady_clock::now();
        if (!render::record_live_environment_frame(*device_, lighting_, plan, atlas_, live_, frame, liveStats,
                                                   &fence, error)) return stage_failed("live frame recording", error);
        // On Arc B580 the previous scene batch competes with the long
        // resident compute sequence. Pace submissions at the scene fence.
        // Instrumented frames already resolve this fence inside the live pass.
        if(view.rtpVolume && view.rtpVolume->quality==rtp::LabQuality::Realtime && options_.overlapFrames &&
           !gpuTs && fence && labSetting("DVE_LAB_SCENE_WAIT",device_->capabilities().adapterName.find("B580")!=std::string::npos) &&
           !device_->wait(fence,error)) return false;
        if (automatic) {
            // Include CPU preparation and submission as well as GPU completion.
            const double cost=milliseconds_since(drawStart);
            const bool decided=visibilitySelector_.record(cost, liveStats.cameraTests,liveStats.cameraRejects,
                    liveStats.indirectTests,liveStats.indirectRejects);
            if (decided) autoCullingDecided_=true;
            if (decided && env_is_one("DVE_RENDER_AUDIT")) {
                std::fprintf(stderr,"auto culling selected=%s source=%s",VisibilitySelector::name(visibilitySelector_.winner()),
                             liveStats.gpuTimestampsValid ? "CPU+GPU" : "CPU");
                for (auto mode : {VisibilitySelector::Direct,VisibilitySelector::Frustum,VisibilitySelector::HiZ,VisibilitySelector::Meshlets})
                    std::fprintf(stderr," %s=%.4fms/%.1f%%",VisibilitySelector::name(mode),visibilitySelector_.cost(mode),
                                 100*visibilitySelector_.rejection(mode));
                std::fprintf(stderr,"\n");
            }
        }
        if (gpuTs && liveStats.gpuTimestampsValid) {
            stats_.gpu.valid = true;
            stats_.gpu.mainSceneMs = liveStats.gpuMainPassMilliseconds;
            recompute_gpu_total();
        }
        const double tracedAt=sample();
        if (traced_.on) {
            if (!record_effects(camera, sun, frame.deferMainTiming ? &transportDone : nullptr, error)) return stage_failed("traced light", error);
            frame.colorTarget = hdr_;
        }
        const double postAt=sample();
        // Before the smoke, which may drift in front of the crystals
        if (crystals_ && crystals_->anything_to_draw() && !draw_crystals(view, camera, constants, error))
            return stage_failed("clear crystals", error);
        if (bubbles_) bubbles_->clear_drawn();
        if (!view.soapBubbles.empty() && BubblePass::supported()) {
            if (!bubbles_) bubbles_ = std::make_unique<BubblePass>(*device_);
            BubblePass::Frame bf{};
            bf.viewProjection = camera.viewProjection;
            bf.cameraPosition = camera.position;
            bf.simTimeSeconds = static_cast<float>(view.soapBubbleSeconds);
            bf.sunDirection = environment.sunDirection;
            bf.sunIntensity = environment.sunIntensity;
            bf.sunColor = environment.sunColor;
            bf.environmentIntensity = 1.0F;
            bf.environmentRotationRadians = 0.0F;
            bf.maxSpecularLod = static_cast<float>(lighting_.specularMipLevels > 0U ? lighting_.specularMipLevels - 1U : 0U);
            bf.exposureScale = std::max(environment.exposure, 0.01F);
            bf.width = width_;
            bf.height = height_;
            bf.hdr = hdr_;
            bf.depth = depth_;
            bf.skyCube = lighting_.specularPrefilterView;
            bf.skySampler = lighting_.sampler;
            const auto beforeView = bubbles_->view();
            const bool okBub = bubbles_->record(bf, view.soapBubbles, error);
            if (!(bubbles_->view() == beforeView) && !make_present_groups(error)) return false;
            if (!okBub) return stage_failed("soap bubbles", error);
        }
        if (options_.denoiser != nullptr && options_.temporalAntiAliasing) {
            // The scene once more as plain colours and once more as directions
            const auto drawn = constants;
            if (!read_half(hdr_, guidePictures_[0], error)) return stage_failed("reading the frame", error);
            for (std::size_t k = 1U; k < 3U; ++k) {
                const float kind = -static_cast<float>(k);
                std::memcpy(constants.data() + 17U * sizeof(float), &kind, sizeof(kind));
                frame.frameConstants = constants; frame.drawShadowCasters = false; frame.measureGpuTimestamps = false;
                render::LiveEnvironmentFrameStats unused; rhi::FenceHandle done;
                device_->before_reuse();
                if (!render::record_live_environment_frame(*device_, lighting_, plan, atlas_, live_, frame, unused, &done, error)) return stage_failed("denoiser guides", error);
                if (crystals_ && crystals_->anything_to_draw() && !draw_crystals(view, camera, constants, error, true)) return stage_failed("denoiser guides of crystals", error);
                if (!read_half(hdr_, guidePictures_[k], error)) return stage_failed("reading the denoiser guides", error);
            }
            device_->before_reuse();
            constants = drawn;
            guideDepth_.resize(static_cast<std::size_t>(width_) * height_);
            if (!device_->read_texture(depth_, 0U, 0U, std::as_writable_bytes(std::span(guideDepth_)), static_cast<std::size_t>(width_) * sizeof(float), error) ||
                !device_->write_texture(hdr_, 0U, 0U, std::as_bytes(std::span(guidePictures_[0])), static_cast<std::size_t>(width_) * 8U, error)) return stage_failed("denoiser guides", error);
            guideEye_ = camera.position;
        }
        fogActive_ = false;
        if (fogOn) {
            FogFrame fog;
            fog.inverseViewProjection = invert(camera.viewProjection);
            fog.cameraPosition = camera.position; fog.cameraForward = camera.forward;
            fog.seed = options_.temporalAntiAliasing ? static_cast<std::uint32_t>(frameIndex_) : 0U;   // grain that stands still unless frames are averaged
            fog.sun = shadowsOn ? &sun : nullptr;
            fog.cloudShade = weather_.shade; fog.cloudField = weather_.field; if (environment.skyMode == SkyMode::Physical) { fog.sunShare = weather_.sun; fog.skyShare = weather_.sky; }
            fog.depth = depth_; fog.depthView = depthView_; fog.depthSampler = depthSampler_;
            fog.atlas = &atlas_; fog.triangleIndices = triangleIndices_;
            fog.gridCells = gridBuffer_; fog.gridCellBytes = gridCapacity_;
            fog.gridPalette = gridPalette_; fog.gridPaletteBytes = 256U * sizeof(render::SceneGridMaterial);
            if (fog_needs_scene_grid(view) && !grid_.empty()) {
                const auto dims = grid_.dimensions(); const Float3 origin = grid_.origin();
                fog.gridPresent = true;
                fog.gridOrigin = {origin.x, origin.y, origin.z, grid_.cell_meters()};
                fog.gridSize = {static_cast<float>(dims[0]), static_cast<float>(dims[1]), static_cast<float>(dims[2]), gridLayout_};
            }
            fog.lamps = lamps_; if (!environment.vision.infrared()) fog.blackLight = uvRows;   // infrared does not see violet
            if (!fog_->record(view, fog, stats_.beams, error)) return stage_failed("fog", error);
            fogActive_ = true;
        }
        rtpActive_ = false;
        if (view.rtpVolume != nullptr && view.rtpVolume->valid() &&
            !record_rtp_volume(*view.rtpVolume, environment, camera, error))
            return stage_failed("RTP volume", error);
        cloudsReady_ = false;
        if (skies && !view.averageFrames && !submerged && !shader_blobs::player_cloud_ps().empty() &&
            (turning() || ((options_.halfResolutionClouds || options_.reuseClouds) && (uses_volume_clouds(*view.weather) || presentSky_.shapes[0] > 0.0F))) && !record_clouds(view, error))
            return stage_failed("cloud sky", error);
        if (turning()) { // rain and mist go from one sky to the other; the sky itself is in its picture
            const float t = sky_turned(); sky_rows(presentSky_, sky_past_, view); const PresentSky past = presentSky_; sky_rows(presentSky_, sky_now_, view);
            for (std::size_t i = 1; i < 4U; ++i) { presentSky_.weather[i] = std::lerp(past.weather[i], presentSky_.weather[i], t); presentSky_.rain[i] = std::lerp(past.rain[i], presentSky_.rain[i], t); }
            presentSky_.weather[0] = static_cast<float>(view.weatherSeconds); presentSky_.weather[2] = std::max(presentSky_.weather[2], 1.0e-3F);
        }
        if (wetPassed_ >= 0.0F && !view.averageFrames && wet_ > 0.0F && rainPlace_[3] > 0.0F && atlas_.valid() && !shader_blobs::player_wet_map_ps().empty()) { // for the next frame
            if (!wetMap_) wetMap_ = std::make_unique<WetMapPass>(*device_);
            WetMapFrame w; w.place = rainPlace_; w.fall = rainFall_; w.grid = {rainGrid_[0], rainGrid_[1]}; w.texels = std::max(plan.settings.cascadeResolution / 2U, 64U); w.still = atlas_.depthAtlas; w.moving = atlas_.dynamicDepthAtlas; w.stillView = atlas_.depthAtlasView; w.movingView = atlas_.dynamicDepthAtlasView;
            w.sampler = depthSampler_; w.triangleIndices = triangleIndices_; w.unseen = wet_; w.most = wetWanted_; w.gain = wetPassed_ / 12.0F; w.drying = wetPassed_ / 60.0F; w.sheltered = wetPassed_ / 180.0F; // out of the wind it dries slowly
            if (!wetMap_->record(w, error)) return stage_failed("wet ground", error);
        }
        if (lightning_ && bolts_ && !submerged) {
            LightningPass::Frame l; l.viewProjection = camera.viewProjection; l.width = width_; l.height = height_; l.depth = depth_; l.pixelsPerMeter = 0.5F * static_cast<float>(height_) / std::tan(std::clamp(view.camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F);
            l.haze = 0.04F + 0.18F * rainNow_ + 0.03F * std::max(environment.weather.haze - 1.0F, 0.0F); if (view.weather == ::rtp::atmo::WeatherPreset::Anvil) l.tint = {1.0F, 0.72F, 0.56F};
            const auto before = lightning_->view(); const bool drawnBolt = lightning_->record(l, error);
            if (!(lightning_->view() == before) && !make_present_groups(error)) return false;
            if (!drawnBolt) return stage_failed("lightning", error);
        }
        if (!record_finish(view, camera, error)) return stage_failed("water and bloom", error);
        if (transportDone || cloudTimingFence_) {
            // Main-scene ticks exist only when the timestamp display asked
            // for them; a probe-only deferral must not publish stale ones.
            if (transportDone && !device_->wait(transportDone,error)) return false;
            if (transportDone && gpuTs) {
                std::array<std::uint64_t,2> sceneTicks{};
                if (!device_->resolve_timestamps(live_.timestampPool,0U,sceneTicks,error)) return false;
                stats_.gpu.mainSceneMs=timestamp_delta_ms(sceneTicks[0],sceneTicks[1]);
                stats_.gpu.valid=true;
            }
            if (transportDone && !resolve_timestamp_pair(0U,1U,stats_.gpu.effectsMs,error)) return false;
            if (cloudTimingFence_) {
                if (!device_->wait(cloudTimingFence_,error) ||
                    !resolve_timestamp_pair(28U,29U,stats_.gpu.cloudMs,error)) return false;
                cloudTimingFence_={};
                stats_.gpu.valid=true;
            }
            recompute_gpu_total();
            if (pendingGiCost_) record_gi_cost();
        }
        deferTimingResolve_=false;
        if (foliageDrawn_) {
            const FoliageStats& plants = foliage_->stats();
            stats_.vegetationCopies = plants.copies; stats_.vegetationTriangles = plants.triangles; stats_.vegetationShadowTriangles = plants.shadowTriangles;
            stats_.vegetationDraws = plants.draws; stats_.vegetationSelectMilliseconds = plants.selectMilliseconds;
        }
        if (audit) std::fprintf(stderr,"render-stages,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n",
            preparedAt,surfacesAt-preparedAt,drawAt-surfacesAt,tracedAt-drawAt,postAt-tracedAt,sample()-postAt);
        stats_.polygons.submittedInstances = draws_.size();
        stats_.polygons.submittedTriangles = liveStats.materialTriangles;
        stats_.objectDraws = liveStats.materialDraws; stats_.shadowDraws = liveStats.shadowDraws; stats_.hiddenSurfaces = liveStats.hiddenSubmeshes;
        stats_.hizCandidates = liveStats.hizCandidates; stats_.hizRejected = liveStats.hizRejected; stats_.hizRecovered = liveStats.hizRecovered;
        const rhi::DeviceStatistics now = device_->statistics();
        stats_.uploadedBytes = now.uploadedBytes - uploadedBefore; stats_.submissions = now.commandListsSubmitted - submittedBefore;
        stats_.renderMilliseconds = milliseconds_since(start);
        rendered_ = true;
        return true;
    }

    // Grows a storage buffer when it must; the caller has made sure that nothing in flight reads it.
    bool effects_buffer(rhi::BufferHandle& buffer, std::size_t& capacity, std::span<const EffectsRow> rows, const char* name, std::string* error) {
        const std::size_t bytes = std::max<std::size_t>(rows.size_bytes(), 256U);
        if (!buffer || bytes > capacity) {
            std::string ignored;
            if (buffer) (void)device_->destroy_buffer(buffer, &ignored);
            rhi::BufferDesc desc;
            desc.bytes = bytes + bytes / 2U;
            desc.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination;
            // Keep the exact fallback addressable by raster and secondary rays.
            const auto transport=transport_env_flags();
            const auto features=virtual_features();
            const bool backing=&buffer==&effectsBulk_ && transport && (*transport&8U) &&
                ((features&(PicturePages|RayPages)) || ((features&VoxelPages) && std::ranges::any_of(sceneInstances_,
                    [](const auto& instance){return instance.object!=nullptr;})));
            desc.memory = backing ? rhi::MemoryDomain::Upload : rhi::MemoryDomain::DeviceLocal;
            if (backing) desc.bytes=bytes;
            desc.initialState = rhi::ResourceState::ShaderRead;
            desc.debugName = name;
            buffer = device_->create_buffer(desc, error);
            if (!buffer) { capacity = 0U; return false; }
            capacity = desc.bytes;
        }
        return device_->write_buffer(buffer, 0U, std::as_bytes(rows), error);
    }

    // Which light this frame needs rays for. Scenes without any are drawn as they always were.
    void plan_traced_light(const PlayerRenderView& view) {
        traced_ = {};
        traced_.glows = !view.environment.lights.empty() || (view.environment.pathTraceBounces > 0U && options_.quality != CpuRenderQuality::Fast) || (view.rtpVolume != nullptr && !view.rtpVolume->lights.empty());   // as the CPU: bloom belongs to scenes with lamps
        if (sceneInstances_.empty() || shader_blobs::player_effects_ps().empty()) return;
        RenderEnvironment& e = traced_.environment;
        e = apply_cpu_render_quality(view.environment, options_.quality);
        const bool reference = options_.quality == CpuRenderQuality::Reference;
        const bool sun = e.sunIntensity > 0.0F, shadows = sun && e.shadowMode != ShadowMode::Off && e.shadowStrength > 0.0F;
        bool under = false, clear = false, followed = false, glass = false;
        for (const EffectsInstance& in : sceneInstances_) {
            for (const PolygonSubmesh& s : in.asset->submeshes) {
                const VoxelMaterialDefinition& m = in.asset->materials[s.materialIndex];
                under = under || (m.shadingModel == MaterialShadingModel::Subsurface && m.subsurfaceScatterDistanceMeters > 0.0F);
                clear = clear || material_is_refractive(m);
                followed = followed || render::material_uses_camera_transport(m);
                glass = glass || m.transmission > 0.0F;   // no other pass can draw it, so it is followed at every quality
            }
        }
        traced_.glows = traced_.glows || followed;
        traced_.bounces = e.globalIlluminationMode != GlobalIlluminationMode::Off && e.globalIlluminationIntensity > 0.0F ? e.pathTraceBounces : 0U;
        const std::size_t flames = view.rtpVolume != nullptr ? view.rtpVolume->lights.size() : 0U;
        const bool soft = reference && shadows && e.shadowMode != ShadowMode::Hard;
        traced_.caustics = reference && clear && shadows && options_.causticResolution > 0U &&
            (view.caustics == CausticMode::Project || view.caustics == CausticMode::Quality);
        // Foundry can use the forward shader for its two point fixtures.
        // Keep explicit transport and non-point sources on the traced path.
        const bool forward=view.rtpVolume && view.rtpVolume->quality==rtp::LabQuality::Realtime &&
            e.pathTraceBounces==0 && e.lights.size()<=2 &&
            std::all_of(e.lights.begin(),e.lights.end(),[](const auto& l){return l.kind==SceneLightKind::Point;});
        traced_.lamps = !forward && (!e.lights.empty() || e.pathTraceBounces > 0U ||
            flames > render::GpuLivePointLights{}.intensity.size());
        traced_.on = traced_.lamps || soft || traced_.caustics || ((reference || glass) && followed) || (under && sun && e.subsurfaceMaxDistanceMeters > 0.0F);
        if (!traced_.on) return;
        traced_.lamps = traced_.lamps || flames > 0U;
        if (flames > 0U) append_flame_lights(*view.rtpVolume, e.lights);
        traced_.cameraBounces = followed ? (e.pathTraceBounces > 0U ? std::max(e.pathTraceBounces, 4U) : 12U) : 0U;
    }

    bool direct_paths() const {
        const auto& e=traced_.environment;
        return e.globalIlluminationMode==GlobalIlluminationMode::Off && e.pathTraceBounces>0;
    }
    bool camera_transport() const {
        return EffectsPass::uses_transport(direct_paths(),traced_.bounces>0);
    }

    // What the tracing pass needs to know of every pixel: its surface's look, its direction, which surface it is
    bool record_effect_pictures(render::LiveEnvironmentFrameDesc& frame, std::array<std::byte, render::kLiveFrameConstantBytes>& constants,
                                const render::CascadedShadowPlan& plan, std::string* error) {
        if (!effects_) effects_ = std::make_unique<EffectsPass>(*device_);
        const bool cameraRays=camera_transport();
        if (!cameraRays && !effects_->resize(width_, height_, error)) return false;
        const auto kind = [&](float value) { std::memcpy(constants.data() + 17U * sizeof(float), &value, sizeof(value)); };
        float sky{};
        std::memcpy(&sky, constants.data() + 17U * sizeof(float), sizeof(sky));
        const float plants = foliageDrawn_ && frame.drawShadowCasters ? 1.0F : 0.0F;
        std::memcpy(constants.data() + render::kLivePointLightsOffset + sizeof(float), &sky, sizeof(sky));
        std::memcpy(constants.data() + render::kLivePointLightsOffset + 2U * sizeof(float), &plants, sizeof(plants));
        // Camera rays obtain materials and normals directly at the hit.
        // Preserve the foliage shadow pass when vegetation needs its atlas.
        if (cameraRays && plants==0.0F) {
            kind(traced_.bounces > 0U ? -5.0F : -4.0F);
            frame.frameConstants = constants;
            return true;
        }
        const bool casters = frame.drawShadowCasters; std::vector<bool> cast; for (const auto& d : draws_) cast.push_back(d.castsShadow);
        for (std::size_t k = cameraRays ? 2U : 0U; k < 3U; ++k) {
            kind(-static_cast<float>(k + 1U));
            frame.frameConstants = constants;
            frame.colorTarget = cameraRays ? hdr_ : effects_->picture(k);
            frame.drawShadowCasters = k == 2U && plants > 0.0F;   // shadow maps with nothing but the plants
            if (frame.drawShadowCasters) for (auto& d : draws_) d.castsShadow = false;
            render::LiveEnvironmentFrameStats unused;
            rhi::FenceHandle done;
            const bool drawn = render::record_live_environment_frame(*device_, lighting_, plan, atlas_, live_, frame, unused, &done, error);
            for (std::size_t i = 0; i < draws_.size(); ++i) draws_[i].castsShadow = cast[i];
            if (!drawn) return false;
            device_->before_reuse();
        }
        frame.drawShadowCasters = casters;
        kind(traced_.bounces > 0U ? -5.0F : -4.0F);
        frame.frameConstants = constants;
        return true;
    }

    bool record_effects(const CameraFrame& camera, const render::GpuLiveSunConstants&, rhi::FenceHandle* deferred, std::string* error) {
        const RenderEnvironment& e = traced_.environment;
        const std::uint32_t seed = options_.temporalAntiAliasing ? static_cast<std::uint32_t>(frameIndex_) : 0U;
        const bool sun = e.sunIntensity > 0.0F, shadows = sun && e.shadowMode != ShadowMode::Off && e.shadowStrength > 0.0F;
        const bool soft = e.shadowMode == ShadowMode::Soft || e.shadowMode == ShadowMode::Hybrid;
        const Float3 toSun = unit(e.sunDirection, {0.0F, 1.0F, 0.0F}), light = sky_.sun_light();
        EffectsFrame f;
        f.scene = &effectsScene_;
        f.directPaths=direct_paths();
        f.viewProjection = camera.viewProjection;
        f.frameIndex = frameIndex_;
        EffectsConstants& c = f.constants;
        c.inverseViewProjection = invert(camera.viewProjection);
        c.eye = {camera.position.x, camera.position.y, camera.position.z, std::bit_cast<float>(seed)};
        c.forward = {camera.forward.x, camera.forward.y, camera.forward.z, camera.nearPlane};
        c.viewport = {static_cast<float>(width_), static_cast<float>(height_), traced_.bounces > 0U ? 1.0F : 0.0F, static_cast<float>(traced_.cameraBounces)};
        c.sun = {toSun.x, toSun.y, toSun.z, sun ? 1.0F : 0.0F};
        c.sunLight = {light.x, light.y, light.z, shadows ? e.shadowStrength : 0.0F};
        const float samples = static_cast<float>(std::clamp(e.shadowSamples, 1U, 16U));
        c.shadow = {!shadows ? 0.0F : soft ? 2.0F : 1.0F, std::tan(e.shadowSoftnessRadians), soft ? samples : 1.0F,
                    e.shadowMode == ShadowMode::Contact ? e.contactShadowDistanceMeters : e.shadowMaxDistanceMeters};
        const std::uint32_t paths = std::clamp(e.pathTraceSamples, 1U, 256U), lamps = std::clamp(e.localLightSamples, 1U, 64U);
        // Scene/script values can exceed the validated bound (64); clamp like
        // paths/lamps so one dispatch cannot run an unbounded bounce budget.
        const std::uint32_t bounces = std::clamp(f.directPaths ? e.pathTraceBounces
                                                               : std::max(traced_.bounces, 1U), 1U, 64U);
        c.budget = {static_cast<float>(lamps), static_cast<float>(paths), static_cast<float>(bounces), e.pathTraceRoulette ? 1.0F : 0.0F};
        c.indirect = {traced_.bounces > 0U ? e.globalIlluminationIntensity : 0.0F, e.globalIlluminationMaxDistanceMeters, e.shadowBiasMeters, e.shadowMaxDistanceMeters};
        const bool cube = e.hdri || e.skyMode == SkyMode::Physical || e.studioLamps;
        c.sky = {e.skyColor.x, e.skyColor.y, e.skyColor.z, cube ? 1.0F : 0.0F};
        c.ground = {e.groundColor.x, e.groundColor.y, e.groundColor.z, camera.farPlane};
        c.under = {e.subsurfaceMaxDistanceMeters, 16.0F, traced_.caustics ? 1.0F : 0.0F, shadows && e.shadowMode == ShadowMode::Hybrid ? e.contactShadowDistanceMeters : 0.0F};
        c.cloudShade = weather_.shade; c.cloudField = weather_.field;
        f.target = hdr_; f.depth = depth_; f.depthView = depthView_; f.sampler = depthSampler_;
        f.skyCube = lighting_.specularPrefilterView; f.skySampler = lighting_.sampler;
        f.sceneFrame = effectsFrame_; f.sceneFrameBytes = effectsFrameBytes_; f.sceneBulk = effectsBulk_; f.sceneBulkBytes = effectsBulkBytes_;
        f.triangleIndices = triangleIndices_; f.worn = effectsScene_.worn();
        f.hybrid = hybridPaths_;
        const double lampRays = traced_.lamps ? static_cast<double>(lamps) : 0.0;
        const double followed = traced_.cameraBounces > 0U ? static_cast<double>(paths) * std::min(traced_.cameraBounces, 6U) * (3.0 + lampRays) : 0.0;
        const double rays = lampRays + (shadows ? c.shadow[2] + 1.0 : 0.0) + ((traced_.bounces > 0U || f.directPaths) ? static_cast<double>(paths) * bounces * (2.0 + lampRays) : 0.0) + followed;
        f.tiles = static_cast<std::uint32_t>(std::ceil(std::sqrt(rays * width_ * height_ / 2.0e7)));
        const unsigned flags=transport_env_flags().value_or(0U);
        const bool tune=(flags&65536U) && (flags&16U) && !(flags&(64|128|256|1024|4096)) &&
            !f.directPaths && paths==2 && c.viewport[2]>0 && !options_.liveGpuTimings &&
            device_->capabilities().timestampQueries;
        if (tune) f.selectiveGI=giSelector_.select(frameIndex_,flags,width_,height_);
        if ((gpu_timestamps_enabled() || (tune && giSelector_.probing())) && ensure_gpu_timestamps(error))
            f.timing = gpuTimestamps_;
        if (tune && giSelector_.probing() && !f.timing) return false;
        if (f.timing && frameIndex_ == 1U && (env_nonempty("DVE_PATH_BENCH_DIR") || env_nonempty("DVE_TRANSPORT_BENCH_DIR"))) {
            std::fprintf(stderr, "effects bulk bytes=%zu\n", effectsScene_.bulk().size() * sizeof(EffectsRow));
            std::fprintf(stderr, "effects adapter=%s bounces=%u paths=%u camera=%u tiles=%u\n",
                         device_->capabilities().adapterName.c_str(), traced_.bounces, paths, traced_.cameraBounces, f.tiles);
        }
        // A GI-probe deferral with no probe running has no timing to
        // defer; drop it instead of failing or handing back a fence whose
        // timestamps were never written.
        if (deferred && gpu_timestamps_enabled() && !f.timing) return false;
        if (!f.timing) deferred=nullptr;
        f.timingFence=deferred;
        if (!effects_->record(f, error)) return false;
        stats_.transportFlags = effects_->transport_flags();
        stats_.transportBounces = stats_.transportFlags ? bounces : 0U;
        stats_.transportReuseAccepted = effects_->transport_reuse_accepted();
        if (f.timing && !deferred) {
            if (!resolve_timestamp_pair(0U, 1U, stats_.gpu.effectsMs, error)) return false;
            if (gpu_timestamps_enabled()) {
                stats_.gpu.valid = true;
                recompute_gpu_total();
            }
        }
        if (tune && !deferred) record_gi_cost();
        pendingGiCost_=tune && deferred;
        return true;
    }

    void record_gi_cost() {
        const bool decided=giSelector_.record(stats_.gpu.effectsMs);
        if (decided) autoGiDecided_=true;
        if (decided && env_is_one("DVE_RENDER_AUDIT"))
            std::fprintf(stderr,"auto GI selected=%s shared=%.4fms selective=%.4fms\n",
                giSelector_.efficient() ? "selective" : "shared",giSelector_.shared(),giSelector_.reduced());
    }

    // Packs what the material tables lack and gives every draw its records. Without any such surface nothing is bound
    // and the frame is drawn as it always was.
    // Compare complete rows rather than asset identities. This includes
    // animated material edits, reordered instances, emitters and ground pages.
    bool upload_surface_records(std::string* error) {
        const std::span<const EffectsRow> rows=effectsScene_.frame();
        if (!effectsFrame_ || rows.size()!=uploadedSurfaces_.size() || rows.size()<256) {
            uploadedSurfaces_.clear();
            if (!effects_buffer(effectsFrame_,effectsFrameBytes_,rows,"player surface records",error)) return false;
            if (rows.size()>=256) uploadedSurfaces_.assign(rows.begin(),rows.end());
            return true;
        }
        constexpr std::size_t block=64;
        const auto changed=[&](std::size_t i) {
            return std::memcmp(rows.data()+i,uploadedSurfaces_.data()+i,
                std::min(block,rows.size()-i)*sizeof(EffectsRow))!=0;
        };
        // Bound the number of transfer commands for highly dynamic scenes.
        unsigned runs=0;
        for (std::size_t i=0;i<rows.size();) {
            if (!changed(i)) { i+=block; continue; }
            const std::size_t first=i;
            if (++runs==8) i=rows.size();
            else do { i+=block; } while (i<rows.size() && changed(i));
            const auto data=rows.subspan(first,std::min(i,rows.size())-first);
            if (!device_->write_buffer(effectsFrame_,first*sizeof(EffectsRow),std::as_bytes(data),error)) {
                uploadedSurfaces_.clear();
                return false;
            }
            std::copy(data.begin(),data.end(),uploadedSurfaces_.begin()+first);
        }
        return true;
    }

    bool update_surface_records(const PlayerRenderView& view, const RenderEnvironment& environment, const CameraFrame& camera, std::string* error) {
        surfaceRecords_ = view.structuralFilm.has_value() || view.ground || !view.decals.empty() || !view.surfaceMarks.empty();
        surfaceRecords_ = surfaceRecords_ || traced_.on;
        // Authored emitters are shaded from the surface-record frame in fast raster
        // mode, so their presence alone must build it (see live_ibl_material_ps).
        surfaceRecords_ = surfaceRecords_ || !(traced_.on ? traced_.environment.lights : environment.lights).empty();
        for (const EffectsInstance& in : sceneInstances_) {
            if (surfaceRecords_) break;
            for (const PolygonSubmesh& s : in.asset->submeshes) surfaceRecords_ = surfaceRecords_ || material_needs_surface_record(in.asset->materials[s.materialIndex]);
        }
        surfaceRecords_ = surfaceRecords_ && !sceneInstances_.empty();
        if (!surfaceRecords_) return true;
        EffectsSceneOptions options;
        options.cameraPosition = camera.position;
        options.footprintPerMeter = 2.0F * std::tan(std::clamp(view.camera.verticalFieldOfViewRadians, 1.0e-3F, 3.1F) * 0.5F) / static_cast<float>(height_);
        const char* hybrid = std::getenv("DVE_PATH_HYBRID");
        hybridPaths_ = hybrid && std::strcmp(hybrid, "1") == 0;
        options.hybrid = hybridPaths_;
        options.lampTree = (transport_env_flags().value_or(0U) & 4U) != 0U;
        const char* meshlets = std::getenv("DVE_MESHLETS");
        options.meshlets = meshlets && (!std::strcmp(meshlets,"1") || !std::strcmp(meshlets,"dx"));
        options.rays = traced_.on; options.caustics = traced_.caustics; options.causticResolution = options_.causticResolution;
        if (!effectsScene_.build(view, traced_.on ? traced_.environment : environment, sceneInstances_, options, error)) return false;
        for (std::size_t i = 0; i < draws_.size(); ++i) draws_[i].firstSurfaceRecord = effectsScene_.first_surface(i);
        device_->before_reuse();
        if (!upload_surface_records(error)) return false;
        if (effectsBulkRevision_ != effectsScene_.bulk_revision()) {
            const std::span<const EffectsRow> rows = effectsScene_.bulk();
            const std::size_t first = effectsScene_.bulk_first_new();
            if (first > 0U && effectsBulk_ && rows.size_bytes() <= effectsBulkBytes_ && effectsBulkRevision_ + 1U == effectsScene_.bulk_revision()) {
                for (const auto& [from, count] : effectsScene_.bulk_changed()) if (!device_->write_buffer(effectsBulk_, from * sizeof(EffectsRow), std::as_bytes(rows.subspan(from, count)), error)) return false;
                if (first < rows.size() && !device_->write_buffer(effectsBulk_, first * sizeof(EffectsRow), std::as_bytes(rows.subspan(first)), error)) return false;
            } else if (!effects_buffer(effectsBulk_, effectsBulkBytes_, rows, "player surface pictures", error)) return false;
            effectsBulkRevision_ = effectsScene_.bulk_revision();
        }
        return true;
    }

    // Marches the smoke/fire volume into rtpTexture_, stopping at the scene depth.
    bool record_rtp_volume(const rtp::RtpVolumeView& volume, const RenderEnvironment& environment,
                           const CameraFrame& camera, std::string* error) {
        if (shader_blobs::player_rtp_volume_ps().empty()) return true;
        if (!ensure_rtp_target(error)) return false;
        if (!rtpPipeline_) {
            rhi::BindGroupLayoutDesc layout;
            layout.debugName = "player RTP volume layout";
            layout.bindings = {{0U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                               {1U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Fragment},
                               {2U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
                               {3U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment}};
            rtpLayout_ = device_->create_bind_group_layout(layout, error);
            if (!rtpLayout_) return false;
            rhi::GraphicsPipelineDesc desc;
            desc.debugName = "player RTP volume";
            desc.vertexBytecode = copy_bytes(shader_blobs::player_present_vs());
            desc.fragmentBytecode = copy_bytes(shader_blobs::player_rtp_volume_ps());
            desc.bindGroupLayouts = {rtpLayout_};
            desc.colorFormat = rhi::TextureFormat::RGBA16Float;
            desc.depthFormat = std::nullopt;
            desc.cullMode = rhi::CullMode::Disabled;
            desc.depthTest = false;
            desc.depthWrite = false;
            rtpPipeline_ = device_->create_graphics_pipeline(desc, error);
            if (!rtpPipeline_) return false;
        }
        rtpFrame_ = (rtpFrame_ + 1U) % kRtpFrames;
        RtpFrame& frame = rtpFrames_[rtpFrame_];
        RtpVolumeConstants constants = make_rtp_volume_constants(volume, environment);
        constants.inverseViewProjection = invert(camera.viewProjection);
        constants.cameraPosition[0] = camera.position.x;
        constants.cameraPosition[1] = camera.position.y;
        constants.cameraPosition[2] = camera.position.z;
        const bool movie=volume.quality==rtp::LabQuality::Movie;
        const bool realtime=volume.quality==rtp::LabQuality::Realtime;
        // The smoke albedo alpha lane is reserved for the sampling profile.
        constants.smokeAlbedo[3]=movie?2.F:realtime?1.F:0.F;
        if(movie) constants.cameraPosition[3]=256.F;
        if(realtime) constants.cameraPosition[3]=80.F;
        constants.cloudShade=weather_.shade;
        constants.cloudField=weather_.field;
        const bool tiled=!volume.particles.empty();
        const auto& photons=volume.photons;
        const bool resident=volume.resident!=nullptr;
        const bool active=photons.mode==3 || (photons.mode!=0 && (resident||!photons.tree.empty()));
        // Receiver-space history is independent of camera coordinates. Leave
        // glass shadows and the four-sample Movie reference unjittered.
        const bool adaptive=realtime && labSetting("DVE_LAB_ADAPTIVE",true);
        const bool reference=active && realtime && labSetting("DVE_LAB_PHOTON_REFERENCE",false);
        const bool temporal=active && realtime && photons.mode!=1 && !reference &&
                            labSetting("DVE_LAB_TEMPORAL",true);
        const bool beams=adaptive && active && photons.fog!=0;
        const bool paired=temporal && labSetting("DVE_LAB_PAIRED",true);
        if(temporal) {
            const double time=resident?volume.resident->seconds:0.;
            const bool valid=receiver_.length && receiver_.frame+1==frameIndex_ &&
                receiver_.mode==photons.mode && receiver_.index==photons.index &&
                receiver_.bounces==photons.bounces && std::abs(photons.angle-receiver_.angle)<.1F &&
                time>=receiver_.seconds && time-receiver_.seconds<=.1;
            const unsigned phase=valid ? ((receiver_.phase+1)&3U) : 0;
            receiver_={frameIndex_,photons.mode,photons.bounces,valid?std::min(paired?2U:4U,receiver_.length+1U):1U,
                       phase,photons.index,photons.angle,time};
        } else receiver_={};
        constants.integration={unsigned(adaptive && resident),receiver_.length,reference?4U:receiver_.phase+(paired?8U:0U),unsigned(beams)};
        if(env_is_one("DVE_RENDER_AUDIT") && (frameIndex_==1 || receiver_.length==1))
            std::fprintf(stderr,"Foundry adaptive=%d temporal=%d reference=%d history=%u frame=%llu\n",
                int(adaptive),int(temporal),int(reference),receiver_.length,static_cast<unsigned long long>(frameIndex_));
        if(active && !photonMap_) {
            using B=rhi::BindingType;
            constexpr auto cs=rhi::ShaderStage::Compute;
            rhi::BindGroupLayoutDesc layout;
            layout.bindings={{1,B::UniformBuffer,cs},{2,B::StorageBufferReadOnly,cs},{3,B::StorageBufferReadWrite,cs}};
            photonLayout_=device_->create_bind_group_layout(layout,error);
            if(!photonLayout_) return false;
            rhi::ComputePipelineDesc pd;
            pd.threadsX=64; pd.threadsY=pd.threadsZ=1;
            pd.bindGroupLayouts={photonLayout_};
            pd.bytecode=copy_bytes(shader_blobs::player_photon_clear_cs());
            pd.debugName="Caustic grid clear";
            photonClear_=device_->create_compute_pipeline(pd,error);
            if(!photonClear_) return false;
            pd.bytecode=copy_bytes(shader_blobs::player_photon_trace_cs());
            pd.debugName="Caustic paths";
            photonTrace_=device_->create_compute_pipeline(pd,error);
            if(!photonTrace_) return false;
            pd.bytecode=copy_bytes(shader_blobs::player_photon_resolve_cs());
            pd.debugName="Caustic receiver history and beam occupancy";
            photonResolve_=device_->create_compute_pipeline(pd,error);
            if(!photonResolve_) return false;
            photonMap_=device_->create_buffer({photonWords*4U,rhi::BufferUsage::Storage,rhi::MemoryDomain::DeviceLocal,
                "Caustic flux, beams and shadow depth",ResourceState::ShaderRead},error);
            if(!photonMap_) return false;
        }
        const bool upload=!resident && (frame.deviceCells || active || frame.usesPhotons || tiled || frame.revision!=volume.revision || !volume.revision || !frame.cells);
        if(upload) {
            pack_rtp_volume_cells(volume,rtpWords_);
            append_rtp_particles(volume,camera.viewProjection,width_,height_,constants,rtpWords_);
            if(active) {
                const auto root=static_cast<unsigned>(rtpWords_.size());
                rtpWords_.insert(rtpWords_.end(),photons.tree.begin(),photons.tree.end());
                constants.photons={photons.mode,root,static_cast<unsigned>(rtpWords_.size()),photons.bounces};
                constants.optics={photons.index,photons.fog,std::sin(photons.angle),std::cos(photons.angle)};
            }
        }
        const std::size_t bytes=resident ? resident_.prepare(volume,width_,height_,constants,active) :
            upload ? rtpWords_.size()*sizeof(std::uint32_t) : frame.cellBytes;
        if (!frame.constants) {
            frame.constants = device_->create_buffer({sizeof(RtpVolumeConstants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
                                                      "player RTP volume constants", ResourceState::ShaderRead}, error);
            if (!frame.constants) return false;
        }
        if(frame.usesPhotons!=active || frame.deviceCells!=resident || frame.cellBytes<bytes) {
            device_->before_reuse();
            std::string ignored;
            if(frame.photonGroup) { (void)device_->destroy_bind_group(frame.photonGroup,&ignored); frame.photonGroup={}; }
            if(frame.group) { (void)device_->destroy_bind_group(frame.group,&ignored); frame.group={}; }
            frame.usesPhotons=active;
        }
        if (frame.cellBytes < bytes || frame.deviceCells!=resident) {
            frame.deviceCells=resident;
            std::string ignored;
            if (frame.cells) (void)device_->destroy_buffer(frame.cells, &ignored);
            frame.cellBytes = 0U;
            const auto capacity=resident ? bytes+65536 : tiled ? bytes+bytes/2 : bytes;
            frame.cells = device_->create_buffer({capacity, rhi::BufferUsage::Storage, resident?rhi::MemoryDomain::DeviceLocal:rhi::MemoryDomain::Upload,
                                                  "player RTP volume cells", ResourceState::ShaderRead}, error);
            if (!frame.cells) return false;
            frame.cellBytes = capacity;
            frame.revision = 0U;
        }
        if (!frame.group) {
            rhi::BindGroupDesc group;
            group.layout = rtpLayout_;
            group.debugName = "player RTP volume group";
            group.entries = {{0U, {}, depthView_, 0U, 0U, depthSampler_},
                             {1U, frame.constants, {}, 0U, sizeof(RtpVolumeConstants), {}},
                             {2U, frame.cells, {}, 0U, frame.cellBytes, {}},
                             {3U, active ? photonMap_ : frame.cells, {}, 0U, active ? photonWords*4U : 4U, {}}};
            frame.group = device_->create_bind_group(group, error);
            if (!frame.group) return false;
        }
        if(active && !frame.photonGroup) {
            rhi::BindGroupDesc group;
            group.layout=photonLayout_;
            group.entries={{1U,frame.constants,{},0U,sizeof(RtpVolumeConstants),{}},
                           {2U,frame.cells,{},0U,frame.cellBytes,{}},{3U,photonMap_,{},0U,photonWords*4U,{}}};
            frame.photonGroup=device_->create_bind_group(group,error);
            if(!frame.photonGroup) return false;
        }
        if (upload) {
            if (!device_->write_buffer(frame.cells,0U,std::as_bytes(std::span(rtpWords_)),error)) return false;
            frame.revision=tiled ? 0U : volume.revision;
        }
        if (frameIndex_==1 && env_is_one("DVE_RENDER_AUDIT"))
            std::fprintf(stderr,"rtp lamps=%u particles=%u grid=%ux%ux%u cloudShade=%.3f\n",
                constants.gridLights[3],constants.tiles[3]&0x7fffffffU,volume.gridX,volume.gridY,volume.gridZ,constants.cloudShade[3]);
        if (!device_->write_buffer(frame.constants, 0U, std::as_bytes(std::span(&constants, 1U)), error)) return false;

        const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player RTP volume", error);
        if (!commands) return false;
        const bool timing=gpu_timestamps_enabled() && ensure_gpu_timestamps(error);
        if(timing && !device_->write_timestamp(commands,gpuTimestamps_,32U,error)) return false;
        if(resident) {
            if(!resident_.record(*device_,commands,rtpFrame_,frame.cells,frame.cellBytes,volume,
                                 constants,camera.viewProjection,width_,height_,error))return false;
            if(frameIndex_==1 && env_is_one("DVE_RENDER_AUDIT"))
                std::fprintf(stderr,"Foundry resident gas=%d motion=%d liquid=%d simulation_readback_bytes=0\n",
                    volume.resident->gas,volume.resident->motion,volume.resident->liquid);
        }
        if(timing && !device_->write_timestamp(commands,gpuTimestamps_,33U,error)) return false;
        if(active) {
            constexpr auto read=ResourceState::ShaderRead,write=ResourceState::ShaderWrite;
            if(!device_->transition_buffer(commands,photonMap_,read,write,error) ||
               !device_->bind_compute_bind_group(commands,0,frame.photonGroup,error) ||
               !device_->dispatch(commands,photonClear_,photonScratch/64,1,1,error) ||
               !device_->transition_buffer(commands,photonMap_,write,write,error) ||
               !device_->dispatch(commands,photonTrace_,photonCount/64,(movie||reference)?4U:(paired?2U:1U),1,error)) return false;
            if(temporal || beams) {
                if(!device_->transition_buffer(commands,photonMap_,write,write,error) ||
                   !device_->dispatch(commands,photonResolve_,temporal?512*512/64:112*72*96/(64*64),1,1,error))return false;
            }
            if(!device_->transition_buffer(commands,photonMap_,write,read,error))return false;
        }
        if(timing && !device_->write_timestamp(commands,gpuTimestamps_,34U,error)) return false;
        rhi::RenderPassDesc pass;
        pass.debugName = "player RTP volume";
        pass.colors.push_back({rtpTexture_, true, 0.0F, 0.0F, 0.0F, 1.0F});
        if (!device_->transition_texture(commands, depth_, ResourceState::DepthWrite, ResourceState::ShaderRead, error) ||
            !device_->transition_texture(commands, rtpTexture_, ResourceState::ShaderRead, ResourceState::RenderTarget, error) ||
            !device_->begin_render_pass(commands, pass, error) ||
            !device_->bind_graphics_pipeline(commands, rtpPipeline_, error) ||
            !device_->bind_graphics_bind_group(commands, 0U, frame.group, error) ||
            !device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) ||
            !device_->set_scissor(commands, {0, 0, width_, height_}, error) ||
            !device_->bind_index_buffer(commands, triangleIndices_, 0U, rhi::IndexFormat::Uint32, error) ||
            !device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) ||
            !device_->end_render_pass(commands, error) ||
            !device_->transition_texture(commands, rtpTexture_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) ||
            !device_->transition_texture(commands, depth_, ResourceState::ShaderRead, ResourceState::DepthWrite, error)) return false;
        if(timing && !device_->write_timestamp(commands,gpuTimestamps_,35U,error)) return false;
        if (!device_->submit(commands, error)) return false;
        rtpActive_ = true;
        return true;
    }

    struct SplitSurfaceSample { std::array<float,4> position, normal; };
    struct SplitTraceInput { std::array<float,4> origin, direction, unused; };
    struct SplitTraceOutput { std::array<float,4> hit, sky; };

    rhi::BufferHandle split_cached_buffer(std::size_t bytes, const std::string& name, rhi::MemoryDomain domain, std::string* error) {
        bytes = std::max<std::size_t>(bytes, 16U);
        // Key by name AND domain: the same debug name is pooled as both
        // Upload (probe readback) and DeviceLocal (pipeline) buffers.
        const std::string key = name + " [" + std::to_string(static_cast<int>(domain)) + "]";
        auto it = splitBufferCache_.find(key);
        if (it != splitBufferCache_.end() && it->second.bytes >= bytes) return it->second.buffer;
        if (it != splitBufferCache_.end()) {
            device_->before_reuse();
            std::string ignored;
            (void)device_->destroy_buffer(it->second.buffer, &ignored);
            splitBufferCache_.erase(it);
        }
        const auto b = device_->create_buffer(
            {bytes, rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination,
             domain, name.c_str(), ResourceState::ShaderRead},
            error);
        if (b) splitBufferCache_.emplace(key, SplitCachedBuffer{b, bytes});
        return b;
    }

    // Correctness-first prototype. The per-frame readbacks are deliberately gated
    // behind an environment variable; GPU buffers are pooled via splitBufferCache_.
    bool debug_split_pipeline(std::span<const SplitSurfaceSample> surfaces,
                              const std::vector<std::uint32_t>& keys,
                              const std::vector<std::uint32_t>& assignments,
                              const RenderEnvironment& environment,std::string* error) {
        const auto experimentStart=Clock::now();
        auto splitStamp=experimentStart;const bool profile=std::getenv("DVE_SPLIT_RC_PROFILE")!=nullptr;
        const bool wantGpuTs=(gpu_timestamps_enabled() || profile) && ensure_gpu_timestamps(error);
        const auto mark=[&](const char* label, double gpuMs = -1.0){
            if(profile){
                if(gpuMs>=0.0)std::fprintf(stderr,"[split RC profile] %s %.2f ms (gpu %.3f ms)\n",label,milliseconds_since(splitStamp),gpuMs);
                else std::fprintf(stderr,"[split RC profile] %s %.2f ms\n",label,milliseconds_since(splitStamp));
                splitStamp=Clock::now();
            }
        };
        struct V {float x,y,z,w;};struct Query {std::uint32_t slot,dir;};
        struct Gather {std::array<std::uint32_t,4> probe;V normal;};
        struct PrepareSurface {V origin;std::array<std::uint32_t,4> slots;std::array<std::uint32_t,4> sampleInfo;};
        struct Stage {rhi::BindGroupLayoutHandle layout; rhi::BindGroupHandle group; rhi::ComputePipelineHandle pipeline;};
        std::vector<Stage> stages;
        const auto clean=[&](){device_->before_reuse();std::string ignored;for(auto s:stages)if(s.group)(void)device_->destroy_bind_group(s.group,&ignored);};
        const auto fail=[&](){clean();return false;};
        const auto cachedBuffer=[&](std::size_t bytes,const std::string& name,rhi::MemoryDomain domain){
            return split_cached_buffer(bytes,name,domain,error);};
        const auto make=[&](std::size_t bytes,const std::string& name){return cachedBuffer(bytes,name,rhi::MemoryDomain::Upload);};
        const auto makeLocal=[&](std::size_t bytes,const std::string& name){return cachedBuffer(bytes,name,rhi::MemoryDomain::DeviceLocal);};
        const auto put=[&](rhi::BufferHandle b,auto& data){return device_->write_buffer(b,0U,std::as_bytes(std::span(data)),error);};
        const auto keyCount=static_cast<std::uint32_t>(keys.size());std::vector<std::uint32_t> offsets(keys.size(),0xffffffffU);std::uint32_t bins=0;
        std::vector<std::uint32_t> probeCounts(keys.size());
        for(const auto slot:assignments){if(slot>=probeCounts.size()){set_error(error,"split RC invalid probe assignment");return false;}++probeCounts[slot];}
        for(std::size_t i=0;i<keys.size();++i)if(keys[i]){const auto level=((keys[i]-1U)>>24U)&3U;const auto n=32U<<(2U*level);if(bins>1048576U-n){set_error(error,"split RC experiment exceeds one million directional bins");return false;}offsets[i]=bins;bins+=n;}
        if(!bins)return true;
        std::array<std::vector<Query>,4> levelQueries;
        std::array<std::size_t,4> queryCounts{};
        for(const auto key:keys)if(key){const auto level=((key-1U)>>24U)&3U;queryCounts[level]+=32U<<(2U*level);}
        for(unsigned level=0;level<4;++level)levelQueries[level].reserve(queryCounts[level]);
        for(std::uint32_t slot=0;slot<keyCount;++slot)if(keys[slot]){
            const auto level=((keys[slot]-1U)>>24U)&3U;
            const auto count=32U<<(2U*level);
            for(std::uint32_t dir=0;dir<count;++dir)levelQueries[level].push_back({slot,dir});
        }
        std::array<V,32> directions{};constexpr double pi=3.14159265358979323846;
        for(unsigned j=0;j<32;++j){const double u=(double(j%8)+.5)/8,v=(double(j/8)+.5)/4,y=1-2*v,r=std::sqrt(1-y*y);directions[j]={float(r*std::cos(2*pi*u)),float(y),float(r*std::sin(2*pi*u)),1};}
        mark("build probe queries");
        std::vector<Gather> gather(surfaces.size());std::vector<PrepareSurface> prepareSurfaces;
        prepareSurfaces.reserve(assignments.size()/4U);
        const float lift=std::max(std::max(1e-3F,environment.shadowBiasMeters),1.1F*grid_.cell_meters());
        const float distance=std::max(environment.globalIlluminationMaxDistanceMeters,.1F),cutoff=std::max(distance/64.0F,1e-3F);
        std::size_t rank=0;for(std::size_t i=0;i<surfaces.size();++i){const auto& s=surfaces[i];gather[i]={{0xffffffffU,0,0,0},{0,0,0,0}};
            if(s.position[3]<.5F||s.normal[3]<.5F)continue;
            if(rank*4U+3U>=assignments.size()){set_error(error,"split RC candidate mapping mismatch");return false;}
            gather[i]={{assignments[rank*4U],0,0,0},{s.normal[0],s.normal[1],s.normal[2],0}};
            prepareSurfaces.push_back({{s.position[0]+s.normal[0]*lift,s.position[1]+s.normal[1]*lift,s.position[2]+s.normal[2]*lift,cutoff},
                {assignments[rank*4U],assignments[rank*4U+1U],assignments[rank*4U+2U],assignments[rank*4U+3U]},
                {static_cast<std::uint32_t>(i),0,0,0}});
            ++rank;
        }
        const std::size_t rayCount=prepareSurfaces.size()*directions.size(),intervalCount=rayCount*4U;
        stats_.tracedRays=rayCount;  // diagnostic: zero on a valid static-frame cache hit
        if(!rayCount)return true;
        mark("build surface inputs");
        const std::size_t sumWords=static_cast<std::size_t>(bins)*6U;std::array<std::uint32_t,3> diag{};std::array<std::uint32_t,4> config{keyCount,bins,0,0};
        auto kb=make(keys.size()*4U,"split RC keys"),ob=make(keys.size()*4U,"split RC offsets"),pb=make(keys.size()*4U,"split RC probe sample counts");
        std::array<rhi::BufferHandle,4> queryBuffers{};
        for(unsigned level=0;level<4;++level)if(!levelQueries[level].empty())queryBuffers[level]=make(levelQueries[level].size()*sizeof(Query),"split RC level queries "+std::to_string(level));
        auto rb=makeLocal(rayCount*sizeof(SplitTraceInput),"split RC rays"),tb=makeLocal(rayCount*sizeof(SplitTraceOutput),"split RC traced"),ib=makeLocal(intervalCount*sizeof(V),"split RC intervals");
        auto sb=makeLocal(intervalCount*4U,"split RC slots"),dib=makeLocal(intervalCount*4U,"split RC directions"),cfg=make(16,"split RC config"),sum=makeLocal(sumWords*4U,"split RC sums"),ad=make(12,"split RC diagnostics");
        auto resolved=makeLocal(static_cast<std::size_t>(bins)*sizeof(V),"split RC resolved"),valid=makeLocal(static_cast<std::size_t>(bins)*4U,"split RC valid"),a=makeLocal(static_cast<std::size_t>(bins)*sizeof(V),"split RC merged A"),b=makeLocal(static_cast<std::size_t>(bins)*sizeof(V),"split RC merged B"),values=makeLocal(static_cast<std::size_t>(bins)*sizeof(V),"split RC merged values");
        auto db=make(sizeof(directions),"split RC base directions"),gq=make(gather.size()*sizeof(Gather),"split RC gather queries"),go=makeLocal(gather.size()*sizeof(V),"split RC gather output"),upSettings=make(sizeof(V),"split RC upsample settings"),ps=make(prepareSurfaces.size()*sizeof(PrepareSurface),"split RC compact surface inputs"),pc=make(sizeof(V),"split RC prepare config");
        if(!kb||!ob||!pb||!rb||!tb||!ib||!sb||!dib||!cfg||!sum||!ad||!resolved||!valid||!a||!b||!values||!db||!gq||!go||!upSettings||!ps||!pc)return fail();
        mark("allocate buffers");
        if(!put(kb,keys)||!put(ob,offsets)||!put(pb,probeCounts)||!put(cfg,config)||!put(ad,diag)||!put(db,directions)||!put(gq,gather))return fail();
        for(unsigned level=0;level<4;++level)if(!levelQueries[level].empty()&&(!queryBuffers[level]||!put(queryBuffers[level],levelQueries[level])))return fail();
        std::array<V,1> upParams{{{std::max(.05F,4.0F*grid_.cell_meters()),0,0,0}}},prepareConfig{{{distance,0,0,0}}};if(!put(upSettings,upParams)||!put(ps,prepareSurfaces)||!put(pc,prepareConfig))return fail();
        mark("upload buffers");
        const auto stage=[&](std::span<const std::byte> shader,std::initializer_list<rhi::BindingType> types,std::vector<rhi::BindGroupEntry> entries)->Stage{
            if(shader.empty()){set_error(error,"missing split RC shader");return {};}
            auto it=splitStageCache_.find(shader.data());
            if(it==splitStageCache_.end()){
                rhi::BindGroupLayoutDesc ld;unsigned binding=0;for(auto type:types)ld.bindings.push_back({binding++,type,rhi::ShaderStage::Compute});auto layout=device_->create_bind_group_layout(ld,error);if(!layout)return {};
                rhi::ComputePipelineDesc pd;pd.bytecode=copy_bytes(shader);pd.bindGroupLayouts={layout};auto pipeline=device_->create_compute_pipeline(pd,error);
                if(!pipeline){std::string ignored;(void)device_->destroy_bind_group_layout(layout,&ignored);return {};}
                it=splitStageCache_.emplace(shader.data(),SplitCachedStage{layout,pipeline}).first;
            }
            rhi::BindGroupDesc gd;gd.layout=it->second.layout;gd.entries=std::move(entries);auto group=device_->create_bind_group(gd,error);if(!group)return {};
            stages.push_back({it->second.layout,group,it->second.pipeline});return stages.back();};
        const auto R=rhi::BindingType::StorageBufferReadOnly,W=rhi::BindingType::StorageBufferReadWrite;
        auto prepare=stage(shader_blobs::player_split_rc_prepare_cs(),{R,R,R,W,W,W},{{0,ps,{},0,prepareSurfaces.size()*sizeof(PrepareSurface),{}},{1,db,{},0,sizeof(directions),{}},{2,pc,{},0,sizeof(V),{}},{3,rb,{},0,rayCount*sizeof(SplitTraceInput),{}},{4,sb,{},0,intervalCount*4U,{}},{5,dib,{},0,intervalCount*4U,{}}});
        auto clear=stage(shader_blobs::player_split_rc_clear_cs(),{W,W,W},{{0,sum,{},0,sumWords*4U,{}},{1,a,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}},{2,b,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}}});
        auto split=stage(shader_blobs::split_rc_intervals_cs(),{R,W},{{0,tb,{},0,rayCount*sizeof(SplitTraceOutput),{}},{1,ib,{},0,intervalCount*sizeof(V),{}}});
        auto accum=stage(shader_blobs::split_rc_accumulate_cs(),{R,R,R,R,W,W,R,R},{{0,ib,{},0,intervalCount*sizeof(V),{}},{1,sb,{},0,intervalCount*4U,{}},{2,dib,{},0,intervalCount*4U,{}},{3,cfg,{},0,16,{}},{4,sum,{},0,sumWords*4U,{}},{5,ad,{},0,12,{}},{6,ob,{},0,keys.size()*4U,{}},{7,kb,{},0,keys.size()*4U,{}}});
        auto resolve=stage(shader_blobs::split_rc_resolve_cs(),{R,W,W},{{0,sum,{},0,sumWords*4U,{}},{1,resolved,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}},{2,valid,{},0,static_cast<std::size_t>(bins)*4U,{}}});
        const auto merge=[&](rhi::BufferHandle parent,unsigned level){const auto count=levelQueries[level].size();return stage(shader_blobs::player_split_rc_weighted_merge_cs(),{R,R,R,R,W,R,R},{{0,kb,{},0,keys.size()*4U,{}},{1,resolved,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}},{2,parent,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}},{3,queryBuffers[level],{},0,count*sizeof(Query),{}},{4,values,{},0,count*sizeof(V),{}},{5,ob,{},0,keys.size()*4U,{}},{6,pb,{},0,keys.size()*4U,{}}});};
        const auto scatter=[&](rhi::BufferHandle target,unsigned level){const auto count=levelQueries[level].size();return stage(shader_blobs::split_rc_scatter_cs(),{R,R,R,R,W},{{0,kb,{},0,keys.size()*4U,{}},{1,ob,{},0,keys.size()*4U,{}},{2,queryBuffers[level],{},0,count*sizeof(Query),{}},{3,values,{},0,count*sizeof(V),{}},{4,target,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}}});};
        std::array<Stage,4> merges{},scatters{};
        for(unsigned iteration=0;iteration<4;++iteration){const unsigned level=3U-iteration;if(levelQueries[level].empty())continue;
            merges[level]=merge(iteration%2?b:a,level);scatters[level]=scatter(iteration%2?a:b,level);
            if(!merges[level].pipeline||!scatters[level].pipeline)return fail();}
        auto g=stage(shader_blobs::split_rc_diffuse_gather_cs(),{R,R,R,R,R,W},{{0,kb,{},0,keys.size()*4U,{}},{1,ob,{},0,keys.size()*4U,{}},{2,a,{},0,static_cast<std::size_t>(bins)*sizeof(V),{}},{3,db,{},0,sizeof(directions),{}},{4,gq,{},0,gather.size()*sizeof(Gather),{}},{5,go,{},0,gather.size()*sizeof(V),{}}});
        if(!prepare.pipeline||!clear.pipeline||!split.pipeline||!accum.pipeline||!resolve.pipeline||!g.pipeline)return fail();
        const auto run=[&](Stage st,std::uint32_t groups,double* outGpuMs=nullptr){
            const auto cmd=device_->begin_commands(rhi::QueueKind::Compute,"split RC experiment",error);
            if(!cmd)return false;
            if(wantGpuTs && !device_->write_timestamp(cmd,gpuTimestamps_,0U,error))return false;
            if(!device_->bind_compute_bind_group(cmd,0U,st.group,error)||!device_->dispatch(cmd,st.pipeline,groups,1U,1U,error))return false;
            if(wantGpuTs && !device_->write_timestamp(cmd,gpuTimestamps_,1U,error))return false;
            const auto fence=device_->submit(cmd,error);
            if(!fence||!device_->wait(fence, error))return false;
            if(wantGpuTs){
                double ms=0.0;
                if(!resolve_timestamp_pair(0U,1U,ms,error))return false;
                if(outGpuMs)*outGpuMs+=ms;
            }
            return true;
        };
        mark("create stages");
        double gpuPrepareMs=0.0,gpuClearMs=0.0,gpuTraceMs=0.0,gpuSplitMs=0.0,gpuAccumMs=0.0,gpuResolveMs=0.0,gpuMergeMs=0.0,gpuGatherMs=0.0,gpuUpsampleMs=0.0;
        if(!run(prepare,static_cast<std::uint32_t>((rayCount+63U)/64U),&gpuPrepareMs))return fail();
        mark("prepare GPU rays", wantGpuTs ? gpuPrepareMs : -1.0);
        if(!run(clear,(bins+63U)/64U,&gpuClearMs))return fail();
        mark("clear GPU buffers", wantGpuTs ? gpuClearMs : -1.0);
        rhi::BindGroupDesc traceGd;traceGd.layout=splitTraceLayout_;traceGd.entries={{0,rb,{},0,rayCount*sizeof(SplitTraceInput),{}},{1,tb,{},0,rayCount*sizeof(SplitTraceOutput),{}}};auto traceGroup=device_->create_bind_group(traceGd,error);if(!traceGroup)return fail();
        bool traceOk=false;{const auto cmd=device_->begin_commands(rhi::QueueKind::Graphics,"split RC player rays",error);
            if(cmd&&device_->transition_texture(cmd,depth_,ResourceState::DepthWrite,ResourceState::ShaderRead,error)&&
               (!wantGpuTs||device_->write_timestamp(cmd,gpuTimestamps_,0U,error))&&
               device_->bind_compute_bind_group(cmd,0U,aoGroup_,error)&&device_->bind_compute_bind_group(cmd,1U,traceGroup,error)&&
               device_->dispatch(cmd,splitTracePipeline_,static_cast<std::uint32_t>((rayCount+63U)/64U),1U,1U,error)&&
               (!wantGpuTs||device_->write_timestamp(cmd,gpuTimestamps_,1U,error))&&
               device_->transition_texture(cmd,depth_,ResourceState::ShaderRead,ResourceState::DepthWrite,error)){
                const auto fence=device_->submit(cmd,error);
                traceOk=fence&&device_->wait(fence, error)&&(!wantGpuTs||resolve_timestamp_pair(0U,1U,gpuTraceMs,error));
            }}
        {std::string ignored;(void)device_->destroy_bind_group(traceGroup,&ignored);}if(!traceOk)return fail();
        mark("trace", wantGpuTs ? gpuTraceMs : -1.0);
        if(!run(split,static_cast<std::uint32_t>((rayCount+63U)/64U),&gpuSplitMs))return fail();mark("interval split", wantGpuTs ? gpuSplitMs : -1.0);
        if(!run(accum,static_cast<std::uint32_t>((intervalCount+63U)/64U),&gpuAccumMs))return fail();mark("accumulate", wantGpuTs ? gpuAccumMs : -1.0);
        if(!run(resolve,(bins+63U)/64U,&gpuResolveMs))return fail();mark("resolve", wantGpuTs ? gpuResolveMs : -1.0);
        if(!device_->read_buffer(ad,0U,std::as_writable_bytes(std::span(diag)),error))return fail();if(diag[0]||diag[1]||diag[2]){set_error(error,"split RC experiment rejected or overflowed interval samples");return fail();}
        for(unsigned iteration=0;iteration<4;++iteration){const unsigned level=3U-iteration;const auto count=levelQueries[level].size();if(count&&(!run(merges[level],static_cast<std::uint32_t>((count+63U)/64U),&gpuMergeMs)||!run(scatters[level],static_cast<std::uint32_t>((count+63U)/64U),&gpuMergeMs)))return fail();}
        mark("merge", wantGpuTs ? gpuMergeMs : -1.0);
        if(!run(g,static_cast<std::uint32_t>((gather.size()+63U)/64U),&gpuGatherMs))return fail();
        if(!ensure_gi_target(error))return fail();
        // Full-resolution receiver reconstruction needs the current depth and the
        // existing screen-space camera constants, not the coarse tile's normal.
        auto upsample=stage(shader_blobs::player_split_rc_upsample_cs(),
            {rhi::BindingType::SampledTexture,rhi::BindingType::UniformBuffer,R,R,R,rhi::BindingType::StorageTexture},
            {{0,{},depthView_,0,0,depthSampler_},{1,aoConstants_,{},0,512U,{}},
             {2,splitSurfaceBuffer_,{},0,surfaces.size()*sizeof(SplitSurfaceSample),{}},
             {3,go,{},0,gather.size()*sizeof(V),{}},{4,upSettings,{},0,sizeof(V),{}},
             {5,{},giView_,0,0,{}}});
        if(!upsample.pipeline)return fail();
        const auto cmd=device_->begin_commands(rhi::QueueKind::Graphics,"split RC upsample",error);
        if(!cmd||!device_->transition_texture(cmd,depth_,ResourceState::DepthWrite,ResourceState::ShaderRead,error)||
           !device_->transition_texture(cmd,giTexture_,ResourceState::ShaderRead,ResourceState::ShaderWrite,error)||
           (wantGpuTs && !device_->write_timestamp(cmd,gpuTimestamps_,0U,error))||
           !device_->bind_compute_bind_group(cmd,0U,upsample.group,error)||
           !device_->dispatch(cmd,upsample.pipeline,(width_+7U)/8U,(height_+7U)/8U,1U,error)||
           (wantGpuTs && !device_->write_timestamp(cmd,gpuTimestamps_,1U,error))||
           !device_->transition_texture(cmd,giTexture_,ResourceState::ShaderWrite,ResourceState::ShaderRead,error)||
           !device_->transition_texture(cmd,depth_,ResourceState::ShaderRead,ResourceState::DepthWrite,error))return fail();
        const auto upFence=device_->submit(cmd,error);if(!upFence||!device_->wait(upFence, error))return fail();
        if(wantGpuTs && !resolve_timestamp_pair(0U,1U,gpuUpsampleMs,error))return fail();
        mark("GPU gather and upsample", wantGpuTs ? (gpuGatherMs + gpuUpsampleMs) : -1.0);
        if(wantGpuTs){
            stats_.gpu.valid=true;
            stats_.gpu.splitRcPrepareMs=gpuPrepareMs+gpuClearMs;
            stats_.gpu.splitRcTraceMs=gpuTraceMs;
            stats_.gpu.splitRcAccumulateMs=gpuSplitMs+gpuAccumMs+gpuResolveMs;
            stats_.gpu.splitRcMergeMs=gpuMergeMs;
            stats_.gpu.splitRcGatherMs=gpuGatherMs;
            stats_.gpu.splitRcUpsampleMs=gpuUpsampleMs;
            stats_.gpu.splitRcTotalGpuMs=gpuPrepareMs+gpuClearMs+gpuTraceMs+gpuSplitMs+gpuAccumMs+gpuResolveMs+gpuMergeMs+gpuGatherMs+gpuUpsampleMs;
            recompute_gpu_total();
            if(profile)std::fprintf(stderr,"[split RC profile] isolated GPU upsample %.3f ms, total GPU stages %.3f ms\n",gpuUpsampleMs,stats_.gpu.splitRcTotalGpuMs);
        }
        if(profile)std::fprintf(stderr,"[split RC] experimental GI: %zu rays, %u bins, %.2f ms\n",rayCount,bins,milliseconds_since(experimentStart));
        clean();return true;
    }

    // Diagnostic only: build world-space probe keys from the actual player depth pass.
    bool debug_split_probes(std::span<const SplitSurfaceSample> surfaces, std::vector<std::uint32_t>& outKeys,
                            std::vector<std::uint32_t>& outAssignments, std::string* error) {
        struct ProbeSample {std::array<float,4> position;std::array<std::int32_t,4> meta;};
        static_assert(sizeof(ProbeSample)==32);
        std::vector<ProbeSample> candidates;const Float3 origin=grid_.origin();
        const float spacing=std::max(.25F,4.0F*grid_.cell_meters());
        for(const auto& s:surfaces){
            if(s.position[3]<.5F||s.normal[3]<.5F)continue;
            const float ax=std::abs(s.normal[0]),ay=std::abs(s.normal[1]),az=std::abs(s.normal[2]);
            const unsigned axis=ax>=ay&&ax>=az?0U:(ay>=az?1U:2U);
            const auto sheet=static_cast<std::int32_t>(axis*2U+(s.normal[axis]<0?1U:0U));
            for(std::int32_t level=0;level<4;++level)candidates.push_back({
                {s.position[0]-origin.x,s.position[1]-origin.y,s.position[2]-origin.z,spacing},{level,sheet,0,0}});
        }
        if(candidates.empty())return true;
        if(candidates.size()>kMaxSplitRcProbeCandidates){set_error(error,"split RC diagnostic exceeds "+std::to_string(kMaxSplitRcProbeCandidates)+" probe candidates");return false;}
        // The GPU hash pass is retained only as an explicit diagnostic.
        // Normal execution builds the identical keys and assignments on the CPU:
        // no probe-dispatch fence and no three GPU->CPU buffer readbacks.
        const char* gpuAssign=std::getenv("DVE_SPLIT_RC_GPU_ASSIGN");
        if(!gpuAssign || std::strcmp(gpuAssign,"1")!=0) {
            std::vector<SplitRcProbeCandidate> cpu;
            cpu.reserve(candidates.size());
            for(const auto& sample:candidates)
                cpu.push_back({sample.position,sample.meta});
            const bool ok=splitProbeLayoutCache_.assign(cpu,outKeys,outAssignments,error);
            if(ok && std::getenv("DVE_SPLIT_RC_PROFILE"))
                std::fprintf(stderr,"[split RC] CPU probe layout: %zu samples, %zu slots, reused=%s\n",
                    cpu.size(),outKeys.size(),splitProbeLayoutCache_.reused_last_call()?"yes":"no");
            return ok;
        }
        if(!splitProbeLayout_){
            rhi::BindGroupLayoutDesc ld;ld.bindings={{0U,rhi::BindingType::StorageBufferReadOnly,rhi::ShaderStage::Compute},
                {1U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute},
                {2U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute},
                {3U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute}};
            splitProbeLayout_=device_->create_bind_group_layout(ld,error);if(!splitProbeLayout_)return false;
            rhi::ComputePipelineDesc pd;pd.debugName="split RC world probe diagnostic";
            pd.bytecode=copy_bytes(shader_blobs::split_rc_probe_assign_cs());pd.bindGroupLayouts={splitProbeLayout_};
            splitProbePipeline_=device_->create_compute_pipeline(pd,error);if(!splitProbePipeline_)return false;
        }
        std::size_t capacity=1024U;while(capacity<candidates.size()*2U)capacity*=2U;
        std::vector<std::uint32_t> empty(capacity),keys(capacity),assignments(candidates.size());std::array<std::uint32_t,2> counters{};
        const auto inputBytes=candidates.size()*sizeof(ProbeSample),slotBytes=capacity*sizeof(std::uint32_t),resultBytes=candidates.size()*sizeof(std::uint32_t);
        const auto make=[&](std::size_t bytes,const char* name){return split_cached_buffer(bytes,name,rhi::MemoryDomain::Upload,error);};
        const auto input=make(inputBytes,"split RC candidates"),table=make(slotBytes,"split RC keys"),result=make(resultBytes,"split RC slots"),diag=make(sizeof(counters),"split RC probe diagnostics");
        rhi::BindGroupHandle group{};bool ok=input&&table&&result&&diag;
        if(ok)ok=device_->write_buffer(input,0U,std::as_bytes(std::span(candidates)),error)&&device_->write_buffer(table,0U,std::as_bytes(std::span(empty)),error)&&device_->write_buffer(diag,0U,std::as_bytes(std::span(counters)),error);
        if(ok){rhi::BindGroupDesc gd;gd.layout=splitProbeLayout_;gd.entries={{0U,input,{},0U,inputBytes,{}},{1U,table,{},0U,slotBytes,{}},{2U,result,{},0U,resultBytes,{}},{3U,diag,{},0U,sizeof(counters),{}}};group=device_->create_bind_group(gd,error);ok=static_cast<bool>(group);}
        if(ok){const auto cmd=device_->begin_commands(rhi::QueueKind::Compute,"split RC player probes",error);ok=static_cast<bool>(cmd)&&device_->bind_compute_bind_group(cmd,0U,group,error)&&device_->dispatch(cmd,splitProbePipeline_,static_cast<std::uint32_t>((candidates.size()+63U)/64U),1U,1U,error);if(ok){const auto fence=device_->submit(cmd,error);ok=static_cast<bool>(fence)&&device_->wait(fence, error);}}
        if(ok)ok=device_->read_buffer(table,0U,std::as_writable_bytes(std::span(keys)),error)&&device_->read_buffer(result,0U,std::as_writable_bytes(std::span(assignments)),error)&&device_->read_buffer(diag,0U,std::as_writable_bytes(std::span(counters)),error);
        if(ok){const auto occupied=std::count_if(keys.begin(),keys.end(),[](std::uint32_t key){return key!=0U;});
            std::array<std::size_t,4> levels{};std::size_t directionBins=0;
            for(const auto key:keys)if(key){const auto level=((key-1U)>>24U)&3U;++levels[level];directionBins+=32U<<(2U*level);}
            if(std::getenv("DVE_SPLIT_RC_PROFILE")||std::getenv("DVE_SPLIT_RC_SURFACE_DEBUG"))std::fprintf(stderr,"[split RC] player probes: %zu candidates, %zu unique, %u invalid, %u overflow; levels %zu/%zu/%zu/%zu, bins %zu\n",candidates.size(),static_cast<std::size_t>(occupied),counters[0],counters[1],levels[0],levels[1],levels[2],levels[3],directionBins);
            if(counters[0]||counters[1]){set_error(error,"split RC player probe diagnostic rejected samples");ok=false;}
            else {outKeys=std::move(keys);outAssignments=std::move(assignments);}}
        std::string ignored;if(group)(void)device_->destroy_bind_group(group,&ignored);
        return ok;
    }

    // Diagnostic only: exercise the player sky/voxel trace against camera samples.
    // It does not modify the lighting output or constitute a Split RC mode.
    bool debug_split_trace(std::span<const SplitSurfaceSample> surfaces, const RenderEnvironment& environment,
                           bool runDiagnostic, std::string* error) {
        if (!splitTraceLayout_) {
            rhi::BindGroupLayoutDesc desc;desc.bindings={{0U,rhi::BindingType::StorageBufferReadOnly,rhi::ShaderStage::Compute},
                {1U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute}};
            splitTraceLayout_=device_->create_bind_group_layout(desc,error);if(!splitTraceLayout_)return false;
            rhi::ComputePipelineDesc pipeline;pipeline.debugName="split RC player trace diagnostic";
            pipeline.bytecode=copy_bytes(shader_blobs::player_split_rc_trace_cs());
            pipeline.bindGroupLayouts={aoLayout_,splitTraceLayout_};
            splitTracePipeline_=device_->create_compute_pipeline(pipeline,error);if(!splitTracePipeline_)return false;
        }
        if(!runDiagnostic)return true;
        std::vector<SplitTraceInput> rays;const float lift=std::max(std::max(1.0e-3F,environment.shadowBiasMeters),1.1F*grid_.cell_meters());
        for(const auto& s:surfaces){
            if(s.position[3]<.5F || s.normal[3]<.5F)continue;
            const Float3 direction=unit({s.normal[0],s.normal[1],s.normal[2]},{0,1,0});
            rays.push_back({{s.position[0]+direction.x*lift,s.position[1]+direction.y*lift,s.position[2]+direction.z*lift,0.5F},
                            {direction.x,direction.y,direction.z,std::max(environment.globalIlluminationMaxDistanceMeters,0.1F)}, {}});
            if(rays.size()==256U)break;
        }
        if(rays.empty())return true;
        const auto inBytes=rays.size()*sizeof(SplitTraceInput),outBytes=rays.size()*sizeof(SplitTraceOutput);
        const auto input=split_cached_buffer(inBytes,"split RC trace rays",rhi::MemoryDomain::Upload,error);
        const auto output=split_cached_buffer(outBytes,"split RC traced rays",rhi::MemoryDomain::Upload,error);
        rhi::BindGroupHandle group{};bool ok=static_cast<bool>(input)&&static_cast<bool>(output);
        if(ok)ok=device_->write_buffer(input,0U,std::as_bytes(std::span(rays)),error);
        if(ok){rhi::BindGroupDesc gd;gd.layout=splitTraceLayout_;gd.entries={{0U,input,{},0U,inBytes,{}},{1U,output,{},0U,outBytes,{}}};group=device_->create_bind_group(gd,error);ok=static_cast<bool>(group);}
        if(ok){const auto cmd=device_->begin_commands(rhi::QueueKind::Graphics,"split RC player trace diagnostic",error);
            ok=static_cast<bool>(cmd)&&device_->transition_texture(cmd,depth_,ResourceState::DepthWrite,ResourceState::ShaderRead,error)&&
               device_->bind_compute_bind_group(cmd,0U,aoGroup_,error)&&device_->bind_compute_bind_group(cmd,1U,group,error)&&
               device_->dispatch(cmd,splitTracePipeline_,static_cast<std::uint32_t>((rays.size()+63U)/64U),1U,1U,error)&&
               device_->transition_texture(cmd,depth_,ResourceState::ShaderRead,ResourceState::DepthWrite,error);
            if(ok){const auto fence=device_->submit(cmd,error);ok=static_cast<bool>(fence)&&device_->wait(fence, error);}}
        std::vector<SplitTraceOutput> results(rays.size());if(ok)ok=device_->read_buffer(output,0U,std::as_writable_bytes(std::span(results)),error);
        if(ok){std::size_t hits=0,invalid=0;for(const auto& result:results){if(result.hit[3]>=0)++hits;
                for(unsigned channel=0;channel<3;++channel)if(!std::isfinite(result.hit[channel])||!std::isfinite(result.sky[channel]))++invalid;}
            std::fprintf(stderr,"[split RC] player trace: %zu rays, %zu voxel hits, %zu invalid channels\n",rays.size(),hits,invalid);
            if(invalid){set_error(error,"split RC diagnostic produced non-finite radiance");ok=false;}}
        std::string ignored;if(group)(void)device_->destroy_bind_group(group,&ignored);
        return ok;
    }

    bool ensure_split_surface_debug(std::string* error) {
        if (!splitSurfaceLayout_) {
            rhi::BindGroupLayoutDesc desc;
            desc.bindings = {{0U,rhi::BindingType::SampledTexture,rhi::ShaderStage::Compute},
                             {1U,rhi::BindingType::UniformBuffer,rhi::ShaderStage::Compute},
                             {9U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute}};
            splitSurfaceLayout_ = device_->create_bind_group_layout(desc,error);
            if (!splitSurfaceLayout_) return false;
            rhi::ComputePipelineDesc pipeline;
            pipeline.debugName = "split RC camera surface extraction";
            pipeline.bytecode = copy_bytes(shader_blobs::player_split_rc_surface_cs());
            pipeline.bindGroupLayouts = {splitSurfaceLayout_};
            splitSurfacePipeline_ = device_->create_compute_pipeline(pipeline,error);
            if (!splitSurfacePipeline_) return false;
        }
        if (splitSurfaceGroup_) return true;
        splitSurfaceCount_ = ((width_+7U)/8U)*((height_+7U)/8U);
        const auto bytes = static_cast<std::size_t>(splitSurfaceCount_)*32U;
        splitSurfaceBuffer_ = device_->create_buffer({bytes,rhi::BufferUsage::Storage|rhi::BufferUsage::CopySource,
            rhi::MemoryDomain::Upload,"split RC camera surfaces",ResourceState::ShaderRead},error);
        if (!splitSurfaceBuffer_) return false;
        rhi::BindGroupDesc group;group.layout=splitSurfaceLayout_;
        group.entries={{0U,{},depthView_,0U,0U,depthSampler_},{1U,aoConstants_,{},0U,512U,{}},
                       {9U,splitSurfaceBuffer_,{},0U,bytes,{}}};
        splitSurfaceGroup_=device_->create_bind_group(group,error);
        return static_cast<bool>(splitSurfaceGroup_);
    }

    bool ensure_grid_buffer(std::size_t bytes, std::string* error) {
        bytes = std::max<std::size_t>((bytes + 15U) & ~std::size_t{15U}, 16U);
        if (gridBuffer_ && bytes <= gridCapacity_) return true;
        const std::size_t capacity = std::max(bytes, gridCapacity_ * 2U);
        const rhi::BufferHandle replacement = device_->create_buffer(
            {capacity, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player scene voxel grid",
             ResourceState::ShaderRead}, error);
        if (!replacement) return false;
        std::string ignored;
        if (gridBuffer_) {
            device_->before_reuse();
            if (aoGroup_) { (void)device_->destroy_bind_group(aoGroup_, &ignored); aoGroup_ = {}; }
            (void)device_->destroy_buffer(gridBuffer_, &ignored);
        }
        gridBuffer_ = replacement;
        gridCapacity_ = capacity;
        gridUploaded_ = false;
        return !aoLayout_ || !depthView_ || !gridPalette_ || !rcDummyView_ || rebuild_ao_group(error);
    }

    bool rebuild_ao_group(std::string* error) {
        std::string ignored;
        if (aoGroup_) { (void)device_->destroy_bind_group(aoGroup_, &ignored); aoGroup_ = {}; }
        rhi::BindGroupDesc group;
        group.layout = aoLayout_;
        group.debugName = "player AO group";
        group.entries = {{0U, {}, depthView_, 0U, 0U, depthSampler_}, {1U, aoConstants_, {}, 0U, 512U, {}},
                         {2U, gridBuffer_, {}, 0U, gridCapacity_, {}},
                         {3U, gridPalette_, {}, 0U, 256U * sizeof(render::SceneGridMaterial), {}},
                         {4U, {}, rcDummyView_, 0U, 0U, depthSampler_},
                         {5U, {}, skyRadianceView_, 0U, 0U, skySampler_},
                         {6U, {}, skyIrradianceView_, 0U, 0U, skySampler_},
                         {7U, {}, rcDummyView_, 0U, 0U, depthSampler_},
                         {8U, {}, rcDummyView_, 0U, 0U, depthSampler_}};
        aoGroup_ = device_->create_bind_group(group, error);
        if (!aoGroup_) return false;
        // One-bounce GI denoise groups.
        for (std::size_t i = 0; i < 2U; ++i) {
            if (giTemporalGroups_[i]) { (void)device_->destroy_bind_group(giTemporalGroups_[i], &ignored); giTemporalGroups_[i] = {}; }
            if (giUpsampleGroups_[i]) { (void)device_->destroy_bind_group(giUpsampleGroups_[i], &ignored); giUpsampleGroups_[i] = {}; }
            if (!giRawView_ || !giHistoryViews_[i]) continue;
            rhi::BindGroupDesc temporal = group;
            temporal.debugName = "player GI temporal group";
            temporal.entries[7] = {7U, {}, giRawView_, 0U, 0U, depthSampler_};
            temporal.entries[8] = {8U, {}, giHistoryViews_[i], 0U, 0U, depthSampler_};
            giTemporalGroups_[i] = device_->create_bind_group(temporal, error);
            if (!giTemporalGroups_[i]) return false;
            rhi::BindGroupDesc upsample = group;
            upsample.debugName = "player GI upsample group";
            upsample.entries[8] = {8U, {}, giHistoryViews_[i], 0U, 0U, depthSampler_};
            giUpsampleGroups_[i] = device_->create_bind_group(upsample, error);
            if (!giUpsampleGroups_[i]) return false;
        }
        // Radiance cascade groups: one per level (reads the level above) and one for the gather.
        for (std::size_t i = 0; i < kRcLevels + 1U; ++i) {
            if (rcGroups_[i]) { (void)device_->destroy_bind_group(rcGroups_[i], &ignored); rcGroups_[i] = {}; }
            if (!rcViews_[0]) continue;
            const rhi::TextureViewHandle upper = i == kRcLevels ? rcViews_[0] : (i + 1U < kRcLevels ? rcViews_[i + 1U] : rcDummyView_);
            rhi::BindGroupDesc rcGroup = group;
            rcGroup.debugName = "player rc group";
            rcGroup.entries[1] = {1U, rcConstants_[i], {}, 0U, 512U, {}};
            rcGroup.entries[4] = {4U, {}, upper, 0U, 0U, depthSampler_};
            rcGroups_[i] = device_->create_bind_group(rcGroup, error);
            if (!rcGroups_[i]) return false;
        }
        return true;
    }

    void add_polygon_light_proxies(const PlayerRenderView& view, render::SceneVoxelGridSettings& settings) {
        const bool onlyMeshes = gridObjects_.empty();
        const float cell = settings.cellMeters > 0.0F ? settings.cellMeters : 0.1F;
        for (const auto& object : view.objects) {
            if (!object.enabled || object.kind != GameGeometryKind::Polygon || !object.polygon || object.crystals) continue;
            // Use the stable rest shape for a rig. Rigid motion only changes the grid placement.
            const auto& mesh = object.rigRestMesh ? *object.rigRestMesh : *object.polygon;
            if (mesh.deformation || mesh.indices.empty()) continue;
            const auto key = mesh.contentHash ? mesh.contentHash : polygon_asset_content_hash(mesh);
            auto [it, fresh] = lightProxies_.try_emplace(key);
            auto& cached = it->second;
            if (fresh) cached.proxy = render::make_polygon_light_proxy(mesh, cell);
            cached.frame = frameIndex_;
            const auto& proxy = cached.proxy;
            if (!proxy.voxels.occupied_bounds().valid) continue;
            const float size = proxy.cellMeters;
            gridObjects_.push_back({object.id, &proxy.voxels, object.transform, {size, size, size}, proxy.materials});
        }
        std::erase_if(lightProxies_, [&](const auto& item) { return item.second.frame != frameIndex_; });
        if (onlyMeshes && !gridObjects_.empty()) settings.cellMeters = cell;
    }

    // Builds and uploads the voxel light grid only when its content or placement changes.
    bool update_scene_grid(const PlayerRenderView& view, Float3 focus, bool meshGi, std::string* error) {
        gridObjects_.clear();
        for (const GameRenderObject& object : view.objects) {
            if (!object.enabled || object.kind != GameGeometryKind::Voxel || object.voxels == nullptr) continue;
            const float voxelSize = object.voxelSizeMeters > 0.0F ? object.voxelSizeMeters : kDefaultMetersPerVoxel;
            render::SceneGridObject entry;
            entry.id = object.id;
            entry.voxels = object.voxels;
            // Light passes the clear crystals, so only the rest of the object is in its way
            if (const auto* split = object.crystals != nullptr && crystals_ ? crystals_->find(object.id) : nullptr) {
                if (split->opaque.asset.vertices.empty()) continue;
                entry.voxels = split->opaqueVoxels.get();
            }
            entry.transform = object.transform;
            entry.cellMeters = {object.voxelScale.x * voxelSize, object.voxelScale.y * voxelSize,
                                object.voxelScale.z * voxelSize};
            entry.materials = object.materials;
            gridObjects_.push_back(entry);
        }
        render::SceneVoxelGridSettings settings;
        settings.cellMeters = options_.tracedAoCellMeters;
        settings.maximumDimension = options_.tracedAoMaximumDimension;
        if (meshGi) add_polygon_light_proxies(view, settings);
        const bool staged = options_.gridUploadBytes != 0;
        auto& requested = staged ? gridStream_.requested : grid_;
        const bool changed = requested.update(gridObjects_, settings, focus);
        if (requested.empty()) {
            if (changed) {
                gridStream_.active.reset();
                gridStream_.latest.reset();
                grid_ = {};
                invalidate_grid_history();
            }
            return true;
        }
        if (!changed && staged) return stage_grid(error);
        if (!changed && gridUploaded_) return true;
        const auto cells = requested.cells();
        const auto dims = requested.dimensions();
        const char* mode = std::getenv("DVE_SPARSE_GRID");
        // Default to packing only when the producer already has a sparse
        // child mask. The explicit modes can also try denser grids.
        // Unknown values fall back to auto rather than forcing the dense grid.
        const bool automatic = !mode || std::strcmp(mode,"auto")==0 ||
            (std::strcmp(mode,"0")!=0 && std::strcmp(mode,"1")!=0 && std::strcmp(mode,"2")!=0);
        const bool sparse = automatic ? !requested.child_masks().empty() :
                            (std::strcmp(mode,"1")==0 || std::strcmp(mode,"2")==0);
        std::vector<std::uint8_t> padded;
        if (sparse) padded = sparse_grid_bytes(cells,dims,requested.child_masks());
        float layout = automatic || (sparse && mode[0]=='2') ? -2.0F : -1.0F;
        if (padded.empty()) {
            const std::array<std::uint32_t, 3> coarseDims{(dims[0] + 7U) / 8U, (dims[1] + 7U) / 8U, (dims[2] + 7U) / 8U};
            padded.assign(cells.begin(), cells.end());
            padded.resize((padded.size() + 3U) & ~std::size_t{3U});
            layout = static_cast<float>(padded.size() / 4U);
            std::vector<std::uint8_t> coarse(static_cast<std::size_t>(coarseDims[0]) * coarseDims[1] * coarseDims[2], 0U);
            for (std::uint32_t z = 0; z < dims[2]; ++z)
                for (std::uint32_t y = 0; y < dims[1]; ++y) {
                    const std::size_t row = (static_cast<std::size_t>(z) * dims[1] + y) * dims[0];
                    const std::size_t coarseRow = (static_cast<std::size_t>(z / 8U) * coarseDims[1] + y / 8U) * coarseDims[0];
                    for (std::uint32_t x = 0; x < dims[0]; ++x)
                        if (cells[row + x] != 0U) coarse[coarseRow + x / 8U] = 1U;
                }
            padded.insert(padded.end(), coarse.begin(), coarse.end());
            padded.resize((padded.size() + 3U) & ~std::size_t{3U});
        }
        if (env_is_one("DVE_GRID_STATS"))
            std::fprintf(stderr,"[grid] %ux%ux%u cells=%zu upload=%zu mode=%s\n",dims[0],dims[1],dims[2],
                         cells.size(),padded.size(),layout == -2 ? "hierarchy" : layout == -1 ? "packed" : "dense");
        const auto palette = requested.palette();
        if (staged) {
            GridImage image;
            image.grid = requested.snapshot();
            image.gridLayout = layout;
            image.paletteOffset = padded.size();
            image.bytes = std::move(padded);
            const auto* data = reinterpret_cast<const std::uint8_t*>(palette.data());
            if (!palette.empty()) image.bytes.insert(image.bytes.end(), data, data + palette.size_bytes());
            image.prioritize(focus);
            gridStream_.enqueue(std::move(image));
            return stage_grid(error);
        }
        if (changed) invalidate_grid_history();
        gridLayout_ = layout;
        if (!ensure_grid_buffer(padded.size(), error)) return false;
        if (!device_->write_buffer(gridBuffer_, 0U, std::as_bytes(std::span(padded)), error)) return false;
        if (!palette.empty() &&
            !device_->write_buffer(gridPalette_, 0U, std::as_bytes(palette.first(std::min<std::size_t>(palette.size(), 255U))), error))
            return false;
        gridUploaded_ = true;
        return true;
    }

    void invalidate_grid_history() {
        ++splitGridRevision_;
        splitStaticFrameValid_ = false;
        historyValid_ = false;
    }

    bool stage_grid(std::string* error) {
        if (!gridStream_.active) return true;
        auto& image = *gridStream_.active;
        if (!stagedPalette_) {
            stagedPalette_ = device_->create_buffer({256U * sizeof(render::SceneGridMaterial),
                rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "Pending light palette",
                ResourceState::ShaderRead}, error);
            if (!stagedPalette_) return false;
        }
        if (!stagedBuffer_ || stagedCapacity_ < image.paletteOffset) {
            if (stagedBuffer_) (void)device_->destroy_buffer(stagedBuffer_, nullptr);
            stagedCapacity_ = (image.paletteOffset + 15U) & ~std::size_t{15U};
            stagedBuffer_ = device_->create_buffer({stagedCapacity_, rhi::BufferUsage::Storage,
                rhi::MemoryDomain::Upload, "Pending light grid", ResourceState::ShaderRead}, error);
            if (!stagedBuffer_) return false;
        }
        const auto write = [&](std::size_t offset, std::span<const std::byte> bytes) {
            const bool palette = offset >= image.paletteOffset;
            return device_->write_buffer(palette ? stagedPalette_ : stagedBuffer_,
                palette ? offset - image.paletteOffset : offset, bytes, error);
        };
        if (!image.stage(options_.gridUploadBytes, write)) return false;
        if (!image.complete()) return true;
        // Publish the cells, palette and addressing metadata together. Retire
        // the old resources through the RHI so in-flight readers keep them.
        const auto oldBuffer = std::exchange(gridBuffer_, std::exchange(stagedBuffer_, {}));
        const auto oldPalette = std::exchange(gridPalette_, std::exchange(stagedPalette_, {}));
        gridCapacity_ = std::exchange(stagedCapacity_, 0U);
        grid_ = std::move(image.grid);
        gridLayout_ = image.gridLayout;
        gridStream_.advance();
        invalidate_grid_history();
        gridUploaded_ = true;
        const bool ready = rebuild_ao_group(error);
        if (oldBuffer) (void)device_->destroy_buffer(oldBuffer, nullptr);
        if (oldPalette) (void)device_->destroy_buffer(oldPalette, nullptr);
        return ready;
    }

    // Everything pressed flat onto one level floor along the sun's rays, as the camera sees it there: the screen shadow
    // pass darkens the floor's pixels where this picture holds something.
    bool record_planar(const RenderEnvironment& environment, const CameraFrame& camera, std::span<const std::byte> frameConstants, const render::CascadedShadowPlan& plan, std::string* error) {
        if (!planarDepth_) {
            rhi::TextureDesc depth; depth.format = rhi::TextureFormat::D32Float; depth.width = width_; depth.height = height_;
            depth.usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled; depth.initialState = ResourceState::DepthWrite; depth.debugName = "player planar shadows";
            planarDepth_ = device_->create_texture(depth, error); if (!planarDepth_) return false;
            planarView_ = device_->create_texture_view({planarDepth_, 0U, 1U, 0U, 1U, "player planar shadow view"}, error); if (!planarView_) return false;
        }
        const Float3 sun = unit(environment.sunDirection, {0.0F, 1.0F, 0.0F}); const float floor = environment.planarShadowHeight, a = sun.x / sun.y, b = sun.z / sun.y;
        const Matrix press{1, 0, 0, 0, -a, 0, -b, 0, 0, 0, 1, 0, a * floor, floor, b * floor, 1}; // columns
        std::vector<std::byte> pressed(frameConstants.begin(), frameConstants.end()); const Matrix flat = multiply(camera.viewProjection, press); std::memcpy(pressed.data(), flat.data(), sizeof(flat));
        std::vector<render::LivePolygonDraw> casters;
        for (const render::LivePolygonDraw& draw : draws_) { // the floor itself and what lies under it cast none
            if (!draw.castsShadow || draw.asset == nullptr) continue;
            const Float3 lo = draw.asset->bounds.minimum, hi = draw.asset->bounds.maximum; const auto& m = draw.objectToWorld; float top = -1.0e30F, x0 = 1.0e30F, x1 = -1.0e30F, z0 = 1.0e30F, z1 = -1.0e30F;
            for (int c = 0; c < 8; ++c) { const float x = (c & 1) != 0 ? hi.x : lo.x, y = (c & 2) != 0 ? hi.y : lo.y, z = (c & 4) != 0 ? hi.z : lo.z;
                const float wx = m[0] * x + m[4] * y + m[8] * z + m[12], wy = m[1] * x + m[5] * y + m[9] * z + m[13], wz = m[2] * x + m[6] * y + m[10] * z + m[14]; top = std::max(top, wy); x0 = std::min(x0, wx); x1 = std::max(x1, wx); z0 = std::min(z0, wz); z1 = std::max(z1, wz); }
            if (top > floor + 0.02F && std::max(x1 - x0, z1 - z0) < 24.0F * (top - floor)) casters.push_back(draw);
        }
        render::LiveEnvironmentFrameDesc pass; pass.depthTarget = planarDepth_; pass.width = width_; pass.height = height_; pass.frameConstants = pressed; pass.polygonDraws = casters; pass.cameraWorldPosition = camera.position;
        pass.drawSkybox = false; pass.drawMaterials = false; pass.drawShadowCasters = false; pass.depthPrepassOnly = true; pass.skipHidden = options_.skipHidden; if (foliageDrawn_) pass.extraGeometry = foliage_.get();
        // The passes of a frame share one buffer of camera and object constants, and this one needs its own values in it
        device_->before_reuse();
        render::LiveEnvironmentFrameStats unused; const bool drawn = render::record_live_environment_frame(*device_, lighting_, plan, atlas_, live_, pass, unused, nullptr, error);
        device_->before_reuse(); return drawn;
    }

    bool record_restir_pass(const PlayerRenderView& view, const RenderEnvironment& environment,
                            const CameraFrame& camera, std::span<std::byte> frameConstants, std::string* error) {
        const auto spirv = shader_blobs::openpbr_restir_shade_cs();
        if (spirv.empty() || draws_.empty()) return true;
        constexpr std::uint32_t kMaxRestirProbes = 256U;
        if (!restirExecutor_) {
            restirExecutor_ = std::make_unique<render::OpenPbrRestirGpuExecutor>(*device_);
            if (!restirExecutor_->initialize(kMaxRestirProbes, spirv, error)) {
                restirExecutor_.reset();
                return false;
            }
            restirSeeded_ = false;
        }
        const auto t0 = Clock::now();
        restirInputs_.clear();
        const std::size_t maxDraws = std::min<std::size_t>(draws_.size(), static_cast<std::size_t>(kMaxRestirProbes));
        restirInputs_.reserve(maxDraws);
        const Float3 sunDir = unit(environment.sunDirection, {0.4F, 0.85F, 0.34F});
        for (std::size_t i = 0U; i < maxDraws; ++i) {
            const render::LivePolygonDraw& d = draws_[i];
            const auto& m = d.objectToWorld;
            Float3 localCenter{0.0F, 0.0F, 0.0F};
            if (d.asset != nullptr) {
                localCenter = {
                    0.5F * (d.asset->bounds.minimum.x + d.asset->bounds.maximum.x),
                    0.5F * (d.asset->bounds.minimum.y + d.asset->bounds.maximum.y),
                    0.5F * (d.asset->bounds.minimum.z + d.asset->bounds.maximum.z),
                };
            }
            const Float3 wp{
                m[0] * localCenter.x + m[4] * localCenter.y + m[8] * localCenter.z + m[12],
                m[1] * localCenter.x + m[5] * localCenter.y + m[9] * localCenter.z + m[13],
                m[2] * localCenter.x + m[6] * localCenter.y + m[10] * localCenter.z + m[14],
            };
            const Float3 viewVec = unit({camera.position.x - wp.x, camera.position.y - wp.y, camera.position.z - wp.z},
                                        {0.0F, 0.0F, 1.0F});
            const Float3 nrm = viewVec.y >= 0.0F ? Float3{0.0F, 1.0F, 0.0F} : unit({viewVec.x, 0.5F, viewVec.z}, {0.0F, 1.0F, 0.0F});
            const Float3 tan = unit({1.0F - nrm.x * nrm.x, -nrm.x * nrm.y, -nrm.x * nrm.z}, {1.0F, 0.0F, 0.0F});
            render::OpenPbrShadeInputGpu in{};
            in.worldPosRoughness[0] = wp.x;
            in.worldPosRoughness[1] = wp.y;
            in.worldPosRoughness[2] = wp.z;
            in.worldPosRoughness[3] = 0.35F;
            in.normalMetalness[0] = nrm.x;
            in.normalMetalness[1] = nrm.y;
            in.normalMetalness[2] = nrm.z;
            in.normalMetalness[3] = 0.10F;
            in.tangentCoat[0] = tan.x;
            in.tangentCoat[1] = tan.y;
            in.tangentCoat[2] = tan.z;
            in.tangentCoat[3] = 0.15F;
            in.viewFuzz[0] = viewVec.x;
            in.viewFuzz[1] = viewVec.y;
            in.viewFuzz[2] = viewVec.z;
            in.viewFuzz[3] = 0.05F;
            in.baseColorThinFilm[0] = std::clamp(environment.groundColor.x * 1.4F + 0.25F, 0.08F, 0.95F);
            in.baseColorThinFilm[1] = std::clamp(environment.groundColor.y * 1.4F + 0.25F, 0.08F, 0.95F);
            in.baseColorThinFilm[2] = std::clamp(environment.groundColor.z * 1.4F + 0.25F, 0.08F, 0.95F);
            in.baseColorThinFilm[3] = 0.0F;
            in.uvFootprint[0] = static_cast<float>(i % 16U) / 16.0F;
            in.uvFootprint[1] = static_cast<float>(i / 16U) / 16.0F;
            in.uvFootprint[2] = 0.02F;
            restirInputs_.push_back(in);
        }
        if (!restirSeeded_) {
            std::vector<render::ReSTIRReservoirGpu> seeds(restirInputs_.size());
            const float sunLum = std::max(0.25F, environment.sunIntensity);
            for (std::size_t i = 0U; i < seeds.size(); ++i) {
                auto& s = seeds[i];
                s.samplePosition[0] = restirInputs_[i].worldPosRoughness[0] + sunDir.x * 10.0F;
                s.samplePosition[1] = restirInputs_[i].worldPosRoughness[1] + sunDir.y * 10.0F;
                s.samplePosition[2] = restirInputs_[i].worldPosRoughness[2] + sunDir.z * 10.0F;
                s.sampleSourcePdf = 1.0F;
                s.sampleNormal[0] = -sunDir.x;
                s.sampleNormal[1] = -sunDir.y;
                s.sampleNormal[2] = -sunDir.z;
                s.samplePrimitiveId = static_cast<std::uint32_t>(i + 1U);
                s.sampleRadiance[0] = environment.sunColor.x * sunLum + environment.skyColor.x * 0.35F;
                s.sampleRadiance[1] = environment.sunColor.y * sunLum + environment.skyColor.y * 0.35F;
                s.sampleRadiance[2] = environment.sunColor.z * sunLum + environment.skyColor.z * 0.35F;
                s.targetPdf = std::max(0.1F, 0.2126F * s.sampleRadiance[0] + 0.7152F * s.sampleRadiance[1] + 0.0722F * s.sampleRadiance[2]);
                s.weightSum = s.targetPdf;
                s.W = 1.0F;
                s.M = 1U;
            }
            if (!restirExecutor_->seed_reservoirs(seeds, error)) return false;
            restirSeeded_ = true;
        }
        render::OpenPbrRestirGpuParams params{};
        params.cameraPosition = camera.position;
        params.radianceCacheCellSize = 0.25F;
        params.sunDirection = sunDir;
        params.sunIntensity = std::max(0.0F, environment.sunIntensity);
        params.enableFractalDither = false;
        params.minSpp = 1U;
        params.maxSpp = std::clamp(options_.globalIlluminationRays / 8U, 1U, 8U);
        render::OpenPbrRestirGpuReadback readback{};
        if (!restirExecutor_->execute(restirInputs_, params, &readback, error)) return false;
        // Feed live GPU ReSTIR bounced irradiance back into the scene's indirect lighting constants
        // and virtual bounce point lights (when no volumetric plume lamps occupy that slot).
        if (!readback.radianceAndDither.empty() &&
            frameConstants.size() >= render::kLivePointLightsOffset + sizeof(render::GpuLivePointLights)) {
            float avgLum = 0.0F;
            std::size_t validCount = 0U;
            for (const auto& r : readback.radianceAndDither) {
                if (std::isfinite(r[0]) && std::isfinite(r[1]) && std::isfinite(r[2])) {
                    avgLum += 0.2126F * std::max(0.0F, r[0]) + 0.7152F * std::max(0.0F, r[1]) +
                              0.0722F * std::max(0.0F, r[2]);
                    ++validCount;
                }
            }
            if (validCount > 0U) {
                avgLum /= static_cast<float>(validCount);
                const float boost = std::clamp(1.0F + avgLum * 0.22F, 1.0F, 1.45F);
                float iblStrength = 0.0F;
                std::memcpy(&iblStrength, frameConstants.data() + 17U * sizeof(float), sizeof(float));
                iblStrength *= boost;
                std::memcpy(frameConstants.data() + 17U * sizeof(float), &iblStrength, sizeof(float));
            }
            if (view.rtpVolume == nullptr && !traced_.lamps) {
                render::GpuLivePointLights bounceLamps{};
                const std::size_t maxBounce = std::min<std::size_t>(
                    4U, std::min(readback.radianceAndDither.size(), restirInputs_.size()));
                std::size_t emitted = 0U;
                for (std::size_t i = 0U; i < maxBounce; ++i) {
                    const auto& rad = readback.radianceAndDither[i];
                    if (!std::isfinite(rad[0]) || !std::isfinite(rad[1]) || !std::isfinite(rad[2])) continue;
                    const float giScale = std::min(environment.globalIlluminationIntensity, 1.0F);
                    const float r = std::clamp(rad[0] * 0.30F * giScale, 0.0F, 2.5F);
                    const float g = std::clamp(rad[1] * 0.30F * giScale, 0.0F, 2.5F);
                    const float b = std::clamp(rad[2] * 0.30F * giScale, 0.0F, 2.5F);
                    if (r + g + b <= 1.0e-4F) continue;
                    const auto& wp = restirInputs_[i].worldPosRoughness;
                    bounceLamps.positionRadius[emitted] = {wp[0], wp[1] + 0.45F, wp[2], 6.0F};
                    bounceLamps.intensity[emitted] = {r, g, b, 0.0F};
                    ++emitted;
                }
                if (emitted > 0U) {
                    bounceLamps.count[0] = static_cast<float>(emitted);
                    std::memcpy(frameConstants.data() + render::kLivePointLightsOffset, &bounceLamps, sizeof(bounceLamps));
                }
            }
        }
        stats_.restirSamplesDispatched = restirInputs_.size();
        stats_.restirMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        return true;
    }

    bool record_whitewater_pass(const PlayerRenderView& view, const RenderEnvironment& environment,
                                const CameraFrame& camera, std::string* error) {
        const auto spirv = shader_blobs::water_whitewater_fx_cs();
        if (spirv.empty()) return true;
        constexpr std::uint32_t kMaxWaterSamples = 256U;
        if (!whitewaterExecutor_) {
            whitewaterExecutor_ = std::make_unique<render::WaterWhitewaterGpuExecutor>(*device_);
            if (!whitewaterExecutor_->initialize(kMaxWaterSamples, spirv, error)) {
                whitewaterExecutor_.reset();
                return false;
            }
        }
        const auto t0 = Clock::now();
        whitewaterSamples_.clear();
        const bool oceanMode = view.ocean != nullptr;
        constexpr std::uint32_t kGridSide = 8U;
        whitewaterSamples_.reserve(kGridSide * kGridSide);
        const float originX = camera.position.x;
        const float originZ = camera.position.z;
        for (std::uint32_t gz = 0U; gz < kGridSide; ++gz) {
            for (std::uint32_t gx = 0U; gx < kGridSide; ++gx) {
                const float ox = (static_cast<float>(gx) - 3.5F) * 0.75F;
                const float oz = (static_cast<float>(gz) - 3.5F) * 0.75F;
                render::WaterFxSampleGpu s{};
                s.worldPosDepth[0] = originX + ox;
                s.worldPosDepth[1] = 0.0F;
                s.worldPosDepth[2] = originZ + oz;
                s.worldPosDepth[3] = oceanMode ? 0.45F : (static_cast<float>((gx + gz) % 4U) * 0.25F);
                s.flowFoamBubble[0] = 0.8F;
                s.flowFoamBubble[1] = 0.25F;
                s.flowFoamBubble[2] = oceanMode ? 0.55F : 0.15F;
                s.flowFoamBubble[3] = oceanMode ? 0.40F : 0.0F;
                s.baseColorWetness[0] = oceanMode ? 0.22F : 0.92F;
                s.baseColorWetness[1] = oceanMode ? 0.46F : 0.94F;
                s.baseColorWetness[2] = oceanMode ? 0.58F : 0.98F;
                s.baseColorWetness[3] = oceanMode ? 0.75F : 0.20F;
                whitewaterSamples_.push_back(s);
            }
        }
        render::WaterWhitewaterGpuParams params{};
        params.sunIrradiance = {
            environment.sunColor.x * std::max(0.2F, environment.sunIntensity),
            environment.sunColor.y * std::max(0.2F, environment.sunIntensity),
            environment.sunColor.z * std::max(0.2F, environment.sunIntensity),
        };
        params.timeSeconds = static_cast<float>(oceanMode ? view.oceanTime : view.weatherSeconds);
        params.viewDirection = unit(camera.forward, {0.0F, -0.35F, -0.93F});
        params.lightDirection = unit(environment.sunDirection, {0.4F, 0.85F, 0.34F});
        params.mode = oceanMode ? render::WaterWhitewaterGpuMode::WhitewaterAndWetRock
                                : render::WaterWhitewaterGpuMode::SnowSparkleGlints;
        params.snowCrystalDensity = 56.0F;
        std::vector<std::array<float, 4>> shadedOut;
        if (!whitewaterExecutor_->execute(whitewaterSamples_, params, &shadedOut, error)) return false;
        if (!shadedOut.empty()) {
            double r = 0.0, g = 0.0, b = 0.0, w = 0.0;
            for (const auto& v : shadedOut) {
                r += std::clamp(v[0], 0.0F, 4.0F);
                g += std::clamp(v[1], 0.0F, 4.0F);
                b += std::clamp(v[2], 0.0F, 4.0F);
                w += std::clamp(v[3], 0.0F, 1.0F);
            }
            const float inv = 1.0F / static_cast<float>(shadedOut.size());
            whitewaterFx_ = {static_cast<float>(r) * inv, static_cast<float>(g) * inv, static_cast<float>(b) * inv,
                             std::clamp(static_cast<float>(w) * inv, 0.0F, 1.0F)};
        }
        stats_.whitewaterSamplesDispatched = whitewaterSamples_.size();
        stats_.whitewaterMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        return true;
    }

    // Depth pre-pass, then the screen-sized passes that read it: ambient occlusion (aoTexture_)
    // and traced indirect light (giTexture_).
    bool record_screen_passes(const RenderEnvironment& environment, const CameraFrame& camera,
                              std::span<const std::byte> frameConstants,
                              const render::CascadedShadowPlan& plan, bool aoOn, bool aoTraced, bool giTraced, bool giCascades,
                              std::string* error) {
        const char* experimentFlag=std::getenv("DVE_SPLIT_RC_EXPERIMENT");
        const bool splitExperiment=giCascades && experimentFlag && std::strcmp(experimentFlag,"0")!=0;
        if(!splitExperiment)splitStaticFrameValid_=false;
        const char* debugSurface=std::getenv("DVE_SPLIT_RC_SURFACE_DEBUG");
        const bool forceDebug=debugSurface && std::strcmp(debugSurface,"0")!=0;
        // Strict temporal reuse is limited to fully known, unchanged voxel geometry.
        // Polygon meshes and diagnostic capture still retrace every frame.
        std::vector<float> splitFrameKey;
        const char* proxyVisibilityName=std::getenv("DVE_SPLIT_RC_PROXY_NAME");
        const bool hiddenProxy=proxyVisibilityName && *proxyVisibilityName;
        if (splitExperiment) {
            splitFrameKey.reserve(camera.viewProjection.size() + 23U + skyKey_.size() + weather_.shade.size() + weather_.field.size());
            splitFrameKey.insert(splitFrameKey.end(), camera.viewProjection.begin(), camera.viewProjection.end());
            splitFrameKey.insert(splitFrameKey.end(),{
                camera.position.x,camera.position.y,camera.position.z,
                environment.sunDirection.x,environment.sunDirection.y,environment.sunDirection.z,
                environment.sunIntensity,environment.sunColor.x,environment.sunColor.y,environment.sunColor.z,
                environment.skyColor.x,environment.skyColor.y,environment.skyColor.z,
                environment.groundColor.x,environment.groundColor.y,environment.groundColor.z,
                environment.globalIlluminationIntensity,environment.globalIlluminationMaxDistanceMeters,
                environment.shadowBiasMeters,environment.shadowMaxDistanceMeters,
                environment.shadowStrength,
                static_cast<float>(environment.skyMode==SkyMode::Physical?1:0),
                static_cast<float>(environment.globalIlluminationMode)
            });
            splitFrameKey.insert(splitFrameKey.end(),skyKey_.begin(),skyKey_.end());
            splitFrameKey.insert(splitFrameKey.end(),weather_.shade.begin(),weather_.shade.end());
            splitFrameKey.insert(splitFrameKey.end(),weather_.field.begin(),weather_.field.end());
        }
        const bool reuseSplitFrame=splitExperiment && !forceDebug && !hiddenProxy && splitStaticFrameValid_ &&
            stats_.polygonInstances==0U && stats_.skippedObjects==0U && !grid_.empty() &&
            splitFrameGridRevision_==splitGridRevision_ && splitFrameKey==splitStaticFrameKey_;
        if(reuseSplitFrame && std::getenv("DVE_SPLIT_RC_PROFILE"))
            std::fprintf(stderr,"[split RC profile] reused unchanged voxel frame: no probe or trace work\n");
        render::LiveEnvironmentFrameDesc prepass;
        prepass.depthTarget = depth_;
        prepass.width = width_;
        prepass.height = height_;
        prepass.frameConstants = frameConstants;
        prepass.polygonDraws = draws_;
        prepass.cameraWorldPosition = camera.position;
        prepass.drawSkybox = false;
        prepass.drawMaterials = false;
        prepass.drawShadowCasters = false;
        prepass.depthPrepassOnly = true;
        prepass.skipHidden = options_.skipHidden;
        if (foliageDrawn_) prepass.extraGeometry = foliage_.get();
        const bool gpuTs = gpu_timestamps_enabled();
        prepass.measureGpuTimestamps = gpuTs;
        render::LiveEnvironmentFrameStats prepassStats;
        if (!render::record_live_environment_frame(*device_, lighting_, plan, atlas_, live_, prepass, prepassStats,
                                                   nullptr, error)) return false;
        if (prepassStats.gpuTimestampsValid) {
            stats_.gpu.valid = true;
            stats_.gpu.depthPrepassMs = prepassStats.gpuDepthPrepassMilliseconds;
        }
        struct alignas(16) SsaoConstants {
            Matrix viewProjection;
            Matrix inverseViewProjection;
            std::array<float, 4> cameraPosition;
            std::array<float, 4> params;
            std::array<float, 4> target;
            std::array<float, 4> gridOrigin;   // xyz minimum corner, w cell size (0: none)
            std::array<float, 4> gridSize;     // xyz cells per axis
            std::array<float, 4> sunDirection; // xyz toward the sun, w intensity
            std::array<float, 4> sunColor;     // rgb, w sun-visibility ray length m
            std::array<float, 4> skyColor;     // rgb, w indirect ray length m
            std::array<float, 4> groundColor;  // rgb, w indirect sample count
            std::array<float, 4> rcLevel;      // x level, y direction map size, z probe spacing px, w level count
            std::array<float, 4> rcProbes;     // x, y probes of this level; z, w of the level above
            std::array<float, 4> rcInterval;   // x start m, y end m, z direction map size above, w top level
            std::array<float, 4> skyMode;      // x 0 colours, 1 physical (sky tables)
            Matrix previousViewProjection;
            std::array<float, 4> previousCamera;   // xyz position, w frame counter (uint bits)
            std::array<float, 4> giTemporal;       // x history blend, y 1: no history, zw half-resolution size
            std::array<float, 12> contact;         // shaders/common/contact_shadow.hlsli
            std::array<float, 4> cloudShade, cloudField; // shaders/common/cloud_shade.hlsli
        } constants{};
        static_assert(sizeof(constants) == 512U);   // all that the buffer holds
        constants.contact = contact_; constants.cloudShade = weather_.shade; constants.cloudField = weather_.field;
        constants.viewProjection = camera.viewProjection;
        constants.inverseViewProjection = invert(camera.viewProjection);
        constants.cameraPosition = {camera.position.x, camera.position.y, camera.position.z, 1.0F};
        const std::uint32_t seed = options_.temporalAntiAliasing ? 1U + static_cast<std::uint32_t>(frameIndex_ % 16U) : 1U; // other rays each frame where frames are blended: the grain goes
        float seedBits{};
        std::memcpy(&seedBits, &seed, sizeof(seedBits));
        constants.params = {aoOn ? static_cast<float>(std::min(environment.ambientOcclusionSamples, 64U)) : 0.0F,
                            environment.ambientOcclusionMaxDistanceMeters, std::max(environment.shadowBiasMeters, 1.0e-3F),
                            seedBits};
        // History is only good while the lighting is: colour/intensity changes restart it, a moving
        // sun just weights new rays more.
        float historyBlend = 0.12F;
        {
            const std::array<float, 12> lightKey{environment.sunIntensity, environment.sunColor.x, environment.sunColor.y,
                                                 environment.sunColor.z, environment.skyColor.x, environment.skyColor.y,
                                                 environment.skyColor.z, environment.groundColor.x, environment.groundColor.y,
                                                 environment.groundColor.z, environment.globalIlluminationIntensity,
                                                 environment.skyMode == SkyMode::Physical ? 1.0F : 0.0F};
            if (!giLightKeyValid_ || lightKey != giLightKey_) {
                historyValid_ = false;
                giLightKey_ = lightKey;
                giLightKeyValid_ = true;
            }
            const Float3 sun = unit(environment.sunDirection, {0.0F, 1.0F, 0.0F});
            const float moved = sun.x * giSunDirection_.x + sun.y * giSunDirection_.y + sun.z * giSunDirection_.z;
            if (moved < 0.9999F) historyBlend = 0.35F;
            giSunDirection_ = sun;
        }
        const char* denoiseFlag=std::getenv("DVE_GI_DENOISER");
        const bool denoise=denoiseFlag && std::strcmp(denoiseFlag,"1")==0;
        if(denoise!=giDenoiserWasEnabled_) {
            historyValid_=false;
            giDenoiserWasEnabled_=denoise;
        }
        constants.previousViewProjection = historyValid_ ? previousViewProjection_ : camera.viewProjection;
        {
            const auto frameBits = static_cast<std::uint32_t>(frameIndex_);
            float frameFloat{};
            std::memcpy(&frameFloat, &frameBits, sizeof(frameFloat));
            constants.previousCamera = {previousCamera_.x, previousCamera_.y, previousCamera_.z, frameFloat};
            // Opt-in DN-1 filter; the shader keeps the original single-pass
            // behavior unless explicitly requested. Encode the mode in an
            // otherwise 0/1 history-validity float, without changing the RHI
            // constant layout: 0/1 legacy, 2/3 denoiser enabled.
            constants.giTemporal = {historyBlend,
                                    (historyValid_ ? 0.0F : 1.0F) + (denoise ? 2.0F : 0.0F),
                                    static_cast<float>(halfWidth()),
                                    static_cast<float>(halfHeight())};
        }
        // The experimental split-RC surface pass samples the existing depth at an 8-pixel stride.
        constants.rcLevel[2] = 8.0F;
        constants.target = {static_cast<float>(width_), static_cast<float>(height_), 1.0F / static_cast<float>(width_),
                            1.0F / static_cast<float>(height_)};
        {
            const Float3 sun = unit(environment.sunDirection, {0.0F, 1.0F, 0.0F});
            constants.sunDirection = {sun.x, sun.y, sun.z, environment.sunIntensity};
            Float3 sunTint = environment.sunColor;
            if (environment.skyMode == SkyMode::Physical && environment.sunIntensity > 1.0e-6F) {
                const Float3 reaching = sky_.sun_light();   // colour x intensity x transmittance
                sunTint = {reaching.x / environment.sunIntensity, reaching.y / environment.sunIntensity,
                           reaching.z / environment.sunIntensity};
            }
            constants.skyMode = {environment.hdri || environment.skyMode == SkyMode::Physical ? 1.0F : 0.0F, 0.0F, 0.0F, 0.0F};
            constants.sunColor = {sunTint.x, sunTint.y, sunTint.z, std::max(environment.shadowMaxDistanceMeters, 0.1F)};
            constants.skyColor = {environment.skyColor.x, environment.skyColor.y, environment.skyColor.z,
                                  environment.globalIlluminationMaxDistanceMeters};
            constants.groundColor = {environment.groundColor.x, environment.groundColor.y, environment.groundColor.z,
                                     static_cast<float>(std::clamp(options_.globalIlluminationRays > 0U ? options_.globalIlluminationRays : environment.globalIlluminationSamples, 1U, 128U))};
            if (!aoOn) constants.params[2] = std::max(environment.shadowBiasMeters, 1.0e-3F);
        }
        if ((aoTraced || giTraced) && !grid_.empty()) {
            const Float3 origin = grid_.origin();
            const auto dims = grid_.dimensions();
            constants.gridOrigin = {origin.x, origin.y, origin.z, grid_.cell_meters()};
            constants.gridSize = {static_cast<float>(dims[0]), static_cast<float>(dims[1]), static_cast<float>(dims[2]),
                                  gridLayout_};
        }
        if ((aoOn || contact_[0] > 0.0F) && !ensure_ao_target(error)) return false;
        if (giCascades && !splitExperiment) {
            if (!ensure_gi_target(error) || !ensure_rc_targets(error)) return false;
        } else if (giTraced && !splitExperiment && giTemporalPipeline_ && giUpsamplePipeline_) {
            if (!ensure_gi_target(error) || !ensure_gi_traced_targets(error)) return false;
        }
        if (!device_->write_buffer(aoConstants_, 0U, std::as_bytes(std::span(&constants, 1U)), error)) return false;
        const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player ambient occlusion", error);
        if (!commands) return false;
        const bool screenGpuTs = gpuTs && ensure_gpu_timestamps(error);
        struct TimedSpan { std::uint32_t begin{}, end{}; double* target{}; };
        std::vector<TimedSpan> timedSpans;
        std::uint32_t nextTsSlot = 0U;
        const auto begin_ts = [&](std::uint32_t& slot) -> bool {
            if (!screenGpuTs) return true;
            slot = nextTsSlot++;
            return device_->write_timestamp(commands, gpuTimestamps_, slot, error);
        };
        const auto end_ts = [&](std::uint32_t beginSlot, double* target) -> bool {
            if (!screenGpuTs) return true;
            const std::uint32_t endSlot = nextTsSlot++;
            if (!device_->write_timestamp(commands, gpuTimestamps_, endSlot, error)) return false;
            timedSpans.push_back({beginSlot, endSlot, target});
            return true;
        };
        if (!device_->transition_texture(commands, depth_, ResourceState::DepthWrite, ResourceState::ShaderRead, error))
            return false;
        const auto fullscreen_pass = [&](rhi::TextureHandle target, rhi::GraphicsPipelineHandle pipeline,
                                         const char* name, float clear, rhi::BindGroupHandle group,
                                         std::uint32_t targetWidth, std::uint32_t targetHeight,
                                         double* gpuTarget = nullptr) {
            if (!device_->transition_texture(commands, target, ResourceState::ShaderRead, ResourceState::RenderTarget, error))
                return false;
            std::uint32_t bSlot = 0U;
            if (gpuTarget && !begin_ts(bSlot)) return false;
            rhi::RenderPassDesc pass;
            pass.debugName = name;
            pass.colors.push_back({target, true, clear, clear, clear, clear});
            if (!device_->begin_render_pass(commands, pass, error) ||
                !device_->bind_graphics_pipeline(commands, pipeline, error) ||
                !device_->bind_graphics_bind_group(commands, 0U, group, error) ||
                !device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(targetWidth), static_cast<float>(targetHeight), 0.0F, 1.0F}, error) ||
                !device_->set_scissor(commands, {0, 0, targetWidth, targetHeight}, error) ||
                !device_->bind_index_buffer(commands, triangleIndices_, 0U, rhi::IndexFormat::Uint32, error) ||
                !device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) ||
                !device_->end_render_pass(commands, error)) return false;
            if (gpuTarget && !end_ts(bSlot, gpuTarget)) return false;
            return device_->transition_texture(commands, target, ResourceState::RenderTarget, ResourceState::ShaderRead, error);
        };
        if ((aoOn || contact_[0] > 0.0F) && !fullscreen_pass(aoTexture_, aoTraced ? tracedAoPipeline_ : aoPipeline_, "player ambient occlusion", 1.0F, aoGroup_, width_, height_, &stats_.gpu.aoMs))
            return false;
        if (giCascades && !splitExperiment) {
            // Top level first: each level reads the one above it.
            const float maxDistance = std::max(environment.globalIlluminationMaxDistanceMeters, 0.1F);
            const float firstLength = std::max(maxDistance / 85.0F, 2.0F * grid_.cell_meters());
            const auto dirRes0 = static_cast<float>(kRcBaseDirections);
            std::uint32_t rcBeginSlot = 0U;
            if (!begin_ts(rcBeginSlot)) return false;
            for (std::size_t i = kRcLevels; i-- > 0U;) {
                const std::uint32_t spacing = kRcBaseSpacing << i;
                const std::uint32_t dirRes = kRcBaseDirections << i;
                const std::uint32_t probesX = (static_cast<std::uint32_t>(width_) + spacing - 1U) / spacing;
                const std::uint32_t probesY = (static_cast<std::uint32_t>(height_) + spacing - 1U) / spacing;
                const bool top = i + 1U == kRcLevels;
                SsaoConstants level = constants;
                const float fi = static_cast<float>(i);
                const float start = firstLength * (std::pow(4.0F, fi) - 1.0F) / 3.0F;
                const float end = top ? std::max(maxDistance, start + firstLength)
                                      : std::min(firstLength * (std::pow(4.0F, fi + 1.0F) - 1.0F) / 3.0F, maxDistance);
                level.rcLevel = {fi, static_cast<float>(dirRes), static_cast<float>(spacing), static_cast<float>(kRcLevels)};
                level.rcProbes = {static_cast<float>(probesX), static_cast<float>(probesY),
                                  static_cast<float>((static_cast<std::uint32_t>(width_) + spacing * 2U - 1U) / (spacing * 2U)),
                                  static_cast<float>((static_cast<std::uint32_t>(height_) + spacing * 2U - 1U) / (spacing * 2U))};
                level.rcInterval = {start, std::max(end, start + 1.0e-3F), static_cast<float>(dirRes * 2U), top ? 1.0F : 0.0F};
                if (!device_->write_buffer(rcConstants_[i], 0U, std::as_bytes(std::span(&level, 1U)), error)) return false;
                if (!fullscreen_pass(rcTextures_[i], rcCascadePipeline_, "player radiance cascade", 0.0F, rcGroups_[i],
                                     probesX * dirRes, probesY * dirRes))
                    return false;
            }
            if (!end_ts(rcBeginSlot, &stats_.gpu.rcCascadesMs)) return false;
            SsaoConstants gather = constants;
            gather.rcLevel = {0.0F, dirRes0, static_cast<float>(kRcBaseSpacing), static_cast<float>(kRcLevels)};
            gather.rcProbes = {static_cast<float>((static_cast<std::uint32_t>(width_) + kRcBaseSpacing - 1U) / kRcBaseSpacing),
                               static_cast<float>((static_cast<std::uint32_t>(height_) + kRcBaseSpacing - 1U) / kRcBaseSpacing),
                               0.0F, 0.0F};
            if (!device_->write_buffer(rcConstants_[kRcLevels], 0U, std::as_bytes(std::span(&gather, 1U)), error)) return false;
            if (!fullscreen_pass(giTexture_, rcGatherPipeline_, "player radiance cascade gather", 0.0F,
                                 rcGroups_[kRcLevels], width_, height_, &stats_.gpu.rcGatherMs)) return false;
        } else if (giTraced && !splitExperiment) {
            const std::size_t current = 1U - giHistoryIndex_;
            const std::size_t previous = giHistoryIndex_;
            if (giTemporalPipeline_ && giUpsamplePipeline_ && giRaw_) {
                const bool useRestirGi =
                    options_.globalIllumination == PlayerGlobalIlluminationMode::ReSTIRPathTrace &&
                    static_cast<bool>(restirGiPipeline_);
                const rhi::GraphicsPipelineHandle activeGi = useRestirGi ? restirGiPipeline_ : giPipeline_;
                const char* giPassName = useRestirGi ? "player screen-space ReSTIR GI" : "player GI rays";
                if (!fullscreen_pass(giRaw_, activeGi, giPassName, 0.0F, aoGroup_, halfWidth(), halfHeight(), &stats_.gpu.giRaysMs) ||
                    !fullscreen_pass(giHistory_[current], giTemporalPipeline_, "player GI temporal", 0.0F,
                                     giTemporalGroups_[previous], halfWidth(), halfHeight(), &stats_.gpu.giTemporalMs) ||
                    !fullscreen_pass(giTexture_, giUpsamplePipeline_, "player GI upsample", 0.0F,
                                     giUpsampleGroups_[current], width_, height_, &stats_.gpu.giUpsampleMs))
                    return false;
                if (useRestirGi) {
                    stats_.restirSamplesDispatched = static_cast<std::size_t>(halfWidth()) * halfHeight();
                    stats_.restirMilliseconds = stats_.gpu.giRaysMs;
                }
                if (!precisionLogged_ && env_is_one("DVE_RENDER_AUDIT")) {
                    precisionLogged_ = true;
                    std::fprintf(stderr, "precision-pass gi=%ux%u hdr=%ux%u taa=%d field=%ux%ux%u physical=%d\n",
                        halfWidth(),halfHeight(),width_,height_,int(options_.temporalAntiAliasing),
                        shapes_[0].size[0],shapes_[0].size[1],shapes_[0].size[2],int(sky_.physical));
                }
                giHistoryIndex_ = current;
                historyValid_ = true;
                previousViewProjection_ = camera.viewProjection;
                previousCamera_ = camera.position;
            }
        }
        if (!giTraced || giCascades) historyValid_ = false;
        const bool captureSurfaces = (splitExperiment && !reuseSplitFrame) || forceDebug;
        if (captureSurfaces) {
            if (!ensure_split_surface_debug(error)) return false;
            std::uint32_t surfBegin = 0U;
            if (!begin_ts(surfBegin) ||
                !device_->bind_compute_bind_group(commands, 0U, splitSurfaceGroup_, error) ||
                !device_->dispatch(commands, splitSurfacePipeline_, (splitSurfaceCount_ + 63U) / 64U, 1U, 1U, error) ||
                !end_ts(surfBegin, &stats_.gpu.splitRcSurfaceMs)) return false;
        }
        if (!device_->transition_texture(commands, depth_, ResourceState::ShaderRead, ResourceState::DepthWrite, error))
            return false;
        const auto fence = device_->submit(commands, error);
        if (!fence) return false;
        if (!timedSpans.empty()) {
            if (!device_->wait(fence, error)) return false;
            std::vector<std::uint64_t> ticks(nextTsSlot);
            if (!device_->resolve_timestamps(gpuTimestamps_, 0U, ticks, error)) return false;
            stats_.gpu.valid = true;
            for (const auto& span : timedSpans)
                *span.target = timestamp_delta_ms(ticks[span.begin], ticks[span.end]);
        }
        if (captureSurfaces) {
            std::vector<SplitSurfaceSample> samples(splitSurfaceCount_);
            if (!device_->wait(fence, error) || !device_->read_buffer(splitSurfaceBuffer_, 0U,
                    std::as_writable_bytes(std::span(samples)), error)) return false;
            const auto visible=std::count_if(samples.begin(), samples.end(), [](const SplitSurfaceSample& surface) {
                return surface.position[3] > 0.5F && std::isfinite(surface.position[0]) &&
                       std::isfinite(surface.position[1]) && std::isfinite(surface.position[2]);
            });
            if(debugSurface||std::getenv("DVE_SPLIT_RC_PROFILE"))std::fprintf(stderr, "[split RC] depth surface samples: %zu/%u visible\n", static_cast<std::size_t>(visible), splitSurfaceCount_);
            if (giTraced && !grid_.empty()) {
                std::vector<std::uint32_t> probeKeys, probeAssignments;
                if (!debug_split_probes(samples, probeKeys, probeAssignments, error) || !debug_split_trace(samples, environment, !splitExperiment, error)) return false;
                if(splitExperiment) {
                    if(!debug_split_pipeline(samples,probeKeys,probeAssignments,environment,error)) {
                        splitStaticFrameValid_=false;
                        return false;
                    }
                    splitStaticFrameValid_=!hiddenProxy && stats_.polygonInstances==0U && stats_.skippedObjects==0U;
                    splitStaticFrameKey_=splitFrameKey;
                    splitFrameGridRevision_=splitGridRevision_;
                }
            }
        }
        return true;
    }

    bool present(std::string* error) override {
        DVE_PROFILE_ZONE_N("VulkanPlayerRenderer::present");
        if (!rendered_) { set_error(error, "present() before render()"); return false; }
        const auto start = Clock::now();
        const bool capture = !swapchain_ || options_.captureFrames;
        const bool readBack = options_.captureFrames || !options_.skipHeadlessReadback;
        captured_ = false;
        if (options_.temporalAntiAliasing && aaResolved_ != frameIndex_ && !resolve_over_time(error)) return false;
        if (capture) {
            if (!ensure_capture_target(error)) return false;
            if (!tonemap_into(capture_, ResourceState::RenderTarget, options_.temporalAntiAliasing ? aaCopyOffscreen_ : presentPipelineOffscreen_,
                              frame_.width, frame_.height, readBack, error, options_.temporalAntiAliasing)) return false;
        }
        stats_.resolveMilliseconds = milliseconds_since(start);
        if (swapchain_) {
            const auto presentStart = Clock::now();
            if (!present_swapchain(error)) return false;
            stats_.presentMilliseconds = milliseconds_since(presentStart);
        }
        if (options_.liveGpuTimings && !finish_live_timing(error)) return false;
        if (traceFrames_) {
            const auto end = device_->statistics();
            auto& trace = stats_.trace;
            trace.nativeSubmissions = end.nativeSubmissions - traceStart_.nativeSubmissions;
            trace.uploadedBytes = end.uploadedBytes - traceStart_.uploadedBytes;
            trace.readbackBytes = end.readbackBytes - traceStart_.readbackBytes;
            trace.indexedDraws = end.indexedDrawsExecuted - traceStart_.indexedDrawsExecuted;
            trace.triangles = end.indexedTrianglesSubmitted - traceStart_.indexedTrianglesSubmitted;
            trace.fenceWaitMs = (end.nativeFenceWaitNs - traceStart_.nativeFenceWaitNs) / 1.0e6;
            trace.idleWaitMs = (end.deviceIdleWaitNs - traceStart_.deviceIdleWaitNs) / 1.0e6;
        }
        DVE_PROFILE_FRAME();
        return true;
    }

    // Read from the card when someone asks, not after every frame
    [[nodiscard]] const Rgba8Image* readback() const noexcept override {
        if (!rendered_ || !captured_ || !capture_) return nullptr;
        if (unread_) {
            const std::size_t expectedBytes = static_cast<std::size_t>(frame_.width) * frame_.height * 4U;
            if (frame_.pixels.size() != expectedBytes) frame_.pixels.resize(expectedBytes);
            std::string why;
            if (!device_->read_texture(capture_, 0U, 0U, std::as_writable_bytes(std::span(frame_.pixels)), static_cast<std::size_t>(frame_.width) * 4U, &why)) {
                std::fprintf(stderr, "dve_player: cannot read the frame back: %s\n", why.c_str()); return nullptr;
            }
            unread_ = false;
        }
        return &frame_;
    }
    [[nodiscard]] PlayerRenderStats last_stats() const noexcept override { return stats_; }

private:
    struct VoxelMesh {
        render::SurfaceBrickCache surfaceCache;
        const VoxelObject* object{};
        std::uint64_t revision{};
        Float3 cell{};
        const VoxelMaterialDefinition* materials{};
        std::size_t materialCount{};
        std::uint64_t materialHash{};
        CookedPolygonAsset asset;
        std::unique_ptr<render::MeshRhiMirror> mirror;
        std::uint64_t lastFrame{};
    };
    struct PolygonMesh {
        std::uint64_t contentHash{};
        std::uint64_t deformation{};
        std::unique_ptr<render::MeshRhiMirror> mirror;
        std::uint64_t lastFrame{};
        std::vector<std::vector<render::LiveMeshlet>> meshlets;
        std::uint64_t clusterKey{};   // env/eligibility the meshlets were built for
        bool reordered{};
        std::unique_ptr<CookedPolygonAsset> bound;   // a copy whose materials' own pictures are bound as textures
    };

    // A static mesh's content hash covers the vertices, topology, materials and
    // textures. Poses share that hash, so their mutable vertex buffers stay private.
    using MeshKey = std::pair<std::uint64_t, const CookedPolygonAsset*>;
    MeshKey mesh_key(const CookedPolygonAsset& asset) const {
        if (!shareMeshes_ || asset.deformation || !asset.contentHash) return {0U, &asset};
        return {asset.contentHash, nullptr};
    }

    static bool stage_failed(const char* stage, std::string* error) {
        if (error && error->empty()) *error = std::string("Vulkan player renderer: ") + stage + " failed";
        return false;
    }

    // Each slot remains owned by its producer until the end marker completes.
    // The synchronous per-pass capture path remains available independently.
    struct LiveSample {
        rhi::FenceHandle fence{};
        std::uint64_t frame{};
    };
    std::array<LiveSample, 4> liveSamples_{};
    rhi::TimestampQueryPoolHandle liveClock_{};
    std::uint64_t lastSample_{}, skippedSamples_{};
    double lastSampleMs_{};
    bool measuring_{};

    rhi::FenceHandle live_marker(std::uint32_t index, std::string* error) {
        const auto commands = device_->begin_commands(rhi::QueueKind::Graphics, "Live frame timestamp", error);
        if (!commands || !device_->write_timestamp(commands, liveClock_, index, error)) return {};
        return device_->submit(commands, error);
    }

    bool begin_live_timing(std::string* error) {
        measuring_ = false;
        if (!device_->capabilities().timestampQueries) { ++skippedSamples_; return true; }
        if (!liveClock_) {
            liveClock_ = device_->create_timestamp_query_pool(2U * static_cast<std::uint32_t>(liveSamples_.size()),
                                                               "Live GPU intervals", error);
            if (!liveClock_) return false;
        }
        for (std::uint32_t i = 0; i < liveSamples_.size(); ++i) {
            auto& sample = liveSamples_[i];
            if (!sample.fence) continue;
            std::array<std::uint64_t, 2> ticks{};
            bool ready = false;
            if (!device_->poll_timestamps(sample.fence, liveClock_, i * 2U, ticks, ready, error)) return false;
            if (!ready) continue;
            if (sample.frame > lastSample_) {
                lastSample_ = sample.frame;
                lastSampleMs_ = timestamp_delta_ms(ticks[0], ticks[1]);
            }
            sample = {};
        }
        const auto slot = static_cast<std::uint32_t>(frameIndex_ % liveSamples_.size());
        if (liveSamples_[slot].fence) { ++skippedSamples_; return true; }
        measuring_ = static_cast<bool>(live_marker(slot * 2U, error));
        return measuring_;
    }

    bool finish_live_timing(std::string* error) {
        if (measuring_) {
            const auto slot = static_cast<std::uint32_t>(frameIndex_ % liveSamples_.size());
            const auto fence = live_marker(slot * 2U + 1U, error);
            if (!fence) return false;
            liveSamples_[slot] = {fence, frameIndex_};
            measuring_ = false;
        }
        auto& gpu = stats_.gpu;
        gpu.valid = lastSample_ != 0;
        gpu.sampleFrame = lastSample_;
        gpu.ageFrames = lastSample_ ? frameIndex_ - lastSample_ : 0;
        gpu.skippedQueries = skippedSamples_;
        gpu.totalGpuMs = lastSampleMs_;
        return true;
    }

    bool gpu_timestamps_enabled() const {
        if (options_.liveGpuTimings) return false;
        const char* flag = std::getenv("DVE_GPU_TIMESTAMPS");
        return flag && std::strcmp(flag, "1") == 0;
    }

    bool ensure_gpu_timestamps(std::string* error) {
        if (!device_ || !device_->capabilities().timestampQueries) return false;
        if (!gpuTimestamps_) {
            gpuTimestamps_ = device_->create_timestamp_query_pool(36U, "player GPU pass timestamps", error);
        }
        return static_cast<bool>(gpuTimestamps_);
    }

    double timestamp_delta_ms(std::uint64_t beginTick, std::uint64_t endTick) const {
        const auto caps = device_->capabilities();
        const std::uint64_t mask = caps.timestampValidBits >= 64U
            ? ~std::uint64_t{0U}
            : ((std::uint64_t{1U} << caps.timestampValidBits) - 1U);
        const std::uint64_t delta = (endTick - beginTick) & mask;
        return static_cast<double>(delta) * caps.timestampPeriodNanoseconds * 1.0e-6;
    }

    bool resolve_timestamp_pair(std::uint32_t beginSlot, std::uint32_t endSlot, double& outMs, std::string* error) {
        std::array<std::uint64_t, 2> ticks{};
        if (!device_->resolve_timestamps(gpuTimestamps_, beginSlot, ticks, error)) return false;
        (void)endSlot;
        outMs = timestamp_delta_ms(ticks[0], ticks[1]);
        return true;
    }

    void recompute_gpu_total() {
        const auto& g = stats_.gpu;
        stats_.gpu.totalGpuMs = g.depthPrepassMs + g.aoMs + g.giRaysMs + g.giTemporalMs + g.giUpsampleMs +
                                g.rcCascadesMs + g.rcGatherMs + g.splitRcSurfaceMs + g.splitRcTotalGpuMs +
                                g.mainSceneMs + g.cloudMs + g.effectsMs + g.tonemapMs + rtpGpuMs_;
    }

    // Bakes the probes around the camera anew when the scene, the lights or the place changed; beside the game, except for stills.
    void update_light_probes(const PlayerRenderView& view, Float3 sun, const std::array<const RenderEnvironment::Lamp*, 4>& lamps, const CameraFrame& camera) {
        const RenderEnvironment& e = view.environment;
        if (nextProbes_.valid() && nextProbes_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { bakedProbes_ = std::make_unique<IrradianceProbeGrid>(nextProbes_.get()); probeKey_ = nextProbeKey_; ++bakedRevision_; }
        if (nextProbes_.valid() && !view.averageFrames) return;
        const auto field = screenShadows_->field(); if (!field || field->paint.empty()) return;
        render::LightProbeSettings settings; settings.spacing = e.lightProbeMeters; settings.bounces = e.lightProbeBounces;
        render::LightProbeScene scene; scene.sunDirection = unit(e.sunDirection, {0.0F, 1.0F, 0.0F}); scene.sun = sun; scene.sunSpread = std::tan(e.shadowSoftnessRadians);
        const IrradianceProbeGrid place = render::place_light_probes(settings, camera.position);
        std::vector<float> key{static_cast<float>(screenShadows_->field_revision()), place.origin.x, place.origin.y, place.origin.z, settings.spacing, static_cast<float>(settings.bounces), scene.sunDirection.x, scene.sunDirection.y, scene.sunDirection.z, sun.x, sun.y, sun.z,
                               e.skyColor.x, e.skyColor.y, e.skyColor.z, e.groundColor.x, e.groundColor.y, e.groundColor.z};
        for (const auto* l : lamps) {
            if (!(l->strength > 0.0F) || l->atEye) continue; // a lamp in the hand moves with every step
            const auto r = lamp_rows(*l, camera.position, camera.forward); key.insert(key.end(), r.begin(), r.end());
            scene.lamps.push_back({{r[0], r[1], r[2]}, {r[4], r[5], r[6]}, {r[8], r[9], r[10]}, r[3], r[7], r[11]});
        }
        if (key == probeKey_ && bakedProbes_) return;
        for (std::uint32_t r = 0; r < settings.rays; ++r) scene.sky.push_back(sky_.radiance(render::probe_direction(r, settings.rays)));
        auto work = [field, scene = std::move(scene), settings, at = camera.position] { return render::bake_light_probes(*field, scene, settings, at); };
        if (!bakedProbes_ || view.averageFrames) { if (nextProbes_.valid()) nextProbes_.wait(), nextProbes_ = {}; bakedProbes_ = std::make_unique<IrradianceProbeGrid>(work()); probeKey_ = std::move(key); ++bakedRevision_; return; }
        nextProbeKey_ = std::move(key); nextProbes_ = std::async(std::launch::async, std::move(work));
    }

    bool update_local_probe_resources(const PlayerRenderView& view,
                                      std::string* error) {
        const IrradianceProbeGrid* const gridNow = view.localIrradianceGrid != nullptr ? view.localIrradianceGrid : bakedProbes_.get();
        const bool unchanged=view.localProbeRevision==probeSourceRevision_ && bakedRevision_==probeBakedSource_ &&
            gridNow==probeSourceGrid_ &&
            view.localReflectionVolumes.data()==probeSourceVolumes_ &&
            view.localReflectionCaptures.data()==probeSourceCaptures_;
        if(unchanged)return true;
        // Cubemap views can be referenced by multiple queued frames: retire
        // their work before swapping. Nothing is uploaded on steady frames.
        device_->before_reuse();
        // Retire descriptor sets before destroying views they reference.
        // The live renderer normally reclaims these on its next frame,
        // but capture replacement happens before that call.
        for(auto& batch:live_.retiredGroups) {
            for(auto group:batch.groups)
                if(group && !device_->destroy_bind_group(group,error))return false;
        }
        live_.retiredGroups.clear();
        for(auto& existing:localReflectionGpu_)
            if(existing.texture) {
                std::string ignored;
                (void)render::destroy_local_reflection_capture(
                    *device_,existing,&ignored);
            }
        std::vector<ReflectionProbe> selected;
        std::vector<float> maximumMip;
        // Restrict GPU residency to the two highest-priority captured volumes.
        // Region influence / per-pixel priority is evaluated in HLSL.
        std::vector<std::pair<ReflectionProbe,const IblBakeResult*>> available;
        for(const auto& volume:view.localReflectionVolumes) {
            if(!volume.validate())continue;
            for(const auto& resident:view.localReflectionCaptures)
                if(resident.id==volume.id && resident.baked) {
                    available.push_back({volume,resident.baked});
                    break;
                }
        }
        std::sort(available.begin(),available.end(),[](const auto& a,const auto& b) {
            if(a.first.priority!=b.first.priority)
                return a.first.priority>b.first.priority;
            return a.first.id<b.first.id;
        });
        for(const auto& [volume,baked]:available) {
            if(selected.size()>=2U)break;
            render::LocalReflectionCaptureGpu temporary;
            if(!render::upload_local_reflection_capture(
                    *device_,*baked,temporary,error))return false;
            localReflectionGpu_[selected.size()]=temporary;
            selected.push_back(volume);
            maximumMip.push_back(static_cast<float>(temporary.mipLevels-1U));
        }
        const auto packed=render::pack_local_probe_gpu(
            gridNow,selected,maximumMip);
        // No local captures and no valid diffuse grid: send zero header
        // so the pre-existing sky/environment path remains bit-identical.
        localProbeWords_=(packed.irradiance_enabled()||!selected.empty())
            ? packed.words:std::vector<render::ProbeFloat4>{};
        probeSourceRevision_=view.localProbeRevision;
        probeSourceGrid_=gridNow; probeBakedSource_=bakedRevision_;
        probeSourceVolumes_=view.localReflectionVolumes.data();
        probeSourceCaptures_=view.localReflectionCaptures.data();
        ++localProbeGeneration_;
        return true;
    }

    bool create_live(bool palette,std::string* error) {
        render::LiveEnvironmentShaderBytecode bytecode;
        bytecode.materialVertex = copy_bytes(shader_blobs::live_ibl_material_vs());
        bytecode.materialFragment = copy_bytes(palette?shader_blobs::player_foundry_ps():shader_blobs::live_ibl_material_ps());
        livePalette_=palette;
        bytecode.skyboxVertex = copy_bytes(shader_blobs::live_environment_skybox_vs());
        bytecode.skyboxFragment = copy_bytes(shader_blobs::live_environment_skybox_ps());
        bytecode.shadowVertex = copy_bytes(shader_blobs::live_csm_caster_vs());
        bytecode.shadowFragment = copy_bytes(shader_blobs::live_csm_caster_ps());
        return render::create_live_environment_renderer(*device_, lighting_, atlas_, bytecode,
            render::kLiveFrameConstantBytes, rhi::TextureFormat::RGBA16Float, live_, error, {},
            device_->capabilities().debugLabels);
    }

    // The sky light is baked from the environment's sky and ground colours; the live renderer's
    // bind groups reference the IBL textures, so a new sky rebuilds both.
    // Chooses the sky model for this frame (see SkySampler); a new sun elevation is adopted at
    // most every 300 ms so holding the elevation key does not rebuild the atmosphere every frame.
    void update_sky(const RenderEnvironment& environment) {
        sky_.environment = environment;
        sky_.physical = !environment.hdri && environment.skyMode == SkyMode::Physical; sky_.sunShare = weather_.sun; sky_.skyShare = weather_.sky;
        if (!sky_.physical) return;
        const Float3 sun = unit(environment.sunDirection, {0.0F, 1.0F, 0.0F});
        const int elevation = static_cast<int>(std::lround(std::asin(std::clamp(sun.y, -1.0F, 1.0F)) * 57.29578F));
        const auto now = Clock::now();
        if (!skyModelValid_ || (elevation != skyElevationDegrees_ &&
                                std::chrono::duration<double, std::milli>(now - skyModelTime_).count() > 300.0)) {
            skyElevationDegrees_ = elevation;
            skyModelTime_ = now;
            skyModelValid_ = true;
        }
        const float e = static_cast<float>(skyElevationDegrees_) * 0.017453293F;
        sky_.environment.sunDirection = {std::cos(e), std::sin(e), 0.0F};
        const float length = std::sqrt(sun.x * sun.x + sun.z * sun.z);
        sky_.cosAzimuth = length > 1.0e-4F ? sun.x / length : 1.0F;
        sky_.sinAzimuth = length > 1.0e-4F ? sun.z / length : 0.0F;
    }

    // Aerial perspective tables (see player_present_ps.hlsl): rebuilt when the sun elevation,
    // the atmosphere, the camera's altitude band or the view range change.
    bool update_aerial(const PlayerRenderView& view, const RenderEnvironment& environment, std::string* error) {
        presentSky_.aerial = {};
        if (!(environment.aerialPerspectiveScale > 0.0F)) return true;
        const float range = std::clamp(view.camera.farPlane, 100.0F, 20000.0F);
        const float altitude = environment.observerAltitudeMeters + view.camera.position.y;
        const float altitudeBand = std::round(altitude / 25.0F) * 25.0F;
        const std::vector<float> key{static_cast<float>(skyElevationDegrees_), environment.atmosphereRayleighScale,
                                     environment.atmosphereMieScale, environment.atmosphereOzoneScale,
                                     environment.atmosphereMieAnisotropy, environment.atmosphereGroundAlbedo,
                                     environment.observerAltitudeMeters, altitudeBand, range};
        if (key != aerialKey_) {
            const auto model = render::atmosphere_model(sky_.environment);
            if (!model) return true;
            const std::uint32_t width = kAerialSlices * kAerialHeights;
            RadiancePixels transmittance, inscatter;
            for (auto* pixels : {&transmittance, &inscatter})
                pixels->resize(std::size_t(width) * kAerialDistances * 4U, precision_.sky);
            const float pi = std::numbers::pi_v<float>;
            for (std::uint32_t slice = 0; slice < kAerialSlices; ++slice)
                for (std::uint32_t height = 0; height < kAerialHeights; ++height)
                    for (std::uint32_t step = 0; step < kAerialDistances; ++step) {
                        const float azimuth = static_cast<float>(slice) * pi / static_cast<float>(kAerialSlices - 1U);
                        const float y = static_cast<float>(height) / static_cast<float>(kAerialHeights - 1U) * 2.0F - 1.0F;
                        const float horizontal = std::sqrt(std::max(0.0F, 1.0F - y * y));
                        const Float3 direction{horizontal * std::cos(azimuth), y, horizontal * std::sin(azimuth)};
                        const float t = static_cast<float>(step) / static_cast<float>(kAerialDistances - 1U);
                        const auto segment = model->segment(std::max(altitudeBand, 0.0F), direction, range * t * t, 12U);
                        const std::size_t texel = (static_cast<std::size_t>(step) * width + slice * kAerialHeights + height) * 4U;
                        const Float3 tr = step == 0U ? Float3{1.0F, 1.0F, 1.0F} : segment.transmittance;
                        const Float3 in = step == 0U ? Float3{} : segment.inscattered;
                        transmittance.rgb(texel, tr);
                        inscatter.rgb(texel, in);
                    }
            device_->before_reuse();
            if (!device_->write_texture(aerialTransmittance_, 0U, 0U, transmittance.bytes(), transmittance.pitch(width), error) ||
                !device_->write_texture(aerialInscatter_, 0U, 0U, inscatter.bytes(), inscatter.pitch(width), error)) return false;
            aerialKey_ = key;
        }
        constexpr float kPi = std::numbers::pi_v<float>;
        presentSky_.aerial = {1.0F, range, environment.aerialPerspectiveScale, sky_.cosAzimuth};
        const float haze = environment.sunIntensity * weather_.sky * kPi;
        presentSky_.aerialSun = {environment.sunColor.x * haze, environment.sunColor.y * haze, environment.sunColor.z * haze, sky_.sinAzimuth};
        return true;
    }

    bool poll_she_fit(std::string* error) {
        if(!options_.sheGlossyReflections || !lighting_.valid())return true;
        if(pendingSheFit_ &&
           pendingSheFit_->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            std::optional<SheFitResult> fit;
            try { fit=pendingSheFit_->get(); }
            catch(...) { /* fitting failure never breaks the split-sum renderer */ }
            pendingSheFit_.reset();
            if(pendingSheSourceHash_==currentSheSourceHash_) {
                if(fit && fit->coefficients.validate()) {
                    // The fit never mutates GPU state. Swap its completed result
                    // only when all previously submitted draws have retired.
                    device_->before_reuse();
                    if(!render::update_environment_she_probe(
                           *device_, &fit->coefficients, lighting_, error))return false;
                } else {
                    sheFitFailedForSky_=true; // avoid per-frame failed recomputation
                }
            }
        }
        if(!pendingSheFit_ && !lighting_.sheEnabled && !sheFitFailedForSky_ &&
           !sheSourceRadiance_.texels.empty()) {
            pendingSheSourceHash_=currentSheSourceHash_;
            const EnvironmentCube source=sheSourceRadiance_;
            pendingSheFit_.emplace(std::async(std::launch::async,[source]() {
                SheBakeSettings settings;
                settings.trainingSamples=768U;
                settings.ggxSamplesPerTrainingPoint=64U;
                settings.regularization=0.001F;
                return bake_she_probe(source,settings);
            }));
        }
        return true;
    }

    void drop_world() {
        std::string ignored;
        if (worldView_) (void)device_->destroy_texture_view(worldView_,&ignored);
        if (worldTexture_) (void)device_->destroy_texture(worldTexture_,&ignored);
        worldView_={}; worldTexture_={};
    }

    // The small, energy-filtered GI table is too coarse for camera rays.
    // Keep the original resolution for presentation, including XeSS input.
    bool upload_world(const Hdri* world,std::string* error) {
        drop_present_groups();
        drop_world();
        if (world) {
            const auto& image=world->image();
            rhi::TextureDesc desc;
            desc.format=precision_.sky;
            desc.width=image.width; desc.height=image.height;
            desc.usage=rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination;
            desc.initialState=ResourceState::ShaderRead;
            desc.debugName="HDR world background";
            worldTexture_=device_->create_texture(desc,error);
            if (!worldTexture_) return false;
            worldView_=device_->create_texture_view({worldTexture_,0U,1U,0U,1U,desc.debugName},error);
            if (!worldView_) return false;
            RadiancePixels pixels;
            pixels.resize(image.pixels.size()*4U,desc.format);
            for (std::size_t i=0;i<image.pixels.size();++i) pixels.rgb(4*i,image.pixels[i]);
            if (!device_->write_texture(worldTexture_,0U,0U,pixels.bytes(),pixels.pitch(image.width),error))
                return false;
        }
        cloudKey_.clear();
        return make_present_groups(error);
    }

    bool ensure_environment(const RenderEnvironment& environment, std::string* error) {
        update_sky(environment);
        const bool physical = sky_.physical;
        std::vector<float> key{environment.skyColor.x, environment.skyColor.y, environment.skyColor.z,
                               environment.groundColor.x, environment.groundColor.y, environment.groundColor.z,
                               physical ? 1.0F : 0.0F, environment.studioLamps && !physical ? environment.lightBox ? 3.0F : environment.jewelLamps ? 2.0F : 1.0F : 0.0F, environment.studioLamps && !physical ? environment.studioLevel : 1.0F};
        if (physical) {
            // The physical sky depends on the sun, the atmosphere and the observer: sample it.
            static constexpr std::array<Float3, 7> kProbes{{{0.0F, 1.0F, 0.0F}, {1.0F, 0.3F, 0.0F}, {-1.0F, 0.1F, 0.4F},
                                                              {0.2F, 0.05F, -1.0F}, {0.5F, 0.6F, 0.5F}, {0.0F, -1.0F, 0.0F},
                                                              {0.7F, 0.0F, -0.7F}}};
            for (const Float3& probe : kProbes) {
                const Float3 d = unit(probe, {0.0F, 1.0F, 0.0F});
                const Float3 radiance = sky_.radiance(d);
                key.insert(key.end(), {radiance.x, radiance.y, radiance.z});
            }
            const Float3 sunLight = sky_.sun_light();
            key.insert(key.end(), {sunLight.x, sunLight.y, sunLight.z, environment.sunDisc});
        }
        if (bakedHdri_ != environment.hdri || skyKey_.empty()) {
            historyValid_=aaHasHistory_=false;
            ++worldRevision_;
        }
        key.push_back(float(worldRevision_));
        if (lighting_.valid() && bakedHdri_ == environment.hdri && key == skyKey_) return poll_she_fit(error);
        device_->before_reuse();
        const bool studio = environment.hdri || (environment.studioLamps && !physical), sameSize = studio == bakedStudio_;
        const EnvironmentLightingAsset asset = sky_environment_asset(sky_, studio);
        // A new sky (the sun moved, ...) rewrites the baked cubes in place: the live renderer's
        // pipelines and bind groups keep pointing at the same textures.
        if (lighting_.valid() && live_.valid() && sameSize) {
            std::string refreshError;
            if (!render::refresh_environment_lighting(*device_, asset, lighting_, &refreshError)) {
                set_error(error, refreshError);
                return false;
            }
        } else {
            if (live_.valid() && !render::destroy_live_environment_renderer(*device_, live_, error)) return false;
            // Studio lamps have cubes of another size. Passes still hold the ones of the frames before, so both are kept, not replaced
            if (!sameSize) std::swap(lighting_, otherLighting_);
            bakedStudio_ = studio; // only once lighting_ holds this size, so a failed destroy above can be retried
            if (lighting_.valid()) { if (!render::refresh_environment_lighting(*device_, asset, lighting_, error)) return false; }
            else if (!render::upload_environment_lighting(*device_, asset, lighting_, error)) return false;
        }
        if ((physical || environment.hdri) && !upload_sky_tables(error)) return false;
        if ((environment.hdri!=bakedHdri_ || (skyKey_.empty() && !presentGroup_)) && !upload_world(environment.hdri.get(),error)) {
            skyKey_.clear();
            return false;
        }
        if(options_.sheGlossyReflections) {
            sheSourceRadiance_=asset.sourceRadiance;
            currentSheSourceHash_=environment_radiance_hash(sheSourceRadiance_);
            sheFitFailedForSky_=false;
        }
        bakedHdri_ = environment.hdri;
        skyKey_ = std::move(key);
        return poll_she_fit(error);
    }

    // Equirectangular radiance (by direction) and irradiance (by normal) tables of the physical sky.
    bool upload_sky_tables(std::string* error) {
        const auto fill = [&](std::uint32_t w, std::uint32_t h, bool irradiance, rhi::TextureHandle texture) {
            RadiancePixels texels; texels.resize(std::size_t(w) * h * 4U, precision_.sky);
            for (std::uint32_t y = 0; y < h; ++y)
                for (std::uint32_t x = 0; x < w; ++x) {
                    const float phi = ((static_cast<float>(x) + 0.5F) / static_cast<float>(w) - 0.5F) * 2.0F * std::numbers::pi_v<float>;
                    const float theta = (static_cast<float>(y) + 0.5F) / static_cast<float>(h) * std::numbers::pi_v<float>;
                    const Float3 d{std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
                    const Float3 value = irradiance ? sky_.irradiance(d) :
                        sky_.environment.hdri ? sky_.environment.hdri->filtered(d) : sky_.radiance(d);
                    texels.rgb((std::size_t(y) * w + x) * 4U, value);
                }
            return device_->write_texture(texture, 0U, 0U, texels.bytes(), texels.pitch(w), error);
        };
        return fill(kSkyWidth, kSkyHeight, false, skyRadianceTexture_) &&
               fill(kSkyIrradianceWidth, kSkyIrradianceHeight, true, skyIrradianceTexture_);
    }

    struct VisualLod {
        VisualVoxelCache cache;
        GameRenderObject visual;
        std::uint64_t lastFrame{};
    };
    std::unordered_map<GameObjectId,VisualLod> visualLods_;

    const GameRenderObject& select_voxel(const GameRenderObject& obj, Float3 cell,
                                         const CameraFrame& camera, float fov,
                                         const std::optional<CameraFrame>& other, float otherFov) {
        if (!(options_.inverseVoxelPixels>0) || obj.crystals || obj.voxels->bricks().empty()) return obj;
        const auto box=obj.voxels->occupied_bounds();
        if (!box.valid) return obj;
        const Float3 lo{float(box.minimum.x)*cell.x,float(box.minimum.y)*cell.y,float(box.minimum.z)*cell.z};
        const Float3 hi{(float(box.maximum.x)+1)*cell.x,(float(box.maximum.y)+1)*cell.y,(float(box.maximum.z)+1)*cell.z};
        const auto center=transform_point(obj.transform,{(lo.x+hi.x)*.5F,(lo.y+hi.y)*.5F,(lo.z+hi.z)*.5F});
        const auto extent=vsub(hi,lo);
        const float pitch=std::max({cell.x,cell.y,cell.z});
        // Use the closest possible surface and allow one source cell of proxy growth on each axis.
        const float radius=.5F*std::sqrt(vdot(extent,extent))+1.733F*pitch;
        const bool wasFar=visualLods_.contains(obj.id);
        const float threshold=options_.inverseVoxelPixels*(wasFar ? 1.2F : 1.F);
        const auto farEnough=[&](const CameraFrame& eye,float verticalFov) {
            const float depth=vdot(vsub(center,eye.position),eye.forward)-radius;
            if (!(depth>eye.nearPlane && pitch>0 && verticalFov>0 && verticalFov<3.142F)) return false;
            return pitch*float(height_)/(2*depth*std::tan(.5F*verticalFov))<=threshold;
        };
        if (!farEnough(camera,fov) || (other && !farEnough(*other,otherFov))) return obj;
        for (const auto& material:obj.materials)
            if (material_is_refractive(material)) return obj;
        auto& lod=visualLods_[obj.id];
        lod.lastFrame=frameIndex_;
        stats_.voxelLodBricks+=lod.cache.update(*obj.voxels);
        ++stats_.voxelLodInstances;
        lod.visual=obj;
        lod.visual.voxels=&lod.cache.proxy();
        lod.visual.voxelSizeMeters=2*(obj.voxelSizeMeters>0 ? obj.voxelSizeMeters : kDefaultMetersPerVoxel);
        lod.visual.sharedShape=0;
        return lod.visual;
    }

    VoxelMesh* voxel_mesh(const GameRenderObject& object, Float3 cell, std::string* error) {
        // Copies of one shape that nothing has changed yet share one mesh
        const bool shared = object.sharedShape != 0U;
        if (shared) if (const auto known = sharedVoxelMeshes_.find(object.sharedShape); known != sharedVoxelMeshes_.end() && known->second.mirror &&
                known->second.cell.x == cell.x && known->second.cell.y == cell.y && known->second.cell.z == cell.z) { known->second.lastFrame = frameIndex_; return &known->second; }
        std::span<const VoxelMaterialDefinition> materials = object.materials;
        if (materials.empty()) materials = default_palette();
        // A caller may edit a material in place without changing the table address.
        // Reuse the asset's canonical material hashing, including extended material fields.
        CookedPolygonAsset materialKey;
        if (!object.materials.empty()) materialKey.materials.assign(materials.begin(), materials.end());
        const std::uint64_t materialHash = object.materials.empty() ? 0U : polygon_asset_content_hash(materialKey);
        auto& mesh = shared ? sharedVoxelMeshes_[object.sharedShape] : voxelMeshes_[object.id];
        mesh.lastFrame = frameIndex_;
        const bool stale = !mesh.mirror || mesh.object != object.voxels || mesh.revision != object.voxels->revision() ||
                           mesh.cell.x != cell.x || mesh.cell.y != cell.y || mesh.cell.z != cell.z ||
                           mesh.materials != materials.data() || mesh.materialCount != materials.size() ||
                           mesh.materialHash != materialHash;
        if (!stale) return &mesh;
        const std::uint64_t previousHash = mesh.asset.contentHash;
        render::VoxelSurfaceMeshOptions options;
        options.cellSizeMeters = cell;
        options.objectId = object.id;
        if (!shared && (options_.inverseVoxelPixels>0 || (virtual_features() & VoxelPages))) options.cache=&mesh.surfaceCache;
        auto previous=std::move(mesh.asset);
        mesh.object=nullptr;
        if (!render::build_voxel_surface_mesh(*object.voxels, materials, options, mesh.asset, nullptr, error))
            return nullptr;
        if (options.cache && (virtual_features() & VoxelPages) && env_is_one("DVE_RENDER_AUDIT"))
            std::fprintf(stderr,"virtual bricks=%zu dirty=%zu\n",options.cache->entries.size(),options.cache->rebuilt);
        if (previousHash != 0U && previousHash != mesh.asset.contentHash) forget_asset(previousHash);
        if (!mesh.mirror) mesh.mirror = std::make_unique<render::MeshRhiMirror>(*device_);
        if (!mesh.asset.vertices.empty() && !mesh.mirror->upload(mesh.asset, error, options.cache ? &previous : nullptr)) return nullptr;
        mesh.object = object.voxels;
        mesh.revision = object.voxels->revision();
        mesh.cell = cell;
        mesh.materials = materials.data();
        mesh.materialCount = materials.size();
        mesh.materialHash = materialHash;
        return &mesh;
    }

    struct LodHistory {
        const CookedPolygonAsset* base{};
        std::uint64_t hash{};
        render::PolygonLodChoice choice{};
        std::uint64_t lastFrame{};
    };

    const CookedPolygonAsset* select_polygon(const GameRenderObject& object, const CameraFrame& camera,
                                            float verticalFov) {
        if (object.polygonLods.empty() || object.rigRestMesh || object.crystals) return object.polygon;
        const auto& bounds = object.polygon->bounds;
        const Float3 center = transform_point(object.transform, {
            (bounds.minimum.x + bounds.maximum.x) * 0.5F,
            (bounds.minimum.y + bounds.maximum.y) * 0.5F,
            (bounds.minimum.z + bounds.maximum.z) * 0.5F});
        const auto half = vsub(bounds.maximum, bounds.minimum);
        const float radius = 0.5F * std::sqrt(vdot(half,half));
        const float depth = vdot(vsub(center,camera.position),camera.forward);
        if (!std::isfinite(radius) || !std::isfinite(depth) || depth <= camera.nearPlane + radius)
            return object.polygon;
        const float diameter = radius * float(height_) /
            (depth * std::tan(0.5F * std::clamp(verticalFov, 0.001F, 3.1F)));
        auto& history = polygonLods_[object.id];
        const bool same = history.base == object.polygon && history.hash == object.polygon->contentHash;
        const auto choice = render::choose_polygon_lod(object.polygon, object.polygonLods, diameter,
                                                       same ? history.choice : render::PolygonLodChoice{});
        history = {object.polygon, object.polygon->contentHash, choice, frameIndex_};
        // Pin already resident sibling levels while the object remains visible.
        // Only touch a cache entry after matching its current content.
        for (const auto& level : object.polygonLods) {
            if (!level.asset) continue;
            const auto cached = polygonMeshes_.find(mesh_key(*level.asset));
            if (cached != polygonMeshes_.end() && cached->second.contentHash == level.asset->contentHash)
                cached->second.lastFrame = frameIndex_;
        }
        return choice.asset;
    }

    // What the materials of a mesh with its pictures bound to it are kept under. A bent mesh stands for the one it was bent
    // from, so characters of one model share their pictures, whichever pose each of them is seen in first.
    static std::uint64_t bound_content_hash(const CookedPolygonAsset& asset, CookedPolygonAsset& bound) {
        if (asset.deformation == 0U) return polygon_asset_content_hash(bound);
        std::vector<PolygonVertex> pose; pose.swap(bound.vertices);
        const PolygonBounds bounds = std::exchange(bound.bounds, PolygonBounds{});
        const std::uint64_t pictures = polygon_asset_content_hash(bound);
        bound.vertices.swap(pose); bound.bounds = bounds;
        return pictures ^ (asset.contentHash * 0x9E3779B97F4A7C15ULL);
    }

    // What clustering this mesh should have right now: 0 = none, 1 = rigid
    // contiguous ranges, >=2 = DirectXMesh with budget/cones folded in.
    // Permanent ineligibility (culling off, no indirect/compute support, no
    // cull shaders) is part of the key, so no clustering work is spent when
    // GPU culling can never run; transient states (traced light, glass in
    // frame) are not, since cached meshlets are reused when culling returns.
    std::uint64_t cluster_key(const CookedPolygonAsset& asset) const {
        if (!options_.skipHidden || asset.deformation || asset.indices.size() <= 192U) return 0;
        const auto caps = device_->capabilities();
        if (!caps.maxIndexedIndirectCount || caps.maxComputeInvocations < 256U) return 0;
        if (shader_blobs::player_hiz_build_cs().empty() ||
            shader_blobs::player_cull_indirect_cs().empty()) return 0;
        const char* backend = std::getenv("DVE_MESHLETS");
        // Automatic culling measures the Meshlets mode, so clusters must be
        // built for it even though DVE_GPU_CULL is "auto", not "1"; without
        // an explicit backend it attempts DirectXMesh where available and
        // falls back to rigid ranges (rebuild_clusters).
        const bool automatic = automaticVisibility();
        if ((!automatic && !env_is_one("DVE_GPU_CULL")) ||
            (backend && std::strcmp(backend, "1") && std::strcmp(backend, "dx")) ||
            (!backend && !automatic)) return 0;
#if defined(_WIN32) && defined(_MSC_VER)
        if ((backend && !std::strcmp(backend, "dx")) || (!backend && automatic)) {
            const auto budget = cluster_budget(asset);
            return 2ULL | (std::uint64_t(budget.vertices) << 8U) |
                   (std::uint64_t(budget.triangles) << 24U) |
                   (env_is_one("DVE_MESHLET_CONES") ? (1ULL << 40U) : 0ULL);
        }
#endif
        return 1;
    }

    // (Re)build meshlets for `want`. The original index buffer stays
    // resident, so dropping clusters needs no restore upload. A failed
    // clustered upload degrades to unclustered drawing instead of losing
    // the mesh; clusterKey still records `want` so it is not retried until
    // the key changes.
    bool rebuild_clusters(PolygonMesh& mesh, const CookedPolygonAsset& asset,
                          std::uint64_t want, std::string* error) {
        ++stats_.meshletClusterBuilds;
        mesh.meshlets.clear();
        mesh.reordered = false;
        if (want >= 2ULL) {
            const auto budget = cluster_budget(asset);
            std::vector<std::uint32_t> indices;
            if (directx_clusters(asset, budget, env_is_one("DVE_MESHLET_CONES"),
                                 mesh.meshlets, indices)) {
                std::string ignored;
                if (mesh.mirror->upload_clusters(indices, error ? error : &ignored)) {
                    mesh.reordered = true;
                    usedDirectXMesh_ = true;
                    if (env_is_one("DVE_GPU_CULL_STATS"))
                        std::fprintf(stderr, "[DirectXMesh] %ux%u triangles=%zu\n",
                                     budget.vertices, budget.triangles, indices.size() / 3);
                    return true;
                }
                mesh.meshlets.clear();
                if (error) error->clear();
            }
        }
        if (want != 0ULL) (void)rigid_clusters(asset, mesh.meshlets);
        return true;
    }

    PolygonMesh* polygon_mesh(const CookedPolygonAsset& asset, std::string* error) {
        auto& mesh = polygonMeshes_[mesh_key(asset)];
        mesh.lastFrame = frameIndex_;
        const bool compatible = mesh.mirror && mesh.contentHash == asset.contentHash;
        const std::uint64_t want = cluster_key(asset);
        if (compatible && mesh.deformation == asset.deformation) {
            // Steady state: no re-clustering. Only an env/eligibility change
            // rebuilds, and that needs no vertex re-upload.
            if (!asset.deformation && mesh.clusterKey != want) {
                if (!rebuild_clusters(mesh, asset, want, error)) return nullptr;
                mesh.clusterKey = want;
            }
            return &mesh;
        }
        const auto start = traceFrames_ ? Clock::now() : Clock::time_point{};
        const auto before = mesh.mirror ? mesh.mirror->stats().uploadedBytes : 0;
        if (compatible) {
            // Another pose of the same mesh: its materials and pictures stay where they are
            if (mesh.bound) { mesh.bound->vertices = asset.vertices; mesh.bound->bounds = asset.bounds; mesh.bound->deformation = asset.deformation; }
            if (!mesh.mirror->upload_vertices(mesh.bound ? *mesh.bound : asset, error)) return nullptr;
            mesh.deformation = asset.deformation;
        } else {
            if (mesh.contentHash != 0U) forget_polygon_materials(mesh);
            if (!mesh.mirror) mesh.mirror = std::make_unique<render::MeshRhiMirror>(*device_);
            mesh.bound.reset();
            if (std::any_of(asset.materials.begin(), asset.materials.end(), [](const VoxelMaterialDefinition& m) {
                    return m.baseColorMap || m.ormMap || m.emissiveMap || m.normalMap;
                })) {
                auto copy = std::make_unique<CookedPolygonAsset>(asset);
                if (render::bind_voxel_texture_maps(*copy)) {
                    copy->contentHash = bound_content_hash(asset, *copy);
                    mesh.bound = std::move(copy);
                }
            }
            if (!mesh.mirror->upload(mesh.bound ? *mesh.bound : asset, error)) return nullptr;
            mesh.contentHash = asset.contentHash;
            mesh.deformation = asset.deformation;
        }
        // A pose of the same mesh keeps its meshlets: they are built from the
        // rigid topology/bounds, and want is 0 while deformed, so a return
        // to the rigid pose reuses them instead of re-clustering.
        if (!(compatible && (asset.deformation || mesh.clusterKey == want))) {
            if (!rebuild_clusters(mesh, asset, want, error)) return nullptr;
            mesh.clusterKey = want;
        }
        if (traceFrames_) {
            ++stats_.trace.polygonUploads;
            stats_.trace.polygonBytes += mesh.mirror->stats().uploadedBytes - before;
            stats_.trace.polygonMs += milliseconds_since(start);
        }
        return &mesh;
    }

    // Objects with see-through crystals: the solid part is drawn as usual, the clear part here only casts a shadow and
    // is added by draw_crystals(). False: draw the object the ordinary way.
    bool add_crystal_object(const GameRenderObject& object, Float3 cell, std::span<const VoxelMaterialDefinition> materials) {
        if (object.crystals == nullptr || crystalsFailed_) return false;
        if (!crystals_) { crystals_ = std::make_unique<CrystalPass>(*device_); crystals_->begin_frame(); }
        const auto matrix = rigid_matrix(object.transform);
        std::string why;
        // Pictures that are kept or compared must not depend on how fast the driver is
        const bool wait = options_.captureFrames || options_.surface.kind == platform::NativeSurfaceKind::Unavailable;
        const bool guide = options_.denoiser != nullptr && options_.temporalAntiAliasing;
        const rhi::PipelineBuildState state = crystals_->prepare(wait, guide, *object.crystals, &why);
        if (state == rhi::PipelineBuildState::Building) return false;
        CrystalPass::Split* split = state == rhi::PipelineBuildState::Failed ? nullptr : crystals_->split(object, cell, matrix, materials, &why);
        if (split == nullptr) {
            std::fprintf(stderr, "dve_player: clear crystals are drawn opaque: %s\n", why.c_str());
            crystalsFailed_ = true;
            return false;
        }
        for (const CrystalPass::Mesh* mesh : {&split->opaque, &split->caster}) {
            if (mesh->asset.vertices.empty() || (mesh == &split->caster && !object.crystals->shadow)) continue;
            render::LivePolygonDraw draw{mesh->mirror.get(), &mesh->asset, 1U};
            draw.objectToWorld = matrix; draw.heatCelsius = object.heatCelsius;
            draw.castsShadow = true;
            draw.shadowOnly = mesh == &split->caster;
            draws_.push_back(draw);
            sceneInstances_.push_back({&mesh->asset, matrix, nullptr, {}, object.id, !draw.shadowOnly});
        }
        return true;
    }

    bool draw_crystals(const PlayerRenderView& view, const CameraFrame& camera, std::span<const std::byte> constants, std::string* error, bool guide = false) {
        CrystalPass::Frame frame;
        frame.guide = guide;
        frame.color = hdr_;
        frame.depth = depth_;
        frame.colorView = hdrView_;
        frame.depthView = depthView_;
        frame.width = width_;
        frame.height = height_;
        frame.liveConstants = constants;
        frame.viewProjection = camera.viewProjection;
        frame.inverseViewProjection = invert(camera.viewProjection);
        frame.camera = camera.position;
        frame.verticalFieldOfViewRadians = view.camera.verticalFieldOfViewRadians;
        frame.lighting = &lighting_;
        frame.shadows = &atlas_;
        frame.sampler = depthSampler_;
        frame.triangle = triangleIndices_;
        frame.blackLight = black_light_rows(view.environment.blackLight, camera.position, camera.forward); frame.lamps = lamps_; frame.band = band_; frame.bandMore = bandMore_;
        if (foliage_ && view.vegetation != nullptr) frame.rings = foliage_->rings(*view.vegetation, camera.position, view.vegetationSeconds);
        return crystals_->draw(frame, error);
    }

    // Material descriptor tables are keyed by asset content hash: drop entries for assets that
    // no longer exist (re-meshed voxels, despawned objects) so they do not accumulate.
    void forget_asset(std::uint64_t contentHash) {
        if (!live_.valid()) return;
        if (traceFrames_) ++stats_.trace.invalidations;
        std::string ignored;
        if (live_.mainMaterials) (void)live_.mainMaterials->invalidate_asset(contentHash, &ignored);
        if (live_.shadowMaterials) (void)live_.shadowMaterials->invalidate_asset(contentHash, &ignored);
    }

    // Characters of one model share the materials of the mesh they were bent from
    void forget_polygon_materials(const PolygonMesh& mesh) {
        const auto key = [](const PolygonMesh& m) { return m.bound ? m.bound->contentHash : m.contentHash; };
        const std::uint64_t hash = key(mesh);
        for (const auto& [asset, other] : polygonMeshes_) if (&other != &mesh && other.mirror && key(other) == hash) return;
        forget_asset(hash);
    }

    void prune_caches() {
        std::erase_if(visualLods_, [this](const auto& item) { return item.second.lastFrame != frameIndex_; });
        std::erase_if(polygonLods_, [this](const auto& item) { return item.second.lastFrame != frameIndex_; });
        bool idle = false;
        if (crystals_) for (const std::uint64_t hash : crystals_->prune()) forget_asset(hash);
        // A shared shape is kept a while after its last copy went out of the picture
        for (const auto& [meshes, keep] : {std::pair{&voxelMeshes_, 0ULL}, std::pair{&sharedVoxelMeshes_, 600ULL}})
            for (auto it = meshes->begin(); it != meshes->end();) {
                if (it->second.lastFrame + keep >= frameIndex_) { ++it; continue; }
                if (!idle) { device_->before_reuse(); idle = true; }
                forget_asset(it->second.asset.contentHash);
                it = meshes->erase(it);
            }
        for (auto it = polygonMeshes_.begin(); it != polygonMeshes_.end();) {
            if (it->second.lastFrame == frameIndex_) { ++it; continue; }
            if (!idle) { device_->before_reuse(); idle = true; }
            forget_polygon_materials(it->second);
            it = polygonMeshes_.erase(it);
        }
    }

    rhi::GraphicsPipelineHandle screen_pipeline(rhi::TextureFormat format, const char* name, std::span<const std::byte> fragment, std::string* error, rhi::BlendMode blend = rhi::BlendMode::Opaque) {
        rhi::GraphicsPipelineDesc desc;
        desc.debugName = name;
        desc.vertexBytecode = copy_bytes(shader_blobs::player_present_vs());
        desc.fragmentBytecode = copy_bytes(fragment);
        desc.bindGroupLayouts = {presentLayout_};
        desc.colorFormat = format;
        desc.depthFormat = std::nullopt;
        desc.cullMode = rhi::CullMode::Disabled;
        desc.depthTest = false;
        desc.depthWrite = false;
        desc.blend = blend;
        return device_->create_graphics_pipeline(desc, error);
    }

    // Which fields a sky is made of, if any (ShapeSky and DeckKind in shaders/common/sky_shapes.hlsli). Closed decks are painted until the camera nears them.
    struct Shaped { CloudFormation formation; std::uint32_t seed; bool operator==(const Shaped&) const = default; };
    static std::optional<Shaped> formation_of(const Sky& sky, float eye) noexcept {
        const auto kind = kind_of(sky, eye); return kind ? std::optional<Shaped>{{*kind, weather_seed(sky.dials)}} : std::nullopt;
    }
    static bool fields_of(::rtp::atmo::WeatherPreset preset, const WeatherSettings& dials) noexcept {
        using ::rtp::atmo::WeatherPreset;
        return dials.shapes > 0.5F && (preset == WeatherPreset::SunsetTower || preset == WeatherPreset::SilverTower || preset == WeatherPreset::CloudSea || preset == WeatherPreset::GoldenCloudSea || preset == WeatherPreset::Anvil ||
                                       preset == WeatherPreset::Lenticular || preset == WeatherPreset::Virga);
    }
    static std::optional<CloudFormation> kind_of(const Sky& sky, float eye) noexcept {
        return sky.preset ? weather_formation(*sky.preset,sky.dials,eye) : std::nullopt;
    }
    static float cloud_sun_height(const Sky& sky, Float3 toSun) noexcept {
        return weather_sun_height(*sky.preset,toSun);
    }
    bool write_shape(std::size_t which, const std::vector<float>& values, std::array<std::uint32_t, 3> size, const char* name, std::string* error) {
        RadiancePixels texels; texels.resize(values.size(), precision_.clouds);
        for (std::size_t i=0; i<values.size(); ++i) texels.write(i, values[i]);
        return write_shape(which, texels, size, name, error);
    }
    bool write_shape(std::size_t which, const RadiancePixels& texels, std::array<std::uint32_t, 3> size, const char* name, std::string* error) {
        Shape& shape = shapes_[which]; std::string ignored;
        if (shape.size != size) {
            if (shape.view) (void)device_->destroy_texture_view(shape.view, &ignored);
            if (shape.texture) (void)device_->destroy_texture(shape.texture, &ignored);
            shape = {};
            rhi::TextureDesc desc; desc.dimension = rhi::TextureDimension::Texture3D; desc.format = precision_.clouds;
            desc.width = size[0]; desc.height = size[1]; desc.depth = size[2];
            desc.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination; desc.initialState = ResourceState::ShaderRead; desc.debugName = name;
            if (!(shape.texture = device_->create_texture(desc, error)) || !(shape.view = device_->create_texture_view({shape.texture, 0U, 1U, 0U, 1U, name}, error))) return false;
            shape.size = size;
        }
        return device_->write_texture(shape.texture, 0U, 0U, texels.bytes(), texels.pitch(size[0]), error);
    }
    // Two formations stand on top of each other in one texture, so that one sky can turn into another.
    void into_slot(RadiancePixels& both, std::size_t slot, const std::vector<float>& one, std::size_t across, std::size_t high) {
        const std::size_t layer = across * high * 4U; both.resize(2U * layer * across, precision_.clouds);
        for (std::size_t k = 0; k < across; ++k) for (std::size_t i = 0; i < layer; ++i) both.write((2U * k + slot) * layer + i, one[k * layer + i]);
    }
    [[nodiscard]] float slot_of(const Sky& sky, float eye) const noexcept {
        const auto wanted = formation_of(sky, eye); if (!wanted) return 0.0F;
        return slots_[0].formation == wanted ? 1.0F : slots_[1].formation == wanted ? 2.0F : 0.0F;
    }
    // Empty ones stand in until a sky first asks for fields
    bool ensure_no_shapes(std::string* error) {
        if (!shapesSampler_) { rhi::SamplerDesc linear; linear.debugName = "player cloud fields sampler"; if (!(shapesSampler_ = device_->create_sampler(linear, error))) return false; }
        for (std::size_t i = 0; i < 3U; ++i) if (!shapes_[i].view && !write_shape(i, std::vector<float>{4.0F, 0.0F, 0.0F, 0.0F}, {1U, 1U, 1U}, "player cloud fields, none", error)) return false;
        return true;
    }
    // The fields (cloud_shapes.hpp) of the sky that is and of the one it turns from, each baked when it is first asked for.
    // The light in them is baked again when the sun has moved by some degrees.
    bool ensure_shapes(Float3 toSun, float eye, std::string* error) {
        std::array<const Sky*, 2> skies{&sky_now_, turning() ? &sky_past_ : nullptr}; bool shapesNew = false, lightNew = false;
        const auto wanted = formation_of(sky_now_, eye);
        for (const Sky* sky : skies) {
            if (sky == nullptr) continue;
            const auto formation = formation_of(*sky, eye); if (!formation || (sky != &sky_now_ && formation == wanted)) continue;
            std::size_t slot = slots_[0].formation == formation ? 0U : slots_[1].formation == formation ? 1U : 2U;
            if (slot == 2U) slot = !slots_[0].formation || (slots_[1].formation && sky == &sky_now_ && !(turning() && slots_[0].formation == formation_of(sky_past_, eye))) || (sky != &sky_now_ && slots_[1].formation == wanted) ? 0U : 1U;
            Slot& s = slots_[slot]; auto baked = std::find_if(bakedFields_.begin(), bakedFields_.end(), [&](const auto& b) { return b.first == *formation; });
            if (baked == bakedFields_.end()) { // keep only the 2 active sky formation slots resident
                if (bakedFields_.size() >= 2U) bakedFields_.pop_front();
                bakedFields_.emplace_back(*formation, make_cloud_field(formation->formation, 0U, formation->seed)); baked = std::prev(bakedFields_.end());
            }
            const std::vector<float>& field = baked->second;
            if (s.formation != formation) { into_slot(fieldTexels_, slot, field, kCloudFieldAcross, kCloudFieldHigh); s = {formation, {}}; shapesNew = true; }
            const float height = cloud_sun_height(*sky, toSun);
            const std::array<int, 2> light{static_cast<int>(std::lround(std::atan2(toSun.z, toSun.x) * 57.29578F / 3.0F)) + 1000, static_cast<int>(std::lround(std::atan(height) * 57.29578F / 2.0F))};
            if (s.light != light) { into_slot(sunTexels_, slot, make_cloud_sun(field, weather_sun_way(toSun, height)), kCloudSunAcross, kCloudSunHigh); s.light = light; lightNew = true; }
        }
        if (!shapesNew && !lightNew) return true;
        device_->before_reuse(); cloudKey_.clear();
        const bool first = shapes_[0].size[0] == 1U; if (first) drop_present_groups();
        if (first && !write_shape(1U, make_cloud_noise(), {kCloudFieldAcross, kCloudFieldHigh, kCloudFieldAcross}, "player cloud noise", error)) return false;
        if (shapesNew && !write_shape(0U, fieldTexels_, {kCloudFieldAcross, 2U * kCloudFieldHigh, kCloudFieldAcross}, "player cloud field", error)) return false;
        if (!write_shape(2U, sunTexels_, {kCloudSunAcross, 2U * kCloudSunHigh, kCloudSunAcross}, "player cloud light", error)) return false;
        return !first || make_present_groups(error);
    }
    void drop_shapes() {
        std::string ignored;
        for (Shape& shape : shapes_) {
            if (shape.view) (void)device_->destroy_texture_view(shape.view, &ignored);
            if (shape.texture) (void)device_->destroy_texture(shape.texture, &ignored);
            shape = {};
        }
        slots_ = {};
        bakedFields_.clear();
        fieldTexels_ = {};
        sunTexels_ = {};
    }

    void drop_present_groups() {
        std::string ignored;
        for (auto* g : {&presentGroup_, &composeGroup_, &finishedGroups_[0], &finishedGroups_[1], &cloudGroups_[0], &cloudGroups_[1], &cloudGroups_[2], &cloudGroups_[3]}) { if (*g) (void)device_->destroy_bind_group(*g, &ignored); *g = {}; }
    }
    // Anew whenever the shadow atlas or the picture of the sky is another one. Those of a finished picture follow when they are needed.
    bool make_present_groups(std::string* error) {
        if (presentGroup_) device_->before_reuse();
        drop_present_groups();
        if (!ensure_no_shapes(error)) return false;
        const rhi::TextureViewHandle overView = rtpView_ ? rtpView_ : rcDummyView_;
        presentGroup_ = present_group(hdrView_, presentConstants_, overView, error);
        composeGroup_ = present_group(hdrView_, composeConstants_, overView, error);
        if (!presentGroup_ || !composeGroup_) return false;
        if (cloudView_) for (std::size_t i = 0; i < cloudGroups_.size(); ++i)
            if (!(cloudGroups_[i] = present_group(hdrView_, cloudConstants_[i % 3U], overView, error, i == 0U ? cloudView_ : i == 2U ? cloudWorkView_ : overView))) return false;
        return true;
    }

    // What a drawn sky needs is made when the first one is asked for.
    bool ensure_clouds(std::string* error) {
        if (!cloudPipeline_) cloudPipeline_ = screen_pipeline(precision_.clouds, "player clouds", shader_blobs::player_cloud_ps(), error);
        if (!cloudOverPipeline_) cloudOverPipeline_ = screen_pipeline(precision_.clouds, "player clouds that fade in", shader_blobs::player_cloud_ps(), error, rhi::BlendMode::Alpha);
        if (!cloudPipeline_ || !cloudOverPipeline_) return false;
        if (cloudView_) return true;
        const std::uint32_t part = options_.halfResolutionClouds ? 2U : 1U;
        cloudWidth_ = (width_ + part - 1U) / part; cloudHeight_ = (height_ + part - 1U) / part;
        if (env_is_one("DVE_RENDER_AUDIT"))
            std::fprintf(stderr, "precision-cloud cache=%ux%u bits=%u\n",cloudWidth_,cloudHeight_,Precision::bits(precision_.clouds));
        const auto picture = [&](const char* name, rhi::TextureHandle& texture, rhi::TextureViewHandle& view) {
            rhi::TextureDesc desc;
            desc.format = precision_.clouds; desc.width = cloudWidth_; desc.height = cloudHeight_;
            desc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled; desc.initialState = ResourceState::ShaderRead; desc.debugName = name;
            texture = device_->create_texture(desc, error);
            if (texture) view = device_->create_texture_view({texture, 0U, 1U, 0U, 1U, name}, error);
            return static_cast<bool>(view);
        };
        cloudKey_.clear();
        return picture("player sky", cloudTexture_, cloudView_) && picture("player sky, in the making", cloudWork_, cloudWorkView_) && make_present_groups(error);
    }

    // The pictures the present shader reads: light, and what is laid over it.
    rhi::BindGroupHandle present_group(rhi::TextureViewHandle light, rhi::BufferHandle constants, rhi::TextureViewHandle over, std::string* error, rhi::TextureViewHandle sky = {}) {
        rhi::BindGroupDesc group;
        group.layout = presentLayout_;
        group.debugName = "player present group";
        group.entries = {{0U, {}, light, 0U, 0U, presentSampler_}, {1U, constants, {}, 0U, kPresentBytes, {}},
                         {2U, {}, depthView_, 0U, 0U, depthSampler_}, {3U, {}, worldView_ ? worldView_ : skyRadianceView_, 0U, 0U, skySampler_},
                         {4U, {}, aerialTransmittanceView_, 0U, 0U, aerialSampler_},
                         {5U, {}, aerialInscatterView_, 0U, 0U, aerialSampler_},
                         {6U, {}, over, 0U, 0U, presentSampler_},
                         {7U, {}, fog_->view(), 0U, 0U, presentSampler_},
                         {8U, {}, sky ? sky : cloudView_ ? cloudView_ : over, 0U, 0U, presentSampler_},
                         {9U, {}, atlas_.valid() ? atlas_.depthAtlasView : depthView_, 0U, 0U, depthSampler_},
                         {10U, {}, atlas_.valid() ? atlas_.dynamicDepthAtlasView : depthView_, 0U, 0U, depthSampler_},
                         {11U, {}, shapes_[0].view, 0U, 0U, shapesSampler_}, {12U, {}, shapes_[1].view, 0U, 0U, shapesSampler_}, {13U, {}, shapes_[2].view, 0U, 0U, shapesSampler_},
                         {14U, {}, lightning_ && lightning_->view() ? lightning_->view() : over, 0U, 0U, presentSampler_},
                         {15U, {}, bubbles_ && bubbles_->view() ? bubbles_->view() : over, 0U, 0U, presentSampler_}};
        return device_->create_bind_group(group, error);
    }

    struct alignas(16) PresentConstants {
        std::array<float, 4> tintExposure;
        std::array<std::uint32_t, 4> options;
        std::array<float, 4> skyColor;
        Matrix inverseViewProjection;
        std::array<float, 4> cameraPosition;
        std::array<float, 4> sunDirection;
        std::array<float, 4> sunDisc;
        std::array<float, 4> aerial;
        std::array<float, 4> aerialSun;
        std::array<float, 4> waterLoss;
        std::array<float, 4> waterGlow;
        std::array<float, 4> weather;
        std::array<float, 4> rain;
        std::array<float, 4> night;
        std::array<float, 4> vision;
        std::array<float, 4> clouds;
        std::array<float, 4> cloudPlace;
        std::array<float, 4> high;
        std::array<float, 4> rainPlace, rainFall, rainGrid;
        std::array<float, 4> reuse;
        Matrix previousViewProjection;
        std::array<float, 4> grow, storms, above, strike;
    };
    [[nodiscard]] std::array<float, 4> seen_as() const {
        using enum RenderEnvironment::Sight; const auto& v = vision_; const float turn = static_cast<float>(frameIndex_ % 997U);
        if (v.heat()) { const bool own = v.highCelsius > v.lowCelsius; return {4.0F + static_cast<float>(v.sight) - static_cast<float>(Heat), own ? v.lowCelsius : v.airCelsius - 7.0F, own ? v.highCelsius : v.airCelsius + 13.0F, turn}; }
        return {v.sight == Infrared ? 1.0F : v.sight == Night ? 2.0F : v.sight == NightWhite ? 3.0F : 0.0F, v.gain, v.grain, turn};
    }
    [[nodiscard]] PresentConstants present_constants() const {
        static_assert(sizeof(PresentConstants) <= kPresentBytes);
        return {{cameraResponse_[0], cameraResponse_[1], cameraResponse_[2], exposure_},
                {tonemapOperator_, presentSky_.background != 0U ? presentSky_.background : (options_.skyGradient ? 2U : 1U), rtpActive_ ? 1U : 0U, fogActive_ ? 1U : 0U},
                {skyColor_.x, skyColor_.y, skyColor_.z, cloudsReady_ ? 1.0F : 0.0F},
                presentSky_.inverseViewProjection, presentSky_.cameraPosition, presentSky_.sunDirection,
                presentSky_.sunDisc, presentSky_.aerial, presentSky_.aerialSun, presentSky_.waterLoss, presentSky_.waterGlow,
                presentSky_.weather, presentSky_.rain, night_, seen_as(), presentSky_.clouds, presentSky_.cloudPlace, presentSky_.high,
                rainPlace_, rainFall_, {rainGrid_[0], rainGrid_[1], presentSky_.shapes[0], presentSky_.shapes[1]}, {lightning_ && bolts_ && lightning_->drawn() ? 1.0F : 0.0F, bubbles_ && bubbles_->drawn() ? 1.0F : 0.0F, 0.0F, strike_.wide}, {}, presentSky_.grow, presentSky_.storms, presentSky_.above, {strike_.from.x, strike_.from.y, strike_.from.z, strike_.glow}};
    }
    // Atlas that the present shader looks for shelter in
    bool read_shadow_maps(rhi::CommandListHandle commands, bool begin, std::string* error) {
        if (!atlas_.valid()) return true;
        for (const rhi::TextureHandle map : {atlas_.depthAtlas, atlas_.dynamicDepthAtlas})
            if (!device_->transition_texture(commands, map, begin ? ResourceState::DepthWrite : ResourceState::ShaderRead, begin ? ResourceState::ShaderRead : ResourceState::DepthWrite, error)) return false;
        return true;
    }

    static bool uses_volume_clouds(::rtp::atmo::WeatherPreset preset) {
        using ::rtp::atmo::WeatherPreset;
        switch (preset) {
            case WeatherPreset::Calm:
            case WeatherPreset::Breeze:
            case WeatherPreset::Rain:
            case WeatherPreset::Storm:
            case WeatherPreset::Highlands:
            case WeatherPreset::Cumulus:
            case WeatherPreset::SunsetTower:
            case WeatherPreset::SilverTower:
            case WeatherPreset::CloudSea:
            case WeatherPreset::GoldenCloudSea:
                return true;
            default:
                return false;
        }
    }

    // The sky, drawn into a picture of its own: a new one laid over the old one while they change, else as few pixels anew as will do.
    bool record_clouds(const PlayerRenderView& view, std::string* error) {
        if (!ensure_clouds(error)) return false;
        const bool fades = turning(); const double carried = drift(sky_now_, view.weatherSeconds), dt = view.weatherSeconds - cloudSeconds_;
        PresentConstants now = present_constants();
        // No sub-pixel shift: the picture before stays in step with this one
        now.inverseViewProjection = invert(seen_from(aaSteady_, view.camera.position)); now.skyColor[3] = fades ? sky_turned() : 1.0F;
        now.reuse = {0.0F, 0.0F, options_.halfResolutionClouds ? 2.0F : 1.0F, 0.0F}; now.high = presentSky_.high;
        std::vector<float> key;
        if (!fades) {
            const auto add = [&](const auto& row) { key.insert(key.end(), row.begin(), row.end()); };
            add(now.tintExposure); add(now.night); add(now.clouds); add(now.sunDisc); add(presentSky_.rain);
            for (const float v : {now.skyColor[0], now.skyColor[1], now.skyColor[2], now.cameraPosition[3], now.weather[1], now.weather[2], now.weather[3], now.cloudPlace[1], now.cloudPlace[2], now.cloudPlace[3], now.high[0], now.high[1], now.rainGrid[2], now.rainGrid[3], static_cast<float>(now.options[1]), static_cast<float>(weather_seed(sky_now_.dials))}) key.push_back(v);
            for (std::size_t i = 0; i < 3U; ++i) key.push_back(std::round(now.sunDirection[i] * 600.0F)); // the sun may creep on
        }
        const std::array<float, 3> eye{now.cameraPosition[0], now.cameraPosition[1], now.cameraPosition[2]};
        const bool same = options_.reuseClouds && !key.empty() && key == cloudKey_, still = same && dt == 0.0 && eye == cloudEye_ && aaSteady_ == cloudSeen_;
        const float moved = std::max({std::abs(eye[0] - cloudEye_[0]), std::abs(eye[1] - cloudEye_[1]), std::abs(eye[2] - cloudEye_[2])});
        const bool flashes = now.above[2] > 0.002F; // lightning lights up the storm: no part may lag behind
        const bool help = same && !still && !flashes && dt >= 0.0 && dt < 0.25 && moved < 40.0F && eye[1] < (presentSky_.shapes[0] > 0.0F ? std::min(400.0F, std::max(presentSky_.rain[0] - 300.0F, 60.0F)) : presentSky_.rain[0] - 300.0F); // among the clouds nothing stays where it was
        if (help) { now.reuse[0] = 1.0F; now.reuse[1] = static_cast<float>(cloudTurn_++ % 4U); now.reuse[3] = static_cast<float>(carried - cloudDrift_); now.previousViewProjection = cloudSeen_; }
        if (!device_->write_buffer(cloudConstants_[0], 0U, std::as_bytes(std::span(&now, 1U)), error)) return false;
        if (fades) {
            PresentConstants past = now; PresentSky before = presentSky_; sky_rows(before, sky_past_, view);
            past.cameraPosition = before.cameraPosition; past.weather = before.weather; past.rain = before.rain; past.clouds = before.clouds; past.cloudPlace = before.cloudPlace; past.high = before.high; past.rainGrid[2] = before.shapes[0]; past.rainGrid[3] = before.shapes[1]; past.grow = before.grow; past.storms = before.storms; past.above = before.above; past.skyColor[3] = 1.0F;
            if (!device_->write_buffer(cloudConstants_[1], 0U, std::as_bytes(std::span(&past, 1U)), error)) return false;
        }
        if (help) {
            PresentConstants copy = now; copy.reuse[0] = 2.0F;
            if (!device_->write_buffer(cloudConstants_[2], 0U, std::as_bytes(std::span(&copy, 1U)), error)) return false;
        }
        const auto commands = device_->begin_commands(rhi::QueueKind::Graphics, "player cloudy sky", error);
        if (!commands) return false;
        const bool timing = gpu_timestamps_enabled() && ensure_gpu_timestamps(error);
        const auto draw = [&](rhi::TextureHandle target, std::initializer_list<std::pair<rhi::GraphicsPipelineHandle, rhi::BindGroupHandle>> layers) {
            rhi::RenderPassDesc pass;
            pass.debugName = "player cloudy sky";
            pass.colors.push_back({target, true, 0.0F, 0.0F, 0.0F, 0.0F});
            if (!device_->transition_texture(commands, target, ResourceState::ShaderRead, ResourceState::RenderTarget, error) || !device_->begin_render_pass(commands, pass, error)) return false;
            for (const auto& [pipeline, group] : layers)
                if (!device_->bind_graphics_pipeline(commands, pipeline, error) || !device_->bind_graphics_bind_group(commands, 0U, group, error) ||
                    !device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(cloudWidth_), static_cast<float>(cloudHeight_), 0.0F, 1.0F}, error) ||
                    !device_->set_scissor(commands, {0, 0, cloudWidth_, cloudHeight_}, error) || !device_->bind_index_buffer(commands, triangleIndices_, 0U, rhi::IndexFormat::Uint32, error) ||
                    !device_->draw_indexed(commands, 3U, 1U, 0U, 0U, 0U, error)) return false;
            return device_->end_render_pass(commands, error) && device_->transition_texture(commands, target, ResourceState::RenderTarget, ResourceState::ShaderRead, error);
        };
        // The first draw reads the picture that it writes only where `help` is set, and then it writes the other one
        const rhi::BindGroupHandle plain = help ? cloudGroups_[0] : cloudGroups_[1];
        if (!help && !fades && !device_->write_buffer(cloudConstants_[1], 0U, std::as_bytes(std::span(&now, 1U)), error)) return false;
        if (!device_->transition_texture(commands, depth_, ResourceState::DepthWrite, ResourceState::ShaderRead, error) || (timing && !device_->write_timestamp(commands, gpuTimestamps_, 28U, error))) return false;
        const bool drawn = help ? draw(cloudWork_, {{cloudPipeline_, plain}}) && draw(cloudTexture_, {{cloudPipeline_, cloudGroups_[2]}})
                         : fades ? draw(cloudTexture_, {{cloudPipeline_, cloudGroups_[1]}, {cloudOverPipeline_, cloudGroups_[3]}}) : draw(cloudTexture_, {{cloudPipeline_, plain}});
        if (!drawn || (timing && !device_->write_timestamp(commands, gpuTimestamps_, 29U, error)) || !device_->transition_texture(commands, depth_, ResourceState::ShaderRead, ResourceState::DepthWrite, error)) return false;
        const auto fence = device_->submit(commands, error);
        if (!fence) return false;
        if (timing && deferTimingResolve_) {
            // Waiting here would also wait out the deferred transport
            // submission ahead of the clouds on this queue; the caller
            // resolves slots 28/29 with the other deferred ticks.
            cloudTimingFence_ = fence;
        } else if (timing) {
            if (!device_->wait(fence, error) || !resolve_timestamp_pair(28U, 29U, stats_.gpu.cloudMs, error)) return false;
            stats_.gpu.valid = true;
            recompute_gpu_total();
        }
        cloudKey_ = std::move(key); cloudSeen_ = aaSteady_; cloudEye_ = eye; cloudDrift_ = carried; cloudSeconds_ = view.weatherSeconds;
        cloudsReady_ = true;
        return true;
    }

    // Water, bloom and spray: sky, scene and fog are first put together as light, then handed through finish_pass.hpp.
    bool record_finish(const PlayerRenderView& view, const CameraFrame& camera, std::string* error) {
        finished_ = false;
        const RenderEnvironment* light = traced_.glows ? &view.environment : nullptr;
        if (!finish_->wanted(view, light)) return true;
        if (!finish_->prepare(error)) return false;
        for (std::size_t i = 0; i < 2U; ++i)
            if (!finishedGroups_[i] && !(finishedGroups_[i] = present_group(finish_->view(i), presentConstants_, finish_->overlay(), error))) return false;
        PresentConstants constants = present_constants();
        constants.options[0] = 255U;
        const bool body = view.ocean != nullptr && view.waterVolume != nullptr && valid_water_volume_settings(*view.waterVolume);
        if (body) constants.options[2] = 0U;   // the particle volume belongs in front of the water
        if (!device_->write_buffer(composeConstants_, 0U, std::as_bytes(std::span(&constants, 1U)), error)) return false;
        FinishFrame frame;
        frame.inverseViewProjection = invert(camera.viewProjection);
        frame.eye = camera.position; frame.forward = camera.forward;
        frame.light = light; frame.volume = rtpActive_;
        frame.whitewaterFx = whitewaterFx_;
        frame.hdr = hdr_; frame.depth = depth_; frame.depthView = depthView_; frame.volumeView = rtpView_ ? rtpView_ : rcDummyView_;
        if (atlas_.valid()) frame.shadowMaps = {atlas_.depthAtlas, atlas_.dynamicDepthAtlas};
        frame.colorSampler = presentSampler_; frame.depthSampler = depthSampler_; frame.triangleIndices = triangleIndices_;
        frame.compose = composePipeline_; frame.composeGroup = composeGroup_;
        finished_ = finish_->record(view, frame, error);
        return finished_;
    }

    // HDR scene -> exposure/tonemap/sRGB into `target` (state `targetState`, left there).
    bool tonemap_into(rhi::TextureHandle target, ResourceState targetState, rhi::GraphicsPipelineHandle pipeline,
                      std::uint32_t width, std::uint32_t height, bool readBack, std::string* error, bool resolved = false) {
        PresentConstants constants = present_constants();
        if (finished_) {   // sky, air, fog and volume are in the picture already
            constants.options[1] = 0U; constants.options[2] = finish_->has_overlay() ? 2U : 0U; constants.options[3] = 0U;
            constants.aerial[0] = 0.0F; constants.waterLoss[3] = 0.0F;
        }
        if (!device_->write_buffer(presentConstants_, 0U, std::as_bytes(std::span(&constants, 1U)), error)) return false;
        const std::size_t hudSlot = target == capture_ ? 0U : 1U; const bool hud = hud_ != nullptr && !hud_->empty() && !(target == aaFrame_); // not on the picture that is still mixed with others
        if (hud) {
            if (!hudPass_) hudPass_ = std::make_unique<HudPass>(*device_);
            if (!hudPass_->prepare(*hudPainter_, *hud_, width, height, hudSlot == 0U ? rhi::TextureFormat::RGBA8Unorm : swapchainFormat_, hudSlot, error)) return stage_failed("display", error);
        }
        const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player present", error);
        if (!commands) return false;
        const bool tonemapGpuTs = gpu_timestamps_enabled() && ensure_gpu_timestamps(error);
        if (!device_->transition_texture(commands, hdr_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) ||
            !device_->transition_texture(commands, depth_, ResourceState::DepthWrite, ResourceState::ShaderRead, error) || !read_shadow_maps(commands, true, error))
            return false;
        if (targetState != ResourceState::RenderTarget &&
            !device_->transition_texture(commands, target, targetState, ResourceState::RenderTarget, error)) return false;
        if (tonemapGpuTs && !device_->write_timestamp(commands, gpuTimestamps_, 0U, error)) return false;
        rhi::RenderPassDesc pass;
        pass.debugName = "player tonemap";
        pass.colors.push_back({target, true, 0.0F, 0.0F, 0.0F, 1.0F});
        if (!device_->begin_render_pass(commands, pass, error) ||
            !device_->bind_graphics_pipeline(commands, pipeline, error) ||
            !device_->bind_graphics_bind_group(commands, 0U, resolved ? aaCopyGroups_[aaLatest_] : finished_ ? finishedGroups_[finish_->result()] : presentGroup_, error) ||
            !device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height), 0.0F, 1.0F}, error) ||
            !device_->set_scissor(commands, {0, 0, width, height}, error) ||
            !device_->bind_index_buffer(commands, triangleIndices_, 0U, rhi::IndexFormat::Uint32, error) ||
            !device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) || (hud && !hudPass_->draw(commands, hudSlot, error)) ||
            !device_->end_render_pass(commands, error)) return false;
        if (tonemapGpuTs && !device_->write_timestamp(commands, gpuTimestamps_, 1U, error)) return false;
        if (!device_->transition_texture(commands, hdr_, ResourceState::ShaderRead, ResourceState::RenderTarget, error) ||
            !device_->transition_texture(commands, depth_, ResourceState::ShaderRead, ResourceState::DepthWrite, error) || !read_shadow_maps(commands, false, error))
            return false;
        if (targetState != ResourceState::RenderTarget &&
            !device_->transition_texture(commands, target, ResourceState::RenderTarget, targetState, error)) return false;
        const rhi::FenceHandle fence = device_->submit(commands, error);
        if (!fence) return false;
        if (tonemapGpuTs) {
            double tonemapMs = 0.0;
            if (!device_->wait(fence, error) || !resolve_timestamp_pair(0U, 1U, tonemapMs, error)) return false;
            stats_.gpu.valid = true;
            // Presentation already waited for the queue. Resolve both RTP
            // stages here without serializing the renderer after each one.
            if(rtpActive_) {
                std::array<std::uint64_t,4> ticks{};
                if(!device_->resolve_timestamps(gpuTimestamps_,32U,ticks,error)) return false;
                rtpGpuMs_=timestamp_delta_ms(ticks[0],ticks[3]);
                if(env_is_one("DVE_RENDER_AUDIT"))
                    std::fprintf(stderr,"rtp_gpu_ms=%.5f photon_gpu_ms=%.5f simulation_gpu_ms=%.5f\n",
                                 rtpGpuMs_,timestamp_delta_ms(ticks[1],ticks[2]),timestamp_delta_ms(ticks[0],ticks[1]));
            }
            stats_.gpu.tonemapMs = tonemapMs;
            recompute_gpu_total();
        }
        lastFence_ = fence;
        if (readBack) captured_ = unread_ = true; // readback() fetches it
        return true;
    }

    bool create_aa_pipelines(std::string* error) {
        rhi::BindGroupLayoutDesc layout;
        layout.debugName = "player edge smoothing layout";
        layout.bindings = {{0U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment}, {1U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
                           {2U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment}, {3U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Fragment},
                           {4U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment}};
        if (!(aaLayout_ = device_->create_bind_group_layout(layout, error))) return false;
        const char* flag = std::getenv("DVE_MOTION");
        if (!options_.denoiser && (xess_ || !flag || std::strcmp(flag, "0") != 0)) {
            motion_ = std::make_unique<MotionPass>(*device_);
            if (!motion_->initialize(error)) return false;
        }
        for (rhi::BufferHandle& b : aaConstants_)
            if (!(b = device_->create_buffer({sizeof(AaConstants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player edge smoothing constants", ResourceState::ShaderRead}, error))) return false;
        AaConstants copy{}; copy.mode = {1.0F, xess_ ? 3.0F : 2.0F, 0.0F, 0.0F};
        if (xess_) {
            AaConstants linear{};
            linear.mode[1]=5.0F;
            linearConstants_=device_->create_buffer({sizeof(AaConstants),rhi::BufferUsage::Constant,
                rhi::MemoryDomain::Upload,"XeSS linear input",ResourceState::ShaderRead},error);
            if (!linearConstants_ || !device_->write_buffer(linearConstants_,0U,
                std::as_bytes(std::span(&linear,1U)),error)) return false;
        }
        if (!device_->write_buffer(aaConstants_[1], 0U, std::as_bytes(std::span(&copy, 1U)), error)) return false;
        const auto make = [&](rhi::TextureFormat format, const char* name) {
            rhi::GraphicsPipelineDesc d; d.debugName = name;
            d.vertexBytecode = copy_bytes(shader_blobs::player_present_vs()); d.fragmentBytecode = copy_bytes(shader_blobs::player_temporal_aa_ps());
            d.bindGroupLayouts = {aaLayout_}; d.colorFormat = format; d.depthFormat = std::nullopt; d.cullMode = rhi::CullMode::Disabled; d.depthTest = false; d.depthWrite = false;
            return device_->create_graphics_pipeline(d, error);
        };
        if (xess_ && !(velocityPipeline_=make(rhi::TextureFormat::RG16Float,"XeSS velocity"))) return false;
        if (!(aaPipeline_ = make(xess_ ? rhi::TextureFormat::RGBA16Float : precision_.taa, "player edge smoothing")) || !(aaCopyOffscreen_ = make(rhi::TextureFormat::RGBA8Unorm, "player smoothed frame (offscreen)"))) return false;
        return !swapchain_ || (aaCopySwapchain_ = make(swapchainFormat_, "player smoothed frame (swapchain)"));
    }

    bool create_aa_targets(std::string* error) {
        if (!aaLayout_ && !create_aa_pipelines(error)) return false;
        rhi::TextureDesc d; d.width = width_; d.height = height_; d.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        d.initialState = ResourceState::RenderTarget; d.debugName = "player frame before smoothing";
        if (options_.denoiser != nullptr) d.usage = d.usage | rhi::TextureUsage::CopySource | rhi::TextureUsage::CopyDestination;
        if (!(aaFrame_ = device_->create_texture(d, error)) || !(aaFrameView_ = device_->create_texture_view({aaFrame_, 0U, 1U, 0U, 1U, "player frame view"}, error))) return false;
        d.format = rhi::TextureFormat::RGBA16Float; d.initialState = ResourceState::ShaderRead; d.debugName = "player smoothed frame";
        if (motion_) {
            d.debugName = "Previous screen coordinates";
            motionTarget_ = device_->create_texture(d, error);
            if (!motionTarget_) return false;
            motionView_ = device_->create_texture_view({motionTarget_, 0U, 1U, 0U, 1U, "Motion view"}, error);
            if (!motionView_) return false;
            d.debugName = "player smoothed frame";
        }
        if (xess_) {
            d.format=rhi::TextureFormat::RG16Float;
            velocity_=device_->create_texture(d,error);
            if (!velocity_) return false;
            velocityView_=device_->create_texture_view({velocity_,0U,1U,0U,1U,"XeSS pixel motion"},error);
            if (!velocityView_) return false;
        }
        d.format = xess_ ? rhi::TextureFormat::RGBA16Float : precision_.taa;
        for (std::size_t i = 0; i < 2U; ++i) {
            // XeSS owns its history. Slot zero is the linear input, slot one the reconstructed output.
            if (xess_ && i==1) {
                d.width=frame_.width; d.height=frame_.height;
                d.usage=rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled;
            }
            if (!(aaHistory_[i] = device_->create_texture(d, error)) || !(aaHistoryViews_[i] = device_->create_texture_view({aaHistory_[i], 0U, 1U, 0U, 1U, "player smoothed frame view"}, error))) return false;
        }
        for (std::size_t i = 0; i < 2U; ++i) {
            rhi::BindGroupDesc g; g.layout = aaLayout_; g.debugName = "player edge smoothing group";
            g.entries = {{0U, {}, aaFrameView_, 0U, 0U, presentSampler_}, {1U, {}, aaHistoryViews_[i], 0U, 0U, presentSampler_}, {2U, {}, depthView_, 0U, 0U, depthSampler_}, {3U, xess_ && i==1 ? linearConstants_ : aaConstants_[0], {}, 0U, sizeof(AaConstants), {}}};
            g.entries.push_back({4U, {}, motion_ ? motionView_ : aaFrameView_, 0U, 0U, depthSampler_});
            if (!(aaGroups_[i] = device_->create_bind_group(g, error))) return false;
            g.entries = {{0U, {}, aaHistoryViews_[i], 0U, 0U, presentSampler_}, {1U, {}, aaHistoryViews_[i], 0U, 0U, presentSampler_}, {2U, {}, depthView_, 0U, 0U, depthSampler_}, {3U, aaConstants_[1], {}, 0U, sizeof(AaConstants), {}}};
            g.entries.push_back({4U, {}, aaHistoryViews_[i], 0U, 0U, depthSampler_});
            if (!(aaCopyGroups_[i] = device_->create_bind_group(g, error))) return false;
        }
        aaHasHistory_ = false;
        return true;
    }

    void destroy_aa_targets() {
        std::string ignored;
        for (std::size_t i = 0; i < 2U; ++i) {
            for (auto* g : {&aaGroups_[i], &aaCopyGroups_[i]}) { if (*g) (void)device_->destroy_bind_group(*g, &ignored); *g = {}; }
            if (aaHistoryViews_[i]) (void)device_->destroy_texture_view(aaHistoryViews_[i], &ignored);
            if (aaHistory_[i]) (void)device_->destroy_texture(aaHistory_[i], &ignored);
            aaHistoryViews_[i] = {}; aaHistory_[i] = {};
        }
        if (velocityView_) (void)device_->destroy_texture_view(velocityView_,&ignored);
        if (velocity_) (void)device_->destroy_texture(velocity_,&ignored);
        velocityView_={}; velocity_={};
        if (aaFrameView_) (void)device_->destroy_texture_view(aaFrameView_, &ignored);
        if (aaFrame_) (void)device_->destroy_texture(aaFrame_, &ignored);
        aaFrameView_ = {}; aaFrame_ = {};
        if (motion_) motion_->reset();
        if (motionView_) (void)device_->destroy_texture_view(motionView_, &ignored);
        if (motionTarget_) (void)device_->destroy_texture(motionTarget_, &ignored);
        motionView_ = {}; motionTarget_ = {};
    }

    bool read_half(rhi::TextureHandle texture, std::vector<std::uint16_t>& to, std::string* error) {
        to.resize(static_cast<std::size_t>(width_) * height_ * 4U);
        return device_->read_texture(texture, 0U, 0U, std::as_writable_bytes(std::span(to)), static_cast<std::size_t>(width_) * 8U, error);
    }

    // The finished frame (sky and display curve included, back in linear light) goes through the network, which keeps
    // what earlier frames showed itself. Scratch buffers persist across frames to avoid per-frame heap churn.
    bool resolve_with_denoiser(std::string* error) {
        const std::size_t n = static_cast<std::size_t>(width_) * height_;
        auto& s = denoiserScratch_;
        s.shown.resize(n * 4U);
        if (!device_->read_texture(aaFrame_, 0U, 0U, std::as_writable_bytes(std::span(s.shown)), static_cast<std::size_t>(width_) * 4U, error)) return false;
        static const std::array<float, 256> light = [] {
            std::array<float, 256> lut{};
            for (std::size_t i = 0; i < lut.size(); ++i) {
                const float c = static_cast<float>(i) / 255.0F;
                lut[i] = c <= 0.04045F ? c / 12.92F : std::pow((c + 0.055F) / 1.055F, 2.4F);
            }
            return lut;
        }();
        const auto display = [](float c) {
            if (!std::isfinite(c)) c = 0.0F;
            c = std::clamp(c, 0.0F, 1.0F);
            return c <= 0.0031308F ? 12.92F * c : 1.055F * std::pow(c, 1.0F / 2.4F) - 0.055F;
        };
        s.color.resize(n);
        s.albedo.resize(n);
        s.shine.resize(n);
        s.normal.resize(n);
        s.motion.resize(n);
        s.out.resize(n);
        s.rough.resize(n);
        s.depth.resize(n);
        s.texels.resize(n * 4U);
        const Matrix back = invert(aaSteady_), &now = aaSteady_, &before = aaHasHistory_ ? aaPrevious_ : aaSteady_;
        const float w = static_cast<float>(width_), h = static_cast<float>(height_);
        const auto place = [](const Matrix& m, const std::array<float, 4>& p) { std::array<float, 4> q{}; for (std::size_t r = 0; r < 4U; ++r) q[r] = m[r] * p[0] + m[r + 4U] * p[1] + m[r + 8U] * p[2] + m[r + 12U] * p[3]; return q; };
        const auto half = [&](std::size_t picture, std::size_t i) { return half_to_float(guidePictures_[picture][i]); };
        for (std::size_t i = 0; i < n; ++i) {
            s.color[i] = {light[s.shown[i * 4U]], light[s.shown[i * 4U + 1U]], light[s.shown[i * 4U + 2U]]};
            const float x = static_cast<float>(i % width_) + 0.5F, y = static_cast<float>(i / width_) + 0.5F;
            const bool sky = guideDepth_[i] >= 1.0F;
            auto p = place(back, {2.0F * x / w - 1.0F, 2.0F * y / h - 1.0F, sky ? 1.0F : guideDepth_[i], 1.0F});
            const float invW = std::abs(p[3]) > 1.0e-6F ? 1.0F / p[3] : 0.0F;
            for (std::size_t k = 0; k < 3U; ++k) p[k] *= invW;
            p[3] = 1.0F;
            const auto here = place(now, p), old = place(before, p);
            if (invW != 0.0F && old[3] > 1.0e-4F) s.motion[i] = {(0.5F * old[0] / old[3] + 0.5F) * w - x, (0.5F * old[1] / old[3] + 0.5F) * h - y, sky ? 0.0F : old[3] - here[3]};
            else s.motion[i] = {};
            s.depth[i] = sky ? std::numeric_limits<float>::infinity() : here[3];
            s.rough[i] = 1.0F;
            if (sky) { s.albedo[i] = {1.0F, 1.0F, 1.0F}; s.shine[i] = {}; s.normal[i] = {}; continue; }
            auto finite01 = [](float v) noexcept { return std::isfinite(v) ? std::clamp(v, 0.0F, 1.0F) : 0.0F; };
            const Float3 base{finite01(half(1U, i * 4U)), finite01(half(1U, i * 4U + 1U)), finite01(half(1U, i * 4U + 2U))};
            Float3 d{half(2U, i * 4U), half(2U, i * 4U + 1U), half(2U, i * 4U + 2U)};
            if (!std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.z)) d = {0.0F, 0.0F, 1.0F};
            const float metal = finite01(half(2U, i * 4U + 3U)), length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (length > 1.0e-4F) d = {d.x / length, d.y / length, d.z / length};
            s.rough[i] = finite01(half(1U, i * 4U + 3U)); s.normal[i] = d;
            // Karis' fit of the reflected share
            const Float3 view = unit({guideEye_.x - p[0], guideEye_.y - p[1], guideEye_.z - p[2]}, d);
            const float facing = std::clamp(view.x * d.x + view.y * d.y + view.z * d.z, 0.0F, 1.0F);
            const float r0 = 1.0F - s.rough[i], r1 = 0.0425F - 0.0275F * s.rough[i], r2 = 1.04F - 0.572F * s.rough[i], r3 = 0.022F * s.rough[i] - 0.04F;
            const float a = std::min(r0 * r0, std::exp2(-9.28F * facing)) * r0 + r1, scale = -1.04F * a + r2, bias = 1.04F * a + r3;
            const auto reflected = [&](float c) { return std::clamp((0.04F + (c - 0.04F) * metal) * scale + bias, 0.0F, 1.0F); };
            s.shine[i] = {reflected(base.x), reflected(base.y), reflected(base.z)};
            s.albedo[i] = {base.x * (1.0F - metal), base.y * (1.0F - metal), base.z * (1.0F - metal)};
        }
        render::DenoiseFrame f;
        f.width = f.outputWidth = width_; f.height = f.outputHeight = height_;
        f.color = s.color; f.diffuseAlbedo = s.albedo; f.specularAlbedo = s.shine; f.normal = s.normal; f.roughness = s.rough; f.depth = s.depth; f.motion = s.motion;
        f.jitterX = aaJitter_[0]; f.jitterY = aaJitter_[1]; f.restart = !aaHasHistory_;
        if (!options_.denoiser->denoise(f, s.out, 1.0F, error)) return false;
        for (std::size_t i = 0; i < n; ++i) {
            s.texels[i * 4U] = float_to_half(display(s.out[i].x)); s.texels[i * 4U + 1U] = float_to_half(display(s.out[i].y)); s.texels[i * 4U + 2U] = float_to_half(display(s.out[i].z)); s.texels[i * 4U + 3U] = 0x3C00U;
        }
        if (!device_->write_texture(aaHistory_[aaLatest_], 0U, 0U, std::as_bytes(std::span(s.texels)), static_cast<std::size_t>(width_) * 8U, error)) return false;
        aaPrevious_ = aaSteady_; aaHasHistory_ = true; aaResolved_ = frameIndex_;
        return true;
    }

    // The finished frame is mixed into the picture that the frames before it have left.
    bool resolve_over_time(std::string* error) {
        if (!tonemap_into(aaFrame_, ResourceState::RenderTarget, presentPipelineOffscreen_, width_, height_, false, error)) return false;
        if (options_.denoiser != nullptr) return resolve_with_denoiser(error) || stage_failed("denoising", error);
        if (motion_ && !motion_->prepare(draws_, sceneInstances_, aaJittered_, aaPrevious_, frameIndex_, error))
            return stage_failed("motion history", error);
        AaConstants c{};
        c.inverseViewProjection = invert(seen_from(aaSteady_, aaEye_));
        c.previousViewProjection = seen_from(aaHasHistory_ ? aaPrevious_ : aaSteady_, aaEye_);
        c.size = {static_cast<float>(width_), static_cast<float>(height_), 1.0F / static_cast<float>(width_), 1.0F / static_cast<float>(height_)};
        const bool averaging = !xess_ && aaAveraged_ > 0U;
        c.mode = {!aaHasHistory_ || aaAveraged_ == 1U ? 1.0F : averaging ? 1.0F / static_cast<float>(aaAveraged_) : 0.1F, averaging ? 1.0F : 0.0F, 0.0F, 0.0F};
        if (motion_ && !averaging) {
            c.mode[2] = motion_->active() ? 1.0F : 0.0F;
            c.mode[3] = 1.0F;
        }
        // The strokes of a flash are two or three frames apart: what was before must not smear them into one glow.
        const float bright = strike_.light + strike_.glow; if (!averaging) c.mode[0] = std::max(c.mode[0], std::min(1.5F * std::abs(bright - strikeBefore_) / (0.15F + std::max(bright, strikeBefore_)), 1.0F));
        strikeBefore_ = bright;
        if (xess_) {
            c.mode[1]=4.0F;
            c.mode[0]=aaJitter_[0];
            c.mode[3]=aaJitter_[1];
        }
        if (!device_->write_buffer(aaConstants_[0], 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;
        const std::size_t next = 1U - aaLatest_;
        const auto commands = device_->begin_commands(rhi::QueueKind::Graphics, "player edge smoothing", error);
        if (!commands) return false;
        if (motion_ && !averaging && !motion_->record(commands, motionTarget_, depth_, width_, height_, error))
            return stage_failed("motion pass", error);
        const auto transition=[&](rhi::TextureHandle image,ResourceState from,ResourceState to) {
            return device_->transition_texture(commands,image,from,to,error);
        };
        const auto draw=[&](rhi::TextureHandle target,rhi::GraphicsPipelineHandle pipeline,rhi::BindGroupHandle group) {
            rhi::RenderPassDesc pass;
            pass.debugName="player edge smoothing";
            pass.colors.push_back({target,true,0,0,0,1});
            return transition(target,ResourceState::ShaderRead,ResourceState::RenderTarget) &&
                device_->begin_render_pass(commands,pass,error) &&
                device_->bind_graphics_pipeline(commands,pipeline,error) &&
                device_->bind_graphics_bind_group(commands,0U,group,error) &&
                device_->set_viewport(commands,{0,0,float(width_),float(height_),0,1},error) &&
                device_->set_scissor(commands,{0,0,width_,height_},error) &&
                device_->bind_index_buffer(commands,triangleIndices_,0U,rhi::IndexFormat::Uint32,error) &&
                device_->draw_indexed(commands,3U,1U,0U,0,0U,error) && device_->end_render_pass(commands,error) &&
                transition(target,ResourceState::RenderTarget,ResourceState::ShaderRead);
        };
        if (!transition(aaFrame_,ResourceState::RenderTarget,ResourceState::ShaderRead) ||
            !transition(depth_,ResourceState::DepthWrite,ResourceState::ShaderRead)) return false;
        std::string why;
        bool ran=false;
        if (xess_) {
            XeFrame frame{};
            frame.reset=!aaHasHistory_;
            frame.jitter=aaJitter_;
            if (!device_->native_texture(aaHistory_[0],aaHistoryViews_[0],frame.color) ||
                !device_->native_texture(velocity_,velocityView_,frame.velocity) ||
                !device_->native_texture(depth_,depthView_,frame.depth) ||
                !device_->native_texture(aaHistory_[1],aaHistoryViews_[1],frame.output)) {
                set_error(error,"Missing XeSS Vulkan views"); return false;
            }
            // The callback runs synchronously while submit records the native command buffer.
            if (!draw(aaHistory_[0],aaPipeline_,aaGroups_[1]) ||
                !draw(velocity_,velocityPipeline_,aaGroups_[0]) ||
                !transition(aaHistory_[1],ResourceState::ShaderRead,ResourceState::ShaderWrite) ||
                !device_->record_native_callback(commands,[&,frame](void* cb){ran=xess_->execute(cb,frame,why);},error) ||
                !transition(aaHistory_[1],ResourceState::ShaderWrite,ResourceState::ShaderRead)) return false;
        } else if (!draw(aaHistory_[next],aaPipeline_,aaGroups_[aaLatest_])) return false;
        if (!transition(depth_,ResourceState::ShaderRead,ResourceState::DepthWrite) ||
            !transition(aaFrame_,ResourceState::ShaderRead,ResourceState::RenderTarget) ||
            !device_->submit(commands,error)) return false;
        if (xess_ && !ran) {set_error(error,why); return false;}
        aaLatest_ = xess_ ? 1U : next; aaPrevious_ = aaSteady_; aaHasHistory_ = true; aaResolved_ = frameIndex_;
        return true;
    }

    bool rebuild_swapchain(std::string* error) {
        if (options_.drawableWidth == 0U || options_.drawableHeight == 0U) return true; // minimized
        if (!device_->resize_swapchain(swapchain_, options_.drawableWidth, options_.drawableHeight, error)) {
            if (error && error->find("zero size") != std::string::npos) { error->clear(); return true; }
            return false;
        }
        swapchainStale_ = false;
        if (device_->swapchain_format(swapchain_) != swapchainFormat_) {
            set_error(error, "swapchain format changed on resize");
            return false;
        }
        return true;
    }

    bool present_swapchain(std::string* error) {
        if (swapchainStale_ && !rebuild_swapchain(error)) return false;
        if (swapchainStale_) return true; // minimized: skip presenting
        rhi::AcquiredSwapchainImage image = device_->acquire_next_image(swapchain_, error);
        if (image.outOfDate) {
            if (!rebuild_swapchain(error)) return false;
            if (swapchainStale_) return true;
            image = device_->acquire_next_image(swapchain_, error);
            if (image.outOfDate) { swapchainStale_ = true; return true; }
        }
        if (!image.texture) return false;
        // Swapchain extents follow the window; the HDR image is the internal render size.
        const auto extent = swapchain_extent();
        if (!tonemap_into(image.texture, ResourceState::Present, options_.temporalAntiAliasing ? aaCopySwapchain_ : presentPipelineSwapchain_, extent.first,
                          extent.second, false, error, options_.temporalAntiAliasing)) return false;
        const rhi::PresentResult result = device_->present(swapchain_, lastFence_, error);
        if (result == rhi::PresentResult::OutOfDate || result == rhi::PresentResult::Suboptimal || image.suboptimal) {
            swapchainStale_ = true;
            return true;
        }
        return result == rhi::PresentResult::Presented;
    }

    std::pair<std::uint32_t, std::uint32_t> swapchain_extent() const {
        // The driver may pick an extent other than the drawable size (it reports the window's).
        std::uint32_t width = 0U, height = 0U;
        if (device_->swapchain_size(swapchain_, width, height)) return {width, height};
        return {std::max(options_.drawableWidth, 1U), std::max(options_.drawableHeight, 1U)};
    }

    void destroy_targets() {
        live_.visibility.reset();
        if (!device_) return;
        for (auto& pic : guidePictures_) std::vector<std::uint16_t>().swap(pic);
        std::vector<float>().swap(guideDepth_);
        denoiserScratch_ = {};
        std::vector<std::uint8_t>().swap(frame_.pixels);
        bakedFields_.clear();
        fieldTexels_ = {};
        sunTexels_ = {};
        if (crystals_) crystals_->destroy_targets();
        std::string ignored;
        for (const auto& entry : splitBufferCache_)
            if (entry.second.buffer) (void)device_->destroy_buffer(entry.second.buffer, &ignored);
        splitBufferCache_.clear();
        destroy_aa_targets();
        if (aoGroup_) (void)device_->destroy_bind_group(aoGroup_, &ignored);
        if (aoView_) (void)device_->destroy_texture_view(aoView_, &ignored);
        if (aoTexture_) (void)device_->destroy_texture(aoTexture_, &ignored);
        aoGroup_ = {}; aoView_ = {}; aoTexture_ = {};
        if (giView_) (void)device_->destroy_texture_view(giView_, &ignored);
        if (giTexture_) (void)device_->destroy_texture(giTexture_, &ignored);
        giView_ = {}; giTexture_ = {};
        for (rhi::BindGroupHandle& g : giTemporalGroups_) if (g) { (void)device_->destroy_bind_group(g, &ignored); g = {}; }
        for (rhi::BindGroupHandle& g : giUpsampleGroups_) if (g) { (void)device_->destroy_bind_group(g, &ignored); g = {}; }
        for (std::size_t i = 0; i < 2U; ++i) {
            if (giHistoryViews_[i]) (void)device_->destroy_texture_view(giHistoryViews_[i], &ignored);
            if (giHistory_[i]) (void)device_->destroy_texture(giHistory_[i], &ignored);
            giHistoryViews_[i] = {}; giHistory_[i] = {};
        }
        if (giRawView_) (void)device_->destroy_texture_view(giRawView_, &ignored);
        if (giRaw_) (void)device_->destroy_texture(giRaw_, &ignored);
        giRawView_ = {}; giRaw_ = {};
        historyValid_ = false;
        splitStaticFrameValid_ = false;
        splitProbeLayoutCache_.invalidate();
        for (rhi::BindGroupHandle& g : rcGroups_) if (g) { (void)device_->destroy_bind_group(g, &ignored); g = {}; }
        for (std::size_t i = 0; i < kRcLevels; ++i) {
            if (rcViews_[i]) (void)device_->destroy_texture_view(rcViews_[i], &ignored);
            if (rcTextures_[i]) (void)device_->destroy_texture(rcTextures_[i], &ignored);
            rcViews_[i] = {}; rcTextures_[i] = {};
        }
        for (RtpFrame& frame : rtpFrames_)
            if (frame.group) { (void)device_->destroy_bind_group(frame.group, &ignored); frame.group = {}; }
        drop_present_groups();
        if (finish_) finish_->release_targets();
        finished_ = false;
        cloudsReady_ = false;
        if (lightning_) lightning_->release_targets();
        if (bubbles_) bubbles_->release_targets();
        for (auto* v : {&cloudView_, &cloudWorkView_}) { if (*v) (void)device_->destroy_texture_view(*v, &ignored); *v = {}; }
        for (auto* t : {&cloudTexture_, &cloudWork_}) { if (*t) (void)device_->destroy_texture(*t, &ignored); *t = {}; }
        cloudKey_.clear();
        if (rtpView_) (void)device_->destroy_texture_view(rtpView_, &ignored);
        if (rtpTexture_) (void)device_->destroy_texture(rtpTexture_, &ignored);
        rtpView_ = {}; rtpTexture_ = {}; rtpPresentGroupsReady_ = false;
        if (fog_) fog_->release_targets();
        if (screenShadows_) screenShadows_->release_targets();
        if (effects_) effects_->release_targets();
        fogActive_ = false;
        rtpActive_ = false;
        if (hdrView_) (void)device_->destroy_texture_view(hdrView_, &ignored);
        if (hdr_) (void)device_->destroy_texture(hdr_, &ignored);
        if (splitSurfaceGroup_) (void)device_->destroy_bind_group(splitSurfaceGroup_, &ignored);
        if (splitSurfaceBuffer_) (void)device_->destroy_buffer(splitSurfaceBuffer_, &ignored);
        splitSurfaceGroup_ = {}; splitSurfaceBuffer_ = {}; splitSurfaceCount_ = 0;
        if (planarView_) (void)device_->destroy_texture_view(planarView_, &ignored);
        if (planarDepth_) (void)device_->destroy_texture(planarDepth_, &ignored);
        planarView_ = {}; planarDepth_ = {};
        if (depthView_) (void)device_->destroy_texture_view(depthView_, &ignored);
        if (depth_) (void)device_->destroy_texture(depth_, &ignored);
        if (capture_) (void)device_->destroy_texture(capture_, &ignored);
        hdrView_ = {}; hdr_ = {}; depthView_ = {}; depth_ = {}; capture_ = {};
    }

    Float3 aaEye_{}; // where aaSteady_ looks from
    struct AaConstants { Matrix inverseViewProjection{}, previousViewProjection{}; std::array<float, 4> size{}, mode{}; };
    VulkanPlayerRendererOptions options_;
    ScatterStream scatter_;
    std::unique_ptr<rhi::VulkanDevice> device_;
    std::unique_ptr<XeSS> xess_;
    rhi::TextureHandle velocity_{};
    rhi::TextureViewHandle velocityView_{};
    rhi::GraphicsPipelineHandle velocityPipeline_{};
    rhi::BufferHandle linearConstants_{};
    unsigned jitterPeriod_{16};
    Float3 previousForward_{};
    float previousFov_{};
    rhi::TimestampQueryPoolHandle gpuTimestamps_{};
    rhi::SwapchainHandle swapchain_{};
    rhi::TextureFormat swapchainFormat_{rhi::TextureFormat::BGRA8Unorm};
    bool swapchainStale_{};
    std::uint32_t width_{};
    std::uint32_t height_{};
    std::unique_ptr<FoliagePass> foliage_;
    std::unique_ptr<FogPass> fog_;
    std::unique_ptr<WetMapPass> wetMap_;
    std::unique_ptr<HudPass> hudPass_; const ui::HudCanvas* hud_{}; ui::HudPainter* hudPainter_{};
    std::unique_ptr<LightningPass> lightning_; LightningNow strike_{}; float strikeBefore_{}; bool bolts_{}; std::optional<Float3> skySun_; // the sun, while a bolt stands in for it
    std::unique_ptr<ScreenShadowPass> screenShadows_;
    std::unique_ptr<VirtualShadowPass> virtualShadows_;
    std::unique_ptr<BakedShadowPass> bakedShadows_;
    std::unique_ptr<StencilShadowPass> stencilShadows_;
    bool usedHiZ_{}, usedDirectXMesh_{}, usedRayShadows_{};
    VisibilitySelector visibilitySelector_;
    GiSelector giSelector_;
    bool pendingGiCost_{};
    bool autoCullingDecided_{}, autoGiDecided_{};
    bool deferTimingResolve_{};
    rhi::FenceHandle cloudTimingFence_{};
    static bool automaticVisibility() {
        const auto* flag=std::getenv("DVE_GPU_CULL");
        return flag && std::strcmp(flag,"auto")==0;
    }
    std::unique_ptr<RayShadowPass> rayShadows_;
    std::vector<render::LivePolygonDraw> movingDraws_;
    rhi::TextureHandle planarDepth_; rhi::TextureViewHandle planarView_;
    std::unique_ptr<EffectsPass> effects_;
    std::unique_ptr<FinishPass> finish_;
    bool finished_{};
    rhi::BindGroupHandle composeGroup_{};
    struct Shape { rhi::TextureHandle texture{}; rhi::TextureViewHandle view{}; std::array<std::uint32_t, 3> size{}; };
    std::array<Shape, 3> shapes_{}; rhi::SamplerHandle shapesSampler_{};  // ensure_shapes: density, noise, light
    struct Slot { std::optional<Shaped> formation{}; std::array<int, 2> light{}; };
    std::array<Slot, 2> slots_{}; std::deque<std::pair<Shaped, std::vector<float>>> bakedFields_; RadiancePixels fieldTexels_, sunTexels_;
    // The sky drawn beforehand (record_clouds)
    std::array<rhi::BindGroupHandle, 4> cloudGroups_{};     // with the help of the picture before; without; its copy; the sky that fades in
    std::array<rhi::BufferHandle, 3> cloudConstants_{};       // the first is that of the first and last group
    rhi::GraphicsPipelineHandle cloudPipeline_{}, cloudOverPipeline_{};
    rhi::TextureHandle cloudTexture_{}, cloudWork_{};
    rhi::TextureViewHandle cloudView_{}, cloudWorkView_{};
    std::uint32_t cloudWidth_{}, cloudHeight_{}, cloudTurn_{};
    std::vector<float> cloudKey_;     // what its picture was drawn from; empty: there is none
    Matrix cloudSeen_{};              // from where
    std::array<float, 3> cloudEye_{}; double cloudDrift_{}, cloudSeconds_{};
    bool cloudsReady_{};
    std::array<rhi::BindGroupHandle, 2> finishedGroups_{};
    rhi::GraphicsPipelineHandle composePipeline_{};
    rhi::BufferHandle composeConstants_{};
    struct TracedLight {
        RenderEnvironment environment;   // the quality's limits applied, flames among its lights
        std::uint32_t bounces{}, cameraBounces{};
        bool on{}, lamps{}, caustics{}, glows{};
    } traced_;
    bool fogActive_{};
    bool foliageDrawn_{};
    rhi::BindGroupLayoutHandle aaLayout_{};
    std::array<rhi::BufferHandle, 2> aaConstants_{};
    rhi::GraphicsPipelineHandle aaPipeline_{}, aaCopyOffscreen_{}, aaCopySwapchain_{};
    rhi::TextureHandle aaFrame_{};
    rhi::TextureViewHandle aaFrameView_{};
    std::array<rhi::TextureHandle, 2> aaHistory_{};
    std::array<rhi::TextureViewHandle, 2> aaHistoryViews_{};
    std::array<rhi::BindGroupHandle, 2> aaGroups_{}, aaCopyGroups_{};
    Matrix aaSteady_{}, aaPrevious_{};
    Matrix aaJittered_{};
    std::unique_ptr<MotionPass> motion_;
    rhi::TextureHandle motionTarget_{};
    rhi::TextureViewHandle motionView_{};
    std::size_t aaLatest_{};
    std::uint32_t aaAveraged_{};
    std::uint64_t aaResolved_{};
    std::array<float, 2> aaJitter_{};
    std::array<std::vector<std::uint16_t>, 3> guidePictures_; // light, colour + roughness, direction + metal
    std::vector<float> guideDepth_;
    struct DenoiserScratch {
        std::vector<std::uint8_t> shown;
        std::vector<Float3> color, albedo, shine, normal, motion, out;
        std::vector<float> rough, depth;
        std::vector<std::uint16_t> texels;
    } denoiserScratch_;
    Float3 guideEye_{};
    bool aaHasHistory_{};
    rhi::TextureHandle hdr_{};
    rhi::TextureViewHandle hdrView_{};
    rhi::TextureHandle depth_{};
    rhi::TextureViewHandle depthView_{};
    rhi::SamplerHandle depthSampler_{};
    rhi::TextureHandle capture_{};
    rhi::BufferHandle triangleIndices_{};
    rhi::BufferHandle presentConstants_{};
    rhi::SamplerHandle presentSampler_{};
    rhi::BindGroupLayoutHandle presentLayout_{};
    rhi::BindGroupHandle presentGroup_{};
    rhi::BufferHandle aoConstants_{};
    struct SplitCachedStage {rhi::BindGroupLayoutHandle layout; rhi::ComputePipelineHandle pipeline;};
    std::unordered_map<const std::byte*,SplitCachedStage> splitStageCache_;
    struct SplitCachedBuffer {rhi::BufferHandle buffer; std::size_t bytes;};
    std::unordered_map<std::string,SplitCachedBuffer> splitBufferCache_;
    rhi::BindGroupLayoutHandle splitProbeLayout_{};
    rhi::ComputePipelineHandle splitProbePipeline_{};
    SplitRcProbeLayoutCache splitProbeLayoutCache_{};
    // Cached full-resolution indirect diffuse output, valid only for exact static repeats.
    bool splitStaticFrameValid_{};
    std::uint64_t splitGridRevision_{}, splitFrameGridRevision_{};
    std::vector<float> splitStaticFrameKey_;
    rhi::BindGroupLayoutHandle splitTraceLayout_{};
    rhi::ComputePipelineHandle splitTracePipeline_{};
    rhi::BindGroupLayoutHandle splitSurfaceLayout_{};
    rhi::ComputePipelineHandle splitSurfacePipeline_{};
    rhi::BindGroupHandle splitSurfaceGroup_{};
    rhi::BufferHandle splitSurfaceBuffer_{};
    std::uint32_t splitSurfaceCount_{};
    rhi::BindGroupLayoutHandle aoLayout_{};
    rhi::GraphicsPipelineHandle aoPipeline_{};
    rhi::GraphicsPipelineHandle tracedAoPipeline_{};
    rhi::GraphicsPipelineHandle giPipeline_{};
    rhi::GraphicsPipelineHandle restirGiPipeline_{};
    rhi::GraphicsPipelineHandle giTemporalPipeline_{};
    rhi::GraphicsPipelineHandle giUpsamplePipeline_{};
    // One-bounce GI at half resolution: raw rays, then an accumulated history (two, alternating).
    rhi::TextureHandle giRaw_{};
    rhi::TextureViewHandle giRawView_{};
    std::array<rhi::TextureHandle, 2> giHistory_{};
    std::array<rhi::TextureViewHandle, 2> giHistoryViews_{};
    std::array<rhi::BindGroupHandle, 2> giTemporalGroups_{};   // reads giRaw_ + history[i]
    std::array<rhi::BindGroupHandle, 2> giUpsampleGroups_{};   // reads history[i]
    std::size_t giHistoryIndex_{};   // history written last frame
    float gridLayout_{}; // dense word offset or negative sparse mode
    bool historyValid_{};
    bool giDenoiserWasEnabled_{};
    std::array<float, 12> giLightKey_{};
    bool giLightKeyValid_{};
    Float3 giSunDirection_{0.0F, 1.0F, 0.0F};
    Matrix previousViewProjection_{};
    Float3 previousCamera_{};
    [[nodiscard]] std::uint32_t halfWidth() const noexcept { return std::max(1U, (width_ + 1U) / 2U); }
    [[nodiscard]] std::uint32_t halfHeight() const noexcept { return std::max(1U, (height_ + 1U) / 2U); }
    static constexpr std::size_t kRcLevels = 4U;
    static constexpr std::uint32_t kRcBaseSpacing = 8U;      // pixels between level-0 probes
    static constexpr std::uint32_t kRcBaseDirections = 4U;   // level-0 direction map is 4 x 4
    rhi::GraphicsPipelineHandle rcCascadePipeline_{};
    rhi::GraphicsPipelineHandle rcGatherPipeline_{};
    std::array<rhi::BufferHandle, kRcLevels + 1U> rcConstants_{};
    std::array<rhi::BindGroupHandle, kRcLevels + 1U> rcGroups_{};
    std::array<rhi::TextureHandle, kRcLevels> rcTextures_{};
    std::array<rhi::TextureViewHandle, kRcLevels> rcViews_{};
    rhi::TextureHandle rcDummy_{};
    rhi::TextureViewHandle rcDummyView_{};
    rhi::BufferHandle gridPalette_{};
    rhi::TextureHandle giTexture_{};
    rhi::TextureViewHandle giView_{};
    rhi::BufferHandle gridBuffer_{};
    std::unique_ptr<CrystalLightPass> crystalLight_;
    std::unique_ptr<CrystalPass> crystals_; // made when the first see-through crystal appears
    std::unique_ptr<render::OpenPbrRestirGpuExecutor> restirExecutor_;
    std::vector<render::OpenPbrShadeInputGpu> restirInputs_;
    bool restirSeeded_{};
    std::unique_ptr<render::WaterWhitewaterGpuExecutor> whitewaterExecutor_;
    std::vector<render::WaterFxSampleGpu> whitewaterSamples_;
    bool crystalsFailed_{};
    std::size_t gridCapacity_{};
    bool gridUploaded_{};
    render::SceneVoxelGrid grid_;
    GridStream gridStream_;
    rhi::BufferHandle stagedBuffer_{}, stagedPalette_{};
    std::size_t stagedCapacity_{};
    struct CachedLightProxy {
        render::PolygonLightProxy proxy;
        std::uint64_t frame{};
    };
    std::unordered_map<std::uint64_t, CachedLightProxy> lightProxies_;
    std::vector<render::SceneGridObject> gridObjects_;
    rhi::TextureHandle aoTexture_{};
    rhi::TextureViewHandle aoView_{};
    rhi::BindGroupHandle aoGroup_{};
    rhi::GraphicsPipelineHandle presentPipelineOffscreen_{};
    rhi::GraphicsPipelineHandle presentPipelineSwapchain_{};
    rhi::FenceHandle lastFence_{};
    std::array<render::LocalReflectionCaptureGpu,2> localReflectionGpu_{};
    std::vector<render::ProbeFloat4> localProbeWords_;
    std::uint64_t localProbeGeneration_{};
    std::uint64_t probeSourceRevision_{~std::uint64_t{0}};
    const IrradianceProbeGrid* probeSourceGrid_{};
    std::unique_ptr<IrradianceProbeGrid> bakedProbes_; std::future<IrradianceProbeGrid> nextProbes_; std::vector<float> probeKey_, nextProbeKey_; std::uint64_t bakedRevision_{}, probeBakedSource_{};
    const ReflectionProbe* probeSourceVolumes_{};
    const ReflectionProbeRadiance* probeSourceCaptures_{};
    render::EnvironmentLightingGpuResources lighting_{}, otherLighting_{}; // the other: with studio lamps, or without
    render::CascadedShadowAtlasResources atlas_{};
    render::LiveEnvironmentRendererResources live_{};
    rhi::TextureHandle worldTexture_{};
    rhi::TextureViewHandle worldView_{};
    std::shared_ptr<const Hdri> bakedHdri_;
    std::uint32_t worldRevision_{};
    bool livePalette_{}; // material shader live_ was built with (F6 swaps it)
    std::vector<float> skyKey_;
    EnvironmentCube sheSourceRadiance_;
    std::optional<std::future<std::optional<SheFitResult>>> pendingSheFit_;
    std::uint64_t pendingSheSourceHash_{};
    std::uint64_t currentSheSourceHash_{};
    bool sheFitFailedForSky_{};
    SkySampler sky_;
    int skyElevationDegrees_{};
    bool skyModelValid_{};
    Clock::time_point skyModelTime_{};
    static constexpr std::uint32_t kSkyWidth = 128U, kSkyHeight = 64U, kSkyIrradianceWidth = 32U, kSkyIrradianceHeight = 16U;
    rhi::TextureHandle skyRadianceTexture_{}, skyIrradianceTexture_{};
    rhi::TextureViewHandle skyRadianceView_{}, skyIrradianceView_{};
    rhi::SamplerHandle skySampler_{};
    PresentSky presentSky_;
    WeatherLight weather_{}; Float3 drawnSky_{}; // light_by_weather
    // The weather as it goes on (pass_weather): the sky now, the one it comes from, how far one has turned into the other
    Sky sky_now_{}, sky_past_{};
    float skyMix_{1.0F}; bool skyStarted_{}; double skySeconds_{};
    float rainNow_{}, wet_{}, wetWanted_{}, flash_{}, wetPassed_{-1.0F}; // the last: seconds since the frame before; below 0: the clock jumped
    std::array<float, 4> rainPlace_{}, rainFall_{}, rainGrid_{};
    static constexpr std::uint32_t kAerialSlices = 9U, kAerialHeights = 16U, kAerialDistances = 24U;
    rhi::TextureHandle aerialTransmittance_{}, aerialInscatter_{};
    rhi::TextureViewHandle aerialTransmittanceView_{}, aerialInscatterView_{};
    rhi::SamplerHandle aerialSampler_{};
    std::vector<float> aerialKey_;
    // Surface records and, for traced light, the whole scene (src/player/effects_scene.hpp)
    EffectsScene effectsScene_;
    bool hybridPaths_{};
    std::vector<EffectsInstance> sceneInstances_;
    rhi::BufferHandle effectsFrame_, effectsBulk_;
    std::vector<EffectsRow> uploadedSurfaces_;
    std::size_t effectsFrameBytes_{}, effectsBulkBytes_{};
    std::uint64_t effectsBulkRevision_{};
    bool surfaceRecords_{};
    std::unordered_map<GameObjectId, VoxelMesh> voxelMeshes_;
    const bool shareMeshes_ = [] {
        const char* flag = std::getenv("DVE_SHARE_MESHES");
        return !flag || std::strcmp(flag, "0") != 0;
    }();
    std::map<MeshKey, PolygonMesh> polygonMeshes_;
    std::unordered_map<std::uint64_t, VoxelMesh> sharedVoxelMeshes_; // by GameRenderObject::sharedShape
    std::unordered_map<GameObjectId, LodHistory> polygonLods_;
    std::vector<render::LivePolygonDraw> draws_;
    std::uint64_t frameIndex_{};
    std::array<float,3> cameraResponse_{1,1,1};
    float exposure_{1.0F};
    RenderEnvironment::Vision vision_{};
    std::array<float, 4> night_{};
    std::array<float, 72> lamps_{};      // GpuLiveOtherLight: lamps, blackShadow, shadowGrid
    std::uint32_t mapsHeld_{};           // room in the shadow atlas
    std::array<float, 12> contact_{};   // contact shadows of this frame, 0 none: gContact and the two rows after it
    std::array<float, 4> band_{}, bandMore_{};
    Float3 skyColor_{};
    bool bakedStudio_{};
    std::uint32_t tonemapOperator_{};
    mutable Rgba8Image frame_;
    bool rendered_{};
    bool captured_{};
    mutable bool unread_{};    // the card has a newer picture than frame_
    // RealTimeParticle volume: light and transmittance at render size, composited by the present
    // pass. Cell buffers rotate so a frame still in flight keeps the cells it was recorded with.
    // Same graphics queue as the consuming volume pass. One persistent map
    // with a read-to-write dependency across frames and no host readback.
    static constexpr unsigned photonCount=384*384;
    static constexpr unsigned photonScratch=512*512*3+112*72*96+photonCount;
    static constexpr unsigned photonWords=photonScratch+512*512*3+112*72*96/64;
    struct ReceiverHistory {
        std::uint64_t frame{};
        unsigned mode{},bounces{},length{},phase{};
        float index{},angle{};
        double seconds{};
    } receiver_;
    static bool labSetting(const char* name,bool fallback) {
        return env_toggle(name,fallback);
    }
    ResidentFoundry resident_;
    double rtpGpuMs_{};
    rhi::BufferHandle photonMap_{};
    rhi::BindGroupLayoutHandle photonLayout_{};
    rhi::ComputePipelineHandle photonTrace_{},photonClear_{},photonResolve_{};
    static constexpr std::size_t kRtpFrames = 3U;
    struct RtpFrame {
        rhi::BindGroupHandle photonGroup{};
        bool usesPhotons{},deviceCells{};
        rhi::BufferHandle cells{}, constants{};
        std::size_t cellBytes{};
        rhi::BindGroupHandle group{};
        std::uint64_t revision{};
    };
    std::array<RtpFrame, kRtpFrames> rtpFrames_{};
    std::size_t rtpFrame_{};
    rhi::BindGroupLayoutHandle rtpLayout_{};
    rhi::GraphicsPipelineHandle rtpPipeline_{};
    rhi::TextureHandle rtpTexture_{};
    rhi::TextureViewHandle rtpView_{};
    bool rtpPresentGroupsReady_{};
    std::vector<std::uint32_t> rtpWords_;
    bool rtpActive_{};
    std::unique_ptr<BubblePass> bubbles_;
    FinishFloat4 whitewaterFx_{};
    PlayerRenderStats stats_{};
    bool traceFrames_ = options_.liveGpuTimings || [] {
        const auto* flag = std::getenv("DVE_FRAME_TRACE");
        return flag && *flag && std::strcmp(flag, "0") != 0;
    }();
    rhi::DeviceStatistics traceStart_{};
};

} // namespace

bool vulkan_player_renderer_available() noexcept { return shader_blobs::available(); }

std::unique_ptr<IPlayerRenderer> make_vulkan_player_renderer(const VulkanPlayerRendererOptions& options,
                                                             std::string* error) {
    auto renderer = std::make_unique<VulkanPlayerRenderer>(options);
    if (!renderer->initialize(error)) return nullptr;
    return renderer;
}

} // namespace dve::player
