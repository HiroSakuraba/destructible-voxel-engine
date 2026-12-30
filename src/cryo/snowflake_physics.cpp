#include "dve/cryo/snowflake_physics.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace dve::cryo {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kPiOver6 = kPi / 6.0;
constexpr double kPiOver3 = kPi / 3.0;
constexpr double kPiOver2 = kPi / 2.0;

// Specific gas constant for water vapor: R_v = 461.52 J / (kg * K)
constexpr double kRvWaterVapor = 461.52;

/// Folds any azimuthal angle theta into [0, pi/6] exploiting 6-fold mirror symmetry.
/// Sets `sign` to +1 or -1 so that dA/dtheta_raw = sign * dA/dtheta_folded.
inline double fold_theta(double theta, double& sign) noexcept {
    // Reduce into [-pi/6, pi/6] modulo pi/3
    double r = std::fmod(theta, kPiOver3);
    if (r > kPiOver6) {
        r -= kPiOver3;
    } else if (r < -kPiOver6) {
        r += kPiOver3;
    }
    if (r < 0.0) {
        sign = -1.0;
        return -r;
    }
    sign = 1.0;
    return r;
}

/// Folds any polar angle psi into [0, pi/2] exploiting 2-fold mirror symmetry about the xy-plane.
/// Sets `sign` to +1 or -1 so that dA/dpsi_raw = sign * dA/dpsi_folded.
inline double fold_psi(double psi, double& sign) noexcept {
    // Reduce into [-pi/2, pi/2] modulo pi
    double r = std::fmod(psi, kPi);
    if (r > kPiOver2) {
        r -= kPi;
    } else if (r < -kPiOver2) {
        r += kPi;
    }
    if (r < 0.0) {
        sign = -1.0;
        return -r;
    }
    sign = 1.0;
    return r;
}

inline double lerp(double a, double b, double t) noexcept {
    return a + (b - a) * t;
}

/// Smooth Gaussian bump helper for Libbrecht SDAK habit ratio curve.
inline double gaussian(double x, double mu, double sigma) noexcept {
    const double d = (x - mu) / sigma;
    return std::exp(-0.5 * d * d);
}

} // namespace

PhaseFieldParams CloudTrajectory::evaluate(double time_tau0) const noexcept {
    if (keyframes.empty()) {
        return PhaseFieldParams{};
    }
    if (keyframes.size() == 1 || time_tau0 <= keyframes.front().time_tau0) {
        return keyframes.front().params;
    }
    if (time_tau0 >= keyframes.back().time_tau0) {
        return keyframes.back().params;
    }

    for (std::size_t i = 0; i + 1 < keyframes.size(); ++i) {
        const auto& k0 = keyframes[i];
        const auto& k1 = keyframes[i + 1];
        if (time_tau0 >= k0.time_tau0 && time_tau0 <= k1.time_tau0) {
            const double span = k1.time_tau0 - k0.time_tau0;
            const double t = (span > 1e-12) ? (time_tau0 - k0.time_tau0) / span : 1.0;
            PhaseFieldParams out = k0.params;
            out.gamma = lerp(k0.params.gamma, k1.params.gamma, t);
            out.u0 = lerp(k0.params.u0, k1.params.u0, t);
            out.l_sat = lerp(k0.params.l_sat, k1.params.l_sat, t);
            out.eps_xy = lerp(k0.params.eps_xy, k1.params.eps_xy, t);
            out.eps_z = lerp(k0.params.eps_z, k1.params.eps_z, t);
            out.lambda = lerp(k0.params.lambda, k1.params.lambda, t);
            return out;
        }
    }
    return keyframes.back().params;
}

CrystalHabit classify_nakaya_habit(double temperature_c) noexcept {
    if (temperature_c >= -3.0) {
        return CrystalHabit::ThinPlateWarm;
    }
    if (temperature_c >= -8.0) {
        return CrystalHabit::NeedlesAndColumns;
    }
    if (temperature_c >= -22.0) {
        return CrystalHabit::PlatesAndDendrites;
    }
    return CrystalHabit::ColdColumnsAndPlates;
}

