#include "dve/caustic_lens.hpp"

#include <algorithm>
#include <cstddef>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Two steps. First, where should the light of each place of the plate go? Of all ways to turn an even patch of light into the
// picture the one that moves it least is the gradient of a potential, which is what a smooth surface needs: optimal transport,
// solved with the back-and-forth method of Jacobs and Leger (2020) and then made smooth with the equation of Monge and Ampere.
// Second, which face sends it there? Snell's law gives the normal at each place, and a height that fits all of them best. Rays
// are then sent through the plate, and what is still wrong with the picture is corrected in the first step.
namespace dve {
namespace {
constexpr float kPi = 3.14159265F;
Float3 operator+(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 operator-(Float3 a, Float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 operator*(Float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 cross(Float3 a, Float3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Float3 unit(Float3 a) { const float l = std::sqrt(dot(a, a)); return l > 0.0F ? a * (1.0F / l) : a; }
bool set_error(std::string* error, std::string text) { if (error != nullptr) *error = std::move(text); return false; }

// Helpers that stay for a whole solve. The caller works too and waits only for helpers that have begun, so on a busy computer
// nothing stands still until a thread gets its turn.
class Team {
public:
    explicit Team(int helpers) { for (int i = 0; i < helpers; ++i) threads_.emplace_back([this] { help(); }); }
    ~Team() { { const std::scoped_lock lock(guard_); stop_ = true; } wake_.notify_all(); for (std::thread& t : threads_) t.join(); }
    Team(const Team&) = delete; Team& operator=(const Team&) = delete;
    void run(int n, const std::function<void(int)>& f) {
        { const std::scoped_lock lock(guard_); job_ = &f; n_ = n; lot_ = std::max(1, n / 64); next_ = 0; ++number_; }
        wake_.notify_all(); work(f);
        std::unique_lock lock(guard_); job_ = nullptr; done_.wait(lock, [this] { return busy_ == 0; });
    }
private:
    void work(const std::function<void(int)>& f) { for (int y; (y = next_.fetch_add(lot_)) < n_;) for (int k = y; k < std::min(y + lot_, n_); ++k) f(k); }
    void help() {
        std::uint64_t seen = 0; std::unique_lock lock(guard_);
        for (;;) {
            wake_.wait(lock, [&] { return stop_ || (job_ != nullptr && number_ != seen); }); if (stop_) return;
            seen = number_; ++busy_; const auto* f = job_; lock.unlock(); work(*f); lock.lock(); if (--busy_ == 0) done_.notify_one();
        }
    }
    std::mutex guard_; std::condition_variable wake_, done_; const std::function<void(int)>* job_{}; std::atomic<int> next_{0}; int n_{}, lot_{1}, busy_{}; std::uint64_t number_{}; bool stop_{};
    std::vector<std::thread> threads_;
};
thread_local Team* team = nullptr;
struct Crew { // for as long as it lives, rows() of this thread has helpers
    Crew() { if (team == nullptr) { own = std::make_unique<Team>(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 0, 12)); team = own.get(); } }
    ~Crew() { if (own) team = nullptr; }
    Crew(const Crew&) = delete; Crew& operator=(const Crew&) = delete;
    std::unique_ptr<Team> own;
};
template <class F> void rows(int n, const F& f) {
    if (n < 5 || team == nullptr) { for (int y = 0; y < n; ++y) f(y); return; }
    team->run(n, std::cref(f));
}

void flip(const std::vector<double>& in, std::vector<double>& out, int n) { // rows become columns, 32 at a time
    rows((n + 31) / 32, [&](int b) { const int y1 = std::min((b + 1) * 32, n); for (int k = 0; k < n; k += 32) for (int y = b * 32; y < y1; ++y) for (int x = k; x < std::min(k + 32, n); ++x) out[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)] = in[static_cast<std::size_t>(x) * static_cast<std::size_t>(n) + static_cast<std::size_t>(y)]; });
}

// Poisson's equation on a square of n x n cells with no flow over its border, by cosine transforms
class Poisson {
public:
    explicit Poisson(int n) : n_(n), twiddle_(static_cast<std::size_t>(n)), quarter_(static_cast<std::size_t>(n)), order_(static_cast<std::size_t>(n)) {
        int bits = 0; while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) {
            twiddle_[at(i)] = std::polar(1.0, -2.0 * 3.141592653589793 * i / n); quarter_[at(i)] = std::polar(1.0, -3.141592653589793 * i / (2.0 * n));
            int r = 0; for (int b = 0; b < bits; ++b) if ((i >> b) & 1) r |= 1 << (bits - 1 - b);
            order_[at(i)] = r;
        }
    }
    // f becomes u with laplace(u) = f (cells one apart), its mean 0
    void solve(std::vector<double>& f) const {
        const int n = n_;
        rows(n, [&](int y) { forward(&f[at(y) * at(n)]); });
        turn(f);
        rows(n, [&](int x) {
            double* v = &f[at(x) * at(n)]; forward(v);
            const double cx = 2.0 * std::cos(3.141592653589793 * x / n) - 2.0;
            for (int y = 0; y < n; ++y) { const double e = cx + 2.0 * std::cos(3.141592653589793 * y / n) - 2.0; v[y] = x + y == 0 ? 0.0 : v[y] / e; }
            backward(v);
        });
        turn(f);
        rows(n, [&](int y) { backward(&f[at(y) * at(n)]); });
    }
private:
    static std::size_t at(int i) { return static_cast<std::size_t>(i); }
    void turn(std::vector<double>& f) const { std::vector<double> g(f.size()); flip(f, g, n_); f.swap(g); }
    void fft(std::complex<double>* a, bool back) const {
        const int n = n_;
        for (int i = 0; i < n; ++i) if (order_[at(i)] > i) std::swap(a[i], a[order_[at(i)]]);
        for (int len = 2; len <= n; len *= 2) {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len) for (int k = 0; k < half; ++k) {
                const auto w = back ? std::conj(twiddle_[at(k * step)]) : twiddle_[at(k * step)]; const auto u = a[i + k], v = a[i + k + half] * w; a[i + k] = u + v; a[i + k + half] = u - v;
            }
        }
    }
    void forward(double* v) const { // cosine transform II
        thread_local std::vector<std::complex<double>> a; a.resize(at(n_)); const int n = n_;
        for (int i = 0; i < n / 2; ++i) { a[at(i)] = v[2 * i]; a[at(n - 1 - i)] = v[2 * i + 1]; }
        fft(a.data(), false); for (int i = 0; i < n; ++i) v[i] = (a[at(i)] * quarter_[at(i)]).real();
    }
    void backward(double* v) const {
        thread_local std::vector<std::complex<double>> a; a.resize(at(n_)); const int n = n_;
        for (int i = 0; i < n; ++i) a[at(i)] = std::conj(quarter_[at(i)]) * std::complex<double>(v[i], i == 0 ? 0.0 : -v[n - i]);
        fft(a.data(), true); for (int i = 0; i < n / 2; ++i) { v[2 * i] = a[at(i)].real() / n; v[2 * i + 1] = a[at(n - 1 - i)].real() / n; }
    }
    int n_;
    std::vector<std::complex<double>> twiddle_, quarter_;
    std::vector<int> order_;
};

// All in cells: the square is n wide, cell middles at i + 0.5
struct Transport {
    int n{};
    std::vector<double> from, to;        // both with the mean 1
    std::vector<double> phi, psi;        // place x goes to x - grad phi, place y came from y - grad psi
    [[nodiscard]] std::size_t at(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x); }

