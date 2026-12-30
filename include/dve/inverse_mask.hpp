#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace dve {
struct InverseMaskSettings {
    unsigned size = 256, steps = 96;
    double cutoff = 0.04, widthCm = 20;
    bool negative = false;
};
struct InverseMaskResult {
    std::filesystem::path folder;
    unsigned before{}, best{}, last{}, iteration{}, exposureError{};
};
bool parse_inverse_mask(std::string_view text, InverseMaskSettings& settings, std::string& error);
// Creates a fresh subdirectory on success. Returning false from progress cancels the bake.
bool bake_inverse_mask(const std::filesystem::path& image, const std::filesystem::path& parent,
                       const InverseMaskSettings& settings, InverseMaskResult& out,
                       std::string& error, const std::function<bool(float)>& progress = {});
}
