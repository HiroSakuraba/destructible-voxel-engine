#include <SDL3/SDL_main.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dve/audio/midi.hpp"
#include "dve/editor_midi.hpp"
#include "dve/audio/sdl_synth_audio_device.hpp"
#include "dve/editor_accessibility.hpp"
#include "dve/editor_native.hpp"
#include "dve/editor_scene_export.hpp"
#include <fstream>
#include <sstream>
#include "dve/editor_runtime_settings.hpp"
#include "dve/editor_native_renderer.hpp"
#include "dve/editor_platform_bridge.hpp"
#include "dve/editor_sdl_canvas.hpp"
#include "dve/editor_ui_zoom.hpp"
#include "dve/platform/sdl_application_host.hpp"

int main(int argc, char** argv) {
    using namespace dve::editor;
    using namespace dve::platform;

    bool smoke = false;
    std::filesystem::path scenePath;
    std::filesystem::path accessibilityDump;
    std::filesystem::path projectRoot = std::filesystem::current_path();
    std::filesystem::path liveMcpRuntimeDirectory;
    bool liveMcp = false;
    bool liveMcpReadOnly = false;
    std::vector<std::string> dispatchActions;
    std::filesystem::path screenshot;
    std::filesystem::path mapsynthDiffuse;
    std::filesystem::path peelSource;
    std::optional<float> cliZoom;
    int initialWidth = 1280;
    int initialHeight = 800;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--smoke") smoke = true;
        else if (argument == "--scene" && index + 1 < argc) scenePath = argv[++index];
        else if (argument == "--project-root" && index + 1 < argc) projectRoot = argv[++index];
        else if (argument == "--mapsynth" && index + 1 < argc) mapsynthDiffuse = argv[++index];
        else if (argument == "--peel" && index + 1 < argc) peelSource = argv[++index];
        else if (argument == "--live-mcp") liveMcp = true;
        else if (argument == "--live-mcp-read-only") { liveMcp = true; liveMcpReadOnly = true; }
        else if (argument == "--live-mcp-runtime-dir" && index + 1 < argc) liveMcpRuntimeDirectory = argv[++index];
        else if (argument == "--accessibility-dump" && index + 1 < argc) accessibilityDump = argv[++index];
        else if (argument == "--dispatch" && index + 1 < argc) dispatchActions.push_back(argv[++index]);
        // Headless verification helpers (same flags as the X11 host). --screenshot writes a BMP.
        else if (argument == "--screenshot" && index + 1 < argc) screenshot = argv[++index];
        else if (argument == "--ui-zoom" && index + 1 < argc) cliZoom = std::strtof(argv[++index], nullptr);
        else if (argument == "--window-size" && index + 1 < argc) {
            const std::string size = argv[++index];
            if (const auto x = size.find('x'); x != std::string::npos) {
                initialWidth = std::max(640, std::atoi(size.substr(0, x).c_str()));
                initialHeight = std::max(480, std::atoi(size.substr(x + 1).c_str()));
            }
        }
    }

    try {
        EditorDocument document = make_new_project_document();
        if (!scenePath.empty()) {
            std::string loadError;
            auto loaded = EditorDocument::load(scenePath, &loadError);
            if (!loaded) throw std::runtime_error(loadError);
            document = std::move(*loaded);
        }
        // Load persisted preferences before constructing the audio engine/device.
        NativeEditorController controller{EditorWorkspace(std::move(document)),
            std::filesystem::current_path() / ".dve" / "user" / "editor_settings.txt",
            projectRoot / ".dve" / "project" / "editor_settings.txt"};
        controller.configure_ai_assistant(projectRoot);
#if defined(SDL_MAJOR_VERSION) && SDL_MAJOR_VERSION >= 3
        // Snapshot the unsaved document into a private session. Publish a
        // revision only once all object files and the camera are ready.
        namespace fs=std::filesystem;
        fs::path session;
        std::string previousScene;
        std::string pendingScene;
        double changedAt=0, nextCheck=0;
        unsigned snapshot=0, command=0;
        bool groundOpen=false;
        auto publish=[&](bool force) {
            const auto& doc=controller.workspace().document();
            const auto& camera=controller.camera();
            std::ostringstream pose;
            const auto point=[&](auto p){pose<<p.x<<","<<p.y<<","<<p.z;};
            point(camera.position); pose<<" -> "; point(camera.target);
            const auto key=doc.path().string()+"|"+std::to_string(doc.revision())+"|"+pose.str();
            const auto now=SDL_GetTicksNS()*1e-9;
            if (!force) {
                if (key!=pendingScene) {pendingScene=key; changedAt=now; return;}
                if (key==previousScene || now-changedAt<0.45) return;
            }
            const auto folder=session/std::to_string(++snapshot);
            if (snapshot>4 && session.parent_path().is_absolute()) {
                // Only remove numbered snapshots created inside our private session.
                std::error_code ec;
                const auto expired=session/std::to_string(snapshot-4);
                if (fs::weakly_canonical(expired,ec)==expired && !ec && expired.parent_path()==session)
                    fs::remove_all(expired,ec);
            }
            fs::create_directories(folder);
            EditorSceneExportOptions options;
            options.projectRoot=projectRoot;
            const auto result=export_editor_scene(doc,controller.materials(),folder/"live.dvoxscene.json",options);
            if (result.success && !result.objects.empty()) {
                std::ofstream(folder/"camera.txt")<<pose.str();
            } else {
                std::ofstream(folder/"error.txt")<<(result.error.empty()?"No exportable objects in the editor":result.error);
            }
            std::ofstream(session/"revision.txt")<<snapshot;
            previousScene=pendingScene=key;
        };
        controller.set_optics_launcher([bin=fs::absolute(argv[0]).parent_path()] {
            const auto tool=fs::path(__FILE__).parent_path().parent_path()/"tools"/"forge_optics.py";
#ifdef _WIN32
            const auto engine=bin/"dve_optics.exe";
            const char* interpreter="pythonw";
#else
            const auto engine=bin/"dve_optics";
            const char* interpreter="python3";
#endif
            if (!fs::is_regular_file(tool) || !fs::is_regular_file(engine)) return false;
            const auto script=tool.string(), executable=engine.string();
            const char* args[]{interpreter,script.c_str(),"--engine",executable.c_str(),nullptr};
            auto* child=SDL_CreateProcess(args,false);
            if (!child) return false;
            SDL_DestroyProcess(child);
            return true;
        });
        controller.set_ground_launcher([&, bin=std::filesystem::absolute(argv[0]).parent_path()] {
            const auto tool = fs::path(__FILE__).parent_path().parent_path() / "tools" / "ground_studio.py";
            if (!fs::is_regular_file(tool)) return false;
            if (!session.empty() && fs::exists(session/"alive") && !fs::exists(session/"closed")) {
                groundOpen=true; publish(true); return true;
            }
            session=bin/("ground-live-"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
            if (!fs::create_directory(session)) return false;
            snapshot=0;
            publish(true);
            const auto file=tool.string(), folder=bin.string(), project=projectRoot.string(), link=session.string();
#ifdef _WIN32
            const char* interpreter="pythonw";
#else
            const char* interpreter="python3";
#endif
            const char* args[]{interpreter,file.c_str(),"--bin",folder.c_str(),"--project",project.c_str(),"--live",link.c_str(),nullptr};
            auto* child=SDL_CreateProcess(args,false);
            if (!child) return false;
            SDL_DestroyProcess(child);
            groundOpen=true;
            return true;
        });
#endif
        if (cliZoom) {
            // Session-scope override for this run; hotkeys / Settings > Apply persist to User.
            (void)controller.workspace().settings().set(SettingScope::Session, kUiZoomSettingId,
                                                        static_cast<double>(snap_ui_zoom(*cliZoom)));
            controller.workspace().synchronize_preferences_from_settings();
        }
        if (liveMcp) {
            dve::ai::LiveEditorMcpHostOptions liveOptions;
            liveOptions.projectRoot = projectRoot;
            liveOptions.runtimeDirectory = liveMcpRuntimeDirectory;
            liveOptions.approvalPolicy = liveMcpReadOnly
                ? dve::ai::AiApprovalPolicy::ReadOnlyOnly : dve::ai::AiApprovalPolicy::AskForChanges;
            std::string liveError;
            if (!controller.start_live_mcp_host(std::move(liveOptions), &liveError))
                throw std::runtime_error("could not start live-editor MCP host: " + liveError);
            std::cerr << "DVE live-editor MCP descriptor: "
                      << controller.live_mcp_status().descriptorPath << '\n';
        }
        for (const std::string& action : dispatchActions) (void)controller.dispatch_action(action);
        if (!mapsynthDiffuse.empty() || !peelSource.empty()) {
            const bool loaded = !peelSource.empty()
                ? (controller.dispatch_action("material.library") &&
                   controller.material_panel_import_peel(std::filesystem::absolute(peelSource)))
                : (controller.dispatch_action("material.mapsynth") &&
                   controller.material_panel_import_mapsynth(std::filesystem::absolute(mapsynthDiffuse)));
            if (!loaded)
                throw std::runtime_error(controller.material_panel().message);
        }
        if (smoke && !screenshot.empty() && controller.material_panel().open && controller.material_panel().preview) {
            const auto& preview = controller.material_panel().preview;
            const auto deadline = SDL_GetTicksNS() + 20'000'000'000ULL;
            while (!preview->image() && SDL_GetTicksNS() < deadline) SDL_Delay(10);
            const auto image = preview->image();
            if (!image || !image->error.empty())
                throw std::runtime_error(image ? image->error : "Material preview timed out");
        }

        SdlApplicationHost host;
        std::string error;
        WindowDesc window;
        window.title = "Destructible Voxel Engine Editor";
        window.width = initialWidth;
        window.height = initialHeight;
        window.highDpi = std::get<bool>(controller.workspace().settings().value("render.high_dpi"));
        window.hidden = smoke;
        if (!host.create_window(window, &error)) throw std::runtime_error(error);

        EditorPlatformBridge bridge(controller, &host);
        SdlEditorCanvas canvas(host.native_window_handle(), &error);
        if (!canvas.valid()) throw std::runtime_error(error);
        // UI zoom: the controller runs at floor(window / zoom) logical pixels; the canvas maps
        // logical -> drawable pixels (zoom x HiDPI density) and the bridge maps pointers back.
        // Ctrl+= / Ctrl+- / Ctrl+0 are handled by the controller and update `editor.ui_scale`.
        float appliedZoom = 0.0F;
        float appliedDensity = 0.0F;
        int logicalWidth = 0;
        int logicalHeight = 0;
        const auto sync_zoom = [&](const WindowMetrics& metrics) {
            controller.set_ui_zoom_window_limit(max_ui_zoom_for_window(metrics.logicalWidth, metrics.logicalHeight));
            const float zoom = controller.effective_ui_zoom();
            const float density = metrics.logicalWidth > 0 && metrics.drawableWidth > 0
                ? static_cast<float>(metrics.drawableWidth) / static_cast<float>(metrics.logicalWidth) : 1.0F;
            if (zoom != appliedZoom || density != appliedDensity) {
                appliedZoom = zoom;
                appliedDensity = density;
                canvas.set_ui_zoom(zoom, density);
                bridge.set_ui_zoom(zoom);
            }
            const int nextWidth = ui_zoom_logical_extent(metrics.logicalWidth, zoom);
            const int nextHeight = ui_zoom_logical_extent(metrics.logicalHeight, zoom);
            if (nextWidth != logicalWidth || nextHeight != logicalHeight) {
                logicalWidth = nextWidth;
                logicalHeight = nextHeight;
                controller.resize(logicalWidth, logicalHeight);
            }
        };
        sync_zoom(host.window_metrics());

        // Audio is optional: machines without an audio device (CI, containers, remote
        // desktops) still get a working editor, just silent. The synth keeps rendering into
        // the mixer so meters and offline features behave the same.
        std::string audioError;
        dve::audio::SdlSynthAudioDevice audioDevice(controller.audio_mixer(),
            {RuntimeSettingsReader(controller.workspace().settings()).integer("audio.buffer_frames")}, &audioError);
        if (audioDevice.valid()) {
            const auto device = audioDevice.status();
            controller.workspace().log().add(EditorLogLevel::Info,
                "Audio engine " + std::to_string(device.engineSampleRate) + " Hz; device " +
                (device.deviceFormatKnown ? std::to_string(device.deviceSampleRate) + " Hz, " +
                    std::to_string(device.deviceBufferFrames) + " frames" : "format unknown") +
                "; requested " + std::to_string(device.requestedBufferFrames) + " frames" +
                (device.bufferHintAccepted ? "" : " (buffer hint unavailable)"));
        }
        const std::string audioStatus = audioDevice.valid()
            ? std::string(audioDevice.backend_name())
            : std::string("unavailable (") + (audioError.empty() ? "no audio device" : audioError) + ")";
        if (!audioDevice.valid()) {
            std::cerr << "dve_desktop_editor: audio unavailable, continuing without sound: "
                      << (audioError.empty() ? "no audio device" : audioError) << '\n';
        }

        // MIDI: shared with the X11 editor (dve/editor_midi.hpp). The input port comes from the
        // `midi.input_port` setting (Auto skips Midi Through); hotplug runs on a worker thread.
        controller.set_wake_callback(host.wake_callback());
        const EditorMidiStartResult midiStart = start_editor_midi(controller);
        const std::string midiStatus = midiStart.backendName;

        if (!accessibilityDump.empty()) {
            if (!save_accessibility_tree_json(accessibilityDump, build_editor_accessibility_tree(controller), &error))
                throw std::runtime_error(error);
        }

        int frames = 0;
        std::optional<bool> requestedVsync;
        double previous = host.monotonic_seconds();
        // Redraw at up to 125 fps while input arrives or the editor animates, and on input/task completion
        // once it has been idle for a second (with a one-second device discovery deadline). Input still wakes the wait at once, so
        // this only saves the CPU and GPU work of redrawing a frame nobody is changing.
        constexpr double kFullRateAfterInputSeconds = 1.0;
        double lastInput = previous;
#if defined(SDL_MAJOR_VERSION) && SDL_MAJOR_VERSION >= 3
        auto* groundRenderer=SDL_GetRenderer(static_cast<SDL_Window*>(host.native_window_handle().window));
        std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)> groundImage(nullptr,SDL_DestroyTexture);
#endif
        while (!controller.quit_requested()) {
            const double frameStart = host.monotonic_seconds();
            PlatformEvent event;
            while (host.poll_event(event)) {
#if defined(SDL_MAJOR_VERSION) && SDL_MAJOR_VERSION >= 3
                if (groundOpen && event.type==EventType::PointerButtonDown) {
                    const auto zoom=controller.effective_ui_zoom();
                    const int x=int(event.x/zoom)-24,y=int(event.y/zoom)-276;
                    if (x>=0 && x<320 && y>=0 && y<30) {
                        if (x>=240) groundOpen=false;
                        else if (x>=160) publish(true);
                        else std::ofstream(session/"command.txt")<<++command<<" "<<(x<80?-1:1);
                        continue;
                    }
                }
#endif
                bridge.handle_event(event);
                lastInput = frameStart;
            }

            const double now = host.monotonic_seconds();
            bridge.update(static_cast<float>(now - previous));
            controller.update(static_cast<float>(now - previous));
            bridge.sync_pointer_capture();
            previous = now;
            sync_zoom(host.window_metrics());
            controller.set_system_theme_light(SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT);
            const bool vsync = std::get<bool>(controller.workspace().settings().value("render.vsync"));
            if (requestedVsync != vsync) {
                requestedVsync = vsync;
                std::string vsyncError;
                if (!canvas.set_vsync(vsync, &vsyncError))
                    std::cerr << "SDL vsync: " << vsyncError << '\n';
            }
            host.set_window_title(controller.workspace().document().name() +
                                  (controller.workspace().document().dirty() ? " *" : "") +
                                  " - DVE Desktop Editor");

            if (!canvas.begin_frame(0x07101DU, &error)) throw std::runtime_error(error);
            render_native_editor(canvas, controller, logicalWidth, logicalHeight);
#if defined(SDL_MAJOR_VERSION) && SDL_MAJOR_VERSION >= 3
            if (groundOpen) {
                if (now>=nextCheck) {
                    nextCheck=now+0.25;
                    if (fs::exists(session/"closed")) groundOpen=false;
                    else if (fs::exists(session/"alive")) publish(false);
                    std::ifstream input(session/"view.ppm",std::ios::binary);
                    std::string magic;
                    int w=0,h=0,max=0;
                    if (input>>magic>>w>>h>>max && magic=="P6" && w==320 && h==180 && max==255) {
                        input.get();
                        std::vector<char> pixels(w*h*3);
                        if (input.read(pixels.data(),pixels.size())) {
                            if (!groundImage) groundImage.reset(SDL_CreateTexture(groundRenderer,SDL_PIXELFORMAT_RGB24,SDL_TEXTUREACCESS_STATIC,w,h));
                            if (groundImage) SDL_UpdateTexture(groundImage.get(),nullptr,pixels.data(),3*w);
                        }
                    }
                }
                canvas.fill({18,60,332,252},0x102229U);
                std::string title;
                std::getline(std::ifstream(session/"label.txt"),title);
                canvas.text(25,66,title.empty()?"Ground Studio - preparing":title.substr(0,36),0x9BF0CCU);
                if (groundImage) {
                    const float factor=controller.effective_ui_zoom()*host.window_metrics().drawableWidth/std::max(1,host.window_metrics().logicalWidth);
                    const SDL_FRect box{24*factor,90*factor,320*factor,180*factor};
                    SDL_RenderTexture(groundRenderer,groundImage.get(),nullptr,&box);
                }
                const char* labels[]{"< Prev","Next >","Refresh","Hide"};
                for (int i=0;i<4;++i) {
                    canvas.fill({24+i*80,276,78,28},0x254B50U);
                    canvas.text(31+i*80,282,labels[i],0xEBFFF5U);
                }
            }
#endif
            if (!screenshot.empty() && frames == 2) {
                if (!canvas.save_screenshot_bmp(screenshot, &error)) throw std::runtime_error("screenshot: " + error);
            }
            if (!canvas.end_frame(&error)) throw std::runtime_error(error);

            ++frames;
            if (smoke && frames == 2 && dispatchActions.empty()) {
                (void)controller.dispatch_action("physics.simulate");
                (void)controller.dispatch_action("physics.stop");
                (void)controller.dispatch_action("window.toggle_synth");
                (void)controller.dispatch_action("window.toggle_audio");
                (void)controller.synthesizer().note_on(60, 0.8F);
            }
            if (smoke && frames == 3) (void)controller.synthesizer().note_off(60);
            if (smoke && frames >= 4) break;
            // Input may wake the latter half of the 8 ms budget. The 4 ms floor
            // bounds rendering to 250 fps even under a high-frequency motion stream.
            if (!controller.quit_requested()) {
                const bool fullRate = controller.animating() || frameStart - lastInput < kFullRateAfterInputSeconds;
                const auto cap = std::get<std::int64_t>(controller.workspace().settings().value("render.frame_limit"));
                const auto floor = editor_frame_floor(cap);
                if(fullRate) {
                    (void)host.wait_for_frame(frameStart,std::max(std::chrono::milliseconds(8),floor),floor);
                } else {
                    const auto deadline=host.monotonic_nanoseconds()+static_cast<std::uint64_t>(controller.idle_update_seconds()*1.0e9);
                    (void)host.wait_until(deadline);
                }
            }
        }

        if (smoke) {
            std::cout << "dve_desktop_editor: PASS\n"
                      << "backend=" << host_backend_name(host.backend()) << '\n'
                      << "objects=" << controller.workspace().document().objects().size() << '\n'
                      << "draw_items=" << controller.draw_items().size() << '\n'
                      << "audio=" << audioStatus << '\n'
                      << "midi=" << midiStatus << '\n'
                      << "midi_input=" << controller.midi_input_summary() << '\n'
                      << "ui_zoom=" << format_ui_zoom_percent(controller.effective_ui_zoom()) << '\n'
                      << "text=" << canvas.text_backend() << '\n'
                      << "synth_frames=" << controller.synthesizer().meters().renderedFrames << '\n';
        }
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "dve_desktop_editor: FAIL: " << exception.what() << '\n';
        return 1;
    }
}
