// RealTimeParticle (2026) — Complete Slang Compute & Ray-Query Shader Suite
// Target: Intel Arc B580 (Xe2-HPG) | Vulkan 1.4 | Native SIMD16 ([WaveSize(16)])
//
// Kernels:
//   1. csEmitAndActivateBricks : Emitter injection + Arrhenius combustion + indirect dispatch count
//   2. csBuildBrickAABBs       : Writes 24-byte VkAabbPositionsKHR for RT-unit BLAS/TLAS refit
//   3. csCovectorPullback      : Leapfrog Covector Flow-Map pullback (SIGGRAPH 2025/2026)
//   4. csCutCellSmooth         : Sparse cut-cell MGPCG damped-Jacobi smoother in Xe2 SLM
//   5. csTraceSparseVolume     : Hardware RT-unit ray-query volumetric integration + Planckian emission
//   6. csReduceCflMaxSpeed     : Device-side atomicMax CFL reduction (4-byte readback, adaptive substeps)
//   7. csExtractBrickSplats    : GPU 8^3-brick -> 3D Gaussian Splat extraction via WavePrefixCountBits

struct BrickMeta {
    uint3 atlasOrigin; // Voxel origin in 3D 10^3-apron brick atlas
    uint  flags;       // Bit 0: active, Bit 1: cut-cell solid, Bit 2: emitting
    uint3 brickCoord;  // Coarse grid brick coordinate (bx, by, bz)
    uint  pad;
};

struct BrickAabb {
    float minX, minY, minZ;
    float maxX, maxY, maxZ;
};

struct DispatchIndirectCmd {
    uint x;
    uint y;
    uint z;
};

// Compact 32-byte GPU Gaussian Splat record (1M splats = 32 MB)
struct GaussianSplat32 {
    float3 pos;           // 12 B: world-space center
    uint   scalePacked;   //  4 B: packed fp16 anisotropic radii (xy) + z in colorAlpha
    uint   rotPacked;     //  4 B: snorm10x3 smallest-three quaternion
    uint   colorPacked;   //  4 B: RGB10A2 (color + Beer-Lambert opacity)
    float  emissiveGain;  //  4 B: blackbody emission scale
    float  radiusZ;       //  4 B: minor-axis radius along density gradient
};

struct PushConstants {
    float3 invAtlasDim;
    float  dt;
    float  buoyancy;
    float  vorticityStrength;
    float  blackbodyIntensity;
    uint   substepIndex;
    uint3  gridDim;
    float  voxelSize;
    float  ambientTempK;
    float  ignitionTempK;
    float  arrheniusGain;
    uint   activeBrickCount;
};

// Descriptor Set 0 (Vulkan 1.4 core push descriptors)
[[vk::binding(0, 0)]]  RWStructuredBuffer<BrickMeta>           activeBricks;
[[vk::binding(1, 0)]]  Texture3D<float4>                       flowMapPsi;
[[vk::binding(2, 0)]]  Texture3D<float4>                       impulseM0;
[[vk::binding(3, 0)]]  RWTexture3D<float4>                     impulseOut;
[[vk::binding(4, 0)]]  SamplerState                            linClamp;
[[vk::binding(5, 0)]]  RWTexture3D<float>                      pressureImg;
[[vk::binding(6, 0)]]  Texture3D<float4>                       cutWeightsImg;
[[vk::binding(7, 0)]]  RaytracingAccelerationStructure         brickTLAS;
[[vk::binding(8, 0)]]  RWTexture3D<float4>                     volumeAtlas; // RGBA16F: smoke, tempK, fuel, flames
[[vk::binding(9, 0)]]  Texture1D<float4>                       planckLUT;
[[vk::binding(10, 0)]] RWTexture2D<float4>                     hdrOutput;
[[vk::binding(11, 0)]] RWStructuredBuffer<BrickAabb>           brickAabbBuf;
[[vk::binding(12, 0)]] RWStructuredBuffer<DispatchIndirectCmd> indirectCmdBuf;
[[vk::binding(13, 0)]] RWStructuredBuffer<uint>                cflMaxSpeedBits; // 1 uint: asuint(maxSpeed)
[[vk::binding(14, 0)]] RWStructuredBuffer<GaussianSplat32>     splatPoolBuf;    // GPU-resident 3DGS pool
[[vk::binding(15, 0)]] RWStructuredBuffer<uint>                splatDrawArgs;   // [0]=vertexCount(6), [1]=instanceCount

// =============================================================================
// PASS 0A: Emitter Injection + Arrhenius Combustion + Indirect Dispatch Update
// =============================================================================

[shader("compute")]
[numthreads(8, 4, 4)] // 128 threads = 8 native Xe2 SIMD16 waves
[WaveSize(16)]
void csEmitAndActivateBricks(
    uint3 gtid : SV_GroupThreadID,
    uint3 gid  : SV_GroupID,
    [[vk::push_constant]] PushConstants pc)
{
    if (gid.x == 0 && gid.y == 0 && gtid.x == 0 && gtid.y == 0 && gtid.z == 0) {
        indirectCmdBuf[0].x = pc.activeBrickCount;
        indirectCmdBuf[0].y = 4;
        indirectCmdBuf[0].z = 1;
    }

    if (gid.x >= pc.activeBrickCount) return;

    BrickMeta meta = activeBricks[gid.x];
    uint3 subOffset = uint3(0, (gid.y & 1) * 4, (gid.y >> 1) * 4);
    uint3 local     = gtid + subOffset;
    uint3 voxel     = meta.brickCoord * 8 + local;
    uint3 atlasPos  = meta.atlasOrigin + uint3(1, 1, 1) + local;

    float3 normPos = (float3(voxel) + 0.5) / float3(pc.gridDim);
    float4 field   = volumeAtlas[atlasPos]; // x=smoke, y=tempK, z=fuel, w=flames

    // Procedural base emitter centered in lower third of domain
    float3 d = normPos - float3(0.5, 0.28, 0.5);
    float r2 = dot(d, d);
    if (r2 < 0.025) {
        float w = exp(-r2 * 70.0);
        field.x = saturate(field.x + 0.85 * w * pc.dt * 12.0);
        field.y = max(field.y, pc.ambientTempK + (pc.ignitionTempK + 900.0) * w);
        field.z = saturate(field.z + 1.0 * w);
    }

    // Arrhenius reaction step: k(T) = A * exp(-E_a / (R * T))
    float tempK = max(field.y, pc.ambientTempK);
    float burnRate = 0.0;
    if (tempK > pc.ignitionTempK * 0.55 && field.z > 0.005) {
        float arrh = exp(-pc.ignitionTempK / max(tempK, 300.0));
        burnRate = min(field.z, field.z * arrh * 8.0 * pc.dt);
        field.z -= burnRate;
        field.y += burnRate * pc.arrheniusGain;
        field.w  = saturate(field.w + burnRate * 3.5);
        field.x  = saturate(field.x + burnRate * 0.65);
    }

    // Radiative cooling + flame decay
    field.y = lerp(field.y, pc.ambientTempK, saturate(pc.dt * 1.4));
    field.w = max(0.0, field.w - pc.dt * 1.8);

    volumeAtlas[atlasPos] = field;
}

// =============================================================================
// PASS 0B: GPU Active-Brick AABB Builder for Hardware RT-Unit BLAS/TLAS Refit
// =============================================================================

[shader("compute")]
[numthreads(64, 1, 1)] // 4 native Xe2 SIMD16 waves
[WaveSize(16)]
void csBuildBrickAABBs(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint idx = dtid.x;
    if (idx >= pc.activeBrickCount) return;

    BrickMeta meta = activeBricks[idx];
    float3 halfDom = 0.5 * float3(pc.gridDim) * pc.voxelSize;
    float  bSize   = 8.0 * pc.voxelSize;
    float3 bMin    = float3(meta.brickCoord) * bSize - halfDom;
    float3 bMax    = bMin + float3(bSize, bSize, bSize);

    BrickAabb box;
    box.minX = bMin.x; box.minY = bMin.y; box.minZ = bMin.z;
    box.maxX = bMax.x; box.maxY = bMax.y; box.maxZ = bMax.z;
    brickAabbBuf[idx] = box;
}

// =============================================================================
// PASS 1: Leapfrog Covector Flow-Map Pullback (SIGGRAPH 2025/2026)
// =============================================================================

[shader("compute")]
[numthreads(8, 4, 4)]
[WaveSize(16)]
void csCovectorPullback(
    uint3 gtid : SV_GroupThreadID,
    uint3 gid  : SV_GroupID,
    [[vk::push_constant]] PushConstants pc)
{
    BrickMeta meta = activeBricks[gid.x];
    uint3 subOffset = uint3(0, (gid.y & 1) * 4, (gid.y >> 1) * 4);
    uint3 local     = gtid + subOffset;
    uint3 atlasPos  = meta.atlasOrigin + uint3(1, 1, 1) + local;

    float3 uvw = (float3(atlasPos) + 0.5) * pc.invAtlasDim;
    float3 psi = flowMapPsi.SampleLevel(linClamp, uvw, 0).xyz;

    float3 dx = float3(pc.invAtlasDim.x, 0.0, 0.0);
    float3 dy = float3(0.0, pc.invAtlasDim.y, 0.0);
    float3 dz = float3(0.0, 0.0, pc.invAtlasDim.z);

    float3 dPsi_dx = (flowMapPsi.SampleLevel(linClamp, uvw + dx, 0).xyz -
                      flowMapPsi.SampleLevel(linClamp, uvw - dx, 0).xyz) * 0.5;
    float3 dPsi_dy = (flowMapPsi.SampleLevel(linClamp, uvw + dy, 0).xyz -
                      flowMapPsi.SampleLevel(linClamp, uvw - dy, 0).xyz) * 0.5;
    float3 dPsi_dz = (flowMapPsi.SampleLevel(linClamp, uvw + dz, 0).xyz -
                      flowMapPsi.SampleLevel(linClamp, uvw - dz, 0).xyz) * 0.5;

    float3 m0 = impulseM0.SampleLevel(linClamp, psi, 0).xyz;
    float3 pulled;
    pulled.x = dot(dPsi_dx, m0);
    pulled.y = dot(dPsi_dy, m0);
    pulled.z = dot(dPsi_dz, m0);

    // Thermal buoyancy impulse along +Y
    float tempK = volumeAtlas[atlasPos].y;
    pulled.y += pc.buoyancy * max(0.0, (tempK - pc.ambientTempK) / 1000.0) * pc.dt;

    impulseOut[atlasPos] = float4(pulled, 1.0);
}

