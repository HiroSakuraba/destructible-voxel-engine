// Small optical fixtures for the optional standalone Windows Cycles bridge.
// Run with the full path to the plugin and either cpu or oneapi.
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>
#include "../../src/player/cycles/cycles_material.hpp"
#include "../../src/player/cycles/cycles_options.hpp"
#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace api = dve_cycles;
namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Scene {
    static constexpr int size=80;
    // Closed 20 cm slab. The emissive square behind it is a physical target,
    // so its transmitted footprint can be measured independently of exposure.
    api::Vertex vertices[12]{
        {{-2,-2,0}}, {{2,-2,0}}, {{2,2,0}}, {{-2,2,0}},
        {{-2,-2,-.2f}}, {{2,-2,-.2f}}, {{2,2,-.2f}}, {{-2,2,-.2f}},
        {{-.09f,-.09f,-1}}, {{.09f,-.09f,-1}}, {{.09f,.09f,-1}}, {{-.09f,.09f,-1}}
    };
    std::uint32_t indices[42]{
        0,1,2,0,2,3, 6,5,4,7,6,4, 0,4,5,0,5,1, 1,5,6,1,6,2,
        2,6,7,2,7,3, 3,7,4,3,4,0, 8,9,10,8,10,11
    };
    std::uint32_t shaders[14]{0,0,0,0,0,0,0,0,0,0,0,0,1,1};
    api::Material materials[2]{};
    api::Mesh mesh{vertices,indices,shaders,materials,12,14,2};
    api::Instance pose{0,{1,0,0},{0,1,0},{0,0,1},{}};
    api::Frame frame{};
    std::array<float,size*size*4> pixels{};
    api::Render render;
    api::Destroy destroy;
    void* state=nullptr;

    Scene(HMODULE module,bool cpu) {
        render=reinterpret_cast<api::Render>(GetProcAddress(module,"dve_cycles_render_v9"));
        destroy=reinterpret_cast<api::Destroy>(GetProcAddress(module,"dve_cycles_destroy_v9"));
        require(render && destroy,"Missing Cycles v9 exports");
        materials[1]=dve::player::cycles_material({});
        materials[1].emission={3,3,3};
        frame.cpu=cpu;
        frame.width=frame.height=size;
        frame.samples=48;
        frame.bounces=6;
        frame.eye={0,0,2};
        frame.up={0,1,0};
        frame.fov=.42f;
        frame.nearClip=.01f;
        frame.farClip=10;
        frame.meshes=&mesh;
        frame.instances=&pose;
        frame.instanceCount=frame.meshCount=1;
    }
    ~Scene() { if (state) destroy(state); }

    struct Measure { double r=0,g=0,b=0,xx=0,yy=0; };
    Measure draw(const dve::VoxelMaterialDefinition& material,bool reuse=false) {
        materials[0]=dve::player::cycles_material(material);
        char message[512]{};
        api::Stats stats{};
        require(render(&state,&frame,pixels.data(),&stats,message,sizeof(message)),message);
        require(bool(stats.reused)==reuse,"Unexpected material cache reuse");
        Measure a;
        for (int i=0;i<size*size;++i) {
            const auto* p=pixels.data()+4*i;
            const double x=i%size+.5-size/2, y=i/size+.5-size/2;
            require(std::isfinite(p[0]+p[1]+p[2]),"Non-finite linear RGB");
            a.r+=p[0]; a.g+=p[1]; a.b+=p[2];
            a.xx+=p[1]*x*x;
            a.yy+=p[1]*y*y;
        }
        std::cout<<message<<"  RGB "<<a.r<<' '<<a.g<<' '<<a.b<<"  X/Y "<<a.xx/std::max(a.yy,1.e-10)<<std::endl;
        return a;
    }
};
}

struct Results { std::array<Scene::Measure,7> images; };