    // out(y) = min over x of |x - y|^2 / 2 - in(x), one direction after the other (lower envelope of parabolas)
    void conjugate(const std::vector<double>& in, std::vector<double>& out) const {
        const std::size_t m = static_cast<std::size_t>(n); std::vector<double> middle(in.size());
        const auto line = [&](const double* f, std::size_t stride, double sign, double* g) {
            thread_local std::vector<int> v; thread_local std::vector<double> z, w; v.resize(m); z.resize(m + 1U); w.resize(m); for (int q = 0; q < n; ++q) w[static_cast<std::size_t>(q)] = sign * f[static_cast<std::size_t>(q) * stride];
            int k = 0; v[0] = 0; z[0] = -1e30; z[1] = 1e30;
            for (int q = 1; q < n; ++q) {
                double s; for (;;) { const int p = v[static_cast<std::size_t>(k)]; s = (w[static_cast<std::size_t>(q)] - w[static_cast<std::size_t>(p)] + 0.5 * (static_cast<double>(q) * q - static_cast<double>(p) * p)) / (q - p); if (s > z[static_cast<std::size_t>(k)] || k == 0) break; --k; }
                if (s <= z[static_cast<std::size_t>(k)]) { v[0] = q; z[1] = 1e30; continue; }
                ++k; v[static_cast<std::size_t>(k)] = q; z[static_cast<std::size_t>(k)] = s; z[static_cast<std::size_t>(k) + 1U] = 1e30;
            }
            k = 0; for (int q = 0; q < n; ++q) { while (z[static_cast<std::size_t>(k) + 1U] < q) ++k; const int p = v[static_cast<std::size_t>(k)]; g[q] = 0.5 * static_cast<double>(q - p) * (q - p) + w[static_cast<std::size_t>(p)]; }
        };
        rows(n, [&](int y) { line(&in[at(0, y)], 1U, -1.0, &middle[at(0, y)]); });
        std::vector<double> turned(in.size()), found(in.size()); out.resize(in.size());
        flip(middle, turned, n); rows(n, [&](int x) { line(&turned[at(0, x)], 1U, 1.0, &found[at(0, x)]); }); flip(found, out, n);
    }
    // Slope of a potential at the corner (x, y), 0 .. n, from the four cells round it
    [[nodiscard]] std::array<double, 2> grad(const std::vector<double>& f, int x, int y) const {
        const int x0 = std::max(x - 1, 0), x1 = std::min(x, n - 1), y0 = std::max(y - 1, 0), y1 = std::min(y, n - 1);
        const double a = f[at(x0, y0)], b = f[at(x1, y0)], c = f[at(x0, y1)], d = f[at(x1, y1)];
        return {0.5 * (b - a + d - c), 0.5 * (c - a + d - b)};
    }
    // The mass of `mass` moved by x - grad f
    void push(const std::vector<double>& mass, const std::vector<double>& f, std::vector<double>& out) const {
        const int parts = 16; std::vector<std::vector<double>> sum(static_cast<std::size_t>(parts));
        rows(parts, [&](int part) {
            auto& s = sum[static_cast<std::size_t>(part)]; s.assign(mass.size(), 0.0);
            for (int y = n * part / parts; y < n * (part + 1) / parts; ++y) for (int x = 0; x < n; ++x) {
                const double m = mass[at(x, y)]; if (m <= 0.0) continue;
                const auto g00 = grad(f, x, y), g10 = grad(f, x + 1, y), g01 = grad(f, x, y + 1), g11 = grad(f, x + 1, y + 1);
                const double wide = std::max({std::abs(1.0 + g00[0] - g10[0]) + std::abs(g00[1] - g10[1]), std::abs(1.0 + g01[0] - g11[0]) + std::abs(g01[1] - g11[1]), std::abs(1.0 + g00[1] - g01[1]) + std::abs(g00[0] - g01[0]), std::abs(1.0 + g10[1] - g11[1]) + std::abs(g10[0] - g11[0])});
                const int k = std::clamp(static_cast<int>(std::ceil(wide * 1.5)), 1, 24); const double share = m / (k * k);
                for (int j = 0; j < k; ++j) for (int i = 0; i < k; ++i) {
                    const double u = (i + 0.5) / k, v = (j + 0.5) / k, gx = (g00[0] * (1 - u) + g10[0] * u) * (1 - v) + (g01[0] * (1 - u) + g11[0] * u) * v, gy = (g00[1] * (1 - u) + g10[1] * u) * (1 - v) + (g01[1] * (1 - u) + g11[1] * u) * v;
                    const double px = std::clamp(x + u - gx - 0.5, 0.0, n - 1.0), py = std::clamp(y + v - gy - 0.5, 0.0, n - 1.0); const int ix = std::min(static_cast<int>(px), n - 2), iy = std::min(static_cast<int>(py), n - 2); const double fx = px - ix, fy = py - iy;
                    s[at(ix, iy)] += share * (1 - fx) * (1 - fy); s[at(ix + 1, iy)] += share * fx * (1 - fy); s[at(ix, iy + 1)] += share * (1 - fx) * fy; s[at(ix + 1, iy + 1)] += share * fx * fy;
                }
            }
        });
        out.assign(mass.size(), 0.0); for (const auto& s : sum) for (std::size_t i = 0; i < s.size(); ++i) out[i] += s[i];
    }
    [[nodiscard]] double value() const { double v = 0.0; for (std::size_t i = 0; i < phi.size(); ++i) v += phi[i] * from[i] + psi[i] * to[i]; return v / static_cast<double>(phi.size()); }

