#include "common/compiler.hlsli"
#include "common/material_record.hlsli"
#include "common/material_mapping.hlsli"
#include "common/environment_ibl.hlsli"
#include "common/spherical_harmonic_exponentials.hlsli"
#include "common/cascaded_shadow_map.hlsli"
#include "common/lamp_maps.hlsli"
#include "common/local_light_probes.hlsli"

#include "common/live_bindings.hlsli"
#define DVE_LIVE_SURFACE_EXTRAS
#include "common/material_surface_detail.hlsli"
// What the shared material tables do not carry (src/player/effects_scene.cpp). Without it the live renderer binds
// zeros and every surface has record 0: nothing extra.
DVE_LIVE_BIND(6,0) StructuredBuffer<uint4> gEffectsFrame : register(t47);
DVE_LIVE_BIND(7,0) StructuredBuffer<uint4> gEffectsBulk : register(t48);
#include "common/surface_layers.hlsli"
#include "common/glass_frame.hlsli"
#include "common/surface_tables.hlsli"
#include "common/surface_extras.hlsli"
#include "common/ground_fields.hlsli"
#include "common/ground_lookup.hlsli"
#include "common/live_material_sampling.hlsli"
// Scratches, flakes, wax and the rest (dve/surface_wear.hpp) at this pixel
static bool gWorn = false;
#include "common/worn_surface.hlsli"
DVE_LIVE_BIND(14,3) StructuredBuffer<uint> gLayerData : register(t37);
#include "common/layered_surface.hlsli"
DVE_LIVE_IMAGE(0,2) TextureCube<float4> gDiffuseIrradiance : register(t18);
DVE_LIVE_IMAGE(1,2) TextureCube<float4> gSpecularPrefilter : register(t19);
DVE_LIVE_IMAGE(2,2) Texture2D<float2> gEnvironmentBrdfLut : register(t20);
// The environment bind group always supplies 56 uint32s. Word 52 is a
// validity marker; 0 means no fitted probe and selects the legacy split-sum.
DVE_LIVE_BIND(3,2) StructuredBuffer<uint> gSheSpecularCoefficients : register(t43);
DVE_LIVE_IMAGE(11,3) Texture2D<float> gCascadedStaticShadowDepth : register(t22);
DVE_LIVE_IMAGE(12,3) Texture2D<float> gCascadedDynamicShadowDepth : register(t25);
DVE_LIVE_BIND(0,3) StructuredBuffer<MaterialRecord> gLiveMaterialRecords : register(t26);
DVE_LIVE_BIND(1,3) StructuredBuffer<PolygonMaterialMappingRecord> gLiveMaterialMappings : register(t27);
DVE_LIVE_BIND(13,3) StructuredBuffer<SurfaceDetailRecord> gLiveSurfaceDetails : register(t33);
DVE_LIVE_IMAGE(2,3) Texture2D<float4> gLiveBaseColorTexture : register(t28);
DVE_LIVE_IMAGE(3,3) Texture2D<float4> gLiveMetallicRoughnessTexture : register(t29);
DVE_LIVE_IMAGE(4,3) Texture2D<float4> gLiveNormalTexture : register(t30);
DVE_LIVE_IMAGE(5,3) Texture2D<float4> gLiveEmissiveTexture : register(t31);
DVE_LIVE_IMAGE(6,3) Texture2D<float4> gLiveOpacityTexture : register(t32);
DVE_LIVE_IMAGE(7,3) Texture2D<float4> gLiveHeightTexture : register(t64);
DVE_LIVE_IMAGE(8,3) Texture2D<float4> gLiveDetailBaseColorTexture : register(t65);
DVE_LIVE_IMAGE(9,3) Texture2D<float4> gLiveDetailNormalTexture : register(t66);
DVE_LIVE_IMAGE(10,3) Texture2D<float4> gLiveDetailRoughnessTexture : register(t67);
DVE_LIVE_IMAGE(15,3) Texture2D<float4> gLiveOcclusionTexture : register(t78);
DVE_LIVE_IMAGE(0,2) SamplerState gEnvironmentSampler : register(s1);
DVE_LIVE_IMAGE(1,2) SamplerState gSpecularSampler : register(s5);
DVE_LIVE_IMAGE(2,2) SamplerState gBrdfSampler : register(s6);
DVE_LIVE_IMAGE(11,3) SamplerComparisonState gCascadedShadowSampler : register(s2);
DVE_LIVE_IMAGE(12,3) SamplerComparisonState gDynamicShadowSampler : register(s7);
DVE_LIVE_IMAGE(2,3) SamplerState gBaseColorSampler : register(s8);
DVE_LIVE_IMAGE(3,3) SamplerState gMetallicRoughnessSampler : register(s9);
DVE_LIVE_IMAGE(4,3) SamplerState gNormalSampler : register(s10);
DVE_LIVE_IMAGE(5,3) SamplerState gEmissiveSampler : register(s11);
DVE_LIVE_IMAGE(6,3) SamplerState gOpacitySampler : register(s12);
DVE_LIVE_IMAGE(7,3) SamplerState gHeightSampler : register(s26);
DVE_LIVE_IMAGE(8,3) SamplerState gDetailBaseColorSampler : register(s27);
DVE_LIVE_IMAGE(9,3) SamplerState gDetailNormalSampler : register(s28);
DVE_LIVE_IMAGE(10,3) SamplerState gDetailRoughnessSampler : register(s29);
DVE_LIVE_IMAGE(15,3) SamplerState gLiveOcclusionSampler : register(s31);
// Screen-space ambient occlusion (.r, 1 = open). Frame set binding 1; the live renderer binds a
// 1x1 white fallback when the frame has none, so the factor is then exactly 1.
DVE_LIVE_IMAGE(1,0) Texture2D<float4> gAmbientOcclusion : register(t41);
DVE_LIVE_IMAGE(1,0) SamplerState gAmbientOcclusionSampler : register(s13);
// Traced indirect diffuse light (frame set binding 2): .rgb radiance, .a 1 = use instead of the
// environment's diffuse integral. The 1x1 fallback has .a = 0.
DVE_LIVE_IMAGE(2,0) Texture2D<float4> gIndirectLight : register(t42);
DVE_LIVE_IMAGE(2,0) SamplerState gIndirectLightSampler : register(s14);
DVE_LIVE_IMAGE(10,0) Texture2D<float4> gWetMap : register(t62); // how wet each place is (player_wet_map_ps.hlsl); a single pixel: as wet as gWet says
DVE_LIVE_IMAGE(10,0) SamplerState gWetMapSampler : register(s24);
DVE_LIVE_BIND(0,0) cbuffer LiveEnvironmentFrameConstants : register(b8) {
    float4x4 gViewProjection;float4 gEnvironmentParameters;float4 gCameraWorldPosition;
    // Direct sunlight and cascaded shadows (GpuLiveSunConstants). All zero = IBL only, the
    // behaviour before v2.36: renderers that never write these bytes get zeros.
    float4 gSunDirectionIntensity;      // xyz unit vector towards the sun; w radiance scale
    float4 gSunColorShadowStrength;     // rgb sun colour; w shadow strength 0..1
    float4 gCameraForwardCascadeCount;  // xyz camera forward; w cascade count (0 = unshadowed)
    float4 gCascadeSplitFar;            // view-depth far bound of each cascade, metres
    float4 gShadowAtlasTexelBias;       // xy atlas texel size; z receiver bias m; w normal bias m
    float4 gCascadeCenterRadius[4];
    float4 gCascadeRight[4];
    float4 gCascadeUp[4];
    float4 gCascadeForward[4];
    float4 gCascadeDepth[4];            // x minimum, y maximum absolute light depth
    float4 gCascadeAtlasScaleOffset[4]; // xy tile scale, zw tile offset in atlas UV
    float4 gCloudShade, gCloudField;    // shadows of the clouds (common/cloud_shade.hlsli); zero: none
    // Unshadowed point lights (GpuLivePointLights); a zero count adds nothing.
    float4 gPointLightCount;            // x; for the tracing pass: y strength of the sky's light, z 1: write the shade of plants
    float4 gPointLightPosition[4];      // xyz metres, w source radius
    float4 gPointLightIntensity[4];     // rgb radiant intensity
    float4 gUvPlace, gUvWay, gUvMore;   // the black light (GpuLiveOtherLight): common/black_light.hlsli
    float4 gBand, gBandMore;            // what the eye takes in
    float4 gLamp[16], gUvShadow, gShadowGrid; // four lamps of four rows (place and strength, way and cone, colour and reach, shadow maps); the black light's maps; common/lamp_maps.hlsli
    float4 gWet, gRainPlace, gRainFall, gWetPlace; // rain on the ground: common/wet_ground.hlsli
};
#include "common/cloud_shade.hlsli"
#include "common/wet_ground.hlsli"
#include "common/black_light.hlsli"
#include "common/other_light.hlsli"
float InfraredLamp(float3 p, float3 n, float wrap) {
    // With shadow maps off the camera forward is not written; the lamp still shines where the eye looks, so fall back rather than normalize zero.
    const float3 forward = dot(gCameraForwardCascadeCount.xyz, gCameraForwardCascadeCount.xyz) > 0.0F ? normalize(gCameraForwardCascadeCount.xyz) : float3(0, 0, -1);
    return UltravioletAt(float4(gCameraWorldPosition.xyz, gBand.z), float4(forward, gBand.w), float4(0, 0, -1, gBandMore.x), p, n, wrap);
}

