// The baked fields of the towers and seas of clouds (src/player/cloud_shapes.hpp): what the rays in sky_shapes.hlsli count on.
#include "../src/player/cloud_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
void require(bool ok, const std::string& what) { if (!ok) { std::fprintf(stderr, "dve_cloud_fields_tests: %s\n", what.c_str()); std::exit(1); } }
} // namespace

int main() {
    using namespace dve::player;
    constexpr std::size_t w = kCloudFieldAcross, h = kCloudFieldHigh; constexpr float cell = kCloudFieldKilometres / static_cast<float>(w);
    const std::vector<float> noise = make_cloud_noise(3U);
    require(noise.size() == w * h * w * 4U && noise == make_cloud_noise(1U), "the same noise for every number of threads");
    require(std::all_of(noise.begin(), noise.end(), [](float v) { return v >= 0.0F && v <= 1.0F; }), "noise lies within 0 .. 1");
    std::vector<float> towers;
    for (std::uint32_t f = 0; f < kCloudFormations; ++f) {
        std::vector<std::vector<float>> before; for (const std::uint32_t seed : {0U, 1U, 2U, 77U, 9999U}) {
        const std::string name = " (formation " + std::to_string(f) + ", seed " + std::to_string(seed) + ")"; const std::vector<float> made = make_cloud_field(static_cast<CloudFormation>(f), 3U, seed);
        for (const auto& other : before) require(other != made, "every seed has clouds of its own" + name);
        before.push_back(made);
        require(made.size() == w * h * w * 4U && (seed > 1U || made == make_cloud_field(static_cast<CloudFormation>(f), 1U, seed)), "the same for every number of threads" + name);
        const auto at = [&](std::size_t i, std::size_t j, std::size_t k) { return made.data() + 4U * ((k % w * h + j) * w + i % w); };
        std::size_t inside = 0; std::array<bool, 4> sides{};
        for (std::size_t k = 0; k < w; ++k) for (std::size_t j = 0; j < h; ++j) for (std::size_t i = 0; i < w; ++i) {
            const float* here = at(i, j, k);
            if (!(here[1] >= 0.0F && here[1] <= 1.0F && here[2] >= 0.0F && here[2] <= 1.0F)) require(false, "density and edges lie within 0 .. 1" + name);
            if ((here[1] > 0.0F) != (here[0] < 0.0F)) require(false, "there is cloud where the distance is below 0, and nowhere else" + name);
            if (here[0] < 0.0F) { // seen from the origin, which the block repeats round
                ++inside; const float x = (static_cast<float>(i) + 0.5F) * cell - (i >= w / 2U ? kCloudFieldKilometres : 0.0F), z = (static_cast<float>(k) + 0.5F) * cell - (k >= w / 2U ? kCloudFieldKilometres : 0.0F);
                sides[std::abs(x) > std::abs(z) ? (x > 0.0F ? 0U : 1U) : (z > 0.0F ? 2U : 3U)] = true;
            }
            // A ray that leaps by the distance must not jump over a cloud: from one place to the next it changes by no more than the way between
            // them. It holds over the rim of the block, too, for it repeats.
            for (const float* next : {at(i + 1U, j, k), at(i, j, k + 1U), at(i, std::min(j + 1U, h - 1U), k)})
                if (std::abs(here[0] - next[0]) > cell * 1.02F) require(false, "distances never overshoot" + name);
        }
        require(inside * 200U > w * h * w && inside * 4U < 3U * w * h * w, "there is cloud, and room between" + name);
        require(sides[0] && sides[1] && sides[2] && sides[3], "there is cloud on every side" + name);
        if (f != static_cast<std::uint32_t>(CloudFormation::Sea)) for (std::size_t j = 0; j < h; ++j) require(at(0U, j, 0U)[0] > 0.0F, "the scene itself stands in the open" + name);
        if (f == static_cast<std::uint32_t>(CloudFormation::Storm)) { // the rain and the lightning are drawn where the storms are
            const auto s = cloud_storms(seed); const auto cellOf = [&](float v) { return static_cast<std::size_t>((v + kCloudFieldKilometres) / cell) % w; };
            for (std::size_t n = 0; n < 2U; ++n) require(at(cellOf(s[2U * n]), 16U, cellOf(s[2U * n + 1U]))[1] > 0.3F, "there is a storm where one is said to be" + name);
        }
        if (f == 0U && seed == 0U) towers = made;
        }
    }
    // Light: none is lost on the way out at the top, much below thick cloud, and it depends on where the sun is.
    const std::array<float, 3> up{0.0F, 1.0F, 0.0F}, east{0.970F, 0.243F, 0.0F}, west{-0.970F, 0.243F, 0.0F};
    const std::vector<float> noon = make_cloud_sun(towers, up, 3U), morning = make_cloud_sun(towers, east), evening = make_cloud_sun(towers, west);
    require(noon == make_cloud_sun(towers, up, 1U), "the same light for every number of threads");
    require(morning != evening && morning != noon, "the light comes from the sun");
    const std::size_t row = kCloudSunAcross * 4U; float most = 0.0F;
    for (std::size_t k = 0; k < kCloudSunAcross; ++k) for (std::size_t i = 0; i < kCloudSunAcross; ++i) {
        const float* column = noon.data() + (k * kCloudSunHigh) * row + i * 4U;
        require(column[(kCloudSunHigh - 1U) * row] < 0.2F, "above everything it is bright");
        for (std::size_t j = 1; j < kCloudSunHigh; ++j) require(column[j * row] <= column[(j - 1U) * row] + 0.25F, "it gets darker downwards");
        most = std::max(most, column[0]);
    }
    require(most > 1.0F, "under a tower it is dark");
    std::puts("cloud fields tests passed");
}
