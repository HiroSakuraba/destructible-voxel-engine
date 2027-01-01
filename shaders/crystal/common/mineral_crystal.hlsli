#ifndef DVE_MINERAL_CRYSTAL_HLSLI
#define DVE_MINERAL_CRYSTAL_HLSLI
// ============================================================================
// DVE-ProceduralGeology — Mineral specimen data and surface detail (MIT)
// Shared by crystal_specimen.hlsl (film), crystal_game.hlsl (game) and crystal_bake.hlsl.
// Filled from dve::geo::pack_specimen() and pack_specimen_frame().
// ============================================================================
#include "dielectric_optics.hlsli"
#include "mineral_pbr.hlsli"

struct Node { float3 lo; uint first; float3 hi; uint count; };       // count 0: children first, first + 1
struct Prim {                                                       // planeCount 0: sphere of radius halfW
    float3 center; float halfW;
    float3 u;      float halfL;
    float3 axis;   uint planeStart;
    float3 v;      uint planeCount;
    uint material; uint id; float tone; float pad;
    uint flawStart; uint chipCount; uint flawCount; float dome;     // dome 1: one more entry after the faces holds the half axes of a smooth dome; flaws: two entries of `planes` each, chips first
};
struct Tri { float4 p0; float4 e1; float4 e2; float4 n0; float4 n1; float4 n2; }; // p0.w = material
struct Material {
    float4 base;      // rgb surface colour, w = kind: 0 opaque, 1 clear crystal, 2 metal, 3 metal plate with rough sides
    float4 base2;     // rgb second colour, w = patch frequency
    float4 zoneA;     // rgb absorption per unit (foot / rim), w = refractive index
    float4 zoneB;     // rgb absorption per unit (middle), w = zone mode: 0 none, 1 along axis, 2 rim to core, 3 patches
    float4 zoneC;     // rgb absorption per unit (tip / core), w = zone noise frequency
    float4 zones;     // x, y = where B and C begin, z = blend width, w = noise strength
    float4 cloud;     // x = scattering per unit, y = frequency, z = coverage 0..1, w = extra scattering at the rim
    float4 surface;   // x = roughness, y = line strength, z = line frequency, w = specular strength (opaque)
    float4 relief;    // x = tile tilt, y = tile frequency, z = ripple tilt, w = ripple frequency
    float4 steps;     // x = growth-step tilt, y = growth centres per unit, z = terraces per centre, w = lines across (1) or along (0)
    float4 veils;     // x = count, y = strength, z = coverage, w = 1: across the axis, 0: any direction
    float4 needles;   // x = count, y = radius, z = darkness, w = rainbow in fractures
    float4 stain;     // rgb film colour, w = amount
    float4 glow;      // rgb ultraviolet fluorescence, w = edge glow
    float4 pits;      // x = density, y = frequency, z = depth, w = dust
    float4 optic;     // x = double refraction n_e - n_o, y = Abbe number (0 = no dispersion), z = grain: rougher across (+) or along (-), w = forward scattering of clouds
    float4 film;      // x = tarnish thickness in nm (0 = none), y = its index, z = thickness variation in nm, w = variation frequency
    float4 pleo;      // rgb absorption factor for light swinging along the axis, w = 1 when used
    float4 edge;      // rgb metal colour at grazing view, w = edge rounding radius in crystal widths
    float4 extra;     // x = diffuse roughness, y = sparkle strength, z = share of sparkling facets, w = facets per unit
    float4 veinColor; // w = amount of veins in solids
    float4 vein;      // x = veins per unit, y = width, z = 1: the host rock brings its own colours, w = film streaks per unit across
    float4 emit;      // rgb light given off, w = nm by which the film grows from the middle to the +v side
    float4 scratch;   // x = share of the faces with scratches, y = scratches per unit, z = streaks in the film in nm, w = their number per unit along u
    float4 guest;     // rgb needles and specks inside
    float4 gem;       // cut stones: x = reflections followed (0 = not a gem), y = effect: 1 opal, 2 star, 3 cat's-eye, 4 moonstone, 5 labradorite, 6 colour change, z = its strength, w = its scale
    float4 gemTint;   // rgb effect colour, w = rays of a star, share of warm light, dead patches
    float4 opal;      // x = pattern: 0 patchy, 1 pinfire, 2 harlequin, 3 flash, 4 ribbon, 5 flame, 6 fleck; y, z = bluest and reddest colour in nm, w = share of ironstone
    float4 opalMore;  // x = how freely neighbouring patches differ in colour, y = softness, z = amber honeycomb walls (below 0: round nuts of ironstone with opal between them), w = blue scattering of a clear body
    float4 seam;      // rough opal: x = bars of colour (0 = colour everywhere), y = their thickness, z = from one to the next, w = how far they swell
    float4 seamLie;   // x, z = how steeply they lie, z = height of the middle one, w = half thickness of the opal between ironstone (0 = none)
    float4 seamPhase; // xyz = from the seed, w = polish: 0 as sawn, 1 a mirror (or wet)
    float4 seamFrom;  // xyz = where the middle of the worked stone lies in the uncut one, w = faces that are still as they broke, the first ones
    float4 seamFlaw;  // x = bars thin out and break off, y = fingers of rock, z = number of cracks, w = size of dark inclusions; not opal: x = stick held on by 1 red wax, 2 glue, below 0 underneath
    float4 seamSand;  // rgb = colour of those fingers, w = 1: how rough each face is stands after the faces (and the dome), four to a row
};
struct Light { float4 dirTanW; float4 upTanH; float4 colorSoft; };
struct Frame {
    float4 eye;       // w = tan(half vertical field of view)
    float4 right; float4 up; float4 forward;
    float4 ambient;   // w = floor height
    float4 options;   // x = floor reflectance (0 = none), y = ultraviolet, z = light count, w = floor blur
    uint4  image;     // width, height, samples so far, samples this pass
    uint4  tile;      // first row, rows, max bounces, seed
    uint4  grid;      // voxel counts, w = 1 when drawing voxels
    float4 gridBox;   // xyz = origin, w = voxel size
    Light  lights[8];
    float4 backLow;   // rgb backdrop at the bottom of the picture, w = 0 black, 1 gradient, 2 white table with shadow
    float4 backHigh;  // rgb backdrop at the top, w = share of it that lights the crystals from behind
    float4 lens;      // x = aperture radius, y = focus distance, z = pixel filter radius, w = brightest sample kept
    uint4  quality;   // x = bits: 1 dispersion, 2 double refraction, 4 rounded edges, 8 fractures (game), y = film wavelengths, z = inner bounces (game), w = 1 mirrored pass (game)
    float4 floorMap;  // corner x, z, spacing, points per side (game)
    uint4  baked;     // first crystal probe, first floor point (game)
};
[[vk::binding(0)]] StructuredBuffer<Node> nodes;
[[vk::binding(1)]] StructuredBuffer<uint> refs;      // top bit: triangle
[[vk::binding(2)]] StructuredBuffer<Prim> prims;
[[vk::binding(3)]] StructuredBuffer<float4> planes;  // world direction, distance from the crystal's centre
[[vk::binding(4)]] StructuredBuffer<Tri> tris;
[[vk::binding(5)]] StructuredBuffer<Material> materials;
[[vk::binding(6)]] StructuredBuffer<Frame> frames;
[[vk::binding(7)]] StructuredBuffer<uint> voxels;    // 0 = empty, else (material + 1) << 24 | crystal

