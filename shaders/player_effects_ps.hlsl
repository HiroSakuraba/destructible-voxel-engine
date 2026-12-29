// Light that needs rays, for the Vulkan player: scene lamps and glowing surfaces, the sun with soft, hard or contact
// shadows, light through skin and wax, caustics, path-traced bounces, glass and mirrors. Works on pictures of the scene
// that live_ibl_material_ps draws first (gEnvironmentParameters.y -1 .. -5), so normal maps, patterns, decals and
// relief are all in. The CPU twins: src/render/scene_lighting.cpp, shade_voxel in voxel_reference_renderer.cpp.
#include "common/compiler.hlsli"
#include "common/live_bindings.hlsli"
#include "common/surface_layers.hlsli"
#include "common/subsurface_slab.hlsli"

DVE_LIVE_BIND(0,0) cbuffer PlayerEffectsConstants : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gEye;              // xyz, w seed (bits)
    float4 gForward;          // xyz, w near plane
    float4 gViewport;         // xy pixels, z 1: bounces replace the indirect light, w glass and mirrors: most bounces (0 off)
    float4 gSun;              // xyz towards it, w 1: on
    float4 gSunLight;         // rgb irradiance, w shadow strength
    float4 gShadow;           // x 0 off, 1 one ray, 2 soft; y tan of the sun's softness; z rays; w how far
    float4 gBudget;           // x lamp samples, y paths, z bounces, w 1: roulette
    float4 gIndirect;         // x strength, y farthest bounce, z normal offset of shadow rays, w how far the sun is asked for on paths
    float4 gSky;              // rgb, w 1: from the sky cube
    float4 gGround;           // rgb, w far plane
    float4 gUnder;            // x farthest light travels under a surface, y samples, z 1: caustics, w how far contact shadows reach, on top of soft ones (0: none)
    float4 gCloudShade, gCloudField; // shadows of the clouds: common/cloud_shade.hlsli
};
#include "common/cloud_shade.hlsli"
float CloudsLeave(float3 p) { return lerp(1.0F, CloudShade(p, gCloudShade, gCloudField), saturate(gSunLight.w)); }
DVE_LIVE_IMAGE(1,0) Texture2D<float> gSceneDepth : register(t1);
DVE_LIVE_IMAGE(1,0) SamplerState gDepthSampler : register(s1);
DVE_LIVE_IMAGE(2,0) Texture2D<float4> gColorRough : register(t2);
DVE_LIVE_IMAGE(2,0) SamplerState gColorRoughSampler : register(s2);
DVE_LIVE_IMAGE(3,0) Texture2D<float4> gNormalMetal : register(t3);
DVE_LIVE_IMAGE(3,0) SamplerState gNormalMetalSampler : register(s3);
DVE_LIVE_IMAGE(4,0) Texture2D<float4> gFacingSurface : register(t4);
DVE_LIVE_IMAGE(4,0) SamplerState gFacingSurfaceSampler : register(s4);
DVE_LIVE_IMAGE(5,0) Texture2D<float4> gGiven : register(t5);
DVE_LIVE_IMAGE(5,0) SamplerState gGivenSampler : register(s5);
DVE_LIVE_IMAGE(6,0) TextureCube<float4> gSkyCube : register(t6);
DVE_LIVE_IMAGE(6,0) SamplerState gSkyCubeSampler : register(s6);
DVE_LIVE_BIND(7,0) StructuredBuffer<uint4> gEffectsFrame : register(t7);
DVE_LIVE_BIND(8,0) StructuredBuffer<uint4> gEffectsBulk : register(t8);

#include "common/surface_tables.hlsli"
#include "effects/scene_rays.hlsli"
#include "effects/scene_bsdf.hlsli"
#ifdef DVE_EFFECTS_WEAR   // player_effects_worn_ps: for scenes with worn surfaces only, since it is slow to translate
#include "common/worn_surface.hlsli"
// Lamps that a worn point met, by the way to each. The flashes are worked out once, after the lamps: LampLight is called in
// four places, and drivers translate every one of them.
static const uint kKeptLamps = 16u;
static bool gKeepLamps = false;
static float3 gLampWay[kKeptLamps], gLampShare[kKeptLamps];
#endif

float Highest(float3 c) { return max(c.r, max(c.g, c.b)); }
float3 Leave(float3 p, float3 normal, float3 direction) {
    // Position errors grow with distance from the origin
    const float step = max(1.0e-4F, max(abs(p.x), max(abs(p.y), abs(p.z))) * 1.0e-6F);
    return p + normal * (dot(normal, direction) < 0.0F ? -step : step);
}
float3 SkyLight(float3 d) {
    if (gSky.w > 0.5F) return gSkyCube.SampleLevel(gSkyCubeSampler, d, 0.0F).rgb;
    return lerp(gGround.rgb, gSky.rgb, saturate(0.5F + 0.5F * d.y));
}
float3 Absorbed(SurfacePoint m, float distance) { return ClearAbsorption(m.attenuation, m.attenuationDistance, distance); }

