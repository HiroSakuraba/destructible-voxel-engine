// RealTimeParticle smoke/fire volume for the Vulkan player renderer: marches the volume from the
// camera to the scene depth and writes rgb light, a transmittance. player_present_ps composites it
// over the scene and the sky before exposure and tonemapping. The CPU twin, with the same terms in
// the same order, is composite_rtp_volume_hdr in src/player/rtp_volume_pass.cpp.
#include "common/live_bindings.hlsli"
#include "common/cloud_shade.hlsli"

DVE_LIVE_IMAGE(0,0) Texture2D<float> gSceneDepth : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gDepthSampler : register(s0);
#include "particle_optics.hlsli"
DVE_LIVE_BIND(3,0) StructuredBuffer<uint> flux : register(t3);
float3 FluxAt(uint2 q) {
    uint a=(gIntegration.y?historyBase:0)+3*(q.x+q.y*mapSide);
    return float3(flux[a],flux[a+1],flux[a+2])/4096.;
}
float3 Caustic(float3 p){
    float2 q=FloorUV(p)*mapSide-.5;
    if(any(q<1)||any(q>=mapSide-2)) return 0;
    float2 f=frac(q);
    uint2 a=uint2(q);
    float3 color=lerp(lerp(FluxAt(a),FluxAt(a+uint2(1,0)),f.x),
                      lerp(FluxAt(a+uint2(0,1)),FluxAt(a+1),f.x),f.y);
    // A small reconstruction kernel softens individual photon hits. Keep the
    // high density core of a focused fold sharp.
    float3 filtered=0;
    [unroll] for(int j=-1;j<=1;j++) [unroll] for(int i=-1;i<=1;i++) {
        filtered+=FluxAt(uint2(int2(round(q))+int2(i,j)))*(i==0?2.:1.)*(j==0?2.:1.)/16.;
    }
    float sharp=Glass()?smoothstep(1.,12.,color.g):.12;
    return lerp(filtered,color,sharp)*(Glass()?.087:.95);
}
float BeamAt(float3 p){
    float3 q=Grid(p)-.5;
    if(any(q<0)||any(q>=dims-1)) return 0;
    if(gIntegration.w && flux[beamBricks+Brick(uint3(q),dims)]==0) return 0;
    uint a=Cell(uint3(q));
    float3 f=frac(q);
    float sum=0;
    [unroll] for(uint j=0;j<4;j++) {
        uint k=a+(j&1)*dims.x+(j>>1)*dims.x*dims.y;
        sum+=lerp(float(flux[k]),float(flux[k+1]),f.x)*((j&1)?f.y:1-f.y)*((j&2)?f.z:1-f.z);
    }
    return sum/4096.;
}
float Direct(float3 p) {
    float3 l=p-Lamp();
    float z=dot(l,Axis());
    if(z<=0) return 0;
    float3 h=Horizontal();
    float2 uv=float2(dot(l,h),dot(l,cross(h,Axis())))/(z*Spread());
    if(any(abs(uv)>=1)) return 0;
    uint2 q=min(uint2((uv*.5+.5)*side),side-1);
    uint at=shadowBase+q.y*side+q.x;
    float shadow=asfloat(flux[at]);
    float r=length(l);
    float visible=r<=shadow+.007?1.:0.;
    if(all(q>0) && all(q<side-1)){
        visible=(visible*2+(r<=asfloat(flux[at+1]))+(r<=asfloat(flux[at-1]))+
                 (r<=asfloat(flux[at+side]))+(r<=asfloat(flux[at-side])))/6.;
    }
    return visible*(1-smoothstep(.955,1.,length(uv)))*14.5/(.065+r*r);
}
float3 Mist(float3 o,float3 d,float t,float2 pixel) {
    if(gOptics.y==0) return 0;
    float stop=min(t,8.);
    // Trim the direct-light integration to the cone, avoiding banding
    // where a long camera ray barely clips its apex.
    float3 rel=o-Lamp();
    float ax=dot(Axis(),d),bx=dot(Axis(),rel),c2=rcp(1.+Spread()*Spread());
    float a=ax*ax-c2,b=ax*bx-c2*dot(rel,d),c=bx*bx-c2*dot(rel,rel);
    float disc=b*b-a*c;
    float nearCone=0,farCone=stop;
    if(Glass() && a<-.0001) {
        float halfSpan=sqrt(max(0.,disc))/(-a);
        nearCone=clamp(-b/a-halfSpan,0.,stop);
        farCone=clamp(-b/a+halfSpan,0.,stop);
    }
    uint count=Glass()?64:32;
    if(gSmokeAlbedo.w>1.5)count*=2;
    else if(gSmokeAlbedo.w>.5)count/=2;
    float step=stop/count;
    float jitter=frac(52.982*frac(dot(pixel,float2(.06711056,.00583715))));
    float3 sum=0;
    if(stop<=0) return 0;
    [loop] for(uint i=0;i<count;i++) {
        float u=(i+.32+.36*jitter)/count;
        float x=u*stop;
        float3 p=o+x*d;
        float3 beam=BeamAt(p)*float3(.28,.95,1)*(Glass()?.0031:.024);
        if(Glass() && farCone>nearCone) {
            float dist=lerp(nearCone,farCone,u);
            sum+=.076*Direct(o+dist*d)*((farCone-nearCone)/stop)*exp(-.31*gOptics.y*dist);
        }
        sum+=beam*exp(-.31*gOptics.y*x);
    }
    return sum*(step*gOptics.y);
}
float3 Room(float3 p,float3 d,float t){
    if(t<8.) {
        float3 q=p+t*d;
        float tiles=min(abs(frac(q.x*1.6)-.5),abs(frac(q.z*1.6)-.5));
        float3 base=float3(.036,.043,.049)*(.8+.2*smoothstep(.001,.009,tiles));
        base=lerp(base,float3(.041,.05,.056)+.11*pow(saturate(-d.z),18),smoothstep(5.,8.,t));
        return base+Direct(q)*.34*saturate(normalize(Lamp()-q).y)+Caustic(q);
    }
    float3 sky=float3(.041,.05,.056)+.034*saturate(d.y);
    return sky+.6*smoothstep(.965,.99,d.y)+.11*pow(saturate(-d.z),18);
}
float3 Reflection(float3 p,float3 d) {
    float3 l=normalize(Lamp()-p);
    float strip=smoothstep(.93,.98,abs(d.x))*(1-smoothstep(.08,.12,abs(d.y-.1)));
    return Room(p,d,FloorDistance(p,d))+.46*saturate(d.y)+strip*3+
           35*pow(saturate(dot(d,l)),220)+
           float3(1.4,1.8,2)*pow(saturate(dot(d,normalize(float3(1,.5,-.5)))),35);
}
float3 Bench(float3 o,float3 d,float2 pixel){
    float3 path=1,sum=0;
    bool inside=false;
    [loop] for(uint k=0;k<7;k++){
        float t=FloorDistance(o,d);
        OpticalHit hit=Intersect(o,d,min(t,8.));
        if(!k || (!inside && hit.t>=min(t,8.))) {
            if(!k) sum+=path*Mist(o,d,hit.t,pixel);
            float keep=exp(-.31*gOptics.y*hit.t);
            sum+=path*(1-keep)*float3(.045,.05,.054);
            path*=keep;
        }
        if(hit.t>=min(t,8.)) {sum+=path*Room(o,d,t); break;}
        if(inside) {
            float3 keep=Absorb(hit.t);
            sum+=path*(1-keep)*float3(.006,.32,.42);
            path*=keep;
        }
        o+=hit.t*d;
        float3 n=dot(hit.n,d)<0?hit.n:-hit.n;
        float3 td=refract(d,n,inside?gOptics.x:rcp(gOptics.x));
        float3 rd=reflect(d,n);
        if(dot(td,td)<.01) d=rd;
        else {
            float f=Fresnel(-dot(n,d));
            sum+=path*f*Reflection(o,rd);
            path*=1-f; d=normalize(td); inside=!inside;
        }
        o+=d*.00015;
    }
    return sum;
}

