// Clear crystals of solid graphs in dve_player, drawn after everything else.
//
// The view ray is bent into the crystal and followed through its own flat faces: cracks, bubbles, needles and specks,
// absorption by colour zones, clouds, veils and inner reflections, then out again and on through its neighbours. What
// lies behind comes from the finished picture where the ray crosses something visible, else from the sky.
// Materials, flaws and formulas are those of crystal_game.hlsl; only the lights are DVE's sun, sky and shadows.
#if !defined(DVE_NO_CLEAR) && !defined(DVE_SOLID_STONES)
#define DVE_CRYSTAL_RELIEF // plates that throw a picture
#endif
#include "crystal/common/mineral_trace.hlsli"
#include "crystal/player_crystal_shared.hlsli"
#include "common/black_light.hlsli"
#include "common/other_light.hlsli"
// Where the strongest light comes from: the sun, or a lamp when there is none. x in the specimen.
float3 ToLight(float3 x) { return gLampPlace.w > 0 && gSunDirectionIntensity.w <= 0 ? normalize(gLampPlace.xyz - ToWorld(x)) : gSunDirectionIntensity.xyz; }
float3 LightHere(float3 x) { return gLampPlace.w > 0 && gSunDirectionIntensity.w <= 0 ? gLampColor.rgb * UltravioletAt(gLampPlace, gLampWay, float4(0, 0, -1, gLampColor.w), ToWorld(x), ToLight(x), 0) : gSunColorShadowStrength.rgb * gSunDirectionIntensity.w; }
#include "common/cascaded_shadow_map.hlsli"
#include "common/lamp_maps.hlsli"

DVE_LIVE_IMAGE(2,1) Texture2D<float4> gBehind : register(t2);
DVE_LIVE_IMAGE(2,1) SamplerState gBehindSampler : register(s2);
DVE_LIVE_IMAGE(3,1) TextureCube<float4> gDiffuseIrradiance : register(t3);
DVE_LIVE_IMAGE(3,1) SamplerState gDiffuseSampler : register(s3);
DVE_LIVE_IMAGE(4,1) TextureCube<float4> gSpecularPrefilter : register(t4);
DVE_LIVE_IMAGE(4,1) SamplerState gSpecularSampler : register(s4);
DVE_LIVE_IMAGE(5,1) Texture2D<float> gStaticShadow : register(t5);
DVE_LIVE_IMAGE(5,1) SamplerComparisonState gStaticShadowSampler : register(s5);
DVE_LIVE_IMAGE(6,1) Texture2D<float> gDynamicShadow : register(t6);
DVE_LIVE_IMAGE(6,1) SamplerComparisonState gDynamicShadowSampler : register(s6);

// ---- light ----------------------------------------------------------------------------------
static float3 gSunLight = 0;      // sunlight on a surface facing it, 0 in shadow
static float3 gToSun = 0;         // in the specimen
static float3 gOtherLight[4]; static float3 gToOther[4]; // the lamps besides that strongest light
static float gEyeFar = 0;         // metres from the camera to the face being shaded

float3 Turned(float3 d) { float s = sin(gEnvironmentParameters.x), c = cos(gEnvironmentParameters.x); return float3(c * d.x + s * d.z, d.y, -s * d.x + c * d.z); }
// Radiance of a white surface under the sky
float3 SkyDiffuse(float3 n) { return gDiffuseIrradiance.SampleLevel(gDiffuseSampler, Turned(ToWorldDirection(n)), 0).rgb * (max(gEnvironmentParameters.y, 0) / kPi); }
float3 Sky(float3 d, float rough) { return gSpecularPrefilter.SampleLevel(gSpecularSampler, Turned(ToWorldDirection(d)), saturate(rough) * gEnvironmentParameters.w).rgb * max(gEnvironmentParameters.y, 0); }
// The sun as a soft spot, wider on rough faces
// A lamp also lights what stands around it, which a stone mirrors as a soft glow
float3 SunSpot(float3 d, float rough) {
    const float s = .0009F + rough * rough * .35F, off = 1 - dot(d, gToSun); float3 spot = gSunLight * min(exp(-off / s) / (2 * kPi * s), 60.0F);
    if (gLampPlace.w > 0 && gSunDirectionIntensity.w <= 0) spot += gSunLight * (120.0F * exp(-off / .0004F) + .40F * exp(-off / .06F) + .10F * exp(-off / .5F));
    [unroll] for (uint k = 0u; k < 4u; ++k) { const float o = 1 - dot(d, gToOther[k]); spot += gOtherLight[k] * (min(exp(-o / s) / (2 * kPi * s), 60.0F) + 120.0F * exp(-o / .0004F) + .40F * exp(-o / .06F) + .10F * exp(-o / .5F)); }
    return spot;
}

