#include "dve/terrain_erosion.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <queue>
#include <utility>

namespace dve {
namespace {

constexpr float kDiag = 1.41421F;
constexpr std::array<std::array<int, 2>, 8> kOff{{
    {1, 0}, {-1, 0}, {0, 1}, {0, -1},
    {1, 1}, {-1, 1}, {1, -1}, {-1, -1},
}};
constexpr std::array<float, 8> kLen{1.0F, 1.0F, 1.0F, 1.0F, kDiag, kDiag, kDiag, kDiag};

std::uint32_t hash3(std::uint32_t a, std::uint32_t b, std::uint32_t seed) noexcept {
    std::uint32_t h = a * 374761393U + b * 668265263U + seed * 1442695041U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    return h ^ (h >> 16U);
}

float unit_hash3(std::uint32_t a, std::uint32_t b, std::uint32_t seed) noexcept {
    return static_cast<float>(hash3(a, b, seed) & 0x00FFFFFFU) * (1.0F / 16777216.0F);
}

struct Rng64 {
    std::uint64_t s{};
    explicit Rng64(std::uint64_t seed) : s(seed) {}
    std::uint64_t next() noexcept {
        std::uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }
    float unit() noexcept {
        return static_cast<float>(next() >> 40U) * (1.0F / 16777216.0F);
    }
};

bool valid_field(const TerrainHeightfield& field, std::uint32_t minSize) {
    const std::uint32_t n = field.size;
    if (n < minSize || n > 4096U || field.heights.size() != static_cast<std::size_t>(n) * n)
        return false;
    if (!std::isfinite(field.cellMeters)) return false;
    for (float h : field.heights) if (!std::isfinite(h)) return false;
    return true;
}
float finite_or(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }

} // namespace

TerrainFlowResult compute_terrain_flow(const TerrainHeightfield& field, float jitter, std::uint32_t seed) {
    TerrainFlowResult flow;
    const std::uint32_t n = field.size;
    if (!valid_field(field, 3U)) return flow;
    jitter = std::clamp(finite_or(jitter, 0.0F), 0.0F, 1.9F);
    const std::size_t nn = static_cast<std::size_t>(n) * n;
    const float cell = std::max(field.cellMeters, 1e-4F);

    std::vector<float> fill = field.heights;
    std::vector<std::uint8_t> seen(nn, 0U);
    std::vector<std::uint32_t> parent(nn);
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(nn); ++i) parent[i] = i;

    struct Node {
        float h;
        std::uint32_t idx;
        bool operator>(const Node& o) const noexcept { return h > o.h; }
    };
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> heap;

    for (std::uint32_t z = 0; z < n; ++z) {
        for (std::uint32_t x = 0; x < n; ++x) {
            if (x == 0U || z == 0U || x + 1U == n || z + 1U == n) {
                const std::uint32_t k = z * n + x;
                seen[k] = 1U;
                heap.push({fill[k], k});
            }
        }
    }

    flow.order.reserve(nn);
    std::vector<std::uint32_t> rank(nn, 0U);
    const float eps = cell * 2e-4F;
    while (!heap.empty()) {
        const Node cur = heap.top();
        heap.pop();
        rank[cur.idx] = static_cast<std::uint32_t>(flow.order.size());
        flow.order.push_back(cur.idx);
        const int x = static_cast<int>(cur.idx % n);
        const int z = static_cast<int>(cur.idx / n);
        for (std::size_t d = 0; d < 8U; ++d) {
            const int nx = x + kOff[d][0];
            const int nz = z + kOff[d][1];
            if (nx < 0 || nz < 0 || nx >= static_cast<int>(n) || nz >= static_cast<int>(n)) continue;
            const std::uint32_t q = static_cast<std::uint32_t>(nz) * n + static_cast<std::uint32_t>(nx);
            if (!seen[q]) {
                seen[q] = 1U;
                parent[q] = cur.idx;
                fill[q] = std::max(fill[q], fill[cur.idx] + eps * kLen[d]);
                heap.push({fill[q], q});
            }
        }
    }

