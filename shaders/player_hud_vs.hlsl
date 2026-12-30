// A game's display (dve/game_hud.hpp): one rectangle for every six vertices, in pixels from the top left.
#include "common/live_bindings.hlsli"
struct HudQuad { float4 rect, uv, from, to, border, shape; };
DVE_LIVE_BIND(0,0) StructuredBuffer<HudQuad> gQuads : register(t0);
DVE_LIVE_BIND(1,0) cbuffer PlayerHudConstants : register(b0) { float4 gScreen; }; // xy pixels of the picture
struct HudVertex {
    float4 position : SV_Position;
    float2 at : AT;                          // 0..1 over the rectangle
    float2 uv : UV;
    nointerpolation float2 size : SIZE;      // pixels
    nointerpolation float4 from : FROM;
    nointerpolation float4 to : TO;
    nointerpolation float4 border : BORDER;
    nointerpolation float4 shape : SHAPE;
};
HudVertex main(uint index : SV_VertexID) {
    const HudQuad q = gQuads[index / 6u]; const uint corner = index % 6u;
    HudVertex o; o.at = float2(corner == 1u || corner == 2u || corner == 4u ? 1.0 : 0.0, corner == 2u || corner == 4u || corner == 5u ? 1.0 : 0.0);
    o.position = float4(lerp(q.rect.xy, q.rect.zw, o.at) / gScreen.xy * 2.0 - 1.0, 0.0, 1.0);
    o.uv = lerp(q.uv.xy, q.uv.zw, o.at); o.size = q.rect.zw - q.rect.xy; o.from = q.from; o.to = q.to; o.border = q.border; o.shape = q.shape;
    return o;
}
