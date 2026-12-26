// Ground as a thing of its own: `soil:NAME`. One height map holds the earth; clods, stones, twigs, straw and leaves are
// dropped on it one after another, the large ones first, and each comes to rest where it finds room.
#include "earth.hpp"

#include "dve/geology/mineral_specimens.hpp"

#include <mutex>
#include <numeric>
#include <unordered_map>

namespace dve::vegetation {
namespace {
constexpr std::uint32_t kEarth = 0U, kClod = 1U, kCoat = 2U, kStraw = 3U, kGuests = 4U;
constexpr float kClodTile = 0.32F;
struct Kind {
    const char* name; std::uint32_t color, color2; float clay, sand, humus;
    float bumps, crumbs, crumbSize, crust, clods, clodSize, round;
    float pebbles, pebbleSize, stones, stoneSize; const char* kinds;
    float twigs, straw, roots, leaves, chips, mix, wet, dried, buried{0.30F}, dust{0.30F}, bedrock{};
};
constexpr Kind K[]{
    {"red-clay", 0xA0452B, 0xAE5A38, .8F, .15F, 0, .05F, .85F, .010F, .30F, .95F, .13F, 0.4F, .005F, .012F, 0, .06F, "quartz-pebble", 0, .10F, 0, .12F, 0, .15F, 0, 0},
    {"orange-subsoil", 0xB4765A, 0xA06048, .55F, .35F, .02F, .04F, 1, 0.01F, 0, 0.6F, 0.045F, .6F, .02F, .016F, .012F, .05F, "sandstone", .02F, .04F, 0, 0, 0.02F, .2F, 0, 0, 0.4F, 0.5F},
    {"sandy-soil", 0xC19A64, 0xB1864D, .1F, .9F, .02F, .035F, 0.75F, 0.0028F, 0.05F, 0.02F, .03F, .7F, 0.05F, .012F, 0.003F, .03F, "river,granite,quartzite", 0, .01F, 0, 0, 0, .15F, 0, 0},
    {"builders-sand", 0xBC8554, 0xAA7241, .25F, .8F, 0, 0.15F, 0.8F, 0.008F, 0.25F, 0.25F, .05F, 0.35F, 0.003F, .012F, 0, .04F, "river", 0, 0, 0, 0, 0, .15F, .12F, 0},
    {"mixed-fill", 0x95694D, 0x665559, .6F, .25F, .1F, .06F, 1, 0.012F, 0.05F, 0.95F, .11F, .4F, 0.01F, .016F, .01F, .05F, "limestone", .01F, .35F, .05F, .02F, .02F, 0.4F, 0, 0},
    {"topsoil", 0x6E5540, 0x574232, .3F, .4F, .45F, .035F, 1, 0.008F, 0, 0.3F, .035F, .75F, .015F, .012F, .004F, .04F, "limestone", .03F, .10F, .06F, .02F, 0.12F, .2F, 0, 0},
    {"garden-loam", 0x82644A, 0x674D3A, .4F, .45F, .2F, .025F, 1, 0.008F, 0.02F, 0.3F, .04F, .7F, .03F, .014F, .006F, .045F, "sandstone", .01F, .05F, .02F, 0, 0.01F, .2F, 0, 0},
    {"dark-humus", 0x5A5C5C, 0x655C56, .25F, .35F, .8F, .04F, 1, .006F, 0, 0.95F, 0.026F, .7F, 0.02F, .013F, 0.008F, 0.035F, "limestone,chalk", .04F, .05F, .20F, .03F, 0.05F, .3F, 0.04F, 0},
    {"stony-ground", 0x684F38, 0x7A6149, .45F, .3F, .2F, .035F, 1, .007F, 0.05F, .10F, .05F, .5F, 0.35F, .02F, 0.34F, 0.055F, "limestone,slate,sandstone,limestone,granite,schist", .03F, 0.35F, .05F, .01F, 0, .25F, .1F, 0, 0.45F, 0.6F},
    {"gravelly-soil", 0x5E5450, 0x74685C, .4F, .35F, .15F, .05F, 1, .009F, 0, 0.35F, .05F, .5F, 0.7F, 0.017F, 0.03F, .05F, "limestone,quartzite,sandstone", .02F, .05F, .02F, .02F, .03F, .25F, 0, 0, 0.4F, 0.5F},
    {"flinty-field", 0x6E5B4A, 0x4F473A, .6F, .25F, .25F, .06F, 0.95F, .008F, 0.25F, 0.4F, .12F, .55F, 0.2F, .02F, 0.09F, 0.055F, "river,river-slate,river-quartzite,schist", .01F, .12F, .03F, .05F, 0, .3F, .3F, 0},
    {"pumice-gravel", 0x6D757C, 0x565C60, .2F, .6F, 0, .05F, 1, .008F, 0, .06F, .04F, .5F, 0.7F, .024F, 0.8F, 0.055F, "river-andesite,granite,white-granite,river-granite,granite", 0, .03F, 0, 0, .02F, .2F, 0, 0, 0.2F, 0.8F},
    {"river-mud", 0x8B735C, 0x776452, .7F, .25F, .05F, .035F, .4F, .008F, .3F, 0.8F, 0.06F, .7F, 0.28F, .02F, .17F, .10F, "river,river-slate,river-limestone,river-schist,river-quartzite", 0, 0, 0, 0, 0, .15F, .82F, 0},
    {"woodland-floor", 0xA28876, 0x88705F, .35F, .5F, .25F, .03F, .7F, .008F, 0.25F, 1, 0.034F, .85F, 0.01F, .018F, .004F, .04F, "limestone", 0.35F, .10F, .02F, .01F, 0.9F, .2F, 0, 0, 0.4F, 0.5F},
    {"gravel-track", 0xAE8A66, 0x9A7450, .3F, .55F, .02F, .02F, 1, .006F, 0.1F, 0.1F, .03F, .5F, 1.1F, 0.014F, 0.62F, 0.042F, "sandstone,gneiss,slate,rhyolite", 0, .01F, 0, 0, 0, .2F, 0, 0, 0.62F, 0.85F},
    {"red-desert", 0x9F4D38, 0xAC6347, .4F, .6F, 0, .05F, 1, .007F, 0.2F, 0.3F, .04F, .6F, 0.45F, .016F, 0.2F, .06F, "red-sandstone,sandstone,rhyolite,limestone", 0, .02F, 0, 0, 0, .25F, 0, 0, 0.4F, 0.7F},
    {"cracked-clay", 0xA68A6A, 0x8C7052, .95F, .1F, 0, .015F, .12F, .006F, .9F, .03F, .04F, .5F, .01F, .012F, 0, .05F, "river", 0, .01F, 0, 0, 0, .15F, 0, 1.0F},
    {"black-mud", 0x4A3F34, 0x3A3029, .7F, .15F, .5F, .05F, .5F, .008F, .2F, .35F, .08F, .6F, .02F, .016F, .01F, .06F, "river", .03F, .06F, .04F, .05F, 0, .2F, .9F, 0},
    {"volcanic-ash", 0x4B4846, 0x5E5650, .1F, .8F, 0, .05F, .75F, .006F, .2F, .06F, .03F, .5F, .25F, .015F, .05F, .05F, "basalt,pumice,scoria", 0, 0, 0, 0, 0, .2F, 0, 0},
    // Mostly for the layers of a bank
    {"peat", 0x2B2422, 0x3A2E27, .2F, .15F, 1, .04F, .9F, .009F, .05F, .5F, .05F, .5F, 0, .012F, 0, .04F, "limestone", .03F, .10F, .35F, .02F, .10F, .3F, .35F, 0, .4F, 0},
    {"iron-band", 0xA5653A, 0x84502E, .5F, .5F, 0, .03F, 1, .008F, .05F, .3F, .035F, .5F, .10F, .013F, 0, .04F, "sandstone", 0, 0, .05F, 0, 0, .5F, .1F, 0, .5F, .2F},
    {"yellow-subsoil", 0xA8977C, 0x968670, .4F, .6F, 0, .03F, 1, .006F, .15F, .15F, .03F, .6F, .10F, .013F, .01F, .04F, "limestone,slate,sandstone", 0, 0, .04F, 0, 0, .35F, .05F, 0, .5F, .3F},
    {"loess", 0xBFA986, 0xB09A78, .45F, .5F, 0, .03F, .7F, .004F, .45F, .08F, .04F, .6F, .01F, .01F, 0, .04F, "limestone", 0, 0, .06F, 0, 0, .2F, 0, .12F, .5F, .3F},
    {"pebble-bed", 0x94928A, 0xA5A298, .15F, .7F, 0, .03F, 1, .006F, 0, .05F, .03F, .6F, .75F, .022F, .60F, .050F, "river,river-andesite,river-limestone,river-slate,river-quartzite,river", 0, 0, 0, 0, 0, .3F, .05F, 0, .45F, .45F},
    {"glacial-till", 0x979694, 0xA8A6A3, .5F, .35F, 0, .04F, 1, .007F, .05F, .15F, .04F, .4F, .9F, .020F, .40F, .070F, "quartzite,andesite,slate,white-granite,schist", 0, 0, 0, 0, 0, .4F, .05F, 0, .5F, .5F},
    {"crushed-stone", 0x5C5A58, 0x6E6862, .2F, .5F, 0, .03F, 1, .006F, 0, .03F, .03F, .3F, 1.5F, .026F, 1.0F, .044F, "slate,andesite,slate,andesite,schist,limestone", 0, 0, 0, 0, 0, .35F, .05F, 0, .40F, .25F},
    {"road-base", 0x9A9084, 0x857A6C, .3F, .5F, 0, .03F, 1, .006F, 0, .06F, .03F, .3F, 1.5F, .021F, .8F, .036F, "slate,andesite,limestone,schist,quartzite", 0, .01F, 0, 0, 0, .25F, 0, 0, .45F, .55F},
    {"asphalt", 0x2E2F31, 0x3F3F3F, .1F, .4F, 0, .01F, .8F, .005F, .55F, 0, .03F, .4F, .55F, .010F, 0, .03F, "andesite,basalt,limestone", 0, 0, 0, 0, 0, .3F, 0, 0, .70F, .30F},
    {"shale-bedrock", 0x68747B, 0x7A7068, .4F, .1F, 0, .03F, .12F, .006F, .7F, .03F, .03F, .1F, .10F, .016F, .03F, .06F, "slate,schist", 0, 0, 0, 0, 0, .3F, 0, 0, .3F, .35F, 1},
    {"chalk-bedrock", 0xDAD5C6, 0xC4B99F, .3F, .1F, 0, .03F, .25F, .006F, .5F, .10F, .04F, .3F, .10F, .016F, .05F, .06F, "chalk,flint", 0, 0, 0, 0, 0, .3F, 0, 0, .3F, .2F, .7F},
    {"chalky-soil", 0xB5A68C, 0xD2C9B4, .45F, .35F, .08F, .035F, .85F, .007F, .2F, .20F, .05F, .6F, .16F, .018F, .06F, .05F, "chalk,flint", 0, .05F, .03F, 0, 0, .35F, 0, 0},
};
void in_rows(int n, const std::function<void(int)>& row) { std::atomic<int> next{0}; const auto work = [&] { for (int y = next++; y < n; y = next++) row(y); }; std::vector<std::jthread> all; for (int i = 0; i < 5; ++i) all.emplace_back(work); work(); }
int wrap(int i, int n) noexcept { i %= n; return i < 0 ? i + n : i; }
void blur(std::vector<float>& map, int n, int reach) { // three boxes make a bell
    if (reach < 1) return; std::vector<float> other(map.size()); const float share = 1.0F / static_cast<float>(2 * reach + 1);
    for (int pass = 0; pass < 3; ++pass) {
        in_rows(n, [&](int y) { const float* from = &map[static_cast<std::size_t>(y) * static_cast<std::size_t>(n)]; float sum = 0.0F; for (int i = -reach; i <= reach; ++i) sum += from[wrap(i, n)]; for (int x = 0; x < n; ++x) { other[static_cast<std::size_t>(x) * static_cast<std::size_t>(n) + static_cast<std::size_t>(y)] = sum * share; sum += from[wrap(x + reach + 1, n)] - from[wrap(x - reach, n)]; } });
        in_rows(n, [&](int y) { const float* from = &other[static_cast<std::size_t>(y) * static_cast<std::size_t>(n)]; float sum = 0.0F; for (int i = -reach; i <= reach; ++i) sum += from[wrap(i, n)]; for (int x = 0; x < n; ++x) { map[static_cast<std::size_t>(x) * static_cast<std::size_t>(n) + static_cast<std::size_t>(y)] = sum * share; sum += from[wrap(x + reach + 1, n)] - from[wrap(x - reach, n)]; } });
    }
}
float quantile(const std::vector<float>& map, float share, std::size_t from = 0U, std::size_t to = static_cast<std::size_t>(-1)) { std::vector<float> some; for (std::size_t i = from; i < std::min(to, map.size()); i += 97U) some.push_back(map[i]); const auto k = static_cast<std::ptrdiff_t>(std::clamp(share, 0.0F, 1.0F) * static_cast<float>(some.size() - 1U)); std::nth_element(some.begin(), some.begin() + k, some.end()); return some[static_cast<std::size_t>(k)]; }
// Crumbs of one size: how high they stand, and which one it is
struct Grain { float height{}, code{}; };
Grain grains(float u, float v, int n, float share, std::uint32_t salt) noexcept {
    const float x = u * static_cast<float>(n), y = v * static_cast<float>(n); const int cx = floor_int(x), cy = floor_int(y); Grain best;
    for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        if (tile_hash(i, j, n, n, salt) > share) continue; const float code = tile_hash(i, j, n, n, salt + 1U), r0 = tile_hash(i, j, n, n, salt + 2U), r = 0.24F + 0.30F * r0 * r0, sits = 0.16F * (tile_hash(i, j, n, n, salt + 6U) - 0.35F);
        const float dx = x - static_cast<float>(i) - 0.5F - 0.8F * (tile_hash(i, j, n, n, salt + 3U) - 0.5F), dy = y - static_cast<float>(j) - 0.5F - 0.8F * (tile_hash(i, j, n, n, salt + 4U) - 0.5F), a = kTurn * code, p = dx * std::cos(a) + dy * std::sin(a), q = (dy * std::cos(a) - dx * std::sin(a)) * 1.25F;
        const float d2 = (p * p + q * q) / (r * r); if (d2 >= 1.35F) continue; const float t = std::atan2(q, p), d = std::sqrt(d2) * (1.0F + 0.10F * std::sin(3.0F * t + 30.0F * code) + 0.06F * std::sin(5.0F * t + 60.0F * code)); if (d >= 1.0F) continue;
        const float h = r * std::pow(1.0F - d * d, 0.62F) * (1.05F + 0.40F * (p * std::cos(9.0F * code) + q * std::sin(9.0F * code)) / r) + sits * (1.0F - d * d); if (h > best.height) best = {h, tile_hash(i, j, n, n, salt + 5U)};
    }
    return best;
}
// Broken rock: it parted along joints into angular pieces, and each piece ends in its own flat, tilted face
struct Slab { float height{}, gap{}, code{}; };
Slab slabs(float u, float v, int nx, int ny, std::uint32_t salt) noexcept {
    const float x = u * static_cast<float>(nx), y = v * static_cast<float>(ny); const int cx = floor_int(x), cy = floor_int(y); Slab best; float first = 99.0F, second = 99.0F;
    for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const auto h = [&](std::uint32_t k) { return tile_hash(i, j, nx, ny, salt + k); }; const float dx = x - static_cast<float>(i) - 0.1F - 0.8F * h(1U), dy = y - static_cast<float>(j) - 0.1F - 0.8F * h(2U), a = 1.4F * (h(3U) - 0.5F), p = dx * std::cos(a) + dy * std::sin(a), q = dy * std::cos(a) - dx * std::sin(a);
        const float far = std::max({std::abs(p + 0.4F * (h(4U) - 0.5F) * q) * (0.75F + 0.5F * h(10U)), std::abs(q) * (0.8F + 0.6F * h(5U)), 0.78F * std::abs(p + q)});
        if (far < first) { second = first; first = far; best.height = 0.55F * h(6U) + 1.5F * (h(7U) - 0.5F) * p + (1.3F * h(8U) - 0.35F) * q; best.code = h(9U); } else second = std::min(second, far);
    }
    best.gap = second - first; return best;
}
std::vector<std::string> words(const std::string& s) { std::vector<std::string> out; std::size_t at = 0; while (at <= s.size()) { const auto end = std::min(s.find(',', at), s.size()); if (end > at) out.push_back(s.substr(at, end - at)); at = end + 1U; } return out; }
Float3 turned(Float3 p, float turn, float tilt, float lean) noexcept {
    float c = std::cos(tilt), s = std::sin(tilt); p = {p.x, c * p.y - s * p.z, s * p.y + c * p.z}; c = std::cos(lean); s = std::sin(lean); p = {c * p.x - s * p.y, s * p.x + c * p.y, p.z}; c = std::cos(turn); s = std::sin(turn); return {c * p.x + s * p.z, p.y, c * p.z - s * p.x};
}
} // namespace

