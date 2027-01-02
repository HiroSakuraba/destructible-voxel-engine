// dve_player: runs a game built on the engine from a .dvepak (or a loose project folder)
// in an SDL3 window, rendered on the CPU by the reference tracer (see docs/PACKAGING.md).
//
//   dve_player [game.dvepak | project-dir] [options]      (no argument: pak next to the exe)
//
// This file is only glue: argument parsing, the SDL window/texture presenter and the
// optional audio device. Everything else is platform-neutral in dve_player_runtime.
#include "dve/player/scene_admission.hpp"
#ifdef DVE_HAVE_SNOWFLAKE_GPU
#include "dve/rtp_volume_view.hpp"
#include "dve/cryo/snowflake_gpu.hpp"
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <cctype>
#include <fstream>
#include <charconv>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(DVE_PLAYER_HAVE_AUDIO)
#include "script_audio.hpp"
#endif
#include "video_writer.hpp"
#include "dve/weather_climate.hpp"
#include "dve/lightning.hpp"
#if defined(DVE_PLAYER_HAVE_AUDIO)
#include "dve/thunder.hpp"
#include "dve/vegetation.hpp"
#include "dve/audio/mixer.hpp"
#include "dve/audio/sdl_synth_audio_device.hpp"
#include "dve/audio/vehicle_audio.hpp"
#endif
#include "dve/content_source.hpp"
#include "dve/platform/sdl_application_host.hpp"
#include "dve/player/frame_image.hpp"
#include "dve/player/lapidary_bench.hpp"
#include "rainbow_benchmark.hpp"
#include "player_world.hpp"
#include "dve/player/player_app.hpp"
#include "dve/render/light_kinds.hpp"
#include "dve/render/image_denoiser.hpp"
#if defined(DVE_ENABLE_RTP_PLUGIN)
#include "dve/render/scene_voxel_grid.hpp"
#include "dve/rtp_plugin.hpp"
#include "particle_lab.hpp"
#if defined(DVE_FOUNDRY_COMPUTE)
#include "particle_compute.hpp"
#endif
#endif
#include "dve/player/player_renderer.hpp"
#include "dve/player/render_profile.hpp"
#if defined(DVE_PLAYER_HAVE_CYCLES)
#include "../src/player/cycles/cycles_renderer.hpp"
#endif
#include "prism_gallery.hpp"
#include "forge_front.hpp"
#include "dve/player/stream_placements.hpp"
#if defined(DVE_PLAYER_HAVE_RAYSYNAPSE)
#include "../src/player/raysynapse_renderer.hpp"
#endif
#include "dve/scene_looks.hpp"
#if defined(DVE_PLAYER_HAVE_VULKAN)
#include "dve/player/vulkan_player_renderer.hpp"
#endif
#include "dve/version.hpp"

#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall QueryThreadCycleTime(void*, unsigned long long*);
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread();
#endif
namespace {

// Millions of processor cycles this thread has run since the last call; 0 where that cannot be asked.
double thread_mcycles_since(std::uint64_t& last) {
#if defined(_WIN32)
    unsigned long long now = 0;
    if (QueryThreadCycleTime(GetCurrentThread(), &now) == 0) return 0.0;
    const double ran = last != 0U ? static_cast<double>(now - last) / 1.0e6 : 0.0;
    last = now;
    return ran;
#else
    (void)last; return 0.0;
#endif
}

using namespace dve;
using namespace dve::player;
using Clock = std::chrono::steady_clock;


#if defined(DVE_PLAYER_HAVE_AUDIO)
void play_ground_step(audio::AudioMixer& mixer, const GameWorld::GroundSound& sound) {
    using enum StepKind;
    const auto preset = [](StepKind kind) {
        switch (kind) {
        case Wood: return "Wooden Floor Footsteps";
        case Metal: return "Metal Catwalk Footsteps";
        case Gravel: return "Gravel Path Footsteps";
        case Grass: case Soil: return "Grass Footsteps";
        case Mud: return "Deep Mud Footsteps";
        case Sand: return "Dry Quartz Sand Footstep";
        case Ice: case Snow: return "Powder Snow Footstep Squeak";
        case Glass: return "Broken Glass Footsteps";
        case Carpet: return "Carpet Footsteps";
        case Leaves: return "Dry Forest Leaves Crackle";
        case Water: return "Wet Swash Sand Squelch";
        default: return "Concrete Footsteps";
        }
    };
    const auto& step = sound.audio;
    auto patch = audio::procedural_preset_patch(preset(step.family));
    if (!patch) return;
    if (step.blend > 0.0F) {
        if (auto other = audio::procedural_preset_patch(preset(step.blendFamily)))
            *patch = audio::morph_procedural_patches(*patch, *other, step.blend);
    }
    patch->set("pace", 0);
    patch->set("weight", step.weight);
    patch->set("heel", step.heel);
    patch->set("wet", step.wet);
    patch->set("squeak", step.squeak);
    patch->set("thud_ring", patch->get("thud_ring") * step.decayScale);
    audio::PlayProceduralDesc desc;
    desc.patch = std::move(*patch);
    desc.emitter.position = {sound.position.x, sound.position.y, sound.position.z};
    (void)mixer.play_procedural(desc);
}

// M5 mecha audio is synthesized into five short resident samples. The callback
// never synthesizes, allocates, or reads the game world; it only mixes resident voices.
class MechaAudioDriver {
public:
 explicit MechaAudioDriver(audio::AudioMixer& mixer):mixer_(mixer){
  const auto rate=mixer_.sample_rate();
  const std::array<float,5> pitches{155.F,67.F,93.F,240.F,315.F};
  const std::array<float,5> lengths{.085F,.41F,.26F,.12F,.28F};
  for(std::size_t i=0;i<samples_.size();++i){
   audio::ResidentSampleDesc desc;
   desc.name=std::array<std::string,5>{"Autocannon","Rocket","Explosion","Incoming fire","Boost"}[i];
   desc.sampleRate=rate;desc.channels=1;
   const auto frames=std::max<std::uint32_t>(128U,std::uint32_t(float(rate)*lengths[i]));
   desc.samples.resize(frames);
   std::uint32_t noise=0x9E3779B9U ^ std::uint32_t(i*7919U);
   for(std::uint32_t n=0;n<frames;++n){
    const float t=float(n)/float(rate),phase=6.283185307F*pitches[i]*t;
    noise^=noise<<13;noise^=noise>>17;noise^=noise<<5;
    const float white=(float(noise&65535U)/32767.5F-1.F);
    const float decay=std::exp(-(i==1?6.F:18.F)*t);
    const float amplitude=std::clamp(1.F-float(n)/float(frames),0.F,1.F);
    const float wave= i==0?.55F*white+.45F*std::sin(phase):
                      i==1?.8F*std::sin(phase*(1.F-0.8F*t))+.2F*white:
                      i==2?.65F*white+.35F*std::sin(phase):
                      i==3?.12F*white+.88F*std::sin(phase):
                           .4F*white+.6F*std::sin(phase*(1.F+2.F*t));
    desc.samples[n]=.28F*wave*decay*amplitude;
   }
   samples_[i]=mixer_.register_resident_sample(std::move(desc));
  }
 }
 void update(const PrototypeHud* hud){
  if(!hud||!hud->mecha){ready_=false;return;}
  const auto& x=hud->mechAudio;
  const std::array<std::uint64_t,5> counters{
   x.primaryShots,x.rockets,x.impacts,x.enemyShots,x.boostUses};
  if(!ready_){last_=counters;ready_=true;return;}
  for(std::size_t i=0;i<counters.size();++i){
   if(counters[i]<last_[i]){last_[i]=counters[i];continue;}
   const auto emitted=std::min<std::uint64_t>(counters[i]-last_[i],2U);
   for(std::uint64_t j=0;j<emitted;++j)if(samples_[i]){
    audio::PlaySampleDesc p;
    p.sample=samples_[i];p.loop=false;p.spatialized=false;
    p.priority=audio::AudioPriority::Important;
    p.gain=i==0?.38F:i==2?.48F:.32F;
    (void)mixer_.play_sample(p);
   }
   last_[i]=counters[i];
  }
 }
private:
 audio::AudioMixer& mixer_;
 std::array<audio::SampleId,5> samples_{};
 std::array<std::uint64_t,5> last_{};
 bool ready_{};
};
#endif

constexpr const char* kUsage = R"(usage: dve_player [<game.dvepak> | <project-dir>] [options]
       dve_player --benchmark rainbow [--list | --preset NAME[,NAME...]] [--quick] [--headless]
                  [--resolution 360p|720p|1080p|1440p] [--repeat 1..9] [--output DIR]

content (first match wins; default: <exe>.dvepak, game.dvepak, content/game.dvepak next to the exe)
  --pak <file>              mount a .dvepak
  --project <dir>           run a loose project folder (development)
  --scene <path>            content path of the scene (default: game.dvegame entryScene)
window / rendering
  --size WxH                window size (default: game_settings.txt width/height)
  --fullscreen              fullscreen window
  --render-size WxH         CPU render resolution (default 480x270 x settings renderScale)
  --render-scale f          render at window size x f instead of a fixed size
  --threads N               CPU render threads (0 = all cores, default)
  --xess MODE               Vulkan XeSS-SR, off (default), aa, ultra-quality-plus,
                            ultra-quality, quality, balanced, performance or ultra-performance
  --render-profile realtime|cinematic|movie|reference
                            choose defaults for the active scene, explicit flags win
  --print-render-settings   show player overrides and exit before opening a scene
  --renderer cpu|vulkan|raysynapse|cycles   renderer backend (default cpu)
                            cycles uses the optional Windows Cycles 5.3 plugin for offline renders
                            DVE_CYCLES_DEVICE=oneapi (default) or cpu
                            DVE_VULKAN_VALIDATION=1 enables the Khronos validation layer
  --draw-hidden             vulkan: also draw what neither the camera nor a shadow map can see (same picture;
                            to measure what leaving it out saves)
  --no-overlap              vulkan: wait for the graphics card after every submission instead of preparing the
                            next frame meanwhile (same picture; for comparisons)
  --frame-times <file.csv>  write a line for every frame: its times, draw calls and bytes sent to the
                            graphics card
  --shots <folder>          write the pictures that scripts take (world.take_picture) there as <name>.png
  --set <name>=<number>     give scripts a number (world.get_global) before they run (repeatable)
  --script <file.lua>       run this file after the game's own scripts, in every level (repeatable): it can add
                            world.on_tick listeners to log, steer, take pictures or quit without editing the game
  --record <video.mp4>      record every frame with ffmpeg (on the PATH); each frame is one fixed step
                            (--fixed-dt), so the video plays at game speed. No sound
  --ao screen|voxel|off     vulkan: ambient occlusion method (default screen: depth-buffer
                            marching; voxel: rays through the scene voxel grid; off: none)
  --ray-shadows             require ray-cast sun shadows (Vulkan or RaySynapse)
  --gi off|ambient|bounce|cascades|restir
                            vulkan: indirect light (default ambient: sky/ground hemisphere;
                            bounce: rays through the scene voxel grid, one bounce of sun and sky;
                            cascades: radiance cascades)
  --mesh-gi on|off          include opaque polygon surfaces in the bounce grid (default off)
  --grid-upload-kib N      stage the traced light grid in at most N KiB/frame (0 = immediate)
  --gpu-timing-live        poll completed GPU frame timings and report age and skipped samples
  --scatter-range M        stream Vulkan scatter within 1..5000 m (default unlimited)
  --scatter-vr             omnidirectional scatter residency (60 m unless overridden)
  --placements FILE        load a Stream placement sidecar and its sibling .dmesh prototypes (Vulkan)
  --gi-rays N               vulkan: rays per texel for bounce GI (default 32; half-resolution texels,
                            accumulated over frames; more = smoother, slower)
  --lab-quality realtime|movie   Foundry GPU presets. F6 switches without restarting
  --lab-switch-frame N       switch preset once before frame N (zero based)
  --lab-caustics glass|water|pool|off  Glass turntable, Foundry coolant or ripple tank
  --coolant-closeup         Focus the lab camera on the jet and wet apron
  --caustic-freeze          Hold the turntable or tank at its reference pose
  --caustic-bounces 0..12   Max light path interfaces (default 6, 0 for direct light)
  --lab-fog 0..1            Scattering density (glass .42, water .12)
  --caustic-ior 1..2.5      Index of refraction (glass 1.252, water 1.333)
  --caustic-angle degrees   Turntable angle (default 125)
  --particle-lab            Foundry with RTP, sparks, embers, ash and coolant (Vulkan or Cycles)
  --particle-overview       overhead RTS camera in Particle Lab
  --particle-sim cpu|gpu    Foundry particle trajectories (default cpu)
  --gas-sim cpu|gpu         Foundry staggered gas grid (default cpu)
  --liquid off|cpu|gpu      Foundry incompressible coolant (off keeps the original spray)
  --sim-audit               use reference transfers and check per-frame simulation diagnostics
  --particle-mask N         smoke 1, fire 2, embers 4, coolant 8, sparks 16, ash 32, clouds 64
  --particle-lights N       0 sun/sky, 1 add fire/debris, 2 add scene lamps, 3 both (default)
  --rtp-preset PATH         play a RealTimeParticle (.rtpp) fire or smoke effect in the scene
  --rtp-at X,Y,Z            foot of the effect in world metres (default: the ground under the
                            point the camera looks at)
  --rtp-size f              half the effect's width in metres (default: the effect's own size)
  --rtp-quality low|medium|high   smoke grid 24, 40 or 56 cells wide (default medium)
  --rtp-once                play a one-shot effect once instead of looping it
  --rtp-impacts             voxel damage inside the effect's volume sets off a burst there
  --baked-shadows FOLDER    vulkan: keep baked shadows there, so that they are worked out only once
  --vegetation FILE.veg     vulkan: grow a field of plants (docs/VEGETATION.md)
  --preset NAME             vulkan: show one named preset, camera and light included
                            (docs/PRESETS.md; dve_grow_plant --presets lists them)
  --preset-voxels           the same preset built of voxels
  --lapidary                vulkan: the gem cutter's workshop: saw, grind and polish rough opal (docs/LAPIDARY.md)
  --lapidary-stone NAME     begin with this opal preset
  --lapidary-keys KEYS      press these keys first, separated by commas (1,],return*3)
  --lapidary-save FILE      keep the progress there (default: lapidary.txt in the save folder; nothing without a window)
  --lapidary-light NAME     lamp, window, bulb, spot or uv; L changes it (default lamp)
  --lapidary-machines FOLDER   .dmesh parts of the machines (default assets/lapidary)
  --plant-store FOLDER      keep grown plants there (default for landscapes of scripts: plants in the save folder)
  --vegetation-quality game|film   override the file's preset
  --vegetation-view NAME    look from a view of the file
  --season 0..1             override the file's season: 0 summer, 0.45 full colour, 1 dry
  --wetness 0..1 --rain 0..1   override the file's water on leaves
  --voxel-lod PIXELS        Vulkan inverse voxel proxies below this cell size (try 0.75)
  --beam-edit               live emitter controls in the player. Tab selects, X/Y/Z move,
                            J/K/L aim, P power, B width, R reverse increments, F sun sheets,
                            N adds a copy, M removes, O prints reusable launch arguments
  --prism-gallery           underwater glass and spectrum demonstration (Vulkan)
  --caustics MODE           Vulkan off, realtime, vr or quality. F8 toggles, F7 changes fidelity
  --caustic-fog             trace sunlight through glass and ocean waves in Vulkan fog
  --r3v                     Vulkan fog beam preview (camera-relative if no --laser)
  --laser X,Y,Z,DX,DY,DZ,R,G,B,WIDTH,RANGE
                            world metres, direction, RGB watts, sigma and range in metres
                            implies --r3v, repeat for up to eight sources
  --sun AZIMUTH,ELEVATION   override the sun's direction, degrees
  --light KIND              vulkan: scene|sunlight|moonlight|starlight|led|limelight|incandescent|candle|uv|infrared
  --see HOW                 vulkan: eye|infrared|aerochrome|false-color|night|night-white|heat|heat-black|heat-iron|heat-rainbow
                            (keys with --free-camera or --vegetation: L next light, V next way of seeing)
  --projector FILE          Forge .dveproj slide and world-space light pose (Vulkan)
  --front FILE              animated Forge voxel workpiece (.dvefront), overrides scene geometry
  --film-lut FILE           visible multilayer reflectance table (.dvefilm, Vulkan)
  --film-object ID          restrict film to this object (default all)
  --film-material SLOT      restrict film to this material index (default all)
  --camera-profile FILE     Forge vertical field of view and RGB response (Vulkan, Cycles)
  --exposure x              with --vegetation: brightness of the picture (default 1)
  --cycles-exr FILE         scene-linear .exr, use {frame} for numbered sequences
  --cycles-frame-start N    first frame to trace, simulate preceding steps through --frames
  --cycles-resume on|off    reuse matching complete EXR frames
  --cycles-exr-precision P  half (default) or float
  --cycles-passes LIST      beauty (default), all, or data,lighting,denoise,crypto,groups,aov
  --cycles-shadow-catcher NAME  use matching scene objects as shadow catchers
  --cycles-film-transparent on|off  transparent environment behind the scene
  --cycles-samples N        Cycles sample cap (1..1048576), overrides --path-samples
  --cycles-bounces N        Cycles path depth (0..64), overrides --path-bounces
  --cycles-fstop N          lens f-number, zero disables depth of field
  --cycles-shutter DEG      trailing exposure (0 off, 180 half frame, 360 full frame)
  --cycles-rolling-shutter N  top-to-bottom scan fraction of exposure (0 global, 1 instantaneous rows)
  --cycles-focus M          focus plane distance in metres (see docs/CYCLES.md)
  --denoise intel|off       cycles: Intel Open Image Denoise or raw samples (default off)
  --denoise temporal        RaySynapse motion-compensated HDR filtering, independent of --aa
  --denoise simple|intel|vulkan|off  vulkan: what clears grain and jagged edges: DVE's own mixing of frames,
                            Open Image Denoise 3 via SYCL (intel) or Vulkan (vulkan; docs/IMAGE_DENOISER.md), or nothing
  --aa on|off               vulkan: smooth edges over frames (default: on with --vegetation)
  --still                   with --frames N: average the N frames of one moment into the screenshot
  --at SECONDS              with --still: which moment (default 1.7)
  --shadow-distance m --shadow-resolution n   vulkan: reach and texels of the sun's shadow maps
  --ibl split-sum|she       vulkan: glossy reflection model (default split-sum;
                             SHE fits asynchronously, fallback for sharp surfaces)
  --weather NAME            Vulkan or Cycles skies (default off): calm, breeze, rain, storm,
                            cirrus, dusk, highlands, coastal, cumulus, anvil,
                            lightning, altocumulus, iridescent, nacreous, sunset-tower,
                            silver-tower, cloud-sea, golden-cloud-sea, asperitas,
                            mammatus, lenticular, nimbostratus, cirrostratus, virga
                            (or none; before what the scene, its settings or scripts ask for),
                            auto: one after another, as they are likely at a place on Earth
  --weather-dials LIST      change it: cover=0..2 density=0.1..4 darkness=0..3 height=0.25..4 wind=0..8
                            haze=0..8 (1: as drawn) rain=0..1, with commas: cover=0.6,rain=0.3; on the ground:
                            ground=0..2 (how much the clouds dim its light) shadows=0..2 shadow_size=0.01..4
                            shapes=0|1 (clouds that stand in the world, or painted), change=0..20 (how fast they swell);
                            wet=0..1 (-1: as it rains) puddles=0..2; higher clouds: high=0..2 middle=0..2;
                            fade=0..120 (seconds from one sky to another) seed=0..9999 (other clouds of the same kind)
                            high_at=3..18 middle_at=2..8 (kilometres at which the higher clouds stand)
                            the place, for --weather auto: latitude=-90..90 altitude=METRES day=0..366 sea=0..1
                            humidity=0..1 temperature=CELSIUS (left out: what is usual there) mountains=0..1
                            spell=10..36000 (seconds until the next weather)
                            thunderstorms: lightning=0..20 (times as many flashes) strikes=0..1 (share that comes
                            down) storm_km=0.02..20 (how far away) forks=0..3 flicker=0..3 thunder=0..2 (loudness)
  --cloud-resolution full|half   Vulkan ray-marched skies (default full)
  --cloud-reuse on|off      draw a quarter of a ray-marched sky anew per frame (default on)
  --cloud-steps N|auto      their steps along each ray, 4..256: fewer are faster and grainier
                            (auto: 20, 48 or 76, whatever the sky was drawn for)
  --look <name>[:film]      sun, sky, weather, air and shadows that go together: fair-day, golden-hour, blue-hour,
                            pink-cloud-sea, golden-cloud-sea, soft-overcast, misty-morning, storm-light,
                            moonlit-night, studio. Drawn for games, or with :film for stills (docs/SCENE_LOOKS.md);
                            --sun, --weather, --exposure and the rest still change it
  --hdri FILE               linear Radiance HDR or OpenEXR world panorama
  --hdri-strength N         nonnegative world light multiplier (default 1)
  --hdri-rotation DEG       rotate panorama from +X toward +Z (default 0)
  --hdri-sun on|off         retain the scene sun with a panorama (default on)
  --sky colors|physical     override the scene's sky model (physical: atmosphere sky, sun colour and
                            sky light from the engine's atmosphere model)
  --free-camera             Maya-style Alt+mouse orbit/pan/dolly; RMB look; WASD move
  --no-vsync                vulkan: present without waiting for vertical blank (mailbox
                            when available, else immediate, which can tear)
  --tile-contrast           preserve base colour contrast at anti-tiled seams (Vulkan)
  --path-bounces N          override scene path depth (0..8, use reference quality)
  --path-samples N          override paths per pixel (1..256)
  --quality fast|balanced|reference   lighting cost (default fast: hard shadows,
                            ambient GI; reference keeps scene lighting and uses
                            Detail precision for Vulkan clouds and temporal AA)
  --headless                no window at all (render + readback only)
  --no-audio                do not open an audio device
  --no-script               do not run the Lua startup script
  --physics auto|reference|jolt
