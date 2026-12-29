#ifndef DVE_WORN_SURFACE_HLSLI
#define DVE_WORN_SURFACE_HLSLI
// Scratches, flakes, wax and the rest (dve/surface_wear.hpp) at the point a pixel shows. Needs common/surface_tables.hlsli before it.
#define DVE_WEAR_LOOP [loop]
#include "paint_wear.hlsli"
static PaintWear gWear;
static WearSkin gWearSkin;
static float2 gWearAt = 0.0F.xx;
static float gWearBlur = 0.0F;
static float3 gWearU = 0.0F.xxx, gWearV = 0.0F.xxx;
void LoadWear(uint at) {
    const float4 a = FrameFloat(at), b = FrameFloat(at + 1u), c = FrameFloat(at + 2u), d = FrameFloat(at + 3u), e = FrameFloat(at + 4u), f = FrameFloat(at + 5u), g = FrameFloat(at + 6u), h = FrameFloat(at + 7u), i = FrameFloat(at + 8u);
    gWear.amount = a.x; gWear.spacing = a.y; gWear.length = a.z; gWear.width = a.w;
    gWear.direction = b.x; gWear.spread = b.y; gWear.second = b.z; gWear.secondTurn = b.w;
    gWear.curve = c.x; gWear.wander = c.y; gWear.patches = c.z; gWear.patchSize = c.w;
    gWear.haze = d.x; gWear.deep = d.y; gWear.rainbow = d.z; gWear.seed = d.w;
    gWear.flakes = e.x; gWear.flakeSize = e.y; gWear.flakeTilt = e.z; gWear.flakeHue = e.w;
    gWear.wax = f.x; gWear.streaks = f.y; gWear.coatRoughness = f.z; gWear.layered = f.w;
    gWear.pits = g.x; gWear.pitSize = g.y; gWear.runs = g.z; gWear.prints = g.w;
    gWear.scrapes = h.x; gWear.gouges = h.y; gWear.tarnish = h.z; gWear.grain = h.w;
    gWear.lines = i.x; gWear.whiten = i.y; gWear.leather = i.z; gWear.leatherSize = i.w;
}
DVE_NOINLINE float3 WornLight(float3 N, float3 V, float3 L, float3 base, float metallic, float coat) {
    const float nl = saturate(dot(N, L));
    if (nl <= 0.0F) return 0.0F.xxx;
    const float3 H = normalize(V + L);
    const float hn = max(dot(H, N), 0.05F);
    const float3 u = normalize(gWearU - N * dot(N, gWearU)), v = normalize(gWearV - N * dot(N, gWearV));
    return WearLight(gWear, gWearSkin, gWearAt, float2(dot(H, u), dot(H, v)) / hn, gWearBlur, base, metallic, coat, saturate(dot(N, V)), nl, saturate(dot(V, H)));
}
// Where on the thing: its own space, the turn of that space, the way its face looks
void PlaceWear(float3 at, float3x3 turn, float3 face, float chance, float blur) {
    const int facing = WearFacing(mul(transpose(turn), face), chance);
    gWearBlur = blur;
    gWearAt = facing == 0 ? at.zy : facing == 1 ? at.xz : at.xy;
    gWearU = mul(turn, facing == 0 ? float3(0, 0, 1) : float3(1, 0, 0));
    gWearV = mul(turn, facing == 1 ? float3(0, 0, 1) : float3(0, 1, 0));
#ifdef DVE_EFFECTS_WEAR   // lamps only add to what the material pass drew: of the skin they need the grease alone
    gWearSkin.white = gWearSkin.dull = gWearSkin.dark = gWearSkin.leanX = gWearSkin.leanY = 0.0F;
    gWearSkin.grease = gWear.prints > 0.0F ? WearPrints(gWear, gWearAt, gWearBlur, uint(gWear.seed) * 131u + 17u) : 0.0F;
#else
    gWearSkin = WearOf(gWear, gWearAt, gWearBlur);
#endif
}
#endif
