#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(1,0) cbuffer RtpVolumeConstants : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gCameraPosition;          // xyz, w largest number of march steps
    float4 gBoundsMinimumCell;       // xyz, w cell size in metres
    float4 gBoundsMaximumEmission;   // xyz, w blackbody radiance scale
    uint4 gGridLights;               // cells x, y, z, local light count
    float4 gExtinction;              // x smoke, y flame (1/m), z table minimum K, w table range K
    float4 gSmokeAlbedo;
    float4 gFlameGlow;               // radiance of flame that glows cold
    float4 gSunRadiance;
    float4 gSkyRadiance;
    float4 gGroundRadiance;
    float4 gLightPositionRadius[12], gLightIntensity[12], gLightAxis[12];
    float4 gCloudShade, gCloudField, gSunDirection;
    uint4 gTiles;
    float4 gBlackbody[96];
    uint4 gPhotons;
    uint4 gIntegration;
    float4 gOptics;
};
// Two words per cell: half density | half flame << 16; unorm16 kelvin / 4096 | sun << 16 | sky << 24.
DVE_LIVE_BIND(2,0) StructuredBuffer<uint> gCells : register(t2);

// World-space light transport shared by the Vulkan emitter and eye paths.
// A node of eight words is followed by its children or by a leaf payload.
// Bounds are in mesh space for glass, world space for moving coolant.
static const uint side=384, mapSide=512, volumeBase=3*512*512;
static const uint3 dims=uint3(112,72,96);
static const uint shadowBase=volumeBase+112*72*96;
// Only [0, historyBase) is cleared for each frame.
static const uint historyBase=shadowBase+side*side;
static const uint beamBricks=historyBase+volumeBase;
uint Brick(uint3 p,uint3 size) {
    uint3 b=p>>2, n=(size+3)>>2;
    return b.x+n.x*(b.y+n.y*b.z);
}
static const float3 pivot=float3(-.78,.64,.28);
bool Glass(){return gPhotons.x==1;}
bool Tank(){return gPhotons.x==3;}
float3 Lamp(){return Tank()?float3(-.9,3.6,-.75):Glass()?float3(-2,2.15,.18):float3(2.02,1.48,-.12);}
float3 Axis(){return Tank()?normalize(float3(1,-4.38,1.1)):normalize((Glass()?pivot:float3(1.04,.54,.65))-Lamp());}
float3 Horizontal(){return normalize(cross(Axis(),float3(0,1,0)));}
float Spread(){return Tank()?.54:Glass()?.39:1.65;}
float FloorY(){return (Glass()||Tank())?-.78:0;}
float3 GridMin(){return Tank()?float3(-2.45,-.78,-2.1):Glass()?float3(-2,-.78,-1.6):float3(-.8,0,-1.4);}
float3 GridSize(){return float3(4.9,3.15,4.2);}
float2 FloorUV(float3 p){return (p.xz-GridMin().xz)/GridSize().xz;}
float3 Grid(float3 p){return (p-GridMin())/GridSize()*dims;}
uint Cell(uint3 p){return volumeBase+p.x+dims.x*(p.y+dims.y*p.z);}
float3 Turn(float3 d,float s){
    return float3(gOptics.w*d.x+s*d.z,d.y,gOptics.w*d.z-s*d.x);
}
float3 Vec(uint i){return asfloat(uint3(gCells[i],gCells[i+1],gCells[i+2]));}
struct OpticalHit {float t; float3 n;};
OpticalHit Intersect(float3 pos,float3 dir,float limit) {
    float3 o=Glass()?Turn(pos-pivot,-gOptics.z):pos;
    float3 d=Glass()?Turn(dir,-gOptics.z):dir;
    float3 inv=rcp(float3(abs(d.x)<1e-8?1e-8:d.x,abs(d.y)<1e-8?1e-8:d.y,abs(d.z)<1e-8?1e-8:d.z));
    OpticalHit hit;
    hit.t=limit; hit.n=0;
    uint i=gPhotons.y;
    if(gPhotons.x==2) i+=gCells[i];
    [loop] while(i<gPhotons.z) {
        float3 a=(Vec(i)-o)*inv,b=(Vec(i+3)-o)*inv;
        float3 nearT=min(a,b),farT=max(a,b);
        uint next=i+gCells[i+6], count=gCells[i+7];
        if(max(max(nearT.x,nearT.y),max(nearT.z,0.0))>min(min(farT.x,farT.y),min(farT.z,hit.t))) {
            i=next; continue;
        }
        i+=8;
        if(!count)continue;
        [loop] for(uint j=0;j<count;j++) {
            if(Glass()) {
                float3 p=Vec(i), e1=Vec(i+6)-p, e2=Vec(i+12)-p;
                float3 h=cross(d,e2), q=cross(o-p,e1);
                float det=dot(e1,h);
                float3 uvt=float3(dot(o-p,h),dot(d,q),dot(e2,q))/det;
                if(abs(det)>1e-10 && all(uvt.xy>=0) && uvt.x+uvt.y<=1 && uvt.z>.00008 && uvt.z<hit.t) {
                    hit.n=Vec(i+3)*(1-uvt.x-uvt.y)+Vec(i+9)*uvt.x+Vec(i+15)*uvt.y;
                    hit.t=uvt.z;
                }
                i+=18;
            } else {
                float3 delta=o-Vec(i);
                float r=asfloat(gCells[i+3]),c=dot(delta,d),disc=c*c-dot(delta,delta)+r*r;
                if(disc>0) {
                    float t=-c-sqrt(disc);
                    if(t<=.00008) t=-c+sqrt(disc);
                    if(t>.00008 && t<hit.t) {hit.t=t; hit.n=delta+d*t;}
                }
                i+=4;
            }
        }
        i=next;
    }
    if(hit.t<limit) hit.n=normalize(Glass()?Turn(hit.n,gOptics.z):hit.n);
    return hit;
}
float3 Absorb(float distanceM) {
    return exp((Glass()?.93:1.8)*distanceM*log(Glass()?float3(.055,.835,.977):float3(.22,.75,.95)));
}
float Fresnel(float cosine) {
    float f=(gOptics.x-1)/(gOptics.x+1);
    return f*f+(1-f*f)*pow(1-saturate(cosine),5);
}
float FloorDistance(float3 p,float3 d) {
    return d.y<-.0001?max(0.,(FloorY()-p.y)/d.y):100.;
}
// Moving wave tank. The same height and analytic slope are evaluated for
// both eye and photon rays. Frequencies close exactly on a 16 second loop.
float3 Buoy(){
    return float3(.18+.66*gOptics.z,-.19,.08+.28*gOptics.w);
}
float3 Wave(float2 p,float2 source,float k,float phase,float a){
    float2 v=p-source;
    float r=sqrt(dot(v,v)+.008);
    float s,c;
    sincos(r*k-phase,s,c);
    return a*float3(s,c*k*v/r);
}
float3 Surface(float2 p){
    float phase=atan2(gOptics.z,gOptics.w);
    return float3(.15,0,0)+Wave(p,Buoy().xz,15.,phase*12,.014)
          +Wave(p,float2(-1.2,.65),22.,phase*15,.006)
          +Wave(p,float2(.7,-1.2),11.,phase*8,.011);
}
bool TankHit(float3 p,float3 d,out float3 q,out float3 n) {
    q=0; n=0;
    if(d.y>-.05 || p.y<.19) return false;
    float t=(.15-p.y)/d.y;
    [unroll] for(uint i=0;i<3;i++) {
        float3 w=Surface(p.xz+d.xz*t);
        float change=(w.x-p.y-t*d.y)/min(-.04,d.y-dot(w.yz,d.xz));
        t=clamp(t+change,(.182-p.y)/d.y,(.118-p.y)/d.y);
        n=normalize(float3(-w.y,1,-w.z));
    }
    q=p+t*d;
    return t>0 && all(abs(q.xz)<float2(2.3,2.05));
}
float BallT(float3 o,float3 d) {
    float3 offset=o-Buoy();
    float b=dot(offset,d), h=b*b-dot(offset,offset)+.28*.28;
    return h>0 && b<0 ? -b-sqrt(h):100.;
}
