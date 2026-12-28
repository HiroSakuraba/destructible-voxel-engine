#include "dve/xr/projection.hpp"
#include <cmath>
#include <algorithm>
#include <limits>
namespace dve::xr {
namespace {
bool valid_angle(float angle) {
    return std::abs(angle) < 1.5707963267948966;
}
}
bool vulkan_projection(const XrFovf& fov,float nearPlane,float farPlane,
                       std::array<float,16>& out,std::string& error) {
    out={}; error.clear();
    if (!valid_angle(fov.angleLeft) || !valid_angle(fov.angleRight) ||
        !valid_angle(fov.angleUp) || !valid_angle(fov.angleDown) ||
        !std::isfinite(nearPlane) || !std::isfinite(farPlane) || nearPlane<=0 || farPlane<=nearPlane) {
        error="Invalid OpenXR field of view or clipping planes"; return false;
    }
    const float l=std::tan(fov.angleLeft),r=std::tan(fov.angleRight);
    const float b=std::tan(fov.angleDown),t=std::tan(fov.angleUp);
    const float width=r-l,height=t-b,depth=farPlane-nearPlane;
    if (!(width>1e-6f) || !(height>1e-6f) || !(depth>1e-6f)) {
        error="Degenerate OpenXR projection frustum"; return false;
    }
    out[0]=2.0f/width; out[5]=-2.0f/height;
    out[8]=(r+l)/width; out[9]=-(t+b)/height;
    out[10]=-farPlane/depth; out[11]=-1.0f; out[14]=-(farPlane/depth)*nearPlane;
    for (float v : out) if (!std::isfinite(v)) { out={}; error="OpenXR projection overflow"; return false; }
    return true;
}

double stereo_error_pixels(const std::array<EyeBounds,2>& eyes, float nearMeters,
                           float errorMeters) {
    constexpr double invalid = std::numeric_limits<double>::infinity();
    if (!std::isfinite(nearMeters) || nearMeters <= 0 ||
        !std::isfinite(errorMeters) || errorMeters < 0) return invalid;
    double worst = 0;
    for (const auto& eye : eyes) {
        const double radius = eye.radiusMeters;
        const double depth = -static_cast<double>(eye.center.z) - radius;
        if (!std::isfinite(radius) || radius < 0 || !std::isfinite(depth) ||
            depth - errorMeters <= nearMeters || !std::isfinite(eye.center.x) ||
            !std::isfinite(eye.center.y) || eye.extent.width <= 0 ||
            eye.extent.height <= 0) return invalid;
        const auto& f = eye.fov;
        if (!valid_angle(f.angleLeft) || !valid_angle(f.angleRight) ||
            !valid_angle(f.angleUp) || !valid_angle(f.angleDown)) return invalid;
        const double width = std::tan(double(f.angleRight)) - std::tan(double(f.angleLeft));
        const double height = std::tan(double(f.angleUp)) - std::tan(double(f.angleDown));
        if (width <= 1e-6 || height <= 1e-6) return invalid;
        // Bound the change in x/z and y/z, including displacement in depth.
        const double dx = eye.extent.width / width * (1 + (std::abs(eye.center.x) + radius) / depth);
        const double dy = eye.extent.height / height * (1 + (std::abs(eye.center.y) + radius) / depth);
        worst = std::max(worst, errorMeters * std::hypot(dx, dy) / (depth - errorMeters));
    }
    return worst;
}
}
