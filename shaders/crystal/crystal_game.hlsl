// ============================================================================
// DVE-ProceduralGeology — Game preset, step 2: every frame (MIT)
//
// Ordinary triangles. Solid minerals are drawn first; clear crystals then follow the view ray
// through their own flat faces for a few reflections and look up the picture behind them, so no
// ray tracing hardware is needed. Same materials and formulas as the film preset, with area
// lights, surroundings and colour fringes in closed form.
//   VsMesh + PsSolid, VsMesh + PsDepth, VsMesh + PsClear, VsFull + PsBackdrop, VsFull + PsCopy
// ============================================================================
#define DVE_CRYSTAL_RELIEF
#include "common/mineral_crystal.hlsli"

[[vk::binding(8)]] StructuredBuffer<float4> baked;
[[vk::binding(9)]] Texture2D<float4> behind;     // solid minerals and backdrop, w = distance (0 = backdrop)
[[vk::binding(10)]] Texture2D<float4> mirrored;  // the scene as the table reflects it

struct Point {
    precise float4 clip : SV_Position;
    [[vk::location(0)]] float3 x : X;
    [[vk::location(1)]] float3 n : N;
    [[vk::location(2)]] float4 open : OPEN;
    [[vk::location(3)]] float4 around : AROUND;
    [[vk::location(4)]] float paint : PAINT;
    [[vk::location(5)]] nointerpolation uint crystal : CRYSTAL;
    [[vk::location(6)]] nointerpolation uint material : MATERIAL;
    [[vk::location(7)]] float3 own : OWN; // host rock colour, when the material asks for it
};

float3 Eye(Frame f) { float3 e = f.eye.xyz; if (f.quality.w) e.y = 2 * f.ambient.w - e.y; return e; }
float4 Project(Frame f, float3 x) {
    if (f.quality.w) x.y = 2 * f.ambient.w - x.y; float3 r = x - f.eye.xyz; float z = dot(r, f.forward.xyz);
    float2 p = float2(dot(r, f.right.xyz) * float(f.image.y) / float(f.image.x), -dot(r, f.up.xyz)) / f.eye.w; return float4(p, (z - .5F) * 1.0126582F, z); // near .5, far 40
}
Point VsMesh([[vk::location(0)]] float4 p : P, [[vk::location(1)]] float4 n : N, uint id : SV_VertexID) {
    Frame f = frames[0]; uint m = asuint(n.w); Point o; o.x = p.xyz; o.n = n.xyz; o.crystal = asuint(p.w); o.material = m & 255u; uint k = (m >> 8u) & 255u; o.paint = k == 255u ? -1.0F : float(k) / 254.0F; { uint q5 = m >> 17u; float3 s5 = float3(q5 >> 10, (q5 >> 5) & 31u, q5 & 31u) / 31.0F; o.own = s5 * (s5 * (s5 * .305306011F + .682171111F) + .012522878F); }
    uint q = (m & 0x10000u) ? f.baked.x + o.crystal : id; o.open = baked[q * 2]; o.around = baked[q * 2 + 1];
    if (m & 0x10000u) { o.open.xyz += o.n * .25F; o.open.w = saturate(o.open.w * 1.6F); } // a small grain is open on its outer side
    o.clip = Project(f, p.xyz); o.clip.xy += f.lens.xy * o.clip.w; return o;
}

