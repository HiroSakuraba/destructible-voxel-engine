#ifndef DVE_FOLIAGE_HLSLI
#define DVE_FOLIAGE_HLSLI
// Instanced plants (src/player/foliage_pass.cpp). Vertices and copies are read from storage buffers.
#include "live_bindings.hlsli"
#include "leaf_season.hlsli"

struct PlantVertex { float3 position; uint normal; float2 uv; uint color; uint shade; };
struct PlantInstance { float4 positionScale; float4 rotation; float4 tintPhase; };
DVE_LIVE_BIND(4,1) StructuredBuffer<PlantVertex> gPlantVertices : register(t60);
DVE_LIVE_BIND(5,1) StructuredBuffer<PlantInstance> gPlantInstances : register(t61);
DVE_LIVE_BIND(6,1) cbuffer FoliageFrame : register(b12) {
    float4 gFoliageView;    // x pixels that one metre covers at one metre, y seconds, z noise offset, w 1: edges are resolved over frames
    float4 gFoliageWind;    // xy direction, z speed m/s, w gust 0..1
    float4 gFoliageLight;   // x strength of light through leaves, y wetness, z rain, w season
};
DVE_LIVE_BIND(7,1) cbuffer FoliageLevel : register(b13) {
    float4 gLevelRange;     // pixels: x smallest, y largest; z size of the plant m, w farthest distance m
    float4 gPlantPicture;   // x half width, y bottom, z top, w number of views (0: a mesh, -1: falling drops)
    float4 gPlantSeason;    // x its own season (-1: the field's), y how far leaves differ, z wear, w curl
    float4 gPlantColors;    // how much yellow, orange, red, purple
    float4 gPlantLeaf;      // x leaves along a side of the map (0: no map), y brown, z 1: leaves know their size, w share shed
    float4 gPlantHeat; // x Celsius above the air, y share of a black body's heat it gives (0: by kind), z near infrared it throws back (below 0: by its look), w 1: points of solids say how wet they are
    float4 gGlowBody, gGlowShort, gGlowSeam, gGlowSpot; // what glows under ultraviolet: common/black_light.hlsli
};

struct FoliageVertex {
    float4 position : SV_Position;
    float3 worldPosition : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float4 color : COLOR0;          // rgb, w light let through
    float3 uvSky : TEXCOORD2;       // uv, sky seen
    nointerpolation float4 fade : TEXCOORD3;    // x share drawn (negative: the other share), y, z picture slots, w blend
    nointerpolation float4 rotation : TEXCOORD4;
    float4 leaf : TEXCOORD5;        // xyz place on the plant m, w copy's phase
    float4 ice : TEXCOORD7;         // x 0: no ice, else 1 clear .. 0.07 snow; y share of its sky that is free; zw which way that lies
    nointerpolation float4 season : TEXCOORD6;  // x age of the leaf, y, z its own chances, w dryness
};

// Exact steps, written out: the depth pass and the main pass must reach the same position to the last bit.
float3 RotateByQuaternion(float4 q, float3 v) {
    precise float3 a, r;
    a.x = q.y * v.z - q.z * v.y + q.w * v.x; a.y = q.z * v.x - q.x * v.z + q.w * v.y; a.z = q.x * v.y - q.y * v.x + q.w * v.z;
    r.x = v.x + 2.0F * (q.y * a.z - q.z * a.y); r.y = v.y + 2.0F * (q.z * a.x - q.x * a.z); r.z = v.z + 2.0F * (q.x * a.y - q.y * a.x);
    return r;
}

float3 UnpackPlantNormal(uint packed) {
    const float2 e = max(float2((int2)(uint2(packed << 16u, packed)) >> 16) / 32767.0F, -1.0F.xx);
    float3 n = float3(e, 1.0F - abs(e.x) - abs(e.y));
    if (n.z < 0.0F) n.xy = (1.0F - abs(n.yx)) * float2(n.x >= 0.0F ? 1.0F : -1.0F, n.y >= 0.0F ? 1.0F : -1.0F);
    return normalize(n);
}
float4 UnpackBytes(uint v) { return float4(v & 255u, v >> 8u & 255u, v >> 16u & 255u, v >> 24u) / 255.0F; }

