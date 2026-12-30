// Explicit finite differences for Demange et al. (2017) Eq. (1) and (2), with the surface term written as the true
// variation of the surface energy: A^2 grad(phi) + |grad(phi)|^2 A dA/d(grad phi). Stored cells are mirrored where the
// crystal is symmetric: always through the middle plane, and also in x and y while the air is perfectly even.
#include "dve/cryo/snowflake_grow.hpp"
#include "snowflake_planar.hpp"

#include "dve/cryo/snowflake_physics.hpp"
#include "dve/job_system.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <mutex>
#include <numbers>
#include <utility>

namespace dve::cryo {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;

struct Weather {
    float gamma{1.0f}, kinetic{1.0f}, half_l_sat{0.5f}, dt{0.02f}, diffusivity{1.88f}, far{0.7f};
    AnisotropyLut lut{};
};

Weather weather(float temperature, float humidity, float facets) {
    Weather w;
    const float h = std::clamp(humidity, 0.0f, 1.0f);
    const float habit = std::min(static_cast<float>(map_atmosphere_to_phase_field({temperature, 0.4, 0.0}).gamma), 3.0f);
    const bool plate = habit < 1.0f;
    // Plates: the flat faces take up vapour a tenth as readily as the edges (Libbrecht's attachment kinetics), which keeps
    // them thin; a slow diffusion against strong depletion is what splits them into branches.
    w.gamma = plate ? std::max(habit, 0.6f) : habit;
    w.kinetic = plate ? 0.1f + 0.9f * std::clamp((habit - 0.6f) / 0.4f, 0.0f, 1.0f) : habit;
    w.half_l_sat = 0.5f * (plate ? 1.0f + 1.5f * h : h < 0.45f ? 3.0f : 1.0f);
    w.diffusivity = plate ? 0.85f - 0.45f * h : 0.6267f * 3.0f;
    w.far = plate ? 0.62f + 0.16f * h : 0.35f + 0.5f * h;
    const float eps_xy = (plate ? 0.2f : 0.1f) * std::clamp(facets, 0.0f, 1.5f), eps_z = plate ? 0.1f : 0.5f;
    // the explicit step must be short enough for the faster of the two fields
    PhaseFieldParams p{};
    p.gamma = w.gamma;
    p.dx = 0.8;
    p.lambda = w.diffusivity / 0.6267;
    w.dt = std::min(plate ? 0.022f : 0.02f, static_cast<float>(0.6 * p.max_explicit_dt()));
    w.lut = build_anisotropy_lut(eps_xy, eps_z, 96, 64);
    return w;
}

// atan2 good to 0.0002 rad, many times faster than the library's
inline float fast_atan2(float y, float x) noexcept {
    const float ax = std::fabs(x), ay = std::fabs(y), hi = std::max(ax, ay);
    if (hi == 0.0f) return 0.0f;
    const float a = std::min(ax, ay) / hi, s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 0.5f * kPi - r;
    if (x < 0.0f) r = kPi - r;
    return y < 0.0f ? -r : r;
}

struct Surface { float a2, adt, adp; }; // A^2, A dA/dtheta, A dA/dpsi for the direction out of the ice

inline Surface surface(const AnisotropyLut& l, float gx, float gy, float gz, float gxy) noexcept {
    float theta = fast_atan2(-gy, -gx);
    const float psi = fast_atan2(gxy, -gz);
    // six-fold and mirror folds
    constexpr float third = kPi / 3.0f, sixth = kPi / 6.0f;
    theta -= third * std::nearbyint(theta / third);
    const float st = theta < 0.0f ? -1.0f : 1.0f, sp = psi > 0.5f * kPi ? -1.0f : 1.0f;
    const float u = std::min(std::fabs(theta) / sixth, 1.0f) * static_cast<float>(l.width - 1);
    const float v = std::min((sp < 0.0f ? kPi - psi : psi) / (0.5f * kPi), 1.0f) * static_cast<float>(l.height - 1);
    const unsigned x = std::min(static_cast<unsigned>(u), l.width - 2), y = std::min(static_cast<unsigned>(v), l.height - 2);
    const float fx = u - static_cast<float>(x), fy = v - static_cast<float>(y);
    const AnisotropyLutTexel *r0 = l.texels.data() + y * l.width + x, *r1 = r0 + l.width;
    const auto mix = [&](float AnisotropyLutTexel::* m) {
        const float t = r0[0].*m + (r0[1].*m - r0[0].*m) * fx, b = r1[0].*m + (r1[1].*m - r1[0].*m) * fx;
        return t + (b - t) * fy;
    };
    const float a = mix(&AnisotropyLutTexel::a);
    // Around the c axis "which way round" loses its meaning, so the six-fold turning force fades out there.
    const float g2 = gxy * gxy + gz * gz, pole = std::min(1.0f, gxy * gxy / (0.1f * g2 + 1.0e-12f));
    return {a * a, a * st * pole * mix(&AnisotropyLutTexel::da_dtheta), a * sp * mix(&AnisotropyLutTexel::da_dpsi)};
}

std::uint32_t hash(std::uint32_t a, std::uint32_t b, std::uint32_t c) noexcept {
    std::uint32_t h = a * 374761393U + b * 668265263U + c * 2246822519U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    return h ^ (h >> 16U);
}
float unit(std::uint32_t h) noexcept { return static_cast<float>(h & 0xFFFFFFU) / 8388607.5f - 1.0f; }
float value_noise(float x, float y, std::uint32_t seed) noexcept {
    const float fx = std::floor(x), fy = std::floor(y);
    const auto ix = static_cast<std::uint32_t>(static_cast<std::int32_t>(fx)), iy = static_cast<std::uint32_t>(static_cast<std::int32_t>(fy));
    float tx = x - fx, ty = y - fy;
    tx *= tx * (3.0f - 2.0f * tx);
    ty *= ty * (3.0f - 2.0f * ty);
    const float a = unit(hash(ix, iy, seed)), b = unit(hash(ix + 1U, iy, seed)), c = unit(hash(ix, iy + 1U, seed)), d = unit(hash(ix + 1U, iy + 1U, seed));
    return (a + (b - a) * tx) * (1.0f - ty) + (c + (d - c) * tx) * ty;
}

constexpr float dx_ = 0.8f, lambda_ = 3.0f;

class CpuStepper final : public SnowflakeStepper {
public:
    void start(int nx, int ny, int nz, const std::vector<float>& phi, const std::vector<float>& u) override {
        phi_ = next_phi_ = phi;
        u_ = next_u_ = u;
        for (auto* f : {&j_[0], &j_[1], &j_[2], &jz_}) f->assign(static_cast<std::size_t>(nx) * ny * nz, 0.0f);
    }
    void set_surface(const AnisotropyLut& lut) override { lut_ = lut; }
    void set_air(const std::vector<float>& air) override { air_ = air; }
    void run(const SnowflakeStep& s, int steps) override {
        for (int i = 0; i < steps; ++i) step(s);
    }
    void read(std::vector<float>& phi) override { phi = phi_; }

private:
    AnisotropyLut lut_{};
    std::vector<float> phi_, next_phi_, u_, next_u_, jz_, air_;
    std::vector<float> j_[3]; // flux towards east, north east and north west
    JobSystem jobs_{};