// ---- light ------------------------------------------------------------------------
// Share of the surroundings seen in direction d: a cone around the open direction, as wide as the open share
float Open(float4 o, float3 d, bool sphere) { float c = sphere ? 1 - 2 * o.w : sqrt(saturate(1 - o.w)), l = length(o.xyz); if (l < 1e-3F) return o.w; return smoothstep(c - .45F, c + .25F, dot(o.xyz, d) / l + (sphere ? .15F : .25F) * o.w); }
// Light seen from a point: solid angle of the softbox, less its soft border
float Size(Light l) { float w = l.dirTanW.w, h = l.upTanH.w, k = 1 - l.colorSoft.w * .5F; return 4 * w * h * k * k / pow(1 + (w * w + h * h) * .33F, 1.5F); }
bool Within(uint i, float3 x) { Prim p = prims[i]; float3 r = x - p.center; for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; if (dot(q.xyz, r) > q.w - 2e-4F) return false; } return p.planeCount > 0 && !Chipped(p, r); }
float3 Room(Frame f) { float3 e = f.ambient.xyz; for (int i = 0; i < int(f.options.z); ++i) { Light l = f.lights[i]; e += l.colorSoft.xyz * (Size(l) / (4 * kPi)); } if (f.backLow.w > 0) e += f.backHigh.xyz * (f.backHigh.w * .4F); return e; }
float Edge(float x, float h, float s, float b) { float w = h * s * .5F + b; return smoothstep(-w, w, h * (1 - s * .5F) - abs(x)) * min(1.0F, h / max(b, 1e-3F)); }
// Softboxes and backdrop in direction d, blurred for a rough surface
float3 Surroundings(Frame f, float3 d, float rough) {
    float3 c = f.ambient.xyz * (.6F + .4F * d.y); float b = rough * rough * 1.5F + rough * .06F;
    if (f.backLow.w > 0) c += f.backHigh.xyz * (f.backHigh.w * smoothstep(-.15F, .5F, dot(d, f.forward.xyz)));
    if (f.backLow.w > 1.5F) c += f.backLow.xyz * (f.backHigh.w * smoothstep(0.0F, .4F, -d.y));
    for (int i = 0; i < int(f.options.z); ++i) { Light l = f.lights[i]; float z = dot(d, l.dirTanW.xyz); if (z <= .05F) continue; float3 rt = cross(l.upTanH.xyz, l.dirTanW.xyz); c += l.colorSoft.xyz * (Edge(dot(d, rt) / z, l.dirTanW.w, l.colorSoft.w, b) * Edge(dot(d, l.upTanH.xyz) / z, l.upTanH.w, l.colorSoft.w, b)); }
    return c;
}
float3 Diffuse(Frame f, float3 color, float soft, float3 n, float3 d, float4 open, float3 around, float3 room) {
    float3 L = 0; float nv = saturate(-dot(n, d));
    for (int i = 0; i < int(f.options.z); ++i) {
        Light l = f.lights[i]; float w = l.dirTanW.w, h = l.upTanH.w, wrap = min(.5F, .35F * sqrt(w * h)); float c = dot(n, l.dirTanW.xyz), cn = saturate((c + wrap) / (1 + wrap)); if (cn <= 0) continue;
        L += l.colorSoft.xyz * (Size(l) * cn * cn / max(cn, saturate(c) + .02F) * Open(open, l.dirTanW.xyz, false)) * EonDiffuse(color, soft, max(cn, .02F), nv, -dot(l.dirTanW.xyz, d));
    }
    return L + color * (f.ambient.xyz * open.w + around * room * (1 - open.w) * .55F + room * open.w * .06F);
}

