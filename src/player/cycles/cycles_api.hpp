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
    const char* const* materialNames=nullptr;
};
struct Instance {
    int mesh;
    Vec right, up, forward, position;
    std::uint64_t id=0;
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
struct Shutter {
    float angle=0, rolling=0; // trailing exposure in degrees and fraction spent scanning
};
struct Transport {
    int diffuse=7, glossy=7, transmission=7, volume=7, transparent=7;
    int seed=0, minSamples=0;
    float threshold=.01f, clampDirect=0, clampIndirect=10, seconds=0;
    bool adaptive=true, reflective=true, refractive=true, lightTree=true;
};
enum PassSet : unsigned { Data=1, Lighting=2, Denoising=4, Mattes=8, Groups=16, MaterialAOVs=32, All=63 };
struct Film {
    const char* path=nullptr; // UTF-8, borrowed until render returns
    const char* const* objectNames=nullptr;
    unsigned passes=0;
    bool fullFloat=false, transparent=false;
    float mistStart=0, mistDepth=100;
    int frameNumber=1;
    bool resume=false, prepareOnly=false;
    const char* catcher=nullptr;
};
struct Panorama {
    const void* rgb=nullptr; // packed linear float RGB, top row first
    int width=0,height=0;
    std::uint64_t contentKey=0;
};
using ReadExr = bool (*)(const void*,std::uint64_t,int*,int*,void*,char*,int);
// Linear radiance per metre and extinction coefficients per metre.
// X varies fastest. The host retains ownership until render returns.
struct GasCell {
    Vec emission;
    float smoke,flame;
};
struct Gas {
    const GasCell* cells=nullptr;
    int x=0,y=0,z=0;
    Vec lower{},upper{},albedo{};
};
struct Particle {
    Vec center,color;
    float radius,opacity,emission,roughness;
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
    Film film{};
    Shutter shutter{};
    Panorama world{};
    Gas gas{};
    const Particle* particles=nullptr;
    int particleCount=0;
};
struct Stats { int reused, moved, deformed, restored; };
using Render = bool (*)(void** state, const Frame*, float* rgba, Stats*, char* status, int capacity);
using Destroy = void (*)(void* state);
} // namespace dve_cycles
