// Clouds as fields: towers and seas of clouds that stand in the world, to be seen from every side, from above and from
// within. src/player/cloud_shapes.cpp bakes a distance field, by which rays leap through empty air, a density field, into
// which noise eats billows and wisps, and how much cloud lies towards the sun. After Schneider, Nubis Cubed, SIGGRAPH 2023.
// gRainGrid.z: 1 or 2 in which half of the textures the fields of this sky lie, 0 each sky as the one picture it was composed as.
// gRainGrid.w: 1 the camera is so high, or the clouds so low, that they can stand before the scene.
static const float kFieldWide = 24.0;   // kilometres, as in cloud_shapes.hpp

bool SeaKind(uint kind) { return kind == kCloudSea || kind == kGoldenCloudSea; }
bool ShapeSky(uint kind) { return gRainGrid.z > 0.5 && ((kind >= kSunsetTower && kind <= kGoldenCloudSea) || kind == kAnvil || kind == kLenticular || kind == kVirga); }
// Closed decks are painted from below. Who rises through one comes out above a sea of clouds.
bool DeckKind(uint kind) { return kind == kCoastal || kind == kLightning || kind == kAsperitas || kind == kMammatus || kind == kNimbostratus; }
bool AboveDeck(uint kind) { return gRainGrid.z > 0.5 && gRainGrid.w > 0.5 && DeckKind(kind) && gCameraPosition.y > gRain.x; }
bool Closed(uint kind) { return SeaKind(kind) || DeckKind(kind); }
float RealSun() { return gSunDirection.y * rsqrt(max(dot(gSunDirection.xz, gSunDirection.xz), 1.0e-4)); }
float Day() { return smoothstep(-0.14, 0.24, gSunDirection.y); }

// World metres to the kilometres of the fields. The towers stand on the height of the sky's clouds; a sea lies a little below
// the place that the scene stands on, and the dial of the height lifts it.
float3 ShapePlace(float3 world, uint kind) {
    const float2 moved = world.xz - (kind == kLenticular ? 0.0 : float2(1, 0.32) * CloudDrift()); // the waves behind a mountain stay where they are
    const float up = SeaKind(kind) ? world.y - 1500.0 * (gCloudPlace.y - 1.0) + 3650.0
                   : world.y - gRain.x + (DeckKind(kind) ? 1750.0 : kind == kLenticular ? 1200.0 : kind == kVirga ? 2600.0 : 300.0);
    return float3(moved.x, up, moved.y) * 0.001;
}
float3 FieldAt(float3 p, float rows) { // two formations stand on top of each other
    const float high = clamp(p.y / (0.5 * kFieldWide), 0.5 / rows, 1.0 - 0.5 / rows);
    return float3(p.x / kFieldWide, 0.5 * high + (gRainGrid.z > 1.5 ? 0.5 : 0.0), p.z / kFieldWide);
}

// x kilometres to the nearest cloud, y density without its details, z how round its edges are
float3 CloudField(float3 p, uint kind) {
    float3 f = gCloudField.SampleLevel(gCloudFieldSampler, FieldAt(p, 64.0), 0.0).xyz; float more = CloudMore(0.5);
    f.x += max(p.y - 0.5 * kFieldWide, 0.0) + (Closed(kind) ? 0.0 : max(-p.y, 0.0));       // above and below the block
    if (gGrow.y > 0.0) { // here a cloud swells, there one shrinks. Far from all of them only the most that it can be counts
        const float most = 0.17 * gGrow.y;
        if (f.x > 0.6) f.x -= most; else more += most * clamp(3.2 * (gCloudNoise.SampleLevel(gCloudNoiseSampler, float3(p.x, 0.0, p.z) / kFieldWide + float3(0.3, gGrow.x / 2400.0, 0.7), 0.0).x - 0.5), -1.0, 1.0);
    }
    // What has grown is thin at its new rim, so that the wisps and heads can eat into it
    if (f.y > 0.0 || more > 0.0) f.y = saturate(f.y + (more - max(f.x, 0.0)) / 0.62);
    f.x -= more; f.y *= step(f.x, 0.0);
    if (DeckKind(kind)) { f.x = max(f.x, 1.2 - p.y); f.y = min(f.y, saturate((p.y - 1.2) / 0.62)); } // it ends below, too
    if (SeaKind(kind)) { // where the scene stands, no swell rises over it
        const float open = 1.5 - length(p.xz + float2(1, 0.32) * CloudDrift() * 0.001), hole = min(open, p.y - 3.35);
        f.x = max(f.x, hole); f.y = min(f.y, saturate(-hole / 0.62));
    }
    return f;
}

