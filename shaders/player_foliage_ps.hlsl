// Lit plants. Sun shadows and the light of the sky are those of every other surface (live_ibl_material_ps.hlsl);
// leaves also let light through, in the colour of the light that crossed them.
#define main LiveMaterialMain
#include "live_ibl_material_ps.hlsl"
#undef main
#define DVE_FOLIAGE_PIXEL
#include "common/foliage.hlsli"
#include "common/leaf_surface.hlsli"

// The mirror image and the glint of clean water (reflects 2 %).
float3 WaterShine(float3 N, float3 V, float3 L, float3 sun, float sky, out float reflected) {
    reflected = 0.02F + 0.98F * pow(1.0F - saturate(dot(N, V)), 5.0F);
    const float3 way = RotateEnvironmentDirectionY(reflect(-V, N), gEnvironmentParameters.x);
    float3 light = gSpecularPrefilter.SampleLevel(gSpecularSampler, way, 0.06F * gEnvironmentParameters.w).rgb * reflected * sky * max(0.0F, gEnvironmentParameters.y);
    return light + ShadeDirectLight(N, V, L, sun, 0.0F.xxx, 0.0F, 0.09F, 0.25F);
}

// A hanging or falling drop shows the scene behind it upside down.
float4 ShadeDrop(FoliageVertex i) {
    const float2 d = i.uvSky.xy;
    const float3 V = normalize(gCameraWorldPosition.xyz - i.worldPosition);
    const float3 N = normalize(i.rotation.xyz * d.x + i.leaf.xyz * d.y + V * sqrt(saturate(1.0F - dot(d, d))));
    const float3 L = normalize(gSunDirectionIntensity.xyz);
    const float3 sun = gSunColorShadowStrength.rgb * gSunDirectionIntensity.w * LiveSunVisibility(i.worldPosition, L);
    float reflected;
    const float3 shine = WaterShine(N, V, L, sun, 1.0F, reflected);
    const float3 through = gSpecularPrefilter.SampleLevel(gSpecularSampler, RotateEnvironmentDirectionY(normalize(-V - 1.1F * N), gEnvironmentParameters.x), 1.0F).rgb;
    const float focus = pow(saturate(dot(normalize(-V - 0.8F * N), L)), 24.0F);
    const float3 light = shine + (1.0F - reflected) * (0.75F * through * max(0.0F, gEnvironmentParameters.y) + sun * focus * 0.6F);
    return float4(light * exp2(clamp(gEnvironmentParameters.z, -32.0F, 32.0F)), 1.0F);
}

