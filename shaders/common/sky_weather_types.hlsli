// Shared with WeatherPreset in weather_presets.hpp.
static const uint kMammatus = 19, kLenticular = 20, kNimbostratus = 21, kCirrostratus = 22, kVirga = 23;

// Hang irregular overlapping lobes from a continuous deck. The accumulated
// height and slope shade the undersides without a second density march.
float3 MammatusSky(float2 p, float elevation) {
    float2 warp = SkyWarp(p * 1.7);
    float2 q = p * 3.9 + 1.26 * warp + 0.20 * SkyWarp(p * 7.0);
    float2 cell = floor(q);
    float height = 0;
    float2 slope = 0;
    [unroll] for (int j = -1; j <= 1; ++j) {
        [unroll] for (int i = -1; i <= 1; ++i) {
            float2 neighbor = cell + float2(i, j);
            uint2 key = asuint(int2(neighbor));
            float4 variation = WeatherFace(key.x * 17u + key.y * 293u);
            float2 center = lerp(0.15, 0.85, variation.xy);
            float2 radius = lerp(float2(0.48, 0.52), float2(1.05, 0.92), variation.zw);
            float2 delta = q - neighbor - center;
            float2 d = float2(delta.x + (variation.x - 0.5) * delta.y, delta.y) / radius;
            float bulge = saturate(1 - dot(d, d));
            float scale = lerp(0.34, 0.76, variation.w);
            height += scale * bulge * bulge;
            float2 gradient = d / radius;
            gradient.y += (variation.x - 0.5) * gradient.x;
            slope -= 4 * scale * bulge * gradient;
        }
    }
    float cover = smoothstep(0.27, 0.73, SkyFbm(p * 1.22 + 2.1));
    float nearDetail = smoothstep(0.09, 0.34, elevation);
    float2 ripples = SkyWarp(p * 17.3);
    float3 normal = normalize(float3(-slope.x, -1.5, -slope.y) + float3(ripples.x, 0, ripples.y) * nearDetail);
    float3 sideSun = normalize(float3(gSunDirection.x + 0.001, -0.21, gSunDirection.z));
    float daylight = smoothstep(-0.15, 0.20, gSunDirection.y);
    float sunlight = pow(saturate(0.32 + 0.71 * dot(normal, sideSun)), 1.65);
    float relief = smoothstep(0.02, 0.51, height) * (0.35 + 0.65 * cover) * nearDetail;
    float3 deck = lerp(float3(0.062, 0.086, 0.13), float3(0.20, 0.236, 0.29), cover);
    float3 warm = lerp(float3(0.63, 0.31, 0.19), float3(0.59, 0.57, 0.55), smoothstep(0.18, 0.67, gSunDirection.y));
    float3 cloud = lerp(deck, deck * 0.48 + warm * sunlight, relief);
    cloud *= lerp(0.31, 1.0, daylight) * gClouds.w;
    cloud = lerp(OpenSky(elevation) * lerp(0.3, 1.0, daylight), cloud, CloudDeck(p * 0.9));
    return lerp(float3(0.26, 0.30, 0.36) * lerp(0.3, 1.0, daylight), cloud, smoothstep(0.01, 0.30, elevation));
}

