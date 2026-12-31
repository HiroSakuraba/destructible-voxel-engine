#pragma once
#include "dve/player/player_renderer.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/water_volume.hpp"
#include <cmath>
#include <array>
#include <span>
#include <utility>
#include <vector>

namespace dve::player {
// Procedural, Z-up optical bench. The optical tracer uses the same faces as the camera.
struct PrismGallery {
    OceanField sea;
    WaterVolumeSettings water;
    CookedPolygonAsset mesh;
    GameRenderObject object;
    std::array<UnderwaterLamp,2> lamps{{
        {{-2,-1,-.35F},{.45F,.25F,-1},{.16F,.73F,1},18,8,.91F,.67F},
        {{2,2,-.45F},{0,-.55F,-1},{1,.55F,.22F},9,8,.94F,.74F}
    }};
    PrismGallery() {
        const OceanWave waves[]={
            {{1,0},.082F,2.65F,0,.38F},{{.6F,.8F},.056F,1.93F,1.4F,.42F},
            {{-.8F,.6F},.028F,1.45F,2.1F,.32F},{{0,1},.012F,1.07F,.8F,.27F}};
        (void)sea.set_waves(waves);
        water.customOptics=true;
        water.absorptionRGB={.042F,.021F,.012F};
        water.scatteringRGB={.005F,.014F,.021F};
        water.diffuseKdRGB={.07F,.042F,.036F};
        mesh.materials.resize(7);
        mesh.materialBindings.resize(7);
        mesh.materials[5].emissive={.18F,.52F,.86F};
        mesh.materials[6].emissive={1.2F,.49F,.13F};
        mesh.materials[0].baseColor={.045F,.09F,.13F,1};
        mesh.materials[1].baseColor={.16F,.24F,.31F,1};
        mesh.materials[2].baseColor={.78F,.43F,.16F,1};
        mesh.materials[2].metallic=.8F;
        mesh.materials[2].roughness=.2F;
        mesh.materials[3].emissive={.1F,2.4F,3.6F};
        auto& glass=mesh.materials[4];
        glass.baseColor={.28F,.78F,1,.25F};
        glass.blendMode=MaterialBlendMode::Translucent;
        glass.transmission=.99F;
        glass.indexOfRefraction=1.82F;
        glass.roughness=.04F;
        const auto tri=[&](unsigned mat,Float3 a,Float3 b,Float3 c) {
            const auto u=subtract(b,a),v=subtract(c,a);
            const auto n=normalize(Float3{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x});
            if (mesh.submeshes.empty() || mesh.submeshes.back().materialIndex!=mat)
                mesh.submeshes.push_back({"facet",static_cast<unsigned>(mesh.indices.size()),0,mat});
            mesh.submeshes.back().indexCount+=3;
            for (auto p:{a,b,c}) {
                mesh.indices.push_back(static_cast<unsigned>(mesh.vertices.size()));
                mesh.vertices.push_back({p,n});
            }
        };
        const auto quad=[&](unsigned m,Float3 a,Float3 b,Float3 c,Float3 d) {
            tri(m,a,b,c); tri(m,a,c,d);
        };
        const auto drum=[&](unsigned m,float x,float y,float z,float h,float r,int sides) {
            const Float3 top{x,y,z+h};
            for (int i=0;i<sides;++i) {
                const float a=6.2831853F*i/sides,b=6.2831853F*(i+1)/sides;
                const Float3 p{x+r*std::cos(a),y+r*std::sin(a),z},q{x+r*std::cos(b),y+r*std::sin(b),z};
                const Float3 s{p.x,p.y,z+h},t{q.x,q.y,z+h};
                quad(m,p,q,t,s); tri(m,top,s,t);
            }
        };
        quad(0,{-14,-12,-4},{14,-12,-4},{14,14,-4},{-14,14,-4});
        for (int i=-7;i<=7;++i) {
            const float x=i*1.32F,y=6.5F-.05F*x*x,h=1.4F+.91F*std::cos(i*1.75F);
            drum(0,x,y,-4,h,.62F,6);
            drum(5,x,y,-4+h,.032F,.63F,6);
            drum(2,x,y,-4+h-.11F,.05F,.63F,6);
            drum(1,x,y,-3.96F+h,.11F,.62F,6);
        }
        drum(1,0,0,-4,.14F,4.1F,80);
        drum(2,0,0,-3.86F,.03F,3.98F,80);
        drum(0,0,0,-3.83F,.04F,3.9F,80);
        // Inlaid angular scale and brass arcs on the optical table.
        for (int i=0;i<120;++i) {
            const float a=i*.05235988F;
            const auto at=[](float r,float t){ return Float3{r*std::cos(t),r*std::sin(t),-3.784F}; };
            const float inner=i%10==0 ? 3.46F : 3.63F;
            quad(i%10==0?6:2,at(inner,a),at(3.74F,a),at(3.74F,a+.004F),at(inner,a+.004F));
            quad(2,at(3.37F,a),at(3.39F,a),at(3.39F,a+.05236F),at(3.37F,a+.05236F));
        }
        drum(1,-1,0,-3.79F,.41F,1.34F,48);
        drum(3,-1,0,-3.38F,.037F,1.29F,48);
        drum(0,-1,0,-3.343F,.26F,1.32F,48);
        drum(2,-1,0,-3.083F,.043F,1.27F,48);
        const Float3 a{-1.94F,-.65F,-3.04F},b{-.06F,-.65F,-3.04F},c{-1,-.65F,-.78F};
        const Float3 d{a.x,.65F,a.z},e{b.x,.65F,b.z},f{c.x,.65F,c.z};
        // The front retaining frame sits clear of the optical path.
        const auto rim=[&](Float3 u,Float3 v) {
            const auto inset=[](Float3 q) { return Float3{q.x,-.659F,q.z}; };
            const auto inside=[](Float3 q) { return Float3{-1+(q.x+1)*.976F,-.66F,-2.3F+(q.z+2.3F)*.976F}; };
            quad(5,inset(u),inset(v),inside(v),inside(u));
        };
        rim(a,b); rim(b,c); rim(c,a);
        tri(4,a,b,c); tri(4,d,f,e);
        quad(4,a,d,e,b); quad(4,b,e,f,c); quad(4,c,f,d,a);
        // One batch per finish. Draw the transmissive prism last.
        auto original=std::move(mesh.indices);
        std::vector<PolygonSubmesh> batches;
        mesh.indices.clear();
        for (unsigned m:{0u,1u,2u,3u,5u,6u,4u}) {
            const auto start=static_cast<unsigned>(mesh.indices.size());
            for (const auto& part:mesh.submeshes) if (part.materialIndex==m) {
                const auto first=original.begin()+part.firstIndex;
                mesh.indices.insert(mesh.indices.end(),first,first+part.indexCount);
            }
            batches.push_back({"finish",start,static_cast<unsigned>(mesh.indices.size())-start,m});
        }
        mesh.submeshes=std::move(batches);
        mesh.bounds={{-14,-12,-4},{14,14,1}};
        mesh.contentHash=polygon_asset_content_hash(mesh);
        object.id=9001; object.kind=GameGeometryKind::Polygon; object.polygon=&mesh;
    }
    void apply(PlayerRenderView& view,double time,float exposure) const {
        view.objects=std::span(&object,1);
        view.underwaterLamps=lamps;
        view.ocean=&sea; view.waterVolume=&water; view.oceanTime=time;
        view.camera={{2.25F,-8.4F,-1.28F},{0,0,-2.22F},{0,0,1},.61F,.04F,55};
        auto& e=view.environment;
        e.sunDirection={-.75F,-.38F,.58F};
        e.sunIntensity=4.F;
        e.exposure=exposure;
        e.skyColor={.035F,.15F,.26F}; e.groundColor={.018F,.04F,.065F};
        e.volumetricFogHeightFalloffPerMeter=0;
        e.volumetricFogAlbedo={.9F,.96F,1};
        e.bloomIntensity=.25F; e.bloomRadius=5; e.bloomThreshold=1;
    }
};
}
