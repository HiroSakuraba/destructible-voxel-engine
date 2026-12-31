#pragma once
// R3V beam store: what the GPU sees, and the CPU reference of the block binning and the per-pixel sum.
// Layouts mirror shaders/common/r3v_common.hlsli. DVE choices throughout (the article gives no layout).
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "dve/render/r3v_math.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace dve::r3v {

// One straight piece of a deterministic light path (a laser leg, a beamlet of a swept laser, one edge of a
// ribbon). 64 bytes: four float4.
struct BeamGpu {
    float start[3]; float width;        // metres; width is the Gaussian sigma w (>= 1 mm)
    float end[3];   float extinction;   // sigma_t along the beam (1/m): power at t is power * exp(-sigma_t t)
    float power[3]; float phaseG;       // W at the start, per colour, after every upstream Fresnel and Beer loss;
                                        // phaseG: Henyey-Greenstein g of the medium it travels through
    std::uint32_t partner;              // ribbon: index of the neighbouring edge + 1 (0: a lone beam)
    std::uint32_t group;                // light group (one per light or emitter): the field's channel
    std::uint32_t flags;                // 1 occluded at the end (hit a voxel), 2 entered from glass, 4 sweeping
    std::uint32_t source;               // stable id of the path this came from (for invalidation)
};
static_assert(sizeof(BeamGpu) == 64U);

// A camera-centred world window of field cells, grouped in 8^3 blocks; snaps to whole blocks so that moving
// the camera re-uses the field (same idea as SceneVoxelGridSettings::alignmentCells).
struct FieldWindow {
    double origin[3]{};                    // world position of cell (0,0,0)'s minimum corner, metres
    double cellMeters{0.125};
    std::array<std::uint32_t, 3> cells{128U, 64U, 128U};
    double blurCells{3.0};                 // R in cells (article: 3)
    [[nodiscard]] double radius() const noexcept { return blurCells * cellMeters; }
    [[nodiscard]] std::array<std::uint32_t, 3> blocks() const noexcept {
        return {(cells[0] + 7U) / 8U, (cells[1] + 7U) / 8U, (cells[2] + 7U) / 8U};
    }
    [[nodiscard]] std::uint32_t block_count() const noexcept { const auto b = blocks(); return b[0] * b[1] * b[2]; }
};

