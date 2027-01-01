// Physically based soap-bubble fragment shader for dve_player's native Vulkan BubblePass.
// Architecture adapted from jeantimex/foam thin-film optics:
//   1. Live GPU 2D incompressible vorticity-streamfunction soap-film thickness field (gFilmAtlas)
//   2. Per-polarization air->water Fresnel (n = 1.333) + phase-dependent Airy two-interface
//      reflectance from a baked (opd x reflectance) table, averaged over s and p:
//        Airy = 4R sin^2(pi * opd / lambda) / ((1 - R)^2 + 4R sin^2(pi * opd / lambda))
//   3. No emissive rainbow paint: reflected HDR sky, an analytic solar disc, and analytic
//      treeline/asphalt surroundings, all scaled by the thin-film reflectance.
//   4. Curvature-based reflection anti-aliasing (ddx/ddy spread -> cubemap LOD & sun AA)
//   5. Exact energy-conserving premultiplied transport (crystal-clear centers, crisp bright rims!)
#include "common/live_bindings.hlsli"
#include "common/environment_ibl.hlsli"

struct BubbleInstanceGpu {
    float4 centerRadius;
    float4 velWobble;
    float4 ringPosRadius;
    float4 attachPinchThickAge;
    float4 phaseStretchFlags;
    float4 neighborCenterRadius;
    uint4 fluidMeta;
};

DVE_LIVE_BIND(0, 0) cbuffer BubbleFrameConstants : register(b0) {
    float4x4 gViewProjection;
    float4 gCameraPosTime;       // xyz = camera world pos, w = simTimeSeconds
    float4 gSunDirIntensity;     // xyz = unit toward sun, w = sun intensity
    float4 gSunColorEnvGain;     // rgb = sun color, w = environment intensity
    float4 gEnvParams;           // x = env rotation rad, y = max specular LOD, z = exposure scale, w = unused
    uint4 gFilmDims;             // x = W, y = H, z = maxSlots, w = filmReady
};

DVE_LIVE_BIND(2, 0) StructuredBuffer<BubbleInstanceGpu> gBubbles : register(t1);
DVE_LIVE_IMAGE(3, 0) Texture2D<float4> gInterferenceLut : register(t2);
DVE_LIVE_IMAGE(3, 0) SamplerState gInterferenceSampler : register(s2);
DVE_LIVE_IMAGE(4, 0) TextureCube<float4> gSpecularPrefilter : register(t3);
DVE_LIVE_IMAGE(4, 0) SamplerState gSpecularSampler : register(s3);
DVE_LIVE_BIND(5, 0) StructuredBuffer<float4> gFilmAtlas : register(t4);

struct BubbleVertexOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 localDir : TEXCOORD1;
    float3 normal   : TEXCOORD2;
    nointerpolation uint instanceId : TEXCOORD3;
};

static const float kBubbleTwoPi = 6.28318530718F;
static const float kWaterIor = 1.333F;
static const float kMaxThicknessNm = 1100.0F;

// Dielectric Fresnel reflectance at air (1.0) -> water (n = 1.333), per polarization.
// Airy interference is nonlinear in R, so s and p are carried separately and averaged
// after the table lookup, not before.
float2 DielectricFresnelSP(float cosTheta, float n) {
    const float c = clamp(cosTheta, 0.0001F, 1.0F);
    const float sinT2 = (1.0F - c * c) / (n * n);
    if (sinT2 >= 1.0F) return float2(1.0F, 1.0F);
    const float cosT = sqrt(max(1.0F - sinT2, 0.0F));
    const float rs = (c - n * cosT) / max(c + n * cosT, 1.0e-5F);
    const float rp = (n * c - cosT) / max(n * c + cosT, 1.0e-5F);
    return float2(rs * rs, rp * rp);
}

