#include "dve/render/light_kinds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "dve/render/blackbody.hpp"

namespace dve::render {
namespace {

using Kind = RenderEnvironment::LightKind;
using Sight = RenderEnvironment::Sight;

constexpr std::array<std::string_view, 10> kKinds{"scene", "sunlight", "moonlight", "starlight", "led", "limelight", "incandescent", "candle", "uv", "infrared"};
constexpr std::array<std::string_view, 10> kSights{"eye", "infrared", "aerochrome", "false-color", "night", "night-white", "heat", "heat-black", "heat-iron", "heat-rainbow"};

// Lamps. Colour temperatures: candle 1850-2000 K, light bulbs 2400-3300 K, LED 2700-6500 K (docs/VEGETATION.md); for limelight only estimates exist.
struct LampKind { float kelvin, cone, reach, radius, right, up, ahead, flicker, infrared; };
constexpr LampKind kLed{5000.0F, 60.0F, 3.2F, 0.020F, 0.45F, 0.35F, 0.0F, 0.0F, 0.02F};          // next to no infrared
constexpr LampKind kLimelight{2800.0F, 15.0F, 7.0F, 0.010F, 1.60F, 1.10F, 0.0F, 0.0F, -1.0F};    // a small glowing stone behind a lens
constexpr LampKind kBulb{2700.0F, 180.0F, 2.4F, 0.030F, 0.80F, 0.80F, 0.6F, 0.0F, -1.0F};
constexpr LampKind kCandle{1900.0F, 180.0F, 1.4F, 0.008F, 0.35F, -0.15F, 0.8F, 0.12F, -1.0F};

template <class Names> std::string joined(const Names& names) { std::string all; for (const auto n : names) { if (!all.empty()) all += ", "; all += n; } return all; }
Float3 times(Float3 c, float k) noexcept { return {c.x * k, c.y * k, c.z * k}; }

// A colour temperature as a camera set to `white` shows it, as bright as white
Float3 lamp_color(float kelvin, float white) noexcept {
    const Float3 c = blackbody_rgb(kelvin, false, white); const float light = 0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z;
    return light > 0.0F ? times(c, 1.0F / light) : Float3{1.0F, 1.0F, 1.0F};
}

} // namespace

std::string_view light_kind_name(Kind kind) noexcept { return kKinds[std::min<std::size_t>(static_cast<std::size_t>(kind), kKinds.size() - 1U)]; }
std::optional<Kind> find_light_kind(std::string_view name) noexcept { const auto at = std::find(kKinds.begin(), kKinds.end(), name); if (at == kKinds.end()) return std::nullopt; return static_cast<Kind>(at - kKinds.begin()); }
std::string light_kind_names() { return joined(kKinds); }
Kind next_light_kind(Kind kind) noexcept { return static_cast<Kind>((static_cast<std::size_t>(kind) + 1U) % kKinds.size()); }
std::string_view sight_name(Sight sight) noexcept { return kSights[std::min<std::size_t>(static_cast<std::size_t>(sight), kSights.size() - 1U)]; }
std::optional<Sight> find_sight(std::string_view name) noexcept { const auto at = std::find(kSights.begin(), kSights.end(), name); if (at == kSights.end()) return std::nullopt; return static_cast<Sight>(at - kSights.begin()); }
std::string sight_names() { return joined(kSights); }
Sight next_sight(Sight sight) noexcept { return static_cast<Sight>((static_cast<std::size_t>(sight) + 1U) % kSights.size()); }

void use_light(RenderEnvironment& e) noexcept {
    const float level = e.lightLevel; float white = 5000.0F; // what the camera takes for white
    const auto night = [&](Float3 sky, Float3 ground) { e.skyMode = SkyMode::Colors; e.studioLamps = e.jewelLamps = e.lightBox = false; e.skyColor = sky; e.groundColor = ground; e.aerialPerspectiveScale = 0.0F; e.fogColor = times(sky, 0.8F); };
    const auto settle = [&](RenderEnvironment::Lamp& l, const LampKind& k, float bright) {
        const float kelvin = l.kelvin > 0.0F ? l.kelvin : k.kelvin;
        l.color = lamp_color(kelvin, e.lightWhiteKelvin > 0.0F ? e.lightWhiteKelvin : white); // eyes and cameras get used to most of the colour
        if (l.coneDegrees <= 0.0F) l.coneDegrees = k.cone;
        if (l.reachMeters <= 0.0F) l.reachMeters = k.reach;
        if (l.radiusMeters <= 0.0F) l.radiusMeters = k.radius;
        if (l.atEye && l.beside.x == 0.0F && l.beside.y == 0.0F && l.beside.z == 0.0F) l.beside = {k.right, k.up, k.ahead};
        if (l.infrared < 0.0F) l.infrared = k.infrared;
        const float t = e.lightingTimeSeconds, shake = k.flicker * (0.55F * std::sin(t * 9.1F) * std::sin(t * 2.3F + 1.0F) + 0.45F * std::sin(t * 23.7F + 0.6F) * std::sin(t * 5.1F));
        l.strength = std::numbers::pi_v<float> * bright * (1.0F + shake);
    };
    const auto lamp = [&](const LampKind& k) {
        RenderEnvironment::Lamp& l = e.lamp; white = std::clamp((l.kelvin > 0.0F ? l.kelvin : k.kelvin) * 1.35F, 2500.0F, 5000.0F); settle(l, k, level);
        e.sunIntensity = 0.0F; night(times(l.color, 0.035F * e.lightFill * level), times(l.color, 0.050F * e.lightFill * level)); // what comes back from everything around
    };
    switch (e.lightKind) {
        case Kind::Scene: break;
        case Kind::Sunlight: if (!(e.sunIntensity > 0.0F)) e.sunIntensity = 1.0F; e.sunIntensity *= level; break;
        case Kind::Moonlight: {
            // Moonlight is a little redder than sunlight (about 4100 K); what makes it look blue is the eye in the dark
            const Float3 own = lamp_color(4100.0F, 5000.0F), blue{0.50F, 0.76F, 1.35F}; const float b = std::clamp(e.nightBlue, 0.0F, 1.0F);
            e.sunColor = {std::lerp(own.x, blue.x, b), std::lerp(own.y, blue.y, b), std::lerp(own.z, blue.z, b)}; e.sunIntensity = 0.36F * level;
            night({0.0640F * level, 0.0920F * level, 0.1500F * level}, {0.0300F * level, 0.0370F * level, 0.0500F * level}); break;
        }
        case Kind::Starlight: e.sunIntensity = 0.0F; night({0.0600F * level, 0.0740F * level, 0.1000F * level}, {0.0240F * level, 0.0270F * level, 0.0310F * level}); break;
        case Kind::Led: lamp(kLed); break;
        case Kind::Limelight: lamp(kLimelight); break;
        case Kind::Incandescent: lamp(kBulb); break;
        case Kind::Candle: lamp(kCandle); break;
        case Kind::Ultraviolet: e.sunIntensity = 0.0F; night({0.0006F, 0.0005F, 0.0009F}, {0.0006F, 0.0005F, 0.0006F}); if (!(e.blackLight.strength > 0.0F)) e.blackLight.strength = 4.0F; e.blackLight.strength *= level; break;
        case Kind::Infrared: if (e.vision.sight == Sight::Visible) e.vision.sight = Sight::Infrared; break;
    }
    for (auto& m : e.moreLamps) {
        if (m.kind == Kind::Led) settle(m.lamp, kLed, m.level); else if (m.kind == Kind::Limelight) settle(m.lamp, kLimelight, m.level);
        else if (m.kind == Kind::Incandescent) settle(m.lamp, kBulb, m.level); else if (m.kind == Kind::Candle) settle(m.lamp, kCandle, m.level); else m.lamp.strength = 0.0F;
    }
}

} // namespace dve::render