static const float kPi = 3.14159265F;
static float gPixel = 0; // size of a picture pixel at the surface being shaded; finer marks fade into the average. 0 = every ray counts
static const uint kNoPrim = 0xFFFFFFu;
static int gMore = 0; // always 0; a shader that reads it from a buffer keeps its loops as loops, which graphics drivers compile much faster
uint Pcg(uint v) { uint s = v * 747796405u + 2891336453u; uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u; return (w >> 22u) ^ w; }
uint Hash3(int3 p, uint s) { return Pcg(uint(p.z) ^ (Pcg(uint(p.y) ^ (Pcg(uint(p.x) ^ s) + 0x9E3779B9u)) + 0x85EBCA6Bu)); }
float Unit(uint h) { return float(h >> 8u) / 16777216.0F; }
float3 HashDir(uint id) {
    float z = 2.0F * Unit(Pcg(id ^ 0x27D4EB2Du)) - 1.0F, a = 2.0F * kPi * Unit(Pcg(id ^ 0x165667B1u)), r = sqrt(max(0.0F, 1.0F - z * z));
    return float3(r * cos(a), z, r * sin(a));
}
// One piece of code however often it is used: shaders that ask for it start much faster
#ifndef DVE_KEPT
#define DVE_KEPT
#endif
DVE_KEPT float Noise(float3 p, uint s) {
    int3 i = int3(floor(p)); float3 f = p - float3(i), w = f * f * (3.0F - 2.0F * f);
    float4 a = float4(Unit(Hash3(i, s)), Unit(Hash3(i + int3(1, 0, 0), s)), Unit(Hash3(i + int3(0, 1, 0), s)), Unit(Hash3(i + int3(1, 1, 0), s)));
    float4 b = float4(Unit(Hash3(i + int3(0, 0, 1), s)), Unit(Hash3(i + int3(1, 0, 1), s)), Unit(Hash3(i + int3(0, 1, 1), s)), Unit(Hash3(i + int3(1, 1, 1), s)));
    float4 c = lerp(a, b, w.z); float2 e = lerp(c.xz, c.yw, w.x);
    return lerp(e.x, e.y, w.y) * 2.0F - 1.0F;
}
DVE_KEPT float Fbm(float3 p, int n, uint s) { float t = 0.0F, a = 0.5F, m = 0.0F; [loop] for (int i = 0; i < n + gMore; ++i) { t += a * Noise(p, s + uint(i) * 1013u); m += a; p = p * 2.03F + 7.1F; a *= 0.5F; } return t / m; }
float3 NoiseGrad(float3 p, uint s) { float4 c = 0; [loop] for (int i = 0; i < 4 + gMore; ++i) c[i] = Noise(p + (i == 1 ? float3(.12F, 0, 0) : i == 2 ? float3(0, .12F, 0) : i == 3 ? float3(0, 0, .12F) : float3(0, 0, 0)), s); return (c.yzw - c.x) / .12F; }
void Basis(float3 n, out float3 t, out float3 b) { t = normalize(abs(n.y) < .9F ? cross(float3(0, 1, 0), n) : cross(float3(1, 0, 0), n)); b = cross(n, t); }

