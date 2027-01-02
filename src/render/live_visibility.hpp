#pragma once

#include "dve/render/live_environment_renderer.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace dve::render {

// Private to one renderer. Keep the prediction depth separate from AO, foliage,
// ray guides and the real main depth: none of them is guaranteed opaque.
class LiveVisibility {
    using Matrix = std::array<float,16>;
    using State = rhi::ResourceState;
    using Usage = rhi::BufferUsage;
    struct Params {
        Matrix current, previous;
        std::uint32_t width, height, phase, history;
        std::array<GpuLiveCascadeConstants,12> cascades{};
        std::array<float,4> camera{};
    };
    static_assert(sizeof(Params) == 160 + 12*96);

    rhi::IDevice& device;
    rhi::BindGroupLayoutHandle buildLayout{}, cullLayout{};
    rhi::ComputePipelineHandle buildPipeline{}, cullPipeline{};
    rhi::BindGroupHandle buildGroup{}, cullGroups[3]{};
    rhi::BufferHandle uniforms[3]{}, objects{}, args{}, hierarchy{};
    rhi::TextureHandle depth{};
    rhi::TextureViewHandle view{};
    Matrix previous{};
    bool history{};
    std::uint32_t width{}, height{}, capacity{};

public:
    struct Candidate {
        Matrix model;
        std::array<float,4> lo, hi;
        std::uint32_t indexCount, firstIndex, start{}, count{};
        std::array<float,4> sphere{}, cone{0,0,0,-1};
    };
    static_assert(sizeof(Candidate) == 144);
    // In each compatible range: two (count + 5 words per indexed command)
    // regions and one word of pass membership per instance, padded to 13*N.
    static constexpr std::size_t words = 13;
    explicit LiveVisibility(rhi::IDevice& d) : device(d) {}
    LiveVisibility(const LiveVisibility&) = delete;
    LiveVisibility& operator=(const LiveVisibility&) = delete;

    ~LiveVisibility() {
        // Growth/resize replaces this object mid-frame; before_reuse defers
        // destruction past in-flight work when frames overlap and only
        // waits when they do not, instead of draining the GPU every time.
        device.before_reuse();
        for (auto g : {buildGroup, cullGroups[0], cullGroups[1], cullGroups[2]})
            if (g) (void)device.destroy_bind_group(g);
        for (auto p : {buildPipeline, cullPipeline})
            if (p) (void)device.destroy_compute_pipeline(p);
        for (auto l : {buildLayout, cullLayout})
            if (l) (void)device.destroy_bind_group_layout(l);
        for (auto b : {objects, args, hierarchy, uniforms[0], uniforms[1], uniforms[2]})
            if (b) (void)device.destroy_buffer(b);
        if (view) (void)device.destroy_texture_view(view);
        if (depth) (void)device.destroy_texture(depth);
    }

    bool fits(const LiveEnvironmentFrameDesc& f, std::size_t n) const {
        return f.width == width && f.height == height && n <= capacity;
    }

