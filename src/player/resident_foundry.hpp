#pragma once
#include "dve/rtp_resident.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include "rtp_volume_pass.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cmath>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace dve::player {
// Simulation and consumption are ordered by storage barriers on the same
// graphics queue. The only host writes are settings, solids and CPU-mode inputs.
class ResidentFoundry {
    using V=std::array<float,4>;
    using U=std::array<unsigned,4>;
    using S=rhi::ResourceState;
    using B=rhi::BufferHandle;
    struct Params { U dims{}; V data[8]{}; };
    struct Compose { U dims{}; std::array<float,16> matrix{}; V eye{},screen{},smoke{},sun{}; U config{},offset{}; };
    enum Kind { Gas, Water, Spray, Assemble };
    struct Kernel {rhi::BindGroupLayoutHandle layout{};rhi::ComputePipelineHandle pipeline{};};
    struct Binding { B cb{};rhi::BindGroupHandle group{}; };
    struct Slot {
        B input{};
        size_t capacity{};
        B bound{};
        std::array<Binding,64> bindings{};
    };
    std::array<Slot,3> slots_{};
    rhi::VulkanDevice* device_{};
    Kernel kernels_[4]{};
    B data_[3]{};
    size_t bytes_[3]{};
    unsigned waterStep_{};
    double last_{};
    bool hot_{};
    std::vector<unsigned> source_;
    unsigned count_{},tiles_{},tileWords_{},slotsCount_{},cpuCount_{},root_{};
    bool liquid_{},cpuLiquid_{};
    void drop(Slot& slot) {
        std::string ignored;
        for(auto& b:slot.bindings){
            if(b.group)(void)device_->destroy_bind_group(b.group,&ignored);
            if(b.cb)(void)device_->destroy_buffer(b.cb,&ignored);
        }
        if(slot.input)(void)device_->destroy_buffer(slot.input,&ignored);
        slot={};
    }
    bool init(rhi::VulkanDevice& dev,const rtp::ResidentInputs& gpu,unsigned n,std::string* err) {
        device_=&dev;
        using namespace rhi;
        bytes_[0]=(14ULL*n+1)*16;bytes_[1]=2048*64+(24*25*24*67+1+2048)*4;bytes_[2]=2145*48;
        const char* files[]={"foundry_gas.spv","foundry_liquid.spv","foundry_particles.spv","foundry_compose.spv"};
        for(unsigned k=0;k<4;k++){
            auto& kernel=kernels_[k];
            if(k<3){
                data_[k]=dev.create_buffer({bytes_[k],BufferUsage::Storage,MemoryDomain::DeviceLocal,
                    files[k],S::ShaderWrite},err);
                if(!data_[k]){release();return false;};
            }
            std::ifstream file(gpu.shaders/files[k],std::ios::binary|std::ios::ate);
            if(!file || file.tellg()<=0){if(err)*err=std::string("Missing Foundry shader ")+files[k];release();return false;}
            ComputePipelineDesc pd;
            pd.bytecode.resize(size_t(file.tellg()));file.seekg(0);
            if(!file.read(reinterpret_cast<char*>(pd.bytecode.data()),pd.bytecode.size())){release();return false;};
            BindGroupLayoutDesc desc;
            desc.bindings={{0,BindingType::UniformBuffer,ShaderStage::Compute},
                           {1,BindingType::StorageBufferReadWrite,ShaderStage::Compute}};
            if(k==Assemble) for(unsigned i=2;i<6;i++)
                desc.bindings.push_back({i,i==5?BindingType::StorageBufferReadOnly:BindingType::StorageBufferReadWrite,ShaderStage::Compute});
            kernel.layout=dev.create_bind_group_layout(desc,err);
            if(!kernel.layout){release();return false;};
            pd.threadsX=64;pd.threadsY=pd.threadsZ=1;
            pd.bindGroupLayouts={kernel.layout}; pd.debugName=files[k];
            kernel.pipeline=dev.create_compute_pipeline(pd,err);
            if(!kernel.pipeline){release();return false;};
        }
        return true;
    }
public:
    void release(){
        if(!device_)return;
        std::string ignored;
        for(auto& slot:slots_)drop(slot);
        for(auto& k:kernels_){
            if(k.pipeline)(void)device_->destroy_compute_pipeline(k.pipeline,&ignored);
            if(k.layout)(void)device_->destroy_bind_group_layout(k.layout,&ignored);
            k={};
        }
        for(auto& b:data_) {if(b)(void)device_->destroy_buffer(b,&ignored);b={};}
        device_=nullptr;waterStep_=0;hot_=false;last_=0;
    }
    size_t prepare(const rtp::RtpVolumeView& v,unsigned w,unsigned h,RtpVolumeConstants& c,bool photons){
        const auto& g=*v.resident;
        count_=v.gridX*v.gridY*v.gridZ;
        if(g.gas)source_=g.solid;
        else pack_rtp_volume_cells(v,source_);
        auto push=[&](float f){source_.push_back(std::bit_cast<unsigned>(f));};
        for(const auto& p:v.particles){
            for(float f:p.center)push(f);
            push(p.radius);
            for(float f:p.tail)push(f);
            push(p.opacity);
            for(float f:p.color)push(f);
            push(p.emission);source_.push_back(unsigned(p.kind));
        }
        liquid_=g.liquid && (g.mask&8);
        cpuLiquid_=!liquid_ && std::any_of(v.particles.begin(),v.particles.end(),
            [](const rtp::LitParticle& p){return p.kind==rtp::ParticleKind::Liquid;});
        cpuCount_=unsigned(v.particles.size());
        slotsCount_=cpuCount_+(g.motion?2145:0)+(liquid_?2048:0);
        tiles_=((w+15)/16)*((h+15)/16);
        const unsigned words=(slotsCount_+31)/32;
        tileWords_=tiles_*(words+(words+31)/32);
        c.tiles={2*count_,(w+15)/16,2*count_+tileWords_,slotsCount_?0x80000000U|slotsCount_:0U};
        root_=c.tiles[2]+35*slotsCount_+1;
        if(c.integration[0]){
            c.integration[0]=root_;
            root_+=((v.gridX+3)/4)*((v.gridY+3)/4)*((v.gridZ+3)/4);
        }
        const unsigned end=root_+(photons?4097+32*512-8:0);
        if(photons) {
            c.photons={2,root_,end,v.photons.bounces};
            c.optics={v.photons.index,v.photons.fog,0,1};
        }
        return size_t(end)*4;
    }
    bool record(rhi::VulkanDevice& dev,rhi::CommandListHandle cmd,size_t index,
                B target,size_t size,const rtp::RtpVolumeView& v,const RtpVolumeConstants& c,
                const std::array<float,16>& matrix,unsigned width,unsigned height,std::string* error) {
        using namespace rhi;
        const auto& gpu=*v.resident;
        unsigned x=v.gridX,y=v.gridY,z=v.gridZ;
        const unsigned n=(x+1)*(y+1)*(z+1);
        if(device_ && bytes_[0]!=(14ULL*n+1)*16){dev.before_reuse();release();}
        if(!device_ && !init(dev,gpu,n,error))return false;
        auto& slot=slots_[index];
        const size_t inputBytes=source_.size()*4;
        if(slot.bound!=target || slot.capacity<inputBytes){
            if(slot.input){dev.before_reuse();drop(slot);}
            slot.capacity=inputBytes+2145*52;
            slot.input=dev.create_buffer({slot.capacity,BufferUsage::Storage,MemoryDomain::Upload,
                "Foundry boundaries",S::ShaderRead},error);
            if(!slot.input)return false;
            slot.bound=target;
        }
        if(!dev.write_buffer(slot.input,0,std::as_bytes(std::span(source_)),error))return false;
        if(!dev.transition_buffer(cmd,target,S::ShaderRead,S::ShaderWrite,error))return false;
        auto barrier=[&](B b){return dev.transition_buffer(cmd,b,S::ShaderWrite,S::ShaderWrite,error);};
        std::array<bool,64> written{};
        auto run=[&](Kind kind,unsigned pass,unsigned count,auto params,unsigned id) {
            if(!count)return true;
            if(!kernels_[kind].pipeline || !kernels_[kind].layout){
                if(error)*error="Foundry kernel not initialized";return false;}
            auto& b=slot.bindings.at(id);
            const auto& kernel=kernels_[kind];
            const bool compose=kind==Assemble;
            const B output=compose?target:data_[kind];
            if(!b.group){
                b.cb=dev.create_buffer({sizeof(params),BufferUsage::Constant,MemoryDomain::Upload,
                    "Foundry dispatch",S::ShaderRead},error);
                if(!b.cb)return false;
                BindGroupDesc gd;gd.layout=kernel.layout;
                gd.entries={{0,b.cb,{},0,sizeof(params),{}},{1,output,{},0,compose?size:bytes_[kind],{}}};
                if(compose){
                    for(unsigned j=0;j<3;j++)gd.entries.push_back({2+j,data_[j],{},0,bytes_[j],{}});
                    gd.entries.push_back({5,slot.input,{},0,slot.capacity,{}});
                }
                b.group=dev.create_bind_group(gd,error);
                if(!b.group){std::string ignored;(void)dev.destroy_buffer(b.cb,&ignored);b.cb={};return false;}
            }
            if(!written[id]){
                params.dims[3]=pass;
                if(!dev.write_buffer(b.cb,0,std::as_bytes(std::span(&params,1)),error))return false;
                written[id]=true;
            }
            return dev.bind_compute_bind_group(cmd,0,b.group,error) &&
                dev.dispatch(cmd,kernel.pipeline,(count+63)/64,1,1,error) && barrier(output);
        };
        const float dt=std::clamp(gpu.dt,.001F,1.F/30.F);
        Compose m;
        m.dims={x,y,z,0};m.matrix=matrix;
        m.eye=c.cameraPosition;
        m.eye[3]=.5F*height*std::sqrt(matrix[1]*matrix[1]+matrix[5]*matrix[5]+matrix[9]*matrix[9]);
        m.screen={float(width),float(height),dt,float(gpu.seconds)};
        m.config={unsigned(gpu.gas)+2*unsigned(gpu.motion)+4*unsigned(liquid_)+8*unsigned(c.photons[0]!=0)+16*unsigned(cpuLiquid_),
                  cpuCount_,slotsCount_,tiles_};
        m.offset={2*count_,c.tiles[2],c.tiles[2]+16*slotsCount_,root_};
        const auto& cfg=gpu.grid;
        m.smoke={cfg.cellSize,gpu.radius,gpu.turbulence,v.smokeExtinction};
        m.sun=c.sunDirection;m.sun[3]=v.flameExtinction;
        auto assemble=[&](unsigned pass,unsigned groups){return run(Assemble,pass,groups,m,33+pass);};
        if(gpu.seconds<last_){waterStep_=0;hot_=false;}
        if(gpu.gas){
            if(!hot_ && (!assemble(0,n)||!barrier(data_[Gas])))return false;
            // Keep distinct constant buffers for warm and live dispatches:
            // commands recorded here all execute after the final host write.
            const bool realtime=v.quality==rtp::LabQuality::Realtime;
            const unsigned sweeps=realtime ? (x>40?96U:64U) : (x>40?340U:220U);
            for(unsigned t=hot_?30:0;t<=30;t++){
                const bool warm=t<30;
                const unsigned base=warm?42:0, feedBase=warm?54:33;
                const float stepDt=warm?1.F/30.F:dt;
                Compose feed=m;
                feed.screen[2]=stepDt;
                Params p{{x,y,z,0}};
                p.data[0]={cfg.cellSize,stepDt,float(cfg.traceOrder),x>40?1.90F:1.86F};
                p.data[1]={cfg.ambientKelvin,cfg.ignitionTemperature,cfg.airFuelRatio,cfg.burnRate};
                p.data[2]={cfg.heatRelease,(cfg.maximumFlameKelvin-cfg.ambientKelvin)*.001F,cfg.gasExpansion,cfg.maximumExpansionRate};
                p.data[3]={cfg.smokeYield,cfg.flameYield,cfg.sootOxidation,cfg.radiativeCooling};
                p.data[4]={std::exp(-stepDt*cfg.densityDissipation),std::exp(-stepDt*cfg.temperatureDissipation),
                       std::exp(-stepDt*cfg.fuelDissipation),std::exp(-stepDt*cfg.flameDissipation)};
                p.data[5]={std::exp(-stepDt*cfg.productsDissipation),cfg.temperatureBuoyancy,cfg.smokeWeight,cfg.vorticityConfinement};
                auto gasPass=[&](unsigned i){return run(Gas,i,(i==8||i==9)?count_/2:n,p,base+i);};
                if(!run(Assemble,1,count_,feed,feedBase+1)||!barrier(data_[Gas])||
                   !run(Assemble,8,n,feed,feedBase+8)||!barrier(data_[Gas]))return false;
                for(unsigned j=0;j<=7;j++)if(!gasPass(j))return false;
                for(unsigned j=0;j<sweeps;j++)if(!gasPass(8)||!gasPass(9))return false;
                if(!gasPass(10)||!gasPass(11)||!run(Assemble,7,1,feed,feedBase+7)||!barrier(data_[Gas]))return false;
            }
            hot_=true;
        }
        if(liquid_){
            Params w{};
            w.dims[1]=1; // compact occupied cells on the resident path
            for(unsigned i=0;i<32;i++)w.data[i/4][i%4]=std::bit_cast<float>(gpu.apron[i]);
            const auto elapsed=std::clamp(gpu.seconds-last_,0.,.1);
            const unsigned steps=waterStep_?unsigned(elapsed*120.+1.e-5):1;
            last_=gpu.seconds-(waterStep_?elapsed-steps/120.:0.);
            auto liquidPass=[&](unsigned j){
                if(!run(Water,j,j==1?24*25*24*66:2048,w,12+j))return false;
                return j!=2 || run(Water,9,24*25*24,w,63);
            };
            for(unsigned t=0;t<steps;t++){
                w.dims[0]=waterStep_++;
                if(!run(Water,8,2048,w,20+t)||!liquidPass(0))return false;
                for(unsigned j=0;j<4;j++)for(unsigned pass=1;pass<=5;pass++)if(!liquidPass(pass))return false;
                for(unsigned j:{1,2,6,7})if(!liquidPass(j))return false;
            }
        } else last_=gpu.seconds;
        if(gpu.motion){
            Params p{{(liquid_||cpuLiquid_)?gpu.mask&~8U:gpu.mask,0,0,0}}; // CPU liquid replaces analytic spray too
            p.data[0][0]=float(std::fmod(gpu.seconds,3600.));
            if(!run(Spray,0,1350,p,32))return false;
        }
        if(!assemble(2,std::max(count_,tileWords_))||!assemble(3,slotsCount_)||!assemble(4,slotsCount_))return false;
        // Slot 42 belongs to the warm gas solve. Keep a separate constant buffer.
        if(c.integration[0] && !run(Assemble,9,root_-c.integration[0],m,54))return false;
        if(c.photons[0] && (!assemble(5,4096)||!assemble(6,1023)))return false;
        for(auto b:data_)if(!barrier(b))return false;
        return dev.transition_buffer(cmd,target,S::ShaderWrite,S::ShaderRead,error);
    }
};
}
