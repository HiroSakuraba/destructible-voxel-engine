#include "dve/player/player_app.hpp"
#include "dve/camera_runtime.hpp"
#include "dve/scene_looks.hpp"

#include "dve/game_scene_loader.hpp"
#include "dve/prototype_game.hpp"

#include "dve/transform.hpp"
#if defined(DVE_HAVE_LUA)
#include "dve/game_script.hpp"
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace dve::player {

std::filesystem::path user_data_directory() {
    const auto env = [](const char* name) -> std::string {
        const char* value = std::getenv(name);
        return value ? std::string(value) : std::string();
    };
#if defined(_WIN32)
    if (const std::string appData = env("APPDATA"); !appData.empty()) return std::filesystem::path(appData);
    if (const std::string profile = env("USERPROFILE"); !profile.empty())
        return std::filesystem::path(profile) / "AppData" / "Roaming";
    return {};
#else
    const std::string home = env("HOME");
#if defined(__APPLE__)
    if (!home.empty()) return std::filesystem::path(home) / "Library" / "Application Support";
    return {};
#else
    // XDG Base Directory spec: relative values are invalid and must be ignored.
    if (const std::string xdg = env("XDG_DATA_HOME"); !xdg.empty() && std::filesystem::path(xdg).is_absolute())
        return std::filesystem::path(xdg);
    if (!home.empty()) return std::filesystem::path(home) / ".local" / "share";
    return {};
#endif
#endif
}

std::string save_directory_slug(std::string_view gameName) {
    std::string slug;
    for (const char raw : gameName) {
        const auto c = static_cast<unsigned char>(raw);
        if (std::isalnum(c) != 0 && c < 0x80U) slug.push_back(static_cast<char>(std::tolower(c)));
        else if ((c == '_' || c == '.') && !slug.empty()) slug.push_back(static_cast<char>(c));
        else if (!slug.empty() && slug.back() != '-') slug.push_back('-');
        if (slug.size() >= 64U) break;
    }
    while (!slug.empty() && (slug.back() == '-' || slug.back() == '.')) slug.pop_back();
    return slug.empty() ? std::string("game") : slug;
}

std::filesystem::path default_save_directory(const GameManifest& manifest) {
    const std::string slug = save_directory_slug(manifest.name);
    const std::filesystem::path data = user_data_directory();
    if (data.empty()) return std::filesystem::path("saves") / slug;
    return data / "dve" / slug / "saves";
}

bool valid_save_slot_name(std::string_view slot) noexcept {
    if (slot.empty() || slot.size() > kMaximumSaveSlotNameBytes || slot.front() == '.') return false;
    return std::all_of(slot.begin(), slot.end(), [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return (u < 0x80U && std::isalnum(u) != 0) || c == '_' || c == '-' || c == '.';
    });
}

namespace {

// One booted world with its scene and script host. Declaration order is destruction order in
// reverse: the script host (which holds listeners into the world) goes before the world.
struct PlayerSession {
    std::unique_ptr<GameWorld> world;
    std::unique_ptr<PrototypeGame> prototype;
    std::string physicsBackend;
#if defined(DVE_HAVE_LUA)
    std::unique_ptr<GameScriptHost> script;
#endif
    bool scriptLoaded{};
    std::string scriptPath;
    std::string scenePath;
    std::string sceneName;
    std::size_t sceneObjects{};
    std::vector<std::byte> levelData;

    PlayerSession() = default;
    PlayerSession(PlayerSession&&) noexcept = default;
    PlayerSession& operator=(PlayerSession&& other) noexcept {
        if (this != &other) {
            release();
            world = std::move(other.world);
            prototype=std::move(other.prototype);
            physicsBackend = std::move(other.physicsBackend);
#if defined(DVE_HAVE_LUA)
            script = std::move(other.script);
#endif
            scriptLoaded = other.scriptLoaded;
            scriptPath = std::move(other.scriptPath);
            scenePath = std::move(other.scenePath);
            sceneName = std::move(other.sceneName);
            sceneObjects = other.sceneObjects;
            levelData = std::move(other.levelData);
        }
        return *this;
    }
    ~PlayerSession() { release(); }
    void release() noexcept {
#if defined(DVE_HAVE_LUA)
        script.reset();
#endif
        prototype.reset();
        world.reset();
    }
};

struct PendingSaveRequest {
    bool load{};
    std::string slot;
    bool fromScript{};
};

} // namespace

struct PlayerApp::Impl {
    GroundGpuMirror ground;
    // The content source outlives the session (the script host holds a pointer to it).
    std::unique_ptr<ContentSource> content;
    GameManifest manifest;
    ui::GameSettings settings;
    PlayerInput input;
    PlayerBootOptions options;
    std::filesystem::path saveDirectory;
    std::unique_ptr<GameSaveCodec> codec;
    std::vector<PendingSaveRequest> pending;
    std::vector<PlayerSaveEvent> saveEvents;
    bool quicksaveHeld{};
    bool quickloadHeld{};
    bool quit{};
    std::uint64_t ticks{};
    struct Level { std::string scene; std::vector<std::byte> data; };
    std::optional<Level> nextLevel; std::uint64_t levels{}; double levelMilliseconds{};
    std::vector<ScriptSoundCommand> sounds; std::vector<std::string> pictures;
    std::unique_ptr<ui::HudPainter> painter = std::make_unique<ui::HudPainter>(); std::map<std::string, std::string> fonts;
    PlayerSession session;

    void log(std::string_view line) const {
        if (options.log) options.log(line);
    }
    [[nodiscard]] bool build_session(PlayerSession& out, const std::string& scenePath, std::vector<std::byte> levelData, bool logSteps, std::string* error);
    [[nodiscard]] bool store_data(const std::string& name, const std::vector<std::byte>* write, std::vector<std::byte>* read, std::string* error) const;
    void load_fonts();
    void leave_sounds() { sounds.clear(); ScriptSoundCommand stop; stop.kind = ScriptSoundCommand::Kind::StopAll; stop.fade = 0.4F; sounds.push_back(std::move(stop)); load_fonts(); }
};

bool PlayerApp::Impl::build_session(PlayerSession& out, const std::string& scenePath, std::vector<std::byte> levelData, bool logSteps, std::string* error) {
    const auto fail = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    std::string stepError;
    // 4. World + physics: Jolt when compiled in, otherwise the reference solver.
    Physics3DBackend resolved = Physics3DBackend::Reference;
    auto physics = create_physics3d_world(options.physicsBackend, &resolved, &stepError);
    if (!physics) return fail("physics: " + stepError);
    out.physicsBackend = std::string(physics3d_backend_label(resolved));
    out.world = std::make_unique<GameWorld>(std::move(physics));
    if (logSteps) log("physics: " + out.physicsBackend);

    // 5. Scene.
    out.scenePath = scenePath;
    GameSceneLoadOptions sceneOptions;
    sceneOptions.attachChildrenToParents = options.attachChildrenToParents;
    const GameSceneLoadResult scene = load_scene_into_game_world(*content, out.scenePath, *out.world, sceneOptions);
    if (!scene) return fail("scene '" + out.scenePath + "': " + scene.error.message);
    out.sceneName = scene.sceneName;
    out.sceneObjects = scene.objects.size();
    std::size_t attached = 0;
    for (const GameSceneLoadedObject& object : scene.objects) attached += object.attached ? 1U : 0U;
    if (logSteps)
        log("scene: " + out.sceneName + " (" + std::to_string(out.sceneObjects) + " objects, " +
            std::to_string(attached) + " attached)");

    auto& cameras=out.world->cameras();
    cameras.set_output_limits(settings.cameraLimits);
    auto accessibility=cameras.accessibility();
    if(settings.reducedMotion) accessibility.preset=camera::CameraAccessibilityPreset::ReducedMotion;
    accessibility.shakeScale=settings.screenShake;
    if(!cameras.set_accessibility(accessibility,&stepError)) return fail("camera: "+stepError);

    // 6. Scripts (after the scene so the startup script can find scene objects).
    const std::string scriptPath = manifest.startup_script_or_default();
    const bool scriptPresent = content->exists(scriptPath);
    out.levelData = levelData; // kept for the save even when no script runs
#if defined(DVE_HAVE_LUA)
    if (options.enableScripts) {
        out.script = std::make_unique<GameScriptHost>(*out.world);
        out.script->set_content_source(content.get());
        out.script->set_subtitles_enabled(settings.subtitles);
        RenderEnvironment begins = out.script->environment();
        if (std::size_t look{}; !settings.look.empty()) { LookMake make{}; if (parse_scene_look(settings.look, look, make)) apply_scene_look(look, make, begins); }
        if (settings.look.empty() || settings.weather != WeatherSettings{}) begins.weather = settings.weather;
        begins.cloudSteps = settings.cloudSteps;
        if (!out.script->set_environment(begins, &stepError)) return fail("weather: " + stepError);
        out.script->set_log_sink([callback = options.log](bool isError, std::string message) {
            if (callback) callback(std::string(isError ? "lua error: " : "lua: ") + message);
        });
        out.script->set_save_request_handler([this](ScriptSaveRequest kind, const std::string& slot, std::string* message) {
            if (!valid_save_slot_name(slot)) {
                if (message) *message = "invalid save slot name '" + slot + "' (use 1-64 of A-Z a-z 0-9 _ - .)";
                return false;
            }
            if (kind == ScriptSaveRequest::Exists) {
                std::error_code ec;
                return std::filesystem::is_regular_file(saveDirectory / (slot + std::string(kGameSaveExtension)), ec);
            }
            pending.push_back({kind == ScriptSaveRequest::Load, slot, true});
            return true;
        });
        out.script->set_level_request_handler([this](const std::string& scene, std::vector<std::byte> data, std::string* message) {
            if (!content->exists(scene)) { if (message) *message = "there is no scene '" + scene + "'"; return false; }
            nextLevel = Level{scene, std::move(data)};
            return true;
        });
        out.script->set_data_store([this](const std::string& name, const std::vector<std::byte>* write, std::vector<std::byte>* read, std::string* message) {
            return store_data(name, write, read, message);
        });
        if (!out.script->set_level(scenePath, std::move(levelData), &stepError)) return fail(stepError);
        for (const auto& [name, value] : options.globals) out.script->set_global_number(name, value);
        if (scriptPresent) {
            if (!out.script->run_content_file(scriptPath, &stepError))
                return fail("script '" + scriptPath + "': " + stepError);
            out.scriptLoaded = true;
            out.scriptPath = scriptPath;
            if (logSteps) log("script: " + scriptPath);
        } else if (manifest.startupScript) {
            return fail("script '" + scriptPath + "' is missing");
        }
        for (const std::filesystem::path& extra : options.extraScripts) {
            if (!out.script->run_file(extra, &stepError)) return fail("script '" + extra.string() + "': " + stepError);
            if (logSteps) log("script: " + extra.string());
        }
    } else if (!options.extraScripts.empty()) {
        return fail("--script needs scripts to be on");
    } else if (logSteps) {
        log("script: disabled");
    }
#else
    if (scriptPresent && logSteps) log("script: " + scriptPath + " skipped (built without Lua)");
    if (!options.extraScripts.empty()) return fail("--script needs a player built with Lua");
#endif
    out.prototype=std::make_unique<PrototypeGame>(*out.world);if(!out.prototype->start(&stepError))return fail("prototype: "+stepError);
    return true;
}

// Small tables a game keeps for good: <save folder>/data/<name>.dvedata, the value as GameScriptHost writes it after a mark.
bool PlayerApp::Impl::store_data(const std::string& name, const std::vector<std::byte>* write, std::vector<std::byte>* read, std::string* error) const {
    constexpr std::string_view mark = "DVEDATA1"; constexpr std::uintmax_t most = 16U * 1024U * 1024U;
    const auto fail = [&](const std::string& what) { if (error) *error = "'" + name + "': " + what; return false; };
    if (!valid_save_slot_name(name)) return fail("names are 1-64 of A-Z a-z 0-9 _ - .");
    const std::filesystem::path folder = saveDirectory / "data", path = folder / (name + ".dvedata"); std::error_code ec;
    if (write != nullptr) {
        std::filesystem::create_directories(folder, ec); std::filesystem::path beside = path; beside += ".new";
        {
            std::ofstream out(beside, std::ios::binary | std::ios::trunc);
            out.write(mark.data(), static_cast<std::streamsize>(mark.size())); out.write(reinterpret_cast<const char*>(write->data()), static_cast<std::streamsize>(write->size())); out.flush();
            if (!out) return fail("cannot be written");
        }
        std::filesystem::rename(beside, path, ec);
        return ec ? fail("cannot be written: " + ec.message()) : true;
    }
    read->clear(); if (!std::filesystem::is_regular_file(path, ec)) return true;
    const auto size = std::filesystem::file_size(path, ec); if (ec || size < mark.size() || size > most) return fail("is damaged");
    std::vector<char> bytes(static_cast<std::size_t>(size)); std::ifstream in(path, std::ios::binary); in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!in || std::string_view(bytes.data(), mark.size()) != mark) return fail("is damaged");
    read->resize(bytes.size() - mark.size()); std::memcpy(read->data(), bytes.data() + mark.size(), read->size());
    return true;
}