double ice_saturation_vapor_density_g_m3(double temperature_c) noexcept {
    // Murphy & Koop (2005) vapor pressure over hexagonal ice Ih (Pa), valid T in [110 K, 273.16 K]
    const double T = std::clamp(temperature_c + 273.15, 180.0, 273.15);
    const double ln_p = 9.550426 - 5723.265 / T + 3.53068 * std::log(T) - 0.00728332 * T;
    const double p_pa = std::exp(ln_p);
    // Ideal gas law: rho (kg/m^3) = p / (R_v * T), convert to g/m^3 (* 1000)
    return 1000.0 * p_pa / (kRvWaterVapor * T);
}

double water_saturation_vapor_density_g_m3(double temperature_c) noexcept {
    // Murphy & Koop (2005) vapor pressure over supercooled liquid water (Pa)
    const double T = std::clamp(temperature_c + 273.15, 233.15, 273.15);
    const double ln_p = 54.842763 - 6763.22 / T - 4.210 * std::log(T) + 0.000367 * T
        + std::tanh(0.0415 * (T - 218.8))
            * (53.878 - 1331.22 / T - 9.44523 * std::log(T) + 0.014025 * T);
    const double p_pa = std::exp(ln_p);
    return 1000.0 * p_pa / (kRvWaterVapor * T);
}

PhaseFieldParams map_atmosphere_to_phase_field(const AtmosphericState& state) noexcept {
    const double T = std::clamp(state.temperature_c, -35.0, -0.5);
    const double rho_super = std::max(0.01, state.excess_vapor_g_m3);

    // Physical reduced supersaturation u0 from Demange et al. (2017):
    // u0 = (rho_super^W + rho_sat^W - rho_sat^I) / rho_sat^I, clamped to solver stability band.
    const double rho_i = ice_saturation_vapor_density_g_m3(T);
    const double rho_w = water_saturation_vapor_density_g_m3(T);
    const double raw_u0 = (rho_super + std::max(0.0, rho_w - rho_i)) / std::max(rho_i, 1e-4);

    // Smooth Libbrecht SDAK habit ratio Gamma(T):
    //   0 to -3 C:   Gamma ~ 0.40 (warm thin plates)
    //  -3 to -8 C:   Gamma peaks ~ 3.0 - 3.5 near -6 C (needles / hollow columns)
    //  -8 to -22 C:  Gamma dips ~ 0.25 - 0.50 (plates & dendrites, peak branching near -15 C)
    //  < -22 C:      Gamma rises toward 1.5 - 2.5 (cold columns / side planes)
    double gamma = 0.45
        + 2.85 * gaussian(T, -6.0, 1.9)
        - 0.15 * gaussian(T, -19.0, 2.5)
        + 1.65 / (1.0 + std::exp((T + 23.5) / 1.4));
    gamma = std::clamp(gamma, 0.22, 4.5);

    PhaseFieldParams p{};
    p.gamma = gamma;
    // Scale raw atmospheric supersaturation into Demange's calibrated u0 in [0.25, 0.85]
    p.u0 = std::clamp(1.35 * raw_u0, 0.25, 0.85);

    if (gamma < 1.0) {
        // Horizontal plate / dendrite regime
        p.eps_xy = 0.20;
        // Peak fern/stellar dendritic branching near -15 C at high supersaturation
        const double dendrite_peak = gaussian(T, -15.5, 2.4);
        p.eps_z = std::clamp(0.28 - 0.23 * dendrite_peak * std::clamp(rho_super / 0.4, 0.0, 1.0), 0.05, 0.30);
        p.l_sat = (p.u0 >= 0.65) ? lerp(1.0, 1.6, dendrite_peak) : lerp(2.0, 1.2, (p.u0 - 0.25) / 0.40);
        p.dx = 0.8;
        p.dt = 0.05;
        p.grid_x = 400;
        p.grid_y = 400;
        p.grid_z = 64;
    } else {
        // Vertical needle / hollow column regime
        p.eps_xy = 0.10;
        p.eps_z = 0.50;
        p.l_sat = (p.u0 >= 0.55) ? 1.0 : 3.0;
        p.dx = 0.4;
        p.dt = 0.01;
        p.grid_x = 128;
        p.grid_y = 128;
        p.grid_z = 256;
    }

    return p;
}

