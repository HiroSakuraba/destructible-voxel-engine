#include "dve/environment_lighting.hpp"
#include "dve/render/cascaded_shadow_atlas.hpp"
#include "dve/render/environment_lighting_gpu.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/render/mesh_rhi_mirror.hpp"
#include "dve/rhi/null_device.hpp"

#include <array>
#include "../src/render/live_bounds.hpp"
#include "../src/render/live_visibility.hpp"
#include <cstring>
#include <limits>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("CHECK failed: ") + #x + " at " + std::to_string(__LINE__)); } while(false)

void check_bounds() {
    using namespace dve;
    namespace vis = dve::render::visibility;
    std::uint32_t seed=42;
    const auto sample=[&] {
        seed=1664525U*seed+1013904223U;
        return static_cast<float>(seed>>8)/8388608.0F - 1;
    };
    // Compare with the eight-corner oracle, including reflected/sheared boxes.
    unsigned extra=0;
    for (int t=0;t<40000;++t) {
        std::array<float,16> eye{},m{};
        for (auto& f:eye) f=sample();
        for (auto& f:m) f=sample();
        m[12]*=6; m[13]*=6; m[14]*=6;
        const PolygonBounds bounds{{-1,-.4F,-.1F},{2,1,3}};
        const vis::Box box(bounds,m);
        const auto planes=vis::view_planes(eye);
        unsigned sides=31,shadow=15;
        const Float3 origin{1,2,0},right{.6F,0,.8F},up{0,1,0};
        for (unsigned k=0;k<8;++k) {
            const float x=(k&1)?2.F:-1.F, y=(k&2)?1.F:-.4F, z=(k&4)?3.F:-.1F;
            const auto axis=[&](unsigned i){return m[i]*x+m[4+i]*y+m[8+i]*z+m[12+i];};
            const Float3 p{axis(0),axis(1),axis(2)};
            const auto clip=[&](unsigned i){return eye[i]*p.x+eye[4+i]*p.y+eye[8+i]*p.z+eye[12+i];};
            const float a=clip(0), b=clip(1), w=clip(3);
            sides&=(a < -w ? 1:0)|(a > w ? 2:0)|(b < -w ? 4:0)|(b > w ? 8:0)|(w<=0 ? 16:0);
            const float u=(p.x-1)*.6F+p.z*.8F, v=p.y-2;
            shadow&=(u < -2 ? 1:0)|(u > 2 ? 2:0)|(v < -2 ? 4:0)|(v > 2 ? 8:0);
        }
        const bool camera=box.visible(planes),caster=box.casts(origin,right,up,2.F);
        CHECK(sides || camera);
        CHECK(shadow || caster);
        extra += (camera && sides) + (caster && shadow);
    }
    CHECK(extra<32);
    std::cout<<"40000 affine bounds vs corner oracle, conservative extras "<<extra<<"\n";
}

dve::CookedPolygonAsset make_triangle() {
    dve::CookedPolygonAsset asset; asset.objectId = 66U;
    dve::VoxelMaterialDefinition material; material.name = "IBL metal"; material.baseColor = {0.5F,0.6F,0.8F,0.25F}; material.blendMode = dve::MaterialBlendMode::Masked; material.metallic = 0.7F; material.roughness = 0.25F;
    asset.materials.push_back(material); asset.materialBindings.push_back({});
    asset.images.push_back({"base alpha", "image/raw", 1U, 1U, {255U,255U,255U,192U}});
    asset.images.push_back({"opacity", "image/raw", 1U, 1U, {128U,128U,128U,255U}});
    asset.samplers.push_back({});
    asset.textures.push_back({"base alpha", 0U, 0U});
    asset.textures.push_back({"opacity", 1U, 0U});
    asset.materialBindings[0].baseColor.texture = 0U;
    asset.materialBindings[0].opacity.texture = 1U;
    asset.vertices = {{{-0.8F,-0.8F,0.0F},{0,0,1},{1,0,0,1},{0,1},{1,1,1,1}},
                      {{ 0.8F,-0.8F,0.0F},{0,0,1},{1,0,0,1},{1,1},{1,1,1,1}},
                      {{ 0.0F, 0.8F,0.0F},{0,0,1},{1,0,0,1},{0.5F,0},{1,1,1,1}}};
    asset.indices = {0U,1U,2U}; asset.submeshes.push_back({"triangle",0U,3U,0U});
    asset.bounds = {{-0.8F,-0.8F,0.0F},{0.8F,0.8F,0.0F}}; asset.contentHash = dve::polygon_asset_content_hash(asset);
    CHECK(dve::validate_polygon_asset(asset)); return asset;
}
}

