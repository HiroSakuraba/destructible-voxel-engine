// One step of snow crystal growth: the same sums as CpuStepper in src/cryo/snowflake_grow.cpp.
// Built twice: FluxMain (surface flux through the upper faces), then UpdateMain (the new phi and u).
struct Params {                    // SnowflakeStep in include/dve/cryo/snowflake_grow.hpp, in its order
    int3 n; int x0; int x1; int y0; int y1; int z0; int z1;
    float gamma; float kinetic; float half_l_sat; float dt; float diffusivity; float far_u; float lean;
};
[[vk::binding(0)]] StructuredBuffer<Params> g_params;
[[vk::binding(1)]] StructuredBuffer<float> g_phi;
[[vk::binding(2)]] StructuredBuffer<float> g_u;
[[vk::binding(3)]] RWStructuredBuffer<float> g_phi_out;
[[vk::binding(4)]] RWStructuredBuffer<float> g_u_out;
[[vk::binding(5)]] RWStructuredBuffer<float> g_flux;   // east, north east, north west and up, one after another
[[vk::binding(6)]] StructuredBuffer<float4> g_lut;     // (A, dA/dtheta, dA/dpsi, A^2), 96 x 64
[[vk::binding(7)]] StructuredBuffer<float> g_air;      // supply for each column

static const float kPi = 3.14159265358979f;
static const float kDx = 0.8f;
static const float kLambda = 3.0f;
static const uint kW = 96, kH = 64;

// (A^2, A dA/dtheta, A dA/dpsi) for the direction out of the ice
float3 surface(float3 g, float gxy) {
    float theta = gxy > 0.0f ? atan2(-g.y, -g.x) : 0.0f;
    float psi = atan2(gxy, -g.z);
    const float third = kPi / 3.0f;
    theta -= third * round(theta / third);
    float st = theta < 0.0f ? -1.0f : 1.0f, sp = psi > 0.5f * kPi ? -1.0f : 1.0f;
    float u = min(abs(theta) / (kPi / 6.0f), 1.0f) * float(kW - 1);
    float v = min((sp < 0.0f ? kPi - psi : psi) / (0.5f * kPi), 1.0f) * float(kH - 1);
    uint x = min(uint(u), kW - 2), y = min(uint(v), kH - 2);
    float fx = u - float(x), fy = v - float(y);
    uint at = y * kW + x;
    float4 t = lerp(lerp(g_lut[at], g_lut[at + 1], fx), lerp(g_lut[at + kW], g_lut[at + kW + 1], fx), fy);
    float g2 = gxy * gxy + g.z * g.z, pole = min(1.0f, gxy * gxy / (0.1f * g2 + 1.0e-12f));
    return float3(t.x * t.x, t.x * st * pole * t.y, t.x * sp * t.z);
}

// the surface flux for a gradient, as a vector
float3 flux(Params q, float3 g) {
    float gxy2 = g.x * g.x + g.y * g.y, g2 = gxy2 + g.z * g.z;
    if (g2 < 1.0e-8f) return 0.0f;
    float gxy = sqrt(gxy2);
    float3 s = surface(g, gxy);
    float over = gxy > 1.0e-6f ? 1.0f / gxy : 0.0f;
    return float3(s.x * g.x + (-g2 * s.y * g.y * over * over - s.z * g.x * g.z * over),
                  s.x * g.y + (g2 * s.y * g.x * over * over - s.z * g.y * g.z * over),
                  s.x * q.gamma * g.z + s.z * gxy);
}

// Each layer is a honeycomb lattice: six neighbours, 60 degrees apart, as offsets from the cell
struct Cell { int c, e, w, ne, nw, se, sw, zm, zp; };
int offset(Params q, int3 p, int i, int j, int c) { return (p.z * q.n.y + clamp(j, 0, q.n.y - 1)) * q.n.x + clamp(i, 0, q.n.x - 1) - c; }
Cell cell(Params q, int3 p) {
    Cell k;
    int sz = q.n.x * q.n.y, odd = p.y & 1;
    k.c = (p.z * q.n.y + p.y) * q.n.x + p.x;
    k.e = offset(q, p, p.x + 1, p.y, k.c);
    k.w = offset(q, p, p.x - 1, p.y, k.c);
    k.ne = offset(q, p, p.x + odd, p.y + 1, k.c);
    k.nw = offset(q, p, p.x + odd - 1, p.y + 1, k.c);
    k.se = offset(q, p, p.x + odd, p.y - 1, k.c);
    k.sw = offset(q, p, p.x + odd - 1, p.y - 1, k.c);
    k.zm = p.z > 0 ? -sz : 0;
    k.zp = p.z + 1 < q.n.z ? sz : 0;
    return k;
}

