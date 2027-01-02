// A small white target behind two parallel interfaces. Compare the actual
// offscreen D3D12 captures so loading the stock isotropic shader fails here.
#include "../../src/player/raysynapse_renderer.hpp"
#include "dve/player/frame_image.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace dve;
using namespace dve::player;

CookedPolygonAsset fixture() {
    CookedPolygonAsset mesh;
    auto quad=[&](float s,float z,float normal) {
        for (auto p : {Float3{-s,-s,z},Float3{s,-s,z},Float3{s,s,z},Float3{-s,s,z}})
            mesh.vertices.push_back({p,{0,0,normal}});
    };
    quad(1,0,1);
    quad(1,-.2F,-1);
    quad(.045F,-1,1);
    mesh.indices={0,1,2,0,2,3,6,5,4,7,6,4,8,9,10,8,10,11};
    mesh.submeshes={{"glass",0,12,0},{"target",12,6,1}};
    mesh.materialBindings.resize(2);
    mesh.materialBindings[1].doubleSided=true;
    mesh.materials.resize(2);
    auto& glass=mesh.materials[0];
    glass.transmission=1;
    glass.roughness=0;
    glass.blendMode=MaterialBlendMode::Translucent;
    mesh.materials[1].shadingModel=MaterialShadingModel::Unlit;
    mesh.bounds={{-1,-1,-1},{1,1,0}};
    return mesh;
}

struct Spot {
    double r{},g{},b{},xx{},yy{},xy{};
};

Spot measure(const Rgba8Image& im) {
    Spot s;
    for (int y=0;y<320;++y) for (int x=0;x<320;++x) {
        const auto* rgb=im.pixels.data()+4*(320*y+x);
        auto linear=[&](int c) { return std::pow(rgb[c]/255.,2.2); };
        const double dx=x-159.5,dy=y-159.5,w=linear(1);
        s.r+=linear(0);
        s.g+=w;
        s.b+=linear(2);
        s.xx+=w*dx*dx;
        s.yy+=w*dy*dy;
        s.xy+=w*dx*dy;
    }
    if (!(s.g>1)) throw std::runtime_error("No transmitted target");
    s.xx/=s.g;
    s.yy/=s.g;
    s.xy/=s.g;
    return s;
}
}

int main(int argc,char** argv) try {
    if (argc<2) throw std::runtime_error("Supply the staged shader directory");
    auto renderer=make_raysynapse_renderer(nullptr,argv[1],false,false,false,true,{});
    std::string error;
    if (!renderer->resize(320,320,&error)) throw std::runtime_error(error);
    auto mesh=fixture();
    GameRenderObject object;
    object.id=1;
    object.kind=GameGeometryKind::Polygon;
    object.polygon=&mesh;
    PlayerRenderView view{};
    view.objects=std::span(&object,1);
    view.camera.position={0,0,2};
    view.camera.target={0,0,0};
    view.camera.verticalFieldOfViewRadians=.65F;
    view.camera.nearPlane=.01F;
    view.camera.farPlane=20;
    view.environment.skyColor={0,0,0};
    view.environment.sunIntensity=0;
    view.environment.shadowMaps=false;
    view.environment.tonemapOperator=TonemapOperator::Clamp;
    view.environment.globalIlluminationMode=GlobalIlluminationMode::Off;
    auto capture=[&](const char* name) {
        if (!renderer->render(view,&error) || !renderer->present(&error)) throw std::runtime_error(error);
        const auto* im=renderer->readback();
        if (!im || !im->valid() || im->width!=320 || im->height!=320)
            throw std::runtime_error("Invalid RaySynapse readback");
        if (argc>2 && !write_png(std::filesystem::path(argv[2])/(std::string(name)+".png"),*im,&error))
            throw std::runtime_error(error);
        if (std::string_view(name)=="wide") {
            // Moving away from the centre must not reveal extra peaks from
            // separated filter taps. Allow a few display codes of rounding.
            int floor=255;
            for (int x=160;x<240;++x) {
                const int green=im->pixels[4*(320*160+x)+1];
                if (green>floor+5) throw std::runtime_error("Repeated highlights in stretched glass");
                floor=std::min(floor,green);
            }
        }
        const auto s=measure(*im);
        std::cout<<name<<" RGB "<<s.r<<" "<<s.g<<" "<<s.b<<" moments "<<s.xx<<" "<<s.yy<<" "<<s.xy<<std::endl;
        return s;
    };
    auto& glass=mesh.materials[0];
    const auto sharp=capture("sharp");
    std::cout<<"Adapter "<<renderer->benchmark_info().adapter<<std::endl;
    glass.roughness=.001F;
    glass.transmissionAnisotropy=1;
    const auto polished=capture("polished");
    if (std::abs(polished.xx/sharp.xx-1)>.1) throw std::runtime_error("Near-zero roughness discontinuity");
    glass.transmissionAnisotropy=0;
    glass.roughness=.44F;
    const auto round=capture("round");
    glass.transmissionAnisotropy=.94F;
    const auto wide=capture("wide");
    glass.transmissionRotationDegrees=90;
    const auto tall=capture("tall");
    glass.transmissionRotationDegrees=45;
    const auto diagonal=capture("diagonal");
    glass.attenuationColor={.25F,1,.5F};
    glass.attenuationDistanceMeters=.2F;
    const auto tinted=capture("tinted");
    if (round.xx<sharp.xx*1.5 || std::abs(round.xx/round.yy-1)>.1)
        throw std::runtime_error("Isotropic glass footprint");
    if (wide.xx<2*wide.yy || tall.yy<2*tall.xx || std::abs(wide.g/tall.g-1)>.1)
        throw std::runtime_error("Directional glass footprint or energy");
    if (diagonal.xy>-.25*diagonal.xx || std::abs(diagonal.xx/diagonal.yy-1)>.12)
        throw std::runtime_error("Signed glass rotation");
    if (std::abs(tinted.r/tinted.g-.25)>.08 || std::abs(tinted.b/tinted.g-.5)>.08)
        throw std::runtime_error("Glass absorption");
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
