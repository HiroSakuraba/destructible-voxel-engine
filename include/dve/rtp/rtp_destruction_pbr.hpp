#pragma once
// ============================================================================
// RealTimeParticle (2026) - Track 8: Destruction, Fracture & PBR Material Authoring
// Zero-dependency C++23 header-only module synthesizing:
//   - Provenance-tracked fracture slicing, chord-tolerance polygonization &
//     volume_epsilon guards (botrail/cutrail patterns, Apache-2.0)
//   - Matrix-free PGS contact solver, isotropic 2x2 Coulomb disk trust-region
//     friction, greedy contact graph coloring & island sleeping
//     (skild-ai/steel & skild-ai/newton SolverSteel patterns, Apache-2.0)
//   - Exact 2D convex hull, mitered inward offset validation, ear-clipping cap
//     triangulation & convex prism MJCF XML / OBJ export (younghyopark/mjfit, MIT)
//   - Height-lerp split masks, Scharr 3x3 + RNM + soft-knee slope clamp,
//     8-azimuth HBAO, Kaplanyan/Toksvig roughness AA, 6-layer weathering,
//     fire-coupled charring & ARM/ORM packing (wrong-nebula/hypbr, MIT &
//     alla2001/material-painter clean-room spec)
// ============================================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtp::destruct {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;

enum class FracturePreset : std::uint32_t {
    Concrete = 0,
    Brick    = 1,
    Wood     = 2,
    Basalt   = 3
};

enum class MaterialPreset : std::uint32_t {
    Basalt      = 0,
    Concrete    = 1,
    CharredWood = 2,
    RustedSteel = 3
};

[[nodiscard]] inline const char* fracture_preset_name(FracturePreset p) noexcept {
    switch (p) {
        case FracturePreset::Concrete: return "concrete";
        case FracturePreset::Brick:    return "brick";
        case FracturePreset::Wood:     return "wood";
        case FracturePreset::Basalt:   return "basalt";
    }
    return "concrete";
}

[[nodiscard]] inline const char* material_preset_name(MaterialPreset m) noexcept {
    switch (m) {
        case MaterialPreset::Basalt:      return "basalt";
        case MaterialPreset::Concrete:    return "concrete";
        case MaterialPreset::CharredWood: return "charred_wood";
        case MaterialPreset::RustedSteel: return "rusted_steel";
    }
    return "charred_wood";
}

[[nodiscard]] inline std::optional<FracturePreset> parse_fracture_arg(std::string_view s) noexcept {
    if (s == "concrete") return FracturePreset::Concrete;
    if (s == "brick")    return FracturePreset::Brick;
    if (s == "wood")     return FracturePreset::Wood;
    if (s == "basalt")   return FracturePreset::Basalt;
    return std::nullopt;
}

[[nodiscard]] inline std::optional<MaterialPreset> parse_material_arg(std::string_view s) noexcept {
    if (s == "basalt")       return MaterialPreset::Basalt;
    if (s == "concrete")     return MaterialPreset::Concrete;
    if (s == "charred_wood") return MaterialPreset::CharredWood;
    if (s == "rusted_steel") return MaterialPreset::RustedSteel;
    return std::nullopt;
}

struct Vec2 {
    float x{0.0f}, y{0.0f};
};

struct Vec3 {
    float x{0.0f}, y{0.0f}, z{0.0f};
};

[[nodiscard]] inline Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] inline Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] inline Vec3 operator*(Vec3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] inline float dot3(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] inline Vec3 cross3(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] inline float len3(Vec3 a) noexcept { return std::sqrt(std::max(0.0f, dot3(a, a))); }
[[nodiscard]] inline Vec3 norm3(Vec3 a) noexcept {
    const float l = len3(a);
    return (l > 1e-8f) ? (a * (1.0f / l)) : Vec3{0.0f, 1.0f, 0.0f};
}

// ----------------------------------------------------------------------------
// 1. Cutrail & mjfit geometry primitives: chord-tolerance, 2D convex hull,
//    mitered inward offset validation, ear-clipping cap triangulation
// ----------------------------------------------------------------------------
[[nodiscard]] inline float cutrail_mean_width_radius(float r, std::uint32_t n) noexcept {
    const float nf = static_cast<float>(std::max<std::uint32_t>(n, 6u));
    return r * kPi / (nf * std::sin(kPi / nf));
}

[[nodiscard]] inline std::uint32_t mjfit_circumscribed_sides(float radius, float max_error) noexcept {
    const float r = std::max(radius, 1e-4f);
    const float e = std::max(max_error, 1e-6f);
    const float ratio = std::clamp(r / (r + e), -1.0f, 1.0f);
    const float denom = std::max(std::acos(ratio), 1e-4f);
    const auto n = static_cast<std::uint32_t>(std::ceil(kPi / denom));
    return std::clamp<std::uint32_t>(n, 6u, 128u);
}

[[nodiscard]] inline float cross2(Vec2 o, Vec2 a, Vec2 b) noexcept {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

[[nodiscard]] inline float poly_signed_area_2d(const std::vector<Vec2>& p) noexcept {
    if (p.size() < 3) return 0.0f;
    double sum = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto& a = p[i];
        const auto& b = p[(i + 1) % p.size()];
        sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    return static_cast<float>(0.5 * sum);
}

// Andrew's monotone chain 2D convex hull (CCW)
[[nodiscard]] inline std::vector<Vec2> convex_hull_2d(std::vector<Vec2> pts) {
    if (pts.size() <= 3) return pts;
    std::sort(pts.begin(), pts.end(), [](Vec2 a, Vec2 b) {
        return (a.x < b.x) || (a.x == b.x && a.y < b.y);
    });
    std::vector<Vec2> h;
    h.reserve(pts.size() * 2);
    for (const auto& pt : pts) {
        while (h.size() >= 2 && cross2(h[h.size() - 2], h[h.size() - 1], pt) <= 1e-7f) {
            h.pop_back();
        }
        h.push_back(pt);
    }
    const std::size_t lower = h.size() + 1;
    for (std::size_t i = pts.size(); i-- > 0;) {
        const auto& pt = pts[i];
        while (h.size() >= lower && cross2(h[h.size() - 2], h[h.size() - 1], pt) <= 1e-7f) {
            h.pop_back();
        }
        h.push_back(pt);
    }
    if (!h.empty()) h.pop_back();
    return h;
}

// Mitered inward offset with fold validation (mjfit pattern)
[[nodiscard]] inline bool offset_inward_valid(const std::vector<Vec2>& ccw,
                                              float clearance,
                                              std::vector<Vec2>& out) {
    const std::size_t n = ccw.size();
    if (n < 3 || clearance <= 0.0f) { out = ccw; return n >= 3; }
    out.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 p0 = ccw[(i + n - 1) % n];
        const Vec2 p1 = ccw[i];
        const Vec2 p2 = ccw[(i + 1) % n];
        Vec2 d0{p1.x - p0.x, p1.y - p0.y};
        Vec2 d1{p2.x - p1.x, p2.y - p1.y};
        const float l0 = std::hypot(d0.x, d0.y);
        const float l1 = std::hypot(d1.x, d1.y);
        if (l0 < 1e-6f || l1 < 1e-6f) return false;
        d0.x /= l0; d0.y /= l0;
        d1.x /= l1; d1.y /= l1;
        // Inward normals for CCW polygon: (-dy, dx)
        const Vec2 n0{-d0.y, d0.x};
        const Vec2 n1{-d1.y, d1.x};
        const float det = d0.x * (-d1.y) - d0.y * (-d1.x);
        if (std::fabs(det) < 1e-6f) {
            out[i] = {p1.x + clearance * n0.x, p1.y + clearance * n0.y};
        } else {
            const float rhs_x = clearance * (n1.x - n0.x);
            const float rhs_y = clearance * (n1.y - n0.y);
            const float t = (rhs_x * (-d1.y) - rhs_y * (-d1.x)) / det;
            out[i] = {p1.x + clearance * n0.x + t * d0.x,
                      p1.y + clearance * n0.y + t * d0.y};
        }
    }
    if (poly_signed_area_2d(out) <= 1e-7f) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 e_old{ccw[(i + 1) % n].x - ccw[i].x, ccw[(i + 1) % n].y - ccw[i].y};
        const Vec2 e_new{out[(i + 1) % n].x - out[i].x, out[(i + 1) % n].y - out[i].y};
        if (e_old.x * e_new.x + e_old.y * e_new.y <= 0.0f) return false;
    }
    return true;
}