// ---- Lamps -----------------------------------------------------------------------------------------------------
struct Lamp { uint kind; float3 place, u, v, normal, light; float area, chance, inner, outer; uint instance, face, profile; bool both; };
Lamp LoadLamp(uint i) {
    const uint at = FrameRow(1u).z + i * kLightRows;
    const uint4 r0 = FrameRow(at), r4 = FrameRow(at + 4u), r5 = FrameRow(at + 5u);
    const float4 r1 = FrameFloat(at + 1u), r2 = FrameFloat(at + 2u), r3 = FrameFloat(at + 3u);
    Lamp l;
    l.kind = r0.w & 15u; l.both = (r0.w & 16u) != 0u; l.place = asfloat(r0.xyz); l.u = r1.xyz; l.area = r1.w; l.v = r2.xyz;
    l.normal = r3.xyz; l.chance = r3.w; l.light = asfloat(r4.xyz); l.instance = r4.w;
    l.inner = asfloat(r5.x); l.outer = asfloat(r5.y); l.profile = r5.z; l.face = r5.w;
    return l;
}
uint PickLamp(float r) {
    uint low = 0u, high = FrameRow(1u).w - 1u;
    [loop] while (low < high) { const uint middle = (low + high) / 2u; if (r < FrameFloat(FrameRow(1u).z + middle * kLightRows + 2u).w) high = middle; else low = middle + 1u; }
    return low;
}
float LampProfile(uint profile, float cosine) {
    const float at = clamp(acos(clamp(cosine, -1.0F, 1.0F)) * 180.0F / kPi, 0.0F, 180.0F);
    const uint i = min((uint)at, 179u), row = FrameRow(3u).z + profile * 46u;
    return lerp(FrameFloat(row + i / 4u)[i % 4u], FrameFloat(row + (i + 1u) / 4u)[(i + 1u) % 4u], at - float(i));
}
// Where a ray meets one of the lamps that are not part of the scene's surfaces
float MeetLamp(Lamp l, float3 origin, float3 direction) {
    const float den = dot(l.normal, direction);
    if (l.area <= 0.0F || abs(den) < 1.0e-8F) return 1.0e30F;
    const float t = dot(l.place - origin, l.normal) / den;
    if (t <= 1.0e-5F) return 1.0e30F;
    const float3 q = origin + direction * t - l.place;
    const float uu = dot(l.u, l.u), vv = dot(l.v, l.v), uv = dot(l.u, l.v), qu = dot(q, l.u), qv = dot(q, l.v), det = uu * vv - uv * uv;
    const float a = (qu * vv - qv * uv) / det, b = (qv * uu - qu * uv) / det;
    return (l.kind == 3u ? a * a + b * b <= 1.0F : abs(a) <= 0.5F && abs(b) <= 0.5F) ? t : 1.0e30F;
}

// Straight through glass and thin surfaces: what is left of light over a stretch of `reach`
DVE_NOINLINE float3 LightThrough(float3 origin, float3 direction, float reach) {
    if (FrameRow(2u).w == 0u) return TraceScene(origin, direction, reach, kNoInstance, true).instance == kNoInstance ? 1.0F.xxx : 0.0F.xxx;
    float3 left = 1.0F.xxx;
    uint inside[2] = {kNoRow, kNoRow};
    [loop] for (uint layer = 0u; layer < 48u; ++layer) {
        const SceneHit hit = TraceScene(origin, direction, reach, kNoInstance, false);
        if (hit.instance == kNoInstance) return inside[0] != kNoRow ? left * Absorbed(LoadSurface(inside[0]), reach) : left;
        const ScenePoint p = LoadScenePoint(hit, origin, direction);
        const SurfacePoint m = p.material;
        const float facing = dot(p.geometric, direction);
        if (inside[0] != kNoRow) left *= Absorbed(LoadSurface(inside[0]), hit.t);
        if (!Refracts(m)) {
            const float opacity = saturate(m.opacity);
            if (m.blend == kBlendMasked && opacity < m.cutoff) {}
            else if (m.blend == kBlendTranslucent) { if (!p.rectangle || facing < 0.0F) left *= 1.0F - opacity; }   // a block counts once, where it is entered
            else return 0.0F.xxx;
        } else {
            const bool leaving = facing > 0.0F;
            if (leaving && inside[0] == kNoRow) left *= Absorbed(m, hit.t);
            const float outside = inside[1] != kNoRow ? LoadSurface(inside[1]).layers.baseIor : 1.0F, before = inside[0] != kNoRow ? LoadSurface(inside[0]).layers.baseIor : 1.0F;
            left *= (1.0F - InterfaceReflectance(m, abs(dot(p.normal, direction)), leaving ? m.layers.baseIor : before, leaving ? outside : m.layers.baseIor)) * m.transmission;
            if (leaving) { inside[0] = inside[1]; inside[1] = kNoRow; } else { inside[1] = inside[0]; inside[0] = p.surface; }
        }
        if (Highest(left) < 1.0e-6F) return 0.0F.xxx;
        const float3 next = Leave(p.position, p.geometric, direction);
        reach -= hit.t + distance(next, p.position);
        if (reach <= 0.0F) return left;
        origin = next;
    }
    return 0.0F.xxx;
}

