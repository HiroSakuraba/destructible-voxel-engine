#include "snowflake_planar.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

#include "dve/cryo/snowflake_physics.hpp"

namespace dve::cryo {
namespace {

struct Habit {
    float at;                       // humidity
    float rho, beta, alpha, theta;  // vapour, and the three thresholds of attaching
    float kappa, mu, gamma;         // freezing, and melting of the wet skin and of the ice
};
// From dry to damp. Between two rows every number is mixed.
constexpr Habit kHabits[] = {
    {0.05F, 1.00F, 2.60F, 0.080F, 0.025F, 0.003F, 0.070F, 0.00005F},  // plain plate
    {0.25F, 0.70F, 2.20F, 0.150F, 0.030F, 0.050F, 0.020F, 0.00001F},  // sectored plate
    {0.45F, 0.36F, 1.09F, 0.010F, 0.0745F, 0.0001F, 0.140F, 0.00001F}, // thin arms ending in plates
    {0.60F, 0.50F, 1.40F, 0.080F, 0.025F, 0.003F, 0.070F, 0.00005F},  // broad branches
    {0.75F, 0.38F, 1.06F, 0.350F, 0.112F, 0.001F, 0.140F, 0.00006F},  // dendrite
    {0.83F, 0.60F, 1.60F, 0.100F, 0.020F, 0.005F, 0.030F, 0.00005F},  // dendrite with leaves
    {0.90F, 0.65F, 1.75F, 0.200F, 0.026F, 0.150F, 0.015F, 0.00001F},  // star with many twigs
    {1.00F, 0.80F, 2.00F, 0.100F, 0.010F, 0.005F, 0.001F, 0.00010F}}; // fern

Habit habit(float temperature, float humidity, float facets) {
    // Branching is at its strongest near -15 C
    const float peak = std::exp(-(temperature + 15.0F) * (temperature + 15.0F) / 32.0F);
    const float h = std::clamp(humidity * (0.6F + 0.4F * peak), 0.0F, 1.0F);
    // The nearest recipe, with a little more or less vapour: mixing two recipes can land where nothing grows.
    std::size_t near = 0;
    for (std::size_t i = 1; i < std::size(kHabits); ++i)
        if (std::fabs(h - kHabits[i].at) < std::fabs(h - kHabits[near].at)) near = i;
    Habit out = kHabits[near];
    out.rho *= 1.0F + 0.5F * (h - out.at);
    out.beta = 1.0F + (out.beta - 1.0F) * std::clamp(facets, 0.0F, 1.5F);
    return out;
}

std::uint32_t mix_bits(std::uint32_t a, std::uint32_t b, std::uint32_t c) noexcept {
    std::uint32_t h = a * 374761393U + b * 668265263U + c * 2246822519U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    return h ^ (h >> 16U);
}
float signed_unit(std::uint32_t h) noexcept { return static_cast<float>(h & 0xFFFFFFU) / 8388607.5F - 1.0F; }
float noise(float x, float y, std::uint32_t seed) noexcept {
    const float fx = std::floor(x), fy = std::floor(y);
    const auto ix = static_cast<std::uint32_t>(static_cast<std::int32_t>(fx)), iy = static_cast<std::uint32_t>(static_cast<std::int32_t>(fy));
    float tx = x - fx, ty = y - fy;
    tx *= tx * (3.0F - 2.0F * tx);
    ty *= ty * (3.0F - 2.0F * ty);
    const auto at = [&](std::uint32_t i, std::uint32_t j) { return signed_unit(mix_bits(i, j, seed)); };
    const float a = at(ix, iy) + (at(ix + 1U, iy) - at(ix, iy)) * tx, b = at(ix, iy + 1U) + (at(ix + 1U, iy + 1U) - at(ix, iy + 1U)) * tx;
    return a + (b - a) * ty;
}

constexpr float kRise = 0.8660254F, kSixth = 1.0471976F;

// The lattice: axial coordinates (q, r); a point lies at (q - r/2, r * kRise) cells from the middle.
class Dish {
public:
    explicit Dish(const SnowflakeDials& d) : dials_(d) {
        across_ = std::clamp(d.detail, 64, 400) & ~1;
        widest_ = 0.5F * static_cast<float>(across_) - 14.0F;
        half_ = static_cast<int>(widest_ * 1.5F) + 8; // a closed dish: what the crystal takes is gone
        side_ = 2 * half_ + 3;
        now_ = habit(d.temperature_c, d.humidity, d.facets);
        const std::size_t n = static_cast<std::size_t>(side_) * side_;
        vapour_.assign(n, 0.0F);
        next_.assign(n, 0.0F);
        closed_.assign(n, 1.0F);
        skin_.assign(n, 0.0F);
        ice_.assign(n, 0.0F);
        born_.assign(n, -1.0F);
        supply_.assign(n, 1.0F);
        touching_.assign(n, 0);
        listed_.assign(n, 0);
        from_.assign(static_cast<std::size_t>(side_), 0);
        to_.assign(static_cast<std::size_t>(side_), 0);
        for (int y = 1; y + 1 < side_; ++y) {
            const int r = y - half_ - 1;
            from_[static_cast<std::size_t>(y)] = std::max(-half_, r - half_) + half_ + 1;
            to_[static_cast<std::size_t>(y)] = std::min(half_, r + half_) + half_ + 2;
            for (int x = from_[static_cast<std::size_t>(y)]; x < to_[static_cast<std::size_t>(y)]; ++x) {
                closed_[index(x, y)] = 0.0F;
                vapour_[index(x, y)] = now_.rho;
            }
        }
        attach(index(half_ + 1, half_ + 1), 1.0F);
    }

