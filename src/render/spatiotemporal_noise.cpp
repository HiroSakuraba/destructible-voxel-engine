#include "dve/render/spatiotemporal_noise.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace dve::render {
namespace {

// Deterministic SplitMix64 PRNG for reproducible builds across platforms.
struct SplitMix64 {
    std::uint64_t state{};
    explicit SplitMix64(std::uint64_t s) : state(s) {}
    std::uint64_t next_u64() noexcept {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }
    std::uint32_t next_index(std::uint32_t bound) noexcept {
        return static_cast<std::uint32_t>(next_u64() % bound);
    }
    double next_unit() noexcept {
        return static_cast<double>(next_u64() >> 11U) * (1.0 / 9007199254740992.0);
    }
};

struct Kernel1D {
    int radius{};
    std::vector<double> w; // length = 2 * radius + 1, centered at index `radius`
};

void normalize_kernel(Kernel1D& k) {
    double sum = 0.0;
    for (double v : k.w) sum += v;
    if (sum > 0.0) {
        for (double& v : k.w) v /= sum;
    }
}

Kernel1D make_spatial_kernel(const SpatiotemporalNoiseConfig& cfg) {
    Kernel1D k;
    if (cfg.spatialFilter == SpatiotemporalSpatialFilter::Binomial) {
        k.radius = 1;
        k.w = {0.25, 0.5, 0.25};
        return k;
    }
    if (cfg.spatialFilter == SpatiotemporalSpatialFilter::Box) {
        const std::uint32_t width = std::clamp(cfg.spatialBoxWidth | 1U, 3U, 31U);
        k.radius = static_cast<int>(width / 2U);
        k.w.assign(width, 1.0 / static_cast<double>(width));
        return k;
    }
    const double sigma = std::clamp(std::isfinite(cfg.spatialSigma)
                                        ? static_cast<double>(cfg.spatialSigma) : 1.0, 0.25, 16.0);
    k.radius = std::clamp(static_cast<int>(std::ceil(sigma * 2.5)), 1, 4);
    k.w.resize(static_cast<std::size_t>(2 * k.radius + 1));
    for (int i = -k.radius; i <= k.radius; ++i) {
        const double d = static_cast<double>(i);
        k.w[static_cast<std::size_t>(i + k.radius)] = std::exp(-0.5 * (d * d) / (sigma * sigma));
    }
    normalize_kernel(k);
    return k;
}

Kernel1D make_temporal_kernel(const SpatiotemporalNoiseConfig& cfg, std::uint32_t depth) {
    Kernel1D k;
    if (depth <= 1U) {
        k.radius = 0;
        k.w = {1.0};
        return k;
    }
    const int maxR = std::max(1, static_cast<int>(depth / 2U));
    if (cfg.temporalFilter == SpatiotemporalTemporalFilter::Box) {
        const std::uint32_t width = std::clamp(cfg.temporalBoxWidth | 1U, 3U, 31U);
        k.radius = std::min(static_cast<int>(width / 2U), maxR);
        k.w.assign(static_cast<std::size_t>(2 * k.radius + 1), 1.0);
        normalize_kernel(k);
        return k;
    }
    if (cfg.temporalFilter == SpatiotemporalTemporalFilter::Gaussian) {
        const double sigma = std::clamp(std::isfinite(cfg.temporalSigma)
                                            ? static_cast<double>(cfg.temporalSigma) : 1.0, 0.25, 16.0);
        k.radius = std::clamp(static_cast<int>(std::ceil(sigma * 2.5)), 1, std::min(4, maxR));
        k.w.resize(static_cast<std::size_t>(2 * k.radius + 1));
        for (int i = -k.radius; i <= k.radius; ++i) {
            const double d = static_cast<double>(i);
            k.w[static_cast<std::size_t>(i + k.radius)] = std::exp(-0.5 * (d * d) / (sigma * sigma));
        }
        normalize_kernel(k);
        return k;
    }
    // Exponential moving average symmetric autocorrelation proxy: exp(-alpha * |dt|).
    const double alpha = std::clamp(std::isfinite(cfg.temporalAlpha)
                                        ? static_cast<double>(cfg.temporalAlpha) : 0.2, 0.01, 0.99);
    const double decay = 1.0 - alpha;
    k.radius = std::min(3, maxR);
    k.w.resize(static_cast<std::size_t>(2 * k.radius + 1));
    for (int i = -k.radius; i <= k.radius; ++i) {
        k.w[static_cast<std::size_t>(i + k.radius)] = std::pow(decay, static_cast<double>(std::abs(i)));
    }
    normalize_kernel(k);
    return k;
}

int wrap_coord(int v, int size) noexcept {
    int r = v % size;
    return r < 0 ? r + size : r;
}

double local_spatial_mean(const SpatiotemporalNoiseVolume& vol, const Kernel1D& sk,
                          int x, int y, int z) noexcept {
    const int w = static_cast<int>(vol.width);
    const int h = static_cast<int>(vol.height);
    const std::size_t sliceOff = static_cast<std::size_t>(z) * vol.height * vol.width;
    double sum = 0.0;
    for (int dy = -sk.radius; dy <= sk.radius; ++dy) {
        const double wy = sk.w[static_cast<std::size_t>(dy + sk.radius)];
        const std::size_t rowOff = sliceOff + static_cast<std::size_t>(wrap_coord(y + dy, h)) * vol.width;
        for (int dx = -sk.radius; dx <= sk.radius; ++dx) {
            const double wx = sk.w[static_cast<std::size_t>(dx + sk.radius)];
            const std::size_t idx = rowOff + static_cast<std::size_t>(wrap_coord(x + dx, w));
            sum += (wx * wy) * (static_cast<double>(vol.values[idx]) - 0.5);
        }
    }
    return sum;
}

double local_temporal_mean(const SpatiotemporalNoiseVolume& vol, const Kernel1D& tk,
                           int x, int y, int z) noexcept {
    const int d = static_cast<int>(vol.depth);
    const std::size_t stride = static_cast<std::size_t>(vol.width) * vol.height;
    const std::size_t xy = static_cast<std::size_t>(y) * vol.width + static_cast<std::size_t>(x);
    double sum = 0.0;
    for (int dz = -tk.radius; dz <= tk.radius; ++dz) {
        const double wz = tk.w[static_cast<std::size_t>(dz + tk.radius)];
        const std::size_t zz = static_cast<std::size_t>(wrap_coord(z + dz, d));
        sum += wz * (static_cast<double>(vol.values[zz * stride + xy]) - 0.5);
    }
    return sum;
}

double local_spatiotemporal_mean(const SpatiotemporalNoiseVolume& vol,
                                 const Kernel1D& sk, const Kernel1D& tk,
                                 int x, int y, int z) noexcept {
    const int w = static_cast<int>(vol.width);
    const int h = static_cast<int>(vol.height);
    const int d = static_cast<int>(vol.depth);
    const std::size_t stride = static_cast<std::size_t>(vol.width) * vol.height;
    double sum = 0.0;
    for (int dz = -tk.radius; dz <= tk.radius; ++dz) {
        const double wz = tk.w[static_cast<std::size_t>(dz + tk.radius)];
        const std::size_t sliceOff = static_cast<std::size_t>(wrap_coord(z + dz, d)) * stride;
        for (int dy = -sk.radius; dy <= sk.radius; ++dy) {
            const double wzy = wz * sk.w[static_cast<std::size_t>(dy + sk.radius)];
            const std::size_t rowOff = sliceOff + static_cast<std::size_t>(wrap_coord(y + dy, h)) * vol.width;
            for (int dx = -sk.radius; dx <= sk.radius; ++dx) {
                const double wzyx = wzy * sk.w[static_cast<std::size_t>(dx + sk.radius)];
                const std::size_t idx = rowOff + static_cast<std::size_t>(wrap_coord(x + dx, w));
                sum += wzyx * (static_cast<double>(vol.values[idx]) - 0.5);
            }
        }
    }
    return sum;
}

double local_energy_at(const SpatiotemporalNoiseVolume& vol,
                       const Kernel1D& sk, const Kernel1D& tk,
                       const SpatiotemporalNoiseConfig& cfg,
                       int x, int y, int z) noexcept {
    if (cfg.combine == SpatiotemporalCombine::Product) {
        const double m = local_spatiotemporal_mean(vol, sk, tk, x, y, z);
        return m * m;
    }
    const double ws = std::clamp(std::isfinite(cfg.spatialWeight)
                                     ? static_cast<double>(cfg.spatialWeight) : 0.5, 0.0, 1.0);
    const double ms = local_spatial_mean(vol, sk, x, y, z);
    const double mt = local_temporal_mean(vol, tk, x, y, z);
    return ws * (ms * ms) + (1.0 - ws) * (mt * mt);
}

} // namespace

