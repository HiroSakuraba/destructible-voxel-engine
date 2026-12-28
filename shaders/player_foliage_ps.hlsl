// Lit plants. Sun shadows and the light of the sky are those of every other surface (live_ibl_material_ps.hlsl);
// leaves also let light through, in the colour of the light that crossed them.
#define main LiveMaterialMain
#include "live_ibl_material_ps.hlsl"
#undef main
#define DVE_FOLIAGE_PIXEL
#include "common/foliage.hlsli"
#include "common/leaf_surface.hlsli"

float3 PlantBlackLight(float3 p, float3 n, float3 base, float open, bool leaf, float through, float3 V) {
    if (gUvPlace.w <= 0.0F) return 0.0F.xxx;
    float e = UltravioletAt(gUvPlace, gUvWay, gUvMore, p, dot(n, V) < 0.0F ? -n : n, leaf ? 0.4F : 0.35F), shade = 0.5F + 0.5F * open;
    e *= BlackLightVisibility(p, dot(n, V) < 0.0F ? -n : n);
    float3 glow = MineralGlow(gGlowBody, gGlowShort, gGlowSeam, gGlowSpot, gUvMore.y, p, base);
    float3 light = glow * AfterGlow(gUvMore, gGlowBody.w) * shade;
    if (leaf && gUvMore.z < 0.0F) light += float3(0.30F, 0.012F, 0.016F) * saturate((base.g - base.r) / max(base.g, 0.02F) * 2.5F); // the green of leaves glows dark red
    light += pow(max(lerp(base, dot(base, float3(0.30F, 0.55F, 0.15F)).xxx, 0.6F), 0.0F.xxx), 0.6F) * VioletOf(gUvMore) * (0.2F + 0.8F * open);
    return light * e / kPi;
}

// The mirror image and the glint of clean water (reflects 2 %).
float3 WaterShine(float3 N, float3 V, float3 L, float3 sun, float sky, out float reflected) {
    reflected = 0.02F + 0.98F * pow(1.0F - saturate(dot(N, V)), 5.0F);
    const float3 way = RotateEnvironmentDirectionY(reflect(-V, N), gEnvironmentParameters.x);
    float3 light = gSpecularPrefilter.SampleLevel(gSpecularSampler, way, 0.06F * gEnvironmentParameters.w).rgb * reflected * sky * max(0.0F, gEnvironmentParameters.y);
    return light + ShadeDirectLight(N, V, L, sun, 0.0F.xxx, 0.0F, 0.09F, 0.25F);
}

// What crosses a petal has met its colour more than once and little else: purer and brighter than what comes back. Green lets the yellow through.
float3 ThinLight(float3 c, float thin) {
    const float most = max(max(c.r, c.g), max(c.b, 1.0e-3F)), green = saturate((c.g - max(c.r, c.b)) / most * 2.0F);
    return saturate(pow(max(c, 1.0e-4F.xxx), 1.0F / (1.0F + 0.85F * thin)) * lerp(1.0F.xxx, float3(1.22F, 1.18F, 0.45F), green * min(thin, 1.0F)));
}

// What a drop in a cave gathers from the walls round it: those that face a light throw half of it back, and part of them lies in shadow.
float3 RoomLight(float3 way, float3 toLight, float3 light) {
    const float stone = smoothstep(-0.25F, 0.55F, sin(way.x * 6.1F + 1.3F) * sin(way.z * 5.3F + 0.4F) + 0.45F * sin(way.y * 7.0F + way.x * 4.0F)); // hollows and lit faces
    return light * float3(1.06F, 0.97F, 0.82F) * (0.5F / kPi * lerp(0.12F, 0.60F, smoothstep(-0.6F, 0.9F, -dot(way, toLight))) * lerp(0.32F, 1.0F, stone));
}

