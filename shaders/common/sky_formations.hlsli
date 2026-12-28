// Sky formations in a tangent plane about a world-space bearing. The units
// below are fractions of a 1.5-wide plane at unit distance from its origin.
static const uint kAnvil=9, kLightning=10, kAltocumulus=11, kIridescent=12, kNacreous=13;

float SkyLobe(float2 p, float2 center, float2 radius) {
    return (1.0-length((p-center)/radius))*min(radius.x,radius.y);
}

float SkyGlow(float2 p, float2 center, float2 radius) {
    float2 v = (p-center)/radius;
    return exp(-dot(v,v));
}

float2 SkyWarp(float2 p) {
    return float2(SkyFbm(p),SkyFbm(p+7.25))-0.5;
}

// Distance to overlapping, irregularly spaced cloudlets. Rounded cores and
// a finer turbulent boundary give the updrafts their scalloped edges.
float SkyPuffs(float2 p) {
    float2 cell = floor(p);
    float2 local = frac(p);
    float nearest = 2.0;
    [loop] for (int y=-1;y<=1;++y) {
        [loop] for (int x=-1;x<=1;++x) {
            float2 offset = float2(x,y);
            uint2 key = asuint(int2(cell+offset));
            float4 random = WeatherFace(key.x*13u+key.y*197u);
            float2 delta = local-offset-0.13-0.74*random.xy;
            nearest = min(nearest,length(delta)+0.29*random.z);
        }
    }
    return saturate(1.0-nearest);
}

// Keep each channel fixed during a flash. Noise is pinned at its ends, so
// branches remain attached as successive strokes travel down the same path.
float2 BoltPath(float2 start, float2 end, float t, float seed) {
    float2 axis = end-start;
    float2 q = float2(3*t,seed);
    float bend = SkyFbm(q) - 0.5 + 0.17*(SkyFbm(q*13.5)-0.5);
    return lerp(start,end,t)+float2(-axis.y,axis.x)*(bend*0.50*sin(3.14159*t));
}

float Channel(float2 p, float2 a, float2 b, float seed, float width) {
    float2 axis = b-a;
    float t = saturate(dot(p-a,axis)/dot(axis,axis));
    float d = length(p-BoltPath(a,b,t,seed))/width;
    return exp(-d*d)+0.12*exp(-0.26*d);
}

float Forks(float2 p, float2 a, float2 b, float seed) {
    if (any(abs(p-0.5*(a+b))>0.5*abs(b-a)+0.135)) return 0.0;
    float energy = Channel(p,a,b,seed,0.00085);
    [loop] for (int i=0; i<8; ++i) {
        float k = seed+float(i);
        float t = 0.11+0.091*i+0.068*frac(7.64*k);
        float2 root = BoltPath(a,b,t,seed);
        float2 axis = b-a;
        float side = (i%2==0 ? 1 : -1)*(0.1+0.21*frac(k*0.635));
        float2 tip = root + axis*(0.17+0.24*frac(k*0.762)) + float2(axis.y,-axis.x)*side;
        if (all(abs(p-0.5*(root+tip)) < 0.5*abs(tip-root)+0.022)) {
            energy += 0.104*Channel(p,root,tip,k+4.2,0.00039);
            float2 node = BoltPath(root,tip,0.44,k+4.2);
            energy += 0.046*Channel(p,node,node+axis*0.14,k+1.1,0.00032);
        }
    }
    return energy;
}

