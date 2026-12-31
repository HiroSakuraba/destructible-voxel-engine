#include "dve/material_graph_designer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace dve {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float saturate(float x) noexcept {
    if (!std::isfinite(x)) return 0.0F;
    return std::clamp(x, 0.0F, 1.0F);
}

// Node dials are user/author controlled: sanitize before any clamp or
// float->int cast, because std::clamp/std::max pass NaN through and casting
// NaN/inf/huge floats to int is undefined behaviour.
[[nodiscard]] float finite_or(float x, float fallback) noexcept {
    return std::isfinite(x) ? x : fallback;
}
[[nodiscard]] float clamp_finite(float x, float lo, float hi, float fallback) noexcept {
    return std::clamp(finite_or(x, fallback), lo, hi);
}
[[nodiscard]] int int_dial(float x, int lo, int hi, int fallback) noexcept {
    return static_cast<int>(std::round(
        clamp_finite(x, static_cast<float>(lo), static_cast<float>(hi), static_cast<float>(fallback))));
}
[[nodiscard]] bool texture_consistent(const DesignerTexture2D& t) noexcept {
    return t.width > 0U && t.height > 0U &&
           t.rgb.size() >= static_cast<std::size_t>(t.width) * t.height;
}

[[nodiscard]] int wrap_int(int v, int period) noexcept {
    if (period <= 0) return 0;
    const int r = v % period;
    return r < 0 ? r + period : r;
}

[[nodiscard]] std::uint32_t hash_u32(std::uint32_t x) noexcept {
    x ^= x >> 16U;
    x *= 0x7feb352dU;
    x ^= x >> 15U;
    x *= 0x846ca68bU;
    x ^= x >> 16U;
    return x;
}

[[nodiscard]] std::uint32_t hash_2d(int x, int y, std::uint32_t seed) noexcept {
    return hash_u32(static_cast<std::uint32_t>(x) * 0x8da6b343U ^
                    static_cast<std::uint32_t>(y) * 0xd8163841U ^ seed);
}

[[nodiscard]] float unit_hash(std::uint32_t h) noexcept {
    return static_cast<float>(h >> 8U) * (1.0F / 16777216.0F);
}

[[nodiscard]] float fade(float t) noexcept {
    return t * t * t * (t * (t * 6.0F - 15.0F) + 10.0F);
}

[[nodiscard]] float lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] Float3 lerp3(const Float3& a, const Float3& b, float t) noexcept {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}

[[nodiscard]] float luma(const Float3& c) noexcept {
    return 0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z;
}

// Tileable 2D periodic gradient Perlin noise in [0, 1].
[[nodiscard]] float periodic_perlin(float u, float v, int px, int py, std::uint32_t seed) noexcept {
    const int periodX = std::clamp(px, 1, 4096);
    const int periodY = std::clamp(py, 1, 4096);
    const float fx = u * static_cast<float>(periodX);
    const float fy = v * static_cast<float>(periodY);
    const int ix = static_cast<int>(std::floor(fx));
    const int iy = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(ix);
    const float ty = fy - static_cast<float>(iy);

    auto grad_dot = [&](int gx, int gy, float dx, float dy) {
        const int wx = wrap_int(gx, periodX);
        const int wy = wrap_int(gy, periodY);
        const float angle = unit_hash(hash_2d(wx, wy, seed)) * kTwoPi;
        return std::cos(angle) * dx + std::sin(angle) * dy;
    };

    const float n00 = grad_dot(ix, iy, tx, ty);
    const float n10 = grad_dot(ix + 1, iy, tx - 1.0F, ty);
    const float n01 = grad_dot(ix, iy + 1, tx, ty - 1.0F);
    const float n11 = grad_dot(ix + 1, iy + 1, tx - 1.0F, ty - 1.0F);
    const float ux = fade(tx);
    const float uy = fade(ty);
    const float val = lerp(lerp(n00, n10, ux), lerp(n01, n11, ux), uy);
    return saturate(0.5F + 0.7071F * val);
}

[[nodiscard]] float periodic_fbm(
    float u,
    float v,
    int baseX,
    int baseY,
    int octaves,
    float persistence,
    std::uint32_t seed) noexcept {
    float sum = 0.0F;
    float norm = 0.0F;
    float amp = 1.0F;
    int freqX = std::clamp(baseX, 1, 512);
    int freqY = std::clamp(baseY, 1, 512);
    const int safeOct = std::clamp(octaves, 1, 8);
    const float pers = clamp_finite(persistence, 0.1F, 0.9F, 0.5F);
    for (int o = 0; o < safeOct; ++o) {
        sum += amp * periodic_perlin(u, v, freqX, freqY, seed + static_cast<std::uint32_t>(o) * 0x9e3779b9U);
        norm += amp;
        amp *= pers;
        freqX = std::min(freqX * 2, 4096);
        freqY = std::min(freqY * 2, 4096);
    }
    return norm > 0.0F ? saturate(sum / norm) : 0.5F;
}

[[nodiscard]] float periodic_worley(
    float u,
    float v,
    int cellsX,
    int cellsY,
    int mode,
    float jitter,
    std::uint32_t seed) noexcept {
    const int cxN = std::clamp(cellsX, 1, 512);
    const int cyN = std::clamp(cellsY, 1, 512);
    const float px = u * static_cast<float>(cxN);
    const float py = v * static_cast<float>(cyN);
    const int ix = static_cast<int>(std::floor(px));
    const int iy = static_cast<int>(std::floor(py));
    const float j = clamp_finite(jitter, 0.0F, 1.0F, 0.5F);

    float f1 = 1e9F;
    float f2 = 1e9F;
    std::uint32_t bestHash = 0U;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const int gx = ix + dx;
            const int gy = iy + dy;
            const int wx = wrap_int(gx, cxN);
            const int wy = wrap_int(gy, cyN);
            const std::uint32_t h0 = hash_2d(wx, wy, seed);
            const std::uint32_t h1 = hash_2d(wx, wy, seed ^ 0x51a7e3U);
            const float ox = static_cast<float>(gx) + 0.5F + (unit_hash(h0) - 0.5F) * j;
            const float oy = static_cast<float>(gy) + 0.5F + (unit_hash(h1) - 0.5F) * j;
            const float rx = px - ox;
            const float ry = py - oy;
            const float d = std::sqrt(rx * rx + ry * ry);
            if (d < f1) {
                f2 = f1;
                f1 = d;
                bestHash = h0;
            } else if (d < f2) {
                f2 = d;
            }
        }
    }
    if (mode == 1) return saturate((f2 - f1) * 1.4F);
    if (mode == 2) return unit_hash(bestHash);
    return saturate(f1);
}

