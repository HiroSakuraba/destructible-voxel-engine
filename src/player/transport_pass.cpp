#include "effects_pass.hpp"
#include "effects_scene.hpp"
#include "virtual_transport.hpp"
#include "env_switch.hpp"
#include "player_shader_blobs.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dve::player {
namespace {
struct alignas(16) Settings {
    EffectsConstants effects;
    EffectsRow run;
    std::array<float,16> previousView;
    std::array<float,4> previousEye;
    EffectsRow pages{};
};
// Only row 4.xyz is the eye. Its w is a scene parameter. Keep the
// projection footprint (row 5.x) in the key so lens edits invalidate GI.
bool same_scene(const std::vector<EffectsRow>& a, const std::vector<EffectsRow>& b) {
    return a.size()==b.size() && a.size()>5 && a[4][3]==b[4][3] &&
           std::equal(a.begin(),a.begin()+4,b.begin()) &&
           std::equal(a.begin()+5,a.end(),b.begin()+5);
}
// The header rows name offsets into the frame rows (effects_scene.cpp packs
// f[1]={marks,markCount,lights,lightCount}, f[2]={instances,count,top,..},
// f[3]={caustic,..,curves,authored}). They are built internally, but a
// packing bug must become an error here, not an out-of-bounds read.
bool valid_rows(const std::vector<EffectsRow>& r) {
    if (r.size() < 6U) return false;
    const std::uint64_t lightsEnd = std::uint64_t(r[1][2]) + 7ULL * r[3][3];
    const std::uint64_t instancesEnd = std::uint64_t(r[2][0]) + 5ULL * r[2][1];
    return r[0][0] <= r.size() && r[0][1] <= r.size() && r[0][2] <= r.size() &&
           r[1][0] <= r.size() && r[3][3] <= r[1][3] && lightsEnd <= r.size() &&
           instancesEnd <= r.size() && r[2][2] <= r.size() && r[3][2] <= r.size();
}
// A rigid transform can reorder the TLAS and every geometry-derived
// emitter record. Check scene identity by surface range, independently of
// traversal order. Authored lamps, materials and auxiliary tables must agree.
bool only_motion(const std::vector<EffectsRow>& a,const std::vector<EffectsRow>& b) {
    if (a.size()!=b.size() || !valid_rows(a) || a[4][3]!=b[4][3] ||
        !std::equal(a.begin(),a.begin()+4,b.begin())) return false;
    const auto end=static_cast<std::ptrdiff_t>(a[1][2]+7ULL*a[3][3]);
    if (!std::equal(a.begin()+5,a.begin()+end,b.begin()+5) ||
        !std::equal(a.begin()+a[3][2],a.end(),b.begin()+a[3][2])) return false;
    const auto first=a[2][0], count=a[2][1];
    // Most dynamic frames only change the transform rows. Avoid allocating
    // an identity map unless the TLAS actually changed traversal order.
    bool ordered=true;
    for(unsigned i=0;i<count && ordered;++i) {
        const auto at=first+5*i+3;
        ordered=a[at]==b[at] && a[at+1]==b[at+1];
    }
    if (ordered) return true;
    std::map<unsigned,unsigned> bySurface;
    for(unsigned i=0;i<count;++i) {
        const auto at=static_cast<unsigned>(std::uint64_t(first)+5ULL*i+3ULL);
        if (!bySurface.emplace(b[at][3],at).second) return false;
    }
    for(unsigned i=0;i<count;++i) {
        const auto at=static_cast<unsigned>(std::uint64_t(first)+5ULL*i+3ULL);
        auto it=bySurface.find(a[at][3]);
        if (it==bySurface.end() || a[at]!=b[it->second] || a[at+1]!=b[it->second+1]) return false;
        bySurface.erase(it);
    }
    return true;
}
std::vector<std::byte> bytes(std::span<const std::byte> data) { return {data.begin(),data.end()}; }
}

