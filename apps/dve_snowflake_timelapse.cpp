// Films a snow crystal growing from its seed: one picture per stage, as clear ice, numbered for ffmpeg.
//   dve_snowflake_timelapse <out folder> [--frames 144] [--size 1080] [name=value ...]
// Names are the Snowflake node's dials: humidity temperature growth imperfections flutter facets lean thickness ridges
// rime seed detail gem fire, and backdrop=r,g,b. Then, for example:
//   ffmpeg -framerate 24 -i frame%04d.ppm -c:v libx264 -crf 18 -pix_fmt yuv420p snowflake.mp4
#include "dve/cryo/snowflake_gpu.hpp"
#include "dve/cryo/snowflake_grow.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) try {
    if (argc < 2) {
        std::cerr << "dve_snowflake_timelapse <out folder> [--frames n] [--size pixels] [name=value ...]\n";
        return 2;
    }
    dve::cryo::SnowflakeDials dials;
    dials.detail = 320;
    float thickness = 0.35f, ridges = 0.45f, rime = 0.0f, second = 0.0f, turn = 30.0f;
    dve::cryo::IcePicture view;
    int frames = 144, size = 1080;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--frames" && i + 1 < argc) { frames = std::clamp(std::atoi(argv[++i]), 2, 2000); continue; }
        if (a == "--size" && i + 1 < argc) { size = std::clamp(std::atoi(argv[++i]), 64, 2048); continue; }
        const auto eq = a.find('=');
        if (eq == std::string::npos) throw std::runtime_error("not name=value: " + a);
        const std::string name = a.substr(0, eq);
        const char* val = a.c_str() + eq + 1;
        if (name == "backdrop") {
            if (std::sscanf(val, "%f,%f,%f", &view.backdrop[0], &view.backdrop[1], &view.backdrop[2]) != 3) throw std::runtime_error("backdrop takes r,g,b");
            continue;
        }
        char* end = nullptr;
        const float x = std::strtof(val, &end);
        if (end == val || *end != '\0' || !std::isfinite(x)) throw std::runtime_error("not a finite number: " + a);
        if (name == "humidity") dials.humidity = x;
        else if (name == "temperature") dials.temperature_c = x;
        else if (name == "growth") dials.growth = x;
        else if (name == "imperfections") dials.imperfections = x;
        else if (name == "flutter") dials.flutter = x;
        else if (name == "facets") dials.facets = x;
        else if (name == "lean") dials.lean = x;
        else if (name == "seed") dials.seed = static_cast<std::uint32_t>(x);
        else if (name == "change_at") dials.change_at = x;
        else if (name == "later_temperature") dials.later_temperature_c = x;
        else if (name == "later_humidity") dials.later_humidity = x;
        else if (name == "detail") dials.detail = static_cast<int>(x);
        else if (name == "thickness") thickness = x;
        else if (name == "ridges") ridges = x;
        else if (name == "rime") rime = x;
        else if (name == "second") second = x;
        else if (name == "turn") turn = x;
        else if (name == "gem") view.gem = x >= 0.5f;
        else if (name == "fire") view.fire = x;
        else
            throw std::runtime_error("no dial called " + name);
    }
    std::string why;
    if (!dve::cryo::use_snowflake_gpu(&why)) throw std::runtime_error("filming needs a graphics card: " + why);
    const std::filesystem::path out(argv[1]);
    std::filesystem::create_directories(out);

    // grown once to learn how big it gets, so that the frame and the velvet hold still in the film
    const auto whole = dve::cryo::grow_snowflake(dials);
    const auto finished = dve::cryo::shaped_snowflake(whole, thickness, ridges, dials.seed, rime, second, turn);
    view.width = view.height = size;
    view.frame_radius = finished.radius / finished.dx;
    view.frame_half = finished.half_height / finished.dx;
    view.view_height = (view.gem ? 1.4f : 1.15f) * 2.0f * view.frame_radius;
    if (view.gem) { // the caustic lands below and to the right: put the pair in the middle
        view.pan_right = 0.22f * view.frame_radius;
        view.pan_down = 0.18f * view.frame_radius;
    }
    view.toward_camera[0] = 0.0f; view.toward_camera[1] = -0.1f; view.toward_camera[2] = 1.0f;

    std::vector<std::uint8_t> rgb;
    (void)dve::cryo::grow_snowflake_in_stages(dials, frames, [&](const dve::cryo::SnowflakeField& now, int frame) {
        dve::cryo::picture_snowflake(dve::cryo::shaped_snowflake(now, thickness, ridges, dials.seed, rime, second, turn), view, rgb);
        char name[32];
        std::snprintf(name, sizeof name, "frame%04d.ppm", frame);
        std::ofstream f(out / name, std::ios::binary | std::ios::trunc);
        f << "P6\n" << size << ' ' << size << "\n255\n";
        f.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        if (!f) throw std::runtime_error("could not write a frame");
        std::cout << name << std::endl;
    });
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
