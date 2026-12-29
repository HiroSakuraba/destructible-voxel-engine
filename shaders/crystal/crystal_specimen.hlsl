// ============================================================================
// DVE-ProceduralGeology — Film preset: path-traced mineral specimens (MIT)
//
// For stills. Crystals are exact flat-faced solids, so light bends and reflects inside them as it
// does in the real thing. Each light path carries one wavelength once it is split by a crystal
// (dispersion) and one of the two rays of double refraction, so colour fringes, doubled edges and
// colour that changes with direction all come out of the same measured numbers. Light can meet
// fractures, milky clouds and needles on the way through. Scene data comes from
// dve::geo::SpecimenScene in include/dve/mineral_specimens.hpp.
//
// The same shader draws the voxel version: with frame.grid set, rays step through voxels, and
// each voxel bends and reflects light like the crystal face it stands for.
// ============================================================================
#define DVE_CRYSTAL_RELIEF
#include "common/mineral_trace.hlsli"

[[vk::binding(8)]] RWStructuredBuffer<float4> image; // summed colour and count, then summed first normal and squared brightness, then summed first colour

static uint rngState;
static float3 firstNormal; // of the first surface seen, for the noise filter
static bool firstSet;
static float3 firstAlbedo; // its colour without light: 1 for clear crystals
static bool albedoSet;
static float wave;         // nm
static bool split;         // the path already carries one wavelength
static bool odd;           // the ray is the extraordinary one of the pair
float Rnd() { rngState = rngState * 747796405u + 2891336453u; uint w = ((rngState >> ((rngState >> 28u) + 4u)) ^ rngState) * 277803737u; return float(((w >> 22u) ^ w) >> 8u) / 16777216.0F; }
float2 Rnd2() { float a = Rnd(); return float2(a, Rnd()); }
float3 CosineDir(float3 n) { float3 t, b; Basis(n, t, b); float a = 2 * kPi * Rnd(), u = Rnd(), r = sqrt(u); return normalize(t * (r * cos(a)) + b * (r * sin(a)) + n * sqrt(1 - u)); }

// ---- rough surfaces ---------------------------------------------------------------
// Microscopic normal facing -d, and the frame needed to weigh it
struct Micro { float3 n, x, y, z; float2 a; float3 v; bool sharp; };
Micro SampleMicro(uint prim, float3 n, float3 d, float rough, float grain) {
    Micro m; m.z = n; m.n = n; m.sharp = rough < .02F; m.a = GgxAlpha(rough, grain); GrainFrame(prim, n, m.x, m.y);
    m.v = float3(-dot(d, m.x), -dot(d, m.y), max(1e-4F, -dot(d, n)));
    if (!m.sharp) { float3 h = GgxSampleNormal(normalize(m.v), m.a, Rnd2()); m.n = normalize(m.x * h.x + m.y * h.y + n * h.z); if (dot(m.n, d) > -1e-4F) m.n = n; }
    return m;
}
float Keep(Micro m, float3 l) { return m.sharp ? 1.0F : GgxKeep(normalize(m.v), float3(dot(l, m.x), dot(l, m.y), max(1e-3F, abs(dot(l, m.z)))), m.a); }

float MediumIor(Material m, uint prim, float3 d) {
    float n = m.zoneA.w; if (split) n = DispersedIor(n, m.optic.y, wave);
    return odd && m.optic.x != 0 && prim != kNoPrim ? ExtraordinaryIor(n, m.optic.x, dot(d, prims[prim].axis)) : n;
}
float3 PathAbsorption(Material m, Prim p, float3 x, float3 d) {
    float3 a = Absorption(m, p, x); if (!odd || m.pleo.w <= 0) return a; float c = dot(d, p.axis); return a * lerp(1.0F, m.pleo.xyz, 1 - c * c);
}

