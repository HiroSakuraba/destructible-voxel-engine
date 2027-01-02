#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "dve/gpu_material_buffer.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rhi/device.hpp"

namespace dve::render {

struct GpuPolygonVertex {
    float positionX{}, positionY{}, positionZ{};
    float normalX{}, normalY{}, normalZ{};
    float tangentX{1.0F}, tangentY{}, tangentZ{}, tangentW{1.0F};
    float texcoordX{}, texcoordY{};
    float colorR{1.0F}, colorG{1.0F}, colorB{1.0F}, colorA{1.0F};
    float texcoord1X{}, texcoord1Y{};
};
static_assert(sizeof(GpuPolygonVertex) == 18U * sizeof(float));

struct GpuPolygonDrawRecord {
    std::uint32_t firstIndex{};
    std::uint32_t indexCount{};
    std::uint32_t materialIndex{};
    std::uint32_t flags{};
};
static_assert(sizeof(GpuPolygonDrawRecord) == 16U);

struct MeshRhiMirrorStats {
    std::size_t vertexCapacityBytes{};
    std::size_t indexCapacityBytes{};
    std::size_t drawCapacityBytes{};
    std::size_t materialCapacityBytes{};
    std::size_t uploadedBytes{};
    std::uint64_t publications{};
    std::uint64_t reallocations{};
};

class MeshRhiMirror {
public:
    explicit MeshRhiMirror(rhi::IDevice& device) : device_(device) {}
    ~MeshRhiMirror();
    MeshRhiMirror(const MeshRhiMirror&) = delete;
    MeshRhiMirror& operator=(const MeshRhiMirror&) = delete;

    // A matching previous static publication allows unchanged buffer spans to stay resident.
    bool upload(const CookedPolygonAsset& asset, std::string* error = nullptr,
                const CookedPolygonAsset* previous = nullptr);
    // For a previously published mesh with identical topology and bindings.
    [[nodiscard]] bool update_vertices(std::span<const PolygonVertex> vertices, std::string* error = nullptr);
    // The same mesh in another pose: only the corners are sent. A mesh whose content hash is not that of the
    // last upload(), or that has none, goes the long way.
    bool upload_vertices(const CookedPolygonAsset& asset, std::string* error = nullptr);
    [[nodiscard]] bool readback_matches(const CookedPolygonAsset& asset,
                                        std::string* error = nullptr);
    // Extra index order for clustered indirect passes. The original stays
    // resident for shadow fallbacks, instancing and direct rendering.
    bool upload_clusters(std::span<const std::uint32_t> indices, std::string* error);
    [[nodiscard]] rhi::BufferHandle cluster_buffer() const noexcept { return clusters_; }
    void reset() noexcept;

    [[nodiscard]] rhi::BufferHandle vertex_buffer() const noexcept { return vertexBuffer_; }
    [[nodiscard]] rhi::BufferHandle index_buffer() const noexcept { return indexBuffer_; }
    [[nodiscard]] rhi::BufferHandle draw_buffer() const noexcept { return drawBuffer_; }
    [[nodiscard]] rhi::BufferHandle material_buffer() const noexcept { return materialBuffer_; }
    // Of the corners as they were sent.
    [[nodiscard]] const PolygonBounds& bounds() const noexcept { return bounds_; }
    [[nodiscard]] const MeshRhiMirrorStats& stats() const noexcept { return stats_; }

private:
    bool ensure_buffer(rhi::BufferHandle& handle, std::size_t& capacity,
                       std::size_t requiredBytes, rhi::BufferUsage usage,
                       std::string_view debugName, std::string* error);

    rhi::IDevice& device_;
    rhi::BufferHandle vertexBuffer_{};
    rhi::BufferHandle indexBuffer_{}, clusters_{};
    std::size_t clusterCapacity_{};
    rhi::BufferHandle drawBuffer_{};
    rhi::BufferHandle materialBuffer_{};
    std::size_t vertexBytes_{};
    std::size_t indexBytes_{};
    std::size_t drawBytes_{};
    std::size_t materialBytes_{};
    std::uint64_t contentHash_{}; // of the last upload()
    PolygonBounds bounds_{};
    MeshRhiMirrorStats stats_{};
};

} // namespace dve::render
