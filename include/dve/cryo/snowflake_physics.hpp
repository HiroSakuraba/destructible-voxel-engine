#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace dve::cryo {

/// Primary growth habit classification along the Nakaya morphology diagram.
enum class CrystalHabit : std::uint8_t {
    ThinPlateWarm = 0,       //  0 C to -3 C
    NeedlesAndColumns = 1,   // -3 C to -8 C
    PlatesAndDendrites = 2,  // -8 C to -22 C
    ColdColumnsAndPlates = 3 // < -22 C
};

/// Named morphology presets calibrated to Demange et al. (2017) Table 1.
enum class SnowflakePresetId : std::uint8_t {
    StellarDendrite = 0,
    FernDendrite,
    DendriticArmsPlate,
    StellarPlate,
    SimpleStar,
    TwelveArmStar,
    DoublePlate,
    SectoredPlate,
    SolidPlate,
    ScrollsOnPlate,
    Needles,
    HollowPrism,
    CappedColumn,
    Count
};

/// Dimensionless parameters driving the Demange et al. (2017) 3D phase-field PDEs.
struct PhaseFieldParams {
    double gamma = 0.5;          ///< Vertical/horizontal habit preference (Gamma < 1: plate, >= 1: column)
    double u0 = 0.7;             ///< Reduced water-vapor supersaturation u0 = (c - c_sat^I) / c_sat^I
    double l_sat = 1.0;          ///< Vapor depletion / condensation rate at interface
    double eps_xy = 0.2;         ///< 6-fold horizontal surface-tension anisotropy
    double eps_z = 0.05;         ///< 2-fold vertical surface-tension anisotropy
    double lambda = 3.0;         ///< Asymptotic phase-field coupling constant
    double dx = 0.8;             ///< Spatial grid spacing (in W0 units)
    double dt = 0.05;            ///< Time step (in tau0 units)
    std::uint32_t grid_x = 400;  ///< Recommended Vulkan 3D grid X dimension
    std::uint32_t grid_y = 400;  ///< Recommended Vulkan 3D grid Y dimension
    std::uint32_t grid_z = 64;   ///< Recommended Vulkan 3D grid Z dimension
    bool twin_30deg_seed = false;///< True to seed two overlapping disks rotated 30 deg (12-arm star)

    /// Asymptotic dimensionless diffusivity D_tilde = 0.6267 * lambda (Karma & Rappel 1996).
    [[nodiscard]] constexpr double d_tilde() const noexcept { return 0.6267 * lambda; }

    /// Largest stable explicit time step. Vapour diffuses at up to 2 * d_tilde (q = 1 - phi = 2 in clear air) and Gamma
    /// stretches the z axis by Gamma^2, so for three axes dt <= dx^2 / (2 * 2 d_tilde * (2 + Gamma^2)).
    [[nodiscard]] constexpr double max_explicit_dt() const noexcept {
        const double denom = 4.0 * d_tilde() * (2.0 + gamma * gamma);
        return (denom > 0.0) ? (dx * dx) / denom : 0.0;
    }

    /// Ping-pong FP32 VRAM requirement in bytes (4 x R32_SFLOAT grids: phi_A, phi_B, u_A, u_B).
    [[nodiscard]] constexpr std::size_t ping_pong_vram_bytes() const noexcept {
        return static_cast<std::size_t>(grid_x) * grid_y * grid_z * 16ULL;
    }
};

/// Physical atmospheric cloud state at a point along a snowflake's descent.
struct AtmosphericState {
    double temperature_c = -15.0;       ///< Ambient cloud temperature in Celsius (-40 to 0 C)
    double excess_vapor_g_m3 = 0.40;    ///< Excess vapor density over ice/water baseline (g/m^3)
    double turbulence_noise = 0.01;     ///< Fractional stochastic vapor perturbation (0.0 - 0.05)
};

/// Single keyframe in a time-varying atmospheric descent trajectory.
struct CloudKeyframe {
    double time_tau0 = 0.0;             ///< Dimensionless simulation time (in tau0 units)
    PhaseFieldParams params{};          ///< Active phase-field parameters at this keyframe
};

/// Piece-wise linear time-varying trajectory (supports capped columns, scrolls on plates, etc.).
struct CloudTrajectory {
    std::string_view name;
    std::vector<CloudKeyframe> keyframes;

    /// Evaluates smoothly interpolated parameters at dimensionless time t.
    [[nodiscard]] PhaseFieldParams evaluate(double time_tau0) const noexcept;
};

/// Measured optical constants for uniaxial Ice Ih (Warren & Brandt 2008 / RefractiveIndex.INFO)
/// for direct ingestion into DVE's `shaders/crystal/crystal_specimen.hlsl`.
struct IceOpticalProfile {
    float ior_ordinary = 1.3098f;        ///< Ordinary refractive index n_o at 589 nm
    float ior_extraordinary = 1.3112f;   ///< Extraordinary refractive index n_e (birefringence ~0.0014)
    float dispersion_dn_dlambda = -0.030f; ///< Chromatic dispersion (um^-1)
    float absorption_cm_inv = 0.001015f; ///< Visible Beer-Lambert absorption coefficient (cm^-1)
    float brewster_angle_deg = 52.639f;  ///< Brewster's angle (degrees)
};