float ShadowNoise(float2 p) { return frac(52.9829189F * frac(dot(p, float2(0.06711056F, 0.00583715F)))); }
float ShadowTile(Texture2D<float> atlas, SamplerComparisonState comparison, float2 uv, float depth, float4 scaleOffset, float angle) {
    const float2 texel = gShadowAtlasTexelBias.xy, lo = scaleOffset.zw + .5F * texel, hi = scaleOffset.zw + scaleOffset.xy - .5F * texel;
    float sum = 0;
    [unroll] for (uint i = 0u; i < 8u; ++i) {
        const float r = sqrt((float(i) + .5F) / 8.0F) * 2.0F, a = float(i) * 2.39996323F + angle;
        sum += atlas.SampleCmpLevelZero(comparison, clamp(uv + float2(cos(a), sin(a)) * r * texel, lo, hi), depth);
    }
    return sum / 8.0F;
}
// Shadows of lamp k; of the black light
uint ShadowTaps() { return (uint)gCascadeDepth[0].w; }
float LampVisibility(uint k, float3 world, float2 pixel) {
    return LampShadowMap(gStaticShadow, gStaticShadowSampler, gDynamicShadow, gDynamicShadowSampler, gLamp[k * 4u + 3u], gShadowGrid, gLamp[k * 4u].xyz, gLamp[k * 4u + 1u].xyz, world, 0, gShadowAtlasTexelBias.xy, ShadowTaps(), ShadowNoise(pixel) * 6.2831853F);
}
float BlackLightVisibility(float3 world, float2 pixel) {
    return LampShadowMap(gStaticShadow, gStaticShadowSampler, gDynamicShadow, gDynamicShadowSampler, gUvShadow, gShadowGrid, gUvPlace.xyz, gUvWay.xyz, world, 0, gShadowAtlasTexelBias.xy, ShadowTaps(), ShadowNoise(pixel) * 6.2831853F);
}
float SunMaps(float3 world, float2 pixel) {
    const uint cascades = min((uint)gCameraForwardCascadeCount.w, 4u);
    if (cascades == 0u) return 1;
    const float view = max(dot(world - gCameraWorldPosition.xyz, gCameraForwardCascadeCount.xyz), 0);
    if (view > gCascadeSplitFar[cascades - 1u]) return 1;
    const uint c = min(SelectShadowCascade(view, gCascadeSplitFar), cascades - 1u);
    const float radius = max(gCascadeCenterRadius[c].w, 1e-5F);
    const float3 r = world - gCascadeCenterRadius[c].xyz;
    const float2 uv = float2(dot(r, gCascadeRight[c].xyz), -dot(r, gCascadeUp[c].xyz)) / radius * .5F + .5F;
    if (any(uv < 0) || any(uv > 1)) return 1;
    const float depth = (dot(world, gCascadeForward[c].xyz) - gCascadeDepth[c].x - gShadowAtlasTexelBias.z) / max(gCascadeDepth[c].y - gCascadeDepth[c].x, 1e-5F);
    if (depth > 1) return 1;
    if (gCascadeDepth[0].z > 0) {
        ShadowLens l; l.wide = radius; l.nearest = gCascadeDepth[c].x; l.farthest = gCascadeDepth[c].y; l.lamp = 0; l.size = gCascadeDepth[0].z;
        return lerp(1.0F, SoftShadow(gStaticShadow, gStaticShadowSampler, gDynamicShadow, gDynamicShadowSampler, l, uv, dot(world, gCascadeForward[c].xyz) - gShadowAtlasTexelBias.z, float3(0, 0, -1), gCascadeAtlasScaleOffset[c], gShadowAtlasTexelBias.xy, (uint)gCascadeDepth[0].w, ShadowNoise(pixel) * 6.2831853F), saturate(gSunColorShadowStrength.w));
    }
    const float2 at = uv * gCascadeAtlasScaleOffset[c].xy + gCascadeAtlasScaleOffset[c].zw; const float angle = ShadowNoise(pixel) * 6.2831853F;
    const float lit = min(ShadowTile(gStaticShadow, gStaticShadowSampler, at, depth, gCascadeAtlasScaleOffset[c], angle),
                          ShadowTile(gDynamicShadow, gDynamicShadowSampler, at, depth, gCascadeAtlasScaleOffset[c], angle));
    return lerp(1.0F, lit, saturate(gSunColorShadowStrength.w));
}
float SunVisibility(float3 world, float2 pixel) {
    if (gLampPlace.w > 0 && gSunDirectionIntensity.w <= 0) return LampVisibility(0u, world, pixel);
    return SunMaps(world, pixel) * lerp(1.0F, CloudShade(world, gCloudShade, gCloudField), saturate(gSunColorShadowStrength.w));
}

