// Pages of virtual shadow maps: they lie where the camera looks, stay while nothing changes, and make room for others.
#include <cmath>
#include <cstdlib>
#include <iostream>

#include "dve/render/virtual_shadow_map.hpp"

using namespace dve;
using namespace dve::render;
namespace {
void check(bool ok, const char* what) { if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); } }
float along(Float3 a, Float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr std::uint32_t side = kVirtualShadowPagesAcross;
void mark(std::vector<std::uint32_t>& bits, std::uint32_t level, std::uint32_t x, std::uint32_t y) { const std::uint32_t e = level * side * side + y * side + x; bits[e / 32U] |= 1U << (e % 32U); }
}
int main() {
    const Float3 camera{12.3F, 1.7F, -45.6F}, sun{0.4F, 0.7F, 0.5F}; const auto place = place_virtual_shadow(camera, sun);
    check(std::abs(along(place.right, place.up)) < 1.0e-6F && std::abs(along(place.right, place.forward)) < 1.0e-6F && along(place.forward, sun) < 0.0F, "the light looks away from the sun");
    for (std::uint32_t l = 0; l < kVirtualShadowLevels; ++l) for (const float v : place.camera[l]) check(std::abs(v / virtual_shadow_page_meters(l) - 0.5F * side) <= 0.51F, "the camera is in the middle of every level");
    check(along(camera, place.forward) > place.start + 0.3F * place.range && along(camera, place.forward) < place.start + 0.7F * place.range, "depths reach to both sides of the camera");

    VirtualShadowPages pages; pages.resize(4U, 2U); std::vector<std::uint32_t> bits(kVirtualShadowEntries / 32U);
    for (std::uint32_t x = 30; x < 35; ++x) mark(bits, 3, x, 31);
    auto work = pages.ask(bits, place, 1U);
    check(work.fits && work.wanted == 5U && work.fresh.size() == 5U && work.again.empty(), "new pages are drawn whole");
    for (const auto& p : work.fresh) {
        const auto map = pages.map(p, place, 0U); const std::uint32_t e = 3U * side * side + 31U * side + static_cast<std::uint32_t>(p.x - place.first[3][0]);
        check(pages.table()[e] == p.slot + 1U, "the table points at the page");
        check(map.atlas.x == (p.slot % 4U) * 256U && map.atlas.y == (p.slot / 4U) * 256U && map.atlas.width == 256U, "a page has its own place in the pool");
        // its middle, seen from the corner of the level as the shader sees it
        const Float3 r{map.snappedCenter.x - camera.x, map.snappedCenter.y - camera.y, map.snappedCenter.z - camera.z}; const float page = virtual_shadow_page_meters(3);
        const float x = (along(r, place.right) + place.camera[3][0]) / page, y = (-along(r, place.up) + place.camera[3][1]) / page;
        check(std::abs(x - (static_cast<float>(p.x - place.first[3][0]) + 0.5F)) < 0.01F && std::abs(y - 31.5F) < 0.01F, "a page is drawn where it is looked for");
    }
    work = pages.ask(bits, place, 1U); check(work.fresh.empty() && work.again.empty(), "nothing is drawn while nothing changes");
    work = pages.ask(bits, place, 2U); check(work.fresh.empty() && work.again.size() == 5U, "what moves is drawn again by itself");
    { std::size_t drawn = 0; for (int i = 0; i < 4; ++i) { work = pages.ask(bits, place, 2U, 7U, 4U); check(work.fresh.empty() && work.again.size() <= 2U, "swaying plants are drawn again by turns"); drawn += work.again.size(); for (std::uint32_t x = 30; x < 35; ++x) check(pages.table()[3U * side * side + 31U * side + x] != 0U, "pages stay in use until their turn"); } check(drawn == 5U, "every page has its turn"); }
    const auto aside = place_virtual_shadow({camera.x + 0.4F, camera.y, camera.z + 0.3F}, sun); check(aside.same_light(place), "pages outlive a step of the camera");
    std::fill(bits.begin(), bits.end(), 0U); for (std::uint32_t y = 0; y < 6; ++y) mark(bits, 5, 32, y);
    work = pages.ask(bits, place, 2U, 7U); check(work.fits && work.fresh.size() == 6U, "pages out of use make room"); for (std::size_t i = 0; i < 6; ++i) for (std::size_t k = 0; k < i; ++k) check(work.fresh[i].slot != work.fresh[k].slot, "no two pages share a place");
    for (std::uint32_t y = 6; y < 9; ++y) mark(bits, 5, 32, y);
    work = pages.ask(bits, place, 2U); check(!work.fits && work.wanted == 9U && work.fresh.empty(), "too many pages are refused");
    pages.forget(); std::fill(bits.begin(), bits.end(), 0U); mark(bits, 0, 1, 1); work = pages.ask(bits, place, 2U); check(work.fresh.size() == 1U, "forgotten pages are drawn anew");
    check(!place_virtual_shadow(camera, {0.4F, 0.71F, 0.5F}).same_light(place), "another sun needs other pages");
    std::cout << "dve_virtual_shadow_map_tests PASS\n"; return 0;
}
