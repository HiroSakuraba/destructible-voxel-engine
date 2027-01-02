#define DVE_TRANSPORT
#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(9,0) RWStructuredBuffer<uint4> gData : register(u9);
#define DVE_PATH_HYBRID
#include "player_effects_ps.hlsl"

// The first 16 rows are diagnostic counters, then display RGB, two banks of
// receiver records, then a triple-buffered sparse index into those records.
uint Pixels() { return uint(gViewport.x) * uint(gViewport.y); }
uint Record(uint id, uint prev) { return 16 + Pixels() + 6 * (id + ((gRun.y ^ prev) & 1) * Pixels()); }
uint Slot(float3 p, uint prev) {
    uint3 c = asuint(int3(floor(p * 12)));
    uint h = (c.x * 73856093u) ^ (c.y * 19349663u) ^ (c.z * 83492791u);
    return 16 + 13 * Pixels() + ((gRun.y + 3 - prev) % 3) * 32768 + (h & 32767);
}

void IntersectLights(float3 o, float3 d, inout float nearest, inout uint met) {
    uint4 tree = FrameRow(gRun.w);
    float3 inv = SafeInverse(d);
    [loop] for (uint node = 0; node < (Enabled(4) ? tree.y : 1u);) {
        uint base = 0, count = FrameRow(3).w;
        if (Enabled(4)) {
            uint4 lo = FrameRow(tree.x + 2*node), hi = FrameRow(tree.x + 2*node+1);
            bool inner = (hi.w >> 31) != 0;
            if (BoxEntry(asfloat(lo.xyz), asfloat(hi.xyz), o, inv, nearest) >= 1e30F) {
                node = inner ? lo.w : node + 1;
                continue;
            }
            ++node;
            if (inner) continue;
            base = lo.w; count = hi.w;
        } else ++node;
        [loop] for (uint i = 0; i < count; ++i) {
            uint k = Enabled(4) ? FrameRow(tree.z + base + i).x : i;
            Count(6);
            float t = MeetLamp(LoadLamp(k), o, d);
            if (t < nearest || (t == nearest && k < met && met != kNoRow)) { nearest = t; met = k; }
        }
    }
}

// All paths in a pixel share the same center camera ray. These are private
// to one invocation. Never use them when tile sorting changes lane owners.
static SceneHit cameraHit;
static float3 cameraSun;
static bool secondPath=false;
static bool stopAtDirect=false;
bool ShareCamera() { return Enabled(2048|4096) && !Enabled(128|1024); }
void MotionCount(uint i) { if (Enabled(1)) InterlockedAdd(gData[i].y,1u); }
#include "effects/path_filter.hlsli"
struct Walk {
    float3 origin, direction, sum, carried, before;
    float reach, density, scale;
    uint depth, delta, live, id, primary;
    uint2 inside, within;
    Rng rng;
    float3 receiver, normal, direct, endpoint, otherNormal;
    uint surface, cached, tint, secondary, centerHit;
};

bool Matches(uint at, Walk w, float radius) {
    uint4 a = gData[at];
    float3 diff = asfloat(a.xyz) - w.receiver;
    return a.w == w.surface && gData[at+5].w==w.tint && dot(diff,diff) < radius*radius &&
           abs(dot(w.normal,diff)) < 0.001F && dot(w.normal,asfloat(gData[at+1].xyz)) > 0.995F;
}

DVE_NOINLINE void Advance(inout Walk w) {
    float3 origin=w.origin, direction=w.direction, sum=w.sum, carried=w.carried, before=w.before;
    float scale=w.scale, reach=w.reach, density=w.density;
    uint depth=w.depth, bounces=(uint)gBudget.z;
    uint2 inside=w.inside, within=w.within;
    bool delta=w.delta != 0, noFirstLamp=false;
    Rng rng=w.rng;
    w.live=0;
    Count(10 + min(depth,5u));
    do {
#include "effects/path_step.hlsli"
        w.live=1;
    } while(false);
    w.origin=origin; w.direction=direction; w.sum=sum; w.carried=carried; w.before=before;
    w.scale=scale; w.reach=reach; w.density=density; w.depth=depth; w.inside=inside;
    w.within=within; w.delta=delta; w.rng=rng;
}

