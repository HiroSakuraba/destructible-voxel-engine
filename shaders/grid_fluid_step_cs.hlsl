// Vulkan GPU compute 3D Navier-Stokes grid fluid solver (smoke, fire, buoyancy,
// vorticity confinement, Jacobi pressure projection, divergence-free velocity).
cbuffer GridFluidGpuCB : register(b0) {
    uint4 gDimsPass;        // xyz = (nx, ny, nz), w = passKind (0..4)
    float4 gStepParams;     // x = cellSize, y = dt, z = ambientTemp, w = buoyancy
    float4 gSmokeParams;    // x = smokeWeight, y = vorticity, z = densityDiss, w = tempDiss
    float4 gFuelParams;     // x = ignitionTemp, y = burnRate, z = heatRelease, w = fuelDiss
    float4 gSourcePosRad;   // xyz = source cell coords, w = radius in cells
    float4 gSourceAmounts;  // x = density, y = tempDelta, z = fuel, w = upwardVel
};

StructuredBuffer<float4> gVelIn : register(t1);       // xyz = velocity, w = divergence
RWStructuredBuffer<float4> gVelOut : register(u2);
StructuredBuffer<float4> gScalarsIn : register(t3);   // x = density, y = temp, z = fuel, w = flame
RWStructuredBuffer<float4> gScalarsOut : register(u4);
StructuredBuffer<float> gPressureIn : register(t5);
RWStructuredBuffer<float> gPressureOut : register(u6);

uint CellIdx(int3 c) {
    int3 cl = clamp(c, int3(0, 0, 0), int3(gDimsPass.xyz) - 1);
    return uint(cl.x) + gDimsPass.x * (uint(cl.y) + gDimsPass.y * uint(cl.z));
}

float4 SampleTrilinearScalars(float3 pos) {
    float3 p = clamp(pos, float3(0.0, 0.0, 0.0), float3(gDimsPass.xyz) - 1.0001);
    int3 i0 = int3(floor(p));
    int3 i1 = min(i0 + 1, int3(gDimsPass.xyz) - 1);
    float3 f = p - float3(i0);
    float4 c000 = gScalarsIn[CellIdx(int3(i0.x, i0.y, i0.z))];
    float4 c100 = gScalarsIn[CellIdx(int3(i1.x, i0.y, i0.z))];
    float4 c010 = gScalarsIn[CellIdx(int3(i0.x, i1.y, i0.z))];
    float4 c110 = gScalarsIn[CellIdx(int3(i1.x, i1.y, i0.z))];
    float4 c001 = gScalarsIn[CellIdx(int3(i0.x, i0.y, i1.z))];
    float4 c101 = gScalarsIn[CellIdx(int3(i1.x, i0.y, i1.z))];
    float4 c011 = gScalarsIn[CellIdx(int3(i0.x, i1.y, i1.z))];
    float4 c111 = gScalarsIn[CellIdx(int3(i1.x, i1.y, i1.z))];
    float4 c00 = lerp(c000, c100, f.x);
    float4 c10 = lerp(c010, c110, f.x);
    float4 c01 = lerp(c001, c101, f.x);
    float4 c11 = lerp(c011, c111, f.x);
    return lerp(lerp(c00, c10, f.y), lerp(c01, c11, f.y), f.z);
}

float3 SampleTrilinearVel(float3 pos) {
    float3 p = clamp(pos, float3(0.0, 0.0, 0.0), float3(gDimsPass.xyz) - 1.0001);
    int3 i0 = int3(floor(p));
    int3 i1 = min(i0 + 1, int3(gDimsPass.xyz) - 1);
    float3 f = p - float3(i0);
    float3 c000 = gVelIn[CellIdx(int3(i0.x, i0.y, i0.z))].xyz;
    float3 c100 = gVelIn[CellIdx(int3(i1.x, i0.y, i0.z))].xyz;
    float3 c010 = gVelIn[CellIdx(int3(i0.x, i1.y, i0.z))].xyz;
    float3 c110 = gVelIn[CellIdx(int3(i1.x, i1.y, i0.z))].xyz;
    float3 c001 = gVelIn[CellIdx(int3(i0.x, i0.y, i1.z))].xyz;
    float3 c101 = gVelIn[CellIdx(int3(i1.x, i0.y, i1.z))].xyz;
    float3 c011 = gVelIn[CellIdx(int3(i0.x, i1.y, i1.z))].xyz;
    float3 c111 = gVelIn[CellIdx(int3(i1.x, i1.y, i1.z))].xyz;
    float3 c00 = lerp(c000, c100, f.x);
    float3 c10 = lerp(c010, c110, f.x);
    float3 c01 = lerp(c001, c101, f.x);
    float3 c11 = lerp(c011, c111, f.x);
    return lerp(lerp(c00, c10, f.y), lerp(c01, c11, f.y), f.z);
}