    SnowflakeField run(int stages, const std::function<void(const SnowflakeField&, int)>& stage) {
        const float target = std::clamp(dials_.growth, 0.05F, 1.0F) * widest_;
        bool changed = dials_.change_at <= 0.0F || dials_.change_at >= 1.0F;
        int shown = 0, steps = 0;
        float stalled = -1.0F;
        const float first = 3.0F;
        for (; steps < 150000 && radius_ < target; ++steps) {
            if (!changed && radius_ >= dials_.change_at * target) {
                const Habit later = habit(dials_.later_temperature_c, dials_.later_humidity, dials_.facets);
                for (float& v : vapour_) v *= later.rho / now_.rho;
                now_ = later;
                changed = true;
            }
            if (steps % 1000 == 0) {
                for (const std::size_t i : edge_) supply_[i] = supply(i, steps / 1000);
                epoch_ = steps / 1000;
            }
            if (steps % 8000 == 7999) {
                if (radius_ <= stalled) break; // too dry to grow any further
                stalled = radius_;
            }
            while (shown < stages - 1 && radius_ >= first + (target - first) * static_cast<float>(shown) / static_cast<float>(stages - 1)) stage(field(steps), shown++);
            step();
        }
        const SnowflakeField out = field(steps);
        while (shown < stages) stage(out, shown++); // a crystal that stopped early holds still
        return out;
    }

private:
    SnowflakeDials dials_;
    Habit now_{};
    int across_{0}, half_{0}, side_{0}, epoch_{0};
    float widest_{0.0F}, radius_{0.0F};
    std::vector<float> vapour_, next_, closed_, skin_, ice_, born_, supply_;
    std::vector<std::uint8_t> touching_, listed_;
    std::vector<int> from_, to_;
    std::vector<std::size_t> edge_, joining_;

    std::size_t index(int x, int y) const noexcept { return static_cast<std::size_t>(y) * side_ + x; }
    void place(std::size_t i, float& x, float& y) const noexcept {
        const int q = static_cast<int>(i % side_) - half_ - 1, r = static_cast<int>(i / side_) - half_ - 1;
        x = static_cast<float>(q) - 0.5F * static_cast<float>(r);
        y = kRise * static_cast<float>(r);
    }

    // How much vapour reaches one place: the same for all six arms (flutter), or not (imperfections).
    float supply(std::size_t i, int epoch) const {
        const float same = std::clamp(dials_.flutter, 0.0F, 1.0F);
        // Flat crystals are touchy: a few parts in a million tell the arms apart. So up to 0.2 they stay alike.
        const float uneven = std::clamp((dials_.imperfections - 0.2F) / 0.8F, 0.0F, 1.0F);
        float x, y;
        place(i, x, y);
        const float turn = std::atan2(y, x) / kSixth + 6.0F;
        // The shared noise is read at the one of the cell's twelve twins that stands for them all: found in whole
        // numbers, so all six arms meet exactly the same
        int q = static_cast<int>(i % side_) - half_ - 1, r = static_cast<int>(i / side_) - half_ - 1, one = -1 << 30, two = 0;
        for (int k = 0; k < 6; ++k) {
            for (const auto& [a, b] : {std::pair{q, r}, std::pair{q, q - r}})
                if (a > one || (a == one && b > two)) one = a, two = b;
            const int was = q;
            q -= r;
            r = was;
        }
        const float u = static_cast<float>(one) - 0.5F * static_cast<float>(two), v = kRise * static_cast<float>(two);
        float air = 1.0F + same * (0.025F * noise(static_cast<float>(epoch) * 0.6F, 0.5F, dials_.seed * 911U) +
                                   0.012F * noise(u / 7.0F, v / 7.0F, dials_.seed * 53U + static_cast<std::uint32_t>(epoch)));
        if (uneven > 0.0F) {
            const int k = static_cast<int>(turn);
            const float t = turn - static_cast<float>(k), blend = t * t * (3.0F - 2.0F * t);
            const auto arm = [&](int a) { return signed_unit(mix_bits(static_cast<std::uint32_t>(a % 6), dials_.seed, 17U)); };
            air += uneven * uneven * (0.006F * (arm(k) * (1.0F - blend) + arm(k + 1) * blend) + 0.008F * noise(x / 7.0F, y / 7.0F, dials_.seed * 131U + static_cast<std::uint32_t>(epoch / 3)));
        }
        return std::max(air, 0.0F);
    }

