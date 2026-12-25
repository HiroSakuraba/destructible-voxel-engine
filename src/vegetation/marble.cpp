#include "marble.hpp"
#include "stone_noise.hpp"

namespace dve::vegetation {
using namespace stone_noise;
namespace {
using M = Granite::Mineral; using P = Marble::Piece; using V = Marble::Vein; using F = Marble::Mist;
const Marble::Recipe kMarbles[] = {
#include "marble_recipes.inl"
};
// The piece a point is in: metres to the nearest walls, corners rounded off. `inv`: one over the size along each axis
struct Crumb { float wall{9}, lay{}; std::uint32_t code{}, pair{}; Float3 off{}; };
Crumb crumb(Float3 p, std::uint32_t salt, Float3 inv, float round) noexcept {
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); std::array<Float3, 27> off; std::array<std::uint32_t, 27> code; std::size_t n = 0, best = 0; float least = 81;
    for (int dz = -1; dz <= 1; ++dz) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) { const int i = cx + dx, j = cy + dy, k = cz + dz; const std::uint32_t h = code3(i, j, k, salt); const auto part = [&](unsigned s) { return (static_cast<float>(h >> s & 1023U) / 1023.0F - 0.5F) * 0.96F + 0.5F; };
        off[n] = {p.x - static_cast<float>(i) - part(0U), p.y - static_cast<float>(j) - part(10U), p.z - static_cast<float>(k) - part(20U)}; code[n] = h; const float d = dot3(off[n], off[n]); if (d < least) { least = d; best = n; } ++n; }
    float a = 9, b = 9, lay = 0; std::size_t other = best; for (std::size_t i = 0; i < n; ++i) { if (i == best) continue; const Float3 w = off[best] - off[i], real{w.x * inv.x, w.y * inv.y, w.z * inv.z}; const float d = 0.5F * (dot3(off[i], off[i]) - least) / std::max(length3(real), 1.0e-5F); if (d < a) { b = a; a = d; other = i; lay = std::abs(real.y) / std::max(length3(real), 1.0e-5F); } else if (d < b) b = d; }
    Crumb c; const float k = std::max(round, 1.0e-6F), h = std::max(k - (b - a), 0.0F) / k; c.wall = a - 0.25F * h * h * k; c.lay = lay; c.code = code[best]; const std::uint32_t o = code[other]; c.pair = c.code < o ? c.code * 31U + o : o * 31U + c.code; c.off = off[best]; return c;
}
float least_smooth(float a, float b, float k) noexcept { const float h = std::max(k - std::abs(a - b), 0.0F) / std::max(k, 1.0e-6F); return std::min(a, b) - 0.25F * h * h * k; }
} // namespace

std::vector<std::string> Marble::names() { std::vector<std::string> n; for (const Recipe& r : kMarbles) n.emplace_back(r.name); return n; }
std::string Marble::says(const std::string& name) { for (const Recipe& r : kMarbles) if (name == r.name) return r.says; return {}; }
const Granite::Recipe* Marble::base(const std::string& name) { for (const Recipe& r : kMarbles) if (name == r.name) return &r.stone; return nullptr; }

