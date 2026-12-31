#include "dve/render/texture_residency.hpp"

#include "dve/render/polygon_renderer.hpp"
#include "dve/inverse_lod.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace dve::render {
namespace {
void set_error(std::string* error, std::string_view text) {
    if (error) error->assign(text);
}

std::size_t mip_bytes(const PolygonTextureMipChain& chain) noexcept {
    std::size_t total{};
    for (const auto& level : chain.levels) total += level.rgba8.size();
    return total;
}

float srgb_to_linear(std::uint8_t value) noexcept {
    const float encoded = static_cast<float>(value) / 255.0F;
    return encoded <= 0.04045F ? encoded / 12.92F
                               : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
}

std::uint8_t linear_to_srgb(float value) noexcept {
    value = std::clamp(value, 0.0F, 1.0F);
    const float encoded = value <= 0.0031308F ? value * 12.92F
                                              : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
    return static_cast<std::uint8_t>(std::clamp(encoded * 255.0F + 0.5F, 0.0F, 255.0F));
}

std::uint8_t average_byte(const PolygonTextureMip& source, std::uint32_t x, std::uint32_t y,
                          std::uint32_t channel) noexcept {
    std::uint32_t sum{};
    for (std::uint32_t offsetY = 0; offsetY < 2U; ++offsetY) {
        for (std::uint32_t offsetX = 0; offsetX < 2U; ++offsetX) {
            const std::uint32_t sourceX = std::min(source.width - 1U, x * 2U + offsetX);
            const std::uint32_t sourceY = std::min(source.height - 1U, y * 2U + offsetY);
            sum += source.rgba8[(static_cast<std::size_t>(sourceY) * source.width + sourceX) * 4U + channel];
        }
    }
    return static_cast<std::uint8_t>((sum + 2U) / 4U);
}
} // namespace

PolygonTextureMipChain generate_semantic_texture_mips(const PolygonImage& image,
                                                       TextureSemantic semantic) {
    if (semantic == TextureSemantic::Opacity) {
        auto chain=generate_texture_mips(image);
        // Target the unmodified area-filtered parent, avoiding cumulative sharpening.
        for (auto level=chain.levels.size(); level>1; --level) {
            const auto& parent=chain.levels[level-2];
            fit_lod_alpha(parent.rgba8,parent.width,parent.height,chain.levels[level-1].rgba8);
        }
        return chain;
    }
    PolygonTextureMipChain chain;
    const std::size_t required = static_cast<std::size_t>(image.width) * image.height * 4U;
    if (image.width == 0U || image.height == 0U || image.rgba8.size() != required) return chain;
    chain.levels.push_back({image.width, image.height, image.rgba8});
    while (chain.levels.back().width > 1U || chain.levels.back().height > 1U) {
        const PolygonTextureMip& source = chain.levels.back();
        PolygonTextureMip next;
        next.width = std::max(1U, source.width / 2U);
        next.height = std::max(1U, source.height / 2U);
        next.rgba8.resize(static_cast<std::size_t>(next.width) * next.height * 4U);
        for (std::uint32_t y = 0U; y < next.height; ++y) {
            for (std::uint32_t x = 0U; x < next.width; ++x) {
                const std::size_t destination = (static_cast<std::size_t>(y) * next.width + x) * 4U;
                if (semantic == TextureSemantic::Normal) {
                    float nx{}, ny{}, nz{};
                    for (std::uint32_t offsetY = 0; offsetY < 2U; ++offsetY) {
                        for (std::uint32_t offsetX = 0; offsetX < 2U; ++offsetX) {
                            const std::uint32_t sourceX = std::min(source.width - 1U, x * 2U + offsetX);
                            const std::uint32_t sourceY = std::min(source.height - 1U, y * 2U + offsetY);
                            const std::size_t pixel =
                                (static_cast<std::size_t>(sourceY) * source.width + sourceX) * 4U;
                            nx += static_cast<float>(source.rgba8[pixel]) / 127.5F - 1.0F;
                            ny += static_cast<float>(source.rgba8[pixel + 1U]) / 127.5F - 1.0F;
                            nz += static_cast<float>(source.rgba8[pixel + 2U]) / 127.5F - 1.0F;
                        }
                    }
                    const float magnitude = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (magnitude > 1.0e-8F) {
                        nx /= magnitude; ny /= magnitude; nz /= magnitude;
                    } else {
                        nx = 0.0F; ny = 0.0F; nz = 1.0F;
                    }
                    const auto encode = [](float value) {
                        return static_cast<std::uint8_t>(std::clamp((value * 0.5F + 0.5F) * 255.0F + 0.5F,
                                                                    0.0F, 255.0F));
                    };
                    next.rgba8[destination] = encode(nx);
                    next.rgba8[destination + 1U] = encode(ny);
                    next.rgba8[destination + 2U] = encode(nz);
                    next.rgba8[destination + 3U] = average_byte(source, x, y, 3U);
                } else if (semantic == TextureSemantic::BaseColor || semantic == TextureSemantic::Emissive) {
                    for (std::uint32_t channel = 0U; channel < 3U; ++channel) {
                        float sum{};
                        for (std::uint32_t offsetY = 0; offsetY < 2U; ++offsetY) {
                            for (std::uint32_t offsetX = 0; offsetX < 2U; ++offsetX) {
                                const std::uint32_t sourceX = std::min(source.width - 1U, x * 2U + offsetX);
                                const std::uint32_t sourceY = std::min(source.height - 1U, y * 2U + offsetY);
                                const std::size_t pixel =
                                    (static_cast<std::size_t>(sourceY) * source.width + sourceX) * 4U;
                                sum += srgb_to_linear(source.rgba8[pixel + channel]);
                            }
                        }
                        next.rgba8[destination + channel] = linear_to_srgb(sum * 0.25F);
                    }
                    next.rgba8[destination + 3U] = average_byte(source, x, y, 3U);
                } else {
                    for (std::uint32_t channel = 0U; channel < 4U; ++channel)
                        next.rgba8[destination + channel] = average_byte(source, x, y, channel);
                }
            }
        }
        chain.levels.push_back(std::move(next));
    }
    return chain;
}

