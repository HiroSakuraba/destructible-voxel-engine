// Smooth edges over time. Every frame is drawn a fraction of a pixel beside the last one; this pass carries the
// finished picture along and mixes the new frame in. For stills, frames of an unmoving scene are averaged instead.
#include "common/live_bindings.hlsli"
#include "common/tonemap_curves.hlsli"
DVE_LIVE_IMAGE(0,0) Texture2D<float4> gFrame : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gFrameSampler : register(s0);
DVE_LIVE_IMAGE(1,0) Texture2D<float4> gHistory : register(t1);
DVE_LIVE_IMAGE(1,0) SamplerState gHistorySampler : register(s1);
DVE_LIVE_IMAGE(2,0) Texture2D<float> gDepth : register(t2);
DVE_LIVE_IMAGE(2,0) SamplerState gDepthSampler : register(s2);
DVE_LIVE_IMAGE(4,0) Texture2D<float4> gMotion : register(t4);
DVE_LIVE_IMAGE(4,0) SamplerState gMotionSampler : register(s4);
DVE_LIVE_BIND(3,0) cbuffer TemporalConstants : register(b0) {
    float4x4 gInverseViewProjection;    // of this frame, without its sub-pixel offset
    float4x4 gPreviousViewProjection;   // the same of the last frame
    float4 gSize;       // xy pixels, zw 1 / pixels
    float4 gMode;       // x new frame share, y 0 history, 1 averaging, 2 copy, z motion pass, w motion enabled
};

