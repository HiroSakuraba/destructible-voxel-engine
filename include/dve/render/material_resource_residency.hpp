#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>

#include "dve/polygon_asset.hpp"
#include "dve/rhi/device.hpp"

namespace dve::render {

enum class MaterialImageInterpretation : std::uint8_t { LinearData, SrgbColor, Normal };

// Non-owning diagnostic view; valid until this asset is evicted or the pool is cleared.
struct MaterialResidentImage {
    rhi::TextureHandle texture;
    rhi::TextureViewHandle view;
    std::size_t bytes{};
    std::uint32_t mipLevels{};
    rhi::TextureFormat format{rhi::TextureFormat::RGBA8Unorm};
};

struct MaterialResourceResidencyStats {
    std::uint64_t assetRetainCalls{};
    std::uint64_t assetReleaseCalls{};
    std::uint64_t assetEvictions{};
    std::uint64_t imagesUploaded{};
    std::uint64_t imagesShared{};   // the same picture was already there, from another model
    std::uint64_t mipLevelsUploaded{};
    std::uint64_t imageBytesUploaded{};
    std::size_t residentImageBytes{};
    std::uint64_t imageCacheHits{};
    std::uint64_t samplersCreated{};
    std::uint64_t samplerCacheHits{};
    std::uint64_t anisotropicSamplersCreated{};
    std::uint64_t mipmapFallbackSamplersCreated{};
    std::size_t retainedAssetCount{};
    std::size_t assetReferenceCount{};
    std::size_t imageResourceCount{};
    std::size_t samplerResourceCount{};
};

// Global sampling policy for shared material samplers (the render.texture_filter
// and render.anisotropy settings resolve into this). With overrideFiltering off,
// samplers keep their authored filter modes and anisotropy stays disabled.
// When on, the policy replaces the authored filter selection for every shared
// scene-texture sampler; wrap modes stay authored. UI and other dedicated
// samplers are created outside the residency and are never affected.
struct MaterialSamplerPolicy {
    bool overrideFiltering{};
    rhi::FilterMode minFilter{rhi::FilterMode::Linear};
    rhi::FilterMode magFilter{rhi::FilterMode::Linear};
    rhi::MipmapFilterMode mipmapFilter{rhi::MipmapFilterMode::Linear};
    bool anisotropy{};
    float requestedMaxAnisotropy{1.0F};
    std::uint64_t imageBudgetBytes{~std::uint64_t{0}};
};

// Shared owner for authored polygon-material images and samplers. Descriptor tables retain an
// asset once while any of their bind groups reference that asset. GPU resources are destroyed only
// after the final table releases the asset, preventing main/shadow duplication and premature frees.
class MaterialResourceResidency {
public:
    explicit MaterialResourceResidency(rhi::IDevice& device,
                                       MaterialSamplerPolicy samplerPolicy = {})
        : device_(device), samplerPolicy_(samplerPolicy) {}
    ~MaterialResourceResidency();
    MaterialResourceResidency(const MaterialResourceResidency&) = delete;
    MaterialResourceResidency& operator=(const MaterialResourceResidency&) = delete;

    [[nodiscard]] const MaterialSamplerPolicy& sampler_policy() const noexcept {
        return samplerPolicy_;
    }
    // The anisotropy level actually granted under the policy: the request
    // clamped to the device limit, or 1 when anisotropy is not in effect.
    [[nodiscard]] float effective_max_anisotropy() const noexcept;

