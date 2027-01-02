#pragma once
#include <array>
#include "dve/beam_lighting.hpp"
#include "dve/player/stream_placements.hpp"
// Rendering seam of dve_player. The frame loop, content and GameWorld code only see
// IPlayerRenderer; a backend turns a PlayerRenderView (backend-neutral: GameWorld's
// read-only render objects + a metre-space camera + the environment) into pixels and owns
// presentation.
//
//   CPU (today):   make_cpu_player_renderer() traces the view with render_bridge's
//                  ReferenceVoxelRenderer + ReferencePolygonRenderer (multithreaded) into a
//                  PolygonRenderTarget, tonemaps it to RGBA8 and hands it to an IFrameBlitter
//                  (SDL streaming texture in dve_player, memory in tests).
//   GPU:           make_vulkan_player_renderer() (vulkan_player_renderer.hpp) rasterizes the
//                  same view (voxels meshed per brick, polygons, sky, cascaded sun shadows,
//                  tonemap) and presents through a swapchain created from
//                  platform::NativeSurfaceHandle; it ignores the blitter. Selection is
//                  `dve_player --renderer cpu|vulkan`.
#include <cstdint>
#include <memory>
#include <optional>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "dve/game_world.hpp"
#include "dve/lightning.hpp"
#include "dve/rtp/weather_presets.hpp"
#include "dve/irradiance_probe_grid.hpp"
#include "dve/player/frame_image.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "dve/render/cpu_fog.hpp"
#include "dve/render_environment.hpp"
#include "dve/surface_marks.hpp"
#include "dve/prototype_game.hpp"
#include "dve/water_ocean.hpp"
#include "dve/underwater_optics.hpp"

namespace dve::rtp { struct RtpVolumeView; }
namespace dve::ui { class HudCanvas; class HudPainter; }
namespace dve { struct LightningFlash; }
namespace dve::vegetation { struct VegetationField; }

