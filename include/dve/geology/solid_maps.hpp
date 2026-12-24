#pragma once
// ============================================================================
// DVE-ProceduralGeology — Texture maps of a solid seen straight from the front (MIT)
//
//   SurfaceMaps m = solid_maps(solid, 1024, true, threads);
//   write_maps(m, "folder");   // color.png normal.png orm.png height.png (+ roughness, metal, occlusion)
//
// color is sRGB; the others are plain numbers. normal has green pointing up (glTF, OpenGL and DVE).
// orm packs occlusion, roughness and metal into red, green and blue, as glTF and DVE expect.
// height is 16 bit: 0 the deepest point, 65535 the highest; `relief` is that range in metres.
// `tile` fades the right edge into the left and the top into the bottom, so the maps repeat without a seam.
// ============================================================================

#include "solid_graph.hpp"

#include <filesystem>
#include <fstream>

namespace dve::geo {

struct SurfaceMaps {
    int width{0}, height{0};
    float metres_wide{0.0f}, relief{0.0f};
    std::vector<Vec3> color{}, normal{};             // rows from the top; linear colour
    std::vector<float> depth{}, roughness{}, metal{}, occlusion{}; // depth: metres behind the front, 0..relief
    std::vector<std::uint8_t> covered{};              // 0 where the view misses the solid
};

namespace map_detail {
[[nodiscard]] inline std::uint32_t crc(std::uint32_t c, const std::uint8_t* p, std::size_t n) noexcept {
    static const auto table = [] { std::array<std::uint32_t, 256> t{}; for (std::uint32_t i = 0; i < 256U; ++i) { std::uint32_t v = i; for (int k = 0; k < 8; ++k) v = v & 1U ? 0xEDB88320U ^ (v >> 1U) : v >> 1U; t[i] = v; } return t; }();
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 255U] ^ (c >> 8U);
    return c;
}
// Bits, lowest first, as deflate wants them
struct Bits {
    std::vector<std::uint8_t>& out;
    std::uint64_t hold{0U};
    int count{0};
    void put(std::uint32_t v, int n) { hold |= static_cast<std::uint64_t>(v) << count; count += n; while (count >= 8) { out.push_back(static_cast<std::uint8_t>(hold)); hold >>= 8U; count -= 8; } }
    void code(std::uint32_t v, int n) { std::uint32_t r = 0U; for (int i = 0; i < n; ++i) r |= ((v >> i) & 1U) << (n - 1 - i); put(r, n); }
    void flush() { if (count > 0) { out.push_back(static_cast<std::uint8_t>(hold)); hold = 0U; count = 0; } }
};
// zlib data with the fixed code table and matches found through a small hash
[[nodiscard]] inline std::vector<std::uint8_t> deflate(const std::vector<std::uint8_t>& in) {
    static constexpr int len_base[]{3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, len_bits[]{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr int far_base[]{1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577}, far_bits[]{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    std::vector<std::uint8_t> out{0x78U, 0x01U};
    Bits b{out};
    const auto symbol = [&](int s) { if (s < 144) b.code(static_cast<std::uint32_t>(0x30 + s), 8); else if (s < 256) b.code(static_cast<std::uint32_t>(0x190 + s - 144), 9); else if (s < 280) b.code(static_cast<std::uint32_t>(s - 256), 7); else b.code(static_cast<std::uint32_t>(0xC0 + s - 280), 8); };
    b.put(1U, 1);
    b.put(1U, 2);
    std::vector<std::size_t> last(1U << 15U, static_cast<std::size_t>(-1));
    const std::size_t n = in.size();
    for (std::size_t i = 0; i < n;) {
        std::size_t len = 0U, far = 0U;
        if (i + 3U < n) {
            const std::uint32_t h = ((in[i] | static_cast<std::uint32_t>(in[i + 1U]) << 8U | static_cast<std::uint32_t>(in[i + 2U]) << 16U) * 2654435761U) >> 17U;
            const std::size_t j = last[h];
            last[h] = i;
            if (j != static_cast<std::size_t>(-1) && i - j <= 32768U) {
                while (len < 258U && i + len < n && in[j + len] == in[i + len]) ++len;
                far = i - j;
            }
        }
        if (len < 4U) { symbol(in[i++]); continue; }
        int k = 28;
        while (len_base[k] > static_cast<int>(len)) --k;
        symbol(257 + k);
        b.put(static_cast<std::uint32_t>(static_cast<int>(len) - len_base[k]), len_bits[k]);
        k = 29;
        while (far_base[k] > static_cast<int>(far)) --k;
        b.code(static_cast<std::uint32_t>(k), 5);
        b.put(static_cast<std::uint32_t>(static_cast<int>(far) - far_base[k]), far_bits[k]);
        i += len;
    }
    symbol(256);
    b.flush();
    std::uint32_t s1 = 1U, s2 = 0U;
    for (const std::uint8_t v : in) { s1 = (s1 + v) % 65521U; s2 = (s2 + s1) % 65521U; }
    for (const std::uint32_t v : {s2 >> 8U, s2, s1 >> 8U, s1}) out.push_back(static_cast<std::uint8_t>(v));
    return out;
}
} // namespace map_detail

// channels 1 or 3, bits 8 or 16 (16-bit values high byte first)
[[nodiscard]] inline std::vector<std::uint8_t> encode_png(const std::vector<std::uint8_t>& pixels, int width, int height, int channels, int bits = 8) {
    const std::size_t bpp = static_cast<std::size_t>(channels * bits / 8), row = static_cast<std::size_t>(width) * bpp;
    if (width <= 0 || height <= 0 || pixels.size() != row * static_cast<std::size_t>(height)) throw std::invalid_argument("the picture has the wrong size");
    std::vector<std::uint8_t> raw;
    raw.reserve(pixels.size() + static_cast<std::size_t>(height));
    for (int y = 0; y < height; ++y) { // store differences from the left neighbour: smooth pictures pack better
        raw.push_back(1U);
        const std::uint8_t* p = &pixels[row * static_cast<std::size_t>(y)];
        for (std::size_t i = 0; i < row; ++i) raw.push_back(static_cast<std::uint8_t>(p[i] - (i >= bpp ? p[i - bpp] : 0U)));
    }
    std::vector<std::uint8_t> out{0x89U, 'P', 'N', 'G', '\r', '\n', 0x1AU, '\n'};
    const auto word = [&](std::uint32_t v) { for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s)); };
    const auto part = [&](const char* name, const std::vector<std::uint8_t>& data) {
        word(static_cast<std::uint32_t>(data.size()));
        const std::size_t from = out.size();
        out.insert(out.end(), name, name + 4);
        out.insert(out.end(), data.begin(), data.end());
        word(map_detail::crc(0xFFFFFFFFU, &out[from], out.size() - from) ^ 0xFFFFFFFFU);
    };
    const auto w = static_cast<std::uint32_t>(width), h = static_cast<std::uint32_t>(height);
    const auto by = [](std::uint32_t v, int s) { return static_cast<std::uint8_t>(v >> s); };
    part("IHDR", {by(w, 24), by(w, 16), by(w, 8), by(w, 0), by(h, 24), by(h, 16), by(h, 8), by(h, 0), static_cast<std::uint8_t>(bits), static_cast<std::uint8_t>(channels == 1 ? 0 : 2), 0U, 0U, 0U});
    part("IDAT", map_detail::deflate(raw));
    part("IEND", {});
    return out;
}

[[nodiscard]] inline SurfaceMaps solid_maps(const Solid& s, int width, bool tile, unsigned threads = 1U) {
    if (!s.bounded) throw GraphError("", "the ground has no end; cut a Section first");
    const Vec3 e = s.max - s.min;
    // A repeating map gives up an eighth of the picture for the fade; it is made square when the solid nearly is
    const float keep = tile ? 0.875f : 1.0f, wide = e.x * keep, tall = e.y * keep;
    SurfaceMaps m{};
    m.width = std::clamp(width, 16, 4096);
    const float step = wide / static_cast<float>(m.width);
    m.height = std::clamp(static_cast<int>(tall / step + 0.5f), 1, 4096);
    m.metres_wide = wide;
    const int fade_x = tile ? static_cast<int>((e.x - wide) / step) : 0, fade_y = tile ? static_cast<int>((e.y - tall) / step) : 0;
    const int nx = m.width + fade_x, ny = m.height + fade_y;
    const std::size_t n = static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny);
    std::vector<float> depth(n), rough(n), metal(n);
    std::vector<Vec3> color(n);
    std::vector<std::uint8_t> hit(n);
    const float least = 0.5f * std::min(step, e.z / 64.0f), most = s.steady ? e.z : 2.0f * step;
    build_detail::for_slices(ny, threads, [&](int y) {
        for (int x = 0; x < nx; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(x);
            Vec3 p{s.min.x + (static_cast<float>(x) + 0.5f) * step, s.max.y - (static_cast<float>(y) + 0.5f) * step, s.max.z};
            float before = p.z, d = s.distance(p), outside = d;
            for (int k = 0; k < 4000 && d > 0.0f && p.z > s.min.z; ++k) { before = p.z; outside = d; p.z -= std::clamp(0.7f * d, least, most); d = s.distance(p); }
            depth[i] = e.z;
            if (d > 0.0f) continue;
            for (int k = 0; k < 4 && before > p.z && d < 0.0f; ++k) { // close in on the surface, guessing from both distances
                const float t = std::clamp(outside / (outside - d), 0.1f, 0.9f), mid = before + (p.z - before) * t, q = s.distance({p.x, p.y, mid});
                if (q > 0.0f) { before = mid; outside = q; } else { p.z = mid; d = q; }
            }
            if (before > p.z && d < 0.0f) p.z = before + (p.z - before) * (outside / (outside - d));
            hit[i] = 1U;
            depth[i] = s.max.z - p.z;
            const float h = 0.5f * step;
            const Vec3 g{s.distance(p + Vec3{h, 0, 0}) - s.distance(p - Vec3{h, 0, 0}), s.distance(p + Vec3{0, h, 0}) - s.distance(p - Vec3{0, h, 0}), s.distance(p + Vec3{0, 0, h}) - s.distance(p - Vec3{0, 0, h})};
            const Vec3 normal = dot3(g, g) > 0.0f ? normalize3(g) : Vec3{0.0f, 0.0f, 1.0f};
            const SurfaceLook l = matter_look(s.at(p - normal * (0.25f * step)), p, normal, step);
            color[i] = l.color;
            rough[i] = l.roughness;
            metal[i] = l.metallic;
        }
    });
    const std::size_t size = static_cast<std::size_t>(m.width) * static_cast<std::size_t>(m.height);
    m.color.resize(size); m.normal.resize(size); m.depth.resize(size); m.roughness.resize(size); m.metal.resize(size); m.occlusion.resize(size); m.covered.resize(size);
    const auto weight = [](int at, int fade) { if (at >= fade) return 1.0f; const float t = (static_cast<float>(at) + 0.5f) / static_cast<float>(fade); return t * t * (3.0f - 2.0f * t); };
    for (int y = 0; y < m.height; ++y)
        for (int x = 0; x < m.width; ++x) {
            const std::size_t o = static_cast<std::size_t>(y) * static_cast<std::size_t>(m.width) + static_cast<std::size_t>(x);
            const float a = weight(x, fade_x), b = weight(y, fade_y);
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                const float w = (k & 1 ? 1.0f - a : a) * (k & 2 ? 1.0f - b : b);
                if (w <= 0.0f) continue;
                const std::size_t i = static_cast<std::size_t>(y + (k & 2 ? m.height : 0)) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(x + (k & 1 ? m.width : 0));
                m.depth[o] += w * depth[i];
                if (hit[i] == 0U) continue;
                sum += w;
                m.color[o] = m.color[o] + color[i] * w; m.roughness[o] += w * rough[i]; m.metal[o] += w * metal[i];
            }
            if (sum > 0.0f) { m.covered[o] = 1U; m.color[o] = m.color[o] * (1.0f / sum); m.roughness[o] /= sum; m.metal[o] /= sum; }
        }
    float near_ = e.z, far_ = 0.0f;
    for (std::size_t i = 0; i < size; ++i) if (m.covered[i]) { near_ = std::min(near_, m.depth[i]); far_ = std::max(far_, m.depth[i]); }
    if (far_ < near_) throw GraphError("", "nothing can be seen from the front");
    m.relief = far_ - near_;
    for (std::size_t i = 0; i < size; ++i) m.depth[i] = m.covered[i] ? m.depth[i] - near_ : m.relief;
    // Normals and shade come from the finished heights, so they fit the faded edges too
    const auto at = [&](int x, int y) {
        if (tile) { x = (x % m.width + m.width) % m.width; y = (y % m.height + m.height) % m.height; }
        else { x = std::clamp(x, 0, m.width - 1); y = std::clamp(y, 0, m.height - 1); }
        return m.depth[static_cast<std::size_t>(y) * static_cast<std::size_t>(m.width) + static_cast<std::size_t>(x)];
    };
    build_detail::for_slices(m.height, threads, [&](int y) {
        for (int x = 0; x < m.width; ++x) {
            const std::size_t o = static_cast<std::size_t>(y) * static_cast<std::size_t>(m.width) + static_cast<std::size_t>(x);
            const float here = m.depth[o];
            m.normal[o] = normalize3({(at(x + 1, y) - at(x - 1, y)) / (2.0f * step), (at(x, y - 1) - at(x, y + 1)) / (2.0f * step), 1.0f});
            float open = 0.0f;
            for (int k = 0; k < 12; ++k) { // how far down the horizon lies in twelve directions
                const float an = 0.5235988f * (static_cast<float>(k) + 0.5f), cx = std::cos(an), cy = std::sin(an);
                float rise = 0.0f;
                for (float r = 1.5f; r < 0.06f * static_cast<float>(m.width); r *= 1.7f) rise = std::max(rise, (here - at(x + static_cast<int>(std::lround(cx * r)), y + static_cast<int>(std::lround(cy * r)))) / (r * step));
                open += 1.0f / (1.0f + rise * rise); // cos^2 of the horizon's height
            }
            m.occlusion[o] = open / 12.0f;
        }
    });
    return m;
}

