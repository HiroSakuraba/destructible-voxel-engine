#ifndef DVE_LEAF_SEASON_HLSLI
#define DVE_LEAF_SEASON_HLSLI
// How a leaf ages: it turns from the edge inwards while the veins stay green longest, then dries from the edge, tears,
// gets holes, curls and crinkles. Everything follows from the leaf's age (0 fresh, 1 dry) and two chances of its own.

float LeafHash(float2 p, float salt) {
    float3 q = frac(float3(p.xyx) * float3(0.1031F, 0.1030F, 0.0973F) + salt * 0.137F);
    q += dot(q, q.yzx + 33.33F);
    return frac((q.x + q.y) * q.z);
}
float LeafSoftNoise(float2 p, float salt) {
    const float2 c = floor(p), f = p - c, w = f * f * (3.0F - 2.0F * f);
    return lerp(lerp(LeafHash(c, salt), LeafHash(c + float2(1.0F, 0.0F), salt), w.x),
                lerp(LeafHash(c + float2(0.0F, 1.0F), salt), LeafHash(c + 1.0F, salt), w.x), w.y);
}

// How large a leaf is, from its vertices (leaf_plant.cpp).
float LeafMeters(float code) { return exp2((code * 255.0F - 255.0F) / 22.0F); }

// How far a dry leaf rises from its flat shape, in leaf widths. q: 0..1 over the leaf.
float LeafLift(float2 q, float2 own, float dry) {
    if (dry <= 0.0F) return 0.0F;
    const float x = q.x - 0.5F, y = q.y - 0.5F;
    const float sides = lerp(-0.35F, 1.7F, own.x), tip = lerp(-0.7F, 1.3F, frac(own.y * 7.31F)), twist = frac(own.x * 5.17F) - 0.5F;
    const float2 far = q + own * 31.0F;
    return dry * (sides * x * x + 0.8F * tip * y * abs(y) + 1.1F * twist * x * y +
                  0.095F * (LeafSoftNoise(far * 4.5F, 2.0F) - 0.5F) + 0.045F * (LeafSoftNoise(far * 11.0F, 4.0F) - 0.5F) + 0.014F * (LeafSoftNoise(far * 27.0F, 6.0F) - 0.5F));
}
float LeafDryness(float age, float curl) { return curl * (0.12F * smoothstep(0.25F, 0.55F, age) + 0.88F * smoothstep(0.55F, 1.0F, age)); }

// Distance to the nearest place where the leaf is worn away, in leaf widths; negative: gone.
// edge: distance from the outline (0..1: a quarter of the leaf); vein: 1 on strong veins, which hold out longest.
float LeafWorn(float2 q, float edge, float vein, float2 own, float wear) {
    if (wear <= 0.0F) return 1.0F;
    const float2 far = q + own * 17.0F; const float in0 = edge * 0.25F;
    // Edges crumble in bites of different sizes
    const float large = LeafSoftNoise(far * 7.0F, 21.0F), small = LeafSoftNoise(far * 26.0F, 23.0F);
    float left = in0 - wear * (0.16F * pow(large, 4.0F) + 0.020F * small * small);
    // Tears run in from the edge, between the veins
    const float2 c = q - float2(0.5F, 0.42F); const float r = length(c);
    const float turn = (atan2(c.x, c.y) / 6.2831853F + 0.5F) * 15.0F, sector = floor(turn);
    const float there = LeafHash(float2(sector, 1.0F), own.x * 97.0F);
    if (there < 0.55F * wear) {
        const float depth = (0.05F + 0.20F * LeafHash(float2(sector, 2.0F), own.y * 89.0F)) * wear;
        const float middle = sector + 0.3F + 0.4F * LeafHash(float2(sector, 3.0F), own.x * 53.0F);
        const float off = abs((turn - middle) * 0.41887902F * r + 0.022F * (LeafSoftNoise(far * 30.0F, 25.0F) - 0.5F));
        left = min(left, off - 0.013F * saturate(1.0F - in0 / depth) + (in0 < depth ? 0.0F : in0 - depth));
    }
    // Pinholes first, larger holes later
    [unroll] for (int layer = 0; layer < 3; ++layer) {
        const float cell = layer == 0 ? 0.170F : (layer == 1 ? 0.072F : 0.031F), late = layer == 0 ? saturate(wear * 1.6F - 0.7F) : wear;
        const float2 id = floor(far / cell);
        if (LeafHash(id, 31.0F + (float)layer) > late * (layer == 0 ? 0.34F : (layer == 1 ? 0.20F : 0.13F))) continue;
        const float size = cell * lerp(0.07F, 0.30F, pow(LeafHash(id, 37.0F), 2.0F));
        const float2 at = (id + 0.5F + 0.32F * (float2(LeafHash(id, 41.0F), LeafHash(id, 43.0F)) - 0.5F)) * cell;
        const float ragged = 0.65F + 0.75F * LeafSoftNoise(far * 1.6F / size * 0.5F, 45.0F);
        left = min(left, length(far - at) - size * ragged * (1.0F - 0.75F * vein));
    }
    return left;
}

struct LeafLook { float3 color; float3 light; float through; float turned; float dry; float spot; };

