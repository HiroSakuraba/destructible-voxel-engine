// Deformable thin-shell soap bubble vertex shader for dve_player's native Vulkan BubblePass.
// Evaluates spherical-harmonic surface-tension oscillations, Rayleigh-Plateau catenoid necking
// anchored to the wand ring during inflation, capillary recoil waves after pinch-off, and
// Plateau double-bubble shared contact flattening when bubbles kiss.
#include "common/live_bindings.hlsli"

struct BubbleInstanceGpu {
    float4 centerRadius;         // xyz = center, w = radius
    float4 velWobble;            // xyz = unit velocity, w = wobble amplitude
    float4 ringPosRadius;        // xyz = wand ring world pos, w = wand ring radius
    float4 attachPinchThickAge;  // x = attach [0..1], y = pinchAge (<0 attached), z = baseThicknessNm, w = age01
    float4 phaseStretchFlags;    // x = phase, y = stretch, z = flatDisc (>0.5), w = isFront (>0.5)
    float4 neighborCenterRadius; // xyz = touching neighbor center, w = neighbor radius (<=0 none)
    uint4 fluidMeta;             // x = fluidSlot, y = isFront, z = isFlat, w = 0
};

DVE_LIVE_BIND(0, 0) cbuffer BubbleFrameConstants : register(b0) {
    float4x4 gViewProjection;
    float4 gCameraPosTime;       // xyz = camera world pos, w = simTimeSeconds
    float4 gSunDirIntensity;     // xyz = unit toward sun, w = sun intensity
    float4 gSunColorEnvGain;     // rgb = sun color, w = environment intensity
    float4 gEnvParams;           // x = env rotation rad, y = max specular LOD, z = exposure scale, w = unused
    uint4 gFilmDims;             // x = W, y = H, z = maxSlots, w = filmReady
};

DVE_LIVE_BIND(1, 0) StructuredBuffer<float4> gUnitVertices : register(t0);
DVE_LIVE_BIND(2, 0) StructuredBuffer<BubbleInstanceGpu> gBubbles : register(t1);

struct BubbleVertexOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 localDir : TEXCOORD1;
    float3 normal   : TEXCOORD2;
    nointerpolation uint instanceId : TEXCOORD3;
};

