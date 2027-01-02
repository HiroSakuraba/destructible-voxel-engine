#include "dve/render/mesh_rhi_mirror.hpp"

#include <cstddef>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace dve::render {
namespace {
std::size_t grown_capacity(std::size_t current, std::size_t required) noexcept {
    std::size_t result = std::max<std::size_t>(current, 256U);
    while (result < required) result += result / 2U;
    return result;
}
void set_error(std::string* error, std::string_view text) {
    if (error != nullptr) error->assign(text.begin(), text.end());
}
std::vector<GpuPolygonVertex> pack_vertices(std::span<const PolygonVertex> vertices) {
    std::vector<GpuPolygonVertex> result;
    result.reserve(vertices.size());
    for (const PolygonVertex& v : vertices) {
        result.push_back({v.position.x,v.position.y,v.position.z,
                          v.normal.x,v.normal.y,v.normal.z,
                          v.tangent.x,v.tangent.y,v.tangent.z,v.tangent.w,
                          v.texcoord.x,v.texcoord.y,
                          v.color.x,v.color.y,v.color.z,v.color.w,v.texcoord1.x,v.texcoord1.y});
    }
    return result;
}
PolygonBounds corner_bounds(const CookedPolygonAsset& asset) noexcept {
    PolygonBounds b{asset.vertices.front().position, asset.vertices.front().position};
    for (const PolygonVertex& v : asset.vertices) {
        b.minimum = {std::min(b.minimum.x, v.position.x), std::min(b.minimum.y, v.position.y), std::min(b.minimum.z, v.position.z)};
        b.maximum = {std::max(b.maximum.x, v.position.x), std::max(b.maximum.y, v.position.y), std::max(b.maximum.z, v.position.z)};
    }
    return b;
}
std::vector<GpuPolygonDrawRecord> pack_draws(const CookedPolygonAsset& asset) {
    std::vector<GpuPolygonDrawRecord> result;
    result.reserve(asset.submeshes.size());
    for (const PolygonSubmesh& s : asset.submeshes) {
        const PolygonMaterialBinding& binding = asset.materialBindings[s.materialIndex];
        std::uint32_t flags = binding.doubleSided ? 1U : 0U;
        if (binding.baseColor.texture) flags |= 2U;
        result.push_back({s.firstIndex,s.indexCount,s.materialIndex,flags});
    }
    return result;
}
}

MeshRhiMirror::~MeshRhiMirror() { reset(); }

bool MeshRhiMirror::ensure_buffer(rhi::BufferHandle& handle, std::size_t& capacity,
                                  std::size_t requiredBytes, rhi::BufferUsage usage,
                                  std::string_view debugName, std::string* error) {
    const std::size_t required = std::max<std::size_t>(requiredBytes, 4U);
    if (handle && capacity >= required) return true;
    if (handle && !device_.destroy_buffer(handle,error)) return false;
    capacity = grown_capacity(0U, required);
    rhi::BufferDesc desc;
    desc.bytes = capacity;
    desc.usage = usage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    desc.memory = rhi::MemoryDomain::DeviceLocal;
    desc.debugName.assign(debugName.begin(),debugName.end());
    handle = device_.create_buffer(desc,error);
    if (!handle) { capacity=0U; return false; }
    ++stats_.reallocations;
    return true;
}

bool MeshRhiMirror::upload_vertices(const CookedPolygonAsset& asset, std::string* error) {
    if (!vertexBuffer_ || asset.contentHash == 0U || contentHash_ != asset.contentHash || vertexBytes_ != asset.vertices.size() * sizeof(GpuPolygonVertex) || vertexBytes_ == 0U ||
        indexBytes_ != asset.indices.size() * sizeof(std::uint32_t)) return upload(asset,error);
    float whole = 0.0F; // stays 0 unless a number is infinite or none
    for (const PolygonVertex& v : asset.vertices) whole += (v.position.x + v.position.y + v.position.z + v.normal.x + v.normal.y + v.normal.z) * 0.0F;
    if (!(whole == 0.0F)) { set_error(error,"polygon vertex contains a non-finite value"); return false; }
    if (!update_vertices(asset.vertices,error)) return false;
    bounds_ = corner_bounds(asset);
    return true;
}