// The fonts that the running scripts named, as far as they are not there yet.
void PlayerApp::Impl::load_fonts() {
#if defined(DVE_HAVE_LUA)
    if (!session.script) return;
    for (const auto& [name, path] : session.script->hud_fonts()) {
        if (const auto at = fonts.find(name); at != fonts.end() && at->second == path) continue;
        fonts[name] = path; ContentError readError; std::string message;
        const auto bytes = content->read(path, &readError, 32U * 1024U * 1024U);
        if (!bytes) log("font '" + path + "': " + readError.message);
        else if (!painter->add_font(name, *bytes, &message)) log("font '" + path + "': " + message);
    }
#endif
}

PlayerApp::PlayerApp() : impl_(std::make_unique<Impl>()) {}
PlayerApp::~PlayerApp() = default;

std::unique_ptr<PlayerApp> PlayerApp::boot(
    std::unique_ptr<ContentSource> content, const PlayerBootOptions& options, std::string* error) {
    const auto fail = [&](std::string message) -> std::unique_ptr<PlayerApp> {
        if (error) *error = std::move(message);
        return nullptr;
    };
    const auto log = [&](std::string_view line) {
        if (options.log) options.log(line);
    };
    if (!content) return fail("no game content");
    std::unique_ptr<PlayerApp> app(new PlayerApp());
    Impl& impl = *app->impl_;
    impl.content = std::move(content);
    log("content: " + impl.content->describe());

    // 1. Manifest.
    std::string stepError;
    auto manifest = load_game_manifest(*impl.content, &stepError);
    if (!manifest) return fail("game.dvegame: " + stepError);
    if (!check_game_manifest_content(*manifest, *impl.content, &stepError))
        return fail("game.dvegame: " + stepError);
    impl.manifest = std::move(*manifest);
    log("game: " + impl.manifest.name + " " + impl.manifest.version);

    // 2. Settings (optional file; engine defaults otherwise).
    if (impl.manifest.settings) {
        ContentError readError;
        const auto text = impl.content->read_text(*impl.manifest.settings, &readError, 64U * 1024U);
        if (!text) return fail("settings '" + *impl.manifest.settings + "': " + readError.message);
        auto settings = ui::GameSettings::parse(*text, &stepError);
        if (!settings || !settings->validate(&stepError))
            return fail("settings '" + *impl.manifest.settings + "': " + stepError);
        impl.settings = std::move(*settings);
    }

    // 3. Input bindings (bind.* entries, decision D6), plus the reserved quicksave /
    //    quickload actions unless the game binds them itself.
    std::map<std::string, std::string> bindingSpecs = impl.manifest.inputBindings;
    bindingSpecs.try_emplace(std::string(kQuicksaveAction), std::string(kDefaultQuicksaveBinding));
    bindingSpecs.try_emplace(std::string(kQuickloadAction), std::string(kDefaultQuickloadBinding));
    auto bindings = InputBindingTable::parse(bindingSpecs, &stepError);
    if (!bindings) return fail("game.dvegame: " + stepError);
    for (const std::string_view reserved : {kQuicksaveAction, kQuickloadAction}) {
        if (const InputBinding* binding = bindings->find(reserved); binding && binding->axis)
            return fail("game.dvegame: bind." + std::string(reserved) + " must be an action, not an axis");
    }
    impl.input = PlayerInput(std::move(*bindings));

    impl.options = options;
    impl.saveDirectory = options.saveDirectory.value_or(default_save_directory(impl.manifest));
    const ContentSource* contentPointer = impl.content.get();
    impl.codec = std::make_unique<GameSaveCodec>(
        [contentPointer](std::string_view path, std::uint64_t maximumBytes, std::string* readError)
            -> std::optional<std::vector<std::byte>> {
            ContentError contentError;
            auto bytes = contentPointer->read(path, &contentError, maximumBytes);
            if (!bytes && readError) *readError = contentError.message.empty() ? "cannot read " + std::string(path) : contentError.message;
            return bytes;
        });

    // 4-6. World + physics, scene, scripts.
    const auto levelStart = std::chrono::steady_clock::now();
    if (!impl.build_session(impl.session, options.sceneOverride.value_or(impl.manifest.entryScene), {}, true, &stepError))
        return fail(stepError);
    impl.levels = 1U; impl.levelMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - levelStart).count();
    impl.load_fonts();

    // 7. Optional save to resume (--load).
    if (options.loadSave) {
        const auto loaded = app->load_game(*options.loadSave, &stepError);
        if (!loaded) return fail("load '" + *options.loadSave + "': " + stepError);
    }
    return app;
}

