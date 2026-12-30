// Small emitter variant of Mykhailo Moroz's R3V. Evaluate the smooth K field
// on demand so its 1/h tail also reaches pixels outside the beam's block.
#include "r3v_common.hlsli"

float3 R3vBeamTerms(R3vBeam g, float3 o, float3 v, float sEnter, float sExit, float sigmaS, float sigmaT, float R) {
    const float3 a = g.startWidth.xyz, ab = g.endExtinction.xyz - a;
    const float L = length(ab); const float3 dir = ab / max(L, 1.0e-6F);
    const float w = g.startWidth.w;
    const R3vViewBeam vb = R3vGeometry(o, v, a, dir);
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
    if (b1 > b0 && abs(vb.d) < 5.0F * w) {
        const float sMid = clamp(0.0F, b0, b1);
        const float tMid = clamp(vb.tClosest + sMid * vb.cosAlpha, 0.0F, L);
        float across = R3vGaussian(vb.d, w);
        const float3 power = g.powerPhase.rgb * exp(-g.endExtinction.w * tMid);
        light += sigmaS * power * exp(-sigmaT * (vb.sClosest + sMid)) * R3vPhaseHG(g.powerPhase.w, -vb.cosAlpha)
               * R3vCrossing(across, w, vb.sinAlpha, b0, b1);
    }
    return light;
}

float3 R3vFog(float3 o, float3 v, float reach) {
    const float R = 0.375F;
    const float sigmaT = gVolumetric.x;
    const uint base = (uint)gDistanceColor.w;
    const uint count = (uint)gFogData[base].x;
    float3 light = 0.0F.xxx;
    [loop] for (uint i = 0; i < count; ++i) {
        const uint k = base + 1u + 3u * i;
        R3vBeam g;
        g.startWidth = gFogData[k];
        g.endExtinction = gFogData[k+1];
        g.powerPhase = gFogData[k+2];
        g.meta = 0u.xxxx;
        const float3 axis = normalize(g.endExtinction.xyz - g.startWidth.xyz);
        const R3vViewBeam vb = R3vGeometry(o, v, g.startWidth.xyz, axis);
        const float t = clamp(vb.sClosest, 0.0F, reach);
        const float sigmaS = sigmaT * exp(-gVolumetric.y * max(o.y + v.y * t - gVolumetric.z, 0.0F));
        light += gVolumetricAlbedo.rgb * R3vBeamTerms(g, o, v, 0, reach, sigmaS, sigmaT, R);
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
