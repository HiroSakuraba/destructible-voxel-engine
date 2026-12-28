// The light of one piece of lightning on a pixel: a thin core and the glow around it, each the exact sum over the length of
// the piece, so that the pieces of a channel run into each other without knots.
#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(1,0) cbuffer PlayerLightningConstants : register(b0) { float4x4 gViewProjection; float4 gView, gEye, gShine, gTwigs, gTint; };
struct LightningVertex { float4 position : SV_Position; nointerpolation float4 ends : ENDS; nointerpolation float4 look : LOOK; float high : HIGH; };
float Sum(float x) { return tanh(1.2 * x); } // the error function, nearly
float4 main(LightningVertex i) : SV_Target0 {
    const float2 way = i.ends.zw - i.ends.xy, d = i.position.xy - i.ends.xy; const float far = length(way); const float2 ahead = far > 1.0e-3 ? way / far : float2(0.0, 1.0);
    const float s = dot(d, ahead), off = abs(d.x * ahead.y - d.y * ahead.x), wide = i.look.x;
    const float core = exp(-off * off / (wide * wide)) * 0.5 * (Sum((far - s) / wide) + Sum(s / wide));
    const float q = sqrt(off * off + 2.0 * wide * wide), glow = (atan((far - s) / q) + atan(s / q)) / q;
    const float2 past = float2(off, max(max(-s, s - far), 0.0)); const float edge = saturate(1.0 - dot(past, past) / (i.look.w * i.look.w));
    const float below = smoothstep(-0.05 * gView.w, 0.42 * gView.w, i.high); // it comes out of the cloud
    return float4((i.look.y * core * lerp(gTint.rgb, 1.0, saturate(i.look.y * 0.08)) + i.look.z * glow * edge * edge * gTint.rgb) * below, 0.0);
}
