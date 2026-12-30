// Picture Glass > Make Glass from Picture: the picture chosen in Assets becomes a clear plate that throws it in sunlight
// (dve/caustic_lens.hpp, docs/CAUSTIC_GLASS.md). The files go into `Picture Glass` of the project; the mesh also into the scene.
#include "dve/editor_native.hpp"
#include "dve/inverse_mask.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>

#include "dve/asset_cooker.hpp"
#include "dve/caustic_lens.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rgba8_png.hpp"
#include "editor_native_long_job.hpp"

namespace dve::editor {
namespace {
struct Wanted { CausticLensSettings lens; CausticStand stand; bool level{}; };

// "disc 12 distance 20 tilt 20 sun 42": centimetres and degrees. An empty string, or what is wrong.
std::string read_wanted(const std::string& text, Wanted& out) {
    std::istringstream in(text); std::string word, value; Wanted w; w.lens.pictureMeters = 0.0F;
    const auto number = [&](float low, float high, float& to) {
        float n = 0.0F; if (!(in >> value)) return false;
        const auto r = std::from_chars(value.data(), value.data() + value.size(), n);
        if (r.ec != std::errc{} || r.ptr != value.data() + value.size() || !(n >= low && n <= high)) return false;
        to = n; return true;
    };
    if (!(in >> word) || (word != "disc" && word != "pane")) return "Start with disc or pane, then the width in cm, like: disc 12 distance 20";
    w.lens.round = w.lens.roundPicture = word == "disc"; float cm = 0.0F;
    if (!number(1.0F, 500.0F, cm)) return "After " + word + " comes the width in cm, 1 to 500";
    w.lens.widthMeters = cm * 0.01F;
    while (in >> word) {
        if (word == "negative") w.lens.negative = true;
        else if (word == "level") w.level = true;
        else if (word == "distance") { if (!number(1.0F, 5000.0F, cm)) return "distance is in cm, 1 to 5000"; w.stand.distanceMeters = cm * 0.01F; }
        else if (word == "picture") { if (!number(1.0F, 2000.0F, cm)) return "picture is the width of the picture in cm, 1 to 2000"; w.lens.pictureMeters = cm * 0.01F; }
        else if (word == "thick") { if (!number(0.05F, 20.0F, cm)) return "thick is in cm, 0.05 to 20"; w.lens.thicknessMeters = cm * 0.01F; }
        else if (word == "tilt") { if (!number(-60.0F, 60.0F, w.stand.tiltDegrees)) return "tilt is in degrees, -60 to 60"; }
        else if (word == "sun") { if (!number(15.0F, 90.0F, w.stand.sunHeightDegrees)) return "sun is its height in degrees, 15 to 90"; }
        else if (word == "azimuth") { if (!number(0.0F, 360.0F, w.stand.sunAzimuthDegrees)) return "azimuth is in degrees, 0 to 360"; }
        else if (word == "turn") { if (!number(-360.0F, 360.0F, w.lens.turnDegrees)) return "turn is in degrees, -360 to 360"; }
        else if (word == "contrast") { if (!number(0.1F, 8.0F, w.lens.contrast)) return "contrast is 0.1 to 8"; }
        else if (word == "detail") { float n = 0.0F; if (!number(64.0F, 2048.0F, n)) return "detail is how many cells the plate has across, 64 to 2048"; w.lens.cells = 64U; while (w.lens.cells < static_cast<std::uint32_t>(n)) w.lens.cells *= 2U; }
        else return "\"" + word + "\" is unknown. There are distance, picture, thick, tilt, sun, azimuth, turn, contrast, detail, level, negative";
    }
    if (!(w.lens.pictureMeters > 0.0F)) w.lens.pictureMeters = w.lens.widthMeters;
    if (w.level) { w.stand.sunHeightDegrees = 90.0F; w.stand.tiltDegrees = 0.0F; }
    stand_caustic_lens(w.stand, w.lens); out = w; return {};
}
bool is_picture(const std::filesystem::path& path) {
    std::string e = path.extension().string(); for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ".png" || e == ".jpg" || e == ".jpeg";
}
} // namespace

std::string NativeEditorController::picture_glass_disabled_reason() const {
    if (workspace_.mode() != EditorMode::Edit || playSession_.active()) return "Stop Play or Simulate before making glass.";
    if (longJob_) return long_job_busy_reason();
    const EditorAssetRecord* asset = assetBrowserState_.selectedId ? assetDatabase_.find(*assetBrowserState_.selectedId) : nullptr;
    return asset && is_picture(asset->relativePath) ? std::string() : "Select a PNG or JPG picture in the Assets panel first.";
}

bool NativeEditorController::open_picture_glass(bool inverse) {
    if (const std::string reason = picture_glass_disabled_reason(); !reason.empty()) { set_status(reason, true); return false; }
    pictureGlassSource_ = std::as_const(assetDatabase_).find(*assetBrowserState_.selectedId)->relativePath;
    if (inverse) {
        begin_text_edit(TextEditKind::InverseMask, 0, "256 96 0.04 20");
        set_status("Inverse Designer | resolution (64/128/256/512), steps (1-288), cutoff (0.01-0.45), width in cm (1-500). Add negative to invert.", false, 0.0F);
        return true;
    }
    begin_text_edit(TextEditKind::PictureGlass, 0, "disc 12 distance 20 tilt 20 sun 42");
    set_status("Glass from " + pictureGlassSource_.filename().string() + ": disc or pane, width in cm, then distance, picture, tilt, sun, azimuth, turn, contrast, detail, level, negative. Enter makes it", false, 0.0F);
    return true;
}

bool NativeEditorController::commit_inverse_mask() {
    InverseMaskSettings settings;
    std::string error;
    if (!parse_inverse_mask(textEdit_.buffer, settings, error)) {
        textEdit_.error = error;
        textEdit_.replaceOnNextInput = false;
        set_status(error, true, 8.0F);
        return false;
    }
    textEdit_ = {};
    const auto image = projectRoot_ / pictureGlassSource_, root = projectRoot_;
    const auto result = std::make_shared<InverseMaskResult>();
    return start_long_job(LongJobKind::ImportModel, "Inverse Designer / " + image.filename().string(),
        longJobThreshold_ + 1U, [=](LongJob& job) {
            std::string failure;
            if (!bake_inverse_mask(image, root / "Inverse Designer", settings, *result, failure,
                [&job](float p) {
                    job.report(p, p < .9F ? "Solving optical design" : "Writing geometry and preview");
                    return !job.cancelled();
                }) && !job.cancelled()) {
                std::lock_guard lock(job.mutex);
                job.error = failure;
            }
        }, [this, result, root](LongJob&) {
            if (result->folder.empty()) return false;
            const auto relative = result->folder.lexically_relative(root);
            (void)refresh_asset_database(false);
            if (!import_polygon_model(relative / result->mesh)) return false;
            std::ostringstream message;
            if (!result->summary.empty()) message << result->summary;
            else message << "Pixel errors " << result->before << " -> " << result->best;
            if (result->summary.empty() && !result->iteration) message << " (original mask retained)";
            message << ". Compare in " << (relative / "review.html").string();
            set_status(message.str(), false, 15.0F);
            return true;
        });
}

bool NativeEditorController::commit_picture_glass_text() {
    Wanted wanted;
    if (const std::string wrong = read_wanted(textEdit_.buffer, wanted); !wrong.empty()) {
        textEdit_.error = wrong; textEdit_.replaceOnNextInput = false; set_status(wrong, true, 8.0F); return false;
    }
    textEdit_ = {};
    const auto picture = pictureGlassSource_, root = projectRoot_; const std::string stem = picture.stem().string();
    const auto made = std::make_shared<std::filesystem::path>(); const auto told = std::make_shared<std::string>();
    return start_long_job(LongJobKind::ImportModel, "Glass from " + picture.filename().string(), longJobThreshold_ + 1U,
        [=](LongJob& job) {
            const auto fail = [&job](std::string message) { std::lock_guard lock(job.mutex); job.error = std::move(message); };
            std::string error; CausticPicture light; CausticLens lens; job.report(0.02F, "Reading the picture");
            if (!import_caustic_picture(root / picture, light, &error)) { fail(error); return; }
            if (!make_caustic_lens(light, wanted.lens, lens, &error, [&job](float k) { job.report(0.05F + 0.8F * k, "Shaping the glass"); return !job.cancelled(); })) { if (!job.cancelled()) fail(error); return; }
            job.report(0.88F, "Following the light");
            const CausticPicture seen = throw_caustic_picture(lens, 512U, 1.25F * lens.settings.pictureMeters, 0.0047F);
            if (job.cancelled()) return;
            // Nothing that is there already is written over
            const std::filesystem::path folder = "Picture Glass"; std::error_code none; std::filesystem::create_directories(root / folder, none);
            std::filesystem::path base; const std::array<const char*, 4> ends{".dmesh", ".dveglass", ".stl", " preview.png"};
            for (int i = 1; i < 10000; ++i) {
                base = folder / (i == 1 ? stem : stem + ' ' + std::to_string(i));
                if (std::none_of(ends.begin(), ends.end(), [&](const char* e) { return std::filesystem::exists(root / (base.string() + e), none); })) break;
            }
            const auto file = [&](const char* e) { return root / (base.string() + e); };
            const bool good = save_caustic_lens(file(".dveglass"), lens, &error) && write_caustic_stl(file(".stl"), lens, &error) &&
                              write_rgba8_png(file(" preview.png"), 512U, 512U, caustic_picture_to_rgba8(seen, bright_place(seen)), &error) &&
                              write_dmesh(file(".dmesh"), caustic_lens_polygons(lens), &error);
            if (!good) { fail(error); return; }
            *made = base.string() + ".dmesh";
            std::ostringstream s; s.precision(2); s << std::fixed << "Hills " << lens.relief * 1000.0F << " mm high. Files are in Picture Glass; in a scene of plants: glass:picture-" << (wanted.lens.round ? "disc" : "pane") << " lens=\"" << base.filename().string() << ".dveglass\"";
            *told = s.str(); job.report(1.0F, "Glass ready");
        },
        [this, made, told](LongJob&) {
            if (made->empty()) return false;
            (void)refresh_asset_database(false);
            const bool placed = import_polygon_model(*made); set_status(*told, false, 12.0F); return placed;
        });
}
} // namespace dve::editor
