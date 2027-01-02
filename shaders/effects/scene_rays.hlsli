#ifndef DVE_EFFECTS_SCENE_RAYS_HLSLI
#define DVE_EFFECTS_SCENE_RAYS_HLSLI
#include "../common/compiler.hlsli"
// Exact rays through everything src/player/effects_scene.cpp packed, and the material where they end. Voxel faces are
// rectangles, polygons are triangles; both are stored as a corner and two edges.
// Needs gEffectsFrame, gEffectsBulk, common/surface_layers.hlsli and common/surface_tables.hlsli before it.

static const uint kNoInstance = 0xFFFFFFFFu;
static const uint kInstanceRows = 5u, kLightRows = 7u;
static const uint kBlendOpaque = 0u, kBlendMasked = 1u, kBlendTranslucent = 2u;
static const uint kModelUnlit = 1u, kModelEmissive = 2u, kModelSubsurface = 3u, kModelFoliage = 4u, kModelClearCoat = 5u;

struct Rng {
    uint state;
    float Next() {
        state += 0x9e3779b9u;
        uint v = state;
        v = (v ^ (v >> 16)) * 0x21f0aaadu;
        v = (v ^ (v >> 15)) * 0x735a2d97u;
        v ^= v >> 15;
        return float(v >> 8) / 16777216.0F;
    }
};

struct SceneHit { float t; uint instance, face; float u, v; };   // instance kNoInstance: nothing

float3 InstanceRow3(uint i, uint r) { return FrameFloat(FrameRow(2u).x + i * kInstanceRows + r).xyz; }
float3 IntoInstance(uint i, float3 d) { return InstanceRow3(i, 0u) * d.x + InstanceRow3(i, 1u) * d.y + InstanceRow3(i, 2u) * d.z; }
float3 OutOfInstance(uint i, float3 d) { return float3(dot(InstanceRow3(i, 0u), d), dot(InstanceRow3(i, 1u), d), dot(InstanceRow3(i, 2u), d)); }
float3 InstancePlace(uint i) {
    const uint at = FrameRow(2u).x + i * kInstanceRows;
    return float3(FrameFloat(at).w, FrameFloat(at + 1u).w, FrameFloat(at + 2u).w);
}
uint4 InstanceTrees(uint i) { return FrameRow(FrameRow(2u).x + i * kInstanceRows + 3u); }   // nodes, triangles, corners, first surface

float BoxEntry(float3 low, float3 high, float3 origin, float3 inverse, float limit) {   // 1e30: missed
    const float3 a = (low - origin) * inverse, b = (high - origin) * inverse;
    const float3 lo = min(a, b), hi = max(a, b);
    const float enter = max(max(lo.x, lo.y), max(lo.z, 0.0F)), leave = min(min(hi.x, hi.y), min(hi.z, limit));
    return enter <= leave * 1.0000004F ? enter : 1.0e30F;
}
float3 SafeInverse(float3 d) {
    return 1.0F / float3(abs(d.x) < 1.0e-12F ? (d.x < 0.0F ? -1.0e-12F : 1.0e-12F) : d.x, abs(d.y) < 1.0e-12F ? (d.y < 0.0F ? -1.0e-12F : 1.0e-12F) : d.y,
                         abs(d.z) < 1.0e-12F ? (d.z < 0.0F ? -1.0e-12F : 1.0e-12F) : d.z);
}

#ifdef DVE_PATH_HYBRID
// Conservative segment vs. occupied cells. The clipped segment's coordinate
// ranges overestimate its coverage, even for diagonal rays. Widen for roundoff
// and the same grazing tolerance as BoxEntry. Never treat a cell as a hit.
bool OverlapsSurfaceGrid(float3 low, float3 high, float3 o, float3 d, float3 inv,
                         float enter, float limit, uint4 grid) {
    if (any(high - low <= 1.0e-6F)) return true;   // degenerate grid: visit, as the CPU packer requires extent
    const float3 farPlane = max((low - o) * inv, (high - o) * inv);
    const float leave = min(limit, min(farPlane.x, min(farPlane.y, farPlane.z)));
    const float3 scale = 4.0F / (high - low);
    const float3 a = d * enter, b = d * leave;
    const float3 pad = (abs(o) + abs(low) + abs(high) + abs(b)) * 0.000004F + 0.000001F;
    const uint3 first = (uint3)clamp(((o - low) + min(a, b) - pad) * scale, 0.0F, 3.0F);
    const uint3 last  = (uint3)clamp(((o - low) + max(a, b) + pad) * scale, 0.0F, 3.0F);
    const uint columns = ((15u << first.x) & (15u >> (3u - last.x))) * 0x1111u;
    const uint rows = (65535u << (first.y * 4u)) & (65535u >> ((3u - last.y) * 4u));
    const uint4 z = uint4(0, 1, 2, 3);
    return any((grid & (rows & columns)) * uint4(z >= first.z) * uint4(z <= last.z));
}

