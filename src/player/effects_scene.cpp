#include "effects_scene.hpp"
#include "env_switch.hpp"
#include "polygon_clusters.hpp"
#include "virtual_transport.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <numbers>

#include "dve/material_decal.hpp"
#include "dve/render/caustic_map.hpp"
#include "dve/render/optical_scene.hpp"
#include "dve/render/scene_lighting.hpp"
#include "dve/surface_marks.hpp"
#include "dve/transform.hpp"
#include "dve/voxel_displacement.hpp"
#include "dve/voxel_object.hpp"

namespace dve::player {
namespace {
constexpr std::uint32_t kNone = 0xFFFFFFFFU;
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
EffectsRow row(float x, float y, float z, float w) noexcept { return {bits(x), bits(y), bits(z), bits(w)}; }
EffectsRow row(Float3 v, float w) noexcept { return row(v.x, v.y, v.z, w); }
EffectsRow row(Float3 v, std::uint32_t w) noexcept { return {bits(v.x), bits(v.y), bits(v.z), w}; }
float axis(Float3 v, int a) noexcept { return a == 0 ? v.x : a == 1 ? v.y : v.z; }
Float3 least(Float3 a, Float3 b) noexcept { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
Float3 most(Float3 a, Float3 b) noexcept { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
Float3 crossed(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float peak(Float3 v) noexcept { return std::max({v.x, v.y, v.z}); }
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6U) + (h >> 2U);
    return h * 0xff51afd7ed558ccdULL ^ (h >> 31U);
}
struct Box {
    Float3 low{1e30F, 1e30F, 1e30F}, high{-1e30F, -1e30F, -1e30F};
    void add(Float3 p) noexcept { low = least(low, p); high = most(high, p); }
    void add(const Box& b) noexcept { low = least(low, b.low); high = most(high, b.high); }
    [[nodiscard]] float area() const noexcept {
        const float x = std::max(high.x - low.x, 0.0F), y = std::max(high.y - low.y, 0.0F), z = std::max(high.z - low.z, 0.0F);
        return x * y + y * z + z * x;
    }
    [[nodiscard]] Float3 middle() const noexcept { return {0.5F * (low.x + high.x), 0.5F * (low.y + high.y), 0.5F * (low.z + high.z)}; }
};

// A sparse 4^3 surface grid at selected branches of the exact voxel BVH.
// Each level refines in the local coordinates of its own bound. Mark every
// cell touched by each face, including the far end of long greedy quads.
std::uint64_t surface_grid(const Box& box, std::span<const Box> faces, std::span<const std::uint32_t> ids) {
    std::array<float, 3> scale{};
    for (int d = 0; d < 3; ++d) {
        const float extent = axis(box.high, d) - axis(box.low, d);
        if (!(extent > 1.0e-6F) || !std::isfinite(extent)) return 0;
        scale[d] = 4.0F / extent;
    }
    const auto cell = [&](Float3 p, int d) {
        return static_cast<unsigned>(std::clamp((axis(p, d) - axis(box.low, d)) * scale[d], 0.0F, 3.0F));
    };
    std::uint64_t mask = 0;
    for (const auto id : ids) {
        const Box& face = faces[id];
        const unsigned x0 = cell(face.low, 0), x1 = cell(face.high, 0);
        const unsigned y0 = cell(face.low, 1), y1 = cell(face.high, 1);
        const unsigned z0 = cell(face.low, 2), z1 = cell(face.high, 2);
        const std::uint64_t line = (0xFU << x0) & (0xFU >> (3U - x1));
        for (unsigned z = z0; z <= z1; ++z)
            for (unsigned y = y0; y <= y1; ++y) mask |= line << (16U * z + 4U * y);
        if (std::popcount(mask) > 24) return 0;  // dense: ordinary traversal
    }
    return mask;
}

// Two rows a node: low corner + a, high corner + b. A branch has b = 0x80000000 | right child and a = left child; a
// leaf has a = first item and b = how many. Never deeper than the shader's stack.
struct TreeBuilder {
    std::span<const Box> boxes;
    std::vector<std::uint32_t> order;
    std::vector<EffectsRow>& nodes;
    std::uint32_t leaf;
    bool hybrid{};
    bool meshlets{};
    std::vector<EffectsRow> grids{};
    std::uint32_t build(std::uint32_t first, std::uint32_t count, std::uint32_t depth) {
        const auto index = static_cast<std::uint32_t>(nodes.size() / 2U);
        nodes.resize(nodes.size() + 2U);
        Box box, middles;
        for (std::uint32_t i = first; i < first + count; ++i) { box.add(boxes[order[i]]); middles.add(boxes[order[i]].middle()); }
        std::uint32_t a = first, b = count;
        const Float3 e{middles.high.x - middles.low.x, middles.high.y - middles.low.y, middles.high.z - middles.low.z};
        const int d = e.x > e.y ? (e.x > e.z ? 0 : 2) : (e.y > e.z ? 1 : 2);
        if (count > leaf) {
            std::uint32_t half = 0U;
            const auto at = [&](std::uint32_t v) { return order.begin() + static_cast<std::ptrdiff_t>(v); };
            if (depth < 18U && count > 8U && axis(e, d) > 0.0F) {
                // Polygon clusters and voxel islands may be separated across a short axis.
                // Try the longest first to keep the original tie break.
                constexpr std::size_t kSlices = 16U;
                int chosen = d;
                float best = std::numeric_limits<float>::max();
                std::size_t cut = 0U;
                for (int pass = 0; pass < ((hybrid || meshlets) ? 3 : 1); ++pass) {
                    const int dim = (d + pass) % 3;
                    if (!(axis(e, dim) > 0.0F)) continue;
                    std::array<Box, kSlices> slice; std::array<std::uint32_t, kSlices> held{};
                    const float from = axis(middles.low, dim), scale = static_cast<float>(kSlices) / axis(e, dim);
                    const auto which = [&](std::uint32_t id) { return std::min(kSlices - 1U, static_cast<std::size_t>(std::max(0.0F, (axis(boxes[id].middle(), dim) - from) * scale))); };
                    for (std::uint32_t i = first; i < first + count; ++i) { const std::size_t s = which(order[i]); slice[s].add(boxes[order[i]]); ++held[s]; }
                    std::array<float, kSlices> right{};
                    Box sum; std::uint32_t n = 0U;
                    for (std::size_t s = kSlices - 1U; s > 0U; --s) { sum.add(slice[s]); n += held[s]; right[s] = n > 0U ? sum.area() * static_cast<float>(n) : 0.0F; }
                    sum = {}; n = 0U;
                    for (std::size_t s = 1U; s < kSlices; ++s) {
                        sum.add(slice[s - 1U]); n += held[s - 1U];
                        if (n == 0U || n == count) continue;
                        const float cost = sum.area() * static_cast<float>(n) + right[s];
                        if (cost < best) { best = cost; cut = s; chosen = dim; }
                    }
                }
                if (cut > 0U) {
                    const float from = axis(middles.low, chosen), scale = static_cast<float>(kSlices) / axis(e, chosen);
                    half = static_cast<std::uint32_t>(std::partition(at(first), at(first + count), [&](std::uint32_t id) {
                        return (axis(boxes[id].middle(), chosen) - from) * scale < static_cast<float>(cut);
                    }) - at(first));
                }
            }
            if (half == 0U || half == count) {
                half = count / 2U;
                std::nth_element(at(first), at(first + half), at(first + count), [&](std::uint32_t l, std::uint32_t r) {
                    const float x = axis(boxes[l].middle(), d), y = axis(boxes[r].middle(), d);
                    return x != y ? x < y : l < r;
                });
            }
            a = build(first, half, depth + 1U);
            b = build(first + half, count - half, depth + 1U) | 0x80000000U;
            // Both children already exist. Preorder numbering makes the left
            // child index+1, so a tagged left word can instead name a mask.
            if (hybrid && count >= 64U && depth < 12U) {
                const auto mask = surface_grid(box, boxes, std::span(order).subspan(first, count));
                if (mask != 0U) {
                    a = 0x80000000U | static_cast<std::uint32_t>(grids.size());
                    grids.push_back({static_cast<std::uint32_t>(mask & 65535U), static_cast<std::uint32_t>((mask >> 16) & 65535U),
                                     static_cast<std::uint32_t>((mask >> 32) & 65535U), static_cast<std::uint32_t>(mask >> 48)});
                }
            }
        }
        nodes[index * 2U] = row(box.low, a);
        nodes[index * 2U + 1U] = row(box.high, b);
        return index;
    }
};
std::vector<std::uint32_t> build_tree(std::span<const Box> boxes, std::vector<EffectsRow>& nodes, std::uint32_t leaf, bool hybrid = false, bool meshlets = false) {
    TreeBuilder b{boxes, {}, nodes, leaf, hybrid, meshlets};
    b.order.resize(boxes.size());
    std::iota(b.order.begin(), b.order.end(), 0U);
    if (!boxes.empty()) (void)b.build(0U, static_cast<std::uint32_t>(boxes.size()), 0U);
    // Masks follow nodes in the same upload, immediately before faces.
    // Tag offsets count backwards from the start of the face array.
    if (!b.grids.empty()) {
        for (std::size_t i = 0; i < nodes.size(); i += 2U) {
            auto& a = nodes[i][3];
            if ((a & 0x80000000U) != 0U)
                a = 0x80000000U | (static_cast<std::uint32_t>(b.grids.size()) - (a & 0x7FFFFFFFU));
        }
        nodes.insert(nodes.end(), b.grids.begin(), b.grids.end());
    }
    if (hybrid && env_nonempty("DVE_PATH_BENCH_DIR"))
        std::fprintf(stderr, "voxel faces=%zu surface grids=%zu\n", boxes.size(), b.grids.size());
    return std::move(b.order);
}

std::uint32_t packed_normal(Float3 n) noexcept {   // octahedral, two 16-bit halves
    const float sum = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    float x = sum > 0.0F ? n.x / sum : 0.0F, y = sum > 0.0F ? n.y / sum : 0.0F;
    if (n.z < 0.0F) { const float ox = x; x = (1.0F - std::abs(y)) * (ox >= 0.0F ? 1.0F : -1.0F); y = (1.0F - std::abs(ox)) * (y >= 0.0F ? 1.0F : -1.0F); }
    const auto part = [](float v) { return static_cast<std::uint32_t>(std::lround((std::clamp(v, -1.0F, 1.0F) * 0.5F + 0.5F) * 65535.0F)); };
    return part(x) | (part(y) << 16U);
}
std::uint32_t packed_color(Float4 c) noexcept {   // vertex colours above one are cut off
    const auto part = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0F, 1.0F) * 255.0F)); };
    return part(c.x) | (part(c.y) << 8U) | (part(c.z) << 16U) | (part(c.w) << 24U);
}
Float3 emitted(const VoxelMaterialDefinition& m) noexcept {
    return m.shadingModel == MaterialShadingModel::Emissive ? add({m.baseColor.x, m.baseColor.y, m.baseColor.z}, m.emissive) : m.emissive;
}
bool refracts(std::span<const VoxelMaterialDefinition> materials) noexcept {
    return std::any_of(materials.begin(), materials.end(), [](const VoxelMaterialDefinition& m) { return material_is_refractive(m); });
}
// Materials with no submesh of their own: a voxel material shut inside glass has no exterior faces,
// so the mesher gave it none. build() appends a surface record for each of these after the submesh
// records, in this order, and tree() points internal faces at them.
std::vector<std::uint32_t> enclosed_materials(const CookedPolygonAsset& asset) {
    std::vector<bool> hasSubmesh(asset.materials.size(), false);
    for (const PolygonSubmesh& sm : asset.submeshes)
        if (sm.materialIndex < hasSubmesh.size()) hasSubmesh[sm.materialIndex] = true;
    std::vector<std::uint32_t> out;
    for (std::size_t i = 0; i < asset.materials.size(); ++i)
        if (!hasSubmesh[i]) out.push_back(static_cast<std::uint32_t>(i));
    return out;
}
Float3 place(const std::array<float, 16>& m, Float3 p, float w) noexcept {
    return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12] * w, m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13] * w, m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14] * w};
}
} // namespace