// A hanging or falling drop shows the scene behind it upside down.
float4 ShadeDrop(FoliageVertex i) {
    const float2 d = float2(i.uvSky.x / DropWidth(i.uvSky.y, i.season.x), i.uvSky.y);
    const bool cave = i.ice.y > 0.5F; const float around = cave ? i.uvSky.z : 1.0F; // drops in a cave see little of the sky
    const float3 V = normalize(gCameraWorldPosition.xyz - i.worldPosition);
    const float3 N = normalize(i.rotation.xyz * d.x + i.leaf.xyz * d.y + V * sqrt(saturate(1.0F - dot(d, d))));
    const float3 L = normalize(gSunDirectionIntensity.xyz);
    float seen = LiveSunVisibility(i.worldPosition, L); if (cave) { const float whole = saturate(gSunColorShadowStrength.w); seen = saturate((seen - 1.0F + whole) / max(whole, 0.01F)) * saturate(8.0F * around - 0.4F); }
    if (gBand.x > 1.5F) return float4(HeatLight(N, V, 0.5F.xxx, 0.0F, 0.0F, -1.5F, 0.96F, 0.0F, around), 1.0F);
    const float3 sun = gSunColorShadowStrength.rgb * gSunDirectionIntensity.w * seen;
    float reflected;
    const float3 shine = WaterShine(N, V, L, sun, around, reflected);
    const float3 way = normalize(-V - 1.1F * N), mirrored = reflect(-V, N);
    const float3 through = gSpecularPrefilter.SampleLevel(gSpecularSampler, RotateEnvironmentDirectionY(way, gEnvironmentParameters.x), 1.0F).rgb;
    const float focus = pow(saturate(dot(normalize(-V - 0.8F * N), L)), 24.0F);
    float3 light = shine + (1.0F - reflected) * (0.75F * through * around * max(0.0F, gEnvironmentParameters.y) + sun * focus * 0.6F);
    if (cave) { const float3 whole = gSunColorShadowStrength.rgb * (gSunDirectionIntensity.w * saturate(1.6F * around)); light += (1.0F - reflected) * RoomLight(way, L, whole) + reflected * RoomLight(mirrored, L, whole); }
    [loop] for (uint k = 0u; k < 4u; ++k) if (gLamp[k * 4u].w > 0.0F) { // a lamp glints on the near side and gathers on the far one
        float3 toLamp; const float3 lamp = LampHere(k, i.worldPosition, normalize(gLamp[k * 4u].xyz - i.worldPosition), toLamp);
        light += ShadeDirectLight(N, V, toLamp, lamp, 0.0F.xxx, 0.0F, 0.09F, 0.25F) + lamp * (0.6F * pow(saturate(dot(normalize(-V - 0.8F * N), toLamp)), 24.0F));
        if (cave) light += (1.0F - reflected) * RoomLight(way, toLamp, lamp) + reflected * RoomLight(mirrored, toLamp, lamp);
    }
    if (cave) light *= lerp(1.0F, 0.40F, smoothstep(0.50F, 0.97F, dot(d, d)) * (1.0F - reflected)); // light that enters near the rim is thrown aside
    return float4(light * exp2(clamp(gEnvironmentParameters.z, -32.0F, 32.0F)), 1.0F);
}

