#pragma once
#include <openxr/openxr.h>
#include <array>
#include <string>
namespace dve::xr {
// Right-handed OpenXR eye space (-Z forward), Vulkan clip depth [0,1],
// Vulkan framebuffer Y down with a positive-height viewport. Column-major,
// multiplied by a column vector. near/far are positive finite distances in metres.
// Does not convert DVE world-space coordinates or construct a view matrix.
bool vulkan_projection(const XrFovf& fov, float nearPlane, float farPlane,
                       std::array<float,16>& matrix, std::string& error);

struct EyeBounds {
    XrFovf fov;
    XrExtent2Di extent;
    // Bounding sphere in this eye's space, with -Z forward.
    XrVector3f center;
    float radiusMeters;
};

// Bits 0 and 1 mark possible left/right visibility. Only a zero mask permits
// dropping shared residency. Invalid bounds conservatively retain the eye.
unsigned stereo_visibility(const std::array<EyeBounds,2>& eyes, float nearMeters, float farMeters);

// errorMeters includes the largest instance scale. Invalid inputs and near
// plane crossings return infinity, forcing the detailed representation.
double stereo_error_pixels(const std::array<EyeBounds,2>& eyes, float nearMeters,
                           float errorMeters);

// The center is expressed in the same reference space as the two poses.
// Returns false on invalid tracking or projection inputs.
bool stereo_bounds(const std::array<XrView,2>& views, const std::array<XrExtent2Di,2>& extents,
                   XrVector3f center, float radiusMeters, std::array<EyeBounds,2>& out);

enum class Representation { DetailedMesh, MeshLod, DepthImpostor, DistanceField };
struct Candidate {
    Representation type;
    float errorMeters;
    bool resident;
};
// Candidates are ordered by measured cost, cheapest first. Only supply
// eligible representations whose resources are pinned for both eyes.
Representation select_representation(const std::array<EyeBounds,2>& eyes, float nearMeters,
    const Candidate* candidates, std::size_t count, Representation previous);
}
