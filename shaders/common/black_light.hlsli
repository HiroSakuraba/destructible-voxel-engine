#ifndef DVE_BLACK_LIGHT_HLSLI
#define DVE_BLACK_LIGHT_HLSLI
// Ultraviolet light: the eye sees next to nothing of it, but some matter takes it in and gives visible light back.
// place: xyz the lamp, w strength. way: xyz where it points, w cosine of half its cone. more: x violet that leaks out of the
// lamp, y 0 longwave .. 1 shortwave, z seconds since it went out (below 0: it is on), w metres at which it has its strength.
float UltravioletAt(float4 place, float4 way, float4 more, float3 p, float3 n, float wrap) {
    if (place.w <= 0.0F) return 0.0F;
    const float3 to = place.xyz - p; const float d2 = dot(to, to), far = max(more.w, 0.05F) * max(more.w, 0.05F); const float3 l = to / sqrt(max(d2, 1.0e-6F));
    const float cone = way.w <= -0.99F ? 1.0F : smoothstep(way.w, lerp(way.w, 1.0F, 0.45F), dot(-l, way.xyz));
    return place.w * cone * far / (d2 + 0.12F * far) * saturate((dot(n, l) + wrap) / (1.0F + wrap));
}
// Shortwave tubes have a dark filter: much less gets past it
float3 VioletOf(float4 more) { return more.z < 0.0F ? float3(0.20F, 0.015F, 1.0F) * more.x * (1.0F - 0.7F * more.y) : 0.0F.xxx; }
// What is left of the glow after the lamp went out: bright for a moment, then long and faint. after: seconds to a third.
float AfterGlow(float4 more, float after) { return more.z < 0.0F ? 1.0F : after <= 0.0F ? 0.0F : 0.55F / (1.0F + 2.0F * more.z / after); }

float GlowHash(int3 c, uint salt) {
    uint h = (uint)c.x * 374761393u ^ (uint)c.y * 668265263u ^ (uint)c.z * 2147483647u ^ salt * 1274126177u;
    h = (h ^ (h >> 13u)) * 1274126177u; h = (h ^ (h >> 16u)) * 2654435769u; return float((h ^ (h >> 15u)) & 0xFFFFFFu) / 16777215.0F;
}
float GlowNoise(float3 p, uint salt) {
    const float3 cell = floor(p); float3 f = p - cell; f = f * f * (3.0F - 2.0F * f); const int3 c = int3(cell); float s = 0.0F;
    [unroll] for (int k = 0; k < 8; ++k) { const int3 o = int3(k & 1, (k >> 1) & 1, k >> 2); const float3 w = lerp(1.0F - f, f, float3(o)); s += w.x * w.y * w.z * GlowHash(c + o, salt); }
    return s;
}
// How the light of glowing minerals lies in stone. body: rgb by longwave, w seconds of afterglow. shorter: rgb by shortwave, w 1: only what is pale glows.
// seam, spot: two more minerals; seam.w metres between patches (0: none), spot.w share of the stone they take.
float3 MineralGlow(float4 body, float4 shorter, float4 seam, float4 spot, float shortwave, float3 p, float3 base) {
    const float bright = dot(base, float3(0.30F, 0.55F, 0.15F)), rusty = saturate((base.r - base.b) / max(base.r, 0.02F) * 1.25F - 0.30F); // iron eats the glow
    const float clean = smoothstep(0.10F, 0.50F, bright) * (1.0F - 0.80F * rusty), pale = lerp(1.0F, clean, shorter.w);
    // No two layers took in the same traces: the strength wanders along the way the stone grew
    const float layer = GlowNoise(float3(p.x * 2.5F, p.y * 26.0F, p.z * 2.5F), 29u), wide = GlowNoise(p * 1.3F, 31u);
    float3 glow = lerp(body.rgb, shorter.rgb, shortwave) * pale * lerp(1.0F, 0.35F + 0.65F * layer + 0.55F * wide, shorter.w);
    if (seam.w > 0.0F && spot.w > 0.0F) {
        const float3 q = p / seam.w, bent = q + 0.45F * float3(GlowNoise(q * 1.7F, 3u), GlowNoise(q * 1.7F, 5u), GlowNoise(q * 1.7F, 7u));
        const float a = GlowNoise(bent, 17u), b = GlowNoise(bent * 1.3F + 40.0F, 19u), want = 1.0F - 0.62F * spot.w;
        // In dripstone they colour whole layers softly; in rock they are grains that crowd together in places, and thin veins
        const float ring = GlowNoise(float3(bent.x * 0.8F, p.y / seam.w * 9.0F, bent.z * 0.8F), 23u);
        const float softA = smoothstep(want - 0.22F, want + 0.10F, 0.55F * a + 0.50F * ring), softB = smoothstep(want - 0.22F, want + 0.10F, 0.55F * b + 0.50F * (1.0F - ring));
        const float grain = GlowNoise(p * 95.0F, 11u), coarse = GlowNoise(p * 38.0F, 13u), crowdA = saturate((a - want + 0.30F) * 2.6F), crowdB = saturate((b - want + 0.30F) * 2.6F);
        const float vein = smoothstep(0.045F, 0.012F, abs(GlowNoise(bent * 1.1F + 80.0F, 37u) - 0.5F) + 0.02F * coarse);
        const float grainA = max(smoothstep(0.80F - 0.40F * crowdA, 0.84F - 0.36F * crowdA, 0.55F * grain + 0.50F * coarse), vein * saturate(crowdA + 0.25F)) , grainB = smoothstep(0.80F - 0.40F * crowdB, 0.84F - 0.36F * crowdB, 0.55F * (1.0F - grain) + 0.50F * (1.0F - coarse));
        const float drip = shorter.w;
        glow = lerp(glow, seam.rgb * (drip > 0.5F ? pale : 1.0F), saturate(lerp(grainA, 0.85F * softA, drip)));
        glow = lerp(glow, spot.rgb * (drip > 0.5F ? pale : 1.0F), saturate(lerp(grainB, 0.85F * softB, drip)));
    }
    return glow;
}
#endif
