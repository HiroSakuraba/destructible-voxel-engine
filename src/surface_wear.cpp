#include "dve/surface_wear.hpp"

#include "dve/asset_cooker.hpp"

#include <array>
#include <string_view>
#include <cstddef>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <utility>

namespace dve {
namespace {

constexpr std::array<SurfaceWearDial, kSurfaceWearFloatCount> kDials{{
    {"amount", "Scratches", "", "How many fine scratches there are", &SurfaceWear::amount, 0.F, 1.F, 0.02F},
    {"spacing", "Scratch spacing", "m", "Distance between neighbours that run the same way", &SurfaceWear::spacing, 0.0001F, 0.05F, 0.0001F},
    {"length", "Scratch length", "m", "How long one scratch is", &SurfaceWear::length, 0.0005F, 0.3F, 0.001F},
    {"width", "Scratch width", "m", "How wide one scratch is", &SurfaceWear::width, 0.000002F, 0.002F, 0.000005F},
    {"direction", "Direction", "rad", "The way the cloth, brush or scrape went", &SurfaceWear::direction, -3.1416F, 3.1416F, 0.05F},
    {"spread", "Every way", "", "0: all one way, a bright bar through the lamp; 1: every way, rings round the lamp", &SurfaceWear::spread, 0.F, 1.F, 0.05F},
    {"second", "Second way", "", "How many run a second way: a cross", &SurfaceWear::second, 0.F, 1.F, 0.05F},
    {"secondTurn", "Second way turn", "rad", "Angle between the two ways", &SurfaceWear::secondTurn, 0.F, 3.1416F, 0.05F},
    {"curve", "Bend", "", "How much scratches bend", &SurfaceWear::curve, 0.F, 1.F, 0.05F},
    {"wander", "Wander", "", "How far the way drifts from place to place", &SurfaceWear::wander, 0.F, 4.F, 0.1F},
    {"patches", "Patches", "", "0: even; 1: only here and there", &SurfaceWear::patches, 0.F, 1.F, 0.05F},
    {"patchSize", "Patch size", "m", "How large the patches are", &SurfaceWear::patchSize, 0.001F, 2.F, 0.002F},
    {"haze", "Haze", "", "The dull bloom of marks too fine to see", &SurfaceWear::haze, 0.F, 4.F, 0.05F},
    {"deep", "Deep scratches", "", "Single deep scratches; wax does not fill them", &SurfaceWear::deep, 0.F, 1.F, 0.05F},
    {"rainbow", "Rainbow", "", "Colours along the scratches", &SurfaceWear::rainbow, 0.F, 1.F, 0.05F},
    {"seed", "Wear seed", "", "Another number, other marks", &SurfaceWear::seed, 0.F, 9999.F, 1.F},
    {"flakes", "Metal flakes", "", "Flakes of metal in the paint, seen through the coat", &SurfaceWear::flakes, 0.F, 1.F, 0.05F},
    {"flakeSize", "Flake size", "m", "How large a flake is", &SurfaceWear::flakeSize, 0.00005F, 0.01F, 0.00005F},
    {"flakeTilt", "Flake lean", "", "How far the flakes lean: how far from the lamp they still glitter", &SurfaceWear::flakeTilt, 0.02F, 0.6F, 0.02F},
    {"flakeHue", "Flake colours", "", "0: plain; 1: each flake its own colour", &SurfaceWear::flakeHue, 0.F, 1.F, 0.05F},
    {"wax", "Wax", "", "Fills fine scratches and makes the coat glossier", &SurfaceWear::wax, 0.F, 1.F, 0.05F},
    {"streaks", "Wax streaks", "", "What the wax cloth left behind", &SurfaceWear::streaks, 0.F, 4.F, 0.1F},
    {"pits", "Chips", "", "Stone chips and small dents", &SurfaceWear::pits, 0.F, 1.F, 0.05F},
    {"pitSize", "Chip size", "m", "How large they are", &SurfaceWear::pitSize, 0.0001F, 0.02F, 0.0001F},
    {"runs", "Chips in lines", "", "0: scattered; 1: in lines that run the set way", &SurfaceWear::runs, 0.F, 1.F, 0.05F},
    {"prints", "Fingerprints", "", "How many", &SurfaceWear::prints, 0.F, 1.F, 0.05F},
    {"scrapes", "Scrapes", "", "Broad scrapes of many fine lines", &SurfaceWear::scrapes, 0.F, 1.F, 0.05F},
    {"gouges", "Gouges", "", "Single deep torn grooves", &SurfaceWear::gouges, 0.F, 1.F, 0.05F},
    {"tarnish", "Tarnish", "", "Dark clouds, as on old copper", &SurfaceWear::tarnish, 0.F, 1.F, 0.05F},
    {"grain", "Brushed grain", "", "Lines of a belt or a brush, as on steel", &SurfaceWear::grain, 0.F, 1.F, 0.05F},
    {"lines", "Long lines", "", "Long thin marks: dark in a bright reflection, bright beside it", &SurfaceWear::lines, 0.F, 1.F, 0.05F},
    {"whiten", "Whitening", "", "How white paint and plastic break where they are scraped or chipped", &SurfaceWear::whiten, 0.F, 1.F, 0.05F},
    {"leather", "Leathery grain", "", "The moulded grain of plastic trim", &SurfaceWear::leather, 0.F, 0.6F, 0.01F},
    {"leatherSize", "Grain size", "m", "How large that grain is", &SurfaceWear::leatherSize, 0.0001F, 0.05F, 0.0001F},
}};

// Matched to photographs: sheets of scratched black gloss under one lamp, car doors and bumpers, kitchen steel, copper,
// chrome, plastic seats and trim.
constexpr SurfaceWearLook kLooks[] = {
    {"polished-clean", "Polished clean", "Scratches", "amount=.03 haze=.02"},
    {"swirls-faint", "Swirls faint", "Scratches", "spacing=.0009 amount=.07 haze=.05"},
    {"swirls-light", "Swirls light", "Scratches", "spacing=.0009 amount=.14 haze=.08"},
    {"swirls-medium", "Swirls medium", "Scratches", "spacing=.0009 amount=.28 haze=.12"},
    {"swirls-heavy", "Swirls heavy", "Scratches", "spacing=.0009 amount=.5 haze=.25"},
    {"swirls-very-heavy", "Swirls very heavy", "Scratches", "spacing=.0009 amount=.85 haze=.45"},
    {"swirls-short", "Swirls short", "Scratches", "amount=.5 length=.005 spacing=.0009 haze=.1"},
    {"swirls-long", "Swirls long", "Scratches", "amount=.35 length=.030 curve=1 spacing=.0014 haze=.15"},
    {"swirls-broad", "Swirls broad", "Scratches", "amount=.4 width=.00009 length=.013 spacing=.0016 haze=.3"},
    {"swirls-hairline", "Swirls hairline", "Scratches", "amount=.8 width=.00002 length=.018 spacing=.0008 haze=.35"},
    {"swirls-hazed", "Swirls hazed", "Scratches", "spacing=.0009 amount=.35 haze=1"},
    {"swirls-tangled", "Swirls tangled", "Scratches", "amount=.35 length=.022 curve=1 spacing=.0013 deep=.35 haze=.2"},
    {"buffer-trails", "Buffer trails", "Scratches", "amount=.8 spread=.2 wander=1.2 curve=1 length=.02 haze=.5 patches=.6 spacing=.0009"},
    {"buffing-haze", "Buffing haze", "Scratches", "amount=.12 haze=1.8 patches=.3"},
    {"milky-haze", "Milky haze", "Scratches", "amount=.2 haze=2.6 patches=.15"},
    {"sanded-fine", "Sanded fine", "Scratches", "amount=1 length=.006 spacing=.0006 haze=.9 width=.00003"},
    {"wiped-down", "Wiped down", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.07 direction=0 haze=.55"},
    {"wiped-across", "Wiped across", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.07 direction=1.571 haze=.55"},
    {"wiped-slanting", "Wiped slanting", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.1 direction=.6 haze=.6"},
    {"wiped-back-slanting", "Wiped back slanting", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.1 direction=2.5 haze=.6"},
    {"wiped-lightly", "Wiped lightly", "Scratches", "spacing=.0006 length=.009 amount=.45 spread=.3 direction=.55 haze=.12"},
    {"wiped-hard", "Wiped hard", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.04 direction=.62 width=.00006 haze=1.3 deep=.2"},
    {"wiped-narrow", "Wiped narrow", "Scratches", "spacing=.0006 length=.009 amount=1 spread=0 direction=.7 haze=.5"},
    {"wiped-in-pieces", "Wiped in pieces", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.05 direction=.6 haze=1.1 patches=.9 patchSize=.018"},
    {"cross-wiped", "Cross wiped", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.05 direction=0 second=.9 secondTurn=1.5 haze=.5"},
    {"cross-wiped-slanting", "Cross wiped slanting", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.08 direction=.75 second=.8 secondTurn=1.35 haze=.5"},
    {"wiped-two-close-ways", "Wiped two close ways", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.03 direction=.05 second=.9 secondTurn=.5 haze=.5"},
    {"wiped-two-wide-ways", "Wiped two wide ways", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.03 direction=-.35 second=1 secondTurn=1.0 haze=.5"},
    {"wiped-in-a-curve", "Wiped in a curve", "Scratches", "spacing=.0006 length=.009 amount=1 spread=.05 direction=.7 wander=1.5 haze=.7 patchSize=.06"},
    {"wash-marks", "Wash marks", "Scratches", "amount=.6 spread=.4 direction=.4 wander=.5 length=.024 spacing=.001 haze=.2"},
    {"sponge-marks", "Sponge marks", "Scratches", "amount=.9 spread=.3 direction=.2 wander=.8 patches=.75 patchSize=.026 length=.008 spacing=.0008 haze=.5"},
    {"car-wash-brushes", "Car wash brushes", "Scratches", "amount=.7 spread=.3 direction=1.35 length=.034 curve=.6 spacing=.0012 deep=.4 haze=.3"},
    {"patchy", "Patchy", "Scratches", "spacing=.0009 amount=.7 patches=.8 haze=.5 patchSize=.045 spread=.75"},
    {"patchy-small", "Patchy small", "Scratches", "spacing=.0009 amount=.8 patches=.8 patchSize=.02 haze=.5 spread=.6 wander=.7"},
    {"smears", "Smears", "Scratches", "amount=1 patches=1 patchSize=.022 spread=.25 wander=1.3 spacing=.0006 length=.008 haze=1"},
    {"smudges", "Smudges", "Scratches", "amount=.25 patches=1 patchSize=.025 haze=1.8 spread=.6"},
    {"worn-spots", "Worn spots", "Scratches", "amount=.8 patches=.8 patchSize=.018 length=.006 spacing=.0008 haze=.8 spread=.55 wander=1"},
    {"mottled", "Mottled", "Scratches", "amount=.5 patches=.55 patchSize=.011 length=.0035 spacing=.0009 width=.00005 haze=.5 spread=.85"},
    {"cloudy", "Cloudy", "Scratches", "amount=.15 haze=2.4 patches=1 patchSize=.045"},
    {"rubbed-corner", "Rubbed corner", "Scratches", "spacing=.0009 amount=1 patches=1 patchSize=.11 haze=.7 seed=5"},
    {"dabbed", "Dabbed", "Scratches", "amount=1 patches=.95 patchSize=.02 spread=.3 wander=1 spacing=.0006 length=.006 haze=1.1 seed=6"},
    {"few-scratches", "Few scratches", "Scratches", "amount=.05 deep=.3 haze=.04"},
    {"one-scratch", "One scratch", "Scratches", "amount=.03 deep=.08 haze=.03 seed=8"},
    {"short-nicks", "Short nicks", "Scratches", "amount=.12 length=.004 width=.00008 spacing=.0022 haze=.05"},
    {"deep-scratches", "Deep scratches", "Scratches", "amount=.12 deep=.9 haze=.1"},
    {"key-mark", "Key mark", "Scratches", "amount=.08 gouges=.8 whiten=1 haze=.05 direction=.4"},
    {"branch-marks", "Branch marks", "Scratches", "amount=.35 spread=.35 direction=.3 deep=.8 spacing=.0014 wander=.3 length=.03 lines=.5 curve=1"},
    {"cat-claws", "Cat claws", "Scratches", "amount=.2 spread=.15 direction=1.2 deep=.8 lines=.7 patches=.9 patchSize=.03"},
    {"birds-nest", "Birds nest", "Scratches", "amount=.55 deep=.6 length=.03 curve=1 spacing=.0016 haze=.2"},
    {"crossing-lines", "Crossing lines", "Scratches", "amount=.15 spread=.3 direction=.9 second=1 secondTurn=1.1 deep=.6 lines=.8"},
    {"glitter-grit", "Glitter grit", "Scratches", "amount=.35 length=.0018 width=.00007 spacing=.0012 haze=.2"},
    {"stone-chips", "Stone chips", "Scratches", "amount=.1 pits=.35 whiten=1"},
    {"chip-runs", "Chip runs", "Scratches", "amount=.08 pits=.8 runs=1 direction=2.1 spread=.3 whiten=1"},
    {"fingerprints", "Fingerprints", "Scratches", "amount=.12 prints=.45 haze=.05"},
    {"greasy-hands", "Greasy hands", "Scratches", "amount=.2 prints=.4 haze=.9 patches=1 patchSize=.03 streaks=1 wax=.2"},
    {"wax-traces", "Wax traces", "Scratches", "amount=.2 wax=.7 streaks=4 patchSize=.05 direction=.5"},
    {"neglected", "Neglected", "Scratches", "spacing=.0009 amount=.8 haze=.8 deep=.7 patches=.5 pits=.2 whiten=1"},
    {"swirls-and-patch", "Swirls and patch", "Scratches", "spacing=.0009 amount=.35 patches=.6 patchSize=.028 haze=.5"},
    {"steel-brushed", "Steel brushed", "Worn metal", "coat=none rgb=.58,.58,.57 metal=1 rough=.26 grain=1 direction=0 lines=.12 spread=.2"},
    {"steel-kitchen-top", "Steel kitchen top", "Worn metal", "coat=none rgb=.58,.58,.57 metal=1 rough=.26 grain=1 direction=0 lines=.75 spread=.8 curve=1 amount=.05 deep=.08"},
    {"steel-workbench", "Steel workbench", "Worn metal", "coat=none rgb=.52,.52,.52 metal=1 rough=.30 grain=.9 direction=0 lines=1 spread=.55 scrapes=.25 curve=1 patches=.4 tarnish=.25 deep=.15"},
    {"steel-polished-worn", "Steel polished worn", "Worn metal", "coat=none rgb=.57,.58,.60 metal=1 rough=.10 amount=.45 spacing=.001 haze=.4 lines=.3"},
    {"aluminium-brushed", "Aluminium brushed", "Worn metal", "coat=none rgb=.88,.89,.90 metal=1 rough=.30 grain=.8 direction=0 spread=.1"},
    {"aluminium-scuffed", "Aluminium scuffed", "Worn metal", "coat=none rgb=.86,.87,.88 metal=1 rough=.32 grain=.5 direction=.2 spread=.5 lines=.9 scrapes=.35 curve=.8 pits=.15 tarnish=.2"},
    {"copper-brushed", "Copper brushed", "Worn metal", "coat=none rgb=.80,.42,.28 metal=1 rough=.28 grain=1 tarnish=.7 spread=.5 direction=.4 lines=.4 curve=1 patchSize=.03"},
    {"copper-old", "Copper old", "Worn metal", "coat=none rgb=.45,.16,.12 metal=1 rough=.38 grain=.9 scrapes=.6 gouges=.4 whiten=.35 tarnish=.7 direction=1.45 spread=.25 lines=.6"},
    {"brass-handled", "Brass handled", "Worn metal", "coat=none rgb=.78,.57,.27 metal=1 rough=.16 amount=.4 haze=.8 tarnish=.55 prints=.3 patches=.5 lines=.4"},
    {"gold-ring", "Gold ring", "Worn metal", "coat=none rgb=1,.77,.34 metal=1 rough=.09 amount=.6 spacing=.0006 length=.005 width=.00002 haze=.5 lines=.2"},
    {"chrome-bumper", "Chrome bumper", "Worn metal", "coat=none rgb=.55,.56,.56 metal=1 rough=.05 amount=.5 curve=1 patches=.6 haze=.15 pits=.12 pitSize=.0004 rainbow=.6"},
    {"chrome-fingerprints", "Chrome fingerprints", "Worn metal", "coat=none rgb=.55,.56,.56 metal=1 rough=.05 prints=.5 haze=.1 amount=.3 spread=.5 direction=1.9 rainbow=.8 lines=.15"},
    {"plastic-stadium-seat", "Plastic stadium seat", "Worn plastic", "coat=.42 rgb=.42,.02,.025 rough=.6 lines=.9 spread=1 curve=1 whiten=.12 haze=1 patches=.4 leather=.03"},
    {"plastic-sanded", "Plastic sanded", "Worn plastic", "coat=.45 rgb=.62,.05,.012 rough=.6 amount=.3 scrapes=.7 whiten=.45 lines=1 spread=.25 second=1 direction=.2 pits=.3 pitSize=.0004 length=.02"},
    {"trim-leathery", "Trim leathery", "Worn plastic", "coat=.5 rgb=.012,.012,.013 rough=.7 leather=.16"},
    {"trim-scraped", "Trim scraped", "Worn plastic", "coat=.5 rgb=.012,.012,.013 rough=.7 leather=.16 scrapes=.7 gouges=.5 whiten=.8 direction=.03 spread=0"},
    {"bumper-scuffed", "Bumper scuffed", "Worn plastic", "coat=.55 rgb=.02,.022,.025 rough=.7 leather=.09 scrapes=.5 whiten=.5 direction=.25 spread=.12 lines=.4 pits=.15 pitSize=.0005"},
    {"piano-black", "Piano black", "Worn plastic", "coat=.05 rgb=.004,.004,.0045 rough=.5 amount=.35 spacing=.0008 length=.007 width=.00002 haze=.15 prints=.2"},
    {"phone-screen", "Phone screen", "Worn plastic", "coat=.04 rgb=.003,.003,.0035 rough=.5 amount=.12 length=.009 width=.00002 deep=.15 prints=.6 haze=.1 rainbow=.6"},
    {"flake-black-new", "Flake black new", "Car paint", "coat=.05 rgb=.02,.021,.024 metal=.9 rough=.4 flakes=.45 flakeHue=.5 flakeTilt=.16 amount=.03 wax=.9"},
    {"flake-black-swirled", "Flake black swirled", "Car paint", "coat=.06 rgb=.02,.021,.024 metal=.9 rough=.4 flakes=.45 flakeHue=.5 flakeTilt=.16 amount=.4 spacing=.0009 haze=.15"},
    {"flake-blue-waxed", "Flake blue waxed", "Car paint", "coat=.05 rgb=.012,.05,.20 metal=.9 rough=.4 flakes=.7 flakeHue=.35 amount=.12 wax=1 streaks=.4"},
    {"flake-blue-swirled", "Flake blue swirled", "Car paint", "coat=.06 rgb=.012,.05,.20 metal=.9 rough=.4 flakes=.7 flakeHue=.35 amount=.45 spacing=.0009 haze=.2 deep=.15"},
    {"flake-blue-neglected", "Flake blue neglected", "Car paint", "coat=.10 rgb=.012,.05,.20 metal=.9 rough=.42 flakes=.7 flakeHue=.35 amount=.9 spacing=.0009 haze=.9 deep=.6 pits=.12 whiten=.9 patches=.5"},
    {"flake-silver-waxed", "Flake silver waxed", "Car paint", "coat=.05 rgb=.42,.43,.45 metal=1 rough=.42 flakes=.9 flakeHue=.15 flakeSize=.0002 wax=.9 amount=.1"},
    {"flake-silver-swirled", "Flake silver swirled", "Car paint", "coat=.06 rgb=.42,.43,.45 metal=1 rough=.42 flakes=.9 flakeHue=.15 flakeSize=.0002 amount=.6 spacing=.0009 haze=.3"},
    {"flake-red-candy", "Flake red candy", "Car paint", "coat=.05 rgb=.32,.008,.010 metal=1 rough=.34 flakes=.6 flakeHue=.2 flakeSize=.0004 wax=.9 amount=.05"},
    {"flake-red-washed", "Flake red washed", "Car paint", "coat=.06 rgb=.32,.008,.010 metal=1 rough=.34 flakes=.6 flakeHue=.2 flakeSize=.0004 amount=.8 spread=.3 direction=.5 length=.024 spacing=.001 haze=.35"},
    {"flake-green-pearl", "Flake green pearl", "Car paint", "coat=.05 rgb=.006,.085,.045 metal=.95 rough=.4 flakes=.7 flakeHue=1 wax=.8 amount=.08"},
    {"flake-bronze", "Flake bronze", "Car paint", "coat=.05 rgb=.20,.105,.045 metal=1 rough=.4 flakes=.8 flakeHue=.4 wax=.7 amount=.12"},
    {"flake-bass-boat", "Flake bass boat", "Car paint", "coat=.04 rgb=.10,.01,.14 metal=1 rough=.35 flakes=1 flakeHue=1 flakeSize=.0014 flakeTilt=.32 wax=.8 amount=.05"},
    {"flake-white-pearl", "Flake white pearl", "Car paint", "coat=.05 rgb=.74,.74,.72 metal=.15 rough=.5 flakes=.35 flakeHue=1 flakeSize=.0002 wax=.8 amount=.08"},
    {"flake-gunmetal-fingerprints", "Flake gunmetal fingerprints", "Car paint", "coat=.05 rgb=.07,.075,.082 metal=1 rough=.4 flakes=.7 flakeHue=.4 prints=.5 amount=.15 haze=.05"},
    {"door-scraped", "Door scraped", "Car paint", "coat=.06 rgb=.03,.045,.06 metal=1 rough=.4 flakes=.6 flakeHue=.6 scrapes=.5 gouges=.8 whiten=.95 direction=3.05 spread=.05 amount=.15"},
    {"door-parking-dent", "Door parking dent", "Car paint", "coat=.06 rgb=.03,.03,.033 metal=1 rough=.4 flakes=.6 flakeHue=.8 scrapes=.6 whiten=1 direction=.12 spread=.12 amount=.15"},
    {"door-keyed", "Door keyed", "Car paint", "coat=.05 rgb=.014,.05,.16 metal=1 rough=.4 flakes=.6 flakeHue=.5 gouges=1 whiten=1 direction=-.1 spread=.1 amount=.1"},
};

bool number(std::string_view text, float& out) {
    if (text.starts_with('+')) text.remove_prefix(1);
    const auto r = std::from_chars(text.data(), text.data() + text.size(), out);
    return r.ec == std::errc{} && r.ptr == text.data() + text.size() && std::isfinite(out);
}
bool fail(std::string* error, std::string text) { if (error != nullptr) *error = std::move(text); return false; }

} // namespace

std::span<const SurfaceWearDial, kSurfaceWearFloatCount> surface_wear_dials() noexcept { return kDials; }
std::array<float, kSurfaceWearFloatCount> surface_wear_values(const SurfaceWear& w) noexcept {
    std::array<float, kSurfaceWearFloatCount> v{};
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = w.*kDials[i].value;
    return v;
}
void set_surface_wear_values(SurfaceWear& w, const std::array<float, kSurfaceWearFloatCount>& v) noexcept {
    for (std::size_t i = 0; i < v.size(); ++i) w.*kDials[i].value = v[i];
}
bool surface_wear_present(const SurfaceWear& w) noexcept {
    for (const float v : {w.amount, w.haze, w.deep, w.flakes, w.wax, w.pits, w.prints, w.scrapes, w.gouges, w.tarnish, w.grain, w.lines, w.leather}) if (v != 0.0F) return true;
    return false;
}
bool surface_wear_valid(const SurfaceWear& w) noexcept {
    for (const SurfaceWearDial& d : kDials) if (!(w.*d.value >= d.minimum && w.*d.value <= d.maximum)) return false;   // false for NaN
    return true;
}
std::uint64_t surface_wear_hash(const SurfaceWear& w) noexcept {
    std::uint64_t h = 1469598103934665603ULL;
    for (const float v : surface_wear_values(w)) { h ^= std::bit_cast<std::uint32_t>(v == 0.0F ? 0.0F : v); h *= 1099511628211ULL; h ^= h >> 32U; }
    return h;
}

std::span<const SurfaceWearLook> surface_wear_looks() noexcept { return kLooks; }
const SurfaceWearLook* find_surface_wear_look(std::string_view name) noexcept {
    for (const SurfaceWearLook& l : kLooks) if (name == l.name) return &l;
    return nullptr;
}
bool parse_surface_wear(std::string_view text, SurfaceWear& wear, VoxelMaterialDefinition* material, std::string* error) {
    SurfaceWear w = wear;
    VoxelMaterialDefinition m;
    if (material != nullptr) m = *material;
    while (!text.empty()) {
        const std::size_t space = text.find(' ');
        const std::string_view word = text.substr(0U, space);
        text.remove_prefix(space == std::string_view::npos ? text.size() : space + 1U);
        if (word.empty()) continue;
        const std::size_t equal = word.find('=');
        if (equal == std::string_view::npos) return fail(error, "'" + std::string(word) + "' is not dial=value");
        const std::string_view name = word.substr(0U, equal), value = word.substr(equal + 1U);
        float v = 0.0F;
        if (material != nullptr && name == "rgb") {
            const std::size_t a = value.find(','), b = a == std::string_view::npos ? a : value.find(',', a + 1U);
            float r = 0.0F, g = 0.0F, blue = 0.0F;
            if (b == std::string_view::npos || !number(value.substr(0U, a), r) || !number(value.substr(a + 1U, b - a - 1U), g) || !number(value.substr(b + 1U), blue) ||
                !(r >= 0.0F && r <= 1.0F && g >= 0.0F && g <= 1.0F && blue >= 0.0F && blue <= 1.0F)) return fail(error, "rgb is three numbers from 0 to 1, such as rgb=.02,.05,.2");
            m.baseColor = {r, g, blue, m.baseColor.w};
            continue;
        }
        if (material != nullptr && name == "coat" && value == "none") { m.shadingModel = MaterialShadingModel::StandardPBR; m.clearCoat = 0.0F; continue; }
        if (!number(value, v)) return fail(error, std::string(name) + " needs a number, not '" + std::string(value) + "'");
        if (material != nullptr && (name == "metal" || name == "rough" || name == "coat")) {
            if (!(v >= 0.0F && v <= 1.0F)) return fail(error, std::string(name) + " goes from 0 to 1");
            if (name == "metal") m.metallic = v;
            else if (name == "rough") m.roughness = v;
            else { m.shadingModel = MaterialShadingModel::ClearCoat; m.clearCoat = 1.0F; m.clearCoatRoughness = v; }
            continue;
        }
        bool found = false;
        for (const SurfaceWearDial& d : kDials) if (name == d.name) {
            if (!(v >= d.minimum && v <= d.maximum)) return fail(error, std::string(name) + " goes from " + std::to_string(d.minimum) + " to " + std::to_string(d.maximum));
            w.*d.value = v; found = true; break;
        }
        if (!found) return fail(error, "there is no wear dial '" + std::string(name) + "'");
    }
    wear = w;
    if (material != nullptr) *material = std::move(m);
    return true;
}
VoxelMaterialDefinition make_surface_wear_material(const SurfaceWearLook& look) {
    VoxelMaterialDefinition m;   // black gloss paint, unless the look says otherwise
    m.name = look.label; m.baseColor = {0.011F, 0.0112F, 0.0115F, 1.0F}; m.roughness = 0.8F; m.metallic = 0.0F;
    m.shadingModel = MaterialShadingModel::ClearCoat; m.clearCoat = 1.0F; m.clearCoatRoughness = 0.08F;
    SurfaceWear wear;
    (void)parse_surface_wear(look.settings, wear, &m);
    m.wear = wear;
    return m;
}

} // namespace dve