// All sizes of noise fit into the block a whole number of times, so that everything repeats with it.
// Noise eats into the density: where that is low nothing is left, in the core all of it. Wisps below, round heads above.
float CloudDensity(float3 p, float3 field, uint kind, float away, bool close, out float crease) {
    p.y -= 0.0011 * gGrow.x;                                             // heads keep rising through it
    const bool streaks = kind == kVirga && field.z < 0.15;
    if (kind == kLenticular) p = float3(0.34 * (p.x - CloudDrift() * 0.001), p.y, 0.6 * p.z); // the wind blows through it
    else if (streaks) p = float3(1.9 * (p.x + 0.55 * p.y), 0.13 * p.y, 1.9 * p.z);            // falling, and left behind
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
    const float eaten = clamp(lerp((kind == kLenticular ? 0.40 : streaks ? 0.62 : 0.95) * wispy, 1.30 * (billowy - 0.27), field.z), 0.0, 0.94);
    return pow(saturate((field.y - eaten) / (1.0 - eaten)), 0.55) * CloudLeft();
}

float3 ShapeSun(uint kind) { // as cloud_sun_way in src/player/vulkan_player_renderer.cpp
    const float2 flat = gSunDirection.xz * rsqrt(max(dot(gSunDirection.xz, gSunDirection.xz), 1.0e-6)); // these skies have a light of their own height
    return normalize(float3(flat.x, kind == kSilverTower ? 0.62 : SeaKind(kind) ? 0.17 : DeckKind(kind) ? clamp(RealSun(), 0.25, 2.0) : kind == kLenticular ? clamp(RealSun(), 0.12, 2.0) : kind == kAnvil ? 0.35 : kind == kVirga ? 0.20 : 0.24, flat.y));
}

float3 ShapeAir(float3 ray, uint kind) {
    const float3 sun = ShapeSun(kind); const float h = saturate(ray.y), toward = saturate(0.5 + 0.5 * dot(normalize(ray.xz + 1.0e-5), normalize(sun.xz)));
    if (kind == kSilverTower) return lerp(float3(0.010, 0.040, 0.075), float3(0.001, 0.0025, 0.009), pow(h, 0.45)) * (0.8 + 0.5 * pow(toward, 4.0));
    if (kind == kSunsetTower) {
        const float3 low = lerp(float3(0.20, 0.15, 0.20), float3(0.78, 0.36, 0.16), pow(toward, 1.6));
        return lerp(low, float3(0.022, 0.056, 0.103), 1.0 - exp(-3.6 * h)) + float3(0.5, 0.2, 0.05) * pow(toward, 14.0) * exp(-7.0 * h);
    }
    if (kind == kAnvil) return lerp(float3(0.150, 0.205, 0.235), float3(0.030, 0.047, 0.075), 1.0 - exp(-3.2 * h)) * (0.75 + 0.5 * toward);
    if (kind == kVirga) return lerp(lerp(float3(0.36, 0.24, 0.19), float3(0.62, 0.36, 0.20), pow(toward, 2.0)), float3(0.047, 0.12, 0.24), smoothstep(0.015, 0.44, h));
    if (kind == kLenticular) return lerp(float3(0.39, 0.53, 0.67), float3(0.034, 0.11, 0.25), smoothstep(0.0, 0.58, h)) * lerp(0.24, 1.0, Day());
    if (!SeaKind(kind)) { // above a deck the day is as bright as it is
        const float low = 1.0 - smoothstep(0.05, 0.40, gSunDirection.y);
        return (lerp(float3(0.52, 0.66, 0.84), float3(0.030, 0.115, 0.34), 1.0 - exp(-5.0 * h)) + low * float3(0.62, 0.16, -0.12) * pow(toward, 3.0) * exp(-6.0 * h)) * lerp(0.05, 1.0, Day());
    }
    const bool gold = kind == kGoldenCloudSea; const float glow = pow(toward, 2.6) * exp(-4.4 * h);
    return lerp(gold ? float3(0.060, 0.12, 0.15) : float3(0.044, 0.061, 0.142), gold ? float3(0.86, 0.52, 0.17) : float3(0.88, 0.49, 0.25), saturate(glow + 0.16 * exp(-9.0 * h)));
}

