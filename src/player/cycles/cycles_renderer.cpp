#include "cycles_renderer.hpp"
#include "dve/render/linear_resolve.hpp"
#include "cycles_api.hpp"
#include "dve/rtp_volume_view.hpp"
#include "dve/render/blackbody.hpp"
#include "cycles_material.hpp"
#include "dve/render/atmosphere.hpp"
#include "dve/render/voxel_surface_mesher.hpp"
#include "dve/transform.hpp"
#include "dve/weather_light.hpp"
#include "../lamp_rows.hpp"
#include "../env_switch.hpp"
#include "dve/render/scene_lighting.hpp"
#include "dve/render/light_kinds.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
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
    std::vector<const char*> materialNames;
    std::vector<std::uint32_t> shaders;

    std::vector<api::Image> images;
    std::vector<api::Corner> corners;
    std::unordered_map<unsigned,int> imageIds;

    api::Map map(const CookedPolygonAsset& m,const PolygonMaterialBinding& b,const PolygonTextureBinding& slot) {
        if (!slot.texture) return {};
        const auto& tex=m.textures.at(*slot.texture);
        auto [i,added]=imageIds.emplace(tex.imageIndex,count(images.size()));
        if (added) {
            const auto& im=m.images.at(tex.imageIndex);
            if (!im.width || !im.height || im.width>65536 || im.height>65536 ||
                im.rgba8.size()!=std::size_t(im.width)*im.height*4)
                throw std::runtime_error("Invalid Cycles image dimensions");
            images.push_back({im.rgba8.data(),count(im.width),count(im.height)});
        }
        const auto sampler=tex.samplerIndex ? m.samplers.at(*tex.samplerIndex) : PolygonSampler{};
        return {i->second,slot.texcoord==1 || b.mapping.mappingMode==MaterialMappingMode::UV1,
            slot.colorSpace==PolygonTextureColorSpace::Srgb,
            sampler.wrapS==ImportedWrapMode::ClampToEdge ? 1 : sampler.wrapS==ImportedWrapMode::MirroredRepeat ? 2 : 0,
            sampler.magFilter==ImportedTextureFilter::Nearest};
    }

    api::Mesh convert(const CookedPolygonAsset& m,bool textures,bool exportUV) {
        const int indices = count(m.indices.size());
        if (indices % 3 || std::ranges::any_of(m.indices,[&](auto i){return i>=m.vertices.size();}))
            throw std::runtime_error("Invalid Cycles triangle indices");
        vertices.reserve(m.vertices.size());
        for (const auto& v : m.vertices) vertices.push_back({vec(v.position),vec(v.normal)});
        for (const auto& p : m.materials) {
            materialNames.push_back(p.name.c_str());
            auto a=cycles_material(p);
            if (textures && materials.size()<m.materialBindings.size()) {
                const auto& b=m.materialBindings[materials.size()];
                if (p.blendMode==MaterialBlendMode::Masked) a.cutoff=b.alphaCutoff;
                a.base=map(m,b,b.baseColor);
                a.normal=map(m,b,b.normal);
                a.normalScale=b.normalScale;
                a.orm=map(m,b,b.metallicRoughness);
                a.emissionMap=map(m,b,b.emissive);
                a.opacity=map(m,b,b.opacity);
            }
            materials.push_back(a);
        }
        if (materials.empty()) materials.push_back({{.8F,.8F,.8F},{},0,.5F,1,1,-2});
        shaders.resize(indices/3);
        for (const auto& s : m.submeshes) {
            if (s.firstIndex%3 || s.indexCount%3 || s.firstIndex>m.indices.size() ||
                s.indexCount>m.indices.size()-s.firstIndex || s.materialIndex>=materials.size())
                throw std::runtime_error("Invalid Cycles material range");
            std::fill_n(shaders.begin()+s.firstIndex/3,s.indexCount/3,s.materialIndex);
        }
        if (!images.empty() || exportUV) {
            corners.reserve(indices);
            for (int i=0;i<indices;++i) {
                const auto& v=m.vertices[m.indices[i]];
                const unsigned slot=shaders[i/3];
                const auto uv=[&](Float2 t) {
                    if (slot<m.materialBindings.size())
                        t=transform_texture_coordinates(t,m.materialBindings[slot].mapping.baseTransform);
                    return api::UV{t.x,t.y};
                };
                corners.push_back({{uv(v.texcoord),uv(v.texcoord1)},
                    {v.tangent.x,v.tangent.y,v.tangent.z},v.tangent.w});
            }
        }
        return {vertices.data(),m.indices.data(),shaders.data(),materials.data(),
                count(vertices.size()),indices/3,count(materials.size()),corners.data(),images.data(),count(images.size()),materialNames.empty()?nullptr:materialNames.data()};
    }
};