// Ear-clipping triangulation for simple CCW 2D cap polygons (mjfit pattern)
[[nodiscard]] inline std::vector<std::array<std::uint32_t, 3>> ear_clip_2d(const std::vector<Vec2>& poly) {
    std::vector<std::array<std::uint32_t, 3>> tris;
    const std::size_t n = poly.size();
    if (n < 3) return tris;
    std::vector<std::uint32_t> idx(n);
    for (std::size_t i = 0; i < n; ++i) idx[i] = static_cast<std::uint32_t>(i);

    auto point_in_tri = [](Vec2 p, Vec2 a, Vec2 b, Vec2 c) noexcept -> bool {
        const float c1 = cross2(a, b, p);
        const float c2 = cross2(b, c, p);
        const float c3 = cross2(c, a, p);
        return (c1 >= -1e-7f && c2 >= -1e-7f && c3 >= -1e-7f);
    };

    std::size_t budget = n * n + 20;
    std::size_t cursor = 0;
    while (idx.size() > 3 && budget-- > 0) {
        const std::size_t m = idx.size();
        const std::uint32_t i_prev = idx[(cursor + m - 1) % m];
        const std::uint32_t i_curr = idx[cursor % m];
        const std::uint32_t i_next = idx[(cursor + 1) % m];
        const Vec2 a = poly[i_prev];
        const Vec2 b = poly[i_curr];
        const Vec2 c = poly[i_next];
        if (cross2(a, b, c) > 1e-8f) {
            bool contains_other = false;
            for (std::size_t k = 0; k < m; ++k) {
                const std::uint32_t ik = idx[k];
                if (ik == i_prev || ik == i_curr || ik == i_next) continue;
                if (point_in_tri(poly[ik], a, b, c)) {
                    contains_other = true;
                    break;
                }
            }
            if (!contains_other) {
                tris.push_back({i_prev, i_curr, i_next});
                idx.erase(idx.begin() + static_cast<std::ptrdiff_t>(cursor % m));
                cursor = 0;
                continue;
            }
        }
        cursor = (cursor + 1) % m;
    }
    if (idx.size() == 3) {
        if (std::fabs(cross2(poly[idx[0]], poly[idx[1]], poly[idx[2]])) > 1e-10f) {
            tris.push_back({idx[0], idx[1], idx[2]});
        }
    }
    return tris;
}

// ----------------------------------------------------------------------------
// 2. Voronoi-Clipped Brittle Fracture Shards & Exact Convex Prism Hulls
// ----------------------------------------------------------------------------
struct FractureShard {
    std::uint32_t id{0};
    std::vector<Vec2> base_poly_xz; // local CCW 2D convex footprint
    float half_height{0.18f};
    float volume{0.0f};
    float mass{1.0f};
    float inv_mass{1.0f};
    Vec3 inv_inertia{1.0f, 1.0f, 1.0f};
    float bounding_radius{0.25f};

    // Rigid-body state (world space)
    Vec3 pos{0.0f, 0.5f, 0.0f};
    Vec3 vel{0.0f, 0.0f, 0.0f};
    Vec3 ang_vel{0.0f, 0.0f, 0.0f};
    Vec3 euler{0.0f, 0.0f, 0.0f};

    // Sleeping state (Steel pattern)
    float quiet_time{0.0f};
    bool sleeping{false};
};

// Clip a 2D convex polygon against half-plane dot(p - mid, dir) <= 0
[[nodiscard]] inline std::vector<Vec2> clip_convex_2d(const std::vector<Vec2>& poly,
                                                      Vec2 mid, Vec2 normal_out) {
    if (poly.empty()) return {};
    std::vector<Vec2> out;
    out.reserve(poly.size() + 1);
    auto signed_dist = [&](Vec2 p) noexcept {
        return (p.x - mid.x) * normal_out.x + (p.y - mid.y) * normal_out.y;
    };
    const std::size_t n = poly.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 a = poly[i];
        const Vec2 b = poly[(i + 1) % n];
        const float da = signed_dist(a);
        const float db = signed_dist(b);
        const bool in_a = (da <= 1e-6f);
        const bool in_b = (db <= 1e-6f);
        if (in_a && in_b) {
            out.push_back(b);
        } else if (in_a && !in_b) {
            const float t = da / std::min(da - db, -1e-9f);
            out.push_back({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)});
        } else if (!in_a && in_b) {
            const float t = da / std::max(da - db, 1e-9f);
            out.push_back({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)});
            out.push_back(b);
        }
    }
    return out;
}

// ----------------------------------------------------------------------------
// 3. Matrix-Free PGS + Isotropic 2x2 Coulomb Disk Trust-Region Solver (Steel)
// ----------------------------------------------------------------------------
struct CoulombDiskResult {
    float lt0{0.0f};
    float lt1{0.0f};
    bool sliding{false};
};

// Solves min 0.5 * x^T A x - b^T x  s.t. ||x|| <= rho (Steel friction.py pattern)
[[nodiscard]] inline CoulombDiskResult solve_coulomb_disk_2x2(float a00, float a01, float a11,
                                                              float b0, float b1,
                                                              float rho) noexcept {
    if (rho <= 1e-8f) return {0.0f, 0.0f, true};

    // Orthonormal eigenbasis of symmetric 2x2 SPD matrix A_tt
    const float tr = a00 + a11;
    const float diff = a00 - a11;
    const float disc = std::sqrt(std::max(0.0f, diff * diff + 4.0f * a01 * a01));
    const float lam0 = std::max(0.5f * (tr + disc), 1e-10f);
    const float lam1 = std::max(0.5f * (tr - disc), 1e-10f);

    float e0x = 1.0f, e0y = 0.0f;
    if (std::fabs(a01) > 1e-12f || a00 < a11) {
        const float vx = lam0 - a11;
        const float vy = a01;
        const float vn = std::hypot(vx, vy);
        if (vn > 1e-10f) { e0x = vx / vn; e0y = vy / vn; }
    }
    const float e1x = -e0y;
    const float e1y =  e0x;

    const float u0 = e0x * b0 + e0y * b1;
    const float u1 = e1x * b0 + e1y * b1;

    // Unconstrained (sticking) solution
    const float xs0 = u0 / lam0;
    const float xs1 = u1 / lam1;
    const float norm_s = std::hypot(xs0, xs1);
    if (norm_s <= rho * (1.0f + 2e-7f)) {
        return {e0x * xs0 + e1x * xs1, e0y * xs0 + e1y * xs1, false};
    }

    // Sliding trust-region: find alpha >= 0 s.t. (u0/(lam0+a))^2 + (u1/(lam1+a))^2 = rho^2
    float lo = 0.0f;
    float hi = std::max(0.0f, std::hypot(u0, u1) / rho - lam1) + 1e-4f;
    float alpha = 0.5f * (lo + hi);
    for (int iter = 0; iter < 8; ++iter) {
        const float d0 = lam0 + alpha;
        const float d1 = lam1 + alpha;
        const float p0 = u0 / d0;
        const float p1 = u1 / d1;
        const float f = std::hypot(p0, p1) - rho;
        if (std::fabs(f) < 1e-6f * rho) break;
        if (f > 0.0f) lo = alpha; else hi = alpha;
        const float norm_p = std::max(std::hypot(p0, p1), 1e-12f);
        const float df = -((p0 * p0) / d0 + (p1 * p1) / d1) / norm_p;
        float cand = (std::fabs(df) > 1e-12f) ? (alpha - f / df) : (0.5f * (lo + hi));
        if (!(cand > lo && cand < hi)) cand = 0.5f * (lo + hi);
        alpha = cand;
    }
    const float x0 = u0 / (lam0 + alpha);
    const float x1 = u1 / (lam1 + alpha);
    return {e0x * x0 + e1x * x1, e0y * x0 + e1y * x1, true};
}

