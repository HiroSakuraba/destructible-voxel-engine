#include "dve/material_painter_core.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float saturate(float x) noexcept {
    if (!std::isfinite(x)) return 0.0F;
    return std::clamp(x, 0.0F, 1.0F);
}
[[nodiscard]] float lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }
[[nodiscard]] Float3 add3(const Float3& a, const Float3& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] Float3 sub3(const Float3& a, const Float3& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Float3 scale3(const Float3& a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] Float3 lerp3(const Float3& a, const Float3& b, float t) noexcept {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}
[[nodiscard]] float dot3(const Float3& a, const Float3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
[[nodiscard]] Float3 cross3(const Float3& a, const Float3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] float len3(const Float3& v) noexcept { return std::sqrt(std::max(dot3(v, v), 0.0F)); }
[[nodiscard]] Float3 normalize_or(const Float3& v, const Float3& fb) noexcept {
    const float l = len3(v);
    return (l > 1e-7F) ? scale3(v, 1.0F / l) : fb;
}

[[nodiscard]] std::uint32_t hash_u32(std::uint32_t x) noexcept {
    x ^= x >> 16U;
    x *= 0x7feb352dU;
    x ^= x >> 15U;
    x *= 0x846ca68bU;
    x ^= x >> 16U;
    return x;
}

[[nodiscard]] float unit_hash(std::uint32_t h) noexcept {
    return static_cast<float>(h >> 8U) * (1.0F / 16777216.0F);
}

// 3D value-noise fBm for seam-free world-space smart-mask grunge breakup.
[[nodiscard]] float noise_3d(const Float3& p, std::uint32_t seed) noexcept {
    const int ix = static_cast<int>(std::floor(p.x));
    const int iy = static_cast<int>(std::floor(p.y));
    const int iz = static_cast<int>(std::floor(p.z));
    const float fx = p.x - static_cast<float>(ix);
    const float fy = p.y - static_cast<float>(iy);
    const float fz = p.z - static_cast<float>(iz);
    const float ux = fx * fx * (3.0F - 2.0F * fx);
    const float uy = fy * fy * (3.0F - 2.0F * fy);
    const float uz = fz * fz * (3.0F - 2.0F * fz);
    auto h3 = [&](int x, int y, int z) {
        return unit_hash(hash_u32(static_cast<std::uint32_t>(x) * 0x8da6b343U ^
                                  static_cast<std::uint32_t>(y) * 0xd8163841U ^
                                  static_cast<std::uint32_t>(z) * 0xcb1ab31fU ^ seed));
    };
    const float c000 = h3(ix, iy, iz), c100 = h3(ix + 1, iy, iz);
    const float c010 = h3(ix, iy + 1, iz), c110 = h3(ix + 1, iy + 1, iz);
    const float c001 = h3(ix, iy, iz + 1), c101 = h3(ix + 1, iy, iz + 1);
    const float c011 = h3(ix, iy + 1, iz + 1), c111 = h3(ix + 1, iy + 1, iz + 1);
    const float x00 = lerp(c000, c100, ux);
    const float x10 = lerp(c010, c110, ux);
    const float x01 = lerp(c001, c101, ux);
    const float x11 = lerp(c011, c111, ux);
    return lerp(lerp(x00, x10, uy), lerp(x01, x11, uy), uz);
}

[[nodiscard]] float fbm_3d(const Float3& p, std::uint32_t seed) noexcept {
    float sum = 0.0F;
    float norm = 0.0F;
    float amp = 1.0F;
    Float3 q = p;
    for (int i = 0; i < 3; ++i) {
        sum += amp * noise_3d(q, seed + static_cast<std::uint32_t>(i) * 0x9e3779b9U);
        norm += amp;
        amp *= 0.5F;
        q = scale3(q, 2.03F);
    }
    return norm > 0.0F ? sum / norm : 0.5F;
}

[[nodiscard]] bool intersect_ray_triangle(
    const Float3& orig,
    const Float3& dir,
    const Float3& v0,
    const Float3& v1,
    const Float3& v2,
    float tMin,
    float tMax,
    float& outT) noexcept {
    const Float3 e1 = sub3(v1, v0);
    const Float3 e2 = sub3(v2, v0);
    const Float3 pvec = cross3(dir, e2);
    const float det = dot3(e1, pvec);
    if (std::abs(det) < 1e-8F) return false;
    const float invDet = 1.0F / det;
    const Float3 tvec = sub3(orig, v0);
    const float u = dot3(tvec, pvec) * invDet;
    if (u < 0.0F || u > 1.0F) return false;
    const Float3 qvec = cross3(tvec, e1);
    const float v = dot3(dir, qvec) * invDet;
    if (v < 0.0F || u + v > 1.0F) return false;
    const float t = dot3(e2, qvec) * invDet;
    if (t < tMin || t > tMax) return false;
    outT = t;
    return true;
}

void build_onb(const Float3& n, Float3& t, Float3& b) noexcept {
    const Float3 ref = (std::abs(n.y) < 0.9F) ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F};
    t = normalize_or(cross3(ref, n), {1.0F, 0.0F, 0.0F});
    b = normalize_or(cross3(n, t), {0.0F, 0.0F, 1.0F});
}

[[nodiscard]] float trace_closest_hit(
    const PainterMeshView& mesh,
    const Float3& orig,
    const Float3& dir,
    float tMin,
    float tMax) noexcept {
    float bestT = tMax;
    bool hit = false;
    const std::size_t nTri = mesh.indices.size() / 3U;
    for (std::size_t t = 0; t < nTri; ++t) {
        const std::uint32_t i0 = mesh.indices[t * 3U + 0U];
        const std::uint32_t i1 = mesh.indices[t * 3U + 1U];
        const std::uint32_t i2 = mesh.indices[t * 3U + 2U];
        float hitT = 0.0F;
        if (intersect_ray_triangle(orig, dir, mesh.positions[i0], mesh.positions[i1], mesh.positions[i2],
                                   tMin, bestT, hitT)) {
            bestT = hitT;
            hit = true;
        }
    }
    return hit ? bestT : -1.0F;
}

// Computes signed per-vertex mean curvature estimate from neighbor vertex-normal divergence:
// convex corners have (p_i - p_j) . (n_i - n_j) > 0, concave creases < 0.
[[nodiscard]] std::vector<float> compute_vertex_curvature(const PainterMeshView& mesh, float scale) {
    const std::size_t nVerts = mesh.positions.size();
    std::vector<float> accum(nVerts, 0.0F);
    std::vector<float> weight(nVerts, 0.0F);

    auto add_edge = [&](std::uint32_t a, std::uint32_t b) {
        const Float3 dp = sub3(mesh.positions[a], mesh.positions[b]);
        const float d2 = dot3(dp, dp);
        if (d2 < 1e-10F) return;
        const Float3 dn = sub3(mesh.normals[a], mesh.normals[b]);
        const float k = dot3(dp, dn) / d2;
        accum[a] += k;
        weight[a] += 1.0F;
        accum[b] += k;
        weight[b] += 1.0F;
    };

    const std::size_t nTri = mesh.indices.size() / 3U;
    for (std::size_t t = 0; t < nTri; ++t) {
        const std::uint32_t i0 = mesh.indices[t * 3U + 0U];
        const std::uint32_t i1 = mesh.indices[t * 3U + 1U];
        const std::uint32_t i2 = mesh.indices[t * 3U + 2U];
        add_edge(i0, i1);
        add_edge(i1, i2);
        add_edge(i2, i0);
    }

    std::vector<float> curv(nVerts, 0.5F);
    for (std::size_t i = 0; i < nVerts; ++i) {
        const float k = (weight[i] > 0.0F) ? (accum[i] / weight[i]) : 0.0F;
        curv[i] = saturate(0.5F + 0.5F * std::tanh(k * scale * 0.35F));
    }
    return curv;
}

template <typename T>
void dilate_buffer(
    std::vector<T>& buf,
    const std::vector<std::uint8_t>& validMask,
    std::uint32_t w,
    std::uint32_t h,
    std::uint32_t passes) {
    if (passes == 0 || buf.size() != static_cast<std::size_t>(w) * h) return;
    std::vector<std::uint8_t> curMask = validMask;
    std::vector<std::uint8_t> nextMask = curMask;
    std::vector<T> nextBuf = buf;

    for (std::uint32_t p = 0; p < passes; ++p) {
        bool anyFilled = false;
        for (std::uint32_t y = 0; y < h; ++y) {
            for (std::uint32_t x = 0; x < w; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * w + x;
                if (curMask[idx]) continue;
                int found = 0;
                T sample{};
                for (int dy = -1; dy <= 1 && !found; ++dy) {
                    const int ny = static_cast<int>(y) + dy;
                    if (ny < 0 || ny >= static_cast<int>(h)) continue;
                    for (int dx = -1; dx <= 1 && !found; ++dx) {
                        const int nx = static_cast<int>(x) + dx;
                        if (nx < 0 || nx >= static_cast<int>(w)) continue;
                        const std::size_t nIdx = static_cast<std::size_t>(ny) * w + static_cast<std::size_t>(nx);
                        if (curMask[nIdx]) {
                            sample = buf[nIdx];
                            found = 1;
                        }
                    }
                }
                if (found) {
                    nextBuf[idx] = sample;
                    nextMask[idx] = 1U;
                    anyFilled = true;
                }
            }
        }
        buf.swap(nextBuf);
        curMask.swap(nextMask);
        nextBuf = buf;
        nextMask = curMask;
        if (!anyFilled) break;
    }
}

[[nodiscard]] float blend_channel(float base, float top, float alpha, PainterLayerBlend mode) noexcept {
    float r = top;
    switch (mode) {
        case PainterLayerBlend::Multiply: r = base * top; break;
        case PainterLayerBlend::Add: r = saturate(base + top); break;
        case PainterLayerBlend::Overlay:
            r = (base < 0.5F) ? (2.0F * base * top) : (1.0F - 2.0F * (1.0F - base) * (1.0F - top));
            break;
        case PainterLayerBlend::Normal:
        case PainterLayerBlend::HeightBlend:
        default: r = top; break;
    }
    return lerp(base, r, saturate(alpha));
}

}  // namespace

