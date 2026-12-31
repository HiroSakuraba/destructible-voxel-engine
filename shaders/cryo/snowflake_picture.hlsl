// A macro photograph of one snow crystal: clear ice (n = 1.31) lit from behind, as crystal photographers do it. A flat
// face lets the backdrop straight through; an edge, ridge or step bends the light away from it, so it draws itself as a
// line, dark or coloured by the lamps at the sides. Against a black backdrop the bent light shines instead.
// Lengths here are grid cells.
struct Params {
    int3 n; int width;
    int height; int row0; int sample; int samples;
    float3 right; float view_height;
    float3 up; float pan_right;
    float3 back; float pan_down;       // towards the camera
    float3 backdrop; float pad2;   // linear light
    int gem; float fire; float floor_z; float floor_half;   // the gem shot: velvet under the crystal
};
[[vk::binding(0)]] StructuredBuffer<Params> g_params;
[[vk::binding(1)]] StructuredBuffer<float> g_phi;
[[vk::binding(2)]] RWStructuredBuffer<float4> g_sum;
[[vk::binding(3)]] RWStructuredBuffer<uint> g_caustic;   // kFloor x kFloor x 3: where the lamp's light lands

static const float kIce = 1.31f;
static const int kFloor = 512;     // caustic map, each way
static const int kPhotons = 2048;  // rays from the lamp, each way: sixteen to a place
static const float3 kLamp = float3(-0.46f, 0.38f, 0.80f);   // towards the lamp of the gem shot, in the crystal's axes

// Red bends least and blue most. Real ice splits them very little; `fire` widens it, as a jeweller's light would
float index_of(Params q, int channel) { return kIce + q.fire * 0.03f * float(channel - 1); }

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

// The gem shot's surroundings: a dark room with small coloured lamps, and velvet below lit through the crystal
float3 floor_light(Params q, float3 at) {
    float2 f = (at.xy / q.floor_half * 0.5f + 0.5f) * kFloor - 0.5f;
    float3 got = 1.0f;
    if (all(f >= 1.0f) && all(f < kFloor - 3)) {
        got = 0.0f;
        int2 i = int2(f);
        float2 t = f - float2(i);
        float weights = 0.0f;
        for (int dy = -1; dy <= 2; ++dy)
            for (int dx = -1; dx <= 2; ++dx) {   // a smooth spread of the neighbouring places, against speckle
                float w = max(0.0f, 1.5f - abs(float(dx) - t.x)) * max(0.0f, 1.5f - abs(float(dy) - t.y));
                weights += w;
                int base = (i.y + dy) * kFloor + i.x + dx;
                got += w * float3(g_caustic[base], g_caustic[kFloor * kFloor + base], g_caustic[2 * kFloor * kFloor + base]);
            }
        got /= weights * 256.0f * float(kPhotons) * kPhotons / (float(kFloor) * kFloor);
    }
    float pool = exp(-1.3f * dot(at.xy, at.xy) / (q.floor_half * q.floor_half));
    // the lamp's share is what the ice let through or gathered; gathered light is bright
    return q.backdrop * (0.10f + 2.0f * pool * got * got * (0.6f + 0.4f * got));
}

float3 surroundings(Params q, float3x3 cam, float3 o, float3 d, float2 uv) {
    if (q.gem == 0) return studio(q, mul(cam, d), uv);
    // low lamps round the velvet: only light the ice has bent finds them, so each ridge and step picks up a colour
    float3 c = 0.0f;
    c += float3(1.00f, 0.55f, 0.18f) * 4.0f * spot(d, float3(0.90f, 0.20f, -0.38f), 18.0f);
    c += float3(0.15f, 0.45f, 1.00f) * 5.0f * spot(d, float3(-0.85f, -0.35f, -0.40f), 18.0f);
    c += float3(0.90f, 0.95f, 1.00f) * 3.5f * spot(d, float3(-0.20f, 0.90f, -0.38f), 24.0f);
    c += float3(0.80f, 0.25f, 1.00f) * 3.0f * spot(d, float3(0.30f, -0.90f, -0.32f), 20.0f);
    // the high lamps, seen as glints on the faces
    c += float3(1.00f, 0.96f, 0.90f) * 30.0f * spot(d, kLamp, 90.0f);
    c += float3(1.00f, 0.65f, 0.30f) * 14.0f * spot(d, float3(0.75f, 0.15f, 0.65f), 40.0f);
    c += float3(0.30f, 0.60f, 1.00f) * 16.0f * spot(d, float3(-0.05f, -0.70f, 0.70f), 40.0f);
    c += float3(0.95f, 0.97f, 1.00f) * 5.0f * spot(d, float3(0.20f, -0.15f, 0.97f), 70.0f);
    // strip lamps broken into lengths, at the heights the sloped ridges and steps mirror: each draws a fine bright line.
    // Ice mirrors only a fiftieth of what meets it head on, so these are very bright
    float turn = atan2(d.y, d.x);
    float high = smoothstep(0.62f, 0.70f, d.z) * (1.0f - smoothstep(0.80f, 0.88f, d.z));
    float side = smoothstep(0.20f, 0.30f, d.z) * (1.0f - smoothstep(0.42f, 0.52f, d.z));
    float low = max(0.0f, 1.0f - abs(d.z + 0.45f) / 0.08f);
    c += float3(0.85f, 0.93f, 1.00f) * 40.0f * high * smoothstep(0.45f, 0.85f, sin(3.0f * turn + 0.7f));
    c += float3(1.00f, 0.68f, 0.35f) * 30.0f * high * smoothstep(0.6f, 0.9f, sin(3.0f * turn + 3.6f));
    c += float3(0.45f, 0.70f, 1.00f) * 14.0f * side * smoothstep(0.3f, 0.8f, sin(5.0f * turn - 1.1f));
    c += float3(0.55f, 0.80f, 1.00f) * 3.0f * low * smoothstep(0.0f, 0.6f, sin(4.0f * turn - 1.1f));
    if (d.z < -0.02f) return c + floor_light(q, o + d * ((q.floor_z - o.z) / d.z));
    return c + float3(0.010f, 0.012f, 0.020f);
}

