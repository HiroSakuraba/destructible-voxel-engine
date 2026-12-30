#ifndef DVE_MATERIAL_MAPPING_HLSLI
#define DVE_MATERIAL_MAPPING_HLSLI

static const uint kMaterialMappingUV0 = 0u;
static const uint kMaterialMappingUV1 = 1u;
static const uint kMaterialMappingWorldTriplanar = 2u;
static const uint kMaterialMappingObjectTriplanar = 3u;

static const uint kHeightMappingOff = 0u;
static const uint kHeightMappingOffsetParallax = 1u;
static const uint kHeightMappingSteepParallax = 2u;
static const uint kHeightMappingParallaxOcclusion = 3u;
static const uint kNoMaterialTexture = 0xFFFFFFFFu;
static const uint kMaterialFlagDoubleSided = 1u << 0u;
static const uint kMaterialFlagBaseColorSrgb = 1u << 1u;
static const uint kMaterialFlagEmissiveSrgb = 1u << 2u;
static const uint kMaterialFlagDetailBaseColorSrgb = 1u << 3u;
static const uint kMaterialFlagNormalBc5 = 1u << 4u;
static const uint kMaterialFlagVoxelOrmOcclusion = 1u << 5u;
static const uint kMaterialFlagSeparateOcclusion = 1u << 6u;

// Returns a legacy-compatible [0,1] XYZ normal. BC5_UNORM supplies just RG;
// the original Z is discarded by compression and must be reconstructed from
// the two sampled channels. Clamp outside-unit XY after GPU interpolation and
// guard flat/degenerate samples before normalization. No sRGB conversion.
float3 DecodeMaterialNormalSample(float3 sampled, uint mappingFlags) {
    if ((mappingFlags & kMaterialFlagNormalBc5) == 0u) return sampled;
    const float2 xy = sampled.xy * 2.0f - 1.0f;
    const float z = sqrt(max(0.0f, 1.0f - dot(xy, xy)));
    const float3 n = float3(xy, z);
    const float3 unit = n * rsqrt(max(dot(n, n), 1.0e-12f));
    return saturate(unit * 0.5f + 0.5f);
}

struct PolygonMaterialMappingRecord {
    uint mappingMode;
    uint heightMode;
    uint baseColorTexture;
    uint metallicRoughnessTexture;

    uint normalTexture;
    uint emissiveTexture;
    uint opacityTexture;
    uint heightTexture;

    uint detailBaseColorTexture;
    uint detailNormalTexture;
    uint detailRoughnessTexture;
    uint baseTexcoord;

    uint normalTexcoord;
    uint heightTexcoord;
    uint detailTexcoord;
    uint mappingFlags;

    float baseScaleX;
    float baseScaleY;
    float baseOffsetX;
    float baseOffsetY;

    float baseRotationRadians;
    float triplanarScale;
    float triplanarBlendSharpness;
    float detailScaleX;

    float detailScaleY;
    float detailOffsetX;
    float detailOffsetY;
    float detailRotationRadians;

    float detailColorStrength;
    float detailNormalStrength;
    float detailRoughnessStrength;
    float detailFadeStartMeters;

    float detailFadeEndMeters;
    float heightScale;
    float heightReferencePlane;
    float maximumParallaxDistanceMeters;

    uint minimumHeightSteps;
    uint maximumHeightSteps;
    uint refinementSteps;
    float normalScale;

    float detailNormalScale;
    float alphaCutoff;
    uint additionalTexcoords;
    uint reserved2;
};

float2 TransformMaterialUV(float2 uv, float2 scale, float2 offset, float rotationRadians) {
    const float cosine = cos(rotationRadians);
    const float sine = sin(rotationRadians);
    const float2 scaled = uv * scale;
    return float2(cosine * scaled.x - sine * scaled.y,
                  sine * scaled.x + cosine * scaled.y) + offset;
}

float3 MaterialTriplanarWeights(float3 surfaceNormal, float blendSharpness) {
    const float3 powered = pow(max(abs(surfaceNormal), 1.0e-6f), max(blendSharpness, 1.0e-4f));
    return powered / max(powered.x + powered.y + powered.z, 1.0e-6f);
}

