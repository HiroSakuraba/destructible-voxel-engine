#ifndef DVE_GROUND_FIELDS_HLSLI
#define DVE_GROUND_FIELDS_HLSLI
// shaders/common/ground_fields.hlsli
// Ground state math: wetness stores, traffic response, snow looks, print depth, the page hash and
// the contrast-preserving anti-tiling combine. Like paint_wear.hlsli, this file is read by the
// shader compiler and, through src/ground_fields.cpp, by the C++ compiler: one text, one result.
// So: no swizzles, no HLSL-only words, no implicit vector/scalar promotion.

// Rates, per second. The wet map today wets in 12 s and dries in 60 s (180 s sheltered); these
// split that single store into a fast surface film and a slow pore store.
#define DVE_GROUND_FILM_GAIN (1.0F / 20.0F)
#define DVE_GROUND_FILM_DRY (1.0F / 90.0F)
#define DVE_GROUND_SOAK_GAIN (1.0F / 600.0F)
#define DVE_GROUND_SOAK_DRY (1.0F / 3600.0F)

// The page table hash. CPU inserts with it, the shader probes with it: they must agree bit for bit.
uint GroundHash(uint a, uint b, uint c) {
    uint h = a * 0x8da6b343u ^ b * 0xd8163841u ^ c * 0xcb1ab31fu;
    h ^= h >> 16u; h *= 0x7feb352du; h ^= h >> 15u; h *= 0x846ca68bu; h ^= h >> 16u;
    return h;
}
// Brick x and z in 16 bits each; brick y in 14 bits and the face in 3 above it.
uint GroundPackXZ(int bx, int bz) { return (uint(bx) & 0xFFFFu) | ((uint(bz) & 0xFFFFu) << 16u); }
uint GroundPackYFace(int by, uint face) { return (uint(by) & 0x3FFFu) | ((face & 7u) << 14u); }

struct GroundWet { float film; float soak; };
// One step of the two stores. Film follows the rain on open ground; pores fill only while there is
// film, and empty six times slower than they fill: the lag that makes ground stay dark after rain.
GroundWet GroundWetStep(GroundWet w, float rain, float open, float porosity, float seconds) {
    const float target = saturate(rain) * saturate(open);
    GroundWet o;
    o.film = w.film + clamp(target - w.film, -DVE_GROUND_FILM_DRY * seconds, DVE_GROUND_FILM_GAIN * seconds);
    const float soakTarget = w.film > 0.0F ? porosity : 0.0F;
    const float rate = soakTarget > w.soak ? DVE_GROUND_SOAK_GAIN * seconds : DVE_GROUND_SOAK_DRY * seconds;
    o.soak = w.soak + clamp(soakTarget - w.soak, -rate, rate);
    return o;
}
struct GroundWetLook { float darken; float gloss; };
// Pores darken (DVE's existing 0.60 floor from wet_ground.hlsli); film glosses whatever the porosity.
GroundWetLook GroundWetShade(GroundWet w, float porosity) {
    GroundWetLook l;
    l.darken = lerp(1.0F, 0.60F, saturate(w.soak) * saturate(porosity * 2.0F));
    l.gloss = saturate(w.film * 1.6F);
    return l;
}
// 0..2 for the Surface preset: film and pores give squelch up to 1, standing water the rest.
float GroundWetAudio(GroundWet w, float puddleMeters) {
    return saturate(w.film + 0.5F * w.soak) + saturate(puddleMeters / 0.03F);
}

// Multi-stop response: value at traffic 0, at stopA, at stopB and at 1, linear between.
// (dirt darkens first, then polish lightens, then the substrate shows through.)
float GroundCurve4(float t, float v0, float vA, float vB, float v1, float stopA, float stopB) {
    t = saturate(t);
    if (t < stopA) return lerp(v0, vA, t / max(stopA, 1.0e-4F));
    if (t < stopB) return lerp(vA, vB, (t - stopA) / max(stopB - stopA, 1.0e-4F));
    return lerp(vB, v1, (t - stopB) / max(1.0F - stopB, 1.0e-4F));
}