save games (quicksave / quickload: F5 / F9 unless game.dvegame binds them)
  --load <slot|file.dvesave> resume a save (a slot name is looked up in the save dir)
  --save-dir <dir>          save slots here (default $XDG_DATA_HOME/dve/<game>/saves)
deterministic runs (tests)
  --frames N                run exactly N fixed steps (one render each), then exit
  --fixed-dt s              fixed step in seconds (default 1/60)
  --hold <key>@<from>-<to>  hold a key during frames [from, to) (repeatable)
  --click <x>,<y>@<from>-<to> hold the left mouse button there during those frames; x and y are
                            0..1 from the top left (repeatable)
  --hash                    print framebuffer_fnv of the last frame
  --expect-hash h[,h...]    exit 4 unless the hash matches one of these ...
  --reference-image f.ppm   ... or the frame, box-downsampled to f's size, is within
  --tolerance-mean m        mean |delta| <= m (default 1.5) and at most
  --tolerance-pixels p      p (default 0.01) of pixels differ by more than 24
  --write-reference f.ppm --reference-factor k   write a downsampled reference
  --screenshot f.png|.ppm   write the last rendered frame
  --window-screenshot f.bmp write the last presented window contents (SDL renderer)
  --version
)";

struct PointerHold {
    float x{}, y{};   // fractions of the window, from its top left
    std::uint64_t from{}, to{};
};

struct KeyHold {
    std::string key;
    std::uint64_t from{};
    std::uint64_t to{};
};

struct Options {
    std::optional<std::filesystem::path> content;
    bool contentIsPak{};
    bool contentIsProject{};
    std::optional<std::string> scene;
    std::optional<std::pair<int, int>> windowSize;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> renderSize;
    std::optional<float> renderScale;
    std::uint32_t threads{0};
    CpuRenderQuality quality{CpuRenderQuality::Fast};
    bool vulkan{}, rendererGiven{};
    CausticMode caustics{CausticMode::Project};
    bool r3v{}, causticFog{}, beamEdit{}, gallery{};
    float inverseVoxelPixels{};
    std::vector<LaserEmitter> lasers;
    bool raysynapse{};
    bool cycles{};
#if defined(DVE_PLAYER_HAVE_CYCLES)
    CyclesOptions cyclesOptions;
    bool cyclesOverride{};
#endif
    bool vsync{true};
    std::filesystem::path vegetation{}, plantStore{};
    std::filesystem::path bakedShadows{}; // kept there between runs
    std::string preset{}; bool presetVoxels{};
    std::string vegetationQuality{}, vegetationView{};
    std::optional<std::pair<float, float>> sun;
    std::optional<float> season, wetness, rain;
    std::optional<bool> antiAliasing;
    std::string denoise;
    bool still{}; double at{1.7}; // the moment a still picture shows, seconds
    float shadowDistance{};
    std::filesystem::path front;
    StructuralFilm film;
    bool hasFilm{};
    SlideProjector projector;
    std::vector<Float3> slide;
    float cameraFov{}, cameraDiffusion{};
    std::array<float,3> cameraResponse{1,1,1};
    float exposure{1.0F};
    std::uint32_t shadowResolution{};
    float scatterRange{};
    bool scatterVr{};
    bool drawHidden{};
    bool noOverlap{};
    std::filesystem::path frameTimes{};
    std::filesystem::path placements{};
    std::string aoMode{"screen"};   // vulkan: screen | voxel | off
    bool particleLab{},particleOverview{},gpuMotion{},gpuGas{},simAudit{};
    dve::rtp::LabQuality labQuality{dve::rtp::LabQuality::Legacy};
    std::optional<unsigned> labSwitchFrame;
    bool explicitGas{},explicitMotion{},explicitLiquid{},explicitCaustic{},explicitMaskLights{};
    unsigned labCaustics{}, photonBounces{6};
    bool freezeGlass{},coolantCloseup{};
    float photonFog{-1}, photonIndex{-1}, photonAngle{125};
    std::string liquidMode{"off"};
    unsigned particleMask{127},particleLights{3};
    std::filesystem::path rtpPreset{};
    std::string rtpQuality{"medium"};       // low | medium | high
    std::optional<Float3> rtpPosition;      // foot of the effect, world metres
    float rtpHalfWidth{};                   // 0: the effect's own size
    bool rtpLoop{true};
    bool rtpImpacts{};
    std::string giMode{"ambient"};  // vulkan: ambient | bounce | cascades | restir
    bool rayShadows{};
    bool meshGi{};
    std::size_t gridUploadBytes{};
    bool liveGpuTimings{};
    std::uint32_t giRays{32};       // vulkan: rays per traced-GI texel
    std::optional<std::uint32_t> weather;   // WeatherSettings::sky
    std::string weatherDials;
    bool halfResolutionClouds{};
    bool reuseClouds{true};
    std::optional<float> cloudSteps;
    std::optional<std::uint32_t> pathBounces, pathSamples;
    std::optional<std::size_t> look; LookMake lookMake{};
    bool qualityGiven{};
    const RenderProfile* profile{};
    bool printRenderSettings{};
    std::string xess{"off"};
    WorldOptions world;
    std::string skyOverride;        // "" (scene), colors | physical
    std::optional<RenderEnvironment::LightKind> light;
    std::optional<RenderEnvironment::Sight> sight;
    bool sheGlossyReflections{};
    bool fullscreen{};
    bool freeCamera{};
    bool lapidary{};                         // the gem cutter's workshop, docs/LAPIDARY.md
    std::string lapidaryStone, lapidaryKeys, lapidaryLight;
    std::filesystem::path lapidaryMachines{"assets/lapidary"};
    std::optional<std::filesystem::path> lapidarySave;
    bool headless{};
    bool preserveTileContrast{};
    bool noAudio{};
    bool noScript{};
    Physics3DBackend physics{Physics3DBackend::Automatic};
    std::optional<std::uint64_t> frames;
    float fixedDt{1.0F / 60.0F};
    std::vector<KeyHold> holds;
    std::vector<PointerHold> clicks;
    bool hash{};
    std::vector<std::string> expectHashes;
    std::optional<std::filesystem::path> referenceImage;
    double toleranceMean{1.5};
    double tolerancePixels{0.01};
    std::optional<std::filesystem::path> writeReference;
    std::uint32_t referenceFactor{4};
    std::optional<std::filesystem::path> screenshot;
    std::optional<std::filesystem::path> windowScreenshot;
    std::optional<std::string> load;
    std::optional<std::filesystem::path> saveDirectory;
    std::optional<std::filesystem::path> shots, record; std::map<std::string, double> globals;
    std::vector<std::filesystem::path> scripts;
};

bool parse_size(const std::string& text, std::uint32_t& width, std::uint32_t& height) {
    const auto x = text.find('x');
    if (x == std::string::npos) return false;
    char* end = nullptr;
    const unsigned long w = std::strtoul(text.c_str(), &end, 10);
    if (end != text.c_str() + x) return false;
    const unsigned long h = std::strtoul(text.c_str() + x + 1, &end, 10);
    if (*end != '\0' || w == 0 || h == 0 || w > 8192 || h > 8192) return false;
    width = static_cast<std::uint32_t>(w);
    height = static_cast<std::uint32_t>(h);
    return true;
}