std::vector<std::string> earth_names() { std::vector<std::string> n; for (const Kind& k : K) n.emplace_back(k.name); return n; }

float Earth::at(const std::vector<float>& map, float x, float z) const noexcept {
    const float s = static_cast<float>(n_) / d_.size, u = x * s - 0.5F, v = z * s - 0.5F; const int i = floor_int(u), j = floor_int(v), n = n_; const float a = u - static_cast<float>(i), b = v - static_cast<float>(j);
    const auto m = [&](int p, int q) { return map[static_cast<std::size_t>(wrap(q, n)) * static_cast<std::size_t>(n) + static_cast<std::size_t>(wrap(p, n))]; };
    return std::lerp(std::lerp(m(i, j), m(i + 1, j), a), std::lerp(m(i, j + 1), m(i + 1, j + 1), a), b);
}
float Earth::patch(float x, float z, float metres, std::uint32_t salt) const noexcept { const int n = std::max(1, static_cast<int>(std::lround(d_.size / metres))); return tile_clouds(x / d_.size, z / d_.size, n, n, salt_ + salt); }
float Earth::open(Float3 p, Float3 n) const noexcept {
    float sum = 0.0F; for (int k = 0; k < 8; ++k) {
        const float a = kTurn * (static_cast<float>(k) + 0.5F) / 8.0F, x = std::cos(a), z = std::sin(a); float rise = 0.0F;
        for (const float r : {0.0045F, 0.014F, 0.038F, 0.085F}) rise = std::max(rise, (at(top_, p.x + r * x, p.z + r * z) - p.y - 0.0015F) / r);
        const float shut = rise / std::sqrt(1.0F + rise * rise), way = std::max(0.0F, 0.55F * n.y + 0.45F + 0.5F * (n.x * x + n.z * z)); sum += way * (1.0F - shut);
    }
    return std::clamp(sum / 8.0F, 0.0F, 1.0F);
}
float Earth::damp(float height, float noise) const noexcept {
    if (d_.wet <= 0.0F) return 0.0F; const float up = (height - low_) / std::max(high_ - low_, 0.001F);
    return soft(-0.16F, 0.16F, 1.42F * d_.wet - 0.22F - 0.42F * up - 0.40F * (noise - 0.5F)); // low places first
}
Float3 Earth::soil(float second, float tone) const noexcept { return mix(d_.color, d_.color2, second) * tone; }
Float3 Earth::soaked(Float3 c, float w) noexcept { const float grey = 0.30F * c.x + 0.59F * c.y + 0.11F * c.z; c = mix(c, Float3{1.45F * grey, 1.0F * grey, 0.70F * grey}, 0.38F * w); const float s = 1.0F - 0.52F * w, e = 1.0F + 0.14F * w; return {s * std::pow(std::max(c.x, 0.0F), e), s * std::pow(std::max(c.y, 0.0F), e), s * std::pow(std::max(c.z, 0.0F), e)}; }