// ---- solid minerals ------------------------------------------------------------------
float4 PsSolid(Point p) : SV_Target {
    Frame f = frames[0]; Material m = materials[p.material]; float3 x = p.x, eye = Eye(f), d = normalize(x - eye), g = normalize(p.n); if (dot(g, d) > 0) g = -g; float far = distance(x, eye); int kind = int(m.base.w + .5F); gPixel = far * f.eye.w * 2 / float(f.image.y);
    bool host = p.crystal == kNoPrim, vox = f.grid.w != 0; uint pid = host ? 17u : prims[p.crystal].id; float3 lp = host ? x : ToLocal(prims[p.crystal], x) + Unit(pid) * 9.0F, sm = g;
    if (vox && !host) { sm = FaceNormal(p.crystal, x); if (dot(sm, d) >= -.02F) sm = g; }
    if (!host && m.edge.w > 0 && (f.quality.x & 4)) sm = RoundEdges(p.crystal, x, sm, m.edge.w);
    float3 n = ReliefNormal(m, p.crystal, x, sm); if (dot(n, d) >= -.02F) n = sm;
    float3 color = m.vein.z > 0 ? p.own : SolidColor(m, p.material, p.crystal, x, lp, p.paint), room = Room(f); float rough = m.surface.x, stain = StainAmount(m, x); if (kind != 3) color = lerp(color, m.stain.xyz, stain); if (Dusty(m, lp)) { color = DustColor(m); kind = 0; }
    if (!host && prims[p.crystal].flawCount > prims[p.crystal].chipCount) { float3 s; color *= 1 - .75F * CrackLine(prims[p.crystal], x, g, s); }
    if (kind == 3) { if (!host && abs(dot(sm, prims[p.crystal].axis)) > .8F) kind = 2; else { color = m.stain.xyz * (.5F + .9F * Unit(Hash3(int3(floor(x * 90)), 3u))); rough = .55F; kind = 0; } }
    float3 facet; bool spark = SparkleFacet(m, lp, n, facet) && dot(facet, d) < -.05F; if (spark) { n = facet; rough = .12F; }
    float c = saturate(-dot(d, n)); float3 r = reflect(d, n), seen = lerp(p.around.xyz * room, Surroundings(f, r, rough), Open(p.open, r, false)), L;
    if (kind == 2) L = seen * (m.film.x > 0 ? FilmFresnel(color, m.edge.xyz, c, TarnishNm(m, x, p.crystal), m.film.y, int(f.quality.y)) : MetalFresnel(color, m.edge.xyz, c)) + color * room * .10F * p.open.w;
    else { float f0 = (m.zoneA.w - 1) / (m.zoneA.w + 1); f0 *= f0; float s = min(1.0F, ReflectedShare(f0, rough, c).x * m.surface.w * (spark ? 1 + m.extra.y : 1.0F)); L = Diffuse(f, color, m.extra.x, n, d, p.open, p.around.xyz, room) * (1 - s) + seen * s; }
    L += m.emit.xyz * (.55F + .45F * c);
    if (f.options.y > 0) L += m.glow.xyz * (f.options.y * (.45F + .55F * abs(dot(g, normalize(float3(.3F, .6F, .75F))))));
    return float4(L, far);
}

