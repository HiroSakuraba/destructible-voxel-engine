#ifndef DVE_SURFACE_LAYERS_HLSLI
#define DVE_SURFACE_LAYERS_HLSLI
#include "compiler.hlsli"
// Thin films, sheen and clear coat under direct light: src/render/surface_shading.cpp, function for function.
#include "pbr_lighting.hlsli"
#include "dielectric_optics.hlsli"

struct SurfaceLayers {
    float clearCoat, clearCoatRoughness;
    float iridescence, iridescenceIor, iridescenceThicknessNm, baseIor;
    float3 sheenColor;
    float sheenRoughness;
    bool stack;
};
SurfaceLayers NoSurfaceLayers() {
    SurfaceLayers l; l.stack = false;
    l.clearCoat = 0.0F; l.clearCoatRoughness = 0.1F; l.iridescence = 0.0F; l.iridescenceIor = 1.3F; l.iridescenceThicknessNm = 100.0F; l.baseIor = 1.5F;
    l.sheenColor = 0.0F.xxx; l.sheenRoughness = 0.0F;
    return l;
}

static const float3 kThinFilmCie[16] = {
    float3(0.02986F, 0.00310F, 0.13609F), float3(0.20715F, 0.02304F, 0.99584F), float3(0.36717F, 0.06469F, 1.89550F), float3(0.28549F, 0.13661F, 1.67236F),
    float3(0.08233F, 0.26856F, 0.76653F), float3(0.01723F, 0.48621F, 0.21889F), float3(0.14400F, 0.77341F, 0.05886F), float3(0.40957F, 0.95850F, 0.01280F),
    float3(0.74201F, 0.97967F, 0.00060F), float3(1.03325F, 0.84591F, 0.0F), float3(1.08385F, 0.62242F, 0.0F), float3(0.79203F, 0.36749F, 0.0F),
    float3(0.38751F, 0.16135F, 0.0F), float3(0.13401F, 0.05298F, 0.0F), float3(0.03531F, 0.01375F, 0.0F), float3(0.00817F, 0.00317F, 0.0F)};

DVE_NOINLINE float3 ThinFilmFresnel(float cosTheta, float thicknessNm, float filmIor, float baseIor, float outsideIor) {
    const float kh = saturate(cosTheta), thickness = max(thicknessNm, 0.0F);
    if (thickness == 0.0F || filmIor == outsideIor || filmIor == baseIor) return ClearDielectricFresnel(kh, outsideIor, baseIor).xxx;
    if (kh <= 1.0e-6F) return 1.0F.xxx;
    const float eta = outsideIor / filmIor, sin2 = eta * eta * max(0.0F, 1.0F - kh * kh);
    if (sin2 > 1.0F) return 1.0F.xxx;
    const float cos1 = sqrt(max(0.0F, 1.0F - sin2));
    float a = (outsideIor * kh - filmIor * cos1) / (outsideIor * kh + filmIor * cos1), b = (filmIor * kh - outsideIor * cos1) / (filmIor * kh + outsideIor * cos1);
    const float2 r01 = float2(a * a, b * b);
    // The film against the material under it, with each polarisation's change of phase
    const float nb2 = baseIor * baseIor, na = filmIor, na2 = na * na;
    const float halfU = 0.5F * (nb2 - na2 * sin2), halfV = abs(halfU);
    const float ub = sqrt(max(0.0F, halfU + halfV)), vb2 = halfV - halfU, vb = sqrt(max(0.0F, vb2)), t5 = na * cos1;
    const float ds = (t5 + ub) * (t5 + ub) + vb2;
    const float t1 = nb2 * cos1, t2 = na * ub, t4 = na * vb, dp = (t1 + t2) * (t1 + t2) + t4 * t4;
    const float2 r12 = float2(ds > 0.0F ? ((t5 - ub) * (t5 - ub) + vb2) / ds : 0.0F, dp > 0.0F ? ((t1 - t2) * (t1 - t2) + t4 * t4) / dp : 0.0F);
    const float2 ps = float2(2.0F * t5 * vb, (ub * ub + vb2) - t5 * t5), pp = float2(-2.0F * t5 * nb2 * vb, nb2 * nb2 * cos1 * cos1 - na2 * (ub * ub + vb2));
    const float2 phaseS = dot(ps, ps) > 0.0F ? normalize(ps) : float2(0.0F, 1.0F), phaseP = dot(pp, pp) > 0.0F ? normalize(pp) : float2(0.0F, 1.0F);
    const float2 both = sqrt(max(0.0F.xx, r01 * r12));
    float3 xyz = 0.0F.xxx;
    [loop] for (uint i = 0u; i < 16u; ++i) {
        const float phi = 4.0F * kPi * filmIor * thickness * cos1 / (409.375F + 18.75F * float(i));
        const float2 term = 2.0F * both * (cos(phi) * float2(phaseS.y, phaseP.y) - sin(phi) * float2(phaseS.x, phaseP.x));
        const float2 r = (r01 + r12 + term) / (1.0F + r01 * r12 + term);
        xyz += kThinFilmCie[i] * 0.5F * (r.x + r.y);
    }
    xyz /= 16.0F;
    return saturate(float3(dot(xyz, float3(3.2406F, -1.5372F, -0.4986F)) / 0.433509F, dot(xyz, float3(-0.9689F, 1.8758F, 0.0415F)) / 0.341582F,
                           dot(xyz, float3(0.0557F, -0.204F, 1.057F)) / 0.32695F));
}