// ---- flaws ----------------------------------------------------------------------
// Chips are balls taken out of the crystal, cracks thin discs of air, the rest things trapped inside.
static const uint kChip = 0u, kCrack = 1u, kBubble = 2u, kNeedle = 3u, kSpeck = 4u;
struct Flaw { float3 p; float r; float3 a; uint kind; uint seed; }; // p from the crystal's centre
Flaw FlawAt(Prim p, uint i) { float4 x = planes[p.flawStart + i * 2], y = planes[p.flawStart + i * 2 + 1]; uint k = asuint(y.w); Flaw f; f.p = x.xyz; f.r = x.w; f.a = y.xyz; f.kind = k & 7u; f.seed = k >> 3; return f; }
bool Chipped(Prim p, float3 r) { for (uint i = 0; i < p.chipCount; ++i) { float4 c = planes[p.flawStart + i * 2]; float3 e = r - c.xyz; if (dot(e, e) < c.w * c.w) return true; } return false; }
// Broken quartz shows curved ribs around the place where the blow fell
float3 BrokenFace(Flaw f, float3 r) {
    float3 n = normalize(f.p - r), blow = f.p + f.a * f.r, e = r - blow; e -= n * dot(e, n); float d = length(e) / f.r; if (d < 1e-4F) return n;
    float w = d * 15.0F + 1.6F * Noise(r / f.r * 2.1F, f.seed) , rib = sin(w * 2.2F) * .5F + sin(w * 5.1F + 1.0F) * .22F, fine = gPixel > 0 ? saturate(f.r / (gPixel * 30.0F)) : 1.0F;
    return normalize(n + e / (d * f.r) * (rib * .17F * fine * smoothstep(0.02F, .25F, d)) + NoiseGrad(r / f.r * 3.0F, f.seed ^ 9u) * .05F);
}
// When x lies on the wall of a chip: its direction, pointing out of the crystal
bool ChipWall(uint i, float3 x, out float3 n) {
    n = 0; Prim p = prims[i]; float3 r = x - p.center; float best = 2e-3F * p.halfW; bool hit = false;
    for (uint k = 0; k < p.chipCount; ++k) { Flaw f = FlawAt(p, k); float e = abs(length(r - f.p) - f.r); if (e < max(best, .02F * f.r)) { bool on = p.planeCount > 0; for (uint j = 0; j < p.planeCount && on; ++j) { float4 q = planes[p.planeStart + j]; if (dot(q.xyz, r) > q.w - 1e-3F * p.halfW) on = false; } if (on) { best = min(best, e); n = BrokenFace(f, r); hit = true; } } }
    return hit;
}
float CrackEdge(Flaw f, float3 e) { float3 t, b; Basis(f.a, t, b); float a = atan2(dot(e, b), dot(e, t)); return f.r * (.72F + .28F * Noise(float3(cos(a), sin(a), 0) * 1.7F, f.seed)); }
// Cracks that reach the surface: x = how much of a dark line, yz... the slope it adds comes back in `slope`
float CrackLine(Prim p, float3 x, float3 n, out float3 slope) {
    slope = 0; float dark = 0; float3 r = x - p.center;
    for (uint i = p.chipCount; i < p.flawCount; ++i) {
        Flaw f = FlawAt(p, i); if (f.kind != kCrack) break; float3 e = r - f.p; if (dot(e, e) > f.r * f.r) continue;
        float3 across = f.a - n * dot(f.a, n); float l = length(across); if (l < .1F) continue; across /= l;
        float s = dot(e, f.a) / l + Noise(e / f.r * 5.0F, f.seed) * .035F * f.r, w = max(.006F * f.r, gPixel * .6F), fade = min(1.0F, .012F * f.r / w), k = s / w; if (abs(k) > 3) continue;
        float g = exp(-k * k) * saturate(4 * (1 - length(e) / CrackEdge(f, e))) * fade; dark = max(dark, g); slope += across * (k * g * 1.1F);
    }
    return dark;
}
// First crack or guest that a ray inside the crystal meets before `len`
DVE_KEPT bool FlawHit(Prim p, float3 o, float3 d, float len, out float t, out float3 n, out Flaw found) {
    t = len; n = 0; found = (Flaw)0; bool hit = false; float3 r = o - p.center;
    for (uint i = p.chipCount; i < p.flawCount; ++i) {
        Flaw f = FlawAt(p, i); float3 w = r - f.p; float b = dot(w, d);
        if (f.kind == kCrack) {
            float c = dot(w, w) - f.r * f.r; if (c > 0 && (b > 0 || b * b < c)) continue; float dn = dot(f.a, d); if (abs(dn) < .02F) continue;
            float s = -dot(w, f.a) / dn; float3 e = w + d * s; float bow = (dot(e, e) / (f.r * f.r) * .12F + .05F * Noise(e / f.r * 2.3F, f.seed ^ 3u)) * f.r; s += bow / dn; if (s < 1e-4F || s >= t) continue;
            e = w + d * s; float q = length(e); if (q > CrackEdge(f, e)) continue;
            t = s; found = f; hit = true; float3 out_ = e - f.a * dot(e, f.a); n = normalize(f.a - out_ / f.r * .24F + out_ / max(q, 1e-5F) * (.05F * sin(q / f.r * 34.0F + 3.0F * Noise(e / f.r * 2.0F, f.seed))) + NoiseGrad(e / f.r * 2.3F, f.seed ^ 3u) * .06F);
        } else if (f.kind == kNeedle) {
            float half_ = length(f.a); float3 a = f.a / half_; float da = dot(d, a), e = 1 - da * da; if (e < 1e-4F) continue;
            float s = (da * dot(a, w) - b) / e, q = dot(a, w) + s * da; if (abs(q) > half_) continue; float3 off = w + d * s - a * q; float wide = max(f.r * (1 - .6F * abs(q) / half_), gPixel * .35F), c = dot(off, off); if (c > wide * wide) continue;
            s -= sqrt((wide * wide - c) / e); if (s < 1e-4F || s >= t) continue; t = s; found = f; hit = true; off = w + d * s; n = normalize(off - a * dot(off, a));
        } else {
            float c = dot(w, w) - f.r * f.r, q = b * b - c; if (c < 0 || q < 0) continue; float s = -b - sqrt(q); if (s < 1e-5F || s >= t) continue;
            t = s; found = f; hit = true; n = (w + d * s) / f.r; if (f.kind == kSpeck) n = normalize(n + NoiseGrad((w + d * s) / f.r * 1.3F, f.seed) * .45F);
        }
    }
    return hit;
}
// Straight through a bubble: bent into the gas and out again
void ThroughBubble(float ior, float r, float3 n, inout float3 x, inout float3 d) {
    float3 a; if (!ClearRefract(d, n, ior, a)) return; float len = 2 * r * max(0.0F, -dot(a, n)); float3 y = x + a * len, m = normalize(n * r + a * len); x = y; float3 b; if (ClearRefract(a, -m, 1 / ior, b)) d = b;
}
float3 GuestColor(Material m, Flaw f) { return m.guest.xyz * (.6F + .8F * Unit(Pcg(f.seed))); }

