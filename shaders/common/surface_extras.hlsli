#ifndef DVE_SURFACE_EXTRAS_HLSLI
#define DVE_SURFACE_EXTRAS_HLSLI
#include "compiler.hlsli"
// Damage marks, decals and height-map relief on scene surfaces. The CPU twins: src/surface_marks.cpp,
// src/material_decal.cpp (with src/material_layers.cpp) and src/voxel_displacement.cpp.
// Needs surface_tables.hlsli and material_surface_detail.hlsli before it.

struct ExtraSurface { float3 baseColor; float opacity; float3 normal; float metallic; float roughness; float specular; float3 emissive; };

float ExtraSmooth(float a, float b, float x) {
    if (!(b > a)) return x >= b ? 1.0F : 0.0F;
    const float t = saturate((x - a) / (b - a));
    return t * t * (3.0F - 2.0F * t);
}
DVE_NOINLINE float MarkCrackEdge(float3 q, uint seed) {
    const int3 c = int3(floor(q));
    float f1 = 1.0e9F, f2 = 1.0e9F;
    [loop] for (int i = 0; i < 27; ++i) {
        const int3 n = c + int3(i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1);
        const uint h = SurfaceCellHash(n, seed);
        const float d = distance(q, float3(n) + float3(SurfaceUnit(h), SurfaceUnit(SurfaceMix(h + 1u)), SurfaceUnit(SurfaceMix(h + 2u))));
        if (d < f1) { f2 = f1; f1 = d; } else if (d < f2) f2 = d;
    }
    return f2 - f1;
}
DVE_NOINLINE void ApplySurfaceMarks(inout ExtraSurface s, uint2 objectId, float3 p, float footprint) {
    const uint first = FrameRow(1u).x, count = FrameRow(1u).y;
    float exposure = 0.0F, scorch = 0.0F, cracks = 0.0F;
    [loop] for (uint i = 0u; i < count; ++i) {
        const uint4 last = FrameRow(first + i * 3u + 2u);
        if (any(last.zw != objectId)) continue;
        const float4 place = FrameFloat(first + i * 3u), look = FrameFloat(first + i * 3u + 1u);
        const float r = place.w, d = distance(p, place.xyz), reach = asfloat(last.x);
        if (d > r * max(max(look.w, reach), 1.25F) * 1.05F) continue;
        exposure = max(exposure, look.x * (1.0F - ExtraSmooth(r, r * 1.25F, d)));
        if (look.y > 0.0F) {
            SurfaceDetailRecord noise = (SurfaceDetailRecord)0;
            noise.pattern = 4u; noise.periodMeters = max(r * 0.4F, 1.0e-4F); noise.seed = last.y; noise.rotationW = 1.0F; noise.grainStretch = 1.0F;
            const float ragged = 0.35F * SampleSurfacePattern(noise, p, footprint).x;
            scorch = max(scorch, look.y * (1.0F - ExtraSmooth(r, r * look.w, r + max(d - r, 0.0F) * (1.0F - ragged))));
        }
        if (look.z > 0.0F && d > r * 0.95F) {
            const float cell = r * 0.35F, width = 0.045F;
            const float visible = footprint > 0.0F ? saturate(width * cell / footprint) : 1.0F;
            const float thin = 1.0F - ExtraSmooth(width * 0.5F, width, MarkCrackEdge((p - place.xyz) / cell, last.y ^ 0x6372616bu));
            cracks = max(cracks, look.z * thin * (1.0F - ExtraSmooth(r, r * reach, d)) * visible);
        }
    }
    if (exposure <= 0.0F && scorch <= 0.0F && cracks <= 0.0F) return;
    if (exposure > 0.0F) {
        const float grey = dot(s.baseColor, float3(0.2126F, 0.7152F, 0.0722F));
        s.baseColor = lerp(s.baseColor, saturate(lerp(s.baseColor, grey.xxx, 0.35F) * 1.25F + 0.04F), exposure);
        s.roughness = lerp(s.roughness, max(s.roughness, 0.9F), exposure);
        s.metallic = lerp(s.metallic, s.metallic * 0.5F, exposure);
    }
    const float soot = saturate(scorch);
    s.baseColor *= lerp(1.0F, 0.07F, soot) * lerp(1.0F, 0.15F, saturate(cracks));
    s.roughness = lerp(s.roughness, 0.95F, max(soot, cracks));
    s.metallic *= 1.0F - soot;
    s.specular *= lerp(1.0F, 0.5F, soot);
}

