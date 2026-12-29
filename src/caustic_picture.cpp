// Pictures in, solved plates in and out, and the plate as a mesh. No library is needed for any of it.
#include "dve/caustic_lens.hpp"

#include <algorithm>
#include <string_view>
#include <cstddef>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace dve {
namespace {
constexpr float kPi = 3.14159265F;
Float3 operator+(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 operator-(Float3 a, Float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 operator*(Float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
bool set_error(std::string* error, std::string text) { if (error != nullptr) *error = std::move(text); return false; }
float linear(float v) { return v <= 0.04045F ? v / 12.92F : std::pow((v + 0.055F) / 1.055F, 2.4F); }
float gray(float r, float g, float b) { return 0.2126F * linear(r) + 0.7152F * linear(g) + 0.0722F * linear(b); }
Float3 cross(Float3 a, Float3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 unit(Float3 a) { return a * (1.0F / std::max(std::sqrt(dot(a, a)), 1.0e-20F)); }

using Bytes = std::span<const std::byte>;
std::uint32_t at(Bytes b, std::size_t i) { return std::to_integer<std::uint32_t>(b[i]); }
std::uint32_t big32(Bytes b, std::size_t i) { return at(b, i) << 24U | at(b, i + 1U) << 16U | at(b, i + 2U) << 8U | at(b, i + 3U); }

// ---- inflate (RFC 1951) ----------------------------------------------------------------------------------------------
struct Bits {
    std::span<const std::uint8_t> in; std::size_t next{}; std::uint32_t hold{}; int have{}; bool bad{};
    std::uint32_t take(int n) { while (have < n) { if (next >= in.size()) { bad = true; return 0U; } hold |= static_cast<std::uint32_t>(in[next++]) << have; have += 8; } const std::uint32_t v = hold & ((1U << n) - 1U); hold >>= n; have -= n; return v; }
};
struct Codes {
    std::array<std::uint16_t, 16> count{}; std::array<std::uint16_t, 288> symbol{};
    bool make(std::span<const std::uint8_t> lengths) {
        count.fill(0U); for (const std::uint8_t l : lengths) ++count[l]; count[0] = 0U;
        int left = 1; for (std::size_t l = 1; l < 16U; ++l) { left = left * 2 - count[l]; if (left < 0) return false; }
        std::array<std::uint16_t, 16> start{}; for (std::size_t l = 1; l < 15U; ++l) start[l + 1U] = static_cast<std::uint16_t>(start[l] + count[l]);
        for (std::size_t s = 0; s < lengths.size(); ++s) if (lengths[s] != 0U) symbol[start[lengths[s]]++] = static_cast<std::uint16_t>(s);
        return true;
    }
    int read(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (std::size_t l = 1; l < 16U; ++l) { code |= static_cast<int>(b.take(1)); if (b.bad) return -1; const int n = count[l]; if (code - n < first) return symbol[static_cast<std::size_t>(index + code - first)]; index += n; first = (first + n) * 2; code *= 2; }
        return -1;
    }
};
bool inflate(std::span<const std::uint8_t> in, std::size_t size, std::vector<std::uint8_t>& out) {
    constexpr std::array<std::uint16_t, 29> kLength{3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    constexpr std::array<std::uint8_t, 29> kLengthMore{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    constexpr std::array<std::uint16_t, 30> kBack{1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    constexpr std::array<std::uint8_t, 30> kBackMore{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    if (in.size() < 6U || (in[0] & 15U) != 8U || (in[1] & 32U) != 0U) return false;
    Bits b{in, 2U}; out.clear(); out.reserve(size); bool last = false;
    while (!last) {
        last = b.take(1) != 0U; const std::uint32_t kind = b.take(2); if (b.bad || kind == 3U) return false;
        if (kind == 0U) {
            b.hold = 0U; b.have = 0; if (b.next + 4U > in.size()) return false; const std::size_t n = in[b.next] | static_cast<std::size_t>(in[b.next + 1U]) << 8U; b.next += 4U;
            if (n > in.size() - b.next || n > size - out.size()) return false; out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(b.next), in.begin() + static_cast<std::ptrdiff_t>(b.next + n)); b.next += n; continue;
        }
        Codes literal, back; std::array<std::uint8_t, 320> lengths{};
        if (kind == 1U) { for (std::size_t i = 0; i < 288U; ++i) lengths[i] = i < 144U ? 8U : i < 256U ? 9U : i < 280U ? 7U : 8U; (void)literal.make(std::span(lengths).first(288U)); std::fill_n(lengths.begin(), 30U, std::uint8_t{5U}); (void)back.make(std::span(lengths).first(30U)); }
        else {
            const std::size_t nl = b.take(5) + 257U, nb = b.take(5) + 1U, nc = b.take(4) + 4U; if (nl > 286U || nb > 30U) return false;
            constexpr std::array<std::uint8_t, 19> kOrder{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15}; std::array<std::uint8_t, 19> first{}; for (std::size_t i = 0; i < nc; ++i) first[kOrder[i]] = static_cast<std::uint8_t>(b.take(3));
            Codes code; if (!code.make(first)) return false;
            for (std::size_t i = 0; i < nl + nb;) { const int s = code.read(b); if (s < 0) return false; if (s < 16) { lengths[i++] = static_cast<std::uint8_t>(s); continue; }
                std::uint8_t what = 0U; if (s == 16) { if (i == 0U) return false; what = lengths[i - 1U]; } std::size_t n = s == 16 ? 3U + b.take(2) : s == 17 ? 3U + b.take(3) : 11U + b.take(7); if (i + n > nl + nb) return false; while (n-- > 0U) lengths[i++] = what; }
            if (!literal.make(std::span(lengths).first(nl)) || !back.make(std::span(lengths).subspan(nl, nb))) return false;
        }
        for (;;) {
            const int s = literal.read(b); if (s < 0) return false; if (s == 256) break;
            if (s < 256) { if (out.size() >= size) return false; out.push_back(static_cast<std::uint8_t>(s)); continue; }
            const auto l = static_cast<std::size_t>(s - 257); if (l >= kLength.size()) return false; const std::size_t n = kLength[l] + b.take(kLengthMore[l]); const int d = back.read(b); if (d < 0 || d >= 30) return false;
            const std::size_t far_ = kBack[static_cast<std::size_t>(d)] + b.take(kBackMore[static_cast<std::size_t>(d)]); if (b.bad || far_ > out.size() || n > size - out.size()) return false; for (std::size_t i = 0; i < n; ++i) out.push_back(out[out.size() - far_]);
        }
    }
    return out.size() == size;
}

bool png(Bytes b, CausticPicture& out, std::string* error) {
    std::uint32_t w = 0, h = 0, depth = 0, kind = 0, woven = 0; std::vector<std::uint8_t> packed; std::vector<std::array<float, 2>> palette; // light and cover of each colour
    std::array<std::uint32_t, 3> clear{0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU}; // the one see-through colour of a tRNS chunk (gray, or red green blue), as raw samples
    for (std::size_t i = 8U; i + 12U <= b.size();) {
        const std::size_t n = big32(b, i); if (n > b.size() - i - 12U) return set_error(error, "the PNG file is cut short"); const std::string_view name{reinterpret_cast<const char*>(b.data() + i + 4U), 4U}; const std::size_t d = i + 8U; i = d + n + 4U;
        if (name == "IHDR" && n >= 13U) { w = big32(b, d); h = big32(b, d + 4U); depth = at(b, d + 8U); kind = at(b, d + 9U); woven = at(b, d + 12U); }
        else if (name == "PLTE") { palette.clear(); for (std::size_t k = 0; k + 2U < n; k += 3U) palette.push_back({gray(static_cast<float>(at(b, d + k)) / 255.0F, static_cast<float>(at(b, d + k + 1U)) / 255.0F, static_cast<float>(at(b, d + k + 2U)) / 255.0F), 1.0F}); }
        else if (name == "tRNS" && kind == 3U) { for (std::size_t k = 0; k < std::min(n, palette.size()); ++k) palette[k][1] = static_cast<float>(at(b, d + k)) / 255.0F; }
        else if (name == "tRNS" && kind == 0U && n >= 2U) clear[0] = at(b, d) << 8U | at(b, d + 1U);
        else if (name == "tRNS" && kind == 2U && n >= 6U) for (std::size_t k = 0; k < 3U; ++k) clear[k] = at(b, d + 2U * k) << 8U | at(b, d + 2U * k + 1U);
        else if (name == "IDAT") { const auto* p = reinterpret_cast<const std::uint8_t*>(b.data() + d); packed.insert(packed.end(), p, p + n); }
        else if (name == "IEND") break;
    }
    const std::uint32_t parts = kind == 0U || kind == 3U ? 1U : kind == 2U ? 3U : kind == 4U ? 2U : kind == 6U ? 4U : 0U; const bool fits = depth == 8U || (depth == 16U && kind != 3U) || ((depth == 1U || depth == 2U || depth == 4U) && parts == 1U);
    if (w == 0U || h == 0U || w > 16384U || h > 16384U || parts == 0U || !fits || woven > 1U || (kind == 3U && palette.empty())) return set_error(error, "the PNG file has a form that is not known, or is larger than 16384 pixels");
    struct Pass { std::uint32_t x, y, dx, dy; }; constexpr std::array<Pass, 7> kWoven{{{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}}}; constexpr std::array<Pass, 1> kPlain{{{0, 0, 1, 1}}};
    const std::span<const Pass> passes = woven != 0U ? std::span<const Pass>(kWoven) : std::span<const Pass>(kPlain);
    const auto wide = [&](const Pass& p) { return p.x < w ? (w - p.x + p.dx - 1U) / p.dx : 0U; }; const auto tall = [&](const Pass& p) { return p.y < h ? (h - p.y + p.dy - 1U) / p.dy : 0U; };
    const auto row = [&](std::uint32_t n) { return (static_cast<std::size_t>(n) * parts * depth + 7U) / 8U; }; std::size_t size = 0U; for (const Pass& p : passes) if (wide(p) > 0U) size += tall(p) * (row(wide(p)) + 1U);
    std::vector<std::uint8_t> raw; if (!inflate(packed, size, raw)) return set_error(error, "the PNG file is damaged");
    out.width = w; out.height = h; out.light.assign(static_cast<std::size_t>(w) * h, 0.0F); std::array<float, 256> light{}; for (std::size_t i = 0; i < 256U; ++i) light[i] = linear(static_cast<float>(i) / 255.0F);
    const std::size_t step = std::max<std::size_t>(parts * depth / 8U, 1U); std::size_t from = 0U;
    for (const Pass& p : passes) {
        const std::uint32_t pw = wide(p); if (pw == 0U) continue; const std::size_t n = row(pw); std::vector<std::uint8_t> before(n, 0U);
        for (std::uint32_t y = 0; y < tall(p); ++y) {
            const std::uint8_t filter = raw[from]; std::uint8_t* const line = raw.data() + from + 1U; from += n + 1U; if (filter > 4U) return set_error(error, "the PNG file is damaged");
            for (std::size_t i = 0; i < n; ++i) { const int a = i >= step ? line[i - step] : 0, u = before[i], c = i >= step ? before[i - step] : 0; int add = 0;
                if (filter == 1U) add = a; else if (filter == 2U) add = u; else if (filter == 3U) add = (a + u) / 2; else if (filter == 4U) { const int g = a + u - c, da = std::abs(g - a), du = std::abs(g - u), dc = std::abs(g - c); add = da <= du && da <= dc ? a : du <= dc ? u : c; }
                line[i] = static_cast<std::uint8_t>(line[i] + add); }
            std::memcpy(before.data(), line, n);
            for (std::uint32_t x = 0; x < pw; ++x) {
                const auto part = [&](std::uint32_t k) -> std::uint32_t { if (depth >= 8U) return line[(static_cast<std::size_t>(x) * parts + k) * (depth / 8U)]; return line[static_cast<std::size_t>(x) * depth / 8U] >> (8U - depth - x * depth % 8U) & ((1U << depth) - 1U); };
                const auto raw = [&](std::uint32_t k) -> std::uint32_t { if (depth == 16U) { const std::size_t at_ = (static_cast<std::size_t>(x) * parts + k) * 2U; return static_cast<std::uint32_t>(line[at_]) << 8U | line[at_ + 1U]; } return part(k); };
                float v = 0.0F; if (kind == 3U) { const std::uint32_t k = part(0U); if (k < palette.size()) v = palette[k][0] * palette[k][1]; } else if (parts <= 2U) v = light[depth >= 8U ? part(0U) : part(0U) * 255U / ((1U << depth) - 1U)] * (parts == 2U ? static_cast<float>(part(1U)) / 255.0F : 1.0F);
                else v = (0.2126F * light[part(0U)] + 0.7152F * light[part(1U)] + 0.0722F * light[part(2U)]) * (parts == 4U ? static_cast<float>(part(3U)) / 255.0F : 1.0F);
                if ((kind == 0U && raw(0U) == clear[0]) || (kind == 2U && raw(0U) == clear[0] && raw(1U) == clear[1] && raw(2U) == clear[2])) v = 0.0F; // tRNS: this one colour is see-through
                out.light[static_cast<std::size_t>(p.y + y * p.dy) * w + p.x + x * p.dx] = v;
            }
        }
    }
    return true;
}
bool pnm(Bytes b, CausticPicture& out, std::string* error) {
    std::size_t i = 2U; const auto number = [&]() -> std::uint32_t { for (; i < b.size(); ++i) { const char c = static_cast<char>(at(b, i)); if (c == '#') { while (i < b.size() && at(b, i) != '\n') ++i; } else if (c > ' ') break; } std::uint32_t v = 0U; for (; i < b.size() && at(b, i) >= '0' && at(b, i) <= '9' && v < 100000U; ++i) v = v * 10U + at(b, i) - '0'; return v; };
    const std::uint32_t w = number(), h = number(), most = number(), parts = at(b, 1U) == '6' ? 3U : 1U, wide = most > 255U ? 2U : 1U; ++i;
    if (w == 0U || h == 0U || w > 16384U || h > 16384U || most == 0U || most > 65535U || b.size() < i || b.size() - i < static_cast<std::size_t>(w) * h * parts * wide) return set_error(error, "the .ppm or .pgm file is damaged, or larger than 16384 pixels");
    out.width = w; out.height = h; out.light.resize(static_cast<std::size_t>(w) * h);
    for (std::size_t k = 0; k < out.light.size(); ++k) { std::array<float, 3> c{}; for (std::uint32_t p = 0; p < parts; ++p, i += wide) c[p] = std::min(static_cast<float>(wide == 2U ? at(b, i) << 8U | at(b, i + 1U) : at(b, i)) / static_cast<float>(most), 1.0F); out.light[k] = parts == 3U ? gray(c[0], c[1], c[2]) : linear(c[0]); }
    return true;
}
bool read_all(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate); if (!file) return set_error(error, "cannot read " + path.string()); const auto size = static_cast<std::streamoff>(file.tellg());
    if (size < 0 || size > (1LL << 30)) return set_error(error, path.string() + " is too large"); out.resize(static_cast<std::size_t>(size)); file.seekg(0); file.read(reinterpret_cast<char*>(out.data()), size); if (!file) return set_error(error, "cannot read " + path.string()); return true;
}
constexpr std::array<char, 8> kMark{'D', 'V', 'E', 'G', 'L', 'A', 'S', '1'};
static_assert(std::endian::native == std::endian::little);
} // namespace

CausticPlace place_caustic_lens(const CausticStand& s) noexcept {
    const float a = s.sunAzimuthDegrees * kPi / 180.0F, h = s.sunHeightDegrees * kPi / 180.0F, t = s.tiltDegrees * kPi / 180.0F; CausticPlace p;
    p.toLight = {std::sin(a) * std::cos(h), std::sin(h), -std::cos(a) * std::cos(h)}; const Float3 sun{std::sin(a), 0.0F, -std::cos(a)}, y{0.0F, 1.0F, 0.0F}; // the level way towards it
    p.right = cross(sun, y); p.axis = y * std::cos(t) + sun * std::sin(t); p.up = cross(p.axis, p.right); p.middle = p.toLight * s.distanceMeters; return p;
}
void stand_caustic_lens(const CausticStand& s, CausticLensSettings& to) noexcept {
    const CausticPlace p = place_caustic_lens(s); to.lightFrom = {dot(p.toLight, p.right), dot(p.toLight, p.up), dot(p.toLight, p.axis)}; to.groundUp = {p.right.y, p.up.y, p.axis.y}; to.distanceMeters = s.distanceMeters; to.lampMeters = 0.0F;
}

bool decode_caustic_picture(Bytes b, CausticPicture& out, std::string* error) {
    out = {}; constexpr std::array<std::uint8_t, 8> kPng{0x89, 'P', 'N', 'G', 13, 10, 26, 10}; if (b.size() > 32U && std::memcmp(b.data(), kPng.data(), 8U) == 0) return png(b, out, error);
    if (b.size() > 8U && at(b, 0U) == 'P' && (at(b, 1U) == '5' || at(b, 1U) == '6')) return pnm(b, out, error);
    if (b.size() > 2U && at(b, 0U) == 0xFFU && at(b, 1U) == 0xD8U) return set_error(error, "is a JPEG picture; make a .dveglass file or a PNG of it with dve_cook_caustic");
    return set_error(error, "is no PNG, .ppm or .pgm picture");
}
bool read_caustic_picture(const std::filesystem::path& path, CausticPicture& out, std::string* error) {
    std::vector<std::byte> bytes; if (!read_all(path, bytes, error)) return false; std::string why; if (decode_caustic_picture(bytes, out, &why)) return true; return set_error(error, path.string() + ": " + why);
}
CausticPicture caustic_picture_from_rgba8(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgba) {
    CausticPicture p; if (rgba.size() != static_cast<std::size_t>(width) * height * 4U) return p; p.width = width; p.height = height; p.light.resize(static_cast<std::size_t>(width) * height);
    for (std::size_t i = 0; i < p.light.size(); ++i) p.light[i] = gray(static_cast<float>(rgba[4U * i]) / 255.0F, static_cast<float>(rgba[4U * i + 1U]) / 255.0F, static_cast<float>(rgba[4U * i + 2U]) / 255.0F) * static_cast<float>(rgba[4U * i + 3U]) / 255.0F;
    return p;
}
float bright_place(const CausticPicture& p) { if (p.light.empty()) return 1.0F; auto v = p.light; const auto at_ = v.begin() + static_cast<std::ptrdiff_t>(v.size() * 199U / 200U); std::nth_element(v.begin(), at_, v.end()); return std::max(*at_, 1.0e-6F); }
std::vector<std::uint8_t> caustic_picture_to_rgba8(const CausticPicture& p, float white) {
    std::vector<std::uint8_t> q(p.light.size() * 4U, 255U); for (std::size_t i = 0; i < p.light.size(); ++i) { const float v = std::clamp(p.light[i] / std::max(white, 1.0e-6F), 0.0F, 1.0F), s = v <= 0.0031308F ? 12.92F * v : 1.055F * std::pow(v, 1.0F / 2.4F) - 0.055F; q[4U * i] = q[4U * i + 1U] = q[4U * i + 2U] = static_cast<std::uint8_t>(255.0F * s + 0.5F); }
    return q;
}

bool save_caustic_lens(const std::filesystem::path& path, const CausticLens& l, std::string* error) {
    const std::size_t side = static_cast<std::size_t>(l.cells) + 1U; if (l.cells == 0U || l.depth.size() != side * side || l.inside.size() != static_cast<std::size_t>(l.cells) * l.cells) return set_error(error, "there is no plate to save");
    std::ofstream file(path, std::ios::binary); const auto put = [&](const auto& v) { file.write(reinterpret_cast<const char*>(&v), sizeof(v)); }; const CausticLensSettings& s = l.settings;
    file.write(kMark.data(), kMark.size()); put(l.cells); put(static_cast<std::uint32_t>((s.round ? 1U : 0U) | (s.roundPicture ? 2U : 0U)));
    for (const float v : {s.widthMeters, s.pictureMeters, s.distanceMeters, s.thicknessMeters, s.indexOfRefraction, s.lightFrom.x, s.lightFrom.y, s.lightFrom.z, s.lampMeters, s.groundUp.x, s.groundUp.y, s.groundUp.z, l.relief, l.error, l.steepestDegrees}) put(v);
    for (const float d : l.depth) put(static_cast<std::uint16_t>(std::clamp((d - s.thicknessMeters) / std::max(l.relief, 1.0e-12F), 0.0F, 1.0F) * 65535.0F + 0.5F)); // steps of a few hundredths of a micrometre
    for (const float v : {s.turnDegrees, s.contrast, s.darkest, s.rim}) put(v); put(static_cast<std::uint32_t>(s.negative ? 1U : 0U)); // trailing block; older files end before it
    file.close(); if (!file) return set_error(error, "cannot write " + path.string()); return true;
}
bool load_caustic_lens(const std::filesystem::path& path, CausticLens& out, std::string* error) {
    std::vector<std::byte> b; if (!read_all(path, b, error)) return false; const auto wrong = [&] { return set_error(error, path.string() + " is no plate made by dve_cook_caustic"); }; constexpr std::size_t kHead = 8U + 8U + 15U * 4U;
    if (b.size() < kHead || std::memcmp(b.data(), kMark.data(), 8U) != 0) return wrong(); std::uint32_t cells = 0U, flags = 0U; std::array<float, 15> v{}; std::memcpy(&cells, b.data() + 8U, 4U); std::memcpy(&flags, b.data() + 12U, 4U); std::memcpy(v.data(), b.data() + 16U, 60U);
    if (cells < 64U || cells > 2048U || flags > 3U) return wrong(); const std::size_t side = static_cast<std::size_t>(cells) + 1U; const std::size_t body = kHead + side * side * 2U;
    if (b.size() != body && b.size() != body + 20U) return wrong(); for (const float k : v) if (!std::isfinite(k)) return wrong();
    std::array<float, 4> tail{0.0F, 1.0F, 0.02F, 0.10F}; std::uint32_t negative = 0U; // turn, contrast, darkest, rim; absent in older files
    if (b.size() == body + 20U) { std::memcpy(tail.data(), b.data() + body, 16U); std::memcpy(&negative, b.data() + body + 16U, 4U);
        const auto in = [](float x, float lo, float hi) { return x >= lo && x <= hi; }; // false for NaN
        if (!in(tail[0], -360.0F, 360.0F) || !in(tail[1], 0.1F, 8.0F) || !in(tail[2], 0.01F, 1.0F) || !in(tail[3], 0.0F, 1.0F) || negative > 1U) return wrong(); }
    if (!(v[0] >= 0.002F && v[0] <= 20.0F) || !(v[1] >= 0.002F && v[1] <= 50.0F) || !(v[2] >= 0.002F && v[2] <= 200.0F) || !(v[3] >= 0.0001F && v[3] <= 5.0F) || !(v[4] >= 1.1F && v[4] <= 3.0F) || !(v[7] > 0.25F) || !(v[12] >= 0.0F && v[12] <= v[0])) return wrong();
    out = {}; out.cells = cells; CausticLensSettings& s = out.settings; s.cells = cells; s.round = (flags & 1U) != 0U; s.roundPicture = (flags & 2U) != 0U; s.widthMeters = v[0]; s.pictureMeters = v[1]; s.distanceMeters = v[2]; s.thicknessMeters = v[3]; s.indexOfRefraction = v[4]; s.lightFrom = {v[5], v[6], v[7]}; s.lampMeters = v[8]; s.groundUp = {v[9], v[10], v[11]}; out.relief = v[12]; out.error = v[13]; out.steepestDegrees = v[14];
    s.turnDegrees = tail[0]; s.contrast = tail[1]; s.darkest = tail[2]; s.rim = tail[3]; s.negative = negative != 0U;
    out.depth.resize(side * side); for (std::size_t i = 0; i < out.depth.size(); ++i) { std::uint16_t q = 0U; std::memcpy(&q, b.data() + kHead + 2U * i, 2U); out.depth[i] = s.thicknessMeters + out.relief * static_cast<float>(q) / 65535.0F; }
    out.inside.resize(static_cast<std::size_t>(cells) * cells); const float half = 0.5F * static_cast<float>(cells); for (std::uint32_t y = 0; y < cells; ++y) for (std::uint32_t x = 0; x < cells; ++x) { const float a = static_cast<float>(x) + 0.5F - half, c = static_cast<float>(y) + 0.5F - half; out.inside[static_cast<std::size_t>(y) * cells + x] = !s.round || a * a + c * c < half * half ? 1U : 0U; }
    return true;
}

CausticMesh caustic_lens_mesh(const CausticLens& l) {
    CausticMesh m; if (l.cells == 0U) return m; const std::uint32_t n = l.cells; const float w = l.settings.widthMeters, cell = w / static_cast<float>(n), half = 0.5F * w;
    const auto depth = [&](float x, float y) { const float a = std::clamp((x + half) / cell, 0.0F, static_cast<float>(n) - 0.001F), b = std::clamp((y + half) / cell, 0.0F, static_cast<float>(n) - 0.001F); const auto i = static_cast<std::size_t>(a), j = static_cast<std::size_t>(b); const float fx = a - static_cast<float>(i), fy = b - static_cast<float>(j); const std::size_t row = n + 1U, k = j * row + i;
        return std::lerp(std::lerp(l.depth[k], l.depth[k + 1U], fx), std::lerp(l.depth[k + row], l.depth[k + row + 1U], fx), fy); };
    const auto put = [&](Float3 p, Float3 q) { m.positions.push_back(p); m.normals.push_back(unit(q)); return static_cast<std::uint32_t>(m.positions.size()) - 1U; }; const auto face = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) { m.triangles.insert(m.triangles.end(), {a, b, c}); };
    const auto under = [&](float x, float y) { const float e = cell; return put({x, -depth(x, y), -y}, {-(depth(x + e, y) - depth(x - e, y)) / (2.0F * e), -1.0F, (depth(x, y + e) - depth(x, y - e)) / (2.0F * e)}); };
    std::vector<std::array<float, 4>> rim; // x, y and the way out
    if (l.settings.round) {
        const std::uint32_t rings = n / 2U, spokes = (n * 3U / 2U + 7U) / 8U * 8U; for (std::uint32_t i = 0; i < spokes; ++i) { const float a = 2.0F * kPi * static_cast<float>(i) / static_cast<float>(spokes), c = std::cos(a), s = std::sin(a); rim.push_back({half * c, half * s, c, s}); }
        const std::uint32_t middle = under(0.0F, 0.0F); for (std::uint32_t r = 1U; r <= rings; ++r) for (const auto& e : rim) { const float t = static_cast<float>(r) / static_cast<float>(rings); (void)under(e[0] * t, e[1] * t); }
        for (std::uint32_t i = 0; i < spokes; ++i) { const std::uint32_t k = (i + 1U) % spokes; face(middle, middle + 1U + k, middle + 1U + i); for (std::uint32_t r = 0; r + 1U < rings; ++r) { const std::uint32_t p = middle + 1U + r * spokes; face(p + i, p + spokes + k, p + spokes + i); face(p + i, p + k, p + spokes + k); } }
    } else {
        for (std::uint32_t y = 0; y <= n; ++y) for (std::uint32_t x = 0; x <= n; ++x) (void)under(static_cast<float>(x) * cell - half, static_cast<float>(y) * cell - half);
        for (std::uint32_t y = 0; y < n; ++y) for (std::uint32_t x = 0; x < n; ++x) { const std::uint32_t p = y * (n + 1U) + x; face(p, p + n + 2U, p + 1U); face(p, p + n + 1U, p + n + 2U); }
        for (std::uint32_t side = 0; side < 4U; ++side) for (std::uint32_t i = 0; i < n; ++i) { const float t = static_cast<float>(i) * cell - half, back = static_cast<float>(n - i) * cell - half; rim.push_back(side == 0U ? std::array{t, -half, 0.0F, -1.0F} : side == 1U ? std::array{half, t, 1.0F, 0.0F} : side == 2U ? std::array{back, half, 0.0F, 1.0F} : std::array{-half, back, -1.0F, 0.0F}); }
    }
    const auto count = static_cast<std::uint32_t>(rim.size()), first = static_cast<std::uint32_t>(m.positions.size());
    for (const auto& e : rim) (void)put({e[0], -depth(e[0], e[1]), -e[1]}, {e[2], 0.0F, -e[3]}); for (const auto& e : rim) (void)put({e[0], 0.0F, -e[1]}, {e[2], 0.0F, -e[3]}); for (const auto& e : rim) (void)put({e[0], 0.0F, -e[1]}, {0.0F, 1.0F, 0.0F});
    const std::uint32_t top = put({0.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F});
    for (std::uint32_t i = 0; i < count; ++i) { const std::uint32_t k = (i + 1U) % count; face(first + i, first + k, first + count + k); face(first + i, first + count + k, first + count + i); face(top, first + 2U * count + i, first + 2U * count + k); }
    return m;
}
bool write_caustic_stl(const std::filesystem::path& path, const CausticLens& lens, std::string* error) {
    const CausticMesh m = caustic_lens_mesh(lens); if (m.triangles.empty()) return set_error(error, "there is no plate to save");
    std::vector<char> out(84U + 50U * (m.triangles.size() / 3U), 0); const char title[] = "glass that throws a picture, millimetres"; std::memcpy(out.data(), title, sizeof(title)); const auto count = static_cast<std::uint32_t>(m.triangles.size() / 3U); std::memcpy(out.data() + 80U, &count, 4U);
    for (std::uint32_t t = 0; t < count; ++t) { std::array<Float3, 4> v{}; for (std::size_t k = 0; k < 3U; ++k) { const Float3 p = m.positions[m.triangles[3U * t + k]] * 1000.0F; v[k + 1U] = {p.x, -p.z, p.y}; } v[0] = unit(cross(v[2] - v[1], v[3] - v[1])); std::memcpy(out.data() + 84U + 50U * static_cast<std::size_t>(t), v.data(), 48U); }
    std::ofstream file(path, std::ios::binary); file.write(out.data(), static_cast<std::streamsize>(out.size())); file.close(); if (!file) return set_error(error, "cannot write " + path.string()); return true;
}
} // namespace dve
