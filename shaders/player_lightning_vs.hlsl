// Lightning (dve/lightning.hpp): each piece of a bolt as a strip on the screen, wide enough for its glow. The pixel shader adds
// up what the pieces give; nothing is counted twice where they meet.
#include "common/live_bindings.hlsli"
struct LightningPiece { float3 a; float alongA; float3 b; float alongB; float power, radius, channel, order; };
DVE_LIVE_BIND(0,0) StructuredBuffer<LightningPiece> gPieces : register(t0);
DVE_LIVE_BIND(1,0) cbuffer PlayerLightningConstants : register(b0) {
    float4x4 gViewProjection;
    float4 gView;     // xy pixels of the picture, z pixels to a metre one metre away, w height of the cloud base
    float4 gEye;      // xyz metres, w how far the leader has come, metres along the channel; below 0: all of it
    float4 gShine;    // brightness of the channels 0..2, w what the air lets through
    float4 gTwigs;    // brightness of the branches of each, w how much their light spreads
    float4 gTint;     // rgb of the glow
};
struct LightningVertex {
    float4 position : SV_Position;
    nointerpolation float4 ends : ENDS;    // pixels: from, to
    nointerpolation float4 look : LOOK;    // radius in pixels, brightness of the core, of the glow, how far the glow reaches
    float high : HIGH;                     // metres below the cloud base
};
LightningVertex main(uint index : SV_VertexID) {
    const LightningPiece p = gPieces[index / 6u]; const uint corner = index % 6u;
    LightningVertex o; o.position = float4(2.0, 2.0, 2.0, 1.0); o.ends = 0.0; o.look = 0.0; o.high = 0.0;
    const uint channel = uint(p.channel);
    float shine = p.order > 0.5 ? gTwigs[channel] : gShine[channel];
    [branch] if (gEye.w >= 0.0) { if (p.alongA > gEye.w) return o; shine = 0.05 + 0.10 * saturate(1.0 - (gEye.w - p.alongB) / 60.0); } // the tip shines most
    shine *= p.power * gShine.w; if (shine < 0.0004) return o;
    float4 a = mul(gViewProjection, float4(p.a, 1.0)), b = mul(gViewProjection, float4(p.b, 1.0)); const float near = 0.05;
    if (a.w < near && b.w < near) return o;
    if (a.w < near) a = lerp(a, b, (near - a.w) / (b.w - a.w)); else if (b.w < near) b = lerp(b, a, (near - b.w) / (a.w - b.w));
    const float2 from = (a.xy / a.w * 0.5 + 0.5) * gView.xy, to = (b.xy / b.w * 0.5 + 0.5) * gView.xy; const float2 way = to - from; const float length2 = dot(way, way);
    const float2 ahead = length2 > 1.0e-6 ? way * rsqrt(length2) : float2(0.0, 1.0), side = float2(-ahead.y, ahead.x);
    // Thinner than a pixel it is drawn as wide as one: bolts are far brighter than a film can hold, and look thick from any distance
    const float true_ = p.radius * gView.z / max(0.5 * (a.w + b.w), 0.1), scale = gView.y / 720.0, wide = max(true_, scale * (p.order > 0.5 ? lerp(0.42, 0.75, saturate(shine * 2.0)) : lerp(0.6, 0.95, saturate(shine * 1.2))));
    const float reach = wide * 2.2 + scale * lerp(5.0, 46.0, saturate(shine)) * (p.order > 0.5 ? 0.5 : 1.0);
    const bool end = corner == 1u || corner == 2u || corner == 4u, left = corner == 0u || corner == 1u || corner == 3u; // 0 1 2, 3 4 5
    const float2 at = (end ? to + ahead * reach : from - ahead * reach) + side * (left ? reach : -reach); const float4 c = end ? b : a;
    o.position = float4(at / gView.xy * 2.0 - 1.0, clamp(c.z / c.w, 0.0, 0.99999), 1.0); // however far away, before the sky
    o.ends = float4(from, to); o.look = float4(wide, 34.0 * shine, 0.85 * scale * shine * gTwigs.w, reach); o.high = gView.w - (end ? p.b.y : p.a.y);
    return o;
}
