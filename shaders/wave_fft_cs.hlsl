// One group per row. Both passes transpose, restoring the original orientation.
// Header contains N, sign and N/2 precomputed roots. Shared storage stays within 16 KiB.
[[vk::binding(0,0)]] StructuredBuffer<float2> inputField : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<float2> outputField : register(u1);
groupshared float2 row[2048];
[numthreads(256,1,1)]
void main(uint3 group : SV_GroupID, uint tid : SV_GroupIndex) {
    uint n=uint(inputField[0].x);
    float signF=inputField[0].y;
    if (group.x==0 && tid==0) outputField[0]=inputField[0];
    uint bits=firstbithigh(n);
    for (uint i=tid;i<n;i+=256)
        row[reversebits(i)>>(32-bits)]=inputField[1+n/2+group.x*n+i];
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint m=1;m<n;m<<=1) {
        for (uint k=tid;k<n/2;k+=256) {
            uint j=k&(m-1), a=2*k-j;
            float2 root=inputField[1+j*(n/(2*m))];
            float cs=root.x, sn=signF*root.y;
            float2 u=row[a], v=row[a+m];
            float2 t=float2(v.x*cs-v.y*sn,v.x*sn+v.y*cs);
            row[a]=u+t;
            row[a+m]=u-t;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (group.x==0)
        for (uint j=tid;j<n/2;j+=256) outputField[1+j]=inputField[1+j];
    for (uint x=tid;x<n;x+=256)
        outputField[1+n/2+x*n+group.x]=row[x]*(signF>0 ? rcp(float(n)) : 1.0);
}