// ---- clear minerals ---------------------------------------------------------------------
// Absorption along a path, averaged over its colour zones
float3 PathAbsorption(Material m, uint i, float3 o, float3 v, float len) { Prim c = prims[i]; float along = dot(v, c.axis); float3 two = m.pleo.w > 0 ? 1 - (1 - along * along) * .5F * (1 - m.pleo.xyz) : 1.0F; if (int(m.zoneB.w + .5F) == 0) return m.zoneA.xyz * c.tone * two; float3 s = 0; for (int k = 0; k < 4; ++k) s += Absorption(m, c, o + v * (len * (float(k) + .5F) * .25F)); return s * .25F * two; }
float PathScattering(Material m, uint i, float3 o, float3 v, float len) { if (m.cloud.x <= 0) return 0; len = min(len, 1.5F / m.cloud.x); return .5F * (Scattering(m, prims[i], o + v * (len * .18F)) + Scattering(m, prims[i], o + v * (len * .78F))); }
// Light arriving along d at the point where the ray leaves a crystal: solid minerals from the picture, else lights and neighbours
float3 Outside(Frame f, float3 x, float3 d, float rough, float4 open, float3 around, float3 room, float eyeFar) {
    [unroll] for (int k = 0; k < 2; ++k) {
        float3 q = x + d * (k == 0 ? .10F : .38F); float4 c = Project(f, q); float2 s = c.xy / c.w * .5F + .5F; if (any(s <= 0) || any(s >= 1)) break;
        float4 b = behind.Load(int3(int2(s * float2(f.image.xy)), 0)); float to = distance(q, Eye(f)); if (b.w > eyeFar - .02F && b.w < to + .10F) return b.xyz;
    }
    return lerp(around * room * .8F, Surroundings(f, d, rough), Open(open, d, true));
}
void PsDepth(Point p) {} // depth of the clear crystals first, so only the nearest one is shaded
// Light that reaches y from direction b inside the crystal, after up to two inner reflections
float3 InnerLight(Frame f, Material m, uint cur, float ior, float3 y, float3 b, float4 open, float3 rest, float cloudy, float3 glow) {
    float3 L = 0, T = 1;
    for (int i = 0; i < 2; ++i) {
        float3 bn, w; y += b * 3e-5F; float len = ExitCrystal(cur, y, b, bn); float3 a = PathAbsorption(m, cur, y, b, len), gone = a + cloudy * .55F, left = exp(-gone * len); L += T * (1 - left) * glow * (cloudy * .55F) / max(gone, 1e-4F); T *= left; bool leaves = ClearRefract(b, -bn, ior, w); float R = leaves ? ClearDielectricFresnel(dot(b, bn), ior, 1) : 1.0F;
        if (leaves) L += T * (1 - R) * lerp(rest, Surroundings(f, w, .12F), Open(open, w, true)); T *= R; y += b * len; b = reflect(b, bn);
    }
    return lerp(L + T * rest, rest, .3F);
}
[earlydepthstencil] float4 PsClear(Point p) : SV_Target {
    Frame f = frames[0]; Material m = materials[p.material]; float3 x = p.x, eye = Eye(f), d = normalize(x - eye), g = normalize(p.n); if (dot(g, d) > 0) discard; float far = distance(x, eye); gPixel = far * f.eye.w * 2 / float(f.image.y); bool host = p.crystal == kNoPrim, vox = f.grid.w != 0;
    if (host) return float4(m.base.xyz * Room(f), far);
    Prim c = prims[p.crystal]; float3 lp = ToLocal(c, x) + Unit(c.id) * 9.0F, sm = g; float4 open = baked[(f.baked.x + p.crystal) * 2]; float3 around = baked[(f.baked.x + p.crystal) * 2 + 1].xyz, room = Room(f);
    if (vox) { sm = FaceNormal(p.crystal, x); if (dot(sm, d) >= -.02F) sm = g; }
    if (m.edge.w > 0 && (f.quality.x & 4)) sm = RoundEdges(p.crystal, x, sm, m.edge.w);
    float3 n = ReliefNormal(m, p.crystal, x, sm); if (dot(n, d) >= -.02F) n = sm; float rough = m.surface.x, ior = m.zoneA.w;
    float stain = StainAmount(m, x); if (Dusty(m, lp)) { stain = max(stain, .75F * saturate(.0022F * float(f.image.y) / (far * f.eye.w))); m.stain.xyz = DustColor(m); } // specks fade when smaller than a pixel
    float nv = saturate(-dot(d, n)), F = ClearDielectricFresnel(nv, 1, ior); float3 r = reflect(d, n), L = lerp(p.around.xyz * room, Surroundings(f, r, rough), Open(p.open, r, false)) * F, T = 1 - F;
    if (stain > .02F) { L += Diffuse(f, m.stain.xyz, 1, n, d, p.open, around, room) * (T * stain); T *= 1 - stain; }
    float3 o = x - g * 2e-5F, v; if (!ClearRefract(d, n, 1 / ior, v)) return float4(L, far);
    if (dot(v, g) >= 0) v = -g; float3 en0; float first = ExitCrystal(p.crystal, o, v, en0); float3 body = PathAbsorption(m, p.crystal, o, v, first); float cloudy = PathScattering(m, p.crystal, o, v, first);
    if (asuint(c.pad) > 0) { uint big = asuint(c.pad) - 1; float3 far0 = o + v * first; if (Within(big, far0)) { Prim b = prims[big]; float run = ExitCrystal(big, far0, v, en0); body = PathAbsorption(m, big, far0, v, run); cloudy = PathScattering(m, big, far0, v, run); c.halfW = b.halfW; } }
    float3 mean = exp(-body * (c.halfW * .45F)), thin = 0, thick = 0; float dense = 0;
    float3 lit = 0; { for (int i = 0; i < int(f.options.z); ++i) { Light l = f.lights[i]; lit += l.colorSoft.xyz * (Size(l) / (4 * kPi) * (1.0F + .6F * dot(n, l.dirTanW.xyz)) * lerp(.10F, 1.0F, Open(open, l.dirTanW.xyz, true))); } lit += around * room * (1 - open.w) * .5F + f.ambient.xyz; thin = lit * mean; }
    if (cloudy > 0) { // dense clouds act like a surface; colour of a deep medium after van de Hulst
        float turned = cloudy * .5F * (1 - max(0.0F, m.optic.w)); float3 s = sqrt(body / (body + turned + 1e-4F)), deep = (1 - s) * (1 - .139F * s) / (1 + 1.17F * s); thick = Diffuse(f, deep, 1, n, d, p.open, around, room); dense = 1 - exp(-cloudy * c.halfW * .35F); }
    uint cur = p.crystal; float blur = sqrt(rough * rough + m.surface.y * m.surface.y * 1.2F); // fine lines on the faces spread what leaves them
    int bounces = int(f.quality.z); m.veils.x = min(m.veils.x, 4.0F);
    [loop] for (int k = 0; k < bounces + 1; ++k) {
        float3 en, vn;
        if (k < 3 && prims[cur].flawCount > prims[cur].chipCount) { // cracks and things trapped inside, one after the other
            bool stopped = false;
            [loop] for (int j = 0; j < 7; ++j) {
                float t; float3 fn; Flaw w; float len = ExitCrystal(cur, o, v, en); if (!FlawHit(prims[cur], o, v, len, t, fn, w)) break;
                T *= exp(-(PathAbsorption(m, cur, o, v, t) + cloudy * .55F) * t); float3 y = o + v * t; if (dot(fn, v) > 0) fn = -fn; float cn = saturate(-dot(fn, v)); float3 b = reflect(v, fn);
                if (w.kind == kNeedle || w.kind == kSpeck) { L += T * (GuestColor(m, w) * lit * (.75F + .75F * cn) + (w.kind == kNeedle ? .22F * Surroundings(f, b, .3F) * Open(open, b, true) : 0)); stopped = true; break; }
                float R = w.kind == kCrack ? .06F + .94F * ClearDielectricFresnel(cn, ior, 1) : ClearDielectricFresnel(cn, ior, 1); float3 tint = w.kind == kCrack ? lerp(1.0F, Rainbow(1.7F * cn + 1.5F * Noise((y - prims[cur].center) / w.r * 1.6F, w.seed)) * 1.35F, .45F) : 1.0F;
                L += T * R * tint * InnerLight(f, m, cur, ior, y, b, open, lerp(thin, thick, dense), cloudy, lerp(thin, thick, dense)); T *= 1 - R;
                if (w.kind == kBubble) ThroughBubble(ior, w.r, fn, y, v); o = y + v * 5e-5F; if (max(T.x, max(T.y, T.z)) < .02F) break;
            }
            if (stopped) { T = 0; break; }
        }
        float len = ExitCrystal(cur, o, v, en), at = len, t; bool veil = k == 0 && (f.quality.x & 8) && m.veils.x > 0 && VeilHit(m, c, o, v, len, t, vn); if (veil) at = t;
        float3 a = cur == p.crystal && k == 0 ? body : PathAbsorption(m, cur, o, v, len), gone = a + cloudy * .55F; if (cloudy > 0) L += T * (1 - exp(-gone * at)) * lerp(thin * cloudy * .55F / gone, thick, dense); T *= exp(-gone * at);
        if (k < 2 && m.needles.x > 0) T *= NeedleShade(m, prims[cur], o, v, at);
        if (veil) { // a fracture sends part of the light back
            if (dot(vn, v) > 0) vn = -vn; float R = saturate(m.veils.y * (.25F + 1.6F * ClearDielectricFresnel(saturate(-dot(v, vn)), ior, 1))); float3 tint = m.needles.w > 0 ? lerp(1.0F, Rainbow(2.0F * saturate(-dot(v, vn)) + 1.2F * Noise((o + v * at) * 6, 3u)) * 1.4F, m.needles.w) : 1.0F;
            float3 b = reflect(v, vn), bn; float back = ExitCrystal(cur, o + v * at, b, bn); L += T * R * tint * exp(-a * back) * lerp(around * room, Surroundings(f, b, .35F), Open(open, b, true)); T *= 1 - R; T *= exp(-a * (len - at));
        }
        float3 e = o + v * len; uint host_ = asuint(prims[cur].pad); // this crystal grows out of a larger one of the same mineral: no border between them
        if (host_ > 0 && Within(host_ - 1, e)) { cur = host_ - 1; c = prims[cur]; o = e; continue; }
        float3 q = k < 2 && !vox ? -ReliefNormal(m, cur, e, en) : -en; if (dot(q, v) >= -.02F) q = -en;
        float3 w; bool leaves = ClearRefract(v, q, ior, w); float R = leaves ? ClearDielectricFresnel(-dot(v, q), ior, 1) : 1.0F;
        if (leaves) {
            float3 s;
            if (m.optic.y > 0 && (f.quality.x & 1)) { // red, green and blue leave in slightly different directions
                float3 wr = w, wb = w; ClearRefract(v, q, DispersedIor(ior, m.optic.y, 610.0F), wr); ClearRefract(v, q, DispersedIor(ior, m.optic.y, 460.0F), wb); s = Outside(f, e, w, blur, open, around, room, far); float3 mid = Surroundings(f, w, blur); float seen = Open(open, w, true); s.x = max(0, s.x + seen * clamp(Surroundings(f, normalize(wr), blur).x - mid.x, -s.x, .6F * mid.y + .15F)); s.z = max(0, s.z + seen * clamp(Surroundings(f, normalize(wb), blur).z - mid.z, -s.z, .6F * mid.y + .15F));
            } else s = Outside(f, e, w, blur, open, around, room, far);
            L += T * (1 - R) * s;
        }
        T *= R; if (max(T.x, max(T.y, T.z)) < .02F) break; v = reflect(v, q); if (dot(v, en) >= 0) v = reflect(v, en); o = e - en * 2e-5F;
    }
    L += T * lerp(thin, thick, dense) * .5F;
    L += m.emit.xyz * (.55F + .45F * nv); if (f.options.y > 0) L += m.glow.xyz * (f.options.y * .8F);
    return float4(L, far);
}

