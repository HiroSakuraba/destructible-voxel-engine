#include "common/thin_film.hlsli"

[[vk::binding(0,0)]] Texture2D<float4> gThinFilmLut : register(t0);
[[vk::binding(0,0)]] SamplerState gThinFilmSampler : register(s0);
[[vk::binding(1,0)]] RWStructuredBuffer<float4> gOut : register(u0);

[numthreads(64,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    const float cosTheta = saturate(float(id.x & 63u) / 63.0F);
    const float thicknessNm = 50.0F + float(id.y) * 10.0F;
    const float3 analytic = ThinFilmFresnel(cosTheta, thicknessNm, 1.38F, 1.52F, 1.0F);
    const float3 lut = SampleThinFilmLut(gThinFilmLut, gThinFilmSampler, cosTheta, thicknessNm, 0.0F, 800.0F);
    gOut[id.x] = float4(analytic + lut, 1.0F);
}
