// The SDK stores the material's direction times strength in detail.xy.
// For transmitting DVE materials the angle is in the normal-derived glass
// frame used on CPU and Vulkan. A mirrored back face keeps the same axes.
#define kPi 3.14159265358979323846
#include "common/glass_frame.hlsli"
#undef kPi

GlassFrame dveGlassFrame(float3 n, float2 direction) {
    return MakeGlassFrame(n,1.,float2(length(direction),degrees(atan2(direction.y,direction.x))));
}

float4 dveGlassBrush(float3 n, float2 direction) {
    GlassFrame glass=dveGlassFrame(n,direction);
    return float4(glass.t,glass.alpha.x);
}

// The copied opaque scene already carries an isotropic roughness footprint.
// Keep the narrow mip and integrate the missing spread along the projected
// major axis. A symmetric kernel preserves both the centroid and a flat field.
float3 dveTransmittedScene(float2 direction,float3 n,float3 position,float2 pixel,
                           float2 extent,uint levels,float lod,float3 front) {
    if(dot(direction,direction)<1e-10 || lod<=0 || levels<2)
        return max(sceneColour.SampleLevel(wrap,pixel/extent,lod).rgb-front,0.);
    GlassFrame glass=dveGlassFrame(n,direction);
    float4 p=frame.vp.apply(float4(position,1));
    float4 t=frame.vp.apply(float4(glass.t,0));
    float2 axis=(t.xy*p.w-p.xy*t.w)*float2(frame.screen.x,-frame.screen.y);
    float axisLength=length(axis);
    if(axisLength<1e-6) return max(sceneColour.SampleLevel(wrap,pixel/extent,lod).rgb-front,0.);
    // Stretch only the blur added beyond the level-zero pixel. Both axes
    // approach the sharp sample continuously as roughness goes to zero.
    float2 widths2=min(exp2(2.*float(levels-1)),1.+(exp2(2.*lod)-1.)*glass.alpha*glass.alpha);
    float narrow=.5*log2(widths2.y);
    float variance=max(0.,widths2.x-widths2.y);
    // A fixed tap count leaves visible copies of thin highlights at high
    // stretch. Keep spacing below one narrow mip texel. A triangular kernel
    // of radius r has variance r*(r+2)/6, the mip tent has variance 1/6.
    int radius=clamp(int(ceil(1.5*sqrt(variance/widths2.y))),1,15);
    float2 delta=axis/axisLength*sqrt(variance/float(radius*(radius+2)));
    float2 pad=.5*extent/float2(max(uint2(extent)>>uint(ceil(narrow)),1u));
    float3 sum=0.;
    [loop] for(int i=-radius;i<=radius;++i) {
        float2 at=clamp(pixel+float(i)*delta,pad,max(pad,frame.screen.xy-pad));
        sum+=float(radius+1-abs(i))*sceneColour.SampleLevel(wrap,at/extent,narrow).rgb;
    }
    return max(sum/float((radius+1)*(radius+1))-front,0.);
}