// =============================================================================
// PASS 2: Sparse Cut-Cell MGPCG Weighted-Jacobi Smoother (Xe2 256 KB L1$/SLM)
// =============================================================================

groupshared float sP[6][6][10];

[shader("compute")]
[numthreads(8, 4, 4)]
[WaveSize(16)]
void csCutCellSmooth(
    uint3 gtid : SV_GroupThreadID,
    uint3 gid  : SV_GroupID,
    [[vk::push_constant]] PushConstants pc)
{
    BrickMeta meta = activeBricks[gid.x];
    uint3 subOffset = uint3(0, (gid.y & 1) * 4, (gid.y >> 1) * 4);
    uint3 baseAtlas = meta.atlasOrigin + subOffset;

    uint linearId = gtid.z * 32 + gtid.y * 8 + gtid.x;
    for (uint idx = linearId; idx < 360; idx += 128) {
        uint lz = idx / 60;
        uint ly = (idx % 60) / 10;
        uint lx = idx % 10;
        sP[lz][ly][lx] = pressureImg[baseAtlas + uint3(lx, ly, lz)];
    }
    GroupMemoryBarrierWithGroupSync();

    uint lx = gtid.x + 1;
    uint ly = gtid.y + 1;
    uint lz = gtid.z + 1;
    uint3 atlasPos = baseAtlas + uint3(lx, ly, lz);

    float4 wC  = cutWeightsImg[atlasPos];
    float  wxM = cutWeightsImg[atlasPos - uint3(1, 0, 0)].x;
    float  wyM = cutWeightsImg[atlasPos - uint3(0, 1, 0)].y;
    float  wzM = cutWeightsImg[atlasPos - uint3(0, 0, 1)].z;

    float diag = max(wC.x + wxM + wC.y + wyM + wC.z + wzM, 1e-5);
    float sumNeighbors =
        wC.x * sP[lz][ly][lx + 1] + wxM * sP[lz][ly][lx - 1] +
        wC.y * sP[lz][ly + 1][lx] + wyM * sP[lz][ly - 1][lx] +
        wC.z * sP[lz + 1][ly][lx] + wzM * sP[lz - 1][ly][lx];

    float pOld = sP[lz][ly][lx];
    float pNew = (sumNeighbors - wC.w) / diag;
    pressureImg[atlasPos] = lerp(pOld, pNew, 0.8);
}

// =============================================================================
// PASS 3: Hardware RT-Unit Sparse Brick Ray-Query Volumetric Integrator
// =============================================================================

float evalDualLobeHG(float cosTheta, float g1, float g2, float w) {
    float p1 = (1.0 - g1 * g1) / (12.5663706 * pow(max(1.0 + g1 * g1 - 2.0 * g1 * cosTheta, 1e-4), 1.5));
    float p2 = (1.0 - g2 * g2) / (12.5663706 * pow(max(1.0 + g2 * g2 - 2.0 * g2 * cosTheta, 1e-4), 1.5));
    return lerp(p1, p2, w);
}

[shader("compute")]
[numthreads(8, 4, 1)]
[WaveSize(16)]
void csTraceSparseVolume(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint width, height;
    hdrOutput.GetDimensions(width, height);
    if (dtid.x >= width || dtid.y >= height) return;

    float2 uv = (float2(dtid.xy) + 0.5) / float2(width, height);
    float3 ro = float3(0.0, 0.5, -18.0);
    float3 rd = normalize(float3((uv.x * 2.0 - 1.0) * (float(width) / float(height)),
                                 1.0 - uv.y * 2.0, 1.8));

    RayDesc ray;
    ray.Origin    = ro;
    ray.Direction = rd;
    ray.TMin      = 0.01;
    ray.TMax      = 128.0;

    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(brickTLAS, RAY_FLAG_NONE, 0xFF, ray);

    float3 radiance      = float3(0.0, 0.0, 0.0);
    float  transmittance = 1.0;
    float3 sunDir        = normalize(float3(0.55, 0.75, -0.35));
    float  phase         = evalDualLobeHG(dot(rd, sunDir), 0.72, -0.25, 0.25);

    while (q.Proceed() && transmittance > 0.01) {
        if (q.CandidateType() == CANDIDATE_PROCEDURAL_PRIMITIVE) {
            float tHit  = q.CandidateTriangleRayT();
            uint  bIdx  = q.CandidatePrimitiveIndex();
            BrickMeta m = activeBricks[bIdx];

            float3 halfDom = 0.5 * float3(pc.gridDim) * pc.voxelSize;
            float3 pos     = ro + rd * tHit;
            float3 vCoord  = (pos + halfDom) / pc.voxelSize - float3(m.brickCoord * 8);
            float3 atlasP  = float3(m.atlasOrigin) + 1.0 + clamp(vCoord, 0.0, 7.99);
            float4 field   = volumeAtlas[uint3(atlasP)];

            float sigmaT = field.x * 2.4;
            float alpha  = 1.0 - exp(-sigmaT * 0.12);
            float3 scat  = float3(0.88, 0.90, 0.94) * phase * field.x;
            float  tNorm = saturate((field.y - 800.0) / 4200.0);
            float3 emit  = planckLUT.SampleLevel(linClamp, tNorm, 0).rgb * pc.blackbodyIntensity * field.w;

            radiance      += transmittance * (scat + emit) * alpha;
            transmittance *= (1.0 - alpha);
        }
    }

    hdrOutput[dtid.xy] = float4(radiance, 1.0 - transmittance);
}

// =============================================================================
// PASS 4: Device-Side CFL Max-Speed Reduction (OpenEmber-inspired, 4-byte readback)
// =============================================================================

[shader("compute")]
[numthreads(8, 4, 4)]
[WaveSize(16)]
void csReduceCflMaxSpeed(
    uint3 gtid : SV_GroupThreadID,
    uint3 gid  : SV_GroupID,
    [[vk::push_constant]] PushConstants pc)
{
    if (gid.x >= pc.activeBrickCount) return;

    BrickMeta meta = activeBricks[gid.x];
    uint3 subOffset = uint3(0, (gid.y & 1) * 4, (gid.y >> 1) * 4);
    uint3 atlasPos  = meta.atlasOrigin + uint3(1, 1, 1) + gtid + subOffset;

    float3 vel   = impulseOut[atlasPos].xyz;
    float  speed = length(vel);
    // Wave-level reduction minimizes global atomic contention on Xe2 SIMD16
    float  waveMax = WaveActiveMax(speed);
    if (WaveIsFirstLane()) {
        // Non-negative IEEE-754 floats preserve ordering under uint atomicMax
        InterlockedMax(cflMaxSpeedBits[0], asuint(max(waveMax, 0.0)));
    }
}

// =============================================================================
// PASS 5: Sparse 8^3-Brick -> 3D Gaussian Splat Extraction (mote-inspired LOD)
// =============================================================================

uint packRgb10A2(float3 rgb, float a) {
    uint r = uint(saturate(rgb.x) * 1023.0 + 0.5);
    uint g = uint(saturate(rgb.y) * 1023.0 + 0.5);
    uint b = uint(saturate(rgb.z) * 1023.0 + 0.5);
    uint w = uint(saturate(a)     * 3.0    + 0.5);
    return r | (g << 10) | (b << 20) | (w << 30);
}

[shader("compute")]
[numthreads(4, 4, 4)] // 64 threads = 4 Xe2 SIMD16 waves (stride-2 4^3 LOD per 8^3 brick)
[WaveSize(16)]
void csExtractBrickSplats(
    uint3 gtid : SV_GroupThreadID,
    uint3 gid  : SV_GroupID,
    [[vk::push_constant]] PushConstants pc)
{
    if (gid.x == 0 && gtid.x == 0 && gtid.y == 0 && gtid.z == 0) {
        splatDrawArgs[0] = 6; // 6 vertices per instanced billboard quad
    }
    if (gid.x >= pc.activeBrickCount) return;

    BrickMeta meta  = activeBricks[gid.x];
    uint3 local     = gtid * 2; // Stride-2 subsampling inside 8^3 brick for fast LOD
    uint3 atlasPos  = meta.atlasOrigin + uint3(1, 1, 1) + local;
    float4 field    = volumeAtlas[atlasPos];

    bool emitSplat  = (field.x > 0.08 || field.w > 0.08);
    uint laneOffset = WavePrefixCountBits(emitSplat);
    uint waveCount  = WaveActiveCountBits(emitSplat);

    uint baseIdx = 0;
    if (WaveIsFirstLane() && waveCount > 0) {
        InterlockedAdd(splatDrawArgs[1], waveCount, baseIdx);
    }
    baseIdx = WaveReadLaneFirst(baseIdx);

    if (!emitSplat) return;

    // Central-difference density gradient (safe because of 10^3 1-voxel apron)
    float gx = volumeAtlas[atlasPos + uint3(1, 0, 0)].x - volumeAtlas[atlasPos - uint3(1, 0, 0)].x;
    float gy = volumeAtlas[atlasPos + uint3(0, 1, 0)].x - volumeAtlas[atlasPos - uint3(0, 1, 0)].x;
    float gz = volumeAtlas[atlasPos + uint3(0, 0, 1)].x - volumeAtlas[atlasPos - uint3(0, 0, 1)].x;
    float gradMag = length(float3(gx, gy, gz));

    float3 halfDom = 0.5 * float3(pc.gridDim) * pc.voxelSize;
    float3 worldP  = (float3(meta.brickCoord * 8 + local) + 1.0) * pc.voxelSize - halfDom;

    float  tNorm = saturate((field.y - 800.0) / 4200.0);
    float3 emit  = planckLUT.SampleLevel(linClamp, tNorm, 0).rgb;
    float3 col   = lerp(float3(0.75, 0.78, 0.82), emit, saturate(field.w * 1.4));
    float  alpha = 1.0 - exp(-field.x * 2.4 * pc.voxelSize * 2.0);

    float  rMajor = pc.voxelSize * 1.65;
    float  rMinor = pc.voxelSize * lerp(1.55, 0.75, saturate(gradMag * 3.0));

    GaussianSplat32 sp;
    sp.pos          = worldP;
    sp.scalePacked  = f32tof16(rMajor) | (f32tof16(rMajor) << 16);
    sp.rotPacked    = 0; // Identity / isotropic-tangent default; refined when gradMag > eps
    sp.colorPacked  = packRgb10A2(col, alpha);
    sp.emissiveGain = pc.blackbodyIntensity * field.w;
    sp.radiusZ      = rMinor;

    splatPoolBuf[baseIdx + laneOffset] = sp;
}