    void step(const SnowflakeStep& q) {
        const int nx_ = q.nx, ny_ = q.ny, nz_ = q.nz, x0_ = q.x0, x1_ = q.x1, y0_ = q.y0, y1_ = q.y1, z0_ = q.z0, z1_ = q.z1;
        const float far_ = q.far, diffusivity_ = q.diffusivity;
        const float inv = 1.0f / dx_, q4 = 0.25f * inv;
        const float gamma = q.gamma, kinetic = q.kinetic, l_half = q.half_l_sat, dt = q.dt;
        const int sz = nx_ * ny_;
        constexpr float root3 = 1.7320508f, up = 0.8660254f;
        // The layers are honeycomb lattices: rows dx * up apart, every other one half a cell along. So each cell has six
        // neighbours, 60 degrees apart, and the lattice favours none of the crystal's six arms.
        struct Around { int e, w, ne, nw, se, sw, zm, zp; };
        const auto around = [&](int x, int y, int z) {
            const int p = y & 1, c = (z * ny_ + y) * nx_ + x;
            const auto at = [&](int i, int j) { return (z * ny_ + std::clamp(j, 0, ny_ - 1)) * nx_ + std::clamp(i, 0, nx_ - 1) - c; };
            return Around{at(x + 1, y), at(x - 1, y), at(x + p, y + 1), at(x + p - 1, y + 1), at(x + p, y - 1), at(x + p - 1, y - 1),
                          z > 0 ? -sz : 0, z + 1 < nz_ ? sz : 0};
        };
        // gradient in the layer, from the three pairs of opposite neighbours
        const auto slope = [&](const float* f, const Around& a, float& gx, float& gy) {
            const float d0 = f[a.e] - f[a.w], d1 = f[a.ne] - f[a.sw], d2 = f[a.nw] - f[a.se];
            gx = inv / 3.0f * (d0 + 0.5f * (d1 - d2));
            gy = inv / 3.0f * up * (d1 + d2);
        };
        const auto rows = static_cast<std::size_t>(z1_ - z0_) * (y1_ - y0_);
        const auto row_at = [&](std::size_t row, int& y, int& z) {
            z = z0_ + static_cast<int>(row) / (y1_ - y0_);
            y = y0_ + static_cast<int>(row) % (y1_ - y0_);
        };

        // Surface flux through three of each cell's six sides, and through its top
        jobs_.parallel_for(rows, [&](std::size_t row) {
            int y, z;
            row_at(row, y, z);
            for (int x = x0_; x < x1_; ++x) {
                const std::size_t c = (static_cast<std::size_t>(z) * ny_ + y) * nx_ + x;
                const Around a = around(x, y, z);
                const float* f = phi_.data() + c;
                const auto flux = [&](float gx, float gy, float gz, float& jx, float& jy, float& jz) {
                    const float gxy2 = gx * gx + gy * gy, g2 = gxy2 + gz * gz;
                    jx = jy = jz = 0.0f;
                    if (g2 < 1.0e-8f) return;
                    const float gxy = std::sqrt(gxy2);
                    const Surface s = surface(lut_, gx, gy, gz, gxy);
                    const float over = gxy > 1.0e-6f ? 1.0f / gxy : 0.0f;
                    jx = s.a2 * gx + (-g2 * s.adt * gy * over * over - s.adp * gx * gz * over);
                    jy = s.a2 * gy + (g2 * s.adt * gx * over * over - s.adp * gy * gz * over);
                    jz = s.a2 * gamma * gz + s.adp * gxy;
                };
                // the side towards a neighbour: straight across, and from the two cells that touch both
                const int next[3]{a.e, a.ne, a.nw}, left[3]{a.ne, a.nw, a.w}, right[3]{a.se, a.e, a.ne};
                constexpr float ex[3]{1.0f, 0.5f, -0.5f}, ey[3]{0.0f, 0.8660254f, 0.8660254f};
                for (int k = 0; k < 3; ++k) {
                    const int n = next[k];
                    const float along = inv * (f[n] - f[0]), across = inv / root3 * (f[left[k]] - f[right[k]]);
                    const float gz = q4 * (f[a.zp] - f[a.zm] + f[n + a.zp] - f[n + a.zm]);
                    float jx, jy, jz;
                    flux(along * ex[k] - across * ey[k], along * ey[k] + across * ex[k], gz, jx, jy, jz);
                    j_[k][c] = jx * ex[k] + jy * ey[k];
                }
                float gx, gy, tx, ty, jx, jy;
                slope(f, a, gx, gy);
                slope(f + a.zp, a, tx, ty); // the cell above has its neighbours at the same offsets
                flux(0.5f * (gx + tx), 0.5f * (gy + ty), inv * (f[a.zp] - f[0]), jx, jy, jz_[c]);
            }
        });

        jobs_.parallel_for(rows, [&](std::size_t row) {
            int y, z;
            row_at(row, y, z);
            for (int x = x0_; x < x1_; ++x) {
                const std::size_t c = (static_cast<std::size_t>(z) * ny_ + y) * nx_ + x;
                const Around a = around(x, y, z);
                const float* f = phi_.data() + c;
                const float* v = u_.data() + c;
                const float phi = f[0], u = v[0];
                float gx, gy;
                slope(f, a, gx, gy);
                const float gz = 0.5f * inv * (f[a.zp] - f[a.zm]);
                const float gxy2 = gx * gx + gy * gy, g2 = gxy2 + gz * gz;
                float a2 = 1.0f, b = 1.0f;
                if (g2 >= 1.0e-8f) {
                    a2 = surface(lut_, gx, gy, gz, std::sqrt(gxy2)).a2;
                    b = std::sqrt((gxy2 + kinetic * kinetic * gz * gz) / g2);
                }
                const float sides = (j_[0][c] - j_[0][c + a.w]) + (j_[1][c] - j_[1][c + a.sw]) + (j_[2][c] - j_[2][c + a.se]);
                const float in_z = z > 0 ? jz_[c - sz] : 0.0f;
                const float div = inv * (2.0f / 3.0f * sides + gamma * (jz_[c] - in_z));
                const float solid = 1.0f - phi * phi;
                // one face of a falling crystal meets more vapour than the other
                const float face_side = std::clamp((static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(nz_)) / 3.0f, -1.0f, 1.0f);
                const float supply = air_[static_cast<std::size_t>(y) * nx_ + x] * (1.0f - 0.5f * q.lean * (1.0f - face_side));
                const float rate = (phi * solid + lambda_ * b * solid * solid * u * supply + div) / a2;
                next_phi_[c] = std::clamp(phi + dt * rate, -1.0f, 1.0f);
                const auto face = [&](int off) { return std::max(0.0f, 1.0f - 0.5f * (phi + f[off])) * (v[off] - u); };
                const float spread = inv * inv * (2.0f / 3.0f * (face(a.e) + face(a.w) + face(a.ne) + face(a.nw) + face(a.se) + face(a.sw)) +
                                                  gamma * gamma * (face(a.zp) + face(a.zm)));
                const float nu = u + dt * (diffusivity_ * spread - l_half * (next_phi_[c] - phi) / dt);
                const bool edge = x == 0 || y == 0 || z == 0 || x + 1 == nx_ || y + 1 == ny_ || z + 1 == nz_;
                next_u_[c] = edge ? far_ : nu;
            }
        });

        // only the box was worked out: copy it back
        jobs_.parallel_for(rows, [&](std::size_t row) {
            int y, z;
            row_at(row, y, z);
            const std::size_t from = (static_cast<std::size_t>(z) * ny_ + y) * nx_ + x0_, count = static_cast<std::size_t>(x1_ - x0_);
            std::copy_n(next_phi_.data() + from, count, phi_.data() + from);
            std::copy_n(next_u_.data() + from, count, u_.data() + from);
        });
    }
};

std::mutex g_factory_mutex;
std::function<std::unique_ptr<SnowflakeStepper>()> g_factory;

class Grower {
public:
    explicit Grower(const SnowflakeDials& d) : dials_(d), now_(weather(d.temperature_c, d.humidity, d.facets)) {
        const bool later = d.change_at > 0.0f && d.change_at < 1.0f;
        if (later) next_ = weather(d.later_temperature_c, d.later_humidity, d.facets);
        const bool column = now_.gamma >= 1.0f || (later && next_.gamma >= 1.0f);
        const bool plate = now_.gamma < 1.0f || (later && next_.gamma < 1.0f);
        const int across = std::clamp(d.detail, 64, 400) & ~1;
        const int wide = plate ? across : (across * 5 / 8) & ~1;
        nx_ = wide;
        ny_ = (static_cast<int>(static_cast<float>(wide) * 1.1547f) + 3) & ~3; // closer rows; a multiple of four keeps the middle on an even one
        nz_ = 2 * (column ? across / 2 : std::max(20, across / 8));
        const std::size_t n = static_cast<std::size_t>(nx_) * ny_ * nz_;
        phi_.assign(n, -1.0f);
        seed_crystal();
    }

