// The last full-screen steps on the Vulkan player's finished light, one pass each (gViewport.z):
//   1 water   the light under the ocean's surface: colour lost on the way, the water's own glow, lamps and their beams
//   2 blur    what is brighter than the bloom threshold, blurred across
//   3 bloom   that blurred downwards and added to the picture
//   4 surface the ocean's surface and spray, in display colours: rgb x cover, share of the picture that stays
// Same formulas as the CPU player's apply_underwater_volume_hdr, draw_ocean_surface and draw_water_spray
// (src/player/cpu_player_renderer.cpp), apply_cpu_bloom (src/render/scene_lighting.cpp) and the water model they ask
// (src/water_ocean.cpp, water_wake.cpp, water_coast.cpp, underwater_optics.cpp). The surface is shaded at every pixel,
// not once per 2x2 block as there. Packed by src/player/finish_pass.cpp.
#include "common/compiler.hlsli"
#include "common/live_bindings.hlsli"

DVE_LIVE_BIND(0,0) cbuffer PlayerFinishConstants : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gEye;             // xyz, w near plane
    float4 gForward;         // xyz, w far plane
    float4 gViewport;        // xy pixels, z step, w 1: gOther holds a volume to lay over the water
    float4 gCounts;          // waves, wakes, lamps, drops
    float4 gAbsorption;      // rgb per metre, w 1: the water has a body, 0: only a surface
    float4 gScattering;      // rgb per metre, w 1: there is a coast
    float4 gDaylight;        // rgb loss of daylight per metre of depth, w 1: ocean, 2: VR ocean
    float4 gSky;             // rgb light that enters the water
    float4 gBloom;           // x radius in pixels, y spread, z threshold, w strength
    float4 gCoastPlace;      // xy shoreline, z half width, w offshore length
    float4 gCoastWaves;      // x slope, y swell height, z period, w peel
    float4 gCoastTime;       // x phase of this moment
    float4 gWhitewaterFx;    // rgb = live GPU whitewater foam/glint tint, w = boost strength
};
DVE_LIVE_IMAGE(1,0) Texture2D<float4> gPicture : register(t1);
DVE_LIVE_IMAGE(1,0) SamplerState gPictureSampler : register(s1);
DVE_LIVE_IMAGE(2,0) Texture2D<float> gSceneDepth : register(t2);
DVE_LIVE_IMAGE(2,0) SamplerState gDepthSampler : register(s2);
DVE_LIVE_IMAGE(3,0) Texture2D<float4> gOther : register(t3);
DVE_LIVE_IMAGE(3,0) SamplerState gOtherSampler : register(s3);
DVE_LIVE_BIND(4,0) StructuredBuffer<float4> gRows : register(t4);   // waves x2, wakes x3, lamps x3, drops x2

static const float kTau = 6.283185307179586F;

// ---- The ocean ---------------------------------------------------------------------------------------------------
struct Sea { float height; float3 normal; float foam, depth; };
struct WavePoint { float3 p, dx, dy; float foam; };

WavePoint Waves(float2 at) {
    WavePoint o;
    o.p = float3(at, 0.0F); o.dx = float3(1.0F, 0.0F, 0.0F); o.dy = float3(0.0F, 1.0F, 0.0F); o.foam = 0.0F;
    const uint count = (uint)gCounts.x;
    [loop] for (uint i = 0u; i < count; ++i) {
        const float4 a = gRows[i * 2u], b = gRows[i * 2u + 1u];   // direction, amplitude, wave number; phase now, steepness
        float s, c;
        sincos(a.w * dot(a.xy, at) + b.x, s, c);
        const float qa = b.y * a.z;
        o.p += float3(qa * a.xy * c, a.z * s);
        o.dx += float3(-qa * a.w * a.xy * a.x * s, a.z * a.w * a.x * c);
        o.dy += float3(-qa * a.w * a.xy * a.y * s, a.z * a.w * a.y * c);
        o.foam += max(0.0F, -b.y * a.w * a.z * s);
    }
    return o;
}

float Ease(float a, float b, float x) { const float u = saturate((x - a) / (b - a)); return u * u * (3.0F - 2.0F * u); }

