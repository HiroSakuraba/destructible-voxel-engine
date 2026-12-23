#pragma once
// RealTimeParticle (2026) — Real-Time Vertex Block Descent (VBD) Cloth Simulation,
// Analytical SDF-DCD Contact + Coulomb Friction, Fluid-Wind Aerodynamic Coupling
// & Multi-Engine Cloth Export (.obj + .mdd vertex cache + Blender 5.x script)
//
// Grounded in:
//   - Chen et al., Vertex Block Descent (SIGGRAPH 2024) & openfashion-labs/ac9_cloth_sim
//   - Giles & Andrews, SDF-DCD (Pacific Graphics 2026) & savant117/sdf-dcd-demo
//   - Nuuuuk/nedo-houdini unified pin/stitch/spring constraint architecture
// Zero external dependencies (pure C++23).

#include "rtp_vfx_tools.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtp::cloth {

struct Vec3 {
    float x{0.0f}, y{0.0f}, z{0.0f};
};

[[nodiscard]] inline Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] inline Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] inline Vec3 operator*(Vec3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] inline Vec3 operator*(float s, Vec3 a) noexcept { return a * s; }
[[nodiscard]] inline float dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] inline Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] inline float length_sq(Vec3 a) noexcept { return dot(a, a); }
[[nodiscard]] inline float length(Vec3 a) noexcept { return std::sqrt(std::max(length_sq(a), 0.0f)); }

// Row-major symmetric 3x3 matrix for VBD per-vertex Hessian assembly
struct Mat3 {
    float m[3][3]{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};

    static Mat3 identity(float s = 1.0f) noexcept {
        Mat3 r{};
        r.m[0][0] = s; r.m[1][1] = s; r.m[2][2] = s;
        return r;
    }
    void add_diag(float s) noexcept { m[0][0] += s; m[1][1] += s; m[2][2] += s; }
    void add_outer(Vec3 a, Vec3 b, float s) noexcept {
        m[0][0] += s * a.x * b.x; m[0][1] += s * a.x * b.y; m[0][2] += s * a.x * b.z;
        m[1][0] += s * a.y * b.x; m[1][1] += s * a.y * b.y; m[1][2] += s * a.y * b.z;
        m[2][0] += s * a.z * b.x; m[2][1] += s * a.z * b.y; m[2][2] += s * a.z * b.z;
    }
    void add_mat(const Mat3& o) noexcept {
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) m[r][c] += o.m[r][c];
    }
};

// Analytical 3x3 cofactor solve H * dx = f with |det(H)| > det_eps guard (VBD / ac9_cloth_sim)
[[nodiscard]] inline Vec3 solve_3x3_safe(const Mat3& H, Vec3 f, float det_eps = 1e-8f) noexcept {
    const float c00 =  (H.m[1][1] * H.m[2][2] - H.m[1][2] * H.m[2][1]);
    const float c01 = -(H.m[1][0] * H.m[2][2] - H.m[1][2] * H.m[2][0]);
    const float c02 =  (H.m[1][0] * H.m[2][1] - H.m[1][1] * H.m[2][0]);
    const float det = H.m[0][0] * c00 + H.m[0][1] * c01 + H.m[0][2] * c02;
    if (std::abs(det) <= det_eps) return {0.0f, 0.0f, 0.0f};

    const float c10 = -(H.m[0][1] * H.m[2][2] - H.m[0][2] * H.m[2][1]);
    const float c11 =  (H.m[0][0] * H.m[2][2] - H.m[0][2] * H.m[2][0]);
    const float c12 = -(H.m[0][0] * H.m[2][1] - H.m[0][1] * H.m[2][0]);
    const float c20 =  (H.m[0][1] * H.m[1][2] - H.m[0][2] * H.m[1][1]);
    const float c21 = -(H.m[0][0] * H.m[1][2] - H.m[0][2] * H.m[1][0]);
    const float c22 =  (H.m[0][0] * H.m[1][1] - H.m[0][1] * H.m[1][0]);
    const float inv = 1.0f / det;
    return {
        (c00 * f.x + c10 * f.y + c20 * f.z) * inv,
        (c01 * f.x + c11 * f.y + c21 * f.z) * inv,
        (c02 * f.x + c12 * f.y + c22 * f.z) * inv,
    };
}

// Branchless orthonormal tangent basis from savant117/sdf-dcd-demo (maths.h)
inline void compute_tangents(Vec3 n, Vec3& t1, Vec3& t2) noexcept {
    Vec3 raw = (std::abs(n.x) > 0.57735f) ? Vec3{n.y, -n.x, 0.0f} : Vec3{0.0f, n.z, -n.y};
    const float inv = 1.0f / std::max(length(raw), 1e-8f);
    t1 = raw * inv;
    t2 = cross(n, t1);
}

