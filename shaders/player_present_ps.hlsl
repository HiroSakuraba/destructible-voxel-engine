// Player present pass: linear HDR scene colour -> exposure/tint -> tonemap -> sRGB, written to
// a UNORM swapchain (or offscreen readback) image. Same curves and order as tonemap.hlsl, which
// does this for the compute path; the operator ids are TonemapOperator in render_environment.hpp.
#include "common/live_bindings.hlsli"
#include "common/tonemap_curves.hlsli"

DVE_LIVE_IMAGE(0,0) Texture2D<float4> gSceneColor : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gSceneSampler : register(s0);
DVE_LIVE_IMAGE(2,0) Texture2D<float> gSceneDepth : register(t2);
DVE_LIVE_IMAGE(2,0) SamplerState gDepthSampler : register(s2);
DVE_LIVE_IMAGE(3,0) Texture2D<float4> gSkyBackground : register(t3);
DVE_LIVE_IMAGE(3,0) SamplerState gSkyBackgroundSampler : register(s3);
DVE_LIVE_IMAGE(4,0) Texture2D<float4> gAerialTransmittance : register(t4);
DVE_LIVE_IMAGE(4,0) SamplerState gAerialTransmittanceSampler : register(s4);
DVE_LIVE_IMAGE(5,0) Texture2D<float4> gAerialInscatter : register(t5);
DVE_LIVE_IMAGE(5,0) SamplerState gAerialInscatterSampler : register(s5);
DVE_LIVE_IMAGE(6,0) Texture2D<float4> gRtpVolume : register(t6);
DVE_LIVE_IMAGE(6,0) SamplerState gRtpVolumeSampler : register(s6);
DVE_LIVE_IMAGE(7,0) Texture2D<float4> gFog : register(t7);
DVE_LIVE_IMAGE(7,0) SamplerState gFogSampler : register(s7);
DVE_LIVE_IMAGE(8,0) Texture2D<float4> gCloudSky : register(t8);
DVE_LIVE_IMAGE(8,0) SamplerState gCloudSkySampler : register(s8);
DVE_LIVE_IMAGE(9,0) Texture2D<float> gRainStill : register(t9);
DVE_LIVE_IMAGE(9,0) SamplerState gRainStillSampler : register(s9);
DVE_LIVE_IMAGE(10,0) Texture2D<float> gRainMoving : register(t10);
DVE_LIVE_IMAGE(10,0) SamplerState gRainMovingSampler : register(s10);
DVE_LIVE_IMAGE(11,0) Texture3D<float4> gCloudField : register(t11);
DVE_LIVE_IMAGE(11,0) SamplerState gCloudFieldSampler : register(s11);
DVE_LIVE_IMAGE(12,0) Texture3D<float4> gCloudNoise : register(t12);
DVE_LIVE_IMAGE(12,0) SamplerState gCloudNoiseSampler : register(s12);
DVE_LIVE_IMAGE(13,0) Texture3D<float4> gCloudSun : register(t13);
DVE_LIVE_IMAGE(13,0) SamplerState gCloudSunSampler : register(s13);
DVE_LIVE_IMAGE(14,0) Texture2D<float4> gLightning : register(t14); // player_lightning_ps.hlsl
DVE_LIVE_IMAGE(14,0) SamplerState gLightningSampler : register(s14);
DVE_LIVE_IMAGE(15,0) Texture2D<float4> gBubbles : register(t15);   // player_bubble_ps.hlsl
DVE_LIVE_IMAGE(15,0) SamplerState gBubblesSampler : register(s15);
DVE_LIVE_BIND(1,0) cbuffer PlayerPresentConstants : register(b0) {
    float4 gTintExposure;   // rgb global tint, w linear exposure multiplier
    uint4 gPresentOptions;  // x tonemap operator (255: none, write the light itself), y background: 0 none, 1 flat sky, 2 sky gradient, 3 physical sky,
                            // z 1: composite the RealTimeParticle volume, 2: lay gRtpVolume over the finished picture instead,
                            // w 1: composite the fog
    float4 gSkyColor;       // xyz scene sky radiance, w use the sky drawn beforehand; in the pass that draws it: how much of it is laid over the sky before
    float4x4 gInverseViewProjection; // to metres from the camera, not from the origin of the world: high up, their difference would be all rounding
    float4 gCameraPosition;  // xyz metres, w WeatherPreset id
    float4 gSunDirection;   // xyz toward the sun, w cos of the sun disc's angular radius
    float4 gSunDisc;        // rgb radiance added inside the disc
    float4 gAerial;         // x 1: aerial perspective on, y table distance range m, z distance scale, w sun-azimuth cos
    float4 gAerialSun;      // rgb sun colour x intensity x pi, w sun-azimuth sin
    float4 gWaterLoss;      // rgb share of light lost per metre under water, w 1: on
    float4 gWaterGlow;      // rgb radiance of deep water
    float4 gWeather;        // seconds, wind m/s, coverage (0 disables weather), darkness
    float4 gRain;           // cloud base m, rain intensity, mist, haze
    float4 gNight;          // xyz towards the moon (0: none), w brightness of the stars
    float4 gVision;         // x 0 an ordinary eye, 1 black and white, 2 green phosphor, 3 white phosphor, 4 heat white-hot, 5 black-hot, 6 ironbow, 7 rainbow;
                            // y gain or lowest Celsius, z grain or highest Celsius, w changes every frame; for heat gCameraPosition.w is the sky's Celsius
    float4 gClouds;         // x steps through ray-marched clouds, 0: as many as each sky was drawn for; the dials of the weather: y cover, 0 as drawn, -1 none .. 1 more,
                            // z density, w brightness of the clouds
    float4 gCloudPlace;     // x metres the wind has carried the clouds, y height against what was drawn, z more haze, w what brings a physical sky back to its own brightness (0: 1)
    float4 gHigh;           // clouds above the clouds (common/sky_high.hlsli)
    float4 gRainPlace, gRainFall, gRainGrid; // common/rain_shelter.hlsli; the last: xy maps across and down the atlas; zw common/sky_shapes.hlsli
    float4 gReuse;          // for the pass that draws the sky beforehand: x 1 take what an earlier picture has, 2 only copy it; y which quarter is new, z pixels to a pixel of its own, w metres of wind since.
                            // For the picture itself: x 1 there is lightning in gLightning, w how far around it the sky lights up, 1 - cosine
    float4x4 gPreviousViewProjection;
    float4 gGrow;           // x seconds in which clouds have changed their shape, y how much they do, w which storm of `anvil` flashes
    float4 gStorms;         // where the two storms of `anvil` stand: x and z of each, kilometres (cloud_storms in src/player/cloud_shapes.hpp)
    float4 gAbove;          // metres above the ground at which the clouds above the clouds stand: x ice, y cloudlets; z how bright a storm of `anvil` flashes
    float4 gStrike;         // xyz towards the brightest flash, w how bright the sky around it is
};
#include "common/other_eyes.hlsli"