// The surface of a clod, `way` on the unit ball: broken along flat faces, then crumbled
Float3 Earth::lump(const Piece& p, Float3 way, float least) const noexcept {
    Rolls r{p.code * 977U + 5U}; const Float3 wide{r(0.85F, 1.25F), r(0.65F, 0.90F), r(0.80F, 1.10F)}; float far = 1.05F; const float round = d_.round;
    for (int i = 0; i < 9; ++i) { const Float3 n = unit3({r(-1, 1), r(-1, 1), r(-1, 1)}); const float h = r(0.50F, 0.98F), m = dot3(way, n); if (m < 0.05F) continue; const float cut = h / m, k = 0.03F + 0.22F * round; if (cut < far + k) { const float t = std::clamp(0.5F + 0.5F * (far - cut) / k, 0.0F, 1.0F); far = std::lerp(far, cut, t) - k * t * (1.0F - t); } }
    const float loose = std::clamp(0.010F / std::max(p.r, 0.002F), std::min(least, 0.7F), 0.7F), rough = 1.0F - 0.85F * std::min(1.0F, 1.5F * melt_); // crumbs keep their size, whatever the clod's
    const float knob = noise3(way * (2.6F / loose), p.code + 9U); far = std::lerp(far, 0.86F, 0.45F * round) + 0.26F * (clouds3(way * 1.7F, p.code + 3U) - 0.5F) + 0.23F * loose * rough * (clouds3(way * (1.1F / loose), p.code + 7U) - 0.5F) + 0.21F * loose * rough * soft(0.45F, 0.85F, knob) - 0.16F * loose * rough * soft(0.40F, 0.20F, knob);
    if (p.r > 0.035F) { // a large one is many that stick together
        const auto domes = [&](float often, std::uint32_t salt) { const Float3 q = way * often; const int cx = floor_int(q.x), cy = floor_int(q.y), cz = floor_int(q.z); float best = 0.0F; for (int k = cz - 1; k <= cz + 1; ++k) for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
            Rolls h{(static_cast<std::uint32_t>(i) * 73856093U) ^ (static_cast<std::uint32_t>(j) * 19349663U) ^ (static_cast<std::uint32_t>(k) * 83492791U) ^ (p.code + salt)}; const Float3 c{static_cast<float>(i) + h(), static_cast<float>(j) + h(), static_cast<float>(k) + h()}; const float size = 0.55F + 0.35F * h(); best = std::max(best, size * std::sqrt(std::max(0.0F, 1.0F - dot3(q - c, q - c) / (size * size)))); } return best; };
        const float big = soft(0.035F, 0.10F, p.r) * rough; far += big * (0.24F * (domes(2.7F, 21U) - 0.45F) + (least < 0.3F ? 0.11F * (domes(6.5F, 23U) - 0.45F) : 0.0F)); }
    return Float3{way.x * wide.x, way.y * wide.y, way.z * wide.z} * (far * p.r);
}
Float3 Earth::stick(const Piece& p, float t) const noexcept { // -1..1 along; a straw or a root
    Rolls r{p.code * 733U + 3U}; const float bow = r(-0.35F, 0.35F), wave = r(0.02F, 0.12F) * (p.kind == 'r' ? 2.6F : 1.0F), ph = r(0, 6), lift = r(0.0F, 0.20F) * (p.kind == 'r' ? 0.7F : 1.0F), far = p.r * t, side = p.r * (bow * t * t + wave * std::sin(3.1F * t + ph) + 0.35F * wave * std::sin(8.0F * t + 2.0F * ph));
    const float c = std::cos(p.turn), s = std::sin(p.turn); return {p.at.x + c * far + s * side, p.at.y + p.tilt * far + lift * p.r * std::max(0.0F, t) * std::abs(t), p.at.z - s * far + c * side};
}