enum class ClothPresetKind : std::uint8_t {
    BannerFlag      = 0, // Vertical flag pinned along left mast
    CapeDrape       = 1, // Cape pinned across upper shoulders
    CurtainSheet    = 2, // Hanging curtain pinned along top rail
    ParachuteCanopy = 3, // Dome canopy pinned at 4 corners
    SewnTunic       = 4, // Front + back 2D panels joined by zero-rest-length sewing stitches
};

[[nodiscard]] constexpr const char* cloth_preset_label(ClothPresetKind k) noexcept {
    switch (k) {
        case ClothPresetKind::BannerFlag:      return "Banner / Flag (Mast Pin)";
        case ClothPresetKind::CapeDrape:       return "Hero Cape (Shoulder Pins)";
        case ClothPresetKind::CurtainSheet:    return "Hanging Curtain (Top Rail)";
        case ClothPresetKind::ParachuteCanopy: return "Parachute Canopy (4-Corner)";
        case ClothPresetKind::SewnTunic:       return "Sewn 2-Panel Tunic (Stitches)";
    }
    return "Banner / Flag (Mast Pin)";
}

[[nodiscard]] inline std::optional<ClothPresetKind> parse_cloth_preset_arg(std::string_view s) noexcept {
    if (s == "banner" || s == "flag") return ClothPresetKind::BannerFlag;
    if (s == "cape")                  return ClothPresetKind::CapeDrape;
    if (s == "curtain" || s == "sheet") return ClothPresetKind::CurtainSheet;
    if (s == "parachute" || s == "canopy") return ClothPresetKind::ParachuteCanopy;
    if (s == "tunic" || s == "sewn")  return ClothPresetKind::SewnTunic;
    return std::nullopt;
}

enum class FabricPresetKind : std::uint8_t {
    Chiffon      = 0, // 50 g/m^2, ultra-light, billowy
    CottonJersey = 1, // 180 g/m^2, soft drape
    BannerCanvas = 2, // 320 g/m^2, balanced wind flag
    Denim        = 3, // 420 g/m^2, stiff weave
    Leather      = 4, // 706 g/m^2, heavy, high bend stiffness
};

[[nodiscard]] constexpr const char* fabric_preset_label(FabricPresetKind f) noexcept {
    switch (f) {
        case FabricPresetKind::Chiffon:      return "Chiffon (50 g/m2)";
        case FabricPresetKind::CottonJersey: return "Cotton Jersey (180 g/m2)";
        case FabricPresetKind::BannerCanvas: return "Banner Canvas (320 g/m2)";
        case FabricPresetKind::Denim:        return "Heavy Denim (420 g/m2)";
        case FabricPresetKind::Leather:      return "Leather (706 g/m2)";
    }
    return "Banner Canvas (320 g/m2)";
}

[[nodiscard]] inline std::optional<FabricPresetKind> parse_fabric_arg(std::string_view s) noexcept {
    if (s == "chiffon" || s == "silk") return FabricPresetKind::Chiffon;
    if (s == "cotton" || s == "jersey") return FabricPresetKind::CottonJersey;
    if (s == "canvas" || s == "banner") return FabricPresetKind::BannerCanvas;
    if (s == "denim")                   return FabricPresetKind::Denim;
    if (s == "leather")                 return FabricPresetKind::Leather;
    return std::nullopt;
}

struct FabricMaterial {
    float area_density_kg_m2{0.32f};
    float stretch_k{800.0f};   // Structural edge stiffness (N/m)
    float shear_k{220.0f};     // Diagonal shear stiffness (N/m)
    float bend_k{18.0f};       // 2-ring bending stiffness (N/m)
    float stitch_k{1200.0f};   // Zero-rest-length sewing stitch stiffness (N/m)
    float damping{0.02f};      // Rayleigh/spring damping
    float drag_cd{1.25f};      // Aerodynamic normal drag coefficient
    float lift_cl{0.35f};      // Aerodynamic thin-airfoil lift coefficient
    float friction_mu{0.45f};  // Coulomb friction against SDF colliders
};

[[nodiscard]] inline FabricMaterial get_fabric_material(FabricPresetKind f) noexcept {
    switch (f) {
        case FabricPresetKind::Chiffon:
            return {0.05f, 240.0f,  60.0f,   2.5f, 600.0f, 0.015f, 1.50f, 0.45f, 0.30f};
        case FabricPresetKind::CottonJersey:
            return {0.18f, 520.0f, 140.0f,   8.0f, 900.0f, 0.020f, 1.30f, 0.35f, 0.45f};
        case FabricPresetKind::BannerCanvas:
            return {0.32f, 850.0f, 260.0f,  20.0f, 1200.0f, 0.025f, 1.25f, 0.35f, 0.45f};
        case FabricPresetKind::Denim:
            return {0.42f, 1600.0f, 480.0f, 55.0f, 1800.0f, 0.030f, 1.15f, 0.25f, 0.55f};
        case FabricPresetKind::Leather:
            return {0.71f, 3200.0f, 950.0f, 140.0f, 2600.0f, 0.045f, 1.05f, 0.15f, 0.65f};
    }
    return {};
}

