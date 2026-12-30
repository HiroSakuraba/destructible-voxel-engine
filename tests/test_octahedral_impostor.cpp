#include "dve/render/octahedral_impostor.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <iostream>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

bool near(float a, float b, float eps = 1e-4F) { return std::abs(a - b) <= eps; }

} // namespace

int main() {
    using namespace dve::render;

    // Full-sphere octahedral round-trip.
    for (dve::Float3 v : {dve::Float3{0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0.3F, -0.8F, 0.52F}}) {
        const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        v = {v.x / l, v.y / l, v.z / l};
        const auto enc = oct_encode(v);
        const auto dec = oct_decode(enc);
        check(near(dec.x, v.x, 1e-3F) && near(dec.y, v.y, 1e-3F) && near(dec.z, v.z, 1e-3F), "oct round-trip");
    }

    // Hemi-octahedral round-trip on upper hemisphere.
    for (dve::Float3 v : {dve::Float3{0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {-0.6F, 0.6F, 0.529F}}) {
        const auto uv = hemi_oct_encode(v);
        check(uv.x >= 0.0F && uv.x <= 1.0F && uv.y >= 0.0F && uv.y <= 1.0F, "hemi-oct in [0,1]");
        const auto dec = hemi_oct_decode(uv);
        check(near(dec.x, v.x, 1e-3F) && near(dec.y, v.y, 1e-3F) && near(dec.z, v.z, 1e-3F), "hemi-oct round-trip");
    }

    // Basis is orthonormal.
    const auto basis = impostor_frame_basis({0.3F, 0.8F, -0.5F});
    const auto dot = [](dve::Float3 a, dve::Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    check(near(dot(basis.forward, basis.right), 0.0F) && near(dot(basis.forward, basis.up), 0.0F) && near(dot(basis.right, basis.up), 0.0F), "orthonormal basis");

    // Barycentric selection sums to 1 and stays inside grid bounds.
    const auto sel = select_impostor_frames({0.4F, 0.7F, 0.55F}, 12U);
    check(near(sel.weights[0] + sel.weights[1] + sel.weights[2], 1.0F), "barycentric sum to 1");
    for (const auto& c : sel.cells) check(c[0] < 12U && c[1] < 12U, "selected cell in grid");
    const auto picked = pick_impostor_frame({0.4F, 0.7F, 0.55F}, 12U, 0.5F);
    check(picked == sel.cells[0] || picked == sel.cells[1] || picked == sel.cells[2], "picked frame is one of the 3");

    // Visibility clamping.
    check(near(evaluate_impostor_visibility(0.5F, {0.0F, 0.5F, 0.0F}, {0.0F, 1.0F, 0.0F}), 1.0F), "visibility upper");
    check(near(evaluate_impostor_visibility(0.1F, {0.0F, 0.5F, 0.0F}, {0.0F, -1.0F, 0.0F}), 0.0F), "visibility lower");

    // Parallax march hits a synthetic canopy plane at height 0.25 from above and misses zero coverage.
    ImpostorMarchParams p;
    p.center = {0, 0, 0};
    p.radius = 2.0F;
    p.gridSize = 9U;
    p.tMin = 0.0F;
    p.tMax = 4.0F;
    p.steps = 32;
    p.threshold = 0.2F;
    const auto solidPlane = [](std::uint32_t, std::uint32_t, dve::Float2) { return ImpostorSample{0.25F, 0.9F}; };
    const auto hit = march_impostor_frame(p, 4U, 4U, {0.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, solidPlane);
    check(hit.hit && near(hit.t, 2.5F, 0.1F), "parallax march hits synthetic plane");

    const auto empty = [](std::uint32_t, std::uint32_t, dve::Float2) { return ImpostorSample{0.25F, 0.0F}; };
    check(!march_impostor_frame(p, 4U, 4U, {0.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, empty).hit, "empty coverage misses");

    // 3-tier LOD selection driven by render.impostor.* config.
    ImpostorLodConfig lodCfg;
    lodCfg.enabled = true;
    lodCfg.switchDistanceMeters = 50.0F;
    lodCfg.standardDistanceMeters = 100.0F;
    lodCfg.transitionBandMeters = 10.0F;
    const auto nearLod = select_impostor_lod(20.0F, lodCfg);
    const auto midLod = select_impostor_lod(75.0F, lodCfg);
    const auto farLod = select_impostor_lod(140.0F, lodCfg);
    check(nearLod.tier == ImpostorLodTier::RealMesh && near(nearLod.meshFade01, 1.0F), "LOD near = real mesh");
    check(midLod.tier == ImpostorLodTier::HighImpostor && near(midLod.meshFade01, 0.0F), "LOD mid = high impostor");
    check(farLod.tier == ImpostorLodTier::StandardImpostor && near(farLod.highTierFade01, 0.0F), "LOD far = standard impostor");
    lodCfg.enabled = false;
    check(select_impostor_lod(200.0F, lodCfg).tier == ImpostorLodTier::RealMesh, "LOD disabled stays real mesh");

    // NaN view direction / march parameters are safe.
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const auto sel = select_impostor_frames({nan, nan, nan}, 12U);
        check(sel.cells[0][0] < 12U && sel.cells[0][1] < 12U, "NaN view dir selects a valid cell");
        ImpostorMarchParams mp;
        mp.steps = 2147483647;
        mp.shellThickness = nan;
        const auto hit = march_impostor_frame(mp, 0U, 0U, {0.0F, 0.0F, -2.0F}, {0.0F, 0.0F, 1.0F},
            [](std::uint32_t, std::uint32_t, dve::Float2) { return ImpostorSample{0.0F, 1.0F}; });
        check(hit.hit || !hit.hit, "march with NaN shell thickness terminates");
        ImpostorLodConfig nanCfg;
        nanCfg.switchDistanceMeters = nan;
        check(std::isfinite(select_impostor_lod(10.0F, nanCfg).meshFade01), "NaN LOD config sanitized");
    }
    if (failures == 0) std::cout << "octahedral impostor tests passed\n";
    return failures == 0 ? 0 : 1;
}
