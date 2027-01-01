// Vulkan GPU compute per-strand XPBD hair solver (stretch + bending constraints,
// wind drag, exponential damping, sphere and plane colliders).
// 1 compute thread owns 1 full hair strand (up to 64 vertices) with zero inter-strand races.
cbuffer HairStrandGpuCB : register(b0) {
    uint4 gCounts;          // x = strandCount, y = pointsPerStrand (<=64), z = solverIterations, w = sphereCount
    float4 gSimParams;      // x = dt, y = stretchCompliance, z = bendCompliance, w = linearDamping
    float4 gGravityDrag;    // xyz = gravity, w = windDrag
    float4 gWindRadius;     // xyz = windVelocity, w = pointRadius
    float4 gPlaneCollider;  // xyz = planeNormal, w = planeOffset
    float4 gCollisionFlags; // x = planeEnabled (>0.5), y = collisionFriction, z = maxSpeed, w = 0
};

RWStructuredBuffer<float4> gPosInvMass : register(u1); // xyz = world pos, w = invMass (0 = anchored root)
RWStructuredBuffer<float4> gVelRest : register(u2);    // xyz = velocity, w = rest segment length to next vertex
StructuredBuffer<float4> gSpheres : register(t3);      // xyz = center, w = radius

void SolveDistConstraint(inout float3 pA, float wA, inout float3 pB, float wB, float restLen, float alpha) {
    float wSum = wA + wB;
    if (wSum <= 0.0) return;
    float3 d = pB - pA;
    float dist = length(d);
    if (dist < 1.0e-6) return;
    float C = dist - restLen;
    float lambda = -C / (wSum + alpha);
    float3 corr = (d / dist) * lambda;
    pA -= corr * wA;
    pB += corr * wB;
}

[numthreads(64, 1, 1)]
void main(uint3 dtid : SV_DispatchThreadID) {
    const uint strandIdx = dtid.x;
    if (strandIdx >= gCounts.x) return;
    const uint n = min(gCounts.y, 64u);
    if (n < 2u) return;

    const uint baseIdx = strandIdx * gCounts.y;
    const float dt = max(gSimParams.x, 1.0e-5);
    const float invDt = 1.0 / dt;
    const float alphaStretch = gSimParams.y * invDt * invDt;
    const float alphaBend = gSimParams.z * invDt * invDt;
    const float damp = exp(-gSimParams.w * dt);
    const float radius = gWindRadius.w;
    const float maxSpeed = max(gCollisionFlags.z, 1.0);

    float3 pos[64];
    float3 prevPos[64];
    float invMass[64];
    float restLen[64];
    float collided[64];

    for (uint i = 0u; i < n; ++i) {
        float4 pm = gPosInvMass[baseIdx + i];
        float4 vr = gVelRest[baseIdx + i];
        pos[i] = pm.xyz;
        prevPos[i] = pm.xyz;
        invMass[i] = pm.w;
        restLen[i] = vr.w;
        collided[i] = 0.0;

        if (invMass[i] > 0.0) {
            float3 v = vr.xyz;
            float3 windAccel = gGravityDrag.w * (gWindRadius.xyz - v);
            v = (v + (gGravityDrag.xyz + windAccel) * dt) * damp;
            pos[i] += v * dt;
        }
    }

    const uint iters = max(gCounts.z, 1u);
    for (uint it = 0u; it < iters; ++it) {
        // Stretch constraints along strand segments
        for (uint i = 0u; i + 1u < n; ++i) {
            SolveDistConstraint(pos[i], invMass[i], pos[i + 1u], invMass[i + 1u], restLen[i], alphaStretch);
        }
        // Bending constraints (skip-one distance)
        for (uint i = 0u; i + 2u < n; ++i) {
            float bendRest = restLen[i] + restLen[i + 1u];
            SolveDistConstraint(pos[i], invMass[i], pos[i + 2u], invMass[i + 2u], bendRest, alphaBend);
        }
        // Collisions against spheres & plane
        for (uint i = 0u; i < n; ++i) {
            if (invMass[i] <= 0.0) continue;
            for (uint s = 0u; s < gCounts.w; ++s) {
                float4 sph = gSpheres[s];
                float3 d = pos[i] - sph.xyz;
                float dist = length(d);
                float minR = sph.w + radius;
                if (dist < minR) {
                    float3 nrm = dist > 1.0e-5 ? (d / dist) : float3(0.0, 1.0, 0.0);
                    pos[i] = sph.xyz + nrm * minR;
                    collided[i] = 1.0;
                }
            }
            if (gCollisionFlags.x > 0.5) {
                float3 pn = gPlaneCollider.xyz;
                float signedDist = dot(pn, pos[i]) - (gPlaneCollider.w + radius);
                if (signedDist < 0.0) {
                    pos[i] -= pn * signedDist;
                    collided[i] = 1.0;
                }
            }
        }
    }

    for (uint i = 0u; i < n; ++i) {
        float3 v = (pos[i] - prevPos[i]) * invDt;
        if (collided[i] > 0.5) {
            v *= saturate(1.0 - gCollisionFlags.y);
        }
        float sp = length(v);
        if (sp > maxSpeed) v *= (maxSpeed / sp);
        gPosInvMass[baseIdx + i] = float4(pos[i], invMass[i]);
        gVelRest[baseIdx + i] = float4(invMass[i] > 0.0 ? v : float3(0.0, 0.0, 0.0), restLen[i]);
    }
}
