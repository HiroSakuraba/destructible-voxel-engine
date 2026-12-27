#ifndef DVE_CONTACT_SHADOW_HLSLI
#define DVE_CONTACT_SHADOW_HLSLI
// Screen-space contact shadows: a short ray towards the light through the camera's depth buffer. It grounds what is
// too small for a shadow map (grass, pebbles, crumbs). Only things on the screen can cast one.
#include "player_screen_geometry.hlsli"
float ContactShadow(int2 pixel, float3 p, float3 n, float3 toLight, float away) {
    if (dot(n, toLight) <= 0.02F) return 1.0F; // turned away: shaded as such already
    const float3 camera = gCameraPosition.xyz; const float seen = length(p - camera);
    const float reach = min(min(gContact.x, 0.08F * seen), 0.95F * away); if (reach <= 0.0F) return 1.0F;
    const uint steps = clamp((uint)gContact.y, 4u, 64u); const float jitter = frac(52.9829189F * frac(dot(float2(pixel), float2(0.06711056F, 0.00583715F))) + 0.61803399F * float(asuint(gParams.w) - 1u));
    const float3 from = p + n * (0.0012F * seen);
    [loop] for (uint i = 0u; i < steps; ++i) {
        const float part = (float(i) + 0.3F + 0.7F * jitter) / float(steps); const float3 q = from + toLight * (reach * part);
        const float4 clip = mul(gViewProjection, float4(q, 1.0F)); if (clip.w <= 1.0e-5F) break;
        const float2 uv = clip.xy / clip.w * 0.5F + 0.5F; if (any(uv < 0.0F) || any(uv > 1.0F)) break;
        const float depth = DepthAt(uv); if (depth >= 1.0F) continue;
        const float far = length(q - camera), gap = far - length(WorldFromUv(uv, depth) - camera);
        if (gap > 0.0015F * far && gap < 0.5F * reach) return saturate((part - 0.6F) / 0.4F);
    }
    return 1.0F;
}
// Of the sun, the lamp and the black light
float3 ContactShadows(int2 pixel, float3 p, float3 n) {
    float3 lit = 1.0F.xxx; if (gContact.x <= 0.0F) return lit;
    if (gContact.z > 0.5F) lit.x = ContactShadow(pixel, p, n, gSunDirection.xyz, 1.0e6F);
    if (gContactLamp.w > 0.5F) { const float3 way = gContactLamp.xyz - p; const float away = max(length(way), 1.0e-4F); lit.y = ContactShadow(pixel, p, n, way / away, away); }
    if (gContactBlackLight.w > 0.5F) { const float3 way = gContactBlackLight.xyz - p; const float away = max(length(way), 1.0e-4F); lit.z = ContactShadow(pixel, p, n, way / away, away); }
    return lit;
}
#endif
