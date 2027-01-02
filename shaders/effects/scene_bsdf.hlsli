#ifndef DVE_EFFECTS_SCENE_BSDF_HLSLI
#define DVE_EFFECTS_SCENE_BSDF_HLSLI
#include "../common/compiler.hlsli"
#include "../common/glass_frame.hlsli"
// How surfaces scatter light, for sampling and for weighing samples: src/render/material_bsdf.cpp, function for function.

float Luminance3(float3 c) { return dot(c, float3(0.2126F, 0.7152F, 0.0722F)); }
float3 AnyUnit(float3 v) { const float d = dot(v, v); return d > 1.0e-24F ? v / sqrt(d) : float3(0, 1, 0); }
void BasisAround(float3 n, out float3 t, out float3 b) { t = normalize(cross(abs(n.y) < 0.9F ? float3(0, 1, 0) : float3(1, 0, 0), n)); b = cross(n, t); }
float RoughSquared(float r) { return max(1.0e-4F, r * r); }
bool Polished(SurfacePoint m) { return m.roughness <= 0.001F; }

float SmithG1(float c, float a) { c = abs(c); return c <= 0.0F ? 0.0F : 2.0F / (1.0F + sqrt(1.0F + a * a * (1.0F - c * c) / (c * c))); }
float SmithG2(float v, float l, float a) { const float x = SmithG1(v, a), y = SmithG1(l, a); return x > 0.0F && y > 0.0F ? 1.0F / (1.0F / x + 1.0F / y - 1.0F) : 0.0F; }
float FacetShare(float nh, float a) { if (nh <= 0.0F) return 0.0F; const float q = nh * nh * (a * a - 1.0F) + 1.0F; return a * a / (kPi * q * q); }
float HalfDensity(float3 n, float3 v, float3 h, float a) { const float nv = dot(n, v); return nv > 0.0F ? FacetShare(dot(n, h), a) * SmithG1(nv, a) * abs(dot(v, h)) / nv : 0.0F; }

float3 VisibleNormal(float3 n, float3 view, float a, float2 shape, float u1, float u2) {
    const GlassFrame f = MakeGlassFrame(n, a, shape);
    const float3 t = f.t, b = f.b;
    const float3 v = float3(dot(view, t), dot(view, b), dot(view, n));
    const float3 vh = normalize(float3(f.alpha * v.xy, max(v.z, 1.0e-7F)));
    const float len = dot(vh.xy, vh.xy);
    const float3 t1 = len > 0.0F ? float3(-vh.y, vh.x, 0.0F) / sqrt(len) : float3(1, 0, 0), t2 = cross(vh, t1);
    const float radius = sqrt(min(u1, 0.99999994F)), phi = 2.0F * kPi * u2, x = radius * cos(phi), s = 0.5F * (1.0F + vh.z);
    const float y = (1.0F - s) * sqrt(max(0.0F, 1.0F - x * x)) + s * radius * sin(phi);
    const float3 h = t1 * x + t2 * y + vh * sqrt(max(0.0F, 1.0F - x * x - y * y));
    const float3 m = normalize(float3(f.alpha * h.xy, max(0.0F, h.z)));
    return normalize(t * m.x + b * m.y + n * m.z);
}

float4 LobeShares(SurfacePoint m) {   // diffuse, specular, coat, sheen
    float d = max(0.0F, Luminance3(m.baseColor) * (1.0F - m.metallic));
#ifdef DVE_TRANSPORT
    if (Enabled(8192)) d=0; // keep direct diffuse lighting, sample only reflective paths
#endif
    float s = max(0.0F, Luminance3(lerp((0.08F * m.specular).xxx, m.baseColor, m.metallic)));
    const float c = 0.04F * saturate(m.layers.clearCoat), sheen = 0.5F * max(m.layers.sheenColor.r, max(m.layers.sheenColor.g, m.layers.sheenColor.b));
    if (s > 0.0F && d > 0.0F) s = max(s, 0.1F * d);
    const float total = d + s + c + sheen;
    return total > 0.0F ? float4(d, s, c, sheen) / total : float4(1, 0, 0, 0);
}