/// Single texel of the GPU anisotropy lookup table (matches Vulkan VK_FORMAT_R32G32B32A32_SFLOAT).
/// Channel layout:
///   .r = A(theta, psi)           (regularized surface tension anisotropy)
///   .g = dA / dtheta             (azimuthal derivative)
///   .b = dA / dpsi               (polar derivative)
///   .a = A(theta, psi)^2         (pre-squared for Eq. 1 LHS & gradient term)
struct AnisotropyLutTexel {
    float a = 1.0f;
    float da_dtheta = 0.0f;
    float da_dpsi = 0.0f;
    float a_sq = 1.0f;
};

/// CPU-baked 2D lookup table ready for upload to a Vulkan `Texture2D<float4>`.
/// Domain:
///   u in [0, 1] -> theta_folded in [0, pi/6] (6-fold horizontal mirror symmetry)
///   v in [0, 1] -> psi_folded   in [0, pi/2] (2-fold vertical mirror symmetry)
struct AnisotropyLut {
    std::uint32_t width = 256;
    std::uint32_t height = 128;
    double eps_xy = 0.2;
    double eps_z = 0.05;
    std::vector<AnisotropyLutTexel> texels;

    /// Bilinearly samples the baked LUT for any raw angles (theta in [-pi, pi], psi in [0, pi]).
    /// Automatically folds into the fundamental domain and restores derivative signs.
    [[nodiscard]] AnisotropyLutTexel sample(double theta, double psi) const noexcept;
};

/// Result of exact analytical evaluation of the Eggleston-Debierre 3D regularized anisotropy.
struct AnisotropySample {
    double a = 1.0;
    double da_dtheta = 0.0;
    double da_dpsi = 0.0;
    double theta_m = 0.0;   ///< Missing-orientation cutoff in theta (rad), 0 if no missing angles
    double psi_m = 0.0;     ///< Missing-orientation cutoff in psi (rad), 0 if no missing angles
    bool regularized_theta = false;
    bool regularized_psi = false;
};

/// Classifies the primary Nakaya habit band from ambient cloud temperature.
[[nodiscard]] CrystalHabit classify_nakaya_habit(double temperature_c) noexcept;

/// Computes equilibrium water-vapor density over ice (g/m^3) using Murphy & Koop (2005) fit.
[[nodiscard]] double ice_saturation_vapor_density_g_m3(double temperature_c) noexcept;

/// Computes equilibrium water-vapor density over supercooled liquid water (g/m^3).
[[nodiscard]] double water_saturation_vapor_density_g_m3(double temperature_c) noexcept;

/// Maps physical cloud conditions (T, excess vapor density) to Demange 3D phase-field parameters
/// via Libbrecht's SDAK habit-ratio curve and Nakaya calibration points.
[[nodiscard]] PhaseFieldParams map_atmosphere_to_phase_field(const AtmosphericState& state) noexcept;

/// Returns one of the calibrated Demange et al. (2017) Table 1 presets.
[[nodiscard]] CloudTrajectory get_preset_trajectory(SnowflakePresetId preset);

/// Returns human-readable name for a preset.
[[nodiscard]] std::string_view preset_name(SnowflakePresetId preset) noexcept;

/// Returns the default Ice Ih optical profile for `crystal_specimen.hlsl`.
[[nodiscard]] constexpr IceOpticalProfile default_ice_ih_optics() noexcept {
    return IceOpticalProfile{};
}

/// Solves Eggleston's missing-orientation cutoff theta_m in (0, pi/6) for fixed psi_folded in [0, pi/2].
/// Returns 0.0 if eps_xy <= (1 + eps_z * cos(2 * psi_folded)) / 35.0.
[[nodiscard]] double solve_eggleston_theta_m(double eps_xy, double eps_z, double psi_folded) noexcept;

/// Solves Eggleston's missing-orientation cutoff psi_m in (0, pi/2) for fixed theta_folded in [0, pi/6].
/// Returns 0.0 if eps_z <= (1 + eps_xy * cos(6 * theta_folded)) / 3.0.
[[nodiscard]] double solve_eggleston_psi_m(double eps_xy, double eps_z, double theta_folded) noexcept;

/// Evaluates the C1-continuous Eggleston-Debierre 3D regularized anisotropy A(theta, psi)
/// and its partial derivatives for any (theta, psi).
[[nodiscard]] AnisotropySample evaluate_regularized_anisotropy(
    double theta,
    double psi,
    double eps_xy,
    double eps_z) noexcept;

/// Bakes the 256x128 RGBA32F GPU lookup table on the CPU for Vulkan upload.
[[nodiscard]] AnisotropyLut build_anisotropy_lut(
    double eps_xy,
    double eps_z,
    std::uint32_t width = 256,
    std::uint32_t height = 128);

} // namespace dve::cryo