TextureResidencyManager::TextureResidencyManager(rhi::IDevice& device, std::size_t budgetBytes,
                                                 TextureBc7Encoder encoder,
                                                 TextureBc5Encoder bc5Encoder)
    : device_(device), bc7Encoder_(std::move(encoder)), bc5Encoder_(std::move(bc5Encoder)) {
    stats_.budgetBytes = std::max<std::size_t>(budgetBytes, 4U);
}

TextureResidencyManager::~TextureResidencyManager() { clear(); }

std::uint64_t TextureResidencyManager::image_hash(const PolygonImage& image) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&](std::uint8_t value) mutable {
        hash ^= value; hash *= 1099511628211ULL;
    };
    for (unsigned char c : image.name) mix(c);
    for (unsigned char c : image.mimeType) mix(c);
    for (unsigned shift = 0; shift < 32; shift += 8) mix(static_cast<std::uint8_t>(image.width >> shift));
    for (unsigned shift = 0; shift < 32; shift += 8) mix(static_cast<std::uint8_t>(image.height >> shift));
    for (std::uint8_t value : image.rgba8) mix(value);
    return hash;
}

bool TextureResidencyManager::enqueue(TextureUploadRequest request, std::string* error) {
    if (request.assetId == 0U || request.image.width == 0U || request.image.height == 0U ||
        request.image.rgba8.size() != static_cast<std::size_t>(request.image.width) *
                                      request.image.height * 4U) {
        set_error(error, "texture residency request is invalid"); return false;
    }
    Pending pending;
    pending.sourceHash = image_hash(request.image);
    pending.request = std::move(request);
    if (pending.request.generateMips)
        pending.mipChain = generate_semantic_texture_mips(pending.request.image, pending.request.semantic);
    else pending.mipChain.levels.push_back({pending.request.image.width, pending.request.image.height,
                                            pending.request.image.rgba8});
    pending.bytes = mip_bytes(pending.mipChain);
    if (pending.mipChain.levels.empty() || pending.bytes == 0U) {
        set_error(error, "texture residency mip generation failed"); return false;
    }
    // Cheap duplicate/unchanged check BEFORE the expensive encode, so unchanged hot reloads and
    // rejected duplicates never pay per-block compression or hold the encoder's global mutex.
    {
        std::scoped_lock lock(mutex_);
        const auto early = admit_locked(pending, error);
        if (early == Admission::Rejected) return false;
        if (early == Admission::Unchanged) return true;
    }
    // Encode on the ingestion thread, never inside pump() on the render thread.
    // The encoder is an optional host-supplied worker-safe callback, with no RHI access.
    if (pending.request.compression == TextureCompressionPreference::PreferBc7 && bc7Encoder_) {
        bool ok = false;
        try {
            std::string encodeError;
            ok = bc7Encoder_(pending.mipChain, pending.bc7Blocks, &encodeError);
        } catch (...) {
            ok = false; // fail back to decoded RGBA8, preserving authoritative source
        }
        if (ok && pending.bc7Blocks.size() == pending.mipChain.levels.size()) {
            for (std::size_t level=0U; level<pending.bc7Blocks.size(); ++level) {
                const auto& mip = pending.mipChain.levels[level];
                const auto bytes = rhi::texture_row_bytes(rhi::TextureFormat::BC7RGBAUnorm, mip.width) *
                                   rhi::texture_rows(rhi::TextureFormat::BC7RGBAUnorm, mip.height);
                if (pending.bc7Blocks[level].size() != bytes ||
                    bytes > std::numeric_limits<std::size_t>::max() - pending.encodedBytes) {
                    ok = false; break;
                }
                pending.encodedBytes += bytes;
            }
        } else ok = false;
        if (!ok || pending.encodedBytes == 0U) {
            pending.bc7Blocks.clear();
            pending.encodedBytes = 0U;
            pending.encodeFailed = true;
        }
    }
    if (pending.request.compression == TextureCompressionPreference::PreferBc5ForNormals &&
        pending.request.semantic == TextureSemantic::Normal && bc5Encoder_) {
        bool ok=false;
        try {
            std::string encodeError;
            ok=bc5Encoder_(pending.mipChain,pending.bc5Blocks,&encodeError);
        } catch (...) {
            ok=false;
        }
        if (ok && pending.bc5Blocks.size()==pending.mipChain.levels.size()) {
            for (std::size_t level=0U;level<pending.bc5Blocks.size();++level) {
                const auto& mip=pending.mipChain.levels[level];
                const auto bytes=rhi::texture_row_bytes(rhi::TextureFormat::BC5RGUnorm,mip.width)*
                                 rhi::texture_rows(rhi::TextureFormat::BC5RGUnorm,mip.height);
                if (pending.bc5Blocks[level].size()!=bytes ||
                    bytes>std::numeric_limits<std::size_t>::max()-pending.bc5EncodedBytes) {
                    ok=false; break;
                }
                pending.bc5EncodedBytes+=bytes;
            }
        } else ok=false;
        if (!ok || pending.bc5EncodedBytes==0U) {
            pending.bc5Blocks.clear();
            pending.bc5EncodedBytes=0U;
            pending.encodeFailed=true;
        }
    }
    std::scoped_lock lock(mutex_);
    if (pending.encodedBytes != 0U || pending.bc5EncodedBytes != 0U) ++stats_.compressionEncoded;
    if (pending.encodeFailed) ++stats_.compressionEncodeFailures;
    // Re-check under the lock: another producer may have queued/published the same asset while
    // this thread was encoding. (Only one terminal duplicate/unchanged stat is ever counted per
    // call, because the early check returned before reaching here if it had counted one.)
    const auto admitted = admit_locked(pending, error);
    if (admitted == Admission::Rejected) return false;
    if (admitted == Admission::Unchanged) return true;
    const auto queued = std::find_if(pending_.begin(), pending_.end(), [&](const Pending& item) {
        return item.request.assetId == pending.request.assetId;
    });
    if (queued != pending_.end()) {
        stats_.pendingBytes -= queued->bytes;
        stats_.pendingBytes += pending.bytes;
        *queued = std::move(pending);
        ++stats_.requestsQueued;
        ++stats_.pendingRequestsReplaced;
        return true;
    }
    stats_.pendingBytes += pending.bytes;
    ++stats_.requestsQueued;
    pending_.push_back(std::move(pending));
    stats_.pendingCount = pending_.size();
    return true;
}

