#include "common/live_bindings.hlsli"

struct MotionRecord {
    float4x4 currentView;
    float4x4 currentObject;
    float4x4 previousView;
    float4x4 previousObject;
    uint4 flags; // previous position offset, use saved pose, valid history, unused
};

DVE_LIVE_BIND(0,0) StructuredBuffer<MotionRecord> gObjects : register(t0);
DVE_LIVE_BIND(1,0) StructuredBuffer<float4> gPreviousPositions : register(t1);

struct MotionVertex {
    float4 position : SV_Position;
    float4 previous : TEXCOORD0;
};

MotionVertex main(DVE_LIVE_LOCATION(0) float3 position : POSITION,
                  uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    const MotionRecord record = gObjects[instance];
    MotionVertex output;
    // Match the live material pass, including its jitter, for the depth test.
    output.position = mul(record.currentView, mul(record.currentObject, float4(position, 1)));
    const float3 old = record.flags.y != 0 ? gPreviousPositions[record.flags.x + vertex].xyz : position;
    output.previous = mul(record.previousView, mul(record.previousObject, float4(old, 1)));
    if (record.flags.z == 0) output.previous.w = -1;
    return output;
}