std::string_view preset_name(SnowflakePresetId preset) noexcept {
    switch (preset) {
        case SnowflakePresetId::StellarDendrite:    return "stellar_dendrite";
        case SnowflakePresetId::FernDendrite:       return "fern_dendrite";
        case SnowflakePresetId::DendriticArmsPlate: return "dendritic_arms_plate";
        case SnowflakePresetId::StellarPlate:       return "stellar_plate";
        case SnowflakePresetId::SimpleStar:         return "simple_star";
        case SnowflakePresetId::TwelveArmStar:      return "twelve_arm_star";
        case SnowflakePresetId::DoublePlate:        return "double_plate";
        case SnowflakePresetId::SectoredPlate:      return "sectored_plate";
        case SnowflakePresetId::SolidPlate:         return "solid_plate";
        case SnowflakePresetId::ScrollsOnPlate:     return "scrolls_on_plate";
        case SnowflakePresetId::Needles:            return "needles";
        case SnowflakePresetId::HollowPrism:        return "hollow_prism";
        case SnowflakePresetId::CappedColumn:       return "capped_column";
        default:                                    return "unknown";
    }
}

CloudTrajectory get_preset_trajectory(SnowflakePresetId preset) {
    CloudTrajectory traj{};
    traj.name = preset_name(preset);

    auto make_plate = [](double gamma, double u0, double l_sat, double eps_z, bool twin = false) {
        PhaseFieldParams p{};
        p.gamma = gamma;
        p.u0 = u0;
        p.l_sat = l_sat;
        p.eps_xy = 0.20;
        p.eps_z = eps_z;
        p.dx = 0.8;
        p.dt = 0.05;
        p.grid_x = 400;
        p.grid_y = 400;
        p.grid_z = 64;
        p.twin_30deg_seed = twin;
        return p;
    };

    auto make_column = [](double gamma, double u0, double l_sat, double eps_z) {
        PhaseFieldParams p{};
        p.gamma = gamma;
        p.u0 = u0;
        p.l_sat = l_sat;
        p.eps_xy = 0.10;
        p.eps_z = eps_z;
        p.dx = 0.4;
        p.dt = 0.01;
        p.grid_x = 128;
        p.grid_y = 128;
        p.grid_z = 256;
        return p;
    };

    switch (preset) {
        case SnowflakePresetId::StellarDendrite:
            traj.keyframes = {{0.0, make_plate(0.5, 0.7, 1.0, 0.05)}};
            break;
        case SnowflakePresetId::FernDendrite:
            traj.keyframes = {{0.0, make_plate(0.5, 0.8, 1.6, 0.05)}};
            break;
        case SnowflakePresetId::DendriticArmsPlate:
            traj.keyframes = {{0.0, make_plate(0.4, 0.6, 1.0, 0.10)}};
            break;
        case SnowflakePresetId::StellarPlate:
            traj.keyframes = {{0.0, make_plate(0.5, 0.5, 1.8, 0.30)}};
            break;
        case SnowflakePresetId::SimpleStar:
            traj.keyframes = {{0.0, make_plate(0.5, 0.5, 1.0, 0.30)}};
            break;
        case SnowflakePresetId::TwelveArmStar:
            traj.keyframes = {{0.0, make_plate(0.5, 0.5, 1.0, 0.30, true)}};
            break;
        case SnowflakePresetId::DoublePlate:
            traj.keyframes = {{0.0, make_plate(0.4, 0.5, 1.6, 0.10)}};
            break;
        case SnowflakePresetId::SectoredPlate:
            traj.keyframes = {
                {0.0,  make_plate(0.4, 0.5, 1.0, 0.25)},
                {60.0, make_plate(0.4, 0.5, 1.0, 0.25)},
                {65.0, make_plate(0.4, 0.8, 1.0, 0.10)}
            };
            break;
        case SnowflakePresetId::SolidPlate:
            traj.keyframes = {{0.0, make_plate(0.25, 0.4, 2.0, 0.20)}};
            break;
        case SnowflakePresetId::ScrollsOnPlate: {
            auto p0 = make_plate(0.4, 0.5, 1.0, 0.25);
            auto p1 = make_plate(3.0, 0.8, 1.0, 0.40);
            p0.grid_x = p1.grid_x = 256;
            p0.grid_y = p1.grid_y = 256;
            p0.grid_z = p1.grid_z = 256;
            traj.keyframes = {{0.0, p0}, {60.0, p0}, {65.0, p1}};
            break;
        }
        case SnowflakePresetId::Needles:
            traj.keyframes = {{0.0, make_column(3.0, 0.8, 1.0, 0.50)}};
            break;
        case SnowflakePresetId::HollowPrism:
            traj.keyframes = {{0.0, make_column(3.0, 0.3, 3.0, 0.50)}};
            break;
        case SnowflakePresetId::CappedColumn: {
            auto c0 = make_column(5.0, 0.8, 1.0, 0.50);
            auto c1 = make_column(0.2, 0.8, 2.0, 0.40);
            c0.grid_x = c1.grid_x = 256;
            c0.grid_y = c1.grid_y = 256;
            c0.grid_z = c1.grid_z = 256;
            traj.keyframes = {{0.0, c0}, {70.0, c0}, {75.0, c1}};
            break;
        }
        default:
            traj.keyframes = {{0.0, make_plate(0.5, 0.7, 1.0, 0.05)}};
            break;
    }
    return traj;
}