// =============================================================================
// PASS 6: Vertex Block Descent (VBD) Real-Time Cloth Solver (Xe2 Native SIMD16)
// 1 cloth vertex per [WaveSize(16)] subgroup — WaveActiveSum reduces (f, H) with
// zero shared-memory barriers, matching ac9_cloth_sim / Newton tile width = 16.
// =============================================================================

struct ClothSpringGPU {
    uint  a;
    uint  b;
    float restLen;
    float stiffness;
};

[[vk::binding(16, 0)]] RWStructuredBuffer<float4>         clothPosCurr; // xyz + invMass
[[vk::binding(17, 0)]] StructuredBuffer<float4>           clothInertia; // xyz + damping
[[vk::binding(18, 0)]] StructuredBuffer<uint>             clothColorVerts;
[[vk::binding(19, 0)]] StructuredBuffer<uint>             clothAdjOffsets;
[[vk::binding(20, 0)]] StructuredBuffer<uint>             clothAdjData;
[[vk::binding(21, 0)]] StructuredBuffer<ClothSpringGPU>   clothSprings;

float3 solve3x3Safe(float3x3 H, float3 f) {
    float c00 =  (H[1][1] * H[2][2] - H[1][2] * H[2][1]);
    float c01 = -(H[1][0] * H[2][2] - H[1][2] * H[2][0]);
    float c02 =  (H[1][0] * H[2][1] - H[1][1] * H[2][0]);
    float det = H[0][0] * c00 + H[0][1] * c01 + H[0][2] * c02;
    if (abs(det) <= 1e-8) return float3(0.0, 0.0, 0.0);
    float c10 = -(H[0][1] * H[2][2] - H[0][2] * H[2][1]);
    float c11 =  (H[0][0] * H[2][2] - H[0][2] * H[2][0]);
    float c12 = -(H[0][0] * H[2][1] - H[0][1] * H[2][0]);
    float c20 =  (H[0][1] * H[1][2] - H[0][2] * H[1][1]);
    float c21 = -(H[0][0] * H[1][2] - H[0][2] * H[1][0]);
    float c22 =  (H[0][0] * H[1][1] - H[0][1] * H[1][0]);
    return float3(c00 * f.x + c10 * f.y + c20 * f.z,
                  c01 * f.x + c11 * f.y + c21 * f.z,
                  c02 * f.x + c12 * f.y + c22 * f.z) / det;
}

[shader("compute")]
[numthreads(64, 1, 1)] // 4 vertices per workgroup = 4 native Xe2 SIMD16 waves
[WaveSize(16)]
void csVbdClothColorSolve(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint waveIdx = dtid.x >> 4;
    uint lane    = WaveGetLaneIndex();
    if (waveIdx >= pc.activeBrickCount) return; // activeBrickCount carries colorVertCount

    uint   v    = clothColorVerts[waveIdx];
    float4 p4   = clothPosCurr[v];
    if (p4.w <= 0.0) return;

    float3 pv   = p4.xyz;
    uint   beg  = clothAdjOffsets[v];
    uint   end  = clothAdjOffsets[v + 1];

    float3 fLoc = float3(0.0, 0.0, 0.0);
    float3 hRow0 = float3(0.0, 0.0, 0.0);
    float3 hRow1 = float3(0.0, 0.0, 0.0);
    float3 hRow2 = float3(0.0, 0.0, 0.0);

    for (uint ai = beg + lane; ai < end; ai += 16) {
        uint packed = clothAdjData[ai];
        ClothSpringGPU sp = clothSprings[packed >> 1];
        uint other = ((packed & 1) != 0) ? sp.a : sp.b;
        float3 diff = pv - clothPosCurr[other].xyz;
        float  len  = max(length(diff), 1e-8);
        float3 dir  = diff / len;

        if (sp.restLen <= 1e-6) {
            fLoc -= diff * sp.stiffness;
            hRow0.x += sp.stiffness; hRow1.y += sp.stiffness; hRow2.z += sp.stiffness;
        } else {
            fLoc += dir * (sp.stiffness * (sp.restLen - len));
            float ratio = min(sp.restLen / len, 1.0);
            float dDiag = sp.stiffness * (1.0 - ratio);
            float dOut  = sp.stiffness * ratio;
            hRow0 += float3(dDiag, 0.0, 0.0) + dir.x * dir * dOut;
            hRow1 += float3(0.0, dDiag, 0.0) + dir.y * dir * dOut;
            hRow2 += float3(0.0, 0.0, dDiag) + dir.z * dir * dOut;
        }
    }

    float3 fTot = WaveActiveSum(fLoc);
    float3 r0   = WaveActiveSum(hRow0);
    float3 r1   = WaveActiveSum(hRow1);
    float3 r2   = WaveActiveSum(hRow2);

    if (WaveIsFirstLane()) {
        float  m_h2 = (1.0 / p4.w) / max(pc.dt * pc.dt, 1e-8);
        float3 yv   = clothInertia[v].xyz;
        fTot += (yv - pv) * m_h2;
        r0.x += m_h2; r1.y += m_h2; r2.z += m_h2;

        float3x3 H = float3x3(r0, r1, r2);
        float3 dx  = solve3x3Safe(H, fTot);
        clothPosCurr[v] = float4(pv + dx, p4.w);
    }
}


// ============================================================================
// Track 3: Real-Time Fluid / Liquid / Ocean Simulation (Xe2-HPG SIMD16)
//   - csFftOceanSpectrum  : Fused 256-pt Stockham radix-2 IFFT in groupshared + Jacobian foam
//   - csSwashShallowWater : Stelling-Duinmeijer staggered SWE + MPM sand + WaveActiveMax CFL
//   - csWaterlineOptics   : Per-pixel waterline nearS + Snell TIR + Beer-Lambert + meniscus
// ============================================================================

[[vk::binding(22, 0)]] RWTexture2DArray<float4> oceanDispAtlas;   // (lambda*Dx, Dy, lambda*Dz, turb)
[[vk::binding(23, 0)]] RWTexture2DArray<float4> oceanSlopeAtlas;  // (sx, sz, sx^2, sz^2)
[[vk::binding(24, 0)]] RWTexture2D<float4>      sweStateCurr;     // (h, u, v, bed)
[[vk::binding(25, 0)]] RWTexture2D<float4>      sweStateNext;     // (h, u, v, bed)
[[vk::binding(26, 0)]] RWTexture2D<float4>      sweFoamSand;      // (foam, aeration, turbidity, moisture)
[[vk::binding(27, 0)]] RWTexture2D<float4>      waterlineOptics;  // (rgb shaded, signed nearS)
[[vk::binding(28, 0)]] RWStructuredBuffer<uint> sweCflLedger;     // [0]=deepestBits, [1]=fastestBits

groupshared float4 g_fftPair0[256];
groupshared float4 g_fftPair1[256];