float3 DecalUnit(float3 v, float3 otherwise) { const float d = dot(v, v); return d > 1.0e-20F ? v / sqrt(d) : otherwise; }
DVE_NOINLINE void ApplyDecals(inout ExtraSurface s, float3 worldPosition) {
    const uint first = FrameRow(0u).z, count = FrameRow(0u).w;
    const float3 worldNormal = s.normal;
    float height = 0.5F;
    [loop] for (uint i = 0u; i < count; ++i) {
        const uint at = first + i * 10u;
        const float4 centre = FrameFloat(at), halfSize = FrameFloat(at + 4u);
        const float3 relative = worldPosition - centre.xyz;
        const float4 tangent = FrameFloat(at + 1u), bitangent = FrameFloat(at + 2u);
        const uint4 axisRow = FrameRow(at + 3u);
        const float3 axis = asfloat(axisRow.xyz);
        const float3 inside = halfSize.xyz - abs(float3(dot(relative, tangent.xyz), dot(relative, bitangent.xyz), dot(relative, axis)));
        if (any(inside <= 0.0F) || (axisRow.w & 0x10000u) == 0u) continue;
        const float3 edge = centre.w > 0.0F ? saturate(inside / max(min(halfSize.xyz, centre.www), 1.0e-9F)) : 1.0F.xxx;
        const float facing = abs(dot(worldNormal, axis));
        const float turn = tangent.w >= 1.0F ? (facing >= 1.0F ? 1.0F : 0.0F) : saturate((facing - tangent.w) / max(1.0e-5F, 1.0F - tangent.w));
        const float mask = saturate(edge.x * edge.y * edge.z * turn * bitangent.w) * saturate(halfSize.w);
        if (!(mask > 0.0F)) continue;
        const uint channels = axisRow.w & 255u, blend = (axisRow.w >> 8u) & 15u, policy = (axisRow.w >> 12u) & 15u;
        const float4 color = FrameFloat(at + 5u), glow = FrameFloat(at + 6u), detail = FrameFloat(at + 7u), depth = FrameFloat(at + 8u);
        float coverage = mask;
        if ((channels & 64u) != 0u && depth.z > 0.0F)
            coverage = saturate(mask * saturate(0.5F + ((depth.y - height) * depth.z + depth.w) / max(1.0e-5F, FrameFloat(at + 9u).x)) * 2.0F);
        if (!(coverage > 0.0F)) continue;
        // A decal without colour carries the surface's own colour through its blend, as on the CPU
        const float3 layer = (channels & 1u) != 0u ? color.rgb : s.baseColor;
        if (blend == 0u) s.baseColor = lerp(s.baseColor, layer, coverage);
        else if (blend == 1u) s.baseColor = lerp(s.baseColor, s.baseColor * layer, coverage);
        else s.baseColor = max(0.0F.xxx, s.baseColor + layer * coverage);
        if ((channels & 4u) != 0u) s.roughness = lerp(s.roughness, detail.w, coverage);
        if ((channels & 8u) != 0u) s.metallic = lerp(s.metallic, glow.w, coverage);
        s.roughness = saturate(s.roughness); s.metallic = saturate(s.metallic);
        s.emissive = max(0.0F.xxx, s.emissive + ((channels & 16u) != 0u ? glow.rgb * coverage : 0.0F.xxx));
        if ((channels & 32u) != 0u) {
            if (policy == 1u) s.opacity = saturate(lerp(s.opacity, depth.x, coverage));
            else if (policy == 2u) s.opacity = saturate(lerp(s.opacity, s.opacity * depth.x, coverage));
            else if (policy == 3u) s.opacity = saturate(lerp(s.opacity, max(s.opacity, depth.x), coverage));
            else if (policy == 4u) s.opacity = saturate(depth.x);
        }
        if ((channels & 64u) != 0u) height = lerp(height, depth.y, coverage);
        if ((channels & 2u) != 0u) {
            const float3 up = float3(0.0F, 0.0F, 1.0F), d = DecalUnit(detail.xyz, up);
            const float3 bent = DecalUnit(lerp(up, DecalUnit(float3(d.xy, d.z), up), saturate(coverage)), up);
            const float3 N = DecalUnit(s.normal, up);
            s.normal = DecalUnit(DecalUnit(tangent.xyz, float3(1, 0, 0)) * bent.x + DecalUnit(bitangent.xyz, float3(0, 1, 0)) * bent.y + N * bent.z, N);
        }
    }
}

