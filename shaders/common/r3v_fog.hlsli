// Small emitter variant of Mykhailo Moroz's R3V. Evaluate the smooth K field
// on demand so its 1/h tail also reaches pixels outside the beam's block.
#include "r3v_common.hlsli"

float3 R3vBeamTerms(R3vViewBeam vb, R3vBeam g, float3 startSpan, float3 endSpan, float3 o, float3 v, float sEnter, float sExit, float sigmaS, float sigmaT, float R) {
    const float3 a = g.startWidth.xyz, ab = g.endExtinction.xyz - a;
    const float L = length(ab); const float3 dir = ab / max(L, 1.0e-6F);
    const float w = g.startWidth.w;

    const float s0 = sEnter - vb.sClosest, s1 = sExit - vb.sClosest;
    float3 light = 0.0F.xxx;
    // (2) correction, inside |x| <= sqrt(R^2 - d^2); amplitude A + B x through the point nearest the closest approach
    const float dd = sqrt(vb.d * vb.d + w * w);
    if (dd < R) {
        const float xl = sqrt(R * R - dd * dd), sa = max(vb.sinAlpha, 1.0e-6F);
        const float c0 = max(s0, -xl / sa), c1 = min(s1, xl / sa);
        if (c1 > c0) {
            const float sc = clamp(0.0F, c0, c1);
            float amp[3]; const float at[3] = {c0, sc, c1};
            [unroll] for (uint i = 0u; i < 3u; ++i) {
                const float3 p = o + v * (vb.sClosest + at[i]);
                const float z = dot(p - a, dir), h = sqrt(max(dot(p - a, p - a) - z * z, 0.0F) + w * w);
                amp[i] = R3vSubtended(h, z, L) * exp(-g.endExtinction.w * clamp(z, 0.0F, L) - sigmaT * (vb.sClosest + at[i]));
            }
            const float x0 = c0 * vb.sinAlpha, x1 = c1 * vb.sinAlpha;
            const float B = (x1 - x0) > 1.0e-7F ? (amp[2] - amp[0]) / (x1 - x0) : 0.0F, A = amp[1] - B * sc * vb.sinAlpha;
            const float scale = sigmaS * sigmaS / (16.0F * kR3vPi * kR3vPi); // isotropic, both scatters
            light += g.powerPhase.rgb * scale * R3vCorrection(vb.d, w, vb.sinAlpha, c0, c1, A, B, R);
        }
    }
    // (3) the beam: only where the view ray is beside the segment, t = tClosest + s cos(alpha) in [0, L]
    float b0 = s0, b1 = s1;
    if (abs(vb.cosAlpha) > 1.0e-6F) {
        const float ta = -vb.tClosest / vb.cosAlpha, tb = (L - vb.tClosest) / vb.cosAlpha;
        b0 = max(b0, min(ta, tb)); b1 = min(b1, max(ta, tb));
    } else if (vb.tClosest < 0.0F || vb.tClosest > L) {
        b1 = b0;
    }
    if (b1 > b0) {
        const float sMid = clamp(0.0F, b0, b1);
        const float tMid = clamp(vb.tClosest + sMid * vb.cosAlpha, 0.0F, L);
        const float3 span = lerp(startSpan, endSpan, tMid / max(L, 1.e-6F));
        const float delta = dot(span, cross(v,dir)) / max(vb.sinAlpha, 1.e-6F);
        if (abs(vb.d) > abs(delta) + 5*w) return light;
        float across = R3vRibbon(vb.d - delta, vb.d + delta, w);
        const float3 power = g.powerPhase.rgb * exp(-g.endExtinction.w * tMid);
        light += sigmaS * power * exp(-sigmaT * (vb.sClosest + sMid)) * R3vPhaseHG(g.powerPhase.w, -vb.cosAlpha)
               * R3vCrossing(across, w, vb.sinAlpha, b0, b1);
    }
    return light;
}

float3 FieldSample(float3 pos, inout uint mask) {
    float3 q=sign(pos)*(sqrt(.0225+.152*abs(pos))-.15)/.076+23.5;
    q=clamp(q,0.,47.);
    uint3 lo=min((uint3)q,46u.xxx);
    float3 t=q-lo;
    uint k=(lo.z*48+lo.y)*48+lo.x;
    float3 result=0;
    [unroll] for(uint z=0;z<2;z++) [unroll] for(uint y=0;y<2;y++) {
        uint j=k+48*y+2304*z;
        float4 a=gBeamField[j],b=gBeamField[j+1];
        mask|=asuint(a.w)|asuint(b.w);
        result+=lerp(a.xyz,b.xyz,t.x)*(y?t.y:1-t.y)*(z?t.z:1-t.z);
    }
    return result;
}

