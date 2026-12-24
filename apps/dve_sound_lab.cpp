// dve_sound_lab: tune procedural sounds by ear. Presets on the left, every parameter of the
// selected sound as a slider on the right, live through DVE's mixer. Files are .dveproc patches
// and WAVs, written next to the current directory (or --out) and never overwritten.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "dve/audio/mixer.hpp"
#include "dve/audio/procedural_sound.hpp"
#include "dve/audio/sdl_synth_audio_device.hpp"

namespace {

using namespace dve::audio;

constexpr float kWidth = 1040.0F, kHeight = 660.0F;   // logical units; text is 8x8
constexpr float kListWidth = 268.0F, kRow = 13.0F, kTop = 58.0F, kBottom = 596.0F;

struct Colour { Uint8 r, g, b; };
constexpr Colour kBack{22, 24, 28}, kPanel{32, 35, 41}, kText{214, 218, 224}, kDim{134, 141, 152}, kAccent{240, 164, 72},
    kTrack{54, 59, 68}, kChanged{118, 196, 255}, kGood{120, 200, 140};

// Last few milliseconds of output for the scope. Relaxed atomics: a torn frame is harmless.
class Scope final : public IAudioCaptureSink {
public:
    void capture_interleaved(std::span<const float> samples, std::uint64_t) noexcept override {
        std::size_t at = position_.load(std::memory_order_relaxed);
        for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
            data_[at % data_.size()].store(samples[i], std::memory_order_relaxed);
            ++at;
        }
        position_.store(at, std::memory_order_relaxed);
    }
    [[nodiscard]] float at(std::size_t back) const noexcept {
        return data_[(position_.load(std::memory_order_relaxed) + data_.size() - 1U - back) % data_.size()].load(std::memory_order_relaxed);
    }
private:
    std::array<std::atomic<float>, 4096> data_{};
    std::atomic<std::size_t> position_{};
};

struct Button { SDL_FRect box; std::string label; int id; };
struct Slider { SDL_FRect row, track; std::size_t parameter; };
enum Action { Play, Stop, Random, Reset, CopyB, SwapB, Save, Wave };

class Lab {
public:
    Lab(SDL_Renderer* renderer, AudioMixer& mixer, std::filesystem::path out)
        : renderer_(renderer), mixer_(&mixer), out_(std::move(out)), scope_(std::make_shared<Scope>()) {
        mixer.set_capture_sink(scope_);
        filter_presets();
        select(0U, false);
    }

    void select(std::size_t preset, bool play) {
        preset_ = preset;
        original_ = patch_ = procedural_preset_patch(preset);
        after_load(play);
    }
    bool load(const std::filesystem::path& path) {
        std::string error;
        const auto patch = read_procedural_patch(path, &error);
        if (!patch) { status_ = error; return false; }
        preset_ = kProceduralNotFound;
        original_ = patch_ = *patch;
        after_load(true);
        status_ = "loaded " + path.string();
        return true;
    }
    void play() {
        stop(0.03F);
        sustained_ = ProceduralVoice(patch_).sustained();
        PlayProceduralDesc desc;
        desc.patch = patch_;
        desc.priority = AudioPriority::Hero;
        desc.spatialized = false;
        desc.gain = 1.0F;
        source_ = mixer_->play_procedural(desc);
    }
    void stop(float fade) {
        if (source_) (void)mixer_->stop(source_, fade);
        source_ = {};
    }