[[nodiscard]] DesignerTexture2D make_tex(std::uint32_t w, std::uint32_t h, Float3 fill = {}) {
    DesignerTexture2D t{};
    t.width = w;
    t.height = h;
    t.rgb.assign(static_cast<std::size_t>(w) * h, fill);
    return t;
}

[[nodiscard]] float blend_scalar(float a, float b, float m, DesignerBlendMode mode) noexcept {
    float r = b;
    switch (mode) {
        case DesignerBlendMode::Add: r = saturate(a + b); break;
        case DesignerBlendMode::Subtract: r = saturate(a - b); break;
        case DesignerBlendMode::Multiply: r = a * b; break;
        case DesignerBlendMode::Screen: r = 1.0F - (1.0F - a) * (1.0F - b); break;
        case DesignerBlendMode::Overlay:
            r = (a < 0.5F) ? (2.0F * a * b) : (1.0F - 2.0F * (1.0F - a) * (1.0F - b));
            break;
        case DesignerBlendMode::Max: r = std::max(a, b); break;
        case DesignerBlendMode::Min: r = std::min(a, b); break;
        case DesignerBlendMode::Lerp:
        case DesignerBlendMode::HeightBlend:
        default: r = b; break;
    }
    return saturate(lerp(a, r, saturate(m)));
}

[[nodiscard]] Float3 sample_gradient(const std::vector<DesignerGradientStop>& stops, float tIn) noexcept {
    const float t = saturate(tIn);
    auto stop_color = [](const DesignerGradientStop& stop) {
        return Float3{saturate(stop.color.x), saturate(stop.color.y), saturate(stop.color.z)};
    };
    if (stops.empty()) return {t, t, t};
    if (stops.size() == 1 || t <= finite_or(stops.front().position, 0.0F)) return stop_color(stops.front());
    if (t >= finite_or(stops.back().position, 1.0F)) return stop_color(stops.back());
    for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
        const float p0 = finite_or(stops[i].position, 0.0F);
        const float p1 = finite_or(stops[i + 1].position, 1.0F);
        if (t >= p0 && t <= p1) {
            const float span = std::max(p1 - p0, 1e-5F);
            return lerp3(stop_color(stops[i]), stop_color(stops[i + 1]), saturate((t - p0) / span));
        }
    }
    return stop_color(stops.back());
}

[[nodiscard]] DesignerTexture2D compute_height_to_normal(const DesignerTexture2D& hTex, float strength) {
    const std::uint32_t w = hTex.width;
    const std::uint32_t h = hTex.height;
    auto out = make_tex(w, h, {0.0F, 0.0F, 1.0F});
    if (!texture_consistent(hTex)) return out;
    auto at = [&](int x, int y) {
        const int wx = wrap_int(x, static_cast<int>(w));
        const int wy = wrap_int(y, static_cast<int>(h));
        return luma(hTex.rgb[static_cast<std::size_t>(wy) * w + static_cast<std::size_t>(wx)]);
    };
    const float s = clamp_finite(strength, 0.01F, 64.0F, 1.5F);
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const int ix = static_cast<int>(x);
            const int iy = static_cast<int>(y);
            const float gx = (at(ix + 1, iy - 1) + 2.0F * at(ix + 1, iy) + at(ix + 1, iy + 1)) -
                             (at(ix - 1, iy - 1) + 2.0F * at(ix - 1, iy) + at(ix - 1, iy + 1));
            const float gy = (at(ix - 1, iy + 1) + 2.0F * at(ix, iy + 1) + at(ix + 1, iy + 1)) -
                             (at(ix - 1, iy - 1) + 2.0F * at(ix, iy - 1) + at(ix + 1, iy - 1));
            Float3 n{-gx * s, -gy * s, 1.0F};
            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len > 1e-6F) n = {n.x / len, n.y / len, n.z / len};
            out.rgb[static_cast<std::size_t>(y) * w + x] = n;
        }
    }
    return out;
}

[[nodiscard]] DesignerTexture2D compute_height_to_ao(const DesignerTexture2D& hTex, float radiusPx, float intensity) {
    const std::uint32_t w = hTex.width;
    const std::uint32_t h = hTex.height;
    auto out = make_tex(w, h, {1.0F, 1.0F, 1.0F});
    if (!texture_consistent(hTex)) return out;
    const int rad = int_dial(radiusPx, 1, 12, 4);
    const float str = clamp_finite(intensity, 0.0F, 16.0F, 0.85F);
    auto at = [&](int x, int y) {
        return luma(hTex.rgb[static_cast<std::size_t>(wrap_int(y, static_cast<int>(h))) * w +
                             static_cast<std::size_t>(wrap_int(x, static_cast<int>(w)))]);
    };
    constexpr std::array<std::pair<int, int>, 8> kDirs{{
        {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}
    }};
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const float h0 = at(static_cast<int>(x), static_cast<int>(y));
            float occ = 0.0F;
            for (const auto& [dx, dy] : kDirs) {
                float maxSlope = 0.0F;
                for (int step = 1; step <= rad; ++step) {
                    const float hs = at(static_cast<int>(x) + dx * step, static_cast<int>(y) + dy * step);
                    const float dist = static_cast<float>(step) * ((dx != 0 && dy != 0) ? 1.41421356F : 1.0F);
                    const float slope = (hs - h0) / dist;
                    if (slope > maxSlope) maxSlope = slope;
                }
                occ += std::atan(maxSlope * 4.0F) * (2.0F / kPi);
            }
            const float aoVal = saturate(1.0F - (occ / 8.0F) * str);
            out.rgb[static_cast<std::size_t>(y) * w + x] = {aoVal, aoVal, aoVal};
        }
    }
    return out;
}

[[nodiscard]] DesignerTexture2D compute_height_to_curvature(const DesignerTexture2D& hTex, float strength) {
    const std::uint32_t w = hTex.width;
    const std::uint32_t h = hTex.height;
    auto out = make_tex(w, h, {0.5F, 0.5F, 0.5F});
    if (!texture_consistent(hTex)) return out;
    const float safeStrength = clamp_finite(strength, -64.0F, 64.0F, 1.0F);
    auto at = [&](int x, int y) {
        return luma(hTex.rgb[static_cast<std::size_t>(wrap_int(y, static_cast<int>(h))) * w +
                             static_cast<std::size_t>(wrap_int(x, static_cast<int>(w)))]);
    };
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const int ix = static_cast<int>(x);
            const int iy = static_cast<int>(y);
            const float center = at(ix, iy);
            const float avg = 0.25F * (at(ix + 1, iy) + at(ix - 1, iy) + at(ix, iy + 1) + at(ix, iy - 1));
            const float curv = saturate(0.5F + (center - avg) * safeStrength * 4.0F);
            out.rgb[static_cast<std::size_t>(y) * w + x] = {curv, curv, curv};
        }
    }
    return out;
}

