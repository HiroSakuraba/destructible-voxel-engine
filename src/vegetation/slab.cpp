#include "slab.hpp"

namespace dve::vegetation {
namespace { constexpr float kBeam = 0.12F; }

bool Slab::grow(const std::string& name, std::map<std::string, std::string>& s, bool film, std::uint32_t texels, std::uint32_t seed, std::string* error) {
    film_ = film; texels_ = texels; salt_ = seed * 389U + 7U; const auto num = [&](const char* k, float& v, float a, float b) { return take_number(s, k, v, a, b, error); };
    const auto word = [&](const char* k, char& to, std::initializer_list<std::pair<const char*, char>> all) { const auto it = s.find(k); if (it == s.end()) return true; for (const auto& [w, c] : all) if (it->second == w) { to = c; s.erase(it); return true; } std::string known; for (const auto& [w, c] : all) known += std::string(known.empty() ? "" : ", ") + w; set_error(error, std::string(k) + " must be one of " + known + ", not '" + it->second + "'"); return false; };
    float beams = -1; if (!num("width", W_, 0.05F, 12) || !num("tall", H_, 0.05F, 8) || !num("thick", T_, 0.005F, 4) || !num("lean", lean_, -30, 30) || !num("corner", corner_, 0, 1) || !num("shine", sheen_, 0, 1) || !num("beams", beams, 0, 1) || !word("finish", face_, {{"polished", 'p'}, {"honed", 'h'}, {"leathered", 'l'}, {"flamed", 'f'}, {"split", 's'}}) || !word("edges", edge_, {{"rough", 'r'}, {"sawn", 's'}, {"polished", 'p'}})) return false;
    beams_ = beams < 0 ? T_ < 0.12F : beams > 0; if (T_ >= 0.12F && !s.contains("lean") && lean_ == 4.0F) lean_ = 0; lift_ = beams_ ? kBeam * std::clamp(W_ / 2.5F, 0.3F, 1.0F) : 0.0F;
    // The map: the front, the back too if the slab is thick, then the four sides
    thickMap_ = T_ > 0.10F; strip_ = std::max(T_, 0.02F) + 0.004F; tallMap_ = H_ * (thickMap_ ? 2.0F : 1.0F) + strip_ * 3.0F; return stone_.grow(name, s, std::max(W_, H_), std::max(W_, tallMap_) / static_cast<float>(texels), seed, error);
}
float Slab::rough(Float3 p) const noexcept { if (face_ != 's') return 0; const float w = 0.4F * std::sqrt(std::min(W_, H_)); return std::min(0.35F * T_, 0.035F * w) * 2.0F * (clouds3(p * (2.6F / w), salt_ + 3U) - 0.5F) + 0.010F * w * (clouds3(p * (11.0F / w), salt_ + 7U) - 0.5F); }
float Slab::bite(float along, int side, float deep) const noexcept {
    const float part = static_cast<float>(side) * 17.3F; const Float3 q{along, part, deep}; if (edge_ != 'r') return 0.0012F * noise3(q * 90.0F, salt_ + 11U) * (edge_ == 's' ? 1.0F : 0.0F);
    const float s = std::min(1.0F, std::min(W_, H_) / 1.2F); if (side == 0) return s * 0.006F * noise3({along * 30.0F, part, deep * 30.0F}, salt_ + 13U);
    return s * (face_ == 's' ? std::clamp(T_ / 0.12F, 1.0F, 2.2F) : 1.0F) * (0.016F * clouds3({along * 5.0F / s, part, deep * 9.0F}, salt_ + 15U) + 0.030F * soft(0.62F, 0.82F, clouds3({along * 2.6F / s, part, deep * 3.0F}, salt_ + 17U)) + 0.007F * clouds3({along * 38.0F, part, deep * 38.0F}, salt_ + 19U));
}
Float3 Slab::at(float u, float v, float z) const noexcept {
    const float x = (u - 0.5F) * W_, y = v * H_; const float l = bite(y, 3, z), r = bite(y, 1, z), b = bite(x, 0, z); float t = bite(x, 2, z);
    if (corner_ > 0) { const float c = corner_ * 0.45F * std::min(W_, H_), from = (0.5F - u) * W_; if (from < c) t += (c - from) * (0.75F + 0.5F * clouds3({from * 6.0F, 3.0F, z * 6.0F}, salt_ + 23U)); }
    Float3 p{std::lerp(-0.5F * W_ + l, 0.5F * W_ - r, u), std::lerp(b, std::max(H_ - t, b + 0.02F), v), z}; if (face_ != 's' || edge_ != 'r') return p;
    // Split all round: the breaks run askew and jump from ledge to ledge. One push for faces and sides, so that they keep meeting
    const float L = std::min({W_, H_, 3.0F * T_}), most = std::min(0.20F * T_, 0.075F * L); const auto push = [&](std::uint32_t k) { const float n = clouds3(p * (1.5F / L) + Float3{0, 0, static_cast<float>(k)}, salt_ + 71U + 4U * k) * 7.0F, whole = std::floor(n); return ((whole + soft(0.0F, 0.30F, n - whole)) / 7.0F - 0.5F) * 2.4F + 0.35F * (clouds3(p * (7.0F / L), salt_ + 73U + 4U * k) - 0.5F); };
    const Float3 d{push(0U), push(1U), push(2U)}; p = p + d * most; p.y = std::max(p.y, 0.0F); return p;
}
Float3 Slab::place(Float3 p) const noexcept { const float a = -lean_ * kTurn / 360.0F, c = std::cos(a), s = std::sin(a); return {p.x, p.y * c - p.z * s + lift_ + 0.5F * T_ * std::abs(s), p.z * c + p.y * s - 0.5F * H_ * s}; }
Float3 Slab::back(Float3 p) const noexcept { const float a = lean_ * kTurn / 360.0F, c = std::cos(a), s = std::sin(a); p.y -= lift_ + 0.5F * T_ * std::abs(s); p.z -= 0.5F * H_ * s; return {p.x, p.y * c - p.z * s, p.z * c + p.y * s}; }

SurfaceTexel Slab::finish(const Granite::Look& l, Float3 p, bool cut) const noexcept {
    SurfaceTexel t; t.color = l.color; const char f = cut ? (edge_ == 'p' ? 'p' : edge_ == 's' ? 'h' : 's') : face_; const float fine = noise3(p * (1.0F / 0.0013F), salt_ + 31U), wide = clouds3(p * 6.0F, salt_ + 33U);
    if (f == 'p') { // wet and dark, the soft minerals a shade duller, hairline pits along the seams
        t.color = {l.color.x * (0.80F + 0.20F * l.color.x), l.color.y * (0.80F + 0.20F * l.color.y), l.color.z * (0.80F + 0.20F * l.color.z)}; t.roughness = std::lerp(0.38F, 0.035F + 0.30F * std::max(0.0F, l.rough - 0.08F), sheen_); t.height = 0.00012F * (wide - 0.5F) + std::min(0.0F, l.height) * 0.02F;
    } else if (f == 'h') { t.color = l.color * 1.05F + Float3{0.006F, 0.006F, 0.006F}; t.roughness = 0.42F + 0.5F * l.rough; t.height = 0.05F * l.height + 0.00004F * fine; if (cut) t.height += 0.00012F * std::sin(p.y * 900.0F + 3.0F * wide); }
    else if (f == 'l') { t.roughness = 0.22F + 0.6F * l.rough + 0.12F * fine; t.height = 0.55F * l.height + 0.0016F * (wide - 0.5F) + 0.0009F * (noise3(p * (1.0F / 0.012F), salt_ + 35U) - 0.5F); t.color = l.color * (0.90F + 0.10F * fine); }
    else if (f == 'f') { t.roughness = 0.86F; t.height = 1.1F * l.height + 0.0010F * (fine - 0.5F) + 0.0020F * (noise3(p * (1.0F / 0.007F), salt_ + 37U) - 0.5F); t.color = l.color * (0.94F + 0.22F * (fine - 0.5F)) + Float3{0.035F, 0.034F, 0.032F}; }
    else { t.roughness = 0.55F + 0.7F * l.rough; t.height = 1.3F * l.height + 0.0010F * (fine - 0.5F) + 0.006F * (clouds3(p * 38.0F, salt_ + 39U) - 0.5F); t.color = l.color * (0.98F + 0.20F * (fine - 0.5F)) + Float3{0.015F, 0.015F, 0.015F}; }
    return t;
}
std::vector<PlantMaterial> Slab::materials() const {
    const float half = 0.5F * T_; const auto look = [&](Float3 p, Float3 out) { return stone_.at({p.x, p.y - 0.5F * H_, p.z}, out); }; const auto paint = [&](float u, float v) {
        const float x = u * W_ - 0.5F * W_, y = v * tallMap_; if (y < H_) { const Float3 p{x, H_ - y, half}; return finish(look(p, {0, 0, 1}), p, false); } float rest = y - H_;
        if (thickMap_) { if (rest < H_) { const Float3 p{x, H_ - rest, -half}; return finish(look(p, {0, 0, -1}), p, false); } rest -= H_; }
        const float z = std::min(std::fmod(rest, strip_), T_) - half; if (rest < 2.0F * strip_) { const bool top = rest < strip_; const Float3 p{x, top ? H_ : 0.0F, z}; return finish(look(p, {0, top ? 1.0F : -1.0F, 0}), p, true); }
        const bool right = u > 0.5F; const Float3 p{right ? 0.5F * W_ : -0.5F * W_, (right ? u - 0.5F : u) * 2.0F * H_, z}; return finish(look(p, {right ? 1.0F : -1.0F, 0, 0}), p, true);
    };
    PlantMaterial m = paint_material(texels_, 0.004F, paint, W_, tallMap_); m.leaf = false; m.wax = face_ == 'p' ? sheen_ : face_ == 'l' ? 0.35F * sheen_ : 0.0F; m.soak = stone_.soak(); std::vector<PlantMaterial> all; all.push_back(std::move(m));
    PlantMaterial wood = paint_material(512U, 0.01F, [&](float u, float v) { SurfaceTexel t; const float ring = clouds3({u * 6.0F, v * 0.5F, 0.3F}, salt_ + 51U) * 9.0F, grain = std::abs(ring - std::floor(ring) - 0.5F) * 2.0F, hair = noise3({u * 140.0F, v * 5.0F, 0}, salt_ + 53U), dirt = clouds3({u * 3.0F, v * 9.0F, 4.0F}, salt_ + 55U); t.color = mix(hex(0xA8845A), hex(0x6E5236), 0.55F * grain + 0.25F * hair) * (0.55F + 0.55F * dirt); t.height = 0.0010F * hair + 0.0006F * grain; t.roughness = 0.85F; return t; }, 0.4F, 1.6F); wood.leaf = false; all.push_back(std::move(wood)); return all;
}

void Slab::build(Builder& b, int level) const {
    const float half = 0.5F * T_; const bool split = face_ == 's'; const float step = (split ? 0.012F : 0.03F) * (film_ ? 0.6F : 1.4F) * std::array<float, 4>{1.0F, 2.2F, 6.0F, 20.0F}[static_cast<std::size_t>(level)] * std::max(1.0F, std::max(W_, H_) / 4.0F); const auto many = [&](float length, float most) { return std::max(2, static_cast<int>(std::min(length / step, most))); };
    const float edge = 0.5F / static_cast<float>(texels_); const auto shade = [&](Float3 p) { const float s = 0.72F + 0.28F * soft(0.0F, 0.35F * H_, p.y); return pack_color({s, s, s}, 0.0F); };
    const int nu = many(W_, split ? 420.0F : 260.0F), nv = many(H_, split ? 420.0F : 260.0F); const float all = tallMap_; const Float3 middle = place({0, 0.5F * H_, 0});
    const auto sheet = [&](int n, int k, const auto& at0, const auto& uv, Float3 out) { const Float3 d0 = place(at0(0.6F, 0.5F)) - place(at0(0.4F, 0.5F)), d1 = place(at0(0.5F, 0.6F)) - place(at0(0.5F, 0.4F)); const Float3 way = place(out) - place({0, 0, 0}); Builder probe{1U}; probe.sheet(0U, 2, 2, 0U, [&](float u, float v) { return place(at0(u, v)); }, [](float, float) { return 0U; }); const auto& p = probe.parts[0]; const Float3 a{p.vertices[p.indices[0]].x, p.vertices[p.indices[0]].y, p.vertices[p.indices[0]].z}, c1{p.vertices[p.indices[1]].x, p.vertices[p.indices[1]].y, p.vertices[p.indices[1]].z}, c2{p.vertices[p.indices[2]].x, p.vertices[p.indices[2]].y, p.vertices[p.indices[2]].z}; const bool turn = dot3(cross3(c1 - a, c2 - a), way) < 0; (void)d0; (void)d1;
        b.sheet(0U, n, k, 0U, [&](float u, float v) { return place(at0(turn ? 1.0F - u : u, v)); }, [&](float u, float v) { return shade(at0(turn ? 1.0F - u : u, v)); }, [&](float u, float v) { return uv(at0(turn ? 1.0F - u : u, v)); }, true, 0.004F); };
    (void)middle; const auto across = [&](float x) { return std::clamp(x / W_ + 0.5F, edge, 1.0F - edge); };
    for (const float side : {1.0F, -1.0F}) { // the faces; a thin slab looks the same from behind
        const auto at0 = [&](float u, float v) { Float3 p = at(u, v, side * half); p.z += side * rough(p) * soft(0.0F, 0.08F, std::min({u, 1.0F - u, v, 1.0F - v})); return p; };
        const float shift = side < 0 && thickMap_ ? H_ : 0.0F; sheet(nu, nv, at0, [&, shift](Float3 p) { return std::array<float, 2>{across(p.x), std::clamp((H_ - p.y + shift) / all, edge + shift / all, (H_ + shift) / all - edge)}; }, {0, 0, side});
    }
    const float base = H_ * (thickMap_ ? 2.0F : 1.0F); const int deep = std::max(2, std::min(static_cast<int>(T_ / step), 80)); const auto bulge = [&](Float3 p) { return edge_ == 'r' ? 0.10F * std::min(T_, 0.05F) * (noise3(p * 60.0F, salt_ + 61U) - 0.3F) : 0.0F; };
    for (int i = 0; i < 4; ++i) { // bottom, right, top, left
        const Float3 out = i == 0 ? Float3{0, -1, 0} : i == 1 ? Float3{1, 0, 0} : i == 2 ? Float3{0, 1, 0} : Float3{-1, 0, 0}; const auto at0 = [&, i, out](float u, float v) { const float z = (v - 0.5F) * T_; const Float3 p = i == 0 ? at(u, 0, z) : i == 1 ? at(1, u, z) : i == 2 ? at(u, 1, z) : at(0, u, z); return p + out * (bulge(p) * 4.0F * v * (1.0F - v)); };
        const float row = base + (i == 2 ? 0.0F : i == 0 ? strip_ : 2.0F * strip_); sheet(i % 2 == 0 ? nu : nv, deep, at0, [&, i, row](Float3 p) { const float w = std::clamp((row + std::clamp(p.z + half, 0.0F, T_)) / all, row / all + edge, (row + T_) / all); if (i % 2 == 0) return std::array<float, 2>{across(p.x), w}; const float y = std::clamp(p.y / H_, 0.0F, 1.0F) * 0.5F; return std::array<float, 2>{std::clamp(y, edge, 0.5F - 2.0F * edge) + (i == 1 ? 0.5F : 0.0F), w}; }, out);
    }
    if (beams_ && level < 3) for (const float x : {-0.27F, 0.24F}) { // two beams below it
        const float w = lift_, L = std::min(1.0F, 0.5F * H_ + 0.2F), tilt = 0.06F * x; const Float3 c{x * W_, 0.5F * lift_, 0.02F}; const auto box = [&](float u, float v) { const float a = u * 4.0F; const int q = std::min(3, static_cast<int>(a)); const float f = a - static_cast<float>(q); const std::array<Float3, 5> ring{Float3{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}, {-1, -1, 0}}; const Float3 e = mix(ring[static_cast<std::size_t>(q)], ring[static_cast<std::size_t>(q) + 1U], f); const float z = (v - 0.5F) * L; return Float3{c.x + e.x * 0.5F * w + tilt * z, c.y + e.y * 0.5F * lift_, c.z + z}; };
        b.sheet(1U, 32, 8, 0U, box, [](float, float) { return pack_color({0.9F, 0.9F, 0.9F}, 0.0F); }, [](float u, float v) { return std::array<float, 2>{u, v}; }, false); for (const float z : {-0.5F, 0.5F}) b.sheet(1U, 2, 2, 0U, [&](float u, float v) { const float k = z > 0 ? u : 1.0F - u; return Float3{c.x + (k - 0.5F) * w + tilt * z * L, c.y + (v - 0.5F) * lift_, c.z + z * L}; }, [](float, float) { return pack_color({0.8F, 0.8F, 0.8F}, 0.0F); }, [](float u, float v) { return std::array<float, 2>{u * 0.25F, v * 0.06F}; });
    }
}
} // namespace dve::vegetation
