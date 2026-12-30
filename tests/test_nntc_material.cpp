#include "dve/nntc_material.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

bool near(float a, float b, float eps = 1e-5F) {
    return std::abs(a - b) <= eps;
}

constexpr const char* kMinimalJson = R"({
  "format": "nntc-dds-1",
  "source": {
    "width": 64,
    "height": 64,
    "inputs": [
      {"file": "normal.png", "type": "normal", "normal_map": true, "srgb": false, "weight": 1.0},
      {"file": "albedo.png", "type": "albedo", "normal_map": false, "srgb": true, "weight": 2.0}
    ]
  },
  "decode": {"width": 64, "height": 64, "textures_out": 2},
  "block": 4,
  "lod_bias_level1": 2,
  "textures": [
    {
      "file": "mat_lat0.dds",
      "level": 0,
      "width": 64,
      "height": 64,
      "dxgi_format": "BC5_UNORM",
      "dxgi_format_id": 83,
      "channels_used": 2,
      "channels_stored": 2,
      "bits_per_channel": [8, 8],
      "mip_count": 1,
      "mip_sizes": [[64, 64]],
      "dequantise": {"kind": "range", "lo": [-1.0, 0.0], "hi": [1.0, 2.0]}
    },
    {
      "file": "mat_lat1.dds",
      "level": 1,
      "width": 16,
      "height": 16,
      "dxgi_format": "R8G8_UNORM",
      "dxgi_format_id": 49,
      "channels_used": 2,
      "channels_stored": 2,
      "bits_per_channel": [8, 8],
      "mip_count": 1,
      "mip_sizes": [[16, 16]],
      "dequantise": {"kind": "range", "lo": [0.0, -0.5], "hi": [1.0, 0.5]}
    }
  ],
  "decoder": {
    "type": "bilinear",
    "terms": "a b sc",
    "C0": 2,
    "C1": 2,
    "nin": 8,
    "nout": 6,
    "hidden": [],
    "output": "identity",
    "layers": [
      {
        "rows": 6,
        "cols": 8,
        "weights": [
          0, 0, 0, 0, 0, 0, 0, 0,
          0, 0, 0, 0, 0, 0, 0, 0,
          0, 0, 0, 0, 0, 0, 0, 0,
          1, 0, 0, 0, 0, 0, 0, 0,
          0, 0, 1, 0, 0, 0, 0, 0,
          0, 0, 0, 0, 0, 0, 0, 1
        ],
        "bias": [0.5, 0.5, 1.0, 0.1, 0.2, 0.3]
      }
    ]
  }
})";

} // namespace