[[nodiscard]] DesignerTexture2D compute_blur(const DesignerTexture2D& in, int radius) {
    const std::uint32_t w = in.width;
    const std::uint32_t h = in.height;
    const int r = std::clamp(radius, 1, 12);
    if (!texture_consistent(in)) return make_tex(w, h);
    auto tmp = make_tex(w, h);
    auto out = make_tex(w, h);
    const float invCount = 1.0F / static_cast<float>(2 * r + 1);
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            Float3 acc{};
            for (int k = -r; k <= r; ++k) {
                const int wx = wrap_int(static_cast<int>(x) + k, static_cast<int>(w));
                const auto& c = in.rgb[static_cast<std::size_t>(y) * w + static_cast<std::size_t>(wx)];
                acc.x += c.x; acc.y += c.y; acc.z += c.z;
            }
            tmp.rgb[static_cast<std::size_t>(y) * w + x] = {acc.x * invCount, acc.y * invCount, acc.z * invCount};
        }
    }
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            Float3 acc{};
            for (int k = -r; k <= r; ++k) {
                const int wy = wrap_int(static_cast<int>(y) + k, static_cast<int>(h));
                const auto& c = tmp.rgb[static_cast<std::size_t>(wy) * w + x];
                acc.x += c.x; acc.y += c.y; acc.z += c.z;
            }
            out.rgb[static_cast<std::size_t>(y) * w + x] = {acc.x * invCount, acc.y * invCount, acc.z * invCount};
        }
    }
    return out;
}

float& param_ref(DesignerNode& n, DesignerParamSlot slot) noexcept {
    switch (slot) {
        case DesignerParamSlot::ColorAR: return n.colorA.x;
        case DesignerParamSlot::ColorAG: return n.colorA.y;
        case DesignerParamSlot::ColorAB: return n.colorA.z;
        case DesignerParamSlot::ColorBR: return n.colorB.x;
        case DesignerParamSlot::ColorBG: return n.colorB.y;
        case DesignerParamSlot::ColorBB: return n.colorB.z;
        case DesignerParamSlot::ScaleX: return n.scaleX;
        case DesignerParamSlot::ScaleY: return n.scaleY;
        case DesignerParamSlot::Param0: return n.param0;
        case DesignerParamSlot::Param1: return n.param1;
        case DesignerParamSlot::Param2: return n.param2;
        case DesignerParamSlot::Param3:
        default: return n.param3;
    }
}

struct ImageStats {
    Float3 mean{};
    Float3 stdDev{};
    float gradEnergy{};
};

[[nodiscard]] ImageStats compute_image_stats(const DesignerTexture2D& tex) noexcept {
    ImageStats st{};
    const std::size_t n = tex.rgb.size();
    if (n == 0) return st;
    double mr = 0.0, mg = 0.0, mb = 0.0;
    for (const auto& c : tex.rgb) {
        mr += finite_or(c.x, 0.0F); mg += finite_or(c.y, 0.0F); mb += finite_or(c.z, 0.0F);
    }
    st.mean = {
        static_cast<float>(mr / static_cast<double>(n)),
        static_cast<float>(mg / static_cast<double>(n)),
        static_cast<float>(mb / static_cast<double>(n)),
    };
    double vr = 0.0, vg = 0.0, vb = 0.0;
    for (const auto& c : tex.rgb) {
        const float dx = finite_or(c.x, 0.0F) - st.mean.x;
        const float dy = finite_or(c.y, 0.0F) - st.mean.y;
        const float dz = finite_or(c.z, 0.0F) - st.mean.z;
        vr += static_cast<double>(dx * dx);
        vg += static_cast<double>(dy * dy);
        vb += static_cast<double>(dz * dz);
    }
    st.stdDev = {
        static_cast<float>(std::sqrt(vr / static_cast<double>(n))),
        static_cast<float>(std::sqrt(vg / static_cast<double>(n))),
        static_cast<float>(std::sqrt(vb / static_cast<double>(n))),
    };
    double ge = 0.0;
    if (!texture_consistent(tex)) return st;
    for (std::uint32_t y = 0; y < tex.height; ++y) {
        const std::uint32_t yn = (y + 1U) % tex.height;
        for (std::uint32_t x = 0; x < tex.width; ++x) {
            const std::uint32_t xn = (x + 1U) % tex.width;
            const float c0 = luma(tex.rgb[static_cast<std::size_t>(y) * tex.width + x]);
            const float cx = luma(tex.rgb[static_cast<std::size_t>(y) * tex.width + xn]);
            const float cy = luma(tex.rgb[static_cast<std::size_t>(yn) * tex.width + x]);
            ge += static_cast<double>((cx - c0) * (cx - c0) + (cy - c0) * (cy - c0));
        }
    }
    st.gradEnergy = static_cast<float>(std::sqrt(ge / static_cast<double>(n)));
    return st;
}

}  // namespace

Float3 DesignerTexture2D::sample_periodic(float uIn, float vIn) const noexcept {
    if (!texture_consistent(*this)) return {};
    const float u = finite_or(uIn, 0.0F);
    const float v = finite_or(vIn, 0.0F);
    const float fu = (u - std::floor(u)) * static_cast<float>(width);
    const float fv = (v - std::floor(v)) * static_cast<float>(height);
    const int x0 = wrap_int(static_cast<int>(std::floor(fu)), static_cast<int>(width));
    const int y0 = wrap_int(static_cast<int>(std::floor(fv)), static_cast<int>(height));
    const int x1 = (x0 + 1) % static_cast<int>(width);
    const int y1 = (y0 + 1) % static_cast<int>(height);
    const float tx = fu - std::floor(fu);
    const float ty = fv - std::floor(fv);
    const Float3 c00 = rgb[static_cast<std::size_t>(y0) * width + static_cast<std::size_t>(x0)];
    const Float3 c10 = rgb[static_cast<std::size_t>(y0) * width + static_cast<std::size_t>(x1)];
    const Float3 c01 = rgb[static_cast<std::size_t>(y1) * width + static_cast<std::size_t>(x0)];
    const Float3 c11 = rgb[static_cast<std::size_t>(y1) * width + static_cast<std::size_t>(x1)];
    return lerp3(lerp3(c00, c10, tx), lerp3(c01, c11, tx), ty);
}