DVE_NOINLINE Sea SeaAt(float2 at) {
    Sea sea;
    sea.height = 0.0F; sea.normal = float3(0.0F, 0.0F, 1.0F); sea.foam = 0.0F; sea.depth = 500.0F;
    if (gCounts.x > 0.5F) {
        // The crests lean, so the point of the calm surface that ended up here is searched for
        float2 q = at;
        WavePoint w = Waves(q);
        [loop] for (uint i = 0u; i < 4u; ++i) {
            const float2 off = w.p.xy - at;
            const float det = w.dx.x * w.dy.y - w.dy.x * w.dx.y;
            if (abs(det) < 0.1F) break;
            const float2 step = float2(w.dy.y * off.x - w.dy.x * off.y, w.dx.x * off.y - w.dx.y * off.x) / det;
            q -= clamp(step, -12.0F, 12.0F);
            w = Waves(q);
            if (abs(step.x) + abs(step.y) < 0.0005F) break;
        }
        const float3 n = cross(w.dx, w.dy);
        sea.height = w.p.z;
        if (length(n) > 1.0e-6F) sea.normal = normalize(n);
        if (sea.normal.z < 0.0F) sea.normal = -sea.normal;
        sea.foam = saturate(w.foam * 1.3F);
    }
    // Rings the boats leave
    float3 ring = 0.0F.xxx;   // height, slope
    float froth = 0.0F;
    const uint wakes = (uint)gCounts.y, firstWake = (uint)gCounts.x * 2u;
    [loop] for (uint k = 0u; k < wakes; ++k) {
        const float4 a = gRows[firstWake + k * 3u], b = gRows[firstWake + k * 3u + 1u], c = gRows[firstWake + k * 3u + 2u];
        const float2 d = at - a.xy;
        const float r2 = dot(d, d);
        if (r2 > c.x * c.x) continue;
        const float r = sqrt(r2 + 1.0e-6F), dr = r - c.y;
        if (abs(dr) > 4.0F * b.z) continue;
        const float aft = 0.18F + 0.82F * saturate(0.5F - 0.5F * dot(d, a.zw) / r), inverse2 = 1.0F / (b.z * b.z);
        float s, co;
        sincos(b.y * dr, s, co);
        const float high = b.x * aft * exp(-0.5F * dr * dr * inverse2), h = high * co, slope = high * (-dr * inverse2 * co - b.y * s);
        ring += float3(h, slope * d / r);
        froth += abs(h) * 0.75F + max(0.0F, -slope) * 0.12F;
    }
    ring = float3(clamp(ring.x, -2.5F, 2.5F), clamp(ring.yz, -1.4F, 1.4F));
    sea.height += ring.x;
    float2 slope = -sea.normal.xy / max(sea.normal.z, 0.001F) + ring.yz;
    sea.foam = saturate(sea.foam + saturate(froth));
    // Surf on a beach
    if (gScattering.w > 0.5F) {
        const float side = abs(at.x - gCoastPlace.x), offshore = gCoastPlace.y - at.y;
        if (side < gCoastPlace.z && offshore <= gCoastPlace.w && offshore >= -20.0F) {
            sea.depth = gCoastWaves.x * max(0.0F, offshore);
            if (offshore > 0.0F) {
                const float fade = (1.0F - Ease(gCoastPlace.z * 0.75F, gCoastPlace.z, side)) * Ease(0.0F, gCoastPlace.w * 0.22F, gCoastPlace.w - offshore) * Ease(0.0F, 2.5F, sea.depth);
                const float depth = max(sea.depth, 0.65F), swell = gCoastWaves.y;
                const float amplitude = swell * clamp(pow(4.0F / depth, 0.18F), 0.65F, 2.1F) * fade;
                const float number = kTau / max(4.0F, min(7.0F, sqrt(9.81F * depth)) * gCoastWaves.z);
                const float phase = number * (-offshore - gCoastWaves.w * (at.x - gCoastPlace.x)) + gCoastTime.x;
                const float rise = cos(phase) + 0.44F * cos(2.0F * phase);
                sea.height += amplitude * (sin(phase) + 0.22F * sin(2.0F * phase));
                slope += amplitude * number * rise * float2(-gCoastWaves.w, 1.0F);
                const float critical = max(1.6F, 1.7F * swell);
                const float shallow = 1.0F - Ease(critical * 0.45F, critical * 1.5F, sea.depth), crest = Ease(0.10F, 0.75F, sin(phase));
                sea.foam = saturate(sea.foam + saturate(shallow * crest * fade * 0.90F + shallow * 0.12F * crest));
            }
        }
    }
    sea.normal = normalize(float3(-slope, 1.0F));
    return sea;
}