struct DebrisContact {
    std::uint32_t body_a{0};
    std::int32_t  body_b{-1}; // -1 = static floor
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float gap{0.0f};
    float lambda_n{0.0f};
    float lambda_t0{0.0f};
    float lambda_t1{0.0f};
    std::uint32_t color{0};
};

// Greedy graph coloring so no two contacts of the same color share a dynamic body
inline std::uint32_t color_contacts_greedy(std::vector<DebrisContact>& contacts,
                                           std::uint32_t num_bodies) {
    std::vector<std::uint64_t> body_color_mask(num_bodies, 0ULL);
    std::uint32_t max_colors = 0;
    for (auto& c : contacts) {
        std::uint64_t used = body_color_mask[c.body_a];
        if (c.body_b >= 0) used |= body_color_mask[static_cast<std::size_t>(c.body_b)];
        std::uint32_t col = 0;
        while (col < 63u && ((used >> col) & 1ULL) != 0ULL) ++col;
        c.color = col;
        body_color_mask[c.body_a] |= (1ULL << col);
        if (c.body_b >= 0) body_color_mask[static_cast<std::size_t>(c.body_b)] |= (1ULL << col);
        max_colors = std::max(max_colors, col + 1u);
    }
    return max_colors;
}

// ----------------------------------------------------------------------------
// 4. Procedural PBR Material Authoring + Fire-Coupled Charring (hypbr + material-painter)
// ----------------------------------------------------------------------------
[[nodiscard]] inline float hash21(float x, float y) noexcept {
    float h = std::sin(x * 127.1f + y * 311.7f) * 43758.5453123f;
    return h - std::floor(h);
}

[[nodiscard]] inline float value_noise_2d(float x, float y) noexcept {
    const float ix = std::floor(x);
    const float iy = std::floor(y);
    const float fx = x - ix;
    const float fy = y - iy;
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float a = hash21(ix, iy);
    const float b = hash21(ix + 1.0f, iy);
    const float c = hash21(ix, iy + 1.0f);
    const float d = hash21(ix + 1.0f, iy + 1.0f);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}

[[nodiscard]] inline float fbm2d(float x, float y, int octaves = 5) noexcept {
    float sum = 0.0f, amp = 0.5f, freq = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * value_noise_2d(x * freq, y * freq);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.03f;
    }
    return sum / std::max(norm, 1e-6f);
}

[[nodiscard]] inline float worley2d(float x, float y) noexcept {
    const float ix = std::floor(x);
    const float iy = std::floor(y);
    float min_d2 = 4.0f;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const float cx = ix + static_cast<float>(dx);
            const float cy = iy + static_cast<float>(dy);
            const float px = cx + hash21(cx, cy);
            const float py = cy + hash21(cx + 19.3f, cy + 7.1f);
            const float ddx = px - x;
            const float ddy = py - y;
            min_d2 = std::min(min_d2, ddx * ddx + ddy * ddy);
        }
    }
    return std::clamp(std::sqrt(min_d2), 0.0f, 1.0f);
}