bool Marble::grow(const std::string& name, std::map<std::string, std::string>& s, float scale, float texel, std::uint32_t salt, float veins, float veinWide, const Tone& tone, std::string* error) {
    for (const Recipe& r : kMarbles) if (name == r.name) r_ = r;
    salt_ = salt + 5000U; scale_ = scale; texel_ = texel; const auto num = [&](const char* k, float& v, float a, float b) { return take_number(s, k, v, a, b, error); };
    float gap = 1, size = 1, squeeze = 1, mists = 1, branch = 1, haze = 1, lines = 1;
    if (!num("broken", r_.broken, 0, 1) || !num("piece_size", size, 0.1F, 6) || !num("paste", gap, 0, 6) || !num("squeeze", squeeze, 0.2F, 5) || !num("rounded", r_.round, 0, 0.6F) || !num("ragged", r_.ragged, 0, 4) || !num("chips", r_.chips, 0, 1) || !num("seams", r_.seams, 0, 1) || !num("hearts", r_.hearts, 0, 1) || !num("halo", r_.halos, 0, 1) || !num("mist", mists, 0, 3) || !num("branches", branch, 0, 3) || !num("haze", haze, 0, 4) || !num("fine_cracks", lines, 0, 3)) return false;
    for (std::size_t i = 0; i < 3U; ++i) paste_[i] = tone(r_.paste[i]); seam_ = tone(r_.seam); halo_ = tone(r_.halo); heart_ = tone(r_.heart); float sum = 0; for (Piece& p : r_.pieces) { p.tone = tone(p.color); sum += p.share; } for (Piece& p : r_.pieces) p.share /= std::max(sum, 1.0e-3F);
    for (Vein& v : r_.veins) { v.tone = tone(v.color); v.tone2 = tone(v.second); v.edgeTone = tone(v.edge); v.hazeTone = tone(v.haze); v.wide *= scale * veinWide; v.apart *= scale; v.hazeWide *= scale * std::max(haze, 0.01F); v.share = std::min(1.0F, v.share * veins * (v.form == 'l' ? lines : 1.0F)); v.branch = std::min(1.0F, v.branch * branch); if (haze <= 0) v.haze = 0; if (v.share <= 0) v.form = 0; }
    for (Mist& m : r_.mists) { m.tone = tone(m.color); m.share = std::min(1.0F, m.share * mists); m.size *= scale; }
    for (const auto& [key, to] : {std::pair{"paste_color", &paste_[0]}, {"paste_color2", &paste_[1]}, {"piece_color", &r_.pieces[0].tone}, {"piece_color2", &r_.pieces[1].tone}, {"seam_color", &seam_}, {"heart_color", &heart_}, {"mist_color", &r_.mists[0].tone}}) if (s.contains(key) && !take_color(s, key, *to, error)) return false;
    r_.piece *= scale * size; r_.zone *= scale; r_.gap *= scale * gap; r_.shear = 1.0F + (r_.shear - 1.0F) * squeeze; r_.along = 1.0F + (r_.along - 1.0F) * squeeze; return true;
}
void Marble::ink(Float3 c) noexcept { for (Vein& v : r_.veins) { v.tone = c; v.tone2 = c * 0.7F; v.edgeTone = c * 0.5F; v.hazeTone = mix(v.hazeTone, c, 0.6F); } paste_[0] = c; paste_[1] = mix(paste_[1], c, 0.5F); }
void Marble::tune(const std::vector<Float3>& spots) {
    const auto measure = [&](const auto& f) { double m = 0, q = 0; for (const Float3& p : spots) { const double v = f(p); m += v; q += v * v; } const double n = static_cast<double>(std::max<std::size_t>(spots.size(), 1U)); m /= n; return Even{static_cast<float>(m), static_cast<float>(std::sqrt(std::max(q / n - m * m, 1.0e-10)))}; };
    zone_ = measure([&](Float3 f) { return cloud(f, r_.zone, r_.zoneAlong, salt_ + 11U); }); for (std::uint32_t i = 0; i < 3U; ++i) mist_[i] = measure([&](Float3 f) { return cloud(f, r_.mists[i].size, r_.mists[i].along, salt_ + 900U + i * 20U); });
}
float Marble::cloud(Float3 f, float size, float along, std::uint32_t salt) const noexcept { const Float3 q{f.x / (size * along), f.y / size, f.z / (size * along)}; return waves(q, salt, 3, 0.5F); }