bool enabled(const char* key) {
    bool valid=true;
    const bool on=env_toggle(key,true,&valid);
    if (!valid) throw std::runtime_error(std::string(key)+" expects 1 or 0");
    return on;
}

std::vector<api::Light> localLights(const RenderEnvironment& e,const render::PolygonCamera& camera) {
    std::vector<api::Light> result;
    if (!enabled("DVE_CYCLES_LIGHTS")) return result;
    constexpr float pi=std::numbers::pi_v<float>;
    for (const auto& light : e.lights) {
        using K=SceneLightKind;
        const auto k=light.kind;
        const bool area=k==K::Quad || k==K::Disc;
        const float energy=light.intensity*render::candle_light_multiplier(light,e.lightingTimeSeconds);
        const float outer=std::clamp(light.outerConeRadians,0.001F,pi*.5F);
        const float smooth=(std::cos(light.innerConeRadians)-std::cos(outer))/std::max(.000001F,1-std::cos(outer));
        api::Light l{k==K::Quad ? api::Kind::Quad : k==K::Disc ? api::Kind::Disc :
                     k==K::Spot ? api::Kind::Spot : api::Kind::Point,
                     vec(light.positionMeters),vec(light.direction),vec(light.edgeU),vec(light.edgeV),
                     vec(multiply(light.color,energy*pi*(area?1.F:4.F))),
                     2*outer,std::clamp(smooth,0.F,1.F),k==K::Candle ? .015F : 0.F};
        result.push_back(l);
        if (area && light.twoSided) {
            l.direction=vec(multiply(light.direction,-1));
            result.push_back(l);
        }
    }
    const auto addLamp=[&](const RenderEnvironment::Lamp& l) {
        if (!(l.strength>0)) return;
        const auto r=lamp_rows(l,camera.position,normalize(subtract(camera.target,camera.position)));
        const auto angle=lamp_spot_angle(r[7]);
        result.push_back({angle ? api::Kind::Spot : api::Kind::Point,
            {r[0],r[1],r[2]},{r[4],r[5],r[6]},{},{},
            vec(multiply(l.color,4*pi*pi*l.strength*r[11]*r[11])),
            angle.value_or(0.F),.25F,l.radiusMeters});
    };
    addLamp(e.lamp);
    for (const auto& more : e.moreLamps) addLamp(more.lamp);
    return result;
}

api::Clouds clouds(const PlayerRenderView& view) {
    using ::rtp::atmo::WeatherPreset;
    if (!view.weather || !enabled("DVE_CYCLES_CLOUDS")) return {};
    const auto preset=*view.weather;
    const auto w=::rtp::atmo::get_weather_preset(preset);
    const auto& d=view.environment.weather;
    const float cover=std::clamp(w.cloud_coverage*d.cover,0.F,1.F);
    if (cover<=0 || d.density<=0) return {};
    const bool sea=preset==WeatherPreset::CloudSea || preset==WeatherPreset::GoldenCloudSea;
    const float base=w.cloud_base_m*d.height;
    const float height=std::clamp(base*.65F,400.F,2200.F);
    // Cycles evaluates the density in local metres. Translating the boundary
    // advects the entire cloud field without re-uploading the shader graph.
    const float requested=view.environment.cloudSteps;
    const float steps=requested>0 ? std::clamp(requested,4.F,256.F) : 24.F;
    return {sea ? -height*1.15F : base,height,sea ? .575F-.16F*cover : .63F-cover*.25F,
            32.F*d.density*std::exp2(d.darkness-1)/height,1.4F/height,
            float(std::fmod(view.weatherSeconds*w.wind_mps*d.wind+weather_seed_meters(d),16000.)),steps};
}

