#include "dve/rig_cooker.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void usage() {
    std::cout << "dve_cook_rig <source.gltf|source.glb> --output <asset.dverig> [options]\n"
                 "  --separate <name>   give this material or mesh node a part of its own, so a game can\n"
                 "                      change or hide it (repeatable; emissive materials get one too, except with --whole)\n"
                 "  --whole             keep a skinned character in one mesh: one draw per material and one\n"
                 "                      copy of its textures, instead of a part for every bone; what glows stays in it\n"
                 "                      too, unless --separate names it\n"
                 "  --no-textures\n"
                 "  --no-tangents\n"
                 "  --list              print every bone, clip and part\n";
}
}

int main(int argc, char** argv) {
    try {
        if (argc < 2) { usage(); return 2; }
        const std::filesystem::path source = argv[1];
        std::filesystem::path output;
        dve::RigCookOptions options;
        bool list = false;
        for (int i = 2; i < argc; ++i) {
            const std::string_view arg = argv[i];
            const auto value = [&]() -> std::string {
                if (i + 1 >= argc) throw std::runtime_error("missing value for " + std::string(arg));
                return argv[++i];
            };
            if (arg == "--output") output = value();
            else if (arg == "--separate") options.separate.push_back(value());
            else if (arg == "--no-textures") options.preserveTextures = false;
            else if (arg == "--whole") options.whole = true;
            else if (arg == "--no-tangents") options.generateTangents = false;
            else if (arg == "--list") list = true;
            else throw std::runtime_error("unknown option: " + std::string(arg));
        }
        if (output.empty()) throw std::runtime_error("--output is required");
        std::vector<dve::ImportDiagnostic> diagnostics;
        const dve::RiggedModelAsset asset = dve::cook_rigged_model(source, options, &diagnostics);
        for (const auto& d : diagnostics) std::cerr << dve::to_string(d.severity) << " [" << d.code << "] " << d.message << '\n';
        for (const std::string& name : options.separate)
            if (std::none_of(asset.parts.begin(), asset.parts.end(), [&](const auto& p) { return p.name == name; }))
                std::cerr << "Warning [RIG_SEPARATE] nothing in the model is called '" << name << "'\n";
        std::string error;
        if (!dve::write_dverig(output, asset, &error)) throw std::runtime_error(error);
        std::size_t triangles = 0, smooth = asset.skin ? asset.skin->mesh.indices.size() / 3U : 0U;
        for (const auto& part : asset.parts) triangles += part.mesh.indices.size() / 3U;
        std::cout << source.filename().string() << " -> " << output.filename().string() << ": " << asset.skeleton.bones.size() << " bones, "
                  << asset.clips.size() << " clips, " << asset.parts.size() << " parts, " << triangles << " rigid and " << smooth
                  << " smooth triangles\n";
        if (list) {
            for (const auto& bone : asset.skeleton.bones)
                std::cout << "  bone " << bone.name << (bone.parent < 0 ? "" : " < " + asset.skeleton.bones[static_cast<std::size_t>(bone.parent)].name) << '\n';
            for (const auto& clip : asset.clips) std::cout << "  clip " << clip.clip.name << " " << clip.clip.durationSeconds << " s\n";
            for (const auto& part : asset.parts)
                std::cout << "  part " << part.name << " on " << asset.skeleton.bones[part.bone].name << ", " << part.mesh.indices.size() / 3U << " triangles\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "dve_cook_rig: " << e.what() << '\n';
        return 2;
    }
}