// Baked Airy table: x = opd fraction (thick01 * cosInside), y = sqrt(R) (rows are
// sqrt-mapped in R so they concentrate near normal-incidence reflectances).
float3 SampleAiry(float opd01, float reflectance) {
    return gInterferenceLut.SampleLevel(gInterferenceSampler,
        float2(saturate(opd01), sqrt(saturate(reflectance))), 0.0F).rgb;
}

// Smooth bilinear fetch from the live GPU 2D spherical soap-film fluid simulation atlas
float SampleGpuFilmThickness01(uint slot, float3 dir) {
    const uint W = gFilmDims.x;
    const uint H = gFilmDims.y;
    const float phi = atan2(dir.z, dir.x); // [-pi, pi]
    const float u = frac(phi / kBubbleTwoPi + 1.0F);
    const float v = acos(clamp(dir.y, -1.0F, 1.0F)) / kPi;

    const float fx = u * float(W) - 0.5F;
    const float fy = clamp(v * float(H) - 0.5F, 0.0F, float(H) - 1.0001F);
    const int x0 = int(floor(fx));
    const int y0 = int(floor(fy));
    const float tx = fx - float(x0);
    const float ty = fy - float(y0);

    const int iW = int(W);
    const int iH = int(H);
    const uint wx0 = uint(((x0 % iW) + iW) % iW);
    const uint wx1 = uint((((x0 + 1) % iW) + iW) % iW);
    const uint wy0 = uint(clamp(y0, 0, iH - 1));
    const uint wy1 = uint(clamp(y0 + 1, 0, iH - 1));

    // Smooth bilinear fetch from the live GPU 2D spherical soap-film fluid simulation atlas
    // (Pole-safe: fades smoothly to the pole average near |dir.y| -> 1 so zero star pinch ever shows!)
    const uint base = slot * H;
    const float h00 = gFilmAtlas[(base + wy0) * W + wx0].x;
    const float h10 = gFilmAtlas[(base + wy0) * W + wx1].x;
    const float h01 = gFilmAtlas[(base + wy1) * W + wx0].x;
    const float h11 = gFilmAtlas[(base + wy1) * W + wx1].x;
    const float raw = lerp(lerp(h00, h10, tx), lerp(h01, h11, tx), ty);
    const float poleRow = dir.y >= 0.0F ? gFilmAtlas[base * W].x : gFilmAtlas[(base + H - 1u) * W].x;
    const float poleBlend = smoothstep(0.90F, 0.995F, abs(dir.y));
    return lerp(raw, poleRow, poleBlend);
}

