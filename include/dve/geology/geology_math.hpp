#pragma once
// ============================================================================
// DVE-ProceduralGeology — Deterministic 3D Geology & Voronoi Math (MIT)
// Zero external dependencies (pure C++23). Compatible with dve::Float3/Float2.
// ============================================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace dve::geo {

struct Vec2 {
    float x{0.0f}, y{0.0f};
};

struct Vec3 {
    float x{0.0f}, y{0.0f}, z{0.0f};
};

[[nodiscard]] inline constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] inline constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] inline constexpr Vec3 operator*(Vec3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] inline constexpr Vec3 operator*(float s, Vec3 a) noexcept { return a * s; }
[[nodiscard]] inline constexpr Vec3 operator*(Vec3 a, Vec3 b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
[[nodiscard]] inline constexpr float dot3(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] inline constexpr Vec3 cross3(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] inline float length3(Vec3 a) noexcept { return std::sqrt(dot3(a, a)); }
[[nodiscard]] inline Vec3 normalize3(Vec3 a) noexcept {
    const float l = length3(a);
    return (l > 1.0e-7f) ? (a * (1.0f / l)) : Vec3{0.0f, 1.0f, 0.0f};
}
[[nodiscard]] inline Vec3 lerp3(Vec3 a, Vec3 b, float t) noexcept { return a + (b - a) * t; }
[[nodiscard]] inline float clamp01(float x) noexcept { return std::clamp(x, 0.0f, 1.0f); }
[[nodiscard]] inline float smoothstep(float e0, float e1, float x) noexcept {
    const float t = clamp01((x - e0) / std::max(e1 - e0, 1.0e-6f));
    return t * t * (3.0f - 2.0f * t);
}

// Deterministic PCG32-style integer hash (matches HLSL uint hash bit-for-bit)
[[nodiscard]] inline std::uint32_t pcg_u32(std::uint32_t v) noexcept {
    std::uint32_t state = v * 747796405U + 2891336453U;
    std::uint32_t word = ((state >> ((state >> 28U) + 4U)) ^ state) * 277803737U;
    return (word >> 22U) ^ word;
}

[[nodiscard]] inline std::uint32_t hash3i(std::int32_t x, std::int32_t y, std::int32_t z, std::uint32_t seed = 0U) noexcept {
    const std::uint32_t hx = pcg_u32(static_cast<std::uint32_t>(x) ^ seed);
    const std::uint32_t hy = pcg_u32(static_cast<std::uint32_t>(y) ^ (hx + 0x9E3779B9U));
    return pcg_u32(static_cast<std::uint32_t>(z) ^ (hy + 0x85EBCA6BU));
}

[[nodiscard]] inline float u32_to_unit(std::uint32_t h) noexcept {
    return static_cast<float>(h >> 8U) * (1.0f / 16777216.0f);
}

[[nodiscard]] inline Vec3 hash3f(std::int32_t x, std::int32_t y, std::int32_t z, std::uint32_t seed = 0U) noexcept {
    const std::uint32_t h0 = hash3i(x, y, z, seed);
    const std::uint32_t h1 = pcg_u32(h0 ^ 0xA511E9B3U);
    const std::uint32_t h2 = pcg_u32(h1 ^ 0x63D83595U);
    return {u32_to_unit(h0), u32_to_unit(h1), u32_to_unit(h2)};
}

// Uniformly distributed unit vector on S^2 from a deterministic integer cell ID
[[nodiscard]] inline Vec3 hash_unit_dir(std::uint32_t id) noexcept {
    const float u = u32_to_unit(pcg_u32(id ^ 0x27D4EB2DU));
    const float v = u32_to_unit(pcg_u32(id ^ 0x165667B1U));
    const float z = 2.0f * u - 1.0f;
    const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
    const float phi = 2.0f * std::numbers::pi_v<float> * v;
    return {r * std::cos(phi), z, r * std::sin(phi)};
}

// Smooth 3D value noise in [0, 1]
[[nodiscard]] inline float value_noise_3d(Vec3 p, std::uint32_t seed = 0U) noexcept {
    const auto ix = static_cast<std::int32_t>(std::floor(p.x));
    const auto iy = static_cast<std::int32_t>(std::floor(p.y));
    const auto iz = static_cast<std::int32_t>(std::floor(p.z));
    const float fx = p.x - static_cast<float>(ix);
    const float fy = p.y - static_cast<float>(iy);
    const float fz = p.z - static_cast<float>(iz);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float uz = fz * fz * (3.0f - 2.0f * fz);

    auto c = [&](std::int32_t dx, std::int32_t dy, std::int32_t dz) noexcept {
        return u32_to_unit(hash3i(ix + dx, iy + dy, iz + dz, seed));
    };
    const float x00 = c(0, 0, 0) + (c(1, 0, 0) - c(0, 0, 0)) * ux;
    const float x10 = c(0, 1, 0) + (c(1, 1, 0) - c(0, 1, 0)) * ux;
    const float x01 = c(0, 0, 1) + (c(1, 0, 1) - c(0, 0, 1)) * ux;
    const float x11 = c(0, 1, 1) + (c(1, 1, 1) - c(0, 1, 1)) * ux;
    const float y0 = x00 + (x10 - x00) * uy;
    const float y1 = x01 + (x11 - x01) * uy;
    return y0 + (y1 - y0) * uz;
}

[[nodiscard]] inline float fbm_3d(Vec3 p, int octaves = 4, std::uint32_t seed = 0U) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * (2.0f * value_noise_3d(p, seed + static_cast<std::uint32_t>(i) * 1013U) - 1.0f);
        norm += amp;
        p = p * 2.03f;
        amp *= 0.5f;
    }
    return (norm > 0.0f) ? (sum / norm) : 0.0f;
}

