// Cuts leaves out and blends levels of detail. Everything that is drawn afterwards tests for equal depth.
#define DVE_FOLIAGE_PIXEL
#include "common/foliage.hlsli"
void main(FoliageVertex i) {
    if (gPlantPicture.w < -0.5F) { const float2 d = float2(i.uvSky.x / DropWidth(i.uvSky.y, i.season.x), i.uvSky.y); clip(1.0F - dot(d, d)); return; }
    const float noise = FoliageNoise(i.position.xy);
    if (i.fade.x < 0.0F) clip(noise + i.fade.x);          // the coarser level: what the finer one leaves
    else if (i.fade.x < 1.0F) clip(i.fade.x - noise - 1.0e-4F);
    if (gLeafMaterial.x < 0.5F || gLeafMaterial.z < 0.5F) return;
    const FoliageUv t = FoliagePictureUv(i, noise);
    const float alpha = gLeafColor.SampleGrad(gLeafColorSampler, t.uv, t.dx, t.dy).a;
    // One pixel wide edge, drawn as a share of the frames
    const float edge = (alpha - 0.5F) / max(fwidth(alpha), 1.0e-3F) + 0.5F;
    // A leaf finer than a pixel has no edge left: it covers the share of the pixel that the map gives, or thin leaves would vanish far away
    const float fine = smoothstep(0.10F, 0.30F, max(length(t.dx), length(t.dy)) * max(gPlantLeaf.x, 1.0F));
    clip(gFoliageView.w > 0.5F ? lerp(min(edge, alpha * 4.0F), alpha, fine) - max(noise, 0.02F) : alpha - lerp(0.5F, 0.25F, fine));
    const float wear = gPlantSeason.z * smoothstep(0.42F, 1.0F, i.season.x);
    if (wear > 0.0F && gPlantPicture.w < 0.5F && LeafAges(i)) {
        const float2 q = LeafPlace(i);
        const float4 mask = gLeafMask.SampleGrad(gLeafMaskSampler, t.uv, t.dx, t.dy);
        const float light = gLeafMaterial.w > 0.5F ? gLeafScatter.SampleGrad(gLeafScatterSampler, t.uv, t.dx, t.dy).a : 1.0F;
        const float left = LeafWorn(q, mask.b, LeafVein(mask.a, light), i.season.yz, wear);
        const float pixel = max(length(t.dx), length(t.dy)) * max(gPlantLeaf.x, 1.0F);
        clip(gFoliageView.w > 0.5F ? left / max(pixel, 1.0e-6F) + 0.5F - max(noise, 0.02F) : left);
    }
}