    void attach(std::size_t i, float mass) {
        closed_[i] = 1.0F;
        ice_[i] += mass + skin_[i];
        skin_[i] = 0.0F;
        vapour_[i] = next_[i] = 0.0F;
        float x, y;
        place(i, x, y);
        const float r = std::sqrt(x * x + y * y);
        born_[i] = 200.0F * r / widest_; // when it froze, as the size the crystal had
        radius_ = std::max(radius_, r);
        const std::ptrdiff_t s = side_;
        for (const std::ptrdiff_t o : {std::ptrdiff_t{1}, std::ptrdiff_t{-1}, s, -s, s + 1, -s - 1}) {
            const std::size_t n = i + static_cast<std::size_t>(o);
            ++touching_[n];
            if (closed_[n] == 0.0F && !listed_[n]) {
                listed_[n] = 1;
                supply_[n] = supply(n, epoch_);
                edge_.push_back(n);
            }
        }
    }

    void step() {
        const std::ptrdiff_t s = side_;
        // vapour spreads: each cell takes the mean of itself and its six neighbours; ice turns it back
        for (int y = 1; y + 1 < side_; ++y) {
            const std::ptrdiff_t row = static_cast<std::ptrdiff_t>(y) * s;
            const float *d = vapour_.data() + row, *c = closed_.data() + row;
            float* out = next_.data() + row;
            const int from = from_[static_cast<std::size_t>(y)], to = to_[static_cast<std::size_t>(y)];
            for (int x = from; x < to; ++x) {
                const float here = d[x];
                const auto seen = [&](std::ptrdiff_t n) { return d[n] + c[n] * (here - d[n]); };
                const float sum = here + seen(x - 1) + seen(x + 1) + seen(x - s) + seen(x + s) + seen(x + s + 1) + seen(x - s - 1);
                out[x] = sum * (1.0F / 7.0F) * (1.0F - c[x]);
            }
        }
        vapour_.swap(next_);
        // at the edge it freezes, mostly into a wet skin
        for (const std::size_t i : edge_) {
            const float d = vapour_[i] * supply_[i];
            skin_[i] += (1.0F - now_.kappa) * d;
            ice_[i] += now_.kappa * d;
            next_[i] = vapour_[i]; // as it was, for the neighbourhood rule below
            vapour_[i] = 0.0F;
        }
        // and joins the crystal: the more ice around, the sooner
        joining_.clear();
        for (const std::size_t i : edge_) {
            const int k = touching_[i];
            bool joins = k >= 4;
            if (k <= 2)
                joins = skin_[i] >= now_.beta;
            else if (k == 3) {
                joins = skin_[i] >= 1.0F;
                if (!joins && skin_[i] >= now_.alpha) {
                    float around = 0.0F;
                    for (const std::ptrdiff_t o : {std::ptrdiff_t{1}, std::ptrdiff_t{-1}, s, -s, s + 1, -s - 1}) {
                        const std::size_t n = i + static_cast<std::size_t>(o);
                        around += listed_[n] ? next_[n] : vapour_[n];
                    }
                    joins = around < now_.theta;
                }
            }
            if (joins) joining_.push_back(i);
        }
        for (const std::size_t i : joining_) attach(i, 0.0F);
        // some of the skin goes back to vapour
        std::size_t kept = 0;
        for (const std::size_t i : edge_) {
            if (closed_[i] != 0.0F) {
                listed_[i] = 0;
                continue;
            }
            vapour_[i] += now_.mu * skin_[i] + now_.gamma * ice_[i];
            skin_[i] *= 1.0F - now_.mu;
            ice_[i] *= 1.0F - now_.gamma;
            edge_[kept++] = i;
        }
        edge_.resize(kept);
    }

