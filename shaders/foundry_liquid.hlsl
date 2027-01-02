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
// Compact the occupancy map once for all pressure, correction and viscosity
// queries. The order of spans can vary. IDs within each span stay ascending,
// preserving floating point summation order. Each parcel belongs to one span.
static const uint cells=24*25*24, allocator=base+cells*stride;
static const uint spanBase=allocator+1, idBase=spanBase+cells;
void compact(uint cell) {
    if(cell>=cells)return;
    uint at=base+cell*stride;
    uint count=0;
    [unroll]for(uint k=0;k<2;k++) {
        uint mask=words[at+k];
        [loop]while(mask) {
            count+=countbits(words[at+2+32*k+firstbitlow(mask)]);
            mask&=mask-1;
        }
    }
    uint start=0;
    if(count) InterlockedAdd(words[allocator],count,start);
    words[spanBase+cell]=start|(count<<16);
    [unroll]for(uint k=0;k<2;k++) {
        uint mask=words[at+k];
        [loop]while(mask) {
            uint block=k*32+firstbitlow(mask);
            uint occupants=words[at+2+block];
            [loop]while(occupants) {
                words[idBase+start++]=block*32+firstbitlow(occupants);
                occupants&=occupants-1;
            }
            mask&=mask-1;
        }
    }
}
void interact(uint i,uint j,float3 p,float3 v0,float lambda,
              inout float rho,inout float3 grad,inout float norm2,inout float3 delta) {
    if(i==j) return;
    float3 r=p-load3(2,j);
    float r2=dot(r,r);
    if(r2>=h*h || r2<1.e-14) return;
    float d=sqrt(r2), q=d/h;
    float3 g=r*(spiky*(1-q)*(1-q)/d);
    if(passId==3) { rho+=weight(q); grad+=g; norm2+=dot(g,g); }
    if(passId==4) {
        float a=weight(q)/weight(.3); a*=a;
        delta+=g*(lambda+asfloat(words[j*4+3])-.000002*a*a);
    }
    if(passId==7) delta+=(load3(3,j)-v0)*weight(q);
}
[numthreads(64,1,1)]
void main(uint i:SV_DispatchThreadID) {
    if(passId==1) {
        if(i<cells*stride) words[base+i]=0;
        if(dims.y && !i) words[allocator]=0;
        return;
    }
    if(passId==9) {compact(i);return;}
    if(i>=N) return;
    if(passId==8){
        uint stepIndex=dims.x;
        uint offset=stepIndex<=100?(100-stepIndex)*8:(800+8*(stepIndex-101))%N;
        if(stepIndex && (i<offset||i>=offset+8))return;
        float3 v,p;
        if(!stepIndex && i>=800) {
            float a=2.399963*(i-800),r=.0206*sqrt(float(i-800));
            p=float3(1.05+r*cos(a),.023,.74+r*sin(a));
            v=float3(.07*sin(a),0,.07*cos(a));
        }else{
            float age=stepIndex?0:float(i/8)*dt;
            float t0=stepIndex?stepIndex*dt:-age;
            float u=float(i%4)-1.5,t=float((i/4)%2)-.5;
            v=float3(-1.57+.035*t+.08*sin(15*t0),2.2+.07*t+.13*sin(24*t0),.93+.05*u+.08*cos(31*t0));
            p=float3(2.075+.024*t,1.5+.034*t,-.1+.041*u)+age*v;
            p.y-=4.905*age*age;v.y-=9.81*age;
        }
        p=clamp(p,float3(.27,.023,-.36),float3(2.11,2.3,1.72));
        p.y=max(p.y,floorAt(p));store3(0,i,p);store3(1,i,v);
        words[i*4+3]=words[4*(N+i)+3]=0;
        return;
    }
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
        int3 n=c+int3(x,y,z);
        if(any(n<0)||any(n>=int3(24,25,24))) continue;
        uint at=cellStart(n);
        if(dims.y) {
            uint span=words[spanBase+(at-base)/stride];
            [loop]for(uint k=0;k<(span>>16);k++)
                interact(i,words[idBase+(span&65535)+k],p,v0,lambda,rho,grad,norm2,delta);
            continue;
        }
        [loop] for(uint halfId=0;halfId<2;halfId++) {
            uint blocks=words[at+halfId];
            [loop] while(blocks) {
                uint block=32*halfId+firstbitlow(blocks);
                blocks&=blocks-1;
                uint occupants=words[at+2+block];
                [loop] while(occupants) {
                    uint j=32*block+firstbitlow(occupants);
                    occupants&=occupants-1;
                    interact(i,j,p,v0,lambda,rho,grad,norm2,delta);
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
