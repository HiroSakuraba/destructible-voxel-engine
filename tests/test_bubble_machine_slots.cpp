// Regression tests for soap-bubble film slot allocation (PR #322 review):
// bubbles expire out of order, so slots must come from a free-slot allocator, hero
// spawns must respect the 32-slot cap, and a reused slot must carry a fresh
// generation so the GPU pass re-initialises its film instead of inheriting one.
#include "dve/player/bubble_machine.hpp"

#include <array>
#include <cstdint>
#include <iostream>

namespace {

bool fail(const char* msg) {
    std::cerr << "[bubble_machine_slots_test] FAIL: " << msg << '\n';
    return false;
}

// Live (non-disc) bubbles must hold distinct slots in [0, 32) and distinct generations.
bool check_live_unique(const dve::player::BubbleMachineScene& scene, const char* where) {
    dve::player::PlayerRenderView view;
    scene.populate_view(view);
    std::array<bool, 32> slotSeen{};
    std::size_t live = 0;
    for (const dve::player::SoapBubbleInstance& b : view.soapBubbles) {
        if (b.flatDisc) continue;
        ++live;
        if (b.fluidSlot >= 32U) {
            std::cerr << "[bubble_machine_slots_test] slot out of range at " << where << '\n';
            return false;
        }
        if (slotSeen[b.fluidSlot]) {
            std::cerr << "[bubble_machine_slots_test] duplicate live slot " << b.fluidSlot
                      << " at " << where << '\n';
            return false;
        }
        slotSeen[b.fluidSlot] = true;
        for (const dve::player::SoapBubbleInstance& o : view.soapBubbles) {
            if (o.flatDisc || &o == &b) continue;
            if (o.fluidGeneration == b.fluidGeneration) {
                std::cerr << "[bubble_machine_slots_test] duplicate live generation at "
                          << where << '\n';
                return false;
            }
        }
    }
    if (live != scene.active_bubble_count()) return fail("live count mismatch");
    if (live > 32U) return fail("more live bubbles than film slots");
    return true;
}

bool test_hero_cap_and_unique_slots() {
    dve::player::BubbleMachineConfig config;
    config.autoSpawn = false;
    dve::player::BubbleMachineScene scene(config);
    for (int i = 0; i < 40; ++i) scene.spawn_hero_bubble({});
    if (scene.active_bubble_count() != 32U) {
        return fail("hero spawns must stop at the 32 film-slot cap");
    }
    return check_live_unique(scene, "hero cap");
}

bool test_slot_reuse_after_out_of_order_expiry() {
    dve::player::BubbleMachineConfig config;
    config.autoSpawn = true;
    dve::player::BubbleMachineScene scene(config);
    scene.seed_stream();
    if (!check_live_unique(scene, "seed stream")) return false;

    // Remember which generation held each slot; a slot that changes hands must show a
    // generation never seen on it before, so the pass can force film re-init.
    std::array<std::uint32_t, 32> slotGeneration{};
    bool sawReuse = false;
    for (int frame = 0; frame < 60 * 40; ++frame) {
        scene.step(1.0F / 60.0F);
        if (!check_live_unique(scene, "stream step")) return false;
        dve::player::PlayerRenderView view;
        scene.populate_view(view);
        for (const dve::player::SoapBubbleInstance& b : view.soapBubbles) {
            if (b.flatDisc) continue;
            if (slotGeneration[b.fluidSlot] != 0U &&
                slotGeneration[b.fluidSlot] != b.fluidGeneration) {
                sawReuse = true; // slot changed hands (maybe after a gap) with a fresh generation
            }
            if (slotGeneration[b.fluidSlot] != 0U &&
                slotGeneration[b.fluidSlot] != b.fluidGeneration &&
                b.fluidGeneration < slotGeneration[b.fluidSlot]) {
                return fail("reused slot generation went backwards");
            }
            slotGeneration[b.fluidSlot] = b.fluidGeneration;
        }
    }
    if (!sawReuse) return fail("expected at least one slot to change hands in 40 s");
    return true;
}

bool test_clear_then_respawn() {
    dve::player::BubbleMachineConfig config;
    config.autoSpawn = false;
    dve::player::BubbleMachineScene scene(config);
    scene.seed_stream();
    scene.clear_bubbles();
    if (scene.active_bubble_count() != 0U) return fail("clear_bubbles left bubbles behind");
    for (int i = 0; i < 32; ++i) scene.spawn_hero_bubble({});
    if (scene.active_bubble_count() != 32U) return fail("respawn after clear hit the cap early");
    return check_live_unique(scene, "clear then respawn");
}

} // namespace

int main() {
    if (!test_hero_cap_and_unique_slots()) return 1;
    if (!test_slot_reuse_after_out_of_order_expiry()) return 1;
    if (!test_clear_then_respawn()) return 1;
    std::cout << "[bubble_machine_slots_test] all checks passed\n";
    return 0;
}
