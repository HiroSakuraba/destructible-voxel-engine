// Headless oriented-point-cloud -> 3D float32 signed distance grid baker using DVE's KD-tree
// PointCloudSdf (inspired by Points as Tori, MIT). Supports ASCII .xyz, ASCII .ply (with normals),
// and --demo for quick verification.
#include "dve/point_cloud_sdf.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void print_usage() {
    std::cout << "Usage: dve_pointcloud_to_sdf (--in <file.xyz|file.ply> | --demo <points>) --out <grid.sdf>\n"
                 "  --res <N>       cubic grid resolution (4..256, default 32)\n"
                 "  --k <K>         nearest neighbors per query (1..64, default 12)\n"
                 "  --pad <frac>    bounding-box padding fraction (default 0.15)\n"
                 "  --raw           write raw headerless float32 grid instead of DSDF header\n";
}

bool parse_u32(const char* text, std::uint32_t& out) {
    if (!text || *text == '\0') return false;
    char* end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    if (!end || *end != '\0' || value > 0xFFFFFFFFUL) return false;
    out = static_cast<std::uint32_t>(value);
    return true;
}

bool parse_float(const char* text, float& out) {
    if (!text || *text == '\0') return false;
    char* end = nullptr;
    const float value = std::strtof(text, &end);
    if (!end || *end != '\0' || !std::isfinite(value)) return false;
    out = value;
    return true;
}

dve::Float3 normalize_or_up(dve::Float3 n) {
    const float lenSq = n.x * n.x + n.y * n.y + n.z * n.z;
    if (!(lenSq > 1.0e-12F) || !std::isfinite(lenSq)) return {0.0F, 1.0F, 0.0F};
    const float inv = 1.0F / std::sqrt(lenSq);
    return {n.x * inv, n.y * inv, n.z * inv};
}

std::vector<dve::OrientedPoint> make_demo_sphere(std::uint32_t count) {
    std::vector<dve::OrientedPoint> pts;
    pts.reserve(count);
    const double golden = std::numbers::pi * (3.0 - std::sqrt(5.0));
    for (std::uint32_t i = 0U; i < count; ++i) {
        const double y = 1.0 - (2.0 * (static_cast<double>(i) + 0.5)) / static_cast<double>(count);
        const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
        const double theta = golden * static_cast<double>(i);
        const dve::Float3 p{static_cast<float>(std::cos(theta) * r), static_cast<float>(y),
                            static_cast<float>(std::sin(theta) * r)};
        pts.push_back({p, p, 1.0F});
    }
    return pts;
}

bool load_xyz(const std::string& path, std::vector<dve::OrientedPoint>& out, std::string& error) {
    std::ifstream in(path);
    if (!in) { error = "cannot open input file: " + path; return false; }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        dve::OrientedPoint p{};
        if (!(ss >> p.position.x >> p.position.y >> p.position.z >> p.normal.x >> p.normal.y >> p.normal.z)) {
            continue;
        }
        float curv = 0.0F;
        if (ss >> curv && std::isfinite(curv)) p.meanCurvature = curv;
        if (!std::isfinite(p.position.x) || !std::isfinite(p.position.y) || !std::isfinite(p.position.z)) continue;
        p.normal = normalize_or_up(p.normal);
        out.push_back(p);
        if (out.size() > 2000000U) { error = "too many points (cap 2000000)"; return false; }
    }
    if (out.empty()) { error = "no oriented points found in XYZ file: " + path; return false; }
    return true;
}

