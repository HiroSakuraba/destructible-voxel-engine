// Glass that throws a picture: dve/caustic_lens.hpp
#include <algorithm>
#include <cstddef>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "dve/caustic_lens.hpp"
#include "dve/rgba8_png.hpp"

namespace {
int failures = 0;
void check(bool good, const std::string& what) { if (!good) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }

// Bright shapes that no turn or mirror maps onto themselves: a bar at the left, a spot above right
dve::CausticPicture shapes(std::uint32_t n = 128U) {
    dve::CausticPicture p{n, n, std::vector<float>(std::size_t{n} * n, 0.0F)};
    for (std::uint32_t y = 0; y < n; ++y) for (std::uint32_t x = 0; x < n; ++x) {
        const float u = (static_cast<float>(x) + 0.5F) / static_cast<float>(n) * 2.0F - 1.0F, v = 1.0F - (static_cast<float>(y) + 0.5F) / static_cast<float>(n) * 2.0F;
        if ((std::abs(u + 0.45F) < 0.09F && std::abs(v) < 0.5F) || std::hypot(u - 0.35F, v - 0.45F) < 0.18F) p.light[std::size_t{y} * n + x] = 1.0F;
    }
    return p;
}
double alike(const dve::CausticPicture& a, const dve::CausticPicture& b) { // correlation
    double ma = 0, mb = 0, ab = 0, aa = 0, bb = 0; const auto n = static_cast<double>(a.light.size());
    for (std::size_t i = 0; i < a.light.size(); ++i) { ma += a.light[i] / n; mb += b.light[i] / n; }
    for (std::size_t i = 0; i < a.light.size(); ++i) { const double x = a.light[i] - ma, y = b.light[i] - mb; ab += x * y; aa += x * x; bb += y * y; }
    return ab / std::sqrt(std::max(aa * bb, 1.0e-30));
}
} // namespace

