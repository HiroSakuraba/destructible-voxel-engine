#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace dve {
enum class InverseMode { Stencil, Shadow, Lithophane, Lantern, Engraving };
struct InverseMaskSettings {
    unsigned size = 256, steps = 96;
    double cutoff = 0.04, widthCm = 20;
    bool negative = false;
    InverseMode mode = InverseMode::Stencil;
    double thinMm = .8, thickMm = 3.2, absorption = 1.2;
    double distanceCm = 80, separationMm = 2;
    double depthMm = 2, azimuth = 240, elevation = 6;
    std::string sideImage; // Optional sibling image for the second shadow.
};
inline bool valid_optical_design(const InverseMaskSettings& s) {
    if (!(s.widthCm>=1 && s.widthCm<=500 && s.size>=32 && s.size<=256)) return false;
    if (s.mode==InverseMode::Lantern)
        return s.size<=128 && s.distanceCm>s.widthCm && s.distanceCm<=10000 &&
               s.separationMm>=0 && s.separationMm<=5*s.widthCm;
    return s.mode==InverseMode::Engraving && s.depthMm>=.1 && s.depthMm<=20 &&
           s.azimuth>=0 && s.azimuth<=360 && s.elevation>=5 && s.elevation<=85;
}
struct InverseMaskResult {
    std::filesystem::path folder;
    std::string mesh = "stencil.dmesh";
    std::string summary;
    double initialRmse{}, finalRmse{};
    unsigned frontMiss{}, sideMiss{};
    unsigned before{}, best{}, last{}, iteration{}, exposureError{};
};
bool parse_inverse_mask(std::string_view text, InverseMaskSettings& settings, std::string& error);
// Creates a fresh subdirectory on success. Returning false from progress cancels the bake.
bool bake_inverse_mask(const std::filesystem::path& image, const std::filesystem::path& parent,
                       const InverseMaskSettings& settings, InverseMaskResult& out,
                       std::string& error, const std::function<bool(float)>& progress = {});
}
