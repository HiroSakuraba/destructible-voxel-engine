// Full screen-space zero-readback GPU ReSTIR GI pass for dve_player.
// Performs per-pixel Resampled Importance Sampling (RIS) directly over the GPU voxel scene
// grid using ReSTIRReservoir (common/restir_path_tracer.hlsli), feeding straight into
// giRaw_ -> player_gi_temporal_ps -> player_gi_upsample_ps -> live_ibl_material_ps with zero
// CPU readback or fence stalls.
#include "common/player_screen_geometry.hlsli"
#include "common/random_sampling.hlsli"
#include "common/spatiotemporal_noise.hlsli"
#include "common/player_gi_common.hlsli"
#include "common/restir_path_tracer.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int2 pixel = HalfTexelPixel(int2(position.xy));
    float3 centre, normal;
    if (gGridOrigin.w <= 0.0F || !SurfaceAtPixel(pixel, centre, normal)) {
        return float4(0.0F, 0.0F, 0.0F, 0.0F);
    }

    const uint candidateCount = clamp((uint)gGroundColor.w, 2u, 64u);
    const float maxDistance = max(gSkyColor.w, 1.0e-3F);
    const float lift = max(max(1.0e-3F, gParams.z), 1.1F * gGridOrigin.w);
    const float3 origin = centre + normal * lift;
    const uint pixelIndex = (uint)position.y * (uint)gGiTemporal.z + (uint)position.x;
    const uint frameIndex = asuint(gPreviousCamera.w);
    const uint2 giDims = uint2(max((uint)gGiTemporal.z, 1u), max((uint)gGiTemporal.w, 1u));
    const float2 spatialRot = Hash2(PcgHash(pixelIndex ^ 0x9e3779b9u));
    const uint2 frameOff = dve_r2_offset(frameIndex & 1023u, giDims);
    const float2 rotation = frac(spatialRot + float2(frameOff) / float2(giDims));

    float3 tangent, bitangent;
    BuildOrthonormalBasis(normal, tangent, bitangent);
    const float traceDistance = max(maxDistance - lift, 0.0F);
    const float invM = 1.0F / float(candidateCount);

    ReSTIRReservoir res = EmptyReSTIRReservoir();
    uint rng = PcgHash(pixelIndex ^ (frameIndex * 0x85ebca6bu) ^ 0x27d4eb2du);

    for (uint i = 0u; i < candidateCount; ++i) {
        const float2 u2 = frac(float2((float(i) + 0.5F) * invM, RadicalInverseBase2(i)) + rotation);
        const float r = sqrt(u2.x);
        const float theta = 6.283185307179586F * u2.y;
        const float cosTheta = sqrt(max(0.0F, 1.0F - u2.x));
        const float3 direction = tangent * (r * cos(theta)) + bitangent * (r * sin(theta)) + normal * cosTheta;

        ReSTIRSample cand;
        GridHit hit;
        if (TraceSceneGrid(origin, direction, traceDistance, hit)) {
            cand.position = origin + direction * hit.t;
            cand.normal = hit.normal;
            cand.radiance = BounceRadiance(cand.position, hit, lift);
            cand.primitiveId = i + 1u;
        } else {
            cand.position = origin + direction * traceDistance;
            cand.normal = -direction;
            cand.radiance = SkyBlend(direction);
            cand.primitiveId = 0u;
        }
        // Cosine-weighted hemisphere proposal PDF cancels the BRDF cosine factor cleanly.
        cand.sourcePdf = 1.0F;
        const float targetPdf = max(ReSTIRLuminance(cand.radiance), 1.0e-4F);
        rng = PcgHash(rng ^ (i * 0x9e3779b9u));
        const float uRand = float(rng & 0x00FFFFFFu) * (1.0F / 16777216.0F);
        ReSTIRUpdateReservoir(res, cand, targetPdf, targetPdf, uRand);
    }

    ReSTIRFinalizeReservoir(res, 20.0F);
    const float3 indirect = max(res.sample.radiance * res.W, 0.0F.xxx);
    return float4(indirect, 1.0F);
}