#endif

// Where the skin of what a path is inside of lies on something else (glass on a floor), the skin comes first.
static uint sLeaving = kNoInstance;

// The nearest face within limit; with anyHit, some face. `only`: one instance, or kNoInstance for all.
DVE_NOINLINE SceneHit TraceScene(float3 origin, float3 direction, float limit, uint only, bool anyHit) {
    SceneHit best;
    best.t = limit; best.instance = kNoInstance; best.face = 0u; best.u = best.v = 0.0F;
#ifdef DVE_TRANSPORT
    Count(0);
#ifdef DVE_HW
    // Keep software tie-breaking for coincident dielectric boundaries.
    if (only == kNoInstance && sLeaving == kNoInstance && limit > 0.0F) {
        RayDesc ray;
        ray.Origin = origin; ray.Direction = direction; ray.TMin = 1e-8F; ray.TMax = limit;
        RayQuery<RAY_FLAG_NONE> query;
        uint flags = anyHit ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE;
        if (opaqueOnly) flags |= RAY_FLAG_FORCE_NON_OPAQUE;
        query.TraceRayInline(gTop, flags, 255u, ray);
        while (query.Proceed()) {
            if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
                uint id = query.CandidateInstanceID();
                uint face = query.CandidatePrimitiveIndex() >> (id >> 23);
                uint at = InstanceTrees(id & 0x7fffffu).y + 3u * face;
                if ((gEffectsBulk[at].w & 2u) == 0) query.CommitNonOpaqueTriangleHit();
            }
        }
        Count(4);
        if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT && query.CommittedRayT() < limit) {
            uint id = query.CommittedInstanceID(), prim = query.CommittedPrimitiveIndex();
            float2 uv = query.CommittedTriangleBarycentrics();
            if ((id >> 23) && (prim & 1u)) uv = 1.0F - uv;
            best.t = query.CommittedRayT(); best.instance = id & 0x7fffffu;
            best.face = prim >> (id >> 23); best.u = uv.x; best.v = uv.y;
        }
        return best;
    }
