#include "dve/player/vulkan_player_renderer.hpp"
#include <iostream>
#include <stdexcept>
#include <string>

// Alternate primary colours across discontinuous camera moves and output resizes.
// An empty scene isolates reconstruction from geometry, lighting and motion noise.
int main() try {
    using namespace dve::player;
    VulkanPlayerRendererOptions options;
    options.xess="quality";
    options.skyGradient=false;
    options.captureFrames=true;
    options.overlapFrames=true;
    std::string error;
    auto renderer=make_vulkan_player_renderer(options,&error);
    if (!renderer) throw std::runtime_error(error);
    PlayerRenderView view{};
    view.camera.up={0,1,0};
    view.camera.verticalFieldOfViewRadians=.9F;
    view.camera.nearPlane=.05F;
    view.camera.farPlane=100.F;
    const auto check=[&](unsigned width,unsigned height,int channel) {
        view.camera.position={0,0,0};
        view.camera.target=channel==0 ? dve::Float3{0,0,-1} : dve::Float3{1,0,0};
        view.environment.skyColor={.01F,.01F,.01F};
        if (channel==0) view.environment.skyColor.x=.9F;
        if (channel==1) view.environment.skyColor.y=.9F;
        if (channel==2) view.environment.skyColor.z=.9F;
        if (!renderer->resize(width,height,&error)) throw std::runtime_error(error);
        for (int i=0;i<2;++i) {
            if (!renderer->render(view,&error) || !renderer->present(&error))
                throw std::runtime_error(error);
            const auto* frame=renderer->readback();
            if (!frame || frame->width!=width || frame->height!=height ||
                frame->pixels.size()!=4ULL*width*height) throw std::runtime_error("XeSS capture size");
            for (unsigned y : {height/4,height/2,3*height/4})
                for (unsigned x : {width/4,width/2,3*width/4}) {
                    const auto* pixel=frame->pixels.data()+4*(width*y+x);
                    for (int c=0;c<3;++c)
                        if (c!=channel && int(pixel[channel])<int(pixel[c])+50)
                            throw std::runtime_error("Stale XeSS colour after resize or camera cut");
                }
        }
    };
    check(640,360,0);
    check(640,360,1);
    check(480,320,2);
    check(640,360,0);
    std::cout<<"XeSS camera cut and resize checks passed\n";
    return 0;
} catch (const std::exception& ex) {
    std::cerr<<ex.what()<<'\n';
    return 1;
}