// Breaks the stone again and again: the more a place was crushed, the oftener its pieces broke. Every crack stops at an older one
Marble::Bit Marble::bit(Float3 f) const noexcept {
    const auto crushed = [&](Float3 q) { return zone_(cloud(q, r_.zone, r_.zoneAlong, salt_ + 11U)); }; Bit b; const float here = crushed(f); b.open = soft(1.0F - r_.broken - 0.22F, 1.0F - r_.broken + 0.20F, here);
    float size = r_.piece, along = r_.along; std::uint32_t code = salt_ + 31U; const float J = r_.ragged;
    for (int l = 0; l < r_.steps && size > 3.0F * texel_; ++l) {
        const Float3 inv{1.0F / (size * along), 1.0F / size, 1.0F / (size * along)}; Float3 g{f.x * inv.x, f.y * inv.y, f.z * inv.z}; const std::uint32_t own = salt_ + 41U + static_cast<std::uint32_t>(l) * 17U;
        g = g + Float3{wave(g * 1.7F, own), wave(g * 1.7F, own + 1U), wave(g * 1.7F, own + 2U)} * (0.20F * J) + Float3{wave(g * 5.3F, own + 3U), wave(g * 5.3F, own + 4U), 0} * (0.055F * J) + Float3{wave(g * 17.0F, own + 5U), wave(g * 17.0F, own + 6U), 0} * (0.014F * J);
        const Crumb c = crumb(g, code & 0xFFFFFFU, inv, r_.round * size); const float key = chance(c.pair + 3U), thin = std::pow(size / r_.piece, 0.86F); const float gap = r_.gap * thin * b.open * (0.10F + 1.5F * key * key * key * key + 0.35F * key) + (l < 2 || b.open > 0.3F ? r_.seams * 0.0026F * scale_ * (key < 0.75F ? 0.6F + key : 0.0F) * (1.0F - 0.6F * b.open) : 0.0F);
        b.in = l == 0 ? c.wall - gap : least_smooth(b.in, c.wall - gap, 0.5F * r_.round * size); code = mix_bits(c.code + static_cast<std::uint32_t>(l) * 977U); if (l == 0) b.block = code; b.code = code; b.size = size; b.heart = length3(c.off);
        const Float3 middle{f.x - c.off.x * size * along, f.y - c.off.y * size, f.z - c.off.z * size * along}; const float worst = crushed(middle), go = soft(1.0F - r_.broken - 0.30F, 1.0F - r_.broken + 0.12F, worst) * (l == 0 ? 0.92F : 0.86F); if (chance(code + 7U) > go) break;
        size *= 0.34F + 0.26F * chance(code + 9U); along = std::lerp(r_.along, r_.shear, worst);
    }
    return b;
}