    flow.receiver.assign(nn, 0U);
    flow.distance.assign(nn, cell);
    for (std::uint32_t z = 0; z < n; ++z) {
        for (std::uint32_t x = 0; x < n; ++x) {
            const std::uint32_t k = z * n + x;
            std::uint32_t bestR = parent[k];
            float bestD = cell;
            float bestSlope = 0.0F;
            if (parent[k] != k) {
                const bool diagP = (parent[k] % n != x) && (parent[k] / n != z);
                bestD = diagP ? cell * kDiag : cell;
                for (std::size_t d = 0; d < 8U; ++d) {
                    const int nx = static_cast<int>(x) + kOff[d][0];
                    const int nz = static_cast<int>(z) + kOff[d][1];
                    if (nx < 0 || nz < 0 || nx >= static_cast<int>(n) || nz >= static_cast<int>(n)) continue;
                    const std::uint32_t m = static_cast<std::uint32_t>(nz) * n + static_cast<std::uint32_t>(nx);
                    if (rank[m] >= rank[k]) continue;
                    const float w = 1.0F + jitter * (unit_hash3(k, static_cast<std::uint32_t>(d), seed) - 0.5F);
                    const float slope = ((fill[k] - fill[m]) / (kLen[d] * cell)) * w;
                    if (slope > bestSlope) {
                        bestSlope = slope;
                        bestR = m;
                        bestD = kLen[d] * cell;
                    }
                }
            }
            flow.receiver[k] = bestR;
            flow.distance[k] = bestD;
        }
    }

    flow.area.assign(nn, cell * cell);
    for (auto it = flow.order.rbegin(); it != flow.order.rend(); ++it) {
        const std::uint32_t k = *it;
        const std::uint32_t r = flow.receiver[k];
        if (r != k) flow.area[r] += flow.area[k];
    }
    return flow;
}

void erode_stream_power(TerrainHeightfield& field, const StreamPowerParams& params) {
    if (!valid_field(field, 3U)) return;
    if (!std::isfinite(params.dt) || !std::isfinite(params.wearRate) ||
        !std::isfinite(params.areaExponent) || !std::isfinite(params.upliftPerIter) ||
        params.dt < 0.0F || params.wearRate < 0.0F) return;
    const std::uint32_t iterations = std::min(params.iterations, 4096U);
    for (std::uint32_t it = 0; it < iterations; ++it) {
        const TerrainFlowResult flow = compute_terrain_flow(field, params.jitter, params.seed + it * 7919U);
        // Braun & Willett implicit sweep in drainage order (outlets -> headwaters).
        for (std::uint32_t k : flow.order) {
            const std::uint32_t r = flow.receiver[k];
            if (r == k) continue;
            const double fD = static_cast<double>(params.dt) * params.wearRate *
                              std::pow(static_cast<double>(flow.area[k]),
                                       static_cast<double>(params.areaExponent)) /
                              std::max(flow.distance[k], 1e-4F);
            if (!std::isfinite(fD) || fD < 0.0) continue;
            const float f = static_cast<float>(std::min(fD, 1e30));
            const float hNew = (field.heights[k] + params.dt * params.upliftPerIter + f * field.heights[r]) / (1.0F + f);
            if (std::isfinite(hNew)) field.heights[k] = hNew;
        }
    }
}

