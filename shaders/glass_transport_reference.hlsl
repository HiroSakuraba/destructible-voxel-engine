// Run the actual player material loader, sampler and evaluator on deterministic probes.
#include "common/surface_layers.hlsli"
[[vk::binding(0,0)]] StructuredBuffer<uint4> gEffectsFrame : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<float4> results : register(u0);
#define gEffectsBulk gEffectsFrame
#include "common/surface_tables.hlsli"
#include "effects/scene_rays.hlsli"
#include "effects/scene_bsdf.hlsli"

[numthreads(64,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= gEffectsFrame[0].y) return;
    const uint at = SurfaceRow(id.x);
    const SurfacePoint m = LoadSurface(id.x);
    const float4 normal = FrameFloat(at + 10), view = FrameFloat(at + 11);
    const float4 rnd = FrameFloat(at + 12);
    const float3 n = normalize(normal.xyz), v = normalize(view.xyz);
    const Bounce b = SampleSurface(m, n, v, normal.w, view.w, rnd.x, rnd.y, rnd.z, rnd.w);
    const Scattered e = EvaluateSurface(m, n, v, normalize(FrameFloat(at + 13).xyz), normal.w, view.w);
    const uint outAt = id.x * 3;
    results[outAt] = float4(b.direction, b.density);
    results[outAt + 1] = float4(b.weight, b.valid ? 1 + (b.transmitted ? 2 : 0) + (b.delta ? 4 : 0) : 0);
    results[outAt + 2] = float4(e.specular, e.density);
}
