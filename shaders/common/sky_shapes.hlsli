// Clouds as fields: towers and seas of clouds that stand in the world, to be seen from every side, from above and from
// within. src/player/cloud_shapes.cpp bakes a distance field, by which rays leap through empty air, a density field, into
// which noise eats billows and wisps, and how much cloud lies towards the sun. After Schneider, Nubis Cubed, SIGGRAPH 2023.
// gRainGrid.z: 1 fields, 0 each sky as the one picture it was composed as.
// gRainGrid.w: 1 the camera is so high, or the clouds so low, that they can stand before the scene.
static const float kFieldWide = 24.0;   // kilometres, as in cloud_shapes.hpp

bool SeaKind(uint kind) { return kind == kCloudSea || kind == kGoldenCloudSea; }
bool ShapeSky(uint kind) { return gRainGrid.z > 0.5 && kind >= kSunsetTower && kind <= kGoldenCloudSea; }

// World metres to the kilometres of the fields. The towers stand on the height of the sky's clouds; a sea lies a little below
// the place that the scene stands on, and the dial of the height lifts it.
float3 ShapePlace(float3 world, uint kind) {
    const float2 moved = world.xz - float2(1, 0.32) * CloudDrift();
    const float up = SeaKind(kind) ? world.y - 1500.0 * (gCloudPlace.y - 1.0) + 3650.0 : world.y - gRain.x + 300.0;
    return float3(moved.x, up, moved.y) * 0.001;
}
float3 FieldAt(float3 p, bool sea, float rows) { // both formations stand on top of each other
    const float high = clamp(p.y / (0.5 * kFieldWide), 0.5 / rows, 1.0 - 0.5 / rows);
    return float3(p.x / kFieldWide, 0.5 * high + (sea ? 0.5 : 0.0), p.z / kFieldWide);
}

// x kilometres to the nearest cloud, y density without its details, z how round its edges are
float3 CloudField(float3 p, bool sea) {
    float3 f = gCloudField.SampleLevel(gCloudFieldSampler, FieldAt(p, sea, 64.0), 0.0).xyz; const float more = CloudMore(0.5);
    f.x += max(p.y - 0.5 * kFieldWide, 0.0) + (sea ? 0.0 : max(-p.y, 0.0)) - more; f.y = saturate(f.y + more / 0.62);       // above and below the block
    if (sea) { // where the scene stands, no swell rises over it
        const float open = 1.5 - length(p.xz + float2(1, 0.32) * CloudDrift() * 0.001), hole = min(open, p.y - 3.35);
        f.x = max(f.x, hole); f.y = min(f.y, saturate(-hole / 0.62));
    }
    return f;
}

// All sizes of noise fit into the block a whole number of times, so that everything repeats with it.
// Noise eats into the density: where that is low nothing is left, in the core all of it. Wisps below, round heads above.
float CloudDensity(float3 p, float3 field, float away, bool close, out float crease) {
    const float4 large = gCloudNoise.SampleLevel(gCloudNoiseSampler, p / float3(6.0, 3.0, 6.0) + 0.37, 0.0);
    const float core = pow(field.y, 0.25);
    const float soft = smoothstep(9.0, 34.0, away); // far off the smallest heads are smaller than a pixel: only what they eat on average
    float wispy = lerp(large.x, lerp(large.y, 0.5, soft), field.y), billowy = lerp(large.z, lerp(large.w, 0.52, soft), 0.35 * core);
    crease = large.z;
    [branch] if (close && away < 26.0) {
        const float4 fine = gCloudNoise.SampleLevel(gCloudNoiseSampler, p.zxy / (kFieldWide / float3(13, 26, 13)) + 0.11 + 0.06 * large.x, 0.0); const float part = 1.0 - smoothstep(7.0, 26.0, away);
        wispy += 0.45 * (fine.x - 0.5) * part; billowy += 0.42 * (fine.z - 0.62) * part; crease = lerp(crease, fine.z, 0.4 * part);
        [branch] if (away < 9.0) {
            const float4 near = gCloudNoise.SampleLevel(gCloudNoiseSampler, p.yzx / (kFieldWide / float3(51, 102, 51)) + 0.15 * fine.y, 0.0); const float share = 1.0 - smoothstep(3.0, 9.0, away);
            wispy += 0.26 * (near.y - 0.5) * share; billowy += 0.20 * (near.z - 0.62) * share;
        }
    }
    const float eaten = clamp(lerp(0.95 * wispy, 1.30 * (billowy - 0.27), field.z), 0.0, 0.94);
    return pow(saturate((field.y - eaten) / (1.0 - eaten)), 0.55) * CloudLeft();
}

float3 ShapeSun(uint kind) { // as cloud_sun_way in src/player/vulkan_player_renderer.cpp
    const float2 flat = gSunDirection.xz * rsqrt(max(dot(gSunDirection.xz, gSunDirection.xz), 1.0e-6)); // these skies have a light of their own height
    return normalize(float3(flat.x, kind == kSilverTower ? 0.62 : SeaKind(kind) ? 0.17 : 0.24, flat.y));
}

