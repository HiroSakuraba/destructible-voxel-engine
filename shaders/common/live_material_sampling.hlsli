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

// Per-pixel tangent/triplanar parallax state shared across baseColor, MR, normal, emissive, and opacity.
struct LiveParallaxState {
    bool active;
    bool triplanar;
    float2 uvOffset;      // UV0/UV1 mode: shift added after TransformMaterialUV
    float2 projOffsetX;   // Triplanar mode: per-projection UV shift
    float2 projOffsetY;
    float2 projOffsetZ;
    float sunVisibility;
};

LiveParallaxState EmptyLiveParallax() {
    LiveParallaxState p;
    p.active = false;
    p.triplanar = false;
    p.uvOffset = 0.0F.xx;
    p.projOffsetX = 0.0F.xx;
    p.projOffsetY = 0.0F.xx;
    p.projOffsetZ = 0.0F.xx;
    p.sunVisibility = 1.0F;
    return p;
}

bool ComputeLiveDerivativeFrame(float3 N, float3 worldPosition, float2 uv,
                                float2 ux, float2 uy, float3 dxPos, float3 dyPos,
                                out float3 outT, out float3 outB) {
    outT = float3(1.0F, 0.0F, 0.0F);
    outB = float3(0.0F, 1.0F, 0.0F);
    const float basisScale = max(max(max(abs(ux.x), abs(ux.y)), max(abs(uy.x), abs(uy.y))), 1.0e-30F);
    const float2 sux = ux / basisScale;
    const float2 suy = uy / basisScale;
    const float3 sdx = dxPos / basisScale;
    const float3 sdy = dyPos / basisScale;
    const float det = sux.x * suy.y - sux.y * suy.x;
    if (abs(det) <= 1.0e-8F) return false;
    float3 T = (sdx * suy.y - sdy * sux.y) / det;
    const float3 rawB = (sdy * sux.x - sdx * suy.x) / det;
    T -= N * dot(N, T);
    if (dot(T, T) <= 1.0e-12F) return false;
    outT = normalize(T);
    const float3 crossNT = cross(N, outT);
    outB = normalize(crossNT) * (dot(crossNT, rawB) < 0.0F ? -1.0F : 1.0F);
    return true;
}

