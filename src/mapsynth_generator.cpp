#include "dve/mapsynth.hpp"

#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace dve {
namespace {
namespace fs = std::filesystem;

fs::path generator_path() {
    if (const auto* configured = std::getenv("DVE_MAPSYNTH_EXE"); configured && *configured) {
        const fs::path path(configured);
        if (path.is_absolute() && fs::is_regular_file(path)) return path;
        throw std::runtime_error("DVE_MAPSYNTH_EXE must name the MapSynth executable by absolute path");
    }
#if defined(_WIN32)
    std::wstring buffer(32768,L'\0');
    const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length && length < buffer.size()) {
        buffer.resize(length);
        const auto path = fs::path(buffer).parent_path() / "mapsynth.exe";
        if (fs::is_regular_file(path)) return path;
    }
#elif defined(__linux__)
    std::error_code ec;
    const auto exe = fs::read_symlink("/proc/self/exe",ec);
    if (!ec && fs::is_regular_file(exe.parent_path() / "mapsynth"))
        return exe.parent_path() / "mapsynth";
#endif
    throw std::runtime_error("Install MapSynth beside DVE or set DVE_MAPSYNTH_EXE");
}

void run_generator(const fs::path& executable, const MapSynthPreset& preset, unsigned size,
                   std::uint64_t seed, const fs::path& folder, const std::function<bool()>& cancelled) {
#if defined(_WIN32)
    std::wstring command = L"\"" + executable.wstring() + L"\" gen --mats " +
        fs::path(preset.generator).wstring() + L" --size " + std::to_wstring(size) +
        L" --seed " + std::to_wstring(seed) + L" --out \"" + folder.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                        nullptr,nullptr,&startup,&process))
        throw std::runtime_error("Could not start MapSynth");
    CloseHandle(process.hThread);
    DWORD wait;
    while ((wait = WaitForSingleObject(process.hProcess,40)) == WAIT_TIMEOUT) {
        if (cancelled()) {
            TerminateProcess(process.hProcess,1);
            WaitForSingleObject(process.hProcess,INFINITE);
            break;
        }
    }
    DWORD code = 1;
    const bool ok = wait == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess,&code) && code == 0;
    CloseHandle(process.hProcess);
#else
    std::vector<std::string> args{executable.string(),"gen","--mats",preset.generator,
        "--size",std::to_string(size),"--seed",std::to_string(seed),"--out",folder.string()};
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t process{};
    if (posix_spawn(&process,executable.c_str(),nullptr,nullptr,argv.data(),environ) != 0)
        throw std::runtime_error("Could not start MapSynth");
    int status = 0;
    pid_t done;
    while ((done=waitpid(process,&status,WNOHANG)) == 0 || (done < 0 && errno == EINTR)) {
        if (cancelled()) kill(process,SIGKILL);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    const bool ok = done == process && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
    if (!ok) throw std::runtime_error("MapSynth generation failed");
}
}

fs::path generate_mapsynth(std::size_t preset, unsigned size, std::uint64_t seed,
                          const fs::path& destination, const std::function<bool()>& cancelled) {
    if (preset >= mapsynth_presets.size() || (size != 512 && size != 1024 && size != 2048 && size != 4096))
        throw std::runtime_error("Invalid MapSynth surface or resolution");
    const auto exe = generator_path();
    const auto& selected = mapsynth_presets[preset];
    const auto name = std::string(selected.generator) + "-" + std::to_string(seed) + "-" + std::to_string(size);
    const auto directory = fs::absolute(destination);
    fs::create_directories(directory);
    fs::path folder = directory / name;
    for (unsigned attempt=1; !fs::create_directory(folder); ++attempt) {
        if (attempt > 10000) throw std::runtime_error("Could not allocate a MapSynth directory");
        folder = directory / (name + "-" + std::to_string(attempt));
    }
    run_generator(exe,selected,size,seed,folder,cancelled);
    const auto suffix = size == 512 ? "512" : std::to_string(size/1024) + "k";
    return folder / (std::string(selected.stem) + "_diff_" + suffix + ".png");
}
} // namespace dve
