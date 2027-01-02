#ifndef DVE_GROUND_LOOKUP_HLSLI
#define DVE_GROUND_LOOKUP_HLSLI
// Offsets into the effects frame. Zero in frame row 5 means ground is inactive.
#define DVE_GROUND_PROBE 8u

struct GroundCellGpu {
    bool found;
    float traffic, film, soak, compaction;
    float2 heading;            // angle-doubled direction x coherence
    uint snow;                 // SnowState
    float puddle;
    float snowDepth;           // metres
    uint tile, flags, kind;
};

// One hash probe sequence, one popcount prefix, one cell load: about 6 loads for a hit.
GroundCellGpu GroundCellAt(uint2 objectId, int3 voxel, uint face) {
    GroundCellGpu c = (GroundCellGpu)0; c.tile = 0xFFFFu;
    const uint4 offsets = FrameRow(FrameRow(5u).w);
    const uint size = offsets.y - offsets.x;
    if (size == 0u) return c;
    const int3 brick = voxel >> 3; // Arithmetic shift rounds down for negative coordinates.
    if (any(brick < int3(-32768,-8192,-32768)) || any(brick > int3(32767,8191,32767))) return c;
    const uint xz = GroundPackXZ(brick.x, brick.z), yf = GroundPackYFace(brick.y, face);
    uint h = GroundHash(objectId.x, xz, yf ^ objectId.y) & (size - 1u);
    [loop] for (uint probe = 0u; probe < DVE_GROUND_PROBE; ++probe, h = (h + 1u) & (size - 1u)) {
        const uint4 e = FrameRow(offsets.x + h);
        if (e.w == 0u) return c;
        if (e.x != objectId.x || e.y != objectId.y || e.z != xz || (e.w & 0x1FFFFu) != yf) continue;
        const uint page = (e.w >> 17u) - 1u;
        const int3 l = voxel & 7;
        const uint local = uint(l.x + 8 * (l.y + 8 * l.z)), word = local >> 5u, bit = local & 31u;
        uint before = 0u, mine = 0u;
        [unroll] for (uint q = 0u; q < 4u; ++q) {
            const uint4 m = FrameRow(offsets.y + page * 5u + 1u + q);
            [unroll] for (uint k = 0u; k < 4u; ++k) {
                const uint w = q * 4u + k;
                before += w < word ? countbits(m[k]) : (w == word ? countbits(m[k] & ((1u << bit) - 1u)) : 0u);
                mine = w == word ? m[k] : mine;
            }
        }
        if (((mine >> bit) & 1u) == 0u) return c;
        const uint4 v = FrameRow(offsets.z + FrameRow(offsets.y + page * 5u).x + before);
        c.found = true;
        c.puddle = asfloat(v.w);
        c.traffic = float(v.x & 0xFFu) / 255.0F; c.film = float((v.x >> 8u) & 0xFFu) / 255.0F;
        c.soak = float((v.x >> 16u) & 0xFFu) / 255.0F; c.compaction = float(v.x >> 24u) / 255.0F;
        c.heading = float2(float(int(v.y << 24u) >> 24), float(int(v.y << 16u) >> 24)) / 127.0F;
        c.snow = (v.y >> 16u) & 0xFFu; c.snowDepth = float(v.y >> 24u) * 0.004F;
        c.tile = v.z & 0xFFFFu; c.flags = (v.z >> 16u) & 0xFFu; c.kind=v.z>>24u;
        return c;
    }
    return c;
}