int main() {
    using namespace dve; std::string error; const CausticPicture picture = shapes();
    const auto folder = std::filesystem::temp_directory_path() / "dve_caustic_lens_tests"; std::filesystem::create_directories(folder);

    // The rays through the glass make the picture, the right way round, for light from the side too
    for (const bool stands : {false, true}) for (const bool round : {false, true}) {
        CausticLensSettings s; s.widthMeters = s.pictureMeters = 0.12F; s.round = s.roundPicture = round; s.cells = 128U; if (stands) stand_caustic_lens(CausticStand{}, s);
        const std::string name = std::string(round ? "a disc" : "a pane") + (stands ? " on a stand" : ""); CausticLens lens;
        if (!make_caustic_lens(picture, s, lens, &error)) { check(false, name + ": " + error); continue; }
        const auto seen = throw_caustic_picture(lens, 64U, 0.14F), wanted = wanted_caustic_picture(picture, s, 64U, 0.14F); CausticPicture mirrored = wanted;
        for (std::uint32_t y = 0; y < 64U; ++y) std::reverse(mirrored.light.begin() + y * 64, mirrored.light.begin() + (y + 1U) * 64);
        check(alike(seen, wanted) > 0.8, name + " throws another picture: " + std::to_string(alike(seen, wanted))); check(alike(seen, mirrored) < 0.5, name + " throws a mirrored picture");
        check(lens.relief > 1.0e-5F && lens.relief < 0.03F && lens.steepestDegrees < 35.0F, name + " is no plate: " + std::to_string(lens.relief) + " m high, " + std::to_string(lens.steepestDegrees) + " degrees"); check(lens.error < 0.35F, name + " wastes light: " + std::to_string(lens.error));

        // One closed body: each edge belongs to two triangles that run through it in opposite ways
        const CausticMesh mesh = caustic_lens_mesh(lens); std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges; std::map<std::array<float, 3>, std::uint32_t> points; std::vector<std::uint32_t> at(mesh.positions.size());
        for (std::size_t i = 0; i < mesh.positions.size(); ++i) at[i] = points.try_emplace({mesh.positions[i].x, mesh.positions[i].y, mesh.positions[i].z}, static_cast<std::uint32_t>(i)).first->second;
        double volume = 0.0; for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
            for (int k = 0; k < 3; ++k) { const auto a = at[mesh.triangles[i + static_cast<std::size_t>(k)]], b = at[mesh.triangles[i + static_cast<std::size_t>((k + 1) % 3)]]; edges[{std::min(a, b), std::max(a, b)}] += a < b ? 1 : -1; }
            const Float3 a = mesh.positions[mesh.triangles[i]], b = mesh.positions[mesh.triangles[i + 1U]], c = mesh.positions[mesh.triangles[i + 2U]];
            volume += (a.x * (b.y * c.z - b.z * c.y) + a.y * (b.z * c.x - b.x * c.z) + a.z * (b.x * c.y - b.y * c.x)) / 6.0;
        }
        check(!edges.empty() && std::all_of(edges.begin(), edges.end(), [](const auto& e) { return e.second == 0; }), name + " is not closed");
        const double area = round ? 3.14159 * 0.0036 : 0.0144; check(volume > 0.95 * area * s.thicknessMeters && volume < 1.05 * area * (s.thicknessMeters + lens.relief), name + " has the wrong volume");
        check(mesh.normals.size() == mesh.positions.size(), name + " has no normals");

        const auto file = folder / "one.dveglass"; CausticLens back; check(save_caustic_lens(file, lens, &error) && load_caustic_lens(file, back, &error), name + ": " + error);
        float most = 0.0F; if (back.depth.size() == lens.depth.size()) for (std::size_t i = 0; i < lens.depth.size(); ++i) most = std::max(most, std::abs(back.depth[i] - lens.depth[i])); else most = 1.0F;
        check(most < 1.0e-6F && back.inside == lens.inside && back.settings.round == round && back.settings.distanceMeters == s.distanceMeters && back.settings.groundUp.y == s.groundUp.y, name + " comes back changed: " + std::to_string(most));
        const auto stl = folder / "one.stl"; check(write_caustic_stl(stl, lens, &error) && std::filesystem::file_size(stl) == 84U + 50U * (mesh.triangles.size() / 3U), name + ": the .stl is broken");
    }

    // Pictures in files
    std::vector<std::uint8_t> rgba; for (const float v : picture.light) { const auto c = static_cast<std::uint8_t>(v > 0.5F ? 255U : 0U); rgba.insert(rgba.end(), {c, c, c, 255U}); }
    const auto png = folder / "one.png"; CausticPicture read; check(write_rgba8_png(png, picture.width, picture.height, rgba, &error) && read_caustic_picture(png, read, &error), "a .png: " + error); check(read.light.size() == picture.light.size() && alike(read, picture) > 0.999, "the .png reads as another picture");
    { std::ofstream out(folder / "one.pgm", std::ios::binary); out << "P5\n# a remark\n2 2\n255\n"; out.write("\x00\xff\xff\x00", 4); } check(read_caustic_picture(folder / "one.pgm", read, &error) && read.width == 2U && read.light[0] < 0.01F && read.light[1] > 0.99F, "a .pgm");
    { std::ifstream in(png, std::ios::binary); std::vector<char> all((std::istreambuf_iterator<char>(in)), {}); for (std::size_t cut : {std::size_t{0}, std::size_t{7}, std::size_t{30}, all.size() / 2U, all.size() - 20U}) { std::ofstream(folder / "cut.png", std::ios::binary).write(all.data(), static_cast<std::streamsize>(cut)); error.clear(); check(!read_caustic_picture(folder / "cut.png", read, &error) && !error.empty(), "half a .png is taken: " + std::to_string(cut)); } }
    { std::ofstream(folder / "bad.dveglass") << "DVEGLAS1 nonsense"; CausticLens bad; check(!load_caustic_lens(folder / "bad.dveglass", bad, &error), "nonsense is taken for glass"); }

    // A tRNS chunk makes one colour see-through, in colour and in gray pictures alike.
    // Hand-made PNGs: one row, stored (unpacked) data, no library.
    const auto hand_png = [](std::uint8_t kind, const std::vector<std::uint8_t>& trns, const std::vector<std::uint8_t>& row) {
        std::vector<std::uint8_t> out{0x89, 'P', 'N', 'G', 13, 10, 26, 10};
        const auto chunk = [&](const char* name, const std::vector<std::uint8_t>& data) {
            const auto put32 = [&](std::uint32_t v) { for (int k = 3; k >= 0; --k) out.push_back(static_cast<std::uint8_t>(v >> (8 * k))); };
            put32(static_cast<std::uint32_t>(data.size())); const std::size_t from = out.size();
            for (int k = 0; k < 4; ++k) out.push_back(static_cast<std::uint8_t>(name[k]));
            out.insert(out.end(), data.begin(), data.end());
            std::uint32_t crc = 0xFFFFFFFFU; for (std::size_t i = from; i < out.size(); ++i) { crc ^= out[i]; for (int k = 0; k < 8; ++k) crc = (crc >> 1U) ^ (0xEDB88320U & (0U - (crc & 1U))); }
            put32(crc ^ 0xFFFFFFFFU);
        };
        chunk("IHDR", {0, 0, 0, 2, 0, 0, 0, 1, 8, kind, 0, 0, 0});
        if (!trns.empty()) chunk("tRNS", trns);
        std::vector<std::uint8_t> packed{0x78, 0x01, 0x01}; // zlib, one stored block
        const auto len = static_cast<std::uint16_t>(row.size() + 1U);
        packed.push_back(static_cast<std::uint8_t>(len)); packed.push_back(static_cast<std::uint8_t>(len >> 8U));
        packed.push_back(static_cast<std::uint8_t>(~len)); packed.push_back(static_cast<std::uint8_t>(~len >> 8U));
        packed.push_back(0); packed.insert(packed.end(), row.begin(), row.end());
        std::uint32_t a = 1, b = 0; const auto feed = [&](std::uint8_t v) { a = (a + v) % 65521U; b = (b + a) % 65521U; };
        feed(0); for (const std::uint8_t v : row) feed(v);
        for (const std::uint32_t v : {b, a}) { packed.push_back(static_cast<std::uint8_t>(v >> 8U)); packed.push_back(static_cast<std::uint8_t>(v)); }
        chunk("IDAT", packed); chunk("IEND", {});
        std::vector<std::byte> bytes(out.size()); for (std::size_t i = 0; i < out.size(); ++i) bytes[i] = static_cast<std::byte>(out[i]);
        return bytes;
    };
    check(decode_caustic_picture(hand_png(2, {0, 255, 0, 0, 0, 0}, {255, 0, 0, 255, 255, 255}), read, &error) && read.light.size() == 2U && read.light[0] == 0.0F && read.light[1] > 0.99F, "tRNS red is see-through: " + error);
    check(decode_caustic_picture(hand_png(0, {0, 200}, {200, 100}), read, &error) && read.light.size() == 2U && read.light[0] == 0.0F && read.light[1] > 0.1F, "tRNS gray is see-through: " + error);

    // The turn and the picture shaping come back from a .dveglass file; a file without them still loads
    { CausticLens lens; lens.cells = 64U; lens.depth.assign(65U * 65U, lens.settings.thicknessMeters); lens.inside.assign(64U * 64U, 1U);
      lens.settings.turnDegrees = 37.0F; lens.settings.contrast = 2.0F; lens.settings.darkest = 0.05F; lens.settings.rim = 0.3F; lens.settings.negative = true;
      const auto file = folder / "turned.dveglass"; CausticLens back;
      check(save_caustic_lens(file, lens, &error) && load_caustic_lens(file, back, &error), "turned glass: " + error);
      check(back.settings.turnDegrees == 37.0F && back.settings.contrast == 2.0F && back.settings.darkest == 0.05F && back.settings.rim == 0.3F && back.settings.negative, "the turn is lost in the file");
      std::filesystem::resize_file(file, std::filesystem::file_size(file) - 20U);
      check(load_caustic_lens(file, back, &error) && back.settings.turnDegrees == 0.0F && !back.settings.negative, "an older .dveglass still loads"); }

    // Refusals
    CausticLens none; CausticLensSettings s; s.cells = 100U; check(!make_caustic_lens(picture, s, none, &error) && !error.empty(), "100 cells"); s = {}; s.widthMeters = 0.0F; check(!make_caustic_lens(picture, s, none, &error), "no width");
    s = {}; s.cells = 64U; check(!make_caustic_lens(CausticPicture{}, s, none, &error), "no picture"); check(!make_caustic_lens(picture, s, none, &error, [](float) { return false; }), "stopping does not stop");
    std::error_code gone; for (const char* f : {"one.dveglass", "one.stl", "one.png", "one.pgm", "cut.png", "bad.dveglass"}) std::filesystem::remove(folder / f, gone); std::filesystem::remove(folder, gone);
    if (!failures) std::cout << "caustic lens tests passed\n"; return failures ? 1 : 0;
}