float DesignerTexture2D::sample_scalar_periodic(float u, float v) const noexcept {
    return luma(sample_periodic(u, v));
}

std::uint32_t MaterialDesignerGraph::add_node(DesignerNode node) {
    node.id = static_cast<std::uint32_t>(nodes_.size());
    nodes_.push_back(std::move(node));
    return nodes_.back().id;
}

DesignerNode* MaterialDesignerGraph::node(std::uint32_t id) noexcept {
    return id < nodes_.size() ? &nodes_[id] : nullptr;
}

const DesignerNode* MaterialDesignerGraph::node(std::uint32_t id) const noexcept {
    return id < nodes_.size() ? &nodes_[id] : nullptr;
}

void MaterialDesignerGraph::set_outputs(
    std::uint32_t albedoNode,
    std::uint32_t heightNode,
    std::uint32_t roughnessNode,
    std::uint32_t metallicNode,
    std::uint32_t normalNode,
    std::uint32_t aoNode) noexcept {
    albedoOut_ = albedoNode;
    heightOut_ = heightNode;
    roughnessOut_ = roughnessNode;
    metallicOut_ = metallicNode;
    normalOut_ = normalNode;
    aoOut_ = aoNode;
}

MaterialDesignerOutputs MaterialDesignerGraph::evaluate(std::uint32_t width, std::uint32_t height) const {
    const std::uint32_t w = std::clamp(width, 1U, 4096U);
    const std::uint32_t h = std::clamp(height, 1U, 4096U);
    std::unordered_map<std::uint32_t, DesignerTexture2D> cache;

    auto eval_node = [&](auto&& self, std::uint32_t id, int depth) -> const DesignerTexture2D& {
        static const DesignerTexture2D kEmpty{};
        if (id >= nodes_.size() || depth > 32) return kEmpty;
        if (const auto it = cache.find(id); it != cache.end()) return it->second;

        const auto& n = nodes_[id];
        auto tex = make_tex(w, h, n.colorA);
        const float invW = 1.0F / static_cast<float>(w);
        const float invH = 1.0F / static_cast<float>(h);

        switch (n.kind) {
            case DesignerNodeKind::Uniform:
                break;

            case DesignerNodeKind::PerlinFbm: {
                const int sx = int_dial(n.scaleX, 1, 512, 4);
                const int sy = int_dial(n.scaleY, 1, 512, 4);
                const int oct = int_dial(n.param0, 1, 8, 4);
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v = (static_cast<float>(y) + 0.5F) * invH;
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u = (static_cast<float>(x) + 0.5F) * invW;
                        const float val = periodic_fbm(u, v, sx, sy, oct, n.param1, n.seed);
                        tex.rgb[static_cast<std::size_t>(y) * w + x] = {val, val, val};
                    }
                }
                break;
            }

            case DesignerNodeKind::WorleyCellular: {
                const int sx = int_dial(n.scaleX, 1, 512, 4);
                const int sy = int_dial(n.scaleY, 1, 512, 4);
                const int mode = int_dial(n.param2, 0, 2, 0);
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v = (static_cast<float>(y) + 0.5F) * invH;
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u = (static_cast<float>(x) + 0.5F) * invW;
                        const float val = periodic_worley(u, v, sx, sy, mode, n.param1, n.seed);
                        tex.rgb[static_cast<std::size_t>(y) * w + x] = {val, val, val};
                    }
                }
                break;
            }

            case DesignerNodeKind::BrickTile: {
                const int cols = int_dial(n.scaleX, 1, 512, 4);
                const int rows = int_dial(n.scaleY, 1, 512, 4);
                const float mortar = clamp_finite(n.param0, 0.005F, 0.4F, 0.08F);
                const float bevel = clamp_finite(n.param1, 0.005F, 0.4F, 0.06F);
                const float rowShift = clamp_finite(n.param2, -8.0F, 8.0F, 0.5F);
                const float jitter = saturate(n.param3);
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v = (static_cast<float>(y) + 0.5F) * invH * static_cast<float>(rows);
                    const int row = static_cast<int>(std::floor(v));
                    const float fy = v - static_cast<float>(row);
                    const float offset = (row & 1) ? rowShift : 0.0F;
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u = (static_cast<float>(x) + 0.5F) * invW * static_cast<float>(cols) + offset;
                        const int col = static_cast<int>(std::floor(u));
                        const float fx = u - static_cast<float>(col);
                        const float dx = std::min(fx, 1.0F - fx);
                        const float dy = std::min(fy, 1.0F - fy);
                        const float edge = std::min(dx, dy);
                        const float brickMask = saturate((edge - mortar * 0.5F) / std::max(bevel, 1e-4F));
                        const float hVar = unit_hash(hash_2d(wrap_int(col, cols), wrap_int(row, rows), n.seed));
                        const float val = brickMask * lerp(1.0F, 0.65F + 0.35F * hVar, jitter);
                        tex.rgb[static_cast<std::size_t>(y) * w + x] = {val, val, val};
                    }
                }
                break;
            }

            case DesignerNodeKind::Scratches: {
                const int count = int_dial(n.scaleX * 12.0F, 4, 256, 48);
                const float scratchLen = clamp_finite(n.param0, 0.03F, 0.5F, 0.2F);
                const float scratchWidth = clamp_finite(n.param1, 0.002F, 0.04F, 0.01F);
                const float baseAngle = clamp_finite(n.param2, -64.0F, 64.0F, 0.0F);
                const float angleSpread = clamp_finite(n.param3, -64.0F, 64.0F, 0.5F);
                std::fill(tex.rgb.begin(), tex.rgb.end(), Float3{0.0F, 0.0F, 0.0F});
                for (int i = 0; i < count; ++i) {
                    const std::uint32_t hi = hash_u32(n.seed ^ static_cast<std::uint32_t>(i * 7919));
                    const float cx = unit_hash(hi);
                    const float cy = unit_hash(hash_u32(hi + 1U));
                    const float ang = baseAngle + (unit_hash(hash_u32(hi + 2U)) - 0.5F) * angleSpread;
                    const float dirX = std::cos(ang);
                    const float dirY = std::sin(ang);
                    const float len = scratchLen * (0.4F + 0.6F * unit_hash(hash_u32(hi + 3U)));
                    const float intensity = 0.4F + 0.6F * unit_hash(hash_u32(hi + 4U));
                    const int steps = std::max(static_cast<int>(len * static_cast<float>(std::max(w, h)) * 1.5F), 4);
                    for (int s = 0; s <= steps; ++s) {
                        const float t = (static_cast<float>(s) / static_cast<float>(steps)) - 0.5F;
                        const float u = cx + dirX * t * len;
                        const float v = cy + dirY * t * len;
                        const float taper = 1.0F - 4.0F * t * t;
                        const int px = wrap_int(static_cast<int>(std::floor(u * static_cast<float>(w))), static_cast<int>(w));
                        const int py = wrap_int(static_cast<int>(std::floor(v * static_cast<float>(h))), static_cast<int>(h));
                        const int rad = std::max(static_cast<int>(scratchWidth * static_cast<float>(w)), 0);
                        for (int oy = -rad; oy <= rad; ++oy) {
                            for (int ox = -rad; ox <= rad; ++ox) {
                                const int qx = wrap_int(px + ox, static_cast<int>(w));
                                const int qy = wrap_int(py + oy, static_cast<int>(h));
                                auto& dst = tex.rgb[static_cast<std::size_t>(qy) * w + static_cast<std::size_t>(qx)];
                                const float val = saturate(intensity * taper);
                                dst.x = std::max(dst.x, val);
                                dst.y = dst.x;
                                dst.z = dst.x;
                            }
                        }
                    }
                }
                break;
            }

            case DesignerNodeKind::WoodGrain: {
                const float rings = clamp_finite(n.scaleX, 1.0F, 512.0F, 8.0F);
                const float warp = clamp_finite(n.param0, -8.0F, 8.0F, 0.5F);
                const float fiber = n.param1;
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v = (static_cast<float>(y) + 0.5F) * invH;
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u = (static_cast<float>(x) + 0.5F) * invW;
                        const float nWarp = periodic_fbm(u, v, 3, 2, 4, 0.5F, n.seed);
                        const float grain = 0.5F + 0.5F * std::sin((u * rings + warp * (nWarp - 0.5F)) * kTwoPi);
                        const float fine = periodic_fbm(u, v, 24, 3, 3, 0.55F, n.seed ^ 0xA5A5U);
                        const float val = saturate(lerp(grain, fine, saturate(fiber)));
                        tex.rgb[static_cast<std::size_t>(y) * w + x] = {val, val, val};
                    }
                }
                break;
            }

            case DesignerNodeKind::Weave: {
                const int threadsX = int_dial(n.scaleX, 2, 512, 16);
                const int threadsY = int_dial(n.scaleY, 2, 512, 16);
                const float tightness = clamp_finite(n.param0, 0.2F, 0.98F, 0.8F);
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v = (static_cast<float>(y) + 0.5F) * invH * static_cast<float>(threadsY);
                    const int iy = static_cast<int>(std::floor(v));
                    const float fy = v - static_cast<float>(iy);
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u = (static_cast<float>(x) + 0.5F) * invW * static_cast<float>(threadsX);
                        const int ix = static_cast<int>(std::floor(u));
                        const float fx = u - static_cast<float>(ix);
                        const bool overX = ((ix + iy) & 1) == 0;
                        const float profileX = std::sin(fx * kPi) * saturate(1.0F - std::abs(fy - 0.5F) * 2.0F / tightness);
                        const float profileY = std::sin(fy * kPi) * saturate(1.0F - std::abs(fx - 0.5F) * 2.0F / tightness);
                        const float val = saturate(overX ? std::max(profileX, profileY * 0.45F)
                                                         : std::max(profileY, profileX * 0.45F));
                        tex.rgb[static_cast<std::size_t>(y) * w + x] = {val, val, val};
                    }
                }
                break;
            }

            case DesignerNodeKind::Splatter: {
                const int count = int_dial(n.scaleX * 8.0F, 4, 256, 32);
                const float radius = clamp_finite(n.param0, 0.01F, 0.25F, 0.05F);
                const float softness = clamp_finite(n.param1, 0.05F, 1.0F, 0.5F);
                std::fill(tex.rgb.begin(), tex.rgb.end(), Float3{0.0F, 0.0F, 0.0F});
                for (int i = 0; i < count; ++i) {
                    const std::uint32_t hi = hash_u32(n.seed ^ static_cast<std::uint32_t>(i * 6271));
                    const float cx = unit_hash(hi);
                    const float cy = unit_hash(hash_u32(hi + 1U));
                    const float r = radius * (0.4F + 0.6F * unit_hash(hash_u32(hi + 2U)));
                    const float peak = 0.5F + 0.5F * unit_hash(hash_u32(hi + 3U));
                    const int rPx = std::max(static_cast<int>(std::ceil(r * static_cast<float>(w))), 1);
                    const int px0 = static_cast<int>(std::floor(cx * static_cast<float>(w)));
                    const int py0 = static_cast<int>(std::floor(cy * static_cast<float>(h)));
                    for (int oy = -rPx; oy <= rPx; ++oy) {
                        for (int ox = -rPx; ox <= rPx; ++ox) {
                            const float d = std::sqrt(static_cast<float>(ox * ox + oy * oy)) / static_cast<float>(rPx);
                            if (d >= 1.0F) continue;
                            const float val = peak * saturate((1.0F - d) / softness);
                            const int qx = wrap_int(px0 + ox, static_cast<int>(w));
                            const int qy = wrap_int(py0 + oy, static_cast<int>(h));
                            auto& dst = tex.rgb[static_cast<std::size_t>(qy) * w + static_cast<std::size_t>(qx)];
                            dst.x = std::max(dst.x, val);
                            dst.y = dst.x;
                            dst.z = dst.x;
                        }
                    }
                }
                break;
            }

            case DesignerNodeKind::DirectionalWarp: {
                const auto& src = self(self, n.inputA, depth + 1);
                const auto& warpMap = self(self, n.inputB, depth + 1);
                if (src.rgb.empty()) break;
                const float intensity = clamp_finite(n.param0, -4.0F, 4.0F, 0.25F);
                const float warpAngle = clamp_finite(n.param1, -64.0F, 64.0F, 0.0F);
                const float dirX = std::cos(warpAngle);
                const float dirY = std::sin(warpAngle);
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v = (static_cast<float>(y) + 0.5F) * invH;
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u = (static_cast<float>(x) + 0.5F) * invW;
                        const float d = warpMap.rgb.empty() ? 0.0F : (warpMap.sample_scalar_periodic(u, v) - 0.5F);
                        tex.rgb[static_cast<std::size_t>(y) * w + x] =
                            src.sample_periodic(u + dirX * d * intensity, v + dirY * d * intensity);
                    }
                }
                break;
            }

            case DesignerNodeKind::SlopeBlur: {
                const auto& src = self(self, n.inputA, depth + 1);
                const auto& slope = self(self, n.inputB, depth + 1);
                if (src.rgb.empty()) break;
                const float intensity = clamp_finite(n.param0, 0.0F, 0.25F, 0.05F);
                const int samples = int_dial(n.param2, 2, 16, 8);
                const int mode = int_dial(n.param1, 0, 2, 0);  // 0=avg, 1=min, 2=max
                const float epsU = invW;
                const float epsV = invH;
                for (std::uint32_t y = 0; y < h; ++y) {
                    const float v0 = (static_cast<float>(y) + 0.5F) * invH;
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const float u0 = (static_cast<float>(x) + 0.5F) * invW;
                        float cu = u0, cv = v0;
                        Float3 acc = src.sample_periodic(cu, cv);
                        for (int s = 1; s < samples; ++s) {
                            if (!slope.rgb.empty()) {
                                const float gx = slope.sample_scalar_periodic(cu + epsU, cv) -
                                                 slope.sample_scalar_periodic(cu - epsU, cv);
                                const float gy = slope.sample_scalar_periodic(cu, cv + epsV) -
                                                 slope.sample_scalar_periodic(cu, cv - epsV);
                                const float step = intensity / static_cast<float>(samples);
                                cu += gx * step * 4.0F;
                                cv += gy * step * 4.0F;
                            }
                            const Float3 sample = src.sample_periodic(cu, cv);
                            if (mode == 1) {
                                acc = {std::min(acc.x, sample.x), std::min(acc.y, sample.y), std::min(acc.z, sample.z)};
                            } else if (mode == 2) {
                                acc = {std::max(acc.x, sample.x), std::max(acc.y, sample.y), std::max(acc.z, sample.z)};
                            } else {
                                acc = {acc.x + sample.x, acc.y + sample.y, acc.z + sample.z};
                            }
                        }
                        if (mode == 0) {
                            const float invS = 1.0F / static_cast<float>(samples);
                            acc = {acc.x * invS, acc.y * invS, acc.z * invS};
                        }
                        tex.rgb[static_cast<std::size_t>(y) * w + x] = acc;
                    }
                }
                break;
            }

            case DesignerNodeKind::HistogramScan: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (src.rgb.empty()) break;
                const float pos = saturate(n.param0);
                const float contrast = saturate(n.param1);
                const float widthBand = std::max(1.0F - contrast, 1e-4F);
                const float low = pos - 0.5F * widthBand;
                for (std::size_t i = 0; i < tex.rgb.size(); ++i) {
                    const float val = saturate((luma(src.rgb[i]) - low) / widthBand);
                    tex.rgb[i] = {val, val, val};
                }
                break;
            }

            case DesignerNodeKind::Levels: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (src.rgb.empty()) break;
                const float inLow = clamp_finite(n.param2, -4.0F, 4.0F, 0.0F);
                const float inHigh = std::max(clamp_finite(n.param3, -4.0F, 8.0F, 1.0F), inLow + 1e-4F);
                const float gamma = clamp_finite(n.param1, 0.05F, 16.0F, 1.0F);
                const float outLow = n.colorA.x;
                const float outHigh = n.colorB.x;
                auto map_ch = [&](float c) {
                    const float t = saturate((c - inLow) / (inHigh - inLow));
                    return saturate(lerp(outLow, outHigh, std::pow(t, 1.0F / gamma)));
                };
                for (std::size_t i = 0; i < tex.rgb.size(); ++i) {
                    tex.rgb[i] = {map_ch(src.rgb[i].x), map_ch(src.rgb[i].y), map_ch(src.rgb[i].z)};
                }
                break;
            }

            case DesignerNodeKind::Invert: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (src.rgb.empty()) break;
                for (std::size_t i = 0; i < tex.rgb.size(); ++i) {
                    tex.rgb[i] = {1.0F - src.rgb[i].x, 1.0F - src.rgb[i].y, 1.0F - src.rgb[i].z};
                }
                break;
            }

            case DesignerNodeKind::Blur: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (!src.rgb.empty()) {
                    tex = compute_blur(src, int_dial(n.param0, 1, 12, 1));
                }
                break;
            }

            case DesignerNodeKind::Blend: {
                const auto& a = self(self, n.inputA, depth + 1);
                const auto& b = self(self, n.inputB, depth + 1);
                const auto& mask = self(self, n.inputMask, depth + 1);
                if (a.rgb.empty() && b.rgb.empty()) break;
                const float opacity = saturate(n.param0);
                const float contrast = clamp_finite(n.param3, 0.01F, 16.0F, 0.15F);
                for (std::size_t i = 0; i < tex.rgb.size(); ++i) {
                    const Float3 ca = a.rgb.empty() ? n.colorA : a.rgb[i];
                    const Float3 cb = b.rgb.empty() ? n.colorB : b.rgb[i];
                    float m = opacity * (mask.rgb.empty() ? 1.0F : luma(mask.rgb[i]));
                    if (n.blendMode == DesignerBlendMode::HeightBlend) {
                        const float ha = luma(ca);
                        const float hb = luma(cb) + (m - 0.5F);
                        m = saturate(0.5F + (hb - ha) / contrast);
                    }
                    tex.rgb[i] = {
                        blend_scalar(ca.x, cb.x, m, n.blendMode),
                        blend_scalar(ca.y, cb.y, m, n.blendMode),
                        blend_scalar(ca.z, cb.z, m, n.blendMode),
                    };
                }
                break;
            }

            case DesignerNodeKind::GradientMap: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (src.rgb.empty()) break;
                for (std::size_t i = 0; i < tex.rgb.size(); ++i) {
                    const float t = saturate(luma(src.rgb[i]));
                    tex.rgb[i] = n.gradientStops.empty() ? lerp3(n.colorA, n.colorB, t)
                                                         : sample_gradient(n.gradientStops, t);
                }
                break;
            }

            case DesignerNodeKind::HeightToNormal: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (!src.rgb.empty()) tex = compute_height_to_normal(src, n.param0);
                break;
            }

            case DesignerNodeKind::HeightToAO: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (!src.rgb.empty()) tex = compute_height_to_ao(src, n.param0, n.param1);
                break;
            }

            case DesignerNodeKind::HeightToCurvature: {
                const auto& src = self(self, n.inputA, depth + 1);
                if (!src.rgb.empty()) tex = compute_height_to_curvature(src, n.param0);
                break;
            }
        }

        auto [it, _] = cache.emplace(id, std::move(tex));
        return it->second;
    };

    MaterialDesignerOutputs out{};
    out.width = w;
    out.height = h;
    const std::size_t count = static_cast<std::size_t>(w) * h;

    // A stale/bogus output id must fall back to the defaults, never index the
    // empty texture eval_node returns for an unknown id.
    auto valid_output = [&](std::uint32_t id) { return id != DesignerNode::kNone && id < nodes_.size(); };
    auto fill_scalar = [&](std::vector<float>& dst, const DesignerTexture2D& tex) {
        if (tex.rgb.size() < count) return;
        for (std::size_t i = 0; i < count; ++i) dst[i] = saturate(luma(tex.rgb[i]));
    };

    out.albedo = valid_output(albedoOut_)
                     ? eval_node(eval_node, albedoOut_, 0)
                     : make_tex(w, h, {0.5F, 0.5F, 0.5F});
    if (!texture_consistent(out.albedo)) out.albedo = make_tex(w, h, {0.5F, 0.5F, 0.5F});

    const auto& hTex = valid_output(heightOut_)
                           ? eval_node(eval_node, heightOut_, 0)
                           : make_tex(w, h, {0.5F, 0.5F, 0.5F});
    out.heightMap.assign(count, 0.5F);
    fill_scalar(out.heightMap, hTex);

    out.normal = valid_output(normalOut_)
                     ? eval_node(eval_node, normalOut_, 0)
                     : compute_height_to_normal(hTex, 1.5F);
    if (!texture_consistent(out.normal)) out.normal = compute_height_to_normal(hTex, 1.5F);

    const auto& aoTex = valid_output(aoOut_)
                            ? eval_node(eval_node, aoOut_, 0)
                            : compute_height_to_ao(hTex, 4.0F, 0.85F);
    out.ao.assign(count, 1.0F);
    fill_scalar(out.ao, aoTex);

    out.roughness.assign(count, 0.5F);
    if (valid_output(roughnessOut_)) fill_scalar(out.roughness, eval_node(eval_node, roughnessOut_, 0));

    out.metallic.assign(count, 0.0F);
    if (valid_output(metallicOut_)) fill_scalar(out.metallic, eval_node(eval_node, metallicOut_, 0));
    return out;
}

