// Spatiotemporal path filter. Two banks of four rows per pixel follow the
// reservoir storage. Camera samples are never shared across dispatch lanes.
bool Filtering() { return Enabled(16384) && !Enabled(128|1024|64|256); }
uint FilterRow(uint id,uint prev) {
    return 16+13*Pixels()+98304+4*(id+((gRun.y^prev)&1)*Pixels());
}
// TLAS order can change every frame. Index transforms by stable surface range.
uint TransformRow(uint first,uint prev) {
    uint count=(FrameRow(0).y-FrameRow(0).x)/kSurfaceRows;
    // A zero-surface instance names the next instance's first surface, and
    // the last such instance names count itself; clamp so the row stays
    // inside the transform banks the host allocated.
    uint slot=count ? min(first,count-1) : 0;
    return FilterRow(0,gRun.y&1)+8*Pixels()+3*(slot+((gRun.y^prev)&1)*count);
}
void SaveTransforms(uint id) {
    uint count=(FrameRow(0).y-FrameRow(0).x)/kSurfaceRows;
    for(uint i=id;i<FrameRow(2).y;i+=Pixels()) {
        if (InstanceTrees(i).w>=count) continue; // no surfaces, no transform slot
        uint at=TransformRow(InstanceTrees(i).w,0);
        [unroll] for(uint j=0;j<3;++j) gData[at+j]=FrameRow(FrameRow(2).x+i*kInstanceRows+j);
    }
}
static float3 primaryDiffuse,primaryTotal,primaryShare;
static float3 receiverPos,receiverNormal;
static float filterRoughness;
static uint filterSurface=kNoRow,filterTint,filterInstance;
static uint historyAt=0,historyAge=0;
static float2 velocity;

// Use the local-space point on the rigid instance to recover both camera and
// object motion. Pose/bulk changes invalidate history on the host.
void FindHistory(uint2 xy) {
    if (!gRun.z || filterSurface==kNoRow) return;
    float3 p=receiverPos;
    if (gRun.z==3) {
        uint base=TransformRow(InstanceTrees(filterInstance).w,1);
        float4 local=float4(IntoInstance(filterInstance,p-InstancePlace(filterInstance)),1);
        p=float3(dot(asfloat(gData[base]),local),dot(asfloat(gData[base+1]),local),dot(asfloat(gData[base+2]),local));
    }
    float4 clip=mul(gPreviousView,float4(p,1));
    if (!(clip.w>0 && clip.z>=0 && clip.z<=clip.w)) return;
    float2 pixel=(clip.xy/clip.w*.5F+.5F)*gViewport.xy;
    if (any(pixel<0) || any(pixel>=gViewport.xy)) return;
    velocity=pixel-(float2(xy)+.5F);
    uint at=FilterRow(uint(pixel.x)+uint(pixel.y)*uint(gViewport.x),1);
    uint4 a=gData[at],b=gData[at+1];
    if (a.w!=filterSurface || b.w!=filterTint) return;
    // A non-finite stored position passes every comparison below; reject
    // it so one bad sample cannot keep its history alive forever.
    if (!all(isfinite(asfloat(a.xyz))) || !all(isfinite(asfloat(b.xyz)))) return;
    float3 difference=asfloat(a.xyz)-p;
    float footprint=max(.0002F,FrameFloat(5).x*clip.w);
    float slope=max(.15F,abs(dot(receiverNormal,normalize(gPreviousEye.xyz-p))));
    if (dot(asfloat(b.xyz),receiverNormal)<.975F || abs(dot(difference,receiverNormal))>max(.001F,.08F*footprint)
        || length(difference)>min(.18F,footprint/slope)) return;
    historyAt=at;
    historyAge=uint(asfloat(gData[at+2].w)) & 31;
    MotionCount(11);
    if (dot(velocity,velocity)>.25F) MotionCount(12);
}

float4 Accumulate(float3 fresh,float4 old,float age,float limit) {
    // NaN history would otherwise blend into every later frame at any
    // weight, and one non-finite fresh sample would poison good history.
    if (!all(isfinite(fresh))) fresh=0;
    if (!all(isfinite(old))) return float4(fresh,0);
    float a=Luminance3(fresh), b=Luminance3(old.rgb);
    // A single rare lamp sample can be many stops brighter than its
    // neighbors. Bound the old lobe before estimating variance so that the
    // outlier cannot inflate its own acceptance window for many frames.
    float ceiling=2.F*a+.08F;
    if (b>ceiling) { old.rgb*=ceiling/b; b=ceiling; }
    float diff=a-b;
    float sigma=min(.25F*(a+b)+.04F,sqrt(max(0,old.w)));
    float confidence=saturate(1.4F-abs(diff)/(.15F+.65F*(a+b)+2*sigma));
    float blend=min(age/(age+1),limit)*confidence;
    return float4(lerp(fresh,old.rgb,blend),min(60000.F,lerp(diff*diff,old.w,.8F)));
}
void StoreFilter(uint id,float3 diffuse,float3 specular) {
    uint at=FilterRow(id,0);
    gData[at]=uint4(asuint(receiverPos),filterSurface);
    if (filterSurface==kNoRow) return;
    gData[at+1]=uint4(asuint(receiverNormal),filterTint);
    float4 d=float4(diffuse,0),s=float4(specular,0);
    if (historyAge) {
        float4 oldD=asfloat(gData[historyAt+2]);
        oldD.w=floor(oldD.w/32.F)/1024.F;
        float speed=length(velocity);
        d=Accumulate(diffuse,oldD,historyAge,lerp(.93F,.76F,saturate(speed*.08F)));
        s=Accumulate(specular,asfloat(gData[historyAt+3]),historyAge,
            lerp(.12F,.83F,filterRoughness)/(1+.07F*speed));
    }
    d.w=round(min(511.F,d.w)*1024.F)*32+min(16u,historyAge+1);
    gData[at+2]=asuint(d);
    gData[at+3]=asuint(s);
}
bool StablePixel(float3 fresh,uint id) {
    // Reserve a rotating quarter of stable pixels for a second observation.
    if (historyAge<3 || filterRoughness<.45F || ((id+gRun.y)&3)==0 || length(velocity)>12) return false;
    float4 d=asfloat(gData[historyAt+2]),s=asfloat(gData[historyAt+3]);
    float y=Luminance3(d.rgb+s.rgb);
    float v=floor(d.w/32.F)/1024.F+s.w;
    return v<.012F*(1+y*y) && abs(Luminance3(fresh)-y)<.09F*(1+y);
}
