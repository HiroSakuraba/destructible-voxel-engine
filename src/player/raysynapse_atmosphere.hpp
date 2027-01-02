#pragma once
#include "cloud_formation.hpp"
#include "dve/hdri.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/render/atmosphere.hpp"
#include "dve/weather_light.hpp"
#include <engine/device/pipeline.hpp>
#include <glm/gtc/packing.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
#include <cmath>
#include <cstring>
#include <numbers>

namespace dve::player {

// The SDK borrows these images during pipeline creation. Keep their backing
// storage for windowed captures, which construct a separate offscreen device.
class RayAtmosphere {
    using Preset = ::rtp::atmo::WeatherPreset;
    using Formation = CloudFormation;
    using Texture = engine::render::Texture;
    using Sampler = engine::gpu::ResolveSampler;
    std::array<std::vector<Texture>,3> layers_;
    std::array<std::vector<std::uint16_t>,3> tables_;
    std::array<engine::gpu::ResolveTexture,6> textures_{};
    std::array<Sampler,1> samplers_{Sampler::linearRepeat};
    engine::gpu::ResolveProgram program_{textures_,samplers_};
    std::optional<Formation> shape_;
    std::uint32_t seed_{};
    std::array<float,3> lightDirection_{};
    std::vector<float> field_;
    std::vector<float> key_;
    std::shared_ptr<const Hdri> world_;
    float range_{};
    double offset_{}, growthOffset_{};
    float wind_{}, rate_{};
    std::optional<Preset> last_;
    static constexpr float pi=std::numbers::pi_v<float>;

