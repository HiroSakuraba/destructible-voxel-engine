#include "rainbow_benchmark.hpp"
#include "dve/player/player_app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>

#if defined(_WIN32)
extern char** _environ;
#else
extern char** environ;
#endif

namespace rainbow {
namespace {
namespace fs = std::filesystem;
using std::string;

struct Preset {
    const char* id;
    const char* description;
    unsigned depth, transport;
    bool hiz, clusters, shadows, gi, synapse;
};

constexpr Preset presets[]{
    {"direct", "Vulkan raster, no visibility tests", 0,0,false,false,false,true,false},
    {"raster", "Vulkan raster, frustum culling", 0,0,false,false,false,true,false},
    {"auto", "Vulkan raster, measured culling", 0,0,false,true,false,true,false},
    {"hiz", "Vulkan raster, hierarchical Z", 0,0,true,false,false,true,false},
    {"meshlets", "Vulkan raster, hierarchical Z and meshlets", 0,0,true,true,false,true,false},
    {"shadows", "Vulkan raster, raycast shadows", 0,0,true,true,true,false,false},
    {"software", "Vulkan software BVH, three bounces", 3,2052,false,true,true,false,false},
    {"single", "Vulkan ray queries, one bounce", 1,2060,false,true,true,false,false},
    {"paths", "Vulkan ray queries, three bounces", 3,2060,false,true,true,false,false},
    {"gi", "Vulkan temporal and spatial GI", 3,60,false,true,false,true,false},
    {"exact", "Vulkan GI with shared visibility", 3,2108,false,true,false,true,false},
    {"efficient", "Vulkan GI with selective continuation", 3,4156,false,true,false,true,false},
    {"tuned", "Vulkan GI, measured continuation cost", 3,67644,false,true,false,true,false},
    {"filtered", "Vulkan GI, motion and variance filtering", 3,18492,false,true,false,true,false},
    {"adaptive", "Vulkan GI, filtered adaptive paths", 3,51228,false,true,false,true,false},
    {"steady", "Vulkan adaptive paths and selective GI continuation", 3,53276,false,true,false,true,false},
    {"rs-shadows", "RaySynapse raster, raycast shadows", 0,0,false,false,true,false,true},
    {"rs-temporal", "RaySynapse DXR with temporal denoising", 1,0,false,false,true,false,true},
    {"rs-dxr", "RaySynapse DXR reflections and shadows", 1,0,false,false,true,false,true}
};

bool compiled(const Preset& mode) {
    if (mode.synapse) {
#ifdef DVE_PLAYER_HAVE_RAYSYNAPSE
        return true;
#else
        return false;
#endif
    }
#ifdef DVE_PLAYER_HAVE_VULKAN
    return true;
#else
    return false;
#endif
}

void configure(const Preset& p) {
    auto set = [](const char* key, const string& value) {
#if defined(_WIN32)
        const int rc = _putenv_s(key, value.c_str());
#else
        const int rc = value.empty() ? unsetenv(key) : setenv(key, value.c_str(), 1);
#endif
        if (rc) throw std::runtime_error(string("Cannot set ") + key);
    };
    // Clear every DVE_* variable the user may have set (render scale, path
    // and GI dials, adapter choice, ...), not just the ones named here, so
    // a trial measures its preset and nothing inherited from the shell.
    {
        std::vector<string> inherited;
#if defined(_WIN32)
        char** env = _environ;
#else
        char** env = environ;
#endif
        for (char** entry = env; entry && *entry; ++entry)
            if (std::strncmp(*entry, "DVE_", 4) == 0)
                inherited.emplace_back(*entry, std::strcspn(*entry, "="));
        for (const auto& key : inherited) set(key.c_str(), "");
    }
    set("DVE_GPU_TIMESTAMPS","1");
    set("DVE_PATH_HYBRID","1");
    set("DVE_RAY_QUERIES","1");
    set("DVE_MESHLET_CONES","0");
    const bool automatic = string(p.id)=="auto";
    set("DVE_GPU_CULL",automatic ? "auto" : p.hiz ? "1" : "0");
    if (automatic || string(p.id)=="tuned") set("DVE_RENDER_AUDIT","1");
#if defined(_WIN32) && defined(_MSC_VER)
    set("DVE_MESHLETS",p.clusters ? "dx" : "0");
#else
    set("DVE_MESHLETS",p.clusters ? "1" : "0");
#endif
    set("DVE_MESHLET_SIZE",p.depth ? "128x128" : "64x124");
    set("DVE_TRANSPORT",p.transport ? std::to_string(p.transport) : "");
}

// The same JSON also goes into an inline script element in the offline report.
string quote(const string& s) {
    string out = "\"";
    for (unsigned char c : s) {
        if (c < 32 || c == '<' || c == '"' || c == '\\') {
            constexpr char hex[] = "0123456789abcdef";
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else out += static_cast<char>(c);
    }
    return out + "\"";
}

double median(std::vector<double> v) {
    std::sort(v.begin(),v.end());
    return (v[(v.size()-1)/2]+v[v.size()/2])/2;
}

struct Result {
    string name, adapter, status, file, clusters;
    unsigned round{};
    std::vector<double> samples;
    double gpu{};
};

void report(const fs::path& folder, const fs::path& content, const string& build, const string& size,
            bool quick, bool headless, const std::vector<Result>& results) {
    std::ostringstream json;
    json.precision(12);
    json << "{\"version\":2,\"engine\":" << quote(build)
         << ",\"logicalCpus\":" << std::thread::hardware_concurrency()
         << ",\"resolution\":" << quote(size)
         << ",\"course\":\"" << (quick ? "quick" : "full") << "\",\"presentation\":\""
         << (headless ? "headless" : "window") << "\",\"warmup\":" << (quick ? 12 : 30)
         << ",\"results\":[";
    for (const auto& r : results) {
        if (&r != results.data()) json << ',';
        json << "{\"name\":" << quote(r.name) << ",\"round\":" << r.round
             << ",\"adapter\":" << quote(r.adapter) << ",\"status\":" << quote(r.status);
        if (!r.samples.empty()) {
            const auto& p = *std::find_if(std::begin(presets), std::end(presets),
                                          [&](const Preset& mode) { return r.name == mode.id; });
            json << ",\"backend\":" << quote(p.synapse ? "raysynapse" : "vulkan")
                 << ",\"gi\":" << (p.gi ? "true" : "false") << ",\"transport\":" << p.transport
                 << ",\"bounces\":" << p.depth << ",\"hiz\":" << (r.name=="auto" ? "null" : p.hiz ? "true" : "false")
                 << ",\"automaticCulling\":" << (r.name=="auto" ? "true" : "false");
            auto sorted = r.samples;
            std::sort(sorted.begin(),sorted.end());
            const double n = static_cast<double>(sorted.size());
            const double fps = n * 1000.0 / std::accumulate(sorted.begin(),sorted.end(),0.0);
            json << ",\"prefix\":" << quote(r.file) << ",\"meshlets\":" << quote(r.clusters)
                 << ",\"fps\":" << fps << ",\"score\":" << std::llround(fps*1000.0/60)
                 << ",\"medianMs\":" << median(sorted)
                 << ",\"p95Ms\":" << sorted[static_cast<size_t>(std::ceil(n*.95))-1]
                 << ",\"p99Ms\":" << sorted[static_cast<size_t>(std::ceil(n*.99))-1]
                 << ",\"gpuMedianMs\":" << (r.gpu > 0 ? std::to_string(r.gpu) : "null")
                 << ",\"frameMs\":[";
            for (size_t i=0; i<r.samples.size(); ++i) json << (i ? "," : "") << r.samples[i];
            json << ']';
        }
        json << '}';
    }
    json << "]}";
    std::ifstream page(content / "report.html");
    std::ostringstream html;
    html << page.rdbuf();
    if (!html || !page) throw std::runtime_error("Missing Rainbow Run report template");
    const auto write = [&](const char* name, const string& text) {
        std::ofstream out(folder / name);
        out << text;
        out.close();
        if (!out) throw std::runtime_error(string("Cannot write ") + name);
    };
    write("results.json",json.str());
    write("index.html",html.str() + "\n<script>render(" + json.str() + ")</script></body></html>\n");
}

fs::path new_folder(const fs::path& root) {
    fs::create_directories(root);
    const auto stamp = std::chrono::system_clock::now().time_since_epoch();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(stamp).count();
    for (int i=0; i<100; ++i) {
        const auto candidate = root / ("rainbow-" + std::to_string(ms) + "-" + std::to_string(i));
        if (fs::create_directory(candidate)) return candidate;
    }
    throw std::runtime_error("Cannot reserve a fresh benchmark directory");
}
} // namespace

int benchmark(int argc, char** argv, const fs::path& directory, const string& build, Play play) {
    if (argc < 3 || string(argv[2])!="rainbow") {
        std::cerr << "Use --benchmark rainbow --list\n";
        return 2;
    }
    bool quick=false, headless=false;
    string selection="raster", size="1280x720";
    fs::path root="benchmarks";
    unsigned repeats=1;
    for (int i=3; i<argc; ++i) {
        const string arg=argv[i];
        if (arg=="--list" || arg=="--help") {
            std::cout << "Rainbow Run v2 | --preset all or comma-separated names | --quick | --headless\n"
                      << "--resolution 360p|720p|1080p|1440p | --repeat 1..9 | --output DIR\n";
            for (const auto& p : presets)
                std::cout << p.id << "  " << p.description << (compiled(p) ? "" : " (not built)") << '\n';
            return 0;
        }
        if (arg=="--headless") { headless=true; continue; }
        if (arg=="--quick") { quick=true; continue; }
        if (++i>=argc || !*argv[i] || std::string_view(argv[i]).starts_with("--"))
            throw std::invalid_argument("Missing benchmark value for " + arg);
        const string v=argv[i];
        if (arg=="--output") root=v;
        else if (arg=="--preset") selection=v;
        else if (arg=="--repeat" && v.size()==1 && v[0]>='1' && v[0]<='9') repeats=unsigned(v[0]-'0');
        else if (arg=="--resolution" && v=="360p") size="640x360";
        else if (arg=="--resolution" && v=="720p") size="1280x720";
        else if (arg=="--resolution" && v=="1080p") size="1920x1080";
        else if (arg=="--resolution" && v=="1440p") size="2560x1440";
        else throw std::invalid_argument("Invalid benchmark option " + arg + " " + v);
    }
    const bool all=selection=="all";
    std::vector<Preset> modes;
    if (all) modes.assign(std::begin(presets),std::end(presets));
    else {
        std::istringstream list(selection);
        string name;
        if (selection.back()==',') throw std::invalid_argument("Empty preset");
        while (std::getline(list,name,',')) {
            const auto matches=[&](const Preset& p){ return name==p.id; };
            const auto* p=std::find_if(std::begin(presets),std::end(presets),matches);
            if (p==std::end(presets) || std::any_of(modes.begin(),modes.end(),matches))
                throw std::invalid_argument("Unknown or duplicate Rainbow preset " + name);
            modes.push_back(*p);
        }
    }
    const fs::path content=directory / "rainbow";
    if (!dve::player::PlayerApp::scripting_compiled_in())
        throw std::runtime_error("Rainbow Run requires DVE_ENABLE_LUA=ON");
    if (!fs::exists(content / "game.dvegame") || !fs::exists(content / "report.html"))
        throw std::runtime_error("Install the bundled rainbow folder next to dve_player");

    const auto folder=new_folder(fs::absolute(root));
    const unsigned count=quick ? 60 : 840;
    std::vector<Result> results;
    unsigned passed=0;
    bool incomplete=false;
    std::cout << "Rainbow Run results " << folder.string() << std::endl;
    for (unsigned round=1; round<=repeats; ++round) {
        for (const auto& p : modes) {
            auto& r=results.emplace_back();
            r.name=p.id;
            r.round=round;
            r.file=r.name + "-" + std::to_string(round);
            Trial t;
            t.warmup=quick ? 12 : 30;
            t.title="Rainbow Run - Prism Circuit | " + r.name + " | " + size + " | " + std::to_string(round) + "/" + std::to_string(repeats);
            std::cout << t.title << std::endl;
            if (!compiled(p)) r.status="Backend not built";
            else {
                configure(p);
                const auto base=(folder / r.file).string();
                std::vector<string> args{
                    (directory / fs::path(argv[0]).filename()).string(), "--project",content.string(),
                    "--save-dir",base+"-saves","--renderer",p.synapse ? "raysynapse" : "vulkan",
                    "--quality",p.depth || p.shadows ? "reference" : "fast",
                    "--render-size",size,"--size",size,"--no-audio","--no-vsync",
                    "--aa","off","--ao","off","--gi",p.gi ? "ambient" : "off",
                    "--path-bounces",std::to_string(p.depth),"--path-samples","2",
                    "--frames",std::to_string(count),"--fixed-dt","0.033333",
                    "--frame-times",base+".csv","--screenshot",base+".png"};
                if (r.name=="rs-temporal") args.insert(args.end(),{"--denoise","temporal"});
                if (r.name=="direct") args.emplace_back("--draw-hidden");
                if (p.shadows) args.emplace_back("--ray-shadows");
                if (headless) args.emplace_back("--headless");
                std::vector<char*> av;
                for (auto& arg : args) av.push_back(arg.data());
                av.push_back(nullptr);
                int code=1;
                try {
                    code=play(static_cast<int>(args.size()),av.data(),&t);
                } catch (const std::exception& e) {
                    std::cerr << p.id << " failed. " << e.what() << '\n';
                }
                r.adapter=t.info.adapter;
                if (t.cancelled) r.status="Cancelled";
                else if (code) r.status="Render failed (see console)";
                else if (t.frames.size()!=count-t.warmup || (quick ? t.phase!=1 : t.phase!=4))
                    r.status="Incomplete replay";
                else if ((p.hiz && !t.info.hiz) || (p.depth && !t.info.paths) ||
                         (p.clusters && !p.synapse && !t.info.clusters) ||
                         // Direct-only Vulkan paths cast visibility rays in
                         // the integrator instead of running the ray-shadow
                         // pass (see dve_player), so no pass is expected there.
                         (p.shadows && (p.synapse || !p.depth || p.gi) && !t.info.rayShadows) ||
                         // The transport mask actually dispatched: GI presets
                         // run it as selected; direct-only presets get the
                         // reserved direct bit and the direct subset of bits
                         // (effects_pass). A silent fallback to the original
                         // renderer dispatches 0 and must not score as OK.
                         (!p.synapse && p.depth &&
                          t.info.transport != (p.gi ? p.transport
                                                    : ((p.transport & 2063U) | 8192U))) ||
                         (!p.synapse && p.depth && t.info.bounces != p.depth) ||
                         // Measured presets score only when the selector
                         // actually probed and decided; a fallback that
                         // never engaged is unavailable, not a result.
                         (string(p.id)=="auto" && !t.info.autoCulling) ||
                         (string(p.id)=="tuned" && !t.info.autoGi))
                    r.status="Requested technique unavailable";
                else {
                    r.status="OK";
                    r.clusters=!p.clusters ? "Off" : t.info.directXMesh ? "DirectXMesh" : "Engine";
                    r.samples=std::move(t.frames);
                    if (!t.gpu.empty()) r.gpu=median(t.gpu);
                    ++passed;
                    const double fps=1000.0 * static_cast<double>(r.samples.size()) /
                        std::accumulate(r.samples.begin(),r.samples.end(),0.0);
                    std::cout << r.adapter << " | " << fps << " FPS | " << std::llround(fps*1000/60) << " points\n";
                }
            }
            if (r.status=="Incomplete replay") incomplete=true;
            std::cout << r.name << " " << r.status << std::endl;
            report(folder,content,build,size,quick,headless,results);
            if (t.cancelled) return 1;
        }
        std::rotate(modes.begin(),modes.begin()+1,modes.end());
    }
    std::cout << "Rainbow Run report " << (folder / "index.html").string() << '\n';
    // An all-backend sweep may include optional, unsupported techniques.
    return passed && !incomplete && (all || passed==results.size()) ? 0 : 1;
}
} // namespace rainbow
