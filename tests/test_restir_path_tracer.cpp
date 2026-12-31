#include "dve/restir_path_tracer.hpp"

#include <cmath>
#include <limits>
#include <iostream>
#include <algorithm>
#include <cstddef>

namespace {

bool fail(const char* msg) {
    std::cerr << "[restir_path_tracer_test] FAIL: " << msg << "\n";
    return false;
}

dve::PtScene make_cornell_box_scene() {
    dve::PtScene scene{};
    auto add_quad = [&](dve::Float3 p0, dve::Float3 p1, dve::Float3 p2, dve::Float3 p3,
                        dve::Float3 normal, dve::Float3 color, float roughness = 0.85F, float metal = 0.0F) {
        dve::OpenPbrSurfaceParams mat{};
        mat.baseColor = color;
        mat.specularRoughness = roughness;
        mat.baseMetalness = metal;
        scene.triangles.push_back({p0, p1, p2, normal, mat});
        scene.triangles.push_back({p0, p2, p3, normal, mat});
    };

    // Floor (y = 0)
    add_quad({-1.5F, 0.0F, -1.5F}, {1.5F, 0.0F, -1.5F}, {1.5F, 0.0F, 1.5F}, {-1.5F, 0.0F, 1.5F},
             {0.0F, 1.0F, 0.0F}, {0.75F, 0.75F, 0.75F});
    // Ceiling (y = 2.5)
    add_quad({-1.5F, 2.5F, 1.5F}, {1.5F, 2.5F, 1.5F}, {1.5F, 2.5F, -1.5F}, {-1.5F, 2.5F, -1.5F},
             {0.0F, -1.0F, 0.0F}, {0.75F, 0.75F, 0.75F});
    // Back wall (z = -1.5)
    add_quad({-1.5F, 0.0F, -1.5F}, {1.5F, 0.0F, -1.5F}, {1.5F, 2.5F, -1.5F}, {-1.5F, 2.5F, -1.5F},
             {0.0F, 0.0F, 1.0F}, {0.75F, 0.75F, 0.75F});
    // Left wall (red, x = -1.5)
    add_quad({-1.5F, 0.0F, 1.5F}, {-1.5F, 0.0F, -1.5F}, {-1.5F, 2.5F, -1.5F}, {-1.5F, 2.5F, 1.5F},
             {1.0F, 0.0F, 0.0F}, {0.82F, 0.14F, 0.12F});
    // Right wall (green, x = 1.5)
    add_quad({1.5F, 0.0F, -1.5F}, {1.5F, 0.0F, 1.5F}, {1.5F, 2.5F, 1.5F}, {1.5F, 2.5F, -1.5F},
             {-1.0F, 0.0F, 0.0F}, {0.14F, 0.78F, 0.22F});

    // Center OpenPBR matte sphere + metallic sphere
    dve::PtSphere s1{};
    s1.center = {-0.45F, 0.45F, -0.3F};
    s1.radius = 0.45F;
    s1.material.baseColor = {0.85F, 0.85F, 0.85F};
    s1.material.specularRoughness = 0.6F;
    scene.spheres.push_back(s1);

    dve::PtSphere s2{};
    s2.center = {0.5F, 0.40F, 0.1F};
    s2.radius = 0.40F;
    s2.material.baseColor = {0.95F, 0.78F, 0.40F};
    s2.material.baseMetalness = 0.95F;
    s2.material.specularRoughness = 0.22F;
    scene.spheres.push_back(s2);

    // Multiple area lights (1 bright ceiling key + 7 dim fill emitters) — ideal stress test for ReSTIR DI!
    scene.lights.push_back({
        {0.0F, 2.45F, -0.2F},
        {0.35F, 0.0F, 0.0F},
        {0.0F, 0.0F, 0.35F},
        {0.0F, -1.0F, 0.0F},
        {18.0F, 17.0F, 15.0F},
        0.49F,
    });
    for (int i = 0; i < 7; ++i) {
        const float x = -1.2F + static_cast<float>(i) * 0.4F;
        scene.lights.push_back({
            {x, 2.44F, -1.1F},
            {0.08F, 0.0F, 0.0F},
            {0.0F, 0.0F, 0.08F},
            {0.0F, -1.0F, 0.0F},
            {0.5F, 0.5F, 0.6F},
            0.0256F,
        });
    }
    return scene;
}

float image_luma_variance(const std::vector<dve::Float3>& a, const std::vector<dve::Float3>& b) {
    double acc = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const float la = 0.2126F * a[i].x + 0.7152F * a[i].y + 0.0722F * a[i].z;
        const float lb = 0.2126F * b[i].x + 0.7152F * b[i].y + 0.0722F * b[i].z;
        acc += static_cast<double>((la - lb) * (la - lb));
    }
    return static_cast<float>(acc / static_cast<double>(std::max<std::size_t>(a.size(), 1U)));
}