void MaterialTriplanarCoordinates(float3 position, float scale, out float2 xProjection,
                                  out float2 yProjection, out float2 zProjection) {
    const float safeScale = max(abs(scale), 1.0e-6f);
    xProjection = position.zy * safeScale;
    yProjection = position.xz * safeScale;
    zProjection = position.xy * safeScale;
}

float MaterialDetailFade(float cameraDistanceMeters, float fadeStartMeters,
                         float fadeEndMeters) {
    if (fadeEndMeters <= fadeStartMeters) return cameraDistanceMeters <= fadeStartMeters ? 1.0f : 0.0f;
    const float alpha = saturate((cameraDistanceMeters - fadeStartMeters) /
                                 (fadeEndMeters - fadeStartMeters));
    return 1.0f - alpha * alpha * (3.0f - 2.0f * alpha);
}

float3 ReorientTriplanarNormalX(float3 tangentNormal, float axisSign) {
    return normalize(float3(tangentNormal.z * axisSign, tangentNormal.y, tangentNormal.x));
}
float3 ReorientTriplanarNormalY(float3 tangentNormal, float axisSign) {
    return normalize(float3(tangentNormal.x, tangentNormal.z * axisSign, tangentNormal.y));
}
float3 ReorientTriplanarNormalZ(float3 tangentNormal, float axisSign) {
    return normalize(float3(tangentNormal.x, tangentNormal.y, tangentNormal.z * axisSign));
}

// GPU twin of dve::apply_parallax_mapping (src/material_mapping.cpp): supports OffsetParallax,
// SteepParallax, and ParallaxOcclusion with binary refinement, distance/grazing/footprint fade,
// and SampleGrad mip consistency. Height textures store depth below the shell top (0 = top, 1 = deep).
uint MaterialParallaxStepCount(float3 tangentView, PolygonMaterialMappingRecord m) {
    const uint minSteps = clamp(m.minimumHeightSteps, 1u, 128u);
    const uint maxSteps = clamp(max(m.maximumHeightSteps, minSteps), minSteps, 128u);
    const float ndv = saturate(tangentView.z);
    return (uint)round(lerp((float)maxSteps, (float)minSteps, ndv));
}

float2 ApplyMaterialParallaxMapping(
    float2 uv,
    float3 tangentSpaceViewDirection,
    float cameraDistanceMeters,
    PolygonMaterialMappingRecord m,
    Texture2D<float4> heightTexture,
    SamplerState heightSampler,
    float2 dx,
    float2 dy,
    out float outLayerDepth,
    out bool outHit) {
    outLayerDepth = m.heightReferencePlane;
    outHit = false;
    if (m.heightMode == kHeightMappingOff || m.heightScale <= 0.0f ||
        m.maximumParallaxDistanceMeters <= 0.0f ||
        cameraDistanceMeters >= m.maximumParallaxDistanceMeters) {
        return uv;
    }
    const float vLenSq = dot(tangentSpaceViewDirection, tangentSpaceViewDirection);
    if (vLenSq <= 1.0e-12f) return uv;
    const float3 view = tangentSpaceViewDirection * rsqrt(vLenSq);
    if (view.z <= 0.0f) return uv;
    const float viewZ = max(view.z, 0.08f);
    const float distanceFade = saturate(1.0f - cameraDistanceMeters / m.maximumParallaxDistanceMeters);
    const float grazingFade = saturate(view.z / 0.08f);
    const float pixelFootprintUv = max(length(dx), length(dy));
    const float projectedFade = pixelFootprintUv > 0.0f
        ? saturate(m.heightScale / pixelFootprintUv) : 1.0f;
    if (projectedFade <= 1.0e-4f) return uv;
    const float scale = m.heightScale * distanceFade * grazingFade * projectedFade;
    const float2 dir = (view.xy / viewZ) * scale;

    if (m.heightMode == kHeightMappingOffsetParallax) {
        const float h = saturate(heightTexture.SampleGrad(heightSampler, uv, dx, dy).r);
        outLayerDepth = h;
        outHit = true;
        return uv - dir * (h - m.heightReferencePlane);
    }

    const uint desired = MaterialParallaxStepCount(view, m);
    const uint steps = max(1u, (uint)ceil((float)desired * projectedFade));
    float lo = 0.0f;
    float hi = 0.0f;
    float h = saturate(heightTexture.SampleGrad(heightSampler, uv + dir * m.heightReferencePlane, dx, dy).r);
    bool crossing = hi >= h;
    [loop] for (uint i = 1u; i <= steps && !crossing; ++i) {
        lo = hi;
        hi = (float)i / (float)steps;
        const float2 q = uv - dir * (hi - m.heightReferencePlane);
        h = saturate(heightTexture.SampleGrad(heightSampler, q, dx, dy).r);
        crossing = hi >= h;
    }
    if (!crossing) return uv;
    if (m.heightMode == kHeightMappingParallaxOcclusion) {
        const uint refine = min(m.refinementSteps, 16u);
        [loop] for (uint i = 0u; i < refine && hi > lo; ++i) {
            const float mid = (lo + hi) * 0.5f;
            const float2 q = uv - dir * (mid - m.heightReferencePlane);
            const float hm = saturate(heightTexture.SampleGrad(heightSampler, q, dx, dy).r);
            if (mid < hm) lo = mid; else hi = mid;
        }
    }
    outLayerDepth = (m.heightMode == kHeightMappingSteepParallax) ? hi : (lo + hi) * 0.5f;
    outHit = true;
    return uv - dir * (outLayerDepth - m.heightReferencePlane);
}