// ---- smooth domes --------------------------------------------------------------
float3 DomeAxes(Prim p) { return planes[p.planeStart + p.planeCount].xyz; }
float3 DomeSpace(Prim p, float3 v) { return float3(dot(v, p.u), dot(v, p.axis), dot(v, p.v)) / DomeAxes(p); } // the dome becomes a ball of radius 1
// Tumbled stones (Pebble in mineral_specimens.hpp): the row holds an exponent after the axes, and the next one how they narrow
float DomeRound(Prim p) { return planes[p.planeStart + p.planeCount].w; }
float3 DomeTaper(Prim p) { return planes[p.planeStart + p.planeCount + 1].xyz; }
float RoundNorm(float3 q, float e) { const float3 a = max(abs(q), 1e-6F); const float big = max(a.x, max(a.y, a.z)); return big * pow(dot(pow(a / big, e), 1), 1 / e); }
// Below 0 inside, 0 on the skin, about 1 one half width outside
float DomeGauge(Prim p, float3 r) { const float3 q = DomeSpace(p, r); const float e = DomeRound(p); return e > 0 ? RoundNorm(q, e) - 1 - dot(DomeTaper(p), q * DomeAxes(p)) : length(q) - 1; }
float3 DomeNormal(Prim p, float3 q) {
    float3 k = q / DomeAxes(p); const float e = DomeRound(p); if (e > 0) k = pow(max(abs(q), 1e-6F) / RoundNorm(q, e), e - 1) * sign(q) / DomeAxes(p) - DomeTaper(p);
    return normalize(p.u * k.x + p.axis * k.y + p.v * k.z);
}
// The skin of a tumbled stone met by a line, from far on one side. The sum below is convex along the line, so Newton's steps never overshoot
bool RoundMeet(Prim p, float3 a, float3 b, float side, out float t) {
    const float e = DomeRound(p); const float3 h = DomeAxes(p), w = DomeTaper(p) * h; const float bb = dot(b, b), mid = -dot(a, b) / bb; t = mid + side * 6.0F / sqrt(bb);
    [loop] for (int i = 0; i < 12 + gMore; ++i) {
        const float3 q = a + b * t; const float n = RoundNorm(q, e), f = n - 1 - dot(w, q); const float3 g = pow(max(abs(q), 1e-6F) / n, e - 1) * sign(q) - w; const float s = dot(g, b); if (s * side <= 1e-5F) return false;
        const float step_ = f / s; t -= step_; if (abs(step_) < 1e-6F) return true;
    }
    const float3 q = a + b * t; return abs(RoundNorm(q, e) - 1 - dot(w, q)) < 2e-3F;
}
bool DomeSpan(Prim p, float3 r, float3 d, out float near_, out float far_) {
    float3 a = DomeSpace(p, r), b = DomeSpace(p, d); if (DomeRound(p) > 0) { far_ = 0; return RoundMeet(p, a, b, -1, near_) && RoundMeet(p, a, b, 1, far_); } float bb = dot(b, b), ab = dot(a, b), q = ab * ab - bb * (dot(a, a) - 1); near_ = far_ = 0; if (q < 0) return false; q = sqrt(q); near_ = (-ab - q) / bb; far_ = (-ab + q) / bb; return true;
}

// ---- a face that rises and falls (CrystalRelief in mineral_specimens.hpp): the first one --------------------------
#ifdef DVE_CRYSTAL_RELIEF
float3 ReliefAt(Prim p, float2 on) { // how much is missing under the plane, and its slope
    const uint row = p.planeStart + p.planeCount; const float n = planes[row].x; const float2 g = clamp((on / planes[row].y * .5F + .5F) * n, 0, n - .001F), f = frac(g); const uint side = uint(n) + 1, k = row + 1 + uint(g.y) * side + uint(g.x);
    return lerp(lerp(planes[k].xyz, planes[k + 1].xyz, f.x), lerp(planes[k + side].xyz, planes[k + side + 1].xyz, f.x), f.y);
}
// Along a ray: how high above the uneven face, and its way out
float ReliefOver(Prim p, float3 r, out float3 n) { const float3 h = ReliefAt(p, float2(dot(r, p.u), dot(r, p.v))); const float4 q = planes[p.planeStart]; n = q.xyz + p.u * h.y + p.v * h.z; return q.w - dot(q.xyz, r) - h.x; }
// From t, outside glass or at its edge, to the uneven face; `side` 1 on the way out, -1 on the way in
bool ReliefMeet(Prim p, float3 r, float3 d, float side, inout float t, out float3 n) {
    [loop] for (int i = 0; i < 7 + gMore; ++i) { const float e = ReliefOver(p, r + d * t, n), k = dot(n, d); if (k * side < 1e-4F) return false; t += e / k; if (abs(e) < 2e-7F * p.halfW) break; }
    n = normalize(n); return true;
}
#endif