    bool set_image_budget(std::uint64_t bytes) noexcept {
        if (stats_.residentImageBytes>bytes) return false;
        samplerPolicy_.imageBudgetBytes=bytes;
        return true;
    }
    bool retain_asset(std::uint64_t assetContentHash, std::string* error = nullptr);
    bool release_asset(std::uint64_t assetContentHash, std::string* error = nullptr);
    bool ensure_image(const CookedPolygonAsset& asset, std::uint32_t imageIndex,
                      rhi::TextureViewHandle& view, std::string* error = nullptr,
                      MaterialImageInterpretation interpretation = MaterialImageInterpretation::LinearData);
    bool ensure_sampler(const CookedPolygonAsset& asset,
                        std::optional<std::uint32_t> samplerIndex,
                        rhi::SamplerHandle& sampler, std::string* error = nullptr);
    [[nodiscard]] const MaterialResidentImage* find_image(std::uint64_t assetContentHash,
        std::uint32_t imageIndex, MaterialImageInterpretation interpretation) const noexcept;
    [[nodiscard]] bool is_retained(std::uint64_t assetContentHash) const noexcept;
    [[nodiscard]] std::uint32_t reference_count(std::uint64_t assetContentHash) const noexcept;
    [[nodiscard]] MaterialResourceResidencyStats stats() const noexcept;
    void clear() noexcept;

private:
    struct ImageKey {
        std::uint64_t assetHash{};
        std::uint32_t imageIndex{};
        MaterialImageInterpretation interpretation{};
        friend bool operator==(const ImageKey&, const ImageKey&) = default;
    };
    struct SamplerKey {
        std::uint64_t assetHash{};
        std::uint32_t encodedIndex{};
        friend bool operator==(const SamplerKey&, const SamplerKey&) = default;
    };
    struct KeyHash {
        template <class Key>
        std::size_t operator()(const Key& key) const noexcept {
            std::uint32_t index{};
            if constexpr (requires { key.imageIndex; }) index = key.imageIndex;
            else index = key.encodedIndex;
            std::uint64_t value = key.assetHash ^ (static_cast<std::uint64_t>(index) << 32U);
            if constexpr (requires { key.interpretation; })
                value ^= static_cast<std::uint64_t>(key.interpretation)*0x9e3779b97f4a7c15ULL;
            value ^= value >> 33U; value *= 0xff51afd7ed558ccdULL;
            value ^= value >> 33U; value *= 0xc4ceb9fe1a85ec53ULL;
            value ^= value >> 33U;
            return static_cast<std::size_t>(value);
        }
    };
    using ImageResource = MaterialResidentImage;
    // Pictures that hold the same are on the card once, whichever models they came with
    struct ContentKey {
        std::uint64_t low{}, high{}, size{}, interpretation{};
        friend auto operator<=>(const ContentKey&, const ContentKey&) = default;
    };
    struct SharedImage { ImageResource image; std::uint32_t users{}; };
    struct SamplerDescKey {
        rhi::FilterMode minFilter{};
        rhi::FilterMode magFilter{};
        rhi::MipmapFilterMode mipmapFilter{};
        rhi::AddressMode addressU{};
        rhi::AddressMode addressV{};
        rhi::AddressMode addressW{};
        bool anisotropy{};
        std::uint32_t maxAnisotropyBits{};
        friend auto operator<=>(const SamplerDescKey&, const SamplerDescKey&) = default;
    };
    struct SharedSampler { rhi::SamplerHandle sampler{}; std::uint32_t users{}; };
    [[nodiscard]] static ContentKey content_key(const PolygonImage& image, MaterialImageInterpretation interpretation) noexcept;
    [[nodiscard]] static SamplerDescKey sampler_desc_key(const rhi::SamplerDesc& desc) noexcept;

    bool destroy_asset_resources(std::uint64_t assetContentHash,
                                 std::string* error) noexcept;

    rhi::IDevice& device_;
    MaterialSamplerPolicy samplerPolicy_{};
    std::unordered_map<std::uint64_t, std::uint32_t> assetReferences_;
    std::unordered_map<ImageKey, ImageResource, KeyHash> images_;
    std::unordered_map<ImageKey, ContentKey, KeyHash> contents_;
    std::map<ContentKey, SharedImage> shared_;
    std::unordered_map<SamplerKey, rhi::SamplerHandle, KeyHash> samplers_;
    std::unordered_map<SamplerKey, SamplerDescKey, KeyHash> samplerDescs_;
    std::map<SamplerDescKey, SharedSampler> sharedSamplers_;
    MaterialResourceResidencyStats stats_{};
};

} // namespace dve::render
