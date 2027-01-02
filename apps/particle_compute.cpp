// Persistent Vulkan compute passes for Foundry. Each submission includes
// transfers so benchmarks account for integration with the CPU volume view.
#include "particle_compute.hpp"
#include "dve/transform.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace dve::player {
namespace {
using Row=std::array<float,4>;
using namespace dve::rhi;
struct Params {
    unsigned x{},y{},z{},pass{};
    Row p[8]{};
};
struct Dispatch { unsigned pass, count; };
struct Kernel {
    VulkanDevice& device;
    BufferHandle data,upload,download;
    BindGroupLayoutHandle layout;
    ComputePipelineHandle pipeline;
    struct Pass { BufferHandle cb; BindGroupHandle group; };
    std::vector<Pass> passes;
    std::string error;
    size_t size{};
    void check(bool ok) { if(!ok) throw std::runtime_error("Foundry compute: "+error); }
    explicit Kernel(VulkanDevice& dev):device(dev) {}
    void init(const std::filesystem::path& path,size_t bytes,size_t transfer,unsigned count) {
        size=bytes;
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        if(!file || file.tellg()<=0) throw std::runtime_error("Missing shader "+path.string());
        ComputePipelineDesc pd;
        pd.bytecode.resize(size_t(file.tellg()));
        file.seekg(0);
        if(!file.read(reinterpret_cast<char*>(pd.bytecode.data()),pd.bytecode.size()))
            throw std::runtime_error("Could not read "+path.string());
        BindGroupLayoutDesc ld;
        ld.bindings={{0,BindingType::UniformBuffer,ShaderStage::Compute},
                     {1,BindingType::StorageBufferReadWrite,ShaderStage::Compute}};
        layout=device.create_bind_group_layout(ld,&error); check(bool(layout));
        pd.bindGroupLayouts={layout};
        pd.threadsX=64; pd.threadsY=pd.threadsZ=1;
        pd.debugName=path.filename().string();
        pipeline=device.create_compute_pipeline(pd,&error); check(bool(pipeline));
        data=device.create_buffer({bytes,BufferUsage::Storage|BufferUsage::CopyDestination|BufferUsage::CopySource,
            MemoryDomain::DeviceLocal,"Foundry state",ResourceState::CopyDestination},&error); check(bool(data));
        upload=device.create_buffer({transfer,BufferUsage::CopySource,MemoryDomain::Upload,
            "Foundry upload",ResourceState::CopySource},&error); check(bool(upload));
        download=device.create_buffer({transfer,BufferUsage::CopyDestination,MemoryDomain::Readback,
            "Foundry results",ResourceState::CopyDestination},&error); check(bool(download));
        passes.resize(count);
        for(auto& p:passes) {
            p.cb=device.create_buffer({sizeof(Params),BufferUsage::Constant,MemoryDomain::Upload,
                "Foundry params",ResourceState::ShaderRead},&error); check(bool(p.cb));
            BindGroupDesc gd;
            gd.layout=layout;
            gd.entries={{0,p.cb,{},0,sizeof(Params),{}},{1,data,{},0,bytes,{}}};
            p.group=device.create_bind_group(gd,&error); check(bool(p.group));
        }
    }
    void run(Params params,std::span<const Dispatch> batch,std::span<Row> rows,bool write=true) {
        using S=ResourceState;
        for(unsigned i=0;i<passes.size();++i) {
            params.pass=i;
            check(device.write_buffer(passes[i].cb,0,std::as_bytes(std::span(&params,1)),&error));
        }
        if(write) check(device.write_buffer(upload,0,std::as_bytes(rows),&error));
        auto cmd=device.begin_commands(QueueKind::Compute,"Foundry simulation",&error);
        check(bool(cmd));
        if(write) check(device.copy_buffer(cmd,upload,0,data,0,rows.size_bytes(),&error));
        auto prev=S::CopyDestination;
        for(auto d:batch) {
            check(device.transition_buffer(cmd,data,prev,S::ShaderWrite,&error));
            check(device.bind_compute_bind_group(cmd,0,passes.at(d.pass).group,&error));
            check(device.dispatch(cmd,pipeline,(d.count+63)/64,1,1,&error));
            prev=S::ShaderWrite;
        }
        check(device.transition_buffer(cmd,data,prev,S::CopySource,&error));
        check(device.copy_buffer(cmd,data,0,download,0,rows.size_bytes(),&error));
        check(device.transition_buffer(cmd,data,S::CopySource,S::CopyDestination,&error));
        auto fence=device.submit(cmd,&error);
        check(fence && device.wait(fence,&error));
        check(device.read_buffer(download,0,std::as_writable_bytes(rows),&error));
    }
    ~Kernel() {
        for(auto& p:passes) {
            if(p.group) (void)device.destroy_bind_group(p.group,&error);
            if(p.cb) (void)device.destroy_buffer(p.cb,&error);
        }
        if(pipeline) (void)device.destroy_compute_pipeline(pipeline,&error);
        if(layout) (void)device.destroy_bind_group_layout(layout,&error);
        for(auto b:{data,upload,download}) if(b) (void)device.destroy_buffer(b,&error);
    }
};
} // namespace