Results checkGlass(HMODULE dll,bool cpu) {
    Scene scene(dll,cpu);
    dve::VoxelMaterialDefinition m;
    m.baseColor={.01f,.01f,.01f,1};
    m.transmission=1;
    m.roughness=.47f;
    const auto round=scene.draw(m);
    require(round.g>1 && round.xx>.7*round.yy && round.yy>.7*round.xx,"Isotropic footprint");
    m.transmissionAnisotropy=.94f;
    const auto wide=scene.draw(m);
    m.transmissionRotationDegrees=90;
    const auto tall=scene.draw(m);
    require(wide.xx>2*wide.yy && tall.yy>2*tall.xx,"Rotated rough transmission");
    m.roughness=0;
    const auto clear=scene.draw(m);
    require(clear.g>1 && clear.xx/clear.g<round.xx/round.g,"Polished transmission");
    scene.draw(m,true);
    m.attenuationColor={.25f,1,.5f};
    m.attenuationDistanceMeters=.2f;
    const auto tint=scene.draw(m);
    require(tint.g>1 && std::abs(tint.r/tint.g-.25)<.05 && std::abs(tint.b/tint.g-.5)<.05,
            "Beer-Lambert tint through 20 cm");
    // Focus changes must reuse geometry. The apparent emitter is just under
    // three metres away through this slab. Pulling focus forward blurs it.
    scene.frame.lens={24,1,2.93f,6,15,1};
    const auto focused=scene.draw(m,true);
    scene.frame.lens.focusMetres=.4f;
    const auto soft=scene.draw(m,true);
    require(soft.g>1 && soft.xx/soft.g>1.35*focused.xx/focused.g,"Focus pull");
    scene.frame.transport.transmission=0;
    const auto blocked=scene.draw(m);
    require(blocked.g<.01*tint.g,"Transmission bounce limit");
    return {{round,wide,tall,clear,tint,focused,soft}};
}

// A 0.48 m translation at 3 m spans 30 pixels. A uniform shutter adds
// length^2 / 12 to the variance of a box. Check exposure, timing and the
// return to a stationary footprint independently of the other device.
struct Footprint { double x=0,variance=0,shear=0,energy=0; };
struct MotionResults { std::array<Footprint,7> shots; };

MotionResults checkMotion(HMODULE dll,bool cpu) {
    Scene s(dll,cpu);
    std::uint32_t quad[]={0,1,2,0,2,3};
    s.mesh={s.vertices+8,quad,s.shaders+12,s.materials,4,2,2};
    auto& f=s.frame;
    f.samples=32;
    f.transport.adaptive=false;
    f.shutter={360,0};
    s.pose.position.x=-.24f;
    const auto capture=[&](bool reuse=true) {
        const auto m=s.draw({},reuse);
        require(m.g>1,"No visible motion target");
        double sx=0,sy=0,sxy=0;
        for (int i=0;i<s.size*s.size;++i) {
            const auto weight=s.pixels[4*i+1];
            const double x=i%s.size+.5-s.size/2,y=i/s.size+.5-s.size/2;
            sx+=weight*x;
            sy+=weight*y;
            sxy+=weight*x*y;
        }
        const double x=sx/m.g;
        Footprint a{x,m.xx/m.g-x*x,(sxy-x*sy)/(m.yy-sy*sy/m.g),m.g};
        std::cout<<"Target offset "<<x<<" variance "<<a.variance<<" shear "<<a.shear<<std::endl;
        return a;
    };
    const auto start=capture(false);
    require(std::abs(start.x+15)<.3 && std::abs(start.variance-11)<1,"First frame has motion");
    const auto exposure=[&](double offset,double span) {
        const auto a=capture();
        require(std::abs(a.x-offset)<.4 && std::abs(a.variance-start.variance-span*span/12)<3 &&
                std::abs(a.energy/start.energy-1)<.04,"Unexpected shutter interval or energy");
        return a;
    };
    s.pose.position.x=.24f;
    const auto rigid=exposure(0,30);
    exposure(15,0);
    f.eye.x=f.target.x=.48f;
    const auto camera=exposure(0,30);
    exposure(-15,0);
    for (int j=8;j<12;++j) s.vertices[j].position.x+=.48f;
    const auto deform=exposure(0,30);
    exposure(15,0);

    f.shutter.angle=180;
    capture(false);
    s.pose.position.x=-.24f;
    const auto half=exposure(-7.5,15);
    exposure(-15,0);

    // Non-uniform vertex motion widens the top only. With a half-frame
    // shutter its mean travels 22.5 pixels at the top and zero at the base.
    for (int j=8;j<12;++j) s.vertices[j].normal={0,0,1};
    capture(false);
    for (int j=10;j<12;++j) s.vertices[j].position.x+=.48f;
    const auto bend=capture();
    require(std::abs(bend.x+3.75)<.5 && std::abs(bend.shear-2)<.15,"Deforming mesh exposure");
    for (int j=10;j<12;++j) s.vertices[j].position.x-=.48f;
    for (int j=8;j<12;++j) s.vertices[j].position.y*=5;
    f.shutter={360,1};
    capture(false);
    s.pose.position.x=.24f;
    const auto rolling=capture();
    require(std::abs(rolling.x)<.4 && std::abs(rolling.shear+.375)<.025,"Rolling scan direction");
    f.shutter.rolling=0;
    for (int j=8;j<12;++j) s.vertices[j].position.y/=5;
    capture(false);
    f.fov=.8f;
    const auto zoom=capture();
    const auto stopped=capture();
    require(zoom.x>10 && zoom.x<13.5 && std::abs(stopped.x-7.57)<.3 &&
            zoom.energy>1.5*stopped.energy && zoom.energy<.8*start.energy,"Changing field of view");
    return {{rigid,camera,deform,half,bend,rolling,zoom}};
}