// Slow bending of the whole plant in gusts that travel over the field, and quick trembling of leaves.
float3 WindOffset(float3 world, float3 origin, float3 normal, float4 shade, float size, float phase) {
    const float2 way = gFoliageWind.xy;
    const float time = gFoliageView.y, speed = gFoliageWind.z;
    const float along = dot(origin.xz, way);
    const float gust = 1.0F + gFoliageWind.w * (sin(along * 0.11F - time * 0.23F * speed) + 0.5F * sin(along * 0.043F + origin.x * 0.09F - time * 0.11F * speed));
    // Short plants follow the wind quickly, tall ones slowly
    const float rate = 5.5F / sqrt(1.0F + size);
    precise float push = speed * speed * 0.0035F * gust;
    precise float swing = push * (0.7F + 0.5F * sin(time * rate + phase));
    precise float bend = size * swing * shade.z / (1.0F + 1.5F * swing);
    precise float tremble = 0.0035F * speed * gust * shade.y * sin(time * (6.0F + 5.0F * shade.w) + 6.2831853F * shade.w + phase);
    precise float3 offset = float3(way.x * bend, -0.35F * bend * swing, way.y * bend) + normal * tremble;
    return offset;
}

// Water that drips in a cave. One vertex buffer holds the drop, which grows at its tip, lets go and falls, and the droplets that
// fly up where it lands. FoliagePass::rings works out the same moments for the rings on water.
static const float kDropSpeed = 9.0F; // that air allows, m/s
float DripSeconds(float fall) { const float e = exp(clamp(fall, 0.0F, 200.0F) * 9.81F / (kDropSpeed * kDropSpeed)); return kDropSpeed / 9.81F * log(e + sqrt(max(e * e - 1.0F, 0.0F))); }
FoliageVertex ExpandDrip(PlantVertex v, PlantInstance copy, float3 eye) {
    const float4 trait = UnpackBytes(v.color), more = UnpackBytes(v.shade); // see DripCode
    const uint piece = v.shade & 255u, kind = v.shade >> 8u & 255u;
    const float fall = asfloat(v.normal) * copy.positionScale.w, falling = DripSeconds(fall), period = max(exp2(trait.w * 12.0F - 2.0F), falling + 0.4F);
    const float turn = gFoliageView.y / period + trait.x + copy.tintPhase.w, t = frac(turn) * period, k = 9.81F / kDropSpeed;
    const float3 tip = copy.positionScale.xyz + RotateByQuaternion(copy.rotation, v.position * copy.positionScale.w);
    const float full = 0.0026F * trait.z * 4.0F;
    float3 at = tip, up = float3(0.0F, 1.0F, 0.0F); float radius = 0.0F, high = 0.0F, neck = 0.0F;
    if (piece == 0u) {
        if (t < falling) { // it swings between flat and long as it falls
            const float speed = kDropSpeed * tanh(k * t), swing = 0.16F * sin(95.0F * t) * exp(-4.0F * t);
            radius = full * (1.0F + swing); high = full * (1.0F - 1.6F * swing) + speed / 240.0F;
            at.y -= kDropSpeed * kDropSpeed / 9.81F * log(cosh(k * t)) + 1.3F * full;
        } else if ((kind & 2u) == 0u) { // fills evenly, and draws out before it lets go
            const float grown = saturate((t - falling) / (period - falling));
            radius = 1.25F * full * pow(lerp(0.10F, 1.0F, grown), 1.0F / 3.0F); neck = smoothstep(0.60F, 1.0F, grown); high = radius * (1.0F + 0.35F * neck);
            at.y -= high * lerp(0.10F, 0.52F, neck); // it wraps the round end of the stone, then sags off it
        }
    } else {
        const float age = t - falling, hit = kDropSpeed * tanh(k * falling), splash = more.z * 2.0F * saturate(hit / 5.5F), cycle = fmod(floor(turn), 61.0F);
        const float2 id = float2((float)piece + 13.0F * more.w * 255.0F, cycle);
        const float a = 6.2831853F * (LeafHash(id, 3.0F) * 0.35F + 0.1F * (float)piece), steep = (kind & 1u) != 0u ? lerp(1.05F, 1.45F, LeafHash(id, 5.0F)) : lerp(0.55F, 1.20F, LeafHash(id, 5.0F));
        const float speed = splash * lerp(0.45F, 1.55F, LeafHash(id, 7.0F)), share = LeafHash(id, 9.0F);
        const float3 start = float3(cos(a) * cos(steep), sin(steep), sin(a) * cos(steep)) * speed, now = start - float3(0.0F, 9.81F * age, 0.0F);
        const float3 off = start * age - float3(0.0F, 4.905F * age * age, 0.0F);
        if (age > 0.0F && age < 0.7F && splash > 0.05F && off.y > ((kind & 1u) != 0u ? 0.0F : -0.12F)) {
            at = tip - float3(0.0F, fall - 0.003F, 0.0F) + off + float3(cos(a), 0.0F, sin(a)) * 0.004F;
            radius = full * lerp(0.14F, 0.36F, share * share); high = radius + length(now) / 240.0F; up = normalize(now + float3(0.0F, 1.0e-4F, 0.0F));
        }
    }
    const float3 toEye = normalize(eye - at); const float far = distance(eye, at), pixel = far / max(gFoliageView.x, 1.0F);
    up = up - toEye * dot(up, toEye); up = dot(up, up) > 1.0e-6F ? normalize(up) : float3(0.0F, 1.0F, 0.0F);
    const float3 right = normalize(cross(up, toEye) + float3(1.0e-5F, 0.0F, 0.0F));
    if (radius > 0.0F) { const float least = min(0.55F * pixel, 1.8F * radius); radius = max(radius, least); high = max(high, least); } // thin threads of water would flicker
    const float2 corner = v.uv * 2.0F - 1.0F;
    FoliageVertex o;
    o.worldPosition = at + right * corner.x * radius + up * corner.y * high;
    o.normal = toEye; o.color = 1.0F.xxxx; o.uvSky = float3(corner, trait.y);
    o.fade = float4(1.0F, 0.0F, 0.0F, 0.0F); o.rotation = float4(right, 0.0F); o.leaf = float4(up, 0.0F);
    o.position = 0.0F.xxxx; o.season = float4(neck, 0.0F, 0.0F, 0.0F); o.ice = float4(0.0F, 1.0F, 0.0F, 0.0F);
    return o;
}
// Half the width of a drop at a height of -1 to 1: round, or drawn out to its tip
float DropWidth(float y, float neck) { return 1.0F - 0.55F * neck * smoothstep(-0.25F, 1.0F, y); }