// ---- Under water -------------------------------------------------------------------------------------------------
float3 Kept(float meters) { return exp(-clamp(gAbsorption.rgb + gScattering.rgb, 0.0F, 100.0F) * clamp(meters, 0.0F, 10000.0F)); }

float3 LampLight(float3 at) {
    float3 sum = 0.0F.xxx;
    const uint first = (uint)gCounts.x * 2u + (uint)gCounts.y * 3u, lamps = (uint)gCounts.z;
    [loop] for (uint i = 0u; i < lamps; ++i) {
        const float4 a = gRows[first + i * 3u], b = gRows[first + i * 3u + 1u], c = gRows[first + i * 3u + 2u];   // place, range; direction, inner; light, outer
        const float3 way = at - a.xyz;
        const float r = length(way);
        if (r < 0.01F || r > a.w) continue;
        const float along = dot(way / r, b.xyz);
        const float cone = b.w <= c.w ? (along >= b.w ? 1.0F : 0.0F) : Ease(c.w, b.w, along);
        sum += c.rgb * (cone / (1.0F + 0.14F * r * r)) * Kept(r);
    }
    return sum;
}

// Daylight scattered towards the eye along the way: exp(-sigma t) exp(-kd depth(t)), integrated
float3 Glow(float3 sigma, float3 kd, float eyeDepth, float up, float range) {
    const float3 x = (sigma - kd * up) * range;
    const float3 whole = float3(abs(x.x) < 1.0e-2F ? 1.0F - x.x * (0.5F - x.x / 6.0F) : (1.0F - exp(-x.x)) / x.x,
                                abs(x.y) < 1.0e-2F ? 1.0F - x.y * (0.5F - x.y / 6.0F) : (1.0F - exp(-x.y)) / x.y,
                                abs(x.z) < 1.0e-2F ? 1.0F - x.z * (0.5F - x.z / 6.0F) : (1.0F - exp(-x.z)) / x.z);
    return exp(-kd * max(0.0F, eyeDepth)) * whole * range;
}

float WaterToAir(float cosine) {
    const float c = saturate(abs(cosine)), sin2 = 1.333F * 1.333F * (1.0F - c * c);
    if (sin2 >= 1.0F) return 1.0F;
    const float t = sqrt(max(0.0F, 1.0F - sin2)), rs = (1.333F * c - t) / (1.333F * c + t), rp = (c - 1.333F * t) / (c + 1.333F * t);
    return saturate((rs * rs + rp * rp) * 0.5F);
}

