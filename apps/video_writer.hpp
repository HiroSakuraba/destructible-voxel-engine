// dve_player --record: every frame goes to ffmpeg (which must be on the PATH) and comes out as a video file.
#pragma once
#include "dve/player/frame_image.hpp"
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <string>

namespace dve::player {

class VideoWriter {
public:
    VideoWriter() = default;
    VideoWriter(const VideoWriter&) = delete;
    VideoWriter& operator=(const VideoWriter&) = delete;
    ~VideoWriter() { if (pipe_ != nullptr) (void)end(); }

    // The first frame sets the size; later frames of another size are refused.
    bool write(const std::filesystem::path& file, unsigned framesPerSecond, const Rgba8Image& frame, std::string& error) {
        if (!frame.valid()) { error = "there is no frame to record"; return false; }
        if (pipe_ == nullptr) {
            const std::string name = file.string();
            // The name goes into a command line, so characters a shell reads are refused.
#if defined(_WIN32)
            const bool shellish = name.find_first_of("\"'`$%&|<>;!^\n\r") != std::string::npos;
#else
            const bool shellish = name.find_first_of("\"'`$%&|<>;!^\\\n\r") != std::string::npos; // a backslash could escape the closing quote
#endif
            if (name.empty() || name.front() == '-' || shellish) { error = "the video file name cannot hold quotes or shell characters"; return false; }
            width_ = frame.width; height_ = frame.height;
            const std::string command = "ffmpeg -hide_banner -loglevel error -y -f rawvideo -pix_fmt rgba -s " + std::to_string(width_) + "x" + std::to_string(height_) +
                                        " -r " + std::to_string(framesPerSecond) + " -i - -vf \"pad=ceil(iw/2)*2:ceil(ih/2)*2\" -pix_fmt yuv420p -crf 18 \"" + name + "\"";
#if defined(_WIN32)
            pipe_ = _popen(command.c_str(), "wb");
#else
            std::signal(SIGPIPE, SIG_IGN); // a missing ffmpeg must be an error message, not the end of the game
            pipe_ = popen(command.c_str(), "w");
#endif
            if (pipe_ == nullptr) { error = "ffmpeg could not be started"; return false; }
        }
        if (frame.width != width_ || frame.height != height_) { error = "the picture changed size"; return false; }
        if (std::fwrite(frame.pixels.data(), 1U, frame.pixels.size(), pipe_) != frame.pixels.size()) { error = "ffmpeg stopped taking frames (is it on the PATH, and can the file be written?)"; return false; }
        return true;
    }
    // Finishes the file. False when ffmpeg reported a failure.
    bool end() {
        if (pipe_ == nullptr) return false;
#if defined(_WIN32)
        const int result = _pclose(pipe_);
#else
        const int result = pclose(pipe_);
#endif
        pipe_ = nullptr;
        return result == 0;
    }
    [[nodiscard]] bool open() const noexcept { return pipe_ != nullptr; }

private:
    std::FILE* pipe_{};
    std::uint32_t width_{}, height_{};
};

} // namespace dve::player