// Drops hang on the tips of leaves, grow, let go and fall to the ground. A quad that faces the eye.
FoliageVertex ExpandDrop(uint vertexId, PlantInstance copy, float3 eye) {
    const PlantVertex v = gPlantVertices[vertexId];
    if (v.normal != 0u) return ExpandDrip(v, copy, eye);
    const float4 trait = UnpackBytes(v.color);      // x phase, y wax, z size, w chance
    const float wax = trait.y, rain = gFoliageLight.z, wetness = gFoliageLight.y;
    const float period = lerp(4.5F, 1.6F, wax) / (0.25F + rain) * (0.7F + 0.6F * trait.z);
    const float turn = gFoliageView.y / period + trait.x + copy.tintPhase.w;
    const float t = frac(turn) * period;
    const float4 shade = UnpackBytes(v.shade);
    float3 tip = copy.positionScale.xyz + RotateByQuaternion(copy.rotation, v.position * copy.positionScale.w);
    tip += WindOffset(tip, copy.positionScale.xyz, float3(0.0F, 1.0F, 0.0F), float4(1.0F, 0.0F, shade.z, 0.0F), gLevelRange.z * copy.positionScale.w, copy.tintPhase.w);
    const float hang = min(period * 0.6F, period - 0.5F), fall = max(t - hang, 0.0F);
    const float speed = 9.81F * fall, dropped = 0.5F * speed * fall;
    const float grown = saturate(t / max(hang, 0.05F));
    // Heavier on dull leaves, which hold the water longer
    float radius = lerp(0.0027F, 0.0019F, wax) * (0.75F + 0.5F * trait.z) * lerp(0.35F, 1.0F, sqrt(grown));
    const bool there = trait.w < saturate(wetness * 0.8F + rain) && tip.y - dropped > copy.positionScale.y - 0.05F;
    if (!there) radius = 0.0F;
    const float3 toEye = normalize(eye - tip);
    const float3 right = normalize(cross(float3(0.0F, 1.0F, 0.0F), toEye) + float3(1.0e-5F, 0.0F, 0.0F)), up = cross(toEye, right);
    const float2 corner = v.uv * 2.0F - 1.0F;
    FoliageVertex o;
    // A falling drop is drawn as long as the way it falls during a 1/120 s exposure
    o.worldPosition = tip + float3(0.0F, -dropped - radius * 0.8F, 0.0F) + right * corner.x * radius + up * corner.y * (radius * 1.15F + speed / 240.0F);
    o.normal = toEye;
    o.color = 1.0F.xxxx; o.uvSky = float3(corner, 1.0F);
    o.fade = float4(1.0F, 0.0F, 0.0F, 0.0F); o.rotation = float4(right, 0.0F); o.leaf = float4(up, 0.0F);
    o.position = 0.0F.xxxx; o.season = 0.0F.xxxx; o.ice = 0.0F.xxxx;
    return o;
}