MaterialDesignerGraph MaterialDesignerGraph::make_brick_wall_graph(std::uint32_t seed) {
    MaterialDesignerGraph g{};
    DesignerNode bricks{};
    bricks.kind = DesignerNodeKind::BrickTile;
    bricks.label = "Bricks";
    bricks.scaleX = 4.0F;
    bricks.scaleY = 8.0F;
    bricks.param0 = 0.08F;  // mortar width
    bricks.param1 = 0.06F;  // bevel
    bricks.param2 = 0.5F;   // stagger
    bricks.param3 = 0.85F;  // per-brick height jitter
    bricks.seed = seed;
    const auto idBricks = g.add_node(bricks);

    DesignerNode grime{};
    grime.kind = DesignerNodeKind::PerlinFbm;
    grime.label = "SurfaceNoise";
    grime.scaleX = 6.0F;
    grime.scaleY = 6.0F;
    grime.param0 = 4.0F;
    grime.param1 = 0.55F;
    grime.seed = seed + 17U;
    const auto idGrime = g.add_node(grime);

    DesignerNode chips{};
    chips.kind = DesignerNodeKind::SlopeBlur;
    chips.label = "ChippedEdges";
    chips.inputA = idBricks;
    chips.inputB = idGrime;
    chips.param0 = 0.02F;
    chips.param1 = 1.0F;  // min erosion
    chips.param2 = 4.0F;
    const auto idHeight = g.add_node(chips);

    DesignerNode albedo{};
    albedo.kind = DesignerNodeKind::GradientMap;
    albedo.label = "BrickAlbedo";
    albedo.inputA = idHeight;
    albedo.gradientStops = {
        {0.0F, {0.42F, 0.40F, 0.37F}},  // mortar
        {0.25F, {0.36F, 0.16F, 0.11F}},
        {0.75F, {0.58F, 0.24F, 0.16F}},
        {1.0F, {0.68F, 0.31F, 0.21F}},
    };
    const auto idAlbedo = g.add_node(albedo);

    DesignerNode rough{};
    rough.kind = DesignerNodeKind::Levels;
    rough.label = "BrickRoughness";
    rough.inputA = idGrime;
    rough.colorA = {0.55F, 0.55F, 0.55F};
    rough.colorB = {0.92F, 0.92F, 0.92F};
    rough.param1 = 1.0F;
    rough.param2 = 0.0F;
    rough.param3 = 1.0F;
    const auto idRough = g.add_node(rough);

    g.set_outputs(idAlbedo, idHeight, idRough);
    return g;
}

