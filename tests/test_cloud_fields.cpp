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
    constexpr std::size_t w = kCloudFieldAcross, h = kCloudFieldHigh;
    const CloudFields made = make_cloud_fields(3U), again = make_cloud_fields(1U);
    require(made.field.size() == w * h * 2U * w * 4U && made.noise.size() == w * h * w * 4U, "sizes");
    require(made.field == again.field && made.noise == again.noise, "the same for every number of threads");
    require(std::all_of(made.noise.begin(), made.noise.end(), [](float v) { return v >= 0.0F && v <= 1.0F; }), "noise lies within 0 .. 1");
    const auto at = [&](std::size_t storey, std::size_t i, std::size_t j, std::size_t k) { return made.field.data() + 4U * ((k % w * h * 2U + storey * h + j) * w + i % w); };
    const float cell = kCloudFieldKilometres / static_cast<float>(w);
    for (std::size_t storey = 0; storey < 2U; ++storey) {
        std::size_t inside = 0, outside = 0;
        for (std::size_t k = 0; k < w; ++k) for (std::size_t j = 0; j < h; ++j) for (std::size_t i = 0; i < w; ++i) {
            const float* here = at(storey, i, j, k);
            require(here[1] >= 0.0F && here[1] <= 1.0F && here[2] >= 0.0F && here[2] <= 1.0F, "density and edges lie within 0 .. 1");
            require((here[1] > 0.0F) == (here[0] < 0.0F), "there is cloud where the distance is below 0, and nowhere else");
            ++(here[0] < 0.0F ? inside : outside);
            // A ray that leaps by the distance must not jump over a cloud: from one place to the next it changes by no more than the way between them. It holds
            // over the rim of the block, too, for it repeats.
            for (const float* next : {at(storey, i + 1U, j, k), at(storey, i, j, k + 1U), at(storey, i, std::min(j + 1U, h - 1U), k)})
                require(std::abs(here[0] - next[0]) <= cell * 1.02F, "distances never overshoot");
        }
        require(inside * 50U > inside + outside && outside * 4U > inside + outside, "there is cloud, and room between");
    }
    // Light: none is lost on the way out at the top, much below thick cloud, and it depends on where the sun is.
    const std::array<float, 3> up{0.0F, 1.0F, 0.0F}, east{0.970F, 0.243F, 0.0F}, west{-0.970F, 0.243F, 0.0F};
    const std::vector<float> noon = make_cloud_sun(made.field, {up, up}, 3U), morning = make_cloud_sun(made.field, {east, east}), evening = make_cloud_sun(made.field, {west, west});
    require(noon == make_cloud_sun(made.field, {up, up}, 1U), "the same light for every number of threads");
    require(morning != evening && morning != noon, "the light comes from the sun");
    const std::size_t row = kCloudSunAcross * 4U; float most = 0.0F;
    for (std::size_t k = 0; k < kCloudSunAcross; ++k) for (std::size_t i = 0; i < kCloudSunAcross; ++i) {
        const float* column = noon.data() + (k * kCloudSunHigh * 2U) * row + i * 4U;
        require(column[(kCloudSunHigh - 1U) * row] < 0.2F, "above everything it is bright");
        for (std::size_t j = 1; j < kCloudSunHigh; ++j) require(column[j * row] <= column[(j - 1U) * row] + 0.25F, "it gets darker downwards");
        most = std::max(most, column[0]);
    }
    require(most > 1.0F, "under a tower it is dark");
    std::puts("cloud fields tests passed");
}