BakedMeshMaps bake_mesh_maps(const PainterMeshView& mesh, const MeshBakeConfig& config) {
    BakedMeshMaps out{};
    const std::uint32_t w = std::max(config.width, 1U);
    const std::uint32_t h = std::max(config.height, 1U);
    const std::size_t count = static_cast<std::size_t>(w) * h;

    out.width = w;
    out.height = h;
    out.coverage.assign(count, 0U);
    out.worldPosition.assign(count, {});
    out.position01.assign(count, {0.5F, 0.5F, 0.5F});
    out.worldNormal.assign(count, {0.0F, 1.0F, 0.0F});
    out.curvature.assign(count, 0.5F);
    out.ambientOcclusion.assign(count, 1.0F);
    out.thickness.assign(count, 1.0F);
    out.idColor.assign(count, {1.0F, 1.0F, 1.0F});

    if (mesh.positions.empty() || mesh.normals.size() != mesh.positions.size() ||
        mesh.uvs.size() != mesh.positions.size() || mesh.indices.size() < 3U) {
        return out;
    }

    // Compute mesh AABB
    Float3 bMin{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(),
                std::numeric_limits<float>::infinity()};
    Float3 bMax{-std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity()};
    for (const auto& p : mesh.positions) {
        bMin.x = std::min(bMin.x, p.x); bMin.y = std::min(bMin.y, p.y); bMin.z = std::min(bMin.z, p.z);
        bMax.x = std::max(bMax.x, p.x); bMax.y = std::max(bMax.y, p.y); bMax.z = std::max(bMax.z, p.z);
    }
    out.boundsMin = bMin;
    out.boundsMax = bMax;
    const Float3 bSpan{
        std::max(bMax.x - bMin.x, 1e-5F),
        std::max(bMax.y - bMin.y, 1e-5F),
        std::max(bMax.z - bMin.z, 1e-5F),
    };

    const auto vertCurv = compute_vertex_curvature(mesh, config.curvatureScale);

    // Rasterize triangles in UV space
    const std::size_t nTri = mesh.indices.size() / 3U;
    for (std::size_t t = 0; t < nTri; ++t) {
        const std::uint32_t i0 = mesh.indices[t * 3U + 0U];
        const std::uint32_t i1 = mesh.indices[t * 3U + 1U];
        const std::uint32_t i2 = mesh.indices[t * 3U + 2U];

        const Float2 uv0{mesh.uvs[i0].x * static_cast<float>(w), mesh.uvs[i0].y * static_cast<float>(h)};
        const Float2 uv1{mesh.uvs[i1].x * static_cast<float>(w), mesh.uvs[i1].y * static_cast<float>(h)};
        const Float2 uv2{mesh.uvs[i2].x * static_cast<float>(w), mesh.uvs[i2].y * static_cast<float>(h)};

        const float area = (uv1.x - uv0.x) * (uv2.y - uv0.y) - (uv2.x - uv0.x) * (uv1.y - uv0.y);
        if (std::abs(area) < 1e-7F) continue;
        const float invArea = 1.0F / area;

        const int minX = std::clamp(static_cast<int>(std::floor(std::min({uv0.x, uv1.x, uv2.x}))), 0, static_cast<int>(w) - 1);
        const int maxX = std::clamp(static_cast<int>(std::ceil(std::max({uv0.x, uv1.x, uv2.x}))), 0, static_cast<int>(w) - 1);
        const int minY = std::clamp(static_cast<int>(std::floor(std::min({uv0.y, uv1.y, uv2.y}))), 0, static_cast<int>(h) - 1);
        const int maxY = std::clamp(static_cast<int>(std::ceil(std::max({uv0.y, uv1.y, uv2.y}))), 0, static_cast<int>(h) - 1);

        const Float3 triId = (t < mesh.triangleIdColors.size()) ? mesh.triangleIdColors[t] : Float3{1.0F, 1.0F, 1.0F};

        for (int y = minY; y <= maxY; ++y) {
            const float py = static_cast<float>(y) + 0.5F;
            for (int x = minX; x <= maxX; ++x) {
                const float px = static_cast<float>(x) + 0.5F;
                const float w0 = ((uv1.x - px) * (uv2.y - py) - (uv2.x - px) * (uv1.y - py)) * invArea;
                const float w1 = ((uv2.x - px) * (uv0.y - py) - (uv0.x - px) * (uv2.y - py)) * invArea;
                const float w2 = 1.0F - w0 - w1;
                if (w0 < -1e-4F || w1 < -1e-4F || w2 < -1e-4F) continue;

                const std::size_t idx = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
                const Float3 wp = add3(add3(scale3(mesh.positions[i0], w0), scale3(mesh.positions[i1], w1)),
                                       scale3(mesh.positions[i2], w2));
                const Float3 wn = normalize_or(
                    add3(add3(scale3(mesh.normals[i0], w0), scale3(mesh.normals[i1], w1)),
                         scale3(mesh.normals[i2], w2)),
                    {0.0F, 1.0F, 0.0F});

                out.coverage[idx] = 1U;
                out.worldPosition[idx] = wp;
                out.position01[idx] = {
                    saturate((wp.x - bMin.x) / bSpan.x),
                    saturate((wp.y - bMin.y) / bSpan.y),
                    saturate((wp.z - bMin.z) / bSpan.z),
                };
                out.worldNormal[idx] = wn;
                out.curvature[idx] = saturate(vertCurv[i0] * w0 + vertCurv[i1] * w1 + vertCurv[i2] * w2);
                out.idColor[idx] = triId;
            }
        }
    }

    // Ray-traced Ambient Occlusion & Thickness for covered texels
    const float rayBias = 1e-3F * std::max({bSpan.x, bSpan.y, bSpan.z, 0.1F});
    for (std::size_t idx = 0; idx < count; ++idx) {
        if (!out.coverage[idx]) continue;
        const Float3 wp = out.worldPosition[idx];
        const Float3 wn = out.worldNormal[idx];
        Float3 T{}, B{};
        build_onb(wn, T, B);

        // Cosine-weighted Fibonacci hemisphere for AO
        if (config.aoRays > 0U) {
            std::uint32_t hits = 0U;
            const Float3 orig = add3(wp, scale3(wn, rayBias));
            const float rot = unit_hash(hash_u32(static_cast<std::uint32_t>(idx) ^ config.seed)) * kTwoPi;
            for (std::uint32_t r = 0; r < config.aoRays; ++r) {
                const float u1 = (static_cast<float>(r) + 0.5F) / static_cast<float>(config.aoRays);
                const float phi = rot + static_cast<float>(r) * 2.39996323F;
                const float sinT = std::sqrt(u1);
                const float cosT = std::sqrt(std::max(1.0F - u1, 0.0F));
                const Float3 dir = normalize_or(
                    add3(add3(scale3(T, sinT * std::cos(phi)), scale3(B, sinT * std::sin(phi))), scale3(wn, cosT)),
                    wn);
                if (trace_closest_hit(mesh, orig, dir, 0.0F, config.aoMaxDistance) >= 0.0F) {
                    ++hits;
                }
            }
            out.ambientOcclusion[idx] = saturate(1.0F - static_cast<float>(hits) / static_cast<float>(config.aoRays));
        }

        // Inverted-normal cone rays for thickness
        if (config.thicknessRays > 0U) {
            const Float3 negN = scale3(wn, -1.0F);
            const Float3 orig = add3(wp, scale3(negN, rayBias));
            float distSum = 0.0F;
            for (std::uint32_t r = 0; r < config.thicknessRays; ++r) {
                const float u1 = (static_cast<float>(r) + 0.5F) / static_cast<float>(config.thicknessRays) * 0.65F;
                const float phi = static_cast<float>(r) * 2.39996323F;
                const float sinT = std::sqrt(u1);
                const float cosT = std::sqrt(std::max(1.0F - u1, 0.0F));
                const Float3 dir = normalize_or(
                    add3(add3(scale3(T, sinT * std::cos(phi)), scale3(B, sinT * std::sin(phi))), scale3(negN, cosT)),
                    negN);
                const float tHit = trace_closest_hit(mesh, orig, dir, 0.0F, config.thicknessMaxDistance);
                distSum += (tHit >= 0.0F) ? tHit : config.thicknessMaxDistance;
            }
            const float avgDist = distSum / static_cast<float>(config.thicknessRays);
            out.thickness[idx] = saturate(avgDist / std::max(config.thicknessMaxDistance, 1e-4F));
        }
    }

    // UV seam gutter dilation
    if (config.gutterDilationPixels > 0U) {
        dilate_buffer(out.worldPosition, out.coverage, w, h, config.gutterDilationPixels);
        dilate_buffer(out.position01, out.coverage, w, h, config.gutterDilationPixels);
        dilate_buffer(out.worldNormal, out.coverage, w, h, config.gutterDilationPixels);
        dilate_buffer(out.curvature, out.coverage, w, h, config.gutterDilationPixels);
        dilate_buffer(out.ambientOcclusion, out.coverage, w, h, config.gutterDilationPixels);
        dilate_buffer(out.thickness, out.coverage, w, h, config.gutterDilationPixels);
        dilate_buffer(out.idColor, out.coverage, w, h, config.gutterDilationPixels);
    }

    return out;
}