// ---- inside a crystal ---------------------------------------------------------
DVE_KEPT float ExitCrystal(uint i, float3 o, float3 d, out float3 n) {
    Prim p = prims[i]; float3 r = o - p.center; float tf = 1e30F; n = d;
    if (p.planeCount == 0) { float b = dot(r, d); tf = max(0, -b + sqrt(max(0, b * b - dot(r, r) + p.halfW * p.halfW))); n = normalize(r + d * tf); return tf; }
    for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; float dn = dot(q.xyz, d); if (dn > 1e-9F) { float t = (q.w - dot(q.xyz, r)) / dn; if (t < tf) { tf = t; n = q.xyz; } } }
    if (p.dome > 0 && DomeRound(p) > 0) { float b; if (RoundMeet(p, DomeSpace(p, r), DomeSpace(p, d), 1, b) && b < tf) { tf = max(b, 0); n = DomeNormal(p, DomeSpace(p, r + d * tf)); } }
    else if (p.dome > 0) { float a, b; if (DomeSpan(p, r, d, a, b) && b < tf) { tf = b; n = DomeNormal(p, DomeSpace(p, r + d * b)); } }
#ifdef DVE_CRYSTAL_RELIEF
    if (p.dome < 0) { float3 m; float t = tf; if (ReliefOver(p, r + d * t, m) < 0 && ReliefMeet(p, r, d, 1, t, m)) { tf = min(tf, t); n = m; } else if (dot(n, planes[p.planeStart].xyz) > .999F) n = normalize(m); }
#endif
    for (uint c = 0; c < p.chipCount; ++c) { float4 q = planes[p.flawStart + c * 2]; float3 w = r - q.xyz; float b = dot(w, d), e = dot(w, w) - q.w * q.w; if (e <= 0 || b >= 0) continue; float s = b * b - e; if (s <= 0) continue; float t = -b - sqrt(s); if (t < tf) { tf = t; n = -(w + d * t) / q.w; } }
    return max(tf, 0);
}
float3 ToLocal(Prim p, float3 x) { float3 r = x - p.center; return float3(dot(r, p.u), dot(r, p.axis), dot(r, p.v)); }
// Distance to the nearest face, and to the second nearest (small at crystal edges)
float2 FaceDistances(Prim p, float3 x) {
    float a = 1e9F, b = 1e9F; float3 r = x - p.center; if (p.planeCount == 0) return p.halfW - length(r);
    for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; float e = q.w - dot(q.xyz, r); if (e < a) { b = a; a = e; } else b = min(b, e); }
    if (p.dome > 0) { float3 h = DomeAxes(p); float e = -DomeGauge(p, r) * min(h.x, min(h.y, h.z)); if (e < a) { b = a; a = e; } else b = min(b, e); }
    return float2(a, b);
}

float3 Absorption(Material m, Prim p, float3 x) {
    int mode = int(m.zoneB.w + .5F); if (mode == 0) return m.zoneA.xyz * p.tone;
    float3 l = ToLocal(p, x); float n = Fbm(l * m.zoneC.w + Unit(p.id) * 37.0F, 3, p.id) * m.zones.w, k;
    if (mode == 1) k = l.y / p.halfL + n; else if (mode == 2) k = FaceDistances(p, x).x / p.halfW + n; else k = n / max(m.zones.w, 1e-3F);
    float3 s = lerp(m.zoneA.xyz, m.zoneB.xyz, smoothstep(m.zones.x - m.zones.z, m.zones.x + m.zones.z, k));
    return lerp(s, m.zoneC.xyz, smoothstep(m.zones.y - m.zones.z, m.zones.y + m.zones.z, k)) * p.tone;
}
float Scattering(Material m, Prim p, float3 x) {
    float3 l = ToLocal(p, x);
    float c = smoothstep(1 - 2 * m.cloud.z, 1.35F - 2 * m.cloud.z, Fbm(l * m.cloud.y + Unit(p.id) * 11.0F, 3, p.id ^ 0xC10Du));
    float rim = m.cloud.w > 0 ? m.cloud.w * (1 - smoothstep(0.0F, 0.12F, FaceDistances(p, x).x / p.halfW)) : 0;
    return m.cloud.x * saturate(c + rim);
}
// Share of the light that gets past the fine needles of `needles`
float NeedleShade(Material m, Prim p, float3 o, float3 d, float len) {
    float t = 1; int n = int(m.needles.x); float3 lo = ToLocal(p, o), ld = float3(dot(d, p.u), dot(d, p.axis), dot(d, p.v));
    for (int i = 0; i < n; ++i) {
        uint h = Pcg(p.id * 131u + uint(i)); float3 c = (float3(Unit(Pcg(h ^ 1u)), Unit(Pcg(h ^ 2u)), Unit(Pcg(h ^ 3u))) * 2 - 1) * float3(p.halfW, p.halfL, p.halfW), a = HashDir(h);
        float3 w = lo - c; float b = dot(ld, a), e = 1 - b * b; if (e < 1e-4F) continue;
        float s = (b * dot(a, w) - dot(ld, w)) / e, q = (dot(a, w) - b * dot(ld, w)) / e; if (s < 0 || s > len || abs(q) > p.halfW * (.25F + .7F * Unit(Pcg(h ^ 5u)))) continue;
        if (length(w + ld * s - a * q) < m.needles.y) t *= 1 - m.needles.z;
    }
    return t;
}
// Nearest fracture crossed before `len`
bool VeilHit(Material m, Prim p, float3 o, float3 d, float len, out float t, out float3 n) {
    t = len; n = 0; int c = int(m.veils.x); bool hit = false;
    for (int i = 0; i < c; ++i) {
        uint h = Pcg(p.id * 977u + uint(i) * 31u); float3 a = HashDir(h); if (m.veils.w > .5F) a = normalize(p.axis + a * .28F);
        float ext = m.veils.w > .5F ? p.halfL : p.halfW, off = (Unit(Pcg(h ^ 7u)) * 1.7F - .85F) * ext, dn = dot(a, d); if (abs(dn) < .03F) continue;
        float s = (off - dot(a, o - p.center)) / dn; float3 x = o + d * s; float fq = 2.2F / p.halfW;
        s += Noise((x - p.center) * fq, h) * .10F * p.halfW / dn; if (s < 2e-4F || s >= t) continue;
        x = o + d * s; float3 l = (x - p.center) * fq;
        if (Fbm(l * 1.1F, 4, h ^ 0x55u) < 1 - 2 * m.veils.z) continue;
        t = s; n = normalize(a + NoiseGrad(l * 1.2F, h ^ 0x99u) * .12F + NoiseGrad(l * 5.0F, h ^ 0x77u) * .06F); hit = true;
    }
    return hit;
}

