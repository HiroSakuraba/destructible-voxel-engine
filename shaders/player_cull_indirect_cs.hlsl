// Depth is standard Vulkan Z. Each group compacts one compatible mesh/material
// range. Ordered prefix sums keep instance IDs, descriptor offsets and ties stable.
#include "common/live_bindings.hlsli"
struct Candidate {
    float4x4 model;
    float4 lo;
    float4 hi;
    uint4 draw;   // index count, first index, batch start, batch size
    float4 sphere; // local center and radius
    float4 cone;   // axis and sine of enclosing half angle, negative disables
};
struct Cascade {
    float4 centerRadius, right, up, forward, depthAndAtlas, atlasScaleOffset;
};
DVE_LIVE_BIND(0,0) cbuffer Visibility : register(b0) {
    float4x4 currentVP;
    float4x4 previousVP;
    uint4 frame; // width, height, phase (0 predict, 1 repair), history valid
    Cascade cascades[12]; // phase 2: frame.w is the instance count
    float4 eye;
};
DVE_LIVE_BIND(1,0) StructuredBuffer<Candidate> objects : register(t0);
DVE_LIVE_BIND(2,0) StructuredBuffer<float> pyramid : register(t1);
DVE_LIVE_BIND(3,0) RWStructuredBuffer<uint> commands : register(u0);

float sampleMax(uint2 cell, uint level) {
    uint size = 64u >> level;
    uint2 block = cell / size;
    uint start = 341 * (block.y * ((frame.x + 63) / 64) + block.x);
    uint2 local = cell % size;
    return pyramid[start + (1024 - 4 * size * size) / 3 + local.y * size + local.x];
}

// Plane equations pulled back into object space. Keep intersecting spheres.
// No camera tests are applied to light-space visibility.
bool outsidePlane(float4 p, float4 s) {
    float d = dot(p, float4(s.xyz, 1));
    return d < -(s.w + 1e-4) * length(p.xyz) - 1e-4;
}
uint rejectCluster(Candidate c) {
    if (!(c.sphere.w > 0)) return 0;
    const float4x4 m = mul(currentVP, c.model);
    if (outsidePlane(m[3]+m[0], c.sphere) || outsidePlane(m[3]-m[0], c.sphere) ||
        outsidePlane(m[3]+m[1], c.sphere) || outsidePlane(m[3]-m[1], c.sphere) ||
        outsidePlane(m[2], c.sphere) || outsidePlane(m[3]-m[2], c.sphere)) return 3;
    if (c.cone.w >= 0) {
        // Rigid draws only. Bound all normals and all positions in the sphere.
        float3 toEye = mul(eye.xyz - mul(c.model, float4(c.sphere.xyz,1)).xyz, (float3x3)c.model);
        float cosine = sqrt(saturate(1 - c.cone.w*c.cone.w));
        float upper = dot(toEye,c.cone.xyz)*cosine + length(toEye)*c.cone.w;
        if (upper < -c.sphere.w - 1e-4) return 4;
    }
    return 0;
}

bool occluded(Candidate c, float4x4 vp, bool history) {
    float2 lo = 1, hi = -1;
    float nearest = 1;
    uint outside = 63;
    [unroll] for (uint i = 0; i < 8; ++i) {
        float3 p = float3(i&1 ? c.hi.x : c.lo.x, i&2 ? c.hi.y : c.lo.y, i&4 ? c.hi.z : c.lo.z);
        float4 q = mul(vp, mul(c.model, float4(p,1)));
        if (!all(isfinite(q)) || q.w <= 1e-4 || q.z <= 0) return false;
        float3 ndc = q.xyz / q.w;
        outside &= (ndc.x < -1.0001 ? 1 : 0) | (ndc.x > 1.0001 ? 2 : 0)
                 | (ndc.y < -1.0001 ? 4 : 0) | (ndc.y > 1.0001 ? 8 : 0)
                 | (ndc.z > 1.0001 ? 16 : 0);
        lo = min(lo, ndc.xy);
        hi = max(hi, ndc.xy);
        nearest = min(nearest, ndc.z);
    }
    if (outside != 0) return !history;
    float2 dims = float2(frame.xy);
    uint2 a = uint2(clamp((lo * 0.5 + 0.5) * dims - 1, 0, dims - 1));
    uint2 b = uint2(clamp((hi * 0.5 + 0.5) * dims + 1, 0, dims - 1));
    uint level = clamp(firstbithigh(max(1u, max(b.x-a.x, b.y-a.y))), 2, 6);
    a >>= level;
    b >>= level;
    // Large occluders are cheap to keep. Never approximate a wide footprint by just its corners.
    if (any(b - a > 3)) return false;
    [loop] for (uint y = a.y; y <= b.y; ++y)
        [loop] for (uint x = a.x; x <= b.x; ++x)
            if (nearest <= sampleMax(uint2(x,y), level) + 2e-5) return false;
    return true;
}