float Balanced(float a, float b) { return a * a / max(a * a + b * b, 1.0e-30F); }

// Light of the lamps at a point. `weigh`: shares the work with a bounce that may meet the same lamp.
DVE_NOINLINE DirectLobes LampLight(float3 p, float3 n, float3 geometric, float3 view, SurfacePoint m, inout Rng rng, bool weigh, float ni, float nt) {
    DirectLobes sum;
    sum.diffuse = sum.specular = 0.0F.xxx;
    const uint count = (uint)gBudget.x;
    if (FrameRow(1u).w == 0u) return sum;
    [loop] for (uint i = 0u; i < count; ++i) {
        const Lamp l = LoadLamp(PickLamp(rng.Next()));
        float3 q = l.place;
        if (l.area > 0.0F) {
            float a = rng.Next(), b = rng.Next();
            if (l.kind == 3u) { const float r = sqrt(a), angle = 2.0F * kPi * b; a = r * cos(angle); b = r * sin(angle); }
            else if (l.kind == 4u) { const float root = sqrt(a); a = 1.0F - root; b *= root; }
            else { a -= 0.5F; b -= 0.5F; }
            q += l.u * a + l.v * b;
        }
        const float3 delta = q - p;
        const float d2 = dot(delta, delta);
        if (d2 < 1.0e-10F) continue;
        const float3 d = delta / sqrt(d2);
        const float c = -dot(l.normal, d);
        const Scattered s = EvaluateSurface(m, n, view, d, ni, nt);
        float density = l.chance, factor = 1.0F / d2;
        if (l.area > 0.0F) {
            if ((!l.both && c <= 0.0F) || abs(c) < 1.0e-7F) continue;
            density *= d2 / (l.area * abs(c));
            factor = weigh ? Balanced(float(count) * density, s.density) : 1.0F;
        }
        if (l.kind == 1u) { const float t = l.inner > l.outer ? saturate((c - l.outer) / (l.inner - l.outer)) : c >= l.outer ? 1.0F : 0.0F; factor *= t * t * (3.0F - 2.0F * t); }
        if (l.profile != kNoRow && l.area <= 0.0F) factor *= LampProfile(l.profile, c);
        if (factor <= 0.0F || !any(s.diffuse + s.specular > 0.0F)) continue;
        const float3 from = Leave(p, geometric, d), way = q - from;
        const float reach = length(way);
        // Short of a glowing surface itself, whose own faces would stop the ray
        const float3 seen = LightThrough(from, way / reach, max(0.0F, reach - max(2.0e-4F, reach * 1.0e-5F)));
        float3 light = l.light;
        if (l.instance != kNoRow && any(seen > 0.0F)) {
            SceneHit h;
            h.t = 0.0F; h.instance = l.instance; h.face = l.face;
            const float3 e = q - l.place;   // u and v of the point on the triangle
            const float uu = dot(l.u, l.u), vv = dot(l.v, l.v), uv = dot(l.u, l.v), qu = dot(e, l.u), qv = dot(e, l.v), det = uu * vv - uv * uv;
            h.u = (qu * vv - qv * uv) / det; h.v = (qv * uu - qu * uv) / det;
            light = Emitted(LoadScenePoint(h, q, d).material);
        }
        const float3 li = light * seen * (factor / density / float(count));
        sum.diffuse += s.diffuse * li;
#ifdef DVE_EFFECTS_WEAR
        if (gKeepLamps && i < kKeptLamps) { gLampWay[i] = d; gLampShare[i] = li; }
#endif
        sum.specular += s.specular * li;
    }
    return sum;
}

