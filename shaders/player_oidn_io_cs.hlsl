// Pack / unpack compute pass for zero-copy inline oidn3-vulkan denoising.
// mode == 0 : reads color + guide textures -> writes tightly packed float3 buffers
//             suitable for oidnNewSharedBufferFromVulkan (color, albedo, normal).
// mode == 1 : reads denoised tightly packed float3 output buffer -> writes display texture.
// gFlags bit 0 : apply sRGB->linear on pack and linear->sRGB + saturate on unpack.

#include "common/live_bindings.hlsli"

DVE_LIVE_BIND(0,0) cbuffer OidnIoConstants : register(b0) {
    uint gWidth;
    uint gHeight;
    uint gMode;  // 0 = pack, 1 = unpack
    uint gFlags; // bit 0 = sRGB conversion
};

DVE_LIVE_BIND(1,0) Texture2D<float4> gColorIn : register(t0);
DVE_LIVE_BIND(2,0) Texture2D<float4> gAlbedoIn : register(t1);
DVE_LIVE_BIND(3,0) Texture2D<float4> gNormalIn : register(t2);
DVE_LIVE_BIND(4,0) RWStructuredBuffer<float> gPackedColor : register(u0);  // 3 floats/pixel
DVE_LIVE_BIND(5,0) RWStructuredBuffer<float> gPackedAlbedo : register(u1); // 3 floats/pixel
DVE_LIVE_BIND(6,0) RWStructuredBuffer<float> gPackedNormal : register(u2); // 3 floats/pixel
DVE_LIVE_BIND(7,0) RWStructuredBuffer<float> gPackedOutput : register(u3); // 3 floats/pixel (OIDN output)
DVE_LIVE_BIND(8,0) RWTexture2D<float4> gDisplayOut : register(u4);

float SrgbToLinear(float c) {
    return c <= 0.04045F ? c / 12.92F : pow((c + 0.055F) / 1.055F, 2.4F);
}

float LinearToSrgb(float c) {
    c = saturate(c);
    return c <= 0.0031308F ? 12.92F * c : 1.055F * pow(c, 1.0F / 2.4F) - 0.055F;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= gWidth || id.y >= gHeight) return;
    const uint idx = (id.y * gWidth + id.x) * 3u;
    const bool srgb = (gFlags & 1u) != 0u;
    if (gMode == 0u) {
        const float3 c = gColorIn.Load(int3(id.xy, 0)).rgb;
        const float3 a = gAlbedoIn.Load(int3(id.xy, 0)).rgb;
        const float3 n = gNormalIn.Load(int3(id.xy, 0)).xyz;
        gPackedColor[idx + 0u] = srgb ? SrgbToLinear(c.x) : c.x;
        gPackedColor[idx + 1u] = srgb ? SrgbToLinear(c.y) : c.y;
        gPackedColor[idx + 2u] = srgb ? SrgbToLinear(c.z) : c.z;
        gPackedAlbedo[idx + 0u] = saturate(a.x);
        gPackedAlbedo[idx + 1u] = saturate(a.y);
        gPackedAlbedo[idx + 2u] = saturate(a.z);
        const float lenSq = dot(n, n);
        const float3 un = lenSq > 1.0e-8F ? n * rsqrt(lenSq) : float3(0.0F, 0.0F, 0.0F);
        gPackedNormal[idx + 0u] = un.x;
        gPackedNormal[idx + 1u] = un.y;
        gPackedNormal[idx + 2u] = un.z;
    } else {
        const float3 outRgb = float3(
            gPackedOutput[idx + 0u],
            gPackedOutput[idx + 1u],
            gPackedOutput[idx + 2u]);
        gDisplayOut[id.xy] = srgb
            ? float4(LinearToSrgb(outRgb.x), LinearToSrgb(outRgb.y), LinearToSrgb(outRgb.z), 1.0F)
            : float4(outRgb, 1.0F);
    }
}
