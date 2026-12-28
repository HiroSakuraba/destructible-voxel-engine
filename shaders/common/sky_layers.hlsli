// WeatherPreset IDs shared with dve/rtp/weather_presets.hpp.
static const uint kCirrus = 4, kDusk = 5, kHighlands = 6, kCoastal = 7, kCumulus = 8;

float SkyFbm(float2 p) {
    float sum = 0.0, weight = 0.49;
    [loop] for (int i=0; i<6; ++i) {
        sum += weight*SkyNoise(p);
        p = float2(1.68*p.x-1.21*p.y,1.21*p.x+1.68*p.y)+13.2;
        weight *= 0.52;
    }
    return sum;
}

#include "sky_high.hlsli"

// Where a closed deck still covers the sky; with less cover it breaks open, with less density the sky shines through.
float CloudDeck(float2 p) {
    float solid = min(gClouds.z, 1.0);
    if (gClouds.y >= 0.0) return solid;
    return solid * smoothstep(-0.05, 0.05, SkyFbm(p + 31.7) - lerp(0.20, 0.80, -gClouds.y)) * CloudLeft();
}
float3 OpenSky(float h) {
    float3 sky = lerp(float3(0.40,0.52,0.66), float3(0.07,0.17,0.38), smoothstep(0.0,0.6,h));
    [branch] if (gClouds.y < 0.0 || gClouds.z < 1.0) sky = HighClouds(sky); // a deck that is closed hides them
    return sky;
}

// Mares' tails: ice falls out of small tufts and is drawn out into long combed fibres, which bend where the wind changes on
// their way down. `turn` is the way they point, so that two layers cross each other. 0 none .. 1 white.
float MaresTails(float2 p, float2 turn, float fine) {
    float2 q = float2(dot(p,turn),dot(p,float2(-turn.y,turn.x)));
    float2 bend = float2(SkyFbm(q*0.62+3.1),SkyFbm(q*float2(0.55,0.8)+8.7))-0.5;
    q += bend*float2(0.55,0.95);
    float where = SkyFbm(q*float2(0.36,0.80)+5.3)+0.30*(SkyNoise(q*0.27+41.0)-0.5);
    float patch = smoothstep(0.47,0.72,where+CloudMore(0.24));
    [branch] if (patch<=0.0) return 0.0;
    float2 curl = float2(SkyFbm(q*2.1+1.7),SkyFbm(q*2.3+6.1))-0.5;
    float2 r = q+curl*float2(0.16,0.11);
    float comb = lerp(0.49,SkyFbm(r*float2(1.1,8.5)),lerp(0.55,1.0,fine)), hair = lerp(0.49,SkyFbm(r*float2(3.1,30.0)+4.4),fine), body = SkyFbm(r*float2(1.6,3.4)+19.0);
    float streak = smoothstep(0.34,0.70,0.66*comb+0.34*hair);
    return patch*saturate(0.16*body+streak*(0.30+1.05*smoothstep(0.36,0.72,body)));
}

float3 IceSky(float3 ray, float2 p) {
    float h = max(ray.y,0.0), fine = smoothstep(0.07,0.32,h);
    float3 sky = HighClouds(lerp(float3(0.50,0.64,0.82),float3(0.035,0.125,0.36),1.0-exp(-5.2*h)));
    float near = MaresTails(p*0.92,float2(0.83,0.56),fine), far = MaresTails(p*0.70+17.3,float2(0.97,-0.24),fine);
    float ice = 1.0-(1.0-0.92*near)*(1.0-0.45*far);
    float3 white = float3(0.88,0.94,1.02)*(0.90+0.85*pow(saturate(dot(ray,gSunDirection.xyz)),9.0));
    return lerp(sky,white*gClouds.w,CloudMask(ice)*smoothstep(0.0,0.15,h));
}

