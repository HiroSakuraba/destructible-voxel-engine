#ifndef DVE_PLAYER_CRYSTAL_SHARED_HLSLI
#define DVE_PLAYER_CRYSTAL_SHARED_HLSLI
// Set 1 of the clear-crystal pass. Same head as LiveEnvironmentFrameConstants in live_ibl_material_ps.hlsl.
#include "../common/live_bindings.hlsli"
#include "../common/cloud_shade.hlsli"

DVE_LIVE_BIND(0,1) cbuffer CrystalFrameConstants : register(b0) {
    float4x4 gViewProjection;
    float4 gEnvironmentParameters;      // x rotation, y intensity, z EV, w highest mip
    float4 gCameraWorldPosition;
    float4 gSunDirectionIntensity;
    float4 gSunColorShadowStrength;
    float4 gCameraForwardCascadeCount;
    float4 gCascadeSplitFar;
    float4 gShadowAtlasTexelBias;
    float4 gCascadeCenterRadius[4];
    float4 gCascadeRight[4];
    float4 gCascadeUp[4];
    float4 gCascadeForward[4];
    float4 gCascadeDepth[4];
    float4 gCascadeAtlasScaleOffset[4];
    float4 gCloudShade, gCloudField;    // shadows of the clouds (common/cloud_shade.hlsli); zero: none
};
DVE_LIVE_BIND(1,1) cbuffer CrystalDrawConstants : register(b1) {
    float4 gWorldRow[3];     // specimen -> world
    float4 gSpecimenRow[3];  // world -> specimen
    float4 gCrystal;         // x voxel size in specimen units (0: exact faces), y metres per specimen unit, z angle of a pixel, w reflections
    float4 gPicture;         // xy picture size
    float4 gUvPlace, gUvWay, gUvMore; // the black light: common/black_light.hlsli
    float4 gUvGlow, gUvGlowShort;     // what this crystal gives back: rgb, w seconds of afterglow or below 0: as its material says; then w Celsius above the air
    float4 gBand, gBandMore;          // common/other_light.hlsli
    float4 gLamp[16], gUvShadow, gShadowGrid; // four lamps of four rows (place and strength, way and cone, colour and reach, shadow maps); the black light's maps; common/lamp_maps.hlsli
    float4 gRing[8];         // of drops that fell into the water: x, z, seconds since, strength
};
#define gLampPlace gLamp[0]
#define gLampWay gLamp[1]
#define gLampColor gLamp[2]
#define gLampShadow gLamp[3]
float3 ToWorld(float3 p) { float4 q = float4(p, 1.0F); return float3(dot(gWorldRow[0], q), dot(gWorldRow[1], q), dot(gWorldRow[2], q)); }
float3 ToWorldDirection(float3 v) { return normalize(float3(dot(gWorldRow[0].xyz, v), dot(gWorldRow[1].xyz, v), dot(gWorldRow[2].xyz, v))); }
float3 ToSpecimen(float3 p) { float4 q = float4(p, 1.0F); return float3(dot(gSpecimenRow[0], q), dot(gSpecimenRow[1], q), dot(gSpecimenRow[2], q)); }
float3 ToSpecimenDirection(float3 v) { return normalize(float3(dot(gSpecimenRow[0].xyz, v), dot(gSpecimenRow[1].xyz, v), dot(gSpecimenRow[2].xyz, v))); }
// A slope measured in the world, as the specimen sees it: turned, but not shrunk. gSpecimenRow holds the
// turn with 1/size in it, and gCrystal.y is the metres in one specimen unit, so the two cancel.
float3 ToSpecimenSlope(float3 v) { return float3(dot(gSpecimenRow[0].xyz, v), dot(gSpecimenRow[1].xyz, v), dot(gSpecimenRow[2].xyz, v)) * gCrystal.y; }

struct CrystalPoint {
    float4 clip : SV_Position;
    DVE_LIVE_LOCATION(0) float3 x : TEXCOORD0;   // in the specimen
    DVE_LIVE_LOCATION(1) float3 n : TEXCOORD1;
    DVE_LIVE_LOCATION(2) nointerpolation uint crystal : TEXCOORD2;
    DVE_LIVE_LOCATION(3) float more : TEXCOORD3; // of a broken stone: 0.05 groove .. 0.85 ridge, 1 worked; for cubes with the direction of the surface
};
#endif
