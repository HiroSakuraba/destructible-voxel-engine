// Scene looks: every one is a valid light in both makes, they leave nothing of each other behind, and the names are read back.
#include "dve/game_ui.hpp"
#include "dve/scene_looks.hpp"

#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("CHECK failed: ") + #x + " at " + std::to_string(__LINE__)); } while (false)

int main() {
    using namespace dve;
    try {
        std::set<std::string> names;
        for (std::size_t i = 0; i < kSceneLooks.size(); ++i) {
            const std::string name = kSceneLooks[i].name;
            CHECK(names.insert(name).second && find_scene_look(name) == i && scene_look_names().find(name) != std::string::npos);
            RenderEnvironment game, film; game.sunDirection = film.sunDirection = {0.5F, 0.7F, -0.4F};
            const float compass = std::atan2(game.sunDirection.x, game.sunDirection.z);
            apply_scene_look(i, LookMake::Game, game); apply_scene_look(i, LookMake::Film, film);
            std::string error;
            CHECK(game.validate(&error) && film.validate(&error));
            // The same light in both makes; the film one takes more pains over it
            CHECK(game.sunIntensity == film.sunIntensity && game.exposure == film.exposure && game.weather == film.weather);
            CHECK(film.shadowTaps > game.shadowTaps && film.ambientOcclusionSamples > game.ambientOcclusionSamples);
            CHECK(std::abs(std::atan2(game.sunDirection.x, game.sunDirection.z) - compass) < 1.0e-4F);
            // After any other look it is the same as from the start
            for (std::size_t j = 0; j < kSceneLooks.size(); ++j) {
                RenderEnvironment after; after.sunDirection = {0.5F, 0.7F, -0.4F};
                apply_scene_look(j, LookMake::Film, after); apply_scene_look(i, LookMake::Game, after);
                CHECK(after.exposure == game.exposure && after.weather == game.weather && after.studioLamps == game.studioLamps && after.lightKind == game.lightKind);
                CHECK(after.fogDensityPerMeter == game.fogDensityPerMeter && after.volumetricFogDensityPerMeter == game.volumetricFogDensityPerMeter && after.fogHeightFalloffPerMeter == game.fogHeightFalloffPerMeter);
                CHECK(after.shadowStrength == game.shadowStrength && after.shadowFilter == game.shadowFilter && after.atmosphereMieScale == game.atmosphereMieScale && after.skyMode == game.skyMode);
                CHECK(after.bloomIntensity == game.bloomIntensity && after.tonemapOperator == game.tonemapOperator && after.screenShadowMeters == game.screenShadowMeters);
            }
        }
        std::size_t look{}; LookMake make{};
        CHECK(parse_scene_look("golden-hour", look, make) && make == LookMake::Game && std::string(kSceneLooks[look].name) == "golden-hour");
        CHECK(parse_scene_look("studio:film", look, make) && make == LookMake::Film && parse_scene_look("studio:game", look, make) && make == LookMake::Game);
        CHECK(!parse_scene_look("studio:best", look, make) && !parse_scene_look("nothing", look, make) && !parse_scene_look("", look, make));

        ui::GameSettings settings; settings.look = "pink-cloud-sea:film";
        const auto read = ui::GameSettings::parse(settings.serialize());
        CHECK(read && read->look == settings.look && !ui::GameSettings::parse("DVE_GAME_SETTINGS=2\nrender.look=nothing\n"));
        // What the reader refuses, validate() refuses before it is written; "none" is the word the editor uses
        std::string why; settings.look = "nothing"; CHECK(!settings.validate(&why) && why == "unknown look");
        settings.look = "studio:best"; CHECK(!settings.validate());
        for (const SceneLook& one : kSceneLooks) { settings.look = one.name; CHECK(settings.validate() && ui::GameSettings::parse(settings.serialize())); }
        const auto none = ui::GameSettings::parse("DVE_GAME_SETTINGS=2\nrender.look=none\n");
        CHECK(none && none->look.empty() && !ui::GameSettings::parse("DVE_GAME_SETTINGS=2\nrender.look=\n"));
        CHECK(ui::GameSettings{}.serialize().find("render.look") == std::string::npos);
        std::cout << "scene looks tests passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "dve_scene_looks_tests: " << e.what() << '\n'; return 1; }
}
