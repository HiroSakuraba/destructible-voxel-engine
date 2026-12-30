// Header: eye + reach, forward + rear guard. One bit per placement in source order.
[[vk::binding(0,0)]] StructuredBuffer<float4> spheres : register(t0);
[[vk::binding(1,0)]] RWStructuredBuffer<uint> masks : register(u0);
groupshared uint bits;
[numthreads(32,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0) bits = 0;
    GroupMemoryBarrierWithGroupSync();
    float4 eye = spheres[0], plane = spheres[1];
    float4 bound = spheres[2 + group.x * 32 + lane];
    float3 delta = bound.xyz - eye.xyz;
    float reach = eye.w + bound.w;
    if (bound.w >= 0 && dot(delta,delta) <= reach * reach &&
        dot(delta,plane.xyz) >= -plane.w - bound.w)
        InterlockedOr(bits, 1u << lane);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) masks[group.x] = bits;
}
