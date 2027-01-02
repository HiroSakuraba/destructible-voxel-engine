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

float wrapped(float v) noexcept { return v - kWide * std::round(v / kWide); }

// Another arrangement for every seed: places well apart from each other, and from the origin, where the scene stands.
struct Site { float x, z, room; };   // `room`: how far it reaches to each side
Dice dice_of(std::uint32_t seed, std::uint32_t salt) noexcept { return Dice{mixed(seed * 0x9E3779B1U + salt)}; }
int whole(Dice& dice, int low, int high) noexcept { return std::min(high, low + static_cast<int>(dice(0.0F, static_cast<float>(high - low + 1)))); }
Site settle(std::vector<Site>& taken, Dice& dice, float room, float open) {
    Site best{0.0F, 0.0F, room}; float most = -1.0e9F;
    for (int n = 0; n < 40; ++n) {
        const float x = dice(-0.5F, 0.5F) * kWide, z = dice(-0.5F, 0.5F) * kWide; float free = 2.0F * (std::sqrt(x * x + z * z) - open - room); // the open place counts twice
        for (const Site& s : taken) { const float dx = wrapped(x - s.x), dz = wrapped(z - s.z); free = std::min(free, std::sqrt(dx * dx + dz * dz) - s.room - room); }
        if (free > most) { most = free; best.x = x; best.z = z; }
    }
    taken.push_back(best); return best;
}