bool material_needs_surface_record(const VoxelMaterialDefinition& m) noexcept {
    return material_has_sheen(m) || material_has_iridescence(m) || m.textureAntiTiling > 0.0F || material_has_displacement(m) || material_has_wear(m);
}

const EffectsScene::Tree& EffectsScene::tree(const EffectsInstance& in, std::uint64_t& key, bool hybrid, bool meshlets, unsigned lod, const EffectsSceneOptions& options) {
    const CookedPolygonAsset& asset = *in.asset;
    // Inside a solid voxel object the ordinary mesh has no faces between glass and what it touches
    const bool inner = in.object != nullptr && in.object->voxels != nullptr && refracts(asset.materials);
    if (inner || asset.deformation || meshlets || (!in.object && asset.indices.size()<384) || std::any_of(asset.materials.begin(),asset.materials.end(),
            [](const auto& m){return peak(emitted(m))>0 || material_is_refractive(m) || m.blendMode!=MaterialBlendMode::Opaque;})) lod=0;
    key = polygon_geometry_key(asset);
    if (lod) {
        if (const auto cap=env_unsigned("DVE_VIRTUAL_LOD_LEVELS"))
            lod=std::min(lod,static_cast<unsigned>(std::min(*cap,1024UL)));
    }
    Float3 eye{};
    if(lod && in.object) lod=std::min(lod,2U);
    if(lod && !in.object) {
        // Invert the rigid object transform. Quantize the eye to a two
        // metre cell to avoid rebuilding a tree on every camera step.
        const auto delta=subtract(options.cameraPosition,place(in.objectToWorld,{},1.F));
        const auto coord=[&](unsigned i) {
            const auto& m=in.objectToWorld;
            return 2.F*std::round(dot(delta,{m[i],m[i+1],m[i+2]})*.5F);
        };
        eye={coord(0),coord(4),coord(8)};
        for(float f:{eye.x,eye.y,eye.z,options.footprintPerMeter}) key=mix(key,bits(f));
    }
    if (lod) key=mix(key,0x4c4f4400U+lod);
    if (hybrid) key = mix(key, 0x48594252U);
    const auto budget = meshlets ? cluster_budget(asset) : ClusterBudget{};
    const auto clusterKey = 0x4D530000U | (budget.vertices << 8U) | budget.triangles;
    if (meshlets) key = mix(key, clusterKey);
    key = mix(key, inner ? 2U : in.object != nullptr ? 1U : 0U);
    if (inner) {
        // The internal faces come from the voxels, not the mesh: an edit inside glass can leave the
        // exterior mesh (and its hash) unchanged, and another object can share that mesh.
        key = mix(mix(mix(key, in.objectId), in.object->voxels->revision()), bits(in.cellMeters.x));
        key = mix(mix(key, bits(in.cellMeters.y)), bits(in.cellMeters.z));
    }
    const bool bends = asset.deformation != 0U && asset.contentHash != 0U && in.object == nullptr;
    if (bends && !trees_.contains(key)) {
        Pose& pose = poses_[meshlets ? mix(asset.contentHash, clusterKey) : asset.contentHash];
        std::erase_if(pose.trees, [&](std::uint64_t k) { return !trees_.contains(k); });
        auto which = std::find_if(pose.trees.begin(), pose.trees.end(), [&](std::uint64_t k) { return trees_.find(k)->second.used < call_; }); if (which == pose.trees.end()) which = pose.trees.begin();
        if (const auto last = which == pose.trees.end() ? trees_.end() : trees_.find(*which); last != trees_.end() && last->second.kept.size() + last->second.flat.size() == asset.indices.size() / 3U) {
            const std::uint64_t before = *which; const bool free = last->second.used < call_;
            if (free) pose.trees.erase(which);
            if (free) { // nobody asks for the last pose any more: its tree and its place in the bulk rows become this one's
                auto node = trees_.extract(last); node.key() = key; trees_.insert(std::move(node));
                if (const auto at = placed_.find(mix(before, 1U)); at != placed_.end()) { const std::uint32_t where = at->second; placed_.erase(at); placed_[mix(key, 1U)] = where; }
            } else trees_[key] = last->second;
            Tree& t = trees_[key];
            if (bend(t, asset)) {
                if (const auto at = placed_.find(mix(key, 1U)); at != placed_.end()) {
                    std::size_t to = at->second; bent_.push_back({to, t.nodes.size() + t.triangles.size() + t.corners.size()});
                    for (const std::vector<EffectsRow>* rows : {&t.nodes, &t.triangles, &t.corners}) { std::copy(rows->begin(), rows->end(), bulk_.begin() + static_cast<std::ptrdiff_t>(to)); to += rows->size(); }
                }
            } else { t = {}; placed_.erase(mix(key, 1U)); }
        }
        pose.trees.push_back(key); pose.used = call_;
    }
    Tree& t = trees_[key];
    t.used = call_;
    if (!t.nodes.empty()) return t;
    struct Face { Float3 v, a, b; std::uint32_t meta, corners; };
    std::vector<Face> faces;
    std::vector<Box> boxes;
    const auto keep = [&](const Face& f) {
        Box box;
        box.add(f.v); box.add(add(f.v, f.a)); box.add(add(f.v, f.b));
        if ((f.meta & 1U) != 0U) box.add(add(add(f.v, f.a), f.b));
        faces.push_back(f); boxes.push_back(box);
    };
    const auto meta = [&](std::size_t submesh) {
        const VoxelMaterialDefinition& m = asset.materials[asset.submeshes[submesh].materialIndex];
        return static_cast<std::uint32_t>(submesh << 2U) | (m.blendMode != MaterialBlendMode::Opaque || material_is_refractive(m) ? 2U : 0U);
    };
    if (inner) {
        std::array<std::uint32_t, 256> slot{};
        slot.fill(kNone);
        for (std::size_t s = 0; s < asset.submeshes.size(); ++s) slot[asset.submeshes[s].materialIndex & 255U] = meta(s);
        // Shut inside glass, a material has no submesh; its record follows the submesh records.
        const std::vector<std::uint32_t> enclosed = enclosed_materials(asset);
        for (std::size_t i = 0; i < enclosed.size() && enclosed[i] < slot.size(); ++i) {
            const VoxelMaterialDefinition& m = asset.materials[enclosed[i]];
            slot[enclosed[i]] = static_cast<std::uint32_t>((asset.submeshes.size() + i) << 2U) |
                                (m.blendMode != MaterialBlendMode::Opaque || material_is_refractive(m) ? 2U : 0U);
        }
        const auto clear = [&](MaterialId id) { return id != kAirMaterial && id < asset.materials.size() && material_is_refractive(asset.materials[id]); };
        const Float3 c = in.cellMeters;
        for (const auto& entry : in.object->voxels->bricks()) {
            const Int3 o{entry.first.x * kBrickDim, entry.first.y * kBrickDim, entry.first.z * kBrickDim};
            for (int i = 0; i < kBrickDim * kBrickDim * kBrickDim; ++i) {
                const Int3 v{o.x + i % kBrickDim, o.y + i / kBrickDim % kBrickDim, o.z + i / (kBrickDim * kBrickDim)};
                const MaterialId id = in.object->voxels->material_at(v);
                if (id == kAirMaterial) continue;
                for (int face = 0; face < 6; ++face) {
                    const int d = face / 2; const bool up = (face & 1) != 0;
                    const Int3 n{v.x + (d == 0 ? (up ? 1 : -1) : 0), v.y + (d == 1 ? (up ? 1 : -1) : 0), v.z + (d == 2 ? (up ? 1 : -1) : 0)};
                    const MaterialId beside = in.object->voxels->material_at(n);
                    // Glass against stone is the stone's face; two kinds of glass that touch are one body here
                    if (beside != kAirMaterial && !(clear(beside) && !clear(id))) continue;
                    if (slot[id] == kNone) continue;   // no material definition in the asset: nothing true to draw
                    Float3 corner{static_cast<float>(v.x) * c.x, static_cast<float>(v.y) * c.y, static_cast<float>(v.z) * c.z};
                    if (up) corner = add(corner, d == 0 ? Float3{c.x, 0, 0} : d == 1 ? Float3{0, c.y, 0} : Float3{0, 0, c.z});
                    Float3 a = d == 0 ? Float3{0, c.y, 0} : d == 1 ? Float3{0, 0, c.z} : Float3{c.x, 0, 0};
                    Float3 b = d == 0 ? Float3{0, 0, c.z} : d == 1 ? Float3{c.x, 0, 0} : Float3{0, c.y, 0};
                    if (!up) std::swap(a, b);
                    keep({corner, a, b, slot[id] | 1U, 0U});
                }
            }
        }
    } else {
        for (std::size_t s = 0; s < asset.submeshes.size(); ++s) {
            const PolygonSubmesh& sm = asset.submeshes[s];
            const std::uint32_t m = meta(s);
            for (std::size_t k = sm.firstIndex; k + 2U < static_cast<std::size_t>(sm.firstIndex) + sm.indexCount && k + 2U < asset.indices.size(); k += 3U) {
                const PolygonVertex &p = asset.vertices[asset.indices[k]], &q = asset.vertices[asset.indices[k + 1U]], &r = asset.vertices[asset.indices[k + 2U]];
                if (in.object != nullptr && k + 5U < asset.indices.size()) {   // the mesher's rectangles: 0 1 2, 0 2 3
                    const PolygonVertex& w = asset.vertices[asset.indices[k + 5U]];
                    Float3 a = subtract(q.position, p.position), b = subtract(w.position, p.position);
                    if (dot(crossed(a, b), p.normal) < 0.0F) std::swap(a, b);
                    keep({p.position, a, b, m | 1U, 0U});
                    k += 3U;
                    continue;
                }
                const Float3 a = subtract(q.position, p.position), b = subtract(r.position, p.position), n = crossed(a, b);
                if (!(dot(n, n) > 0.0F)) { if (bends) t.flat.push_back(static_cast<std::uint32_t>(k)); continue; }
                if (meshlets) {
                    // Store the source index until BVH order and meshlet boundaries are known.
                    keep({p.position, a, b, m, static_cast<std::uint32_t>(k)});
                    continue;
                }
                if (bends) t.kept.push_back(static_cast<std::uint32_t>(k));
                const auto corners = static_cast<std::uint32_t>(t.corners.size());
                for (const PolygonVertex* v : {&p, &q, &r}) t.corners.push_back({packed_normal(v->normal), bits(v->texcoord.x), bits(v->texcoord.y), packed_color(v->color)});
                keep({p.position, a, b, m, corners});
            }
        }
    }
    // Emissive faces are sampled by cumulative weight in traversal order.
    // Keep their order stable so a fixed random seed selects the same lamps.
    if (lod && !faces.empty()) {
        // Build binary parents from edge-adjacent axis-aligned quad meshlets.
        // A polygon pair must have the same packed attributes at all six corners.
        // Preserve the original diagonal convention and winding. No cracks may
        // be bridged by tolerance or by material-only simplification.
        const auto original=faces.size();
        auto leaves=std::move(faces);
        faces.clear(); boxes.clear();
        const auto equal=[](Float3 a,Float3 b){return a.x==b.x && a.y==b.y && a.z==b.z;};
        const auto axial=[](Float3 v){return (v.x!=0)+(v.y!=0)+(v.z!=0)==1;};
        std::vector<Face> level;
        for (std::size_t i=0;i<leaves.size();++i) {
            Face f=leaves[i];
            if (!(f.meta&1)) {
                if (i+1==leaves.size()) {keep(f);continue;}
                const Face& g=leaves[i+1];
                const auto same=[&](const Face& piece){
                    for (unsigned j=0;j<3;++j) if (t.corners[piece.corners+j]!=t.corners[f.corners]) return false;
                    return true;
                };
                if (f.meta!=g.meta || !equal(f.v,g.v) || !equal(f.b,g.a) ||
                    !equal(add(f.a,g.b),f.b) || !same(f) || !same(g) ||
                    !axial(f.a) || !axial(g.b) || dot(f.a,g.b)!=0) {keep(f);continue;}
                f.b=g.b;
                ++i;
            }
            if (axial(f.a) && axial(f.b) && dot(f.a,f.b)==0) level.push_back(f);
            else keep(f);
        }
        // Alternating axes generate increasingly large rectangular parents.
        for(unsigned depth=0;depth<lod;++depth) {
            using Key=std::array<unsigned,14>;
            const auto keyFor=[&](Face f,Float3 origin) -> Key {
                const auto c=(f.meta&1)?EffectsRow{}:t.corners[f.corners];
                return {bits(origin.x),bits(origin.y),bits(origin.z),bits(f.a.x),bits(f.a.y),bits(f.a.z),
                    bits(f.b.x),bits(f.b.y),bits(f.b.z),f.meta,c[0],c[1],c[2],c[3]};
            };
            std::map<Key,std::size_t> lookup;
            std::vector<bool> used(level.size());
            for(std::size_t i=0;i<level.size();++i) lookup.emplace(keyFor(level[i],level[i].v),i);
            std::vector<Face> parents;
            for(std::size_t i=0;i<level.size();++i) if(!used[i]) {
                Face f=level[i];
                auto& edge=depth%2 ? f.b : f.a;
                const auto next=add(f.v,edge);
                const auto match=lookup.find(keyFor(f,next));
                used[i]=true;
                const auto toEye=subtract(eye,next);
                const float pixels=16.F*options.footprintPerMeter;
                const bool small=in.object || 4.F*dot(edge,edge)<=pixels*pixels*dot(toEye,toEye);
                if(small && match!=lookup.end() && !used[match->second] &&
                   equal(subtract(next,f.v),edge) && equal(add(next,edge),add(f.v,add(edge,edge)))) {
                    used[match->second]=true;
                    edge=add(edge,edge);
                }
                parents.push_back(f);
            }
            level.swap(parents);
        }
        for(const auto& f:level) {
            if(f.meta&1) keep(f);
            else {
                keep({f.v,f.a,add(f.a,f.b),f.meta,f.corners});
                keep({f.v,add(f.a,f.b),f.b,f.meta,f.corners});
            }
        }
        if(!t.corners.empty()) {
            std::vector<EffectsRow> compact;
            compact.reserve(faces.size()*3);
            for(auto& face:faces) {
                const auto first=t.corners.begin()+face.corners;
                face.corners=static_cast<unsigned>(compact.size());
                compact.insert(compact.end(),first,first+3);
            }
            t.corners.swap(compact);
        }
        if(env_is_one("DVE_RENDER_AUDIT"))
            std::fprintf(stderr,"virtual lod=%u faces=%zu retained=%zu\n",lod,original,faces.size());
    }
    const bool tighten = meshlets && std::none_of(asset.materials.begin(), asset.materials.end(),
        [](const auto& m) { return peak(emitted(m)) > 0.0F; });
    const std::vector<std::uint32_t> order = build_tree(boxes, t.nodes, hybrid ? 6U : 4U, hybrid, tighten);
    if (t.nodes.empty()) t.nodes = {row({1, 1, 1}, 0U), row({-1, -1, -1}, 0U)};
    t.triangles.reserve(order.size() * 3U);
    Box all;
    for (const std::uint32_t id : order) {
        const Face& f = faces[id];
        t.triangles.push_back(row(f.v, f.meta)); t.triangles.push_back(row(f.a, f.corners)); t.triangles.push_back(row(f.b, (f.meta & 1U) ? 0U : 0x020100U));
        all.add(boxes[id]);
    }
    if (meshlets && !order.empty()) {
        pack_meshlets(t, asset, bends, budget.vertices, budget.triangles);
        if (env_nonempty("DVE_PATH_BENCH_DIR"))
            std::fprintf(stderr, "meshlets=%u faces=%zu vertices=%zu animated=%u\n",
                         t.meshlets, order.size(), t.corners.size(), bends ? 1U : 0U);
    }
    t.low = all.low; t.high = all.high;
    return t;
}

