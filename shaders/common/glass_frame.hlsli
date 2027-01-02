#ifndef DVE_GLASS_FRAME_HLSLI
#define DVE_GLASS_FRAME_HLSLI
// Same normal-derived axes and slope widths as GlassFrame in material_bsdf.cpp.
struct GlassFrame {
    float3 t, b;
    float2 alpha;
};
GlassFrame MakeGlassFrame(float3 n, float a, float2 shape) {
    GlassFrame f;
    f.t = normalize(cross(abs(n.y) < 0.9F ? float3(0, 1, 0) : float3(1, 0, 0), n));
    f.b = cross(n, f.t);
    f.alpha = a.xx;
    if (shape.x > 0) {
        const float aspect = sqrt(1 - 0.9F * saturate(shape.x));
        f.alpha = float2(a / aspect, a * aspect);
        const float side = abs(n.z) >= abs(n.x) && abs(n.z) >= abs(n.y)
                             ? n.z : abs(n.x) >= abs(n.y) ? n.x : n.y;
        const float angle = radians(shape.y) * (side < 0 ? -1 : 1);
        f.t = f.t * cos(angle) + f.b * sin(angle);
        f.b = cross(n, f.t);
    }
    return f;
}
float GlassD(GlassFrame f, float3 h, float nh) {
    if (nh <= 0) return 0;
    const float2 p = float2(dot(h, f.t), dot(h, f.b)) / f.alpha;
    const float q = dot(p, p) + nh * nh;
    return 1 / (kPi * f.alpha.x * f.alpha.y * q * q);
}
float GlassG1(GlassFrame f, float3 w, float nw) {
    const float2 p = float2(dot(w, f.t), dot(w, f.b)) * f.alpha;
    const float z = abs(nw);
    return z > 0 ? 2 * z / (z + sqrt(dot(p, p) + z * z)) : 0;
}
#endif
