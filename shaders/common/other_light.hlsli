#ifndef DVE_OTHER_LIGHT_HLSLI
#define DVE_OTHER_LIGHT_HLSLI
// What a surface is to an eye that sees infrared, or heat. docs/VEGETATION.md, "Other eyes".
// gBand: x 0 visible, 1 infrared, 2 heat; y 1 black and white, 2 Aerochrome film, 3 false colour; z, w strength and cosine of the infrared lamp
// beside the eye. gBandMore: x metres at which that lamp has its strength; y, z, w Celsius: the air, what full sun adds, the sky overhead.

// The colours a camera records for a surface: near infrared, and what is left of red and green
float3 InfraredChannels(float infrared, float3 seen) {
    if (gBand.y > 2.5F) return float3(infrared, 0.75F * infrared + 0.25F * seen.r, 0.60F * infrared + 0.40F * seen.r);
    if (gBand.y > 1.5F) return float3(infrared, seen.r, seen.g);
    return infrared.xxx;
}
// Living green throws back about half of the near infrared (cells full of air), dark or not; stone and soil a little more than of red.
float InfraredOf(float3 base, float living, float given) {
    if (given >= 0.0F) return given;
    const float grey = dot(base, float3(0.30F, 0.55F, 0.15F)), dull = pow(saturate(0.75F * base.r + 0.25F * grey), 0.85F);
    const float green = max(living, saturate((base.g - max(0.97F * base.r, base.b)) / max(base.g, 0.02F) * 5.0F));
    return lerp(dull, saturate(0.42F + 0.55F * grey), green);
}
float Warmth(float celsius) { const float k = max(celsius + 273.15F, 1.0F) / 300.0F; return k * k * k * k; }
// Heat radiation that reaches the eye. more: Celsius above the air; gives: share of a black body's, 0: by kind. Bare metal gives little and mirrors the cold sky.
float3 HeatLight(float3 n, float3 v, float3 base, float metal, float living, float more, float gives, float sunlit, float open) {
    const float grey = dot(base, float3(0.30F, 0.55F, 0.15F)), nv = saturate(dot(n, v)), up = saturate(n.y);
    const float t = gBandMore.y + more + gBandMore.z * sunlit * (1.0F - 0.75F * grey) * lerp(1.0F, 0.30F, living) - 2.5F * up * open * (1.0F - sunlit) * (1.0F - 0.5F * living)
        + 0.12F * gBandMore.z * open * (1.0F - grey) * (1.0F - 0.6F * living) - 0.08F * gBandMore.z * living; // light of the sky warms too; leaves give off water
    const float e = (gives > 0.0F ? gives : lerp(living > 0.5F ? 0.97F : 0.94F, 0.12F, metal)) * (1.0F - 0.45F * pow(1.0F - nv, 5.0F));
    const float3 r = reflect(-v, n); const float other = lerp(gBandMore.y - 1.0F, gBandMore.w, smoothstep(-0.05F, 0.55F, r.y) * open);
    return (e * Warmth(t) + (1.0F - e) * Warmth(other)).xxx;
}
#endif