MaterialDesignerGraph MaterialDesignerGraph::make_brushed_metal_graph(std::uint32_t seed) {
    MaterialDesignerGraph g{};
    DesignerNode grain{};
    grain.kind = DesignerNodeKind::PerlinFbm;
    grain.label = "BrushStreaks";
    grain.scaleX = 2.0F;
    grain.scaleY = 12.0F;
    grain.param0 = 3.0F;
    grain.param1 = 0.55F;
    grain.seed = seed;
    const auto idGrain = g.add_node(grain);

    DesignerNode scratches{};
    scratches.kind = DesignerNodeKind::Scratches;
    scratches.label = "MicroScratches";
    scratches.scaleX = 4.0F;
    scratches.param0 = 0.22F;
    scratches.param1 = 0.005F;
    scratches.param2 = 0.0F;
    scratches.param3 = 0.25F;
    scratches.seed = seed + 31U;
    const auto idScratches = g.add_node(scratches);

    DesignerNode height{};
    height.kind = DesignerNodeKind::Blend;
    height.label = "MetalHeight";
    height.inputA = idGrain;
    height.inputB = idScratches;
    height.blendMode = DesignerBlendMode::Subtract;
    height.param0 = 0.35F;
    const auto idHeight = g.add_node(height);

    DesignerNode albedo{};
    albedo.kind = DesignerNodeKind::Uniform;
    albedo.colorA = {0.78F, 0.80F, 0.83F};
    const auto idAlbedo = g.add_node(albedo);

    DesignerNode rough{};
    rough.kind = DesignerNodeKind::Levels;
    rough.inputA = idHeight;
    rough.colorA = {0.18F, 0.18F, 0.18F};
    rough.colorB = {0.42F, 0.42F, 0.42F};
    rough.param1 = 1.0F;
    rough.param2 = 0.0F;
    rough.param3 = 1.0F;
    const auto idRough = g.add_node(rough);

    DesignerNode metal{};
    metal.kind = DesignerNodeKind::Uniform;
    metal.colorA = {0.96F, 0.96F, 0.96F};
    const auto idMetal = g.add_node(metal);

    g.set_outputs(idAlbedo, idHeight, idRough, idMetal);
    return g;
}