const ContentSource& PlayerApp::content() const noexcept { return *impl_->content; }
const GameManifest& PlayerApp::manifest() const noexcept { return impl_->manifest; }
const ui::GameSettings& PlayerApp::settings() const noexcept { return impl_->settings; }
GameWorld& PlayerApp::world() noexcept { return *impl_->session.world; }
const GameWorld& PlayerApp::world() const noexcept { return *impl_->session.world; }
const PlayerInput& PlayerApp::input() const noexcept { return impl_->input; }
std::string_view PlayerApp::physics_backend() const noexcept { return impl_->session.physicsBackend; }
bool PlayerApp::scripting_compiled_in() noexcept {
#if defined(DVE_HAVE_LUA)
    return true;
#else
    return false;
#endif
}
bool PlayerApp::script_loaded() const noexcept { return impl_->session.scriptLoaded; }
const std::string& PlayerApp::script_path() const noexcept { return impl_->session.scriptPath; }
const std::string& PlayerApp::scene_path() const noexcept { return impl_->session.scenePath; }
const std::string& PlayerApp::scene_name() const noexcept { return impl_->session.sceneName; }
std::size_t PlayerApp::scene_object_count() const noexcept { return impl_->session.sceneObjects; }

void PlayerApp::handle_event(const platform::PlatformEvent& event) {
    if(event.type==platform::EventType::PointerMove&&impl_->session.prototype)impl_->session.prototype->look(event.deltaX*impl_->settings.mouseSensitivity*.003F,event.deltaY*impl_->settings.mouseSensitivity*.003F);
    if (event.type == platform::EventType::QuitRequested) impl_->quit = true;
    impl_->input.handle_event(event);
}