// Analytical SDF + exact gradient in world coordinates matching rtp::tools::eval_collider_sdf()
struct SdfSample {
    float phi{1e6f};
    Vec3  normal{0.0f, 1.0f, 0.0f};
};

[[nodiscard]] inline SdfSample eval_collider_sdf_world(
    Vec3 p, Vec3 dom_size, const rtp::tools::StudioToolsState& tools) noexcept
{
    if (tools.collider_shape == rtp::tools::ColliderShape::None) return {};
    const float sx = std::max(dom_size.x, 1e-4f);
    const float sy = std::max(dom_size.y, 1e-4f);
    const float sz = std::max(dom_size.z, 1e-4f);
    const float nx = p.x / sx + 0.5f;
    const float ny = p.y / sy + 0.5f;
    const float nz = p.z / sz + 0.5f;
    const float scale = (sx + sy + sz) / 3.0f;

    const float dx = nx - tools.collider_pos[0];
    const float dy = ny - tools.collider_pos[1];
    const float dz = nz - tools.collider_pos[2];

    switch (tools.collider_shape) {
        case rtp::tools::ColliderShape::Sphere: {
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float inv = (d > 1e-6f) ? (1.0f / d) : 0.0f;
            return {(d - tools.collider_radius) * scale,
                    (d > 1e-6f) ? Vec3{dx * inv, dy * inv, dz * inv} : Vec3{0.0f, 1.0f, 0.0f}};
        }
        case rtp::tools::ColliderShape::Torus: {
            const float rxz = std::sqrt(dx * dx + dz * dz);
            const float qx = rxz - tools.collider_radius;
            const float d  = std::sqrt(qx * qx + dy * dy);
            const float tube = tools.collider_radius * 0.38f;
            const float inv_d = (d > 1e-6f) ? (1.0f / d) : 0.0f;
            const float inv_r = (rxz > 1e-6f) ? (1.0f / rxz) : 0.0f;
            Vec3 g{qx * dx * inv_r * inv_d, dy * inv_d, qx * dz * inv_r * inv_d};
            const float gl = length(g);
            return {(d - tube) * scale, gl > 1e-6f ? g * (1.0f / gl) : Vec3{0.0f, 1.0f, 0.0f}};
        }
        case rtp::tools::ColliderShape::GroundFloor: {
            const float fy = std::clamp(tools.collider_pos[1] * 0.4f, 0.05f, 0.45f);
            return {(ny - fy) * sy, {0.0f, 1.0f, 0.0f}};
        }
        case rtp::tools::ColliderShape::Pillar: {
            const float d = std::sqrt(dx * dx + dz * dz);
            const float inv = (d > 1e-6f) ? (1.0f / d) : 0.0f;
            return {(d - tools.collider_radius * 0.75f) * scale,
                    (d > 1e-6f) ? Vec3{dx * inv, 0.0f, dz * inv} : Vec3{1.0f, 0.0f, 0.0f}};
        }
        case rtp::tools::ColliderShape::None:
            break;
    }
    return {};
}

struct SpringConstraint {
    std::uint32_t a{0}, b{0};
    float         rest_len{0.0f}; // 0.0f for sewing stitches
    float         stiffness{800.0f};
    float         damping{0.02f};
};

struct SoftPinConstraint {
    std::uint32_t vertex{0};
    Vec3          target{};
    float         stiffness{2500.0f};
};

struct ClothSimConfig {
    ClothPresetKind  preset{ClothPresetKind::BannerFlag};
    FabricPresetKind fabric{FabricPresetKind::BannerCanvas};
    std::uint32_t    substeps{4};
    std::uint32_t    iterations{6};
    float            wind_coupling{1.0f};
    float            contact_stiffness{1500.0f};
    float            contact_margin{0.025f};
    float            gravity_y{-9.81f};
    std::uint32_t    grid_nx{16};
    std::uint32_t    grid_ny{12};
};

struct ClothStats {
    std::uint32_t vertex_count{0};
    std::uint32_t triangle_count{0};
    std::uint32_t spring_count{0};
    std::uint32_t stitch_count{0};
    std::uint32_t color_count{0};
    std::uint32_t active_contacts{0};
    float         max_stitch_gap{0.0f};
    float         max_vertex_speed{0.0f};
};