// Long walls between stretched cells make a vein that forks; smaller walls that start at it make its side veins
void Marble::tree(const Vein& v, Float3 f, std::uint32_t salt, float& d, float& wide) const noexcept {
    d = 9; wide = 0; float best = -9, parent = 9, strong = 0; const float A0 = v.apart; { const float a = v.turn * kTurn / 360.0F, c = std::cos(a), s = std::sin(a); f = {f.x * c + f.y * s, f.y * c - f.x * s, f.z}; }
    for (int l = 0; l < 3; ++l) {
        const float A = A0 * (l == 0 ? 1.0F : l == 1 ? 0.36F : 0.15F), along = l == 0 ? v.along : 1.0F + (v.along - 1.0F) * (l == 1 ? 0.45F : 0.25F), reach = l == 0 ? 1.0F : l == 1 ? 0.42F * A0 : 0.13F * A0; if (l > 0 && (v.branch <= 0 || parent > 4.0F * reach)) break; if (A < 4.0F * texel_) break;
        const Float3 inv{1.0F / (A * along), 1.0F / A, 1.0F / (A * along)}, g{f.x * inv.x, f.y * inv.y, f.z * inv.z}, u{f.x / A, f.y / A, f.z / A}; const std::uint32_t own = salt + static_cast<std::uint32_t>(l) * 13U;
        const Float3 bent = g + Float3{wave(g * 1.2F, own), wave(g * 1.2F, own + 1U), wave(g * 1.2F, own + 2U)} * 0.42F + Float3{wave(u * 2.6F, own + 3U) * inv.x, wave(u * 2.6F, own + 4U) * inv.y, 0} * (0.11F * A) + Float3{wave(u * 8.0F, own + 5U) * inv.x, wave(u * 8.0F, own + 6U) * inv.y, 0} * (0.035F * A) + Float3{wave(u * 27.0F, own + 7U) * inv.x, wave(u * 27.0F, own + 8U) * inv.y, 0} * (0.010F * A);
        const Crumb c = crumb(bent, own + 9U, inv, 0.0F); const float key = chance(c.pair + 1U), run = wave(g * 1.6F, own + 10U), swell = 0.55F + 0.45F * chance(c.pair + 2U) + v.knots * 1.8F * std::max(0.0F, wave(u * 2.2F, own + 11U)) * chance(c.pair + 4U) * 1.6F; float w = 0;
        if (l == 0) { w = key < v.share ? v.wide * swell * soft(-0.62F, 0.0F, run + 0.5F * (v.share - 0.5F)) * soft(0.30F, 0.75F, c.lay) : 0.0F; parent = w > 0.12F * v.wide ? c.wall : 9.0F; strong = w / v.wide; }
        else { const float left = std::exp(-parent / reach) * std::min(1.0F, 2.0F * strong); w = key < 0.35F + 0.6F * v.branch ? v.wide * (l == 1 ? 0.62F : 0.36F) * swell * left * soft(-0.4F, 0.1F, run) * std::min(1.0F, 0.3F + v.branch) : 0.0F; if (l == 1 && w > 0.06F * v.wide) { parent = std::min(parent, c.wall * 1.2F); } }
        if (w - c.wall > best) { best = w - c.wall; d = c.wall; wide = w; }
    }
}
// Cracks of one direction, each with its own tilt, bow, length and strength
void Marble::lines(const Vein& v, Float3 f, std::uint32_t salt, float& d, float& wide) const noexcept {
    d = 9; wide = 0; const float a = v.turn * kTurn / 360.0F, ca = std::cos(a), sa = std::sin(a), A = v.apart, L = A * v.along; float x = f.x * ca + f.y * sa, y = f.y * ca - f.x * sa + 0.25F * f.z; const Float3 q{x / A, y / A, f.z / A};
    y += A * (0.10F * wave(q * 0.9F, salt) + 0.045F * wave(q * 2.7F, salt + 1U) + 0.018F * wave(q * 8.0F, salt + 2U) + 0.007F * wave(q * 25.0F, salt + 3U)); x += 0.05F * A * wave(q * 3.0F, salt + 4U); const int iu = floor_int(x / L), iw = floor_int(y / A); float best = -9;
    for (int j = iw - 2; j <= iw + 2; ++j) for (int i = iu - 1; i <= iu + 1; ++i) { const std::uint32_t h = code3(i, j, 5, salt + 6U); if (chance(h + 1U) > v.share) continue; Rolls r{h}; const float cx = (static_cast<float>(i) + r()) * L, cy = (static_cast<float>(j) + r()) * A, len = L * r(0.35F, 1.0F), tilt = r(-1.0F, 1.0F) * std::min(0.30F, 1.2F / v.along), bow = r(-0.3F, 0.3F) * A / (L * L), power = r(); const float t = x - cx, e = std::abs(t) / len; if (e >= 1) continue;
        const float k = std::abs(y - cy - tilt * t - bow * t * t), w = v.wide * (0.45F + 0.8F * power * power) * (1.0F - e * e * e) * (0.75F + 1.1F * v.knots * std::max(-0.4F, wave({x * 3.0F / A, static_cast<float>(j), 0}, salt + 7U))); if (w - k > best) { best = w - k; d = k; wide = w; } }
}
void Marble::stroke(const Vein& v, Float3 f, Float3 p, std::uint32_t salt, float d, float wide, Granite::Look& look, bool broad) const {
    if (wide <= 0) return; const float strong = std::min(1.0F, wide / (0.5F * v.wide));
    if (v.haze != 0U && v.hazeWide > 0) { const float h = std::exp(-std::max(0.0F, d - wide) / v.hazeWide) * strong * std::clamp(0.45F + 1.1F * waves(p * (1.3F / v.hazeWide), salt + 51U, 3), 0.0F, 1.0F); look.color = mix(look.color, v.hazeTone, std::clamp(0.9F * h, 0.0F, 0.85F)); }
    const float G = std::max(0.0022F * std::sqrt(scale_), 1.5F * texel_); if (!broad) d += wave(p * (1.0F / G), salt + 53U) * std::min(1.0F * G, 0.8F * wide) + wave(p * (0.3F / G), salt + 54U) * std::min(1.8F * G, 0.5F * wide);
    const float edge = std::max(wide * (0.25F + 1.5F * v.melt), 0.6F * texel_), in = soft(wide + (0.5F + 0.8F * v.melt) * edge, wide - 0.5F * edge, d); if (in <= 0) return;
    const float ink = std::clamp(0.80F + 0.7F * wave(f * (1.0F / (0.12F * scale_)), salt + 55U) + 0.35F * wave(p * (1.0F / (0.018F * scale_)), salt + 56U), 0.25F, 1.0F), cover = in * std::min(1.0F, wide / (0.42F * texel_)) * std::lerp(ink, 1.0F, 0.75F * strong) * v.dark;
    const float streak = 0.5F + 0.9F * waves(Float3{f.x / (0.10F * scale_), f.y / (0.018F * scale_), f.z / (0.1F * scale_)}, salt + 57U, 2) + 0.5F * wave(p * (1.0F / (0.007F * scale_)), salt + 58U); Float3 c = mix(v.tone, v.tone2, std::clamp(streak, 0.0F, 1.0F));
    if (v.edge != 0U) c = mix(c, v.edgeTone, 0.95F * soft(0.58F, 0.92F, d / std::max(wide, 1.0e-5F) + 0.35F * wave(p * (1.0F / (0.02F * scale_)), salt + 59U)) + 0.8F * soft(0.22F, 0.08F, wide / v.wide) * (1.0F - soft(0.58F, 0.92F, d / std::max(wide, 1.0e-5F))));
    look.color = mix(look.color, c, std::clamp(cover, 0.0F, 1.0F)); look.rough = std::lerp(look.rough, 0.17F, cover); look.clear *= 1.0F - 0.8F * cover; look.height -= 0.0005F * cover;
}