void PlayerApp::set_pointer_area(int width, int height) noexcept { impl_->input.set_pointer_area(width, height); }

void PlayerApp::queue_event(const platform::PlatformEvent& event, std::uint64_t targetTick) {
    if (event.type == platform::EventType::QuitRequested) impl_->quit = true;
    impl_->input.queue_event(event, targetTick);
}

const PrototypeHud* PlayerApp::prototype_hud()const noexcept{return impl_->session.prototype&&impl_->session.prototype->active()?&impl_->session.prototype->hud():nullptr;}

bool PlayerApp::quit_requested() const noexcept { return impl_->quit; }
void PlayerApp::request_quit() noexcept { impl_->quit = true; }

void PlayerApp::tick(float fixedDeltaSeconds) {
    Impl& impl = *impl_;
    impl.saveEvents.clear();
    impl.input.begin_tick(impl.ticks + 1U);
    // Reserved actions fire on the press edge; the save/load itself runs after the step so
    // it never happens halfway through GameWorld::tick or a Lua callback.
    const bool quicksave = impl.input.action(kQuicksaveAction);
    const bool quickload = impl.input.action(kQuickloadAction);
    if (quicksave && !impl.quicksaveHeld) impl.pending.push_back({false, std::string(kQuicksaveSlot), false});
    if (quickload && !impl.quickloadHeld) impl.pending.push_back({true, std::string(kQuicksaveSlot), false});
    impl.quicksaveHeld = quicksave;
    impl.quickloadHeld = quickload;

    if(impl.session.prototype)for(const auto& e:impl.input.tick_events())if(e.event.type==platform::EventType::PointerMove)impl.session.prototype->look(e.event.deltaX*impl.settings.mouseSensitivity*.003F,e.event.deltaY*impl.settings.mouseSensitivity*.003F);
    impl.input.apply(*impl.session.world);
    impl.input.end_tick();  // presses shorter than a tick have now reached this tick
    if(impl.session.prototype&&impl.session.prototype->active())impl.session.prototype->step(fixedDeltaSeconds);else impl.session.world->tick(fixedDeltaSeconds);
    auto sky = impl.settings.weather;
#if defined(DVE_HAVE_LUA)
    if (impl.session.script) sky = impl.session.script->environment().weather;
#endif
    GroundWeatherSegment weather;
    if (sky.temperature > -100.F)
        weather.airCelsius = static_cast<std::int8_t>(std::clamp(sky.temperature, -99.F, 100.F));
    const auto precipitation = static_cast<std::uint8_t>(std::clamp(sky.rain, 0.F, 1.F) * 255.F);
    if (weather.airCelsius <= 0) weather.snowfall = precipitation;
    else weather.rain = precipitation;
    impl.session.world->ground_weather(weather, true);
    ++impl.ticks;

    std::vector<PendingSaveRequest> requests;
    requests.swap(impl.pending);
    for (const PendingSaveRequest& request : requests) {
        PlayerSaveEvent event;
        event.load = request.load;
        event.fromScript = request.fromScript;
        std::string error;
        if (const auto path = resolve_save(request.slot, &error)) event.path = *path;
        if (request.load) {
            if (const auto loaded = load_game(request.slot, &error)) {
                event.ok = true;
                event.fileBytes = loaded->read.fileBytes;
            }
        } else if (const auto saved = save_game(request.slot, &error)) {
            event.ok = true;
            event.fileBytes = saved->stats.fileBytes;
        }
        event.message = event.ok ? std::string() : error;
        impl.log(std::string(request.load ? "load " : "save ") + event.path.string() + ": " +
                 (event.ok ? std::to_string(event.fileBytes) + " bytes" : "failed: " + error));
        impl.saveEvents.push_back(std::move(event));
    }
#if defined(DVE_HAVE_LUA)
    if (impl.session.script) {
        impl.load_fonts();
        for (auto& s : impl.session.script->take_sounds()) impl.sounds.push_back(std::move(s));
        if (impl.sounds.size() > 4096U) impl.sounds.erase(impl.sounds.begin(), impl.sounds.begin() + static_cast<std::ptrdiff_t>(impl.sounds.size() - 4096U)); // nobody listening: do not pile up
        for (auto& p : impl.session.script->take_pictures()) impl.pictures.push_back(std::move(p));
        if (impl.session.script->take_quit()) impl.quit = true;
    }
#endif
    if (impl.nextLevel) {
        const Impl::Level level = *std::exchange(impl.nextLevel, std::nullopt); std::string error;
        if (!load_level(level.scene, level.data, &error)) impl.log("level " + level.scene + ": failed: " + error);
    }
}

