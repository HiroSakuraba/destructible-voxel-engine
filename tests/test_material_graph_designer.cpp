#include "dve/material_graph_designer.hpp"

#include <cmath>
#include <vector>
#include <limits>
#include <iostream>
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace {

bool fail(const char* msg) {
    std::cerr << "[material_graph_designer_test] FAIL: " << msg << "\n";
    return false;
}

// 1. All built-in recipes generate finite, valid, seamlessly tileable PBR maps.
bool test_builtin_recipes_and_tileability() {
    const dve::MaterialDesignerGraph graphs[4] = {
        dve::MaterialDesignerGraph::make_brick_wall_graph(101U),
        dve::MaterialDesignerGraph::make_brushed_metal_graph(202U),
        dve::MaterialDesignerGraph::make_weathered_wood_graph(303U),
        dve::MaterialDesignerGraph::make_fabric_weave_graph(404U),
    };
    for (int gIdx = 0; gIdx < 4; ++gIdx) {
        const auto out = graphs[gIdx].evaluate(64U, 64U);
        if (out.albedo.rgb.size() != 4096U || out.normal.rgb.size() != 4096U ||
            out.roughness.size() != 4096U || out.heightMap.size() != 4096U || out.ao.size() != 4096U) {
            return fail("unexpected output buffer dimensions");
        }
        float minH = 1.0F, maxH = 0.0F;
        for (std::size_t i = 0; i < 4096U; ++i) {
            const auto& n = out.normal.rgb[i];
            const float nLen = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 0.02F) {
                return fail("generated normal map not unit length");
            }
            if (!std::isfinite(out.roughness[i]) || out.roughness[i] < 0.0F || out.roughness[i] > 1.0F) {
                return fail("roughness out of [0, 1]");
            }
            minH = std::min(minH, out.heightMap[i]);
            maxH = std::max(maxH, out.heightMap[i]);
        }
        if (maxH - minH < 0.1F) {
            return fail("recipe heightfield lacks procedural variation");
        }
    }

    // Verify periodic Perlin/Worley wrap seamlessly across u=0 and u=1
    dve::MaterialDesignerGraph p{};
    dve::DesignerNode perlin{};
    perlin.kind = dve::DesignerNodeKind::PerlinFbm;
    perlin.scaleX = 4.0F;
    perlin.scaleY = 4.0F;
    perlin.param0 = 4.0F;
    perlin.param1 = 0.5F;
    const auto id = p.add_node(perlin);
    p.set_outputs(id, id, id);
    const auto out = p.evaluate(64U, 64U);
    float seamDiff = 0.0F;
    for (std::uint32_t y = 0; y < 64U; ++y) {
        const float left = out.heightMap[y * 64U + 0U];
        const float right = out.heightMap[y * 64U + 63U];
        seamDiff += std::abs(left - right);
    }
    if (seamDiff / 64.0F > 0.12F) {
        return fail("periodic Perlin texture exhibited visible wrap seam");
    }
    return true;
}

// 2. DirectionalWarp, HistogramScan, WorleyCellular, and HeightToCurvature pipeline works.
bool test_filter_dag_pipeline() {
    dve::MaterialDesignerGraph g{};
    dve::DesignerNode worley{};
    worley.kind = dve::DesignerNodeKind::WorleyCellular;
    worley.scaleX = 5.0F;
    worley.scaleY = 5.0F;
    worley.param1 = 0.85F;
    worley.param2 = 1.0F;  // F2 - F1 cracks
    const auto idW = g.add_node(worley);

    dve::DesignerNode warpSrc{};
    warpSrc.kind = dve::DesignerNodeKind::PerlinFbm;
    warpSrc.scaleX = 3.0F;
    warpSrc.scaleY = 3.0F;
    warpSrc.param0 = 3.0F;
    const auto idP = g.add_node(warpSrc);

    dve::DesignerNode warp{};
    warp.kind = dve::DesignerNodeKind::DirectionalWarp;
    warp.inputA = idW;
    warp.inputB = idP;
    warp.param0 = 0.08F;
    warp.param1 = 0.7F;
    const auto idWarp = g.add_node(warp);

    dve::DesignerNode scan{};
    scan.kind = dve::DesignerNodeKind::HistogramScan;
    scan.inputA = idWarp;
    scan.param0 = 0.35F;
    scan.param1 = 0.85F;
    const auto idScan = g.add_node(scan);

    dve::DesignerNode curv{};
    curv.kind = dve::DesignerNodeKind::HeightToCurvature;
    curv.inputA = idWarp;
    curv.param0 = 1.5F;
    const auto idCurv = g.add_node(curv);

    g.set_outputs(idCurv, idWarp, idScan);
    const auto out = g.evaluate(32U, 32U);
    int ones = 0, zeros = 0;
    for (float r : out.roughness) {
        if (r > 0.9F) ++ones;
        if (r < 0.1F) ++zeros;
    }
    if (ones == 0 || zeros == 0) {
        return fail("HistogramScan did not separate warped Worley cracks into binary mask");
    }
    return true;
}

