#include "dve/restir_path_tracer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace dve {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float saturate(float x) noexcept {
    if (!std::isfinite(x)) return 0.0F;
    return std::clamp(x, 0.0F, 1.0F);
}
[[nodiscard]] float finite_or(float x, float fallback) noexcept {
    return std::isfinite(x) ? x : fallback;
}
[[nodiscard]] float clamp_finite(float x, float lo, float hi, float fallback) noexcept {
    return std::clamp(finite_or(x, fallback), lo, hi);
}
[[nodiscard]] bool finite3(const Float3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
[[nodiscard]] Float3 saturate3(const Float3& v) noexcept {
    return {saturate(v.x), saturate(v.y), saturate(v.z)};
}
[[nodiscard]] Float3 finite_nonneg3(const Float3& v) noexcept {
    auto ch = [](float x) { return std::isfinite(x) ? std::max(x, 0.0F) : 0.0F; };
    return {ch(v.x), ch(v.y), ch(v.z)};
}
void sanitize_config(ReSTIRPathTracerConfig& c) noexcept {
    c.width = std::clamp(c.width, 1U, 4096U);
    c.height = std::clamp(c.height, 1U, 4096U);
    c.initialLightCandidates = std::clamp(c.initialLightCandidates, 1U, 256U);
    c.spatialNeighbors = std::min(c.spatialNeighbors, 256U);
    c.spatialRadiusPixels = clamp_finite(c.spatialRadiusPixels, 0.0F, 256.0F, 12.0F);
    c.maxTemporalM = std::min(c.maxTemporalM, 10000U);
    c.maxBounces = std::min(c.maxBounces, 32U);
    c.minSpp = std::clamp(c.minSpp, 1U, 64U);
    c.maxSpp = std::clamp(c.maxSpp, c.minSpp, 256U);
    c.cacheBaseCellSize = clamp_finite(c.cacheBaseCellSize, 1e-3F, 1e4F, 0.25F);
    c.maxReservoirW = clamp_finite(c.maxReservoirW, 0.0F, 1e4F, 25.0F);
}
[[nodiscard]] Float3 add3(const Float3& a, const Float3& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] Float3 sub3(const Float3& a, const Float3& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Float3 mul3(const Float3& a, const Float3& b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
[[nodiscard]] Float3 scale3(const Float3& a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] float dot3(const Float3& a, const Float3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
[[nodiscard]] Float3 cross3(const Float3& a, const Float3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] float len_sq(const Float3& v) noexcept { return dot3(v, v); }
[[nodiscard]] float len3(const Float3& v) noexcept { return std::sqrt(std::max(len_sq(v), 0.0F)); }
[[nodiscard]] Float3 normalize_or(const Float3& v, const Float3& fb) noexcept {
    const float l = len3(v);
    return (l > 1e-7F) ? scale3(v, 1.0F / l) : fb;
}
[[nodiscard]] float luminance(const Float3& c) noexcept {
    return std::max(0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z, 0.0F);
}

void build_onb(const Float3& n, Float3& t, Float3& b) noexcept {
    const Float3 ref = (std::abs(n.y) < 0.9F) ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F};
    t = normalize_or(cross3(ref, n), {1.0F, 0.0F, 0.0F});
    b = normalize_or(cross3(n, t), {0.0F, 0.0F, 1.0F});
}

[[nodiscard]] std::uint32_t hash_mix(std::uint32_t x) noexcept {
    x ^= x >> 16U;
    x *= 0x7feb352dU;
    x ^= x >> 15U;
    x *= 0x846ca68bU;
    x ^= x >> 16U;
    return x;
}

struct Rng {
    std::uint32_t state{1U};
    explicit Rng(std::uint32_t s) noexcept : state(s ? s : 1U) {}
    [[nodiscard]] float next_f32() noexcept {
        state = hash_mix(state + 0x9e3779b9U);
        return static_cast<float>(state >> 8U) * (1.0F / 16777216.0F);
    }
};

struct RayHit {
    bool hit{false};
    float t{std::numeric_limits<float>::infinity()};
    Float3 position{};
    Float3 normal{0.0F, 1.0F, 0.0F};
    OpenPbrSurfaceParams material{};
};

[[nodiscard]] RayHit trace_scene(const PtScene& scene, const Float3& orig, const Float3& dir, float tMax = 1e6F) noexcept {
    RayHit best{};
    best.t = tMax;

    for (const auto& s : scene.spheres) {
        const Float3 oc = sub3(orig, s.center);
        const float b = dot3(oc, dir);
        const float c = dot3(oc, oc) - s.radius * s.radius;
        const float disc = b * b - c;
        if (disc < 0.0F) continue;
        const float sqrtD = std::sqrt(disc);
        float t = -b - sqrtD;
        if (t < 1e-4F) t = -b + sqrtD;
        if (t > 1e-4F && t < best.t) {
            best.hit = true;
            best.t = t;
            best.position = add3(orig, scale3(dir, t));
            best.normal = normalize_or(sub3(best.position, s.center), {0.0F, 1.0F, 0.0F});
            if (dot3(best.normal, dir) > 0.0F) best.normal = scale3(best.normal, -1.0F);
            best.material = s.material;
        }
    }

    for (const auto& tri : scene.triangles) {
        const Float3 e1 = sub3(tri.v1, tri.v0);
        const Float3 e2 = sub3(tri.v2, tri.v0);
        const Float3 pvec = cross3(dir, e2);
        const float det = dot3(e1, pvec);
        if (std::abs(det) < 1e-8F) continue;
        const float invDet = 1.0F / det;
        const Float3 tvec = sub3(orig, tri.v0);
        const float u = dot3(tvec, pvec) * invDet;
        if (u < 0.0F || u > 1.0F) continue;
        const Float3 qvec = cross3(tvec, e1);
        const float v = dot3(dir, qvec) * invDet;
        if (v < 0.0F || u + v > 1.0F) continue;
        const float t = dot3(e2, qvec) * invDet;
        if (t > 1e-4F && t < best.t) {
            best.hit = true;
            best.t = t;
            best.position = add3(orig, scale3(dir, t));
            best.normal = normalize_or(tri.normal, {0.0F, 1.0F, 0.0F});
            if (dot3(best.normal, dir) > 0.0F) best.normal = scale3(best.normal, -1.0F);
            best.material = tri.material;
        }
    }
    return best;
}

[[nodiscard]] bool is_occluded(const PtScene& scene, const Float3& from, const Float3& to, const Float3& normalFrom) noexcept {
    const Float3 delta = sub3(to, from);
    const float dist = len3(delta);
    if (dist <= 2e-3F) return false;
    const Float3 dir = scale3(delta, 1.0F / dist);
    const Float3 orig = add3(from, scale3(normalFrom, 1e-3F));
    return trace_scene(scene, orig, dir, dist - 2e-3F).hit;
}

[[nodiscard]] Float3 eval_sky(const PtScene& scene, const Float3& dir) noexcept {
    const float t = saturate(dir.y * 0.5F + 0.5F);
    return {
        scene.skyHorizon.x + (scene.skyZenith.x - scene.skyHorizon.x) * t,
        scene.skyHorizon.y + (scene.skyZenith.y - scene.skyHorizon.y) * t,
        scene.skyHorizon.z + (scene.skyZenith.z - scene.skyHorizon.z) * t,
    };
}

bool update_reservoir(
    ReSTIRReservoir& r,
    const ReSTIRSample& cand,
    float weight,
    float targetPdf,
    float rand01) noexcept {
    ++r.M;
    if (!(weight > 0.0F) || !std::isfinite(weight)) return false;
    r.weightSum += weight;
    if (rand01 * r.weightSum < weight) {
        r.sample = cand;
        r.targetPdf = targetPdf;
        return true;
    }
    return false;
}

void finalize_reservoir(ReSTIRReservoir& r, float maxW) noexcept {
    if (r.M > 0U && r.targetPdf > 1e-7F) {
        const float w = r.weightSum / (static_cast<float>(r.M) * r.targetPdf);
        r.W = std::isfinite(w) ? std::clamp(w, 0.0F, maxW) : 0.0F;
    } else {
        r.W = 0.0F;
    }
}

[[nodiscard]] float shift_jacobian(
    const Float3& posOld,
    const Float3& posNew,
    const Float3& samplePos,
    const Float3& sampleNormal) noexcept {
    const Float3 dOld = sub3(posOld, samplePos);
    const Float3 dNew = sub3(posNew, samplePos);
    const float distSqOld = std::max(len_sq(dOld), 1e-6F);
    const float distSqNew = std::max(len_sq(dNew), 1e-6F);
    const float cosOld = std::abs(dot3(sampleNormal, scale3(dOld, 1.0F / std::sqrt(distSqOld))));
    const float cosNew = std::abs(dot3(sampleNormal, scale3(dNew, 1.0F / std::sqrt(distSqNew))));
    if (cosOld < 1e-4F) return 0.0F;
    return std::clamp((cosNew / cosOld) * (distSqOld / distSqNew), 0.0F, 10.0F);
}

bool merge_reservoir(
    ReSTIRReservoir& dst,
    const ReSTIRReservoir& src,
    float newTargetPdf,
    float jacobian,
    float rand01,
    std::uint32_t maxM) noexcept {
    if (src.M == 0U || src.W <= 0.0F || jacobian <= 0.0F) return false;
    const std::uint32_t clampedM = std::min(src.M, maxM);
    const float weight = newTargetPdf * src.W * static_cast<float>(clampedM) * jacobian;
    dst.M += clampedM;
    if (!(weight > 0.0F) || !std::isfinite(weight)) return false;
    dst.weightSum += weight;
    if (rand01 * dst.weightSum < weight) {
        dst.sample = src.sample;
        dst.targetPdf = newTargetPdf;
        return true;
    }
    return false;
}

[[nodiscard]] Float3 eval_di_contribution(
    const OpenPbrSurfaceParams& mat,
    const Float3& pos,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    const ReSTIRSample& sample) noexcept {
    const Float3 toLight = sub3(sample.position, pos);
    const float distSq = len_sq(toLight);
    if (distSq < 1e-6F) return {};
    const float dist = std::sqrt(distSq);
    const Float3 L = scale3(toLight, 1.0F / dist);
    const float cosLight = std::max(dot3(sample.normal, scale3(L, -1.0F)), 0.0F);
    if (cosLight <= 1e-5F) return {};
    const Float3 bsdfNoL = evaluate_openpbr_surface(mat, N, T, B, V, L);
    const float geom = cosLight / distSq;
    return mul3(bsdfNoL, scale3(sample.radiance, geom));
}

[[nodiscard]] Float3 eval_gi_contribution(
    const OpenPbrSurfaceParams& mat,
    const Float3& pos,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    const ReSTIRSample& sample) noexcept {
    const Float3 toHit = sub3(sample.position, pos);
    const float distSq = len_sq(toHit);
    if (distSq < 1e-6F) return {};
    const Float3 L = scale3(toHit, 1.0F / std::sqrt(distSq));
    const Float3 bsdfNoL = evaluate_openpbr_surface(mat, N, T, B, V, L);
    return mul3(bsdfNoL, sample.radiance);
}

[[nodiscard]] ReSTIRSample sample_random_light(const PtScene& scene, Rng& rng) noexcept {
    ReSTIRSample s{};
    if (scene.lights.empty()) return s;
    const std::uint32_t idx = std::min<std::uint32_t>(
        static_cast<std::uint32_t>(rng.next_f32() * static_cast<float>(scene.lights.size())),
        static_cast<std::uint32_t>(scene.lights.size() - 1U));
    const auto& l = scene.lights[idx];
    const float su = rng.next_f32() * 2.0F - 1.0F;
    const float sv = rng.next_f32() * 2.0F - 1.0F;
    s.position = add3(add3(l.center, scale3(l.tangentU, su)), scale3(l.tangentV, sv));
    s.normal = normalize_or(l.normal, {0.0F, -1.0F, 0.0F});
    s.radiance = l.emission;
    s.primitiveId = idx;
    const float area = std::max(l.area, 1e-4F);
    s.sourcePdf = 1.0F / (static_cast<float>(scene.lights.size()) * area);
    return s;
}

[[nodiscard]] Float3 evaluate_nee_direct(
    const PtScene& scene,
    const OpenPbrSurfaceParams& mat,
    const Float3& pos,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    Rng& rng) noexcept {
    if (scene.lights.empty()) return {};
    const ReSTIRSample s = sample_random_light(scene, rng);
    if (s.sourcePdf <= 1e-8F) return {};
    if (is_occluded(scene, pos, s.position, N)) return {};
    const Float3 contrib = eval_di_contribution(mat, pos, N, T, B, V, s);
    return scale3(contrib, 1.0F / s.sourcePdf);
}

[[nodiscard]] std::uint32_t next_pow2(std::uint32_t v) noexcept {
    std::uint32_t p = 64U;
    while (p < v && p < (1U << 24U)) p <<= 1U;
    return p;
}

}  // namespace

// --- WorldRadianceHashCache ---

WorldRadianceHashCache::WorldRadianceHashCache(std::uint32_t tableSizePow2, float baseCellSize)
    : table_(next_pow2(tableSizePow2)),
      mask_(static_cast<std::uint32_t>(table_.size() - 1U)),
      baseCellSize_(clamp_finite(baseCellSize, 1e-3F, 1e4F, 0.25F)) {}

void WorldRadianceHashCache::clear() noexcept {
    for (auto& c : table_) c = {};
}

void WorldRadianceHashCache::decay(float retainFactor) noexcept {
    const float f = clamp_finite(retainFactor, 0.0F, 1.0F, 0.95F);
    for (auto& c : table_) {
        if (c.sampleCount > 0U) {
            c.radianceSum = scale3(c.radianceSum, f);
            c.sampleCount = static_cast<std::uint32_t>(std::floor(static_cast<float>(c.sampleCount) * f));
            if (c.sampleCount == 0U) {
                c.checksum = 0U;
                c.radianceSum = {};
            }
        }
    }
}

void WorldRadianceHashCache::compute_key(
    const Float3& worldPos,
    const Float3& worldNormal,
    const Float3& cameraPos,
    std::uint32_t& bucket,
    std::uint32_t& checksum) const noexcept {
    const float camDist = finite_or(len3(sub3(worldPos, cameraPos)), 0.0F);
    const float lodFloat = std::floor(std::log2(std::max(camDist * 0.25F, 1.0F)));
    const std::uint32_t lod = static_cast<std::uint32_t>(clamp_finite(lodFloat, 0.0F, 12.0F, 0.0F));
    const float cellSize = baseCellSize_ * std::exp2(static_cast<float>(lod));

    // Clamp in float before the int cast (NaN/huge positions are UB otherwise).
    auto cell_coord = [&](float v) {
        return static_cast<int>(std::floor(clamp_finite(v / cellSize, -1e8F, 1e8F, 0.0F)));
    };
    const int cx = cell_coord(worldPos.x);
    const int cy = cell_coord(worldPos.y);
    const int cz = cell_coord(worldPos.z);

    const float ax = std::abs(worldNormal.x);
    const float ay = std::abs(worldNormal.y);
    const float az = std::abs(worldNormal.z);
    std::uint32_t nFace = 0U;
    if (ax >= ay && ax >= az) {
        nFace = worldNormal.x >= 0.0F ? 0U : 1U;
    } else if (ay >= az) {
        nFace = worldNormal.y >= 0.0F ? 2U : 3U;
    } else {
        nFace = worldNormal.z >= 0.0F ? 4U : 5U;
    }

    const std::uint32_t h0 = hash_mix(
        static_cast<std::uint32_t>(cx) * 73856093U ^
        static_cast<std::uint32_t>(cy) * 19349663U ^
        static_cast<std::uint32_t>(cz) * 83492791U ^
        (lod * 2654435761U) ^ (nFace * 1597334677U));
    const std::uint32_t h1 = hash_mix(
        static_cast<std::uint32_t>(cx) * 0x9e3779b1U ^
        static_cast<std::uint32_t>(cy) * 0x85ebca77U ^
        static_cast<std::uint32_t>(cz) * 0xc2b2ae3dU ^
        ((lod << 4U) | nFace));
    bucket = h0 & mask_;
    checksum = std::max(h1, 1U);
}

void WorldRadianceHashCache::accumulate(
    const Float3& worldPos,
    const Float3& worldNormal,
    const Float3& cameraPos,
    const Float3& radiance) noexcept {
    if (!finite3(radiance) || !finite3(worldPos) || !finite3(worldNormal) || !finite3(cameraPos)) return;
    std::uint32_t bucket = 0U, chk = 0U;
    compute_key(worldPos, worldNormal, cameraPos, bucket, chk);
    // Linear probe up to 4 slots to reduce collisions
    for (std::uint32_t probe = 0U; probe < 4U; ++probe) {
        auto& cell = table_[(bucket + probe) & mask_];
        if (cell.checksum == 0U || cell.checksum == chk) {
            cell.checksum = chk;
            cell.radianceSum = add3(cell.radianceSum, radiance);
            ++cell.sampleCount;
            if (cell.sampleCount > 128U) {
                cell.radianceSum = scale3(cell.radianceSum, 0.5F);
                cell.sampleCount /= 2U;
            }
            return;
        }
    }
    // Overwrite primary bucket if all 4 slots collided
    auto& cell = table_[bucket];
    cell.checksum = chk;
    cell.radianceSum = radiance;
    cell.sampleCount = 1U;
}

bool WorldRadianceHashCache::lookup(
    const Float3& worldPos,
    const Float3& worldNormal,
    const Float3& cameraPos,
    std::uint32_t minSamples,
    Float3& outRadiance) const noexcept {
    if (!finite3(worldPos) || !finite3(worldNormal) || !finite3(cameraPos)) return false;
    std::uint32_t bucket = 0U, chk = 0U;
    compute_key(worldPos, worldNormal, cameraPos, bucket, chk);
    for (std::uint32_t probe = 0U; probe < 4U; ++probe) {
        const auto& cell = table_[(bucket + probe) & mask_];
        if (cell.checksum == chk && cell.sampleCount >= minSamples) {
            outRadiance = scale3(cell.radianceSum, 1.0F / static_cast<float>(cell.sampleCount));
            return true;
        }
    }
    return false;
}

std::uint32_t WorldRadianceHashCache::populated_cells() const noexcept {
    std::uint32_t count = 0U;
    for (const auto& c : table_) {
        if (c.checksum != 0U && c.sampleCount > 0U) ++count;
    }
    return count;
}

// --- ReSTIRPathTracer ---

ReSTIRPathTracer::ReSTIRPathTracer(ReSTIRPathTracerConfig config)
    : config_(config),
      radianceCache_(16384U, clamp_finite(config.cacheBaseCellSize, 1e-3F, 1e4F, 0.25F)) {
    sanitize_config(config_);
}

void ReSTIRPathTracer::reset_history() {
    frameIndex_ = 0U;
    radianceCache_.clear();
    prevGBuffer_.clear();
    prevDiReservoirs_.clear();
    prevGiReservoirs_.clear();
    prevLumaMean_.clear();
    prevLumaM2_.clear();
}

ReSTIRFrameOutput ReSTIRPathTracer::render_frame(const PtScene& scene, const PtCamera& camera) {
    sanitize_config(config_);  // config() is mutable; re-validate dials each frame
    const std::uint32_t w = config_.width;
    const std::uint32_t h = config_.height;
    const std::size_t nPixels = static_cast<std::size_t>(w) * h;

    if (prevGBuffer_.size() != nPixels) {
        prevGBuffer_.assign(nPixels, GBufferPixel{});
        prevDiReservoirs_.assign(nPixels, ReSTIRReservoir{});
        prevGiReservoirs_.assign(nPixels, ReSTIRReservoir{});
        prevLumaMean_.assign(nPixels, 0.0F);
        prevLumaM2_.assign(nPixels, 0.0F);
    }

    if (config_.enableRadianceCache && frameIndex_ > 0U) {
        radianceCache_.decay(0.95F);
    }

    ReSTIRFrameOutput out{};
    out.width = w;
    out.height = h;
    out.beautyHdr.assign(nPixels, {});
    out.guideAlbedo.assign(nPixels, {});
    out.guideNormal.assign(nPixels, {0.0F, 1.0F, 0.0F});
    out.sppMap.assign(nPixels, config_.minSpp);
    out.stats.frameIndex = frameIndex_;

    // Camera basis
    const Float3 camFwd = normalize_or(sub3(camera.lookAt, camera.position), {0.0F, 0.0F, -1.0F});
    const Float3 camRight = normalize_or(cross3(camFwd, camera.up), {1.0F, 0.0F, 0.0F});
    const Float3 camUp = normalize_or(cross3(camRight, camFwd), {0.0F, 1.0F, 0.0F});
    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const float halfH = std::tan(0.5F * camera.verticalFovRadians);
    const float halfW = halfH * aspect;

    // 1. Primary G-buffer & OIDN3 guide pass
    std::vector<GBufferPixel> gbuf(nPixels);
    for (std::uint32_t y = 0U; y < h; ++y) {
        for (std::uint32_t x = 0U; x < w; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * w + x;
            Rng rng(hash_mix(config_.seed ^ static_cast<std::uint32_t>(idx * 1973U) ^ (frameIndex_ * 9277U)));
            const float jx = (frameIndex_ == 0U) ? 0.5F : rng.next_f32();
            const float jy = (frameIndex_ == 0U) ? 0.5F : rng.next_f32();
            const float ndcX = ((static_cast<float>(x) + jx) / static_cast<float>(w)) * 2.0F - 1.0F;
            const float ndcY = 1.0F - ((static_cast<float>(y) + jy) / static_cast<float>(h)) * 2.0F;
            const Float3 rayDir = normalize_or(
                add3(add3(camFwd, scale3(camRight, ndcX * halfW)), scale3(camUp, ndcY * halfH)),
                camFwd);
            ++out.stats.totalPrimaryRays;

            const RayHit hit = trace_scene(scene, camera.position, rayDir);
            if (!hit.hit) {
                const Float3 sky = eval_sky(scene, rayDir);
                out.beautyHdr[idx] = finite_nonneg3(sky);
                out.guideAlbedo[idx] = saturate3(sky);
                out.guideNormal[idx] = scale3(rayDir, -1.0F);
                continue;
            }
            auto& gp = gbuf[idx];
            gp.hit = true;
            gp.position = hit.position;
            gp.normal = hit.normal;
            build_onb(gp.normal, gp.tangent, gp.bitangent);
            gp.viewDir = scale3(rayDir, -1.0F);
            gp.depth = hit.t;
            gp.material = hit.material;

            out.guideAlbedo[idx] = saturate3(hit.material.baseColor);
            out.guideNormal[idx] = hit.normal;
        }
    }

    // 2. Direct Illumination: ReSTIR DI (Candidate RIS + Temporal Reuse) or Naive 1-spp NEE
    std::vector<ReSTIRReservoir> diTemp(nPixels);
    std::vector<Float3> directLight(nPixels, Float3{});

    for (std::size_t idx = 0; idx < nPixels; ++idx) {
        const auto& gp = gbuf[idx];
        if (!gp.hit) continue;
        Rng rng(hash_mix(config_.seed ^ static_cast<std::uint32_t>(idx * 4099U) ^ (frameIndex_ * 2654435761U)));

        // Direct emission
        const Float3 selfEmis = scale3(gp.material.emissionColor, gp.material.emissionLuminance);
        directLight[idx] = selfEmis;
        if (scene.lights.empty()) continue;

        if (!config_.enableReSTIRDI) {
            directLight[idx] = add3(directLight[idx],
                                    evaluate_nee_direct(scene, gp.material, gp.position, gp.normal,
                                                        gp.tangent, gp.bitangent, gp.viewDir, rng));
            continue;
        }

        // Candidate RIS pass
        ReSTIRReservoir r{};
        const std::uint32_t numCand = std::max(config_.initialLightCandidates, 1U);
        for (std::uint32_t c = 0U; c < numCand; ++c) {
            const ReSTIRSample cand = sample_random_light(scene, rng);
            const Float3 contrib = eval_di_contribution(gp.material, gp.position, gp.normal,
                                                        gp.tangent, gp.bitangent, gp.viewDir, cand);
            const float targetPdf = luminance(contrib);
            const float wCand = (cand.sourcePdf > 1e-8F) ? (targetPdf / cand.sourcePdf) : 0.0F;
            update_reservoir(r, cand, wCand, targetPdf, rng.next_f32());
        }
        finalize_reservoir(r, config_.maxReservoirW);

        // Visibility check before temporal/spatial propagation (prevents occluded bias)
        if (r.W > 0.0F && is_occluded(scene, gp.position, r.sample.position, gp.normal)) {
            r.W = 0.0F;
            r.weightSum = 0.0F;
        }

        // Temporal reuse (stationary pixel reprojection with geometric similarity guard)
        if (frameIndex_ > 0U && prevGBuffer_[idx].hit &&
            dot3(gp.normal, prevGBuffer_[idx].normal) > 0.85F &&
            std::abs(gp.depth - prevGBuffer_[idx].depth) / std::max(gp.depth, 1e-4F) < 0.1F) {
            const auto& prevR = prevDiReservoirs_[idx];
            if (prevR.W > 0.0F) {
                const Float3 prevContrib = eval_di_contribution(gp.material, gp.position, gp.normal,
                                                                gp.tangent, gp.bitangent, gp.viewDir, prevR.sample);
                const float prevTargetPdf = luminance(prevContrib);
                merge_reservoir(r, prevR, prevTargetPdf, 1.0F, rng.next_f32(), config_.maxTemporalM);
                finalize_reservoir(r, config_.maxReservoirW);
            }
        }
        diTemp[idx] = r;
    }

    // 3. ReSTIR DI Spatial Reuse pass
    std::vector<ReSTIRReservoir> diSpatial = diTemp;
    if (config_.enableReSTIRDI && !scene.lights.empty()) {
        for (std::uint32_t y = 0U; y < h; ++y) {
            for (std::uint32_t x = 0U; x < w; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * w + x;
                const auto& gp = gbuf[idx];
                if (!gp.hit) continue;
                Rng rng(hash_mix(config_.seed ^ static_cast<std::uint32_t>(idx * 6151U) ^ (frameIndex_ * 7919U)));

                ReSTIRReservoir combined{};
                merge_reservoir(combined, diTemp[idx], diTemp[idx].targetPdf, 1.0F, rng.next_f32(), config_.maxTemporalM);

                for (std::uint32_t n = 0U; n < config_.spatialNeighbors; ++n) {
                    const float ang = rng.next_f32() * kTwoPi;
                    const float rad = std::sqrt(rng.next_f32()) * config_.spatialRadiusPixels;
                    const int nx = std::clamp(static_cast<int>(x) + static_cast<int>(std::round(std::cos(ang) * rad)),
                                              0, static_cast<int>(w) - 1);
                    const int ny = std::clamp(static_cast<int>(y) + static_cast<int>(std::round(std::sin(ang) * rad)),
                                              0, static_cast<int>(h) - 1);
                    const std::size_t nIdx = static_cast<std::size_t>(ny) * w + static_cast<std::size_t>(nx);
                    const auto& ngp = gbuf[nIdx];
                    if (!ngp.hit) continue;
                    if (dot3(gp.normal, ngp.normal) < 0.85F) continue;
                    if (std::abs(gp.depth - ngp.depth) / std::max(gp.depth, 1e-4F) > 0.1F) continue;

                    const auto& nr = diTemp[nIdx];
                    if (nr.W <= 0.0F) continue;
                    const Float3 c = eval_di_contribution(gp.material, gp.position, gp.normal,
                                                          gp.tangent, gp.bitangent, gp.viewDir, nr.sample);
                    merge_reservoir(combined, nr, luminance(c), 1.0F, rng.next_f32(), config_.maxTemporalM);
                }

                finalize_reservoir(combined, config_.maxReservoirW);
                diSpatial[idx] = combined;

                if (combined.W > 0.0F && !is_occluded(scene, gp.position, combined.sample.position, gp.normal)) {
                    const Float3 c = eval_di_contribution(gp.material, gp.position, gp.normal,
                                                          gp.tangent, gp.bitangent, gp.viewDir, combined.sample);
                    directLight[idx] = add3(directLight[idx], scale3(c, combined.W));
                }
            }
        }
    }

    // 4. Multi-Bounce Indirect GI + World-Space Radiance Hash Cache + Adaptive SPP
    std::vector<ReSTIRReservoir> giTemp(nPixels);
    std::vector<Float3> indirectLight(nPixels, Float3{});
    // Sky seen by bounce-1 rays has no reservoir candidate; keep it separate
    // so the ReSTIR GI path does not silently drop all sky indirect light.
    std::vector<Float3> skyIndirect(nPixels, Float3{});
    double sppSum = 0.0;

    for (std::size_t idx = 0; idx < nPixels; ++idx) {
        const auto& gp = gbuf[idx];
        if (!gp.hit) continue;

        // Adaptive SPP from previous frame's per-pixel luminance variance
        const float variance = (frameIndex_ > 1U) ? (prevLumaM2_[idx] / static_cast<float>(frameIndex_)) : 0.25F;
        const float varNorm = saturate(std::sqrt(std::max(variance, 0.0F)) * 2.5F);
        const std::uint32_t spp = std::clamp(
            static_cast<std::uint32_t>(std::round(
                static_cast<float>(config_.minSpp) +
                varNorm * static_cast<float>(config_.maxSpp - config_.minSpp))),
            std::max(config_.minSpp, 1U),
            std::max(config_.maxSpp, 1U));
        out.sppMap[idx] = spp;
        sppSum += static_cast<double>(spp);

        Rng rng(hash_mix(config_.seed ^ static_cast<std::uint32_t>(idx * 9157U) ^ (frameIndex_ * 123457U)));
        ReSTIRReservoir giRes{};
        Float3 rawIndirectSum{};
        Float3 skyIndirectSum{};

        for (std::uint32_t s = 0U; s < spp; ++s) {
            // Bounce 1 direction from OpenPBR importance sampling
            const auto bsdf1 = sample_openpbr_surface(
                gp.material, gp.normal, gp.tangent, gp.bitangent, gp.viewDir,
                rng.next_f32(), rng.next_f32(), rng.next_f32());
            if (!bsdf1.valid || bsdf1.pdf <= 1e-6F) continue;

            const Float3 orig1 = add3(gp.position, scale3(gp.normal, 1e-3F));
            ++out.stats.totalSecondaryRays;
            const RayHit hit1 = trace_scene(scene, orig1, bsdf1.direction);
            if (!hit1.hit) {
                const Float3 sky = eval_sky(scene, bsdf1.direction);
                rawIndirectSum = add3(rawIndirectSum, mul3(bsdf1.throughput, sky));
                skyIndirectSum = add3(skyIndirectSum, mul3(bsdf1.throughput, sky));
                continue;
            }

            // Compute outgoing radiance at secondary hit (either from World Radiance Cache or full trace)
            Float3 outRad1{};
            bool cacheHit = false;
            if (config_.enableRadianceCache) {
                cacheHit = radianceCache_.lookup(
                    hit1.position, hit1.normal, camera.position, config_.cacheMinSamples, outRad1);
            }
            if (cacheHit) {
                ++out.stats.cacheHits;
            } else {
                ++out.stats.cacheMisses;
                Float3 T1{}, B1{};
                build_onb(hit1.normal, T1, B1);
                const Float3 V1 = scale3(bsdf1.direction, -1.0F);
                outRad1 = scale3(hit1.material.emissionColor, hit1.material.emissionLuminance);
                outRad1 = add3(outRad1, evaluate_nee_direct(scene, hit1.material, hit1.position,
                                                            hit1.normal, T1, B1, V1, rng));

                // Continue deeper bounces up to config_.maxBounces with Russian roulette
                Float3 pathThroughput{1.0F, 1.0F, 1.0F};
                RayHit curHit = hit1;
                Float3 curV = V1;
                for (std::uint32_t b = 2U; b <= config_.maxBounces; ++b) {
                    Float3 cT{}, cB{};
                    build_onb(curHit.normal, cT, cB);
                    const auto bSample = sample_openpbr_surface(
                        curHit.material, curHit.normal, cT, cB, curV,
                        rng.next_f32(), rng.next_f32(), rng.next_f32());
                    if (!bSample.valid) break;
                    pathThroughput = mul3(pathThroughput, bSample.throughput);
                    const float pSurvive = std::clamp(std::max({pathThroughput.x, pathThroughput.y, pathThroughput.z}), 0.05F, 0.95F);
                    if (rng.next_f32() > pSurvive) break;
                    pathThroughput = scale3(pathThroughput, 1.0F / pSurvive);

                    ++out.stats.totalSecondaryRays;
                    const RayHit nextHit = trace_scene(
                        scene, add3(curHit.position, scale3(curHit.normal, 1e-3F)), bSample.direction);
                    if (!nextHit.hit) {
                        outRad1 = add3(outRad1, mul3(pathThroughput, eval_sky(scene, bSample.direction)));
                        break;
                    }
                    Float3 cachedDeep{};
                    if (config_.enableRadianceCache &&
                        radianceCache_.lookup(nextHit.position, nextHit.normal, camera.position,
                                              config_.cacheMinSamples, cachedDeep)) {
                        ++out.stats.cacheHits;
                        outRad1 = add3(outRad1, mul3(pathThroughput, cachedDeep));
                        break;
                    }
                    Float3 nT{}, nB{};
                    build_onb(nextHit.normal, nT, nB);
                    const Float3 nV = scale3(bSample.direction, -1.0F);
                    const Float3 directNext = add3(
                        scale3(nextHit.material.emissionColor, nextHit.material.emissionLuminance),
                        evaluate_nee_direct(scene, nextHit.material, nextHit.position, nextHit.normal, nT, nB, nV, rng));
                    outRad1 = add3(outRad1, mul3(pathThroughput, directNext));
                    if (config_.enableRadianceCache) {
                        radianceCache_.accumulate(nextHit.position, nextHit.normal, camera.position, directNext);
                    }
                    curHit = nextHit;
                    curV = nV;
                }

                if (config_.enableRadianceCache) {
                    radianceCache_.accumulate(hit1.position, hit1.normal, camera.position, outRad1);
                }
            }

            rawIndirectSum = add3(rawIndirectSum, mul3(bsdf1.throughput, outRad1));

            if (config_.enableReSTIRGI) {
                ReSTIRSample giCand{};
                giCand.position = hit1.position;
                giCand.normal = hit1.normal;
                giCand.radiance = outRad1;
                giCand.sourcePdf = bsdf1.pdf;
                const Float3 c = eval_gi_contribution(gp.material, gp.position, gp.normal,
                                                      gp.tangent, gp.bitangent, gp.viewDir, giCand);
                const float targetPdf = luminance(c);
                const float wCand = targetPdf / std::max(bsdf1.pdf, 1e-6F);
                update_reservoir(giRes, giCand, wCand, targetPdf, rng.next_f32());
            }
        }

        if (config_.enableReSTIRGI) {
            finalize_reservoir(giRes, config_.maxReservoirW);
            if (frameIndex_ > 0U && prevGBuffer_[idx].hit &&
                dot3(gp.normal, prevGBuffer_[idx].normal) > 0.85F &&
                std::abs(gp.depth - prevGBuffer_[idx].depth) / std::max(gp.depth, 1e-4F) < 0.1F) {
                const auto& prevG = prevGiReservoirs_[idx];
                if (prevG.W > 0.0F) {
                    const Float3 c = eval_gi_contribution(gp.material, gp.position, gp.normal,
                                                          gp.tangent, gp.bitangent, gp.viewDir, prevG.sample);
                    merge_reservoir(giRes, prevG, luminance(c), 1.0F, rng.next_f32(), config_.maxTemporalM);
                    finalize_reservoir(giRes, config_.maxReservoirW);
                }
            }
            giTemp[idx] = giRes;
            skyIndirect[idx] = scale3(skyIndirectSum, 1.0F / static_cast<float>(spp));
        } else {
            indirectLight[idx] = scale3(rawIndirectSum, 1.0F / static_cast<float>(spp));
        }
    }

    // 5. ReSTIR GI Spatial Reuse (with solid-angle shift Jacobian) & Final Compose
    std::vector<ReSTIRReservoir> giSpatial = giTemp;
    for (std::uint32_t y = 0U; y < h; ++y) {
        for (std::uint32_t x = 0U; x < w; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * w + x;
            const auto& gp = gbuf[idx];
            if (!gp.hit) continue;

            if (config_.enableReSTIRGI) {
                Rng rng(hash_mix(config_.seed ^ static_cast<std::uint32_t>(idx * 104729U) ^ (frameIndex_ * 31337U)));
                ReSTIRReservoir combined{};
                merge_reservoir(combined, giTemp[idx], giTemp[idx].targetPdf, 1.0F, rng.next_f32(), config_.maxTemporalM);

                for (std::uint32_t n = 0U; n < config_.spatialNeighbors; ++n) {
                    const float ang = rng.next_f32() * kTwoPi;
                    const float rad = std::sqrt(rng.next_f32()) * config_.spatialRadiusPixels;
                    const int nx = std::clamp(static_cast<int>(x) + static_cast<int>(std::round(std::cos(ang) * rad)),
                                              0, static_cast<int>(w) - 1);
                    const int ny = std::clamp(static_cast<int>(y) + static_cast<int>(std::round(std::sin(ang) * rad)),
                                              0, static_cast<int>(h) - 1);
                    const std::size_t nIdx = static_cast<std::size_t>(ny) * w + static_cast<std::size_t>(nx);
                    const auto& ngp = gbuf[nIdx];
                    if (!ngp.hit) continue;
                    if (dot3(gp.normal, ngp.normal) < 0.85F) continue;
                    if (std::abs(gp.depth - ngp.depth) / std::max(gp.depth, 1e-4F) > 0.1F) continue;

                    const auto& nr = giTemp[nIdx];
                    if (nr.W <= 0.0F) continue;
                    const float jac = shift_jacobian(ngp.position, gp.position, nr.sample.position, nr.sample.normal);
                    if (jac <= 1e-4F) continue;
                    const Float3 c = eval_gi_contribution(gp.material, gp.position, gp.normal,
                                                          gp.tangent, gp.bitangent, gp.viewDir, nr.sample);
                    merge_reservoir(combined, nr, luminance(c), jac, rng.next_f32(), config_.maxTemporalM);
                }

                finalize_reservoir(combined, config_.maxReservoirW);
                giSpatial[idx] = combined;
                if (combined.W > 0.0F && !is_occluded(scene, gp.position, combined.sample.position, gp.normal)) {
                    const Float3 c = eval_gi_contribution(gp.material, gp.position, gp.normal,
                                                          gp.tangent, gp.bitangent, gp.viewDir, combined.sample);
                    indirectLight[idx] = scale3(c, combined.W);
                }
                indirectLight[idx] = add3(indirectLight[idx], finite_nonneg3(skyIndirect[idx]));
            }

            const Float3 total = add3(directLight[idx], indirectLight[idx]);
            out.beautyHdr[idx] = {
                std::isfinite(total.x) ? std::max(total.x, 0.0F) : 0.0F,
                std::isfinite(total.y) ? std::max(total.y, 0.0F) : 0.0F,
                std::isfinite(total.z) ? std::max(total.z, 0.0F) : 0.0F,
            };

            // Update Welford online variance tracker for next frame's adaptive SPP
            const float yLum = luminance(out.beautyHdr[idx]);
            const float nF = static_cast<float>(frameIndex_ + 1U);
            const float delta = yLum - prevLumaMean_[idx];
            prevLumaMean_[idx] += delta / nF;
            prevLumaM2_[idx] += delta * (yLum - prevLumaMean_[idx]);
        }
    }

    prevGBuffer_ = std::move(gbuf);
    prevDiReservoirs_ = std::move(diSpatial);
    prevGiReservoirs_ = std::move(giSpatial);

    out.stats.populatedCacheCells = radianceCache_.populated_cells();
    out.stats.meanAdaptiveSpp = static_cast<float>(sppSum / static_cast<double>(std::max<std::size_t>(nPixels, 1U)));
    ++frameIndex_;
    return out;
}

}  // namespace dve
