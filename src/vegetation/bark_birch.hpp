#pragma once
// The skin of birches and aspens: paper that tears across, with corky bark, crust or fresh layers under it. One function of the place on the map, which repeats.
#include "plant_builder.hpp"

namespace dve::vegetation {
struct BirchLook {
    const char* name;
    // Diamonds where the paper has torn open and cork bulges through: metres wide and tall, share of the skin, metres it bulges
    float rift, riftTall, torn, bulge;
    float crust, crustHigh;                          // share under thick scaly plates; how high they lie
    float plates, plateWide;                         // long plates that lift along one side: metres they lift, metres between them
    float pores, poreLong, poreGap, poreHigh;        // level lines: share of the places that have one, metres long, between rows, high
    float sheets, sheetTall, sheetThick;             // paper that tears off along level lines: share gone, metres tall, metres thick
    float shag, brows, browWide, splits;             // share covered with torn flakes; dark brows below old limbs, their metres; long upright cracks
    float film;                                      // green-grey on the damp side
    std::uint32_t skin, skin2, fresh, cork, corkDeep, warm, pore; // warm: in the cracks of the cork and under the plates
    // Aspens: eyes where limbs were, metres across, and how long their brows are; dark flecks; level rings that go all the way round; dark darts in level rows, and the share where they join into furrows
    float eyes{}, eyeSize{}, wings{}, flecks{}, fleckSize{}, rings{}, ringHigh{}, darts{}, furrows{};
};
[[nodiscard]] const BirchLook* birch_look(std::string_view name) noexcept;

class BirchSkin {
public:
    struct Texel { Float3 color; float height{}; float cork{}; };
    // scale: of all patterns; age 0..1; shed and depth as the dials of bark
    BirchSkin(const BirchLook& look, float wide, float tall, float scale, float age, float shed, float depth, std::uint32_t salt);
    [[nodiscard]] Texel at(float u, float v) const noexcept;
    [[nodiscard]] float curls(float u, float v) const noexcept; // 0..1, how likely the paper curls away here
    Float3 skin, skin2, fresh, corkDeep;
private:
    struct Rift { float inside{-1.0F}, middle{1.0F}; }; // metres from the edge, inwards; metres from the upright line through its middle
    [[nodiscard]] Rift rift(float u, float v) const noexcept;
    [[nodiscard]] float crust(float u, float v) const noexcept, shag(float u, float v) const noexcept;
    [[nodiscard]] int across(float metres) const noexcept { return std::max(1, static_cast<int>(std::lround(w_ / std::max(metres * scale_, 1.0e-4F)))); }
    [[nodiscard]] int up(float metres) const noexcept { return std::max(1, static_cast<int>(std::lround(h_ / std::max(metres * scale_, 1.0e-4F)))); }
    BirchLook k_; float w_, h_, scale_, depth_; std::uint32_t s_;
};
} // namespace dve::vegetation
