// A macro photograph of one snow crystal: clear ice (n = 1.31) lit from behind, as crystal photographers do it. A flat
// face lets the backdrop straight through; an edge, ridge or step bends the light away from it, so it draws itself as a
// line, dark or coloured by the lamps at the sides. Against a black backdrop the bent light shines instead.
// Lengths here are grid cells.
struct Params {
    int3 n; int width;
    int height; int row0; int sample; int samples;
    float3 right; float view_height;
    float3 up; float pad0;
    float3 back; float pad1;       // towards the camera
    float3 backdrop; float pad2;   // linear light
};
[[vk::binding(0)]] StructuredBuffer<Params> g_params;
[[vk::binding(1)]] StructuredBuffer<float> g_phi;
[[vk::binding(2)]] RWStructuredBuffer<float4> g_sum;

static const float kIce = 1.31f;

float cell(Params q, int x, int y, int z) { return g_phi[(z * q.n.y + y) * q.n.x + x]; }

// phi at a point given in cells from the middle of the crystal
float phi_at(Params q, float3 p) {
    float3 f = p + 0.5f * float3(q.n) - 0.5f;
    if (f.x < 0.0f || f.y < 0.0f || f.z < 0.0f || f.x > q.n.x - 1 || f.y > q.n.y - 1 || f.z > q.n.z - 1) return -1.0f;
    int3 i = min(int3(f), q.n - 2);
    float3 t = f - float3(i);
    float a = lerp(lerp(cell(q, i.x, i.y, i.z), cell(q, i.x + 1, i.y, i.z), t.x), lerp(cell(q, i.x, i.y + 1, i.z), cell(q, i.x + 1, i.y + 1, i.z), t.x), t.y);
    float b = lerp(lerp(cell(q, i.x, i.y, i.z + 1), cell(q, i.x + 1, i.y, i.z + 1), t.x), lerp(cell(q, i.x, i.y + 1, i.z + 1), cell(q, i.x + 1, i.y + 1, i.z + 1), t.x), t.y);
    return lerp(a, b, t.z);
}

float3 outward(Params q, float3 p) {
    const float h = 1.0f;
    float3 g = float3(phi_at(q, p + float3(h, 0, 0)) - phi_at(q, p - float3(h, 0, 0)),
                      phi_at(q, p + float3(0, h, 0)) - phi_at(q, p - float3(0, h, 0)),
                      phi_at(q, p + float3(0, 0, h)) - phi_at(q, p - float3(0, 0, h)));
    float l = length(g);
    return l > 1.0e-6f ? -g / l : float3(0, 0, 1);
}

// Walks along the ray until it crosses the surface: into ice (inside false) or out of it (inside true)
bool march(Params q, float3 o, float3 d, bool inside, float limit, out float t) {
    t = 0.3f;
    float before = 0.3f;
    for (int i = 0; i < 700 && t < limit; ++i) {
        float v = phi_at(q, o + d * t);
        if ((v > 0.0f) != inside) {
            float a = before, b = t;
            for (int k = 0; k < 7; ++k) {
                float m = 0.5f * (a + b);
                if ((phi_at(q, o + d * m) > 0.0f) != inside) b = m; else a = m;
            }
            t = 0.5f * (a + b);
            return true;
        }
        before = t;
        // phi falls off as tanh over about 1.8 cells, so it tells how far the surface is, up to a few cells
        float a = min(abs(v), 0.995f), far_off = 0.45f * log((1.0f + a) / (1.0f - a));
        t += clamp(far_off * 0.8f, 0.35f, 2.5f);
    }
    return false;
}

float spot(float3 d, float3 to, float tight) { return pow(max(0.0f, dot(d, normalize(to))), tight); }