    SnowflakeField run(SnowflakeStepper& stepper, int stages = 0, const std::function<void(const SnowflakeField&, int)>& stage = {}) {
        const float reach = 0.5f * static_cast<float>(nx_) * dx_ - 14.0f * dx_;
        const float tall = 0.5f * static_cast<float>(nz_) * dx_ - 8.0f * dx_;
        const float target = std::clamp(dials_.growth, 0.05f, 1.0f);
        const int batch = stages > 0 ? 32 : 128; // finer steps when the growth is being filmed
        int shown = 0;
        float first = 0.0f;
        float time = 0.0f, stalled_at = 0.0f;
        bool changed = dials_.change_at <= 0.0f || dials_.change_at >= 1.0f;
        int steps = 0, epoch = 0;
        stepper.start(nx_, ny_, nz_, phi_, std::vector<float>(phi_.size(), now_.far));
        stepper.set_surface(now_.lut);
        stepper.set_air(air_);
        measure();
        born_.assign(static_cast<std::size_t>(nx_) * ny_, -1.0f);
        record(0.0f);
        first = std::max(radius_ / reach, half_height_ / tall);
        const auto show = [&](float done, int step_count, float when) {
            while (shown < stages - 1 && done >= first + (target - first) * static_cast<float>(shown) / static_cast<float>(stages - 1)) stage(snapshot(step_count, when), shown++);
        };
        for (; steps < 96000; steps += batch) {
            const float done = std::max(radius_ / reach, half_height_ / tall);
            show(done, steps, time);
            if (done >= target) break;
            if (!changed && done >= dials_.change_at * target) {
                now_ = std::move(next_);
                stepper.set_surface(now_.lut);
                changed = true;
            }
            if (steps % (128 * 40) == 0) {
                if (steps > 0 && radius_ + half_height_ <= stalled_at) break; // too dry to grow any further
                stalled_at = radius_ + half_height_;
            }
            if (const int e = static_cast<int>(time / 3.0f); e != epoch) {
                epoch = e;
                weather_noise(epoch);
                stepper.set_air(air_);
            }
            stepper.run({nx_, ny_, nz_, x0_, x1_, y0_, y1_, z0_, z1_, now_.gamma, now_.kinetic, now_.half_l_sat, now_.dt, now_.diffusivity, now_.far, std::clamp(dials_.lean, 0.0f, 0.9f)}, batch);
            time += now_.dt * batch;
            stepper.read(phi_);
            measure();
            record(time);
        }
        measure();
        const SnowflakeField out = snapshot(steps, time);
        while (shown < stages) stage(out, shown++); // a crystal that stopped early holds still
        return out;
    }