struct Voronoi3DResult {
    float         f1{0.0f};      // nearest feature distance (in cell units)
    float         f2{0.0f};      // second-nearest feature distance (F2 - F1 = sharp edge distance)
    std::uint32_t cell_id{0U};   // stable 3D crystal grain identifier
    Vec3          cell_center{}; // nearest feature point in scaled space
    Vec3          cell_axis{};   // per-crystal unit orientation vector on S^2
    Vec3          edge_normal{0.0f, 1.0f, 0.0f}; // unit direction toward the neighbouring cell
    float         edge_distance{0.0f};           // true distance to the shared cell wall (cell units)
};

// 3D jittered Voronoi cellular evaluation for crystalline grains, hydrothermal veins & vesicles
[[nodiscard]] inline Voronoi3DResult voronoi_3d(Vec3 p, float jitter = 0.85f, std::uint32_t seed = 0U) noexcept {
    const auto ix = static_cast<std::int32_t>(std::floor(p.x));
    const auto iy = static_cast<std::int32_t>(std::floor(p.y));
    const auto iz = static_cast<std::int32_t>(std::floor(p.z));

    float d1 = 1.0e9f;
    float d2 = 1.0e9f;
    std::uint32_t best_id = 0U;
    Vec3 best_pt{};
    Vec3 second_pt{};

    for (std::int32_t dz = -1; dz <= 1; ++dz) {
        for (std::int32_t dy = -1; dy <= 1; ++dy) {
            for (std::int32_t dx = -1; dx <= 1; ++dx) {
                const std::int32_t cx = ix + dx;
                const std::int32_t cy = iy + dy;
                const std::int32_t cz = iz + dz;
                const Vec3 rnd = hash3f(cx, cy, cz, seed);
                const Vec3 pt{
                    static_cast<float>(cx) + 0.5f + (rnd.x - 0.5f) * jitter,
                    static_cast<float>(cy) + 0.5f + (rnd.y - 0.5f) * jitter,
                    static_cast<float>(cz) + 0.5f + (rnd.z - 0.5f) * jitter,
                };
                const Vec3 diff = pt - p;
                const float dist2 = dot3(diff, diff);
                if (dist2 < d1) {
                    d2 = d1;
                    second_pt = best_pt;
                    d1 = dist2;
                    best_pt = pt;
                    best_id = hash3i(cx, cy, cz, seed ^ 0x517CC1B7U);
                } else if (dist2 < d2) {
                    d2 = dist2;
                    second_pt = pt;
                }
            }
        }
    }

    const Vec3 between = second_pt - best_pt;
    const float gap = std::max(length3(between), 1.0e-6f);
    return {std::sqrt(d1), std::sqrt(d2), best_id, best_pt, hash_unit_dir(best_id),
            normalize3(between), (d2 - d1) / (2.0f * gap)};
}

// 2D hexagonal-biased Voronoi for basalt cooling columns (extruded along local cooling axis)
struct Voronoi2DResult {
    float         f1{0.0f};
    float         f2{0.0f};
    std::uint32_t cell_id{0U};
};