float3 shade(Params q, float3 o, float3 d, float limit, float2 uv, float ior) {
    float3x3 cam = float3x3(q.right, q.up, q.back); // rows, so that mul(cam, w) is w in the camera's frame
    float3 sum = 0.0f;
    float3 carry = 1.0f;
    for (int part = 0; part < 4; ++part) {
        float t;
        if (!march(q, o, d, false, limit, t)) break;
        float3 p = o + d * t, n = outward(q, p);
        if (dot(n, d) > 0.0f) n = -n;
        float f = fresnel(-dot(d, n), 1.0f / ior);
        sum += carry * f * surroundings(q, cam, p, reflect(d, n), uv);
        float3 in_d = normalize(refract(d, n, 1.0f / ior));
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
            float g = fresnel(dot(in_d, m), ior);
            if (g < 1.0f) {
                float3 leave = normalize(refract(in_d, -m, ior));
                if (!left) { out_o = x + leave * 0.8f; out_d = leave; carry = inner * (1.0f - g); left = true; }
                else sum += inner * (1.0f - g) * surroundings(q, cam, x, leave, uv);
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
    return sum + carry * surroundings(q, cam, o, d, uv);
}

// The lamp's own light, followed through the ice to the velvet: caustics where it gathers, shadow where it is turned away
void drop(float2 f, int channel, float amount) {
    if (!(all(f >= 0.0f) && all(f < kFloor - 1))) return;
    int2 i = int2(f);
    float2 t = f - float2(i);
    int base = channel * kFloor * kFloor + i.y * kFloor + i.x;
    InterlockedAdd(g_caustic[base], uint(256.0f * amount * (1.0f - t.x) * (1.0f - t.y) + 0.5f));
    InterlockedAdd(g_caustic[base + 1], uint(256.0f * amount * t.x * (1.0f - t.y) + 0.5f));
    InterlockedAdd(g_caustic[base + kFloor], uint(256.0f * amount * (1.0f - t.x) * t.y + 0.5f));
    InterlockedAdd(g_caustic[base + kFloor + 1], uint(256.0f * amount * t.x * t.y + 0.5f));
}

[numthreads(8, 8, 1)]
void PhotonMain(uint3 id : SV_DispatchThreadID) {
    Params q = g_params[0];
    int2 cell_at = int2(id.x, q.row0 + id.y);
    if (any(cell_at >= kPhotons)) return;
    int channel = q.sample;
    float ior = index_of(q, channel);
    // without the crystal this ray would land at `aim`
    float2 aim = ((float2(cell_at) + 0.5f) / kPhotons * 2.0f - 1.0f) * q.floor_half;
    float3 L = normalize(kLamp);
    float reach = length(float3(q.n)) * 0.5f + 4.0f;
    float3 o = float3(aim, q.floor_z) + L * ((reach - q.floor_z) / L.z);
    float3 d = -L;
    float amount = 1.0f;
    for (int part = 0; part < 3; ++part) {
        float t;
        if (!march(q, o, d, false, 3.0f * reach, t)) break;
        float3 p = o + d * t, n = outward(q, p);
        if (dot(n, d) > 0.0f) n = -n;
        amount *= 1.0f - fresnel(-dot(d, n), 1.0f / ior);
        float3 in_d = normalize(refract(d, n, 1.0f / ior));
        float3 at = p + in_d * 0.6f;
        bool left = false;
        for (int bounce = 0; bounce < 4 && !left; ++bounce) {
            float s;
            if (!march(q, at, in_d, true, 3.0f * reach, s)) return;
            float3 x = at + in_d * s, m = outward(q, x);
            if (dot(m, in_d) < 0.0f) m = -m;
            float g = fresnel(dot(in_d, m), ior);
            if (g < 0.999f) {
                d = normalize(refract(in_d, -m, ior));
                o = x + d * 0.8f;
                amount *= 1.0f - g;
                left = true;
            } else {
                in_d = reflect(in_d, -m);
                at = x + in_d * 0.6f;
            }
        }
        if (!left) return;
    }
    if (d.z > -0.05f) return;
    float3 land = o + d * ((q.floor_z - o.z) / d.z);
    drop((land.xy / q.floor_half * 0.5f + 0.5f) * kFloor - 0.5f, channel, amount);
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
    float3 o = q.right * (uv.x * q.view_height * q.width / q.height + q.pan_right) - q.up * (uv.y * q.view_height + q.pan_down) + q.back * reach;
    int at = px.y * q.width + px.x;
    float3 c;
    if (q.gem != 0 && q.fire > 0.0f) {
        // one colour to each sample, each with its own bend: the fire
        int channel = q.sample % 3;
        float3 keep = float3(channel == 0, channel == 1, channel == 2);
        c = 3.0f * keep * shade(q, o, -q.back, 2.0f * reach, float2(uv.x, -uv.y), index_of(q, channel));
    } else
        c = shade(q, o, -q.back, 2.0f * reach, float2(uv.x, -uv.y), kIce);
    if (q.gem != 0) c = min(c, 4.0f); // a lone ray that hit a lamp would otherwise sparkle as noise
    g_sum[at] = q.sample == 0 ? float4(c, 1.0f) : g_sum[at] + float4(c, 1.0f);
}