TextureResidencyManager::Admission TextureResidencyManager::admit_locked(
    const Pending& pending, std::string* error) {
    const auto queued = std::find_if(pending_.begin(), pending_.end(), [&](const Pending& item) {
        return item.request.assetId == pending.request.assetId;
    });
    if (queued != pending_.end()) {
        if (pending.request.mode != TextureUploadMode::ReplaceIfChanged) {
            ++stats_.duplicateRequests;
            set_error(error, "texture asset id is already queued");
            return Admission::Rejected;
        }
        if (queued->sourceHash == pending.sourceHash &&
            queued->request.semantic == pending.request.semantic &&
            queued->request.compression == pending.request.compression &&
            queued->request.generateMips == pending.request.generateMips) {
            ++stats_.unchangedRequests;
            return Admission::Unchanged;
        }
        return Admission::Proceed;
    }
    if (const auto resident = resident_.find(pending.request.assetId); resident != resident_.end()) {
        if (pending.request.mode != TextureUploadMode::ReplaceIfChanged) {
            ++stats_.duplicateRequests;
            set_error(error, "texture asset id is already resident");
            return Admission::Rejected;
        }
        if (resident->second.sourceHash == pending.sourceHash &&
            resident->second.semantic == pending.request.semantic &&
            resident->second.compression == pending.request.compression &&
            resident->second.generatedMips == pending.request.generateMips) {
            ++stats_.unchangedRequests;
            resident->second.lastUseSerial = serial_++;
            return Admission::Unchanged;
        }
    }
    return Admission::Proceed;
}

