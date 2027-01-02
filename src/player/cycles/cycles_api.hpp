#pragma once
#include <cstdint>

// Borrowed only during a synchronous call. Version the entry point whenever
// this layout changes. No C++ containers or ownership cross the DLL boundary.
namespace dve_cycles {
struct Vec { float x, y, z; };
struct UV { float u,v; };
struct Image {
    const std::uint8_t* rgba;
    int width,height;
};
struct Map {
    int image=-1, uv=0, srgb=0, wrap=0, nearest=0;
};
struct Material {
    Vec color, emission;
    float metallic, roughness, alpha, normalScale, cutoff; // -2 opaque, -1 blended, otherwise masked
    Map base, orm, emissionMap, opacity, normal;
    float specular=.5f, transmission=0, ior=1.5f;
    float anisotropy=0, rotationDegrees=0;
    Vec sigmaA{}; // Beer-Lambert absorption per metre
    float coat=0, coatRoughness=.1f;
    Vec sheen{};
    float sheenRoughness=.5f, film=0, filmIor=1.3f, filmNm=100;
    Vec scatterColor{1,1,1};
    float scatterMetres=0;
};
struct Vertex { Vec position, normal; };
struct Corner { UV uv[2]; Vec tangent; float sign; };
struct Mesh {
    const Vertex* vertices;
    const std::uint32_t* indices;
    const std::uint32_t* shaders;
    const Material* materials;
    int vertexCount, triangleCount, materialCount;
    const Corner* corners;
    const Image* images;
    int imageCount;
};
struct Instance {
    int mesh;
    Vec right, up, forward, position;
};
enum class Kind { Point, Spot, Quad, Disc };
struct Light {
    Kind kind;
    Vec position, direction, u, v, power;
    float angle, smooth, radius;
};
struct Clouds {
    float base, height, threshold, density, scale, offset, steps;
};
struct Lens {
    float sensorHeightMm=24, fStop=0, focusMetres=10;
    int blades=0;
    float rotationDegrees=0, ratio=1;
};
struct Transport {
    int diffuse=7, glossy=7, transmission=7, volume=7, transparent=7;
    int seed=0, minSamples=0;
    float threshold=.01f, clampDirect=0, clampIndirect=10, seconds=0;
    bool adaptive=true, reflective=true, refractive=true, lightTree=true;
};
struct Frame {
    int width, height, samples, bounces;
    Vec eye, target, up;
    float fov, nearClip, farClip;
    Vec sky, sun, irradiance;
    float sunAngle;
    const Mesh* meshes;
    const Instance* instances;
    int meshCount, instanceCount;
    bool cpu, denoise;
    const Light* lights;
    int lightCount;
    Clouds clouds;
    Lens lens{};
    Transport transport{};
};
struct Stats { int reused, moved, deformed; };
using Render = bool (*)(void** state, const Frame*, float* rgba, Stats*, char* status, int capacity);
using Destroy = void (*)(void* state);
} // namespace dve_cycles
