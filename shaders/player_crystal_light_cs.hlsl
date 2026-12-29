// Light that clear crystals throw on what lies below them, for dve_player.
//
// Each run sends one light (the sun or a lamp) through one specimen as a fine grid of rays. They are bent at the true
// faces, take on the colour of the stone, are mirrored inside and leave again; where they meet the level the specimen
// stands on they are added up in a square of texels. Red, green and blue go their own ways, so that stones with much
// dispersion throw rainbows. common/crystal_light.hlsli reads the squares.
#define DVE_CRYSTAL_RELIEF
#include "crystal/common/mineral_trace.hlsli"
#include "common/live_bindings.hlsli"

DVE_LIVE_BIND(0,1) cbuffer CrystalLightConstants : register(b0) {
    float4 gWorldRow[3];     // specimen -> world
    float4 gSpecimenRow[3];  // world -> specimen
    float4 gFrom;            // towards the sun, or where the lamp stands; w the sun's radius as a tangent, or the lamp's in metres
    float4 gMiddle;          // of the specimen; w 1: a lamp
    float4 gAcross, gUpward; // half the patch of light sent, seen from the light; gAcross.w what one ray brings to a texel, gUpward.w metres per specimen unit
    float4 gLevel;           // height, corner x, corner z, 0
    float4 gAxis;            // direction of the square's first side (x, z), 1 / length of both sides
    uint4  gWork;            // first word of the square, its texels a side, rays a side, 0: empty it 1: light it
    uint4  gCounts;            // reflections followed, crystals in the specimen
};
DVE_LIVE_BIND(1,1) RWStructuredBuffer<uint> gLight : register(u0); // three words a texel, 65536 = as bright as without the crystal

float3 WorldPoint(float3 p) { const float4 q = float4(p, 1.0F); return float3(dot(gWorldRow[0], q), dot(gWorldRow[1], q), dot(gWorldRow[2], q)); }
float3 WorldWay(float3 v) { return normalize(float3(dot(gWorldRow[0].xyz, v), dot(gWorldRow[1].xyz, v), dot(gWorldRow[2].xyz, v))); }
float3 SpecimenPoint(float3 p) { const float4 q = float4(p, 1.0F); return float3(dot(gSpecimenRow[0], q), dot(gSpecimenRow[1], q), dot(gSpecimenRow[2], q)); }
float3 SpecimenWay(float3 v) { return normalize(float3(dot(gSpecimenRow[0].xyz, v), dot(gSpecimenRow[1].xyz, v), dot(gSpecimenRow[2].xyz, v))); }
static uint gState;
float Chance() { gState = Pcg(gState); return Unit(gState); }

void Add(int2 at, float3 light) {
    if (any(at < 0) || any(at >= int(gWork.y))) return;
    const uint first = gWork.x + 3u * (uint(at.y) * gWork.y + uint(at.x)); const uint3 much = uint3(clamp(light * 65536.0F + 0.5F, 0.0F, 4.0e6F));
    if (much.r > 0u) InterlockedAdd(gLight[first], much.r); if (much.g > 0u) InterlockedAdd(gLight[first + 1u], much.g); if (much.b > 0u) InterlockedAdd(gLight[first + 2u], much.b);
}
// Light that leaves the specimen at x (in the specimen) and falls down on the level
void Fall(float3 x, float3 d, float3 light) {
    const float3 way = WorldWay(d); if (way.y > -0.03F) return; const float3 from = WorldPoint(x); const float t = max(from.y - gLevel.x, 0.0F) / -way.y;
    const float2 on = from.xz + way.xz * t - gLevel.yz; const float2 uv = float2(dot(on, gAxis.xy), dot(on, float2(-gAxis.y, gAxis.x))) * gAxis.zw; if (any(uv < 0.0F) || any(uv >= 1.0F)) return;
    const float2 s = uv * float(gWork.y) - 0.5F, f = frac(s); const int2 at = int2(floor(s)); light *= gAcross.w;
    Add(at, light * (1.0F - f.x) * (1.0F - f.y)); Add(at + int2(1, 0), light * f.x * (1.0F - f.y)); Add(at + int2(0, 1), light * (1.0F - f.x) * f.y); Add(at + int2(1, 1), light * f.x * f.y);
}
// Colours of a wavelength; over 420..680 nm they add up to white
float3 ColorOf(float nm) { return saturate(1.0F - abs(nm - float3(630.0F, 548.0F, 462.0F)) / float3(58.0F, 54.0F, 50.0F)) * float3(4.62F, 4.81F, 5.35F); }

float3 Swallowed(Material m, uint i, float3 o, float3 v, float len) {
    const Prim c = prims[i]; const float along = dot(v, c.axis); const float3 two = m.pleo.w > 0 ? 1 - (1 - along * along) * .5F * (1 - m.pleo.xyz) : 1.0F;
    if (int(m.zoneB.w + .5F) == 0) return m.zoneA.xyz * c.tone * two;
    return (Absorption(m, c, o + v * (len * .2F)) + Absorption(m, c, o + v * (len * .5F)) + Absorption(m, c, o + v * (len * .8F))) * (two / 3.0F);
}