// The wave stays over the same bearing. Fine structure streams through it.
float3 LenticularSky(float3 ray, float2 wind) {
    const float facing = -ray.z;
    float2 p = ray.xy / max(facing, 0.25);
    float3 sky = lerp(float3(0.39, 0.53, 0.67), float3(0.034, 0.11, 0.25), smoothstep(0.0, 0.58, ray.y));
    float formation = smoothstep(0.23, 0.75, facing);
    float filament = SkyFbm(p * float2(6.4, 29.0) - wind * 4.0);
    float2 warp = SkyWarp(p * float2(3.0, 8.4));
    float daylight = smoothstep(-0.13, 0.25, gSunDirection.y);
    float sunHeight = smoothstep(0.03, 0.62, gSunDirection.y);
    sky = HighClouds(sky * lerp(0.24, 1.0, daylight));
    const float4 lenses[4] = {
        float4(0.07, 0.16, 0.72, 0.063),
        float4(-0.055, 0.235, 0.59, 0.097),
        float4(-0.17, 0.306, 0.48, 0.071),
        float4(-0.25, 0.395, 0.29, 0.040)
    };
    // The low banks are thin and diffuse. The middle lens carries most of the mass.
    [unroll] for (int i = 0; i < 4; ++i) {
        float2 q = (p - lenses[i].xy) / lenses[i].zw;
        q.y -= 0.22 * q.x + 0.35 * q.x * q.x + 0.16 * warp.x;
        q.y += 0.15 * q.x * (q.y + 0.22);
        float taper = 1.0 - 0.37 * smoothstep(0.05, 1.1, q.x);
        float distortedHeight = (q.y + 0.12 * sin(q.x * 3.8 + i * 0.7)) / taper;
        float profile = 1.0 - q.x*q.x - distortedHeight*distortedHeight;
        float wisps = SkyFbm(float2(q.x * 3.0, q.y * 14.0) - wind * 5.5 + i * 2.4);
        float erosion = 0.25 * (filament - 0.5) + 0.19 * warp.y + 0.29 * (wisps - 0.5);
        float opticalDepth = max(0.0, profile + erosion + CloudMore(0.65)) * (i == 1 ? 6.0 : 2.4) * gClouds.z;
        float opacity = (1.0 - exp(-opticalDepth)) * CloudLeft();
        float lit = smoothstep(-0.70, 0.47, q.y + 0.22 * q.x + 0.23 * filament);
        float band = SkyFbm(float2(q.x * 2.0, q.y * 4.0) + wind * 5.0 + i * 3.1);
        float3 shadow = float3(0.16, 0.19, 0.25);
        float3 warm = lerp(float3(1.43, 0.66, 0.36), float3(1.22, 1.13, 1.00), sunHeight);
        float3 cloud = lerp(shadow, warm, lit * (0.57 + 0.31 * band + 0.12 * wisps));
        cloud *= lerp(0.21, 1.0, daylight) * gClouds.w;
        sky = lerp(sky, cloud, opacity * formation);
    }
    return sky;
}

float3 NimbostratusSky(float2 p, float2 wind, float elevation) {
    float layers = SkyFbm(p * float2(0.59, 1.14));
    // Low fragments travel faster than the high sheet.
    float2 scudPos = p * 2.7 - 2.1 * wind;
    float scud = SkyFbm(scudPos + 0.78 * SkyWarp(scudPos * 0.71));
    float3 deck = lerp(float3(0.075, 0.097, 0.134), float3(0.29, 0.33, 0.37), smoothstep(0.17, 0.84, layers));
    float ragged = smoothstep(0.46, 0.70, scud + 0.11 * layers);
    deck = lerp(deck, deck * 0.41 + float3(0.015, 0.019, 0.025), ragged * smoothstep(0.07, 0.31, elevation));
    float daylight = lerp(0.25, 1.0, smoothstep(-0.13, 0.21, gSunDirection.y));
    deck = lerp(OpenSky(elevation), deck * gClouds.w, CloudDeck(p * 0.8));
    return lerp(float3(0.23, 0.27, 0.32), deck, smoothstep(0.01, 0.26, elevation)) * daylight;
}