std::array<float, 2> r2_sequence_2d(std::uint32_t index) noexcept {
    // Plastic constant g = 1.324717957244746...
    constexpr double a1 = 0.7548776662466927;
    constexpr double a2 = 0.5698402909980532;
    const double n = static_cast<double>(index) + 0.5;
    double fx = n * a1;
    double fy = n * a2;
    fx -= std::floor(fx);
    fy -= std::floor(fy);
    return {static_cast<float>(fx), static_cast<float>(fy)};
}

float SpatiotemporalNoiseVolume::sample_r2(std::uint32_t x, std::uint32_t y,
                                           std::uint32_t frame,
                                           std::uint32_t sampleIndex) const noexcept {
    if (width == 0U || height == 0U) return 0.5F;
    const auto off = r2_sequence_2d(sampleIndex);
    const auto ox = static_cast<std::uint32_t>(off[0] * static_cast<float>(width));
    const auto oy = static_cast<std::uint32_t>(off[1] * static_cast<float>(height));
    return sample(x % width + ox, y % height + oy, frame);
}

float SpatiotemporalNoiseVolume::sample_extended(std::uint32_t x, std::uint32_t y,
                                                 std::uint32_t sampleIndex) const noexcept {
    if (width == 0U || height == 0U || depth == 0U) return 0.5F;
    const std::uint32_t cycle = sampleIndex / depth;
    SplitMix64 rng(0xD1B54A32D192ED03ULL ^ (static_cast<std::uint64_t>(cycle) * 0x9E3779B97F4A7C15ULL));
    const std::uint32_t ox = rng.next_index(width);
    const std::uint32_t oy = rng.next_index(height);
    return sample(x % width + ox, y % height + oy, sampleIndex % depth);
}