// ---- The sun ---------------------------------------------------------------------------------------------------
float3 SunRay(float u1, float u2) {
    if (gShadow.x < 1.5F) return gSun.xyz;
    float3 t, b;
    BasisAround(gSun.xyz, t, b);
    const float r = gShadow.y * sqrt(u1), a = 2.0F * kPi * u2;
    return normalize(gSun.xyz + t * (r * cos(a)) + b * (r * sin(a)));
}
float SunBlocked(float3 p, float3 normal, float3 d, float reach) {
    // The panels of lamps let the sun through, as on the CPU
    return TraceScene(p + normal * gIndirect.z, d, reach, kNoInstance, true).instance != kNoInstance ? 1.0F : 0.0F;
}
float SunPastThings(float3 p, float3 normal, inout Rng rng) {
    if (gShadow.x < 0.5F || gSunLight.w <= 0.0F) return 1.0F;
    const uint count = gShadow.x > 1.5F ? max((uint)gShadow.z, 1u) : 1u;
    float blocked = 0.0F;
    const float turn = rng.Next(), ring = rng.Next();
    // The last ray is the short one of a contact shadow
    const uint rays = count + (gUnder.w > 0.0F ? 1u : 0u);
    float contact = 0.0F;
    [loop] for (uint i = 0u; i < rays; ++i) {
        const bool near = i == count;
        const float b = SunBlocked(p, normal, near ? gSun.xyz : SunRay((float(i) + ring) / float(count), frac(turn + 0.61803399F * float(i))), near ? gUnder.w : gShadow.w);
        if (near) contact = b; else blocked += b;
    }
    return 1.0F - gSunLight.w * max(blocked / float(count), contact);
}
float SunSeen(float3 p, float3 normal, inout Rng rng) { return SunPastThings(p, normal, rng) * CloudsLeave(p); }

// Lit side of skin or wax: the sun's share averaged over the surface around the point (Burley's profile), so that
// light creeps into shadow edges and past where the surface turns away
float SunSpread(float3 p, float3 normal, uint instance, uint surface, float reach, inout Rng rng) {
    float3 t, b;
    BasisAround(normal, t, b);
    const uint count = max((uint)gUnder.y, 1u);
    const float turn = rng.Next();
    float sum = 0.0F, valid = 0.0F;
    [loop] for (uint i = 0u; i < count; ++i) {
        const float u = (float(i) + 0.5F) / float(count), angle = 2.0F * kPi * frac(float(i) * 0.61803399F + turn);
        const float r = u < 0.25F ? -reach * log(1.0F - u / 0.25F) : -3.0F * reach * log(1.0F - (u - 0.25F) / 0.75F);
        const float h = max(r, 1.0e-3F);
        const float3 from = p + t * (r * cos(angle)) + b * (r * sin(angle)) + normal * h;
        const SceneHit hit = TraceScene(from, -normal, 2.0F * h, instance, false);
        if (hit.instance == kNoInstance || HitSurface(hit) != surface) continue;
        const ScenePoint q = LoadScenePoint(hit, from, -normal);
        valid += 1.0F;
        const float cosine = dot(q.normal, gSun.xyz);
        if (cosine <= 0.0F) continue;
        const float blocked = gShadow.x > 0.5F ? SunBlocked(q.position, q.normal, SunRay((float(i) + 0.5F) / float(count), rng.Next()), gShadow.w) : 0.0F;
        sum += cosine * (1.0F - gSunLight.w * blocked) * CloudsLeave(q.position);
    }
    return valid > 0.0F ? sum / valid : 0.0F;
}
// Shaded side: how much comes through from where the light enters
float3 SunFromBehind(float3 p, float3 normal, uint instance, SurfacePoint m, inout Rng rng) {
    const float3 from = p - normal * 2.0e-4F;
    const SceneHit hit = TraceScene(from, gSun.xyz, gUnder.x, instance, false);
    if (hit.instance == kNoInstance) return 0.0F.xxx;
    const ScenePoint out3 = LoadScenePoint(hit, from, gSun.xyz);
    const float3 outward = dot(out3.normal, gSun.xyz) < 0.0F ? -out3.normal : out3.normal;
    const float entry = dot(outward, gSun.xyz);
    if (entry <= 0.0F) return 0.0F.xxx;
    const float seen = SunSeen(out3.position, outward, rng);
    const float x = clamp(dot(out3.position - from, outward), 0.0F, hit.t) / m.subsurfaceDistance;
    return gSunLight.rgb * (entry * seen) * float3(SubsurfaceSlabTransmission(m.subsurface.r, x, entry), SubsurfaceSlabTransmission(m.subsurface.g, x, entry), SubsurfaceSlabTransmission(m.subsurface.b, x, entry));
}