// Cut the spatial BVH at the largest subtrees fitting the meshlet budgets.
// The root of each group is its GPU culling box. Keep the lower nodes for
// exact rays, and use one local vertex palette per group. Original indices
// distinguish seams even when positions coincide.
void EffectsScene::pack_meshlets(Tree& t, const CookedPolygonAsset& asset, bool bends, unsigned vertexLimit, unsigned faceLimit) {
    constexpr std::uint32_t capacity = 128U;
    std::vector<std::uint32_t> local(asset.vertices.size(), kNone);
    const auto pack = [&](auto&& self, std::uint32_t node, std::uint32_t first, std::uint32_t end) -> void {
        if (end - first <= faceLimit) {
            std::array<std::uint32_t, capacity> vertices;
            std::array<std::uint32_t, capacity> indices;
            std::uint32_t used = 0U;
            bool fits = true;
            for (auto i = first; i < end && fits; ++i) {
                const auto source = t.triangles[i * 3U + 1U][3];
                indices[i - first] = 0U;
                for (unsigned j = 0U; j < 3U; ++j) {
                    const auto id = asset.indices[source + j];
                    if (local[id] == kNone) {
                        if (used == vertexLimit) { fits = false; break; }
                        vertices[used] = id;
                        local[id] = used++;
                    }
                    indices[i - first] |= local[id] << (8U * j);
                }
            }
            for (unsigned i = 0U; i < used; ++i) local[vertices[i]] = kNone;
            if (fits) {
                const auto base = static_cast<std::uint32_t>(t.corners.size());
                for (unsigned i = 0U; i < used; ++i) {
                    const auto& v = asset.vertices[vertices[i]];
                    t.corners.push_back({packed_normal(v.normal), bits(v.texcoord.x), bits(v.texcoord.y), packed_color(v.color)});
                    if (bends) t.vertexSources.push_back(vertices[i]);
                }
                for (auto i = first; i < end; ++i) {
                    auto& source = t.triangles[i * 3U + 1U][3];
                    if (bends) t.kept.push_back(source); // traversal order, stable through refits
                    source = base;
                    t.triangles[i * 3U + 2U][3] = indices[i - first];
                }
                ++t.meshlets;
                return;
            }
        }
        // A leaf contains at most four triangles, so overflow always has
        // children. Each child's faces form a contiguous interval.
        const auto right = t.nodes[2U * node + 1U][3] & 0x7FFFFFFFU;
        auto at = right;
        while (t.nodes[2U * at + 1U][3] & 0x80000000U) at = t.nodes[2U * at][3];
        const auto middle = t.nodes[2U * at][3];
        self(self, t.nodes[2U * node][3], first, middle);
        self(self, right, middle, end);
    };
    pack(pack, 0U, 0U, static_cast<std::uint32_t>(t.triangles.size() / 3U));
}