struct FoundryCompute::Impl {
    std::unique_ptr<rhi::VulkanDevice> device;
    std::mutex lock;
    std::filesystem::path dir;
    std::unique_ptr<Kernel> particles,gas,liquid;
    std::vector<Row> plume,streaks,water;
    std::vector<Dispatch> batch;
    std::array<unsigned,32> apron{};
    unsigned waterStep{};
    double waterTime{};
    bool report{};
};
FoundryCompute::FoundryCompute(const std::filesystem::path& dir,bool gpu,bool report):impl(new Impl) {
    impl->dir=dir;
    impl->report=report;
    if(gpu) {
        impl->device=std::make_unique<rhi::VulkanDevice>();
        if(impl->device->status()!=rhi::DeviceStatus::Ready) throw std::runtime_error("Vulkan compute unavailable");
        std::fprintf(stderr,"Foundry compute adapter=%s\n",impl->device->capabilities().adapterName.c_str());
    }
}
FoundryCompute::~FoundryCompute()=default;

// Heights for the 20 by 22 columns under the coolant. Two bits per
// column cover all of the foundry debris, which is at most two voxels tall.
void FoundryCompute::setApron(const VoxelObject& yard) {
    impl->apron.fill(0);
    for(int z=-4;z<18;++z) for(int x=2;x<22;++x) {
        const unsigned i=(z+4)*20+x-2;
        unsigned height=0;
        while(height<3 && yard.occupied_at({x,int(height),z})) ++height;
        impl->apron[i/16]|=height<<((i%16)*2);
    }
}

void FoundryCompute::emit(float clock,unsigned mask,std::vector<rtp::LitParticle>& particles) {
    std::lock_guard guard(impl->lock);
    auto& rows=impl->streaks;
    rows.resize(2145*3);
    auto& k=impl->particles;
    if(!k) {
        k=std::make_unique<Kernel>(*impl->device);
        k->init(impl->dir/"foundry_particles.spv",rows.size()*16,rows.size()*16,1);
    }
    Params p{mask}; p.p[0][0]=clock;
    const Dispatch stage{0,1350};
    k->run(p,{&stage,1},rows,false);
    using K=rtp::ParticleKind;
    constexpr K kinds[]{K::Ember,K::Spark,K::Ash,K::Droplet,K::Droplet,K::Mist};
    // Restore CPU emitter ordering so ties and radiance sums stay deterministic.
    constexpr unsigned offsets[]{0,225,385,700,1850,2050,2145};
    for(unsigned id=0;id<1150;++id) for(unsigned j=0;j<6;++j) {
        if(id>=offsets[j+1]-offsets[j]) continue;
        unsigned i=(id+offsets[j])*3;
        const auto &a=rows[i],&b=rows[i+1],&c=rows[i+2];
        if(a[3]>0) particles.push_back({{a[0],a[1],a[2]},{b[0],b[1],b[2]},
            {c[0],c[1],c[2]},a[3],b[3],c[3],kinds[j]});
    }
}