// What the screen pass found at this pixel: ambient occlusion, contact shadows of the sun, the lamp and the black light
static float4 gScreenShade = 1.0F;
static float gShadowTurn = 0.0F;
static const float2 kShadowDisk[12] = {
    float2(0.4082F, 0.0000F), float2(-0.5214F, 0.4776F), float2(0.0798F, -0.9094F), float2(0.6572F, 0.8572F),
    float2(-1.2060F, -0.2133F), float2(1.1425F, -0.7267F), float2(-0.3821F, 1.4215F), float2(-0.7288F, -1.4032F),
    float2(1.5811F, 0.5774F), float2(-1.6449F, 0.6790F), float2(0.7929F, -1.6945F), float2(0.5860F, 1.8681F)}; // texels
// Percentage-closer sample of one cascade tile, clamped to the tile interior (the atlas has no
// gutters). 1 = lit. Static and dynamic layers are both depth atlases of the same layout.
// Twelve places on a disk, turned from pixel to pixel: no steps along the edge as with a 3x3 box.
float LiveShadowTile(Texture2D<float> atlas, SamplerComparisonState comparison, float2 uv,
                     float depth, float4 scaleOffset, float2 texel) {
    const float2 tileMinimum = scaleOffset.zw + 0.5F * texel;
    const float2 tileMaximum = scaleOffset.zw + scaleOffset.xy - 0.5F * texel;
    float2 turn; sincos(gShadowTurn, turn.y, turn.x); const float4 turned = float4(turn, -turn.y, turn.x) * texel.xyxy;
    float sum = 0.0F;
    [unroll] for (uint i = 0u; i < 12u; ++i)
        sum += atlas.SampleCmpLevelZero(comparison, clamp(uv + kShadowDisk[i].x * turned.xy + kShadowDisk[i].y * turned.zw, tileMinimum, tileMaximum), depth);
    return sum / 12.0F;
}

