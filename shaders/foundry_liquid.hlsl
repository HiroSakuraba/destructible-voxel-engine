// Incompressible free-surface PBF. One thread per parcel. Each grid cell
// has a bitmap of occupant IDs and two summary words, avoiding both a
// fixed neighbor cap and nondeterministic floating point accumulation.
cbuffer Parameters : register(b0) { uint3 dims; uint passId; uint4 apron[8]; };
RWStructuredBuffer<uint> words : register(u1);
static const uint N=2048, stride=66, base=N*16;
static const float dt=1.0/120.0, h=.10, spacing=.035;
static const float massRatio=spacing*spacing*spacing; // particle mass / rest density
static const float poly=1.56668147 * massRatio/(h*h*h), spiky=-14.3239449 * massRatio/(h*h*h*h);
float3 load3(uint field,uint i) {
    uint j=4*(N*field+i);
    return asfloat(uint3(words[j],words[j+1],words[j+2]));
}
void store3(uint field,uint i,float3 p) {
    uint j=4*(N*field+i);
    words[j]=asuint(p.x);words[j+1]=asuint(p.y);words[j+2]=asuint(p.z);
}
float floorAt(float3 p) {
    uint i=(int(floor(p.z*10))+4)*20+int(p.x*10)-2;
    return .023+.1*((apron[i/64][(i/16)%4]>>(2*(i%16)))&3);
}
float3 contact(float3 p,float3 from) {
    p=clamp(p,float3(.27,.023,-.36),float3(2.11,2.3,1.72));
    float height=floorAt(p);
    if(p.y<height && from.y<height-.0001) {
        p.xz=from.xz; height=floorAt(p);
    }
    p.y=max(height,p.y);
    return p;
}
int3 cellOf(float3 p) { return int3((p+float3(0,0,.5))/h); }
uint cellStart(int3 c) {return base+(c.x+24*(c.y+25*c.z))*stride;}
float weight(float q) { float a=1-q*q; return poly*a*a*a; }
[numthreads(64,1,1)]
void main(uint i:SV_DispatchThreadID) {
    if(passId==1) { if(i<24*25*24*stride) words[base+i]=0; return; }
    if(i>=N) return;
    if(passId==0) {
        float3 v=load3(1,i)+float3(0,-9.81*dt,0);
        store3(2,i,contact(load3(0,i)+v*dt,load3(0,i)));
        return;
    }
    float3 p=load3(2,i);
    int3 c=cellOf(p);
    if(passId==2) {
        uint at=cellStart(c), block=i>>5;
        InterlockedOr(words[at+(block>>5)],1u<<(block&31));
        InterlockedOr(words[at+2+block],1u<<(i&31));
        return;
    }
    if(passId==5) {store3(2,i,load3(3,i)); return;}
    if(passId==6) {store3(3,i,(p-load3(0,i))*120);return;}
    // 3: pressure multiplier, 4: simultaneous position correction,
    // 7: XSPH viscosity using the final projected velocity.
    float rho=poly, norm2=0;
    float3 grad=0, delta=0, v0=load3(3,i);
    float lambda=asfloat(words[i*4+3]);
    [loop] for(int z=-1;z<=1;z++) [loop] for(int y=-1;y<=1;y++) [loop] for(int x=-1;x<=1;x++) {
        uint at=cellStart(c+int3(x,y,z));
        [loop] for(uint halfId=0;halfId<2;halfId++) {
            uint blocks=words[at+halfId];
            [loop] while(blocks) {
                uint block=32*halfId+firstbitlow(blocks);
                blocks&=blocks-1;
                uint occupants=words[at+2+block];
                [loop] while(occupants) {
                    uint j=32*block+firstbitlow(occupants);
                    occupants&=occupants-1;
                    if(i==j) continue;
                    float3 r=p-load3(2,j);
                    float r2=dot(r,r);
                    if(r2>=h*h || r2<1.e-14) continue;
                    float d=sqrt(r2), q=d/h;
                    float3 g=r*(spiky*(1-q)*(1-q)/d);
                    if(passId==3) { rho+=weight(q); grad+=g; norm2+=dot(g,g); }
                    if(passId==4) {
                        float a=weight(q)/weight(.3); a*=a;
                        delta+=g*(lambda+asfloat(words[j*4+3])-.000002*a*a);
                    }
                    if(passId==7) delta+=(load3(3,j)-v0)*weight(q);
                }
            }
        }
    }
    if(passId==3) {
        words[i*4+3]=asuint(-max(rho-1,0.)/(norm2+dot(grad,grad)+80));
        words[4*(N+i)+3]=asuint(rho);
    } else if(passId==4) {
        store3(3,i,contact(p+delta*min(1.,.012/max(length(delta),1.e-8)),load3(0,i)));
    } else {
        float3 v=v0+delta*.055;
        if(p.y<=floorAt(p)+.00001) {
            float incoming=load3(1,i).y;
            if(incoming<-1) v.y=max(v.y,-.23*incoming);
            v.xz*=.94;
        }
        store3(0,i,p);
        store3(1,i,v);
    }
}