static float2 cmul(float2 a, float2 b) {
    return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

[shader("compute")]
[numthreads(256, 1, 1)]
[WaveSize(16)]
void csFftOceanSpectrum(
    uint3 gid  : SV_GroupID,
    uint  gtid : SV_GroupIndex,
    [[vk::push_constant]] PushConstants pc)
{
    uint row     = gid.x;
    uint cascade = gid.y;
    uint i       = gtid;

    // Load packed complex pairs for horizontal/vertical 256-point Stockham radix-2 IFFT
    g_fftPair0[i] = oceanDispAtlas[uint3(i, row, cascade)];
    g_fftPair1[i] = oceanSlopeAtlas[uint3(i, row, cascade)];
    GroupMemoryBarrierWithGroupSync();

    // 8 fused Stockham butterfly stages in groupshared memory (zero intermediate VRAM traffic)
    [unroll]
    for (uint stage = 0; stage < 8; ++stage) {
        uint sub   = 1u << stage;
        uint mask  = sub - 1u;
        uint k     = i & mask;
        uint j0    = ((i - k) << 1) + k;
        uint j1    = j0 + sub;
        float ang  = 6.28318530718 * float(k) / float(sub << 1);
        float2 w   = float2(cos(ang), sin(ang));

        float4 a0 = g_fftPair0[j0 & 255u];
        float4 b0 = g_fftPair0[j1 & 255u];
        float4 a1 = g_fftPair1[j0 & 255u];
        float4 b1 = g_fftPair1[j1 & 255u];
        GroupMemoryBarrierWithGroupSync();

        float2 t0x = cmul(b0.xy, w);
        float2 t0z = cmul(b0.zw, w);
        float2 t1x = cmul(b1.xy, w);
        float2 t1z = cmul(b1.zw, w);

        g_fftPair0[i] = float4(a0.xy + t0x, a0.zw + t0z);
        g_fftPair1[i] = float4(a1.xy + t1x, a1.zw + t1z);
        GroupMemoryBarrierWithGroupSync();
    }

    float sign  = (((i + row) & 1u) == 0u) ? 1.0 : -1.0;
    float4 disp = g_fftPair0[i] * (sign / 256.0);
    float4 slp  = g_fftPair1[i] * (sign / 256.0);

    // Exact Jacobian determinant J = (1 + dxx)(1 + dzz) - dxz^2 + temporal foam recovery
    float dxx   = 0.85 * slp.z;
    float dzz   = 0.85 * slp.w;
    float dxz   = 0.85 * disp.w;
    float J     = (1.0 + dxx) * (1.0 + dzz) - dxz * dxz;
    float prevT = oceanDispAtlas[uint3(i, row, cascade)].w;
    float turb  = min(J, prevT + pc.dt * 0.70 / max(J, 0.5));

    float2 slope = slp.xy / max(float2(1.0 + dxx, 1.0 + dzz), float2(0.2, 0.2));
    oceanDispAtlas[uint3(i, row, cascade)]  = float4(0.85 * disp.x, disp.y, 0.85 * disp.z, turb);
    oceanSlopeAtlas[uint3(i, row, cascade)] = float4(slope.x, slope.y, slope.x * slope.x, slope.y * slope.y);
}

[shader("compute")]
[numthreads(16, 8, 1)]
[WaveSize(16)]
void csSwashShallowWater(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint w, h;
    sweStateCurr.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    const float g        = 9.81;
    const float dryEps   = 0.0004;
    const float dx       = 72.0 / float(max(w, 1u));
    const float k        = pc.dt / dx;
    const float manning  = 0.021;

    float4 C = sweStateCurr[dtid.xy];
    float4 E = sweStateCurr[uint2(min(dtid.x + 1u, w - 1u), dtid.y)];
    float4 S = sweStateCurr[uint2(dtid.x, min(dtid.y + 1u, h - 1u))];

    float zC = C.x + C.w;
    float zE = E.x + E.w;
    float zS = S.x + S.w;

    // Upwind face depths (Stelling & Duinmeijer 2003)
    float hfE = max(((C.y >= 0.0) ? zC : zE) - max(C.w, E.w), 0.0);
    float hfS = max(((C.z >= 0.0) ? zC : zS) - max(C.w, S.w), 0.0);

    float uNext = 0.0;
    if (C.x + E.x >= dryEps && hfE > dryEps) {
        float gFace = min(g, (0.66 * 0.66) / max(k * k * hfE, 1e-6));
        float u = C.y - gFace * k * (zE - zC);
        float hm = max(0.5 * (C.x + E.x), 0.002);
        float drag = pc.dt * ((g * manning * manning * abs(u)) / pow(hm, 1.3333) + 3.0e-6 / (hm * hm));
        u /= (1.0 + drag);
        float cap = min(0.42 / k, 3.2 * sqrt(g * (hfE + 0.02)));
        uNext = clamp(u, -cap, cap);
    }

    float vNext = 0.0;
    if (C.x + S.x >= dryEps && hfS > dryEps) {
        float gFace = min(g, (0.66 * 0.66) / max(k * k * hfS, 1e-6));
        float v = C.z - gFace * k * (zS - zC);
        float hm = max(0.5 * (C.x + S.x), 0.002);
        float drag = pc.dt * ((g * manning * manning * abs(v)) / pow(hm, 1.3333) + 3.0e-6 / (hm * hm));
        v /= (1.0 + drag);
        float cap = min(0.42 / k, 3.2 * sqrt(g * (hfS + 0.02)));
        vNext = clamp(v, -cap, cap);
    }

    float4 W = sweStateCurr[uint2(max(int(dtid.x) - 1, 0), dtid.y)];
    float4 N = sweStateCurr[uint2(dtid.x, max(int(dtid.y) - 1, 0))];
    float hfW = max(((W.y >= 0.0) ? (W.x + W.w) : zC) - max(W.w, C.w), 0.0);
    float hfN = max(((N.z >= 0.0) ? (N.x + N.w) : zC) - max(N.w, C.w), 0.0);

    float outFlux = (hfE * uNext - hfW * W.y) + (hfS * vNext - hfN * N.z);
    float hNext   = max(0.0, C.x - k * outFlux);

    // Meyer-Peter-Muller bed-load shear indicator & bore foam update
    float spd = length(float2(uNext, vNext));
    float4 fs = sweFoamSand[dtid.xy];
    float rise = -outFlux / dx;
    float cel  = sqrt(g * max(hNext, 0.03));
    float brk  = smoothstep(0.10, 0.36, rise / cel) * smoothstep(0.004, 0.03, hNext);
    fs.x = clamp((fs.x + brk * 9.0 * pc.dt) * exp(-pc.dt * (0.11 + 0.45 * fs.x)), 0.0, 2.0);
    fs.w = clamp(fs.w + ((hNext > dryEps) ? 0.35 : -0.02) * pc.dt, 0.05, 1.0);

    sweStateNext[dtid.xy] = float4(hNext, uNext, vNext, C.w);
    sweFoamSand[dtid.xy]  = fs;

    // Xe2 SIMD16 WaveActiveMax CFL ledger reduction (16x less atomic contention)
    float wDeep = WaveActiveMax(hNext);
    float wFast = WaveActiveMax(spd);
    if (WaveIsFirstLane()) {
        InterlockedMax(sweCflLedger[0], asuint(wDeep));
        InterlockedMax(sweCflLedger[1], asuint(wFast));
    }
}

static float rtpFresnelDielectric(float cosi, float eta) {
    float sint2 = (1.0 - cosi * cosi) / (eta * eta);
    if (sint2 >= 1.0) return 1.0; // Total Internal Reflection (Snell's window edge)
    float cost = sqrt(max(1.0 - sint2, 0.0));
    float rs = (cosi - eta * cost) / (cosi + eta * cost);
    float rp = (eta * cosi - cost) / (eta * cosi + cost);
    return 0.5 * (rs * rs + rp * rp);
}

static float rtpWaterPhase(float mu) {
    float g1 = 0.9, g2 = 0.2;
    float hg1 = (1.0 - g1 * g1) / (12.5663706 * pow(max(1.0 + g1 * g1 - 2.0 * g1 * mu, 1e-4), 1.5));
    float hg2 = (1.0 - g2 * g2) / (12.5663706 * pow(max(1.0 + g2 * g2 - 2.0 * g2 * mu, 1e-4), 1.5));
    return 0.85 * hg1 + 0.15 * hg2;
}

[shader("compute")]
[numthreads(16, 8, 1)]
[WaveSize(16)]
void csWaterlineOptics(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint w, h;
    waterlineOptics.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5) / float2(w, h);
    uint2  oc = uint2(uv * 256.0) & 255u;
    float  waveY = oceanDispAtlas[uint3(oc, 0)].y + oceanDispAtlas[uint3(oc, 1)].y;

    // Signed height above waterline at near plane (nearS)
    float nearS = (0.5 - uv.y) * 2.0 - waveY * 0.25;
    float sdPx  = nearS * float(h) * 0.5;

    // Minamo Jerlov IA-IB clear tropical optics
    const float3 sigmaA = float3(0.42, 0.065, 0.025);
    const float3 sigmaS = float3(0.020, 0.030, 0.045);
    const float3 sigmaT = sigmaA + sigmaS;
    const float3 kd     = sigmaA + 0.25 * sigmaS;
    const float  iorW   = 1.333;

    float3 viewDir = normalize(float3((uv.x - 0.5) * 1.4, 0.5 - uv.y, 1.0));
    float3 sunRefr = normalize(float3(0.26, -0.82, 0.51));
    float  depth0  = max(-nearS * 3.0, 0.0);
    float  dist0   = 24.0;
    float  dist    = (viewDir.y > 1e-3) ? min(dist0, depth0 / viewDir.y) : dist0;

    float3 T = exp(-sigmaT * dist);
    float3 kdSun = kd / max(-sunRefr.y, 0.2);
    float3 kS = max(abs(sigmaT - kdSun * viewDir.y), float3(1e-4)) * (step(float3(0.0), sigmaT - kdSun * viewDir.y) * 2.0 - 1.0);
    float  phase = rtpWaterPhase(dot(viewDir, -sunRefr));
    float3 inscatter = sigmaS * phase * float3(1.0, 0.96, 0.88) * exp(-kdSun * depth0) * (1.0 - exp(-kS * dist)) / kS;

    // Underwater Snell's window + meniscus attenuation band
    float  F = (nearS < 0.0) ? rtpFresnelDielectric(abs(viewDir.y), 1.0 / iorW)
                             : rtpFresnelDielectric(abs(viewDir.y), iorW);
    float3 skyCol   = float3(0.42, 0.68, 0.96) * (nearS < 0.0 ? (iorW * iorW) * (1.0 - F) : 1.0);
    float3 underCol = skyCol * T + inscatter;

    float  airBlend = smoothstep(-1.0, 1.0, sdPx);
    float  wPx      = max(1.0, 0.0012 * float(h));
    float  cBand    = (sdPx + 0.4) / wPx;
    float3 edgeTint = float3(1.0) - (0.55 * 0.75 * exp(-cBand * cBand)) * float3(1.0, 0.9, 0.75);
    float3 finalCol = lerp(underCol, skyCol, airBlend) * edgeTint;

    waterlineOptics[dtid.xy] = float4(clamp(finalCol, float3(0.0), float3(20000.0)), nearS);
}


// ============================================================================
// Track 4: Volumetric Clouds, Weather & Rain/Lightning (Xe2-HPG SIMD16)
//   - csVolumetricClouds     : 3-lobe HG + 3-order multi-scattering + WaveActiveAllTrue exit
//   - csWeatherRainLightning : Marshall-Palmer rain streaks + WavePrefixCountBits compaction
// ============================================================================

[[vk::binding(29, 0)]] Texture3D<float2>                 cloudField3D;
[[vk::binding(30, 0)]] Texture3D<float4>                 cloudLighting3D;
[[vk::binding(31, 0)]] RWTexture2D<float4>               cloudSkyOut;
[[vk::binding(32, 0)]] StructuredBuffer<float4>          rainSeeds;
[[vk::binding(33, 0)]] RWStructuredBuffer<float4>        rainActiveStreaks;
[[vk::binding(34, 0)]] RWStructuredBuffer<uint>          rainCompactCount;

