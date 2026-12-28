#include "dve/render/object_sdf.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dve::render {
namespace {
constexpr int n = ObjectSdf::side;
constexpr int padded = ObjectSdf::padded;
constexpr int offset(int x, int y, int z) { return x + padded * (y + padded * z); }

double interpolate(const ObjectSdf::Brick& brick, const double local[3]) {
    int base[3];
    double fraction[3];
    for (int i=0; i<3; ++i) {
        const double sample = std::clamp(local[i], 0.0, double(n)) + 0.5;
        base[i] = static_cast<int>(sample);
        fraction[i] = sample - base[i];
    }
    const int index = offset(base[0],base[1],base[2]);
    const auto row = [&](int start) {
        return std::lerp(double(brick[start]), double(brick[start+1]), fraction[0]);
    };
    const auto layer = [&](int start) {
        return std::lerp(row(start),row(start+padded),fraction[1]);
    };
    return std::lerp(layer(index),layer(index+padded*padded),fraction[2])/32767.0;
}
}

std::optional<ObjectSdf> bake_object_sdf(Float3 origin, Int3 dims, float pitch,
    double oracleError, const SignedDistance& distance, std::size_t maximumBricks) {
    if (!distance || !std::isfinite(pitch) || pitch <= 0 ||
        !std::isfinite(oracleError) || oracleError < 0 ||
        !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
        dims.x <= 0 || dims.y <= 0 || dims.z <= 0 ||
        dims.x > 512 || dims.y > 512 || dims.z > 512) return std::nullopt;
    const auto count = std::size_t(dims.x)*dims.y*dims.z;
    if (count > 1048576) return std::nullopt;
    ObjectSdf field;
    field.origin = origin;
    field.dimensions = dims;
    field.pitch = pitch;
    field.truncation = 4.0 * pitch;
    field.errorBound = std::sqrt(3.0)*pitch/2 + field.truncation/(2*32767) + oracleError;
    field.pages.reserve(count);
    const double span = n * double(pitch);
    for (int z=0; z<dims.z; ++z) for (int y=0; y<dims.y; ++y) for (int x=0; x<dims.x; ++x) {
        const double center = distance(origin.x + (x+0.5)*span, origin.y + (y+0.5)*span,
                                       origin.z + (z+0.5)*span);
        if (!std::isfinite(center)) return std::nullopt;
        // Every point is within half the diagonal of the center. Keep a
        // narrow band around the surface so adjacent pages have valid halos.
        if (std::abs(center) > std::sqrt(3.0)*span/2 + field.truncation + oracleError) {
            field.pages.push_back(ObjectSdf::empty);
            continue;
        }
        if (field.bricks.size() >= maximumBricks) return std::nullopt;
        field.pages.push_back(static_cast<std::int32_t>(field.bricks.size()));
        auto& brick = field.bricks.emplace_back();
        for (int k=0; k<padded; ++k) for (int j=0; j<padded; ++j) for (int i=0; i<padded; ++i) {
            const double d = distance(origin.x + (x*n+i-0.5)*pitch, origin.y + (y*n+j-0.5)*pitch,
                                      origin.z + (z*n+k-0.5)*pitch);
            if (!std::isfinite(d)) return std::nullopt;
            brick[offset(i,j,k)] = static_cast<std::int16_t>(
                std::lround(32767 * std::clamp(d/field.truncation, -1.0, 1.0)));
        }
    }
    return field;
}

FieldTrace trace_object_sdf(const ObjectSdf& field, Float3 origin, Float3 direction,
    double start, double end, std::uint32_t budget) {
    FieldTrace result;
    const double o[]{double(origin.x)-field.origin.x, double(origin.y)-field.origin.y,
                     double(origin.z)-field.origin.z};
    const double d[]{direction.x,direction.y,direction.z};
    const int size[]{field.dimensions.x,field.dimensions.y,field.dimensions.z};
    const double span = n * double(field.pitch);
    const double speed = std::hypot(d[0],d[1],d[2]);
    if (!std::isfinite(start) || !std::isfinite(end) || start < 0 || end < start ||
        !(span > 0) || !std::isfinite(span) || !std::isfinite(field.errorBound) ||
        field.errorBound < 0 || !std::isfinite(field.truncation) || field.truncation <= 0 ||
        !std::isfinite(speed) || std::abs(speed-1) > 1e-6) return result;
    for (int i=0; i<3; ++i) {
        if (!std::isfinite(o[i]) || !std::isfinite(d[i]) || size[i] <= 0 || size[i] > 512)
            return result;
        if (d[i] == 0) {
            if (o[i] < 0 || o[i] > size[i]*span) return {FieldTraceResult::Miss};
            continue;
        }
        const double a = -o[i]/d[i], b = (size[i]*span-o[i])/d[i];
        start = std::max(start,std::min(a,b));
        end = std::min(end,std::max(a,b));
    }
    double t = start;
    while (t < end && budget > 0) {
        --budget;
        double stop = end;
        int cell[3];
        double local[3];
        for (int i=0; i<3; ++i) {
            const double p = std::fma(t,d[i],o[i]);
            const double coord = std::clamp(p/span,0.0,double(size[i]));
            cell[i] = std::clamp(int(d[i]<0 ? std::ceil(coord)-1 : std::floor(coord)),0,size[i]-1);
            local[i] = (p-cell[i]*span)/field.pitch;
            if (d[i] != 0) {
                const double boundary = (cell[i]+(d[i]>0 ? 1 : 0))*span;
                stop = std::min(stop,(boundary-o[i])/d[i]);
            }
        }
        if (stop <= t) return result;
        const auto page = std::size_t(cell[0]) + size[0]*(std::size_t(cell[1])+size[1]*std::size_t(cell[2]));
        if (page >= field.pages.size()) return result;
        const auto slot = field.pages[page];
        if (slot == ObjectSdf::empty) { t = stop; continue; }
        if (slot < 0 || std::size_t(slot) >= field.bricks.size()) return result;
        ++result.samples;
        const double sample = interpolate(field.bricks[slot],local)*field.truncation;
        const double safe = (std::abs(sample)-field.errorBound)/speed;
        if (safe <= field.pitch*1e-5 || t+safe == t)
            return {FieldTraceResult::Refine,t,stop,result.samples};
        t = std::min(stop,t+safe);
    }
    if (t >= end) result.result = FieldTraceResult::Miss;
    return result;
}
} // namespace dve::render
