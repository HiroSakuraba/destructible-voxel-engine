#include "cycles_renderer.hpp"
#include "cycles_api.hpp"
#include "dve/render/atmosphere.hpp"
#include "dve/render/voxel_surface_mesher.hpp"
#include "dve/transform.hpp"
#include "dve/weather_light.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>

namespace dve::player {
namespace {
namespace api = dve_cycles;
api::Vec vec(Float3 p) { return {p.x,p.y,p.z}; }
int count(std::size_t n) {
    if (n > std::size_t(std::numeric_limits<int>::max())) throw std::length_error("Cycles scene too large");
    return static_cast<int>(n);
}

struct Geometry {
    std::vector<api::Vertex> vertices;
    std::vector<api::Material> materials;
    std::vector<std::uint32_t> shaders;

    api::Mesh convert(const CookedPolygonAsset& m) {
        const int indices = count(m.indices.size());
        if (indices % 3 || std::ranges::any_of(m.indices,[&](auto i){return i>=m.vertices.size();}))
            throw std::runtime_error("Invalid Cycles triangle indices");
        vertices.reserve(m.vertices.size());
        for (const auto& v : m.vertices) vertices.push_back({vec(v.position),vec(v.normal)});
        for (const auto& p : m.materials) {
            const auto c = p.baseColor;
            materials.push_back({{c.x,c.y,c.z},vec(p.emissive),p.metallic,p.roughness,c.w});
        }
        if (materials.empty()) materials.push_back({{.8F,.8F,.8F},{},0,.5F,1});
        shaders.resize(indices/3);
        for (const auto& s : m.submeshes) {
            if (s.firstIndex%3 || s.indexCount%3 || s.firstIndex>m.indices.size() ||
                s.indexCount>m.indices.size()-s.firstIndex || s.materialIndex>=materials.size())
                throw std::runtime_error("Invalid Cycles material range");
            std::fill_n(shaders.begin()+s.firstIndex/3,s.indexCount/3,s.materialIndex);
        }
        return {vertices.data(),m.indices.data(),shaders.data(),materials.data(),
                count(vertices.size()),indices/3,count(materials.size())};
    }
};

struct Snapshot {
    std::deque<CookedPolygonAsset> voxels;
    std::deque<Geometry> data;
    std::unordered_map<const CookedPolygonAsset*,int> cache;
    std::vector<api::Mesh> meshes;
    std::vector<api::Instance> instances;