void TransportPass::clear_scene() {
    if (top_) device_.destroy_ray_structure(top_);
    top_={};
    for (const auto& [offset,shape] : shapes_) if (shape) device_.destroy_ray_structure(shape);
    shapes_.clear();
    instances_.clear();
}

void TransportPass::reset() {
    if (group_) device_.destroy_bind_group(group_);
    if (display_) device_.destroy_bind_group(display_);
    if (storage_) device_.destroy_buffer(storage_);
    if (constants_) device_.destroy_buffer(constants_);
    group_={}; display_={}; storage_={}; constants_={};
    frameNumber_=0; pageGeneration_=0; lastFlags_=0; reuseAccepted_=0;
    clear_scene();
}

TransportPass::~TransportPass() {
    reset();
    if (present_) device_.destroy_graphics_pipeline(present_);
    if (image_) device_.destroy_bind_group_layout(image_);
    for (auto& pipe : pipelines_) if (pipe) device_.destroy_compute_pipeline(pipe);
    for (auto& layout : layouts_) if (layout) device_.destroy_bind_group_layout(layout);
}

bool TransportPass::geometry(const EffectsScene& scene, std::string* error) {
    const auto& rows=scene.frame();
    const auto& bulk=scene.bulk();
    if (!valid_rows(rows)) { if(error) *error="Invalid transport scene rows"; return false; }
    auto count=rows[2][1];
    std::span<const EffectsRow> data(rows.data()+rows[2][0],5ULL*count);
    if (top_ && revision_==scene.bulk_revision() && std::ranges::equal(data,instances_)) return true;
    // Rigid motion changes the top level only. A bulk edit can move any
    // packed face, so discard cached bottom levels before reusing offsets.
    const bool incremental=(virtual_features() & IncrementalBlas)!=0;
    const bool changed=revision_!=scene.bulk_revision();
    // Appends preserve old offsets. A compacted arena or missed revision
    // invalidates every address. In-place bend ranges invalidate only owners.
    if (changed && (!incremental || !scene.bulk_first_new() || revision_+1!=scene.bulk_revision())) clear_scene();
    else if (top_) {
        device_.destroy_ray_structure(top_);
        top_={};
    }
    if (count>=0x800000U) { if(error) *error="Too many ray instances"; return false; }
    if (incremental && changed) {
        std::map<unsigned,unsigned> active;
        for(unsigned i=0;i<count;++i) {
            auto t=data[5*i+3];
            active[t[1]]=t[2];
        }
        std::erase_if(shapes_,[&](const auto& entry){
            auto it=active.find(entry.first);
            const bool dirty=it==active.end() || std::ranges::any_of(scene.bulk_changed(),[&](const auto& change){
                return change.first<it->second && change.first+change.second>entry.first;
            });
            if(dirty && entry.second) device_.destroy_ray_structure(entry.second);
            return dirty;
        });
    }
    const auto retained=shapes_.size();
    std::vector<rhi::RayInstance> objects;
    for (unsigned i=0;i<count;++i) {
        auto tree=data[5*i+3];
        if (tree[1]==tree[2]) continue;
        if (tree[1]>tree[2] || tree[2]>bulk.size() || (tree[2]-tree[1])%3U!=0U) {
            if(error) *error="Invalid transport geometry range";
            return false;
        }
        const bool rectangle=(bulk[tree[1]][3]&1U)!=0;
        auto& shape=shapes_[tree[1]];
        if (!shape) {
            std::vector<float> vertices;
            std::vector<unsigned> indices;
            for (unsigned at=tree[1];at<tree[2];at+=3) {
                auto base=static_cast<unsigned>(vertices.size()/3);
                for (unsigned corner=0;corner<(rectangle?4U:3U);++corner)
                    for (unsigned j=0;j<3;++j) {
                        float v=std::bit_cast<float>(bulk[at][j]);
                        if (corner&1) v+=std::bit_cast<float>(bulk[at+1][j]);
                        if (corner&2) v+=std::bit_cast<float>(bulk[at+2][j]);
                        vertices.push_back(v);
                    }
                indices.insert(indices.end(),{base,base+1,base+2});
                if(rectangle) indices.insert(indices.end(),{base+3,base+2,base+1});
            }
            shape=device_.create_ray_shape({vertices,indices,false,"transport geometry"},error);
            if(!shape) return false;
        }
        rhi::RayInstance instance;
        instance.shape=shape;
        instance.index=i|(rectangle?0x800000U:0U);
        std::memcpy(instance.rows.data(),&data[i*5],sizeof(instance.rows));
        objects.push_back(instance);
    }
    if(objects.empty()) { if(error) *error="No ray geometry"; return false; }
    top_=device_.create_ray_scene(objects,error);
    if(!top_) return false;
    if(env_is_one("DVE_RENDER_AUDIT") && virtual_features())
        std::fprintf(stderr,"virtual blas kept=%zu built=%zu\n",retained,shapes_.size()-retained);
    revision_=scene.bulk_revision();
    instances_.assign(data.begin(),data.end());
    return true;
}