// Lower bound on the distance from a segment to an axis-aligned box: the segment is sampled at most half a
// box diagonal apart and the half step subtracted, so binning never misses a block.
inline double segment_box_distance_bound(Vec3 a, Vec3 b, Vec3 lo, Vec3 hi) noexcept {
    const Vec3 ab = b - a;
    const double len = length(ab), box = length(hi - lo);
    const int n = std::max(2, static_cast<int>(std::ceil(len / (0.5 * box))) + 1);
    double best = 1e300;
    for (int i = 0; i < n; ++i) {
        const Vec3 p = a + ab * (static_cast<double>(i) / (n - 1));
        const double dx = std::max({lo.x - p.x, 0.0, p.x - hi.x}), dy = std::max({lo.y - p.y, 0.0, p.y - hi.y}),
                     dz = std::max({lo.z - p.z, 0.0, p.z - hi.z});
        best = std::min(best, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    return std::max(0.0, best - 0.5 * len / (n - 1));
}

// CSR lists: blockFirst[b]..blockFirst[b+1] index into beamOfEntry. Every block closer than R (+4w) to a beam
// lists it, so any view-ray point inside the correction radius lies in a block that knows the beam (article:
// "each beam is stored in every block that is closer than 3 cells to it").
struct BlockLists {
    std::vector<std::uint32_t> blockFirst; // block_count + 1
    std::vector<std::uint32_t> beamOfEntry;
};
inline BlockLists bin_beams(const std::vector<BeamGpu>& beams, const FieldWindow& window) {
    const auto nb = window.blocks();
    const double blockMeters = 8.0 * window.cellMeters, R = window.radius();
    std::vector<std::vector<std::uint32_t>> per(window.block_count());
    for (std::uint32_t i = 0; i < beams.size(); ++i) {
        const BeamGpu& g = beams[i];
        const Vec3 a{g.start[0], g.start[1], g.start[2]}, b{g.end[0], g.end[1], g.end[2]};
        const double reach = R + 4.0 * g.width;
        int lo[3], hi[3];
        const double av[3] = {a.x, a.y, a.z}, bv[3] = {b.x, b.y, b.z};
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::max(0, static_cast<int>(std::floor((std::min(av[k], bv[k]) - reach - window.origin[k]) / blockMeters)));
            hi[k] = std::min(static_cast<int>(nb[k]) - 1, static_cast<int>(std::floor((std::max(av[k], bv[k]) + reach - window.origin[k]) / blockMeters)));
        }
        for (int z = lo[2]; z <= hi[2]; ++z)
            for (int y = lo[1]; y <= hi[1]; ++y)
                for (int x = lo[0]; x <= hi[0]; ++x) {
                    const Vec3 bl{window.origin[0] + x * blockMeters, window.origin[1] + y * blockMeters, window.origin[2] + z * blockMeters};
                    const Vec3 bh = bl + Vec3{blockMeters, blockMeters, blockMeters};
                    if (segment_box_distance_bound(a, b, bl, bh) < reach)
                        per[(static_cast<std::uint32_t>(z) * nb[1] + static_cast<std::uint32_t>(y)) * nb[0] + static_cast<std::uint32_t>(x)].push_back(i);
                }
    }
    BlockLists out;
    out.blockFirst.resize(per.size() + 1U, 0U);
    for (std::size_t k = 0; k < per.size(); ++k) out.blockFirst[k + 1U] = out.blockFirst[k] + static_cast<std::uint32_t>(per[k].size());
    out.beamOfEntry.reserve(out.blockFirst.back());
    for (const auto& list : per) out.beamOfEntry.insert(out.beamOfEntry.end(), list.begin(), list.end());
    return out;
}

// Henyey-Greenstein phase, normalised over the sphere (1/4pi at g = 0).
inline double hg_phase(double g, double cosTheta) noexcept {
    const double d = 1.0 + g * g - 2.0 * g * cosTheta;
    return (1.0 - g * g) / (4.0 * kPi * d * std::sqrt(d));
}

// Fluence a beam leaves at a point once scattered (isotropic first scatter, power taken at the foot of the
// perpendicular): sigma_s Phi theta / (4 pi) times falloff(h), where falloff is 1/h (truth) or K (the field).
inline double halo_fluence(const BeamGpu& g, int channel, double sigmaS, Vec3 p, const std::function<double(double)>& falloff) {
    const Vec3 a{g.start[0], g.start[1], g.start[2]}, b{g.end[0], g.end[1], g.end[2]};
    const Vec3 ab = b - a; const double L = length(ab); const Vec3 dir = ab * (1.0 / L);
    const double z = dot(p - a, dir);
    const double h = std::sqrt(std::max(dot(p - a, p - a) - z * z, 0.0) + g.width * g.width);
    const double phi = g.power[channel] * std::exp(-g.extinction * std::clamp(z, 0.0, L));
    return sigmaS * phi * subtended(h, z, L) / (4.0 * kPi) * falloff(h);
}

// One colour of R3V along a view ray [0, reach] against a set of beams, given a callback for the field
// (fluence built with K, as the grid stores it). Constant fog sigmaS, sigmaT. CPU reference of r3v_fog.hlsli,
// which walks blocks instead of looping over every beam.
struct PixelTerms { double field{}, correction{}, direct{}; };
inline PixelTerms integrate_pixel(Vec3 o, Vec3 v, double reach, const std::vector<BeamGpu>& beams, int channel, double sigmaS,
                                  double sigmaT, double R, double fieldStep, const std::function<double(Vec3)>& field) {
    PixelTerms out;
    // (1) The field, Simpson 3/8 panels (article). Radiance += sigma_s/(4 pi) * fluence * transmittance.
    const int panels = std::max(1, static_cast<int>(std::ceil(reach / (3.0 * fieldStep))));
    const double delta = reach / (3.0 * panels);
    auto f = [&](double s) { return sigmaS / (4.0 * kPi) * field(o + v * s) * std::exp(-sigmaT * s); };
    for (int k = 0; k < panels; ++k) {
        const double s = 3.0 * delta * k;
        out.field += simpson38(delta, f(s), f(s + delta), f(s + 2 * delta), f(s + 3 * delta));
    }
    for (const BeamGpu& g : beams) {
        const Vec3 a{g.start[0], g.start[1], g.start[2]}, b{g.end[0], g.end[1], g.end[2]};
        const Vec3 ab = b - a; const double L = length(ab); const Vec3 dir = ab * (1.0 / L);
        const ViewBeam vb = view_beam(o, v, a, dir);
        const double s0 = -vb.sClosest, s1 = reach - vb.sClosest; // view range relative to its closest point
        // (2) correction: A + B x fitted to the slowly varying amplitude at the two ends of |x| <= sqrt(R^2 - d^2)
        const double dd = std::sqrt(vb.d * vb.d + g.width * g.width);
        if (dd < R) {
            const double xl = std::sqrt(R * R - dd * dd);
            const double sa = std::max(vb.sinAlpha, 1e-9);
            const double sl0 = std::max(s0, -xl / sa), sl1 = std::min(s1, xl / sa);
            if (sl1 > sl0) {
                auto amp = [&](double s) {
                    const Vec3 p = o + v * (vb.sClosest + s);
                    const double z = dot(p - a, dir);
                    const double h = std::sqrt(std::max(dot(p - a, p - a) - z * z, 0.0) + g.width * g.width);
                    const double phi = g.power[channel] * std::exp(-g.extinction * std::clamp(z, 0.0, L));
                    return sigmaS / (4.0 * kPi) * sigmaS * phi * subtended(h, z, L) / (4.0 * kPi) * std::exp(-sigmaT * (vb.sClosest + s));
                };
                // A + B x through the amplitude at the point of the range nearest the closest approach (where
                // 1/h - K is largest) with the chord slope. Fitting through the two window ends instead (the
                // obvious reading of the article) biases by ~1% because theta drops like h near a beam.
                const double x0 = sl0 * vb.sinAlpha, x1 = sl1 * vb.sinAlpha, sc = std::clamp(0.0, sl0, sl1), xc = sc * vb.sinAlpha;
                const double B = (x1 - x0) > 1e-12 ? (amp(sl1) - amp(sl0)) / (x1 - x0) : 0.0, A = amp(sc) - B * xc;
                out.correction += correction_along_view(vb.d, static_cast<double>(g.width), vb.sinAlpha, sl0, sl1, A, B, R);
            }
        }
        // (3) the beam itself, only beside the segment: t = tClosest + s cos(alpha) in [0, L]
        double c0 = s0, c1 = s1;
        if (std::abs(vb.cosAlpha) > 1e-9) {
            double ta = (0.0 - vb.tClosest) / vb.cosAlpha, tb = (L - vb.tClosest) / vb.cosAlpha;
            if (ta > tb) std::swap(ta, tb);
            c0 = std::max(c0, ta); c1 = std::min(c1, tb);
        } else if (vb.tClosest < 0.0 || vb.tClosest > L) {
            c1 = c0;
        }
        if (c1 > c0) {
            const double tMid = std::clamp(vb.tClosest + 0.5 * (c0 + c1) * vb.cosAlpha, 0.0, L);
            const double phi = g.power[channel] * std::exp(-g.extinction * tMid);
            const double T = std::exp(-sigmaT * (vb.sClosest + 0.5 * (c0 + c1)));
            const double phase = hg_phase(g.phaseG, -vb.cosAlpha); // beam travel against the way to the eye
            out.direct += sigmaS * phi * T * phase * beam_crossing(vb.d, static_cast<double>(g.width), vb.sinAlpha, c0, c1);
        }
    }
    return out;
}

// Bytes of the default layout (the plan's memory estimates use this).
struct Footprint { std::uint64_t field, blockTable, entries, beams; };
inline Footprint footprint(const FieldWindow& w, std::uint32_t channels, std::uint32_t maxBeams, std::uint32_t maxEntries) noexcept {
    const std::uint64_t cells = static_cast<std::uint64_t>(w.cells[0]) * w.cells[1] * w.cells[2];
    return {cells * 8ULL * (channels > 0U ? channels : 1U), // RGBA16F per channel
            (w.block_count() + 1ULL) * 4ULL, maxEntries * 4ULL, maxBeams * 64ULL};
}

} // namespace dve::r3v