bool Earth::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    const auto it = std::find_if(std::begin(K), std::end(K), [&](const Kind& k) { return name == k.name; });
    if (it == std::end(K)) { std::string known; for (const Kind& k : K) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no soil is called '" + name + "'; there are " + known); return false; }
    const Kind& k = *it; Dials& d = d_; film_ = film; salt_ = (seed * 7919U + 41U) & 0xFFFFFU;
    d.color = hex(k.color); d.color2 = hex(k.color2); d.clay = k.clay; d.sand = k.sand; d.humus = k.humus; d.bumps = k.bumps; d.crumbs = k.crumbs; d.crumbSize = k.crumbSize; d.crust = k.crust; d.clods = k.clods; d.clodSize = k.clodSize; d.round = k.round;
    d.pebbles = k.pebbles; d.pebbleSize = k.pebbleSize; d.stones = k.stones; d.stoneSize = k.stoneSize; d.twigs = k.twigs; d.straw = k.straw; d.roots = k.roots; d.leaves = k.leaves; d.chips = k.chips; d.mix = k.mix; d.wet = k.wet; d.dried = k.dried; d.buried = k.buried; d.dust = k.dust; d.bedrock = k.bedrock; d.laid = 1.0F - std::min(1.0F, 1.6F * (1.0F - k.round)) * (d.bedrock > 0.0F ? 0.2F : 1.0F); if (std::string(k.kinds).starts_with("river")) d.laid = 0.85F; d.lumps = (0.50F + 0.55F * k.clay + 0.2F * k.humus) * (1.0F - 0.9F * std::max(k.dried, k.bedrock));
    std::string kinds = k.kinds, leaf = "beech,white-oak", twig = "oak,maple"; const auto word = [&](const char* key, std::string& to) { if (const auto w = settings.find(key); w != settings.end()) { to = w->second; settings.erase(w); } }; word("stone", kinds); word("leaf", leaf); word("twig", twig);
    struct Dial { const char* name; float* value; float low, high; };
    for (const Dial& q : {Dial{"size", &d.size, 0.3F, 12}, {"clay", &d.clay, 0, 1}, {"sand", &d.sand, 0, 1}, {"humus", &d.humus, 0, 1}, {"lumps", &d.lumps, 0, 1.5F}, {"bumps", &d.bumps, 0, 1}, {"bump_size", &d.bumpSize, 0.05F, 6}, {"crumbs", &d.crumbs, 0, 1}, {"crumb_size", &d.crumbSize, 0.002F, 0.05F}, {"crust", &d.crust, 0, 1}, {"clods", &d.clods, 0, 1.5F}, {"clod_size", &d.clodSize, 0.01F, 0.8F}, {"round", &d.round, 0, 1},
             {"pebbles", &d.pebbles, 0, 4}, {"pebble_size", &d.pebbleSize, 0.004F, 0.1F}, {"stones", &d.stones, 0, 4}, {"stone_size", &d.stoneSize, 0.02F, 1}, {"buried", &d.buried, 0, 0.9F}, {"laid", &d.laid, 0, 1}, {"dust", &d.dust, 0, 1}, {"twigs", &d.twigs, 0, 1}, {"twig_size", &d.twigSize, 0.03F, 1}, {"straw", &d.straw, 0, 1}, {"straw_length", &d.strawLength, 0.01F, 0.5F}, {"roots", &d.roots, 0, 1}, {"leaves", &d.leaves, 0, 1}, {"leaf_size", &d.leafSize, 0.01F, 0.4F}, {"chips", &d.chips, 0, 1},
             {"wet", &d.wet, 0, 1}, {"puddles", &d.puddles, 0, 1}, {"murk", &d.murk, 0, 1}, {"ripples", &d.ripples, 0, 1}, {"dried", &d.dried, 0, 1}, {"crack_size", &d.crackSize, 0.02F, 1}, {"tracks", &d.tracks, 0, 1}, {"footprints", &d.footprints, 0, 20}, {"fingers", &d.fingers, 0, 20}, {"combed", &d.combed, 0, 1}, {"mix", &d.mix, 0, 1}, {"mix_size", &d.mixSize, 0.05F, 6}, {"bedrock", &d.bedrock, 0, 1.5F}, {"slab_size", &d.slabSize, 0.04F, 1}, {"tone", &d.tone, 0.3F, 2}, {"rough", &d.rough, 0.2F, 1.2F}})
        if (!take_number(settings, q.name, *q.value, q.low, q.high, error)) return false;
    if (!take_color(settings, "color", d.color, error) || !take_color(settings, "color2", d.color2, error)) return false;
    if (const float more = d.humus - k.humus; more != 0.0F) for (Float3* c : {&d.color, &d.color2}) *c = more > 0.0F ? mix(*c, Float3{0.022F, 0.016F, 0.011F}, 0.75F * more) : *c * (1.0F - 0.6F * more); // what rotted in it makes it dark
    d.water = mix(d.color, {0.30F, 0.26F, 0.20F}, 0.35F); if (!take_color(settings, "water_color", d.water, error)) return false; d.color = d.color * d.tone; d.color2 = d.color2 * d.tone;
    // How water works on it: sand only darkens, clay softens and runs
    const float holds = std::clamp(0.25F + 0.75F * d.clay + 0.35F * d.humus - 0.45F * d.sand, 0.0F, 1.0F); melt_ = soft(0.42F, 0.80F, d.wet) * holds; run_ = soft(0.66F, 0.95F, d.wet) * holds; if (d.puddles < 0.0F) d.puddles = 0.55F * soft(0.84F, 1.0F, d.wet);
    n_ = film || d.size > 1.0F ? 2048 : 1024; const int n = n_; const auto all = static_cast<std::size_t>(n) * static_cast<std::size_t>(n); const float S = d.size, texel = S / static_cast<float>(n); h_.assign(all, 0.0F); tone_ = second_ = slick_ = h_;
    // As a layer of a bank only a strip of it is ever seen
    const int row0 = std::clamp(static_cast<int>(from_ * static_cast<float>(n)), 0, n - 2), row1 = std::clamp(static_cast<int>(to_ * static_cast<float>(n)) + 1, row0 + 2, n); const std::size_t first = static_cast<std::size_t>(row0) * static_cast<std::size_t>(n), last = static_cast<std::size_t>(row1) * static_cast<std::size_t>(n); const float part = to_ - from_;
    const auto place = [&](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x); };

    // ---- What was pressed into it
    struct Mark { char kind; float x, z, turn, size; std::uint32_t code; }; std::vector<Mark> marks; Rolls mr{salt_ + 5000U}; const float give = 0.45F + 0.55F * std::max(d.clay, d.wet);
    if (d.tracks > 0.0F) for (const float x : S > 2.0F ? std::vector<float>{0.24F, 0.76F} : std::vector<float>{0.5F}) marks.push_back({'t', x * S, 0, 0, 0.13F, 0U});
    for (int i = 0; i < static_cast<int>(d.footprints); ++i) marks.push_back({'f', mr() * S, mr() * S, mr() * kTurn, 0.145F, static_cast<std::uint32_t>(i)});
    for (int i = 0; i < static_cast<int>(d.fingers); ++i) marks.push_back({'g', S * (0.5F + (i == 0 ? 0.0F : mr(-0.45F, 0.45F))), S * (0.5F + (i == 0 ? 0.0F : mr(-0.45F, 0.45F))), mr(-0.5F, 0.5F), 0.055F, static_cast<std::uint32_t>(i)});
    const auto pressed = [&](float x, float z, float& flat) { // metres up or down; flat: how much of the crumbs it left
        float sum = 0.0F; for (const Mark& m : marks) {
            float dx = std::remainder(x - m.x, S), dz = std::remainder(z - m.z, S); const float c = std::cos(m.turn), s = std::sin(m.turn); const float a = c * dx - s * dz, b = s * dx + c * dz, wavy = 0.012F * (patch(x, z, 0.07F, 401U) - 0.5F);
            if (m.kind == 't') { // lugs in a herring-bone, and what was squeezed out beside them
                const float e = std::abs(a) + wavy, period = S / std::round(S / 0.085F), f = (z + 0.55F * std::abs(a)) / period + (a > 0.0F ? 0.5F : 0.0F), w = std::abs(f - std::round(f)) * 2.0F, lug = soft(0.35F, 0.60F, w) * soft(0.012F, 0.022F, std::abs(a)); const float in = soft(m.size + 0.008F, m.size - 0.006F, e);
                sum += d.tracks * give * (in * (-0.030F + 0.020F * (1.0F - lug)) + 0.020F * soft(0.05F, 0.0F, std::abs(e - m.size - 0.028F))); flat = std::max(flat, d.tracks * in);
            } else if (m.kind == 'f') { // sole and heel
                const float sole = std::sqrt(std::pow((a + 0.006F) / 0.048F, 2.0F) + std::pow((b - 0.048F) / 0.095F, 2.0F)), heel = std::sqrt(std::pow(a / 0.036F, 2.0F) + std::pow((b + 0.098F) / 0.045F, 2.0F)), waist = std::sqrt(std::pow(a / 0.027F, 2.0F) + std::pow((b + 0.045F) / 0.075F, 2.0F)), e = std::min({sole, heel, waist}) + 8.0F * wavy * 0.3F, in = soft(1.10F, 0.90F, e);
                const float f = b / 0.017F, w = std::abs(f - std::round(f)) * 2.0F; sum += give * (in * (-0.036F + 0.010F * soft(0.45F, 0.7F, w) * (waist < 0.95F ? 0.2F : 1.0F)) + 0.013F * soft(0.34F, 0.0F, std::abs(e - 1.30F))); flat = std::max(flat, in);
            } else for (int k2 = 0; k2 < 4; ++k2) { // four fingers drawn through it
                const float l = 1.7F * m.size * (k2 == 0 ? 0.62F : k2 == 3 ? 0.80F : k2 == 1 ? 1.05F : 0.95F), bb = std::clamp(b, -l, l), o = (static_cast<float>(k2) - 1.5F) * (0.029F + 0.05F * bb) + 0.6F * bb * bb, e = std::sqrt((a - o) * (a - o) + (b - bb) * (b - bb) * 1.2F) + 0.35F * wavy; const float in = soft(0.0125F, 0.002F, e);
                sum += give * (-0.013F * in * (0.75F + 0.35F * b / l) + 0.0035F * soft(0.006F, 0.0F, std::abs(e - 0.0135F))); flat = std::max(flat, in);
            }
        }
        if (d.combed > 0.0F) { const float rows = std::round(S / 0.030F), bend = 3.0F * patch(x, z, 0.8F, 403U), f = x / S * rows + 3.0F * bend, w = std::abs(f - std::round(f)) * 2.0F, broken = soft(0.36F, 0.60F, patch(x, z, 0.28F, 405U)); sum += d.combed * broken * 0.009F * (soft(0.1F, 0.8F, w) - 0.5F); flat = std::max(flat, 0.55F * d.combed * broken); }
        return sum;
    };

    // ---- The earth itself: hollows and humps, smooth crust, crumbs of falling size
    const auto count = [&](float metres) { return std::clamp(static_cast<int>(std::lround(S / metres)), 1, n / 3); };
    const int fineN = std::max(1, n / 4); const float lumpy = std::clamp(d.crumbs, 0.0F, 1.0F);
    in_rows(n, [&](int y) { if (y < row0 || y >= row1) return; for (int x = 0; x < n; ++x) {
        const float u = (static_cast<float>(x) + 0.5F) / static_cast<float>(n), v = (static_cast<float>(y) + 0.5F) / static_cast<float>(n), px = u * S, pz = v * S; const std::size_t i = place(x, y);
        const float large = patch(px, pz, d.bumpSize, 11U) - 0.5F, middle = patch(px, pz, 0.22F, 13U) - 0.5F, small = patch(px, pz, 0.055F, 15U) - 0.5F; float flat = 0.0F; const float mark = marks.empty() && d.combed <= 0.0F ? 0.0F : pressed(px, pz, flat);
        const float crust = std::max(soft(0.60F, 0.44F, patch(px, pz, 0.36F, 17U) + 0.18F * (0.5F - d.crust) * 2.0F) * std::min(1.0F, 1.6F * d.crust), 0.85F * flat);
        float h = d.bumps * (2.0F * large + 0.55F * middle * (1.0F - 0.4F * flat)) + (0.012F * small) * (1.0F - 0.6F * crust) * std::min(1.0F, 0.3F + lumpy) + mark, tone = 1.0F + 0.22F * (patch(px, pz, 0.15F, 19U) - 0.5F), other = patch(px, pz, d.mixSize, 21U);
        const float ragged = other + 0.35F * (patch(px, pz, 0.05F, 23U) - 0.5F); float second = d.mix * soft(0.62F - 0.25F * d.mix, 0.78F - 0.25F * d.mix, ragged) + 0.25F * d.mix * (patch(px, pz, 0.09F, 25U));
        const float amount = lumpy * (1.0F - 0.88F * crust);
        if (d.lumps > 0.0F) { // it was heaped, not poured: lumps upon lumps, half fallen apart
            const float bx = 0.35F * small, bz = 0.35F * (patch(px, pz, 0.05F, 16U) - 0.5F), rugged = d.lumps * (1.0F - 0.85F * crust) * (1.0F - 0.9F * flat); const auto heap = [&](float metres, float share, float up, std::uint32_t salt) { const int c = count(metres); const float cell = S / static_cast<float>(c), w = 0.05F / S; return up * cell * grains(u + w * bx, v + w * bz, c, share, salt_ + salt).height; };
            h += rugged * (heap(0.17F, 0.55F, 0.32F, 111U) + heap(0.080F, 0.55F, 0.42F, 117U) + heap(0.036F, 0.60F, 0.48F, 123U) + 0.022F * (patch(px, pz, 0.11F, 129U) - 0.5F) + 0.009F * (patch(px, pz, 0.030F, 131U) - 0.5F));
        }
        if (d.bedrock > 0.0F) {
            const float bent = 0.012F * (patch(px, pz, 0.12F, 133U) - 0.5F) / S, uu = u + bent, vv = v + 0.6F * bent; const auto rock = [&](float metres, std::uint32_t salt) { return slabs(uu, vv, count(metres * 1.2F), count(metres * 0.9F), salt_ + salt); };
            const Slab a = rock(d.slabSize, 135U), b = rock(0.36F * d.slabSize, 151U), c = rock(0.13F * d.slabSize, 167U); const float crack = std::max(soft(0.05F, 0.0F, a.gap), 0.6F * soft(0.05F, 0.0F, b.gap));
            h += d.bedrock * d.slabSize * (0.40F * a.height + 0.17F * b.height + 0.035F * c.height) + d.bedrock * 0.0022F * (b.code > 0.6F ? 1.0F : 0.0F) * tile_hash(0, floor_int(v * S / 0.011F + 2.2F * a.code + 6.0F * a.height + 1.2F * middle), 1, 4096, salt_ + 171U); tone *= (0.74F + 0.34F * a.code + 0.22F * b.code) * (1.0F - 0.5F * std::min(1.0F, d.bedrock) * crack); second = std::clamp(second + 0.35F * d.mix * (b.code > 0.75F ? 1.0F : -0.3F) + 0.3F * crack * d.mix, 0.0F, 1.0F);
        }
        const float bed = h; float in = 0.0F;
        const auto lay = [&](float metres, float share, std::uint32_t salt) { const int c = count(metres); const float cell = S / static_cast<float>(c); if (cell < 2.4F * texel) return; const Grain g = grains(u, v, c, share, salt_ + salt); const float up = bed + cell * (g.height * 1.25F - 0.05F) * (0.65F + 0.35F * amount); if (g.height > 0.0F && up > h) { h = up; in = 1.0F; tone = 1.0F + 0.42F * (g.code - 0.5F) + 0.10F * (tone - 1.0F); second = std::clamp(second + 0.5F * d.mix * (g.code > 0.8F ? 1.0F : g.code < 0.2F ? -1.0F : 0.0F), 0.0F, 1.0F); } };
        const float here = 0.55F + 0.9F * (patch(px, pz, 0.12F, 27U) - 0.5F);
        const float full = std::clamp(amount * (0.55F + 0.6F * here), 0.0F, 0.95F); // a heap: every size lies on the next smaller one
        lay(d.crumbSize * 0.40F, 0.9F * std::min(1.0F, 1.3F * lumpy) * (1.0F - 0.6F * crust), 29U); lay(d.crumbSize * 0.66F, std::min(0.95F, 1.25F * full), 31U); lay(d.crumbSize * 0.72F, full, 33U); lay(d.crumbSize, 0.9F * full, 37U); lay(d.crumbSize * 1.12F, 0.65F * full, 39U); lay(d.crumbSize * 1.7F, 0.52F * full, 43U); lay(d.crumbSize * 2.8F, 0.24F * full, 49U);
        const float grit = tile_noise(u * static_cast<float>(fineN), v * static_cast<float>(fineN), fineN, fineN, salt_ + 53U) - 0.5F, dot = tile_hash(x / 2, y / 2, n / 2, n / 2, salt_ + 55U);
        h += grit * (0.0010F + 0.0012F * d.sand) * (1.0F - 0.5F * crust * d.clay); tone *= 1.0F + 0.16F * grit; if (d.sand > 0.3F) tone *= dot < 0.05F * d.sand ? 0.70F : dot > 1.0F - 0.05F * d.sand ? 1.25F : 1.0F;
        tone *= 1.0F - 0.10F * in + 0.06F * crust; h_[i] = h; tone_[i] = tone; second_[i] = second;
    } });
    if (d.dried > 0.0F) in_rows(n, [&](int y) { if (y < row0 || y >= row1) return; for (int x = 0; x < n; ++x) { // it shrank: plates with raised rims, and finer cracks inside them
        const float u = (static_cast<float>(x) + 0.5F) / static_cast<float>(n), v = (static_cast<float>(y) + 0.5F) / static_cast<float>(n); const std::size_t i = place(x, y); const float px = u * S, pz = v * S, e = patch(px, pz, 0.06F, 61U) - 0.5F, f = patch(px, pz, 0.018F, 63U) - 0.5F; const int c = count(d.crackSize), c2 = count(d.crackSize * 0.36F);
        const Cells a = tile_cells(u * static_cast<float>(c) + 0.38F * e, v * static_cast<float>(c) - 0.38F * e + 0.10F * f, c, c, salt_ + 65U, 0.85F), b = tile_cells(u * static_cast<float>(c2) + 0.4F * e, v * static_cast<float>(c2) + 0.12F * f, c2, c2, salt_ + 67U, 0.85F); const float strong = d.dried * std::clamp(0.35F + 0.8F * d.clay, 0.0F, 1.0F), gap = (a.second - a.first) * d.crackSize, gap2 = (b.second - b.first) * d.crackSize * 0.36F, wide = strong * d.crackSize * (0.045F + 0.05F * patch(px, pz, 0.3F, 69U));
        const float open = soft(wide, 0.35F * wide, gap + 0.002F * f), fine = 0.6F * strong * soft(0.0032F, 0.0008F, gap2) * soft(0.40F, 0.60F, patch(px, pz, 0.25F, 71U)), rim = soft(0.30F * d.crackSize, wide, gap);
        h_[i] += strong * (0.055F * d.crackSize * rim * rim + 0.020F * d.crackSize * (a.code - 0.5F)) - open * std::min(0.35F * d.crackSize, 0.05F) - 0.004F * fine; tone_[i] = tone_[i] * (1.0F - 0.55F * open - 0.35F * fine) * (1.0F + 0.16F * strong * (a.code - 0.5F) + 0.10F * strong * rim); second_[i] = std::clamp(second_[i] + 0.6F * open, 0.0F, 1.0F);
    } });
    low_ = quantile(h_, 0.02F, first, last); high_ = quantile(h_, 0.98F, first, last) + 0.4F * d.clodSize * std::min(1.0F, d.clods);

    // ---- What lies on it. Things that other makers make come from them
    std::vector<PlantSpec> asked; const auto invite = [&](const std::string& species, std::map<std::string, std::string> with, std::uint32_t s) { PlantSpec spec; spec.species = species; spec.seed = s; spec.quality = film ? PlantQuality::Film : PlantQuality::Game; spec.settings = std::move(with); asked.push_back(std::move(spec)); };
    std::vector<int> pebbles, stones, twigs, leaves; const auto metres = [](float v) { return std::to_string(v); };
    if (d.pebbles > 0.0F || d.stones > 0.0F) { const auto names = words(kinds); std::uint32_t s = (seed % 3U) * 17U; const float usual = 0.07F * std::pow(1.5F, std::round(std::log(std::max(d.stoneSize, 0.03F) / 0.07F) / std::log(1.5F))); /* a few sizes, so that layers share them; each is scaled where it lies */ for (const std::string& what : names) for (int v = 0; v < (names.size() < 3U ? 3 : 2); ++v) { const bool smooth = what.starts_with("river") || what == "quartz-pebble"; const std::string kind = what == "quartz-pebble" ? "quartzite" : what.starts_with("river-") ? what.substr(6U) : what; std::map<std::string, std::string> with{{"radius", metres(0.5F * usual)}, {"sunk", "0"}, {"map", film && d.stones > 0.0F ? "1024" : film || usual > 0.12F ? "512" : "256"}}; if (smooth) with["finish"] = "river"; stones.push_back(static_cast<int>(asked.size())); invite("stone:" + kind, with, ++s); } pebbles = stones; }
    if (d.twigs > 0.0F) for (const std::string& what : words(twig)) for (int v = 0; v < 2; ++v) { twigs.push_back(static_cast<int>(asked.size())); invite("twig:" + what, {{"length", metres(d.twigSize)}, {"radius", metres(d.twigSize * (v == 0 ? 0.030F : 0.045F))}, {"map", "512"}, {"bend", v == 0 ? "0.5" : "0.15"}}, (seed % 3U) * 7U + static_cast<std::uint32_t>(v)); }
    if (d.leaves > 0.0F) for (const std::string& what : words(leaf)) for (int v = 0; v < 3; ++v) { leaves.push_back(static_cast<int>(asked.size())); invite("litter:" + what, {{"map", "512"}, {"leaves", "1"}, {"patch", "0.2"}, {"tilt", "2.2"}}, (seed % 3U) * 5U + static_cast<std::uint32_t>(v)); }

    { // several at once; what another square of ground still holds is not grown again
        static std::mutex guard; static std::map<std::string, std::weak_ptr<const Guest>> held; static std::vector<std::shared_ptr<const Guest>> recent; constexpr std::size_t kKept = 48U; guests_.assign(asked.size(), nullptr); std::vector<std::string> wrong(asked.size()); std::atomic<std::size_t> next{0};
        const auto fetch = [&] { for (std::size_t i = next++; i < asked.size(); i = next++) {
            const PlantSpec& spec = asked[i]; std::string key = spec.species + (film ? " film " : " ") + std::to_string(spec.seed); for (const auto& [name2, value] : spec.settings) key += ' ' + name2 + '=' + value;
            { const std::scoped_lock lock{guard}; if (const auto it2 = held.find(key); it2 != held.end()) guests_[i] = it2->second.lock(); if (guests_[i]) { std::erase(recent, guests_[i]); recent.push_back(guests_[i]); } } if (guests_[i]) continue;
            PlantAsset made; std::string why; if (!grow_plant(spec, made, &why)) { wrong[i] = spec.species + ": " + why; continue; }
            auto g = std::make_shared<Guest>(); const Float3 low = made.minimum, high = made.maximum, half = (high - low) * 0.5F; g->middle = (low + high) * 0.5F; g->radius = std::max({half.x, half.z, 1.0e-4F}); g->low = low.y; g->levels = std::move(made.levels); g->materials = std::move(made.materials); g->autumn = made.autumn; guests_[i] = g;
            const std::scoped_lock lock{guard}; std::erase_if(held, [](const auto& h) { return h.second.expired(); }); held[key] = g; recent.push_back(g); if (recent.size() > kKept) recent.erase(recent.begin()); } };
        { std::vector<std::jthread> workers; for (std::size_t i = 1; i < std::min<std::size_t>(asked.size(), 4U); ++i) workers.emplace_back(fetch); fetch(); }
        for (std::size_t i = 0; i < asked.size(); ++i) { if (!guests_[i]) { set_error(error, wrong[i]); return false; } if (asked[i].species.starts_with("litter:")) { autumn_ = guests_[i]->autumn; autumn_.season = 0.97F; } }
    }
    top_ = h_; Rolls roll{salt_ + 9000U};
    const auto under = [&](float x, float z, float r) { float s = at(top_, x, z); for (int i = 0; i < 6; ++i) { const float a = kTurn * static_cast<float>(i) / 6.0F; s += at(top_, x + 0.6F * r * std::cos(a), z + 0.6F * r * std::sin(a)); } return s / 7.0F; };
    const auto stamp = [&](Float3 p, float r, float up) { const int reach = static_cast<int>(r / texel) + 1, cx = static_cast<int>(p.x / texel), cy = static_cast<int>(p.z / texel); for (int j = -reach; j <= reach; ++j) for (int i = -reach; i <= reach; ++i) { const float q = static_cast<float>(i * i + j * j) * texel * texel / (r * r); if (q >= 1.0F) continue; float& t = top_[place(wrap(cx + i, n), wrap(cy + j, n))]; t = std::max(t, p.y + up * std::sqrt(1.0F - q)); } };
    const auto sizes = [&](float share, float smallest, float largest, float steep, std::uint32_t most) { // many small ones, few large ones, until they cover their share
        std::vector<float> list; float area = 0.0F; const float goal = share * S * S * part, e = std::pow(largest / smallest, steep) - 1.0F; while (area < goal && list.size() < most) { const float r = 0.5F * largest * std::pow(roll() * e + 1.0F, -1.0F / steep); list.push_back(r); area += 3.0F * r * r; } std::sort(list.begin(), list.end(), std::greater<>()); return list; };
    const auto settle = [&](Piece& p, float r, float clump, std::uint32_t salt, int tries) { for (int again = 0; again < 6; ++again) { // rolls into the lowest place near by; crumbs gather in heaps
        float best = 1.0e9F; for (int i = 0; i < 24; ++i) { p.at.x = roll() * S; p.at.z = (from_ + roll() * part) * S; float flat = 0.0F; if (!marks.empty() && (pressed(p.at.x, p.at.z, flat), flat > 0.4F && roll() < 0.93F)) continue; if (roll() < 1.0F - clump + clump * soft(0.42F, 0.62F, patch(p.at.x, p.at.z, 0.42F, salt))) break; }
        const float x0 = p.at.x, z0 = p.at.z; for (int i = 0; i < tries; ++i) { const float a = roll() * kTurn, f = i == 0 ? 0.0F : 1.6F * r * roll(), x = x0 + f * std::cos(a), z = z0 + f * std::sin(a), y = under(x, z, r); if (y < best) { best = y; p.at = {x, y, z}; } } p.at.x -= S * std::floor(p.at.x / S); p.at.z -= S * std::floor(p.at.z / S); if (p.at.y - at(h_, p.at.x, p.at.z) < 1.7F * r || roll() < 0.06F) return; } };
    std::vector<Piece> order;
    const float least = std::max(film ? 0.005F : 0.009F, 0.9F * d.crumbSize);
    if (d.clods > 0.0F) for (const float r : sizes(d.clods, least, std::max(d.clodSize, least * 1.5F), 1.9F, film ? 30000U : 11000U)) { Piece p; p.kind = 'c'; p.r = r; order.push_back(p); }
    if (d.pebbles > 0.0F) for (const float r : sizes(d.pebbles, std::max(0.35F * d.pebbleSize, film ? 0.004F : 0.007F), 1.8F * d.pebbleSize, 1.5F, static_cast<std::uint32_t>((film ? 24000.0F : wall_ ? 12000.0F : 3500.0F) * std::max(1.0F, d.pebbles)))) { Piece p; p.kind = 's'; p.r = r; p.guest = pebbles[static_cast<std::size_t>(roll() * static_cast<float>(pebbles.size())) % pebbles.size()]; order.push_back(p); }
    if (d.stones > 0.0F) for (const float r : sizes(d.stones, 0.45F * d.stoneSize, 2.4F * d.stoneSize, 1.6F, static_cast<std::uint32_t>((wall_ ? 2200.0F : 900.0F) * std::max(1.0F, d.stones)))) { Piece p; p.kind = 's'; p.r = r; p.guest = stones[static_cast<std::size_t>(roll() * static_cast<float>(stones.size())) % stones.size()]; order.push_back(p); }
    std::stable_sort(order.begin(), order.end(), [](const Piece& a, const Piece& b) { return a.r > b.r; });
    // The large ones come to rest first; mud flows round them; what is small then lies on top
    std::vector<float> clay = h_; const float spread = 0.004F + 0.017F * melt_;
    for (Piece& p : order) {
        p.code = 1U + static_cast<std::uint32_t>(roll() * 1.0e6F); p.turn = roll() * kTurn; const bool stone = p.kind == 's'; settle(p, p.r, stone ? (d.stones + d.pebbles > 3.0F ? 0.0F : 0.50F) : 0.75F, stone ? 81U : 83U, p.r > 0.03F ? 5 : 7);
        p.tilt = roll(-0.5F, 0.5F) * (stone ? 0.7F : 6.0F); p.lean = roll(-0.5F, 0.5F) * (stone ? 0.7F : 6.0F); p.tint = roll(0.86F, 1.12F); if (stone) p.flat = roll(0.58F, 1.0F); p.second = std::clamp(at(second_, p.at.x, p.at.z) + (roll() < d.mix ? roll(-0.8F, 0.8F) : 0.0F), 0.0F, 1.0F);
        if (wall_ && stone) { const float any = 1.0F - d.laid; p.flat = std::lerp(roll(0.75F, 1.1F), roll(0.62F, 1.0F), d.laid); p.turn = roll(-0.35F, 0.35F) * (1.0F + 5.0F * any) + (roll() < 0.5F ? 0.5F * kTurn : 0.0F); p.tilt = 0.25F * kTurn + roll(-0.30F, 0.30F) * (1.0F + 4.5F * any); p.lean = roll(-0.5F, 0.5F) * (0.7F + 3.0F * any); }
        const float in = stone ? d.buried * roll(0.2F, 1.3F) : 0.16F + 0.30F * roll() * roll();
        if (!stone) { p.melt = std::clamp(melt_ * 1.5F - 0.45F * roll() - (p.r > 0.02F ? 0.15F : 0.0F), 0.0F, 1.0F); if (p.melt > 0.62F) { // it is mud by now: a soft hump
            const float ground0 = std::min(p.at.y, at(h_, p.at.x, p.at.z) + 0.6F * p.r), up = p.r * (0.95F - 0.45F * p.melt) * (1.0F - 0.45F * run_), wide = p.r * 1.35F; const int reach = static_cast<int>(wide / texel) + 1, cx = static_cast<int>(p.at.x / texel), cy = static_cast<int>(p.at.z / texel);
            for (int j = -reach; j <= reach; ++j) for (int i = -reach; i <= reach; ++i) { const float a = std::atan2(static_cast<float>(j), static_cast<float>(i)), q = std::sqrt(static_cast<float>(i * i + j * j)) * texel / (wide * (0.85F + 0.35F * noise3({1.3F * std::cos(a), 1.3F * std::sin(a), 1.0F}, p.code))); if (q >= 1.0F) continue; const std::size_t t = place(wrap(cx + i, n), wrap(cy + j, n)); const float w = 1.0F - q * q; clay[t] = std::max(clay[t], ground0 + 1.25F * up * w * std::sqrt(w) - 0.1F * up); top_[t] = std::max(top_[t], clay[t]); }
            p.kind = 0; continue; } p.flat = 1.0F - 0.30F * p.melt; }
        const float body = p.r * 0.72F * (wall_ && stone ? 1.0F : p.flat); p.at.y += body * (1.0F - 2.0F * in); stamp(p.at, p.r * 0.92F, body); p.wet = damp(p.at.y + 0.3F * body, patch(p.at.x, p.at.z, 0.25F, 91U));
    }
    std::erase_if(order, [](const Piece& p) { return p.kind == 0; }); pieces_ = std::move(order);
    if (melt_ > 0.0F) { // it slumps: small shapes go first; then it finds its level
        std::vector<float> low = clay; blur(low, n, static_cast<int>(spread / texel)); std::vector<float> wide = clay; blur(wide, n, static_cast<int>(0.07F / texel)); mud_ = quantile(low, 0.06F + 0.46F * run_, first, last);
        in_rows(n, [&](int y) { for (int x = 0; x < n; ++x) { const std::size_t i = place(x, y); const float px = (static_cast<float>(x) + 0.5F) * texel, pz = (static_cast<float>(y) + 0.5F) * texel, local = std::clamp(1.45F * melt_ - 0.75F * (patch(px, pz, 0.30F, 93U) - 0.25F) * (1.0F - run_), 0.45F * melt_, 1.0F); float h = std::lerp(std::max(h_[i], clay[i]), low[i], 0.96F * local);
            if (run_ > 0.0F) { const float skin = mud_ + 0.35F * (wide[i] - mud_) + 0.013F * (patch(px, pz, 0.10F, 95U) - 0.5F) + 0.0075F * (patch(px, pz, 0.036F, 97U) - 0.5F) + 0.0022F * (patch(px, pz, 0.014F, 98U) - 0.5F), k2 = 0.006F, t = std::clamp(0.5F + 0.5F * (skin - h) / k2, 0.0F, 1.0F), filled = std::lerp(h, skin, t) + k2 * t * (1.0F - t); h = std::lerp(h, filled, soft(0.0F, 0.35F, run_)); slick_[i] = t * soft(0.0F, 0.5F, run_); }
            tone_[i] = std::lerp(tone_[i], 1.0F + 0.25F * (patch(px, pz, 0.10F, 99U) - 0.5F), 0.85F * local); h_[i] = h; } });
        top_ = h_; for (Piece& p : pieces_) { if (p.kind == 'c' && run_ > 0.0F) p.at.y = std::max(p.at.y, at(h_, p.at.x, p.at.z) - 0.35F * p.r); stamp(p.at, p.r * 0.92F, 0.72F * p.r * p.flat); }
    }
    if (d.puddles > 0.0F) pool_ = quantile(h_, 0.04F + 0.80F * d.puddles, first, last);
    low_ = quantile(h_, 0.02F, first, last); high_ = std::max(high_, quantile(h_, 0.98F, first, last));
    // Twigs, chips, straw, roots and leaves on top of all
    const auto lie = [&](Piece& p, float half) { // on the two places that hold it
        const float c = std::cos(p.turn), s = std::sin(p.turn); float a = -1.0e9F, b = -1.0e9F, m = -1.0e9F; for (int i = 0; i <= 10; ++i) { const float t = static_cast<float>(i) / 5.0F - 1.0F, y = at(top_, p.at.x + c * half * t, p.at.z - s * half * t); (t < -0.1F ? a : t > 0.1F ? b : m) = std::max(t < -0.1F ? a : t > 0.1F ? b : m, y); }
        p.tilt = std::clamp(0.62F * (b - a) / std::max(half, 0.001F), -0.7F, 0.7F); p.at.y = std::max(0.5F * (a + b), m - 0.15F * std::abs(b - a)); };
    const auto litter = [&](char kind, float amount, float each, float r0, float r1, const std::vector<int>& from) { const int many = static_cast<int>(amount * S * S * part * each); for (int i = 0; i < many; ++i) { Piece p; p.kind = kind; p.code = 1U + static_cast<std::uint32_t>(roll() * 1.0e6F); p.r = r0 * std::pow(r1 / r0, roll()); p.turn = roll() * kTurn; p.tint = roll(0.75F, 1.2F); for (int t = 0; t < 12; ++t) { p.at = {roll() * S, 0, (from_ + roll() * part) * S}; if (roll() < 0.12F + soft(0.45F, 0.68F, patch(p.at.x, p.at.z, 0.5F, kind == 'l' ? 85U : 87U))) break; } if (!from.empty()) p.guest = from[static_cast<std::size_t>(roll() * static_cast<float>(from.size())) % from.size()]; lie(p, kind == 'l' ? 0.7F * p.r : p.r); p.wet = damp(p.at.y, 0.5F); pieces_.push_back(p); } };
    litter('t', d.twigs, 95.0F, 0.18F * d.twigSize, 0.75F * d.twigSize, twigs); litter('k', d.chips, 620.0F, 0.06F * d.twigSize, 0.26F * d.twigSize, {});
    litter('r', d.roots, 60.0F, 0.02F, 0.10F, {}); litter('w', d.straw, 420.0F, 0.18F * d.strawLength, 0.75F * d.strawLength, {}); litter('l', d.leaves, 170.0F, 0.35F * d.leafSize, 0.65F * d.leafSize, leaves);
    lowest_ = *std::min_element(h_.begin() + static_cast<std::ptrdiff_t>(first), h_.begin() + static_cast<std::ptrdiff_t>(last)); return true;
}