// x age, y and z chances of this leaf alone. Sunlit leaves are a little ahead.
float3 LeafOwn(float leafCode, float copyPhase, float sky) {
    const float2 id = float2(leafCode * 255.0F, floor(copyPhase * 159.0F));
    const float season = gPlantSeason.x >= 0.0F ? gPlantSeason.x : gFoliageLight.w;
    const float late = LeafHash(id, 81.0F);
    const float age = season <= 0.0F ? 0.0F : saturate(season * (1.0F + gPlantSeason.y) - gPlantSeason.y * late + 0.12F * (sky - 0.5F) * min(season * 4.0F, 1.0F));
    return float3(age, LeafHash(id, 83.0F), LeafHash(id, 85.0F));
}

// towardsEye: where the pictures are looked at from, for one copy.
FoliageVertex ExpandPlant(uint vertexId, uint instanceId, float3 eye, bool parallel, bool fading) {
    const PlantInstance copy = gPlantInstances[instanceId];
    const float scale = copy.positionScale.w;
    FoliageVertex o;
    o.fade = float4(1.0F, 0.0F, 0.0F, 0.0F);
    o.rotation = copy.rotation;
    const float3 toEye = parallel ? eye : eye - copy.positionScale.xyz;
    precise float3 local, normal;
    float4 shade;
    o.season = 0.0F.xxxx; o.ice = 0.0F.xxxx;
    if (gPlantPicture.w < -0.5F) return ExpandDrop(vertexId, copy, eye);
    if (gPlantPicture.w < 0.5F) {
        const PlantVertex v = gPlantVertices[vertexId];
        local = v.position;
        normal = RotateByQuaternion(copy.rotation, UnpackPlantNormal(v.normal));
        const float4 c = UnpackBytes(v.color);
        o.color = float4(2.0F * c.rgb * c.rgb * copy.tintPhase.rgb, c.a);
        shade = UnpackBytes(v.shade);
        if (gPlantLeaf.x < -0.5F) { // ice does not bend: the bytes of the wind say how it shines
            const uint b = v.shade >> 8u & 255u; o.ice = float4(max((b >> 4u) / 15.0F, 0.01F) /* 0.01: stones and sand in such a cave */, (b & 15u) / 15.0F, shade.zw * 2.0F - 1.0F); shade.yzw = 0.0F.xxx;
        }
        else if (gPlantHeat.w > 0.5F) { o.ice.y = shade.w; } // y how wet dripping water keeps it
        o.uvSky = float3(v.uv, shade.x);
        if (c.a > 0.0F) {
            o.season.xyz = LeafOwn(shade.w, copy.tintPhase.w, shade.x);
            o.season.w = LeafDryness(o.season.x, gPlantSeason.w);
            if (gPlantLeaf.z > 0.5F && shade.y > 0.0F) {
                const float meters = LeafMeters(shade.y);
                const float2 at = frac(v.uv * gPlantLeaf.x), q = float2(at.x, 1.0F - at.y);
                local += UnpackPlantNormal(v.normal) * (meters * LeafLift(q, o.season.yz, o.season.w));
                shade.y = 0.63F;
            }
            // Leaves that have fallen: decided for the whole leaf, so without the light, which differs from corner to corner
            if (gPlantLeaf.w > 0.0F && LeafHash(float2(shade.w * 255.0F, floor(copy.tintPhase.w * 77.0F)), 87.0F) < gPlantLeaf.w * smoothstep(0.35F, 1.0F, LeafOwn(shade.w, copy.tintPhase.w, 0.5F).x)) local = 0.0F.xxx;
        }
    } else {
        // Two of the pictures lie on either side of the direction that the plant is seen from
        const float3 seen = RotateByQuaternion(float4(-copy.rotation.xyz, copy.rotation.w), toEye);
        const float angle = atan2(seen.x, seen.z), views = gPlantPicture.w;
        const float slot = angle / 6.2831853F * views + views;
        o.fade.yzw = float3(fmod(floor(slot), views), fmod(floor(slot) + 1.0F, views), frac(slot));
        const float2 corner = float2(vertexId == 1u || vertexId == 2u ? 1.0F : 0.0F, vertexId >= 2u ? 1.0F : 0.0F);
        const float side = (corner.x * 2.0F - 1.0F) * gPlantPicture.x;
        local = float3(cos(angle) * side, lerp(gPlantPicture.z, gPlantPicture.y, corner.y), -sin(angle) * side);
        normal = normalize(float3(toEye.x, 0.0F, toEye.z));
        o.color = float4(copy.tintPhase.rgb, 1.0F);
        const float up = 1.0F - corner.y;
        shade = float4(1.0F, 0.0F, up * up, 0.0F);
        o.uvSky = float3(corner, 1.0F);
        o.season = float4(0.0F, copy.tintPhase.w, 0.0F, 0.0F);
    }
    const float distanceMeters = length(toEye);
    if (fading) {
        // Between two levels, each draws its share of the pixels
        const float pixels = gFoliageView.x * gLevelRange.z * scale / max(distanceMeters, 1.0e-3F);
        const float below = saturate((pixels / max(gLevelRange.x, 1.0e-3F) - 1.0F) / 0.15F);
        const float above = saturate((pixels / max(gLevelRange.y, 1.0e-3F) - 1.0F) / 0.15F);
        const float far = saturate((gLevelRange.w - distanceMeters) / (0.12F * gLevelRange.w));
        o.fade.x = above > 0.0F ? -max(above, 1.0e-4F) : below * far;
        if (above >= 1.0F || (above <= 0.0F && below * far <= 0.0F)) { local = 0.0F.xxx; }
    }
    precise float3 world = copy.positionScale.xyz + RotateByQuaternion(copy.rotation, local * scale);
    world = world + WindOffset(world, copy.positionScale.xyz, normal, shade, gLevelRange.z * scale, copy.tintPhase.w);
    o.worldPosition = world;
    o.normal = normal;
    o.leaf = float4(local * scale, copy.tintPhase.w);
    o.position = 0.0F.xxxx;
    return o;
}