float2 slope(Cell k, int c) {
    float d0 = g_phi[c + k.e] - g_phi[c + k.w], d1 = g_phi[c + k.ne] - g_phi[c + k.sw], d2 = g_phi[c + k.nw] - g_phi[c + k.se];
    return float2(d0 + 0.5f * (d1 - d2), 0.8660254f * (d1 + d2)) / (3.0f * kDx);
}

[numthreads(8, 8, 1)]
void FluxMain(uint3 id : SV_DispatchThreadID) {
    Params q = g_params[0];
    int3 p = int3(q.x0 + int(id.x), q.y0 + int(id.y), q.z0 + int(id.z));
    if (p.x >= q.x1 || p.y >= q.y1) return;
    Cell k = cell(q, p);
    int c = k.c, count = q.n.x * q.n.y * q.n.z;
    float f = g_phi[c];
    const int next[3] = {k.e, k.ne, k.nw}, left[3] = {k.ne, k.nw, k.w}, right[3] = {k.se, k.e, k.ne};
    const float2 way[3] = {float2(1.0f, 0.0f), float2(0.5f, 0.8660254f), float2(-0.5f, 0.8660254f)};
    for (int i = 0; i < 3; ++i) {
        int n = next[i];
        float along = (g_phi[c + n] - f) / kDx, across = (g_phi[c + left[i]] - g_phi[c + right[i]]) / (kDx * 1.7320508f);
        float gz = 0.25f / kDx * (g_phi[c + k.zp] - g_phi[c + k.zm] + g_phi[c + n + k.zp] - g_phi[c + n + k.zm]);
        float3 j = flux(q, float3(along * way[i] + across * float2(-way[i].y, way[i].x), gz));
        g_flux[i * count + c] = dot(j.xy, way[i]);
    }
    float2 g = 0.5f * (slope(k, c) + slope(k, c + k.zp));
    g_flux[3 * count + c] = flux(q, float3(g, (g_phi[c + k.zp] - f) / kDx)).z;
}

float face(float phi, float u, int other) { return max(0.0f, 1.0f - 0.5f * (phi + g_phi[other])) * (g_u[other] - u); }

[numthreads(8, 8, 1)]
void UpdateMain(uint3 id : SV_DispatchThreadID) {
    Params q = g_params[0];
    int3 p = int3(q.x0 + int(id.x), q.y0 + int(id.y), q.z0 + int(id.z));
    if (p.x >= q.x1 || p.y >= q.y1) return;
    Cell k = cell(q, p);
    const float inv = 1.0f / kDx;
    int c = k.c, count = q.n.x * q.n.y * q.n.z;
    float phi = g_phi[c], u = g_u[c];
    float3 g = float3(slope(k, c), 0.5f * inv * (g_phi[c + k.zp] - g_phi[c + k.zm]));
    float gxy2 = g.x * g.x + g.y * g.y, g2 = gxy2 + g.z * g.z;
    float a2 = 1.0f, b = 1.0f;
    if (g2 >= 1.0e-8f) {
        a2 = surface(g, sqrt(gxy2)).x;
        b = sqrt((gxy2 + q.kinetic * q.kinetic * g.z * g.z) / g2);
    }
    float sides = (g_flux[c] - g_flux[c + k.w]) + (g_flux[count + c] - g_flux[count + c + k.sw]) + (g_flux[2 * count + c] - g_flux[2 * count + c + k.se]);
    float in_z = p.z > 0 ? g_flux[3 * count + c - q.n.x * q.n.y] : 0.0f;
    float div = inv * (2.0f / 3.0f * sides + q.gamma * (g_flux[3 * count + c] - in_z));
    float solid = 1.0f - phi * phi;
    float side = clamp((float(p.z) + 0.5f - 0.5f * float(q.n.z)) / 3.0f, -1.0f, 1.0f);
    float supply = g_air[p.y * q.n.x + p.x] * (1.0f - 0.5f * q.lean * (1.0f - side));
    float rate = (phi * solid + kLambda * b * solid * solid * u * supply + div) / a2;
    float next = clamp(phi + q.dt * rate, -1.0f, 1.0f);
    float spread = inv * inv * (2.0f / 3.0f * (face(phi, u, c + k.e) + face(phi, u, c + k.w) + face(phi, u, c + k.ne) + face(phi, u, c + k.nw) +
                                               face(phi, u, c + k.se) + face(phi, u, c + k.sw)) +
                                q.gamma * q.gamma * (face(phi, u, c + k.zp) + face(phi, u, c + k.zm)));
    bool edge = p.x == 0 || p.y == 0 || p.z == 0 || p.x + 1 == q.n.x || p.y + 1 == q.n.y || p.z + 1 == q.n.z;
    g_phi_out[c] = next;
    g_u_out[c] = edge ? q.far_u : u + q.dt * q.diffusivity * spread - q.half_l_sat * (next - phi);
}
