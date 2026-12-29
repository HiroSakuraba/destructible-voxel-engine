// Picture Glass > Make Glass from Picture: a picture of the project becomes a mesh in the scene
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "dve/caustic_lens.hpp"
#include "dve/editor_native.hpp"
#include "dve/rgba8_png.hpp"

using namespace dve; using namespace dve::editor;
namespace {
int failures = 0;
void check(bool good, const std::string& what) { if (!good) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / "dve_editor_picture_glass_tests"; std::error_code none;
    std::filesystem::remove_all(root, none); std::filesystem::create_directories(root / "pictures"); std::string error;
    std::vector<std::uint8_t> pixels; for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) { const auto v = static_cast<std::uint8_t>((x - 20) * (x - 20) + (y - 24) * (y - 24) < 150 ? 255 : 10); pixels.insert(pixels.end(), {v, v, v, 255U}); }
    check(write_rgba8_png(root / "pictures" / "spot.png", 64U, 64U, pixels, &error), "the picture: " + error);
    {
        const auto owner = std::make_unique<NativeEditorController>(); NativeEditorController& c = *owner; c.configure_ai_assistant(root); check(c.asset_database().scan(nullptr, &error), "the assets are read: " + error); c.resize(1600, 900);
        c.refresh_menu_state();
        const MenuAction* entry = std::as_const(c.workspace().menus()).find("glass.from_picture");
        check(entry != nullptr && !entry->enabled, "without a picture the menu entry is off"); check(!c.dispatch_action("glass.from_picture"), "and does nothing");

        const EditorAssetRecord* picture = std::as_const(c.asset_database()).find_path("pictures/spot.png"); check(picture != nullptr, "the picture is an asset"); if (picture == nullptr) return 1;
        c.asset_browser_state().selectedId = picture->id; c.refresh_menu_state(); check(entry->enabled, "with a picture the entry is on");
        const std::size_t before = c.workspace().document().objects().size();

        // What is typed wrongly stays in the field, with the reason
        for (const char* wrong : {"", "bowl 12", "disc", "disc wide", "disc 12 distance", "disc 12 distance 20 colour 3", "disc 12 sun 4", "disc nan"}) {
            check(c.dispatch_action("glass.from_picture") && c.text_edit().kind == TextEditKind::PictureGlass, "the field opens");
            (void)c.key_down("a", true, false, false); (void)c.key_down("backspace", false, false, false); c.text_input(wrong); (void)c.key_down("enter", false, false, false);
            check(!c.long_job_active() && c.text_edit().kind == TextEditKind::PictureGlass && c.status().error, std::string("refused: '") + wrong + "': " + c.status().text);
            (void)c.key_down("escape", false, false, false);
        }
        for (int time = 0; time < 2; ++time) { // the second one gets its own name
            check(c.dispatch_action("glass.from_picture"), "the field opens again: " + c.status().text); c.text_input("disc 12 distance 20 tilt 20 sun 42 detail 64"); (void)c.key_down("enter", false, false, false);
            while (c.wait_for_long_job(110.0)) {} /* the glass, then its import */ check(!c.status().error, "the glass is made: " + c.status().text);
        }
        check(c.workspace().document().objects().size() == before + 2U, "two objects are in the scene");
        for (const char* file : {"spot.dmesh", "spot.dveglass", "spot.stl", "spot preview.png", "spot 2.dmesh", "spot 2.dveglass"}) check(std::filesystem::exists(root / "Picture Glass" / file, none), std::string("there is no ") + file);
        CausticLens lens; check(load_caustic_lens(root / "Picture Glass" / "spot.dveglass", lens, &error), "the glass is read back: " + error);
        check(std::abs(lens.settings.widthMeters - 0.12F) < 1.0e-6F && lens.settings.round && std::abs(lens.settings.distanceMeters - 0.20F) < 1.0e-6F && lens.relief > 0.0F, "it is the glass that was asked for: " + std::to_string(lens.settings.widthMeters) + " m wide, " + std::to_string(lens.settings.distanceMeters) + " m away, " + std::to_string(lens.relief) + " m high");
        check(c.workspace().commands().undo(c.workspace().document()).success, "one undo takes the last one away"); check(c.workspace().document().objects().size() == before + 1U, "and only that one");
    }
    std::filesystem::remove_all(root, none);
    if (!failures) std::cout << "picture glass editor tests passed\n"; return failures ? 1 : 0;
}
