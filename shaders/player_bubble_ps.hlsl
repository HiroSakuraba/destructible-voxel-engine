// Physically based soap-bubble fragment shader for dve_player's native Vulkan BubblePass.
// Combines divergence-free 2D curl-flow Marangoni advection, gravity drainage, exact
// 380-780 nm Abeles TMM LUT interference (ThinFilmPreset::SoapFilm), and live DVE HDR
// sky cubemap + directional sun specular glints.
#include "common/live_bindings.hlsli"
#include "common/thin_film.hlsli"
#include "common/environment_ibl.hlsli"

struct BubbleInstanceGpu {
    float4 centerRadius;
    float4 velWobble;
    float4 ringPosRadius;
    float4 attachPinchThickAge;
    float4 phaseStretchFlags;
};

DVE_LIVE_BIND(0, 0) cbuffer BubbleFrameConstants : register(b0) {
    float4x4 gViewProjection;
    float4 gCameraPosTime;       // xyz = camera world pos, w = simTimeSeconds
    float4 gSunDirIntensity;     // xyz = unit toward sun, w = sun intensity
    float4 gSunColorEnvGain;     // rgb = sun color, w = environment intensity
    float4 gEnvParams;           // x = env rotation rad, y = max specular LOD, z = exposure scale, w = unused
};

DVE_LIVE_BIND(2, 0) StructuredBuffer<BubbleInstanceGpu> gBubbles : register(t1);
DVE_LIVE_IMAGE(3, 0) Texture2D<float4> gThinFilmLut : register(t2);
DVE_LIVE_IMAGE(3, 0) SamplerState gThinFilmSampler : register(s2);
DVE_LIVE_IMAGE(4, 0) TextureCube<float4> gSpecularPrefilter : register(t3);
DVE_LIVE_IMAGE(4, 0) SamplerState gSpecularSampler : register(s3);

struct BubbleVertexOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 localDir : TEXCOORD1;
    float3 normal   : TEXCOORD2;
    nointerpolation uint instanceId : TEXCOORD3;
};

float BubbleHash31(float3 p) {
    p = frac(p * float3(443.897F, 441.423F, 437.195F));
    p += dot(p, p.yzx + 19.19F);
    return frac((p.x + p.y) * p.z);
}

float BubbleNoise3(float3 p) {
    const float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0F - 2.0F * f);
    const float n000 = BubbleHash31(i + float3(0, 0, 0));
    const float n100 = BubbleHash31(i + float3(1, 0, 0));
    const float n010 = BubbleHash31(i + float3(0, 1, 0));
    const float n110 = BubbleHash31(i + float3(1, 1, 0));
    const float n001 = BubbleHash31(i + float3(0, 0, 1));
    const float n101 = BubbleHash31(i + float3(1, 0, 1));
    const float n011 = BubbleHash31(i + float3(0, 1, 1));
    const float n111 = BubbleHash31(i + float3(1, 1, 1));
    return lerp(
        lerp(lerp(n000, n100, f.x), lerp(n010, n110, f.x), f.y),
        lerp(lerp(n001, n101, f.x), lerp(n011, n111, f.x), f.y),
        f.z);
}

// Divergence-free surface curl flow on the soap membrane (Marangoni vortices + gravity drainage).
float3 SoapCurlFlow(float3 dir, float t) {
    const float eps = 0.08F;
    const float3 up = abs(dir.y) < 0.85F ? float3(0.0F, 1.0F, 0.0F) : float3(1.0F, 0.0F, 0.0F);
    const float3 t1 = normalize(cross(up, dir));
    const float3 t2 = cross(dir, t1);

    const float3 o1 = float3(0.0F, t * 0.18F, 1.3F);
    const float3 o2 = float3(t * 0.24F, -t * 0.22F, -2.1F);
    const float psi0 = BubbleNoise3(dir * 2.1F + o1) + 0.45F * BubbleNoise3(dir * 4.4F + o2);
    const float3 d1p = normalize(dir + t1 * eps);
    const float3 d2p = normalize(dir + t2 * eps);
    const float psi1 = BubbleNoise3(d1p * 2.1F + o1) + 0.45F * BubbleNoise3(d1p * 4.4F + o2);
    const float psi2 = BubbleNoise3(d2p * 2.1F + o1) + 0.45F * BubbleNoise3(d2p * 4.4F + o2);

    const float d1 = (psi1 - psi0) / eps;
    const float d2 = (psi2 - psi0) / eps;
    const float3 swirl = t1 * (-d2) + t2 * d1;

    const float3 grav = float3(0.0F, -1.0F, 0.0F);
    const float3 gravTan = grav - dir * dot(grav, dir);
    return swirl * 0.42F + gravTan * 0.55F;
}