class VbdClothSolver {
public:
    void build(const ClothSimConfig& cfg, Vec3 dom_size) {
        cfg_ = cfg;
        mat_ = get_fabric_material(cfg.fabric);
        dom_size_ = dom_size;
        pos_.clear(); prev_pos_.clear(); vel_.clear(); inv_mass_.clear();
        uvs_.clear(); tris_.clear(); springs_.clear(); soft_pins_.clear();
        frames_history_.clear();

        const std::uint32_t nx = std::clamp(cfg.grid_nx, 4u, 64u);
        const std::uint32_t ny = std::clamp(cfg.grid_ny, 4u, 64u);
        const float w = std::min(dom_size.x, dom_size.y) * 0.42f;
        const float h = w * (static_cast<float>(ny) / static_cast<float>(nx));

        auto add_panel = [&](float z_offset, bool pin_left, bool pin_top, bool pin_shoulders, bool pin_corners) -> std::uint32_t {
            const auto base = static_cast<std::uint32_t>(pos_.size());
            const float cell_area = (w / static_cast<float>(nx - 1)) * (h / static_cast<float>(ny - 1));
            const float vmass = std::max(mat_.area_density_kg_m2 * cell_area, 1e-4f);

            for (std::uint32_t iy = 0; iy < ny; ++iy) {
                const float v = static_cast<float>(iy) / static_cast<float>(ny - 1);
                for (std::uint32_t ix = 0; ix < nx; ++ix) {
                    const float u = static_cast<float>(ix) / static_cast<float>(nx - 1);
                    Vec3 p{(u - 0.5f) * w, (0.5f - v) * h + dom_size.y * 0.08f, z_offset};
                    if (cfg.preset == ClothPresetKind::ParachuteCanopy) {
                        const float r2 = (u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f);
                        p = {(u - 0.5f) * w, dom_size.y * 0.18f - r2 * h * 0.6f, (v - 0.5f) * h};
                    }
                    pos_.push_back(p);
                    prev_pos_.push_back(p);
                    vel_.push_back({0.0f, 0.0f, 0.0f});
                    uvs_.push_back({u, 1.0f - v});

                    bool pinned = false;
                    if (pin_left && ix == 0) pinned = true;
                    if (pin_top && iy == 0 && (ix % 3 == 0 || ix == nx - 1)) pinned = true;
                    if (pin_shoulders && iy == 0 && (ix <= nx / 5 || ix >= nx - 1 - nx / 5)) pinned = true;
                    if (pin_corners && (ix == 0 || ix == nx - 1) && (iy == 0 || iy == ny - 1)) pinned = true;
                    inv_mass_.push_back(pinned ? 0.0f : (1.0f / vmass));
                }
            }

            auto idx = [&](std::uint32_t x, std::uint32_t y) { return base + y * nx + x; };
            for (std::uint32_t iy = 0; iy + 1 < ny; ++iy) {
                for (std::uint32_t ix = 0; ix + 1 < nx; ++ix) {
                    const auto v00 = idx(ix, iy), v10 = idx(ix + 1, iy);
                    const auto v01 = idx(ix, iy + 1), v11 = idx(ix + 1, iy + 1);
                    tris_.push_back({v00, v10, v11});
                    tris_.push_back({v00, v11, v01});
                }
            }

            auto add_sp = [&](std::uint32_t a, std::uint32_t b, float k) {
                springs_.push_back({a, b, length(pos_[a] - pos_[b]), k, mat_.damping});
            };
            for (std::uint32_t iy = 0; iy < ny; ++iy) {
                for (std::uint32_t ix = 0; ix < nx; ++ix) {
                    if (ix + 1 < nx) add_sp(idx(ix, iy), idx(ix + 1, iy), mat_.stretch_k);
                    if (iy + 1 < ny) add_sp(idx(ix, iy), idx(ix, iy + 1), mat_.stretch_k);
                    if (ix + 1 < nx && iy + 1 < ny) {
                        add_sp(idx(ix, iy), idx(ix + 1, iy + 1), mat_.shear_k);
                        add_sp(idx(ix + 1, iy), idx(ix, iy + 1), mat_.shear_k);
                    }
                    if (ix + 2 < nx) add_sp(idx(ix, iy), idx(ix + 2, iy), mat_.bend_k);
                    if (iy + 2 < ny) add_sp(idx(ix, iy), idx(ix, iy + 2), mat_.bend_k);
                }
            }
            return base;
        };

        stitch_count_ = 0;
        switch (cfg.preset) {
            case ClothPresetKind::BannerFlag:
                (void)add_panel(0.0f, true, false, false, false);
                break;
            case ClothPresetKind::CapeDrape:
                (void)add_panel(0.0f, false, false, true, false);
                break;
            case ClothPresetKind::CurtainSheet:
                (void)add_panel(0.0f, false, true, false, false);
                break;
            case ClothPresetKind::ParachuteCanopy:
                (void)add_panel(0.0f, false, false, false, true);
                break;
            case ClothPresetKind::SewnTunic: {
                const float sep = w * 0.14f;
                const auto front = add_panel(+sep, false, false, true, false);
                const auto back  = add_panel(-sep, false, false, true, false);
                // Side sewing seams (zero-rest-length stitches matching ac9_cloth_sim)
                for (std::uint32_t iy = ny / 3; iy < ny; ++iy) {
                    springs_.push_back({front + iy * nx, back + iy * nx, 0.0f, mat_.stitch_k, mat_.damping * 2.0f});
                    springs_.push_back({front + iy * nx + (nx - 1), back + iy * nx + (nx - 1), 0.0f, mat_.stitch_k, mat_.damping * 2.0f});
                    stitch_count_ += 2;
                }
                break;
            }
        }

        build_csr_and_coloring();
        record_frame();
    }