std::optional<Options> parse_arguments(int argc, char** argv, int* exitCode) {
    Options options;
    std::string renderer;
    const auto bad = [&](const std::string& message) -> std::optional<Options> {
        std::cerr << "dve_player: " << message << "\n" << kUsage;
        *exitCode = kExitUsage;
        return std::nullopt;
    };
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        const auto value = [&]() -> std::optional<std::string> {
            if (index + 1 >= argc) return std::nullopt;
            return std::string(argv[++index]);
        };
        std::optional<std::string> v;
        if (argument == "--help" || argument == "-h") {
            std::cout << kUsage;
            *exitCode = kExitOk;
            return std::nullopt;
        } else if (argument == "--version") {
            std::cout << "dve_player " << DVE_VERSION_STRING;
            if (DVE_GIT_DESCRIBE[0] != '\0') std::cout << " (" << DVE_GIT_DESCRIBE << ')';
            std::cout << '\n';
            *exitCode = kExitOk;
            return std::nullopt;
        } else if (argument == "--pak") {
            if (!(v = value())) return bad("--pak needs a file");
            options.content = *v;
            options.contentIsPak = true;
        } else if (argument == "--project") {
            if (!(v = value())) return bad("--project needs a folder");
            options.content = *v;
            options.contentIsProject = true;
        } else if (argument == "--scene") {
            if (!(v = value())) return bad("--scene needs a content path");
            options.scene = *v;
        } else if (argument == "--size") {
            std::uint32_t w{}, h{};
            if (!(v = value()) || !parse_size(*v, w, h)) return bad("--size needs WxH");
            options.windowSize = std::pair{static_cast<int>(w), static_cast<int>(h)};
        } else if (argument == "--render-size") {
            std::uint32_t w{}, h{};
            if (!(v = value()) || !parse_size(*v, w, h)) return bad("--render-size needs WxH");
            options.renderSize = std::pair{w, h};
        } else if (argument == "--render-scale") {
            if (!(v = value())) return bad("--render-scale needs a number");
            const float scale = std::strtof(v->c_str(), nullptr);
            if (!(scale > 0.05F && scale <= 2.0F)) return bad("--render-scale must be in (0.05, 2]");
            options.renderScale = scale;
        } else if (argument == "--threads") {
            if (!(v = value())) return bad("--threads needs a number");
            options.threads = static_cast<std::uint32_t>(std::strtoul(v->c_str(), nullptr, 10));
        } else if (argument == "--tile-contrast") {
            options.preserveTileContrast = true;
        } else if (argument == "--quality") {
            if (!(v = value()) || !parse_cpu_render_quality(*v, options.quality))
                return bad("--quality must be fast, balanced or reference");
            options.qualityGiven = true;
        } else if (argument == "--xess") {
            if (!(v=value()) || (*v!="off" && *v!="aa" && *v!="ultra-quality-plus" &&
                *v!="ultra-quality" && *v!="quality" && *v!="balanced" &&
                *v!="performance" && *v!="ultra-performance")) return bad("Invalid --xess mode");
            options.xess=*v;
        } else if (argument == "--render-profile") {
            if (!(v=value()) || !(options.profile=find_render_profile(*v)))
                return bad("--render-profile must be realtime, cinematic, movie or reference");
        } else if (argument == "--print-render-settings") {
            options.printRenderSettings=true;
        } else if (argument == "--renderer") {
            if (!(v = value()) || (*v != "cpu" && *v != "vulkan" && *v != "raysynapse" && *v != "cycles"))
                return bad("--renderer must be cpu, vulkan, raysynapse or cycles");
            options.rendererGiven = true;
            renderer=*v;
        } else if (argument == "--ao") {
            if (!(v = value()) || (*v != "screen" && *v != "voxel" && *v != "off"))
                return bad("--ao must be screen, voxel or off");
            options.aoMode = *v;
        } else if (argument == "--scatter-vr") {
            options.scatterVr = true;
        } else if (argument == "--scatter-range") {
            if (!(v = value())) return bad("--scatter-range needs metres");
            char* end{};
            options.scatterRange = std::strtof(v->c_str(), &end);
            if (*end || !(options.scatterRange >= 1 && options.scatterRange <= 5000))
                return bad("--scatter-range must be 1..5000");
        } else if (argument == "--draw-hidden") {
            options.drawHidden = true;
        } else if (argument == "--no-overlap") {
            options.noOverlap = true;
        } else if (argument == "--frame-times") {
            if (!(v = value())) return bad("--frame-times needs a file");
            options.frameTimes = *v;
        } else if (argument == "--placements") {
            if (!(v = value())) return bad("--placements needs a file");
            options.placements = *v;
        } else if (argument == "--gpu-timing-live") {
            options.liveGpuTimings = true;
        } else if (argument == "--grid-upload-kib") {
            if (!(v = value())) return bad("--grid-upload-kib needs a number");
            char* end = nullptr;
            const auto kib = std::strtoul(v->c_str(), &end, 10);
            if (end == v->c_str() || *end || kib > 65536UL) return bad("--grid-upload-kib must be 0..65536");
            options.gridUploadBytes = static_cast<std::size_t>(kib) * 1024U;
        } else if (argument == "--mesh-gi") {
            if (!(v = value()) || (*v != "on" && *v != "off")) return bad("--mesh-gi must be on or off");
            options.meshGi = *v == "on";
        } else if (argument == "--gi-rays") {
            if (!(v = value())) return bad("--gi-rays needs a number");
            char* end = nullptr;
            const unsigned long rays = std::strtoul(v->c_str(), &end, 10);
            if (end == v->c_str() || *end != '\0' || rays < 1UL || rays > 128UL) return bad("--gi-rays must be 1..128");
            options.giRays = static_cast<std::uint32_t>(rays);
        } else if(argument=="--particle-sim" || argument=="--gas-sim" || argument=="--liquid") {
            if(!(v=value()) || (*v!="gpu" && *v!="cpu" && !(argument=="--liquid" && *v=="off")))
                return bad("Expected cpu or gpu (or off for --liquid)");
            options.particleLab=true;
            options.explicitGas |= argument=="--gas-sim";
            options.explicitMotion |= argument=="--particle-sim";
            options.explicitLiquid |= argument=="--liquid";
            if(argument=="--liquid") options.liquidMode=*v;
            else (argument=="--particle-sim" ? options.gpuMotion : options.gpuGas)=*v=="gpu";
        } else if(argument=="--lab-quality") {
            if(!(v=value()) || (*v!="realtime" && *v!="movie")) return bad("--lab-quality expects realtime or movie");
            options.particleLab=true;
            options.labQuality=*v=="movie"?dve::rtp::LabQuality::Movie:dve::rtp::LabQuality::Realtime;
        } else if(argument=="--lab-switch-frame") {
            if(!(v=value()))return bad("--lab-switch-frame expects a frame number");
            unsigned frame{};
            const auto end=v->data()+v->size();
            const auto result=std::from_chars(v->data(),end,frame);
            if(result.ec!=std::errc{} || result.ptr!=end)return bad("Invalid lab switch frame");
            options.labSwitchFrame=frame;
        } else if(argument=="--lab-caustics") {
            if(!(v=value()) || (*v!="glass" && *v!="pool" && *v!="water" && *v!="off")) return bad("Expected glass, water, pool or off");
            options.labCaustics=*v=="glass" ? 1U : *v=="water" ? 2U : *v=="pool" ? 3U : 0U;
            options.particleLab=true;
        } else if(argument=="--coolant-closeup") {
            options.particleLab=true;
            options.coolantCloseup=true;
        } else if(argument=="--caustic-freeze") {
            options.freezeGlass=true;
        } else if(argument=="--caustic-bounces" || argument=="--caustic-ior" ||
                  argument=="--lab-fog" || argument=="--caustic-angle") {
            if(!(v=value())) return bad("Expected a numeric caustic parameter");
            char* end=nullptr;
            const float f=std::strtof(v->c_str(),&end);
            if(end==v->c_str() || *end || !std::isfinite(f)) return bad("Invalid caustic parameter");
            if(argument=="--caustic-bounces" && f>=0 && f<=12 && f==std::floor(f)) options.photonBounces=unsigned(f);
            else if(argument=="--caustic-ior" && f>=1 && f<=2.5F) options.photonIndex=f;
            else if(argument=="--lab-fog" && f>=0 && f<=1) options.photonFog=f;
            else if(argument=="--caustic-angle") options.photonAngle=std::fmod(f,360.F);
            else return bad("Caustic parameter out of range");
            options.explicitCaustic=true;
        } else if(argument=="--sim-audit") {
            options.simAudit=true;
        } else if (argument=="--particle-lab" || argument=="--particle-overview") {
            options.particleLab=true;
            if(argument=="--particle-overview") options.particleOverview=true;
        } else if (argument=="--particle-mask" || argument=="--particle-lights") {
            if(!(v=value())) return bad("Expected a particle bit mask");
            char* end=nullptr;
            const auto bits=std::strtoul(v->c_str(),&end,10);
            const bool lamps=argument=="--particle-lights";
            if(end==v->c_str() || *end || bits>(lamps?3UL:127UL)) return bad("Invalid particle bit mask");
            (lamps?options.particleLights:options.particleMask)=static_cast<unsigned>(bits);
            options.explicitMaskLights=true;
            options.particleLab=true;
        } else if (argument == "--rtp-preset") {
            if (!(v = value())) return bad("--rtp-preset needs a .rtpp path");
            options.rtpPreset = *v;
        } else if (argument == "--rtp-at") {
            Float3 p{};
            char extra{};
            if (!(v = value()) || std::sscanf(v->c_str(), "%f,%f,%f%c", &p.x, &p.y, &p.z, &extra) != 3 ||
                !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return bad("--rtp-at needs X,Y,Z");
            options.rtpPosition = p;
        } else if (argument == "--rtp-size") {
            if (!(v = value())) return bad("--rtp-size needs metres");
            char* end = nullptr;
            options.rtpHalfWidth = std::strtof(v->c_str(), &end);
            if (end == v->c_str() || *end != '\0' || !(options.rtpHalfWidth >= 0.25F && options.rtpHalfWidth <= 50.0F))
                return bad("--rtp-size must be 0.25..50");
        } else if (argument == "--rtp-quality") {
            if (!(v = value()) || (*v != "low" && *v != "medium" && *v != "high"))
                return bad("--rtp-quality must be low, medium or high");
            options.rtpQuality = *v;
        } else if (argument == "--rtp-once") {
            options.rtpLoop = false;
        } else if (argument == "--rtp-impacts") {
            options.rtpImpacts = true;
        } else if (argument == "--ibl") {
            if (!(v = value()) || (*v != "split-sum" && *v != "she"))
                return bad("--ibl must be split-sum or she");
            options.sheGlossyReflections = *v == "she";
        } else if (argument == "--look") {
            std::size_t look{};
            if (!(v = value()) || !parse_scene_look(*v, look, options.lookMake)) return bad("--look is one of " + scene_look_names() + ", with :film behind it for stills");
            options.look = look;
        } else if (argument == "--weather") {
            if (!(v = value()) || !(options.weather = find_weather_sky(*v)))
                return bad("--weather needs a preset name (see --help)");
        } else if (argument == "--weather-dials") {
            WeatherSettings tried; std::string problem;
            if (!(v = value())) return bad("--weather-dials needs a list such as cover=0.6,rain=0.3");
            if (!set_weather_dials(tried, *v, &problem)) return bad("--weather-dials: " + problem);
            options.weatherDials = *v;
        } else if (argument == "--cloud-resolution") {
            if (!(v = value()) || (*v != "full" && *v != "half"))
                return bad("--cloud-resolution must be full or half");
            options.halfResolutionClouds = *v == "half";
        } else if (argument == "--cloud-reuse") {
            if (!(v = value()) || (*v != "on" && *v != "off")) return bad("--cloud-reuse must be on or off");
            options.reuseClouds = *v == "on";
#if defined(DVE_PLAYER_HAVE_CYCLES)
        } else if (argument.starts_with("--cycles-")) {
            if (!(v=value()) || !options.cyclesOptions.set(std::string_view(argument).substr(9),*v))
                return bad("Unknown Cycles option or invalid value for "+argument);
            options.cyclesOverride=true;
#endif
        } else if (argument == "--path-bounces" || argument == "--path-samples") {
            const bool depth = argument == "--path-bounces";
            if (!(v = value()) || v->empty() || v->find_first_not_of("0123456789") != std::string::npos)
                return bad("path settings need an unsigned integer");
            const unsigned long n = std::strtoul(v->c_str(), nullptr, 10);
            if (depth && n > 8UL) return bad("--path-bounces needs 0..8");
            if (!depth && (n == 0 || n > 256UL)) return bad("--path-samples needs 1..256");
            (depth ? options.pathBounces : options.pathSamples) = static_cast<std::uint32_t>(n);
        } else if (argument == "--cloud-steps") {
            if (!(v = value())) return bad("--cloud-steps must be auto or 4..256");
            unsigned long steps = 0;
            if (*v != "auto") {
                char* end = nullptr;
                steps = std::strtoul(v->c_str(), &end, 10);
                if (*end != '\0' || steps < 4UL || steps > 256UL) return bad("--cloud-steps must be auto or 4..256");
            }
            options.cloudSteps = static_cast<float>(steps);
        } else if (argument=="--hdri") {
            if (!(v=value()) || v->empty() || v->starts_with("--")) return bad("--hdri needs a panorama path");
            options.world.file=*v;
        } else if (argument=="--hdri-strength" || argument=="--hdri-rotation") {
            if (!(v=value())) return bad(argument+" needs a number");
            float number=0;
            const char* end=v->data()+v->size();
            const auto parsed=std::from_chars(v->data(),end,number);
            if (parsed.ec!=std::errc{} || parsed.ptr!=end || !std::isfinite(number))
                return bad(argument+" needs a finite number");
            if (argument=="--hdri-strength") {
                if (number<0) return bad("--hdri-strength cannot be negative");
                options.world.strength=number;
            } else options.world.rotation=number;
        } else if (argument=="--hdri-sun") {
            if (!(v=value()) || (*v!="on" && *v!="off")) return bad("--hdri-sun expects on or off");
            options.world.sun=*v=="on";
        } else if (argument == "--sky") {
            if (!(v = value()) || (*v != "colors" && *v != "physical")) return bad("--sky must be colors or physical");
            options.skyOverride = *v;
        } else if (argument == "--ray-shadows") {
            options.rayShadows=true;
        } else if (argument == "--gi") {
            if (!(v = value()) || (*v != "off" && *v != "ambient" && *v != "bounce" && *v != "cascades" && *v != "restir"))
                return bad("--gi must be off, ambient, bounce, cascades or restir");
            options.giMode = *v;
        } else if (argument == "--free-camera") {
            options.freeCamera = true;
        } else if (argument == "--baked-shadows") {
            if (!(v = value())) return bad("--baked-shadows needs a folder");
            options.bakedShadows = *v;
        } else if (argument == "--vegetation") {
            if (!(v = value())) return bad("--vegetation needs a .veg path");
            options.vegetation = *v;
        } else if (argument == "--lapidary") { options.lapidary = true;
        } else if (argument == "--lapidary-stone") {
            if (!(v = value())) return bad("--lapidary-stone needs the name of an opal preset");
            options.lapidary = true; options.lapidaryStone = *v;
        } else if (argument == "--lapidary-keys") {
            if (!(v = value())) return bad("--lapidary-keys needs keys, as in 1,],return");
            options.lapidary = true; options.lapidaryKeys = *v;
        } else if (argument == "--lapidary-light") {
            if (!(v = value())) return bad("--lapidary-light needs one of " + LapidaryBench::lights());
            options.lapidary = true; options.lapidaryLight = *v;
        } else if (argument == "--lapidary-machines") {
            if (!(v = value())) return bad("--lapidary-machines needs a folder of .dmesh parts");
            options.lapidaryMachines = *v;
        } else if (argument == "--lapidary-save") {
            if (!(v = value())) return bad("--lapidary-save needs a file");
            options.lapidarySave = *v;
        } else if (argument == "--preset") {
            if (!(v = value())) return bad("--preset needs a name; dve_grow_plant --presets lists them");
            options.preset = *v;
        } else if (argument == "--preset-voxels") { options.presetVoxels = true;
        } else if (argument == "--plant-store") {
            if (!(v = value())) return bad("--plant-store needs a folder");
            options.plantStore = *v;
        } else if (argument == "--vegetation-quality") {
            if (!(v = value()) || (*v != "game" && *v != "film")) return bad("--vegetation-quality must be game or film");
            options.vegetationQuality = *v;
        } else if (argument == "--vegetation-view") {
            if (!(v = value())) return bad("--vegetation-view needs a name");
            options.vegetationView = *v;
        } else if (argument == "--light") {
            if (!(v = value()) || !(options.light = render::find_light_kind(*v))) return bad("--light is one of " + render::light_kind_names());
        } else if (argument == "--see") {
            if (!(v = value()) || !(options.sight = render::find_sight(*v))) return bad("--see is one of " + render::sight_names());
        } else if (argument == "--voxel-lod") {
            char extra{};
            if (!(v=value()) || std::sscanf(v->c_str(),"%f%c",&options.inverseVoxelPixels,&extra)!=1 ||
                !(options.inverseVoxelPixels>0 && options.inverseVoxelPixels<=64))
                return bad("--voxel-lod expects a cell size in pixels above 0 and at most 64");
        } else if (argument == "--prism-gallery") {
            options.gallery=true;
        } else if (argument == "--beam-edit") {
            options.beamEdit=true;
            options.r3v=true;
        } else if (argument == "--caustics") {
            if (!(v=value())) return bad("--caustics requires off, realtime, vr or quality");
            if (*v=="off") options.caustics=CausticMode::Off;
            else if (*v=="realtime") options.caustics=CausticMode::Realtime;
            else if (*v=="vr") options.caustics=CausticMode::VR;
            else if (*v=="quality") options.caustics=CausticMode::Quality;
            else return bad("--caustics requires off, realtime, vr or quality");
        } else if (argument == "--caustic-fog") {
            options.causticFog = true;
        } else if (argument == "--r3v") {
            options.r3v = true;
        } else if (argument == "--laser") {
            LaserEmitter l;
            char extra{};
            if (!(v = value()) || std::sscanf(v->c_str(), "%f,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f%c",
                &l.origin.x, &l.origin.y, &l.origin.z, &l.direction.x, &l.direction.y, &l.direction.z,
                &l.power.x, &l.power.y, &l.power.z, &l.width, &l.range, &extra) != 11 || options.lasers.size() >= 8U)
                return bad("--laser expects X,Y,Z,DX,DY,DZ,R,G,B,WIDTH,RANGE (up to eight beams)");
            options.r3v = true;
            options.lasers.push_back(l);
        } else if (argument == "--sun") {
            float azimuth{}, elevation{}; char extra{};
            if (!(v = value()) || std::sscanf(v->c_str(), "%f,%f%c", &azimuth, &elevation, &extra) != 2 || !(std::abs(azimuth) <= 360.0F) || !(std::abs(elevation) <= 90.0F))
                return bad("--sun needs AZIMUTH,ELEVATION in degrees");
            options.sun = std::pair{azimuth, elevation};
        } else if (argument == "--season" || argument == "--wetness" || argument == "--rain") {
            float amount{}; char extra{};
            if (!(v = value()) || std::sscanf(v->c_str(), "%f%c", &amount, &extra) != 1 || !(amount >= 0.0F && amount <= 1.0F)) return bad(argument + " needs a number from 0 to 1");
            (argument == "--season" ? options.season : argument == "--rain" ? options.rain : options.wetness) = amount;
        } else if (argument == "--aa") {
            if (!(v = value()) || (*v != "on" && *v != "off")) return bad("--aa must be on or off");
            options.antiAliasing = *v == "on";
        } else if (argument == "--denoise") {
            if (!(v = value()) || (*v != "temporal" && *v != "simple" && *v != "intel" && *v != "vulkan" && *v != "off"))
                return bad("--denoise must be simple, intel, vulkan, temporal or off");
            options.denoise = *v;
        } else if (argument == "--still") {
            options.still = true;
        } else if (argument == "--at") {
            if (!(v = value()) || !((options.at = std::strtod(v->c_str(), nullptr)) >= 0.0 && options.at <= 3600.0)) return bad("--at must be 0 to 3600 seconds");
        } else if (argument == "--projector") {
            if (!(v=value())) return bad("--projector needs a .dveproj path");
            std::ifstream file{std::filesystem::path(*v)};
            std::string tag;
            auto& p=options.projector;
            if (!(file>>tag>>p.side>>p.position.x>>p.position.y>>p.position.z
                    >>p.direction.x>>p.direction.y>>p.direction.z>>p.up.x>>p.up.y>>p.up.z
                    >>p.fovDegrees>>p.power>>p.range) || tag!="DVE_PROJECTOR_1" || p.side<2 || p.side>256)
                return bad("Invalid Forge projector header");
            options.slide.resize(p.side*p.side);
            for (auto& rgb:options.slide)
                if (!(file>>rgb.x>>rgb.y>>rgb.z)) return bad("Incomplete slide");
        } else if (argument == "--front") {
            if (!(v=value()) || v->empty()) return bad("--front needs a .dvefront path");
            options.front=*v;
        } else if (argument == "--film-lut") {
            if (!(v=value())) return bad("--film-lut needs a .dvefilm file");
            std::ifstream file(std::filesystem::path(*v),std::ios::binary);
            std::array<char,8> tag{};
            if (!file.read(tag.data(),tag.size()) || std::string_view(tag.data(),8)!="DVEFILM1")
                return bad("Invalid film header");
            for (auto& c:options.film.reflection) {
                unsigned char rgb[6];
                if (!file.read(reinterpret_cast<char*>(rgb),6)) return bad("Truncated film table");
                const auto at=[&](int i){ return (rgb[i]+256U*rgb[i+1])/65535.F; };
                c={at(0),at(2),at(4)};
            }
            if (file.peek()!=std::char_traits<char>::eof()) return bad("Oversized film table");
            options.hasFilm=true;
        } else if (argument=="--film-object" || argument=="--film-material") {
            if (!(v=value())) return bad("Missing film selector");
            std::uint64_t id{};
            const auto end=v->data()+v->size();
            const auto parsed=std::from_chars(v->data(),end,id);
            if (parsed.ec!=std::errc{} || parsed.ptr!=end) return bad("Expected unsigned film selector");
            if (argument=="--film-object") options.film.object=id;
            else if (id<=0xffffffffU) options.film.material=static_cast<std::uint32_t>(id);
            else return bad("Invalid film material slot");
        } else if (argument == "--camera-profile") {
            if (!(v = value())) return bad("--camera-profile needs a Forge .dvecam path");
            std::ifstream file{std::filesystem::path(*v)};
            std::string tag;
            auto& rgb = options.cameraResponse;
            if (!(file >> tag >> options.cameraFov >> rgb[0] >> rgb[1] >> rgb[2] >> options.cameraDiffusion) ||
                !(options.cameraDiffusion >= 0 && options.cameraDiffusion <= 1) ||
                tag != "DVE_CAMERA_1" || !(options.cameraFov >= 0.001F && options.cameraFov <= 3.1F))
                return bad("Invalid Forge camera header or vertical FOV");
            for (float gain : rgb)
                if (!(gain >= 0 && gain <= 64)) return bad("Camera gain outside [0,64]");
        } else if (argument == "--exposure") {
            if (!(v = value()) || !((options.exposure = std::strtof(v->c_str(), nullptr)) > 0.0F && options.exposure <= 64.0F)) return bad("--exposure must be above 0, at most 64");
        } else if (argument == "--shadow-distance") {
            if (!(v = value()) || !((options.shadowDistance = std::strtof(v->c_str(), nullptr)) >= 5.0F && options.shadowDistance <= 2000.0F)) return bad("--shadow-distance must be 5..2000");
        } else if (argument == "--shadow-resolution") {
            if (!(v = value()) || (options.shadowResolution = static_cast<std::uint32_t>(std::strtoul(v->c_str(), nullptr, 10))) < 256U || options.shadowResolution > 8192U) return bad("--shadow-resolution must be 256..8192");
        } else if (argument == "--no-vsync") {
            options.vsync = false;
        } else if (argument == "--fullscreen") {
            options.fullscreen = true;
        } else if (argument == "--headless") {
            options.headless = true;
        } else if (argument == "--no-audio") {
            options.noAudio = true;
        } else if (argument == "--no-script") {
            options.noScript = true;
        } else if (argument == "--physics") {
            if (!(v = value())) return bad("--physics needs auto|reference|jolt");
            if (*v == "auto") options.physics = Physics3DBackend::Automatic;
            else if (*v == "reference") options.physics = Physics3DBackend::Reference;
            else if (*v == "jolt") options.physics = Physics3DBackend::Jolt;
            else return bad("--physics needs auto|reference|jolt");
        } else if (argument == "--frames") {
            if (!(v = value())) return bad("--frames needs a count");
            const unsigned long long frames = std::strtoull(v->c_str(), nullptr, 10);
            if (frames == 0 || frames > 1000000ULL) return bad("--frames must be 1..1000000");
            options.frames = frames;
        } else if (argument == "--fixed-dt") {
            if (!(v = value())) return bad("--fixed-dt needs seconds");
            options.fixedDt = std::strtof(v->c_str(), nullptr);
            if (!(options.fixedDt > 0.0F && options.fixedDt <= 0.25F)) return bad("--fixed-dt must be in (0, 0.25]");
        } else if (argument == "--hold") {
            if (!(v = value())) return bad("--hold needs key@from-to");
            const auto at = v->rfind('@');
            const auto dash = v->find('-', at == std::string::npos ? 0 : at);
            if (at == std::string::npos || at == 0 || dash == std::string::npos) return bad("--hold needs key@from-to");
            KeyHold hold;
            hold.key = v->substr(0, at);
            hold.from = std::strtoull(v->substr(at + 1, dash - at - 1).c_str(), nullptr, 10);
            hold.to = std::strtoull(v->substr(dash + 1).c_str(), nullptr, 10);
            if (hold.to <= hold.from) return bad("--hold range must be from < to");
            options.holds.push_back(std::move(hold));
        } else if (argument == "--click") {
            if (!(v = value())) return bad("--click needs x,y@from-to");
            PointerHold hold;
            unsigned long long from = 0, to = 0;
            if (std::sscanf(v->c_str(), "%f,%f@%llu-%llu", &hold.x, &hold.y, &from, &to) != 4 || to <= from ||
                !(hold.x >= 0.0F && hold.x <= 1.0F && hold.y >= 0.0F && hold.y <= 1.0F))
                return bad("--click needs x,y@from-to with x and y from 0 to 1 and from < to");
            hold.from = from;
            hold.to = to;
            options.clicks.push_back(hold);
        } else if (argument == "--load") {
            if (!(v = value()) || v->empty()) return bad("--load needs a save slot or .dvesave file");
            options.load = *v;
        } else if (argument == "--shots") {
            if (!(v = value()) || v->empty()) return bad("--shots needs a folder");
            options.shots = *v;
        } else if (argument == "--record") {
            if (!(v = value()) || v->empty()) return bad("--record needs a video file");
            options.record = *v;
        } else if (argument == "--script") {
            if (!(v = value()) || v->empty()) return bad("--script needs a .lua file");
            options.scripts.emplace_back(*v);
        } else if (argument == "--set") {
            if (!(v = value())) return bad("--set needs name=number");
            const auto equals = v->find('='); char* end = nullptr;
            const double number = equals == std::string::npos ? 0.0 : std::strtod(v->c_str() + equals + 1U, &end);
            if (equals == std::string::npos || equals == 0U || end == v->c_str() + equals + 1U || *end != '\0' || !std::isfinite(number)) return bad("--set needs name=number");
            options.globals[v->substr(0U, equals)] = number;
        } else if (argument == "--save-dir") {
            if (!(v = value()) || v->empty()) return bad("--save-dir needs a folder");
            options.saveDirectory = *v;
        } else if (argument == "--hash") {
            options.hash = true;
        } else if (argument == "--expect-hash") {
            if (!(v = value())) return bad("--expect-hash needs hashes");
            std::stringstream list(*v);
            for (std::string item; std::getline(list, item, ',');) if (!item.empty()) options.expectHashes.push_back(item);
            options.hash = true;
        } else if (argument == "--reference-image") {
            if (!(v = value())) return bad("--reference-image needs a .ppm");
            options.referenceImage = *v;
        } else if (argument == "--tolerance-mean") {
            if (!(v = value())) return bad("--tolerance-mean needs a number");
            options.toleranceMean = std::strtod(v->c_str(), nullptr);
        } else if (argument == "--tolerance-pixels") {
            if (!(v = value())) return bad("--tolerance-pixels needs a fraction");
            options.tolerancePixels = std::strtod(v->c_str(), nullptr);
        } else if (argument == "--write-reference") {
            if (!(v = value())) return bad("--write-reference needs a .ppm");
            options.writeReference = *v;
        } else if (argument == "--reference-factor") {
            if (!(v = value())) return bad("--reference-factor needs a number");
            options.referenceFactor = static_cast<std::uint32_t>(std::strtoul(v->c_str(), nullptr, 10));
        } else if (argument == "--screenshot") {
            if (!(v = value())) return bad("--screenshot needs a file");
            options.screenshot = *v;
        } else if (argument == "--window-screenshot") {
            if (!(v = value())) return bad("--window-screenshot needs a .bmp");
            options.windowScreenshot = *v;
        } else if (!argument.empty() && argument[0] != '-' && !options.content) {
            options.content = argument;
        } else {
            return bad("unknown argument '" + argument + "'");
        }
    }
    if (renderer.empty()) renderer=options.profile ? options.profile->renderer :
                                   (options.xess!="off" ? "vulkan" : "cpu");
    if (options.xess!="off") {
        if (renderer!="vulkan") return bad("--xess requires Vulkan");
        if (options.antiAliasing==false || options.still || (!options.denoise.empty() && options.denoise!="off"))
            return bad("XeSS replaces temporal AA and denoising. Remove --aa off, --still or --denoise");
        options.antiAliasing=true;
        options.denoise="off";
    }
    options.vulkan=renderer=="vulkan";
    options.raysynapse=renderer=="raysynapse";
    options.cycles=renderer=="cycles";
#if !defined(DVE_PLAYER_HAVE_CYCLES)
    if (options.cycles) return bad("--renderer cycles needs a Windows build");
#endif
#if !defined(DVE_PLAYER_HAVE_RAYSYNAPSE)
    if (options.raysynapse) return bad("RaySynapse requires a Windows build with RAYSYNAPSE_ROOT");
#endif
#if !defined(DVE_PLAYER_HAVE_VULKAN)
    if (options.vulkan) return bad("--renderer vulkan: this build has no Vulkan backend");
#endif
    if (const auto* p=options.profile) {
        if (!options.qualityGiven) options.quality=p->quality;
        if ((options.vulkan || options.raysynapse) && !options.antiAliasing)
            options.antiAliasing=true;
        if (options.raysynapse) {
            if (options.denoise.empty()) options.denoise=p->name=="realtime" ? "off" : "temporal";
        } else if (options.cycles) {
#if defined(DVE_PLAYER_HAVE_CYCLES)
            auto& cy=options.cyclesOptions;
            if (!cy.samples && !options.pathSamples) cy.samples=p->cyclesSamples;
            if (cy.bounces<0 && !options.pathBounces) cy.bounces=p->cyclesDepth;
            if (options.denoise.empty()) options.denoise=p->denoiseCycles ? "intel" : "off";
#endif
        } else if (options.quality!=CpuRenderQuality::Fast && options.giMode!="off") {
            if (!options.pathSamples && p->pathSamples) options.pathSamples=p->pathSamples;
            if (!options.pathBounces && p->pathDepth) options.pathBounces=p->pathDepth;
        }
    }
    // Lab companion flags must not silently do nothing: caustic parameters
    // need a caustic scene, and the glass/pool scenes run no RTP simulation,
    // so sim/mask/lights/preset/audit flags have nothing to act on there.
    if((options.freezeGlass || options.explicitCaustic) && !options.labCaustics)
        return bad("--caustic-* and --lab-fog require --lab-caustics glass, water or pool");
    if(options.freezeGlass && options.labCaustics==2)
        return bad("--caustic-freeze applies to --lab-caustics glass or pool, not water");
    if(options.simAudit && !options.particleLab)
        return bad("--sim-audit requires the particle lab");
    if(options.labCaustics==1 || options.labCaustics==3) {
        if(options.explicitGas || options.explicitMotion || options.explicitLiquid ||
           options.explicitMaskLights || options.simAudit || !options.rtpPreset.empty())
            return bad("glass/pool caustic scenes run no particle simulation; drop --particle-sim/--gas-sim/--liquid/--particle-mask/--particle-lights/--sim-audit/--rtp-preset");
        if(options.coolantCloseup)
            return bad("--coolant-closeup applies to --lab-caustics water, not glass or pool");
    }
    if(options.coolantCloseup && options.particleOverview)
        return bad("--coolant-closeup and --particle-overview conflict");
    if(options.labSwitchFrame && (options.labQuality==dve::rtp::LabQuality::Legacy ||
        !options.frames || *options.labSwitchFrame>=*options.frames))
        return bad("--lab-switch-frame requires --lab-quality and a frame within --frames");
    if(options.particleLab) {
#if defined(DVE_ENABLE_RTP_PLUGIN) && defined(DVE_PLAYER_HAVE_VULKAN)
        if(options.labQuality!=dve::rtp::LabQuality::Legacy && options.labCaustics!=1 && options.labCaustics!=3) {
            if(!options.explicitGas)options.gpuGas=options.rtpPreset.empty();
            if(!options.explicitMotion)options.gpuMotion=true;
            if(!options.explicitLiquid)options.liquidMode="gpu";
        }
        if((options.rendererGiven && !options.vulkan && !options.cycles) || options.raysynapse || options.content || options.gallery || !options.front.empty())
            return bad("Particle Lab uses its own Vulkan or Cycles project");
        if(options.cycles && (options.gpuGas || options.gpuMotion || options.liquidMode=="gpu" ||
           options.labCaustics || options.simAudit || options.labQuality!=dve::rtp::LabQuality::Legacy ||
           options.particleLights!=3))
            return bad("Cycles Particle Lab requires CPU simulation, default lights and no Vulkan lab quality, audit or photon modes");
#if !defined(DVE_FOUNDRY_COMPUTE)
        if(options.gpuMotion || options.gpuGas || options.liquidMode!="off")
            return bad("Foundry compute requires a build with DXC");
#endif
        options.vulkan=!options.cycles;
        if(!options.qualityGiven && !options.profile) options.quality=CpuRenderQuality::Reference;
        if(!options.rtpPosition) options.rtpPosition=Float3{-.85F,.12F,.05F};
        if(!options.rtpHalfWidth) options.rtpHalfWidth=1.65F;
#else
        return bad("Particle Lab requires Vulkan and the RTP plugin");
#endif
    }
    if (options.headless && options.windowScreenshot) return bad("--window-screenshot needs a window");
    if (options.look && options.lookMake == LookMake::Film) { // what a look itself cannot ask for, unless something else was asked for
        if (!options.qualityGiven && !options.profile) options.quality = CpuRenderQuality::Balanced;
        if (!options.antiAliasing && options.vulkan) options.antiAliasing = true;
    }
    if (options.rayShadows && !options.raysynapse && !options.vulkan && !options.cycles)
        return bad("--ray-shadows requires a GPU renderer");
    if (options.caustics!=CausticMode::Project && !options.vulkan) return bad("--caustics needs --renderer vulkan");
    if (!options.front.empty() && (options.gallery || !options.vegetation.empty())) return bad("Choose only one preview scene");
    if (options.hasFilm && !options.vulkan) return bad("--film-lut needs --renderer vulkan");
    if (!options.hasFilm && (options.film.material || options.film.object)) return bad("Film selectors need --film-lut");
    if (!options.slide.empty() && !options.vulkan) return bad("--projector needs --renderer vulkan");
    if (options.world.specified() && !options.skyOverride.empty())
        return bad("Choose --sky or HDR environment options");
    if (options.cameraFov && !options.vulkan && !options.cycles)
        return bad("--camera-profile needs Vulkan or Cycles");
#if defined(DVE_PLAYER_HAVE_CYCLES)
    if (options.cyclesOverride && !options.cycles) return bad("--cycles-* options need --renderer cycles");
    auto& cy=options.cyclesOptions;
    if (cy.shutter.rolling>0 && cy.shutter.angle==0) return bad("--cycles-rolling-shutter needs a positive --cycles-shutter");
    cy.initialPreview=options.load.has_value();
    if (cy.firstFrame>1 && (!options.headless || !options.frames || cy.firstFrame>*options.frames))
        return bad("--cycles-frame-start needs --headless and --frames at least as large as the start");
    if ((cy.outputOptions || cy.firstFrame>1 || cy.film.resume) && cy.exrPath.empty()) return bad("Cycles output options need --cycles-exr");
    if (!cy.exrPath.empty() && options.frames.value_or(1)>1 && cy.exrPath.find("{frame}")==std::string::npos)
        return bad("Use {frame} in --cycles-exr for multi-frame output");
    const int sampleCap=cy.samples ? cy.samples : static_cast<int>(options.pathSamples.value_or(0));
    if (sampleCap && cy.transport.minSamples>sampleCap)
        return bad("--cycles-min-samples exceeds the sample limit");
#endif
    if (options.inverseVoxelPixels>0 && !options.vulkan) return bad("--voxel-lod needs --renderer vulkan");
    if ((options.r3v || options.causticFog || options.gallery) && !options.vulkan) return bad("--r3v needs --renderer vulkan");
    if (options.halfResolutionClouds && !options.vulkan) return bad("--cloud-resolution half needs --renderer vulkan");
    if (options.pathBounces.value_or(0U) && !options.cycles && options.quality == CpuRenderQuality::Fast)
        return bad("--path-bounces needs --quality balanced or reference");
    if (options.cloudSteps && !options.vulkan && !options.cycles) return bad("--cloud-steps needs Vulkan or Cycles");
    if ((options.weather.value_or(0U) != 0U || !options.weatherDials.empty()) && !options.vulkan && !options.cycles) return bad("--weather needs Vulkan or Cycles");
    if (options.cycles) {
        if (!options.denoise.empty() && options.denoise!="off" && options.denoise!="intel")
            return bad("Cycles supports --denoise intel or off");
        if (options.giMode!="ambient" && options.giMode!="off")
            return bad("Cycles uses path tracing. Choose --gi ambient or off");
    } else if (options.denoise=="temporal") {
        if (!options.raysynapse) return bad("--denoise temporal needs --renderer raysynapse");
    } else if (!options.denoise.empty() && !options.vulkan && !(options.raysynapse && options.denoise=="off"))
        return bad("This denoiser needs --renderer vulkan");
    return options;
}