bool MeshRhiMirror::upload(const CookedPolygonAsset& asset, std::string* error,
                           const CookedPolygonAsset* previous) {
    const auto valid = validate_polygon_asset(asset);
    if (!valid) { set_error(error,valid.message); return false; }
    const auto vertices = pack_vertices(asset.vertices);
    const auto draws = pack_draws(asset);
    const auto materials = build_gpu_material_table(asset.materials,error);
    if (!materials) return false;
    const auto vertexBytes=std::as_bytes(std::span(vertices));
    const auto indexBytes=std::as_bytes(std::span(asset.indices));
    const auto drawBytes=std::as_bytes(std::span(draws));
    const auto materialBytes=std::as_bytes(std::span(materials->data(),materials->size()));
    const bool patch=previous && contentHash_ && previous->contentHash==contentHash_ &&
        previous->vertices.size()*sizeof(GpuPolygonVertex)==vertexBytes_ &&
        previous->indices.size()*sizeof(std::uint32_t)==indexBytes_;
    const auto oldCapacity=stats_;
    // A failed publication must force a complete retry.
    contentHash_=0;
    if(!ensure_buffer(vertexBuffer_,stats_.vertexCapacityBytes,vertexBytes.size(),rhi::BufferUsage::Vertex|rhi::BufferUsage::Storage,"DVE polygon vertices",error)||
       !ensure_buffer(indexBuffer_,stats_.indexCapacityBytes,indexBytes.size(),rhi::BufferUsage::Index|rhi::BufferUsage::Storage,"DVE polygon indices",error)||
       !ensure_buffer(drawBuffer_,stats_.drawCapacityBytes,drawBytes.size(),rhi::BufferUsage::Storage|rhi::BufferUsage::Indirect,"DVE polygon draws",error)||
       !ensure_buffer(materialBuffer_,stats_.materialCapacityBytes,materialBytes.size(),rhi::BufferUsage::Storage,"DVE polygon materials",error))return false;
    std::size_t sent=0;
    auto write=[&](rhi::BufferHandle handle,std::span<const std::byte> data,
                   std::span<const std::byte> old={}) {
        // One contiguous transfer per stream, aligned for Vulkan buffer copies.
        std::size_t begin=0,end=data.size();
        while (begin+4<=std::min(end,old.size()) &&
               std::memcmp(data.data()+begin,old.data()+begin,4)==0) begin+=4;
        if (end==old.size()) {
            while (end>=begin+4 && std::memcmp(data.data()+end-4,old.data()+end-4,4)==0) end-=4;
        }
        sent+=end-begin;
        return begin==end || device_.write_buffer(handle,begin,data.subspan(begin,end-begin),error);
    };
    const auto oldVertices=patch && vertexBytes.size()<=oldCapacity.vertexCapacityBytes
        ? pack_vertices(previous->vertices) : decltype(pack_vertices(asset.vertices)){};
    const auto oldIndices=patch && indexBytes.size()<=oldCapacity.indexCapacityBytes
        ? std::as_bytes(std::span(previous->indices)) : std::span<const std::byte>{};
    if (!write(vertexBuffer_,vertexBytes,std::as_bytes(std::span(oldVertices))) ||
        !write(indexBuffer_,indexBytes,oldIndices) || !write(drawBuffer_,drawBytes) ||
        !write(materialBuffer_,materialBytes)) return false;
    contentHash_=asset.contentHash;bounds_=corner_bounds(asset);vertexBytes_=vertexBytes.size();indexBytes_=indexBytes.size();drawBytes_=drawBytes.size();materialBytes_=materialBytes.size();stats_.uploadedBytes+=sent;++stats_.publications;return true;
}

