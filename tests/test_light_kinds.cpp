#include "dve/render/light_kinds.hpp"
#include "../src/player/lamp_rows.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
float light(dve::Float3 c) { return 0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z; }
} // namespace

int main() {
    using namespace dve;
    using namespace dve::render;
    using Kind = RenderEnvironment::LightKind;
    using Sight = RenderEnvironment::Sight;
    // Names lead to the kind and back; a key reaches each of them and comes round again
    Kind kind = Kind::Scene; Sight sight = Sight::Visible;
    for (int i = 0; i < 10; ++i) {
        require(find_light_kind(light_kind_name(kind)) == kind && light_kind_names().find(light_kind_name(kind)) != std::string::npos, "light names");
        require(find_sight(sight_name(sight)) == sight && sight_names().find(sight_name(sight)) != std::string::npos, "sight names");
        kind = next_light_kind(kind); sight = next_sight(sight);
        require((kind == Kind::Scene) == (i == 9) && (sight == Sight::Visible) == (i == 9), "all are passed once");
    }
    require(!find_light_kind("sunshine") && !find_sight(""), "unknown names");

    const auto lit = [](Kind k, auto&& change) { RenderEnvironment e; e.sunIntensity = 2.0F; e.lightKind = k; change(e); use_light(e); std::string error; require(e.validate(&error), std::string(light_kind_name(k)) + ": " + error); return e; };
    const auto plain = [&](Kind k) { return lit(k, [](RenderEnvironment&) {}); };
    const RenderEnvironment scene = plain(Kind::Scene), sun = plain(Kind::Sunlight), moon = plain(Kind::Moonlight), stars = plain(Kind::Starlight), candle = plain(Kind::Candle), bulb = plain(Kind::Incandescent),
        led = plain(Kind::Led), lime = plain(Kind::Limelight), uv = plain(Kind::Ultraviolet), infrared = plain(Kind::Infrared);
    require(scene.sunIntensity == 2.0F && scene.lamp.strength == 0.0F && sun.sunIntensity == 2.0F, "the scene's own light stays");
    require(lit(Kind::Sunlight, [](RenderEnvironment& e) { e.sunIntensity = 0.0F; }).sunIntensity > 0.0F, "sunlight switches the sun on");
    require(moon.sunIntensity > 0.0F && moon.sunIntensity < 0.3F * sun.sunIntensity && stars.sunIntensity == 0.0F && light(stars.skyColor) > 0.0F, "night");
    require(moon.sunColor.z > moon.sunColor.x, "eyes see moonlight blue");
    const RenderEnvironment film = lit(Kind::Moonlight, [](RenderEnvironment& e) { e.nightBlue = 0.0F; });
    require(film.sunColor.x > film.sunColor.z, "a camera sees it a little warmer than sunlight");
    for (const RenderEnvironment* e : {&candle, &bulb, &led, &lime}) {
        require(e->sunIntensity == 0.0F && e->lamp.strength > 0.0F && std::abs(light(e->lamp.color) - 1.0F) < 0.01F, "lamps are as bright as white");
        require(e->lamp.coneDegrees > 0.0F && e->lamp.reachMeters > 0.0F && e->lamp.radiusMeters > 0.0F, "a lamp has a shape");
    }
    // Seen by the same camera, the cooler body is the redder one
    const auto same = [&](Kind k) { const Float3 c = lit(k, [](RenderEnvironment& e) { e.lightWhiteKelvin = 5000.0F; }).lamp.color; return c.x / std::max(c.z, 1.0e-4F); };
    require(same(Kind::Candle) > same(Kind::Incandescent) && same(Kind::Incandescent) > same(Kind::Limelight) && same(Kind::Limelight) > same(Kind::Led), "candle, bulb, limelight, LED from red to white");
    require(led.lamp.infrared >= 0.0F && led.lamp.infrared < 0.1F && candle.lamp.infrared < 0.0F, "LEDs give next to no infrared");
    require(lime.lamp.coneDegrees < led.lamp.coneDegrees && led.lamp.coneDegrees < candle.lamp.coneDegrees, "limelight is a spot");
    const RenderEnvironment own = lit(Kind::Candle, [](RenderEnvironment& e) { e.lamp.atEye = false; e.lamp.place = {1.0F, 2.0F, 3.0F}; e.lamp.reachMeters = 7.0F; e.lightLevel = 2.0F; });
    require(own.lamp.place.y == 2.0F && own.lamp.beside.x == 0.0F && own.lamp.reachMeters == 7.0F && own.lamp.strength > 1.9F * candle.lamp.strength, "a scene's own lamp settings stay");
    float least = 1.0e9F, most = 0.0F;
    for (int i = 0; i < 200; ++i) { const float s = lit(Kind::Candle, [&](RenderEnvironment& e) { e.lightingTimeSeconds = 0.05 * i; }).lamp.strength; least = std::min(least, s); most = std::max(most, s); }
    require(most > 1.03F * least && least > 0.7F * most, "a candle flickers without going out");
    require(uv.blackLight.strength > 0.0F && uv.sunIntensity == 0.0F && light(uv.skyColor) < 0.01F, "black light in the dark");
    require(light(uv.fogColor) < 0.01F && light(moon.fogColor) < 0.2F && light(sun.fogColor) == light(scene.fogColor), "mist is dark at night");
    require(infrared.vision.sight == Sight::Infrared && infrared.sunIntensity == 2.0F, "infrared keeps the light and changes the eye");
    require(lit(Kind::Infrared, [](RenderEnvironment& e) { e.vision.sight = Sight::Aerochrome; }).vision.sight == Sight::Aerochrome, "an infrared eye stays");
    // More lamps shine beside any kind, by day too, and take nothing from it
    const auto two = [](RenderEnvironment& e) { e.moreLamps[1].kind = Kind::Candle; e.moreLamps[1].level = 2.0F; e.moreLamps[1].lamp.atEye = false; };
    const RenderEnvironment day = lit(Kind::Sunlight, two), dark = lit(Kind::Moonlight, two);
    require(day.sunIntensity == sun.sunIntensity && dark.sunIntensity == moon.sunIntensity && day.more_lamps() == 1U, "more lamps leave the sun alone");
    require(day.moreLamps[1].lamp.strength > 0.0F && day.moreLamps[1].lamp.reachMeters > 0.0F && day.moreLamps[0].lamp.strength == 0.0F && day.lamp.strength == 0.0F, "only the lamp that was asked for");
    RenderEnvironment wrong; wrong.moreLamps[0].kind = Kind::Moonlight; require(!wrong.validate(), "a moon is not a lamp");
    wrong = {}; wrong.shadowTaps = 2U; require(!wrong.validate(), "too few taps"); wrong = {}; wrong.screenShadowMeters = -1.0F; require(!wrong.validate(), "contact shadows have a length");
    wrong = {}; wrong.cloudSteps = 2.0F; require(!wrong.validate(), "too few steps through clouds"); wrong.cloudSteps = 300.0F; require(!wrong.validate(), "too many steps through clouds"); wrong.cloudSteps = 4.0F; require(wrong.validate(), "four steps are enough");
    { // weather: every sky has its name, dials have ends, a list changes only what it names
        for (std::uint32_t sky = 0; sky <= kWeatherAuto; ++sky) require(find_weather_sky(weather_sky_name(sky)) == sky, "the name of a sky finds it");
        require(!find_weather_sky("frogs") && !weather_preset({}) && weather_preset(WeatherSettings{.sky = 1U}).has_value(), "unknown skies");
        for (const WeatherDial& dial : kWeatherDials) {
            wrong = {}; wrong.weather.*dial.value = dial.high; require(wrong.validate(), "a dial reaches its end");
            wrong.weather.*dial.value = dial.high + 0.1F; require(!wrong.validate(), "a dial has an end"); wrong.weather.*dial.value = dial.low - 0.1F; require(!wrong.validate(), "a dial has a beginning");
        }
        wrong = {}; wrong.weather.sky = kWeatherAuto + 1U; require(!wrong.validate(), "no such sky");
        WeatherSettings w; std::string why;
        require(set_weather_dials(w, "cover=0.6,rain=0.3") && w.cover == 0.6F && w.rain == 0.3F && w.wind == 1.0F, "a list of dials");
        const WeatherSettings kept = w;
        for (const char* bad : {"cover", "cover=", "cover=wet", "frogs=1", "wind=0.5,cover=9"}) require(!set_weather_dials(w, bad, &why) && !why.empty() && w == kept, "a wrong list changes nothing");
    }
    wrong = {}; wrong.gemLight = 9.0F; require(!wrong.validate(), "light through gems has an end"); wrong = {}; wrong.gemLightTexels = 32U; require(!wrong.validate(), "too few texels for light through gems"); wrong = {}; wrong.gemLight = 0.0F; wrong.gemLightTexels = 512U; require(wrong.validate(), "black shadows of gems are allowed");
    wrong = {}; wrong.fieldShadowMeters = -1.0F; require(!wrong.validate(), "field shadows have a length"); wrong = {}; wrong.fieldCellMeters = 0.0F; require(!wrong.validate(), "cells have a size"); wrong = {}; wrong.blobShadows = 2.0F; require(!wrong.validate(), "spots are at most black");
    { // A wide lamp cone is still a spot (clamped to a hemisphere); only the
      // -1 sentinel (cone >= 179 degrees) is omni.
        using dve::player::lamp_spot_angle;
        const float pi = 3.14159265F;
        require(!lamp_spot_angle(-1.0F), "omni sentinel has no spot angle");
        require(lamp_spot_angle(0.0F) == pi, "90 degree cone is a hemisphere spot");
        require(lamp_spot_angle(-0.5F) == pi, "120 degree cone clamps to a hemisphere");
        const auto narrow = lamp_spot_angle(0.5F);
        require(narrow && std::abs(*narrow - 2.0F * pi / 3.0F) < 1.0e-5F, "60 degree cone keeps its angle");
    }
    std::cout << "dve_light_kinds_tests PASS\n";
}
