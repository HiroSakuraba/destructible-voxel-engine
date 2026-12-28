#include "shadow_scene.hpp"

#include "foliage_pass.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

#include "dve/vegetation.hpp"

namespace dve::player {
namespace {
constexpr std::uint64_t kSettled = 45U; // calls after which something that moved counts as standing
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }
std::uint64_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
std::uint64_t stamp_of(const CookedPolygonAsset& a) noexcept { // the same place in memory may come to hold another shape
    std::uint64_t h = mix(mix(a.contentHash, a.deformation), a.indices.size()); const std::size_t step = std::max<std::size_t>(a.vertices.size() / 97U, 1U);
    for (std::size_t i = 0; i < a.vertices.size(); i += step) { const Float3 p = a.vertices[i].position; h = mix(mix(mix(h, bits(p.x)), bits(p.y)), bits(p.z)); }
    return h;
}
std::array<float, 12> rows_of(const std::array<float, 16>& columns) noexcept { std::array<float, 12> r{}; for (std::size_t i = 0; i < 3U; ++i) for (std::size_t j = 0; j < 4U; ++j) r[i * 4U + j] = columns[j * 4U + i]; return r; }
std::array<float, 12> rows_of(const vegetation::PlantInstance& i) noexcept {
    const float x = i.qx, y = i.qy, z = i.qz, w = i.qw, s = i.scale;
    return {s * (1 - 2 * (y * y + z * z)), s * 2 * (x * y - z * w), s * 2 * (x * z + y * w), i.x, s * 2 * (x * y + z * w), s * (1 - 2 * (x * x + z * z)), s * 2 * (y * z - x * w), i.y, s * 2 * (x * z - y * w), s * 2 * (y * z + x * w), s * (1 - 2 * (x * x + y * y)), i.z};
}
render::ShadowPicture picture_of(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height, float cutoff) {
    render::ShadowPicture p{width, height, {}}; const std::size_t n = static_cast<std::size_t>(width) * height; if (n == 0U || rgba.size() < n * 4U) return {};
    p.cover.resize(n); const float scale = 128.0F / std::max(255.0F * cutoff, 1.0F); bool holes = false; for (std::size_t i = 0; i < n; ++i) { p.cover[i] = static_cast<std::uint8_t>(std::min(static_cast<float>(rgba[4U * i + 3U]) * scale + 0.01F, 255.0F)); holes |= p.cover[i] < 128U; }
    return holes ? p : render::ShadowPicture{};
}
std::shared_ptr<const render::ShadowShape> kept(render::ShadowShape shape) { return render::finish_shadow_shape(shape) ? std::make_shared<const render::ShadowShape>(std::move(shape)) : nullptr; }
// A part of a mesh, with the corners that it uses
struct Taking {
    render::ShadowShape shape; std::vector<std::uint32_t> renamed; std::vector<std::uint32_t> pictureOf; bool holes{};
    explicit Taking(std::size_t corners) : renamed(corners, 0U) {}
    std::uint32_t corner(std::uint32_t i, Float3 p, std::array<float, 2> uv) { if (renamed[i] == 0U) { shape.corners.push_back(p); shape.uvs.push_back(uv); renamed[i] = static_cast<std::uint32_t>(shape.corners.size()); } return renamed[i] - 1U; }
    std::shared_ptr<const render::ShadowShape> done() { if (shape.pictures.empty()) { shape.uvs.clear(); shape.cut.clear(); } return kept(std::move(shape)); }
    // Which corner of the mesh each of its own is
    std::vector<std::uint32_t> from() const { std::vector<std::uint32_t> f(shape.corners.size()); for (std::uint32_t i = 0; i < renamed.size(); ++i) if (renamed[i] != 0U) f[renamed[i] - 1U] = i; return f; }
    std::shared_ptr<render::ShadowShape> bends() { if (shape.pictures.empty()) { shape.uvs.clear(); shape.cut.clear(); } return render::finish_bending_shape(shape) ? std::make_shared<render::ShadowShape>(std::move(shape)) : nullptr; }
};
} // namespace

std::uint64_t ShadowScene::place_key(const render::LivePolygonDraw& d) noexcept {
    std::uint64_t key = mix(reinterpret_cast<std::uintptr_t>(d.asset), stamp_of(*d.asset)); for (const float v : d.objectToWorld) key = mix(key, bits(v)); return key;
}
bool ShadowScene::still(const render::LivePolygonDraw& d) const {
    if (d.asset == nullptr) return false;
    const auto at = seen_.find(place_key(d)); return at != seen_.end() && (at->second.since <= 1U || at->second.since + kSettled <= call_);
}

