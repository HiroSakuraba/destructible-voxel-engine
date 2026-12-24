// ============================================================================
// DVE-ProceduralGeology — Game preset, step 1: how open is each point? (MIT)
//
// Runs once when a specimen loads. For every mesh corner, every crystal and a grid on the table it
// measures which directions are open and the average colour of what blocks the rest. Nothing here
// depends on the lights, so lights may move afterwards.
// ============================================================================
#include "common/mineral_trace.hlsli"

struct BakePoint { float3 p; uint crystal; float3 n; float spread; };
[[vk::binding(8)]] StructuredBuffer<BakePoint> points;
[[vk::binding(9)]] RWStructuredBuffer<float4> baked; // open direction and share, then colour around

// 1 inside a solid crystal: that corner is buried and must stay dark
bool Buried(float3 x, uint except) {
    uint stack[40]; int sp = 0; uint n = 0;
    for (int guard = 0; guard < 4000; ++guard) {
        Node q = nodes[n]; bool into = all(x >= q.lo) && all(x <= q.hi);
        if (into && q.count == 0) { n = q.first; if (sp < 40) stack[sp++] = q.first + 1; continue; }
        if (into) for (uint i = 0; i < q.count; ++i) { uint r = refs[q.first + i]; if ((r & 0x80000000u) || r == except) continue; if (materials[prims[r].material].base.w != 1.0F && InsidePrim(r, x)) return true; }
        if (sp == 0) break; n = stack[--sp];
    }
    return false;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    Frame f = frames[0]; uint at = id.x + f.tile.x; if (at >= f.image.x || id.x >= f.tile.y) return;
    BakePoint q = points[at]; if (q.spread < 0) { baked[at * 2] = 0; baked[at * 2 + 1] = 0; return; }
    float3 t, b; Basis(q.n, t, b); bool round_ = q.spread > .5F; float lift = f.grid.w ? f.gridBox.w : 2e-4F; float3 o = round_ ? q.p : q.p + q.n * lift;
    if (!round_ && Buried(o, q.crystal)) { baked[at * 2] = float4(q.n * .02F, .02F); baked[at * 2 + 1] = 0; return; }
    float3 open = 0, around = 0; float share = 0, shut = 0; const uint count = 96; float turn = Unit(Pcg(at));
    for (uint i = 0; i < count; ++i) {
        float u = (float(i) + .5F) / float(count), a = 2 * kPi * frac(float(i) * .6180339887F + turn); float3 d;
        if (round_) { float z = 1 - 2 * u, r = sqrt(1 - z * z); d = float3(r * cos(a), z, r * sin(a)); }
        else { float r = sqrt(u); d = normalize(t * (r * cos(a)) + b * (r * sin(a)) + q.n * sqrt(1 - u)); }
        Hit h; float w = 1;
        if (SceneTrace(o, d, 1e5F, -1, h)) { Material m = materials[h.material]; w = m.base.w == 1.0F ? .25F : 0.0F; around += SolidColor(m, h.material, h.prim, o + d * h.t, 0, h.painted) * (1 - w); shut += 1 - w; }
        else if (f.options.x > 0 && d.y < 0 && o.y > f.ambient.w) w = .3F; // dark table
        open += d * w; share += w;
    }
    baked[at * 2] = float4(open / float(count), share / float(count)); baked[at * 2 + 1] = float4(around / max(shut, 1e-3F), shut / float(count));
}