std::vector<float> evaluate_smart_mask(const BakedMeshMaps& maps, const SmartMaskConfig& config) {
    const std::size_t count = static_cast<std::size_t>(maps.width) * maps.height;
    std::vector<float> mask(count, 1.0F);
    if (config.preset == SmartMaskPreset::Disabled || count == 0) return mask;

    const float balance = saturate(config.balance);
    const float contrast = saturate(config.contrast);
    const float band = std::max(1.0F - contrast * 0.92F, 0.04F);
    const float grunge = saturate(config.grungeAmount);

    for (std::size_t i = 0; i < count; ++i) {
        const float n3d = fbm_3d(scale3(maps.worldPosition[i], config.grungeScale), config.seed);
        float raw = 0.0F;
        switch (config.preset) {
            case SmartMaskPreset::MetalEdgeWear: {
                // Highlight convex edges (curvature > 0.5)
                const float convex = saturate((maps.curvature[i] - 0.5F) * 2.0F);
                raw = saturate(convex * (1.0F + 0.65F * grunge) + (n3d - 0.5F) * grunge * 0.8F);
                break;
            }
            case SmartMaskPreset::CavityDirt: {
                const float concave = saturate((0.5F - maps.curvature[i]) * 2.0F);
                const float occ = 1.0F - maps.ambientOcclusion[i];
                raw = saturate(std::max(concave, occ) + (n3d - 0.5F) * grunge * 0.6F);
                break;
            }
            case SmartMaskPreset::TopDownDustOrMoss: {
                const float up = saturate(maps.worldNormal[i].y);
                raw = saturate(up * (0.4F + 0.6F * maps.ambientOcclusion[i]) + (n3d - 0.5F) * grunge * 0.5F);
                break;
            }
            case SmartMaskPreset::GroundGrime: {
                const float y01 = maps.position01[i].y;
                const float hMask = saturate(1.0F - y01 / std::max(config.heightLimit, 0.02F));
                raw = saturate(hMask + (n3d - 0.5F) * grunge * 0.7F);
                break;
            }
            case SmartMaskPreset::ThicknessMask: {
                raw = saturate((1.0F - maps.thickness[i]) + (n3d - 0.5F) * grunge * 0.4F);
                break;
            }
            case SmartMaskPreset::Disabled:
            default:
                raw = 1.0F;
                break;
        }
        const float threshold = 1.0F - balance;
        float m = saturate((raw - (threshold - 0.5F * band)) / band);
        if (config.invert) m = 1.0F - m;
        mask[i] = m;
    }
    return mask;
}