    template <typename SampleVelFn>
    void step(float dt_frame, const rtp::tools::StudioToolsState& tools, SampleVelFn&& sample_vel_norm) {
        if (pos_.empty()) return;
        const std::uint32_t substeps = std::clamp(cfg_.substeps, 1u, 12u);
        const std::uint32_t iters    = std::clamp(cfg_.iterations, 1u, 16u);
        const float h = dt_frame / static_cast<float>(substeps);
        const float inv_h = 1.0f / std::max(h, 1e-5f);
        const float inv_h2 = inv_h * inv_h;
        const std::size_t V = pos_.size();

        std::vector<Vec3> aero_force(V, {0.0f, 0.0f, 0.0f});
        std::vector<Vec3> inertia_y(V, {0.0f, 0.0f, 0.0f});

        last_contacts_ = 0;
        for (std::uint32_t s = 0; s < substeps; ++s) {
            std::fill(aero_force.begin(), aero_force.end(), Vec3{0.0f, 0.0f, 0.0f});

            // 1. Per-triangle anisotropic aerodynamic drag + lift sampled from RTP's 3D fluid velocity field
            const float aero_scale = std::clamp(cfg_.wind_coupling, 0.0f, 3.0f);
            if (aero_scale > 1e-4f && tools.force_mode != rtp::tools::ForceMode::Volume) {
                constexpr float kRhoAir = 1.225f;
                for (const auto& tri : tris_) {
                    const Vec3& pa = pos_[tri[0]];
                    const Vec3& pb = pos_[tri[1]];
                    const Vec3& pc = pos_[tri[2]];
                    const Vec3 e1 = pb - pa, e2 = pc - pa;
                    const Vec3 n_raw = cross(e1, e2);
                    const float twice_a = length(n_raw);
                    if (twice_a < 1e-7f) continue;
                    const float area = 0.5f * twice_a;
                    const Vec3 n = n_raw * (1.0f / twice_a);
                    const Vec3 ctr = (pa + pb + pc) * (1.0f / 3.0f);
                    const Vec3 v_tri = (vel_[tri[0]] + vel_[tri[1]] + vel_[tri[2]]) * (1.0f / 3.0f);

                    const float nx = std::clamp(ctr.x / std::max(dom_size_.x, 1e-4f) + 0.5f, 0.0f, 1.0f);
                    const float ny = std::clamp(ctr.y / std::max(dom_size_.y, 1e-4f) + 0.5f, 0.0f, 1.0f);
                    const float nz = std::clamp(ctr.z / std::max(dom_size_.z, 1e-4f) + 0.5f, 0.0f, 1.0f);
                    const auto uf_arr = sample_vel_norm(nx, ny, nz);
                    const Vec3 u_f{uf_arr[0] * aero_scale, uf_arr[1] * aero_scale, uf_arr[2] * aero_scale};

                    const Vec3 v_rel = u_f - v_tri;
                    const float spd = length(v_rel);
                    if (spd < 1e-5f) continue;
                    const float vn = dot(v_rel, n);
                    const Vec3 vt = v_rel - n * vn;
                    // Exponential pull cap prevents explosion blasts from blowing up light fabrics
                    const float pull = 1.0f - std::exp(-mat_.drag_cd * std::min(spd, 25.0f) * h);
                    const Vec3 f_drag = (n * vn + vt * 0.08f) * (0.5f * kRhoAir * area * mat_.drag_cd * std::min(spd, 25.0f));
                    const Vec3 f_lift = (n * vn - v_rel) * (0.5f * kRhoAir * area * mat_.lift_cl * std::abs(vn));
                    const Vec3 f_tot  = (f_drag + f_lift) * std::clamp(pull / std::max(h * 12.0f, 0.25f), 0.1f, 1.0f);
                    const Vec3 f_vtx  = f_tot * (1.0f / 3.0f);
                    aero_force[tri[0]] = aero_force[tri[0]] + f_vtx;
                    aero_force[tri[1]] = aero_force[tri[1]] + f_vtx;
                    aero_force[tri[2]] = aero_force[tri[2]] + f_vtx;
                }
            }

            // 2. Predict inertia target y = x^t + h*v^t + h^2*a_ext; warm-start init_xv = x^t + h*v^t
            for (std::size_t i = 0; i < V; ++i) {
                prev_pos_[i] = pos_[i];
                if (inv_mass_[i] <= 0.0f) {
                    inertia_y[i] = pos_[i];
                    continue;
                }
                const Vec3 a_ext{
                    aero_force[i].x * inv_mass_[i],
                    cfg_.gravity_y + aero_force[i].y * inv_mass_[i],
                    aero_force[i].z * inv_mass_[i],
                };
                inertia_y[i] = pos_[i] + vel_[i] * h + a_ext * (h * h);
                pos_[i] = pos_[i] + vel_[i] * h; // init_xv warm-start (ac9_cloth_sim)
            }

            // 3. Graph-colored Vertex Block Descent iterations (lock-free parallel Gauss-Seidel)
            std::uint32_t step_contacts = 0;
            const float eps_u = 1e-3f * h; // IPC stick-slip transition threshold
            for (std::uint32_t it = 0; it < iters; ++it) {
                for (std::size_t c = 0; c + 1 < color_offsets_.size(); ++c) {
                    const std::uint32_t beg = color_offsets_[c];
                    const std::uint32_t end = color_offsets_[c + 1];
                    for (std::uint32_t ci = beg; ci < end; ++ci) {
                        const std::uint32_t v = color_vertices_[ci];
                        if (inv_mass_[v] <= 0.0f) continue;

                        const float m_i = 1.0f / inv_mass_[v];
                        const float m_h2 = m_i * inv_h2;
                        Vec3 f = (inertia_y[v] - pos_[v]) * m_h2;
                        Mat3 H = Mat3::identity(m_h2);

                        // Incident structural, shear, bending & sewing-stitch springs
                        for (std::uint32_t ai = spring_adj_offsets_[v]; ai < spring_adj_offsets_[v + 1]; ++ai) {
                            const std::uint32_t packed = spring_adj_data_[ai];
                            const auto& sp = springs_[packed >> 1];
                            const std::uint32_t other = (packed & 1u) ? sp.a : sp.b;
                            const Vec3 diff = pos_[v] - pos_[other];
                            const float len = std::max(length(diff), 1e-8f);
                            const Vec3 dir = diff * (1.0f / len);

                            if (sp.rest_len <= 1e-6f) {
                                // Zero-rest-length sewing stitch: f = -k * diff, H = k*I + (kd/h)*d*d^T
                                f = f - diff * sp.stiffness;
                                H.add_diag(sp.stiffness);
                            } else {
                                const float stretch = sp.rest_len - len;
                                f = f + dir * (sp.stiffness * stretch);
                                // PSD-clamped spring Hessian
                                const float ratio = std::min(sp.rest_len / len, 1.0f);
                                H.add_diag(sp.stiffness * (1.0f - ratio));
                                H.add_outer(dir, dir, sp.stiffness * ratio);
                            }
                            if (sp.damping > 0.0f) {
                                const Vec3 rel_dx = (pos_[v] - prev_pos_[v]) - (pos_[other] - prev_pos_[other]);
                                const float dl = dot(rel_dx, dir);
                                const float kd_h = sp.damping * sp.stiffness * inv_h;
                                f = f - dir * (kd_h * dl);
                                H.add_outer(dir, dir, kd_h);
                            }
                        }

                        // Soft pin constraints (nedo-houdini / ac9_cloth_sim)
                        for (const auto& pin : soft_pins_) {
                            if (pin.vertex == v) {
                                f = f - (pos_[v] - pin.target) * pin.stiffness;
                                H.add_diag(pin.stiffness);
                            }
                        }

                        // Analytical SDF-DCD unilateral contact + IPC Coulomb friction
                        const SdfSample sdf = eval_collider_sdf_world(pos_[v], dom_size_, tools);
                        const float gap = sdf.phi - cfg_.contact_margin;
                        if (gap < 0.0f) {
                            if (it == 0) ++step_contacts;
                            const float kn = cfg_.contact_stiffness;
                            const float fn_mag = -kn * gap;
                            f = f + sdf.normal * fn_mag;
                            H.add_outer(sdf.normal, sdf.normal, kn);

                            // Tangent basis & symmetric PSD Coulomb stick-slip friction
                            Vec3 t1{}, t2{};
                            compute_tangents(sdf.normal, t1, t2);
                            const Vec3 disp = pos_[v] - prev_pos_[v];
                            const float u1 = dot(disp, t1), u2 = dot(disp, t2);
                            const float unorm = std::sqrt(u1 * u1 + u2 * u2);
                            if (unorm > 1e-8f && mat_.friction_mu > 0.0f) {
                                const float phi_f = (unorm <= eps_u)
                                    ? ((2.0f - unorm / eps_u) / eps_u)
                                    : (1.0f / unorm);
                                const float coeff = mat_.friction_mu * fn_mag * phi_f;
                                const Vec3 ut_world = t1 * u1 + t2 * u2;
                                f = f - ut_world * coeff;
                                H.add_outer(t1, t1, coeff);
                                H.add_outer(t2, t2, coeff);
                            }
                        }

                        const Vec3 dx = solve_3x3_safe(H, f, 1e-8f);
                        pos_[v] = pos_[v] + dx;
                    }
                }
            }
            last_contacts_ = step_contacts;

            // 4. Implicit Euler velocity update + mild numerical damping
            for (std::size_t i = 0; i < V; ++i) {
                if (inv_mass_[i] <= 0.0f) {
                    vel_[i] = {0.0f, 0.0f, 0.0f};
                } else {
                    vel_[i] = (pos_[i] - prev_pos_[i]) * (inv_h * 0.996f);
                }
            }
        }
        record_frame();
    }

