// DVE's single-sample D3D12 photometric resolve. Keep RaySynapse's motion,
// visibility and temporal reconstruction, then use the player's display curves.
#include "resolve.slang"
#include "common/tonemap_curves.hlsli"

float3 viewRay(float2 pixel) {
    float2 p=pixel*frame.screen.zw*float2(2,-2)+float2(-1,1);
    float3 x=float3(frame.vp.x.x,frame.vp.y.x,frame.vp.z.x);
    float3 y=float3(frame.vp.x.y,frame.vp.y.y,frame.vp.z.y);
    float3 w=float3(frame.vp.x.w,frame.vp.y.w,frame.vp.z.w);
    return normalize(cross(x-p.x*w,y-p.y*w))*sign(dot(x,cross(y,w)));
}

#ifdef DVE_ATMOSPHERE
#include "raysynapse_atmosphere.slang"
#else
float cloudHash(float2 uv) {
    float3 v=frac(uv.xyx*float3(.1031,.1030,.0973));
    v+=dot(v,v.yzx+33.33);
    return frac((v.x+v.y)*v.z);
}
float cloudNoise(float2 p) {
    float2 f=frac(p),b=floor(p);
    f=f*f*(3-2*f);
    return lerp(lerp(cloudHash(b),cloudHash(b+float2(1,0)),f.x),
                lerp(cloudHash(b+float2(0,1)),cloudHash(b+1),f.x),f.y);
}

// DXR cannot use the raster-only panorama. Both direct modes use the
// atmospheric sky sample in clear.rgb, independent of environment lighting.
float3 directSky(float3 ray) {
    float3 sky=frame.clear.rgb;
    if (frame.finishTone.w<.5) return sky;
    float altitude=saturate(ray.y);
    float3 horizon=lerp(sky,sky.bbb,.28);
    sky=lerp(horizon,sky,smoothstep(0.,.5,altitude));
    float cover=frame.finishTone.z-1;
    if (cover>0 && ray.y>0) {
        float2 p=ray.xz/(altitude+.035)*1.6+frame.eyeTime.w*float2(.013,.005);
        float n=.55*cloudNoise(p)+.27*cloudNoise(p*2.1)+.13*cloudNoise(p*4.4)+.05*cloudNoise(p*9.1);
        float a=smoothstep(.64-.42*cover,.80-.42*cover,n)*smoothstep(.01,.10,altitude);
        sky=lerp(sky,frame.clear.bbb*(1.25+.85*n),a);
    }
    return sky;
}

#endif

// RaySynapse stores pre-exposed linear HDR and axial depth in its two
// history buffers. Keep one fresh observation even at maximum confidence.
float3 denoiseRays(int2 p,float4 mv,float3 fresh) {
    int2 size=int2(frame.screen.xy);
    float3 sum=fresh,square=fresh*fresh;
    float n=1;
    float3 lo=fresh,hi=fresh;
    float same=0;
    [unroll] for(int k=0;k<9;k++) {
        int2 q=p+int2(k%3-1,k/3-1);
        if(k==4 || any(q<0) || any(q>=size)) continue;
        float4 other=motion.Load(int3(q,0));
        if(other.w<=0 || abs(other.w-mv.w)>max(.003,.012*mv.w) ||
           length((other.xy-mv.xy)*frame.screen.xy)>1.5) continue;
        float3 s=sceneUnits(sceneColor.Load(int3(q,0)).rgb);
        float3 delta=abs(s-fresh);
        same+=float(max(delta.x,max(delta.y,delta.z))<.012);
        sum+=s; square+=s*s; n+=1;
        lo=min(lo,s); hi=max(hi,s);
    }
    // A coherent patch on either side of a painted edge should stay sharp.
    if (same>=3 && n-same>=2 && length(hi-lo)>.15) return fresh;
    float3 mean=sum/n;
    float3 sigma=sqrt(max(0,square/n-mean*mean));
    // Clip isolated highlights, avoiding a blur across a luma or depth edge.
    float3 cur=clamp(fresh,mean-2*sigma-.01,mean+2*sigma+.01);
    float variance=dot(sigma,float3(.2126,.7152,.0722));
    cur=lerp(cur,mean,.26*saturate(variance*5)*saturate((n-3)*.25));
    if(frame.temporal.x<=0 || mv.z<=0) return cur;
    float2 at=float2(p)+mv.xy*frame.screen.xy;
    int2 origin=int2(floor(at));
    float4 prior=0;
    [unroll] for(int j=0;j<4;j++) {
        int2 t=origin+int2(j%2,j/2);
        if(any(t<0) || any(t>=size)) continue;
        float4 old=previous.Load(int3(t,0));
        if(old.w<=0 || abs(old.w-mv.z)>max(.004,.012*mv.z)) continue;
        float2 w=1-abs(at-float2(t));
        prior+=float4(old.rgb,1)*w.x*w.y;
    }
    if(prior.w<.6) return cur;
    // Clamp a reprojected history sample to a variance envelope. A small
    // floor permits low-energy reflection samples on otherwise black pixels.
    float3 radius=1.35*sigma+.012;
    float3 old=clamp(prior.rgb/prior.w,max(lo-.012,mean-radius),min(hi+.012,mean+radius));
    float speed=length(mv.xy*frame.screen.xy);
    float3 excess=abs(old-fresh)/(.05+sigma);
    float trust=saturate(1.65-.38*max(excess.r,max(excess.g,excess.b)));
    float weight=frame.temporal.x*prior.w*trust/(1+.028*speed);
    return lerp(cur,old,weight);
}

