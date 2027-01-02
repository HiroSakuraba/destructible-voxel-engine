#pragma once
#include <cstdint>

// Borrowed only during a synchronous call. Version the entry point whenever
// this layout changes. No C++ containers or ownership cross the DLL boundary.
namespace dve_cycles {
struct Vec { float x, y, z; };
struct Material {
    Vec color, emission;
    float metallic, roughness, alpha;
};
struct Vertex { Vec position, normal; };
struct Mesh {
    const Vertex* vertices;
    const std::uint32_t* indices;
    const std::uint32_t* shaders;
    const Material* materials;
    int vertexCount, triangleCount, materialCount;
};
struct Instance {
    int mesh;
    Vec right, up, forward, position;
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
};
using Render = bool (*)(const Frame*, float* rgba, char* status, int capacity);
} // namespace dve_cycles
