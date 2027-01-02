// World space in metres, +Y up. No history or frame index: a paused view stays still.
float WeatherHash(float3 cell) {
    float3 h = frac(cell * float3(0.1031, 0.11369, 0.13787));
    h += dot(h, h.yzx + 19.19);
    return frac((h.x + h.y) * h.z);
}

#include "cloud_shade.hlsli"
#ifndef DVE_CLOUDS_ONLY
#include "rain_shelter.hlsli"
#endif

// How many steps a ray takes through a cloud: the dial, or what the sky was drawn for.
int CloudSteps(int own) { return gClouds.x >= 1.0 ? int(gClouds.x) : own; }

// Dials of the weather (dve/weather_settings.hpp). At their defaults they change nothing.
float CloudDrift() { return gCloudPlace.x; }                      // metres
float CloudUnit() { return gRain.x / gCloudPlace.y; }             // the height a sky was drawn for: clouds higher than that look smaller
float CloudMore(float share) { return gClouds.y * share; }        // added to the shape of a cloud
float CloudLeft() { return saturate(5.0 + 5.0 * gClouds.y); }     // the last clouds fade away
float CloudGrows(float2 p) {                                       // clouds swell and shrink one by one, within minutes
    return gGrow.y <= 0.0 ? 0.0 : 0.13 * gGrow.y * (WeatherNoise(float3(p.x*0.62, gGrow.x/260.0, p.y*0.62)) - 0.5);
}
float CloudMask(float mask) {                                     // of clouds that are painted, not marched
    if (gClouds.z != 1.0) mask = 1.0 - pow(1.0 - saturate(mask), gClouds.z);
    return mask * CloudLeft();
}

// A flatter base and a rounded crown. Wind shear increases toward the crown.
float CloudBody(float3 p) {
    float h = p.y;
    p.xz += float2(16.7, 4.3);
    p.xz -= float2(1,0.32) * (0.001 * (CloudDrift() + 0.16*h * (CloudDrift() - gGrow.z))); // the wind bends them, the seed does not
    float edge = 1.05 * pow(abs(2.0*h - 0.84), 2.0) + 0.21 * saturate(1.0 - 8.0*h);
    return CloudHeap(p) + 0.42*gWeather.z + 0.095*gWeather.w*gWeather.w - 0.635 - edge + CloudMore(0.40);
}

#include "sky_layers.hlsli"

// A layer of heaps, seen from below, from above or from within, over what lies behind it at `reach` metres.
float3 HeapsOver(float3 behind, float3 ray, float2 pixel, float reach) {
    float base = gRain.x - gCameraPosition.y;
    float thickness = 740.0 + 360.0*gWeather.w;
    float dy = (ray.y < 0 ? -1.0 : 1.0) * max(abs(ray.y), 0.0001);
    float2 ends = float2(base, base + thickness) / dy;
    float start = max(0.0, min(ends.x, ends.y));
    float stop = min(min(18000.0, reach), max(ends.x, ends.y));
    if (stop <= start) return behind;

    float3 sun = gSunDirection.xyz;
    float rim = pow(saturate(dot(sun,ray)), 12.0);
    float daylight = smoothstep(-0.15,0.24,sun.y);
    float3 ambient = lerp(float3(0.22,0.30,0.43),float3(0.047,0.067,0.105),gWeather.w);
    float3 direct = float3(1.0,0.94,0.84) * (1.5 + 2.8*rim) * (1.0 - gWeather.w*0.8);
    const int steps = CloudSteps(20);
    float stepM = (stop-start)/steps;
    // Interleave the distant ray samples to break up horizontal bands at grazing angles.
    float jitter = frac(52.982 * frac(dot(pixel, float2(0.06711,0.00584)))) - 0.5;
    float sampleOffset = 0.5 + 0.66*jitter*smoothstep(60.0,300.0,stepM);
    float trans = 1.0;
    float3 light = 0.0;
    [loop] for (int i=0; i<steps && trans>0.015; ++i) {
        float t = start + (i+sampleOffset)*stepM;
        float3 p = (gCameraPosition.xyz + ray*t) * 0.001;
        p.y = (ray.y*t - base)/thickness;
        float body = CloudBody(p);
        if (body < -0.17) continue;
        float3 detail = p*6.2 - CloudDrift()*float3(0.006,0.0004,0.002);
        float erosion = WeatherNoise(detail)*0.18 + WeatherNoise(detail*2.71)*0.105 + WeatherNoise(detail*6.83)*0.055;
        float density = smoothstep(0.0,0.21,body+0.17-erosion)*CloudLeft();
        if (density <= 0.0) continue;
        float3 towardSun = sun * float3(1,1000.0/thickness,1);
        float shadow = max(0.0,CloudBody(p+towardSun*0.16)) + max(0.0,CloudBody(p+towardSun*0.47));
        float3 lit = ambient*(0.35+p.y) + direct*exp(-6.4*shadow-1.65*density);
        float opacity = 1.0-exp(-density*stepM*0.009*gClouds.z);
        light += trans*opacity*lit;
        trans *= 1.0-opacity;
    }
    float haze = exp(-start*0.000071*gRain.w);
    return lerp(behind, behind*trans + light*(gClouds.w*(0.035+0.965*daylight)), haze);
}

