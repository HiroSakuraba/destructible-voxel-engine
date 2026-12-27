#include "dve/player/player_input.hpp"

#include "dve/game_world.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <utility>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace dve::player {
namespace {

using platform::GamepadAxis;
using platform::GamepadButton;
using platform::PointerButton;

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    return text;
}

std::string lower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

std::optional<GamepadButton> gamepad_button(std::string_view name) {
    static const std::pair<std::string_view, GamepadButton> table[] = {
        {"south", GamepadButton::South}, {"a", GamepadButton::South},
        {"east", GamepadButton::East}, {"b", GamepadButton::East},
        {"west", GamepadButton::West}, {"x", GamepadButton::West},
        {"north", GamepadButton::North}, {"y", GamepadButton::North},
        {"back", GamepadButton::Back}, {"guide", GamepadButton::Guide}, {"start", GamepadButton::Start},
        {"leftstick", GamepadButton::LeftStick}, {"rightstick", GamepadButton::RightStick},
        {"leftshoulder", GamepadButton::LeftShoulder}, {"rightshoulder", GamepadButton::RightShoulder},
        {"dpup", GamepadButton::DpadUp}, {"dpdown", GamepadButton::DpadDown},
        {"dpleft", GamepadButton::DpadLeft}, {"dpright", GamepadButton::DpadRight},
    };
    for (const auto& [key, value] : table) if (key == name) return value;
    return std::nullopt;
}

std::optional<GamepadAxis> gamepad_axis(std::string_view name) {
    static const std::pair<std::string_view, GamepadAxis> table[] = {
        {"leftx", GamepadAxis::LeftX}, {"lefty", GamepadAxis::LeftY},
        {"rightx", GamepadAxis::RightX}, {"righty", GamepadAxis::RightY},
        {"lefttrigger", GamepadAxis::LeftTrigger}, {"righttrigger", GamepadAxis::RightTrigger},
    };
    for (const auto& [key, value] : table) if (key == name) return value;
    return std::nullopt;
}

std::optional<PointerButton> mouse_button(std::string_view name) {
    if (name == "left") return PointerButton::Primary;
    if (name == "middle") return PointerButton::Auxiliary;
    if (name == "right") return PointerButton::Secondary;
    if (name == "x1") return PointerButton::Extra1;
    if (name == "x2") return PointerButton::Extra2;
    return std::nullopt;
}

bool parse_float(std::string_view text, float& value) {
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    if (text.empty()) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(value);
}

std::optional<InputSource> parse_source(std::string_view text, std::string* error) {
    const auto fail = [&](std::string message) -> std::optional<InputSource> {
        if (error) *error = std::move(message);
        return std::nullopt;
    };
    text = trim(text);
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos) return fail("source '" + std::string(text) + "' needs <device>:<control>");
    const std::string device = lower(trim(text.substr(0, colon)));
    std::string_view control = trim(text.substr(colon + 1U));
    InputSource source;
    if (const std::size_t slash = control.rfind('/'); slash != std::string_view::npos && slash > 0U) {
        if (!parse_float(trim(control.substr(slash + 1U)), source.value) || std::abs(source.value) > 1000.0F)
            return fail("source '" + std::string(text) + "' has an invalid /value");
        source.explicitValue = true;
        control = trim(control.substr(0, slash));
    }
    const std::string name = lower(control);
    if (name.empty() || name.find('/') != std::string::npos)
        return fail("source '" + std::string(text) + "' has an empty or invalid control");
    if (device == "key") {
        source.kind = InputSourceKind::Key;
        source.key = name;
    } else if (device == "gamepad") {
        if (const auto axis = gamepad_axis(name)) {
            source.kind = InputSourceKind::GamepadAxis;
            source.gamepadAxis = *axis;
        } else if (const auto button = gamepad_button(name)) {
            source.kind = InputSourceKind::GamepadButton;
            source.gamepadButton = *button;
        } else {
            return fail("unknown gamepad control '" + name + "'");
        }
    } else if (device == "mouse") {
        if (name == "x" || name == "y") {
            source.kind = name == "x" ? InputSourceKind::MouseX : InputSourceKind::MouseY;
            return source;
        }
        const auto button = mouse_button(name);
        if (!button) return fail("unknown mouse button '" + name + "'");
        source.kind = InputSourceKind::MouseButton;
        source.mouseButton = *button;
    } else {
        return fail("unknown input device '" + device + "' (expected key, gamepad or mouse)");
    }
    return source;
}

} // namespace

std::optional<InputBindingTable> InputBindingTable::parse(
    const std::map<std::string, std::string>& bindings, std::string* error) {
    InputBindingTable table;
    for (const auto& [name, spec] : bindings) {
        InputBinding binding;
        binding.name = name;
        std::string_view rest = spec;
        while (true) {
            const std::size_t comma = rest.find(',');
            const std::string_view item = rest.substr(0, comma);
            std::string sourceError;
            auto source = parse_source(item, &sourceError);
            if (!source) {
                if (error) *error = "bind." + name + ": " + sourceError;
                return std::nullopt;
            }
            binding.axis = binding.axis || source->explicitValue || source->kind == InputSourceKind::GamepadAxis ||
                           source->kind == InputSourceKind::MouseX || source->kind == InputSourceKind::MouseY;
            binding.sources.push_back(std::move(*source));
            if (comma == std::string_view::npos) break;
            rest.remove_prefix(comma + 1U);
        }
        table.bindings_.push_back(std::move(binding));
    }
    return table;
}

