#pragma once
// Native DVE Bubble Blowing Machine simulation and procedural 3D scene builder.
// Populates GameRenderObjects (motorized wand wheel, blower duct, spinning fan, soap tray,
// sunlit driveway), SoapBubbleInstances (wand films + inflating/necking/pinching/drifting
// thin-shell soap bubbles), and WaterSprayEffects (pinch-off & pop micro-droplets) for
// VulkanPlayerRenderer's native GPU BubblePass.
#include <cstdint>
#include <optional>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/polygon_asset.hpp"

namespace dve::player {

struct BubbleMachineConfig {
    float blowerSpeed{1.0F};
    float bubbleSize{1.0F};
    float baseThicknessNm{500.0F};
    float windStrength{0.85F};
    bool autoSpawn{true};
};

class BubbleMachineScene {
public:
    explicit BubbleMachineScene(BubbleMachineConfig config = {});

    void set_config(const BubbleMachineConfig& config) noexcept { config_ = config; }
    [[nodiscard]] const BubbleMachineConfig& config() const noexcept { return config_; }

    void set_wheel_angle(float radians) noexcept;
    void seed_stream();
    void clear_bubbles();

    struct HeroSpawn {
        Float3 ringPos{-0.32F, 0.895F, 0.0F};
        float targetRadius{0.215F};
        float startRadius{0.045F};
        float pinchDuration{0.52F};
        Float3 velocity{0.92F, 0.14F, 0.03F};
        float phase{1.15F};
        float thicknessScale{1.06F};
    };
    void spawn_hero_bubble(const HeroSpawn& spawn);

    void step(float dtSeconds);
    void populate_view(PlayerRenderView& view) const;

    [[nodiscard]] std::size_t active_bubble_count() const noexcept { return simBubbles_.size(); }
    [[nodiscard]] double sim_time() const noexcept { return simTime_; }

private:
    struct SimBubble {
        Float3 pos{};
        Float3 vel{};
        Float3 ringPos{};
        float radius{0.045F};
        float targetRadius{0.18F};
        float age{0.0F};
        float pinchDur{0.42F};
        float pinchAge{-1.0F};
        float maxAge{7.0F};
        float phase{0.0F};
        float wobble{1.5F};
        float thickMul{1.0F};
        bool pinched{false};
        std::uint32_t fluidSlot{0U};
        std::uint32_t fluidGeneration{0U};
    };

    struct Droplet {
        Float3 pos{};
        Float3 vel{};
        float age{0.0F};
        float lifetime{0.5F};
        float radius{0.008F};
    };

    void build_meshes();
    void rebuild_render_lists();
    // Lowest fluid slot no live bubble holds, or nothing when all kMaxFluidSlots are taken.
    // Bubbles expire out of order, so a round-robin counter would hand a living bubble's
    // slot to a new spawn and the two would overwrite each other's film state.
    [[nodiscard]] std::optional<std::uint32_t> alloc_fluid_slot() const noexcept;
    void spawn_random_bubble();
    void emit_pinch_droplets(Float3 at, Float3 baseVel);
    void emit_pop_droplets(const SimBubble& b);
    [[nodiscard]] float next_rand01() noexcept;

    BubbleMachineConfig config_{};
    std::uint32_t rngState_{0xB0BB1E55U};
    double simTime_{0.0};
    float wheelAngle_{1.47F};
    float fanAngle_{0.0F};
    float spawnAccum_{0.0F};
    std::uint32_t nextFluidGeneration_{1U};

    // Static & moving procedural CookedPolygonAssets owned by the scene.
    CookedPolygonAsset groundAsphalt_;
    CookedPolygonAsset groundGrass_;
    CookedPolygonAsset groundSidewalk_;
    CookedPolygonAsset groundPuddle_;
    CookedPolygonAsset unitBox_;
    CookedPolygonAsset unitCyl_;
    CookedPolygonAsset wandTorus_;
    CookedPolygonAsset wheelRimTorus_;
    CookedPolygonAsset nozzleTorus_;

    std::vector<CookedPolygonAsset> partAssets_;
    std::vector<GameRenderObject> renderObjects_;
    std::vector<SimBubble> simBubbles_;
    std::vector<Droplet> droplets_;
    std::vector<SoapBubbleInstance> gpuBubbles_;
    std::vector<WaterSprayEffect> gpuSpray_;

    // Indices into renderObjects_ for animated parts (fan blades + rotating wheel/wands)
    std::size_t fanStartIndex_{};
    std::size_t wheelStartIndex_{};
    static constexpr std::uint32_t kMaxFluidSlots = 32U;
    static constexpr std::size_t kFanBlades = 6U;
    static constexpr std::size_t kWandCount = 10U;
    static constexpr float kMachineX = -0.82F;
    static constexpr float kWheelX = -0.32F;
    static constexpr float kWheelY = 0.56F;
    static constexpr float kWheelRadius = 0.335F;
    static constexpr float kWandRingRadius = 0.068F;
};

} // namespace dve::player