float3 ElectricSky(float2 p, float2 drift, float flash, float seed) {
    float2 q = p+drift;
    float rain = SkyFbm(q*float2(43,5));
    float3 sky = float3(0.047,0.052,0.076)*(0.91+0.19*rain);
    float mist = SkyGlow(p,float2(0.48,0.31),float2(0.16,0.34));
    sky += float3(0.118,0.124,0.164)*mist*(0.45+0.55*flash);
    float2 v = q*float2(5,9);
    float2 ripple = SkyWarp(v);
    float swell = SkyFbm(v*0.53+0.75*ripple);
    float ridge = abs(SkyFbm(v*float2(1.4,3.3)+ripple*2.7)-0.5);
    float base = 0.194+0.23*(swell-0.5)+0.035*sin(p.x*13.0);
    float lid = 1-smoothstep(base-0.028,base+0.023,p.y+0.097*ripple.x);
    float ribs = SkyFbm(v*float2(1.7,3.1)+3.3*ripple);
    float3 ceiling = float3(0.039,0.051,0.092)*(0.68+0.71*swell+0.52*ripple.x-1.32*ridge+1.7*(ribs-0.5));
    float breakLight = SkyGlow(p,float2(0.86,0.057),float2(0.06,0.067));
    ceiling += float3(0.19,0.21,0.29)*breakLight*saturate(2.8*swell+1.3*ripple.y-1.0);
    sky = lerp(sky,max(0.008,ceiling)*gClouds.w,lid*CloudDeck(q*float2(4,7)));
    float2 a = float2(0.585,0.232), b = float2(0.38,0.18);
    float halo = SkyGlow(p,a,float2(0.11,0.074)) + 0.48*SkyGlow(p,b,float2(0.042,0.103));
    float2 shaft = p-float2(0.38+0.22*(p.y-0.18),0.35);
    halo += 0.53*SkyGlow(shaft,0.0,float2(0.032,0.131));
    float arcs = 0;
    if (flash>0.001) {
        float2 node = BoltPath(a,float2(0.485,0.497),0.32,seed+8.3);
        // (source, endpoint), with a shared origin for the two ground strikes.
        float4 paths[6] = {
            float4(a,0.485,0.497), float4(a,0.677,0.501), float4(b,0.425,0.45),
            float4(0.32,0.204,0.158,0.34), float4(0.729,0.218,0.91,0.31), float4(node,0.578,0.493)
        };
        const float offsets[6] = {8.3,23.4,12.1,18.4,13.1,31.4};
        const float power[6] = {1.0,0.74,0.34,0.174,0.135,0.28};
        [loop] for (int j=0; j<6; ++j)
            arcs += power[j]*Forks(p,paths[j].xy,paths[j].zw,seed+offsets[j]);
    }
    return sky + flash*float3(0.77,0.83,1.0)*(arcs*3.8+halo*0.43*(0.92+0.15*rain)+1.1*SkyGlow(p,a,0.024));
}

float3 AnvilSky(float2 p, float2 drift, float flash, float seed) {
    float2 v = p+drift;
    float2 warp = SkyWarp(v*6.0);
    float2 q = p+0.107*warp+0.016*SkyWarp(v*39);
    float billows = SkyFbm(q*float2(26,14)+drift*16);
    float clump = SkyPuffs(v*8.5+warp*0.98);
    float buds = SkyPuffs(v*29.0+warp*1.25);
    float bubbles = 0.52*clump+0.27*buds+0.21*billows;
    float3 sky = float3(0.088,0.131,0.177)*(0.87+0.53*warp.y);
    sky += float3(0.103,0.12,0.106)*SkyGlow(p,float2(0.01,0.36),float2(0.37,0.27));
    sky = HighClouds(sky);
    float body = max(SkyLobe(q,float2(0.53,0.207),float2(0.37,0.14)),
                     SkyLobe(q,float2(0.75,0.3),float2(0.58,0.157)));
    body = max(body,SkyLobe(q,float2(0.413,0.32),float2(0.21,0.164)));
    body += (bubbles-0.39)*0.064+CloudMore(0.10);
    float lit = SkyGlow(p,float2(0.295,0.182),float2(0.144,0.106));
    float fleck = SkyFbm(v*float2(53,19)+warp*3);
    float shade = saturate(0.82-0.94*p.x+0.49*warp.x+0.44*(bubbles-0.5)+0.34*(billows-0.5));
    float3 bank = lerp(float3(0.046,0.072,0.11),float3(0.22,0.263,0.29),shade);
    bank += lit*float3(0.59,0.57,0.47)*(0.13+1.16*smoothstep(0.25,0.73,0.53*bubbles+0.47*billows+0.39*(fleck-0.5)+0.42*warp.y));
    bank *= 0.84+0.29*smoothstep(0.12,0.57,bubbles+0.72*warp.x);
    sky = lerp(sky,bank*gClouds.w,CloudMask(smoothstep(-0.009,0.008,body)));
    float curtain = smoothstep(0.33,0.447,p.y)*smoothstep(0.16,0.55,p.x);
    sky = lerp(sky,float3(0.049,0.075,0.103),curtain*CloudLeft());
    float2 foot = float2(0.548,0.554);
    float bolt = Channel(p,float2(0.549,0.46),foot,seed+13,0.0017);
    float flare = SkyGlow(p,float2(0.54,0.49),float2(0.081,0.037));
    sky += flash*(float3(1,0.45,0.15)*bolt+float3(0.44,0.113,0.029)*flare);
    float base = max(SkyLobe(q,float2(0.18,0.441),float2(0.305,0.067)),
                     SkyLobe(q,float2(0.48,0.428),float2(0.42,0.044)));
    base += 0.049*(clump-0.46)*(1-smoothstep(0.36,0.47,p.y))+CloudMore(0.05);
    float3 shelf = lerp(float3(0.022,0.034,0.048),float3(0.177,0.222,0.256),
                        saturate(0.44+(0.436-p.y)*7.4 + 0.63*warp.x+0.27*(billows-0.5)+0.53*(bubbles-0.5)));
    return lerp(sky,shelf*gClouds.w,CloudMask(smoothstep(-0.009,0.004,base)));
}