float3 InterfaceReflectance(SurfacePoint m, float cosine, float ni, float nt) {
    const float plain = ClearDielectricFresnel(cosine, ni, nt);
    if (m.layers.iridescence <= 0.0F || plain >= 1.0F) return plain.xxx;
    if (m.layers.stack) {
        // Map an internal incidence to the reciprocal external angle.
        const float sin2 = (ni/nt)*(ni/nt)*max(0.0F,1.0F-cosine*cosine);
        return StackReflection(ni>nt ? sqrt(saturate(1.0F-sin2)) : cosine);
    }
    return lerp(plain.xxx, ThinFilmFresnel(cosine, m.layers.iridescenceThicknessNm, m.layers.iridescenceIor, nt, ni), saturate(m.layers.iridescence));
}

struct Scattered { float3 diffuse, specular; float density; };   // the incident cosine is in the values

DVE_NOINLINE Scattered EvaluateSurface(SurfacePoint m, float3 n, float3 v, float3 l, float ni, float nt) {
    Scattered o;
    o.diffuse = o.specular = 0.0F.xxx; o.density = 0.0F;
    const float nv = dot(n, v), nl = dot(n, l), t = saturate(m.transmission);
    if (nv <= 0.0F) return o;
    if (t < 1.0F && !(Polished(m) && m.metallic >= 1.0F) && nl > 0.0F) {
        const DirectLobes lit = ShadeLayeredDirect(n, v, l, 1.0F.xxx, m.baseColor, m.metallic, m.roughness, m.specular, m.layers);
        o.diffuse = lit.diffuse * (1.0F - t); o.specular = lit.specular * (1.0F - t);
        const float4 q = LobeShares(m);
        const float3 h = AnyUnit(v + l);
        const float vh = abs(dot(v, h));
        if (vh > 0.0F) {
            float density = q.x * nl / kPi + q.y * HalfDensity(n, v, h, RoughSquared(max(m.roughness, 0.02F))) / (4.0F * vh) +
                            q.z * HalfDensity(n, v, h, RoughSquared(max(m.layers.clearCoatRoughness, 0.02F))) / (4.0F * vh);
            if (q.w > 0.0F) density += q.w * EvaluateSheen(n, v, l, m.layers.sheenColor, m.layers.sheenRoughness).a;
            o.density = (1.0F - t) * density;
        }
    }
    if (t > 0.0F && !Polished(m) && ni != nt && nl != 0.0F) {
        const bool back = nl > 0.0F;
        const float eta = nt / ni;
        float3 h = AnyUnit(back ? v + l : v + l * eta);
        if (dot(n, h) < 0.0F) h = -h;
        const float vh = dot(v, h), lh = dot(l, h);
        if (vh > 0.0F && (back ? lh > 0.0F : lh < 0.0F)) {
            const float a = RoughSquared(m.roughness);
            float D, G, ph;
            if (m.transmissionShape.x > 0 || a < .001F) {
                const GlassFrame f = MakeGlassFrame(n, a, m.transmissionShape);
                D = GlassD(f, h, dot(n, h));
                const float gv = GlassG1(f, v, nv), gl = GlassG1(f, l, nl);
                G = gv > 0 && gl > 0 ? 1 / (1 / gv + 1 / gl - 1) : 0;
                ph = D * gv * vh / nv;
            } else {
                D = FacetShare(dot(n, h), a);
                G = SmithG2(nv, nl, a);
                ph = HalfDensity(n, v, h, a);
            }
            const float3 F = InterfaceReflectance(m, vh, ni, nt);
            const float share = back ? Luminance3(F) : 1.0F - Luminance3(F), den = vh + eta * lh;
            if (share > 0.0F && (back || abs(den) >= 1.0e-12F)) {
                o.specular += t * (back ? F : 1.0F - F) * (back ? D * G / (4.0F * nv) : D * G * abs(vh * lh) / (nv * den * den));
                o.density += t * (back ? ph * share / (4.0F * vh) : ph * share * abs(lh) * eta * eta / (den * den));
            }
        }
    }
    return o;
}