// The studio, in the camera's own frame: x right, y up, z towards the camera. `uv` is the place in the picture, which
// gives the backdrop its soft fall of light.
float3 studio(Params q, float3 d, float2 uv) {
    float3 base = q.backdrop;
    float night = 1.0f - smoothstep(0.02f, 0.08f, dot(base, float3(0.2126f, 0.7152f, 0.0722f)));
    base *= 1.0f - 0.35f * dot(uv, float2(-0.6f, 0.8f)) - 0.25f * dot(uv, uv);
    float bent = length(d.xy) / max(1.0e-3f, length(d));   // 0 straight on to the backdrop
    float behind = smoothstep(0.15f, -0.25f, d.z);
    // by day: the backdrop, dimming fast once the ray misses it
    // a little bent: darker; bent further: the pale sky round the lamp; further still: the dark of the room
    float3 day = lerp(base, base * 0.10f, smoothstep(0.03f, 0.16f, bent));
    day = lerp(day, float3(0.82f, 0.88f, 0.95f), smoothstep(0.20f, 0.30f, bent) * (1.0f - smoothstep(0.34f, 0.48f, bent)));
    // by night: nothing straight behind, so only bent rays find a lamp
    float3 dark = base + float3(0.55f, 0.62f, 0.72f) * smoothstep(0.04f, 0.35f, bent) * (0.35f + 0.65f * behind);
    float3 c = lerp(day, dark, night);
    // coloured lamps at the sides and a white one above
    c += float3(0.30f, 0.55f, 1.00f) * 1.3f * spot(d, float3(-0.80f, 0.45f, -0.40f), 14.0f);
    c += float3(1.00f, 0.48f, 0.22f) * 1.1f * spot(d, float3(0.82f, -0.42f, -0.38f), 14.0f);
    c += float3(1.00f, 1.00f, 1.00f) * 1.6f * spot(d, float3(0.35f, 0.88f, -0.32f), 30.0f);
    c += float3(0.95f, 0.97f, 1.00f) * 2.2f * spot(d, float3(-0.45f, 0.60f, 0.66f), 60.0f);   // glint lamp in front
    return c;
}

float fresnel(float cos_in, float eta) {
    float s2 = eta * eta * (1.0f - cos_in * cos_in);
    if (s2 >= 1.0f) return 1.0f;
    float cos_out = sqrt(1.0f - s2);
    float a = (eta * cos_in - cos_out) / (eta * cos_in + cos_out), b = (cos_in - eta * cos_out) / (cos_in + eta * cos_out);
    return 0.5f * (a * a + b * b);
}

float3 shade(Params q, float3 o, float3 d, float limit, float2 uv) {
    float3x3 cam = float3x3(q.right, q.up, q.back); // rows, so that mul(cam, w) is w in the camera's frame
    float3 sum = 0.0f;
    float3 carry = 1.0f;
    for (int part = 0; part < 4; ++part) {
        float t;
        if (!march(q, o, d, false, limit, t)) break;
        float3 p = o + d * t, n = outward(q, p);
        if (dot(n, d) > 0.0f) n = -n;
        float f = fresnel(-dot(d, n), 1.0f / kIce);
        sum += carry * f * studio(q, mul(cam, reflect(d, n)), uv);
        float3 in_d = normalize(refract(d, n, 1.0f / kIce));
        float3 inner = carry * (1.0f - f);
        float3 at = p + in_d * 0.6f;
        float3 out_o = o, out_d = d;
        bool left = false;
        for (int bounce = 0; bounce < 5; ++bounce) {
            float s;
            if (!march(q, at, in_d, true, limit, s)) break;
            float3 x = at + in_d * s, m = outward(q, x);
            if (dot(m, in_d) < 0.0f) m = -m;
            // ice takes a little red first
            float3 through = exp(-float3(0.0028f, 0.0012f, 0.0004f) * s);
            inner *= through;
            float g = fresnel(dot(in_d, m), kIce);
            if (g < 1.0f) {
                float3 leave = normalize(refract(in_d, -m, kIce));
                if (!left) { out_o = x + leave * 0.8f; out_d = leave; carry = inner * (1.0f - g); left = true; }
                else sum += inner * (1.0f - g) * studio(q, mul(cam, leave), uv);
            }
            inner *= g;
            in_d = reflect(in_d, -m);
            at = x + in_d * 0.6f;
            if (max(inner.r, max(inner.g, inner.b)) < 0.02f) break;
        }
        if (!left) return sum;
        o = out_o;
        d = out_d;
    }
    return sum + carry * studio(q, mul(cam, d), uv);
}

[numthreads(8, 8, 1)]
void PictureMain(uint3 id : SV_DispatchThreadID) {
    Params q = g_params[0];
    int2 px = int2(id.x, q.row0 + id.y);
    if (px.x >= q.width || px.y >= q.height || id.y >= 64) return;
    int side = q.samples;
    float2 jitter = (float2(q.sample % side, q.sample / side) + 0.5f) / side;
    float2 uv = (float2(px) + jitter) / float2(q.width, q.height) - 0.5f;
    float reach = length(float3(q.n)) * 0.5f + 4.0f;
    float3 o = q.right * (uv.x * q.view_height * q.width / q.height) - q.up * (uv.y * q.view_height) + q.back * reach;
    int at = px.y * q.width + px.x;
    float3 c = shade(q, o, -q.back, 2.0f * reach, float2(uv.x, -uv.y));
    g_sum[at] = q.sample == 0 ? float4(c, 1.0f) : g_sum[at] + float4(c, 1.0f);
}