// Interleaved gradient noise; moves every frame when edges are resolved over frames.
float FoliageNoise(float2 pixel) {
    return frac(52.9829189F * frac(dot(floor(pixel) + 5.588238F * gFoliageView.z, float2(0.06711056F, 0.00583715F))));
}

#ifdef DVE_FOLIAGE_PIXEL
DVE_LIVE_IMAGE(20,3) Texture2D<float4> gLeafColor : register(t70);
DVE_LIVE_IMAGE(20,3) SamplerState gLeafColorSampler : register(s20);
DVE_LIVE_IMAGE(21,3) Texture2D<float4> gLeafNormal : register(t71);
DVE_LIVE_IMAGE(21,3) SamplerState gLeafNormalSampler : register(s21);
DVE_LIVE_IMAGE(22,3) Texture2D<float4> gLeafMask : register(t72);
DVE_LIVE_IMAGE(22,3) SamplerState gLeafMaskSampler : register(s22);
DVE_LIVE_IMAGE(23,3) Texture2D<float4> gLeafScatter : register(t73);
DVE_LIVE_IMAGE(23,3) SamplerState gLeafScatterSampler : register(s23);
DVE_LIVE_BIND(24,3) cbuffer FoliageMaterial : register(b14) {
    float4 gLeafMaterial;   // x 1: a leaf, y roughness, z 1: has maps, w 1: the colour of the light through leaves is a map
    float4 gLeafSurface;    // x wax, y translucence (solids: light that soaks in; from 2 on the skin of a fruit), z 1: ages with the season (solids: metres of relief; cut fruit: metres to the other side), w tiny hairs
};