[[nodiscard]] inline Voronoi2DResult voronoi_hex_2d(Vec2 p, float jitter = 0.35f, std::uint32_t seed = 0U) noexcept {
    // Triangular/hex lattice basis: rows offset by 0.5, vertical spacing sqrt(3)/2
    constexpr float kRowH = 0.8660254f;
    const auto iy = static_cast<std::int32_t>(std::floor(p.y / kRowH));
    const auto ix = static_cast<std::int32_t>(std::floor(p.x - ((iy & 1) ? 0.5f : 0.0f)));

    float d1 = 1.0e9f;
    float d2 = 1.0e9f;
    std::uint32_t best_id = 0U;

    for (std::int32_t dy = -1; dy <= 1; ++dy) {
        const std::int32_t cy = iy + dy;
        const float row_off = (cy & 1) ? 0.5f : 0.0f;
        for (std::int32_t dx = -1; dx <= 1; ++dx) {
            const std::int32_t cx = ix + dx;
            const Vec3 rnd = hash3f(cx, cy, 0, seed);
            const float px = static_cast<float>(cx) + row_off + (rnd.x - 0.5f) * jitter;
            const float py = static_cast<float>(cy) * kRowH + (rnd.y - 0.5f) * jitter * kRowH;
            const float ddx = px - p.x;
            const float ddy = py - p.y;
            const float dist2 = ddx * ddx + ddy * ddy;
            if (dist2 < d1) {
                d2 = d1;
                d1 = dist2;
                best_id = hash3i(cx, cy, 0, seed ^ 0x3C6EF372U);
            } else if (dist2 < d2) {
                d2 = dist2;
            }
        }
    }
    return {std::sqrt(d1), std::sqrt(d2), best_id};
}

// Cooling-column cells. The jitter is chosen so most columns have 5, 6 or 7 sides, as measured
// on real basalt; a small jitter leaves nearly every column a regular hexagon.
inline constexpr float kBasaltColumnJitter = 0.80f;

struct ColumnCell {
    Vec2          center{};            // in the same units as the query point
    float         edge_distance{0.0f}; // exact distance to the nearest column wall
    std::uint32_t cell_id{0U};
};

[[nodiscard]] inline ColumnCell voronoi_columns_2d(Vec2 p, float jitter, std::uint32_t seed = 0U) noexcept {
    constexpr float kRowH = 0.8660254f;
    const auto iy = static_cast<std::int32_t>(std::floor(p.y / kRowH + 0.5f));
    const auto ix = static_cast<std::int32_t>(std::floor(p.x + 0.5f));
    std::array<Vec2, 25> pts{};
    std::size_t best = 0U, n = 0U;
    std::int32_t bx = 0, by = 0;
    float d1 = 1.0e9f;
    for (std::int32_t dy = -2; dy <= 2; ++dy) {
        for (std::int32_t dx = -2; dx <= 2; ++dx) {
            const std::int32_t cx = ix + dx, cy = iy + dy;
            const Vec3 r = hash3f(cx, cy, 0, seed);
            const Vec2 c{static_cast<float>(cx) + ((cy & 1) != 0 ? 0.5f : 0.0f) + (r.x - 0.5f) * jitter,
                         static_cast<float>(cy) * kRowH + (r.y - 0.5f) * jitter * kRowH};
            const float d = (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y);
            if (d < d1) { d1 = d; best = n; bx = cx; by = cy; }
            pts[n++] = c;
        }
    }
    const Vec2 c = pts[best];
    float edge = 1.0e9f;
    for (std::size_t i = 0; i < n; ++i) {
        if (i == best) continue;
        const Vec2 q = pts[i];
        const float d = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y);
        const float gap = std::sqrt((q.x - c.x) * (q.x - c.x) + (q.y - c.y) * (q.y - c.y));
        edge = std::min(edge, (d - d1) / (2.0f * std::max(gap, 1.0e-6f)));
    }
    return {c, edge, hash3i(bx, by, 0, seed ^ 0x3C6EF372U)};
}

// Builds a robust orthonormal tangent frame (T, B) around unit normal N
inline void build_tangent_basis(Vec3 n, Vec3 preferred_tangent, Vec3& out_t, Vec3& out_b) noexcept {
    Vec3 proj = preferred_tangent - n * dot3(preferred_tangent, n);
    if (dot3(proj, proj) < 1.0e-5f) {
        const Vec3 fallback = (std::abs(n.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        proj = fallback - n * dot3(fallback, n);
    }
    out_t = normalize3(proj);
    out_b = normalize3(cross3(n, out_t));
}

} // namespace dve::geo