// Project a small patch of moving wavefront onto the depth plane. The
// determinant of its refracted footprint gives the local irradiance gain.
// On open water work directly in the parametric wave domain. Each footprint
// then needs one wave evaluation and no iterative inversion of crest displacement.
// The area ratio below cancels the horizontal stretch of this parametrization.
float2 ProjectWave(float2 q,float z,out float areaScale) {
    const WavePoint w=Waves(q);
    float3 n=cross(w.dx,w.dy);
    const float len=length(n);
    areaScale=abs(n.z);
    if (len>1.0e-6F) n/=len; else n=float3(0.0F,0.0F,1.0F);
    if (n.z<0.0F) n=-n;
    const float3 d=refract(-gCoastTime.yzw,n,1.0F/1.333F);
    return w.p.xy+d.xy*(w.p.z-z)/max(-d.z,.05F);
}
float2 WaveFoot(float2 uv, float z) {
    const Sea s=SeaAt(uv);
    const float3 d=refract(-gCoastTime.yzw,s.normal,1.0F/1.333F);
    return uv+d.xy*(s.height-z)/max(-d.z,.05F);
}
float3 WaveLight(float3 p) {
    const float3 sun=gCoastTime.yzw;
    const float3 flat=refract(-sun,float3(0,0,1),1.0F/1.333F);
    float2 uv=p.xy-flat.xy*(p.z/flat.z);
    float2 dx,dy;
    float scale=1;
    [branch] if (gCounts.y<.5 && gScattering.w<.5) {
        float scratch;
        uv+=clamp(p.xy-ProjectWave(uv,p.z,scratch),-1.5F,1.5F);
        const float2 center=ProjectWave(uv,p.z,scale);
        dx=(ProjectWave(uv+float2(.08F,0),p.z,scratch)-center)*12.5F;
        dy=(ProjectWave(uv+float2(0,.08F),p.z,scratch)-center)*12.5F;
    } else {
        // Wakes and coasts are defined in world coordinates.
        uv+=clamp(p.xy-WaveFoot(uv,p.z),-1.5F,1.5F);
        const float2 center=WaveFoot(uv,p.z);
        dx=(WaveFoot(uv+float2(.08F,0),p.z)-center)*12.5F;
        dy=(WaveFoot(uv+float2(0,.08F),p.z)-center)*12.5F;
    }
    const float area=abs(dx.x*dy.y-dx.y*dy.x);
    const float gain=clamp(scale/max(.16F,area)-1,0,5);
    return gSky.w*sun.z*gain*exp(-gDaylight.rgb*max(-p.z,0)/max(-flat.z,.05F));
}
float3 UnderWater(float3 light, float3 direction, float depthAhead, bool hit) {
    const float facing = dot(direction, gForward.xyz);
    if (facing <= 0.02F) return light;
    const float reach = min(160.0F, (hit ? depthAhead : min(85.0F, gForward.w)) / facing);
    const float3 eye = gEye.xyz, end = eye + direction * reach;
    const Sea overEye = SeaAt(eye.xy), overEnd = SeaAt(end.xy);
    const bool inWater = eye.z < overEye.height, endsInWater = end.z < overEnd.height;
    float start = 0.0F, wet = inWater ? reach : 0.0F;
    bool crosses = false;
    if (inWater != endsInWater) {
        float low = 0.0F, high = reach;
        [loop] for (uint i = 0u; i < 11u; ++i) {
            const float middle = 0.5F * (low + high);
            const float3 p = eye + direction * middle;
            if ((p.z < SeaAt(p.xy).height) == inWater) low = middle; else high = middle;
        }
        const float cut = 0.5F * (low + high);
        crosses = true;
        start = inWater ? 0.0F : cut;
        wet = inWater ? cut : reach - cut;
    }
    if (wet <= 0.001F) return light;
    const float3 enters = eye + direction * start;
    const float eyeDepth = max(0.0F, (start > 0.0F ? SeaAt(enters.xy).height : overEye.height) - enters.z);
    float3 thing = hit || (inWater && crosses) ? light : 0.0F.xxx;
    if (hit && endsInWater) thing *= exp(-gDaylight.rgb * max(0.0F, overEnd.height - end.z)) + LampLight(end);
    const float3 sigma = gAbsorption.rgb + gScattering.rgb;
    float3 seen = clamp(thing * Kept(wet) + gSky.rgb * 0.20F * gScattering.rgb * Glow(sigma, gDaylight.rgb, eyeDepth, direction.z, wet), 0.0F, 64.0F);
    [branch] if (gSky.w>0) {
        if (hit && endsInWater) seen+=thing*Kept(wet)*WaveLight(end)*.16F;
        const uint samples=gDaylight.w>1.5F ? 3u : 6u;
        const float stride=min(wet,18.F)/samples;
        [loop] for (uint i=0;i<samples;++i) {
            const float t=(i+.5F)*stride;
            seen+=WaveLight(enters+direction*t)*gScattering.rgb*Kept(t)*(.08F*stride);
        }
    }
    if (gCounts.z > 0.5F) {   // the lamps' beams
        const float step = min(wet, 24.0F) / 4.0F;
        [loop] for (uint k = 0u; k < 4u; ++k) {
            const float t = start + (float(k) + 0.5F) * step;
            seen += LampLight(eye + direction * t) * gScattering.rgb * Kept(t - start) * (0.12F * step);
        }
    }
    if (inWater && crosses) {
        const float mirror = WaterToAir(dot(direction, SeaAt((eye + direction * wet).xy).normal));
        seen = lerp(seen, float3(0.012F, 0.045F, 0.075F), mirror);
    }
    return clamp(seen, 0.0F, 64.0F);
}

