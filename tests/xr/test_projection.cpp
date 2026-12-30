#include "dve/xr/projection.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
using namespace dve::xr;
static float ndc(const std::array<float,16>& m, int row,float x,float y,float z) {
    float c=m[row]*x+m[4+row]*y+m[8+row]*z+m[12+row];
    float w=m[3]*x+m[7]*y+m[11]*z+m[15]; return c/w;
}
static bool near(float a,float b) { return std::abs(a-b)<1e-5f; }
int main() {
    XrFovf f{}; f.angleLeft=-0.6f; f.angleRight=0.8f; f.angleDown=-0.7f; f.angleUp=0.5f;
    std::array<float,16> m; std::string error;
    assert(vulkan_projection(f,0.1f,100.0f,m,error));
    assert(near(ndc(m,0,std::tan(f.angleLeft),0,-1),-1));
    assert(near(ndc(m,0,std::tan(f.angleRight),0,-1),1));
    assert(near(ndc(m,1,0,std::tan(f.angleUp),-1),-1));
    assert(near(ndc(m,1,0,std::tan(f.angleDown),-1),1));
    assert(near(ndc(m,2,0,0,-0.1f),0)); assert(near(ndc(m,2,0,0,-100),1));
    EyeBounds left{f,{1000,800},{-0.03f,0,-10},0.5f};
    EyeBounds right{f,{1600,1200},{0.03f,0,-10},0.5f};
    auto outside = left;
    outside.center.x = -20;
    assert(stereo_visibility({left,right},0.1f,100)==3U);
    assert(stereo_visibility({outside,right},0.1f,100)==2U);
    assert(stereo_visibility({left,outside},0.1f,100)==1U);
    assert(stereo_visibility({outside,outside},0.1f,100)==0U);
    auto edge = left;
    edge.center.x = 10*std::tan(f.angleLeft) - .55f;
    assert(stereo_visibility({edge,outside},0.1f,100)==1U);
    edge.center = {0,0,0.2f};
    assert(stereo_visibility({outside,edge},0.1f,100)==2U);
    edge.center = {0,0,-101};
    assert(stereo_visibility({edge,outside},0.1f,100)==0U);
    edge.radiusMeters = std::numeric_limits<float>::quiet_NaN();
    assert(stereo_visibility({edge,outside},0.1f,100)==1U);
    const double pixels=stereo_error_pixels({left,right},0.1f,0.01f);
    assert(pixels>stereo_error_pixels({left,left},0.1f,0.01f));
    assert(pixels==stereo_error_pixels({right,left},0.1f,0.01f));
    assert(stereo_error_pixels({right,left},0.1f,0)==0);
    for (float x : {-0.5f,0.5f}) {
        const float px=right.center.x+x;
        const float a=ndc(m,0,px,0,-10);
        const float b=ndc(m,0,px+0.006f,0,-9.992f);
        assert(std::abs(b-a)*800<pixels);
    }
    right.center.z=-0.6f;
    assert(std::isinf(stereo_error_pixels({left,right},0.1f,0.01f)));
    right.center.z=-10;
    right.fov.angleLeft=std::numeric_limits<float>::quiet_NaN();
    assert(std::isinf(stereo_error_pixels({left,right},0.1f,0.01f)));
    assert(!vulkan_projection(f,0,100,m,error));
    std::array<XrView,2> views{};
    for (auto& view : views) {
        view.fov=f;
        view.pose.orientation={0,0,0,1};
    }
    views[1].pose.position.x=0.06f;
    std::array<EyeBounds,2> bounds{};
    const std::array<XrExtent2Di,2> sizes{{{1000,800},{1000,800}}};
    assert(stereo_bounds(views,sizes,{0,0,-10},0.5f,bounds));
    assert(near(bounds[1].center.x,-0.06f));
    using R=Representation;
    Candidate choices[]{{R::DistanceField,0.01f,true},{R::MeshLod,0.004f,true}};
    assert(select_representation(bounds,0.1f,choices,2,R::DetailedMesh)==R::MeshLod);
    assert(select_representation(bounds,0.1f,choices,2,R::DistanceField)==R::DistanceField);
    choices[0].resident=false;
    assert(select_representation(bounds,0.1f,choices,2,R::DistanceField)==R::MeshLod);
    views[1].pose.orientation={0,1,0,0};
    assert(stereo_bounds(views,sizes,{0,0,-10},0.5f,bounds));
    assert(near(bounds[1].center.z,10));
    assert(select_representation(bounds,0.1f,choices,2,R::MeshLod)==R::DetailedMesh);
    views[0].pose.orientation={};
    assert(!stereo_bounds(views,sizes,{0,0,-10},0.5f,bounds));
    assert(!vulkan_projection(f,1,1,m,error));
    f.angleRight=f.angleLeft; assert(!vulkan_projection(f,0.1f,100,m,error));
    f.angleRight=std::numeric_limits<float>::quiet_NaN(); assert(!vulkan_projection(f,0.1f,100,m,error));
    for (float x : m) assert(x==0);
    std::cout << "OpenXR Vulkan projection tests passed\n";
}