bool load_ascii_ply(const std::string& path, std::vector<dve::OrientedPoint>& out, std::string& error) {
    std::ifstream in(path);
    if (!in) { error = "cannot open input file: " + path; return false; }
    std::string line;
    std::size_t vertexCount = 0U;
    bool inVertex = false;
    bool isAscii = false;
    std::size_t propIndex = 0U;
    int ix = -1, iy = -1, iz = -1, inx = -1, iny = -1, inz = -1;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string tok;
        if (!(ss >> tok)) continue;
        if (tok == "format") {
            std::string fmt;
            if (ss >> fmt) isAscii = (fmt == "ascii");
        } else if (tok == "element") {
            std::string name;
            std::size_t count = 0U;
            if (ss >> name >> count) {
                inVertex = (name == "vertex");
                if (inVertex) { vertexCount = count; propIndex = 0U; }
            }
        } else if (tok == "property" && inVertex) {
            std::string type, name;
            if (ss >> type && type == "list") {
                error = "PLY list properties in the vertex element are not supported";
                return false;
            }
            if (ss >> name) {
                if (name == "x") ix = static_cast<int>(propIndex);
                else if (name == "y") iy = static_cast<int>(propIndex);
                else if (name == "z") iz = static_cast<int>(propIndex);
                else if (name == "nx") inx = static_cast<int>(propIndex);
                else if (name == "ny") iny = static_cast<int>(propIndex);
                else if (name == "nz") inz = static_cast<int>(propIndex);
                ++propIndex;
            }
        } else if (tok == "end_header") {
            break;
        }
    }
    if (!isAscii) { error = "only ASCII PLY files are supported by dve_pointcloud_to_sdf"; return false; }
    if (ix < 0 || iy < 0 || iz < 0 || inx < 0 || iny < 0 || inz < 0) {
        error = "PLY vertex element must contain x, y, z, nx, ny, nz properties";
        return false;
    }
    const int maxIdx = std::max({ix, iy, iz, inx, iny, inz});
    out.reserve(std::min<std::size_t>(vertexCount, 2000000U));
    std::vector<float> vals;
    for (std::size_t v = 0U; v < vertexCount && std::getline(in, line); ++v) {
        std::istringstream ss(line);
        vals.clear();
        float f = 0.0F;
        while (ss >> f) vals.push_back(f);
        if (static_cast<int>(vals.size()) <= maxIdx) continue;
        dve::OrientedPoint p{};
        p.position = {vals[ix], vals[iy], vals[iz]};
        p.normal = normalize_or_up({vals[inx], vals[iny], vals[inz]});
        if (!std::isfinite(p.position.x) || !std::isfinite(p.position.y) || !std::isfinite(p.position.z)) continue;
        out.push_back(p);
        if (out.size() > 2000000U) { error = "too many points (cap 2000000)"; return false; }
    }
    if (out.empty()) { error = "no valid vertices loaded from PLY file: " + path; return false; }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string inPath;
    std::string outPath;
    std::uint32_t demoCount = 0U;
    std::uint32_t res = 32U;
    std::uint32_t k = 12U;
    float pad = 0.15F;
    bool raw = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") { print_usage(); return 0; }
        else if (arg == "--raw") raw = true;
        else if (arg == "--in" && i + 1 < argc) inPath = argv[++i];
        else if (arg == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (arg == "--demo" && i + 1 < argc) { if (!parse_u32(argv[++i], demoCount)) return 2; }
        else if (arg == "--res" && i + 1 < argc) { if (!parse_u32(argv[++i], res)) return 2; }
        else if (arg == "--k" && i + 1 < argc) { if (!parse_u32(argv[++i], k)) return 2; }
        else if (arg == "--pad" && i + 1 < argc) { if (!parse_float(argv[++i], pad)) return 2; }
        else { std::cerr << "Unknown or incomplete argument: " << arg << '\n'; print_usage(); return 2; }
    }

    if ((inPath.empty() == (demoCount == 0U)) || outPath.empty()) {
        print_usage();
        return 2;
    }
    res = std::clamp(res, 4U, 256U);
    k = std::clamp(k, 1U, 64U);
    pad = std::clamp(pad, 0.0F, 2.0F);

    std::vector<dve::OrientedPoint> points;
    std::string error;
    if (demoCount > 0U) {
        points = make_demo_sphere(std::clamp(demoCount, 8U, 1000000U));
    } else if (inPath.size() >= 4U && (inPath.substr(inPath.size() - 4U) == ".ply" || inPath.substr(inPath.size() - 4U) == ".PLY")) {
        if (!load_ascii_ply(inPath, points, error)) { std::cerr << "dve_pointcloud_to_sdf: " << error << '\n'; return 1; }
    } else {
        if (!load_xyz(inPath, points, error)) { std::cerr << "dve_pointcloud_to_sdf: " << error << '\n'; return 1; }
    }

    dve::Float3 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    dve::Float3 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const auto& pt : points) {
        lo.x = std::min(lo.x, pt.position.x); lo.y = std::min(lo.y, pt.position.y); lo.z = std::min(lo.z, pt.position.z);
        hi.x = std::max(hi.x, pt.position.x); hi.y = std::max(hi.y, pt.position.y); hi.z = std::max(hi.z, pt.position.z);
    }
    const double spanXd = std::max(static_cast<double>(hi.x) - lo.x, 1.0e-3);
    const double spanYd = std::max(static_cast<double>(hi.y) - lo.y, 1.0e-3);
    const double spanZd = std::max(static_cast<double>(hi.z) - lo.z, 1.0e-3);
    if (!std::isfinite(spanXd) || !std::isfinite(spanYd) || !std::isfinite(spanZd) ||
        spanXd > 1e30 || spanYd > 1e30 || spanZd > 1e30) {
        std::cerr << "dve_pointcloud_to_sdf: point bounds span is not finite/sane\n";
        return 1;
    }
    const float spanX = static_cast<float>(spanXd);
    const float spanY = static_cast<float>(spanYd);
    const float spanZ = static_cast<float>(spanZd);
    lo.x -= spanX * pad; lo.y -= spanY * pad; lo.z -= spanZ * pad;
    hi.x += spanX * pad; hi.y += spanY * pad; hi.z += spanZ * pad;

    const auto t0 = std::chrono::steady_clock::now();
    dve::PointCloudSdf sdf(std::move(points));
    const auto t1 = std::chrono::steady_clock::now();

    const std::size_t total = static_cast<std::size_t>(res) * res * res;
    std::vector<float> grid(total);
    float dMin = std::numeric_limits<float>::max();
    float dMax = std::numeric_limits<float>::lowest();
    const float inv = 1.0F / static_cast<float>(res - 1U);
    for (std::uint32_t z = 0U; z < res; ++z) {
        const float pz = lo.z + (hi.z - lo.z) * (static_cast<float>(z) * inv);
        for (std::uint32_t y = 0U; y < res; ++y) {
            const float py = lo.y + (hi.y - lo.y) * (static_cast<float>(y) * inv);
            for (std::uint32_t x = 0U; x < res; ++x) {
                const float px = lo.x + (hi.x - lo.x) * (static_cast<float>(x) * inv);
                const float d = sdf.signed_distance({px, py, pz}, k);
                grid[(static_cast<std::size_t>(z) * res + y) * res + x] = d;
                dMin = std::min(dMin, d);
                dMax = std::max(dMax, d);
            }
        }
    }
    const auto t2 = std::chrono::steady_clock::now();

    std::ofstream out(outPath, std::ios::binary);
    if (!out) { std::cerr << "dve_pointcloud_to_sdf: cannot write output file: " << outPath << '\n'; return 1; }
    if (!raw) {
        const std::uint32_t magic = 0x46445344U; // 'DSDF'
        const std::uint32_t version = 1U;
        const std::uint32_t dims[3]{res, res, res};
        const float bounds[6]{lo.x, lo.y, lo.z, hi.x, hi.y, hi.z};
        out.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
        out.write(reinterpret_cast<const char*>(&version), sizeof(version));
        out.write(reinterpret_cast<const char*>(dims), sizeof(dims));
        out.write(reinterpret_cast<const char*>(bounds), sizeof(bounds));
    }
    out.write(reinterpret_cast<const char*>(grid.data()), static_cast<std::streamsize>(grid.size() * sizeof(float)));
    if (!out) { std::cerr << "dve_pointcloud_to_sdf: write failed: " << outPath << '\n'; return 1; }

    const double buildMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double bakeMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
    std::cout << "dve_pointcloud_to_sdf: " << sdf.size() << " pts -> " << res << 'x' << res << 'x' << res
              << " grid (d=[" << dMin << ", " << dMax << "], build=" << buildMs << " ms, bake=" << bakeMs
              << " ms) -> " << outPath << '\n';
    return 0;
}
