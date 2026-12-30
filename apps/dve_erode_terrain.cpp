// Headless terrain erosion CLI built on DVE's cliffgen-adapted module.
// Reads or generates a square float32-le heightfield (.r32, compatible with ProcWorld-DVE-Suite)
// and applies stream-power erosion, hydraulic droplets, thermal slumping, and bedded strata.
#include "dve/terrain_erosion.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool read_r32(const std::filesystem::path& path, dve::TerrainHeightfield& field) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const auto bytes = in.tellg();
    if (bytes <= 0 || (static_cast<std::size_t>(bytes) % sizeof(float)) != 0U) return false;
    const std::size_t count = static_cast<std::size_t>(bytes) / sizeof(float);
    const auto side = static_cast<std::uint32_t>(std::lround(std::sqrt(static_cast<double>(count))));
    if (static_cast<std::size_t>(side) * side != count || side < 5U || side > 4096U) return false;
    in.seekg(0);
    field.size = side;
    field.heights.resize(count);
    if (!in.read(reinterpret_cast<char*>(field.heights.data()), bytes)) return false;
    for (float h : field.heights) if (!std::isfinite(h)) return false;
    return true;
}

bool write_r32(const std::filesystem::path& path, const dve::TerrainHeightfield& field) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(field.heights.data()),
              static_cast<std::streamsize>(field.heights.size() * sizeof(float)));
    return static_cast<bool>(out);
}

bool parse_u32(const char* text, std::uint32_t maxValue, std::uint32_t& out) {
    if (!text || *text == '\0' || *text == '-') return false;
    char* end = nullptr;
    const unsigned long v = std::strtoul(text, &end, 10);
    if (!end || *end != '\0' || v > maxValue) return false;
    out = static_cast<std::uint32_t>(v);
    return true;
}
bool parse_float(const char* text, float& out) {
    if (!text || *text == '\0') return false;
    char* end = nullptr;
    const float v = std::strtof(text, &end);
    if (!end || *end != '\0' || !std::isfinite(v)) return false;
    out = v;
    return true;
}

void print_usage() {
    std::cerr << "usage: dve_erode_terrain --out <file.r32> [--in <file.r32> | --demo <size>] "
                 "[--cell m] [--spl N] [--droplets N] [--thermal N] [--strata m]\n";
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path inPath, outPath;
    std::uint32_t demoSize = 0U, splIters = 6U, droplets = 8000U, thermalIters = 8U;
    float cellMeters = 1.0F, strataThickness = 0.0F;

    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "--in") { if (auto* v = next()) inPath = v; else { print_usage(); return 2; } }
        else if (a == "--out") { if (auto* v = next()) outPath = v; else { print_usage(); return 2; } }
        else if (a == "--demo") { const char* v = next(); if (!v || !parse_u32(v, 4096U, demoSize)) { print_usage(); return 2; } }
        else if (a == "--cell") { const char* v = next(); if (!v || !parse_float(v, cellMeters) || !(cellMeters > 0.0F)) { print_usage(); return 2; } }
        else if (a == "--spl") { const char* v = next(); if (!v || !parse_u32(v, 4096U, splIters)) { print_usage(); return 2; } }
        else if (a == "--droplets") { const char* v = next(); if (!v || !parse_u32(v, 10000000U, droplets)) { print_usage(); return 2; } }
        else if (a == "--thermal") { const char* v = next(); if (!v || !parse_u32(v, 10000U, thermalIters)) { print_usage(); return 2; } }
        else if (a == "--strata") { const char* v = next(); if (!v || !parse_float(v, strataThickness) || strataThickness < 0.0F) { print_usage(); return 2; } }
        else { print_usage(); return 2; }
    }

    if (outPath.empty() || (inPath.empty() && demoSize == 0U)) {
        print_usage();
        return 2;
    }

    dve::TerrainHeightfield field;
    field.cellMeters = cellMeters;
    if (!inPath.empty()) {
        if (!read_r32(inPath, field)) {
            std::cerr << "dve_erode_terrain: failed to read square float32 .r32 file: " << inPath.string() << '\n';
            return 1;
        }
    } else {
        if (demoSize < 5U || demoSize > 2048U) {
            std::cerr << "dve_erode_terrain: --demo size must be in 5..2048\n";
            return 2;
        }
        field.size = demoSize;
        field.heights.resize(static_cast<std::size_t>(demoSize) * demoSize);
        const float c = 0.5F * static_cast<float>(demoSize - 1U);
        for (std::uint32_t z = 0; z < demoSize; ++z) {
            for (std::uint32_t x = 0; x < demoSize; ++x) {
                const float dx = (static_cast<float>(x) - c) / c;
                const float dz = (static_cast<float>(z) - c) / c;
                const float r2 = dx * dx + dz * dz;
                field.at(x, z) = std::max(0.0F, 32.0F * (1.0F - r2) + 4.0F * std::sin(dx * 5.0F) * std::cos(dz * 4.0F));
            }
        }
    }

    if (splIters > 0U) {
        dve::StreamPowerParams sp;
        sp.iterations = splIters;
        dve::erode_stream_power(field, sp);
    }
    if (droplets > 0U) {
        dve::DropletErosionParams dp;
        dp.droplets = droplets;
        dve::erode_droplets(field, dp);
    }
    if (thermalIters > 0U) {
        dve::slump_thermal(field, 0.7F, thermalIters);
    }
    if (strataThickness > 0.0F) {
        dve::apply_bedded_strata(field, {strataThickness, 0.5F, 0.35F});
    }

    if (!write_r32(outPath, field)) {
        std::cerr << "dve_erode_terrain: failed to write: " << outPath.string() << '\n';
        return 1;
    }
    std::cout << "dve_erode_terrain: wrote " << field.size << 'x' << field.size
              << " heightfield to " << outPath.string() << '\n';
    return 0;
}
