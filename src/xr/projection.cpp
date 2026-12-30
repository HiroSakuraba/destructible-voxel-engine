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

unsigned stereo_visibility(const std::array<EyeBounds,2>& eyes, float nearMeters, float farMeters) {
    if (!(nearMeters > 0 && farMeters > nearMeters && std::isfinite(farMeters))) return 3U;
    unsigned mask = 3U;
    for (unsigned i = 0; i < 2; ++i) {
        const auto& e = eyes[i];
        const auto& f = e.fov;
        const double x = e.center.x, y = e.center.y, depth = -e.center.z;
        const double r = e.radiusMeters;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(depth) ||
            !std::isfinite(r) || r < 0 || !valid_angle(f.angleLeft) || !valid_angle(f.angleRight) ||
            !valid_angle(f.angleDown) || !valid_angle(f.angleUp) ||
            f.angleLeft >= f.angleRight || f.angleDown >= f.angleUp) continue;
        // Signed distances to unit side planes of this eye's asymmetric frustum.
        const auto side = [depth](double p, double angle) {
            return p*std::cos(angle) - depth*std::sin(angle);
        };
        const double pad = r + 1.e-6 * std::max(1.,std::abs(depth));
        if (depth + pad < nearMeters || depth - pad > farMeters ||
            side(x,f.angleLeft) < -pad || side(x,f.angleRight) > pad ||
            side(y,f.angleDown) < -pad || side(y,f.angleUp) > pad)
            mask &= ~(1U << i);
    }
    return mask;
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

bool stereo_bounds(const std::array<XrView,2>& views, const std::array<XrExtent2Di,2>& extents,
                   XrVector3f center, float radiusMeters, std::array<EyeBounds,2>& out) {
    out = {};
    if (!std::isfinite(radiusMeters) || radiusMeters < 0) return false;
    std::array<EyeBounds,2> bounds{};
    for (std::size_t i = 0; i < views.size(); ++i) {
        const auto& pose = views[i].pose;
        const auto& q = pose.orientation;
        const double norm = double(q.x)*q.x + double(q.y)*q.y + double(q.z)*q.z + double(q.w)*q.w;
        if (!std::isfinite(norm) || std::abs(norm - 1.0) > 0.001) return false;
        // Apply conjugate(q) to center - eye using the quaternion cross-product form.
        const double x = double(center.x) - pose.position.x;
        const double y = double(center.y) - pose.position.y;
        const double z = double(center.z) - pose.position.z;
        const double tx = 2.0 * (q.z*y - q.y*z);
        const double ty = 2.0 * (q.x*z - q.z*x);
        const double tz = 2.0 * (q.y*x - q.x*y);
        const XrVector3f local{
            float(x + (q.w*tx + q.z*ty - q.y*tz)/norm),
            float(y + (q.w*ty + q.x*tz - q.z*tx)/norm),
            float(z + (q.w*tz + q.y*tx - q.x*ty)/norm)};
        if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z)) return false;
        bounds[i] = {views[i].fov, extents[i], local, radiusMeters};
    }
    out = bounds;
    return true;
}

Representation select_representation(const std::array<EyeBounds,2>& eyes, float nearMeters,
    const Candidate* candidates, std::size_t count, Representation previous) {
    for (std::size_t i = 0; candidates && i < count; ++i) {
        const Candidate& candidate = candidates[i];
        if (!candidate.resident) continue;
        const double limit = candidate.type == previous ? 1.10 : 0.70;
        if (stereo_error_pixels(eyes, nearMeters, candidate.errorMeters) < limit)
            return candidate.type;
    }
    return Representation::DetailedMesh;
}
}