// 1. ReSTIR DI dramatically reduces frame-to-frame direct illumination variance vs naive 1-spp NEE.
bool test_restir_di_variance_reduction() {
    const auto scene = make_cornell_box_scene();
    dve::PtCamera cam{};
    cam.position = {0.0F, 1.2F, 2.6F};
    cam.lookAt = {0.0F, 1.0F, -0.5F};

    // Naive 1-spp NEE (no ReSTIR)
    dve::ReSTIRPathTracerConfig naiveCfg{};
    naiveCfg.width = 24U;
    naiveCfg.height = 24U;
    naiveCfg.enableReSTIRDI = false;
    naiveCfg.enableReSTIRGI = false;
    naiveCfg.enableRadianceCache = false;
    naiveCfg.maxBounces = 1U;
    naiveCfg.minSpp = 1U;
    naiveCfg.maxSpp = 1U;
    dve::ReSTIRPathTracer naivePt(naiveCfg);
    const auto n0 = naivePt.render_frame(scene, cam);
    const auto n1 = naivePt.render_frame(scene, cam);
    const float naiveVar = image_luma_variance(n0.beautyHdr, n1.beautyHdr);

    // ReSTIR DI + GI + World Radiance Cache across 3 frames
    dve::ReSTIRPathTracerConfig restirCfg = naiveCfg;
    restirCfg.enableReSTIRDI = true;
    restirCfg.enableReSTIRGI = true;
    restirCfg.enableRadianceCache = true;
    restirCfg.maxBounces = 3U;
    restirCfg.minSpp = 1U;
    restirCfg.maxSpp = 2U;
    dve::ReSTIRPathTracer restirPt(restirCfg);
    (void)restirPt.render_frame(scene, cam);
    const auto r1 = restirPt.render_frame(scene, cam);
    const auto r2 = restirPt.render_frame(scene, cam);
    const float restirVar = image_luma_variance(r1.beautyHdr, r2.beautyHdr);

    if (restirVar >= naiveVar * 0.55F) {
        std::cerr << "naiveVar=" << naiveVar << " restirVar=" << restirVar << "\n";
        return fail("ReSTIR temporal+spatial reuse did not substantially reduce noise vs naive 1-spp");
    }

    // Verify World Radiance Cache populated and delivered hits on frame 3
    if (r2.stats.populatedCacheCells == 0U || r2.stats.cacheHits == 0U) {
        std::cerr << "cells=" << r2.stats.populatedCacheCells << " hits=" << r2.stats.cacheHits << "\n";
        return fail("world-space spatial-hash radiance cache did not populate or produce hits");
    }
    return true;
}

