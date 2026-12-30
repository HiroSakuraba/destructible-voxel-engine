#include "dve/render/main_material_table.hpp"
#include "dve/render/material_resource_residency.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "dve/render/shadow_material_table.hpp"
#include "dve/rhi/null_device.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <random>
#include <span>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("CHECK failed: ") + #x + " at " + std::to_string(__LINE__)); } while(false)

dve::CookedPolygonAsset make_asset() {
    dve::CookedPolygonAsset asset;
    asset.contentHash = 0x172172ULL;
    asset.materials.resize(1U);
    asset.materialBindings.resize(1U);
    asset.images.push_back({"base", "image/raw", 1U, 1U, {255U,128U,64U,192U}});
    asset.images.push_back({"opacity", "image/raw", 1U, 1U, {128U,0U,0U,255U}});
    asset.samplers.push_back({});
    asset.textures.push_back({"base", 0U, 0U});
    asset.textures.push_back({"opacity", 1U, 0U});
    asset.materialBindings[0].baseColor.texture = 0U;
    asset.materialBindings[0].opacity.texture = 1U;
    return asset;
}
// The smaller pictures are worked out from tables; here is the same by the formula, texel by texel.
std::vector<std::uint8_t> halved_by_formula(const dve::render::PolygonTextureMip& from, bool normal, bool srgb) {
    const auto light = [&](std::uint8_t b, std::size_t c) { const float v = b / 255.F; return !srgb || c == 3U ? v : v <= .04045F ? v / 12.92F : std::pow((v + .055F) / 1.055F, 2.4F); };
    std::vector<std::uint8_t> out;
    for (std::uint32_t y = 0; y < from.height / 2U; ++y) for (std::uint32_t x = 0; x < from.width / 2U; ++x) {
        std::array<float, 4> v{};
        for (std::uint32_t sy = 0; sy < 2U; ++sy) for (std::uint32_t sx = 0; sx < 2U; ++sx) for (std::size_t c = 0; c < 4U; ++c)
            v[c] = v[c] + light(from.rgba8[((static_cast<std::size_t>(2U * y + sy)) * from.width + 2U * x + sx) * 4U + c], c);
        for (float& c : v) c *= 0.25F;
        if (normal) {
            const dve::Float3 a{v[0] * 2 - 1, v[1] * 2 - 1, v[2] * 2 - 1}; const auto n = dve::length_squared(a) > 1e-12F ? dve::normalize(a) : dve::Float3{0, 0, 1};
            v = {n.x * .5F + .5F, n.y * .5F + .5F, n.z * .5F + .5F, v[3]};
        }
        for (std::size_t c = 0; c < 4U; ++c) {
            float e = v[c]; if (srgb && c < 3U) e = e <= 0.0031308F ? e * 12.92F : 1.055F * std::pow(e, 1 / 2.4F) - 0.055F;
            out.push_back(static_cast<std::uint8_t>(std::lround(std::clamp(e, 0.0F, 1.0F) * 255)));
        }
    }
    return out;
}
void test_mips_match_formula() {
    using namespace dve; using namespace dve::render;
    std::mt19937 random(7U);
    PolygonImage image{"noise", "image/raw", 512U, 256U, {}}; image.rgba8.resize(512U * 256U * 4U);
    // Noise, then one part of near-black texels, where the curve is steepest
    for (std::size_t i = 0; i < image.rgba8.size(); ++i) image.rgba8[i] = static_cast<std::uint8_t>(i < image.rgba8.size() / 2U ? random() % 256U : random() % 12U);
    for (const int kind : {0, 1, 2}) {
        const auto chain = generate_texture_mips(image, kind == 1, kind == 2);
        CHECK(chain.levels.size() == 10U && chain.levels.back().width == 1U && chain.levels.back().height == 1U);
        for (std::size_t i = 0; i + 1U < chain.levels.size() && chain.levels[i].height > 1U; ++i) CHECK(chain.levels[i + 1U].rgba8 == halved_by_formula(chain.levels[i], kind == 1, kind == 2));
    }
}
// Two models with the same picture: on the card once, there as long as either shows it.
void test_same_picture_once() {
    using namespace dve; using namespace dve::render;
    rhi::NullDevice device; MaterialResourceResidency residency(device); std::string error;
    const auto first = make_asset(); auto second = first; second.contentHash = 0x99ULL; auto third = first; third.contentHash = 0x77ULL; third.images[0].rgba8[3] = 7U;
    for (const std::uint64_t hash : {first.contentHash, second.contentHash, third.contentHash}) CHECK(residency.retain_asset(hash, &error));
    rhi::TextureViewHandle a, b, c, d;
    CHECK(residency.ensure_image(first, 0U, a, &error) && residency.ensure_image(second, 0U, b, &error) && residency.ensure_image(third, 0U, c, &error) &&
          residency.ensure_image(second, 0U, d, &error, MaterialImageInterpretation::SrgbColor));
    CHECK(a == b && c != a && d != a);
    CHECK(residency.stats().imagesUploaded == 3U && residency.stats().imagesShared == 1U && residency.stats().residentImageBytes == 12U);
    CHECK(residency.release_asset(first.contentHash, &error) && device.statistics().texturesDestroyed == 0U);
    CHECK(residency.find_image(second.contentHash, 0U, MaterialImageInterpretation::LinearData) != nullptr);
    CHECK(residency.release_asset(second.contentHash, &error) && device.statistics().texturesDestroyed == 2U);
    residency.clear();
    CHECK(device.statistics().texturesCreated == device.statistics().texturesDestroyed && device.statistics().textureViewsCreated == device.statistics().textureViewsDestroyed);
}
void test_typed_mip_residency() {
    using namespace dve;using namespace dve::render;
    rhi::NullDevice device;MaterialResourceResidency residency(device);std::string error;
    auto asset=make_asset();asset.images.clear();
    PolygonImage checker{"checker","image/raw",4,4,{}};
    PolygonImage normals{"normals","image/raw",4,4,{}};
    for(unsigned y=0;y<4;++y)for(unsigned x=0;x<4;++x){
        const auto v=static_cast<std::uint8_t>((x+y)%2?255:0);
        checker.rgba8.insert(checker.rgba8.end(),{v,v,v,v});
        normals.rgba8.insert(normals.rgba8.end(),{static_cast<std::uint8_t>(x%2?218:37),128,218,255});
    }
    PolygonImage odd{"odd","image/raw",5,3,{}};
    for(unsigned i=0;i<15;++i){auto v=static_cast<std::uint8_t>(i%5==4?255:0);odd.rgba8.insert(odd.rgba8.end(),{v,v,v,255});}
    asset.images={checker,normals,odd};asset.contentHash=polygon_asset_content_hash(asset);
    CHECK(residency.retain_asset(asset.contentHash,&error));
    rhi::TextureViewHandle linear,srgb,normal,normalMap,npot;
    CHECK(residency.ensure_image(asset,0,linear,&error,MaterialImageInterpretation::LinearData));
    CHECK(residency.ensure_image(asset,0,srgb,&error,MaterialImageInterpretation::SrgbColor));
    CHECK(residency.ensure_image(asset,0,normal,&error,MaterialImageInterpretation::Normal));
    CHECK(linear!=srgb&&linear!=normal&&srgb!=normal);
    CHECK(residency.ensure_image(asset,1,normalMap,&error,MaterialImageInterpretation::Normal));
    CHECK(residency.ensure_image(asset,2,npot,&error));
    const auto read=[&](unsigned image,MaterialImageInterpretation interpretation){
        const auto* info=residency.find_image(asset.contentHash,image,interpretation);
        CHECK(info&&info->mipLevels==3);std::array<std::byte,4> value{};
        CHECK(device.read_texture(info->texture,2,0,value,4,&error));return value;
    };
    const auto color=read(0,MaterialImageInterpretation::SrgbColor);
    const auto data=read(0,MaterialImageInterpretation::LinearData);
    CHECK(std::to_integer<unsigned>(color[0])==188U);
    CHECK(std::to_integer<unsigned>(color[3])==128U);
    CHECK(std::to_integer<unsigned>(data[0])==128U);
    const auto n=read(1,MaterialImageInterpretation::Normal);
    CHECK(std::to_integer<unsigned>(n[0])>=127&&std::to_integer<unsigned>(n[0])<=129);
    CHECK(std::to_integer<unsigned>(n[2])>=254);
    CHECK(std::to_integer<unsigned>(read(2,MaterialImageInterpretation::LinearData)[0])==51U);
    CHECK(residency.find_image(asset.contentHash,0,MaterialImageInterpretation::SrgbColor)->format==rhi::TextureFormat::RGBA8Srgb);
    rhi::TextureViewHandle cached;CHECK(residency.ensure_image(asset,0,cached,&error,MaterialImageInterpretation::SrgbColor));CHECK(cached==srgb);
    CHECK(residency.stats().imagesUploaded==5&&residency.stats().mipLevelsUploaded==15);
    CHECK(residency.stats().residentImageBytes==408&&residency.stats().imageBytesUploaded==408);
    rhi::SamplerHandle sampler;CHECK(residency.ensure_sampler(asset,{},sampler,&error));
    CHECK(!residency.ensure_sampler(asset,std::numeric_limits<std::uint32_t>::max(),sampler,&error));error.clear();
    auto edited=asset;edited.images[0].rgba8.assign(64,255);edited.contentHash=polygon_asset_content_hash(edited);
    CHECK(edited.contentHash!=asset.contentHash&&residency.retain_asset(edited.contentHash,&error));
    CHECK(residency.ensure_image(edited,0,cached,&error,MaterialImageInterpretation::SrgbColor));CHECK(cached!=srgb);
    std::array<std::byte,4> fresh{};const auto* info=residency.find_image(edited.contentHash,0,MaterialImageInterpretation::SrgbColor);
    CHECK(device.read_texture(info->texture,2,0,fresh,4,&error)&&fresh[0]==std::byte{255});
    CHECK(residency.release_asset(edited.contentHash,&error));
    CHECK(residency.release_asset(asset.contentHash,&error));
    CHECK(residency.stats().residentImageBytes==0&&residency.stats().imageResourceCount==0);
    CHECK(device.statistics().texturesCreated==device.statistics().texturesDestroyed);
    CHECK(device.statistics().textureViewsCreated==device.statistics().textureViewsDestroyed);
}

}

