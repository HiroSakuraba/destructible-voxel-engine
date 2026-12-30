// Screen-space ambient occlusion for the Vulkan player renderer.
//
// Same definition as the CPU reference (dve/render/ambient_occlusion.hpp, generate_ao_rays.hlsl,
// resolve_ao.hlsl): ray i of n leaves the surface (raised along the normal by the shadow bias)
// along CosineWeightedHemisphereSample(normal, RotatedHammersley2D(i, n, PcgHash(pixel ^ seed)));
// a hit at distance d within the maximum distance occludes (1 - d / max)^2; AO = 1 - mean.
//
// The difference is what a ray can hit: the CPU traces the voxel/polygon scene, this pass
// marches each ray through the camera's depth buffer, so it only sees geometry that is on screen
// and facing the camera. Everything else (the sky, geometry behind the visible surface, rays that
// leave the screen) counts as open.
#include "common/player_screen_geometry.hlsli"
#include "common/random_sampling.hlsli"
#include "common/spatiotemporal_noise.hlsli"
#include "common/contact_shadow.hlsli"

static const int kMarchSteps = 16; // eight drew stripes in the shade beside a box

float Occlusion(int2 pixel, float3 centre, float3 normal) {
    if (gParams.x < 0.5F) return 1.0F;
    const uint sampleCount = clamp((uint)gParams.x, 1u, 64u);
    const float maxDistance = max(gParams.y, 1.0e-4F);
    const float3 camera = gCameraPosition.xyz;

    const uint pixelIndex = (uint)pixel.y * (uint)gTarget.x + (uint)pixel.x;
    const uint seed = asuint(gParams.w);
    const float3 origin = centre + normal * max(1.0e-3F, gParams.z);
    // Project the ray origin once per pixel and each ray endpoint once per ray, then
    // interpolate in homogeneous clip space to avoid per-step matrix multiplies.
    const float4 clipOrigin = mul(gViewProjection, float4(origin, 1.0F));
    // Combine per-pixel decorrelation with EA FastNoise-inspired R2 low-discrepancy offset.
    const uint2 r2Off = dve_r2_offset(seed, uint2(max((uint)gTarget.x, 1u), max((uint)gTarget.y, 1u)));
    const float2 rotation = Hash2(PcgHash((pixelIndex ^ seed) + r2Off.x * 1664525u + r2Off.y * 1013904223u));
    const float jitter = Hash2(pixelIndex ^ (seed * 2654435761u)).x;
    float3 tangent, bitangent;
    BuildOrthonormalBasis(normal, tangent, bitangent);
    float occlusion = 0.0F;
    const float invSamples = 1.0F / float(sampleCount);
    const float invSteps = 1.0F / float(kMarchSteps);
    for (uint i = 0u; i < sampleCount; ++i) {
        const float2 u2 = frac(float2((float(i) + 0.5F) * invSamples, RadicalInverseBase2(i)) + rotation);
        const float r = sqrt(u2.x);
        const float theta = 6.283185307179586F * u2.y;
        const float3 direction = tangent * (r * cos(theta)) + bitangent * (r * sin(theta)) +
                                 normal * sqrt(max(0.0F, 1.0F - u2.x));
        const float4 clipEnd = mul(gViewProjection, float4(origin + direction * maxDistance, 1.0F));
        const float4 clipDelta = clipEnd - clipOrigin;
        const float shift = frac(jitter + 0.61803399F * float(i)); // every ray stops at places of its own
        [loop] for (int step = 0; step < kMarchSteps; ++step) {
            // Near-weighted step distribution concentrates samples in tight contact crevices
            // where the (1 - t/max)^2 falloff carries the most weight.
            const float lin = (float(step) + 0.25F + 0.5F * shift) * invSteps;
            const float fracT = lin * (0.35F + 0.65F * lin);
            const float4 clip = clipOrigin + clipDelta * fracT;
            if (clip.w <= 1.0e-5F) break;
            const float invW = 1.0F / clip.w;
            const float2 sampleUv = clip.xy * (0.5F * invW) + 0.5F;
            if (any(sampleUv < 0.0F) || any(sampleUv > 1.0F)) break;
            const float sceneDepth = DepthAt(sampleUv);
            const float sampleClipZ = clip.z * invW;
            // Fast clip-depth reject: skip expensive world reconstruction whenever the ray
            // sample is still in front of the visible depth buffer or over the sky.
            if (sceneDepth >= 1.0F || sampleClipZ <= sceneDepth) continue;
            const float3 samplePoint = origin + direction * (maxDistance * fracT);
            const float3 scenePoint = WorldFromUv(sampleUv, sceneDepth);
            const float pointDistance = length(samplePoint - camera);
            const float gap = pointDistance - length(scenePoint - camera);
            // Behind the visible surface, but not so far behind that it is a different object.
            if (gap > 0.004F * pointDistance && gap < maxDistance) {
                const float proximity = 1.0F - saturate(fracT);
                occlusion += proximity * proximity;
                break;
            }
        }
    }
    return saturate(1.0F - occlusion * invSamples);
}

// Red: ambient occlusion. Green, blue, alpha: contact shadows of the sun, the lamp and the black light.
float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int2 pixel = int2(position.xy);
    float3 centre, normal;
    if (!SurfaceAtPixel(pixel, centre, normal)) return 1.0F.xxxx;
    return float4(Occlusion(pixel, centre, normal), ContactShadows(pixel, centre, normal));
}