    void key(const SDL_KeyboardEvent& event) {
        const bool control = (event.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
        switch (event.key) {
            case SDLK_RETURN: act(Play); break;
            case SDLK_ESCAPE: if (!search_.empty()) { search_.clear(); filter_presets(); } else act(Stop); break;
            case SDLK_BACKSPACE: if (!search_.empty()) { search_.pop_back(); filter_presets(); } break;
            case SDLK_UP: step(-1); break;
            case SDLK_DOWN: step(1); break;
            case SDLK_S: if (control) act(Save); break;
            case SDLK_W: if (control) act(Wave); break;
            case SDLK_R: if (control) act(Random); break;
            case SDLK_Z: if (control) act(Reset); break;
            case SDLK_B: if (control) act(SwapB); break;
            default: break;
        }
    }
    void text(const char* typed) {
        for (const char* c = typed; *c != '\0'; ++c) if (static_cast<unsigned char>(*c) >= 32U && static_cast<unsigned char>(*c) < 127U && search_.size() < 24U) search_ += *c;
        filter_presets();
    }
    void wheel(float x, float y, float amount) {
        if (x < kListWidth) scroll_ = std::clamp(scroll_ - amount * 3.0F, 0.0F, std::max(0.0F, static_cast<float>(shown_.size()) - list_rows()));
        else if (const Slider* slider = slider_at(x, y)) {
            const auto& info = procedural_parameters(patch_.model)[slider->parameter];
            const bool fine = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
            if (info.curve == ProceduralCurve::Integer) change(slider->parameter, patch_.values[slider->parameter] + (amount > 0.0F ? 1.0F : -1.0F));
            else change(slider->parameter, procedural_value_from_unit(info, procedural_unit_from_value(info, patch_.values[slider->parameter]) + amount * (fine ? 0.002F : 0.02F)));
            replay_at_ = SDL_GetTicks() + 200U;
        }
    }
    void press(float x, float y, int button) {
        if (x < kListWidth && y >= kTop && y < kBottom) {
            const auto row = static_cast<std::size_t>((y - kTop) / kRow + std::floor(scroll_));
            if (row < shown_.size() && shown_[row] != kProceduralNotFound) select(shown_[row], true);
            return;
        }
        for (const Button& item : buttons_) if (inside(item.box, x, y)) { act(static_cast<Action>(item.id)); return; }
        if (inside(morph_, x, y)) { morphing_ = true; drag(x, y); return; }
        if (const Slider* slider = slider_at(x, y)) {
            if (button == SDL_BUTTON_RIGHT) { change(slider->parameter, original_.values[slider->parameter]); replay(); return; }
            active_ = static_cast<int>(slider->parameter);
            drag(x, y);
        }
    }
    void drag(float x, float y) {
        mouse_x_ = x; mouse_y_ = y;
        if (morphing_) {
            morph_amount_ = std::clamp((x - morph_.x) / morph_.w, 0.0F, 1.0F);
            const std::string name = morph_from_.name;
            patch_ = morph_procedural_patches(morph_from_, b_, morph_amount_);
            patch_.name = name;
            push_all();
        } else if (active_ >= 0) {
            for (const Slider& slider : sliders_)
                if (slider.parameter == static_cast<std::size_t>(active_))
                    change(slider.parameter, procedural_value_from_unit(procedural_parameters(patch_.model)[slider.parameter], (x - slider.track.x) / slider.track.w));
        }
    }
    void release() {
        if (active_ >= 0 || morphing_) replay();
        if (active_ >= 0) reset_morph();
        active_ = -1;
        morphing_ = false;
    }

    void draw() {
        if (replay_at_ != 0U && SDL_GetTicks() >= replay_at_) { replay_at_ = 0U; reset_morph(); replay(); }
        colour(kBack);
        SDL_RenderClear(renderer_);
        layout();
        // Presets.
        rect({0, 0, kListWidth, kHeight}, kPanel);
        print(10, 10, "DVE SOUND LAB", kAccent);
        print(10, 28, search_.empty() ? "type to search" : "search: " + search_ + "_", search_.empty() ? kDim : kText);
        for (std::size_t i = 0; i < static_cast<std::size_t>(list_rows()); ++i) {
            const std::size_t row = i + static_cast<std::size_t>(scroll_);
            if (row >= shown_.size()) break;
            const float y = kTop + static_cast<float>(i) * kRow;
            if (shown_[row] == kProceduralNotFound) { print(8, y + 3, headings_[row], kDim); continue; }
            if (shown_[row] == preset_) rect({0, y, kListWidth, kRow}, {66, 58, 44});
            else if (mouse_x_ < kListWidth && mouse_y_ >= y && mouse_y_ < y + kRow) rect({0, y, kListWidth, kRow}, {42, 46, 54});
            print(20, y + 3, std::string(procedural_presets()[shown_[row]].name), shown_[row] == preset_ ? kAccent : kText);
        }
        // Header.
        print(kListWidth + 14, 10, patch_.name + "  (" + std::string(procedural_model_name(patch_.model)) + " model)", kText);
        for (const Button& item : buttons_) {
            const bool hot = inside(item.box, mouse_x_, mouse_y_);
            rect(item.box, hot ? Colour{78, 84, 96} : kTrack);
            print(item.box.x + 7, item.box.y + 5, item.label, kText);
        }
        // Sliders.
        const auto parameters = procedural_parameters(patch_.model);
        for (const auto& [x, y, label] : titles_) print(x, y, label, kDim);
        const std::size_t primary = procedural_primary_parameter(patch_.model);
        std::string help = "Right-click a slider to undo it. Wheel nudges (Shift = fine). Drop a .dveproc file to open it.";
        for (const Slider& slider : sliders_) {
            const auto& info = parameters[slider.parameter];
            const float value = patch_.values[slider.parameter];
            const bool changed = value != original_.values[slider.parameter];
            const bool hot = active_ == static_cast<int>(slider.parameter) || (active_ < 0 && inside(slider.row, mouse_x_, mouse_y_));
            if (hot) {
                rect(slider.row, {36, 40, 48});
                help = std::string(info.label) + " [" + std::string(info.key) + "]" + (info.help.empty() ? "" : ": " + std::string(info.help));
            }
            print(slider.row.x + 4, slider.row.y + 3, std::string(info.label), slider.parameter == primary ? kAccent : kText);
            rect(slider.track, kTrack);
            const float unit = procedural_unit_from_value(info, value);
            rect({slider.track.x, slider.track.y, slider.track.w * unit, slider.track.h}, changed ? kChanged : kDim);
            rect({slider.track.x + slider.track.w * unit - 1.5F, slider.track.y - 2, 3, slider.track.h + 4}, kText);
            char number[32];
            std::snprintf(number, sizeof number, std::fabs(value) >= 1000.0F ? "%.0f" : std::fabs(value) >= 10.0F ? "%.1f" : "%.3g", static_cast<double>(value));
            print(slider.track.x + slider.track.w + 6, slider.row.y + 3, std::string(number) + (info.unit.empty() ? "" : " ") + std::string(info.unit), changed ? kChanged : kDim);
        }
        // Morph.
        const bool can = b_set_ && b_.model == patch_.model;
        print(morph_.x - 48, morph_.y, "Morph", can ? kText : kDim);
        rect(morph_, kTrack);
        if (can) rect({morph_.x + morph_.w * morph_amount_ - 2, morph_.y - 3, 4, morph_.h + 6}, kAccent);
        print(morph_.x + morph_.w + 8, morph_.y, can ? "B: " + b_.name : b_set_ ? "B is a different model" : "Copy to B, change it, then blend", kDim);
        // Scope, meter, help.
        const SDL_FRect scope{kListWidth + 14, 600, 330, 40};
        rect(scope, kPanel);
        colour(kGood);
        std::array<SDL_FPoint, 330> points{};
        for (std::size_t i = 0; i < points.size(); ++i)
            points[i] = {scope.x + static_cast<float>(i), scope.y + scope.h * 0.5F * (1.0F - std::clamp(scope_->at((points.size() - 1U - i) * 6U) * 1.6F, -1.0F, 1.0F))};
        SDL_RenderLines(renderer_, points.data(), static_cast<int>(points.size()));
        const auto meters = mixer_->meters();
        char line[160];
        std::snprintf(line, sizeof line, "%.0f dB   audio thread %.1f%% busy", 20.0 * std::log10(static_cast<double>(meters.buses[0].rmsLeft) + 1.0e-5),
                      busy(meters));
        print(scope.x + scope.w + 12, 602, line, kDim);
        print(scope.x + scope.w + 12, 616, status_, kGood);
        print(kListWidth + 14, 647, help.substr(0, 94), kDim);
        SDL_RenderPresent(renderer_);
    }
    void hover(float x, float y) { mouse_x_ = x; mouse_y_ = y; if (active_ >= 0 || morphing_) drag(x, y); }

private:
    struct Title { float x, y; std::string label; };

    static bool inside(const SDL_FRect& box, float x, float y) { return x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h; }
    [[nodiscard]] const Slider* slider_at(float x, float y) const {
        for (const Slider& slider : sliders_) if (inside(slider.row, x, y)) return &slider;
        return nullptr;
    }
    static float list_rows() { return std::floor((kBottom + 50.0F - kTop) / kRow); }
    void colour(Colour c) { SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, 255); }
    void rect(const SDL_FRect& box, Colour c) { colour(c); SDL_RenderFillRect(renderer_, &box); }
    void print(float x, float y, const std::string& value, Colour c) { colour(c); SDL_RenderDebugText(renderer_, x, y, value.c_str()); }