float3 EveningSky(float3 ray, float2 p) {
    float2 towardSun = gSunDirection.xz/max(length(gSunDirection.xz),0.001);
    float d = length(ray.xz-towardSun);
    float h = max(ray.y,0.0);
    float glow = exp(-5.0*d*d-8.0*h);
    float3 sky = lerp(float3(0.15,0.22,0.37),float3(0.028,0.059,0.128),smoothstep(0.06,0.47,h));
    sky += float3(1.12,0.72,0.24)*glow + float3(3.2,0.26,0.00)*exp(-47*d*d-20*h);
    sky.gb *= 1.0 - float2(0.59,0.98)*exp(-18*d*d-14*h);
    sky += float3(0.42,0.41,0.37)*exp(-10*d*d-80*(h-0.19)*(h-0.19));
    sky = HighClouds(sky);
    float high = SkyFbm(p*float2(1.15,0.73)+6)+0.29*(SkyFbm(p*4.1)-0.5);
    float3 middle = lerp(float3(0.102,0.145,0.24),float3(0.23,0.19,0.21),glow);
    sky = lerp(sky,middle*gClouds.w,CloudMask(smoothstep(0.435,0.64,high+CloudMore(0.22))*0.85));
    float low = SkyFbm(p*0.53+12.7);
    float cover = low + 0.76*h - 0.30*exp(-20*d*d-2.0*h);
    float3 base = lerp(float3(0.026,0.044,0.090),float3(0.14,0.2,0.33),saturate(1.29-1.65*low));
    return lerp(sky,base*gClouds.w,CloudMask(smoothstep(0.54,0.66,cover+CloudMore(0.28))*smoothstep(0.04,0.21,h)));
}

float3 MarineSky(float h, float2 p) {
    float banks = SkyFbm(p*float2(0.21,0.35)+4.35);
    float rough = SkyFbm(p*float2(0.61,1.3));
    float level = 0.27*banks+0.21*rough+0.17*SkyFbm(3*p)+0.14*SkyFbm(p*0.08)+0.42*smoothstep(0.045,0.25,h);
    float3 sheet = lerp(float3(0.14,0.187,0.27),float3(0.53,0.58,0.64),saturate(level*1.46-0.47));
    return lerp(float3(0.236,0.301,0.385),lerp(OpenSky(h),sheet*gClouds.w,CloudDeck(p*1.1)),smoothstep(0.028,0.084,h));
}