std::vector<PlantMaterial> Earth::materials(std::uint32_t size) const {
    std::vector<PlantMaterial> all; const float S = d_.size; const auto side = std::max(size, static_cast<std::uint32_t>(std::min(n_, 2048)));
    all.push_back(paint_material(side, 0.002F, [&](float u, float v) { return texel(u * S, v * S); }, S, S)); // the whole square, seen from above
    all.front().leaf = false; all.front().ages = false; all.front().relief = 0.0F; all.front().soak = 0.30F * (1.0F - 0.5F * d_.wet); for (PlantMaterial& m : loose_materials()) all.push_back(std::move(m)); return all;
}
SurfaceTexel Earth::texel(float x, float z) const {
        const float u = x / d_.size, v = z / d_.size; SurfaceTexel t; const float h = at(h_, x, z), tone = at(tone_, x, z), slick = at(slick_, x, z), spot = patch(x, z, 0.25F, 91U), wet = damp(h, spot), up = std::clamp((h - low_) / std::max(high_ - low_, 0.001F), 0.0F, 1.0F);
        t.height = h; Float3 c = soil(at(second_, x, z), tone); const float dusty = d_.dust * (1.0F - wet) * soft(0.35F, 0.75F, 0.5F * up + 0.6F * patch(x, z, 0.4F, 101U)); c = mix(c, mix(c, Float3{0.62F, 0.52F, 0.42F}, 0.12F) * 1.16F, dusty);
        const float full = wet * std::clamp(0.45F + 0.55F * d_.clay + 0.4F * d_.humus, 0.0F, 1.0F); c = soaked(c, wet * (0.75F + 0.25F * d_.clay) * (1.0F - 0.25F * slick)); if (d_.sand > 0.3F) { const float grain = tile_hash(static_cast<int>(u * static_cast<float>(n_)) / 2, static_cast<int>(v * static_cast<float>(n_)) / 2, n_ / 2, n_ / 2, salt_ + 107U), share = 0.10F * d_.sand, seen = soft(0.35F, 0.85F, d_.sand); if (grain < share) c = mix(c, Float3{0.16F, 0.15F, 0.145F}, 0.45F * seen); else if (grain < 2.0F * share) c = {1.20F * c.x, 0.88F * c.y, 0.70F * c.z}; else if (grain > 1.0F - share) c = mix(c, Float3{0.80F, 0.76F, 0.68F}, 0.04F + 0.38F * seen * seen); } // sand is broken stone of many kinds
        t.color = c;
        const float film = soft(0.55F, 1.0F, d_.wet) * full; t.roughness = std::clamp(d_.rough * (0.97F - 0.10F * d_.clay * (1.0F - d_.sand)) - 0.30F * full - 0.28F * film, 0.05F, 1.0F); t.roughness = std::lerp(t.roughness, 0.13F + 0.16F * patch(x, z, 0.05F, 103U), slick);
        const float sky = open({x, h, z}, {0, 1, 0}); t.occlusion = 0.35F + 0.65F * sky; t.color = t.color * std::lerp(std::lerp(0.40F, 1.12F, soft(0.30F, 0.97F, sky)), 0.92F, 0.6F * std::min(1.0F, d_.bedrock)); t.metal = 0.0F; return t;
}
std::vector<PlantMaterial> Earth::loose_materials() const { // of all that lies on it
    std::vector<PlantMaterial> all;
    // The skin of clods, close up; and mud that covers stones
    const auto skin = [&](bool coat) { constexpr float T = kClodTile; const auto count = [](float metres) { return std::max(2, static_cast<int>(std::lround(kClodTile / metres))); }; const std::uint32_t s2 = salt_ + (coat ? 700U : 600U);
        PlantMaterial m = paint_material(film_ ? 1024U : 512U, 0.004F, [&](float u, float v) { SurfaceTexel t; const float a = tile_clouds(u, v, 3, 3, s2), b = tile_clouds(u, v, count(0.018F), count(0.018F), s2 + 3U), c = tile_clouds(u, v, count(0.005F), count(0.005F), s2 + 5U), pit = soft(0.70F, 0.80F, tile_clouds(u, v, count(0.012F), count(0.012F), s2 + 7U)); const Grain g = grains(u, v, count(0.0065F), 0.5F * d_.crumbs, s2 + 9U), q = grains(u, v, count(0.0035F), 0.7F * d_.crumbs, s2 + 15U);
            if (coat) { t.height = 0.004F * b + 0.0012F * c; t.color = soaked(soil(0.25F * d_.mix, 0.9F + 0.2F * a), 0.80F); t.roughness = 0.12F + 0.18F * b; t.occlusion = 1.0F; return t; }
            t.height = 0.0050F * b + 0.0014F * c + std::max(0.0060F * g.height, 0.0036F * q.height) * (1.0F - 0.8F * melt_) - 0.0035F * pit * (1.0F - melt_); const float dot = tile_hash(static_cast<int>(u * 512.0F), static_cast<int>(v * 512.0F), 512, 512, s2 + 21U); float tone = 0.80F + 0.28F * b + 0.16F * c + (g.height > 0.0F ? 0.18F * (g.code - 0.4F) : 0.0F) - 0.30F * pit; if (d_.sand > 0.3F) tone *= dot < 0.05F * d_.sand ? 0.65F : dot > 1.0F - 0.05F * d_.sand ? 1.3F : 1.0F;
            t.color = d_.color * tone; const float full = d_.wet * std::clamp(0.3F + 0.7F * d_.clay, 0.0F, 1.0F); t.roughness = std::clamp(d_.rough * (0.97F - 0.08F * d_.clay) - 0.35F * soft(0.3F, 0.9F, full) - 0.15F * soft(0.6F, 1.0F, full), 0.1F, 1.0F); return t; }, T, T); m.leaf = false; m.ages = false; return m; };
    all.push_back(skin(false)); all.push_back(skin(true)); for (PlantMaterial& m : all) { m.relief = 0.0F; m.soak = 0.30F * (1.0F - 0.5F * d_.wet); } // the points already throw the shadows; crumbs light each other
    PlantMaterial straw; straw.leaf = false; straw.ages = false; straw.roughness = std::lerp(0.70F, 0.35F, d_.wet); straw.wax = 0.25F; all.push_back(std::move(straw));
    const float sheen = 1.0F - 0.55F * soft(0.05F, 0.6F, d_.wet); for (const auto& g : guests_) for (PlantMaterial m : g->materials) { m.ages = m.leaf && m.ages; if (d_.wet > 0.0F && !m.leaf) for (std::size_t i = 0; i + 3U < m.mask.texels.size() && m.mask.format == PlantMapFormat::Rgba8; i += 4U) m.mask.texels[i] = static_cast<std::uint8_t>(static_cast<float>(m.mask.texels[i]) * sheen); m.roughness *= sheen; all.push_back(std::move(m)); }
    return all;
}

