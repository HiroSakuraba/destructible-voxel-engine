#pragma once
#include "dve/player/player_renderer.hpp"
#include "dve/rtp_volume_view.hpp"
#include "dve/voxel_object.hpp"
#include "dve/weather_settings.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <chrono>
#include <functional>
#include <vector>
#include "photon_tree.hpp"
#include "dve/rtp_resident.hpp"

namespace dve::player {
// A small, deterministic industrial accident. No project-side Lua or game
// resources are needed. The RTP solver supplies the flame and buoyant smoke.
class ParticleLab {
    VoxelObject yard_{42};
    std::vector<VoxelMaterialDefinition> palette_{16};
    GameRenderObject object_{};
    rtp::RtpVolumeView volume_;
    static float random(unsigned n) {
        n^=n>>16; n*=0x7feb352dU; n^=n>>15; n*=0x846ca68bU; n^=n>>16;
        return float(n>>8)*(1.F/16777216.F);
    }
    void box(int x,int y,int z,int w,int h,int length,MaterialId m) {
        for(int i=x;i<x+w;++i) for(int j=y;j<y+h;++j) for(int k=z;k<z+length;++k)
            (void)yard_.set_voxel({i,j,k},m);
    }
public:
    const VoxelObject& yard() const {return yard_;}
    using ParticleList=std::vector<rtp::LitParticle>;
    std::function<void(float,unsigned,ParticleList&)> gpuEmit;
    std::function<void(double,ParticleList&)> liquid;
    double particleMs{},liquidMs{};
    PhotonTree tree;
    rtp::ResidentInputs gpu;
    void setQuality(rtp::LabQuality quality) { volume_.quality=quality; }
    bool direct() const { return gpu.motion || gpu.liquid || gpu.gas; }
    void setupResident() {
        for(int z=-4;z<18;++z) for(int x=2;x<22;++x) {
            const unsigned i=(z+4)*20+x-2;
            unsigned h=0;
            while(h<3 && yard_.occupied_at({x,int(h),z})) ++h;
            gpu.apron[i/16]|=h<<((i%16)*2);
        }
    }
    rtp::PhotonScene optics;
    bool freezeGlass{},closeup{};
    ParticleLab() {
        const auto paint=[&](unsigned id,Float3 c,float rough=.76F,float metal=0.F){
            auto& m=palette_[id]; m.baseColor={c.x,c.y,c.z,1.F}; m.roughness=rough; m.metallic=metal;
        };
        paint(1,{.13F,.15F,.17F}); paint(2,{.18F,.2F,.22F}); paint(3,{.052F,.062F,.07F},.34F,.74F);
        paint(4,{.92F,.49F,.05F},.48F,.26F); paint(5,{.54F,.086F,.038F},.43F,.48F);
        paint(6,{.22F,.32F,.37F},.31F,.68F); paint(7,{.72F,.77F,.72F},.55F);
        paint(8,{.02F,.024F,.03F}); paint(9,{.027F,.11F,.14F},.09F,.64F);
        paint(10,{.23F,.095F,.036F}); paint(11,{.052F,.18F,.22F},.38F,.6F);
        // The fixtures use explicit scene lights. Their housings must not
        // also turn into dozens of independently sampled triangle emitters.
        paint(12,{.18F,.74F,.96F},.25F);
        paint(13,{.96F,.38F,.08F},.25F);
        // Expansion joints, faded service lines, wet apron and blast scar.
        box(-96,-2,-104,192,1,160,3);
        for(int x=-96;x<96;++x) for(int z=-104;z<56;++z) {
            int m=(x%15==0||z%15==0)?3:((x/15+z/15)%2 ? 1:2);
            if((z==23 || z==26 || x==-43) && (x+180)%16<12) m=4;
            float r=random(unsigned((x+120)*511+z+110));
            if((x+9)*(x+9)+z*z<160+85*r) m=r<.26F?10:8;
            if((x-11)*(x-11)*2+(z-6)*(z-6)<100+60*r) m=9;
            box(x,-1,z,1,1,1,MaterialId(m));
        }
        // Storage silos, catwalk, railings and a pipe rack.
        for(int n=0;n<5;++n) {
            int cx=-76+n*35, h=32+(n%3)*10;
            for(int x=-12;x<=12;++x) for(int z=-12;z<=12;++z) {
                int rr=x*x+z*z;
                if(rr>144 || rr<113) continue;
                box(cx+x,0,z-78,1,h,1,n%2?11:6);
                for(int y:{2,h-9,h-2}) box(cx+x,y,z-78,1,2,1,y==h-9?7:3);
            }
            box(cx-1,h,-78,3,9,3,3); box(cx,h+9,-77,1,1,1,13);
        }
        for(int x=-85;x<87;x+=20) {
            box(x,0,-44,2,23,2,3);
            box(x,21,-45,1,8,1,4);
            box(x,3,-45,2,4,1,4);
        }
        box(-86,20,-46,171,2,6,3); box(-86,28,-45,171,1,1,4);
        for(int y:{11,15}) box(-86,y,-42,171,3,3,y==11?5:6);
        // Broken foundry crucible and charred debris.
        for(int x=-18;x<=0;++x) for(int z=-9;z<=9;++z) {
            int rr=(x+9)*(x+9)+z*z;
            if(rr>81||rr<48) continue;
            int h=z>2?2:5+int(4*random(unsigned(75*x+z)));
            box(x,0,z,1,h,1,3);box(x,h,z,1,1,1,10);
        }
        for(int i=0;i<115;++i){
            float a=6.283185F*random(i+75),r=10+14*random(i+190);
            box(-9+int(r*std::cos(a)),0,int(r*std::sin(a)),1+i%3,1+i%2,1, i%4?8:10);
        }
        // Ruptured coolant riser on the right.
        box(25,0,-4,6,16,6,11);box(26,0,-39,4,4,36,11);
        for(int y:{1,10,15}) box(24,y,-5,8,2,8,6);
        box(21,13,-3,6,4,4,3); box(21,13,-3,1,4,4,12);
        for(int x:{-48,38}) {
            box(x,0,-13,2,25,2,3);box(x-1,24,-14,4,3,4,3);
            box(x-1,24,-10,4,2,1,x<0?13:12);
            for(int i=0;i<18;++i) box(x-8+i,0,-6,1,6,3,2);
            for(int i=0;i<18;++i) for(int y=1;y<5;++y)
                box(x-8+i,y,-3,1,1,1,((i+y)/3)%2?4:3);
        }
        object_.id=42; object_.kind=GameGeometryKind::Voxel; object_.voxels=&yard_;
        object_.voxelSizeMeters=.1F; object_.materials=palette_;
    }