const InputBinding* InputBindingTable::find(std::string_view name) const noexcept {
    for (const InputBinding& binding : bindings_) if (binding.name == name) return &binding;
    return nullptr;
}

void PlayerInput::queue_event(const platform::PlatformEvent& event, std::uint64_t targetTick) {
    const auto sequence = nextSequence_++;
    pending_.emplace(std::pair{targetTick, sequence}, TickInputEvent{targetTick, sequence, event});
}
void PlayerInput::begin_tick(std::uint64_t tick) {
    tickEvents_.clear();
    while (!pending_.empty() && pending_.begin()->first.first <= tick) {
        auto event = std::move(pending_.begin()->second);
        pending_.erase(pending_.begin());
        event.tick = tick; // explicit late policy: current unsimulated tick
        handle_event(event.event);
        tickEvents_.push_back(std::move(event));
    }
}
std::vector<TickInputEvent> PlayerInput::pending_events() const {
    std::vector<TickInputEvent> result;
    for (const auto& [key, event] : pending_) { (void)key; result.push_back(event); }
    return result;
}
std::string PlayerInput::replay_state() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "DVE_TICK_INPUT 1 " << nextSequence_ << '\n';
    for (const auto& binding : table_.bindings()) {
        out << "binding " << std::quoted(binding.name) << ' ' << binding.axis << '\n';
        for (const auto& source : binding.sources)
            out << int(source.kind) << ' ' << std::quoted(source.key) << ' ' << int(source.gamepadButton)
                << ' ' << int(source.gamepadAxis) << ' ' << int(source.mouseButton) << ' '
                << source.value << ' ' << source.explicitValue << '\n';
    }
    const auto strings = [&](const char* tag, const auto& values) {
        out << tag;
        for (const auto& value : values) out << ' ' << std::quoted(value);
        out << '\n';
    };
    const auto enums = [&](const char* tag, const auto& values) {
        out << tag;
        for (const auto value : values) out << ' ' << int(value);
        out << '\n';
    };
    strings("keys", keys_); strings("pressed-keys", pressedKeys_);
    enums("buttons", gamepadButtons_); enums("pressed-buttons", pressedGamepadButtons_);
    enums("mouse", mouseButtons_); enums("pressed-mouse", pressedMouseButtons_);
    if (pointerX_ != 0.0F || pointerY_ != 0.0F) out << "pointer " << pointerX_ << ' ' << pointerY_ << '\n';
    out << "axes";
    for (const auto& [axis, value] : gamepadAxes_) out << ' ' << int(axis) << ' ' << value;
    out << '\n';
    const auto event = [&](const TickInputEvent& timed) {
        const auto& e = timed.event;
        out << timed.tick << ' ' << timed.sequence << ' ' << int(e.type) << ' ' << int(e.modifiers)
            << ' ' << int(e.button) << ' ' << e.x << ' ' << e.y << ' ' << e.deltaX << ' ' << e.deltaY
            << ' ' << e.relativeMotion << ' ' << e.width << ' ' << e.height << ' ' << e.wheelX
            << ' ' << e.wheelY << ' ' << e.repeat << ' ' << e.compositionStart << ' '
            << e.compositionLength << ' ' << e.gamepadId << ' ' << int(e.gamepadButton)
            << ' ' << int(e.gamepadAxis) << ' ' << e.gamepadValue << ' ' << std::quoted(e.key)
            << ' ' << std::quoted(e.text) << ' ' << std::quoted(e.path) << '\n';
    };
    out << "pending " << pending_.size() << '\n';
    for (const auto& [key, timed] : pending_) { (void)key; event(timed); }
    out << "delivered " << tickEvents_.size() << '\n';
    for (const auto& timed : tickEvents_) event(timed);
    return out.str();
}

std::uint32_t PlayerInput::press_count(std::string_view name) const {
    const auto* binding = table_.find(name);
    if (!binding) return 0;
    std::uint32_t count{};
    for (const auto& timed : tickEvents_) {
        const auto& event = timed.event;
        if (event.repeat) continue;
        for (const auto& source : binding->sources) {
            const bool match = (source.kind == InputSourceKind::Key && event.type == platform::EventType::KeyDown && lower(event.key) == source.key) ||
                (source.kind == InputSourceKind::GamepadButton && event.type == platform::EventType::GamepadButtonDown && event.gamepadButton == source.gamepadButton) ||
                (source.kind == InputSourceKind::MouseButton && event.type == platform::EventType::PointerButtonDown && event.button == source.mouseButton);
            if (match) { ++count; break; }
        }
    }
    return count;
}

