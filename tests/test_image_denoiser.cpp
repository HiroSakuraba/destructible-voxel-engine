// The connection to Intel Open Image Denoise. Without the library only the refusals are tested; with it (DVE_OIDN_DIR,
// or "oidn" beside the test) a grainy picture and a short sequence are cleaned and compared with the true picture.
#include "dve/render/image_denoiser.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

using dve::Float3;
using namespace dve::render;

namespace {
int problems = 0;
void check(bool ok, const char* what) { if (!ok) { ++problems; std::cerr << "FAIL: " << what << '\n'; } }

struct Scene { std::uint32_t w, h; std::vector<Float3> truth, albedo, normal, grainy, zero; std::vector<float> rough, depth; };
// A ball over a chequered wall, moved by `shift` pixels
Scene scene(std::uint32_t w, std::uint32_t h, float shift, unsigned seed) {
    Scene s; s.w = w; s.h = h; std::mt19937 random(seed); std::gamma_distribution<float> light(1.0F, 1.0F);
    for (std::uint32_t y = 0; y < h; ++y) for (std::uint32_t x = 0; x < w; ++x) {
        const float u = static_cast<float>(x) + 0.5F - shift, v = static_cast<float>(y) + 0.5F, r = 0.3F * static_cast<float>(h), dx = (u - 0.5F * static_cast<float>(w)) / r, dy = (v - 0.5F * static_cast<float>(h)) / r, d = dx * dx + dy * dy;
        const bool ball = d < 1.0F, dark = (static_cast<int>(std::floor(u / 24.0F)) + static_cast<int>(std::floor(v / 24.0F))) % 2 != 0;
        const Float3 a = ball ? Float3{0.7F, 0.3F, 0.2F} : dark ? Float3{0.2F, 0.25F, 0.3F} : Float3{0.7F, 0.7F, 0.65F}, n = ball ? Float3{dx, -dy, std::sqrt(1.0F - d)} : Float3{0, 0, 1};
        const float lit = 0.15F + 0.85F * std::max(0.0F, 0.5F * n.x + 0.5F * n.y + 0.7F * n.z), k = lit * light(random);
        s.truth.push_back({a.x * lit, a.y * lit, a.z * lit}); s.grainy.push_back({a.x * k, a.y * k, a.z * k}); s.albedo.push_back(a); s.normal.push_back(n); s.zero.push_back({}); s.rough.push_back(1.0F); s.depth.push_back(ball ? 4.0F - n.z : 5.0F);
    }
    return s;
}
double error_of(const std::vector<Float3>& a, const std::vector<Float3>& b) { double sum = 0; for (std::size_t i = 0; i < a.size(); ++i) { const double x = a[i].x - b[i].x, y = a[i].y - b[i].y, z = a[i].z - b[i].z; sum += x * x + y * y + z * z; } return std::sqrt(sum / (3.0 * static_cast<double>(a.size()))); }
} // namespace

int main() {
    std::string why; check(ImageDenoiser::create("no/such/folder", &why) == nullptr && why.find("no") != std::string::npos && why.find("IMAGE_DENOISER.md") != std::string::npos, "a missing library is explained");
    check(ImageDenoiser::create("no/such/folder") == nullptr, "no place for the reason");
    check(ImageDenoiser::create_vulkan({}, "no/such/folder", &why) == nullptr && why.find("non-null") != std::string::npos, "null shared vulkan handles rejected");
    const auto denoiser = ImageDenoiser::create({}, &why);
    if (!denoiser) { std::cout << "image denoiser: refusals only; " << why << '\n'; return problems == 0 ? 0 : 1; }
    std::cout << "Open Image Denoise " << denoiser->version() << (denoiser->has_vulkan_async() ? " (vulkan async available)\n" : "\n");
    check(!denoiser->execute_vulkan_async(nullptr, false, &why), "null command buffer rejected");

    for (const auto& [w, h] : {std::pair{320U, 200U}, std::pair{333U, 177U}, std::pair{320U, 200U}}) {
        const Scene s = scene(w, h, 0.0F, 7U); std::vector<Float3> out(s.truth.size()); check(denoiser->denoise(DenoiseImages{w, h, s.grainy, s.albedo, s.normal}, out, 0.0F, &why), why.c_str());
        const double before = error_of(s.grainy, s.truth), after = error_of(out, s.truth); std::cout << w << 'x' << h << " one picture: error " << before << " -> " << after << ", " << denoiser->last_milliseconds() << " ms\n"; check(after < 0.2 * before, "one picture is cleaned");
    }
    { // A sequence gets better with time and follows what moves
        double first = 0, last = 0, grain = 0; for (int i = 0; i < 12; ++i) {
            Scene s = scene(320U, 200U, 2.0F * static_cast<float>(i), 20U + static_cast<unsigned>(i)); for (Float3& m : s.zero) m = {-2.0F, 0.0F, 0.0F}; std::vector<Float3> out(s.truth.size()), none(s.truth.size());
            DenoiseFrame f; f.width = f.outputWidth = 320U; f.height = f.outputHeight = 200U; f.color = s.grainy; f.diffuseAlbedo = s.albedo; f.specularAlbedo = none; f.normal = s.normal; f.roughness = s.rough; f.depth = s.depth; f.motion = s.zero; f.restart = i == 0;
            check(denoiser->denoise(f, out, 1.0F, &why), why.c_str()); last = error_of(out, s.truth); if (i == 0) { first = last; grain = error_of(s.grainy, s.truth); }
        }
        std::cout << "sequence: error " << grain << " -> " << first << " (first frame) -> " << last << " (twelfth), " << denoiser->last_milliseconds() << " ms\n"; check(first < 0.35 * grain && last < first, "a sequence is cleaned, better with time");
    }
    { // Enlarging, and what is refused
        const Scene s = scene(160U, 100U, 0.0F, 3U); std::vector<Float3> none(s.truth.size()), big(320U * 200U), wrong(5U);
        DenoiseFrame f; f.width = 160U; f.height = 100U; f.outputWidth = 320U; f.outputHeight = 200U; f.color = s.grainy; f.diffuseAlbedo = s.albedo; f.specularAlbedo = none; f.normal = s.normal; f.roughness = s.rough; f.depth = s.depth; f.motion = none; f.restart = true;
        check(denoiser->denoise(f, big, 1.0F, &why), why.c_str()); const Scene t = scene(320U, 200U, 0.0F, 3U); double sum = 0; for (const Float3& p : big) sum += p.x; check(std::isfinite(sum) && sum > 0.0, "an enlarged frame");
        check(!denoiser->denoise(f, wrong, 1.0F, &why), "a wrong output size"); f.jitterX = 0.7F; check(!denoiser->denoise(f, big, 1.0F, &why), "too much jitter"); f.jitterX = 0.0F; f.outputWidth = 640U; f.outputHeight = 400U; std::vector<Float3> huge(640U * 400U); check(!denoiser->denoise(f, huge, 1.0F, &why), "four times as large");
        check(!denoiser->denoise(DenoiseImages{160U, 100U, s.grainy, wrong, s.normal}, none, 0.0F, &why), "images of different sizes"); check(!denoiser->denoise(DenoiseImages{160U, 100U, s.grainy, s.albedo, s.normal}, none, std::numeric_limits<float>::quiet_NaN(), &why), "a broken exposure"); check(denoiser->denoise(DenoiseImages{160U, 100U, s.grainy, s.albedo, s.normal}, none, 0.0F, &why), "works again after refusals");
    }
    if (problems == 0) std::cout << "image denoiser tests passed\n"; return problems == 0 ? 0 : 1;
}
