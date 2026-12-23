#include "dve/render/blackbody.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
float luminance(dve::Float3 c) { return 0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z; }
} // namespace

int main() {
    using namespace dve;
    using namespace dve::render;
    // Without white balance, the CIE chromaticity of a 6504 K body is near the daylight white, so
    // its channels are close to equal; the well-known sRGB of 1900 K candlelight is far from it.
    const Float3 daylight = blackbody_rgb(6504.0F, false, 0.0F);
    require(std::abs(daylight.x / daylight.y - 1.0F) < 0.08F && std::abs(daylight.z / daylight.y - 1.0F) < 0.08F, "6504 K is near white");
    require(std::abs(luminance(blackbody_rgb(1500.0F, false, 0.0F)) - 1.0F) < 0.01F, "1500 K has unit luminance");
    // A camera balanced for a colour temperature sees that body as neutral.
    const Float3 balanced = blackbody_rgb(5000.0F, false, 5000.0F);
    require(std::abs(balanced.x / balanced.y - 1.0F) < 0.02F && std::abs(balanced.z / balanced.y - 1.0F) < 0.02F, "white balance");
    // Wien side: visible light climbs far faster than T^4.
    require(luminance(blackbody_rgb(2000.0F)) > 12.0F * luminance(blackbody_rgb(1500.0F)), "steep in temperature");

    const BlackbodyTable& table = blackbody_table();
    float previous = -1.0F;
    for (float kelvin = 700.0F; kelvin <= 2500.0F; kelvin += 50.0F) {
        const Float3 c = sample_blackbody_table(table, kelvin), exact = blackbody_rgb(kelvin);
        require(c.x >= c.y && c.y >= c.z, "flames are red over green over blue");
        require(luminance(c) > previous, "brighter when hotter");
        previous = luminance(c);
        if (kelvin >= 1200.0F) require(std::abs(luminance(c) - luminance(exact)) < 0.02F * luminance(exact), "table matches the spectrum");
    }
    require(luminance(sample_blackbody_table(table, 300.0F)) == 0.0F && luminance(blackbody_rgb(NAN)) == 0.0F, "cold is dark");
    std::cout << "dve_blackbody_tests PASS\n";
}