    [[nodiscard]] ClothStats stats() const noexcept {
        ClothStats st{};
        st.vertex_count    = static_cast<std::uint32_t>(pos_.size());
        st.triangle_count  = static_cast<std::uint32_t>(tris_.size());
        st.spring_count    = static_cast<std::uint32_t>(springs_.size());
        st.stitch_count    = stitch_count_;
        st.color_count     = color_offsets_.empty() ? 0u : static_cast<std::uint32_t>(color_offsets_.size() - 1u);
        st.active_contacts = last_contacts_;
        for (const auto& sp : springs_) {
            if (sp.rest_len <= 1e-6f) {
                st.max_stitch_gap = std::max(st.max_stitch_gap, length(pos_[sp.a] - pos_[sp.b]));
            }
        }
        for (const auto& v : vel_) {
            st.max_vertex_speed = std::max(st.max_vertex_speed, length(v));
        }
        return st;
    }

    // Export Wavefront .obj (UE5 Chaos Cloth, Godot 4 SoftBody3D, Blender 5.x)
    bool export_obj(const std::filesystem::path& path) const {
        if (pos_.empty()) return false;
        std::ofstream ofs(path);
        if (!ofs) return false;
        ofs << "# RealTimeParticle (2026) VBD Cloth Mesh\n" << std::fixed << std::setprecision(5);
        for (const auto& p : pos_) ofs << "v " << p.x << ' ' << p.y << ' ' << p.z << '\n';
        for (const auto& uv : uvs_) ofs << "vt " << uv[0] << ' ' << uv[1] << '\n';
        for (const auto& t : tris_) {
            ofs << "f " << (t[0] + 1) << '/' << (t[0] + 1) << ' '
                << (t[1] + 1) << '/' << (t[1] + 1) << ' '
                << (t[2] + 1) << '/' << (t[2] + 1) << '\n';
        }
        return ofs.good();
    }

