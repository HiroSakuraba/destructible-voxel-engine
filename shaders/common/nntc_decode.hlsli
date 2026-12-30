// Runtime HLSL decoder for NNTC (`nntc-dds-1`) PBR material assets.
// Adapted from https://github.com/richgel999/nntc (Apache-2.0); see third_party/nntc/NOTICE.md.
//
// Important sampling rules:
// 1. Sample BOTH latent planes through ordinary hardware filtering (bilinear / trilinear / aniso).
// 2. Give level 1's sampler MipLODBias = log2(block) (= 2.0 for block=4) so output mip m reads
//    mip m of both latents.
// 3. Dequantise AFTER sampling (affine per channel preserves hardware linear blending).

#ifndef DVE_NNTC_DECODE_HLSLI
#define DVE_NNTC_DECODE_HLSLI

#ifdef DVE_LIVE_BIND
DVE_LIVE_BIND(1,0)
#endif
cbuffer DveNntcConstants : register(b1) {
    float4 dve_nntc_lo0;
    float4 dve_nntc_hi0;
    float4 dve_nntc_lo1;
    float4 dve_nntc_hi1;
    int4   dve_nntc_dims; // x = C0, y = C1, z = nin, w = nout
    int4   dve_nntc_sel;  // x = termsMask (1:a, 2:b, 4:sc), y = defaultTexture, z = lat0Mode (0/1/2), w = 0
    float4 dve_nntc_W[108];
    float4 dve_nntc_bias[5];
};

void dve_nntc_decode_features(float4 z0, float4 z1, out float outv[18]) {
    const int C0 = clamp(dve_nntc_dims.x, 0, 4);
    const int C1 = clamp(dve_nntc_dims.y, 0, 4);
    const int nin = clamp(dve_nntc_dims.z, 0, 24);
    const int nout = clamp(dve_nntc_dims.w, 0, 18);
    float phi[24];
    [unroll] for (int i = 0; i < 24; ++i) phi[i] = 0.0;
    int k = 0;
    if (dve_nntc_sel.x & 1) {
        [unroll] for (int j = 0; j < 4; ++j) if (j < C1) phi[k++] = z1[j];
    }
    if (dve_nntc_sel.x & 2) {
        [unroll] for (int i = 0; i < 4; ++i) if (i < C0) phi[k++] = z0[i];
    }
    if (dve_nntc_sel.x & 4) {
        [unroll] for (int i = 0; i < 4; ++i)
            [unroll] for (int j = 0; j < 4; ++j)
                if (i < C0 && j < C1) phi[k++] = z0[i] * z1[j];
    }
    [unroll] for (int r = 0; r < 18; ++r) {
        float acc = dve_nntc_bias[r / 4][r % 4];
        if (r < nout) {
            for (int c = 0; c < nin; ++c) acc += dve_nntc_W[r * 6 + c / 4][c % 4] * phi[c];
        }
        outv[r] = acc;
    }
}

void dve_nntc_sample_material(Texture2D lat0, Texture2D lat0b, Texture2D lat1,
                              SamplerState samp0, SamplerState samp1Bias,
                              float2 uv, out float outv[18]) {
    float4 s0 = lat0.Sample(samp0, uv);
    if (dve_nntc_sel.z == 2) s0.zw = lat0b.Sample(samp0, uv).rg;
    float4 s1 = lat1.Sample(samp1Bias, uv);
    float4 z0 = dve_nntc_lo0 + s0 * (dve_nntc_hi0 - dve_nntc_lo0);
    float4 z1 = dve_nntc_lo1 + s1 * (dve_nntc_hi1 - dve_nntc_lo1);
    dve_nntc_decode_features(z0, z1, outv);
}

float3 dve_nntc_extract_rgb(const float outv[18], int texIndex) {
    const int base = clamp(texIndex, 0, 5) * 3;
    return saturate(float3(outv[base], outv[base + 1], outv[base + 2]));
}

float3 dve_nntc_renormalize_normal(float3 rgb) {
    float3 n = rgb * 2.0 - 1.0;
    const float len = length(n);
    if (len > 0.5 && n.z > 0.0) return saturate((n / len) * 0.5 + 0.5);
    return rgb;
}

#endif // DVE_NNTC_DECODE_HLSLI
