#pragma once
// include/dve/ground_fields.hpp
// The spatial ground state: traffic, wetness, snow layer and impressions, stored sparsely per
// voxel face, keyed by (object, brick, face) pages, validated against Brick::generation().
// Fixed-point state and integer transitions only, so a replay reproduces state_hash() exactly.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "dve/ground_query.hpp"

namespace dve {

struct GroundFieldSettings {
    std::uint32_t maximumCells{131072};   // x 24 B = 3 MiB hard cap
    std::uint32_t maximumTiles{16384};    // x 128 B = 2 MiB of 8x8 impression texels
    std::uint32_t maximumPages{4096};     // page headers; also the GPU page table's capacity
    float retireMeters{96.0F};            // pages farther than this from every viewer retire on tick()
    float teleportMeters{64.0F};          // a viewer jump larger than this retires every unseeded page
    std::uint32_t maximumWeatherSegments{1024};
    friend bool operator==(const GroundFieldSettings&, const GroundFieldSettings&) = default;
};

// Weather as the ground sees it: piecewise constant, whole seconds of world time.
struct GroundWeatherSegment {
    std::uint64_t startSecond{};
    std::uint8_t rain{};          // 255 = WeatherSettings::rain 1
    std::uint8_t snowfall{};      // 255 = 10 mm water equivalent per hour (estimate scale)
    std::int8_t airCelsius{5};
    std::uint8_t sun{};           // 255 doubles drying
};

struct GroundCell {               // 24 bytes
    std::uint16_t local{};        // x + 8 * (y + 8 * z) inside the brick
    MaterialId material{};        // the voxel's material when the cell was made: a change drops it
    std::uint8_t flags{};
    std::uint16_t traffic{};      // Q16
    std::int8_t headX{}, headY{}; // angle-doubled heading x coherence, Q7
    std::uint16_t film{}, soak{}; // Q16
    std::uint16_t compaction{};   // Q16
    std::uint8_t snow{};          // SnowState
    std::uint8_t snowClock{};     // 10-minute units in the current snow state, saturating
    std::uint16_t snowDepthMm{};
    std::uint16_t tile{0xFFFFU};  // impression tile, 0xFFFF none
    std::uint32_t lastSecond{};   // weather second this cell was last advanced to
};
static_assert(sizeof(GroundCell) == 24U);
enum GroundCellFlag : std::uint8_t { kGroundSheltered = 1U, kGroundSeeded = 2U, kGroundPrinted = 4U };

struct GroundTile {               // 8x8 texels over one voxel face: 1.25 cm at 10 cm voxels
    std::array<std::uint8_t, 64> sink{};   // Q8 of the cell's loose depth (or snow depth)
    std::array<std::uint8_t, 64> rim{};    // Q8 of 4 cm
};
static_assert(sizeof(GroundTile) == 128U);

struct GroundPageKey {
    std::uint64_t objectId{};
    BrickKey brick{};
    std::uint8_t face{2};
    friend constexpr bool operator==(const GroundPageKey&, const GroundPageKey&) = default;
};
struct GroundPageKeyHash { std::size_t operator()(const GroundPageKey&) const noexcept; };

struct GroundPage {
    GroundPageKey key{};
    std::uint32_t stamp{};                 // brick_stamp() when last validated
    std::uint32_t aboveStamp{};            // ... and of the brick the face looks into: a block
                                           // built on a top-row cell changes THAT brick, not this one
    std::uint32_t lastTouch{};             // world second
    Float3 worldCenter{};                  // for retirement; refreshed on every write
    std::array<std::uint64_t, 8> present{};// bit i: a cell for local voxel i
    std::vector<GroundCell> cells;         // sorted by local: GPU index = popcount prefix
    bool suspect{};                        // damage nearby: revalidate on the next tick
    // Rain-facing columns relative to this brick's base, including the drainage halo.
    struct Drainage { std::int8_t top{}, bottom{}, spill{}; };
    mutable std::optional<std::array<Drainage,64>> drainage;
    bool gpuDirty{true};
};

// Step write: everything the stamp model needs about one foot contact.
struct GroundStep {
    Float3 worldPosition{};
    Float3 worldVelocity{};                // foot velocity just before contact
    Float3 heading{0.0F, 0.0F, 1.0F};      // walking direction in world space
    float massKg{75.0F};
    float support{1.0F};                   // share of the weight on this foot (balance), 0..1
    float footLength{0.27F}, footWidth{0.10F};
    bool tire{};
    float impactSeconds{0.05F};            // Alvarado's characteristic contact time
    bool drag{};
    // Controller contacts can specify the actual support and gravity axis.
    // Scripted probes keep the original Y-up default.
    std::uint64_t supportObject{};
    Float3 down{0,-1,0};
};

// GPU mirror, rebuilt from the CPU state. One-text hash: shaders/common/ground_fields.hlsli.
struct GroundGpuMirror {
    std::array<float,4> finish{0,0,0,-1};
    float blend{};
    Float3 seam{}; // signed distance in half-widths = dot(seam, {world.x, world.z, 1})
    std::vector<std::array<std::uint32_t, 4>> table;  // open addressing, kGroundProbe probes max
    std::vector<std::array<std::uint32_t, 4>> pages;  // 5 x uint4 per page: key, then 512-bit mask
    std::vector<std::array<std::uint32_t, 4>> cells;  // 1 x uint4 per cell
    std::vector<std::array<std::uint32_t, 4>> tiles;  // 8 x uint4 per tile
};
inline constexpr std::uint32_t kGroundProbe = 8U;

struct GroundTransition {
    GroundWeatherSegment from{}, target{}, current{};
    float elapsed{}, duration{};
    bool active{}; // also owns the final weather until replaced
};

class GroundFields {
    friend class GameSaveCodec;
public:
    explicit GroundFields(GroundFieldSettings settings = {});