// ---- surfaces -------------------------------------------------------------------
float3 TileDir(float3 q, uint s, out float edge) {
    int3 ip = int3(floor(q)); float d1 = 1e9F, d2 = 1e9F; uint id = 0;
    [loop] for (int k = 0; k < 27 + gMore; ++k) { int3 c = ip + int3(k % 3, (k / 3) % 3, k / 9) - 1; uint h = Hash3(c, s); float3 o = float3(c) + float3(Unit(h), Unit(Pcg(h ^ 0xA5u)), Unit(Pcg(h ^ 0x3Cu))) - q; float d = max(abs(o.x), max(abs(o.y), abs(o.z))); if (d < d1) { d2 = d1; d1 = d; id = h; } else d2 = min(d2, d); }
    edge = d2 - d1; return HashDir(id);
}
// Growth hillocks on one face: terraces with straight edges around random centres, as crystals grow.
// Returns the slope added to the normal, along the face's own two directions.
float2 HillockSlope(Material m, float2 g, uint s) {
    float2 c = g * m.steps.y; int2 ip = int2(floor(c)); float best = 1e9F; float2 dir = 0; uint id = 0;
    [loop] for (int j = 0; j < 9 + gMore; ++j) { const int x = j % 3 - 1, y = j / 3 - 1;
        uint h = Hash3(int3(ip + int2(x, y), 5), s); float2 e = c - float2(ip + int2(x, y)) - float2(Unit(h), Unit(Pcg(h ^ 0x5Bu)));
        float2 a = float2(1, 0), b = float2(.5F, .866F), q = float2(.5F, -.866F); float u = dot(e, a), v = dot(e, b), w = dot(e, q), k = max(abs(u), max(abs(v), abs(w)));
        if (k < best) { best = k; id = h; dir = k == abs(u) ? a * sign(u) : (k == abs(v) ? b * sign(v) : q * sign(w)); }
    }
    float t = best * m.steps.z + .55F * Noise(float3(c * float2(2.0F, 4.0F), 1.0F), s) + .25F * Noise(float3(c * 9.0F, 4.0F), s), k = floor(t); uint kh = Hash3(int3(int(k), 2, 9), id);
    float2 tilt = (float2(Unit(kh), Unit(Pcg(kh))) - .5F) * (m.steps.x * .30F);
    return t - k < .05F + .30F * Unit(Pcg(kh ^ 77u)) ? dir * (m.steps.x * (.3F + .7F * Unit(Pcg(kh ^ 3u)))) : tilt;
}
// Scratches: fine, nearly straight, in a few main directions, each of its own length
float2 ScratchSlope(Material m, float2 g, uint face) {
    float2 sum = 0;
    [loop] for (int layer = 0; layer < 5 + gMore; ++layer) {
        uint h = Pcg(face * 31u + uint(layer) * 101u); float turn = Unit(h) * kPi, size = m.scratch.y * (layer < 2 ? 1.0F : (layer < 4 ? 2.6F : 6.0F)); float2 c = float2(cos(turn), sin(turn));
        float2 q = float2(dot(g, c), dot(g, float2(-c.y, c.x))) * size; q.y *= 2.5F; int row = int(floor(q.y));
        [loop] for (int j = -1; j <= 1 + gMore; ++j) { // leaning lines may come from the next row
            uint k = Hash3(int3(row + j, layer, 7), face); float along = q.x * (.35F + .5F * Unit(Pcg(k ^ 5u))) + Unit(k) * 17.0F; int cell = int(floor(along)); uint e = Hash3(int3(cell, row + j, layer), k); if (Unit(e) > m.scratch.x * (.35F + .5F * Unit(Pcg(k ^ 11u))) * (layer < 2 ? .55F : (layer < 4 ? .30F : .16F))) continue;
            float s = along - float(cell) - .5F, bend = (Unit(Pcg(e ^ 1u)) - .5F) * 1.1F * s + (Unit(Pcg(e ^ 2u)) - .5F) * .7F * s * s, y = (q.y - float(row + j) - .3F - .4F * Unit(Pcg(e ^ 3u)) - bend) / 2.5F / size;
            float w0 = (.0006F + .0018F * Unit(Pcg(e ^ 4u))) * (layer < 2 ? 1.4F : 1.0F) * (9.0F / m.scratch.y), w = max(w0, gPixel * .55F), r = y / w; if (abs(r) > 2.5F) continue;
            float deep = (.25F + .75F * Unit(Pcg(e ^ 6u))) * min(1.0F, w0 / w * 1.15F) * saturate((.5F - abs(s)) * 7.0F); sum += float2(-c.y, c.x) * (r * exp(-r * r) * 1.9F * deep);
        }
    }
    return sum;
}
float3 ReliefNormal(Material m, uint primIndex, float3 x, float3 n) {
    if (primIndex != kNoPrim && prims[primIndex].chipCount > 0) { float3 wall; if (ChipWall(primIndex, x, wall)) return wall; }
    float3 r = n, q = x, nl = n, eu = float3(1, 0, 0), ea = float3(0, 1, 0), ev = float3(0, 0, 1); uint id = 17u;
    if (primIndex != kNoPrim) { Prim p = prims[primIndex]; q = ToLocal(p, x) + Unit(p.id) * 5.0F; id = p.id; eu = p.u; ea = p.axis; ev = p.v; nl = float3(dot(n, eu), dot(n, ea), dot(n, ev)); }
    float3 tl = cross(nl, float3(0, 1, 0)); float across = length(tl); tl = across > .15F ? tl / across : normalize(cross(nl, float3(.3F, .1F, .95F))); float3 bl = cross(nl, tl);
    float3 t = eu * tl.x + ea * tl.y + ev * tl.z, b = eu * bl.x + ea * bl.y + ev * bl.z; float2 g = float2(dot(q, tl), dot(q, bl));
    uint face = id ^ (uint(int(round(nl.x * 5) + 7)) * 131u + uint(int(round(nl.y * 5) + 7)) * 17u + uint(int(round(nl.z * 5) + 7)));
    if (m.surface.y > 0 && (across > .4F)) { bool acr = m.steps.w > .5F; float c = (acr ? g.y : g.x) * m.surface.z + (acr ? .8F * Noise(q * 3, id) : 0); float w = Unit(Hash3(int3(int(floor(c)), 3, 1), face)) - .5F + .5F * Noise(float3(c * .23F, 1.5F, 2.5F), face); r += (acr ? b : t) * (m.surface.y * w); }
    if (m.relief.x > 0) { float e; float3 d = TileDir(q * m.relief.y, id, e); r += d * (m.relief.x * (e < .06F ? 2.5F : 1.0F)); }
    if (m.relief.z > 0) { float3 d = NoiseGrad(q * m.relief.w, id) * (m.relief.z * .35F) + NoiseGrad(q * m.relief.w * 3.7F, id + 5u) * (m.relief.z * .18F); r += eu * d.x + ea * d.y + ev * d.z; }
    if (m.steps.x > 0) { float2 s = HillockSlope(m, g, face); r += t * s.x + b * s.y; }
    if (m.pits.x > 0) { float2 c = g * m.pits.y; int2 i = int2(floor(c)); uint h = Hash3(int3(i, 3), face); if (Unit(h) < m.pits.x * saturate(.6F + 1.4F * Noise(q * 2.5F, id + 21u))) { float2 e = c - float2(i) - .35F - .3F * float2(Unit(Pcg(h ^ 1u)), Unit(Pcg(h ^ 2u))); e.y *= 2.2F; float rad = .12F + .20F * Unit(Pcg(h ^ 4u)); if (max(abs(e.x), abs(e.x) * .5F + abs(e.y) * .87F) < rad) r += (t * e.x + b * e.y) * (m.pits.z / rad); } }
    if (m.scratch.x > 0) { float2 s = ScratchSlope(m, g, face ^ 0x5C2A7Cu); r += t * s.x + b * s.y; }
    if (primIndex != kNoPrim && prims[primIndex].flawCount > prims[primIndex].chipCount) { float3 s; CrackLine(prims[primIndex], x, n, s); r += s; }
    r = normalize(r); return dot(r, n) > .1F ? r : n;
}
// Colour of a solid mineral: two tones in soft patches, drawn out into streaks along striated crystals.
// `painted` in 0..1 picks the mix directly, -1 leaves it to the pattern.
// Own colours travel in `painted` as -2 - 24-bit sRGB
float3 UnpackColor(float painted) { uint c = uint(-2.0F - painted + .5F); float3 s = float3(c >> 16, (c >> 8) & 255u, c & 255u) / 255.0F; return s * (s * (s * .305306011F + .682171111F) + .012522878F); }
float PackColor(float3 c) { float3 s = saturate(1.055F * pow(max(c, 1e-6F), .4166667F) - .055F); uint3 q = uint3(s * 255 + .5F); return -2.0F - float(q.x << 16 | q.y << 8 | q.z); }
// Thin wandering sheets, thick where they swell
float VeinAmount(Material m, float3 x) { if (m.veinColor.w <= 0) return 0; float3 q = x * m.vein.x + 1.2F * float3(Noise(x * m.vein.x * .7F, 31u), Noise(x * m.vein.x * .7F + 9, 32u), Noise(x * m.vein.x * .7F + 17, 33u)); float a = abs(Fbm(q, 3, 34u)), w = m.vein.y * (.4F + m.veinColor.w) * saturate(m.veinColor.w * 2 - .6F + 1.2F * Noise(x * m.vein.x * .5F, 35u)); return 1 - smoothstep(w * .45F, w + 1e-4F, a); }
float3 SolidColor(Material m, uint index, uint prim, float3 x, float3 l, float painted) {
    if (painted <= -2) return UnpackColor(painted);
    bool fibre = prim != kNoPrim && m.surface.y > 0 && m.steps.w < .5F; float3 q = fibre ? l * float3(3.0F, .30F, 3.0F) : x;
    float k = painted >= 0 ? painted : saturate(.5F + 1.1F * Fbm(q * m.base2.w, 4, 5u + index)); return lerp(lerp(m.base.xyz, m.base2.xyz, k) * (prim == kNoPrim ? 1.0F : prims[prim].tone), m.veinColor.xyz, VeinAmount(m, x));
}
float StainAmount(Material m, float3 x) { return m.stain.w > 0 ? m.stain.w * smoothstep(.0F, .45F, Fbm(x * 2.1F + 3.3F, 5, 71u) + .15F) : 0; }
float3 DustColor(Material m) { return max(m.stain.x, max(m.stain.y, m.stain.z)) > 0 ? m.stain.xyz : .55F; }
// Specks and dust on the faces, grey or in the stain colour
bool Dusty(Material m, float3 l) { if (m.pits.w <= 0) return false; float3 q = l * 140.0F; int3 i = int3(floor(q)); uint h = Hash3(i, 5u); return Unit(h) < m.pits.w * saturate(.5F + 1.3F * Noise(l * 3, 8u)) && length(q - float3(i) - .5F) < .22F + .3F * Unit(Pcg(h)); }
float BoxMask(float2 q, float soft) { float2 a = 1 - smoothstep(1 - soft, 1.0F, abs(q)); return a.x * a.y; }
float3 Rainbow(float x) { return .55F + .45F * cos(6.2831853F * (x + float3(0, .33F, .67F))); }


