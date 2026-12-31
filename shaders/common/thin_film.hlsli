#ifndef DVE_THIN_FILM_HLSLI
#define DVE_THIN_FILM_HLSLI
// Thin-film iridescence helpers for HLSL/Vulkan shaders:
//   1. ThinFilmFresnel(...) — Belcour & Barla / KHR_materials_iridescence analytic RGB factor
//      matching src/render/surface_shading.cpp (for arbitrary single dielectric films).
//   2. SampleThinFilmLut(...) — Exact precomputed spectral 2x2 Abeles TMM lookup
//      for complex-metal oxides & multilayer Bragg stacks (bismuth, anodized titanium,
//      pearl nacre, peacock feather melanin crystals).

static const float kThinFilmPi = 3.14159265358979323846F;

float3 ThinFilmXyzToSrgb(float3 xyz) {
    return float3(
         3.2406F * xyz.x - 1.5372F * xyz.y - 0.4986F * xyz.z,
        -0.9689F * xyz.x + 1.8758F * xyz.y + 0.0415F * xyz.z,
         0.0557F * xyz.x - 0.2040F * xyz.y + 1.0570F * xyz.z);
}

float3 ThinFilmEvalSensitivity(float opd, float3 shift) {
    const float phase = 2.0F * kThinFilmPi * opd * 1.0e-9F;
    const float3 val = float3(5.4856e-13F, 4.4201e-13F, 5.2481e-13F);
    const float3 pos = float3(1.6810e+06F, 1.7953e+06F, 2.2084e+06F);
    const float3 var = float3(4.3278e+09F, 9.3046e+09F, 6.6121e+09F);

    float3 xyz = val * sqrt(2.0F * kThinFilmPi * var) * cos(pos * phase + shift) *
                 exp(-phase * phase * var);
    xyz.x += 9.7470e-14F * sqrt(2.0F * kThinFilmPi * 4.5282e+09F) *
             cos(2.2399e+06F * phase + shift.x) * exp(-4.5282e+09F * phase * phase);
    return xyz / 1.0685e-7F;
}

float ThinFilmDielectricFresnel(float cosI, float n1, float n2) {
    if (n1 == n2) return 0.0F;
    cosI = saturate(cosI);
    const float eta = n1 / n2;
    const float sinT2 = eta * eta * max(0.0F, 1.0F - cosI * cosI);
    if (sinT2 >= 1.0F) return 1.0F;
    const float cosT = sqrt(max(0.0F, 1.0F - sinT2));
    const float rs = (n1 * cosI - n2 * cosT) / max(1.0e-20F, n1 * cosI + n2 * cosT);
    const float rp = (n2 * cosI - n1 * cosT) / max(1.0e-20F, n2 * cosI + n1 * cosT);
    return saturate(0.5F * (rs * rs + rp * rp));
}

// Analytic thin-film RGB reflectance factor in [0, 1] matching DVE's CPU reference.
float3 ThinFilmFresnel(float cosThetaI, float thicknessNm, float filmIor, float baseIor, float outsideIor) {
    const float n1 = max(outsideIor, 1.0F);
    const float n2 = max(filmIor, 1.0F);
    const float n3 = max(baseIor, 1.0F);
    const float cosI = saturate(cosThetaI);
    const float sinT2 = (n1 / n2) * (n1 / n2) * max(0.0F, 1.0F - cosI * cosI);
    if (sinT2 >= 1.0F) return 1.0F.xxx;
    const float cosT = sqrt(max(0.0F, 1.0F - sinT2));

    const float R12 = ThinFilmDielectricFresnel(cosI, n1, n2);
    const float R23 = ThinFilmDielectricFresnel(cosT, n2, n3);
    const float T121 = 1.0F - R12;
    const float phi12 = n2 < n1 ? kThinFilmPi : 0.0F;
    const float phi23 = n3 < n2 ? kThinFilmPi : 0.0F;
    const float phi2 = phi12 + phi23;

    const float opd = 2.0F * n2 * max(thicknessNm, 0.0F) * cosT;
    const float R123 = clamp(R12 * R23, 1.0e-5F, 0.9999F);
    const float r123 = sqrt(R123);
    const float Rs = (T121 * T121) * R23 / (1.0F - R123);

    float3 I = (R12 + Rs).xxx;
    float3 Cm = Rs - T121;
    [unroll] for (int m = 1; m <= 2; ++m) {
        Cm *= r123;
        const float3 Sm = 2.0F * ThinFilmEvalSensitivity(float(m) * opd, float(m) * phi2);
        I += Cm * Sm;
    }
    return saturate(max(ThinFilmXyzToSrgb(I), 0.0F.xxx));
}

// Fast 1-tap spectral TMM lookup: u = cosTheta, v = normalized thickness in [minNm, maxNm].
float3 SampleThinFilmLut(Texture2D<float4> lut, SamplerState lutSampler,
                         float cosTheta, float thicknessNm,
                         float minThicknessNm, float maxThicknessNm) {
    const float u = saturate(cosTheta);
    const float v = saturate((thicknessNm - minThicknessNm) / max(maxThicknessNm - minThicknessNm, 1.0e-4F));
    return lut.SampleLevel(lutSampler, float2(u, v), 0.0F).rgb;
}

#endif // DVE_THIN_FILM_HLSLI
