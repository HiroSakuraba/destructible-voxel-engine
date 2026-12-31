#include "dve/inverse_lod.hpp"
#include "dve/inverse_voxel_lod.hpp"
#include "dve/render/texture_residency.hpp"
#include "dve/render/mesh_rhi_mirror.hpp"
#include "dve/render/voxel_surface_mesher.hpp"
#include "dve/rhi/null_device.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <cstddef>
#include <string>

int main() try {
    using namespace dve;
    const auto check=[](bool ok,const char* why) { if (!ok) throw std::runtime_error(why); };
    PolygonImage image;
    image.width=128; image.height=16;
    image.rgba8.assign(128*16*4,75);
    for (unsigned y=0;y<16;++y) for (unsigned x=0;x<128;++x)
        image.rgba8[(128*y+x)*4+3]=(x<112 && (x%16>=3 && x%16<13 && y>=3 && y<13)) ? 255 : 0;
    const auto base=render::generate_texture_mips(image);
    auto level=base.levels[1];
    const auto fit=fit_lod_alpha(image.rgba8,128,16,level.rgba8,8);
    std::cout<<"Atlas RMSE "<<std::sqrt(fit.before)<<" -> "<<std::sqrt(fit.after)<<'\n';
    check(fit.after<fit.before && fit.improvedViews==7,"independent views");
    auto blurred=base.levels[1];
    for (std::size_t i=3;i<blurred.rgba8.size();i+=4) blurred.rgba8[i]/=2;
    const auto restored=fit_lod_alpha(image.rgba8,128,16,blurred.rgba8,8);
    check(restored.after<restored.before && restored.improvedViews==7,"restore seven views");
    for (unsigned i=0;i<64*8;++i) {
        check(level.rgba8[4*i]==75,"changed color");
        if ((i%64)>=56) check(level.rgba8[4*i+3]==0,"bleed into empty view");
    }
    auto opacity=render::generate_semantic_texture_mips(image,render::TextureSemantic::Opacity);
    check(opacity.levels.front().rgba8==image.rgba8 && opacity.levels.back().rgba8.size()==4,"chain");
    check(opacity.levels[1].rgba8!=base.levels[1].rgba8,"opacity fitter bypassed");
    // This oblique pattern has lower error after sharpening but more cutoff flicker.
    for (unsigned y=0;y<16;++y) for (unsigned x=0;x<128;++x)
        image.rgba8[(128*y+x)*4+3]=(x<112 && ((x%16+y/4)%7<3)) ? 255 : 0;
    auto stripes=render::generate_texture_mips(image).levels[1];
    const auto stable=fit_lod_alpha(image.rgba8,128,16,stripes.rgba8,8);
    check(stable.improvedViews==0,"unstable stripe fit accepted");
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
    check(sparse.selected==4 && !sparse.missingAfter,"diagonal silhouette");
    for (Int3 p:{Int3{6,6,0},{6,-6,0},{6,0,6},{6,0,-6},{0,6,6},{0,6,-6}})
        (void)isolated.object.set_voxel(p,2);
    const auto reduced=fit_voxel_lod(isolated);
    check(reduced.selected<reduced.candidates && !reduced.missingAfter,"projection redundancy");
    render::SurfaceBrickCache surfaces;
    render::VoxelSurfaceMeshOptions opts;
    opts.cache=&surfaces;
    CookedPolygonAsset first,next,reference;
    std::string error;
    check(render::build_voxel_surface_mesh(cable.object,{},opts,first,nullptr,&error),"first mesh");
    (void)cable.object.set_voxel({0,-1,2},5);
    check(render::build_voxel_surface_mesh(cable.object,{},opts,next,nullptr,&error),"patch");
    check(surfaces.rebuilt==1,"unaffected bricks remeshed");
    opts.cache=nullptr;
    check(render::build_voxel_surface_mesh(cable.object,{},opts,reference,nullptr,&error) &&
          reference.contentHash==next.contentHash,"stale mesh");
    rhi::NullDevice device;
    render::MeshRhiMirror mirror(device),whole(device);
    check(mirror.upload(first,&error) && whole.upload(next,&error),"publish");
    const auto initial=mirror.stats().uploadedBytes;
    check(mirror.upload(next,&error,&first) && mirror.readback_matches(reference,&error),"patch bytes");
    const auto bytes=mirror.stats().uploadedBytes-initial;
    std::cout<<"Mesh patch "<<bytes<<" / "<<whole.stats().uploadedBytes<<" bytes"<<std::endl;
    check(bytes<whole.stats().uploadedBytes,"no transfer saved");
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
