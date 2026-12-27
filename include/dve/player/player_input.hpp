#pragma once
#include <span>
#include <cmath>
#include <algorithm>
// Input bindings for dve_player, interpreted from game.dvegame `bind.<name>=<spec>` entries
// (decision D6; the v2.35 InputActionSystem migration is a follow-up).
//
//   bind.move_x=key:a/-1,key:d/+1,gamepad:leftx     -> axis "move_x"
//   bind.jump=key:space,gamepad:south,mouse:left     -> action "jump"
//
// A spec is a comma-separated list of sources:
//   key:<name>[/<value>]        SDL key name, lower case ("a", "space", "left", "left shift")
//   gamepad:<button>[/<value>]  south east west north back guide start leftstick rightstick
//                               leftshoulder rightshoulder dpup dpdown dpleft dpright
//   gamepad:<axis>[/<scale>]    leftx lefty rightx righty lefttrigger righttrigger
//   mouse:<button>[/<value>]    left middle right x1 x2
// A binding is an *axis* if any source carries an explicit /value or is a gamepad axis:
// its value is the clamped [-1, 1] sum of held keys/buttons' values and axis*scale (with a
// 0.15 dead zone). Otherwise it is an *action*, pressed while any source is held, and for
// the tick after a press even if the source was released before that tick ran.
// Every frame the player pushes the state into GameWorld::set_axis / set_action_pressed,
// which scripts read with world.get_axis / world.is_action_pressed.
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "dve/platform/application_host.hpp"

namespace dve {
class GameWorld;
}

namespace dve::player {

// MouseX / MouseY: where the pointer is, -1 (left, bottom) to 1 (right, top) of the window.
enum class InputSourceKind : std::uint8_t { Key, GamepadButton, GamepadAxis, MouseButton, MouseX, MouseY };

struct InputSource {
    InputSourceKind kind{InputSourceKind::Key};
    std::string key;                                    // Key
    platform::GamepadButton gamepadButton{platform::GamepadButton::Unknown};
    platform::GamepadAxis gamepadAxis{platform::GamepadAxis::Unknown};
    platform::PointerButton mouseButton{platform::PointerButton::NoButton};
    float value{1.0F};
    bool explicitValue{};
};

struct InputBinding {
    std::string name;
    bool axis{};
    std::vector<InputSource> sources;
};

inline constexpr float kGamepadAxisDeadZone = 0.15F;

class InputBindingTable {
public:
    // Parses GameManifest::inputBindings. Errors name the binding and the bad source.
    [[nodiscard]] static std::optional<InputBindingTable> parse(
        const std::map<std::string, std::string>& bindings, std::string* error = nullptr);
    [[nodiscard]] const std::vector<InputBinding>& bindings() const noexcept { return bindings_; }
    [[nodiscard]] const InputBinding* find(std::string_view name) const noexcept;

private:
    std::vector<InputBinding> bindings_;
};

struct TickInputEvent {
    std::uint64_t tick{};
    std::uint64_t sequence{};
    platform::PlatformEvent event;
};
// Normalize at the host boundary. Events in discarded wall time are delivered on the
// next unsimulated tick; record this result, not wall time, for deterministic playback.
[[nodiscard]] inline std::uint64_t input_event_tick(std::uint64_t timestamp, std::uint64_t hostBegin,
    std::uint64_t hostEnd, std::uint64_t tickBefore, double phaseBefore, double period,
    double maximumFrameSeconds, std::uint32_t steps) noexcept {
    if (!timestamp || hostEnd <= hostBegin || !(period > 0.0)) return tickBefore + 1U;
    const auto acceptedNs = static_cast<std::uint64_t>(maximumFrameSeconds * 1.0e9);
    const auto activeBegin = hostEnd - std::min(hostEnd - hostBegin, acceptedNs);
    if (timestamp < activeBegin) return tickBefore + 1U;
    const double offset = double(std::min(timestamp, hostEnd) - activeBegin) / 1.0e9;
    const auto relative = static_cast<std::uint64_t>(std::max(0.0, std::floor((phaseBefore + offset) / period))) + 1U;
    return tickBefore + std::min<std::uint64_t>(relative, std::uint64_t(steps) + 1U);
}

class PlayerInput {
public:
    PlayerInput() = default;
    explicit PlayerInput(InputBindingTable table) : table_(std::move(table)) {}

    // Tracks key / gamepad / mouse state. Key repeats are ignored; focus loss releases all.
    void handle_event(const platform::PlatformEvent& event);
    // The size pointer events are measured in (WindowMetrics::logicalWidth / Height), for mouse:x / mouse:y.
    void set_pointer_area(int width, int height) noexcept { pointerWidth_ = width; pointerHeight_ = height; }
    void queue_event(const platform::PlatformEvent& event, std::uint64_t targetTick);
    void begin_tick(std::uint64_t tick);
    [[nodiscard]] std::span<const TickInputEvent> tick_events() const noexcept { return tickEvents_; }
    [[nodiscard]] std::vector<TickInputEvent> pending_events() const;
    // Includes bindings, held/edge state and the ordered normalized queue. Host timestamps
    // are diagnostic and deliberately excluded from a simulation comparison.
    [[nodiscard]] std::string replay_state() const;
    [[nodiscard]] std::uint32_t press_count(std::string_view action) const;
    void release_all();
    void reset_timeline(); // load/seek discards events addressed to the previous tick timeline
    // Ends the input window for one simulation tick. Actions report a press that happened
    // since the previous end_tick() even if it was already released, so a tap shorter than a
    // tick (common at high refresh rates, where most frames run no tick) is not lost. Call it
    // after the tick has read the input (PlayerApp::tick does). Axes report held state only.
    void end_tick();

    [[nodiscard]] float axis(std::string_view name) const;
    [[nodiscard]] bool action(std::string_view name) const;
    // Pushes every binding into the world (set_axis for axes, set_action_pressed for actions).
    void apply(GameWorld& world) const;

    [[nodiscard]] const InputBindingTable& table() const noexcept { return table_; }

private:
    [[nodiscard]] float source_value(const InputSource& source, bool* held) const;

    std::uint64_t nextSequence_{1};
    std::map<std::pair<std::uint64_t, std::uint64_t>, TickInputEvent> pending_;
    std::vector<TickInputEvent> tickEvents_;
    InputBindingTable table_;
    std::set<std::string> keys_;
    std::set<platform::GamepadButton> gamepadButtons_;
    std::map<platform::GamepadAxis, float> gamepadAxes_;
    std::set<platform::PointerButton> mouseButtons_;
    int pointerWidth_{}, pointerHeight_{};
    float pointerX_{}, pointerY_{};
    // Pressed since the last end_tick(), whether or not still held.
    std::set<std::string> pressedKeys_;
    std::set<platform::GamepadButton> pressedGamepadButtons_;
    std::set<platform::PointerButton> pressedMouseButtons_;
};

} // namespace dve::player