float EvalAdvectedFilm(float3 dir, float t, float ph) {
    const float cycle = 2.4F;
    const float phase0 = frac(t / cycle);
    const float phase1 = frac(t / cycle + 0.5F);
    const float blend = abs(phase0 * 2.0F - 1.0F);

    const float3 v0 = SoapCurlFlow(dir, t * 0.65F + ph);
    const float3 p0 = normalize(dir - v0 * (phase0 * 0.62F));
    const float3 v1 = SoapCurlFlow(dir, t * 0.65F + ph + 1.9F);
    const float3 p1 = normalize(dir - v1 * (phase1 * 0.62F));

    const float3 twist0 = SoapCurlFlow(p0, t * 1.15F + ph + 4.3F);
    const float3 q0 = normalize(p0 - twist0 * (phase0 * 0.36F));
    const float3 twist1 = SoapCurlFlow(p1, t * 1.15F + ph + 6.1F);
    const float3 q1 = normalize(p1 - twist1 * (phase1 * 0.36F));

    const float f0 = BubbleNoise3(q0 * 2.8F + float3(ph, 0.0F, 0.0F)) * 0.55F
                   + BubbleNoise3(q0 * 6.4F + float3(0.0F, ph * 1.7F, 2.3F)) * 0.32F
                   + BubbleNoise3(q0 * 13.0F + float3(ph * 0.6F, -ph, 4.1F)) * 0.13F;
    const float f1 = BubbleNoise3(q1 * 2.8F + float3(ph + 3.1F, 0.0F, 0.0F)) * 0.55F
                   + BubbleNoise3(q1 * 6.4F + float3(0.0F, ph * 1.7F + 1.2F, 2.3F)) * 0.32F
                   + BubbleNoise3(q1 * 13.0F + float3(ph * 0.6F + 2.0F, -ph, 4.1F)) * 0.13F;
    return lerp(f0, f1, blend);
}

