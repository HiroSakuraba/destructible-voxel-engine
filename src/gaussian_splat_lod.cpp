#include "dve/gaussian_splat_lod.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <unordered_map>
#include <cstdint>

namespace dve {
namespace {

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] float saturate(float x) noexcept { return std::clamp(finite_or(x, 0.0F), 0.0F, 1.0F); }

[[nodiscard]] float trace_cov(const std::array<float, 6>& c) noexcept {
    return std::max(finite_or(c[0], 0.0F), 0.0F) +
           std::max(finite_or(c[3], 0.0F), 0.0F) +
           std::max(finite_or(c[5], 0.0F), 0.0F);
}

[[nodiscard]] float splat_radius_approx(const GaussianSplat3D& s) noexcept {
    return std::sqrt(std::max(trace_cov(s.cov) / 3.0F, 1e-8F));
}

struct CellKey {
    int x{}, y{}, z{};
    bool operator==(const CellKey& o) const noexcept { return x == o.x && y == o.y && z == o.z; }
};

struct CellKeyHash {
    std::size_t operator()(const CellKey& k) const noexcept {
        std::uint64_t h = static_cast<std::uint64_t>(static_cast<std::uint32_t>(k.x)) * 73856093ULL ^
                          static_cast<std::uint64_t>(static_cast<std::uint32_t>(k.y)) * 19349663ULL ^
                          static_cast<std::uint64_t>(static_cast<std::uint32_t>(k.z)) * 83492791ULL;
        h ^= h >> 33ULL;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33ULL;
        return static_cast<std::size_t>(h);
    }
};

}  // namespace

std::vector<float> compute_splat_visibility_importance(
    std::span<const GaussianSplat3D> splats,
    std::span<const SplatCameraView> views) {
    std::vector<float> scores(splats.size(), 0.0F);
    for (std::size_t i = 0U; i < splats.size(); ++i) {
        const auto& s = splats[i];
        const float alpha = saturate(s.opacity);
        const float rad = splat_radius_approx(s);
        if (views.empty()) {
            // View-agnostic importance: opacity * volume^(2/3)
            const float score = alpha * rad * rad;
            scores[i] = std::isfinite(score) ? score : 0.0F;
            continue;
        }
        float maxScreenContrib = 0.0F;
        for (const auto& v : views) {
            const float dx = finite_or(s.mean.x, 0.0F) - finite_or(v.position.x, 0.0F);
            const float dy = finite_or(s.mean.y, 0.0F) - finite_or(v.position.y, 0.0F);
            const float dz = finite_or(s.mean.z, 0.0F) - finite_or(v.position.z, 0.0F);
            const float flen = std::sqrt(v.forward.x * v.forward.x + v.forward.y * v.forward.y + v.forward.z * v.forward.z);
            const Float3 fwd = flen > 1e-6F ? Float3{v.forward.x / flen, v.forward.y / flen, v.forward.z / flen}
                                            : Float3{0.0F, 0.0F, -1.0F};
            const float depth = dx * fwd.x + dy * fwd.y + dz * fwd.z;
            if (depth <= std::max(v.nearPlane, 1e-3F) || depth >= std::max(v.farPlane, 1.0F)) continue;
            const float distSq = std::max(dx * dx + dy * dy + dz * dz, 1e-6F);
            const float cosAngle = depth / std::sqrt(distSq);
            const float halfFovCos = std::cos(std::clamp(v.verticalFovRadians, 0.1F, 2.8F) * 0.65F);
            if (cosAngle < halfFovCos) continue;
            const float solidAngle = (rad * rad) / distSq;
            maxScreenContrib = std::max(maxScreenContrib, alpha * solidAngle);
        }
        scores[i] = std::isfinite(maxScreenContrib) ? maxScreenContrib : 0.0F;
    }
    return scores;
}