// Test light-space planes independently of camera visibility. Keep near
// casters for directional light depth pancaking, including off-camera ones.
bool casterVisible(Candidate c, Cascade light) {
    uint outside = 31;
    [unroll] for (uint i = 0; i < 8; ++i) {
        float3 p = float3(i&1 ? c.hi.x : c.lo.x, i&2 ? c.hi.y : c.lo.y, i&4 ? c.hi.z : c.lo.z);
        float3 world = mul(c.model,float4(p,1)).xyz;
        float3 d = world - light.centerRadius.xyz;
        bool lamp = light.depthAndAtlas.w > 0;
        float z = dot(lamp ? d : world, light.forward.xyz);
        float r = (lamp ? z * light.depthAndAtlas.w : max(light.centerRadius.w,1e-5)) + 1e-3;
        float x = dot(d,light.right.xyz), y = dot(d,light.up.xyz);
        outside &= (x < -r ? 1 : 0) | (x > r ? 2 : 0) |
                   (y < -r ? 4 : 0) | (y > r ? 8 : 0) |
                   (z > light.depthAndAtlas.y + 1e-3 ? 16 : 0);
    }
    return outside == 0;
}

void emitDraw(uint offset, uint index, uint4 draw, uint instance) {
    uint base = offset + 1 + index * 5;
    commands[base] = draw.x;
    commands[base+1] = 1;
    commands[base+2] = draw.y;
    commands[base+3] = 0;
    commands[base+4] = instance;
}

groupshared uint2 sums[64];
[numthreads(64,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    // The first batchCount records double as a compact batch directory.
    uint2 batch = objects[group.x].draw.zw;
    bool shadow = frame.z == 2;
    uint start = shadow ? 6 * (batch.x + frame.w * group.y) : batch.x * 13;
    uint material = start + 6 * batch.y;
    uint state = start + 12 * batch.y + lane;
    uint4 draw = 0;
    uint instance = lane;
    bool depthDraw = false, visible = false;
    if (lane < batch.y) {
        Candidate c = objects[batch.x + lane];
        draw = c.draw;
        // Independent index ranges of a single object share instance zero.
        if (c.lo.w != 0) instance = 0;
        if (shadow) {
            depthDraw = casterVisible(c, cascades[group.y]);
        } else if (frame.z == 0) {
            uint reject = rejectCluster(c);
            if (!reject) depthDraw = frame.w == 0 || !occluded(c, previousVP, true);
            commands[state] = reject != 0 ? reject : (depthDraw ? 1 : 0);
        } else if (commands[state] < 3) {
            bool early = commands[state] != 0;
            visible = !occluded(c, currentVP, false);
            depthDraw = visible && !early;
            commands[state] = early ? 1 : (visible ? 2 : 0);
        }
    }
    sums[lane] = uint2(depthDraw, visible);
    [unroll] for (uint step = 1; step < 64; step <<= 1) {
        GroupMemoryBarrierWithGroupSync();
        uint2 add = lane >= step ? sums[lane-step] : 0;
        GroupMemoryBarrierWithGroupSync();
        sums[lane] += add;
    }
    if (depthDraw) emitDraw(start, sums[lane].x-1, draw, instance);
    if (visible) emitDraw(material, sums[lane].y-1, draw, instance);
    if (lane == 63) {
        commands[start] = sums[63].x;
        if (!shadow) commands[material] = sums[63].y;
    }
}