bool IsClear(Hit h) { return h.prim != kNoPrim && int(materials[h.material].base.w + .5F) == 1; }
// Sunlight that reaches x: its own specimen by rays, everything else by the shadow maps. The shadow maps also hold the
// clear crystals, so they are read beyond the specimen.
static uint gOwn = kNoPrim; // a stone that is not clear works out itself how much of the light gets into it
float LeaveSpecimen(float3 x, float3 way) { const float3 inv = 1 / way, a = (nodes[0].lo - x) * inv, b = (nodes[0].hi - x) * inv, m = max(a, b); return max(min(m.x, min(m.y, m.z)), 0); }
float3 SunAt(float3 x, float2 pixel) {
    if (gSunDirectionIntensity.w <= 0 && gLampPlace.w <= 0) return 0;
    float3 light = LightHere(x), inv = 1 / gToSun, a = (nodes[0].lo - x) * inv, b = (nodes[0].hi - x) * inv, m = max(a, b);
    float leave = max(min(m.x, min(m.y, m.z)), 0), from = 2e-3F;
    [loop] for (int i = 0; i < 4 && gCrystal.x <= 0; ++i) {
        Hit h; if (!SceneTrace(x + gToSun * from, gToSun, leave, -1, h)) break;
        if (h.prim == gOwn && gOwn != kNoPrim) { from += h.t + 1e-4F; float3 e_; from += ExitCrystal(h.prim, x + gToSun * from, gToSun, e_) + 1e-4F; continue; }
        if (!IsClear(h)) return light * .04F;
        light *= .80F * exp(-materials[h.material].zoneA.xyz * prims[h.prim].tone * prims[h.prim].halfW * .5F);
        float3 en; from += h.t + 1e-4F; from += ExitCrystal(h.prim, x + gToSun * from, gToSun, en) + 1e-4F;
    }
    float3 out_ = ToWorld(x + gToSun * (leave + .02F));
    return light * SunVisibility(out_ + ToLight(x) * (gShadowAtlasTexelBias.w + 2.5F * gCrystal.x * gCrystal.y), pixel);
}
void FindOtherLamps(float3 x, float2 pixel) {
    const bool sun = gSunDirectionIntensity.w > 0; const float3 world = ToWorld(x);
    [loop] for (uint k = 0u; k < 4u; ++k) {
        gOtherLight[k] = 0; gToOther[k] = float3(0, 1, 0); const float4 place = gLamp[k * 4u]; if (place.w <= 0 || (k == 0u && !sun)) continue;
        const float3 way = normalize(place.xyz - world); const float e = UltravioletAt(place, gLamp[k * 4u + 1u], float4(0, 0, -1, gLamp[k * 4u + 2u].w), world, way, 0); if (e <= 1e-5F) continue;
        gToOther[k] = ToSpecimenDirection(way); gOtherLight[k] = gLamp[k * 4u + 2u].rgb * (e * LampVisibility(k, world + way * (.004F + 2.5F * gCrystal.x * gCrystal.y + (gOwn == kNoPrim ? 0 : min(LeaveSpecimen(x, gToOther[k]) * gCrystal.y, .8F * length(place.xyz - world)))), pixel));
    }
}
float3 Lit(float3 n) { float3 l = SkyDiffuse(n) + gSunLight * (saturate(dot(n, gToSun)) / kPi); [unroll] for (uint k = 0u; k < 4u; ++k) l += gOtherLight[k] * (saturate(dot(n, gToOther[k])) / kPi); return l; }