int main() {
    dve::NntcMaterialDescriptor desc;
    std::string err;
    check(dve::parse_nntc_descriptor(kMinimalJson, desc, &err), err.c_str());
    check(!desc.legacyFormatName, "modern format flag");
    check(desc.c0 == 2U && desc.c1 == 2U && desc.nin == 8U && desc.nout == 6U, "dimensions parsed");
    check(desc.levels[0].blockCompressed && !desc.levels[1].blockCompressed, "BC flag detected");
    check(near(desc.lodBiasLevel1, 2.0F), "LOD bias matches log2(4)");
    check(desc.inputs.size() == 2U && desc.inputs[0].normalMap && desc.inputs[1].srgb, "input metadata parsed");

    // Sample values:
    // lat0 = (0.75, 0.25) -> z0 = (0.5, 0.5)
    // lat1 = (0.4,  0.9)  -> z1 = (0.4, 0.4)
    // phi = [c0, c1, s0, s1, s0*c0, s0*c1, s1*c0, s1*c1]
    //     = [0.4, 0.4, 0.5, 0.5, 0.2, 0.2, 0.2, 0.2]
    std::vector<float> out(desc.nout);
    check(dve::evaluate_nntc_pixel(desc, {0.75F, 0.25F, 0.0F, 0.0F}, {0.4F, 0.9F, 0.0F, 0.0F}, out, false, &err), err.c_str());
    check(near(out[0], 0.5F) && near(out[1], 0.5F) && near(out[2], 1.0F), "normal bias output");
    check(near(out[3], 0.5F), "term a (c0) + bias");
    check(near(out[4], 0.7F), "term b (s0) + bias");
    check(near(out[5], 0.5F), "term sc (s1*c1) + bias");

    // Unnormalized normal (0.8, 0.8, 0.9) -> should renormalize when requested.
    desc.bias[0] = 0.8F;
    desc.bias[1] = 0.8F;
    desc.bias[2] = 0.9F;
    check(dve::evaluate_nntc_pixel(desc, {0.5F, 0.5F, 0.0F, 0.0F}, {0.5F, 0.5F, 0.0F, 0.0F}, out, true, &err), err.c_str());
    const float nx = out[0] * 2.0F - 1.0F, ny = out[1] * 2.0F - 1.0F, nz = out[2] * 2.0F - 1.0F;
    check(near(std::sqrt(nx * nx + ny * ny + nz * nz), 1.0F, 1e-4F), "normal renormalized to unit length");

    // GPU constant packing matches shader layout.
    const auto gpu = dve::pack_nntc_gpu_constants(desc, 1U);
    check(gpu.dims[0] == 2 && gpu.dims[1] == 2 && gpu.dims[2] == 8 && gpu.dims[3] == 6, "gpu dims");
    check(gpu.sel[0] == 7 && gpu.sel[1] == 1 && gpu.sel[2] == 1, "gpu sel (terms, tex, bc)");
    check(near(gpu.weights[3 * 6 + 0][0], 1.0F), "gpu weight row 3 col 0");
    check(near(gpu.weights[5 * 6 + 7 / 4][7 % 4], 1.0F), "gpu weight row 5 col 7");
    check(near(gpu.bias[1][1], 0.3F), "gpu bias[5]");

    // Legacy format accepted with flag.
    std::string legacy = kMinimalJson;
    legacy.replace(legacy.find("nntc-dds-1"), 10, "ntc-dds-1");
    check(dve::parse_nntc_descriptor(legacy, desc, &err) && desc.legacyFormatName, "legacy format accepted");

    // Malformed cases rejected.
    std::string badFmt = kMinimalJson;
    badFmt.replace(badFmt.find("nntc-dds-1"), 10, "bad-fmt");
    check(!dve::parse_nntc_descriptor(badFmt, desc, &err), "rejects unknown format");

    std::string badTerms = kMinimalJson;
    badTerms.replace(badTerms.find("a b sc"), 6, "b a sc");
    check(!dve::parse_nntc_descriptor(badTerms, desc, &err), "rejects wrong terms order");

    std::string badNin = kMinimalJson;
    badNin.replace(badNin.find("\"nin\": 8"), 8, "\"nin\": 7");
    check(!dve::parse_nntc_descriptor(badNin, desc, &err), "rejects mismatched nin");

    std::vector<float> tiny(2);
    check(!dve::evaluate_nntc_pixel(desc, {}, {}, tiny, false, &err), "rejects undersized output buffer");
    std::vector<float> outNan(desc.nout);
    check(!dve::evaluate_nntc_pixel(desc, {std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F, 0.0F}, {}, outNan, false, &err),
          "rejects non-finite latent sample");
    dve::NntcMaterialBundle bundle;
    check(!dve::load_nntc_material_bundle("no/such/material_nntc.json", bundle, &err), "missing bundle rejected");

    // Inconsistent (e.g. moved-from) descriptor consumers must not read OOB.
    {
        dve::NntcMaterialDescriptor broken;
        broken.c0 = 99U; broken.c1 = 99U; broken.nin = 24U; broken.nout = 18U;
        broken.texturesOut = 6U;
        std::array<float, 18> outBroken{};
        check(!dve::evaluate_nntc_pixel(broken, {}, {}, outBroken, true, &err),
              "inconsistent descriptor rejected by evaluate");
        const auto constants = dve::pack_nntc_gpu_constants(broken, 0U);
        check(constants.bias[0][0] == 0.0F, "pack tolerates missing bias/weights");
        std::array<float, dve::kNntcMaxInputs> phi{};
        check(dve::build_nntc_features(broken, {}, {}, phi) <= phi.size(),
              "feature build clamps channel counts");
    }
    if (failures == 0) std::cout << "nntc material tests passed\n";
    return failures == 0 ? 0 : 1;
}