// The corners of another pose in a tree made for an earlier one. False when a triangle has lost its area or gained one.
bool EffectsScene::bend(Tree& t, const CookedPolygonAsset& asset) {
    const auto corner = [&](std::size_t k) -> const PolygonVertex& { return asset.vertices[asset.indices[k]]; };
    const auto area = [&](std::uint32_t k) { const Float3 p = corner(k).position, n = crossed(subtract(corner(k + 1U).position, p), subtract(corner(k + 2U).position, p)); return dot(n, n) > 0.0F; };
    if (t.triangles.size() != t.kept.size() * 3U ||
        t.corners.size() != (t.meshlets ? t.vertexSources.size() : t.triangles.size())) return false;
    if (std::any_of(t.flat.begin(), t.flat.end(), area) || !std::all_of(t.kept.begin(), t.kept.end(), area)) return false;
    if (t.meshlets) {
        for (std::size_t i = 0; i < t.vertexSources.size(); ++i) {
            const auto& v = asset.vertices[t.vertexSources[i]];
            t.corners[i] = {packed_normal(v.normal), bits(v.texcoord.x), bits(v.texcoord.y), packed_color(v.color)};
        }
    } else for (std::size_t i = 0; i < t.kept.size(); ++i) for (std::uint32_t j = 0; j < 3U; ++j) {
        const PolygonVertex& v = corner(t.kept[i] + j); t.corners[3U * i + j] = {packed_normal(v.normal), bits(v.texcoord.x), bits(v.texcoord.y), packed_color(v.color)};
    }
    for (std::size_t f = 0; f < t.triangles.size(); f += 3U) {
        const std::uint32_t k = t.kept[t.meshlets ? f / 3U : t.triangles[f + 1U][3] / 3U]; const Float3 p = corner(k).position;
        t.triangles[f] = row(p, t.triangles[f][3]); t.triangles[f + 1U] = row(subtract(corner(k + 1U).position, p), t.triangles[f + 1U][3]); t.triangles[f + 2U] = row(subtract(corner(k + 2U).position, p), t.triangles[f + 2U][3]);
    }
    const auto vec = [](const EffectsRow& r) { return Float3{std::bit_cast<float>(r[0]), std::bit_cast<float>(r[1]), std::bit_cast<float>(r[2])}; };
    for (std::size_t n = t.nodes.size() / 2U; n-- > 0U;) { // children come after their parents
        const std::uint32_t a = t.nodes[2U * n][3], b = t.nodes[2U * n + 1U][3]; Box box;
        if ((b & 0x80000000U) != 0U) for (const std::uint32_t c : {a, b & 0x7FFFFFFFU}) box.add(Box{vec(t.nodes[2U * c]), vec(t.nodes[2U * c + 1U])});
        else for (std::uint32_t i = a; i < a + b; ++i) { const Float3 p = vec(t.triangles[3U * i]); box.add(p); box.add(add(p, vec(t.triangles[3U * i + 1U]))); box.add(add(p, vec(t.triangles[3U * i + 2U]))); }
        t.nodes[2U * n] = row(box.low, a); t.nodes[2U * n + 1U] = row(box.high, b);
        if (n == 0U) { t.low = box.low; t.high = box.high; }
    }
    return true;
}

// Keeps a picture in the bulk rows: RGBA8, or one byte a texel for heights, whose halved copies follow. Returns where, in rows after rebasing.
std::uint32_t EffectsScene::picture(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height, std::uint64_t content, std::uint32_t largest,
                                    bool heights, std::uint32_t& packedSize) {
    packedSize = 0U;
    if (rgba == nullptr || width == 0U || height == 0U) return kNone;
    std::uint32_t step = 1U;
    while (std::max(width, height) / step > largest) step *= 2U;
    const std::uint32_t w = std::max(width / step, 1U), h = std::max(height / step, 1U);
    packedSize = w | (h << 16U);
    const std::uint64_t key = mix(mix(mix(content, heights ? 7U : 5U), width), (static_cast<std::uint64_t>(height) << 32U) | largest);
    Pictures& p = pictures_[key];
    p.used = call_;
    if (p.rows.empty()) {
        std::vector<std::uint32_t> words(heights ? (static_cast<std::size_t>(w) * h + 3U) / 4U : static_cast<std::size_t>(w) * h);
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x) {
                std::array<std::uint32_t, 4> sum{};
                std::uint32_t n = 0U;
                for (std::uint32_t j = y * step; j < std::min((y + 1U) * step, height); ++j)
                    for (std::uint32_t i = x * step; i < std::min((x + 1U) * step, width); ++i, ++n)
                        for (std::size_t k = 0; k < 4U; ++k) sum[k] += rgba[(static_cast<std::size_t>(j) * width + i) * 4U + k];
                for (auto& v : sum) v = (v + n / 2U) / std::max(n, 1U);
                const std::size_t at = static_cast<std::size_t>(y) * w + x;
                if (heights) words[at / 4U] |= sum[0] << (8U * (at % 4U));
                else words[at] = sum[0] | (sum[1] << 8U) | (sum[2] << 16U) | (sum[3] << 24U);
            }
        words.resize((words.size() + 3U) / 4U * 4U);
        p.rows.resize(words.size() / 4U);
        for (std::size_t i = 0; i < words.size(); ++i) p.rows[i / 4U][i % 4U] = words[i];
        for (std::uint32_t lw = w, lh = h, from = 0U; heights && (lw > 1U || lh > 1U);) {   // each level starts a row
            const auto texel = [&](std::uint32_t x, std::uint32_t y) {
                const std::size_t at = static_cast<std::size_t>(std::min(y, lh - 1U)) * lw + std::min(x, lw - 1U);
                return (p.rows[from + at / 16U][(at / 4U) % 4U] >> (8U * (at % 4U))) & 255U;
            };
            const std::uint32_t nw = std::max(lw / 2U, 1U), nh = std::max(lh / 2U, 1U);
            std::vector<EffectsRow> next((static_cast<std::size_t>(nw) * nh + 15U) / 16U, EffectsRow{});
            for (std::uint32_t y = 0; y < nh; ++y)
                for (std::uint32_t x = 0; x < nw; ++x) {
                    const std::uint32_t sum = texel(2U * x, 2U * y) + texel(2U * x + 1U, 2U * y) + texel(2U * x, 2U * y + 1U) + texel(2U * x + 1U, 2U * y + 1U);
                    const std::size_t at = static_cast<std::size_t>(y) * nw + x;
                    next[at / 16U][(at / 4U) % 4U] |= ((sum + 2U) / 4U) << (8U * (at % 4U));
                }
            from = static_cast<std::uint32_t>(p.rows.size());
            p.rows.insert(p.rows.end(), next.begin(), next.end());
            lw = nw; lh = nh;
        }
    }
    wanted_.push_back(key);
    return static_cast<std::uint32_t>(wanted_.size() - 1U);   // replaced by its row in build()
}