void erode_droplets(TerrainHeightfield& field, const DropletErosionParams& params) {
    const std::uint32_t n = field.size;
    if (!valid_field(field, 5U)) return;
    if (!std::isfinite(params.inertia) || !std::isfinite(params.capacity) ||
        !std::isfinite(params.erodeRate) || !std::isfinite(params.depositRate)) return;
    const float inertia = std::clamp(params.inertia, 0.0F, 0.99F);
    const float capacity = std::max(params.capacity, 0.0F);
    const float erodeRate = std::max(params.erodeRate, 0.0F);
    const float depositRate = std::max(params.depositRate, 0.0F);
    const std::uint32_t droplets = std::min(params.droplets, 10000000U);
    const std::uint32_t maxLife = std::min(params.maxLife, 10000U);
    const float cell = std::max(field.cellMeters, 1e-4F);
    const int r = std::clamp(params.brushRadius, 1, 6);

    struct Tap {
        int dx;
        int dz;
        float w;
    };
    std::vector<Tap> brush;
    float wSum = 0.0F;
    for (int dz = -r; dz <= r; ++dz) {
        for (int dx = -r; dx <= r; ++dx) {
            const float w = 1.0F - std::sqrt(static_cast<float>(dx * dx + dz * dz)) / (static_cast<float>(r) + 0.5F);
            if (w > 0.0F) {
                brush.push_back({dx, dz, w});
                wSum += w;
            }
        }
    }
    for (Tap& t : brush) t.w /= wSum;

    Rng64 rng(params.seed);
    const float edge = static_cast<float>(r) + 1.0F;
    const float maxCoord = static_cast<float>(n) - edge - 1.0F;
    const auto sample_bilinear = [&](float x, float z, float& gx, float& gz) -> float {
        const auto i = static_cast<std::uint32_t>(x);
        const auto j = static_cast<std::uint32_t>(z);
        const float fx = x - static_cast<float>(i);
        const float fz = z - static_cast<float>(j);
        const float a = field.at(i, j);
        const float b = field.at(i + 1U, j);
        const float c = field.at(i, j + 1U);
        const float d = field.at(i + 1U, j + 1U);
        gx = (b - a) * (1.0F - fz) + (d - c) * fz;
        gz = (c - a) * (1.0F - fx) + (d - b) * fx;
        return (a * (1.0F - fx) + b * fx) * (1.0F - fz) + (c * (1.0F - fx) + d * fx) * fz;
    };

    for (std::uint32_t drop = 0; drop < droplets; ++drop) {
        float x = edge + rng.unit() * (maxCoord - edge);
        float z = edge + rng.unit() * (maxCoord - edge);
        float dx = 0.0F, dz = 0.0F, speed = 1.0F, water = 1.0F, sed = 0.0F;
        for (std::uint32_t step = 0; step < maxLife; ++step) {
            if (!(x >= edge && z >= edge && x < maxCoord && z < maxCoord)) break;
            const auto i = static_cast<std::uint32_t>(x);
            const auto j = static_cast<std::uint32_t>(z);
            const float fx = x - static_cast<float>(i);
            const float fz = z - static_cast<float>(j);
            float gx = 0.0F, gz = 0.0F;
            const float h0 = sample_bilinear(x, z, gx, gz);
            const float gl = std::max(std::hypot(gx, gz), 1e-6F);
            dx = dx * inertia - (gx / gl) * (1.0F - inertia);
            dz = dz * inertia - (gz / gl) * (1.0F - inertia);
            const float dl = std::hypot(dx, dz);
            if (!(dl >= 1e-5F) || !std::isfinite(dl)) break;
            dx /= dl;
            dz /= dl;
            x += dx;
            z += dz;
            if (!(x >= edge && z >= edge && x < maxCoord && z < maxCoord)) break;

            float dummyX = 0.0F, dummyZ = 0.0F;
            const float h1 = sample_bilinear(x, z, dummyX, dummyZ);
            const float dh = h1 - h0;
            if (!std::isfinite(dh)) break;
            const float cap = std::max(-dh / cell, 0.004F) * speed * water * capacity * cell;

            if (sed > cap || dh > 0.0F) {
                const float dep = dh > 0.0F ? std::min(dh, sed) : (sed - cap) * depositRate;
                sed -= dep;
                field.at(i, j) += dep * (1.0F - fx) * (1.0F - fz);
                field.at(i + 1U, j) += dep * fx * (1.0F - fz);
                field.at(i, j + 1U) += dep * (1.0F - fx) * fz;
                field.at(i + 1U, j + 1U) += dep * fx * fz;
                if (dh > 0.0F && sed <= 0.0F) break;
            } else {
                const float er = std::min((cap - sed) * erodeRate, -dh * 0.6F);
                if (er > 0.0F) {
                    for (const Tap& t : brush) {
                        field.at(static_cast<std::uint32_t>(static_cast<int>(i) + t.dx),
                                 static_cast<std::uint32_t>(static_cast<int>(j) + t.dz)) -= er * t.w;
                    }
                    sed += er;
                }
            }
            speed = std::min(3.5F, std::sqrt(std::max(0.05F, speed * speed * 0.92F - (dh / cell) * 1.6F)));
            water *= 0.985F;
        }
    }
}