    SnowflakeField snapshot(int steps, float time) const {
        SnowflakeField out;
        out.dx = dx_;
        out.radius = radius_;
        out.half_height = half_height_;
        out.steps = steps;
        out.time = time;
        // back to square cells, which is what everything that uses the crystal reads
        out.nx = out.ny = nx_;
        out.nz = nz_;
        out.phi.resize(static_cast<std::size_t>(out.nx) * out.ny * out.nz);
        out.born.resize(static_cast<std::size_t>(out.nx) * out.ny);
        for (int y = 0; y < out.ny; ++y)
            for (int x = 0; x < out.nx; ++x) {
                const float wx = (static_cast<float>(x) + 0.5f - 0.5f * static_cast<float>(out.nx)) * dx_;
                const float wy = (static_cast<float>(y) + 0.5f - 0.5f * static_cast<float>(out.ny)) * dx_;
                const float row = std::clamp(wy / (dx_ * 0.8660254f) + static_cast<float>(ny_ / 2), 0.0f, static_cast<float>(ny_ - 1) - 0.001f);
                const int j0 = static_cast<int>(row);
                const float ty = row - static_cast<float>(j0);
                int at[2], to[2];
                float tx[2];
                for (int r = 0; r < 2; ++r) {
                    const int jj = j0 + r;
                    const float col = std::clamp(wx / dx_ + static_cast<float>(nx_ / 2) - 0.5f * static_cast<float>(jj & 1), 0.0f, static_cast<float>(nx_ - 1) - 0.001f);
                    at[r] = static_cast<int>(col);
                    tx[r] = col - static_cast<float>(at[r]);
                    to[r] = jj;
                }
                for (int z = 0; z < nz_; ++z) {
                    const auto along = [&](int r) { return phi_[index(at[r], to[r], z)] * (1.0f - tx[r]) + phi_[index(at[r] + 1, to[r], z)] * tx[r]; };
                    out.phi[(static_cast<std::size_t>(z) * out.ny + y) * out.nx + x] = along(0) * (1.0f - ty) + along(1) * ty;
                }
                const int r = ty < 0.5f ? 0 : 1;
                out.born[static_cast<std::size_t>(y) * out.nx + x] = born_[static_cast<std::size_t>(to[r]) * nx_ + at[r] + (tx[r] < 0.5f ? 0 : 1)];
            }
        return out;
    }

private:
    SnowflakeDials dials_;
    Weather now_, next_{};
    int nx_{0}, ny_{0}, nz_{0};
        std::vector<float> phi_, air_, born_;