struct Bounce { bool valid, transmitted, delta; float3 direction, weight, diffuseShare; float density; };

DVE_NOINLINE Bounce SampleSurface(SurfacePoint m, float3 n, float3 v, float ni, float nt, float choose, float u1, float u2, float uc) {
    Bounce o;
    o.valid = o.transmitted = o.delta = false; o.direction = n; o.weight = o.diffuseShare = 0.0F.xxx; o.density = 0.0F;
    if (dot(n, v) <= 0.0F) return o;
    const float t = saturate(m.transmission);
    if (choose < t) {
        const bool delta = Polished(m) || ni == nt;
        const float3 h = delta ? n : VisibleNormal(n, v, RoughSquared(m.roughness), m.transmissionShape, u1, u2);
        const float3 F = InterfaceReflectance(m, dot(v, h), ni, nt);
        const float share = Luminance3(F);
        float3 refracted;
        const bool through = ClearRefract(-v, h, ni / nt, refracted);
        const bool back = !through || uc < share;
        o.direction = back ? reflect(-v, h) : refracted;
        o.transmitted = !back;
        const float side = dot(n, o.direction);
        if (back ? side <= 0.0F : side >= 0.0F) return o;
        if (delta) {
            const float chance = back ? share : 1.0F - share;
            o.delta = o.valid = true;
            o.density = t * chance;
            o.weight = chance > 0.0F ? (back ? F : 1.0F - F) * ((back ? 1.0F : ni * ni / (nt * nt)) / chance) : 0.0F.xxx;
            return o;
        }
    } else if (Polished(m) && m.metallic >= 1.0F) {
        o.direction = reflect(-v, n);
        o.weight = m.layers.stack ? StackReflection(dot(n, v)) : FresnelSchlick(dot(n, v), lerp((0.08F * m.specular).xxx, m.baseColor, m.metallic)) * FilmTint(m.layers, dot(n, v), m.layers.baseIor);
        o.density = 1.0F - t; o.delta = o.valid = true;
        return o;
    } else {
        const float4 q = LobeShares(m);
        const float r = t < 1.0F ? (choose - t) / (1.0F - t) : 0.0F;
        if (r < q.x) {
            float3 x, y;
            BasisAround(n, x, y);
            const float radius = sqrt(min(u1, 0.99999994F)), phi = 2.0F * kPi * u2;
            o.direction = normalize(x * (radius * cos(phi)) + y * (radius * sin(phi)) + n * sqrt(max(0.0F, 1.0F - u1)));
        } else {
            float3 h;
            if (q.w <= 0.0F || r < q.x + q.y + q.z) h = VisibleNormal(n, v, RoughSquared(max(r < q.x + q.y ? m.roughness : m.layers.clearCoatRoughness, 0.02F)), float2(0, 0), u1, u2);
            else {
                float3 x, y;
                BasisAround(n, x, y);
                const float rough = saturate(m.layers.sheenRoughness), phi = 2.0F * kPi * u1;
                const float sine = pow(1.0F - min(u2, 0.99999994F), 1.0F / (1.0F / max(rough * rough, 1.0e-4F) + 2.0F));
                h = x * (cos(phi) * sine) + y * (sin(phi) * sine) + n * sqrt(max(0.0F, 1.0F - sine * sine));
            }
            o.direction = reflect(-v, h);
            if (dot(n, o.direction) <= 0.0F) return o;
        }
    }
    const Scattered e = EvaluateSurface(m, n, v, o.direction, ni, nt);
    if (!(e.density > 0.0F)) return o;
    float3 total = e.diffuse + e.specular;
#ifdef DVE_TRANSPORT
    if (Enabled(8192)) total=e.specular;
#endif
    o.weight = total / e.density; o.density = e.density;
    o.diffuseShare = float3(total.x > 0.0F ? e.diffuse.x / total.x : 0.0F, total.y > 0.0F ? e.diffuse.y / total.y : 0.0F, total.z > 0.0F ? e.diffuse.z / total.z : 0.0F);
    o.valid = all(o.weight < 1.0e30F);
    return o;
}
#endif