    double busy(const AudioMixerMeters& meters) {
        // Averaged over the last half second or so.
        const double total = meters.callbackProfile.meanMilliseconds * static_cast<double>(meters.callbackProfile.renderCalls);
        const std::uint64_t now = SDL_GetTicks();
        if (now - busy_time_ > 500U) {
            const double audio = static_cast<double>(meters.renderedFrames - busy_frames_) * 1000.0 / mixer_->sample_rate();
            busy_value_ = audio > 0.0 ? (total - busy_total_) / audio * 100.0 : 0.0;
            busy_time_ = now; busy_total_ = total; busy_frames_ = meters.renderedFrames;
        }
        return busy_value_;
    }
    void after_load(bool start) {
        sustained_ = ProceduralVoice(patch_).sustained();
        reset_morph();
        status_.clear();
        if (start) play();
    }
    void reset_morph() { morph_from_ = patch_; morph_amount_ = 0.0F; }
    void push(std::size_t parameter) { if (source_) (void)mixer_->set_procedural_parameter(source_, parameter, patch_.values[parameter]); }
    void push_all() { for (std::size_t i = 0; i < procedural_parameters(patch_.model).size(); ++i) push(i); }
    void change(std::size_t parameter, float value) {
        (void)patch_.set(procedural_parameters(patch_.model)[parameter].key, value);
        push(parameter);
    }
    // Continuous sounds already changed live; one-shots are heard again.
    void replay() {
        const bool now = ProceduralVoice(patch_).sustained();
        if (!now || now != sustained_ || !source_) play();
        sustained_ = now;
    }
    void step(int direction) {
        std::vector<std::size_t> ids;
        for (const std::size_t id : shown_) if (id != kProceduralNotFound) ids.push_back(id);
        if (ids.empty()) return;
        const auto found = std::find(ids.begin(), ids.end(), preset_);
        const auto at = found == ids.end() ? 0 : std::clamp<std::ptrdiff_t>(found - ids.begin() + direction, 0, static_cast<std::ptrdiff_t>(ids.size()) - 1);
        select(ids[static_cast<std::size_t>(at)], true);
        const auto row = static_cast<float>(std::find(shown_.begin(), shown_.end(), preset_) - shown_.begin());
        scroll_ = std::clamp(scroll_, std::max(0.0F, row - list_rows() + 1.0F), row);
    }
    void filter_presets() {
        const auto lower = [](std::string_view value) {
            std::string result(value);
            for (char& c : result) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return result;
        };
        shown_.clear(); headings_.clear();
        const std::string wanted = lower(search_);
        std::vector<std::string_view> categories;
        for (const auto& preset : procedural_presets())
            if (std::find(categories.begin(), categories.end(), preset.category) == categories.end()) categories.push_back(preset.category);
        for (const auto category : categories) {
            bool titled = false;
            for (std::size_t i = 0; i < procedural_presets().size(); ++i) {
                const auto& preset = procedural_presets()[i];
                if (preset.category != category || (lower(preset.name).find(wanted) == std::string::npos && lower(category).find(wanted) == std::string::npos)) continue;
                if (!titled) { shown_.push_back(kProceduralNotFound); headings_.emplace_back(category); titled = true; }
                shown_.push_back(i); headings_.emplace_back();
            }
        }
        scroll_ = 0.0F;
    }
    void layout() {
        buttons_.clear(); sliders_.clear(); titles_.clear();
        float x = kListWidth + 14;
        const auto button = [&](const char* label, Action id) {
            const float width = static_cast<float>(std::string_view(label).size()) * 8.0F + 14.0F;
            buttons_.push_back({{x, 28, width, 18}, label, id});
            x += width + 5;
        };
        button("Play", Play); button("Stop", Stop); button("Randomize", Random); button("Undo all", Reset);
        button("Copy to B", CopyB); button("Swap A/B", SwapB); button("Save patch", Save); button("Save WAV", Wave);
        morph_ = {kListWidth + 66, 584, 220, 8};
        // Two columns, groups kept whole where they fit.
        const auto parameters = procedural_parameters(patch_.model);
        std::vector<std::string_view> groups;
        for (const auto& info : parameters) if (std::find(groups.begin(), groups.end(), info.group) == groups.end()) groups.push_back(info.group);
        // The sound's own controls first, the shared output stage last.
        std::stable_partition(groups.begin(), groups.end(), [](std::string_view group) { return group != "Output" && group != "Space"; });
        const float total = static_cast<float>(parameters.size()) + static_cast<float>(groups.size()) * 1.5F;
        const float width = (kWidth - kListWidth - 20) * 0.5F;
        int column = 0;
        float row = 0.0F;
        for (const auto group : groups) {
            const float size = 1.5F + static_cast<float>(std::count_if(parameters.begin(), parameters.end(), [&](const auto& info) { return info.group == group; }));
            if (column == 0 && row > 0.0F && row + size * 0.5F > total * 0.5F) { column = 1; row = 0.0F; }
            const float left = kListWidth + 10 + static_cast<float>(column) * width;
            titles_.push_back({left + 4, kTop + row * kRow + 6, std::string(group)});
            row += 1.5F;
            for (std::size_t i = 0; i < parameters.size(); ++i) {
                if (parameters[i].group != group) continue;
                const float y = kTop + row * kRow;
                sliders_.push_back({{left, y, width - 4, kRow}, {left + 178, y + 4, 112, 5}, i});
                row += 1.0F;
            }
        }
    }
    [[nodiscard]] std::filesystem::path free_name(const char* extension) const {
        std::string base;
        for (const char c : patch_.name) base += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '-';
        std::filesystem::path path = out_ / (base + extension);
        for (int i = 2; std::filesystem::exists(path); ++i) path = out_ / (base + "-" + std::to_string(i) + extension);
        return path;
    }
    void act(Action action) {
        std::string error;
        switch (action) {
            case Play: play(); break;
            case Stop: stop(0.1F); break;
            case Random: patch_ = randomize_procedural_patch(patch_, 0.12F, SDL_GetPerformanceCounter()); reset_morph(); play(); break;
            case Reset: patch_ = original_; reset_morph(); play(); break;
            case CopyB: b_ = patch_; b_set_ = true; reset_morph(); status_ = "copied to B"; break;
            case SwapB:
                if (!b_set_) { status_ = "nothing in B yet"; break; }
                std::swap(patch_, b_);
                original_ = patch_.model == original_.model ? original_ : patch_;
                preset_ = find_procedural_preset(patch_.name);
                reset_morph();
                play();
                break;
            case Save: {
                const auto path = free_name(".dveproc");
                status_ = write_procedural_patch(path, patch_, &error) ? "saved " + path.string() : error;
                break;
            }
            case Wave: {
                const auto path = free_name(".wav");
                ProceduralBakeOptions options;
                options.loop = ProceduralVoice(patch_).sustained();
                if (options.loop) options.seconds = 8.0F;
                status_ = write_wav_file(path, bake_procedural_sound(patch_, options), WavSampleEncoding::Pcm16, &error) ? "saved " + path.string() : error;
                break;
            }
        }
    }