#include "common/player_weather.hlsli"

// Aerial perspective: the air between the camera and a drawn pixel. Tables built on the CPU from
// the atmosphere model (AtmosphereModel::segment): transmittance and in-scattered light by view
// direction (in the sun's frame: height, azimuth from the sun) and distance. Layout: 9 azimuth
// slices of 16 heights across, distance (sqrt-spaced, 24 steps) down; node-centred.
float3 AerialLookup(Texture2D<float4> table, SamplerState tableSampler, float3 direction, float distanceMeters) {
    const float pi = 3.14159265358979F;
    const float3 d = float3(direction.x * gAerial.w + direction.z * gAerialSun.w, direction.y,
                            -direction.x * gAerialSun.w + direction.z * gAerial.w);
    const float zenith = saturate(0.5F + 0.5F * d.y);
    const float azimuth = atan2(abs(d.z), d.x) / pi * 8.0F;
    const float slice0 = floor(min(azimuth, 7.999F));
    const float blend = azimuth - slice0;
    const float v = (sqrt(saturate(distanceMeters * gAerial.z / gAerial.y)) * 23.0F + 0.5F) / 24.0F;
    const float u0 = (slice0 * 16.0F + zenith * 15.0F + 0.5F) / 144.0F;
    const float u1 = ((slice0 + 1.0F) * 16.0F + zenith * 15.0F + 0.5F) / 144.0F;
    return lerp(table.SampleLevel(tableSampler, float2(u0, v), 0.0F).rgb,
                table.SampleLevel(tableSampler, float2(u1, v), 0.0F).rgb, blend);
}

