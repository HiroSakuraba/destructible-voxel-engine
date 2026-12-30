// GPU compute pass combining OpenPBR Surface BSDF evaluation, ReSTIR reservoir
// temporal/spatial reuse + spatial-hash radiance cache indexing, and optional
// surface-stable 3D fractal dithering.

#include "common/live_bindings.hlsli"
#include "common/openpbr_surface.hlsli"
#include "common/restir_path_tracer.hlsli"
#include "common/surface_fractal_dither.hlsli"

struct OpenPbrShadeInputGpu {
    float4 worldPosRoughness;
    float4 normalMetalness;
    float4 tangentCoat;
    float4 viewFuzz;
    float4 baseColorThinFilm;
    float4 uvFootprint;
};

DVE_LIVE_BIND(0,0) cbuffer OpenPbrRestirConstants : register(b0) {
    float4 gCameraPosCellSize;
    float4 gSunDirIntensity;
    uint gCount;
    uint gEnableDither;
    uint gMinSpp;
    uint gMaxSpp;
};

DVE_LIVE_BIND(1,0) StructuredBuffer<OpenPbrShadeInputGpu> gSurfaceInputs : register(t0);
DVE_LIVE_BIND(2,0) StructuredBuffer<ReSTIRReservoir> gPrevReservoirs : register(t1);
DVE_LIVE_BIND(3,0) RWStructuredBuffer<float4> gRadianceOut : register(u0);
DVE_LIVE_BIND(4,0) RWStructuredBuffer<ReSTIRReservoir> gReservoirsOut : register(u1);
DVE_LIVE_BIND(5,0) RWStructuredBuffer<uint2> gRadianceHashKeys : register(u2);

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

    OpenPbrShadeInputGpu inp = gSurfaceInputs[idx];
    float3 N = SafeNormalize(inp.normalMetalness.xyz, float3(0.0F, 1.0F, 0.0F));
    float3 T = SafeNormalize(inp.tangentCoat.xyz, float3(1.0F, 0.0F, 0.0F));
    float3 B = SafeNormalize(cross(N, T), float3(0.0F, 0.0F, 1.0F));
    float3 V = SafeNormalize(inp.viewFuzz.xyz, float3(0.0F, 0.0F, 1.0F));
    float3 L = SafeNormalize(gSunDirIntensity.xyz, float3(0.0F, 1.0F, 0.0F));

    OpenPbrSurfaceParams mat = DefaultOpenPbrSurfaceParams();
    mat.baseColor = inp.baseColorThinFilm.rgb;
    mat.baseMetalness = saturate(inp.normalMetalness.w);
    mat.specularRoughness = (inp.worldPosRoughness.w == inp.worldPosRoughness.w)
        ? clamp(inp.worldPosRoughness.w, 0.04F, 1.0F) : 0.3F;
    mat.thinFilmWeight = saturate(inp.baseColorThinFilm.w);
    mat.coatWeight = saturate(inp.tangentCoat.w);
    mat.fuzzWeight = saturate(inp.viewFuzz.w);

    float sunIntensity = (gSunDirIntensity.w == gSunDirIntensity.w) ? max(gSunDirIntensity.w, 0.0F) : 0.0F;
    float3 direct = EvaluateOpenPbrSurface(mat, N, T, B, V, L) * sunIntensity;

    ReSTIRReservoir prev = gPrevReservoirs[idx];
    ReSTIRReservoir cur = EmptyReSTIRReservoir();
    float jac = ReSTIRShiftJacobian(inp.worldPosRoughness.xyz, inp.worldPosRoughness.xyz, prev.sample.position, prev.sample.normal);
    ReSTIRMergeReservoir(cur, prev, max(prev.targetPdf, 1e-4F), jac, 0.5F, 20U);
    ReSTIRFinalizeReservoir(cur, 25.0F);
    gReservoirsOut[idx] = cur;

    uint bucket = 0U;
    uint chk = 0U;
    ComputeRadianceHashKey(inp.worldPosRoughness.xyz, N, gCameraPosCellSize.xyz, max(gCameraPosCellSize.w, 0.05F), bucket, chk);
    uint adaptiveSpp = ComputeAdaptiveSpp(ReSTIRLuminance(direct) * 0.05F, 0.0F, max(gMinSpp, 1U), max(gMaxSpp, 1U));
    (void)adaptiveSpp; // reported through the CPU path; kept for parity checks
    gRadianceHashKeys[idx] = uint2(bucket, chk); // checksum identity must not depend on SPP

    float ditherFactor = 1.0F;
    if (gEnableDither != 0U) {
        SurfaceFractalDitherParams dp = DefaultSurfaceFractalDitherParams();
        float fp = max(inp.uvFootprint.z, 1e-4F);
        ditherFactor = EvaluateSurfaceFractalDither2D(inp.uvFootprint.xy, float2(fp, 0.0F), float2(0.0F, fp), saturate(ReSTIRLuminance(direct)), dp);
    }

    gRadianceOut[idx] = float4(direct, ditherFactor);
}