// ---- the picture behind ---------------------------------------------------------------------------
bool OnPicture(float3 world, out int2 pixel, out float far) {
    float4 c = mul(gViewProjection, float4(world, 1)); far = distance(world, gCameraWorldPosition.xyz); float2 s = c.xy / max(c.w, 1e-6F) * .5F + .5F; pixel = int2(s * gPicture.xy);
    return c.w > 0 && all(s > 0) && all(s < 1);
}
// Where the straight line from a to a + d * len (specimen) crosses something the camera sees. Steps grow with distance.
bool PictureHit(float3 a, float3 d, float len, int steps, out float t, out float3 color) {
    t = len; color = 0; float3 x0 = ToWorld(a), v = ToWorld(a + d * len) - x0; float whole = length(v), before = 0; int2 p; float far; if (whole < 1e-6F) return false;
    float grow = pow(whole / min(whole, .02F * gCrystal.y) + 1.0F, 1.0F / float(steps)), first = whole / (pow(grow, float(steps)) - 1.0F + 1e-6F), size = 1;
    bool even = grow < 1.02F;
    [loop] for (int i = 1; i <= steps; ++i) {
        size *= grow; float at = even ? whole * float(i) / float(steps) : min(first * (size - 1), whole);
        if (!OnPicture(x0 + v * (at / whole), p, far)) return false;
        float seen = gBehind.Load(int3(p, 0)).a, slack = (at - before) * 1.2F + .01F * gCrystal.y + gCrystal.x * gCrystal.y;
        if (seen > 0 && seen <= far + 1e-4F && seen > far - slack && seen > gEyeFar - .02F * gCrystal.y) {
            float lo = before, hi = at;
            [unroll] for (int k = 0; k < 4; ++k) { float mid = .5F * (lo + hi); int2 q; if (!OnPicture(x0 + v * (mid / whole), q, far)) break; float s = gBehind.Load(int3(q, 0)).a; if (s > 0 && s <= far + 1e-4F && s > far - slack) { hi = mid; p = q; } else lo = mid; }
            t = len * hi / whole; color = gBehind.Load(int3(p, 0)).rgb; return true;
        }
        before = at;
    }
    return false;
}
// Something solid met by a ray through the specimen's own geometry. False when the camera looks right through that place: it has been broken away.
bool SolidSeen(Hit h, float3 x, float3 d, out float3 color) {
    int2 p; float far, slack = .02F * gCrystal.y + 2.5F * gCrystal.x * gCrystal.y;
    if (OnPicture(ToWorld(x), p, far)) { float4 b = gBehind.Load(int3(p, 0)); if (b.a > 0 && abs(b.a - far) < slack) { color = b.rgb; return true; } if (gCrystal.x > 0 && (b.a == 0 || b.a > far + 2 * slack)) { color = 0; return false; } }
    Material m = materials[h.material]; float3 n = dot(h.smoothN, d) < 0 ? h.smoothN : h.n, base = h.painted <= -2 ? UnpackColor(h.painted) : lerp(m.base.xyz, m.base2.xyz, h.painted >= 0 ? h.painted : .5F) * (h.prim == kNoPrim ? 1.0F : prims[h.prim].tone);
    color = m.base.w > 1.5F ? base * Sky(reflect(d, n), max(m.surface.x, .2F)) * .8F : base * Lit(n) * .75F; return true;
}
// Light from outside the specimen arriving against direction d
float3 Beyond(float3 x, float3 d, float rough) { float t; float3 c; if (PictureHit(x, d, 60.0F / gCrystal.y, 14, t, c)) return c; return Sky(d, rough) + SunSpot(d, rough); }
// ---- clear minerals ---------------------------------------------------------------------
float3 PathAbsorption(Material m, uint i, float3 o, float3 v, float len) {
    Prim c = prims[i]; float along = dot(v, c.axis); float3 two = m.pleo.w > 0 ? 1 - (1 - along * along) * .5F * (1 - m.pleo.xyz) : 1.0F;
    if (int(m.zoneB.w + .5F) == 0) return m.zoneA.xyz * c.tone * two;
    float3 s = 0; [loop] for (int k = 0; k < 4 + gMore; ++k) s += Absorption(m, c, o + v * (len * (float(k) + .5F) / 4.0F)); return s * .25F * two;
}
float PathScattering(Material m, uint i, float3 o, float3 v, float len) { if (m.cloud.x <= 0) return 0; len = min(len, 1.5F / m.cloud.x); return .5F * (Scattering(m, prims[i], o + v * (len * .18F)) + Scattering(m, prims[i], o + v * (len * .78F))); }
bool Within(uint i, float3 x) { Prim p = prims[i]; float3 r = x - p.center; for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; if (dot(q.xyz, r) > q.w - 2e-4F) return false; } if (p.dome > 0 && DomeGauge(p, r) > -2e-4F) return false; return p.planeCount > 0 && !Chipped(p, r); }
// Light that reaches y from direction b inside the crystal, after up to two inner reflections
float3 InnerLight(Material m, uint cur, float ior, float3 y, float3 b, float3 a, float3 rest, float cloudy) {
    float3 L = 0, T = 1; const float3 gone = a + cloudy * .55F;
    [loop] for (int i = 0; i < 2 + gMore; ++i) {
        float3 bn, w; y += b * 3e-5F; const float len = ExitCrystal(cur, y, b, bn); const float3 left = exp(-gone * len);
        L += T * (1 - left) * rest * (cloudy * .55F) / max(gone, 1e-4F); T *= left; const bool leaves = ClearRefract(b, -bn, ior, w); const float R = leaves ? ClearDielectricFresnel(-dot(b, -bn), ior, 1) : 1.0F;
        if (leaves) L += T * (1 - R) * (Sky(w, .12F) + SunSpot(w, .12F)); T *= R; y += b * len; b = reflect(b, bn);
    }
    return lerp(L + T * rest, rest, .3F);
}
// Voxels stand a little beside the crystal's true faces
float3 PushInside(uint i, float3 x) {
    Prim p = prims[i]; if (p.planeCount == 0) { float3 r = x - p.center; float l = length(r); return l < p.halfW * .999F ? x : p.center + r * (p.halfW * .999F / l); }
    [unroll] for (int pass = 0; pass < 2; ++pass) for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; float e = q.w - dot(q.xyz, x - p.center); if (e < 1e-4F) x += q.xyz * (e - 1.5e-4F); }
    if (p.dome > 0) { const float3 r = x - p.center; const float l = 1 + DomeGauge(p, r); if (l > .9998F) x = p.center + r * (.9997F / l); }
    return x;
}

#ifndef DVE_DENOISER_GUIDE
#include "crystal/player_gem.hlsli"
#endif
#ifdef DVE_SOLID_STONES
#include "crystal/player_stone.hlsli"
#endif