bool PlayerApp::load_level(const std::string& scenePath, std::vector<std::byte> data, std::string* error) {
    Impl& impl = *impl_; const auto start = std::chrono::steady_clock::now();
    // The new level's startup script may itself ask for a level or a save: those requests stand.
    // The old level's are dropped, and put back if the new level cannot be built.
    const auto oldNext = impl.nextLevel; const auto oldPending = impl.pending;
    impl.nextLevel.reset(); impl.pending.clear();
    PlayerSession fresh;
    if (!impl.build_session(fresh, scenePath, std::move(data), false, error)) { impl.nextLevel = oldNext; impl.pending = oldPending; return false; }
    fresh.world->set_frame_presentation(impl.session.world->frame_presentation());
    { PlayerSession old = std::move(impl.session); }
    impl.session = std::move(fresh);
    impl.leave_sounds(); impl.input.reset_timeline(); ++impl.levels;
    impl.levelMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    impl.log("level: " + scenePath + " in " + std::to_string(static_cast<long>(impl.levelMilliseconds)) + " ms");
    return true;
}
std::uint64_t PlayerApp::level_count() const noexcept { return impl_->levels; }
double PlayerApp::level_milliseconds() const noexcept { return impl_->levelMilliseconds; }
std::vector<ScriptSoundCommand> PlayerApp::take_sounds() { return std::exchange(impl_->sounds, {}); }
std::string PlayerApp::land() const {
#if defined(DVE_HAVE_LUA)
    return impl_->session.script ? impl_->session.script->land() : std::string{};
#else
    return {};
#endif
}
std::vector<std::string> PlayerApp::take_pictures() { return std::exchange(impl_->pictures, {}); }