float3 DisplaceBubble(float3 d, BubbleInstanceGpu b, float simTime) {
    if (b.phaseStretchFlags.z > 0.5F) {
        const float r = length(d.yz);
        const float bulge = (1.0F - r * r) * (0.012F + 0.006F * sin(simTime * 6.5F + b.phaseStretchFlags.x));
        return b.centerRadius.xyz + float3(bulge, d.y * b.centerRadius.w, d.z * b.centerRadius.w);
    }

    const float x = d.x, y = d.y, z = d.z;
    const float ph = b.phaseStretchFlags.x;
    const float wob = b.velWobble.w;

    const float m20 = (3.0F * y * y - 1.0F) * 0.5F;
    const float m22 = (x * x - z * z);
    const float m31 = y * (5.0F * y * y - 3.0F) * 0.4F;
    const float m32 = x * z * y;
    const float m40 = (35.0F * x * x * x * x - 30.0F * x * x + 3.0F) * 0.125F;

    float disp = 0.0F;
    disp += wob * 0.062F * sin(simTime * 5.6F + ph) * m20;
    disp += wob * 0.048F * cos(simTime * 4.4F + ph * 1.7F) * m22;
    disp += wob * 0.024F * sin(simTime * 7.4F + ph * 2.3F) * m31;
    disp += wob * 0.018F * cos(simTime * 6.2F + ph * 0.9F) * m32;

    // Smooth surface-tension Rayleigh-Plateau pinch-off recoil (quadrupole + gentle traveling wave)
    const float pinchAge = b.attachPinchThickAge.y;
    if (pinchAge >= 0.0F && pinchAge < 1.8F) {
        const float waveFront = -1.0F + pinchAge * 3.2F;
        const float env = exp(-pinchAge * 2.6F) * exp(-pow((x - waveFront) * 1.8F, 2.0F));
        const float ringRip = sin((x - waveFront) * 7.5F) * env * 0.016F;
        const float quadRecoil = exp(-pinchAge * 2.8F) * cos(pinchAge * 13.0F) * (1.5F * x * x - 0.5F) * 0.085F;
        const float octRecoil = exp(-pinchAge * 3.8F) * cos(pinchAge * 19.0F) * m40 * 0.022F;
        disp += ringRip + quadRecoil + octRecoil;
    }

    const float align = dot(d, b.velWobble.xyz);
    const float aero = (align * align - 0.33F) * (-0.045F * wob) + b.phaseStretchFlags.y * (align * align - 0.33F);
    float3 p = b.centerRadius.xyz + d * (b.centerRadius.w * (1.0F + disp + aero));

    // Rayleigh-Plateau catenoid necking anchored smoothly to the wand ring during inflation
    const float attach = b.attachPinchThickAge.x;
    if (attach > 0.001F) {
        const float ringRim = smoothstep(-0.22F, -0.98F, d.x);
        const float2 radialYZ = d.yz;
        const float rLen = length(radialYZ);
        const float2 unitYZ = rLen > 1.0e-4F ? (radialYZ / rLen) : float2(1.0F, 0.0F);
        const float3 anchor = b.ringPosRadius.xyz + float3(0.0F, unitYZ.x * b.ringPosRadius.w, unitYZ.y * b.ringPosRadius.w);

        const float neckBand = exp(-pow((d.x + 0.56F) / 0.24F, 2.0F));
        const float neckPinch = saturate(1.0F - attach);
        const float waistScale = lerp(1.0F, 0.26F + 0.44F * (1.0F - neckPinch), neckBand * attach);

        const float3 pinched = float3(
            p.x,
            b.centerRadius.y + (p.y - b.centerRadius.y) * waistScale,
            b.centerRadius.z + (p.z - b.centerRadius.z) * waistScale);
        p = lerp(pinched, anchor, pow(ringRim, 1.35F) * attach);
        p.x = max(p.x, b.ringPosRadius.x - 0.004F * (1.0F - attach));
    }

    // Plateau double-bubble shared contact wall flattening (Young-Laplace curved septum)
    const float nr = b.neighborCenterRadius.w;
    if (nr > 0.001F) {
        const float3 delta = b.neighborCenterRadius.xyz - b.centerRadius.xyz;
        const float dist = length(delta);
        const float rA = b.centerRadius.w;
        if (dist > 1.0e-4F && dist < rA + nr) {
            const float3 axis = delta / dist;
            // Radical plane distance from bubble A center
            const float planeD = (dist * dist + rA * rA - nr * nr) / (2.0F * dist);
            const float proj = dot(p - b.centerRadius.xyz, axis);
            // Smaller bubble has higher Laplace pressure -> septum bulges gently into larger bubble
            const float bulge = (rA - nr) * 0.14F * saturate(1.0F - pow(length((p - b.centerRadius.xyz) - axis * proj) / max(rA, 1.0e-3F), 2.0F));
            const float targetProj = planeD + bulge;
            if (proj > targetProj) {
                const float blend = smoothstep(targetProj, targetProj + rA * 0.08F, proj);
                p -= axis * ((proj - targetProj) * blend);
            }
        }
    }
    return p;
}

BubbleVertexOut main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID) {
    const BubbleInstanceGpu b = gBubbles[instanceId];
    const float simTime = gCameraPosTime.w;
    const float3 rawPos = gUnitVertices[vertexId].xyz;
    const bool isFlat = b.phaseStretchFlags.z > 0.5F;
    const float3 d = isFlat ? rawPos : normalize(rawPos);
    const float3 p0 = DisplaceBubble(d, b, simTime);

    float3 n;
    float3 localDir;
    if (isFlat) {
        n = normalize(float3(1.0F, d.y * 0.10F, d.z * 0.10F));
        localDir = float3(0.0F, d.y, d.z);
    } else {
        const float3 up = abs(d.y) < 0.9F ? float3(0.0F, 1.0F, 0.0F) : float3(1.0F, 0.0F, 0.0F);
        const float3 t1 = normalize(cross(up, d));
        const float3 t2 = cross(d, t1);
        const float eps = 0.010F;
        const float3 p1 = DisplaceBubble(normalize(d + t1 * eps), b, simTime);
        const float3 p2 = DisplaceBubble(normalize(d + t2 * eps), b, simTime);
        n = normalize(cross(p1 - p0, p2 - p0));
        if (dot(n, d) < 0.0F) n = -n;
        localDir = d;
    }

    BubbleVertexOut o;
    o.position = mul(gViewProjection, float4(p0, 1.0F));
    o.worldPos = p0;
    o.localDir = localDir;
    o.normal = n;
    o.instanceId = instanceId;
    return o;
}