bool EffectsScene::build(const PlayerRenderView& view, const RenderEnvironment& environment, std::span<const EffectsInstance> instances,
                         const EffectsSceneOptions& options, std::string* error) {
    ++call_;
    wanted_.clear(); firstSurface_.clear(); bent_.clear();
    std::vector<EffectsRow> surfaces(kEffectsRowsPerSurface, EffectsRow{}), objects, decals, marks, instanceRows, wears;   // surface 0: nothing special
    std::vector<std::size_t> worn;   // the rows of `surfaces` that point at a set of `wears`, in order
    struct Fix { std::vector<EffectsRow>* rows; std::size_t row, word; };   // where an index into wanted_ becomes a row of bulk_
    std::vector<Fix> fixes;
    std::vector<Box> bounds;
    std::vector<std::uint64_t> treeKeys;
    std::vector<std::vector<std::uint32_t>> surfaceMaterials;   // per instance, in surface-record order
    bool seeThrough = false;

    // Surfaces
    for (const EffectsInstance& in : instances) {
        firstSurface_.push_back(static_cast<std::uint32_t>(surfaces.size() / kEffectsRowsPerSurface));
        const CookedPolygonAsset& asset = *in.asset;
        std::uint32_t objectRow = kNone;
        const bool carved = in.object != nullptr && in.object->voxels != nullptr && std::any_of(asset.submeshes.begin(), asset.submeshes.end(), [&](const PolygonSubmesh& s) {
            const VoxelMaterialDefinition& m = asset.materials[s.materialIndex]; return material_has_displacement(m) && m.displacementMode == 0U; });
        bool gridded = false;
        if (in.object != nullptr && in.object->voxels != nullptr) {
            objectRow = static_cast<std::uint32_t>(objects.size());
            std::uint32_t solidAt = kNone;
            Int3 low{}, size{};
            if (carved) {
                std::uint64_t key = mix(mix(asset.contentHash, 11U), in.object->voxels->revision());
                Solid& s = solids_[key];
                s.used = call_;
                if (s.rows.empty()) {
                    Int3 lo{INT32_MAX, INT32_MAX, INT32_MAX}, hi{INT32_MIN, INT32_MIN, INT32_MIN};
                    for (const auto& b : in.object->voxels->bricks()) {
                        lo = {std::min(lo.x, b.first.x), std::min(lo.y, b.first.y), std::min(lo.z, b.first.z)};
                        hi = {std::max(hi.x, b.first.x), std::max(hi.y, b.first.y), std::max(hi.z, b.first.z)};
                    }
                    const std::int64_t nx = (static_cast<std::int64_t>(hi.x) - lo.x + 1) * kBrickDim, ny = (static_cast<std::int64_t>(hi.y) - lo.y + 1) * kBrickDim, nz = (static_cast<std::int64_t>(hi.z) - lo.z + 1) * kBrickDim;
                    if (lo.x <= hi.x && nx * ny * nz <= (std::int64_t{1} << 28)) {
                        s.minimum = {lo.x * kBrickDim, lo.y * kBrickDim, lo.z * kBrickDim};
                        s.size = {static_cast<int>(nx), static_cast<int>(ny), static_cast<int>(nz)};
                        s.rows.resize(static_cast<std::size_t>((nx * ny * nz + 63) / 64));
                        for (const auto& b : in.object->voxels->bricks())
                            for (int i = 0; i < kBrickDim * kBrickDim * kBrickDim; ++i) {
                                const Int3 v{b.first.x * kBrickDim + i % kBrickDim, b.first.y * kBrickDim + i / kBrickDim % kBrickDim, b.first.z * kBrickDim + i / (kBrickDim * kBrickDim)};
                                const MaterialId id = in.object->voxels->material_at(v);
                                if (id == kAirMaterial) continue;
                                const bool deep = id < asset.materials.size() && material_has_displacement(asset.materials[id]) && asset.materials[id].displacementMode == 0U;
                                const std::size_t at = static_cast<std::size_t>(((v.z - s.minimum.z) * ny + (v.y - s.minimum.y)) * nx + (v.x - s.minimum.x));
                                s.rows[at / 64U][at / 16U % 4U] |= (deep ? 2U : 1U) << (2U * (at % 16U));
                            }
                    }
                }
                if (!s.rows.empty()) {
                    wanted_.push_back(key); solidAt = static_cast<std::uint32_t>(wanted_.size() - 1U);
                    fixes.push_back({&objects, objects.size(), 3U});
                    low = s.minimum; size = s.size; gridded = true;
                }
            }
            objects.push_back({static_cast<std::uint32_t>(low.x), static_cast<std::uint32_t>(low.y), static_cast<std::uint32_t>(low.z), solidAt});
            objects.push_back({static_cast<std::uint32_t>(size.x), static_cast<std::uint32_t>(size.y), static_cast<std::uint32_t>(size.z), 0U});
            objects.push_back(row(in.cellMeters, 0.0F));
            objects.push_back({static_cast<std::uint32_t>(in.objectId & 0xFFFFFFFFU), static_cast<std::uint32_t>(in.objectId >> 32U), 0U, 0U});
        }
        else if (view.ground && in.support.objectId) {
            objectRow = static_cast<std::uint32_t>(objects.size());
            const auto& v=in.support.voxel;
            objects.push_back({static_cast<unsigned>(v.x),static_cast<unsigned>(v.y),static_cast<unsigned>(v.z),kNone});
            objects.push_back({static_cast<unsigned>(in.support.objectId),static_cast<unsigned>(in.support.objectId>>32U),in.support.face,0U});
            objects.push_back(row(0.F,0.F,0.F,2.F));
            objects.push_back({static_cast<unsigned>(in.objectId),static_cast<unsigned>(in.objectId>>32U),0U,0U});
        }
        else if (view.ground && in.objectId != 0 && asset.deformation == 0U) {
            objectRow = static_cast<std::uint32_t>(objects.size());
            objects.push_back({0U,0U,0U,kNone});
            objects.push_back({});
            objects.push_back(row(0.1F,0.1F,0.1F,1.F));
            objects.push_back({static_cast<std::uint32_t>(in.objectId), static_cast<std::uint32_t>(in.objectId >> 32U), 0U, 0U});
        }
        std::vector<std::uint32_t> materialsHere;
        const auto add_surface = [&](std::uint32_t materialIndex) {
            materialsHere.push_back(materialIndex);
            const VoxelMaterialDefinition& m = asset.materials[materialIndex];
            const PolygonMaterialBinding none;
            const PolygonMaterialBinding& b = materialIndex < asset.materialBindings.size() ? asset.materialBindings[materialIndex] : none;
            std::array<EffectsRow, kEffectsRowsPerSurface> r{};
            const float cell = std::min({in.cellMeters.x, in.cellMeters.y, in.cellMeters.z});
            const float depth = in.object != nullptr && material_has_displacement(m) ? voxel_displacement_depth(m, cell) : 0.0F;
            r[0] = row(m.baseColor.x, m.baseColor.y, m.baseColor.z, m.baseColor.w);
            r[1] = row(m.emissive, m.metallic);
            r[2] = {bits(m.roughness), bits(m.specular), static_cast<std::uint32_t>(m.shadingModel), static_cast<std::uint32_t>(m.blendMode)};
            r[3] = row(m.subsurfaceColor, m.shadingModel == MaterialShadingModel::Subsurface ? m.subsurfaceScatterDistanceMeters : 0.0F);
            r[4] = row(m.shadingModel == MaterialShadingModel::ClearCoat ? m.clearCoat : 0.0F, m.clearCoatRoughness, m.transmission, m.indexOfRefraction);
            r[5] = row(m.foliageColor, m.foliageTransmittance);
            r[6] = row(m.foliageWrap, b.alphaCutoff, m.iridescence, m.iridescenceIor);
            // Negative IOR tags a runtime table only in the GPU record.
            if (const auto& film=view.structuralFilm; film &&
                (!film->object || *film->object==in.objectId) &&
                (!film->material || *film->material==materialIndex))
                r[6]=row(m.foliageWrap,b.alphaCutoff,1.F,-1.F);
            // Without a grid of the voxels around it, relief is drawn as shading only
            r[7] = {bits(m.iridescenceThicknessNm), bits(m.textureAntiTiling), bits(depth), m.displacementMode != 0U || !gridded ? 1U : 0U};
            r[8] = row(m.sheenColor, m.sheenRoughness);
            r[9] = row(m.attenuationColor, m.attenuationDistanceMeters);
            r[10] = {kNone, kNone, kNone, kNone};
            const std::size_t at = surfaces.size();
            const auto image = [&](const PolygonTextureBinding& t, std::size_t word) {
                if (!options.rays || !t.texture || *t.texture >= asset.textures.size() || asset.textures[*t.texture].imageIndex >= asset.images.size()) return;
                const PolygonImage& i = asset.images[asset.textures[*t.texture].imageIndex];
                if (i.rgba8.size() != static_cast<std::size_t>(i.width) * i.height * 4U) return;
                const std::uint64_t key = mix(mix(asset.contentHash != 0U ? asset.contentHash : polygon_asset_content_hash(asset), asset.textures[*t.texture].imageIndex), 3U);
                r[10][word] = picture(i.rgba8.data(), i.width, i.height, key, m.blendMode == MaterialBlendMode::Opaque ? 128U : 512U, false, r[11][word]);
                if (r[10][word] != kNone) fixes.push_back({&surfaces, at + 10U, word});
            };
            image(b.baseColor, 0U); image(b.metallicRoughness, 1U); image(b.emissive, 2U);
            if (depth > 0.0F && m.heightMap) {
                r[10][3] = picture(m.heightMap->rgba8.data(), m.heightMap->width, m.heightMap->height, m.heightMap->contentHash, 2048U, true, r[11][3]);
                if (r[10][3] != kNone) fixes.push_back({&surfaces, at + 10U, 3U});
            }
            r[12] = {bits(b.mapping.triplanarScale), bits(b.mapping.triplanarBlendSharpness), static_cast<std::uint32_t>(b.mapping.mappingMode), objectRow};
            r[13] = row(b.mapping.baseTransform.scale.x, b.mapping.baseTransform.scale.y, b.mapping.baseTransform.offset.x, b.mapping.baseTransform.offset.y);
            const float tile = std::max(m.textureTileMeters, 1.0e-4F);
            const float texel = m.heightMap ? tile / static_cast<float>(std::max({m.heightMap->width, m.heightMap->height, 1U})) : std::max(m.surfaceDetail.periodMeters, 1.0e-5F) * 0.01F;
            r[14] = row(b.mapping.baseTransform.rotationRadians, 1.0F / tile, texel, view.preserveTileContrast ? 1.0F : 0.0F);
            r[15] = {b.baseColor.colorSpace == PolygonTextureColorSpace::Srgb ? 1U : 0U, b.emissive.colorSpace == PolygonTextureColorSpace::Srgb ? 1U : 0U, static_cast<std::uint32_t>(in.objectId & 0xFFFFFFFFU), 0U};
            r[16] = row(m.transmissionAnisotropy, m.transmissionRotationDegrees, 0.F, 0.F);
            if (material_has_wear(m)) {   // shaders/common/paint_wear.hlsli, PaintWear: nine rows in the order of its fields
                const SurfaceWear& w = m.wear;
                const bool coated = m.shadingModel == MaterialShadingModel::ClearCoat && m.clearCoat > 0.0F;
                wears.insert(wears.end(), {row(w.amount, w.spacing, w.length, w.width), row(w.direction, w.spread, w.second, w.secondTurn), row(w.curve, w.wander, w.patches, w.patchSize),
                                           row(w.haze, w.deep, w.rainbow, w.seed), row(w.flakes, w.flakeSize, w.flakeTilt, w.flakeHue), row(w.wax, w.streaks, m.clearCoatRoughness, coated ? 1.0F : 0.0F),
                                           row(w.pits, w.pitSize, w.runs, w.prints), row(w.scrapes, w.gouges, w.tarnish, w.grain), row(w.lines, w.whiten, w.leather, w.leatherSize)});
                worn.push_back(at + 15U);
            }
            seeThrough = seeThrough || m.blendMode != MaterialBlendMode::Opaque || material_is_refractive(m);
            surfaces.insert(surfaces.end(), r.begin(), r.end());
        };
        for (const PolygonSubmesh& s : asset.submeshes) add_surface(s.materialIndex);
        // Internal faces of a glassy voxel object can belong to a material with no submesh (shut
        // inside the glass); tree() points them at records appended here, in enclosed_materials order.
        if (options.rays && in.object != nullptr && in.object->voxels != nullptr && refracts(asset.materials))
            for (const std::uint32_t materialIndex : enclosed_materials(asset)) add_surface(materialIndex);
        surfaceMaterials.push_back(std::move(materialsHere));
        if (options.rays) {
            std::uint64_t key{};
            // Only exact planar replacements are allowed, even in distant clusters.
            const auto delta=subtract(place(in.objectToWorld,{},1.F),options.cameraPosition);
            const float footprint=std::sqrt(dot(delta,delta))*options.footprintPerMeter;
            const unsigned lod=(virtual_features() & PlanarLod) ?
                (footprint>.04F ? 6U : footprint>.012F ? 4U : footprint>.003F ? 2U : 0U) : 0U;
            const Tree& t = tree(in, key, options.hybrid && in.object != nullptr,
                                 options.meshlets && !in.object && asset.indices.size() >= 96U,lod,options);
            treeKeys.push_back(key);
            Box box;
            if (!t.triangles.empty())
                for (int c = 0; c < 8; ++c) box.add(place(in.objectToWorld, {(c & 1) ? t.high.x : t.low.x, (c & 2) ? t.high.y : t.low.y, (c & 4) ? t.high.z : t.low.z}, 1.0F));
            bounds.push_back(box);
        }
    }

    // Decals, lowest priority first; marks
    std::vector<const MaterialDecal*> sorted;
    for (const MaterialDecal& d : view.decals) if (d.enabled) sorted.push_back(&d);
    std::sort(sorted.begin(), sorted.end(), [](const MaterialDecal* a, const MaterialDecal* b) { return a->priority != b->priority ? a->priority < b->priority : a->id < b->id; });
    for (const MaterialDecal* d : sorted) {
        const MaterialLayerSample& l = d->layer; const MaterialSurfaceSample& s = l.surface;
        const std::array<EffectsRow, 10> r{row(d->center, d->edgeFeather), row(d->tangent, d->normalFadeStart), row(d->bitangent, l.mask),
            row(d->projectionNormal, static_cast<std::uint32_t>(d->channels) | (static_cast<std::uint32_t>(l.baseColorBlend) << 8U) | (static_cast<std::uint32_t>(l.opacityPolicy) << 12U) | (l.enabled ? 1U << 16U : 0U)),
            row(d->halfExtents, l.authoredWeight), row(s.baseColor.x, s.baseColor.y, s.baseColor.z, s.baseColor.w), row(s.emissive, s.metallic), row(s.normal, s.roughness),
            row(s.opacity, s.height, l.heightBlendStrength, l.heightBlendBias), row(l.heightBlendTransition, 0, 0, 0)};
        decals.insert(decals.end(), r.begin(), r.end());
    }
    std::uint32_t markCount = 0U;
    for (const SurfaceMark& m : view.surfaceMarks) {
        if (!surface_mark_valid(m)) continue;
        marks.push_back(row(m.centerMeters, m.radiusMeters));
        marks.push_back(row(m.exposure, m.scorch, m.cracks, m.reachScale));
        marks.push_back({bits(m.crackReach), m.seed, static_cast<std::uint32_t>(m.objectId & 0xFFFFFFFFU), static_cast<std::uint32_t>(m.objectId >> 32U)});
        ++markCount;
    }

    // Follow source identity independently of camera-dependent packing.
    // A representation change must not restart the sampling pattern in
    // stateless transport. History-based algorithms still invalidate normally.
    lodOnly_=false;
    if ((virtual_features() & PlanarLod) && options.rays) {
        std::vector<std::uint64_t> sources;
        for(const auto& in:instances) {
            sources.push_back(in.objectId);
            sources.push_back(polygon_geometry_key(*in.asset));
            sources.push_back(in.asset->contentHash);
            sources.push_back(in.object && in.object->voxels ? in.object->voxels->revision() : 0U);
        }
        sources.insert(sources.end(),wanted_.begin(),wanted_.end());
        lodOnly_=sources==lastSources_ && treeKeys!=lastTrees_;
        lastSources_=std::move(sources);
        lastTrees_=treeKeys;
    }
    // Bulk rows: what is new goes at the end, so a small change (digits on a screen, one broken wall) does not
    // send the whole scene again. Laid out afresh once enough unwanted rows have piled up.
    std::vector<std::uint64_t> layout;
    if (options.rays) for (const std::uint64_t k : treeKeys) layout.push_back(mix(k, 1U));
    for (const std::uint64_t k : wanted_) layout.push_back(k);
    std::sort(layout.begin(), layout.end());
    layout.erase(std::unique(layout.begin(), layout.end()), layout.end());
    if (options.caustics) {
        std::uint64_t key = 17U;
        const auto number = [&](float v) { key = mix(key, bits(v)); };
        for (const EffectsInstance& in : instances) { key = mix(mix(key, in.asset->contentHash), in.asset->deformation); if (in.object != nullptr && in.object->voxels != nullptr) key = mix(key, in.object->voxels->revision()); for (const float v : in.objectToWorld) number(v); }
        number(environment.sunDirection.x); number(environment.sunDirection.y); number(environment.sunDirection.z); number(environment.shadowSoftnessRadians);
        key = mix(key, options.causticResolution);
        if (key != causticKey_) {
            causticKey_ = key; causticRows_.clear(); causticTriangles_ = 0U;
            std::vector<render::VoxelReferenceInstance> voxels;
            std::vector<render::OpticalPolygonInstance> polygons;
            for (const GameRenderObject& o : view.objects) {
                if (!o.enabled) continue;
                if (o.kind == GameGeometryKind::Voxel && o.voxels != nullptr && !o.materials.empty()) {
                    const float size = o.voxelSizeMeters > 0.0F ? o.voxelSizeMeters : kDefaultMetersPerVoxel;
                    voxels.push_back({o.id, o.voxels, o.transform, o.materials, true, multiply(o.voxelScale, size)});
                } else if (o.kind == GameGeometryKind::Polygon && o.polygon != nullptr) polygons.push_back({o.id, o.polygon, o.transform, true});
            }
            // Followed on the processor when the scene or the sun moves; looked up on the card
            const render::OpticalScene optical(voxels, polygons, 1.0F);
            render::CausticMapSettings settings;
            settings.resolution = options.causticResolution;
            settings.margin = 0.05F;
            const render::CausticMap map = render::build_caustic_map(optical, {normalize(environment.sunDirection), environment.shadowSoftnessRadians}, settings);
            causticCell_ = map.cell();
            std::vector<Box> boxes;
            std::vector<const render::CausticTriangle*> kept;
            for (const render::CausticTriangle& t : map.triangles()) {
                if (!(t.area > 0.0F)) continue;
                Box box;
                for (const Float3& p : t.points) box.add(p);
                const float pad = t.filterRadius;
                box.low = {box.low.x - pad, box.low.y - pad, box.low.z - pad}; box.high = {box.high.x + pad, box.high.y + pad, box.high.z + pad};
                boxes.push_back(box); kept.push_back(&t);
            }
            std::vector<EffectsRow> nodes;
            const std::vector<std::uint32_t> order = build_tree(boxes, nodes, 4U);
            causticTriangles_ = static_cast<std::uint32_t>(order.size());
            causticRows_ = std::move(nodes);
            const std::size_t nodeRows = causticRows_.size();
            causticRows_.reserve(nodeRows + order.size() * 4U + 1U);
            for (const std::uint32_t id : order) {
                const render::CausticTriangle& t = *kept[id];
                causticRows_.push_back(row(t.points[0], t.filterRadius));
                causticRows_.push_back(row(t.points[1], t.area));
                causticRows_.push_back(row(t.points[2], packed_normal(t.normal)));
                causticRows_.push_back(row(t.flux, static_cast<std::uint32_t>(t.receiver & 0xFFFFFFFFU)));
            }
            if (causticRows_.empty()) causticRows_.push_back({});
        }
        layout.push_back(causticKey_);
    }
    layout_ = layout;
    const bool missing = bulk_.empty() || !std::all_of(layout_.begin(), layout_.end(), [&](std::uint64_t k) { return placed_.contains(k); });
    if (missing || !bent_.empty()) { ++bulkRevision_; bulkFirstNew_ = bulk_.size(); }
    if (missing) {
        const bool afresh = bulk_.empty() || bulk_.size() > bulkLimit_;
        if (afresh) { bulk_.assign(1U, {}); placed_.clear(); bent_.clear(); }
        bulkFirstNew_ = afresh ? 0U : bulk_.size();
        std::size_t total = 1U;
        for (const std::uint64_t k : layout_) {
            for (const auto& [key, t] : trees_) if (mix(key, 1U) == k) total += t.nodes.size() + t.triangles.size() + t.corners.size();
        }
        if (afresh) { bulkLimit_ = total + causticRows_.size(); bulkLimit_ += bulkLimit_ / 4U + 65536U; bulk_.reserve(bulkLimit_); }
        const auto put = [&](const std::vector<EffectsRow>& rows) { const auto at = static_cast<std::uint32_t>(bulk_.size()); bulk_.insert(bulk_.end(), rows.begin(), rows.end()); return at; };
        for (const auto& [key, t] : trees_) if (std::binary_search(layout_.begin(), layout_.end() - (options.caustics ? 1 : 0), mix(key, 1U)) && !placed_.contains(mix(key, 1U))) {
            placed_[mix(key, 1U)] = put(t.nodes); (void)put(t.triangles); (void)put(t.corners);
        }
        for (const auto& [key, p] : pictures_) if (p.used == call_ && !placed_.contains(key)) placed_[key] = put(p.rows);
        for (const auto& [key, s] : solids_) if (s.used == call_ && !placed_.contains(key)) placed_[key] = put(s.rows);
        if (options.caustics && !placed_.contains(causticKey_)) placed_[causticKey_] = put(causticRows_);
        if (bulk_.size() > (std::size_t{1} << 27U)) { if (error) *error = "the scene is too large for the lighting effects (more than 2 GB of rays data)"; return false; }
    }
    for (const Fix& f : fixes) (*f.rows)[f.row][f.word] = placed_[wanted_[(*f.rows)[f.row][f.word]]];

    std::vector<EffectsRow>& frameRows = frame_;
    frameRows.assign(6U, {});
    if (view.structuralFilm) {
        for (const auto rgb:view.structuralFilm->reflection) {
            if (!(rgb.x>=0 && rgb.x<=1 && rgb.y>=0 && rgb.y<=1 && rgb.z>=0 && rgb.z<=1)) {
                if (error) *error="Invalid structural film reflectance";
                return false;
            }
            frameRows.push_back(row(rgb,0.F));
        }
    }
    const auto put = [&](const std::vector<EffectsRow>& rows) { const auto at = static_cast<std::uint32_t>(frameRows.size()); frameRows.insert(frameRows.end(), rows.begin(), rows.end()); return at; };
    // Named offsets first: put() can grow frameRows, and frameRows[0] must not be taken before that
    const std::uint32_t surfacesAt = put(surfaces), objectsAt = put(objects), decalsAt = put(decals);
    const std::uint32_t wearsAt = put(wears);
    worn_ = !worn.empty();
    for (std::size_t i = 0; i < worn.size(); ++i) frameRows[surfacesAt + worn[i]][3] = static_cast<std::uint32_t>(wearsAt + i * 9U);
    frameRows[0] = {surfacesAt, objectsAt, decalsAt, static_cast<std::uint32_t>(sorted.size())};
    const std::uint32_t marksAt = put(marks), lightsAt = static_cast<std::uint32_t>(frameRows.size());

    // Emissive meshes can generate tens of thousands of lights. Pack directly
    // into the retained frame allocation. Use offsets until all appends finish.
    // Lamps, as src/render/scene_lighting.cpp lists them
    std::vector<double> power;
    power.reserve(lightCount_);
    lightCount_ = 0U;
    std::vector<std::array<float, 181>> profiles;
    double total = 0.0;
    struct Lamp { std::uint32_t kind{}; Float3 p{}, u{}, v{}, n{}, light{}; float inner{}, outer{}; bool both{}; std::uint32_t instance{kNone}, face{}, profile{kNone}; };
    const auto lamp = [&](const Lamp& l) {   // kinds: 0 point, 1 spot, 2 rectangle, 3 disc, 4 triangle
        const Float3 c = crossed(l.u, l.v);
        const float size = length(c), area = l.kind == 2U ? size : l.kind == 3U ? size * std::numbers::pi_v<float> : l.kind == 4U ? 0.5F * size : 0.0F;
        const Float3 n = l.kind >= 2U ? normalize(c) : l.n;
        const float bright = 0.2126F * l.light.x + 0.7152F * l.light.y + 0.0722F * l.light.z;
        const double weight = static_cast<double>(bright) * (l.kind >= 2U ? static_cast<double>(area) * std::numbers::pi * (l.both ? 2.0 : 1.0)
                                                             : l.kind == 1U ? 2.0 * std::numbers::pi * (1.0 - 0.5 * (l.inner + l.outer)) : 4.0 * std::numbers::pi);
        if (!(weight > 0.0)) return;
        total += weight;
        power.push_back(total);
        const std::array<EffectsRow, 7> r{row(l.p, l.kind | (l.both ? 16U : 0U)), row(l.u, area), row(l.v, 0.0F), row(n, static_cast<float>(weight)), row(l.light, l.instance),
                                          EffectsRow{bits(l.inner), bits(l.outer), l.profile, l.face}, EffectsRow{}};
        frameRows.insert(frameRows.end(), r.begin(), r.end());
        ++lightCount_;
    };
    std::uint32_t authored = 0U;
    // Always pack authored SceneLights so live_ibl_material_ps can shade arbitrary GPU emitters
    // even in fast raster mode (not only when options.rays is active).
    for (const SceneLight& l : environment.lights) {
        Lamp a;
        a.kind = l.kind == SceneLightKind::Quad ? 2U : l.kind == SceneLightKind::Disc ? 3U : l.kind == SceneLightKind::Spot ? 1U : 0U;
        a.p = l.positionMeters; a.u = l.edgeU; a.v = l.edgeV; a.n = normalize(l.direction);
        a.light = multiply(l.color, l.intensity * render::candle_light_multiplier(l, environment.lightingTimeSeconds));
        a.inner = std::cos(l.innerConeRadians); a.outer = std::cos(l.outerConeRadians); a.both = l.twoSided;
        if (l.iesProfile) { a.profile = static_cast<std::uint32_t>(profiles.size()); profiles.push_back(l.iesProfile->samples); }
        lamp(a);
    }
    authored = lightCount_;
    if (options.rays) {
        for (std::size_t i = 0; i < instances.size(); ++i) {
            const EffectsInstance& in = instances[i];
            if (!in.visible) continue;
            const std::vector<std::uint32_t>& recordMaterials = surfaceMaterials[i];
            std::vector<bool> glows(recordMaterials.size());
            bool any = false;
            for (std::size_t s = 0; s < glows.size(); ++s) {
                const VoxelMaterialDefinition& m = in.asset->materials[recordMaterials[s]];
                glows[s] = peak(emitted(m)) > 0.0F && m.blendMode == MaterialBlendMode::Opaque;
                any = any || glows[s];
            }
            if (!any) continue;
            const Tree& t = trees_.at(treeKeys[i]);
            for (std::size_t f = 0; f + 2U < t.triangles.size(); f += 3U) {
                const std::uint32_t meta = t.triangles[f][3];
                if ((meta >> 2U) >= glows.size() || !glows[meta >> 2U]) continue;
                const auto vec = [&](std::size_t k) { return Float3{std::bit_cast<float>(t.triangles[f + k][0]), std::bit_cast<float>(t.triangles[f + k][1]), std::bit_cast<float>(t.triangles[f + k][2])}; };
                const std::uint32_t materialIndex = recordMaterials[meta >> 2U];
                const bool flat = (meta & 1U) != 0U;
                Lamp a;
                a.kind = flat ? 2U : 4U;
                a.u = place(in.objectToWorld, vec(1U), 0.0F); a.v = place(in.objectToWorld, vec(2U), 0.0F);
                a.p = add(place(in.objectToWorld, vec(0U), 1.0F), flat ? multiply(add(a.u, a.v), 0.5F) : Float3{});
                a.light = emitted(in.asset->materials[materialIndex]);
                a.both = !flat;
                if (!flat && materialIndex < in.asset->materialBindings.size() && (in.asset->materialBindings[materialIndex].emissive.texture || in.asset->materialBindings[materialIndex].baseColor.texture)) {
                    a.instance = static_cast<std::uint32_t>(i); a.face = static_cast<std::uint32_t>(f / 3U);
                }
                lamp(a);
            }
        }
        for (std::size_t i = 0; i < lightCount_; ++i) {   // running share of the light, and each lamp's own share
            frameRows[lightsAt + i * 7U + 2U][3] = bits(static_cast<float>(power[i] / total));
            frameRows[lightsAt + i * 7U + 3U][3] = bits(static_cast<float>((power[i] - (i > 0U ? power[i - 1U] : 0.0)) / total));
        }
    }

    // Instances under one tree
    std::vector<EffectsRow> top;
    std::vector<std::uint32_t> order;
    if (options.rays) order = build_tree(bounds, top, 1U);
    if (top.empty()) top = {row({1, 1, 1}, 0U), row({-1, -1, -1}, 0U)};
    std::vector<std::uint32_t> place_of(instances.size());
    for (std::size_t k = 0; k < order.size(); ++k) place_of[order[k]] = static_cast<std::uint32_t>(k);
    for (std::size_t i = 0; i < lightCount_; ++i) if (std::uint32_t& at = frameRows[lightsAt + i * 7U + 4U][3]; at != kNone) at = place_of[at];
    for (const std::uint32_t id : order) {
        const auto& m = instances[id].objectToWorld;
        for (std::size_t r = 0; r < 3U; ++r) instanceRows.push_back(row(m[r], m[r + 4U], m[r + 8U], m[r + 12U]));
        const Tree& t = trees_.at(treeKeys[id]);
        const std::uint32_t at = placed_.at(mix(treeKeys[id], 1U));
        const auto triangles = static_cast<std::uint32_t>(at + t.nodes.size());
        instanceRows.push_back({at, triangles, static_cast<std::uint32_t>(triangles + t.triangles.size()), firstSurface_[id]});
        instanceRows.push_back({static_cast<std::uint32_t>(instances[id].objectId & 0xFFFFFFFFU), instances[id].visible ? 1U : 0U, (virtual_features() & VoxelPages) && instances[id].object ? 1U : 0U, 0U});
    }

    frameRows[1] = {marksAt, markCount, lightsAt, lightCount_};
    const std::uint32_t instancesAt = put(instanceRows), topAt = put(top);
    frameRows[2] = {instancesAt, static_cast<std::uint32_t>(order.size()), topAt, seeThrough ? 1U : 0U};
    std::vector<EffectsRow> curves;
    for (const auto& p : profiles) for (std::size_t i = 0; i < p.size(); i += 4U) curves.push_back(row(p[i], i + 1U < p.size() ? p[i + 1U] : 0.0F, i + 2U < p.size() ? p[i + 2U] : 0.0F, i + 3U < p.size() ? p[i + 3U] : 0.0F));
    const std::uint32_t caustic = options.caustics && causticTriangles_ > 0U ? placed_.at(causticKey_) : 0U;
    const std::uint32_t curvesAt = put(curves);
    frameRows[3] = {caustic, caustic != 0U ? static_cast<std::uint32_t>(caustic + causticRows_.size() - static_cast<std::size_t>(causticTriangles_) * 4U) : 0U, curvesAt, authored};
    frameRows[4] = row(options.cameraPosition, environment.displacementTraceDistanceMeters);
    frameRows[5] = row(options.footprintPerMeter, static_cast<float>(total), causticCell_, 0.0F);

    // Reuse the frame storage buffer so the ground pass needs no extra descriptors.
    if (view.ground && !view.ground->cells.empty()) {
        const auto& ground = *view.ground;
        const auto table = put(ground.table);
        const auto pages = put(ground.pages);
        const auto cells = put(ground.cells);
        const auto tiles = put(ground.tiles);
        frameRows[5][3] = static_cast<std::uint32_t>(frameRows.size());
        frameRows.push_back({table, pages, cells, tiles});
        frameRows.push_back(row(ground.blend,ground.seam.x,ground.seam.y,ground.seam.z));
        frameRows.push_back(row(ground.finish[0],ground.finish[1],ground.finish[2],ground.finish[3]));
    }

    // Keep the power CDF in its original order. Only actual area lights have
    // a ray intersection. Thread the preorder tree to avoid a second GPU stack.
    if (options.lampTree && options.rays) {
        std::vector<Box> boxes;
        std::vector<std::uint32_t> ids;
        for (unsigned i = 0; i < authored; ++i) {
            const auto* light = frameRows.data() + lightsAt + i * 7U;
            const unsigned kind = light[0][3] & 15U;
            if (kind < 2U) continue;
            const auto vec = [&](unsigned j) {
                return Float3{std::bit_cast<float>(light[j][0]), std::bit_cast<float>(light[j][1]), std::bit_cast<float>(light[j][2])};
            };
            Box box;
            const float radius = kind == 3U ? 1.0F : 0.5F;
            for (float u : {-radius, radius}) for (float v : {-radius, radius})
                box.add(add(vec(0), add(multiply(vec(1), u), multiply(vec(2), v))));
            const Float3 pad{0.0001F, 0.0001F, 0.0001F};
            box.low = subtract(box.low, pad);
            box.high = add(box.high, pad);
            boxes.push_back(box);
            ids.push_back(i);
        }
        std::vector<EffectsRow> nodes, refs;
        for (auto i : build_tree(boxes, nodes, 4U)) refs.push_back({ids[i], 0, 0, 0});
        const auto thread = [&](auto&& self, unsigned at, unsigned end) -> void {
            auto& a = nodes[2U * at][3];
            auto& b = nodes[2U * at + 1U][3];
            if (b & 0x80000000U) {
                const auto right = b & 0x7fffffffU;
                self(self, a, right);
                self(self, right, end);
                a = end;
                b = 0x80000000U;
            }
        };
        const auto count = static_cast<unsigned>(nodes.size()/2);
        if (count) thread(thread, 0U, count);
        const auto base = put(nodes), indices = put(refs);
        frameRows.push_back({base, count, indices, 0U});
    }

    const auto old = [&](const auto& e) { return e.second.used + 120U < call_; };
    std::erase_if(trees_, old);
    std::erase_if(poses_, old);
    std::erase_if(pictures_, old);
    std::erase_if(solids_, old);
    return true;
}

} // namespace dve::player