TextureResidencyManager::UploadChoice TextureResidencyManager::choose_upload(
    const Pending& pending) const {
    UploadChoice choice;
    choice.format=rhi::TextureFormat::RGBA8Unorm;
    choice.bytes=pending.bytes;
    if (pending.request.compression==TextureCompressionPreference::PreferBc5ForNormals &&
        pending.request.semantic==TextureSemantic::Normal &&
        pending.bc5EncodedBytes!=0U &&
        device_.texture_format_capabilities(rhi::TextureFormat::BC5RGUnorm).sampled) {
        choice.useBc5=true;
        choice.format=rhi::TextureFormat::BC5RGUnorm;
        choice.bytes=pending.bc5EncodedBytes;
        return choice;
    }
    if (pending.encodedBytes==0U ||
        pending.request.compression!=TextureCompressionPreference::PreferBc7) return choice;
    const auto bc7=pending.request.semantic==TextureSemantic::BaseColor ||
                   pending.request.semantic==TextureSemantic::Emissive
        ? rhi::TextureFormat::BC7RGBASrgb : rhi::TextureFormat::BC7RGBAUnorm;
    if (!device_.texture_format_capabilities(bc7).sampled) return choice;
    choice.useBc7=true;
    choice.format=bc7;
    choice.bytes=pending.encodedBytes;
    return choice;
}

bool TextureResidencyManager::evict_until_fits(std::size_t incomingBytes,
                                               std::uint64_t replacingAssetId,
                                               std::string* error) {
    const auto replacement = resident_.find(replacingAssetId);
    const std::size_t replacedBytes = replacement == resident_.end() ? 0U : replacement->second.residentBytes;
    const auto projected = [&] { return stats_.residentBytes - replacedBytes + incomingBytes; };
    while (projected() > stats_.budgetBytes && !resident_.empty()) {
        auto victim = resident_.end();
        for (auto candidate = resident_.begin(); candidate != resident_.end(); ++candidate) {
            if (candidate->first == replacingAssetId) continue;
            if (victim == resident_.end() || candidate->second.lastUseSerial < victim->second.lastUseSerial)
                victim = candidate;
        }
        if (victim == resident_.end()) break;
        if (!device_.destroy_texture_view(victim->second.view, error) ||
            !device_.destroy_texture(victim->second.texture, error)) return false;
        stats_.residentBytes -= victim->second.residentBytes;
        resident_.erase(victim);
        ++stats_.evictions;
    }
    if (projected() > stats_.budgetBytes) {
        set_error(error, "texture exceeds the entire residency budget"); return false;
    }
    return true;
}