float3 ApplyAerialPerspective(float3 radiance, float2 uv, float depth) {
    const float4 world4 = mul(gInverseViewProjection, float4(uv.x * 2.0F - 1.0F, uv.y * 2.0F - 1.0F, depth, 1.0F));
    const float3 offset = world4.xyz / world4.w;
    const float distanceMeters = length(offset);
    if (distanceMeters < 1.0e-3F) return radiance;
    const float3 direction = offset / distanceMeters;
    const float3 transmittance = AerialLookup(gAerialTransmittance, gAerialTransmittanceSampler, direction, distanceMeters);
    const float3 inscattered = AerialLookup(gAerialInscatter, gAerialInscatterSampler, direction, distanceMeters);
    return radiance * transmittance + inscattered * gAerialSun.rgb;
}

// Where nothing was drawn (depth still at the clear value) the background is the CPU player's
// (CpuPlayerRenderer::clear_background): skyColor, or its screen-space zenith gradient.
float3 PhysicalBackground(float2 uv) {
    const float4 world = mul(gInverseViewProjection, float4(uv.x * 2.0F - 1.0F, uv.y * 2.0F - 1.0F, 1.0F, 1.0F));
    const float3 direction = normalize(world.xyz / world.w);
    const float pi = 3.14159265358979F;
    const float2 skyUv = float2(atan2(direction.z, direction.x) * (0.5F / pi) + 0.5F,
                                acos(clamp(direction.y, -1.0F, 1.0F)) / pi);
    float3 sky = gSkyBackground.SampleLevel(gSkyBackgroundSampler, skyUv, 0.0F).rgb;
    if (gCloudPlace.w > 0.0F) sky *= gCloudPlace.w; // its picture holds the light that the clouds let through
    if (dot(direction, gSunDirection.xyz) >= gSunDirection.w) sky += gSunDisc.rgb;
    return sky;
}