// ---- Relief ----------------------------------------------------------------------------------------------------
struct ReliefMaterial { uint image, imageSize; float tile, band, texel, depth; SurfaceDetailRecord pattern; };
ReliefMaterial LoadRelief(uint surface, SurfaceDetailRecord pattern) {
    const uint at = SurfaceRow(surface);
    ReliefMaterial m;
    m.image = FrameRow(at + 10u).w; m.imageSize = FrameRow(at + 11u).w;
    m.band = FrameFloat(at + 7u).y; m.depth = FrameFloat(at + 7u).z;
    m.tile = FrameFloat(at + 14u).y; m.texel = FrameFloat(at + 14u).z;
    m.pattern = pattern;
    return m;
}
float2 FaceUv(float3 p, int axis) { return axis == 0 ? p.zy : axis == 1 ? p.xz : p.xy; }
DVE_NOINLINE float ReliefHeight(ReliefMaterial m, float3 p, int axis) {
    if (m.image == kNoRow) return saturate(0.5F + 0.5F * SampleSurfacePattern(m.pattern, p, 0.0F).x);
    return HeightUntiled(m.image, m.imageSize, FaceUv(p, axis) * m.tile, m.band, axis);
}
float3 AxisVector(int a) { return float3(a == 0 ? 1.0F : 0.0F, a == 1 ? 1.0F : 0.0F, a == 2 ? 1.0F : 0.0F); }
int MainAxis(float3 n) { n = abs(n); return n.x >= n.y && n.x >= n.z ? 0 : n.y >= n.z ? 1 : 2; }
// A graphics driver copies a function into every place that calls it, and a height may be a whole procedural pattern:
// so each of these asks for heights in one place only, inside its loop.
DVE_NOINLINE float3 ReliefNormal(ReliefMaterial m, float3 p, float3 faceNormal) {
    const int a = MainAxis(faceNormal);
    const float3 u = a == 0 ? float3(0, 0, 1) : float3(1, 0, 0), v = a == 1 ? float3(0, 0, 1) : float3(0, 1, 0);
    float3 slope = 0.0F.xxx;
    [loop] for (uint i = 0u; i < 4u; ++i) {
        const float3 to = (i < 2u ? u : v) * ((i & 1u) == 0u ? 1.0F : -1.0F);
        slope += to * ReliefHeight(m, p + to * m.texel, a);
    }
    return normalize(faceNormal - slope * (m.depth / (2.0F * m.texel)));
}
// Shading only: where the view ray meets the height field under the face
DVE_NOINLINE float3 ReliefParallax(ReliefMaterial m, float3 p, float3 faceNormal, float3 view) {
    const int a = MainAxis(faceNormal);
    const float3 perDepth = -(view - faceNormal * dot(view, faceNormal)) / max(dot(view, faceNormal), 0.1F);
    const uint steps = 32u;
    float before = 0.0F, surfaceBefore = 0.0F, found = m.depth;
    [loop] for (uint i = 0u; i <= steps; ++i) {
        const float z = m.depth * float(i) / float(steps), s = (1.0F - ReliefHeight(m, p + perDepth * z, a)) * m.depth;
        if (z >= s) {
            const float x = surfaceBefore - before, y = z - s;
            found = before + (z - before) * (x + y > 0.0F ? x / (x + y) : 0.0F);
            break;
        }
        before = z; surfaceBefore = s;
    }
    return p + perDepth * found;
}

