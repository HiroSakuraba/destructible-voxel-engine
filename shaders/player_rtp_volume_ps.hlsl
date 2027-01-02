// RealTimeParticle smoke/fire volume for the Vulkan player renderer: marches the volume from the
// camera to the scene depth and writes rgb light, a transmittance. player_present_ps composites it
// over the scene and the sky before exposure and tonemapping. The CPU twin, with the same terms in
// the same order, is composite_rtp_volume_hdr in src/player/rtp_volume_pass.cpp.
#include "common/live_bindings.hlsli"
#include "common/cloud_shade.hlsli"

DVE_LIVE_IMAGE(0,0) Texture2D<float> gSceneDepth : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gDepthSampler : register(s0);
DVE_LIVE_BIND(1,0) cbuffer RtpVolumeConstants : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gCameraPosition;          // xyz, w largest number of march steps
    float4 gBoundsMinimumCell;       // xyz, w cell size in metres
    float4 gBoundsMaximumEmission;   // xyz, w blackbody radiance scale
    uint4 gGridLights;               // cells x, y, z, local light count
    float4 gExtinction;              // x smoke, y flame (1/m), z table minimum K, w table range K
    float4 gSmokeAlbedo;
    float4 gFlameGlow;               // radiance of flame that glows cold
    float4 gSunRadiance;
    float4 gSkyRadiance;
    float4 gGroundRadiance;
    float4 gLightPositionRadius[12], gLightIntensity[12], gLightAxis[12];
    float4 gCloudShade, gCloudField, gSunDirection;
    uint4 gTiles;
    float4 gBlackbody[96];
};
// Two words per cell: half density | half flame << 16; unorm16 kelvin / 4096 | sun << 16 | sky << 24.
DVE_LIVE_BIND(2,0) StructuredBuffer<uint> gCells : register(t2);

struct CellSample { float density; float flame; float kelvin; float sun; float sky; };

CellSample SampleCells(float3 position) {
    const float3 p = clamp(position - 0.5F, 0.0F.xxx, float3(gGridLights.xyz) - 1.0F);
    const uint3 low = uint3(p);
    const uint3 high = min(low + 1u, gGridLights.xyz - 1u);
    const float3 t = p - float3(low);
    CellSample sum = (CellSample)0;
    [unroll] for (uint corner = 0u; corner < 8u; ++corner) {
        const bool3 upper = bool3((corner & 1u) != 0u, (corner & 2u) != 0u, (corner & 4u) != 0u);
        const float3 share = float3(upper.x ? t.x : 1.0F - t.x, upper.y ? t.y : 1.0F - t.y, upper.z ? t.z : 1.0F - t.z);
        const float weight = share.x * share.y * share.z;
        const uint3 c = uint3(upper.x ? high.x : low.x, upper.y ? high.y : low.y, upper.z ? high.z : low.z);
        const uint index = ((c.z * gGridLights.y + c.y) * gGridLights.x + c.x) * 2u;
        const uint soot = gCells[index], state = gCells[index + 1u];
        sum.density += weight * f16tof32(soot & 0xFFFFu);
        sum.flame += weight * f16tof32(soot >> 16u);
        sum.kelvin += weight * float(state & 0xFFFFu) * (4096.0F / 65535.0F);
        sum.sun += weight * float((state >> 16u) & 0xFFu) / 255.0F;
        sum.sky += weight * float(state >> 24u) / 255.0F;
    }
    return sum;
}

float3 LookupBlackbody(float kelvin) {
    if (kelvin <= gExtinction.z) return 0.0F.xxx;
    const float position = min((kelvin - gExtinction.z) / gExtinction.w, 1.0F) * 95.0F;
    const uint low = min(uint(position), 94u);
    return lerp(gBlackbody[low].rgb, gBlackbody[low + 1u].rgb, position - float(low));
}

float3 WorldAt(float2 uv, float depth) {
    const float4 world = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F));
    return world.xyz / world.w;
}

float3 LocalLight(float3 p) {
    float3 sum=0;
    [loop] for(uint i=0;i<min(gGridLights.w,12u);++i) {
        float3 delta=p-gLightPositionRadius[i].xyz;
        float r2=max(1.e-8F,dot(delta,delta));
        float outer=gLightIntensity[i].w;
        float cone=outer < -1 ? 1 : saturate((dot(delta,gLightAxis[i].xyz)*rsqrt(r2)-outer)/
                                             max(1.e-5F,gLightAxis[i].w-outer));
        float radius=gLightPositionRadius[i].w;
        sum+=gLightIntensity[i].rgb*(cone*0.0795774715F/(r2+radius*radius));
    }
    return sum;
}

float4 ParticleRow(uint at) {
    return asfloat(uint4(gCells[at],gCells[at+1],gCells[at+2],gCells[at+3]));
}