void Earth::build(Builder& b, int level, const std::function<bool(const Float3&)>& keep, std::vector<Run>* runs) const {
    const auto lod = static_cast<std::size_t>(level); const float S = d_.size, half = 0.5F * S; const int g = std::max(8, static_cast<int>((film_ ? 760.0F : 400.0F) * (d_.dried > 0.0F ? 1.7F : 1.0F) * std::array<float, 4>{1, 0.5F, 0.22F, 0.07F}[lod]));
    const float ends = 0.06F + 0.3F * (high_ - low_); const auto white = [](float, float) { return pack_color({1, 1, 1}, 0.0F); };
    const auto shade = [&](std::uint32_t part, std::size_t from) { auto& v = b.parts[part].vertices; const int all = static_cast<int>(v.size() - from), rows = (all + 4095) / 4096; in_rows(std::max(rows, 1), [&](int r) { for (int i = r * 4096; i < std::min(all, (r + 1) * 4096); ++i) { PlantVertex& q = v[from + static_cast<std::size_t>(i)]; q.shade = (q.shade & 0xFFFFFF00U) | byte_of(0.30F + 0.70F * open({q.x + half, q.y, q.z + half}, unpack_normal(q.normal))); } }); };
    if (!keep) { // the earth; its light comes from the map, which has all of the relief
        const auto first = b.parts[kEarth].vertices.size(); b.sheet(kEarth, g, g, 0U, [&](float u, float v) { const float x = std::clamp(u, 0.0F, 1.0F) * S, z = std::clamp(1.0F - v, 0.0F, 1.0F) * S; return Float3{x - half, at(h_, x, z), z - half}; }, white, [](float u, float v) { return std::array<float, 2>{u, 1.0F - v}; });
        const std::uint32_t up = pack_normal({0, 1, 0}); for (std::size_t i = first; i < b.parts[kEarth].vertices.size(); ++i) b.parts[kEarth].vertices[i].normal = up;
        for (int side = 0; side < 4; ++side) b.sheet(kEarth, g, 2, 0U, [&](float u, float v) { const float t = side % 2 == 0 ? u : 1.0F - u; const Float3 p = side < 2 ? Float3{t * S, 0, side == 0 ? S : 0.0F} : Float3{side == 2 ? 0.0F : S, 0, t * S}; return Float3{p.x - half, at(h_, p.x, p.z) - (1.0F - v) * ends, p.z - half}; }, [&](float, float v) { const float s = 0.45F + 0.55F * v; return pack_color({s, s, s}, 0.0F); }, [&](float u, float v) { const float t = side % 2 == 0 ? u : 1.0F - u; return side < 2 ? std::array<float, 2>{t, (1.0F - v) * ends / S} : std::array<float, 2>{(1.0F - v) * ends / S, t}; });
    }
    const float tiny = S * std::array<float, 4>{0, 0.0035F, 0.010F, 0.030F}[lod]; const Float3 own{std::max(d_.color.x, 0.01F), std::max(d_.color.y, 0.01F), std::max(d_.color.z, 0.01F)};
    const std::size_t clods = b.parts[kClod].vertices.size(), coats = b.parts[kCoat].vertices.size(), straws = b.parts[kStraw].vertices.size(); std::vector<std::size_t> before; for (const auto& p : b.parts) before.push_back(p.vertices.size());
    std::vector<std::size_t> sofar(b.parts.size());
    for (const Piece& p : pieces_) {
        if (p.r < tiny || (keep && !keep(p.at))) continue; const Float3 at0{p.at.x - half, p.at.y, p.at.z - half}; Rolls r{p.code}; const bool solid = runs && (p.kind == 'c' || p.kind == 's'); if (solid) for (std::size_t i = 0; i < b.parts.size(); ++i) sofar[i] = b.parts[i].vertices.size();
        if (p.kind == 'c') {
            const int m = std::clamp(static_cast<int>(p.r / ((film_ ? 0.0022F : 0.0036F) * std::array<float, 4>{1, 2, 4, 9}[lod])), 3, p.r > 0.08F ? (film_ ? 96 : 56) : film_ ? 48 : 24); const Float3 tint = [&] { const Float3 c = soaked(soil(p.second, p.tint), 0.0F), w = soaked(c, p.wet * (0.75F + 0.25F * d_.clay)); return Float3{w.x / own.x, w.y / own.y, w.z / own.z}; }();
            const float du = r() * 3.0F, dv = r() * 3.0F; const std::uint32_t color = pack_color(tint, 0.0F);
            for (int side = 0; side < 6; ++side) { const auto way = [&](float u, float v) { const float s = 2.0F * u - 1.0F, t = 2.0F * v - 1.0F, a = std::tan(0.7853982F * s), c = std::tan(0.7853982F * t); switch (side) { case 0: return unit3({a, 1, -c}); case 1: return unit3({a, -1, c}); case 2: return unit3({1, c, -a}); case 3: return unit3({-1, c, a}); case 4: return unit3({a, c, 1}); default: return unit3({-a, c, -1}); } };
                b.sheet(kClod, m, m, 0U, [&](float u, float v) { Float3 q = turned(lump(p, way(u, v), 11.0F / static_cast<float>(m)), p.turn, p.tilt, p.lean); q.y *= p.flat; return q + at0; }, [&](float, float) { return color; }, [&](float u, float v) { return std::array<float, 2>{du + (u + 1.7F * static_cast<float>(side)) * 1.5F * p.r / kClodTile, dv + (1.0F - v) * 1.5F * p.r / kClodTile}; }, true, 0.02F); }
        } else if (p.kind == 's' || p.kind == 't' || p.kind == 'l') {
            const Guest& guest = *guests_[static_cast<std::size_t>(p.guest)]; const float s = p.r / guest.radius; std::size_t l = p.kind == 's' ? (p.r > 0.13F ? 0U : p.r > 0.040F ? 1U : p.r > (wall_ ? 0.017F : 0.011F) ? 2U : 3U) + (film_ && p.r > 0.011F ? 1U : 0U) : p.r > 0.03F ? 1U : 2U; l = std::min(l + lod, guest.levels.size() - 1U); const PlantLevel& from = guest.levels[l];
            const float dust = p.kind == 's' ? std::max(0.75F * d_.dust * (1.0F - p.wet), 0.0F) : 0.45F * d_.dust; const Float3 warm = mix({1, 1, 1}, own * (1.0F / std::max(0.30F * own.x + 0.59F * own.y + 0.11F * own.z, 0.01F)), 0.9F * dust); const float dark = p.tint * (1.0F - 0.38F * p.wet);
            const auto put = [&](Float3 q) { q = (q - guest.middle) * s; if (p.kind == 's') q = turned({q.x, q.y * p.flat, q.z}, p.turn, p.tilt, p.lean); else { const float y = q.y + (p.kind == 't' ? 0.55F * p.r * (guest.middle.y - guest.low) / guest.radius : (guest.middle.y - guest.low) * s + 0.0005F); const float c = std::cos(p.turn), z = std::sin(p.turn), f = std::sqrt(1.0F + p.tilt * p.tilt); q = {c * q.x / f + z * q.z, y + p.tilt * q.x, c * q.z - z * q.x / f}; } return q + at0; };
            const auto facing2 = [&](Float3 q) { if (p.kind == 's') return turned(unit3({q.x, q.y / p.flat, q.z}), p.turn, p.tilt, p.lean); const float c = std::cos(p.turn), z = std::sin(p.turn); return unit3({c * q.x + z * q.z - p.tilt * q.y, q.y, c * q.z - z * q.x}); };
            std::uint32_t material = kGuests; for (int i = 0; i < p.guest; ++i) material += static_cast<std::uint32_t>(guests_[static_cast<std::size_t>(i)]->materials.size());
            for (const PlantDraw& draw : from.draws) { auto& to = b.parts[material + draw.material]; std::unordered_map<std::uint32_t, std::uint32_t> moved; moved.reserve(draw.indexCount / 4U);
                for (std::uint32_t i = draw.firstIndex; i < draw.firstIndex + draw.indexCount; ++i) { const auto [it, fresh] = moved.try_emplace(from.indices[i], static_cast<std::uint32_t>(to.vertices.size())); if (fresh) { PlantVertex v = from.vertices[from.indices[i]]; const Float3 q = put({v.x, v.y, v.z}); const Float3 c = unpack_color(v.color); v.x = q.x; v.y = q.y; v.z = q.z; v.normal = pack_normal(facing2(unpack_normal(v.normal))); v.color = (pack_color({c.x * warm.x * dark, c.y * warm.y * dark, c.z * warm.z * dark}, 0.0F) & 0x00FFFFFFU) | (v.color & 0xFF000000U); to.vertices.push_back(v); } to.indices.push_back(it->second); } }
            if (p.kind == 's' && run_ > 0.05F && level < 3 && p.r > 0.008F) { // mud clings to its foot, thick, and ends in a soft edge
                auto& to = b.parts[kCoat]; const float coat = std::min(1.0F, 2.2F * run_), a = r() * kTurn, lean2 = r(0.2F, 1.1F), up = coat * r(-0.10F, 0.85F) * std::min(1.0F, 0.6F + 6.0F * p.r), thick = std::clamp(0.075F * p.r, 0.0012F, 0.0045F), edge = std::clamp(0.20F * p.r, 0.002F, 0.012F); const float base = std::max(p.at.y - 0.4F * p.r, at(h_, p.at.x, p.at.z));
                const auto below = [&](Float3 q) { return base + p.r * (up + lean2 * coat * ((q.x - at0.x) * std::cos(a) + (q.z - at0.z) * std::sin(a)) / p.r + 0.22F * (clouds3(q * (2.2F / p.r), p.code + 11U) - 0.5F)) - q.y; };
                std::unordered_map<std::uint32_t, std::uint32_t> moved; for (const PlantDraw& draw : from.draws) for (std::uint32_t i = draw.firstIndex; i + 2U < draw.firstIndex + draw.indexCount; i += 3U) {
                    bool any = false; for (std::uint32_t k2 = 0; k2 < 3U; ++k2) { const PlantVertex& v = from.vertices[from.indices[i + k2]]; any = any || below(put({v.x, v.y, v.z})) > -edge; } if (!any) continue;
                    for (std::uint32_t k2 = 0; k2 < 3U; ++k2) { const auto [it, fresh] = moved.try_emplace(from.indices[i + k2], static_cast<std::uint32_t>(to.vertices.size())); if (fresh) { PlantVertex v = from.vertices[from.indices[i + k2]]; const Float3 q = put({v.x, v.y, v.z}), n = facing2(unpack_normal(v.normal)); const float out = thick * (1.25F * std::sqrt(soft(-edge, 1.5F * edge, below(q))) - 0.25F) * (0.7F + 0.6F * noise3(q * 60.0F, p.code)); const Float3 w = q + n * out; const float tone = 0.88F + 0.24F * clouds3(q * 14.0F, salt_ + 211U); v.x = w.x; v.y = w.y; v.z = w.z; v.normal = pack_normal(n); v.u = (w.x + 0.6F * w.y) / kClodTile; v.v = (w.z + 0.6F * w.y) / kClodTile; v.color = pack_color({tone, tone, tone}, 0.0F); v.shade = 255U; to.vertices.push_back(v); } to.indices.push_back(it->second); } }
            }
        } else if (p.kind == 'k') { // a splinter of wood, broken at both ends
            const float w = p.r * r(0.09F, 0.24F), thin = w * r(0.35F, 0.8F), c = std::cos(p.turn), s = std::sin(p.turn), bow = r(-0.05F, 0.05F); const Float3 tone = soaked(mix({0.46F, 0.35F, 0.24F}, {0.25F, 0.18F, 0.12F}, r()) * p.tint, 0.7F * p.wet); const int around = level == 0 ? 8 : 4, steps = level == 0 ? 9 : 4;
            b.sheet(kStraw, around, steps, 0U, [&](float u, float v) { const float a = -kTurn * u, t = 2.0F * v - 1.0F, end = std::min(1.0F, 14.0F * std::min(v, 1.0F - v)), rough = 0.75F + 0.5F * noise3({1.6F * std::cos(a), 1.6F * std::sin(a), 0.6F * t}, p.code), far = p.r * (t + 0.10F * (noise3({2.0F * std::cos(a), 2.0F * std::sin(a), t > 0 ? 5.0F : 1.0F}, p.code + 1U) - 0.5F)), side = w * rough * end * std::cos(a) * (1.0F - 0.25F * v) + bow * p.r * t * t; return Float3{at0.x + c * far + s * side, at0.y + p.tilt * far + thin * (0.5F + rough * end * std::sin(a)), at0.z - s * far + c * side}; }, [&](float u, float v) { const float k = 0.62F + 0.76F * noise3({3.0F * std::cos(kTurn * u), 3.0F * std::sin(kTurn * u), 1.2F * v}, p.code + 2U); return pack_color(tone * k, 0.0F); });
        } else { // straw, or a root with its side roots
            const bool root = p.kind == 'r'; const float w = root ? std::clamp(0.030F * p.r, 0.0006F, 0.0025F) : r(0.0006F, 0.0016F); const Float3 pale = root ? mix({0.42F, 0.30F, 0.18F}, {0.24F, 0.15F, 0.09F}, r()) : mix({0.62F, 0.50F, 0.27F}, {0.40F, 0.30F, 0.17F}, r()); const Float3 tone = soaked(pale * p.tint, 0.7F * p.wet); const int steps = std::max(2, 12 >> level), sides = root ? (level == 0 ? 6 : 3) : (level == 0 ? 5 : 3);
            b.tube(kStraw, [&](float t) { Float3 q = stick(p, 2.0F * t - 1.0F); q.x -= half; q.z -= half; q.y += 0.7F * w; return q; }, w, root ? 0.3F * w : 0.75F * w, sides, steps, 0U, [&](float u, float v) { const float s = 0.75F + 0.5F * noise3({u * 5.0F, v * 9.0F, 1.0F}, p.code); return pack_color(tone * s, 0.0F); });
            if (root && level < 2) for (int i = 0; i < 5; ++i) { const float t0 = r(-0.7F, 0.9F), side2 = r() < 0.5F ? -1.0F : 1.0F, far = p.r * r(0.10F, 0.35F); const Float3 from2 = stick(p, t0), to2 = stick(p, std::min(t0 + 0.1F, 1.0F)), along = unit3(to2 - from2), out{along.z * side2, 0.05F, -along.x * side2}; b.tube(kStraw, [&](float t) { Float3 q = from2 + unit3(out + along * 0.7F) * (far * t) + along * (0.3F * far * t * t); q.x -= half; q.z -= half; q.y += 0.6F * w; return q; }, 0.5F * w, 0.15F * w, 3, 4, 0U, [&](float, float) { return pack_color(tone, 0.0F); }); }
        }
        if (solid) for (std::size_t i = 0; i < b.parts.size(); ++i) if (const auto now = b.parts[i].vertices.size(); now > sofar[i]) runs->push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(sofar[i]), static_cast<std::uint32_t>(now), at0.x, at0.z, p.r});
    }
    shade(kClod, clods); shade(kCoat, coats); shade(kStraw, straws); for (std::uint32_t i = kGuests; i < b.parts.size(); ++i) shade(i, before[i]);
}