MaterialDesignerGraph MaterialDesignerGraph::make_weathered_wood_graph(std::uint32_t seed) {
    MaterialDesignerGraph g{};
    DesignerNode wood{};
    wood.kind = DesignerNodeKind::WoodGrain;
    wood.scaleX = 6.0F;
    wood.param0 = 1.4F;
    wood.param1 = 0.35F;
    wood.seed = seed;
    const auto idWood = g.add_node(wood);

    DesignerNode albedo{};
    albedo.kind = DesignerNodeKind::GradientMap;
    albedo.inputA = idWood;
    albedo.colorA = {0.22F, 0.13F, 0.07F};
    albedo.colorB = {0.54F, 0.36F, 0.21F};
    const auto idAlbedo = g.add_node(albedo);

    DesignerNode rough{};
    rough.kind = DesignerNodeKind::Levels;
    rough.inputA = idWood;
    rough.colorA = {0.48F, 0.48F, 0.48F};
    rough.colorB = {0.82F, 0.82F, 0.82F};
    rough.param1 = 1.0F;
    rough.param2 = 0.0F;
    rough.param3 = 1.0F;
    const auto idRough = g.add_node(rough);

    g.set_outputs(idAlbedo, idWood, idRough);
    return g;
}

MaterialDesignerGraph MaterialDesignerGraph::make_fabric_weave_graph(std::uint32_t seed) {
    MaterialDesignerGraph g{};
    DesignerNode weave{};
    weave.kind = DesignerNodeKind::Weave;
    weave.scaleX = 8.0F;
    weave.scaleY = 8.0F;
    weave.param0 = 0.78F;
    weave.seed = seed;
    const auto idWeave = g.add_node(weave);

    DesignerNode albedo{};
    albedo.kind = DesignerNodeKind::GradientMap;
    albedo.inputA = idWeave;
    albedo.colorA = {0.14F, 0.19F, 0.28F};
    albedo.colorB = {0.32F, 0.41F, 0.56F};
    const auto idAlbedo = g.add_node(albedo);

    DesignerNode rough{};
    rough.kind = DesignerNodeKind::Uniform;
    rough.colorA = {0.86F, 0.86F, 0.86F};
    const auto idRough = g.add_node(rough);

    g.set_outputs(idAlbedo, idWeave, idRough);
    return g;
}

