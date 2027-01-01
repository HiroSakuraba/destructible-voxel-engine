#include "fog_pass.hpp"
#include "dve/crystal_optics.hpp"
#include "dve/render/optical_scene.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <span>

#include "dve/render/atmosphere.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
constexpr std::size_t kVolumeWords = 8U, kLightWords = 2U;
bool finite(Float3 v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
FogFloat4 four(Float3 v, float w = 0.0F) noexcept { return {v.x, v.y, v.z, w}; }
// The fog storage buffer ends with a count and five float4s per segment.
// Rebuilding from the current object spans also handles destructive edits.
struct BeamWriter {
    std::vector<FogFloat4>& data;
    const LaserEmitter& laser;
    float remaining, extinction, phase, transmission{1.0F};

    std::array<LaserEmitter,2> reflected{};
    unsigned count{};

    void mark_hit(const render::LightPathResult& hit,size_t before) {
        if (!hit.landed || data.size()==before) return;
        const auto& end=data[data.size()-4];
        if (length_squared(subtract(hit.position,{end[0],end[1],end[2]}))>1.e-8F) return;
        // A negative tag distinguishes a receiver normal from a ribbon span.
        data[data.size()-2]=four(hit.normal,-1);
    }

    static void reflect(void* context,const render::LightPathSegment& leg) {
        auto& w=*static_cast<BeamWriter*>(context);
        if (w.remaining<.001F || w.count>=w.reflected.size()) return;
        const auto p=w.laser.power, f=leg.throughput;
        const auto power=multiply({p.x*f.x,p.y*f.y,p.z*f.z},w.transmission);
        if (length_squared(power)<1.e-6F*length_squared(p)) return;
        w.reflected[w.count++]={leg.start,leg.direction,power,w.laser.width,w.remaining};
    }

    static void append(void* context, const render::LightPathSegment& segment) {
        auto& w = *static_cast<BeamWriter*>(context);
        const float d = std::min(w.remaining, segment.distance);
        w.remaining -= d;
        if (!segment.air || d < 1.e-5F) return;
        const auto a = segment.start, v = segment.direction, p = segment.throughput, rgb = w.laser.power;
        w.data.push_back(four(a, w.laser.width));
        w.data.push_back({a.x + d*v.x, a.y + d*v.y, a.z + d*v.z, w.extinction});
        w.data.push_back({rgb.x*p.x*w.transmission, rgb.y*p.y*w.transmission, rgb.z*p.z*w.transmission, w.phase});
        w.data.push_back({}); w.data.push_back({});
        w.transmission *= std::exp(-d*w.extinction);
    }
};

struct SunExit {
    Float3 a{}, b{}, power{};
    unsigned interfaces{};
    bool valid{};
};

void ribbon(std::vector<FogFloat4>& words,const SunExit& l,const SunExit& r,float width,float sigma,float phase,float angularSigma) {
    if (!l.valid || !r.valid || l.interfaces!=r.interfaces) return;
    const auto a=multiply(add(l.a,r.a),.5F),b=multiply(add(l.b,r.b),.5F);
    if (length_squared(subtract(a,b))<1.e-6F) return;
    words.push_back(four(a,width));
    words.push_back(four(b,sigma));
    words.push_back(four(multiply(add(l.power,r.power),.5F),phase));
    words.push_back(four(multiply(subtract(r.a,l.a),.5F),1));
    words.push_back(four(multiply(subtract(r.b,l.b),.5F),angularSigma));
}

// Trace a narrow sheet through the refractive bounds. Pair only consecutive
// exits of the same branch depth, never across gaps in the silhouette.
void sun_ribbons(const PlayerRenderView& view,const render::OpticalScene& scene,
                 std::vector<FogFloat4>& words,float sunShare) {
    const auto& e=view.environment;
    const auto toward=normalize(e.sunDirection);
    const auto sun=multiply(render::sun_irradiance(e),sunShare);
    if (length_squared(sun)<=1.e-10F || length_squared(toward)<.9F) return;
    const float sigma=e.volumetricFogDensityPerMeter;
    const float phase=std::clamp(e.volumetricFogAnisotropy,-.98F,.98F);
    const float reach=std::min(16.F,e.volumetricFogMaxDistanceMeters);
    Float3 lo{},hi{};
    if (scene.refractive_bounds(lo,hi)) {
        const auto center=multiply(add(lo,hi),.5F);
        const float radius=.5F*length(subtract(hi,lo));
        const auto side=std::abs(toward.x)>.95F ? normalize(Float3{-toward.y,toward.x,0})
                                                : normalize(Float3{0,-toward.z,toward.y});
        const float step=radius*.2F;
        constexpr float wavelengths[]={660,610,575,535,495,445};
        constexpr Float3 weights[]={{.50F,0,0},{.35F,.1F,0},{.15F,.25F,0},
                                     {0,.45F,.05F},{0,.2F,.35F},{0,0,.60F}};
        const bool fast=view.rgb_caustics();
        const int halfRows=view.caustics==CausticMode::Quality ? 2 : 0;
        const auto across=normalize(Float3{toward.y*side.z-toward.z*side.y,
                                          toward.z*side.x-toward.x*side.z,
                                          toward.x*side.y-toward.y*side.x});
        constexpr float rgbNm[]={638,532,450};
        constexpr Float3 rgbWeights[]={{1,0,0},{0,1,0},{0,0,1}};
        // A uniform solar disk has per-axis standard deviation equal to half its radius.
        const float angularSigma=view.caustics==CausticMode::Project ? 0.F : .5F*render::kSunAngularRadius;
        // A central strip can land on a ridge or undergo total internal
        // reflection. In one-strip modes search outward until a row has
        // neighbouring exits. Never accumulate extra power from failed rows.
        constexpr int rows[]={0,-1,1,-2,2};
        const auto before=words.size();
        for (int row : rows) {
          if (!halfRows && words.size()!=before) break;
          const auto rowCenter=add(center,multiply(across,float(row)*step));
          for (int color=0;color<(fast?3:6);++color) {
            SunExit previous;
            for (int i=-4;i<=4;++i) {
                const auto origin=add(add(rowCenter,multiply(side,float(i)*step)),multiply(toward,radius+.01F));
                SunExit edge;
                render::LightPathSettings path;
                path.context=&edge;
                path.maximumDistance=2*radius+reach+.02F;
                path.wavelengthNm=fast ? rgbNm[color] : wavelengths[color];
                path.segment=[](void* ctx,const render::LightPathSegment& leg) {
                    auto& exit=*static_cast<SunExit*>(ctx);
                    if (!leg.air) { ++exit.interfaces; exit.valid=false; return; }
                    if (!exit.interfaces || leg.distance<=.001F) return;
                    exit.a=leg.start;
                    exit.b=add(leg.start,multiply(leg.direction,leg.distance));
                    exit.power=leg.throughput;
                    exit.valid=true;
                };
                (void)render::follow_light_transmitted(scene,origin,multiply(toward,-1),path);
                if (edge.valid) {
                    const auto d=subtract(edge.b,edge.a);
                    if (length(d)>reach) edge.b=add(edge.a,multiply(normalize(d),reach));
                    const auto p=edge.power;
                    const auto w=fast ? rgbWeights[color] : weights[color];
                    edge.power=multiply({w.x*p.x*sun.x,w.y*p.y*sun.y,w.z*p.z*sun.z},step*step/float(2*halfRows+1));
                }
                if (length(subtract(previous.a,edge.a))<3*step)
                    ribbon(words,previous,edge,std::clamp(.1F*step,.002F,.06F),sigma,phase,angularSigma);
                previous=edge;
            }
          }
        }
    }

}

// Build a projector-view first-hit map from the current optical geometry.
// Each texel stores linear reflected radiance, axial depth and a receiver
// plane relative to the projector. Test the plane across the texel footprint
// so grazing surfaces stay lit without a large depth bias on thin blockers.
bool pack_slide(const SlideProjector& p,const render::OpticalScene& scene,
                std::vector<FogFloat4>& words,FogConstants& c) {
    const auto dot=[](Float3 a,Float3 b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    const auto n=p.side;
    if (n<2 || n>256 || p.linearRGB.size()!=n*n || !(p.fovDegrees>=1 && p.fovDegrees<=150) ||
        !(p.power>=0 && p.power<=10000) || !(p.range>.01F && p.range<=10000) ||
        !finite(p.position) || !finite(p.direction) || !finite(p.up)) return false;
    const auto cross=[](Float3 a,Float3 b) {
        return Float3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    };
    if (!(length_squared(p.direction)>1.e-10F && length_squared(p.direction)<1.e12F)) return false;
    const auto f=normalize(p.direction);
    auto r=cross(f,p.up);
    if (!(length_squared(r)>1.e-10F && length_squared(r)<1.e12F)) return false;
    r=normalize(r);
    const auto down=cross(f,r);
    const float scale=2.F*std::tan(p.fovDegrees*.00872664626F);
    c.projector[0]=four(p.position,static_cast<float>(n));
    c.projector[1]=four(f,static_cast<float>(words.size()));
    c.projector[2]=four(r,scale);
    c.projector[3]=four(down,p.range);
    words.reserve(words.size()+2*n*n);
    for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
        const auto rgb=p.linearRGB[y*n+x];
        if (!finite(rgb) || std::min({rgb.x,rgb.y,rgb.z})<0 || std::max({rgb.x,rgb.y,rgb.z})>1) return false;
        FogFloat4 value{}, plane{};
        if (p.power>0 && length_squared(rgb)>0) {
            const auto ray=normalize(add(f,add(multiply(r,scale*((x+.5F)/n-.5F)),
                                             multiply(down,scale*((y+.5F)/n-.5F)))));
            // Step through up to 4 transmissive interfaces (glass lenses / soap bubbles) with Fresnel
            // transmission & Beer-Lambert tint until landing on the opaque receiver behind them.
            Float3 curOrigin = p.position;
            Float3 throughput{1.0F, 1.0F, 1.0F};
            float remaining = p.range;
            float totalDist = 0.0F;
            for (unsigned bounce = 0U; bounce < 4U && remaining > 1.0e-4F; ++bounce) {
                const auto hit = scene.trace(curOrigin, ray, remaining);
                if (!hit) break;
                totalDist += hit->distance;
                const VoxelMaterialDefinition* m = hit->material;
                if (m != nullptr && m->transmission > 0.01F && bounce < 3U) {
                    const float cosI = std::clamp(std::abs(dot(ray, hit->geometricNormal)), 0.0F, 1.0F);
                    const float ior = std::max(m->indexOfRefraction, 1.001F);
                    const float f0 = ((ior - 1.0F) / (ior + 1.0F)) * ((ior - 1.0F) / (ior + 1.0F));
                    const float fres = f0 + (1.0F - f0) * std::pow(1.0F - cosI, 5.0F);
                    const float passFrac = std::clamp(m->transmission * (1.0F - fres), 0.0F, 1.0F);
                    Float3 absorb{1.0F, 1.0F, 1.0F};
                    if (m->attenuationDistanceMeters > 1.0e-4F) {
                        const float k = std::min(hit->distance, 0.25F) / m->attenuationDistanceMeters;
                        absorb = {
                            std::pow(std::clamp(m->attenuationColor.x, 1.0e-3F, 1.0F), k),
                            std::pow(std::clamp(m->attenuationColor.y, 1.0e-3F, 1.0F), k),
                            std::pow(std::clamp(m->attenuationColor.z, 1.0e-3F, 1.0F), k),
                        };
                    }
                    throughput = {throughput.x * passFrac * absorb.x, throughput.y * passFrac * absorb.y, throughput.z * passFrac * absorb.z};
                    curOrigin = add(curOrigin, multiply(ray, hit->distance + 1.0e-3F));
                    remaining -= hit->distance + 1.0e-3F;
                    continue;
                }
                const auto tint = m ? m->baseColor : Float4{1, 1, 1, 1};
                const float gain = p.power * std::abs(dot(ray, hit->geometricNormal)) /
                                   (3.14159265F * std::max(.01F, totalDist * totalDist));
                plane = four(hit->geometricNormal, totalDist * dot(ray, hit->geometricNormal));
                value = {
                    rgb.x * throughput.x * tint.x * gain,
                    rgb.y * throughput.y * tint.y * gain,
                    rgb.z * throughput.z * tint.z * gain,
                    totalDist * dot(ray, f),
                };
                break;
            }
        }
        words.push_back(value);
        words.push_back(plane);
    }
    return true;
}

bool pack_beams(const PlayerRenderView& view, FogConstants& c, SlideCache& cache, bool beams, std::vector<FogFloat4>& words, float sunShare, BeamFieldStats& stats, std::string* error) {
    const auto fail = [&](const char* text) { if (error) *error = text; return false; };
    if (beams && view.lasers.size() > 8) return fail("R3V supports up to eight emitters");
    std::vector<std::vector<VoxelMaterialDefinition>> crystalMaterials;
    std::vector<render::VoxelReferenceInstance> voxels;
    std::vector<render::OpticalPolygonInstance> polygons;
    static const auto palette = [] {
        std::array<VoxelMaterialDefinition, 256> result{};
        for (std::size_t id = 0; id < result.size(); ++id)
            result[id] = default_voxel_material(static_cast<MaterialId>(id));
        return result;
    }();
    for (const auto& obj : view.objects) {
        if (!obj.enabled) continue;
        if (obj.kind == GameGeometryKind::Voxel && obj.voxels) {
            const auto s = obj.voxelScale;
            const float m = obj.voxelSizeMeters > 0.0F ? obj.voxelSizeMeters : kDefaultMetersPerVoxel;
            std::span<const VoxelMaterialDefinition> materials = obj.materials;
            if (materials.empty()) materials = palette;
            if (view.sun_caustics() && obj.crystals && obj.crystals->shadow) {
                auto& copy=crystalMaterials.emplace_back(materials.begin(),materials.end());
                for (std::size_t i=0;i<copy.size();++i)
                    if (obj.crystals->is_clear(i) && copy[i].transmission==0) copy[i].transmission=.98F;
                materials=copy;
            }
            voxels.push_back({obj.id, obj.voxels, obj.transform, materials, true, {s.x*m, s.y*m, s.z*m}});
        } else if (obj.kind == GameGeometryKind::Polygon && obj.polygon) {
            polygons.push_back({obj.id, obj.polygon, obj.transform, true});
        }
    }
    // Reuse a projector map across camera moves and stereo eyes only when
    // all geometry is cooked and rigid. Editable voxels and poses always trace.
    bool cacheable=view.projector && voxels.empty() && !polygons.empty();
    std::vector<std::uint64_t> key;
    if (cacheable) {
        for (const auto& poly:polygons) {
            if (!poly.asset->contentHash || poly.asset->deformation) { cacheable=false; break; }
            key.push_back(poly.asset->contentHash);
            const auto& [pos,rot]=poly.transform;
            for (float v:{pos.x,pos.y,pos.z,rot.x,rot.y,rot.z,rot.w})
                key.push_back(std::bit_cast<std::uint32_t>(v));
        }
    }
    if (cacheable) {
        const auto& p=*view.projector;
        key.push_back(p.side);
        for (float v:{p.position.x,p.position.y,p.position.z,p.direction.x,p.direction.y,p.direction.z,
                      p.up.x,p.up.y,p.up.z,p.fovDegrees,p.power,p.range})
            key.push_back(std::bit_cast<std::uint32_t>(v));
        if (cache.key==key && cache.pixels.size()==p.linearRGB.size() &&
            std::memcmp(p.linearRGB.data(),cache.pixels.data(),p.linearRGB.size_bytes())==0) {
            c.projector=cache.constants;
            c.projector[1][3]=static_cast<float>(words.size());
            words.insert(words.end(),cache.map.begin(),cache.map.end());
            if (!beams) return true;
        }
    }
    const render::OpticalScene scene(voxels, polygons, 1.0F);
    if (view.projector && c.projector[0][3]==0) {
        const auto start=words.size();
        if (!pack_slide(*view.projector,scene,words,c)) return fail("Invalid slide projector");
        if (cacheable) {
            cache.key=std::move(key);
            cache.constants=c.projector;
            const auto pixels=view.projector->linearRGB;
            cache.pixels.assign(pixels.begin(),pixels.end());
            cache.map.assign(words.begin()+start,words.end());
        }
    }
    if (!beams) return true;
    const auto base = words.size();
    c.distanceColor[3]=static_cast<float>(base);
    words.push_back({});
    for (const auto& laser : view.lasers) {
        const auto v = laser.direction, p = laser.power;
        const float len = std::hypot(v.x, v.y, v.z);
        if (!finite(laser.origin) || !finite(v) || !finite(p) || !(len > 1.e-6F && len < 1.e6F) ||
            !(laser.width >= 0.001F && laser.width <= 1.0F && laser.range > 0 && laser.range <= 10000.0F) ||
            std::min({p.x,p.y,p.z}) < 0) return fail("Invalid R3V emitter");
        const auto trace=[&](const LaserEmitter& source,float wavelength) {
            const auto start=words.size();
            BeamWriter writer{words,source,source.range,view.environment.volumetricFogDensityPerMeter,
                              std::clamp(view.environment.volumetricFogAnisotropy,-.98F,.98F)};
            render::LightPathSettings settings;
            settings.maximumDistance=source.range;
            settings.wavelengthNm=wavelength;
            settings.segment=BeamWriter::append;
            settings.context=&writer;
            settings.reflection=BeamWriter::reflect;
            const auto hit=render::follow_light_transmitted(scene,source.origin,v,settings);
            writer.mark_hit(hit,start);
            settings.reflection=nullptr;
            for (unsigned i=0;i<writer.count;++i) {
                const auto& bounce=writer.reflected[i];
                BeamWriter branch{words,bounce,bounce.range,writer.extinction,writer.phase};
                settings.maximumDistance=bounce.range;
                settings.context=&branch;
                const auto first=words.size();
                branch.mark_hit(render::follow_light_transmitted(scene,bounce.origin,bounce.direction,settings),first);
            }
            stats.reflectedPaths+=writer.count;
            return hit.refractions;
        };
        if (p.x==0 && p.y==0 && p.z==0) continue;
        const auto start=words.size();
        const float wavelength=p.x>0 ? 638.F : (p.y>0 ? 532.F : 450.F);
        // Split a mixed source only when it actually traverses a dielectric.
        const auto priorReflections=stats.reflectedPaths;
        if (trace(laser,wavelength) && (int(p.x>0)+int(p.y>0)+int(p.z>0)>1)) {
            words.resize(start);
            stats.reflectedPaths=priorReflections; // discard the spectral probe
            auto line=laser;
            if (view.sun_caustics() && !view.rgb_caustics() && p.x==p.y && p.y==p.z) {
                // A neutral source in caustic mode approximates a continuous spectrum.
                // Preserve the input integral in each channel.
                line.power={.5F*p.x,0,0}; trace(line,660);
                line.power={.35F*p.x,.1F*p.y,0}; trace(line,610);
                line.power={.15F*p.x,.25F*p.y,0}; trace(line,575);
                line.power={0,.45F*p.y,.05F*p.z}; trace(line,535);
                line.power={0,.2F*p.y,.35F*p.z}; trace(line,495);
                line.power={0,0,.6F*p.z}; trace(line,445);
                continue;
            }
            if (p.x>0) { line.power={p.x,0,0}; trace(line,638); }
            if (p.y>0) { line.power={0,p.y,0}; trace(line,532); }
            if (p.z>0) { line.power={0,0,p.z}; trace(line,450); }
        }
    }
    // Spectral samples share the incoming leg and often the first reflection.
    // Their scattering and impact contributions are linear in RGB power.
    // Compare all other words exactly so nearby refracted legs remain separate.
    const auto end=words.size();
    size_t next=base+1;
    for (size_t k=next;k<end;k+=5) {
        size_t j=base+1;
        for (;j<next;j+=5) {
            if (words[j]==words[k] && words[j+1]==words[k+1] && words[j+2][3]==words[k+2][3] &&
                words[j+3]==words[k+3] && words[j+4]==words[k+4]) break;
        }
        if (j<next) {
            for (unsigned channel=0;channel<3;++channel) words[j+2][channel]+=words[k+2][channel];
        } else {
            if (next!=k) std::copy_n(words.begin()+k,5,words.begin()+next);
            next+=5;
        }
    }
    words.resize(next);
    if (view.sun_caustics()) sun_ribbons(view,scene,words,sunShare);
    stats.sunRibbons=static_cast<std::uint32_t>((words.size()-next)/5);
    stats.segments=static_cast<std::uint32_t>((words.size()-base-1)/5);
    words[base][0]=static_cast<float>(stats.segments);
    return true;
}

float component(Float3 v, int axis) noexcept { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

// Rows that take a world point into the space of a transform and its scale.
std::array<FogFloat4, 3> into_rows(const RigidTransform& t, Float3 scale) noexcept {
    const Float3 x = inverse_transform_vector(t, {1, 0, 0}), y = inverse_transform_vector(t, {0, 1, 0}), z = inverse_transform_vector(t, {0, 0, 1}),
                 o = inverse_transform_point(t, {0, 0, 0});
    std::array<FogFloat4, 3> rows{};
    for (int i = 0; i < 3; ++i) {
        const float s = component(scale, i);
        rows[static_cast<std::size_t>(i)] = {component(x, i) / s, component(y, i) / s, component(z, i) / s, component(o, i) / s};
    }
    return rows;
}

struct Box { Float3 low{}, high{}; };
Box join(const Box& a, const Box& b) noexcept {
    return {{std::min(a.low.x, b.low.x), std::min(a.low.y, b.low.y), std::min(a.low.z, b.low.z)},
            {std::max(a.high.x, b.high.x), std::max(a.high.y, b.high.y), std::max(a.high.z, b.high.z)}};
}

struct TreeBuilder {
    const std::vector<GaborVolumePrimitive>& primitives;
    std::vector<Box> boxes;
    std::vector<std::uint32_t> order;
    std::vector<FogFloat4>& nodes;
    std::uint32_t build(std::uint32_t first, std::uint32_t count) {
        const auto index = static_cast<std::uint32_t>(nodes.size() / 2U);
        nodes.resize(nodes.size() + 2U);
        Box box = boxes[order[first]];
        for (std::uint32_t i = first + 1U; i < first + count; ++i) box = join(box, boxes[order[i]]);
        std::uint32_t a = first, b = count;
        if (count > 4U) {
            const Float3 e = subtract(box.high, box.low);
            const int axis = e.x > e.y ? (e.x > e.z ? 0 : 2) : (e.y > e.z ? 1 : 2);
            const std::uint32_t half = count / 2U;
            const auto at = [&](std::uint32_t v) { return order.begin() + static_cast<std::ptrdiff_t>(v); };
            std::nth_element(at(first), at(first + half), at(first + count), [&](std::uint32_t l, std::uint32_t r) {
                const float x = component(primitives[l].center, axis), y = component(primitives[r].center, axis);
                return x != y ? x < y : l < r;
            });
            a = build(first, half);
            b = build(first + half, count - half) | 0x80000000U;
        }
        nodes[index * 2U] = four(box.low, std::bit_cast<float>(a));
        nodes[index * 2U + 1U] = four(box.high, std::bit_cast<float>(b));
        return index;
    }
};
} // namespace

bool FogVolumePacker::pack(std::span<const render::CpuFogVolume> volumes, const render::CpuFogSettings& settings, std::string* error) {
    const auto fail = [&](const char* text) { if (error) *error = text; return false; };
    if (volumes.size() > 32U) return fail("fog supports at most 32 simultaneous volumes");
    if (settings.lights.size() > 32U) return fail("fog supports at most 32 lights");
    ++call_;
    last_.swap(words_);
    words_.clear();
    std::vector<const render::CpuFogVolume*> shown;
    for (const render::CpuFogVolume& v : volumes) {
        if (!v.visible) continue;
        if (v.asset == nullptr || !v.asset->validate() || !finite(v.scale) || v.scale.x <= 0.0F || v.scale.y <= 0.0F || v.scale.z <= 0.0F ||
            !finite(v.transform.position) || !std::isfinite(v.sampleStepMeters) || v.sampleStepMeters < 0.0F) return fail("Invalid fog volume");
        if (!v.asset->primitives.empty()) shown.push_back(&v);
    }
    volumes_ = static_cast<std::uint32_t>(shown.size());
    words_.resize(shown.size() * kVolumeWords + settings.lights.size() * kLightWords);
    for (std::size_t i = 0; i < settings.lights.size(); ++i) {
        const render::CpuFogLight& light = settings.lights[i];
        if (!finite(light.position) || !finite(light.color) || !(light.intensity >= 0.0F) || !(light.rangeMeters > 0.0F)) return fail("Invalid fog light");
        words_[shown.size() * kVolumeWords + i * kLightWords] = four(light.position, light.rangeMeters);
        words_[shown.size() * kVolumeWords + i * kLightWords + 1U] = four(multiply(light.color, light.intensity));
    }
    std::map<const GaborVolumeAsset*, std::array<std::uint32_t, 2>> placed;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const render::CpuFogVolume& v = *shown[i];
        const GaborVolumeAsset& asset = *v.asset;
        auto [spot, fresh] = placed.try_emplace(&asset);
        if (fresh) {
            const std::uint64_t key = asset.contentHash;
            auto found = trees_.find(key);
            if (key == 0U || found == trees_.end()) {   // an asset without a stamp may have changed
                Tree tree;
                TreeBuilder builder{asset.primitives, {}, {}, tree.nodes};
                builder.boxes.reserve(asset.primitives.size());
                for (const GaborVolumePrimitive& p : asset.primitives) {
                    const Float3 a = rotate(p.rotation, {p.scale.x * p.extent, 0, 0}), b = rotate(p.rotation, {0, p.scale.y * p.extent, 0}), c = rotate(p.rotation, {0, 0, p.scale.z * p.extent});
                    const Float3 half{std::abs(a.x) + std::abs(b.x) + std::abs(c.x) + 1.0e-5F, std::abs(a.y) + std::abs(b.y) + std::abs(c.y) + 1.0e-5F, std::abs(a.z) + std::abs(b.z) + std::abs(c.z) + 1.0e-5F};
                    builder.boxes.push_back({subtract(p.center, half), add(p.center, half)});
                }
                builder.order.resize(asset.primitives.size());
                std::iota(builder.order.begin(), builder.order.end(), 0U);
                (void)builder.build(0U, static_cast<std::uint32_t>(builder.order.size()));
                for (const std::uint32_t id : builder.order) {
                    const GaborVolumePrimitive& p = asset.primitives[id];
                    const Float3 scale{std::max(1.0e-6F, p.scale.x), std::max(1.0e-6F, p.scale.y), std::max(1.0e-6F, p.scale.z)};
                    RigidTransform place;
                    place.position = p.center; place.rotation = p.rotation;
                    for (const FogFloat4& row : into_rows(place, scale)) tree.primitives.push_back(row);
                    tree.primitives.push_back({std::max(0.0F, p.opacity) * gabor_lod_weight(p, 256.0F, asset.material.lodBias), p.frequency, p.extent * p.extent, 0.0F});
                }
                found = trees_.insert_or_assign(key, std::move(tree)).first;
            }
            found->second.used = call_;
            spot->second[0] = static_cast<std::uint32_t>(words_.size());
            words_.insert(words_.end(), found->second.nodes.begin(), found->second.nodes.end());
            spot->second[1] = static_cast<std::uint32_t>(words_.size());
            words_.insert(words_.end(), found->second.primitives.begin(), found->second.primitives.end());
        }
        float step = settings.adaptiveSampling ? v.sampleStepMeters : 0.0F;
        if (settings.adaptiveSampling && step == 0.0F) {
            step = std::numeric_limits<float>::max();
            for (const GaborVolumePrimitive& p : asset.primitives) step = std::min(step, 0.5F * std::min({p.scale.x, p.scale.y, p.scale.z}) / std::max(1.0F, p.frequency));
            step *= std::min({v.scale.x, v.scale.y, v.scale.z});
        }
        const GaborVolumeMaterial& m = asset.material;
        FogFloat4* at = words_.data() + i * kVolumeWords;
        const auto rows = into_rows(v.transform, v.scale);
        std::copy(rows.begin(), rows.end(), at);
        at[3] = four(asset.boundsMinimum, m.maximumRayDistance);
        at[4] = four(asset.boundsMaximum, step);
        at[5] = four(m.albedoTint, m.anisotropy);
        at[6] = four(multiply(m.emissionColor, m.emissionIntensity), m.densityMultiplier);
        at[7] = {std::bit_cast<float>(spot->second[0]), std::bit_cast<float>(spot->second[1]), 0.0F, 0.0F};
    }
    std::erase_if(trees_, [&](const auto& t) { return t.second.used + 120U < call_; });
    if (words_.empty()) words_.push_back({});
    // As bits: whole numbers are stored in the floats, and some of those are not equal to themselves
    if (words_.size() != last_.size() || std::memcmp(words_.data(), last_.data(), words_.size() * sizeof(FogFloat4)) != 0) ++revision_;
    return true;
}

