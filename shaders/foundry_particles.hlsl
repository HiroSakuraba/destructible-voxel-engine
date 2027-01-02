#include "foundry_common.hlsli"
float rnd(uint n) {
    n^=n>>16; n*=0x7feb352dU; n^=n>>15; n*=0x846ca68bU; n^=n>>16;
    return (n>>8)*(1.0/16777216.0);
}
void emit(uint slot,float3 p,float3 tail,float3 color,float radius,float opacity,float glow) {
    state[slot]=float4(p,radius);
    state[slot+1]=float4(tail,opacity);
    state[slot+2]=float4(color,glow);
}
float3 spark(float t,float r,float s,float b,float c) {
    return float3(-.72+r*(.32+t*(1+2*c)),.4+(2+4.1*b)*t-4.905*t*t,.05+s*(.3+t*(1+1.6*c)));
}
float3 jet(float t,float vy,float b,float c,float r) {
    return float3(2.11-t*(1.22+.55*b),1.5+vy*t-4.905*t*t,-.1+t*(.65+.73*c)+.06*r);
}
[numthreads(64,1,1)]
void main(uint i:SV_DispatchThreadID) {
    if(i>=1350) return;
    // Each kind has a compact range. Dead lanes reset only their radius.
    uint mask=dims.x, slot=i*3;
    if(i<225) state[slot]=0;
    if(i<160) state[slot+225*3]=0;
    if(i<315) state[slot+385*3]=0;
    if(i<1150) state[slot+700*3]=0;
    if(i<200) state[slot+1850*3]=0;
    if(i<95) state[slot+2050*3]=0;
    float a=rnd(i*17+1),b=rnd(i*17+2),c=rnd(i*17+3),d=rnd(i*17+4);
    float s=sin(6.283185*a), r=cos(6.283185*a), clock=params[0].x;
    if(i<225 && (mask&4u)) {
        float t=frac(clock/(1.2+b*1.7)+d);
        float3 p=float3(-.9+r*(.08+c*.68)+.78*t*t+.14*sin(t*13+a*5),
                          .36+t*(1.3+3.4*b),s*(.2+c*.7)+.17*sin(t*9+b*7));
        emit(slot,p,p,float3(1,.16+.36*c,.015),.006+.022*b,1-t*t,2+7*(1-t));
    }
    if(i<160 && (mask&16u)) {
        float t=frac(clock/1.25+d)*1.25;
        float3 p=spark(t,r,s,b,c);
        if(p.y>.03) emit(slot+225*3,p,spark(max(0.,t-.032),r,s,b,c),float3(1,.48+.31*b,.1),.006+.007*c,.94,3+8*b);
    }
    if(i<315 && (mask&32u)) {
        float t=frac(clock/(4+b*4)+d);
        float3 p=float3(-4.7+8.6*t+.33*s,4.9-t*4.6+.3*sin(a*15+t*13),(c-.5)*6.4+.24*cos(12*t+a));
        emit(slot+385*3,p,p+float3(.024*r,.024*s,0),float3(.36,.31,.28)+.45*b,.007+.016*c,.35+.58*abs(sin(a*19+t*22)),0);
    }
    if(i<1150 && (mask&8u)) {
        float vy=1.7+.95*a,flight=(vy+sqrt(vy*vy+2*9.81*1.44))/9.81;
        float t=frac(clock/flight+d)*flight;
        emit(slot+700*3,jet(t,vy,b,c,r),jet(max(0.,t-.018),vy,b,c,r),float3(.26,.68,.88),.009+.019*b,.74,0);
        if(i<200) {
            float3 q=jet(flight,vy,b,c,r);
            float u=frac(clock/.38+d)*.38;
            q+=float3(u*r*1.25,1.65*u-4.905*u*u,u*s);
            if(q.y>.03) emit(slot+1850*3,q,q,float3(.61,.88,1),.009+.018*c,.82,0);
        }
    }
    if(i<95 && (mask&64u)) {
        float t=frac(clock/(2+c*2.4)+d);
        float3 p=float3(1+.44*r-t*1.4,.18+t*(.73+b*.94),.65+s*.45+t*.28);
        emit(slot+2050*3,p,p,float3(.76,.82,.88),.18+.47*t,.105*sin(t*3.14159),0);
    }
}