    // The crystal as a solid: its outline, and as thick in each place as the ice that froze there.
    SnowflakeField field(int steps) const {
        SnowflakeField out;
        out.dx = 0.8F;
        out.nx = out.ny = across_;
        out.nz = 2 * std::max(20, across_ / 8);
        out.radius = radius_ * out.dx;
        out.steps = steps;
        out.time = static_cast<float>(steps);
        const std::size_t area = static_cast<std::size_t>(across_) * across_;
        std::vector<float> in(area, 0.0F), mass(area, 0.0F);
        out.born.assign(area, -1.0F);
        double total = 0.0;
        std::size_t cells = 0;
        for (int y = 0; y < across_; ++y)
            for (int x = 0; x < across_; ++x) {
                const float wx = static_cast<float>(x) + 0.5F - 0.5F * static_cast<float>(across_), wy = static_cast<float>(y) + 0.5F - 0.5F * static_cast<float>(across_);
                const float r = std::clamp(wy / kRise + static_cast<float>(half_ + 1), 1.0F, static_cast<float>(side_) - 2.001F);
                const float q = std::clamp(wx + 0.5F * wy / kRise + static_cast<float>(half_ + 1), 1.0F, static_cast<float>(side_) - 2.001F);
                const int i = static_cast<int>(q), j = static_cast<int>(r);
                const float tq = q - static_cast<float>(i), tr = r - static_cast<float>(j);
                const std::size_t at = static_cast<std::size_t>(y) * across_ + x;
                float solid = 0.0F, m = 0.0F, when = 0.0F;
                for (int c = 0; c < 4; ++c) {
                    const std::size_t n = index(i + (c & 1), j + (c >> 1));
                    const float w = ((c & 1) ? tq : 1.0F - tq) * ((c >> 1) ? tr : 1.0F - tr);
                    if (born_[n] < 0.0F) continue;
                    solid += w;
                    m += w * ice_[n];
                    when += w * born_[n];
                }
                in[at] = solid;
                if (solid > 0.0F) {
                    mass[at] = m / solid;
                    out.born[at] = when / solid;
                }
                if (solid >= 0.5F) total += mass[at], ++cells;
            }
        const float mean = cells ? static_cast<float>(total / static_cast<double>(cells)) : 1.0F;
        // cells from each cell to the outline, inside and outside
        const auto distance = [&](bool inside) {
            std::vector<float> d(area, 1.0e6F);
            for (std::size_t i = 0; i < area; ++i)
                if ((in[i] >= 0.5F) != inside) d[i] = 0.0F;
            const auto near = [&](int x, int y, int ox, int oy, float step) {
                const int a = x + ox, b = y + oy;
                if (a < 0 || b < 0 || a >= across_ || b >= across_) return;
                float& here = d[static_cast<std::size_t>(y) * across_ + x];
                here = std::min(here, d[static_cast<std::size_t>(b) * across_ + a] + step);
            };
            for (int y = 0; y < across_; ++y)
                for (int x = 0; x < across_; ++x) near(x, y, -1, 0, 1.0F), near(x, y, 0, -1, 1.0F), near(x, y, -1, -1, 1.414F), near(x, y, 1, -1, 1.414F);
            for (int y = across_ - 1; y >= 0; --y)
                for (int x = across_ - 1; x >= 0; --x) near(x, y, 1, 0, 1.0F), near(x, y, 0, 1, 1.0F), near(x, y, 1, 1, 1.414F), near(x, y, -1, 1, 1.414F);
            return d;
        };
        const std::vector<float> inward = distance(true), outward = distance(false);
        const float usual = std::max(3.0F, 0.02F * static_cast<float>(across_));
        const float under = 1.0F - 0.5F * std::clamp(dials_.lean, 0.0F, 0.9F); // the face that met less vapour
        out.phi.assign(area * static_cast<std::size_t>(out.nz), -1.0F);
        for (std::size_t at = 0; at < area; ++at) {
            const float edge = in[at] >= 0.5F ? inward[at] - 1.0F + in[at] : -(outward[at] - in[at]);
            const float thick = usual * std::clamp(mass[at] / mean, 0.4F, 1.9F);
            if (edge <= -4.0F) continue;
            for (int z = 0; z < out.nz; ++z) {
                const float c = static_cast<float>(z) + 0.5F - 0.5F * static_cast<float>(out.nz);
                const float high = std::min(c > 0.0F ? thick : thick * under, 0.8F + 1.1F * std::max(edge, 0.0F));
                const float d = std::min(high - std::fabs(c), edge);
                const float v = std::tanh(d * out.dx / 1.4142F);
                out.phi[static_cast<std::size_t>(z) * area + at] = v;
                if (v > 0.0F) out.half_height = std::max(out.half_height, (std::fabs(c) + 0.5F) * out.dx);
            }
        }
        out.grown_relief = true;
        return out;
    }
};

} // namespace

bool is_planar_snowflake(const SnowflakeDials& d) {
    const auto flat = [](float temperature) { return map_atmosphere_to_phase_field({temperature, 0.4, 0.0}).gamma < 1.0; };
    const bool later = d.change_at > 0.0F && d.change_at < 1.0F;
    return flat(d.temperature_c) && (!later || flat(d.later_temperature_c));
}

SnowflakeField grow_planar_snowflake(const SnowflakeDials& dials, int stages, const std::function<void(const SnowflakeField&, int)>& stage) {
    return Dish(dials).run(stage ? stages : 0, stage);
}

} // namespace dve::cryo
