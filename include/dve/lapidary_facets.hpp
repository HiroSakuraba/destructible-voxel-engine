#pragma once
// The faceting machine: design sheets, laps, and what a cut stone does with light. Used by lapidary::Game. docs/LAPIDARY.md
//
// A sheet is a list of rounds. Each round is one angle of the arm and a number of facets spread over the index wheel (96 teeth);
// how deep it goes is not written down: the finished design has to fit into what is left of the stone, so a round cut too deep
// makes the whole gem smaller, and every other round has to follow.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "dve/geology/gem_cutting.hpp"

namespace dve::lapidary {

struct Lap { int grit; float bite; const char* name; }; // bite: what one touch takes, in half widths of the rough
inline constexpr std::array<Lap, 6> kLaps{{{100, 0.080F, "100"}, {180, 0.030F, "180"}, {600, 0.006F, "600"}, {1200, 0.003F, "1200"}, {3000, 0.0012F, "3000"}, {50000, 0.0F, "polish"}}};
inline constexpr int kTeeth = 96;

struct Round {
    std::string name; float angle{}; // below 0: under the rim; 90 the rim itself, 0 the table
    float start{}; int count{1};
    float height{};                  // of the plane, for a gem whose rim has radius 1
    bool frosted{};                  // left as a fine lap leaves it, on purpose
    [[nodiscard]] bool below() const noexcept { return angle < 0.0F || angle >= 89.5F; } // cut before the transfer
};

struct Sheet {
    const char* name; const char* about; std::vector<Round> rounds; geo::GemWorkpiece gem{geo::CrystalForm{}}; float volume{}, light{}; // the finished design and what it can do
    // The largest gem of this design that still fits: half width of its rim, and how far its rim lies above the middle
    struct Fit { float size{}, lift{}; };
    [[nodiscard]] Fit fit(const geo::GemWorkpiece& stone) const;
    [[nodiscard]] float target(const Fit& f, geo::Vec3 n) const { return f.size * gem.reach(n) + n.y * f.lift; }
};
inline constexpr int kSheets = 3;
// The angles follow the stone: a low index needs a steeper pavilion, or light falls through
[[nodiscard]] Sheet make_sheet(int which, float index);

// Share of the light from above that comes back to the eye above, 0 to 1; `leaks`: share that falls through the bottom
struct Light { float back{}, leaks{}; };
[[nodiscard]] Light light_return(const geo::GemWorkpiece& stone, float index, int rays = 26);

struct ClearStone { const char* name; const char* gem; float density, caratPrice; bool stubborn; }; // stubborn: quartz sometimes will not take a polish
inline constexpr std::array<ClearStone, 12> kClearStones{{
    {"rough-amethyst", "amethyst", 2.65F, 30.0F, true}, {"rough-citrine", "citrine", 2.65F, 20.0F, true}, {"rough-smoky-quartz", "smoky-quartz", 2.65F, 10.0F, true}, {"rough-aquamarine", "aquamarine", 2.70F, 150.0F, false},
    {"rough-blue-topaz", "blue-topaz", 3.53F, 25.0F, false}, {"rough-peridot", "peridot", 3.34F, 80.0F, false}, {"rough-garnet", "garnet", 3.90F, 50.0F, false}, {"rough-rubellite", "rubellite", 3.06F, 150.0F, false},
    {"rough-spinel", "spinel", 3.60F, 250.0F, false}, {"rough-tanzanite", "tanzanite", 3.35F, 300.0F, false}, {"rough-sapphire", "sapphire", 4.00F, 600.0F, false}, {"rough-emerald", "emerald", 2.72F, 700.0F, false}}};

} // namespace dve::lapidary
