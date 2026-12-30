// Real GPU compute executor for dve::VfxGpuFramePlan (include/dve/vfx_particle_graph.hpp).
// One shader covers all 7 passes selected via gParams.passKind:
//   0 ResetCounters      - zeros alive/spawn/event counters
//   1 Spawn              - initializes up to spawnCount dead particle slots
//   2 Update             - integrates position/velocity/age and kills expired particles
//   3 BuildEvents        - emits death events into gEvents when age >= lifetime
//   4 Compact            - compacts alive particle indices into gAliveIndices
//   5 Sort               - back-to-front bitonic/insertion pass placeholder on gAliveIndices
//   6 BuildIndirectDraw  - writes DrawIndexedIndirect / DrawIndirect args (6 verts * alive)
//
// Bindings (set 0):
//   b0 : VfxConstants
//   u0 : RWStructuredBuffer<VfxParticleGpu>   gParticles
//   u1 : RWStructuredBuffer<uint>             gCounters  [0=alive, 1=spawned, 2=events, 3=compact]
//   u2 : RWStructuredBuffer<uint>             gAliveIndices
//   u3 : RWStructuredBuffer<uint4>            gEvents    (xyz=position, w=flags)
//   u4 : RWStructuredBuffer<uint>             gIndirectArgs (vertexCount=6, instanceCount=alive, 0, 0)

#include "common/live_bindings.hlsli"

struct VfxParticleGpu {
    float4 positionAge;      // xyz=position, w=age
    float4 velocityLifetime; // xyz=velocity, w=lifetime
    float4 colorSize;        // rgb=color, a=size
    uint4 flagsSeed;         // x=alive(0/1), y=seed, z=reserved, w=reserved
};

DVE_LIVE_BIND(0,0) cbuffer VfxConstants : register(b0) {
    uint gPassKind;
    uint gCapacity;
    uint gSpawnCount;
    float gDeltaSeconds;

    float4 gOriginRadius;    // xyz=spawn origin, w=spawn radius
    float4 gVelocitySpread;  // xyz=initial velocity, w=speed spread
    float4 gGravityDrag;     // xyz=gravity, w=linear drag
    float4 gCameraPosition;  // xyz=camera world pos, w=lifetime seconds
    uint gFrameSeed;
    uint gEventCapacity;
    float gParticleSize;
    uint gSortCount;
};

DVE_LIVE_BIND(1,0) RWStructuredBuffer<VfxParticleGpu> gParticles : register(u0);
DVE_LIVE_BIND(2,0) RWStructuredBuffer<uint> gCounters : register(u1);
DVE_LIVE_BIND(3,0) RWStructuredBuffer<uint> gAliveIndices : register(u2);
DVE_LIVE_BIND(4,0) RWStructuredBuffer<uint4> gEvents : register(u3);
DVE_LIVE_BIND(5,0) RWStructuredBuffer<uint> gIndirectArgs : register(u4);

uint HashUint(uint x) {
    x ^= x >> 16u;
    x *= 0x7FEB352Du;
    x ^= x >> 15u;
    x *= 0x846CA68Bu;
    x ^= x >> 16u;
    return x;
}