    void record(float time) {
        for (int y = 0; y < ny_; ++y)
            for (int x = 0; x < nx_; ++x)
                if (float& when = born_[static_cast<std::size_t>(y) * nx_ + x]; when < 0.0f && phi_[index(x, y, nz_ / 2)] > 0.0f) when = time;
    }
    float radius_{0.0f}, half_height_{0.0f};
    int x0_{0}, x1_{0}, y0_{0}, y1_{0}, z0_{0}, z1_{0}; // the box that is worked on: the crystal and the air it feeds from
    std::size_t index(int x, int y, int z) const noexcept { return (static_cast<std::size_t>(z) * ny_ + y) * nx_ + x; }
    // where a lattice point lies, W0 from the middle of the crystal
    float px(int x, int y) const noexcept { return (static_cast<float>(x - nx_ / 2) + 0.5f * static_cast<float>(y & 1)) * dx_; }
    float py(int y) const noexcept { return static_cast<float>(y - ny_ / 2) * dx_ * 0.8660254f; }

    void seed_crystal() {
        const float r = 6.0f * dx_, h = 2.0f * dx_, rough = std::clamp(dials_.imperfections, 0.0f, 1.0f);
        for (int z = 0; z < nz_; ++z)
            for (int y = 0; y < ny_; ++y)
                for (int x = 0; x < nx_; ++x) {
                    const float a = px(x, y), b = py(y), c = (static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(nz_)) * dx_;
                    // a little hexagonal prism, its corners along +x
                    const float hex = std::max({std::fabs(b), std::fabs(0.8660254f * a + 0.5f * b), std::fabs(0.8660254f * a - 0.5f * b)});
                    float d = std::max(hex - r, std::fabs(c) - h);
                    if (rough > 0.0f && std::fabs(d) < 3.0f) d += 1.2f * rough * value_noise(a * 0.35f, b * 0.35f, dials_.seed * 7U + 3U);
                    phi_[index(x, y, z)] = -std::tanh(d / 1.4142f);
                }
        radius_ = r;
        half_height_ = h;
        air_.assign(static_cast<std::size_t>(nx_) * ny_, 1.0f);
        weather_noise(0);
    }

    // Uneven air: each of the six arms has its own supply, and small pockets of wetter and drier air drift past
    void weather_noise(int epoch) {
        const float amount = std::clamp(dials_.imperfections, 0.0f, 1.0f);
        const float same = std::clamp(dials_.flutter, 0.0f, 1.0f);
        float arm[6];
        for (std::uint32_t k = 0; k < 6; ++k) arm[k] = unit(hash(k, dials_.seed, 17U));
        const float gust = value_noise(static_cast<float>(epoch) * 0.31f, 0.5f, dials_.seed * 911U);
        for (int y = 0; y < ny_; ++y)
            for (int x = 0; x < nx_; ++x) {
                const float a = px(x, y), b = py(y), r = std::sqrt(a * a + b * b);
                const float turn = fast_atan2(b, a) / (kPi / 3.0f) + 6.0f; // 0 at an arm
                // what every arm meets alike: folded into one half sector
                const float half = std::fabs(turn - std::nearbyint(turn)) * (kPi / 3.0f);
                float air = 1.0f + same * (0.6f * gust + value_noise(r * std::cos(half) / 4.0f, r * std::sin(half) / 4.0f, dials_.seed * 53U + static_cast<std::uint32_t>(epoch)));
                if (amount > 0.0f) {
                    const int k = static_cast<int>(turn);
                    float t = turn - static_cast<float>(k);
                    t = t * t * (3.0f - 2.0f * t);
                    const float side = arm[k % 6] * (1.0f - t) + arm[(k + 1) % 6] * t;
                    air += amount * (0.3f * side + 0.55f * value_noise(a / 7.0f, b / 7.0f, dials_.seed * 131U + static_cast<std::uint32_t>(epoch / 3)));
                }
                air_[static_cast<std::size_t>(y) * nx_ + x] = std::max(0.0f, air);
            }
    }