void slump_thermal(TerrainHeightfield& field, float maxSlope, std::uint32_t iterations) {
    const std::uint32_t n = field.size;
    if (!valid_field(field, 3U) || !std::isfinite(maxSlope) || maxSlope < 0.0F) return;
    iterations = std::min(iterations, 10000U);
    const float cell = std::max(field.cellMeters, 1e-4F);
    std::vector<float> delta(field.heights.size());
    for (std::uint32_t it = 0; it < iterations; ++it) {
        std::fill(delta.begin(), delta.end(), 0.0F);
        for (std::uint32_t z = 1U; z + 1U < n; ++z) {
            for (std::uint32_t x = 1U; x + 1U < n; ++x) {
                const float h = field.at(x, z);
                float maxExcess = 0.0F;
                float totalExcess = 0.0F;
                std::array<float, 8> excess{};
                for (std::size_t d = 0; d < 8U; ++d) {
                    const float nh = field.at(static_cast<std::uint32_t>(static_cast<int>(x) + kOff[d][0]),
                                              static_cast<std::uint32_t>(static_cast<int>(z) + kOff[d][1]));
                    const float limit = maxSlope * cell * kLen[d];
                    const float ex = (h - nh) - limit;
                    if (ex > 0.0F) {
                        excess[d] = ex;
                        totalExcess += ex;
                        maxExcess = std::max(maxExcess, ex);
                    }
                }
                if (totalExcess > 0.0F) {
                    const float move = 0.45F * maxExcess;
                    delta[static_cast<std::size_t>(z) * n + x] -= move;
                    for (std::size_t d = 0; d < 8U; ++d) {
                        if (excess[d] <= 0.0F) continue;
                        const auto nx = static_cast<std::uint32_t>(static_cast<int>(x) + kOff[d][0]);
                        const auto nz = static_cast<std::uint32_t>(static_cast<int>(z) + kOff[d][1]);
                        delta[static_cast<std::size_t>(nz) * n + nx] += move * (excess[d] / totalExcess);
                    }
                }
            }
        }
        for (std::size_t k = 0; k < delta.size(); ++k) field.heights[k] += delta[k];
    }
}

void apply_bedded_strata(TerrainHeightfield& field, const BeddedStrataParams& params) {
    if (!valid_field(field, 1U) || !std::isfinite(params.layerThicknessMeters) ||
        !std::isfinite(params.terraceStrength) || !std::isfinite(params.hardnessVariation)) return;
    const float t = std::max(params.layerThicknessMeters, 0.1F);
    const float s = std::clamp(params.terraceStrength, 0.0F, 1.0F);
    const float hv = std::clamp(params.hardnessVariation, 0.0F, 0.9F);
    for (float& h : field.heights) {
        const float layer = h / t;
        const float idx = std::floor(layer);
        const float frac = layer - idx;
        // Modulate shelf steepness deterministically per geological stratum.
        const float hard = 0.5F + 0.5F * std::sin(idx * 2.3999632F);
        const float strength = std::clamp(s * (1.0F - hv * 0.5F + hv * hard), 0.0F, 1.0F);
        // Smoothstep terrace profile preserves continuity while creating crisp rock benches.
        const float terrace = frac * frac * (3.0F - 2.0F * frac);
        const float stepped = idx + (frac * (1.0F - strength) + terrace * terrace * strength);
        h = stepped * t;
    }
}

} // namespace dve