struct FoliageUv { float2 uv; float2 dx; float2 dy; };
FoliageUv FoliagePictureUv(FoliageVertex i, float noise) {
    FoliageUv o;
    o.uv = i.uvSky.xy; o.dx = ddx(o.uv); o.dy = ddy(o.uv);
    if (gPlantPicture.w > 0.5F) {
        const float slot = frac(noise * 7.13F + 0.31F) < i.fade.w ? i.fade.z : i.fade.y;
        o.uv.x = (slot + clamp(o.uv.x, 0.004F, 0.996F)) / gPlantPicture.w;
        o.dx.x /= gPlantPicture.w; o.dy.x /= gPlantPicture.w;
    }
    return o;
}

// Place on the leaf, 0..1, v upwards; strong veins of the fresh leaf.
float2 LeafPlace(FoliageVertex i) { const float2 q = frac(i.uvSky.xy * max(gPlantLeaf.x, 1.0F)); return float2(q.x, 1.0F - q.y); }
float LeafVein(float height, float light) { return saturate((0.80F - light) * 2.2F); }
// Shadows that ridges and grains of a solid throw on each other. toUv: how the place on the map changes per metre along x, y, z.
float ReliefShadow(FoliageUv t, float here, float3 gradU, float3 gradV, float3 N, float3 L, float relief, float noise) {
    const float up = dot(N, L); if (up <= 0.02F || relief <= 0.0F) return 1.0F;
    const float3 side = L - N * up; const float2 run = float2(dot(gradU, side), dot(gradV, side));
    const float far = min(relief * 0.5F / up, 0.045F); float shut = 0.0F;
    [loop] for (int k = 0; k < 8; ++k) {
        const float s = (k + 0.35F + 0.65F * noise) / 8.0F, way = far * s * s;
        const float over = (gLeafMask.SampleGrad(gLeafMaskSampler, t.uv + run * way, t.dx, t.dy).a - here) * relief - way * up - 0.006F * relief;
        shut = max(shut, over / (0.12F * way + 0.004F * relief + 1.0e-5F));
    }
    return 1.0F - 0.92F * saturate(shut);
}
bool LeafAges(FoliageVertex i) { return gLeafMaterial.x > 0.5F && gLeafSurface.z > 0.5F && i.season.x > 0.0F; }
#endif
#endif
