#include "dve/rhi/vulkan_device.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "dve/inverse_lod.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dve::rhi;
using dve::render::PolygonTextureMip;
struct Score { double loss{}; long long drift{}; int swing{}; };
Score score(const PolygonTextureMip& parent,const PolygonTextureMip& mip) {
    Score s;
    int phases[4]{};
    for (unsigned y=0;y<parent.height;++y) for (unsigned x=0;x<parent.width;++x) {
        const unsigned i=x/2,j=y/2;
        const unsigned u=x==0?0:std::min((x-1)/2+(x%2),mip.width-1);
        const unsigned v=y==0?0:std::min((y-1)/2+(y%2),mip.height-1);
        const auto at=[&](unsigned a,unsigned b){return mip.rgba8[(b*mip.width+a)*4+3];};
        const int value=9*at(i,j)+3*at(i,v)+3*at(u,j)+at(u,v);
        const int target=parent.rgba8[(y*parent.width+x)*4+3];
        const int d=value-target*16;
        s.loss+=d*d;
        phases[(x&1)+2*(y&1)]+=int(value>=2040);
        s.drift+=int(value>=2040)-int(target>=128);
    }
    const auto range=std::minmax_element(phases,phases+4);
    s.swing=*range.second-*range.first;
    return s;
}
}

void gpu_fit_levels(dve::render::PolygonTextureMipChain& chain) {
    VulkanDevice device;
    std::string error;
    auto require=[&](bool ok){if (!ok) throw std::runtime_error("Inverse Vulkan fit failed "+error);};
    require(device.status()==DeviceStatus::Ready);
    BindGroupLayoutDesc ld;
    ld.bindings={{0,BindingType::StorageBufferReadOnly,ShaderStage::Compute},
                 {1,BindingType::StorageBufferReadWrite,ShaderStage::Compute}};
    const auto layout=device.create_bind_group_layout(ld,&error);
    require(bool(layout));
    ComputePipelineDesc pd;
    std::ifstream shader(DVE_ALPHA_SPV,std::ios::binary|std::ios::ate);
    require(shader && shader.tellg()>0);
    pd.bytecode.resize(std::size_t(shader.tellg()));
    shader.seekg(0);
    require(bool(shader.read(reinterpret_cast<char*>(pd.bytecode.data()),pd.bytecode.size())));
    pd.threadsX=pd.threadsY=16;
    pd.bindGroupLayouts={layout};
    const auto pipe=device.create_compute_pipeline(pd,&error);
    require(bool(pipe));
    unsigned dispatched=0,accepted=0;
    for (auto level=chain.levels.size();level>1;--level) {
        const auto& fine=chain.levels[level-2];
        auto& mip=chain.levels[level-1];
        const auto count=std::size_t(mip.width)*mip.height;
        if (count<4096 || fine.width!=2*mip.width || fine.height!=2*mip.height) {
            dve::fit_lod_alpha(fine.rgba8,fine.width,fine.height,mip.rgba8);
            continue;
        }
        std::vector<unsigned> src{mip.width,mip.height},out(count);
        src.reserve(2+5*count);
        auto append=[&](const auto& pixels) {
            for (std::size_t i=3;i<pixels.size();i+=4) src.push_back(pixels[i]);
        };
        append(mip.rgba8); append(fine.rgba8);
        auto make=[&](std::size_t bytes) {
            return device.create_buffer({bytes,BufferUsage::Storage|BufferUsage::CopyDestination|BufferUsage::CopySource,
                MemoryDomain::Upload,"inverse alpha",ResourceState::ShaderRead},&error);
        };
        const auto a=make(src.size()*4),b=make(count*4);
        require(a && b && device.write_buffer(a,0,std::as_bytes(std::span(src)),&error));
        BindGroupDesc gd;
        gd.layout=layout;
        gd.entries={{0,a,{},0,src.size()*4,{}},{1,b,{},0,count*4,{}}};
        const auto group=device.create_bind_group(gd,&error);
        require(bool(group));
        const auto cmd=device.begin_commands(QueueKind::Compute,"inverse alpha",&error);
        require(cmd &&
                device.transition_buffer(cmd,b,ResourceState::ShaderRead,ResourceState::ShaderWrite,&error) &&
                device.bind_compute_bind_group(cmd,0,group,&error) &&
                device.dispatch(cmd,pipe,(mip.width+7)/8,(mip.height+7)/8,1,&error) &&
                device.transition_buffer(cmd,b,ResourceState::ShaderWrite,ResourceState::ShaderRead,&error));
        const auto fence=device.submit(cmd,&error);
        require(fence && device.wait(fence,&error));
        require(device.read_buffer(b,0,std::as_writable_bytes(std::span(out)),&error));
        require(device.destroy_bind_group(group,&error) && device.destroy_buffer(a,&error) && device.destroy_buffer(b,&error));
        ++dispatched;
        auto trial=mip;
        for (std::size_t i=0;i<count;++i) trial.rgba8[4*i+3]=std::uint8_t(out[i]);
        const auto before=score(fine,mip),after=score(fine,trial);
        if (after.loss<before.loss && after.swing<=before.swing && std::abs(after.drift)<=std::abs(before.drift)) {
            ++accepted;
            mip=std::move(trial);
        } // Otherwise retain the area-filtered level.
    }
    require(device.destroy_compute_pipeline(pipe,&error) && device.destroy_bind_group_layout(layout,&error));
    std::cout<<"Vulkan alpha levels "<<dispatched<<", accepted "<<accepted<<'\n';
}
