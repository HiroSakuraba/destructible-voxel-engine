#include "common/r3v_common.hlsli"
[[vk::binding(0,0)]] StructuredBuffer<float4> beams : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<float4> field : register(u1);

// A world-space nonuniform grid with finer samples near the viewer.
// q is in half cells. At the last node the window extends 24.51 m.
[numthreads(4,4,4)]
void main(uint3 id : SV_DispatchThreadID) {
    const float3 q=float3(id)-23.5;
    const float3 p=beams[0].yzw+q*(.15+.038*abs(q));
    const float4 medium=beams[1];
    const float sigma=medium.x*exp(-medium.y*max(0,p.y-medium.z));
    float3 light=0;
    uint mask=0;
    const uint count=(uint)beams[0].x;
    // Conservative radius includes interpolation and half a march step.
    const float padding=length(.19+.076*abs(q))+.8;
    [loop] for (uint i=0;i<count;i++) {
        uint k=2+5*i;
        R3vBeam g;
        g.startWidth=beams[k];
        g.endExtinction=beams[k+1];
        g.powerPhase=beams[k+2];
        g.meta=0u.xxxx;
        light+=R3vHaloFluence(g,p,sigma,.375);
        const float3 ab=g.endExtinction.xyz-g.startWidth.xyz;
        const float3 ap=p-g.startWidth.xyz;
        const float dist=length(ap-ab*saturate(dot(ap,ab)/max(dot(ab,ab),1.e-12)));
        const float spread=beams[k+3].w<0 ? 0 : max(length(beams[k+3].xyz),length(beams[k+4].xyz));
        // Use the widest possible end footprint so the grid never rejects a soft edge
        // or a grazing receiver impact spot (r3v_fog.hlsli evaluates up to 20 * width).
        const float blur = beams[k+4].w * length(ab);
        const float impactPad = beams[k+3].w < 0 ? 20.0 * g.startWidth.w : 5.0 * sqrt(g.startWidth.w*g.startWidth.w+blur*blur);
        if (i<32 && dist<=padding+spread+impactPad) mask|=1u<<(i&31);
    }
    field[(id.z*48+id.y)*48+id.x]=float4(light*sigma/(4*kR3vPi),asfloat(mask));
}
