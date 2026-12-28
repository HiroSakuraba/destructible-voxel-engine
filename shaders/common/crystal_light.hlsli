// Light that came through clear crystals, or was mirrored by them, on whatever lies below (player_crystal_light_cs.hlsl).
// Needs the frame constants and lamps of live_ibl_material_ps.hlsl.
struct CrystalLightSquare {
    float4 middle;  // of the specimen; w its radius
    float4 level;   // height, corner x, corner z; w which light: 0 the sun, 1..4 a lamp
    float4 axis;    // the square's first side (x, z), 1 / length of both sides
    float4 words;   // first word, texels a side, strength, 1: a bowl; as numbers
};
DVE_LIVE_BIND(8,0) StructuredBuffer<float4> gCrystalSquares : register(t49); // x of the first: how many; then four rows each
DVE_LIVE_BIND(9,0) StructuredBuffer<uint> gCrystalLight : register(t50);

// The square is smoothed as it is read, so that single rays do not show
float3 CrystalTexels(uint first, uint side, float2 uv) {
    const float2 s = uv * float(side) - 0.5F, f = frac(s); const int2 at = int2(floor(s)); const float2 g = 1.0F - f;
    const float2 w[4] = {g * g * g / 6.0F, (4.0F - 6.0F * f * f + 3.0F * f * f * f) / 6.0F, (4.0F - 6.0F * g * g + 3.0F * g * g * g) / 6.0F, f * f * f / 6.0F};
    float3 sum = 0.0F;
    [loop] for (int y = 0; y < 4; ++y) [loop] for (int x = 0; x < 4; ++x) {
        const int2 q = at + int2(x, y) - 1; if (any(q < 0) || any(q >= int(side))) continue;
        const uint k = first + 3u * (uint(q.y) * side + uint(q.x)); sum += w[x].x * w[y].y * float3(gCrystalLight[k], gCrystalLight[k + 1u], gCrystalLight[k + 2u]);
    }
    return sum / 65536.0F;
}
DVE_NOINLINE float SunAt(float3 p, float3 n) { return LiveSunMaps(p, n); } // one copy: drivers take long over each
// What falls on a surface at p that faces n, all lights together. Is the crystal itself in the shade, nothing comes through it.
DVE_NOINLINE float3 LightThroughCrystals(float3 p, float3 n) {
    const uint count = min((uint)gCrystalSquares[0].x, 256u); float3 sum = 0.0F;
    [loop] for (uint i = 0u; i < count; ++i) {
        CrystalLightSquare q; q.middle = gCrystalSquares[1u + 4u * i]; q.level = gCrystalSquares[2u + 4u * i]; q.axis = gCrystalSquares[3u + 4u * i]; q.words = gCrystalSquares[4u + 4u * i];
        const float over = p.y - q.level.x; if (abs(over) > 3.0F * q.middle.w) continue;
        const uint light = (uint)q.level.w; const float3 from = light == 0u ? 0.0F.xxx : gLamp[(light - 1u) * 4u].xyz;
        const float3 way = light == 0u ? -normalize(gSunDirectionIntensity.xyz) : normalize(p - from), main_ = light == 0u ? way : normalize(q.middle.xyz - from); if (way.y > -0.02F) continue;
        if (q.words.w > 0.5F && over > 0.12F * q.middle.w && distance(p, q.middle.xyz) < q.middle.w) { // in a bowl: a little less than all of it comes through the wall, uneven from facet to facet
            if (light == 0u) sum += gSunColorShadowStrength.rgb * (0.78F * saturate(1.5F * dot(n, -main_)) * gSunDirectionIntensity.w * saturate(gSunColorShadowStrength.w) * (1.0F - SunAt(p, -main_)) * SunAt(q.middle.xyz - main_ * (1.05F * q.middle.w), -main_));
            continue;
        }
        if (dot(p - q.middle.xyz, main_) < 0.0F && over > 0.25F * q.middle.w) continue; // between the light and the crystal
        const float2 on = p.xz + way.xz * (over / -way.y) - q.level.yz, uv = float2(dot(on, q.axis.xy), dot(on, float2(-q.axis.y, q.axis.x))) * q.axis.zw; if (any(uv < 0.0F) || any(uv > 1.0F)) continue;
        const float2 rim = saturate(min(uv, 1.0F - uv) * 10.0F); const float facing = lerp(1.0F, clamp(dot(n, -main_) / max(-main_.y, 0.2F), 0.0F, 2.0F), 0.75F) * saturate(4.0F * dot(n, -main_) + 0.5F);
        const float3 here = CrystalTexels((uint)q.words.x, (uint)q.words.y, uv) * (rim.x * rim.y * facing * q.words.z * saturate(3.0F - abs(over) / q.middle.w)); if (!any(here > 0.0005F)) continue;
        const float3 lit = q.middle.xyz - main_ * (1.05F * q.middle.w); float3 shine;
        if (light == 0u) shine = gSunColorShadowStrength.rgb * (gSunDirectionIntensity.w * saturate(gSunColorShadowStrength.w) * SunAt(lit, -main_) * CloudShade(p, gCloudShade, gCloudField));
        else {
            const uint k = light - 1u; const float4 color = gLamp[k * 4u + 2u];
            shine = color.rgb * (UltravioletAt(gLamp[k * 4u], gLamp[k * 4u + 1u], float4(0, 0, -1, color.w), q.middle.xyz, -main_, 0.0F) *
                    LampShadowMap(gCascadedStaticShadowDepth, gCascadedShadowSampler, gCascadedDynamicShadowDepth, gDynamicShadowSampler, gLamp[k * 4u + 3u], gShadowGrid, from, gLamp[k * 4u + 1u].xyz, lit, -main_, gShadowAtlasTexelBias.xy, (uint)gCascadeDepth[0].w, gShadowTurn));
        }
        sum += here * shine;
    }
    return sum;
}
