// Vulkan GPU compute deformable ground heightfield stamping, rim displacement,
// snow/mud compaction, weather recovery, and surface normal reconstruction.
// Matches dve::DeformableGround (src/deformable_ground.cpp).
cbuffer DeformableGroundGpuCB : register(b0) {
    uint4 gGridCounts;   // x = cols, y = rows, z = stampCount, w = passKind (0 = stamp+recover, 1 = normals)
    float4 gOriginStep;  // x = x0, y = z0, z = dx, w = dz
    float4 gProfile0;    // x = maxDepthMeters, y = rimRatio, z = rimWidthScale, w = compactionGain
    float4 gProfile1;    // x = wetnessGain, y = relaxationRate, z = recoveryDt, w = infillRate
};

struct GroundStampGpu {
    // kind: 0 = elliptical footprint (p0 = worldX, worldZ, yaw, halfWidth; p1 = halfLength, pressure01, 0, 0)
    // kind: 1 = swept wheel segment  (p0 = ax, az, bx, bz;                 p1 = wheelWidth, pressure01, 0, 0)
    uint4 kindPad;
    float4 p0;
    float4 p1;
};

// StateA: x = baseHeight, y = deltaHeight, z = density, w = wetness
// StateB: x = footprint,  y = rut,         z = ridge,   w = unused
RWStructuredBuffer<float4> gStateA : register(u1);
RWStructuredBuffer<float4> gStateB : register(u2);
StructuredBuffer<GroundStampGpu> gStamps : register(t3);
RWStructuredBuffer<float4> gNormalsImprint : register(u4); // xyz = unit normal, w = imprint mask

uint CellIdx(uint x, uint y) {
    return y * gGridCounts.x + x;
}

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= gGridCounts.x || dtid.y >= gGridCounts.y) return;
    const uint idx = CellIdx(dtid.x, dtid.y);

    if (gGridCounts.w == 0u) {
        // Pass 0: Apply all queued stamps in parallel per heightfield texel + recovery.
        const float wx = gOriginStep.x + float(dtid.x) * gOriginStep.z;
        const float wz = gOriginStep.y + float(dtid.y) * gOriginStep.w;

        float4 sA = gStateA[idx];
        float4 sB = gStateB[idx];

        const float maxDepthProf = gProfile0.x;
        const float rimRatio = gProfile0.y;
        const float compactionGain = gProfile0.w;
        const float wetnessGain = gProfile1.x;

        for (uint s = 0u; s < gGridCounts.z; ++s) {
            GroundStampGpu st = gStamps[s];
            const float p = saturate(st.p1.y);
            if (p <= 0.0) continue;
            const float maxDepth = maxDepthProf * p;

            if (st.kindPad.x == 0u) {
                // Elliptical footprint (exact match for DeformableGround::stamp_footprint)
                const float hw = max(st.p0.w, 1.0e-3);
                const float hl = max(st.p1.x, 1.0e-3);
                const float rimScale = max(gProfile0.z, 1.05);
                const float vx = wx - st.p0.x;
                const float vz = wz - st.p0.y;
                const float cy = cos(st.p0.z);
                const float sy = sin(st.p0.z);
                const float lx = (vx * cy + vz * sy) / hw;
                const float lz = (-vx * sy + vz * cy) / hl;
                const float r = sqrt(lx * lx + lz * lz);
                if (r < 1.0) {
                    const float prof = 1.0 - r * r;
                    const float softScale = 1.0 - 0.55 * sA.z;
                    const float depress = maxDepth * prof * softScale;
                    sA.y = max(sA.y - depress, -maxDepthProf * 1.35);
                    sB.x = max(sB.x, p * prof);
                    sA.z = min(1.0, sA.z + compactionGain * p * prof);
                    sA.w = min(1.0, sA.w + wetnessGain * p * prof);
                } else if (r < rimScale) {
                    const float u = (r - 1.0) / (rimScale - 1.0);
                    const float bump = sin(u * 3.14159265);
                    const float lift = maxDepth * rimRatio * bump * bump;
                    sA.y = min(sA.y + lift, maxDepthProf * 0.75);
                    sB.z = max(sB.z, p * bump);
                }
            } else {
                // Swept wheel/skid segment (exact match for DeformableGround::stamp_wheel_segment)
                const float halfW = max(st.p1.x * 0.5, 1.0e-3);
                const float rimScale = max(gProfile0.z, 1.1);
                const float2 a = st.p0.xy;
                const float2 b = st.p0.zw;
                const float2 seg = b - a;
                const float segLenSq = dot(seg, seg);
                float t = segLenSq > 1.0e-10 ? dot(float2(wx, wz) - a, seg) / segLenSq : 0.0;
                t = saturate(t);
                const float2 closest = a + seg * t;
                const float dist = length(float2(wx, wz) - closest) / halfW;
                if (dist < 1.0) {
                    const float prof = 1.0 - dist * dist;
                    const float softScale = 1.0 - 0.55 * sA.z;
                    const float depress = maxDepth * prof * softScale;
                    sA.y = max(sA.y - depress, -maxDepthProf * 1.35);
                    sB.y = max(sB.y, p * prof);
                    sA.z = min(1.0, sA.z + compactionGain * p * prof);
                    sA.w = min(1.0, sA.w + wetnessGain * p * prof);
                } else if (dist < rimScale) {
                    const float u = (dist - 1.0) / (rimScale - 1.0);
                    const float bump = sin(u * 3.14159265);
                    const float lift = maxDepth * rimRatio * bump * bump;
                    sA.y = min(sA.y + lift, maxDepthProf * 0.75);
                    sB.z = max(sB.z, p * bump);
                }
            }
        }

        // Optional weather recovery / snow infill
        if (gProfile1.z > 0.0) {
            const float rate = (gProfile1.y + max(gProfile1.w, 0.0)) * gProfile1.z;
            const float decay = exp(-rate);
            sA.y *= decay;
            sB.x *= decay;
            sB.y *= decay;
            sB.z *= decay;
            sA.z *= exp(-0.5 * rate);
        }

        gStateA[idx] = sA;
        gStateB[idx] = sB;
        return;
    }

    // Pass 1: Reconstruct central-difference world normal & imprint mask
    const uint xL = dtid.x > 0u ? (dtid.x - 1u) : 0u;
    const uint xR = min(dtid.x + 1u, gGridCounts.x - 1u);
    const uint yD = dtid.y > 0u ? (dtid.y - 1u) : 0u;
    const uint yU = min(dtid.y + 1u, gGridCounts.y - 1u);

    const float4 aL = gStateA[CellIdx(xL, dtid.y)];
    const float4 aR = gStateA[CellIdx(xR, dtid.y)];
    const float4 aD = gStateA[CellIdx(dtid.x, yD)];
    const float4 aU = gStateA[CellIdx(dtid.x, yU)];

    const float spanX = max(float(xR - xL) * gOriginStep.z, 1.0e-5);
    const float spanZ = max(float(yU - yD) * gOriginStep.w, 1.0e-5);
    const float dhdx = ((aR.x + aR.y) - (aL.x + aL.y)) / spanX;
    const float dhdz = ((aU.x + aU.y) - (aD.x + aD.y)) / spanZ;
    const float3 nrm = normalize(float3(-dhdx, 1.0, -dhdz));

    const float4 sA = gStateA[idx];
    const float4 sB = gStateB[idx];
    const float imprint = max(max(sB.y, sB.x), 0.54 * sA.z);
    gNormalsImprint[idx] = float4(nrm, saturate(imprint));
}
