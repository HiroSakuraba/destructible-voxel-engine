// D3D12 photometric resolve. Volume slices are separate array layers.
// Linear-repeat bilinearly filters each slice. Interpolate across Z explicitly.
Texture2DArray<float4> fieldVolume : register(t3);
Texture2DArray<float4> noiseVolume : register(t4);
Texture2DArray<float4> sunlightVolume : register(t5);
Texture2D<float4> skyTable : register(t6);
Texture2D<float4> aerialT : register(t7);
Texture2D<float4> aerialL : register(t8);
SamplerState repeatWeather : register(s1);

float4 volumeAt(Texture2DArray<float4> source,float3 uvw,uint layers) {
    float z=frac(uvw.z)*layers-.5;
    int i=int(floor(z));
    uint mask=layers-1;
    float4 a=source.SampleLevel(repeatWeather,float3(uvw.xy,uint(i)&mask),0);
    float4 b=source.SampleLevel(repeatWeather,float3(uvw.xy,uint(i+1)&mask),0);
    return lerp(a,b,frac(z));
}
// The Vulkan field holds two weather slots. RaySynapse binds the active one.
float3 slotUV(float3 uvw) { return uvw*float3(1,2,1); }
#define DVE_FIELD(p) volumeAt(fieldVolume,slotUV(p),128)
#define DVE_NOISE(p) volumeAt(noiseVolume,p,128)
#define DVE_SUN(p) volumeAt(sunlightVolume,slotUV(p),64)
#define DVE_CLOUDS_ONLY
#define gCameraPosition float4(frame.eyeTime.xyz,frame.sun.x.x)
#define gSunDirection frame.direction
#define gWeather float4(frame.eyeTime.w,frame.sun.x.yzw)
#define gRain frame.sun.y
#define gClouds frame.sun.z
#define gCloudPlace frame.sun.w
#define gHigh frame.inverseSun.x
#define gGrow frame.inverseSun.y
#define gAbove float4(frame.inverseSun.z.xy,0,0)
#define gRainGrid float4(0,0,frame.inverseSun.z.zw)
// Where the two Anvil storms stand, derived from the weather seed in
// gCloudPlace.w. This mirrors cloud_storms() and its Dice in
// src/player/cloud_shapes.cpp call for call; keep the two in step.
uint stormMixed(uint v) { v ^= v >> 16; v *= 0x7FEB352Du; v ^= v >> 15; v *= 0x846CA68Bu; return v ^ (v >> 16); }
float4 cloudStorms() {
    uint seed = uint(gCloudPlace.w);
    if (seed == 0) return float4(1.0, -11.5, -11.8, 1.5);
    uint state = stormMixed(seed * 0x9E3779B1u + 97u);
    float roll[5];
    float2 range[5] = {float2(0, 6.2832), float2(0, 1), float2(1.45, 2.1), float2(10.6, 11.6), float2(10.4, 11.8)};
    for (int i = 0; i < 5; ++i) {
        state = stormMixed(state + 0x9E3779B9u);
        roll[i] = range[i].x + (range[i].y - range[i].x) * (float(state >> 8) / 16777216.0);
    }
    float a = roll[0];
    float b = a + (roll[1] < 0.5 ? -1.0 : 1.0) * roll[2];
    return float4(roll[3] * cos(a), roll[3] * sin(a), roll[4] * cos(b), roll[4] * sin(b));
}
#define gStorms cloudStorms()
#include "common/player_weather.hlsli"

float3 atmosphere(float3 direction,float2 pixel) {
    float2 uv=float2(atan2(direction.z,direction.x)*.159154943+.5,acos(clamp(direction.y,-1.,1.))*.318309886);
    uint width,height;
    skyTable.GetDimensions(width,height);
    uv.y=clamp(uv.y,.5/height,1-.5/height);
    float3 sky=skyTable.SampleLevel(repeatWeather,uv,0).rgb;
    float4 disc=frame.inverseSun.w;
    if(dot(direction,gSunDirection.xyz)>=disc.w) sky+=disc.rgb;
    if(gWeather.z>0) sky=CloudSky(sky,direction,pixel);
    return sky;
}

float3 aerialAt(Texture2D<float4> tex,float3 ray,float distanceM) {
    // The LUT's half-circle is symmetric about the sun, not world +X.
    float2 sun=frame.reserved[2].yz;
    float az=atan2(abs(ray.z*sun.x-ray.x*sun.y),dot(ray.xz,sun))*2.54647909;
    float i=floor(min(az,7.999));
    float2 uv=float2((i*16+saturate(.5+.5*ray.y)*15+.5)/144,
        (sqrt(saturate(distanceM*frame.reserved[2].x))*23+.5)/24);
    return lerp(tex.SampleLevel(linearClamp,uv,0).rgb,
                tex.SampleLevel(linearClamp,uv+float2(16./144,0),0).rgb,az-i);
}

float3 atmosphereComposite(float3 value,float2 pixel,float depth,float alpha) {
    float3 ray=viewRay(pixel);
    if(depth==0) {
        return value+(atmosphere(ray,pixel)-frame.clear.rgb)*saturate(1-alpha);
    }
    if(depth<=0 || depth>=59999.) return value;
    float3 forward=normalize(float3(frame.vp.x.w,frame.vp.y.w,frame.vp.z.w));
    float distanceM=depth/max(.001,dot(ray,forward));
    if(frame.reserved[2].x>0)
        value=value*aerialAt(aerialT,ray,distanceM)+aerialAt(aerialL,ray,distanceM);
    if(gWeather.z>0 && gRainGrid.w>.5) value=CloudsBefore(value,ray,distanceM,pixel);
    return value;
}