    static std::uint16_t half(float f) {
        return glm::packHalf1x16(std::clamp(f,-65504.F,65504.F));
    }
    void volume(unsigned slot,std::span<const float> values,unsigned width,unsigned height) {
        auto& layers=layers_[slot];
        const std::size_t size=4ULL*width*height;
        layers.resize(values.size()/size);
        for (std::size_t i=0;i<layers.size();++i) {
            auto& t=layers[i];
            t.width=width; t.height=height; t.format=engine::render::Format::rgba16f; t.levels=1;
            // Pack directly into the SDK's byte buffer without assuming alignment.
            t.bytes.resize(size*sizeof(std::uint16_t));
            for (std::size_t j=0; j<size; ++j) {
                const auto packed=half(values[i*size+j]);
                std::memcpy(t.bytes.data()+j*sizeof(packed),&packed,sizeof(packed));
            }
        }
        textures_[slot].layers=layers;
    }
    void tables(const RenderEnvironment& env,float altitude,float skyLight) {
        const auto store=[&](unsigned slot,std::size_t i,Float3 rgb) {
            auto* t=tables_[slot].data()+4*i;
            t[0]=half(rgb.x);t[1]=half(rgb.y);t[2]=half(rgb.z);t[3]=half(1);
        };
        for (unsigned i=0;i<3;++i) {
            auto& image=textures_[3+i];
            image.width=i==0 ? (env.hdri ? env.hdri->image().width : 256U) : 144U;
            image.height=i==0 ? (env.hdri ? env.hdri->image().height : 128U) : 24U;
            tables_[i].resize(4*image.width*image.height);
            image.rgba16f=tables_[i];
        }
        const bool physical=env.skyMode==SkyMode::Physical;
        if (env.hdri) {
            const auto& pixels=env.hdri->image().pixels;
            for (std::size_t i=0;i<pixels.size();++i) store(0,i,pixels[i]);
        } else for (unsigned y=0;y<128;++y) {
            const float theta=pi*(y+.5F)/128;
            for (unsigned x=0;x<256;++x) {
                const float phi=2*pi*((x+.5F)/256-.5F);
                const Float3 d{std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi)};
                store(0,256*y+x,physical ? render::sky_radiance(env,d) : env.skyColor);
            }
        }
        // Vulkan's 9 azimuths, 16 elevations and 24 quadratic distances.
        auto model=range_>0 ? render::atmosphere_model(env) : nullptr;
        const float az=std::atan2(env.sunDirection.z,env.sunDirection.x);
        const float gain=env.sunIntensity*skyLight*pi;
        for(unsigned s=0;s<9;++s) for(unsigned h=0;h<16;++h) {
            const float y=h/7.5F-1, r=std::sqrt(std::max(0.F,1-y*y));
            const Float3 d{r*std::cos(az+pi*s/8),y,r*std::sin(az+pi*s/8)};
            for(unsigned k=0;k<24;++k) {
                const unsigned i=k*144+s*16+h;
                if (!k || !model) {store(1,i,{1,1,1});store(2,i,{});continue;}
                const float f=k/23.F;
                const auto a=model->segment(std::max(altitude,0.F),d,range_*f*f,12);
                store(1,i,a.transmittance);
                store(2,i,{a.inscattered.x*gain*env.sunColor.x,a.inscattered.y*gain*env.sunColor.y,
                           a.inscattered.z*gain*env.sunColor.z});
            }
        }
    }
public:
    const engine::gpu::ResolveProgram* program() const {return key_.empty() ? nullptr : &program_;}
    double drift(double t) const {return offset_+wind_*t;}
    bool prepare(const PlayerRenderView& view,bool enabled) {
        const auto& e=view.environment;
        if (!enabled || (!view.weather && !e.hdri && e.skyMode!=SkyMode::Physical)) {
            // Known limit: the baked field/tables stay allocated while
            // disabled, so re-enabling is cheap at the cost of the memory.
            bool changed=!key_.empty();
            key_.clear(); last_.reset(); world_.reset();
            return changed;
        }
        const auto kind=view.weather.value_or(Preset{});
        const auto w=::rtp::atmo::get_weather_preset(kind);
        const auto& d=e.weather;
        const float wind=w.wind_mps*d.wind;
        if(last_!=view.weather) offset_=growthOffset_=0;
        else {
            offset_+=(wind_-wind)*view.weatherSeconds;
            growthOffset_+=(rate_-d.change)*view.weatherSeconds;
        }
        last_=view.weather;wind_=wind;rate_=d.change;
        const auto shape=view.weather ? weather_formation(kind,d,view.camera.position.y) : std::nullopt;
        const auto seed=weather_seed(d);
        const auto sun=e.sunDirection;
        range_=e.skyMode==SkyMode::Physical && e.aerialPerspectiveScale>0 ?
            std::clamp(view.camera.farPlane,100.F,20000.F) : 0;
        const float altitude=range_>0 ? std::round((e.observerAltitudeMeters+view.camera.position.y)/25.F)*25.F : 0;
        const float skyLight=view.weather ? weather_light(kind,d,sun,drift(view.weatherSeconds)).sky : 1.F;
        // No per-frame uploads for cloud movement. Only immutable inputs to
        // the atmosphere and cloud textures invalidate their GPU resources.
        // Known limit: an animated sun/sky crosses the banded key values and
        // rebakes the tables (and recreates the resolve pipeline) each step;
        // there is no hysteresis at the deck-formation boundary either.
        const auto band=[](float x){return std::round(x*100);};
        std::vector<float> key{shape ? float(*shape) : -1.F,shape ? float(seed&65535) : 0,
            shape ? float(seed>>16) : 0,float(kind),float(e.skyMode),band(sun.x),band(sun.y),band(sun.z),
            e.atmosphereRayleighScale,e.atmosphereMieScale,e.atmosphereOzoneScale,e.atmosphereMieAnisotropy,
            e.atmosphereGroundAlbedo,e.observerAltitudeMeters,altitude,range_,e.sunIntensity,e.sunColor.x,
            e.sunColor.y,e.sunColor.z,e.skyColor.x,e.skyColor.y,e.skyColor.z,range_>0 ? skyLight : 0};
        // A NaN input would never compare equal and would rebake every frame.
        for (auto& value : key) if (!std::isfinite(value)) value=0;
        if (key_==key && world_==e.hdri) return false;
        if(shape) {
            const bool changed=shape!=shape_ || seed!=seed_;
            if(changed) {
                field_=make_cloud_field(*shape,0,seed);
                volume(0,field_,kCloudFieldAcross,kCloudFieldHigh);
            }
            if (layers_[1].size()!=kCloudFieldAcross)
                volume(1,make_cloud_noise(),kCloudFieldAcross,kCloudFieldHigh);
            const auto direction=weather_sun_way(sun,weather_sun_height(kind,sun));
            if(changed || direction!=lightDirection_) {
                auto light=make_cloud_sun(field_,direction);
                volume(2,light,kCloudSunAcross,kCloudSunHigh);
                lightDirection_=direction;
            }
        } else if (shape_ || layers_[0].empty()) {
            // A valid array descriptor is still required for a procedural sky.
            for(unsigned i=0;i<3;++i) volume(i,std::array<float,8>{},1,1);
        }
        shape_=shape;
        seed_=seed;
        tables(e,altitude,skyLight);
        key_=key;
        world_=e.hdri;
        return true;
    }