    void setView(PlayerRenderView& view,double seconds,unsigned mask,unsigned lights,bool overview) {
        view={};
        if(optics.mode==1 || optics.mode==3) {
            // An empty gas cell keeps the standard HDR volume pass and camera controls.
            if(!volume_.photons.mode) {
                volume_.gridX=volume_.gridY=volume_.gridZ=1;
                volume_.density={0}; volume_.flame={0}; volume_.tempK={294};
                volume_.sunLight={1}; volume_.skyLight={1};
                volume_.photons=optics;
            }
            volume_.photons.angle=optics.angle+(freezeGlass ? 0.F : float(std::fmod(seconds,16.0))*.39269908F);
            view.camera.position=overview ? Float3{2.7F,2.5F,3.1F} : Float3{.62F,1.16F,3.65F};
            view.camera.target={-.08F,.18F,.25F};
            view.camera.verticalFieldOfViewRadians=.875F;
            if(optics.mode==3) {
                view.camera.position=overview ? Float3{0,3.9F,.1F} : Float3{.23F,2.12F,2.18F};
                view.camera.target={.02F,-.25F,-.06F};
                view.camera.verticalFieldOfViewRadians=.86F;
            }
            view.camera.nearPlane=.04F; view.camera.farPlane=80;
            view.rtpVolume=&volume_;
            return;
        }
        view.objects={&object_,1};
        auto& eye=view.camera;
        eye.position=overview ? Float3{4.5F,7.9F,7.8F} : Float3{2.6F,2.05F,6.85F};
        eye.target=overview ? Float3{0,.4F,-.45F} : Float3{0,1.63F,-.25F};
        eye.verticalFieldOfViewRadians=.85F; eye.nearPlane=.04F; eye.farPlane=180;
        if(closeup && !overview) {
            eye.position={2.55F,1.67F,3.45F};
            eye.target={1.01F,.77F,.46F};
            eye.verticalFieldOfViewRadians=.78F;
        }
        auto& e=view.environment;
        e.lightingTimeSeconds=seconds;
        e.sunDirection={-.58F,.38F,-.69F};
        e.sunColor={1,.78F,.56F}; e.sunIntensity=1.35F;
        e.skyColor={.16F,.27F,.41F}; e.groundColor={.12F,.09F,.08F};
        e.shadowMode=ShadowMode::Hard; e.localLightSamples=8;
        e.globalIlluminationMode=GlobalIlluminationMode::AmbientHemisphere;
        e.globalIlluminationIntensity=.6F; e.bloomThreshold=.85F; e.bloomIntensity=.18F;
        e.weather.sky=(mask&64) ? find_weather_sky("cumulus").value_or(0U):0U;
        if(lights&2) {
            SceneLight lamp;
            lamp.positionMeters={2.02F,1.48F,-.12F}; lamp.intensity=8.F; lamp.color={.08F,.58F,1.F};
            e.lights.push_back(lamp);
            lamp.positionMeters={-3.6F,2.2F,-1.3F}; lamp.intensity=5.F; lamp.color={1.F,.16F,.035F};
            e.lights.push_back(lamp);
        }
    }