float3 StackReflection(float cosine);
float3 FilmTint(SurfaceLayers l, float cosine, float baseIor) {
    if (l.stack) return 1.0F.xxx; // Already included in the base lobe.
    return l.iridescence > 0.0F ? lerp(1.0F.xxx, ThinFilmFresnel(cosine, l.iridescenceThicknessNm, l.iridescenceIor, baseIor, 1.0F), saturate(l.iridescence)) : 1.0F.xxx;
}

// brdf in rgb, density of the half-vector sampler in a
float4 EvaluateSheen(float3 N, float3 V, float3 L, float3 color, float roughness) {
    const float NdotV = dot(N, V), NdotL = dot(N, L);
    if (!any(color > 0.0F) || NdotV <= 0.0F || NdotL <= 0.0F) return 0.0F.xxxx;
    const float3 H = normalize(V + L);
    const float NdotH = dot(N, H), VdotH = dot(V, H);
    if (NdotH <= 0.0F || VdotH <= 0.0F) return 0.0F.xxxx;
    const float inverse = 1.0F / max(saturate(roughness) * saturate(roughness), 1.0e-4F);
    const float D = (inverse + 2.0F) * pow(sqrt(max(0.0F, 1.0F - NdotH * NdotH)), inverse) / (2.0F * kPi);
    const float2 cavity = min(1.0F.xx, 2.0F * NdotH * float2(NdotV, NdotL) / max(VdotH, 1.0e-6F));
    return float4(color * (D * min(cavity.x, cavity.y) / (4.0F * NdotV * NdotL)), D * NdotH / (4.0F * VdotH));
}

struct DirectLobes { float3 diffuse, specular; };

// Reflected light of one lamp or the sun, coat, film and sheen included; the cosine is in it.
DVE_NOINLINE DirectLobes ShadeLayeredDirect(float3 N, float3 V, float3 L, float3 radiance, float3 baseColor, float metallic, float roughness, float specular, SurfaceLayers l) {
    DirectLobes o;
    o.diffuse = o.specular = 0.0F.xxx;
    const float NdotL = saturate(dot(N, L));
    if (NdotL <= 0.0F) return o;
    const float3 H = normalize(V + L);
    const float NdotV = saturate(dot(N, V)) + 1.0e-4F, NdotH = saturate(dot(N, H)), VdotH = saturate(dot(V, H));
    float3 F = FresnelSchlick(VdotH, lerp((0.08F * specular).xxx, baseColor, metallic));
    [branch] if (l.stack) F = StackReflection(VdotH);
    o.diffuse = baseColor * ((1.0F - metallic) / kPi) * (1.0F.xxx - F) * radiance * NdotL;
    o.specular = F * FilmTint(l, VdotH, l.baseIor) * (DistributionGGX(NdotH, roughness) * VisibilitySmithGGXCorrelated(NdotV, NdotL, roughness)) * radiance * NdotL;
    const float coat = saturate(l.clearCoat);
    if (coat > 0.0F) {
        const float rough = clamp(l.clearCoatRoughness, 0.02F, 1.0F);
        const float3 Fc = FresnelSchlick(VdotH, 0.04F.xxx) * FilmTint(l, VdotH, 1.5F);
        const float3 through = (1.0F.xxx - coat * Fc) * (1.0F.xxx - coat * Fc);
        o.diffuse *= through;
        o.specular = o.specular * through + Fc * (DistributionGGX(NdotH, rough) * VisibilitySmithGGXCorrelated(NdotV, NdotL, rough) * NdotL * coat) * radiance;
    }
    if (any(l.sheenColor > 0.0F)) o.specular += EvaluateSheen(N, V, L, l.sheenColor, l.sheenRoughness).rgb * radiance * NdotL;
    return o;
}
#endif