// Consume each streak once, in the same front-to-back integral as the smoke.
void BlendUntil(inout uint cursor,uint end,float limit,float depth,float2 pixel,float3 ray,
                inout float3 light,inout float transmittance) {
    [loop] while(cursor<end && transmittance>.004F) {
        uint at=gTiles.z+16u*gCells[cursor];
        float4 center=ParticleRow(at+4);
        if(center.w>limit) break;
        ++cursor;
        float4 lineXY=ParticleRow(at),params=ParticleRow(at+12);
        float2 edge=lineXY.zw-lineXY.xy;
        float t=saturate(dot(pixel-lineXY.xy,edge)/max(1.e-5F,dot(edge,edge)));
        float2 v=(pixel-lineXY.xy-edge*t)/params.x;
        float d=dot(v,v);
        if(d>=1) continue;
        float4 color=ParticleRow(at+8);
        uint kind=uint(params.z);
        float coverage=1-smoothstep(.45F,1.F,d);
        if(kind==4) coverage=pow(1-d,3);
        if(kind==1) coverage*=(1-.86F*t);
        float alpha=saturate(color.a*coverage)*saturate((depth-center.w)/max(params.w,.001F));
        float3 sun=gSunRadiance.rgb*CloudShade(center.xyz,gCloudShade,gCloudField);
        float3 incident=gSkyRadiance.rgb*.6F+gGroundRadiance.rgb*.25F+sun*.4F+LocalLight(center.xyz);
        float3 L=color.rgb*(incident+params.y);
        if(kind==5) {
            // Integrate overlapping compact kernels as optical thickness.
            // This gives a continuous body of liquid at rest and soft spray
            // at the free surface, without drawing an outline on every parcel.
            float w=1-d;
            float thickness=w*w*w*saturate((depth-center.w+.015F)/.036F);
            alpha=1-exp(-color.a*thickness);
            float3 right=normalize(cross(ray,abs(ray.y)<.999F ? float3(0,1,0) : float3(0,0,1)));
            float3 n=normalize(right*v.x+cross(ray,right)*v.y-ray*sqrt(w));
            if(center.y<.055F) n=normalize(float3(0,1,0)+.18F*n);
            float fresnel=.02F+.98F*pow(1-saturate(dot(-ray,n)),5);
            float glint=pow(saturate(dot(reflect(ray,n),gSunDirection.xyz)),36);
            L=L*.65F+incident*(.08F+.85F*fresnel)+sun*glint*2.5F;
        }
        if(kind==3) {
            // A curved drop reflects the sky, lamp highlights and sun along its rim.
            float3 right=normalize(cross(ray,abs(ray.y)<.999F ? float3(0,1,0) : float3(0,0,1)));
            float3 n=right*v.x+cross(ray,right)*v.y-ray*sqrt(saturate(1-d));
            float highlight=pow(saturate(dot(reflect(ray,n),gSunDirection.xyz)),24);
            L=L*(.36F+.9F*d)+sun*highlight*3.F+incident*pow(d,3);
        }
        light+=transmittance*alpha*L;
        transmittance*=1-alpha;
    }
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float4 empty = float4(0.0F, 0.0F, 0.0F, 1.0F);
    const float3 origin = gCameraPosition.xyz;
    const float depth = gSceneDepth.SampleLevel(gDepthSampler, uv, 0.0F);
    // The near half of the depth range keeps the far plane out of the ray's direction.
    const float3 direction = normalize(WorldAt(uv, 0.5F) - origin);
    const float3 safe = float3(abs(direction.x) < 1.0e-7F ? 1.0e-7F : direction.x,
                               abs(direction.y) < 1.0e-7F ? 1.0e-7F : direction.y,
                               abs(direction.z) < 1.0e-7F ? 1.0e-7F : direction.z);
    const float3 a = (gBoundsMinimumCell.xyz - origin) / safe, b = (gBoundsMaximumEmission.xyz - origin) / safe;
    const float3 nearest = min(a, b), farthest = max(a, b);
    const float enter = max(max(nearest.x, nearest.y), max(nearest.z, 0.0F));
    float leave = min(farthest.x, min(farthest.y, farthest.z));
    const float opaque=depth<1 ? length(WorldAt(uv,depth)-origin) : 1.e12F;
    leave=min(leave,opaque);
    uint cursor=0, end=0;
    if(gTiles.w!=0u) {
        uint2 tile=uint2(position.xy)/16u;
        uint offset=gTiles.x+2u*(tile.y*gTiles.y+tile.x);
        cursor=gCells[offset];
        end=cursor+gCells[offset+1u];
    }
    if(leave<=enter && cursor==end) return empty;

    const float cell = gBoundsMinimumCell.w;
    const float steps = clamp(ceil((leave - enter) / (0.75F * cell)), 1.0F, gCameraPosition.w);
    const float stride = (leave - enter) / steps;
    float transmittance = 1.0F;
    float3 light = 0.0F.xxx;
    [loop] for (float march = 0.5F; leave > enter && march < steps && transmittance > 0.004F; march += 1.0F) {
        const float distanceM=enter+march*stride;
        if(cursor<end) BlendUntil(cursor,end,distanceM,opaque,position.xy,direction,light,transmittance);
        const float3 p=origin+direction*distanceM;
        const CellSample s = SampleCells((p - gBoundsMinimumCell.xyz) / cell);
        const float smoke = s.density * gExtinction.x, flame = s.flame * gExtinction.y;
        const float extinction = smoke + flame;
        if (extinction < 1.0e-4F) continue;
        const float softSun = sqrt(s.sun);
        float3 incoming = gSunRadiance.rgb * CloudShade(p,gCloudShade,gCloudField) * 0.25F * (s.sun + 0.5F * softSun + 0.25F * sqrt(softSun)) +
                          gSkyRadiance.rgb * 0.5F * s.sky + gGroundRadiance.rgb * (0.25F + 0.25F * s.sky);
        incoming+=LocalLight(p);
        const float3 glow = LookupBlackbody(s.kelvin) * gBoundsMaximumEmission.w;
        const float keep = exp(-extinction * stride);
        light += transmittance * (1.0F - keep) / extinction *
                 (smoke * (gSmokeAlbedo.rgb * incoming + (1.0F.xxx - gSmokeAlbedo.rgb) * glow) + flame * (glow + gFlameGlow.rgb + .04F * incoming));
        transmittance *= keep;
    }
    if(cursor<end) BlendUntil(cursor,end,opaque,opaque,position.xy,direction,light,transmittance);
    return float4(light, transmittance);
}