// ---- backdrop and table --------------------------------------------------------------------
struct Full { float4 clip : SV_Position; };
Full VsFull(uint id : SV_VertexID) { Full o; o.clip = float4(id == 1 ? 3.0F : -1.0F, id == 2 ? 3.0F : -1.0F, 1.0F, 1.0F); return o; }
float4 PsCopy(Full p) : SV_Target { return behind.Load(int3(int2(p.clip.xy), 0)); }
float4 PsBackdrop(Full p) : SV_Target {
    Frame f = frames[0]; if (f.quality.w) return 0;
    float2 q = p.clip.xy / float2(f.image.xy) * 2 - 1; float3 d = normalize(f.forward.xyz + f.right.xyz * (q.x * f.eye.w * float(f.image.x) / float(f.image.y)) - f.up.xyz * (q.y * f.eye.w)), c = 0;
    if (f.backLow.w > .5F) c = lerp(f.backLow.xyz, f.backHigh.xyz, smoothstep(0.0F, 1.0F, .5F - .5F * q.y));
    if (d.y > -1e-4F) return float4(c, 0); float t = (f.ambient.w - f.eye.y) / d.y; if (t <= 0) return float4(c, 0); float3 x = f.eye.xyz + d * t;
    if (f.backLow.w > 1.5F) { // soft shadow from the baked table grid
        float side = f.floorMap.w; float2 g = (x.xz - f.floorMap.xy) / f.floorMap.z; if (all(g > 0) && all(g < side - 1.001F)) {
            uint2 i = uint2(g); float2 w = g - float2(i); uint k = f.baked.y + i.x + i.y * uint(side); float a = lerp(lerp(baked[k * 2].w, baked[k * 2 + 2].w, w.x), lerp(baked[(k + uint(side)) * 2].w, baked[(k + uint(side)) * 2 + 2].w, w.x), w.y);
            float2 r = saturate(min(g, side - 1 - g) / 12.0F); c *= lerp(1.0F, lerp(.05F, 1.0F, saturate(a * a)), r.x * r.y); }
    }
    if (f.options.x > 0) {
        uint w, h; mirrored.GetDimensions(w, h); float2 s = p.clip.xy / float2(f.image.xy) * float2(w, h); float3 sum = 0; float spread = f.options.w * 260.0F * saturate(q.y * .5F + .4F) * float(h) / 540.0F + .7F;
        for (int k = 0; k < 16; ++k) { float a = 2.3999632F * float(k), e = sqrt((float(k) + .5F) / 16.0F) * spread; sum += mirrored.Load(int3(clamp(int2(s + float2(cos(a), sin(a)) * e), 0, int2(w, h) - 1), 0)).xyz; }
        c += sum / 16.0F * f.options.x * lerp(1.0F, 1.6F, pow(1 - abs(d.y), 3));
    }
    return float4(c, 0);
}