    // Time and weather. Weather is a log, so cells untouched for hours age correctly when read.
    void set_weather(const GroundWorld& world, const GroundWeatherSegment& segment);
    GroundWeatherSegment weather() const { return weather_.empty() ? GroundWeatherSegment{} : weather_.back(); }
    void set_now(std::uint64_t worldSecond) noexcept { now_ = worldSecond; }
    [[nodiscard]] std::uint64_t now() const noexcept { return now_; }

    // Writes, all bounded by the settings' caps.
    void deposit_step(const GroundWorld&, const GroundSample& at, const GroundStep& step);
    void track_surface(const GroundWorld&, const GroundSample&, int seam = -1);
    void seed_traffic(const GroundWorld&, const GroundCellKey&, float traffic); // authored worn lanes

    // Destruction and lifetime.
    void on_damage(std::uint64_t objectId, Float3 worldCenter, float radiusMeters);
    void remove_object(std::uint64_t objectId);
    // Revalidates suspect pages, retires far pages, handles teleports. Call once per world tick.
    void tick(const GroundWorld&, std::span<const Float3> viewers);

    // Read side: fills the field part of a sample (const: lazily advanced on a copy).
    void fill_sample(const GroundWorld&, GroundSample&, Float3 worldProbe) const;
    [[nodiscard]] std::optional<GroundCell> cell(const GroundWorld&, const GroundCellKey&) const;

    void build_gpu_mirror(const GroundWorld&, GroundGpuMirror&) const;
    [[nodiscard]] std::uint64_t state_hash() const;
    [[nodiscard]] std::size_t cell_count() const noexcept { return cellCount_; }
    [[nodiscard]] std::size_t page_count() const noexcept { return index_.size(); }
    [[nodiscard]] std::size_t tile_count() const noexcept { return tilesUsed_; }
    [[nodiscard]] const GroundFieldSettings& settings() const noexcept { return settings_; }

private:
    struct Located { std::uint32_t page; std::uint32_t slot; };
    [[nodiscard]] std::optional<Located> find(const GroundCellKey&) const;
    std::optional<Located> touch(const GroundWorld&, const GroundCellKey&, Float3 worldHint);
    [[nodiscard]] bool still_ground(const GroundWorld&, const GroundPage&, const GroundCell&) const;
    void validate(const GroundWorld&, GroundPage&);
    void drop_page(std::uint32_t page);
    bool evict_oldest();
    [[nodiscard]] GroundCell advanced(const GroundCell&, const StepData&) const;
    std::uint16_t take_tile();
    void stamp(const GroundWorld&, const GroundSample&, const GroundStep&);
    void advance_in_place(GroundCell&, const StepData&, std::uint64_t until) const;
    void advance_in_place(GroundCell& c, const StepData& step) const { advance_in_place(c, step, now_); }

    GroundFieldSettings settings_;
    std::vector<GroundWeatherSegment> weather_;
    std::uint64_t now_{};
    std::vector<GroundPage> pages_;
    std::vector<std::uint32_t> freePages_;
    std::unordered_map<GroundPageKey, std::uint32_t, GroundPageKeyHash> index_;
    std::vector<GroundTile> tiles_;
    std::vector<std::uint16_t> freeTiles_;
    std::size_t cellCount_{}, tilesUsed_{};
    std::vector<Float3> lastViewers_;
};

// Puddles from real concavity (stage 3): Priority-Flood (Barnes et al. 2014) over the rain-facing
// top surface of a window, in whole voxels, so the result is exact and deterministic.
struct PuddleGrid {
    std::int32_t width{}, depth{};
    std::vector<std::int32_t> top;          // height of the rain-facing surface; kPuddleVoid = no ground (drains)
};
inline constexpr std::int32_t kPuddleVoid = -0x40000000;
struct PuddleBasin { std::int32_t bottom{}, spill{}; std::uint32_t cells{}, lowest{}; };
struct PuddleBasins {
    std::vector<std::uint32_t> label;       // 0 = drains freely, else basin index + 1
    std::vector<PuddleBasin> basins;
};
[[nodiscard]] PuddleGrid build_puddle_grid(const GroundWorld&, std::uint64_t objectId, Int3 corner, std::int32_t width,
                                           std::int32_t depth, std::int32_t yLow, std::int32_t yHigh);
[[nodiscard]] PuddleBasins find_puddle_basins(const PuddleGrid&);
// Water surface of a basin that is 'fill' (0..1) of the way from its lowest point to its spill
// height, and the depth over a column: grows outward from the deepest point as fill rises.
[[nodiscard]] float puddle_depth_voxels(const PuddleGrid&, const PuddleBasins&, std::uint32_t column, float fill) noexcept;

} // namespace dve
