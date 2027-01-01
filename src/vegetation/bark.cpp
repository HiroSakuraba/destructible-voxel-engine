#include "bark.hpp"
#include "bark_birch.hpp"

#include <atomic>
#include <thread>

namespace dve::vegetation {
namespace {
struct Kind {
    const char* name;
    // Splits: metres between them, depth, width of the mouth; their length in spacings; how they sway or cross; how many blocks they are cut into; finer ones
    float spacing, depth, mouth, along, weave, cross, fine;
    // Plates that flake off layer by layer: metres across, times longer than wide, thickness, layers, share that has fallen
    float plate, tall, thick; int layers; float shed;
    // Loose pieces: r rolls round the trunk, s strips, h lifted plates, f flakes; per square metre, length, width, turns of curl
    char peel; float loose, reach, width, curl;
    char pores; float fibre;                         // l lines across, d diamonds, s scars; length of the fibres against their width
    std::uint32_t outer, tint, inner, deep, wood, core; float wax; int knots, thorns;
};
constexpr Kind K[] = {
    // Ridged
    {"oak", .031F, .017F, .010F, 6, .28F, .80F, .8F, .020F, 2.2F, .0012F, 2, .25F, 0, 0, 0, 0, 0, 0, 5, 0x7C7163, 0x8E887A, 0x6B4A33, 0x1E1813, 0xA98B62, 0x5C4128, 0, 1, 0},
    {"willow", .045F, .026F, .017F, 15, .55F, .30F, .7F, .030F, 4, .0014F, 2, .2F, 0, 0, 0, 0, 0, 0, 9, 0x877C6A, 0xA39B87, 0x7A5A3C, 0x1D1712, 0xB89C70, 0x7A5A3A, 0, 3, 0},
    {"ash", .036F, .017F, .013F, 7, 1.10F, .10F, .5F, .018F, 3, .0010F, 2, .2F, 0, 0, 0, 0, 0, 0, 6, 0x8C8069, 0xA09880, 0x7A6245, 0x282016, 0xC4A878, 0x8A6A44, 0, 1, 0},
    {"fir", .050F, .014F, .010F, 10, .20F, .12F, .6F, .022F, 1.6F, .0012F, 2, .3F, 0, 0, 0, 0, 0, 0, 3, 0x6F6A55, 0x857F64, 0x6E4A34, 0x201712, 0xC2A070, 0x8A6540, 0, 1, 0},
    {"cork-oak", .070F, .034F, .024F, 7, .60F, .45F, 1.0F, .040F, 1.2F, .0030F, 2, .3F, 'h', 40, .035F, .055F, .06F, 0, 2, 0x8D8272, 0xA59B88, 0x8A5C40, 0x241C16, 0xB08A5C, 0x6A4628, 0, 2, 0},
    {"honey-locust", .075F, .012F, .009F, 8, .22F, .06F, .25F, .055F, 3.5F, .0012F, 1, .15F, 's', 6, .10F, .03F, .06F, 0, 2, 0x77705F, 0x8C8572, 0x6F4E38, 0x1B1612, 0xB88A5C, 0x7C4A30, .05F, 0, 9},
    // Maples
    {"red-maple", .040F, .015F, .012F, 12, .14F, .12F, .7F, .024F, 7, .0018F, 2, .25F, 's', 26, .13F, .022F, .07F, 0, 6, 0x9A8468, 0xB0A084, 0x8A6240, 0x231810, 0xC6A67C, 0x8E6A46, 0, 1, 0},
    {"silver-maple", .028F, .010F, .008F, 14, .16F, .10F, .7F, .020F, 8, .0018F, 3, .35F, 's', 70, .15F, .021F, .11F, 0, 7, 0x8B8983, 0xA7A59E, 0x7E654F, 0x2A2622, 0xCBB08A, 0x927050, 0, 1, 0},
    {"sugar-maple", .046F, .016F, .011F, 11, .20F, .18F, .7F, .030F, 4, .0022F, 2, .35F, 's', 20, .12F, .034F, .08F, 0, 5, 0xA2917A, 0xB8AA90, 0x7C5C40, 0x20170F, 0xD0B48A, 0x977550, 0, 1, 0},
    {"norway-maple", .017F, .0065F, .0065F, 9, .55F, .18F, .3F, .014F, 3, .0006F, 1, .2F, 0, 0, 0, 0, 0, 0, 4, 0x8E908C, 0xA6A8A2, 0x8A6A50, 0x3E342A, 0xCDB28A, 0x927252, 0, 1, 0},
    {"box-elder", .024F, .009F, .008F, 7, .50F, .30F, .7F, .016F, 2.5F, .0010F, 2, .3F, 0, 0, 0, 0, 0, 0, 4, 0x776A56, 0x8D836C, 0x7A4A34, 0x35211A, 0xCDB48E, 0x94745A, 0, 1, 0},
    {"striped-maple", .10F, .0006F, .003F, 9, .10F, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 'v', 5, 0x55642C, 0x6C7A4A, 0x8F9A70, 0xD4D6CC, 0xD0B890, 0x9A7A58, .25F, 0, 0},
    // Blocks
    {"dogwood", .018F, .0085F, .0060F, 5, .35F, 1.0F, .0F, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0x857868, 0xA29A88, 0x6E5040, 0x2A211B, 0xC49E7C, 0x7E5A42, 0, 1, 0},
    {"black-gum", .042F, .024F, .012F, 10, .32F, .62F, .35F, .030F, 1.4F, .0012F, 1, .2F, 0, 0, 0, 0, 0, 0, 3, 0x7A6E5C, 0x90866F, 0x664832, 0x191410, 0xB69468, 0x70502F, 0, 1, 0},
    // Plates
    {"pine", .092F, .024F, .025F, 7, .32F, .42F, .20F, .044F, 1.5F, .0026F, 5, .27F, 'f', 60, .018F, .018F, .10F, 0, 2, 0x86796A, 0x9E9484, 0xA8602F, 0x8A4522, 0xC49A60, 0x8A5A30, 0, 1, 0},
    {"spruce", .0F, 0, 0, 0, 0, 0, 0, .017F, 1.2F, .0014F, 5, .40F, 'f', 420, .012F, .013F, .13F, 0, 1.5F, 0x6F5F50, 0x857868, 0x7E4E36, 0x2C1D16, 0xCDB080, 0x9A7850, 0, 1, 0},
    {"sycamore", .0F, 0, 0, 0, 0, 0, 0, .075F, 1.6F, .0013F, 4, .52F, 'f', 26, .035F, .035F, .14F, 0, 1, 0x7A6E58, 0x8F8A72, 0xDCD8C2, 0x4E4A3A, 0xC8AA84, 0x94704E, .05F, 2, 0},
    {"aleppo-pine", .075F, .014F, .010F, 12, .15F, .1F, .2F, .026F, .6F, .0022F, 3, .4F, 'h', 620, .016F, .040F, .10F, 0, 2, 0x8F887B, 0xAAA294, 0xB0653A, 0x4A2A1A, 0xC49A60, 0x8A5A30, 0, 1, 0},
    {"shagbark", .075F, .010F, .008F, 11, .15F, .1F, .3F, .050F, 6, .0022F, 2, .35F, 's', 60, .20F, .062F, .07F, 0, 4, 0x858077, 0x9D988C, 0x776455, 0x26211C, 0xC6A67A, 0x7C583A, 0, 1, 0},
    // Peeling
    {"cedar", .024F, .008F, .007F, 22, .12F, .03F, .9F, .013F, 16, .0011F, 3, .35F, 's', 150, .15F, .013F, .025F, 0, 16, 0x8A857A, 0xA39E8C, 0x8E4A30, 0x33190F, 0xB87850, 0x8C4A30, 0, 0, 0},
    {"redwood", .092F, .050F, .030F, 24, .17F, .02F, 1.0F, .017F, 15, .0016F, 3, .35F, 's', 46, .20F, .014F, .022F, 0, 20, 0x805E4C, 0x98806E, 0x934A2D, 0x361A10, 0xB4684A, 0x7E3A28, 0, 0, 0},
    {"sequoia", .105F, .058F, .038F, 17, .24F, .03F, 1.0F, .024F, 12, .0022F, 3, .40F, 's', 30, .17F, .020F, .030F, 0, 16, 0x8C573C, 0xA27A60, 0x9C4C2B, 0x3A1B0F, 0xB4684A, 0x7E3A28, 0, 0, 0},
    {"river-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 150, .060F, .060F, .62F, 0, .12F, 0xC9B3A4, 0xCFC4B4, 0xC67C52, 0x2F2A25, 0xC4A878, 0x7A5836, .08F, 0, 0},
    {"paperbark-maple", 0, 0, 0, 0, 0, 0, 0, .11F, .9F, .0006F, 3, .38F, 'f', 120, .060F, .050F, .62F, 'l', .3F, 0x78503A, 0x92705A, 0xA5613C, 0x40261A, 0xCBA078, 0x935F40, .35F, 1, 0},
    {"birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 26, .026F, .030F, .8F, 0, .12F, 0xD6D4CC, 0xC4BCAE, 0xD2B094, 0x2C2722, 0xC4A878, 0x7A5836, .15F, 0, 0},
    {"old-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 170, .016F, .022F, .55F, 0, .12F, 0xD3D3CF, 0xC0BEB4, 0xD0BCA4, 0x2A2520, 0xC4A878, 0x7A5836, .10F, 0, 0},
    {"paper-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 100, .036F, .040F, .70F, 0, .12F, 0xC2C2C3, 0xA9A8A8, 0xBCA590, 0x221E1B, 0xC4A878, 0x7A5836, .15F, 0, 0},
    {"gray-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 2, .012F, .016F, .5F, 0, .12F, 0xDCDCD4, 0xBDBCB2, 0xC2B49C, 0x28241E, 0xC4A878, 0x7A5836, .08F, 0, 0},
    {"yellow-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 1500, .015F, .016F, .60F, 0, .12F, 0xBCA47C, 0xCDBD9C, 0xBCA47C, 0x33261A, 0xC4A878, 0x7A5836, .25F, 0, 0},
    {"golden-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 45, .024F, .030F, .70F, 0, .12F, 0xAF9A74, 0xD4CDBB, 0xB99468, 0x33261A, 0xC4A878, 0x7A5836, .45F, 0, 0},
    {"old-yellow-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 1500, .026F, .014F, .35F, 0, .12F, 0x968D80, 0x7F776C, 0x94806C, 0x231E19, 0xC4A878, 0x7A5836, .05F, 0, 0},
    {"black-birch", 0, 0, 0, 0, 0, 0, 0, 0, 1, .0007F, 0, 0, 'r', 0, .02F, .02F, .3F, 0, .12F, 0x90795C, 0x74614A, 0x7E5440, 0x1C1512, 0xC4A878, 0x7A5836, .06F, 0, 0},
    // Smooth
    {"cherry", .30F, .004F, .004F, 3, .4F, .1F, 0, .16F, .5F, .0006F, 2, .2F, 'r', 8, .03F, .05F, .7F, 'l', .10F, 0x6E5048, 0x85706A, 0x8A5238, 0x38241E, 0xBE8A5E, 0x7E4A2E, .45F, 1, 0},
    {"aspen", 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, .12F, 0xC4C6BC, 0xB2B5A6, 0xB9AE94, 0x1D1B1A, 0xD6C4A0, 0xA68A64, .06F, 0, 0},
    {"young-aspen", 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, .12F, 0xD9DBDC, 0xCACBCC, 0xC4B8A0, 0x24201E, 0xD6C4A0, 0xA68A64, .12F, 0, 0},
    {"old-aspen", 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, .12F, 0xA09380, 0x97948F, 0xA8957A, 0x231F1D, 0xD6C4A0, 0xA68A64, 0, 0, 0},
    {"beech", 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 's', .25F, 0x8D8C82, 0xA3A296, 0x7A6C58, 0x3A342C, 0xBE9F74, 0x77573A, .06F, 3, 0},
    {"hackberry", 0, 0, 0, 0, 0, 0, 0, .16F, 2.0F, .0006F, 2, .2F, 0, 0, 0, 0, 0, 0, 1.6F, 0x7E7364, 0x968B7A, 0x6E5D4A, 0x33291F, 0xCDB78E, 0x9A8058, 0, 2, 0},
    {"eucalyptus", 0, 0, 0, 0, 0, 0, 0, .070F, 9.0F, .0016F, 4, .46F, 's', 5, .30F, .045F, .10F, 0, 3, 0x8E8678, 0xA69E90, 0xC79E74, 0x4E3A2C, 0xB88A68, 0x7E4A36, .10F, 2, 0},
    {"rainbow-eucalyptus", 0, 0, 0, 0, 0, 0, 0, .055F, 11.0F, .0010F, 5, .55F, 's', 3, .25F, .035F, .20F, 0, 2, 0x6F8A4E, 0x7C8F5C, 0x9CB86A, 0x3A3A44, 0xC09A78, 0x8A5A44, .25F, 0, 0},
    // Dead
    {"rotten", .036F, .016F, .012F, 8, .35F, .5F, .8F, .026F, 3, .0024F, 3, .55F, 'f', 50, .030F, .024F, .08F, 0, 6, 0x4E4034, 0x65513E, 0x5E3820, 0x15100C, 0x6B4A2E, 0x24180F, 0, 2, 0},
    {"driftwood", .012F, .0030F, .0028F, 24, .12F, 0, .8F, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0x9A9489, 0xB4AEA2, 0x8A7C68, 0x4B463F, 0xA09784, 0x6B6355, 0, 3, 0}};

// How much of the relief is ridges that part and join again
float ridged(std::string_view n) {
    static constexpr std::pair<std::string_view, float> kRidged[] = {{"oak", .62F}, {"willow", 1.0F}, {"ash", 1.0F}, {"cork-oak", .75F}, {"red-maple", .45F}, {"norway-maple", .95F}, {"box-elder", .9F}, {"fir", .6F}, {"black-gum", .35F}, {"sugar-maple", .4F}, {"rotten", .8F}, {"silver-maple", .3F}, {"honey-locust", .25F}, {"dogwood", .0F}, {"redwood", .85F}, {"sequoia", .95F}};
    for (const auto& [name, v] : kRidged) if (n == name) return v; return 0.0F;
}
const Kind* find(const std::string& name) { const std::string n = name == "maple" ? "sugar-maple" : name; const auto it = std::find_if(std::begin(K), std::end(K), [&](const Kind& k) { return n == k.name; }); return it == std::end(K) ? nullptr : &*it; }
void rows(std::size_t n, const std::function<void(std::size_t)>& row) {
    std::atomic<std::size_t> next{0}; const auto work = [&] { for (std::size_t y = next++; y < n; y = next++) row(y); };
    std::vector<std::jthread> workers; for (int i = 0; i < 5; ++i) workers.emplace_back(work); work();
}
float around(float d, float size) { return d - size * std::round(d / size); }

// Lines that open where the skin is pulled hardest and take the pull off what is beside them. That spaces them.
struct Point { float x, y, w; };
struct Split { std::vector<Point> points; float depth, mouth, shoulder; };
class Skin {
public:
    Skin(float wide, float tall, float cell) : w_(wide), h_(tall), nx_(std::max(16, static_cast<int>(wide / cell))), ny_(std::max(16, static_cast<int>(tall / cell))), eased_(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_), 0.0F), open_(eased_.size(), 0) {}
    // direction(x, y): of the grain there; `sway`: how far a line may leave it
    void open(std::vector<Split>& out, const std::function<float(float, float)>& direction, float spacing, float along, float sway, float mouth, float depth, bool across, Rolls& roll, std::uint32_t salt) {
        std::fill(eased_.begin(), eased_.end(), 0.0F);
        const float step = std::max(spacing * 0.10F, w_ / static_cast<float>(nx_)); const int tries = static_cast<int>(14.0F * w_ * h_ / (spacing * spacing));
        for (int i = 0; i < tries; ++i) {
            const Point seed{roll() * w_, roll() * h_, 0.0F}; if (eased_[cell(seed.x, seed.y)] > 0.30F || (across && open_[cell(seed.x, seed.y)] != 0)) continue;
            Split s; s.depth = depth * roll(0.65F, 1.15F); s.mouth = mouth; s.shoulder = spacing; const float side = roll() < 0.5F ? -1.0F : 1.0F; std::array<std::vector<Point>, 2> arms;
            std::array<bool, 2> met{false, false}; const bool joins = across || roll() < 0.75F;
            for (int arm = 0; arm < 2; ++arm) {
                Point p = seed; const float far = across ? spacing * 3.0F : spacing * along * roll(0.25F, 1.0F) * 0.5F; float gone = 0.0F; const float back = arm == 0 ? 1.0F : -1.0F;
                while (gone < far) {
                    // Lines sway from side to side of the grain; the finer jag is where fibres tear
                    const float t = noise3({p.x / (spacing * 1.6F), p.y / (spacing * 2.6F), side * 7.0F}, salt) - 0.5F, jag = noise3({p.x / (spacing * 0.22F), p.y / (spacing * 0.22F), 3.0F}, salt + 5U) - 0.5F; const float a = direction(p.x, p.y) + (across ? 1.5708F + 0.5F * t : 0.0F) + sway * (0.55F * side + 1.6F * t) * (across ? 0.3F : 1.0F) + 1.1F * jag;
                    p.x += back * std::sin(a) * step; p.y += back * std::cos(a) * step; gone += step; const std::size_t c = cell(p.x, p.y); arms[static_cast<std::size_t>(arm)].push_back({p.x, p.y, 1.0F});
                    if ((gone > step * (across ? 0.5F : 3.0F)) && open_[c] != 0) { met[static_cast<std::size_t>(arm)] = true; break; } // runs into another
                    if (!joins && gone > step * 3.0F && eased_[c] > 0.86F) break;
                }
            }
            for (std::size_t j = arms[1].size(); j-- > 0U;) s.points.push_back(arms[1][j]);
            s.points.push_back({seed.x, seed.y, 1.0F}); for (const Point& p : arms[0]) s.points.push_back(p);
            if (s.points.size() < 4U) continue;
            const float count = static_cast<float>(s.points.size() - 1U);
            for (std::size_t j = 0; j < s.points.size(); ++j) { const float t = static_cast<float>(j) / count; Point& p = s.points[j]; const float free0 = met[1] ? 1.0F : t, free1 = met[0] ? 1.0F : 1.0F - t; p.w = std::min(1.0F, 3.2F * std::min(free0, free1) + 0.12F) * (0.6F + 0.8F * noise3({p.x / spacing, p.y / spacing, 9.0F}, salt + 9U)); mark(p, across ? spacing * 0.7F : spacing); }
            fresh_.clear(); for (std::size_t j = 0; j + 1U < s.points.size(); ++j) for (int m = 0; m < 4; ++m) { const float t = static_cast<float>(m) * 0.25F, x = std::lerp(s.points[j].x, s.points[j + 1U].x, t), y = std::lerp(s.points[j].y, s.points[j + 1U].y, t), cx = w_ / static_cast<float>(nx_), cy = h_ / static_cast<float>(ny_); for (const auto& [a, b] : {std::pair{0.0F, 0.0F}, {cx, 0.0F}, {-cx, 0.0F}, {0.0F, cy}, {0.0F, -cy}}) fresh_.push_back(cell(x + a, y + b)); } for (const auto c : fresh_) open_[c] = 1;
            out.push_back(std::move(s));
        }
    }
private:
    float w_, h_; int nx_, ny_; std::vector<float> eased_; std::vector<std::uint8_t> open_; std::vector<std::size_t> fresh_;
    std::size_t cell(float x, float y) const { x -= w_ * std::floor(x / w_); y -= h_ * std::floor(y / h_); return static_cast<std::size_t>(std::min(static_cast<int>(y / h_ * static_cast<float>(ny_)), ny_ - 1)) * static_cast<std::size_t>(nx_) + static_cast<std::size_t>(std::min(static_cast<int>(x / w_ * static_cast<float>(nx_)), nx_ - 1)); }
    void mark(const Point& p, float reach) {
        const float cx = w_ / static_cast<float>(nx_), cy = h_ / static_cast<float>(ny_); const int rx = static_cast<int>(reach / cx) + 1, ry = static_cast<int>(reach / cy) + 1;
        for (int j = -ry; j <= ry; ++j) for (int i = -rx; i <= rx; ++i) { const float d = std::sqrt(static_cast<float>(i * i) * cx * cx + static_cast<float>(j * j) * cy * cy) / reach; if (d < 1.0F) { float& e = eased_[cell(p.x + static_cast<float>(i) * cx, p.y + static_cast<float>(j) * cy)]; e = std::max(e, 1.0F - d); } }
    }
};
bool color_setting(std::map<std::string, std::string>& settings, const char* key, Float3& color, std::string* error) {
    const auto it = settings.find(key); if (it == settings.end()) return true; const std::string& s = it->second; char* end = nullptr; const auto v = std::strtoul(s.c_str() + (s.starts_with("#") ? 1 : 0), &end, 16);
    if (*end != '\0' || s.size() != (s.starts_with("#") ? 7U : 6U)) { set_error(error, std::string(key) + " must look like #8a7c60"); return false; }
    color = hex(static_cast<std::uint32_t>(v)); settings.erase(it); return true;
}
} // namespace

std::vector<std::string> bark_names() { std::vector<std::string> n; for (const Kind& k : K) n.emplace_back(k.name); return n; }

bool Bark::grow(const std::string& name, std::map<std::string, std::string>& settings, float w, float h, bool film, bool twig, std::uint32_t size, std::uint32_t seed, std::string* error) {
    const Kind* found = find(name); if (found == nullptr) { std::string known; for (const Kind& k : K) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no bark is called '" + name + "'; there are " + known); return false; }
    Kind k = *found; wide = w; tall = h; n_ = size; std::uint32_t mixed = seed * 811U + 5U; for (const char c : name) mixed = mixed * 31U + static_cast<std::uint32_t>(c); const std::uint32_t salt = mixed & 0xFFFFFU; Rolls roll{salt};
    float depth = 1, spacing = 1, cross = 1, weave = 1, shed = 1, peel = 1, curl = 1, follow = 0.6F, age = twig ? 0.45F : 1.0F, weather = 0.5F, algae = 0.25F, thornScale = 1, knotCount = -1, thornCount = -1, fall = 1, reach = 1;
    outside = hex(k.outer); inside = hex(k.inner); Float3 tint = hex(k.tint), deep = hex(k.deep); wood = hex(k.wood); core = hex(k.core);
    if (!take_number(settings, "bark_depth", depth, 0, 4, error) || !take_number(settings, "bark_spacing", spacing, 0.15F, 6, error) || !take_number(settings, "bark_blocks", cross, 0, 4, error) || !take_number(settings, "bark_weave", weave, 0, 4, error) || !take_number(settings, "bark_shed", shed, 0, 2.5F, error) || !take_number(settings, "bark_loose", peel, 0, 6, error) || !take_number(settings, "bark_curl", curl, 0, 4, error) ||
        !take_number(settings, "bark_reach", reach, 0.1F, 5, error) || !take_number(settings, "bark_age", age, 0, 1, error) || !take_number(settings, "bark_follow", follow, 0, 0.95F, error) || !take_number(settings, "bark_weather", weather, 0, 1, error) || !take_number(settings, "bark_algae", algae, 0, 1, error) || !take_number(settings, "bark_twist", twist, -2, 2, error) || !take_number(settings, "bark_layers", fall, 0, 3, error) || !take_number(settings, "knots", knotCount, 0, 40, error) || !take_number(settings, "thorns", thornCount, 0, 200, error) || !take_number(settings, "thorn_size", thornScale, 0.1F, 5, error) ||
        !color_setting(settings, "bark_color", outside, error) || !color_setting(settings, "bark_tint", tint, error) || !color_setting(settings, "bark_inner", inside, error) || !color_setting(settings, "bark_crack", deep, error)) return false;
    // Young bark is thin and hardly split; the scale of a twig is its own
    const float scale = std::min(1.0F, twig ? 0.16F : std::sqrt(wide / 0.95F)) * spacing; k.spacing *= scale; k.mouth *= scale; k.depth *= scale * depth * (0.15F + 0.85F * age); k.plate *= scale; k.thick *= scale * fall; k.reach *= scale * reach; k.width *= scale; k.shed = std::clamp(k.shed * shed, 0.0F, 0.95F);
    if (age < 0.35F) k.fine = 0.0F;
    rough_ = 0.86F; wax_ = k.wax; reach_ = 0.012F;

    std::optional<BirchSkin> birch; if (const BirchLook* look = birch_look(k.name)) { birch.emplace(*look, wide, tall, scale, age, shed, depth, salt + 1000U); birch->skin = outside; birch->skin2 = tint; birch->fresh = inside; birch->corkDeep = deep; }

    // Knots: the grain runs round them as water runs round a post
    const int many = knotCount >= 0.0F ? static_cast<int>(knotCount) : twig ? 1 : k.knots;
    for (int i = 0; i < many; ++i) { BarkKnot q; q.x = roll() * wide; q.y = tall * (0.12F + 0.76F * (static_cast<float>(i) + roll()) / static_cast<float>(many)); q.radius = std::min(wide * 0.10F, 0.085F) * roll(0.45F, 1.0F); q.swell = q.radius * roll(0.15F, 0.55F); q.hollow = roll() < 0.35F ? q.radius * roll(0.2F, 0.6F) : 0.0F; knots.push_back(q); }
    const auto stream = [&](float x, float y) { // across and along the grain
        float s = x + 0.12F * std::min(wide, 0.6F) * (noise3({std::cos(kTurn * x / wide) * 1.2F, std::sin(kTurn * x / wide) * 1.2F, std::sin(kTurn * y / tall) * tall / wide * 1.2F}, salt + 3U) - 0.5F), t = y; if (twist != 0.0F) s += std::round(twist * tall / wide * 0.6F) * wide * y / tall;
        for (const BarkKnot& q : knots) { const float dx = around(x - q.x, wide), dy = around(y - q.y, tall), d2 = dx * dx + dy * dy, r2 = q.radius * q.radius, f = r2 / std::max(d2, r2) * soft(0.5F * wide, 0.2F * wide, std::sqrt(d2)); s -= dx * f; t += dy * f * 0.6F; }
        return std::array<float, 2>{s, t};
    };
    const auto grain = [&](float x, float y) { // the way along which `across` does not change
        const float e = 0.004F * std::max(scale, 0.2F); const float gx = stream(x + e, y)[0] - stream(x - e, y)[0], gy = stream(x, y + e)[0] - stream(x, y - e)[0]; const float a = std::atan2(-gy, gx); return std::clamp(a, -1.5F, 1.5F);
    };

    // Splits, the old deep ones first
    std::vector<Split> splits; if (k.spacing > 0.0F && k.pores != 'v' && k.name != std::string_view("dogwood")) {
        Skin skin(wide, tall, std::max(k.spacing * 0.055F, std::max(wide, tall) / 1400.0F));
        skin.open(splits, grain, k.spacing, k.along, std::min(k.weave, 0.42F) * weave, k.mouth, k.depth, false, roll, salt + 11U);
        if (k.cross * cross > 0.0F) skin.open(splits, grain, k.spacing * 1.05F / std::max(0.3F, k.cross * cross), 2.4F, std::min(k.weave, 0.42F), k.mouth * 0.62F, k.depth * 0.72F * std::min(1.0F, 0.45F + 0.6F * k.cross), true, roll, salt + 21U);
        if (k.fine > 0.0F) skin.open(splits, grain, k.spacing * 0.42F, k.along * 0.8F, std::min(k.weave, 0.42F) * 0.8F, k.mouth * 0.32F, k.depth * 0.26F * k.fine, false, roll, salt + 31U);
        if (k.fine * k.cross * cross > 0.0F) skin.open(splits, grain, k.spacing * 0.40F, 1.6F, 0.4F, k.mouth * 0.20F, k.depth * 0.14F * k.fine, true, roll, salt + 41U);
    }

    // Pieces that hang loose, where the bark is split or thin
    if (k.peel != 0 && !twig) {
        const float wanted = k.loose * peel * age * wide * tall / std::max(scale * scale, 0.05F); 
        for (int tries = 0; tries < 60000 && static_cast<float>(peels.size()) < std::min(wanted, film ? 4000.0F : 700.0F); ++tries) {
            BarkPeel p; p.x = roll() * wide; p.y = roll() * tall; const float crowd = clouds3({p.x / (k.width * 5.0F), p.y / (k.width * 6.0F), 0.0F}, salt + 51U); if (birch ? roll() > birch->curls(p.x / wide, p.y / tall) : crowd < roll(0.25F, 0.62F)) continue; { bool held = false; for (const BarkKnot& q : knots) { const float dx = around(p.x - q.x, wide), dy = around(p.y - q.y, tall); held = held || dx * dx + dy * dy < 3.2F * q.radius * q.radius; } if (held) continue; }
            const float big = 0.45F + 1.5F * std::pow(roll(), 3.0F); p.length = k.reach * big * roll(0.8F, 1.3F); p.width = k.width * big * roll(0.7F, 1.3F); p.curl = k.curl * curl * roll(0.35F, 1.4F); p.lift = roll(0.05F, 0.35F); p.cone = roll(-0.5F, 0.5F) * (k.peel == 's' ? 0.3F : 1.0F); p.thick = std::max(k.thick, 0.0005F) * (k.peel == 's' ? 1.6F : k.peel == 'h' ? 1.8F : 0.7F); p.code = static_cast<std::uint32_t>(roll() * 4.0e9F); const float along = grain(p.x, p.y);
            // turn: the way from the edge that holds to the free one, 0 up the trunk
            if (k.peel == 'r') p.turn = (roll() < 0.5F ? 1.5708F : -1.5708F) + roll(-0.35F, 0.35F); else if (k.peel == 's') p.turn = along + (roll() < 0.68F ? 3.14159F : 0.0F) + roll(-0.10F, 0.10F); else if (k.peel == 'h') p.turn = along + 3.14159F + roll(-0.25F, 0.25F); else p.turn = roll() * kTurn;
            peels.push_back(p);
        }
    }
    const int spikes = thornCount >= 0.0F ? static_cast<int>(thornCount) : twig ? 0 : static_cast<int>(static_cast<float>(k.thorns) * wide * tall / 0.5F);
    for (int i = 0; i < spikes; ++i) thorns.push_back({roll() * wide, tall * roll(0.05F, 0.98F), 0.115F * thornScale * roll(0.6F, 1.3F), static_cast<std::uint32_t>(roll() * 4.0e9F)});

    // ---- Onto the map ----
    const std::size_t n = n_; const float fx = static_cast<float>(n) / wide, fy = static_cast<float>(n) / tall; std::vector<float> cut(n * n, 0.0F), near(n * n, 1.0F), bare(n * n, 0.0F);
    const auto stampIn = [&](std::size_t from, std::size_t to, float x, float y, float r, const auto& put) { const int x0 = static_cast<int>(std::floor((x - r) * fx)), x1 = static_cast<int>(std::ceil((x + r) * fx)), y0 = static_cast<int>(std::floor((y - r) * fy)), y1 = static_cast<int>(std::ceil((y + r) * fy)); const int m = static_cast<int>(n);
        for (int j = y0; j <= y1; ++j) { const auto line = static_cast<std::size_t>((j % m + m) % m); if (line >= from && line < to) for (int i = x0; i <= x1; ++i) put(line * n + static_cast<std::size_t>((i % m + m) % m), (static_cast<float>(i) + 0.5F) / fx - x, (static_cast<float>(j) + 0.5F) / fy - y); } };
    const auto stamp = [&](float x, float y, float r, const auto& put) { stampIn(0U, n, x, y, r, put); };
    rows(24U, [&](std::size_t band) { const std::size_t from = band * n / 24U, to = (band + 1U) * n / 24U; for (const Split& s : splits) {
        const float shoulder = std::max(std::min(s.shoulder * 0.50F, s.mouth * 3.2F), s.mouth * 0.7F);
        for (std::size_t i = 0; i + 1U < s.points.size(); i += 2U) {
            const Point a = s.points[i], b = s.points[std::min(i + 2U, s.points.size() - 1U)]; const float dx = b.x - a.x, dy = b.y - a.y, l2 = std::max(dx * dx + dy * dy, 1.0e-12F), mx = 0.5F * (a.x + b.x), my = 0.5F * (a.y + b.y);
            stampIn(from, to, mx, my, shoulder + 0.5F * std::sqrt(l2), [&](std::size_t c, float ox, float oy) {
                const float px = ox + mx - a.x, py = oy + my - a.y, t = std::clamp((px * dx + py * dy) / l2, 0.0F, 1.0F), d = std::sqrt((px - dx * t) * (px - dx * t) + (py - dy * t) * (py - dy * t)), open = std::lerp(a.w, b.w, t), half = std::max(0.5F * s.mouth * open, 0.35F / fx), depthHere = s.depth * std::min(1.0F, 0.25F + open);
                // Steep walls and a floor; the ridge between is rounded towards them
                const float wild = k.along > 15.0F ? 0.30F : 0.75F, rag = half * (1.075F - 0.5F * wild + wild * noise3({(ox + mx) / (s.mouth * 0.45F), (oy + my) / (s.mouth * 0.9F * std::max(1.0F, k.along / 9.0F)), 5.0F}, salt + 97U)), wall = soft(rag * 1.30F, rag * 0.15F, d), q = std::clamp(1.0F - d / shoulder, 0.0F, 1.0F), round = 0.42F * q * q; cut[c] = std::max(cut[c], depthHere * std::min(1.0F, wall * 0.62F + round * 1.0F)); near[c] = std::min(near[c], d / shoulder);
            });
        }
    } });
    for (const BarkPeel& p : peels) { // what the piece covered is fresh
        const float r = 0.62F * std::max(p.length, p.width), ax = std::sin(p.turn), ay = std::cos(p.turn);
        stamp(p.x + ax * p.length * 0.5F, p.y + ay * p.length * 0.5F, r, [&](std::size_t c, float ox, float oy) { const float q = (ox * ax + oy * ay) / (0.5F * p.length), z = (ox * ay - oy * ax) / (0.5F * p.width), rag = 0.30F * (noise3({ox / (0.2F * p.width), oy / (0.2F * p.width), 0.0F}, p.code) - 0.5F); bare[c] = std::max(bare[c], soft(1.02F, 0.86F, std::max(std::abs(q), std::abs(z)) + rag) * (k.peel == 'h' ? 0.25F : 1.0F)); });
    }


    height_.resize(n * n); color_.resize(n * n);
    const auto period = [](float length, float each) { return std::max(1, static_cast<int>(std::lround(length / std::max(each, 1.0e-4F)))); };
    const int px = period(wide, k.plate), py = period(tall, k.plate * k.tall), gx = period(wide, 0.0016F * std::max(scale, 0.35F)), gy = period(tall, 0.0016F * std::max(scale, 0.35F) * std::max(k.fibre, 0.12F)), cx = period(wide, 0.16F * std::max(scale, 0.2F)), cy = period(tall, 0.22F * std::max(scale, 0.2F));
    const float ridges = ridged(k.name); const int rx = period(wide, k.spacing * 0.95F), ry = period(tall, k.spacing * (k.weave > 0.9F ? 4.2F : 1.2F + 0.32F * k.along));
    const float mapScale = 0.02F * std::max(scale, 0.25F); const int bx = period(wide, mapScale), by = period(tall, mapScale);
    rows(n, [&](std::size_t j) {
        const float y = (static_cast<float>(j) + 0.5F) / fy;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t c = j * n + i; const float x = (static_cast<float>(i) + 0.5F) / fx; const auto [s, t] = stream(x, y); const float su = s / wide, sv = t / tall, u = x / wide, v = y / tall;
            const float large = tile_clouds(u, v, cx, cy, salt + 61U), mid = tile_clouds(u, v, bx, by, salt + 63U), fibre = tile_noise(su * static_cast<float>(gx), sv * static_cast<float>(gy), gx, gy, salt + 65U), coarse = tile_noise(su * static_cast<float>(gx / 3 + 1), sv * static_cast<float>(gy / 3 + 1), gx / 3 + 1, gy / 3 + 1, salt + 67U), speck = tile_noise(u * static_cast<float>(gx), v * static_cast<float>(period(tall, 0.0016F)), gx, period(tall, 0.0016F), salt + 69U);
            float z = 0.0F, fresh = 0.0F, seam = 0.0F, plateTone = 0.5F;
            // Plates in layers: what has fallen shows the one below
            if (k.layers > 0) {
                int left = 0; Cells top; const float bend = 0.55F * (mid - 0.5F) + 0.18F * (fibre - 0.5F);
                float slipX = 0.0F, slipY = 0.0F, held = 0.0F;
                for (int l = 0; l < k.layers; ++l) { // `bark_follow`: a plate copies the one below, slips a little and breaks a little differently
                    const bool copy = follow > 0.0F; const float ox = tile_hash(l, 1, 99, 9, salt + 71U), oy = tile_hash(l, 2, 99, 9, salt + 72U); if (copy && l > 0) { slipX += 1.2F * (1.0F - follow) * (ox - 0.5F); slipY += 1.2F * (1.0F - follow) * (oy - 0.5F); }
                    Cells q = tile_cells(copy ? su * static_cast<float>(px) + bend + slipX : (su + ox) * static_cast<float>(px) + bend, copy ? sv * static_cast<float>(py) + bend * 0.8F + slipY : (sv + oy) * static_cast<float>(py) + bend * 0.8F, px, py, salt + 75U + (copy ? 0U : static_cast<std::uint32_t>(l) * 7U), 0.95F);
                    if (copy) { const float own = tile_hash(static_cast<int>(q.code * 997.0F), l, 997, 99, salt + 81U) - 0.5F; held = l == 0 ? own : follow * held + std::sqrt(1.0F - follow * follow) * own; q.code = std::clamp(0.5F + held, 0.0F, 1.0F); }
                    if (l > 0 && q.code < k.shed * (0.45F + 1.1F * large) * (0.7F + 0.5F * static_cast<float>(l) / static_cast<float>(k.layers))) break; // gone, and all that lay on it
                    ++left; top = q;
                }
                const float gap = top.second - top.first, gone = 1.0F - static_cast<float>(left) / static_cast<float>(k.layers); const float edge = soft(0.16F, 0.0F, gap);
                z += k.thick * (static_cast<float>(left) + 0.55F * soft(0.30F, 0.05F, gap) * (0.4F + 1.2F * top.code)) - k.thick * 0.9F * soft(0.05F, 0.0F, gap); // edges lift
                fresh = gone > 0.0F ? std::pow(gone, 0.7F) * (0.25F + 0.75F * tile_hash(static_cast<int>(top.code * 997.0F), left, 997, 9, salt + 79U)) : 0.0F; seam = edge; plateTone = top.code;
            }
            if (bare[c] > 0.0F) { z -= bare[c] * std::max(k.thick * 1.2F, 0.0006F); fresh = std::max(fresh, bare[c] * 0.85F); }
            if (ridges > 0.0F) {
                // Distance to the line where a slow noise crosses zero, so that furrows stay narrow where it is flat
                const auto furrow = [&](int nx, int ny, std::uint32_t q) {
                    const auto f = [&](float a, float b) { return tile_noise(a, b, nx, ny, q) + 0.35F * tile_noise(a * 2.0F, b * 2.0F, nx * 2, ny * 2, q + 1U) + 0.12F * tile_noise(a * 5.0F, b * 4.0F, nx * 5, ny * 4, q + 2U) - 0.735F; };
                    const float a = su * static_cast<float>(nx) + 0.22F * (mid - 0.5F), b = sv * static_cast<float>(ny), v0 = f(a, b), ga = (f(a + 0.06F, b) - v0) / 0.06F, gb = (f(a, b + 0.06F) - v0) / 0.06F; return std::abs(v0) / (std::sqrt(ga * ga + gb * gb) + 0.12F);
                };
                float main = 0.0F, low = 0.0F, back = 0.0F;
                if (k.weave > 0.9F) { // ridges that cross like a net and leave lozenges between them
                    const auto line = [&](float a) { return std::abs(a - std::round(a)); }; const float warp = 1.5F * (large - 0.5F) + 0.34F * (mid - 0.5F) + 0.14F * (fibre - 0.5F), a = su * static_cast<float>(rx) + warp, b = sv * static_cast<float>(ry) + 0.30F * (tile_clouds(u, v, by / 3 + 1, by / 3 + 1, salt + 107U) - 0.5F); const auto shut = [&](std::uint32_t q) { return 0.18F * soft(0.78F, 0.92F, tile_noise(su * static_cast<float>(rx), sv * static_cast<float>(ry * 2), rx, ry * 2, q)); }; main = std::min(line(a + b) + shut(salt + 108U), line(a - b + 0.25F * (mid - 0.5F)) + shut(salt + 109U)); /* here and there a groove closes */ low = soft(0.13F, 0.26F, main); back = soft(0.0F, 0.24F, main);
                } else { main = furrow(rx, ry, salt + 101U); low = soft(0.15F, 0.03F, main); back = soft(0.40F, 0.0F, main); }
                const float small = soft(0.08F, 0.0F, furrow(rx * 2, ry * 2, salt + 105U)); low *= 0.80F + 0.4F * (fibre - 0.5F); // floor, round back, finer ones
                cut[c] = std::max(cut[c] * (1.0F - 0.35F * ridges), k.depth * ridges * std::min(1.0F, 0.62F * low + 0.34F * back + 0.20F * small * (1.0F - low)));
            }
            if (k.name == std::string_view("dogwood")) { // square blocks, rounded, no two alike
                const int nx = period(wide, k.spacing), ny = period(tall, k.spacing * 1.1F); const Cells q = tile_cells(su * static_cast<float>(nx) + 0.30F * (mid - 0.5F) + 0.10F * (coarse - 0.5F), sv * static_cast<float>(ny) + 0.10F * (fibre - 0.5F), nx, ny, salt + 111U, 0.62F);
                const float gap = q.second - q.first; cut[c] = k.depth * std::min(1.0F, 0.75F * soft(0.17F, 0.04F, gap) + 0.30F * soft(0.60F, 0.05F, gap) + 0.12F * q.code); plateTone = q.code;
            }
            const float down = cut[c] / std::max(k.depth, 1.0e-6F); z -= cut[c]; const float rough = std::min(k.fibre, 6.0F) / 6.0F;
            z += (0.0011F * rough * (coarse - 0.5F) + 0.0006F * (0.3F + rough) * (fibre - 0.5F) + 0.0035F * (mid - 0.5F) * (0.2F + 0.8F * age) * (k.pores == 0 ? 1.0F : 0.25F) + 0.00025F * (speck - 0.5F)) * std::max(scale, 0.25F);
            // Colour: grey where it has stood in the weather for long, the inner colour where a piece just fell and on the walls of splits
            const float grey = weather * (0.45F + 0.8F * large) * (1.0F - fresh); Float3 color = mix(outside, tint, std::clamp(grey + 0.35F * (coarse - 0.5F), 0.0F, 1.0F)) * (0.80F + 0.18F * plateTone + 0.30F * (fibre - 0.5F) * (0.4F + 0.6F * rough) + 0.24F * (mid - 0.5F) + 0.16F * (speck - 0.5F));
            color = mix(color, inside * (0.72F + 0.5F * fibre + 0.25F * (mid - 0.5F)), std::clamp(0.92F * fresh, 0.0F, 1.0F)); color = mix(color, inside * (0.55F + 0.35F * fibre), 0.65F * soft(0.22F, 0.55F, down)); color = mix(color, deep, soft(0.45F, 0.95F, down)); color = color * (1.0F - 0.45F * seam * (0.3F + 0.7F * k.shed));
            if (k.name == std::string_view("rainbow-eucalyptus")) { // every strip has its age: fresh green, then blue, purple, orange, brown
                constexpr std::array<std::uint32_t, 6> kAges{0x8FAE4E, 0x4F8F6A, 0x4C6C8C, 0x7A4F78, 0xC0643A, 0x7E4634}; const float own = plateTone * 97.3F, a = std::clamp((own - std::floor(own)) * 5.4F - 0.4F + 1.3F * (mid - 0.5F) + 0.8F * (fibre - 0.5F), 0.0F, 4.99F); const auto i = static_cast<std::size_t>(a); color = mix(hex(kAges[i]), hex(kAges[i + 1U]), a - static_cast<float>(i)) * (0.80F + 0.35F * fibre + 0.10F * speck) * (1.0F - 0.35F * seam);
            }
            float worn = 0.0F;
            if (k.pores == 'l') { // pores in short rows across
                const int ny = period(tall, 0.011F * std::max(scale, 0.35F)), nx = period(wide, 0.045F * std::max(scale, 0.35F)); const Cells q = tile_cells(u * static_cast<float>(nx) + 0.1F * mid, v * static_cast<float>(ny), nx, ny, salt + 81U, 0.9F); const int col = static_cast<int>(q.code * 9973.0F); const float cyc = v * static_cast<float>(ny); (void)cyc; (void)col;
                // Distance to a flat lens in the middle of every cell
                const int ix = static_cast<int>(std::floor(u * static_cast<float>(nx))), iy = static_cast<int>(std::floor(v * static_cast<float>(ny))); float line = 0.0F;
                for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) { const float hash = tile_hash(ix + a, iy + b, nx, ny, salt + 83U); if (hash > 0.55F) continue; const float half = 0.12F + 0.75F * tile_hash(ix + a, iy + b, nx, ny, salt + 84U) * hash, ex = u * static_cast<float>(nx) - static_cast<float>(ix + a) - 0.5F - 0.7F * (tile_hash(ix + a, iy + b, nx, ny, salt + 85U) - 0.5F), ey = v * static_cast<float>(ny) - static_cast<float>(iy + b) - 0.5F - 0.8F * (tile_hash(ix + a, iy + b, nx, ny, salt + 86U) - 0.5F) + 0.2F * (fibre - 0.5F); const float d = std::sqrt(ex * ex / (half * half) + ey * ey / 0.022F); line = std::max(line, soft(1.0F, 0.55F, d)); }
                worn = line; color = mix(color, name == "cherry" ? mix(tint, Float3{0.35F, 0.24F, 0.17F}, 0.6F) * 1.15F : deep, 0.80F * line); z += (name == "cherry" ? 0.0011F : 0.0003F) * line * std::max(scale, 0.3F);
            } else if (k.pores == 'd') { // lozenge-shaped pits in broken rows, lips swollen round them
                const int nx = period(wide, 0.030F * scale), ny = period(tall, 0.030F * scale); const float wx = u * static_cast<float>(nx) + 0.8F * (large - 0.5F), wy = v * static_cast<float>(ny) + 1.6F * (tile_noise(u * 7.0F, v * 5.0F, 7, 5, salt + 87U) - 0.5F); const int ix = static_cast<int>(std::floor(wx)), iy = static_cast<int>(std::floor(wy)); float pit = 0.0F, lip = 0.0F;
                for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
                    const float row = tile_hash(0, iy + b, 1, ny, salt + 86U), hash = tile_hash(ix + a, iy + b, nx, ny, salt + 88U); if (hash > 0.05F + 0.80F * row * row * row) continue;
                    const float size = tile_hash(ix + a, iy + b, nx, ny, salt + 89U), r = 0.07F + 0.42F * size * size * size + 0.12F * row, ex = std::abs(wx - static_cast<float>(ix + a) - 0.5F - 0.9F * (tile_hash(ix + a, iy + b, nx, ny, salt + 90U) - 0.5F)) * (0.75F + 0.5F * tile_hash(ix + a, iy + b, nx, ny, salt + 92U)), ey = std::abs(wy - static_cast<float>(iy + b) - 0.5F - 0.22F * (tile_hash(ix + a, iy + b, nx, ny, salt + 91U) - 0.5F));
                    const float d = (std::pow(ex, 0.85F) + ey * 0.95F + 0.16F * (speck + tile_noise(u * static_cast<float>(gx / 3 + 1), v * static_cast<float>(gx / 3 + 1), gx / 3 + 1, gx / 3 + 1, salt + 93U) - 1.0F)) / r; pit = std::max(pit, soft(0.95F, 0.55F, d)); lip = std::max(lip, soft(2.1F, 1.0F, d));
                }
                const float lines = tile_noise(u * static_cast<float>(gx), v * static_cast<float>(period(tall, 0.03F)), gx, period(tall, 0.03F), salt + 94U); color = color * (0.86F + 0.28F * lines);
                if (scale > 0.3F) { const float seam0 = soft(0.70F, 0.84F, tile_hash(0, iy, 1, ny, salt + 96U)) * soft(0.16F, 0.04F, std::abs(wy - static_cast<float>(iy) - 0.5F + 0.55F * (mid - 0.5F) + 0.5F * (coarse - 0.5F))) * soft(0.50F, 0.62F, tile_noise(u * 6.0F, v * static_cast<float>(ny), 6, ny, salt + 97U) + 0.25F * (mid - 0.5F)); pit = std::max(pit, 0.75F * seam0); lip = std::max(lip, seam0); } // a crease that runs across
                z += 0.0048F * scale * lip + 0.0004F * lines - 0.0060F * scale * pit * (0.5F + 0.9F * speck); color = mix(color, mix(tint, inside, 0.45F) * 0.72F, 0.62F * lip); color = mix(color, deep * (0.5F + 1.5F * speck), 0.90F * pit); worn = pit;
            } else if (k.pores == 's') { // fine wrinkles across, old scars
                const int ny = period(tall, 0.0045F * scale), nx = period(wide, 0.07F * scale); const float wrinkle = tile_noise(u * static_cast<float>(nx) + mid, v * static_cast<float>(ny) + 1.5F * mid, nx, ny, salt + 92U), scar = soft(0.73F, 0.80F, tile_noise(u * static_cast<float>(bx) + 0.6F * fibre, v * static_cast<float>(by) + 0.6F * speck, bx, by, salt + 93U)) * soft(0.45F, 0.65F, large);
                z += (0.0007F * wrinkle - 0.0040F * scar) * scale; color = color * (0.88F + 0.22F * wrinkle); color = mix(color, deep, 0.75F * scar); worn = scar;
            } else if (k.pores == 'v') { // pale stripes where the young skin parted
                const int nx = period(wide, 0.030F * scale), ny = period(tall, 0.45F * scale); const Cells q = tile_cells(su * static_cast<float>(nx) + 0.5F * (mid - 0.5F) + 0.10F * fibre, sv * static_cast<float>(ny), nx, ny, salt + 94U, 0.9F); const float stripe = soft(0.10F, 0.02F, q.second - q.first) * soft(0.2F, 0.5F, large + 0.2F); const float dark = tile_noise(su * static_cast<float>(nx * 2), sv * static_cast<float>(ny * 2), nx * 2, ny * 2, salt + 95U);
                color = color * (0.55F + 0.8F * dark); color = mix(color, deep * (0.85F + 0.3F * fibre), stripe); z -= 0.0005F * stripe;
            }
            if (birch) { const BirchSkin::Texel q = birch->at(u, v); z = q.height; color = q.color; if (bare[c] > 0.0F && q.cork < 0.5F) { z -= bare[c] * 0.0006F * scale; color = mix(color, inside * (0.8F + 0.4F * fibre), 0.55F * bare[c]); } const float grey = (weather - 0.5F) * (0.45F + 0.8F * large); color = grey >= 0.0F ? mix(color, tint, std::min(grey, 1.0F)) : color * (1.0F - 0.35F * grey); } // weather greys the paper past the usual half, and below it the paper is brighter
            if (k.name == std::string_view("hackberry")) {
                const int nx = period(wide, 0.13F * scale), ny = period(tall, 0.42F * scale); const auto line = [&](int mx, int my, std::uint32_t q) { const float a = su * static_cast<float>(mx) + 0.35F * (mid - 0.5F), b = sv * static_cast<float>(my), v0 = tile_noise(a, b, mx, my, q) + 0.4F * tile_noise(a * 2.0F, b * 2.0F, mx * 2, my * 2, q + 1U) - 0.7F, ga = (tile_noise(a + 0.05F, b, mx, my, q) + 0.4F * tile_noise(a * 2.0F + 0.1F, b * 2.0F, mx * 2, my * 2, q + 1U) - 0.7F - v0) / 0.05F; return std::abs(v0) / (std::abs(ga) + 0.25F); };
                const float cork = soft(0.13F, 0.03F, line(nx, ny, salt + 131U) + 0.012F * (coarse - 0.5F)) * soft(0.30F, 0.52F, large + 0.20F * (mid - 0.5F)), layer = 0.5F + 0.5F * std::sin(cork * 9.0F + 1.2F * fibre), wart = soft(0.70F, 0.85F, tile_noise(u * static_cast<float>(bx * 2), v * static_cast<float>(by * 2), bx * 2, by * 2, salt + 133U)) * soft(0.5F, 0.7F, large + 0.2F * (coarse - 0.5F));
                z += scale * (0.015F * cork * (0.75F + 0.5F * mid) * (0.90F + 0.10F * layer) + 0.004F * wart + 0.0016F * coarse + 0.0010F * speck); color = color * (0.80F + 0.28F * coarse + 0.12F * speck); color = mix(color, mix(tint, inside, 0.35F + 0.4F * layer) * (0.75F + 0.4F * fibre), 0.7F * std::max(cork, wart)); color = color * (1.0F - 0.25F * soft(0.0F, 0.25F, cork) * soft(0.6F, 0.3F, cork));
            }
            // Knots: rings of lips round a hollow that never closed
            for (const BarkKnot& q : knots) { const float dx = around(x - q.x, wide), dy = around(y - q.y, tall), d = std::sqrt(dx * dx * 0.85F + dy * dy) / q.radius * (1.0F + 0.55F * (mid - 0.5F) + 0.5F * (large - 0.5F)); if (d > 1.9F) continue; const float in = soft(1.15F, 0.75F, d), ring = 0.5F + 0.5F * std::sin(d * 13.0F + 4.0F * mid + 1.6F * coarse); z = std::lerp(z, q.radius * 0.07F * ring + 0.0010F * (fibre - 0.5F) * scale - 0.2F * k.depth, in); color = mix(color, mix(outside * 0.62F, inside, 0.25F) * (0.55F + 0.7F * ring) * (0.8F + 0.4F * fibre), 0.8F * in); if (q.hollow > 0.0F) color = mix(color, deep * 0.35F, soft(0.55F, 0.32F, d + 0.1F * (mid - 0.5F))); }
            // Green film: in the damp, on what has been there longest, more on one side
            const float damp = std::clamp((birch ? 0.25F : 1.0F) * algae * (0.55F + 0.45F * std::sin(kTurn * u + 1.0F)) * 2.0F, 0.0F, 1.6F), film0 = soft(0.62F, 0.85F, large * 0.75F + 0.35F * damp + 0.12F * (speck - 0.5F)) * (1.0F - 0.8F * fresh) * (0.45F + 0.55F * (1.0F - soft(0.5F, 1.0F, down))); color = mix(color, Float3{0.13F, 0.17F, 0.065F} * (0.7F + 0.7F * speck), 0.62F * std::min(1.0F, film0 * std::min(1.0F, damp * 1.4F)));
            height_[c] = z; color_[c] = {std::max(color.x, 0.0F), std::max(color.y, 0.0F), std::max(color.z, 0.0F)}; (void)worn;
        }
    });

    return true;
}

float Bark::height(float u, float v) const noexcept {
    const float s = static_cast<float>(n_), x = (u - std::floor(u)) * s - 0.5F, y = (v - std::floor(v)) * s - 0.5F; const int m = static_cast<int>(n_), i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y)); const float a = x - std::floor(x), b = y - std::floor(y);
    const auto at = [&](int p, int q) { return height_[static_cast<std::size_t>((q + m) % m) * n_ + static_cast<std::size_t>((p + m) % m)]; };
    return std::lerp(std::lerp(at(i, j), at(i + 1, j), a), std::lerp(at(i, j + 1), at(i + 1, j + 1), a), b);
}
float Bark::swell(float u, float v) const noexcept {
    float z = 0.0F; for (const BarkKnot& q : knots) { const float dx = around(u * wide - q.x, wide), dy = around(v * tall - q.y, tall), d = std::sqrt(dx * dx + dy * dy) / q.radius; z += q.swell * std::exp(-d * d / 2.2F) - q.hollow * std::exp(-d * d / 0.16F); } return z;
}
float usual_flutes(const std::string& bark) noexcept { return bark == "redwood" ? 0.65F : bark == "sequoia" ? 0.9F : bark == "cedar" ? 0.45F : 0.0F; }
float trunk_flutes(float u, float y, float radius, float amount, std::uint32_t salt) noexcept {
    if (amount <= 0.0F) return 0.0F; const float a = kTurn * u, h = y / radius, sway = 0.35F * std::sin(0.55F * h + 1.0F); const Float3 p{std::cos(a + sway), 0.0F, std::sin(a + sway)};
    const auto valley = [&](float each, float along, std::uint32_t s) { const float n = std::abs(2.0F * noise3({p.x * each, h * along, p.z * each}, s) - 1.0F); return soft(0.0F, 0.55F, n); }; // narrow valleys, round ribs
    return radius * amount * (0.65F + 0.6F * std::exp(-0.35F * h)) * (0.17F * (valley(2.1F, 0.10F, salt) - 0.6F) + 0.07F * (valley(4.6F, 0.16F, salt + 1U) - 0.6F));
}
std::array<float, 2> FireScar::at(float u, float y) const noexcept {
    if (depth <= 0.0F) return {}; const float R = radius, high = R * (1.2F + 4.2F * depth), h = std::max(0.0F, y / high), a = kTurn * u;
    const float du = (u - where - std::round(u - where)) + 0.03F * std::sin(3.1F * y / R + 1.0F) + 0.035F * (clouds3({std::cos(a) * 2.2F, y / R * 1.4F, std::sin(a) * 2.2F}, salt) - 0.5F), half = 0.27F * wide * std::sqrt(std::max(0.0F, 1.0F - h)) * (0.75F + 0.25F * depth);
    return {half > 0.0F ? soft(1.0F, 0.55F, std::abs(du) / half) * soft(1.02F, 0.85F, h) : 0.0F, soft(1.25F, 0.8F, std::abs(du) / (half + 0.035F)) * soft(1.7F, 0.9F, h)};
}
void Bark::loose(Builder& b, std::uint32_t skin, std::uint32_t behind, const BarkPeel& p, const BarkPlace& at, int pu, int pv) const {
    Rolls r{p.code}; const float sa = std::sin(p.turn), ca = std::cos(p.turn), wavy = r() * kTurn, held = 0.10F + 0.10F * r(), base = height(at.u, at.v) + 0.6F * p.thick, tone = r(0.82F, 1.15F), away = r() < 0.6F ? 0.31F + 0.3F * r() : 0.0F; const Float3 way = unit3(at.across * sa + at.up * ca), back = inside * tone;
    // Round the trunk while it holds, then along an arc that tightens
    const auto sheet = [&](float q, float z, float face) { // q 0..1 from the held edge, z -1..1 across
        const float l = p.length * (1.0F + 0.35F * (noise3({z * 2.3F, 0.0F, 0.0F}, p.code) - 0.5F)) * q, turn = p.curl * kTurn * (1.0F + p.cone * z), start = held * p.length; float along0 = std::min(l, start), high = 0.0F, a = 0.0F; const float rest = std::max(l - start, 0.0F), whole = p.length - start;
        constexpr int kArc = 10; const float ds = rest / kArc; for (int k = 0; k < kArc; ++k) { const float t = (static_cast<float>(k) + 0.5F) * ds / whole; a = p.lift * soft(0.0F, 0.25F, t) + turn * t * t; along0 += std::cos(a) * ds; high += std::sin(a) * ds; }
        const Float3 n = at.normal * std::cos(a) - way * std::sin(a); const float half = 0.5F * p.width * z * (1.0F - 0.25F * q * q) * (1.0F + 0.30F * (noise3({q * 3.0F, z > 0.0F ? 4.0F : 9.0F, 0.0F}, p.code) - 0.5F));
        return at.ground(along0 * sa - half * ca, along0 * ca + half * sa, base) + at.normal * (high + 0.05F * p.width * std::sin(z * 3.0F + wavy) * q) + n * (face * 0.5F * p.thick * soft(1.0F, 0.90F, std::max(q, std::abs(z))));
    };
    const auto uvAt = [&](float q, float z) { const float half = 0.5F * p.width * z, l = p.length * q; return std::array<float, 2>{at.u + away + (l * sa - half * ca) / wide, at.v + (l * ca + half * sa) / tall}; };
    // Wound so that each face looks outwards
    const float flip = dot3(cross3(at.across, at.up), at.normal) < 0.0F ? -1.0F : 1.0F; b.sheet(skin, pv, pu, p.code & 255U, [&](float u, float v) { return sheet(v, flip * (2.0F * u - 1.0F), 1.0F); }, [&](float, float) { return pack_color(Float3{tone, tone, tone} * 1.05F, 0.10F); }, [&](float u, float v) { return uvAt(v, flip * (2.0F * u - 1.0F)); });
    b.sheet(behind, pv, pu, p.code & 255U, [&](float u, float v) { return sheet(v, flip * (1.0F - 2.0F * u), -1.0F); }, [&](float u, float v) { const float s = 0.70F + 0.5F * noise3({u * 9.0F, v * 14.0F, 2.0F}, p.code); return pack_color(back * s, 0.15F); });
}
void Bark::thorn(Builder& b, std::uint32_t part, const BarkThorn& t, const BarkPlace& at, int level) const { // forked, forks bear forks
    Rolls r{t.code}; const Float3 up{0, 1, 0}, across = at.across, foot = at.ground(0.0F, 0.0F, height(at.u, at.v) - 0.004F);
    const std::function<void(Float3, Float3, float, float, int)> spike = [&](Float3 from, Float3 way, float far, float w, int left) {
        const Float3 bow0 = across * (r(-0.10F, 0.10F) * far) + up * (r(-0.05F, 0.12F) * far); const auto path = [&](float q) { return from + way * (far * q) + bow0 * (q * q); };
        b.sheet(part, level == 0 ? 8 : 4, level == 0 ? 8 : 3, 0U, [&](float u, float v) { const Float3 w1 = unit3(path(std::min(v + 0.05F, 1.0F)) - path(std::max(v - 0.05F, 0.0F))), x = unit3(cross3(w1, std::abs(w1.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0})), y = cross3(w1, x); const float a = kTurn * u, q = w * std::pow(1.0F - v, 0.7F); return path(v) + (x * std::cos(a) + y * std::sin(a)) * q; }, [&](float, float v) { return pack_color(mix({0.13F, 0.075F, 0.05F}, {0.30F, 0.12F, 0.055F}, v), 0.05F); });
        if (left > 0) { const int forks = 2 + static_cast<int>(r() * 1.6F); for (int k = 0; k < forks; ++k) { const float q = r(0.12F, 0.55F), a = r() * kTurn; spike(path(q), unit3(way * 0.55F + across * std::cos(a) + up * std::sin(a)), far * r(0.35F, 0.6F), w * 0.62F, left - 1); } }
    };
    const int stems = 2 + static_cast<int>(r() * 3.0F); for (int k = 0; k < stems; ++k) spike(foot, unit3(at.normal + across * r(-0.9F, 0.9F) + up * r(-0.5F, 0.8F)), t.size * r(0.6F, 1.2F), t.size * 0.030F, level < 2 ? 1 : 0);
}
PlantMaterial Bark::material() const {
    PlantMaterial m = paint_material(n_, reach_, [&](float u, float v) { const std::size_t i = std::min(static_cast<std::size_t>(u * static_cast<float>(n_)), static_cast<std::size_t>(n_ - 1U)), j = std::min(static_cast<std::size_t>(v * static_cast<float>(n_)), static_cast<std::size_t>(n_ - 1U)); SurfaceTexel t; t.color = color_[j * n_ + i]; t.height = height_[j * n_ + i]; t.roughness = rough_ - 0.35F * wax_; return t; }, wide, tall);
    m.leaf = false; m.wax = wax_; return m;
}
} // namespace dve::vegetation
