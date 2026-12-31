// Picture Glass > Make Glass from Picture: a picture of the project becomes a mesh in the scene
#include <cmath>
#include "dve/beam_lighting.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dve/caustic_lens.hpp"
#include "dve/editor_native.hpp"
#include "dve/editor_native_renderer.hpp"
#include "dve/inverse_mask.hpp"
#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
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
        InverseMaskSettings s;
        InverseMaskResult result;
        check(!parse_inverse_mask("256 999 .04 20",s,error),"reject too many steps");
        check(!parse_inverse_mask("256 20 nan 20",s,error),"reject invalid frequency");
        check(parse_inverse_mask("64 8 .04 20 negative",s,error) && s.negative,"inverted mask");
        const auto image=root/"pictures"/"spot.png";
        const auto dest=root/"test-bakes";
        check(!bake_inverse_mask(image,dest,s,result,error,[](float k){return k<.3F;}) &&
              !std::filesystem::exists(dest),"cancel before publication");
        check(bake_inverse_mask(image,dest,s,result,error) && result.best<=result.before,"best score retained");
        const auto first=result.folder;
        const auto vox=read_dvox(first/"stencil.dvox");
        check(vox.success && vox.asset.object.occupied_voxel_count()>0 &&
              vox.asset.object.occupied_voxel_count()<4096,"voxel stencil has openings and solid cells");
        check(bake_inverse_mask(image,dest,s,result,error) && first!=result.folder &&
              std::filesystem::exists(first/"mask.png"),"variants keep original files");
        check(write_rgba8_png(root/"blank.png",64,64,std::vector<std::uint8_t>(64*64*4,255),&error),"blank input");
        check(!bake_inverse_mask(root/"blank.png",dest,s,result,error),"reject blank");
        check(!parse_inverse_mask("shadow 64 20 ../bad.png",s,error),"reject paths outside picture folder");
        check(!parse_inverse_mask("litho 32 20 2 1 1",s,error),"reject reversed thickness");
        check(parse_inverse_mask(" litho 32 20 0.8 3.2 1.2",s,error),"lithophane settings");
        check(bake_inverse_mask(image,dest,s,result,error),"lithophane bake");
        auto relief=read_dmesh(result.folder/"lithophane.dmesh");
        check(relief && std::abs(relief.asset.bounds.maximum.y-.0032F)<.0001F &&
              std::abs(relief.asset.bounds.minimum.y)<1.e-6F,"plate thickness");
        check(std::filesystem::file_size(result.folder/"lithophane.stl",none)==84+50*(4*31*31+8*31),"STL face count");
        check(parse_inverse_mask("shadow 64 20 spot.png",s,error),"two shadow settings");
        check(bake_inverse_mask(image,dest,s,result,error) && result.frontMiss==0 && result.sideMiss==0,
              "both projections satisfied");
        const auto volume=read_dvox(result.folder/"sculpture.dvox");
        check(volume.success,"read voxel sculpture");
        bool matches=volume.success;
        for (int y=0;y<64;++y) for (int x=0;x<64;++x) {
            bool front=false,side=false;
            for (int z=0;z<64;++z) {
                front|=volume.asset.object.material_at({x-32,63-y,z-32})!=0;
                side|=volume.asset.object.material_at({z-32,63-y,x-32})!=0;
            }
            bool expected=(x-20)*(x-20)+(y-24)*(y-24)<150;
            matches=matches && front==expected && side==expected;
        }
        check(matches,"saved volume matches target from both directions");
        check(write_rgba8_png(root/"pictures"/"blank.png",64,64,std::vector<std::uint8_t>(64*64*4,255),&error),"second target");
        s.sideImage="blank.png";
        check(bake_inverse_mask(image,dest,s,result,error) && result.frontMiss==0 && result.sideMiss>0,
              "incompatible shadow rows reported");
        check(!parse_inverse_mask("lantern 32 20 10 5",s,error),"reject wall inside shade");
        check(!parse_inverse_mask("lantern 32 20 80 150",s,error),"reject light outside shade");
        check(!parse_inverse_mask("engrave 64 20 1 90 0",s,error),"reject horizontal light");
        check(parse_inverse_mask("lantern 48 20 80 4",s,error),"wall settings");
        check(bake_inverse_mask(image,dest,s,result,error) && result.finalRmse<result.initialRmse,
              "two lamps improve the projected circle");
        check(bool(read_dmesh(result.folder/"lantern.dmesh")) &&
              std::filesystem::file_size(result.folder/"lantern.stl",none)>84,"lantern exports");
        s.separationMm=0;
        check(bake_inverse_mask(image,dest,s,result,error),"single lamp bake");
        check(parse_inverse_mask("engrave 64 12 3 210 10",s,error),"engraving settings");
        check(bake_inverse_mask(image,dest,s,result,error) && result.finalRmse<result.initialRmse,
              "directional shading fit");
        auto plate=read_dmesh(result.folder/"engraving.dmesh");
        check(plate && plate.asset.bounds.minimum.y==0 && plate.asset.bounds.maximum.y<=.004001F &&
              plate.asset.bounds.maximum.y>.001F,"depth limit and backing");
        auto path=result.folder;
        check(!bake_inverse_mask(image,dest,s,result,error,[](float k){return k<.9F;}) &&
              result.folder==path && !std::filesystem::exists(dest/"spot Engraving 2"),
              "late cancellation leaves no partial geometry");
        // Same unresolved contact array as the NumPy reconstruction. Never return a worse mask.
        std::vector<std::uint8_t> dots(256*256*4,0);
        for (int y=65; y<=191; y+=14) for (int x=65; x<=191; x+=14)
            for (int j=y-2; j<y+2; ++j) for (int i=x-2; i<x+2; ++i)
                for (int ch=0; ch<4; ++ch) dots[static_cast<std::size_t>((j*256+i)*4+ch)]=255;
        check(write_rgba8_png(root/"dots.png",256,256,dots,&error),"test grid");
        check(bake_inverse_mask(root/"dots.png",dest,{256,288,.04,20,false},result,error) &&
              result.before==1600 && result.best==1600 && result.iteration==0 && result.last>result.best,
              "a worse final iterate must not replace the original");
    }
    {
        const auto owner = std::make_unique<NativeEditorController>(); NativeEditorController& c = *owner; c.configure_ai_assistant(root); check(c.asset_database().scan(nullptr, &error), "the assets are read: " + error); c.resize(1600, 900);
        c.refresh_menu_state();
        const MenuAction* entry = std::as_const(c.workspace().menus()).find("glass.from_picture");
        check(entry != nullptr && !entry->enabled, "without a picture the menu entry is off"); check(!c.dispatch_action("glass.from_picture"), "and does nothing");

        const EditorAssetRecord* picture = std::as_const(c.asset_database()).find_path("pictures/spot.png"); check(picture != nullptr, "the picture is an asset"); if (picture == nullptr) return 1;
        c.asset_browser_state().selectedId = picture->id; c.refresh_menu_state(); check(entry->enabled, "with a picture the entry is on");
        const std::size_t before = c.workspace().document().objects().size();

        bool launched=false;
        c.set_optics_launcher([&]{launched=true;return true;});
        check(c.workspace().menus().find("optics.forge") && c.dispatch_action("optics.forge") && launched,
              "launch Forge optical bench from editor");
        check(c.dispatch_action("beam.0"),"open caustics");
        c.text_input("1 0.08"); (void)c.key_down("enter",false,false,false);
        check(c.dispatch_action("beam.8"),"open last slot");
        c.text_input("1 2 3 0 0 0 9 2 1 .02 12"); (void)c.key_down("enter",false,false,false);
        check(c.status().error,"reject zero direction");
        c.text_input("1 2 3 0 0 -1 9 2 1 .02 12"); (void)c.key_down("enter",false,false,false);
        player::BeamLighting restored;
        check(restored.load(root) && restored.sun && restored.density==.08F && restored.slots[7] &&
              restored.slots[7]->power.x==9 && !restored.slots[0],"restore project beams");
        check(c.dispatch_action("beam.8") && c.text_edit().buffer==restored.row(8),"reopen laser");
        c.text_input("off"); (void)c.key_down("enter",false,false,false);
        check(restored.load(root) && !restored.slots[7] && restored.sun,"remove one laser");
        check(c.dispatch_action("inverse.mask") && c.text_edit().kind==TextEditKind::InverseMask, "inverse field opens");
        {   // The field is drawn, not just open: label and typed value reach the canvas.
            struct Canvas final : IEditorCanvas {
                void fill(UiRect, EditorColor) const override {}
                void outline(UiRect, EditorColor) const override {}
                void line(int, int, int, int, EditorColor, int) const override {}
                void text(int, int, std::string_view value, EditorColor) const override { texts.emplace_back(value); }
                [[nodiscard]] int text_width(std::string_view value) const override { return static_cast<int>(value.size()) * 7; }
                mutable std::vector<std::string> texts;
            } canvas;
            render_native_editor(canvas, c, 1600, 900);
            bool label=false, value=false;
            for (const std::string& drawn : canvas.texts) {
                label = label || drawn == "Inverse: ";
                value = value || drawn.rfind(c.text_edit().buffer, 0) == 0;
            }
            check(label && value, "inverse field is rendered with its value");
        }
        c.text_input("65 2 .04 20");
        (void)c.key_down("enter", false, false, false);
        check(c.status().error && !c.long_job_active(), "invalid stencil size rejected");
        (void)c.key_down("escape", false, false, false);
        check(c.dispatch_action("inverse.mask"), "inverse field reopens");
        c.text_input("64 8 .04 20");
        (void)c.key_down("enter", false, false, false);
        while (c.wait_for_long_job(110.0)) {}
        check(!c.status().error && c.workspace().document().objects().size()==before+1, "stencil placed " + c.status().text);
        for (auto file : {"preview.png","target.png","mask.png","error.png","settings.txt","stencil.dmesh","stencil.dvox","review.html"})
            check(std::filesystem::exists(root / "Inverse Designer" / "spot" / file),file);
        check(c.workspace().commands().undo(c.workspace().document()).success,"undo stencil");
        picture=std::as_const(c.asset_database()).find_path("pictures/spot.png");
        if (!picture) return 1;
        c.asset_browser_state().selectedId = picture->id;
        c.refresh_menu_state();

        for (const auto id : {"inverse.shadow","inverse.litho","inverse.lantern","inverse.engrave"}) {
            check(c.dispatch_action(id),"open optics tool");
            (void)c.key_down("enter",false,false,false);
            while (c.wait_for_long_job(110.0)) {}
            check(!c.status().error && c.workspace().document().objects().size()==before+1,
                  "optical mesh placed " + c.status().text);
            check(c.workspace().commands().undo(c.workspace().document()).success,"undo optical mesh");
            picture=std::as_const(c.asset_database()).find_path("pictures/spot.png");
            if (!picture) return 1;
            c.asset_browser_state().selectedId=picture->id;
            c.refresh_menu_state();
        }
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
