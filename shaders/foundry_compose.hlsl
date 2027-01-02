// Producer buffers are bound on the graphics queue. No staging of evolving state.
// pass 0 reset, 1 feed, 2 pack, 3 project, 4 rank/bin, 5 film, 6 BVH, 7 clock.
cbuffer Setup : register(b0) {
    uint3 shape; uint stage;
    float4x4 vp;
    float4 eyeFocal, screenTime, smoke, sun;
    uint4 config; // flags, CPU particle count, slots, tile count
    uint4 offsets; // tile bitmaps, sorted records, scratch, optical tree
};
RWStructuredBuffer<uint> dst : register(u1);
RWStructuredBuffer<float4> gas : register(u2);
RWStructuredBuffer<uint> water : register(u3);
RWStructuredBuffer<float4> spray : register(u4);
StructuredBuffer<uint> host : register(t5);
#define GN ((shape.x+1)*(shape.y+1)*(shape.z+1))
#define NG (shape.x*shape.y*shape.z)
uint gi(uint3 p){return p.x+(shape.x+1)*(p.y+(shape.y+1)*p.z);}
uint3 coord(uint id){return uint3(id%shape.x,id/shape.x%shape.y,id/(shape.x*shape.y));}
float noiseHash(int3 p){
    uint h=uint(p.x)*0x8da6b343u ^ uint(p.y)*0xd8163841u ^ uint(p.z)*0xcb1ab31fu;
    h^=h>>13;h*=0x5bd1e995u;h^=h>>15;
    return (h&0xffffffu)/16777215.;
}
float noise3(float3 p){
    int3 b=int3(floor(p));float3 f=smoothstep(0.,1.,frac(p));float s=0;
    [unroll]for(int i=0;i<8;i++){
        int3 v=int3(i&1,(i>>1)&1,i>>2);
        float3 k=lerp(1-f,f,float3(v));s+=k.x*k.y*k.z*noiseHash(b+v);
    }
    return s;
}
float eddy(float2 p,float seed,float clock) {
    float width=shape.x*smoke.x;
    return 1.3*noise3(float3(p*8/width,seed)+float3(0,-.9,.7)*clock)
          +.7*noise3(float3(p*18/width,seed+40)+float3(0,-1.8,1.3)*clock)-1;
}
void feed(uint id) {
    if(id>=NG)return;
    uint3 c=coord(id);uint j=gi(c);
    // Row 3 is scratch until gas advection starts. One thread per kick.
    gas[3*GN+j]=0;
    float4 state=gas[2*GN+j];
    state.y=host[id];
    gas[2*GN+j]=state;
    if(host[id]!=0)return;
    float3 p=(float3(c)+.5)*smoke.x;
    float clock=gas[14*GN].x;
    float4 a=gas[GN+j];
    float r=length(p.xz-.5*shape.x*smoke.x)/smoke.y;
    if(p.y<=max(2*smoke.x,.3*smoke.y)&&r<1){
        float f=1.9/smoke.y;
        float patch=noise3(float3(p.x*f,clock*1.6,p.z*f));
        float strength=(1-smoothstep(.6,1.,r))*(.2+smoothstep(.25,.7,patch));
        a.z=max(a.z,min(.5*strength,.6));
        a.y=max(a.y,.95*saturate(1.5*strength));
        float4 b=gas[2*GN+j];b.x=max(b.x,(.8-a.z)*saturate(strength));
        gas[2*GN+j]=b; gas[GN+j]=a;
    }
    float amount=saturate(2*a.x+a.w+1.4*a.y);
    if(amount>=.02){
        float3 force=float3(eddy(p.zy,3,clock),.6*eddy(p.xz,17,clock),eddy(p.xy,29,clock))*amount*smoke.z*screenTime.z;
        gas[3*GN+j]=float4(force,0);
    }
}
float visibility(int3 c,float3 d){
    float optical=0;
    [loop]for(int k=0;k<32;k++){
        int3 q=c+int3(round(d*(.5+2*k)));
        if(any(q<0)||any(q>=int3(shape)))break;
        float4 a=gas[GN+gi(q)];
        optical+=dot(a.xw,float2(smoke.w,sun.w))*(k?2.:.5);
    }
    return exp(-optical*smoke.x);
}
void volume(uint id){
    if(id>=NG)return;
    if((config.x&1)==0){dst[id*2]=host[id*2];dst[id*2+1]=host[id*2+1];return;}
    uint3 c=coord(id);float4 a=gas[GN+gi(c)];
    float3 f=min(float3(c.x,shape.y,c.z),float3(shape-c-1));
    float show=smoothstep(.5,5.5,.5+min(f.x,min(f.y,f.z)));
    dst[2*id]=f32tof16(a.x*show)|(f32tof16(a.w*show)<<16);
    dst[2*id+1]=uint(round(saturate((293+1000*a.y)/4096)*65535))|
        (uint(round(255*visibility(c,sun.xyz)))<<16)|(uint(round(255*visibility(c,float3(0,1,0))))<<24);
}
float4 readCPU(uint b){return asfloat(uint4(host[b],host[b+1],host[b+2],host[b+3]));}
float3 liquidPos(uint j){uint b=j*4;return asfloat(uint3(water[b],water[b+1],water[b+2]));}
void save4(uint b,float4 a){uint4 v=asuint(a);dst[b]=v.x;dst[b+1]=v.y;dst[b+2]=v.z;dst[b+3]=v.w;}
float4 project(float3 p){
    float4 q=mul(vp,float4(p,1));
    return float4((.5+.5*q.xy/q.w)*screenTime.xy,q.w,q.z/q.w);
}
uint morton(uint x){
    x=(x|(x<<16))&0x030000ffu;x=(x|(x<<8))&0x0300f00fu;
    x=(x|(x<<4))&0x030c30c3u;return (x|(x<<2))&0x09249249u;
}
uint scratch(uint j){return offsets.z+j*16;}
uint depthKey(uint j){return offsets.z+16*config.z+j;}
uint sortKey(uint j){return offsets.z+17*config.z+j;}
uint sorted(uint j){return offsets.z+18*config.z+j;}
void prepare(uint id){
    uint j=id;
    float4 a=0,b=0,c=0;uint kind=0;
    if(j<config.y) {
        uint k=(config.x&1?NG:NG*2)+j*13;
        a=readCPU(k);b=readCPU(k+4);c=readCPU(k+8);kind=host[k+12];
    }else{
        j-=config.y;
        if((config.x&2)&&j<2145) {
            a=spray[3*j];b=spray[3*j+1];c=spray[3*j+2];
            kind=j<225?0:j<385?1:j<700?2:j<2050?3:4;
        }else{
            if(config.x&2)j-=2145;
            a=float4(liquidPos(j),.049);
            b=float4(a.xyz-.004*liquidPos(2048+j),.54);
            c=float4(.14,.47,.71,0);kind=5;
        }
    }
    float4 p=project(a.xyz),t=project(b.xyz);
    float z=length(a.xyz-eyeFocal.xyz);
    uint k=scratch(id);
    bool valid=a.w>0&&b.w>0&&p.z>.01&&t.z>.01&&p.w>=0&&p.w<=1;
    dst[depthKey(id)]=valid?asuint(z):0xffffffffu;
    save4(k,float4(p.xy,t.xy));save4(k+4,float4(a.xyz,z));
    save4(k+8,float4(c.xyz,b.w));save4(k+12,float4(max(.75,a.w*eyeFocal.w/p.z),c.w,kind,a.w));
    if(config.x&8){
        bool drop=a.w>0 && (kind==3 || (kind==5 && a.y>=.085));
        uint3 v=uint3(saturate((a.xyz+float3(0,0,.5))*.4)*1023);
        dst[sortKey(id)]=drop?morton(v.x)|(morton(v.y)<<1)|(morton(v.z)<<2):0xffffffffu;
    }
}
void rankTile(uint i){
    uint key=dst[depthKey(i)],rank=0,order=0;
    uint m=(config.x&8)?dst[sortKey(i)]:0xffffffffu;
    if(key==0xffffffffu && m==0xffffffffu)return;
    [loop]for(uint j=0;j<config.z;j++){
        uint k=dst[depthKey(j)];rank+=(k<key || (k==key && j<i))?1:0;
        if(m!=0xffffffffu){uint a=dst[sortKey(j)];order+=(a<m || (a==m && j<i))?1:0;}
    }
    if(m!=0xffffffffu){dst[sorted(order)]=i; InterlockedMax(dst[sorted(config.z)],order+1);}
    if(key==0xffffffffu)return;
    uint k=scratch(i);
    [unroll]for(uint t=0;t<16;t++) dst[offsets.y+16*rank+t]=dst[k+t];
    float2 p=asfloat(uint2(dst[k],dst[k+1])),q=asfloat(uint2(dst[k+2],dst[k+3]));
    float r=asfloat(dst[k+12]);
    int2 grid=(int2(screenTime.xy)+15)/16;
    int2 lo=clamp(int2(floor((min(p,q)-r)/16)),0,grid),hi=clamp(int2(floor((max(p,q)+r)/16))+1,0,grid);
    for(int y=lo.y;y<hi.y;y++)for(int x=lo.x;x<hi.x;x++){
        uint words=(config.z+31)/32;
        uint at=offsets.x+(x+grid.x*y)*(words+(words+31)/32);
        InterlockedOr(dst[at+(rank>>5)],1u<<(rank&31));
        InterlockedOr(dst[at+words+(rank>>10)],1u<<((rank>>5)&31));
    }
}
void film(uint id){
    if(id>=4096)return;
    float h=0;float2 p=float2(id%64,id/64);
    if(config.x&4) [loop] for(uint j=0;j<2048;j++) {
        float3 a=liquidPos(j);
        if(a.y<.085){
            float2 delta=p-(a.xz-float2(.15,-.45))/.035;
            float w=saturate(1-dot(delta,delta)/9);
            h+=.0068*w*w*w;
        }
    }
    // CPU liquid in a resident frame: pool film from the host particles
    // (kind 5), same kernel as the GPU-liquid film above.
    if(config.x&16) [loop] for(uint j=0;j<config.y;j++) {
        uint k=(config.x&1?NG:NG*2)+j*13;
        if(host[k+12]!=5) continue;
        float3 a=readCPU(k).xyz;
        if(a.y<.085){
            float2 delta=p-(a.xz-float2(.15,-.45))/.035;
            float w=saturate(1-dot(delta,delta)/9);
            h+=.0068*w*w*w;
        }
    }
    dst[offsets.w+1+id]=asuint(min(.082,h));
    if(!id)dst[offsets.w]=4097;
}
// Perfect binary BVH, four Morton-ordered spheres per leaf. Child subtrees
// occupy exactly 8*(2*leaves-1)+16*leaves words in preorder.
void build(uint id){
    if(id>=1023)return;
    uint level=firstbithigh(id+1),leaves=512u>>level;
    uint first=(id+1-(1u<<level))*leaves;
    uint ptr=offsets.w+4097+level*8+first*32-8*countbits(first);
    uint end=min(dst[sorted(config.z)],4*(first+leaves));
    float3 lo=1e5,hi=-1e5;
    for(uint i=4*first;i<end;i++){
        uint k=scratch(dst[sorted(i)]);
        float3 p=asfloat(uint3(dst[k+4],dst[k+5],dst[k+6]));
        float r=asfloat(dst[k+14])==5?.025:asfloat(dst[k+15]);
        lo=min(lo,p-r);hi=max(hi,p+r);
        if(leaves==1)save4(ptr+8+4*(i-4*first),float4(p,r));
    }
    uint n=leaves==1 && end>4*first?end-4*first:0;
    if(end<=4*first)lo=hi=float3(500,501,502);
    save4(ptr,float4(lo,hi.x));dst[ptr+4]=asuint(hi.y);dst[ptr+5]=asuint(hi.z);
    dst[ptr+6]=32*leaves-8;dst[ptr+7]=n;
}
[numthreads(64,1,1)]
void main(uint id:SV_DispatchThreadID){
    if(stage==0 && id<GN){
        gas[id]=0;gas[id+GN]=0;gas[id+2*GN]=0;
        if(id==0)gas[14*GN]=0;
        uint3 c=uint3(id%(shape.x+1),id/(shape.x+1)%(shape.y+1),id/((shape.x+1)*(shape.y+1)));
        if(all(c<shape))gas[id+2*GN]=float4(0,host[c.x+shape.x*(c.y+shape.y*c.z)],0,0);
    }
    if(stage==1)feed(id);
    // Gather both half-cell contributions into each MAC face without atomics.
    if(stage==8 && id<GN){
        uint3 p=uint3(id%(shape.x+1),id/(shape.x+1)%(shape.y+1),id/((shape.x+1)*(shape.y+1)));
        float3 kick=0;
        if(all(p<shape))kick=gas[3*GN+id].xyz;
        if(p.x && all(p.yz<shape.yz))kick.x+=gas[3*GN+id-1].x;
        if(p.y && all(p.xz<shape.xz))kick.y+=gas[3*GN+id-(shape.x+1)].y;
        if(p.z && all(p.xy<shape.xy))kick.z+=gas[3*GN+id-(shape.x+1)*(shape.y+1)].z;
        gas[id]+=float4(kick,0);
    }
    // Each 4^3 block owns all interpolation footprints with a low
    // corner in the block. Test the packed half values used at draw time.
    if(stage==9) {
        uint3 n=(shape+3)>>2;
        if(id>=n.x*n.y*n.z)return;
        uint3 start=4*uint3(id%n.x,(id/n.x)%n.y,id/(n.x*n.y));
        uint bits=0;
        [loop]for(uint z=0;z<=4;z++) [loop]for(uint y=0;y<=4;y++) {
            uint3 p=min(start+uint3(0,y,z),shape-1);
            uint base=p.x+shape.x*(p.y+shape.y*p.z);
            [unroll]for(uint x=0;x<=4;x++) bits|=dst[2*(base+min(x,shape.x-1-p.x))];
        }
        dst[sorted(config.z)+1+id]=bits;
        return;
    }
    if(stage==2) {
        volume(id);
        if(id<offsets.y-offsets.x)dst[offsets.x+id]=0;
        if(!id)dst[sorted(config.z)]=0;
    }
    if(stage==3 && id<config.z) prepare(id);
    if(stage==4 && id<config.z) rankTile(id);
    if(stage==5)film(id);
    if(stage==6)build(id);
    if(stage==7 && id==0)gas[14*GN]=gas[14*GN]+float4(screenTime.z,0,0,0);
}
