#include "dve/render/blackbody.hpp"

#include <algorithm>
#include <cmath>

namespace dve::render {
namespace {

using Triple = std::array<double, 3>;
using Matrix3 = std::array<Triple, 3>;

double lobe(double x, double mean, double left, double right) noexcept {
    const double t = (x - mean) / (x < mean ? left : right);
    return std::exp(-0.5 * t * t);
}

Triple observer(double nanometres) noexcept {
    return {1.056 * lobe(nanometres, 599.8, 37.9, 31.0) + 0.362 * lobe(nanometres, 442.0, 16.0, 26.7) -
                0.065 * lobe(nanometres, 501.1, 20.4, 26.2),
            0.821 * lobe(nanometres, 568.8, 46.9, 40.5) + 0.286 * lobe(nanometres, 530.9, 16.3, 31.1),
            1.217 * lobe(nanometres, 437.0, 11.8, 36.0) + 0.681 * lobe(nanometres, 459.0, 26.0, 13.8)};
}

Triple blackbody_xyz(double kelvin, bool soot) noexcept {
    constexpr double planck = 6.62607015e-34, light = 2.99792458e8, boltzmann = 1.380649e-23;
    Triple sum{};
    for (double nanometres = 380.0; nanometres <= 780.0; nanometres += 5.0) {
        const double metres = nanometres * 1.0e-9;
        double radiance = 2.0 * planck * light * light /
                          (std::pow(metres, 5.0) * std::expm1(planck * light / (metres * boltzmann * kelvin)));
        if (soot) radiance *= std::pow(nanometres / 550.0, -1.39);
        const Triple match = observer(nanometres);
        for (std::size_t i = 0; i < 3U; ++i) sum[i] += radiance * match[i];
    }
    return sum;
}

Triple transform(const Matrix3& m, const Triple& v) noexcept {
    Triple result{};
    for (std::size_t row = 0; row < 3U; ++row) result[row] = m[row][0] * v[0] + m[row][1] * v[1] + m[row][2] * v[2];
    return result;
}

constexpr Matrix3 kXyzToRgb{{{3.2404542, -1.5371385, -0.4985314},
                             {-0.9692660, 1.8760108, 0.0415560},
                             {0.0556434, -0.2040259, 1.0572252}}};
constexpr Matrix3 kXyzToCone{{{0.8951, 0.2664, -0.1614}, {-0.7502, 1.7135, 0.0367}, {0.0389, -0.0685, 1.0296}}};
constexpr Matrix3 kConeToXyz{{{0.9869929, -0.1470543, 0.1599627},
                              {0.4323053, 0.5183603, 0.0492912},
                              {-0.0085287, 0.0400428, 0.9684867}}};
constexpr Triple kD65{0.95047, 1.0, 1.08883};

} // namespace

Float3 blackbody_rgb(float kelvin, bool soot, float cameraWhiteKelvin) noexcept {
    if (!(kelvin > 0.0F) || !std::isfinite(kelvin)) return {};
    static const double reference = blackbody_xyz(1500.0, false)[1];
    Triple cone = transform(kXyzToCone, blackbody_xyz(kelvin, soot));
    if (cameraWhiteKelvin > 0.0F) {
        Triple white = blackbody_xyz(cameraWhiteKelvin, false);
        const double luminance = white[1];
        for (double& value : white) value /= luminance;
        const Triple from = transform(kXyzToCone, white), to = transform(kXyzToCone, kD65);
        for (std::size_t i = 0; i < 3U; ++i) cone[i] *= to[i] / from[i];
    }
    const Triple rgb = transform(kXyzToRgb, transform(kConeToXyz, cone));
    const auto channel = [](double value) { return static_cast<float>(std::max(0.0, value / reference)); };
    return {channel(rgb[0]), channel(rgb[1]), channel(rgb[2])};
}

const BlackbodyTable& blackbody_table() noexcept {
    static const BlackbodyTable table = [] {
        BlackbodyTable result{};
        for (std::size_t i = 0; i < result.size(); ++i)
            result[i] = blackbody_rgb(kBlackbodyTableMinimumKelvin +
                (kBlackbodyTableMaximumKelvin - kBlackbodyTableMinimumKelvin) *
                    static_cast<float>(i) / static_cast<float>(result.size() - 1U));
        return result;
    }();
    return table;
}

Float3 sample_blackbody_table(const BlackbodyTable& table, float kelvin) noexcept {
    if (!(kelvin > kBlackbodyTableMinimumKelvin)) return {};
    const float position = std::min((kelvin - kBlackbodyTableMinimumKelvin) /
        (kBlackbodyTableMaximumKelvin - kBlackbodyTableMinimumKelvin), 1.0F) * static_cast<float>(table.size() - 1U);
    const std::size_t low = std::min(static_cast<std::size_t>(position), table.size() - 2U);
    const float t = position - static_cast<float>(low);
    const Float3 a = table[low], b = table[low + 1U];
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

} // namespace dve::render