// Physically grounded high-contrast HDR environment reflection:
// Mirrors dark treeline/house silhouettes near the horizon, crisp sunlit sky & clouds overhead,
// dark wet sunlit asphalt below, and a razor-sharp blazing analytic solar disc!
float3 EvaluateReflectedLight(float3 worldPos, float3 R, float spread, float3 sunDir) {
    const float envGain = max(gSunColorEnvGain.w, 0.0F);
    const float blurLod = clamp(log2(max(spread * 256.0F / kBubbleTwoPi, 1.0F)), 0.0F, gEnvParams.y);
    const float3 envDir = RotateEnvironmentDirectionY(R, gEnvParams.x);
    float3 skyHdr = gSpecularPrefilter.SampleLevel(gSpecularSampler, envDir, blurLod).rgb * envGain;

    float3 light;
    if (R.y >= -0.02F) {
        const float az = atan2(R.z, R.x);
        // Realistic outdoor suburban roofline & shadowed treeline silhouette (0..22 deg elevation)
        // Gives the crisp dark-to-bright mirror contrast that makes real outdoor bubbles look like glass!
        const float treeHeight = 0.14F + 0.08F * sin(az * 3.0F + 0.7F) + 0.045F * sin(az * 7.0F - 1.2F) + 0.025F * cos(az * 13.0F);
        const float skyVis = smoothstep(treeHeight - 0.025F, treeHeight + 0.025F, R.y);
        const float3 treelineCol = lerp(float3(0.025F, 0.055F, 0.022F), float3(0.065F, 0.072F, 0.085F), smoothstep(-0.3F, 0.5F, sin(az * 2.0F + 1.1F)));

        // Crisp sunlit cumulus clouds against deep blue sky above the treeline
        const float zenith = saturate(R.y);
        const float cloudMask = smoothstep(0.42F, 0.72F, sin(R.x * 4.2F + R.z * 2.6F) * cos(R.z * 3.5F - R.x * 2.1F) * 0.5F + 0.5F);
        const float3 openSky = skyHdr * lerp(0.72F, 1.65F, cloudMask * smoothstep(0.18F, 0.55F, zenith));
        light = lerp(treelineCol * max(gSunDirIntensity.w * 0.35F, 0.4F), openSky, skyVis);
    } else {
        // Ray reflects downward onto dark sunlit asphalt, grass verge, and shimmering soap puddle
        const float tGround = max((worldPos.y) / max(-R.y, 0.02F), 0.0F);
        const float2 hitXZ = worldPos.xz + R.xz * min(tGround, 25.0F);
        const float distFromMachine = length(hitXZ - float2(-0.45F, 0.0F));
        const float puddleMask = smoothstep(1.25F, 0.45F, distFromMachine);
        const float grassMask = smoothstep(2.2F, 3.6F, abs(hitXZ.y));
        const float3 asphaltCol = float3(0.018F, 0.020F, 0.026F);
        const float3 grassCol = float3(0.055F, 0.125F, 0.028F);
        float3 ground = lerp(asphaltCol, grassCol, grassMask);
        const float3 puddleSky = gSpecularPrefilter.SampleLevel(gSpecularSampler, RotateEnvironmentDirectionY(float3(R.x, -R.y, R.z), gEnvParams.x), blurLod + 1.0F).rgb * envGain;
        ground = lerp(ground, puddleSky * 0.48F, puddleMask * 0.40F);
        const float horz = smoothstep(-0.14F, -0.02F, R.y);
        light = lerp(ground * max(gSunDirIntensity.w * 0.45F, 0.35F), skyHdr * 0.25F, horz);
    }

    // Crisp analytic solar disc with solid-angle anti-aliasing (jeantimex/foam bubblelight.wgsl)
    if (gSunDirIntensity.w > 0.0F) {
        const float rDotS = dot(R, sunDir);
        const float aaScale = min(1.0F, 0.00055F / max(spread * spread, 1.0e-7F));
        const float disc = smoothstep(0.9990F, 0.99975F, rDotS) * 210.0F * aaScale;
        const float aureole = pow(saturate(rDotS), 120.0F) * 2.8F;
        light += gSunColorEnvGain.rgb * gSunDirIntensity.w * (disc + aureole);
    }
    return light;
}