std::size_t TextureResidencyManager::pump(std::size_t maximumUploadBytes, std::string* error) {
    std::size_t uploaded{};
    for (;;) {
        Pending pending;
        // Admission uses the size of the format that will actually be uploaded (compressed BC7
        // bytes when selected, RGBA8 otherwise) so the per-pump budget is consistent with the
        // `uploaded` accounting below. The first upload is always admitted so an oversized
        // texture cannot starve the queue.
        UploadChoice choice;
        {
            std::scoped_lock lock(mutex_);
            if (pending_.empty()) break;
            choice = choose_upload(pending_.front());
            if (uploaded != 0U && uploaded + choice.bytes > maximumUploadBytes) break;
            pending = std::move(pending_.front());
            pending_.pop_front();
            stats_.pendingBytes -= pending.bytes;
            stats_.pendingCount = pending_.size();
        }
        const bool useBc7 = choice.useBc7;
        const bool useBc5 = choice.useBc5;
        const std::size_t uploadBytes = choice.bytes;
        // enqueue() can inspect resident_ on an asset worker. Protect the
        // publication transaction from that concurrent read; callbacks perform
        // the expensive encoding before taking this mutex. Follow-up: split
        // RHI publication into reserve/commit to reduce lock hold time.
        std::scoped_lock publicationLock(mutex_);
        const bool replacing = resident_.contains(pending.request.assetId);
        if (!evict_until_fits(uploadBytes, pending.request.assetId, error)) {
            ++stats_.uploadsFailed;
            if (replacing) ++stats_.failedReplacementsPreserved;
            continue;
        }
        if (!useBc7 && !useBc5 && pending.request.compression != TextureCompressionPreference::Uncompressed)
            ++stats_.compressionFallbacks;
        rhi::TextureDesc desc;
        desc.format = choice.format;
        desc.width = pending.mipChain.levels.front().width;
        desc.height = pending.mipChain.levels.front().height;
        desc.mipLevels = static_cast<std::uint32_t>(pending.mipChain.levels.size());
        desc.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination |
                     rhi::TextureUsage::CopySource;
        desc.initialState = rhi::ResourceState::CopyDestination;
        desc.debugName = pending.request.image.name;
        std::string localError;
        const rhi::TextureHandle texture = device_.create_texture(desc, &localError);
        bool ok = static_cast<bool>(texture);
        if (ok) {
            for (std::uint32_t mip = 0U; mip < desc.mipLevels; ++mip) {
                const auto& level = pending.mipChain.levels[mip];
                const auto rowBytes = rhi::texture_row_bytes(desc.format, level.width);
                if (useBc7 || useBc5) {
                    const auto& blocks=useBc5 ? pending.bc5Blocks[mip] : pending.bc7Blocks[mip];
                    ok=device_.write_texture(texture,mip,0U,blocks,rowBytes,&localError);
                } else {
                    ok = device_.write_texture(texture, mip, 0U,
                        std::as_bytes(std::span<const std::uint8_t>(level.rgba8)),
                        rowBytes, &localError);
                }
                if (!ok) break;
            }
        }
        rhi::TextureViewHandle view;
        if (ok) {
            const auto commands = device_.begin_commands(rhi::QueueKind::Graphics,
                                                          "texture residency transition", &localError);
            ok = static_cast<bool>(commands) &&
                 device_.transition_texture(commands, texture, rhi::ResourceState::CopyDestination,
                                            rhi::ResourceState::ShaderRead, &localError) &&
                 static_cast<bool>(device_.submit(commands, &localError));
        }
        if (ok) {
            view = device_.create_texture_view({texture, 0U, desc.mipLevels, 0U, 1U,
                                                pending.request.image.name + " view"}, &localError);
            ok = static_cast<bool>(view);
        }
        if (!ok) {
            if (view) (void)device_.destroy_texture_view(view, nullptr);
            if (texture) (void)device_.destroy_texture(texture, nullptr);
            ++stats_.uploadsFailed;
            if (replacing) ++stats_.failedReplacementsPreserved;
            if (error) *error = localError;
            continue;
        }
        ResidentTexture record;
        record.texture = texture; record.view = view; record.width = desc.width;
        record.height = desc.height; record.mipLevels = desc.mipLevels;
        record.residentBytes = uploadBytes; record.sourceHash = pending.sourceHash;
        record.semantic = pending.request.semantic;
        record.compression = pending.request.compression;
        record.format = desc.format;
        record.generatedMips = pending.request.generateMips;
        record.lastUseSerial = serial_++;
        if (auto existing = resident_.find(pending.request.assetId); existing != resident_.end()) {
            const ResidentTexture old = existing->second;
            record.generation = old.generation + 1U;
            existing->second = record;
            stats_.residentBytes = stats_.residentBytes - old.residentBytes + uploadBytes;
            ++stats_.residentTexturesReplaced;
            std::string cleanupError;
            const bool viewDestroyed = device_.destroy_texture_view(old.view, &cleanupError);
            const bool textureDestroyed = device_.destroy_texture(old.texture, &cleanupError);
            if ((!viewDestroyed || !textureDestroyed) && error) *error = cleanupError;
        } else {
            resident_.emplace(pending.request.assetId, record);
            stats_.residentBytes += uploadBytes;
        }
        stats_.residentCount = resident_.size();
        ++stats_.uploadsCompleted;
        uploaded += uploadBytes;
        if (uploaded >= maximumUploadBytes) break;
    }
    return uploaded;
}