double checkParticles(HMODULE dll,bool cpu) {
    Scene s(dll,cpu);
    auto& f=s.frame;
    f.instanceCount=f.meshCount=0;
    f.samples=8;
    api::Particle particles[]={
        {{-.16f,0,0},{1,0,0},.06f,1,4,.5f},
        {{ .16f,0,0},{0,1,0},.06f,1,3,.5f}};
    f.particles=particles;
    f.particleCount=1;
    const auto pixel=[&](int x,int c) {return s.pixels[(40*Scene::size+x)*4+c];};
    auto single=s.draw({});
    require(pixel(25,0)>3 && pixel(55,0)<.1,"Particle position or emission");
    f.particleCount=2;
    s.draw({},true);
    require(pixel(25,0)>3 && pixel(55,1)>2,"Particle resize");
    particles[0].center.x=0;
    particles[0].color={0,0,1};
    particles[1].opacity=0;
    s.draw({},true);
    require(pixel(25,0)<.1 && pixel(40,2)>3 && pixel(55,1)<.1,"Stale particle attributes");
    return single.r;
}

double checkGas(HMODULE dll,bool cpu) {
    Scene s(dll,cpu);
    auto& f=s.frame;
    f.samples=16;
    f.transport.adaptive=false;
    // Half a metre of gas against a uniform emitter. Zero smoke albedo
    // makes the expected transmittance exp(-4 * .5) on axis.
    std::array<api::GasCell,12*7*5> cells{};
    f.gas={cells.data(),12,7,5,{-.16f,-.14f,.5f},{.16f,.14f,1.f},{}};
    dve::VoxelMaterialDefinition m;
    m.emissive={1,1,1};
    const auto region=[&](int x,int channel) {
        double sum=0;
        for (int j=36;j<44;++j) for (int i=x-3;i<x+3;++i)
            sum+=s.pixels[(j*Scene::size+i)*4+channel];
        return sum/48;
    };
    s.draw(m);
    const double open=region(40,1);
    for (auto& p:cells) p.smoke=4;
    s.draw(m,true);
    const double ratio=region(40,1)/open;
    std::cout<<"Gas transmission "<<ratio<<" outside "<<region(77,1)/open<<std::endl;
    require(open>.5 && std::abs(ratio-std::exp(-2.))<.045 && region(77,1)>.95*open,
            "Incorrect absorption or volume bounds");
    double emitted=0;
    for (int side=0;side<2;++side) {
        for (size_t i=0;i<cells.size();++i) {
            auto& p=cells[i];
            p={};
            p.flame=2;
            if ((i%12>=6)==bool(side)) p.emission={8,0,0};
        }
        s.draw(m,true);
        const double red=region(side ? 52:28,0), dark=region(side ? 28:52,0);
        std::cout<<"Gas emission "<<red<<" opposite "<<dark<<std::endl;
        require(red>2*open && dark<.75*open && region(40,1)<.7*open,"Stale gas or missing flame");
        emitted+=red;
    }
    // Look across the slices. Five pixels either side of centre lands
    // about halfway between Z samples at the middle of the 32 cm slab.
    f.eye={2,0,.75f};
    f.target={0,0,.75f};
    for (size_t i=0;i<cells.size();++i)
        cells[i]={{2.f*float(i/(12*7)),0,0},4,0};
    s.draw(m,true);
    const double gain=(1-std::exp(-4*.32))/4;
    for (int x:{35,40,45}) {
        const double zOffset=(40-x)*2*std::tan(f.fov/2)/40;
        require(std::abs(region(x,0)-(4+20*zOffset)*gain)<.06,
                "Incorrect Z order or interpolation between gas slices");
    }
    return emitted;
}