// Stars and the moon over a night sky
float3 Stars(float3 d, float cells, float salt) {
    const float3 a = abs(d); const float face = salt + (a.x > a.y && a.x > a.z ? (d.x > 0.0F ? 0.0F : 1.0F) : a.y > a.z ? (d.y > 0.0F ? 2.0F : 3.0F) : (d.z > 0.0F ? 4.0F : 5.0F));
    const float2 q = (a.x > a.y && a.x > a.z ? d.yz / a.x : a.y > a.z ? d.xz / a.y : d.xy / a.z) * cells, cell = floor(q); const float pixel = max(length(ddx(d)), length(ddy(d))) * cells;
    const float3 h = frac(sin(float3(dot(cell, float2(127.1F, 311.7F)) + face * 17.3F, dot(cell, float2(269.5F, 183.3F)) + face * 31.7F, dot(cell, float2(419.2F, 371.9F)) + face * 7.9F)) * 43758.5453F);
    const float size = clamp(0.62F * pixel, 0.004F, 0.10F), r = length(q - cell - 0.12F - 0.76F * h.xy), bright = h.z > 0.30F ? pow((h.z - 0.30F) / 0.70F, 14.0F) * 4.0F + 0.05F : 0.0F; // a few bright ones, many faint
    return bright * exp(-r * r / (size * size)) * lerp(float3(1.0F, 0.82F, 0.62F), float3(0.72F, 0.84F, 1.0F), frac(h.z * 37.0F));
}
float3 NightLights(float2 uv) {
    const float4 w = mul(gInverseViewProjection, float4(uv.x * 2.0F - 1.0F, uv.y * 2.0F - 1.0F, 1.0F, 1.0F)); const float3 d = normalize(w.xyz / w.w); if (d.y < -0.02F) return 0.0F.xxx;
    const float3 turned = float3(0.36F * d.x + 0.48F * d.y - 0.80F * d.z, -0.80F * d.x + 0.60F * d.y, 0.48F * d.x + 0.64F * d.y + 0.60F * d.z); // the grids do not line up with each other
    float3 light = gNight.w * (Stars(d, 31.0F, 0.0F) + 0.6F * Stars(turned, 53.0F, 9.0F)) * saturate(d.y * 5.0F + 0.1F);
    if (any(gNight.xyz != 0.0F)) { const float c = dot(d, gNight.xyz); light += float3(1.0F, 0.96F, 0.88F) * (1.6F * smoothstep(0.999985F, 0.999991F, c)) + float3(0.6F, 0.75F, 1.0F) * 0.035F * pow(saturate(c), 900.0F); }
    return light;
}
float3 Background(float2 uv) {
    if (gPresentOptions.y == 3u) return PhysicalBackground(uv);
    if (gPresentOptions.y == 2u) {
        const float zenith = 1.6F - 0.9F * uv.y;
        return float3(gSkyColor.r * zenith, gSkyColor.g * zenith, gSkyColor.b * (zenith + 0.15F)) + (gNight.w > 0.0F ? NightLights(uv) : 0.0F.xxx);
    }
    return gSkyColor.rgb + (gNight.w > 0.0F ? NightLights(uv) : 0.0F.xxx);
}