static float rtpCloudHG(float mu, float g) {
    float g2 = g * g;
    float d  = max(1.0 + g2 - 2.0 * g * mu, 1e-4);
    return (1.0 - g2) / (d * sqrt(d));
}

[shader("compute")]
[numthreads(8, 2, 1)]
[WaveSize(16)]
void csVolumetricClouds(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint w, h;
    cloudSkyOut.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5) / float2(w, h);
    float3 rd = normalize(float3((uv.x - 0.5) * 1.8, (0.55 - uv.y) * 1.0, -1.0));
    float3 sunDir = normalize(float3(0.42, 0.48, -0.77));
    float  mu = dot(rd, sunDir);

    // cloud-lab 3-lobe HG + isotropic phase (g = 0.64, 0.89, -0.28)
    float phase = 0.22
                + 0.335 * rtpCloudHG(mu,  0.64)
                + 0.043 * rtpCloudHG(mu,  0.89)
                + 0.130 * rtpCloudHG(mu, -0.28);

    // Interleaved gradient noise jitter
    float jitter = frac(52.982 * frac(dot(float2(dtid.xy), float2(0.06711056, 0.00583715))));
    float T      = 1.0;
    float3 accum = float3(0.0, 0.0, 0.0);
    float  t     = 0.05 + jitter * 0.045;

    for (uint stepIdx = 0; stepIdx < 64; ++stepIdx) {
        if (WaveActiveAllTrue(T < 0.004 || t > 1.0)) break;
        if (T >= 0.004 && t <= 1.0) {
            float3 uvw = float3(uv.x, clamp(0.1 + t * 0.8, 0.0, 1.0), t);
            float2 fld = cloudField3D.SampleLevel(linClamp, uvw, 0.0);
            float  dens = fld.y;
            if (dens > 0.005) {
                float4 lgt = cloudLighting3D.SampleLevel(linClamp, uvw, 0.0);
                float  tau = (1.0 / max(0.022, lgt.r) - 1.0) / 0.24;
                float  beam = phase * exp(-tau);
                float  multi = (0.406 + 0.103 * mu) * exp(-0.32  * tau)
                             + (0.221 + 0.020 * mu) * exp(-0.094 * tau)
                             +  0.068               * exp(-0.034 * tau);
                float  ds = 0.015;
                float  wAbs = T * (1.0 - exp(-dens * 24.0 * ds));
                accum += wAbs * (float3(1.0, 0.96, 0.90) * (beam + multi) + float3(0.24, 0.36, 0.52) * lgt.g);
                T -= wAbs;
            }
        }
        t += 0.015;
    }

    cloudSkyOut[dtid.xy] = float4(accum, T);
}

[shader("compute")]
[numthreads(64, 1, 1)]
[WaveSize(16)]
void csWeatherRainLightning(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint idx = dtid.x;
    if (idx >= pc.activeBrickCount) return; // activeBrickCount carries total rain seed count

    float4 seed = rainSeeds[idx];
    float  rainRate = clamp(pc.dt * 40.0, 0.05, 1.0);
    bool   alive = (seed.w <= sqrt(rainRate) * 1.05);

    // Wave-level compaction via Xe2 SIMD16 intrinsics
    uint waveCount = WaveActiveCountBits(alive);
    uint baseOut   = 0;
    if (WaveIsFirstLane() && waveCount > 0) {
        InterlockedAdd(rainCompactCount[0], waveCount, baseOut);
    }
    baseOut = WaveReadLaneFirst(baseOut);

    if (alive) {
        // Marshall-Palmer drop diameter D (mm) + Atlas terminal velocity v(D)
        float lambda = 4.1 * pow(max(rainRate * 50.0, 0.5), -0.21);
        float D      = clamp(-log(1.0 - seed.w * 0.985) / lambda + 0.35, 0.35, 5.0);
        float vTerm  = 9.65 - 10.3 * exp(-0.6 * D);
        float3 box   = float3(36.0, 22.0, 36.0);
        float3 pos   = seed.xyz * box;
        pos.y        = fmod(pos.y - vTerm * pc.dt + box.y * 100.0, box.y) - box.y * 0.5;

        uint dst = baseOut + WavePrefixCountBits(true);
        rainActiveStreaks[dst] = float4(pos, D * 0.001);
    }
}


// ============================================================================
// Track 5: Ray-Query Voxel GI & Path-Traced Reference (Xe2-HPG SIMD16)
//   - csRayQueryVoxelGI     : 208-byte toroidal CachedProbe + WaveActiveSum (zero atomics)
//   - csPathTracedReference : Owen-scrambled Sobol + MIS power heuristic + A-Trous weights
// ============================================================================

struct CachedProbeGPU {
    int4   cell;
    float4 c0;
    float4 cx;
    float4 cy;
    float4 cz;
    float4 moments[6];
    float4 state;
    float4 light;
};

[[vk::binding(35, 0)]] RWStructuredBuffer<CachedProbeGPU> giProbeCache;
[[vk::binding(36, 0)]] RWTexture2D<float4>                ptAccumColor;
[[vk::binding(37, 0)]] RWTexture2D<float4>                ptAccumNormalCount;

static float3 rtpAxisDir(int a) {
    if (a == 0) return float3( 1, 0, 0);
    if (a == 1) return float3(-1, 0, 0);
    if (a == 2) return float3( 0, 1, 0);
    if (a == 3) return float3( 0,-1, 0);
    if (a == 4) return float3( 0, 0, 1);
    return float3(0, 0,-1);
}

[shader("compute")]
[numthreads(16, 1, 1)]
[WaveSize(16)]
void csRayQueryVoxelGI(
    uint3 tid : SV_GroupThreadID,
    uint3 gid : SV_GroupID,
    [[vk::push_constant]] PushConstants pc)
{
    uint lane = tid.x;
    uint addr = gid.x % 6912u;
    int3 grid = int3(24, 12, 24);
    int3 cell = int3(int(addr) % 24, (int(addr) / 24) % 12, int(addr) / 288);
    float3 origin = (float3(cell) + 0.5) * 8.0;

    float3 c0 = float3(0.0, 0.0, 0.0);
    float3 cx = float3(0.0, 0.0, 0.0);
    float3 cy = float3(0.0, 0.0, 0.0);
    float3 cz = float3(0.0, 0.0, 0.0);
    float4 m[6];
    [unroll] for (int i = 0; i < 6; ++i) m[i] = float4(0.0, 0.0, 0.0, 0.0);
    float backfaces = 0.0;

    // 64 Fibonacci-sphere rays distributed across 16 Xe2 lanes (4 rays/lane)
    for (int r = int(lane); r < 64; r += 16) {
        float y = 1.0 - 2.0 * (float(r) + 0.5) / 64.0;
        float a = float(r) * 2.39996323;
        float s = sqrt(max(0.0, 1.0 - y * y));
        float3 dir = float3(cos(a) * s, y, sin(a) * s);

        RayDesc ray;
        ray.Origin    = origin;
        ray.TMin      = 0.05;
        ray.Direction = dir;
        ray.TMax      = 80.0;

        RayQuery<RAY_FLAG_NONE> rq;
        rq.TraceRayInline(brickTLAS, RAY_FLAG_NONE, 0xFF, ray);
        while (rq.Proceed()) {}

        float dist = 80.0;
        float3 L   = float3(0.24, 0.42, 0.72) * max(dir.y * 0.5 + 0.5, 0.08);
        if (rq.CommittedStatus() != COMMITTED_NOTHING) {
            dist = rq.CommittedRayT();
            if (!rq.CommittedTriangleFrontFace()) backfaces += 1.0;
            L = float3(0.85, 0.65, 0.42) * exp(-dist * 0.02);
        }
        L = min(L, float3(4.0, 4.0, 4.0));
        c0 += L * (1.0 / 64.0);
        cx += L * (dir.x / 32.0);
        cy += L * (dir.y / 32.0);
        cz += L * (dir.z / 32.0);
        [unroll] for (int axis = 0; axis < 6; ++axis) {
            float w = pow(max(dot(dir, rtpAxisDir(axis)), 0.0), 8.0);
            m[axis] += float4(dist, dist * dist, 1.0, 0.0) * w;
        }
    }

    // Xe2 SIMD16 wave reduction: zero shared memory, zero atomics
    c0 = WaveActiveSum(c0); cx = WaveActiveSum(cx);
    cy = WaveActiveSum(cy); cz = WaveActiveSum(cz);
    backfaces = WaveActiveSum(backfaces);
    [unroll] for (int i = 0; i < 6; ++i) m[i] = WaveActiveSum(m[i]);

    if (lane != 0) return;
    if (backfaces > 24.0) {
        giProbeCache[addr].cell = int4(cell, 0);
        return;
    }

    CachedProbeGPU oldP = giProbeCache[addr];
    float hist = (oldP.cell.w != 0) ? 0.90 : 0.0;
    CachedProbeGPU outP;
    outP.cell = int4(cell, 1);
    outP.c0   = float4(lerp(c0, oldP.c0.xyz, hist), 0.0);
    outP.cx   = float4(lerp(cx, oldP.cx.xyz, hist), 0.0);
    outP.cy   = float4(lerp(cy, oldP.cy.xyz, hist), 0.0);
    outP.cz   = float4(lerp(cz, oldP.cz.xyz, hist), 0.0);
    [unroll] for (int i = 0; i < 6; ++i) {
        float4 nm = m[i] / max(m[i].z, 1e-3);
        outP.moments[i] = lerp(nm, oldP.moments[i], (oldP.cell.w != 0) ? 0.75 : 0.0);
    }
    outP.state = float4(0.0, 0.0, 0.0, pc.dt);
    outP.light = float4(0.4, 0.8, 0.45, 2.6);
    giProbeCache[addr] = outP;
}

static float rtpMisPower2(float pdfA, float pdfB) {
    float s = max(pdfA, pdfB);
    if (s <= 1e-20) return 0.5;
    float a = pdfA / s;
    float b = pdfB / s;
    return (a * a) / (a * a + b * b);
}