int main() {
    try {
        check_bounds();
        {
            // Replacing the visibility scratch (growth/resize) must go
            // through before_reuse, which defers past in-flight frames on a
            // real device, not a bare wait_idle drain.
            dve::rhi::NullDevice visibilityDevice;
            { dve::render::LiveVisibility visibility(visibilityDevice); }
            CHECK(visibilityDevice.before_reuse_calls() == 1U);
        }
        dve::rhi::NullDevice device; std::string error;
        dve::IblBakeSettings bake; bake.irradianceResolution=4U; bake.specularResolution=8U; bake.specularMipLevels=4U; bake.sampleCount=16U; bake.brdfResolution=8U;
        const auto assetLighting = dve::make_default_environment_lighting_asset(bake);
        dve::render::EnvironmentLightingGpuResources lighting;
        CHECK(dve::render::upload_environment_lighting(device, assetLighting, lighting, &error));
        dve::camera::CameraPose camera; camera.position={0,3,8}; camera.target={0,0,0}; camera.lens.farPlaneMeters=200.0F; camera.lens.aspectRatio=16.0F/9.0F;
        dve::render::CascadedShadowSettings settings; settings.cascadeResolution=64U; settings.maximumDistanceMeters=80.0F;
        const auto shadowPlan = dve::render::make_cascaded_shadow_plan(camera,{0.4F,0.8F,0.2F},settings);
        dve::render::CascadedShadowAtlasResources atlas; CHECK(dve::render::create_cascaded_shadow_atlas(device,shadowPlan,atlas,&error));
        CHECK(atlas.depthAtlas);

        const auto triangle = make_triangle(); dve::render::MeshRhiMirror mirror(device); CHECK(mirror.upload(triangle,&error));
        dve::render::LiveEnvironmentShaderBytecode bytecode;
        bytecode.skyboxVertex={std::byte{1}}; bytecode.skyboxFragment={std::byte{2}};
        bytecode.materialVertex={std::byte{3}}; bytecode.materialFragment={std::byte{4}};
        bytecode.shadowVertex={std::byte{5}}; bytecode.shadowFragment={std::byte{6}};
        dve::render::LiveEnvironmentRendererResources renderer;
        CHECK(dve::render::create_live_environment_renderer(device,lighting,atlas,bytecode,256U,dve::rhi::TextureFormat::RGBA8Unorm,renderer,&error));
        CHECK(renderer.preparedPipelineVariants==5U); // sky, depth prepass, material, opaque/masked shadow
        CHECK(renderer.skyboxPipeline && renderer.materialPipeline &&
              renderer.shadowOpaquePipeline && renderer.shadowMaskedPipeline);

        dve::rhi::TextureDesc color; color.width=96U;color.height=64U;color.usage=dve::rhi::TextureUsage::RenderTarget|dve::rhi::TextureUsage::CopySource;color.initialState=dve::rhi::ResourceState::RenderTarget;color.debugName="live environment color";
        dve::rhi::TextureDesc depth=color; depth.format=dve::rhi::TextureFormat::D32Float;depth.usage=dve::rhi::TextureUsage::DepthStencil|dve::rhi::TextureUsage::CopySource;depth.initialState=dve::rhi::ResourceState::DepthWrite;depth.debugName="live environment depth";
        const auto colorTarget=device.create_texture(color,&error); const auto depthTarget=device.create_texture(depth,&error); CHECK(colorTarget&&depthTarget);
        std::array<std::byte,256> constants{}; const dve::render::LivePolygonDraw draw{&mirror,&triangle,1U};
        dve::render::LiveEnvironmentFrameDesc frame; frame.colorTarget=colorTarget;frame.depthTarget=depthTarget;frame.width=96U;frame.height=64U;frame.frameConstants=constants;frame.polygonDraws=std::span(&draw,1U);
        dve::render::LiveEnvironmentFrameStats stats; dve::rhi::FenceHandle fence;
        CHECK(dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,renderer,frame,stats,&fence,&error));
        CHECK(fence&&device.fence_complete(fence)); CHECK(stats.skyboxDraws==1U); CHECK(stats.materialDraws==1U); CHECK(stats.shadowDraws==4U); CHECK(stats.cascadesRendered==8U);
        CHECK(stats.staticCascadesRendered==4U&&stats.dynamicCascadesRendered==4U);
        CHECK(stats.materialTriangles==1U&&stats.shadowTriangles==4U); CHECK(stats.alphaMaskedShadowDraws==4U); CHECK(stats.objectConstantRanges==1U); CHECK(stats.cascadeConstantRanges==4U);
        CHECK(stats.mainMaterialDescriptorsBound==1U); CHECK(stats.gpuMaterialRecordsBound==1U); CHECK(stats.gpuMappingRecordsBound==1U);
        CHECK(stats.texturedAlphaShadowDraws==4U); CHECK(stats.baseColorAlphaShadowDraws==4U); CHECK(stats.opacityTextureShadowDraws==4U);
        CHECK(stats.alphaTextureFallbackDraws==0U);
        CHECK(&renderer.shadowMaterials->residency()==renderer.materialResidency.get());
        CHECK(&renderer.mainMaterials->residency()==renderer.materialResidency.get());
        auto tableStats=renderer.shadowMaterials->stats(); CHECK(tableStats.materialDescriptorCount==1U); CHECK(tableStats.imageResourceCount==2U); CHECK(tableStats.samplerResourceCount==1U);
        auto mainTableStats=renderer.mainMaterials->stats(); CHECK(mainTableStats.materialDescriptorCount==1U); CHECK(mainTableStats.assetResourceCount==1U); CHECK(mainTableStats.materialRecordsUploaded==1U); CHECK(mainTableStats.mappingRecordsUploaded==1U); CHECK(mainTableStats.imageResourceCount==2U);
        auto residencyStats=renderer.materialResidency->stats(); CHECK(residencyStats.imagesUploaded==2U); CHECK(residencyStats.samplersCreated==1U); CHECK(residencyStats.retainedAssetCount==1U); CHECK(residencyStats.assetReferenceCount==2U);
        CHECK(renderer.preparedPipelineVariants==5U); // draw does not discover variants
        const auto recorded=device.statistics(); CHECK(recorded.renderPassesExecuted==3U); CHECK(recorded.indexedDrawsExecuted==6U);
        CHECK(stats.debugLabelsEmitted==0U);
        // Non-rigid instance transforms must not silently stretch metric recipes.
        auto detailed=triangle;detailed.materials[0].surfaceDetail.pattern=dve::SurfacePattern::Wood;
        detailed.contentHash=dve::polygon_asset_content_hash(detailed);
        auto scaledDraw=draw;scaledDraw.asset=&detailed;scaledDraw.objectToWorld[0]=2;
        frame.polygonDraws=std::span(&scaledDraw,1U);
        CHECK(!dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,renderer,frame,stats,&fence,&error));
        CHECK(error.find("rigid pose")!=std::string::npos);error.clear();
        frame.polygonDraws=std::span(&draw,1U);
        CHECK(!device.capabilities().debugLabels);

        // A transmission request must not silently fall through to opaque IBL
        // when the caller did not supply the optional optical fragment shader.
        auto optical=triangle;optical.materials[0].transmission=1;optical.materials[0].roughness=0;
        optical.materials[0].blendMode=dve::MaterialBlendMode::Opaque;optical.materials[0].baseColor.w=1;
        optical.contentHash=dve::polygon_asset_content_hash(optical);
        auto opticalDraw=draw;opticalDraw.asset=&optical;frame.polygonDraws=std::span(&opticalDraw,1U);
        CHECK(!dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,renderer,frame,stats,&fence,&error));
        CHECK(error.find("clear-glass shader")!=std::string::npos);error.clear();frame.polygonDraws=std::span(&draw,1U);

        // GPU debug markers (diagnostics.gpu_markers): a renderer created
        // with labels enabled wraps the shadow and main sections in named
        // RHI debug labels. The Null device rejects unbalanced submissions,
        // so a successful record also proves the labels balance; the Null
        // device itself claims no debugger-capture capability.
        dve::render::LiveEnvironmentRendererResources labeledRenderer;
        CHECK(dve::render::create_live_environment_renderer(device,lighting,atlas,bytecode,256U,dve::rhi::TextureFormat::RGBA8Unorm,labeledRenderer,&error,{},true));
        dve::render::LiveEnvironmentFrameStats labeledStats; dve::rhi::FenceHandle labeledFence;
        CHECK(dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,labeledRenderer,frame,labeledStats,&labeledFence,&error));
        CHECK(labeledStats.debugLabelsEmitted==2U);
        CHECK(dve::render::destroy_live_environment_renderer(device,labeledRenderer,&error));

        auto staticDraw=draw; staticDraw.staticShadowCaster=true; frame.polygonDraws=std::span(&staticDraw,1U); frame.dirtyCascades={0U}; frame.refreshStaticShadowCasters=false;
        CHECK(dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,renderer,frame,stats,&fence,&error));
        CHECK(stats.shadowDraws==0U); CHECK(stats.staticShadowDrawsSkipped==1U); CHECK(stats.persistentMaterialDescriptorHits==1U); CHECK(stats.persistentMainMaterialDescriptorHits==1U); CHECK(stats.cascadesRendered==1U);
        CHECK(stats.staticAtlasPasses==0U&&stats.dynamicAtlasPasses==1U); CHECK(stats.shadowDepthRegionsCleared==1U);
        frame.refreshStaticShadowCasters=true;
        CHECK(dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,renderer,frame,stats,&fence,&error));
        CHECK(stats.shadowDraws==1U); CHECK(stats.staticShadowDraws==1U); CHECK(stats.persistentMaterialDescriptorHits==1U);
        CHECK(stats.staticAtlasPasses==1U&&stats.dynamicAtlasPasses==1U); CHECK(stats.shadowDepthRegionsCleared==2U);
        CHECK(renderer.shadowMaterials->invalidate_asset(triangle.contentHash,&error));
        tableStats=renderer.shadowMaterials->stats(); CHECK(tableStats.materialDescriptorCount==0U); CHECK(tableStats.imageResourceCount==2U); CHECK(tableStats.samplerResourceCount==1U);
        residencyStats=renderer.materialResidency->stats(); CHECK(residencyStats.assetReferenceCount==1U); CHECK(residencyStats.imageResourceCount==2U);
        CHECK(renderer.shadowMaterials->ensure_material(triangle,0U,&error)); CHECK(renderer.shadowMaterials->find(triangle.contentHash,0U)!=nullptr);
        residencyStats=renderer.materialResidency->stats(); CHECK(residencyStats.assetReferenceCount==2U); CHECK(residencyStats.imagesUploaded==2U); CHECK(residencyStats.samplersCreated==1U);
        CHECK(renderer.mainMaterials->invalidate_asset(triangle.contentHash,&error)); CHECK(renderer.mainMaterials->stats().materialDescriptorCount==0U);
        residencyStats=renderer.materialResidency->stats(); CHECK(residencyStats.assetReferenceCount==1U); CHECK(residencyStats.imageResourceCount==2U);
        CHECK(renderer.mainMaterials->ensure_material(triangle,0U,&error)); CHECK(renderer.mainMaterials->find(triangle.contentHash,0U)!=nullptr);
        residencyStats=renderer.materialResidency->stats(); CHECK(residencyStats.assetReferenceCount==2U); CHECK(residencyStats.imagesUploaded==2U); CHECK(residencyStats.samplersCreated==1U);

        // skipHidden: a draw beside the picture and beside every shadow map is left out, one beside the picture alone keeps its
        // shadow, and copies in one draw are never judged.
        {
            constants={}; const std::array<float,16> flat{0.1F,0,0,0, 0,0.1F,0,0, 0,0,0.01F,0, 0,0,0.5F,1};
            std::memcpy(constants.data(),flat.data(),sizeof(flat));
            std::array<dve::render::LivePolygonDraw,3> three{draw,draw,draw}; three[1].objectToWorld[12]=14.0F; three[2].objectToWorld[12]=5000.0F;
            frame.polygonDraws=three; const auto dirty=frame.dirtyCascades; frame.dirtyCascades.clear();
            const auto record=[&]{return dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,renderer,frame,stats,&fence,&error);};
            CHECK(record()); CHECK(stats.materialDraws==3U && stats.shadowDraws==12U && stats.hiddenSubmeshes==0U);
            frame.skipHidden=true;
            CHECK(record()); CHECK(stats.materialDraws==1U && stats.hiddenSubmeshes==1U && stats.shadowDraws>=2U && stats.shadowDraws<=8U);
            three[2].instanceCount=2U;
            CHECK(record()); CHECK(stats.materialDraws==2U && stats.hiddenSubmeshes==0U);
            three[2].instanceCount=1U; three[1].shadowOnly=true; three[1].castsShadow=false;
            CHECK(record()); CHECK(stats.materialDraws==1U && stats.hiddenSubmeshes==2U);
            frame.skipHidden=false; frame.polygonDraws=std::span(&draw,1U); frame.dirtyCascades=dirty;
            // Another pose sends the corners and nothing else; a mesh of another size goes the long way.
            auto bent=triangle; bent.vertices[2].position.x=3.0F; dve::mark_polygon_asset_bent(triangle,bent);
            const auto sent=mirror.stats().uploadedBytes; const auto vertices=mirror.vertex_buffer();
            CHECK(mirror.upload_vertices(bent,&error)); CHECK(mirror.stats().uploadedBytes-sent==3U*sizeof(dve::render::GpuPolygonVertex));
            CHECK(mirror.vertex_buffer().index==vertices.index && mirror.bounds().maximum.x==3.0F && mirror.readback_matches(bent,&error));
            bent.vertices[2].position.x=std::numeric_limits<float>::quiet_NaN(); CHECK(!mirror.upload_vertices(bent,&error)); error.clear();
            dve::render::MeshRhiMirror empty(device); CHECK(empty.upload_vertices(triangle,&error) && empty.index_buffer());
            // As many corners, but another mesh: its materials must come along
            auto other=triangle; other.materials[0].roughness=0.123F; other.deformation=0U; other.contentHash=dve::polygon_asset_content_hash(other);
            CHECK(mirror.upload(triangle,&error)); const auto one=mirror.stats().uploadedBytes;
            CHECK(mirror.upload_vertices(other,&error) && mirror.stats().uploadedBytes-one>3U*sizeof(dve::render::GpuPolygonVertex) && mirror.readback_matches(other,&error));
            CHECK(mirror.upload(triangle,&error));
        }

        // Mixed ordinary and DASHR submeshes share one cooked asset and material table.
        auto mixed=make_triangle(); mixed.objectId=67U;
        mixed.materials[0].blendMode=dve::MaterialBlendMode::Opaque;
        mixed.materials.push_back(mixed.materials[0]);
        mixed.materialBindings.push_back(mixed.materialBindings[0]);
        mixed.images.push_back({"height", "image/raw", 1U, 1U, {128U,128U,128U,255U}});
        mixed.textures.push_back({"height",2U,0U});
        mixed.materialBindings[0].height.texture=2U;
        mixed.indices.insert(mixed.indices.end(),{0U,1U,2U});
        mixed.submeshes.push_back({"ordinary",3U,3U,1U});
        mixed.contentHash=dve::polygon_asset_content_hash(mixed);
        CHECK(dve::validate_polygon_asset(mixed));
        dve::render::MeshRhiMirror mixedMirror(device); CHECK(mixedMirror.upload(mixed,&error));
        dve::render::DashrShellShaderBytecode shellCode;
        shellCode.vertex={std::byte{1}}; shellCode.fragment={std::byte{2}};
        shellCode.pbrFragment={std::byte{3}}; shellCode.shadowFragment={std::byte{4}};
        dve::render::DashrShellRendererResources shellRenderer;
        CHECK(dve::render::create_dashr_shell_renderer(device,shellCode,
              dve::rhi::TextureFormat::RGBA8Unorm,4096U,shellRenderer,&error));
        dve::render::DashrLiveSurfaceInstance surface(device);
        const dve::render::DashrAtlasShaderBytecode atlasCode{
            {std::byte{1}},{std::byte{2}},{std::byte{3}}};
        CHECK(surface.initialize(mixed,{},atlasCode,64U,&error));
        const std::uint32_t selected=0U;
        dve::render::LivePolygonDraw mixedDraw{&mixedMirror,&mixed,1U};
        mixedDraw.dashr=&surface;
        mixedDraw.dashrSubmeshIndices=std::span(&selected,1U);
        mixedDraw.dashrCameraObjectPosition=camera.position;
        frame.polygonDraws=std::span(&mixedDraw,1U);
        frame.dashrRenderer=&shellRenderer;
        frame.cameraWorldPosition=camera.position;
        CHECK(dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,
              renderer,frame,stats,&fence,&error));
        CHECK(stats.materialDraws==1U && stats.dashrDraws==1U);
        CHECK(stats.dashrShadowDraws==1U && stats.shadowDraws==2U);
        CHECK(surface.published() && surface.atlas_updates()==1U);
        CHECK(dve::render::record_live_environment_frame(device,lighting,shadowPlan,atlas,
              renderer,frame,stats,&fence,&error));
        CHECK(surface.atlas_updates()==1U && surface.skipped_updates()==1U);
        surface.reset();
        CHECK(dve::render::destroy_dashr_shell_renderer(device,shellRenderer,&error));
        mixedMirror.reset();
        frame.dashrRenderer=nullptr;

        CHECK(device.destroy_texture(colorTarget,&error)); CHECK(device.destroy_texture(depthTarget,&error));
        CHECK(dve::render::destroy_live_environment_renderer(device,renderer,&error)); mirror.reset();
        CHECK(dve::render::destroy_cascaded_shadow_atlas(device,atlas,&error)); CHECK(dve::render::destroy_environment_lighting(device,lighting,&error));
        const auto lifetime=device.statistics(); CHECK(lifetime.texturesCreated==lifetime.texturesDestroyed); CHECK(lifetime.buffersCreated==lifetime.buffersDestroyed); CHECK(lifetime.bindGroupsCreated==lifetime.bindGroupsDestroyed); CHECK(lifetime.samplersCreated==lifetime.samplersDestroyed);
        std::cout << "dve_live_environment_renderer_tests: PASS\n"; return 0;
    } catch (const std::exception& e) { std::cerr << "dve_live_environment_renderer_tests: FAIL: " << e.what() << '\n'; return 1; }
}