// Sunlight gathered by glass and water (src/render/caustic_map.cpp follows it; this looks it up)
float ClippedArea(float2 a, float2 b, float2 c, float radius) {
    float2 shape[20];
    shape[0] = a; shape[1] = b; shape[2] = c;
    uint count = 3u;
    const uint sides = 16u;
    const float inner = radius * cos(kPi / float(sides));
    [loop] for (uint k = 0u; k < sides; ++k) {
        const float angle = 2.0F * kPi * float(k + 1u) / float(sides);
        const float2 n = float2(cos(angle), sin(angle));
        float2 next[20];
        uint kept = 0u;
        [loop] for (uint i = 0u; i < count; ++i) {
            const float2 from = shape[i], to = shape[i + 1u < count ? i + 1u : 0u];
            const float d0 = inner - dot(from, n), d1 = inner - dot(to, n);
            if (d0 >= 0.0F && kept < 20u) next[kept++] = from;
            if ((d0 >= 0.0F) != (d1 >= 0.0F) && kept < 20u) next[kept++] = from + (to - from) * (d0 / (d0 - d1));
        }
        shape = next; count = kept;
        if (count < 3u) return 0.0F;
    }
    float twice = 0.0F;
    [loop] for (uint j = 1u; j + 1u < count; ++j) { const float2 e = shape[j] - shape[0], f = shape[j + 1u] - shape[0]; twice += e.x * f.y - e.y * f.x; }
    return 0.5F * abs(twice);
}
float3 GatheredSun(float3 p, float3 n, uint receiver) {
    const uint nodes = FrameRow(3u).x, triangles = FrameRow(3u).y;
    if (nodes == 0u) return 0.0F.xxx;
    const float cell = FrameFloat(5u).z;
    float3 sum = 0.0F.xxx;
    uint stack[32], depth = 0u, node = 0u;
    [loop] for (uint guard = 0u; guard < 2048u; ++guard) {
        const uint4 low = gEffectsBulk[nodes + node * 2u], high = gEffectsBulk[nodes + node * 2u + 1u];
        if (all(p >= asfloat(low.xyz) - 0.5F * cell) && all(p <= asfloat(high.xyz) + 0.5F * cell)) {
            if ((high.w & 0x80000000u) != 0u) { if (depth < 32u) stack[depth++] = high.w & 0x7FFFFFFFu; node = low.w; continue; }
            [loop] for (uint k = 0u; k < high.w; ++k) {
                const uint at = triangles + (low.w + k) * 4u;
                const float4 a = BulkFloat(at), b = BulkFloat(at + 1u), f = BulkFloat(at + 3u);
                const uint4 c = gEffectsBulk[at + 2u];
                const float3 facing = UnpackNormal(c.w);
                if (dot(facing, n) < 0.9F) continue;
                const float plane = abs(dot(p - a.xyz, facing));
                if (plane > 0.5F * cell || (asuint(f.w) != receiver && plane > 0.02F * cell)) continue;
                float3 u, v;
                BasisAround(facing, u, v);
                const float3 x = a.xyz - p, y = b.xyz - p, z = asfloat(c.xyz) - p;
                const float covered = ClippedArea(float2(dot(x, u), dot(x, v)), float2(dot(y, u), dot(y, v)), float2(dot(z, u), dot(z, v)), a.w);
                if (covered > 0.0F) sum += f.rgb * (covered / (b.w * 8.0F * a.w * a.w * sin(kPi / 8.0F)));
            }
        }
        if (depth == 0u) break;
        node = stack[--depth];
    }
    return sum;
}

// ---- Paths -----------------------------------------------------------------------------------------------------
struct Start { bool primary; float3 baseColor, normal; float metallic, roughness, distance; };   // what the pictures know of the first surface