bool MeshRhiMirror::update_vertices(std::span<const PolygonVertex> vertices, std::string* error) {
    if (!vertexBuffer_ || vertices.size() != vertexBytes_ / sizeof(GpuPolygonVertex)) {
        set_error(error, "polygon vertex stream requires a matching published mesh");
        return false;
    }
    // The card's vertex is the mesh's vertex, so a new pose goes straight across without a copy in between
    static_assert(sizeof(PolygonVertex) == sizeof(GpuPolygonVertex) && offsetof(PolygonVertex, normal) == offsetof(GpuPolygonVertex, normalX) &&
                  offsetof(PolygonVertex, tangent) == offsetof(GpuPolygonVertex, tangentX) && offsetof(PolygonVertex, texcoord) == offsetof(GpuPolygonVertex, texcoordX) &&
                  offsetof(PolygonVertex, color) == offsetof(GpuPolygonVertex, colorR) && offsetof(PolygonVertex, texcoord1) == offsetof(GpuPolygonVertex, texcoord1X));
    const auto bytes = std::as_bytes(vertices);
    if (!bytes.empty() && !device_.write_buffer(vertexBuffer_,0,bytes,error)) return false;
    stats_.uploadedBytes += bytes.size();
    ++stats_.publications;
    return true;
}

bool MeshRhiMirror::readback_matches(const CookedPolygonAsset& asset, std::string* error) {
    const auto vertices=pack_vertices(asset.vertices);const auto draws=pack_draws(asset);const auto materials=build_gpu_material_table(asset.materials,error);if(!materials)return false;
    const std::array<std::pair<rhi::BufferHandle,std::span<const std::byte>>,4> expected{{
        {vertexBuffer_,std::as_bytes(std::span(vertices))},
        {indexBuffer_,std::as_bytes(std::span(asset.indices))},
        {drawBuffer_,std::as_bytes(std::span(draws))},
        {materialBuffer_,std::as_bytes(std::span(materials->data(),materials->size()))}}};
    const std::array<std::size_t,4> sizes{vertexBytes_,indexBytes_,drawBytes_,materialBytes_};
    for(std::size_t i=0;i<expected.size();++i){if(expected[i].second.size()!=sizes[i]){set_error(error,"polygon RHI mirror byte count differs");return false;}std::vector<std::byte> actual(sizes[i]);if(!actual.empty()&&!device_.read_buffer(expected[i].first,0,actual,error))return false;if(!std::equal(actual.begin(),actual.end(),expected[i].second.begin(),expected[i].second.end())){set_error(error,"polygon RHI readback differs from CPU publication");return false;}}
    return true;
}

bool MeshRhiMirror::upload_clusters(std::span<const std::uint32_t> indices, std::string* error) {
    if (indices.empty() || indices.size_bytes() != indexBytes_) {
        set_error(error, "cluster index count differs from published mesh");
        return false;
    }
    if (!ensure_buffer(clusters_, clusterCapacity_, indexBytes_, rhi::BufferUsage::Index, "DVE grouped indices", error) ||
        !device_.write_buffer(clusters_, 0, std::as_bytes(indices), error)) return false;
    stats_.uploadedBytes += indexBytes_;
    return true;
}

void MeshRhiMirror::reset() noexcept {
    std::string ignored;
    if (vertexBuffer_) {
        device_.destroy_buffer(vertexBuffer_, &ignored);
    }
    if (clusters_) (void)device_.destroy_buffer(clusters_, &ignored);
    clusters_ = {};
    clusterCapacity_ = 0;
    if (indexBuffer_) {
        device_.destroy_buffer(indexBuffer_, &ignored);
    }
    if (drawBuffer_) {
        device_.destroy_buffer(drawBuffer_, &ignored);
    }
    if (materialBuffer_) {
        device_.destroy_buffer(materialBuffer_, &ignored);
    }
    vertexBuffer_ = {};
    indexBuffer_ = {};
    drawBuffer_ = {};
    materialBuffer_ = {};
    vertexBytes_ = 0;
    indexBytes_ = 0;
    drawBytes_ = 0;
    materialBytes_ = 0;
    stats_.vertexCapacityBytes = 0;
    stats_.indexCapacityBytes = 0;
    stats_.drawCapacityBytes = 0;
    stats_.materialCapacityBytes = 0;
}

} // namespace dve::render
