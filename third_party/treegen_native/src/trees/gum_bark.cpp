// The smooth bark of gum trees, shed in sheets. Ported from plants/gum-bark.js.
#include "bark_patterns.hpp"

namespace treegen {

using std::abs, std::max, std::min, std::sin;

static constexpr GumSkin skins[] = {
    {"River Red Gum", "spotted", "sheet", 6, 3, 0.41, 0.132, 0.132},
    {"Blakely’s Red Gum", "spotted", "sheet", 6, 3, 0.42, 0.077, 0.136},
    {"Snow Gum", "spotted", "sheet", 7, 2, 0.57, 0.224, 0.22},
    {"Sydney Red Gum", "spotted", "sheet", 5, 4, 0.38, 0.143, 0.081},
    {"Spotted Gum", "spotted", "dimple", 13, 10, 0.49, 0.061, 0.135},
    {"Ghost Gum", "spotted", "powder", 5, 2, 0.06, 0.017, 0.028},
    {"Scribbly Gum", "scribbly", "gallery", 6, 4, 0.18, 0.072, 0.071},
    {"Mountain Grey Gum", "spotted", "sheet", 6, 3, 0.42, 0.077, 0.136},
    {"Karri", "spotted", "sheet", 4, 2, 0.42, 0.164, 0.14},
    {"Salmon Gum", "satin", "sheet", 5, 2, 0.26, 0.147, 0.065},
    {"Lemon-scented Gum", "smooth", "sheet", 5, 3, 0.19, 0.065, 0.07},
    {"Mountain Gum", "smooth", "sheet", 5, 3, 0.19, 0.065, 0.07},
    {"Yellow Gum", "smooth", "sheet", 5, 3, 0.19, 0.065, 0.07},
    {"Wandoo", "smooth", "sheet", 6, 3, 0.3, 0.095, 0.078},
    {"Forest Red Gum", "mottled", "sheet", 6, 3, 0.47, 0.115, 0.126},
};

const GumSkin* gumSkin(std::string_view type, std::string_view species) {
  const auto skin = std::ranges::find(skins, species, &GumSkin::species);
  return skin != std::end(skins) && skin->type == type ? skin : nullptr;
}

BarkPattern gumBark(const GumSkin& skin, const BarkKind& kind, const Noise& noise) {
  const int across = kind.period(skin.across), along = kind.period(skin.along);
  const int seam_rows = max(2, int(rounded(along / 2.0)));
  const bool has_sheets = skin.style == "sheet", has_dimples = skin.style == "dimple";
  const bool has_powder = skin.style == "powder", has_galleries = skin.style == "gallery";
  return [=, &noise, contrast = skin.contrast, depth = kind.groove_depth](BarkSample& s, double u, double v) {
    const double x = u + 0.058 * s.drift + 0.018 * s.grain + 0.008 * s.chip;
    const double y = v + 0.074 * s.grain + 0.028 * s.chip;
    const double breakup = eased(0.46 + 1.23 * s.drift + 0.24 * s.grain);
    const double broad = noise.noise(x, y, across, along);
    const double broad_share = 0.64 - 0.3 * breakup, small_share = 0.36 + 0.3 * breakup;
    const double age = broad_share * broad + small_share * noise.noise(x, y, across * 2, along * 2) + 0.052 * s.chip +
                       0.024 * s.grit;
    const double band =
        0.41 * eased((age - 0.33) * 19) + 0.38 * eased((age - 0.55) * 23) + 0.21 * eased((age - 0.71) * 26);
    const double peel = min({abs(age - 0.35), abs(age - 0.57), abs(age - 0.73)});
    const double edge = eased(1 - 30 * peel) * eased(0.7 + 0.9 * s.grain + 0.75 * s.chip);
    double ribbon = 0, lip = 0, dimple = 0, powder = 0, gallery = 0;
    if (has_sheets) {
      const double seam = noise.noise(x, y, across * 4, seam_rows) + 0.13 * s.grain;
      ribbon = eased((seam - 0.72) * 12) * eased(0.75 + 1.5 * s.drift);
      lip = ribbon * eased(1 - abs(seam - 0.78) * 17);
    }
    if (has_dimples) dimple = eased((broad - 0.62) * 4.2);
    if (has_powder) powder = eased(0.52 + 0.74 * s.chip + 0.58 * s.grit + 0.3 * s.drift);
    if (has_galleries) {
      const double trail = 3 * u + 0.28 * sin(4 * PI * v) + 0.131 * sin(14 * PI * v) +
                           0.057 * sin(46 * PI * v + 2 * PI * u) + 0.048 * s.chip;
      gallery = eased(1 - 70 * abs(trail - rounded(trail))) * eased((noise.noise(x, y, 5, 6) - 0.44) * 5);
    }
    s.groove = contrast * (edge * 0.26 + 0.33 * dimple + 0.21 * ribbon) + 0.16 * gallery;
    const double layers = 0.081 * band + 0.086 * edge + 0.17 * lip - 0.18 * dimple - 0.038 * ribbon;
    const double lift = 0.029 * s.drift + 0.016 * s.grain + contrast * layers - 0.025 * gallery + 0.021 * powder;
    s.relief = s.scar + depth * lift;
    s.stain = contrast * (band - 0.5 - 0.1 * edge - 0.17 * dimple - 0.12 * ribbon) - 0.23 * gallery + 0.043 * powder;
    s.fleck = band;
    s.peel_roughness = 0.13 * band + 0.12 * powder - 0.11 * dimple + 0.046 * ribbon;
  };
}

}  // namespace treegen