double solve_eggleston_theta_m(double eps_xy, double eps_z, double psi_folded) noexcept {
    const double base_z = 1.0 + eps_z * std::cos(2.0 * psi_folded);
    const double eps_xy_m = base_z / 35.0;
    if (eps_xy <= eps_xy_m) {
        return 0.0;
    }

    // Solve F(t) = 6*eps_xy*sin(6t)*cos(t) - sin(t)*(base_z + eps_xy*cos(6t)) = 0
    // Unique root in (0, pi/6): F(0+) > 0 and F(pi/6) < 0.
    auto eval_f = [&](double t) noexcept {
        return 6.0 * eps_xy * std::sin(6.0 * t) * std::cos(t)
            - std::sin(t) * (base_z + eps_xy * std::cos(6.0 * t));
    };
    auto eval_df = [&](double t) noexcept {
        const double s6 = std::sin(6.0 * t);
        const double c6 = std::cos(6.0 * t);
        const double st = std::sin(t);
        const double ct = std::cos(t);
        return 36.0 * eps_xy * c6 * ct - 6.0 * eps_xy * s6 * st
            - ct * (base_z + eps_xy * c6) + 6.0 * eps_xy * st * s6;
    };

    double lo = 1e-12;
    double hi = kPiOver6;
    double x = 0.5 * (lo + hi);

    for (int iter = 0; iter < 64; ++iter) {
        const double fx = eval_f(x);
        if (std::abs(fx) < 1e-14 || (hi - lo) < 1e-14) {
            break;
        }
        if (fx > 0.0) {
            lo = x;
        } else {
            hi = x;
        }
        const double dfx = eval_df(x);
        const double x_newton = (std::abs(dfx) > 1e-15) ? (x - fx / dfx) : 0.5 * (lo + hi);
        x = (x_newton > lo && x_newton < hi) ? x_newton : 0.5 * (lo + hi);
    }
    return x;
}

double solve_eggleston_psi_m(double eps_xy, double eps_z, double theta_folded) noexcept {
    const double base_xy = 1.0 + eps_xy * std::cos(6.0 * theta_folded);
    const double eps_z_m = base_xy / 3.0;
    if (eps_z <= eps_z_m) {
        return 0.0;
    }

    // Solve G(p) = 2*eps_z*sin(2p)*cos(p) - sin(p)*(base_xy + eps_z*cos(2p)) = 0
    // Unique root in (0, pi/2): G(0+) > 0 and G(pi/2) < 0.
    auto eval_g = [&](double p) noexcept {
        return 2.0 * eps_z * std::sin(2.0 * p) * std::cos(p)
            - std::sin(p) * (base_xy + eps_z * std::cos(2.0 * p));
    };
    auto eval_dg = [&](double p) noexcept {
        const double s2 = std::sin(2.0 * p);
        const double c2 = std::cos(2.0 * p);
        const double sp = std::sin(p);
        const double cp = std::cos(p);
        return 4.0 * eps_z * c2 * cp - 2.0 * eps_z * s2 * sp
            - cp * (base_xy + eps_z * c2) + 2.0 * eps_z * sp * s2;
    };

    double lo = 1e-12;
    double hi = kPiOver2;
    double x = 0.5 * (lo + hi);

    for (int iter = 0; iter < 64; ++iter) {
        const double gx = eval_g(x);
        if (std::abs(gx) < 1e-14 || (hi - lo) < 1e-14) {
            break;
        }
        if (gx > 0.0) {
            lo = x;
        } else {
            hi = x;
        }
        const double dgx = eval_dg(x);
        const double x_newton = (std::abs(dgx) > 1e-15) ? (x - gx / dgx) : 0.5 * (lo + hi);
        x = (x_newton > lo && x_newton < hi) ? x_newton : 0.5 * (lo + hi);
    }
    return x;
}