namespace {
constexpr unsigned parcels=2048, cellCount=24*25*24, gridWords=cellCount*66;
constexpr float dt=1.F/120.F,h=.1F,spacing=.035F,volume=spacing*spacing*spacing;
constexpr float poly=1.56668147F*volume/(h*h*h),spiky=-14.3239449F*volume/(h*h*h*h);
using Vec=Float3;
Vec xyz(Row p){return {p[0],p[1],p[2]};}
Row row(Vec p,float w=0) {return {p.x,p.y,p.z,w};}
Vec confine(Vec p) {
    return {std::clamp(p.x,.27F,2.11F),std::clamp(p.y,.023F,2.3F),std::clamp(p.z,-.36F,1.72F)};
}
using Apron=std::array<unsigned,32>;
float floorAt(Vec p,const Apron& apron) {
    const int i=(int(std::floor(p.z*10))+4)*20+int(p.x*10)-2;
    return .023F+.1F*float((apron[i/16]>>(2*(i%16)))&3);
}
Vec contact(Vec p,Vec from,const Apron& apron) {
    p=confine(p);
    float floor=floorAt(p,apron);
    if(p.y<floor && from.y<floor-.0001F) {
        p.x=from.x;p.z=from.z;floor=floorAt(p,apron);
    }
    p.y=std::max(p.y,floor);
    return p;
}
int cell(Vec p) {return int(p.x/h)+24*(int(p.y/h)+25*int((p.z+.5F)/h));}
float weight(float q) {float a=1-q*q;return poly*a*a*a;}

// Independent scalar reference, using sorted integer lists in place of GPU bitmaps.
void solveWater(std::vector<Row>& water,const Apron& apron) {
    std::vector<int> head(cellCount,-1),next(parcels);
    auto p=water.data(),v=p+parcels,predict=v+parcels,tmp=predict+parcels;
    for(unsigned i=0;i<parcels;i++) {
        Vec velocity=xyz(v[i]); velocity.y-=9.81F*dt;
        predict[i]=row(contact(add(xyz(p[i]),multiply(velocity,dt)),xyz(p[i]),apron));
    }
    const auto grid=[&] {
        std::fill(head.begin(),head.end(),-1);
        for(int i=parcels-1;i>=0;--i) {
            auto& first=head[cell(xyz(predict[i]))]; next[i]=first; first=i;
        }
    };
    const auto neighbors=[&](unsigned i,auto visit) {
        const auto pos=xyz(predict[i]);
        const int cx=int(pos.x/h),cy=int(pos.y/h),cz=int((pos.z+.5F)/h);
        for(int z=-1;z<=1;z++) for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++) {
            const int nx=cx+x,ny=cy+y,nz=cz+z;
            if(nx<0||ny<0||nz<0||nx>=24||ny>=25||nz>=24) continue;
            for(int j=head[nx+24*(ny+25*nz)];j!=-1;j=next[j]) {
                if(unsigned(j)==i) continue;
                auto r=subtract(pos,xyz(predict[j])); const float r2=dot(r,r);
                if(r2>=h*h || r2<1.e-14F) continue;
                const float d=std::sqrt(r2),q=d/h;
                visit(j,q,multiply(r,spiky*(1-q)*(1-q)/d));
            }
        }
    };
    for(unsigned iter=0;iter<4;iter++) {
        grid();
        for(unsigned i=0;i<parcels;i++) {
            float rho=poly,norm=0;Vec grad{};
            neighbors(i,[&](int,float q,Vec g){rho+=weight(q);grad=add(grad,g);norm+=dot(g,g);});
            p[i][3]=-std::max(0.F,rho-1)/(norm+dot(grad,grad)+80.F);
            v[i][3]=rho;
        }
        for(unsigned i=0;i<parcels;i++) {
            Vec delta{};
            neighbors(i,[&](int j,float q,Vec g){
                float a=weight(q)/weight(.3F);a*=a;
                delta=add(delta,multiply(g,p[i][3]+p[j][3]-.000002F*a*a));
            });
            tmp[i]=row(contact(add(xyz(predict[i]),multiply(delta,std::min(1.F,.012F/std::max(length(delta),1.e-8F)))),xyz(p[i]),apron));
        }
        std::copy_n(tmp,parcels,predict);
    }
    grid();
    for(unsigned i=0;i<parcels;++i) tmp[i]=row(multiply(subtract(xyz(predict[i]),xyz(p[i])),120.F));
    for(unsigned i=0;i<parcels;++i) {
        Vec delta{};
        neighbors(i,[&](int j,float q,Vec){delta=add(delta,multiply(subtract(xyz(tmp[j]),xyz(tmp[i])),weight(q)));});
        Vec u=add(xyz(tmp[i]),multiply(delta,.055F));
        if(predict[i][1]<=floorAt(xyz(predict[i]),apron)+.00001F) {
            if(v[i][1]<-1.F) u.y=std::max(u.y,-.23F*v[i][1]);
            u.x*=.94F;u.z*=.94F;
        }
        p[i]=row(xyz(predict[i]),p[i][3]); v[i]=row(u,v[i][3]);
    }
}