int main() {
    try {
        test_mips_match_formula(); test_same_picture_once(); test_typed_mip_residency();
        dve::rhi::NullDevice device;
        dve::render::MaterialResourceResidency residency(device);
        dve::render::MainMaterialDescriptorTable mainTable(device, residency);
        dve::render::ShadowMaterialDescriptorTable shadowTable(device, residency);
        std::string error;

        dve::rhi::TextureDesc shadowDesc;
        shadowDesc.format = dve::rhi::TextureFormat::D32Float;
        shadowDesc.width = 4U;
        shadowDesc.height = 4U;
        shadowDesc.usage = dve::rhi::TextureUsage::Sampled | dve::rhi::TextureUsage::DepthStencil;
        shadowDesc.initialState = dve::rhi::ResourceState::ShaderRead;
        const auto staticShadow = device.create_texture(shadowDesc, &error);
        const auto dynamicShadow = device.create_texture(shadowDesc, &error);
        dve::rhi::TextureViewDesc viewDesc;
        viewDesc.texture = staticShadow;
        const auto staticView = device.create_texture_view(viewDesc, &error);
        viewDesc.texture = dynamicShadow;
        const auto dynamicView = device.create_texture_view(viewDesc, &error);
        dve::rhi::SamplerDesc comparisonDesc;
        comparisonDesc.comparison = true;
        const auto comparisonSampler = device.create_sampler(comparisonDesc, &error);
        CHECK(staticShadow && dynamicShadow && staticView && dynamicView && comparisonSampler);
        CHECK(mainTable.initialize(staticView, dynamicView, comparisonSampler, &error));
        CHECK(shadowTable.initialize(&error));

        const auto asset = make_asset();
        CHECK(mainTable.ensure_material(asset, 0U, &error));
        auto shared = residency.stats();
        CHECK(shared.imagesUploaded == 2U);
        CHECK(shared.samplersCreated == 1U);
        CHECK(shared.assetReferenceCount == 1U);
        CHECK(shared.imageResourceCount == 2U);
        CHECK(shared.samplerResourceCount == 1U);

        const auto afterMain = device.statistics();
        CHECK(shadowTable.ensure_material(asset, 0U, &error));
        shared = residency.stats();
        CHECK(shared.imagesUploaded == 2U);
        CHECK(shared.samplersCreated == 1U);
        CHECK(shared.imageCacheHits >= 2U);
        CHECK(shared.samplerCacheHits >= 2U);
        CHECK(shared.assetReferenceCount == 2U);
        const auto afterShadow = device.statistics();
        CHECK(afterShadow.texturesCreated == afterMain.texturesCreated);
        CHECK(afterShadow.textureViewsCreated == afterMain.textureViewsCreated);
        CHECK(afterShadow.samplersCreated == afterMain.samplersCreated);

        CHECK(mainTable.invalidate_asset(asset.contentHash, &error));
        shared = residency.stats();
        CHECK(shared.assetReferenceCount == 1U);
        CHECK(shared.imageResourceCount == 2U);
        CHECK(shared.samplerResourceCount == 1U);
        CHECK(shadowTable.find(asset.contentHash, 0U) != nullptr);

        CHECK(shadowTable.invalidate_asset(asset.contentHash, &error));
        shared = residency.stats();
        CHECK(shared.assetReferenceCount == 0U);
        CHECK(shared.retainedAssetCount == 0U);
        CHECK(shared.imageResourceCount == 0U);
        CHECK(shared.samplerResourceCount == 0U);
        CHECK(shared.assetEvictions == 1U);

        // Cross-asset sampler deduplication: two distinct assets with identical sampler parameters
        // must share a single RHI sampler object until both assets are released.
        auto assetA = make_asset();
        auto assetB = make_asset();
        assetB.contentHash = assetA.contentHash ^ 0x55AA55AA55AA55AAULL;
        const auto samplersBeforeDedup = device.statistics().samplersCreated;
        CHECK(residency.retain_asset(assetA.contentHash, &error));
        CHECK(residency.retain_asset(assetB.contentHash, &error));
        dve::rhi::SamplerHandle sampA{}, sampB{};
        CHECK(residency.ensure_sampler(assetA, 0U, sampA, &error));
        CHECK(residency.ensure_sampler(assetB, 0U, sampB, &error));
        CHECK(sampA && sampA == sampB);
        CHECK(device.statistics().samplersCreated == samplersBeforeDedup + 1U);
        CHECK(residency.release_asset(assetA.contentHash, &error));
        CHECK(device.statistics().samplersDestroyed < device.statistics().samplersCreated);
        CHECK(residency.release_asset(assetB.contentHash, &error));

        shadowTable.clear();
        mainTable.clear();
        CHECK(device.destroy_sampler(comparisonSampler, &error));
        CHECK(device.destroy_texture_view(dynamicView, &error));
        CHECK(device.destroy_texture_view(staticView, &error));
        CHECK(device.destroy_texture(dynamicShadow, &error));
        CHECK(device.destroy_texture(staticShadow, &error));
        const auto lifetime = device.statistics();
        CHECK(lifetime.buffersCreated == lifetime.buffersDestroyed);
        CHECK(lifetime.texturesCreated == lifetime.texturesDestroyed);
        CHECK(lifetime.textureViewsCreated == lifetime.textureViewsDestroyed);
        CHECK(lifetime.samplersCreated == lifetime.samplersDestroyed);
        CHECK(lifetime.bindGroupsCreated == lifetime.bindGroupsDestroyed);
        std::cout << "dve_shared_material_residency_tests: PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "dve_shared_material_residency_tests: FAIL: " << e.what() << '\n';
        return 1;
    }
}
