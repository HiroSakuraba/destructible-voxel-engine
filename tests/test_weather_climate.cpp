// Weather that chooses itself (dve/weather_climate.hpp): plausible air, likely clouds, valid settings, always the same for the same place and time.
#include "dve/weather_climate.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
void require(bool ok, const std::string& what) { if (!ok) { std::fprintf(stderr, "dve_weather_climate_tests: %s\n", what.c_str()); std::exit(1); } }
bool near(float a, float b, float by) { return std::abs(a - b) <= by; }
} // namespace

int main(int argc, char**) {
    using namespace dve; using ::rtp::atmo::WeatherPreset;
    const auto place = [](float latitude, float sea, float day = 196.0F) { WeatherSettings w; w.sky = kWeatherAuto; w.latitude = latitude; w.sea = sea; w.day = day; return w; };
    const auto odd = [](const std::array<float, kCloudKinds>& odds, CloudKind kind) { return odds[static_cast<std::size_t>(kind)]; };
    if (argc > 1) { // what is likely where
        struct Where { const char* name; WeatherSettings w; }; std::vector<Where> all{{"rain forest", place(-3.0F, 0.0F)}, {"tropical sea", place(5.0F, 1.0F)}, {"desert", place(25.0F, 0.0F)}, {"trade-wind sea", place(24.0F, 1.0F)}, {"midwest July", place(42.0F, 0.0F)}, {"midwest January", place(42.0F, 0.0F, 15.0F)},
            {"stormy sea 58 S", place(-58.0F, 1.0F)}, {"Arctic summer sea", place(80.0F, 1.0F)}, {"polar winter", place(70.0F, 0.0F, 15.0F)}, {"high range", place(40.0F, 0.0F)}};
        all.back().w.altitude = 3000.0F; all.back().w.mountains = 1.0F;
        std::printf("%-18s %5s %4s %6s %5s |", "at noon", "C", "RH", "base", "cover"); for (const char* k : kCloudKindNames) std::printf(" %6.6s", k); std::printf("\n");
        for (const auto& [name, w] : all) { const Air a = air_of(w, 0.7F, 0.0F); const auto odds = cloud_odds(w, a, 0.7F); std::printf("%-18s %5.1f %4.0f %6.0f %5.2f |", name, a.celsius, 100.0F * a.humidity, a.heapBase, a.cover); for (const float o : odds) std::printf(" %5.0f%%", 100.0F * o); std::printf("\n"); }
        for (const auto& [name, w] : all) { std::printf("%-18s", name); for (int i = 0; i < 12; ++i) std::printf(" %s", weather_sky_name(auto_weather(w, 300.0 * i, 0.7F).settings.sky)); std::printf("\n"); }
    }

    require(near(dew_point_celsius(20.0F, 1.0F), 20.0F, 0.01F) && near(dew_point_celsius(20.0F, 0.5F), 9.3F, 0.2F), "dew point");
    require(cover_of_humidity(0.5F, 0.0F) == 0.0F && near(cover_of_humidity(0.9F, 0.0F), 1.0F, 0.001F) && cover_of_humidity(0.7F, 0.0F) < cover_of_humidity(0.8F, 0.0F), "humid air is cloudy");
    { // the air of some places
        const Air equator = air_of(place(0.0F, 1.0F), 0.7F, 0.0F), town = air_of(place(45.0F, 0.0F), 0.7F, 0.0F), winter = air_of(place(45.0F, 0.0F, 15.0F), 0.7F, 0.0F), south = air_of(place(-45.0F, 0.0F, 15.0F), 0.7F, 0.0F), desert = air_of(place(25.0F, 0.0F), 0.7F, 0.0F), pole = air_of(place(85.0F, 1.0F, 15.0F), -0.4F, 0.0F);
        require(near(equator.celsius, 26.0F, 2.0F) && near(town.celsius, 24.0F, 5.0F) && winter.celsius < 2.0F && south.celsius > winter.celsius + 5.0F && pole.celsius < -20.0F, "temperatures of latitudes and seasons");
        require(equator.humidity > 0.7F && desert.humidity > 0.15F && desert.humidity < 0.6F, "humidity of the sea and of deserts");
        require(equator.heapBase > 350.0F && equator.heapBase < 900.0F && town.heapBase > 700.0F && town.heapBase < 2200.0F && desert.heapBase > 1.4F * town.heapBase, "clouds begin higher where the air is dry");
        require(equator.tropopause > 16000.0F && near(pole.tropopause, 9000.0F, 300.0F) && near(town.ice, 9500.0F, 10.0F) && equator.ice > 13000.0F && near(equator.middleHigh, 8000.0F, 1.0F) && near(pole.middleHigh, 4000.0F, 1.0F), "levels of the clouds");
        WeatherSettings high = place(45.0F, 0.0F); high.altitude = 3000.0F; require(near(air_of(high, 0.7F, 0.0F).celsius, town.celsius - 19.5F, 0.6F), "6.5 degrees colder for each kilometre");
        WeatherSettings own = place(45.0F, 0.0F); own.temperature = 30.0F; own.humidity = 0.5F; const Air set = air_of(own, 0.7F, 0.0F); require(near(set.celsius, 30.0F, 0.01F) && near(set.humidity, 0.5F, 0.01F) && near(set.heapBase, 125.0F * (30.0F - 18.4F), 40.0F), "a place with its own air");
    }
    { // which clouds are likely
        const auto odds = [&](const WeatherSettings& w, float sun) { return cloud_odds(w, air_of(w, sun, 0.0F), sun); };
        const auto rainforest = odds(place(0.0F, 0.0F), 0.7F), north = odds(place(58.0F, 0.0F), 0.7F), desert = odds(place(25.0F, 0.0F), 0.7F), ocean = odds(place(50.0F, 1.0F), 0.7F), land = odds(place(50.0F, 0.0F), 0.7F);
        for (const auto& o : {rainforest, north, desert, ocean, land}) { float all = 0.0F; for (const float v : o) { require(v >= 0.0F, "no odds below 0"); all += v; } require(near(all, 1.0F, 1.0e-4F), "odds make 1"); }
        require(odd(rainforest, CloudKind::Cumulonimbus) > 3.0F * odd(north, CloudKind::Cumulonimbus), "thunderstorms belong to the tropics"); require(odd(north, CloudKind::Nimbostratus) > 4.0F * odd(rainforest, CloudKind::Nimbostratus), "long rain to the north");
        require(odd(desert, CloudKind::Clear) > 0.5F && odd(ocean, CloudKind::Clear) < 0.1F, "deserts are clear, seas hardly ever"); require(odd(ocean, CloudKind::Stratus) > odd(land, CloudKind::Stratus), "low decks lie over the sea");
        require(odd(odds(place(35.0F, 0.0F), 0.7F), CloudKind::Cumulus) > 3.0F * odd(odds(place(35.0F, 0.0F), -0.4F), CloudKind::Cumulus), "heaps over land need the sun");
        WeatherSettings dry = place(45.0F, 0.0F), humid = dry; dry.humidity = 0.35F; humid.humidity = 0.95F; const auto a = odds(dry, 0.7F), b = odds(humid, 0.7F);
        require(odd(a, CloudKind::Clear) > 0.5F && odd(b, CloudKind::Clear) < 0.02F && odd(b, CloudKind::Nimbostratus) + odd(b, CloudKind::Cumulonimbus) > 5.0F * (odd(a, CloudKind::Nimbostratus) + odd(a, CloudKind::Cumulonimbus)), "humidity brings clouds and rain");
    }
    // Everything that it chooses can be drawn, suits the light, and stands where such clouds stand
    std::array<int, kWeatherSkies> seen{}; std::array<int, kCloudKinds> kinds{}; int raining = 0, all = 0;
    for (int n = 0; n < 60000; ++n) {
        const auto roll = [&](std::uint32_t what) { return climate_detail::dice(static_cast<std::uint32_t>(n), 5U, what); };
        WeatherSettings w = place(180.0F * roll(1U) - 90.0F, roll(2U) < 0.5F ? 0.0F : 1.0F, 365.0F * roll(3U)); w.seed = static_cast<float>(n % 9999); w.mountains = roll(4U) < 0.2F ? roll(5U) : 0.0F; if (roll(6U) < 0.2F && w.sea == 0.0F) w.altitude = 5000.0F * roll(7U); if (roll(8U) < 0.2F) w.humidity = roll(9U); if (roll(10U) < 0.1F) w.temperature = 130.0F * roll(11U) - 80.0F;
        const float sun = 2.0F * roll(12U) - 1.0F; const double when = 300.0 * n; const AutoWeather out = auto_weather(w, when, sun); std::string why;
        require(validate_weather(out.settings, &why), "valid settings: " + why); require(out.settings.sky >= 1U && out.settings.sky <= kWeatherSkies, "a sky with a name");
        const auto sky = *weather_preset(out.settings); ++seen[out.settings.sky - 1U]; ++kinds[static_cast<std::size_t>(out.kind)]; ++all; raining += out.settings.rain > 0.0F;
        require(std::isfinite(out.baseMeters) && out.baseMeters >= 120.0F, "clouds are off the ground");
        require(near(out.baseMeters, ::rtp::atmo::get_weather_preset(sky).cloud_base_m * out.settings.height, 1.0F), "the base it names is the base that is drawn"); require(!(out.settings.rain > 0.0F) || out.air.celsius >= 0.0F, "it does not rain in frost");
        const bool evening = sky == WeatherPreset::SunsetTower || sky == WeatherPreset::CloudSea || sky == WeatherPreset::GoldenCloudSea || sky == WeatherPreset::Virga; require(!evening || (sun >= -0.06F && sun < 0.24F), "evening skies come in the evening"); require(sky != WeatherPreset::SilverTower || sun < -0.06F, "moonlit towers at night");
        if (out.kind == CloudKind::Altocumulus && w.altitude == 0.0F) require(out.baseMeters >= 2000.0F && out.baseMeters <= 8000.0F, "middle clouds stand at middle height");
        if (out.kind == CloudKind::High && w.altitude == 0.0F && sky != WeatherPreset::Nacreous) require(out.baseMeters >= 3000.0F && out.baseMeters <= 18000.0F, "ice clouds stand high");
        require(sky != WeatherPreset::Nacreous || std::abs(w.latitude) > 58.0F, "mother-of-pearl clouds need a polar winter");
        if (n % 50 == 0) { const AutoWeather again = auto_weather(w, when + 0.4 * 300.0, sun); require(again.settings == out.settings, "a spell lasts"); require(auto_weather(w, when + 300.0, sun).settings.seed != out.settings.seed, "then another one comes"); }
    }
    for (std::uint32_t k = 0; k < kWeatherSkies; ++k) require((seen[k] > 0) != (static_cast<WeatherPreset>(k) == WeatherPreset::Dusk), std::string("every sky but dusk, which moves the sun, comes at some time: ") + weather_sky_name(k + 1U));
    require(raining * 100 > 2 * all && raining * 100 < 25 * all, "it rains now and then: " + std::to_string(100.0 * raining / all) + " %");
    for (const int k : kinds) require(k * 100 > all && k * 100 < 45 * all, "no kind of cloud is missing or rules alone");
    // Over the whole Earth, all day and all year, every kind has about the share that observers saw
    constexpr std::array<std::array<float, kCloudKinds>, 2> kSeen{{{22.0F, 5.0F, 12.0F, 5.0F, 4.0F, 5.0F, 4.0F, 17.0F, 22.0F}, {3.0F, 13.0F, 22.0F, 13.0F, 6.0F, 5.0F, 6.0F, 18.0F, 12.0F}}};
    for (std::uint32_t sea = 0; sea < 2U; ++sea) {
        std::array<double, kCloudKinds> sum{}; constexpr int many = 30000; double measured = 0.0; for (const float v : kSeen[sea]) measured += v;
        for (int n = 0; n < many; ++n) {
            const auto roll = [&](std::uint32_t what) { return climate_detail::dice(static_cast<std::uint32_t>(n), 9U + sea, what); };
            WeatherSettings w = place(std::asin(2.0F * roll(1U) - 1.0F) * 57.29578F, static_cast<float>(sea), 365.0F * roll(2U)); w.seed = static_cast<float>(n % 9999); if (sea == 0U && roll(4U) < 0.25F) w.altitude = 3000.0F * roll(5U);
            const auto odds = auto_weather(w, 300.0 * n, std::cos(w.latitude / 57.29578F) * std::cos(6.2831853F * roll(3U))).odds; for (std::size_t k = 0; k < kCloudKinds; ++k) sum[k] += odds[k];
        }
        for (std::size_t k = 0; k < kCloudKinds; ++k) { const double here = sum[k] / many, there = kSeen[sea][k] / measured; if (argc > 1) std::printf("%s %-14s %4.1f %%, seen %4.1f %%\n", sea ? "sea " : "land", kCloudKindNames[k], 100.0 * here, 100.0 * there); require(here < 1.6 * there + 0.01 && here > there / 1.6 - 0.01, std::string("as common as observers saw: ") + kCloudKindNames[k] + " " + std::to_string(here)); }
    }
    { // what is set counts
        WeatherSettings w = place(45.0F, 0.0F); w.rain = 0.4F; w.cover = 0.0F; const auto s = auto_weather(w, 0.0, 0.7F).settings; require(s.rain == 0.4F && s.cover == 0.0F, "dials change what was chosen");
        WeatherSettings named; named.sky = 9U; require(weather_now(named, 100.0, 0.7F) == named && weather_now(w, 0.0, 0.7F) == s, "a named sky stays as it is");
    }
    std::puts("weather climate tests passed");
}