    void animate(PlayerRenderView& view,const rtp::RtpVolumeView& source,double seconds,
                 unsigned mask,unsigned lights) {
        using K=rtp::ParticleKind;
        volume_=source;
        if(direct()) {
            volume_.resident=&gpu;
            gpu.seconds=seconds;
            gpu.mask=mask;
            // Raster light lists are built before compute. Approximate their
            // low frequency energy with bounded proxies, never a grid download.
            if(gpu.gas && (mask&2) && (lights&1)) {
                volume_.lights={{{-.87F,.65F,.06F},{3.F,.82F,.18F},.53F},
                                {{-.71F,1.19F,.12F},{1.3F,.35F,.065F},.4F}};
            }
        }
        volume_.receiveSceneLight=(lights&2)!=0;
        volume_.receiveFlameLight=(lights&1)!=0;
        if(!(mask&1)) volume_.smokeExtinction=0;
        if(!(mask&2)) {
            volume_.flameExtinction=0; volume_.emissionScale=0;
        }
        if(!(mask&2) || !(lights&1)) volume_.lights.clear();
        // Keep two slots for debris even at the peak of combustion. Merge
        // pairs by radiant power so changing a particle mask cannot relocate fire.
        auto& fire=volume_.lights;
        for(std::size_t i=2;i<fire.size();++i) {
            auto& a=fire[i%2];
            const auto& b=fire[i];
            auto power=[](const auto& l){return l.intensity[0]+l.intensity[1]+l.intensity[2];};
            const float t=power(b)/std::max(1.e-8F,power(a)+power(b));
            for(unsigned k=0;k<3;++k) {
                a.position[k]+=t*(b.position[k]-a.position[k]);
                a.intensity[k]+=b.intensity[k];
            }
            a.radius=std::max(a.radius,b.radius);
        }
        if(fire.size()>2) fire.resize(2);
        const float clock=float(std::fmod(seconds,3600.0));
        auto& particles=volume_.particles;
        particles.reserve(2150);
        using V=std::array<float,3>;
        auto emit=[&](K k,V p,V tail,V color,float radius,float opacity,float glow=0.F) {
            particles.push_back({p,tail,color,radius,opacity,glow,k});
        };
        using Timer=std::chrono::steady_clock;
        const bool solveWater=liquid && (mask&8);
        if(solveWater || gpu.liquid) mask&=~8U;
        const auto start=Timer::now();
        if(gpuEmit) gpuEmit(clock,mask,particles);
        else if(!gpu.motion) for(unsigned i=0;i<1350;++i) {
            float a=random(i*17+1),b=random(i*17+2),c=random(i*17+3),d=random(i*17+4);
            auto cycle=[&](float life){float f=clock/life+d;return f-std::floor(f);};
            float s=std::sin(6.283185F*a),r=std::cos(6.283185F*a);
            if(i<225 && (mask&4)) {
                float t=cycle(1.2F+b*1.7F);
                V p={-.9F+r*(.08F+c*.68F)+.78F*t*t+.14F*std::sin(t*13.F+a*5.F),
                     .36F+t*(1.3F+3.4F*b),s*(.2F+c*.7F)+.17F*std::sin(t*9.F+b*7.F)};
                emit(K::Ember,p,p,{1,.16F+.36F*c,.015F},.006F+.022F*b,1-t*t,2+7*(1-t));
            }
            if(i<160 && (mask&16)) {
                float t=cycle(1.25F)*1.25F;
                auto ballistic=[&](float u)->V{
                    return {-.72F+r*(.32F+u*(1+2*c)),.4F+(2+4.1F*b)*u-4.905F*u*u,
                            .05F+s*(.3F+u*(1+1.6F*c))};
                };
                V p=ballistic(t);
                if(p[1]>.03F) emit(K::Spark,p,ballistic(std::max(0.F,t-.032F)),{1,.48F+.31F*b,.1F},
                                   .006F+.007F*c,.94F,3.F+8.F*b);
            }
            if(i<315 && (mask&32)) {
                float t=cycle(4.F+b*4.F);
                V p={-4.7F+8.6F*t+.33F*s,4.9F-t*4.6F+.3F*std::sin(a*15+t*13),
                     (c-.5F)*6.4F+.24F*std::cos(12*t+a)};
                V tail=p; tail[0]+=.024F*r; tail[1]+=.024F*s;
                emit(K::Ash,p,tail,{.36F+.45F*b,.31F+.45F*b,.28F+.45F*b},
                     .007F+.016F*c,.35F+.58F*std::abs(std::sin(a*19+t*22)));
            }
            if((mask&8) && i<1150) {
                const float vy=1.7F+.95F*a,flight=(vy+std::sqrt(vy*vy+2*9.81F*1.44F))/9.81F;
                float t=cycle(flight)*flight;
                auto jet=[&](float u)->V {
                    return {2.11F-u*(1.22F+.55F*b),1.5F+vy*u-4.905F*u*u,
                            -.1F+u*(.65F+.73F*c)+.06F*r};
                };
                V p=jet(t);
                emit(K::Droplet,p,jet(std::max(0.F,t-.018F)),{.26F,.68F,.88F},.009F+.019F*b,.74F);
                if(i<200) {
                    V q=jet(flight);
                    float u=cycle(.38F)*.38F;
                    q[0]+=u*r*1.25F;q[2]+=u*s;q[1]+=1.65F*u-4.905F*u*u;
                    if(q[1]>.03F) emit(K::Droplet,q,q,{.61F,.88F,1},.009F+.018F*c,.82F);
                }
            }
            if((mask&64) && i<95) {
                float t=cycle(2.F+c*2.4F);
                V p={1.F+.44F*r-t*1.4F,.18F+t*(.73F+b*.94F),.65F+s*.45F+t*.28F};
                emit(K::Mist,p,p,{.76F,.82F,.88F},.18F+.47F*t,.105F*std::sin(t*3.14159F));
            }
        }
        auto end=Timer::now();
        particleMs=std::chrono::duration<double,std::milli>(end-start).count();
        if(solveWater) liquid(seconds,particles);
        liquidMs=std::chrono::duration<double,std::milli>(Timer::now()-end).count();
        // A small number of clusters lets emissive debris illuminate the
        // actual voxel surfaces and the other particles without one lamp per mote.
        if(lights&1) for(auto kind:{K::Ember,K::Spark}) {
            if(volume_.lights.size()>=rtp::kMaximumFlameLights) break;
            rtp::RtpFlameLight cluster;
            float weight=0;
            for(const auto& p:particles) if(p.kind==kind) {
                const float w=p.emission*p.opacity*p.radius*p.radius;
                weight+=w;
                for(unsigned k=0;k<3;++k) {
                    cluster.position[k]+=p.center[k]*w;
                    cluster.intensity[k]+=p.color[k]*w*1.3F;
                }
            }
            if(weight>.0001F) {
                for(auto& v:cluster.position) v/=weight;
                cluster.radius=.5F;
                volume_.lights.push_back(cluster);
            }
        }
        if(gpu.motion && (lights&1)) {
            if(mask&4) volume_.lights.push_back({{-.64F,1.4F,.03F},{.13F,.045F,.006F},.5F});
            if(mask&16) volume_.lights.push_back({{-.72F,.8F,.05F},{.055F,.036F,.006F},.5F});
        }
        if(optics.mode==2 && (lights&2) && (gpu.mask&8 || !direct())) {
            volume_.photons=optics;
            if(!direct()) tree.water(volume_);
        }
        view.rtpVolume=&volume_;
    }
};
} // namespace dve::player