#ifdef DVE_CLOUD_PASS
// Alpha 0 marks what was not drawn because something stands before it.
bool SkyShows(float2 pixel) {
    if (gReuse.z < 1.5) return gSceneDepth.Load(int3(pixel, 0)) >= 1.0;
    uint width, height; gSceneDepth.GetDimensions(width, height);
    const int2 first = int2(pixel) * 2 - 1; float most = 0.0; // its own four pixels and those round them, which blend with it
    [unroll] for (int y = 0; y < 4; ++y) [unroll] for (int x = 0; x < 4; ++x) most = max(most, gSceneDepth.Load(int3(clamp(first + int2(x, y), 0, int2(width, height) - 1), 0)));
    return most >= 1.0;
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    [branch] if (gReuse.x > 1.5) return gCloudSky.Load(int3(position.xy, 0));
    [branch] if (!SkyShows(floor(position.xy))) return 0.0;
    float4 world = mul(gInverseViewProjection, float4(uv*2.0-1.0,0.99999,1.0));
    float3 ray = normalize(world.xyz / world.w);
    [branch] if (gReuse.x > 0.5) {
        // One tile of four is new in each frame, each at every fourth. The others are looked up where this piece of cloud was in the picture before.
        const uint2 tile = uint2(position.xy) / 32u;
        if ((tile.x & 1u) + 2u * ((tile.x ^ tile.y) & 1u) != uint(gReuse.y)) {
            const float rise = gRain.x - gCameraPosition.y, far = ShapeSky(uint(gCameraPosition.w)) ? 9000.0 : clamp(rise / max(ray.y, 0.03), 500.0, 40000.0);
            const float4 before = mul(gPreviousViewProjection, float4(gCameraPosition.xyz + ray*far - float3(1,0,0.32)*gReuse.w, 1.0));
            const float2 at = before.xy / max(before.w, 1.0e-4) * 0.5 + 0.5;
            uint width, height; gCloudSky.GetDimensions(width, height); const float2 margin = 0.5 / float2(width, height);
            if (before.w > 0.0 && all(at >= margin) && all(at <= 1.0 - margin)) {
                const float4 old = gCloudSky.SampleLevel(gCloudSkySampler, at, 0.0);
                if (old.a > 0.995) return old;
            }
        }
    }
    float3 sky = Background(uv);
    if (gWeather.z > 0.0) sky = CloudSky(sky,ray,position.xy*gReuse.z);
    return float4(sky,gSkyColor.w);
}
#else
static const uint kPresentTonemapACES = 0u;
static const uint kPresentTonemapReinhard = 1u;
static const uint kPresentTonemapAgX = 3u;
static const uint kPresentTonemapPBRNeutral = 4u;

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    float3 radiance = gSceneColor.SampleLevel(gSceneSampler, uv, 0.0F).rgb;
    const float depth = gSceneDepth.SampleLevel(gDepthSampler, uv, 0.0F);
    const bool skyPixel = gPresentOptions.y != 0u && depth >= 1.0F;
    const bool reducedSky = gSkyColor.w > 0.5F;
    if (skyPixel)
        radiance = reducedSky ? gCloudSky.SampleLevel(gCloudSkySampler, uv, 0.0F).rgb : Background(uv);
    else if (gAerial.x > 0.5F && depth < 1.0F)
        radiance = gVision.x > 3.5F ? radiance : ApplyAerialPerspective(radiance, uv, depth);
    if (gVision.x > 3.5F && skyPixel) { const float4 w = mul(gInverseViewProjection, float4(uv.x * 2.0F - 1.0F, uv.y * 2.0F - 1.0F, 1.0F, 1.0F)); radiance = HeatSky(normalize(w.xyz / w.w)); }
    // Lightning: clouds and rain around it light up, the bolt stands before the sky and behind what is nearer
    const bool strikes = gStrike.w > 0.001F && gVision.x < 3.5F && gPresentOptions.y != 0u && gWaterLoss.w < 0.5F;
    // The leader that feels its way down is drawn before the first stroke lights the sky: the bolt stands on its own
    const bool drawn = gReuse.x > 0.5F && gVision.x < 3.5F && gPresentOptions.y != 0u && gWaterLoss.w < 0.5F;
    float3 bolt = 0.0F, lit = 0.0F;
    [branch] if (strikes) {
        const float4 w = mul(gInverseViewProjection, float4(uv.x * 2.0F - 1.0F, uv.y * 2.0F - 1.0F, 1.0F, 1.0F)); const float away = 1.0F - dot(normalize(w.xyz / w.w), gStrike.xyz);
        const float wide = max(gReuse.w, 0.02F);
        const float near = gStrike.w * (exp(-away / wide) + 0.5F * exp(-6.0F * away / wide)); lit = float3(0.70F, 0.72F, 1.0F) * near;
    }
    [branch] if (drawn) bolt = gLightning.SampleLevel(gLightningSampler, uv, 0.0F).rgb;
    // Background is zero on the second pass after finishing. Apply weather only once.
    if (gVision.x < 3.5F && gWeather.z > 0.0 && gPresentOptions.y != 0u && gWaterLoss.w < 0.5) {
        float4 pointWS = mul(gInverseViewProjection, float4(uv*2.0-1.0,min(depth,0.99999),1.0));
        float3 delta = pointWS.xyz / pointWS.w;
        float3 ray = normalize(delta);
        [branch] if (skyPixel && !reducedSky) radiance = CloudSky(radiance,ray,position.xy);
        [branch] if (!skyPixel && gRainGrid.w > 0.5) radiance = CloudsBefore(radiance,ray,length(delta),position.xy);
        if (strikes && skyPixel) radiance = radiance * (1.0 + 0.12 * gStrike.w + 1.5 * lit) + 0.03 * lit;
        radiance += bolt; bolt = 0.0;
        if (gRain.y > 0.0) {
            const float3 face = cross(ddy(delta), ddx(delta)); // which way the ground looks here
            radiance = RainView(radiance,ray,depth >= 1.0 ? 18000.0 : length(delta));
            [branch] if (depth < 1.0) radiance = RainSplashes(radiance,gCameraPosition.xyz + delta,length(delta),abs(face.y) * rsqrt(max(dot(face,face),1.0e-20)));
        }
    }
    radiance += bolt; // without weather, called by a script
    // Soap bubbles: depth-tested against solid geometry, composited cleanly in front of sky & clouds!
    [branch] if (gReuse.y > 0.5F && gPresentOptions.y != 0u) {
        const float4 bub = gBubbles.SampleLevel(gBubblesSampler, uv, 0.0F);
        radiance = radiance * (1.0F - saturate(bub.a)) + bub.rgb;
    }
    if (gPresentOptions.w != 0u) {
        const float4 fog = gFog.SampleLevel(gFogSampler, uv, 0.0F);   // light, transmittance
        radiance = radiance * fog.a + fog.rgb;
    }
    if (gWaterLoss.w > 0.5F) { // everything is under water: red goes first, and far things sink into its own colour
        const float4 world = mul(gInverseViewProjection, float4(uv.x * 2.0F - 1.0F, uv.y * 2.0F - 1.0F, min(depth, 0.99999F), 1.0F));
        const float3 kept = exp(-gWaterLoss.rgb * min(length(world.xyz / world.w), 200.0F));
        radiance = (depth >= 1.0F ? 0.0F.xxx : radiance * kept) + gWaterGlow.rgb * (depth >= 1.0F ? 1.0F.xxx : 1.0F - kept);
    }
    if (gPresentOptions.z == 1u) {
        const float4 volume = gRtpVolume.SampleLevel(gRtpVolumeSampler, uv, 0.0F);   // light, transmittance
        radiance = radiance * volume.a + volume.rgb;
    }
    if (gPresentOptions.x == 255u) return float4(radiance, 1.0F);   // for the passes of player_finish_ps
    if (gVision.x > 3.5F) return float4(HeatPicture(radiance.g, uv, position.xy), 1.0F);
    if (gVision.x > 1.5F) return float4(PhosphorPicture(max(radiance, 0.0F.xxx) * gTintExposure.w, uv, position.xy), 1.0F);
    if (gVision.x > 0.5F) radiance = dot(radiance, float3(0.34F, 0.33F, 0.33F)).xxx;
    const float3 color = max(radiance, 0.0F.xxx) * gTintExposure.rgb * gTintExposure.w;
    float3 mapped;
    if (gPresentOptions.x == kPresentTonemapACES) mapped = TonemapACES(color);
    else if (gPresentOptions.x == kPresentTonemapReinhard) mapped = saturate(TonemapReinhard(color));
    else if (gPresentOptions.x == kPresentTonemapAgX) mapped = saturate(TonemapAgX(color));
    else if (gPresentOptions.x == kPresentTonemapPBRNeutral) mapped = saturate(TonemapPBRNeutral(color));
    else mapped = saturate(color);
    float3 shown = LinearToSrgb(mapped);
    if (gPresentOptions.z == 2u) {   // the ocean's surface and spray, in display colours
        const float4 over = gRtpVolume.SampleLevel(gRtpVolumeSampler, uv, 0.0F);
        shown = shown * over.a + over.rgb;
    }
    // Half a step of noise hides the bands that 8 bits leave in skies and on walls
    const float n0 = frac(52.9829189F * frac(dot(position.xy, float2(0.06711056F, 0.00583715F))));
    const float n1 = frac(52.9829189F * frac(dot(position.xy + float2(5.588238F, 1.318309F), float2(0.06711056F, 0.00583715F))));
    return float4(saturate(shown + (n0 + n1 - 1.0F) * (0.5F / 255.0F)), 1.0F);
}
#endif