DVE_NOINLINE float3 FollowPath(float3 origin, float3 direction, float reach, uint bounces, float density, bool delta, bool noFirstLamp, Start start, inout Rng rng) {
    float3 sum = 0.0F.xxx, carried = 1.0F.xxx, before = origin;
    uint inside[2] = {kNoRow, kNoRow}, within[2] = {kNoInstance, kNoInstance};
    float scale = 1.0F;
    uint depth = 0u;
    bool first = start.primary;
    [loop] for (uint step = 0u; step < 96u && depth <= bounces; ++step) {
        sLeaving = within[0];
        const SceneHit hit = TraceScene(origin, direction, reach, kNoInstance, false);
        sLeaving = kNoInstance;
        float nearest = hit.t;
        uint met = kNoRow;
        [loop] for (uint k = 0u; k < FrameRow(3u).w; ++k) { const float t = MeetLamp(LoadLamp(k), origin, direction); if (t < nearest) { nearest = t; met = k; } }
        if (met != kNoRow) {
            const Lamp l = LoadLamp(met);
            const float c = -dot(l.normal, direction);
            if (l.both || c > 0.0F) {
                float share = 1.0F;
                if (!delta) {
                    const float3 way = origin + direction * nearest - before;
                    share = depth == 0u && noFirstLamp ? 0.0F : Balanced(density, gBudget.x * l.chance * dot(way, way) / (l.area * max(abs(c), 1.0e-7F)));
                }
                sum += carried * l.light * share;
            }
            break;
        }
        if (hit.instance == kNoInstance) { sum += carried * SkyLight(direction); break; }
        ScenePoint p = LoadScenePoint(hit, origin, direction);
        if (first) {
            if (abs(hit.t - start.distance) <= max(2.0e-3F, start.distance * 2.0e-3F)) {
                p.material.baseColor = start.baseColor; p.material.metallic = start.metallic; p.material.roughness = start.roughness;
                p.normal = start.normal;
            }
            first = false;
        }
        const SurfacePoint m = p.material;
        if (inside[0] != kNoRow) carried *= Absorbed(LoadSurface(inside[0]), hit.t);
        const float opacity = saturate(m.opacity);
        const float facing = dot(p.geometric, direction);
        if ((m.blend == kBlendMasked && opacity < m.cutoff) || (m.blend == kBlendTranslucent && !Refracts(m) && ((p.rectangle && facing > 0.0F) || rng.Next() >= opacity))) {
            origin = Leave(p.position, p.geometric, direction);
            continue;
        }
        const float3 n = dot(p.normal, direction) > 0.0F ? -p.normal : p.normal, view = -direction;
        const bool leaving = Refracts(m) && facing > 0.0F;
        const float before0 = inside[0] != kNoRow ? LoadSurface(inside[0]).layers.baseIor : 1.0F;
        const float ni = leaving ? m.layers.baseIor : before0;
        const float nt = leaving ? (inside[1] != kNoRow ? LoadSurface(inside[1]).layers.baseIor : 1.0F) : m.layers.baseIor;
        if (leaving && inside[0] == kNoRow) carried *= Absorbed(m, hit.t);
        float3 glow = m.model == kModelUnlit ? m.baseColor : Emitted(m);
        if (any(glow > 0.0F) && !delta && m.model != kModelUnlit && m.blend == kBlendOpaque) {
            // The chance that the lamp sampler would have picked this very point
            const uint at = SurfaceRow(p.surface);
            const float3 flat3 = FrameFloat(at + 1u).rgb + (m.model == kModelEmissive ? FrameFloat(at).rgb : 0.0F.xxx);
            const float3 way = p.position - before;
            const float c = abs(facing), chance = Luminance3(flat3) * kPi * (p.rectangle ? 1.0F : 2.0F) / max(FrameFloat(5u).y, 1.0e-20F) * dot(way, way) / max(c, 1.0e-7F);
            glow *= depth == 0u && noFirstLamp ? 0.0F : Balanced(density, gBudget.x * chance);
        }
        sum += carried * glow;
        if (m.model == kModelEmissive || m.model == kModelUnlit) break;
        const bool goesOn = depth < bounces;
        const DirectLobes lamps = LampLight(p.position, n, p.geometric, view, m, rng, goesOn, ni, nt);
        float3 lit = lamps.diffuse + lamps.specular;
        if (gSun.w > 0.5F) {
            const Scattered s = EvaluateSurface(m, n, view, gSun.xyz, ni, nt);
            if (any(s.diffuse + s.specular > 0.0F)) lit += (s.diffuse + s.specular) * gSunLight.rgb * kPi * LightThrough(Leave(p.position, p.geometric, gSun.xyz), gSun.xyz, gIndirect.w) * CloudsLeave(p.position);
        }
        sum += carried * lit;
        if (!goesOn) break;
        const float r0 = rng.Next(), r1 = rng.Next(), r2 = rng.Next(), r3 = rng.Next();
        const Bounce b = SampleSurface(m, n, view, ni, nt, r0, r1, r2, r3);
        if (!b.valid) break;
        const float sides = dot(p.geometric, view) * dot(p.geometric, b.direction);
        if (b.transmitted ? sides >= 0.0F : sides <= 0.0F) break;
        carried *= b.weight;
        if (b.transmitted) {
            if (leaving) { inside[0] = inside[1]; inside[1] = kNoRow; within[0] = within[1]; within[1] = kNoInstance; }
            else { inside[1] = inside[0]; inside[0] = p.surface; within[1] = within[0]; within[0] = hit.instance; }
            scale *= nt * nt / (ni * ni);
        }
        before = p.position; density = b.density; delta = b.delta; direction = b.direction;
        origin = Leave(p.position, p.geometric, direction);
        reach = gIndirect.y;
        ++depth;
        if (gBudget.w > 0.5F && depth >= 3u) {
            const float stays = clamp(Highest(carried) * scale, 0.05F, 0.95F);
            if (rng.Next() >= stays) break;
            carried /= stays;
        }
        if (Highest(carried) <= 0.0F) break;
    }
    return sum;
}

