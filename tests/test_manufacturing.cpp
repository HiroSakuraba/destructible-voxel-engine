#include "dve/manufacturing.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace dve::manufacturing;
using Grid = std::vector<Cell>;
constexpr int n = 16, area = n * n;
constexpr int at(int x, int y, int z) {
    return (y * n + z) * n + x;
}

void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void reject(Grid &part, const Grid &mask, const Step &s) {
    const auto before = part;
    try {
        apply(part, n, mask, s);
    } catch (const std::invalid_argument &) {
        check(before == part, "rejected operation mutated part");
        return;
    }
    throw std::runtime_error("accepted invalid operation");
}
} // namespace

int main() try {
    const Grid all(area, 255);
    Grid dot(area), part(n * area);
    dot[5 * n + 5] = 255;
    check(apply(part, n, all, {"deposit", 3, 0, silicon}).added == 3 * area, "wafer build");
    check(apply(part, n, all, {"deposit", 1, 0, copper, silicon}).added == area, "copper film");
    check(apply(part, n, dot, {"resist"}).added == 1, "pattern resist");
    check(apply(part, n, all, {"etch", 1, 0, bronze, copper}).removed == area - 1, "selective etch");
    check(apply(part, n, all, {"strip"}).removed == 1 && part[at(5, 3, 5)] == copper, "strip");
    check(apply(part, n, dot, {"mill", 2, 1}).removed == 0, "oversize cutter reached slot");
    check(apply(part, n, dot, {"laser", 2}).removed == 2, "laser depth");
    reject(part, all, {"deposit", 16});
    reject(part, all, {"plate", 1, 0, polymer});
    reject(part, all, {"unknown"});
    reject(part, Grid(1), {"deposit"});
    Grid block(n * area, steel);
    block[at(4, 4, 4)] = 0;
    check(apply(block, n, all, {"plate", 1, 0, gold}).added == 0, "plated a sealed pore");
    for (int y = 5; y < n; ++y)
        block[at(4, y, 4)] = 0;
    check(apply(block, n, all, {"plate", 1, 0, gold}).added == 12, "missed an open pore");
    Grid seed(n * area);
    seed[at(5, 5, 5)] = copper;
    check(apply(seed, n, all, {"plate", 1, 0, gold, copper}).added == 6, "plating cascaded within a layer");
    Grid form(n * area, mold);
    for (int y = 3; y < n; ++y)
        form[at(5, y, 5)] = 0;
    check(apply(form, n, dot, {"cast", 3, 0, steel}).added == 3, "pour volume");
    check(form[at(5, 3, 5)] == steel && form[at(5, 6, 5)] == 0, "fill height");
    apply(form, n, all, {"demold"});
    check(std::count(form.begin(), form.end(), steel) == 3, "lost casting");
    Grid leaking(n * area, mold);
    for (int y = 0; y < n; ++y)
        leaking[at(5, y, 5)] = 0;
    reject(leaking, dot, {"cast", 1, 0, copper});
    Grid blank(n * area);
    apply(blank, n, all, {"deposit", 4, 0, glass});
    apply(blank, n, dot, {"deposit", 2, 0, glass});
    check(apply(blank, n, all, {"grind", 2, 0, glass, glass}).removed == 2, "grind plane");
    check(apply(blank, n, all, {"polish"}).refinished == area && blank[at(5, 3, 5)] == glass + 18, "finish");
    check(apply(blank, n, all, {"corrode"}).removed == 0, "corroded glass");
    for (auto op : {"blast", "wear", "corrode"}) {
        Grid a(n * area, steel), b = a;
        const Step step{op, 2, 0, steel, steel, 42};
        const auto delta = apply(a, n, all, step);
        apply(b, n, all, step);
        check(delta.removed && delta.refinished && a == b, "seeded surface change");
    }
    {
        std::vector<float> speeds(n*area,1.F);
        Grid sources(n*area);
        sources[at(3,3,3)]=1;
        auto t=arrival_times(n,speeds,sources);
        check(t[at(4,3,3)]==1 && t[at(3,3,8)]==5,"constant speed");
        check(std::abs(t[at(4,4,3)]-1.70710678F)<1e-5F,"upwind diagonal");
        for (int y=0;y<n;++y) for (int z=0;z<n;++z) {
            speeds[at(5,y,z)]=.25F;
            speeds[at(8,y,z)]=0;
        }
        t=arrival_times(n,speeds,sources,.5F);
        check(t[at(6,3,3)]==3 && std::isinf(t[at(9,3,3)]),"layer delay and sealed barrier");
        speeds[at(8,7,7)]=1;
        t=arrival_times(n,speeds,sources);
        check(std::isfinite(t[at(9,3,3)]) && t[at(9,3,3)]>9,"detour through opening");
        sources[at(10,3,3)]=1;
        check(arrival_times(n,speeds,sources)[at(9,3,3)]==1,"multiple fronts");
        sources[at(8,0,0)]=1;
        bool refused=false;
        try { arrival_times(n,speeds,sources); } catch (const std::invalid_argument&) { refused=true; }
        check(refused,"blocked source accepted");
    }
    std::cout << "Manufacturing transactions passed\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