AnisotropySample evaluate_regularized_anisotropy(
    double theta,
    double psi,
    double eps_xy,
    double eps_z) noexcept {
    double s_theta = 1.0;
    double s_psi = 1.0;
    const double th = fold_theta(theta, s_theta);
    const double ps = fold_psi(psi, s_psi);

    const double theta_m = solve_eggleston_theta_m(eps_xy, eps_z, ps);
    const double psi_m = solve_eggleston_psi_m(eps_xy, eps_z, th);

    const bool reg_th = (theta_m > 0.0) && (th < theta_m);
    const bool reg_ps = (psi_m > 0.0) && (ps < psi_m);

    // Helper for raw A(t, p)
    auto raw_a = [&](double t, double p) noexcept {
        return 1.0 + eps_xy * std::cos(6.0 * t) + eps_z * std::cos(2.0 * p);
    };

    // Helper for Demange Eq. (5)-(6) branches evaluated at folded (t, p)
    auto eval_a_theta = [&](double t, double p, double tm) noexcept {
        // Exact Eggleston C1 tangent bridge: B1 = A_raw(tm, p) / cos(tm), A1 = 0
        const double b1 = raw_a(tm, p) / std::cos(tm);
        return b1 * std::cos(t);
    };

    auto eval_a_psi = [&](double t, double p, double pm) noexcept {
        const double b2 = raw_a(t, pm) / std::cos(pm);
        return b2 * std::cos(p);
    };

    auto eval_scalar = [&](double t, double p) noexcept {
        const double tm = solve_eggleston_theta_m(eps_xy, eps_z, p);
        const double pm = solve_eggleston_psi_m(eps_xy, eps_z, t);
        const bool rt = (tm > 0.0) && (t < tm);
        const bool rp = (pm > 0.0) && (p < pm);

        if (rt && !rp) {
            return eval_a_theta(t, p, tm);
        }
        if (!rt && rp) {
            return eval_a_psi(t, p, pm);
        }
        if (rt && rp) {
            const double dt = tm - t;
            const double dp = pm - p;
            const double denom = std::hypot(dt, dp);
            const double alpha = (denom > 1e-15) ? (dt / denom) : 0.5;
            return alpha * eval_a_theta(t, p, tm) + (1.0 - alpha) * eval_a_psi(t, p, pm);
        }
        return raw_a(t, p);
    };

    AnisotropySample out{};
    out.theta_m = theta_m;
    out.psi_m = psi_m;
    out.regularized_theta = reg_th;
    out.regularized_psi = reg_ps;
    out.a = eval_scalar(th, ps);

    // Compute exact analytic derivatives in non-blended regions and high-precision central
    // differences in the small corner-overlap region (rt && rp) so dA/dtheta and dA/dpsi
    // remain strictly consistent with the scalar field.
    if (!reg_th && !reg_ps) {
        out.da_dtheta = s_theta * (-6.0 * eps_xy * std::sin(6.0 * th));
        out.da_dpsi = s_psi * (-2.0 * eps_z * std::sin(2.0 * ps));
    } else {
        constexpr double h = 1e-6;
        const double t_lo = std::max(0.0, th - h);
        const double t_hi = std::min(kPiOver6, th + h);
        const double p_lo = std::max(0.0, ps - h);
        const double p_hi = std::min(kPiOver2, ps + h);

        const double da_dt = (t_hi > t_lo)
            ? (eval_scalar(t_hi, ps) - eval_scalar(t_lo, ps)) / (t_hi - t_lo)
            : 0.0;
        const double da_dp = (p_hi > p_lo)
            ? (eval_scalar(th, p_hi) - eval_scalar(th, p_lo)) / (p_hi - p_lo)
            : 0.0;

        // Enforce exact zero derivative at mirror symmetry boundaries (th == 0 or ps == 0)
        out.da_dtheta = (th <= 1e-12) ? 0.0 : (s_theta * da_dt);
        out.da_dpsi = (ps <= 1e-12) ? 0.0 : (s_psi * da_dp);
    }

    return out;
}