    // Export LightWave/Blender standard .mdd big-endian binary vertex-animation point cache
    bool export_mdd(const std::filesystem::path& path, float fps = 60.0f) const {
        if (pos_.empty() || frames_history_.empty()) return false;
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;

        auto write_be32 = [&](std::uint32_t v) {
            std::uint8_t b[4] = {
                static_cast<std::uint8_t>((v >> 24) & 0xFFu),
                static_cast<std::uint8_t>((v >> 16) & 0xFFu),
                static_cast<std::uint8_t>((v >> 8) & 0xFFu),
                static_cast<std::uint8_t>(v & 0xFFu),
            };
            ofs.write(reinterpret_cast<const char*>(b), 4);
        };
        auto write_be_f32 = [&](float f) { write_be32(std::bit_cast<std::uint32_t>(f)); };

        const auto nframes = static_cast<std::uint32_t>(frames_history_.size());
        const auto nverts  = static_cast<std::uint32_t>(pos_.size());
        write_be32(nframes);
        write_be32(nverts);
        for (std::uint32_t f = 0; f < nframes; ++f) {
            write_be_f32(static_cast<float>(f) / std::max(fps, 1.0f));
        }
        for (const auto& frame : frames_history_) {
            for (const auto& p : frame) {
                write_be_f32(p.x);
                write_be_f32(p.y);
                write_be_f32(p.z);
            }
        }
        return ofs.good();
    }

