#if defined(_WIN32) && defined(_MSC_VER)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../../third_party/directxmesh_may2026/DirectXMesh.h"
#endif
#include "polygon_clusters.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace dve::player {

ClusterBudget cluster_budget(const CookedPolygonAsset& asset) {
    const char* size = std::getenv("DVE_MESHLET_SIZE");
    if (!size || !std::strcmp(size,"64x64")) return {};
    if (!std::strcmp(size,"64x124")) return {64,124};
    if (!std::strcmp(size,"128x128")) return {128,128};
    if (!std::strcmp(size,"auto") && asset.indices.size() > 384U)
        return asset.vertices.size() <= asset.indices.size()/2U ? ClusterBudget{64,124} : ClusterBudget{128,128};
    return {};
}

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
float scalar(Float3 a, Float3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
Float3 difference(Float3 a, Float3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Float3 unit_axis(Float3 v) {
    const float d = std::sqrt(scalar(v,v));
    return d > 1e-12F ? Float3{v.x/d,v.y/d,v.z/d} : Float3{};
}

// Verify the decoded cone against every geometric normal. Expand the sphere
// for floating point error. Invalid or wide cones are never rejected.
void bounds(render::LiveMeshlet& part, const DirectX::CullData& data, const CookedPolygonAsset& mesh,
            const std::vector<std::uint32_t>& order, bool cones) {
    const auto& sphere = data.BoundingSphere;
    const Float3 center{sphere.Center.x,sphere.Center.y,sphere.Center.z};
    const auto& q = data.NormalCone;
    const Float3 axis = unit_axis({float(q.x)-128,float(q.y)-128,float(q.z)-128});
    float cosine = 1, radius = sphere.Radius;
    const auto point = [&](unsigned i) { return mesh.vertices[order[i]].position; };
    part.low = part.high = point(part.firstIndex);
    for (unsigned i = part.firstIndex; i < part.firstIndex+part.indexCount; ++i) {
        const auto v = point(i), d = difference(v,center);
        part.low = {std::min(part.low.x,v.x),std::min(part.low.y,v.y),std::min(part.low.z,v.z)};
        part.high = {std::max(part.high.x,v.x),std::max(part.high.y,v.y),std::max(part.high.z,v.z)};
        radius = std::max(radius,std::sqrt(scalar(d,d)));
        if (cones && (i-part.firstIndex)%3U == 0) {
            const auto a = difference(point(i+1),v), b = difference(point(i+2),v);
            const auto n = unit_axis({a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x});
            cosine = std::min(cosine,scalar(axis,n));
        }
    }
    if (!std::isfinite(radius) || !std::isfinite(scalar(center,center))) return;
    part.sphere = {center.x,center.y,center.z,radius*1.00001F+0.00001F};
    if (cones && q.w < 255 && cosine > 0.1F) {
        const float s = std::max(float(q.w)/255, std::sqrt(std::max(0.0F,1-cosine*cosine)))+0.001F;
        if (s < 1) part.cone = {axis.x,axis.y,axis.z,s};
    }
}
} // namespace
#endif

bool directx_clusters(const CookedPolygonAsset& asset, ClusterBudget budget, bool cones,
                      std::vector<std::vector<render::LiveMeshlet>>& parts, std::vector<std::uint32_t>& order) {
#if defined(_WIN32) && defined(_MSC_VER)
    if (asset.deformation || asset.indices.size() <= 192U || asset.vertices.empty()) return false;
    std::vector<DirectX::XMFLOAT3> positions;
    positions.reserve(asset.vertices.size());
    for (const auto& v : asset.vertices) positions.emplace_back(v.position.x,v.position.y,v.position.z);
    std::vector<std::vector<render::LiveMeshlet>> result(asset.submeshes.size());
    auto reordered = asset.indices;
    bool any = false;
    for (std::size_t s=0; s<asset.submeshes.size(); ++s) {
        const auto& sub = asset.submeshes[s];
        if (sub.indexCount <= 192U) continue;
        const auto& mat = asset.materials[sub.materialIndex];
        if (mat.blendMode != MaterialBlendMode::Opaque || mat.transmission > 0) continue;
        std::vector<DirectX::Meshlet> groups;
        std::vector<std::uint8_t> bytes;
        std::vector<DirectX::MeshletTriangle> local;
        const auto* indices = asset.indices.data()+sub.firstIndex;
        if (FAILED(DirectX::ComputeMeshlets(indices,sub.indexCount/3U,positions.data(),positions.size(),nullptr,
                                            groups,bytes,local,budget.vertices,budget.triangles)) ||
            groups.size() < 2 || local.size()*3 != sub.indexCount || bytes.size()%4 != 0) continue;
        std::vector<std::uint32_t> verts(bytes.size()/4);
        std::memcpy(verts.data(),bytes.data(),bytes.size());
        std::vector<DirectX::CullData> cull(groups.size());
        if (FAILED(DirectX::ComputeCullData(positions.data(),positions.size(),groups.data(),groups.size(),
                   verts.data(),verts.size(),local.data(),local.size(),cull.data()))) continue;
        const bool oneSided = cones && sub.materialIndex < asset.materialBindings.size() &&
                              !asset.materialBindings[sub.materialIndex].doubleSided;
        auto at = sub.firstIndex;
        for (std::size_t i=0; i<groups.size(); ++i) {
            const auto& m = groups[i];
            if (!m.PrimCount || m.PrimCount > budget.triangles || m.VertCount > budget.vertices ||
                std::size_t(m.PrimOffset)+m.PrimCount > local.size() ||
                std::size_t(m.VertOffset)+m.VertCount > verts.size() ||
                at+3*m.PrimCount > sub.firstIndex+sub.indexCount) return false;
            render::LiveMeshlet part{{},{},at,3U*m.PrimCount};
            for (unsigned j=0; j<m.PrimCount; ++j) {
                const auto tri = local[m.PrimOffset+j];
                for (const unsigned k : {unsigned(tri.i0),unsigned(tri.i1),unsigned(tri.i2)}) {
                    if (k >= m.VertCount || verts[m.VertOffset+k] >= positions.size()) return false;
                    reordered[at++] = verts[m.VertOffset+k];
                }
            }
            bounds(part,cull[i],asset,reordered,oneSided);
            result[s].push_back(part);
        }
        if (at != sub.firstIndex+sub.indexCount) return false;
        any = true;
    }
    if (any) { order.swap(reordered); parts.swap(result); }
    return any;
#else
    (void)asset; (void)budget; (void)cones; (void)parts; (void)order;
    return false;
#endif
}
} // namespace dve::player