    void measure() {
        float r2 = 0.0f, h = 0.0f;
        for (int z = 0; z < nz_; ++z)
            for (int y = 0; y < ny_; ++y)
                for (int x = 0; x < nx_; ++x)
                    if (phi_[index(x, y, z)] > 0.0f) {
                        r2 = std::max(r2, px(x, y) * px(x, y) + py(y) * py(y));
                        h = std::max(h, (std::fabs(static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(nz_)) + 0.5f) * dx_);
                    }
        radius_ = std::sqrt(r2);
        half_height_ = h;
        constexpr float margin = 30.0f; // cells of air beyond the crystal that are still worked out
        const int reach = static_cast<int>(radius_ / dx_ + margin);
        const int rows = static_cast<int>((radius_ / dx_ + margin) / 0.8660254f);
        x0_ = std::max(0, nx_ / 2 - reach);
        x1_ = std::min(nx_, nx_ / 2 + reach);
        y0_ = std::max(0, ny_ / 2 - rows);
        y1_ = std::min(ny_, ny_ / 2 + rows);
        const int tall = static_cast<int>(half_height_ / dx_ + margin);
        z0_ = std::max(0, nz_ / 2 - tall);
        z1_ = std::min(nz_, nz_ / 2 + tall);
    }

};

} // namespace

float SnowflakeField::sample(float x, float y, float z) const noexcept {
    const float fx = x / dx + 0.5f * static_cast<float>(nx) - 0.5f, fy = y / dx + 0.5f * static_cast<float>(ny) - 0.5f;
    const float fz = z / dx + 0.5f * static_cast<float>(nz) - 0.5f;
    if (!(fx >= 0.0f) || !(fy >= 0.0f) || !(fz >= 0.0f) || fx > static_cast<float>(nx - 1) || fy > static_cast<float>(ny - 1) || fz > static_cast<float>(nz - 1)) return -1.0f;
    const int ix = std::min(static_cast<int>(fx), nx - 2), iy = std::min(static_cast<int>(fy), ny - 2), iz = std::min(static_cast<int>(fz), nz - 2);
    const float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy), tz = fz - static_cast<float>(iz);
    const auto plane = [&](int k) {
        return (at(ix, iy, k) * (1.0f - tx) + at(ix + 1, iy, k) * tx) * (1.0f - ty) + (at(ix, iy + 1, k) * (1.0f - tx) + at(ix + 1, iy + 1, k) * tx) * ty;
    };
    return plane(iz) * (1.0f - tz) + plane(iz + 1) * tz;
}