uint ReliefVoxel(uint object, int3 cell) {   // 0 air, 1 plain, 2 carved
    const uint4 low = FrameRow(object); const int3 size = asint(FrameRow(object + 1u).xyz);
    const int3 c = cell - asint(low.xyz);
    if (any(c < 0) || any(c >= size)) return 0u;
    const uint at = (uint(c.z) * uint(size.y) + uint(c.y)) * uint(size.x) + uint(c.x);
    return (gEffectsBulk[low.w + (at >> 6u)][(at >> 4u) & 3u] >> (2u * (at & 15u))) & 3u;
}
DVE_NOINLINE uint OpenFaces(uint object, int3 v) {
    uint open = 0u;
    [loop] for (uint k = 0u; k < 6u; ++k) {
        int3 n = v; n[k >> 1u] += (k & 1u) != 0u ? 1 : -1;
        if (ReliefVoxel(object, n) == 0u) open |= 1u << k;
    }
    return open;
}
// How far a point (metres, object space) lies below the most nearly broken face: >= 0 is solid
DVE_NOINLINE float ReliefSlack(ReliefMaterial m, int3 cell, float3 size, uint open, float3 p, out int face) {
    float worst = 1.0e30F;
    face = -1;
    [loop] for (int k = 0; k < 6; ++k) {
        if ((open & (1u << uint(k))) == 0u) continue;
        const int a = k >> 1; const bool up = (k & 1) != 0;
        const float plane = float(cell[a] + (up ? 1 : 0)) * size[a];
        float3 onFace = p; onFace[a] = plane;
        const float s = ((up ? plane - p[a] : p[a] - plane) - (1.0F - ReliefHeight(m, onFace, a)) * m.depth) / size[a];
        if (s < worst) { worst = s; face = k; }
    }
    return worst;
}
struct ReliefHit {
    bool found, carved;      // carved: the face was cut back here, so its normal follows from the heights around onFace
    float3 position, onFace, normal;
};
// From where a ray enters `cell` on, through carved-away parts into the voxels behind them. Distances in metres.
DVE_NOINLINE ReliefHit TraceRelief(ReliefMaterial m, uint object, float3 origin, float3 direction, float start, int3 cell, float3 entryNormal, uint mostCells, uint steps) {
    ReliefHit hit;
    hit.found = hit.carved = false; hit.normal = entryNormal; hit.position = hit.onFace = origin + direction * start;
    const float3 size = FrameFloat(object + 2u).xyz;
    const float3 safe = float3(abs(direction.x) < 1.0e-9F ? 1.0e-9F : direction.x, abs(direction.y) < 1.0e-9F ? 1.0e-9F : direction.y, abs(direction.z) < 1.0e-9F ? 1.0e-9F : direction.z);
    float t = start;
    [loop] for (uint n = 0u; n < mostCells; ++n) {
        const float3 far3 = ((float3(cell) + float3(safe.x > 0.0F ? 1.0F : 0.0F, safe.y > 0.0F ? 1.0F : 0.0F, safe.z > 0.0F ? 1.0F : 0.0F)) * size - origin) / safe;
        const int out3 = far3.x <= far3.y && far3.x <= far3.z ? 0 : far3.y <= far3.z ? 1 : 2;
        const float leave = max(far3[out3], t);
        const uint kind = ReliefVoxel(object, cell);
        const uint open = kind == 2u ? OpenFaces(object, cell) : 0u;
        if (kind != 0u && open == 0u) {
            hit.found = true; hit.normal = entryNormal; hit.position = hit.onFace = origin + direction * t;
            return hit;
        }
        if (kind != 0u) {
            float at = t, low = t, high = t;
            uint phase = 0u, step = 0u;     // 0: walk until inside, 1: halve ten times, 2: which face is it
            [loop] for (uint i = 0u; i < steps + 14u; ++i) {
                int face = -1;
                const float slack = ReliefSlack(m, cell, size, open, origin + direction * at, face);
                if (phase == 0u) {
                    if (slack >= 0.0F) {
                        if (step == 0u) {
                            hit.found = true; hit.normal = entryNormal; hit.position = hit.onFace = origin + direction * t;
                            return hit;
                        }
                        high = at; phase = 1u; step = 0u; at = 0.5F * (low + high);
                        continue;
                    }
                    low = at;
                    if (++step > steps) break;
                    at = lerp(t, leave, float(step) / float(steps));
                } else if (phase == 1u) {
                    if (slack >= 0.0F) high = at; else low = at;
                    if (++step == 10u) { phase = 2u; at = high; } else at = 0.5F * (low + high);
                } else {
                    const int a = face >> 1; const bool up = (face & 1) != 0;
                    hit.position = hit.onFace = origin + direction * high;
                    hit.onFace[a] = float(cell[a] + (up ? 1 : 0)) * size[a];
                    hit.found = hit.carved = true;
                    hit.normal = AxisVector(a) * (up ? 1.0F : -1.0F);
                    return hit;
                }
            }
        }
        t = leave;
        cell[out3] += safe[out3] > 0.0F ? 1 : -1;
        entryNormal = AxisVector(out3) * (safe[out3] > 0.0F ? -1.0F : 1.0F);
        const int3 c = cell - asint(FrameRow(object).xyz);
        if (any(c < 0) || any(c >= asint(FrameRow(object + 1u).xyz))) return hit;
    }
    return hit;
}
#endif
