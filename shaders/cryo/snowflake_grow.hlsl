// One step of snow crystal growth: the same sums as CpuStepper in src/cryo/snowflake_grow.cpp.
// Built twice: FluxMain (surface flux through the upper faces), then UpdateMain (the new phi and u).
struct Params {                    // SnowflakeStep in include/dve/cryo/snowflake_grow.hpp, in its order
    int3 n; int x0; int x1; int y0; int y1; int z0; int z1; int quarter;
    float gamma; float kinetic; float half_l_sat; float dt; float diffusivity; float far_u; float lean;
};
[[vk::binding(0)]] StructuredBuffer<Params> g_params;
[[vk::binding(1)]] StructuredBuffer<float> g_phi;
[[vk::binding(2)]] StructuredBuffer<float> g_u;
[[vk::binding(3)]] RWStructuredBuffer<float> g_phi_out;
[[vk::binding(4)]] RWStructuredBuffer<float> g_u_out;
[[vk::binding(5)]] RWStructuredBuffer<float> g_flux;   // x, y and z, one after another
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

float flux(Params q, float3 g, int axis) {
    float gxy2 = g.x * g.x + g.y * g.y, g2 = gxy2 + g.z * g.z;
    if (g2 < 1.0e-8f) return 0.0f;
    float gxy = sqrt(gxy2);
    float3 s = surface(g, gxy);
    float over = gxy > 1.0e-6f ? 1.0f / gxy : 0.0f;
    if (axis == 0) return s.x * g.x + (-g2 * s.y * g.y * over * over - s.z * g.x * g.z * over);
    if (axis == 1) return s.x * g.y + (g2 * s.y * g.x * over * over - s.z * g.y * g.z * over);
    return s.x * q.gamma * g.z + s.z * gxy;
}

struct Cell { int c, xm, xp, ym, yp, zm, zp; };
Cell cell(Params q, int3 p) {
    Cell k;
    int sy = q.n.x, sz = q.n.x * q.n.y;
    k.c = (p.z * q.n.y + p.y) * q.n.x + p.x;
    k.xm = p.x > 0 ? -1 : 0;   k.xp = p.x + 1 < q.n.x ? 1 : 0;
    k.ym = p.y > 0 ? -sy : 0;  k.yp = p.y + 1 < q.n.y ? sy : 0;
    k.zm = p.z > 0 ? -sz : 0;  k.zp = p.z + 1 < q.n.z ? sz : 0;
    return k;
}

[numthreads(8, 8, 1)]
void FluxMain(uint3 id : SV_DispatchThreadID) {
    Params q = g_params[0];
    int3 p = int3(q.x0 + int(id.x), q.y0 + int(id.y), q.z0 + int(id.z));
    if (p.x >= q.x1 || p.y >= q.y1) return;
    Cell k = cell(q, p);
    const float inv = 1.0f / kDx, q4 = 0.25f / kDx;
    int c = k.c;
    float f = g_phi[c];
    float xp = g_phi[c + k.xp], xm = g_phi[c + k.xm], yp = g_phi[c + k.yp], ym = g_phi[c + k.ym], zp = g_phi[c + k.zp], zm = g_phi[c + k.zm];
    int count = q.n.x * q.n.y * q.n.z;
    g_flux[c] = flux(q, float3(inv * (xp - f),
                               q4 * (yp - ym + g_phi[c + k.xp + k.yp] - g_phi[c + k.xp + k.ym]),
                               q4 * (zp - zm + g_phi[c + k.xp + k.zp] - g_phi[c + k.xp + k.zm])), 0);
    g_flux[count + c] = flux(q, float3(q4 * (xp - xm + g_phi[c + k.yp + k.xp] - g_phi[c + k.yp + k.xm]),
                                       inv * (yp - f),
                                       q4 * (zp - zm + g_phi[c + k.yp + k.zp] - g_phi[c + k.yp + k.zm])), 1);
    g_flux[2 * count + c] = flux(q, float3(q4 * (xp - xm + g_phi[c + k.zp + k.xp] - g_phi[c + k.zp + k.xm]),
                                           q4 * (yp - ym + g_phi[c + k.zp + k.yp] - g_phi[c + k.zp + k.ym]),
                                           inv * (zp - f)), 2);
}

float face(float phi, float u, float other_phi, float other_u) { return max(0.0f, 1.0f - 0.5f * (phi + other_phi)) * (other_u - u); }

[numthreads(8, 8, 1)]
void UpdateMain(uint3 id : SV_DispatchThreadID) {
    Params q = g_params[0];
    int3 p = int3(q.x0 + int(id.x), q.y0 + int(id.y), q.z0 + int(id.z));
    if (p.x >= q.x1 || p.y >= q.y1) return;
    Cell k = cell(q, p);
    const float inv = 1.0f / kDx;
    int c = k.c, count = q.n.x * q.n.y * q.n.z;
    float phi = g_phi[c], u = g_u[c];
    float xp = g_phi[c + k.xp], xm = g_phi[c + k.xm], yp = g_phi[c + k.yp], ym = g_phi[c + k.ym], zp = g_phi[c + k.zp], zm = g_phi[c + k.zm];
    float3 g = 0.5f * inv * float3(xp - xm, yp - ym, zp - zm);
    float gxy2 = g.x * g.x + g.y * g.y, g2 = gxy2 + g.z * g.z;
    float a2 = 1.0f, b = 1.0f;
    if (g2 >= 1.0e-8f) {
        a2 = surface(g, sqrt(gxy2)).x;
        b = sqrt((gxy2 + q.kinetic * q.kinetic * g.z * g.z) / g2);
    }
    bool open_x = q.quarter != 0 && p.x == 0, open_y = q.quarter != 0 && p.y == 0;
    float jx = g_flux[c], jy = g_flux[count + c], jz = g_flux[2 * count + c];
    float in_x = p.x > 0 ? g_flux[c - 1] : open_x ? 0.0f : jx;
    float in_y = p.y > 0 ? g_flux[count + c - q.n.x] : open_y ? 0.0f : jy;
    float in_z = p.z > 0 ? g_flux[2 * count + c - q.n.x * q.n.y] : 0.0f;
    float div = inv * ((jx - in_x) + (jy - in_y) + q.gamma * (jz - in_z));
    float solid = 1.0f - phi * phi;
    float side = clamp((float(p.z) + 0.5f - 0.5f * float(q.n.z)) / 3.0f, -1.0f, 1.0f);
    float supply = g_air[p.y * q.n.x + p.x] * (1.0f - 0.5f * q.lean * (1.0f - side));
    float rate = (phi * solid + kLambda * b * solid * solid * u * supply + div) / a2;
    float next = clamp(phi + q.dt * rate, -1.0f, 1.0f);
    float spread = inv * inv * (face(phi, u, xp, g_u[c + k.xp]) + face(phi, u, xm, g_u[c + k.xm]) + face(phi, u, yp, g_u[c + k.yp]) +
                                face(phi, u, ym, g_u[c + k.ym]) + q.gamma * q.gamma * (face(phi, u, zp, g_u[c + k.zp]) + face(phi, u, zm, g_u[c + k.zm])));
    bool edge = (q.quarter == 0 && (p.x == 0 || p.y == 0)) || p.x + 1 == q.n.x || p.y + 1 == q.n.y || p.z == 0 || p.z + 1 == q.n.z;
    g_phi_out[c] = next;
    g_u_out[c] = edge ? q.far_u : u + q.dt * q.diffusivity * spread - q.half_l_sat * (next - phi);
}
