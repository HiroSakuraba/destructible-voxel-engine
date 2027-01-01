#pragma once

#include "dve/polygon_asset.hpp"
#include <array>
#include <cmath>
#include <limits>

namespace dve::render::visibility {

// A transformed box projects onto any plane as an interval. This is the
// support function of the affine box, including mirrored and sheared poses.
struct Plane { Float3 n; float offset; };
using Planes = std::array<Plane,5>;

inline Planes view_planes(const std::array<float,16>& v) {
    const auto side=[&](unsigned row,float sign) {
        return Plane{{v[3]+sign*v[row],v[7]+sign*v[4+row],v[11]+sign*v[8+row]},
                     v[15]+sign*v[12+row]};
    };
    return {side(0,1),side(0,-1),side(1,1),side(1,-1),side(0,0)};
}

struct Box {
    Float3 center, x, y, z;
    float tolerance;
    Box(const PolygonBounds& b,const std::array<float,16>& m) {
        const auto& a=b.minimum;
        const auto& v=b.maximum;
        const float hx=(v.x-a.x)*.5F, hy=(v.y-a.y)*.5F, hz=(v.z-a.z)*.5F;
        const float cx=a.x+hx, cy=a.y+hy, cz=a.z+hz;
        x={m[0]*hx,m[1]*hx,m[2]*hx};
        y={m[4]*hy,m[5]*hy,m[6]*hy};
        z={m[8]*hz,m[9]*hz,m[10]*hz};
        center={m[0]*cx+m[4]*cy+m[8]*cz+m[12],m[1]*cx+m[5]*cy+m[9]*cz+m[13],
                m[2]*cx+m[6]*cy+m[10]*cz+m[14]};
        // Keep ambiguous edges. Account for large translations even when
        // they cancel the transformed center of a mesh far from its origin.
        tolerance=16*std::numeric_limits<float>::epsilon()*(1+norm(center)+norm(x)+norm(y)+norm(z)+
                                                          std::abs(m[12])+std::abs(m[13])+std::abs(m[14]));
    }

    static float norm(Float3 n) { return std::abs(n.x)+std::abs(n.y)+std::abs(n.z); }
    static float project(Float3 a,Float3 n) { return a.x*n.x+a.y*n.y+a.z*n.z; }
    float radius(Float3 n) const {
        return std::abs(project(x,n))+std::abs(project(y,n))+std::abs(project(z,n))+tolerance*norm(n);
    }
    bool visible(const Planes& planes) const {
        for (const auto& p:planes)
            if (project(center,p.n)+p.offset < -radius(p.n)) return false;
        return true;
    }
    bool casts(Float3 origin, Float3 right, Float3 up, float extent) const {
        Float3 delta{center.x-origin.x,center.y-origin.y,center.z-origin.z};
        // No light-depth test: casters in front of the near plane still count.
        return !(std::abs(project(delta,right)) > extent+radius(right) ||
                 std::abs(project(delta,up)) > extent+radius(up));
    }
};
} // namespace dve::render::visibility