inline void write_maps(const SurfaceMaps& m, const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    const auto save = [&](const char* name, const std::vector<std::uint8_t>& px, int channels, int bits = 8) {
        const auto png = encode_png(px, m.width, m.height, channels, bits);
        std::ofstream out(folder / name, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
        out.close();
        if (!out) throw GraphError("", "could not write " + (folder / name).string());
    };
    const auto byte = [](float v) { return static_cast<std::uint8_t>(clamp01(v) * 255.0f + 0.5f); };
    std::vector<std::uint8_t> color, normal, orm, height, rough, metal, shade;
    for (std::size_t i = 0; i < m.color.size(); ++i) {
        const Vec3 c = m.color[i], q = m.normal[i];
        for (const float v : {c.x, c.y, c.z}) color.push_back(build_detail::to_srgb8(v));
        for (const float v : {q.x, q.y, q.z}) normal.push_back(byte(0.5f * v + 0.5f));
        const std::uint8_t o = byte(m.occlusion[i]), r = byte(m.roughness[i]), t = byte(m.metal[i]);
        orm.insert(orm.end(), {o, r, t});
        shade.push_back(o); rough.push_back(r); metal.push_back(t);
        const auto h = static_cast<std::uint32_t>(m.relief > 0.0f ? clamp01(1.0f - m.depth[i] / m.relief) * 65535.0f + 0.5f : 65535.0f);
        height.push_back(static_cast<std::uint8_t>(h >> 8U)); height.push_back(static_cast<std::uint8_t>(h));
    }
    save("color.png", color, 3); save("normal.png", normal, 3); save("orm.png", orm, 3); save("height.png", height, 1, 16);
    save("roughness.png", rough, 1); save("metal.png", metal, 1); save("occlusion.png", shade, 1);
}

} // namespace dve::geo
