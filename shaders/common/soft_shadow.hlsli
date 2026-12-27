#ifndef DVE_SOFT_SHADOW_HLSLI
#define DVE_SOFT_SHADOW_HLSLI
// Percentage-closer soft shadows (PCSS) from the static and the dynamic shadow maps: look for what stands in the
// way, then blur as wide as a light of that size would make the edge at that distance. Sharp where a thing touches
// the ground, soft far from it.
struct ShadowLens {
    float wide;      // sun: half the map's width in metres; lamp: tangent of half the map's view
    float nearest, farthest; // metres along the light that the map holds
    float lamp;      // 1: a lamp's map (perspective), 0: the sun's
    float size;      // sun: tangent of its angular radius; lamp: its radius in metres
};
float ShadowMetres(ShadowLens l, float stored) {
    return l.lamp > 0.5F ? l.nearest / max(1.0F - stored * (l.farthest - l.nearest) / l.farthest, 1.0e-5F) : lerp(l.nearest, l.farthest, stored);
}
float ShadowStored(ShadowLens l, float metres) {
    return l.lamp > 0.5F ? l.farthest / (l.farthest - l.nearest) * (1.0F - l.nearest / max(metres, 1.0e-4F)) : (metres - l.nearest) / (l.farthest - l.nearest);
}
// How far along the light the shaded surface itself lies beside the point: without this, wide blurs shade slopes by themselves
float ShadowPlane(ShadowLens l, float2 tile, float2 off, float away, float3 n) {
    const float width = 2.0F * l.wide * (l.lamp > 0.5F ? away : 1.0F), most = 3.0F * width * length(off); float there;
    if (l.lamp > 0.5F) {
        const float2 c = float2(tile.x * 2.0F - 1.0F, 1.0F - tile.y * 2.0F) * l.wide, d = c + float2(off.x, -off.y) * 2.0F * l.wide;
        const float a = n.z + dot(c, n.xy), b = n.z + dot(d, n.xy);
        there = a * b > 1.0e-5F ? away * a / b : away;
    } else there = away - dot(float2(off.x, -off.y) * width, n.xy) / (n.z < 0.0F ? min(n.z, -0.05F) : max(n.z, 0.05F));
    return clamp(there, away - most, away + most);
}
// tile: 0..1 across the light's own map; place: that map in the atlas; n: the surface's normal along the map's right, up and forward
float SoftShadow(Texture2D<float> still, SamplerComparisonState stillSampler, Texture2D<float> moving, SamplerComparisonState movingSampler,
                 ShadowLens l, float2 tile, float away, float3 n, float4 place, float2 texel, uint taps, float turn) {
    const float one = texel.x / max(place.x, 1.0e-6F), widest = 0.06F, bias = 1.0e-3F * (l.lamp > 0.5F ? away : 1.0F);
    const float2 lo = place.zw + 0.5F * texel, hi = place.zw + place.xy - 0.5F * texel;
    const float across = 1.0F / (2.0F * l.wide * (l.lamp > 0.5F ? away : 1.0F));
    const float search = clamp(l.size * (away - l.nearest) / (l.lamp > 0.5F ? l.nearest : 1.0F) * across, 1.5F * one, widest);
    float sum = 0.0F, count = 0.0F;
    [loop] for (uint i = 0u; i < taps; ++i) {
        // The first look goes straight to the light and the others lie closer together in the middle: scattered evenly over
        // a wide search, all of them would now and then miss a small thing that is right in the way
        const float a = turn + 2.3999632F * float(i); const float2 off = float2(cos(a), sin(a)) * (float(i) / float(taps) * search);
        const int3 at = int3(int2(clamp((tile + off) * place.xy + place.zw, lo, hi) / texel), 0);
        const float metres = ShadowMetres(l, min(still.Load(at), moving.Load(at)));
        if (metres < ShadowPlane(l, tile, off, away, n) - bias) { sum += metres; count += 1.0F; }
    }
    if (count < 0.5F) return 1.0F;
    const float blocker = max(sum / count, l.nearest);
    const float spread = clamp(l.size * (away - blocker) / (l.lamp > 0.5F ? blocker : 1.0F) * across, 1.25F * one, widest);
    float lit = 0.0F;
    [loop] for (uint k = 0u; k < taps; ++k) {
        const float a = turn + 1.1F + 2.3999632F * float(k); const float2 off = float2(cos(a), sin(a)) * (sqrt((float(k) + 0.5F) / float(taps)) * spread);
        const float2 uv = clamp((tile + off) * place.xy + place.zw, lo, hi); const float depth = ShadowStored(l, ShadowPlane(l, tile, off, away, n));
        lit += min(still.SampleCmpLevelZero(stillSampler, uv, depth), moving.SampleCmpLevelZero(movingSampler, uv, depth));
    }
    return lit / float(taps);
}
#endif
