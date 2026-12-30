#ifndef DVE_LIVE_MATERIAL_SAMPLING_HLSLI
#define DVE_LIVE_MATERIAL_SAMPLING_HLSLI
#include "material_mapping.hlsli"

float2 LiveMaterialUv(PolygonMaterialMappingRecord m,float2 uv0,float2 uv1,uint channel) {
    return TransformMaterialUV((m.mappingMode==kMaterialMappingUV1 || channel==1)?uv1:uv0,
        float2(m.baseScaleX,m.baseScaleY),float2(m.baseOffsetX,m.baseOffsetY),m.baseRotationRadians);
}
void LiveMaterialProjections(PolygonMaterialMappingRecord m,float3 p,
                             out float2 x,out float2 y,out float2 z) {
    MaterialTriplanarCoordinates(p,m.triplanarScale,x,y,z);
    const float2 scale=float2(m.baseScaleX,m.baseScaleY),offset=float2(m.baseOffsetX,m.baseOffsetY);
    x=TransformMaterialUV(x,scale,offset,m.baseRotationRadians);
    y=TransformMaterialUV(y,scale,offset,m.baseRotationRadians);
    z=TransformMaterialUV(z,scale,offset,m.baseRotationRadians);
}
// A voxel's pictures may be read somewhere else than where the triangle is (relief), so their footprint can be given
// apart, and their repeats can be broken up (texture anti-tiling, src/voxel_textures.cpp). Both are off unless set.
#ifdef DVE_LIVE_SURFACE_EXTRAS
static bool gMapFootprintGiven=false;
static float3 gMapDx=0.0F.xxx,gMapDy=0.0F.xxx;
static float gMapBand=0.0F;
static bool gPreserveTileContrast=false;
#endif
float4 SampleLiveProjection(Texture2D<float4> image,SamplerState samplerState,PolygonMaterialMappingRecord m,float2 uv,float2 dx,float2 dy,int projection) {
#ifdef DVE_LIVE_SURFACE_EXTRAS
    if(gMapFootprintGiven){
        // Turned and scaled with the coordinates themselves
        const float2 sx=projection==0?gMapDx.zy:projection==1?gMapDx.xz:gMapDx.xy,sy=projection==0?gMapDy.zy:projection==1?gMapDy.xz:gMapDy.xy;
        const float2 scale=float2(m.baseScaleX,m.baseScaleY);const float k=max(abs(m.triplanarScale),1.0e-6F);
        dx=TransformMaterialUV(sx*k,scale,0.0F.xx,m.baseRotationRadians);dy=TransformMaterialUV(sy*k,scale,0.0F.xx,m.baseRotationRadians);
    }
    if(gMapBand>0.0F){
        const UntiledTaps t=UntiledAt(uv,gMapBand,projection);
        float4 sum=0.0F.xxxx;
        [unroll] for(uint i=0u;i<4u;++i)sum+=t.weight[i]*image.SampleGrad(samplerState,uv+t.shift[i],dx,dy);
        // The coarsest mip is the colour mean in linear space. Data maps keep the original weights.
        if (gPreserveTileContrast) {
            const UntiledVp vp = UntiledVpWeights(t.weight[0], t.weight[1], t.weight[2], t.weight[3], 1.0F);
            if (vp.gain > 1.0F) {
                const float3 lum = float3(0.2126F, 0.7152F, 0.0722F);
                const float mean = dot(image.SampleLevel(samplerState, 0.5F.xx, 32.0F).rgb, lum);
                sum.rgb = max(0.0F.xxx, sum.rgb + UntiledVpLift(dot(sum.rgb, lum), mean, vp.gain));
            }
        }
        return sum;
    }
#endif
    return image.SampleGrad(samplerState,uv,dx,dy);
}
float4 SampleLiveMaterialMap(Texture2D<float4> image,SamplerState samplerState,
    PolygonMaterialMappingRecord m,float2 uv0,float2 uv1,uint channel,
    float3 worldPosition,float3 objectPosition,float3 worldNormal,float3x3 objectRotation) {
    if(m.mappingMode<kMaterialMappingWorldTriplanar){
        const float2 uv=LiveMaterialUv(m,uv0,uv1,channel);
        return image.SampleGrad(samplerState,uv,ddx(uv),ddy(uv));
    }
    const bool local=m.mappingMode==kMaterialMappingObjectTriplanar;
    const float3 p=local?objectPosition:worldPosition;
    const float3 N=local?mul(transpose(objectRotation),worldNormal):worldNormal;
    const float3 weights=MaterialTriplanarWeights(N,m.triplanarBlendSharpness);
    float2 x,y,z;LiveMaterialProjections(m,p,x,y,z);
    return SampleLiveProjection(image,samplerState,m,x,ddx(x),ddy(x),0)*weights.x+
           SampleLiveProjection(image,samplerState,m,y,ddx(y),ddy(y),1)*weights.y+
           SampleLiveProjection(image,samplerState,m,z,ddx(z),ddy(z),2)*weights.z;
}
float3 ApplyLiveDerivativeNormal(float3 N,float3 worldPosition,float2 uv,float3 encoded,float strength) {
    N=normalize(N);
    if(strength<=0)return N;
    float3 n=encoded*2-1;n.xy*=strength;
    const float magnitude=dot(n,n);
    n=magnitude>1e-12F?n*rsqrt(magnitude):float3(0,0,1);
    float2 ux=ddx(uv),uy=ddy(uv);
    // A frame's orientation must not depend on texel density or screen/ray footprint.
    const float basisScale=max(max(max(abs(ux.x),abs(ux.y)),max(abs(uy.x),abs(uy.y))),1e-30F);
    ux/=basisScale;uy/=basisScale;
    const float3 dx=ddx(worldPosition)/basisScale,dy=ddy(worldPosition)/basisScale;
    const float det=ux.x*uy.y-ux.y*uy.x;
    if(abs(det)<=1e-8F)return N;
    float3 T=(dx*uy.y-dy*ux.y)/det;
    const float3 rawB=(dy*ux.x-dx*uy.x)/det;
    T-=N*dot(N,T);
    if(dot(T,T)<=1e-12F)return N;
    T=normalize(T);
    const float3 B=normalize(cross(N,T))*(dot(cross(N,T),rawB)<0?-1:1);
    return normalize(T*n.x+B*n.y+N*n.z);
}
float3 SampleLiveMaterialNormal(Texture2D<float4> image,SamplerState samplerState,
    PolygonMaterialMappingRecord m,float2 uv0,float2 uv1,float3 worldPosition,
    float3 objectPosition,float3 N,float3x3 objectRotation) {
    if(m.normalScale<=0)return normalize(N);
    if(m.mappingMode<kMaterialMappingWorldTriplanar){
        const float2 uv=LiveMaterialUv(m,uv0,uv1,m.normalTexcoord);
        return ApplyLiveDerivativeNormal(N,worldPosition,uv,
            DecodeMaterialNormalSample(
                image.SampleGrad(samplerState,uv,ddx(uv),ddy(uv)).xyz,
                m.mappingFlags),m.normalScale);
    }
    const bool local=m.mappingMode==kMaterialMappingObjectTriplanar;
    const float3 sourceN=local?mul(transpose(objectRotation),N):N;
    const float3 weights=MaterialTriplanarWeights(sourceN,m.triplanarBlendSharpness);
    float2 x,y,z;LiveMaterialProjections(m,local?objectPosition:worldPosition,x,y,z);
    float3 tx=DecodeMaterialNormalSample(
        image.SampleGrad(samplerState,x,ddx(x),ddy(x)).xyz,m.mappingFlags)*2-1;
    float3 ty=DecodeMaterialNormalSample(
        image.SampleGrad(samplerState,y,ddx(y),ddy(y)).xyz,m.mappingFlags)*2-1;
    float3 tz=DecodeMaterialNormalSample(
        image.SampleGrad(samplerState,z,ddx(z),ddy(z)).xyz,m.mappingFlags)*2-1;
    tx.xy*=m.normalScale;ty.xy*=m.normalScale;tz.xy*=m.normalScale;
    // Whiteout triplanar blend (matches dve::triplanar_whiteout_normal in
    // include/dve/triplanar_normal.hpp): a neutral (0,0,1) sample reproduces sn exactly.
    const float3 sn=normalize(sourceN);
    const float3 wx=float3(abs(tx.z)*sn.x,tx.y+sn.y,tx.x+sn.z);
    const float3 wy=float3(ty.x+sn.x,abs(ty.z)*sn.y,ty.y+sn.z);
    const float3 wz=float3(tz.x+sn.x,tz.y+sn.y,abs(tz.z)*sn.z);
    const float3 normal=normalize(wx*weights.x+wy*weights.y+wz*weights.z);
    return local?normalize(mul(objectRotation,normal)):normal;
}
#endif
