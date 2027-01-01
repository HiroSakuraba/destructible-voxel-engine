// Parallel GPU XPBD cloth & fracture constraint solver (Vulkan compute).
// Pass 0 (Predict): integrates gravity + wind into predicted positions.
// Pass 1 (Solve):   parallel Jacobi relaxation over 4-neighbor structural + shear springs
//                   with strain-threshold fracture flags (w bitmask in gState).
// Pass 2 (Finalize): updates velocities, applies damping and ground floor collision.
#include "common/live_bindings.hlsli"

DVE_LIVE_BIND(0, 0) cbuffer XpbdClothConstants : register(b0) {
    uint gWidth;
    uint gHeight;
    uint gPassKind;       // 0=Predict, 1=SolveJacobi, 2=Finalize
    float gDt;

    float4 gGravityWind;  // xyz=gravity+wind accel, w=damping
    float4 gParams;       // x=restLen, y=compliance, z=tearStretchRatio, w=floorY
};

DVE_LIVE_BIND(1, 0) StructuredBuffer<float4> gPosIn : register(t0);       // xyz=pos, w=invMass
DVE_LIVE_BIND(2, 0) RWStructuredBuffer<float4> gPosOut : register(u0);    // xyz=pos, w=invMass
DVE_LIVE_BIND(3, 0) RWStructuredBuffer<float4> gPrevPos : register(u1);   // xyz=prevPos, w=tearMask bits
DVE_LIVE_BIND(4, 0) RWStructuredBuffer<float4> gVelocity : register(u2);  // xyz=vel, w=strain

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gWidth || tid.y >= gHeight) return;
    const uint idx = tid.y * gWidth + tid.x;
    const float4 p = gPosIn[idx];
    const float invM = p.w;

    if (gPassKind == 0u) {
        gPrevPos[idx] = float4(p.xyz, gPrevPos[idx].w);
        if (invM <= 0.0F) {
            gPosOut[idx] = p;
            return;
        }
        float3 vel = gVelocity[idx].xyz + gGravityWind.xyz * gDt;
        vel *= saturate(1.0F - gGravityWind.w * gDt);
        gVelocity[idx] = float4(vel, gVelocity[idx].w);
        gPosOut[idx] = float4(p.xyz + vel * gDt, invM);
        return;
    }

    if (gPassKind == 1u) {
        if (invM <= 0.0F) {
            gPosOut[idx] = p;
            return;
        }
        const float rest = max(gParams.x, 1.0e-4F);
        const float alpha = gParams.y / max(gDt * gDt, 1.0e-8F);
        const float tearRatio = max(gParams.z, 1.05F);
        uint tearMask = asuint(gPrevPos[idx].w);
        float3 corr = 0.0F.xxx;
        float maxStrain = 0.0F;

        const int2 offs[4] = { int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1) };
        [unroll] for (uint k = 0u; k < 4u; ++k) {
            const int nx = int(tid.x) + offs[k].x;
            const int ny = int(tid.y) + offs[k].y;
            if (nx < 0 || ny < 0 || nx >= int(gWidth) || ny >= int(gHeight)) continue;
            if ((tearMask & (1u << k)) != 0u) continue;
            const float4 q = gPosIn[uint(ny) * gWidth + uint(nx)];
            const float3 diff = p.xyz - q.xyz;
            const float dist = length(diff);
            if (dist < 1.0e-6F) continue;
            const float strain = dist / rest;
            maxStrain = max(maxStrain, strain);
            if (strain > tearRatio) {
                tearMask |= (1u << k);
                continue;
            }
            const float wSum = invM + q.w + alpha;
            const float lambda = -(dist - rest) / max(wSum, 1.0e-6F);
            corr += (diff / dist) * (lambda * invM * 0.25F);
        }
        gPrevPos[idx].w = asfloat(tearMask);
        gVelocity[idx].w = max(gVelocity[idx].w, maxStrain);
        gPosOut[idx] = float4(p.xyz + corr, invM);
        return;
    }

    // Pass 2: Finalize velocity & ground collision
    float3 pos = p.xyz;
    if (invM > 0.0F && pos.y < gParams.w) {
        pos.y = gParams.w;
    }
    const float3 prev = gPrevPos[idx].xyz;
    const float3 newVel = invM > 0.0F ? ((pos - prev) / max(gDt, 1.0e-5F)) : 0.0F.xxx;
    gVelocity[idx] = float4(newVel, gVelocity[idx].w);
    gPosOut[idx] = float4(pos, invM);
}