    bool solve(int steps, const Poisson& poisson, const std::function<bool(float)>& progress) {
        if (phi.size() != from.size()) { phi.assign(from.size(), 0.0); psi.assign(from.size(), 0.0); }
        double top = 0.0; for (std::size_t i = 0; i < from.size(); ++i) top = std::max({top, from[i], to[i]});
        double sigma = 8.0 / top, best = 0.0; conjugate(phi, psi); conjugate(psi, phi); best = value();
        std::vector<double> moved, residue;
        for (int k = 0; k < steps; ++k) {
            for (int side = 0; side < 2; ++side) {
                auto& mine = side == 0 ? phi : psi; auto& other = side == 0 ? psi : phi; const auto& have = side == 0 ? from : to; const auto& theirs = side == 0 ? to : from;
                push(theirs, other, moved); residue.resize(moved.size()); for (std::size_t i = 0; i < moved.size(); ++i) residue[i] = moved[i] - have[i];
                auto step = residue; poisson.solve(step); double gain = 0.0; for (std::size_t i = 0; i < step.size(); ++i) { gain -= step[i] * -residue[i]; mine[i] += sigma * step[i]; }
                gain = std::abs(gain) / static_cast<double>(step.size());
                conjugate(mine, other); conjugate(other, mine); const double now = value();
                if (now - best > sigma * gain * 0.75) sigma /= 0.95; else if (now - best < sigma * gain * 0.25) sigma *= 0.95;
                best = now;
            }
            if (progress && !progress(static_cast<float>(k + 1) / static_cast<float>(steps))) return false;
        }
        return true;
    }
};

// Coarse squares first: most of the way is found there, for a small part of the work
bool solve_from_coarse(Transport& t, const std::function<bool(float)>& progress) {
    const std::size_t n = static_cast<std::size_t>(t.n);
    if (t.n > 64) {
        Transport c; c.n = t.n / 2; const std::size_t m = n / 2U; c.from.assign(m * m, 0.0); c.to = c.from;
        for (std::size_t y = 0; y < n; ++y) for (std::size_t x = 0; x < n; ++x) { c.from[y / 2U * m + x / 2U] += 0.25 * t.from[y * n + x]; c.to[y / 2U * m + x / 2U] += 0.25 * t.to[y * n + x]; }
        if (!solve_from_coarse(c, {})) return false;
        t.phi.resize(n * n); t.psi.resize(n * n); const Transport& k = c;
        rows(t.n, [&](int y) { for (int x = 0; x < t.n; ++x) for (auto [to, from] : {std::pair{&t.phi, &k.phi}, std::pair{&t.psi, &k.psi}}) {
            const double px = std::clamp(0.5 * x - 0.25, 0.0, k.n - 1.001), py = std::clamp(0.5 * y - 0.25, 0.0, k.n - 1.001); const int ix = static_cast<int>(px), iy = static_cast<int>(py); const double fx = px - ix, fy = py - iy;
            (*to)[t.at(x, y)] = 4.0 * (((*from)[k.at(ix, iy)] * (1 - fx) + (*from)[k.at(ix + 1, iy)] * fx) * (1 - fy) + ((*from)[k.at(ix, iy + 1)] * (1 - fx) + (*from)[k.at(ix + 1, iy + 1)] * fx) * fy);
        } });
    }
    return t.solve(t.n <= 64 ? 60 : t.n <= 256 ? 25 : 12, Poisson(t.n), progress);
}

// Two fields known at some cells only (`seen` times, as sums), smoothly over all of them
void spread(int n, std::vector<double>& seen, std::vector<double>& a, std::vector<double>& b) {
    const std::size_t s = static_cast<std::size_t>(n);
    if (n > 4) {
        const std::size_t h = s / 2U; std::vector<double> c(h * h, 0.0), ca = c, cb = c;
        for (std::size_t y = 0; y < s; ++y) for (std::size_t x = 0; x < s; ++x) { const std::size_t to = y / 2U * h + x / 2U, i = y * s + x; c[to] += seen[i]; ca[to] += a[i]; cb[to] += b[i]; }
        spread(n / 2, c, ca, cb);
        rows(n, [&](int y) { for (int x = 0; x < n; ++x) {
            const double px = std::clamp(0.5 * x - 0.25, 0.0, h - 1.001), py = std::clamp(0.5 * y - 0.25, 0.0, h - 1.001); const auto ix = static_cast<std::size_t>(px), iy = static_cast<std::size_t>(py); const double fx = px - static_cast<double>(ix), fy = py - static_cast<double>(iy);
            const auto mix = [&](const std::vector<double>& f) { return (f[iy * h + ix] * (1 - fx) + f[iy * h + ix + 1U] * fx) * (1 - fy) + (f[(iy + 1U) * h + ix] * (1 - fx) + f[(iy + 1U) * h + ix + 1U] * fx) * fy; };
            const std::size_t i = static_cast<std::size_t>(y) * s + static_cast<std::size_t>(x); const double w = 1.0 / (seen[i] + 1.0); a[i] = (a[i] + mix(ca)) * w; b[i] = (b[i] + mix(cb)) * w; // counts as one more place
        } });
    } else {
        double all = 0.0, sa = 0.0, sb = 0.0; for (std::size_t i = 0; i < seen.size(); ++i) { all += seen[i]; sa += a[i]; sb += b[i]; }
        for (std::size_t i = 0; i < seen.size(); ++i) { const double w = 1.0 / (seen[i] + 1.0), k = all > 0.0 ? 1.0 / all : 0.0; a[i] = (a[i] + sa * k) * w; b[i] = (b[i] + sb * k) * w; }
    }
    const int passes = n >= 64 ? 3 : 1;
    for (int pass = 0; pass < passes; ++pass) for (auto* f : {&a, &b}) { const auto old = *f; const auto at = [&](int x, int y) { return old[static_cast<std::size_t>(std::clamp(y, 0, n - 1)) * s + static_cast<std::size_t>(std::clamp(x, 0, n - 1))]; };
        rows(n, [&](int y) { for (int x = 0; x < n; ++x) (*f)[static_cast<std::size_t>(y) * s + static_cast<std::size_t>(x)] = 0.25 * at(x, y) + 0.125 * (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1)) + 0.0625 * (at(x - 1, y - 1) + at(x + 1, y - 1) + at(x - 1, y + 1) + at(x + 1, y + 1)); }); }
}

double sample(const std::vector<double>& f, int n, double x, double y) { // x, y in cells
    const double px = std::clamp(x - 0.5, 0.0, n - 1.0), py = std::clamp(y - 0.5, 0.0, n - 1.0); const int ix = std::min(static_cast<int>(px), n - 2), iy = std::min(static_cast<int>(py), n - 2); const double fx = px - ix, fy = py - iy;
    const auto g = [&](int i, int j) { return f[static_cast<std::size_t>(j) * static_cast<std::size_t>(n) + static_cast<std::size_t>(i)]; };
    return (g(ix, iy) * (1 - fx) + g(ix + 1, iy) * fx) * (1 - fy) + (g(ix, iy + 1) * (1 - fx) + g(ix + 1, iy + 1) * fx) * fy;
}