void checkWorld(HMODULE dll,bool cpu) {
    Scene s(dll,cpu);
    auto& f=s.frame;
    f.samples=4;
    f.fov=.25f;
    f.instanceCount=f.meshCount=0;
    // Four cardinal bands, and a bright cap to catch a flipped latitude.
    std::array<api::Vec,32*16> texels;
    for (int y=0;y<16;++y) for (int x=0;x<32;++x) {
        constexpr api::Vec bands[]={{1,1,0},{0,0,3},{4,0,0},{0,2,0}};
        texels[32*y+x]=y<4 ? api::Vec{6,6,6} : y>=12 ? api::Vec{} : bands[((x+4)/8)%4];
    }
    f.world={texels.data(),32,16,123};
    const auto check=[&](api::Vec target,api::Vec expected,bool reuse=true) {
        f.eye={};
        f.target=target;
        const auto m=s.draw({},reuse);
        constexpr int pixels=s.size*s.size;
        require(std::abs(m.r/pixels-expected.x)<.02 && std::abs(m.g/pixels-expected.y)<.02 &&
                std::abs(m.b/pixels-expected.z)<.02,"World panorama direction or linear radiance");
    };
    check({1,0,0},{4,0,0},false);
    check({0,0,1},{0,2,0});
    check({-1,0,0},{1,1,0});
    check({0,0,-1},{0,0,3});
    check({.3f,1,0},{6,6,6});
    check({.3f,-1,0},{});
    texels.fill({.25f,.5f,1});
    ++f.world.contentKey;
    check({1,0,0},{.25f,.5f,1},false);
}

