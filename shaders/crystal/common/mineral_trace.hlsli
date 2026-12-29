#ifndef DVE_MINERAL_TRACE_HLSLI
#define DVE_MINERAL_TRACE_HLSLI
// Rays through a specimen: voxels, exact crystals and host rock (MIT). Used by the film shader and the bake.
#include "mineral_crystal.hlsli"

struct Hit { float t; float3 n; uint prim; uint material; float3 smoothN; float painted; };

bool BoxHit(float3 lo, float3 hi, float3 o, float3 inv, float tmax, out float tn) {
    float3 a = (lo - o) * inv, b = (hi - o) * inv, mn = min(a, b), mx = max(a, b);
    tn = max(max(mn.x, mn.y), max(mn.z, 0.0F));
    return tn <= min(min(mx.x, mx.y), min(mx.z, tmax));
}

// ---- voxels -----------------------------------------------------------------
uint VoxelAt(int3 c, Frame f) { if (any(c < 0) || any(c >= int3(f.grid.xyz))) return 0; return voxels[uint(c.x) + f.grid.x * (uint(c.y) + f.grid.y * uint(c.z))]; }
// Steps until the voxel material differs from `from` (0 = empty). Returns the voxel entered; 0 with t < tmax means open air.
bool VoxelTrace(Frame f, float3 o, float3 d, uint fromMat, float tmax, inout Hit h, out uint entered) {
    entered = 0;
    float s = f.gridBox.w; float3 lo = f.gridBox.xyz, hi = lo + float3(f.grid.xyz) * s, inv = 1.0F / d;
    float tn; if (!BoxHit(lo, hi, o, inv, tmax, tn)) return false;
    float3 p = (o + d * (tn + 1e-5F) - lo) / s; int3 c = clamp(int3(floor(p)), 0, int3(f.grid.xyz) - 1), stp = int3(sign(d));
    float3 dt = abs(inv) * s, side = (float3(c) + max(float3(stp), 0.0F)) * s + lo; side = (side - o) * inv;
    float t = tn; int ax = -1; { float3 a = (lo - o) * inv, b = (hi - o) * inv, mn = min(a, b); ax = mn.x > mn.y ? (mn.x > mn.z ? 0 : 2) : (mn.y > mn.z ? 1 : 2); }
    for (int i = 0; i < 1200; ++i) {
        uint q = VoxelAt(c, f), m = q >> 24;
        if (m != fromMat && !(i == 0 && fromMat == 0 && tn <= 0.0F)) {
            if (t >= tmax) return false;
            h.t = max(t, 0.0F); h.n = 0; h.n[ax] = float(-stp[ax]); h.smoothN = h.n; h.prim = q & kNoPrim; h.painted = -1; if (m > 0 && materials[m - 1].vein.z > 0) { h.painted = -2.0F - float(h.prim); h.prim = kNoPrim; } else if (h.prim >= 0xFFFF00u) { uint k = h.prim & 255u; h.painted = k < 255u ? float(k) / 254.0F : -1.0F; h.prim = kNoPrim; } h.material = m - 1; entered = m << 24 | h.prim; return true;
        }
        if (side.x < side.y && side.x < side.z) ax = 0; else ax = side.y < side.z ? 1 : 2;
        t = side[ax]; side[ax] += dt[ax]; c[ax] += stp[ax];
        if (c[ax] < 0 || c[ax] >= int(f.grid[ax])) {
            if (fromMat == 0 || t >= tmax) return false;
            h.t = t; h.n = 0; h.n[ax] = float(-stp[ax]); h.smoothN = h.n; h.prim = kNoPrim; h.material = 0; entered = 0; return true;
        }
    }
    return false;
}