struct CellSample { float density; float flame; float kelvin; float sun; float sky; };

CellSample SampleCells(float3 position) {
    const float3 p = clamp(position - 0.5F, 0.0F.xxx, float3(gGridLights.xyz) - 1.0F);
    const uint3 low = uint3(p);
    if(gIntegration.x && !gCells[gIntegration.x+Brick(low,gGridLights.xyz)]) return (CellSample)0;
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
        uint slot=cursor;
        if(gTiles.w&0x80000000u) {
            // A tile bitset retains every particle, with no per-tile overflow.
            uint tile=uint(pixel.x/16)+gTiles.y*uint(pixel.y/16);
            uint words=(end+31)/32;
            uint atMask=gTiles.x+tile*(words+(words+31)/32);
            uint bits=gCells[atMask+(cursor>>5)]&(~0u<<(cursor&31));
            if(!bits){
                // A second bitmap skips up to 1024 absent depth ranks at once.
                uint nextWord=(cursor>>5)+1;
                if(nextWord>=words){cursor=end;break;}
                uint used=gCells[atMask+words+(nextWord>>5)]&(~0u<<(nextWord&31));
                cursor=used ? ((nextWord&~31u)+firstbitlow(used))*32 : ((nextWord|31u)+1)*32;
                continue;
            }
            cursor=(cursor&~31u)+firstbitlow(bits);
            slot=cursor;
        }else slot=gCells[cursor];
        uint at=gTiles.z+16u*slot;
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
            // The shallow layer is transmissive. Keep the receiver visible through the pool.
            if(gPhotons.x==2 && center.y<.08F) alpha*=.37;
            float3 right=normalize(cross(ray,abs(ray.y)<.999F ? float3(0,1,0) : float3(0,0,1)));
            float3 n=normalize(right*v.x+cross(ray,right)*v.y-ray*sqrt(w));
            if(center.y<.055F) n=normalize(float3(0,1,0)+.18F*n);
            float fresnel=.02F+.98F*pow(1-saturate(dot(-ray,n)),5);
            float glint=pow(saturate(dot(reflect(ray,n),gSunDirection.xyz)),36);
            L=L*.65F+incident*(.08F+.85F*fresnel)+sun*glint*2.5F;
            if(gPhotons.x==2 && center.y<.08F) L*=float3(.42,.67,.79);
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

float3 Tile(float2 uv) {
    float2 grid=abs(frac(uv*4)-.5);
    float grout=smoothstep(.462,.493,max(grid.x,grid.y));
    float checker=frac(dot(floor(uv*4),float2(.5,.5)));
    return lerp(float3(.29,.54,.63)+checker*.09,float3(.026,.065,.085),grout);
}
float3 Pool(float3 o,float3 d,float2 pixel) {
    float3 q,n;
    if(!TankHit(o,d,q,n)) return lerp(float3(.058,.10,.14),float3(.14,.24,.31),saturate(d.y+.5));
    float3 td=normalize(refract(d,n,rcp(gOptics.x)));
    float bottom=FloorDistance(q,td),sphere=BallT(q,td);
    float2 edges=(sign(td.xz)*float2(2.3,2.05)-q.xz)/
                 (td.xz+float2(1e-7,1e-7));
    float dist=min(min(edges.x,edges.y),min(bottom,sphere));
    float3 p=q+td*dist;
    float3 lit=0;
    if(dist==sphere) {
        float3 normal=normalize(p-Buoy());
        float3 sun=normalize(Lamp()-p);
        float highlight=pow(saturate(dot(reflect(td,normal),sun)),60);
        lit=float3(.90,.24,.075)*(.12+1.25*saturate(dot(normal,sun)))+highlight*2.5;
    } else if(dist==bottom) {
        float occlusion=1.-.65*exp(-5.*length(p.xz-Buoy().xz));
        lit=Tile(p.xz)*(.29*occlusion+Caustic(p));
    } else {
        lit=Tile(float2(dist==edges.x?p.z:p.x,p.y))*(.18+.42*saturate(1.+p.y));
    }
    float3 keep=exp(-float3(.39,.13,.09)*dist);
    float3 ref=reflect(d,n);
    float3 sky=lerp(float3(.42,.76,.96),float3(.09,.24,.44),saturate(ref.y))+
               8*pow(saturate(dot(ref,normalize(Lamp()-q))),180);
    float3 water=lit*keep+(1-keep)*float3(.028,.23,.33)+Mist(q,td,dist,pixel)*3;
    return lerp(water,sky,Fresnel(-dot(n,d)));
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float4 empty = float4(0.0F, 0.0F, 0.0F, 1.0F);
    const float3 origin = gCameraPosition.xyz;
    const float depth = gSceneDepth.SampleLevel(gDepthSampler, uv, 0.0F);
    // The near half of the depth range keeps the far plane out of the ray's direction.
    const float3 direction = normalize(WorldAt(uv, 0.5F) - origin);
    if(Tank()) return float4(Pool(origin,direction,position.xy),0);
    if(Glass()) return float4(Bench(origin,direction,position.xy),0);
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
    if(gTiles.w&0x80000000u) end=gTiles.w&0x7fffffffu;
    else if(gTiles.w!=0u) {
        uint2 tile=uint2(position.xy)/16u;
        uint offset=gTiles.x+2u*(tile.y*gTiles.y+tile.x);
        cursor=gCells[offset];
        end=cursor+gCells[offset+1u];
    }
    if(leave<=enter && cursor==end && gPhotons.x==0) return empty;

    const float cell = gBoundsMinimumCell.w;
    const float pitch=gSmokeAlbedo.w>1.5F?.4F:gSmokeAlbedo.w>.5F?1.F:.75F;
    const float steps = clamp(ceil((leave - enter) / (pitch * cell)), 1.0F, gCameraPosition.w);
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
        if(gPhotons.x==2) incoming+=BeamAt(p)*float3(.03,.14,.17);
        const float3 glow = LookupBlackbody(s.kelvin) * gBoundsMaximumEmission.w;
        const float keep = exp(-extinction * stride);
        light += transmittance * (1.0F - keep) / extinction *
                 (smoke * (gSmokeAlbedo.rgb * incoming + (1.0F.xxx - gSmokeAlbedo.rgb) * glow) + flame * (glow + gFlameGlow.rgb + .04F * incoming));
        transmittance *= keep;
    }
    if(cursor<end) BlendUntil(cursor,end,opaque,opaque,position.xy,direction,light,transmittance);
    if(gPhotons.x==2 && transmittance>.004) {
        float3 p=origin+direction*opaque;
        if(abs(p.y)<.012) light+=transmittance*Caustic(p);
        light+=sqrt(transmittance)*Mist(origin,direction,opaque,position.xy);
    }
    return float4(light, transmittance);
}
