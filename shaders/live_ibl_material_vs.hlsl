#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(0,0) cbuffer LiveEnvironmentFrameConstants : register(b8) {
    float4x4 gViewProjection; float4 gEnvironmentParameters; float4 gCameraWorldPosition;
};
#include "common/live_object.hlsli"
struct MaterialVertexInput {
    DVE_LIVE_LOCATION(0) float3 position : POSITION;
    DVE_LIVE_LOCATION(1) float3 normal : NORMAL;
    DVE_LIVE_LOCATION(2) float4 tangent : TANGENT;
    DVE_LIVE_LOCATION(3) float2 uv : TEXCOORD0;
    DVE_LIVE_LOCATION(4) float4 color : COLOR0;
    DVE_LIVE_LOCATION(5) float2 uv1 : TEXCOORD1;
};
struct MaterialVertexOutput {
    float4 position : SV_Position; float3 worldPosition : TEXCOORD0;
    float3 normal : TEXCOORD1; float2 uv : TEXCOORD2; float4 color : COLOR0;
    float3 objectPosition : TEXCOORD3; float2 uv1 : TEXCOORD4; float4 tangent : TEXCOORD5;
    nointerpolation uint instance : TEXCOORD6;
};
MaterialVertexOutput main(MaterialVertexInput input, uint instance : SV_InstanceID) {
    const float4x4 objectToWorld = ObjectTransform(instance);
    MaterialVertexOutput output;
    output.instance = instance;
    float4 world=mul(objectToWorld,float4(input.position,1));
    output.position=mul(gViewProjection,world);output.worldPosition=world.xyz;
    // A placement can scale each local axis independently. Transform normals
    // with the inverse transpose of the rotation/scale basis.
    const float3x3 basis = (float3x3)objectToWorld;
    const float3x3 axes = transpose(basis);
    const float3 scaleSquared = float3(dot(axes[0], axes[0]), dot(axes[1], axes[1]), dot(axes[2], axes[2]));
    output.normal=normalize(mul(basis,input.normal / max(scaleSquared, 1.0e-12F.xxx)));
    output.tangent=float4(mul((float3x3)objectToWorld,input.tangent.xyz),input.tangent.w);
    output.uv=input.uv+ObjectUvShift(instance);output.uv1=input.uv1;output.color=input.color * ObjectTint(instance);output.objectPosition=input.position;
    return output;
}