#endif
#endif
    uint stack[48];
    uint depth = 0u, floorDepth = 0u, instance = kNoInstance, node = 0u, triangles = 0u, nodes = FrameRow(2u).z;
    float3 o = origin, d = direction;
    if (only != kNoInstance) {
        instance = only; o = IntoInstance(only, origin - InstancePlace(only)); d = IntoInstance(only, direction);
        const uint4 trees = InstanceTrees(only); nodes = trees.x; triangles = trees.y;
    }
    const float slack = sLeaving != kNoInstance ? 1.0e-4F : 0.0F;
    float3 inverse = SafeInverse(d);
    [loop] for (uint guard = 0u; guard < 4096u; ++guard) {
#ifdef DVE_TRANSPORT
        Count(1);
#endif
        uint4 low, high;
        if (instance == kNoInstance) { low = gEffectsFrame[nodes + node * 2u]; high = gEffectsFrame[nodes + node * 2u + 1u]; }
        else { low = gEffectsBulk[nodes + node * 2u]; high = gEffectsBulk[nodes + node * 2u + 1u]; }
        bool descend = false;
#ifdef DVE_PATH_HYBRID
        const float entry = BoxEntry(asfloat(low.xyz), asfloat(high.xyz), o, inverse, best.t + slack);
        bool visit = entry < 1.0e30F;
        [branch] if (visit && (low.w & high.w & 0x80000000u) != 0u) {
            const uint4 grid = gEffectsBulk[triangles - (low.w & 0x7FFFFFFFu)];
            visit = OverlapsSurfaceGrid(asfloat(low.xyz), asfloat(high.xyz), o, d, inverse, entry, best.t + slack, grid);
            low.w = node + 1u;
        }
        if (visit) {
#else
        if (BoxEntry(asfloat(low.xyz), asfloat(high.xyz), o, inverse, best.t + slack) < 1.0e30F) {
#endif
            if ((high.w & 0x80000000u) != 0u) {
                const uint left = low.w, right = high.w & 0x7FFFFFFFu;
                uint4 l0, l1, r0, r1;
                if (instance == kNoInstance) { l0 = gEffectsFrame[nodes + left * 2u]; l1 = gEffectsFrame[nodes + left * 2u + 1u]; r0 = gEffectsFrame[nodes + right * 2u]; r1 = gEffectsFrame[nodes + right * 2u + 1u]; }
                else { l0 = gEffectsBulk[nodes + left * 2u]; l1 = gEffectsBulk[nodes + left * 2u + 1u]; r0 = gEffectsBulk[nodes + right * 2u]; r1 = gEffectsBulk[nodes + right * 2u + 1u]; }
                const float el = BoxEntry(asfloat(l0.xyz), asfloat(l1.xyz), o, inverse, best.t + slack), er = BoxEntry(asfloat(r0.xyz), asfloat(r1.xyz), o, inverse, best.t + slack);
                const bool leftFirst = el <= er;
                if (max(el, er) < 1.0e30F && depth < 48u) stack[depth++] = leftFirst ? right : left;
                if (min(el, er) < 1.0e30F) { node = leftFirst ? left : right; descend = true; }
            } else if (instance == kNoInstance) {
                if (high.w > 0u) {
                    instance = low.w; floorDepth = depth;
                    o = IntoInstance(instance, origin - InstancePlace(instance)); d = IntoInstance(instance, direction); inverse = SafeInverse(d);
                    const uint4 trees = InstanceTrees(instance);
                    nodes = trees.x; triangles = trees.y; node = 0u; descend = true;
                }
            } else {
                [loop] for (uint k = 0u; k < high.w; ++k) {
                    const uint at = triangles + (low.w + k) * 3u;
                    const uint4 r0 = gEffectsBulk[at];
#ifdef DVE_TRANSPORT
                    if (opaqueOnly && (r0.w & 2u)) continue;
                    Count(2);
#endif
                    const float3 a = asfloat(gEffectsBulk[at + 1u].xyz), b = asfloat(gEffectsBulk[at + 2u].xyz);
                    const float3 p = cross(d, b);
                    const float det = dot(a, p);
                    if (abs(det) < 1.0e-20F) continue;
                    const float3 s = o - asfloat(r0.xyz);
                    const float u = dot(s, p) / det;
                    const float3 q = cross(s, a);
                    const float v = dot(d, q) / det, t = dot(b, q) / det;
                    const bool inside = (r0.w & 1u) != 0u ? (u >= 0.0F && u <= 1.0F && v >= 0.0F && v <= 1.0F) : (u >= 0.0F && v >= 0.0F && u + v <= 1.0F);
                    const float room = instance == best.instance ? 0.0F : instance == sLeaving ? slack : best.instance == sLeaving ? -slack : 0.0F;
#ifdef DVE_TRANSPORT
                    // An opaque hit anywhere on a shadow segment makes the
                    // accumulated transmittance zero, even behind glass.
                    if (shadowSegment && inside && t>0 && t<limit && !(r0.w & 2u)) {
                        Count(5);
                        best.instance=instance; best.face=low.w+k;
                        best.t=t; best.u=u; best.v=v;
                        return best;
                    }
#endif
                    if (inside && t > 0.0F && t < best.t + room) { best.t = t; best.instance = instance; best.face = low.w + k; best.u = u; best.v = v; }
                }
                if (anyHit && best.instance != kNoInstance) return best;
            }
        }
        if (descend) continue;
        if (instance != kNoInstance && depth == floorDepth) {
            if (only != kNoInstance) return best;
            instance = kNoInstance; o = origin; d = direction; inverse = SafeInverse(d); nodes = FrameRow(2u).z; floorDepth = 0u;
        }
        if (depth == 0u) return best;
        node = stack[--depth];
    }
    return best;
}