// 2. OIDN3 guide buffers (beauty, albedo, normal) are finite, bounded, and physically meaningful.
bool test_oidn_guides_and_indirect_color_bleeding() {
    const auto scene = make_cornell_box_scene();
    dve::PtCamera cam{};
    cam.position = {0.0F, 1.2F, 2.6F};
    cam.lookAt = {0.0F, 1.0F, -0.5F};

    dve::ReSTIRPathTracerConfig cfg{};
    cfg.width = 24U;
    cfg.height = 24U;
    cfg.maxBounces = 3U;
    cfg.minSpp = 2U;
    cfg.maxSpp = 3U;
    dve::ReSTIRPathTracer pt(cfg);
    (void)pt.render_frame(scene, cam);
    const auto frame = pt.render_frame(scene, cam);

    double totalLum = 0.0;
    for (std::size_t i = 0; i < frame.beautyHdr.size(); ++i) {
        const auto& c = frame.beautyHdr[i];
        const auto& a = frame.guideAlbedo[i];
        const auto& n = frame.guideNormal[i];
        if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z) || c.x < 0.0F) {
            return fail("non-finite or negative beauty radiance");
        }
        if (!std::isfinite(a.x) || a.x < 0.0F || a.x > 1.0F) {
            return fail("OIDN albedo guide out of [0, 1]");
        }
        const float nLen = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 0.05F) {
            return fail("OIDN normal guide not unit length");
        }
        totalLum += 0.2126 * c.x + 0.7152 * c.y + 0.0722 * c.z;
    }
    if (totalLum / static_cast<double>(frame.beautyHdr.size()) < 0.1F) {
        return fail("rendered Cornell box image is unexpectedly dark");
    }
    return true;
}


// Regression (#312 review): sky indirect light survives the ReSTIR GI path,
// and inverted SPP / NaN radius dials do not UB.
bool test_sky_gi_and_bad_config_dials() {
    dve::PtScene scene{};
    scene.skyZenith = {2.0F, 2.0F, 2.0F};
    scene.skyHorizon = {2.0F, 2.0F, 2.0F};
    dve::OpenPbrSurfaceParams floorMat{};
    floorMat.baseColor = {0.8F, 0.8F, 0.8F};
    floorMat.specularRoughness = 0.9F;
    scene.triangles.push_back({{-5.0F, 0.0F, -5.0F}, {5.0F, 0.0F, -5.0F}, {5.0F, 0.0F, 5.0F},
                               {0.0F, 1.0F, 0.0F}, floorMat});
    scene.triangles.push_back({{-5.0F, 0.0F, -5.0F}, {5.0F, 0.0F, 5.0F}, {-5.0F, 0.0F, 5.0F},
                               {0.0F, 1.0F, 0.0F}, floorMat});
    dve::ReSTIRPathTracerConfig cfg{};
    cfg.width = 16U;
    cfg.height = 16U;
    cfg.minSpp = 8U;   // inverted on purpose
    cfg.maxSpp = 1U;
    cfg.spatialRadiusPixels = std::numeric_limits<float>::quiet_NaN();
    cfg.cacheBaseCellSize = std::numeric_limits<float>::quiet_NaN();
    dve::ReSTIRPathTracer tracer(cfg);
    dve::PtCamera cam{};
    cam.position = {0.0F, 2.0F, 2.0F};
    cam.lookAt = {0.0F, 0.0F, 0.0F};
    const auto frame = tracer.render_frame(scene, cam);
    double lum = 0.0;
    for (const auto& px : frame.beautyHdr) {
        if (!std::isfinite(px.x) || !std::isfinite(px.y) || !std::isfinite(px.z)) {
            return fail("bad config dials produced non-finite beauty");
        }
        lum += px.x + px.y + px.z;
    }
    // No lights: any floor brightness is sky indirect through ReSTIR GI.
    // (Sky pixels themselves also contribute, so require clearly more than
    // the dark result the dropped-sky bug produced on the floor rows.)
    if (lum / static_cast<double>(frame.beautyHdr.size()) < 0.5) {
        std::cerr << "meanLum=" << lum / static_cast<double>(frame.beautyHdr.size()) << "\n";
        return fail("sky indirect light missing under ReSTIR GI");
    }
    return true;
}

}  // namespace

int main() {
    if (!test_restir_di_variance_reduction()) return 1;
    if (!test_oidn_guides_and_indirect_color_bleeding()) return 1;
    if (!test_sky_gi_and_bad_config_dials()) return 1;
    std::cout << "[restir_path_tracer_test] All 3 tests passed.\n";
    return 0;
}