float3 WorldAt(float2 uv, float depth) { const float4 w = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F)); return w.xyz / w.w; }

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int3 pixel = int3(int2(position.xy), 0);
    const float4 given = gGiven.Load(pixel);
    const float depth = gSceneDepth.Load(pixel);
    if (depth >= 1.0F) return float4(given.rgb, 1.0F);
    const float4 facingSurface = gFacingSurface.Load(pixel), colorRough = gColorRough.Load(pixel), normalMetal = gNormalMetal.Load(pixel);
    float3 p = WorldAt(uv, depth);
    const float3 eye = gEye.xyz, view = normalize(eye - p);
    // Depth is coarse far away: step off the surface by what it may be wrong
    const float away = dot(p - eye, gForward.xyz), doubt = away * away / max(gForward.w, 1.0e-3F) * 1.2e-7F;
    Rng rng;
    rng.state = ((uint)position.x * 1973u + (uint)position.y * 9277u + asuint(gEye.w) * 26699u) * 0x9e3779b9u | 1u;

    if (facingSurface.z < 0.0F) {   // plants: lit already, except by lamps, which reach both sides of a leaf
        SurfacePoint leaf = LoadSurface(0u);
        leaf.baseColor = colorRough.rgb; leaf.roughness = colorRough.a; leaf.metallic = 0.0F; leaf.specular = 0.5F; leaf.transmission = 0.0F; leaf.layers = NoSurfaceLayers();
        const float3 n = dot(normalMetal.xyz, view) < 0.0F ? -normalMetal.xyz : normalMetal.xyz;
        const DirectLobes front = LampLight(p + n * doubt, n, n, view, leaf, rng, false, 1.0F, 1.5F);
        leaf.specular = 0.0F;
        const DirectLobes back = LampLight(p - n * doubt, -n, -n, -n, leaf, rng, false, 1.0F, 1.5F);
        return float4(given.rgb + front.diffuse + front.specular + 0.5F * back.diffuse, 1.0F);
    }
    const uint surface = (uint)round(facingSurface.z) + 1024u * (uint)floor(facingSurface.w);
    float3 geometric = float3(facingSurface.xy, 1.0F - abs(facingSurface.x) - abs(facingSurface.y));
    if (geometric.z < 0.0F) geometric.xy = (1.0F - abs(geometric.yx)) * float2(geometric.x >= 0.0F ? 1.0F : -1.0F, geometric.y >= 0.0F ? 1.0F : -1.0F);
    geometric = normalize(geometric);
    p += geometric * doubt;
    SurfacePoint m = LoadSurface(surface);
    if (m.model == kModelUnlit || m.model == kModelEmissive) return float4(given.rgb, 1.0F);
    m.baseColor = colorRough.rgb; m.roughness = colorRough.a; m.metallic = normalMetal.w;
    m.specular *= floor(given.a) / 15.0F;
    float3 n = AnyUnit(normalMetal.xyz);
    if (dot(n, geometric) < 0.0F) n = -n;
    const float drawnShadow = min(saturate(frac(given.a) / 0.9F), saturate(frac(facingSurface.w) / 0.9F));   // relief; plants

    if (gViewport.w > 0.0F && UsesCameraTransport(m)) {
        Start start;
        start.primary = true; start.baseColor = m.baseColor; start.metallic = m.metallic; start.roughness = m.roughness; start.normal = n; start.distance = distance(eye, p);
        const uint paths = max((uint)gBudget.y, 1u);
        float3 sum = 0.0F.xxx;
        [loop] for (uint i = 0u; i < paths; ++i) sum += FollowPath(eye, -view, gGround.w * 1.5F, (uint)gViewport.w, 0.0F, true, false, start, rng);
        return float4(sum / float(paths), 1.0F);
    }

    float3 light = given.rgb;
#ifdef DVE_EFFECTS_WEAR
    const uint wearRow = FrameRow(SurfaceRow(surface) + 15u).w;
    [branch] if (wearRow != 0u && FrameRow(1u).w != 0u) {
        const SceneHit own = TraceScene(p + geometric * 2.0e-3F, -geometric, 1.0e-2F + 4.0F * doubt, kNoInstance, false);
        if (own.instance != kNoInstance && HitSurface(own) == surface) {
            LoadWear(wearRow);
            // The size of the pixel on the surface
            const float across = distance(WorldAt(uv + float2(1.0F, 0.0F) / gViewport.xy, depth), WorldAt(uv, depth));
            const float3x3 turn = float3x3(InstanceRow3(own.instance, 0u), InstanceRow3(own.instance, 1u), InstanceRow3(own.instance, 2u));
            PlaceWear(IntoInstance(own.instance, p - InstancePlace(own.instance)), turn, geometric, rng.Next(), 0.5F * across * length(InstanceRow3(own.instance, 0u)) / max(dot(geometric, view), 0.2F)); // the blur in the instance's own metres
            gKeepLamps = true;
            [loop] for (uint i = 0u; i < kKeptLamps; ++i) { gLampWay[i] = n; gLampShare[i] = 0.0F.xxx; }
        }
    }
