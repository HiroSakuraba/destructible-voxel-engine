#include "bark_birch.hpp"

namespace dve::vegetation {
namespace {
constexpr BirchLook kLooks[] = {
    // Silver birches: young and white, and an old one from a photo
    {"birch", .060F, .110F, .15F, .005F, 0, 0, 0, 0, .50F, .034F, .014F, .0005F, .16F, .040F, .0005F, .04F, .16F, .060F, 0, .40F, 0xD6D4CC, 0xC4BCAE, 0xD2B094, 0x6E6458, 0x2C2722, 0x6B4632, 0x857A68},
    {"old-birch", .120F, .250F, .66F, .014F, 0, 0, 0, 0, .55F, .042F, .016F, .0007F, .22F, .050F, .0008F, .06F, .0F, .05F, 0, 1.05F, 0xD3D3CF, 0xC0BEB4, 0xD0BCA4, 0x85796B, 0x2E2923, 0x7A4A34, 0x857A66},
    {"paper-birch", .034F, .110F, .045F, .003F, 0, 0, 0, 0, .50F, .060F, .012F, .0007F, .62F, .020F, .0015F, .22F, .16F, .045F, .45F, .10F, 0xC0C1C3, 0xA6A6A7, 0xB5A698, 0x4C463F, 0x221E1B, 0x7A5440, 0x35302C},
    {"gray-birch", 0, 0, 0, 0, 0, 0, 0, 0, .72F, .018F, .0080F, .0006F, .10F, .030F, .0004F, 0, .80F, .215F, 0, .80F, 0xDCDCD4, 0xBDBCB2, 0xC2B49C, 0x565043, 0x28241E, 0x5E4636, 0x625D51},
    // Yellow birches: satin and golden, shaggy, and old under level flakes
    {"golden-birch", 0, 0, 0, 0, 0, 0, 0, 0, .42F, .040F, .0150F, .0022F, .06F, .050F, .0004F, .06F, 0, 0, 1.0F, .30F, 0xAF9A74, 0xD4CDBB, 0xB98550, 0x857A66, 0x33261A, 0x8A4A1C, 0x8F8454},
    {"yellow-birch", 0, 0, 0, 0, 0, 0, 0, 0, .74F, .052F, .0100F, .0010F, .24F, .036F, .0006F, .46F, 0, 0, 1.2F, .35F, 0xBCA47C, 0xCDBD9C, 0xB8925E, 0x857A66, 0x33261A, 0x8A4A1C, 0x66523A},
    {"old-yellow-birch", 0, 0, 0, 0, 0, 0, 0, 0, .30F, .036F, .013F, .0010F, .74F, .014F, .0026F, .70F, 0, 0, 1.4F, .70F, 0x968D80, 0x7F776C, 0x94806C, 0x635B50, 0x231E19, 0x6A4634, 0x4E463A},
    {"black-birch", 0, 0, 0, 0, 0, 0, .0095F, .078F, .55F, .022F, .0075F, .0006F, .20F, .060F, .0006F, 0, 0, 0, 0, .25F, 0x90795C, 0x74614A, 0x7E5440, 0x6A5C4A, 0x1C1512, 0x66382A, 0x57493A},
    {"river-birch", 0, 0, 0, 0, .46F, .013F, 0, 0, .30F, .020F, .016F, .0004F, .42F, .080F, .0009F, .10F, 0, 0, 0, .30F, 0xC9B3A4, 0xCFC4B4, 0xC67C52, 0x857C6E, 0x2F2A25, 0xA8623E, 0x8A7460},
    // Aspens: a tall one full of eyes and flecks, a young one with level rings, an old one that breaks into furrows
    {"aspen", 0, 0, 0, 0, .15F, .007F, 0, 0, .10F, .030F, .020F, .0004F, 0, .05F, 0, 0, 0, 0, 0, .55F, 0xC4C6BC, 0xB2B5A6, 0xB9AE94, 0x3E3936, 0x171514, 0x5E4632, 0x77756A, .60F, .050F, 4.4F, .62F, .021F, .110F, .0006F, 0, 0},
    {"young-aspen", 0, 0, 0, 0, 0, 0, 0, 0, .12F, .020F, .018F, .0004F, 0, .05F, 0, 0, 0, 0, 0, .15F, 0xD9DBDC, 0xCACBCC, 0xC4B8A0, 0x5B524D, 0x24201E, 0x6E4A34, 0x8E8A84, .50F, .030F, 1.9F, .12F, .013F, .042F, .0011F, 0, 0},
    {"old-aspen", 0, 0, 0, 0, .17F, .013F, 0, 0, 0, .020F, .018F, .0004F, 0, .05F, 0, 0, 0, 0, 0, .10F, 0xA09380, 0x97948F, 0xA8957A, 0x7B746C, 0x231F1D, 0x5E4636, 0x8E8A84, 0, .030F, 0, 0, .01F, 0, 0, 1.0F, .80F}};
float around(float d) noexcept { return d - std::round(d); }
} // namespace

const BirchLook* birch_look(std::string_view name) noexcept { for (const BirchLook& k : kLooks) if (name == k.name) return &k; return nullptr; }

BirchSkin::BirchSkin(const BirchLook& look, float wide, float tall, float scale, float age, float shed, float depth, std::uint32_t salt) : skin(hex(look.skin)), skin2(hex(look.skin2)), fresh(hex(look.fresh)), corkDeep(hex(look.corkDeep)), k_(look), w_(wide), h_(tall), scale_(scale), depth_(scale * depth), s_(salt) {
    const float old = shed * (0.10F + 0.90F * age); k_.torn = std::min(1.0F, k_.torn * old); k_.crust = std::min(0.95F, k_.crust * old); k_.shag = std::min(0.95F, k_.shag * old); k_.sheets = std::min(0.90F, k_.sheets * old); k_.splits *= std::min(1.5F, old); k_.plates *= 0.15F + 0.85F * age; k_.furrows = std::min(0.95F, k_.furrows * old); k_.eyes = std::min(0.95F, k_.eyes * shed);
}

BirchSkin::Rift BirchSkin::rift(float u, float v) const noexcept {
    Rift best; if (k_.torn <= 0.0F) return best;
    // They stand in upright rows, some rows full and others empty, and run into each other end to end
    const int nx = across(k_.rift * 1.12F), ny = up(k_.riftTall * 0.74F); const float cw = w_ / static_cast<float>(nx), ch = h_ / static_cast<float>(ny);
    const float x = u * static_cast<float>(nx) + 0.55F * (tile_clouds(u, v, across(0.20F), up(0.24F), s_ + 1U) - 0.5F), y = v * static_cast<float>(ny); const int ix = floor_int(x), iy = floor_int(y);
    for (int b = -2; b <= 2; ++b) for (int a = -1; a <= 1; ++a) {
        const int i = ix + a, j = iy + b; const float row = tile_hash(i, 0, nx, 1, s_ + 2U); if (tile_hash(i, j, nx, ny, s_ + 3U) > k_.torn * (0.45F + 1.25F * row)) continue;
        const float size = 0.34F + 0.86F * std::pow(tile_hash(i, j, nx, ny, s_ + 4U), 1.2F), slim = 0.60F + 0.55F * tile_hash(i, j, nx, ny, s_ + 5U), dy = (y - static_cast<float>(j) - 0.5F - 0.6F * (tile_hash(i, j, nx, ny, s_ + 6U) - 0.5F)) * ch;
        const float dx = (x - static_cast<float>(i) - 0.5F - 0.42F * (tile_hash(i, j, nx, ny, s_ + 7U) - 0.5F)) * cw + 0.22F * dy * (tile_hash(i, j, nx, ny, s_ + 8U) - 0.5F), hw = 0.55F * cw * size * slim, hh = 0.86F * ch * size, waist = 1.15F * (tile_hash(i, j, nx, ny, s_ + 9U) - 0.5F), side = 0.45F + 1.10F * tile_hash(i, j, nx, ny, s_ + (dx > 0.0F ? 13U : 14U));
        const float t = dy / hh - waist, reach = t > 0.0F ? 1.0F - waist : 1.0F + waist, q = std::max(0.0F, 1.0F - std::abs(t) / reach); // widest at the waist, a point at both ends
        const float inside = std::min(hw * side * std::pow(q, 0.85F) - std::abs(dx), (reach - std::abs(t)) * hh * 0.6F); if (inside > best.inside) best = {inside, std::abs(dx)};
    }
    // Paper tears along level lines: the edge is a row of little steps
    const float step = tile_noise(u * static_cast<float>(across(0.030F)), v * static_cast<float>(up(0.0085F)), across(0.030F), up(0.0085F), s_ + 10U), tooth = tile_noise(u * static_cast<float>(across(0.005F)), v * static_cast<float>(up(0.0021F)), across(0.005F), up(0.0021F), s_ + 11U), bow = tile_clouds(u, v, across(0.035F), up(0.030F), s_ + 12U);
    best.inside += scale_ * ((0.0105F * (step - 0.5F) + 0.0030F * (tooth - 0.5F)) * soft(0.25F, 0.65F, bow) + 0.026F * (bow - 0.5F)); return best;
}
float BirchSkin::crust(float u, float v) const noexcept { // above 0: covered; about 1 well inside
    if (k_.crust <= 0.0F) return -1.0F; const float n = tile_clouds(u, v, across(0.13F), up(0.24F), s_ + 21U), step = tile_noise(u * static_cast<float>(across(0.020F)), v * static_cast<float>(up(0.006F)), across(0.020F), up(0.006F), s_ + 22U), bow = tile_clouds(u, v, across(0.040F), up(0.030F), s_ + 23U);
    return (n + 0.16F * (bow - 0.5F) + 0.06F * (step - 0.5F) - std::lerp(0.80F, 0.22F, k_.crust)) / 0.16F;
}
float BirchSkin::shag(float u, float v) const noexcept { // upright bands
    if (k_.shag <= 0.0F) return 0.0F; const float n = 0.62F * tile_noise(u * static_cast<float>(across(0.12F)), v * static_cast<float>(up(0.85F)), across(0.12F), up(0.85F), s_ + 31U) + 0.38F * tile_clouds(u, v, across(0.045F), up(0.10F), s_ + 32U), low = std::lerp(0.80F, 0.20F, k_.shag); return soft(low, low + 0.13F, n);
}
float BirchSkin::curls(float u, float v) const noexcept {
    float c = 0.05F + 0.9F * shag(u, v) + 0.25F * k_.sheets; if (k_.torn > 0.0F) { const float d = rift(u, v).inside / scale_; c = std::max(c * soft(0.0F, -0.004F, d), 0.55F * soft(-0.016F, -0.004F, d) * soft(0.002F, -0.003F, d)); }
    if (k_.crust > 0.0F) { const float d = crust(u, v); c = std::max(c * 0.5F, soft(-1.1F, -0.2F, d) * soft(0.9F, 0.2F, d)); } return std::min(c, 1.0F);
}

BirchSkin::Texel BirchSkin::at(float u, float v) const noexcept {
    const auto noise = [&](float a, float b, std::uint32_t q) { const int nx = across(a), ny = up(b); return tile_noise(u * static_cast<float>(nx), v * static_cast<float>(ny), nx, ny, s_ + q); };
    const auto clouds = [&](float a, float b, std::uint32_t q) { return tile_clouds(u, v, across(a), up(b), s_ + q); };
    const float speck = noise(0.0014F, 0.0014F, 41U), fine = noise(0.0040F, 0.0032F, 42U), mid = clouds(0.026F, 0.022F, 43U), large = clouds(0.17F, 0.24F, 44U), level = noise(0.080F, 0.0030F, 45U), band = clouds(0.30F, 0.045F, 46U);
    Texel t; float z = 0.0F, papery = 1.0F;

    // The paper: level streaks, paler and darker bands, a film on one side
    Float3 color = mix(skin, skin2, std::clamp(0.30F * soft(0.35F, 0.70F, band) + 0.75F * soft(0.46F, 0.68F, large) + 0.30F * (level - 0.5F), 0.0F, 1.0F)); color = color * (0.88F + 0.12F * level + 0.12F * mid + 0.05F * speck);
    z += scale_ * (0.0020F * (large - 0.5F) + 0.0016F * (mid - 0.5F) + 0.00025F * (level - 0.5F) + 0.00012F * (speck - 0.5F));

    // Sheets of it have torn off along level lines, two deep
    if (k_.sheets > 0.0F) for (int l = 0; l < 2; ++l) {
        const float tall = k_.sheetTall * (l == 0 ? 1.0F : 0.62F), wide = l == 0 ? 0.115F : 0.060F; const int nx = across(wide), ny = up(tall); const std::uint32_t q = s_ + 51U + 20U * static_cast<std::uint32_t>(l); const float ex = u * static_cast<float>(nx) + 0.30F * (mid - 0.5F) + 0.22F * (noise(0.012F, 0.0024F, 52U) - 0.5F), ey = v * static_cast<float>(ny) + 0.26F * (noise(0.030F, 0.030F, 53U) - 0.5F) + 0.14F * (fine - 0.5F);
        const Cells c = tile_cells(ex, ey, nx, ny, q, 0.9F); const float gone = c.code < k_.sheets * (0.40F + 1.2F * large) ? 1.0F : 0.0F, edge = soft(0.09F, 0.0F, c.second - c.first), own = tile_hash(static_cast<int>(c.code * 9973.0F), l, 9973, 9, q + 3U);
        z += k_.sheetThick * depth_ * (0.5F - gone + 0.9F * edge * (1.0F - gone) * own); color = mix(color, fresh, gone * (0.12F + 0.42F * own * own)); color = color * (1.0F - 0.42F * edge * (0.25F + 0.75F * gone) + 0.10F * (own - 0.5F));
    }

    // Pores: level lines of cork, long and short, a little proud of the paper
    float pore = 0.0F; for (int l = 0; l < 2; ++l) {
        const float reach = k_.poreLong * (l == 0 ? 1.0F : 0.42F), gap = k_.poreGap * (l == 0 ? 1.0F : 0.60F), share = k_.pores * (l == 0 ? 1.0F : 0.55F); const int nx = across(reach * 1.55F), ny = up(gap); const float cw = w_ / static_cast<float>(nx) / scale_, ch = h_ / static_cast<float>(ny) / scale_, x = u * static_cast<float>(nx), y = v * static_cast<float>(ny); const int ix = floor_int(x), iy = floor_int(y); const std::uint32_t q = s_ + 91U + 10U * static_cast<std::uint32_t>(l);
        for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
            const int i = ix + a, j = iy + b; if (tile_hash(i, j, nx, ny, q) > share * (0.55F + 0.9F * large)) continue; const float len = reach * (0.16F + 0.52F * std::pow(tile_hash(i, j, nx, ny, q + 1U), 1.4F)), dx = (x - static_cast<float>(i) - 0.5F - 0.5F * (tile_hash(i, j, nx, ny, q + 2U) - 0.5F)) * cw, thick = (0.00055F + 0.0006F * tile_hash(i, j, nx, ny, q + 3U)) * (1.0F + 420.0F * std::max(0.0F, k_.poreHigh - 0.0006F));
            const float dy = (y - static_cast<float>(j) - 0.5F - 0.8F * (tile_hash(i, j, nx, ny, q + 4U) - 0.5F)) * ch + 0.05F * dx * (tile_hash(i, j, nx, ny, q + 5U) - 0.5F) + 0.0011F * (noise(0.010F, 0.05F, 96U) - 0.5F); pore = std::max(pore, soft(thick * 1.5F, thick * 0.6F, std::abs(dy) + 0.0004F * (speck - 0.5F)) * soft(len, len * 0.80F, std::abs(dx)));
        }
    }
    z += pore * k_.poreHigh * depth_ * (0.75F + 0.5F * speck); color = mix(color, hex(k_.pore) * (0.65F + 0.6F * speck), 0.80F * pore);

