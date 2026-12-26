#ifndef DVE_VIRTUAL_LOOK_HLSLI
#define DVE_VIRTUAL_LOOK_HLSLI
#include "virtual_shadow.hlsli"
// The finest page from `level` on that is there: where to read, and its level
bool VirtualFind(uint level, float2 side, out float2 at, out uint found) {
    at = 0.0F.xx; found = level;
    [loop] for (uint l = level; l < (uint)gVirtualView.y; ++l) {
        float2 spot; if (!VirtualSpot(l, side, spot)) continue;
        const uint entry = gVirtualTable[VirtualEntry(l, spot)]; if (entry == 0u) continue;
        const uint across = (uint)gVirtualRight.w; const float2 page = float2((entry - 1u) % across, (entry - 1u) / across);
        at = (page + clamp(frac(spot), 0.5F / kVirtualTexels, 1.0F - 0.5F / kVirtualTexels)) * kVirtualTexels; found = l; return true;
    }
    return false;
}
// What is left of the sun at p, whose surface looks along n
float VirtualShadow(float3 p, float3 n, float jitter) {
    if (dot(n, gVirtualForward.xyz) > 0.0F) n = -n; // a leaf lit from behind is not in its own shadow
    float3 r = p - gCameraPosition.xyz; const uint level = VirtualLevel(length(r), jitter), coarse = VirtualCoarse(level);
    const float texel = gVirtualPlace[level].z / kVirtualTexels; r += n * (1.5F * texel);
    const float3 s = VirtualSide(r), v = VirtualSide(n); const float away = s.z + gVirtualLight.z - 0.0005F - texel, turn = 6.2831853F * jitter;
    const float2 lean = v.xy / min(v.z, -0.05F); // how the surface itself falls away beside the point
    const uint taps = max((uint)gVirtualLight.y, 4u); const float size = gVirtualLight.x; float2 at; uint found;
    float spread = 1.25F * texel;
    if (size > 0.0F) {
        const float reach = max(VirtualSearch(level), 2.0F * texel); float sum = 0.0F, count = 0.0F;
        [loop] for (uint i = 0u; i < taps; ++i) { // close to the middle more often: near blockers are only there
            const float u = (float(i) + 0.5F) / float(taps), wide = reach * u * u, a = turn + 2.3999632F * float(i); const float2 off = float2(cos(a), sin(a)) * wide;
            if (!VirtualFind(wide < 24.0F * texel ? level : coarse, s.xy + off, at, found)) continue;
            const int3 t = int3(int2(at), 0); const float metres = min(gVirtualStill.Load(t), gVirtualMoving.Load(t)) * gVirtualLight.w;
            const float own = gVirtualPlace[found].z / kVirtualTexels, there = away - clamp(dot(off, lean), -3.0F * wide, 3.0F * wide) - 2.0F * (own - texel);
            if (metres < there && wide <= size * (there - metres) + 2.0F * own) { sum += metres; count += 1.0F; }
        }
        if (count > 0.5F) spread = clamp(size * (away - sum / count), spread, reach); // else the narrow blur finds what the search missed
    }
    float lit = 0.0F; const uint from = spread < 32.0F * texel ? level : coarse; const float2 whole = 1.0F / (float2(gVirtualRight.w, gVirtualDown.w) * kVirtualTexels);
    [loop] for (uint k = 0u; k < taps; ++k) {
        const float wide = spread * sqrt((float(k) + 0.5F) / float(taps)), a = turn + 1.1F + 2.3999632F * float(k); const float2 off = float2(cos(a), sin(a)) * wide;
        if (!VirtualFind(from, s.xy + off, at, found)) { lit += 1.0F; continue; }
        const float own = gVirtualPlace[found].z / kVirtualTexels, depth = (away - clamp(dot(off, lean), -3.0F * wide, 3.0F * wide) - 2.0F * (own - texel)) / gVirtualLight.w;
        lit += depth >= 1.0F ? 1.0F : min(gVirtualStill.SampleCmpLevelZero(gVirtualStillSampler, at * whole, depth), gVirtualMoving.SampleCmpLevelZero(gVirtualMovingSampler, at * whole, depth));
    }
    return lit / float(taps);
}
#endif
