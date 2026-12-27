#pragma once

// glTF -> rigged model (dve/rigged_model.hpp). Part of the asset pipeline library.

#include <filesystem>
#include <string>
#include <vector>

#include "dve/asset_cooker.hpp"
#include "dve/rigged_model.hpp"

namespace dve {

struct RigCookOptions {
    bool generateTangents{true};
    bool preserveTextures{true};
    // Materials or mesh nodes that get parts of their own (named after them), so a game can change
    // that material cheaply or hide that part. Emissive materials always do.
    std::vector<std::string> separate;
};

// Throws std::runtime_error when the file cannot be read or has nothing to draw.
[[nodiscard]] RiggedModelAsset cook_rigged_model(
    const std::filesystem::path& source, const RigCookOptions& options = {},
    std::vector<ImportDiagnostic>* diagnostics = nullptr);
[[nodiscard]] RiggedModelAsset cook_rigged_scene(
    const ImportedScene& scene, const RigCookOptions& options = {},
    std::vector<ImportDiagnostic>* diagnostics = nullptr);

} // namespace dve