LiveParallaxState ComputeLiveMaterialParallax(
    Texture2D<float4> heightTex, SamplerState heightSampler,
    PolygonMaterialMappingRecord m, float2 uv0, float2 uv1,
    float3 worldPosition, float3 objectPosition, float3 worldNormal,
    float3 cameraWorldPosition, float3 sunDirection, bool wantShadow,
    float3x3 objectRotation) {
    LiveParallaxState state = EmptyLiveParallax();
    // Always compute screen-space derivatives before branching on heightMode so quad derivatives stay valid.
    const float2 baseUv = LiveMaterialUv(m, uv0, uv1, m.heightTexcoord);
    const float2 baseDx = ddx(baseUv);
    const float2 baseDy = ddy(baseUv);
    const float3 posDx = ddx(worldPosition);
    const float3 posDy = ddy(worldPosition);

    const bool local = m.mappingMode == kMaterialMappingObjectTriplanar;
    const float3 p = local ? objectPosition : worldPosition;
    float2 px, py, pz;
    LiveMaterialProjections(m, p, px, py, pz);
    const float2 pxDx = ddx(px), pxDy = ddy(px);
    const float2 pyDx = ddx(py), pyDy = ddy(py);
    const float2 pzDx = ddx(pz), pzDy = ddy(pz);

    if (m.heightMode == kHeightMappingOff || m.heightTexture == kNoMaterialTexture || m.heightScale <= 0.0F) {
        return state;
    }
    const float camDist = distance(cameraWorldPosition, worldPosition);
    if (m.maximumParallaxDistanceMeters <= 0.0F || camDist >= m.maximumParallaxDistanceMeters) {
        return state;
    }
    const float3 N = normalize(worldNormal);
    const float3 V = normalize(cameraWorldPosition - worldPosition);
    const uint shadowSteps = clamp(m.minimumHeightSteps, 4u, 16u);

    if (m.mappingMode < kMaterialMappingWorldTriplanar) {
        float3 T, B;
        if (!ComputeLiveDerivativeFrame(N, worldPosition, baseUv, baseDx, baseDy, posDx, posDy, T, B)) {
            return state;
        }
        const float3 tsV = float3(dot(V, T), dot(V, B), dot(V, N));
        float layerDepth = m.heightReferencePlane;
        bool hit = false;
        const float2 shifted = ApplyMaterialParallaxMapping(
            baseUv, tsV, camDist, m, heightTex, heightSampler, baseDx, baseDy, layerDepth, hit);
        if (!hit) return state;
        state.active = true;
        state.triplanar = false;
        state.uvOffset = shifted - baseUv;
        if (wantShadow) {
            const float3 tsL = float3(dot(sunDirection, T), dot(sunDirection, B), dot(sunDirection, N));
            state.sunVisibility = MaterialParallaxHeightShadow(
                shifted, layerDepth, tsL, m, heightTex, heightSampler, baseDx, baseDy, shadowSteps);
        }
        return state;
    }

    // World/Object triplanar parallax: march each weighted projection using its planar tangent basis.
    const float3 srcN = local ? mul(transpose(objectRotation), N) : N;
    const float3 srcV = local ? mul(transpose(objectRotation), V) : V;
    const float3 srcL = local ? mul(transpose(objectRotation), sunDirection) : sunDirection;
    const float3 weights = MaterialTriplanarWeights(srcN, m.triplanarBlendSharpness);
    const float3 sx = float3(srcN.x < 0.0F ? -1.0F : 1.0F, srcN.y < 0.0F ? -1.0F : 1.0F, srcN.z < 0.0F ? -1.0F : 1.0F);
    const float3 vX = float3(srcV.z, srcV.y, srcV.x * sx.x);
    const float3 vY = float3(srcV.x, srcV.z, srcV.y * sx.y);
    const float3 vZ = float3(srcV.x, srcV.y, srcV.z * sx.z);
    float dX = m.heightReferencePlane, dY = m.heightReferencePlane, dZ = m.heightReferencePlane;
    bool hX = false, hY = false, hZ = false;
    float2 qx = px, qy = py, qz = pz;
    if (weights.x > 1.0e-3F) {
        qx = ApplyMaterialParallaxMapping(px, vX, camDist, m, heightTex, heightSampler, pxDx, pxDy, dX, hX);
    }
    if (weights.y > 1.0e-3F) {
        qy = ApplyMaterialParallaxMapping(py, vY, camDist, m, heightTex, heightSampler, pyDx, pyDy, dY, hY);
    }
    if (weights.z > 1.0e-3F) {
        qz = ApplyMaterialParallaxMapping(pz, vZ, camDist, m, heightTex, heightSampler, pzDx, pzDy, dZ, hZ);
    }
    if (!(hX || hY || hZ)) return state;
    state.active = true;
    state.triplanar = true;
    state.projOffsetX = qx - px;
    state.projOffsetY = qy - py;
    state.projOffsetZ = qz - pz;
    if (wantShadow) {
        const float3 lX = float3(srcL.z, srcL.y, srcL.x * sx.x);
        const float3 lY = float3(srcL.x, srcL.z, srcL.y * sx.y);
        const float3 lZ = float3(srcL.x, srcL.y, srcL.z * sx.z);
        float vis = 0.0F, wSum = 0.0F;
        if (hX) { vis += weights.x * MaterialParallaxHeightShadow(qx, dX, lX, m, heightTex, heightSampler, pxDx, pxDy, shadowSteps); wSum += weights.x; }
        if (hY) { vis += weights.y * MaterialParallaxHeightShadow(qy, dY, lY, m, heightTex, heightSampler, pyDx, pyDy, shadowSteps); wSum += weights.y; }
        if (hZ) { vis += weights.z * MaterialParallaxHeightShadow(qz, dZ, lZ, m, heightTex, heightSampler, pzDx, pzDy, shadowSteps); wSum += weights.z; }
        state.sunVisibility = wSum > 1.0e-5F ? vis / wSum : 1.0F;
    }
    return state;
}

float4 SampleLiveMaterialMapParallax(Texture2D<float4> image, SamplerState samplerState,
    PolygonMaterialMappingRecord m, float2 uv0, float2 uv1, uint channel,
    float3 worldPosition, float3 objectPosition, float3 worldNormal, float3x3 objectRotation,
    LiveParallaxState parallax) {
    if (m.mappingMode < kMaterialMappingWorldTriplanar) {
        const float2 uv = LiveMaterialUv(m, uv0, uv1, channel);
        return image.SampleGrad(samplerState, uv + parallax.uvOffset, ddx(uv), ddy(uv));
    }
    const bool local = m.mappingMode == kMaterialMappingObjectTriplanar;
    const float3 p = local ? objectPosition : worldPosition;
    const float3 N = local ? mul(transpose(objectRotation), worldNormal) : worldNormal;
    const float3 weights = MaterialTriplanarWeights(N, m.triplanarBlendSharpness);
    float2 x, y, z; LiveMaterialProjections(m, p, x, y, z);
    return SampleLiveProjection(image, samplerState, m, x + parallax.projOffsetX, ddx(x), ddy(x), 0) * weights.x +
           SampleLiveProjection(image, samplerState, m, y + parallax.projOffsetY, ddx(y), ddy(y), 1) * weights.y +
           SampleLiveProjection(image, samplerState, m, z + parallax.projOffsetZ, ddx(z), ddy(z), 2) * weights.z;
}