// ---- exact crystals -----------------------------------------------------------
void HitPrim(uint i, float3 o, float3 d, inout Hit h) {
    Prim p = prims[i]; float3 r = o - p.center;
    if (p.planeCount == 0) {
        float b = dot(r, d), c = dot(r, r) - p.halfW * p.halfW, q = b * b - c; if (q < 0) return;
        float t = -b - sqrt(q); if (t > 1e-5F && t < h.t) { h.t = t; h.n = h.smoothN = normalize(r + d * t); h.prim = i; h.material = p.material; h.painted = -1; } return;
    }
    float tn = -1e30F, tf = p.chipCount > 0 ? 1e30F : h.t; float3 n = 0;
    for (uint k = 0; k < p.planeCount; ++k) {
        float4 q = planes[p.planeStart + k]; float dn = dot(q.xyz, d), e = q.w - dot(q.xyz, r);
        if (abs(dn) < 1e-9F) { if (e < 0) return; continue; }
        float t = e / dn;
        if (dn < 0) { if (t > tn) { tn = t; n = q.xyz; } } else tf = min(tf, t);
        if (tn > tf) return;
    }
    if (p.dome > 0) { float a, b; if (!DomeSpan(p, r, d, a, b)) return; if (a > tn) { tn = a; n = DomeNormal(p, DomeSpace(p, r + d * a)); } tf = min(tf, b); if (tn > tf) return; }
#ifdef DVE_CRYSTAL_RELIEF
    if (p.dome < 0) { float3 m; const float over = ReliefOver(p, r + d * max(tn, 0), m); if (over < 0 && tn > 0) { float t = tn; if (!ReliefMeet(p, r, d, -1, t, m) || t < tn || t > tf) return; tn = t; n = m; } }
#endif
    if (p.chipCount > 0) { // go on through the hollows
        float t = max(tn, 0); bool inHollow = false;
        for (int pass = 0; pass < 3; ++pass) {
            bool any_ = false; for (uint c = 0; c < p.chipCount; ++c) { float4 q = planes[p.flawStart + c * 2]; float3 w = r + d * t - q.xyz; float l = dot(w, w); if (l >= q.w * q.w * (1 - 2e-5F)) continue; float b = dot(w, d); t += -b + sqrt(max(0, b * b - l + q.w * q.w)); n = (q.xyz - r - d * t) / q.w; any_ = true; }
            if (!any_) break; inHollow = true;
        }
        if (inHollow) { if (t >= tf - 1e-5F) return; tn = t; }
    }
    if (tn > 1e-5F && tn < h.t) { h.t = tn; h.n = h.smoothN = n; h.prim = i; h.material = p.material; h.painted = -1; }
}
void HitTri(uint i, float3 o, float3 d, inout Hit h) {
    Tri q = tris[i]; float3 pv = cross(d, q.e2.xyz); float det = dot(q.e1.xyz, pv); if (abs(det) < 1e-12F) return;
    float inv = 1 / det; float3 tv = o - q.p0.xyz; float u = dot(tv, pv) * inv; if (u < 0 || u > 1) return;
    float3 qv = cross(tv, q.e1.xyz); float v = dot(d, qv) * inv; if (v < 0 || u + v > 1) return;
    float t = dot(q.e2.xyz, qv) * inv;
    if (t > 2e-4F && t < h.t) { h.t = t; float3 g = normalize(cross(q.e1.xyz, q.e2.xyz)); h.n = dot(g, d) < 0 ? g : -g; float3 sn = normalize(q.n0.xyz * (1 - u - v) + q.n1.xyz * u + q.n2.xyz * v); h.smoothN = dot(sn, d) < 0 ? sn : h.n; h.prim = kNoPrim; h.material = uint(q.p0.w + .5F); h.painted = q.e1.w <= -2 ? PackColor(UnpackColor(q.e1.w) * (1 - u - v) + UnpackColor(q.e2.w) * u + UnpackColor(q.n0.w) * v) : q.e1.w < 0 ? -1.0F : q.e1.w * (1 - u - v) + q.e2.w * u + q.n0.w * v; }
}
// Nearest surface. Clear crystals made of `skip` are ignored: grown-together crystals have no visible wall between them.
bool SceneTrace(float3 o, float3 d, float tmax, int skip, out Hit h) {
    h = (Hit)0; h.t = tmax; h.prim = kNoPrim; h.material = 0xFFFFFFFFu;
    float3 inv = 1 / d; uint stack[40]; int sp = 0; uint n = 0; float t0;
    if (!BoxHit(nodes[0].lo, nodes[0].hi, o, inv, h.t, t0)) return false;
    for (int guard = 0; guard < 6000; ++guard) {
        Node q = nodes[n];
        if (q.count > 0) {
            for (uint i = 0; i < q.count; ++i) { uint r = refs[q.first + i]; if (r & 0x80000000u) HitTri(r & 0x7FFFFFFFu, o, d, h); else if (int(prims[r].material) != skip) HitPrim(r, o, d, h); }
            if (sp == 0) break; n = stack[--sp];
        } else {
            float ta, tb; bool a = BoxHit(nodes[q.first].lo, nodes[q.first].hi, o, inv, h.t, ta), b = BoxHit(nodes[q.first + 1].lo, nodes[q.first + 1].hi, o, inv, h.t, tb);
            if (a && b) { bool near = ta <= tb; n = near ? q.first : q.first + 1; if (sp < 40) stack[sp++] = near ? q.first + 1 : q.first; }
            else if (a) n = q.first; else if (b) n = q.first + 1; else { if (sp == 0) break; n = stack[--sp]; }
        }
    }
    return h.material != 0xFFFFFFFFu;
}
bool InsidePrim(uint i, float3 x) {
    Prim p = prims[i]; float3 r = x - p.center;
    if (p.planeCount == 0) return dot(r, r) < p.halfW * p.halfW;
    for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; if (dot(q.xyz, r) > q.w - 2e-6F) return false; }
    if (p.dome > 0) { if (DomeGauge(p, r) > -2e-6F) return false; }
#ifdef DVE_CRYSTAL_RELIEF
    if (p.dome < 0) { float3 m; if (ReliefOver(p, r, m) < 2e-6F) return false; }
#endif
    return !Chipped(p, r);
}
// Another clear crystal containing x; one of the same mineral wins.
uint FindMedium(float3 x, uint except, uint mat) {
    uint stack[40]; int sp = 0; uint n = 0, found = kNoPrim;
    for (int guard = 0; guard < 4000; ++guard) {
        Node q = nodes[n]; bool into = all(x >= q.lo) && all(x <= q.hi);
        if (into && q.count == 0) { n = q.first; if (sp < 40) stack[sp++] = q.first + 1; continue; }
        if (into) for (uint i = 0; i < q.count; ++i) { uint r = refs[q.first + i]; if ((r & 0x80000000u) || r == except) continue; uint m = prims[r].material; if (materials[m].base.w != 1.0F) continue; if (InsidePrim(r, x)) { found = r; if (m == mat) return r; } }
        if (sp == 0) break; n = stack[--sp];
    }
    return found;
}
#endif