// Small cloudlets in two broken sheets, more tightly packed down toward the horizon.
float3 MackerelSky(float3 ray, float2 p) {
    float2 q = p*5.9 + 0.41*SkyWarp(p*3.5);
    // Far away the cloudlets are smaller than a pixel, and only their mean is seen
    float crisp = smoothstep(0.05,0.34,ray.y), small = smoothstep(0.17,0.52,ray.y);
    float fine = lerp(0.5,SkyFbm(p*23),small);
    float tuft = SkyFbm(q*2.7) + 0.32*(fine-0.5);
    float deck = SkyFbm(q*0.46+2.4);
    float field = 0.25*tuft+0.28*deck+0.31*lerp(0.46,SkyPuffs(q*1.27+0.73*SkyWarp(q*1.6)),crisp) + 0.16*lerp(0.46,SkyPuffs(q*2.9),small);
    float shade = CloudMask(smoothstep(0.318,0.69,field+CloudMore(0.26)));
    float h = saturate(ray.y), far = 1.0-smoothstep(0.04,0.33,h);
    shade = lerp(shade,0.45*CloudMask(1.0),far); // the farthest run together into an even veil
    float3 sky = lerp(float3(0.086,0.17,0.377),float3(0.012,0.031,0.09),h*h);
    sky = HighClouds(sky);
    float light = SkyGlow(ray.xy,float2(-0.36,0.91),float2(0.29,0.19));
    float3 cloud = lerp(float3(0.17,0.278,0.51),float3(0.062,0.105,0.212),h*h);
    cloud += float3(0.48,0.52,0.64)*light*shade + 0.09*lerp(tuft,0.5,far);
    return lerp(lerp(sky,cloud*gClouds.w,shade),float3(0.22,0.33,0.50),0.75*exp(-13.0*h));
}

float3 Prism(float phase) {
    // Broad, overlapping spectral bands in linear light.
    float3 x = (phase-float3(0.305,0.49,0.707))/float3(0.204,0.211,0.103);
    return exp(-x*x);
}

