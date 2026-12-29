// Any picture -> a clear plate whose shape throws that picture in sunlight. docs/CAUSTIC_GLASS.md
#include "dve/asset_cooker.hpp"
#include "dve/caustic_lens.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rgba8_png.hpp"

#include <charconv>
#include <string_view>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace dve; namespace fs = std::filesystem;
    try {
        if (argc < 3 || std::string_view(argv[1]) == "--help") {
            std::cout << "dve_cook_caustic PICTURE OUTPUT... [options]\n"
                         "PICTURE  .png, .jpg, .ppm or .pgm; white places get the light. Or a .dveglass file made before.\n"
                         "OUTPUT   any of: .dveglass (for glass:picture-disc lens=FILE), .dmesh (a glass mesh), .stl (millimetres, to be cut or\n"
                         "         printed), .png (what the plate throws, worked out ray by ray)\n"
                         "  --size M          width of the plate (0.12)       --picture-size M  of the picture (as the plate)\n"
                         "  --distance M      to the picture (0.20)           --thick M         at the thinnest place (0.005)\n"
                         "  --shape disc|pane                                 --ior N           of the glass (1.5)\n"
                         "  --sun-height DEG  above the horizon (42)          --sun-azimuth DEG clockwise from north (215)\n"
                         "  --tilt DEG        of the plate to the sun (20)    --turn DEG        of the picture\n"
                         "  --contrast N      exponent (1)                    --darkest N       light left in black places (0.04)\n"
                         "  --negative        dark places get the light       --cells N         64 .. 2048 across (512)\n"
                         "  --rounds N        corrections, 0 .. 8 (2)         --flat            sun straight above, plate and table level\n";
            return argc < 2 || std::string_view(argv[1]) == "--help" ? 0 : 2;
        }
        CausticLensSettings s; s.widthMeters = 0.12F; s.pictureMeters = 0.0F; CausticStand stand; std::vector<fs::path> files; bool flat = false;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i]; if (!a.starts_with("--")) { files.emplace_back(a); continue; }
            if (a == "--negative") { s.negative = true; continue; } if (a == "--flat") { flat = true; continue; }
            if (++i >= argc) throw std::invalid_argument(a + " needs a value"); const std::string_view v = argv[i];
            if (a == "--shape") { if (v != "disc" && v != "pane") throw std::invalid_argument("--shape is disc or pane"); s.round = s.roundPicture = v == "disc"; continue; }
            float n = 0.0F; if (const auto r = std::from_chars(v.data(), v.data() + v.size(), n); r.ec != std::errc{} || r.ptr != v.data() + v.size()) throw std::invalid_argument(a + " is not a number: " + std::string(v));
            if (a == "--size") s.widthMeters = n; else if (a == "--picture-size") s.pictureMeters = n; else if (a == "--distance") stand.distanceMeters = n; else if (a == "--thick") s.thicknessMeters = n; else if (a == "--ior") s.indexOfRefraction = n;
            else if (a == "--sun-height") stand.sunHeightDegrees = n; else if (a == "--sun-azimuth") stand.sunAzimuthDegrees = n; else if (a == "--tilt") stand.tiltDegrees = n; else if (a == "--turn") s.turnDegrees = n; else if (a == "--contrast") s.contrast = n; else if (a == "--darkest") s.darkest = n;
            else if (a == "--cells" || a == "--rounds") { if (!(n >= 0.0F && n <= 4096.0F)) throw std::invalid_argument(a + " is out of range"); (a == "--cells" ? s.cells : s.rounds) = static_cast<std::uint32_t>(n); } else throw std::invalid_argument("there is no option " + a);
        }
        if (files.size() < 2U) throw std::invalid_argument("name a picture and at least one file to write");
        for (std::size_t i = 1; i < files.size(); ++i) { const auto e = files[i].extension(); if (e != ".dveglass" && e != ".dmesh" && e != ".stl" && e != ".png") throw std::invalid_argument("files to write end in .dveglass, .dmesh, .stl or .png: " + files[i].string()); if (fs::exists(files[i])) throw std::invalid_argument(files[i].string() + " is there already"); }
        std::string error; CausticLens lens;
        if (files[0].extension() == ".dveglass") { if (!load_caustic_lens(files[0], lens, &error)) throw std::runtime_error(error); }
        else {
            CausticPicture picture; if (!import_caustic_picture(files[0], picture, &error)) throw std::runtime_error(error);
            if (!(s.pictureMeters > 0.0F)) s.pictureMeters = s.widthMeters; if (flat) { stand.sunHeightDegrees = 90.0F; stand.tiltDegrees = 0.0F; } stand_caustic_lens(stand, s);
            int told = -1; if (!make_caustic_lens(picture, s, lens, &error, [&](float k) { if (const int t = static_cast<int>(k * 10.0F); t > told) { told = t; std::cerr << (t * 10) << "% " << std::flush; } return true; })) throw std::runtime_error(error); std::cerr << '\n';
        }
        std::cout << "relief " << lens.relief * 1000.0F << " mm, steepest " << lens.steepestDegrees << " degrees, " << lens.error * 100.0F << " % of the light lands in the wrong place\n";
        for (std::size_t i = 1; i < files.size(); ++i) {
            const auto e = files[i].extension(); bool good = false;
            if (e == ".dveglass") good = save_caustic_lens(files[i], lens, &error);
            else if (e == ".stl") good = write_caustic_stl(files[i], lens, &error);
            else if (e == ".dmesh") { const auto mesh = caustic_lens_polygons(lens); good = write_dmesh(files[i], mesh, &error); }
            else { const CausticPicture seen = throw_caustic_picture(lens, 768U, 1.25F * lens.settings.pictureMeters, 0.0047F); good = write_rgba8_png(files[i], 768U, 768U, caustic_picture_to_rgba8(seen, bright_place(seen)), &error); }
            if (!good) throw std::runtime_error(error); std::cout << "wrote " << files[i].string() << '\n';
        }
        return 0;
    } catch (const std::exception& e) { std::cerr << "dve_cook_caustic: " << e.what() << '\n'; return 1; }
}