// The two storms: where they stand (x, z), how wide the rain under them is
float3 Storm(int which) { return which == 0 ? float3(gStorms.xy, 2.5) : float3(gStorms.zw, 2.0); }
float4 StormFlash() { // x how bright now, y which storm, z a number for each strike
    const float strike = floor(gWeather.x / 8.0);
    return float4(exp(-6.5 * (gWeather.x - 8.0 * strike)), frac(strike * 0.618) < 0.62 ? 0.0 : 1.0, 11.3 * strike, 0.0);
}
float2 NearestStorm(int which, float2 from) { const float2 d = Storm(which).xy - from; return d - kFieldWide * round(d / kFieldWide); }

// Rain that hangs under the storms, and lightning in it
float3 StormRain(float3 color, float3 ray, float3 origin) {
    const float flat = length(ray.xz); if (flat < 0.05 || origin.y > 0.3) return color;
    const float2 way = ray.xz / flat; const float4 flash = StormFlash(); const float ground = 0.3 - gRain.x * 0.001;
    [unroll] for (int i = 0; i < 2; ++i) {
        const float2 to = NearestStorm(i, origin.xz); const float along = dot(to, way), aside = to.x * way.y - to.y * way.x; if (along < 0.5) continue;
        const float y = origin.y + ray.y / flat * along, wide = Storm(i).z, under = (1.0 - smoothstep(0.28, 0.52, y)) * smoothstep(ground - 0.25, ground, y);
        const float shafts = SkyFbm(float2(aside * 3.1 + 0.5 * y + 40.0 * i, y * 0.9));
        const float rain = saturate(1.25 * exp(-pow(abs(aside) / wide, 3.0)) * (0.35 + 1.1 * shafts)) * under * CloudLeft();
        color = lerp(color, float3(0.050, 0.074, 0.098), 0.88 * rain);
        [branch] if (flash.x > 0.002 && int(flash.y) == i && y < 0.6) {
            const float2 at = float2(aside, -y) / along, top = float2(0.2 * sin(flash.z), -0.55) / along, foot = float2(0.9 * sin(1.7 * flash.z), -ground) / along;
            color += flash.x * under * (float3(1.0, 0.72, 0.50) * 5.0 * Channel(at, top, foot, flash.z + 13.0, 0.0011) + float3(0.30, 0.22, 0.24) * exp(-dot(at - top, at - top) * along * along / 1.6));
        }
    }
    return color;
}

