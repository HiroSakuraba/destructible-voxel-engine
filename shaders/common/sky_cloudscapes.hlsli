// Matching WeatherPreset IDs in weather_presets.hpp.
static const uint kSunsetTower=14, kSilverTower=15, kCloudSea=16, kGoldenCloudSea=17, kAsperitas=18;

// Coordinates are in units of the feature's projected width. Positive Y
// points down. Z increases away from the viewer.
float CloudEllipse(float3 p, float3 center, float3 radius) {
    return (1-length((p-center)/radius))*min(radius.x,min(radius.y,radius.z));
}

float CloudscapeBody(float3 p, uint kind) {
    float d;
    if (kind==kSunsetTower) {
        d = CloudEllipse(p,float3(0.44,0.315,0.56),float3(0.15,0.215,0.20));
        d = max(d,CloudEllipse(p,float3(0.55,0.39,0.47),float3(0.091,0.22,0.18)));
        d = max(d,CloudEllipse(p,float3(0.62,0.56,0.51),float3(0.19,0.135,0.20)));
        d = max(d,CloudEllipse(p,float3(0.39,0.73,0.38),float3(0.25,0.18,0.17)));
        d = max(d,CloudEllipse(p,float3(0.45,0.89,0.23),float3(0.6,0.122,0.15)));
    } else if (kind==kSilverTower) {
        d = CloudEllipse(p,float3(0.68,0.245,0.56),float3(0.213,0.17,0.18));
        d = max(d,CloudEllipse(p,float3(0.93,0.35,0.54),float3(0.21,0.37,0.20)));
        d = max(d,CloudEllipse(p,float3(0.63,0.455,0.49),float3(0.224,0.21,0.17)));
        d = max(d,CloudEllipse(p,float3(0.535,0.66,0.39),float3(0.27,0.21,0.18)));
        d = max(d,CloudEllipse(p,float3(0.81,0.85,0.28),float3(0.53,0.15,0.13)));
        d = max(d,CloudEllipse(p,float3(0.23,0.90,0.36),float3(0.31,0.10,0.15)));
    } else {
        bool gold = kind==kGoldenCloudSea;
        d = CloudEllipse(p,float3(0.11,0.88,0.18),float3(0.28,0.32,0.16));
        d = max(d,CloudEllipse(p,float3(0.91,0.85,0.21),float3(0.23,0.27,0.18)));
        d = max(d,CloudEllipse(p,float3(0.35,0.71,0.50),float3(0.24,0.19,0.19)));
        d = max(d,CloudEllipse(p,float3(0.68,0.63,0.65),float3(0.14,0.14,0.15)));
        if (gold) {
            d = max(d,CloudEllipse(p,float3(0.59,0.24,0.73),float3(0.29,0.17,0.15)));
            d = max(d,CloudEllipse(p,float3(0.99,0.61,0.35),float3(0.25,0.31,0.19)));
        }
    }
    return d;
}

float CloudscapeDensity(float3 p, uint kind, float wind) {
    float d = CloudscapeBody(p,kind);
    if (d < -0.09-CloudMore(0.075)) return 0;
    float3 q = p+float3(wind,0,0);
    if (kind==kCloudSea || kind==kGoldenCloudSea) q.y *= 1.78;
    float billow = WeatherNoise(q*21.3);
    float lobes = WeatherNoise(q*9.6+1.6*billow);
    float fine = WeatherNoise(q*53.7);
    d += 0.117*(lobes-0.47)+0.053*(billow-0.52)+0.023*(fine-0.47)+CloudMore(0.075);
    return smoothstep(-0.012,0.040,d)*CloudLeft();
}

float3 WaveCeiling(float2 p, float wind) {
    float2 q = p+0.17*SkyWarp(p*3.4+wind);
    float curl = q.y+0.53*q.x+0.12*sin(q.x*9.3)-0.084*sin(q.y*10.0);
    float ripples = SkyFbm(float2(q.x*5.3,curl*21.0));
    float ridges = pow(0.5+0.5*sin(curl*38+5.7*SkyFbm(q*4.2)),6);
    float depth = SkyFbm(q*3.2+8.1);
    float raggedBase = 0.82-0.15*p.x+0.08*(SkyFbm(q*8.2)-0.5);
    float cloud = (1-smoothstep(raggedBase-0.02,raggedBase+0.014,p.y))*CloudDeck(p*4.0+wind);
    float3 blue = lerp(float3(0.16,0.32,0.61),float3(0.41,0.58,0.79),p.y);
    blue = HighClouds(blue);
    float3 dark = lerp(float3(0.019,0.017,0.019),float3(0.22,0.139,0.13),saturate(depth-0.29+0.49*p.y));
    float rim = 0.12+0.78*smoothstep(0.08,0.82,p.y)+0.25*p.x;
    dark += float3(1.39,0.53,0.24)*rim*(0.42*ridges+0.65*pow(ripples,3));
    dark += float3(1.06,0.55,0.29)*exp(-36*abs(p.y-raggedBase));
    return lerp(blue,dark*gClouds.w,cloud);
}

