// GPU compute pass evaluating flow-stretched whitewater foam/bubbles, intertidal
// wet-rock shading, micro-crystal snow glints, and stylized pond caustics/ripples.

#include "common/live_bindings.hlsli"
#include "common/water_whitewater.hlsli"
#include "common/stylized_fx_recipes.hlsli"

struct WaterFxSampleGpu {
    float4 worldPosDepth;     // xyz=world position, w=water depth or snow track depth
    float4 flowFoamBubble;    // xy=flowDir, z=foamCoverage, w=bubbleDensity
    float4 baseColorWetness;  // rgb=base water/rock color, w=wetness
};

DVE_LIVE_BIND(0,0) cbuffer WaterWhitewaterFxConstants : register(b0) {
    float4 gSunIrradianceTime; // rgb=sun irradiance, w=timeSeconds
    float4 gViewDirFlowSpeed;  // xyz=viewDir, w=flowSpeed
    float4 gLightDirDensity;   // xyz=lightDir, w=snowCrystalDensity
    uint gCount;
    uint gMode;                // 0=whitewater, 1=snow sparkle, 2=pond caustics
    uint gSeed;
    float gRippleFreq;
};

DVE_LIVE_BIND(1,0) StructuredBuffer<WaterFxSampleGpu> gSamples : register(t0);
DVE_LIVE_BIND(2,0) RWStructuredBuffer<float4> gShadedOut : register(u0);

float3 SafeNormalize(float3 v, float3 fallback) {
    float lenSq = dot(v, v);
    return (lenSq > 1e-12F && lenSq == lenSq) ? v * rsqrt(lenSq) : fallback;
}

[numthreads(64, 1, 1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint idx = tid.x;
    if (idx >= gCount) {
        return;
    }

    WaterFxSampleGpu s = gSamples[idx];
    float timeSec = gSunIrradianceTime.w;
    float3 resultRgb = s.baseColorWetness.rgb;
    float auxOut = 0.0F;

    if (gMode == 1U) {
        float glint = EvaluateSnowSparkleGlint(
            s.worldPosDepth.xyz,
            float3(0.0F, 1.0F, 0.0F),
            SafeNormalize(gViewDirFlowSpeed.xyz, float3(0.0F, 0.0F, 1.0F)),
            SafeNormalize(gLightDirDensity.xyz, float3(0.0F, 1.0F, 0.0F)),
            max(gLightDirDensity.w, 8.0F),
            saturate(s.worldPosDepth.w),
            gSeed);
        resultRgb = saturate(s.baseColorWetness.rgb + gSunIrradianceTime.rgb * glint);
        auxOut = glint;
    } else if (gMode == 2U) {
        float caustics = EvaluatePondCausticsAndRipples(
            s.worldPosDepth.xz,
            max(s.worldPosDepth.w, 0.0F),
            timeSec,
            max(gRippleFreq, 0.5F));
        resultRgb = saturate(s.baseColorWetness.rgb + gSunIrradianceTime.rgb * caustics * 0.65F);
        auxOut = caustics;
    } else {
        WhitewaterSurfaceParams ww;
        ww.foamCoverage = saturate(s.flowFoamBubble.z);
        ww.bubbleDensity = saturate(s.flowFoamBubble.w);
        ww.flowSpeed = max(gViewDirFlowSpeed.w, 0.0F);
        ww.flowDir = s.flowFoamBubble.xy;
        ww.wetness = saturate(s.baseColorWetness.w);
        ww.timeSeconds = timeSec;

        float3 rockAlb = s.baseColorWetness.rgb;
        float rockRough = 0.85F;
        ApplyIntertidalWetRock(rockAlb, rockRough, ww.wetness);
        resultRgb = ShadeWhitewaterSurface(rockAlb, gSunIrradianceTime.rgb, s.worldPosDepth.xz, ww);
        auxOut = rockRough;
    }

    gShadedOut[idx] = float4(resultRgb, auxOut);
}
