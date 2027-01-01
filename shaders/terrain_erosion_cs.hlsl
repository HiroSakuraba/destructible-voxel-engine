// GPU compute shader for parallel shallow-water hydraulic & thermal terrain erosion.
// Ping-pongs height/water/sediment cells (float4: x=height, y=water, z=sediment, w=bedrock)
// across 2D terrain heightfields on Vulkan (Intel Arc B580 / NVIDIA / AMD).
#include "common/live_bindings.hlsli"

DVE_LIVE_BIND(0, 0) cbuffer TerrainErosionConstants : register(b0) {
    uint gWidth;
    uint gHeight;
    float gDt;
    float gRainRate;

    float gEvaporation;
    float gErosionRate;
    float gDepositionRate;
    float gCapacityFactor;

    float gTalusAngle;
    float gThermalRate;
    float gCellSize;
    uint gStepIndex;
};

DVE_LIVE_BIND(1, 0) StructuredBuffer<float4> gCellsIn : register(t0);
DVE_LIVE_BIND(2, 0) RWStructuredBuffer<float4> gCellsOut : register(u0);

float4 LoadCell(int x, int y) {
    const int cx = clamp(x, 0, int(gWidth) - 1);
    const int cy = clamp(y, 0, int(gHeight) - 1);
    return gCellsIn[uint(cy) * gWidth + uint(cx)];
}

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gWidth || tid.y >= gHeight) return;
    const int x = int(tid.x);
    const int y = int(tid.y);

    const float4 c = LoadCell(x, y);
    float h = c.x;
    float w = c.y + gRainRate * gDt;
    float s = c.z;
    const float bedrock = c.w;

    const float4 nL = LoadCell(x - 1, y);
    const float4 nR = LoadCell(x + 1, y);
    const float4 nD = LoadCell(x, y - 1);
    const float4 nU = LoadCell(x, y + 1);

    const float surf = h + w;
    const float dL = surf - (nL.x + nL.y);
    const float dR = surf - (nR.x + nR.y);
    const float dD = surf - (nD.x + nD.y);
    const float dU = surf - (nU.x + nU.y);

    const float outL = max(0.0F, dL);
    const float outR = max(0.0F, dR);
    const float outD = max(0.0F, dD);
    const float outU = max(0.0F, dU);
    const float totalOut = outL + outR + outD + outU;
    const float kOut = totalOut > 1.0e-6F ? min(1.0F, (w * 0.5F) / totalOut) : 0.0F;
    const float waterOut = totalOut * kOut;

    const float inL = max(0.0F, -dL) * min(0.5F, nL.y / max(-dL, 1.0e-4F));
    const float inR = max(0.0F, -dR) * min(0.5F, nR.y / max(-dR, 1.0e-4F));
    const float inD = max(0.0F, -dD) * min(0.5F, nD.y / max(-dD, 1.0e-4F));
    const float inU = max(0.0F, -dU) * min(0.5F, nU.y / max(-dU, 1.0e-4F));
    const float waterIn = (inL + inR + inD + inU) * 0.25F;

    w = max(0.0F, w - waterOut * 0.25F + waterIn);

    // Velocity & slope magnitude drive sediment carrying capacity
    const float gx = (nR.x - nL.x) / max(2.0F * gCellSize, 1.0e-4F);
    const float gy = (nU.x - nD.x) / max(2.0F * gCellSize, 1.0e-4F);
    const float slope = sqrt(gx * gx + gy * gy);
    const float speed = sqrt(max(0.0F, waterOut + waterIn)) * (0.35F + slope);
    const float capacity = max(0.001F, gCapacityFactor * speed * max(slope, 0.02F) * w);

    // Advect neighbor sediment gently along inflow
    const float sAvg = 0.25F * (nL.z + nR.z + nD.z + nU.z);
    s = lerp(s, sAvg, saturate(waterIn * 1.5F));

    if (s < capacity) {
        const float erode = min((capacity - s) * gErosionRate * gDt, max(0.0F, h - bedrock));
        h -= erode;
        s += erode;
    } else {
        const float deposit = (s - capacity) * gDepositionRate * gDt;
        h += deposit;
        s = max(0.0F, s - deposit);
    }

    // Thermal talus relaxation on overly steep slopes
    const float talusH = gTalusAngle * gCellSize;
    const float thL = max(0.0F, (h - nL.x) - talusH) - max(0.0F, (nL.x - h) - talusH);
    const float thR = max(0.0F, (h - nR.x) - talusH) - max(0.0F, (nR.x - h) - talusH);
    const float thD = max(0.0F, (h - nD.x) - talusH) - max(0.0F, (nD.x - h) - talusH);
    const float thU = max(0.0F, (h - nU.x) - talusH) - max(0.0F, (nU.x - h) - talusH);
    const float thermalDelta = clamp((thL + thR + thD + thU) * 0.125F * gThermalRate * gDt, -0.25F, 0.25F);
    h = max(bedrock, h - thermalDelta);

    // Evaporation
    w *= saturate(1.0F - gEvaporation * gDt);

    gCellsOut[tid.y * gWidth + tid.x] = float4(h, w, s, bedrock);
}