float3 SampleLiveMaterialNormalParallax(Texture2D<float4> image, SamplerState samplerState,
    PolygonMaterialMappingRecord m, float2 uv0, float2 uv1, float3 worldPosition,
    float3 objectPosition, float3 N, float3x3 objectRotation, LiveParallaxState parallax) {
    if (m.normalScale <= 0) return normalize(N);
    if (m.mappingMode < kMaterialMappingWorldTriplanar) {
        const float2 uv = LiveMaterialUv(m, uv0, uv1, m.normalTexcoord);
        return ApplyLiveDerivativeNormal(N, worldPosition, uv,
            DecodeMaterialNormalSample(
                image.SampleGrad(samplerState, uv + parallax.uvOffset, ddx(uv), ddy(uv)).xyz,
                m.mappingFlags), m.normalScale);
    }
    const bool local = m.mappingMode == kMaterialMappingObjectTriplanar;
    const float3 sourceN = local ? mul(transpose(objectRotation), N) : N;
    const float3 weights = MaterialTriplanarWeights(sourceN, m.triplanarBlendSharpness);
    float2 x, y, z; LiveMaterialProjections(m, local ? objectPosition : worldPosition, x, y, z);
    float3 tx = DecodeMaterialNormalSample(
        image.SampleGrad(samplerState, x + parallax.projOffsetX, ddx(x), ddy(x)).xyz, m.mappingFlags) * 2 - 1;
    float3 ty = DecodeMaterialNormalSample(
        image.SampleGrad(samplerState, y + parallax.projOffsetY, ddx(y), ddy(y)).xyz, m.mappingFlags) * 2 - 1;
    float3 tz = DecodeMaterialNormalSample(
        image.SampleGrad(samplerState, z + parallax.projOffsetZ, ddx(z), ddy(z)).xyz, m.mappingFlags) * 2 - 1;
    tx.xy *= m.normalScale; ty.xy *= m.normalScale; tz.xy *= m.normalScale;
    const float3 sn = normalize(sourceN);
    const float3 wx = float3(abs(tx.z) * sn.x, tx.y + sn.y, tx.x + sn.z);
    const float3 wy = float3(ty.x + sn.x, abs(ty.z) * sn.y, ty.y + sn.z);
    const float3 wz = float3(tz.x + sn.x, tz.y + sn.y, abs(tz.z) * sn.z);
    const float3 normal = normalize(wx * weights.x + wy * weights.y + wz * weights.z);
    return local ? normalize(mul(objectRotation, normal)) : normal;
}

// Detail-map UV transform (independent scale/offset/rotation and per-channel UV stream).
float2 LiveDetailUv(PolygonMaterialMappingRecord m, float2 uv0, float2 uv1, uint channel) {
    return TransformMaterialUV((channel == 1u) ? uv1 : uv0,
        float2(m.detailScaleX, m.detailScaleY),
        float2(m.detailOffsetX, m.detailOffsetY),
        m.detailRotationRadians);
}

// Converts a parallax offset computed in base-UV space back to raw UV space and into detail-UV space.
float2 LiveDetailParallaxShift(PolygonMaterialMappingRecord m, LiveParallaxState parallax) {
    if (!parallax.active || parallax.triplanar) return 0.0F.xx;
    const float cb = cos(-m.baseRotationRadians), sb = sin(-m.baseRotationRadians);
    const float2 unrot = float2(cb * parallax.uvOffset.x - sb * parallax.uvOffset.y,
                                sb * parallax.uvOffset.x + cb * parallax.uvOffset.y);
    const float2 rawDelta = float2(
        abs(m.baseScaleX) > 1.0e-6F ? unrot.x / m.baseScaleX : 0.0F,
        abs(m.baseScaleY) > 1.0e-6F ? unrot.y / m.baseScaleY : 0.0F);
    return TransformMaterialUV(rawDelta, float2(m.detailScaleX, m.detailScaleY),
                               0.0F.xx, m.detailRotationRadians);
}

float4 SampleLiveDetailMapParallax(Texture2D<float4> image, SamplerState samplerState,
    PolygonMaterialMappingRecord m, float2 uv0, float2 uv1, uint channel, LiveParallaxState parallax) {
    const float2 uv = LiveDetailUv(m, uv0, uv1, channel);
    const float2 shift = LiveDetailParallaxShift(m, parallax);
    return image.SampleGrad(samplerState, uv + shift, ddx(uv), ddy(uv));
}

float3 SampleLiveDetailNormalParallax(Texture2D<float4> image, SamplerState samplerState,
    PolygonMaterialMappingRecord m, float2 uv0, float2 uv1, uint channel, float3 worldPosition,
    float3 shadingNormal, float strength, LiveParallaxState parallax) {
    if (strength <= 0.0F) return normalize(shadingNormal);
    const float2 uv = LiveDetailUv(m, uv0, uv1, channel);
    const float2 shift = LiveDetailParallaxShift(m, parallax);
    // kMaterialFlagNormalBc5 is scoped to the main Normal channel only; strip it for detail normals.
    const uint detailFlags = m.mappingFlags & ~kMaterialFlagNormalBc5;
    const float3 encoded = DecodeMaterialNormalSample(
        image.SampleGrad(samplerState, uv + shift, ddx(uv), ddy(uv)).xyz,
        detailFlags);
    return ApplyLiveDerivativeNormal(shadingNormal, worldPosition, uv, encoded,
                                     strength * max(m.detailNormalScale, 0.0F));
}
#endif