// ---- still water --------------------------------------------------------------------------
float RippleHeight(float2 w) { return .60F * Noise(float3(w * 1.7F, 3.0F), 71u) + .28F * Noise(float3(w * 5.3F, 9.0F), 72u) + .12F * Noise(float3(w * 14.0F, 5.0F), 73u); }
// The picture where a ray leaves it, for mirror images of what is above the frame
float3 PictureEdge(float3 a, float3 d, float len) {
    float lo = 0, hi = len; int2 p; float far;
    [loop] for (int i = 0; i < 12; ++i) { const float mid = .5F * (lo + hi); if (OnPicture(ToWorld(a + d * mid), p, far)) lo = mid; else hi = mid; }
    if (!OnPicture(ToWorld(a + d * lo), p, far)) return 0;
    float3 sum = 0; [unroll] for (int k = -3; k <= 3; ++k) { const float4 b = gBehind.Load(int3(clamp(p + int2(k * 9, 2), int2(0, 0), int2(gPicture.xy) - 1), 0)); sum += min(b.rgb, 2.0F); }
    return sum / 7.0F;
}
// Slope of the rings that drops make: a train of waves that runs outwards at a foot a second, longer and lower as it goes
float2 RingSlope(float2 w, float pixel) {
    float2 sum = 0;
    [loop] for (uint k = 0u; k < 8u; ++k) {
        if (gRing[k].w <= 0) continue; const float2 d = w - gRing[k].xy; const float far = max(length(d), 1e-3F), age = gRing[k].z, front = .27F * age, back = far - front;
        if (abs(back) > .16F) continue; const float wave = .022F + .020F * age;
        sum += d / far * (gRing[k].w * .55F * exp(-1.5F * age) * exp(-back * back / (2.6F * wave * wave)) * cos(6.2831853F * back / wave) * smoothstep(0, .02F, far) * saturate(1.5F - 2 * pixel / wave));
    }
    return sum;
}
float4 ShadeWater(CrystalPoint p, Material m) {
    const float3 x = p.x, eye = ToSpecimen(gCameraWorldPosition.xyz), d = normalize(x - eye); const float metres = gCrystal.y;
    gEyeFar = distance(ToWorld(x), gCameraWorldPosition.xyz); gToSun = ToSpecimenDirection(ToLight(x));
    const float3 sunHere = LightHere(x); gSunLight = sunHere * SunVisibility(ToWorld(x) + ToLight(x) * (gShadowAtlasTexelBias.w + .01F), p.clip.xy); FindOtherLamps(x, p.clip.xy);
    float3 up = normalize(p.n); if (gCrystal.x > 0 && up.y < .5F) up = float3(0, 1, 0); if (dot(up, d) > 0) up = -up;
    // Ripples fade where they are finer than a pixel
    const float2 w = ToWorld(x).xz; const float e = .012F, calm = m.extra.y * .05F / (1 + 6 * gEyeFar * gCrystal.z / .02F), h = RippleHeight(w);
    float3 n = normalize(up - ToSpecimenSlope(calm * float3(RippleHeight(w + float2(e, 0)) - h, 0, RippleHeight(w + float2(0, e)) - h) / (e * 6.0F))); if (up.y > .5F) { const float2 ring = RingSlope(w, gEyeFar * gCrystal.z); n = normalize(n - ToSpecimenSlope(float3(ring.x, 0, ring.y))); } if (dot(n, d) > -.01F) n = up;
    const float F = ClearDielectricFresnel(saturate(-dot(d, n)), 1, 1.333F); const float3 r = reflect(d, n); float t; float3 mirror;
    if (!PictureHit(x + up * (.004F / metres), r, 14.0F / metres, 72, t, mirror)) { mirror = Sky(r, .02F); const float3 edge = PictureEdge(x + up * (.004F / metres), r, 14.0F / metres); const float roofed = saturate(m.cloud.w); if (r.y > 0 && any(edge > 0)) mirror = lerp(mirror, edge, lerp(.8F * saturate(1 - max(mirror.x, max(mirror.y, mirror.z)) * 2.0F), 1.0F, roofed)); } // under a roof what is not in the picture is wall, not sky
    mirror += SunSpot(r, .03F);
    // Down to the ground, bent, and back up; the sun has come through the water as well
    float3 v; if (!ClearRefract(d, n, 1 / 1.333F, v)) v = d; float3 bed; float run;
    if (!PictureHit(x, v, 4.0F / metres, 40, run, bed)) { const float4 b = gBehind.Load(int3(p.clip.xy, 0)); bed = b.rgb; run = b.a > 0 ? max(b.a - gEyeFar, 0) * saturate(-normalize(ToWorld(x) - gCameraWorldPosition.xyz).y / max(-v.y, .2F)) / metres : 2.0F / metres; } // as deep as what lies straight behind, along the bent way
    const float3 y = x + v * run; const float deep = max(x.y - y.y, 0);
    const float3 gone = m.zoneA.xyz; const float murk = m.cloud.x; bed *= exp(-(gone + murk) * (run + deep) * metres);
    const float web = pow(saturate(1 - 2.2F * abs(Noise(float3(ToWorld(y).xz * 9.0F + 1.5F * h, 2.0F), 74u))), 3.0F); if (gUvPlace.w > 0) bed *= exp(-1.6F * (run + deep) * metres); // water takes ultraviolet out on the way down
    else bed *= 1 + m.extra.y * saturate(deep * metres * 8) * (1.6F * web - .35F); // light gathers in lines under ripples
    const float3 body = (SkyDiffuse(up) * (1 - .93F * saturate(m.cloud.w)) + gSunLight * (.12F / kPi)) * exp(-gone * .8F) * (1 - exp(-(murk + .25F) * run * metres)) * 1.3F;
    return float4(max(F * mirror + (1 - F) * (bed + body), 0), 1);
}

#ifdef DVE_DENOISER_GUIDE
// player_crystal_guide_ps.hlsl: the first surface's colour and roughness, or its direction (gEnvironmentParameters.y -1 or -2)
float4 Guide(float3 albedo, float rough, float3 n) { return gEnvironmentParameters.y > -1.5F ? float4(saturate(albedo), rough) : float4(ToWorldDirection(n), 0); }
#endif