MaterialFitResult fit_material_graph_to_target(
    MaterialDesignerGraph& graph,
    const DesignerTexture2D& targetAlbedo,
    const std::vector<DesignerTunableParam>& tunables,
    std::uint32_t evalResolution,
    std::uint32_t maxIterations) {
    MaterialFitResult res{};
    if (tunables.empty() || targetAlbedo.rgb.empty()) return res;
    const std::uint32_t side = std::clamp(evalResolution, 8U, 128U);
    const ImageStats targetStats = compute_image_stats(targetAlbedo);

    auto evaluate_loss = [&]() -> float {
        ++res.evaluations;
        const auto out = graph.evaluate(side, side);
        const ImageStats cur = compute_image_stats(out.albedo);
        const float dMean = (cur.mean.x - targetStats.mean.x) * (cur.mean.x - targetStats.mean.x) +
                            (cur.mean.y - targetStats.mean.y) * (cur.mean.y - targetStats.mean.y) +
                            (cur.mean.z - targetStats.mean.z) * (cur.mean.z - targetStats.mean.z);
        const float dStd = (cur.stdDev.x - targetStats.stdDev.x) * (cur.stdDev.x - targetStats.stdDev.x) +
                           (cur.stdDev.y - targetStats.stdDev.y) * (cur.stdDev.y - targetStats.stdDev.y) +
                           (cur.stdDev.z - targetStats.stdDev.z) * (cur.stdDev.z - targetStats.stdDev.z);
        const float dGrad = (cur.gradEnergy - targetStats.gradEnergy) * (cur.gradEnergy - targetStats.gradEnergy);
        return dMean * 4.0F + dStd * 2.0F + dGrad * 1.5F;
    };

    float bestLoss = evaluate_loss();
    res.initialLoss = bestLoss;

    std::vector<float> stepSizes(tunables.size());
    std::vector<float> boundLo(tunables.size());
    std::vector<float> boundHi(tunables.size());
    for (std::size_t i = 0; i < tunables.size(); ++i) {
        float lo = finite_or(tunables[i].minVal, 0.0F);
        float hi = finite_or(tunables[i].maxVal, 1.0F);
        if (hi < lo) std::swap(lo, hi);
        boundLo[i] = lo;
        boundHi[i] = hi;
        stepSizes[i] = 0.25F * (hi - lo);
    }

    for (std::uint32_t iter = 0; iter < maxIterations; ++iter) {
        bool improved = false;
        for (std::size_t i = 0; i < tunables.size(); ++i) {
            auto* n = graph.node(tunables[i].nodeId);
            if (!n) continue;
            float& val = param_ref(*n, tunables[i].slot);
            const float orig = val;
            const float step = stepSizes[i];
            if (step < 1e-4F) continue;

            float bestLocalVal = orig;
            for (float dir : {1.0F, -1.0F}) {
                const float cand = std::clamp(finite_or(orig, boundLo[i]) + dir * step, boundLo[i], boundHi[i]);
                if (std::abs(cand - orig) < 1e-6F) continue;
                val = cand;
                const float loss = evaluate_loss();
                if (loss < bestLoss - 1e-6F) {
                    bestLoss = loss;
                    bestLocalVal = cand;
                    improved = true;
                }
            }
            val = bestLocalVal;
        }
        if (!improved) {
            for (float& s : stepSizes) s *= 0.5F;
        }
    }

    res.finalLoss = bestLoss;
    return res;
}

}  // namespace dve