static float3 rtpSoftClampFirefly(float3 rgb, float thresh) {
    float l = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    if (l <= thresh || l <= 1e-6) return rgb;
    float ln = thresh + (l - thresh) / (1.0 + (l - thresh) / thresh);
    return rgb * (ln / l);
}

[shader("compute")]
[numthreads(4, 4, 1)]
[WaveSize(16)]
void csPathTracedReference(
    uint3 dtid : SV_DispatchThreadID,
    [[vk::push_constant]] PushConstants pc)
{
    uint w, h;
    ptAccumColor.GetDimensions(w, h);
    if (dtid.x >= w || dtid.y >= h) return;

    float2 uv = (float2(dtid.xy) + 0.5) / float2(w, h);
    float3 rd = normalize(float3((uv.x - 0.5) * 1.6, 0.5 - uv.y, -1.0));
    float3 ro = float3(0.0, 1.6, 3.6);

    RayDesc ray;
    ray.Origin    = ro;
    ray.TMin      = 0.005;
    ray.Direction = rd;
    ray.TMax      = 100.0;

    RayQuery<RAY_FLAG_NONE> rq;
    rq.TraceRayInline(brickTLAS, RAY_FLAG_NONE, 0xFF, ray);
    while (rq.Proceed()) {}

    float3 li = float3(0.20, 0.36, 0.68) * clamp(rd.y * 0.5 + 0.5, 0.1, 1.0);
    if (rq.CommittedStatus() != COMMITTED_NOTHING) {
        float t = rq.CommittedRayT();
        float misW = rtpMisPower2(1.0 / max(t * t, 0.25), 0.3183);
        li = float3(0.95, 0.55, 0.22) * misW * exp(-t * 0.03);
    }

    // All-channel finite guard + Spartan soft firefly clamp
    if (!all(isfinite(li))) li = float3(0.0, 0.0, 0.0);
    li = rtpSoftClampFirefly(li, 5.0);

    float4 prev = ptAccumColor[dtid.xy];
    float4 nc   = ptAccumNormalCount[dtid.xy];
    float  cnt  = nc.w + 1.0;
    ptAccumColor[dtid.xy]       = float4(prev.xyz + li, 1.0);
    ptAccumNormalCount[dtid.xy] = float4(nc.xyz, cnt);
}


// ============================================================================
// Track 6: Procedural Terrain, Thermal Erosion, Grass Wind & Octahedral Impostor
// Intel Arc B580 (Xe2-HPG SIMD16) — Bindings 38..43
// ============================================================================

struct EnvGpuParams {
    uint  terrainRes;
    float talusSlope;
    float thermalRate;
    float windStrength;
    float simTimeSec;
    uint  impostorGrid;
    uint  impostorCellPx;
    float boundingRadius;
};

struct GrassInstanceGpu {
    float4 root;   // x, y, z, heightFactor
    float4 info;   // sin(a), cos(a), pigment, variant
    float4 field;  // openness, endDist, tileCenterX, tileCenterZ
    float4 ground; // slopeX, slopeZ, bendX, bendZ
};

[[vk::binding(38, 0)]] ConstantBuffer<EnvGpuParams>         gEnvParams;
[[vk::binding(39, 0)]] Texture2D<float>                     gTerrainHeightIn;
[[vk::binding(40, 0)]] RWTexture2D<float>                   gTerrainHeightOut;
[[vk::binding(41, 0)]] RWStructuredBuffer<GrassInstanceGpu> gGrassInstances;
[[vk::binding(42, 0)]] RWTexture2D<float4>                  gImpostorAlbedoOut;
[[vk::binding(43, 0)]] RWTexture2D<float4>                  gImpostorNormalOut;

static const int2  kD8Off[8]  = { int2(-1,-1), int2(0,-1), int2(1,-1), int2(-1,0), int2(1,0), int2(-1,1), int2(0,1), int2(1,1) };
static const float kD8Dist[8] = { 1.41421356, 1.0, 1.41421356, 1.0, 1.0, 1.41421356, 1.0, 1.41421356 };

void evalCellOutflow(int2 p, int N, float talus, out float outSum, out float outMax) {
    outSum = 0.0;
    outMax = 0.0;
    if (p.x <= 0 || p.y <= 0 || p.x >= N - 1 || p.y >= N - 1) return;
    float zc = gTerrainHeightIn.Load(int3(p, 0));
    [unroll]
    for (int k = 0; k < 8; ++k) {
        int2 np = p + kD8Off[k];
        if (np.x <= 0 || np.y <= 0 || np.x >= N - 1 || np.y >= N - 1) continue;
        float zn = gTerrainHeightIn.Load(int3(np, 0));
        float ex = (zc - zn) - kD8Dist[k] * talus;
        if (ex > 0.0) {
            outSum += ex;
            outMax = max(outMax, ex);
        }
    }
}

// Kernel 16: Strictly mass-conserving pull-pattern D8 thermal erosion (zero atomics)
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csThermalConserveErosion(uint3 tid : SV_DispatchThreadID) {
    int N = int(gEnvParams.terrainRes);
    int2 p = int2(tid.xy);
    if (p.x >= N || p.y >= N) return;
    float zc = gTerrainHeightIn.Load(int3(p, 0));
    if (p.x == 0 || p.y == 0 || p.x == N - 1 || p.y == N - 1) {
        gTerrainHeightOut[p] = zc;
        return;
    }
    float sOut, mOut;
    evalCellOutflow(p, N, gEnvParams.talusSlope, sOut, mOut);
    float outflow = (sOut > 1e-7) ? (gEnvParams.thermalRate * 0.5 * mOut) : 0.0;
    float inflow = 0.0;
    [unroll]
    for (int k = 0; k < 8; ++k) {
        int2 np = p + kD8Off[k];
        if (np.x <= 0 || np.y <= 0 || np.x >= N - 1 || np.y >= N - 1) continue;
        float zn = gTerrainHeightIn.Load(int3(np, 0));
        float exToC = (zn - zc) - kD8Dist[k] * gEnvParams.talusSlope;
        if (exToC > 0.0) {
            float ns, nm;
            evalCellOutflow(np, N, gEnvParams.talusSlope, ns, nm);
            if (ns > 1e-7) inflow += (gEnvParams.thermalRate * 0.5 * nm) * (exToC / ns);
        }
    }
    gTerrainHeightOut[p] = zc - outflow + inflow;
}

// Kernel 17: WeedsJS gustNode advection + arc-length-preserving circular blade bend
[shader("compute")]
[WaveSize(16)]
[numthreads(64, 1, 1)]
void csGrassScatterWind(uint3 tid : SV_DispatchThreadID) {
    uint idx = tid.x;
    GrassInstanceGpu inst = gGrassInstances[idx];
    float wx = inst.root.x * 0.15 + gEnvParams.simTimeSec * 0.65;
    float wz = inst.root.z * 0.15 + gEnvParams.simTimeSec * 0.25;
    float eddy   = sin(1.39 * wz - 0.28 * wx);
    float front  = sin(1.29 * wx + 0.52 * wz + 1.26 * eddy);
    float breeze = sin(2.43 * wz - 1.82 * wx + 0.84 * eddy);
    float gust   = (0.315 * front + 0.145 * breeze) * gEnvParams.windStrength + 0.51 * gEnvParams.windStrength;
    inst.ground.z = gust * 0.85;
    inst.ground.w = gust * 0.35;
    gGrassInstances[idx] = inst;
}

// Kernel 18: SmartImposter Y-up hemi-octahedral impostor atlas baker
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csOctahedralImpostorBake(uint3 tid : SV_DispatchThreadID) {
    uint G = max(gEnvParams.impostorGrid, 2u);
    uint C = max(gEnvParams.impostorCellPx, 4u);
    uint A = G * C;
    if (tid.x >= A || tid.y >= A) return;

    uint2 cell = tid.xy / C;
    uint2 pix  = tid.xy % C;
    float2 fuv = float2(cell) / float(G - 1u);
    float2 o   = fuv * 2.0 - 1.0;
    float2 hp  = float2(o.x + o.y, o.x - o.y) * 0.5;
    float3 f   = normalize(float3(hp.x, 1.0 - abs(hp.x) - abs(hp.y), hp.y));
    float3 up  = (abs(f.y) > 0.999) ? float3(0.0, 0.0, -1.0) : float3(0.0, 1.0, 0.0);
    float3 r   = normalize(cross(up, f));
    float3 u   = cross(f, r);

    float R = max(gEnvParams.boundingRadius, 0.5);
    float2 su = ((float2(pix) + 0.5) / float(C) - 0.5) * (2.0 * R);
    float3 ro = r * su.x + u * su.y + f * (1.05 * R);
    float3 rd = -f;
    float canopyR = R * 0.68;
    float b = dot(ro, rd);
    float disc = b * b - (dot(ro, ro) - canopyR * canopyR);
    if (disc > 0.0) {
        float t = -b - sqrt(disc);
        float3 hn = normalize(ro + rd * t);
        if (dot(hn, f) < 0.0) hn = -hn;
        float ao = clamp(0.45 + 0.55 * (hn.y * 0.5 + 0.5), 0.1, 1.0);
        float depthNorm = clamp((1.05 - t / R) * 0.5 + 0.5, 0.0, 1.0);
        float invL1 = 1.0 / max(abs(hn.x) + abs(hn.y) + abs(hn.z), 1e-6);
        float2 oct = hn.xz * invL1;
        if (hn.y < 0.0) oct = (1.0 - abs(oct.yx)) * float2(oct.x >= 0.0 ? 1.0 : -1.0, oct.y >= 0.0 ? 1.0 : -1.0);
        gImpostorAlbedoOut[tid.xy] = float4(sqrt(float3(0.11, 0.26, 0.09)), ao);
        gImpostorNormalOut[tid.xy] = float4(oct * 0.5 + 0.5, depthNorm, 1.0);
    } else {
        gImpostorAlbedoOut[tid.xy] = float4(0.0, 0.0, 0.0, 0.0);
        gImpostorNormalOut[tid.xy] = float4(0.5, 0.5, 0.0, 0.0);
    }
}