std::shared_ptr<const PlantCrystals> Earth::water(const std::shared_ptr<const Earth>& earth) { // a sheet over the whole square; the earth hides what lies below it
    const Earth& e = *earth; if (e.d_.puddles <= 0.0F) return nullptr; auto s = std::make_shared<geo::SpecimenScene>(); s->name = "water";
    geo::SpecimenMaterial m; m.name = "water"; m.kind = geo::OpticKind::Clear; m.ior = 1.333F; m.roughness = 0.0F; m.diffuse_rough = -1.0F; m.sparkle = e.d_.ripples; m.abbe = 0.0F; const float deep = std::max(e.pool_ - e.lowest_, 0.005F); m.cloud = {(0.4F + 6.0F * e.d_.murk * e.d_.murk) * 0.12F / std::max(deep, 0.02F), 2.0F, 1.0F, 0.0F};
    const auto left = [&](float v) { return -std::log(std::clamp(v, 0.02F, 0.995F)) * 0.6F; }; const Float3 w = e.d_.water; m.absorb_a = m.absorb_b = m.absorb_c = {left(w.x * 1.6F), left(w.y * 1.6F), left(w.z * 1.6F)}; m.base = m.base2 = {0.55F * w.x, 0.55F * w.y, 0.55F * w.z}; s->materials.push_back(m);
    const float half = 0.5F * e.d_.size, tall = 0.5F * deep + 0.03F; geo::CrystalForm form; const geo::CrystalFrame f = geo::crystal_frame({0, 1, 0}); form.push_back({{0, 1, 0}, tall}); form.push_back({{0, -1, 0}, tall}); for (const Float3 n : {Float3{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}) form.push_back({{n.x * f.u.x + n.z * f.u.z, 0, n.x * f.v.x + n.z * f.v.z}, half});
    geo::add_crystal(*s, std::move(form), {0, e.pool_ - tall, 0}, f, half, tall, 0U);
    auto out = std::make_shared<PlantCrystals>(); out->scene = s; out->unit = 1.0F; const float edge = half; out->keep = [earth, edge](Float3 q) { return q.y > earth->at(earth->h_, q.x + edge, q.z + edge) - 0.01F; }; return out;
}

PlantInside Earth::inside(Float3 p) const { // darker and damper than its skin
    const float s = noise3(p * 60.0F, salt_ + 201U), other = clouds3(p * (1.0F / d_.mixSize), salt_ + 203U); PlantInside q; q.color = soaked(soil(d_.mix * soft(0.45F, 0.65F, other), 0.75F + 0.35F * s), std::max(0.45F, d_.wet)); q.stone = false; return q;
}
} // namespace dve::vegetation
