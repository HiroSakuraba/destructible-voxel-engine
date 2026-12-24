#ifndef DVE_MINERAL_PBR_HLSLI
#define DVE_MINERAL_PBR_HLSLI
// ============================================================================
// DVE-ProceduralGeology — Physically based building blocks for minerals (MIT)
// Shared by the film preset (crystal_specimen.hlsl) and the game preset (crystal_game.hlsl).
//
//   Rough reflection   GGX; visible normals sampled with spherical caps (Dupuy & Benyoub 2023);
//                      lost multiple-bounce energy put back as in Turquin (2019)
//   Rough diffuse      EON (Portsmouth, Kutz & Hill 2025), as used by OpenPBR
//   Metals             Schlick with a separate edge colour at 82 degrees (OpenPBR)
//   Dispersion         Cauchy curve from the Abbe number (OpenPBR)
//   Tarnish            Interference in one clear film over metal, summed over wavelengths
//   Colour response    Fit to the CIE 1931 curves (Wyman, Sloan & Shirley 2013)
// ============================================================================

static const float kPbrPi = 3.14159265F;

// ---- energy lost by one-bounce GGX --------------------------------------------
// 1 - E for a perfect mirror colour. Columns: sqrt(cos) 0..1, rows: roughness 0..1.
static const float kGgxLoss[64] = {
    0.0000F, 0.0000F, 0.0000F, 0.0000F, 0.0000F, 0.0000F, 0.0000F, 0.0000F,
    0.0040F, 0.1081F, 0.0356F, 0.0074F, 0.0024F, 0.0003F, 0.0001F, 0.0000F,
    0.0010F, 0.0492F, 0.1112F, 0.0810F, 0.0379F, 0.0175F, 0.0098F, 0.0113F,
    0.0007F, 0.0326F, 0.0970F, 0.1363F, 0.1256F, 0.0909F, 0.0613F, 0.0429F,
    0.0007F, 0.0363F, 0.0992F, 0.1605F, 0.1949F, 0.1954F, 0.1737F, 0.1453F,
    0.0011F, 0.0453F, 0.1242F, 0.2034F, 0.2678F, 0.3090F, 0.3258F, 0.3223F,
    0.0016F, 0.0610F, 0.1634F, 0.2671F, 0.3578F, 0.4310F, 0.4859F, 0.5243F,
    0.0022F, 0.0798F, 0.2109F, 0.3422F, 0.4577F, 0.5537F, 0.6312F, 0.6931F
};
float GgxLoss(float c, float rough) {
    float2 q = float2(sqrt(saturate(c)), saturate(rough)) * 7.0F; int2 i = min(int2(q), 6); float2 f = q - float2(i); int k = i.x + i.y * 8;
    return lerp(lerp(kGgxLoss[k], kGgxLoss[k + 1], f.x), lerp(kGgxLoss[k + 8], kGgxLoss[k + 9], f.x), f.y);
}
float3 GgxCompensation(float3 f0, float c, float rough) { float l = GgxLoss(c, rough); return 1.0F + f0 * (l / max(1.0F - l, 0.05F)); }

// ---- GGX ------------------------------------------------------------------------
// Roughness along and across the grain of the surface (OpenPBR mapping)
float2 GgxAlpha(float rough, float aniso) { float a = max(rough * rough, 1e-4F), t = 1.0F - abs(aniso), s = sqrt(2.0F / (1.0F + t * t)); float2 r = float2(a * s, a * s * t); return max(aniso >= 0.0F ? r : r.yx, 1e-4F); }
float GgxLambda(float3 v, float2 a) { float2 s = v.xy * a; return 0.5F * (sqrt(1.0F + dot(s, s) / max(v.z * v.z, 1e-9F)) - 1.0F); }
// Microscopic normal facing v (local space, z up), and what reflecting off it keeps: G2 / G1
float3 GgxSampleNormal(float3 v, float2 a, float2 u) {
    float3 s = normalize(float3(v.xy * a, v.z)); float p = 2.0F * kPbrPi * u.x, z = (1.0F - u.y) * (1.0F + s.z) - s.z, r = sqrt(saturate(1.0F - z * z));
    float3 h = float3(r * cos(p), r * sin(p), z) + s; return normalize(float3(h.xy * a, max(h.z, 1e-6F)));
}
float GgxKeep(float3 v, float3 l, float2 a) { float lv = GgxLambda(v, a); return (1.0F + lv) / (1.0F + lv + GgxLambda(l, a)); }

// ---- rough diffuse ----------------------------------------------------------------
static const float kEonA = 0.28779F, kEonB = 0.07249F; // 1/2 - 2/(3 pi), 2/3 - 28/(15 pi)
float EonAlbedo(float mu, float r) { float x = 1.0F - mu; return (1.0F + r * (x * (0.0571085289F + x * (0.4918818670F + x * (-0.3321814420F + x * 0.0714429953F))))) / (1.0F + kEonA * r); }
// Reflected light per unit of light, without the cosine. l and v point away from the surface.
float3 EonDiffuse(float3 rho, float r, float nl, float nv, float lv) {
    float s = lv - nl * nv, q = s > 0.0F ? s / max(max(nl, nv), 1e-4F) : s, af = 1.0F / (1.0F + kEonA * r), avg = af * (1.0F + kEonB * r);
    float3 one = rho * (af * (1.0F + r * q)), many = rho * rho * avg / (1.0F - rho * max(0.0F, 1.0F - avg));
    return (one + many * (max(1e-7F, 1.0F - EonAlbedo(nl, r)) * max(1e-7F, 1.0F - EonAlbedo(nv, r)) / max(1e-7F, 1.0F - avg))) / kPbrPi;
}