    // Torn flakes: thousands of small pieces that stand off, some light, some in shadow
    if (const float g = shag(u, v); g > 0.0F) {
        const int nx = across(0.017F), ny = up(0.0085F); const Cells c = tile_cells(u * static_cast<float>(nx) + 1.1F * (mid - 0.5F), v * static_cast<float>(ny) + 1.6F * (mid - 0.5F) + 0.35F * (fine - 0.5F), nx, ny, s_ + 121U, 0.95F); const float gap = c.second - c.first, on = g * soft(0.25F, 0.45F, c.code + 0.35F * g), tone = tile_hash(static_cast<int>(c.code * 9973.0F), 3, 9973, 9, s_ + 122U);
        z += on * depth_ * (0.0034F * c.code * (0.5F + 0.5F * soft(0.45F, 0.10F, gap)) - 0.0022F * soft(0.10F, 0.0F, gap)); color = mix(color, mix(hex(k_.cork), mix(skin2, fresh, tone * tone), 0.25F + 0.75F * tone) * (0.62F + 0.62F * tone), 0.85F * on); color = mix(color, corkDeep * 1.4F, 0.80F * on * soft(0.13F, 0.02F, gap)); papery *= 1.0F - 0.6F * on;
    }

    // Long plates that lift along one side, the one beside them tucked under
    if (k_.plates > 0.0F) {
        const int nx = across(k_.plateWide), ny = up(k_.plateWide * 3.2F); const float sway = 1.25F * (tile_clouds(u, v, across(0.16F), up(0.30F), s_ + 131U) - 0.5F) + 0.34F * (tile_clouds(u, v, across(0.035F), up(0.050F), s_ + 132U) - 0.5F) + 0.06F * (fine - 0.5F), a = u * static_cast<float>(nx) + sway, saw = a - std::floor(a); const int i = floor_int(a);
        const auto lifts = [&](int of) { const float y = v * static_cast<float>(ny) + 7.0F * tile_hash(of, 5, nx, 9, s_ + 133U); return soft(0.24F, 0.46F, tile_noise(y, static_cast<float>(((of % nx) + nx) % nx) + 0.5F, ny, nx, s_ + 134U) + 0.16F * (noise(0.030F, 0.020F, 135U) - 0.5F)); };
        const float here = lifts(i), left = lifts(i - 1), lip = std::pow(saw, 5.0F) * here, under = soft(0.24F, 0.0F, saw + 0.16F * (mid - 0.5F)) * left, crack = std::max(soft(0.045F, 0.012F, saw) * left, soft(0.955F, 0.990F, saw) * here * 0.35F); // light falls on the lip, dark lies under it
        z += depth_ * (k_.plates * (lip - 0.45F * under) - 0.0045F * crack + 0.0016F * (noise(0.0075F, 0.024F, 136U) - 0.5F)); color = mix(color, hex(k_.warm) * (0.75F + 0.6F * fine), 0.62F * under * soft(0.30F, 0.55F, mid + 0.12F)); color = mix(color, corkDeep, 0.93F * crack); color = color * (1.0F + 0.16F * lip);
        // The skin between is finely cracked upright and has shed a few scales
        const float hair = soft(0.060F, 0.012F, std::abs(noise(0.012F, 0.070F, 137U) - 0.5F)) * soft(0.36F, 0.56F, clouds(0.07F, 0.09F, 138U)), scale0 = soft(0.60F, 0.63F, clouds(0.050F, 0.075F, 139U) + 0.07F * (noise(0.010F, 0.004F, 140U) - 0.5F)); z -= depth_ * (0.0012F * hair + 0.0016F * scale0); color = color * (1.0F - 0.45F * hair); color = mix(color, mix(hex(k_.warm), skin2, 0.60F), 0.24F * scale0); papery = 0.4F;
    }

