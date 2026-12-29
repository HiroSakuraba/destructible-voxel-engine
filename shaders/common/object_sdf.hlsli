#ifndef DVE_OBJECT_SDF_HLSLI
#define DVE_OBJECT_SDF_HLSLI

// CPU ObjectSdf layout. Pack pairs of signed 16-bit samples, low half first.
// All buffer offsets refer to the same immutable residency snapshot.
struct ObjectField {
    float3 origin;
    float pitch;
    uint3 dimensions;
    uint firstPage;
    float truncation;
    float errorBound;
    uint firstBrick;
    uint brickCount;
};

struct ObjectTrace {
    uint status;
    float startMeters;
    float endMeters;
    uint samples;
};
static const uint OBJECT_MISS = 0;
static const uint OBJECT_REFINE = 1;
static const uint OBJECT_UNRESOLVED = 2;

float object_sample(StructuredBuffer<uint> data, uint index) {
    uint word = data[index >> 1];
    int raw = int(word << ((index & 1u) ? 0u : 16u)) >> 16;
    return float(raw) / 32767.0;
}

float object_interpolate(StructuredBuffer<uint> data, uint slot, float3 local) {
    float3 p = clamp(local, 0.0, 8.0) + 0.5;
    uint3 base = uint3(p);
    float3 w = p - float3(base);
    uint index = slot * 1000 + base.x + 10 * base.y + 100 * base.z;
    float4 lower = float4(object_sample(data,index), object_sample(data,index+1),
                          object_sample(data,index+10), object_sample(data,index+11));
    float4 upper = float4(object_sample(data,index+100), object_sample(data,index+101),
                          object_sample(data,index+110), object_sample(data,index+111));
    float4 values = lerp(lower, upper, w.z);
    return lerp(lerp(values.x,values.y,w.x), lerp(values.z,values.w,w.x), w.y);
}

// In object-space metres, with a normalized ray. Only an exhaustive interval
// test can turn REFINE into a hit. UNRESOLVED requires mesh repair.
ObjectTrace trace_object_field(ObjectField field, StructuredBuffer<int> pages,
                                StructuredBuffer<uint> data, float3 origin, float3 direction,
                                float start, float end, uint budget) {
    ObjectTrace result = {OBJECT_UNRESOLVED, 0, 0, 0};
    float3 o = origin - field.origin;
    float span = 8.0 * field.pitch;
    float speed = length(direction);
    if (!(span > 0) || !(abs(speed-1) < 1e-4) || !all(isfinite(o)) ||
        !isfinite(start) || !isfinite(end) || start < 0 || end < start ||
        any(field.dimensions == 0) || any(field.dimensions > 512)) return result;
    [unroll] for (int axis=0; axis<3; ++axis) {
        float extent = field.dimensions[axis] * span;
        if (direction[axis] == 0) {
            if (o[axis] < 0 || o[axis] > extent) {
                result.status = OBJECT_MISS;
                return result;
            }
        } else {
            float a = -o[axis] / direction[axis];
            float b = (extent-o[axis]) / direction[axis];
            start = max(start, min(a,b));
            end = min(end, max(a,b));
        }
    }
    float t = start;
    [loop] for (uint step=0; step<budget && t<end; ++step) {
        float3 p = o + t*direction;
        float3 coord = clamp(p/span, 0.0, float3(field.dimensions));
        float3 picked = float3(direction.x < 0 ? ceil(coord.x)-1 : floor(coord.x),
                               direction.y < 0 ? ceil(coord.y)-1 : floor(coord.y),
                               direction.z < 0 ? ceil(coord.z)-1 : floor(coord.z));
        int3 cell = clamp(int3(picked), int3(0,0,0), int3(field.dimensions)-1);
        float stop = end;
        [unroll] for (int axis=0; axis<3; ++axis) {
            if (direction[axis] != 0) {
                float boundary = (cell[axis] + (direction[axis] > 0 ? 1 : 0)) * span;
                stop = min(stop, (boundary-o[axis])/direction[axis]);
            }
        }
        if (stop <= t) return result;
        uint page = field.firstPage + cell.x + field.dimensions.x *
                    (cell.y + field.dimensions.y * cell.z);
        int slot = pages[page];
        if (slot == -1) { t = stop; continue; }
        if (slot < 0 || uint(slot) >= field.brickCount) return result;
        ++result.samples;
        float sampleValue = object_interpolate(data, field.firstBrick + uint(slot),
                                                (p-float3(cell)*span)/field.pitch);
        // Include a float rounding allowance for the local ray and lookup.
        float error = field.errorBound + 8e-6 * (length(o) + t + span);
        float safe = (abs(sampleValue)*field.truncation-error)/speed;
        if (safe <= field.pitch*1e-5 || t+safe == t) {
            result.status = OBJECT_REFINE;
            result.startMeters = t;
            result.endMeters = stop;
            return result;
        }
        t = min(stop, t+safe);
    }
    if (t >= end) result.status = OBJECT_MISS;
    return result;
}
#endif
