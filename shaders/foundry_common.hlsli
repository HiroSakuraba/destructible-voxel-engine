cbuffer Parameters : register(b0) {
    uint3 dims;
    uint passId;
    float4 params[8];
};
RWStructuredBuffer<float4> state : register(u1);