void BeginShade(float2 pixel) {
    uint width, height; gAmbientOcclusion.GetDimensions(width, height);
    gScreenShade = gAmbientOcclusion.SampleLevel(gAmbientOcclusionSampler, pixel / float2(max(width, 1u), max(height, 1u)), 0.0F);
    gShadowTurn = 6.2831853F * frac(52.9829189F * frac(dot(floor(pixel), float2(0.06711056F, 0.00583715F))));
}
// `covered` says whether this cascade's tile reaches the receiver at all; outside it the
// answer is 1 (lit) for want of a map, which must not be faded towards (see LiveSunMaps).
DVE_NOINLINE float LiveSunCascade(uint c, float3 worldPosition, float3 geometricNormal, out bool covered) {
    covered = false;
    const float radius = max(gCascadeCenterRadius[c].w, 1.0e-5F);
    // Normal offset scales with the cascade's texel footprint so distant cascades do not acne.
    const float texelMeters = 2.0F * radius * gShadowAtlasTexelBias.x / max(gCascadeAtlasScaleOffset[c].x, 1.0e-6F);
    const float3 p = worldPosition + geometricNormal * (gShadowAtlasTexelBias.w + texelMeters);
    const float3 relative = p - gCascadeCenterRadius[c].xyz;
    const float2 tileUv = float2(dot(relative, gCascadeRight[c].xyz), -dot(relative, gCascadeUp[c].xyz)) / radius * 0.5F + 0.5F;
    if (any(tileUv < 0.0F) || any(tileUv > 1.0F)) return 1.0F;
    const float range = max(gCascadeDepth[c].y - gCascadeDepth[c].x, 1.0e-5F);
    const float depth = (dot(p, gCascadeForward[c].xyz) - gCascadeDepth[c].x - gShadowAtlasTexelBias.z) / range;
    if (depth > 1.0F) return 1.0F;
    covered = true;
    if (gCascadeDepth[0].z > 0.0F) {
        ShadowLens l; l.wide = radius; l.nearest = gCascadeDepth[c].x; l.farthest = gCascadeDepth[c].y; l.lamp = 0.0F; l.size = gCascadeDepth[0].z;
        return SoftShadow(gCascadedStaticShadowDepth, gCascadedShadowSampler, gCascadedDynamicShadowDepth, gDynamicShadowSampler, l, tileUv, dot(p, gCascadeForward[c].xyz) - gShadowAtlasTexelBias.z,
                          float3(dot(geometricNormal, gCascadeRight[c].xyz), dot(geometricNormal, gCascadeUp[c].xyz), dot(geometricNormal, gCascadeForward[c].xyz)), gCascadeAtlasScaleOffset[c], gShadowAtlasTexelBias.xy, (uint)gCascadeDepth[0].w, gShadowTurn);
    }
    const float2 atlasUv = tileUv * gCascadeAtlasScaleOffset[c].xy + gCascadeAtlasScaleOffset[c].zw;
    const float2 texel = gShadowAtlasTexelBias.xy;
    const float lit = min(
        LiveShadowTile(gCascadedStaticShadowDepth, gCascadedShadowSampler, atlasUv, depth, gCascadeAtlasScaleOffset[c], texel),
        LiveShadowTile(gCascadedDynamicShadowDepth, gDynamicShadowSampler, atlasUv, depth, gCascadeAtlasScaleOffset[c], texel));
    return lit;
}
float LiveSunMaps(float3 worldPosition, float3 geometricNormal) {
    const uint cascadeCount = min((uint)gCameraForwardCascadeCount.w, 4u);
    if (cascadeCount == 0u || gCascadeDepth[1].z > 0.5F) return 1.0F; // the second: virtual shadow maps, in gScreenShade
    const float viewDepth = dot(worldPosition - gCameraWorldPosition.xyz, gCameraForwardCascadeCount.xyz);
    if (viewDepth < 0.0F || viewDepth > gCascadeSplitFar[cascadeCount - 1u]) return 1.0F;
    const uint c = min(SelectShadowCascade(viewDepth, gCascadeSplitFar), cascadeCount - 1u);
    // The last 15% of a cascade fades into the next one, so no line shows where they meet
    const float from = c > 0u ? gCascadeSplitFar[c - 1u] : 0.0F, w = c + 1u < cascadeCount ? CascadeBlendWeight(viewDepth, lerp(from, gCascadeSplitFar[c], 0.85F), gCascadeSplitFar[c]) : 0.0F;
    bool covered; const float lit = LiveSunCascade(c, worldPosition, geometricNormal, covered);
    [branch] if (w <= 0.0F) return lit;
    // Each cascade is fitted to its own slice of the view, so with a narrow view and the sun
    // across it the next tile may not reach back into this fade at all; fading towards its
    // "lit" would brighten a shadowed receiver, so fade only where it truly covers.
    bool nextCovered; const float next = LiveSunCascade(c + 1u, worldPosition, geometricNormal, nextCovered);
    return nextCovered ? lerp(lit, next, w) : lit;
}
float LiveSunVisibility(float3 worldPosition, float3 geometricNormal) {
    return lerp(1.0F, min(LiveSunMaps(worldPosition, geometricNormal), gScreenShade.g) * CloudShade(worldPosition, gCloudShade, gCloudField), saturate(gSunColorShadowStrength.w));
}
#define gLampPlace gLamp[0]
#define gLampWay gLamp[1]
#define gLampColor gLamp[2]
#define gLampShadow gLamp[3]
// Shadows of lamp k; of the black light
DVE_NOINLINE float LampVisibility(uint k, float3 p, float3 n) {
    const float lit = LampShadowMap(gCascadedStaticShadowDepth, gCascadedShadowSampler, gCascadedDynamicShadowDepth, gDynamicShadowSampler, gLamp[k * 4u + 3u], gShadowGrid, gLamp[k * 4u].xyz, gLamp[k * 4u + 1u].xyz, p, n, gShadowAtlasTexelBias.xy, (uint)gCascadeDepth[0].w, gShadowTurn);
    return k == 0u ? min(lit, gScreenShade.b) : lit;
}
DVE_NOINLINE float BlackLightVisibility(float3 p, float3 n) {
    return min(gScreenShade.a, LampShadowMap(gCascadedStaticShadowDepth, gCascadedShadowSampler, gCascadedDynamicShadowDepth, gDynamicShadowSampler, gUvShadow, gShadowGrid, gUvPlace.xyz, gUvWay.xyz, p, n, gShadowAtlasTexelBias.xy, (uint)gCascadeDepth[0].w, gShadowTurn));
}
// Light of lamp k on a surface that faces it, with its shadow
float3 LampHere(uint k, float3 p, float3 n, out float3 toLamp) {
    const float4 place = gLamp[k * 4u], color = gLamp[k * 4u + 2u];
    toLamp = float3(0.0F, 1.0F, 0.0F);
    if (place.w <= 0.0F) return 0.0F.xxx;
    const float3 delta = place.xyz - p;
    const float lenSq = dot(delta, delta);
    toLamp = lenSq > 1.0e-12F ? delta * rsqrt(lenSq) : float3(0.0F, 1.0F, 0.0F);
    const float e = UltravioletAt(place, gLamp[k * 4u + 1u], float4(0, 0, -1, color.w), p, toLamp, 0.0F); if (e <= 1.0e-5F) return 0.0F.xxx;
    return color.rgb * (e * LampVisibility(k, p, n));
}
#include "common/crystal_light.hlsli"
// Ordinary ground and things: they glow only through what grows on them, and show the violet that leaks out of the lamp
float3 LiveBlackLight(float3 p, float3 n, float3 base, float3 V) {
    if (gUvPlace.w <= 0.0F) return 0.0F.xxx;
    const float e = UltravioletAt(gUvPlace, gUvWay, gUvMore, p, dot(n, V) < 0.0F ? -n : n, 0.12F) * BlackLightVisibility(p, dot(n, V) < 0.0F ? -n : n) / 3.14159265F;
    const float green = saturate((base.g - max(base.r, base.b)) / max(base.g, 0.02F) * 2.0F);
    return e * (pow(max(lerp(base, dot(base, float3(0.30F, 0.55F, 0.15F)).xxx, 0.6F), 0.0F.xxx), 0.6F) * VioletOf(gUvMore) + (gUvMore.z < 0.0F ? green * float3(0.16F, 0.006F, 0.008F) : 0.0F.xxx));
}
#include "common/live_object.hlsli"

// The SHE path does not fetch or evaluate the legacy prefiltered specular
// cubemap. It shares the exact diffuse, Fresnel, AO and GI policy with the
// split-sum evaluator and switches only the environment specular integral.
float3 EvaluateLiveImageBasedLighting(float3 normal,float3 viewDirection,
                                      float3 baseColor,float metallic,
                                      float roughness,float specular,
                                      float ambientOcclusion,float4 indirectDiffuse,
                                      float3 worldPosition) {
    // Preserve the unmodified split-sum fast path for ordinary scenes.
    // Missing scene probes must not cost an extra SH9 evaluation or an
    // extra environment specular cubemap lookup on GTX 1080.
    if(gLocalProbeData[0].w<.5F && gLocalProbeData[3].x<.5F &&
       gSheSpecularCoefficients[52u]!=0x53484531u)
        return EvaluateImageBasedLightingWithIndirect(
            gDiffuseIrradiance,gSpecularPrefilter,gEnvironmentBrdfLut,
            gEnvironmentSampler,gSpecularSampler,gBrdfSampler,
            normal,viewDirection,baseColor,metallic,roughness,specular,
            ambientOcclusion,gEnvironmentParameters.w,gEnvironmentParameters.x,
            indirectDiffuse);
    const float3 N=normalize(normal);
    const float3 V=normalize(viewDirection);
    const float3 R=reflect(-V,N);
    const float ndv=saturate(dot(N,V));
    const float3 dielectricF0=(0.08F*saturate(specular)).xxx;
    const float3 f0=lerp(dielectricF0,max(baseColor,0.0F.xxx),saturate(metallic));
    const float2 brdf=gEnvironmentBrdfLut.SampleLevel(
        gBrdfSampler,float2(ndv,saturate(roughness)),0.0F);
    const float3 specularAlbedo=f0*brdf.x+brdf.y*saturate(50.0F*f0.g);
    const float ao=saturate(ambientOcclusion);
    const float occlusion=saturate(
        pow(ndv+ao,exp2(-16.0F*saturate(roughness)-1.0F))-1.0F+ao);

    float diffuseCoverage;
    const float3 probeIrradiance=LocalSH9Irradiance(
        worldPosition,N,diffuseCoverage);
    const float3 skyIrradiance=gDiffuseIrradiance.SampleLevel(
        gEnvironmentSampler,RotateEnvironmentDirectionY(N,gEnvironmentParameters.x),0.0F).rgb;
    // This is only a correction to the sky fallback. Traced diffuse owns
    // the pixel when alpha = 1; never add baked light on top of traced GI.
    const float3 diffuseAdjustment=
        (probeIrradiance-skyIrradiance*diffuseCoverage)*
        max(baseColor,0.0F.xxx)*((1.0F-saturate(metallic))/kPi)*
        saturate(1.0F.xxx-specularAlbedo)*ao*(1.0F-saturate(indirectDiffuse.a));

    float specularCoverage;
    const float3 localSpec=LocalSpecularRadiance(
        worldPosition,R,roughness,specularCoverage);
    if(gSheSpecularCoefficients[52u]==0x53484531u &&
       specularCoverage<=1.0e-5F &&
       saturate(roughness)*saturate(roughness)>=DVE_SHE_MIN_ALPHA &&
       saturate(roughness)*saturate(roughness)<=1.0F && ndv>=1.0e-4F) {
        float3 irradiance=ResolveDiffuseIndirectIrradiance(
            skyIrradiance,indirectDiffuse);
        float3 diffuse=irradiance*max(baseColor,0.0F.xxx)*
                       ((1.0F-saturate(metallic))/kPi);
        diffuse*=saturate(1.0F.xxx-specularAlbedo);
        const float3 envN=RotateEnvironmentDirectionY(N,gEnvironmentParameters.x);
        const float3 envV=RotateEnvironmentDirectionY(V,gEnvironmentParameters.x);
        const float3 sheBase=DveSheEvaluateBase(
            gSheSpecularCoefficients,0u,envN,envV,roughness);
        const float fresnelDenominator=max(brdf.x+brdf.y,1.0e-5F);
        const float3 sheSpecular=sheBase*
            (specularAlbedo/fresnelDenominator);
        return diffuse*DiffuseIndirectOcclusion(ao,indirectDiffuse.a)+
               sheSpecular*occlusion+diffuseAdjustment;
    }
    const float3 global=EvaluateImageBasedLightingWithIndirect(
        gDiffuseIrradiance,gSpecularPrefilter,gEnvironmentBrdfLut,
        gEnvironmentSampler,gSpecularSampler,gBrdfSampler,
        normal,viewDirection,baseColor,metallic,roughness,specular,
        ambientOcclusion,gEnvironmentParameters.w,gEnvironmentParameters.x,
        indirectDiffuse);
    const float3 skySpec=gSpecularPrefilter.SampleLevel(
        gSpecularSampler,RotateEnvironmentDirectionY(R,gEnvironmentParameters.x),
        saturate(roughness)*gEnvironmentParameters.w).rgb;
    const float3 specCorrection=(localSpec-skySpec*specularCoverage)*
        specularAlbedo*occlusion;
    return global+diffuseAdjustment+specCorrection;
}