// Ice and snow. Its colour is that of the day after it has crossed the metres above; what is frozen into it hangs behind the
// skin and shifts as the eye moves; the wet skin mirrors the way out, and its own glow everywhere else.
float3 ShadeIce(FoliageVertex i, FoliageUv t, float3 N, float3 smoothN, float3 V, float3 L, float3 gradU, float3 gradV, bool maps, float gathered, float close, float rough, out float3 body, out float roughness) {
    const float clear = i.ice.x, bend = gEnvironmentParameters.x;
    float white = 0.0F, dark = 0.0F, tone = 0.5F;
    if (maps) {
        const float3 way = refract(-V, smoothN, 1.0F / 1.31F); const float down = max(-dot(way, smoothN), 0.45F);
        [unroll] for (int k = 0; k < 3; ++k) {
            const float deep = (k == 0 ? 0.0F : k == 1 ? 0.07F : 0.24F) * clear, share = k == 0 ? 0.40F : k == 1 ? 0.85F : 0.70F;
            const float3 side = (way + smoothN * down) * (deep / down); const float zoom = k == 2 ? 0.61F : 1.0F;
            const float3 m = gLeafColor.SampleGrad(gLeafColorSampler, (t.uv + float2(dot(gradU, side), dot(gradV, side))) * zoom + 0.37F * k, t.dx * zoom, t.dy * zoom).rgb;
            white = max(white, m.r * share); dark = max(dark, m.g * share); tone = lerp(tone, m.b, 0.45F);
        }
    }
    const float3 up = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, float3(0.0F, 1.0F, 0.0F), 0.0F).rgb / kPi;
    const float strength = gEnvironmentParameters.y < -3.5F ? gPointLightCount.y : max(0.0F, gEnvironmentParameters.y);
    const float3 sun = gSunColorShadowStrength.rgb * gSunDirectionIntensity.w;
    const float3 day = up * strength + sun * (0.28F * saturate(L.y + 0.1F) / kPi);
    // Rims are thinner than the middle of a bowl, and a slanting eye looks along the bright skin
    const float slant = 1.0F - saturate(dot(N, V)), tilt = 1.0F + 0.9F * (dot(N, smoothN) - 0.96F) * clear;
    float3 glow = i.color.rgb * lerp(1.0F, 0.55F + 0.90F * tone, 0.75F) * tilt;
    const float3 out_ = normalize(float3(i.ice.zw, -sqrt(saturate(1.0F - dot(i.ice.zw, i.ice.zw))))), out3 = RotateByQuaternion(i.rotation, out_);
    // Every bowl is a lens: behind it lies ice that is bright towards the day and dark away from it, and the skin decides which of them the eye meets
    const float3 bentN = normalize(smoothN + 1.7F * (N - smoothN)), into = refract(-V, bentN, 1.0F / 1.45F), day3 = normalize(float3(0.0F, 0.85F, 0.0F) + out3 * (0.35F + 0.9F * i.ice.y));
    const float lens = saturate(0.5F + 0.5F * dot(into, day3)); glow *= lerp(1.0F, 0.07F + 3.3F * lens * lens * lens * lens, 0.92F * smoothstep(0.25F, 0.85F, clear));
    glow = lerp(glow, sqrt(max(glow, 0.0F.xxx)) * (0.10F + 0.9F * glow), 0.55F * white) * (1.0F - 0.80F * dark);
    glow *= 1.0F + 0.45F * slant * slant;
    const float open = saturate(gathered * lerp(1.0F, close, 0.6F));
    body = lerp(float3(0.82F, 0.85F, 0.88F), 0.035F.xxx + white * float3(0.26F, 0.31F, 0.34F), smoothstep(0.05F, 0.60F, clear)) * (1.0F - 0.75F * dark);
    roughness = lerp(0.75F, maps ? rough : 0.16F, saturate(clear * 1.4F));
    float3 there = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(normalize(N * 0.45F + float3(0.0F, 0.9F, 0.0F)), bend), 0.0F).rgb / kPi; there = dot(there, float3(0.30F, 0.55F, 0.15F)) * float3(0.82F, 1.0F, 1.10F);
    // What the walls hand on has gone through ice: it is as blue as they are
    const float most = max(max(i.color.r, i.color.g), max(i.color.b, 1.0e-4F)); const float3 pure = i.color.rgb / most, tint = lerp(pow(pure, 1.3F), 1.0F.xxx, saturate(0.28F + 1.3F * i.ice.y));
    float3 light = glow * day + body * there * tint * strength * open;
    // The mirror: bright only where it finds the way out
    const float3 R = reflect(-V, N);
    const float wide = i.ice.y * i.ice.y, cone = 1.0F - 1.5F * wide, blur = 0.05F + 0.40F * roughness;
    const float finds = saturate(wide * 70.0F) * smoothstep(cone - blur, cone + 0.4F * blur, dot(R, out3));
    float3 sky = gSpecularPrefilter.SampleLevel(gSpecularSampler, RotateEnvironmentDirectionY(R, bend), roughness * gEnvironmentParameters.w).rgb * strength;
    sky = lerp(sky, dot(sky, float3(0.30F, 0.55F, 0.15F)) * float3(0.80F, 1.0F, 1.12F), 0.75F) * 0.55F; // what lies outside is snow and sky, seen through wet ice
    // Whoever took the picture stands in some light too: a broad, dim gleam from behind
    const float back = smoothstep(0.35F - blur, 0.95F + 0.2F * blur, dot(R, normalize(float3(-out3.x, 0.35F, -out3.z)))) * 0.45F;
    const float mirror = (0.035F + 0.965F * pow(saturate(1.0F - dot(N, V)), 5.0F)) * lerp(0.15F, 1.0F, clear) * (1.0F - 0.6F * roughness);
    light = lerp(light, lerp(glow * day * 0.8F, sky, max(finds, 0.7F * back)), mirror) + sky * finds * finds * 0.085F * clear * (1.0F - 0.6F * dark);
    if (gSunDirectionIntensity.w > 0.0F) {
        const float whole = saturate(gSunColorShadowStrength.w), seen = saturate((LiveSunVisibility(i.worldPosition, dot(N, L) < 0.0F ? -N : N) - 1.0F + whole) / max(whole, 0.01F)) * i.color.a;
        light += ShadeDirectLight(N, V, L, sun * seen, body, 0.0F, max(roughness, 0.08F), 0.5F);
        const float wrap = saturate((dot(smoothN, L) + 0.6F) / 1.6F); light += sun * seen * wrap * wrap * lerp(i.color.rgb / most, float3(0.8F, 1.0F, 1.0F), 0.25F) * (0.24F * (1.0F - 0.6F * dark) / kPi);
    }
    return light;
}

