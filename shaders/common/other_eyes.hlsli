#ifndef DVE_OTHER_EYES_HLSLI
#define DVE_OTHER_EYES_HLSLI
// The last step of night vision and heat pictures; needs gVision and gCameraPosition of player_present_ps.
float EyeNoise(float2 p, float salt) { const float3 q = frac(float3(p.xyx) * 0.1031F + frac(gVision.w * 0.61803F + salt) * 7.13F); const float3 r = q + dot(q, q.yzx + 33.33F); return frac((r.x + r.y) * r.z); }
// An image tube: few photons, so that dark parts swarm; bright spots saturate; a round, slightly dim edge
float3 PhosphorPicture(float3 radiance, float2 uv, float2 pixel) {
    const float light = dot(radiance, 0.3333F.xxx) * gVision.y, noise = EyeNoise(pixel, 0.0F) + EyeNoise(pixel, 0.37F) + EyeNoise(pixel, 0.71F) - 1.5F;
    const float seen = max(light + gVision.z * (0.020F + 0.16F * sqrt(light)) * noise, 0.0F), tone = pow(1.0F - exp(-2.2F * seen), 0.62F);
    const float2 q = uv * 2.0F - 1.0F; const float edge = 1.0F - 0.55F * smoothstep(0.55F, 1.35F, dot(q, q));
    const float3 glow = gVision.x < 2.5F ? float3(0.30F, 1.0F, 0.34F) : float3(0.80F, 0.94F, 1.0F);
    return saturate(tone * edge * lerp(glow, 1.0F.xxx, 0.55F * tone * tone * tone));
}
float HeatOfSky(float celsius) { const float k = (celsius + 273.15F) / 300.0F; return k * k * k * k; }
float3 HeatSky(float3 way) { return HeatOfSky(lerp(gVision.y + 0.25F * (gVision.z - gVision.y), gCameraPosition.w, saturate(pow(saturate(way.y * 1.4F + 0.02F), 0.45F)))).xxx; }
float3 HeatPalette(float t, float kind) {
    t = saturate(t);
    if (kind < 4.5F) return t.xxx;
    if (kind < 5.5F) return (1.0F - t).xxx;
    static const float3 iron[8] = {float3(0.00F, 0.00F, 0.04F), float3(0.13F, 0.00F, 0.40F), float3(0.45F, 0.00F, 0.60F), float3(0.76F, 0.09F, 0.50F), float3(0.93F, 0.34F, 0.12F), float3(0.99F, 0.62F, 0.02F), float3(1.00F, 0.87F, 0.30F), float3(1.00F, 1.00F, 0.94F)};
    static const float3 rainbow[8] = {float3(0.02F, 0.00F, 0.25F), float3(0.02F, 0.10F, 0.75F), float3(0.00F, 0.50F, 0.90F), float3(0.00F, 0.75F, 0.45F), float3(0.45F, 0.85F, 0.05F), float3(1.00F, 0.85F, 0.00F), float3(1.00F, 0.35F, 0.00F), float3(0.95F, 0.90F, 0.90F)};
    const float x = t * 7.0F; const int i = min(int(x), 6); const float f = x - float(i);
    return kind < 6.5F ? lerp(iron[i], iron[i + 1], f) : lerp(rainbow[i], rainbow[i + 1], f);
}
float3 HeatPicture(float light, float2 uv, float2 pixel) {
    const float celsius = 300.0F * sqrt(sqrt(max(light, 0.0F))) - 273.15F + 0.12F * (EyeNoise(pixel, 0.0F) - 0.5F); // a good camera tells a tenth of a degree apart
    return HeatPalette((celsius - gVision.y) / max(gVision.z - gVision.y, 0.1F), gVision.x);
}
#endif
