#include "common/object_sdf.hlsli"

struct FieldRay {
    float3 origin;
    float startMeters;
    float3 direction;
    float endMeters;
};
[[vk::binding(0,0)]] StructuredBuffer<int> pages;
[[vk::binding(1,0)]] StructuredBuffer<uint> bricks;
[[vk::binding(2,0)]] StructuredBuffer<FieldRay> rays;
[[vk::binding(3,0)]] RWStructuredBuffer<ObjectTrace> output;
struct Parameters {
    ObjectField field;
    uint rayCount;
    uint budget;
};
[[vk::push_constant]] ConstantBuffer<Parameters> parameters;

[numthreads(64,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= parameters.rayCount) return;
    FieldRay ray = rays[id.x];
    output[id.x] = trace_object_field(parameters.field, pages, bricks, ray.origin, ray.direction,
                                      ray.startMeters, ray.endMeters, parameters.budget);
}