struct Palette { float3 key, fill; };
Palette ShapeColors(uint kind) {
    Palette c;
    if (kind == kSilverTower) { c.key = float3(1.54, 1.62, 1.72); c.fill = float3(0.092, 0.125, 0.169); }
    else if (kind == kGoldenCloudSea) { c.key = float3(3.6, 1.94, 0.68); c.fill = float3(0.10, 0.085, 0.095); }
    else if (kind == kSunsetTower || kind == kCloudSea) { c.key = float3(3.05, 1.18, 0.62); c.fill = float3(0.085, 0.068, 0.110); }
    else if (kind == kAnvil) { c.key = float3(1.12, 1.06, 0.88); c.fill = float3(0.044, 0.066, 0.100); }
    else if (kind == kVirga) { c.key = float3(2.3, 1.10, 0.50); c.fill = float3(0.080, 0.074, 0.110); }
    else if (kind == kLenticular) { c.key = lerp(float3(2.9, 1.34, 0.73), float3(2.5, 2.32, 2.05), smoothstep(0.03, 0.62, gSunDirection.y)) * lerp(0.12, 1.0, Day()); c.fill = float3(0.17, 0.21, 0.28) * lerp(0.2, 1.0, Day()); }
    else { c.key = lerp(float3(2.8, 1.3, 0.62), float3(2.5, 2.42, 2.28), smoothstep(0.04, 0.45, gSunDirection.y)) * lerp(0.03, 1.0, Day()); c.fill = float3(0.20, 0.26, 0.36) * lerp(0.06, 1.0, Day()); }
    return c;
}