#endif
    DirectLobes lamps = LampLight(p, n, geometric, view, m, rng, false, 1.0F, 1.5F);
#ifdef DVE_EFFECTS_WEAR
    [branch] if (gKeepLamps) {
        const uint count = (uint)gBudget.x, kept = min(count, kKeptLamps);
        float3 flashes = 0.0F.xxx;
        [loop] for (uint i = 0u; i < kept; ++i) [branch] if (any(gLampShare[i] > 0.0F)) flashes += WornLight(n, view, gLampWay[i], m.baseColor, m.metallic, m.layers.clearCoat) * gLampShare[i];
        lamps.specular = lamps.specular * WearKeeps(gWear) + flashes * (float(count) / float(max(kept, 1u)));
        gKeepLamps = false;
    }
#endif
    light += lamps.diffuse + lamps.specular;
    const bool under = m.model == kModelSubsurface && m.subsurfaceDistance > 0.0F && gUnder.x > 0.0F;
    uint instance = kNoInstance;
    if (under) {
        const SceneHit own = TraceScene(p + geometric * 2.0e-3F, -geometric, 1.0e-2F + 4.0F * doubt, kNoInstance, false);
        if (own.instance != kNoInstance && HitSurface(own) == surface) instance = own.instance;
    }
    if (gSun.w > 0.5F) {
        const float3 full = gSunLight.rgb * kPi;
        const float open = dot(geometric, gSun.xyz);
        if (open > 0.0F || (under && gUnder.y > 0.0F)) {
            float seen = open > 0.0F && dot(n, gSun.xyz) > 0.0F ? SunSeen(p, geometric, rng) : 0.0F;
            seen = min(seen, drawnShadow);
            const DirectLobes lit = ShadeLayeredDirect(n, view, gSun.xyz, full, m.baseColor, m.metallic, m.roughness, m.specular, m.layers);
            light += lit.specular * seen;
            if (under && gUnder.y > 0.0F && instance != kNoInstance) {
                const float3 F = FresnelSchlick(saturate(dot(view, normalize(view + gSun.xyz))), lerp((0.08F * m.specular).xxx, m.baseColor, m.metallic));
                light += m.baseColor * (1.0F - m.metallic) * (1.0F - F) * gSunLight.rgb * SunSpread(p, geometric, instance, surface, m.subsurfaceDistance, rng);
            } else light += lit.diffuse * seen;
        }
        if (under && instance != kNoInstance && open < 0.0F) light += SunFromBehind(p, geometric, instance, m, rng);
        if (m.model == kModelFoliage) {
            const float wrap = saturate(m.foliageWrap), behind = saturate((-dot(n, gSun.xyz) + wrap) / (1.0F + wrap));
            if (behind > 0.0F) light += m.foliage * gSunLight.rgb * (behind * saturate(m.foliageTransmittance)) * SunSeen(p, open < 0.0F ? -geometric : geometric, rng);
        }
        if (gUnder.z > 0.5F && gShadow.x > 0.5F)
            light += m.baseColor * (1.0F - m.metallic) * gSunLight.rgb * saturate(gSunLight.w) * GatheredSun(p, geometric, FrameRow(SurfaceRow(surface) + 15u).z) * CloudsLeave(p);
    }
    if (gViewport.z > 0.5F && gIndirect.x > 0.0F) {
        const uint paths = max((uint)gBudget.y, 1u);
        Start none = (Start)0;
        float3 sum = 0.0F.xxx;
        [loop] for (uint i = 0u; i < paths; ++i) {
            const float r0 = rng.Next(), r1 = rng.Next(), r2 = rng.Next(), r3 = rng.Next();
            const Bounce b = SampleSurface(m, n, view, 1.0F, m.layers.baseIor, r0, r1, r2, r3);
            if (b.valid) sum += b.weight * FollowPath(Leave(p, geometric, b.direction), b.direction, gIndirect.y, (uint)gBudget.z - 1u, b.density, b.delta, !b.delta, none, rng);
        }
        light += sum * (gIndirect.x / float(paths));
    }
    return float4(light, 1.0F);
}