struct Snapshot {
    bool textures=enabled("DVE_CYCLES_TEXTURES");
    bool exportUV=false;
    std::deque<CookedPolygonAsset> voxels;
    std::deque<Geometry> data;
    std::unordered_map<const CookedPolygonAsset*,int> cache;
    std::vector<api::Mesh> meshes;
    std::vector<api::Instance> instances;
    std::vector<const char*> objectNames;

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
            if (textures) (void)render::bind_voxel_texture_maps(cooked);
            mesh = &cooked;
            ++stats.voxelInstances;
        } else if (o.kind==GameGeometryKind::Polygon && mesh) {
            ++stats.polygonInstances;
        } else return;
        if (mesh->indices.empty()) return;
        auto [it,fresh] = cache.emplace(mesh,count(meshes.size()));
        if (fresh) meshes.push_back(data.emplace_back().convert(*mesh,textures,exportUV));
        const auto q = normalize(o.transform.rotation);
        instances.push_back({it->second,vec(rotate(q,{1,0,0})),vec(rotate(q,{0,1,0})),
                            vec(rotate(q,{0,0,1})),vec(o.transform.position),o.id});
        objectNames.push_back(o.name ? o.name->c_str() : "");
    }
};

// The module and its SYCL worker runtime stay loaded for the process lifetime.
// Resolve only beside the running player, independent of the game directory.
struct Plugin { api::Render draw; api::Destroy destroy; api::ReadExr readExr; };
Plugin loadPlugin() {
    static const auto render = [] {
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
        const auto proc = GetProcAddress(dll,"dve_cycles_render_v9");
        const auto destroy = GetProcAddress(dll,"dve_cycles_destroy_v9");
        const auto readExr = GetProcAddress(dll,"dve_cycles_exr_v9");
        if (!proc || !destroy || !readExr) {
            // The static stays uninitialized, so every render retries the
            // load; do not pin the bad module (and bump its refcount) each time.
            FreeLibrary(dll);
            throw std::runtime_error("Incompatible Cycles plugin, rebuild both player and plugin for bridge v9");
        }
        return Plugin{reinterpret_cast<api::Render>(proc),reinterpret_cast<api::Destroy>(destroy),reinterpret_cast<api::ReadExr>(readExr)};
    }();
    return render;
}