// Circulate the oldest parcels through the nozzle. Keep a constant inventory.
void inlet(std::vector<Row>& w,unsigned i,float age,float t0=0) {
    float u=float(i%4)-1.5F,t=float((i/4)%2)-.5F;
    Vec v={-1.57F+.035F*t+.08F*std::sin(15*t0),2.2F+.07F*t+.13F*std::sin(24*t0),.93F+.05F*u+.08F*std::cos(31*t0)};
    Vec p={2.075F+.024F*t,1.5F+.034F*t,-.1F+.041F*u};
    p=add(p,multiply(v,age)); p.y-=4.905F*age*age; v.y-=9.81F*age;
    w[i]=row(confine(p)); w[i+parcels]=row(v);
}
}

void FoundryCompute::coolant(double seconds,bool gpu,std::vector<rtp::LitParticle>& particles) {
    auto& w=impl->water;
    if(w.empty() || seconds<impl->waterTime) {
        w.assign(4*parcels,{});
        impl->waterStep=0; impl->waterTime=seconds;
        for(unsigned i=0;i<parcels;i++) {
            if(i<800) inlet(w,i,float(i/8)*dt,-float(i/8)*dt);
            else {
                unsigned n=i-800;
                const float angle=2.399963F*n, r=.0206F*std::sqrt(float(n));
                w[i]={1.05F+r*std::cos(angle),.023F,.74F+r*std::sin(angle),0};
                w[parcels+i]={.07F*std::sin(angle),0,.07F*std::cos(angle),0};
            }
        }
        for(unsigned i=0;i<parcels;i++) w[i][1]=std::max(w[i][1],floorAt(xyz(w[i]),impl->apron));
        if(gpu) {
            std::lock_guard guard(impl->lock);
            auto& k=impl->liquid;
            k=std::make_unique<Kernel>(*impl->device);
            k->init(impl->dir/"foundry_liquid.spv",w.size()*16+gridWords*4,parcels*32,8);
        }
    }
    // Fixed substeps also keep large wall-clock gaps out of the pressure solve.
    double elapsed=std::clamp(seconds-impl->waterTime,0.,.1);
    unsigned steps=impl->waterStep==0 ? 1U : unsigned(elapsed*120.+1.e-5);
    impl->waterTime=seconds-(impl->waterStep==0 ? 0. : elapsed-steps/120.);
    for(unsigned s=0;s<steps;++s) {
        if(impl->waterStep) {
            unsigned offset;
            // Retire the oldest part of the initial stream first.
            if(impl->waterStep<=100) offset=(100-impl->waterStep)*8;
            else offset=(800+8*(impl->waterStep-101))%parcels;
            for(unsigned j=0;j<8;++j) inlet(w,offset+j,0,float(impl->waterStep)*dt);
        }
        if(gpu) {
            std::lock_guard guard(impl->lock);
            std::vector<Dispatch> passes{{0,parcels}};
            for(unsigned n=0;n<4;n++) {
                passes.insert(passes.end(),{{1,gridWords},{2,parcels},{3,parcels},{4,parcels},{5,parcels}});
            }
            passes.insert(passes.end(),{{1,gridWords},{2,parcels},{6,parcels},{7,parcels}});
            Params params;
            for(unsigned j=0;j<32;j++) params.p[j/4][j%4]=std::bit_cast<float>(impl->apron[j]);
            impl->liquid->run(params,passes,{w.data(),parcels*2});
        } else solveWater(w,impl->apron);
        ++impl->waterStep;
    }
    float peak=0,speed=0;unsigned pool=0;
    for(unsigned i=0;i<parcels;i++) {
        Vec p=xyz(w[i]),v=xyz(w[parcels+i]);
        const float rho=w[parcels+i][3];
        if(!std::isfinite(dot(p,p)+dot(v,v)+rho) || p.y<.0229F || p.x<.269F || p.x>2.111F ||
           p.y>2.301F || p.z<-.361F || p.z>1.721F) throw std::runtime_error("Invalid liquid state");
        if(p.y+.0001F<floorAt(p,impl->apron)) throw std::runtime_error("Liquid escaped through apron");
        peak=std::max(peak,rho);speed=std::max(speed,length(v));pool+=p.y<.1F;
        Vec end=subtract(p,multiply(v,.004F));
        particles.push_back({{p.x,p.y,p.z},{end.x,end.y,end.z},{.14F,.47F,.71F},.049F,.54F,0,rtp::ParticleKind::Liquid});
    }
    if(impl->report) std::fprintf(stderr,"water steps=%u pool=%u peakDensity=%.5f speed=%.4f\n",steps,pool,peak,speed);
}

