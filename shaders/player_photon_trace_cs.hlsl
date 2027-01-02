#include "particle_optics.hlsli"
DVE_LIVE_BIND(3,0) RWStructuredBuffer<uint> flux : register(u3);
float Rand(uint n) {
    n^=n>>16; n*=0x7feb352d; n^=n>>15; n*=0x846ca68b; n^=n>>16;
    return float(n>>8)*(1./16777216.);
}
void Splat(float3 p,float3 energy) {
    float2 u=FloorUV(p)*mapSide-.5;
    if(any(u<0)||any(u>=mapSide-1)) return;
    uint2 base=uint2(u);
    float2 f=frac(u);
    [unroll] for(uint j=0;j<4;j++){
        uint2 offset=uint2(j&1,j>>1);
        float w=(offset.x?f.x:1-f.x)*(offset.y?f.y:1-f.y);
        uint a=3*(base.x+offset.x+(base.y+offset.y)*mapSide);
        uint3 e=uint3(round(energy*(w*4096)));
        InterlockedAdd(flux[a],e.r); InterlockedAdd(flux[a+1],e.g); InterlockedAdd(flux[a+2],e.b);
    }
}
// Foundry's ground layer has a continuous surface, even though the
// simulation and the airborne part of the jet are discrete particles.
float FilmHeight(float2 xz) {
    float2 q=(xz-float2(.15,-.45))/.035;
    if(any(q<0.) || any(q>=63.)) return 0;
    uint base=gPhotons.y+1+uint(q.x)+64*uint(q.y);
    float2 f=frac(q);
    return lerp(lerp(asfloat(gCells[base]),asfloat(gCells[base+1]),f.x),
                lerp(asfloat(gCells[base+64]),asfloat(gCells[base+65]),f.x),f.y);
}
bool FilmCaustic(float3 o,float3 d,float t,float3 power) {
    if(gCells[gPhotons.y]==1 || d.y>=-.1) return false;
    float3 p=o+d*max(0.,t+.044/d.y);
    float height=FilmHeight(p.xz);
    if(height<.003) return false;
    p=o+d*max(0.,t+height/d.y);
    height=FilmHeight(p.xz);
    if(height<.003) return false;
    float2 e=float2(.025,0);
    float dx=FilmHeight(p.xz+e)-FilmHeight(p.xz-e);
    float dz=FilmHeight(p.xz+e.yx)-FilmHeight(p.xz-e.yx);
    float3 n=normalize(float3(-dx,.05,-dz));
    if(dot(d,n)>=0) return false;
    float3 td=refract(d,n,rcp(gOptics.x));
    if(td.y>=-.01) return false;
    float dist=-height/td.y;
    Splat(p+dist*td,power*Absorb(dist)*(1-Fresnel(-dot(d,n))));
    return true;
}
// Scatter along each external specular segment, only inside the bounded fog grid.
void Beam(float3 o,float3 d,float t,float3 energy,float jitter) {
    if(gOptics.y==0) return;
    float3 p=Grid(o);
    float3 step=d*.04375*dims/GridSize();
    uint value=uint(round(dot(energy,float3(.2126,.7152,.0722))*4096));
    [loop] for(float k=jitter;k<min(145.,t/.04375);k++) {
        float3 q=p+k*step;
        if(any(q<0)||any(q>=dims)) break;
        InterlockedAdd(flux[Cell(uint3(q))],value);
    }
}
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    // Four strata per emitter texel for film. Only one owner writes
    // its shadow depth. All four deposit a quarter of the emitted energy.
    bool movie=gSmokeAlbedo.w>1.5 || gIntegration.z==4;
    uint id=tid.x+tid.y*side*side;
    float2 delta=movie?(.25+.5*float2(tid.y&1,tid.y>>1)):float2(.5,.5);
    // Cycle through the Movie strata on a stationary emitter lattice.
    bool paired=(gIntegration.z&8u)!=0;
    if(gIntegration.y) {
        // Alternate opposite corners. The two strata in each pair have
        // a centroid at the emitter texel centre.
        uint phase=paired?((gIntegration.z&1)^(3*tid.y)):gIntegration.z;
        delta=.25+.5*float2(phase&1,phase>>1);
        id=tid.x+phase*side*side;
    }
    float2 uv=(float2(tid.x%side,tid.x/side)+delta)/side*2-1;
    float3 axis=Axis(),h=Horizontal(),v=cross(h,axis);
    float3 o=Lamp(),d=normalize(axis+Spread()*(h*uv.x+v*uv.y));
    float3 power=pow(saturate(dot(d,axis)),3)*float3(1,1,1);
    if(movie)power*=.25;
    else if(paired)power*=.5;
    if(gPhotons.x==3){
        float3 q,n;
        if(!gPhotons.w || !TankHit(o,d,q,n)) return;
        float3 td=normalize(refract(d,n,rcp(gOptics.x)));
        float dist=FloorDistance(q,td);
        float sphere=BallT(q,td);
        power*=float3(.57,.89,1)*(1-Fresnel(-dot(d,n)));
        Beam(q,td,min(dist,sphere),power,Rand(id));
        if(sphere>dist) Splat(q+dist*td,power);
        return;
    }
    if(!Glass()) power*=float3(.08,.58,1);
    uint nesting=0;
    [loop] for(uint bounce=0;bounce<=gPhotons.w;bounce++) {
        float floorT=FloorDistance(o,d);
        OpticalHit hit=Intersect(o,d,min(floorT,8.));
        if(!bounce) { if(!tid.y) flux[shadowBase+tid.x]=asuint(hit.t<min(8.,floorT)?hit.t:100.); }
        else if(nesting==0) Beam(o,d,hit.t,power,Rand(id+4321*bounce));
        if(hit.t>=min(8.,floorT)) {
            if(nesting==0 && floorT<8) {
                if(gPhotons.x==2 && bounce<gPhotons.w) {
                    if(FilmCaustic(o,d,floorT,power)) break;
                }
                if(bounce) Splat(o+d*floorT,power);
            }
            break;
        }
        if(bounce>=gPhotons.w) break;
        if(nesting>0) power*=Absorb(hit.t);
        o+=d*hit.t;
        bool entering=dot(d,hit.n)<0;
        float3 n=entering?hit.n:-hit.n;
        uint next=entering?nesting+1:max(1u,nesting)-1;
        // Overlapping water parcels are a union. Skip interfaces inside the same medium.
        if(!nesting || !next) {
            float3 td=refract(d,n,entering?rcp(gOptics.x):gOptics.x);
            if(dot(td,td)<.01 || Rand(id+97123*bounce)<Fresnel(-dot(n,d))) d=reflect(d,n);
            else { d=normalize(td); nesting=next; }
        } else nesting=next;
        o+=d*.00015;
    }
}