namespace {
// Cloud droplets caught on the way down: each freezes where it hits, as a bead.
void add_rime(SnowflakeField& f, float amount, std::uint32_t seed) {
    std::vector<std::array<int, 3>> skin;
    for (int y = 0; y < f.ny; ++y)
        for (int x = 0; x < f.nx; ++x)
            for (int z = f.nz - 1; z >= 0; --z)
                if (f.at(x, y, z) > 0.0f) {
                    skin.push_back({x, y, z});
                    break;
                }
    if (skin.empty()) return;
    std::uint32_t state = seed * 2654435761U + 17U;
    const auto next = [&] { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return static_cast<float>(state >> 8) / 16777216.0f; };
    const int beads = static_cast<int>(std::clamp(amount, 0.0f, 1.0f) * static_cast<float>(skin.size()) / 14.0f);
    for (int k = 0; k < beads; ++k) {
        const auto& c = skin[static_cast<std::size_t>(next() * static_cast<float>(skin.size())) % skin.size()];
        const float r = 1.2f + 2.3f * next() * next();
        const float cz = static_cast<float>(c[2]) + 0.6f * r; // on the upper face
        const int reach = static_cast<int>(r) + 3;
        for (int z = std::max(0, static_cast<int>(cz) - reach); z <= std::min(f.nz - 1, static_cast<int>(cz) + reach); ++z)
            for (int y = std::max(0, c[1] - reach); y <= std::min(f.ny - 1, c[1] + reach); ++y)
                for (int x = std::max(0, c[0] - reach); x <= std::min(f.nx - 1, c[0] + reach); ++x) {
                    const float dx = static_cast<float>(x - c[0]), dy = static_cast<float>(y - c[1]), dz = static_cast<float>(z) - cz;
                    float& v = f.phi[(static_cast<std::size_t>(z) * f.ny + y) * f.nx + x];
                    v = std::max(v, std::tanh((r - std::sqrt(dx * dx + dy * dy + dz * dz)) / 1.4f));
                    if (v > 0.0f) f.half_height = std::max(f.half_height, (std::fabs(static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(f.nz)) + 0.5f) * f.dx);
                }
    }
}
// Two plates on one short stem, as a capped column or a twin grows them: the upper one `size` times as wide and turned
// by `turn_degrees` (30 gives the twelve-armed crystal).
SnowflakeField two_plates(const SnowflakeField& one, float size, float turn_degrees) {
    const float scale = std::clamp(size, 0.2f, 1.0f), turn = turn_degrees * kPi / 180.0f;
    const float cs = std::cos(turn), sn = std::sin(turn);
    const float apart = std::max(0.8f * one.half_height, 2.0f * one.dx); // from the middle to each plate
    SnowflakeField out = one;
    out.nz = one.nz + 2 * (static_cast<int>(apart / one.dx) + 2);
    out.phi.assign(static_cast<std::size_t>(out.nx) * out.ny * out.nz, -1.0f);
    for (int z = 0; z < out.nz; ++z)
        for (int y = 0; y < out.ny; ++y)
            for (int x = 0; x < out.nx; ++x) {
                const float a = (static_cast<float>(x) + 0.5f - 0.5f * static_cast<float>(out.nx)) * out.dx;
                const float b = (static_cast<float>(y) + 0.5f - 0.5f * static_cast<float>(out.ny)) * out.dx;
                const float c = (static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(out.nz)) * out.dx;
                float v = one.sample(a, b, c + apart);
                v = std::max(v, one.sample((cs * a + sn * b) / scale, (cs * b - sn * a) / scale, (c - apart) / scale));
                const float stem = std::max(std::sqrt(a * a + b * b) - 7.0f * out.dx, std::fabs(c) - apart);
                v = std::max(v, std::tanh(-stem / (1.4142f * out.dx)));
                out.phi[(static_cast<std::size_t>(z) * out.ny + y) * out.nx + x] = v;
            }
    out.half_height = apart + one.half_height;
    return out;
}
} // namespace

namespace {
// std::clamp lets NaN through, and a NaN dial would poison phi and reach float-to-int casts: a non-finite
// dial falls back to its default instead.
float finite_or(float v, float fallback) { return std::isfinite(v) ? v : fallback; }
SnowflakeDials sanitized(SnowflakeDials d) {
    const SnowflakeDials def{};
    d.temperature_c = finite_or(d.temperature_c, def.temperature_c);
    d.humidity = finite_or(d.humidity, def.humidity);
    d.growth = finite_or(d.growth, def.growth);
    d.imperfections = finite_or(d.imperfections, def.imperfections);
    d.flutter = finite_or(d.flutter, def.flutter);
    d.lean = finite_or(d.lean, def.lean);
    d.facets = finite_or(d.facets, def.facets);
    d.later_temperature_c = finite_or(d.later_temperature_c, def.later_temperature_c);
    d.later_humidity = finite_or(d.later_humidity, def.later_humidity);
    d.change_at = finite_or(d.change_at, def.change_at);
    return d;
}
} // namespace

