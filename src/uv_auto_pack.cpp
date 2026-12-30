#include "dve/uv_auto_pack.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace dve {
namespace {

constexpr float kPi = 3.14159265358979323846F;

struct BitRaster {
    std::uint32_t w{};
    std::uint32_t h{};
    std::uint32_t stride{};
    std::vector<std::uint64_t> words;
    std::uint32_t setBits{};
};

Float2 rotate_pt(Float2 p, float c, float s) noexcept {
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

float edge_fn(Float2 a, Float2 b, Float2 p) noexcept {
    return (p.x - a.x) * (b.y - a.y) - (p.y - a.y) * (b.x - a.x);
}

BitRaster rasterize_island(const UvIslandInput& island, float angle, float scale, std::uint32_t marginPx,
                           std::uint32_t resolution) {
    BitRaster r{};
    if (island.uvs.empty() || island.indices.size() < 3U) return r;
    const float c = std::cos(angle);
    const float s = std::sin(angle);

    float minX = std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float maxY = std::numeric_limits<float>::lowest();
    std::vector<Float2> pts(island.uvs.size());
    for (std::size_t i = 0; i < island.uvs.size(); ++i) {
        const Float2 rp = rotate_pt(island.uvs[i], c, s);
        pts[i] = {rp.x * scale, rp.y * scale};
        minX = std::min(minX, pts[i].x);
        minY = std::min(minY, pts[i].y);
        maxX = std::max(maxX, pts[i].x);
        maxY = std::max(maxY, pts[i].y);
    }

    // Reject non-finite or oversized extents in double before any conversion
    // or allocation: a long-thin island must not allocate a huge mask that
    // the caller then discards for exceeding the atlas.
    if (!std::isfinite(minX) || !std::isfinite(minY) || !std::isfinite(maxX) || !std::isfinite(maxY) ||
        !std::isfinite(scale)) return BitRaster{};
    const double padD = static_cast<double>(std::min(marginPx, resolution));
    const double wD = std::ceil(static_cast<double>(maxX) - minX) + 2.0 * padD + 1.0;
    const double hD = std::ceil(static_cast<double>(maxY) - minY) + 2.0 * padD + 1.0;
    if (!(wD >= 1.0) || !(hD >= 1.0) || wD > resolution || hD > resolution) return BitRaster{};
    const float pad = static_cast<float>(padD);
    r.w = static_cast<std::uint32_t>(wD);
    r.h = static_cast<std::uint32_t>(hD);
    r.stride = (r.w + 63U) / 64U;
    r.words.assign(static_cast<std::size_t>(r.h) * r.stride, 0ULL);

    const auto mark = [&](std::uint32_t x, std::uint32_t y) noexcept {
        if (x >= r.w || y >= r.h) return;
        std::uint64_t& w = r.words[static_cast<std::size_t>(y) * r.stride + (x >> 6U)];
        const std::uint64_t bit = 1ULL << (x & 63U);
        if ((w & bit) == 0ULL) {
            w |= bit;
            ++r.setBits;
        }
    };

    for (std::size_t t = 0; t + 2U < island.indices.size(); t += 3U) {
        const std::uint32_t i0 = island.indices[t + 0U];
        const std::uint32_t i1 = island.indices[t + 1U];
        const std::uint32_t i2 = island.indices[t + 2U];
        if (i0 >= pts.size() || i1 >= pts.size() || i2 >= pts.size()) continue;
        Float2 a = pts[i0];
        Float2 b = pts[i1];
        Float2 d = pts[i2];
        a = {a.x - minX + pad, a.y - minY + pad};
        b = {b.x - minX + pad, b.y - minY + pad};
        d = {d.x - minX + pad, d.y - minY + pad};

        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, d.x}) - pad)));
        const int x1 = std::min(static_cast<int>(r.w) - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, d.x}) + pad)));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, d.y}) - pad)));
        const int y1 = std::min(static_cast<int>(r.h) - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, d.y}) + pad)));

        const float area = edge_fn(a, b, d);
        const float sign = area >= 0.0F ? 1.0F : -1.0F;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const Float2 p{static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F};
                // edge_fn is signed distance times edge length, so the
                // margin threshold scales with each edge's length.
                const float lenAB = std::hypot(b.x - a.x, b.y - a.y);
                const float lenBD = std::hypot(d.x - b.x, d.y - b.y);
                const float lenDA = std::hypot(a.x - d.x, a.y - d.y);
                if (edge_fn(a, b, p) * sign >= -pad * lenAB &&
                    edge_fn(b, d, p) * sign >= -pad * lenBD &&
                    edge_fn(d, a, p) * sign >= -pad * lenDA) {
                    mark(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
                }
            }
        }
    }
    return r;
}