float3 Environment(Frame f, float3 d) {
    float3 c = f.ambient.xyz * (.6F + .4F * d.y);
    if (f.backLow.w > 0) c += f.backHigh.xyz * (f.backHigh.w * smoothstep(-.15F, .5F, dot(d, f.forward.xyz)));
    if (f.backLow.w > 1.5F) c += f.backLow.xyz * (f.backHigh.w * smoothstep(0.0F, .4F, -d.y));
    for (int i = 0; i < int(f.options.z); ++i) { Light l = f.lights[i]; float z = dot(d, l.dirTanW.xyz); if (z <= .02F) continue; float3 rt = cross(l.upTanH.xyz, l.dirTanW.xyz); c += l.colorSoft.xyz * BoxMask(float2(dot(d, rt) / (z * l.dirTanW.w), dot(d, l.upTanH.xyz) / (z * l.upTanH.w)), l.colorSoft.w); }
    return c;
}
bool Blocked(Frame f, float3 x, float3 d) { Hit h; uint e; if (f.grid.w) return VoxelTrace(f, x, d, 0, 1e5F, h, e); return SceneTrace(x, d, 1e5F, -1, h); }
// Light arriving at x from one softbox, and its direction
float3 DirectLight(Frame f, float3 x, float3 n, float3 g, out float3 d) {
    d = n; int c = int(f.options.z); if (c == 0) return 0; int i = min(int(Rnd() * c), c - 1); Light l = f.lights[i];
    float2 q = Rnd2() * 2 - 1; float3 rt = cross(l.upTanH.xyz, l.dirTanW.xyz), v = l.dirTanW.xyz + rt * (q.x * l.dirTanW.w) + l.upTanH.xyz * (q.y * l.upTanH.w); float len = length(v); d = v / len;
    float cn = dot(n, d); if (cn <= 0 || dot(g, d) <= 0 || (f.options.x > 0 && d.y < 0) || Blocked(f, x, d)) return 0;
    return l.colorSoft.xyz * BoxMask(q, l.colorSoft.w) * (cn * 4 * l.dirTanW.w * l.upTanH.w / (len * len * len) * c);
}
// What the camera sees behind the specimen
float3 Backdrop(Frame f, float3 o, float3 d, float2 screen) {
    if (f.backLow.w < .5F) return 0;
    float3 c = lerp(f.backLow.xyz, f.backHigh.xyz, smoothstep(0.0F, 1.0F, screen.y));
    if (f.backLow.w > 1.5F && d.y < -1e-4F) { float t = (f.ambient.w - o.y) / d.y; float3 x = o + d * t; if (t > 0 && dot(x, x) < 40.0F && Blocked(f, x + float3(0, 1e-4F, 0), normalize(CosineDir(float3(0, 1, 0)) + float3(0, .7F, 0)))) c *= .05F; }
    return c;
}