// What the clouds along a ray shine with, and how much of what lies behind them comes through.
float4 ShapeMarch(float3 ray, float reach, float2 pixel, uint kind) {
    const bool sea = Closed(kind), silver = kind == kSilverTower;
    float3 light = 0.0; float trans = 1.0;
    const float3 origin = ShapePlace(gCameraPosition.xyz, kind), sun = ShapeSun(kind);
    const float limit = min(reach * 0.001, 90.0), top = 0.5 * kFieldWide;
    float t = 0.0;
    const float bottom = kind == kLenticular ? 0.9 : kind == kVirga ? 0.55 : 0.12;
    if (!sea && origin.y < bottom) { if (ray.y <= 0.0) return float4(0, 0, 0, 1); t = (bottom - origin.y) / ray.y; } // nothing hangs below that
    if (origin.y > top) { if (ray.y >= 0.0) return float4(0, 0, 0, 1); t = max(t, (origin.y - top) / -ray.y); }
    const Palette colors = ShapeColors(kind); const float3 key = colors.key, fill = colors.fill; const bool wholeSun = silver || kind == kLenticular || kind == kAnvil || DeckKind(kind);
    const float4 flash = kind == kAnvil ? StormFlash() : 0.0;
    const float3 air = ShapeAir(normalize(float3(ray.x, 0.04, ray.z)), kind);
    const float ahead = dot(ray, sun), forward = saturate((ahead - 0.55) / 0.45);
    // Spread evenly, so that neighbours differ and no grain shows; not all rays start at the same depth, that would show as shells.
    const float start = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    const int steps = CloudSteps(96); int looked = 0; float part = 0.0; // looks into cloud count, leaps through empty air hardly cost anything
    [loop] for (int i = 0; i < 3 * steps && looked < steps && trans > 0.012 && t < limit; ++i) {
        const float3 p = origin + ray * t; const float least = 0.028 + 0.0105 * t; // finer near the eye
        if (ray.y > 0.0 && p.y > top) break;
        const float3 field = CloudField(p, kind);
        if (field.x > 0.0) { t += max(field.x, 0.5 * least); part = 0.0; continue; } // empty: leap to where a cloud can begin
        if (part == 0.0) { part = 0.22; t += part * least * start; continue; }
        const float pace = least * part; part = min(1.0, part * 1.3); ++looked; // the rim, which is what one sees, in small steps
        float crease; const float density = CloudDensity(p, field, kind, t, true, crease);
        [branch] if (density > 0.004) {
            // The cloud towards the sun: two looks nearby for billows that shade each other, the baked sum for all the rest
            float deep = gCloudSun.SampleLevel(gCloudSunSampler, FieldAt(p + sun * 0.42, 32.0), 0.0).x, other;
            const float3 one = p + sun * 0.11, two = p + sun * 0.29; const float3 fieldOne = CloudField(one, kind), fieldTwo = CloudField(two, kind);
            deep += 0.17 * CloudDensity(one, fieldOne, kind, t, false, other) + 0.22 * CloudDensity(two, fieldTwo, kind, t, false, other);
            const float d = 7.5 * deep * min(gClouds.z, 2.0), first = exp(-d), many = 0.46 * exp(-0.26 * d); // light that was thrown about gets further
            const float through = max(first, many * lerp(1.0, 0.35, forward));
            const float powder = lerp(1.0, 0.42 + 0.58 * smoothstep(0.0, 0.7, density * 0.6 + field.y), 1.0 - forward);   // thin rims have thrown little light yet
            const float high = saturate((p.y - (sea ? 2.2 : 0.3)) / (sea ? 3.2 : 6.5));
            const float reachOfSun = wholeSun ? lerp(0.45, 1.0, high) : lerp(0.34, 1.0, smoothstep(0.0, 0.55, high)); // the shadow of the earth climbs up at sunset
            const float open = pow(1.0 - 0.85 * field.y, 0.5) * (0.45 + 0.75 * high) * lerp(1.2, 0.55, smoothstep(0.35, 0.85, crease));
            float3 lit = fill * (1.7 * open) + key * (reachOfSun * through * powder * (0.72 + 1.5 * pow(saturate(ahead), 9.0) * first));
            [branch] if (flash.x > 0.002) { // it lights up from within
                const float2 d = NearestStorm(int(flash.y), p.xz); lit += flash.x * float3(0.80, 0.86, 1.10) * 1.9 * exp(-(dot(d, d) + 0.5 * (p.y - 2.6) * (p.y - 2.6)) / 3.2) * (0.35 + 1.2 * crease);
            }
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
    sky = sky * clouds.w + clouds.rgb;
    [branch] if (kind == kAnvil) sky = StormRain(sky, ray, ShapePlace(gCameraPosition.xyz, kind));
    return sky;
}

// The inside of a deck, for the last metres below it
float3 DeckFog(uint kind) { return ShapeColors(kind).fill * (1.25 * gClouds.w); }
float InDeck(uint kind) { return DeckKind(kind) && gRainGrid.z > 0.5 && gRainGrid.w > 0.5 ? smoothstep(-280.0, 0.0, gCameraPosition.y - gRain.x) * saturate(gClouds.z) * CloudLeft() : 0.0; }

// Thin layers that lie below the camera: x how much they cover, yz nothing. `reach` metres to what stands behind them
float VeilBelow(float3 ray, uint kind, float reach) {
    const float above = gCameraPosition.y - gRain.x; if (above <= 0.0 || ray.y >= -0.002) return 0.0;
    const float t = above / -ray.y; if (t > reach) return 0.0;
    const float2 p = (gCameraPosition.xz + ray.xz * t - float2(1, 0.32) * CloudDrift()) / CloudUnit() * (kind == kAltocumulus ? 5.0 : 1.6);
    const float field = 0.62 * SkyFbm(p + 0.6 * SkyWarp(p)) + (kind == kAltocumulus ? 0.38 * SkyPuffs(p * 1.3) : 0.38 * SkyFbm(p * float2(1.3, 5.2)));
    return 0.82 * CloudMask(smoothstep(0.36, 0.66, field + CloudMore(0.26))) * exp(-t / 90000.0) * smoothstep(0.0, 150.0, above);
}
float VeilDay(uint kind) { return kind == kNacreous ? 0.12 : kind == kDusk ? 0.35 : kind == kCirrostratus ? 1.0 : 0.6; }
float3 AboveVeil(float3 ray, uint kind) {
    const float3 air = ShapeAir(ray, kCoastal) * VeilDay(kind); const float3 sky = ray.y > 0.0 ? HighClouds(air) : lerp(air, 0.6 * air, saturate(-2.0 * ray.y));
    return lerp(sky, float3(0.80, 0.84, 0.90) * (VeilDay(kind) * lerp(0.05, 1.0, Day()) * gClouds.w), VeilBelow(ray, kind, 1.0e7));
}