float3 ComputeCurl(int3 c, float inv2Dx) {
    float3 vL = gVelIn[CellIdx(c + int3(-1, 0, 0))].xyz;
    float3 vR = gVelIn[CellIdx(c + int3( 1, 0, 0))].xyz;
    float3 vD = gVelIn[CellIdx(c + int3( 0,-1, 0))].xyz;
    float3 vU = gVelIn[CellIdx(c + int3( 0, 1, 0))].xyz;
    float3 vB = gVelIn[CellIdx(c + int3( 0, 0,-1))].xyz;
    float3 vF = gVelIn[CellIdx(c + int3( 0, 0, 1))].xyz;
    float dwdy = (vU.z - vD.z) * inv2Dx;
    float dvdz = (vF.y - vB.y) * inv2Dx;
    float dudz = (vF.x - vB.x) * inv2Dx;
    float dwdx = (vR.z - vL.z) * inv2Dx;
    float dvdx = (vR.y - vL.y) * inv2Dx;
    float dudy = (vU.x - vD.x) * inv2Dx;
    return float3(dwdy - dvdz, dudz - dwdx, dvdx - dudy);
}

[numthreads(4, 4, 4)]
void main(uint3 dtid : SV_DispatchThreadID) {
    if (any(dtid >= gDimsPass.xyz)) return;
    const int3 c = int3(dtid);
    const uint idx = CellIdx(c);
    const uint passKind = gDimsPass.w;
    const float dx = max(gStepParams.x, 1.0e-4);
    const float dt = gStepParams.y;
    const float ambientT = gStepParams.z;
    const float buoyancy = gStepParams.w;

    if (passKind == 0u) {
        // Pass 0: Advect scalars (density, temp, fuel, flame) + combustion + emitter + dissipation.
        float3 vel = gVelIn[idx].xyz;
        float3 backPos = float3(c) - (vel * dt / dx);
        float4 s = SampleTrilinearScalars(backPos);

        // Fuel combustion when temperature >= ignition
        if (s.z > 1.0e-5 && s.y >= gFuelParams.x) {
            float burned = min(s.z, gFuelParams.y * dt);
            s.z -= burned;
            s.y += burned * gFuelParams.z;
            s.x += burned * 0.65;
            s.w = min(s.w + burned * 2.5, 4.0);
        }

        // Spherical plume/fire emitter
        if (gSourcePosRad.w > 0.0) {
            float dist = length(float3(c) - gSourcePosRad.xyz);
            if (dist <= gSourcePosRad.w) {
                float w = smoothstep(gSourcePosRad.w, 0.0, dist);
                s.x += gSourceAmounts.x * w * dt;
                s.y = max(s.y, ambientT + gSourceAmounts.y * w);
                s.z += gSourceAmounts.z * w * dt;
                if (gSourceAmounts.z > 0.0) s.w = max(s.w, w);
            }
        }

        // Dissipation toward ambient
        s.x *= exp(-gSmokeParams.z * dt);
        s.y = ambientT + (s.y - ambientT) * exp(-gSmokeParams.w * dt);
        s.z *= exp(-gFuelParams.w * dt);
        s.w *= exp(-2.5 * dt);
        gScalarsOut[idx] = s;
        return;
    }

    if (passKind == 1u) {
        // Pass 1: Advect velocity + thermal buoyancy + smoke weight + vorticity confinement.
        float3 vel = gVelIn[idx].xyz;
        float3 backPos = float3(c) - (vel * dt / dx);
        float3 v = SampleTrilinearVel(backPos);

        float4 s = gScalarsIn[idx];
        float fBuoy = buoyancy * (s.y - ambientT) - gSmokeParams.x * s.x;
        v.y += fBuoy * dt;

        // Emitter impulse
        if (gSourcePosRad.w > 0.0) {
            float dist = length(float3(c) - gSourcePosRad.xyz);
            if (dist <= gSourcePosRad.w) {
                float w = smoothstep(gSourcePosRad.w, 0.0, dist);
                v.y += gSourceAmounts.w * w * dt;
            }
        }

        // Vorticity confinement (interior cells)
        if (gSmokeParams.y > 0.0 && all(c > 1) && all(c < int3(gDimsPass.xyz) - 2)) {
            float inv2Dx = 0.5 / dx;
            float3 wC = ComputeCurl(c, inv2Dx);
            float wL = length(ComputeCurl(c + int3(-1, 0, 0), inv2Dx));
            float wR = length(ComputeCurl(c + int3( 1, 0, 0), inv2Dx));
            float wD = length(ComputeCurl(c + int3( 0,-1, 0), inv2Dx));
            float wU = length(ComputeCurl(c + int3( 0, 1, 0), inv2Dx));
            float wB = length(ComputeCurl(c + int3( 0, 0,-1), inv2Dx));
            float wF = length(ComputeCurl(c + int3( 0, 0, 1), inv2Dx));
            float3 eta = float3(wR - wL, wU - wD, wF - wB) * inv2Dx;
            float etaLen = length(eta);
            if (etaLen > 1.0e-5) {
                float3 N = eta / etaLen;
                v += gSmokeParams.y * dx * cross(N, wC) * dt;
            }
        }

        // Solid box boundary clamp
        if (c.x == 0 || c.x == int(gDimsPass.x) - 1) v.x = 0.0;
        if (c.y == 0 || c.y == int(gDimsPass.y) - 1) v.y = 0.0;
        if (c.z == 0 || c.z == int(gDimsPass.z) - 1) v.z = 0.0;

        gVelOut[idx] = float4(v, 0.0);
        return;
    }

    if (passKind == 2u) {
        // Pass 2: Velocity divergence into gVelOut.w and clear pressure buffer.
        float3 vC = gVelIn[idx].xyz;
        float vL = gVelIn[CellIdx(c + int3(-1, 0, 0))].x;
        float vR = gVelIn[CellIdx(c + int3( 1, 0, 0))].x;
        float vD = gVelIn[CellIdx(c + int3( 0,-1, 0))].y;
        float vU = gVelIn[CellIdx(c + int3( 0, 1, 0))].y;
        float vB = gVelIn[CellIdx(c + int3( 0, 0,-1))].z;
        float vF = gVelIn[CellIdx(c + int3( 0, 0, 1))].z;
        float div = ((vR - vL) + (vU - vD) + (vF - vB)) * (0.5 / dx);
        gVelOut[idx] = float4(vC, div);
        gPressureOut[idx] = 0.0;
        return;
    }

    if (passKind == 3u) {
        // Pass 3: Jacobi pressure Poisson iteration.
        float pL = gPressureIn[CellIdx(c + int3(-1, 0, 0))];
        float pR = gPressureIn[CellIdx(c + int3( 1, 0, 0))];
        float pD = gPressureIn[CellIdx(c + int3( 0,-1, 0))];
        float pU = gPressureIn[CellIdx(c + int3( 0, 1, 0))];
        float pB = gPressureIn[CellIdx(c + int3( 0, 0,-1))];
        float pF = gPressureIn[CellIdx(c + int3( 0, 0, 1))];
        float div = gVelIn[idx].w;
        gPressureOut[idx] = (pL + pR + pD + pU + pB + pF - div * dx * dx) / 6.0;
        return;
    }

    // Pass 4: Subtract pressure gradient to enforce divergence-free velocity.
    float pL = gPressureIn[CellIdx(c + int3(-1, 0, 0))];
    float pR = gPressureIn[CellIdx(c + int3( 1, 0, 0))];
    float pD = gPressureIn[CellIdx(c + int3( 0,-1, 0))];
    float pU = gPressureIn[CellIdx(c + int3( 0, 1, 0))];
    float pB = gPressureIn[CellIdx(c + int3( 0, 0,-1))];
    float pF = gPressureIn[CellIdx(c + int3( 0, 0, 1))];
    float3 gradP = float3(pR - pL, pU - pD, pF - pB) * (0.5 / dx);
    float3 v = gVelIn[idx].xyz - gradP;
    if (c.x == 0 || c.x == int(gDimsPass.x) - 1) v.x = 0.0;
    if (c.y == 0 || c.y == int(gDimsPass.y) - 1) v.y = 0.0;
    if (c.z == 0 || c.z == int(gDimsPass.z) - 1) v.z = 0.0;
    gVelOut[idx] = float4(v, gVelIn[idx].w);
}