// The print under a point of a cell's face: sink and rim in metres (the CPU's Q8 scales).
float2 GroundPrintAt(uint tile, float2 faceUv) {
    if (tile == 0xFFFFu) return float2(0.0F, 0.0F);
    const uint2 t = min(uint2(saturate(faceUv) * 8.0F), uint2(7u, 7u));
    const uint i = t.x + 8u * (t.y & 1u);
    const uint base = FrameRow(FrameRow(5u).w).w + tile * 8u + (t.y >> 1u);
    const uint4 sink = FrameRow(base), rim = FrameRow(base + 4u);
    const uint s = (sink[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu, r = (rim[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu;
    return float2(float(s) / 255.0F * 0.32F, float(r) / 255.0F * 0.04F);
}


float GroundHeight(uint tile, float2 uv) {
    const float2 print = GroundPrintAt(tile, uv);
    return print.y - print.x;
}

// Shared world coordinates keep the fine and broad soil patterns continuous across assets.
float GroundGrain(float2 p) {
    const uint2 i = uint2(int2(floor(p)));
    uint4 h = (i.x + uint4(0,1,0,1))*1597334677u + (i.y + uint4(0,0,1,1))*3812015801u;
    h = (h ^ (h >> 16u)) * 2246822519u;
    const float4 v = float4(h >> 8u) / 16777216.0F;
    const float2 f = smoothstep(0.0F.xx,1.0F.xx,frac(p));
    return lerp(lerp(v.x,v.y,f.x),lerp(v.z,v.w,f.x),f.y);
}

void ApplyGround(inout ExtraSurface s, uint owner, float3 position, float3 worldPosition, float3 normal,
                 float3x3 rotation, float footprint, out float2 trafficHeading) {
    trafficHeading = 0.0F.xx;
    const uint object = FrameRow(0u).y + owner;
    const float3 scale = FrameFloat(object + 2u).xyz;
    if (FrameFloat(object + 2u).w == 2.F) {
        // Use the weather at the root, with coverage falling off on vertical faces.
        const uint4 support = FrameRow(object + 1u);
        const GroundCellGpu root = GroundCellAt(support.xy,asint(FrameRow(object).xyz),support.z);
        if (!root.found || root.snowDepth <= 0.F) return;
        const float up = normalize(mul(rotation,normal)).y;
        const float fleck = GroundGrain(worldPosition.xz*67.F + worldPosition.y*21.F);
        const float cap = saturate(root.snowDepth/0.035F)*smoothstep(0.02F,0.63F,up + (fleck-0.5F)*0.31F);
        s.baseColor = lerp(s.baseColor,float3(0.78F,0.85F,0.94F),cap);
        s.roughness = lerp(s.roughness,0.88F,cap);
        s.metallic *= 1.F-cap;
        return;
    }
    if (any(scale <= 0.0F)) return;
    const float3 a = abs(normal);
    const bool mesh = FrameFloat(object + 2u).w > 0.F;
    if (mesh && max(a.y,a.z) < 0.5F) return;
    const uint axis = mesh ? (a.y >= a.z ? 1u : 2u) : (a.x > a.y && a.x > a.z ? 0u : (a.y > a.z ? 1u : 2u));
    const uint face = mesh ? axis * 2u : axis * 2u + (normal[axis] > 0.0F ? 0u : 1u);
    float3 v = position / scale;
    if (mesh) {
        if (axis == 2u) v.z += dot(frac(v.xy)-0.5F,normal.xy)/normal.z - 0.5F;
        else v.y += dot(frac(v.xz)-0.5F,normal.xz)/normal.y - 0.5F;
    } else v -= normal * 0.5F;
    const GroundCellGpu c = GroundCellAt(FrameRow(object + 3u).xy, int3(floor(v)), face);
    if (!c.found) return;
    const float2 uv = frac(axis == 0u ? v.zy : (axis == 1u ? v.xz : v.xy));
    const float2 imprint = GroundPrintAt(c.tile, uv);
    trafficHeading = c.heading * c.traffic;
    if (c.tile != 0xFFFFu) {
        const float2 meters = axis == 0u ? scale.zy : (axis == 1u ? scale.xz : scale.xy);
        const float2 dx = float2(0.125F, 0.0F);
        const float2 dy = dx.yx;
        float2 slope = float2(GroundHeight(c.tile, uv + dx) - GroundHeight(c.tile, uv - dx),
                              GroundHeight(c.tile, uv + dy) - GroundHeight(c.tile, uv - dy));
        slope = clamp(4.0F * slope / meters, -0.6F, 0.6F);
        const float3 tilt = axis == 0u ? float3(0, slope.y, slope.x) :
                           (axis == 1u ? float3(slope.x, 0, slope.y) : float3(slope, 0));
        const float visible = 1.0F - smoothstep(0.1F, 0.5F, footprint / min(meters.x, meters.y));
        s.normal = normalize(s.normal - visible * mul(rotation, tilt));
    }
    const float4 setup = FrameFloat(FrameRow(5u).w+1u);
    const float4 finish = FrameFloat(FrameRow(5u).w+2u);
    const bool top=face==2u || face==4u;
    const float2 groundPlane=face==4u ? worldPosition.xy : worldPosition.xz;
    const float3 substrate=s.baseColor;
    const float substrateRoughness=s.roughness;
    const float substrateMetal=s.metallic;
    const float blend = setup.x;
    if (finish.w >= 0.F && top) {
        const float noise = GroundGrain(groundPlane*3.F);
        s.baseColor = lerp(s.baseColor,finish.xyz*(0.78F+0.44F*noise),0.9F);
        s.roughness = finish.w;
        s.metallic = 0.F;
    }
    if (blend > 0.F && top) {
        const float2 p = groundPlane;
        const float broad = GroundGrain(p*1.7F);
        const float grit = lerp(GroundGrain(p*39.F),0.5F,saturate(footprint*39.F));
        const float distanceToJoin = abs(dot(setup.yzw,float3(p,1.F)));
        const float lineMask = any(setup.yz != 0.F) ? 1.F-smoothstep(0.08F,0.65F+0.7F*broad,distanceToJoin) : 0.F;
        const float edge = float(c.flags >> 3u)/31.F;
        const float join = max(lineMask,smoothstep(0.03F,0.94F,edge + edge*(1.F-edge)*(broad-0.5F)));
        const float mask = lerp(blend * smoothstep(0.14F,0.8F,broad*0.73F + grit*0.27F + c.traffic*0.25F),1.F,join);
        s.normal = normalize(lerp(s.normal,mul(rotation,axis==1u?float3(0,1,0):float3(0,0,1)),join*0.6F));
        const float3 soil = finish.w >= 0.F ? finish.xyz*(0.45F+grit) :
            lerp(float3(0.075,0.044,0.022),float3(0.36,0.245,0.13),grit);
        s.baseColor = lerp(s.baseColor,soil,mask);
        s.roughness = lerp(s.roughness,finish.w >= 0.F ? saturate(finish.w+0.1F-0.2F*grit) : 0.93F-0.2F*grit,mask);
        s.metallic *= 1.F-mask;
    }
    // The mirror carries StepKind, independent of the local palette slot.
    // Both painted and simulated traffic drive the same material response.
    // StepKind order in ground_query.hpp. (albedo at mid/high traffic,
    // roughness at mid/high traffic). The water row leaves wet shading in control.
    static const float4 wearResponse[16]={
        float4(.92,1.03,.82,.64), float4(.89,.97,.85,.73),  // stone, concrete
        float4(.92,.76,.82,.64), float4(1.08,1.03,.53,.40), // wood, metal
        float4(.81,.66,.77,.58), float4(.86,.77,.92,.84),   // asphalt, gravel
        float4(.82,.66,.93,.86), float4(.79,.64,.88,.74),   // grass, soil
        float4(.76,.58,.68,.46), float4(.89,.79,.93,.84),   // mud, sand
        float4(.91,.78,.72,.42), float4(1.06,1.11,.58,.35), // snow, ice
        float4(1.02,1.09,1.15,1.32), float4(.87,.81,.96,.88), // glass, carpet
        float4(.75,.61,.83,.69), float4(1,1,1,1)            // leaves, water
    };
    const float4 response=wearResponse[min(c.kind,15u)];
    const bool organic=c.kind==6u || c.kind==14u;
    const bool wood=c.kind==2u;
    const float exposure=(c.flags&1u)?0.65F:1.F;
    const float alignment=saturate(length(c.heading));
    const float wear=saturate(c.traffic*(.62F+.22F*exposure+.16F*alignment));
    const float stain=GroundCurve4(wear,1.F,lerp(1.F,response.x,.65F),response.x,response.y,.2F,.68F);
    const float polish=GroundCurve4(wear,1.F,lerp(1.F,response.z,.24F),response.z,response.w,.18F,.72F);
    s.baseColor*=stain;
    s.roughness=saturate(s.roughness*polish);
    if(organic) s.baseColor=lerp(s.baseColor,float3(.16,.095,.048),smoothstep(.32F,.95F,wear));
    if(wood) s.baseColor=lerp(s.baseColor,s.baseColor*float3(1.44,1.18,.88),smoothstep(.58F,.96F,wear));
    // An imprint displaces powder and cuts through a painted finish.
    // Retain the original surface in the trough and bank loose snow on its rim.
    const float cut=max(0.F,imprint.x-imprint.y);
    const float reveal=smoothstep(.002F,.018F,cut)*saturate(.65F+c.compaction);
    if ((finish.w>=0.F || blend>0.F) && top) {
        s.baseColor=lerp(s.baseColor,substrate*stain,reveal);
        s.roughness=lerp(s.roughness,substrateRoughness*polish,reveal);
        s.metallic=lerp(s.metallic,substrateMetal,reveal);
    }
    const float depth=max(0.F,c.snowDepth-cut)+min(c.snowDepth,imprint.y);
    const GroundSnowLook snow = GroundSnowShade(c.snow, depth);
    const float cover = saturate(depth / 0.03F);
    s.baseColor = s.baseColor * (1.0F - cover) + snow.albedo.xxx;
    s.metallic *= 1.0F - cover;
    s.roughness = lerp(s.roughness, snow.roughness, cover);
    GroundWet water;
    water.film = c.film;
    water.soak = c.soak;
    const GroundWetLook wet = GroundWetShade(water, 1.0F - s.metallic);
    s.baseColor *= wet.darken * (1.0F - 0.36F * saturate(imprint.x * 100.0F)
                                 + 0.14F * saturate(imprint.y * 150.0F));
    const float pool = saturate(c.puddle / 0.02F);
    s.specular = lerp(s.specular, 0.25F, pool);
    s.baseColor *= 1.0F - 0.18F * pool;
    s.roughness = lerp(max(0.04F, s.roughness * (1.0F - 0.2F * c.compaction)), lerp(0.08F, 0.025F, pool), wet.gloss);
}
#endif