static float3 gReliefNormal = 0.0F.xxx;
float4 main(float4 position : SV_Position, float3 worldPosition : TEXCOORD0,
            float3 normal : TEXCOORD1, float2 uv : TEXCOORD2,
            float4 color : COLOR0, float3 objectPosition : TEXCOORD3,
            float2 uv1 : TEXCOORD4, float4 worldTangent : TEXCOORD5,
            nointerpolation uint instance : TEXCOORD6) : SV_Target0 {
    const float4x4 gObjectToWorld = ObjectTransform(instance);
    const float4 gObjectMaterialParameters = ObjectParameters(instance);
    BeginShade(position.xy);
    const MaterialRecord material = gLiveMaterialRecords[0];
#ifdef DVE_FOUNDRY_PALETTE
    // The procedural yard paints opaque metal and concrete directly.
    // Let DXC fold away optional map sampling and relief traversal.
    PolygonMaterialMappingRecord mapping = (PolygonMaterialMappingRecord)0;
    mapping.baseColorTexture = mapping.metallicRoughnessTexture = kNoMaterialTexture;
    mapping.normalTexture = mapping.emissiveTexture = mapping.opacityTexture = kNoMaterialTexture;
    mapping.heightTexture = kNoMaterialTexture;
    const uint surface = 0u;
#else
    const PolygonMaterialMappingRecord mapping = gLiveMaterialMappings[0];
    const uint surface = (uint)gObjectMaterialParameters.w;
#endif
    const float2 mappedUv = TransformMaterialUV(
        (mapping.mappingMode==kMaterialMappingUV1||mapping.baseTexcoord==1)?uv1:uv, float2(mapping.baseScaleX, mapping.baseScaleY),
        float2(mapping.baseOffsetX, mapping.baseOffsetY), mapping.baseRotationRadians);
    // Relief: the ray through this pixel goes on into the voxels, to where their carved faces are (or, as shading only,
    // to where the pictures should be read). The triangle keeps its place for shadow maps and depth.
    const float3 faceNormal = normalize(normal), facePosition = objectPosition;
    const float wearBlur = 0.5F * max(length(ddx(objectPosition)), length(ddy(objectPosition)));
    float coat = material.clearCoat, coatRoughness = material.clearCoatRoughness;
    float reliefSun = 1.0F, specular = material.specular;
    float2 surfaceExtras = 0.0F.xx;   // anti-tiling band, relief depth
    [branch] if (surface != 0u) surfaceExtras = FrameFloat(SurfaceRow(surface) + 7u).yz;
    [branch] if (surfaceExtras.x > 0.0F || surfaceExtras.y > 0.0F) {
        gMapFootprintGiven = true; gMapDx = ddx(objectPosition); gMapDy = ddy(objectPosition);
        gMapBand = surfaceExtras.x;
        gSurfaceFootprint = max(length(ddx(worldPosition)), length(ddy(worldPosition)));
    }
    [branch] if (surfaceExtras.y > 0.0F) {
        ReliefMaterial relief = LoadRelief(surface, gLiveSurfaceDetails[0]);
        const uint object = FrameRow(0u).y + FrameRow(SurfaceRow(surface) + 12u).w;
        const float3x3 turn = (float3x3)gObjectToWorld;
        const float3 place = float3(gObjectToWorld._m03, gObjectToWorld._m13, gObjectToWorld._m23);
        const float3 eye = mul(transpose(turn), gCameraWorldPosition.xyz - place), face = mul(transpose(turn), faceNormal);
        const float reach = distance(eye, objectPosition);
        const float3 along = (objectPosition - eye) / max(reach, 1.0e-6F);
        const bool shadingOnly = FrameRow(SurfaceRow(surface) + 7u).w != 0u || reach > FrameFloat(4u).w;
        if (shadingOnly && relief.image != kNoRow) {   // far away the heights are read as coarsely as the colours
            gHeightLevel = max(0.0F, log2(max(reach * FrameFloat(5u).x, 1.0e-9F) / relief.texel));
            relief.texel *= exp2(gHeightLevel);
        }
        const float3 sunDirRaw = gSunDirectionIntensity.xyz;
        const float sunDirLenSq = dot(sunDirRaw, sunDirRaw);
        const float3 sunDirSafe = sunDirLenSq > 1.0e-12F ? sunDirRaw * rsqrt(sunDirLenSq) : float3(0.0F, 1.0F, 0.0F);
        const float3 size = FrameFloat(object + 2u).xyz, toSun = mul(transpose(turn), sunDirSafe);
        const int across = MainAxis(face);
        float3 inside = objectPosition / size;
        inside[across] = round(inside[across]) - 0.5F * sign(face[across]);
        float3 bent = face, from = eye, to = along;
        float start = reach;
        int3 cell = int3(floor(inside));
        bool missed = false;
        [loop] for (uint ray = 0u; ray < 2u; ++ray) {   // what the pixel sees, then whether the relief shades it
            ReliefHit hit;
            if (shadingOnly) {
                hit.found = hit.carved = true; hit.normal = face;
                hit.position = hit.onFace = ReliefParallax(relief, objectPosition, face, -along);
            } else hit = TraceRelief(relief, object, from, to, start, cell, face, ray == 0u ? 24u : 4u, ray == 0u ? 24u : 16u);
            if (ray == 1u) { if (hit.found) reliefSun = 1.0F - saturate(gSunColorShadowStrength.w); break; }
            if (!hit.found) { missed = true; break; }
            objectPosition = hit.position;
            bent = hit.normal;
            if (hit.carved) bent = ReliefNormal(relief, hit.onFace, hit.normal);
            if (shadingOnly || !(gSunDirectionIntensity.w > 0.0F && dot(bent, toSun) > 0.0F && gSunColorShadowStrength.w > 0.0F && gCameraForwardCascadeCount.w > 0.5F)) break;
            from = objectPosition + bent * relief.depth * 0.03F + face * relief.depth * 0.01F;
            to = toSun; start = 0.0F; cell = int3(floor(from / size));
        }
        if (missed) discard;
        if (!shadingOnly) worldPosition = mul(turn, objectPosition) + place;
        const int m = MainAxis(bent);
        normal = mul(turn, AxisVector(m) * (bent[m] < 0.0F ? -1.0F : 1.0F));
        gReliefNormal = mul(turn, bent);
    }
    const float finiteMappingUse = all(isfinite(mappedUv)) ? 1.0F : 0.0F;

    const bool hasBaseColor = mapping.baseColorTexture != kNoMaterialTexture;
    const bool hasMetallicRoughness = mapping.metallicRoughnessTexture != kNoMaterialTexture;
    const bool hasNormal = mapping.normalTexture != kNoMaterialTexture;
    const bool hasEmissive = mapping.emissiveTexture != kNoMaterialTexture;
    const bool hasOpacity = mapping.opacityTexture != kNoMaterialTexture;

    // Polygon UV / triplanar parallax occlusion mapping (binding 7, set 3 height map).
    // Skipped when voxel relief (surfaceExtras.y > 0) already marched this pixel.
    const bool wantParallaxShadow = gSunDirectionIntensity.w > 0.0F && gSunColorShadowStrength.w > 0.0F;
    LiveParallaxState parallax = EmptyLiveParallax();
    [branch] if (surfaceExtras.y <= 0.0F && mapping.heightMode != kHeightMappingOff &&
                 mapping.heightTexture != kNoMaterialTexture && mapping.heightScale > 0.0F) {
        parallax = ComputeLiveMaterialParallax(
            gLiveHeightTexture, gHeightSampler, mapping, uv, uv1,
            worldPosition, objectPosition, normal,
            gCameraWorldPosition.xyz,
            wantParallaxShadow ? normalize(gSunDirectionIntensity.xyz) : float3(0.0F, 1.0F, 0.0F),
            wantParallaxShadow, (float3x3)gObjectToWorld);
    }
    if (parallax.active && wantParallaxShadow) {
        reliefSun = min(reliefSun, lerp(1.0F, parallax.sunVisibility, saturate(gSunColorShadowStrength.w)));
    }

    if (surface != 0u && gMapBand > 0.0F)
        gPreserveTileContrast = FrameFloat(SurfaceRow(surface) + 14u).w > 0.0F;
    const float4 baseColorSample = hasBaseColor
        ? SampleLiveMaterialMapParallax(gLiveBaseColorTexture,gBaseColorSampler,mapping,uv,uv1,mapping.baseTexcoord,worldPosition,objectPosition,normal,(float3x3)gObjectToWorld,parallax) : 1.0F.xxxx;
    gPreserveTileContrast = false;
    const float4 metallicRoughnessSample = hasMetallicRoughness
        ? SampleLiveMaterialMapParallax(gLiveMetallicRoughnessTexture,gMetallicRoughnessSampler,mapping,uv,uv1,mapping.additionalTexcoords & 1U,worldPosition,objectPosition,normal,(float3x3)gObjectToWorld,parallax) : 1.0F.xxxx;
    const float4 emissiveSample = hasEmissive
        ? SampleLiveMaterialMapParallax(gLiveEmissiveTexture,gEmissiveSampler,mapping,uv,uv1,(mapping.additionalTexcoords >> 1U) & 1U,worldPosition,objectPosition,normal,(float3x3)gObjectToWorld,parallax) : 1.0F.xxxx;
    const float opacitySample = hasOpacity
        ? SampleLiveMaterialMapParallax(gLiveOpacityTexture,gOpacitySampler,mapping,uv,uv1,(mapping.additionalTexcoords >> 2U) & 1U,worldPosition,objectPosition,normal,(float3x3)gObjectToWorld,parallax).r : 1.0F;

    // Color residency uses sRGB image formats: decode happens before GPU filtering.
    const float3 textureBaseColor = baseColorSample.rgb;
    float3 baseColor = max(
        MaterialBaseColorRGB(material) * color.rgb * textureBaseColor, 0.0F.xxx);
    float metallic = saturate(material.metallic * metallicRoughnessSample.b);
    float roughness = saturate(material.roughness * metallicRoughnessSample.g);

    float3 shadingNormal = surfaceExtras.y > 0.0F ? normalize(gReliefNormal) : normalize(normal);
    if(hasNormal)shadingNormal=SampleLiveMaterialNormalParallax(gLiveNormalTexture,gNormalSampler,mapping,uv,uv1,worldPosition,objectPosition,shadingNormal,(float3x3)gObjectToWorld,parallax);

    // Distance-faded detail maps (set 3 bindings 8, 9, 10 — matches src/material_mapping.cpp).
    const bool hasDetailBaseColor = mapping.detailBaseColorTexture != kNoMaterialTexture && mapping.detailColorStrength > 0.0F;
    const bool hasDetailNormal = mapping.detailNormalTexture != kNoMaterialTexture && mapping.detailNormalStrength > 0.0F;
    const bool hasDetailRoughness = mapping.detailRoughnessTexture != kNoMaterialTexture && mapping.detailRoughnessStrength > 0.0F;
    [branch] if (hasDetailBaseColor || hasDetailNormal || hasDetailRoughness) {
        const float detailFade = MaterialDetailFade(
            distance(gCameraWorldPosition.xyz, worldPosition),
            mapping.detailFadeStartMeters, mapping.detailFadeEndMeters);
        if (detailFade > 1.0e-4F) {
            if (hasDetailBaseColor) {
                const float3 detailCol = SampleLiveDetailMapParallax(
                    gLiveDetailBaseColorTexture, gDetailBaseColorSampler, mapping, uv, uv1,
                    mapping.detailTexcoord, parallax).rgb;
                baseColor = max(BlendDetailColor(baseColor, detailCol, mapping.detailColorStrength * detailFade), 0.0F.xxx);
            }
            if (hasDetailRoughness) {
                const float detailRough = SampleLiveDetailMapParallax(
                    gLiveDetailRoughnessTexture, gDetailRoughnessSampler, mapping, uv, uv1,
                    (mapping.additionalTexcoords >> 4u) & 1u, parallax).r;
                roughness = BlendDetailRoughness(roughness, detailRough, mapping.detailRoughnessStrength * detailFade);
            }
            if (hasDetailNormal) {
                shadingNormal = SampleLiveDetailNormalParallax(
                    gLiveDetailNormalTexture, gDetailNormalSampler, mapping, uv, uv1,
                    (mapping.additionalTexcoords >> 3u) & 1u,
                    worldPosition, shadingNormal, mapping.detailNormalStrength * detailFade, parallax);
            }
        }
    }


    float alpha = saturate(color.a * material.baseColorA * baseColorSample.a * opacitySample) *
                        finiteMappingUse;

    float3 emissive = MaterialEmissiveRGB(material);
    if (hasEmissive) emissive *= emissiveSample.rgb;
#ifndef DVE_FOUNDRY_PALETTE
    float layerCoverage;
    ApplyLayeredSurface(uv,uv1,worldPosition,objectPosition,normalize(normal),worldTangent,
        (float3x3)gObjectToWorld,baseColor,metallic,roughness,emissive,alpha,shadingNormal,layerCoverage);
    ApplySurfaceDetail(gLiveSurfaceDetails[0],objectPosition,worldPosition,uv,uv1,
        (float3x3)gObjectToWorld,worldTangent,baseColor,roughness,shadingNormal);
    if(material.blendMode==kBlendModeMasked)clip(alpha-mapping.alphaCutoff);
#endif
    float2 trafficHeading = 0.0F.xx;
    [branch] if (surface != 0u && (FrameRow(0u).w | FrameRow(1u).y | FrameRow(5u).w) != 0u) {
        ExtraSurface s;
        s.baseColor = baseColor; s.opacity = alpha; s.normal = shadingNormal; s.metallic = metallic; s.roughness = roughness; s.specular = specular; s.emissive = emissive;
        const uint owner = FrameRow(SurfaceRow(surface) + 12u).w;
        const float3 eye = gCameraWorldPosition.xyz - worldPosition;
        if (FrameRow(5u).w != 0u && owner != kNoRow)
            ApplyGround(s, owner, objectPosition, worldPosition, normalize(mul(transpose((float3x3)gObjectToWorld), faceNormal)),
                        (float3x3)gObjectToWorld, wearBlur, trafficHeading);
        if (FrameRow(1u).y != 0u && owner != kNoRow) ApplySurfaceMarks(s, FrameRow(FrameRow(0u).y + owner + 3u).xy, objectPosition, length(eye) * FrameFloat(5u).x);
        if (FrameRow(0u).w != 0u) {
            // Decals look at the side that faces the camera
            const bool flip = dot(s.normal, eye) < 0.0F;
            if (flip) s.normal = -s.normal;
            ApplyDecals(s, worldPosition);
            if (flip) s.normal = -s.normal;
        }
        baseColor = s.baseColor; alpha = s.opacity; shadingNormal = s.normal; metallic = s.metallic; roughness = s.roughness; specular = s.specular; emissive = s.emissive;
    }
    uint wearRow = 0u;
    [branch] if (surface != 0u) wearRow = FrameRow(SurfaceRow(surface) + 15u).w;
    [branch] if (wearRow != 0u) {
        gWorn = true;
        LoadWear(wearRow);
        if (dot(trafficHeading, trafficHeading) > 1.0e-6F) {
            const float2 authored = float2(cos(2.0F * gWear.direction), sin(2.0F * gWear.direction));
            const float2 lane = authored * (1.0F - saturate(length(trafficHeading))) + trafficHeading;
            if (dot(lane, lane) > 1.0e-6F) gWear.direction = 0.5F * atan2(lane.y, lane.x);
        }
        PlaceWear(objectPosition, (float3x3)gObjectToWorld, faceNormal, gShadowTurn / 6.2831853F, wearBlur);
        const WornSurface worn = WearSurface(gWear, gWearSkin, baseColor, metallic, roughness, coat, coatRoughness);
        baseColor = worn.base; metallic = worn.metallic; roughness = worn.roughness; coat = worn.coat; coatRoughness = worn.coatRoughness;
        const float side = dot(shadingNormal, faceNormal) < 0.0F ? -1.0F : 1.0F;
        shadingNormal = normalize(shadingNormal + side * (normalize(gWearU) * gWearSkin.leanX + normalize(gWearV) * gWearSkin.leanY));
    }
    [branch] if (gWet.x > 0.0F) WetGround(baseColor, roughness, shadingNormal, specular, metallic, worldPosition, faceNormal, distance(gCameraWorldPosition.xyz, worldPosition));
    float infrared = 0.0F;
    if (gBand.x > 0.5F && gBand.x < 1.5F) { infrared = InfraredOf(baseColor, 0.0F, -1.0F); baseColor = InfraredChannels(infrared, baseColor); emissive = InfraredChannels(max(emissive.r, max(emissive.g, emissive.b)), emissive); }
    // For the pass that traces light (player_effects_ps): which surface this is, and the way its triangle faces
    if (gEnvironmentParameters.y < -2.5F && gEnvironmentParameters.y > -3.5F) {
        float3 n = dot(faceNormal, gCameraWorldPosition.xyz - worldPosition) < 0.0F ? -faceNormal : faceNormal;
        n /= abs(n.x) + abs(n.y) + abs(n.z);
        const float2 folded = n.z >= 0.0F ? n.xy : (1.0F - abs(n.yx)) * float2(n.x >= 0.0F ? 1.0F : -1.0F, n.y >= 0.0F ? 1.0F : -1.0F);
        // Plants are not among the things that rays can hit: their shade comes from shadow maps that hold only them
        float shade = 1.0F;
        [branch] if (gPointLightCount.z > 0.5F && gSunDirectionIntensity.w > 0.0F) shade = LiveSunVisibility(worldPosition, dot(faceNormal, gCameraWorldPosition.xyz - worldPosition) < 0.0F ? -faceNormal : faceNormal);
        return float4(folded, float(surface % 1024u), float(surface / 1024u) + 0.9F * shade);
    }
    // For a denoiser: the surface's colour and roughness, or its direction and how much of a metal it is
    if (gEnvironmentParameters.y < -1.5F && gEnvironmentParameters.y > -2.5F) return float4(shadingNormal, metallic);
    if (gEnvironmentParameters.y < -0.5F && gEnvironmentParameters.y > -1.5F) return float4(saturate(baseColor), roughness);
#ifdef DVE_SURFACE_DEBUG_EMISSION
    return float4(emissive,alpha);
#endif
#ifdef DVE_SURFACE_DEBUG_CHANNELS
    return float4(metallic,roughness,alpha,1);
#endif
#ifdef DVE_SURFACE_DEBUG_COLOR
    return float4(baseColor,roughness);
#endif
#ifdef DVE_SURFACE_DEBUG_NORMAL
    return float4(shadingNormal*.5F+.5F,roughness);
#endif
    if (gBand.x > 1.5F) { // what is lit from within is taken for hot
        const float3 eye = normalize(gCameraWorldPosition.xyz - worldPosition), m = dot(shadingNormal, eye) < 0.0F ? -shadingNormal : shadingNormal, toSun = gSunDirectionIntensity.xyz;
        const float shines = max(emissive.r, max(emissive.g, emissive.b)), sunny = gSunDirectionIntensity.w > 0.0F ? saturate(dot(m, toSun)) * LiveSunVisibility(worldPosition, faceNormal) : 0.0F;
        return float4(HeatLight(m, eye, baseColor, metallic, saturate((baseColor.g - max(baseColor.r, baseColor.b)) / max(baseColor.g, 0.02F) * 5.0F), gObjectMaterialParameters.z + (shines > 0.0F ? 60.0F * log2(1.0F + 8.0F * shines) : 0.0F), 0.0F, sunny, 1.0F), alpha);
    }
    // Kinds that ignore light
    if (material.shadingModel == kShadingModelUnlit) emissive = baseColor;
    else if (material.shadingModel == kShadingModelEmissive) emissive += baseColor;
    const bool glows = material.shadingModel == kShadingModelUnlit || material.shadingModel == kShadingModelEmissive;
    // -4: everything here but the sun, -5: only what the surface sends out itself. The other two things that the
    // tracing pass wants to know ride in alpha.
    const float carried = round(15.0F * saturate(specular / max(material.specular, 1.0e-6F))) + 0.9F * reliefSun;
    const float ambientGain = gEnvironmentParameters.y < -3.5F ? gPointLightCount.y : max(0, gEnvironmentParameters.y);
    if (gEnvironmentParameters.y < -4.5F) return float4(emissive, carried);
    if (glows) return gEnvironmentParameters.y < -3.5F ? float4(emissive, carried) : float4(emissive * exp2(clamp(gEnvironmentParameters.z,-32.0F,32.0F)) * finiteMappingUse, alpha);
    SurfaceLayers layers = NoSurfaceLayers();
    [branch] if (surface != 0u) layers = LoadSurfaceLayers(surface);
    if (material.shadingModel == kShadingModelClearCoat) { layers.clearCoat = coat; layers.clearCoatRoughness = coatRoughness; }
    const float3 toCam = gCameraWorldPosition.xyz - worldPosition;
    const float toCamLenSq = dot(toCam, toCam);
    const float3 V = toCamLenSq > 1.0e-12F ? toCam * rsqrt(toCamLenSq) : float3(0.0F, 0.0F, 1.0F);
    // Ambient occlusion scales the image-based diffuse light and, through the BRDF's specular
    // occlusion term, the reflections; never the direct sun. The AO image has the size of the
    // render target, so SV_Position pixels map straight to its texels.
    uint aoWidth, aoHeight;
    gAmbientOcclusion.GetDimensions(aoWidth, aoHeight);
    float bakedOcclusion = 1.0F;
    if ((mapping.mappingFlags & kMaterialFlagSeparateOcclusion) != 0u) {
        const float ao = SampleLiveMaterialMap(gLiveOcclusionTexture, gLiveOcclusionSampler, mapping,
            uv, uv1, (mapping.additionalTexcoords >> 5U) & 1U, worldPosition, objectPosition, normal,
            (float3x3)gObjectToWorld).r;
        bakedOcclusion = lerp(1.0F, saturate(ao), asfloat(mapping.reserved2));
    } else if ((mapping.mappingFlags & kMaterialFlagVoxelOrmOcclusion) != 0u) {
        bakedOcclusion = lerp(1.0F, saturate(metallicRoughnessSample.r),
            mapping.reserved2 == 0u ? 1.0F : asfloat(mapping.reserved2));
    }
    const float ambientOcclusion = bakedOcclusion * saturate(gAmbientOcclusion.SampleLevel(
        gAmbientOcclusionSampler, position.xy / float2(max(aoWidth, 1u), max(aoHeight, 1u)), 0.0F).r);
    uint giWidth, giHeight;
    gIndirectLight.GetDimensions(giWidth, giHeight);
    const float4 indirect = gIndirectLight.SampleLevel(
        gIndirectLightSampler, position.xy / float2(max(giWidth, 1u), max(giHeight, 1u)), 0.0F);
    float3 ibl=EvaluateLiveImageBasedLighting(
        shadingNormal,V,baseColor,metallic,roughness,specular,
        ambientOcclusion,indirect,worldPosition);
    [branch] if (layers.iridescence > 0.0F) {
        // The film colours what the sky reflects
        const float facing = saturate(dot(shadingNormal, V));
        const float3 f0 = lerp((0.08F * saturate(specular)).xxx, max(baseColor, 0.0F.xxx), saturate(metallic));
        const float2 split = gEnvironmentBrdfLut.SampleLevel(gBrdfSampler, float2(facing, saturate(roughness)), 0.0F);
        const float3 mirrored = gSpecularPrefilter.SampleLevel(gSpecularSampler, RotateEnvironmentDirectionY(reflect(-V, shadingNormal), gEnvironmentParameters.x), saturate(roughness) * gEnvironmentParameters.w).rgb;
        const float open = saturate(pow(facing + ambientOcclusion, exp2(-16.0F * saturate(roughness) - 1.0F)) - 1.0F + ambientOcclusion);
        const float3 baseSpec = f0 * split.x + split.y * saturate(50.0F * f0.g);
        float3 coated = baseSpec * FilmTint(layers, facing, layers.baseIor);
        [branch] if (layers.stack) coated = StackReflection(facing) * (split.x + split.y);
        ibl = max(0.0F.xxx, ibl + mirrored * open * (coated - baseSpec));
    }
    if(coat>0){
        float fresnel=.04F+.96F*pow(1-saturate(dot(shadingNormal,V)),5);
        float3 mirrored=EvaluateLiveImageBasedLighting(
            shadingNormal,V,0.0F.xxx,0.0F,coatRoughness,
            0.5F,1.0F,float4(0.0F,0.0F,0.0F,0.0F),worldPosition);
        ibl=ibl*(1-saturate(coat)*fresnel)+mirrored*saturate(coat);
    }
    [branch] if (any(layers.sheenColor > 0.0F)) {
        // Grazing Charlie/velvet sheen IBL contribution using prefiltered sky irradiance.
        const float facing = saturate(dot(shadingNormal, V));
        const float sheenRough = clamp(layers.sheenRoughness, 0.05F, 1.0F);
        const float grazing = pow(1.0F - facing, lerp(1.5F, 4.5F, 1.0F - sheenRough));
        const float3 sheenEnv = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler,
            RotateEnvironmentDirectionY(shadingNormal, gEnvironmentParameters.x), 0.0F).rgb;
        ibl += layers.sheenColor * sheenEnv * (grazing * ambientOcclusion * 0.45F);
    }
    [branch] if (material.shadingModel == kShadingModelSubsurface && material.subsurfaceScatterDistanceMeters > 0.0F) {
        // Subsurface diffuse back-scatter ambient lift in the GPU live pass.
        const float scatter = saturate(material.subsurfaceScatterDistanceMeters * 40.0F);
        const float3 backSky = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler,
            RotateEnvironmentDirectionY(-shadingNormal, gEnvironmentParameters.x), 0.0F).rgb;
        ibl += MaterialSubsurfaceColorRGB(material) * backSky * (0.28F * scatter * ambientOcclusion);
    }
    [branch] if (material.transmission > 0.0F && roughness > 0.01F) {
        // GPU rough transmission: prefiltered environment lookup along the refracted ray direction.
        const float tr = saturate(material.transmission);
        const float eta = 1.0F / max(material.indexOfRefraction, 1.001F);
        float3 refracted = refract(-V, shadingNormal, eta);
        if (dot(refracted, refracted) < 1.0e-6F) refracted = -V;
        float3 through = gSpecularPrefilter.SampleLevel(gSpecularSampler,
            RotateEnvironmentDirectionY(normalize(refracted), gEnvironmentParameters.x),
            saturate(roughness) * gEnvironmentParameters.w).rgb;
        // Approximate the elliptical lobe with three taps along the wide axis,
        // using the narrow axis for the prefiltered mip. Traced paths use the VNDF.
        const SurfaceDetailRecord detail = gLiveSurfaceDetails[0];
        const float2 shape = asfloat(uint2(detail.reserved0, detail.reserved1));
        [branch] if (shape.x > 0 && eta < 1) {
            const GlassFrame frame = MakeGlassFrame(shadingNormal, roughness * roughness, shape);
            const float mip = saturate(sqrt(frame.alpha.y)) * gEnvironmentParameters.w;
            const float spread = sqrt(max(0, frame.alpha.x * frame.alpha.x - frame.alpha.y * frame.alpha.y));
            through = 0;
            [unroll] for (int tap = -1; tap <= 1; ++tap) {
                float3 h = normalize(shadingNormal + (tap * spread) * frame.t);
                float3 ray = dot(V, h) > 0 ? refract(-V, h, eta) : refracted;
                through += (tap == 0 ? .5F : .25F) * gSpecularPrefilter.SampleLevel(gSpecularSampler,
                    RotateEnvironmentDirectionY(normalize(ray), gEnvironmentParameters.x), mip).rgb;
            }
        }
        const float facing = saturate(dot(shadingNormal, V));
        const float f0 = pow((material.indexOfRefraction - 1.0F) / (material.indexOfRefraction + 1.0F), 2.0F);
        const float fres = f0 + (1.0F - f0) * pow(1.0F - facing, 5.0F);
        const float3 tint = lerp(1.0F.xxx, max(baseColor, 0.0F.xxx), 0.85F);
        ibl = lerp(ibl, ibl * fres + through * tint * (1.0F - fres), tr);
    }
    ibl*=ambientGain;
    // Directional shadow maps attenuate direct sunlight only, never the environment integral.
    float3 sun = 0.0F.xxx, local = 0.0F.xxx;
    // Back-facing geometry (culling is off) shades with the side facing the camera.
    const float3 facing = dot(faceNormal, V) < 0.0F ? -faceNormal : faceNormal;
    const float3 N = dot(shadingNormal, facing) < 0.0F ? -shadingNormal : shadingNormal;
    const float3 shadowPosition = surfaceExtras.y > 0.0F ? mul(gObjectToWorld, float4(facePosition, 1.0F)).xyz : worldPosition;
    const bool traced = gEnvironmentParameters.y < -3.5F; // rays do the sun, but for what they do not know: scratches
    // The sun, four points, four lamps: one loop, so that the shading is in the shader once
    [loop] for (uint i = 0u; i < 9u; ++i) {
        float3 L = 0.0F.xxx, shine = 0.0F.xxx;
        if (i == 0u) {
            if (gSunDirectionIntensity.w <= 0.0F || (traced && !gWorn)) continue;
            L = normalize(gSunDirectionIntensity.xyz);
            if (dot(facing, L) > 0.0F) shine = gSunColorShadowStrength.rgb * gSunDirectionIntensity.w * min(reliefSun, LiveSunVisibility(shadowPosition, facing));
        } else if (i < 5u) {
            if (i > min((uint)max(gPointLightCount.x, 0.0F), 4u)) continue;
            const float3 offset = gPointLightPosition[i - 1u].xyz - worldPosition;
            const float squared = dot(offset, offset), radius = gPointLightPosition[i - 1u].w;
            L = offset / sqrt(max(squared, 1.0e-8F));
            shine = gPointLightIntensity[i - 1u].rgb / max(squared + radius * radius, 1.0e-6F);
        } else {
            if (gLamp[(i - 5u) * 4u].w <= 0.0F) continue;
            shine = LampHere(i - 5u, worldPosition, facing, L);
        }
        if (dot(facing, L) <= 0.0F || !any(shine > 0.0F)) continue;
        const DirectLobes lit = ShadeLayeredDirect(N, V, L, shine, baseColor, metallic, roughness, specular, layers);
        float3 all = lit.diffuse + lit.specular;
        [branch] if (gWorn) all = (traced && i == 0u ? 0.0F.xxx : lit.diffuse + lit.specular * WearKeeps(gWear)) + shine * WornLight(N, V, L, baseColor, metallic, coat);
        if (i == 0u && !traced) sun = all; else local += all;
    }
    // Arbitrary authored GPU scene emitters packed in gEffectsFrame (Point, Spot, Quad, Disc, Candle)
    // when running live GPU raster shading (non-traced mode).
    // The fixed yard still has authored scene emitters. Test the original
    // frame record even when its optional surface layers were compiled out.
    const uint gpuEmitterCount = (!traced && uint(gObjectMaterialParameters.w) != 0u) ? min(FrameRow(3u).w, 64u) : 0u;
    [branch] if (gpuEmitterCount > 0u) {
        const uint emittersAt = FrameRow(1u).z;
        [loop] for (uint eIdx = 0u; eIdx < gpuEmitterCount; ++eIdx) {
            const uint baseRow = emittersAt + eIdx * 7u;
            const uint4 r0 = FrameRow(baseRow);
            const float3 lightPos = asfloat(r0.xyz);
            const uint kind = r0.w & 15u;
            const bool twoSided = (r0.w & 16u) != 0u;
            const float4 r1 = FrameFloat(baseRow + 1u); // u, area
            const float4 r3 = FrameFloat(baseRow + 3u); // normal/dir, weight
            const float3 lightPower = FrameFloat(baseRow + 4u).rgb;
            const float4 r5 = FrameFloat(baseRow + 5u); // cosInner, cosOuter
            const float3 toLight = lightPos - worldPosition;
            const float dist2 = dot(toLight, toLight);
            if (!(dist2 > 1.0e-8F)) continue;
            const float invDist = rsqrt(dist2);
            const float3 Le = toLight * invDist;
            if (dot(facing, Le) <= 0.0F) continue;
            float atten = 1.0F / max(dist2, 0.01F);
            if (kind == 1u) {
                const float c = dot(-Le, normalize(r3.xyz));
                atten *= saturate((c - r5.y) / max(r5.x - r5.y, 1.0e-4F));
            } else if (kind >= 2u) {
                const float emitterCos = twoSided ? abs(dot(-Le, r3.xyz)) : max(0.0F, dot(-Le, r3.xyz));
                atten *= max(r1.w, 1.0e-4F) * emitterCos;
            }
            const float3 shineE = lightPower * atten;
            if (!any(shineE > 1.0e-6F)) continue;
            const DirectLobes litE = ShadeLayeredDirect(N, V, Le, shineE, baseColor, metallic, roughness, specular, layers);
            local += litE.diffuse + litE.specular;
        }
    }
    if (material.shadingModel == kShadingModelTwoSidedFoliage && gSunDirectionIntensity.w > 0.0F && !traced) {
        const float3 L = normalize(gSunDirectionIntensity.xyz);
        const float wrap = saturate(material.foliageWrap), behind = saturate((-dot(N, L) + wrap) / (1.0F + wrap));
        if (behind > 0.0F)
            sun += MaterialFoliageColorRGB(material) * gSunColorShadowStrength.rgb * (gSunDirectionIntensity.w * behind * saturate(material.foliageTransmittance) / kPi) *
                   LiveSunVisibility(shadowPosition, dot(facing, L) < 0.0F ? -facing : facing);
    }
    local += LiveBlackLight(worldPosition, shadingNormal, baseColor, V);
    if (gBand.z > 0.0F && gBand.x > 0.5F && gBand.x < 1.5F) local += baseColor * (InfraredLamp(worldPosition, dot(shadingNormal, V) < 0.0F ? -shadingNormal : shadingNormal, 0.1F) / kPi);
    const float scatters = 1.0F - metallic * (1.0F - saturate(1.6F * roughness)); // brushed and dull metal spreads light nearly as paint does
    if (scatters > 0.01F) local += baseColor * (scatters / kPi) * LightThroughCrystals(worldPosition, dot(shadingNormal, V) < 0.0F ? -shadingNormal : shadingNormal);
    if (gEnvironmentParameters.y < -3.5F) return float4(ibl + local + emissive, carried);

    return float4((ibl + sun + local + emissive) * exp2(clamp(gEnvironmentParameters.z,-32.0F,32.0F)) * finiteMappingUse, alpha);
}