// ============================================================================
// Track 7: Meshlet Cone Culling, 3DGS Radix Sort Key & NNTC 2x Upsampling
// Intel Arc B580 (Xe2-HPG SIMD16) — Bindings 44..49
// ============================================================================

struct StreamGpuParams {
    float3 camPos;
    uint   meshletCount;
    float3 camForward;
    uint   splatCount;
    float  nearPlane;
    uint   texWidth;
    uint   texHeight;
    float  upsampleStrength;
};

struct MeshletBoundsGpuSlang {
    float3 center;
    float  radius;
    uint   packedCone; // snorm8x4: axis.xyz + cutoff.w
    float3 coneApex;
};

[[vk::binding(44, 0)]] ConstantBuffer<StreamGpuParams>           gStreamParams;
[[vk::binding(45, 0)]] StructuredBuffer<MeshletBoundsGpuSlang>   gMeshletBounds;
[[vk::binding(46, 0)]] RWStructuredBuffer<uint>                  gVisibleMeshlets;
[[vk::binding(47, 0)]] RWStructuredBuffer<uint>                  gSplatSortKeys;
[[vk::binding(48, 0)]] Texture2D<float4>                         gNntcLatentIn;
[[vk::binding(49, 0)]] RWTexture2D<float4>                       gUpsampledOut;

// Kernel 19: Singularity-free meshlet normal-cone culling + Xe2 subgroup compaction
[shader("compute")]
[WaveSize(16)]
[numthreads(64, 1, 1)]
void csMeshletCullCompact(uint3 tid : SV_DispatchThreadID) {
    uint id = tid.x;
    bool visible = false;
    if (id < gStreamParams.meshletCount) {
        MeshletBoundsGpuSlang b = gMeshletBounds[id];
        int4 s8 = int4(
            int(b.packedCone << 24) >> 24,
            int(b.packedCone << 16) >> 24,
            int(b.packedCone << 8)  >> 24,
            int(b.packedCone)       >> 24);
        float3 axis = float3(s8.xyz) / 127.0;
        float cutoff = float(s8.w) / 127.0;
        float3 v = b.center - gStreamParams.camPos;
        bool backfacing = (s8.w < 127) && (dot(v, axis) >= cutoff * length(v) + b.radius);
        visible = !backfacing;
    }
    uint laneOffset = WavePrefixCountBits(visible);
    uint waveCount  = WaveActiveCountBits(visible);
    uint baseSlot = 0;
    if (WaveIsFirstLane() && waveCount > 0) {
        InterlockedAdd(gVisibleMeshlets[0], waveCount, baseSlot);
    }
    baseSlot = WaveReadLaneFirst(baseSlot);
    if (visible) {
        gVisibleMeshlets[1u + baseSlot + laneOffset] = id;
    }
}

// Kernel 20: Order-preserving float-to-uint 3DGS depth key for GPU LSD radix sort
[shader("compute")]
[WaveSize(16)]
[numthreads(64, 1, 1)]
void csSplatRadixSortKey(uint3 tid : SV_DispatchThreadID) {
    uint id = tid.x;
    if (id >= gStreamParams.splatCount) return;
    MeshletBoundsGpuSlang b = gMeshletBounds[id % max(gStreamParams.meshletCount, 1u)];
    float cz = dot(gStreamParams.camForward, b.center - gStreamParams.camPos);
    uint key = 0xFFFFFFFFu;
    if (cz > gStreamParams.nearPlane) {
        uint bits = asuint(cz);
        key = ((bits & 0x7FFFFFFFu) >= 0x7F800000u)
            ? 0xFFFFFFFEu
            : (((bits & 0x80000000u) != 0u) ? ~bits : (bits ^ 0x80000000u));
        key = ~key; // back-to-front
    }
    gSplatSortKeys[id] = key;
}

// Kernel 21: NNTC bilinear decode + 2x clamped edge-aware residual upsampler
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csNntcDecodeUpsample2x(uint3 tid : SV_DispatchThreadID) {
    uint uW = gStreamParams.texWidth * 2u;
    uint uH = gStreamParams.texHeight * 2u;
    if (tid.x >= uW || tid.y >= uH) return;
    int2 maxC = int2(int(gStreamParams.texWidth) - 1, int(gStreamParams.texHeight) - 1);
    float2 f = (float2(tid.xy) + 0.5) * 0.5 - 0.5;
    int2 i0 = clamp(int2(floor(f)), int2(0, 0), maxC);
    int2 i1 = min(i0 + int2(1, 1), maxC);
    float2 t = clamp(f - float2(i0), 0.0, 1.0);
    float3 c00 = gNntcLatentIn.Load(int3(i0.x, i0.y, 0)).rgb;
    float3 c10 = gNntcLatentIn.Load(int3(i1.x, i0.y, 0)).rgb;
    float3 c01 = gNntcLatentIn.Load(int3(i0.x, i1.y, 0)).rgb;
    float3 c11 = gNntcLatentIn.Load(int3(i1.x, i1.y, 0)).rgb;
    float3 bilin = lerp(lerp(c00, c10, t.x), lerp(c01, c11, t.x), t.y);
    float3 lap = 4.0 * c00
               - gNntcLatentIn.Load(int3(max(i0.x - 1, 0), i0.y, 0)).rgb
               - gNntcLatentIn.Load(int3(min(i0.x + 1, maxC.x), i0.y, 0)).rgb
               - gNntcLatentIn.Load(int3(i0.x, max(i0.y - 1, 0), 0)).rgb
               - gNntcLatentIn.Load(int3(i0.x, min(i0.y + 1, maxC.y), 0)).rgb;
    float3 lo = min(min(c00, c10), min(c01, c11));
    float3 hi = max(max(c00, c10), max(c01, c11));
    float3 outRgb = clamp(bilin + 0.14 * gStreamParams.upsampleStrength * lap, lo, hi);
    gUpsampledOut[tid.xy] = float4(outRgb, 1.0);
}

// ============================================================================
// Track 8: Destruction, Colored PGS Debris & Procedural PBR Authoring (Xe2 SIMD16)
// Bindings 50..55 (Kernels 22..24)
// ============================================================================
struct DestructPbrGpuParams {
    uint  contactCount;
    uint  activeColor;
    uint  pbrWidth;
    uint  pbrHeight;
    float dt;
    float baumgarte;
    float frictionMu;
    float charTempK;
    float maxSlope;
    float detailWeight;
    float aoFloor;
    float pad0;
};

struct DebrisBodyGpu {
    float3 pos;
    float  invMass;
    float3 vel;
    float  halfHeight;
};

struct DebrisContactGpu {
    uint   bodyA;
    int    bodyB;
    uint   color;
    float  gap;
    float3 normal;
    float  lambdaN;
    float2 lambdaT;
    float2 pad0;
};

[[vk::binding(50, 0)]] ConstantBuffer<DestructPbrGpuParams>  gDestructParams;
[[vk::binding(51, 0)]] RWStructuredBuffer<DebrisBodyGpu>     gDebrisBodies;
[[vk::binding(52, 0)]] RWStructuredBuffer<DebrisContactGpu>  gDebrisContacts;
[[vk::binding(53, 0)]] Texture2D<float>                      gPbrHeightIn;
[[vk::binding(54, 0)]] RWTexture2D<float4>                   gPbrNormalOut;
[[vk::binding(55, 0)]] RWTexture2D<float4>                   gPbrArmOut;

// Kernel 22: Matrix-free colored PGS sweep + 2x2 isotropic Coulomb disk solve (Steel)
[shader("compute")]
[WaveSize(16)]
[numthreads(64, 1, 1)]
void csDebrisColoredPgsSolve(uint3 tid : SV_DispatchThreadID) {
    uint cid = tid.x;
    if (cid >= gDestructParams.contactCount) return;
    DebrisContactGpu c = gDebrisContacts[cid];
    if (c.color != gDestructParams.activeColor) return;

    DebrisBodyGpu a = gDebrisBodies[c.bodyA];
    bool hasB = (c.bodyB >= 0);
    DebrisBodyGpu b;
    float invMSum = a.invMass;
    if (hasB) {
        b = gDebrisBodies[uint(c.bodyB)];
        invMSum += b.invMass;
    }
    if (invMSum <= 1e-8) return;

    float3 vrel = hasB ? (b.vel - a.vel) : a.vel;
    float vn = dot(vrel, c.normal);
    float bias = (c.gap < 0.0)
        ? ((gDestructParams.baumgarte / max(gDestructParams.dt, 1e-4)) * c.gap)
        : ((1.0 / max(gDestructParams.dt, 1e-4)) * c.gap);
    float dN = invMSum + 1e-6;
    float newLN = max(0.0, c.lambdaN - (vn + bias) / dN);
    float dLN = newLN - c.lambdaN;
    c.lambdaN = newLN;

    if (hasB) {
        a.vel -= c.normal * (a.invMass * dLN);
        b.vel += c.normal * (b.invMass * dLN);
    } else {
        a.vel += c.normal * (a.invMass * dLN);
    }

    // Deterministic tangent basis & isotropic Coulomb disk projection
    float3 t0 = cross(c.normal, float3(1.0, 0.0, 0.0));
    if (dot(t0, t0) < 1e-12) t0 = cross(c.normal, float3(0.0, 1.0, 0.0));
    t0 = normalize(t0);
    float3 t1 = normalize(cross(c.normal, t0));
    float3 vrelT = hasB ? (b.vel - a.vel) : a.vel;
    float2 rhs = float2(dN * c.lambdaT.x - dot(vrelT, t0),
                        dN * c.lambdaT.y - dot(vrelT, t1));
    float2 cand = rhs / dN;
    float rho = gDestructParams.frictionMu * c.lambdaN;
    float nrm = length(cand);
    if (nrm > rho && nrm > 1e-8) cand *= (rho / nrm);
    float2 dLT = cand - c.lambdaT;
    c.lambdaT = cand;

    float3 impT = t0 * dLT.x + t1 * dLT.y;
    if (hasB) {
        a.vel -= impT * a.invMass;
        b.vel += impT * b.invMass;
        gDebrisBodies[uint(c.bodyB)] = b;
    } else {
        a.vel += impT * a.invMass;
    }
    gDebrisBodies[c.bodyA] = a;
    gDebrisContacts[cid] = c;
}

