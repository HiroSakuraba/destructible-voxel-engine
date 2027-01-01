// Vulkan GPU compute parallel 3D rigid-body & voxel debris solver
// Integrates position, quaternion orientation, linear/angular velocity, damping,
// half-space ground contact with restitution + Coulomb friction + spin torque,
// and pairwise sphere/bounding-sphere debris collision response.
cbuffer RigidDebrisGpuCB : register(b0) {
    uint4 gCounts;        // x = bodyCount, y = pairwiseEnabled (>0), z = 0, w = 0
    float4 gGravityDt;    // xyz = gravity, w = dt
    float4 gGroundPlane;  // xyz = unit ground normal, w = plane offset (dot(n,x) >= offset)
    float4 gSolverParams; // x = linearDamping, y = angularDamping, z = sleepVelEps, w = baumgarte
};

struct RigidDebrisBodyGpu {
    float4 posRadius;      // xyz = world position, w = collision radius
    float4 orientation;    // xyzw = unit quaternion
    float4 linVelInvMass;  // xyz = linear velocity, w = invMass (0 = static)
    float4 angVelMat;      // xyz = angular velocity, w = packed (floor(restitution*1000) + friction*0.001) or simple restitution
    float4 material;       // x = restitution, y = friction, z = invInertia, w = activeFlag
};

StructuredBuffer<RigidDebrisBodyGpu> gBodiesIn : register(t1);
RWStructuredBuffer<RigidDebrisBodyGpu> gBodiesOut : register(u2);

float4 QuatMul(float4 a, float4 b) {
    return float4(
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    );
}

[numthreads(64, 1, 1)]
void main(uint3 dtid : SV_DispatchThreadID) {
    const uint idx = dtid.x;
    if (idx >= gCounts.x) return;

    RigidDebrisBodyGpu b = gBodiesIn[idx];
    const float invMass = b.linVelInvMass.w;
    if (invMass <= 0.0 || b.material.w < 0.5) {
        gBodiesOut[idx] = b;
        return;
    }

    const float dt = max(gGravityDt.w, 1.0e-5);
    const float radius = max(b.posRadius.w, 1.0e-3);
    const float restitution = saturate(b.material.x);
    const float friction = max(b.material.y, 0.0);
    const float invInertia = max(b.material.z, 1.0e-4);

    float3 pos = b.posRadius.xyz;
    float4 q = b.orientation;
    float3 vel = b.linVelInvMass.xyz;
    float3 ang = b.angVelMat.xyz;

    // Symplectic Euler integration with exponential damping
    vel = (vel + gGravityDt.xyz * dt) * exp(-gSolverParams.x * dt);
    ang *= exp(-gSolverParams.y * dt);

    // Pairwise sphere-sphere debris collision response (symmetric Jacobi read from gBodiesIn)
    if (gCounts.y > 0u) {
        const uint count = min(gCounts.x, 512u);
        for (uint j = 0u; j < count; ++j) {
            if (j == idx) continue;
            RigidDebrisBodyGpu other = gBodiesIn[j];
            if (other.material.w < 0.5) continue;
            float3 delta = pos - other.posRadius.xyz;
            float distSq = dot(delta, delta);
            float minDist = radius + max(other.posRadius.w, 1.0e-3);
            if (distSq < minDist * minDist && distSq > 1.0e-10) {
                float dist = sqrt(distSq);
                float3 n = delta / dist;
                float pen = minDist - dist;
                float otherInvMass = max(other.linVelInvMass.w, 0.0);
                float invSum = invMass + otherInvMass;
                if (invSum > 1.0e-8) {
                    float share = invMass / invSum;
                    pos += n * (pen * share * gSolverParams.w);
                    float3 relV = vel - other.linVelInvMass.xyz;
                    float vn = dot(relV, n);
                    if (vn < 0.0) {
                        float e = min(restitution, saturate(other.material.x));
                        float jn = -(1.0 + e) * vn / invSum;
                        vel += n * (jn * invMass);
                        // Coulomb tangential friction
                        float3 vt = relV - n * vn;
                        float vtLen = length(vt);
                        if (vtLen > 1.0e-5) {
                            float mu = 0.5 * (friction + max(other.material.y, 0.0));
                            float jt = min(vtLen / invSum, mu * jn);
                            float3 t = vt / vtLen;
                            vel -= t * (jt * invMass);
                            ang += cross(-n * radius, -t * jt) * invInertia;
                        }
                    }
                }
            }
        }
    }

    // Advance position and orientation
    pos += vel * dt;
    float4 omegaQ = float4(ang.x, ang.y, ang.z, 0.0);
    q += 0.5 * dt * QuatMul(omegaQ, q);
    float qLen = length(q);
    q = qLen > 1.0e-6 ? (q / qLen) : float4(0.0, 0.0, 0.0, 1.0);

    // Ground plane collision with restitution, Coulomb friction & rolling torque
    float3 gn = normalize(gGroundPlane.xyz);
    float signedDist = dot(gn, pos) - (gGroundPlane.w + radius);
    if (signedDist < 0.0) {
        pos -= gn * signedDist;
        float3 rContact = -gn * radius;
        float3 vContact = vel + cross(ang, rContact);
        float vn = dot(vContact, gn);
        if (vn < 0.0) {
            float e = abs(vn) < 0.35 ? 0.0 : restitution;
            float jn = -(1.0 + e) * vn / invMass;
            vel += gn * (jn * invMass);
            float3 vt = vContact - gn * vn;
            float vtLen = length(vt);
            if (vtLen > 1.0e-5) {
                float3 t = vt / vtLen;
                float rCrossT = length(cross(rContact, t));
                float effMass = invMass + rCrossT * rCrossT * invInertia;
                float jt = min(vtLen / max(effMass, 1.0e-6), friction * jn);
                vel -= t * (jt * invMass);
                ang += cross(rContact, -t * jt) * invInertia;
            }
        }
    }

    b.posRadius = float4(pos, radius);
    b.orientation = q;
    b.linVelInvMass = float4(vel, invMass);
    b.angVelMat = float4(ang, b.angVelMat.w);
    gBodiesOut[idx] = b;
}