GaussianSplat3D merge_gaussians_moment_matched(std::span<const GaussianSplat3D> cluster) noexcept {
    GaussianSplat3D out{};
    if (cluster.empty()) return out;
    if (cluster.size() == 1U) return cluster[0];

    double wSum = 0.0;
    double mx = 0.0, my = 0.0, mz = 0.0;
    double cr = 0.0, cg = 0.0, cb = 0.0;
    double transmittance = 1.0;

    for (const auto& s : cluster) {
        const double alpha = static_cast<double>(saturate(s.opacity));
        const double volW = std::max(static_cast<double>(trace_cov(s.cov)), 1e-8);
        const double w = std::max(alpha * std::sqrt(volW), 1e-8);
        wSum += w;
        mx += w * static_cast<double>(finite_or(s.mean.x, 0.0F));
        my += w * static_cast<double>(finite_or(s.mean.y, 0.0F));
        mz += w * static_cast<double>(finite_or(s.mean.z, 0.0F));
        cr += w * static_cast<double>(saturate(s.colorRgb.x));
        cg += w * static_cast<double>(saturate(s.colorRgb.y));
        cb += w * static_cast<double>(saturate(s.colorRgb.z));
        transmittance *= (1.0 - alpha * 0.65);
    }

    const double invW = 1.0 / std::max(wSum, 1e-12);
    out.mean = {static_cast<float>(mx * invW), static_cast<float>(my * invW), static_cast<float>(mz * invW)};
    out.colorRgb = {static_cast<float>(cr * invW), static_cast<float>(cg * invW), static_cast<float>(cb * invW)};
    out.opacity = saturate(static_cast<float>(1.0 - transmittance));

    // Exact law of total covariance: Cov_merged = sum_i (w_i / W) * (Cov_i + d_i * d_i^T)
    std::array<double, 6> covAcc{{0.0, 0.0, 0.0, 0.0, 0.0, 0.0}};
    for (const auto& s : cluster) {
        const double alpha = static_cast<double>(saturate(s.opacity));
        const double volW = std::max(static_cast<double>(trace_cov(s.cov)), 1e-8);
        const double w = std::max(alpha * std::sqrt(volW), 1e-8) * invW;
        const double dx = static_cast<double>(finite_or(s.mean.x, 0.0F)) - static_cast<double>(out.mean.x);
        const double dy = static_cast<double>(finite_or(s.mean.y, 0.0F)) - static_cast<double>(out.mean.y);
        const double dz = static_cast<double>(finite_or(s.mean.z, 0.0F)) - static_cast<double>(out.mean.z);
        covAcc[0] += w * (static_cast<double>(finite_or(s.cov[0], 0.0F)) + dx * dx);
        covAcc[1] += w * (static_cast<double>(finite_or(s.cov[1], 0.0F)) + dx * dy);
        covAcc[2] += w * (static_cast<double>(finite_or(s.cov[2], 0.0F)) + dx * dz);
        covAcc[3] += w * (static_cast<double>(finite_or(s.cov[3], 0.0F)) + dy * dy);
        covAcc[4] += w * (static_cast<double>(finite_or(s.cov[4], 0.0F)) + dy * dz);
        covAcc[5] += w * (static_cast<double>(finite_or(s.cov[5], 0.0F)) + dz * dz);
    }
    for (std::size_t k = 0U; k < 6U; ++k) {
        out.cov[k] = static_cast<float>(covAcc[k]);
    }
    out.cov[0] = std::max(out.cov[0], 1e-7F);
    out.cov[3] = std::max(out.cov[3], 1e-7F);
    out.cov[5] = std::max(out.cov[5], 1e-7F);
    return out;
}

