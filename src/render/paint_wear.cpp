#include "dve/render/paint_wear.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace dve {
namespace hl {
// As much of HLSL as the shared text needs
using uint = std::uint32_t;
struct float2 { float x{}, y{}; float2() = default; float2(float a, float b) : x(a), y(b) {} };
struct float3 { float x{}, y{}, z{}; float3() = default; float3(float a, float b, float c) : x(a), y(b), z(c) {} };
inline float2 operator*(float2 a, float s) { return {a.x * s, a.y * s}; }
inline float2 operator+(float2 a, float2 b) { return {a.x + b.x, a.y + b.y}; }
inline float3 operator*(float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float3 operator+(float3 a, float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline float saturate(float x) { return std::clamp(x, 0.0F, 1.0F); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
using std::abs; using std::asin; using std::atan2; using std::cos; using std::exp; using std::floor; using std::log; using std::max; using std::min; using std::sin; using std::sqrt;
#define DVE_WEAR_LOOP
#include "../../shaders/common/paint_wear.hlsli"
} // namespace hl

namespace {
static_assert(sizeof(hl::PaintWear) == 36U * sizeof(float) && sizeof(hl::WearSkin) == 6U * sizeof(float));
Float3 plus(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 times(Float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot3(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 unit(Float3 a) { const float l = std::sqrt(dot3(a, a)); return l > 0.0F ? times(a, 1.0F / l) : a; }
} // namespace

SurfaceWearPoint apply_surface_wear(VoxelMaterialDefinition& m, Float4& base, Float3& normal, Float3 worldFace, Float3 p, Float3 face, const std::array<Float3, 3>& axes, float blur, float chance) noexcept {
    SurfaceWearPoint o;
    const SurfaceWear& w = m.wear;
    if (!surface_wear_present(w)) return o;
    const bool coated = m.shadingModel == MaterialShadingModel::ClearCoat && m.clearCoat > 0.0F;
    o.worn = true; o.blur = blur;
    o.dials = {w.amount, w.spacing, w.length, w.width, w.direction, w.spread, w.second, w.secondTurn, w.curve, w.wander, w.patches, w.patchSize, w.haze, w.deep, w.rainbow, w.seed,
               w.flakes, w.flakeSize, w.flakeTilt, w.flakeHue, w.wax, w.streaks, m.clearCoatRoughness, coated ? 1.0F : 0.0F, w.pits, w.pitSize, w.runs, w.prints,
               w.scrapes, w.gouges, w.tarnish, w.grain, w.lines, w.whiten, w.leather, w.leatherSize};
    const auto wear = std::bit_cast<hl::PaintWear>(o.dials);
    const int side = hl::WearFacing({face.x, face.y, face.z}, chance);
    o.at = side == 0 ? std::array{p.z, p.y} : side == 1 ? std::array{p.x, p.z} : std::array{p.x, p.y};
    o.u = unit(axes[side == 0 ? 2U : 0U]); o.v = unit(axes[side == 1 ? 2U : 1U]);
    const hl::WearSkin skin = hl::WearOf(wear, {o.at[0], o.at[1]}, blur);
    o.skin = std::bit_cast<std::array<float, 6>>(skin);
    const hl::WornSurface s = hl::WearSurface(wear, skin, {base.x, base.y, base.z}, m.metallic, m.roughness, coated ? m.clearCoat : 0.0F, m.clearCoatRoughness);
    base.x = s.base.x; base.y = s.base.y; base.z = s.base.z; m.metallic = s.metallic; m.roughness = s.roughness;
    if (coated) { m.clearCoat = s.coat; m.clearCoatRoughness = s.coatRoughness; }
    const float way = dot3(normal, worldFace) < 0.0F ? -1.0F : 1.0F;
    normal = unit(plus(normal, times(plus(times(o.u, skin.leanX), times(o.v, skin.leanY)), way)));
    return o;
}

Float3 surface_wear_light(const SurfaceWearPoint& o, const VoxelMaterialDefinition& m, Float4 base, Float3 n, Float3 view, Float3 light) noexcept {
    if (!o.worn) return {};
    const float nl = std::clamp(dot3(n, light), 0.0F, 1.0F);
    if (nl <= 0.0F) return {};
    const Float3 h = unit(plus(view, light));
    const float hn = std::max(dot3(h, n), 0.05F);
    const Float3 u = unit(plus(o.u, times(n, -dot3(n, o.u)))), v = unit(plus(o.v, times(n, -dot3(n, o.v))));
    const hl::float3 c = hl::WearLight(std::bit_cast<hl::PaintWear>(o.dials), std::bit_cast<hl::WearSkin>(o.skin), {o.at[0], o.at[1]}, {dot3(h, u) / hn, dot3(h, v) / hn}, o.blur,
                                       {base.x, base.y, base.z}, m.metallic, m.clearCoat, std::clamp(dot3(n, view), 0.0F, 1.0F), nl, std::clamp(dot3(view, h), 0.0F, 1.0F));
    return {c.x, c.y, c.z};
}
float surface_wear_keeps(const SurfaceWearPoint& o) noexcept { return o.worn ? hl::WearKeeps(std::bit_cast<hl::PaintWear>(o.dials)) : 1.0F; }
} // namespace dve