void Marble::paint(Float3 f, Float3 p, Granite::Look& look, bool broad) const {
    const auto mists = [&] {
        for (std::uint32_t i = 0; i < 3U; ++i) if (const Mist& m = r_.mists[i]; m.share > 0) {
            const std::uint32_t salt = salt_ + 900U + i * 20U; const float here = mist_[i](cloud(f, m.size, m.along, salt)), body = soft(1.0F - m.share - 0.20F, 1.0F - m.share + 0.35F, here); if (body <= 0) continue; const float fine = waves(p * (1.0F / (0.055F * scale_)), salt + 5U, 4, 0.62F), tuft = broad ? 0.35F : soft(0.12F, 0.75F, fine + 0.35F * (here - 0.5F)); look.color = mix(look.color, m.tone, std::clamp(m.deep * body * std::lerp(0.75F + 0.35F * fine, 1.5F * tuft, m.speck), 0.0F, 0.95F));
        }
    };
    if (r_.broken <= 0 && r_.seams <= 0) mists();
    else {
        const Bit b = bit(f); const float mine = 0.75F * chance(b.block + 21U) + 0.25F * chance(b.code + 23U); float left = std::clamp((mine - 0.5F) * 1.12F + 0.5F, 0.0F, 0.999F); std::size_t at = 0; while (at < 4U && left > r_.pieces[at].share && r_.pieces[at + 1U].share > 0) left -= r_.pieces[at++].share; const Piece& piece = r_.pieces[at];
        if (piece.share > 0) { const float worked = std::max(b.open, piece.lines > 0 ? soft(0.02F, 0.2F, b.open) : 0.0F), l = 0.3F * look.color.x + 0.6F * look.color.y + 0.1F * look.color.z; const float own = std::clamp(l / 0.80F, 0.55F, 1.15F) * (0.95F + 0.08F * chance(b.code + 25U)); look.color = mix(look.color, piece.tone * own, std::clamp(0.25F + worked, 0.0F, 1.0F));
            if (piece.lines > 0) { const Float3 q = p * (1.0F / (0.055F * scale_)); const float n = std::min(std::abs(wave(q + Float3{wave(q * 2.0F, salt_ + 71U), wave(q * 2.0F, salt_ + 72U), 0} * 0.5F, salt_ + 73U)), 1.3F * std::abs(wave(q * 1.9F, salt_ + 74U))); look.color = mix(look.color, Float3{0.62F, 0.62F, 0.61F}, piece.lines * worked * soft(0.03F + 0.4F * texel_ / (0.055F * scale_), 0.0F, n) * soft(-0.15F, 0.2F, wave(q * 0.6F, salt_ + 75U))); } }
        mists();
        if (r_.hearts > 0 && b.size > 0.5F * r_.piece && b.in > 0 && chance(b.code + 27U) < r_.hearts) { const float reach = b.heart + 0.30F * waves(p * (3.0F / b.size), salt_ + 77U, 3); look.color = mix(look.color, heart_, 0.85F * soft(0.44F, 0.27F, reach) * soft(0.0F, 0.12F * b.size, b.in)); }
        if (r_.halos > 0 && b.in > 0) look.color = mix(look.color, halo_, r_.halos * b.open * std::exp(-b.in / (0.012F * scale_)) * std::clamp(0.6F + 1.2F * wave(p * (1.0F / (0.09F * scale_)), salt_ + 79U), 0.0F, 1.0F));
        const float e = std::max(0.0006F * scale_, 0.6F * texel_), in = soft(0.5F * e, -0.5F * e, b.in + (broad ? 0.0F : wave(p * (1.0F / std::max(0.0024F * scale_, 1.5F * texel_)), salt_ + 81U) * 0.0009F * scale_));
        if (in > 0) { // the paste: two or three colours in patches and streaks, with crushed crumbs in it
            const Float3 s{f.x / (0.16F * scale_), f.y / (0.016F * scale_), f.z / (0.16F * scale_)}; const float streak = waves(s, salt_ + 83U, 2), patch = waves(f * (1.0F / (0.34F * scale_)), salt_ + 85U, 3), other = waves(f * (1.0F / (0.42F * scale_)), salt_ + 89U, 3); Float3 c = paste_[0] * (0.85F + 0.5F * r_.pasteStreaks * streak);
            c = mix(c, paste_[1], soft(0.32F - r_.pastes[0], 0.78F - r_.pastes[0], patch + 0.35F * r_.pasteStreaks * streak)); c = mix(c, paste_[2], soft(0.34F - r_.pastes[1], 0.80F - r_.pastes[1], other + 0.25F * r_.pasteStreaks * streak));
            if (!broad) { const float g = 0.0035F * scale_; c = c * std::max(0.35F, 0.92F + 0.75F * waves(p * (1.0F / std::max(g, 1.5F * texel_)), salt_ + 97U, 2) + 0.55F * waves(Float3{f.x / (0.05F * scale_), f.y / (0.006F * scale_), f.z / (0.05F * scale_)}, salt_ + 98U, 2)); }
            if (r_.chips > 0 && b.in < -0.0012F * scale_) for (int i = 0; i < 2; ++i) { // crumbs, large and small, few of them clean
                const float size = (i == 0 ? 0.013F : 0.0055F) * scale_; if (size < 2.0F * texel_) break; const Float3 inv{1.0F / (size * 1.7F), 1.0F / size, 1.0F / (size * 1.7F)}; const std::uint32_t own = salt_ + 91U + static_cast<std::uint32_t>(i) * 1000U; Float3 g{f.x * inv.x, f.y * inv.y, f.z * inv.z}; g = g + Float3{wave(g * 1.3F, own), wave(g * 1.3F, own + 1U), 0} * 0.55F + Float3{wave(g * 4.0F, own + 2U), wave(g * 4.0F, own + 3U), 0} * 0.14F; const Crumb k = crumb(g, own + 4U, inv, 0.16F * size); const float clean = chance(k.code + 2U);
                if (chance(k.code + 1U) < r_.chips * (0.5F + 1.2F * soft(-0.3F, 0.4F, wave(f * (1.0F / (0.07F * scale_)), own + 5U)))) c = mix(c, mix(c, chance(k.code + 5U) < 0.7F ? r_.pieces[0].tone : halo_.x + halo_.y > 0.02F ? halo_ : r_.pieces[1].tone, 0.20F + 0.72F * clean * clean), soft(0.0F, std::max(0.10F * size, texel_), k.wall - size * (0.03F + 0.26F * chance(k.code + 3U)))); }
            const float calm = 1.0F - soft(0.03F, 0.13F, b.open); c = mix(c, seam_, calm); const float cover = in * std::lerp(1.0F, 0.75F * std::clamp(0.55F + 1.1F * wave(p * (1.0F / (0.10F * scale_)), salt_ + 95U), 0.1F, 1.0F), calm); look.color = mix(look.color, c, cover); look.rough = std::lerp(look.rough, 0.18F, cover); look.clear *= 1.0F - 0.8F * cover; look.height -= 0.0005F * cover;
        }
    }
    for (std::uint32_t i = 0; i < 4U; ++i) if (const Vein& v = r_.veins[i]; v.form != 0) { float d = 9, wide = 0; const std::uint32_t salt = salt_ + 1000U + i * 80U; if (v.form == 't') tree(v, f, salt, d, wide); else lines(v, f, salt, d, wide); stroke(v, f, p, salt, d, wide, look, broad); }
}
} // namespace dve::vegetation