std::vector<std::uint8_t> SpatiotemporalNoiseVolume::to_unorm8() const {
    std::vector<std::uint8_t> out(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        out[i] = static_cast<std::uint8_t>(std::clamp(std::lround(std::isfinite(values[i]) ? values[i] * 255.0F : 127.5F), 0L, 255L));
    }
    return out;
}

double spatiotemporal_filter_energy(const SpatiotemporalNoiseVolume& volume,
                                    const SpatiotemporalNoiseConfig& config) {
    if (!volume.consistent() || volume.width > 8192U || volume.height > 8192U ||
        volume.depth > 8192U) {
        return 0.0;
    }
    const Kernel1D sk = make_spatial_kernel(config);
    const Kernel1D tk = make_temporal_kernel(config, volume.depth);
    double total = 0.0;
    for (int z = 0; z < static_cast<int>(volume.depth); ++z) {
        for (int y = 0; y < static_cast<int>(volume.height); ++y) {
            for (int x = 0; x < static_cast<int>(volume.width); ++x) {
                total += local_energy_at(volume, sk, tk, config, x, y, z);
            }
        }
    }
    return total / static_cast<double>(volume.values.size());
}

SpatiotemporalNoiseVolume generate_spatiotemporal_noise(const SpatiotemporalNoiseConfig& config) {
    SpatiotemporalNoiseVolume vol;
    vol.width = std::clamp(config.width, 1U, 1024U);
    vol.height = std::clamp(config.height, 1U, 1024U);
    vol.depth = std::clamp(config.depth, 1U, 256U);
    while (static_cast<std::size_t>(vol.width) * vol.height * vol.depth > (std::size_t{1} << 24U)) {
        if (vol.depth > 1U) vol.depth /= 2U;
        else if (vol.height > 1U) vol.height /= 2U;
        else vol.width /= 2U;
    }
    const std::size_t sliceSize = static_cast<std::size_t>(vol.width) * vol.height;
    const std::size_t total = sliceSize * vol.depth;
    vol.values.resize(total);

    SplitMix64 rng(config.seed);

    // Initialize every slice with a stratified uniform permutation so each frame preserves
    // an exact uniform [0, 1) histogram across swaps (matching FastNoise's design).
    std::vector<std::uint32_t> perm(sliceSize);
    std::iota(perm.begin(), perm.end(), 0U);
    const float invN = 1.0F / static_cast<float>(sliceSize);
    for (std::uint32_t z = 0; z < vol.depth; ++z) {
        for (std::size_t i = sliceSize - 1; i > 0; --i) {
            const std::size_t j = static_cast<std::size_t>(rng.next_index(static_cast<std::uint32_t>(i + 1)));
            std::swap(perm[i], perm[j]);
        }
        const std::size_t base = static_cast<std::size_t>(z) * sliceSize;
        for (std::size_t i = 0; i < sliceSize; ++i) {
            vol.values[base + i] = (static_cast<float>(perm[i]) + 0.5F) * invN;
        }
    }

    if (sliceSize < 2U || config.annealingSteps == 0U) return vol;

    const Kernel1D sk = make_spatial_kernel(config);
    const Kernel1D tk = make_temporal_kernel(config, vol.depth);

    // Pairwise swaps within the same slice preserve the per-slice uniform histogram exactly.
    const std::uint32_t annealingSteps = std::min(config.annealingSteps, 10000000U);
    for (std::uint32_t step = 0; step < annealingSteps; ++step) {
        const std::uint32_t z = rng.next_index(vol.depth);
        const std::uint32_t a = rng.next_index(static_cast<std::uint32_t>(sliceSize));
        std::uint32_t b = rng.next_index(static_cast<std::uint32_t>(sliceSize));
        if (a == b) continue;

        const int ax = static_cast<int>(a % vol.width);
        const int ay = static_cast<int>(a / vol.width);
        const int bx = static_cast<int>(b % vol.width);
        const int by = static_cast<int>(b / vol.width);
        const int iz = static_cast<int>(z);
        const std::size_t idxA = static_cast<std::size_t>(z) * sliceSize + a;
        const std::size_t idxB = static_cast<std::size_t>(z) * sliceSize + b;

        // Evaluate only the two swapped neighborhoods + adjacent temporal slices (fast O(1) proxy).
        const auto pair_energy = [&]() -> double {
            double e = local_energy_at(vol, sk, tk, config, ax, ay, iz) +
                       local_energy_at(vol, sk, tk, config, bx, by, iz);
            if (vol.depth > 1U) {
                const int zp = wrap_coord(iz - 1, static_cast<int>(vol.depth));
                const int zn = wrap_coord(iz + 1, static_cast<int>(vol.depth));
                e += local_energy_at(vol, sk, tk, config, ax, ay, zp) +
                     local_energy_at(vol, sk, tk, config, ax, ay, zn) +
                     local_energy_at(vol, sk, tk, config, bx, by, zp) +
                     local_energy_at(vol, sk, tk, config, bx, by, zn);
            }
            return e;
        };

        const double before = pair_energy();
        std::swap(vol.values[idxA], vol.values[idxB]);
        const double after = pair_energy();
        if (after > before) {
            const double progress = static_cast<double>(step) / static_cast<double>(annealingSteps);
            const double temp = 0.015 * (1.0 - progress);
            if (temp <= 1e-8 || rng.next_unit() >= std::exp(-(after - before) / temp)) {
                std::swap(vol.values[idxA], vol.values[idxB]); // reject
            }
        }
    }

    return vol;
}

} // namespace dve::render