float4 main(FoliageVertex i) : SV_Target0 {
    // For a denoiser: the surface's colour and roughness, or its direction and how much of a metal it is
    // (-3 for the pass that traces light: this is a plant, which it does not trace; -4 and below: the usual picture)
    const float guide = gEnvironmentParameters.y < -3.5F ? 0.0F : -gEnvironmentParameters.y;
    if (guide > 2.5F) return float4(0.0F, 0.0F, -1.0F, 0.0F);
    if (gPlantPicture.w < -0.5F) { if (guide > 0.5F) return guide > 1.5F ? float4(normalize(i.normal), 0.0F) : float4(1.0F.xxx, 0.05F); return ShadeDrop(i); }
    const float noise = FoliageNoise(i.position.xy);
    const FoliageUv t = FoliagePictureUv(i, noise);
    const bool leaf = gLeafMaterial.x > 0.5F, maps = gLeafMaterial.z > 0.5F, picture = gPlantPicture.w > 0.5F;
    float3 base = i.color.rgb;
    float roughness = gLeafMaterial.y, occlusion = 1.0F, sky = i.uvSky.z, through = leaf ? i.color.a : 0.0F;
    float3 scatter = base;
    const bool ages = LeafAges(i);
    float metal = !leaf && !picture && gLeafSurface.w < 0.0F ? 1.0F : 0.0F, edge = 1.0F, vein = 0.0F, net = 0.0F, height = 0.5F;
    float3 N = normalize(i.normal), gradU = 0.0F.xxx, gradV = 0.0F.xxx;
    const float3 smoothN = N;
    const float relief = leaf || picture || !maps ? 0.0F : gLeafSurface.z, soak = leaf || picture ? 0.0F : gLeafSurface.y;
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
        } else scatter = base;
        edge = mask.b; vein = LeafVein(mask.a, through); net = saturate((0.5F - mask.a) * 6.0F);
    }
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
    if (leaf && gLeafMaterial.w < 0.5F && gLeafSurface.z > 0.5F && dry <= 0.0F) scatter = saturate(scatter * float3(1.35F, 1.45F, 0.55F));
    through = saturate(through * gLeafSurface.y) * gFoliageLight.x;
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
    const float specular = 0.45F + (leaf ? 0.25F * wax : 0.40F * saturate(gLeafSurface.x));

    const float3 L = normalize(gSunDirectionIntensity.xyz);
    float water = 0.0F;
    float3 waterNormal = N;
    if (gFoliageLight.y > 0.0F || gFoliageLight.z > 0.0F) {
        const float wetness = saturate(gFoliageLight.y);
        if (leaf && !picture) {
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
            const LeafWater w = FindLeafWater(p, max(pixel.x, pixel.y), down, float2(dot(sunWay, u), dot(sunWay, v)), wax, wetness, gFoliageLight.z, gFoliageView.y);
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

    uint aoWidth, aoHeight;
    gAmbientOcclusion.GetDimensions(aoWidth, aoHeight);
    const float near = gAmbientOcclusion.SampleLevel(gAmbientOcclusionSampler,
        i.position.xy / float2(max(aoWidth, 1u), max(aoHeight, 1u)), 0.0F).r;
    const float open = saturate(sky * occlusion * lerp(1.0F, near, leaf ? 0.5F : 1.0F));
    // Inside a crown the light has already been coloured by other leaves
    const float3 bounced = lerp(1.0F.xxx, float3(0.9F, 1.08F, 0.62F), leaf ? 0.6F * (1.0F - open) : 0.0F);
    if (guide > 0.5F) return guide > 1.5F ? float4(N, metal) : float4(saturate(base), roughness);
    float3 light = EvaluateLiveImageBasedLighting(N, V, base * bounced, metal, roughness, specular, open, 0.0F.xxxx, i.worldPosition);
    if (gLeafMaterial.x < -0.5F) { // in a cave the light comes from its openings and its walls, not from below for a roof
        const float3 there = gDiffuseIrradiance.SampleLevel(gEnvironmentSampler, RotateEnvironmentDirectionY(normalize(N * 0.45F + float3(0.0F, 0.9F, 0.0F)), gEnvironmentParameters.x), 0.0F).rgb;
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
    light *= gEnvironmentParameters.y < -3.5F ? gPointLightCount.y : max(0.0F, gEnvironmentParameters.y);
    float3 sun = 0.0F.xxx;

    if (gSunDirectionIntensity.w > 0.0F) {
        const float facing = dot(N, L);
        const float3 towards = facing < 0.0F ? -N : N;
        float seen = LiveSunVisibility(i.worldPosition, towards);
        // Shadows of the engine let a share of the sun through; in a cave that share would outshine all other light
        if (gLeafMaterial.x < -0.5F) { const float whole = saturate(gSunColorShadowStrength.w); seen = saturate((seen - 1.0F + whole) / max(whole, 0.01F)) * i.color.a; }
        sun = gSunColorShadowStrength.rgb * gSunDirectionIntensity.w * seen;
        const float direct = relief > 0.0F ? ReliefShadow(t, height, gradU, gradV, smoothN, L, relief, noise) : lerp(1.0F, occlusion, 0.5F);
        if (facing > 0.0F) light += ShadeDirectLight(N, V, L, sun, base, metal, roughness, specular) * direct;
        if (soak > 0.0F) { // the light spreads under the surface, so that its edge is soft and warm
            const float3 inside = pow(max(base, 1.0e-3F.xxx), 0.80F.xxx) * float3(1.0F, 0.93F, 0.86F); const float wrap = saturate((dot(smoothN, L) + 0.55F) / 1.55F);
            light += soak * inside * sun * (0.65F * max(wrap * wrap - saturate(facing) * direct, 0.0F) + 0.30F * pow(1.0F - saturate(dot(N, V)), 2.0F) * wrap) / kPi;
        }
        if (through > 0.0F) {
            // Brightest when looking towards the sun through the leaf
            const float glow = 0.75F + 1.1F * pow(saturate(dot(-V, L)), 5.0F);
            // At a slant the light crosses more of the leaf and comes out deeper in colour
            const float3 deep = pow(max(scatter, 1.0e-4F.xxx), clamp(1.0F / max(-facing, 0.45F), 1.0F, 1.6F));
            light += deep * sun * through * glow * saturate((-facing + 0.25F) / 1.25F) / kPi;
        }
    }
    // Tiny hairs catch the light at the rim
    if (gLeafSurface.w > 0.0F) {
        const float rim = pow(1.0F - saturate(dot(N, V)), 3.0F) * gLeafSurface.w * (1.0F - water);
        light += rim * (0.30F * sun * saturate(0.5F + 0.5F * dot(N, L)) + 0.35F * light) ;
    }
    if (water > 0.0F) {
        float reflected;
        const float3 shine = WaterShine(waterNormal, V, L, sun, open, reflected);
        light = lerp(light, light * (1.0F - reflected) + shine, water);
    }
    return float4(light * exp2(clamp(gEnvironmentParameters.z, -32.0F, 32.0F)), 1.0F);
}
