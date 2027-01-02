#include "particle_optics.hlsli"
DVE_LIVE_BIND(3,0) RWStructuredBuffer<uint> flux : register(u3);

// Resolve on the world-space receiver. Camera motion needs no velocity
// buffer. Reject changes in illumination before they can trail the jet.
void Resolve(uint i) {
    uint p=3*i, h=historyBase+p;
    uint3 v=uint3(flux[p],flux[p+1],flux[p+2]);
    if(gIntegration.y>1) {
        uint3 old=uint3(flux[h],flux[h+1],flux[h+2]);
        float a=max(v.x,max(v.y,v.z)), b=max(old.x,max(old.y,old.z));
        float confidence=1.-smoothstep(.35,.9,abs(a-b)/max(1.,max(a,b)));
        float weight=confidence*(1.-rcp(float(gIntegration.y)));
        if(weight>0) v=uint3(round(lerp(float3(v),float3(old),weight)));
    }
    flux[h]=v.x; flux[h+1]=v.y; flux[h+2]=v.z;
}

// Include the positive halo so no trilinear footprint crossing an empty
// brick can lose a nonzero corner. Grid dimensions are multiples of four.
[numthreads(64,1,1)]
void main(uint i:SV_DispatchThreadID) {
    if(gIntegration.y && i<mapSide*mapSide) Resolve(i);
    if(!gIntegration.w || i>=112*72*96/64) return;
    uint3 start=4*uint3(i%28,(i/28)%18,i/(28*18));
    uint occupied=0;
    [loop]for(uint z=0;z<=4;z++) [loop]for(uint y=0;y<=4;y++) {
        uint3 q=min(start+uint3(0,y,z),dims-1);
        uint base=Cell(q);
        occupied|=flux[base]|flux[base+1]|flux[base+2]|flux[base+3]|flux[base+min(4u,dims.x-1-q.x)];
    }
    flux[beamBricks+i]=occupied;
}