float4 main(FoliageVertex i) : SV_Target0 {
    BeginShade(i.position.xy);
    // For a denoiser: the surface's colour and roughness, or its direction and how much of a metal it is
    // (-3 for the pass that traces light: this is a plant, which it does not trace; -4 and below: the usual picture)
    const float guide = gEnvironmentParameters.y < -3.5F ? 0.0F : -gEnvironmentParameters.y;
    if (guide > 2.5F) return float4(0.0F, 0.0F, -1.0F, 0.0F);
    if (gPlantPicture.w < -0.5F) { const float2 d = float2(i.uvSky.x / DropWidth(i.uvSky.y, i.season.x), i.uvSky.y); clip(1.0F - dot(d, d)); if (guide > 0.5F) return guide > 1.5F ? float4(normalize(i.normal), 0.0F) : float4(1.0F.xxx, 0.05F); return ShadeDrop(i); }
    const float thinTip = i.ice.x <= 0.0F ? saturate(2.0F * i.ice.y - 1.0F) : 0.0F; if (i.ice.x <= 0.0F) i.ice.y = min(1.0F, 2.0F * i.ice.y); // see wet_by_drips
    const float noise = FoliageNoise(i.position.xy);
    const FoliageUv t = FoliagePictureUv(i, noise);
    const bool leaf = gLeafMaterial.x > 0.5F, maps = gLeafMaterial.z > 0.5F, picture = gPlantPicture.w > 0.5F;
    float3 base = i.color.rgb;
    float roughness = gLeafMaterial.y, occlusion = 1.0F, sky = i.uvSky.z, through = leaf ? i.color.a : 0.0F, crossing = 0.0F;
    float3 scatter = base;
    const bool ages = LeafAges(i);
    float metal = !leaf && !picture && gLeafSurface.w < 0.0F ? 1.0F : 0.0F, edge = 1.0F, vein = 0.0F, net = 0.0F, height = 0.5F;
    float3 N = normalize(i.normal), gradU = 0.0F.xxx, gradV = 0.0F.xxx;
    const float3 smoothN = N;
    const bool skin = !leaf && !picture && gLeafSurface.y > 1.5F;
    if (skin && gLeafMaterial.w > 0.5F) { through = 1.0F; crossing = gLeafSurface.z; } // cut fruit: the light goes through it
    const float relief = leaf || picture || !maps || skin ? 0.0F : gLeafSurface.z, soak = leaf || picture ? 0.0F : (gLeafSurface.y - (skin ? 2.0F : 0.0F)) * (i.ice.x <= 0.0F ? 1.0F + 0.8F * i.ice.y : 1.0F); // water in the pores lets light through
    const float3 V = normalize(gCameraWorldPosition.xyz - i.worldPosition);
    if (maps) {
        base *= gLeafColor.SampleGrad(gLeafColorSampler, t.uv, t.dx, t.dy).rgb;
        const float4 n = gLeafNormal.SampleGrad(gLeafNormalSampler, t.uv, t.dx, t.dy);
        float4 mask = float4(0.75F, 1.0F, 1.0F, 0.5F);
        if (picture) {
            N = normalize(RotateByQuaternion(i.rotation, n.xyz * 2.0F - 1.0F));
            sky = n.w;
            roughness = 0.75F;
        } else {
            const float2 xy = n.xy * 2.0F - 1.0F;
            const float3 bump = float3(xy, sqrt(saturate(1.0F - dot(xy, xy))));
            const float3 px = ddx(i.worldPosition), py = ddy(i.worldPosition);
            const float3 a = cross(py, N), b = cross(N, px);
            const float3 T = a * t.dx.x + b * t.dy.x, B = a * t.dx.y + b * t.dy.y;
            const float size = max(dot(T, T), dot(B, B));
            const float area = dot(px, a); if (abs(area) > 1.0e-16F) { gradU = T / area; gradV = B / area; }
            // v grows downwards in the maps, the green of the normal map upwards
            float2 tilt = bump.xy;
            if (ages && i.season.w > 0.0F) {
                // What the vertices are too coarse for: the slope of the crinkled leaf
                const float e = 0.004F; const float2 q = LeafPlace(i);
                const float here = LeafLift(q, i.season.yz, i.season.w);
                const float2 slope = float2(LeafLift(q + float2(e, 0.0F), i.season.yz, i.season.w) - here, LeafLift(q + float2(0.0F, e), i.season.yz, i.season.w) - here) / e;
                tilt -= clamp(slope, -1.6F, 1.6F) * (gPlantLeaf.z > 0.5F ? 1.0F : 0.5F);
            }
            if (size > 0.0F) N = normalize((T * tilt.x - B * tilt.y) / sqrt(size) + N * max(bump.z, 0.2F));
            mask = gLeafMask.SampleGrad(gLeafMaskSampler, t.uv, t.dx, t.dy);
            roughness = mask.r; occlusion = mask.g; height = mask.a; if (!leaf && gLeafSurface.w < 0.0F) metal = mask.b;
        }
        if (gLeafMaterial.w > 0.5F) {
            const float4 s = gLeafScatter.SampleGrad(gLeafScatterSampler, t.uv, t.dx, t.dy);
            scatter = i.color.rgb * s.rgb;
            through *= s.a;
        } else { scatter = base; if (gLeafMaterial.w < -0.01F && !ages) through *= 1.0F - mask.b; }
        edge = mask.b; vein = LeafVein(mask.a, through); net = saturate((0.5F - mask.a) * 6.0F);
    }
    if (gLeafMaterial.w < -0.01F) scatter = ThinLight(scatter, -gLeafMaterial.w);
    float dry = 0.0F;
    if (ages || picture) {
        LeafLook look; float leafy = 1.0F;
        if (picture) {
            // Far away: a patch of the crown stands for a leaf
            const float2 id = floor(i.uvSky.xy * float2(26.0F, 34.0F)); leafy = saturate(through * 3.0F);
            const float3 own = LeafOwn(LeafHash(id, 5.0F), i.season.y, sky);
            look = AgeLeaf(base, scatter, i.uvSky.xy * 26.0F, 1.0F, 0.0F, 0.0F, own.yz, own.x, gPlantColors, gPlantLeaf.y, 1.0F);
        } else {
            const float2 q = maps ? LeafPlace(i) : i.leaf.xz * 9.0F + i.leaf.y * float2(5.0F, 3.0F);
            const float wear = gPlantSeason.z * smoothstep(0.42F, 1.0F, i.season.x);
            look = AgeLeaf(base, scatter, q, edge, vein, net, i.season.yz, i.season.x, gPlantColors, gPlantLeaf.y, maps ? LeafWorn(q, edge, vein, i.season.yz, wear) : 1.0F);
        }
        base = lerp(base, look.color, leafy); scatter = lerp(scatter, look.light, leafy);
        through *= lerp(1.0F, look.through, leafy); dry = max(look.dry, 0.35F * look.turned) * leafy;
        roughness = lerp(roughness, 0.78F, look.dry * leafy);
    }
    // Light that crosses a green leaf is yellower than what it reflects
    if (leaf && gLeafMaterial.w < 0.5F && gLeafMaterial.w > -0.01F && gLeafSurface.z > 0.5F && dry <= 0.0F) scatter = saturate(scatter * float3(1.35F, 1.45F, 0.55F));
    through = saturate(through * (skin ? 1.0F : gLeafSurface.y)) * gFoliageLight.x;
    if (gBand.x > 0.5F && gBand.x < 1.5F) { // leaves let through about as much infrared as they throw back, wherever they are thin
        const float living = leaf || picture ? 1.0F - 0.6F * saturate(dry) : 0.0F, infrared = InfraredOf(base, living, gPlantHeat.z);
        base = InfraredChannels(infrared, base); scatter = InfraredChannels(infrared, scatter); if (leaf) through = saturate(through * 1.5F);
    }
    // The upper side carries the wax; the lower one is paler and dull
    float wax = leaf ? gLeafSurface.x * (1.0F - 0.9F * dry) : 0.0F;
    if (leaf && dot(N, V) < 0.0F) {
        N = -N;
        if (!picture) { base = lerp(base, dot(base, float3(0.3F, 0.6F, 0.1F)).xxx, 0.18F) * 1.18F; wax *= 0.35F; }
    }
    // Wax closes the pores of the skin: a smooth sheen that follows the large bulges of the leaf
    roughness = clamp(lerp(roughness, 0.30F, 0.85F * wax * wax + 0.1F * wax), leaf ? 0.25F : 0.05F, 1.0F);
    // Bumps smaller than a pixel spread the highlight instead of sparkling
    const float3 nx = ddx(N), ny = ddy(N);
    roughness = min(1.0F, sqrt(roughness * roughness + min(0.30F * (dot(nx, nx) + dot(ny, ny)), 0.20F)));
    // The wax of a fruit throws back three to four hundredths of the light, whatever its polish
    const float specular = skin ? lerp(0.34F, 0.44F, saturate(gLeafSurface.x)) : (0.45F + (leaf ? 0.25F * wax : 0.40F * saturate(gLeafSurface.x))) * (leaf ? 1.0F - 0.55F * saturate(gLeafSurface.w) : 1.0F); // hairs break the shine

    const float3 L = normalize(gSunDirectionIntensity.xyz);
    float water = 0.0F;
    float3 waterNormal = N;
    if (gFoliageLight.y > 0.0F || gFoliageLight.z > 0.0F) {
        const float wetness = saturate(gFoliageLight.y);
        if ((leaf || skin) && !picture) { // beads on waxy leaves and on fruit
            // The plane of the plant's own space that the leaf lies in best
            const float4 back = float4(-i.rotation.xyz, i.rotation.w);
            const float3 n = RotateByQuaternion(back, N), a = abs(n);
            const float3 u = a.y >= a.x && a.y >= a.z ? float3(1.0F, 0.0F, 0.0F) : (a.x >= a.z ? float3(0.0F, 0.0F, 1.0F) : float3(1.0F, 0.0F, 0.0F));
            const float3 v = a.y >= a.x && a.y >= a.z ? float3(0.0F, 0.0F, 1.0F) : float3(0.0F, 1.0F, 0.0F);
            const float2 p = float2(dot(i.leaf.xyz, u), dot(i.leaf.xyz, v)) + i.leaf.w;
            const float2 pixel = abs(ddx(p)) + abs(ddy(p));
            const float3 fall = RotateByQuaternion(back, float3(0.0F, -1.0F, 0.0F)), slope = fall - n * dot(fall, n);
            // Eight ways to run, so that a bulging leaf does not bend the lanes
            float2 down = float2(dot(slope, u), dot(slope, v));
            const float steep = length(down), turn = round(atan2(down.y, down.x) * 1.2732395F) / 1.2732395F;
            down = float2(cos(turn), sin(turn)) * steep;
            const float3 sunWay = RotateByQuaternion(back, L);
            const LeafWater w = FindLeafWater(p, max(pixel.x, pixel.y), down, float2(dot(sunWay, u), dot(sunWay, v)), skin ? 0.55F + 0.35F * saturate(gLeafSurface.x) : wax, wetness, gFoliageLight.z, gFoliageView.y);
            water = max(w.cover, w.film);
            const float3 tilt = RotateByQuaternion(i.rotation, u * w.slope.x + v * w.slope.y);
            waterNormal = normalize(N + tilt * w.cover);
            base *= lerp(1.0F, 0.70F, w.film) * lerp(1.0F, w.lens, w.cover);
            scatter *= lerp(1.0F, w.lens, w.cover);
        } else {
            // Bark, and leaves that are too far away for drops
            const float film = wetness * (leaf ? 1.0F - 0.7F * wax : 0.9F);
            base *= lerp(1.0F, leaf ? 0.78F : 0.55F, film);
            roughness = lerp(roughness, 0.32F, 0.8F * film);
        }
    }

    if (!leaf && !picture && i.ice.x <= 0.0F && i.ice.y > 0.004F) { // under dripping water: darker, and a film that fills the finest pores
        const float film = i.ice.y; base *= lerp(1.0F, 0.62F, film); roughness = lerp(roughness, 0.16F, film);
        waterNormal = normalize(lerp(N, smoothN, 0.55F)); water = max(water, 0.92F * smoothstep(0.15F, 0.75F, film));
    }

    uint aoWidth, aoHeight;
    gAmbientOcclusion.GetDimensions(aoWidth, aoHeight);
    float near = gAmbientOcclusion.SampleLevel(gAmbientOcclusionSampler,
        i.position.xy / float2(max(aoWidth, 1u), max(aoHeight, 1u)), 0.0F).r;
    if (skin) { // smooth and pale: grain shows at once, and light creeps in under a round fruit from all sides
        const float2 texel = 1.0F / float2(max(aoWidth, 1u), max(aoHeight, 1u)), here = i.position.xy * texel; float sum = near;
        [unroll] for (int k = 0; k < 12; ++k) { const float turn = 2.3999632F * (float)k, far = 1.6F * sqrt((float)k + 0.6F); sum += gAmbientOcclusion.SampleLevel(gAmbientOcclusionSampler, here + float2(cos(turn), sin(turn)) * far * texel, 0.0F).r; }
        near = 0.16F + 0.84F * sum / 13.0F;
    }
    float open = saturate(sky * occlusion * lerp(1.0F, near, leaf ? 0.5F : 1.0F));
    if (gRainFall.w > 0.0F) open = pow(open, 1.0F - 0.5F * gRainFall.w); // under a closed sky light comes from all sides and finds its way in
    // Inside a crown the light has already been coloured by other leaves
    // Between pale fruits it goes to and fro many times, so that hollows are coloured, not grey
    const float3 bounced = skin ? 1.0F / (1.0F - 0.9F * saturate(base) * (1.0F - open)) : lerp(1.0F.xxx, float3(0.9F, 1.08F, 0.62F), leaf ? 0.6F * (1.0F - open) : 0.0F);
    if (gBand.x > 1.5F && guide < 0.5F) {
        const float sunny = gSunDirectionIntensity.w > 0.0F ? saturate((dot(N, L) + (leaf ? 0.4F : 0.0F)) / (leaf ? 1.4F : 1.0F)) * LiveSunVisibility(i.worldPosition, dot(N, L) < 0.0F ? -N : N) : 0.0F; const bool frozen = i.ice.x > 0.02F && !leaf && !picture;
        const float more = frozen ? min(0.0F, -1.5F - gBandMore.y) : gPlantHeat.x;
        return float4(HeatLight(N, V, frozen ? 0.8F.xxx : base, metal, leaf || picture ? 1.0F : 0.0F, more - 1.5F * water, max(gPlantHeat.y, water * 0.96F), frozen ? 0.0F : sunny, open), 1.0F);
    }
    if (i.ice.x > 0.02F && !leaf && !picture) {
        float3 body; float shine; const float3 ice = ShadeIce(i, t, N, smoothN, V, L, gradU, gradV, maps, sky * occlusion, near, roughness, body, shine);
        if (guide > 0.5F) return guide > 1.5F ? float4(N, 0.0F) : float4(saturate(body + 0.5F * i.color.rgb), shine);
        return float4(ice * exp2(clamp(gEnvironmentParameters.z, -32.0F, 32.0F)), 1.0F);
    }
    if (guide > 0.5F) return guide > 1.5F ? float4(N, metal) : float4(saturate(base), roughness);
    float3 light = EvaluateLiveImageBasedLighting(N, V, base * bounced, metal, roughness, specular, open, 0.0F.xxxx, i.worldPosition);
    if (gLeafMaterial.x < -0.5F) { // in a cave the light comes from its openings and its walls, not from below for a roof
        float3 there = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(normalize(N * 0.45F + float3(0.0F, 0.9F, 0.0F)), gEnvironmentParameters.x), 0.0F).rgb;
        if (!maps && i.ice.x < 0.005F) there = max(there, gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(normalize(N * 0.45F - float3(0.0F, 0.9F, 0.0F)), gEnvironmentParameters.x), 0.0F).rgb); // off the sunny ground
        const float3 more = there - gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(N, gEnvironmentParameters.x), 0.0F).rgb;
        light = max(light + (maps ? max(more, 0.0F.xxx) : more) * base * (open / kPi), 0.0F.xxx); // cubes have flat sides: none of them may look straight at the bright part of the sky
    }
    if (through > 0.0F) {
        const float3 behind = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(-N, gEnvironmentParameters.x), 0.0F).rgb;
        light += behind * scatter * bounced * through * open / kPi;
    }
    if (metal > 0.0F) { // where metal faces metal, light goes round in the hollows and takes on the colour each time
        const float3 around = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(smoothN, gEnvironmentParameters.x), 0.0F).rgb;
        light += metal * (1.0F - open) * (0.25F + 0.75F * open) * base * base * around / kPi;
    }
    if (i.ice.x > 0.005F) { // stones between walls of ice: the light on them has come over snow and through ice, not out of a blue sky
        const float3 above = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, float3(0.0F, 1.0F, 0.0F), 0.0F).rgb; light *= pow(dot(above, float3(0.30F, 0.55F, 0.15F)) / max(above, 1.0e-4F.xxx), 0.55F) * float3(0.92F, 1.0F, 1.04F);
    }
    light *= gEnvironmentParameters.y < -3.5F ? gPointLightCount.y : max(0.0F, gEnvironmentParameters.y);
    float3 sun = 0.0F.xxx;

    if (gSunDirectionIntensity.w > 0.0F) {
        const float facing = dot(N, L);
        const float3 towards = facing < 0.0F && !skin ? -N : N; // skin lights up a little past its own edge
        float seen = LiveSunVisibility(i.worldPosition + (skin ? 0.002F * smoothN : 0.0F.xxx), towards);
        // Shadows of the engine let a share of the sun through; in a cave that share would outshine all other light
        if (gLeafMaterial.x < -0.5F) { const float whole = saturate(gSunColorShadowStrength.w); seen = saturate((seen - 1.0F + whole) / max(whole, 0.01F)) * i.color.a; }
        sun = gSunColorShadowStrength.rgb * gSunDirectionIntensity.w * seen;
        const float direct = relief > 0.0F ? ReliefShadow(t, height, gradU, gradV, smoothN, L, relief, noise) : lerp(1.0F, occlusion, 0.5F);
        if (skin) { // no light is added: what leaves beside the place where it came in is missing there
            const float3 reach = soak * float3(0.42F, 0.24F, 0.15F) * (0.30F + 0.90F * sqrt(saturate(base))), even = saturate(soak * float3(0.95F, 0.65F, 0.45F));
            const float3 slope = float3(dot(normalize(lerp(N, smoothN, even.r)), L), dot(normalize(lerp(N, smoothN, even.g)), L), dot(normalize(lerp(N, smoothN, even.b)), L));
            light += 0.96F * base * sun * saturate((slope + reach) / ((1.0F + reach) * (1.0F + reach))) * lerp(direct, 1.0F, 0.4F * soak) / kPi;
            if (facing > 0.0F) light += (0.68F * ShadeDirectLight(N, V, L, sun, 0.0F.xxx, 0.0F, roughness, specular) + 0.32F * ShadeDirectLight(N, V, L, sun, 0.0F.xxx, 0.0F, min(1.0F, 0.22F + 1.25F * roughness), specular)) * direct;
        } else if (facing > 0.0F) light += ShadeDirectLight(N, V, L, sun, base, metal, roughness, specular) * direct;
        if (soak > 0.0F && !skin) { // the light spreads under the surface, so that its edge is soft and warm
            const float3 inside = pow(max(base, 1.0e-3F.xxx), 0.80F.xxx) * float3(1.0F, 0.93F, 0.86F); const float wrap = saturate((dot(smoothN, L) + 0.55F) / 1.55F);
            light += soak * inside * sun * (0.65F * max(wrap * wrap - saturate(facing) * direct, 0.0F) + 0.30F * pow(1.0F - saturate(dot(N, V)), 2.0F) * wrap) / kPi;
        }
        if (thinTip > 0.0F && soak > 0.0F) { // the end of a stalactite glows when the light stands behind it
            const float whole = saturate(gSunColorShadowStrength.w), past = saturate((LiveSunVisibility(i.worldPosition + 0.03F * L, L) - 1.0F + whole) / max(whole, 0.01F));
            light += pow(max(base, 1.0e-3F.xxx), 1.2F.xxx) * float3(1.0F, 0.78F, 0.52F) * gSunColorShadowStrength.rgb * (gSunDirectionIntensity.w * past * pow(thinTip, 6.0F) * min(0.7F * soak, 0.7F) * (0.25F + 0.9F * pow(saturate(dot(-V, L)), 3.0F)) * saturate(0.6F - 0.6F * dot(smoothN, L)) / kPi);
        }
        if (through > 0.0F) {
            // Brightest when looking towards the sun through the leaf
            const float glow = 0.75F + 1.1F * pow(saturate(dot(-V, L)), 5.0F);
            // At a slant the light crosses more of the leaf and comes out deeper in colour
            const float3 deep = pow(max(scatter, 1.0e-4F.xxx), clamp(1.0F / max(-facing, 0.45F), 1.0F, 1.6F));
            const float3 past = crossing > 0.0F ? gSunColorShadowStrength.rgb * (gSunDirectionIntensity.w * LiveSunVisibility(i.worldPosition + L * (crossing / max(-facing, 0.35F) + 0.002F), L)) : sun; // it comes in on the other side
            light += deep * past * through * glow * saturate((-facing + 0.25F) / 1.25F) / kPi;
        }
    }
    // Tiny hairs catch the light at the rim
    if (gLeafSurface.w > 0.0F) {
        const float rim = pow(1.0F - saturate(dot(N, V)), 3.0F) * gLeafSurface.w * (1.0F - water);
        light += rim * (0.30F * sun * saturate(0.5F + 0.5F * dot(N, L)) + 0.35F * light) ;
    }
    if (water > 0.0F) {
        float reflected;
        float3 shine = WaterShine(waterNormal, V, L, sun, open, reflected);
        if (!leaf && !picture && i.ice.y > 0.004F) shine += reflected * RoomLight(reflect(-V, waterNormal), L, gSunColorShadowStrength.rgb * (gSunDirectionIntensity.w * saturate(1.6F * open))); // a wet film mirrors the lit walls
        light = lerp(light, light * (1.0F - reflected) + shine, water);
    }
    if (gBand.z > 0.0F && gBand.x > 0.5F) light += base * (InfraredLamp(i.worldPosition, N, leaf ? 0.4F : 0.1F) * (0.4F + 0.6F * open) / kPi);
    [loop] for (uint k = 0u; k < 4u; ++k) if (gLamp[k * 4u].w > 0.0F) {
        float3 toLamp; const float3 shine = LampHere(k, i.worldPosition, dot(smoothN, normalize(gLamp[k * 4u].xyz - i.worldPosition)) < 0.0F ? -smoothN : smoothN, toLamp);
        light += ShadeDirectLight(N, V, toLamp, shine, base * bounced, metal, roughness, specular) * (0.55F + 0.45F * occlusion);
        const float behind = -dot(N, toLamp); if (through > 0.0F && behind > -0.25F) light += scatter * shine * (through * saturate((behind + 0.25F) / 1.25F) / kPi);
    }
    light += PlantBlackLight(i.worldPosition, N, base, open, leaf, through, V);
    if (metal < 0.99F) light += base * ((1.0F - metal) / kPi) * LightThroughCrystals(i.worldPosition, N);
    if (crossing > 0.0F) light += scatter * (1.3F * through / kPi) * LightThroughCrystals(i.worldPosition, -N); // a slice in a crystal bowl
    return float4(light * exp2(clamp(gEnvironmentParameters.z, -32.0F, 32.0F)), 1.0F);
}