SnowflakeField shaped_snowflake(const SnowflakeField& g, float thickness, float ridges, std::uint32_t seed, float rime, float second, float turn_degrees) {
    thickness = finite_or(thickness, 1.0f); ridges = finite_or(ridges, 0.0f);
    rime = finite_or(rime, 0.0f); second = finite_or(second, 0.0f); turn_degrees = finite_or(turn_degrees, 30.0f);
    const float squeeze = std::clamp(thickness, 0.1f, 1.0f), relief = std::clamp(ridges, 0.0f, 1.0f);
    SnowflakeField out = g;
    if (g.half_height <= g.radius && (squeeze < 1.0f || relief > 0.0f)) {
        const std::size_t area = static_cast<std::size_t>(g.nx) * g.ny;
        // when each column froze, smoothed so the terraces have clean edges
        std::vector<float> born(area, 0.0f);
        if (g.born.size() == area) born = g.born;
        for (int pass = 0; pass < 3; ++pass) {
            const std::vector<float> was = born;
            for (int y = 1; y + 1 < g.ny; ++y)
                for (int x = 1; x + 1 < g.nx; ++x) {
                    const std::size_t at = static_cast<std::size_t>(y) * g.nx + x;
                    if (was[at] < 0.0f) continue;
                    float sum = 0.0f, n = 0.0f;
                    for (int j = -1; j <= 1; ++j)
                        for (int i = -1; i <= 1; ++i)
                            if (const float w = was[at + static_cast<std::ptrdiff_t>(j) * g.nx + i]; w >= 0.0f) sum += w, n += 1.0f;
                    born[at] = sum / n;
                }
        }
        std::vector<float> tall(area, squeeze), flat(area, squeeze);
        float most = squeeze;
        for (int y = 0; y < g.ny; ++y)
            for (int x = 0; x < g.nx; ++x) {
                const std::size_t at = static_cast<std::size_t>(y) * g.nx + x;
                const float a = (static_cast<float>(x) + 0.5f - 0.5f * static_cast<float>(g.nx)) * g.dx, b = (static_cast<float>(y) + 0.5f - 0.5f * static_cast<float>(g.ny)) * g.dx;
                const float r = std::sqrt(a * a + b * b);
                const float turn = std::atan2(b, a) / (kPi / 3.0f);
                const float off = r * std::sin(std::fabs(turn - std::nearbyint(turn)) * (kPi / 3.0f)); // from the nearest arm's axis
                // a pair of ribs with a groove between them down each arm, fading towards the tip
                const float fade = 1.0f - 0.6f * r / std::max(g.radius, 1.0f);
                const float rib = std::exp(-(off - 2.6f) * (off - 2.6f) / (2.0f * 1.1f * 1.1f)) * fade;
                // flat terraces with sharp steps, one level for each spell of weather
                float terrace = 0.0f;
                if (born[at] >= 0.0f) {
                    const float when = born[at] / 17.0f;
                    const int spell = static_cast<int>(when);
                    const auto level = [&](int k) { return unit(hash(static_cast<std::uint32_t>(k), 7U, seed * 41U + 5U)); };
                    const float step = std::clamp((when - static_cast<float>(spell) - 0.8f) / 0.2f, 0.0f, 1.0f);
                    terrace = level(spell) * (1.0f - step) + level(spell + 1) * step;
                }
                const float ribbed = g.grown_relief ? 0.6f * terrace : 1.1f * rib + 0.55f * terrace; // what grew is not shaped twice
                tall[at] = squeeze * std::max(0.35f, 1.0f + relief * ribbed);
                // the other face is nearly flat
                flat[at] = squeeze * (1.0f + 0.2f * relief * terrace);
                most = std::max({most, tall[at], flat[at]});
            }
        for (int z = 0; z < g.nz; ++z)
            for (int y = 0; y < g.ny; ++y)
                for (int x = 0; x < g.nx; ++x) {
                    const float c = static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(g.nz);
                    const std::size_t at = static_cast<std::size_t>(y) * g.nx + x;
                    const float from = c / (c > 0.0f ? tall[at] : flat[at]) + 0.5f * static_cast<float>(g.nz) - 0.5f;
                    float v = -1.0f;
                    if (from >= 0.0f && from <= static_cast<float>(g.nz - 1)) {
                        const int k = std::min(static_cast<int>(from), g.nz - 2);
                        const float t = from - static_cast<float>(k);
                        v = g.at(x, y, k) * (1.0f - t) + g.at(x, y, k + 1) * t;
                    }
                    out.phi[(static_cast<std::size_t>(z) * g.ny + y) * g.nx + x] = v;
                }
        out.half_height = g.half_height * most;
    }
    if (second > 0.0f && out.half_height <= out.radius) out = two_plates(out, second, turn_degrees);
    if (rime > 0.0f) add_rime(out, rime, seed);
    return out;
}

std::unique_ptr<SnowflakeStepper> make_cpu_stepper() { return std::make_unique<CpuStepper>(); }

void set_snowflake_stepper_factory(std::function<std::unique_ptr<SnowflakeStepper>()> factory) {
    const std::lock_guard lock(g_factory_mutex);
    g_factory = std::move(factory);
}

SnowflakeField grow_snowflake_in_stages(const SnowflakeDials& asked, int stages, const std::function<void(const SnowflakeField&, int)>& stage) {
    const SnowflakeDials dials = sanitized(asked);
    if (is_planar_snowflake(dials)) return grow_planar_snowflake(dials, stages, stage);
    std::unique_ptr<SnowflakeStepper> stepper;
    {
        const std::lock_guard lock(g_factory_mutex);
        if (g_factory) stepper = g_factory();
    }
    if (!stepper) stepper = make_cpu_stepper();
    return Grower(dials).run(*stepper, stage ? stages : 0, stage);
}

SnowflakeField grow_snowflake(const SnowflakeDials& dials) { return grow_snowflake_in_stages(dials, 0, {}); }

std::shared_ptr<const SnowflakeField> grown_snowflake(const SnowflakeDials& asked) {
    const SnowflakeDials d = sanitized(asked);
    static std::mutex mutex;
    static std::deque<std::pair<SnowflakeDials, std::shared_ptr<const SnowflakeField>>> kept;
    const std::lock_guard lock(mutex);
    for (const auto& [dials, field] : kept)
        if (dials == d) return field;
    auto field = std::make_shared<const SnowflakeField>(grow_snowflake(d));
    kept.emplace_front(d, field);
    if (kept.size() > 6U) kept.pop_back();
    return field;
}

} // namespace dve::cryo