    bool init(const LiveEnvironmentFrameDesc& f, std::uint32_t n, std::string* error) {
        width = f.width;
        height = f.height;
        capacity = std::bit_ceil(std::max(n, 256U));
        const auto compute = rhi::ShaderStage::Compute;
        using B = rhi::BindingType;
        rhi::BindGroupLayoutDesc layout;
        layout.debugName = "Hi-Z reduction";
        layout.bindings = {{0U,B::SampledTexture,compute},{1U,B::StorageBufferReadWrite,compute}};
        buildLayout = device.create_bind_group_layout(layout,error);
        layout.debugName = "Hi-Z visibility";
        layout.bindings = {{0U,B::UniformBuffer,compute},{1U,B::StorageBufferReadOnly,compute},
                           {2U,B::StorageBufferReadOnly,compute},{3U,B::StorageBufferReadWrite,compute}};
        cullLayout = device.create_bind_group_layout(layout,error);
        if (!buildLayout || !cullLayout) return false;
        rhi::ComputePipelineDesc pd;
        pd.debugName = "Hi-Z max tiles";
        pd.bytecode.assign(f.hizBuildShader.begin(), f.hizBuildShader.end());
        pd.bindGroupLayouts = {buildLayout};
        pd.threadsX = pd.threadsY = 16;
        buildPipeline = device.create_compute_pipeline(pd,error);
        pd.debugName = "Hi-Z compact instances";
        pd.bytecode.assign(f.cullShader.begin(), f.cullShader.end());
        pd.bindGroupLayouts = {cullLayout};
        pd.threadsX = 64; pd.threadsY = 1;
        cullPipeline = device.create_compute_pipeline(pd,error);
        if (!buildPipeline || !cullPipeline) return false;

        rhi::TextureDesc td;
        td.width = width; td.height = height;
        td.format = rhi::TextureFormat::D32Float;
        td.usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled;
        td.initialState = State::DepthWrite;
        td.debugName = "Opaque visibility depth";
        depth = device.create_texture(td,error);
        if (!depth) return false;
        view = device.create_texture_view({depth,0,1,0,1,"Hi-Z source"},error);
        if (!view) return false;
        const std::size_t bytes = 341ULL * ((width+63)/64) * ((height+63)/64) * sizeof(float);
        const std::size_t objBytes = sizeof(Candidate) * capacity, argBytes = 6ULL * 12 * capacity * sizeof(std::uint32_t);
        using M = rhi::MemoryDomain;
        hierarchy = device.create_buffer({bytes,Usage::Storage,M::DeviceLocal,"Hi-Z hierarchy",State::ShaderRead},error);
        objects = device.create_buffer({objBytes,Usage::Storage | Usage::CopyDestination,M::Upload,"Hi-Z bounds",State::ShaderRead},error);
        args = device.create_buffer({argBytes,Usage::Storage | Usage::Indirect | Usage::CopySource,
                                     M::DeviceLocal,"GPU draw lists",State::ShaderRead},error);
        if (!hierarchy || !objects || !args) return false;
        rhi::BindGroupDesc g;
        g.debugName = "Hi-Z reduce";
        g.layout = buildLayout;
        g.entries = {{0,{},view,0,0,f.hizSampler},{1,hierarchy,{},0,bytes,{}}};
        buildGroup = device.create_bind_group(g,error);
        if (!buildGroup) return false;
        for (unsigned i=0; i<3; ++i) {
            uniforms[i] = device.create_buffer({sizeof(Params),Usage::Constant | Usage::CopyDestination,
                                                M::Upload,"Hi-Z view",State::ShaderRead},error);
            if (!uniforms[i]) return false;
            g.layout = cullLayout;
            g.debugName = i == 2 ? "Shadow bounds" : (i ? "Hi-Z repair" : "Hi-Z predict");
            g.entries = {{0,uniforms[i],{},0,sizeof(Params),{}},{1,objects,{},0,objBytes,{}},
                         {2,hierarchy,{},0,bytes,{}},{3,args,{},0,argBytes,{}}};
            cullGroups[i] = device.create_bind_group(g,error);
            if (!cullGroups[i]) return false;
        }
        return true;
    }

    bool upload(const Matrix& eye, Float3 camera, std::span<const Candidate> list,
                std::span<const GpuLiveCascadeConstants> lights, std::string* error) {
        if (!device.write_buffer(objects,0,std::as_bytes(list),error)) return false;
        for (unsigned i=0; i<3; ++i) {
            if (i == 2 && lights.empty()) break;
            Params p{eye,previous,width,height,i,history ? 1U : 0U};
            p.camera = {camera.x,camera.y,camera.z,1};
            if (i == 2) {
                p.history = static_cast<std::uint32_t>(list.size());
                std::copy(lights.begin(), lights.end(), p.cascades.begin());
            }
            if (!device.write_buffer(uniforms[i],0,std::as_bytes(std::span(&p,1)),error)) return false;
        }
        return true;
    }

    // The shadow pass finishes consuming this scratch space before camera prediction.
    bool shadows(rhi::CommandListHandle cmd, std::uint32_t batches, std::uint32_t maps, std::string* error) {
        return device.transition_buffer(cmd,args,State::ShaderRead,State::ShaderWrite,error) &&
               device.bind_compute_bind_group(cmd,0,cullGroups[2],error) &&
               device.dispatch(cmd,cullPipeline,batches,maps,1,error) &&
               device.transition_buffer(cmd,args,State::ShaderWrite,State::ShaderRead,error);
    }

    bool draw_shadow(rhi::CommandListHandle cmd, std::size_t start, std::uint32_t n, std::string* error) {
        const auto offset = 6 * start * sizeof(std::uint32_t);
        return device.draw_indexed_indirect_count(cmd,args,offset+4,args,offset,n,20,error);
    }