[[nodiscard]] inline float smoothstep(float e0, float e1, float x) noexcept {
    const float t = std::clamp((x - e0) / std::max(e1 - e0, 1e-6f), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Hill & Barre-Brisebois Reoriented Normal Mapping (hypbr)
[[nodiscard]] inline Vec3 blend_rnm(Vec3 nb, Vec3 nd, float detail_weight = 0.55f) noexcept {
    Vec3 d{nd.x * detail_weight, nd.y * detail_weight, std::max(nd.z, 0.1f)};
    d = norm3(d);
    const Vec3 t{nb.x, nb.y, nb.z + 1.0f};
    const Vec3 u{-d.x, -d.y, std::max(d.z, 0.1f)};
    const float k = dot3(t, u) / std::max(t.z, 1e-5f);
    return norm3({t.x * k - u.x, t.y * k - u.y, t.z * k - u.z});
}

struct DestructionPbrConfig {
    FracturePreset fracture{FracturePreset::Concrete};
    MaterialPreset material{MaterialPreset::CharredWood};
    std::uint32_t  shard_count{20};
    float          slab_width_m{2.4f};
    float          slab_depth_m{2.4f};
    float          slab_thickness_m{0.36f};
    float          blast_impulse_ns{18.0f};
    float          char_temp_k{1250.0f};
    std::uint32_t  pbr_res{128};
    std::uint32_t  pgs_iterations{10};
    float          sim_dt{1.0f / 60.0f};
    std::uint32_t  sim_steps{48};
    bool           export_enabled{true};
};

struct DestructionPbrMetrics {
    std::uint32_t shard_count{0};
    std::uint32_t total_triangles{0};
    std::uint32_t cap_triangles{0};
    std::uint32_t hull_prisms{0};
    std::uint32_t active_contacts{0};
    std::uint32_t contact_colors{0};
    std::uint32_t sleeping_shards{0};
    float         total_shard_volume_m3{0.0f};
    float         peak_debris_speed_ms{0.0f};
    float         mean_ao{0.0f};
    float         mean_roughness{0.0f};
    float         mean_char_fraction{0.0f};
    float         mean_ember_glow{0.0f};
    std::uint32_t pbr_res{128};
    std::uint32_t nan_count{0};
};

struct DestructionPbrState {
    DestructionPbrConfig cfg{};
    DestructionPbrMetrics metrics{};
    std::vector<FractureShard> shards;
    std::vector<DebrisContact> contacts;
    std::vector<Vec3> pbr_albedo;
    std::vector<Vec3> pbr_normal;
    std::vector<Vec3> pbr_arm;    // R=AO, G=Roughness, B=Metallic
    std::vector<float> pbr_height;
    std::vector<float> pbr_char;
    std::vector<float> pbr_ember;
};

struct MaterialParams {
    float density_kg_m3;
    float friction_mu;
    float restitution;
    float shatter_bias;
};

[[nodiscard]] inline MaterialParams fracture_material_params(FracturePreset p) noexcept {
    switch (p) {
        case FracturePreset::Concrete: return {2400.0f, 0.65f, 0.22f, 1.00f};
        case FracturePreset::Brick:    return {1900.0f, 0.70f, 0.18f, 1.15f};
        case FracturePreset::Wood:     return {680.0f,  0.52f, 0.30f, 0.78f};
        case FracturePreset::Basalt:   return {2950.0f, 0.74f, 0.26f, 1.25f};
    }
    return {2400.0f, 0.65f, 0.22f, 1.00f};
}

// Generate Voronoi-clipped convex fracture shards + exact convex prism hulls
inline void generate_fracture_shards(DestructionPbrState& st, float fluid_vorticity) {
    const auto& cfg = st.cfg;
    const auto mp = fracture_material_params(cfg.fracture);
    const float hw = 0.5f * cfg.slab_width_m;
    const float hd = 0.5f * cfg.slab_depth_m;
    const float hh = 0.5f * cfg.slab_thickness_m;

    // Deterministic radial + jittered Voronoi seed points in XZ
    const std::uint32_t n_seeds = std::clamp<std::uint32_t>(cfg.shard_count, 6u, 48u);
    std::vector<Vec2> seeds;
    seeds.reserve(n_seeds);
    for (std::uint32_t i = 0; i < n_seeds; ++i) {
        const float fi = static_cast<float>(i);
        const float angle = fi * 2.39996323f; // golden angle
        const float r = std::sqrt((fi + 0.5f) / static_cast<float>(n_seeds));
        const float jx = (hash21(fi * 3.1f, 1.7f) - 0.5f) * 0.18f;
        const float jy = (hash21(fi * 5.7f, 2.9f) - 0.5f) * 0.18f;
        const float sx = std::clamp(std::cos(angle) * r * hw * 0.92f + jx, -hw * 0.95f, hw * 0.95f);
        const float sz = std::clamp(std::sin(angle) * r * hd * 0.92f + jy, -hd * 0.95f, hd * 0.95f);
        seeds.push_back({sx, sz});
    }

    const std::vector<Vec2> slab_box = {{-hw, -hd}, {hw, -hd}, {hw, hd}, {-hw, hd}};
    st.shards.clear();
    st.shards.reserve(n_seeds);

    std::uint32_t total_tris = 0;
    std::uint32_t cap_tris = 0;
    float total_vol = 0.0f;

    for (std::uint32_t i = 0; i < n_seeds; ++i) {
        std::vector<Vec2> cell = slab_box;
        for (std::uint32_t j = 0; j < n_seeds; ++j) {
            if (i == j) continue;
            const Vec2 mid{0.5f * (seeds[i].x + seeds[j].x), 0.5f * (seeds[i].y + seeds[j].y)};
            Vec2 dir{seeds[j].x - seeds[i].x, seeds[j].y - seeds[i].y};
            const float dl = std::hypot(dir.x, dir.y);
            if (dl < 1e-6f) continue;
            dir.x /= dl; dir.y /= dl;
            cell = clip_convex_2d(cell, mid, dir);
            if (cell.size() < 3) break;
        }
        cell = convex_hull_2d(cell);
        const float area = poly_signed_area_2d(cell);
        // cutrail volume_epsilon guard
        if (cell.size() < 3 || area * (2.0f * hh) < 1e-9f) continue;

        // Apply slight mitered clearance offset (mjfit) so shards separate cleanly
        std::vector<Vec2> inset;
        if (offset_inward_valid(cell, 0.004f, inset)) {
            cell = std::move(inset);
        }

        Vec2 centroid{0.0f, 0.0f};
        for (const auto& p : cell) { centroid.x += p.x; centroid.y += p.y; }
        centroid.x /= static_cast<float>(cell.size());
        centroid.y /= static_cast<float>(cell.size());

        FractureShard sh{};
        sh.id = static_cast<std::uint32_t>(st.shards.size());
        sh.half_height = hh;
        sh.base_poly_xz.reserve(cell.size());
        float max_r2 = 0.0f;
        for (const auto& p : cell) {
            Vec2 lp{p.x - centroid.x, p.y - centroid.y};
            max_r2 = std::max(max_r2, lp.x * lp.x + lp.y * lp.y);
            sh.base_poly_xz.push_back(lp);
        }
        sh.bounding_radius = std::sqrt(max_r2 + hh * hh);
        sh.volume = poly_signed_area_2d(sh.base_poly_xz) * (2.0f * hh);
        sh.mass = std::max(0.25f, sh.volume * mp.density_kg_m3);
        sh.inv_mass = 1.0f / sh.mass;
        const float i_approx = std::max(1e-3f, 0.4f * sh.mass * sh.bounding_radius * sh.bounding_radius);
        sh.inv_inertia = {1.0f / i_approx, 1.0f / i_approx, 1.0f / i_approx};

        // Initial elevated slab position + radial blast & vortex impulse
        sh.pos = {centroid.x, hh + 0.65f, centroid.y};
        const float dist = std::max(0.18f, std::hypot(centroid.x, centroid.y));
        const Vec3 radial = norm3({centroid.x, 0.55f, centroid.y});
        const Vec3 swirl{-centroid.y / dist, 0.0f, centroid.x / dist};
        const float blast_v = (cfg.blast_impulse_ns * mp.shatter_bias) / (sh.mass * (0.6f + dist));
        const float clamped_v = std::clamp(blast_v, 0.8f, 22.0f);
        const float swirl_v = std::clamp(fluid_vorticity * 0.04f, 0.0f, 6.0f);
        sh.vel = radial * clamped_v + swirl * swirl_v;
        sh.ang_vel = {
            (hash21(static_cast<float>(sh.id), 4.1f) - 0.5f) * 6.0f,
            (hash21(static_cast<float>(sh.id), 8.3f) - 0.5f) * 8.0f,
            (hash21(static_cast<float>(sh.id), 12.7f) - 0.5f) * 6.0f
        };

        const auto cap = ear_clip_2d(sh.base_poly_xz);
        const auto cap_count = static_cast<std::uint32_t>(cap.size()) * 2u; // top + bottom caps
        const auto side_count = static_cast<std::uint32_t>(sh.base_poly_xz.size()) * 2u;
        cap_tris += cap_count;
        total_tris += cap_count + side_count;
        total_vol += sh.volume;

        st.shards.push_back(std::move(sh));
    }

    st.metrics.shard_count = static_cast<std::uint32_t>(st.shards.size());
    st.metrics.hull_prisms = st.metrics.shard_count;
    st.metrics.cap_triangles = cap_tris;
    st.metrics.total_triangles = total_tris;
    st.metrics.total_shard_volume_m3 = total_vol;
}

// Step matrix-free PGS debris dynamics with Steel 2x2 Coulomb disk + graph coloring + sleeping
inline void step_debris_pgs(DestructionPbrState& st) {
    const auto& cfg = st.cfg;
    const auto mp = fracture_material_params(cfg.fracture);
    const float h = std::max(cfg.sim_dt, 1e-4f);
    const float baumgarte = 0.2f;
    const float speculative_scale = 1.0f;
    const float restitution_thresh = 0.5f;
    const float sleep_lin = 0.05f;
    const float sleep_ang = 0.15f;
    const float sleep_time_req = 0.5f;
    const float cfm = 1e-6f;

    float peak_speed = 0.0f;

    for (std::uint32_t step = 0; step < cfg.sim_steps; ++step) {
        // 1. Gravity + mild air drag on awake bodies
        for (auto& b : st.shards) {
            if (b.sleeping) continue;
            b.vel.y -= 9.81f * h;
            b.vel = b.vel * 0.996f;
            b.ang_vel = b.ang_vel * 0.992f;
        }

        // 2. Contact generation (ground plane y=0 + shard-shard speculative sphere contacts)
        st.contacts.clear();
        const auto nb = static_cast<std::uint32_t>(st.shards.size());
        for (std::uint32_t i = 0; i < nb; ++i) {
            const float gap_floor = st.shards[i].pos.y - st.shards[i].half_height;
            if (gap_floor < 0.08f) {
                DebrisContact c{};
                c.body_a = i;
                c.body_b = -1;
                c.normal = {0.0f, 1.0f, 0.0f};
                c.gap = gap_floor;
                st.contacts.push_back(c);
            }
            for (std::uint32_t j = i + 1; j < nb; ++j) {
                const Vec3 d = st.shards[j].pos - st.shards[i].pos;
                const float dist = len3(d);
                const float r_sum = 0.72f * (st.shards[i].bounding_radius + st.shards[j].bounding_radius);
                const float gap = dist - r_sum;
                if (gap < 0.04f) {
                    DebrisContact c{};
                    c.body_a = i;
                    c.body_b = static_cast<std::int32_t>(j);
                    c.normal = (dist > 1e-5f) ? (d * (1.0f / dist)) : Vec3{1.0f, 0.0f, 0.0f};
                    c.gap = gap;
                    st.contacts.push_back(c);
                    // Wake sleeping neighbor on impact
                    if (!st.shards[i].sleeping) st.shards[j].sleeping = false;
                    if (!st.shards[j].sleeping) st.shards[i].sleeping = false;
                }
            }
        }

        // 3. Greedy graph coloring (Steel solve_mode="colored")
        const std::uint32_t step_colors = color_contacts_greedy(st.contacts, nb);
        st.metrics.contact_colors = std::max(st.metrics.contact_colors, step_colors);
        st.metrics.active_contacts = std::max(st.metrics.active_contacts, static_cast<std::uint32_t>(st.contacts.size()));

        // 4. Matrix-free PGS sweeps per color
        for (std::uint32_t iter = 0; iter < cfg.pgs_iterations; ++iter) {
            for (std::uint32_t col = 0; col < step_colors; ++col) {
                for (auto& c : st.contacts) {
                    if (c.color != col) continue;
                    auto& a = st.shards[c.body_a];
                    const bool has_b = (c.body_b >= 0);
                    const float inv_m_sum = a.inv_mass + (has_b ? st.shards[static_cast<std::size_t>(c.body_b)].inv_mass : 0.0f);
                    if (inv_m_sum <= 1e-9f) continue;

                    const Vec3 vb = has_b ? st.shards[static_cast<std::size_t>(c.body_b)].vel : Vec3{0.0f, 0.0f, 0.0f};
                    const Vec3 vrel = has_b ? (vb - a.vel) : a.vel;
                    const float vn = dot3(vrel, c.normal);

                    // Baumgarte + speculative gap + restitution threshold
                    float bias = 0.0f;
                    if (c.gap < 0.0f) {
                        bias = (baumgarte / h) * c.gap;
                        if (vn < -restitution_thresh) {
                            bias += mp.restitution * vn;
                        }
                    } else {
                        bias = (speculative_scale / h) * c.gap;
                    }

                    const float d_n = inv_m_sum + cfm;
                    const float delta_n = -(vn + bias) / d_n;
                    const float new_ln = std::max(0.0f, c.lambda_n + delta_n);
                    const float dln = new_ln - c.lambda_n;
                    c.lambda_n = new_ln;

                    if (has_b) {
                        auto& b = st.shards[static_cast<std::size_t>(c.body_b)];
                        a.vel = a.vel - c.normal * (a.inv_mass * dln);
                        b.vel = b.vel + c.normal * (b.inv_mass * dln);
                    } else {
                        a.vel = a.vel + c.normal * (a.inv_mass * dln);
                    }

                    // Deterministic orthonormal tangent basis (Steel friction.py)
                    Vec3 t0 = cross3(c.normal, Vec3{1.0f, 0.0f, 0.0f});
                    if (dot3(t0, t0) < 1e-12f) t0 = cross3(c.normal, Vec3{0.0f, 1.0f, 0.0f});
                    t0 = norm3(t0);
                    const Vec3 t1 = norm3(cross3(c.normal, t0));

                    const Vec3 vrel_t = has_b ? (st.shards[static_cast<std::size_t>(c.body_b)].vel - a.vel) : a.vel;
                    const float vt0 = dot3(vrel_t, t0);
                    const float vt1 = dot3(vrel_t, t1);
                    const float a_tt = inv_m_sum + cfm;
                    const float rhs0 = a_tt * c.lambda_t0 - vt0;
                    const float rhs1 = a_tt * c.lambda_t1 - vt1;

                    const auto fric = solve_coulomb_disk_2x2(a_tt, 0.0f, a_tt, rhs0, rhs1, mp.friction_mu * c.lambda_n);
                    const float dlt0 = fric.lt0 - c.lambda_t0;
                    const float dlt1 = fric.lt1 - c.lambda_t1;
                    c.lambda_t0 = fric.lt0;
                    c.lambda_t1 = fric.lt1;

                    const Vec3 imp_t = t0 * dlt0 + t1 * dlt1;
                    if (has_b) {
                        auto& b = st.shards[static_cast<std::size_t>(c.body_b)];
                        a.vel = a.vel - imp_t * a.inv_mass;
                        b.vel = b.vel + imp_t * b.inv_mass;
                    } else {
                        a.vel = a.vel + imp_t * a.inv_mass;
                    }
                }
            }
        }

        // 5. Symplectic Euler integration + island sleeping
        for (auto& b : st.shards) {
            if (b.sleeping) continue;
            b.pos = b.pos + b.vel * h;
            b.euler = b.euler + b.ang_vel * h;
            if (b.pos.y < b.half_height) {
                b.pos.y = b.half_height;
                if (b.vel.y < 0.0f) b.vel.y = 0.0f;
            }
            const float lin_spd = len3(b.vel);
            const float ang_spd = len3(b.ang_vel);
            peak_speed = std::max(peak_speed, lin_spd);
            if (lin_spd < sleep_lin && ang_spd < sleep_ang && b.pos.y <= b.half_height + 0.01f) {
                b.quiet_time += h;
                if (b.quiet_time >= sleep_time_req) {
                    b.sleeping = true;
                    b.vel = {0.0f, 0.0f, 0.0f};
                    b.ang_vel = {0.0f, 0.0f, 0.0f};
                }
            } else {
                b.quiet_time = 0.0f;
            }
        }
    }

    std::uint32_t sleep_cnt = 0;
    for (const auto& b : st.shards) {
        if (b.sleeping) ++sleep_cnt;
    }
    st.metrics.sleeping_shards = sleep_cnt;
    st.metrics.peak_debris_speed_ms = peak_speed;
}

// Synthesize procedural PBR material maps (hypbr + material-painter clean-room + fire charring)
inline void synthesize_pbr_maps(DestructionPbrState& st) {
    const std::uint32_t W = std::clamp<std::uint32_t>(st.cfg.pbr_res, 32u, 256u);
    const std::uint32_t H = W;
    const std::size_t N = static_cast<std::size_t>(W) * H;
    st.metrics.pbr_res = W;

    st.pbr_height.assign(N, 0.0f);
    st.pbr_albedo.assign(N, {0.5f, 0.5f, 0.5f});
    st.pbr_normal.assign(N, {0.0f, 0.0f, 1.0f});
    st.pbr_arm.assign(N, {1.0f, 0.5f, 0.0f});
    st.pbr_char.assign(N, 0.0f);
    st.pbr_ember.assign(N, 0.0f);

    std::vector<float> h_a(N), h_b(N), blend_m(N), moss_w(N), damp_w(N);
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(W);
            const float v = static_cast<float>(y) / static_cast<float>(H);
            const std::size_t idx = static_cast<std::size_t>(y) * W + x;

            float base_h = fbm2d(u * 6.0f, v * 6.0f, 5);
            float det_h  = fbm2d(u * 18.0f + 11.3f, v * 18.0f + 4.7f, 4);
            if (st.cfg.material == MaterialPreset::CharredWood) {
                base_h = 0.65f * fbm2d(u * 3.5f, v * 20.0f, 4) + 0.35f * (1.0f - worley2d(u * 10.0f, v * 10.0f));
            } else if (st.cfg.material == MaterialPreset::Basalt) {
                base_h = 0.55f * (1.0f - worley2d(u * 7.0f, v * 7.0f)) + 0.45f * base_h;
            }
            h_a[idx] = std::clamp(base_h, 0.0f, 1.0f);
            h_b[idx] = std::clamp(det_h, 0.0f, 1.0f);
            blend_m[idx] = smoothstep(0.32f, 0.68f, fbm2d(u * 4.0f + 3.1f, v * 4.0f + 9.2f, 3));
            moss_w[idx]  = worley2d(u * 12.0f + 2.0f, v * 12.0f + 5.0f);
            damp_w[idx]  = smoothstep(0.45f, 0.85f, fbm2d(u * 3.0f + 7.4f, v * 3.0f + 1.9f, 3));

            // hypbr height composite: max((1-m)*h_a, m*(h_b + 0.14))
            const float m = blend_m[idx];
            st.pbr_height[idx] = std::clamp(std::max((1.0f - m) * h_a[idx], m * (h_b[idx] + 0.14f)), 0.0f, 1.0f);
        }
    }

    auto sample_h = [&](int x, int y) noexcept -> float {
        const int wx = (x % static_cast<int>(W) + static_cast<int>(W)) % static_cast<int>(W);
        const int wy = (y % static_cast<int>(H) + static_cast<int>(H)) % static_cast<int>(H);
        return st.pbr_height[static_cast<std::size_t>(wy) * W + static_cast<std::size_t>(wx)];
    };

    // Scharr 3x3 normal + soft-knee slope clamp (58 deg) + RNM micro-detail
    const float max_slope = std::tan(58.0f * kPi / 180.0f);
    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const int ix = static_cast<int>(x);
            const int iy = static_cast<int>(y);
            const float gx = (-3.0f * sample_h(ix - 1, iy - 1) + 3.0f * sample_h(ix + 1, iy - 1)
                            - 10.0f * sample_h(ix - 1, iy)     + 10.0f * sample_h(ix + 1, iy)
                            -  3.0f * sample_h(ix - 1, iy + 1) + 3.0f * sample_h(ix + 1, iy + 1)) / 32.0f;
            const float gy = (-3.0f * sample_h(ix - 1, iy - 1) - 10.0f * sample_h(ix, iy - 1) - 3.0f * sample_h(ix + 1, iy - 1)
                            +  3.0f * sample_h(ix - 1, iy + 1) + 10.0f * sample_h(ix, iy + 1) + 3.0f * sample_h(ix + 1, iy + 1)) / 32.0f;

            float sx = -gx * 4.0f;
            float sy =  gy * 4.0f; // OpenGL +Y up
            const float mag = std::hypot(sx, sy);
            if (mag > 1e-6f) {
                const float ratio = mag / max_slope;
                const float scale = std::pow(1.0f + ratio * ratio * ratio * ratio, -0.25f);
                sx *= scale;
                sy *= scale;
            }
            const Vec3 nb = norm3({sx, sy, 1.0f});
            // Fine detail normal blended via Hill & Barre-Brisebois RNM
            const float dfx = (sample_h(ix + 1, iy) - sample_h(ix - 1, iy)) * 2.4f;
            const float dfy = (sample_h(ix, iy + 1) - sample_h(ix, iy - 1)) * 2.4f;
            const Vec3 nd = norm3({-dfx, dfy, 1.0f});
            st.pbr_normal[static_cast<std::size_t>(y) * W + x] = blend_rnm(nb, nd, 0.55f);
        }
    }

    // 8-azimuth HBAO, multiscale curvature, Kaplanyan/Toksvig roughness AA,
    // 6-layer weathering, and fire-coupled charring
    const float char_drive = smoothstep(520.0f, 1100.0f, st.cfg.char_temp_k);
    const float ember_drive = smoothstep(850.0f, 1450.0f, st.cfg.char_temp_k);
    double sum_ao = 0.0, sum_rough = 0.0, sum_char = 0.0, sum_ember = 0.0;
    std::uint32_t nan_cnt = 0;

    for (std::uint32_t y = 0; y < H; ++y) {
        for (std::uint32_t x = 0; x < W; ++x) {
            const int ix = static_cast<int>(x);
            const int iy = static_cast<int>(y);
            const std::size_t idx = static_cast<std::size_t>(y) * W + x;
            const float h0 = st.pbr_height[idx];

            // 8-azimuth horizon AO (hypbr)
            float occ = 0.0f;
            for (int a = 0; a < 8; ++a) {
                const float ang = static_cast<float>(a) * (kTwoPi / 8.0f);
                const float dx = std::cos(ang);
                const float dy = std::sin(ang);
                float max_sin_h = 0.0f;
                for (int r = 1; r <= 4; ++r) {
                    const float rf = static_cast<float>(r);
                    const float hs = sample_h(ix + static_cast<int>(std::lround(dx * rf)),
                                              iy + static_cast<int>(std::lround(dy * rf)));
                    const float dh = (hs - h0) * 3.5f;
                    const float dist = rf * 0.25f;
                    const float sin_h = dh / std::sqrt(dh * dh + dist * dist + 1e-6f);
                    max_sin_h = std::max(max_sin_h, sin_h);
                }
                occ += std::clamp(max_sin_h, 0.0f, 1.0f);
            }
            float ao = std::clamp(1.0f - 0.72f * (occ / 8.0f), 0.16f, 1.0f);

            // Split masks (surf_mask width 0.22, met_mask width 0.14) + seam contact AO
            const float m_raw = blend_m[idx];
            const float surf_mask = smoothstep(0.5f - 0.11f, 0.5f + 0.11f, m_raw);
            const float met_mask  = smoothstep(0.5f - 0.07f, 0.5f + 0.07f, m_raw);
            const float seam_sh = 4.0f * surf_mask * (1.0f - surf_mask);
            ao *= std::clamp(1.0f - 0.38f * seam_sh, 0.55f, 1.0f);
            ao = std::clamp(ao, 0.16f, 1.0f);

            // Multiscale curvature: clamp(0.5 + 0.46 * tanh(div * gain), 0, 1)
            const float lap = (sample_h(ix - 1, iy) + sample_h(ix + 1, iy)
                             + sample_h(ix, iy - 1) + sample_h(ix, iy + 1) - 4.0f * h0);
            const float curv = std::clamp(0.5f + 0.46f * std::tanh(-lap * 6.0f), 0.0f, 1.0f);

            // Base material preset parameters (hypbr physical bounds)
            Vec3 alb_a{0.34f, 0.33f, 0.31f};
            Vec3 alb_b{0.22f, 0.21f, 0.20f};
            float rough_a = 0.72f, rough_b = 0.84f;
            float met_a = 0.0f, met_b = 0.0f;
            float porosity = 0.45f;

            switch (st.cfg.material) {
                case MaterialPreset::Basalt:
                    alb_a = {0.14f, 0.145f, 0.155f}; alb_b = {0.09f, 0.095f, 0.10f};
                    rough_a = 0.68f; rough_b = 0.86f; porosity = 0.30f;
                    break;
                case MaterialPreset::Concrete:
                    alb_a = {0.46f, 0.45f, 0.42f}; alb_b = {0.32f, 0.31f, 0.29f};
                    rough_a = 0.78f; rough_b = 0.90f; porosity = 0.65f;
                    break;
                case MaterialPreset::CharredWood:
                    alb_a = {0.26f, 0.17f, 0.10f}; alb_b = {0.11f, 0.08f, 0.06f};
                    rough_a = 0.74f; rough_b = 0.92f; porosity = 0.72f;
                    break;
                case MaterialPreset::RustedSteel:
                    alb_a = {0.62f, 0.63f, 0.66f}; alb_b = {0.31f, 0.13f, 0.06f};
                    rough_a = 0.28f; rough_b = 0.82f; met_a = 1.0f; met_b = 0.0f; porosity = 0.25f;
                    break;
            }

            Vec3 alb{
                alb_a.x * (1.0f - surf_mask) + alb_b.x * surf_mask,
                alb_a.y * (1.0f - surf_mask) + alb_b.y * surf_mask,
                alb_a.z * (1.0f - surf_mask) + alb_b.z * surf_mask
            };
            float rough = rough_a * (1.0f - surf_mask) + rough_b * surf_mask;
            float metal = met_a * (1.0f - met_mask) + met_b * met_mask;

            // Weathering: edge wear + crevice grime + Worley moss + capillary moisture darkening
            const float edge_wear = smoothstep(0.62f, 0.88f, curv);
            const float grime     = smoothstep(0.38f, 0.12f, curv) * (1.0f - ao);
            const float moss      = smoothstep(0.65f, 0.90f, 1.0f - moss_w[idx]) * (1.0f - char_drive) * 0.25f;
            alb.x = alb.x * (1.0f - 0.35f * grime) + 0.08f * edge_wear;
            alb.y = alb.y * (1.0f - 0.35f * grime) + 0.08f * edge_wear + 0.12f * moss;
            alb.z = alb.z * (1.0f - 0.35f * grime) + 0.08f * edge_wear;
            const float damp = damp_w[idx] * (1.0f - char_drive);
            const float damp_exp = 1.0f + 0.22f * porosity * damp;
            alb.x = std::pow(std::max(alb.x, 1e-4f), damp_exp);
            alb.y = std::pow(std::max(alb.y, 1e-4f), damp_exp);
            alb.z = std::pow(std::max(alb.z, 1e-4f), damp_exp);

            // Fire-coupled charring & ember glow layer
            const float char_frac = std::clamp(char_drive * (0.55f + 0.45f * (1.0f - h0) + 0.25f * edge_wear), 0.0f, 1.0f);
            const float ember = std::clamp(ember_drive * smoothstep(0.55f, 0.92f, 1.0f - h0) * char_frac, 0.0f, 1.0f);
            alb.x = alb.x * (1.0f - char_frac) + 0.025f * char_frac;
            alb.y = alb.y * (1.0f - char_frac) + 0.022f * char_frac;
            alb.z = alb.z * (1.0f - char_frac) + 0.020f * char_frac;
            rough = rough * (1.0f - char_frac) + 0.94f * char_frac;
            metal *= (1.0f - 0.85f * char_frac);

            // Kaplanyan/Toksvig specular AA roughness boost from local normal variance
            const Vec3 n0 = st.pbr_normal[idx];
            const Vec3 n1 = st.pbr_normal[static_cast<std::size_t>(y) * W + ((x + 1u) % W)];
            const Vec3 n2 = st.pbr_normal[static_cast<std::size_t>((y + 1u) % H) * W + x];
            const Vec3 navg = (n0 + n1 + n2) * (1.0f / 3.0f);
            const float var = std::max(0.0f, 1.0f - dot3(navg, navg));
            rough = std::sqrt(std::min(1.0f, rough * rough + std::min(0.18f, var * 0.45f)));

            // Physical PBR bounds (hypbr)
            const float max_alb = (metal > 0.5f) ? 0.95f : 0.855f;
            alb.x = std::clamp(alb.x, 0.015f, max_alb);
            alb.y = std::clamp(alb.y, 0.015f, max_alb);
            alb.z = std::clamp(alb.z, 0.015f, max_alb);
            rough = std::clamp(rough, 0.06f, 0.98f);
            metal = std::clamp(metal, 0.0f, 1.0f);

            st.pbr_albedo[idx] = alb;
            st.pbr_arm[idx] = {ao, rough, metal};
            st.pbr_char[idx] = char_frac;
            st.pbr_ember[idx] = ember;

            if (!std::isfinite(alb.x) || !std::isfinite(rough) || !std::isfinite(ao) || !std::isfinite(n0.z)) {
                ++nan_cnt;
            }
            sum_ao += ao;
            sum_rough += rough;
            sum_char += char_frac;
            sum_ember += ember;
        }
    }

    st.metrics.mean_ao = static_cast<float>(sum_ao / static_cast<double>(N));
    st.metrics.mean_roughness = static_cast<float>(sum_rough / static_cast<double>(N));
    st.metrics.mean_char_fraction = static_cast<float>(sum_char / static_cast<double>(N));
    st.metrics.mean_ember_glow = static_cast<float>(sum_ember / static_cast<double>(N));
    st.metrics.nan_count = nan_cnt;
}