std::shared_ptr<const render::ShadowShape> ShadowScene::next_pose(Bending::Part& part, const CookedPolygonAsset& a) {
    if (part.poses.empty()) return nullptr;
    auto free = std::find_if(part.poses.begin(), part.poses.end(), [](const auto& p) { return p.use_count() == 1; });
    if (free == part.poses.end()) { part.poses.push_back(std::make_shared<render::ShadowShape>(*part.poses.front())); free = part.poses.end() - 1; }
    render::ShadowShape& s = **free; for (std::size_t i = 0; i < part.from.size(); ++i) s.corners[i] = a.vertices[part.from[i]].position;
    return render::bend_shadow_shape(s) ? *free : nullptr;
}

std::vector<render::ShadowThing> ShadowScene::gather(const PlayerRenderView& view, std::span<const render::LivePolygonDraw> draws, std::size_t most, const ShadowLook* look) {
    ++call_; std::vector<render::ShadowThing> things;
    for (const auto& d : draws) {
        if (d.asset == nullptr || d.asset->vertices.empty() || d.instanceCount != 1U || (d.shadowOnly && !d.castsShadow)) continue;
        const auto& a = *d.asset; const std::uint64_t key = place_key(d); auto& seen = seen_[key]; if (seen.last == 0U || seen.last + 2U < call_) seen.since = call_; seen.last = call_;
        const auto [at, fresh] = shapes_.try_emplace(std::pair<const void*, std::uint64_t>{&a, stamp_of(a)}); at->second.used = call_;
        Bending* bends = nullptr; bool known = false;
        if (fresh && a.deformation != 0U && a.contentHash != 0U) {
            // A pose of an earlier frame is not asked for again
            std::erase_if(shapes_, [&, now = &at->second](const auto& s) { return s.first.first == &a && &s.second != now && s.second.used + 2U < call_; });
            bends = &bending_[{&a, mix(mix(a.contentHash, a.vertices.size()), a.indices.size())}]; known = bends->used != 0U; bends->used = call_;
            if (known) { at->second.solid = next_pose(bends->solid, a); at->second.leaves = next_pose(bends->leaves, a); }
        }
        if (fresh && !known) {
            Taking solid(a.vertices.size()), leaves(a.vertices.size());
            for (const auto& sub : a.submeshes) {
                const bool bound = sub.materialIndex < a.materialBindings.size(); const auto* binding = bound ? &a.materialBindings[sub.materialIndex] : nullptr; const bool both = bound && binding->doubleSided; Taking& to = both ? leaves : solid; to.shape.thin = both;
                std::uint8_t cut = 0U; bool second = false;
                if (sub.materialIndex < a.materials.size() && a.materials[sub.materialIndex].blendMode == MaterialBlendMode::Masked && bound && binding->baseColor.texture && *binding->baseColor.texture < a.textures.size() && to.shape.pictures.size() < 254U) {
                    const auto image = a.textures[*binding->baseColor.texture].imageIndex; second = binding->baseColor.texcoord == 1U;
                    if (image < a.images.size()) if (auto p = picture_of(a.images[image].rgba8, a.images[image].width, a.images[image].height, binding->alphaCutoff); !p.cover.empty()) { to.shape.pictures.push_back(std::move(p)); cut = static_cast<std::uint8_t>(to.shape.pictures.size()); }
                }
                for (std::uint32_t i = 0; i + 2U < sub.indexCount; i += 3U) {
                    for (std::uint32_t k = 0; k < 3U; ++k) { const std::uint32_t v = a.indices[sub.firstIndex + i + k]; const auto& c = a.vertices[v]; const Float2 uv = second ? c.texcoord1 : c.texcoord; to.shape.indices.push_back(to.corner(v, c.position, {uv.x, uv.y})); }
                    to.shape.cut.push_back(cut);
                }
            }
            if (bends != nullptr) {
                bends->solid.from = solid.from(); bends->leaves.from = leaves.from(); if (auto s = solid.bends()) bends->solid.poses.push_back(s); if (auto l = leaves.bends()) bends->leaves.poses.push_back(l);
                at->second.solid = bends->solid.poses.empty() ? nullptr : bends->solid.poses.front(); at->second.leaves = bends->leaves.poses.empty() ? nullptr : bends->leaves.poses.front();
            } else { at->second.solid = solid.done(); at->second.leaves = leaves.done(); }
        }
        const bool stands = seen.since <= 1U || seen.since + kSettled <= call_; const auto m = rows_of(d.objectToWorld);
        if (at->second.solid) things.push_back({at->second.solid, m, stands, d.castsShadow, !d.shadowOnly});
        if (at->second.leaves) things.push_back({at->second.leaves, m, stands, d.castsShadow, false});
    }
    if (view.vegetation != nullptr) for (const auto& group : view.vegetation->groups) {
        if (group.plant == nullptr || group.plant->levels.empty()) continue;
        const auto& plant = *group.plant; std::size_t l = 0; while (l + 1U < plant.levels.size() && plant.triangles(l) > most) ++l;
        const auto parts_of = [&](std::size_t n) -> const Parts& {
            const auto& level = plant.levels[n]; const auto [at, fresh] = shapes_.try_emplace(std::pair<const void*, std::uint64_t>{&plant, mix(n, level.vertices.size())}); at->second.used = call_;
            if (!fresh) return at->second;
            Taking solid(level.vertices.size()), leaves(level.vertices.size()); std::vector<std::uint8_t> cuts(plant.materials.size() + 1U, 255U);
            for (const auto& draw : level.draws) {
                const bool leaf = draw.material < plant.materials.size() && plant.materials[draw.material].leaf; Taking& to = leaf ? leaves : solid; to.shape.thin = leaf; std::uint8_t cut = 0U;
                if (leaf) {
                    if (cuts[draw.material] == 255U) { const auto& plain = plant.materials[draw.material].plain; cuts[draw.material] = 0U; if (auto p = picture_of(plain.color, plain.width, plain.height, 0.5F); !p.cover.empty() && to.shape.pictures.size() < 254U) { to.shape.pictures.push_back(std::move(p)); cuts[draw.material] = static_cast<std::uint8_t>(to.shape.pictures.size()); } }
                    cut = cuts[draw.material];
                }
                for (std::uint32_t i = 0; i + 2U < draw.indexCount; i += 3U) {
                    for (std::uint32_t k = 0; k < 3U; ++k) { const std::uint32_t v = level.indices[draw.firstIndex + i + k]; const auto& c = level.vertices[v]; to.shape.indices.push_back(to.corner(v, {c.x, c.y, c.z}, {c.u, c.v})); }
                    to.shape.cut.push_back(cut);
                }
            }
            at->second.solid = solid.done(); at->second.leaves = leaves.done();
            return at->second;
        };
        const auto drawn = look != nullptr ? drawn_levels(plant, view.vegetation->quality == vegetation::PlantQuality::Film, view.vegetation->detail) : std::vector<DrawnLevel>{}; const float tall = drawn_size(plant);
        for (const auto& i : group.instances) {
            std::size_t n = l;
            if (look != nullptr) {
                if (!group.castsShadow) continue;
                const float x = i.x - look->camera.x, y = i.y - look->camera.y, z = i.z - look->camera.z, size = std::max({plant.maximum.x - plant.minimum.x, plant.maximum.y - plant.minimum.y, plant.maximum.z - plant.minimum.z}) * i.scale;
                if (look->pixelsPerMeter * size < look->leastPixels * std::max(std::sqrt(x * x + y * y + z * z) - size, 0.01F)) continue;
                const float pixels = look->pixelsPerMeter * tall * i.scale / std::max(std::sqrt(x * x + y * y + z * z), 0.01F);
                n = drawn.back().level; for (const DrawnLevel& d : drawn) if (pixels >= d.smallest) { n = d.level; break; }
                n = std::max(n, l);
            }
            const Parts& parts = parts_of(n); const auto m = rows_of(i); if (parts.solid) things.push_back({parts.solid, m, true, group.castsShadow, true, true});
            if (parts.leaves && group.castsShadow) things.push_back({parts.leaves, m, true, true, false});
        }
    }
    std::erase_if(shapes_, [&](const auto& s) { return s.second.used + 600U < call_; }); std::erase_if(bending_, [&](const auto& b) { return b.second.used + 600U < call_; });
    if (seen_.size() > 2U * draws.size() + 4096U) std::erase_if(seen_, [&](const auto& s) { return s.second.last + 2U < call_; });
    return things;
}

} // namespace dve::player