    void addObject(const GameRenderObject& o, PlayerRenderStats& stats) {
        if (!o.enabled) return;
        const auto* mesh = o.polygon;
        if (o.kind==GameGeometryKind::Voxel && o.voxels) {
            render::VoxelSurfaceMeshOptions settings;
            settings.objectId = o.id;
            const auto scale = o.voxelSizeMeters>0 ? o.voxelSizeMeters : kDefaultMetersPerVoxel;
            settings.cellSizeMeters = multiply(o.voxelScale,scale);
            auto& cooked = voxels.emplace_back();
            std::string error;
            if (!render::build_voxel_surface_mesh(*o.voxels,o.materials,settings,cooked,nullptr,&error))
                throw std::runtime_error(error);
            mesh = &cooked;
            ++stats.voxelInstances;
        } else if (o.kind==GameGeometryKind::Polygon && mesh) {
            ++stats.polygonInstances;
        } else return;
        if (mesh->indices.empty()) return;
        auto [it,fresh] = cache.emplace(mesh,count(meshes.size()));
        if (fresh) meshes.push_back(data.emplace_back().convert(*mesh));
        const auto q = normalize(o.transform.rotation);
        instances.push_back({it->second,vec(rotate(q,{1,0,0})),vec(rotate(q,{0,1,0})),
                            vec(rotate(q,{0,0,1})),vec(o.transform.position)});
    }
};

// The module and its SYCL worker runtime stay loaded for the process lifetime.
// Resolve only beside the running player, independent of the game directory.
api::Render loadPlugin() {
    static api::Render render = [] {
        std::wstring exe(32768,L'\0');
        const DWORD n = GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
        if (!n || n>=exe.size()) throw std::runtime_error("Cannot locate DVE player");
        exe.resize(n);
        const auto path = std::filesystem::path(exe).parent_path()/L"cycles"/L"dve_cycles.dll";
        auto dll = LoadLibraryExW(path.c_str(),nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
        if (!dll) {
            const auto code = GetLastError();
            throw std::runtime_error("Cannot load cycles/dve_cycles.dll or its runtime dependencies (Windows "+
                                     std::to_string(code)+"). See docs/CYCLES.md");
        }
        const auto proc = GetProcAddress(dll,"dve_cycles_render_v2");
        if (!proc) throw std::runtime_error("Incompatible Cycles plugin version");
        return reinterpret_cast<api::Render>(proc);
    }();
    return render;
}

class CyclesRenderer final : public IPlayerRenderer {
    IFrameBlitter* blitter_;
    Rgba8Image image_;
    render::PolygonRenderTarget target_;
    std::vector<float> pixels_;
    PlayerRenderStats stats_{};
    std::string adapter_;
    bool ready_{};
    unsigned bounces_;
    bool denoise_;
public:
    CyclesRenderer(IFrameBlitter* blitter,unsigned bounces,bool denoise)
        : blitter_(blitter),bounces_(bounces),denoise_(denoise) {}
    std::string_view name() const noexcept override { return "cycles"; }
    PlayerBenchmarkInfo benchmark_info() const override {return {adapter_,true,true,false,false};}
    bool resize(std::uint32_t w,std::uint32_t h,std::string* error) override {
        if (!w || !h || w>8192 || h>8192) {
            if (error) *error="Cycles size must be between 1x1 and 8192x8192";
            return false;
        }
        ready_=false;
        target_.resize(w,h);
        image_.width=w;
        image_.height=h;
        image_.pixels.resize(std::size_t(w)*h*4);
        pixels_.resize(image_.pixels.size());
        return true;
    }
    bool render(const PlayerRenderView& view,std::string* error) override {
        const auto start=std::chrono::steady_clock::now();
        ready_=false;
        stats_={};
        try {
            const auto draw=loadPlugin();
            Snapshot snapshot;
            for (const auto& o : view.objects) snapshot.addObject(o,stats_);
            const auto& e=view.environment;
            const auto& camera=view.camera;
            const auto* device=std::getenv("DVE_CYCLES_DEVICE");
            const std::string_view mode=device ? device : "oneapi";
            if (mode!="cpu" && mode!="oneapi") throw std::runtime_error("DVE_CYCLES_DEVICE must be oneapi or cpu");
            const auto weather=view.weather ? weather_light(*view.weather,e.weather,e.sunDirection,0) : WeatherLight{};
            const auto sky=e.skyMode==SkyMode::Physical ? render::sky_radiance(e,{0,1,0}) : e.skyColor;
            api::Frame f{
                count(image_.width),count(image_.height),count(std::max(1U,e.pathTraceSamples)),count(bounces_),
                vec(camera.position),vec(camera.target),vec(camera.up),camera.verticalFieldOfViewRadians,
                camera.nearPlane,camera.farPlane,vec(multiply(sky,weather.sky)),vec(normalize(e.sunDirection)),
                vec(multiply(render::sun_irradiance(e),weather.sun*std::numbers::pi_v<float>)),
                2*e.shadowSoftnessRadians,snapshot.meshes.data(),snapshot.instances.data(),
                count(snapshot.meshes.size()),count(snapshot.instances.size()),mode=="cpu",denoise_};
            char message[512]{};
            if (!draw(&f,pixels_.data(),message,sizeof(message))) throw std::runtime_error(message);
            if (adapter_!=message) {
                adapter_=message;
                std::fprintf(stderr,"Cycles 5.3 adapter=%s device=%s samples=%d bounces=%d denoise=%s polygons=%llu voxels=%llu meshes=%d\n",
                    message,f.cpu?"cpu":"oneapi",f.samples,f.bounces,f.denoise?"oidn":"off",
                    static_cast<unsigned long long>(stats_.polygonInstances),
                    static_cast<unsigned long long>(stats_.voxelInstances),f.meshCount);
            }
            const auto done=std::chrono::steady_clock::now();
            stats_.renderMilliseconds=std::chrono::duration<double,std::milli>(done-start).count();
            // Cycles' combined pass starts at the lower left.
            for (int y=0; y<f.height; ++y) for (int x=0; x<f.width; ++x) {
                const auto* p=&pixels_[4*((f.height-1-y)*f.width+x)];
                target_.hdrColor[y*f.width+x]={p[0],p[1],p[2],p[3]};
            }
            ready_=render::resolve_polygon_render_rgba8(target_,e.exposure>0 ? e.exposure : 1.F,
                                                        e.tonemapOperator,image_.pixels,error);
            stats_.resolveMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-done).count();
            return ready_;
        } catch (const std::exception& ex) {
            if (error) *error=ex.what();
            return false;
        }
    }
    bool present(std::string* error) override {
        return ready_ && (!blitter_ || blitter_->blit(image_,error));
    }
    const Rgba8Image* readback() const noexcept override {return ready_ ? &image_ : nullptr;}
    PlayerRenderStats last_stats() const noexcept override {return stats_;}
};
} // namespace
std::unique_ptr<IPlayerRenderer> make_cycles_renderer(IFrameBlitter* blitter,unsigned bounces,bool denoise) {
    return std::make_unique<CyclesRenderer>(blitter,bounces,denoise);
}
} // namespace dve::player