bool TransportPass::record(const EffectsFrame& f, unsigned flags, std::string* error) {
    using namespace rhi;
    using B=BindingType;
    using S=ResourceState;
    const auto w=static_cast<unsigned>(f.constants.viewport[0]), h=static_cast<unsigned>(f.constants.viewport[1]);
    // Without the hardware shader blob the software path is equivalent; the
    // shader never tests bit 8 itself.
    const bool hw=(flags&8U)!=0 && !shader_blobs::player_transport_hw_cs().empty();
    if (!f.scene || !valid_rows(f.scene->frame())) {
        if(error) *error="Invalid transport scene rows";
        return false;
    }
    if(hw && !device_.capabilities().rayQueries) { if(error) *error="No Vulkan ray queries"; return false; }
    if (f.frameIndex==1 && env_is_one("DVE_RENDER_AUDIT"))
        std::fprintf(stderr,"transport adapter=%s flags=%u backend=%s depth=%.0f paths=%.0f indirect=%s sunRays=%.0f\n",
            device_.capabilities().adapterName.c_str(),flags,hw?"RayQuery":"software",f.constants.budget[2],
            f.constants.budget[1],flags&8192?"off":"on",f.constants.sun[3]);
    const auto mode=virtual_features();
    bool paged=hw && (mode & (PicturePages|RayPages|WeatherCache));
    if(hw && !paged && (mode&VoxelPages)) {
        const auto& frame=f.scene->frame();
        for(unsigned i=0;i<frame[2][1];++i) if(frame[frame[2][0]+5*i+4][2]) {paged=true;break;}
    }
    const unsigned variant=paged ? 2U : static_cast<unsigned>(hw);
    auto& pipeline=pipelines_[variant];
    auto& layout=layouts_[variant];
    device_.before_reuse();
    if(group_) device_.destroy_bind_group(group_);
    group_={};
    if(hw && !geometry(*f.scene,error)) return false;
    if(!pipeline) {
        constexpr auto stage=ShaderStage::Compute;
        BindGroupLayoutDesc l;
        l.bindings={{0,B::UniformBuffer,stage}};
        l.bindings.push_back({6,B::SampledTexture,stage});
        l.bindings.push_back({7,B::StorageBufferReadOnly,stage});
        l.bindings.push_back({8,B::StorageBufferReadOnly,stage});
        l.bindings.push_back({9,B::StorageBufferReadWrite,stage});
        if(hw) l.bindings.push_back({10,B::RayScene,stage});
        if(!layout) layout=device_.create_bind_group_layout(l,error);
        if(!layout) return false;
        ComputePipelineDesc desc;
        desc.threadsX=desc.threadsY=8;
        desc.bytecode=bytes(paged ? shader_blobs::player_transport_virtual_cs() : hw?shader_blobs::player_transport_hw_cs():shader_blobs::player_transport_cs());
        desc.bindGroupLayouts={layout};
        desc.debugName="transport";
        pipeline=device_.create_compute_pipeline(desc,error);
        if(!pipeline) return false;
    }
    if(!present_) {
        BindGroupLayoutDesc l;
        l.bindings={{0,B::StorageBufferReadOnly,ShaderStage::Fragment}};
        if(!image_) image_=device_.create_bind_group_layout(l,error);
        if(!image_) return false;
        GraphicsPipelineDesc d;
        d.vertexBytecode=bytes(shader_blobs::player_present_vs());
        d.fragmentBytecode=bytes(shader_blobs::player_transport_ps());
        d.bindGroupLayouts={image_};
        d.colorFormat=TextureFormat::RGBA16Float;
        d.depthFormat=std::nullopt;
        d.cullMode=CullMode::Disabled;
        d.depthTest=d.depthWrite=false;
        present_=device_.create_graphics_pipeline(d,error);
        if(!present_) return false;
    }
    // Keep the allocation stable through a benchmark. In ordinary play
    // traversal alone needs just the output image and the counter header.
    const bool filter=(flags&16384) && !(flags&(64|128|256|1024));
    const bool history=filter || (flags&(16|32|64|256))!=0 || env_nonempty("DVE_TRANSPORT_BENCH_DIR");
    const auto& header=f.scene->frame()[0];
    const auto surfaces=(header[1]-header[0])/kEffectsRowsPerSurface;
    const auto extra=filter ? 8ULL*w*h+6ULL*surfaces : 0ULL;
    const auto pageStart=16ULL+(history ? 13ULL*w*h+98304 : 1ULL*w*h)+extra;
    const auto kib=std::clamp(env_unsigned("DVE_VIRTUAL_KIB").value_or(2048UL),16UL,65536UL);
    const auto slots=paged ? static_cast<unsigned>(kib*1024ULL/(10*sizeof(EffectsRow))) & ~3U : 0U;
    const auto size=sizeof(EffectsRow)*(pageStart+10ULL*slots);
    if (storage_ && storageBytes_ < size) {
        if (display_) device_.destroy_bind_group(display_);
        device_.destroy_buffer(storage_);
        storage_={}; display_={}; pageGeneration_=0;
        storage_={}; display_={};
        // The recreated buffer holds no history; never read reservoirs or
        // filter banks from it as if the old contents survived.
        frameNumber_=0; pageGeneration_=0; history_.clear();
    }
    if (!storage_) storageBytes_=size;
    if(!storage_) storage_=device_.create_buffer({size,BufferUsage::Storage|BufferUsage::CopySource|BufferUsage::CopyDestination,
        MemoryDomain::DeviceLocal,"transport history",S::ShaderRead},error);
    if(!storage_) return false;
    if(!constants_) constants_=device_.create_buffer({sizeof(Settings),BufferUsage::Constant,MemoryDomain::Upload,"transport settings",S::ShaderRead},error);
    if(!constants_) return false;
    if(!display_) {
        BindGroupDesc d;
        d.layout=image_;
        d.entries={{0,storage_,{},0,storageBytes_,{}}};
        display_=device_.create_bind_group(d,error);
        if(!display_) return false;
    }
    BindGroupDesc g;
    g.layout=layout;
    g.entries={{0,constants_,{},0,sizeof(Settings),{}}};
    g.entries.push_back({6,{},f.skyCube,0,0,f.skySampler});
    g.entries.push_back({7,f.sceneFrame,{},0,f.sceneFrameBytes,{}});
    g.entries.push_back({8,f.sceneBulk,{},0,f.sceneBulkBytes,{}});
    g.entries.push_back({9,storage_,{},0,storageBytes_,{}});
    if(hw) g.entries.push_back({10,{},{},0,0,{},top_});
    group_=device_.create_bind_group(g,error);
    if(!group_) return false;
    const auto& rows=f.scene->frame();
    auto key=f.constants;
    key.inverseViewProjection={};
    key.eye={};
    key.forward[0]=key.forward[1]=key.forward[2]=0;
    float distance2=0, facing=0;
    for (unsigned i=0;i<3;++i) {
        const float delta=f.constants.eye[i]-previousEye_[i];
        distance2+=delta*delta;
        facing+=f.constants.forward[i]*previousForward_[i];
    }
    // Treat a single-frame jump over two metres or a turn above 45 degrees
    // as a cut. Per-pixel disocclusions are tested in world space below it.
    const bool moved=f.viewProjection!=previousView_;
    const bool cut=distance2>4.0F || facing<0.70710678F || lastFrame_+1!=f.frameIndex;
    // The cloud wind offset advances continuously. Large jumps are edits.
    auto lighting=key;
    lighting.cloudField[0]=last_.cloudField[0];
    const bool wind=key.cloudField[0]!=last_.cloudField[0];
    const bool lightEdit=flags!=flags_ || std::memcmp(&lighting,&last_,sizeof(key)) ||
        std::abs(key.cloudField[0]-last_.cloudField[0])>2.0F;
    const bool edited=lightEdit || historyRevision_!=f.scene->bulk_revision();
    const bool changed=edited || !same_scene(rows,history_);
    const bool resetHistory=edited || cut || (changed && !only_motion(rows,history_));
    const bool keepSequence=!history && !cut && !lightEdit && f.scene->lod_only();
    if (resetHistory && !keepSequence) frameNumber_=0;
    const unsigned state=frameNumber_==0 ? 0U : (changed || wind) ? 3U : moved ? 2U : 1U;
    // Keep the history key independent of the per-frame trial decision.
    const unsigned dispatchFlags=f.selectiveGI ? flags|4096U : flags;
    Settings settings{f.constants,{dispatchFlags,frameNumber_,state,static_cast<unsigned>(rows.size()-1)},previousView_,previousEye_};
    const bool pageAudit=paged && (mode&128U);
    if(paged) {
        const bool clear=!pageGeneration_ || pageGeneration_>=0xfffffff0U || pageStart!=pageStart_;
        if(clear) {
            std::vector<EffectsRow> empty(10ULL*slots);
            if(!device_.write_buffer(storage_,pageStart*sizeof(EffectsRow),std::as_bytes(std::span(empty)),error)) return false;
            pageStart_=pageStart;
            pageGeneration_=1;
        } else {
            // Skip the preceding bank after edits. Appended rows preserve
            // all addresses, including cached pages of unchanged objects.
            const bool invalid=historyRevision_!=f.scene->bulk_revision() &&
                (!f.scene->bulk_first_new() || !f.scene->bulk_changed().empty() ||
                 historyRevision_+1!=f.scene->bulk_revision());
            pageGeneration_+=invalid ? 3U : 1U;
        }
        settings.pages={mode,static_cast<unsigned>(pageStart),slots,pageGeneration_};
        if(clear && env_is_one("DVE_RENDER_AUDIT"))
            std::fprintf(stderr,"virtual mode=%u cacheBytes=%zu\n",mode,10ULL*slots*sizeof(EffectsRow));
    } else pageGeneration_=0;
    if(!device_.write_buffer(constants_,0,std::as_bytes(std::span(&settings,1)),error)) return false;
    std::array<EffectsRow,16> counters{};
    if(((flags&1) || pageAudit) && !device_.write_buffer(storage_,0,std::as_bytes(std::span(counters)),error)) return false;
    const auto cmd=device_.begin_commands(QueueKind::Graphics,"transport",error);
    if(!cmd || (f.timing && !device_.write_timestamp(cmd,f.timing,0,error))) return false;
    RenderPassDesc pass;
    pass.colors.push_back({f.target,true,0,0,0,1});
    if(!device_.transition_buffer(cmd,storage_,S::ShaderRead,S::ShaderWrite,error) ||
       !device_.bind_compute_bind_group(cmd,0,group_,error) || !device_.dispatch(cmd,pipeline,(w+7)/8,(h+7)/8,1,error) ||
       !device_.transition_buffer(cmd,storage_,S::ShaderWrite,S::ShaderRead,error) ||
       !device_.begin_render_pass(cmd,pass,error) || !device_.bind_graphics_pipeline(cmd,present_,error) ||
       !device_.bind_graphics_bind_group(cmd,0,display_,error) ||
       !device_.set_viewport(cmd,{0,0,static_cast<float>(w),static_cast<float>(h),0,1},error) ||
       !device_.set_scissor(cmd,{0,0,w,h},error) ||
       !device_.bind_index_buffer(cmd,f.triangleIndices,0,IndexFormat::Uint32,error) ||
       !device_.draw_indexed(cmd,3,1,0,0,0,error) || !device_.end_render_pass(cmd,error) ||
       (f.timing && !device_.write_timestamp(cmd,f.timing,1,error))) return false;
    auto fence=device_.submit(cmd,error);
    // Deferred timing hands the fence to the caller; the profile counters
    // still need the wait before their readback below.
    if(!fence || (((f.timing && !f.timingFence) || (flags&1)) && !device_.wait(fence,error))) return false;
    if (f.timingFence) *f.timingFence=fence;
    reuseAccepted_=0;
    if(!fence || (((f.timing && !f.timingFence) || (flags&1) || pageAudit) && !device_.wait(fence,error))) return false;
    if (f.timingFence) *f.timingFence=fence;
    reuseAccepted_=0;
    if(pageAudit) {
        if(!device_.read_buffer(storage_,0,std::as_writable_bytes(std::span(counters)),error)) return false;
        std::fprintf(stderr,"virtual fills/hits voxel=%u/%u texture=%u/%u geometry=%u/%u weather=%u/%u\n",
            counters[2][2],counters[6][2],counters[3][2],counters[7][2],
            counters[4][2],counters[8][2],counters[5][2],counters[9][2]);
    }
    if(flags&1) {
        if(!device_.read_buffer(storage_,0,std::as_writable_bytes(std::span(counters)),error)) return false;
        // MotionCount(4)/(6): centre/spatial reservoir samples accepted.
        reuseAccepted_=std::uint64_t(counters[4][1])+counters[6][1];
        std::fprintf(stderr,"transport,%u,%u",flags,frameNumber_);
        for(auto row:counters) std::fprintf(stderr,",%u",row[0]);
        std::fprintf(stderr,"\n");
    }
    if ((flags&1) && (flags&48)) {
        std::fprintf(stderr,"reuse,%u,%u,%u",flags,frameNumber_,state);
        for (unsigned i=1;i<=9;++i) std::fprintf(stderr,",%u",counters[i][1]);
        std::fprintf(stderr,"\n");
    }
    lastFlags_=flags;
    // Commit history only after successful submission.
    if (changed) history_=rows;
    last_=key;
    flags_=flags;
    historyRevision_=f.scene->bulk_revision();
    lastFrame_=f.frameIndex;
    previousEye_=f.constants.eye;
    previousForward_=f.constants.forward;
    previousView_=f.viewProjection;
    if (flags&1) std::fprintf(stderr,"saved,%u,%u,%u\n",flags,frameNumber_,counters[10][1]);
    if ((flags&1) && filter) std::fprintf(stderr,"filter,%u,%u,%u,%u,%u\n",flags,frameNumber_,
        counters[11][1],counters[12][1],counters[13][1]);
    ++frameNumber_;
    return true;
}
} // namespace dve::player