    SDL_Renderer* renderer_;
    AudioMixer* mixer_;
    std::filesystem::path out_;
    std::shared_ptr<Scope> scope_;
    std::size_t preset_{};
    ProceduralPatch patch_, original_, b_, morph_from_;
    AudioSourceHandle source_{};
    bool sustained_{}, b_set_{}, morphing_{};
    float morph_amount_{}, scroll_{}, mouse_x_{-1}, mouse_y_{-1};
    int active_{-1};
    std::uint64_t replay_at_{};
    std::string search_, status_;
    std::vector<std::size_t> shown_;
    std::vector<std::string> headings_;
    std::vector<Button> buttons_;
    std::vector<Slider> sliders_;
    std::vector<Title> titles_;
    SDL_FRect morph_{};
    std::uint64_t busy_time_{}, busy_frames_{};
    double busy_total_{}, busy_value_{};
};

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path out = std::filesystem::current_path(), open, screenshot;
    std::string preset;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--out" && i + 1 < argc) out = argv[++i];
        else if (argument == "--screenshot" && i + 1 < argc) screenshot = argv[++i];
        else if (argument.ends_with(".dveproc")) open = argument;
        else if (!argument.starts_with("--")) preset = argument;
        else { std::printf("usage: dve_sound_lab [preset name | patch.dveproc] [--out folder] [--screenshot file.bmp]\n"); return argument == "--help" ? 0 : 2; }
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) { std::fprintf(stderr, "dve_sound_lab: %s\n", SDL_GetError()); return 1; }
    SDL_Window* window{};
    SDL_Renderer* renderer{};
    if (!SDL_CreateWindowAndRenderer("DVE Sound Lab", 1456, 924, SDL_WINDOW_RESIZABLE | (screenshot.empty() ? 0U : SDL_WINDOW_HIDDEN), &window, &renderer)) {
        std::fprintf(stderr, "dve_sound_lab: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderLogicalPresentation(renderer, static_cast<int>(kWidth), static_cast<int>(kHeight), SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderVSync(renderer, 1);
    SDL_StartTextInput(window);
    int result = 0;
    {
        AudioMixer mixer;
        Lab lab(renderer, mixer, out);
        std::string error;
        std::unique_ptr<SdlSynthAudioDevice> device;
        if (screenshot.empty()) {
            device = std::make_unique<SdlSynthAudioDevice>(mixer, &error);
            if (!device->valid()) std::fprintf(stderr, "dve_sound_lab: no sound output: %s\n", error.c_str());
        }
        if (!open.empty()) (void)lab.load(open);
        else if (const std::size_t id = find_procedural_preset(preset); id != kProceduralNotFound) lab.select(id, true);
        if (!screenshot.empty()) {
            std::vector<float> samples(48000);
            lab.play();
            mixer.render(samples);
            lab.draw();
            lab.draw();
            SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
            if (surface == nullptr || !SDL_SaveBMP(surface, screenshot.string().c_str())) result = 1;
            SDL_DestroySurface(surface);
        }
        for (bool running = screenshot.empty(); running;) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                SDL_ConvertEventToRenderCoordinates(renderer, &event);
                switch (event.type) {
                    case SDL_EVENT_QUIT: running = false; break;
                    case SDL_EVENT_KEY_DOWN: lab.key(event.key); break;
                    case SDL_EVENT_TEXT_INPUT: lab.text(event.text.text); break;
                    case SDL_EVENT_MOUSE_MOTION: lab.hover(event.motion.x, event.motion.y); break;
                    case SDL_EVENT_MOUSE_BUTTON_DOWN: lab.press(event.button.x, event.button.y, event.button.button); break;
                    case SDL_EVENT_MOUSE_BUTTON_UP: lab.release(); break;
                    case SDL_EVENT_MOUSE_WHEEL: lab.wheel(event.wheel.mouse_x, event.wheel.mouse_y, event.wheel.y); break;
                    case SDL_EVENT_DROP_FILE: if (event.drop.data != nullptr) (void)lab.load(event.drop.data); break;
                    default: break;
                }
            }
            lab.draw();
            SDL_Delay(4);
        }
        device.reset();
        mixer.clear_capture_sinks();
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