// Compact surviving paths in this tile and group them by direction octant.
// Retain ownership of the RNG and result by the original pixel throughout.
groupshared Walk paths[64];
groupshared uint counts[8], order[64], remaining;
Walk RunPath(Walk w, uint lane) {
    if (!Enabled(128|1024)) {
        [loop] for (uint i=0; i<96 && w.live; ++i) Advance(w);
        return w;
    }
    paths[lane]=w;
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint round=0; round<96; ++round) {
        if (lane<8) counts[lane]=0;
        if (!lane) remaining=0;
        GroupMemoryBarrierWithGroupSync();
        float3 d=paths[lane].direction;
        uint bin=uint(d.x<0) + 2*uint(d.y<0) + 4*uint(d.z<0), rank=0;
        if (!Enabled(1024)) bin=0;
        bool queued=paths[lane].live || !Enabled(128);
        if (queued) {
            InterlockedAdd(counts[bin],1,rank);
            if (paths[lane].live) InterlockedAdd(remaining,1);
        }
        GroupMemoryBarrierWithGroupSync();
        if (!remaining) break;
        [unroll] for(uint j=0;j<8;++j) if (j<bin) rank+=counts[j];
        if (queued) order[rank]=lane;
        GroupMemoryBarrierWithGroupSync();
        if (!Enabled(128) || lane<remaining) {
            uint owner=order[lane];
            Walk q=paths[owner];
            if (q.live) Advance(q);
            paths[owner]=q;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    Walk result=paths[lane];
    GroupMemoryBarrierWithGroupSync();
    return result;
}


// The renderer uses a positive Vulkan viewport with Y flipped in the matrix.
// Reproject the actual ray hit, including camera jitter. Do not clamp points
// beyond the viewport to history on the border.
bool PreviousPixel(Walk w, out int2 xy) {
    xy=int2(w.id % uint(gViewport.x),w.id / uint(gViewport.x));
    if (gRun.z<2) return true;
    MotionCount(1);
    float4 clip=mul(gPreviousView,float4(w.receiver,1));
    if (!(clip.w>0 && clip.z>=0 && clip.z<=clip.w)) return false;
    float2 pixel=(clip.xy/clip.w*0.5F+0.5F)*gViewport.xy;
    if (any(pixel<0) || any(pixel>=gViewport.xy)) return false;
    MotionCount(2);
    int2 old=int2(floor(pixel));
    uint at=Record(uint(old.x)+uint(old.y)*uint(gViewport.x),1);
    float3 view=normalize(gPreviousEye.xyz-w.receiver);
    float cosine=dot(w.normal,view);
    float footprint=FrameFloat(5).x*clip.w;
    // Bound the subpixel position error on a sloping surface. A failed
    // center test invalidates spatial neighbors too, even across thin edges.
    float radius=min(0.055F,max(0.001F,0.85F*footprint/max(0.15F,cosine)));
    if (cosine<0.1F || dot(view,normalize(gEye.xyz-w.receiver))<0.95F ||
        !Matches(at,w,radius)) { MotionCount(7); return false; }
    MotionCount(3);
    if (any(old!=xy)) MotionCount(9);
    xy=old;
    return true;
}

// Diffuse GI reservoir for the first sample. Store the selected contribution
// and its normalization separately. Restrict shifts to local planar patches.
// A second diffuse continuation may be replaced only after a center
// sample passed all the normal, material, age and visibility tests.
DVE_NOINLINE float3 Resolve(Walk w, float3 avg, float variance, bool budget, out bool trusted) {
    trusted=false;
    float3 prior=0;
    uint outAt=Record(w.id,0);
    float3 selected=max(0,w.sum-w.direct), endpoint=w.endpoint, n2=w.otherNormal;
    float total=Luminance3(selected), M=1;
    uint secondary=w.secondary, age=0;
    Rng rng=w.rng;
    int2 center;
    if (gRun.z && Enabled(48) && w.surface!=kNoRow && !w.cached && PreviousPixel(w,center)) {
        [loop] for (int i=0;i<5;++i) {
            if (!Enabled(i==0 ? 16 : 32)) continue;
            int2 xy=center;
            if (i) xy+=int2(i==1 ? -1 : i==2 ? 1 : 0, i==3 ? -1 : i==4 ? 1 : 0);
            if (any(xy<0) || any(xy>=int2(gViewport.xy))) continue;
            uint at=Record(xy.x+xy.y*uint(gViewport.x),1);
            if (!Matches(at,w,0.055F)) continue;
            // 24 bits for the secondary surface, three for sample age and
            // five for M (at most 1 + 8 temporal + 4 * 2 spatial).
            uint meta=gData[at+1].w, oldAge=(meta>>5)&7u;
            if (oldAge >= (gRun.z==3 ? 2u : gRun.z==2 ? 5u : 7u)) continue;
            float4 old=asfloat(gData[at+2]);
            float3 target=asfloat(gData[at+3].xyz), norm=asfloat(gData[at+4].xyz);
            float3 value=old.xyz;
            float jac=1;
            if (gRun.z>=2 && !i && dot(norm,norm)<0.9F) {
                // Only an unoccluded environment direction can move without
                // a finite endpoint. Discard lamp, specular and glass paths.
                if (dot(target,target)<0.9F || dot(w.normal,target)<=0) continue;
                if (TraceScene(Leave(w.receiver,w.normal,target),target,gIndirect.y,kNoInstance,true).instance!=kNoInstance) {
                    MotionCount(8); continue;
                }
            } else if (i || gRun.z>=2) {
                if (dot(norm,norm)<0.9F) continue;
                float3 a=target-asfloat(gData[at].xyz), b=target-w.receiver;
                float la=length(a), lb=length(b);
                if (min(la,lb)<0.1F) continue;
                a/=la; b/=lb;
                float ca=dot(asfloat(gData[at+1].xyz),a), cb=dot(w.normal,b);
                if(min(ca,cb)<0.1F || dot(norm,a)*dot(norm,b)<=0) continue;
                jac=abs(dot(norm,b)/dot(norm,a))*(la*la)/(lb*lb);
                if(jac<0.5F || jac>2) continue;
                // In a dynamic scene, empty space up to the old endpoint
                // is insufficient. The same surface must still be there.
                bool moving=gRun.z==3;
                float3 from=Leave(w.receiver,w.normal,b);
                SceneHit h=TraceScene(from,b,moving ? lb+0.002F : lb-0.002F,kNoInstance,!moving);
                if (moving ? h.instance==kNoInstance || abs(h.t-lb)>0.002F : h.instance!=kNoInstance) {
                    MotionCount(8); continue;
                }
                if (moving && HitSurface(h)!=(meta>>8)) { MotionCount(8); continue; }
                value*=cb/ca;
            }
            float m=min(float(meta&31u), i ? 2.0F : (gRun.z>=2 ? 4.0F : 8.0F));
            float weight=Luminance3(value)*old.w*m*jac;
            // Zero-weight samples still contribute to the sample count.
            // Non-finite weights (an overflowed stored W) never enter total.
            if (!(weight>0) || !isfinite(weight)) { M+=m; continue; }
            total+=weight; M+=m;
            if (rng.Next()*total<weight) { selected=value; endpoint=target; n2=norm; secondary=meta>>8; age=oldAge+1; }
            Count(7);
            if (i) MotionCount(6);
            else {
                MotionCount(4);
                if (budget && w.centerHit && !w.cached) {
                    prior=asfloat(gData[at+5].xyz);
                    trusted=all(isfinite(prior)) && all(prior>=0);
                }
                if (uint(xy.x)+uint(xy.y)*uint(gViewport.x)!=w.id) MotionCount(5);
            }
        }
    }
    // A black selected sample has no meaningful normalization; storing
    // total/1e-8 would overflow next frame's weight to inf/NaN.
    float denom=M*Luminance3(selected);
    float W=(denom>0 && isfinite(total)) ? min(total/denom,1.0e6F) : 0.0F;
    float3 gi=selected*W;
    if (trusted) {
        // Preserve a fresh estimate at every pixel. Shorten the filter when
        // moving emitters or shadows make old outgoing radiance less reliable.
        float currentY=Luminance3(gi), priorY=Luminance3(prior);
        trusted=abs(currentY-priorY)<0.65F*(currentY+priorY)+0.05F;
        if (trusted) gi=lerp(gi,prior,gRun.z==3 ? 0.35F : 0.60F);
    }
    gData[outAt]=uint4(asuint(w.receiver),w.surface);
    gData[outAt+1]=uint4(asuint(w.normal),(secondary<<8)|(age<<5)|uint(M));
    gData[outAt+2]=asuint(float4(selected,W));
    gData[outAt+3]=asuint(float4(endpoint,variance));
    gData[outAt+4]=asuint(float4(n2,Luminance3(avg)));
    gData[outAt+5]=uint4(asuint(gi),w.tint);
    if(Enabled(64) && w.surface!=kNoRow) { uint old; InterlockedMin(gData[Slot(w.receiver,0)].x,w.id,old); }
    return (Enabled(16|32) && w.surface!=kNoRow) ? w.direct+gi : w.sum;
}

[numthreads(8,8,1)]
void main(uint3 tid:SV_DispatchThreadID, uint lane:SV_GroupIndex) {
    uint2 xy=tid.xy;
    bool valid=all(xy<uint2(gViewport.xy));
    uint id=valid ? xy.x+xy.y*uint(gViewport.x) : 0;
    // Clear only next frame's bank. The first valid read is on frame two.
    if (valid && Enabled(64))
        for (uint slot=id;slot<32768;slot+=Pixels())
            gData[16+13*Pixels()+((gRun.y+1)%3)*32768+slot].x=kNoRow;
    float2 uv=(float2(xy)+0.5F)/gViewport.xy;
    float3 camera=normalize(WorldAt(uv,0.5F)-gEye.xyz);
    uint samples=uint(gBudget.y), take=samples;
    uint prev=Record(id,1);
    if (Enabled(256) && gRun.z==1 && gRun.y>=3 && ((id+gRun.y)&3)!=0 &&
        gData[prev].w!=kNoRow && asfloat(gData[prev+3].w)<0.0025F) take=max(1u,samples/2);
    const bool budget=Enabled(4096) && Enabled(16) && samples==2 &&
        !Enabled(64|128|256|1024) && valid;
    bool filter=Filtering();
    if (valid && filter) SaveTransforms(id);
    float3 diffuseSum=0,firstShare=0;
    Walk first=(Walk)0;
    bool reuse=false;
    float3 resolved=0;
    float3 sum=0;
    float second=0;
    [loop] for(uint i=0;i<samples;++i) {
        Walk w=(Walk)0;
        w.live=valid && i<take; w.id=id; w.surface=kNoRow; w.primary=1;
        secondPath=i!=0;
        stopAtDirect=budget && secondPath && reuse;
        w.origin=w.before=gEye.xyz; w.direction=camera; w.reach=gGround.w*1.5F;
        w.carried=1; w.scale=1; w.delta=1; w.inside=kNoRow; w.within=kNoInstance;
        w.rng.state=(id*1973u+i*9277u+gRun.y*26699u)*0x9e3779b9u|1u;
        primaryDiffuse=primaryTotal=primaryShare=0;
        w=RunPath(w,lane);
        if (filter && valid) {
            diffuseSum+=primaryDiffuse+max(0,w.sum-primaryTotal)*primaryShare;
            if (!i) {
                firstShare=primaryShare;
                FindHistory(xy);
                if (Enabled(32768) && samples>1 && StablePixel(w.sum,id)) {
                    take=max(1u,samples/2);
                    MotionCount(13);
                }
            }
        }
        if (!i) {
            first=w;
            if (budget) {
                resolved=Resolve(first,first.sum,0,true,reuse);
                // A one-sample budget already removed the second path.
                if (take==1) reuse=false;
            }
        }
        sum+=w.sum;
        second+=Luminance3(w.sum)*Luminance3(w.sum);
    }
    if(!valid) return;
    float3 avg=sum/take;
    float y=Luminance3(avg);
    float variance=max(0,second/take-y*y);
    if (gRun.z==1 && Enabled(256)) {
        float diff=y-asfloat(gData[prev+4].w);
        variance=lerp(asfloat(gData[prev+3].w),variance+diff*diff,0.25F);
    }
    float3 color=avg;
    if (budget) {
        color+=(resolved-first.sum)/take;
        if (reuse) color+=(resolved-first.direct)/take;
    } else if(Enabled(16|32|64|256)) {
        bool unused;
        color+=(Resolve(first,avg,variance,false,unused)-first.sum)/take;
    }
    if (filter) {
        float3 diffuse=clamp(diffuseSum/take+(color-avg)*firstShare,0,max(0,color));
        StoreFilter(id,diffuse,max(0,color-diffuse));
    }
    if (!id) {
        gData[0].y=uint(gViewport.x);
        gData[0].z=filter ? FilterRow(0,0) : 0;
        gData[0].w=uint(gViewport.y);
    }
    gData[16+id]=asuint(float4(color,1));
}
