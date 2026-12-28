// Clouds above the clouds. Real skies are seldom of one kind: ice high up, and rows of small cloudlets at middle height,
// lie behind whatever the sky below is made of, driven by a wind of their own. World space in metres, +Y up.
// gHigh: x how much ice, y how many cloudlets, z metres the high wind has carried them, w how bright they are in this sky.
static float3 gAboveTakes = float3(1, 1, 1), gAboveGives = float3(0, 0, 0); // what they leave of the sky behind them, and add

// Every sky asks for them where its own clouds let them be seen; LookAbove has drawn them once for this pixel.
float3 HighClouds(float3 sky) { return sky * gAboveTakes + gAboveGives; }

// Small soft cloudlets that melt together where they meet, some larger, some hardly there
float HighPuffs(float2 p) {
    const float2 cell = floor(p), local = p - cell; float sum = 0.0;
    [loop] for (int i = 0; i < 9; ++i) {
        const int2 to = int2(i % 3, i / 3) - 1; const uint2 key = asuint(int2(cell) + to); const float4 r = WeatherFace(key.x * 13u + key.y * 197u);
        const float2 d = local - float2(to) - 0.1 - 0.8 * r.xy;
        sum += (0.25 + 0.95 * r.z) * exp(-dot(d, d) * (3.6 + 5.0 * r.w));
    }
    return sum;
}

void Above(float3 takes, float3 gives, float much) { // one layer nearer than those before it
    gAboveTakes *= lerp(1.0.xxx, takes, much); gAboveGives = gAboveGives * lerp(1.0.xxx, takes, much) + gives * much;
}

void LookAbove(float3 ray) {
    const uint kind = uint(gCameraPosition.w); const float left = saturate(5.0 + 5.0 * gClouds.y);
    const bool closed = (kind == 7u || kind == 21u) && gClouds.y >= 0.0 && gClouds.z >= 1.0; // coastal, nimbostratus
    [branch] if (gHigh.x + gHigh.y <= 0.0 || ray.y <= 0.008 || left <= 0.0 || closed) return;
    const float seen = smoothstep(0.012, 0.17, ray.y) * left, slope = 0.5 * (ray.y + sqrt(ray.y * ray.y + 0.006));
    // Up there the sun rises earlier and sets later, and reddens them last. Skies with an evening of their own have it above, too.
    const float day = smoothstep(-0.20, 0.08, gSunDirection.y), ahead = saturate(dot(ray, gSunDirection.xyz));
    const bool evening = kind == 14u || kind == 16u || kind == 17u || kind == 23u;
    const float low = evening ? 0.75 : 1.0 - smoothstep(0.02, 0.34, gSunDirection.y);
    const float3 lit = lerp(1.0.xxx, float3(1.30, 0.70, 0.46), low) * (gHigh.w * lerp(0.06, 1.0, day) * gClouds.w);
    [branch] if (gHigh.x > 0.0) { // ice, high up, combed into long fibres that bend where the wind changes
        const float up = max(gAbove.x - gCameraPosition.y, 500.0);
        const float2 p = (gCameraPosition.xz + ray.xz * (up / slope) - float2(0.55, 0.835) * gHigh.z) / 9000.0;
        const float2 q = float2(dot(p, float2(0.79, 0.61)), dot(p, float2(-0.61, 0.79)));
        const float patch = smoothstep(0.62 - 0.17 * gHigh.x, 0.86 - 0.17 * gHigh.x, SkyFbm(q * float2(0.42, 0.85) + 5.3) + 0.18 * (SkyNoise(q * 0.31 + 41.0) - 0.5));
        [branch] if (patch > 0.0) {
            const float2 bend = float2(SkyFbm(q * 0.9 + 3.1), SkyFbm(q * float2(0.7, 1.1) + 8.7)) - 0.5;
            const float2 r = q + bend * float2(0.5, 0.62);
            const float fibre = 0.62 * SkyFbm(r * float2(1.3, 9.0)) + 0.38 * SkyFbm(r * float2(3.9, 31.0) + 4.4);
            const float streak = smoothstep(0.38, 0.70, fibre), veil = SkyFbm(r * 2.6 + 19.0);
            const float ice = saturate(min(gHigh.x, 1.4) * patch * (0.10 + 0.18 * veil + 0.60 * streak * (0.35 + 0.65 * veil))) * seen;
            Above(0.45.xxx, lit * (0.92 + 0.8 * pow(ahead, 9.0)), ice);
        }
    }
    [branch] if (gHigh.y > 0.0) { // cloudlets, lower, in broken fields of rows
        const float up = max(gAbove.y - gCameraPosition.y, 400.0);
        const float2 p = (gCameraPosition.xz + ray.xz * (up / slope) - float2(0.89, 0.456) * 0.7 * gHigh.z) / 5200.0;
        const float patch = SkyFbm(p * float2(0.55, 0.8) + 27.4), field = smoothstep(0.60 - 0.13 * gHigh.y, 0.84 - 0.13 * gHigh.y, patch);
        [branch] if (field > 0.0) {
            const float2 bend = float2(SkyFbm(p * 1.9 + 2.3), SkyFbm(p * 2.1 + 9.9)) - 0.5;
            const float2 r = p * float2(6.2, 11.0) + 2.6 * bend, sunward = gSunDirection.xz * rsqrt(dot(gSunDirection.xz, gSunDirection.xz) + 0.05) * 0.22;
            const float fine = SkyFbm(r * 1.3 + 3.0) - 0.5, thick = HighPuffs(r) + 0.9 * fine, beside = HighPuffs(r + sunward) + 0.9 * fine;
            // Far off the cloudlets run together, so that they do not glitter
            const float body = lerp(0.62, thick, smoothstep(0.05, 0.26, ray.y));
            const float cloud = smoothstep(0.62 - 0.45 * field, 1.35 - 0.45 * field, body) * smoothstep(0.0, 0.55, field), side = saturate(0.66 + 0.55 * (thick - beside) - 0.16 * thick);
            Above(0.55 * (1.0 - side).xxx, lit * lerp(0.42, 1.04, side), saturate(0.80 * cloud) * seen);
        }
    }
}
