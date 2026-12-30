float4 main(float4 position : SV_Position, float4 previous : TEXCOORD0) : SV_Target0 {
    if (previous.w <= 0.0001F) return float4(0, 0, 0, -1);
    const float2 uv = previous.xy / previous.w * 0.5F + 0.5F;
    return float4(uv, log2(previous.w), 1);
}
