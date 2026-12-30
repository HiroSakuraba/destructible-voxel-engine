// Hemi-octahedral parallax impostor helpers adapted from SmartImposter (MIT).
// See third_party/smart_imposter/NOTICE.md.

#ifndef DVE_OCTAHEDRAL_IMPOSTOR_HLSLI
#define DVE_OCTAHEDRAL_IMPOSTOR_HLSLI

float dve_sign_nz(float v) { return v >= 0.0 ? 1.0 : -1.0; }

float2 dve_oct_encode(float3 n) {
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1e-20);
    float2 p = n.xz;
    if (n.y < 0.0) p = (1.0 - abs(p.yx)) * float2(dve_sign_nz(p.x), dve_sign_nz(p.y));
    return p;
}

float3 dve_oct_decode(float2 e) {
    float3 v = float3(e.x, 1.0 - abs(e.x) - abs(e.y), e.y);
    if (v.y < 0.0) {
        float2 p = (1.0 - abs(v.zx)) * float2(dve_sign_nz(v.x), dve_sign_nz(v.z));
        v.x = p.x;
        v.z = p.y;
    }
    return normalize(v);
}

float2 dve_hemi_oct_encode(float3 d) {
    d.y = max(d.y, 0.0);
    d /= max(abs(d.x) + d.y + abs(d.z), 1e-20);
    return float2(d.x + d.z, d.x - d.z) * 0.5 + 0.5;
}

float3 dve_hemi_oct_decode(float2 uv) {
    float2 o = uv * 2.0 - 1.0;
    float2 p = float2(o.x + o.y, o.x - o.y) * 0.5;
    return normalize(float3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y));
}

void dve_impostor_frame_basis(float3 f, out float3 r, out float3 u) {
    float3 up = abs(f.y) > 0.999 ? float3(0.0, 0.0, -1.0) : float3(0.0, 1.0, 0.0);
    r = normalize(cross(up, f));
    u = cross(f, r);
}

float3 dve_impostor_frame_dir(float2 cell, float gridN) {
    return dve_hemi_oct_decode(cell / max(gridN - 1.0, 1.0));
}

float2 dve_pick_impostor_frame(float3 viewDir, float gridN, float xi) {
    float2 gp = dve_hemi_oct_encode(viewDir) * (gridN - 1.0);
    float2 base = min(floor(gp), float2(gridN - 2.0, gridN - 2.0));
    float2 fr = gp - base;
    float2 c0, c1, c2;
    float3 w;
    if (fr.x + fr.y < 1.0) {
        c0 = base; c1 = base + float2(1.0, 0.0); c2 = base + float2(0.0, 1.0);
        w = float3(1.0 - fr.x - fr.y, fr.x, fr.y);
    } else {
        c0 = base + float2(1.0, 1.0); c1 = base + float2(1.0, 0.0); c2 = base + float2(0.0, 1.0);
        w = float3(fr.x + fr.y - 1.0, 1.0 - fr.y, 1.0 - fr.x);
    }
    w = w * w;
    w = w * w;
    w /= max(w.x + w.y + w.z, 1e-20);
    return (xi < w.x) ? c0 : ((xi < w.x + w.y) ? c1 : c2);
}

float dve_impostor_visibility(float a, float3 b, float3 lightDir) {
    return saturate(a + dot(b, normalize(lightDir)));
}

#endif // DVE_OCTAHEDRAL_IMPOSTOR_HLSLI