// ---- The surface and spray, over the finished picture ------------------------------------------------------------
float4 Surface(float3 direction, float shown, float2 pixel) {   // shown: how deep the picture is there, 0..1 between the planes
    float4 over = float4(0.0F, 0.0F, 0.0F, 1.0F);
    const float3 eye = gEye.xyz;
    const float near = gEye.w, far = gForward.w;
    if (gDaylight.w > 0.5F && direction.z < -0.005F) {
        float t = -eye.z / direction.z;
        if (t > 0.0F && t <= far + 150.0F) {
            [loop] for (uint i = 0u; i < 5u; ++i) {
                const float next = (SeaAt((eye + direction * t).xy).height - eye.z) / direction.z;
                if (next <= 0.0F) break;
                t = clamp(0.5F * t + 0.5F * next, 0.0F, far + 150.0F);
            }
            const float3 p = eye + direction * t;
            const Sea sea = SeaAt(p.xy);
            const float z = dot(p - eye, gForward.xyz);
            if (t > near && t <= far && sea.depth > 0.01F && abs(p.z - sea.height) <= 2.0F && z > near && z < far && (z - near) / (far - near) <= shown + 0.0001F) {
                const float3 sun = normalize(float3(-0.32F, -0.27F, 0.91F));
                const float diffuse = saturate(dot(sea.normal, sun)), glint = pow(saturate(dot(sea.normal, normalize(sun - direction))), 36.0F);
                const float fresnel = pow(1.0F - saturate(-dot(direction, sea.normal)), 5.0F);
                const float3 foamColor = lerp(float3(115.0F, 120.0F, 112.0F) / 255.0F, saturate(gWhitewaterFx.rgb), saturate(gWhitewaterFx.w));
                const float foamAmount = saturate(sea.foam * (1.0F + 0.35F * saturate(gWhitewaterFx.w)));
                const float3 color = saturate((float3(12.0F, 65.0F, 100.0F) + float3(48.0F, 55.0F, 55.0F) * diffuse + float3(180.0F, 150.0F, 130.0F) * glint) / 255.0F + foamColor * foamAmount);
                const float cover = gAbsorption.w > 0.5F ? clamp(0.0204F + 0.9796F * fresnel + foamAmount * 0.22F, 0.02F, 0.97F) : saturate(0.90F - 0.20F * fresnel);
                over = float4(color * cover, 1.0F - cover);
            }
        }
    }
    const uint first = (uint)gCounts.x * 2u + (uint)gCounts.y * 3u + (uint)gCounts.z * 3u, drops = (uint)gCounts.w;
    [loop] for (uint k = 0u; k < drops; ++k) {
        const float4 a = gRows[first + k * 2u];   // pixel, radius, depth
        const float2 d = (pixel - a.xy) / a.z;
        const float r2 = dot(d, d);
        if (r2 >= 1.0F || a.w > shown + 0.0001F) continue;
        const float cover = gRows[first + k * 2u + 1u].x * (1.0F - r2) * (1.0F - r2);
        over = float4(lerp(over.rgb, float3(195.0F, 228.0F, 243.0F) / 255.0F, cover), over.a * (1.0F - cover));
    }
    return over;
}

float3 Bright(int2 at) {
    const float3 c = gPicture.Load(int3(at, 0)).rgb;
    const float l = dot(c, float3(0.2126F, 0.7152F, 0.0722F));
    return l > 0.0F ? c * (max(0.0F, l - gBloom.z) / l) : 0.0F.xxx;
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int2 pixel = int2(position.xy);
    const uint step = (uint)gViewport.z;
    if (step == 2u || step == 3u) {
        const int radius = (int)gBloom.x, size = step == 2u ? (int)gViewport.x : (int)gViewport.y;
        const float narrow = -0.5F / (gBloom.y * gBloom.y);
        float3 sum = 0.0F.xxx;
        float total = 0.0F;
        [loop] for (int j = -radius; j <= radius; ++j) {
            const float w = exp(narrow * float(j * j));
            total += w;
            const int2 at = pixel + (step == 2u ? int2(j, 0) : int2(0, j));
            const int along = step == 2u ? at.x : at.y;
            if (along < 0 || along >= size) continue;
            sum += w * (step == 2u ? Bright(at) : gPicture.Load(int3(at, 0)).rgb);
        }
        sum /= total;
        return float4(step == 2u ? sum : gOther.Load(int3(pixel, 0)).rgb + sum * gBloom.w, 1.0F);
    }
    const float depth = gSceneDepth.Load(int3(pixel, 0));
    const float4 far4 = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, 1.0F, 1.0F));
    const float3 direction = normalize(far4.xyz / far4.w - gEye.xyz);
    const float4 here = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F));
    const float ahead = dot(here.xyz / here.w - gEye.xyz, gForward.xyz);
    const bool hit = depth < 1.0F;
    if (step == 4u) return Surface(direction, hit ? saturate((ahead - gEye.w) / (gForward.w - gEye.w)) : 1.0F, position.xy);
    float3 light = UnderWater(gPicture.Load(int3(pixel, 0)).rgb, direction, ahead, hit);
    if (gViewport.w > 0.5F) { const float4 volume = gOther.Load(int3(pixel, 0)); light = light * volume.a + volume.rgb; }
    return float4(light, 1.0F);
}