class CyclesRenderer final : public IPlayerRenderer {
    IFrameBlitter* blitter_;
    Rgba8Image image_;
    std::vector<float> pixels_;
    PlayerRenderStats stats_{};
    std::string adapter_;
    bool ready_{};
    unsigned bounces_;
    bool denoise_;
    CyclesOptions options_;
    int outputFrame_=1;
    void* state_{};
    api::Destroy destroy_{};
public:
    CyclesRenderer(IFrameBlitter* blitter,unsigned bounces,bool denoise,CyclesOptions options)
        : blitter_(blitter),bounces_(bounces),denoise_(denoise),options_(options),outputFrame_(options.initialPreview ? 0 : 1) {}
    ~CyclesRenderer() override { if (state_) destroy_(state_); }
    std::string_view name() const noexcept override { return "cycles"; }
    PlayerBenchmarkInfo benchmark_info() const override {return {adapter_,true,true,false,false};}
    bool resize(std::uint32_t w,std::uint32_t h,std::string* error) override {
        if (!w || !h || w>8192 || h>8192) {
            if (error) *error="Cycles size must be between 1x1 and 8192x8192";
            return false;
        }
        ready_=false;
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
            const auto plugin=loadPlugin();
            destroy_=plugin.destroy;
            if (options_.shutter.angle>0 && !enabled("DVE_CYCLES_PERSIST"))
                throw std::runtime_error("Cycles motion blur requires DVE_CYCLES_PERSIST enabled");
            if (state_ && !enabled("DVE_CYCLES_PERSIST")) {
                destroy_(state_);
                state_=nullptr;
            }
            Snapshot snapshot;
            snapshot.exportUV=(options_.film.passes & api::Data)!=0;
            for (const auto& o : view.objects) snapshot.addObject(o,stats_);
            auto e=view.environment;
            const auto& camera=view.camera;
            // Always: use_light also settles sun/sky for the light kind, so
            // DVE_CYCLES_LIGHTS=0 drops local lamps without restoring day.
            render::use_light(e);
            const auto lights=localLights(e,camera);
            const auto* device=std::getenv("DVE_CYCLES_DEVICE");
            const std::string_view mode=device ? device : "oneapi";
            if (mode!="cpu" && mode!="oneapi") throw std::runtime_error("DVE_CYCLES_DEVICE must be oneapi or cpu");
            const auto weather=view.weather ? weather_light(*view.weather,e.weather,e.sunDirection,0) : WeatherLight{};
            const auto sky=e.skyMode==SkyMode::Physical ? render::sky_radiance(e,{0,1,0}) : e.skyColor;
            api::Frame f{
                count(image_.width),count(image_.height),options_.samples ? options_.samples : count(std::max(1U,e.pathTraceSamples)),count(bounces_),
                vec(camera.position),vec(camera.target),vec(camera.up),camera.verticalFieldOfViewRadians,
                camera.nearPlane,camera.farPlane,vec(multiply(sky,weather.sky)),vec(normalize(e.sunDirection)),
                vec(multiply(render::sun_irradiance(e),weather.sun*std::numbers::pi_v<float>)),
                2*e.shadowSoftnessRadians,snapshot.meshes.data(),snapshot.instances.data(),
                count(snapshot.meshes.size()),count(snapshot.instances.size()),mode=="cpu",denoise_,
                lights.data(),count(lights.size()),clouds(view),options_.lens,options_.transport};
            const auto path=outputFrame_ ? options_.framePath(outputFrame_) : std::string{};
            f.film=options_.film;
            f.shutter=options_.shutter;
            if (e.hdri) {
                static_assert(sizeof(Float3)==3*sizeof(float));
                const auto& im=e.hdri->image();
                f.world={im.pixels.data(),int(im.width),int(im.height),e.hdri->content_key()};
            }
            std::vector<api::Particle> particles;
            if (const auto* v=view.rtpVolume) {
                for (const auto& p:v->particles) {
                    if (!(p.radius>0 && p.opacity>0)) continue;
                    using Kind=rtp::ParticleKind;
                    const bool wet=p.kind==Kind::Liquid || p.kind==Kind::Droplet;
                    // Approximate a finite streak by overlapping spheres. Equal
                    // endpoints need only one. Cap very long trails per source.
                    const float x=p.tail[0]-p.center[0],y=p.tail[1]-p.center[1],z=p.tail[2]-p.center[2];
                    const int steps=int(std::min(15.f,std::ceil(std::sqrt(x*x+y*y+z*z)/(1.5f*p.radius))));
                    for (int i=0;i<=steps;++i) {
                        const float t=steps ? float(i)/steps : 0;
                        particles.push_back({{p.center[0]+x*t,p.center[1]+y*t,p.center[2]+z*t},
                            {p.color[0],p.color[1],p.color[2]},p.radius,p.opacity,p.emission,wet ? .1f:.6f});
                    }
                }
            }
            f.particles=particles.data();
            f.particleCount=count(particles.size());
            std::vector<api::GasCell> cells;
            if (const auto* v=view.rtpVolume; v && v->valid()) {
                const auto triple=[](const auto& a) {return api::Vec{a[0],a[1],a[2]};};
                const auto& table=render::blackbody_table();
                cells.reserve(v->density.size());
                for (std::size_t i=0;i<v->density.size();++i) {
                    const float smoke=std::max(0.f,v->density[i]*v->smokeExtinction);
                    const float flame=std::max(0.f,v->flame[i]*v->flameExtinction);
                    const auto rgb=render::sample_blackbody_table(table,v->tempK[i]);
                    const auto emit=[&](int channel,float radiance) {
                        const float hot=radiance*v->emissionScale;
                        return smoke*(1-v->smokeAlbedo[channel])*hot+flame*(hot+v->flameGlow[channel]);
                    };
                    cells.push_back({{emit(0,rgb.x),emit(1,rgb.y),emit(2,rgb.z)},smoke,flame});
                }
                f.gas={cells.data(),count(v->gridX),count(v->gridY),count(v->gridZ),
                       triple(v->worldMin),triple(v->worldMax),triple(v->smokeAlbedo)};
            }
            f.film.path=path.empty() ? nullptr : path.c_str();
            f.film.objectNames=snapshot.objectNames.data();
            f.film.catcher=options_.shadowCatcher.empty() ? nullptr : options_.shadowCatcher.c_str();
            f.film.frameNumber=outputFrame_;
            f.film.prepareOnly=outputFrame_>0 && outputFrame_<options_.firstFrame;
            char message[512]{};
            api::Stats update{};
            if (!plugin.draw(&state_,&f,pixels_.data(),&update,message,sizeof(message)))
                throw std::runtime_error(message);
            if (f.film.prepareOnly) {
                ++outputFrame_;
                return true;
            }
            if (update.restored) std::fprintf(stderr,"Cycles resumed frame %d from %s\n",outputFrame_,path.c_str());
            if (env_is_one("DVE_RENDER_AUDIT")) {
                int images=0;
                for (auto& mesh : snapshot.meshes) images+=mesh.imageCount;
                std::fprintf(stderr,"cycles-stats reuse=%d moved=%d deformed=%d images=%d lights=%d clouds=%d clip=%.1f base=%.1f gas=%zu points=%d\n",
                    update.reused,update.moved,update.deformed,images,f.lightCount,int(f.clouds.density>0),f.farClip,f.clouds.base,cells.size(),f.particleCount);
            }
            if (adapter_!=message) {
                adapter_=message;
                std::fprintf(stderr,"Cycles 5.3 adapter=%s device=%s samples=%d bounces=%d denoise=%s polygons=%llu voxels=%llu meshes=%d\n",
                    message,f.cpu?"cpu":"oneapi",f.samples,f.bounces,f.denoise?"oidn":"off",
                    static_cast<unsigned long long>(stats_.polygonInstances),
                    static_cast<unsigned long long>(stats_.voxelInstances),f.meshCount);
            }
            const auto done=std::chrono::steady_clock::now();
            stats_.renderMilliseconds=std::chrono::duration<double,std::milli>(done-start).count();
            if (options_.film.transparent) {
                for (std::size_t i=0;i<pixels_.size();i+=4)
                    if (pixels_[i+3]>0 && pixels_[i+3]<1)
                        for (int c=0;c<3;++c) pixels_[i+c]/=pixels_[i+3];
            }
            if (view.cameraResponse!=std::array<float,3>{1,1,1}) {
                for (std::size_t i=0;i<pixels_.size();i+=4)
                    for (std::size_t c=0;c<3;++c) pixels_[i+c]*=view.cameraResponse[c];
            }
            ready_=render::resolve_bottom_up_rgba(pixels_,image_.width,image_.height,
                e.exposure>0 ? e.exposure : 1.F,e.tonemapOperator,image_.pixels,error);
            stats_.resolveMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-done).count();
            if (ready_ && options_.film.transparent) {
                // Cycles provides associated alpha bottom-up. PNG stores straight alpha.
                for (std::size_t y=0;y<image_.height;++y)
                    for (std::size_t x=0;x<image_.width;++x) {
                        const float a=pixels_[4*((image_.height-1-y)*image_.width+x)+3];
                        image_.pixels[4*(y*image_.width+x)+3]=std::uint8_t(255*std::clamp(a,0.F,1.F)+.5F);
                    }
            }
            if (ready_ && (!path.empty() || !outputFrame_)) ++outputFrame_;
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
EnvironmentImage2D read_world_exr(std::span<const std::byte> bytes) {
    const auto plugin=loadPlugin();
    int width=0,height=0;
    const auto read=[&](void* data) {
        char message[512]{};
        if (!plugin.readExr(bytes.data(),bytes.size(),&width,&height,data,message,sizeof(message)))
            throw std::runtime_error(message);
    };
    read(nullptr);
    EnvironmentImage2D result{unsigned(width),unsigned(height),{}};
    result.pixels.resize(std::size_t(width)*height);
    read(result.pixels.data());
    return result;
}

std::unique_ptr<IPlayerRenderer> make_cycles_renderer(IFrameBlitter* blitter,unsigned bounces,bool denoise,CyclesOptions options) {
    return std::make_unique<CyclesRenderer>(blitter,bounces,denoise,options);
}
} // namespace dve::player
