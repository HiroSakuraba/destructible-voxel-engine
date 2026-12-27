// Ray-traced shadows: rays through the exact triangles on the card's ray hardware, for the sun, the first lamp and a
// standing black light. Red, green, blue: what is left of each. Soft where the light is large and the thing far from it.
#include "common/player_screen_geometry.hlsli"
DVE_LIVE_BIND(2,0) cbuffer PlayerRayShadowConstants : register(b2) {
    float4 gRays;        // x rays for each pixel and light, y longest ray (m)
    float4 gLights[3];   // xyz towards the sun, or where the lamp stands; w tangent of the sun's radius, or metres; below 0: not asked
};
DVE_LIVE_BIND(3,0) RaytracingAccelerationStructure gScene : register(t2);
DVE_LIVE_BIND(4,0) StructuredBuffer<uint> gHoles : register(t3); // [thing]: where its triangles start, 0 without holes; a triangle: three corners as halves, its picture or 0; a picture: width, height, bits

bool Solid(uint thing, uint triangle_, float2 where) {
    const uint first = gHoles[thing]; if (first == 0u) return true;
    const uint at = first + 4u * triangle_, picture = gHoles[at + 3u]; if (picture == 0u) return true;
    const uint3 packed = uint3(gHoles[at], gHoles[at + 1u], gHoles[at + 2u]);
    float2 uv = (1.0F - where.x - where.y) * float2(f16tof32(packed.x), f16tof32(packed.x >> 16)) + where.x * float2(f16tof32(packed.y), f16tof32(packed.y >> 16)) + where.y * float2(f16tof32(packed.z), f16tof32(packed.z >> 16));
    const uint2 size = uint2(gHoles[picture], gHoles[picture + 1u]); const uint2 texel = min(uint2(frac(uv) * float2(size)), size - 1u);
    const uint bit_ = texel.y * size.x + texel.x; return (gHoles[picture + 2u + (bit_ >> 5u)] >> (bit_ & 31u) & 1u) != 0u;
}

bool Blocked(float3 from, float3 way, float reach, float near) {
    // Where a rock or a trunk gives way to its next level of detail, both are on the screen, and what is seen may lie a little under
    // the skin of the other: close by, the inside of such a thing (its top bit) casts nothing.
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q; RayDesc ray; ray.Origin = from; ray.Direction = way; ray.TMin = 0.0F; ray.TMax = min(near, reach);
    q.TraceRayInline(gScene, RAY_FLAG_FORCE_NON_OPAQUE, 0xFFu, ray);
    while (q.Proceed()) if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
        const uint id = q.CandidateInstanceID();
        if ((id & 0x800000u) != 0u ? q.CandidateTriangleFrontFace() : Solid(id, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) q.CommitNonOpaqueTriangleHit();
    }
    if (q.CommittedStatus() != COMMITTED_NOTHING) return true;
    if (reach <= near) return false;
    ray.TMin = near; ray.TMax = reach;
    q.TraceRayInline(gScene, RAY_FLAG_NONE, 0xFFu, ray);
    while (q.Proceed()) if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && Solid(q.CandidateInstanceID() & 0x7FFFFFu, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) q.CommitNonOpaqueTriangleHit();
    return q.CommittedStatus() != COMMITTED_NOTHING;
}

float4 main(float4 position : SV_Position) : SV_Target0 {
    float3 p, n; const int2 pixel = int2(position.xy); if (!SurfaceAtPixel(pixel, p, n)) return 1.0F;
    const float seen = length(p - gCameraPosition.xyz), off = 0.0015F + 0.0005F * seen, near = 0.05F + 0.02F * seen; const uint rays = max((uint)gRays.x, 1u);
    const float turn = 6.2831853F * frac(52.9829189F * frac(dot(float2(pixel), float2(0.06711056F, 0.00583715F))) + 0.61803399F * float(asuint(gPreviousCamera.w) & 63u));
    float3 left = 1.0F;
    [loop] for (uint light = 0u; light < 3u; ++light) {
        const float4 l = gLights[light]; if (l.w < 0.0F) continue;
        const bool sun = light == 0u; const float3 to = sun ? l.xyz : l.xyz - p; const float away = sun ? gRays.y : max(length(to), 1.0e-3F); const float3 way = sun ? l.xyz : to / away;
        const float3 from = p + n * (dot(n, way) < 0.0F ? -off : off); // the far side of a leaf is lit through it
        const float3 side = normalize(abs(way.y) < 0.9F ? cross(way, float3(0.0F, 1.0F, 0.0F)) : cross(way, float3(1.0F, 0.0F, 0.0F))), up = cross(side, way);
        const uint count = l.w > 1.0e-5F ? rays : 1u; uint dark = 0u;
        [loop] for (uint i = 0u; i < count; ++i) {
            const float angle = turn + 2.3999632F * float(i), far = l.w * sqrt((float(i) + 0.5F) / float(count)); const float3 aside = (side * cos(angle) + up * sin(angle)) * (count > 1u ? far : 0.0F);
            const float3 aim = sun ? way + aside : l.xyz + aside - from; const float reach = sun ? gRays.y : length(aim) - 0.004F;
            if (reach > 0.0F && Blocked(from, normalize(aim), reach, near)) ++dark;
        }
        left[light] = 1.0F - float(dark) / float(count);
    }
    return float4(left, 1.0F);
}