float3 CloudscapeSky(float3 sky, float3 ray, float2 pixel, uint kind) {
    bool sea = kind==kCloudSea || kind==kGoldenCloudSea;
    bool silver = kind==kSilverTower;
    bool gold = kind==kGoldenCloudSea;
    float tilt = kind==kSunsetTower ? 0.30 : silver ? 0.49 : sea ? -0.06 : 0.40;
    float2 axis = normalize(float2(tilt,-1));
    float facing = dot(ray.yz,axis);
    [branch] if (facing<0.78) sky = HighClouds(sky);
    if (facing<0.40) return sky;
    float aspect = kind==kSunsetTower ? 0.56 : silver ? 1.0 : sea ? 1.78 : 0.75;
    float2 p = 0.5+float2(ray.x,-dot(ray.yz,float2(-axis.y,axis.x)))/(1.38*facing*float2(1,aspect));
    p += float2(gCameraPosition.x,-gCameraPosition.y)*0.24/CloudUnit();
    float wind = CloudDrift()/CloudUnit();
    if (kind==kAsperitas) return lerp(sky,WaveCeiling(p,wind),smoothstep(0.40,0.78,facing));

    float h = saturate(p.y);
    float3 air = lerp(float3(0.022,0.056,0.103),float3(0.61,0.30,0.16),smoothstep(0.20,0.86,h));
    if (silver) air = lerp(float3(0.001,0.0025,0.009),float3(0.007,0.033,0.063),h*h);
    if (sea) {
        air = lerp(gold ? float3(0.060,0.12,0.15) : float3(0.044,0.061,0.142),
                   gold ? float3(0.77,0.47,0.16) : float3(0.79,0.45,0.24),SkyGlow(p,float2(gold ? 0.29 : 0.83,0.48),float2(0.72,0.24)));
        float upper = SkyLobe(p,float2(0.03,0.26),float2(0.39,0.13));
        upper = max(upper,SkyLobe(p,float2(0.94,0.29),float2(0.39,0.12)));
        air = lerp(air,float3(0.22,0.16,0.178)*gClouds.w,CloudMask(smoothstep(-0.025,0.025,upper+0.085*SkyWarp(p*18+wind).x+CloudMore(0.12))));
        float streak = SkyFbm(float2(p.x*5.9,(p.y+0.14*p.x)*39.0)+wind);
        air += float3(0.42,0.20,0.14)*CloudLeft()*smoothstep(0.48,0.73,streak)*SkyGlow(p,float2(0.50,0.29),float2(0.72,0.23));
        air *= 1-0.91*smoothstep(0.46,0.98,p.y);
    }
    if (kind==kSunsetTower) {
        float trail = (p.y-0.18+0.23*(p.x-0.51))*14;
        float ice = exp(-trail*trail)*smoothstep(0.46,0.94,p.x)*SkyFbm(p*float2(5,27)+wind);
        air += ice*float3(0.65,0.23,0.19)*CloudLeft();
    }

    air = HighClouds(air);

    float3 sun = normalize(float3(gold ? -0.67 : 0.74,-0.53,sea || !silver ? 0.71 : -0.16));
    float3 key = silver ? float3(1.54,1.62,1.72) : (gold ? float3(3.6,1.94,0.68) : float3(2.99,1.09,0.65));
    float3 fill = silver ? float3(0.092,0.125,0.169) : float3(0.065,0.047,0.075);
    float phase = 0.5+0.43*(WeatherHash(float3(pixel,3))-0.5);
    float trans = 1;
    float3 light = 0;
    const int steps = CloudSteps(76);
    [loop] for (int i=0;i<steps && trans>0.012;++i) {
        float z = (i+phase)/steps;
        float2 offset = (p-0.5)*(0.13*(z-0.5));
        float3 q = float3(p+offset,z);
        float density = CloudscapeDensity(q,kind,wind);
        if (density<=0.001) continue;
        float shadow = 0.55*CloudscapeDensity(q+sun*0.028,kind,wind)
                     + 0.86*CloudscapeDensity(q+sun*0.072,kind,wind)
                     + 1.19*CloudscapeDensity(q+sun*0.155,kind,wind)
                     + 0.74*CloudscapeDensity(q+sun*0.29,kind,wind);
        float opacity = 1-exp(-density*45.0*gClouds.z/steps);
        float3 ambient = fill*(0.83+0.67*(1-h)+0.40*WeatherNoise(q*7));
        float3 scattering = key*exp(-2.04*shadow)*(0.49+0.31*(1-density));
        float reach = silver ? lerp(1.0,0.20,smoothstep(0.45,1.08,p.y)) :
                      (sea ? lerp(1.0,0.31,smoothstep(0.59,1.04,p.y)) : 1.0);
        light += trans*opacity*(ambient+scattering)*reach;
        trans *= 1-opacity;
    }
    float3 color = air*trans+light*gClouds.w;
    if (kind==kSunsetTower) {
        // Thin layers seen in profile crossing the front of the tower.
        float sheet = SkyGlow(p,float2(0.12,0.436),float2(0.26,0.022));
        sheet += SkyGlow(p,float2(0.81,0.647),float2(0.15,0.016));
        color = lerp(color,float3(0.061,0.037,0.052),saturate(sheet)*0.82*CloudLeft());
    }
    return lerp(sky,color,smoothstep(0.40,0.78,facing));
}