float3 DrawnSky(float3 sky, float3 ray, float2 pixel) {
    if (gCameraPosition.w >= 4.0) return LayeredSky(sky, ray, pixel);
    sky = lerp(sky, dot(sky,float3(0.21,0.72,0.07))*float3(0.38,0.46,0.58), gWeather.w);
    sky = HighClouds(sky);
    return HeapsOver(sky, ray, pixel, 18000.0);
}

// The colour of the air near the horizon, sky by sky in the order of WeatherPreset; the first four take the scene's own.
float3 HazeColor(float3 sky) {
    static const float3 air[20] = {
        float3(0.50,0.64,0.82), float3(0.62,0.46,0.34), float3(0.65,0.78,0.83), float3(0.45,0.50,0.54), float3(0.52,0.68,0.88),
        float3(0.16,0.20,0.23), float3(0.10,0.105,0.14), float3(0.22,0.33,0.50), float3(0.21,0.25,0.31), float3(0.22,0.15,0.09),
        float3(0.50,0.30,0.21), float3(0.02,0.045,0.07), float3(0.55,0.36,0.24), float3(0.60,0.42,0.20), float3(0.45,0.55,0.68),
        float3(0.33,0.37,0.41), float3(0.50,0.60,0.66), float3(0.22,0.25,0.28), float3(0.58,0.64,0.69), float3(0.50,0.34,0.24)
    };
    if (gCameraPosition.w < 4.0) return lerp(sky, dot(sky,float3(0.21,0.72,0.07))*float3(0.38,0.46,0.58), gWeather.w);
    float3 color = air[min(int(gCameraPosition.w) - 4, 19)];
    return gCameraPosition.w < kMammatus ? color : color * lerp(0.24, 1.0, smoothstep(-0.13, 0.25, gSunDirection.y));
}

float3 CloudSky(float3 sky, float3 ray, float2 pixel) {
    // Skies composed as one picture have no layer to lift: the picture itself rises.
    uint kind = uint(gCameraPosition.w);
    bool composed = kind>=kAnvil && kind!=kAltocumulus && kind!=kMammatus && kind!=kNimbostratus && kind!=kCirrostratus && !ShapeSky(kind) && !AboveDeck(kind);
    float3 seen = composed && gCloudPlace.y != 1.0 ? normalize(float3(ray.x, ray.y * rsqrt(gCloudPlace.y), ray.z)) : ray;
    LookAbove(seen);
    if ((kind >= 4u && ray.y < 0.0) || kind >= kMammatus) sky = (kind == kCoastal ? float3(0.236, 0.301, 0.385) : HazeColor(sky)) * lerp(1.0, 0.6, saturate(-2.0 * ray.y)); // below the horizon lies haze of the same day
    float3 color = DrawnSky(sky, seen, pixel);
    color = lerp(color, DeckFog(kind), InDeck(kind) * (AboveDeck(kind) ? 0.0 : 1.0));
    // More haze swallows the clouds from the horizon up.
    if (gCloudPlace.z > 0.0) color = lerp(HazeColor(sky), color, exp(-0.05 * gCloudPlace.z / (abs(ray.y) + 0.03)));
    return color;
}

// Clouds between the eye and the scene, for a camera that has risen into them (gRainGrid.w).
float3 CloudsBefore(float3 scene, float3 ray, float distanceM, float2 pixel) {
    const uint kind = uint(gCameraPosition.w);
    if (kind < 4u) return HeapsOver(scene, ray, pixel, distanceM);
    if (kind == kCumulus || kind == kHighlands) return FairOver(scene, ray, kind == kHighlands, pixel, distanceM);
    if (DeckKind(kind) && !AboveDeck(kind)) return lerp(scene, DeckFog(kind), InDeck(kind) * (1.0 - exp(-distanceM / 160.0)));
    if (kind == kCirrus || kind == kDusk || (kind >= kAltocumulus && kind <= kNacreous) || kind == kCirrostratus) return lerp(scene, float3(0.80, 0.84, 0.90) * (VeilDay(kind) * lerp(0.05, 1.0, Day()) * gClouds.w), VeilBelow(ray, kind, distanceM));
    if (!ShapeSky(kind) && !DeckKind(kind)) return scene;
    const float4 clouds = ShapeMarch(ray, distanceM, pixel, kind);
    return scene * clouds.w + clouds.rgb;
}