    bool export_blender_cloth_script(const std::filesystem::path& out_dir) const {
        std::ofstream pf(out_dir / "rtp_cloth_to_blender.py");
        if (!pf) return false;
        pf << "# RealTimeParticle (2026) — Blender 5.x VBD Cloth (.obj + .mdd Mesh Cache) Importer\n"
           << "# Usage: blender --python rtp_cloth_to_blender.py\n"
           << "import os\n"
           << "try:\n    import bpy\nexcept ImportError:\n    bpy = None\n\n"
           << "BASE_DIR = os.path.dirname(os.path.abspath(__file__))\n"
           << "obj_path = os.path.join(BASE_DIR, 'rtp_cloth_mesh.obj')\n"
           << "mdd_path = os.path.join(BASE_DIR, 'rtp_cloth_cache.mdd')\n"
           << "if bpy is not None and os.path.exists(obj_path):\n"
           << "    bpy.ops.wm.obj_import(filepath=obj_path)\n"
           << "    obj = bpy.context.active_object\n"
           << "    if os.path.exists(mdd_path):\n"
           << "        mod = obj.modifiers.new(name='RTP_VBD_Cache', type='MESH_CACHE')\n"
           << "        mod.cache_format = 'MDD'\n"
           << "        mod.filepath = mdd_path\n"
           << "    mat = bpy.data.materials.new(name='RTP_Cloth_BSDF')\n"
           << "    mat.use_nodes = True\n"
           << "    bsdf = mat.node_tree.nodes.get('Principled BSDF')\n"
           << "    if bsdf:\n"
           << "        bsdf.inputs['Roughness'].default_value = 0.78\n"
           << "        if 'Sheen Weight' in bsdf.inputs: bsdf.inputs['Sheen Weight'].default_value = 0.35\n"
           << "    obj.data.materials.append(mat)\n";
        return pf.good();
    }

    [[nodiscard]] std::uint32_t cached_frames() const noexcept {
        return static_cast<std::uint32_t>(frames_history_.size());
    }

private:
    void record_frame() {
        if (frames_history_.size() < 240u) frames_history_.push_back(pos_);
    }

    void build_csr_and_coloring() {
        const std::size_t V = pos_.size();
        std::vector<std::vector<std::uint32_t>> adj_packed(V);
        std::vector<std::vector<std::uint32_t>> neighbors(V);
        for (std::uint32_t si = 0; si < springs_.size(); ++si) {
            const auto& sp = springs_[si];
            adj_packed[sp.a].push_back((si << 1) | 0u);
            adj_packed[sp.b].push_back((si << 1) | 1u);
            neighbors[sp.a].push_back(sp.b);
            neighbors[sp.b].push_back(sp.a);
        }

        spring_adj_offsets_.assign(V + 1, 0u);
        spring_adj_data_.clear();
        for (std::size_t v = 0; v < V; ++v) {
            spring_adj_offsets_[v] = static_cast<std::uint32_t>(spring_adj_data_.size());
            spring_adj_data_.insert(spring_adj_data_.end(), adj_packed[v].begin(), adj_packed[v].end());
        }
        spring_adj_offsets_[V] = static_cast<std::uint32_t>(spring_adj_data_.size());

        // Distance-1 greedy graph coloring (no spring connects two vertices of the same color)
        std::vector<int> color(V, -1);
        int max_c = -1;
        std::vector<std::uint8_t> used;
        for (std::size_t v = 0; v < V; ++v) {
            used.assign(static_cast<std::size_t>(max_c + 2), 0u);
            for (std::uint32_t nb : neighbors[v]) {
                if (color[nb] >= 0) used[static_cast<std::size_t>(color[nb])] = 1u;
            }
            int c = 0;
            while (c < static_cast<int>(used.size()) && used[static_cast<std::size_t>(c)]) ++c;
            color[v] = c;
            max_c = std::max(max_c, c);
        }

        const std::size_t num_colors = static_cast<std::size_t>(max_c + 1);
        std::vector<std::vector<std::uint32_t>> buckets(num_colors);
        for (std::size_t v = 0; v < V; ++v) buckets[static_cast<std::size_t>(color[v])].push_back(static_cast<std::uint32_t>(v));

        color_offsets_.assign(num_colors + 1, 0u);
        color_vertices_.clear();
        color_vertices_.reserve(V);
        for (std::size_t c = 0; c < num_colors; ++c) {
            color_offsets_[c] = static_cast<std::uint32_t>(color_vertices_.size());
            color_vertices_.insert(color_vertices_.end(), buckets[c].begin(), buckets[c].end());
        }
        color_offsets_[num_colors] = static_cast<std::uint32_t>(color_vertices_.size());
    }

    ClothSimConfig                         cfg_{};
    FabricMaterial                         mat_{};
    Vec3                                   dom_size_{8.0f, 8.0f, 8.0f};
    std::vector<Vec3>                      pos_;
    std::vector<Vec3>                      prev_pos_;
    std::vector<Vec3>                      vel_;
    std::vector<float>                     inv_mass_;
    std::vector<std::array<float, 2>>      uvs_;
    std::vector<std::array<std::uint32_t, 3>> tris_;
    std::vector<SpringConstraint>          springs_;
    std::vector<SoftPinConstraint>         soft_pins_;
    std::vector<std::uint32_t>             spring_adj_offsets_;
    std::vector<std::uint32_t>             spring_adj_data_;
    std::vector<std::uint32_t>             color_offsets_;
    std::vector<std::uint32_t>             color_vertices_;
    std::vector<std::vector<Vec3>>         frames_history_;
    std::uint32_t                          stitch_count_{0};
    std::uint32_t                          last_contacts_{0};
};

} // namespace rtp::cloth