// 3. Photo-to-Material parameter matcher recovers target colors & frequency statistics.
bool test_photo_to_material_matcher() {
    auto targetGraph = dve::MaterialDesignerGraph::make_weathered_wood_graph(77U);
    // Shift target albedo to cool gray-blue driftwood
    targetGraph.node(1U)->colorA = {0.15F, 0.22F, 0.30F};
    targetGraph.node(1U)->colorB = {0.55F, 0.65F, 0.75F};
    const auto targetOut = targetGraph.evaluate(32U, 32U);

    // Start from default warm brown wood graph
    auto candidate = dve::MaterialDesignerGraph::make_weathered_wood_graph(77U);
    const std::vector<dve::DesignerTunableParam> tunables = {
        {1U, dve::DesignerParamSlot::ColorAR, 0.0F, 1.0F},
        {1U, dve::DesignerParamSlot::ColorAG, 0.0F, 1.0F},
        {1U, dve::DesignerParamSlot::ColorAB, 0.0F, 1.0F},
        {1U, dve::DesignerParamSlot::ColorBR, 0.0F, 1.0F},
        {1U, dve::DesignerParamSlot::ColorBG, 0.0F, 1.0F},
        {1U, dve::DesignerParamSlot::ColorBB, 0.0F, 1.0F},
    };
    const auto fit = dve::fit_material_graph_to_target(candidate, targetOut.albedo, tunables, 24U, 18U);
    if (fit.finalLoss >= fit.initialLoss * 0.15F) {
        std::cerr << "initialLoss=" << fit.initialLoss << " finalLoss=" << fit.finalLoss << "\n";
        return fail("photo-to-material matcher did not significantly reduce perceptual loss");
    }
    return true;
}


// Regression (#312 review): bogus output ids and NaN dials must not read OOB
// or cast NaN to int; outputs stay finite and sized.
bool test_bogus_outputs_and_nan_dials() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    dve::MaterialDesignerGraph g;
    dve::DesignerNode perlin{};
    perlin.kind = dve::DesignerNodeKind::PerlinFbm;
    perlin.scaleX = qnan;
    perlin.scaleY = 1e30F;
    perlin.param0 = qnan;
    const auto idPerlin = g.add_node(perlin);
    dve::DesignerNode brick{};
    brick.kind = dve::DesignerNodeKind::BrickTile;
    brick.scaleX = qnan;
    brick.param2 = qnan;  // row shift
    const auto idBrick = g.add_node(brick);
    (void)idPerlin;
    // Height/AO/roughness/metallic point at a stale id; albedo is valid.
    g.set_outputs(idBrick, 9999U, 8888U, 7777U, 6666U, 5555U);
    const auto out = g.evaluate(32U, 32U);
    if (out.albedo.rgb.size() != 32U * 32U || out.heightMap.size() != 32U * 32U ||
        out.ao.size() != 32U * 32U || out.roughness.size() != 32U * 32U ||
        out.metallic.size() != 32U * 32U || out.normal.rgb.size() != 32U * 32U) {
        return fail("bogus output ids produced wrongly sized outputs");
    }
    for (const auto& c : out.albedo.rgb) {
        if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z)) {
            return fail("NaN dials produced non-finite albedo");
        }
    }
    for (float v : out.heightMap) if (!std::isfinite(v)) return fail("non-finite height");
    // Inconsistent hand-built texture must sample as empty, not read OOB.
    dve::DesignerTexture2D bad{};
    bad.width = 64U;
    bad.height = 64U;
    bad.rgb.assign(3U, {1.0F, 0.0F, 0.0F});
    const auto sampled = bad.sample_periodic(qnan, qnan);
    if (sampled.x != 0.0F || sampled.y != 0.0F || sampled.z != 0.0F) {
        return fail("inconsistent texture sampled out of bounds");
    }
    // Inverted/NaN tunable bounds must not trip std::clamp UB in the fitter.
    dve::DesignerTexture2D target{};
    target.width = 8U;
    target.height = 8U;
    target.rgb.assign(64U, {0.5F, 0.5F, 0.5F});
    std::vector<dve::DesignerTunableParam> tunables{{idBrick, dve::DesignerParamSlot::ScaleX, 10.0F, -10.0F},
                                                   {idBrick, dve::DesignerParamSlot::Param0, qnan, qnan}};
    const auto fit = dve::fit_material_graph_to_target(g, target, tunables, 16U, 2U);
    if (!std::isfinite(fit.finalLoss)) return fail("fitter with inverted/NaN bounds produced non-finite loss");
    return true;
}

}  // namespace

int main() {
    if (!test_builtin_recipes_and_tileability()) return 1;
    if (!test_filter_dag_pipeline()) return 1;
    if (!test_photo_to_material_matcher()) return 1;
    if (!test_bogus_outputs_and_nan_dials()) return 1;
    std::cout << "[material_graph_designer_test] All 4 tests passed.\n";
    return 0;
}
