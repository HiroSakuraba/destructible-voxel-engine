// Tests for the R3V closed forms and the CPU reference of the per-pixel sum. Build:
//   c++ -std=c++20 -O2 -I include tests/test_r3v.cpp -o test_r3v && ./test_r3v
#include "dve/render/optical_scene.hpp"
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "dve/render/r3v_beams.hpp"
#include "dve/render/r3v_math.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

using namespace dve::r3v;
static int failures = 0;
static void check(bool ok, const char* what, double got, double want) {
    std::printf("%s %-46s got %.9g want %.9g\n", ok ? "ok  " : "FAIL", what, got, want);
    if (!ok) ++failures;
}
static double quad(const std::function<double(double)>& f, double a, double b, int n = 200000) {
    double s = 0, h = (b - a) / n; // composite Simpson
    for (int i = 0; i <= n; ++i) s += f(a + i * h) * (i == 0 || i == n ? 1 : (i % 2 ? 4 : 2));
    return s * h / 3;
}

int main() {
    using dve::render::spectral_index;
    const float spread=spectral_index(1.52F,486.13F)-spectral_index(1.52F,656.27F);
    check(std::abs(spread-.52F/60)<1.e-6,"Cauchy F-C spread",spread,.52/60);
    check(spectral_index(1.7F,0)==1.7F,"broadband unchanged",spectral_index(1.7F,0),1.7);
    const double along = correction_along_view(0., 0.01, 0., 0., 2., 1., 0., 0.375);
    const double expected = 2.0 * (100.0 - kernel(0.01, 0.375));
    check(std::abs(along - expected) < 1.e-9, "parallel correction", along, expected);
    {
        using namespace dve;
        using namespace dve::render;
        VoxelObject slab{1};
        (void)slab.set_voxel({0,0,0}, 1);
        std::array<VoxelMaterialDefinition, 2> materials{};
        const VoxelReferenceInstance object{1, &slab, {}, materials, true, {1,1,1}};
        std::vector<LightPathSegment> legs;
        LightPathSettings settings;
        settings.maximumDistance = 10;
        settings.context = &legs;
        settings.segment = [](void* dst, const LightPathSegment& leg) {
            static_cast<std::vector<LightPathSegment>*>(dst)->push_back(leg);
        };
        const auto trace = [&] {
            legs.clear();
            const OpticalScene scene(std::span(&object, 1), {}, 1);
            return follow_light_transmitted(scene, {-1,0.2F,0.5F}, {1,0.2F,0}, settings);
        };
        const auto wall = trace();
        check(wall.landed && legs.size()==1 && legs[0].distance < 1.1F, "opaque voxel terminates beam", legs.size(), 1);
        materials[1].transmission = 1;
        materials[1].indexOfRefraction = 1.5F;
        settings.reflection=[](void* ctx,const LightPathSegment& leg) {
            static_cast<std::vector<LightPathSegment>*>(ctx)->push_back(leg);
        };
        (void)trace();
        check(legs.size()==4 && legs[1].direction.x<0 && legs[1].throughput.x>.03F &&
              legs[1].throughput.x<.06F, "air-side Fresnel branch", legs.size(),4);
        settings.reflection=nullptr;
        settings.iorOffset=.012F;
        (void)trace();
        const auto blue=legs.at(1).direction.y;
        settings.iorOffset=0;
        const auto glass = trace();
        check(blue<legs.at(1).direction.y,"short wavelength bends more",blue,legs.at(1).direction.y);
        check(glass.refractions == 2 && legs.size()==3 && legs[0].air && !legs[1].air && legs[2].air &&
              legs[1].direction.y < legs[0].direction.y && legs[2].throughput.x < 1 && legs[2].throughput.x > 0,
              "air / refracted glass / attenuated exit", legs.size(), 3);
        (void)slab.set_voxel({0,0,0}, 0);
        const auto open = trace();
        check(!open.landed && legs.size()==1 && legs[0].distance == 10, "removed voxel restores full beam", legs.size(), 1);
    }
    const double R = 0.375; // 3 cells of 12.5 cm
    // Kernel: value, slope, disc energy
    check(std::abs(kernel(R * (1 - 1e-12), R) - 1 / R) < 1e-9, "K(R-) == 1/R", kernel(R * (1 - 1e-12), R), 1 / R);
    const double eps = 1e-6, slope = (kernel(R, R) - kernel(R - eps, R)) / eps;
    check(std::abs(slope + 1 / (R * R)) < 1e-3, "K'(R) == -1/R^2", slope, -1 / (R * R));
    const double disc = quad([&](double h) { return kernel(h, R) * 2 * kPi * h; }, 0, R);
    check(std::abs(disc - 2 * kPi * R) < 1e-9, "disc energy of K == 2 pi R", disc, 2 * kPi * R);
    // F0 / F1 against quadrature, x clamped to the window
    for (double d : {0.01, 0.1, 0.3}) {
        const double xl = std::sqrt(R * R - d * d), x0 = -0.7 * xl, x1 = 0.9 * xl;
        auto g = [&](double x) { const double h = std::sqrt(d * d + x * x); return 1 / h - kernel(h, R); };
        const double n0 = quad(g, x0, x1), n1 = quad([&](double x) { return x * g(x); }, x0, x1);
        const double c0 = correction_f0(x1, d, R) - correction_f0(x0, d, R), c1 = correction_f1(x1, d, R) - correction_f1(x0, d, R);
        check(std::abs(c0 - n0) < 1e-7 * std::max(1.0, std::abs(n0)), "F0 vs quadrature", c0, n0);
        check(std::abs(c1 - n1) < 1e-7 * std::max(1.0, std::abs(n1)), "F1 vs quadrature", c1, n1);
    }
    // correction_along_view clamps: a long view span equals the integral over the window only
    {
        const double d = 0.12, sa = 0.5, w = 0.0;
        const double got = correction_along_view(d, w, sa, -50.0, 50.0, 1.0, 0.0, R);
        const double xl = std::sqrt(R * R - d * d);
        const double want = quad([&](double x) { const double h = std::sqrt(d * d + x * x); return 1 / h - kernel(h, R); }, -xl, xl) / sa;
        check(std::abs(got - want) < 1e-7, "correction clamps to |x| <= sqrt(R^2-d^2)", got, want);
        // near-parallel: continuous into the exact limit
        const double lim = correction_along_view(d, w, 1e-9, 0.0, 0.5, 1.0, 0.0, R);
        const double small = correction_along_view(d, w, 1e-3, 0.0, 0.5, 1.0, 0.0, R);
        const double h = d; check(std::abs(lim - (1 / h - kernel(h, R)) * 0.5) < 1e-9, "parallel limit", lim, (1 / h - kernel(h, R)) * 0.5);
        check(std::abs(small - lim) < 2e-4 * std::abs(lim), "sin(alpha)=1e-3 ~ parallel limit", small, lim);
    }
    // Beam crossing: erf form vs quadrature, full crossing, parallel limit
    {
        const double w = 0.004, d = 0.003, sa = 0.6, s0 = -0.01, s1 = 0.02;
        const double want = quad([&](double s) { const double x = s * sa; return std::exp(-(d * d + x * x) / (2 * w * w)) / (2 * kPi * w * w); }, s0, s1);
        check(std::abs(beam_crossing(d, w, sa, s0, s1) - want) < 1e-5 * want, "beam erf integral", beam_crossing(d, w, sa, s0, s1), want);
        const double full = beam_crossing(d, w, sa, -10.0, 10.0), fw = std::exp(-d * d / (2 * w * w)) / (std::sqrt(2 * kPi) * w * sa);
        check(std::abs(full - fw) < 1e-6 * fw, "full crossing closed form", full, fw);
        const double par = beam_crossing(d, w, 0.0, 0.0, 0.3), pw = std::exp(-d * d / (2 * w * w)) / (2 * kPi * w * w) * 0.3;
        check(std::abs(par - pw) < 1e-9 * pw, "beam parallel limit", par, pw);
    }
    // Ribbon profile: average of a 1D Gaussian, order-independent, d1 == d2 finite
    {
        const double w = 0.01, d1 = 0.02, d2 = -0.015;
        const double want = quad([&](double c) { return std::exp(-c * c / (2 * w * w)) / (std::sqrt(2 * kPi) * w); }, d2, d1) / (d1 - d2);
        check(std::abs(ribbon_profile(d1, d2, w) - want) < 1e-6 * want, "ribbon average", ribbon_profile(d1, d2, w), want);
        check(std::abs(ribbon_profile(d2, d1, w) - want) < 1e-6 * want, "ribbon swapped order", ribbon_profile(d2, d1, w), want);
        const double same = ribbon_profile(0.005, 0.005, w), g = std::exp(-0.005 * 0.005 / (2 * w * w)) / (std::sqrt(2 * kPi) * w);
        check(std::abs(same - g) < 1e-9, "ribbon d1 == d2", same, g);
    }
    // Simpson 3/8 is exact for cubics
    {
        auto p = [](double t) { return 2 - t + 0.5 * t * t - 0.3 * t * t * t; };
        const double D = 0.4, got = simpson38(D, p(0), p(D), p(2 * D), p(3 * D));
        const double want = 2 * 1.2 - 0.5 * 1.44 + 0.5 / 3 * 1.728 - 0.3 / 4 * 2.0736;
        check(std::abs(got - want) < 1e-12, "Simpson 3/8 exact on a cubic", got, want);
    }
    // The split end to end: field from K (exact, no voxels) + correction == brute-force 1/h halo, for one long
    // beam crossed by a view ray, no fog extinction.
    {
        BeamGpu g{}; g.start[0] = -20; g.start[1] = 0; g.start[2] = 0; g.end[0] = 20; g.end[1] = 0; g.end[2] = 0;
        g.width = 0.002F; g.power[0] = 1.0F; g.phaseG = 0.0F;
        const std::vector<BeamGpu> beams{g};
        const double sigmaS = 0.05;
        for (double off : {0.1, 0.01}) for (double tilt : {1.0, 0.3, 0.05}) {
            const Vec3 o{0.3, off, -3.0}; Vec3 v{tilt, 0.0, 1.0}; v = v * (1.0 / length(v));
            auto fieldK = [&](Vec3 p) { return halo_fluence(g, 0, sigmaS, p, [&](double h) { return kernel(h, R); }); };
            const PixelTerms t = integrate_pixel(o, v, 6.0, beams, 0, sigmaS, 0.0, R, 0.002, fieldK);
            const double truth = quad([&](double s) { return sigmaS / (4 * kPi) * halo_fluence(g, 0, sigmaS, o + v * s, [](double h) { return 1 / h; }); }, 0, 6.0, 400000);
            const double gridOnly = t.field;
            check(std::abs(t.field + t.correction - truth) < 2e-3 * truth, "field(K) + correction == 1/h halo", t.field + t.correction, truth);
            std::printf("      offset %.2f m, tilt %.2f: grid alone is off by %+.1f%%, R3V by %+.3f%%\n", off, tilt, 100.0 * (gridOnly - truth) / truth, 100.0 * (t.field + t.correction - truth) / truth);
        }
    }
    // Binning: every block within R of a beam lists it
    {
        FieldWindow win; win.cells = {64U, 32U, 64U};
        BeamGpu g{}; g.start[0] = 1.1F; g.start[1] = 2.0F; g.start[2] = 0.7F; g.end[0] = 6.3F; g.end[1] = 2.6F; g.end[2] = 5.9F; g.width = 0.002F;
        const BlockLists lists = bin_beams({g}, win);
        const auto nb = win.blocks(); const double bm = 8 * win.cellMeters; int missed = 0, listed = 0;
        for (std::uint32_t z = 0; z < nb[2]; ++z) for (std::uint32_t y = 0; y < nb[1]; ++y) for (std::uint32_t x = 0; x < nb[0]; ++x) {
            const std::uint32_t b = (z * nb[1] + y) * nb[0] + x; const bool has = lists.blockFirst[b + 1] > lists.blockFirst[b]; listed += has;
            for (int k = 0; k < 64 && !has; ++k) { // random points in the block within R of the segment must not exist
                const Vec3 p{(x + ((k * 37) % 64) / 64.0) * bm, (y + ((k * 11) % 64) / 64.0) * bm, (z + ((k * 23) % 64) / 64.0) * bm};
                const Vec3 a{g.start[0], g.start[1], g.start[2]}, e{g.end[0], g.end[1], g.end[2]}; const Vec3 ab = e - a;
                const double t = std::clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0);
                if (length(p - (a + ab * t)) < win.radius()) ++missed;
            }
        }
        check(missed == 0, "binning misses no block within R", missed, 0);
        std::printf("      %d of %u blocks list the beam\n", listed, win.block_count());
    }
    const Footprint fp = footprint(FieldWindow{}, 1U, 4096U, 65536U);
    std::printf("footprint (default window, 1 channel): field %.2f MiB, blocks %.1f KiB, entries %.0f KiB, beams %.0f KiB\n",
                fp.field / 1048576.0, fp.blockTable / 1024.0, fp.entries / 1024.0, fp.beams / 1024.0);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