bool fits_board(const std::vector<std::uint64_t>& board, std::uint32_t boardStride,
                const BitRaster& mask, std::uint32_t gx, std::uint32_t gy) noexcept {
    const std::uint32_t wordShift = gx >> 6U;
    const std::uint32_t bitShift = gx & 63U;
    for (std::uint32_t row = 0; row < mask.h; ++row) {
        const std::size_t br = static_cast<std::size_t>(gy + row) * boardStride;
        const std::size_t mr = static_cast<std::size_t>(row) * mask.stride;
        for (std::uint32_t wc = 0; wc < mask.stride; ++wc) {
            const std::uint64_t word = mask.words[mr + wc];
            if (word == 0ULL) continue;
            if ((board[br + wordShift + wc] & (word << bitShift)) != 0ULL) return false;
            if (bitShift != 0U && wordShift + wc + 1U < boardStride) {
                if ((board[br + wordShift + wc + 1U] & (word >> (64U - bitShift))) != 0ULL) return false;
            }
        }
    }
    return true;
}

void stamp_board(std::vector<std::uint64_t>& board, std::uint32_t boardStride,
                 const BitRaster& mask, std::uint32_t gx, std::uint32_t gy) noexcept {
    const std::uint32_t wordShift = gx >> 6U;
    const std::uint32_t bitShift = gx & 63U;
    for (std::uint32_t row = 0; row < mask.h; ++row) {
        const std::size_t br = static_cast<std::size_t>(gy + row) * boardStride;
        const std::size_t mr = static_cast<std::size_t>(row) * mask.stride;
        for (std::uint32_t wc = 0; wc < mask.stride; ++wc) {
            const std::uint64_t word = mask.words[mr + wc];
            if (word == 0ULL) continue;
            board[br + wordShift + wc] |= word << bitShift;
            if (bitShift != 0U && wordShift + wc + 1U < boardStride) {
                board[br + wordShift + wc + 1U] |= word >> (64U - bitShift);
            }
        }
    }
}

} // namespace

std::vector<Float3> uv_fibonacci_hemisphere(std::uint32_t rayCount) {
    const std::uint32_t n = std::clamp(rayCount, 1U, 1U << 20U);
    const float goldenAngle = kPi * (3.0F - std::sqrt(5.0F));
    std::vector<Float3> dirs;
    dirs.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        const float offset = static_cast<float>(i) + 0.5F;
        const float u = offset / static_cast<float>(n);
        const float z = std::sqrt(std::clamp(1.0F - u, 1e-6F, 1.0F));
        const float rad = std::sqrt(std::clamp(u, 0.0F, 1.0F));
        const float phi = offset * goldenAngle;
        dirs.push_back({rad * std::cos(phi), rad * std::sin(phi), z});
    }
    return dirs;
}

float compute_uv_cut_cost(const UvEdgeCostInput& edge) noexcept {
    if (!std::isfinite(edge.length) || !std::isfinite(edge.signedDihedralDeg) ||
        !std::isfinite(edge.visibility01)) return 1e6F;
    const float baseLen = std::max(edge.length, 1e-6F);
    if (edge.isLockedInterior) return 1e6F * baseLen;
    const float visFactor = 0.30F + 0.70F * std::clamp(edge.visibility01, 0.0F, 1.0F);
    const float absAngle = std::abs(edge.signedDihedralDeg);
    float creaseFactor = 1.20F;
    if (edge.isBoundary || edge.isForcedSeam) creaseFactor = 0.05F;
    else if (absAngle >= 32.0F) creaseFactor = 0.14F;
    else if (edge.signedDihedralDeg <= -12.0F) creaseFactor = 0.24F;
    else if (absAngle >= 18.0F) creaseFactor = 0.48F;
    return baseLen * visFactor * creaseFactor;
}

