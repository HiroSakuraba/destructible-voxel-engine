#ifndef DVE_LEAF_SURFACE_HLSLI
#define DVE_LEAF_SURFACE_HLSLI
// Water on leaves. How it lies follows from the wax of the skin: on wax it draws itself together into beads that
// roll off; on a dull leaf it spreads into a film that darkens the leaf and shines.

#include "leaf_season.hlsli"

struct LeafWater {
    float cover;        // share of the pixel under standing water
    float film;         // under a thin film
    float2 slope;       // of the water's surface, in the plane that p lies in
    float lens;         // light gathered under a bead
};

// One round drop: a cut sphere that meets the leaf at a steep angle on wax, at a flat one on a dull leaf.
void AddBead(float2 offset, float radius, float wax, float pixel, float2 lightWay, inout LeafWater water) {
    const float2 d = offset / radius;
    const float r = length(d);
    const float inside = saturate((1.0F - r) * radius / max(pixel, 1.0e-6F) + 0.5F);
    if (inside <= water.cover) return;
    const float bend = lerp(0.45F, 0.96F, wax) * min(r, 1.0F);
    water.cover = inside;
    water.slope = d / max(r, 1.0e-4F) * bend / sqrt(max(1.0F - bend * bend, 0.02F));
    // The bead is a lens: bright on the side away from the sun, dark towards it
    water.lens = lerp(0.72F, 1.65F, saturate(0.5F - 0.6F * dot(d, lightWay)));
}

// p: metres on the leaf. down: the way that water runs, in the same plane (length: how steep).
LeafWater FindLeafWater(float2 p, float pixel, float2 down, float2 lightWay, float wax, float wetness, float rain, float seconds) {
    LeafWater water;
    water.cover = 0.0F; water.slope = 0.0F.xx; water.lens = 1.0F;
    const float patches = LeafSoftNoise(p * 160.0F, 3.0F) * 0.65F + LeafSoftNoise(p * 420.0F, 5.0F) * 0.35F;
    water.film = saturate(wetness * (1.3F - 1.25F * wax) - 0.45F * patches * (1.0F - 0.5F * wetness));
    // Beads narrower than two pixels are left to the film
    const float close = saturate(2.0F - pixel / 0.0011F);
    if (close <= 0.0F) return water;
    // On a dull leaf the outline of a drop is ragged
    const float2 ragged = (float2(LeafSoftNoise(p * 700.0F, 7.0F), LeafSoftNoise(p * 700.0F, 11.0F)) - 0.5F) * 0.0016F * (1.0F - wax);
    [unroll] for (int layer = 0; layer < 3; ++layer) {
        const float cell = layer == 0 ? 0.0105F : (layer == 1 ? 0.0052F : 0.0024F);
        const float2 c = floor(p / cell);
        const float there = LeafHash(c, 13.0F + (float)layer);
        const float share = wetness * lerp(0.28F, 0.80F, wax) * (layer == 0 ? 0.55F : 1.0F);
        // Steep waxy leaves cannot hold large drops
        const float held = layer == 0 ? saturate(1.25F - length(down) * wax) : 1.0F;
        if (there > share * held) continue;
        const float radius = cell * lerp(0.16F, 0.40F, LeafHash(c, 29.0F + (float)layer)) * lerp(1.12F, 0.95F, wax);
        const float2 middle = (c + 0.5F + (float2(LeafHash(c, 41.0F), LeafHash(c, 53.0F)) - 0.5F) * (1.0F - 2.2F * radius / cell)) * cell;
        AddBead(p + ragged - middle, radius, wax, pixel, lightWay, water);
    }
    if (rain > 0.0F && length(down) > 0.2F) {
        // Runs: drops that have grown too heavy slide down and leave a thin trail
        const float2 way = normalize(down), side = float2(-way.y, way.x);
        const float lane = 0.017F, column = floor(dot(p, side) / lane), chanceOfRun = LeafHash(float2(column, 3.0F), 61.0F);
        if (chanceOfRun < 0.25F + 0.6F * rain) {
            const float length0 = 0.16F, along = dot(p, way) + LeafHash(float2(column, 9.0F), 67.0F) * length0;
            const float turn = seconds * lerp(0.05F, 0.22F, wax) * (0.6F + 0.8F * chanceOfRun) / length0;
            const float head = frac(turn) * length0, here = along - floor(along / length0) * length0;
            const float wander = (LeafSoftNoise(float2(along * 90.0F, column), 71.0F) - 0.5F) * 0.005F;
            const float across = dot(p, side) - (column + 0.5F) * lane - wander;
            const float2 offset = side * across + way * (here - head) * (here < head ? 0.62F : 1.0F);
            AddBead(offset, lerp(0.0030F, 0.0021F, wax), wax, pixel, lightWay, water);
            const float behind = head - here;
            if (behind > 0.0F) water.film = max(water.film, (1.0F - behind / length0) * saturate(1.0F - abs(across) / 0.0013F) * lerp(0.9F, 0.25F, wax));
        }
    }
    water.cover *= close;
    return water;
}
#endif