std::filesystem::path executable_directory(bool useSdl) {
#if defined(_WIN32)
    // No /proc on Windows; SDL_GetBasePath (GetModuleFileNameW) works without SDL_Init, so
    // headless runs also find the content next to the .exe.
    useSdl = true;
#endif
    if (useSdl) {
        if (const char* base = SDL_GetBasePath()) return std::filesystem::path(base);
    }
    std::error_code error;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) return self.parent_path();
    return std::filesystem::current_path(error);
}

std::filesystem::path executable_stem(const char* argv0) {
    std::error_code error;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) return self.stem();
    return std::filesystem::path(argv0 != nullptr ? argv0 : "dve_player").stem();
}

// Streams CPU frames into the window: one streaming RGBA texture, nearest-neighbour scaled
// to the largest aspect-preserving rectangle (letterboxed).
class SdlTextureBlitter final : public IFrameBlitter {
public:
    explicit SdlTextureBlitter(SDL_Window* window) : window_(window) {
        renderer_ = SDL_CreateRenderer(window, nullptr);
        if (renderer_ != nullptr) (void)SDL_SetRenderVSync(renderer_, 0);
    }
    ~SdlTextureBlitter() override {
        if (texture_ != nullptr) SDL_DestroyTexture(texture_);
        if (renderer_ != nullptr) SDL_DestroyRenderer(renderer_);
    }
    SdlTextureBlitter(const SdlTextureBlitter&) = delete;
    SdlTextureBlitter& operator=(const SdlTextureBlitter&) = delete;

    [[nodiscard]] bool valid() const noexcept { return renderer_ != nullptr; }
    [[nodiscard]] std::string renderer_name() const {
        const char* name = renderer_ != nullptr ? SDL_GetRendererName(renderer_) : nullptr;
        return name != nullptr ? name : "none";
    }

    bool blit(const Rgba8Image& frame, std::string* error) override {
        if (!frame.valid()) {
            if (error) *error = "invalid frame";
            return false;
        }
        if (texture_ == nullptr || textureWidth_ != frame.width || textureHeight_ != frame.height) {
            if (texture_ != nullptr) SDL_DestroyTexture(texture_);
            texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                         static_cast<int>(frame.width), static_cast<int>(frame.height));
            if (texture_ == nullptr) return sdl_error(error);
            (void)SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
            textureWidth_ = frame.width;
            textureHeight_ = frame.height;
        }
        if (!SDL_UpdateTexture(texture_, nullptr, frame.pixels.data(), static_cast<int>(frame.width * 4U)))
            return sdl_error(error);
        int outputWidth = 0;
        int outputHeight = 0;
        if (!SDL_GetCurrentRenderOutputSize(renderer_, &outputWidth, &outputHeight)) return sdl_error(error);
        const float scale = std::min(static_cast<float>(outputWidth) / static_cast<float>(frame.width),
                                     static_cast<float>(outputHeight) / static_cast<float>(frame.height));
        SDL_FRect destination;
        destination.w = static_cast<float>(frame.width) * scale;
        destination.h = static_cast<float>(frame.height) * scale;
        destination.x = (static_cast<float>(outputWidth) - destination.w) * 0.5F;
        destination.y = (static_cast<float>(outputHeight) - destination.h) * 0.5F;
        (void)SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        (void)SDL_RenderClear(renderer_);
        if (!SDL_RenderTexture(renderer_, texture_, nullptr, &destination)) return sdl_error(error);
        if (!pendingScreenshot_.empty()) {
            SDL_Surface* surface = SDL_RenderReadPixels(renderer_, nullptr);
            screenshotSaved_ = surface != nullptr && SDL_SaveBMP(surface, pendingScreenshot_.string().c_str());
            if (surface != nullptr) SDL_DestroySurface(surface);
            if (!screenshotSaved_) screenshotError_ = SDL_GetError();
            pendingScreenshot_.clear();
        }
        if (!SDL_RenderPresent(renderer_)) return sdl_error(error);
        return true;
    }

    void request_screenshot(std::filesystem::path path) { pendingScreenshot_ = std::move(path); }
    [[nodiscard]] bool screenshot_saved() const noexcept { return screenshotSaved_; }
    [[nodiscard]] const std::string& screenshot_error() const noexcept { return screenshotError_; }

private:
    static bool sdl_error(std::string* error) {
        if (error) *error = SDL_GetError();
        return false;
    }

    SDL_Window* window_{};
    SDL_Renderer* renderer_{};
    SDL_Texture* texture_{};
    std::uint32_t textureWidth_{};
    std::uint32_t textureHeight_{};
    std::filesystem::path pendingScreenshot_;
    bool screenshotSaved_{};
    std::string screenshotError_;
};

struct FrameTimes {
    double total{};
    double minimum{1.0e30};
    double maximum{};
    std::uint64_t count{};
    void add(double value) {
        total += value;
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
        ++count;
    }
    [[nodiscard]] double average() const { return count > 0 ? total / static_cast<double>(count) : 0.0; }
};

std::string format_ms(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    return out.str();
}

std::pair<std::uint32_t, std::uint32_t> internal_size(const Options& options, const ui::GameSettings& settings,
                                                      int windowWidth, int windowHeight) {
    if (options.renderSize) return *options.renderSize;
    if (options.renderScale || settings.scaleToWindow) {
        const float factor=options.renderScale.value_or(settings.renderScale);
        return {std::max(1U, static_cast<std::uint32_t>(static_cast<float>(windowWidth) * factor)),
                std::max(1U, static_cast<std::uint32_t>(static_cast<float>(windowHeight) * factor))};
    }
    if (options.lapidary) return {static_cast<std::uint32_t>(std::max(16, windowWidth)), static_cast<std::uint32_t>(std::max(9, windowHeight))}; // jewels need every pixel
    // Decision D5: 480x270 internal (scaled by the game's renderScale), upscaled to the window.
    const float scale = std::clamp(settings.renderScale, 0.25F, 2.0F);
    return {std::max(16U, static_cast<std::uint32_t>(480.0F * scale)),
            std::max(9U, static_cast<std::uint32_t>(270.0F * scale))};
}