    // Brows: where a limb stood the skin is black and grained, in a wide wedge with its point up
    if (k_.brows > 0.0F) {
        const int nx = across(k_.browWide * 2.3F), ny = up(k_.browWide * 2.6F); const float cw = w_ / static_cast<float>(nx) / scale_, ch = h_ / static_cast<float>(ny) / scale_, x = u * static_cast<float>(nx), y = v * static_cast<float>(ny); const int ix = floor_int(x), iy = floor_int(y); float dark = 0.0F, eye = 0.0F;
        for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
            const int i = ix + a, j = iy + b; if (tile_hash(i, j, nx, ny, s_ + 151U) > k_.brows) continue; const float size = k_.browWide * (0.50F + 0.70F * tile_hash(i, j, nx, ny, s_ + 152U)), dx = (x - static_cast<float>(i) - 0.5F - 0.35F * (tile_hash(i, j, nx, ny, s_ + 153U) - 0.5F)) * cw, down = (static_cast<float>(j) + 0.5F + 0.3F * (tile_hash(i, j, nx, ny, s_ + 154U) - 0.5F) - y) * ch, ex = std::abs(dx) / size + 0.20F * (mid - 0.5F), steep = 0.55F + 0.5F * tile_hash(i, j, nx, ny, s_ + 155U);
            const float below = down / size - steep * ex + 0.30F * (mid - 0.5F) + 0.08F * (fine - 0.5F), thick = 0.17F + 0.50F * std::max(0.0F, 1.0F - 1.35F * ex); dark = std::max(dark, soft(-0.07F, 0.09F, below) * soft(thick * 1.5F, thick * 0.55F, below) * soft(1.05F, 0.80F, ex)); eye = std::max(eye, soft(0.13F, 0.06F, std::sqrt(ex * ex + 2.2F * (down / size - 0.13F) * (down / size - 0.13F)))); }
        const float grain = soft(0.18F, 0.62F, dark + 0.80F * (0.5F * speck + 0.5F * noise(0.0030F, 0.0022F, 156U) - 0.5F)); color = mix(color, mix(hex(k_.cork), corkDeep, 0.35F + 0.5F * fine) * (0.6F + 0.7F * speck), 0.93F * grain); color = mix(color, corkDeep * 0.8F, 0.7F * eye); z += depth_ * (0.0016F * grain * (0.3F + speck) + 0.0040F * soft(0.0F, 0.5F, eye) - 0.0050F * soft(0.5F, 1.0F, eye)); papery *= 1.0F - 0.8F * grain;
    }

    // ---- Aspens ----
    if (k_.rings > 0.0F) { // fine level rings, all the way round, with a shadow under each
        const int ny = up(k_.rings); const float ch = h_ / static_cast<float>(ny) / scale_, y = v * static_cast<float>(ny) + 0.55F * (clouds(0.40F, 0.30F, 191U) - 0.5F); const int iy = floor_int(y); float ring = 0.0F, below = 0.0F;
        for (int b = -1; b <= 1; ++b) { const int j = iy + b; const float dy = (y - static_cast<float>(j) - 0.5F - 0.75F * (tile_hash(0, j, 1, ny, s_ + 192U) - 0.5F)) * ch + 0.0016F * (noise(0.018F, 0.20F, 193U) - 0.5F), here = soft(0.20F, 0.50F, tile_noise(u * static_cast<float>(across(0.11F)), static_cast<float>(((j % ny) + ny) % ny) + 0.5F, across(0.11F), ny, s_ + 194U) + 0.35F * tile_hash(1, j, 2, ny, s_ + 195U)); ring = std::max(ring, here * soft(0.0021F, 0.0004F, std::abs(dy))); below = std::max(below, here * soft(0.0008F, 0.0014F, -dy) * soft(0.0042F, 0.0016F, -dy)); }
        z += k_.ringHigh * depth_ * ring; color = color * (1.0F + 0.05F * ring); color = mix(color, hex(k_.pore), 0.34F * below);
        const float dot = soft(0.70F, 0.80F, noise(0.0030F, 0.0022F, 196U) + 0.10F * (speck - 0.5F)) * soft(0.45F, 0.70F, noise(0.05F, 0.0045F, 197U)); color = mix(color, hex(k_.pore) * 0.75F, 0.50F * dot); z += dot * 0.0003F * depth_;
    }
    if (k_.darts > 0.0F) { // rows of small dark darts under pale lips; where many stand above each other they run together into furrows
        const int nx = across(0.0165F), ny = up(0.0215F); const float cw = w_ / static_cast<float>(nx) / scale_, ch = h_ / static_cast<float>(ny) / scale_, x = u * static_cast<float>(nx) + 1.6F * (clouds(0.14F, 0.34F, 201U) - 0.5F), y = v * static_cast<float>(ny) + 2.2F * (clouds(0.16F, 0.12F, 202U) - 0.5F); const int ix = floor_int(x), iy = floor_int(y);
        const float many = 0.60F * tile_noise(u * static_cast<float>(across(0.20F)), v * static_cast<float>(up(1.1F)), across(0.20F), up(1.1F), s_ + 203U) + 0.40F * clouds(0.060F, 0.22F, 204U), low = std::lerp(0.86F, 0.30F, k_.furrows), join = soft(low, low + 0.20F, many); float dark = -1.0F, lip = 0.0F;
        for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
            const int i = ix + a, j = iy + b; const float row = tile_hash(0, j, 1, ny, s_ + 205U), column = tile_hash(i, 0, nx, 1, s_ + 206U); if (tile_hash(i, j, nx, ny, s_ + 207U) > k_.darts * (0.25F + 0.55F * row + 0.75F * join)) continue;
            const float size = 0.45F + 0.75F * tile_hash(i, j, nx, ny, s_ + 208U), own = join * soft(0.35F, 0.75F, column + 0.35F * join), hw = 0.0044F * size * (1.0F + 1.1F * own), hh = 0.0080F * size * (1.0F + 1.3F * own), dx = (x - static_cast<float>(i) - 0.5F - (0.95F - 0.45F * own) * (tile_hash(i, j, nx, ny, s_ + 209U) - 0.5F)) * cw + 0.0050F * (fine - 0.5F), dy = (y - static_cast<float>(j) - 0.5F - 0.62F * (tile_hash(i, j, nx, ny, s_ + 210U) - 0.5F)) * ch + 0.0030F * (mid - 0.5F);
            const float at = dy / hh, in = (1.0F - std::abs(at + 0.25F) / (at > -0.25F ? 1.25F : 0.75F)) * hw - std::abs(dx); dark = std::max(dark, in); const float over = dy - 0.55F * hh + 0.8F * std::abs(dx); lip = std::max(lip, soft(0.0035F, 0.0010F, std::abs(over)) * soft(hw + 0.0065F, hw, std::abs(dx))); }
        const float row = std::abs(y - std::floor(y) - 0.5F - 0.10F) * ch, line = soft(0.0022F, 0.0006F, row) * soft(0.40F, 0.62F, tile_noise(u * static_cast<float>(across(0.055F)), static_cast<float>(((iy % ny) + ny) % ny) + 0.5F, across(0.055F), ny, s_ + 211U)); lip = std::max(lip, 0.55F * line);
        // Furrows: ragged, wandering, broken by bridges, wider where the bark is oldest
        const int nf = across(0.062F); const float fx = u * static_cast<float>(nf) + 1.5F * (clouds(0.15F, 0.34F, 212U) - 0.5F) + 0.35F * (clouds(0.030F, 0.050F, 215U) - 0.5F), path = std::abs(around(fx)) * w_ / static_cast<float>(nf) / scale_; const int column = ((static_cast<int>(std::lround(fx)) % nf) + nf) % nf;
        const float open = tile_noise(v * static_cast<float>(up(0.17F)), static_cast<float>(column) + 0.5F, up(0.17F), nf, s_ + 213U), wide = 0.0135F * soft(0.35F, 0.95F, join) * soft(0.30F, 0.70F, open + 0.25F * join); const float split = wide > 0.0010F ? wide - path + 0.0075F * (noise(0.011F, 0.013F, 214U) - 0.5F) + 0.0040F * (fine - 0.5F) : -1.0F; dark = std::max(dark, split);
        const float pit = soft(-0.0003F, 0.0011F, dark); color = mix(color, mix(skin2 * 1.25F, Float3{0.62F, 0.62F, 0.60F}, 0.4F), 0.55F * lip * (1.0F - pit)); color = mix(color, skin2 * 0.80F, 0.45F * join); const float grit = noise(0.0032F, 0.0130F, 216U), inside = soft(0.0F, 0.0075F, split); color = mix(color, mix(corkDeep, hex(k_.cork), std::clamp(0.45F * fine + 0.75F * inside * grit, 0.0F, 1.0F)) * (0.8F + 0.4F * speck), 0.94F * pit); z += depth_ * (0.0019F * lip * (1.0F - pit) - (0.0024F + 0.0045F * join + 0.0050F * inside * (1.0F - 0.9F * grit)) * pit); papery *= 1.0F - 0.8F * pit;
    }
    if (k_.flecks > 0.0F) for (int l = 0; l < 3; ++l) { // rough black flecks, from specks to a thumb's width, longer across than up
        const float size = k_.fleckSize * (l == 0 ? 1.0F : l == 1 ? 0.48F : 0.22F), share = k_.flecks * (l == 0 ? 0.62F : l == 1 ? 1.0F : 1.1F); const int nx = across(size * 3.4F), ny = up(size * 2.6F); const std::uint32_t q = s_ + 221U + 10U * static_cast<std::uint32_t>(l); const float cw = w_ / static_cast<float>(nx) / scale_, ch = h_ / static_cast<float>(ny) / scale_, x = u * static_cast<float>(nx), y = v * static_cast<float>(ny); const int ix = floor_int(x), iy = floor_int(y); float d = 9.0F;
        for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) { const int i = ix + a, j = iy + b; if (tile_hash(i, j, nx, ny, q) > share * (0.10F + 1.5F * large * large)) continue; const float r = size * (0.22F + 0.48F * std::pow(tile_hash(i, j, nx, ny, q + 1U), 1.6F)), flat = 0.40F + 0.60F * tile_hash(i, j, nx, ny, q + 2U), dx = (x - static_cast<float>(i) - 0.5F - 0.6F * (tile_hash(i, j, nx, ny, q + 3U) - 0.5F)) * cw, dy = (y - static_cast<float>(j) - 0.5F - 0.6F * (tile_hash(i, j, nx, ny, q + 4U) - 0.5F)) * ch + 0.5F * dx * (tile_hash(i, j, nx, ny, q + 5U) - 0.5F); d = std::min(d, std::sqrt(dx * dx + dy * dy / (flat * flat)) / r); }
        const float on = soft(1.08F, 0.86F, d + (l == 2 ? 0.35F : 0.85F) * (0.6F * fine + 0.4F * noise(0.0075F, 0.0050F, 251U) - 0.5F)); if (on <= 0.0F) continue; color = mix(color, mix(corkDeep, hex(k_.cork), 0.75F * speck * fine + 0.18F * speck) * (0.8F + 0.5F * fine), 0.94F * on); z += depth_ * on * (l == 0 ? 0.0016F : 0.0008F) * (0.2F + 1.4F * fine); papery *= 1.0F - on;
    }
    if (k_.eyes > 0.0F) { // where a limb was: a knob in a dark ring, and a grained black brow that falls to both sides
        const int nx = across(k_.eyeSize * 6.5F), ny = up(k_.eyeSize * 6.5F); const float cw = w_ / static_cast<float>(nx) / scale_, ch = h_ / static_cast<float>(ny) / scale_, x = u * static_cast<float>(nx), y = v * static_cast<float>(ny); const int ix = floor_int(x), iy = floor_int(y); float black = 0.0F, knob = 0.0F, moat = 0.0F, fold = 0.0F, ridge = 0.0F;
        for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
            const int i = ix + a, j = iy + b; if (tile_hash(i, j, nx, ny, s_ + 261U) > k_.eyes) continue; const float size = k_.eyeSize * (0.32F + 0.62F * tile_hash(i, j, nx, ny, s_ + 262U)), dx = (x - static_cast<float>(i) - 0.5F - 0.4F * (tile_hash(i, j, nx, ny, s_ + 263U) - 0.5F)) * cw, dy = (y - static_cast<float>(j) - 0.5F - 0.4F * (tile_hash(i, j, nx, ny, s_ + 264U) - 0.5F)) * ch, ax = std::abs(dx) / size, e = std::sqrt(dx * dx + 1.35F * dy * dy) / size + 0.34F * (mid - 0.5F) + 0.16F * (fine - 0.5F);
            knob = std::max(knob, soft(0.52F, 0.36F, e)); moat = std::max(moat, soft(0.40F, 0.54F, e) * soft(0.78F, 0.62F, e)); black = std::max(black, soft(1.05F, 0.80F, e));
            const float far = k_.wings * (0.25F + 0.95F * tile_hash(i, j, nx, ny, s_ + (dx > 0.0F ? 265U : 266U))), slope = 0.35F + 0.60F * tile_hash(i, j, nx, ny, s_ + (dx > 0.0F ? 267U : 268U)), along = (ax - 0.25F) / std::max(far, 0.1F), brow = dy / size - 0.78F + slope * std::max(0.0F, ax - 0.35F) + 0.22F * (mid - 0.5F), thick = 0.30F * std::pow(std::max(0.0F, 1.0F - along), 0.7F);
            black = std::max(black, soft(thick + 0.10F, thick * 0.55F, std::abs(brow) + 0.42F * (0.5F * fine + 0.5F * noise(0.0024F, 0.0060F, 271U) - 0.45F)) * soft(1.0F, 0.90F, along)); // short upright hairs fray it
            const float under = -brow - 0.35F; if (under > 0.0F && along < 1.2F && e > 1.0F) fold = std::max(fold, soft(1.9F, 0.2F, under) * soft(1.2F, 0.7F, along) * (0.5F + 0.5F * std::cos(under * 13.0F + 3.0F * (mid - 0.5F)))); ridge = std::max(ridge, soft(1.9F, 0.9F, e)); }
        z += depth_ * (0.0035F * ridge + 0.0060F * knob * (0.6F + 0.8F * fine) - 0.0050F * moat + 0.0022F * black * (0.2F + fine) + 0.0006F * fold); color = color * (1.0F - 0.10F * fold); color = mix(color, mix(corkDeep, hex(k_.cork), 0.70F * speck * fine + 0.20F * speck) * (0.75F + 0.5F * fine), 0.94F * soft(0.25F, 0.75F, black)); color = mix(color, hex(k_.cork) * (0.75F + 0.8F * fine), 0.70F * knob); color = mix(color, corkDeep * 0.55F, 0.85F * moat); papery *= 1.0F - black;
    }

    // Upright cracks with rough grey lips and orange wood-side bark inside
    if (k_.splits > 0.0F) {
        const int many = std::max(1, static_cast<int>(std::lround(k_.splits * w_ / (0.9F * scale_)))); float best = 9.0F; for (int i = 0; i < many; ++i) { const float where = (static_cast<float>(i) + 0.7F * tile_hash(i, 1, many, 9, s_ + 161U)) / static_cast<float>(many) + scale_ / w_ * (0.110F * (tile_noise(v * static_cast<float>(up(0.45F)), static_cast<float>(i) + 0.5F, up(0.45F), many, s_ + 162U) - 0.5F) + 0.026F * (tile_noise(v * static_cast<float>(up(0.085F)), static_cast<float>(i) + 0.5F, up(0.085F), many, s_ + 165U) - 0.5F)); best = std::min(best, std::abs(around(u - where)) * w_ / scale_); }
        const float open = soft(0.36F, 0.56F, noise(9.0F, 0.26F, 163U) + 0.12F * (noise(9.0F, 0.02F, 164U) - 0.5F)), d = best + 0.007F * (mid - 0.5F) + 0.0025F * (fine - 0.5F), lips = soft(0.021F, 0.010F, d) * soft(0.02F, 0.35F, open + 0.25F * mid - 0.1F), gash = soft(0.0052F, 0.0028F, d) * open;
        z += depth_ * (lips * (0.0045F + 0.0050F * (mid - 0.5F) + 0.0022F * (fine - 0.5F)) - 0.0110F * gash); color = mix(color, mix(hex(k_.cork), corkDeep, 0.65F * soft(0.62F, 0.35F, mid + 0.25F * (fine - 0.5F))) * (0.75F + 0.5F * speck), 0.86F * lips); color = mix(color, mix(hex(k_.warm), corkDeep, soft(0.0030F, 0.0008F, d)) * (0.8F + 0.4F * fine), 0.95F * gash); papery *= 1.0F - lips;
    }

    // Diamonds: the paper ends in a ragged edge; behind it lies old cork, chunky and grooved, that stands out further than the paper does
    if (k_.torn > 0.0F) {
        const Rift r = rift(u, v); const float d = r.inside / scale_, open = soft(-0.0006F, 0.0008F, d); const float rim = soft(-0.0065F, -0.0008F, d) * (1.0F - open);
        z += depth_ * 0.0022F * rim; color = mix(color, fresh * 0.95F, 0.55F * soft(-0.0028F, -0.0006F, d) * (1.0F - open)); color = color * (1.0F + 0.05F * rim);
        if (open > 0.0F) {
            const int nx = across(0.0125F), ny = up(0.0185F); const Cells c = tile_cells(u * static_cast<float>(nx) + 1.1F * (mid - 0.5F) + 0.35F * (fine - 0.5F), v * static_cast<float>(ny) + 0.9F * (mid - 0.5F) + 0.40F * (fine - 0.5F), nx, ny, s_ + 171U, 0.95F); const float groove = soft(0.24F, 0.02F, c.second - c.first), seam = soft(0.0070F, 0.0012F, r.middle / scale_ + 0.007F * (mid - 0.5F) + 0.003F * (fine - 0.5F)) * soft(0.004F, 0.014F, d), gap = soft(0.0060F, 0.0F, d), chunk = 0.65F * c.code + 0.35F * mid;
            const float high = -0.0035F - 0.0055F * gap + k_.bulge * soft(0.0F, 0.030F, d) * (0.65F + 0.7F * large) + 0.0060F * (chunk - 0.5F) + 0.0028F * (fine - 0.5F) + 0.0012F * (speck - 0.5F) - 0.0030F * groove - 0.0075F * seam + 0.0040F * (noise(0.0075F, 0.030F, 172U) - 0.5F);
            Float3 cork = mix(hex(k_.cork), hex(k_.cork) * 0.68F, soft(0.35F, 0.75F, 0.5F * c.code + 0.5F * mid)) * (0.74F + 0.40F * fine + 0.32F * speck); cork = mix(cork, corkDeep, std::clamp(0.42F * groove * soft(0.30F, 0.60F, fine + 0.3F * c.code) + 0.60F * gap, 0.0F, 0.90F)); cork = mix(cork, mix(hex(k_.warm), corkDeep, 0.35F + 0.45F * fine), 0.62F * seam);
            z = std::lerp(z, depth_ * high, open); color = mix(color, cork, open); papery *= 1.0F - open; t.cork = open;
        }
    }

    // Crust: thick scales in layers, their undersides orange where they break
    if (k_.crust > 0.0F) if (const float c0 = crust(u, v); c0 > -0.6F) {
        const float on = soft(-0.02F, 0.05F, c0), rim = soft(-0.55F, -0.02F, c0) * (1.0F - on); color = mix(color, hex(k_.warm) * (0.9F + 0.3F * fine), 0.72F * rim * soft(0.35F, 0.60F, mid + 0.1F)); z -= depth_ * 0.0010F * rim;
        if (on > 0.0F) {
            const int nx = across(0.034F), ny = up(0.021F); const Cells c = tile_cells(u * static_cast<float>(nx) + 0.9F * (mid - 0.5F) + 0.30F * (fine - 0.5F), v * static_cast<float>(ny) + 0.8F * (mid - 0.5F) + 0.30F * (fine - 0.5F), nx, ny, s_ + 181U, 0.95F); const float gap = c.second - c.first, groove = soft(0.13F, 0.01F, gap), edge = soft(0.40F, 0.12F, gap), in = std::min(1.0F, 0.35F + 0.65F * soft(0.0F, 1.1F, c0));
            const float high = k_.crustHigh * in * (0.45F + 0.75F * c.code) + 0.0022F * edge - 0.0050F * groove + 0.0026F * (fine - 0.5F) + 0.0010F * (speck - 0.5F); Float3 scale = mix(hex(k_.cork), hex(k_.cork) * 0.55F, soft(0.30F, 0.80F, 0.55F * c.code + 0.45F * large)) * (0.74F + 0.34F * fine + 0.26F * speck); scale = mix(scale, hex(k_.warm), 0.55F * soft(0.80F, 0.90F, tile_hash(static_cast<int>(c.code * 9973.0F), 5, 9973, 9, s_ + 182U))); scale = mix(scale, corkDeep, 0.88F * groove);
            z = std::lerp(z, depth_ * high, on); color = mix(color, scale, on); papery *= 1.0F - on; t.cork = std::max(t.cork, on);
        }
    }

    const float damp = k_.film * std::clamp(0.42F + 0.62F * std::sin(kTurn * u + 0.8F) + 0.9F * (large - 0.5F), 0.0F, 1.0F); color = mix(color, Float3{color.x * 0.60F, color.y * 0.60F, color.z * 0.42F}, std::min(1.0F, 0.85F * damp * (0.65F + 0.6F * mid)) * (0.35F + 0.65F * papery)); // a green-grey film
    t.color = color; t.height = z; return t;
}
} // namespace dve::vegetation