#ifdef DVE_TRANSPORT
SceneHit ProfileTrace(float3 o, float3 d, float reach, uint only, bool anyHit) {
    SceneHit h = TraceScene(o, d, reach, only, anyHit);
    if (h.instance == kNoInstance) Count(3);
    return h;
}
#define TraceScene ProfileTrace
#endif
struct SurfacePoint {
    float3 baseColor; float opacity;
    float3 emissive; float metallic;
    float roughness, specular, transmission, cutoff;
    float2 transmissionShape; // strength, angle in degrees
    uint model, blend;
    float3 attenuation; float attenuationDistance;
    float3 subsurface; float subsurfaceDistance;
    float3 foliage; float foliageTransmittance; float foliageWrap;
    SurfaceLayers layers;
};
SurfacePoint LoadSurface(uint surface) {
    const uint at = SurfaceRow(surface);
    const float4 r0 = FrameFloat(at), r1 = FrameFloat(at + 1u), r2 = FrameFloat(at + 2u), r3 = FrameFloat(at + 3u), r4 = FrameFloat(at + 4u), r5 = FrameFloat(at + 5u), r6 = FrameFloat(at + 6u), r9 = FrameFloat(at + 9u);
    SurfacePoint s;
    s.baseColor = r0.rgb; s.opacity = r0.a; s.emissive = r1.rgb; s.metallic = r1.w;
    s.roughness = r2.x; s.specular = r2.y; s.model = asuint(r2.z); s.blend = asuint(r2.w);
    s.transmissionShape = FrameFloat(at + 16u).xy;
    s.transmission = r4.z; s.cutoff = r6.y;
    s.attenuation = r9.rgb; s.attenuationDistance = r9.w;
    s.subsurface = r3.rgb; s.subsurfaceDistance = r3.w;
    s.foliage = r5.rgb; s.foliageTransmittance = r5.w; s.foliageWrap = r6.x;
    s.layers = LoadSurfaceLayers(surface);
    return s;
}
bool Refracts(SurfacePoint s) { return s.transmission > 0.0F; }
bool UsesCameraTransport(SurfacePoint s) { return s.transmission > 0.0F || (s.metallic >= 1.0F && s.roughness <= 0.001F); }
float3 Emitted(SurfacePoint s) { return s.model == kModelEmissive ? s.baseColor + s.emissive : s.emissive; }

float3 UnpackNormal(uint packed) {
    const float2 e = float2(packed & 65535u, packed >> 16u) / 65535.0F * 2.0F - 1.0F;
    float3 n = float3(e, 1.0F - abs(e.x) - abs(e.y));
    if (n.z < 0.0F) n.xy = (1.0F - abs(n.yx)) * float2(n.x >= 0.0F ? 1.0F : -1.0F, n.y >= 0.0F ? 1.0F : -1.0F);
    return normalize(n);
}