float3 ToYcc(float3 c) { return float3(0.25F * c.r + 0.5F * c.g + 0.25F * c.b, 0.5F * (c.r - c.b), -0.25F * c.r + 0.5F * c.g - 0.25F * c.b); }
float3 ToRgb(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

// Catmull-Rom in five taps: plain bilinear history would blur a little more every frame.
float3 SharpHistory(float2 uv) {
    const float2 p = uv * gSize.xy, c = floor(p - 0.5F) + 0.5F, f = p - c;
    const float2 w0 = f * (-0.5F + f * (1.0F - 0.5F * f)), w1 = 1.0F + f * f * (-2.5F + 1.5F * f);
    const float2 w2 = f * (0.5F + f * (2.0F - 1.5F * f)), w3 = f * f * (-0.5F + 0.5F * f), w12 = w1 + w2;
    const float2 t0 = (c - 1.0F) * gSize.zw, t3 = (c + 2.0F) * gSize.zw, t12 = (c + w2 / w12) * gSize.zw;
    float4 sum = float4(gHistory.SampleLevel(gHistorySampler, float2(t12.x, t0.y), 0.0F).rgb, 1.0F) * (w12.x * w0.y);
    sum += float4(gHistory.SampleLevel(gHistorySampler, float2(t0.x, t12.y), 0.0F).rgb, 1.0F) * (w0.x * w12.y);
    sum += float4(gHistory.SampleLevel(gHistorySampler, t12, 0.0F).rgb, 1.0F) * (w12.x * w12.y);
    sum += float4(gHistory.SampleLevel(gHistorySampler, float2(t3.x, t12.y), 0.0F).rgb, 1.0F) * (w3.x * w12.y);
    sum += float4(gHistory.SampleLevel(gHistorySampler, float2(t12.x, t3.y), 0.0F).rgb, 1.0F) * (w12.x * w3.y);
    return max(sum.rgb / sum.a, 0.0F.xxx);
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float3 now = gFrame.SampleLevel(gFrameSampler, uv, 0.0F).rgb;
    // XeSS takes linear LDR. The existing presentation pass supplies sRGB including
    // atmospheric effects. Restore display encoding after reconstruction, before HUD.
    if (gMode.y > 4.5F) {
        float3 decoded = lerp(now / 12.92F, pow((now + 0.055F) / 1.055F, 2.4F), step(0.04045F, now));
        return float4(decoded, 1);
    }
    if (gMode.y > 3.5F) {
        // Current-to-previous pixel displacement, excluding the projection jitter.
        const int3 at = int3(position.xy, 0);
        const float2 current = uv - gMode.xw * gSize.zw;
        const float4 moving = gMode.z > 0.5F ? gMotion.Load(at) : 0.0F.xxxx;
        const float depth = gDepth.Load(at);
        float4 world = mul(gInverseViewProjection, float4(current * 2 - 1, depth, 1));
        if (depth >= 1.0F) world.w = 0; // distant sky has no translation
        const float4 old = mul(gPreviousViewProjection, world);
        const float2 prior = moving.w > 0 ? moving.xy :
            (old.w > 0.000001F ? old.xy / old.w * 0.5F + 0.5F : current);
        return float4(moving.w < 0 ? 0.0F.xx : (prior-current)*gSize.xy, 0, 1);
    }
    if (gMode.y > 2.5F) return float4(LinearToSrgb(saturate(now)), 1);
    if (gMode.y > 1.5F) return float4(now, 1.0F);
    if (gMode.y > 0.5F) return float4(lerp(gHistory.SampleLevel(gHistorySampler, uv, 0.0F).rgb, now, gMode.x), 1.0F);
    const int2 pixel = int2(position.xy);
    const float4 motion = gMode.z > 0.5F ? gMotion.Load(int3(pixel, 0)) : 0.0F.xxxx;
    // Keep depth with the colour history. A negative tag means a moving surface
    // covered this pixel, so a newly exposed background must discard its colour.
    const float depth = gDepth.Load(int3(pixel, 0));
    const float4 here = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F));
    const float tag = gMode.w > 0.5F ? (motion.w == 0 ? 1.0F : -1.0F) *
        (32.0F - log2(max(here.w, 0.000001F))) : 1.0F;
    if (gMode.x >= 1.0F || motion.w < 0.0F) return float4(now, tag);

    float3 mean = 0.0F.xxx, square = 0.0F.xxx;
    float nearest = 1.0F;
    [unroll] for (int y = -1; y <= 1; ++y) [unroll] for (int x = -1; x <= 1; ++x) {
        const float2 at = uv + float2(x, y) * gSize.zw;
        const float3 c = ToYcc(gFrame.SampleLevel(gFrameSampler, at, 0.0F).rgb);
        mean += c; square += c * c;
        // The nearest surface moves the edge around it
        nearest = min(nearest, gDepth.SampleLevel(gDepthSampler, at, 0.0F));
    }
    mean /= 9.0F;
    const float3 spread = sqrt(max(square / 9.0F - mean * mean, 0.0F.xxx));
    const float4 world = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, nearest, 1.0F));
    const float4 before = mul(gPreviousViewProjection, float4(world.xyz / world.w, 1.0F));
    const bool moved = motion.w > 0.5F;
    const float2 from = moved ? motion.xy : before.xy / before.w * 0.5F + 0.5F;
    if ((!moved && before.w <= 0.0F) || any(from < 0.0F) || any(from >= 1.0F)) return float4(now, tag);
    if (gMode.w > 0.5F) {
        const float old = gHistory.Load(int3(int2(from * gSize.xy), 0)).a;
        const float expected = moved ? motion.z : log2(max(before.w, 0.000001F));
        if ((!moved && old < 0.0F) || abs(abs(old) - 32.0F - expected) > 0.06F)
            return float4(now, tag);
    }
    // Colours that the surroundings no longer have are old
    const float3 history = ToYcc(SharpHistory(from));
    const float3 offset = history - mean, limit = 1.25F * spread + 0.002F;
    const float3 share = abs(offset) / limit;
    const float outside = max(share.x, max(share.y, share.z));
    const float3 kept = outside > 1.0F ? mean + offset / outside : history;
    return float4(ToRgb(lerp(kept, ToYcc(now), gMode.x)), tag);
}