float4 main(CrystalPoint p) : SV_Target0 {
    gMore = int(gPicture.z);
#ifndef DVE_DENOISER_GUIDE
    const float3 wideX = ddx(p.x), wideY = ddy(p.x);
#endif
    const uint first = p.crystal; Prim c = prims[first]; uint material = c.material; Material m = materials[material];
#ifdef DVE_DENOISER_GUIDE
    if (m.extra.x < 0) return Guide(1, .02F, normalize(p.n));
#else
    if (gBand.x > 1.5F) { // glass and water are black to heat rays: only their own skin shows
        const float3 eyeWay = normalize(gCameraWorldPosition.xyz - ToWorld(p.x)); float3 out_ = ToWorldDirection(normalize(p.n)); if (dot(out_, eyeWay) < 0) out_ = -out_;
        return float4(HeatLight(out_, eyeWay, .5F.xxx, 0, 0, gUvGlowShort.w - (m.extra.x < 0 ? 1.5F : 0), m.extra.x < 0 ? .96F : .92F, m.extra.x < 0 ? 0 : .5F * saturate(dot(out_, gSunDirectionIntensity.xyz)) * step(1e-6F, gSunDirectionIntensity.w), 1), 1);
    }
    if (gBand.x > .5F) { // most colours of crystals are gone in infrared, while water takes it in
        if (m.extra.x < 0) m.zoneA.xyz = max(m.zoneA.xyz, 2.2F); else { m.zoneA.xyz *= .2F; m.zoneB.xyz *= .2F; m.zoneC.xyz *= .2F; m.gemTint.xyz *= .2F; m.stain.xyz = InfraredChannels(InfraredOf(m.stain.xyz, 0, -1), m.stain.xyz); }
    }
#ifndef DVE_NO_CLEAR
    if (m.extra.x < 0) return ShadeWater(p, m);
#endif
#endif
    const float3 x = p.x, eye = ToSpecimen(gCameraWorldPosition.xyz), d = normalize(x - eye); float3 g = normalize(p.n);
    if (dot(g, d) > -.01F) g = normalize(g - d * (dot(g, d) + .01F)); // the rounded wall of a hollow seen at its rim: skipping it would leave a hole

    gEyeFar = distance(ToWorld(x), gCameraWorldPosition.xyz); gPixel = distance(x, eye) * gCrystal.z; gToSun = ToSpecimenDirection(ToLight(x));
#ifdef DVE_SOLID_STONES
    gOwn = first;
#endif
    gSunLight = SunAt(x + g * 1e-3F, p.clip.xy); FindOtherLamps(x, p.clip.xy);
    const bool voxels_ = gCrystal.x > 0; const float3 lp = ToLocal(c, x) + Unit(c.id) * 9.0F; float3 sm = g, onFace = x;
    if (voxels_) { if (abs(FaceDistances(c, x).x) < 1.3F * gCrystal.x) sm = FaceNormal(first, x); if (dot(sm, d) >= -.02F) sm = g; onFace = PushInside(first, x); }
#ifdef DVE_SOLID_STONES
    if (m.seamLie.w > .5F) { // a broken stone has its own surface under the block it was
        float code = p.more; sm = g; onFace = x;
        if (voxels_) { const uint k = uint(p.more + .5F); const float2 a = float2(k >> 16, k >> 8 & 255u) / 255.0F * 2 - 1; sm = float3(a, 1 - abs(a.x) - abs(a.y)); const float t = saturate(-sm.z); sm.xy -= t * (step(0, sm.xy) * 2 - 1); sm = normalize(sm); code = float(k & 255u) / 255.0F; if (dot(sm, d) >= -.02F) sm = normalize(sm - d * (dot(sm, d) + .02F)); }
        gBroken = true; gCut = smoothstep(.90F, .97F, code); gRidge = gCut > 0 ? 0 : clamp((code - .45F) * 2.5F, -1, 1); gSkinN = sm;
    } else
#endif
    if (m.seamFrom.w < -.5F) { // a free shape: its own surface, not the block round it
        sm = g; onFace = x; if (voxels_) { const uint k = uint(p.more + .5F); const float2 a = float2(k >> 16, k >> 8 & 255u) / 255.0F * 2 - 1; sm = float3(a, 1 - abs(a.x) - abs(a.y)); const float t = saturate(-sm.z); sm.xy -= t * (step(0, sm.xy) * 2 - 1); sm = normalize(sm); if (dot(sm, d) >= -.02F) sm = normalize(sm - d * (dot(sm, d) + .02F)); }
    } else if (m.edge.w > 0) sm = RoundEdges(first, onFace, sm, m.edge.w);
    float3 n = ReliefNormal(m, first, onFace, sm); if (dot(n, d) >= -.02F) n = sm;
    const float rough = m.surface.x; float ior = m.zoneA.w, stain = StainAmount(m, x);
    if (Dusty(m, lp)) { stain = max(stain, .75F * saturate(.0044F / max(gPixel, 1e-6F))); m.stain.xyz = DustColor(m); } // specks fade when smaller than a pixel
#ifdef DVE_DENOISER_GUIDE
    return Guide(lerp(1.0F, m.stain.xyz, saturate(stain)), rough, n);
#else
    float3 uvLight = 0;
    if (gUvPlace.w > 0) {
        const float e = UltravioletAt(gUvPlace, gUvWay, gUvMore, ToWorld(x), ToWorldDirection(n), .6F) * BlackLightVisibility(ToWorld(x) + ToWorldDirection(n) * .004F, p.clip.xy) / kPi, slant = 1 - saturate(-dot(d, n)); // the glow comes from all through the stone, so that rims are brighter
        const float3 back = gUvGlow.w < 0 ? m.glow.xyz : lerp(gUvGlow.xyz, gUvGlowShort.xyz, gUvMore.y);
        uvLight = e * (back * AfterGlow(gUvMore, gUvGlow.w < 0 ? .5F : gUvGlow.w) * (.7F + .8F * slant * slant) + VioletOf(gUvMore) * .15F);
        if (m.gem.x > 0) { gGemGlow = .45F * e * back * AfterGlow(gUvMore, gUvGlow.w < 0 ? .5F : gUvGlow.w); uvLight = e * VioletOf(gUvMore) * (.012F + .3F * pow(slant, 5.0F)); }
    }
#ifdef DVE_SOLID_STONES
    return ShadeStone(first, c, m, x, d, n, wideX, wideY, eye, voxels_) + float4(uvLight + .6F * gGemGlow, 0);
#else
#ifndef DVE_NO_GEMS
    if (m.gem.x > 0) return ShadeGem(first, c, m, x, d, n, wideX, wideY, eye, voxels_) + float4(uvLight, 0);
#endif
#ifdef DVE_NO_CLEAR
    return 0;
#else
    const float nv = saturate(-dot(d, n)), F = ClearDielectricFresnel(nv, 1, ior); const float3 r = reflect(d, n);
    float3 L = F * Sky(r, rough), T = 1 - F;
    if (stain > .02F) { L += m.stain.xyz * Lit(n) * (T * stain); T *= 1 - stain; }
    float3 o = onFace - g * 2e-5F, v; if (!ClearRefract(d, n, 1 / ior, v)) return float4(L, 1);
    if (dot(v, g) >= 0) v = -g;

    float3 en0, from0 = o; float run0 = ExitCrystal(first, o, v, en0); uint medium = first;
    if (asuint(c.pad) > 0 && Within(asuint(c.pad) - 1, o + v * run0)) { medium = asuint(c.pad) - 1; from0 = o + v * run0; run0 = ExitCrystal(medium, from0, v, en0); c.halfW = prims[medium].halfW; }
    const float3 body = PathAbsorption(m, medium, from0, v, run0); float cloudy = PathScattering(m, medium, from0, v, run0);
    // Light spread out inside: thin where the crystal is clear, thick in dense clouds, which act like a surface
    const float3 lit = .5F * (SkyDiffuse(n) + SkyDiffuse(-n)) + gSunLight * (.30F + .12F * dot(n, gToSun)) / kPi, thin = lit * exp(-body * (c.halfW * .45F)); float3 glow = thin;
    if (cloudy > 0) { const float turned = cloudy * .5F * (1 - max(0.0F, m.optic.w)); const float3 s = sqrt(body / (body + turned + 1e-4F)), deep = (1 - s) * (1 - .139F * s) / (1 + 1.17F * s); glow = lerp(thin, deep * Lit(n), 1 - exp(-cloudy * c.halfW * .35F)); }

    uint cur = first; const float blur = sqrt(rough * rough + m.surface.y * m.surface.y * 1.2F); const int bounces = int(gCrystal.w); int others = 0; m.veils.x = min(m.veils.x, 4.0F); bool alone = true, fresh = true;
    [loop] for (int k = 0; k < bounces; ++k) {
        float3 en, solid; const float len = ExitCrystal(cur, o, v, en); float at = len, t; bool ends = PictureHit(o, v, len, 8, t, solid); if (ends) at = t;
        float3 rayO = o + v * 1e-4F, rayD = v; float rayL = ends ? 0 : len; int skip = int(material); bool go = false, moved = false;
        // Two rays with one set of code: inside this crystal up to its far face, then outside from there
        [loop] for (int side = 0; side < 2 + gMore; ++side) {
            Hit h; const bool met = rayL > 0 && SceneTrace(rayO, rayD, rayL, skip, h);
            if (side == 0) {
                if (met && !IsClear(h) && SolidSeen(h, rayO + v * h.t, v, solid)) { ends = true; at = h.t; } // another mineral reaching into this crystal
                const float3 a = alone && k == 0 ? body : PathAbsorption(m, cur, o, v, at), gone = a + cloudy * .55F, back = glow * (cloudy * .55F) / max(gone, 1e-4F);
                float done = 0; bool stopped = false;
                if (k == 0) { float3 vn; if (m.veils.x > 0 && VeilHit(m, prims[cur], o, v, at, t, vn)) { // a fracture sends part of the light back
                    if (dot(vn, v) > 0) vn = -vn; const float vv = saturate(-dot(v, vn)), R = saturate(m.veils.y * (.08F + 1.3F * ClearDielectricFresnel(vv, ior, 1))); const float3 tint = m.needles.w > 0 ? lerp(1.0F, Rainbow(2.0F * vv + 1.2F * Noise((o + v * t) * 6, 3u)) * 1.3F, m.needles.w * .5F) : 1.0F;
                    L += T * R * tint * exp(-gone * (t + c.halfW * .5F)) * lerp(glow, Sky(reflect(v, vn), .35F), .5F); T *= 1 - R; } }
                [loop] for (int j = 0; j < 7 && k < 3 && prims[cur].flawCount > prims[cur].chipCount; ++j) { // cracks and things trapped inside, one after the other
                    float3 fn; Flaw w; const float3 from = o + v * (done + 5e-5F); if (!FlawHit(prims[cur], from, v, at - done, t, fn, w)) break;
                    const float3 pass_ = exp(-gone * t); L += T * (1 - pass_) * back; T *= pass_; done += t + 5e-5F; float3 y = o + v * done; if (dot(fn, v) > 0) fn = -fn; const float cn = saturate(-dot(fn, v)); const float3 b = reflect(v, fn);
                    if (w.kind == kNeedle || w.kind == kSpeck) { L += T * (GuestColor(m, w) * lit * (.75F + .75F * cn) + (w.kind == kNeedle ? .15F * Sky(b, .3F) : 0)); stopped = true; break; }
                    const bool crack = w.kind == kCrack; const float R = crack ? .06F + .94F * ClearDielectricFresnel(cn, ior, 1) : ClearDielectricFresnel(cn, ior, 1); const float3 tint = crack ? lerp(1.0F, Rainbow(1.7F * cn + 1.5F * Noise((y - prims[cur].center) / w.r * 1.6F, w.seed)) * 1.35F, .45F) : 1.0F;
                    L += T * R * tint * InnerLight(m, cur, ior, y, b, a, glow, cloudy); T *= 1 - R;
                    if (!crack) { ThroughBubble(ior, w.r, fn, y, v); o = y + v * 5e-5F; moved = true; break; }
                }
                if (stopped) { T = 0; break; } if (moved) break;
                const float3 left = exp(-gone * (at - done)); L += T * (1 - left) * back; T *= left;
                if (k < 2 && m.needles.x > 0) T *= NeedleShade(m, prims[cur], o, v, at);
                if (ends) { L += T * solid; T = 0; break; }
                const float3 e = o + v * len; const uint host_ = asuint(prims[cur].pad); // this crystal grows out of a larger one of the same mineral: no border between them
                if (host_ > 0 && Within(host_ - 1, e)) { cur = host_ - 1; o = e; moved = true; break; }
                go = ClearRefract(v, -en, ior, rayD); rayO = e + rayD * 2e-4F; rayL = go ? 1e3F : 0; skip = -1; o = e; continue;
            }
            const float R = go ? ClearDielectricFresnel(dot(v, en), ior, 1) : 1.0F;
            if (go) {
                const float3 y = rayO + rayD * h.t;
                if (met && IsClear(h) && others < 4 && (R < .5F || k + 1 >= bounces)) { // on through a neighbour
                    const Material m2 = materials[h.material]; float3 into; const float R2 = ClearDielectricFresnel(saturate(-dot(rayD, h.n)), 1, m2.zoneA.w);
                    L += T * R * glow * .6F + T * (1 - R) * R2 * Sky(reflect(rayD, h.n), .1F); T *= (1 - R) * (1 - R2);
                    if (!ClearRefract(rayD, h.n, 1 / m2.zoneA.w, into)) into = rayD;
                    cur = h.prim; material = h.material; m = m2; ior = m.zoneA.w; o = y - h.n * 2e-5F; v = into; alone = false; ++others; fresh = false; moved = true; break;
                }
                float3 s; if (!(met && !IsClear(h) && SolidSeen(h, y, rayD, s))) {
                    s = Beyond(rayO, rayD, blur);
                    if (met && IsClear(h)) { const Material m2 = materials[h.material]; s = lerp(s, SkyDiffuse(h.n), .5F) * exp(-m2.zoneA.xyz * prims[h.prim].tone * prims[h.prim].halfW * .8F); }
                    else if (m.optic.y > 0) { // red, green and blue leave in slightly different directions
                        float3 wr = rayD, wb = rayD; ClearRefract(v, -en, DispersedIor(ior, m.optic.y, 610.0F), wr); ClearRefract(v, -en, DispersedIor(ior, m.optic.y, 460.0F), wb);
                        s.x = max(0, s.x + clamp((Sky(wr, blur) + SunSpot(wr, blur)).x - (Sky(rayD, blur) + SunSpot(rayD, blur)).x, -s.x, 3)); s.z = max(0, s.z + clamp((Sky(wb, blur) + SunSpot(wb, blur)).z - (Sky(rayD, blur) + SunSpot(rayD, blur)).z, -s.z, 3));
                    }
                }
                L += T * (1 - R) * s;
            }
            T *= R; v = reflect(v, -en); o -= en * 2e-5F;
        }
        if (max(T.x, max(T.y, T.z)) < .02F) break;
        if (!fresh) { cloudy = PathScattering(m, cur, o, v, c.halfW); fresh = true; }
    }
    L += T * glow * .8F;
    return float4(max(L, 0) + materials[prims[first].material].emit.xyz * (.55F + .45F * nv) + uvLight, 1);
#endif
#endif
#endif
}