// The plate lies in x, y with its flat face at z = 0 and the light coming from above; the ground is a plane below.
struct Path {
    CausticLensSettings s;
    Float3 lamp{}, sun{};            // where the lamp stands; or the way the sunlight goes, in air
    Float3 middle{}, up{}, right{}, ahead{}; // of the picture on the ground
    explicit Path(const CausticLensSettings& set) : s(set) {
        const Float3 from = unit(s.lightFrom); sun = from * -1.0F; lamp = from * std::max(s.lampMeters, 1.0e-3F);
        const Float3 centre{0.0F, 0.0F, -s.thicknessMeters}; const Float3 way = s.lampMeters > 0.0F ? unit(centre - lamp) : sun; // straight on through the middle of a flat plate
        middle = centre + way * s.distanceMeters; up = unit(s.groundUp);
        right = Float3{1, 0, 0} - up * up.x; right = unit(right); ahead = cross(up, right);
        const float a = s.turnDegrees * kPi / 180.0F; const Float3 r = right * std::cos(a) + ahead * std::sin(a); ahead = ahead * std::cos(a) - right * std::sin(a); right = r;
    }
    [[nodiscard]] Float3 glass(Float3 at) const { // the way of the light in the glass
        const Float3 d = s.lampMeters > 0.0F ? unit(at - lamp) : sun; const float k = 1.0F / s.indexOfRefraction, x = d.x * k, y = d.y * k; return {x, y, -std::sqrt(std::max(1.0F - x * x - y * y, 1.0e-6F))};
    }
    // Does light that came in through the flat face get to p? Light from the side leaves a strip along the rim dark
    [[nodiscard]] bool lit(Float3 p) const {
        const Float3 in = glass(p); const float t = p.z / in.z, x = p.x - in.x * t, y = p.y - in.y * t, h = 0.5F * s.widthMeters * 0.998F; return s.round ? x * x + y * y < h * h : std::max(std::abs(x), std::abs(y)) < h;
    }
    // Through the shaped face at p, whose depth rises by gx, gy: where on the ground, in metres from the picture's middle. False: it stays in the glass
    [[nodiscard]] bool land(Float3 p, float gx, float gy, Float2& on, float* share = nullptr) const {
        const Float3 in = glass(p), n = unit({gx, gy, 1.0F}); // the face is z = -depth; n looks up into the glass
        const float c = -dot(in, n), k = s.indexOfRefraction, sine = k * k * (1.0F - c * c); if (c <= 0.0F || sine >= 1.0F) return false;
        const float out = std::sqrt(1.0F - sine); const Float3 way = in * k + n * (k * c - out);
        const float fall = dot(way, up); if (fall > -1.0e-3F) return false; const float t = dot(middle - p, up) / fall; if (t <= 0.0F) return false;
        const Float3 x = p + way * t - middle; on = {dot(x, right), dot(x, ahead)};
        if (share != nullptr) { const float rs = (k * c - out) / (k * c + out), rp = (c - k * out) / (c + k * out); *share = 1.0F - 0.5F * (rs * rs + rp * rp); }
        return true;
    }
    // The slope that sends the light at p to a place on the ground
    [[nodiscard]] Float2 slope(Float3 p, Float2 on) const {
        const Float3 goal = middle + right * on.x + ahead * on.y, way = unit(goal - p), in = glass(p), n = in * s.indexOfRefraction - way; // points down through the face
        const float z = std::min(n.z, -1.0e-3F); return {n.x / z, n.y / z};
    }
    // Seen along the light: ground -> plate
    [[nodiscard]] Float2 shadow(Float2 on) const {
        const Float3 g = middle + right * on.x + ahead * on.y; const float level = -s.thicknessMeters;
        if (s.lampMeters > 0.0F) { const float t = (level - lamp.z) / (g.z - lamp.z); return {lamp.x + (g.x - lamp.x) * t, lamp.y + (g.y - lamp.y) * t}; }
        const float t = (level - g.z) / -sun.z; return {g.x - sun.x * t, g.y - sun.y * t};
    }
};

float wanted(const CausticPicture& p, const CausticLensSettings& s, Float2 on) { // metres from the middle; below 0: outside
    const float half = 0.5F * s.pictureMeters; const float u = on.x / half, v = on.y / half;
    if (s.roundPicture ? u * u + v * v > 1.0F : std::max(std::abs(u), std::abs(v)) > 1.0F) return -1.0F;
    const auto side = static_cast<float>(std::min(p.width, p.height)); const float x = std::clamp(0.5F * static_cast<float>(p.width) + 0.5F * u * side - 0.5F, 0.0F, static_cast<float>(p.width) - 1.0F), y = std::clamp(0.5F * static_cast<float>(p.height) - 0.5F * v * side - 0.5F, 0.0F, static_cast<float>(p.height) - 1.0F);
    const auto x0 = static_cast<std::size_t>(x), y0 = static_cast<std::size_t>(y), x1 = std::min<std::size_t>(x0 + 1U, p.width - 1U), y1 = std::min<std::size_t>(y0 + 1U, p.height - 1U); const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    const auto g = [&](std::size_t i, std::size_t j) { return p.light[j * p.width + i]; };
    float l = std::lerp(std::lerp(g(x0, y0), g(x1, y0), fx), std::lerp(g(x0, y1), g(x1, y1), fx), fy);
    l = std::clamp(l, 0.0F, 1.0F); if (s.negative) l = 1.0F - l;
    const float edge = std::clamp((s.roundPicture ? std::sqrt(u * u + v * v) : std::max(std::abs(u), std::abs(v))) * 16.0F - 15.0F, 0.0F, 1.0F); // the outermost sixteenth
    return std::max(s.darkest + (1.0F - s.darkest) * std::pow(l, s.contrast), s.rim * edge * edge);
}
CausticPicture shrink(const CausticPicture& p, std::uint32_t side) { // to about as many pixels as there are cells, by averages
    const std::uint32_t k = std::min(p.width, p.height) / std::max(side, 1U); if (k < 2U) return p;
    CausticPicture q; q.width = p.width / k; q.height = p.height / k; q.light.resize(static_cast<std::size_t>(q.width) * q.height);
    for (std::uint32_t y = 0; y < q.height; ++y) for (std::uint32_t x = 0; x < q.width; ++x) { float sum = 0.0F; for (std::uint32_t j = 0; j < k; ++j) for (std::uint32_t i = 0; i < k; ++i) sum += p.light[static_cast<std::size_t>(y * k + j) * p.width + x * k + i]; q.light[static_cast<std::size_t>(y) * q.width + x] = sum / static_cast<float>(k * k); }
    return q;
}
bool check(const CausticPicture& p, const CausticLensSettings& s, std::string* error) {
    if (p.width < 2U || p.height < 2U || p.width > 16384U || p.height > 16384U || p.light.size() != static_cast<std::size_t>(p.width) * p.height) return set_error(error, "the picture is empty or its size is wrong");
    for (const float v : p.light) if (!std::isfinite(v) || v < 0.0F) return set_error(error, "the picture has light that is not a number");
    const auto in = [](float v, float a, float b) { return std::isfinite(v) && v >= a && v <= b; };
    if (!in(s.widthMeters, 0.002F, 20.0F) || !in(s.pictureMeters, 0.002F, 50.0F) || !in(s.distanceMeters, 0.002F, 200.0F)) return set_error(error, "the plate is 0.002 .. 20 m wide, the picture 0.002 .. 50 m, and it lands 0.002 .. 200 m behind the plate");
    if (!in(s.thicknessMeters, 0.0001F, 5.0F)) return set_error(error, "the plate is 0.0001 .. 5 m thick");
    if (!in(s.indexOfRefraction, 1.1F, 3.0F)) return set_error(error, "the index of refraction is 1.1 .. 3");
    if (!in(s.contrast, 0.1F, 8.0F) || !in(s.darkest, 0.01F, 1.0F) || !in(s.rim, 0.0F, 1.0F) || !in(s.turnDegrees, -360.0F, 360.0F) || !in(s.lampMeters, 0.0F, 1.0e4F)) return set_error(error, "contrast is 0.1 .. 8, darkest 0.01 .. 1, rim 0 .. 1, turn -360 .. 360 degrees");
    if (s.cells < 64U || s.cells > 2048U || (s.cells & (s.cells - 1U)) != 0U) return set_error(error, "cells is 64, 128, 256, 512, 1024 or 2048");
    if (s.rounds > 8U) return set_error(error, "rounds is 0 .. 8");
    const Float3 from = unit(s.lightFrom), ground = unit(s.groundUp);
    if (!(from.z > 0.25F)) return set_error(error, "the light has to come from in front of the flat face, at most 75 degrees aside");
    if (!(dot(from, ground) > 0.15F)) return set_error(error, "the light hardly reaches the ground at that angle");
    if (s.lampMeters > 0.0F && s.lampMeters < s.widthMeters) return set_error(error, "the lamp stands closer than the plate is wide");
    return true;
}
} // namespace

