// The same sums as ui::draw_hud in src/game_hud.cpp
#include "common/live_bindings.hlsli"
DVE_LIVE_IMAGE(2,0) Texture2D<float4> gLetters : register(t2);
DVE_LIVE_IMAGE(2,0) SamplerState gSampler : register(s2);
struct HudVertex {
    float4 position : SV_Position;
    float2 at : AT;
    float2 uv : UV;
    nointerpolation float2 size : SIZE;
    nointerpolation float4 from : FROM;
    nointerpolation float4 to : TO;
    nointerpolation float4 border : BORDER;
    nointerpolation float4 shape : SHAPE;
};
float4 main(HudVertex i) : SV_Target {
    const float kind = i.shape.w; float4 c = lerp(i.from, i.to, saturate(kind > 0.5 && kind < 1.5 ? i.at.x : i.at.y)); float cover;
    const float letters = gLetters.SampleLevel(gSampler, i.uv, 0.0).r;
    if (kind > 1.5) {
        const float d = (letters - 0.5) * i.shape.z + i.border.y;
        if (kind < 2.5) cover = saturate(d + 0.5); else { cover = saturate(d / max(i.border.x, 0.01) + 1.0); cover *= cover; }
    } else {
        const float2 a = abs((i.at - 0.5) * i.size) - 0.5 * i.size + i.shape.x;
        const float d = length(max(a, 0.0)) + min(max(a.x, a.y), 0.0) - i.shape.x;
        cover = i.shape.z > 1.5 ? smoothstep(0.0, 1.0, saturate(-d / i.shape.z)) : saturate(0.5 - d);
        if (i.shape.y > 0.0) {
            const float edge = saturate(d + i.shape.y + 0.5) * i.border.a, alpha = edge + c.a * (1.0 - edge);
            c = float4((i.border.rgb * edge + c.rgb * c.a * (1.0 - edge)) / max(alpha, 1.0e-4), alpha);
        }
    }
    return float4(saturate(c.rgb), saturate(c.a * cover));
}
