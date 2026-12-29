#include "stone_guest.hpp"

#include "produce.hpp"

namespace dve::vegetation {
std::vector<std::uint32_t> put_thing(PlantAsset& stone, const PlantAsset& thing, Float3 at, Float3 x, Float3 y, Float3 z, float big) {
    std::vector<std::uint32_t> to(thing.materials.size(), 0xFFFFFFFFU);
    for (std::size_t l = 0; l < stone.levels.size() && !thing.levels.empty(); ++l) {
        PlantLevel& level = stone.levels[l]; const PlantLevel& own = thing.levels[std::min(l, thing.levels.size() - 1U)]; const auto first = static_cast<std::uint32_t>(level.vertices.size());
        for (PlantVertex v : own.vertices) {
            const Float3 p = at + (x * v.x + y * v.y + z * v.z) * big, n = unpack_normal(v.normal); v.x = p.x; v.y = p.y; v.z = p.z; v.normal = pack_normal(unit3(x * n.x + y * n.y + z * n.z)); level.vertices.push_back(v); }
        for (auto d : own.draws) { if (to[d.material] == 0xFFFFFFFFU) { to[d.material] = static_cast<std::uint32_t>(stone.materials.size()); stone.materials.push_back(thing.materials[d.material]); }
            const auto start = static_cast<std::uint32_t>(level.indices.size()); for (std::uint32_t i = 0; i < d.indexCount; ++i) level.indices.push_back(first + own.indices[d.firstIndex + i]); d.firstIndex = start; d.material = to[d.material]; level.draws.push_back(d); }
    }
    return to;
}

bool StoneGuest::take(std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    const auto it = settings.find("inside"); if (it == settings.end()) return true;
    std::string name = it->second; settings.erase(it); std::map<std::string, std::string> own; if (name == "orange") name = "navel-orange"; if (name == "none") name.clear();
    for (auto k = settings.begin(); k != settings.end();) if (k->first.starts_with("inside_")) { own.emplace(k->first.substr(7), k->second); k = settings.erase(k); } else ++k;
    if (name.empty()) { if (!own.empty()) { set_error(error, "inside_" + own.begin()->first + " needs something inside, such as inside=navel-orange"); return false; } return true; }
    { const bool family = produce::is_produce(name); const produce::Kind* kind = family ? produce::find(name.substr(name.find(':') + 1U), name.front()) : produce::find(name); if (kind == nullptr) { set_error(error, "inside is a fruit, a vegetable or a nut, such as navel-orange, pomegranate or walnut; there is no '" + name + "'"); return false; } name = std::string(kind->family == 'f' ? "fruit:" : kind->family == 'v' ? "vegetable:" : "nut:") + name; }
    produce::Single one; if (!take_number(own, "size", size_, 0.2F, 1.0F, error) || !take_number(own, "out", out_, 0.0F, 1.0F, error) || !take_number(own, "room", room_, 0.0F, 0.4F, error) || !take_number(own, "tip", one.tip, 0.0F, 1.0F, error) || !take_number(own, "turn", one.turn, -1.0F, 1.0F, error)) return false;
    if (const auto k = own.find("cut"); k != own.end()) { sawn_ = k->second != "whole"; slab_ = k->second == "slice"; } own.try_emplace("leaves", "0"); own.try_emplace("map", film ? "4096" : "2048");
    PlantSpec spec; spec.species = name; spec.seed = seed; spec.quality = film ? PlantQuality::Film : PlantQuality::Game; auto thing = std::make_shared<PlantAsset>();
    if (!produce::grow(spec, own, *thing, Bends{}, error, &one)) return false;
    if (!own.empty()) { set_error(error, name + " inside the stone has no setting called '" + own.begin()->first + "'"); return false; }
    half_ = one.half; salt_ = seed * 523U + 9U; thing_ = std::move(thing); return true;
}

bool StoneGuest::fit(const geo::CrystalForm& stone, std::string* error) {
    using geo::Vec3; if (!here()) return true;
    z_ = geo::normalize3({0.18F, 0.42F, 0.89F}); x_ = geo::normalize3(geo::cross3({0, 1, 0}, z_)); y_ = geo::cross3(z_, x_); // where rough stones look at you from
    constexpr float kWall = 0.13F; float best = -1.0F; // the opal left behind it
    for (int i = -3; i <= 3; ++i) for (int j = -3; j <= 3; ++j) for (int k = -2; k <= 6; ++k) {
        const Vec3 c = x_ * (0.06F * static_cast<float>(i)) + y_ * (0.06F * static_cast<float>(j)) + z_ * (0.06F * static_cast<float>(k)); float most = 1.0e9F;
        for (const auto& f : stone) { const float front = geo::dot3(f.n, z_); if (front > 0.62F) continue; const Vec3 n{geo::dot3(f.n, x_) * half_.x, geo::dot3(f.n, y_) * half_.y, front * half_.z}; most = std::min(most, (f.d - geo::dot3(f.n, c) - kWall - room_) / std::max(geo::length3(n), 1.0e-6F)); }
        const float score = most * std::max({half_.x, half_.y, half_.z}) - 0.05F * geo::length3(c); if (score > best) { best = score; at_ = c; scale_ = most; }
    }
    if (best <= 0.05F) { set_error(error, "the stone has no room for something inside"); return false; }
    scale_ *= size_; e_ = {half_.x * scale_, half_.y * scale_, half_.z * scale_}; level_ = geo::dot3(at_, z_) + (slab_ ? 0.0F : sawn_ ? 0.0F : (1.0F - out_) * e_.z); return true;
}

float StoneGuest::hollow(geo::Vec3 q) const noexcept {
    const geo::Vec3 p = q - at_; const float a = e_.x + room_, b = e_.y + room_, c = e_.z + room_, x = geo::dot3(p, x_) / a, y = geo::dot3(p, y_) / b, z = slab_ ? 0.0F : geo::dot3(p, z_) / c, r = std::sqrt(x * x + y * y + z * z);
    const float slope = r > 1.0e-4F ? std::sqrt(x * x / (a * a) + y * y / (b * b) + z * z / (c * c)) / r : 1.0F / std::min({a, b, c}), wide = (1.0F - r) / std::max(slope, 1.0e-3F); if (wide < -0.2F) return wide;
    return wide + std::min(0.6F * room_, 0.03F) * 2.0F * geo::fbm_3d(q * 3.1F, 3, salt_ + 1U);
}
float StoneGuest::opened(geo::Vec3 q) const noexcept {
    const float off = geo::dot3(q, z_) - level_; if (slab_) return std::max(off, -off - e_.z); if (sawn_ || std::abs(off) > 0.5F) return off;
    // A break through opal is shell-shaped: smooth hollows that meet in ridges, with ripples round the blow
    const auto shell = [&](float size, std::uint32_t s) { return std::abs(geo::fbm_3d(q * size, 2, s)) * 2.0F; }; const geo::Vec3 p = q - at_; const float x = geo::dot3(p, x_), y = geo::dot3(p, y_), far = std::hypot(x - 0.9F, y - 0.7F);
    return 0.75F * (off + 0.20F * shell(1.3F, salt_ + 3U) + 0.07F * shell(3.4F, salt_ + 4U) + 0.006F * std::sin(far * 42.0F) * std::exp(-0.8F * far) - 0.06F);
}
void StoneGuest::bound(geo::CrystalForm& form) const { form.push_back({z_, level_ + (sawn_ ? 0.03F : 0.10F)}); if (slab_) form.push_back({z_ * -1.0F, e_.z - level_ + 0.03F}); }

void StoneGuest::put_in(PlantAsset& stone, Float3 middle, float unit) const {
    if (!here()) return; const auto as = [](geo::Vec3 a) { return Float3{a.x, a.y, a.z}; }; const Float3 x = as(x_), y = as(y_), z = as(z_), at = middle + as(at_) * unit; const float big = scale_ * unit;
    const std::vector<std::uint32_t> to = put_thing(stone, *thing_, at, x, y, z, big); if (!slab_) for (const std::uint32_t m : to) if (m != 0xFFFFFFFFU) stone.materials[m].scatter = {}; // no light comes from behind
    if (stone.inside) stone.inside = [rock = stone.inside, at, x, y, z, a = Float3{half_.x * big, half_.y * big, half_.z * big}, flesh = thing_->inside](Float3 p) {
        const Float3 q = p - at; const float u = dot3(q, x) / a.x, v = dot3(q, y) / a.y, w = dot3(q, z) / a.z; if (u * u + v * v + w * w > 1.03F) return rock(p); if (flesh) return flesh(q); PlantInside in; in.color = {0.70F, 0.30F, 0.05F}; return in; };
    if (slab_) for (std::size_t m = 0; m < to.size(); ++m) if (to[m] != 0xFFFFFFFFU) stone.materials[to[m]].depth *= big;
}
} // namespace dve::vegetation