struct ScenePoint {
    float3 position, geometric, normal;   // both normals on the surface's own outward side
    uint surface;
    bool rectangle;                       // a voxel's face
    SurfacePoint material;
};
uint HitSurface(SceneHit h) {
    const uint4 trees = InstanceTrees(h.instance);
    return trees.w + (gEffectsBulk[trees.y + h.face * 3u].w >> 2u);
}
// Colour, roughness and glow where a ray ended, pictures and vertex colours included. Not in it: normal maps,
// procedural patterns, layers, decals and marks, which only the surface seen directly has.
DVE_NOINLINE ScenePoint LoadScenePoint(SceneHit h, float3 origin, float3 direction) {
    ScenePoint p;
    const uint4 trees = InstanceTrees(h.instance);
    const uint at = trees.y + h.face * 3u;
#ifdef DVE_VIRTUAL_PAGES
    // Ray hits, including secondary rays, drive residency. Rectangle
    // records are emitted by the sparse voxel surface mesher.
    const uint pool = FrameRow(FrameRow(2u).x + h.instance*kInstanceRows + 4u).z != 0u &&
                      (gVirtual.x&4u) ? 4u : 16u;
    const uint4 r0=VirtualRow(at,0u,3u,pool);
    const uint4 r1=VirtualRow(at,1u,3u,pool);
    const uint4 r2=VirtualRow(at,2u,3u,pool);
#else
    const uint4 r0 = gEffectsBulk[at], r1 = gEffectsBulk[at + 1u];
    const uint4 r2 = gEffectsBulk[at + 2u];
#endif
    const float3 a = asfloat(r1.xyz), b = asfloat(r2.xyz);
    p.rectangle = (r0.w & 1u) != 0u;
    p.surface = trees.w + (r0.w >> 2u);
    p.position = origin + direction * h.t;
    const float3 flat3 = normalize(cross(a, b)), local = asfloat(r0.xyz) + a * h.u + b * h.v;
    p.geometric = p.normal = normalize(OutOfInstance(h.instance, flat3));
    p.material = LoadSurface(p.surface);
    float2 uv = 0.0F.xx;
    if (!p.rectangle) {
        const uint c = trees.z + r1.w;
        // Meshlet-local indices share attributes across adjacent faces.
        // Unclustered triangles encode the consecutive triple 0,1,2.
        const uint4 c0 = gEffectsBulk[c + (r2.w & 255u)];
        const uint4 c1 = gEffectsBulk[c + ((r2.w >> 8u) & 255u)];
        const uint4 c2 = gEffectsBulk[c + ((r2.w >> 16u) & 255u)];
        const float w = 1.0F - h.u - h.v;
        const float3 smooth3 = UnpackNormal(c0.x) * w + UnpackNormal(c1.x) * h.u + UnpackNormal(c2.x) * h.v;
        if (dot(smooth3, smooth3) > 1.0e-12F) {
            p.normal = normalize(OutOfInstance(h.instance, smooth3));
            if (dot(p.normal, p.geometric) < 0.0F) p.geometric = -p.geometric;
        }
        uv = asfloat(c0.yz) * w + asfloat(c1.yz) * h.u + asfloat(c2.yz) * h.v;
        float4 tint = 0.0F.xxxx;
        [unroll] for (uint k = 0u; k < 4u; ++k) tint[k] = (float((c0.w >> (8u * k)) & 255u) * w + float((c1.w >> (8u * k)) & 255u) * h.u + float((c2.w >> (8u * k)) & 255u) * h.v) / 255.0F;
        p.material.baseColor *= tint.rgb; p.material.opacity *= tint.a;
    }
    const uint s = SurfaceRow(p.surface);
    const uint4 images = FrameRow(s + 10u), sizes = FrameRow(s + 11u), mapping = FrameRow(s + 12u);
    if (any(images.xyz != kNoRow)) {
        const float4 transform = FrameFloat(s + 13u);
        const float turn = FrameFloat(s + 14u).x, band = FrameFloat(s + 7u).y;
        const uint4 options = FrameRow(s + 15u);
        const bool triplanar = mapping.z >= 2u;
        const float3 q = (mapping.z == 2u ? p.position : local) * max(abs(asfloat(mapping.x)), 1.0e-6F);
        const float3 facing = abs(mapping.z == 2u ? p.geometric : flat3);
        float3 weight = pow(max(facing, 1.0e-6F), max(asfloat(mapping.y), 1.0e-4F));
        weight /= weight.x + weight.y + weight.z;
        float4 color = 0.0F.xxxx, orm = 0.0F.xxxx, glow = 0.0F.xxxx;
        [loop] for (int axis = 0; axis < 3; ++axis) {
            const float w = triplanar ? weight[axis] : axis == 0 ? 1.0F : 0.0F;
            if (w < 1.0e-3F) continue;
            const float2 raw = triplanar ? (axis == 0 ? q.zy : axis == 1 ? q.xz : q.xy) : uv;
            const float2 scaled = raw * transform.xy;
            const float2 c = float2(cos(turn) * scaled.x - sin(turn) * scaled.y, sin(turn) * scaled.x + cos(turn) * scaled.y) + transform.zw;
            const float shift = triplanar ? band : 0.0F;
            if (images.x != kNoRow) color += w * ColorUntiled(images.x, sizes.x, c, shift, axis, options.x != 0u);
            if (images.y != kNoRow) orm += w * ColorUntiled(images.y, sizes.y, c, shift, axis, false);
            if (images.z != kNoRow) glow += w * ColorUntiled(images.z, sizes.z, c, shift, axis, options.y != 0u);
        }
        if (images.x != kNoRow) { p.material.baseColor *= color.rgb; p.material.opacity *= color.a; }
        if (images.y != kNoRow) { p.material.roughness *= orm.g; p.material.metallic *= orm.b; }
        if (images.z != kNoRow) p.material.emissive *= glow.rgb;
    }
    return p;
}
#endif