MaterialPainterDocument::MaterialPainterDocument(BakedMeshMaps bakedMaps)
    : maps_(std::move(bakedMaps)) {}

std::uint32_t MaterialPainterDocument::add_fill_layer(
    std::string name,
    const Float3& albedo,
    float roughness,
    float metallic,
    float height,
    SmartMaskConfig smartMask) {
    PainterLayer l{};
    l.id = static_cast<std::uint32_t>(layers_.size());
    l.name = std::move(name);
    l.kind = PainterLayerKind::Fill;
    l.fillAlbedo = albedo;
    l.fillRoughness = saturate(roughness);
    l.fillMetallic = saturate(metallic);
    l.fillHeight = saturate(height);
    l.smartMask = smartMask;
    layers_.push_back(std::move(l));
    return layers_.back().id;
}

std::uint32_t MaterialPainterDocument::add_paint_layer(std::string name, PainterLayerBlend blend) {
    const std::size_t count = static_cast<std::size_t>(maps_.width) * maps_.height;
    PainterLayer l{};
    l.id = static_cast<std::uint32_t>(layers_.size());
    l.name = std::move(name);
    l.kind = PainterLayerKind::Paint;
    l.blendMode = blend;
    l.paintAlbedo.assign(count, {});
    l.paintRoughness.assign(count, 0.5F);
    l.paintMetallic.assign(count, 0.0F);
    l.paintHeight.assign(count, 0.5F);
    l.paintEmission.assign(count, {});
    l.paintAlpha.assign(count, 0.0F);
    layers_.push_back(std::move(l));
    return layers_.back().id;
}