// The same clouds as those of FairSky, for a camera that is above their base: over what lies behind them at `reach` metres.
float3 FairOver(float3 behind, float3 ray, bool hills, float2 pixel, float reach) {
    const float scale = hills ? 0.64 : 1.12, thick = (hills ? 0.34 : 0.55) * CloudUnit(), rise = gRain.x - gCameraPosition.y;
    const float2 anchor = hills ? float2(35.55,23.5) : float2(90.28,42.2), ends = float2(rise, rise + thick) / ((ray.y < 0.0 ? -1.0 : 1.0) * max(abs(ray.y), 1.0e-4));
    const float start = max(0.0, min(ends.x, ends.y)), stop = min(min(26000.0, reach), max(ends.x, ends.y));
    if (stop <= start) return behind;
    const float cover = 0.011 + 0.44*gWeather.z + (hills ? 0.046 : -0.008) + CloudMore(0.26);
    const float3 base = hills ? float3(0.213,0.298,0.476) : float3(0.225,0.278,0.425), sun = normalize(float3(gSunDirection.x,0.9,gSunDirection.z));
    float3 light = 0.0; float trans = 1.0; const int steps = CloudSteps(72); const float jitter = 0.5 + 0.69*(WeatherHash(float3(pixel,0.75))-0.5);
    [loop] for (int i=0; i<steps && trans>0.014; ++i) {
        // Short steps before the eye, long ones far off
        const float2 part = float2(i + jitter, i + 1.0) / steps, near = float2(part.x * part.x, (2.0 * part.x) / steps);
        const float t = start + (stop - start) * near.x, stride = (stop - start) * near.y; const float3 world = gCameraPosition.xyz + ray*t;
        const float altitude = (world.y - gRain.x) / thick; const float2 xz = (world.xz - float2(1,0.32)*CloudDrift()) / CloudUnit() * scale + anchor;
        const float3 q = float3(xz.x, altitude, xz.y); const float d = Thermal(q, cover + CloudGrows(xz));
        if (d < -0.131 || altitude < 0.0 || altitude > 1.0) continue;
        const float spacing = stride / CloudUnit() * scale;
        const float fine = 0.155*WeatherNoise(q*6.12) + 0.09*lerp(WeatherNoise(q*14.76),0.5,smoothstep(0.75,2.0,spacing*14.76)) + 0.043*lerp(WeatherNoise(q*39.9),0.5,smoothstep(1.0,3.0,spacing*39.9));
        const float density = smoothstep(0.0,0.135,d+0.131-fine)*CloudLeft();
        if (density < 0.001) continue;
        const float shadow = max(0.0,Thermal(q+sun*0.18,cover)) + max(0.0,Thermal(q+sun*0.39,cover)), haze = exp(-t*0.00006);
        const float3 lit = base*(0.72+altitude+2.3*(fine-0.14)) + float3(2.9,2.84,2.72)*exp(-12*shadow-1.76*density+3.0*(fine-0.14));
        const float opacity = 1-exp(-density*9.0*gClouds.z*stride/thick);
        light += trans*opacity*lerp(hills ? float3(0.65,0.78,0.83) : float3(0.52,0.68,0.88), lit*gClouds.w, haze); trans *= 1-opacity;
    }
    return behind*trans + light;
}

float3 FairAir(float h, bool hills) {
    const float3 horizon = hills ? float3(0.65,0.78,0.83) : float3(0.52,0.68,0.88), zenith = hills ? float3(0.12,0.21,0.41) : float3(0.018,0.103,0.357);
    return lerp(horizon,zenith,1.0-exp(-9.8*h));
}

float3 FairSky(float3 ray, float2 p, bool hills, float2 pixel) {
    float h = max(0.0,ray.y);
    float3 horizon = hills ? float3(0.65,0.78,0.83) : float3(0.52,0.68,0.88);
    float3 zenith = hills ? float3(0.12,0.21,0.41) : float3(0.018,0.103,0.357);
    float3 sky = lerp(horizon,zenith,1.0-exp(-9.8*h));
    float veil = SkyFbm(p*0.65+22.4);
    sky += smoothstep(0.50,0.74,veil)*0.083*CloudLeft();
    if (h<0.012) return sky;
    sky = HighClouds(sky);
    // Fragments of a higher deck show through gaps in the nearer layer.
    float high = SkyFbm(p*0.57+2.44) + 0.25*SkyFbm(p*2.7);
    float3 upper = lerp(float3(0.46,0.54,0.63),float3(1.26,1.24,1.19),veil);
    sky = lerp(sky,upper*gClouds.w,CloudLeft()*smoothstep(0.70,0.85,high+CloudMore(0.20))*smoothstep(0.014,0.105,h)*(hills ? 0.7 : 0.48));
    float scale = hills ? 0.64 : 1.12;
    float2 anchor = hills ? float2(35.55,23.5) : float2(90.28,42.2);
    float2 dir = ray.xz * rsqrt(h*h+0.003);
    float2 drift = dir * scale * (hills ? 0.34 : 0.55);
    float cover = 0.011 + 0.44*gWeather.z + (hills ? 0.046 : -0.008) + CloudMore(0.26) + CloudGrows(p*scale+anchor);
    float3 base = hills ? float3(0.213,0.298,0.476) : float3(0.225,0.278,0.425);
    float3 transLight = 0;
    float trans = 1;
    // Interleave sample depths and fade out fine erosion once the step spans
    // more than a noise cell. This removes stacked horizontal edges near the horizon.
    const int steps = CloudSteps(48);
    float jitter = 0.5 + 0.69*(WeatherHash(float3(pixel,0.75))-0.5);
    float spacing = sqrt(1.0+dot(drift,drift))/steps;
    float3 sun = normalize(float3(gSunDirection.x,0.9,gSunDirection.z));
    [loop] for (int i=0; i<steps && trans>0.014; ++i) {
        float altitude = (i+jitter)/steps;
        float2 xz = p*scale + drift*altitude + anchor;
        float3 q = float3(xz.x,altitude,xz.y);
        float d = Thermal(q,cover);
        if (d < -0.131) continue;
        float fine = 0.155*WeatherNoise(q*6.12)
                   + 0.09*lerp(WeatherNoise(q*14.76),0.5,smoothstep(0.75,2.0,spacing*14.76))
                   + 0.043*lerp(WeatherNoise(q*39.9),0.5,smoothstep(1.0,3.0,spacing*39.9));
        float density = smoothstep(0.0,0.135,d+0.131-fine)*CloudLeft();
        if (density < 0.001) continue;
        float shadow = max(0.0,Thermal(q+sun*0.18,cover)) + max(0.0,Thermal(q+sun*0.39,cover));
        float3 light = base*(0.72+altitude+2.3*(fine-0.14)) + float3(2.9,2.84,2.72)*exp(-12*shadow-1.76*density+3.0*(fine-0.14));
        float opacity = 1-exp(-density*9.0*gClouds.z/(steps*max(h,0.19)));
        transLight += trans*opacity*light;
        trans *= 1-opacity;
    }
    float rim = smoothstep(0.35,0.76,veil);
    transLight *= (0.81 + 0.43*rim)*gClouds.w;
    return lerp(sky,sky*trans+transLight,smoothstep(0.012,0.125,h));
}