    void set(const PlayerRenderView& view,engine::gpu::Effects& effects) const {
        if (!program()) return;
        const auto& e=view.environment; const auto& d=e.weather;
        auto& p=effects.resolve.parameters;
        // Only our D3D12 resolve reads this tagged constant block. Leave
        // the SDK's opaque scene reconstruction and custom hit query off.
        const float az=std::atan2(e.sunDirection.z,e.sunDirection.x);
        p[8]={range_>0 ? e.aerialPerspectiveScale/range_ : 0,std::cos(az),std::sin(az),46173};
        p[7]={0,0,0,2};
        if(e.skyMode==SkyMode::Physical && e.sunDisc>0) {
            const auto sun=render::sun_irradiance(e);
            const float scale=e.sunDisc/float(2*(1-std::cos(double(render::kSunAngularRadius))));
            p[7]={sun.x*scale,sun.y*scale,sun.z*scale,std::cos(render::kSunAngularRadius)};
        }
        if (!view.weather) return;
        const auto kind=*view.weather;
        const auto w=::rtp::atmo::get_weather_preset(kind);
        const float base=w.cloud_base_m*d.height;
        // Field skies carry the seed in their baked field; noise skies take
        // it as a drift offset. Decide by preset, as Vulkan's fields_of
        // does, not by shape_: deck presets gain a Sea formation when the
        // eye nears the deck, and keying off shape_ dropped the offset at
        // that boundary and jumped the whole sky sideways.
        const bool fieldSky=d.shapes>0.5F && (kind==Preset::SunsetTower || kind==Preset::SilverTower ||
            kind==Preset::CloudSea || kind==Preset::GoldenCloudSea || kind==Preset::Anvil ||
            kind==Preset::Lenticular || kind==Preset::Virga);
        const float seed=fieldSky ? 0.F : float(weather_seed_meters(d));
        p[0]={float(kind),wind_,w.cloud_coverage,w.cloud_darkness};
        p[1]={base,d.rain<0 ? w.rain_intensity : d.rain,w.rain_intensity>0 ? w.mist : .05F,w.haze*std::min(d.haze,1.F)};
        p[2]={std::round(e.cloudSteps),d.cover-1,d.density,std::exp2(1-d.darkness)};
        // w carries the weather seed: the resolve shader derives the Anvil
        // storm places from it (cloud_storms in cloud_shapes.cpp), as no
        // constant slot is free for the four coordinates themselves.
        p[3]={float(drift(view.weatherSeconds))+seed,d.height,std::max(d.haze-1,0.F),
              float(weather_seed(d))};
        const auto h=high_clouds(kind,d,drift(view.weatherSeconds)+weather_seed_meters(d));
        p[4]={h[0],h[1],h[2],h[3]};
        p[5]={float(view.weatherSeconds*rate_+growthOffset_),std::min(d.change,1.F),seed,0};
        const bool sea=kind==Preset::CloudSea || kind==Preset::GoldenCloudSea;
        p[6]={1000*d.high_at,1000*d.middle_at,shape_ ? 1.F : 0.F,
              ((shape_ && sea) || view.camera.position.y>base-300) ? 1.F : 0.F};
    }
};
} // namespace dve::player