float3 ShapeAir(float3 ray, uint kind) {
    const float3 sun = ShapeSun(kind); const float h = saturate(ray.y), toward = saturate(0.5 + 0.5 * dot(normalize(ray.xz + 1.0e-5), normalize(sun.xz)));
    if (kind == kSilverTower) return lerp(float3(0.010, 0.040, 0.075), float3(0.001, 0.0025, 0.009), pow(h, 0.45)) * (0.8 + 0.5 * pow(toward, 4.0));
    if (kind == kSunsetTower) {
        const float3 low = lerp(float3(0.20, 0.15, 0.20), float3(0.78, 0.36, 0.16), pow(toward, 1.6));
        return lerp(low, float3(0.022, 0.056, 0.103), 1.0 - exp(-3.6 * h)) + float3(0.5, 0.2, 0.05) * pow(toward, 14.0) * exp(-7.0 * h);
    }
    const bool gold = kind == kGoldenCloudSea; const float glow = pow(toward, 2.6) * exp(-4.4 * h);
    return lerp(gold ? float3(0.060, 0.12, 0.15) : float3(0.044, 0.061, 0.142), gold ? float3(0.86, 0.52, 0.17) : float3(0.88, 0.49, 0.25), saturate(glow + 0.16 * exp(-9.0 * h)));
}

// What the clouds along a ray shine with, and how much of what lies behind them comes through.
float4 ShapeMarch(float3 ray, float reach, float2 pixel, uint kind) {
    const bool sea = SeaKind(kind), silver = kind == kSilverTower, gold = kind == kGoldenCloudSea;
    float3 light = 0.0; float trans = 1.0;
    const float3 origin = ShapePlace(gCameraPosition.xyz, kind), sun = ShapeSun(kind);
    const float limit = min(reach * 0.001, 90.0), top = 0.5 * kFieldWide;
    float t = 0.0;
    if (!sea && origin.y < 0.3) { if (ray.y <= 0.0) return float4(0, 0, 0, 1); t = (0.3 - origin.y) / ray.y; } // nothing hangs below the base
    if (origin.y > top) { if (ray.y >= 0.0) return float4(0, 0, 0, 1); t = max(t, (origin.y - top) / -ray.y); }
    const float3 key = silver ? float3(1.54, 1.62, 1.72) : gold ? float3(3.6, 1.94, 0.68) : float3(3.05, 1.18, 0.62);
    const float3 fill = silver ? float3(0.092, 0.125, 0.169) : gold ? float3(0.10, 0.085, 0.095) : float3(0.085, 0.068, 0.110);
    const float3 air = ShapeAir(normalize(float3(ray.x, 0.04, ray.z)), kind);
    const float ahead = dot(ray, sun), forward = saturate((ahead - 0.55) / 0.45);
    // Spread evenly, so that neighbours differ and no grain shows; not all rays start at the same depth, that would show as shells.
    const float start = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    const int steps = CloudSteps(96); int looked = 0; float part = 0.0; // looks into cloud count, leaps through empty air hardly cost anything
    [loop] for (int i = 0; i < 3 * steps && looked < steps && trans > 0.012 && t < limit; ++i) {
        const float3 p = origin + ray * t; const float least = 0.028 + 0.0105 * t; // finer near the eye
        if (ray.y > 0.0 && p.y > top) break;
        const float3 field = CloudField(p, sea);
        if (field.x > 0.0) { t += max(field.x, 0.5 * least); part = 0.0; continue; } // empty: leap to where a cloud can begin
        if (part == 0.0) { part = 0.22; t += part * least * start; continue; }
        const float pace = least * part; part = min(1.0, part * 1.3); ++looked; // the rim, which is what one sees, in small steps
        float crease; const float density = CloudDensity(p, field, t, true, crease);
        [branch] if (density > 0.004) {
            // The cloud towards the sun: two looks nearby for billows that shade each other, the baked sum for all the rest
            float deep = gCloudSun.SampleLevel(gCloudSunSampler, FieldAt(p + sun * 0.42, sea, 32.0), 0.0).x, other;
            const float3 one = p + sun * 0.11, two = p + sun * 0.29; const float3 fieldOne = CloudField(one, sea), fieldTwo = CloudField(two, sea);
            deep += 0.17 * CloudDensity(one, fieldOne, t, false, other) + 0.22 * CloudDensity(two, fieldTwo, t, false, other);
            const float d = 7.5 * deep * min(gClouds.z, 2.0), first = exp(-d), many = 0.46 * exp(-0.26 * d); // light that was thrown about gets further
            const float through = max(first, many * lerp(1.0, 0.35, forward));
            const float powder = lerp(1.0, 0.42 + 0.58 * smoothstep(0.0, 0.7, density * 0.6 + field.y), 1.0 - forward);   // thin rims have thrown little light yet
            const float high = saturate((p.y - (sea ? 2.2 : 0.3)) / (sea ? 3.2 : 6.5));
            const float reachOfSun = silver ? lerp(0.45, 1.0, high) : lerp(0.34, 1.0, smoothstep(0.0, 0.55, high)); // the shadow of the earth climbs up at sunset
            const float open = pow(1.0 - 0.85 * field.y, 0.5) * (0.45 + 0.75 * high) * lerp(1.2, 0.55, smoothstep(0.35, 0.85, crease));
            const float3 lit = fill * (1.7 * open) + key * (reachOfSun * through * powder * (0.72 + 1.5 * pow(saturate(ahead), 9.0) * first));
            const float opacity = 1.0 - exp(-density * 17.0 * gClouds.z * pace), haze = exp(-t * 0.020);
            light += trans * opacity * (lit * gClouds.w * haze + air * (1.0 - haze));
            trans *= 1.0 - opacity;
        }
        t += pace;
    }
    return float4(light, trans < 0.012 ? 0.0 : trans);
}

float3 ShapeCloudSky(float3 ray, float2 pixel, uint kind) {
    const float4 clouds = ShapeMarch(ray, 1.0e6, pixel, kind);
    float3 sky = 0.0; [branch] if (clouds.w > 0.0) { sky = ShapeAir(ray, kind); if (ray.y > 0.0) sky = HighClouds(sky); else sky = lerp(sky, 0.45 * sky, saturate(-3.0 * ray.y)); }
    return sky * clouds.w + clouds.rgb;
}