    bool begin(rhi::CommandListHandle cmd, unsigned phase, std::uint32_t batches, std::string* error) {
        rhi::RenderPassDesc pass;
        pass.debugName = phase ? "Hi-Z newly exposed" : "Hi-Z predicted";
        pass.depth = rhi::RenderPassDepthAttachment{depth,phase==0,1.0F};
        return device.transition_buffer(cmd,args,State::ShaderRead,State::ShaderWrite,error) &&
               device.bind_compute_bind_group(cmd,0,cullGroups[phase],error) &&
               device.dispatch(cmd,cullPipeline,batches,1,1,error) &&
               device.transition_buffer(cmd,args,State::ShaderWrite,State::ShaderRead,error) &&
               device.begin_render_pass(cmd,pass,error) &&
               device.set_viewport(cmd,{0,0,float(width),float(height),0,1},error) &&
               device.set_scissor(cmd,{0,0,width,height},error);
    }

    bool draw(rhi::CommandListHandle cmd, std::uint32_t first, std::uint32_t count,
              bool material, std::string* error) const {
        const auto base = (words * first + (material ? 6ULL * count : 0ULL)) * 4;
        return device.draw_indexed_indirect_count(cmd,args,base+4,args,base,count,20,error);
    }

    bool finish(rhi::CommandListHandle cmd, std::string* error) {
        return device.end_render_pass(cmd,error) &&
               device.transition_texture(cmd,depth,State::DepthWrite,State::ShaderRead,error) &&
               device.transition_buffer(cmd,hierarchy,State::ShaderRead,State::ShaderWrite,error) &&
               device.bind_compute_bind_group(cmd,0,buildGroup,error) &&
               device.dispatch(cmd,buildPipeline,(width+63)/64,(height+63)/64,1,error) &&
               device.transition_buffer(cmd,hierarchy,State::ShaderWrite,State::ShaderRead,error) &&
               device.transition_texture(cmd,depth,State::ShaderRead,State::DepthWrite,error);
    }

    struct Counts { std::uint64_t candidates{}, rejected{}, recovered{}; };
    Counts submitted(const Matrix& eye, std::span<const Candidate> list, std::uint32_t batches,
                     bool sample, LiveEnvironmentFrameStats& stats) {
        previous = eye;
        history = true;
        // Readback only for diagnostics (exactly "1", so "=0" does not pay
        // the stall) or one unscored calibration frame.
        const char* diagnose = std::getenv("DVE_GPU_CULL_STATS");
        const bool print = diagnose && std::strcmp(diagnose, "1") == 0;
        if (!sample && !print) return {};
        std::vector<std::uint32_t> data(words * list.size());
        if (!device.read_buffer(args,0,std::as_writable_bytes(std::span(data)),nullptr)) return {};
        unsigned kept=0, repaired=0, meshlets=0, visibleMeshlets=0, spheres=0, cones=0;
        for (unsigned i=0; i<batches; ++i) {
            const auto& batch = list[i];
            const auto base = words * batch.start;
            kept += data[base + 6U * batch.count];
            repaired += data[base];
            if (list[batch.start].lo[3] != 0) {
                for (unsigned j=0; j<batch.count; ++j) {
                    const auto state = data[base + 12U * batch.count + j];
                    spheres += state == 3U;
                    cones += state == 4U;
                }
                meshlets += batch.count;
                visibleMeshlets += data[base + 6U * batch.count];
            }
        }
        stats.indirectTests=static_cast<unsigned>(list.size());
        stats.indirectRejects=stats.indirectTests-std::min(stats.indirectTests,kept);
        if (!print) return {list.size(), list.size()-kept, repaired};
        if (meshlets) std::fprintf(stderr,"[meshlets] candidates=%u visible=%u rejected=%u sphere=%u cone=%u\n",
                                   meshlets,visibleMeshlets,meshlets-visibleMeshlets,spheres,cones);
        std::fprintf(stderr,"[Hi-Z] candidates=%zu batches=%u visible=%u rejected=%zu recovered=%u\n",
                     list.size(),batches,kept,list.size()-kept,repaired);
        return {list.size(), list.size()-kept, repaired};
    }
};
} // namespace dve::render
