#ifndef DVE_RESTIR_PATH_TRACER_HLSLI
#define DVE_RESTIR_PATH_TRACER_HLSLI

#include "openpbr_surface.hlsli"

// Clean-room MIT GPU library for real-time path tracing with:
//   - Weighted Reservoir Sampling (RIS) & ReSTIR DI / ReSTIR GI spatio-temporal reuse
//   - World-space distance-adaptive spatial-hash radiance cache
//   - Adaptive per-pixel SPP allocation for OIDN3-denoised frames

struct ReSTIRSample {
    float3 position;    // Light point (DI) or secondary hit point (GI)
    float sourcePdf;    // Candidate proposal PDF (packs to 16-byte boundary)
    float3 normal;      // Sample surface/light normal
    uint primitiveId;   // Light or surface ID (packs to 16-byte boundary)
    float3 radiance;    // Emitted (DI) or outgoing (GI) radiance at sample
    float pad0;         // Explicit std430/DX-layout 16-byte alignment padding
};

struct ReSTIRReservoir {
    ReSTIRSample sample;
    float weightSum;
    float targetPdf;
    float W;            // Unbiased contribution weight = weightSum / (M * targetPdf)
    uint M;             // Number of candidates seen
};

ReSTIRReservoir EmptyReSTIRReservoir() {
    ReSTIRReservoir r;
    r.sample.position = float3(0.0F, 0.0F, 0.0F);
    r.sample.sourcePdf = 0.0F;
    r.sample.normal = float3(0.0F, 1.0F, 0.0F);
    r.sample.primitiveId = 0U;
    r.sample.radiance = float3(0.0F, 0.0F, 0.0F);
    r.sample.pad0 = 0.0F;
    r.weightSum = 0.0F;
    r.targetPdf = 0.0F;
    r.W = 0.0F;
    r.M = 0U;
    return r;
}

float ReSTIRLuminance(float3 rgb) {
    return max(dot(rgb, float3(0.2126F, 0.7152F, 0.0722F)), 0.0F);
}

bool ReSTIRUpdateReservoir(
    inout ReSTIRReservoir r,
    ReSTIRSample candidate,
    float weight,
    float targetPdf,
    float rand01
) {
    r.M += 1U;
    if (!(weight > 0.0F) || !isfinite(weight)) {
        return false;
    }
    r.weightSum += weight;
    if (rand01 * r.weightSum < weight) {
        r.sample = candidate;
        r.targetPdf = targetPdf;
        return true;
    }
    return false;
}

void ReSTIRFinalizeReservoir(inout ReSTIRReservoir r, float maxW) {
    if (r.M > 0U && r.targetPdf > 1e-7F) {
        float w = r.weightSum / (float(r.M) * r.targetPdf);
        r.W = isfinite(w) ? clamp(w, 0.0F, maxW) : 0.0F;
    } else {
        r.W = 0.0F;
    }
}

// Solid-angle shift Jacobian when reusing sample point q from pixel A to pixel B.
float ReSTIRShiftJacobian(float3 posOld, float3 posNew, float3 samplePos, float3 sampleNormal) {
    float3 dOld = posOld - samplePos;
    float3 dNew = posNew - samplePos;
    float distSqOld = max(dot(dOld, dOld), 1e-6F);
    float distSqNew = max(dot(dNew, dNew), 1e-6F);
    float cosOld = abs(dot(sampleNormal, dOld / sqrt(distSqOld)));
    float cosNew = abs(dot(sampleNormal, dNew / sqrt(distSqNew)));
    if (cosOld < 1e-4F) {
        return 0.0F;
    }
    float j = (cosNew / cosOld) * (distSqOld / distSqNew);
    return clamp(j, 0.0F, 10.0F);
}

bool ReSTIRGeometricSimilar(
    float3 normalA,
    float depthA,
    float3 normalB,
    float depthB,
    float normalDotThreshold,
    float relDepthThreshold
) {
    if (dot(normalA, normalB) < normalDotThreshold) {
        return false;
    }
    float relDiff = abs(depthA - depthB) / max(depthA, 1e-4F);
    return relDiff <= relDepthThreshold;
}