// The next thing on the way. Thin sheets that let light through (a slice of fruit; their index is below 0) colour it and spread it a little
bool Meet(inout float3 o, inout float3 d, inout float3 light, inout bool crossed, out Hit h) {
    [loop] for (int k = 0; k < 3; ++k) {
        if (!SceneTrace(o, d, 1e9F, -1, h)) return false; if (h.prim == kNoPrim || materials[h.material].zoneA.w >= 0 || int(materials[h.material].base.w + .5F) == 1) return true;
        float3 n; const float3 x = o + d * h.t; const float len = ExitCrystal(h.prim, x + d * 3e-5F, d, n); light *= materials[h.material].base.xyz; crossed = true;
        const float z = 2 * Chance() - 1, a = 6.2831853F * Chance(), r = sqrt(max(0, 1 - z * z)); o = x + d * (len + 1e-3F); d = normalize(d + .16F * float3(r * cos(a), r * sin(a), z));
    }
    return true;
}
// The rim of a plate that throws a picture is ground: light that goes through it is lost for the picture
bool OnRim(uint prim, float3 n) {
#ifdef DVE_CRYSTAL_RELIEF
    return prims[prim].dome < 0 && abs(dot(n, prims[prim].axis)) < .5F;
#else
    return false;
#endif
}
void Send(float3 o, float3 d, float nm, float3 light) {
    Hit h; bool crossed = false; if (!Meet(o, d, light, crossed, h)) { if (crossed) Fall(o, d, light); return; } if (h.prim == kNoPrim || int(materials[h.material].base.w + .5F) != 1 || OnRim(h.prim, h.n)) return;
    uint cur = h.prim; Material m = materials[h.material]; float ior = DispersedIor(m.zoneA.w, m.optic.y, nm); float3 x = o + d * h.t, v;
    const float glance = ClearDielectricFresnel(-dot(d, h.n), 1, ior);
    { Hit g; const float3 r = reflect(d, h.n); if (glance > .01F && !((gCounts.y > 1u || prims[cur].chipCount > 0u) && SceneTrace(x + r * 1e-3F, r, 1e9F, -1, g))) Fall(x, r, light * glance); }
    if (!ClearRefract(d, h.n, 1 / ior, v)) return;
    light *= 1 - glance;
    [loop] for (uint bounce = 0u; bounce < gCounts.x; ++bounce) {
        float3 n; x += v * 3e-5F; float len = ExitCrystal(cur, x, v, n); const float cloud = Scattering(m, prims[cur], x + v * (.5F * len));
        // A cloud in the stone sends light on in new directions, most of it forward
        if (cloud > 0) { const float far = -log(max(1 - Chance(), 1e-6F)) / (.45F * cloud); if (far < len) { light *= exp(-Swallowed(m, cur, x, v, far) * far); x += v * far; const float z = 2 * Chance() - 1, a = 6.2831853F * Chance(), r = sqrt(max(0, 1 - z * z)); v = normalize(v * .9F + float3(r * cos(a), r * sin(a), z)); continue; } }
        light *= exp(-Swallowed(m, cur, x, v, len) * len); if (max(light.r, max(light.g, light.b)) < 2e-3F) return;
        x += v * len; if (OnRim(cur, n)) return;
        if (gCounts.y > 1u) { // crystals of one mineral that have grown together have no wall between them
            const uint next = FindMedium(x + v * 1e-3F, cur, prims[cur].material); if (next != kNoPrim && prims[next].material == prims[cur].material) { cur = next; continue; }
        }
        float3 out_; const bool leaves = ClearRefract(v, -n, ior, out_); const float back = leaves ? ClearDielectricFresnel(dot(v, n), ior, 1) : 1;
        if (leaves) {
            Hit g; float3 from = x + out_ * 1e-3F, on_ = light * (1 - back); bool sheet = false; if ((gCounts.y > 1u || prims[cur].chipCount > 0u) && Meet(from, out_, on_, sheet, g)) {
                if (g.prim != kNoPrim && int(materials[g.material].base.w + .5F) == 1 && back < .5F) { // on through the neighbour
                    x = from + out_ * g.t; cur = g.prim; m = materials[g.material]; ior = DispersedIor(m.zoneA.w, m.optic.y, nm);
                    light = on_ * (1 - ClearDielectricFresnel(-dot(out_, g.n), 1, ior)); if (!ClearRefract(out_, g.n, 1 / ior, v)) return; continue;
                }
            } else Fall(from, out_, on_);
        }
        light *= back; v = reflect(v, n);
    }
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (gWork.w == 0u) { if (all(id.xy < gWork.y)) { const uint at = gWork.x + 3u * (id.y * gWork.y + id.x); gLight[at] = 0u; gLight[at + 1u] = 0u; gLight[at + 2u] = 0u; } return; }
    if (any(id.xy >= gWork.z)) return;
    gState = Pcg(id.x * 1973u + id.y * 9277u + 26699u);
    const float2 where = (float2(id.xy) + float2(Chance(), Chance())) / float(gWork.z) * 2.0F - 1.0F;
    const float3 target = gMiddle.xyz + gAcross.xyz * where.x + gUpward.xyz * where.y; const float a = 6.2831853F * Chance(), r = sqrt(Chance()) * gFrom.w;
    const float3 side = normalize(gAcross.xyz), up = normalize(gUpward.xyz), aside = (side * cos(a) + up * sin(a)) * r;
    const float3 way = gMiddle.w > .5F ? normalize(target - gFrom.xyz - aside) : normalize(-gFrom.xyz - aside); const float back = gMiddle.w > .5F ? min(distance(target, gFrom.xyz), 4.0F * (length(gAcross.xyz) + length(gUpward.xyz))) : 4.0F * (length(gAcross.xyz) + length(gUpward.xyz));
    const float3 o = SpecimenPoint(target - way * back), d = SpecimenWay(way); const float u = frac(52.9829189F * frac(dot(float2(id.xy), float2(0.06711056F, 0.00583715F))));
    [loop] for (uint k = 0u; k < 3u; ++k) { const float nm = 420.0F + (float(k) + u) * 86.6667F; Send(o, d, nm, ColorOf(nm) / 3.0F); }
}