std::optional<RuntimeReplayCheckpoint> PlayerApp::replay_checkpoint(std::string* error) const {
    std::optional<std::vector<std::byte>> script;
#if defined(DVE_HAVE_LUA)
    if (impl_->session.script) {
        script = impl_->session.script->save_state(error);
        if (!script) return std::nullopt;
    }
#endif
    const auto input = impl_->input.replay_state();
    std::vector<std::byte> bytes(input.size());
    std::transform(input.begin(), input.end(), bytes.begin(), [](unsigned char c) { return std::byte(c); });
    return capture_runtime_replay_checkpoint(*impl_->session.world, *impl_->codec, std::move(script),
        {{"player-input", std::move(bytes)}}, error);
}

std::uint64_t PlayerApp::tick_count() const noexcept { return impl_->ticks; }

render::PolygonCamera PlayerApp::camera(float aspect) const {
    render::PolygonCamera camera;
    camera.position = {0.0F, 1.5F, 6.0F};
    camera.target = {0.0F, 0.5F, 0.0F};
    if (impl_->manifest.camera) {
        camera.position = impl_->manifest.camera->eye;
        camera.target = impl_->manifest.camera->target;
    }
#if defined(DVE_HAVE_LUA)
    if (impl_->session.script) {
        if (const auto eye = impl_->session.script->global_vector(std::string(kCameraEyeGlobal)))
            camera.position = {eye->x, eye->y, eye->z};
        if (const auto target = impl_->session.script->global_vector(std::string(kCameraTargetGlobal)))
            camera.target = {target->x, target->y, target->z};
    }
#endif
    if(impl_->session.prototype&&impl_->session.prototype->active()){const auto p=impl_->session.prototype->camera();camera.position=p.position;camera.target=p.target;camera.up=p.up;}
    // ui::GameSettings::fieldOfViewDegrees is horizontal (60..130); the camera wants vertical.
    const float safeAspect = aspect > 0.0F && std::isfinite(aspect) ? aspect : 16.0F / 9.0F;
    // Terrain overview targets can be kilometres away. Lua can override this default below.
    const auto distance = std::hypot(camera.position.x - camera.target.x,
                                     camera.position.y - camera.target.y,
                                     camera.position.z - camera.target.z);
    float degrees = impl_->settings.fieldOfViewDegrees;
    float far = std::max(500.0F, 2.0F * distance);
#if defined(DVE_HAVE_LUA)
    if (impl_->session.script) {
        if (const auto up = impl_->session.script->global_vector(std::string(kCameraUpGlobal)); up && up->x * up->x + up->y * up->y + up->z * up->z > 1.0e-6F) camera.up = {up->x, up->y, up->z};
        if (const auto v = impl_->session.script->global_number(std::string(kCameraFieldOfViewGlobal)); v && std::isfinite(*v)) degrees = std::clamp(static_cast<float>(*v), 10.0F, 150.0F);
        if (const auto v = impl_->session.script->global_number(std::string(kCameraFarGlobal)); v && std::isfinite(*v)) far = std::clamp(static_cast<float>(*v), 10.0F, 20000.0F);
    }
#endif
    const float horizontal = degrees * 0.017453292519943295F;
    camera.verticalFieldOfViewRadians = 2.0F * std::atan(std::tan(horizontal * 0.5F) / safeAspect);
    camera.nearPlane = std::max(0.05F, far / 100000.0F);
    camera.farPlane = far;
    return camera;
}

RenderEnvironment PlayerApp::environment(float interpolationAlpha) const {
  RenderEnvironment result;
  result.weather = impl_->settings.weather;
  result.cloudSteps = impl_->settings.cloudSteps;
#if defined(DVE_HAVE_LUA)
    if (impl_->session.script)
    result = impl_->session.script->environment();
#endif
  if (impl_->session.world) {
    const auto& climate=impl_->session.world->ground_climate();
    if (climate.active) {
        const auto& w=climate.current;
        const float intensity=std::max(w.rain,w.snowfall)/255.F;
        result.weather.rain=w.rain/255.F;
        result.weather.temperature=static_cast<float>(w.airCelsius);
        result.weather.cover=0.5F+intensity;
        result.weather.darkness=0.7F+0.65F*intensity;
        result.weather.sky=find_weather_sky(w.rain>220?"storm":w.rain>64?"rain":"calm").value_or(0U);
    }
    for (auto id :
         impl_->session.world->find_by_component(kSceneLightComponent)) {
      const auto *components = impl_->session.world->components(id);
      const auto frame =
          impl_->session.world->presentation_transform(id, interpolationAlpha);
      if (!components || !frame)
        continue;
      for (const auto &c : *components)
        if (result.lights.size() >= kMaximumSceneLights)
          break;
        else if (auto light = scene_light_from_component(c, *frame))
          result.lights.push_back(*light);
    }
    result.lightingTimeSeconds = impl_->session.world->elapsed_seconds();
  }
  return result;
}

void PlayerApp::update_presentation(float frameDeltaSeconds,float interpolationAlpha) {
    impl_->session.world->set_frame_presentation(true);
    impl_->session.world->update_presentation(frameDeltaSeconds,interpolationAlpha);
}