float3 Radiance(Frame f, float3 o, float3 d, float2 screen) {
    float3 T = 1, L = 0; uint medium = kNoPrim, mediumMat = 0; bool seen = true, neeDone = false, first = true, vox = f.grid.w != 0;
    split = false; odd = false; bool colours = (f.quality.x & 1) != 0, twoRays = (f.quality.x & 2) != 0;
    for (uint bounce = 0; bounce < f.tile.z; ++bounce) {
        if (bounce > 6) { float p = min(.98F, max(T.x, max(T.y, T.z))); if (Rnd() > p) break; T /= p; }
        Hit h; uint entered = 0;
        if (mediumMat == 0) {
            bool any_ = vox ? VoxelTrace(f, o, d, 0, 1e5F, h, entered) : SceneTrace(o, d, 1e5F, -1, h);
            if (f.options.x > 0 && d.y < -1e-4F) { // dark glossy table
                float t = (f.ambient.w - o.y) / d.y;
                if (t > 1e-4F && (!any_ || t < h.t)) { if (first && f.backLow.w > .5F) L += T * Backdrop(f, o, d, screen); o = o + d * t; d.y = -d.y; d = normalize(d + (float3(Rnd(), 0, Rnd()) - float3(.5F, 0, .5F)) * (.012F + f.options.w)); T *= f.options.x * lerp(1.0F, 1.6F, pow(1 - abs(d.y), 3)); first = false; seen = true; neeDone = false; continue; }
            }
            if (!any_) { if (!seen && !neeDone) L += T * min(Environment(f, d), 60.0F); else if (first) L += T * Backdrop(f, o, d, screen); break; }
            float3 x = o + d * h.t; Material m = materials[h.material]; int kind = int(m.base.w + .5F); uint pid = h.prim == kNoPrim ? 17u : prims[h.prim].id;
            float3 lp = h.prim == kNoPrim ? x : ToLocal(prims[h.prim], x) + Unit(pid) * 9.0F, g = h.n, sm = h.smoothN;
            if (vox && h.prim != kNoPrim) { sm = FaceNormal(h.prim, x); if (dot(sm, d) >= -.02F) sm = g; }
            if (h.prim != kNoPrim && m.edge.w > 0 && (f.quality.x & 4)) sm = RoundEdges(h.prim, x, sm, m.edge.w);
            float3 n = ReliefNormal(m, h.prim, x, sm); if (dot(n, d) >= -.02F) n = dot(sm, d) < -.02F ? sm : g;
            if (!firstSet) { firstNormal = n; firstSet = true; }
            if (m.emit.x + m.emit.y + m.emit.z > 0) L += T * m.emit.xyz * (.55F + .45F * abs(dot(h.smoothN, d)));
            if (f.options.y > 0 && max(m.glow.x, max(m.glow.y, m.glow.z)) > 0) {
                float edge = 0; if (h.prim != kNoPrim) { Prim p = prims[h.prim]; edge = 1 - smoothstep(0.0F, .10F, FaceDistances(p, x - g * 1e-4F).y / p.halfW); }
                float facing = .45F + .55F * abs(dot(g, normalize(float3(.3F, .6F, .75F))));
                L += T * (m.glow.xyz * (f.options.y * facing * (.75F + .35F * Fbm(lp * 5, 3, pid))) + edge * m.glow.w * f.options.y * float3(.75F, .7F, 1.0F));
            }
            float stain = StainAmount(m, x);
            bool film = kind != 3 && Rnd() < stain, dust = !film && Dusty(m, lp);
            if (kind == 1 && !film && !dust) {
                albedoSet = true;
                odd = twoRays && (m.optic.x != 0 || m.pleo.w > 0) && Rnd() < .5F;
                if (colours && !split && m.optic.y > 0) { split = true; T *= CieRgb(wave); }
                Micro s = SampleMicro(h.prim, n, d, m.surface.x, m.optic.z); float n2 = MediumIor(m, h.prim, d), F = ClearDielectricFresnel(-dot(d, s.n), 1, n2); float3 tr;
                float pick = bounce < 2 && F < .95F ? clamp(F, .25F, .75F) : F; // send enough rays to the mirror side to see it cleanly
                if (Rnd() < pick || !ClearRefract(d, s.n, 1 / n2, tr)) { d = reflect(d, s.n); T *= F / pick * Keep(s, d); if (dot(d, g) <= 0) d = reflect(d, g); o = x + g * 2e-5F; }
                else { T *= (1 - F) / (1 - pick) * Keep(s, tr); d = tr; if (dot(d, g) >= 0) d = -g; o = x - g * 2e-5F; medium = h.prim; mediumMat = h.material + 1; }
                seen = false; neeDone = false; first = false; continue;
            }
            float3 color = SolidColor(m, h.material, h.prim, x, lp, h.painted); float rough = m.surface.x, soft = m.extra.x; if (h.prim != kNoPrim && prims[h.prim].flawCount > prims[h.prim].chipCount) { float3 s; color *= 1 - .75F * CrackLine(prims[h.prim], x, g, s); }
            if (film) { color = m.stain.xyz * (.6F + .8F * Unit(Pcg(pid))); kind = 0; } else if (dust) { color = DustColor(m); kind = 0; rough = .3F; }
            if (kind == 3) { bool flat_ = h.prim != kNoPrim && abs(dot(h.smoothN, prims[h.prim].axis)) > .8F; if (flat_) kind = 2; else { color = m.stain.xyz * (.5F + .9F * Unit(Hash3(int3(floor(x * 90)), 3u))); rough = .55F; kind = 0; } }
            if (!albedoSet) { firstAlbedo = saturate(color); albedoSet = true; }
            float3 facet; bool spark = kind != 1 && !film && !dust && SparkleFacet(m, lp, n, facet); if (spark && dot(facet, d) < -.05F) { n = facet; rough = .12F; }
            first = false; seen = false; o = x + g * 3e-5F;
            if (kind == 2) {
                Micro s = SampleMicro(h.prim, n, d, rough, m.optic.z); float c = saturate(-dot(d, s.n)); float nm = TarnishNm(m, x, h.prim); float comp = saturate(-dot(d, n));
                T *= (m.film.x > 0 ? FilmFresnel(color, m.edge.xyz, c, nm, m.film.y, int(f.quality.y)) : MetalFresnel(color, m.edge.xyz, c)) * (s.sharp ? 1.0F : GgxCompensation(color, comp, rough));
                d = reflect(d, s.n); T *= Keep(s, d); if (dot(d, g) <= 0) break; neeDone = false; continue;
            }
            float c0 = saturate(-dot(d, n)), F = ClearDielectricFresnel(c0, 1, m.zoneA.w) * m.surface.w * (spark ? 1 + m.extra.y : 1.0F), pick = min(.9F, max(F, .08F));
            if (Rnd() < pick) { Micro s = SampleMicro(h.prim, n, d, rough, m.optic.z); d = reflect(d, s.n); T *= min(F, 1.0F) / pick * Keep(s, d) * (s.sharp ? 1.0F : GgxCompensation(.05F, c0, rough)); if (dot(d, g) <= 0) break; neeDone = false; continue; }
            T *= (1 - min(F, 1.0F)) / (1 - pick); float3 l; float3 E = DirectLight(f, o, n, g, l);
            L += T * min(E * EonDiffuse(color, soft, saturate(dot(n, l)), c0, -dot(l, d)), 30.0F); L += T * color * f.ambient.xyz * .15F;
            float3 w = CosineDir(n); T *= EonDiffuse(color, soft, saturate(dot(n, w)), c0, -dot(w, d)) * kPi; d = w; if (dot(d, g) <= 0) break; neeDone = true; continue;
        }

        // Inside a crystal
        uint mi = mediumMat - 1; Material m = materials[mi]; Prim p; if (medium != kNoPrim) p = prims[medium]; else { p = (Prim)0; p.halfW = p.halfL = 1; p.u = float3(1, 0, 0); p.axis = float3(0, 1, 0); p.v = float3(0, 0, 1); p.tone = 1; }
        neeDone = false; seen = false; float3 en; float len; Hit other; bool blocked;
        if (vox) { blocked = VoxelTrace(f, o, d, mediumMat, 1e5F, other, entered); len = other.t; if (!blocked) break; en = -other.n; }
        else { len = ExitCrystal(medium, o, d, en); blocked = SceneTrace(o, d, len, int(mi), other); if (blocked) len = other.t; }
        float ev = len; int what = 0; float3 vn;
        if (m.veils.x > 0 && medium != kNoPrim) { float vt; if (VeilHit(m, p, o, d, len, vt, vn)) { ev = vt; what = 1; } }
        Flaw flaw; if (medium != kNoPrim && p.flawCount > p.chipCount) { float ft; float3 fn; if (FlawHit(p, o, d, ev, ft, fn, flaw)) { ev = ft; vn = fn; what = 3; } }
        if (m.cloud.x > 0) { float s = 0; for (int i = 0; i < 64; ++i) { s -= log(max(1e-7F, 1 - Rnd())) / m.cloud.x; if (s >= ev) break; if (Rnd() * m.cloud.x < Scattering(m, p, o + d * s)) { ev = s; what = 2; break; } } }
        { float j = Rnd(); int k = int(m.zoneB.w + .5F) == 0 ? 1 : 3; float3 a = 0; for (int i = 0; i < k; ++i) a += PathAbsorption(m, p, o + d * (ev * (i + j) / k), d); T *= exp(-a * (ev / k)); }
        if (m.needles.x > 0 && medium != kNoPrim) T *= NeedleShade(m, p, o, d, ev);
        float3 x = o + d * ev;
        if (what == 2) { d = SampleHenyeyGreenstein(d, m.optic.w, Rnd2()); o = x; if (twoRays && m.optic.x != 0) odd = Rnd() < .5F; continue; }
        if (what == 3) {
            if (dot(vn, d) > 0) vn = -vn; float c = saturate(-dot(d, vn)), ior = MediumIor(m, medium, d);
            if (flaw.kind == kCrack) { // a film of air: a mirror at a slant, almost clear when seen straight on
                Micro s = SampleMicro(medium, vn, d, .07F, 0); c = saturate(-dot(d, s.n)); float R = .06F + .94F * ClearDielectricFresnel(c, ior, 1);
                if (Rnd() < R) { d = reflect(d, s.n); T *= lerp(1.0F, Rainbow(1.7F * c + 1.5F * Noise((x - p.center) / flaw.r * 1.6F, flaw.seed)) * 1.35F, .45F); }
                o = x + d * 3e-5F;
            } else if (flaw.kind == kBubble) { if (Rnd() < ClearDielectricFresnel(c, ior, 1)) { d = reflect(d, vn); o = x + vn * 2e-5F; } else { ThroughBubble(ior, flaw.r, vn, x, d); o = x + d * 3e-5F; } }
            else { o = x + vn * 3e-5F; bool shiny = flaw.kind == kNeedle && Rnd() < .35F; T *= shiny ? lerp(GuestColor(m, flaw), 1.0F, .35F) : GuestColor(m, flaw); d = shiny ? reflect(d, vn) : CosineDir(vn); }
            continue;
        }
        if (what == 1) {
            if (dot(vn, d) > 0) vn = -vn; Micro s = SampleMicro(medium, vn, d, .28F, 0); float c = saturate(-dot(d, s.n)), R = saturate(m.veils.y * (.25F + 1.6F * ClearDielectricFresnel(c, m.zoneA.w, 1)));
            if (Rnd() < R) { d = reflect(d, s.n); if (m.needles.w > 0) T *= lerp(1.0F, Rainbow(2.0F * c + 1.2F * Noise(x * 6, 3u)) * 1.4F, m.needles.w); }
            o = x + d * 3e-5F; continue;
        }
        if (blocked && other.material != 0xFFFFFFFFu && (!vox || entered != 0) && materials[other.material].base.w != 1.0F) { // solid grain or host rock against the crystal
            if (vox) { mediumMat = 0; medium = kNoPrim; o = x + other.n * 2e-5F; continue; }
            Material q = materials[other.material]; float3 color = SolidColor(q, other.material, other.prim, x, other.prim == kNoPrim ? x : ToLocal(prims[other.prim], x), other.painted);
            if (int(q.base.w + .5F) == 2) { d = reflect(d, other.n); T *= q.film.x > 0 ? FilmFresnel(color, q.edge.xyz, .7F, TarnishNm(q, x, other.prim), q.film.y, int(f.quality.y)) : color; } else { T *= color; d = CosineDir(other.n); }
            o = x + other.n * 3e-5F; continue;
        }
        uint next = kNoPrim, nextMat = 0; float3 n = en;
        if (vox) { if (entered != 0) { next = entered & kNoPrim; nextMat = entered >> 24; } }
        else if (blocked) { next = other.prim; nextMat = other.material + 1; n = -other.n; }
        else { next = FindMedium(x + d * 3e-5F, medium, mi); if (next != kNoPrim) { nextMat = prims[next].material + 1; if (nextMat == mediumMat) { medium = next; o = x + d * 3e-5F; continue; } } }
        float n1 = MediumIor(m, medium, d), n2 = nextMat ? MediumIor(materials[nextMat - 1], next, d) : 1.0F; float3 g = -n, sm = g;
        if (vox && !nextMat && medium != kNoPrim) { sm = -FaceNormal(medium, x); if (dot(sm, d) >= -.02F) sm = g; }
        if (!nextMat && medium != kNoPrim && m.edge.w > 0 && (f.quality.x & 4)) sm = -RoundEdges(medium, x, -sm, m.edge.w);
        float3 sn = nextMat ? g : -ReliefNormal(m, medium, x, -sm); if (dot(sn, d) >= -.02F) sn = g;
        Micro s = SampleMicro(medium, sn, d, nextMat ? 0.0F : m.surface.x, m.optic.z); float F = ClearDielectricFresnel(-dot(d, s.n), n1, n2); float3 tr;
        if (Rnd() < F || !ClearRefract(d, s.n, n1 / n2, tr)) { d = reflect(d, s.n); T *= Keep(s, d); if (dot(d, g) <= 0) d = reflect(d, g); o = x + g * 2e-5F; }
        else {
            float stain = nextMat ? 0.0F : StainAmount(m, x);
            if (Rnd() < stain) { T *= m.stain.xyz; d = CosineDir(Rnd() < .5F ? g : n); if (dot(d, g) > 0) { o = x + g * 2e-5F; continue; } } else { d = tr; T *= Keep(s, d); if (dot(d, n) <= 0) d = n; }
            o = x + n * 2e-5F; medium = next; mediumMat = nextMat;
        }
    }
    return L;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    Frame f = frames[0]; uint2 px = uint2(id.x, id.y + f.tile.x); if (px.x >= f.image.x || px.y >= f.image.y || id.y >= f.tile.y) return;
    uint at = px.x + px.y * f.image.x; float3 sum = 0, plain = 0; float4 guide = 0;
    for (uint s = 0; s < f.image.w; ++s) {
        uint number = f.image.z + s; rngState = Pcg(at ^ Pcg(number * 7919u + f.tile.w));
        wave = 400.0F + 300.0F * frac(Unit(Pcg(at ^ 0xC0105u)) + float(number) * .6180339887F); // evenly spread over a pixel's samples
        float2 j = Rnd2(), t = 1 - sqrt(1 - abs(2 * j - 1)); t *= sign(j - .5F); // tent filter
        float2 q = (float2(px) + .5F + t * f.lens.z) / float2(f.image.xy) * 2 - 1;
        float3 d = f.forward.xyz + f.right.xyz * (q.x * f.eye.w * float(f.image.x) / float(f.image.y)) - f.up.xyz * (q.y * f.eye.w), o = f.eye.xyz;
        if (f.lens.x > 0) { float a = 2 * kPi * Rnd(), r = f.lens.x * sqrt(Rnd()); float3 e = f.right.xyz * (r * cos(a)) + f.up.xyz * (r * sin(a)); d = d * f.lens.y - e; o += e; }
        firstNormal = 0; firstSet = false; firstAlbedo = 1; albedoSet = false; float3 c = Radiance(f, o, normalize(d), float2(q.x, .5F - .5F * q.y)); if (any((asuint(c) & 0x7F800000u) == 0x7F800000u)) c = 0; if (any((asuint(firstNormal) & 0x7F800000u) == 0x7F800000u)) firstNormal = 0; // bit test: compilers may drop c != c
        c *= min(1.0F, f.lens.w / max(1e-4F, max(c.x, max(c.y, c.z)))); sum += c; float l = dot(c, float3(.30F, .55F, .15F)); guide += float4(firstNormal, l * l); plain += albedoSet ? firstAlbedo : saturate(c);
    }
    uint far = at + f.image.x * f.image.y; bool fresh = f.image.z == 0;
    image[at] = (fresh ? 0 : image[at]) + float4(sum, float(f.image.w)); image[far] = (fresh ? 0 : image[far]) + guide;
    uint third = far + f.image.x * f.image.y; image[third] = (fresh ? 0 : image[third]) + float4(plain, 0);
}
