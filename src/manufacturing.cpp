#include "dve/manufacturing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <queue>
#include <stdexcept>
#include <utility>

namespace dve::manufacturing {
namespace {
using Grid = std::vector<Cell>;

template <class Visit> void neighbors(int i, int n, Visit visit) {
    const int x = i % n, z = i / n % n, y = i / (n * n);
    if (x)
        visit(i - 1);
    if (x + 1 < n)
        visit(i + 1);
    if (z)
        visit(i - n);
    if (z + 1 < n)
        visit(i + n);
    if (y)
        visit(i - n * n);
    if (y + 1 < n)
        visit(i + n * n);
}

bool boundary(int i, int n) {
    const int x = i % n, z = i / n % n, y = i / (n * n);
    return !x || !y || !z || x + 1 == n || y + 1 == n || z + 1 == n;
}

// Mark accessible voids by six-connected flood. Closed pores stay dry.
Grid exterior(const Grid &cells, int n) {
    Grid air(cells.size());
    std::vector<int> queue;
    auto push = [&](int i) {
        if (!cells[i] && !air[i]) {
            air[i] = 1;
            queue.push_back(i);
        }
    };
    for (int i = 0; i < int(cells.size()); ++i)
        if (boundary(i, n))
            push(i);
    for (std::size_t j = 0; j < queue.size(); ++j)
        neighbors(queue[j], n, push);
    return air;
}

unsigned noise(unsigned i, unsigned pass, unsigned seed) {
    unsigned v = i + 0x9e3779b9u * (pass + 1) + seed * 0x85ebca6bu;
    v = (v ^ (v >> 16)) * 0x7feb352du;
    v = (v ^ (v >> 15)) * 0x846ca68bu;
    return v ^ (v >> 16);
}

bool metal(Cell id) {
    return base(id) >= bronze && base(id) <= gold;
}

void bath(Grid &cells, int n, std::span<const Cell> mask, const Step &s) {
    const bool plate = s.process == "plate", rust = s.process == "corrode";
    if (plate && !metal(s.material))
        throw std::invalid_argument("Choose a metal for plating");
    const Grid initial = plate && s.target ? cells : Grid{};
    for (unsigned pass = 0; pass < s.layers; ++pass) {
        const auto air = exterior(cells, n);
        Grid next = cells;
        bool changed = false;
        for (int i = 0; i < int(cells.size()); ++i) {
            const auto dose = mask[i % (n * n)];
            if (!dose || dose * s.layers <= pass * 255)
                continue;
            if (plate) {
                if (!air[i])
                    continue;
                bool conductive = false;
                neighbors(i, n, [&](int k) {
                    if (metal(cells[k]) && (!s.target || base(cells[k]) == s.target ||
                                            (pass && initial[k] == 0 && base(cells[k]) == s.material)))
                        conductive = true;
                });
                if (conductive) {
                    next[i] = s.material;
                    changed = true;
                }
            } else {
                const auto id = base(cells[i]);
                if (!id || id == resist || (s.target && id != s.target) || (rust && !metal(id)))
                    continue;
                unsigned exposure = boundary(i, n) ? 1u : 0u;
                neighbors(i, n, [&](int k) { exposure += air[k]; });
                if (!exposure)
                    continue;
                if (!rust || noise(i, pass, s.seed) % 100 < std::min(90u, 15 + 12 * exposure))
                    next[i] = 0;
                else
                    next[i] = Cell(id + materials);
                changed = true;
            }
        }
        cells.swap(next);
        if (!changed)
            break;
    }
}

// A gated, open-top mold. Find the highest rim, seed accessible openings
// there, reject spills, then fill connected voids from the bottom up.
void cast(Grid &cells, int n, std::span<const Cell> mask, const Step &s) {
    if (!metal(s.material))
        throw std::invalid_argument("Choose a metal to pour");
    const int area = n * n;
    int rim = -1;
    for (int i = 0; i < int(cells.size()); ++i)
        if (base(cells[i]) == mold)
            rim = i / area;
    if (rim < 1)
        throw std::invalid_argument("Casting needs an open mold");
    std::vector<int> pool;
    Grid wet(cells.size());
    auto push = [&](int i) {
        if (i / area > rim || cells[i] || wet[i])
            return;
        if (i < area || i % n == 0 || i % n == n - 1 || i / n % n == 0 || i / n % n == n - 1)
            throw std::invalid_argument("Mold leaks or the pour mask reaches outside the rim");
        wet[i] = 1;
        pool.push_back(i);
    };
    for (int j = 0; j < area; ++j)
        if (mask[j])
            push(rim * area + j);
    if (pool.empty())
        throw std::invalid_argument("No open pour gate under mask");
    int floor = rim;
    for (std::size_t j = 0; j < pool.size(); ++j) {
        floor = std::min(floor, pool[j] / area);
        neighbors(pool[j], n, push);
    }
    for (int i : pool)
        if (i / area < floor + int(s.layers))
            cells[i] = s.material;
}

// Morphological opening of a tool path: cutter centres must fit entirely
// inside the selected area. Sweeping that disk leaves narrow slots intact.
Grid cutter(std::span<const Cell> mask, int n, int radius) {
    Grid swept(n * n);
    std::vector<int> disk;
    for (int z = -radius; z <= radius; ++z)
        for (int x = -radius; x <= radius; ++x)
            if (x * x + z * z <= radius * radius)
                disk.push_back(z * n + x);
    for (int z = radius; z < n - radius; ++z)
        for (int x = radius; x < n - radius; ++x) {
            int j = z * n + x;
            Cell depth = 255;
            for (int d : disk)
                depth = std::min(depth, mask[j + d]);
            if (depth)
                for (int d : disk)
                    swept[j + d] = std::max(swept[j + d], depth);
        }
    return swept;
}
} // namespace

// First-order upwind Eikonal solve. Accept the least time on the trial
// boundary, then reconsider only the six cells that can use it as a parent.
std::vector<float> arrival_times(unsigned side, std::span<const float> speed,
                                 std::span<const Cell> sources, float pitch) {
    if (!side || side>256 || speed.size()!=side*side*side || sources.size()!=speed.size() ||
        !std::isfinite(pitch) || pitch<=0)
        throw std::invalid_argument("Invalid front grid or pitch");
    constexpr float inf=std::numeric_limits<float>::infinity();
    const int n=int(side);
    std::vector<float> time(speed.size(),inf);
    Grid accepted(speed.size());
    using Trial=std::pair<float,int>;
    std::priority_queue<Trial,std::vector<Trial>,std::greater<Trial>> trial;
    for (int i=0;i<int(speed.size());++i) {
        if (!std::isfinite(speed[i]) || speed[i]<0 || (sources[i] && speed[i]==0))
            throw std::invalid_argument("Invalid propagation speed or blocked source");
        if (sources[i]) {
            time[i]=0;
            trial.emplace(0,i);
        }
    }
    auto update=[&](int i) {
        if (accepted[i] || speed[i]==0 || time[i]==0) return;
        float t[3]{inf,inf,inf};
        int count=0;
        for (int stride:{1,n,n*n}) {
            const int v=(i/stride)%n;
            float best=inf;
            if (v && accepted[i-stride]) best=time[i-stride];
            if (v+1<n && accepted[i+stride]) best=std::min(best,time[i+stride]);
            if (best<inf) t[count++]=best;
        }
        if (!count) return;
        std::sort(t,t+3);
        // Shift by the earliest arrival to avoid cancellation for slow regions.
        const double cost=double(pitch)/speed[i];
        double delta=cost,sum=0,squares=0;
        for (int j=1;j<count;++j) {
            const double diff=double(t[j])-t[0];
            if (delta<=diff) break;
            sum+=diff;
            squares+=diff*diff;
            delta=(sum+std::sqrt(std::max(0.,sum*sum+(j+1)*(cost*cost-squares))))/(j+1);
        }
        const float next=float(t[0]+delta);
        if (!std::isfinite(next)) throw std::overflow_error("Front time overflow");
        if (next<time[i]) {
            time[i]=next;
            trial.emplace(next,i);
        }
    };
    while (!trial.empty()) {
        const auto [arrival,i]=trial.top();
        trial.pop();
        if (accepted[i] || arrival!=time[i]) continue;
        accepted[i]=1;
        neighbors(i,n,update);
    }
    return time;
}

Change apply(Grid &volume, unsigned side, std::span<const Cell> mask, const Step &s) {
    if (side < 8 || side > 256 || volume.size() != side * side * side || mask.size() != side * side || !s.layers ||
        s.layers > side || s.radius > 16 || !s.material || s.material > materials || s.target > materials ||
        std::any_of(volume.begin(), volume.end(), [](Cell id) { return id > 3 * materials; }))
        throw std::invalid_argument("Invalid workpiece, mask, layer count, radius or material");
    const int n = int(side), area = n * n;
    const auto op = s.process;
    Grid cells = volume;
    if (op == "plate" || op == "etch" || op == "corrode")
        bath(cells, n, mask, s);
    else if (op == "cast")
        cast(cells, n, mask, s);
    else if (op == "strip" || op == "demold") {
        for (auto &c : cells)
            if (base(c) == (op == "strip" ? resist : mold))
                c = 0;
    } else {
        const bool add = op == "deposit" || op == "resist";
        if (!add && op != "mill" && op != "laser" && op != "blast" && op != "grind" && op != "polish" && op != "wear")
            throw std::invalid_argument("Unknown process");
        const Grid path = op == "mill" ? cutter(mask, n, int(s.radius)) : Grid(mask.begin(), mask.end());
        std::vector<int> height(area);
        int peak = 0;
        for (int i = 0; i < int(cells.size()); ++i)
            if (cells[i]) {
                height[i % area] = i / area + 1;
                if (path[i % area])
                    peak = std::max(peak, height[i % area]);
            }
        for (int j = 0; j < area; ++j) {
            int top = height[j];
            int count = int((path[j] * s.layers + 127) / 255);
            if (!count)
                continue;
            if (add) {
                if (op == "resist" && !top)
                    continue;
                if (s.target && (!top || base(cells[(top - 1) * area + j]) != s.target))
                    continue;
                if (top + count > n)
                    throw std::invalid_argument("Deposit exceeds workpiece height");
                for (int k = 0; k < count; ++k)
                    cells[(top + k) * area + j] = op == "resist" ? resist : s.material;
                continue;
            }
            const bool planar = op == "grind" || op == "mill" || op == "wear";
            const int floor = std::max(0, (planar ? peak : top) - count);
            if (op != "polish")
                while (top > floor) {
                    const int i = (top - 1) * area + j;
                    if (cells[i] && s.target && base(cells[i]) != s.target)
                        break;
                    if (op == "blast" && noise(i, 0, s.seed) % 100 < 36)
                        break;
                    if (op == "wear" && noise(i, 0, s.seed) % 100 < 22)
                        break;
                    cells[i] = 0;
                    --top;
                }
            while (top && !cells[(top - 1) * area + j])
                --top;
            if (top && op != "laser" && op != "mill") {
                auto &c = cells[(top - 1) * area + j];
                if (!s.target || base(c) == s.target)
                    c = Cell(base(c) + (op == "polish" || op == "wear" ? 2 : 1) * materials);
            }
        }
    }
    Change out;
    for (std::size_t i = 0; i < cells.size(); ++i)
        if (volume[i] != cells[i]) {
            if (!volume[i])
                ++out.added;
            else if (!cells[i])
                ++out.removed;
            else
                ++out.refinished;
        }
    volume.swap(cells);
    return out;
}
} // namespace dve::manufacturing