// GPU twin of dve::parallax_height_shadow (src/material_mapping.cpp): returns 1 when lit,
// 0 when occluded by shallower height samples along the tangent-space light vector.
float MaterialParallaxHeightShadow(
    float2 uv,
    float layerDepth,
    float3 tangentSpaceLightDirection,
    PolygonMaterialMappingRecord m,
    Texture2D<float4> heightTexture,
    SamplerState heightSampler,
    float2 dx,
    float2 dy,
    uint maximumSteps) {
    if (m.heightMode == kHeightMappingOff || m.heightScale <= 0.0f || layerDepth <= 1.0e-4f || maximumSteps == 0u) {
        return 1.0f;
    }
    const float lLenSq = dot(tangentSpaceLightDirection, tangentSpaceLightDirection);
    if (lLenSq <= 1.0e-12f) return 1.0f;
    const float3 light = tangentSpaceLightDirection * rsqrt(lLenSq);
    if (light.z <= 0.0f) return 0.0f;
    const uint steps = min(maximumSteps, 32u);
    const float2 dir = (light.xy / max(light.z, 0.08f)) * m.heightScale;
    [loop] for (uint i = 1u; i <= steps; ++i) {
        const float t = layerDepth * ((float)i / (float)steps);
        const float2 q = uv + dir * t;
        const float h = saturate(heightTexture.SampleGrad(heightSampler, q, dx, dy).r);
        if (layerDepth - t > h + 1.0e-3f) return 0.0f;
    }
    return 1.0f;
}

// GPU twins of dve::blend_detail_{color,normal,roughness} (src/material_mapping.cpp).
float3 BlendDetailColor(float3 baseColor, float3 detailColor, float strength) {
    const float amount = saturate(strength);
    return baseColor * (1.0f + (detailColor * 2.0f - 1.0f) * amount);
}

float BlendDetailRoughness(float baseRoughness, float detailRoughness, float strength) {
    const float signedDetail = detailRoughness * 2.0f - 1.0f;
    return saturate(baseRoughness + signedDetail * saturate(strength));
}

float3 BlendDetailNormal(float3 baseNormal, float3 detailNormal, float strength) {
    const float3 b = normalize(baseNormal);
    const float3 d = normalize(detailNormal);
    const float amount = saturate(strength);
    return normalize(float3(
        b.x + d.x * amount,
        b.y + d.y * amount,
        b.z * (1.0f + (max(0.0f, d.z) - 1.0f) * amount)));
}

#endif