inline void run_destruction_pbr_pipeline(DestructionPbrState& st, float fluid_vorticity) {
    generate_fracture_shards(st, fluid_vorticity);
    step_debris_pgs(st);
    synthesize_pbr_maps(st);
}

// ----------------------------------------------------------------------------
// 5. Exporters: .obj fractured shards, MJCF .xml collision hulls,
//    24-bit .tga (Albedo/Normal/ARM), Radiance .hdr height, manifest .json
// ----------------------------------------------------------------------------
inline void write_tga_rgb(const std::filesystem::path& path,
                          std::uint32_t w, std::uint32_t h,
                          const std::vector<Vec3>& rgb,
                          bool remap_normal = false) {
    std::ofstream f(path, std::ios::binary);
    std::array<std::uint8_t, 18> hdr{};
    hdr[2] = 2; // uncompressed true-color
    hdr[12] = static_cast<std::uint8_t>(w & 0xFFu);
    hdr[13] = static_cast<std::uint8_t>((w >> 8) & 0xFFu);
    hdr[14] = static_cast<std::uint8_t>(h & 0xFFu);
    hdr[15] = static_cast<std::uint8_t>((h >> 8) & 0xFFu);
    hdr[16] = 24;
    hdr[17] = 0x20; // top-left origin
    f.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));

    std::vector<std::uint8_t> buf(static_cast<std::size_t>(w) * h * 3u);
    for (std::size_t i = 0; i < rgb.size(); ++i) {
        const float r = remap_normal ? (0.5f * rgb[i].x + 0.5f) : rgb[i].x;
        const float g = remap_normal ? (0.5f * rgb[i].y + 0.5f) : rgb[i].y;
        const float b = remap_normal ? (0.5f * rgb[i].z + 0.5f) : rgb[i].z;
        buf[i * 3u + 0u] = static_cast<std::uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f);
        buf[i * 3u + 1u] = static_cast<std::uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f);
        buf[i * 3u + 2u] = static_cast<std::uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
}