#include "sky_formations.hlsli"
#include "sky_cloudscapes.hlsli"
#include "sky_weather_types.hlsli"
#include "sky_shapes.hlsli"

float3 LayeredSky(float3 sky, float3 ray, float2 pixel) {
    uint kind = uint(gCameraPosition.w);
    [branch] if (ShapeSky(kind) || AboveDeck(kind)) return ShapeCloudSky(ray,pixel,kind);
    [branch] if (gCameraPosition.y>gRain.x && (kind==kCirrus || kind==kDusk || (kind>=kAltocumulus && kind<=kNacreous) || kind==kCirrostratus)) return AboveVeil(ray,kind);
    if (kind>=kMammatus && kind<=kVirga) return WeatherTypeSky(sky,ray,kind);
    if (kind>=kSunsetTower && kind<=kAsperitas) return CloudscapeSky(sky,ray,pixel,kind);
    float height = gRain.x-gCameraPosition.y;
    [branch] if (height<=0 && (kind==kCumulus || kind==kHighlands)) return FairOver(HighClouds(FairAir(max(ray.y,0.0),kind==kHighlands)),ray,kind==kHighlands,pixel,26000.0);
    if (height<=0 || ray.y<=-0.06) return sky;
    // Approximate curvature keeps the horizon finite and filters distant noise.
    float slope = 0.5*(abs(ray.y)+sqrt(ray.y*ray.y+0.004));
    float2 p = (gCameraPosition.xz + ray.xz*(height/slope)
               - float2(1,0.32)*CloudDrift())/CloudUnit();
    float3 result;
    if (kind==kCirrus) result = IceSky(ray,p);
    else if (kind==kDusk) result = EveningSky(ray,p);
    else if (kind==kCoastal) result = MarineSky(ray.y,p);
    else if (kind==kCumulus || kind==kHighlands) result = FairSky(ray,p,kind==kHighlands,pixel);
    else if (kind>=kAnvil && kind<=kNacreous) result = FormationSky(ray,p,kind);
    else return sky;
    return lerp(sky,result,smoothstep(-0.06,0.0,ray.y)*smoothstep(0,150,height));
}