int run(int argc, char** argv, rainbow::Trial* trial = nullptr) {
    int exitCode = kExitOk;
    const std::optional<Options> parsed = parse_arguments(argc, argv, &exitCode);
    if (!parsed) return exitCode;
    const Options& options = *parsed;
    if (options.printRenderSettings) {
        const auto renderer=options.cycles ? "cycles" : options.vulkan ? "vulkan" :
                            options.raysynapse ? "raysynapse" : "cpu";
        auto samples=options.pathSamples, depth=options.pathBounces;
#if defined(DVE_PLAYER_HAVE_CYCLES)
        if (options.cycles) {
            const auto& cy=options.cyclesOptions;
            if (cy.samples) samples=static_cast<unsigned>(cy.samples);
            if (cy.bounces>=0) depth=static_cast<unsigned>(cy.bounces);
            if (!depth) depth=4;
            if (options.giMode=="off") depth=0;
        }
#endif
        std::cout<<"profile="<<(options.profile ? options.profile->name : "none")
                 <<" renderer="<<renderer<<" quality="<<cpu_render_quality_name(options.quality)
                 <<" samples="<<(samples ? std::to_string(*samples) : "scene")
                 <<" bounces="<<(depth ? std::to_string(*depth) : "scene")
                 <<" denoise="<<(options.denoise.empty() ? "default" : options.denoise)
                 <<" xess="<<options.xess<<" aa="<<(options.antiAliasing ? (*options.antiAliasing ? "on" : "off") : "default")<<'\n';
        return kExitOk;
    }
    const bool deterministic = options.frames.has_value();
    const auto log = [](std::string_view line) { std::cerr << "dve_player: " << line << '\n'; };

    // --- Content ---------------------------------------------------------------------------
    std::filesystem::path location;
    if(options.particleLab) {
        location=executable_directory(!options.headless)/"particle_lab";
    } else if (options.content) {
        location = *options.content;
    } else {
        const std::filesystem::path directory = executable_directory(!options.headless);
        const std::vector<std::filesystem::path> candidates{
            directory / (executable_stem(argc > 0 ? argv[0] : nullptr).string() + ".dvepak"),
            directory / "game.dvepak", directory / "content" / "game.dvepak"};
        for (const auto& candidate : candidates) {
            std::error_code error;
            if (std::filesystem::is_regular_file(candidate, error)) {
                location = candidate;
                break;
            }
        }
        if (location.empty()) {
            std::string message = "no game found. Pass a .dvepak or project folder, or place one at:";
            for (const auto& candidate : candidates) message += "\n  " + candidate.string();
            std::cerr << "dve_player: " << message << '\n';
            if (!options.headless && !deterministic)
                (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "dve_player", message.c_str(), nullptr);
            return kExitUsage;
        }
    }
    std::error_code statError;
    if (options.contentIsPak && std::filesystem::is_directory(location, statError)) {
        std::cerr << "dve_player: --pak expects a file, got a folder: " << location.string() << '\n';
        return kExitContentError;
    }
    if (options.contentIsProject && !std::filesystem::is_directory(location, statError)) {
        std::cerr << "dve_player: --project expects a folder: " << location.string() << '\n';
        return kExitContentError;
    }
    std::string error;
    std::unique_ptr<ContentSource> content = open_content_source(location, &error);
    if (!content) {
        std::cerr << "dve_player: cannot open game content '" << location.string() << "': " << error << '\n';
        return kExitContentError;
    }

    const PlayerWorld world=options.skyOverride.empty() ? PlayerWorld::load(*content,options.world) : PlayerWorld{};
    if (world.map)
        std::cerr<<"HDR world "<<world.map->image().width<<'x'<<world.map->image().height
                 <<" sun="<<(world.sun ? "on" : "off")<<'\n';
    PlayerBootOptions bootOptions;
    bootOptions.sceneOverride = options.scene;
    bootOptions.enableScripts = !options.noScript;
    bootOptions.physicsBackend = options.physics;
    bootOptions.log = log;
    bootOptions.saveDirectory = options.saveDirectory;
    bootOptions.loadSave = options.load;
    bootOptions.globals = options.globals;
    bootOptions.extraScripts = options.scripts;
    std::unique_ptr<PlayerApp> app = PlayerApp::boot(std::move(content), bootOptions, &error);
    if (!app) {
        std::cerr << "dve_player: failed to start game: " << error << '\n';
        return kExitContentError;
    }
    const ui::GameSettings& settings = app->settings();

    // --- Window, presenter, audio -----------------------------------------------------------
    platform::SdlApplicationHost host;
    std::unique_ptr<SdlTextureBlitter> blitter;
    int windowWidth = options.windowSize ? options.windowSize->first : static_cast<int>(settings.width);
    int windowHeight = options.windowSize ? options.windowSize->second : static_cast<int>(settings.height);
    std::string videoDriver = "none";
    std::string presenter = "none";
#if defined(DVE_ENABLE_RTP_PLUGIN)
#if defined(DVE_FOUNDRY_COMPUTE)
    std::unique_ptr<FoundryCompute> compute; // outlives the asynchronous RTP worker
#endif
    std::unique_ptr<dve::rtp::RtpPlugin> rtpPlugin;
    render::SceneVoxelGrid rtpSceneGrid;
    std::vector<render::SceneGridObject> rtpSceneObjects;
    std::vector<dve::rtp::RtpCollider> rtpImpacts;
    bool rtpPlaced = false;
    Float3 rtpCenter{};
    std::unique_ptr<ParticleLab> particleLab;
    if(options.particleLab) particleLab=std::make_unique<ParticleLab>();
    if(particleLab) particleLab->closeup=options.coolantCloseup;
    if(options.labCaustics) {
        const bool glass=options.labCaustics==1;
        auto& scene=particleLab->optics;
        scene.mode=options.labCaustics;
        scene.bounces=options.photonBounces;
        scene.fog=options.photonFog<0 ? (glass?.42F:.12F) : options.photonFog;
        scene.index=options.photonIndex<0 ? (glass?1.252F:1.333F) : options.photonIndex;
        scene.angle=options.photonAngle*.01745329252F;
        particleLab->freezeGlass=options.freezeGlass;
        if(glass && !particleLab->tree.glass(location/"suzanne.bin",scene)) {
            std::fprintf(stderr,"Missing or invalid particle_lab/suzanne.bin\n");
            return 1;
        }
    }
    if (options.labCaustics!=1 && options.labCaustics!=3 && (particleLab || !options.rtpPreset.empty())) {
        dve::rtp::RtpPluginConfig config;
        config.quality = options.rtpQuality == "low" ? dve::rtp::RtpVolumeQuality::Low
                       : options.rtpQuality == "high" ? dve::rtp::RtpVolumeQuality::High : dve::rtp::RtpVolumeQuality::Medium;
        config.loop = options.rtpLoop;
#if defined(DVE_FOUNDRY_COMPUTE)
        if(particleLab && (options.gpuMotion || options.gpuGas || options.liquidMode!="off")) {
            auto& gpu=particleLab->gpu;
            gpu.shaders=location;
            if(options.gpuGas && !options.rtpPreset.empty() && !options.simAudit)
                throw std::runtime_error("custom gas presets require --gas-sim cpu or explicit --sim-audit");
            gpu.motion=options.gpuMotion && !options.simAudit;
            gpu.liquid=options.liquidMode=="gpu" && !options.simAudit;
            gpu.gas=options.gpuGas && !options.simAudit && options.rtpPreset.empty();
            if(particleLab->direct()) particleLab->setupResident();
            const bool transfer=(options.gpuMotion&&!gpu.motion)||(options.gpuGas&&!gpu.gas)||
                                (options.liquidMode=="gpu"&&!gpu.liquid);
            if(transfer || options.liquidMode=="cpu")
                compute=std::make_unique<FoundryCompute>(location,transfer,options.simAudit);
            if(options.liquidMode!="off" && !gpu.liquid) compute->setApron(particleLab->yard());
            if(options.gpuMotion && !gpu.motion) particleLab->gpuEmit=[&](float t,unsigned mask,auto& out){compute->emit(t,mask,out);};
            if(options.liquidMode!="off" && !gpu.liquid) particleLab->liquid=[&](double t,auto& out){compute->coolant(t,options.liquidMode=="gpu",out);};
            if(options.gpuGas && !gpu.gas) config.gridStep=[&](GridFluidState& s,float dt){return compute->advance(s,dt);};
        }
#endif
        if(particleLab && options.rtpPreset.empty()) config.sootOpacity=12.F;
        config.workerSlabs = options.threads;
        // A window keeps its frame rate and shows the newest finished step; headless runs wait for
        // every step so their frames stay reproducible.
        config.asynchronous = !options.headless;
        rtpPlugin = std::make_unique<dve::rtp::RtpPlugin>(config);
        const auto preset=options.rtpPreset.empty()?location/"110_Campfire.rtpp":options.rtpPreset;
        if (!rtpPlugin->loadPreset(preset)) {
            std::cerr << "dve_player: failed to load --rtp-preset: " << preset.string() << '\n';
            return kExitUsage;
        }
        if (options.rtpImpacts)
            app->world().on_damage([&rtpImpacts](const GameDamageEvent& hit) {
                if (hit.removedVoxelCount == 0U || rtpImpacts.size() >= 8U) return;
                dve::rtp::RtpCollider mark;
                mark.center = hit.worldCenter;
                mark.radius = hit.radius;
                rtpImpacts.push_back(mark);
            });
    }
#endif
    if (!options.headless) {
        platform::WindowDesc window;
        window.title = trial ? trial->title : app->manifest().name;
        window.width = windowWidth;
        window.height = windowHeight;
        window.resizable = trial == nullptr;
        window.highDpi = settings.highDpi;
        window.fullscreen = options.fullscreen || settings.displayMode != "windowed";
        window.initializeAudio = !options.noAudio;
        window.vulkan = options.vulkan;
        if (!host.create_window(window, &error)) {
            std::cerr << "dve_player: cannot create window: " << error << '\n';
            return kExitRuntimeError;
        }
        const char* driver = SDL_GetCurrentVideoDriver();
        videoDriver = driver != nullptr ? driver : "unknown";
        if (options.raysynapse) {
            presenter = "raysynapse-d3d12";
        } else if (options.vulkan) {
            // The Vulkan renderer owns the window's swapchain; an SDL renderer on the same window
            // would fight it for the surface.
            presenter = "vulkan-swapchain(" + std::string(platform::native_surface_kind_name(
                host.native_surface_handle().kind)) + ")";
        } else {
            blitter = std::make_unique<SdlTextureBlitter>(static_cast<SDL_Window*>(host.native_window_handle().window));
            if (!blitter->valid()) {
                std::cerr << "dve_player: cannot create SDL renderer: " << SDL_GetError() << '\n';
                return kExitRuntimeError;
            }
            presenter = "sdl-texture(" + blitter->renderer_name() + ")";
        }
        const platform::WindowMetrics metrics = host.window_metrics();
        if (metrics.logicalWidth > 0) {
            windowWidth = metrics.logicalWidth;
            windowHeight = metrics.logicalHeight;
        }
    }

    // Audio is initialised separately from video and is optional: no driver or no device means
    // the game runs silently (one log line), never a failure.
    std::string audioStatus = "none (disabled)";
#if defined(DVE_PLAYER_HAVE_AUDIO)
    std::unique_ptr<audio::AudioMixer> mixer;
    std::unique_ptr<audio::VehicleAudio> racingAudio;
    auto racingAudioTime = Clock::now();
    std::unique_ptr<MechaAudioDriver> mechaAudio;
    std::unique_ptr<ScriptAudioDriver> scriptAudio;
    std::unique_ptr<audio::SdlSynthAudioDevice> audioDevice;
    if (!options.headless && !options.noAudio) {
        mixer = std::make_unique<audio::AudioMixer>();
        scriptAudio = std::make_unique<ScriptAudioDriver>(*mixer, app->content());
        if(const auto* hud=app->prototype_hud();hud&&hud->racing)
            racingAudio=std::make_unique<audio::VehicleAudio>(*mixer);
        if(const auto* hud=app->prototype_hud();hud&&hud->mecha)
            mechaAudio=std::make_unique<MechaAudioDriver>(*mixer);
        std::string audioError;
        audioDevice = std::make_unique<audio::SdlSynthAudioDevice>(*mixer, &audioError);
        if (audioDevice->valid()) {
            const char* driver = SDL_GetCurrentAudioDriver();
            audioStatus = driver != nullptr ? driver : "sdl";
        } else {
            if (audioError.empty()) audioError = host.audio_init_error();
            if (audioError.empty()) audioError = "no audio device";
            log("audio unavailable, continuing without sound: " + audioError);
            audioDevice.reset();
            audioStatus = "none (" + audioError + ")";
        }
    }
#else
    if (!options.headless && !options.noAudio) {
        log("audio unavailable, continuing without sound: built without the audio synth");
        audioStatus = "none (not built)";
    }
#endif

    // --- Plants -----------------------------------------------------------------------------
    std::unique_ptr<vegetation::VegetationField> grownPlants;
    std::unique_ptr<LapidaryBench> bench; // holds its own field
    if (!options.plantStore.empty() || (options.vegetation.empty() && options.preset.empty() && !options.lapidary)) {
        // Plants that came grown with the game, then those of an earlier run
        vegetation::PlantStore grown; grown.folder = !options.plantStore.empty() ? options.plantStore : app->save_directory().empty() ? std::filesystem::path{} : app->save_directory() / "plants";
        grown.read = [&app](const std::string& name) -> std::optional<std::vector<std::byte>> { return app->content().read("plants/grown/" + name); };
        vegetation::set_plant_store(std::move(grown));
    }
    vegetation::VegetationField* plants = nullptr;
    vegetation::VegetationViewpoint benchView; std::uint64_t benchRevision{};
    const vegetation::VegetationViewpoint* plantView = nullptr;
    if (!options.vegetation.empty() || !options.preset.empty()) {
        const auto start = Clock::now();
        std::string text;
        if (!options.preset.empty()) {
            const auto preset = vegetation::plant_preset(options.preset, &error);
            if (!preset) { std::cerr << "dve_player: " << error << '\n'; return kExitContentError; }
            text = vegetation::preset_scene(*preset, options.presetVoxels ? (preset->voxelMeters > 0.0F ? preset->voxelMeters : 0.01F) : 0.0F, options.vegetationQuality == "film");
        } else {
        std::ifstream file(options.vegetation, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(file), {});
        if (!file) { std::cerr << "dve_player: cannot read " << options.vegetation.string() << '\n'; return kExitContentError; }
        vegetation::add_picture_folder(std::filesystem::absolute(options.vegetation).parent_path());
        }
        std::optional<vegetation::PlantQuality> quality;
        if (!options.vegetationQuality.empty()) quality = options.vegetationQuality == "film" ? vegetation::PlantQuality::Film : vegetation::PlantQuality::Game;
        plants = (grownPlants = vegetation::load_vegetation(text, quality, &error)).get();
        if (plants == nullptr) { std::cerr << "dve_player: " << (options.preset.empty() ? options.vegetation.string() : "preset " + options.preset) << ": " << error << '\n'; return kExitContentError; }
        if (options.season) plants->season = *options.season;
        if (options.wetness) plants->wetness = *options.wetness;
        if (options.rain) plants->rain = *options.rain;
        for (const auto& v : plants->viewpoints) if (v.name == options.vegetationView) plantView = &v;
        if (plantView == nullptr && options.vegetationView.empty() && !options.preset.empty() && !plants->viewpoints.empty()) plantView = &plants->viewpoints.front();
        if (plantView == nullptr && !options.vegetationView.empty()) { std::cerr << "dve_player: the .veg file has no view '" << options.vegetationView << "'\n"; return kExitUsage; }
        log("grew " + std::to_string(plants->groups.size()) + " plants, placed " + std::to_string(plants->instance_count()) + " copies in " +
            format_ms(std::chrono::duration<double, std::milli>(Clock::now() - start).count()) + " ms");
        for (const auto& group : plants->groups) if (group.crystalVoxels && group.mineralVoxel > 0.0F && group.crystalVoxels->voxelSizeMeters > 1.001F * group.mineralVoxel)
            log("gem_voxels: " + group.plant->species + " has cubes of " + std::to_string(1000.0F * group.crystalVoxels->voxelSizeMeters) + " mm, the smallest that fit; asked for " + std::to_string(1000.0F * group.mineralVoxel) + " mm");
        if (!options.vulkan) log("plants are drawn with --renderer vulkan only; this renderer shows their ground");
    }
    // Landscapes that scripts ask for (world.set_land). Each grows once; going back to a level shows it at once
    std::map<std::string, std::unique_ptr<vegetation::VegetationField>> lands; std::string landShown;
    const bool ownPlants = plants != nullptr || options.lapidary;
    const auto show_land = [&] {
        if (ownPlants) return;
        const std::string wanted = app->land(); if (wanted == landShown) return; landShown = wanted;
        if (wanted.empty()) { plants = nullptr; return; }
        auto known = lands.find(wanted);
        if (known == lands.end()) {
            const auto start = Clock::now(); std::string problem; std::unique_ptr<vegetation::VegetationField> grown;
            ContentError unread;
            if (const auto text = app->content().read_text(wanted, &unread, 16ULL * 1024ULL * 1024ULL))
                grown = vegetation::load_vegetation(*text, options.vegetationQuality.empty() ? std::nullopt : std::optional(options.vegetationQuality == "film" ? vegetation::PlantQuality::Film : vegetation::PlantQuality::Game), &problem);
            else problem = "cannot be read: " + unread.message;
            if (!grown) std::cerr << "dve_player: " << wanted << ": " << problem << '\n';
            else log("grew " + wanted + ": " + std::to_string(grown->instance_count()) + " copies in " + format_ms(std::chrono::duration<double, std::milli>(Clock::now() - start).count()) + " ms");
            known = lands.emplace(wanted, std::move(grown)).first;
        }
        plants = known->second.get();
    };
    show_land();

    if (options.lapidary) {
        if (!options.vulkan || plants != nullptr) { std::cerr << "dve_player: --lapidary needs --renderer vulkan and goes without --vegetation and --preset\n"; return kExitUsage; }
        LapidaryBenchOptions bo; bo.machines = options.lapidaryMachines; bo.stone = options.lapidaryStone; bo.light = options.lapidaryLight; bo.glass = options.quality != CpuRenderQuality::Fast;
        if (options.lapidarySave) bo.save = *options.lapidarySave; else if (!options.headless && !app->save_directory().empty()) bo.save = app->save_directory() / "lapidary.txt";
        if (bo.save.empty() || !std::filesystem::exists(bo.save)) bo.seed = options.headless ? 1U : static_cast<std::uint32_t>(std::chrono::system_clock::now().time_since_epoch().count() >> 8U);
        if (!(bench = LapidaryBench::open(bo, &error)) || (!options.lapidaryKeys.empty() && !bench->play(options.lapidaryKeys, &error))) { std::cerr << "dve_player: " << error << '\n'; return kExitContentError; }
        plants = &bench->field(); benchView = bench->view(); plantView = &benchView; benchRevision = plants->revision;
        std::cout << "lapidary: " << bench->title() << std::endl;
    }

    // --- Renderer ---------------------------------------------------------------------------
    // Optional editor settings for the denoiser (CLI flags win). The editor
    // writes DVE_SETTINGS format: a header, a count, then quoted
    // "id" type value lines (see EditorSettingsRegistry::serialize_scope);
    // the player cannot link the editor registry, so parse that format here.
    bool denoiserFastMode = false;
    bool denoiserFloat16 = false;
    std::string settingsDenoiser;
    if (std::filesystem::is_directory(location, statError)) {
        for (const auto& rel : {std::filesystem::path(".dve/project/editor_settings.txt"), std::filesystem::path("editor_settings.txt")}) {
            std::ifstream sf(location / rel);
            if (!sf) continue;
            std::string magic, scopeName, key;
            int version = 0;
            std::size_t count = 0;
            if ((sf >> magic >> version >> scopeName) && magic == "DVE_SETTINGS" && version == 1 &&
                (sf >> key >> count) && key == "count" && count <= 100000U) {
                for (std::size_t i = 0; i < count; ++i) {
                    std::string id, type;
                    if (!(sf >> std::quoted(id) >> type)) break;
                    if (type == "enum" || type == "string") {
                        std::string value;
                        if (!(sf >> std::quoted(value))) break;
                        if (id == "render.denoiser") settingsDenoiser = value;
                    } else if (type == "bool" || type == "int") {
                        long long value = 0;
                        if (!(sf >> value)) break;
                        if (id == "render.denoiser.vulkan_fast_mode") denoiserFastMode = value != 0;
                        else if (id == "render.denoiser.vulkan_float16") denoiserFloat16 = value != 0;
                    } else if (type == "float") {
                        double value = 0.0;
                        if (!(sf >> value)) break;
                    } else break;
                }
            }
            break;
        }
    }
    if (!settingsDenoiser.empty() && settingsDenoiser != "off" && settingsDenoiser != "simple" &&
        settingsDenoiser != "intel" && settingsDenoiser != "vulkan") {
        std::cerr << "dve_player: ignoring unknown render.denoiser setting '" << settingsDenoiser << "'\n";
        settingsDenoiser.clear();
    }
    const std::string activeDenoise = options.denoise.empty() ? settingsDenoiser : options.denoise;
    std::unique_ptr<render::ImageDenoiser> denoiser;
    StreamPlacements placements;
    if (!options.placements.empty()) {
        if ((!options.vulkan && !options.raysynapse) || !load_stream_placements(options.placements, placements, &error)) {
            std::cerr << "dve_player: " << (options.vulkan || options.raysynapse ? error : "--placements requires a GPU renderer") << '\n';
            return kExitUsage;
        }
        log("Stream placements=" + std::to_string(placements.instances.size()) +
            " prototypes=" + std::to_string(placements.prototypes.size()));
    }
    std::unique_ptr<IPlayerRenderer> renderer;
#if defined(DVE_PLAYER_HAVE_VULKAN)
    if (options.vulkan) {
        VulkanPlayerRendererOptions vulkanOptions;
        vulkanOptions.inverseVoxelPixels = options.inverseVoxelPixels;
        vulkanOptions.halfResolutionClouds = options.halfResolutionClouds && !options.still;
        vulkanOptions.reuseClouds = options.reuseClouds;
        vulkanOptions.quality = options.quality;
        vulkanOptions.foundryPalette = options.particleLab; // palette shader only while Realtime; renderer swaps on F6
        vulkanOptions.globalIlluminationRays = options.giRays;
        vulkanOptions.meshGi = options.meshGi;
        vulkanOptions.gridUploadBytes = options.gridUploadBytes;
        vulkanOptions.liveGpuTimings = options.liveGpuTimings;
        vulkanOptions.placements = placements.instances;
        vulkanOptions.sheGlossyReflections = options.sheGlossyReflections;
        vulkanOptions.globalIllumination = options.giMode == "bounce"   ? PlayerGlobalIlluminationMode::VoxelOneBounce
                                         : options.giMode == "cascades" ? PlayerGlobalIlluminationMode::RadianceCascades
                                         : options.giMode == "restir"   ? PlayerGlobalIlluminationMode::ReSTIRPathTrace
                                                                        : PlayerGlobalIlluminationMode::Ambient;
        vulkanOptions.scatterVr = options.scatterVr;
        vulkanOptions.scatterRange = options.scatterVr && !options.scatterRange ? 60.F : options.scatterRange;
        vulkanOptions.skipHidden = !options.drawHidden;
        vulkanOptions.overlapFrames = !options.noOverlap;
        vulkanOptions.ambientOcclusion = options.aoMode != "off";
        vulkanOptions.ambientOcclusionMode = options.aoMode == "voxel" ? PlayerAmbientOcclusionMode::VoxelTraced
                                                                          : PlayerAmbientOcclusionMode::ScreenSpace;
        if (!options.headless) {
            vulkanOptions.surface = host.native_surface_handle();
            const platform::WindowMetrics metrics = host.window_metrics();
            vulkanOptions.drawableWidth = static_cast<std::uint32_t>(std::max(1, metrics.drawableWidth));
            vulkanOptions.drawableHeight = static_cast<std::uint32_t>(std::max(1, metrics.drawableHeight));
            if (vulkanOptions.surface.kind == platform::NativeSurfaceKind::Unavailable) {
                std::cerr << "dve_player: --renderer vulkan: the window has no Vulkan-capable surface ("
                          << videoDriver << " video driver)\n";
                return kExitRuntimeError;
            }
        }
        vulkanOptions.xess=options.xess;
        vulkanOptions.temporalAntiAliasing = options.antiAliasing.value_or(plants != nullptr);
        // An explicit --aa wins over the denoise choice; otherwise the
        // denoise choice implies frame mixing on (or off).
        if (!options.antiAliasing.has_value()) {
            if (activeDenoise == "off") vulkanOptions.temporalAntiAliasing = false;
            else if (!activeDenoise.empty()) vulkanOptions.temporalAntiAliasing = true;
        }
        if (activeDenoise == "intel" || activeDenoise == "vulkan") {
#if defined(_WIN32)
            if (activeDenoise == "vulkan") {
                char* cur = nullptr; std::size_t len = 0;
                if (_dupenv_s(&cur, &len, "DVE_OIDN_DEVICE") != 0 || cur == nullptr || cur[0] == '\0')
                    (void)_putenv_s("DVE_OIDN_DEVICE", "vulkan");
                std::free(cur);
            }
            if (activeDenoise == "vulkan" && denoiserFastMode) (void)_putenv_s("DVE_OIDN_FAST_MODE", "1");
            if (activeDenoise == "vulkan" && denoiserFloat16) (void)_putenv_s("DVE_OIDN_FLOAT16", "1");
#else
            if (activeDenoise == "vulkan" && (std::getenv("DVE_OIDN_DEVICE") == nullptr || std::getenv("DVE_OIDN_DEVICE")[0] == '\0'))
                (void)setenv("DVE_OIDN_DEVICE", "vulkan", 0);
            if (activeDenoise == "vulkan" && denoiserFastMode) (void)setenv("DVE_OIDN_FAST_MODE", "1", 1);
            if (activeDenoise == "vulkan" && denoiserFloat16) (void)setenv("DVE_OIDN_FLOAT16", "1", 1);
#endif
            denoiser = render::ImageDenoiser::create({}, &error);
            if (!denoiser) { std::cerr << "dve_player: --denoise " << activeDenoise << ": " << error << '\n'; return kExitRuntimeError; }
            vulkanOptions.denoiser = denoiser.get();
        }
        if (plants) {
            const bool film = plants->quality == vegetation::PlantQuality::Film;
            vulkanOptions.shadowCascades = 4U; vulkanOptions.shadowCascadeResolution = film ? 4096U : 1536U; vulkanOptions.shadowDistanceMeters = film ? 160.0F : 120.0F;
            // Small fields are looked at closely: no texels for what is not there
            const float side = plants->gridSpacing * static_cast<float>(plants->gridSize);
            if (plants->ground) vulkanOptions.shadowDistanceMeters = std::min(vulkanOptions.shadowDistanceMeters, side * 0.75F + (plantView != nullptr ? std::hypot(plantView->position.x, plantView->position.z) : side));
        }
        if (bench) { vulkanOptions.shadowDistanceMeters = 1.2F; vulkanOptions.shadowCascades = 2U; vulkanOptions.shadowCascadeResolution = 2048U; }
        if (plants && plants->light.shadowMeters > 0.0F) vulkanOptions.shadowDistanceMeters = plants->light.shadowMeters;
        if (options.shadowDistance > 0.0F) vulkanOptions.shadowDistanceMeters = options.shadowDistance;
        if (options.shadowResolution > 0U) vulkanOptions.shadowCascadeResolution = options.shadowResolution;
        // Windowed play keeps the compiled shaders in the save folder; runs without a window write nothing extra.
        if (const char* chosen = std::getenv("DVE_PSO_CACHE_FILE"); !options.headless && (chosen == nullptr || *chosen == '\0') && !app->save_directory().empty()) {
            std::error_code ignored;
            std::filesystem::create_directories(app->save_directory(), ignored);
            if (!ignored) vulkanOptions.pipelineCacheFile = app->save_directory() / "vulkan-shaders.bin";
        }
        vulkanOptions.presentMode = options.vsync ? rhi::PresentMode::Fifo : rhi::PresentMode::Mailbox;
        // Frame hashes, reference images and screenshots read the rendered frame back.
        vulkanOptions.captureFrames = options.hash || !options.expectHashes.empty() || options.referenceImage ||
                                      options.writeReference || options.screenshot || options.shots || options.record;
        const auto* skipReadback = std::getenv("DVE_HEADLESS_NO_READBACK");
        vulkanOptions.skipHeadlessReadback = options.headless && !options.load &&
            skipReadback && std::strcmp(skipReadback, "1") == 0;
        renderer = make_vulkan_player_renderer(vulkanOptions, &error);
        if (!renderer) {
            std::cerr << "dve_player: --renderer vulkan unavailable: " << error
                      << " (run with --renderer cpu)\n";
            return kExitRuntimeError;
        }
    }
#endif
#if defined(DVE_PLAYER_HAVE_RAYSYNAPSE)
    if (options.raysynapse) {
        const auto native = host.native_surface_handle();
        if (!options.headless && native.kind != platform::NativeSurfaceKind::Win32) {
            std::cerr << "dve_player: RaySynapse requires a Windows window\n";
            return kExitRuntimeError;
        }
        const auto shaders = std::filesystem::absolute(argv[0]).parent_path() / "shaders";
        const bool capture = options.hash || !options.expectHashes.empty() || options.referenceImage ||
                             options.writeReference || options.screenshot;
        renderer = make_raysynapse_renderer(options.headless ? nullptr : native.window, shaders,
                                            options.vsync, options.antiAliasing.value_or(false), options.denoise=="temporal", capture, placements.instances);
    }
#endif
#if defined(DVE_PLAYER_HAVE_CYCLES)
    if (options.cycles) {
        const auto& cy=options.cyclesOptions;
        const auto depth=cy.bounces>=0 ? static_cast<unsigned>(cy.bounces) : options.pathBounces.value_or(4U);
        renderer = make_cycles_renderer(blitter.get(),options.giMode=="off" ? 0U : depth,
                                        options.denoise=="intel",cy);
    }
#endif
    if (!renderer) {
        CpuPlayerRendererOptions rendererOptions;
        rendererOptions.threadCount = options.threads;
        rendererOptions.quality = options.quality;
        renderer = make_cpu_player_renderer(blitter.get(), rendererOptions);
    }
    auto [renderWidth, renderHeight] = internal_size(options, settings, windowWidth, windowHeight);
    if (!renderer->resize(renderWidth, renderHeight, &error)) {
        std::cerr << "dve_player: " << error << '\n';
        return kExitRuntimeError;
    }
    log("renderer: " + std::string(renderer->name()) + " " + std::to_string(renderWidth) + "x" +
        std::to_string(renderHeight) + " -> " + presenter);

    float interpolationAlpha = 1.0F;
    std::vector<GameRenderObject> objects;
    // Clear crystals of scaled rock copies, one scaled asset per (group, scale); kept across frames
    // so the renderers' caches see the same asset each frame.
    std::map<std::pair<const CookedPolygonAsset*, float>, std::shared_ptr<const CookedPolygonAsset>> scaledCrystals;
    FrameTimes renderTimes;
    FrameTimes frameTimes;
    FrameTimes tickTimes;
    std::vector<GpuPassTimings> gpuFrames;
    std::uint64_t framesRendered = 0, preparedFrames = 0;
    VideoWriter video;
    bool recordFrames = true; // off for the --load frame shown before the first step: each recorded frame is one fixed step
    bool recordFailed = false;
    const auto videoRate = static_cast<unsigned>(std::max(1.0F, std::round(1.0F / options.fixedDt)));
    const auto* traceFlag = std::getenv("DVE_FRAME_TRACE");
    const bool traceFrames = options.liveGpuTimings || (traceFlag && *traceFlag && std::strcmp(traceFlag, "0") != 0);
    if (traceFrames)
        std::cout << "frame_trace,frame,frame_ms,view_ms,render_ms,resolve_ms,present_ms,gpu_valid,gpu_ms,"
                     "polygon_uploads,polygon_bytes,polygon_ms,invalidations,native_submits,fence_wait_ms,"
                     "idle_wait_ms,uploaded_bytes,readback_bytes,indexed_draws,triangles\n";
    std::ofstream frameTimesFile;
    if (!options.frameTimes.empty()) {
        frameTimesFile.open(options.frameTimes);
        if (!frameTimesFile) { std::cerr << "dve_player: cannot write " << options.frameTimes.string() << '\n'; return 1; }
        renderer->set_trace(true);
        // step_ms is the game tick(s) before this frame and is not part of frame_ms. gpu_* need DVE_GPU_TIMESTAMPS=1.
        frameTimesFile << "number,frame_ms,render_ms,gpu_ms,object_draws,shadow_draws,hidden_surfaces,uploaded_bytes,submissions,level,"
                          "step_ms,script_ms,physics_ms,animation_ms,view_ms,resolve_ms,present_ms,picture_ms,gpu_wait_ms,idle_wait_ms,mesh_ms,meshes,invalidations,"
                          "gpu_scene_ms,gpu_cloud_ms,gpu_tonemap_ms,thread_mcycles,gpu_effects_ms\n";
    }
    // Opt-in fly camera, independent of gameplay and the saved scene camera.
    auto emitters=options.lasers;
    bool sunSheets=options.causticFog;
    std::uint64_t beamRebuilds{}, beamReuses{};
    const bool causticKeys=options.caustics!=CausticMode::Project;
    bool causticsOn=options.caustics!=CausticMode::Off;
    const bool vrPreset=options.caustics==CausticMode::VR;
    bool detailed=options.caustics==CausticMode::Quality;
    const auto causticTitle=[&] {
        const std::string mode=causticsOn ? (detailed?"Quality":vrPreset?"VR":"Real time") : "Off";
        return "DVE  |  Caustics "+mode+"  |  F8 on/off   F7 "+(vrPreset?"VR/quality":"real time/quality");
    };
    if (causticKeys && host.has_window()) host.set_window_title(causticTitle());
    using LabQuality=dve::rtp::LabQuality;
    auto labQuality=options.labQuality;
    const auto showLabQuality=[&] {
        const char* name=labQuality==LabQuality::Movie?"Movie":"Realtime";
        if(host.has_window())host.set_window_title(std::string("DVE  |  Particle Lab  |  ")+name+"  |  F6  Realtime / Movie");
        std::fprintf(stderr,"lab_quality=%s frame=%llu\n",name,static_cast<unsigned long long>(framesRendered));
    };
    const auto switchLabQuality=[&] {
        labQuality=labQuality==LabQuality::Movie?LabQuality::Realtime:LabQuality::Movie;
        showLabQuality();
    };
    if(labQuality!=LabQuality::Legacy)showLabQuality();
    const auto causticShortcut=[&](const platform::PlatformEvent& event) {
        if(options.particleLab && !options.cycles && event.key=="f6" &&
           (event.type==platform::EventType::KeyDown || event.type==platform::EventType::KeyUp)) {
            if(event.type==platform::EventType::KeyDown && !event.repeat)switchLabQuality();
            return true;
        }
        if (!causticKeys || (event.key!="f8" && event.key!="f7") ||
            (event.type!=platform::EventType::KeyDown && event.type!=platform::EventType::KeyUp)) return false;
        if (event.type==platform::EventType::KeyDown && !event.repeat) {
            if (event.key=="f8") causticsOn=!causticsOn;
            else { detailed=!detailed; causticsOn=true; }
            if (host.has_window()) host.set_window_title(causticTitle());
            std::cout<<causticTitle()<<'\n';
        }
        return true;
    };
    BeamLighting rig;
    const bool savedLighting=options.vulkan && (!options.r3v || options.beamEdit) && options.lasers.empty() && !options.causticFog &&
        std::filesystem::is_directory(location,statError) && rig.load(location);
    if (savedLighting) {
        sunSheets=rig.sun;
        for (const auto& slot:rig.slots) if (slot) emitters.push_back(*slot);
        std::cout<<"Project lighting: "<<emitters.size()<<" lasers, sun "<<sunSheets<<'\n';
    }
    std::unique_ptr<FrontPreview> front;
    if (!options.front.empty()) front=std::make_unique<FrontPreview>(options.front);
    std::unique_ptr<PrismGallery> gallery;
    if (options.gallery) {
        gallery=std::make_unique<PrismGallery>();
        if (!savedLighting) {
            sunSheets=true;
            if (emitters.empty()) emitters.push_back({{-6.4F,0,-3.23F},{1,0,.25F},{54,54,54},.017F,14});
        }
    }
    bool placed=savedLighting || !emitters.empty();
    std::size_t beamIndex=0;
    float beamStep=1;
    auto chosenLight = options.light; auto chosenSight = options.sight; // by option, then by key
    float autoWeatherShown = -1.0F;
    RenderEnvironment::LightKind shownLight{}; RenderEnvironment::Sight shownSight{};
    bool cameraReady = false, forwardKey = false, backKey = false, leftKey = false, rightKey = false;
    bool upKey = false, downKey = false;
    float cameraYaw = 0.0F, cameraPitch = 0.0F, cameraDt = 0.0F;
    Float3 cameraPosition{}, cameraPivot{};
    float cameraDistance = 1.0F;
    bool leftMouse = false, middleMouse = false, rightMouse = false;
    const auto cameraForward = [&]() -> Float3 {
        const float cp = std::cos(cameraPitch);
        return {std::sin(cameraYaw) * cp, std::sin(cameraPitch), -std::cos(cameraYaw) * cp};
    };
    const auto effectsStart = Clock::now();
    PlayerRenderStats lastStats;
    double stillMoment = -1.0; std::vector<std::uint64_t> flashesShown;
#if defined(DVE_PLAYER_HAVE_AUDIO)
    audio::Thunder thunder;
#endif
    std::uint64_t cycles = 0U; // the main thread's, to tell a frame that computed from one that waited or was set aside
    double stepMs = 0.0, scriptMs = 0.0, physicsMs = 0.0, animationMs = 0.0; // of the ticks since the last frame
    const auto step_game = [&](float dt) {
        const auto began = Clock::now();
        app->tick(dt);
        stepMs += std::chrono::duration<double, std::milli>(Clock::now() - began).count();
        const auto& phase = app->world().tick_phase_ms(); // clock, timers, destruction, physics, animation, ..., listeners
        scriptMs += phase[1] + phase[8]; physicsMs += phase[3]; animationMs += phase[4];
    };
    const auto render_frame = [&](bool captureWindow) -> bool {
        if(options.labSwitchFrame && framesRendered==*options.labSwitchFrame)switchLabQuality();
        const auto frameStart = Clock::now();
        const float aspect = static_cast<float>(renderWidth) / static_cast<float>(renderHeight);
        #if defined(DVE_PLAYER_HAVE_AUDIO)
        if (racingAudio) {
            const auto now = Clock::now();
            const float elapsed = std::chrono::duration<float>(now - racingAudioTime).count();
            racingAudioTime = now;
            audio::VehicleAudioState state;
            if (const auto* hud = app->prototype_hud(); hud && hud->racing) {
                const RacingAudioState& car = hud->vehicleAudio;
                state = {car.active, car.speedFraction, car.throttle, car.skid, car.impactSpeed, car.impactCount};
            }
            racingAudio->update(state, elapsed);
        }
        if(mechaAudio)mechaAudio->update(app->prototype_hud());
        if (mixer) for (const auto& sound : app->world().ground_sounds()) play_ground_step(*mixer, sound);
#endif
        app->world().clear_ground_sounds();
        const bool timing = traceFrames || frameTimesFile.is_open();
        const auto viewStart = timing ? Clock::now() : Clock::time_point{};
        PlayerRenderView view = app->render_view(objects, aspect, interpolationAlpha);
        view.preserveTileContrast = options.preserveTileContrast;
        const double viewMs = timing ? std::chrono::duration<double, std::milli>(Clock::now()-viewStart).count() : 0;
        if (!options.bakedShadows.empty()) view.bakedShadowFolder = &options.bakedShadows;
        const double effectsSeconds = options.still ? options.at : deterministic ? static_cast<double>(framesRendered + preparedFrames) * options.fixedDt
                                                                         : std::chrono::duration<double>(frameStart - effectsStart).count();
#if defined(DVE_ENABLE_RTP_PLUGIN)
        if(particleLab) particleLab->setView(view,effectsSeconds,options.particleMask,options.particleLights,options.particleOverview);
#endif
        if (front) front->apply(view,effectsSeconds);
        if (options.freeCamera && !options.headless) {
            if (!cameraReady) {
                cameraPosition = view.camera.position;
                const Float3 direction{view.camera.target.x - cameraPosition.x,
                    view.camera.target.y - cameraPosition.y, view.camera.target.z - cameraPosition.z};
                cameraPivot = view.camera.target;
                cameraDistance = std::max(0.1F, std::sqrt(direction.x*direction.x + direction.y*direction.y + direction.z*direction.z));
                cameraYaw = std::atan2(direction.x, -direction.z);
                cameraPitch = std::atan2(direction.y, std::sqrt(direction.x * direction.x + direction.z * direction.z));
                cameraReady = true;
            }
            const float sine = std::sin(cameraYaw), cosine = std::cos(cameraYaw);
            const float move = 2.5F * std::clamp(cameraDt, 0.0F, 0.05F);
            const float along = float(forwardKey) - float(backKey), side = float(rightKey) - float(leftKey);
            cameraPosition.x += move * (along * sine + side * cosine);
            cameraPosition.z += move * (-along * cosine + side * sine);
            cameraPosition.y += move * (float(upKey) - float(downKey));
            const Float3 facing = cameraForward();
            cameraPivot = {cameraPosition.x + facing.x * cameraDistance,
                           cameraPosition.y + facing.y * cameraDistance,
                           cameraPosition.z + facing.z * cameraDistance};
            const float cp = std::cos(cameraPitch);
            view.camera.position = cameraPosition;
            view.camera.target = {cameraPosition.x + sine * cp, cameraPosition.y + std::sin(cameraPitch),
                                  cameraPosition.z - cosine * cp};
        }
        if (options.sun) {
            const float azimuth = options.sun->first * 0.017453293F, elevation = options.sun->second * 0.017453293F;
            view.environment.sunDirection = {std::sin(azimuth) * std::cos(elevation), std::sin(elevation), -std::cos(azimuth) * std::cos(elevation)};
        }
        show_land();
        if (bench) {
            if (benchRevision != plants->revision) { benchRevision = plants->revision; scaledCrystals.clear(); } // another stone may lie at the same address
            benchView = bench->view(); bench->add_objects(objects); view.objects = objects;
            view.camera.position = benchView.position; view.camera.target = benchView.target; view.camera.verticalFieldOfViewRadians = benchView.verticalFieldOfViewRadians; view.camera.nearPlane = 0.01F; view.camera.farPlane = 50.0F;
        }
        if (plants) {
            const vegetation::VegetationLight& light = plantView != nullptr ? plantView->light : plants->light;
            if (light.azimuthDegrees && !options.sun) {
                const float azimuth = *light.azimuthDegrees * 0.017453293F, elevation = light.heightDegrees * 0.017453293F;
                view.environment.sunDirection = {std::sin(azimuth) * std::cos(elevation), std::sin(elevation), -std::cos(azimuth) * std::cos(elevation)};
            }
            view.environment.sunIntensity *= light.sun;
            view.environment.exposure *= light.exposure;
            if (light.physicalSky) view.environment.skyMode = SkyMode::Physical;
            if (light.cave) { view.environment.skyMode = SkyMode::Colors; view.environment.skyColor = {0.060F, 0.054F, 0.048F}; view.environment.groundColor = {0.120F, 0.098F, 0.074F}; view.environment.sunColor = {1.0F, 0.90F, 0.76F}; }
            if (light.haze > 0.0F) { const Float3 c = light.hazeColor; const float most = std::max({c.x, c.y, c.z, 0.001F}); const auto lost = [&](float v) { return light.haze * (1.6F - 1.2F * v / most); }; view.environment.waterExtinction = {lost(c.x), lost(c.y), lost(c.z)}; view.environment.waterGlow = c; }
            if (light.fog > 0.0F) { view.environment.volumetricFogDensityPerMeter = light.fog; view.environment.volumetricFogHeightFalloffPerMeter = light.fogFalloff; view.environment.volumetricFogBaseHeightMeters = light.fogBase; view.environment.volumetricFogAnisotropy = light.fogForward; }
            if (light.mist > 0.0F) { view.environment.fogDensityPerMeter = light.mist; view.environment.fogStartMeters = 0.0F; view.environment.fogColor = light.mistColor; }
            if (light.studio) { view.environment.skyMode = SkyMode::Colors; view.environment.studioLamps = true; view.environment.skyColor = {0.30F, 0.31F, 0.33F}; view.environment.groundColor = {0.15F, 0.148F, 0.145F}; view.environment.sunColor = {1.0F, 0.97F, 0.93F}; }
            view.environment.studioLevel = light.roomLamps;
            if (light.weather != WeatherSettings{}) view.environment.weather = light.weather;
            if (light.cloudSteps > 0.0F) view.environment.cloudSteps = light.cloudSteps;
            if (light.lightBox) { view.environment.lightBox = true; view.environment.sunIntensity *= 0.25F; view.environment.skyColor = {0.16F, 0.16F, 0.16F}; view.environment.groundColor = {0.12F, 0.12F, 0.12F}; if (!light.azimuthDegrees) view.environment.sunDirection = {0.05F, 0.30F, -0.95F}; }
            if (light.jewel) { view.environment.jewelLamps = true; view.environment.skyColor = {0.17F, 0.175F, 0.185F}; view.environment.groundColor = {0.20F, 0.20F, 0.205F}; if (!light.azimuthDegrees) view.environment.sunDirection = {0.26F, 0.88F, 0.40F}; }
            view.environment.blackLight = light.uv; if (!light.uv.atEye) view.environment.blackLight.place = {light.uv.place.x, plants->height_at(light.uv.place.x, light.uv.place.z) + light.uv.place.y, light.uv.place.z};
            view.environment.vision = light.vision;
            { auto& e = view.environment; e.lamp = light.lamp; if (!light.lamp.atEye) e.lamp.place.y += plants->height_at(light.lamp.place.x, light.lamp.place.z); e.lightKind = light.kind; e.lightLevel = light.level; e.lightWhiteKelvin = light.whiteKelvin; e.lightFill = light.fill; e.nightBlue = light.nightBlue; e.starLight = light.stars; }
            view.environment.moreLamps = light.moreLamps; for (auto& m : view.environment.moreLamps) m.lamp.place.y += plants->height_at(m.lamp.place.x, m.lamp.place.z);
            if (bench) { auto& e = view.environment; e.ambientOcclusionMaxDistanceMeters = 0.06F; e.ambientOcclusionSamples = 5U; e.shadowBiasMeters = 0.001F; } // a bench, not a landscape
            { auto& e = view.environment; e.shadowFilter = light.shadowFilter; e.shadowTaps = light.shadowTaps > 0U ? light.shadowTaps : plants->quality == vegetation::PlantQuality::Film ? 32U : 16U; e.screenShadowMeters = light.contactMeters; e.shadowMaps = light.shadowMaps; e.virtualShadows = light.virtualShadows; e.virtualShadowDetail = light.virtualDetail; e.fieldShadowMeters = light.fieldMeters; e.fieldCellMeters = light.fieldCell; e.blobShadows = light.blobs; e.bakedShadowMeters = light.bakedCell; e.bakedCorners = light.bakedCorners; e.stencilShadows = light.stencilShadows; e.rayTracedShadows = light.rayShadows; e.shadowRays = static_cast<std::uint32_t>(light.shadowRays); e.gemLight = light.gemLight; e.gemLightTexels = light.gemTexels > 0.0F ? static_cast<std::uint32_t>(light.gemTexels) : plants->quality == vegetation::PlantQuality::Film ? 768U : 512U; e.planarShadows = light.planar; e.planarShadowHeight = light.planarHeight; e.lightProbeMeters = light.probeMeters; e.lightProbeBounces = static_cast<std::uint32_t>(light.probeBounces); e.shadowSoftnessRadians = light.sunSize * 0.017453293F; }
            if (light.dark > 0.0F) { const float left = 1.0F - light.dark; auto& e = view.environment; e.sunIntensity *= left; e.skyColor = {e.skyColor.x * left, e.skyColor.y * left, e.skyColor.z * left}; e.groundColor = {e.groundColor.x * left, e.groundColor.y * left, e.groundColor.z * left}; }
            view.vegetation = plants;
            view.vegetationSeconds = effectsSeconds;
            view.averageFrames = options.still;
            if (plants->ground) {
                GameRenderObject ground;
                ground.id = 0x7FFFFFF1U; ground.kind = GameGeometryKind::Polygon; ground.polygon = plants->ground.get();
                ground.transform.position = plants->origin;
                objects.push_back(ground); view.objects = objects;
            }
            if (plants->water) {
                GameRenderObject water;
                water.id = 0x7FFFFFF2U; water.kind = GameGeometryKind::Polygon; water.polygon = plants->water.get(); water.castsShadow = false;
                objects.push_back(water); view.objects = objects;
            }
            // Clear crystals of rock faces, one object for every copy
            GameObjectId crystalId = 0x7FF00000U;
            for (const vegetation::PlantGroup& group : plants->groups) {
                if (!group.crystalPolygons && !group.crystalVoxels) continue;
                for (const vegetation::PlantInstance& at : group.instances) {
                    GameRenderObject crystal;
                    crystal.id = crystalId++;
                    crystal.transform.position = {at.x, at.y, at.z};
                    crystal.transform.rotation = {at.qx, at.qy, at.qz, at.qw};
                    crystal.collision = false; crystal.heatCelsius = group.heatCelsius;
                    { const auto& g = group.glow; const float k = g.strength; crystal.crystalGlow = {g.crystal.x * k, g.crystal.y * k, g.crystal.z * k, g.crystalAfter, g.crystalShort.x * k, g.crystalShort.y * k, g.crystalShort.z * k, 0.0F}; }
                    if (group.crystalVoxels) {
                        crystal.kind = GameGeometryKind::Voxel; crystal.voxels = &group.crystalVoxels->object;
                        crystal.materials = group.crystalVoxels->materials; crystal.crystals = group.crystalVoxels->crystals.get();
                        crystal.voxelSizeMeters = group.crystalVoxels->voxelSizeMeters; crystal.voxelScale = {at.scale, at.scale, at.scale};
                    } else {
                        // Polygon objects carry no scale, so a scaled copy gets scaled crystals
                        // (geometry and optical placement together), as the voxel branch does above.
                        auto& scaled = scaledCrystals[{group.crystalPolygons.get(), at.scale}];
                        if (!scaled) scaled = vegetation::scaled_crystal_polygons(group.crystalPolygons, at.scale);
                        crystal.kind = GameGeometryKind::Polygon; crystal.polygon = scaled.get();
                        crystal.crystals = scaled->crystals.get();
                    }
                    objects.push_back(crystal);
                }
                view.objects = objects;
            }
            if (plantView != nullptr && !options.freeCamera) {
                view.camera.position = plantView->position; view.camera.target = plantView->target;
                view.camera.verticalFieldOfViewRadians = plantView->verticalFieldOfViewRadians;
                view.camera.nearPlane = 0.02F; view.camera.farPlane = 1500.0F;
            }
        }
        if (options.look) {
            const Float3 chosen = view.environment.sunDirection;
            apply_scene_look(*options.look, options.lookMake, view.environment);
            if (options.sun) view.environment.sunDirection = chosen;
        }
        if (options.weather) view.environment.weather.sky = *options.weather;
        if (!options.weatherDials.empty()) (void)set_weather_dials(view.environment.weather, options.weatherDials);
        if (view.environment.weather.sky == kWeatherAuto) { // one that suits the place
            const AutoWeather chosen = auto_weather(view.environment.weather, effectsSeconds, view.environment.sunDirection.y);
            if (chosen.settings.seed != autoWeatherShown) {
                autoWeatherShown = chosen.settings.seed;
                const std::string clouds = chosen.kind == CloudKind::Clear ? "clear" : std::string(kCloudKindNames[static_cast<std::size_t>(chosen.kind)]) + " at " + std::to_string(std::lround(chosen.baseMeters)) + " m";
                std::printf("dve_player: weather: %s, %.0f C, humidity %.0f %%, rain %.2f, sky %s\n", clouds.c_str(), static_cast<double>(chosen.air.celsius), 100.0 * static_cast<double>(chosen.air.humidity), static_cast<double>(chosen.settings.rain), weather_sky_name(chosen.settings.sky));
            }
            view.environment.weather = chosen.settings;
        }
        view.weather = weather_preset(view.environment.weather);
        // Stills of the two skies that are about lightning wait for the next bolt in the picture.
        const bool bolt = view.weather == ::rtp::atmo::WeatherPreset::Anvil || view.weather == ::rtp::atmo::WeatherPreset::Lightning;
        if (options.still && bolt && stillMoment < 0.0) stillMoment = renderer->lightning_moment(view, effectsSeconds);
        view.weatherSeconds = options.still && bolt ? stillMoment : effectsSeconds;
        if (view.weather == ::rtp::atmo::WeatherPreset::Dusk && !options.sun)
            view.environment.sunDirection = {0.12F, 0.015F, -0.993F};
        if (gallery) gallery->apply(view,effectsSeconds,options.exposure);
        else if (options.exposure != 1.0F) view.environment.exposure = (view.environment.exposure > 0.0F ? view.environment.exposure : 1.0F) * options.exposure;
        LaserEmitter preview;
        view.causticFog=sunSheets;
        if (causticKeys)
            view.caustics=!causticsOn ? CausticMode::Off : detailed ? CausticMode::Quality : vrPreset ? CausticMode::VR : CausticMode::Realtime;
        if (gallery || options.r3v || options.causticFog || view.sun_caustics() || (savedLighting && (sunSheets || !emitters.empty()))) {
            if (savedLighting) {
                view.environment.volumetricFogDensityPerMeter=rig.density;
                view.environment.volumetricFogMaxDistanceMeters=24;
            }
            if (!(view.environment.volumetricFogDensityPerMeter > 0)) {
                view.environment.volumetricFogDensityPerMeter = 0.045F;
                view.environment.volumetricFogMaxDistanceMeters = 24.0F;
                view.environment.volumetricFogHeightFalloffPerMeter = 0;
            }
            view.lasers = emitters;
            if (options.r3v && view.lasers.empty() && !placed) {
                const auto a = view.camera.position, b = view.camera.target;
                const float x = b.x-a.x, y = b.y-a.y, z = b.z-a.z;
                const float scale = 2.0F / std::max(std::hypot(x,y,z), 1.e-5F);
                const float h = std::hypot(x,z);
                const Float3 right = h > 1.e-5F ? Float3{-z/h, 0, x/h} : Float3{1,0,0};
                preview = {{a.x+x*scale-right.x, a.y+y*scale-0.3F, a.z+z*scale-right.z},
                           {right.x, 0.3F, right.z}, {0.1F, 3.0F, 8.0F}, 0.009F, 2.09F};
                if (options.beamEdit) {
                    emitters.push_back(preview);
                    view.lasers=emitters;
                    placed=true;
                } else view.lasers = std::span(&preview, 1);
            }
        }
        if (options.pathSamples) view.environment.pathTraceSamples = *options.pathSamples;
        if (options.pathBounces) {
            view.environment.pathTraceBounces = *options.pathBounces;
            if (*options.pathBounces > 0U) {
                if (view.environment.globalIlluminationMode == GlobalIlluminationMode::Off)
                    view.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
                if (view.environment.globalIlluminationIntensity <= 0.0F) view.environment.globalIlluminationIntensity = 1.0F;
            }
        }
        if (options.giMode=="off") {
            view.environment.globalIlluminationMode=GlobalIlluminationMode::Off;
            view.environment.globalIlluminationIntensity=0;
        }
        if (options.rayShadows) {
            auto& e=view.environment;
            e.shadowMode=ShadowMode::Hard;
            e.shadowStrength=1;
            e.shadowRays=1;
            // The full path integrator already casts a visibility ray from
            // each lit hit. Avoid an additional raster shadow pass there.
            e.rayTracedShadows=options.raysynapse || !(e.pathTraceBounces && options.giMode=="off");
            e.shadowMaps=options.raysynapse;
        }
        if (options.cloudSteps) view.environment.cloudSteps = *options.cloudSteps;
        if (chosenLight) view.environment.lightKind = *chosenLight;
        if (chosenSight) view.environment.vision.sight = *chosenSight;
        shownLight = view.environment.lightKind; shownSight = view.environment.vision.sight;
        world.apply(view.environment);
        if (!options.skyOverride.empty())
            view.environment.skyMode = options.skyOverride == "physical" ? SkyMode::Physical : SkyMode::Colors;
#if defined(DVE_ENABLE_RTP_PLUGIN)
        if (rtpPlugin && rtpPlugin->hasPreset()) {
            rtpSceneObjects.clear();
            for (const GameRenderObject& object : view.objects) {
                if (!object.enabled || object.kind != GameGeometryKind::Voxel || object.voxels == nullptr) continue;
                const float voxel = object.voxelSizeMeters > 0.0F ? object.voxelSizeMeters : kDefaultMetersPerVoxel;
                rtpSceneObjects.push_back({object.id, object.voxels, object.transform,
                                           multiply(object.voxelScale, voxel), object.materials});
            }
            render::SceneVoxelGridSettings gridSettings;
            // Fine enough that no wall slips between the smoke's own cells.
            gridSettings.cellMeters = 0.5F * rtpPlugin->cellSize();
            Float3 place = options.rtpPosition.value_or(view.camera.target);
            bool sceneChanged = rtpSceneGrid.update(rtpSceneObjects, gridSettings, rtpPlaced ? rtpCenter : place);
            if (!rtpPlaced) {
                if (!options.rtpPosition) {
                    // Stand on whatever lies under the point the camera looks at.
                    const float stride = 0.5F * rtpSceneGrid.cell_meters();
                    const Float3 above = place;
                    for (float drop = 0.0F; !rtpSceneGrid.empty() && drop < 20.0F; drop += stride) {
                        const Float3 below{above.x, above.y - drop, above.z};
                        if (rtpSceneGrid.cell_at_world(below) == 0U) continue;
                        // Inside a solid: climb to its top instead.
                        place = below;
                        for (float climb = 0.0F; climb < 20.0F && rtpSceneGrid.cell_at_world(place) != 0U; climb += stride)
                            place.y += stride;
                        break;
                    }
                }
                rtpCenter = place;
                rtpPlugin->setWorldCenter(place.x, place.y, place.z, options.rtpHalfWidth);
                rtpPlaced = sceneChanged = true;
            }
            if (sceneChanged)
                rtpPlugin->setSolids([&](Float3 p) { return rtpSceneGrid.cell_at_world(p) != 0U; });
            rtpPlugin->setSunDirection(view.environment.sunDirection);
            for (const dve::rtp::RtpCollider& hit : rtpImpacts) rtpPlugin->triggerImpact(hit.center, hit.radius);
            rtpImpacts.clear();
            // Steady presets already warm up in RtpPlugin. Wait only for the
            // first published volume when launching a window.
            const auto gasStart=std::chrono::steady_clock::now();
            float simDt=deterministic ? static_cast<float>(options.fixedDt) : 1.F/60.F;
            if(particleLab) particleLab->gpu.dt=simDt;
            if(particleLab && particleLab->gpu.gas) {
                if(sceneChanged || !framesRendered) rtpPlugin->describeResident(particleLab->gpu);
            } else {
                rtpPlugin->tick(simDt);
                if(particleLab && !framesRendered) rtpPlugin->finishPendingStep();
            }
            if(particleLab) {
                const auto gasMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-gasStart).count();
                particleLab->animate(view,rtpPlugin->volumeView(),effectsSeconds,options.particleMask,options.particleLights);
                if(options.simAudit) std::fprintf(stderr,
                    "sim frame=%u motion_ms=%.6f gas_ms=%.6f water_ms=%.6f smoke=%.6f kelvin=%.4f count=%zu async=%d\n",
                    unsigned(framesRendered),particleLab->particleMs,gasMs,particleLab->liquidMs,
                    view.rtpVolume->maxSmoke,view.rtpVolume->maxTempK,view.rtpVolume->particles.size(),int(!options.headless));
                if(!framesRendered) std::fprintf(stderr,"particle-lab mask=%u lights=%u camera=%s particles=%zu smoke=%.4f temp=%.1f flameLights=%zu\n",
                    options.particleMask,options.particleLights,options.particleOverview?"overview":"ground",
                    view.rtpVolume->particles.size(),view.rtpVolume->maxSmoke,view.rtpVolume->maxTempK,view.rtpVolume->lights.size());
            } else view.rtpVolume = &rtpPlugin->volumeView();
        }
        if(particleLab) {
            particleLab->setQuality(labQuality);
            if(labQuality==LabQuality::Realtime)
                view.environment.ambientOcclusionSamples=std::min(view.environment.ambientOcclusionSamples,4u);
        }
#endif
        if (options.hasFilm) view.structuralFilm=options.film;
        if (!options.slide.empty()) {
            view.projector=options.projector;
            view.projector->linearRGB=options.slide;
        }
        if (options.cameraFov) {
            view.camera.verticalFieldOfViewRadians = options.cameraFov;
            view.cameraResponse = options.cameraResponse;
            if (options.cameraDiffusion > 0) {
                // Approximate highlight scatter with the existing scene bloom pass.
                view.environment.bloomThreshold = 0.8F;
                view.environment.bloomRadius = 4.0F + 20.0F * options.cameraDiffusion;
                view.environment.bloomIntensity = 0.6F * options.cameraDiffusion;
            }
        }
        if (!dve::player::admit_scene(view.objects,settings,error)) return false;
        if (!renderer->render(view, &error)) return false;
#if defined(DVE_PLAYER_HAVE_CYCLES)
        if (options.cycles && recordFrames && preparedFrames+1 < options.cyclesOptions.firstFrame) {
            ++preparedFrames;
            return true;
        }
#endif
        for (const LightningFlash& f : renderer->lightning()) {
            if (std::find(flashesShown.begin(), flashesShown.end(), f.id) != flashesShown.end()) continue;
            flashesShown.push_back(f.id); if (flashesShown.size() > 64U) flashesShown.erase(flashesShown.begin());
            const float away = lightning_distance(f, view.camera.position);
            if (options.headless) std::printf("dve_player: lightning: %s at %.3f s, %.0f m away, %.0f kA, %zu strokes, %zu ways%s, thunder after %.1f s\n", f.kind == LightningKind::Ground ? "ground" : f.kind == LightningKind::Air ? "air" : "cloud", f.start, static_cast<double>(away), static_cast<double>(f.kiloamperes), f.strokes.size(), f.feet.size(), f.struck ? ", struck the scene" : "", static_cast<double>(away / kSoundMetersPerSecond));
#if defined(DVE_PLAYER_HAVE_AUDIO)
            if (mixer) thunder.add(f, away);
#endif
        }
#if defined(DVE_PLAYER_HAVE_AUDIO)
        if (scriptAudio) { scriptAudio->listen(view.camera.position, view.camera.target, view.camera.up); for (const std::string& message : scriptAudio->play(app->take_sounds())) log(message); }
        if (mixer) thunder.update(*mixer, view.weatherSeconds, view.camera.position, {view.camera.target.x - view.camera.position.x, 0.0F, view.camera.target.z - view.camera.position.z}, view.environment.weather.thunder);
#endif
        if (captureWindow && blitter && options.windowScreenshot) blitter->request_screenshot(*options.windowScreenshot);
        if (!renderer->present(&error)) return false;
        const auto pictureStart = Clock::now();
        if (options.record && recordFrames) {
            const Rgba8Image* picture = renderer->readback(); std::string why = "there is no frame to record";
            if (picture == nullptr || !video.write(*options.record, videoRate, *picture, why)) { error = "--record: " + why; return false; }
        }
        for (const std::string& name : app->take_pictures()) {
            if (!options.shots) continue;
            const Rgba8Image* picture = renderer->readback(); std::string why; std::error_code ec; std::filesystem::create_directories(*options.shots, ec);
            if (!valid_save_slot_name(name)) why = "names are 1-64 of A-Z a-z 0-9 _ - .";
            else if (picture == nullptr) why = "there is none";
            else if (write_png(*options.shots / (name + ".png"), *picture, &why)) { std::cout << "picture=" << name << " frame=" << framesRendered << std::endl; continue; }
            log("picture " + name + ": " + why);
        }
        const double pictureMs = std::chrono::duration<double, std::milli>(Clock::now() - pictureStart).count();
        const PlayerRenderStats stats = renderer->last_stats();
        if (options.inverseVoxelPixels>0 && (framesRendered==0 || stats.voxelLodBricks))
            log("inverse voxel LOD instances "+std::to_string(stats.voxelLodInstances)+
                ", bricks rebuilt "+std::to_string(stats.voxelLodBricks));
        renderTimes.add(stats.renderMilliseconds);
        beamRebuilds+=stats.beams.rebuilt;
        beamReuses+=stats.beams.reused;
        lastStats = stats;
        if (stats.gpu.valid && (!stats.gpu.sampleFrame || gpuFrames.empty() ||
            stats.gpu.sampleFrame != gpuFrames.back().sampleFrame)) gpuFrames.push_back(stats.gpu);
        const double frameMs = std::chrono::duration<double, std::milli>(Clock::now() - frameStart).count();
        frameTimes.add(frameMs);
        if (frameTimesFile.is_open())
            frameTimesFile << framesRendered << ',' << frameMs << ',' << stats.renderMilliseconds << ',' << (stats.gpu.valid ? stats.gpu.totalGpuMs : 0.0) << ','
                           << stats.objectDraws << ',' << stats.shadowDraws << ',' << stats.hiddenSurfaces << ',' << stats.uploadedBytes << ',' << stats.submissions << ',' << app->level_count()
                           << ',' << stepMs << ',' << scriptMs << ',' << physicsMs << ',' << animationMs << ',' << viewMs << ',' << stats.resolveMilliseconds << ',' << stats.presentMilliseconds << ',' << pictureMs
                           << ',' << stats.trace.fenceWaitMs << ',' << stats.trace.idleWaitMs << ',' << stats.trace.polygonMs << ',' << stats.trace.polygonUploads << ',' << stats.trace.invalidations
                           << ',' << stats.gpu.mainSceneMs << ',' << stats.gpu.cloudMs << ',' << stats.gpu.tonemapMs << ',' << thread_mcycles_since(cycles) << ',' << stats.gpu.effectsMs << '\n';
        stepMs = scriptMs = physicsMs = animationMs = 0.0;
        ++framesRendered;
        if (traceFrames) {
            const auto& t = stats.trace;
            std::ostringstream line;
            line << std::fixed << std::setprecision(4) << "frame_trace," << framesRendered
                 << ',' << frameMs << ',' << viewMs << ',' << stats.renderMilliseconds
                 << ',' << stats.resolveMilliseconds << ',' << stats.presentMilliseconds
                 << ',' << stats.gpu.valid << ',' << stats.gpu.totalGpuMs
                 << ',' << t.polygonUploads << ',' << t.polygonBytes << ',' << t.polygonMs
                 << ',' << t.invalidations << ',' << t.nativeSubmissions << ',' << t.fenceWaitMs
                 << ',' << t.idleWaitMs << ',' << t.uploadedBytes << ',' << t.readbackBytes
                 << ',' << t.indexedDraws << ',' << t.triangles << '\n';
            std::cout << line.str();
            if (options.liveGpuTimings)
                std::cout << "gpu_sample," << framesRendered << ',' << stats.gpu.sampleFrame << ','
                          << stats.gpu.ageFrames << ',' << stats.gpu.skippedQueries << ','
                          << stats.gpu.totalGpuMs << '\n';
        }
        return true;
    };
    std::vector<platform::PlatformEvent> pendingHostEvents;
    const auto poll = [&]() {
        if(host.has_window()&&!options.headless){const auto* hud=app->prototype_hud();bool wanted=((options.freeCamera && (leftMouse || middleMouse || rightMouse)) || (!options.freeCamera && hud && hud->phase==PrototypePhase::Playing))&&host.window_metrics().focused;if(host.relative_mouse_mode()!=wanted)(void)host.set_relative_mouse_mode(wanted);}
        platform::PlatformEvent event;
        if (host.has_window()) {
            const platform::WindowMetrics metrics = host.window_metrics();
            app->set_pointer_area(metrics.logicalWidth, metrics.logicalHeight);
        }
        while (host.has_window() && host.poll_event(event)) {
            // Only the recorded actions should steer a benchmark flight.
            if (trial) {
                if (event.type == platform::EventType::QuitRequested ||
                    (event.type == platform::EventType::KeyDown && event.key == "escape")) {
                    trial->cancelled = true;
                    app->request_quit();
                }
                // WindowResized is swallowed too: the window is fixed at
                // the selected size, and forwarding the drawable size
                // would let display scaling change the internal
                // resolution away from the size the report claims.
                continue;
            }
            if (options.freeCamera) {
                if (event.type == platform::EventType::WindowFocusLost) {
                    forwardKey = backKey = leftKey = rightKey = upKey = downKey = false;
                    leftMouse = middleMouse = rightMouse = false;
                } else if (event.type == platform::EventType::PointerButtonDown || event.type == platform::EventType::PointerButtonUp) {
                    const bool held = event.type == platform::EventType::PointerButtonDown;
                    if (event.button == platform::PointerButton::Primary) leftMouse = held;
                    else if (event.button == platform::PointerButton::Auxiliary) middleMouse = held;
                    else if (event.button == platform::PointerButton::Secondary) rightMouse = held;
                } else if (event.type == platform::EventType::PointerMove && cameraReady && host.window_metrics().focused) {
                    const bool alt = platform::has_modifier(event.modifiers, platform::Modifier::Alt);
                    if (alt && leftMouse) {
                        cameraYaw -= event.deltaX * 0.005F;
                        cameraPitch = std::clamp(cameraPitch + event.deltaY * 0.005F, -1.55F, 1.55F);
                        const Float3 f = cameraForward();
                        cameraPosition = {cameraPivot.x - f.x * cameraDistance, cameraPivot.y - f.y * cameraDistance,
                                          cameraPivot.z - f.z * cameraDistance};
                    } else if (alt && middleMouse) {
                        const float scale = cameraDistance * 0.002F;
                        const float sx = std::cos(cameraYaw), sz = std::sin(cameraYaw);
                        const Float3 up{-std::sin(cameraYaw) * std::sin(cameraPitch), std::cos(cameraPitch),
                                        std::cos(cameraYaw) * std::sin(cameraPitch)};
                        const Float3 delta{-event.deltaX * scale * sx + event.deltaY * scale * up.x,
                                           event.deltaY * scale * up.y,
                                           -event.deltaX * scale * sz + event.deltaY * scale * up.z};
                        cameraPosition = {cameraPosition.x + delta.x, cameraPosition.y + delta.y, cameraPosition.z + delta.z};
                        cameraPivot = {cameraPivot.x + delta.x, cameraPivot.y + delta.y, cameraPivot.z + delta.z};
                    } else if (alt && rightMouse) {
                        cameraDistance = std::clamp(cameraDistance * std::exp(event.deltaX * 0.01F), 0.05F, 1000.0F);
                        const Float3 f = cameraForward();
                        cameraPosition = {cameraPivot.x - f.x * cameraDistance, cameraPivot.y - f.y * cameraDistance,
                                          cameraPivot.z - f.z * cameraDistance};
                    } else if (rightMouse && !alt) {
                        cameraYaw += event.deltaX * 0.0025F;
                        cameraPitch = std::clamp(cameraPitch - event.deltaY * 0.0025F, -1.55F, 1.55F);
                    }
                } else if (event.type == platform::EventType::PointerWheel && cameraReady) {
                    cameraDistance = std::clamp(cameraDistance * std::exp(-event.wheelY * 0.12F), 0.05F, 1000.0F);
                    const Float3 f = cameraForward();
                    cameraPosition = {cameraPivot.x - f.x * cameraDistance, cameraPivot.y - f.y * cameraDistance,
                                      cameraPivot.z - f.z * cameraDistance};
                } else if (event.type == platform::EventType::KeyDown || event.type == platform::EventType::KeyUp) {
                    const bool held = event.type == platform::EventType::KeyDown;
                    if (event.key == "w") forwardKey = held; else if (event.key == "s") backKey = held;
                    else if (event.key == "a") leftKey = held; else if (event.key == "d") rightKey = held;
                    else if (event.key == "space") upKey = held; else if (event.key == "c") downKey = held;
                }
            }
            if (causticShortcut(event)) continue;
            if (options.beamEdit && event.type==platform::EventType::KeyDown) {
                const auto& key=event.key;
                bool handled=true;
                if (key=="r") beamStep=-beamStep;
                else if (key=="f" && causticKeys) {
                    if (!event.repeat) causticsOn=!causticsOn;
                    if (host.has_window()) host.set_window_title(causticTitle());
                    continue;
                }
                else if (key=="f") sunSheets=!sunSheets;
                else if (key=="n" && emitters.size()<8) {
                    const LaserEmitter copy=emitters.empty()?LaserEmitter{}:emitters[beamIndex];
                    emitters.push_back(copy); beamIndex=emitters.size()-1;
                } else if (key=="o") {
                    std::cout<<"Beam arguments ";
                    if (causticKeys) std::cout<<"--caustics "<<(!causticsOn?"off":detailed?"quality":vrPreset?"vr":"realtime");
                    else if (sunSheets) std::cout<<"--caustic-fog ";
                    for (const auto& l:emitters)
                        std::cout<<" --laser "<<l.origin.x<<','<<l.origin.y<<','<<l.origin.z<<','
                            <<l.direction.x<<','<<l.direction.y<<','<<l.direction.z<<','
                            <<l.power.x<<','<<l.power.y<<','<<l.power.z<<','<<l.width<<','<<l.range;
                    std::cout<<std::endl;
                } else if (!emitters.empty()) {
                    auto& l=emitters[beamIndex];
                    if (key=="tab") beamIndex=(beamIndex+1)%emitters.size();
                    else if (key=="m") { emitters.erase(emitters.begin()+beamIndex); beamIndex=0; }
                    else if (key=="x") l.origin.x+=beamStep*.1F;
                    else if (key=="y") l.origin.y+=beamStep*.1F;
                    else if (key=="z") l.origin.z+=beamStep*.1F;
                    else if (key=="b") l.width=std::clamp(l.width+beamStep*.001F,.001F,1.F);
                    else if (key=="p") {
                        const float scale = std::pow(1.2F, beamStep);
                        l.power = {
                            std::clamp(l.power.x * scale, 0.0F, 1.0e6F),
                            std::clamp(l.power.y * scale, 0.0F, 1.0e6F),
                            std::clamp(l.power.z * scale, 0.0F, 1.0e6F),
                        };
                    } else if (key=="j" || key=="k" || key=="l") {
                        Float3 d=normalize(l.direction);
                        (key=="j"?d.x:key=="k"?d.y:d.z)+=.05F*beamStep;
                        if (std::hypot(d.x, d.y, d.z) > 1.0e-4F) l.direction=normalize(d);
                    } else handled=false;
                } else handled=false;
                if (handled) {
                    if (host.has_window()) host.set_window_title("DVE beams  "+std::to_string(emitters.empty()?0:beamIndex+1)+"/"+
                        std::to_string(emitters.size())+(beamStep>0?"  +":"  -")+
                        (causticKeys ? "  "+causticTitle() : (sunSheets?"  sun on":"  sun off"))+"  |  O prints settings");
                    continue;
                }
            }
            if (event.type == platform::EventType::KeyDown && (options.freeCamera || plants) && (event.key == "l" || event.key == "v")) {
                if (event.key == "l") { chosenLight = render::next_light_kind(shownLight); std::cout << "light: " << render::light_kind_name(*chosenLight) << std::endl; }
                else { chosenSight = render::next_sight(shownSight); std::cout << "seeing: " << render::sight_name(*chosenSight) << std::endl; }
            }
            if (bench && (event.type == platform::EventType::KeyDown || event.type == platform::EventType::KeyUp) && bench->key(event.key, event.type == platform::EventType::KeyDown)) continue;
            if (options.headless) app->handle_event(event);
            else pendingHostEvents.push_back(event);
            if (event.type == platform::EventType::KeyDown && event.key == "escape") app->request_quit();
            if (event.type == platform::EventType::WindowResized) {
                const platform::WindowMetrics metrics = host.window_metrics();
                renderer->window_resized(static_cast<std::uint32_t>(std::max(0, metrics.drawableWidth)),
                                         static_cast<std::uint32_t>(std::max(0, metrics.drawableHeight)));
            }
            if (event.type == platform::EventType::WindowResized && (options.renderScale || (bench && !options.renderSize))) {
                const auto [w, h] = internal_size(options, settings, event.width, event.height);
                if (renderer->resize(w, h, &error)) {
                    renderWidth = w;
                    renderHeight = h;
                }
            }
        }
    };

    // --- Save games ---------------------------------------------------------------------------
    // Machine-readable lines for the tests: the frame rendered right after a save shows exactly
    // the saved state, and so does the first frame after a load.
    const auto frame_hash = [&]() -> std::string {
        const Rgba8Image* image = renderer->readback();
        return image ? format_image_hash(hash_image(*image)) : std::string("none");
    };
    const auto report_save_events = [&]() {
        for (const PlayerSaveEvent& event : app->save_events()) {
            if (!event.ok) {
                std::cout << (event.load ? "load_error=" : "save_error=") << event.message << '\n';
                continue;
            }
            const char* kind = event.load ? "loaded" : "saved";
            std::cout << kind << '=' << event.path.string() << '\n'
                      << kind << "_bytes=" << event.fileBytes << '\n'
                      << kind << "_tick=" << app->tick_count() << '\n'
                      << kind << "_framebuffer_fnv=" << frame_hash() << '\n';
        }
    };
    std::cout << "save_dir=" << app->save_directory().string() << '\n';
    if (options.load) {
        // Show the loaded state before the first step, so it can be compared with the frame the
        // saving run rendered right after its save.
        recordFrames = false;
        const bool shown = render_frame(false);
        recordFrames = true;
        if (!shown) {
            std::cerr << "dve_player: render failed: " << error << '\n';
            return kExitRuntimeError;
        }
        std::cout << "resumed=" << *options.load << '\n'
                  << "resumed_tick=" << app->tick_count() << '\n'
                  << "resumed_framebuffer_fnv=" << frame_hash() << '\n';
    }

    // --- Loop -------------------------------------------------------------------------------
    if (deterministic) {
        // Exactly N fixed steps at fixedDt, one render per step, no wall clock involved.
        if (trial && !app->script_loaded()) {
            std::cerr << "Rainbow Run requires the Lua player and the bundled game script.\n";
            return kExitContentError;
        }
        for (std::uint64_t frame = 0; frame < *options.frames; ++frame) {
            poll();
            if (trial && trial->cancelled) return kExitRuntimeError;
            if (trial && host.has_window() && frame % 30 == 0)
                host.set_window_title(trial->title + (frame < trial->warmup ? " | Warming up" :
                    " | " + std::to_string(100 * frame / *options.frames) + "%"));
            const auto sampleStart = trial ? Clock::now() : Clock::time_point{};
            for (const KeyHold& hold : options.holds) {
                platform::PlatformEvent event;
                event.key = hold.key;
                if (frame == hold.from) event.type = platform::EventType::KeyDown;
                else if (frame == hold.to) event.type = platform::EventType::KeyUp;
                else continue;
                if (!causticShortcut(event)) app->handle_event(event);
            }
            for (const PointerHold& click : options.clicks) {
                if (frame != click.from && frame != click.to) continue;
                constexpr int area = 10000;
                platform::PlatformEvent event;
                event.type = frame == click.from ? platform::EventType::PointerButtonDown : platform::EventType::PointerButtonUp;
                event.button = platform::PointerButton::Primary;
                event.x = static_cast<int>(click.x * area);
                event.y = static_cast<int>(click.y * area);
                app->set_pointer_area(area, area);
                app->handle_event(event);
            }
            const auto tickStart = Clock::now();
            step_game(options.fixedDt);
            tickTimes.add(std::chrono::duration<double, std::milli>(Clock::now() - tickStart).count());
            if (!render_frame(frame + 1 == *options.frames)) {
                std::cerr << "dve_player: render failed: " << error << '\n';
                return kExitRuntimeError;
            }
            if (trial && frame >= trial->warmup) {
                trial->frames.push_back(std::chrono::duration<double, std::milli>(Clock::now() - sampleStart).count());
                if (lastStats.gpu.valid && lastStats.gpu.totalGpuMs > 0)
                    trial->gpu.push_back(lastStats.gpu.totalGpuMs);
            }
            report_save_events();
            if (app->quit_requested()) break;
        }
    } else {
        FixedStepClock clock;
        clock.fixedDeltaSeconds = options.fixedDt;
        const double minimumFrameSeconds = 1.0 / static_cast<double>(std::max(30U, settings.frameRateLimit));
        auto previous = Clock::now();
        auto previousInputNs = host.monotonic_nanoseconds();
        auto lastReport = previous; std::string benchTitle;
        while (!app->quit_requested()) {
            poll();
            const auto now = Clock::now();
            // Recording: one fixed step per frame, however long the frame took, so the video plays at game speed.
            const double elapsed = options.record ? static_cast<double>(options.fixedDt) : std::chrono::duration<double>(now - previous).count();
            previous = now;
            cameraDt = static_cast<float>(elapsed);
            if (bench) { bench->update(elapsed); if (benchTitle != bench->title()) { benchTitle = bench->title(); host.set_window_title(benchTitle); std::cout << benchTitle << std::endl; } }
            const auto inputNow = host.monotonic_nanoseconds();
            const auto tickBefore = app->tick_count();
            const auto phaseBefore = clock.accumulator;
            app->world().set_frame_presentation(true);
            const std::uint32_t steps = clock.advance(elapsed);
            for (const auto& event : pendingHostEvents)
                app->queue_event(event, input_event_tick(event.timestampNanoseconds, previousInputNs,
                    inputNow, tickBefore, phaseBefore, clock.period_seconds(), clock.maximumFrameSeconds, steps));
            pendingHostEvents.clear();
            previousInputNs = inputNow;
            for (std::uint32_t step = 0; step < steps; ++step) {
                step_game(clock.fixedDeltaSeconds);
                for (const PlayerSaveEvent& event : app->save_events())
                    if (!event.ok) log(std::string(event.load ? "load failed: " : "save failed: ") + event.message);
            }
            interpolationAlpha = clock.alpha();
            app->update_presentation(static_cast<float>(std::min(elapsed, 0.25)),interpolationAlpha);
            if (!render_frame(false)) {
                std::cerr << "dve_player: render failed: " << error << '\n';
                return kExitRuntimeError;
            }
            if (std::chrono::duration<double>(Clock::now() - lastReport).count() >= 5.0) {
                log("frame " + format_ms(frameTimes.average()) + " ms avg (render " +
                    format_ms(renderTimes.average()) + " ms)");
                lastReport = Clock::now();
            }
            const double spent = std::chrono::duration<double>(Clock::now() - now).count();
            if (spent < minimumFrameSeconds)
                std::this_thread::sleep_for(std::chrono::duration<double>(minimumFrameSeconds - spent));
        }
    }

    if (options.record && !video.open()) {
        std::cerr << "dve_player: --record: no frame was recorded to " << options.record->string() << '\n';
        recordFailed = true;
    } else if (video.open()) {
        if (video.end()) std::cout << "record=" << options.record->string() << '\n';
        else { std::cerr << "dve_player: --record: ffmpeg could not finish " << options.record->string() << '\n'; recordFailed = true; }
    }

    // --- Report -----------------------------------------------------------------------------
    const Rgba8Image* frame = renderer->readback();
    if (trial) {
        trial->info = renderer->benchmark_info();
        trial->phase = static_cast<int>(app->script_global("rainbow_phase").value_or(-1.0));
        frameTimesFile.flush();
        if (!frameTimesFile || !frame || !options.screenshot || !write_png(*options.screenshot, *frame, &error)) {
            std::cerr << "Unable to export Rainbow Run results. " << error << '\n';
            return kExitRuntimeError;
        }
        return kExitOk;
    }
    std::cout << "content=" << app->content().describe() << '\n'
              << "game=" << app->manifest().name << ' ' << app->manifest().version << '\n'
              << "scene=" << app->scene_path() << " (" << app->scene_name() << ")\n"
              << "objects=" << app->world().object_count() << '\n'
              << "renderer=" << renderer->name() << '\n'
              << "presenter=" << presenter << '\n'
              << "video=" << videoDriver << '\n'
              << "audio=" << audioStatus << '\n'
              << "physics=" << app->physics_backend() << '\n'
              << "lua=" << (PlayerApp::scripting_compiled_in() ? "on" : "off") << '\n'
              << "script=" << (app->script_loaded() ? app->script_path() : std::string("none")) << '\n'
              << "render_size=" << renderWidth << 'x' << renderHeight << '\n'
              << "quality=" << cpu_render_quality_name(options.quality) << '\n'
              << "threads=" << (options.threads == 0 ? std::string("auto") : std::to_string(options.threads)) << '\n'
              << "frames=" << framesRendered << '\n'
              << "ticks=" << app->tick_count() << '\n'
              << "levels=" << app->level_count() << " last_level_ms=" << format_ms(app->level_milliseconds()) << '\n'
              << "render_ms_avg=" << format_ms(renderTimes.average()) << '\n'
              << "render_ms_min=" << format_ms(renderTimes.count ? renderTimes.minimum : 0.0) << '\n'
              << "render_ms_max=" << format_ms(renderTimes.maximum) << '\n'
              << "frame_ms_avg=" << format_ms(frameTimes.average()) << '\n'
              << "tick_ms_avg=" << format_ms(tickTimes.average()) << '\n';
    if (causticKeys || beamRebuilds || lastStats.beams.segments)
        std::cout<<"r3v_field_builds="<<beamRebuilds<<" reuses="<<beamReuses
                 <<" final_segments="<<lastStats.beams.segments<<" sun_ribbons="<<lastStats.beams.sunRibbons
                 <<" reflected_paths="<<lastStats.beams.reflectedPaths<<'\n';
    if (lastStats.scatterTotal)
        std::cout << "scatter_resident=" << lastStats.scatterResident << " of " << lastStats.scatterTotal
                  << " gpu_mask=" << lastStats.scatterGpu << '\n';
    if (lastStats.restirSamplesDispatched)
        std::cout << "restir_samples=" << lastStats.restirSamplesDispatched
                  << " restir_ms=" << format_ms(lastStats.restirMilliseconds) << '\n';
    if (lastStats.whitewaterSamplesDispatched)
        std::cout << "whitewater_samples=" << lastStats.whitewaterSamplesDispatched
                  << " whitewater_ms=" << format_ms(lastStats.whitewaterMilliseconds) << '\n';

    if (plants)
        std::cout << "vegetation_copies=" << lastStats.vegetationCopies << " of " << plants->instance_count() << '\n'
                  << "vegetation_triangles=" << lastStats.vegetationTriangles << " shadow=" << lastStats.vegetationShadowTriangles << '\n'
                  << "vegetation_draws=" << lastStats.vegetationDraws << " select_ms=" << format_ms(lastStats.vegetationSelectMilliseconds) << '\n';
    if (!gpuFrames.empty()) {
        const std::size_t startIndex = gpuFrames.size() >= 2U ? 1U : 0U;
        const auto format_gpu_ms = [](double ms) {
            std::ostringstream s;
            s << std::fixed << std::setprecision(3) << ms;
            return s.str();
        };
        const auto percentile = [&](auto getter, double p) -> double {
            std::vector<double> vals;
            vals.reserve(gpuFrames.size() - startIndex);
            for (std::size_t i = startIndex; i < gpuFrames.size(); ++i) vals.push_back(getter(gpuFrames[i]));
            std::sort(vals.begin(), vals.end());
            const std::size_t idx = static_cast<std::size_t>(std::clamp(p, 0.0, 1.0) * static_cast<double>(vals.size() - 1U));
            return vals[idx];
        };
        const auto any_nonzero = [&](auto getter) -> bool {
            for (std::size_t i = 0U; i < gpuFrames.size(); ++i)
                if (getter(gpuFrames[i]) > 0.0) return true;
            return false;
        };
        const auto print_pass = [&](const char* name, auto getter) {
            if (!any_nonzero(getter)) return;
            std::cout << "gpu_" << name << "_ms_median=" << format_gpu_ms(percentile(getter, 0.50))
                      << " p95=" << format_gpu_ms(percentile(getter, 0.95))
                      << " min=" << format_gpu_ms(percentile(getter, 0.0)) << '\n';
        };
        std::cout << "gpu_timestamp_warm_frames=" << (gpuFrames.size() - startIndex) << '\n';
        print_pass("depth_prepass", [](const GpuPassTimings& g) { return g.depthPrepassMs; });
        print_pass("ao", [](const GpuPassTimings& g) { return g.aoMs; });
        print_pass("gi_rays", [](const GpuPassTimings& g) { return g.giRaysMs; });
        print_pass("gi_temporal", [](const GpuPassTimings& g) { return g.giTemporalMs; });
        print_pass("gi_upsample", [](const GpuPassTimings& g) { return g.giUpsampleMs; });
        print_pass("rc_cascades", [](const GpuPassTimings& g) { return g.rcCascadesMs; });
        print_pass("rc_gather", [](const GpuPassTimings& g) { return g.rcGatherMs; });
        print_pass("split_rc_surface", [](const GpuPassTimings& g) { return g.splitRcSurfaceMs; });
        print_pass("split_rc_prepare", [](const GpuPassTimings& g) { return g.splitRcPrepareMs; });
        print_pass("split_rc_trace", [](const GpuPassTimings& g) { return g.splitRcTraceMs; });
        print_pass("split_rc_accumulate", [](const GpuPassTimings& g) { return g.splitRcAccumulateMs; });
        print_pass("split_rc_merge", [](const GpuPassTimings& g) { return g.splitRcMergeMs; });
        print_pass("split_rc_gather", [](const GpuPassTimings& g) { return g.splitRcGatherMs; });
        print_pass("split_rc_upsample", [](const GpuPassTimings& g) { return g.splitRcUpsampleMs; });
        print_pass("split_rc_total", [](const GpuPassTimings& g) { return g.splitRcTotalGpuMs; });
        print_pass("effects", [](const GpuPassTimings& g) { return g.effectsMs; });
        print_pass("main_scene", [](const GpuPassTimings& g) { return g.mainSceneMs; });
        print_pass("clouds", [](const GpuPassTimings& g) { return g.cloudMs; });
        print_pass("tonemap", [](const GpuPassTimings& g) { return g.tonemapMs; });
        print_pass("total", [](const GpuPassTimings& g) { return g.totalGpuMs; });
    }
    for (const GameRenderObject& object : app->world().render_objects()) {
        if (object.name == nullptr || object.name->empty()) continue;
        std::ostringstream position;
        position << std::fixed << std::setprecision(3) << object.transform.position.x << ','
                 << object.transform.position.y << ',' << object.transform.position.z;
        std::cout << "object." << *object.name << '=' << position.str() << '\n';
    }
    if (options.screenshot && !frame) {
        std::cerr << "dve_player: screenshot requested but the renderer returned no image\n";
        return kExitRuntimeError;
    }
    if (options.screenshot && frame) {
        const std::string extension = options.screenshot->extension().string();
        const bool ok = extension == ".ppm" ? write_ppm(*options.screenshot, *frame, &error)
                                            : write_png(*options.screenshot, *frame, &error);
        if (!ok) {
            std::cerr << "dve_player: screenshot failed: " << error << '\n';
            return kExitRuntimeError;
        }
        std::cout << "screenshot=" << options.screenshot->string() << '\n';
    }
    if (options.windowScreenshot) {
        if (blitter && blitter->screenshot_saved()) {
            std::cout << "window_screenshot=" << options.windowScreenshot->string() << '\n';
        } else {
            std::cerr << "dve_player: window screenshot failed: "
                      << (blitter ? blitter->screenshot_error() : std::string("no window")) << '\n';
            return kExitRuntimeError;
        }
    }
    if (options.writeReference && frame) {
        const auto reference = downsample_box(*frame, options.referenceFactor);
        if (!reference || !write_ppm(*options.writeReference, *reference, &error)) {
            std::cerr << "dve_player: cannot write reference (size must divide by the factor)\n";
            return kExitRuntimeError;
        }
        std::cout << "reference=" << options.writeReference->string() << '\n';
    }
    if (options.hash) {
        if (!frame) {
            std::cerr << "dve_player: no frame rendered\n";
            return kExitRuntimeError;
        }
        const std::string hash = format_image_hash(hash_image(*frame));
        std::cout << "framebuffer_fnv=" << hash << '\n';
        if (!options.expectHashes.empty() || options.referenceImage) {
            const bool exact = std::find(options.expectHashes.begin(), options.expectHashes.end(), hash) !=
                               options.expectHashes.end();
            if (exact) {
                std::cout << "hash_check=exact\n";
            } else if (options.referenceImage) {
                const auto reference = read_ppm(*options.referenceImage, &error);
                if (!reference) {
                    std::cerr << "dve_player: " << error << '\n';
                    return kExitHashMismatch;
                }
                const std::uint32_t factor = reference->width > 0 ? frame->width / reference->width : 0U;
                const auto small = factor > 0 ? downsample_box(*frame, factor) : std::nullopt;
                const auto difference = small ? compare_images(*small, *reference, 24U) : std::nullopt;
                if (!difference) {
                    std::cerr << "dve_player: reference image size does not match the frame\n";
                    return kExitHashMismatch;
                }
                const double overFraction = static_cast<double>(difference->pixelsOverThreshold) /
                                            static_cast<double>(difference->pixelCount);
                std::cout << "compare_mean_delta=" << format_ms(difference->meanAbsoluteDelta) << '\n'
                          << "compare_max_delta=" << difference->maxChannelDelta << '\n'
                          << "compare_pixels_over=" << difference->pixelsOverThreshold << '/'
                          << difference->pixelCount << '\n';
                if (difference->meanAbsoluteDelta <= options.toleranceMean && overFraction <= options.tolerancePixels) {
                    std::cout << "hash_check=tolerance\n";
                    std::cerr << "dve_player: hash " << hash << " not in the expected list; frame is within "
                              << "tolerance of the reference (add the hash for this compiler)\n";
                } else {
                    std::cout << "hash_check=mismatch\n";
                    return kExitHashMismatch;
                }
            } else {
                std::cout << "hash_check=mismatch\n";
                return kExitHashMismatch;
            }
        }
    }
    if (recordFailed) return kExitRuntimeError;
    if (deterministic) std::cout << "dve_player: PASS\n";
    return kExitOk;
}

} // namespace

int main(int argc, char** argv) {
#ifdef DVE_HAVE_SNOWFLAKE_GPU
    (void)dve::cryo::use_snowflake_gpu(); // without a card the processor grows them
#endif
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--benchmark")
            return rainbow::benchmark(argc, argv, executable_directory(true),
                                      std::string(DVE_VERSION_STRING) + " " + DVE_GIT_DESCRIBE, run);
        return run(argc, argv);
    } catch (const std::exception& exception) {
        std::cerr << "dve_player: fatal: " << exception.what() << '\n';
        return dve::player::kExitRuntimeError;
    }
}
