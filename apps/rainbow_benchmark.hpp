#pragma once

#include "dve/player/player_renderer.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace rainbow {

struct Trial {
    std::string title;
    unsigned warmup{};
    std::vector<double> frames, gpu;
    dve::player::PlayerBenchmarkInfo info;
    int phase{};
    bool cancelled{};
};

using Play = int (*)(int, char**, Trial*);
int benchmark(int argc, char** argv, const std::filesystem::path& directory,
              const std::string& build, Play play);

} // namespace rainbow
