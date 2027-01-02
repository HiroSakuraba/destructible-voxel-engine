// Staggered MAC transport for the RTP physical-fire configuration.
// Every plane is padded by one cell on +x,+y,+z to address boundary faces.
// 0 velocity/pressure, 1 soot/heat/fuel/flame, 2 products/solid/source,
// 3 advected faces, 4-5 scalar predictor, 6-7 corrected reactive fields,
// 8 buoyancy, 9 curl, 10 confinement, 11 constrained velocity,
// 12 pressure stencil, 13 pressure. Each dispatch has a storage barrier.
#include "foundry_common.hlsli"
static const int3 X=int3(1,0,0),Y=int3(0,1,0),Z=int3(0,0,1);
#define D int3(dims)
#define N ((dims.x+1)*(dims.y+1)*(dims.z+1))
#define dx params[0].x
#define dt params[0].y
uint at(int3 c) { return c.x+(dims.x+1)*(c.y+(dims.y+1)*c.z); }
bool inside(int3 c) { return all(c>=0)&&all(c<D); }
bool blocked(int3 c) {
    if(!inside(c)) return c.y<0;
    return state[2*N+at(c)].y>0;
}
float4 tri(uint base,int3 size,float3 pos,out float4 lo,out float4 hi) {
    float3 p=clamp(pos,0.,float3(size-1));
    int3 a=int3(p),b=min(a+1,size-1);
    float3 t=p-float3(a);
    float4 v0=state[base+at(a)],v1=state[base+at(int3(b.x,a.yz))];
    float4 v2=state[base+at(int3(a.x,b.y,a.z))],v3=state[base+at(int3(b.xy,a.z))];
    float4 v4=state[base+at(int3(a.xy,b.z))],v5=state[base+at(int3(b.x,a.y,b.z))];
    float4 v6=state[base+at(int3(a.x,b.yz))],v7=state[base+at(b)];
    lo=min(min(min(v0,v1),min(v2,v3)),min(min(v4,v5),min(v6,v7)));
    hi=max(max(max(v0,v1),max(v2,v3)),max(max(v4,v5),max(v6,v7)));
    float4 a0=v0+(v1-v0)*t.x,a1=v2+(v3-v2)*t.x,a2=v4+(v5-v4)*t.x,a3=v6+(v7-v6)*t.x;
    float4 u=a0+(a1-a0)*t.y,v=a2+(a3-a2)*t.y;
    return u+(v-u)*t.z;
}
float3 sampleVel(uint base,float3 pos) {
    float3 p=pos*(1./dx)-.5;
    float4 l,h;
    return float3(tri(base,D+X,p+.5*X,l,h).x,tri(base,D+Y,p+.5*Y,l,h).y,tri(base,D+Z,p+.5*Z,l,h).z);
}
float3 bound(float3 p) {return clamp(p,.001*dx,float3(D)*dx-.001*dx);}
float3 trace(uint base,float3 p,float t) {
    float3 v=sampleVel(base,p);
    if(params[0].z>1) v=sampleVel(base,bound(p-.5*t*v));
    return bound(p-t*v)*(1./dx)-.5;
}
float3 centered(int3 c) {
    c=clamp(c,0,D-1);
    return .5*(state[8*N+at(c)].xyz+float3(state[8*N+at(c+X)].x,state[8*N+at(c+Y)].y,state[8*N+at(c+Z)].z));
}
float mag(int3 c) {return state[9*N+at(clamp(c,0,D-1))].w;}
float pressure(int3 c) {
    if(!inside(c)) return 0.;
    return state[13*N+at(c)].x;
}
float neighbors(int3 c) {
    return pressure(c-X)+pressure(c+X)+pressure(c-Y)+pressure(c+Y)+pressure(c-Z)+pressure(c+Z);
}
void react(uint i,int3 c,float4 a,float products) {
    float3 v=state[3*N+i].xyz;
    if((c.x==0&&v.x>0)||(c.z==0&&v.z>0)||
       (c.x==D.x-1&&state[3*N+at(c+X)].x<0)||
       (c.y==D.y-1&&state[3*N+at(c+Y)].y<0)||
       (c.z==D.z-1&&state[3*N+at(c+Z)].z<0)) {a=0; products=0;}
    float fuel=saturate(a.z),rise=max(a.y,0.),ambient=params[1].x;
    products=clamp(products,0.,1-fuel);
    float air=saturate(1-fuel-products);
    float lit=smoothstep(params[1].y-.05,params[1].y+.05,rise);
    float burn=min(fuel,air/params[1].z)*(1-exp(-params[1].w*lit*dt));
    fuel-=burn; products=min(products+(1+params[1].z)*burn,1-fuel);
    float heat=min(burn*params[2].x,max(params[2].y-rise,0.));
    rise+=heat;
    float kelvin=ambient+1000*rise;
    float expansion=min(params[2].z*heat*1000/(dt*kelvin),params[2].w);
    a.x+=burn*params[3].x; a.w+=burn*params[3].y;
    a.x*=exp(-params[3].z*(.25+air)*smoothstep(1000,1400,kelvin)*dt);
    float t=kelvin*.001, t0=ambient*.001;
    float loss=params[3].w*(.15+min(a.x,4.))*(t*t*t*t-t0*t0*t0*t0);
    if(rise>0) rise/=1+loss*dt/rise;
    state[6*N+i]=max(0.,float4(a.x,rise,fuel,a.w)*params[4]);
    float4 b=state[2*N+i];b.x=products*params[5].x; b.w=expansion+b.z;
    state[7*N+i]=b;
}
[numthreads(64,1,1)]
void main(uint i:SV_DispatchThreadID) {
    if(passId==8 || passId==9) {
        if(i>=dims.x*dims.y*dims.z/2) return;
        uint j=2*i;
        int y=(j/dims.x)%dims.y, z=j/(dims.x*dims.y);
        int3 q=int3(j%dims.x+((y+z+passId)&1),y,z);
        uint id=at(q);
        float2 diag=state[12*N+id].xy;
        if(diag.x==0) return;
        float old=state[13*N+id].x;
        float next=(diag.y+neighbors(q))/diag.x;
        state[13*N+id]=float4(old+params[0].w*(next-old),0,0,0);
        return;
    }
    if(i>=N) return;
    int3 c=int3(i%(dims.x+1),(i/(dims.x+1))%(dims.y+1),i/((dims.x+1)*(dims.y+1)));
    bool cell=inside(c);
    float3 center=(float3(c)+.5)*dx;
    if(passId==0) {
        float3 v=0;
        [unroll] for(int k=0;k<3;k++) {
            int3 axis=k==0?X:(k==1?Y:Z);
            float4 l,h;
            if(all(c<D+axis)) v[k]=tri(0,D+axis,trace(0,(float3(c)+(.5-.5*axis))*dx,dt)+.5*axis,l,h)[k];
        }
        state[3*N+i]=float4(v,0);
    } else if(passId==1 && cell) {
        float4 l,h;
        float3 p=trace(3*N,center,dt);
        state[4*N+i]=blocked(c)?0:tri(N,D,p,l,h);
        state[5*N+i]=blocked(c)?0:tri(2*N,D,p,l,h);
    } else if(passId==2 && cell) {
        if(blocked(c)) {state[6*N+i]=0;state[7*N+i]=float4(0,1,0,0);return;}
        float4 l,h,u,v;
        float3 forward=trace(3*N,center,dt),reverse=trace(3*N,center,-dt);
        tri(N,D,forward,l,h);
        float4 a=clamp(state[4*N+i]+.5*(state[N+i]-tri(4*N,D,reverse,u,v)),l,h);
        tri(2*N,D,forward,l,h);
        float b=clamp(state[5*N+i].x+.5*(state[2*N+i].x-tri(5*N,D,reverse,u,v).x),l.x,h.x);
        react(i,c,a,b);
    } else if(passId==3) {
        float3 v=state[3*N+i].xyz;
        if(cell && c.y>0) {
            float2 a=.5*(state[6*N+i].xy+state[6*N+at(c-Y)].xy);
            v.y+=dt*(params[5].y*a.y-params[5].z*a.x);
        }
        state[8*N+i]=float4(v,0);
    } else if(passId==4 && cell) {
        float3 u=centered(c+X)-centered(c-X),v=centered(c+Y)-centered(c-Y),w=centered(c+Z)-centered(c-Z);
        float3 curl=float3(v.z-w.y,w.x-u.z,u.y-v.x)*(.5/dx);
        state[9*N+i]=float4(curl,length(curl));
    } else if(passId==5 && cell) {
        float3 grad=float3(mag(c+X)-mag(c-X),mag(c+Y)-mag(c-Y),mag(c+Z)-mag(c-Z))*(.5/dx);
        float3 n=length(grad)>0?normalize(grad):float3(0,0,0);
        state[10*N+i]=float4(cross(n,state[9*N+i].xyz)*(params[5].w*dx),0);
    } else if(passId==6) {
        float3 v=state[8*N+i].xyz;
        [unroll] for(int k=0;k<3;k++) {
            int3 axis=k==0?X:(k==1?Y:Z);
            if(!all(c<D+axis) || blocked(c) || blocked(c-axis)) v[k]=0;
            else if(cell && c[k]>0) v[k]+=.5*(state[10*N+i][k]+state[10*N+at(c-axis)][k])*dt;
        }
        state[11*N+i]=float4(v,0);
    } else if(passId==7 && cell) {
        float3 v=state[11*N+i].xyz;
        float div=(state[11*N+at(c+X)].x-v.x+state[11*N+at(c+Y)].y-v.y+state[11*N+at(c+Z)].z-v.z)*(1./dx);
        float rhs=-(div-state[7*N+i].w)*(dx*dx/dt);
        float diag=6.-float(blocked(c-X))-float(blocked(c+X))-float(blocked(c-Y))
            -float(blocked(c+Y))-float(blocked(c-Z))-float(blocked(c+Z));
        bool active=!blocked(c)&&diag>0;
        state[12*N+i]=active?float4(diag,rhs,0,0):0;
        state[13*N+i]=active?float4(state[i].w,0,0,0):0;
    } else if(passId==10) {
        float3 v=state[11*N+i].xyz;
        [unroll] for(int k=0;k<3;k++) {
            int3 axis=k==0?X:(k==1?Y:Z);
            if(all(c<D+axis) && !blocked(c) && !blocked(c-axis)) v[k]-=(dt/dx)*(pressure(c)-pressure(c-axis));
        }
        state[i]=float4(v,pressure(c));
        if(cell) state[N+i]=state[6*N+i];
    } else if(passId==11) {
        // Boundary faces occupy the padding but have no pressure equation.
        if(!cell) {state[3*N+i]=0;return;}
        float4 b=state[7*N+i];
        float2 A=state[12*N+i].xy;
        float err=A.y-(A.x*pressure(c)-neighbors(c));
        // Diagnostics in spare components of scratch. The source remains
        // untouched across substeps, including cells affected by blasts.
        state[2*N+i]=b;
        state[3*N+i]=float4(A.y,A.x>0?err:0,0,0);
    }
}