inline void write_hdr_height_char(const std::filesystem::path& path,
                                  std::uint32_t w, std::uint32_t h,
                                  const std::vector<float>& height,
                                  const std::vector<float>& char_f,
                                  const std::vector<float>& ember_f) {
    std::ofstream f(path, std::ios::binary);
    f << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << h << " +X " << w << "\n";
    for (std::size_t i = 0; i < height.size(); ++i) {
        const float r = std::max(0.0f, height[i]);
        const float g = std::max(0.0f, char_f[i]);
        const float b = std::max(0.0f, ember_f[i]);
        const float v = std::max({r, g, b});
        std::array<std::uint8_t, 4> rgbe{0, 0, 0, 0};
        if (v >= 1e-32f) {
            int e = 0;
            const float m = std::frexp(v, &e) * 256.0f / v;
            rgbe[0] = static_cast<std::uint8_t>(std::clamp(r * m, 0.0f, 255.0f));
            rgbe[1] = static_cast<std::uint8_t>(std::clamp(g * m, 0.0f, 255.0f));
            rgbe[2] = static_cast<std::uint8_t>(std::clamp(b * m, 0.0f, 255.0f));
            rgbe[3] = static_cast<std::uint8_t>(std::clamp(e + 128, 0, 255));
        }
        f.write(reinterpret_cast<const char*>(rgbe.data()), 4);
    }
}