float3 CirrostratusSky(float3 ray, float2 p) {
    float veil = CloudMask(smoothstep(0.21, 0.77, SkyFbm(p * 2.8 + 0.19 * SkyWarp(5 * p)) + CloudMore(0.35)));
    float3 sky = lerp(float3(0.54, 0.65, 0.77), float3(0.12, 0.27, 0.49), smoothstep(0, 0.68, ray.y));
    float3 color = HighClouds(lerp(sky, float3(0.62, 0.68, 0.73) * gClouds.w, 0.76 * veil));
    // Inner edge is red at 22 degrees. The other wavelengths overlap outside it.
    float angle = acos(clamp(dot(ray, gSunDirection.xyz), -1.0, 1.0));
    float3 ring = (angle - radians(float3(22.0,22.47,22.95))) / radians(float3(0.50,0.63,0.89));
    return color + float3(0.56,0.45,0.42) * exp(-ring * ring) * (0.29 * CloudLeft() + 0.71 * veil);
}

// Virga hangs under the source cloud and evaporates aloft. Shear bends and
// spreads the streaks as they descend. The regular rain pass stays disabled.
float3 VirgaSky(float3 ray, float2 wind) {
    float facing = -ray.z;
    float2 p = ray.xy / max(facing, 0.35);
    float3 clear = lerp(float3(0.52, 0.32, 0.21), float3(0.047, 0.12, 0.24), smoothstep(0.015, 0.44, ray.y));
    clear = HighClouds(clear);
    float2 q = p + SkyWarp(p * 7.4 + wind * 3.0) * float2(0.105, 0.045);
    float source = SkyLobe(q, float2(-0.13, 0.429), float2(0.52, 0.082));
    source = max(source, SkyLobe(q, float2(0.22, 0.385), float2(0.37, 0.055)));
    float bed = 0.347 - 0.10 * (p.x + 0.13);
    float fall = max(0.0, bed - p.y);
    float shear = fall * (0.17 + 1.9 * fall);
    float width = 0.31 + fall * 0.68;
    float dx = p.x - shear + 0.12;
    float shafts = SkyFbm(float2((dx - wind.x * 0.4) * 39, p.y * 5.0));
    float group = SkyFbm(float2(dx * 11, 3.7 - fall * 6.0) + wind);
    float curtain = exp(-pow(abs(dx)/width, 4.0)) * smoothstep(0.008, 0.060, fall);
    curtain *= (1.0 - smoothstep(0.10, 0.28 + 0.11 * group, fall)) * smoothstep(0.25, 0.65, shafts + 0.31 * group);
    float3 background = lerp(clear, float3(0.39, 0.277, 0.22), CloudMask(curtain));
    float mold = SkyFbm(q * float2(12, 25) + wind);
    float lid = CloudMask(smoothstep(-0.019, 0.013, source + 0.043 * (mold - 0.5) + CloudMore(0.06)));
    float rim = exp(-44.0 * abs(source)) * smoothstep(0.38, 0.60, p.y);
    float3 bank = lerp(float3(0.085, 0.077, 0.11), float3(0.25, 0.20, 0.19), mold);
    bank += float3(0.69, 0.34, 0.14) * rim;
    return lerp(clear, lerp(background, bank * gClouds.w, lid), smoothstep(0.36, 0.70, facing));
}

float3 WeatherTypeSky(float3 sceneSky, float3 ray, uint kind) {
    const float base = gRain.x - gCameraPosition.y;
    if (ray.y <= 0 || base <= 0) return sceneSky;
    float2 travel = ray.xz * base / sqrt(ray.y * ray.y + 0.0036);
    float2 wind = float2(1, 0.28) * CloudDrift();
    float2 p = (gCameraPosition.xz + travel - wind) / CloudUnit();
    float3 color;
    if (kind == kMammatus) color = MammatusSky(p, ray.y);
    else if (kind == kLenticular) color = LenticularSky(ray, wind / CloudUnit());
    else if (kind == kNimbostratus) color = NimbostratusSky(p, wind / CloudUnit(), ray.y);
    else if (kind == kCirrostratus) color = CirrostratusSky(ray, p);
    else color = VirgaSky(ray, wind / CloudUnit());
    return lerp(sceneSky, color, smoothstep(0, 0.045, ray.y) * smoothstep(0, 160, base));
}