PainterLayer* MaterialPainterDocument::layer(std::uint32_t id) noexcept {
    return id < layers_.size() ? &layers_[id] : nullptr;
}

const PainterLayer* MaterialPainterDocument::layer(std::uint32_t id) const noexcept {
    return id < layers_.size() ? &layers_[id] : nullptr;
}

std::uint32_t MaterialPainterDocument::stamp_brush_3d(std::uint32_t layerId, const PainterBrushStroke& stroke) {
    auto* l = layer(layerId);
    if (!l || stroke.radius <= 1e-6F) return 0U;
    const std::size_t count = static_cast<std::size_t>(maps_.width) * maps_.height;
    if (count == 0) return 0U;

    if (stroke.paintMaskOnly) {
        if (l->paintMask.size() != count) l->paintMask.assign(count, 1.0F);
    } else if (l->kind != PainterLayerKind::Paint) {
        return 0U;
    }

    const float r = stroke.radius;
    const float rSq = r * r;
    const float hard = saturate(stroke.hardness);
    const float strength = saturate(stroke.flow) * saturate(stroke.opacity);
    const Float3 bNorm = normalize_or(stroke.worldNormal, {0.0F, 1.0F, 0.0F});

    std::array<Float3, 2> centers{stroke.worldCenter, {-stroke.worldCenter.x, stroke.worldCenter.y, stroke.worldCenter.z}};
    std::array<Float3, 2> normals{bNorm, {-bNorm.x, bNorm.y, bNorm.z}};
    const int passCount = stroke.mirrorX ? 2 : 1;

    std::uint32_t affected = 0U;
    for (int p = 0; p < passCount; ++p) {
        for (std::size_t i = 0; i < count; ++i) {
            if (!maps_.coverage[i]) continue;
            const Float3 d = sub3(maps_.worldPosition[i], centers[p]);
            const float d2 = dot3(d, d);
            if (d2 >= rSq) continue;
            if (dot3(maps_.worldNormal[i], normals[p]) < stroke.normalAlignmentMin) continue;

            const float dist01 = std::sqrt(d2) / r;
            float falloff = 1.0F;
            if (dist01 > hard) {
                const float t = saturate((dist01 - hard) / std::max(1.0F - hard, 1e-4F));
                falloff = 1.0F - t * t * (3.0F - 2.0F * t);
            }
            const float dab = strength * falloff;
            if (dab <= 1e-5F) continue;
            ++affected;

            if (stroke.paintMaskOnly) {
                l->paintMask[i] = stroke.erase ? saturate(l->paintMask[i] - dab) : saturate(l->paintMask[i] + dab);
            } else if (stroke.erase) {
                l->paintAlpha[i] = saturate(l->paintAlpha[i] - dab);
            } else {
                const float prevA = l->paintAlpha[i];
                const float newA = saturate(prevA + dab * (1.0F - prevA));
                const float mix = (newA > 1e-5F) ? (dab / newA) : 1.0F;
                if (stroke.channelMask & kPaintAlbedo) l->paintAlbedo[i] = lerp3(l->paintAlbedo[i], stroke.albedo, mix);
                if (stroke.channelMask & kPaintRoughness) l->paintRoughness[i] = lerp(l->paintRoughness[i], stroke.roughness, mix);
                if (stroke.channelMask & kPaintMetallic) l->paintMetallic[i] = lerp(l->paintMetallic[i], stroke.metallic, mix);
                if (stroke.channelMask & kPaintHeight) l->paintHeight[i] = lerp(l->paintHeight[i], stroke.height, mix);
                if (stroke.channelMask & kPaintEmission) l->paintEmission[i] = lerp3(l->paintEmission[i], stroke.emission, mix);
                l->paintAlpha[i] = newA;
            }
        }
    }
    return affected;
}