AnisotropyLut build_anisotropy_lut(
    double eps_xy,
    double eps_z,
    std::uint32_t width,
    std::uint32_t height) {
    AnisotropyLut lut{};
    lut.width = std::max<std::uint32_t>(width, 2);
    lut.height = std::max<std::uint32_t>(height, 2);
    lut.eps_xy = eps_xy;
    lut.eps_z = eps_z;
    lut.texels.resize(static_cast<std::size_t>(lut.width) * lut.height);

    const double inv_w = 1.0 / static_cast<double>(lut.width - 1);
    const double inv_h = 1.0 / static_cast<double>(lut.height - 1);

    for (std::uint32_t y = 0; y < lut.height; ++y) {
        const double psi = kPiOver2 * (static_cast<double>(y) * inv_h);
        for (std::uint32_t x = 0; x < lut.width; ++x) {
            const double theta = kPiOver6 * (static_cast<double>(x) * inv_w);
            const auto s = evaluate_regularized_anisotropy(theta, psi, eps_xy, eps_z);

            AnisotropyLutTexel t{};
            t.a = static_cast<float>(s.a);
            t.da_dtheta = static_cast<float>(s.da_dtheta);
            t.da_dpsi = static_cast<float>(s.da_dpsi);
            t.a_sq = static_cast<float>(s.a * s.a);
            lut.texels[static_cast<std::size_t>(y) * lut.width + x] = t;
        }
    }
    return lut;
}

AnisotropyLutTexel AnisotropyLut::sample(double theta, double psi) const noexcept {
    if (texels.empty() || width < 2 || height < 2) {
        return AnisotropyLutTexel{};
    }

    double s_theta = 1.0;
    double s_psi = 1.0;
    const double th = fold_theta(theta, s_theta);
    const double ps = fold_psi(psi, s_psi);

    const double u = std::clamp(th / kPiOver6, 0.0, 1.0) * static_cast<double>(width - 1);
    const double v = std::clamp(ps / kPiOver2, 0.0, 1.0) * static_cast<double>(height - 1);

    const auto x0 = static_cast<std::uint32_t>(std::floor(u));
    const auto y0 = static_cast<std::uint32_t>(std::floor(v));
    const auto x1 = std::min(x0 + 1, width - 1);
    const auto y1 = std::min(y0 + 1, height - 1);

    const float fx = static_cast<float>(u - static_cast<double>(x0));
    const float fy = static_cast<float>(v - static_cast<double>(y0));

    const auto& c00 = texels[static_cast<std::size_t>(y0) * width + x0];
    const auto& c10 = texels[static_cast<std::size_t>(y0) * width + x1];
    const auto& c01 = texels[static_cast<std::size_t>(y1) * width + x0];
    const auto& c11 = texels[static_cast<std::size_t>(y1) * width + x1];

    auto bilerp = [fx, fy](float v00, float v10, float v01, float v11) noexcept {
        const float top = v00 + (v10 - v00) * fx;
        const float bot = v01 + (v11 - v01) * fx;
        return top + (bot - top) * fy;
    };

    AnisotropyLutTexel out{};
    out.a = bilerp(c00.a, c10.a, c01.a, c11.a);
    out.da_dtheta = static_cast<float>(s_theta) * bilerp(c00.da_dtheta, c10.da_dtheta, c01.da_dtheta, c11.da_dtheta);
    out.da_dpsi = static_cast<float>(s_psi) * bilerp(c00.da_dpsi, c10.da_dpsi, c01.da_dpsi, c11.da_dpsi);
    out.a_sq = out.a * out.a;
    return out;
}

} // namespace dve::cryo