// Alvarado et al. 2022: stress over a loose layer of depth L0 and Young modulus E compresses it by
// L0 * sigma / E, plastically (only ever deeper), never past L0.
float GroundPrintDepth(float forceNewtons, float areaSquareMeters, float youngModulusPa, float looseDepthMeters) {
    if (!(youngModulusPa > 0.0F) || !(areaSquareMeters > 0.0F)) return 0.0F;
    const float sigma = max(forceNewtons, 0.0F) / areaSquareMeters;
    return min(looseDepthMeters, looseDepthMeters * sigma / youngModulusPa);
}
// How much stiffer each snow state is than fresh snow, and how soaked soil softens.
float GroundSnowStiffness(uint state) {
    if (state == 2u) return 2.0F;   // settled
    if (state == 3u) return 6.0F;   // compacted
    if (state == 4u) return 1.5F;   // wet: heavy but soft
    if (state == 5u) return 40.0F;  // icy: barely prints
    return 1.0F;                    // fresh, churned
}
float GroundSoakSoftening(float soak) { return 1.0F - 0.6F * saturate(soak); }

struct GroundSnowLook { float albedo; float roughness; float sparkle; };
GroundSnowLook GroundSnowShade(uint state, float depthMeters) {
    GroundSnowLook l; l.albedo = 0.90F; l.roughness = 0.75F; l.sparkle = 1.0F;
    if (state == 2u) { l.albedo = 0.85F; l.sparkle = 0.6F; }
    if (state == 3u) { l.albedo = 0.78F; l.roughness = 0.55F; l.sparkle = 0.2F; }
    if (state == 4u) { l.albedo = 0.62F; l.roughness = 0.35F; l.sparkle = 0.1F; }
    if (state == 5u) { l.albedo = 0.70F; l.roughness = 0.08F; l.sparkle = 0.0F; }
    if (state == 6u) { l.albedo = 0.55F; l.roughness = 0.80F; l.sparkle = 0.0F; }
    const float cover = saturate(depthMeters / 0.03F); // thinner than 3 cm lets the ground through
    l.albedo *= cover; l.sparkle *= cover;
    return l;
}

// Contrast-preserving combine for the anti-tiling taps (section 3.2). w0..w3 are DVE's band
// weights; 'sharpen' is a contrast exponent on the weights, as in Mikkelsen's hex-tiling (1 = plain). The returned gain applies to the
// luminance deviation only, so colours do not drift.
struct UntiledVp { float w0; float w1; float w2; float w3; float gain; };
UntiledVp UntiledVpWeights(float w0, float w1, float w2, float w3, float sharpen) {
    UntiledVp v;
    const float p = max(sharpen, 1.0F);
    v.w0 = pow(max(w0, 0.0F), p); v.w1 = pow(max(w1, 0.0F), p); v.w2 = pow(max(w2, 0.0F), p); v.w3 = pow(max(w3, 0.0F), p);
    const float sum = max(v.w0 + v.w1 + v.w2 + v.w3, 1.0e-6F);
    v.w0 /= sum; v.w1 /= sum; v.w2 /= sum; v.w3 /= sum;
    v.gain = 1.0F / sqrt(max(v.w0 * v.w0 + v.w1 * v.w1 + v.w2 * v.w2 + v.w3 * v.w3, 1.0e-6F));
    return v;
}
// avgLum: luminance of the weighted average; meanLum: the picture's mean luminance.
// Returns how much to add to every channel. Exactly 0 when one tap has all the weight.
float UntiledVpLift(float avgLum, float meanLum, float gain) {
    if (!(gain > 1.0F)) return 0.0F;              // one tap carries everything: untouched, bit for bit
    const float lum = meanLum + (avgLum - meanLum) * gain;
    const float knee = 0.85F, over = max(lum - knee, 0.0F);
    const float soft = max(min(lum, knee) + over / (1.0F + over / (1.0F - knee)), 0.0F); // soft clip above the knee, in the spirit of Burley's soft-clipping operator
    return soft - avgLum;
}

#endif