// vivid: 1 near the sun, where thin cloud splits its light into colours; 0 the same weather elsewhere
float3 IridescentSky(float2 p, float2 drift, float vivid) {
    float2 v = p+drift;
    float2 warp = SkyWarp(v*4.9);
    float2 q = p+0.086*warp+0.016*SkyWarp(v*35);
    float fog = SkyFbm(v*3.5);
    float3 sky = lerp(float3(0.032,0.06,0.102),float3(0.193,0.236,0.295),pow(saturate(p.y),3.5));
    sky = HighClouds(sky*(0.73+0.51*fog));
    float high = SkyFbm(q*4.0+9.1);
    sky += float3(0.108,0.134,0.178)*CloudMask(smoothstep(0.54,0.77,high+CloudMore(0.2)));
    sky += float3(0.72,0.51,0.245)*CloudLeft()*smoothstep(0.45,0.71,SkyFbm(q*float2(4.3,18.0)))*
           SkyGlow(p,float2(0.12,0.895),float2(0.203,0.057));
    float head = max(SkyLobe(q,float2(0.46,0.188),float2(0.19,0.134)),
                     SkyLobe(q,float2(0.601,0.33),float2(0.235,0.18)));
    head = max(head,SkyLobe(q,float2(0.822,0.29),float2(0.154,0.068)));
    float center = 0.433-0.082*sin((p.y-0.505)*14.6);
    float radius = 0.199*(1.0-smoothstep(0.565,0.96,p.y))+0.006;
    float tail = min(min(p.y-0.32,0.956-p.y),radius-abs(q.x-center)); tail = lerp(-0.25,tail,vivid);
    float curlNoise = SkyFbm(v*13.0+warp)-0.5;
    float fringe = (SkyPuffs(v*10+warp)-0.44)*0.075+0.079*curlNoise;
    float shape = max(head,tail)+fringe*(1.0-smoothstep(0.62,0.93,p.y))+CloudMore(0.09)*(1.0-0.95*smoothstep(0.42,0.90,p.y));
    float detail = SkyFbm(q*16.2);
    float rib = SkyFbm(float2(q.x*8,(q.y-0.37*q.x)*70)+warp);
    float3 shade = lerp(float3(0.034,0.049,0.071),float3(0.216,0.202,0.248),saturate(fog+warp.x-0.13+0.35*curlNoise));
    float rim = exp(-abs(shape)*97.0)*saturate(1.0-2.1*(p.x-0.25)+1.06*(detail-0.5));
    shade += rim*float3(1.8,1.05,0.35)*(0.5+detail);
    float band = (q.y+q.x*0.52-0.607)*3.32;
    float curl = (q.x-center)*3.2+0.52+(rib-0.5)*0.66;
    float phase = lerp(band,curl,smoothstep(0.43,0.719,p.y))+0.32*warp.y+0.21*curlNoise;
    float strength = (0.02+0.74*rib+0.54*detail)*smoothstep(0.17,0.32,p.y);
    strength *= 0.64+0.42*smoothstep(0.35,0.72,detail+warp.y);
    shade += strength*lerp(float3(0.30,0.29,0.31),Prism(phase)*float3(1.98,1.06,0.65),vivid);
    shade += float3(0.66,0.39,0.13)*SkyGlow(p,float2(0.878,0.254),float2(0.08,0.05))*detail;
    return lerp(sky,shade*gClouds.w,CloudMask(smoothstep(-0.011,0.014+0.071*smoothstep(0.51,0.8,p.x),shape)));
}

// Thin, wind-sheared lenses catch the last light above the sunset.
float3 PearlLens(float2 p, float2 center, float2 size, float angle, float wave) {
    float2 v = p-center;
    v.y -= angle*v.x;
    v /= size*(1.0+0.45*gClouds.y);
    v.y += 0.13*sin(v.x*4+wave) + 0.11*v.x*v.x;
    float mask = exp(-1.8*dot(v,v))*smoothstep(0.0,0.68,1.0-length(v)+0.16*sin(v.x*5+wave));
    float phase = 0.46+0.34*sin(wave+v.y*3.4+2.6*v.x);
    float rim = exp(-10.0*abs(abs(v.y)-0.43));
    return CloudMask(mask)*gClouds.w*(0.32+0.46*Prism(phase)+rim*float3(2.8,2.31,1.52));
}