CausticPicture wanted_caustic_picture(const CausticPicture& picture, const CausticLensSettings& s, std::uint32_t size, float width) {
    CausticPicture q; q.width = q.height = size; q.light.assign(static_cast<std::size_t>(size) * size, 0.0F); const CausticPicture small = shrink(picture, static_cast<std::uint32_t>(static_cast<float>(size) * s.pictureMeters / width)); double sum = 0.0;
    for (std::uint32_t y = 0; y < size; ++y) for (std::uint32_t x = 0; x < size; ++x) { const float l = wanted(small, s, {((static_cast<float>(x) + 0.5F) / static_cast<float>(size) - 0.5F) * width, (0.5F - (static_cast<float>(y) + 0.5F) / static_cast<float>(size)) * width}); if (l > 0.0F) { q.light[static_cast<std::size_t>(y) * size + x] = l; sum += l; } }
    const Path path(s); const float slant = std::max(dot(unit(s.lightFrom), path.up), 0.01F); const double area = (s.round ? 0.25 * 3.14159265 : 1.0) * s.widthMeters * s.widthMeters * unit(s.lightFrom).z / slant, pixel = static_cast<double>(width) * width / (static_cast<double>(size) * size);
    const auto k = static_cast<float>(area / std::max(sum * pixel, 1.0e-12)); for (float& v : q.light) v *= k; return q;
}

CausticPicture throw_caustic_picture(const CausticLens& lens, std::uint32_t size, float width, float blur) {
    const Path path(lens.settings); const int n = static_cast<int>(lens.cells); const float w = lens.settings.widthMeters, cell = w / static_cast<float>(n); CausticPicture q; q.width = q.height = size; q.light.assign(static_cast<std::size_t>(size) * size, 0.0F);
    if (n == 0) return q;
    const Crew crew;
    const auto corner = [&](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(n + 1) + static_cast<std::size_t>(x); };
    // The slope at a corner from the heights round it, as a smooth surface is shaded
    const auto depth = [&](int x, int y) { return lens.depth[corner(std::clamp(x, 0, n), std::clamp(y, 0, n))]; };
    const auto lean = [&](int x, int y) { const int x0 = std::max(x - 1, 0), x1 = std::min(x + 1, n), y0 = std::max(y - 1, 0), y1 = std::min(y + 1, n); return Float2{(depth(x1, y) - depth(x0, y)) / (static_cast<float>(x1 - x0) * cell), (depth(x, y1) - depth(x, y0)) / (static_cast<float>(y1 - y0) * cell)}; };
    const Path& p = path; const float slant = std::max(dot(unit(lens.settings.lightFrom), p.up), 0.01F), whole = cell * cell * unit(lens.settings.lightFrom).z / slant / (width * width / (static_cast<float>(size) * static_cast<float>(size)));
    constexpr int kParts = 16; std::vector<std::vector<float>> sum(kParts);
    rows(kParts, [&](int part) {
        auto& s = sum[static_cast<std::size_t>(part)]; s.assign(q.light.size(), 0.0F);
        for (int y = n * part / kParts; y < n * (part + 1) / kParts; ++y) for (int x = 0; x < n; ++x) {
            if (lens.inside[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)] == 0U) continue;
            const Float2 a = lean(x, y), b = lean(x + 1, y), c = lean(x, y + 1), d = lean(x + 1, y + 1);
            const int k = std::clamp(static_cast<int>(std::ceil(2.5F * static_cast<float>(size) / static_cast<float>(n) * w / width)), 3, 12); const float share = whole / static_cast<float>(k * k);
            for (int j = 0; j < k; ++j) for (int i = 0; i < k; ++i) {
                const float u = (static_cast<float>(i) + 0.5F) / static_cast<float>(k), v = (static_cast<float>(j) + 0.5F) / static_cast<float>(k);
                const auto mix = [&](float e, float f, float g, float h) { return std::lerp(std::lerp(e, f, u), std::lerp(g, h, u), v); };
                const Float3 at{(static_cast<float>(x) + u) * cell - 0.5F * w, (static_cast<float>(y) + v) * cell - 0.5F * w, -mix(depth(x, y), depth(x + 1, y), depth(x, y + 1), depth(x + 1, y + 1))};
                if (!p.lit(at)) continue;
                Float2 on; float through = 1.0F; if (!p.land(at, mix(a.x, b.x, c.x, d.x), mix(a.y, b.y, c.y, d.y), on, &through)) continue;
                if (blur > 0.0F) { const std::uint32_t h = (static_cast<std::uint32_t>(x) * 73856093U) ^ (static_cast<std::uint32_t>(y) * 19349663U) ^ (static_cast<std::uint32_t>(j * k + i) * 83492791U); const float r = std::sqrt(static_cast<float>((h * 2654435761U) >> 16U) / 65536.0F) * blur * lens.settings.distanceMeters, t = 6.2831853F * static_cast<float>(((h ^ (h >> 13U)) * 1597334677U) >> 16U) / 65536.0F; on.x += r * std::cos(t); on.y += r * std::sin(t); }
                const float px = (on.x / width + 0.5F) * static_cast<float>(size) - 0.5F, py = (0.5F - on.y / width) * static_cast<float>(size) - 0.5F; const int ix = static_cast<int>(std::floor(px)), iy = static_cast<int>(std::floor(py)); if (ix < 0 || iy < 0 || ix + 1 >= static_cast<int>(size) || iy + 1 >= static_cast<int>(size)) continue;
                const float fx = px - static_cast<float>(ix), fy = py - static_cast<float>(iy), l = share * through / 0.96F; const std::size_t o = static_cast<std::size_t>(iy) * size + static_cast<std::size_t>(ix);
                s[o] += l * (1 - fx) * (1 - fy); s[o + 1U] += l * fx * (1 - fy); s[o + size] += l * (1 - fx) * fy; s[o + size + 1U] += l * fx * fy;
            }
        }
    });
    for (const auto& s : sum) for (std::size_t i = 0; i < s.size(); ++i) q.light[i] += s[i];
    return q;
}

