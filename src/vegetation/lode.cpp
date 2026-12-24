#include "lode.hpp"

#include <algorithm>

namespace dve::vegetation {
bool Lode::take(std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, float width, float height, std::string* error) {
    const std::string name = settings.at("ore"); settings.erase("ore"); std::map<std::string, std::string> own; for (auto it = settings.begin(); it != settings.end();) { if (it->first.starts_with("ore_")) { own.emplace(it->first.substr(4), it->second); it = settings.erase(it); } else ++it; }
    salt_ = (seed * 911U + 67U) & 0xFFFFFU; wide_ = width; tall_ = height; std::string why; Dials& d = d_; d.rich = -1.0F; bool plain = !own.contains("gangue_color");
    const bool good = take_number(own, "width", d.width, 0.02F, 1.5F, &why) && take_number(own, "veins", d.veins, 0, 6, &why) && take_number(own, "dip", d.dip, -90, 90, &why) && take_number(own, "x", d.x, -0.45F, 0.45F, &why) && take_number(own, "y", d.y, 0.05F, 0.9F, &why) && take_number(own, "rich", d.rich, 0, 1, &why) && take_number(own, "hollows", d.hollows, 0, 1, &why) &&
        take_number(own, "relief", d.relief, 0, 3, &why) && take_number(own, "threads", d.threads, 0, 12, &why) && take_number(own, "scattered", d.scattered, 0, 3, &why) && take_number(own, "stain", d.stain, 0, 1, &why) && take_color(own, "gangue_color", d.gangue, &why);
    if (!good) { set_error(error, "ore_" + why); return false; }
    own.try_emplace("size", "0.30"); if (!ore_.start(name, own, film, seed, true, &why)) { const bool dial = why.find(" must ") != std::string::npos; set_error(error, (dial ? "ore_" : "") + why); return false; }
    if (d.rich < 0.0F) d.rich = std::clamp(0.12F + ore_.dials().ore, 0.42F, 0.85F);
    if (plain) d.gangue = mix(ore_.dials().pale, hex(0xE6E1D8), 0.5F);
    for (auto& [key, value] : own) settings.emplace("ore_" + key, value); // unknown: named to the user by their full name
    return true;
}
void Lode::place(const std::function<bool(Float3)>& solid) {
    const float a = d_.dip / 57.29578F; B_ = unit3({std::sin(a), std::cos(a), 0.20F}); A_ = unit3(cross3(B_, {0, 0, 1})); const float x = d_.x * wide_, y = d_.y * tall_; float z = 4.0F; while (z > -4.0F && !solid({x, y, z})) z -= 0.03F; Q_ = {x, y, z};
}
float Lode::vein(Float3 p) const noexcept {
    const Float3 v = p - Q_; if (const float far = std::abs(dot3(v, B_)) - 0.30F - 0.5F * std::floor(std::max(d_.veins, 1.0F) * 0.5F) * 0.95F - d_.width; far > 1.2F) return far - 0.2F; const float a = dot3(v, A_), bend = 0.34F * (clouds3(p * 0.75F, salt_ + 1U) - 0.5F) + 0.11F * (clouds3(p * 2.6F, salt_ + 3U) - 0.5F) + 0.022F * (noise3(p * 13.0F, salt_ + 5U) - 0.5F), b = dot3(v, B_) + bend; float best = 9.0F, first = 9.0F;
    const int n = static_cast<int>(d_.veins); for (int i = 0; i < n; ++i) { // the first is the widest; the others run beside it
        const float off = i == 0 ? 0.0F : (i % 2 != 0 ? 1.0F : -1.0F) * (0.55F + 0.45F * static_cast<float>(i / 2) + 0.35F * chance(salt_ + 11U + static_cast<std::uint32_t>(i))), lean = i == 0 ? 0.0F : 0.22F * (chance(salt_ + 21U + static_cast<std::uint32_t>(i)) - 0.5F);
        const float half = 0.5F * d_.width * (i == 0 ? 1.0F : 0.5F) * std::max(0.0F, 2.5F * clouds3(p * 1.15F + Float3{0, 0, 5.0F * static_cast<float>(i)}, salt_ + 7U) - 0.28F), d = std::abs(b - off - lean * a) - half; if (i == 0) first = d; best = std::min(best, d);
    }
    for (int i = 0; i < static_cast<int>(d_.threads) && n > 0; ++i) { // threads leave the vein and die out
        const std::uint32_t s = salt_ + 31U + 5U * static_cast<std::uint32_t>(i); const float turn = (0.45F + 0.75F * chance(s)) * (i % 2 == 0 ? 1.0F : -1.0F), from = (chance(s + 1U) - 0.5F) * 0.8F * std::max(wide_, tall_); const Float3 across = unit3(B_ * std::cos(turn) + A_ * std::sin(turn));
        const float reach = soft(1.15F, 0.10F, std::max(first, 0.0F)); if (reach < 0.03F) continue; const float d = std::abs(dot3(v - A_ * from, across) + 0.10F * (clouds3(p * 1.7F, s + 2U) - 0.5F) + 0.02F * (noise3(p * 9.0F, s + 3U) - 0.5F)) - 0.09F * d_.width * reach * std::max(0.0F, 2.2F * noise3(p * 1.4F, s + 4U) - 0.45F); best = std::min(best, d + 0.004F);
    }
    return best;
}
float Lode::ore(Float3 p) const noexcept { return 0.90F - 0.86F * d_.rich - clouds3(p * 5.5F, salt_ + 41U) - 0.24F * (clouds3(p * 24.0F, salt_ + 43U) - 0.5F) - 0.22F * (clouds3(Float3{dot3(p, A_) * 1.3F, dot3(p, B_) * 14.0F, p.z * 1.3F}, salt_ + 45U) - 0.5F); }
float Lode::hollow(Float3 p) const noexcept { const float at = 0.74F - 0.24F * d_.hollows; return d_.hollows <= 0.0F ? 0.0F : soft(at, at + 0.10F, clouds3(p * 3.4F, salt_ + 47U) + 0.08F * (noise3(p * 15.0F, salt_ + 49U) - 0.5F)); }
float Lode::lift(Float3 p, float edge) const noexcept {
    if (edge >= 0.0F || d_.relief <= 0.0F) return 0.0F; const float in = -edge, size = std::min(1.0F, d_.width / 0.16F), rim = soft(0.0F, 0.035F, in), deep = soft(0.012F, 0.065F, in);
    return d_.relief * size * (rim * (0.004F + 0.060F * (clouds3(p * 8.0F, salt_ + 51U) - 0.42F) + 0.018F * (noise3(p * 27.0F, salt_ + 53U) - 0.5F)) - 0.085F * deep * hollow(p));
}
float Lode::stain(Float3 p) const noexcept {
    if (d_.stain <= 0.0F) return 0.0F; const float edge = vein(p); if (edge > 0.9F) return 0.0F; const float n = clouds3(p * 4.0F, salt_ + 55U), beside = soft(0.30F, 0.02F, edge + 0.50F * (n - 0.45F)), fall = 0.12F + 0.55F * noise3({p.x * 11.0F, p.y * 0.4F, p.z * 7.0F}, salt_ + 57U), below = soft(0.05F, -0.02F, vein(p + Float3{0, fall, 0})) * soft(0.45F, 0.75F, noise3({p.x * 17.0F, p.y * 0.5F, p.z * 9.0F}, salt_ + 59U));
    return d_.stain * std::min(1.0F, beside + 0.8F * below);
}
PlantInside Lode::inside(Float3 p) const { const float n = noise3(p * 40.0F, salt_ + 61U); if (ore(p) < 0.0F) return {ore_.dials().metal * (0.72F + 0.28F * n), true, !ore_.pearly()}; return {d_.gangue * (0.62F + 0.38F * n), true}; }
} // namespace dve::vegetation