float3 NacreousSky(float2 p, float2 drift) {
    float2 v = p+drift;
    float2 q = p+0.017*SkyWarp(v*float2(3,5));
    float wave = SkyFbm(v*float2(4,14))*3;
    float3 sky = lerp(float3(0.024,0.034,0.042),float3(0.065,0.077,0.069),smoothstep(0.05,0.53,p.y));
    sky *= 0.72+0.55*SkyFbm(q*3);
    sky += float3(0.19,0.069,0.001)*exp(-7*abs(p.y-0.73));
    sky += float3(0.49,0.154,0.003)*SkyGlow(p,float2(0.44,0.744),float2(0.24,0.094));
    sky += PearlLens(q,float2(0.52,0.085),float2(0.118,0.043),0.39,wave);
    sky += float3(0.064,0.041,0.032)*PearlLens(q,float2(0.17,0.14),float2(0.31,0.12),-0.08,wave)*smoothstep(0.26,0.73,SkyFbm(q*10));
    sky += 0.34*PearlLens(q,float2(0.49,0.31),float2(0.36,0.085),0.17,wave);
    sky += 0.15*PearlLens(q,float2(0.66,0.29),float2(0.32,0.074),0.10,wave);
    sky += float3(0.28,0.16,0.052)*PearlLens(q,float2(0.092,0.495),float2(0.229,0.024),0.14,wave);
    sky += 1.2*PearlLens(q,float2(0.284,0.391),float2(0.38,0.046),0.18,wave);
    sky += 0.68*PearlLens(q,float2(0.47,0.39),float2(0.32,0.029),0.15,wave);
    sky += 0.34*PearlLens(q,float2(0.183,0.338),float2(0.24,0.023),0.22,wave);
    sky += 0.65*PearlLens(q,float2(0.79,0.48),float2(0.32,0.042),0.12,wave);
    sky += float3(0.69,0.54,0.24)*PearlLens(q,float2(0.496,0.576),float2(0.161,0.02),0.12,wave);
    sky += float3(0.68,0.42,0.12)*PearlLens(q,float2(0.82,0.7),float2(0.25,0.028),0.11,wave);
    sky += float3(1.5,0.88,0.29)*PearlLens(q,float2(0.47,0.616),float2(0.222,0.027),0.14,wave);
    return sky;
}

float3 FormationSky(float3 ray, float2 layer, uint kind) {
    if (kind==kAltocumulus) return MackerelSky(ray,layer);
    float tilt = kind==kAnvil ? 0.4125 : kind==kLightning ? 0.3675 : kind==kIridescent ? 0.86929 : 0.5325;
    float2 axis = normalize(float2(tilt,-1));
    float2 drift = float2(-1,0.22)*CloudDrift()/CloudUnit()*0.072;
    float3 ambient = float3(0.048,0.076,0.12)*(1.2-0.57*ray.y+0.36*SkyFbm(layer));
    if (kind!=kNacreous) ambient = HighClouds(ambient);
    // One picture for each quarter of the horizon, every second one the other way round. Where two meet they run into each other.
    // The strike of this moment falls in one of them.
    float period = kind==kAnvil ? 8.0 : 6.0, strike = floor(gWeather.x/period);
    int struck = int(4.0*frac(0.382*strike));
    float3 sum = 0.0; float weights = 0.0;
    [loop] for (int side=0; side<4; ++side) {
        float2 turned = side==0 ? ray.xz : side==1 ? float2(ray.z,-ray.x) : side==2 ? -ray.xz : float2(-ray.z,ray.x);
        if (side%2==1) turned.x = -turned.x;
        float facing = dot(float2(ray.y,turned.y),axis), weight = smoothstep(0.40,0.74,facing);
        if (weight<=0.0) continue;
        float2 local = float2(turned.x,dot(float2(ray.y,turned.y),float2(-axis.y,axis.x)));
        float2 p = float2(0.5,kind==kIridescent ? 0.5 : tilt/1.5) + local*float2(1,-1)/(1.5*max(facing,0.35));
        float2 along = drift + side*float2(3.7,1.9);   // other billows in each of them
        float3 result;
        if (kind==kIridescent) { if (side!=0) p = 0.5+(p-0.5)*(1.0+0.22*side)+float2(0.21*side-0.45,0.07); result = IridescentSky(p,along,side==0 ? 1.0 : 0.05); }
        else if (kind==kNacreous) result = NacreousSky(p,along);
        else {
            float flash = side==struck ? exp(-6.5*(gWeather.x-period*strike)) : 0.0, seed = 11.3*strike;
            if (kind==kAnvil) result = AnvilSky(p,along,flash,seed);
            else result = ElectricSky(p,along,flash,seed);
        }
        sum += result*weight*weight; weights += weight*weight;
    }
    return lerp(ambient,sum/max(weights,1.0e-4),saturate(weights));
}
