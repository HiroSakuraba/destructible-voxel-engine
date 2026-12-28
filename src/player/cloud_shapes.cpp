#include "cloud_shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <thread>

namespace dve::player {
namespace {

constexpr float kWide = kCloudFieldKilometres, kFar = 4.0F;

std::uint32_t mixed(std::uint32_t v) noexcept { v ^= v >> 16U; v *= 0x7FEB352DU; v ^= v >> 15U; v *= 0x846CA68BU; return v ^ (v >> 16U); }
struct Dice {
    std::uint32_t state;
    float operator()(float low = 0.0F, float high = 1.0F) noexcept { state = mixed(state + 0x9E3779B9U); return low + (high - low) * (static_cast<float>(state >> 8U) / 16777216.0F); }
};

struct Ball { float x, y, z, r; };   // kilometres; y 0: the base of the towers, or the depth of the sea

// A thermal that rose: a heap of balls, each on the shoulders of those below, leaning with the wind.
void tower(std::vector<Ball>& out, Dice& dice, float x, float z, float width, float height) {
    const float lean = dice(-0.05F, 0.16F), turn = dice(0.0F, 6.28F);
    const int storeys = std::max(2, static_cast<int>(std::ceil(height / (0.24F * width))));
    for (int s = 0; s < storeys; ++s) {
        const float up = (static_cast<float>(s) + 0.5F) / static_cast<float>(storeys), swell = 1.0F - 0.50F * up * up - 0.10F * up + 0.09F * std::sin(8.0F * up + turn);
        const float cx = x + lean * height * up + dice(-0.13F, 0.13F) * width, cz = z + dice(-0.13F, 0.13F) * width, r = 0.35F * width * swell;
        out.push_back({cx, up * height - 0.25F * r, cz, r});
        const int around = s == 0 ? 7 : 4;
        for (int i = 0; i < around; ++i) {
            const float a = turn + 2.4F * static_cast<float>(s) + 6.2832F * (static_cast<float>(i) + dice(-0.3F, 0.3F)) / static_cast<float>(around), out_ = r * dice(0.55F, 0.95F);
            out.push_back({cx + out_ * std::cos(a), up * height + dice(-0.30F, 0.22F) * r, cz + out_ * std::sin(a), r * dice(0.42F, 0.70F)});
        }
    }
    out.push_back({x + lean * height, height - 0.30F * width, z, 0.25F * width});
}

std::vector<Ball> towers() {
    std::vector<Ball> out; Dice dice{1917U};
    // The first stands where a camera that looks along -z sees it; the origin itself stays open to the sky.
    tower(out, dice, 0.9F, -9.0F, 5.2F, 8.6F);
    tower(out, dice, -9.2F, -2.4F, 4.2F, 6.8F);
    tower(out, dice, 8.6F, 5.6F, 4.6F, 7.6F);
    for (const auto& [x, z, w, h] : std::array<std::array<float, 4>, 11>{{{4.9F, -6.8F, 3.1F, 2.1F}, {-4.4F, -9.8F, 3.9F, 3.0F}, {-6.4F, 4.8F, 3.3F, 1.7F}, {3.0F, 8.4F, 2.9F, 2.0F}, {-10.4F, 8.8F, 4.1F, 3.9F},
             {10.6F, -5.0F, 3.4F, 2.4F}, {5.8F, -0.8F, 2.2F, 0.9F}, {-4.8F, -4.2F, 2.3F, 1.1F}, {-1.6F, 5.8F, 1.9F, 0.8F}, {-1.8F, 11.0F, 3.0F, 1.5F}, {8.2F, 11.2F, 2.6F, 1.2F}}})
        tower(out, dice, x + dice(-0.4F, 0.4F), z + dice(-0.4F, 0.4F), w, h);
    return out;
}

// Swell beside swell; here and there one that has risen out of the sea
std::vector<Ball> sea() {
    std::vector<Ball> out; Dice dice{733U}; constexpr int across = 13;
    for (int i = 0; i < across; ++i)
        for (int k = 0; k < across; ++k) {
            const float cell = kWide / static_cast<float>(across), r = dice(0.85F, 1.75F);
            out.push_back({(static_cast<float>(i) + dice(0.1F, 0.9F)) * cell, 2.55F - 0.62F * r + dice(-0.35F, 0.35F), (static_cast<float>(k) + dice(0.1F, 0.9F)) * cell, r});
        }
    for (const auto& [x, z, w, h] : std::array<std::array<float, 4>, 7>{{{-3.6F, -8.6F, 3.0F, 5.2F}, {5.4F, -10.6F, 3.6F, 6.6F}, {10.2F, -2.0F, 2.6F, 4.8F}, {-10.4F, 1.2F, 3.4F, 5.8F}, {-4.2F, 9.4F, 2.8F, 4.9F}, {6.4F, 7.4F, 3.2F, 5.5F}, {0.8F, -5.2F, 1.7F, 3.4F}}})
        tower(out, dice, x, z, w, h);
    return out;
}

float wrapped(float v) noexcept { return v - kWide * std::round(v / kWide); }

// Balls melted together: a little closer than it is in the creases, never further, so that no leap goes too far.
struct Near { float x, r, aside; };   // of one row of places along x: `aside` is the square of the distance in the two other directions
void near_row(const std::vector<Ball>& balls, float y, float z, float soft, std::vector<Near>& out) {
    out.clear();
    for (const Ball& b : balls) {
        const float dy = y - b.y, dz = wrapped(z - b.z), aside = dy * dy + dz * dz, most = kFar + soft + b.r;
        if (aside < most * most) out.push_back({b.x, b.r, aside});
    }
}
float to_balls(const std::vector<Near>& balls, float x, float soft) noexcept {
    float d = kFar;
    for (const Near& b : balls) {
        const float dx = wrapped(x - b.x), near = d + soft + b.r, square = dx * dx + b.aside;
        if (near <= 0.0F || square >= near * near) continue;
        const float other = std::sqrt(square) - b.r, h = std::max(soft - std::abs(d - other), 0.0F) / soft;
        d = std::min(d, other) - 0.25F * h * h * soft;
    }
    return d;
}

std::uint32_t cell_code(int x, int y, int z, int across, int high, std::uint32_t salt) noexcept {
    const auto turn = [](int v, int n) { return static_cast<std::uint32_t>((v % n + n) % n); };
    return mixed(turn(x, across) + 197U * turn(y, high) + 38393U * turn(z, across) + salt);
}

// Round heads side by side: 1 in their middles, 0 in the creases between them
struct Heads {
    int across; std::vector<std::array<float, 3>> middles;
    Heads(int n, std::uint32_t salt) : across(n), middles(static_cast<std::size_t>(n) * n * n / 2U) {
        for (int k = 0; k < n; ++k) for (int j = 0; j < n / 2; ++j) for (int i = 0; i < n; ++i) {
            const std::uint32_t code = cell_code(i, j, k, n, n / 2, salt); const auto part = [&](std::uint32_t shift) { return static_cast<float>((code >> shift) & 1023U) / 1023.0F; };
            middles[at(i, j, k)] = {part(0U), part(10U), part(20U)};
        }
    }
    [[nodiscard]] std::size_t at(int i, int j, int k) const noexcept { return static_cast<std::size_t>((k & (across - 1)) * (across / 2) + (j & (across / 2 - 1))) * static_cast<std::size_t>(across) + static_cast<std::size_t>(i & (across - 1)); }
    [[nodiscard]] float operator()(float x, float y, float z) const noexcept {
        const float px = x * static_cast<float>(across), py = y * static_cast<float>(across / 2), pz = z * static_cast<float>(across);
        const int ix = static_cast<int>(px), iy = static_cast<int>(py), iz = static_cast<int>(pz); float nearest = 4.0F;
        for (int k = iz - 1; k <= iz + 1; ++k) for (int j = iy - 1; j <= iy + 1; ++j) for (int i = ix - 1; i <= ix + 1; ++i) {
            const std::array<float, 3>& m = middles[at(i, j, k)];
            const float dx = static_cast<float>(i) + m[0] - px, dy = static_cast<float>(j) + m[1] - py, dz = static_cast<float>(k) + m[2] - pz;
            nearest = std::min(nearest, dx * dx + dy * dy + dz * dz);
        }
        return std::max(0.0F, 1.0F - std::sqrt(nearest));
    }
};

float wisps(float x, float y, float z, int across, std::uint32_t salt) noexcept {
    const float px = x * static_cast<float>(across), py = y * static_cast<float>(across / 2), pz = z * static_cast<float>(across);
    const int ix = static_cast<int>(std::floor(px)), iy = static_cast<int>(std::floor(py)), iz = static_cast<int>(std::floor(pz));
    const auto ease = [](float t) { return t * t * (3.0F - 2.0F * t); }; const float fx = ease(px - static_cast<float>(ix)), fy = ease(py - static_cast<float>(iy)), fz = ease(pz - static_cast<float>(iz));
    const auto at = [&](int i, int j, int k) { return static_cast<float>(cell_code(ix + i, iy + j, iz + k, across, across / 2, salt) >> 8U) / 16777215.0F; };
    const auto row = [&](int j, int k) { return std::lerp(at(0, j, k), at(1, j, k), fx); };
    return std::lerp(std::lerp(row(0, 0), row(1, 0), fy), std::lerp(row(0, 1), row(1, 1), fy), fz);
}

} // namespace

template <typename Work> void in_threads(std::uint32_t threads, std::uint32_t count, const Work& work) {
    if (threads == 0U) threads = std::clamp(std::thread::hardware_concurrency(), 1U, 8U);
    std::vector<std::thread> crew;
    for (std::uint32_t n = 1; n < threads; ++n) crew.emplace_back(work, count * n / threads, count * (n + 1U) / threads);
    work(0U, count / threads);
    for (std::thread& one : crew) one.join();
}

CloudFields make_cloud_fields(std::uint32_t threads) {
    constexpr std::uint32_t w = kCloudFieldAcross, h = kCloudFieldHigh;
    CloudFields out; out.field.resize(static_cast<std::size_t>(w) * h * 2U * w * 4U); out.noise.resize(static_cast<std::size_t>(w) * h * w * 4U);
    const std::vector<Ball> high = towers(), low = sea();
    const Heads large(8, 11U), middle(16, 23U), small(32, 37U);
    in_threads(threads, w, [&](std::uint32_t from, std::uint32_t to) {
        std::vector<Near> above, below;
        for (std::uint32_t k = from; k < to; ++k) for (std::uint32_t j = 0; j < h; ++j) for (std::uint32_t i = 0; i < w; ++i) {
            const float u = (static_cast<float>(i) + 0.5F) / static_cast<float>(w), v = (static_cast<float>(j) + 0.5F) / static_cast<float>(h), t = (static_cast<float>(k) + 0.5F) / static_cast<float>(w);
            const float x = u * kWide, y = v * 0.5F * kWide;
            if (i == 0U) { near_row(high, y, t * kWide, 0.35F, above); near_row(low, y, t * kWide, 0.45F, below); }
            const auto put = [&](std::uint32_t storey, float d, float billows) {
                float* at = out.field.data() + 4U * ((static_cast<std::size_t>(k) * h * 2U + storey * h + j) * w + i);
                at[0] = std::clamp(d, -kFar, kFar); at[1] = std::clamp(-d / 0.62F, 0.0F, 1.0F); at[2] = std::clamp(billows, 0.0F, 1.0F); at[3] = 0.0F;
            };
            // Swollen by as much as the noise will eat. Flat below, where the air is moist enough.
            put(0U, std::max(to_balls(above, x, 0.35F) - 0.16F, 0.30F - y), 0.30F + 0.55F * (y - 0.4F));
            put(1U, std::min(to_balls(below, x, 0.45F) - 0.12F, y - 1.55F), 0.35F + 0.40F * (y - 2.6F));
            float* at = out.noise.data() + 4U * ((static_cast<std::size_t>(k) * h + j) * w + i);
            at[0] = 0.62F * wisps(u, v, t, 8, 51U) + 0.38F * wisps(u, v, t, 16, 67U);
            at[1] = 0.62F * wisps(u, v, t, 16, 71U) + 0.38F * wisps(u, v, t, 32, 83U);
            at[2] = 1.0F - 0.70F * large(u, v, t) - 0.30F * middle(u, v, t);
            at[3] = 1.0F - 0.62F * middle(u, v, t) - 0.38F * small(u, v, t);
        }
    });
    return out;
}

std::vector<float> make_cloud_sun(const std::vector<float>& field, const std::array<std::array<float, 3>, 2>& toSun, std::uint32_t threads) {
    constexpr std::uint32_t w = kCloudSunAcross, h = kCloudSunHigh, fw = kCloudFieldAcross, fh = kCloudFieldHigh; constexpr float step = 0.24F;
    std::vector<float> out(static_cast<std::size_t>(w) * h * 2U * w * 4U);
    const auto density = [&](std::uint32_t storey, float x, float y, float z) { // between the eight places round it
        const float px = x / kWide * static_cast<float>(fw) - 0.5F, pz = z / kWide * static_cast<float>(fw) - 0.5F, py = std::clamp(y / (0.5F * kWide) * static_cast<float>(fh) - 0.5F, 0.0F, static_cast<float>(fh - 1U));
        const float bx = std::floor(px), by = std::floor(py), bz = std::floor(pz); const auto turn = [](float v) { return static_cast<std::uint32_t>(static_cast<int>(v) & static_cast<int>(kCloudFieldAcross - 1U)); };
        const std::uint32_t i0 = turn(bx), i1 = (i0 + 1U) % fw, k0 = turn(bz), k1 = (k0 + 1U) % fw, j0 = static_cast<std::uint32_t>(by), j1 = std::min(j0 + 1U, fh - 1U);
        const auto at = [&](std::uint32_t i, std::uint32_t j, std::uint32_t k) { return field[4U * ((static_cast<std::size_t>(k) * fh * 2U + storey * fh + j) * fw + i) + 1U]; };
        const auto row = [&](std::uint32_t j, std::uint32_t k) { return std::lerp(at(i0, j, k), at(i1, j, k), px - bx); };
        return std::lerp(std::lerp(row(j0, k0), row(j1, k0), py - by), std::lerp(row(j0, k1), row(j1, k1), py - by), pz - bz);
    };
    in_threads(threads, w, [&](std::uint32_t from, std::uint32_t to) {
        for (std::uint32_t k = from; k < to; ++k) for (std::uint32_t storey = 0; storey < 2U; ++storey) for (std::uint32_t j = 0; j < h; ++j) for (std::uint32_t i = 0; i < w; ++i) {
            const std::array<float, 3>& way = toSun[storey]; float sum = 0.0F;
            float x = (static_cast<float>(i) + 0.5F) / static_cast<float>(w) * kWide, y = (static_cast<float>(j) + 0.5F) / static_cast<float>(h) * 0.5F * kWide, z = (static_cast<float>(k) + 0.5F) / static_cast<float>(w) * kWide;
            for (int n = 0; n < 64 && sum < 3.0F; ++n) { // 15 km; beyond, the next block would only repeat
                x += way[0] * step; y += way[1] * step; z += way[2] * step; if (y > 0.5F * kWide) break;
                sum += step * density(storey, x, y, z);
            }
            out[4U * ((static_cast<std::size_t>(k) * h * 2U + storey * h + j) * w + i)] = sum;
        }
    });
    return out;
}

} // namespace dve::player