// Direction of the crystal face nearest to x. Lets voxels bend and reflect light like the crystal they stand for.
float3 FaceNormal(uint i, float3 x) {
    Prim p = prims[i]; float3 r = x - p.center, n = 0; float a = 1e9F; if (p.planeCount == 0) return normalize(r);
    for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; float e = q.w - dot(q.xyz, r); if (e < a) { a = e; n = q.xyz; } }
    if (p.dome > 0) { float3 h = DomeAxes(p), q = DomeSpace(p, r); float e = -DomeGauge(p, r) * min(h.x, min(h.y, h.z)); if (e < a) { a = e; n = DomeNormal(p, q); } }
    for (uint c = 0; c < p.chipCount; ++c) { float4 q = planes[p.flawStart + c * 2]; float3 w = q.xyz - r; float l = length(w), e = l - q.w; if (e < a) { a = e; n = w / l; } }
    return n;
}
// Real crystal edges are never perfectly sharp: turn the normal toward the next face close to an edge, so edges catch light
float3 RoundEdges(uint i, float3 x, float3 n, float radius) {
    Prim p = prims[i]; if (p.planeCount == 0) return n; float3 r = x - p.center, s = n; float w = radius * p.halfW * (.35F + 1.1F * Unit(Hash3(int3(floor(x * 23.0F)), p.id)));
    for (uint k = 0; k < p.planeCount; ++k) { float4 q = planes[p.planeStart + k]; float e = q.w - dot(q.xyz, r); if (e < w && dot(q.xyz, n) < .999F) { float t = 1 - max(e, 0) / w; s += q.xyz * (t * t); } }
    return normalize(s);
}
// Surface directions for grain: x across the crystal's long axis, y along it
void GrainFrame(uint i, float3 n, out float3 across, out float3 along) {
    float3 a = i == kNoPrim ? float3(0, 1, 0) : prims[i].axis; across = cross(a, n);
    if (dot(across, across) < 1e-3F) across = cross(i == kNoPrim ? float3(1, 0, 0) : prims[i].u, n); across = normalize(across); along = cross(n, across);
}
// Streaks in a film run along the crystal; its neighbours carry the same ones, moved a little: film_streaks() in mineral_specimens.hpp
float FilmStreaks(Material m, float3 x, Prim p) {
    float move = Unit(p.id) - .5F; float3 g = float3(dot(x, p.u) * m.scratch.w + .6F * move, dot(x, p.axis) * m.vein.w * .5F, dot(x, p.v) * m.vein.w + .8F * move);
    g.yz += Noise(float3(g.x * 1.7F, g.y * .12F, g.z * .12F), 91u);
    return 1.7F * m.scratch.z * Fbm(g, 2, 83u) + m.emit.w * clamp(dot(x - p.center, p.v) / p.halfW, -1.0F, 1.0F);
}
float TarnishNm(Material m, float3 x, uint prim) { return max(0.0F, m.film.x + m.film.z * Fbm(x * m.film.w, 3, 77u) + (prim == kNoPrim ? 0.0F : (prims[prim].tone - 1.0F) * m.film.z * .5F + (m.scratch.z != 0 || m.emit.w != 0 ? FilmStreaks(m, x, prims[prim]) : 0.0F))); }
// Tiny facets that flash when they mirror a light. Returns true with their direction.
bool SparkleFacet(Material m, float3 l, float3 n, out float3 s) { s = n; if (m.extra.z <= 0) return false; float3 q = l * m.extra.w; int3 i = int3(floor(q)); uint h = Hash3(i, 41u); if (Unit(h) > m.extra.z) return false; s = normalize(n + HashDir(h ^ 9u) * .75F); return true; }
#endif