#ifndef DVE_CLOUDS_ONLY
// Does rain fall through this place, or does something hang over it?
float RainFalls(float3 p) {
    float2 at; float depth, edge; float4 tile;
    if (!RainSpot(p, gRainPlace, gRainFall, gRainGrid.xy, at, depth, tile, edge)) return 1.0;
    return depth <= min(gRainStill.SampleLevel(gRainStillSampler, at, 0.0), gRainMoving.SampleLevel(gRainMovingSampler, at, 0.0)) + 0.0006 ? 1.0 : 0.0;
}

// Drops burst on what they hit: a little crown that jumps up and is gone. Only close by, and on ground that lies open.
float3 RainSplashes(float3 color, float3 p, float distanceM, float up) {
    const float near = 1.0 - smoothstep(5.0, 13.0, distanceM);
    [branch] if (near <= 0.0 || up < 0.72) return color;
    float bright = 0.0;
    [unroll] for (int i=0; i<2; ++i) {
        const float2 q = p.xz/0.13 + 0.37*i, cell = floor(q); const uint2 key = asuint(int2(cell));
        const float turn = gWeather.x*(2.3+0.5*i) + WeatherFace(key.x*31u + key.y*1777u + 97u*i).x, age = frac(turn)*3.6;
        if (age > 1.0) continue;
        const float4 r = WeatherFace(key.x*13u + key.y*911u + uint(floor(turn))*57u + 7u*i); if (r.z > gRain.y) continue;
        const float2 d = (q - cell - 0.25 - 0.5*r.xy)*0.13; const float far = length(d), ring = 0.004 + 0.017*age, wide = 0.0022 + 0.0011*distanceM*0.35;
        const float spokes = 0.55 + 0.45*sin(atan2(d.y,d.x)*7.0 + 20.0*r.w), x = (far-ring)/wide;
        bright += (exp(-x*x)*spokes + 0.8*exp(-far*far/(wide*wide))*saturate(1.0-3.0*age))*(1.0-age)*(1.0-age);
    }
    [branch] if (bright < 0.01) return color;
    const float daylight = lerp(0.08,1.0,smoothstep(-0.15,0.24,gSunDirection.y));
    return lerp(color, float3(0.62,0.70,0.80)*(1.0-0.55*gWeather.w)*daylight, saturate(0.55*bright)*near*RainFalls(p + float3(0,0.05,0)));
}

// Three depth bands. In each, project onto a plane perpendicular to the dominant view
// axis and shear along the wind. A streak spans the distance fallen in one exposure.
float RainBand(float3 p, float fall, float wind, float width, float seed) {
    float2 q = float2(p.x + p.y*wind/fall, p.y + gWeather.x*fall);
    q *= float2(7.0,1.5);
    float3 cell = float3(floor(q),seed);
    float drop = WeatherHash(cell);
    float2 offset = frac(q)-float2(0.15+0.7*WeatherHash(cell+11.0),0.26+0.48*WeatherHash(cell+23.0));
    float len = fall*0.017*1.5*(0.6+drop);
    float streak = saturate(1.0-abs(offset.x)/width)*saturate(1.0-abs(offset.y)/len);
    return streak*step(drop,0.42*gRain.y*gRain.y);
}

float3 RainView(float3 color, float3 ray, float distanceM) {
    float rain = gRain.y;
    float fog = 1.0-exp(-min(distanceM,1500.0)*gRain.z*rain*0.005);
    float daylight = lerp(0.08,1.0,smoothstep(-0.15,0.24,gSunDirection.y));
    float3 veil = float3(0.31,0.39,0.49)*(1.0-0.68*gWeather.w)*daylight;
    color = lerp(color,veil,fog);
    float drops = 0;
    [unroll] for (int i=0; i<3; ++i) {
        float depth = 2.0 + 3.0*i + 1.5*i*i;
        float2 range = depth/max(0.5,abs(ray.zx));
        float2 visible = smoothstep(range-0.5,range,distanceM);
        float3 p = gCameraPosition.xyz + range.x*ray;
        float fall = 5.2+1.15*i;
        float wind = gWeather.y*(0.28+0.04*i);
        float width = 0.047 + 0.059*i;
        float x = RainBand(p,fall,wind,width,i);
        [branch] if (x*visible.x > 0.0) x *= RainFalls(p);
        float3 side = gCameraPosition.xyz + range.y*ray;
        float z = RainBand(side.zyx,fall,wind*0.32,width,i+5);
        [branch] if (z*visible.y > 0.0) z *= RainFalls(side);
        drops += lerp(x*visible.x,z*visible.y,smoothstep(0.32,0.82,abs(ray.x)))/(1.0+i);
    }
    return lerp(color,veil*2.4+0.12*daylight,saturate(drops*0.82));
}
#endif