// Decompose before gathering so sharp direct light and texture detail never
// enter the specular blur. A zero reflected share is a valid observation.
float3 reflection(float4 sampleColor, out uint group) {
    uint bits=f32tof16(sampleColor.a)-0x4000u;
    group=bits>>12;
    uint3 share=uint3(bits>>8,bits>>4,bits)&15u;
    return sceneUnits(sampleColor.rgb)*(float3(share)/15.);
}

float3 filterReflection(int2 p,float4 mv,float3 direct,float3 fresh,uint group) {
    int2 size=int2(frame.screen.xy);
    float3 sum=fresh,square=fresh*fresh;
    float weight=1;
    int radius=group==2 ? 2 : 1;
    [loop] for(int y=-radius;y<=radius;y++) {
        [loop] for(int x=-radius;x<=radius;x++) {
            int2 q=p+int2(x,y);
            if((x==0 && y==0) || any(q<0) || any(q>=size)) continue;
            float4 other=motion.Load(int3(q,0));
            float4 sampleColor=sceneColor.Load(int3(q,0));
            uint kind;
            float3 tap=reflection(sampleColor,kind);
            if(kind!=group || other.w<=0 || abs(other.w-mv.w)>max(.004,.025*mv.w) ||
                length((other.xy-mv.xy)*frame.screen.xy)>1.5) continue;
            float3 base=sceneUnits(sampleColor.rgb)-tap;
            float3 diff=(base-direct)/(.08+base+direct);
            float w=rcp(1+.2*(x*x+y*y)+8*dot(diff,diff));
            sum+=tap*w; square+=tap*tap*w; weight+=w;
        }
    }
    float3 mean=sum/weight;
    float3 sigma=sqrt(max(0,square/weight-mean*mean));
    float3 cur=lerp(fresh,mean,group==2 ? .96 : group==1 ? .67 : .06);
    if(frame.temporal.x<=0 || mv.z<=0) return cur;
    float2 at=float2(p)+mv.xy*frame.screen.xy;
    int2 origin=int2(floor(at));
    float4 prior=0;
    [unroll] for(int j=0;j<4;j++) {
        int2 t=origin+int2(j%2,j/2);
        if(any(t<0) || any(t>=size)) continue;
        float4 old=previous.Load(int3(t,0));
        // Negative depth distinguishes reflection history from the SDK's
        // combined lighting history at cutouts and transparent surfaces.
        if(old.w>=0 || abs(old.w+mv.z)>max(.004,.012*mv.z)) continue;
        float2 w=1-abs(at-float2(t));
        prior+=float4(old.rgb,1)*w.x*w.y;
    }
    if(prior.w<.6) return cur;
    float3 extent=sigma*.85+.006;
    float3 old=clamp(prior.rgb/prior.w,mean-extent,mean+extent);
    float speed=length(mv.xy*frame.screen.xy);
    float trust=group==2 ? .95 : group==1 ? .75 : .16;
    return lerp(cur,old,frame.temporal.x*prior.w*trust/(1+.025*speed));
}

Resolved dveResolve(float4 position:SV_Position) {
    Resolved o=psResolve(position);
    int2 pixel=int2(position.xy);
    float4 mv=motion.Load(int3(pixel,0));
    float3 value=o.history.rgb;
    if (frame.finishTone.x>.5 && mv.w>0 && mv.w<59999.) {
        float4 current=sceneColor.Load(int3(pixel,0));
        uint group;
        float3 fresh=reflection(current,group);
        if (group<3u) {
            float3 direct=sceneUnits(current.rgb)-fresh;
            float3 spec=filterReflection(pixel,mv,direct,fresh,group);
            value=direct+spec;
            o.history=float4(min(spec,65000.),-mv.w);
        } else if (current.a>=.999) {
            value=denoiseRays(pixel,mv,sceneUnits(current.rgb));
            o.history.rgb=min(value,65000.);
        }
    }
#ifdef DVE_ATMOSPHERE
    value=atmosphereComposite(value,position.xy,mv.w,sceneColor.Load(int3(pixel,0)).a);
#else
    if (mv.w==0) {
        float alpha=sceneColor.Load(int3(pixel,0)).a;
        value+=(directSky(viewRay(position.xy))-frame.clear.rgb)*saturate(1-alpha);
    }
#endif
    float3 c=max(0,value*frame.ambientExposure.w);
    uint op=uint(round(frame.finishTone.y*4));
    float3 mapped=op==0 ? TonemapACES(c) : op==1 ? TonemapReinhard(c) :
                  op==3 ? TonemapAgX(c) : op==4 ? TonemapPBRNeutral(c) : c;
    o.display=float4(LinearToSrgb(saturate(mapped)),1);
    return o;
}