bool ReSTIRMergeReservoir(
    inout ReSTIRReservoir dst,
    ReSTIRReservoir src,
    float newTargetPdf,
    float jacobian,
    float rand01,
    uint maxM
) {
    if (src.M == 0U || src.W <= 0.0F || jacobian <= 0.0F) {
        return false;
    }
    uint clampedM = min(src.M, maxM);
    float weight = newTargetPdf * src.W * float(clampedM) * jacobian;
    dst.M += clampedM;
    if (!(weight > 0.0F) || !isfinite(weight)) {
        return false;
    }
    dst.weightSum += weight;
    if (rand01 * dst.weightSum < weight) {
        dst.sample = src.sample;
        dst.targetPdf = newTargetPdf;
        return true;
    }
    return false;
}

// --- World-Space Distance-Adaptive Spatial-Hash Radiance Cache ---

struct RadianceHashCell {
    uint checksum;
    uint sampleCount;
    float3 radianceSum;
    float pad0;
};

uint RadianceHashMix(uint x) {
    x ^= x >> 16U;
    x *= 0x7feb352dU;
    x ^= x >> 15U;
    x *= 0x846ca68bU;
    x ^= x >> 16U;
    return x;
}

void ComputeRadianceHashKey(
    float3 worldPos,
    float3 worldNormal,
    float3 cameraPos,
    float baseCellSize,
    out uint hashBucket,
    out uint checksum
) {
    float camDist = length(worldPos - cameraPos);
    float lodFloat = floor(log2(max(camDist * 0.25F, 1.0F)));
    uint lodLevel = uint(clamp(lodFloat, 0.0F, 12.0F));
    float safeCell = (baseCellSize == baseCellSize) ? clamp(baseCellSize, 1e-3F, 1e4F) : 0.25F;
    float cellSize = safeCell * exp2(float(lodLevel));

    float3 cellF = worldPos / cellSize;
    cellF = float3((cellF.x == cellF.x) ? clamp(cellF.x, -1e8F, 1e8F) : 0.0F,
                   (cellF.y == cellF.y) ? clamp(cellF.y, -1e8F, 1e8F) : 0.0F,
                   (cellF.z == cellF.z) ? clamp(cellF.z, -1e8F, 1e8F) : 0.0F);
    int3 cell = int3(floor(cellF));
    // Quantize normal to 6 principal cube faces for directional cache coherence
    float3 an = abs(worldNormal);
    uint nFace = 0U;
    if (an.x >= an.y && an.x >= an.z) {
        nFace = (worldNormal.x >= 0.0F) ? 0U : 1U;
    } else if (an.y >= an.z) {
        nFace = (worldNormal.y >= 0.0F) ? 2U : 3U;
    } else {
        nFace = (worldNormal.z >= 0.0F) ? 4U : 5U;
    }

    uint h0 = RadianceHashMix(uint(cell.x) * 73856093U ^ uint(cell.y) * 19349663U ^
                              uint(cell.z) * 83492791U ^ (lodLevel * 2654435761U) ^ (nFace * 1597334677U));
    uint h1 = RadianceHashMix(uint(cell.x) * 0x9e3779b1U ^ uint(cell.y) * 0x85ebca77U ^
                              uint(cell.z) * 0xc2b2ae3dU ^ ((lodLevel << 4U) | nFace));
    hashBucket = h0 & 16383U; // matches the CPU radiance cache table size
    checksum = max(h1, 1U); // 0 reserved for empty slot
}

// Adaptive SPP controller: raises sample count where temporal luminance variance or motion is high.
uint ComputeAdaptiveSpp(float luminanceVariance, float motionPixels, uint minSpp, uint maxSpp) {
    float varNorm = saturate(sqrt(max(luminanceVariance, 0.0F)) * 2.5F);
    float motNorm = saturate(motionPixels * 0.125F);
    float need = max(varNorm, motNorm);
    uint loSpp = min(minSpp, maxSpp);
    uint hiSpp = max(minSpp, maxSpp);
    float sppF = lerp(float(loSpp), float(hiSpp), need);
    return clamp(uint(round(sppF)), loSpp, hiSpp);
}

#endif // DVE_RESTIR_PATH_TRACER_HLSLI
