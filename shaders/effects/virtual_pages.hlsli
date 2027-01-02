// One immutable read bank and one write bank. Only the winning lane
// writes a slot. No invocation reads a payload under construction.
// Each slot holds four rows and a full tag. Collisions use exact backing.
uint PageSlot(uint key, uint pool) {
    uint hash = (key ^ (pool*0x9e3779b9u)) * 0x85ebca6bu;
    hash ^= hash >> 16;
    // Fixed partitions for the control. Shared mode lets any class
    // consume the budget, including weather in largely empty scenes.
    uint slot = hash % gVirtual.z;
    if ((gVirtual.x & 64u)==0 && (gVirtual.x & 60u)==60u)
        slot = (firstbitlow(pool)-2u)*(gVirtual.z/4u) + hash % (gVirtual.z/4u);
    return slot;
}
bool Probe(uint key, uint pool, out uint src, out uint dst) {
    uint slot=PageSlot(key,pool);
    src=gVirtual.y+5u*(slot+((gVirtual.w^1u)&1u)*gVirtual.z);
    dst=gVirtual.y+5u*(slot+(gVirtual.w&1u)*gVirtual.z);
    uint4 tag=gData[src];
    return tag.x+1u==gVirtual.w && tag.y==key && tag.z==pool && tag.x!=0;
}
bool Claim(uint dst, uint key, uint pool, bool hit) {
    uint old;
    InterlockedExchange(gData[dst].x,gVirtual.w,old);
    if(old==gVirtual.w) return false;
    gData[dst].y=key;
    gData[dst].z=pool;
    gData[dst].w=0;
    if(gVirtual.x & 128u) InterlockedAdd(gData[firstbitlow(pool)+uint(hit)*4u].z,1u);
    return true;
}
// Face records and texel tiles stay in their original bit representation.
uint4 VirtualRow(uint base, uint index, uint count, uint pool) {
    if (!(gVirtual.x & pool)) return gEffectsBulk[base+index];
    uint src,dst;
    bool hit=Probe(base,pool,src,dst);
    if(Claim(dst,base,pool,hit)) {
        [unroll] for(uint j=0;j<4u;j++) {
            uint k=min(j,count-1u);
            gData[dst+1u+j]=hit ? gData[src+1u+k] : gEffectsBulk[base+k];
        }
    }
    return hit ? gData[src+1u+index] : gEffectsBulk[base+index];
}
uint4 PicturePage(uint row,uint offset,uint rows) {
    const uint first=offset & ~3u;
    return VirtualRow(row+first,offset-first,min(4u,rows-first),8u);
}
