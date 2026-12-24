// Keeps what lies behind the clear crystals: rgb = the picture so far, a = distance from the camera in metres, 0 = sky.
#include "common/live_bindings.hlsli"

DVE_LIVE_IMAGE(0,0) Texture2D<float4> gPicture : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gPictureSampler : register(s0);
DVE_LIVE_IMAGE(1,0) Texture2D<float> gDepth : register(t1);
DVE_LIVE_IMAGE(1,0) SamplerState gDepthSampler : register(s1);
DVE_LIVE_BIND(2,0) cbuffer CrystalCopyConstants : register(b2) { float4x4 gInverseViewProjection; float4 gCamera; };

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int3 pixel = int3(int2(position.xy), 0);
    const float depth = gDepth.Load(pixel);
    if (depth >= 1.0F) return 0.0F;
    const float4 world = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F));
    return float4(gPicture.Load(pixel).rgb, max(distance(world.xyz / world.w, gCamera.xyz), 1.0e-4F));
}