void PlayerInput::handle_event(const platform::PlatformEvent& event) {
    using platform::EventType;
    if ((event.type == EventType::PointerMove || event.type == EventType::PointerButtonDown || event.type == EventType::PointerButtonUp) &&
        !event.relativeMotion && pointerWidth_ > 0 && pointerHeight_ > 0) {
        pointerX_ = std::clamp(2.0F * (static_cast<float>(event.x) + 0.5F) / static_cast<float>(pointerWidth_) - 1.0F, -1.0F, 1.0F);
        pointerY_ = std::clamp(1.0F - 2.0F * (static_cast<float>(event.y) + 0.5F) / static_cast<float>(pointerHeight_), -1.0F, 1.0F);
    }
    switch (event.type) {
        case EventType::KeyDown:
            if (!event.repeat) {
                keys_.insert(lower(event.key));
                pressedKeys_.insert(lower(event.key));
            }
            break;
        case EventType::KeyUp: keys_.erase(lower(event.key)); break;
        case EventType::GamepadButtonDown:
            gamepadButtons_.insert(event.gamepadButton);
            pressedGamepadButtons_.insert(event.gamepadButton);
            break;
        case EventType::GamepadButtonUp: gamepadButtons_.erase(event.gamepadButton); break;
        case EventType::GamepadAxisMotion: gamepadAxes_[event.gamepadAxis] = event.gamepadValue; break;
        case EventType::GamepadRemoved:
            gamepadButtons_.clear();
            gamepadAxes_.clear();
            break;
        case EventType::PointerButtonDown:
            mouseButtons_.insert(event.button);
            pressedMouseButtons_.insert(event.button);
            break;
        case EventType::PointerButtonUp: mouseButtons_.erase(event.button); break;
        case EventType::WindowFocusLost: release_all(); break;
        default: break;
    }
}

void PlayerInput::reset_timeline() {
    pending_.clear(); tickEvents_.clear(); nextSequence_ = 1U;
    release_all();
}

void PlayerInput::release_all() {
    keys_.clear();
    gamepadButtons_.clear();
    gamepadAxes_.clear();
    mouseButtons_.clear();
    end_tick();
}

void PlayerInput::end_tick() {
    pressedKeys_.clear();
    pressedGamepadButtons_.clear();
    pressedMouseButtons_.clear();
}

float PlayerInput::source_value(const InputSource& source, bool* held) const {
    *held = false;
    switch (source.kind) {
        case InputSourceKind::Key: *held = keys_.contains(source.key); break;
        case InputSourceKind::GamepadButton: *held = gamepadButtons_.contains(source.gamepadButton); break;
        case InputSourceKind::MouseButton: *held = mouseButtons_.contains(source.mouseButton); break;
        case InputSourceKind::GamepadAxis: {
            const auto it = gamepadAxes_.find(source.gamepadAxis);
            if (it == gamepadAxes_.end() || std::abs(it->second) < kGamepadAxisDeadZone) return 0.0F;
            const float value = it->second * source.value;
            *held = std::abs(value) >= 0.5F;
            return value;
        }
        case InputSourceKind::MouseX: return pointerX_ * source.value;
        case InputSourceKind::MouseY: return pointerY_ * source.value;
    }
    return *held ? source.value : 0.0F;
}

float PlayerInput::axis(std::string_view name) const {
    const InputBinding* binding = table_.find(name);
    if (binding == nullptr) return 0.0F;
    float sum = 0.0F;
    for (const InputSource& source : binding->sources) {
        bool held = false;
        sum += source_value(source, &held);
    }
    return std::clamp(sum, -1.0F, 1.0F);
}

bool PlayerInput::action(std::string_view name) const {
    const InputBinding* binding = table_.find(name);
    if (binding == nullptr) return false;
    for (const InputSource& source : binding->sources) {
        bool held = false;
        (void)source_value(source, &held);
        if (held) return true;
        // A press since the last tick counts even if it was released before the tick ran.
        switch (source.kind) {
            case InputSourceKind::Key: if (pressedKeys_.contains(source.key)) return true; break;
            case InputSourceKind::GamepadButton:
                if (pressedGamepadButtons_.contains(source.gamepadButton)) return true;
                break;
            case InputSourceKind::MouseButton:
                if (pressedMouseButtons_.contains(source.mouseButton)) return true;
                break;
            case InputSourceKind::GamepadAxis:
            case InputSourceKind::MouseX:
            case InputSourceKind::MouseY: break;
        }
    }
    return false;
}

void PlayerInput::apply(GameWorld& world) const {
    for (const InputBinding& binding : table_.bindings()) {
        if (binding.axis) {
            world.set_axis(binding.name, axis(binding.name));
            world.set_action_pressed(binding.name, std::abs(axis(binding.name)) >= 0.5F);
        } else {
            world.set_action_pressed(binding.name, action(binding.name));
        }
    }
}

} // namespace dve::player