bool make_caustic_lens(const CausticPicture& source, const CausticLensSettings& s, CausticLens& out, std::string* error, const std::function<bool(float)>& progress) {
    if (!check(source, s, error)) return false;
    const Crew crew;
    out = {}; out.settings = s; out.cells = s.cells; const Path path(s); const CausticPicture picture = shrink(source, s.cells);
    // One square that holds the plate and the picture as the light sees it
    float reach = 0.5F * s.widthMeters; const float half = 0.5F * s.pictureMeters;
    for (int i = 0; i < 32; ++i) { const float a = 2.0F * kPi * static_cast<float>(i) / 32.0F; Float2 e{std::cos(a), std::sin(a)}; if (!s.roundPicture) { const float m = std::max(std::abs(e.x), std::abs(e.y)); e.x /= m; e.y /= m; } const Float2 q = path.shadow({e.x * half, e.y * half}); reach = std::max({reach, std::abs(q.x), std::abs(q.y)}); }
    reach *= 1.03F; if (reach > 20.0F * s.widthMeters) return set_error(error, "the picture lies too far aside of the plate");
    // The square of the solver has as many cells as the plate, or twice as many where the picture is much larger
    int n = static_cast<int>(s.cells); if (reach > 0.8F * s.widthMeters && n < 2048) n *= 2;
    const float step = 2.0F * reach / static_cast<float>(n); const auto place = [&](double x) { return static_cast<float>(x) * step - reach; };
    Transport t; t.n = n; t.from.assign(static_cast<std::size_t>(n) * static_cast<std::size_t>(n), 0.0); t.to = t.from; const Poisson poisson(n);
    const auto even = [](std::vector<double>& f) { double sum = 0.0; for (const double v : f) sum += v; const double k = static_cast<double>(f.size()) / std::max(sum, 1.0e-30); for (double& v : f) v *= k; };
    const auto glass = [&](float x, float y) { const float h = 0.5F * s.widthMeters; return s.round ? x * x + y * y < h * h : std::max(std::abs(x), std::abs(y)) < h; };
    double share = 1.0; // of the plate that light gets through
    const auto light_the_face = [&] {
        const int m = static_cast<int>(s.cells); const float w = s.widthMeters; std::vector<double> all(t.from.size());
        rows(n, [&](int y) { for (int x = 0; x < n; ++x) { double in = 0.0, whole = 0.0; for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) {
            const float px = place(x + 0.125 + 0.25 * i), py = place(y + 0.125 + 0.25 * j); if (!glass(px, py)) continue; whole += 0.0625;
            const int cx = std::clamp(static_cast<int>((px / w + 0.5F) * static_cast<float>(m) + 0.5F), 0, m), cy = std::clamp(static_cast<int>((py / w + 0.5F) * static_cast<float>(m) + 0.5F), 0, m);
            if (path.lit({px, py, -out.depth[static_cast<std::size_t>(cy) * static_cast<std::size_t>(m + 1) + static_cast<std::size_t>(cx)]})) in += 0.0625; } t.from[t.at(x, y)] = in; all[t.at(x, y)] = whole; } });
        double got = 0.0, sum = 0.0; for (std::size_t i = 0; i < all.size(); ++i) { got += t.from[i]; sum += all[i]; } share = got / std::max(sum, 1.0e-9);
    };
    // Plate -> ground is a plane seen along the light, so three points tell all of it (a lamp close by: nearly)
    std::vector<double> asked(t.to.size());
    const auto ground = [&](float x, float y) { Float2 on; if (!path.land({x, y, -s.thicknessMeters}, 0.0F, 0.0F, on)) return Float2{1.0e9F, 1.0e9F}; // through a flat plate
        return on; };
    rows(n, [&](int y) { for (int x = 0; x < n; ++x) { double sum = 0.0; for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) sum += std::max(0.0F, wanted(picture, s, ground(place(x + (i + 0.5) / 3.0), place(y + (j + 0.5) / 3.0)))); asked[t.at(x, y)] = sum; } });
    even(asked); t.to = asked;

    const int cells = static_cast<int>(s.cells); const float cell = s.widthMeters / static_cast<float>(cells); const std::size_t corners = static_cast<std::size_t>(cells + 1) * static_cast<std::size_t>(cells + 1);
    out.inside.assign(static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells), 0U); for (int y = 0; y < cells; ++y) for (int x = 0; x < cells; ++x) out.inside[static_cast<std::size_t>(y) * static_cast<std::size_t>(cells) + static_cast<std::size_t>(x)] = glass((static_cast<float>(x) + 0.5F) * cell - 0.5F * s.widthMeters, (static_cast<float>(y) + 0.5F) * cell - 0.5F * s.widthMeters) ? 1U : 0U;
    out.depth.assign(corners, s.thicknessMeters + 0.05F * s.widthMeters); light_the_face(); even(t.from); // a guess, until there is a face
    std::vector<double> more(asked.size(), 1.0); // light asked for beyond the picture
    std::vector<double> best; float bestError = 1.0e9F, bestRelief = 0.0F; std::vector<double> height(corners, 0.0); const auto total = static_cast<float>(s.rounds + 1U);
    for (std::uint32_t round = 0; round <= s.rounds; ++round) {
        const auto tell = [&](float k) { return !progress || progress((static_cast<float>(round) + k * 0.9F) / total); };
        if (!(round == 0U ? solve_from_coarse(t, tell) : t.solve(14, poisson, tell))) return set_error(error, "stopped");
        // phi has steps of one cell in it: blur them away, then let the area of each cell say how much light it brings
        std::vector<double> phi, within = t.psi; for (std::size_t i = 0; i < within.size(); ++i) if (t.to[i] <= 0.0) within[i] = -1.0e12; // nothing goes beside the picture
        t.conjugate(within, phi);
        for (int pass = 0; pass < 4; ++pass) { auto next = phi; rows(n, [&](int y) { for (int x = 0; x < n; ++x) { const int l = std::max(x - 1, 0), r = std::min(x + 1, n - 1), u = std::max(y - 1, 0), d = std::min(y + 1, n - 1); next[t.at(x, y)] = 0.25 * phi[t.at(x, y)] + 0.125 * (phi[t.at(l, y)] + phi[t.at(r, y)] + phi[t.at(x, u)] + phi[t.at(x, d)]) + 0.0625 * (phi[t.at(l, u)] + phi[t.at(r, u)] + phi[t.at(l, d)] + phi[t.at(r, d)]); } }); phi.swap(next); }
        // Heights that fit the wanted slopes best: least squares over the plate, by the same Poisson solver and a few corrections for its rim
        const auto goal = [&](double x, double y) { // cells of the solver -> where on the ground
            const double e = 0.5; const double gx = sample(phi, n, x + e, y) - sample(phi, n, x - e, y), gy = sample(phi, n, x, y + e) - sample(phi, n, x, y - e); return ground(place(x - gx), place(y - gy)); };
        const int m = cells; std::vector<double> sx(static_cast<std::size_t>(m) * static_cast<std::size_t>(m)), sy = sx; const auto c = [&](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(m) + static_cast<std::size_t>(x); }; const auto k = [&](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(m + 1) + static_cast<std::size_t>(x); };
        const Poisson fit(m); std::vector<double> h(sx.size(), 0.0); // heights at the middles of cells
        for (int again = 0; again < 3; ++again) { // the height itself moves the place where light leaves, a little
            rows(m, [&](int y) { for (int x = 0; x < m; ++x) { const float px = (static_cast<float>(x) + 0.5F) * cell - 0.5F * s.widthMeters, py = (static_cast<float>(y) + 0.5F) * cell - 0.5F * s.widthMeters; const Float2 g = path.slope({px, py, -s.thicknessMeters - static_cast<float>(h[c(x, y)])}, goal((px + reach) / step, (py + reach) / step)); sx[c(x, y)] = g.x; sy[c(x, y)] = g.y; } });
            const auto flux = [&](int x, int y, bool along) { const int x1 = x + (along ? 1 : 0), y1 = y + (along ? 0 : 1); if (x1 >= m || y1 >= m || out.inside[c(x, y)] == 0U || out.inside[c(x1, y1)] == 0U) return 0.0; return 0.5 * cell * (along ? sx[c(x, y)] + sx[c(x1, y1)] : sy[c(x, y)] + sy[c(x1, y1)]); };
            std::vector<double> want(h.size()); rows(m, [&](int y) { for (int x = 0; x < m; ++x) want[c(x, y)] = flux(x, y, true) - (x > 0 ? flux(x - 1, y, true) : 0.0) + flux(x, y, false) - (y > 0 ? flux(x, y - 1, false) : 0.0); });
            // Conjugate gradients on the cells of the plate, with the square's Poisson solver as a guide
            const auto apply = [&](const std::vector<double>& u, std::vector<double>& v) { rows(m, [&](int y) { for (int x = 0; x < m; ++x) { double sum = 0.0; if (out.inside[c(x, y)] != 0U) { const double a = u[c(x, y)]; if (x > 0 && out.inside[c(x - 1, y)] != 0U) sum += u[c(x - 1, y)] - a; if (x + 1 < m && out.inside[c(x + 1, y)] != 0U) sum += u[c(x + 1, y)] - a; if (y > 0 && out.inside[c(x, y - 1)] != 0U) sum += u[c(x, y - 1)] - a; if (y + 1 < m && out.inside[c(x, y + 1)] != 0U) sum += u[c(x, y + 1)] - a; } v[c(x, y)] = sum; } }); };
            const auto keep = [&](std::vector<double>& u) { double sum = 0.0, count = 0.0; for (std::size_t i = 0; i < u.size(); ++i) if (out.inside[i] != 0U) { sum += u[i]; count += 1.0; } for (std::size_t i = 0; i < u.size(); ++i) u[i] = out.inside[i] != 0U ? u[i] - sum / count : 0.0; };
            const auto inner = [](const std::vector<double>& a, const std::vector<double>& b) { double sum = 0.0; for (std::size_t i = 0; i < a.size(); ++i) sum += a[i] * b[i]; return sum; };
            std::vector<double> r(h.size()), z, d, q(h.size()); keep(h); apply(h, r); for (std::size_t i = 0; i < r.size(); ++i) r[i] = want[i] - r[i]; keep(r); const double start = inner(r, r); double old = 0.0;
            for (int i = 0; i < 60 && inner(r, r) > start * 1.0e-12 && start > 0.0; ++i) { z = r; fit.solve(z); keep(z); const double now = inner(r, z); if (i == 0) d = z; else for (std::size_t j = 0; j < d.size(); ++j) d[j] = z[j] + now / old * d[j]; old = now; apply(d, q); const double a = now / inner(d, q); for (std::size_t j = 0; j < h.size(); ++j) { h[j] += a * d[j]; r[j] -= a * q[j]; } keep(r); }
        }
        // On to the corners. Outside the plate the height goes on as at the rim
        for (int ring = 0; ring < 3; ++ring) { /* fill three cells beyond the rim */
            std::vector<std::uint8_t> known(h.size()); for (std::size_t i = 0; i < h.size(); ++i) known[i] = out.inside[i] != 0U || (ring > 0 && h[i] != 0.0) ? 1U : 0U; auto next = h;
            for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x) if (known[c(x, y)] == 0U) { double sum = 0.0, count = 0.0; for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { const int a = x + i, b = y + j, a2 = x + 2 * i, b2 = y + 2 * j; if (a < 0 || b < 0 || a >= m || b >= m || known[c(a, b)] == 0U) continue; const bool line = a2 >= 0 && b2 >= 0 && a2 < m && b2 < m && known[c(a2, b2)] != 0U; sum += line ? 2.0 * h[c(a, b)] - h[c(a2, b2)] : h[c(a, b)]; count += 1.0; } if (count > 0.0) next[c(x, y)] = sum / count; }
            h.swap(next); }
        const auto beyond = [&](int x, int y) { // one cell past the square the slope goes on
            const int x0 = std::clamp(x, 0, m - 1), y0 = std::clamp(y, 0, m - 1); return h[c(x0, y0)] + h[c(x0, y0)] - h[c(std::clamp(2 * x0 - x, 0, m - 1), std::clamp(2 * y0 - y, 0, m - 1))]; };
        rows(m + 1, [&](int y) { for (int x = 0; x <= m; ++x) height[k(x, y)] = 0.25 * (beyond(x - 1, y - 1) + beyond(x, y - 1) + beyond(x - 1, y) + beyond(x, y)); });
        double low = 1.0e30, high = -1.0e30; for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x) if (out.inside[c(x, y)] != 0U) for (int e = 0; e < 4; ++e) { const double v = height[k(x + e % 2, y + e / 2)]; low = std::min(low, v); high = std::max(high, v); }
        for (std::size_t i = 0; i < corners; ++i) out.depth[i] = s.thicknessMeters + static_cast<float>(std::clamp(height[i], low, high) - low);
        out.relief = static_cast<float>(high - low);
        // What does it throw?
        const float span = 1.12F * s.pictureMeters; const std::uint32_t size = std::min(s.cells / 2U, 512U); const CausticPicture got = throw_caustic_picture(out, size, span), flat = wanted_caustic_picture(source, s, size, span); CausticPicture want = flat; for (float& v : want.light) v *= static_cast<float>(share);
        double wrong = 0.0, all = 0.0; for (std::size_t i = 0; i < got.light.size(); ++i) { wrong += std::abs(got.light[i] - want.light[i]); all += want.light[i]; } out.error = static_cast<float>(0.5 * wrong / std::max(all, 1.0e-9));
        if (out.error < bestError) { bestError = out.error; bestRelief = out.relief; best.assign(out.depth.begin(), out.depth.end()); }
        if (round == s.rounds) break;
        // Light that comes from the side does not land quite where the first step sent it, because no smooth face can do exactly
        // that. The way from the goals to the places where it lands is smooth, so the next goals are the picture seen through it.
        std::vector<double> dx(t.to.size(), 0.0), dy = dx, seen = dx;
        for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x) {
            if (out.inside[c(x, y)] == 0U) continue;
            const auto d = [&](int a, int b) { return out.depth[k(x + a, y + b)]; }; const float px = (static_cast<float>(x) + 0.5F) * cell - 0.5F * s.widthMeters, py = (static_cast<float>(y) + 0.5F) * cell - 0.5F * s.widthMeters;
            Float2 on; if (!path.land({px, py, -0.25F * (d(0, 0) + d(1, 0) + d(0, 1) + d(1, 1))}, 0.5F * (d(1, 0) + d(1, 1) - d(0, 0) - d(0, 1)) / cell, 0.5F * (d(0, 1) + d(1, 1) - d(0, 0) - d(1, 0)) / cell, on)) continue;
            const Float2 q = path.shadow(on); const double ux = (px + reach) / step, uy = (py + reach) / step, e = 0.5;
            const double gx = ux - (sample(phi, n, ux + e, uy) - sample(phi, n, ux - e, uy)), gy = uy - (sample(phi, n, ux, uy + e) - sample(phi, n, ux, uy - e));
            const int ix = std::clamp(static_cast<int>(gx), 0, n - 1), iy = std::clamp(static_cast<int>(gy), 0, n - 1); const std::size_t o = t.at(ix, iy); dx[o] += (q.x + reach) / step - gx; dy[o] += (q.y + reach) / step - gy; seen[o] += 1.0;
        }
        spread(n, seen, dx, dy);
        const auto pick = [&](const std::vector<double>& f, int x, int y) { return f[t.at(std::clamp(x, 0, n - 1), std::clamp(y, 0, n - 1))]; };
        // And more light is asked for where it stays too dark
        rows(n, [&](int y) { for (int x = 0; x < n; ++x) {
            const std::size_t o = t.at(x, y); if (asked[o] <= 0.0) continue; const Float2 on = ground(place(x + 0.5), place(y + 0.5));
            const double px = (on.x / span + 0.5F) * static_cast<float>(size) - 0.5F, py = (0.5F - on.y / span) * static_cast<float>(size) - 0.5F; const int ix = std::clamp(static_cast<int>(px), 1, static_cast<int>(size) - 3), iy = std::clamp(static_cast<int>(py), 1, static_cast<int>(size) - 3);
            double g = 0.0, w = 0.0; for (int b = -1; b <= 2; ++b) for (int a = -1; a <= 2; ++a) { const std::size_t i = static_cast<std::size_t>(iy + b) * size + static_cast<std::size_t>(ix + a); g += got.light[i]; w += want.light[i]; }
            if (w > 0.0) more[o] = std::clamp(more[o] * std::clamp(std::pow(w / std::max(g, 0.02 * w), 0.5), 0.7, 1.4), 0.4, 2.5);
        } });
        std::vector<double> goalLight(asked.size()); for (std::size_t i = 0; i < asked.size(); ++i) goalLight[i] = asked[i] * more[i];
        rows(n, [&](int y) { for (int x = 0; x < n; ++x) {
            const std::size_t o = t.at(x, y); const double wide = (1.0 + 0.5 * (pick(dx, x + 1, y) - pick(dx, x - 1, y))) * (1.0 + 0.5 * (pick(dy, x, y + 1) - pick(dy, x, y - 1))) - 0.25 * (pick(dx, x, y + 1) - pick(dx, x, y - 1)) * (pick(dy, x + 1, y) - pick(dy, x - 1, y));
            t.to[o] = sample(goalLight, n, x + 0.5 + dx[o], y + 0.5 + dy[o]) * std::clamp(wide, 0.1, 10.0);
        } });
        even(t.to); light_the_face(); even(t.from);
    }
    if (!best.empty()) for (std::size_t i = 0; i < corners; ++i) out.depth[i] = static_cast<float>(best[i]);
    out.error = bestError; out.relief = bestRelief;
    float steep = 0.0F; for (int y = 0; y < cells; ++y) for (int x = 0; x < cells; ++x) if (out.inside[static_cast<std::size_t>(y) * static_cast<std::size_t>(cells) + static_cast<std::size_t>(x)] != 0U) { const auto o = static_cast<std::size_t>(y) * static_cast<std::size_t>(cells + 1) + static_cast<std::size_t>(x); steep = std::max(steep, std::hypot(out.depth[o + 1U] - out.depth[o], out.depth[o + static_cast<std::size_t>(cells) + 1U] - out.depth[o]) / cell); }
    out.steepestDegrees = std::atan(steep) * 180.0F / kPi; if (progress) (void)progress(1.0F);
    return true;
}
} // namespace dve
