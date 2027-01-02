#include "dve/render/material_resource_residency.hpp"
#include "dve/render/polygon_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <span>
#include <utility>

namespace dve::render {
namespace {
void set_error(std::string* error, std::string message) {
    if (error) *error = std::move(message);
}

rhi::AddressMode to_address_mode(ImportedWrapMode mode) noexcept {
    switch (mode) {
    case ImportedWrapMode::ClampToEdge: return rhi::AddressMode::ClampToEdge;
    case ImportedWrapMode::MirroredRepeat: return rhi::AddressMode::MirroredRepeat;
    case ImportedWrapMode::Repeat: return rhi::AddressMode::Repeat;
    }
    return rhi::AddressMode::Repeat;
}

rhi::FilterMode to_filter(ImportedTextureFilter filter) noexcept {
    return filter == ImportedTextureFilter::Nearest ? rhi::FilterMode::Nearest
                                                     : rhi::FilterMode::Linear;
}
} // namespace

MaterialResourceResidency::~MaterialResourceResidency() { clear(); }

bool MaterialResourceResidency::retain_asset(std::uint64_t assetContentHash,
                                             std::string* error) {
    auto [it, inserted] = assetReferences_.try_emplace(assetContentHash, 0U);
    (void)inserted;
    if (it->second == std::numeric_limits<std::uint32_t>::max()) {
        set_error(error, "material residency asset reference count overflow");
        return false;
    }
    ++it->second;
    ++stats_.assetRetainCalls;
    return true;
}

bool MaterialResourceResidency::destroy_asset_resources(std::uint64_t assetContentHash,
                                                         std::string* error) noexcept {
    bool ok = true;
    std::string local;
    for (auto it = images_.begin(); it != images_.end();) {
        if (it->first.assetHash != assetContentHash) {
            ++it;
            continue;
        }
        if (const auto content = contents_.find(it->first); content != contents_.end()) {
            const auto shared = shared_.find(content->second); contents_.erase(content);
            if (shared != shared_.end()) {
                if (--shared->second.users != 0U) { it = images_.erase(it); continue; } // another model still shows it
                stats_.residentImageBytes-=shared->second.image.bytes;
                shared_.erase(shared);
            }
        }
        if (it->second.view && !device_.destroy_texture_view(it->second.view, &local)) {
            ok = false;
            if (error && error->empty()) *error = local;
            local.clear();
        }
        if (it->second.texture && !device_.destroy_texture(it->second.texture, &local)) {
            ok = false;
            if (error && error->empty()) *error = local;
            local.clear();
        }
        it = images_.erase(it);
    }
    for (auto it = samplers_.begin(); it != samplers_.end();) {
        if (it->first.assetHash != assetContentHash) {
            ++it;
            continue;
        }
        bool shouldDestroy = true;
        if (const auto descIt = samplerDescs_.find(it->first); descIt != samplerDescs_.end()) {
            const auto sharedIt = sharedSamplers_.find(descIt->second);
            samplerDescs_.erase(descIt);
            if (sharedIt != sharedSamplers_.end()) {
                if (--sharedIt->second.users != 0U) {
                    shouldDestroy = false;
                } else {
                    sharedSamplers_.erase(sharedIt);
                }
            }
        }
        if (shouldDestroy && it->second && !device_.destroy_sampler(it->second, &local)) {
            ok = false;
            if (error && error->empty()) *error = local;
            local.clear();
        }
        it = samplers_.erase(it);
    }
    ++stats_.assetEvictions;
    return ok;
}

bool MaterialResourceResidency::release_asset(std::uint64_t assetContentHash,
                                              std::string* error) {
    const auto it = assetReferences_.find(assetContentHash);
    if (it == assetReferences_.end() || it->second == 0U) {
        set_error(error, "material residency asset was released without a matching retain");
        return false;
    }
    ++stats_.assetReleaseCalls;
    --it->second;
    if (it->second != 0U) return true;
    assetReferences_.erase(it);
    return destroy_asset_resources(assetContentHash, error);
}

MaterialResourceResidency::ContentKey MaterialResourceResidency::content_key(const PolygonImage& image, MaterialImageInterpretation interpretation) noexcept {
    // Four strands of eight bytes at a time: a 2K picture in a few milliseconds
    std::array<std::uint64_t, 4> h{0x9E3779B97F4A7C15ULL, 0xC2B2AE3D27D4EB4FULL, 0x165667B19E3779F9ULL, 0x27D4EB2F165667C5ULL};
    const auto stir = [](std::uint64_t a, std::uint64_t v) { a = (a ^ v) * 0xFF51AFD7ED558CCDULL; return a ^ (a >> 32U); };
    const std::uint8_t* p = image.rgba8.data(); const std::size_t bytes = image.rgba8.size(); std::size_t i = 0;
    for (; i + 32U <= bytes; i += 32U) for (std::size_t k = 0; k < 4U; ++k) { std::uint64_t v; std::memcpy(&v, p + i + 8U * k, 8U); h[k] = stir(h[k], v); }
    for (; i < bytes; ++i) h[i % 4U] = stir(h[i % 4U], p[i]);
    return {stir(stir(stir(h[0], h[1]), h[2]), h[3]), stir(stir(stir(h[3] * 0xC4CEB9FE1A85EC53ULL, h[2]), h[1]), h[0]), static_cast<std::uint64_t>(image.width) << 32U | image.height, static_cast<std::uint64_t>(interpretation)};
}

bool MaterialResourceResidency::ensure_image(const CookedPolygonAsset& asset,
                                              std::uint32_t imageIndex,
                                              rhi::TextureViewHandle& view,
                                              std::string* error,
                                              MaterialImageInterpretation interpretation) {
    if (!is_retained(asset.contentHash)) {
        set_error(error, "material image requested before retaining its asset");
        return false;
    }
    const ImageKey key{asset.contentHash, imageIndex, interpretation};
    if (const auto it = images_.find(key); it != images_.end()) {
        view = it->second.view;
        ++stats_.imageCacheHits;
        return true;
    }
    if (imageIndex >= asset.images.size()) {
        set_error(error, "material image index is out of range");
        return false;
    }
    const auto& image = asset.images[imageIndex];
    if (image.width && image.height > std::numeric_limits<std::size_t>::max()/4U/image.width) {
        set_error(error,"material image dimensions overflow"); return false;
    }
    const std::size_t required = static_cast<std::size_t>(image.width) * image.height * 4U;
    if (image.width == 0U || image.height == 0U || image.rgba8.size() != required) {
        set_error(error, "material image payload is invalid");
        return false;
    }

    const ContentKey content = content_key(image, interpretation);
    if (const auto known = shared_.find(content); known != shared_.end()) {
        ++known->second.users; contents_.emplace(key, content); images_.emplace(key, known->second.image);
        view = known->second.image.view; ++stats_.imagesShared;
        return true;
    }

    std::string local;
    const auto chain=generate_texture_mips(image, interpretation==MaterialImageInterpretation::Normal,
                                          interpretation==MaterialImageInterpretation::SrgbColor);
    // Count only newly created interpretations. Shared content was resolved above.
    auto available=samplerPolicy_.imageBudgetBytes-stats_.residentImageBytes;
    for(const auto& level:chain.levels) {
        if(level.rgba8.size()>available) {
            set_error(error,"material texture budget exhausted before GPU allocation");
            return false;
        }
        available-=level.rgba8.size();
    }
    rhi::TextureDesc desc;
    desc.format = interpretation==MaterialImageInterpretation::SrgbColor
        ? rhi::TextureFormat::RGBA8Srgb : rhi::TextureFormat::RGBA8Unorm;
    desc.mipLevels=static_cast<std::uint32_t>(chain.levels.size());
    desc.width = image.width;
    desc.height = image.height;
    desc.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination | rhi::TextureUsage::CopySource;
    desc.initialState = rhi::ResourceState::ShaderRead;
    desc.debugName = "Shared polygon material image " + image.name;
    ImageResource created;created.mipLevels=desc.mipLevels;created.format=desc.format;
    created.texture = device_.create_texture(desc, &local);
    if (!created.texture) {
        set_error(error, local);
        return false;
    }
    for(std::uint32_t mip=0;mip<desc.mipLevels;++mip){
        const auto& level=chain.levels[mip];
        if(!device_.write_texture(created.texture,mip,0U,std::as_bytes(std::span(level.rgba8)),
                                  static_cast<std::size_t>(level.width)*4U,&local)){
            (void)device_.destroy_texture(created.texture,nullptr);
            set_error(error,local);return false;
        }
        created.bytes+=level.rgba8.size();
    }
    rhi::TextureViewDesc viewDesc;
    viewDesc.texture = created.texture;
    viewDesc.mipCount=desc.mipLevels;
    viewDesc.debugName = "Shared polygon material image view " + image.name;
    created.view = device_.create_texture_view(viewDesc, &local);
    if (!created.view) {
        (void)device_.destroy_texture(created.texture, nullptr);
        set_error(error, local);
        return false;
    }
    view = created.view;
    images_.emplace(key, created); contents_.emplace(key, content); shared_.emplace(content, SharedImage{created, 1U});
    ++stats_.imagesUploaded;
    stats_.mipLevelsUploaded+=desc.mipLevels;
    stats_.imageBytesUploaded+=created.bytes;
    stats_.residentImageBytes+=created.bytes;
    return true;
}

bool MaterialResourceResidency::ensure_sampler(
    const CookedPolygonAsset& asset, std::optional<std::uint32_t> samplerIndex,
    rhi::SamplerHandle& sampler, std::string* error) {
    if (!is_retained(asset.contentHash)) {
        set_error(error, "material sampler requested before retaining its asset");
        return false;
    }
    if(samplerIndex && *samplerIndex>=asset.samplers.size()){
        set_error(error,"material sampler index is out of range");return false;
    }
    const std::uint32_t encoded = samplerIndex ? *samplerIndex + 1U : 0U;
    const SamplerKey key{asset.contentHash, encoded};
    if (const auto it = samplers_.find(key); it != samplers_.end()) {
        sampler = it->second;
        ++stats_.samplerCacheHits;
        return true;
    }

    PolygonSampler source;
    if (samplerIndex) {
        if (*samplerIndex >= asset.samplers.size()) {
            set_error(error, "material sampler index is out of range");
            return false;
        }
        source = asset.samplers[*samplerIndex];
    }
    rhi::SamplerDesc desc;
    desc.minFilter = to_filter(source.minFilter);
    desc.magFilter = to_filter(source.magFilter);
    desc.mipmapFilter = desc.minFilter == rhi::FilterMode::Nearest
        ? rhi::MipmapFilterMode::Nearest : rhi::MipmapFilterMode::Linear;
    desc.addressU = to_address_mode(source.wrapS);
    desc.addressV = to_address_mode(source.wrapT);
    desc.addressW = rhi::AddressMode::Repeat;
    desc.debugName = "Shared polygon material sampler";
    if (samplerPolicy_.overrideFiltering) {
        desc.minFilter = samplerPolicy_.minFilter;
        desc.magFilter = samplerPolicy_.magFilter;
        desc.mipmapFilter = samplerPolicy_.mipmapFilter;
        const float grantedAnisotropy = effective_max_anisotropy();
        if (samplerPolicy_.anisotropy && grantedAnisotropy > 1.0F) {
            desc.anisotropy = true;
            desc.maximumAnisotropy = grantedAnisotropy;
        }
    }
    const SamplerDescKey descKey = sampler_desc_key(desc);
    if (const auto sharedIt = sharedSamplers_.find(descKey); sharedIt != sharedSamplers_.end()) {
        ++sharedIt->second.users;
        sampler = sharedIt->second.sampler;
        samplers_.emplace(key, sampler);
        samplerDescs_.emplace(key, descKey);
        ++stats_.samplerCacheHits;
        return true;
    }
    std::string local;
    sampler = device_.create_sampler(desc, &local);
    if (!sampler) {
        set_error(error, local);
        return false;
    }
    sharedSamplers_.emplace(descKey, SharedSampler{sampler, 1U});
    samplers_.emplace(key, sampler);
    samplerDescs_.emplace(key, descKey);
    ++stats_.samplersCreated;
    if (desc.anisotropy) ++stats_.anisotropicSamplersCreated;
    return true;
}

MaterialResourceResidency::SamplerDescKey MaterialResourceResidency::sampler_desc_key(
    const rhi::SamplerDesc& desc) noexcept {
    std::uint32_t anisoBits = 0U;
    const float maxAniso = desc.anisotropy ? desc.maximumAnisotropy : 1.0F;
    std::memcpy(&anisoBits, &maxAniso, sizeof(anisoBits));
    return {desc.minFilter, desc.magFilter, desc.mipmapFilter,
            desc.addressU, desc.addressV, desc.addressW,
            desc.anisotropy, anisoBits};
}

float MaterialResourceResidency::effective_max_anisotropy() const noexcept {
    if (!samplerPolicy_.overrideFiltering || !samplerPolicy_.anisotropy) return 1.0F;
    const float request = samplerPolicy_.requestedMaxAnisotropy;
    const float limit = device_.capabilities().maxSamplerAnisotropy;
    if (!std::isfinite(request) || request < 1.0F) return 1.0F;
    if (!std::isfinite(limit) || limit < 1.0F) return 1.0F;
    return (std::min)(request, limit);
}

const MaterialResidentImage* MaterialResourceResidency::find_image(std::uint64_t assetContentHash,
    std::uint32_t imageIndex,MaterialImageInterpretation interpretation) const noexcept {
    const auto found=images_.find({assetContentHash,imageIndex,interpretation});
    return found==images_.end()?nullptr:&found->second;
}

bool MaterialResourceResidency::is_retained(std::uint64_t assetContentHash) const noexcept {
    const auto it = assetReferences_.find(assetContentHash);
    return it != assetReferences_.end() && it->second > 0U;
}

std::uint32_t MaterialResourceResidency::reference_count(
    std::uint64_t assetContentHash) const noexcept {
    const auto it = assetReferences_.find(assetContentHash);
    return it == assetReferences_.end() ? 0U : it->second;
}

MaterialResourceResidencyStats MaterialResourceResidency::stats() const noexcept {
    auto result = stats_;
    result.retainedAssetCount = assetReferences_.size();
    result.imageResourceCount = images_.size();
    result.samplerResourceCount = samplers_.size();
    for (const auto& [asset, references] : assetReferences_) {
        (void)asset;
        result.assetReferenceCount += references;
    }
    return result;
}

void MaterialResourceResidency::clear() noexcept {
    for (auto& [key, shared] : shared_) {
        (void)key;
        auto& resource = shared.image;
        if (resource.view) (void)device_.destroy_texture_view(resource.view, nullptr);
        if (resource.texture) (void)device_.destroy_texture(resource.texture, nullptr);
    }
    images_.clear(); contents_.clear(); shared_.clear();
    stats_.residentImageBytes=0;
    for (auto& [key, shared] : sharedSamplers_) {
        (void)key;
        if (shared.sampler) (void)device_.destroy_sampler(shared.sampler, nullptr);
    }
    sharedSamplers_.clear();
    samplerDescs_.clear();
    samplers_.clear();
    assetReferences_.clear();
}

} // namespace dve::render