float Rand01(inout uint state) {
    state = HashUint(state);
    return float(state & 0x00FFFFFFu) * (1.0F / 16777216.0F);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x;

    if (gPassKind == 0u) {
        if (i == 0u) {
            gCounters[0] = 0u; // alive
            gCounters[1] = 0u; // spawned
            gCounters[2] = 0u; // events
            gCounters[3] = 0u; // compacted
        }
        return;
    }

    if (gPassKind == 1u) {
        if (gSpawnCount == 0u || i >= gCapacity) return;
        if (gParticles[i].flagsSeed.x != 0u) return;
        uint slot = 0u;
        InterlockedAdd(gCounters[1], 1u, slot);
        if (slot >= gSpawnCount) return;

        uint rng = HashUint(i ^ (gFrameSeed * 0x9E3779B9u) ^ 0xA511E9B3u);
        const float r1 = Rand01(rng) * 2.0F - 1.0F;
        const float r2 = Rand01(rng) * 2.0F - 1.0F;
        const float r3 = Rand01(rng) * 2.0F - 1.0F;
        const float rad = max(gOriginRadius.w, 0.0F);
        const float spread = gVelocitySpread.w;

        VfxParticleGpu p;
        p.positionAge = float4(gOriginRadius.xyz + float3(r1, r2, r3) * rad, 0.0F);
        p.velocityLifetime = float4(
            gVelocitySpread.xyz + float3(Rand01(rng) - 0.5F, Rand01(rng) - 0.5F, Rand01(rng) - 0.5F) * (2.0F * spread),
            max(gCameraPosition.w, 0.05F));
        p.colorSize = float4(1.0F, 0.85F, 0.65F, max(gParticleSize, 0.01F));
        p.flagsSeed = uint4(1u, rng, 0u, 0u);
        gParticles[i] = p;
        return;
    }

    if (gPassKind == 2u) {
        if (i >= gCapacity) return;
        VfxParticleGpu p = gParticles[i];
        if (p.flagsSeed.x == 0u) return;
        const float dt = max(gDeltaSeconds, 0.0F);
        const float age = p.positionAge.w + dt;
        if (age >= p.velocityLifetime.w) {
            p.positionAge.w = age;
            p.flagsSeed.x = 2u; // dying this frame (seen by BuildEvents)
            gParticles[i] = p;
            return;
        }
        float3 vel = p.velocityLifetime.xyz + gGravityDrag.xyz * dt;
        vel *= max(0.0F, 1.0F - gGravityDrag.w * dt);
        p.positionAge = float4(p.positionAge.xyz + vel * dt, age);
        p.velocityLifetime.xyz = vel;
        gParticles[i] = p;
        InterlockedAdd(gCounters[0], 1u);
        return;
    }

    if (gPassKind == 3u) {
        if (i >= gCapacity) return;
        VfxParticleGpu p = gParticles[i];
        if (p.flagsSeed.x != 2u) return;
        p.flagsSeed.x = 0u;
        gParticles[i] = p;
        uint ev = 0u;
        InterlockedAdd(gCounters[2], 1u, ev);
        if (ev < gEventCapacity) {
            gEvents[ev] = uint4(asuint(p.positionAge.x), asuint(p.positionAge.y), asuint(p.positionAge.z), 1u);
        }
        return;
    }

    if (gPassKind == 4u) {
        if (i >= gCapacity) return;
        if (gParticles[i].flagsSeed.x != 1u) return;
        uint dst = 0u;
        InterlockedAdd(gCounters[3], 1u, dst);
        if (dst < gCapacity) gAliveIndices[dst] = i;
        return;
    }

    if (gPassKind == 5u) {
        // Single-group deterministic distance sort (back-to-front) over the compacted list for bounded effects.
        if (i != 0u) return;
        const uint count = min(gCounters[3], gSortCount);
        const float3 cam = gCameraPosition.xyz;
        [loop] for (uint a = 0u; a < count; ++a) {
            uint best = a;
            const uint idxA = gAliveIndices[a];
            const float3 da = gParticles[idxA].positionAge.xyz - cam;
            float bestDist = dot(da, da);
            [loop] for (uint b = a + 1u; b < count; ++b) {
                const uint idxB = gAliveIndices[b];
                const float3 db = gParticles[idxB].positionAge.xyz - cam;
                const float distB = dot(db, db);
                if (distB > bestDist) {
                    bestDist = distB;
                    best = b;
                }
            }
            if (best != a) {
                const uint tmp = gAliveIndices[a];
                gAliveIndices[a] = gAliveIndices[best];
                gAliveIndices[best] = tmp;
            }
        }
        return;
    }

    if (gPassKind == 6u) {
        if (i == 0u) {
            gIndirectArgs[0] = 6u;           // quad vertex count
            gIndirectArgs[1] = gCounters[3]; // instance count = compacted alive particles
            gIndirectArgs[2] = 0u;
            gIndirectArgs[3] = 0u;
        }
    }
}