// ---- metals and tarnish --------------------------------------------------------------
float3 MetalFresnel(float3 f0, float3 edge, float c) {
    float m = 1.0F - saturate(c), m2 = m * m; float3 f = f0 + (1.0F - f0) * (m2 * m2 * m);
    float3 b = f0 + (1.0F - f0) * 0.46266F;                        // (6/7)^5
    return saturate(f - b * (1.0F - edge) * (c * m2 * m2 * m2 / 0.0566528F)); // 1/7 (6/7)^6
}
float3 CieRgb(float nm) { // linear sRGB response, scaled so that an even spectrum over 400..700 nm is white
    float4 a = float4(599.8F, 442.0F, 501.1F, 568.8F), w0 = float4(.0264F, .0624F, .0490F, .0213F), w1 = float4(.0323F, .0374F, .0382F, .0247F);
    float3 b = float3(530.9F, 437.0F, 459.0F), v0 = float3(.0613F, .0845F, .0385F), v1 = float3(.0322F, .0278F, .0725F);
    float4 p = (nm - a) * lerp(w1, w0, float4(nm < a)); float3 q = (nm - b) * lerp(v1, v0, float3(nm < b)); p = exp(-.5F * p * p); q = exp(-.5F * q * q);
    float x = 1.056F * p.x + .362F * p.y - .065F * p.z, y = .821F * p.w + .286F * q.x, z = 1.217F * q.y + .681F * q.z;
    return max(0.0F, float3(3.2404542F * x - 1.5371385F * y - .4985314F * z, -.969266F * x + 1.8760108F * y + .041556F * z, .0556434F * x - .2040259F * y + 1.0572252F * z)) * float3(1.70511F, 2.59965F, 2.75788F);
}
// Metal under a clear film `nm` thick: the two reflections add up or cancel, wavelength by wavelength
float3 FilmFresnel(float3 f0, float3 edge, float c, float nm, float ior, int steps) {
    float s2 = (1.0F - c * c) / (ior * ior), ct = sqrt(max(0.0F, 1.0F - s2)), r0 = (1.0F - ior) / (1.0F + ior); r0 *= r0;
    float top = r0 + (1.0F - r0) * pow(1.0F - saturate(c), 5.0F); float3 metal = MetalFresnel(f0, edge, ct), sum = 0, white = 1e-4F; float rt = sqrt(top);
    for (int i = 0; i < steps; ++i) {
        float l = 400.0F + 300.0F * (float(i) + .5F) / float(steps); float ph = 4.0F * kPbrPi * ior * nm * ct / l; // both reflections turn the wave over
        float3 rb = sqrt(metal); float3 k = 2.0F * rt * rb * cos(ph); float3 w = CieRgb(l); white += w; sum += w * (top + metal + k) / (1.0F + top * metal + k);
    }
    return saturate(sum / white);
}

// ---- dispersion and double refraction ----------------------------------------------------
float DispersedIor(float nd, float abbe, float nm) { if (abbe <= 0.0F) return nd; float b = (nd - 1.0F) / (abbe * 1.910389e-6F); return nd + b * (1.0F / (nm * nm) - 2.896253e-6F); } // F 486.1, d 587.6, C 656.3 nm
// Index of the extraordinary ray: dn = n_e - n_o, c = cosine between the ray and the crystal axis
float ExtraordinaryIor(float no, float dn, float c) { float ne = no + dn, c2 = c * c; return 1.0F / sqrt(c2 / (no * no) + (1.0F - c2) / (ne * ne)); }

// ---- scattering inside milky crystals -------------------------------------------------------
float3 SampleHenyeyGreenstein(float3 d, float g, float2 u) {
    float q = (1.0F - g * g) / (1.0F - g + 2.0F * g * u.x), c = abs(g) < 1e-3F ? 1.0F - 2.0F * u.x : (1.0F + g * g - q * q) / (2.0F * g), s = sqrt(saturate(1.0F - c * c)), p = 2.0F * kPbrPi * u.y;
    float3 t = normalize(abs(d.y) < .9F ? cross(float3(0, 1, 0), d) : cross(float3(1, 0, 0), d)), b = cross(d, t); return normalize(t * (s * cos(p)) + b * (s * sin(p)) + d * c);
}

// ---- cheap environment terms for the game preset ----------------------------------------------
// How much a rough surface of colour f0 reflects from all around (Karis 2014)
float3 ReflectedShare(float3 f0, float rough, float c) { float4 r = rough * float4(-1.0F, -.0275F, -.572F, .022F) + float4(1.0F, .0425F, 1.04F, -.04F); float a = min(r.x * r.x, exp2(-9.28F * c)) * r.x + r.y; return f0 * (-1.04F * a + r.z) + (1.04F * a + r.w); }
#endif