const ResidentTexture* TextureResidencyManager::find(std::uint64_t assetId) const noexcept {
    const auto it = resident_.find(assetId);
    return it == resident_.end() ? nullptr : &it->second;
}

std::optional<TextureResidencyReference> TextureResidencyManager::reference(
    std::uint64_t assetId) const noexcept {
    std::scoped_lock lock(mutex_);
    const auto it = resident_.find(assetId);
    if (it == resident_.end()) return std::nullopt;
    return TextureResidencyReference{assetId, it->second.generation, it->second.sourceHash};
}

bool TextureResidencyManager::reference_valid(
    const TextureResidencyReference& referenceValue) const noexcept {
    std::scoped_lock lock(mutex_);
    const auto it = resident_.find(referenceValue.assetId);
    return it != resident_.end() &&
           it->second.generation == referenceValue.generation &&
           it->second.sourceHash == referenceValue.sourceHash;
}

bool TextureResidencyManager::touch(std::uint64_t assetId) noexcept {
    std::scoped_lock lock(mutex_);
    const auto it = resident_.find(assetId);
    if (it == resident_.end()) return false;
    it->second.lastUseSerial = serial_++;
    return true;
}

bool TextureResidencyManager::remove(std::uint64_t assetId, std::string* error) {
    std::scoped_lock lock(mutex_);
    const auto it = resident_.find(assetId); if (it == resident_.end()) return false;
    if (!device_.destroy_texture_view(it->second.view, error) ||
        !device_.destroy_texture(it->second.texture, error)) return false;
    stats_.residentBytes -= it->second.residentBytes;
    resident_.erase(it); stats_.residentCount = resident_.size();
    return true;
}

void TextureResidencyManager::clear() noexcept {
    std::scoped_lock lock(mutex_);
    for (auto& [id, texture] : resident_) {
        (void)id;
        (void)device_.destroy_texture_view(texture.view, nullptr);
        (void)device_.destroy_texture(texture.texture, nullptr);
    }
    resident_.clear();
    pending_.clear();
    stats_.residentBytes = 0U; stats_.pendingBytes = 0U;
    stats_.residentCount = 0U; stats_.pendingCount = 0U;
}

void TextureResidencyManager::set_budget(std::size_t bytes) noexcept {
    std::scoped_lock lock(mutex_);
    stats_.budgetBytes = std::max<std::size_t>(bytes, 4U);
}

TextureResidencyStats TextureResidencyManager::stats() const noexcept {
    std::scoped_lock lock(mutex_);
    TextureResidencyStats copy = stats_;
    copy.residentCount = resident_.size();
    copy.pendingCount = pending_.size();
    return copy;
}

} // namespace dve::render