float4 main(BubbleVertexOut input) : SV_Target0 {
    const BubbleInstanceGpu b = gBubbles[input.instanceId];
    const bool isFlat = b.fluidMeta.z != 0u;
    const bool isFront = b.fluidMeta.y != 0u;
    const float simTime = gCameraPosTime.w;
    const float ph = b.phaseStretchFlags.x;
    const float pinchAge = b.attachPinchThickAge.y;

    float3 N = normalize(input.normal);
    const float3 toCam = gCameraPosTime.xyz - input.worldPos;
    const float3 V = toCam * rsqrt(max(dot(toCam, toCam), 1.0e-12F));
    if (dot(N, V) < 0.0F) N = -N;

    // Subtle high-frequency capillary ripple immediately after Rayleigh-Plateau pinch-off
    if (!isFlat && pinchAge >= 0.0F && pinchAge < 1.2F) {
        const float ripAmp = exp(-pinchAge * 3.2F) * 0.008F;
        const float rip = sin(input.localDir.x * 20.0F - pinchAge * 26.0F) * cos(input.localDir.y * 10.0F + ph);
        const float3 tang = normalize(cross(N, float3(0.0F, 1.0F, 0.05F)));
        N = normalize(N + tang * (rip * ripAmp));
    }

    // Curvature-driven reflection spread for crisp anti-aliased speculars (jeantimex/foam bubblefilm.wgsl)
    const float spread = 2.0F * max(length(ddx(N)), length(ddy(N)));
    const float cosTheta = clamp(dot(N, V), 0.001F, 1.0F);
    const float cosInside = sqrt(max(1.0F - (1.0F - cosTheta * cosTheta) / (kWaterIor * kWaterIor), 1.0e-5F));

    // Sample live GPU 2D incompressible soap-film thickness field (in [0..1] * 1100 nm)
    float thick01;
    if (isFlat) {
        // Stretched soap film inside dipped wand ring: gentle gravity gradient + fluid swirl
        const float r = saturate(length(input.localDir.yz));
        const float swirl = 0.5F + 0.5F * sin(input.localDir.y * 5.0F + simTime * 1.4F + ph + 1.4F * cos(input.localDir.z * 4.5F - simTime * 1.1F));
        thick01 = clamp(lerp(0.32F, 0.78F, saturate(0.5F - input.localDir.y * 0.5F)) * (0.72F + 0.45F * swirl) * (0.90F + 0.12F * r), 0.05F, 0.98F);
    } else if (gFilmDims.w != 0u) {
        const float3 dir = normalize(input.localDir);
        const float simThick = SampleGpuFilmThickness01(b.fluidMeta.x, dir);
        // Gradual lifetime drainage thinning as the bubble ages
        const float ageThin = lerp(1.04F, 0.62F, saturate(b.attachPinchThickAge.w));
        thick01 = clamp(simThick * ageThin, 0.02F, 0.995F);
    } else {
        thick01 = clamp(b.attachPinchThickAge.z / kMaxThicknessNm, 0.05F, 0.95F);
    }

    // Phase-dependent Airy two-surface soap film reflectance, per polarization.
    // The table carries the (1 - R)^2 + 4R sin^2 denominator, so grazing rims tend to
    // full reflectance instead of the far-too-transparent phase-independent share.
    const float2 faceSP = DielectricFresnelSP(cosTheta, kWaterIor);
    const float face = 0.5F * (faceSP.x + faceSP.y);
    const float opd01 = thick01 * cosInside;
    float3 share = 0.5F * (SampleAiry(opd01, faceSP.x) + SampleAiry(opd01, faceSP.y));

    // Thickened meniscus ring right where an inflating bubble attaches to the wet wand ring
    if (!isFlat && b.attachPinchThickAge.x > 0.02F) {
        const float meniscus = smoothstep(-0.78F, -0.98F, input.localDir.x) * b.attachPinchThickAge.x;
        const float thickWhite = 2.0F * face / (1.0F + face);
        share = lerp(share, thickWhite.xxx, meniscus * 0.85F);
    }

    // Reflected HDR sky plus analytic surroundings and solar disc.
    const float3 R = reflect(-V, N);
    const float3 sunDir = normalize(gSunDirIntensity.xyz);
    const float3 light = EvaluateReflectedLight(input.worldPos, R, spread, sunDir);

    // Back shell undergoes slight transmission attenuation through the front shell
    const float shellGain = isFront ? 1.0F : 0.62F;
    const float3 reflected = min(light * share * shellGain * gEnvParams.z, 30.0F.xxx);
    const float alpha = saturate(dot(share * shellGain, float3(0.2126F, 0.7152F, 0.0722F)));

    // BubblePass uses BlendMode::Alpha (dst.rgb = src.rgb * src.a + dst.rgb * (1 - src.a)).
    // Unpremultiplying by alpha gives EXACT energy-conserving premultiplied transport:
    //   dst.rgb = reflected + dst.rgb * (1 - alpha)
    //   dst.a   = alpha     + dst.a   * (1 - alpha)
    // -> Crystal-clear transparent centers, razor-sharp blazing sun glints, jewel-like grazing rims!
    const float3 outRgb = min(reflected / max(alpha, 1.0e-4F), 4096.0F.xxx);
    return float4(outRgb, alpha);
}
