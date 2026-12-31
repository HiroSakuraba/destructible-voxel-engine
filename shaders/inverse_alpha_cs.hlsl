// Clamp-to-edge bilinear least squares. Each workgroup owns 8x8 texels.
// Four redundant border texels make all four iterations independent of other groups.
[[vk::binding(0,0)]] StructuredBuffer<uint> source : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<uint> outputAlpha : register(u1);
groupshared float a[16][16];
[numthreads(16,16,1)]
void main(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    int2 size=int2(source[0],source[1]);
    int2 tile=int2(group.xy)*8-4;
    int2 p=tile+int2(lane.xy);
    int2 q=clamp(p,0,size-1);
    int2 local=int2(lane.xy);
    a[local.y][local.x]=source[2+q.y*size.x+q.x];
    const int first=2+size.x*size.y;
    // B^T times the fine target. The clamp folds the end weights into the endpoints.
    const float weights[4]={.25,.75,.75,.25};
    float rhs=0;
    [unroll] for (int y=0;y<4;++y)
    [unroll] for (int x=0;x<4;++x) {
        const int2 f=clamp(2*q+int2(x,y)-1,0,2*size-1);
        rhs+=weights[x]*weights[y]*source[first+f.y*2*size.x+f.x];
    }
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (int k=1;k<=4;++k) {
        const bool active=all(local>=k) && all(local<16-k) && all(q==p);
        float next=0;
        if (active) {
            // B^T B is separable with taps 3/8, 5/4, 3/8.
            float value=0;
            [unroll] for (int j=-1;j<=1;++j)
            [unroll] for (int i=-1;i<=1;++i) {
                int2 n=clamp(q+int2(i,j),0,size-1)-tile;
                value+=(i==0?1.25:.375)*(j==0?1.25:.375)*a[n.y][n.x];
            }
            next=floor(clamp(a[local.y][local.x]-.18*(value-rhs),0.,255.)+.5);
        }
        GroupMemoryBarrierWithGroupSync();
        if (active) a[local.y][local.x]=next;
        GroupMemoryBarrierWithGroupSync();
    }
    if (all(local>=4) && all(local<12) && all(p==q))
        outputAlpha[p.y*size.x+p.x]=(uint)a[local.y][local.x];
}
