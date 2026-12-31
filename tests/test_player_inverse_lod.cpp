#include "dve_test_skip.hpp"
#include "dve/player/vulkan_player_renderer.hpp"
#include "dve/voxel_object.hpp"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <span>
#include <string>

int main() try {
    using namespace dve;
    using namespace dve::player;
    VulkanPlayerRendererOptions options;
    options.inverseVoxelPixels=2;
    std::string error;
    auto gpu=make_vulkan_player_renderer(options,&error);
    if (!gpu) {
        if (std::getenv("DVE_REQUIRE_VULKAN")) throw std::runtime_error(error);
        return testing::skip("Vulkan unavailable: "+error);
    }
    if (!gpu->resize(192,128,&error)) throw std::runtime_error(error);
    VoxelObject cable{1};
    for (int x=-12;x<12;++x) (void)cable.set_voxel({x,0,0},1);
    GameRenderObject obj;
    obj.id=1; obj.kind=GameGeometryKind::Voxel;
    obj.voxels=&cable; obj.voxelSizeMeters=.1F;
    PlayerRenderView view;
    view.objects=std::span(&obj,1);
    view.camera.target={0,0,0};
    auto frame=[&](float z,bool coarse,unsigned rebuilt) {
        view.camera.position={0,0,z};
        if (!gpu->render(view,&error) || !gpu->present(&error)) throw std::runtime_error(error);
        const auto stats=gpu->last_stats();
        std::cout<<"z "<<z<<" proxies "<<stats.voxelLodInstances<<" refits "<<stats.voxelLodBricks<<'\n';
        if (stats.voxelLodInstances!=unsigned(coarse) || stats.voxelLodBricks!=rebuilt)
            throw std::runtime_error("Unexpected proxy selection or dirty region");
    };
    frame(9,true,4);
    frame(6.6F,true,0);
    (void)cable.set_voxel({0,0,0},0);
    (void)cable.set_voxel({1,0,0},0);
    frame(9,true,3);
    frame(5,false,0);
    frame(6.6F,false,0);
    view.voxelLodOtherEye=view.camera;
    view.voxelLodOtherEye->position={.064F,0,1};
    frame(9,false,0);
    view.voxelLodOtherEye->position={.064F,0,9};
    frame(9,true,4);
    frame(1,false,0);
    return 0;
} catch (const std::exception& ex) {
    std::cerr<<ex.what()<<'\n';
    return 1;
}
