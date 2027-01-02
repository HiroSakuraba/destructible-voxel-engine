#ifndef DVE_CLOUD_SHADE_HLSLI
#define DVE_CLOUD_SHADE_HLSLI
// The shapes of the clouds, shared by the sky that shows them (player_weather.hlsli) and the ground that lies in their
// shadow. World space in metres, +Y up.

// Hash the four corners of one lattice face together. Unsigned arithmetic wraps
// at the same point on either side of the world origin.
float4 WeatherLattice(uint base) {
    uint4 n = base + uint4(0u, 1u, 157u, 158u);
    n = n * 747796405u + 2891336453u;
    uint4 word = ((n >> ((n >> 28u) + 4u)) ^ n) * 277803737u;
    return float4((word >> 22u) ^ word) * (1.0 / 4294967296.0);
}

float4 WeatherFace(uint base) {
#ifdef DVE_VIRTUAL_PAGES
    // Integer lattice address is the full input to WeatherLattice, even
    // across wind/time changes. Interpolation always uses the current ray.
    if (gVirtual.x & 32u) {
        uint src,dst;
        bool hit=Probe(base,32u,src,dst);
        float4 value=hit ? asfloat(gData[src+1u]) : WeatherLattice(base);
        if(Claim(dst,base,32u,hit)) gData[dst+1u]=asuint(value);
        return value;
    }
#endif
    return WeatherLattice(base);
}

float WeatherNoise(float3 p) {
    uint3 i = asuint(int3(floor(p)));
    uint base = i.x + i.y*157u + i.z*11317u;
    float3 f = frac(p);
    f = f*f*(3.0 - 2.0*f);
    float4 a = WeatherFace(base);
    float4 b = WeatherFace(base+11317u);
    float4 v = lerp(a,b,f.z);
    return lerp(lerp(v.x,v.y,f.x), lerp(v.z,v.w,f.x), f.y);
}

// Thin layers use a continuous projected field. Successive octaves rotate so
// their lattice axes do not line up, even in highly stretched ice filaments.
float SkyNoise(float2 p) {
    float2 f = frac(p);
    f = f*f*(3.0-2.0*f);
    uint2 i = asuint(int2(floor(p)));
    float4 n = WeatherFace(i.x + 157u*i.y);
    return lerp(lerp(n.x,n.y,f.x),lerp(n.z,n.w,f.x),f.y);
}

// A heap of cloud: x and z in kilometres, y 0 at its base and 1 at its top.
float CloudHeap(float3 p) {
    float large = WeatherNoise(p * float3(0.75,0.92,0.75));
    float billow = WeatherNoise(p * 2.15 + 0.72 * large);
    return 0.58*large + 0.42*billow;
}

// A layer of rising thermals. The wide base narrows toward the tops;
// finer erosion is reserved for samples close to the visible surface.
float Thermal(float3 p, float cover) {
    float bottom = smoothstep(0,0.15,p.y);
    float top = p.y*p.y;
    float large = WeatherNoise(p*float3(0.74,0.68,0.74));
    float billow = WeatherNoise(p*2.05+0.72*large);
    return 0.61*large + 0.39*billow + cover - 0.72 - 0.38*top - 0.36*(1-bottom);
}

// How much of a cloud lies between a point of the ground and the sun: 0 to 1 (dve/weather_light.hpp makes `field`).
// The wind-blown rim is eroded as the sky erodes it, so a shadow is as ragged as its cloud.
float CloudAbove(float2 p, float level, uint pattern) {
    if (pattern == 0u) {
        float3 q = float3(p.x + 16.7, 0.42, p.y + 4.3);
        float body = CloudHeap(q) + level + 0.143;
        if (body <= 0.0) return 0.0;
        if (body < 0.51) body -= WeatherNoise(q*6.2)*0.18 + WeatherNoise(q*16.8)*0.105;
        return 1.0 - exp(-5.0*smoothstep(0.0, 0.21, body));
    }
    if (pattern <= 2u) {
        float2 xz = pattern == 1u ? p*1.12 + float2(90.28,42.2) : p*0.64 + float2(35.55,23.5);
        float3 q = float3(xz.x, 0.25, xz.y);
        float body = Thermal(q, level) + 0.11;
        if (body <= 0.0) return 0.0;
        if (body < 0.38) body -= WeatherNoise(q*6.12)*0.155 + WeatherNoise(q*14.76)*0.09;
        return 1.0 - exp(-4.0*smoothstep(0.0, 0.135, body));
    }
    if (pattern == 4u) p *= float2(0.35, 1.3);
    float sum = 0.0, weight = 0.51;
    [unroll] for (int i=0; i<5; ++i) {
        sum += weight*SkyNoise(p);
        p = float2(1.68*p.x-1.21*p.y,1.21*p.x+1.68*p.y)+13.2;
        weight *= 0.52;
    }
    float soft = pattern == 4u ? 0.14 : 0.045;
    return smoothstep(level-soft, level+soft, sum);
}

// Share of the sun's light that the clouds leave at a point. All zero, as where no weather is drawn: all of it.
float CloudShade(float3 world, float4 shade, float4 field) {
    [branch] if (shade.w <= 0.0) return 1.0;
    float2 p = (world.xz + shade.xy*(shade.z - world.y) - float2(1,0.32)*field.x) / field.y;
    return 1.0 - shade.w*CloudAbove(p, field.z, uint(field.w));
}
#endif