UvPackResult pack_uv_islands_bitboard(const std::vector<UvIslandInput>& islands,
                                      std::uint32_t resolution,
                                      std::uint32_t marginPx,
                                      std::uint32_t rotationSteps) {
    UvPackResult out;
    out.placements.resize(islands.size());
    if (islands.empty()) {
        out.allPlaced = true;
        return out;
    }

    const std::uint32_t res = std::clamp(resolution, 32U, 1024U);
    marginPx = std::min(marginPx, res / 4U);
    // An island with no valid triangle or non-finite UVs cannot be placed;
    // reporting it placed would let callers collapse the chart onto the
    // placement offset.
    for (const auto& island : islands) {
        bool valid = false;
        for (const Float2 p : island.uvs)
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) return out;
        for (std::size_t t = 0; t + 2U < island.indices.size(); t += 3U)
            if (island.indices[t] < island.uvs.size() && island.indices[t + 1U] < island.uvs.size() &&
                island.indices[t + 2U] < island.uvs.size()) valid = true;
        if (!valid) return out;
    }
    const std::uint32_t stride = (res + 63U) / 64U;
    const std::uint32_t rots = std::clamp(rotationSteps, 1U, 8U);

    // Estimate initial scale from summed bounding-box areas.
    double totalArea = 0.0;
    std::vector<float> islandArea(islands.size(), 0.0F);
    for (std::size_t i = 0; i < islands.size(); ++i) {
        float minX = 1e30F, minY = 1e30F, maxX = -1e30F, maxY = -1e30F;
        for (const Float2 p : islands[i].uvs) {
            minX = std::min(minX, p.x);
            minY = std::min(minY, p.y);
            maxX = std::max(maxX, p.x);
            maxY = std::max(maxY, p.y);
        }
        const double a = std::max(0.0, (static_cast<double>(maxX) - minX) *
                                       (static_cast<double>(maxY) - minY));
        islandArea[i] = static_cast<float>(std::min(a, 1e30));
        totalArea += a;
    }

    std::vector<std::size_t> order(islands.size());
    std::iota(order.begin(), order.end(), 0U);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return islandArea[a] > islandArea[b];
    });

    float scale = totalArea > 1e-12
        ? static_cast<float>(static_cast<double>(res) * 0.85 / std::sqrt(totalArea)) : 1.0F;
    if (!std::isfinite(scale) || !(scale > 0.0F)) return out;
    const float invRes = 1.0F / static_cast<float>(res);

    for (int attempt = 0; attempt < 8; ++attempt) {
        std::vector<std::uint64_t> board(static_cast<std::size_t>(res) * stride, 0ULL);
        std::vector<std::uint8_t> rowFull(res, 0U);
        const std::uint32_t coarseCols = (res + 15U) / 16U;
        const std::uint32_t coarseRows = (res + 15U) / 16U;
        std::vector<std::uint8_t> coarseFull(static_cast<std::size_t>(coarseRows) * coarseCols, 0U);
        const auto block_full = [&](std::uint32_t x, std::uint32_t y) noexcept -> bool {
            return coarseFull[static_cast<std::size_t>(y >> 4U) * coarseCols + (x >> 4U)] != 0U;
        };
        const auto update_coarse = [&](std::uint32_t gx, std::uint32_t gy, std::uint32_t mw, std::uint32_t mh) noexcept {
            for (std::uint32_t y = gy; y < gy + mh && y < res; ++y) {
                if (rowFull[y]) continue;
                bool full = true;
                const std::size_t br = static_cast<std::size_t>(y) * stride;
                const std::uint32_t fullWords = res >> 6U;
                for (std::uint32_t wc = 0; wc < fullWords; ++wc) {
                    if (board[br + wc] != ~0ULL) { full = false; break; }
                }
                if (full && (res & 63U) != 0U) {
                    const std::uint64_t tailMask = (1ULL << (res & 63U)) - 1ULL;
                    if ((board[br + fullWords] & tailMask) != tailMask) full = false;
                }
                if (full) rowFull[y] = 1U;
            }
            const std::uint32_t by0 = gy >> 4U;
            const std::uint32_t by1 = std::min(coarseRows - 1U, (gy + mh - 1U) >> 4U);
            const std::uint32_t bx0 = gx >> 4U;
            const std::uint32_t bx1 = std::min(coarseCols - 1U, (gx + mw - 1U) >> 4U);
            for (std::uint32_t by = by0; by <= by1; ++by) {
                for (std::uint32_t bx = bx0; bx <= bx1; ++bx) {
                    std::uint8_t& cf = coarseFull[static_cast<std::size_t>(by) * coarseCols + bx];
                    if (cf) continue;
                    const std::uint32_t y0 = by << 4U;
                    const std::uint32_t y1 = std::min(res, y0 + 16U);
                    const std::uint32_t x0 = bx << 4U;
                    const std::uint32_t widthBits = std::min(16U, res - x0);
                    const std::uint32_t wc = x0 >> 6U;
                    const std::uint32_t shift = x0 & 63U;
                    const std::uint64_t bmask = (widthBits == 64U ? ~0ULL : ((1ULL << widthBits) - 1ULL)) << shift;
                    bool all = true;
                    for (std::uint32_t y = y0; y < y1; ++y) {
                        if ((board[static_cast<std::size_t>(y) * stride + wc] & bmask) != bmask) { all = false; break; }
                    }
                    if (all) cf = 1U;
                }
            }
        };
        std::vector<UvIslandPlacement> placements(islands.size());
        bool ok = true;
        std::uint64_t filledBits = 0ULL;

        for (std::size_t idx : order) {
            bool placed = false;
            float bestScore = std::numeric_limits<float>::max();
            std::uint32_t bestX = 0, bestY = 0;
            float bestAngle = 0.0F;
            BitRaster bestMask{};

            for (std::uint32_t ri = 0; ri < rots; ++ri) {
                const float angle = (2.0F * kPi * static_cast<float>(ri)) / static_cast<float>(rots);
                BitRaster mask = rasterize_island(islands[idx], angle, scale, marginPx, res);
                if (mask.w > res || mask.h > res || mask.w == 0U || mask.h == 0U) continue;
                const std::uint32_t maxY = res - mask.h;
                const std::uint32_t maxX = res - mask.w;
                for (std::uint32_t y = 0; y <= maxY; ++y) {
                    const float scoreY = static_cast<float>(y + mask.h);
                    if (scoreY >= bestScore) break;
                    if (rowFull[y]) continue;
                    for (std::uint32_t x = 0; x <= maxX; ++x) {
                        if (block_full(x, y)) {
                            x = ((x >> 4U) + 1U) * 16U - 1U;
                            continue;
                        }
                        if (fits_board(board, stride, mask, x, y)) {
                            const float score = static_cast<float>(y + mask.h) + 0.01F * static_cast<float>(x);
                            if (score < bestScore) {
                                bestScore = score;
                                bestX = x;
                                bestY = y;
                                bestAngle = angle;
                                bestMask = mask; // copy: the row search continues with mask
                                placed = true;
                            }
                            break; // leftmost valid X on this row
                        }
                    }
                }
            }

            if (!placed) {
                ok = false;
                break;
            }
            stamp_board(board, stride, bestMask, bestX, bestY);
            update_coarse(bestX, bestY, bestMask.w, bestMask.h);
            filledBits += bestMask.setBits;
            placements[idx] = {idx, bestAngle, {static_cast<float>(bestX) * invRes, static_cast<float>(bestY) * invRes}, true};
        }

        if (ok) {
            out.placements = std::move(placements);
            out.scale = scale * invRes;
            out.utilization = static_cast<float>(filledBits) / static_cast<float>(static_cast<double>(res) * res);
            out.allPlaced = true;
            return out;
        }
        scale *= 0.80F;
    }

    out.allPlaced = false;
    return out;
}

} // namespace dve