PainterFlattenedOutput MaterialPainterDocument::flatten(float normalHeightStrength) const {
    PainterFlattenedOutput out{};
    out.width = maps_.width;
    out.height = maps_.height;
    const std::size_t count = static_cast<std::size_t>(out.width) * out.height;
    out.albedo.assign(count, {0.5F, 0.5F, 0.5F});
    out.normal.assign(count, {0.0F, 0.0F, 1.0F});
    out.roughness.assign(count, 0.5F);
    out.metallic.assign(count, 0.0F);
    out.heightMap.assign(count, 0.5F);
    out.emission.assign(count, {});

    for (const auto& l : layers_) {
        if (!l.visible || l.opacity <= 1e-5F) continue;
        std::vector<float> smart;
        const bool hasSmart = (l.smartMask.preset != SmartMaskPreset::Disabled);
        if (hasSmart) smart = evaluate_smart_mask(maps_, l.smartMask);
        const bool hasPaintMask = (l.paintMask.size() == count);

        for (std::size_t i = 0; i < count; ++i) {
            float m = saturate(l.opacity);
            if (hasSmart) m *= smart[i];
            if (hasPaintMask) m *= l.paintMask[i];

            Float3 lAlb = l.fillAlbedo;
            float lRough = l.fillRoughness;
            float lMetal = l.fillMetallic;
            float lHeight = l.fillHeight;
            Float3 lEmis = l.fillEmission;

            if (l.kind == PainterLayerKind::Paint) {
                m *= l.paintAlpha[i];
                lAlb = l.paintAlbedo[i];
                lRough = l.paintRoughness[i];
                lMetal = l.paintMetallic[i];
                lHeight = l.paintHeight[i];
                lEmis = l.paintEmission[i];
            }
            if (m <= 1e-5F) continue;

            if (l.blendMode == PainterLayerBlend::HeightBlend) {
                const float c = std::max(l.heightBlendContrast, 0.01F);
                m = saturate(0.5F + ((lHeight + (m - 0.5F)) - out.heightMap[i]) / c);
            }

            if (l.channelMask & kPaintAlbedo) {
                out.albedo[i] = {
                    blend_channel(out.albedo[i].x, lAlb.x, m, l.blendMode),
                    blend_channel(out.albedo[i].y, lAlb.y, m, l.blendMode),
                    blend_channel(out.albedo[i].z, lAlb.z, m, l.blendMode),
                };
            }
            if (l.channelMask & kPaintRoughness) {
                out.roughness[i] = saturate(blend_channel(out.roughness[i], lRough, m, l.blendMode));
            }
            if (l.channelMask & kPaintMetallic) {
                out.metallic[i] = saturate(blend_channel(out.metallic[i], lMetal, m, l.blendMode));
            }
            if (l.channelMask & kPaintHeight) {
                out.heightMap[i] = saturate(blend_channel(out.heightMap[i], lHeight, m, l.blendMode));
            }
            if (l.channelMask & kPaintEmission) {
                out.emission[i] = {
                    blend_channel(out.emission[i].x, lEmis.x, m, l.blendMode),
                    blend_channel(out.emission[i].y, lEmis.y, m, l.blendMode),
                    blend_channel(out.emission[i].z, lEmis.z, m, l.blendMode),
                };
            }
        }
    }

    // Derive tangent-space normal map from composited height channel
    const std::uint32_t w = out.width;
    const std::uint32_t h = out.height;
    auto hAt = [&](int x, int y) {
        const int cx = std::clamp(x, 0, static_cast<int>(w) - 1);
        const int cy = std::clamp(y, 0, static_cast<int>(h) - 1);
        return out.heightMap[static_cast<std::size_t>(cy) * w + static_cast<std::size_t>(cx)];
    };
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const float gx = hAt(static_cast<int>(x) + 1, static_cast<int>(y)) -
                             hAt(static_cast<int>(x) - 1, static_cast<int>(y));
            const float gy = hAt(static_cast<int>(x), static_cast<int>(y) + 1) -
                             hAt(static_cast<int>(x), static_cast<int>(y) - 1);
            out.normal[static_cast<std::size_t>(y) * w + x] =
                normalize_or({-gx * normalHeightStrength, -gy * normalHeightStrength, 1.0F}, {0.0F, 0.0F, 1.0F});
        }
    }
    return out;
}

}  // namespace dve
