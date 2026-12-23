// ============================================================================
// RealTimeParticle (2026) — DVE Vulkan HDR Volumetric Composite Shader (Slang)
// Target: Intel Arc B580 / B570 Xe2-HPG (Vulkan 1.4, SPIR-V 1.6)
// Raymarches the active RTP 3D smoke/temperature volume into DVE's HDR target
// using Beer-Lambert transmittance + Planckian blackbody emission.
// ============================================================================

struct RtpVolumeCompositeParams {
    float4 cameraPosAndTanHalfFov; // xyz = camera pos, w = tan(fovY * 0.5)
    float4 cameraFwdAndAspect;     // xyz = forward,    w = aspect
    float4 cameraRightAndBbGain;   // xyz = right,      w = blackbody gain
    float4 cameraUpAndAlbedo;      // xyz = up,         w = smoke albedo
    float4 worldMinAndCombustion;  // xyz = worldMin,   w = combustionEnabled (>0.5)
    float4 worldMaxAndSteps;       // xyz = worldMax,   w = stepCount
    uint4  resolutionAndGrid;      // xy  = target W/H, z = gridDim, w = unused
};

[[vk::binding(0, 0)]] ConstantBuffer<RtpVolumeCompositeParams> gParams;
[[vk::binding(1, 0)]] Texture3D<float> gDensityVol;
[[vk::binding(2, 0)]] Texture3D<float> gTempKVol;
[[vk::binding(3, 0)]] SamplerState gLinClamp;
[[vk::binding(4, 0)]] RWTexture2D<float4> gHdrTarget;

bool intersectAabb(float3 ro, float3 rd, float3 bmin, float3 bmax, out float tNear, out float tFar) {
    float3 invD = 1.0 / max(abs(rd), float3(1e-6)) * sign(rd);
    float3 t0 = (bmin - ro) * invD;
    float3 t1 = (bmax - ro) * invD;
    float3 tmin = min(t0, t1);
    float3 tmax = max(t0, t1);
    tNear = max(max(tmin.x, tmin.y), max(tmin.z, 0.001));
    tFar  = min(min(tmax.x, tmax.y), tmax.z);
    return tNear <= tFar;
}

float3 planckianBlackbody(float tempK) {
    if (tempK <= 700.0) return float3(0.0);
    float t = saturate((tempK - 700.0) / 1750.0);
    float r = clamp(0.45 + 1.95 * t, 0.0, 2.4);
    float g = clamp(pow(t, 1.45) * 1.65, 0.0, 1.8);
    float b = clamp(pow(max(0.0, t - 0.35) / 0.65, 2.2) * 1.15, 0.0, 1.2);
    return float3(r, g, b) * (t * t * 3.8);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csRtpVolumeComposite(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gParams.resolutionAndGrid.x || tid.y >= gParams.resolutionAndGrid.y) {
        return;
    }

    float2 uv = (float2(tid.xy) + 0.5) / float2(gParams.resolutionAndGrid.xy);
    float ndcX = uv.x * 2.0 - 1.0;
    float ndcY = 1.0 - uv.y * 2.0;

    float3 ro = gParams.cameraPosAndTanHalfFov.xyz;
    float3 rd = normalize(
        gParams.cameraFwdAndAspect.xyz +
        gParams.cameraRightAndBbGain.xyz * (ndcX * gParams.cameraFwdAndAspect.w * gParams.cameraPosAndTanHalfFov.w) +
        gParams.cameraUpAndAlbedo.xyz * (ndcY * gParams.cameraPosAndTanHalfFov.w));

    float3 bmin = gParams.worldMinAndCombustion.xyz;
    float3 bmax = gParams.worldMaxAndSteps.xyz;
    float tNear, tFar;
    if (!intersectAabb(ro, rd, bmin, bmax, tNear, tFar)) {
        return;
    }

    int steps = max(8, int(gParams.worldMaxAndSteps.w));
    float dt = (tFar - tNear) / float(steps);
    float3 invExt = 1.0 / max(bmax - bmin, float3(1e-4));
    float transmittance = 1.0;
    float3 accum = float3(0.0);
    bool combustion = gParams.worldMinAndCombustion.w > 0.5;
    float bbGain = gParams.cameraRightAndBbGain.w;
    float albedo = gParams.cameraUpAndAlbedo.w;

    for (int s = 0; s < steps && transmittance > 0.01; ++s) {
        float t = tNear + (float(s) + 0.5) * dt;
        float3 uvw = (ro + rd * t - bmin) * invExt;
        float dens = gDensityVol.SampleLevel(gLinClamp, uvw, 0.0);
        float tempK = gTempKVol.SampleLevel(gLinClamp, uvw, 0.0);
        if (dens < 0.004 && tempK <= 700.0) continue;

        float stepTrans = exp(-dens * 3.8 * dt);
        float alpha = 1.0 - stepTrans;
        float sunShade = 0.42 + 0.58 * saturate(uvw.y * 0.85 + uvw.x * 0.25);
        float3 scatter = float3(0.95, 0.96, 1.0) * (albedo * sunShade);
        float3 emit = combustion ? planckianBlackbody(tempK) * bbGain : float3(0.0);

        accum += transmittance * (scatter * alpha + emit * dt);
        transmittance *= stepTrans;
    }

    float4 hdr = gHdrTarget[tid.xy];
    gHdrTarget[tid.xy] = float4(hdr.rgb * transmittance + accum, hdr.a);
}