inline void export_destruction_pbr_bundle(const std::filesystem::path& out_dir,
                                          const DestructionPbrState& st,
                                          std::vector<std::string>& files_written) {
    std::filesystem::create_directories(out_dir);

    // 1. Watertight fractured shards .obj with provenance groups (cutrail + mjfit)
    const auto obj_path = out_dir / "rtp_fractured_shards.obj";
    {
        std::ofstream of(obj_path);
        of << "# RealTimeParticle (2026) Track 8 Fractured Shards ("
           << fracture_preset_name(st.cfg.fracture) << ")\n"
           << std::fixed << std::setprecision(5);
        std::uint32_t v_base = 1;
        for (const auto& sh : st.shards) {
            const std::size_t m = sh.base_poly_xz.size();
            of << "o shard_" << sh.id << "\n";
            for (std::size_t k = 0; k < m; ++k) {
                of << "v " << (sh.pos.x + sh.base_poly_xz[k].x) << ' '
                   << (sh.pos.y - sh.half_height) << ' '
                   << (sh.pos.z + sh.base_poly_xz[k].y) << '\n';
            }
            for (std::size_t k = 0; k < m; ++k) {
                of << "v " << (sh.pos.x + sh.base_poly_xz[k].x) << ' '
                   << (sh.pos.y + sh.half_height) << ' '
                   << (sh.pos.z + sh.base_poly_xz[k].y) << '\n';
            }
            const auto cap = ear_clip_2d(sh.base_poly_xz);
            of << "g shard_" << sh.id << "_OuterShell\n";
            for (const auto& t : cap) {
                of << "f " << (v_base + t[0]) << ' ' << (v_base + t[2]) << ' ' << (v_base + t[1]) << '\n';
                of << "f " << (v_base + static_cast<std::uint32_t>(m) + t[0]) << ' '
                   << (v_base + static_cast<std::uint32_t>(m) + t[1]) << ' '
                   << (v_base + static_cast<std::uint32_t>(m) + t[2]) << '\n';
            }
            of << "g shard_" << sh.id << "_FractureCap\n";
            for (std::size_t k = 0; k < m; ++k) {
                const auto k1 = static_cast<std::uint32_t>((k + 1) % m);
                const auto b0 = v_base + static_cast<std::uint32_t>(k);
                const auto b1 = v_base + k1;
                const auto t0 = b0 + static_cast<std::uint32_t>(m);
                const auto t1 = b1 + static_cast<std::uint32_t>(m);
                of << "f " << b0 << ' ' << b1 << ' ' << t1 << '\n';
                of << "f " << b0 << ' ' << t1 << ' ' << t0 << '\n';
            }
            v_base += static_cast<std::uint32_t>(m * 2u);
        }
    }
    files_written.push_back(obj_path.filename().string());

    // 2. MuJoCo MJCF convex prism collision hulls (mjfit pattern)
    const auto xml_path = out_dir / "rtp_collision_hulls.xml";
    {
        std::ofstream xf(xml_path);
        xf << "<mujoco model=\"rtp_fracture_" << fracture_preset_name(st.cfg.fracture) << "\">\n"
           << "  <option timestep=\"0.001\" solver=\"PGS\" iterations=\"" << st.cfg.pgs_iterations << "\"/>\n"
           << "  <default><geom solref=\"0.002 1.0\" solimp=\"0.99 0.999 0.001 0.5 2.0\" friction=\"0.65 0.01 0.001\"/></default>\n"
           << "  <asset>\n" << std::fixed << std::setprecision(4);
        for (const auto& sh : st.shards) {
            xf << "    <mesh name=\"hull_" << sh.id << "\" vertex=\"";
            for (const auto& p : sh.base_poly_xz) {
                xf << p.x << ' ' << -sh.half_height << ' ' << p.y << ' '
                   << p.x << ' ' <<  sh.half_height << ' ' << p.y << ' ';
            }
            xf << "\"/>\n";
        }
        xf << "  </asset>\n  <worldbody>\n";
        for (const auto& sh : st.shards) {
            xf << "    <body name=\"shard_" << sh.id << "\" pos=\""
               << sh.pos.x << ' ' << sh.pos.y << ' ' << sh.pos.z << "\">\n"
               << "      <freejoint/>\n"
               << "      <geom type=\"mesh\" mesh=\"hull_" << sh.id << "\" mass=\"" << sh.mass << "\"/>\n"
               << "    </body>\n";
        }
        xf << "  </worldbody>\n</mujoco>\n";
    }
    files_written.push_back(xml_path.filename().string());

    // 3. PBR texture maps: Albedo, Normal (OpenGL +Y), ARM (R=AO, G=Roughness, B=Metallic), Height/Char/Ember HDR
    const auto alb_path = out_dir / "rtp_pbr_albedo.tga";
    const auto nrm_path = out_dir / "rtp_pbr_normal.tga";
    const auto arm_path = out_dir / "rtp_pbr_arm.tga";
    const auto hdr_path = out_dir / "rtp_pbr_height.hdr";
    write_tga_rgb(alb_path, st.metrics.pbr_res, st.metrics.pbr_res, st.pbr_albedo, false);
    write_tga_rgb(nrm_path, st.metrics.pbr_res, st.metrics.pbr_res, st.pbr_normal, true);
    write_tga_rgb(arm_path, st.metrics.pbr_res, st.metrics.pbr_res, st.pbr_arm, false);
    write_hdr_height_char(hdr_path, st.metrics.pbr_res, st.metrics.pbr_res, st.pbr_height, st.pbr_char, st.pbr_ember);
    files_written.push_back(alb_path.filename().string());
    files_written.push_back(nrm_path.filename().string());
    files_written.push_back(arm_path.filename().string());
    files_written.push_back(hdr_path.filename().string());

    // 4. JSON manifest
    const auto js_path = out_dir / "rtp_destruction_pbr_manifest.json";
    {
        std::ofstream jf(js_path);
        jf << std::fixed << std::setprecision(5)
           << "{\n"
           << "  \"track\": 8,\n"
           << "  \"fracture_preset\": \"" << fracture_preset_name(st.cfg.fracture) << "\",\n"
           << "  \"material_preset\": \"" << material_preset_name(st.cfg.material) << "\",\n"
           << "  \"shard_count\": " << st.metrics.shard_count << ",\n"
           << "  \"hull_prisms\": " << st.metrics.hull_prisms << ",\n"
           << "  \"total_triangles\": " << st.metrics.total_triangles << ",\n"
           << "  \"cap_triangles\": " << st.metrics.cap_triangles << ",\n"
           << "  \"total_shard_volume_m3\": " << st.metrics.total_shard_volume_m3 << ",\n"
           << "  \"blast_impulse_ns\": " << st.cfg.blast_impulse_ns << ",\n"
           << "  \"peak_debris_speed_ms\": " << st.metrics.peak_debris_speed_ms << ",\n"
           << "  \"active_contacts\": " << st.metrics.active_contacts << ",\n"
           << "  \"contact_colors\": " << st.metrics.contact_colors << ",\n"
           << "  \"sleeping_shards\": " << st.metrics.sleeping_shards << ",\n"
           << "  \"pbr_resolution\": " << st.metrics.pbr_res << ",\n"
           << "  \"pbr_arm_layout\": \"R=AO, G=Roughness, B=Metallic\",\n"
           << "  \"mean_ao\": " << st.metrics.mean_ao << ",\n"
           << "  \"mean_roughness\": " << st.metrics.mean_roughness << ",\n"
           << "  \"mean_char_fraction\": " << st.metrics.mean_char_fraction << ",\n"
           << "  \"mean_ember_glow\": " << st.metrics.mean_ember_glow << ",\n"
           << "  \"nan_count\": " << st.metrics.nan_count << "\n"
           << "}\n";
    }
    files_written.push_back(js_path.filename().string());
}

} // namespace rtp::destruct