namespace {
// Objects with a near fade shrink about their middle as the camera closes in, and leave the picture before they fill it.
void apply_near_fade(std::vector<GameRenderObject>& objects, Float3 eye) {
    std::erase_if(objects, [&](GameRenderObject& object) {
        if (!(object.nearFadeMeters > 0.0F) || object.voxels == nullptr) return false;
        const auto bounds = object.voxels->occupied_bounds();
        if (!bounds.valid) return false;
        const Float3 size = multiply(object.voxelScale, object.voxelSizeMeters);
        const Float3 local{0.5F * static_cast<float>(bounds.minimum.x + bounds.maximum.x + 1) * size.x,
                           0.5F * static_cast<float>(bounds.minimum.y + bounds.maximum.y + 1) * size.y,
                           0.5F * static_cast<float>(bounds.minimum.z + bounds.maximum.z + 1) * size.z};
        const Float3 middle = add(object.transform.position, rotate(object.transform.rotation, local));
        const Float3 away = subtract(middle, eye);
        const float far = std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z), third = object.nearFadeMeters / 3.0F;
        const float left = std::clamp((far - third) / (object.nearFadeMeters - third), 0.0F, 1.0F);
        if (left >= 1.0F) return false;
        if (left <= 0.02F) return true;
        object.voxelScale = multiply(object.voxelScale, left);
        object.transform.position = subtract(middle, rotate(object.transform.rotation, multiply(local, left)));
        return false;
    });
}
} // namespace

PlayerRenderView PlayerApp::render_view(std::vector<GameRenderObject>& objects, float aspect, float interpolationAlpha) const {
    objects = impl_->session.world->render_objects(interpolationAlpha);
    PlayerRenderView view;
    view.camera = camera(aspect);
    apply_near_fade(objects, view.camera.position);
    view.objects = objects;
    view.environment = environment(interpolationAlpha);
    view.environment.lightingTimeSeconds =
        impl_->session.world->elapsed_seconds();
    view.prototypeHud=prototype_hud();
#if defined(DVE_HAVE_LUA)
    if (impl_->session.script) {
        view.hud = &impl_->session.script->hud_canvas();
        view.hudPainter = impl_->painter.get();
        view.groundInstances = impl_->session.script->ground_instances();
        view.groundRevision = impl_->session.script->ground_revision();
    }
#endif
    if(impl_->session.prototype){view.racingEffects=impl_->session.prototype->racing_visual_effects();
        view.ocean=impl_->session.prototype->ocean_field();view.oceanTime=impl_->session.prototype->ocean_time();
        view.waterVolume=impl_->session.prototype->water_volume_settings();
        view.underwaterLamps=impl_->session.prototype->underwater_lamps();
        view.waterSpray=impl_->session.prototype->water_spray_effects();}
    view.polygonFrustumCulling = impl_->settings.polygonFrustumCulling;
    view.polygonLodBias = impl_->settings.polygonLodBias;
    view.textureBudgetMiB=impl_->settings.textureBudgetMiB;
    impl_->session.world->ground_mirror(impl_->ground);
    if (!impl_->ground.cells.empty()) view.ground = &impl_->ground;
    view.surfaceMarks = impl_->session.world->surface_marks();   // the world keeps and saves them
    return view;
}

std::optional<double> PlayerApp::script_global(const std::string& key) const {
#if defined(DVE_HAVE_LUA)
    if (impl_->session.script) return impl_->session.script->global_number(key);
#else
    (void)key;
#endif
    return std::nullopt;
}

const std::filesystem::path& PlayerApp::save_directory() const noexcept { return impl_->saveDirectory; }
GameSaveCodec& PlayerApp::save_codec() noexcept { return *impl_->codec; }
const std::vector<PlayerSaveEvent>& PlayerApp::save_events() const noexcept { return impl_->saveEvents; }

std::optional<std::filesystem::path> PlayerApp::resolve_save(std::string_view slotOrPath, std::string* error) const {
    const bool looksLikePath = slotOrPath.find('/') != std::string_view::npos ||
                               slotOrPath.find('\\') != std::string_view::npos ||
                               (slotOrPath.size() > kGameSaveExtension.size() && slotOrPath.ends_with(kGameSaveExtension));
    if (looksLikePath) return std::filesystem::path(std::string(slotOrPath));
    if (!valid_save_slot_name(slotOrPath)) {
        if (error) *error = "invalid save slot name '" + std::string(slotOrPath) + "' (use 1-64 of A-Z a-z 0-9 _ - . or a path to a .dvesave)";
        return std::nullopt;
    }
    return impl_->saveDirectory / (std::string(slotOrPath) + std::string(kGameSaveExtension));
}