GridFluidTelemetry FoundryCompute::advance(GridFluidState& s,float elapsed) {
    std::lock_guard guard(impl->lock);
    auto& cfg=s.settings;
    auto [x,y,z]=cfg.dimensions;
    if(!cfg.physicalFire || cfg.openFaces!=kGridFluidOpenAllButFloor ||
       cfg.velocityAdvection!=GridFluidAdvection::SemiLagrangian || cfg.scalarAdvection!=GridFluidAdvection::MacCormack ||
       cfg.ambientTemperature!=0 || length(cfg.gravity)!=0 || x%2)
        throw std::runtime_error("Unsupported Foundry MAC settings");
    auto plan=plan_grid_fluid_step(elapsed,s);
    if(!plan.enabled) return {};
    const unsigned n=(x+1)*(y+1)*(z+1);
    const float step=plan.substepSeconds;
    auto& k=impl->gas;
    if(!k || k->size!=14ULL*n*sizeof(Row)) {
        k=std::make_unique<Kernel>(*impl->device);
        k->init(impl->dir/"foundry_gas.spv",14ULL*n*sizeof(Row),4ULL*n*sizeof(Row),12);
    }
    auto& a=impl->plume;
    a.resize(4*n);
    auto& vel=s.velocity;
    auto transfer=[&](bool input) {
        for(unsigned iz=0;iz<=z;iz++) for(unsigned iy=0;iy<=y;iy++) for(unsigned ix=0;ix<=x;ix++) {
            const auto i=ix+(x+1)*(iy+(y+1)*iz);
            auto exchange=[&](float& src,float& gpu){if(input) gpu=src;else src=gpu;};
            if(iy<y&&iz<z) exchange(vel.u[ix+(x+1)*(iy+y*iz)],a[i][0]);
            if(ix<x&&iz<z) exchange(vel.v[ix+x*(iy+(y+1)*iz)],a[i][1]);
            if(ix<x&&iy<y) exchange(vel.w[ix+x*(iy+y*iz)],a[i][2]);
            if(ix==x || iy==y || iz==z) continue;
            const auto j=ix+x*(iy+y*iz);
            exchange(s.pressure[j],a[i][3]);
            if(input) {
                a[n+i]={s.density[j],s.temperature[j],s.fuel[j],s.flame[j]};
                a[2*n+i]={s.products[j],float(s.cellTypes[j]==GridFluidCellType::Solid),
                          s.expansionSource.empty()?0.F:s.expansionSource[j],0};
            } else {
                s.density[j]=a[n+i][0];s.temperature[j]=a[n+i][1];
                s.fuel[j]=a[n+i][2];s.flame[j]=a[n+i][3];
                s.products[j]=a[2*n+i][0];s.expansion[j]=a[2*n+i][3];
            }
        }
    };
    transfer(true);
    Params p{x,y,z};
    p.p[0]={cfg.cellSize,step,float(cfg.traceOrder),x>40?1.90F:1.86F};
    p.p[1]={cfg.ambientKelvin,cfg.ignitionTemperature,cfg.airFuelRatio,cfg.combustionEnabled?cfg.burnRate:0.F};
    p.p[2]={cfg.heatRelease,(cfg.maximumFlameKelvin-cfg.ambientKelvin)*.001F,cfg.gasExpansion,cfg.maximumExpansionRate};
    p.p[3]={cfg.smokeYield,cfg.flameYield,cfg.sootOxidation,cfg.radiativeCooling};
    p.p[4]={std::exp(-step*cfg.densityDissipation),std::exp(-step*cfg.temperatureDissipation),
            std::exp(-step*cfg.fuelDissipation),std::exp(-step*cfg.flameDissipation)};
    p.p[5]={std::exp(-step*cfg.productsDissipation),cfg.temperatureBuoyancy,cfg.smokeWeight,cfg.vorticityConfinement};
    // Two-color SOR, with zero pressure outside open faces and no flux through solids.
    auto& batch=impl->batch;
    batch.clear();
    const unsigned sweeps=x>40?340:220;
    for(unsigned t=0;t<plan.substeps;t++) {
        for(unsigned pass=0;pass<=7;pass++) batch.push_back({pass,n});
        for(unsigned j=0;j<sweeps;++j) {
            batch.push_back({8,x*y*z/2});batch.push_back({9,x*y*z/2});
        }
        batch.push_back({10,n});batch.push_back({11,n});
    }
    k->run(p,batch,a);
    double rhs=0,err=0;
    for(unsigned i=0;i<n;i++) {
        if(i%(x+1)==x || i/(x+1)%(y+1)==y || i/((x+1)*(y+1))==z) continue;
        auto& r=a[3*n+i];
        rhs+=double(r[0])*r[0];err+=double(r[1])*r[1];
        if(!std::isfinite(a[i][0]+a[i][1]+a[i][2]+a[i][3]+a[n+i][0]+a[n+i][1]+a[n+i][2]+a[n+i][3]+a[2*n+i][0]))
            throw std::runtime_error("Non-finite MAC solution");
    }
    const auto residual=float(std::sqrt(err/std::max(1.e-30,rhs)));
    if(!std::isfinite(residual) || residual>cfg.pressureRelativeTolerance) {
        if(impl->report) {
            unsigned worst=0;
            for(unsigned i=0;i<n;i++) {
                if(i%(x+1)==x || i/(x+1)%(y+1)==y || i/((x+1)*(y+1))==z) continue;
                if(std::abs(a[3*n+i][1])>std::abs(a[3*n+worst][1])) worst=i;
            }
            std::fprintf(stderr,"projection error=%g rhs=%g at %u,%u,%u rhsNorm=%g\n",
                a[3*n+worst][1],a[3*n+worst][0],worst%(x+1),worst/(x+1)%(y+1),worst/((x+1)*(y+1)),std::sqrt(rhs));
            throw std::runtime_error("GPU pressure residual exceeded tolerance: "+std::to_string(residual));
        }
        // The CPU state has not been modified. Preserve the pressure tolerance.
        std::fprintf(stderr,"Foundry pressure tolerance missed, repeating step on CPU\n");
        return step_grid_fluid(s,elapsed);
    }
    transfer(false); ++s.frameIndex;
    GridFluidTelemetry result;
    result.substeps=plan.substeps; result.pressureIterations=plan.substeps*sweeps;
    result.pressureResidual=residual;
    if(impl->report) std::fprintf(stderr,"MAC substeps=%u residual=%.8g\n",plan.substeps,residual);
    return result;
}
} // namespace dve::player
