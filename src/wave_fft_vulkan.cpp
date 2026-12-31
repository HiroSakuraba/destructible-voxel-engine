#include "dve/wave_optics.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include <complex>
#include <cstddef>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <numbers>
#include <stdexcept>

namespace dve::optics {
namespace {
using namespace rhi;
class GpuFourier final : public Fourier {
    VulkanDevice device;
    BindGroupLayoutHandle layout;
    ComputePipelineHandle pipe;
    BufferHandle buffers[2]{};
    BindGroupHandle groups[2]{};
    std::vector<std::complex<float>> staging;
    std::string error;
    void check(bool ok) {
        if (!ok) throw std::runtime_error("Vulkan FFT unavailable or dispatch failed. "+error);
    }
    void release() {
        for (auto& g:groups) if (g) {device.destroy_bind_group(g,nullptr);g={};}
        for (auto& b:buffers) if (b) {device.destroy_buffer(b,nullptr);b={};}
    }
    void allocate(size_t count) {
        if (staging.size()==count && groups[1]) return;
        release();
        staging.resize(count);
        const auto bytes=count*sizeof(staging[0]);
        for (auto& b:buffers) {
            b=device.create_buffer({bytes,BufferUsage::Storage|BufferUsage::CopyDestination|BufferUsage::CopySource,
                MemoryDomain::Upload,"Wave FFT",ResourceState::ShaderRead},&error);
            check(bool(b));
        }
        for (int k=0;k<2;++k) {
            BindGroupDesc d;
            d.layout=layout;
            d.entries={{0,buffers[k],{},0,bytes,{}},{1,buffers[1-k],{},0,bytes,{}}};
            groups[k]=device.create_bind_group(d,&error);
            check(bool(groups[k]));
        }
    }
public:
    GpuFourier() {
        check(device.status()==DeviceStatus::Ready);
        BindGroupLayoutDesc desc;
        desc.bindings={{0,BindingType::StorageBufferReadOnly,ShaderStage::Compute},
                       {1,BindingType::StorageBufferReadWrite,ShaderStage::Compute}};
        layout=device.create_bind_group_layout(desc,&error);
        check(bool(layout));
        ComputePipelineDesc pd;
        std::ifstream f(DVE_WAVE_SPV,std::ios::binary|std::ios::ate);
        if (!f || f.tellg()<=0) throw std::runtime_error("Missing wave_fft.spv");
        pd.bytecode.resize(size_t(f.tellg()));
        f.seekg(0);
        check(bool(f.read(reinterpret_cast<char*>(pd.bytecode.data()),pd.bytecode.size())));
        pd.threadsX=256; pd.threadsY=pd.threadsZ=1;
        pd.bindGroupLayouts={layout};
        pipe=device.create_compute_pipeline(pd,&error);
        check(bool(pipe));
    }
    ~GpuFourier() override {
        release();
        device.destroy_compute_pipeline(pipe,nullptr);
        device.destroy_bind_group_layout(layout,nullptr);
    }
    void transform(std::span<Complex> values,unsigned n,bool inverse) override {
        check_grid(n,values.size());
        const unsigned offset=1+n/2;
        allocate(values.size()+offset);
        for (unsigned i=0;i<n/2;++i)
            staging[i+1]=std::complex<float>(std::polar(1.,2*std::numbers::pi*i/n));
        staging[0]={float(n),inverse?1.F:-1.F};
        for (size_t i=0;i<values.size();++i) staging[i+offset]=std::complex<float>(values[i]);
        check(device.write_buffer(buffers[0],0,std::as_bytes(std::span(staging)),&error));
        const auto cmd=device.begin_commands(QueueKind::Compute,"FFT rows and columns",&error);
        check(bool(cmd));
        for (int k=0;k<2;++k) {
            const auto dst=buffers[1-k];
            check(device.transition_buffer(cmd,dst,ResourceState::ShaderRead,ResourceState::ShaderWrite,&error));
            check(device.bind_compute_bind_group(cmd,0,groups[k],&error));
            check(device.dispatch(cmd,pipe,n,1,1,&error));
            check(device.transition_buffer(cmd,dst,ResourceState::ShaderWrite,ResourceState::ShaderRead,&error));
        }
        const auto fence=device.submit(cmd,&error);
        check(fence && device.wait(fence,&error));
        check(device.read_buffer(buffers[0],0,std::as_writable_bytes(std::span(staging)),&error));
        for (size_t i=0;i<values.size();++i) values[i]=staging[i+offset];
    }
};
}
std::unique_ptr<Fourier> vulkan_fourier() { return std::make_unique<GpuFourier>(); }
}