// mix: how much yellow, orange, red and purple; brown: x how far the dry colour goes, y of all leaves, some grey.
LeafLook AgeLeaf(float3 fresh, float3 freshLight, float2 q, float edge, float vein, float net, float2 own, float age, float4 mix, float brown, float worn) {
    LeafLook o; o.color = fresh; o.light = freshLight; o.through = 1.0F; o.turned = 0.0F; o.dry = 0.0F; o.spot = 0.0F;
    if (age <= 0.0F) return o;
    const float2 far = q + own * 23.0F;
    const float cloud = 0.6F * LeafSoftNoise(far * 3.0F, 51.0F) + 0.4F * LeafSoftNoise(far * 8.0F, 53.0F), grain = LeafSoftNoise(far * 34.0F, 55.0F);
    const float margin = (1.0F - edge) * (1.0F - edge);
    // Yellow leaves turn everywhere at once, red ones from the edge
    const float total = max(mix.x + mix.y + mix.z + mix.w, 1.0e-3F); const float4 share = mix / total;
    float hue = saturate(own.x + 0.42F * (cloud - 0.5F) + 0.16F * (margin - 0.3F) - 0.20F * vein - 0.07F * net);
    const float red = smoothstep(share.x, share.x + share.y + 0.05F, own.x);
    const float place = age + lerp(0.10F, 0.26F, red) * (margin - 0.35F) + 0.24F * (cloud - 0.5F) + 0.06F * (grain - 0.5F);
    o.turned = smoothstep(0.16F, 0.40F, place - lerp(0.10F, 0.0F, red) * vein);
    // The colours follow each other; each keeps its share and flows into the next
    const float3 yellow = float3(0.72F, 0.47F, 0.022F), orange = float3(0.72F, 0.185F, 0.012F), deep = float3(0.46F, 0.018F, 0.016F), purple = float3(0.105F, 0.010F, 0.026F);
    const float soft = 0.10F; float3 c = yellow;
    if (share.x <= 0.0F) hue = max(hue, 1.0e-3F);
    c = lerp(c, orange, share.x > 0.0F ? smoothstep(share.x - soft, share.x + soft, hue) : 1.0F);
    c = lerp(c, deep, share.x + share.y > 0.0F ? smoothstep(share.x + share.y - soft, share.x + share.y + soft, hue) : 1.0F);
    c = lerp(c, purple, share.w > 0.0F ? smoothstep(share.x + share.y + share.z - soft, share.x + share.y + share.z + soft, hue) : 0.0F);
    c *= 0.74F + 0.52F * cloud; c = lerp(c, c * float3(1.25F, 1.55F, 1.2F) + float3(0.05F, 0.03F, 0.0F), 0.75F * vein);
    c *= 1.0F + 0.35F * net * (red > 0.5F ? -0.5F : 0.6F) + 0.16F * (grain - 0.5F);
    // Green goes first, and what lies between is olive
    const float3 half0 = lerp(fresh, float3(fresh.g * 1.15F, fresh.g * 1.1F, fresh.b), 0.5F);
    o.color = o.turned < 0.5F ? lerp(fresh, lerp(half0, c, 0.35F), o.turned * 2.0F) : lerp(lerp(half0, c, 0.35F), c, o.turned * 2.0F - 1.0F);
    // Small dark spots
    const float2 id = floor(far * 24.0F); const float2 at = (id + 0.25F + 0.5F * float2(LeafHash(id, 61.0F), LeafHash(id, 63.0F))) / 24.0F;
    const float size = 0.0016F + 0.0105F * pow(LeafHash(id, 67.0F), 4.0F);
    if (LeafHash(id, 65.0F) < 0.55F * smoothstep(0.30F, 0.95F, age + 0.5F * (LeafSoftNoise(far * 2.2F, 69.0F) - 0.5F))) o.spot = smoothstep(size * 1.15F, size * 0.6F, length(far - at) * (0.75F + 0.5F * LeafSoftNoise(far * 260.0F, 71.0F)));
    // Dry tissue: from the edge, around holes, then all of it
    const float drying = age + 0.38F * (margin - 0.45F) + 0.34F * (cloud - 0.5F) + 0.10F * (grain - 0.5F) + 0.55F * saturate(1.0F - worn / 0.020F) * smoothstep(0.35F, 0.7F, age);
    o.dry = smoothstep(0.66F, 0.86F, drying) * saturate(brown * 2.0F);
    const float kind = own.y; // each leaf dries to its own brown
    float3 b = kind < 0.45F ? lerp(float3(0.135F, 0.060F, 0.022F), float3(0.235F, 0.108F, 0.036F), kind / 0.45F) : (kind < 0.8F ? lerp(float3(0.235F, 0.108F, 0.036F), float3(0.29F, 0.185F, 0.095F), (kind - 0.45F) / 0.35F) : float3(0.25F, 0.19F, 0.125F));
    b = lerp(b, b * float3(1.7F, 0.62F, 0.5F), 0.32F * red * saturate(2.4F - 3.0F * kind)); b *= 0.66F + 0.66F * cloud; b *= 1.0F - 0.55F * vein - 0.18F * net + 0.20F * (grain - 0.5F);
    o.color = lerp(o.color, b, o.dry * 0.96F);
    o.color = lerp(o.color, float3(0.030F, 0.017F, 0.010F), 0.88F * o.spot);
    // Light through: brighter and purer than what is reflected; little of it once the leaf is dry
    const float3 glow = saturate(c * float3(1.5F, 1.35F, 0.7F) + float3(0.10F, 0.04F, 0.0F) * (1.0F - red));
    o.light = lerp(lerp(freshLight, glow, o.turned), float3(0.42F, 0.17F, 0.040F), o.dry) * (1.0F - 0.9F * o.spot);
    o.through = lerp(1.0F, 0.42F, o.dry);
    return o;
}
#endif
