#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(0,0) StructuredBuffer<uint4> gImage : register(t0);

float Luma(float3 c) { return dot(c,float3(.2126,.7152,.0722)); }
float4 main(float4 position:SV_Position, float2 uv:TEXCOORD0):SV_Target0 {
    uint4 info=gImage[0];
    uint id=uint(position.x)+uint(position.y)*info.y;
    float4 raw=asfloat(gImage[16+id]);
    if (!info.z) return raw;
    uint at=info.z+4*id;
    uint4 p=gImage[at];
    if (p.w==0xffffffffu) return raw;
    uint4 n=gImage[at+1];
    float4 d=asfloat(gImage[at+2]),s=asfloat(gImage[at+3]);
    float rough=float(n.w>>24)/255.F;
    float variance=floor(d.w/32.F)/1024.F;
    float young=1.F/max(1.F,float(uint(d.w)&31));
    float sigmaD=.025F+.55F*sqrt(variance)+.12F*young;
    float sigmaS=.015F+.65F*sqrt(s.w)+.08F*young;
    float3 diffuse=d.rgb,specular=s.rgb;
    float wd=1,ws=1;
    // Joint bilateral cross. A single pass reads immutable, temporally
    // integrated moments. Reject separate surfaces and sharp edges first.
    [unroll] for(int i=0;i<4;++i) {
        int2 xy=int2(position.xy)+int2(i==0?-1:i==1?1:0,i==2?-1:i==3?1:0);
        if (any(xy<0) || any(xy>=int2(info.y,info.w))) continue;
        uint k=info.z+4*(uint(xy.x)+uint(xy.y)*info.y);
        uint4 q=gImage[k];
        if (q.w!=p.w) continue;
        uint4 m=gImage[k+1];
        if (n.w!=m.w) continue;
        float3 delta=asfloat(q.xyz)-asfloat(p.xyz);
        float normal=saturate(16.F*dot(asfloat(n.xyz),asfloat(m.xyz))-15.F);
        if (normal<=0 || abs(dot(delta,asfloat(n.xyz)))>.002F+.05F*length(delta)) continue;
        float3 a=asfloat(gImage[k+2].xyz),b=asfloat(gImage[k+3].xyz);
        float x=normal*exp2(-abs(Luma(d.rgb-a))/sigmaD);
        float y=normal*rough*rough*exp2(-abs(Luma(s.rgb-b))/sigmaS);
        diffuse+=x*a; wd+=x;
        specular+=y*b; ws+=y;
    }
    return float4(diffuse/wd+specular/ws,1);
}
