#include "../src/player/raysynapse_material.hpp"
#include "../src/player/cloud_formation.hpp"
#include <iostream>

int main() {
    using namespace dve;
    namespace adapter = dve::player::rs_material;
    int failures=0;
    const auto check=[&](bool value,const char* why) {
        if (!value) { std::cerr<<"FAIL: "<<why<<'\n'; ++failures; }
    };
    {
        using namespace dve::player;
        using ::rtp::atmo::WeatherPreset;
        WeatherSettings w;
        w.shapes=1;
        check(weather_formation(WeatherPreset::GoldenCloudSea,w,0)==CloudFormation::Sea,"golden cloud deck");
        check(weather_formation(WeatherPreset::SunsetTower,w,0)==CloudFormation::Towers,"tower field");
        check(weather_formation(WeatherPreset::Virga,w,0)==CloudFormation::Banks,"virga banks");
        const float boundary=::rtp::atmo::get_weather_preset(WeatherPreset::Coastal).cloud_base_m*w.height-400;
        check(!weather_formation(WeatherPreset::Coastal,w,boundary),"procedural coastal layer");
        check(weather_formation(WeatherPreset::Coastal,w,boundary+1)==CloudFormation::Sea,"coastal layer from above");
        w.shapes=0;
        check(!weather_formation(WeatherPreset::GoldenCloudSea,w,0),"shapes disabled");
        const Float3 sun{0,1,0};
        const auto zenith=weather_sun_way(sun,weather_sun_height(WeatherPreset::Lenticular,sun));
        check(std::abs(zenith[1]-1.F)<1e-5F,"finite vertical sunlight");
    }
    CookedPolygonAsset mesh;
    mesh.materials.resize(2);
    mesh.materialBindings.resize(2);
    mesh.vertices.resize(3);
    mesh.vertices[0].texcoord={.25F,0};
    mesh.vertices[0].texcoord1={.5F,1};
    mesh.indices={0,1,2,0,2,1};
    mesh.submeshes={{"first",0,3,0},{"second",3,3,1}};
    auto& b=mesh.materialBindings[1];
    b.baseColor.texture=0;
    b.baseColor.texcoord=1;
    b.mapping.baseTransform.scale={3,2};
    b.mapping.baseTransform.offset={.25F,-.5F};
    adapter::Layout layout;
    std::vector<std::uint32_t> indices;
    layout.append(mesh,indices,10);
    check(indices.size()==6 && indices[0]!=indices[3],"per-material UV seam");
    const auto left=layout.source(indices.at(0)-10);
    const auto right=layout.source(indices.at(3)-10);
    check(left.vertex==0 && right.vertex==0,"pose edits map to shared source vertex");
    check(layout.uv(mesh,left).x==.25F && layout.uv(mesh,right).x==1.75F &&
          layout.uv(mesh,right).y==1.5F,"UV1 and scale/offset");
    mesh.vertices[0].texcoord1.x=.25F;
    check(layout.uv(mesh,right).x==1.F,"UVs update when mesh deforms");
    mesh.materialBindings[0]=b;
    indices.clear();
    layout.append(mesh,indices,5);
    check(layout.sources.empty() && indices[0]==5 && indices[3]==5,"uniform UV fast path");

    mesh.images={{"color","",1,1,{45,21,9,128}},{"opacity","",2,1,{255,0,0,0,128,0,0,255}},
                 {"mr","",1,1,{0,60,127,0}},{"glow","",2,1,{255,0,0,255,128,0,0,255}}};
    for (unsigned i=0;i<4;++i) mesh.textures.push_back({"texture",i,{}});
    b.opacity.texture=1;
    b.metallicRoughness.texture=2;
    b.emissive.texture=3;
    auto& m=mesh.materials[1];
    m.emissive={2,3,4};
    m.shadingModel=MaterialShadingModel::Emissive;
    engine::render::Scene scene;
    auto mat=adapter::material(scene,mesh,1);
    check(mat.unlit && mat.emissive.x==2 && mat.emissive.y==0,"emissive base plus glow");
    check(scene.textures.at(mat.albedo).bytes==std::vector<std::uint8_t>{45,21,9,128,45,21,9,64},"opacity multiplies albedo alpha");
    check(scene.textures.at(mat.orm).bytes==std::vector<std::uint8_t>{255,60,127,255,255,60,127,55},"linear glow in ORM alpha");
    b.emissive.texture.reset();
    m.shadingModel=MaterialShadingModel::Unlit;
    mat=adapter::material(scene,mesh,1);
    check(mat.unlit && mat.emissive.x==0 && scene.textures.at(mat.orm).bytes.at(3)==255,"unlit uses base only");
    m.shadingModel=MaterialShadingModel::ClearCoat;
    m.clearCoat=.75F;
    mat=adapter::material(scene,mesh,1);
    check(!mat.unlit && mat.coat==.75F,"clear coat");
    return failures ? 1 : 0;
}