float3 R3vFog(float3 o, float3 v, float reach, bool surface) {
    const float R = 0.375F;
    const float sigmaT = gVolumetric.x;
    const uint base = (uint)gDistanceColor.w;
    const uint count = (uint)gFogData[base].x;
    float3 light = 0.0F.xxx;
    const bool cached=count>=4;
    uint mask=0xffffffffu;
    [branch] if (cached) {
        mask=0;
        const float end=min(reach,24.);
        // Grid intervals widen away from the eye. Keep near samples dense,
        // then use 75 cm intervals inside the conservative mask padding.
        const float nearEnd=min(4.5,end);
        // VR halves midpoint samples. Half of the widest step (0.75 m)
        // still fits the 0.8 m conservative mask padding in the field kernel.
        const float stepScale=gLocalSun.w<-.5 ? 2. : 1.;
        const uint closeSteps=max(1u,(uint)ceil(nearEnd/(.375*stepScale)));
        const uint farSteps=(uint)ceil((end-nearEnd)/(.75*stepScale));
        const uint steps=closeSteps+farSteps;
        const float nearStride=nearEnd/closeSteps,farStride=(end-nearEnd)/max(1u,farSteps);
        // Quality integrates each cached interval with Simpson 3/8. Share the
        // end sample between intervals, including the near/far stride change.
        const bool detailed=gLocalSun.w>0.5;
        const float3 origin=o-gFogData[base].yzw;
        float3 left=0;
        if (detailed) left=FieldSample(origin,mask);
        [loop] for(uint j=0;j<steps;j++) {
            float stride=j<closeSteps ? nearStride : farStride;
            float t=j<closeSteps ? (j+.5)*stride : nearEnd+(j-closeSteps+.5)*stride;
            [branch] if (detailed) {
                const float a=t-stride/6, b=t+stride/6, c=t+stride/2;
                float3 midA=FieldSample(origin+v*a,mask)*exp(-sigmaT*a);
                float3 midB=FieldSample(origin+v*b,mask)*exp(-sigmaT*b);
                float3 right=FieldSample(origin+v*c,mask)*exp(-sigmaT*c);
                light+=(left+3*(midA+midB)+right)*(stride/8);
                left=right;
            } else {
                light+=FieldSample(o+v*t-gFogData[base].yzw,mask)*exp(-sigmaT*t)*stride;
            }
        }
        light*=gVolumetricAlbedo.rgb*gVolumetricAlbedo.rgb;
        if (reach>24.) mask=0xffffffffu;
    }
    // Walk occupied bins directly. Unmasked overflow remains exact.
    if (count<32) mask&=(1u<<(count&31))-1u;
    uint overflow=32;
    [loop] while (mask!=0 || overflow<count) {
        uint i;
        if (mask!=0) { i=firstbitlow(mask); mask&=mask-1u; }
        else { i=overflow++; }
        const uint k = base + 1u + 5u * i;
        R3vBeam g;
        g.startWidth = gFogData[k];
        g.endExtinction = gFogData[k+1];
        g.powerPhase = gFogData[k+2];
        g.meta = 0u.xxxx;
        const float3 axis = normalize(g.endExtinction.xyz - g.startWidth.xyz);
        const R3vViewBeam vb = R3vGeometry(o, v, g.startWidth.xyz, axis);
        const float t = clamp(vb.sClosest, 0.0F, reach);
        const float sigmaS = sigmaT * exp(-gVolumetric.y * max(o.y + v.y * t - gVolumetric.z, 0.0F));
        const float4 tag=gFogData[k+3];
        if (surface && tag.w<0) {
            // Gaussian footprint projected along the incident axis onto the receiver.
            float3 offset=o+v*reach-g.endExtinction.xyz;
            float w=g.startWidth.w;
            float incidence=saturate(-dot(tag.xyz,axis));
            float3 radial=offset-axis*dot(offset,axis);
            if (abs(dot(offset,tag.xyz))<max(.001,w*.15) && dot(offset,offset)<400*w*w) {
                float falloff=exp(-.5*dot(radial,radial)/(w*w));
                float optical=sigmaT*reach+g.endExtinction.w*length(g.endExtinction.xyz-g.startWidth.xyz);
                light+=g.powerPhase.rgb*(.35*incidence*falloff*exp(-optical)/(2*kR3vPi*kR3vPi*w*w));
            }
        }
        // Combine the footprint and projected source variance at closest approach.
        // Only sun ribbons carry angular spread. Keep the smooth halo unchanged.
        const float angularSigma = gFogData[k+4].w;
        if (angularSigma > 0) {
            float along = clamp(dot(o + v*t - g.startWidth.xyz, axis), 0.0F,
                                length(g.endExtinction.xyz - g.startWidth.xyz));
            float blur = along * angularSigma;
            g.startWidth.w = sqrt(g.startWidth.w*g.startWidth.w + blur*blur);
        }
        light += gVolumetricAlbedo.rgb * R3vBeamTerms(vb,g, tag.w<0 ? float3(0,0,0) : tag.xyz, gFogData[k+4].xyz, o, v, 0, reach, sigmaS, sigmaT, R);
        if (cached) continue;
        g.startWidth.w = gFogData[k].w;
        // Simpson 3/8 on both sides of the closest point. Quadratic spacing
        // concentrates samples near the beam while bounding work on sky rays.
        float3 field = 0.0F.xxx;
        [unroll] for (uint side = 0; side < 2; ++side) {
            const float span = side == 0 ? -t : reach - t;
            if (abs(span) < 1.e-6F) continue;
            const uint panels = clamp((uint)ceil(sqrt(abs(span)/R)), 1u, 8u);
            float a = t;
            float3 prev = R3vHaloFluence(g, o + v*t, sigmaS, R) * exp(-sigmaT*t);
            [loop] for (uint j = 1; j <= panels; ++j) {
                const float u = float(j) / float(panels);
                const float b = t + span*u*u, step = (b-a)/3.0F;
                const float3 f1 = R3vHaloFluence(g, o + v*(a+step), sigmaS, R) * exp(-sigmaT*(a+step));
                const float3 f2 = R3vHaloFluence(g, o + v*(b-step), sigmaS, R) * exp(-sigmaT*(b-step));
                const float3 last = R3vHaloFluence(g, o + v*b, sigmaS, R) * exp(-sigmaT*b);
                field += 0.375F * abs(step) * (prev + 3*(f1+f2) + last);
                prev = last;
                a = b;
            }
        }
        light += field * gVolumetricAlbedo.rgb * gVolumetricAlbedo.rgb * (sigmaS / (4*kR3vPi));
    }
    return max(light, 0.0F.xxx);
}