namespace dve::player {

// Project preserves authored sun/laser settings and the reference renderer's surface map.
enum class CausticMode { Project, Off, Realtime, Quality, VR };

// Square, top-down linear RGB slide. Pixel storage must outlive the draw.
struct SlideProjector {
    Float3 position{}, direction{0,0,-1}, up{0,1,0};
    float fovDegrees{45}, power{40}, range{30};
    unsigned side{};
    std::span<const Float3> linearRGB;
};

// Linear unpolarized reflectance at 64 uniformly spaced angles, normal to grazing.
// Optional selectors bind the table to a particular scene object or material slot.
struct StructuralFilm {
    std::array<Float3,64> reflection{};
    std::optional<std::uint64_t> object;
    std::optional<std::uint32_t> material;
};

struct SoapBubbleInstance {
    Float3 center{};
    float radius{0.15F};
    Float3 velDir{1.0F, 0.0F, 0.0F};
    float wobble{0.6F};
    Float3 ringPos{};          // World-space wand ring center while inflating/necking
    float ringRadius{0.068F};
    float attach{0.0F};        // 1 = anchored to wand ring, 0 = detached free bubble
    float pinchAge{-1.0F};     // >= 0: seconds since Rayleigh-Plateau pinch-off
    float baseThicknessNm{480.0F};
    float age01{0.0F};         // Normalized lifetime [0..1] for gravity drainage thinning
    float phase{0.0F};
    float stretch{0.0F};
    bool flatDisc{false};      // True = stretched soap film inside a dipped wand ring
    std::uint32_t fluidSlot{0U}; // Persistent GPU 2D soap-film fluid slot (0..31), unique among live bubbles
    std::uint32_t fluidGeneration{0U}; // Unique per spawn; a slot reused by a new bubble carries a new generation
    Float3 neighborCenter{};   // Optional touching bubble center for Plateau shared-wall flattening
    float neighborRadius{0.0F}; // >0 enables Plateau double-bubble junction flattening
};

struct PlayerRenderView {
    std::span<const GameRenderObject> objects;   // GameWorld::render_objects()
    render::PolygonCamera camera;                // world space, metres
    RenderEnvironment environment;
    // LP-2B: optional, scene-owned baked local probes. If not supplied, sky
    // lighting is unchanged. The owner must keep these objects/captures
    // alive for the draw and increment localProbeRevision after edits,
    // rebakes or moving probe volumes.
    const IrradianceProbeGrid* localIrradianceGrid{};
    std::span<const ReflectionProbe> localReflectionVolumes{};
    std::span<const ReflectionProbeRadiance> localReflectionCaptures{};
    std::uint64_t localProbeRevision{};
    bool polygonFrustumCulling{true};
    float polygonLodBias{};
    std::uint32_t textureBudgetMiB{1024};
    // Optional local media supplied by the scene owner, in metre space.
    std::span<const render::CpuFogVolume> fogVolumes{};
    render::CpuFogSettings fogSettings{};
    std::span<const LaserEmitter> lasers{};
    bool causticFog{}; // refracted sun ribbons through clear materials and ocean surfaces
    render::CpuSurfaceDetailSettings surfaceDetail{};
    const PrototypeHud* prototypeHud{};
    // A game's display, drawn over the finished picture; both or neither.
    const ui::HudCanvas* hud{}; ui::HudPainter* hudPainter{};
    std::span<const RacingVisualEffect> racingEffects{};
    const OceanField* ocean{}; // same deterministic waves used by hull physics
    double oceanTime{}; // seconds; lifetime owned by PrototypeGame
    const WaterVolumeSettings* waterVolume{};
    std::span<const UnderwaterLamp> underwaterLamps{};
    std::span<const WaterSprayEffect> waterSpray{};
    // Damage marks on voxel objects (object-local metres; GameWorld::surface_marks()) and decals
    // (world metres).
    std::span<const SurfaceMark> surfaceMarks{};
    const GroundGpuMirror* ground{};
    std::span<const StreamPlacement> groundInstances{};
    std::uint64_t groundRevision{}; // zero means always rebuild
    bool preserveTileContrast{};
    std::span<const MaterialDecal> decals{};
    // Optional active RealTimeParticle volumetric plume (world metres).
    const dve::rtp::RtpVolumeView* rtpVolume{};
    // Optional grown plants (dve/vegetation.hpp). Vulkan renderer only; must outlive the renderer or be cleared first.
    const dve::vegetation::VegetationField* vegetation{};
    double vegetationSeconds{};   // moves wind and water on leaves
    // Where baked shadows are kept between runs; null: they are baked anew each time. Must outlive the renderer.
    const std::filesystem::path* bakedShadowFolder{};
    // Stills: this and the frames before it since it was set show the same moment, and are averaged. Needs
    // VulkanPlayerRendererOptions::temporalAntiAliasing.
    bool averageFrames{};
    // Vulkan sky and precipitation. Leave empty for the original clear background.
    std::optional<::rtp::atmo::WeatherPreset> weather{};
    double weatherSeconds{};
    // Supply the opposite camera on each stereo draw (same viewport dimensions).
    // Both eyes select the finer inverse voxel level requested by either camera.
    std::optional<render::PolygonCamera> voxelLodOtherEye;
    // The beam field also uses voxelLodOtherEye to share a snapped stereo origin.
    CausticMode caustics{CausticMode::Project};
    [[nodiscard]] bool rgb_caustics() const noexcept {
        return caustics == CausticMode::Realtime || caustics == CausticMode::VR;
    }
    [[nodiscard]] bool sun_caustics() const noexcept {
        return caustics == CausticMode::Project ? causticFog : caustics != CausticMode::Off;
    }
    std::optional<SlideProjector> projector;
    std::optional<StructuralFilm> structuralFilm;
    std::span<const SoapBubbleInstance> soapBubbles{};
    double soapBubbleSeconds{};
    std::array<float,3> cameraResponse{1,1,1}; // Linear RGB gains before Vulkan tonemapping.
};

struct GpuPassTimings {
    bool valid{};
    // Live mode reports the newest completed GPU interval, which can be older
    // than the frame whose CPU timings are being printed.
    std::uint64_t sampleFrame{}, ageFrames{}, skippedQueries{};
    double depthPrepassMs{};
    double aoMs{};
    double giRaysMs{};
    double giTemporalMs{};
    double giUpsampleMs{};
    double rcCascadesMs{};
    double rcGatherMs{};
    double splitRcSurfaceMs{};
    double splitRcPrepareMs{};
    double splitRcTraceMs{};
    double splitRcAccumulateMs{};
    double splitRcMergeMs{};
    double splitRcGatherMs{};
    double splitRcUpsampleMs{};
    double splitRcTotalGpuMs{};
    double mainSceneMs{};       // sun shadows included
    double cloudMs{};           // separate sky pass when half-resolution clouds are active
    double effectsMs{};         // traced lighting, including all path tracing tiles
    double tonemapMs{};
    double totalGpuMs{};
};

struct BeamFieldStats {
    std::uint32_t segments{}, sunRibbons{}, reflectedPaths{};
    bool rebuilt{}, reused{}; // both false on the analytic path
};

struct PlayerRenderStats {
    double renderMilliseconds{};   // scene trace/raster
    double resolveMilliseconds{};  // HDR -> RGBA8
    double presentMilliseconds{};  // blit / swap
    std::uint64_t voxelInstances{};
    std::uint64_t voxelLodInstances{}, voxelLodBricks{};
    std::uint64_t polygonInstances{};
    std::uint64_t scatterTotal{}, scatterResident{};
    bool scatterGpu{};
    std::uint64_t skippedObjects{}; // objects rejected by the active renderer
    std::uint64_t tracedRays{};
    std::uint64_t hitRays{};
    render::PolygonRenderStats polygons;
    render::CpuFogStats fog;
    BeamFieldStats beams;
    std::uint64_t vegetationCopies{};
    std::uint64_t vegetationTriangles{};
    std::uint64_t vegetationShadowTriangles{};
    std::uint64_t vegetationDraws{};
    double vegetationSelectMilliseconds{};
    std::uint64_t scaledPolygonAssets{};
    std::uint64_t scaledPolygonCopies{};
    // Vulkan: draw calls of objects (plants apart) in the picture and in the shadow maps, surfaces that were left out
    // because nothing could see them, and what was sent to the graphics card for this frame
    std::uint64_t objectDraws{};
    std::uint64_t shadowDraws{};
    std::uint64_t hiddenSurfaces{};
    std::uint64_t uploadedBytes{};
    std::uint64_t submissions{};
    std::uint64_t restirSamplesDispatched{};
    double restirMilliseconds{};
    std::uint64_t whitewaterSamplesDispatched{};
    double whitewaterMilliseconds{};
    // Transport feature mask actually dispatched (0 = raster effects), the
    // clamped bounce budget it ran with, and history reservoir samples it
    // accepted (profile bit only). Hi-Z counts are candidates submitted to
    // GPU culling and how many it rejected/recovered (stats env only, since
    // they need a readback; zero otherwise).
    std::uint32_t transportFlags{};
    std::uint32_t transportBounces{};
    std::uint64_t transportReuseAccepted{};
    std::uint64_t hizCandidates{}, hizRejected{}, hizRecovered{};
    std::uint64_t meshletClusterBuilds{};   // cluster (re)builds this frame; 0 in steady state
    GpuPassTimings gpu;
    // Per-frame counters for DVE_FRAME_TRACE. The upload scope includes
    // material rebinding and waits, so these timings can overlap.
    struct FrameTrace {
        std::uint64_t polygonUploads{}, polygonBytes{}, invalidations{};
        std::uint64_t nativeSubmissions{}, uploadedBytes{}, readbackBytes{}, indexedDraws{}, triangles{};
        double polygonMs{}, fenceWaitMs{}, idleWaitMs{};
    } trace;
};

// Receives finished frames (CPU backends). Implementations: SDL streaming texture, memory.
class IFrameBlitter {
public:
    virtual ~IFrameBlitter() = default;
    [[nodiscard]] virtual bool blit(const Rgba8Image& frame, std::string* error) = 0;
};

struct PlayerBenchmarkInfo {
    std::string adapter;
    bool paths{}, rayShadows{}, hiz{}, directXMesh{}, clusters{};
    // Transport mask and bounce budget actually dispatched on the last
    // frame (0 when no transport pass ran).
    std::uint32_t transport{}, bounces{};
    // An automatic selector finished its measured comparison and chose.
    // A preset that asked for one must not score on a silent fallback
    // that never probed.
    bool autoCulling{}, autoGi{};
};

class IPlayerRenderer {
public:
    virtual ~IPlayerRenderer() = default;
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
    [[nodiscard]] virtual PlayerBenchmarkInfo benchmark_info() const { return {}; }
    // Ask for PlayerRenderStats::trace (uploads, waits, mesh rebuilds) to be filled in.
    virtual void set_trace(bool) {}
    // Internal render resolution (the presenter scales it to the window).
    [[nodiscard]] virtual bool resize(std::uint32_t width, std::uint32_t height, std::string* error) = 0;
    [[nodiscard]] virtual bool render(const PlayerRenderView& view, std::string* error) = 0;
    [[nodiscard]] virtual bool present(std::string* error) = 0;
    // Last rendered frame (tests, --hash, screenshots). May be null before the first render.
    [[nodiscard]] virtual const Rgba8Image* readback() const noexcept = 0;
    [[nodiscard]] virtual PlayerRenderStats last_stats() const noexcept = 0;
    // Lightning of the last frame, for its thunder (dve/lightning.hpp), and the next moment at which `view` has a bolt in it, for stills.
    [[nodiscard]] virtual std::span<const LightningFlash> lightning() const noexcept { return {}; }
    [[nodiscard]] virtual double lightning_moment(const PlayerRenderView& view, double seconds) const { (void)view; return seconds; }
    // The window's drawable size changed. Backends that own a swapchain rebuild it; CPU
    // backends (the presenter scales the frame) ignore it.
    virtual void window_resized(std::uint32_t drawableWidth, std::uint32_t drawableHeight) {
        (void)drawableWidth; (void)drawableHeight;
    }
};

// Lighting cost of the CPU renderer. The reference tracer is a validation path (one DDA per
// instance per ray), so the default trades soft shadows and traced GI for real-time frame rates.
enum class CpuRenderQuality : std::uint32_t {
    // Hard sun shadows, hemisphere ambient; path tracing off, 2 emitter samples.
    Fast = 0,
    // Hard shadows; GI capped at 2 samples / 2 path bounces, 2 emitter samples.
    Balanced = 1,
    // RenderEnvironment exactly as the scene/script set it (engine default: soft shadows,
    // 4-sample one-bounce GI). Offline/screenshot use.
    Reference = 2,
};

[[nodiscard]] std::string_view cpu_render_quality_name(CpuRenderQuality quality) noexcept;
[[nodiscard]] bool parse_cpu_render_quality(std::string_view text, CpuRenderQuality& quality) noexcept;
// The environment actually traced for `quality`.
[[nodiscard]] RenderEnvironment apply_cpu_render_quality(RenderEnvironment environment,
                                                         CpuRenderQuality quality) noexcept;

struct CpuPlayerRendererOptions {
    CpuRenderQuality quality{CpuRenderQuality::Fast};
    // Worker threads for the voxel trace; 0 = hardware concurrency (capped at 16). The image
    // is identical for any count; pin it anyway for reproducible timing.
    std::uint32_t threadCount{0};
    float exposure{1.0F};
    // Fill the background with a sky gradient derived from RenderEnvironment::skyColor.
    bool skyGradient{true};
    // Reference quality, scenes with glass or water (transmission > 0): sunlight grid cells per side
    // of the caustic map (caustic_map.hpp); polygons then also cast sun shadows on voxels. 0 = off.
    std::uint32_t causticResolution{256};
};

// `blitter` may be null (headless: render + readback only). It must outlive the renderer.
[[nodiscard]] std::unique_ptr<IPlayerRenderer> make_cpu_player_renderer(
    IFrameBlitter* blitter, CpuPlayerRendererOptions options = {});

// Collects presented frames in memory (tests, headless runs).
class MemoryFrameBlitter final : public IFrameBlitter {
public:
    [[nodiscard]] bool blit(const Rgba8Image& frame, std::string* error) override;
    [[nodiscard]] const Rgba8Image& last() const noexcept { return last_; }
    [[nodiscard]] std::uint64_t frames() const noexcept { return frames_; }

private:
    Rgba8Image last_;
    std::uint64_t frames_{};
};

} // namespace dve::player