int main(int argc,char** argv) try {
    if (argc==2 && std::string_view(argv[1])=="options") {
        dve::player::CyclesOptions opt;
        require(opt.set("exr","shot-{frame}.exr") && opt.framePath(12)=="shot-0012.exr" &&
                opt.framePath(10000)=="shot-10000.exr" && !opt.set("exr","bad.png") &&
                !opt.set("exr","{frame}-{frame}.exr") && !opt.set("exr","{other}.exr"),"Film path");
        require(opt.set("passes","data,denoise,crypto") && !opt.set("passes","lighting,typo") &&
                opt.film.passes==(api::Data|api::Denoising|api::Mattes) && opt.set("passes","all") &&
                opt.film.passes==api::All && opt.set("passes","beauty") && !opt.film.passes &&
                opt.set("exr-precision","float") && !opt.set("exr-precision","8") && opt.film.fullFloat &&
                opt.set("film-transparent","on") && !opt.set("mist-depth","0"),"Film passes");
        require(opt.set("passes","groups,aov") && opt.film.passes==(api::Groups|api::MaterialAOVs) &&
                opt.set("shadow-catcher","Floor") && !opt.set("shadow-catcher",""),"Compositing groups");
        require(opt.set("rolling-shutter",".5") && opt.set("shutter","180") &&
                !opt.set("shutter","361") && !opt.set("shutter","-1") && !opt.set("rolling-shutter","nan") &&
                !opt.set("rolling-shutter","1.1") && opt.shutter.rolling==.5f && opt.shutter.angle==180,
                "Shutter validation");
        require(opt.set("fstop","1.4") && opt.set("focus","3.5") && opt.set("blades","7") &&
                opt.set("blade-rotation","-15") && opt.set("aperture-ratio","2"),"Physical lens settings");
        require(!opt.set("focus","nan") && !opt.set("focus","inf") && !opt.set("focus","-1") &&
                !opt.set("blades","2") && !opt.set("fstop","1.4mm") && !opt.set("aperture-ratio","0") &&
                opt.lens.focusMetres==3.5f && opt.lens.blades==7 && opt.lens.fStop==1.4f,"Lens validation");
        require(opt.set("samples","4096") && opt.set("bounces","12") && opt.set("min-samples","64") &&
                opt.set("adaptive","off") && opt.set("transmission","11") && opt.set("seed","5") &&
                opt.set("clamp-indirect","0") && opt.set("refractive-caustics","off"),"Transport controls");
        require(!opt.set("samples","0") && !opt.set("samples","1048577") && !opt.set("seed","-1") &&
                !opt.set("transmission","2.5") && !opt.set("adaptive","yes") && !opt.set("typo","1") &&
                !opt.transport.adaptive && !opt.transport.refractive && opt.transport.reflective &&
                opt.transport.transmission==11 && opt.samples==4096,"Transport validation");
        return 0;
    }
    require(argc==3,"Expected plugin path and cpu, oneapi or compare");
    const std::string_view device=argv[2];
    require(device=="cpu" || device=="oneapi" || device=="compare","Unsupported Cycles device");
    const auto path=std::filesystem::absolute(argv[1]);
    auto dll=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
        LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    require(dll,"Cannot load plugin and its dependencies");
    const auto particle=checkParticles(dll,device!="oneapi");
    const auto emission=checkGas(dll,device!="oneapi");
    checkWorld(dll,device!="oneapi");
    const auto motion=checkMotion(dll,device!="oneapi");
    const auto first=checkGlass(dll,device!="oneapi");
    if (device=="compare") {
        require(std::abs(checkParticles(dll,false)/particle-1)<.05,"CPU and oneAPI particles disagree");
        require(std::abs(checkGas(dll,false)/emission-1)<.08,"CPU and oneAPI gas emission disagree");
        checkWorld(dll,false);
        const auto gpu=checkMotion(dll,false);
        for (size_t i=0;i<motion.shots.size();++i) {
            const auto& a=motion.shots[i];
            const auto& b=gpu.shots[i];
            require(std::abs(a.x-b.x)<.4 && std::abs(a.variance-b.variance)<3 &&
                    std::abs(a.energy/b.energy-1)<.04 && std::abs(a.shear-b.shear)<.1,
                    "CPU and oneAPI shutter footprints differ");
        }
        const auto other=checkGlass(dll,false);
        const auto close=[](double a,double b) {
            require(std::abs(a-b)<.03*std::max(a,b),"CPU and oneAPI differ by more than 3 percent");
        };
        for (size_t i=0;i<first.images.size();++i) {
            const auto& a=first.images[i];
            const auto& b=other.images[i];
            close(a.r,b.r); close(a.g,b.g); close(a.b,b.b);
            close(a.xx/a.g,b.xx/b.g); close(a.yy/a.g,b.yy/b.g);
        }
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<std::endl;
    return 1;
}