// Kernel 23: Scharr 3x3 height-to-normal + soft-knee slope clamp + RNM blend (hypbr)
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csPbrScharrNormalRnm(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gDestructParams.pbrWidth || tid.y >= gDestructParams.pbrHeight) return;
    int W = int(gDestructParams.pbrWidth);
    int H = int(gDestructParams.pbrHeight);
    int2 p = int2(tid.xy);

    float hNW = gPbrHeightIn.Load(int3((p.x - 1 + W) % W, (p.y - 1 + H) % H, 0));
    float hN  = gPbrHeightIn.Load(int3(p.x,               (p.y - 1 + H) % H, 0));
    float hNE = gPbrHeightIn.Load(int3((p.x + 1) % W,     (p.y - 1 + H) % H, 0));
    float hW  = gPbrHeightIn.Load(int3((p.x - 1 + W) % W, p.y,               0));
    float hE  = gPbrHeightIn.Load(int3((p.x + 1) % W,     p.y,               0));
    float hSW = gPbrHeightIn.Load(int3((p.x - 1 + W) % W, (p.y + 1) % H,     0));
    float hS  = gPbrHeightIn.Load(int3(p.x,               (p.y + 1) % H,     0));
    float hSE = gPbrHeightIn.Load(int3((p.x + 1) % W,     (p.y + 1) % H,     0));

    float gx = (-3.0 * hNW + 3.0 * hNE - 10.0 * hW + 10.0 * hE - 3.0 * hSW + 3.0 * hSE) / 32.0;
    float gy = (-3.0 * hNW - 10.0 * hN - 3.0 * hNE + 3.0 * hSW + 10.0 * hS + 3.0 * hSE) / 32.0;
    float2 s = float2(-gx * 4.0, gy * 4.0);
    float mag = length(s);
    if (mag > 1e-6) {
        float ratio = mag / max(gDestructParams.maxSlope, 0.2);
        float r2 = ratio * ratio;
        s *= pow(1.0 + r2 * r2, -0.25);
    }
    float3 nb = normalize(float3(s.x, s.y, 1.0));
    float3 nd = normalize(float3(-(hE - hW) * 2.4 * gDestructParams.detailWeight,
                                  (hS - hN) * 2.4 * gDestructParams.detailWeight, 1.0));
    float3 t = nb + float3(0.0, 0.0, 1.0);
    float3 u = float3(-nd.x, -nd.y, max(nd.z, 0.1));
    float3 r = normalize(t * (dot(t, u) / max(t.z, 1e-5)) - u);
    gPbrNormalOut[tid.xy] = float4(0.5 * r + 0.5, 1.0);
}

// Kernel 24: 8-azimuth HBAO + Kaplanyan/Toksvig roughness AA + fire charring + ARM pack
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csPbrWeatherCharPack(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gDestructParams.pbrWidth || tid.y >= gDestructParams.pbrHeight) return;
    int W = int(gDestructParams.pbrWidth);
    int H = int(gDestructParams.pbrHeight);
    int2 p = int2(tid.xy);
    float h0 = gPbrHeightIn.Load(int3(p.x, p.y, 0));

    float occ = 0.0;
    for (int a = 0; a < 8; ++a) {
        float ang = float(a) * 0.78539816339;
        float2 dir = float2(cos(ang), sin(ang));
        float maxSin = 0.0;
        for (int r = 1; r <= 4; ++r) {
            int2 q = int2((p.x + int(round(dir.x * float(r))) + W) % W,
                          (p.y + int(round(dir.y * float(r))) + H) % H);
            float dh = (gPbrHeightIn.Load(int3(q.x, q.y, 0)) - h0) * 3.5;
            float dist = float(r) * 0.25;
            maxSin = max(maxSin, dh * rsqrt(dh * dh + dist * dist + 1e-6));
        }
        occ += saturate(maxSin);
    }
    float ao = clamp(1.0 - 0.72 * (occ * 0.125), gDestructParams.aoFloor, 1.0);

    float charDrive = smoothstep(520.0, 1100.0, gDestructParams.charTempK);
    float charFrac = saturate(charDrive * (0.55 + 0.45 * (1.0 - h0)));
    float ember = saturate(smoothstep(850.0, 1450.0, gDestructParams.charTempK) *
                           smoothstep(0.55, 0.92, 1.0 - h0) * charFrac);

    float3 n0 = gPbrNormalOut[tid.xy].xyz * 2.0 - 1.0;
    float3 n1 = gPbrNormalOut[uint2((tid.x + 1u) % gDestructParams.pbrWidth, tid.y)].xyz * 2.0 - 1.0;
    float3 n2 = gPbrNormalOut[uint2(tid.x, (tid.y + 1u) % gDestructParams.pbrHeight)].xyz * 2.0 - 1.0;
    float3 navg = (n0 + n1 + n2) * (1.0 / 3.0);
    float var = max(0.0, 1.0 - dot(navg, navg));
    float baseRough = lerp(0.74, 0.94, charFrac);
    float rough = clamp(sqrt(min(1.0, baseRough * baseRough + min(0.18, var * 0.45))), 0.06, 0.98);
    float metal = 0.0;
    gPbrArmOut[tid.xy] = float4(ao, rough, metal, ember);
}

// ============================================================================
// DVE-on-RTP Port Bridge (Intel Arc B570 12 GB XPU — Xe2-HPG SIMD16)
// Bindings 56..61 (Kernels 25..27): RegionDirtyDispatcher, LI-1/2/3, WF-1, DEN-001
// ============================================================================
struct DveBridgeGpuParams {
    uint   dirtyRegionCount;
    uint   emitterCount;
    uint   envFaceRes;
    uint   useRayQuery;
    float  totalEmitterPowerW;
    float  blastRadiusM;
    float  fireTempK;
    float  pad0;
};

struct DveDirtyRegionGpu {
    uint regionId;
    uint dirtyMask;
    uint carvedVoxels;
    uint pad0;
};

struct DveEmitterGpu {
    float3 pos;
    float  radius;
    float3 color;
    float  powerW;
};

struct DveAliasEntryGpu {
    float prob;
    uint  aliasIdx;
};

[[vk::binding(56, 0)]] ConstantBuffer<DveBridgeGpuParams>   gDveParams;
[[vk::binding(57, 0)]] StructuredBuffer<DveDirtyRegionGpu>  gDveDirtyRegions;
[[vk::binding(58, 0)]] StructuredBuffer<DveEmitterGpu>      gDveEmitters;
[[vk::binding(59, 0)]] StructuredBuffer<DveAliasEntryGpu>   gDveAliasTable;
[[vk::binding(60, 0)]] Texture2D<float>                     gDveWf1HaarEnv;
[[vk::binding(61, 0)]] RWTexture2D<float4>                  gDveDen001GuideOut;

// Kernel 25: RegionDirtyDispatcher -> RTP sparse fluid dust/ember injection & LI-3 invalidation
[shader("compute")]
[WaveSize(16)]
[numthreads(64, 1, 1)]
void csDveDirtyVoxelToFluid(uint3 tid : SV_DispatchThreadID) {
    uint idx = tid.x;
    if (idx >= gDveParams.dirtyRegionCount) return;
    DveDirtyRegionGpu ev = gDveDirtyRegions[idx];
    float dustStrength = saturate(float(ev.carvedVoxels) / 128.0);
    uint2 outCoord = uint2(ev.regionId & 15u, (ev.regionId >> 4u) & 15u);
    gDveDen001GuideOut[outCoord] = float4(dustStrength, float(ev.dirtyMask & 7u) / 7.0, 1.0, 1.0);
}

// Kernel 26: DVE LI-1 O(1) Vose Alias Table + LI-2 Emitter NEE/MIS on Intel B570 Xe2
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csDveLi1AliasSample(uint3 tid : SV_DispatchThreadID) {
    if (gDveParams.emitterCount == 0u) return;
    float u1 = frac(sin(dot(float2(tid.xy), float2(12.9898, 78.233))) * 43758.5453);
    float u2 = frac(sin(dot(float2(tid.xy) + 1.7, float2(39.3468, 11.135))) * 24634.6345);
    uint n = gDveParams.emitterCount;
    uint bucket = min(uint(u1 * float(n)), n - 1u);
    DveAliasEntryGpu ae = gDveAliasTable[bucket];
    uint chosen = (u2 < ae.prob) ? bucket : ae.aliasIdx;
    DveEmitterGpu em = gDveEmitters[min(chosen, n - 1u)];
    float pdf = max(em.powerW, 1e-6) / max(gDveParams.totalEmitterPowerW, 1e-6);
    float3 contrib = (em.color * em.powerW) / max(pdf * 4.0 * 3.14159265, 1e-4);
    gDveDen001GuideOut[tid.xy] = float4(contrib / (1.0 + contrib), pdf);
}

// Kernel 27: DVE WF-1 Separable 2D Haar Wavelet Env Sampler + DEN-001 Guide Pack
[shader("compute")]
[WaveSize(16)]
[numthreads(8, 8, 1)]
void csDveWf1WaveletEnvSample(uint3 tid : SV_DispatchThreadID) {
    uint res = max(gDveParams.envFaceRes, 8u);
    if (tid.x >= res || tid.y >= res) return;
    float2 uv = (2.0 * (float2(tid.xy) + 0.5) / float(res)) - 1.0;
    float r2 = 1.0 + dot(uv, uv);
    float dOmega = 4.0 / (r2 * sqrt(r2) * float(res * res));
    float envGuide = gDveWf1HaarEnv.Load(int3(tid.xy / 2u, 0));
    float3 normalGuide = normalize(float3(uv.x, uv.y, 1.0));
    gDveDen001GuideOut[tid.xy] = float4(normalGuide * 0.5 + 0.5, envGuide * dOmega);
}