std::vector<Ball> towers(std::uint32_t seed) {
    std::vector<Ball> out; Dice dice{1917U};
    if (seed != 0U) {
        dice = dice_of(seed, 1917U); std::vector<Site> taken; const int large = whole(dice, 2, 4), small = whole(dice, 7, 13);
        for (int i = 0; i < large + small; ++i) {
            const bool tall = i < large; const float w = tall ? dice(3.9F, 5.6F) : dice(1.8F, 4.0F), h = tall ? w * dice(1.45F, 1.75F) : w * dice(0.40F, 0.95F); const Site s = settle(taken, dice, 0.5F * w, 3.6F);
            tower(out, dice, s.x, s.z, w, h);
        }
        return out;
    }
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
std::vector<Ball> sea(std::uint32_t seed) {
    std::vector<Ball> out; Dice dice = seed == 0U ? Dice{733U} : dice_of(seed, 733U); constexpr int across = 13;
    for (int i = 0; i < across; ++i)
        for (int k = 0; k < across; ++k) {
            const float cell = kWide / static_cast<float>(across), r = dice(0.85F, 1.75F);
            out.push_back({(static_cast<float>(i) + dice(0.1F, 0.9F)) * cell, 2.55F - 0.62F * r + dice(-0.35F, 0.35F), (static_cast<float>(k) + dice(0.1F, 0.9F)) * cell, r});
        }
    if (seed != 0U) {
        std::vector<Site> taken; const int many = whole(dice, 3, 9);
        for (int i = 0; i < many; ++i) { const float w = dice(1.7F, 3.8F), h = w * dice(1.65F, 2.0F); const Site s = settle(taken, dice, 0.5F * w, 3.4F); tower(out, dice, s.x, s.z, w, h); }
        return out;
    }
    for (const auto& [x, z, w, h] : std::array<std::array<float, 4>, 7>{{{-3.6F, -8.6F, 3.0F, 5.2F}, {5.4F, -10.6F, 3.6F, 6.6F}, {10.2F, -2.0F, 2.6F, 4.8F}, {-10.4F, 1.2F, 3.4F, 5.8F}, {-4.2F, 9.4F, 2.8F, 4.9F}, {6.4F, 7.4F, 3.2F, 5.5F}, {0.8F, -5.2F, 1.7F, 3.4F}}})
        tower(out, dice, x, z, w, h);
    return out;
}

// What is flat rather than round: seen from above a disc `across` wide to each side (`longer` times that along z), bulging `up` and `down`
struct Lens { float x, y, z, across, up, down, longer; };
float to_lens(const Lens& l, float x, float y, float z) noexcept {
    const float dx = wrapped(x - l.x), dz = wrapped(z - l.z) / l.longer, aside = dx * dx + dz * dz, dy = y - l.y;
    const auto cap = [&](float high, float way) { const float r = (l.across * l.across + high * high) / (2.0F * high), c = way * dy + r - high; return std::sqrt(aside + c * c) - r; };
    return std::max(cap(l.up, 1.0F), cap(l.down, -1.0F)); // inside both of two large balls; never more than it is
}
// Rain that falls out of a cloud and dries up on its way: it trails behind
struct Fall { float x, top, z, bottom, trail, r; };
float to_fall(const Fall& f, float x, float y, float z) noexcept {
    const float dx = wrapped(x - f.x), dy = y - f.top, dz = wrapped(z - f.z), ax = f.trail, ay = f.bottom - f.top;
    const float t = std::clamp((dx * ax + dy * ay) / (ax * ax + ay * ay), 0.0F, 1.0F), ex = dx - ax * t, ey = dy - ay * t;
    return std::sqrt(ex * ex + ey * ey + dz * dz) - f.r;
}

struct Formation { std::vector<Ball> balls; std::vector<Lens> lenses; std::vector<Fall> falls; };

Formation storm(std::uint32_t seed) { // cloud_storms() says where they stand
    Formation out; Dice dice{4211U};
    if (seed != 0U) {
        const auto sites = cloud_storms(seed); dice = dice_of(seed, 4211U); std::vector<Site> taken;
        for (int i = 0; i < 2; ++i) {
            const float x = sites[2U * static_cast<std::size_t>(i)], z = sites[2U * static_cast<std::size_t>(i) + 1U], w = i == 0 ? dice(5.8F, 6.9F) : dice(4.7F, 5.5F), h = w * dice(1.32F, 1.46F);
            tower(out.balls, dice, x, z, w, h); taken.push_back({x, z, 0.85F * w});
            const int beside = whole(dice, 2, 4); const float turn = dice(0.0F, 6.28F);
            for (int k = 0; k < beside; ++k) { // younger ones on its flanks
                const float a = turn + 6.2832F * static_cast<float>(k) / static_cast<float>(beside) + dice(-0.5F, 0.5F), far = w * dice(0.52F, 0.80F), o = w * dice(0.42F, 0.60F);
                tower(out.balls, dice, x + far * std::cos(a), z + far * std::sin(a), o, o * dice(0.9F, 1.5F));
            }
            const float top = h + 0.55F, wide = w * dice(0.92F, 1.08F);
            out.lenses.push_back({x + 0.24F * w, top, z + dice(-0.2F, 0.2F), wide, 0.40F, 0.25F * wide, dice(0.9F, 1.15F)}); out.lenses.push_back({x + dice(-0.5F, 0.5F), 0.83F, z + dice(-0.5F, 0.5F), 0.80F * w, 0.44F, 0.41F, 1.0F});
        }
        const int small = whole(dice, 3, 7);
        for (int i = 0; i < small; ++i) { const float w = dice(2.1F, 3.3F); const Site s = settle(taken, dice, 0.5F * w, 3.4F); tower(out.balls, dice, s.x, s.z, w, w * dice(0.35F, 0.65F)); }
        return out;
    }
    for (const auto& [x, z, w, h] : std::array<std::array<float, 4>, 12>{{{1.0F, -11.5F, 6.6F, 9.0F}, {-2.6F, -10.2F, 3.6F, 5.2F}, {4.4F, -9.7F, 3.2F, 3.8F}, {-4.8F, -11.6F, 2.8F, 2.6F}, {-11.8F, 1.5F, 5.2F, 7.4F}, {-9.4F, 3.6F, 3.0F, 3.9F}, {-10.4F, -1.6F, 2.7F, 2.6F},
             {5.4F, 5.0F, 2.6F, 1.1F}, {-3.4F, 6.8F, 2.9F, 1.4F}, {8.6F, 7.6F, 3.2F, 2.1F}, {7.4F, -2.2F, 2.4F, 0.9F}, {-4.6F, -3.4F, 2.2F, 0.8F}}})
        tower(out.balls, dice, x, z, w, h);
    out.lenses = {{2.6F, 9.55F, -11.4F, 6.8F, 0.42F, 1.7F, 1.0F}, {-10.6F, 7.95F, 1.5F, 5.2F, 0.36F, 1.4F, 1.0F}, // the anvils, blown downwind
                  {0.6F, 0.85F, -11.0F, 5.2F, 0.45F, 0.42F, 1.0F}, {-11.6F, 0.80F, 1.6F, 4.2F, 0.42F, 0.40F, 1.0F}};
    return out;
}
Formation lenses(std::uint32_t seed) {
    if (seed != 0U) {
        Formation out; Dice dice = dice_of(seed, 611U); std::vector<Site> taken; const int stacks = whole(dice, 4, 7);
        for (int i = 0; i < stacks; ++i) {
            float across = i == 0 ? dice(3.0F, 3.6F) : dice(1.7F, 3.1F), y = dice(1.15F, 1.95F); const float longer = dice(1.25F, 1.65F); const Site s = settle(taken, dice, 0.9F * across * longer, 2.6F); float x = s.x;
            for (int plates = i == 0 ? whole(dice, 3, 4) : whole(dice, 1, 4); plates > 0; --plates) {
                const float up = across * dice(0.13F, 0.19F); out.lenses.push_back({x, y, s.z + dice(-0.1F, 0.1F), across, up, dice(0.17F, 0.24F), longer});
                y += up + dice(0.36F, 0.52F); x -= dice(0.1F, 0.3F); across *= dice(0.70F, 0.88F);
            }
        }
        return out;
    }
    return {{}, {{1.4F, 1.30F, -9.4F, 3.5F, 0.30F, 0.17F, 1.4F}, {1.0F, 2.10F, -9.2F, 3.1F, 0.52F, 0.24F, 1.4F}, {0.5F, 2.98F, -9.0F, 2.5F, 0.44F, 0.22F, 1.4F}, {0.1F, 3.76F, -8.9F, 1.6F, 0.30F, 0.18F, 1.4F},
                 {-9.2F, 1.60F, 1.2F, 2.6F, 0.44F, 0.22F, 1.6F}, {-9.7F, 2.50F, 1.2F, 1.9F, 0.34F, 0.18F, 1.6F}, {8.4F, 1.20F, 5.2F, 3.0F, 0.34F, 0.18F, 1.3F}, {8.0F, 2.00F, 5.2F, 2.5F, 0.46F, 0.22F, 1.3F}, {7.7F, 2.82F, 5.2F, 1.7F, 0.32F, 0.18F, 1.3F},
                 {-3.6F, 1.90F, 8.8F, 2.3F, 0.42F, 0.20F, 1.4F}, {10.6F, 1.80F, -5.6F, 1.8F, 0.34F, 0.18F, 1.5F}}, {}};
}
Formation banks(std::uint32_t seed) { // the ground lies at 0, the banks at 2.6
    Formation out; Dice dice{877U};
    std::vector<std::array<float, 3>> all{{-0.8F, -6.8F, 3.3F}, {-9.2F, -1.2F, 2.8F}, {6.6F, 4.6F, 3.0F}, {-3.8F, 9.0F, 2.6F}, {9.4F, -8.2F, 2.5F}, {7.6F, 11.0F, 1.8F}};
    if (seed != 0U) {
        dice = dice_of(seed, 877U); all.clear(); std::vector<Site> taken; const int many = whole(dice, 4, 8);
        for (int i = 0; i < many; ++i) { const float a = i == 0 ? dice(2.9F, 3.5F) : dice(1.6F, 3.1F); const Site s = settle(taken, dice, a, 2.4F); all.push_back({s.x, s.z, a}); }
    }
    for (const auto& [x, z, a] : all) {
        out.lenses.push_back({x, 2.72F, z, a, 0.42F, 0.22F, 1.25F});
        std::vector<Ball> heaps; const int many = 3 + static_cast<int>(a);
        for (int i = 0; i < many; ++i) tower(heaps, dice, x + dice(-0.55F, 0.55F) * a, z + dice(-0.6F, 0.6F) * a, a * dice(0.34F, 0.52F), dice(0.55F, 0.95F));
        for (Ball& b : heaps) { b.y += 2.62F; out.balls.push_back(b); }
        for (int i = 0; i < many; ++i) { const float r = dice(0.24F, 0.46F); out.falls.push_back({x + dice(-0.55F, 0.55F) * a, 2.62F, z + dice(-0.55F, 0.55F) * a, dice(1.0F, 1.75F), dice(-1.1F, -0.6F), r}); }
    }
    return out;
}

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

std::vector<float> make_cloud_field(CloudFormation formation, std::uint32_t threads, std::uint32_t seed) {
    constexpr std::uint32_t w = kCloudFieldAcross, h = kCloudFieldHigh;
    std::vector<float> out(static_cast<std::size_t>(w) * h * w * 4U);
    Formation made;
    switch (formation) {
        case CloudFormation::Towers: made.balls = towers(seed); break;
        case CloudFormation::Sea: made.balls = sea(seed); break;
        case CloudFormation::Storm: made = storm(seed); break;
        case CloudFormation::Lenses: made = lenses(seed); break;
        case CloudFormation::Banks: made = banks(seed); break;
    }
    const float soft = formation == CloudFormation::Sea ? 0.45F : formation == CloudFormation::Banks ? 0.25F : 0.35F;
    in_threads(threads, w, [&](std::uint32_t from, std::uint32_t to) {
        std::vector<Near> row;
        for (std::uint32_t k = from; k < to; ++k) for (std::uint32_t j = 0; j < h; ++j) for (std::uint32_t i = 0; i < w; ++i) {
            const float x = (static_cast<float>(i) + 0.5F) / static_cast<float>(w) * kWide, y = (static_cast<float>(j) + 0.5F) / static_cast<float>(h) * 0.5F * kWide, z = (static_cast<float>(k) + 0.5F) / static_cast<float>(w) * kWide;
            if (i == 0U) near_row(made.balls, y, z, soft, row);
            const float round = to_balls(row, x, soft); float flat = kFar, rain = kFar;
            for (const Lens& l : made.lenses) flat = std::min(flat, to_lens(l, x, y, z));
            for (const Fall& f : made.falls) rain = std::min(rain, to_fall(f, x, y, z));
            // Swollen by as much as the noise will eat. Flat below, where the air is moist enough.
            float d = kFar, billows = 0.5F, thick = 1.0F;
            switch (formation) {
                case CloudFormation::Towers: d = std::max(round - 0.16F, 0.30F - y); billows = 0.30F + 0.55F * (y - 0.4F); break;
                case CloudFormation::Sea: d = std::min(round - 0.12F, y - 1.55F); billows = 0.35F + 0.40F * (y - 2.6F); break;
                case CloudFormation::Storm: d = std::max(std::min(round - 0.16F, flat - 0.10F), 0.30F - y); billows = flat - 0.10F < round - 0.16F ? 0.12F : 0.30F + 0.55F * (y - 0.4F); break; // anvils are ice, and drawn out
                case CloudFormation::Lenses: d = flat - 0.07F; billows = 0.0F; break;
                case CloudFormation::Banks: {
                    const float bank = std::max(std::min(round - 0.10F, flat - 0.10F), 2.45F - y); d = std::min(bank, rain);
                    if (rain < bank) { billows = 0.0F; thick = 0.40F * std::clamp((y - 0.7F) / 1.2F, 0.05F, 1.0F); } else billows = 0.25F + 0.8F * (y - 2.6F); // the streaks dry up on their way down
                    break;
                }
            }
            float* at = out.data() + 4U * ((static_cast<std::size_t>(k) * h + j) * w + i);
            at[0] = std::clamp(d, -kFar, kFar); at[1] = std::clamp(-d / 0.62F, 0.0F, 1.0F) * thick; at[2] = std::clamp(billows, 0.0F, 1.0F);
        }
    });
    return out;
}

std::array<float, 4> cloud_storms(std::uint32_t seed) noexcept {
    if (seed == 0U) return {1.0F, -11.5F, -11.8F, 1.5F};
    // Sequenced one call at a time: raysynapse_atmosphere.slang mirrors this
    // exact dice order to place the same storms without a constant slot.
    Dice dice = dice_of(seed, 97U);
    const float a = dice(0.0F, 6.2832F);
    const float side = dice() < 0.5F ? -1.0F : 1.0F;
    const float b = a + side * dice(1.45F, 2.1F); // not opposite: there the block would bring them together
    const float far = dice(10.6F, 11.6F), other = dice(10.4F, 11.8F);
    return {far * std::cos(a), far * std::sin(a), other * std::cos(b), other * std::sin(b)};
}

std::vector<float> make_cloud_noise(std::uint32_t threads) {
    constexpr std::uint32_t w = kCloudFieldAcross, h = kCloudFieldHigh;
    std::vector<float> out(static_cast<std::size_t>(w) * h * w * 4U);
    const Heads large(8, 11U), middle(16, 23U), small(32, 37U);
    in_threads(threads, w, [&](std::uint32_t from, std::uint32_t to) {
        for (std::uint32_t k = from; k < to; ++k) for (std::uint32_t j = 0; j < h; ++j) for (std::uint32_t i = 0; i < w; ++i) {
            const float u = (static_cast<float>(i) + 0.5F) / static_cast<float>(w), v = (static_cast<float>(j) + 0.5F) / static_cast<float>(h), t = (static_cast<float>(k) + 0.5F) / static_cast<float>(w);
            float* at = out.data() + 4U * ((static_cast<std::size_t>(k) * h + j) * w + i);
            at[0] = 0.62F * wisps(u, v, t, 8, 51U) + 0.38F * wisps(u, v, t, 16, 67U);
            at[1] = 0.62F * wisps(u, v, t, 16, 71U) + 0.38F * wisps(u, v, t, 32, 83U);
            at[2] = 1.0F - 0.70F * large(u, v, t) - 0.30F * middle(u, v, t);
            at[3] = 1.0F - 0.62F * middle(u, v, t) - 0.38F * small(u, v, t);
        }
    });
    return out;
}

std::vector<float> make_cloud_sun(const std::vector<float>& field, const std::array<float, 3>& toSun, std::uint32_t threads) {
    constexpr std::uint32_t w = kCloudSunAcross, h = kCloudSunHigh, fw = kCloudFieldAcross, fh = kCloudFieldHigh; constexpr float step = 0.24F;
    std::vector<float> out(static_cast<std::size_t>(w) * h * w * 4U);
    const auto density = [&](float x, float y, float z) { // between the eight places round it
        const float px = x / kWide * static_cast<float>(fw) - 0.5F, pz = z / kWide * static_cast<float>(fw) - 0.5F, py = std::clamp(y / (0.5F * kWide) * static_cast<float>(fh) - 0.5F, 0.0F, static_cast<float>(fh - 1U));
        const float bx = std::floor(px), by = std::floor(py), bz = std::floor(pz); const auto turn = [](float v) { return static_cast<std::uint32_t>(static_cast<int>(v) & static_cast<int>(kCloudFieldAcross - 1U)); };
        const std::uint32_t i0 = turn(bx), i1 = (i0 + 1U) % fw, k0 = turn(bz), k1 = (k0 + 1U) % fw, j0 = static_cast<std::uint32_t>(by), j1 = std::min(j0 + 1U, fh - 1U);
        const auto at = [&](std::uint32_t i, std::uint32_t j, std::uint32_t k) { return field[4U * ((static_cast<std::size_t>(k) * fh + j) * fw + i) + 1U]; };
        const auto row = [&](std::uint32_t j, std::uint32_t k) { return std::lerp(at(i0, j, k), at(i1, j, k), px - bx); };
        return std::lerp(std::lerp(row(j0, k0), row(j1, k0), py - by), std::lerp(row(j0, k1), row(j1, k1), py - by), pz - bz);
    };
    in_threads(threads, w, [&](std::uint32_t from, std::uint32_t to) {
        for (std::uint32_t k = from; k < to; ++k) for (std::uint32_t j = 0; j < h; ++j) for (std::uint32_t i = 0; i < w; ++i) {
            float sum = 0.0F;
            float x = (static_cast<float>(i) + 0.5F) / static_cast<float>(w) * kWide, y = (static_cast<float>(j) + 0.5F) / static_cast<float>(h) * 0.5F * kWide, z = (static_cast<float>(k) + 0.5F) / static_cast<float>(w) * kWide;
            for (int n = 0; n < 64 && sum < 3.0F; ++n) { // 15 km; beyond, the next block would only repeat
                x += toSun[0] * step; y += toSun[1] * step; z += toSun[2] * step; if (y > 0.5F * kWide) break;
                sum += step * density(x, y, z);
            }
            out[4U * ((static_cast<std::size_t>(k) * h + j) * w + i)] = sum;
        }
    });
    return out;
}

} // namespace dve::player
