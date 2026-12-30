#include "dve/inverse_lod.hpp"
#include "dve/inverse_voxel_lod.hpp"
#include "dve/render/texture_residency.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

int main() try {
    using namespace dve;
    const auto check=[](bool ok,const char* why) { if (!ok) throw std::runtime_error(why); };
    PolygonImage image;
    image.width=128; image.height=16;
    image.rgba8.assign(128*16*4,75);
    for (unsigned y=0;y<16;++y) for (unsigned x=0;x<128;++x)
        image.rgba8[(128*y+x)*4+3]=(x<112 && ((x%16+y/4)%7<3)) ? 255 : 0;
    const auto base=render::generate_texture_mips(image);
    auto level=base.levels[1];
    const auto fit=fit_lod_alpha(image.rgba8,128,16,level.rgba8,8);
    std::cout<<"Atlas RMSE "<<std::sqrt(fit.before)<<" -> "<<std::sqrt(fit.after)<<'\n';
    check(fit.after<fit.before && fit.improvedViews==7,"seven independent views");
    for (unsigned i=0;i<64*8;++i) {
        check(level.rgba8[4*i]==75,"changed color");
        if ((i%64)>=56) check(level.rgba8[4*i+3]==0,"bleed into empty view");
    }
    auto opacity=render::generate_semantic_texture_mips(image,render::TextureSemantic::Opacity);
    check(opacity.levels.front().rgba8==image.rgba8 && opacity.levels.back().rgba8.size()==4,"chain");
    check(opacity.levels[1].rgba8!=base.levels[1].rgba8,"opacity fitter bypassed");
    CookedVoxelAsset cable;
    cable.voxelSizeMeters=.125F;
    cable.voxelScale={2,1,1};
    for (int x=-35;x<=35;++x) (void)cable.object.set_voxel({x,-1,2},3);
    const auto revision=cable.object.revision();
    VisualVoxelCache cache;
    check(cache.update(cable.object)==10 && cache.update(cable.object)==0,"brick cache reuse");
    for (int x=-18;x<=17;++x) check(cache.proxy().material_at({x,-1,1})==3,"runtime cable");
    const auto lod=fit_voxel_lod(cable);
    check(cable.object.revision()==revision && lod.proxy.voxelSizeMeters==.25F &&
          lod.proxy.voxelScale.x==2,"source or pitch");
    check(lod.majority==0 && lod.missingBefore>0 && !lod.missingAfter,"projected silhouette");
    for (int x=-18;x<=17;++x) check(lod.proxy.object.material_at({x,-1,1})==3,"broken cable");
    (void)cable.object.set_voxel({0,-1,2},0);
    (void)cable.object.set_voxel({1,-1,2},0);
    check(!fit_voxel_lod(cable).proxy.object.occupied_at({0,-1,1}),"rebake sealed gap");
    check(cache.update(cable.object)==3 && !cache.proxy().occupied_at({0,-1,1}),"incremental hole");
    for (int x=2;x<8;++x) (void)cable.object.set_voxel({x,-1,2},0);
    check(cache.update(cable.object)==3 && !cache.proxy().occupied_at({3,-1,1}),"deleted brick");
    for (int x=0;x<8;++x) (void)cable.object.set_voxel({x,-1,2},4);
    check(cache.update(cable.object)==3 && cache.proxy().material_at({3,-1,1})==4,"recreated brick");
    VisualVoxelCache fresh;
    fresh.update(cable.object);
    for (int x=-18;x<=17;++x)
        check(cache.proxy().material_at({x,-1,1})==fresh.proxy().material_at({x,-1,1}),"stale boundary");
    CookedVoxelAsset isolated;
    for (Int3 p: {Int3{0,0,0},{0,0,6},{6,0,0},{0,6,0}})
        (void)isolated.object.set_voxel(p,2);
    const auto sparse=fit_voxel_lod(isolated);
    check(sparse.selected==3 && !sparse.missingAfter,"projection redundancy");
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