std::optional<PlayerSaveResult> PlayerApp::save_game(std::string_view slotOrPath, std::string* error) {
    Impl& impl = *impl_;
    const auto path = resolve_save(slotOrPath, error);
    if (!path) return std::nullopt;
    GameSaveData data;
    data.metadata.gameName = impl.manifest.name;
    data.metadata.gameVersion = impl.manifest.version;
    data.metadata.scenePath = impl.session.scenePath;
    data.metadata.tickCount = impl.ticks;
    data.metadata.worldStateHash = impl.session.world->state_hash();
    data.metadata.info["physics"] = impl.session.physicsBackend;
    data.world = impl.session.world->capture_save_state();
    if(impl.session.prototype){
        const auto state=impl.session.prototype->mecha_save_state();
        if(!state.empty()){
            auto& bytes=data.gameSections["game.mecha.v1"];
            bytes.reserve(state.size());
            for(const unsigned char value:state)bytes.push_back(static_cast<std::byte>(value));
        }
    }
    if (!impl.session.levelData.empty()) data.gameSections["player.level.v1"] = impl.session.levelData;
    data.runtimes = capture_game_runtime_state(*impl.session.world);
#if defined(DVE_HAVE_LUA)
    if (impl.session.script) {
        std::string scriptError;
        auto scriptState = impl.session.script->save_state(&scriptError);
        if (!scriptState) {
            if (error) *error = "script state: " + scriptError;
            return std::nullopt;
        }
        data.scriptState = std::move(*scriptState);
    }
#endif
    PlayerSaveResult result;
    if (!impl.codec->write_file(*path, data, &result.stats, error)) return std::nullopt;
    result.path = *path;
    result.tickCount = data.metadata.tickCount;
    result.worldStateHash = data.metadata.worldStateHash;
    return result;
}

std::optional<PlayerLoadResult> PlayerApp::load_game(std::string_view slotOrPath, std::string* error) {
    Impl& impl = *impl_;
    // As in load_level: the loaded scene's startup script may ask for a level or a save, and
    // those requests stand; the running game's are dropped, and put back on any failure.
    std::optional<Impl::Level> oldNext; std::vector<PendingSaveRequest> oldPending; bool staged{};
    const auto fail = [&](std::string message) -> std::optional<PlayerLoadResult> {
        if (staged) { impl.nextLevel = oldNext; impl.pending = oldPending; }
        if (error) *error = std::move(message);
        return std::nullopt;
    };
    const auto path = resolve_save(slotOrPath, error);
    if (!path) return std::nullopt;
    PlayerLoadResult result;
    result.path = *path;
    std::string stepError;
    const auto data = impl.codec->read_file(*path, {}, &result.read, &stepError);
    if (!data) return fail(stepError);
    if (result.read.source == SaveGameReadSource::Backup)
        impl.log("save " + path->string() + " was unreadable (" + result.read.primaryError + "); loaded the backup");
    if (data->metadata.gameName != impl.manifest.name)
        return fail("the save is for '" + data->metadata.gameName + "', not '" + impl.manifest.name + "'");
    if (data->metadata.scenePath.empty()) return fail("the save does not name a scene");

    PlayerSession fresh;
    std::vector<std::byte> levelData;
    if (const auto it = data->gameSections.find("player.level.v1"); it != data->gameSections.end()) levelData = it->second;
    oldNext = impl.nextLevel; oldPending = impl.pending; staged = true;
    impl.nextLevel.reset(); impl.pending.clear();
    if (!impl.build_session(fresh, data->metadata.scenePath, std::move(levelData), false, &stepError)) return fail(stepError);
    if (const auto saved = data->metadata.info.find("physics");
        saved != data->metadata.info.end() && saved->second != fresh.physicsBackend)
        impl.log("save was made with " + saved->second + " physics; continuing with " + fresh.physicsBackend);
    GameWorldRestoreOptions restoreOptions;
    restoreOptions.keepUnboundTimers = true;   // named Lua timers are bound again by load_state
    if (!fresh.world->restore_save_state(data->world, &result.restore, &stepError, restoreOptions)) return fail(stepError);
    result.worldStateHash = fresh.world->state_hash();
    // Legacy world hashes included accumulated float time. Container and source-asset
    // hashes still validate old saves; compare the new simulation hash only for v3 clocks.
    if (data->world.integerClock && result.worldStateHash != data->metadata.worldStateHash)
        return fail("restored world does not match the save (state hash differs)");
    if (!restore_game_runtime_state(*fresh.world, data->runtimes, &result.runtimes, &stepError)) return fail(stepError);
    for (const std::string& warning : result.runtimes.warnings) impl.log("save: " + warning);
#if defined(DVE_HAVE_LUA)
    if (fresh.script && data->scriptState) {
        if (!fresh.script->load_state(*data->scriptState, &stepError)) return fail("script state: " + stepError);
    }
#endif
    result.namedTimersRestored = result.restore.timersUnbound - fresh.world->unbound_timer_ids().size();
    result.timersDropped = result.restore.timersDropped + fresh.world->drop_unbound_timers();
    if (result.timersDropped != 0U)
        impl.log(std::to_string(result.timersDropped) + " saved timer(s) had no callback after boot and were dropped");

    std::string mechaState;
    if(const auto it=data->gameSections.find("game.mecha.v1");it!=data->gameSections.end()){
        if(it->second.size()>65536U)return fail("mecha save section exceeds 64 KiB");
        mechaState.reserve(it->second.size());
        for(const auto value:it->second)mechaState.push_back(static_cast<char>(value));
    }
    if(fresh.prototype&&!fresh.prototype->after_restore(&stepError,mechaState))return fail(stepError);
    fresh.world->set_frame_presentation(impl.session.world->frame_presentation());
    // Swap in the new world; the old session (script host first) is destroyed here.
    { PlayerSession old = std::move(impl.session); }
    impl.session = std::move(fresh);
    impl.leave_sounds();
    impl.input.reset_timeline();
    impl.ticks = data->metadata.tickCount;
    result.tickCount = impl.ticks;
    return result;
}

} // namespace dve::player