std::vector<GaussianSplat3D> reduce_gaussian_splats_lod(
    std::span<const GaussianSplat3D> splats,
    std::span<const SplatCameraView> views,
    const GaussianSplatLodConfig& config,
    GaussianSplatLodStats* outStats) {
    GaussianSplatLodStats stats{};
    stats.inputCount = static_cast<std::uint32_t>(splats.size());
    std::vector<GaussianSplat3D> working;
    if (splats.empty()) {
        if (outStats) *outStats = stats;
        return working;
    }

    // 1. Visibility & opacity pruning
    const auto importance = compute_splat_visibility_importance(splats, views);
    const float minOp = saturate(config.minOpacity);
    const float minFoot = std::max(finite_or(config.minScreenFootprint, 0.0F), 0.0F);
    working.reserve(splats.size());
    for (std::size_t i = 0U; i < splats.size(); ++i) {
        if (!std::isfinite(splats[i].mean.x) || !std::isfinite(splats[i].mean.y) ||
            !std::isfinite(splats[i].mean.z)) {
            ++stats.prunedCount;
            continue;
        }
        if (saturate(splats[i].opacity) < minOp || importance[i] < minFoot) {
            ++stats.prunedCount;
            continue;
        }
        working.push_back(splats[i]);
    }

    const std::uint32_t target = std::max(config.targetCount, 1U);
    if (working.size() <= target) {
        stats.outputCount = static_cast<std::uint32_t>(working.size());
        if (outStats) *outStats = stats;
        return working;
    }

    // 2. Progressive spatial-hash moment-matched merging until <= targetCount
    Float3 bMin{working[0].mean}, bMax{working[0].mean};
    for (const auto& s : working) {
        bMin.x = std::min(bMin.x, s.mean.x); bMin.y = std::min(bMin.y, s.mean.y); bMin.z = std::min(bMin.z, s.mean.z);
        bMax.x = std::max(bMax.x, s.mean.x); bMax.y = std::max(bMax.y, s.mean.y); bMax.z = std::max(bMax.z, s.mean.z);
    }
    const float diag = std::sqrt((bMax.x - bMin.x) * (bMax.x - bMin.x) +
                                 (bMax.y - bMin.y) * (bMax.y - bMin.y) +
                                 (bMax.z - bMin.z) * (bMax.z - bMin.z));
    float cellSize = (config.mergeCellSize > 1e-5F)
                         ? config.mergeCellSize
                         : std::max(diag / std::cbrt(static_cast<float>(target) * 4.0F), 1e-3F);

    double errAccum = 0.0;
    std::uint32_t errCount = 0U;

    for (int pass = 0; pass < 16 && working.size() > target; ++pass) {
        std::unordered_map<CellKey, std::vector<GaussianSplat3D>, CellKeyHash> buckets;
        buckets.reserve(working.size());
        const float invCell = 1.0F / std::max(cellSize, 1e-5F);
        auto cell_coord = [&](float v) {
            return static_cast<int>(std::floor(std::clamp(finite_or(v, 0.0F), -1e8F, 1e8F)));
        };
        for (const auto& s : working) {
            const CellKey key{
                cell_coord((s.mean.x - bMin.x) * invCell),
                cell_coord((s.mean.y - bMin.y) * invCell),
                cell_coord((s.mean.z - bMin.z) * invCell),
            };
            buckets[key].push_back(s);
        }

        std::vector<GaussianSplat3D> next;
        next.reserve(buckets.size());
        for (auto& [_, cluster] : buckets) {
            if (cluster.size() == 1U) {
                next.push_back(cluster[0]);
            } else {
                const auto merged = merge_gaussians_moment_matched(cluster);
                for (const auto& c : cluster) {
                    const float dx = c.mean.x - merged.mean.x;
                    const float dy = c.mean.y - merged.mean.y;
                    const float dz = c.mean.z - merged.mean.z;
                    errAccum += std::sqrt(dx * dx + dy * dy + dz * dz);
                    ++errCount;
                }
                ++stats.mergedGroups;
                next.push_back(merged);
            }
        }
        working.swap(next);
        cellSize *= 1.55F;
    }

    // Final exact budget trim by importance if grid passes still slightly exceeded target
    if (working.size() > target) {
        const auto scores = compute_splat_visibility_importance(working, views);
        std::vector<std::size_t> order(working.size());
        for (std::size_t i = 0U; i < working.size(); ++i) order[i] = i;
        std::partial_sort(order.begin(), order.begin() + target, order.end(),
                          [&](std::size_t a, std::size_t b) { return scores[a] > scores[b]; });
        std::vector<GaussianSplat3D> trimmed;
        trimmed.reserve(target);
        for (std::size_t i = 0U; i < target; ++i) trimmed.push_back(working[order[i]]);
        working.swap(trimmed);
    }

    stats.outputCount = static_cast<std::uint32_t>(working.size());
    stats.meanMomentError = errCount > 0U ? static_cast<float>(errAccum / static_cast<double>(errCount)) : 0.0F;
    if (outStats) *outStats = stats;
    return working;
}

}  // namespace dve