float4 main(BubbleVertexOut input) : SV_Target0 {
    const BubbleInstanceGpu b = gBubbles[input.instanceId];
    const bool isFlat = b.phaseStretchFlags.z > 0.5F;
    const bool isFront = b.phaseStretchFlags.w > 0.5F;
    const float simTime = gCameraPosTime.w;
    const float ph = b.phaseStretchFlags.x;
    const float pinchAge = b.attachPinchThickAge.y;

    float3 N = normalize(input.normal);
    const float3 toCam = gCameraPosTime.xyz - input.worldPos;
    const float3 V = toCam * rsqrt(max(dot(toCam, toCam), 1.0e-12F));
    if (dot(N, V) < 0.0F) N = -N;

    if (!isFlat && pinchAge >= 0.0F && pinchAge < 1.5F) {
        const float ripAmp = exp(-pinchAge * 2.4F) * 0.028F;
        const float rip = sin(input.localDir.x * 36.0F - pinchAge * 42.0F) * cos(input.localDir.y * 18.0F + ph);
        const float3 tang = normalize(cross(N, float3(0.0F, 1.0F, 0.05F)));
        N = normalize(N + tang * (rip * ripAmp));
    }

    const float cosTheta = clamp(dot(N, V), 0.001F, 1.0F);
    const float tFlow = simTime * 2.15F + ph * 2.7F;
    const float3 flowDir = isFlat ? normalize(float3(0.35F, input.localDir.y, input.localDir.z)) : normalize(input.localDir);
    const float swirl = EvalAdvectedFilm(flowDir, tFlow, ph);
    const float fineRipple = BubbleNoise3(flowDir * 8.5F + float3(tFlow * 0.42F, tFlow * 0.62F, -tFlow * 0.34F));

    const float heightNorm = saturate(flowDir.y * 0.5F + 0.5F);
    const float drainage = lerp(1.66F, 0.22F, pow(heightNorm, 0.70F));
    const float ageThin = lerp(1.10F, 0.50F, saturate(b.attachPinchThickAge.w));
    float thicknessNm = b.attachPinchThickAge.z * drainage * ageThin * (0.24F + 1.48F * swirl + 0.26F * (fineRipple - 0.5F));
    if (isFlat) {
        const float r = length(input.localDir.yz);
        thicknessNm = b.attachPinchThickAge.z * (0.58F + 0.72F * swirl + 0.28F * (1.0F - input.localDir.y)) *
                      (0.92F + 0.10F * sin(r * 4.0F - simTime * 2.2F));
    }

    // Exact 380-780 nm Abeles TMM lookup baked from dve::render::ThinFilmPreset::SoapFilm!
    const float3 filmRgb = SampleThinFilmLut(gThinFilmLut, gThinFilmSampler, cosTheta, thicknessNm, 0.0F, 1400.0F);
    const float filmLum = dot(filmRgb, float3(0.2126F, 0.7152F, 0.0722F));
    const float3 filmVivid = max(0.0F.xxx, lerp(filmLum.xxx, filmRgb, 2.55F));
    const float bandStrength = saturate(length(filmVivid) * 1.45F);

    const float fres = pow(1.0F - cosTheta, 3.3F);
    const float rimSharp = pow(1.0F - cosTheta, 7.6F);
    const float3 R = reflect(-V, N);

    // Sample DVE's live Vulkan HDR specular sky cubemap!
    const float3 envDir = RotateEnvironmentDirectionY(R, gEnvParams.x);
    const float3 envRaw = gSpecularPrefilter.SampleLevel(gSpecularSampler, envDir, 0.0F).rgb * max(gSunColorEnvGain.w, 0.0F);
    const float3 envSoft = envRaw / (1.0F + envRaw * 0.65F);

    // Crisp dual-lobe solar specular reflection driven by DVE's real sun!
    float3 sunGlint = 0.0F.xxx;
    float specPin = 0.0F;
    float specSoft = 0.0F;
    if (gSunDirIntensity.w > 0.0F) {
        const float3 sunDir = normalize(gSunDirIntensity.xyz);
        const float rDotS = saturate(dot(R, sunDir));
        specPin = pow(rDotS, 620.0F);
        specSoft = pow(rDotS, 54.0F);
        sunGlint = gSunColorEnvGain.rgb * gSunDirIntensity.w * (specPin * 12.0F + specSoft * 0.48F);
    }

    const float reflGain = isFront ? 1.0F : 0.52F;
    const float envLuma = saturate(dot(envSoft, 0.3333F.xxx));
    const float3 envDriven = envSoft * (filmVivid * 2.45F + float3(0.05F, 0.07F, 0.10F));
    const float3 rainbowRibbon = filmVivid * (0.85F + 1.25F * fres) * (0.45F + 0.65F * envLuma);
    float3 reflected = (envDriven + rainbowRibbon + sunGlint * (0.78F + 1.05F * filmVivid)) * reflGain;

    // Grazing rim highlight from sky cubemap
    reflected += envSoft * (rimSharp * 1.35F + fres * 0.22F) * reflGain;

    float alpha = saturate(0.025F + bandStrength * 0.30F + fres * 0.30F + rimSharp * 0.48F + specPin * 0.94F + specSoft * 0.18F) * reflGain;
    if (isFlat) {
        alpha = saturate(0.025F + bandStrength * 0.16F + fres * 0.12F);
        reflected *= 0.72F;
    }

    // Linear HDR output matching dve_player's RGBA16Float target & BlendMode::Alpha!
    return float4(reflected * gEnvParams.z, alpha);
}