bool fog_wanted(const PlayerRenderView& view) noexcept {
    const bool distance = view.environment.fogDensityPerMeter > 0.0F && !(view.ocean != nullptr && view.waterVolume != nullptr);   // the water dims what lies in it by itself
    return view.projector.has_value() || view.environment.volumetricFogDensityPerMeter > 0.0F || distance || !view.fogVolumes.empty();
}
bool fog_needs_scene_grid(const PlayerRenderView& view) noexcept {
    return view.environment.volumetricFogDensityPerMeter > 0.0F || (!view.fogVolumes.empty() && view.fogSettings.enabled && view.fogSettings.scattering);
}

FogPass::~FogPass() {
    std::string ignored;
    release_targets();
    for (Slot& s : slots_) {
        if (s.group) (void)device_->destroy_bind_group(s.group, &ignored);
        if (s.fieldGroup) (void)device_->destroy_bind_group(s.fieldGroup,&ignored);
        if (s.fieldInput) (void)device_->destroy_buffer(s.fieldInput,&ignored);
        if (s.constants) (void)device_->destroy_buffer(s.constants, &ignored);
        if (s.data) (void)device_->destroy_buffer(s.data, &ignored);
    }
    if (noGrid_) (void)device_->destroy_buffer(noGrid_, &ignored);
    if (beamPipeline_) (void)device_->destroy_graphics_pipeline(beamPipeline_, &ignored);
    if (pipeline_) (void)device_->destroy_graphics_pipeline(pipeline_, &ignored);
    if (field_) (void)device_->destroy_buffer(field_,&ignored);
    if (splat_) (void)device_->destroy_compute_pipeline(splat_,&ignored);
    if (fieldLayout_) (void)device_->destroy_bind_group_layout(fieldLayout_,&ignored);
    if (beamLayout_) (void)device_->destroy_bind_group_layout(beamLayout_,&ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

void FogPass::release_targets() {
    std::string ignored;
    for (Slot& s : slots_) if (s.group) { (void)device_->destroy_bind_group(s.group, &ignored); s.group = {}; }   // they hold the old depth
    if (view_) (void)device_->destroy_texture_view(view_, &ignored);
    if (texture_) (void)device_->destroy_texture(texture_, &ignored);
    view_ = {}; texture_ = {};
}

bool FogPass::resize(std::uint32_t width, std::uint32_t height, std::string* error) {
    release_targets();
    rhi::TextureDesc desc;
    desc.format = rhi::TextureFormat::RGBA16Float;
    desc.width = width; desc.height = height;
    desc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
    desc.initialState = rhi::ResourceState::ShaderRead;
    desc.debugName = "player fog";
    texture_ = device_->create_texture(desc, error);
    if (!texture_) return false;
    view_ = device_->create_texture_view({texture_, 0U, 1U, 0U, 1U, "player fog view"}, error);
    width_ = width; height_ = height;
    return static_cast<bool>(view_);
}

bool FogPass::record(const PlayerRenderView& view, const FogFrame& frame, BeamFieldStats& stats, std::string* error) {
    stats={};
    const RenderEnvironment& e = view.environment;
    const bool beams = view.caustics != CausticMode::Off && (view.sun_caustics() || !view.lasers.empty()) && e.volumetricFogDensityPerMeter > 0.0F;
    constexpr std::size_t fieldBytes=48*48*48*sizeof(FogFloat4);
    constexpr std::size_t inputBytes=2048*sizeof(FogFloat4);
    auto& selectedLayout=beams ? beamLayout_ : layout_;
    auto& selected = beams ? beamPipeline_ : pipeline_;
    if (!selected) {
        rhi::BindGroupLayoutDesc layout;
        layout.debugName = "player fog layout";
        constexpr auto fragment = rhi::ShaderStage::Fragment;
        layout.bindings = {{0U, rhi::BindingType::SampledTexture, fragment}, {1U, rhi::BindingType::UniformBuffer, fragment},
                           {2U, rhi::BindingType::StorageBufferReadOnly, fragment}, {3U, rhi::BindingType::StorageBufferReadOnly, fragment},
                           {4U, rhi::BindingType::StorageBufferReadOnly, fragment}, {5U, rhi::BindingType::SampledTexture, fragment},
                           {6U, rhi::BindingType::SampledTexture, fragment}};
        if (beams) layout.bindings.push_back({7U,rhi::BindingType::StorageBufferReadOnly,fragment});
        if (!selectedLayout) selectedLayout=device_->create_bind_group_layout(layout,error);
        if (!selectedLayout) return false;
        const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
        rhi::GraphicsPipelineDesc desc;
        desc.debugName = "player fog";
        desc.vertexBytecode = bytes(shader_blobs::player_present_vs());
        desc.fragmentBytecode = bytes(beams ? shader_blobs::player_r3v_ps() : shader_blobs::player_fog_ps());
        desc.bindGroupLayouts = {selectedLayout};
        desc.colorFormat = rhi::TextureFormat::RGBA16Float;
        desc.depthFormat = std::nullopt;
        desc.cullMode = rhi::CullMode::Disabled;
        desc.depthTest = false;
        desc.depthWrite = false;
        selected = device_->create_graphics_pipeline(desc, error);
        if (!selected) return false;
    }
    const bool volumes = !view.fogVolumes.empty() && view.fogSettings.enabled;
    if (!packer_.pack(volumes ? view.fogVolumes : std::span<const render::CpuFogVolume>{}, view.fogSettings, error)) return false;

    // Distance fog alone never builds the scene grid, but the bind group still needs a buffer
    if (!frame.gridCells && !noGrid_) {
        noGrid_ = device_->create_buffer({256U, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player fog no grid", rhi::ResourceState::ShaderRead}, error);
        if (!noGrid_) return false;
    }
    const rhi::BufferHandle gridCells = frame.gridCells ? frame.gridCells : noGrid_;
    const std::size_t gridCellBytes = frame.gridCells ? frame.gridCellBytes : 256U;
    slot_ = (slot_ + 1U) % kFrames;
    Slot& slot = slots_[slot_];
    std::string ignored;
    if (!slot.constants) {
        slot.constants = device_->create_buffer({sizeof(FogConstants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player fog constants", rhi::ResourceState::ShaderRead}, error);
        if (!slot.constants) return false;
    }
    std::vector<FogFloat4> combined,key;
    bool refresh=false;
    FogConstants c{};
    const bool dynamicData=beams || view.projector.has_value();
    if (dynamicData) {
        combined = packer_.words();
        if (!pack_beams(view, c, slideCache_, beams, combined, frame.sunShare, stats, error)) return false;
    }
    if (beams) {
        const auto base=static_cast<std::size_t>(c.distanceColor[3]);
        auto& header=combined[base];
        // Snapping each eye independently thrashes the field near half-metre
        // boundaries. Only share the field center, never the eye ray or depth.
        auto center=frame.cameraPosition;
        if (view.voxelLodOtherEye) {
            const auto other=view.voxelLodOtherEye->position;
            if (finite(other) && length_squared(subtract(center,other))<=.25F)
                center=multiply(add(center,other),.5F);
        }
        header[1]=std::round(center.x);
        header[2]=std::round(center.y);
        header[3]=std::round(center.z);
        if (!field_) {
            field_=device_->create_buffer({fieldBytes,rhi::BufferUsage::Storage,rhi::MemoryDomain::DeviceLocal,
                "R3V halo and bins",rhi::ResourceState::ShaderRead},error);
            if (!field_) return false;
        }
        if (header[0]>=4.F) {
            key.push_back(header);
            key.push_back({e.volumetricFogDensityPerMeter,e.volumetricFogHeightFalloffPerMeter,e.volumetricFogBaseHeightMeters,0});
            key.insert(key.end(),combined.begin()+base+1,combined.end());
            refresh=key!=fieldKey_;
            stats.rebuilt=refresh;
            stats.reused=!refresh;
        }
    }
    if (!frame.atlas) {
        if (error) *error = "FogPass requires a valid shadow atlas";
        return false;
    }
    const auto& words = dynamicData ? combined : packer_.words();
    const std::size_t bytes = words.size() * sizeof(FogFloat4);
    const bool larger = slot.dataBytes < bytes;
    if (slot.group && (slot.beams!=beams || larger || !(slot.gridCells == gridCells) || slot.gridCellBytes != gridCellBytes || !(slot.atlas == frame.atlas->depthAtlasView))) {
        device_->before_reuse();
        (void)device_->destroy_bind_group(slot.group, &ignored);
        slot.group = {};
    }
    if (larger) {
        if (slot.data) { device_->before_reuse(); (void)device_->destroy_buffer(slot.data, &ignored); slot.data = {}; slot.dataBytes = 0U; }
        const std::size_t capacity = std::max<std::size_t>(bytes + bytes / 2U, 1024U);
        slot.data = device_->create_buffer({capacity, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player fog volumes", rhi::ResourceState::ShaderRead}, error);
        if (!slot.data) return false;
        slot.dataBytes = capacity; slot.revision = 0U; slot.previousBeams.clear();
    }
    if (!slot.group) {
        rhi::BindGroupDesc group;
        group.layout = selectedLayout;
        group.debugName = "player fog group";
        group.entries = {{0U, {}, frame.depthView, 0U, 0U, frame.depthSampler}, {1U, slot.constants, {}, 0U, sizeof(FogConstants), {}},
                         {2U, gridCells, {}, 0U, gridCellBytes, {}}, {3U, frame.gridPalette, {}, 0U, frame.gridPaletteBytes, {}},
                         {4U, slot.data, {}, 0U, slot.dataBytes, {}},
                         {5U, {}, frame.atlas->depthAtlasView, 0U, 0U, frame.atlas->comparisonSampler},
                         {6U, {}, frame.atlas->dynamicDepthAtlasView, 0U, 0U, frame.atlas->comparisonSampler}};
        if (beams) group.entries.push_back({7U,field_,{},0U,fieldBytes,{}});
        slot.beams=beams;
        slot.group = device_->create_bind_group(group, error);
        if (!slot.group) return false;
        slot.gridCells = gridCells; slot.gridCellBytes = gridCellBytes; slot.atlas = frame.atlas->depthAtlasView;
    }
    const bool dynamicChanged = dynamicData && (combined.size() != slot.previousBeams.size() ||
        (!combined.empty() && std::memcmp(combined.data(), slot.previousBeams.data(), combined.size() * sizeof(FogFloat4)) != 0));
    if (dynamicData ? dynamicChanged : slot.revision != packer_.revision()) {
        if (!device_->write_buffer(slot.data, 0U, std::as_bytes(std::span(words)), error)) return false;
        slot.revision = dynamicData ? 0U : packer_.revision();
        if (dynamicData) slot.previousBeams=std::move(combined);
        else slot.previousBeams.clear();
    }

    c.inverseViewProjection = frame.inverseViewProjection;
    c.cameraPosition = four(frame.cameraPosition, std::bit_cast<float>(frame.seed));
    c.cameraForwardFar = four(frame.cameraForward, view.camera.farPlane);
    const bool shadows = e.shadowMode != ShadowMode::Off && frame.sun != nullptr;
    c.viewport = {static_cast<float>(width_), static_cast<float>(height_), frame.gridPresent ? 1.0F : 0.0F, shadows ? 1.0F : 0.0F};
    c.sunDirection = four(normalize(e.sunDirection), e.shadowMaxDistanceMeters);
    const float strength = std::clamp(e.shadowStrength, 0.0F, 1.0F);
    c.volumetricSun[3] = strength;
    if (e.volumetricFogDensityPerMeter > 0.0F) {
        Float3 ambient{};
        if (e.globalIlluminationMode != GlobalIlluminationMode::Off)
            ambient = multiply(add(render::sky_irradiance(e, {0, 1, 0}), render::sky_irradiance(e, {0, -1, 0})), 0.5F * frame.skyShare * e.globalIlluminationIntensity);
        c.volumetricSun = four(multiply(render::sun_irradiance(e), frame.sunShare), strength);
        c.volumetricAmbient = four(ambient, static_cast<float>(e.volumetricFogSamples));
        c.volumetricAlbedo = four(e.volumetricFogAlbedo, e.volumetricFogAnisotropy);
        c.volumetric = {e.volumetricFogDensityPerMeter, e.volumetricFogHeightFalloffPerMeter, e.volumetricFogBaseHeightMeters, e.volumetricFogMaxDistanceMeters};
    }
    // Fog volumes that are switched off take the distance fog with them, as on the CPU
    if (view.fogVolumes.empty() ? view.ocean == nullptr || view.waterVolume == nullptr : volumes) c.distance = {e.fogDensityPerMeter, e.fogStartMeters, e.fogHeightFalloffPerMeter, e.fogBaseHeightMeters};
    c.distanceColor = four(e.fogColor, c.distanceColor[3]);
    const render::CpuFogSettings& s = view.fogSettings;
    c.local = {static_cast<float>(packer_.volumes()), static_cast<float>(s.maximumSteps), s.stepMeters, s.minimumTransmittance};
    c.localOptions = {static_cast<float>((s.scattering ? 1U : 0U) | (s.volumeShadows ? 2U : 0U) | (s.jitter ? 4U : 0U)), static_cast<float>(s.shadowSteps),
                      s.shadowDistanceMeters, static_cast<float>(s.lights.size())};
    c.localSky = four(multiply(e.skyColor, frame.skyShare));
    c.localSun = four(multiply(e.sunColor, e.sunIntensity * frame.sunShare),
                      view.caustics==CausticMode::Quality ? 1.F : view.caustics==CausticMode::VR ? -1.F : 0.F);
    c.lamps = frame.lamps; c.blackLight = frame.blackLight; c.cloudShade = frame.cloudShade; c.cloudField = frame.cloudField;
    c.gridOrigin = frame.gridOrigin; c.gridSize = frame.gridSize;
    if (shadows) {
        const render::GpuLiveSunConstants& sun = *frame.sun;
        c.shadowForwardCount = sun.cameraForwardCascadeCount; c.cascadeSplitFar = sun.cascadeSplitFar; c.shadowAtlasTexelBias = sun.shadowAtlasTexelBias;
        c.cascadeCenterRadius = sun.cascadeCenterRadius; c.cascadeRight = sun.cascadeRight; c.cascadeUp = sun.cascadeUp;
        c.cascadeForward = sun.cascadeForward; c.cascadeDepth = sun.cascadeDepth; c.cascadeAtlasScaleOffset = sun.cascadeAtlasScaleOffset;
    }
    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;

    using rhi::ResourceState;
    if (refresh) {
        if (!fieldLayout_) {
            rhi::BindGroupLayoutDesc desc;
            desc.bindings={{0U,rhi::BindingType::StorageBufferReadOnly,rhi::ShaderStage::Compute},
                           {1U,rhi::BindingType::StorageBufferReadWrite,rhi::ShaderStage::Compute}};
            fieldLayout_=device_->create_bind_group_layout(desc,error);
            if (!fieldLayout_) return false;
        }
        if (!splat_) {
            rhi::ComputePipelineDesc desc;
            const auto code=shader_blobs::player_r3v_field_cs();
            desc.bytecode.assign(code.begin(),code.end());
            desc.threadsX=desc.threadsY=desc.threadsZ=4;
            desc.bindGroupLayouts={fieldLayout_};
            splat_=device_->create_compute_pipeline(desc,error);
            if (!splat_) return false;
        }
        // The key is two header words plus five per segment, and the segment count is not
        // bounded by the emitter count (spectral splits and reflection branches multiply it),
        // so the upload buffer grows to fit like slot.data does.
        const std::size_t keyBytes=key.size()*sizeof(FogFloat4);
        if (slot.fieldInputBytes<keyBytes) {
            device_->before_reuse();
            if (slot.fieldGroup) { (void)device_->destroy_bind_group(slot.fieldGroup,&ignored); slot.fieldGroup={}; }
            if (slot.fieldInput) { (void)device_->destroy_buffer(slot.fieldInput,&ignored); slot.fieldInput={}; slot.fieldInputBytes=0U; }
            const std::size_t capacity=std::max({keyBytes+keyBytes/2U,inputBytes});
            slot.fieldInput=device_->create_buffer({capacity,rhi::BufferUsage::Storage,rhi::MemoryDomain::Upload,
                "R3V segments",ResourceState::ShaderRead},error);
            if (!slot.fieldInput) return false;
            slot.fieldInputBytes=capacity;
        }
        if (!slot.fieldGroup) {
            rhi::BindGroupDesc desc;
            desc.layout=fieldLayout_;
            desc.entries={{0U,slot.fieldInput,{},0U,slot.fieldInputBytes,{}},{1U,field_,{},0U,fieldBytes,{}}};
            slot.fieldGroup=device_->create_bind_group(desc,error);
            if (!slot.fieldGroup) return false;
        }
        if (!device_->write_buffer(slot.fieldInput,0U,std::as_bytes(std::span(key)),error)) return false;
    }
    const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player fog", error);
    if (!commands) return false;
    if (refresh && (!device_->transition_buffer(commands,field_,ResourceState::ShaderRead,ResourceState::ShaderWrite,error) ||
        !device_->bind_compute_bind_group(commands,0U,slot.fieldGroup,error) ||
        !device_->dispatch(commands,splat_,12,12,12,error) ||
        !device_->transition_buffer(commands,field_,ResourceState::ShaderWrite,ResourceState::ShaderRead,error))) return false;
    const auto reading = [&](bool begin) {
        const ResourceState from = begin ? ResourceState::DepthWrite : ResourceState::ShaderRead, to = begin ? ResourceState::ShaderRead : ResourceState::DepthWrite;
        for (const rhi::TextureHandle texture : {frame.depth, frame.atlas->depthAtlas, frame.atlas->dynamicDepthAtlas})
            if (!device_->transition_texture(commands, texture, from, to, error)) return false;
        return true;
    };
    rhi::RenderPassDesc pass;
    pass.debugName = "player fog";
    pass.colors.push_back({texture_, true, 0.0F, 0.0F, 0.0F, 1.0F});
    const bool ok=reading(true) && device_->transition_texture(commands, texture_, ResourceState::ShaderRead, ResourceState::RenderTarget, error) &&
           device_->begin_render_pass(commands, pass, error) && device_->bind_graphics_pipeline(commands, selected, error) &&
           device_->bind_graphics_bind_group(commands, 0U, slot.group, error) &&
           device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) &&
           device_->set_scissor(commands, {0, 0, width_, height_}, error) &&
           device_->bind_index_buffer(commands, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) &&
           device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) && device_->end_render_pass(commands, error) &&
           device_->transition_texture(commands, texture_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) && reading(false) &&
           static_cast<bool>(device_->submit(commands, error));
    if (ok && refresh) fieldKey_=std::move(key);
    return ok;
}

} // namespace dve::player
